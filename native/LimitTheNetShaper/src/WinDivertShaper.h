#pragma once
// Echtes Packet-Shaping ueber WinDivert (user-mode DLL, Kernel-Treiber noetig:
// signiert oder Test-Signing-Modus). Laedt WinDivert.dll zur Laufzeit; fehlt sie
// oder der Treiber, meldet Initialize available=false und die Engine faellt auf
// MonitorShaper zurueck (fail-open) bzw. lehnt ab (fail-closed).
//
// Architektur (ein einziger Abfangpunkt - vermeidet Paket-Duplikation):
//   - Ein NETWORK-Layer-Handle (Filter "true") + EIN Net-Thread verarbeitet ALLE
//     Pakete: 5-Tupel-Zuordnung gegen die FLOW-Mapping-Tabelle, dann
//     Pro-App-Token-Bucket, danach (falls gesetzt) das globale PC-Gesamtlimit.
//   - PRO PID der Ziel-EXE: zusaetzlich ein FLOW-Layer-Handle
//     (Filter "processId == <pid>"); FLOW_ESTABLISHED/DELETED liefern das
//     5-Tupel + PID -> Mapping-Tabelle (inkl. PID fuer Per-Prozess-Telemetrie).
//   - Block-Regeln (rule.block) droppen alle Pakete der Ziel-PIDs (Kill-Switch).
//   - SetSuspended: Regel ausser Wirkung setzen (Zeitplan/Quota), Pakete gehen durch.
//   - UndoAll schiesst ALLE Handles (sauber fuer Anti-Cheat/"Pause fuer Spiele");
//     Reactivate oeffnet das Net-Handle wieder, ohne die DLL zu entladen.
//   - Vor dem Vertrauen in die DLL: SHA-256-Pruefung von WinDivert.dll (und
//     optional WinDivert64.sys) gegen expectations aus config.json.
//
// Limitierung (ehrlich): NETWORK-Layer hat kein PID; die 5-Tupel-Zuordnung hat
// eine Race (SYN vor FLOW-Event). Nicht zuordenbare Pakete gehen fail-open durch.
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#include <Windows.h>

#include "IShaper.h"
#include "TokenBucket.h"

