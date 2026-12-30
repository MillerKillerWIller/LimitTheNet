#include "WinDivertShaper.h"
#include "Json.h"
#include "Sha256.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>

#include <wintrust.h> // WinVerifyTrust (Authenticode-Pruefung der WinDivert-Komponenten)
#include <SoftPub.h>  // WINTRUST_ACTION_GENERIC_VERIFY_V2 (GUID-Makro)

namespace limitssenet {

namespace {

// IP/TCP/UDP-Header (network byte order, wie im Doku-Beispiel von WinDivert).
struct IpHdr {
    UINT8 VerIhl;
    UINT8 Tos;
    UINT16 Len;
    UINT16 Id;
    UINT16 FragOff;
    UINT8 Ttl;
    UINT8 Proto;
    UINT16 Cksum;
    UINT32 Src;
    UINT32 Dst;
};

struct TcpHdr {
    UINT16 SrcPort;
    UINT16 DstPort;
    UINT32 Seq;
    UINT32 Ack;
    UINT8 OffRes;
    UINT8 Flags;
    UINT16 Window;
    UINT16 Cksum;
    UINT16 UrgPtr;
};

struct UdpHdr {
    UINT16 SrcPort;
    UINT16 DstPort;
    UINT16 Len;
    UINT16 Cksum;
};

UINT16 Ntohs(UINT16 v) { return static_cast<UINT16>((v >> 8) | (v << 8)); }

bool AddrsEqual(const UINT32 a[4], const UINT32 b[4]) {
    return std::equal(a, a + 4, b);
}

bool ShaEqualsIgnoreCase(const std::string& a, const std::string& b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        char ca = a[i], cb = b[i];
        if (ca >= 'A') ca = static_cast<char>(ca - 'A' + 'a');
        if (cb >= 'A') cb = static_cast<char>(cb - 'A' + 'a');
        if (ca != cb) return false;
    }
    return true;
}

std::wstring ToWideLocal(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), len);
    return w;
}

} // namespace

WinDivertShaper::WinDivertShaper(bool failClosed, std::string expectDllSha256,
                                 std::string expectSysSha256, bool requireSigned)
    : m_failClosed(failClosed),
      m_expectDllSha(std::move(expectDllSha256)),
      m_expectSysSha(std::move(expectSysSha256)),
      m_requireSigned(requireSigned) {}

WinDivertShaper::~WinDivertShaper() {
    UndoAll();
    if (m_dll) FreeLibrary(m_dll);
}

