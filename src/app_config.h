/**
 * app_config.h - Unified settings and channel configuration
 *
 * Single source of truth for all persistent data.
 * One JSON file (config.json), one class, one Save(), one Load().
 *
 * Replaces the old AppSettings struct, ChannelManager, and the
 * fragmented app_settings.cfg / settings.json / channels.cfg files.
 */

#pragma once
#include "ablage.h"
#include "channel_config.h"
#include "light_zone.h"
#include <cstdint>
#include <string>
#include <vector>
#include <map>
#include <fstream>
#include <iomanip>
#include <windows.h>
#include <shlobj.h>
#include <nlohmann/json.hpp>

using json = nlohmann::json;

// Welche Geraete leuchten sollen, nach dem Namen in der Schnittstelle. Wer nicht
// genannt ist, ist an: ein neues Geraet soll nicht dunkel anfangen.
struct Auswahl {
    std::map<std::string, bool> von = { {"aura", true}, {"maus", true}, {"tastatur", true}, {"kante", true}, {"ram", true} };

    bool An(const std::string& id) const { const auto i = von.find(id); return i == von.end() || i->second; }
    void Setze(const std::string& id, bool an) { von[id] = an; }
};

// So heissen die ersten fuenf seit jeher in config.json und in den Profilen. Aeltere
// Fassungen lesen beides, deshalb bleiben die Schluessel.
struct AlterName { const char* id; const char* schluessel; };
static const AlterName kAlteNamen[] = {
    {"aura", "enableAura"}, {"maus", "enableMouse"}, {"tastatur", "enableKeyboard"}, {"ram", "enableRAM"}, {"kante", "enableEdge"},
};

//=============================================================================
// RGBConfig - unified persistent settings
//=============================================================================

class RGBConfig {
public:
    //--- Color & effect ---
    uint8_t red        = 0;
    uint8_t green      = 34;
    uint8_t blue       = 255;
    uint8_t brightness = 4;   // 0-4 global brightness steps
    uint8_t speed      = 2;   // 0-5
    uint8_t kbMode     = 0x06; // KB_MODE_STATIC default
    uint8_t edgeMode   = 0x00; // EDGE_MODE_STATIC/FREEZE default (solid color)

    // Which mode byte makes the firmware render the per-key colour table.
    // 0xFF is the sentinel for "not established", and it is the default on
    // purpose: no measurement has named this byte yet (docs/Keyboard_Protocol.md
    // section 5 item 5). While it holds 0xFF the per-key apply writes the table
    // and says so, and claims nothing about what the keyboard shows - a value
    // picked here to make the UI feel finished would be exactly the invented
    // constant CLAUDE.md rule 1 forbids. --kbmode-only --ask=perkey is what
    // fills it in.
    uint8_t kbCustomMode = 0xFF;

    //--- Echter Aus-Zustand (Aus-Knopf, Tray, Hotkey) ---
    //
    // "Aus" war bisher nur die Farbe 0,0,0. Das laesst Modus und Helligkeit
    // stehen, also lief jeder Nicht-Statik-Effekt weiter, und es liess sich
    // nicht zurueckdrehen: die vorherige Farbe war ueberschrieben. Der Zustand
    // wird deshalb festgehalten, samt dem Stand, auf den der zweite Druck
    // zurueckstellt. Persistent, damit ein Neustart nicht heimlich wieder
    // einschaltet.
    bool    lightsOff       = false;
    uint8_t savedKbMode     = 0x06;
    uint8_t savedEdgeMode   = 0x00;
    uint8_t savedBrightness = 4;
    uint8_t savedR = 0, savedG = 34, savedB = 255;

    //--- Energiemanager (Phase 5) ---
    //
    // Die Umschaltarten sind KAESTCHEN und keine Alternativen: der Auftrag
    // lautete, alle Optionen an einer Stelle anzubieten, nicht eine
    // auszuwaehlen. Vorgabe ist nur "manuell" - ohne Zutun aendert sich am
    // System nichts.
    int  powerProfile     = 0;      // 0=Leistung, 1=Ausgeglichen, 2=Energiesparen
    bool switchManual     = true;
    bool switchOnStandby  = false;
    bool switchOnAcDc     = false;
    bool switchOnIdle     = false;
    bool lightsOffInPowerSave = true;

    // Instanz-IDs der Geraete, die der Mensch zum Abschalten freigegeben hat.
    // Leer ist die Vorgabe und bleibt es, bis jemand ausdruecklich anhakt.
    std::vector<std::string> powerDeviceOptIn;

