// Byte-Aufzeichnung: was kommt bei den Geraeten an?
//
// Bindet QUELLE ein (v3.6.0: die ganze Anwendung, heute: huellen.h ueber dem Kern) und
// ruft ihre oeffentlichen Geraetewege gegen nachgebaute Geraete auf. Die
// Referenz stammt aus Marke v3.6.0. Aendert ein Umbau ein Byte, eine Pause oder
// die Reihenfolge, unterscheiden sich die Dateien.
//
// Was das NICHT belegt: ob ein Geraet leuchtet. Das sieht nur ein Mensch.
//
// Bauen und vergleichen: tests\aufzeichnung\vergleiche.cmd

#include "ebene.h"
#define WinMain Anwendung_WinMain
#include QUELLE
#undef WinMain

static std::string Utf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), NULL, 0, NULL, NULL);
    std::string s((size_t)n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), &s[0], n, NULL, NULL);
    return s;
}

static void Neu() {
    aufz::AllesNeu();
    g_config = RGBConfig();
    g_asusHwConfig = AsusHardwareConfig();
    g_state.red = 10; g_state.green = 120; g_state.blue = 250;
    g_state.brightness = 4; g_state.speed = 2;
    g_state.kbMode = KB_MODE_STATIC; g_state.edgeMode = EDGE_MODE_STATIC;
    g_state.enableAura = g_state.enableMouse = g_state.enableKeyboard = true;
    g_state.enableRAM = g_state.enableEdge = true;
    g_state.dryRun = false;
    g_state.statusLog.clear();
    g_state.lastStatusLine.clear();
}

template <class F> static void Lauf(const char* name, F f) {
    aufz::Zeile(std::string("## ") + name);
    g_state.statusLog.clear();
    g_state.lastStatusLine.clear();
    f();
    std::string s = Utf8(g_state.statusLog);
    size_t a = 0;
    while (a < s.size()) {
        size_t e = s.find("\r\n", a);
        if (e == std::string::npos) e = s.size();
        aufz::Zeile("  meldung: " + s.substr(a, e - a));
        a = e + 2;
    }
}
template <class F> static void Fall(const char* name, F f) { Neu(); Lauf(name, f); }

static void Wert(const char* was, long w) {
    aufz::Zeile(std::string("  ") + was + " = " + std::to_string(w));
}

static void Korrekturen() {
    for (int i = 0; i < 8; i++) {
        g_config.aura[i].red_adjust = 100 - i * 5;
        g_config.aura[i].blue_adjust = 150;
        g_config.aura[i].brightness = 60 + i;
    }
    g_config.aura[1].override_active = true;
    g_config.aura[1].override_r = 1; g_config.aura[1].override_g = 2; g_config.aura[1].override_b = 200;
    g_config.aura[2].enabled = false;
    g_config.steelseries.green_adjust = 50;
    g_config.keyboard.brightness = 50;
    g_config.edge.red_adjust = 200;
    g_config.ram[0].blue_adjust = 40;
    g_config.ram[1].enabled = false;
}

