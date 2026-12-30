#include "ShapingEngine.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <sstream>

#include <winsock2.h> // AF_INET
#include <ws2tcpip.h>
#include <iphlpapi.h>

#include "MonitorShaper.h"
#include "ProcessTree.h"
#include "WinDivertShaper.h"

namespace limitssenet {

namespace {

/// Kleiner Helper: {"error":"..."} fuer Journal-Aufrufe.
std::string JErr(const std::string& msg) {
    JsonOut o;
    o("error", msg);
    return o.Dump();
}

std::string UtcNowIso() {
    SYSTEMTIME st;
    GetSystemTime(&st);
    char buf[40];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02dZ",
                  st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return buf;
}

std::wstring ToWide(const std::string& s) {
    if (s.empty()) return {};
    int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(len), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), len);
    return w;
}

std::string ToNarrow(const std::wstring& w) {
    if (w.empty()) return {};
    int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(len), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), len, nullptr, nullptr);
    return s;
}

} // namespace

const char* ShapingEngine::Version() { return "1.0.0"; }

ShapingEngine::ShapingEngine(Journal& journal, const EngineConfig& cfg)
    : m_journal(journal), m_cfg(cfg) {}

ShapingEngine::~ShapingEngine() {
    Stop();
}

bool ShapingEngine::Start(std::string& errorOut) {
    // Repo-lokaler Datenordner (quota-state.json, usage.jsonl) sicherstellen.
    if (!m_cfg.dataDir.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(m_cfg.dataDir, ec);
    }
    LoadQuotaState();

    // Shaper-Pfad waehlen.
    std::string initError;
    if (m_cfg.shaper == "windivert" || m_cfg.shaper == "auto") {
        auto wd = std::make_unique<WinDivertShaper>(m_cfg.mode == "fail-closed",
                                                    m_cfg.expectDllSha256, m_cfg.expectSysSha256,
                                                    m_cfg.requireSignedDriver);
        const ShaperStatus st = wd->Initialize(initError);
        if (st.available) {
            // Hash-Protokoll der geladenen WinDivert-Komponenten (Audit).
            m_journal.Write("windivert.hashes", wd->ComponentHashesJson());
            m_shaper = std::move(wd);
        } else if (m_cfg.shaper == "windivert") {
            errorOut = "WinDivert-Shaper gewuenscht, aber nicht verfuegbar: " + initError;
            m_journal.Write("error", JErr(errorOut));
            return false;
        } else {
            m_journal.Write("error", JErr("WinDivert nicht verfuegbar, fallback monitor: " + initError));
        }
    }
    if (!m_shaper) {
        m_shaper = std::make_unique<MonitorShaper>();
        std::string monitorError;
        m_shaper->Initialize(monitorError);
    }

    m_running.store(true);
    m_watcher = std::thread([this] { WatchLoop(); });
    errorOut.clear();
    return true;
}

void ShapingEngine::Stop() {
    if (!m_running.exchange(false)) return;
    if (m_watcher.joinable()) m_watcher.join();
    if (m_shaper) m_shaper->UndoAll();
    SaveQuotaState();
}

// ---------------------------------------------------------------- Commands

std::string ShapingEngine::HandleCommand(const JsonValue& request, std::string& errorOut) {
    const std::string action = request.GetString("action");

    if (action == "ping") return CmdPing(request);
    if (action == "apply" || action == "rule.apply") return CmdApply(request, false);
    if (action == "update" || action == "rule.update") return CmdApply(request, true);
    if (action == "remove" || action == "rule.remove") return CmdRemove(request);
    if (action == "undo.all" || action == "undoAll" || action == "undo_all") return CmdUndoAll(request);
    if (action == "stats") return CmdStats(request);
    if (action == "global.set" || action == "globalSet") return CmdGlobalSet(request);
    if (action == "global.clear" || action == "globalClear") return CmdGlobalClear(request);
    if (action == "pause") return CmdPause(request);
    if (action == "resume") return CmdResume(request);
    if (action == "quota.reset" || action == "quotaReset") return CmdQuotaReset(request);
    if (action == "preflight") return CmdPreflight(request);

    errorOut = "Unbekannte action: " + action;
    JsonOut out;
    out("ok", false)("message", errorOut);
    return out.Dump();
}

