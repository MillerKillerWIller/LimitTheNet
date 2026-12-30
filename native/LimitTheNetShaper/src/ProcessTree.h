#pragma once
// Prozessbaum-Tracker via Toolhelp32Snapshot:
// Ziel-EXE (Vollpfad-Match) + alle Kind-/Enkelprozesse rekursiv.
#include <string>
#include <vector>
#include <Windows.h>

namespace limitssenet::ProcessTree {

struct ProcEntry {
    DWORD pid = 0;
    DWORD ppid = 0;
    std::wstring name;
};

/// Alle laufenden Prozesse (Snapshot).
std::vector<ProcEntry> Snapshot();

/// Vollpfad eines Prozesses (QueryFullProcessImageNameW); leer bei Fehler.
std::wstring FullPath(DWORD pid);

/// Target-EXE (case-insentiver Vollpfad-Vergleich) + alle abhaengigen Kindprozesse.
/// Leere Liste, wenn die EXE nicht launched ist.
std::vector<DWORD> ResolveTree(const std::wstring& exePath);

bool IsAlive(DWORD pid);

} // namespace limitssenet::ProcessTree
