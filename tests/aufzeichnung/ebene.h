// Nachgebaute Hardware-Ebene fuer die Byte-Aufzeichnung.
//
// Wird jeder Uebersetzungseinheit per /FI vorangestellt. Damit laufen Sleep()
// und der Zugang zu PawnIOLib.dll in die Aufzeichnung statt ins System; hidapi
// ist gar nicht erst gelinkt (siehe ebene.cpp). Ein Lauf kann deshalb kein
// echtes Geraet erreichen, auch nicht mit Adminrechten.
//
// Aufgezeichnet wird auf der untersten Ebene, die alte und neue Fassung teilen:
// die Bytes an hid_write und ioctl_smbus_xfer, die Reihenfolge und die Pausen.
#pragma once
#define _CRT_SECURE_NO_WARNINGS
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif
#ifndef _WIN32_IE
#define _WIN32_IE 0x0500
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif
#include <windows.h>
#include <shlobj.h>
#include <cstdint>
#include <string>
#include <vector>

void    aufz_Sleep(DWORD ms);
HMODULE aufz_LoadLibraryA(LPCSTR name);
FARPROC aufz_GetProcAddress(HMODULE modul, LPCSTR name);
BOOL    aufz_FreeLibrary(HMODULE modul);

#ifndef AUFZ_EBENE_SELBST
#define Sleep          aufz_Sleep
#undef  LoadLibraryA
#define LoadLibraryA   aufz_LoadLibraryA
#define GetProcAddress aufz_GetProcAddress
#define FreeLibrary    aufz_FreeLibrary
#endif

namespace aufz {

// Eine Zeile in die Aufzeichnung.
void Zeile(const std::string& text);
void Oeffne(const char* pfad);
void Schliesse();

// Stellt alle nachgebauten Geraete auf den Anfang.
struct Aura {
    bool    da = true;
    bool    schreibfehler = false;
    bool    antwortet = true;
    uint8_t tabelle[60] = {0};
};
struct Maus { bool da = true; };
struct Tastatur {
    bool     da = true;
    uint16_t seite = 0xFF1C;
    uint8_t  profil = 0;
    int      verwirft = -1;       // Adresse, die still nicht uebernommen wird
    int      stumm = 0;           // so viele Lesebefehle bleiben ohne Antwort
    int      liesFehlerAb = 0x500; // ab hier keine Antwort
    uint8_t  speicher[0x500] = {0};
};
struct Riegel { uint8_t adresse; std::string name; uint8_t leds; };
struct Ram {
    bool dll = true, treiber = true, modul = true;
    std::vector<Riegel> riegel;
};

extern Aura     aura;
extern Maus     maus;
extern Tastatur tastatur;
extern Ram      ram;

void AllesNeu();

} // namespace aufz
