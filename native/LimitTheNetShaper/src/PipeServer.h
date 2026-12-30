#pragma once
// Named-Pipe-Server fuer \\.\pipe\LimitTheNet.Shaper (zeilenbasiertes JSON).
// Ein Request pro Verbindung; Antwort als eine Message. LimitTheNet wartet
// max. 3s pro Request, daher ein einfacher synchroner Accept-Loop.
#include <functional>
#include <string>
#include <Windows.h>

#include "Json.h"

namespace limitssenet {

class PipeServer {
public:
    /// Handler liefert den kompletten JSON-Response-Body (z. B. {"ok":true,...}).
    using Handler = std::function<std::string(const JsonValue& request, std::string& errorOut)>;

    PipeServer(std::wstring pipeName, Handler handler);
    ~PipeServer();

    void Stop();
    /// Blockiert bis Stop().
    void RunForever();

private:
    /// Liest nacheinander alle Messages dieser Verbindung, bis sie endet.
    void ServeConnection(HANDLE pipe);

    std::wstring m_pipeName;
    Handler m_handler;
    HANDLE m_stopEvent = nullptr;
};

} // namespace limitssenet