ShaperStatus WinDivertShaper::Initialize(std::string& errorOut) {
    // Vereinheitlichtes Gate (derselbe Check wie Preflight/CLI --preflight):
    // DLL + SYS vorhanden, Soll-Hashes, Signatur (sofern verlangt), Treiber
    // bereit. Jeder Fehler => fail-closed: DLL wird nicht verwendet.
    {
        const DriverPreflight pre = RunDriverPreflight(m_expectDllSha, m_expectSysSha, m_requireSigned);
        if (!pre.code.empty()) {
            errorOut = "[" + pre.code + "] " + pre.reason;
            return ShaperStatus{false, errorOut};
        }
    }

    m_dll = LoadLibraryA("WinDivert.dll");
    if (!m_dll) {
        errorOut = "WinDivert.dll nicht gefunden. Fuer echtes Shaping WinDivert 2.x "
                   "(DLL + Treiber) installieren; Treiber muss signiert sein oder "
                   "Test-Signing-Modus aktiv sein (bcdedit /set testsigning on).";
        return ShaperStatus{false, errorOut};
    }
    m_open = reinterpret_cast<FnWinDivertOpen>(GetProcAddress(m_dll, "WinDivertOpen"));
    m_recv = reinterpret_cast<FnWinDivertRecv>(GetProcAddress(m_dll, "WinDivertRecv"));
    m_send = reinterpret_cast<FnWinDivertSend>(GetProcAddress(m_dll, "WinDivertSend"));
    m_close = reinterpret_cast<FnWinDivertClose>(GetProcAddress(m_dll, "WinDivertClose"));
    if (!m_open || !m_recv || !m_send || !m_close) {
        errorOut = "WinDivert.dll geladen, aber Funktionen fehlen (falsche Version?).";
        FreeLibrary(m_dll);
        m_dll = nullptr;
        return ShaperStatus{false, errorOut};
    }

    // SHA-256-Integritaetspruefung VOR jedem Treiberzugriff:
    // Hash der geladenen DLL + des beiliegenden WinDivert64.sys berechnen und
    // (falls in config.json erwartet) gegen die Soll-Werte pruefen.
    {
        CHAR dllPath[MAX_PATH] = {};
        GetModuleFileNameA(m_dll, dllPath, MAX_PATH);
        const std::wstring dllW = ToWideLocal(std::string(dllPath));
        m_dllSha = Sha256FileHex(dllW);
        if (!m_expectDllSha.empty()) {
            if (!ShaEqualsIgnoreCase(m_dllSha, m_expectDllSha)) {
                errorOut = "SHA-256-Pruefung fehlgeschlagen: WinDivert.dll stimmt nicht mit "
                           "config.json (expectedDllSha256) ueberein. DLL nicht vertrauenswuerdig - "
                           "Laden abgebrochen.";
                FreeLibrary(m_dll);
                m_dll = nullptr;
                return ShaperStatus{false, errorOut};
            }
        }
        const std::filesystem::path sysPath = std::filesystem::path(dllW).parent_path() / L"WinDivert64.sys";
        if (std::filesystem::exists(sysPath)) {
            m_sysSha = Sha256FileHex(sysPath);
            if (!m_expectSysSha.empty() && !ShaEqualsIgnoreCase(m_sysSha, m_expectSysSha)) {
                errorOut = "SHA-256-Pruefung fehlgeschlagen: WinDivert64.sys stimmt nicht mit "
                           "config.json (expectedSysSha256) ueberein. Treiber nicht vertrauenswuerdig - "
                           "Laden abgebrochen.";
                FreeLibrary(m_dll);
                m_dll = nullptr;
                return ShaperStatus{false, errorOut};
            }
        }
    }

    // Funktionsprobe: REFLECT-Handle oeffnen (guenstiger Treiber-Check).
    HANDLE probe = m_open("true", WD_LAYER_REFLECT, 0, 0);
    if (probe == INVALID_HANDLE_VALUE) {
        const DWORD err = GetLastError();
        errorOut = "WinDivert-Treiber nicht bereit (Fehler " + std::to_string(err) +
                   "). Treiber installiert/gestartet? Adminrechte? Test-Signing?";
        return ShaperStatus{false, errorOut};
    }
    m_close(probe);

    // Einziger NETWORK-Abfangpunkt fuer ALLES (Pro-App-Regeln + globales Limit).
    {
        std::lock_guard<std::mutex> lk(m_netMu);
        m_netHandle = m_open("true", WD_LAYER_NETWORK, 0, 0);
        if (m_netHandle == INVALID_HANDLE_VALUE) {
            errorOut = "WinDivert NETWORK-Handle konnte nicht geoeffnet werden "
                       "(Adminrechte/Treiber-Status pruefen).";
            return ShaperStatus{false, errorOut};
        }
        m_netStop.store(false);
        m_netThread = std::thread([this] { NetThreadProc(); });
    }
    m_enforcing.store(true);
    errorOut.clear();
    return ShaperStatus{true, "WinDivert bereit (NETWORK-Abfangpunkt + FLOW-PID-Mapping aktiv)"};
}

FiveTuple WinDivertShaper::Canonicalize(const FiveTuple& t) {
    // Kanonisch: die lexikografisch "kleinere" Seite wird zu addrA/portA.
    FiveTuple flipped = t;
    std::swap(flipped.addrA, flipped.addrB);
    std::swap(flipped.portA, flipped.portB);
    bool aSmaller = false;
    for (int i = 0; i < 4; ++i) {
        if (t.addrA[i] != t.addrB[i]) { aSmaller = t.addrA[i] < t.addrB[i]; break; }
        if (t.portA != t.portB) { aSmaller = t.portA < t.portB; break; }
    }
    return aSmaller ? t : flipped;
}