std::string ShapingEngine::CmdPing(const JsonValue& req) {
    JsonOut out;
    out("ok", true)("message", "pong")("version", Version())
       ("shaper", m_shaper ? m_shaper->Name() : "none")
       ("enforcing", m_shaper && m_shaper->IsEnforcing())
       ("paused", m_paused.load())
       ("hasGlobal", m_hasGlobal.load())
       ("mode", m_cfg.mode);
    {
        std::lock_guard<std::mutex> lk(m_mu);
        out("rules", static_cast<int>(m_rules.size()));
    }
    return out.Dump();
}

std::string ShapingEngine::CmdApply(const JsonValue& req, bool isUpdate) {
    const JsonValue* rule = req.Find("rule");
    if (!rule || rule->kind != JsonKind::Object) {
        JsonOut out;
        out("ok", false)("message", "Feld 'rule' fehlt");
        return out.Dump();
    }

    std::string id = rule->GetString("id");
    if (id.empty()) id = "{engine-generated}";
    const std::string processName = rule->GetString("name");
    const std::wstring exePath = ToWide(rule->GetString("path"));
    const int64_t downBps = rule->GetInt64("downBps");
    const int64_t upBps = rule->GetInt64("upBps");
    const int dscp = static_cast<int>(rule->GetInt64("dscp"));
    const bool block = rule->Has("block") && rule->GetBool("block");
    const double quotaDownMB = rule->Has("quotaDownMB") ? rule->GetNumber("quotaDownMB") : 0.0;
    const double quotaUpMB = rule->Has("quotaUpMB") ? rule->GetNumber("quotaUpMB") : 0.0;
    const std::string schedFrom = rule->GetString("schedFrom");
    const std::string schedTo = rule->GetString("schedTo");

    if (exePath.empty()) {
        JsonOut out;
        out("ok", false)("message", "rule.path fehlt");
        return out.Dump();
    }
    if (downBps <= 0 && upBps <= 0 && !block) {
        JsonOut out;
        out("ok", false)("message", "Mindestens ein Limit (downBps/upBps) muss > 0 sein oder block=true");
        return out.Dump();
    }

    // Prozessbaum aufloesen (Ziel-EXE + Kindprozesse).
    std::vector<DWORD> pids = ProcessTree::ResolveTree(exePath);

    // Vorhandene Regel mit derselben ID ersetzen (update-Semantik).
    {
        std::lock_guard<std::mutex> lk(m_mu);
        auto it = m_rules.find(id);
        if (it != m_rules.end()) {
            std::string removeError;
            if (m_shaper) m_shaper->RemoveRule(id, removeError);
            m_rules.erase(it);
        }
    }

    ShapedRule sr;
    sr.id = id;
    sr.exePath = exePath;
    sr.processName = processName;
    sr.downBps = static_cast<uint64_t>(downBps > 0 ? downBps : 0);
    sr.upBps = static_cast<uint64_t>(upBps > 0 ? upBps : 0);
    sr.dscp = dscp;
    sr.block = block;
    sr.pids = pids;

    bool enforced = false;
    std::string shaperError;
    if (m_shaper) {
        enforced = m_shaper->ApplyRule(sr, shaperError);
    }
    if (!enforced && m_cfg.mode == "fail-closed") {
        // Fail-Closed: Regel ablehnen, kein Limit ohne echtes Shaping.
        m_journal.Write("error", JErr("fail-closed: apply abgelehnt (" +
                                      (shaperError.empty() ? std::string("Shaper nicht enforced") : shaperError) + ")"));
        JsonOut out;
        out("ok", false)("backendId", id)
           ("message", "Fail-Closed: Shaping nicht verfuegbar (" +
                           (shaperError.empty() ? std::string("kein enforced Pfad") : shaperError) + ")")
           ("enforced", false);
        return out.Dump();
    }

    {
        std::lock_guard<std::mutex> lk(m_mu);
        ActiveRule& ar = m_rules[id]; // in place bauen (TokenBucket ist nicht movable)
        ar.id = id;
        ar.exePath = exePath;
        ar.processName = processName;
        ar.downBps = sr.downBps;
        ar.upBps = sr.upBps;
        ar.dscp = dscp;
        ar.pids = pids;
        ar.enforced = enforced;
        ar.appliedUtc = UtcNowIso();
        ar.block = block;
        ar.quotaDownBytes = quotaDownMB > 0 ? static_cast<uint64_t>(quotaDownMB * 1.0E+6) : 0;
        ar.quotaUpBytes = quotaUpMB > 0 ? static_cast<uint64_t>(quotaUpMB * 1.0E+6) : 0;
        ar.quotaDownBaseline = 0; // Neue Regel: Tages-Quota startet bei 0.
        ar.quotaUpBaseline = 0;
        ar.schedFromMin = ParseHhMm(schedFrom);
        ar.schedToMin = ParseHhMm(schedTo);
        ar.suspendedNow = false;
        ar.suspendReason.clear();
        ar.down.SetRate(static_cast<double>(sr.downBps));
        ar.up.SetRate(static_cast<double>(sr.upBps));
    }
    SaveQuotaState();

    // Journal: attach (PID-Aufloesung) + limit.set.
    {
        JsonOut attach;
        attach("ruleId", id)("process", processName)("path", ToNarrow(exePath))
             ("pidCount", static_cast<int>(pids.size()));
        std::string pidList;
        for (size_t i = 0; i < pids.size(); ++i) {
            if (i) pidList += ",";
            pidList += std::to_string(pids[i]);
        }
        attach.Raw("pids", "[" + pidList + "]");
        m_journal.Write("attach", attach);
    }
    {
        JsonOut set;
        set("ruleId", id)("process", processName)("path", ToNarrow(exePath))
           ("downBps", static_cast<int64_t>(sr.downBps))("upBps", static_cast<int64_t>(sr.upBps))
           ("dscp", dscp)("block", block)
           ("quotaDownMB", quotaDownMB)("quotaUpMB", quotaUpMB)
           ("schedFrom", schedFrom)("schedTo", schedTo)
           ("enforced", enforced)("update", isUpdate);
        m_journal.Write("limit.set", set);
    }
    if (!shaperError.empty()) {
        m_journal.Write("error", JErr("shaper warnung: " + shaperError));
    }

    // Ehrliche Unterscheidung: Regel uebernommen vs. wirklich erzwungen (Treiber aktiv).
    const bool trulyEnforcing = enforced && m_shaper && m_shaper->IsEnforcing();
    JsonOut out;
    out("ok", true)("backendId", id)
       ("message", trulyEnforcing
                       ? "Regel angewendet (echtes Shaping aktiv)"
                       : (enforced
                              ? "Regel uebernommen; Shaper zaehlt/markiert nur (kein Treiber aktiv) - NICHT erzwungen"
                              : "Regel uebernommen, aber NICHT enforced (kein Treiber/Shaper verfuegbar)"))
       ("enforced", enforced)("trulyEnforcing", trulyEnforcing)("pids", static_cast<int>(pids.size()));
    return out.Dump();
}

