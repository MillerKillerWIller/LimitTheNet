// LimitTheNetShaper - natives x64-Backend fuer LimitTheNet (VB.NET).
//
// Dient \\.\pipe\LimitTheNet.Shaper mit Befehlen:
//   ping, rule.apply, rule.update, rule.remove, undo.all, stats
// und begrenzt Download/Upload echter Prozesse ueber Token-Buckets +
// WinDivert (sofern Treiber verfuegbar), sonst Monitoring mit ehrlichem
// enforced=false (fail-open) bzw. Ablehnung (fail-closed).
//
// Build (x64, Release):
//   cmake -S native/LimitTheNetShaper -B build/shaper -G "Visual Studio 17 2022" -A x64
//   cmake --build build/shaper --config Release
//
// Start (admin fuer echtes Shaping empfohlen):
//   build\shaper\Release\LimitTheNetShaper.exe [--config config.json] [--pipe LimitTheNet.Shaper]
//
// Logs: <exeDir>\Logs\shaper-<datum>.jsonl (lokal, kein %TEMP%).
#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

// IsUserAnAdmin (shell32) - Header-Ambiguitaet vermeiden:
extern "C" BOOL WINAPI IsUserAnAdmin();

#include "Json.h"
#include "Journal.h"
#include "PipeServer.h"
#include "ShapingEngine.h"
#include "WinDivertShaper.h" // RunDriverPreflight / PreflightJson (--preflight)

using namespace limitssenet;

namespace {

std::wstring g_pipeName = L"\\\\.\\pipe\\LimitTheNet.Shaper";
PipeServer* g_pipeServer = nullptr;

std::string Narrow(const std::wstring& w) {
    if (w.empty()) return {};
    const int len = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()),
                                        nullptr, 0, nullptr, nullptr);
    std::string s(static_cast<size_t>(len), '\0');
    if (len > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()),
                                     s.data(), len, nullptr, nullptr);
    return s;
}

std::wstring Wide(const std::string& s) {
    if (s.empty()) return {};
    const int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(static_cast<size_t>(len), L'\0');
    if (len > 0) MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), len);
    return w;
}

BOOL WINAPI CtrlHandler(DWORD type) {
    if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT || type == CTRL_CLOSE_EVENT ||
        type == CTRL_SHUTDOWN_EVENT || type == CTRL_LOGOFF_EVENT) {
        if (g_pipeServer) g_pipeServer->Stop();
        return TRUE;
    }
    return FALSE;
}

std::wstring ExeDir() {
    wchar_t buf[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    return std::filesystem::path(buf).parent_path().wstring();
}

bool LoadConfig(const std::wstring& path, EngineConfig& cfg, Journal& journal) {
    std::ifstream f(path);
    if (!f.is_open()) return false;
    std::stringstream ss;
    ss << f.rdbuf();
    const std::string text = ss.str();

    JsonValue doc;
    std::string err;
    if (!JsonParse(text, doc, err)) {
        journal.Write("error", [&] {
            JsonOut o;
            o("error", "config.json ungueltig: " + err);
            return o.Dump();
        }());
        return false;
    }
    const std::string mode = doc.GetString("mode");
    if (mode == "fail-open" || mode == "fail-closed") cfg.mode = mode;
    const std::string shaper = doc.GetString("shaper");
    if (shaper == "auto" || shaper == "windivert" || shaper == "monitor") cfg.shaper = shaper;
    const std::string pipe = doc.GetString("pipeName");
    if (!pipe.empty()) cfg.pipeName = Wide(pipe);
    const std::string expectDll = doc.GetString("expectedDllSha256");
    if (!expectDll.empty()) cfg.expectDllSha256 = expectDll;
    const std::string expectSys = doc.GetString("expectedSysSha256");
    if (!expectSys.empty()) cfg.expectSysSha256 = expectSys;
    if (doc.Has("requireSignedDriver")) cfg.requireSignedDriver = doc.GetBool("requireSignedDriver");
    return true;
}

} // namespace