namespace limitssenet {

// --- WinDivert-ABI (standgemäss aus doc/windivert.html, WinDivert 2.x) ---

enum : int {
    WD_LAYER_NETWORK = 0,
    WD_LAYER_NETWORK_FORWARD = 1,
    WD_LAYER_FLOW = 2,
    WD_LAYER_SOCKET = 3,
    WD_LAYER_REFLECT = 4,
};

enum : int {
    WD_EVENT_NETWORK_PACKET = 0,
    WD_EVENT_FLOW_ESTABLISHED = 1,
    WD_EVENT_FLOW_DELETED = 2,
    WD_EVENT_SOCKET_BOUND = 3,
    WD_EVENT_SOCKET_CONNECTED = 4,
    WD_EVENT_SOCKET_LISTENING = 5,
    WD_EVENT_SOCKET_CLOSING = 6,
    WD_EVENT_SOCKET_CLOSED = 7,
    WD_EVENT_REFLECT_OPENED = 8,
    WD_EVENT_REFLECT_CLOSED = 9,
};

struct WdDataNetwork {
    UINT32 IfIdx;
    UINT32 SubIfIdx;
};

struct WdDataFlow {
    UINT64 EndpointId;
    UINT64 ParentEndpointId;
    UINT32 ProcessId;
    UINT32 LocalAddr[4];
    UINT32 RemoteAddr[4];
    UINT16 LocalPort;
    UINT16 RemotePort;
    UINT8 Protocol;
};

struct WdAddressFlags {
    UINT64 Layer : 8;
    UINT64 Event : 8;
    UINT64 Sniffed : 1;
    UINT64 Outbound : 1;
    UINT64 Loopback : 1;
    UINT64 Impostor : 1;
    UINT64 IPv6 : 1;
    UINT64 IPChecksum : 1;
    UINT64 TCPChecksum : 1;
    UINT64 UDPChecksum : 1;
};

struct WdAddress {
    INT64 Timestamp;
    WdAddressFlags Flags;
    union U {
        WdDataNetwork Network;
        WdDataFlow Flow;
    } Data;
};

using FnWinDivertOpen = HANDLE(WINAPI*)(LPCSTR filter, int layer, INT16 priority, UINT64 flags);
using FnWinDivertRecv = BOOL(WINAPI*)(HANDLE, LPVOID, UINT, WdAddress*, LPUINT, LPOVERLAPPED);
using FnWinDivertSend = BOOL(WINAPI*)(HANDLE, LPCVOID, UINT, WdAddress*, LPUINT, LPOVERLAPPED);
using FnWinDivertClose = BOOL(WINAPI*)(HANDLE);

// --- Treiber-Preflight (Hash-Gate + Signatur + Treiberbereit-Status) ---
//
// Prueft VOR jedem rule.apply (bzw. per CLI --preflight) vollstaendig:
//   WinDivert.dll vorhanden? WinDivert64.sys vorhanden? SHA-256 gegen
//   config.json-Sollwerte? Authenticode-Signatur (WinVerifyTrust)?
//   Treiber bereit (REFLECT-Probe)? Adminrechte?
// Fehlercodes (Feld "code", leer = OK) fuer JSONL-Journal + Audit-Log:
//   wd_dll_missing, wd_sys_missing, wd_hash_mismatch_dll, wd_hash_mismatch_sys,
//   wd_unsigned_driver, wd_driver_not_ready
// Fail-Closed-Verhalten: weicht ein Soll-Hash ab oder fehlt die Signatur
// (sofern requireSigned), wird die DLL NICHT fuer den Shaper verwendet.

struct DriverPreflight {
    bool admin = false;
    bool dllFound = false;
    std::string dllPath;
    std::string dllSha256;   // gemessen (hex, klein)
    std::string sysPath;
    std::string sysSha256;   // gemessen (hex, klein)
    std::string expectedDllSha256;
    std::string expectedSysSha256;
    bool requireSigned = true;
    bool hashOk = false;      // alle gesetzten Soll-Hashes passen
    bool dllSigned = false;   // WinVerifyTrust S_OK
    bool sysSigned = false;
    bool signatureOk = false; // !requireSigned || (dllSigned && sysSigned)
    bool driverReady = false; // REFLECT-Handle oeffnet
    bool netHandleOpen = false; // von der Engine gesetzt: Shaper gerade enforcing
    std::string code;         // "" = alles OK, sonst Fehlercode (s. o.)
    std::string reason;       // menschlicher Grund
};

/// Authenticode-Signatur einer Datei pruefen (WinVerifyTrust, ohne UI, ohne
/// Revocation-Check damit es auch offline aussagekraftig bleibt).
bool VerifyAuthenticodeSignature(const std::wstring& path);

/// Vollstaendiger Preflight-Lauf (laedt die DLL nur zur Inspektion und gibt sie
/// wieder frei; aendert keinen Zustand).
DriverPreflight RunDriverPreflight(const std::string& expectDllSha256,
                                   const std::string& expectSysSha256,
                                   bool requireSigned);

/// Preflight-Ergebnis als kompaktes JSON (fuer Pipe-Antwort + Journal).
std::string PreflightJson(const DriverPreflight& p);

// --- 5-Tupel (kanonisch geordnet) ---

struct FiveTuple {
    UINT8 proto = 0;
    UINT32 addrA[4] = {0};
    UINT16 portA = 0;
    UINT32 addrB[4] = {0};
    UINT16 portB = 0;

    bool operator==(const FiveTuple& o) const {
        return proto == o.proto && portA == o.portA && portB == o.portB &&
               std::equal(addrA, addrA + 4, o.addrA) &&
               std::equal(addrB, addrB + 4, o.addrB);
    }
};

struct FiveTupleHash {
    size_t operator()(const FiveTuple& t) const {
        size_t h = 1469598103934665603ULL;
        auto mix = [&h](size_t v) { h = h * 1099511628211ULL ^ v; };
        mix(t.proto);
        mix(t.portA);
        mix(t.portB);
        for (int i = 0; i < 4; ++i) mix(t.addrA[i]);
        for (int i = 0; i < 4; ++i) mix(t.addrB[i]);
        return h;
    }
};

struct FlowBinding {
    std::string ruleId;
    UINT32 pid = 0; // aus dem FLOW-Event (Per-Prozess-Telemetrie).
    UINT32 localAddr[4] = {0};
    UINT16 localPort = 0;
    UINT32 remoteAddr[4] = {0};
    UINT16 remotePort = 0;
    UINT8 proto = 0;
};

class WinDivertShaper : public IShaper {
public:
    WinDivertShaper(bool failClosed, std::string expectDllSha256 = "",
                    std::string expectSysSha256 = "", bool requireSigned = true);
    ~WinDivertShaper() override;