std::string ShapingEngine::CmdRemove(const JsonValue& req) {
    std::string id = req.GetString("backendId");
    if (id.empty()) {
        // Alternative: rule-Objekt mit id.
        const JsonValue* rule = req.Find("rule");
        if (rule) id = rule->GetString("id");
    }
    if (id.empty()) {
        JsonOut out;
        out("ok", false)("message", "backendId fehlt");
        return out.Dump();
    }

    std::string shaperError;
    bool known = false;
    {
        std::lock_guard<std::mutex> lk(m_mu);
        known = m_rules.count(id) > 0;
        m_rules.erase(id);
    }
    if (m_shaper) m_shaper->RemoveRule(id, shaperError);

    JsonOut clear;
    clear("ruleId", id)("known", known);
    m_journal.Write("limit.clear", clear);

    JsonOut out;
    out("ok", true)("backendId", id)("message", known ? "Regel entfernt" : "Regel war nicht aktiv");
    return out.Dump();
}

std::string ShapingEngine::CmdUndoAll(const JsonValue& req) {
    std::lock_guard<std::mutex> lk(m_mu);
    const size_t count = m_rules.size();
    if (m_shaper) {
        m_shaper->UndoAll();
    }
    m_rules.clear();

    JsonOut clear;
    clear("bulk", true)("rulesRemoved", static_cast<int>(count));
    m_journal.Write("limit.clear", clear);

    JsonOut out;
    out("ok", true)("message", "Undo all erledigt")("rulesRemoved", static_cast<int>(count));
    return out.Dump();
}

