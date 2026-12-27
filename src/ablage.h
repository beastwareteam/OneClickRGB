// Wo liegt etwas, das ein Prozess mit Adminrechten schreibt?
//
// Nicht unter %APPDATA%: diesen Ordner darf jedes Programm des Benutzers umbenennen
// und durch eine Umleitung ersetzen. Wer dann mit Adminrechten "seine" Datei
// schreibt, schreibt an eine Stelle, die ein anderer ausgesucht hat. Unter
// "Programme" duerfen nur Administratoren aendern, lesen darf jeder.
#pragma once
#include <windows.h>
#include <shlobj.h>
#include <string>

namespace ablage {

inline std::wstring Bekannt(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::wstring s;
    if (SHGetKnownFolderPath(id, 0, nullptr, &p) == S_OK) s = p;
    CoTaskMemFree(p);
    return s;
}

inline std::wstring Programm() { return Bekannt(FOLDERID_ProgramFiles) + L"\\OneClickRGB"; }
inline std::wstring Daten()    { return Programm() + L"\\daten"; }
inline bool         Da(const std::wstring& pfad) { return GetFileAttributesW(pfad.c_str()) != INVALID_FILE_ATTRIBUTES; }

} // namespace ablage