static void AuraFaelle() {
    Fall("aura: scan, dann farbe", [] {
        Wert("scan", ScanAsusHardware());
        Wert("kanaele", g_asusHwConfig.numChannels);
        for (int i = 0; i < g_asusHwConfig.numChannels; i++) {
            aufz::Zeile(std::string("  kanal ") + g_asusHwConfig.channels[i].name);
            Wert("direkt", g_asusHwConfig.channels[i].directChannel);
            Wert("leds", g_asusHwConfig.channels[i].ledCount);
        }
        Wert("geaendert", HasAsusHardwareChanged());
        Wert("farbe", SetAsusAura(10, 120, 250));
    });
    Fall("aura: tabelle geaendert", [] {
        ScanAsusHardware();
        aufz::aura.tabelle[6] = 0x3C;
        Wert("geaendert", HasAsusHardwareChanged());
    });
    Fall("aura: unsinnige led-zahl in der tabelle", [] {
        aufz::aura.tabelle[6] = 0; aufz::aura.tabelle[12] = 0xFF; aufz::aura.tabelle[0x1B] = 0;
        Wert("scan", ScanAsusHardware());
        for (int i = 0; i < g_asusHwConfig.numChannels; i++) Wert("leds", g_asusHwConfig.channels[i].ledCount);
        Wert("farbe", SetAsusAura(1, 2, 3));
    });
    Fall("aura: korrektur, eigene farbe, abgeschaltet", [] {
        Korrekturen(); ScanAsusHardware();
        Wert("farbe", SetAsusAura(10, 120, 250));
        Wert("aus", SetAsusAura(0, 0, 0, true));
    });
    Fall("aura: ohne tabelle", [] { Korrekturen(); Wert("farbe", SetAsusAura(10, 120, 250)); });
    Fall("aura: vorschau", [] { Korrekturen(); SetAsusAuraQuick(9, 8, 7); ScanAsusHardware(); SetAsusAuraQuick(9, 8, 7); });
    Fall("aura: fehlt", [] {
        aufz::aura.da = false;
        Wert("scan", ScanAsusHardware()); Wert("farbe", SetAsusAura(1, 2, 3));
        SetAsusAuraQuick(1, 2, 3); Wert("geaendert", HasAsusHardwareChanged());
    });
    Fall("aura: antwortet nicht", [] {
        aufz::aura.antwortet = false;
        Wert("scan", ScanAsusHardware()); Wert("farbe", SetAsusAura(1, 2, 3));
    });
    Fall("aura: schreibfehler", [] {
        aufz::aura.schreibfehler = true;
        Wert("scan", ScanAsusHardware()); Wert("farbe", SetAsusAura(1, 2, 3));
    });
    Fall("aura: einzelner kanal", [] {
        Korrekturen(); ScanAsusHardware();
        for (int k : {-1, 0, 1, 2, 5, 8}) Wert("kanal", TestAsusChannel(k, 5, 6, 7));
    });
}

static void MausFaelle() {
    Fall("maus: farbe", [] { Wert("farbe", SetSteelSeries(10, 120, 250)); });
    Fall("maus: korrektur", [] { Korrekturen(); Wert("farbe", SetSteelSeries(10, 120, 250)); });
    Fall("maus: aus", [] { g_config.steelseries.enabled = false; Wert("farbe", SetSteelSeries(10, 120, 250)); });
    Fall("maus: fehlt", [] {
        aufz::maus.da = false;
        Wert("farbe", SetSteelSeries(1, 2, 3)); Wert("zonen", SetSteelSeriesZones());
        Wert("zeigen", IdentifyMouseZone(1, 700));
    });
    Fall("maus: zonen", [] {
        Korrekturen();
        for (size_t i = 0; i < g_config.mouseZones.size(); i++) {
            auto& z = g_config.mouseZones[i];
            z.color.r = (uint8_t)(i * 20); z.color.g = (uint8_t)(200 - i); z.color.b = (uint8_t)i;
        }
        g_config.mouseZones[3].enabled = false;
        Wert("zonen", SetSteelSeriesZones());
        Wert("zeigen", IdentifyMouseZone(2, 700));
        Wert("zeigen", IdentifyMouseZone(8, 700));
    });
}

static void TastaturBefund() {
    Wert("gueltig", g_lastKbVerify.valid);
    Wert("lies", g_lastKbVerify.readRes);
    Wert("modus", g_lastKbVerify.got[0]);
}
static void KantenBefund() {
    Wert("gueltig", g_lastEdgeVerify.valid);
    Wert("adresse", g_lastEdgeVerify.offset);
    Wert("modus", g_lastEdgeVerify.got[0]);
}