std::string ShapingEngine::CmdStats(const JsonValue& req) {
    (void)req;

    // Rules-Array als rohen JSON-String bauen (JsonOut unterstuetzt keine Arrays).
    std::string items;
    {
        std::lock_guard<std::mutex> lk(m_mu);
        bool first = true;
        for (const auto& kv : m_rules) {
            const auto& r = kv.second;
            if (!first) items += ",";
            first = false;
            JsonOut item;
            item("id", r.id)("process", r.processName)("path", ToNarrow(r.exePath))
                ("downBps", static_cast<int64_t>(r.downBps))("upBps", static_cast<int64_t>(r.upBps))
                ("dscp", r.dscp)("enforced", r.enforced)("appliedUtc", r.appliedUtc)
                ("block", r.block)("suspended", r.suspendedNow)("suspendReason", r.suspendReason)
                ("quotaDownMB", r.quotaDownBytes / 1.0E+6)("quotaUpMB", r.quotaUpBytes / 1.0E+6)
                ("downTotal", static_cast<int64_t>(r.down.ConsumedTotal()))
                ("upTotal", static_cast<int64_t>(r.up.ConsumedTotal()))
                ("pidCount", static_cast<int>(r.pids.size()))
                ("downTokens", r.down.Tokens())("upTokens", r.up.Tokens());
            items += item.Dump();
        }
    }

    // Adapter-Totale (GetIfEntry, kumulative Bytes zaehlt) + TCP-Verbindungszahl.
    uint64_t rxTotal = 0;
    uint64_t txTotal = 0;
    for (DWORD i = 1; i <= 255; ++i) {
        MIB_IFROW row{};
        if (GetIfEntry(&row) != 0) continue;
        if (row.dwOperStatus != 1) continue;
        if (row.dwType == 24) continue; // Software-Loopback
        rxTotal += row.dwInOctets;
        txTotal += row.dwOutOctets;
    }

    DWORD tcpCount = 0;
    {
        ULONG size = 0;
        GetExtendedTcpTable(nullptr, &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0);
        if (size > 0) {
            std::vector<BYTE> buf(size);
            if (GetExtendedTcpTable(buf.data(), &size, FALSE, AF_INET, TCP_TABLE_OWNER_PID_ALL, 0) == 0) {
                const auto* table = reinterpret_cast<MIB_TCPTABLE_OWNER_PID*>(buf.data());
                tcpCount = table->dwNumEntries;
            }
        }
    }

    const double uptime = std::chrono::duration<double>(std::chrono::steady_clock::now() - m_started).count();

    JsonOut out;
    out("ok", true)("version", Version())("uptimeSec", uptime)
       ("mode", m_cfg.mode)
       ("shaper", m_shaper ? m_shaper->Name() : "none")
       ("enforcing", m_shaper && m_shaper->IsEnforcing())
       ("paused", m_paused.load())
       ("hasGlobal", m_hasGlobal.load())
       ("globalDownBps", static_cast<int64_t>(m_globalDownBps.load()))
       ("globalUpBps", static_cast<int64_t>(m_globalUpBps.load()))
       ("tcpConnections", static_cast<int>(tcpCount))
       ("adapterRxTotal", static_cast<int64_t>(rxTotal))
       ("adapterTxTotal", static_cast<int64_t>(txTotal))
       .Raw("perPid", m_shaper ? m_shaper->PidStatsJson() : std::string("[]"))
       .Raw("rules", "[" + items + "]");
    return out.Dump();
}

// ------------------------------------------------- Global / Pause / Quota

