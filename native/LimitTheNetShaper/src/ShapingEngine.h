#pragma once
// Regel-Engine des Shapers: nimmt JSON-Befehle vom Pipe-Server entgegen,
// loest Ziel-EXE + Kindprozesse auf (ProcessTree), verwaltet Token-Buckets
// und delegiert das eigentliche Shaping an IShaper (WinDivert oder Monitor).
//
// Befehle (action): ping, apply/rule.apply, update/rule.update,
//                   remove/rule.remove, undo.all, stats
// Journal-Events:   start, attach, limit.set, limit.clear, error, shutdown
#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>
#include <Windows.h>

#include "IShaper.h"
#include "Json.h"
#include "Journal.h"
#include "TokenBucket.h"

namespace limitssenet {

struct EngineConfig {
    std::string mode = "fail-open"; // "fail-open" | "fail-closed"
    std::string shaper = "auto";    // "auto" | "windivert" | "monitor"
    std::wstring pipeName = L"LimitTheNet.Shaper";
    std::wstring dataDir;           // Repo-lokaler Datenordner (quota-state.json, usage.jsonl)
    std::string expectDllSha256;    // optional: SHA-256-Sollwert fuer WinDivert.dll
    std::string expectSysSha256;    // optional: SHA-256-Sollwert fuer WinDivert64.sys
    bool requireSignedDriver = true; // Authenticode-Pflicht; false nur fuer Test-Signing
};

class ShapingEngine {
public:
    static const char* Version();

    ShapingEngine(Journal& journal, const EngineConfig& cfg);
    ~ShapingEngine();

    bool Start(std::string& errorOut);
    void Stop();

    /// Verarbeitet einen Pipe-Request, liefert den Response-Body (JSON-String).
    std::string HandleCommand(const JsonValue& request, std::string& errorOut);

private:
    struct ActiveRule {
        std::string id;
        std::wstring exePath;
        std::string processName;
        uint64_t downBps = 0;
        uint64_t upBps = 0;
        int dscp = 0;
        bool block = false;
        std::vector<DWORD> pids;
        bool enforced = false;
        std::string appliedUtc;
        // Tages-Quota (Bytes; 0 = aus). Baseline = kumulativer Stand zum Tagesbeginn.
        uint64_t quotaDownBytes = 0;
        uint64_t quotaUpBytes = 0;
        uint64_t quotaDownBaseline = 0;
        uint64_t quotaUpBaseline = 0;
        // Zeitplan (Minuten seit Mitternacht lokal; -1 = aus).
        int schedFromMin = -1;
        int schedToMin = -1;
        bool suspendedNow = false;
        std::string suspendReason;
        TokenBucket down;
        TokenBucket up;
    };

    std::string CmdPing(const JsonValue& req);
    std::string CmdApply(const JsonValue& req, bool isUpdate);
    std::string CmdRemove(const JsonValue& req);
    std::string CmdUndoAll(const JsonValue& req);
    std::string CmdStats(const JsonValue& req);
    std::string CmdGlobalSet(const JsonValue& req);
    std::string CmdGlobalClear(const JsonValue& req);
    std::string CmdPause(const JsonValue& req);
    std::string CmdResume(const JsonValue& req);
    std::string CmdQuotaReset(const JsonValue& req);
    std::string CmdPreflight(const JsonValue& req);
    void WatchLoop();

    // Quota-/Zeitplan-Helfer.
    static int ParseHhMm(const std::string& hhmm);
    static std::string LocalDateStr();
    static bool OutsideSchedule(const ActiveRule& r);
    bool QuotaHit(const ActiveRule& r) const;
    void LoadQuotaState();
    void SaveQuotaState();
    void WriteUsageSample();

    Journal& m_journal;
    EngineConfig m_cfg;
    std::unique_ptr<IShaper> m_shaper;
    std::mutex m_mu;
    std::unordered_map<std::string, ActiveRule> m_rules;
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_paused{false};
    std::atomic<bool> m_hasGlobal{false};
    std::atomic<uint64_t> m_globalDownBps{0};
    std::atomic<uint64_t> m_globalUpBps{0};
    std::thread m_watcher;
    std::chrono::steady_clock::time_point m_started = std::chrono::steady_clock::now();
    std::chrono::steady_clock::time_point m_lastUsage = std::chrono::steady_clock::now();
    std::string m_quotaDate; // lokales Datum (JJJJMMTT) des Quota-Stands.
};

} // namespace limitssenet
