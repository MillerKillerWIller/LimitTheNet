#include "PipeServer.h"

#include <cstdio>

namespace limitssenet {

PipeServer::PipeServer(std::wstring pipeName, Handler handler)
    : m_pipeName(std::move(pipeName)), m_handler(std::move(handler)) {
    m_stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
}

PipeServer::~PipeServer() {
    if (m_stopEvent) CloseHandle(m_stopEvent);
}

void PipeServer::Stop() {
    if (m_stopEvent) SetEvent(m_stopEvent);
}

void PipeServer::RunForever() {
    while (true) {
        HANDLE pipe = CreateNamedPipeW(
            m_pipeName.c_str(),
            PIPE_ACCESS_DUPLEX,
            PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT,
            PIPE_UNLIMITED_INSTANCES,
            64 * 1024, 64 * 1024,
            0, nullptr);
        if (pipe == INVALID_HANDLE_VALUE) {
            std::fprintf(stderr, "CreateNamedPipe fehlgeschlagen (Fehler %lu)\n", GetLastError());
            return;
        }

        // Ueberlapppter Connect, damit Stop() waehrend des Wartens wirkt.
        bool connected = false;
        const HANDLE connectEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        OVERLAPPED ov{};
        ov.hEvent = connectEvent;

        if (ConnectNamedPipe(pipe, &ov)) {
            connected = true;
        } else if (GetLastError() == ERROR_PIPE_CONNECTED) {
            connected = true;
        } else if (GetLastError() == ERROR_IO_PENDING) {
            const HANDLE waits[2] = {m_stopEvent, connectEvent};
            const DWORD w = WaitForMultipleObjects(2, waits, FALSE, INFINITE);
            if (w == WAIT_OBJECT_0) { // Stop.Event
                CancelIoEx(pipe, &ov);
                CloseHandle(connectEvent);
                CloseHandle(pipe);
                return;
            }
            connected = true;
        } else {
            std::fprintf(stderr, "ConnectNamedPipe fehlgeschlagen (Fehler %lu)\n", GetLastError());
        }
        CloseHandle(connectEvent);

        if (connected) {
            ServeConnection(pipe);
            FlushFileBuffers(pipe);
            DisconnectNamedPipe(pipe);
        }
        CloseHandle(pipe);

        if (WaitForSingleObject(m_stopEvent, 0) == WAIT_OBJECT_0) return;
    }
}

void PipeServer::ServeConnection(HANDLE pipe) {
    CHAR buffer[64 * 1024];

    // Mehrere Messages pro Verbindung unterstuetzen (VB oeffnet pro Request eine
    // neue Pipe; persistende Clients koennen auch mehrere Befehle senden).
    while (true) {
        DWORD read = 0;
        if (!ReadFile(pipe, buffer, sizeof(buffer) - 1, &read, nullptr) || read == 0) {
            break; // Verbindung geschlossen oder Fehler.
        }
        buffer[read] = '\0';

        std::string requestText(buffer, read);
        while (!requestText.empty() &&
               (requestText.back() == '\n' || requestText.back() == '\r')) {
            requestText.pop_back();
        }

        auto writeResponse = [&pipe](const std::string& body) {
            // Newline-Trailering: zeilenbasierte Clients (ReadLine) bleiben robust.
            std::string message = body;
            message.push_back('\n');
            DWORD written = 0;
            WriteFile(pipe, message.c_str(), static_cast<DWORD>(message.size()), &written, nullptr);
        };

        JsonValue request;
        std::string parseError;
        if (!JsonParse(requestText, request, parseError)) {
            JsonOut err;
            err("ok", false)("message", "JSON-Fehler: " + parseError);
            writeResponse(err.Dump());
            continue;
        }

        std::string errorOut;
        const std::string body = m_handler(request, errorOut);
        if (body.empty()) {
            JsonOut err;
            err("ok", false)("message", errorOut.empty() ? "Interner Fehler" : errorOut);
            writeResponse(err.Dump());
            continue;
        }
        writeResponse(body);
    }
}

} // namespace limitssenet