std::string ShapingEngine::CmdGlobalSet(const JsonValue& req) {
    const int64_t downBps = std::max<int64_t>(0, req.Has("downBps") ? req.GetInt64("downBps") : 0);
    const int64_t upBps = std::max<int64_t>(0, req.Has("upBps") ? req.GetInt64("upBps") : 0);

    if (downBps == 0 && upBps == 0) return CmdGlobalClear(req);
    if (!m_shaper) {
        JsonOut out;
        out("ok", false)("message", "Kein Shaper aktiv");
        return out.Dump();
    }

    std::string shaperError;
    const bool enforced = m_shaper->SetGlobal(static_cast<uint64_t>(downBps),
                                              static_cast<uint64_t>(upBps), shaperError);
    if (!enforced && m_cfg.mode == "fail-closed") {
        m_journal.Write("error", JErr("fail-closed: global.set abgelehnt (" +
                                      (shaperError.empty() ? std::string("kein enforced Pfad") : shaperError) + ")"));
        JsonOut out;
        out("ok", false)("message", "Fail-Closed: globales Limit nicht enforcebar (" +
                                       (shaperError.empty() ? std::string("kein enforced Pfad") : shaperError) + ")");
        return out.Dump();
    }

    m_globalDownBps.store(static_cast<uint64_t>(downBps));
    m_globalUpBps.store(static_cast<uint64_t>(upBps));
    m_hasGlobal.store(true);

    JsonOut set;
    set("downBps", downBps)("upBps", upBps)("enforced", enforced);
    m_journal.Write("global.set", set);

    JsonOut out;
    out("ok", true)("message", enforced
                                   ? "Globales PC-Gesamtlimit aktiv"
                                   : "Globales Limit uebernommen, aber NICHT enforced (kein enforced Shaper)")
       ("enforced", enforced)("downBps", downBps)("upBps", upBps);
    return out.Dump();
}

std::string ShapingEngine::CmdGlobalClear(const JsonValue& req) {
    (void)req;
    if (m_shaper) m_shaper->ClearGlobal();
    m_hasGlobal.store(false);
    m_globalDownBps.store(0);
    m_globalUpBps.store(0);
    m_journal.Write("global.clear", std::string("{}"));
    JsonOut out;
    out("ok", true)("message", "Globales Limit geloescht");
    return out.Dump();
}

std::string ShapingEngine::CmdPause(const JsonValue& req) {
    (void)req;
    if (m_paused.exchange(true)) {
        JsonOut out;
        out("ok", true)("message", "Shaping ist bereits pausiert")("paused", true);
        return out.Dump();
    }
    size_t count = 0;
    {
        std::lock_guard<std::mutex> lk(m_mu);
        count = m_rules.size();
        for (auto& kv : m_rules) {
            kv.second.enforced = false;
            kv.second.suspendedNow = true;
            kv.second.suspendReason = "pause";
        }
    }
    // Alle WinDivert-Filter/Handles sauber schliessen -> Anti-Cheat-sicher.
    if (m_shaper) m_shaper->UndoAll();

    JsonOut pauseEvt;
    pauseEvt("rules", static_cast<int>(count));
    m_journal.Write("pause", pauseEvt);

    JsonOut out;
    out("ok", true)("paused", true)("rules", static_cast<int>(count))
       ("message", "Shaping pausiert: alle Filter/Handles geschlossen (Anti-Cheat-sicher). Regeln bleiben gemerkt.");
    return out.Dump();
}

std::string ShapingEngine::CmdResume(const JsonValue& req) {
    (void)req;
    if (!m_paused.load()) {
        JsonOut out;
        out("ok", true)("message", "Shaping laeuft bereits")("paused", false);
        return out.Dump();
    }
    std::string reactError;
    if (m_shaper && !m_shaper->Reactivate(reactError)) {
        m_journal.Write("error", JErr("resume: Reaktivierung fehlgeschlagen: " + reactError));
        JsonOut out;
        out("ok", false)("message", "Reaktivierung fehlgeschlagen: " + reactError);
        return out.Dump();
    }

    // Kleine kopierbare Momentaufnahme (ActiveRule ist wegen TokenBucket nicht kopierbar).
    struct RuleSnap {
        std::string id;
        std::string processName;
        std::wstring exePath;
        uint64_t downBps = 0;
        uint64_t upBps = 0;
        int dscp = 0;
        bool block = false;
    };
    int enforcedCount = 0;
    std::vector<RuleSnap> snapshot;
    {
        std::lock_guard<std::mutex> lk(m_mu);
        for (const auto& kv : m_rules) {
            const ActiveRule& r = kv.second;
            snapshot.push_back(RuleSnap{r.id, r.processName, r.exePath,
                                        r.downBps, r.upBps, r.dscp, r.block});
        }
    }
    for (const auto& snap : snapshot) {
        // PIDs neu aufloesen (Prozesse koennen waehrend der Pause gestartet/beendet sein).
        std::vector<DWORD> pids = ProcessTree::ResolveTree(snap.exePath);
        ShapedRule sr;
        sr.id = snap.id;
        sr.exePath = snap.exePath;
        sr.processName = snap.processName;
        sr.downBps = snap.downBps;
        sr.upBps = snap.upBps;
        sr.dscp = snap.dscp;
        sr.block = snap.block;
        sr.pids = pids;
        std::string applyError;
        const bool enforced = m_shaper && m_shaper->ApplyRule(sr, applyError);
        std::lock_guard<std::mutex> lk(m_mu);
        auto it = m_rules.find(snap.id);
        if (it != m_rules.end()) {
            it->second.enforced = enforced;
            it->second.pids = pids;
            it->second.appliedUtc = UtcNowIso();
            it->second.suspendedNow = false;
            it->second.suspendReason.clear();
            if (enforced) enforcedCount++;
        }
    }
    m_paused.store(false);

    JsonOut resumeEvt;
    resumeEvt("rulesEnforced", enforcedCount);
    m_journal.Write("resume", resumeEvt);

    JsonOut out;
    out("ok", true)("paused", false)("rulesEnforced", enforcedCount)
       ("message", "Shaping fortgesetzt; Regeln erneuert.");
    return out.Dump();
}

