// Wo liegt, was OneClickRGB speichert? Im eigenen Ordner, unter daten\.
//
//   Portable (jeder Ordner)   alles in daten\ neben den Programmen
//   Installiert (Programme)   daten\ gehoert dem Dienst; das Fenster darf dort nicht
//                             schreiben und hat seine Dateien unter %APPDATA%
//
// Folge fuer die Portable-Fassung: Programme und Daten liegen dort, wo jedes
// Programm des Benutzers schreiben darf, und der Dienst startet von dort mit
// Adminrechten. Das ist so gewollt (Entscheid 2026-12-27) und steht in SECURITY.md.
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

inline bool Da(const std::wstring& pfad) { return GetFileAttributesW(pfad.c_str()) != INVALID_FILE_ATTRIBUTES; }

inline std::wstring Lang(const std::wstring& pfad) {
    wchar_t p[1024];
    const DWORD n = GetLongPathNameW(pfad.c_str(), p, 1024);
    return n && n < 1024 ? std::wstring(p, n) : pfad;
}

inline bool Gleich(const std::wstring& a, const std::wstring& b) { return _wcsicmp(Lang(a).c_str(), Lang(b).c_str()) == 0; }

inline std::wstring Eigener() {
    wchar_t p[1024] = L"";
    const std::wstring s(p, GetModuleFileNameW(nullptr, p, 1024));
    return s.substr(0, s.find_last_of(L'\\'));
}

inline bool Unter(const std::wstring& ordner, const std::wstring& wurzel) {
    const std::wstring o = Lang(ordner) + L"\\", w = Lang(wurzel) + L"\\";
    return !wurzel.empty() && o.size() >= w.size() && _wcsnicmp(o.c_str(), w.c_str(), w.size()) == 0;
}

inline std::wstring Programm()    { return Bekannt(FOLDERID_ProgramFiles) + L"\\OneClickRGB"; }
inline bool         Installiert() { return Unter(Eigener(), Bekannt(FOLDERID_ProgramFiles)) || Unter(Eigener(), Bekannt(FOLDERID_ProgramFilesX86)); }

inline std::wstring Frueher() { return Bekannt(FOLDERID_RoamingAppData) + L"\\OneClickRGB"; }   // bis 4.0.0 lag alles dort
inline std::wstring Daten()   { return Eigener() + L"\\daten"; }
inline std::wstring Fenster() { return Installiert() ? Frueher() : Daten(); }                   // schreibbar ohne Adminrechte

// Kopiert Einstellungen aus einem anderen Ordner. Was hier schon steht, bleibt,
// und das Original auch.
inline void Uebernimm(const std::wstring& von, const std::wstring& nach) {
    SHCreateDirectoryExW(nullptr, nach.c_str(), nullptr);
    for (const wchar_t* d : { L"\\config.json", L"\\fenster.json", L"\\power_state.json", L"\\asus_hw_config.bin" })
        CopyFileW((von + d).c_str(), (nach + d).c_str(), TRUE);
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW((von + L"\\profiles\\*.rgb").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return;
    CreateDirectoryW((nach + L"\\profiles").c_str(), nullptr);
    do CopyFileW((von + L"\\profiles\\" + d.cFileName).c_str(), (nach + L"\\profiles\\" + d.cFileName).c_str(), TRUE);
    while (FindNextFileW(h, &d));
    FindClose(h);
}

} // namespace ablage