bool WinDivertShaper::ParseTuple(const CHAR* packet, UINT recvLen, FiveTuple& out, bool& isIp) {
    isIp = false;
    if (recvLen < 20) return false;
    const auto* ip = reinterpret_cast<const IpHdr*>(packet);
    const UINT8 version = static_cast<UINT8>(ip->VerIhl >> 4);

    if (version == 4) {
        const UINT ihl = static_cast<UINT>(ip->VerIhl & 0x0F) * 4;
        if (ihl < 20 || recvLen < ihl + 4) return false;
        isIp = true;
        out.proto = ip->Proto;
        const UINT8* p = reinterpret_cast<const UINT8*>(ip);
        std::memcpy(out.addrA, p + 12, 4);
        std::memcpy(out.addrB, p + 16, 4);
        if (ip->Proto == 6 && recvLen >= ihl + sizeof(TcpHdr)) {
            const auto* tcp = reinterpret_cast<const TcpHdr*>(packet + ihl);
            out.portA = Ntohs(tcp->SrcPort);
            out.portB = Ntohs(tcp->DstPort);
            return true;
        }
        if (ip->Proto == 17 && recvLen >= ihl + sizeof(UdpHdr)) {
            const auto* udp = reinterpret_cast<const UdpHdr*>(packet + ihl);
            out.portA = Ntohs(udp->SrcPort);
            out.portB = Ntohs(udp->DstPort);
            return true;
        }
        return false; // ICMP etc.: nicht zuordenbar -> durchlassen.
    }

    if (version == 6) {
        if (recvLen < 48) return false;
        isIp = true;
        const UINT8* p6 = reinterpret_cast<const UINT8*>(ip);
        std::memcpy(out.addrA, p6 + 8, 16);
        std::memcpy(out.addrB, p6 + 24, 16);
        const UINT8 nextHeader = p6[6];
        UINT8 proto = nextHeader;
        UINT offset = 40;
        // Simple Extension-Header-Kette (nur bis 2 EHs, Rest -> fail-open).
        for (int hop = 0; hop < 2 && proto != 6 && proto != 17 && proto != 59; ++hop) {
            if (recvLen < offset + 2) return false;
            proto = reinterpret_cast<const UINT8*>(packet)[offset];
            const UINT extLen = static_cast<UINT>(reinterpret_cast<const UINT8*>(packet)[offset + 1]) * 8;
            if (extLen == 0) return false;
            offset += extLen;
        }
        if (proto == 6 && recvLen >= offset + sizeof(TcpHdr)) {
            const auto* tcp = reinterpret_cast<const TcpHdr*>(packet + offset);
            out.portA = Ntohs(tcp->SrcPort);
            out.portB = Ntohs(tcp->DstPort);
            out.proto = 6;
            return true;
        }
        if (proto == 17 && recvLen >= offset + sizeof(UdpHdr)) {
            const auto* udp = reinterpret_cast<const UdpHdr*>(packet + offset);
            out.portA = Ntohs(udp->SrcPort);
            out.portB = Ntohs(udp->DstPort);
            out.proto = 17;
            return true;
        }
        return false;
    }
    return false;
}

std::shared_ptr<WinDivertShaper::PidCounters> WinDivertShaper::GetPidCounters(DWORD pid) {
    std::lock_guard<std::mutex> lk(m_pidMu);
    auto it = m_pidCounters.find(pid);
    if (it != m_pidCounters.end()) return it->second;
    auto counters = std::make_shared<PidCounters>();
    m_pidCounters[pid] = counters;
    return counters;
}