std::string ShapingEngine::CmdQuotaReset(const JsonValue& req) {
    const std::string ruleId = req.Has("ruleId") ? req.GetString("ruleId") : "";
    int reset = 0;
    std::vector<std::pair<std::string, bool>> unsuspend;
    {
        std::lock_guard<std::mutex> lk(m_mu);
        if (ruleId.empty()) {
            for (auto& kv : m_rules) {
                kv.second.quotaDownBaseline = kv.second.down.ConsumedTotal();
                kv.second.quotaUpBaseline = kv.second.up.ConsumedTotal();
                if (kv.second.suspendedNow && kv.second.suspendReason == "quota") {
                    kv.second.suspendedNow = false;
                    kv.second.suspendReason.clear();
                    unsuspend.emplace_back(kv.first, false);
                }
                reset++;
            }
        } else {
            auto it = m_rules.find(ruleId);
            if (it != m_rules.end()) {
                it->second.quotaDownBaseline = it->second.down.ConsumedTotal();
                it->second.quotaUpBaseline = it->second.up.ConsumedTotal();
                if (it->second.suspendedNow && it->second.suspendReason == "quota") {
                    it->second.suspendedNow = false;
                    it->second.suspendReason.clear();
                    unsuspend.emplace_back(ruleId, false);
                }
                reset = 1;
            }
        }
    }
    for (const auto& u : unsuspend) {
        if (m_shaper) m_shaper->SetSuspended(u.first, u.second);
    }
    SaveQuotaState();

    JsonOut evt;
    evt("ruleId", ruleId)("reset", reset);
    m_journal.Write("quota.reset", evt);

    JsonOut out;
    out("ok", true)("reset", reset)("message", "Tages-Quota zurueckgesetzt");
    return out.Dump();
}

// ---------------------------------------------------------------- Preflight

std::string ShapingEngine::CmdPreflight(const JsonValue& req) {
    (void)req;
    // Vollstaendiger Gate-Check vor rule.apply: DLL + SYS vorhanden, Hashes,
    // Signatur, Treiber bereit, Admin. Fehlercode im Journal (Audit-Pfad).
    DriverPreflight p = RunDriverPreflight(m_cfg.expectDllSha256, m_cfg.expectSysSha256,
                                           m_cfg.requireSignedDriver);
    p.netHandleOpen = m_shaper && m_shaper->IsEnforcing();
    m_journal.Write("preflight", PreflightJson(p));
    return PreflightJson(p);
}

// ------------------------------------------------- Quota-/Zeitplan-Helfer

int ShapingEngine::ParseHhMm(const std::string& hhmm) {
    if (hhmm.size() != 5 || hhmm[2] != ':') return -1;
    if (hhmm[0] < '0' || hhmm[0] > '9' || hhmm[1] < '0' || hhmm[1] > '9') return -1;
    if (hhmm[3] < '0' || hhmm[3] > '9' || hhmm[4] < '0' || hhmm[4] > '9') return -1;
    const int h = (hhmm[0] - '0') * 10 + (hhmm[1] - '0');
    const int m = (hhmm[3] - '0') * 10 + (hhmm[4] - '0');
    if (h > 23 || m > 59) return -1;
    return h * 60 + m;
}

std::string ShapingEngine::LocalDateStr() {
    SYSTEMTIME st;
    GetLocalTime(&st);
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%04d%02d%02d", st.wYear, st.wMonth, st.wDay);
    return buf;
}

