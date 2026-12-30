#pragma once
// SHA-256-Datei-Hash (Windows CNG/bcrypt) fuer die Integritaetspruefung von
// WinDivert.dll / WinDivert64.sys vor dem Laden (siehe WinDivertShaper).
#include <string>

namespace limitssenet {

/// Liefert den SHA-256 der Datei (hex, klein geschrieben); leer bei Fehler.
std::string Sha256FileHex(const std::wstring& path);

} // namespace limitssenet