int main(int argc, char** argv) {
    std::wstring configPath;
    bool explicitPipe = false;
    bool preflightOnly = false;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--config" && i + 1 < argc) {
            const char* a = argv[++i];
            const int wlen = MultiByteToWideChar(CP_UTF8, 0, a, -1, nullptr, 0);
            std::wstring w(static_cast<size_t>(wlen > 0 ? wlen - 1 : 0), L'\0');
            if (wlen > 0) MultiByteToWideChar(CP_UTF8, 0, a, -1, w.data(), wlen);
            configPath = w;
            ++i;
        } else if (arg == "--pipe" && i + 1 < argc) {
            g_pipeName = L"\\\\.\\pipe\\" + Wide(argv[++i]);
            explicitPipe = true;
            ++i;
        } else if (arg == "--preflight") {
            preflightOnly = true; // Gate-Check ausfuehren, JSON ausgeben, beenden.
        } else if (arg == "--help" || arg == "-h") {
            std::printf("LimitTheNetShaper %s\n", ShapingEngine::Version());
            std::printf("Optionen:\n");
            std::printf("  --config <pfad>   config.json (mode, shaper, pipeName, Hashes)\n");
            std::printf("  --pipe <name>     Pipe-Name ohne \\\\.\\pipe\\-Praefix\n");
            std::printf("  --preflight       WinDivert-Gate pruefen (DLL/SYS/Hash/Signatur/\n");
            std::printf("                    Treiber/Admin), JSON ausgeben, beenden.\n");
            std::printf("                    Exit-Codes: 0=OK, 2=Gate-Fehler (fehlend/Hash/\n");
            std::printf("                    Signatur), 3=Treiber nicht bereit.\n");
            return 0;
        }
    }

    const std::wstring exeDir = ExeDir();
    const std::wstring logDir = (std::filesystem::path(exeDir) / L"Logs").wstring();
    Journal journal(std::filesystem::path(logDir).string());

    EngineConfig cfg;
    if (configPath.empty()) {
        const auto fallback = std::filesystem::path(exeDir) / L"config.json";
        LoadConfig(fallback.wstring(), cfg, journal);
    } else {
        LoadConfig(configPath, cfg, journal);
    }
    cfg.dataDir = (std::filesystem::path(exeDir) / L"data").wstring();
    if (!explicitPipe) {
        g_pipeName = L"\\\\.\\pipe\\" + cfg.pipeName;
    }

    // Preflight-Modus: Gate-Check (DLL/SYS/Hash/Signatur/Treiber/Admin), JSON auf
    // stdout + Journal, dann beenden — ohne Pipe-Server, ohne Regel-Engine.
    if (preflightOnly) {
        const DriverPreflight p = RunDriverPreflight(cfg.expectDllSha256, cfg.expectSysSha256,
                                                     cfg.requireSignedDriver);
        const std::string json = PreflightJson(p);
        journal.Write("preflight", json);
        std::printf("%s\n", json.c_str());
        std::fflush(stdout);
        if (p.code.empty()) return 0;
        return p.code == "wd_driver_not_ready" ? 3 : 2;
    }

    const bool admin = IsUserAnAdmin() != 0;
    if (!admin) {
        journal.Write("error", [&] {
            JsonOut o;
            o("error", "Ohne Adminrechten gestartet: WinDivert-Shaping nicht moeglich, "
                       "Fail-Open-Modus aktiv (Regeln werden verwaltet, aber nicht erzwungen).");
            return o.Dump();
        }());
        std::printf("[LimitTheNetShaper] WARNUNG: ohne Adminrechte - nur Fail-Open/Betrieb ohne echtes Shaping.\n");
    }

    ShapingEngine engine(journal, cfg);
    std::string startError;
    if (!engine.Start(startError)) {
        journal.Write("shutdown", [&] {
            JsonOut o;
            o("error", startError);
            return o.Dump();
        }());
        std::fprintf(stderr, "Start fehlgeschlagen: %s\n", startError.c_str());
        return 1;
    }

    {
        JsonOut start;
        start("version", ShapingEngine::Version())
            ("pid", static_cast<int64_t>(GetCurrentProcessId()))
            ("admin", admin)
            ("mode", cfg.mode)
            ("shaper", cfg.shaper)
            ("pipe", Narrow(g_pipeName));
        journal.Write("start", start);
    }

    std::printf("[LimitTheNetShaper] %s | Mode=%s | Pipe=%ls\n",
                ShapingEngine::Version(), cfg.mode.c_str(), g_pipeName.c_str());
    std::printf("[LimitTheNetShaper] Logs: %ls\n", logDir.c_str());
    std::printf("[LimitTheNetShaper] Ctrl+C beendet sauber (Journal-Shutdown).\n");

    SetConsoleCtrlHandler(CtrlHandler, TRUE);

    PipeServer server(g_pipeName, [&engine](const JsonValue& req, std::string& err) {
        return engine.HandleCommand(req, err);
    });
    g_pipeServer = &server;
    server.RunForever();

    engine.Stop();
    {
        JsonOut shutdown;
        shutdown("pid", static_cast<int64_t>(GetCurrentProcessId()));
        journal.Write("shutdown", shutdown);
    }
    std::printf("[LimitTheNetShaper] Beendet.\n");
    return 0;
}