    std::string Name() const override { return "windivert"; }
    ShaperStatus Initialize(std::string& errorOut) override;
    bool ApplyRule(const ShapedRule& rule, std::string& errorOut) override;
    bool RemoveRule(const std::string& id, std::string& errorOut) override;
    void UndoAll() override;
    // trulyEnforcing-Basis: nur true, wenn das NETWORK-Handle geoeffnet ist
    // UND der Net-Thread am Leben ist (Filter damit tatsaechlich registriert).
    bool IsEnforcing() const override { return m_enforcing.load() && m_netAlive.load(); }
    bool Reactivate(std::string& errorOut) override;

    void SetSuspended(const std::string& id, bool suspended) override;
    bool SetGlobal(uint64_t downBps, uint64_t upBps, std::string& errorOut) override;
    void ClearGlobal() override;

    std::string PidStatsJson() const override;
    std::string ComponentHashesJson() const override;

private:
    struct RuleContext {
        ShapedRule rule;
        std::vector<HANDLE> flowHandles;
        std::vector<std::thread> threads;
        std::atomic<bool> block{false};
        std::atomic<bool> suspended{false};
        TokenBucket down;
        TokenBucket up;
        std::atomic<uint64_t> passedBytes{0};
        std::atomic<uint64_t> exceededBytes{0};
        std::atomic<uint64_t> droppedPackets{0};
    };

    struct PidCounters {
        std::atomic<uint64_t> down{0};
        std::atomic<uint64_t> up{0};
    };

    void FlowThreadProc(std::shared_ptr<RuleContext> ctx, HANDLE handle);
    void NetThreadProc();
    static bool ParseTuple(const CHAR* packet, UINT recvLen, FiveTuple& out, bool& isIp);
    static FiveTuple Canonicalize(const FiveTuple& t);
    void RemoveFlowsForRule(const std::string& ruleId);
    std::shared_ptr<PidCounters> GetPidCounters(DWORD pid);

    HMODULE m_dll = nullptr;
    FnWinDivertOpen m_open = nullptr;
    FnWinDivertRecv m_recv = nullptr;
    FnWinDivertSend m_send = nullptr;
    FnWinDivertClose m_close = nullptr;

    bool m_failClosed;
    std::string m_expectDllSha;
    std::string m_expectSysSha;
    bool m_requireSigned = true;
    std::string m_dllSha;  // berechnet, fuer Audit-Journal.
    std::string m_sysSha;
    std::atomic<bool> m_enforcing{false};

    // Einziger Paket-Abfangpunkt (NETWORK-Layer).
    std::mutex m_netMu;
    HANDLE m_netHandle = INVALID_HANDLE_VALUE;
    std::thread m_netThread;
    std::atomic<bool> m_netStop{false};
    std::atomic<bool> m_netAlive{false}; // Net-Thread laeuft => Filter registriert.
    std::atomic<uint64_t> m_globalExceeded{0};

    // Globales PC-Gesamtlimit (zusaetzlich zu den Pro-App-Buckets).
    TokenBucket m_globalDown;
    TokenBucket m_globalUp;
    std::atomic<bool> m_hasGlobal{false};

    std::mutex m_rulesMu;
    std::unordered_map<std::string, std::shared_ptr<RuleContext>> m_rules;

    std::mutex m_flowsMu;
    std::unordered_map<FiveTuple, FlowBinding, FiveTupleHash> m_flows;

    mutable std::mutex m_pidMu; // const in PidStatsJson().
    std::unordered_map<DWORD, std::shared_ptr<PidCounters>> m_pidCounters;
};

} // namespace limitssenet