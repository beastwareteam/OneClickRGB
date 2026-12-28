// Die Woerter der Schnittstelle. Dienst und Fenster uebersetzen mit derselben Liste.
#pragma once
#include "kern/geraete.h"

namespace namen {

struct Name { const char* id; uint8_t wert; };

// Nur Modi, die das Fenster auch anbietet. Freie Modusbytes nimmt der Dienst nicht.
inline const Name kTastatur[] = {
    {"static", KB_MODE_STATIC},       {"breathing", KB_MODE_BREATHING},
    {"spectrum", KB_MODE_SPECTRUM},   {"wave_short", KB_MODE_WAVE_SHORT},
    {"wave_long", KB_MODE_WAVE_LONG}, {"color_wheel", KB_MODE_COLOR_WHEEL},
    {"reactive", KB_MODE_REACTIVE},   {"ripple", KB_MODE_RIPPLE},
    {"starlight", KB_MODE_STARLIGHT}, {"rainbow", KB_MODE_RAINBOW},
    {"hurricane", KB_MODE_HURRICANE},
};
inline const Name kKante[] = {
    {"static", EDGE_MODE_STATIC}, {"breathing", EDGE_MODE_BREATHING},
    {"wave", EDGE_MODE_WAVE},     {"spectrum", EDGE_MODE_SPECTRUM},
    {"off", EDGE_MODE_OFF},
};

// Welches Modusbyte die Tastenfarben anzeigt, ist nicht gemessen. Diese fuenf hat
// die Messreihe vom 2026-08-17 gespeichert, ohne dass etwas animierte; sie sind
// Kandidaten, und andere nimmt der Dienst nicht. 0xFF heisst "keiner gewaehlt".
inline const uint8_t kTastenModus[] = { 0x00, 0x04, 0x09, 0x13, 0x14 };
inline const int     kTastenModusZahl = (int)(sizeof(kTastenModus) / sizeof(kTastenModus[0]));

template <size_t N> bool Finde(const Name (&t)[N], const std::string& id, uint8_t& aus) {
    for (const auto& n : t) if (id == n.id) { aus = n.wert; return true; }
    return false;
}
// nullptr, wenn das Byte keinen Namen hat.
template <size_t N> const char* Heisst(const Name (&t)[N], uint8_t w) {
    for (const auto& n : t) if (n.wert == w) return n.id;
    return nullptr;
}

inline std::string Farbe(uint8_t r, uint8_t g, uint8_t b) {
    char f[8]; snprintf(f, sizeof(f), "#%02X%02X%02X", r, g, b); return f;
}
// Nur "#RRGGBB".
inline bool LiesFarbe(const std::string& s, uint8_t& r, uint8_t& g, uint8_t& b) {
    if (s.size() != 7 || s[0] != '#') return false;
    for (size_t i = 1; i < 7; i++) if (!isxdigit((unsigned char)s[i])) return false;
    const unsigned long v = strtoul(s.c_str() + 1, nullptr, 16);
    r = (uint8_t)(v >> 16); g = (uint8_t)(v >> 8); b = (uint8_t)v;
    return true;
}

// Der Name eines Themas kommt von aussen: kurz, und nichts, was eine Zeile bricht.
inline bool ThemaGut(const std::string& s) {
    return !s.empty() && s.size() <= 80 && std::none_of(s.begin(), s.end(), [](char c) { return (unsigned char)c < 32; });
}

// Die Abstimmung eines Geraets als [{"bei","farbe","thema"}]; ohne Thema fehlt das Feld.
inline json Punkte(const Abstimmung& a) {
    json l = json::array();
    for (const auto& p : a.punkte) {
        l.push_back({ {"bei", Farbe(p.von[0], p.von[1], p.von[2])}, {"farbe", Farbe(p.nach[0], p.nach[1], p.nach[2])} });
        if (!p.thema.empty()) l.back()["thema"] = p.thema;
    }
    return l;
}
inline bool LiesPunkte(const json& l, Abstimmung& a) {
    Abstimmung neu;
    for (const json& p : l) {
        uint8_t von[3], nach[3];
        if (!LiesFarbe(p.at("bei").get<std::string>(), von[0], von[1], von[2]) ||
            !LiesFarbe(p.at("farbe").get<std::string>(), nach[0], nach[1], nach[2])) return false;
        neu.Merke(von, nach, p.value("thema", ""));
    }
    a.punkte = neu.punkte;
    return true;
}

// Was fuer alle Farben gilt.
struct Korrekturfeld { const char* id; int ChannelConfig::* wert; int hoechstens, neutral; };
inline const Korrekturfeld kKorrektur[] = {
    {"r", &ChannelConfig::red_adjust, 200, 100}, {"g", &ChannelConfig::green_adjust, 200, 100}, {"b", &ChannelConfig::blue_adjust, 200, 100},
    {"absenkung", &ChannelConfig::absenkung, 200, 0}, {"helligkeit", &ChannelConfig::brightness, 100, 100},
};
inline json Korrektur(const ChannelConfig& c) {
    json k;
    for (const auto& f : kKorrektur) k[f.id] = c.*f.wert;
    return k;
}
// r, g und b muessen da sein; ein Dienst vor 4.1 nennt die uebrigen nicht.
inline void LiesKorrektur(const json& k, ChannelConfig& c) {
    for (const auto& f : kKorrektur) {
        const std::string id = f.id;
        c.*f.wert = id.size() == 1 ? k.at(id).get<int>() : k.value(id, f.neutral);
    }
}

// Was ein Geraet bei der gemeinsamen Farbe bekommt, auch wenn es gerade abgewaehlt ist.
inline std::string Bekommt(ChannelConfig c, const std::string& thema, uint8_t r, uint8_t g, uint8_t b) {
    c.enabled = true;
    c.abstimmung.thema = thema;
    ResolveChannelColor(c, r, g, b, r, g, b);
    return Farbe(r, g, b);
}

} // namespace namen
