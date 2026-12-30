#include "Journal.h"

#include <windows.h>

#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>

namespace limitssenet {

namespace {
std::string UtcNowIso() {
    SYSTEMTIME st;
    GetSystemTime(&st);
    char buf[40];
    std::snprintf(buf, sizeof(buf), "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ",
                  st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds);
    return buf;
}

std::string TodayCompact() {
    std::time_t t = std::time(nullptr);
    std::tm tm;
    localtime_s(&tm, &t);
    char buf[16];
    std::snprintf(buf, sizeof(buf), "%04d%02d%02d", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday);
    return buf;
}
} // namespace

Journal::Journal(const std::string& logDir) {
    std::error_code ec;
    std::filesystem::create_directories(logDir, ec);
    m_file = (std::filesystem::path(logDir) / ("shaper-" + TodayCompact() + ".jsonl")).string();
}

void Journal::Write(const std::string& evt, const std::string& dataJson) {
    JsonOut rec;
    rec("ts", UtcNowIso())("event", evt).Raw("data", dataJson.empty() ? "{}" : dataJson);
    const std::string line = rec.Dump();

    std::lock_guard<std::mutex> lk(m_mu);
    std::ofstream f(m_file, std::ios::app);
    if (f.is_open()) {
        f << line << "\n";
    }
    // Zusaetzlich auf der Konsole sichtbar (Betriebs-Feedback).
    std::fwrite(line.c_str(), 1, line.size(), stdout);
    std::fwrite("\n", 1, 1, stdout);
    std::fflush(stdout);
}

void Journal::Write(const std::string& evt, const JsonOut& data) {
    Write(evt, data.Dump());
}

} // namespace limitssenet
