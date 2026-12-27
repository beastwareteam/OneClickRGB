// debug.log und der Ordner fuer Einstellungen und Berichte.
#pragma once
#include "ablage.h"
#include <fstream>
#include <string>

// debug.log im Arbeitsverzeichnis, eine Zeile je Aufruf.

inline void LogDebug(const char* msg) {
    std::ofstream f("debug.log", std::ios::app);
    f << msg << std::endl;
}

inline std::wstring DatenOrdner() {
    const std::wstring dir = ablage::Daten();
    SHCreateDirectoryExW(nullptr, dir.c_str(), nullptr);
    return dir;
}