bool WinDivertShaper::ApplyRule(const ShapedRule& rule, std::string& errorOut) {
    if (!m_enforcing.load()) {
        errorOut = "WinDivert nicht initialisiert";
        return false;
    }

    auto ctx = std::make_shared<RuleContext>();
    ctx->rule = rule;
    ctx->block.store(rule.block);
    ctx->down.SetRate(static_cast<double>(rule.downBps));
    ctx->up.SetRate(static_cast<double>(rule.upBps));

    // FLOW-Handles pro PID (Filter: processId == <pid>) fuer 5-Tupel->Regel-Mapping.
    for (DWORD pid : rule.pids) {
        char filter[64];
        std::snprintf(filter, sizeof(filter), "processId == %lu", static_cast<unsigned long>(pid));
        HANDLE h = m_open(filter, WD_LAYER_FLOW, 0, 0);
        if (h == INVALID_HANDLE_VALUE) {
            // Ohne Admin/Treiber schlaegt das fehl -> Regel trotzdem fuehren.
            continue;
        }
        ctx->flowHandles.push_back(h);
        ctx->threads.emplace_back([this, ctx, h] { FlowThreadProc(ctx, h); });
    }

    {
        std::lock_guard<std::mutex> lk(m_rulesMu);
        m_rules[rule.id] = ctx;
    }
    errorOut.clear();
    return true;
}

void WinDivertShaper::FlowThreadProc(std::shared_ptr<RuleContext> ctx, HANDLE handle) {
    alignas(8) WdAddress addr;
    CHAR eventBuf[64];
    UINT recvLen = 0;

    while (true) {
        recvLen = 0;
        if (!m_recv(handle, eventBuf, sizeof(eventBuf), &addr, &recvLen, nullptr)) {
            break; // Handle geschlossen oder Fehler -> Thread endet.
        }
        const int event = addr.Flags.Event;
        if (event == WD_EVENT_FLOW_ESTABLISHED || event == WD_EVENT_FLOW_DELETED) {
            const auto& f = addr.Data.Flow;
            FiveTuple t;
            t.proto = f.Protocol;
            std::copy(f.LocalAddr, f.LocalAddr + 4, std::begin(t.addrA));
            t.portA = f.LocalPort;
            std::copy(f.RemoteAddr, f.RemoteAddr + 4, std::begin(t.addrB));
            t.portB = f.RemotePort;

            if (event == WD_EVENT_FLOW_DELETED) {
                std::lock_guard<std::mutex> lk(m_flowsMu);
                m_flows.erase(Canonicalize(t));
                continue;
            }

            FlowBinding binding;
            binding.ruleId = ctx->rule.id;
            binding.pid = f.ProcessId;
            std::copy(f.LocalAddr, f.LocalAddr + 4, std::begin(binding.localAddr));
            binding.localPort = f.LocalPort;
            std::copy(f.RemoteAddr, f.RemoteAddr + 4, std::begin(binding.remoteAddr));
            binding.remotePort = f.RemotePort;
            binding.proto = f.Protocol;

            std::lock_guard<std::mutex> lk(m_flowsMu);
            m_flows[Canonicalize(t)] = binding;
        }
    }
}