static void TastaturFaelle() {
    for (int profil : {0, 1, 2, 7}) {
        std::string n = "tastatur: profil " + std::to_string(profil);
        Fall(n.c_str(), [&] {
            aufz::tastatur.profil = (uint8_t)profil;
            Wert("tasten", SetEVisionKeyboard(10, 120, 250, KB_MODE_BREATHING, 3, 1)); TastaturBefund();
            Wert("kante", SetEVisionEdge(10, 120, 250, EDGE_MODE_WAVE, 3, 1)); KantenBefund();
        });
    }
    for (int i = 0; i < KB_MODE_COUNT; i++) {
        std::string n = "tastatur: modus " + std::to_string(KB_MODE_TABLE[i]);
        Fall(n.c_str(), [&] { Wert("tasten", SetEVisionKeyboard(1, 2, 3, KB_MODE_TABLE[i], 4, 5)); });
    }
    for (int i = 0; i < EDGE_MODE_COUNT; i++) {
        std::string n = "kante: modus " + std::to_string(EDGE_MODE_TABLE[i]);
        Fall(n.c_str(), [&] { Wert("kante", SetEVisionEdge(1, 2, 3, EDGE_MODE_TABLE[i], 4, 5)); });
    }
    Fall("tastatur: grenzen und korrektur", [] {
        Korrekturen();
        Wert("tasten", SetEVisionKeyboard(10, 120, 250, KB_MODE_STATIC, 200, 200));
        Wert("kante", SetEVisionEdge(10, 120, 250, EDGE_MODE_STATIC, 200, 200));
    });
    Fall("tastatur: verwirft den modus still", [] {
        aufz::tastatur.verwirft = 0x01;
        Wert("tasten", SetEVisionKeyboard(1, 2, 3, KB_MODE_RIPPLE, 4, 5)); TastaturBefund();
        aufz::tastatur.verwirft = 0x1E;
        Wert("kante", SetEVisionEdge(1, 2, 3, EDGE_MODE_WAVE, 4, 5)); KantenBefund();
    });
    Fall("tastatur: antwortet nicht auf lesen", [] {
        aufz::tastatur.liesFehlerAb = 1;
        Wert("tasten", SetEVisionKeyboard(1, 2, 3, KB_MODE_STATIC, 4, 5)); TastaturBefund();
        Wert("kante", SetEVisionEdge(1, 2, 3, EDGE_MODE_WAVE, 4, 5)); KantenBefund();
    });
    Fall("tastatur: fehlt", [] {
        aufz::tastatur.da = false;
        Wert("tasten", SetEVisionKeyboard(1, 2, 3, KB_MODE_STATIC, 4, 5)); TastaturBefund();
        Wert("kante", SetEVisionEdge(1, 2, 3, EDGE_MODE_WAVE, 4, 5)); KantenBefund();
        uint8_t p[18]; Wert("lies", ReadEVisionKeyboardPayload(p, nullptr, nullptr));
        Wert("tastenzahl", (long)ReadKeyLayoutStandalone().size());
    });
    Fall("tastatur: ersatzseite FF00", [] {
        aufz::tastatur.seite = 0xFF00;
        Wert("tasten", SetEVisionKeyboard(1, 2, 3, KB_MODE_STATIC, 4, 5));
        Wert("kante", SetEVisionEdge(1, 2, 3, EDGE_MODE_WAVE, 4, 5));
    });
    Fall("tastatur: sichern und zurueckspielen", [] {
        uint8_t t[18], k[10], profil = 9; uint16_t adr = 9;
        Wert("lies tasten", ReadEVisionKeyboardPayload(t, &profil, &adr)); Wert("profil", profil); Wert("adr", adr);
        Wert("lies kante", ReadEVisionEdgePayload(k, &profil, &adr)); Wert("adr", adr);
        SetEVisionKeyboard(1, 2, 3, KB_MODE_WAVE_LONG, 1, 1);
        SetEVisionEdge(1, 2, 3, EDGE_MODE_OFF, 1, 1);
        Wert("zurueck tasten", RestoreEVisionKeyboardPayload(t));
        Wert("zurueck kante", RestoreEVisionEdgePayload(k));
    });
    Fall("tastatur: einzelne tasten", [] {
        bool voll = false; int bytes = 0;
        auto tasten = ReadKeyLayoutStandalone(&voll, &bytes);
        Wert("tastenzahl", (long)tasten.size()); Wert("voll", voll); Wert("bytes", bytes);
        for (size_t i = 0; i < tasten.size(); i++) { tasten[i].r = (uint8_t)i; tasten[i].g = 7; tasten[i].b = 9; }
        KeyApplyResult r = ApplyKeyColorsToDevice(tasten);
        Wert("gesetzt", r.keysPatched); Wert("tabelle", r.tableVerified); Wert("modus versucht", r.modeAttempted);
        g_config.kbCustomMode = 0x14;
        r = ApplyKeyColorsToDevice(tasten);
        Wert("gesetzt", r.keysPatched); Wert("modus", r.modeVerified);
        aufz::tastatur.verwirft = 0x2C4;
        tasten[1].g = 99;
        r = ApplyKeyColorsToDevice(tasten);
        Wert("tabelle", r.tableVerified); Wert("erste abweichung", r.firstBadOffset);
        aufz::tastatur.liesFehlerAb = 0x300;
        r = ApplyKeyColorsToDevice(tasten);
        Wert("stabil", r.stableBytes); Wert("gesetzt", r.keysPatched);
    });
}