bool ShapingEngine::OutsideSchedule(const ActiveRule& r) {
    if (r.schedFromMin < 0 || r.schedToMin < 0) return false;
    SYSTEMTIME st;
    GetLocalTime(&st);
    const int now = st.wHour * 60 + st.wMinute;
    if (r.schedFromMin <= r.schedToMin) {
        return !(now >= r.schedFromMin && now < r.schedToMin);
    }
    // Ueber Nacht (z. B. 22:00-06:00).
    return !(now >= r.schedFromMin || now < r.schedToMin);
}

bool ShapingEngine::QuotaHit(const ActiveRule& r) const {
    if (r.quotaDownBytes > 0) {
        const uint64_t used = r.down.ConsumedTotal() >= r.quotaDownBaseline
                                  ? r.down.ConsumedTotal() - r.quotaDownBaseline : 0;
        if (used >= r.quotaDownBytes) return true;
    }
    if (r.quotaUpBytes > 0) {
        const uint64_t used = r.up.ConsumedTotal() >= r.quotaUpBaseline
                                  ? r.up.ConsumedTotal() - r.quotaUpBaseline : 0;
        if (used >= r.quotaUpBytes) return true;
    }
    return false;
}

void ShapingEngine::LoadQuotaState() {
    m_quotaDate = LocalDateStr();
    if (m_cfg.dataDir.empty()) return;
    const std::filesystem::path path = std::filesystem::path(m_cfg.dataDir) / L"quota-state.json";
    std::ifstream f(path);
    if (!f.is_open()) return;
    std::stringstream ss;
    ss << f.rdbuf();
    JsonValue doc;
    std::string err;
    if (!JsonParse(ss.str(), doc, err)) return;
    const std::string date = doc.GetString("date");
    if (date != m_quotaDate) return; // Alter Tag -> Rollover passiert im Watcher.
    const JsonValue* rules = doc.Find("rules");
    if (!rules || rules->kind != JsonKind::Object) return;
    std::lock_guard<std::mutex> lk(m_mu);
    for (const auto& kv : rules->obj) {
        auto it = m_rules.find(kv.first);
        if (it == m_rules.end()) continue;
        const JsonValue* st = kv.second.Find("downBaseline");
        if (st) it->second.quotaDownBaseline = static_cast<uint64_t>(static_cast<int64_t>(st->num));
        st = kv.second.Find("upBaseline");
        if (st) it->second.quotaUpBaseline = static_cast<uint64_t>(static_cast<int64_t>(st->num));
    }
}

void ShapingEngine::SaveQuotaState() {
    if (m_cfg.dataDir.empty()) return;
    std::lock_guard<std::mutex> lk(m_mu);
    std::string items;
    bool first = true;
    for (const auto& kv : m_rules) {
        const ActiveRule& r = kv.second;
        if (r.quotaDownBytes == 0 && r.quotaUpBytes == 0) continue;
        if (!first) items += ",";
        first = false;
        JsonOut item;
        item("downBaseline", static_cast<int64_t>(r.quotaDownBaseline))
           ("upBaseline", static_cast<int64_t>(r.quotaUpBaseline));
        items += "\"" + kv.first + "\":" + item.Dump();
    }
    JsonOut out;
    out("date", m_quotaDate).Raw("rules", "{" + items + "}");
    const std::filesystem::path path = std::filesystem::path(m_cfg.dataDir) / L"quota-state.json";
    std::ofstream f(path, std::ios::trunc);
    if (f.is_open()) f << out.Dump();
}

void ShapingEngine::WriteUsageSample() {
    if (m_cfg.dataDir.empty()) return;
    std::string items;
    {
        std::lock_guard<std::mutex> lk(m_mu);
        bool first = true;
        for (const auto& kv : m_rules) {
            const ActiveRule& r = kv.second;
            if (!first) items += ",";
            first = false;
            JsonOut item;
            item("id", r.id)("process", r.processName)
                ("downTotal", static_cast<int64_t>(r.down.ConsumedTotal()))
                ("upTotal", static_cast<int64_t>(r.up.ConsumedTotal()))
                ("quotaDownMB", r.quotaDownBytes / 1.0E+6)("quotaUpMB", r.quotaUpBytes / 1.0E+6)
                ("suspended", r.suspendedNow)("suspendReason", r.suspendReason);
            items += item.Dump();
        }
    }
    JsonOut out;
    out("paused", m_paused.load())("hasGlobal", m_hasGlobal.load())
       ("globalDownBps", static_cast<int64_t>(m_globalDownBps.load()))
       ("globalUpBps", static_cast<int64_t>(m_globalUpBps.load()))
       .Raw("rules", "[" + items + "]");
    const std::filesystem::path path = std::filesystem::path(m_cfg.dataDir) / L"usage.jsonl";
    std::ofstream f(path, std::ios::app);
    if (f.is_open()) f << out.Dump() << "\n";
}