void WinDivertShaper::NetThreadProc() {
    std::vector<CHAR> packet(65536);
    alignas(8) WdAddress addr;
    int consecutiveErrors = 0;
    m_netAlive.store(true);

    while (!m_netStop.load()) {
        HANDLE handle;
        {
            std::lock_guard<std::mutex> lk(m_netMu);
            handle = m_netHandle;
        }
        if (handle == INVALID_HANDLE_VALUE) break;

        UINT recvLen = static_cast<UINT>(packet.size());
        if (!m_recv(handle, packet.data(), static_cast<UINT>(packet.size()), &addr, &recvLen, nullptr)) {
            const DWORD err = GetLastError();
            // Geplanter Stopp: UndoAll/Reactivate hat das Handle geschlossen
            // (WinDivert meldet ERROR_OPERATION_ABORTED / ERROR_INVALID_HANDLE).
            if (m_netStop.load() || err == ERROR_OPERATION_ABORTED ||
                err == ERROR_INVALID_HANDLE || err == ERROR_NO_DATA ||
                err == ERROR_PIPE_NOT_CONNECTED) {
                break;
            }
            // Unerwarteter Fehler: kurz backoffen; bleibt er bestehen, ist der
            // Abfangpunkt tot -> m_enforcing ablegen, damit trulyEnforcing
            // ehrlich false bleibt (kein "Fake-Enforcing" mit totem Thread).
            if (++consecutiveErrors >= 50) {
                m_enforcing.store(false);
                break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
            continue;
        }
        consecutiveErrors = 0;

        FiveTuple t;
        bool isIp = false;
        const bool parsed = ParseTuple(packet.data(), recvLen, t, isIp);

        bool drop = false;
        // Richtung fuer nicht zuordenbare Pakete: WinDivert-Outbound-Flag.
        bool outbound = addr.Flags.Outbound != 0;

        if (parsed && isIp) {
            FlowBinding binding;
            bool found = false;
            {
                std::lock_guard<std::mutex> lk(m_flowsMu);
                auto it = m_flows.find(Canonicalize(t));
                if (it != m_flows.end()) {
                    binding = it->second;
                    found = true;
                }
            }
            if (found) {
                outbound = AddrsEqual(t.addrA, binding.localAddr) && t.portA == binding.localPort;

                // Per-Prozess-Telemetrie: kumulative Bytes zaehlen (auch bei Drosselung).
                if (binding.pid != 0) {
                    auto counters = GetPidCounters(binding.pid);
                    if (outbound) counters->up.fetch_add(recvLen);
                    else counters->down.fetch_add(recvLen);
                }

                std::shared_ptr<RuleContext> ctx;
                {
                    std::lock_guard<std::mutex> lk(m_rulesMu);
                    auto it = m_rules.find(binding.ruleId);
                    if (it != m_rules.end()) ctx = it->second;
                }
                if (ctx) {
                    if (ctx->block.load()) {
                        drop = true; // Kill-Switch.
                        ctx->droppedPackets.fetch_add(1);
                    } else if (!ctx->suspended.load()) {
                        TokenBucket& bucket = outbound ? ctx->up : ctx->down;
                        if (bucket.TryConsume(recvLen)) {
                            ctx->passedBytes.fetch_add(recvLen);
                        } else if (m_failClosed) {
                            drop = true;
                            ctx->droppedPackets.fetch_add(1);
                        } else {
                            ctx->exceededBytes.fetch_add(recvLen); // fail-open: durchlassen.
                        }
                    }
                    // suspended (Zeitplan/Quota): ohne rule-Bucket durchlassen.
                }
            }
        }

        // Globales PC-Gesamtlimit gilt zusaetzlich fuer alle durchgelassenen IP-Pakete.
        if (!drop && m_hasGlobal.load() && isIp) {
            TokenBucket& gbucket = outbound ? m_globalUp : m_globalDown;
            if (!gbucket.TryConsume(recvLen)) {
                if (m_failClosed) drop = true;
                else m_globalExceeded.fetch_add(recvLen);
            }
        }

        if (!drop) {
            UINT sendLen = 0;
            std::lock_guard<std::mutex> lk(m_netMu);
            if (m_netHandle != INVALID_HANDLE_VALUE) {
                m_send(m_netHandle, packet.data(), recvLen, &addr, &sendLen, nullptr);
            }
        }
    }
    m_netAlive.store(false); // Thread beendet => Filter nicht mehr aktiv.
}

void WinDivertShaper::SetSuspended(const std::string& id, bool suspended) {
    std::lock_guard<std::mutex> lk(m_rulesMu);
    auto it = m_rules.find(id);
    if (it != m_rules.end()) it->second->suspended.store(suspended);
}

bool WinDivertShaper::SetGlobal(uint64_t downBps, uint64_t upBps, std::string& errorOut) {
    if (!m_enforcing.load()) {
        errorOut = "WinDivert nicht aktiv";
        return false;
    }
    if (downBps == 0 && upBps == 0) {
        ClearGlobal();
        errorOut.clear();
        return true;
    }
    m_globalDown.SetRate(static_cast<double>(downBps));
    m_globalUp.SetRate(static_cast<double>(upBps));
    m_hasGlobal.store(true);
    errorOut.clear();
    return true;
}

void WinDivertShaper::ClearGlobal() {
    m_hasGlobal.store(false);
}

void WinDivertShaper::RemoveFlowsForRule(const std::string& ruleId) {
    std::lock_guard<std::mutex> lk(m_flowsMu);
    for (auto it = m_flows.begin(); it != m_flows.end();) {
        if (it->second.ruleId == ruleId) it = m_flows.erase(it);
        else ++it;
    }
}

bool WinDivertShaper::RemoveRule(const std::string& id, std::string& errorOut) {
    std::shared_ptr<RuleContext> ctx;
    {
        std::lock_guard<std::mutex> lk(m_rulesMu);
        auto it = m_rules.find(id);
        if (it == m_rules.end()) {
            errorOut = "Regel unbekannt: " + id;
            return false;
        }
        ctx = it->second;
        m_rules.erase(it);
    }

    for (HANDLE h : ctx->flowHandles) m_close(h);
    ctx->flowHandles.clear();
    for (auto& th : ctx->threads) th.join();

    RemoveFlowsForRule(id);
    errorOut.clear();
    return true;
}

void WinDivertShaper::UndoAll() {
    // 1) Net-Thread + NETWORK-Handle schliessen (entblockt Recv).
    {
        std::lock_guard<std::mutex> lk(m_netMu);
        m_netStop.store(true);
        if (m_netHandle != INVALID_HANDLE_VALUE) {
            m_close(m_netHandle);
            m_netHandle = INVALID_HANDLE_VALUE;
        }
    }
    if (m_netThread.joinable()) m_netThread.join();
    m_netAlive.store(false); // deterministisch, auch wenn der Thread schon lief.

    // 2) Alle Regel-Contexts (FLOW-Handles + Threads) abbauen.
    std::unordered_map<std::string, std::shared_ptr<RuleContext>> all;
    {
        std::lock_guard<std::mutex> lk(m_rulesMu);
        all.swap(m_rules);
    }
    for (auto& kv : all) {
        auto ctx = kv.second;
        for (HANDLE h : ctx->flowHandles) m_close(h);
        ctx->flowHandles.clear();
        for (auto& th : ctx->threads) th.join();
        RemoveFlowsForRule(kv.first);
    }

    {
        std::lock_guard<std::mutex> lk(m_flowsMu);
        m_flows.clear();
    }
    m_hasGlobal.store(false);
    m_enforcing.store(false);
}

bool WinDivertShaper::Reactivate(std::string& errorOut) {
    if (!m_dll) {
        errorOut = "WinDivert.dll nicht geladen";
        return false;
    }
    if (m_enforcing.load()) {
        errorOut.clear();
        return true;
    }
    std::lock_guard<std::mutex> lk(m_netMu);
    m_netHandle = m_open("true", WD_LAYER_NETWORK, 0, 0);
    if (m_netHandle == INVALID_HANDLE_VALUE) {
        errorOut = "WinDivert NETWORK-Handle bei Reaktivierung nicht geoeffnet "
                   "(Adminrechte/Treiber-Status pruefen).";
        return false;
    }
    m_netStop.store(false);
    m_netThread = std::thread([this] { NetThreadProc(); });
    m_enforcing.store(true);
    errorOut.clear();
    return true;
}

std::string WinDivertShaper::PidStatsJson() const {
    std::vector<std::pair<DWORD, std::pair<uint64_t, uint64_t>>> snapshot;
    {
        std::lock_guard<std::mutex> lk(m_pidMu);
        snapshot.reserve(m_pidCounters.size());
        for (const auto& kv : m_pidCounters) {
            snapshot.emplace_back(kv.first,
                                  std::make_pair(kv.second->down.load(), kv.second->up.load()));
        }
    }
    std::string out = "[";
    for (size_t i = 0; i < snapshot.size(); ++i) {
        if (i) out += ",";
        out += "{\"pid\":" + std::to_string(snapshot[i].first) +
               ",\"down\":" + std::to_string(snapshot[i].second.first) +
               ",\"up\":" + std::to_string(snapshot[i].second.second) + "}";
    }
    out += "]";
    return out;
}

std::string WinDivertShaper::ComponentHashesJson() const {
    std::string out = "{";
    out += "\"dll\":\"" + m_dllSha + "\"";
    if (!m_sysSha.empty()) out += ",\"sys\":\"" + m_sysSha + "\"";
    if (!m_expectDllSha.empty()) out += ",\"expectedDll\":\"" + m_expectDllSha + "\"";
    if (!m_expectSysSha.empty()) out += ",\"expectedSys\":\"" + m_expectSysSha + "\"";
    out += "}";
    return out;
}

// ------------------------------------------------------------------ Preflight

extern "C" BOOL WINAPI IsUserAnAdmin();

namespace {

std::string ToNarrowUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()),
                                        nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(len), '\0');
    if (len > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()),
                                     s.data(), len, nullptr, nullptr);
    return s;
}

} // namespace

