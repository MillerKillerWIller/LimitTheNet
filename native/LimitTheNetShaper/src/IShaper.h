#pragma once
// Klare Schnittstelle zwischen Regel-Engine und Shaping-Pfad.
//
// Implementierungen:
//   MonitorShaper     - Zaehlung/Stats ohne Paketeingriff (laeuft immer; Fail-Open-Basis).
//   WinDivertShaper   - echtes Packet-Shaping ueber WinDivert (FLOW-Layer fuer PID->5-Tupel,
//                       NETWORK-Layer fuer Token-Bucket-Drossel). Lauft nur, wenn
//                       WinDivert.dll + (test-signierter) Treiber verfuegbar sind.
//
// Fail-Verhalten liegt bei der Engine: bei fehlendem Shaper wird either
// fail-open (Regel akzeptiert, enforced=false) oder fail-closed (Ablehnung)
// gemäss config "mode".
#include <string>
#include <vector>
#include <cstdint>
#include <Windows.h>

namespace limitssenet {

struct ShapedRule {
    std::string id;
    std::wstring exePath;
    std::string processName;
    uint64_t downBps = 0;
    uint64_t upBps = 0;
    int dscp = 0;
    bool block = false; // Kill-Switch: alle Pakete der Ziel-PIDs droppen.
    std::vector<DWORD> pids; // Ziel-EXE + Kindprozesse (ProcessTree.ResolveTree)
};

struct ShaperStatus {
    bool available = false;
    std::string reason;
};

class IShaper {
public:
    virtual ~IShaper() = default;

    virtual std::string Name() const = 0;

    /// Initialisiert den Pfad (DLL-Load, Treiber-Check). Fehler -> available=false + reason.
    virtual ShaperStatus Initialize(std::string& errorOut) = 0;

    virtual bool ApplyRule(const ShapedRule& rule, std::string& errorOut) = 0;
    virtual bool RemoveRule(const std::string& id, std::string& errorOut) = 0;
    virtual void UndoAll() = 0;

    /// true = packets werden wirklich begrenzt; false = nur Monitoring/Markierung.
    virtual bool IsEnforcing() const = 0;

    /// Regel vorübergehend ohne Wirkung schalten (Zeitplan/Quota/Pause); Pakete gehen durch.
    virtual void SetSuspended(const std::string& id, bool suspended) {
        (void)id; (void)suspended;
    }

    /// Globales PC-Gesamtlimit zusaetzlich zu den Pro-App-Regeln (0 = unbegrenzt je Richtung).
    virtual bool SetGlobal(uint64_t downBps, uint64_t upBps, std::string& errorOut) {
        (void)downBps; (void)upBps;
        errorOut = "Shaper unterstuetzt kein globales Limit";
        return false;
    }
    virtual void ClearGlobal() {}

    /// Nach UndoAll (z. B. "Pause fuer Spiele") Shaping-Pfad wieder aktivieren.
    virtual bool Reactivate(std::string& errorOut) {
        errorOut = "Reaktivierung nicht unterstuetzt";
        return false;
    }

    /// Kumulative Bytes pro PID als rohes JSON-Array: [{"pid":N,"down":D,"up":U},...]
    virtual std::string PidStatsJson() const { return "[]"; }

    /// Hash-Infos geladener Komponenten (WinDivert.dll/.sys) als rohes JSON-Objekt.
    virtual std::string ComponentHashesJson() const { return "{}"; }
};

} // namespace limitssenet
