// debug.log im Arbeitsverzeichnis, eine Zeile je Aufruf.
#pragma once
#include <fstream>

inline void LogDebug(const char* msg) {
    std::ofstream f("debug.log", std::ios::app);
    f << msg << std::endl;
}