bool VerifyAuthenticodeSignature(const std::wstring& path) {
    if (path.empty()) return false;
    WINTRUST_FILE_INFO fileInfo = {};
    fileInfo.cbStruct = sizeof(fileInfo);
    fileInfo.pcwszFilePath = path.c_str();

    WINTRUST_DATA wd = {};
    wd.cbStruct = sizeof(wd);
    wd.dwUIChoice = WTD_UI_NONE;
    wd.fdwRevocationChecks = WTD_REVOKE_NONE; // offline-tauglich (kein CRL-Download)
    wd.dwUnionChoice = WTD_CHOICE_FILE;
    wd.pFile = &fileInfo;
    wd.dwStateAction = 0; // nur pruefen, kein Zertifikat-Cache

    GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    const LONG result = WinVerifyTrust(nullptr, &action, &wd);
    return result == S_OK;
}

DriverPreflight RunDriverPreflight(const std::string& expectDllSha256,
                                   const std::string& expectSysSha256,
                                   bool requireSigned) {
    DriverPreflight p;
    p.expectedDllSha256 = expectDllSha256;
    p.expectedSysSha256 = expectSysSha256;
    p.requireSigned = requireSigned;
    p.admin = IsUserAnAdmin() != 0;

    HMODULE dll = LoadLibraryA("WinDivert.dll");
    if (!dll) {
        p.code = "wd_dll_missing";
        p.reason = "WinDivert.dll nicht gefunden. WinDivert 2.x installieren (DLL + Treiber) "
                   "oder Test-Signing-Modus aktivieren (bcdedit /set testsigning on).";
        return p;
    }
    p.dllFound = true;

    CHAR dllPathA[MAX_PATH] = {};
    GetModuleFileNameA(dll, dllPathA, MAX_PATH);
    const std::wstring dllW = ToWideLocal(std::string(dllPathA));
    p.dllPath = ToNarrowUtf8(dllW);
    p.dllSha256 = Sha256FileHex(dllW);

    // WinDivert64.sys: zuerst neben der DLL, sonst neben der Shaper-EXE.
    std::filesystem::path sysPath = std::filesystem::path(dllW).parent_path() / L"WinDivert64.sys";
    if (!std::filesystem::exists(sysPath)) {
        CHAR exeA[MAX_PATH] = {};
        GetModuleFileNameA(nullptr, exeA, MAX_PATH);
        sysPath = std::filesystem::path(ToWideLocal(std::string(exeA))).parent_path() / L"WinDivert64.sys";
    }
    if (!std::filesystem::exists(sysPath)) {
        FreeLibrary(dll);
        p.code = "wd_sys_missing";
        p.reason = "WinDivert64.sys wurde nicht gefunden (nicht neben WinDivert.dll noch neben der "
                   "Shaper-EXE). Vollstaendige WinDivert-Installation erforderlich.";
        return p;
    }
    p.sysPath = ToNarrowUtf8(sysPath.wstring());
    p.sysSha256 = Sha256FileHex(sysPath);

    // Hash-Gate (fail-closed): abweichender Soll-Hash => DLL wird nicht verwendet.
    const bool dllMismatch = !p.expectedDllSha256.empty() &&
                             !ShaEqualsIgnoreCase(p.dllSha256, p.expectedDllSha256);
    const bool sysMismatch = !p.expectedSysSha256.empty() &&
                             !ShaEqualsIgnoreCase(p.sysSha256, p.expectedSysSha256);
    p.hashOk = !dllMismatch && !sysMismatch;
    if (!p.hashOk) {
        FreeLibrary(dll);
        p.code = dllMismatch ? "wd_hash_mismatch_dll" : "wd_hash_mismatch_sys";
        p.reason = dllMismatch
                       ? "SHA-256 von WinDivert.dll weicht von expectedDllSha256 (config.json) ab. "
                         "Laden verweigert (Fail-Closed)."
                       : "SHA-256 von WinDivert64.sys weicht von expectedSysSha256 (config.json) ab. "
                         "Laden verweigert (Fail-Closed).";
        return p;
    }

    // Signatur-Gate: Authenticode (WinVerifyTrust) fuer DLL + SYS.
    p.dllSigned = VerifyAuthenticodeSignature(dllW);
    p.sysSigned = VerifyAuthenticodeSignature(sysPath);
    p.signatureOk = !requireSigned || (p.dllSigned && p.sysSigned);
    if (!p.signatureOk) {
        FreeLibrary(dll);
        p.code = "wd_unsigned_driver";
        p.reason = "WinDivert-Komponenten sind nicht (vertrauenswuerdig) signiert (dllSigned=" +
                   std::string(p.dllSigned ? "true" : "false") + ", sysSigned=" +
                   std::string(p.sysSigned ? "true" : "false") + "). Fuer Test-signierte Treiber "
                   "\"requireSignedDriver\": false in config.json setzen.";
        return p;
    }

    // Treiberbereit-Status: REFLECT-Handle oeffnen (guenstiger Probe-Aufruf).
    const auto openFn = reinterpret_cast<FnWinDivertOpen>(GetProcAddress(dll, "WinDivertOpen"));
    const auto closeFn = reinterpret_cast<FnWinDivertClose>(GetProcAddress(dll, "WinDivertClose"));
    if (openFn && closeFn) {
        HANDLE probe = openFn("true", WD_LAYER_REFLECT, 0, 0);
        if (probe != INVALID_HANDLE_VALUE) {
            p.driverReady = true;
            closeFn(probe);
        }
    }
    if (!p.driverReady) {
        FreeLibrary(dll);
        p.code = "wd_driver_not_ready";
        p.reason = "WinDivert-Treiber nicht bereit (Adminrechte? Dienst gestoppt? Test-Signing?).";
        return p;
    }

    FreeLibrary(dll);
    p.code.clear();
    p.reason = std::string("Preflight OK: DLL + Treiber geprueft (Hash ") +
               (p.expectedDllSha256.empty() ? "gemessen, kein Soll-Wert gesetzt" : "gegen Soll-Wert geprueft") +
               ", Signatur OK" + (p.admin ? ", Adminrechte vorhanden" : ", ACHTUNG: ohne Adminrechte") + ").";
    return p;
}

std::string PreflightJson(const DriverPreflight& p) {
    JsonOut o;
    o("ok", p.code.empty())
     ("code", p.code)
     ("reason", p.reason)
     ("admin", p.admin)
     ("dllFound", p.dllFound)
     ("dllPath", p.dllPath)
     ("dllSha256", p.dllSha256)
     ("sysPath", p.sysPath)
     ("sysSha256", p.sysSha256)
     ("expectedDllSha256", p.expectedDllSha256)
     ("expectedSysSha256", p.expectedSysSha256)
     ("requireSigned", p.requireSigned)
     ("hashOk", p.hashOk)
     ("dllSigned", p.dllSigned)
     ("sysSigned", p.sysSigned)
     ("signatureOk", p.signatureOk)
     ("driverReady", p.driverReady)
     ("netHandleOpen", p.netHandleOpen);
    return o.Dump();
}

} // namespace limitssenet