// ---------------------------------------------------------------- Watcher

void ShapingEngine::WatchLoop() {
    while (m_running.load()) {
        std::this_thread::sleep_for(std::chrono::seconds(2));
        if (!m_running.load()) break;

        // Taeglicher Quota-Rollover (lokales Datum gewechselt -> Baselines neu).
        bool rollover = false;
        {
            std::lock_guard<std::mutex> lk(m_mu);
            const std::string today = LocalDateStr();
            if (today != m_quotaDate) {
                m_quotaDate = today;
                for (auto& kv : m_rules) {
                    kv.second.quotaDownBaseline = kv.second.down.ConsumedTotal();
                    kv.second.quotaUpBaseline = kv.second.up.ConsumedTotal();
                }
                rollover = true;
            }
        }
        if (rollover) {
            SaveQuotaState();
            m_journal.Write("quota.reset", std::string("{\"reason\":\"daily_rollover\"}"));
        }

        std::vector<std::string> dead;
        std::vector<std::pair<std::string, bool>> suspChanges; // (id, desiredSuspended)
        std::vector<std::pair<std::string, std::string>> suspReasons;
        {
            std::lock_guard<std::mutex> lk(m_mu);
            for (auto it = m_rules.begin(); it != m_rules.end();) {
                auto& r = it->second;
                if (!r.pids.empty()) {
                    bool anyAlive = false;
                    for (DWORD pid : r.pids) {
                        if (ProcessTree::IsAlive(pid)) { anyAlive = true; break; }
                    }
                    if (!anyAlive) {
                        // Regel vollstaendig entfernen: sonst spamte das Journal
                        // alle 2 s limit.clear und die Stats zeigten eine tote Regel.
                        dead.push_back(r.id);
                        it = m_rules.erase(it);
                        continue;
                    }
                }
                // Zeitplan + Tages-Quota -> suspended (edge-getriggert).
                const bool schedOut = OutsideSchedule(r);
                const bool quotaHit = QuotaHit(r);
                const bool desired = (schedOut || quotaHit) && !m_paused.load();
                const std::string reason = quotaHit ? "quota" : (schedOut ? "schedule" : "");
                if (desired != r.suspendedNow) {
                    r.suspendedNow = desired;
                    r.suspendReason = reason;
                    suspChanges.emplace_back(it->first, desired);
                    suspReasons.emplace_back(it->first, reason);
                }
                ++it;
            }
        }
        if (!dead.empty()) SaveQuotaState(); // lockt m_mu selbst -> ausserhalb des Scopes.
        for (const auto& id : dead) {
            if (m_shaper) {
                std::string err;
                m_shaper->RemoveRule(id, err);
            }
            JsonOut clear;
            clear("ruleId", id)("reason", "all_pids_exited");
            m_journal.Write("limit.clear", clear);
        }
        for (size_t i = 0; i < suspChanges.size(); ++i) {
            if (m_shaper) m_shaper->SetSuspended(suspChanges[i].first, suspChanges[i].second);
            const bool suspended = suspChanges[i].second;
            const std::string& reason = suspReasons[i].second;
            JsonOut evt;
            evt("ruleId", suspChanges[i].first)
               ("suspended", suspended)("reason", suspended ? reason : "cleared");
            m_journal.Write(suspended && reason == "quota" ? "quota.exceeded"
                                                           : (suspended ? "schedule.off" : "schedule.on"),
                            evt);
        }

        // Leichtgewichtiges Traffic-Logging (usage.jsonl), alle 60 s.
        const auto now = std::chrono::steady_clock::now();
        if (now - m_lastUsage >= std::chrono::seconds(60)) {
            m_lastUsage = now;
            WriteUsageSample();
        }
    }
}

} // namespace limitssenet