    //--- Device enables ---
    Auswahl wahl;

    //--- App behaviour ---
    bool autostart      = false;
    bool minimizeToTray = true;
    bool autoApply      = true;
    int  windowX        = -1;  // -1 = CW_USEDEFAULT
    int  windowY        = -1;
    int  themeId        = 0;   // 0=Dark, 1=Light, 2=Colorblind
    int  langId         = 1;   // 0=EN, 1=DE
    std::string lastProfile;

    // Fuer welches Thema eines anderen Programms die gemeinsame Farbe gerade gilt, sonst leer.
    std::string thema;
    // Erst damit gelten die Punkte des Themas. Nur rufen, wenn niemand die Kanaele liest.
    void VerteileThema() {
        for (auto& c : aura) c.abstimmung.thema = thema;
        for (auto& c : ram)  c.abstimmung.thema = thema;
        for (ChannelConfig* c : { &steelseries, &keyboard, &edge }) c->abstimmung.thema = thema;
    }

    //--- Channel correction (per device zone) ---
    ChannelConfig aura[8];
    ChannelConfig ram[4];
    ChannelConfig steelseries;
    ChannelConfig keyboard;
    ChannelConfig edge;

    //--- Generic per-zone lighting model (device-independent, used by the
    //    visual layout editor and the per-zone adapters). Colour values are
    //    known/baked, never read from vendor software. ---
    std::vector<LightZone> mouseZones;     // SteelSeries Rival 600 (8, known)
    std::vector<LightZone> auraZones;      // filled from Aura 0xB0 scan (later)
    std::vector<LightZone> ramZones;       // filled from SMBus scan (later)
    std::vector<LightZone> keyboardZones;  // one entry per key, from the KB matrix

    // Schema marker for keyboardZones only.
    //
    // Version 0 means "written by the build whose key editor seeded its colours
    // from the raw 0x2C0 region". Those colours were an artefact - the region
    // repeats with a 16-byte period and reading it at a 3-byte stride invented a
    // different colour every few keys (docs/Keyboard_Protocol.md 5.5) - so a
    // version 0 list holds colours no user ever picked, and pressing Apply once
    // was enough to persist them. They are dropped on load rather than shown
    // back as if they were choices.
    //
    // Version 1 lists are seeded from the profile's live colour and edited by
    // hand, so they are kept.
    int keyboardZonesVersion = 0;
    static const int KEYBOARD_ZONES_SCHEMA = 1;

    RGBConfig() { InitNames(); InitZones(); }

    //--- Persistence ---

    // Der Dienst speichert neben sich. Die Datei unter %APPDATA% stammt aus einer
    // aelteren Fassung und gilt, solange es dort keine gibt.
    static std::wstring Frueher() { return ablage::Frueher() + L"\\config.json"; }
    static std::wstring Quelle() {
        const std::wstring neu = ablage::Daten() + L"\\config.json";
        return ablage::Da(neu) ? neu : Frueher();
    }