static void RamFaelle() {
    Fall("ram: farbe", [] { Wert("farbe", SetGSkillRAM(10, 120, 250)); });
    Fall("ram: korrektur und abgeschaltet", [] { Korrekturen(); Wert("farbe", SetGSkillRAM(10, 120, 250)); });
    Fall("ram: fremder riegel, led-zahl unplausibel", [] {
        aufz::ram.riegel = { {0x70, "FREMD", 8}, {0x71, "Trident Z5", 0}, {0x77, "DIMM_LED-0102", 21} };
        Wert("farbe", SetGSkillRAM(1, 2, 3));
    });
    Fall("ram: keine riegel", [] { aufz::ram.riegel.clear(); Wert("farbe", SetGSkillRAM(1, 2, 3)); });
    Fall("ram: bibliothek fehlt", [] { aufz::ram.dll = false; Wert("farbe", SetGSkillRAM(1, 2, 3)); });
    Fall("ram: treiber laeuft nicht", [] { aufz::ram.treiber = false; Wert("farbe", SetGSkillRAM(1, 2, 3)); });
    Fall("ram: modul abgelehnt", [] { aufz::ram.modul = false; Wert("farbe", SetGSkillRAM(1, 2, 3)); });
}

static void GanzeWege() {
    Fall("anwenden: alle", [] { Korrekturen(); ScanAsusHardware(); ApplyColors(); });
    Fall("anwenden: auswahl", [] {
        g_state.enableAura = false; g_state.enableRAM = false; g_state.enableEdge = false;
        ApplyColors();
    });
    Fall("anwenden: nichts angeschlossen", [] {
        aufz::aura.da = aufz::maus.da = aufz::tastatur.da = false; aufz::ram.dll = false;
        ApplyColors();
    });
    Fall("anwenden: tastatur weicht ab", [] { aufz::tastatur.verwirft = 0x02; aufz::tastatur.speicher[2] = 1; ApplyColors(); });
    Fall("aus: alle", [] { Korrekturen(); ScanAsusHardware(); Wert("aus", ApplyLightsOff()); });
    Fall("aus: auswahl", [] { g_state.enableKeyboard = false; g_state.enableMouse = false; Wert("aus", ApplyLightsOff()); });
    Fall("reset", [] { FullHIDReset(); });
    Fall("reset: ohne aura und ram", [] { aufz::aura.da = false; g_state.enableRAM = false; FullHIDReset(); });
    Fall("trockenlauf: nichts darf ankommen", [] {
        g_state.dryRun = true;
        ApplyColors(); ApplyLightsOff(); FullHIDReset();
        SetAsusAura(1, 2, 3); SetAsusAuraQuick(1, 2, 3); TestAsusChannel(0, 1, 2, 3);
        SetSteelSeries(1, 2, 3); SetSteelSeriesZones(); IdentifyMouseZone(0, 700);
        SetEVisionKeyboard(1, 2, 3, KB_MODE_STATIC, 4, 2); SetEVisionEdge(1, 2, 3, EDGE_MODE_STATIC, 4, 2);
        uint8_t p[18] = {0}; RestoreEVisionKeyboardPayload(p); RestoreEVisionEdgePayload(p);
        SetGSkillRAM(1, 2, 3);
    });
}

int main(int argc, char** argv) {
    if (argc < 2) { printf("Aufruf: faelle <zieldatei>\n"); return 2; }
    aufz::Oeffne(argv[1]);
    AuraFaelle(); MausFaelle(); TastaturFaelle(); RamFaelle(); GanzeWege();
    aufz::Schliesse();
    return 0;
}
