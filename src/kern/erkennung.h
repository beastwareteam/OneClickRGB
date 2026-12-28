// Welche Hardware steckt in diesem Rechner, und wer steuert ihr Licht?
//
// Liest nur: USB-Kennungen, die SMBIOS-Tabelle fuer Mainboard und Arbeitsspeicher, die
// PCI-Kennung der Grafikkarte, die Namen laufender Programme. Oeffnet kein Geraet zum
// Schreiben und fasst den SMBus nicht an.
//
// Lesen und Zuordnen sind getrennt: Ordne() laesst sich mit fremder Hardware pruefen,
// die hier niemand hat (tests\test_dienst.cpp).
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace erkennung {

struct Usb    { uint16_t vid = 0, pid = 0, seite = 0, nutzung = 0; std::string hersteller, name; };
struct Riegel { std::string hersteller, teil; uint8_t typ = 0; };          // typ wie SMBIOS: 0x1A DDR4, 0x22 DDR5
struct Karte  { std::string name; uint16_t chip = 0, geraet = 0, hersteller = 0, modell = 0; };

struct Bestand {
    std::string boardHersteller, boardName;
    std::vector<Usb>         usb;
    std::vector<Riegel>      ram;
    std::vector<Karte>       karten;
    std::vector<std::string> programme;     // andere Lichtsoftware, die gerade laeuft
    std::vector<std::string> nichtGelesen;  // Quellen ohne Antwort: UNBEKANNT, nicht "nichts da"
};

enum class Stand {
    Gesteuert,   // OneClickRGB schreibt darauf
    Windows,     // meldet sich als LampArray: Dynamic Lighting kann es
    Marke,       // Marke bekannt, noch kein Treiber; ob dieses Modell leuchtet, ist offen
    Offen,       // keiner Marke zugeordnet
};

struct Fund {
    const char* art;             // mainboard, usb, ram, grafikkarte
    std::string marke, name, kennung;
    Stand       stand = Stand::Offen;
    const char* geraet = "";     // bei Gesteuert: der Name in der Schnittstelle
    int         anzahl = 1;
};

Bestand           Lies();
std::vector<Fund> Ordne(const Bestand& b);

// Steckt das Geraet mit diesem Namen in der Schnittstelle im Rechner?
struct Anwesend {
    int         da = -1;         // 1 ja, 0 nein, -1 UNBEKANNT: die Quelle war nicht lesbar
    std::string modell, kennung; // leer, solange unbekannt
    bool operator==(const Anwesend& a) const { return da == a.da && modell == a.modell && kennung == a.kennung; }
};
Anwesend Suche(const Bestand& b, const std::vector<Fund>& funde, const std::string& geraet);

// true: die Riegel sind bekannt, und keiner davon ist einer, den der Treiber kennt.
// Nicht lesbar ist nicht fremd.
bool RamFremd(const Bestand& b);

// Rohdaten von GetSystemFirmwareTable('RSMB'). false: nicht lesbar.
bool LiesSmbios(const uint8_t* d, size_t n, Bestand& b);

} // namespace erkennung
