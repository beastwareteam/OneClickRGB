// Wohin geschrieben wird: debug.log und der Ordner fuer Einstellungen und Berichte.
#pragma once
#include <windows.h>
#include <shlobj.h>
#include <fstream>
#include <string>

// debug.log im Arbeitsverzeichnis, eine Zeile je Aufruf.

inline void LogDebug(const char* msg) {
    std::ofstream f("debug.log", std::ios::app);
    f << msg << std::endl;
}

inline std::wstring GetAppDataPath() {
    wchar_t path[MAX_PATH];
    SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, path);
    std::wstring dir = std::wstring(path) + L"\\OneClickRGB";
    CreateDirectoryW(dir.c_str(), NULL);
    return dir;
}