    void Save(const std::wstring& path) const {
        // Ensure directory exists
        size_t sl = path.find_last_of(L"\\/");
        if (sl != std::wstring::npos)
            SHCreateDirectoryExW(NULL, path.substr(0, sl).c_str(), NULL);

        json j;
        j["red"]        = red;
        j["green"]      = green;
        j["blue"]       = blue;
        j["brightness"] = brightness;
        j["speed"]      = speed;
        j["kbMode"]     = kbMode;
        j["edgeMode"]   = edgeMode;
        j["kbCustomMode"] = kbCustomMode;

        j["powerProfile"]         = powerProfile;
        j["switchManual"]         = switchManual;
        j["switchOnStandby"]      = switchOnStandby;
        j["switchOnAcDc"]         = switchOnAcDc;
        j["switchOnIdle"]         = switchOnIdle;
        j["lightsOffInPowerSave"] = lightsOffInPowerSave;
        j["powerDeviceOptIn"]     = powerDeviceOptIn;

        j["lightsOff"]       = lightsOff;
        j["savedKbMode"]     = savedKbMode;
        j["savedEdgeMode"]   = savedEdgeMode;
        j["savedBrightness"] = savedBrightness;
        j["savedR"]          = savedR;
        j["savedG"]          = savedG;
        j["savedB"]          = savedB;

        Auswahl weitere = wahl;
        for (const auto& n : kAlteNamen) { j[n.schluessel] = wahl.An(n.id); weitere.von.erase(n.id); }
        if (!weitere.von.empty()) j["geraete"] = weitere.von;

        j["autostart"]      = autostart;
        j["minimizeToTray"] = minimizeToTray;
        j["autoApply"]      = autoApply;
        j["windowX"]        = windowX;
        j["windowY"]        = windowY;
        j["themeId"]        = themeId;
        j["langId"]         = langId;
        j["lastProfile"]    = lastProfile;
        if (!thema.empty()) j["thema"] = thema;

        auto chOut = [](const ChannelConfig& c) -> json {
            json o = {{"name", c.name}, {"enabled", c.enabled},
                    {"r", c.red_adjust}, {"g", c.green_adjust},
                    {"b", c.blue_adjust}, {"br", c.brightness},
                    {"ovr", c.override_active},
                    {"or", c.override_r}, {"og", c.override_g}, {"ob", c.override_b}};
            if (c.absenkung) o["absenkung"] = c.absenkung;
            for (const auto& p : c.abstimmung.punkte) {
                json e = {p.von[0], p.von[1], p.von[2], p.nach[0], p.nach[1], p.nach[2]};
                if (!p.thema.empty()) e.push_back(p.thema);
                o["abstimmung"].push_back(e);
            }
            return o;
        };
        for (int i = 0; i < 8; i++) j["aura"][i] = chOut(aura[i]);
        for (int i = 0; i < 4; i++) j["ram"][i]  = chOut(ram[i]);
        j["steelseries"] = chOut(steelseries);
        j["keyboard"]    = chOut(keyboard);
        j["edge"]        = chOut(edge);

        // Generic zone model
        auto zonesOut = [](const std::vector<LightZone>& zs) -> json {
            json a = json::array();
            for (const auto& z : zs) a.push_back(z.to_json());
            return a;
        };
        j["mouseZones"]    = zonesOut(mouseZones);
        j["auraZones"]     = zonesOut(auraZones);
        j["ramZones"]      = zonesOut(ramZones);
        j["keyboardZones"] = zonesOut(keyboardZones);
        j["keyboardZonesVersion"] = KEYBOARD_ZONES_SCHEMA;

        // Erst daneben schreiben, dann umbenennen: ein Abbruch mittendrin liesse
        // sonst eine halbe Datei zurueck, und Load() verwirft die ganze.
        const std::wstring neu = path + L".neu";
        {
            std::ofstream f(neu);
            if (!f || !(f << std::setw(4) << j) || !f.flush()) return;
        }
        MoveFileExW(neu.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    }

    void Load(const std::wstring& path) {
        InitNames();  // ensure defaults before overwriting from disk
        InitZones();  // generic zone defaults (known colours)

        std::ifstream f(path);
        if (!f) { MigrateLegacy(); return; }

        try {
            json j; f >> j;
            red        = (uint8_t)j.value("red",        (int)red);
            green      = (uint8_t)j.value("green",      (int)green);
            blue       = (uint8_t)j.value("blue",       (int)blue);
            brightness = (uint8_t)j.value("brightness", (int)brightness);
            speed      = (uint8_t)j.value("speed",      (int)speed);
            kbMode     = (uint8_t)j.value("kbMode",     (int)kbMode);
            edgeMode   = (uint8_t)j.value("edgeMode",   (int)edgeMode);
            kbCustomMode = (uint8_t)j.value("kbCustomMode", (int)kbCustomMode);

            // Fehlen die Felder (Konfig einer aelteren Fassung), bleibt es bei
            // "an" mit den Vorgaben - ein Upgrade darf niemandem das Licht
            // ausschalten.
            powerProfile         = j.value("powerProfile",         powerProfile);
            switchManual         = j.value("switchManual",         switchManual);
            switchOnStandby      = j.value("switchOnStandby",      switchOnStandby);
            switchOnAcDc         = j.value("switchOnAcDc",         switchOnAcDc);
            switchOnIdle         = j.value("switchOnIdle",         switchOnIdle);
            lightsOffInPowerSave = j.value("lightsOffInPowerSave", lightsOffInPowerSave);
            if (j.contains("powerDeviceOptIn") && j["powerDeviceOptIn"].is_array())
                powerDeviceOptIn = j["powerDeviceOptIn"].get<std::vector<std::string>>();

            lightsOff       = j.value("lightsOff", lightsOff);
            savedKbMode     = (uint8_t)j.value("savedKbMode",     (int)savedKbMode);
            savedEdgeMode   = (uint8_t)j.value("savedEdgeMode",   (int)savedEdgeMode);
            savedBrightness = (uint8_t)j.value("savedBrightness", (int)savedBrightness);
            savedR          = (uint8_t)j.value("savedR", (int)savedR);
            savedG          = (uint8_t)j.value("savedG", (int)savedG);
            savedB          = (uint8_t)j.value("savedB", (int)savedB);

            for (const auto& n : kAlteNamen) wahl.Setze(n.id, j.value(n.schluessel, wahl.An(n.id)));
            if (j.contains("geraete") && j["geraete"].is_object())
                for (const auto& [id, an] : j["geraete"].items()) if (an.is_boolean()) wahl.Setze(id, an.get<bool>());

            autostart      = j.value("autostart",      autostart);
            minimizeToTray = j.value("minimizeToTray", minimizeToTray);
            autoApply      = j.value("autoApply",      autoApply);
            windowX        = j.value("windowX", windowX);
            windowY        = j.value("windowY", windowY);
            themeId        = j.value("themeId", themeId);
            langId         = j.value("langId",  langId);
            lastProfile    = j.value("lastProfile", lastProfile);
            thema          = j.contains("thema") && j["thema"].is_string() ? j["thema"].get<std::string>() : "";

            auto loadCh = [](const json& src, ChannelConfig& dst) {
                if (src.contains("name"))    dst.name         = src["name"].get<std::string>();
                dst.enabled     = src.value("enabled", dst.enabled);
                dst.red_adjust  = src.value("r",  dst.red_adjust);
                dst.green_adjust= src.value("g",  dst.green_adjust);
                dst.blue_adjust = src.value("b",  dst.blue_adjust);
                dst.brightness  = src.value("br", dst.brightness);
                dst.absenkung   = (std::max)(0, (std::min)(200, src.value("absenkung", 0)));
                // Absent in configs written by older builds -> override_active
                // stays false and the channel keeps following the global colour.
                dst.override_active = src.value("ovr", dst.override_active);
                dst.override_r  = (uint8_t)src.value("or", (int)dst.override_r);
                dst.override_g  = (uint8_t)src.value("og", (int)dst.override_g);
                dst.override_b  = (uint8_t)src.value("ob", (int)dst.override_b);
                // Ein Punkt in falscher Form faellt weg, nicht die ganze Datei.
                dst.abstimmung.punkte.clear();
                if (src.contains("abstimmung") && src["abstimmung"].is_array())
                    for (const auto& p : src["abstimmung"]) {
                        if (!p.is_array() || p.size() < 6 || p.size() > 7 || (p.size() == 7 && !p[6].is_string())) continue;
                        uint8_t w[6] = {0};
                        bool gut = true;
                        for (int i = 0; i < 6; i++) {
                            gut = gut && p[i].is_number_unsigned() && p[i].get<unsigned>() <= 255;
                            if (gut) w[i] = (uint8_t)p[i].get<unsigned>();
                        }
                        if (gut) dst.abstimmung.Merke(w, w + 3, p.size() == 7 ? p[6].get<std::string>() : "");
                    }
            };
            if (j.contains("aura") && j["aura"].is_array())
                for (int i = 0; i < 8 && i < (int)j["aura"].size(); i++)
                    loadCh(j["aura"][i], aura[i]);
            if (j.contains("ram") && j["ram"].is_array())
                for (int i = 0; i < 4 && i < (int)j["ram"].size(); i++)
                    loadCh(j["ram"][i], ram[i]);
            if (j.contains("steelseries")) loadCh(j["steelseries"], steelseries);
            if (j.contains("keyboard"))    loadCh(j["keyboard"],    keyboard);
            if (j.contains("edge"))        loadCh(j["edge"],        edge);
            VerteileThema();

            // Generic zone model. If absent (older config) -> migration: keep the
            // baked defaults but seed their base colour from the loaded global
            // colour so upgrading users keep their last colour.
            auto loadZones = [](const json& j, const char* key, std::vector<LightZone>& out) -> bool {
                if (!j.contains(key) || !j[key].is_array() || j[key].empty()) return false;
                out.clear();
                for (const auto& z : j[key]) { LightZone lz; lz.from_json(z); out.push_back(lz); }
                return true;
            };
            if (!loadZones(j, "mouseZones", mouseZones))
                for (auto& z : mouseZones) z.color = { red, green, blue };
            loadZones(j, "auraZones",     auraZones);
            loadZones(j, "ramZones",      ramZones);

            // Key colours are only restored from a list this build wrote. An
            // older list carries the display artefact described above; showing
            // it back would present invented colours as the user's own saved
            // choices, which is the same defect as reporting an unverified
            // write as success.
            keyboardZonesVersion = j.value("keyboardZonesVersion", 0);
            if (keyboardZonesVersion >= KEYBOARD_ZONES_SCHEMA)
                loadZones(j, "keyboardZones", keyboardZones);
            else
                keyboardZones.clear();
        } catch (...) {}
    }

private:
    void InitNames() {
        for (int i = 0; i < 8; i++) aura[i].name = "ASUS Channel " + std::to_string(i);
        for (int i = 0; i < 4; i++) ram[i].name  = "RAM Slot "     + std::to_string(i);
        steelseries.name = "SteelSeries Mouse";
        keyboard.name    = "Keyboard";
        edge.name        = "Keyboard Edge";
    }

    // Seed the generic zone model with known defaults. Mouse zones are fully
    // known (see docs/Mouse_Protocol.md); the other device zone lists are filled
    // from the hardware scan in later phases, so they start empty.
    void InitZones() {
        mouseZones = ZoneDefaults::Rival600({ red, green, blue });
        auraZones.clear();
        ramZones.clear();
        keyboardZones.clear();
    }

    // One-time migration from old separate .cfg files on first run after upgrade
    void MigrateLegacy() {
        wchar_t oldBase[MAX_PATH];
        if (SHGetFolderPathW(NULL, CSIDL_APPDATA, NULL, 0, oldBase) != S_OK) return;
        std::wstring dir = std::wstring(oldBase) + L"\\OneClickRGB";

        // --- app_settings.cfg (lang, theme, windowX/Y, lastProfile) ---
        std::ifstream appCfg(dir + L"\\app_settings.cfg");
        if (appCfg.is_open()) {
            std::string line;
            while (std::getline(appCfg, line)) {
                if (line.find("lang=de") != std::string::npos)
                    langId = 1;
                if (line.find("theme=") == 0)
                    try { themeId = std::stoi(line.substr(6)); } catch (...) {}
                if (line.find("windowX=") == 0)
                    try { windowX = std::stoi(line.substr(8)); } catch (...) {}
                if (line.find("windowY=") == 0)
                    try { windowY = std::stoi(line.substr(8)); } catch (...) {}
                if (line.find("lastProfile=") == 0)
                    lastProfile = line.substr(12);
            }
        }

        // --- channels.cfg (per-channel correction values) ---
        std::map<std::string, int> vals;
        std::ifstream chCfg(dir + L"\\channels.cfg");
        if (chCfg.is_open()) {
            std::string line;
            while (std::getline(chCfg, line)) {
                auto eq = line.find('=');
                if (eq != std::string::npos)
                    try { vals[line.substr(0, eq)] = std::stoi(line.substr(eq + 1)); } catch (...) {}
            }
            for (int i = 0; i < 8; i++) {
                std::string p = "aura" + std::to_string(i);
                if (vals.count(p + "_enabled"))    aura[i].enabled      = vals[p + "_enabled"] != 0;
                if (vals.count(p + "_red"))        aura[i].red_adjust   = vals[p + "_red"];
                if (vals.count(p + "_green"))      aura[i].green_adjust = vals[p + "_green"];
                if (vals.count(p + "_blue"))       aura[i].blue_adjust  = vals[p + "_blue"];
                if (vals.count(p + "_brightness")) aura[i].brightness   = vals[p + "_brightness"];
            }
            for (int i = 0; i < 4; i++) {
                std::string p = "ram" + std::to_string(i);
                if (vals.count(p + "_enabled"))    ram[i].enabled      = vals[p + "_enabled"] != 0;
                if (vals.count(p + "_red"))        ram[i].red_adjust   = vals[p + "_red"];
                if (vals.count(p + "_green"))      ram[i].green_adjust = vals[p + "_green"];
                if (vals.count(p + "_blue"))       ram[i].blue_adjust  = vals[p + "_blue"];
                if (vals.count(p + "_brightness")) ram[i].brightness   = vals[p + "_brightness"];
            }
            auto loadOld = [&](const std::string& pref, ChannelConfig& cfg) {
                if (vals.count(pref + "_enabled"))    cfg.enabled      = vals[pref + "_enabled"] != 0;
                if (vals.count(pref + "_red"))        cfg.red_adjust   = vals[pref + "_red"];
                if (vals.count(pref + "_green"))      cfg.green_adjust = vals[pref + "_green"];
                if (vals.count(pref + "_blue"))       cfg.blue_adjust  = vals[pref + "_blue"];
                if (vals.count(pref + "_brightness")) cfg.brightness   = vals[pref + "_brightness"];
            };
            loadOld("steelseries", steelseries);
            loadOld("keyboard",    keyboard);
            loadOld("edge",        edge);
        }
    }
};
