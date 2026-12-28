// Uebersetzt zwischen dem Zustand des Fensters und den Nachrichten des Dienstes.
// Ohne Fensterhandles, damit tests\test_fenster.cpp es pruefen kann.
#pragma once
#include "app_config.h"
#include "dienst/namen.h"

namespace spiegel {

// Der volle Lichtstand als Anfrage. Ein Modus ohne Namen (alte Profildatei) bleibt
// weg; der Dienst behaelt dann seinen.
inline json Setzen(const Lichtstand& st, bool einschalten) {
    json a = { {"befehl", "setzen"}, {"farbe", namen::Farbe(st.red, st.green, st.blue)},
               {"helligkeit", ClampBrightness(st.brightness)}, {"tempo", ClampSpeed(st.speed)},
               {"einschalten", einschalten},
               {"an", st.wahl.von} };
    if (const char* n = namen::Heisst(namen::kTastatur, st.kbMode)) a["tastatur"] = n;
    if (const char* n = namen::Heisst(namen::kKante, st.edgeMode)) a["kante"] = n;
    return a;
}

// Uebernimmt eine Antwort von "stand". Ein Feld in falscher Form aendert nichts.
inline bool Uebernimm(const json& s, Lichtstand& st, bool& aus) {
    Lichtstand n = st;
    try {
        if (!namen::LiesFarbe(s.at("farbe").get<std::string>(), n.red, n.green, n.blue)) return false;
        n.brightness = ClampBrightness(s.at("helligkeit").get<uint8_t>());
        n.speed      = ClampSpeed(s.at("tempo").get<uint8_t>());
        namen::Finde(namen::kTastatur, s.at("tastatur").get<std::string>(), n.kbMode);
        namen::Finde(namen::kKante, s.at("kante").get<std::string>(), n.edgeMode);
        n.wahl.von = s.at("an").get<std::map<std::string, bool>>();   // genau die, die der Dienst kennt
        const bool a = s.at("aus").get<bool>();
        st = n;
        aus = a;
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

// Was "geraete" ueber die Anwesenheit sagt. Nur ein klares Nein blendet aus: ein Dienst vor
// 4.3.0 nennt nichts, und nicht lesbar ist nicht "fehlt".
struct Anwesend { bool zeigen = true; std::string modell; };
inline std::map<std::string, Anwesend> Anwesende(const json& antwort) {
    std::map<std::string, Anwesend> l;
    try {
        for (const json& g : antwort.at("geraete")) {
            Anwesend a;
            a.zeigen = !(g.contains("da") && g["da"] == false);
            if (g.contains("modell") && g["modell"].is_string()) a.modell = g["modell"].get<std::string>();
            l[g.at("id").get<std::string>()] = a;
        }
    } catch (const std::exception&) {
        l.clear();
    }
    return l;
}

// Uebernimmt "einstellungen" in die Felder, aus denen die Dialoge lesen.
inline bool Uebernimm(const json& e, RGBConfig& cfg, AsusHardwareConfig& board) {
    try {
        ChannelConfig aura[AURA_CONFIG_CHANNELS];
        AsusHardwareConfig b;
        b.valid = e.at("board").at("erkannt").get<bool>();
        b.numChannels = b.valid ? (std::min)(e.at("board").at("kanaele").get<int>(), AURA_CONFIG_CHANNELS) : 0;
        strncpy_s(b.firmware, e.at("board").at("firmware").get<std::string>().c_str(), _TRUNCATE);
        for (const json& k : e.at("kanaele")) {
            const int n = k.at("nummer").get<int>();
            if (n < 0 || n >= AURA_CONFIG_CHANNELS) continue;
            ChannelConfig c = cfg.aura[n];
            c.enabled = k.at("an").get<bool>();
            namen::LiesKorrektur(k.at("korrektur"), c);
            c.override_active = !k.at("farbe").is_null();
            if (c.override_active && !namen::LiesFarbe(k["farbe"].get<std::string>(), c.override_r, c.override_g, c.override_b)) return false;
            if (k.contains("abstimmung") && !namen::LiesPunkte(k["abstimmung"], c.abstimmung)) return false;
            aura[n] = c;
            if (k.at("vorhanden").get<bool>()) {
                b.channels[n].present = true;
                b.channels[n].ledCount = k.at("leds").get<int>();
                strncpy_s(b.channels[n].name, k.at("name").get<std::string>().c_str(), _TRUNCATE);
            }
        }
        const uint8_t modus = e.at("tasten_modus").is_null() ? (uint8_t)0xFF : e["tasten_modus"].get<uint8_t>();
        const std::string thema = e.contains("thema") && !e["thema"].is_null() ? e["thema"].get<std::string>() : "";
        ChannelConfig uebrige[4] = { cfg.steelseries, cfg.keyboard, cfg.edge, cfg.ram[0] };
        const char* const namen4[4] = { "maus", "tastatur", "kante", "ram" };
        for (int i = 0; i < 4; i++) {
            uebrige[i].abstimmung.punkte.clear();
            if (e.contains("abstimmung") && !namen::LiesPunkte(e["abstimmung"].at(namen4[i]), uebrige[i].abstimmung)) return false;
            if (e.contains("korrektur")) namen::LiesKorrektur(e["korrektur"].at(namen4[i]), uebrige[i]);
        }
        cfg.steelseries = uebrige[0];
        cfg.keyboard = uebrige[1];
        cfg.edge = uebrige[2];
        for (auto& c : cfg.ram) {
            c.abstimmung = uebrige[3].abstimmung;
            for (const auto& f : namen::kKorrektur) c.*f.wert = uebrige[3].*f.wert;
        }
        for (int i = 0; i < AURA_CONFIG_CHANNELS; i++) cfg.aura[i] = aura[i];
        cfg.thema = thema;
        cfg.VerteileThema();
        cfg.kbCustomMode = modus;
        board = b;
        return true;
    } catch (const std::exception&) {
        return false;
    }
}

inline json Kanal(int nummer, const ChannelConfig& c, bool zeigen) {
    json a = { {"befehl", "kanal"}, {"nummer", nummer}, {"an", c.enabled}, {"zeigen", zeigen}, {"farbe", nullptr},
               {"korrektur", { {"r", c.red_adjust}, {"g", c.green_adjust}, {"b", c.blue_adjust} }} };
    if (c.override_active) a["farbe"] = namen::Farbe(c.override_r, c.override_g, c.override_b);
    return a;
}

// kanal < 0: das Geraet hat keine, oder alle sind gemeint.
inline json Abstimmen(const char* geraet, int kanal) {
    json a = { {"befehl", "abstimmen"}, {"geraet", geraet} };
    if (kanal >= 0) a["kanal"] = kanal;
    return a;
}
// nach == nullptr: vergessen. thema leer: gilt fuer die Farbe, woher sie auch kommt.
inline json Abstimmen(const char* geraet, int kanal, const uint8_t bei[3], const uint8_t* nach, const std::string& thema = "") {
    json a = Abstimmen(geraet, kanal);
    a["bei"] = namen::Farbe(bei[0], bei[1], bei[2]);
    a["farbe"] = nullptr;
    if (nach) a["farbe"] = namen::Farbe(nach[0], nach[1], nach[2]);
    if (!thema.empty()) a["thema"] = thema;
    return a;
}

inline std::vector<kblayout::Key> Tasten(const json& antwort) {
    std::vector<kblayout::Key> t;
    try {
        for (const json& e : antwort.at("tasten")) {
            kblayout::Key k;
            k.col = e.at("spalte").get<int>();
            k.row = e.at("reihe").get<int>();
            if (!kblayout::SlotValid(k.col, k.row)) continue;
            k.remapOffset = kblayout::RemapOffset(k.col, k.row);
            k.colorOffset = kblayout::KeyColorOffset(k.col, k.row);
            k.assigned = true;
            k.label = e.at("name").get<std::string>();
            if (!e.at("farbe").is_null()) k.colorKnown = namen::LiesFarbe(e["farbe"].get<std::string>(), k.r, k.g, k.b);
            t.push_back(k);
        }
    } catch (const std::exception&) {
        t.clear();
    }
    return t;
}

inline json TastenSetzen(const std::vector<kblayout::Key>& tasten) {
    json f = json::object();
    for (const auto& k : tasten)
        if (k.colorKnown) f[std::to_string(k.col) + "," + std::to_string(k.row)] = namen::Farbe(k.r, k.g, k.b);
    return { {"befehl", "tasten_setzen"}, {"farben", f} };
}

// Was "erkennen" gefunden hat, zum Lesen und Weitergeben. Ein Absatz je Stand.
inline std::string ErkennungText(const json& r) {
    static const struct { const char* stand; const char* titel; } abschnitte[] = {
        {"gesteuert", "OneClickRGB steuert"},
        {"windows",   "Windows kann es beleuchten (Einstellungen, Dynamische Beleuchtung)"},
        {"marke",     "Marke bekannt, OneClickRGB steuert es noch nicht"},
        {"offen",     "Keiner bekannten Lichtmarke zugeordnet"},
    };
    static const std::pair<const char*, const char*> arten[] = {
        {"mainboard", "Mainboard"}, {"usb", "USB"}, {"ram", "Arbeitsspeicher"}, {"grafikkarte", "Grafikkarte"}, {"programme", "laufende Programme"} };
    auto art = [&](const std::string& id) { for (const auto& a : arten) if (id == a.first) return std::string(a.second); return id; };
    std::string t;
    for (const auto& a : abschnitte) {
        std::string z;
        for (const json& f : r.at("funde")) {
            if (f.at("stand") != a.stand) continue;
            const std::string marke = f.value("marke", ""), kennung = f.value("kennung", "");
            std::string name = f.value("name", "");
            if (name.empty()) name = "ohne Namen";
            if (name.compare(0, marke.size(), marke) != 0) name = marke + " " + name;
            const int n = f.value("anzahl", 1);
            z += "   " + (n > 1 ? std::to_string(n) + " x " : std::string()) + name + "  \xC2\xB7  " + art(f.at("art").get<std::string>());
            if (!kennung.empty()) z += " " + kennung;
            if (f.value("ergebnis", "") == "fehler") z += "  \xC2\xB7  antwortet nicht";
            z += "\r\n";
        }
        if (!z.empty()) t += (t.empty() ? "" : "\r\n") + std::string(a.titel) + "\r\n" + z;
    }
    if (!r.at("programme").empty()) {
        t += "\r\nL\xC3\xA4uft gerade und stellt vielleicht selbst Farben ein\r\n";
        for (const json& p : r["programme"]) t += "   " + p.get<std::string>() + "\r\n";
    }
    if (!r.at("nicht_gelesen").empty()) {
        t += "\r\nUNBEKANNT, weil nicht lesbar\r\n";
        for (const json& p : r["nicht_gelesen"]) t += "   " + art(p.get<std::string>()) + "\r\n";
    }
    return t;
}

} // namespace spiegel
