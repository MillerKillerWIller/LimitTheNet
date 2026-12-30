#include "ProcessTree.h"

#include <tlhelp32.h>

#include <algorithm>
#include <unordered_map>

namespace limitssenet::ProcessTree {

std::vector<ProcEntry> Snapshot() {
    std::vector<ProcEntry> result;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return result;

    PROCESSENTRY32W pe;
    pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe)) {
        do {
            wchar_t name[MAX_PATH];
            wcscpy_s(name, pe.szExeFile);
            result.push_back(ProcEntry{pe.th32ProcessID, pe.th32ParentProcessID, name});
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return result;
}

std::wstring FullPath(DWORD pid) {
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return {};
    wchar_t buf[MAX_PATH];
    DWORD len = static_cast<DWORD>(MAX_PATH);
    std::wstring result;
    if (QueryFullProcessImageNameW(h, 0, buf, &len)) {
        result.assign(buf, len);
    }
    CloseHandle(h);
    return result;
}

std::vector<DWORD> ResolveTree(const std::wstring& exePath) {
    std::vector<DWORD> result;
    if (exePath.empty()) return result;

    // Normalisierung fuer case-insensitiven Vergleich.
    std::wstring target = exePath;
    std::transform(target.begin(), target.end(), target.begin(), ::towlower);

    const auto procs = Snapshot();

    // 1) Ziel-Prozesse finden (Name grob, dann Vollpfad exakt).
    std::wstring targetName;
    {
        size_t slash = exePath.find_last_of(L"\\/");
        targetName = (slash == std::wstring::npos) ? exePath : exePath.substr(slash + 1);
        std::transform(targetName.begin(), targetName.end(), targetName.begin(), ::towlower);
    }

    std::vector<DWORD> roots;
    for (const auto& p : procs) {
        std::wstring lname = p.name;
        std::transform(lname.begin(), lname.end(), lname.begin(), ::towlower);
        if (lname != targetName) continue;
        std::wstring full = FullPath(p.pid);
        std::transform(full.begin(), full.end(), full.begin(), ::towlower);
        if (full == target) roots.push_back(p.pid);
    }
    if (roots.empty()) return result;

    // 2) Parent->Children-Map bauen.
    std::unordered_map<DWORD, std::vector<DWORD>> children;
    for (const auto& p : procs) {
        children[p.ppid].push_back(p.pid);
    }

    // 3) BFS von den Roots aus (Ziel selbst + alle Nachkommen).
    for (DWORD root : roots) result.push_back(root);
    for (size_t i = 0; i < result.size(); ++i) {
        auto it = children.find(result[i]);
        if (it == children.end()) continue;
        for (DWORD child : it->second) {
            if (std::find(result.begin(), result.end(), child) == result.end()) {
                result.push_back(child);
            }
        }
    }
    return result;
}

bool IsAlive(DWORD pid) {
    if (pid == 0) return false;
    HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!h) return false;
    DWORD code = 0;
    const BOOL ok = GetExitCodeProcess(h, &code);
    CloseHandle(h);
    return ok && code == STILL_ACTIVE;
}

} // namespace limitssenet::ProcessTree
