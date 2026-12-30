#pragma once
// JSONL-Audit-Journal: <exeDir>\Logs\shaper-<datum>.jsonl (lokal im Repo/Build-Ordner,
// kein %TEMP%). Events: start, attach, limit.set, limit.clear, error, shutdown.
#include <mutex>
#include <string>

#include "Json.h"

namespace limitssenet {

class Journal {
public:
    explicit Journal(const std::string& logDir);

    void Write(const std::string& evt, const std::string& dataJson = "{}");
    void Write(const std::string& evt, const JsonOut& data);

    const std::string& FilePath() const { return m_file; }

private:
    std::string m_file;
    std::mutex m_mu;
};

} // namespace limitssenet
