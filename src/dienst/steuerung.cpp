#define _CRT_SECURE_NO_WARNINGS
#include "dienst/steuerung.h"
#include "version.h"

#include <algorithm>
#include <chrono>
#include <set>

namespace {

struct Name { const char* id; uint8_t wert; };

// Nur Modi, die das Fenster auch anbietet. Freie Modusbytes nimmt der Dienst nicht.
const Name kTastatur[] = {
    {"static", KB_MODE_STATIC},       {"breathing", KB_MODE_BREATHING},
    {"spectrum", KB_MODE_SPECTRUM},   {"wave_short", KB_MODE_WAVE_SHORT},
    {"wave_long", KB_MODE_WAVE_LONG}, {"color_wheel", KB_MODE_COLOR_WHEEL},
    {"reactive", KB_MODE_REACTIVE},   {"ripple", KB_MODE_RIPPLE},
    {"starlight", KB_MODE_STARLIGHT}, {"rainbow", KB_MODE_RAINBOW},
    {"hurricane", KB_MODE_HURRICANE},
};
const Name kKante[] = {
    {"static", EDGE_MODE_STATIC}, {"breathing", EDGE_MODE_BREATHING},
    {"wave", EDGE_MODE_WAVE},     {"spectrum", EDGE_MODE_SPECTRUM},
    {"off", EDGE_MODE_OFF},
};

struct Teil {
    const char* id; const char* name;
    bool Lichtstand::*an; Ergebnis Anwendebefund::*erg; bool ruecklesbar;
};
const Teil kTeile[] = {
    {"aura",     "ASUS Aura",             &Lichtstand::enableAura,     &Anwendebefund::aura,     false},
    {"maus",     "SteelSeries Rival 600", &Lichtstand::enableMouse,    &Anwendebefund::maus,     false},
    {"tastatur", "EVision-Tastatur",      &Lichtstand::enableKeyboard, &Anwendebefund::tastatur, true},
    {"kante",    "Tastatur-Kante",        &Lichtstand::enableEdge,     &Anwendebefund::kante,    true},
    {"ram",      "G.Skill RAM",           &Lichtstand::enableRAM,      &Anwendebefund::ram,      false},
};

const char* Wort(Ergebnis e) {
    switch (e) {
        case Ergebnis::NichtGewaehlt: return "nicht_gewaehlt";
        case Ergebnis::Bestaetigt:    return "bestaetigt";
        case Ergebnis::Abweichung:    return "abweichung";
        case Ergebnis::Gesendet:      return "gesendet";
        case Ergebnis::Fehler:        return "fehler";
        case Ergebnis::Trocken:       return "trocken";
        default:                      return "unbekannt";
    }
}

template <size_t N> bool Finde(const Name (&t)[N], const std::string& id, uint8_t& aus) {
    for (const auto& n : t) if (id == n.id) { aus = n.wert; return true; }
    return false;
}
template <size_t N> std::string Heisst(const Name (&t)[N], uint8_t w) {
    for (const auto& n : t) if (n.wert == w) return n.id;
    char b[8]; snprintf(b, sizeof(b), "0x%02X", w); return b;
}

struct Abweisung { const char* fehler; std::string text; };

[[noreturn]] void Weise(const char* fehler, const std::string& text) { throw Abweisung{fehler, text}; }

// Ein Feld, das niemand kennt, wird abgewiesen statt uebergangen: der Aufrufer
// glaubt sonst, es habe gewirkt.
void NurFelder(const json& a, std::set<std::string> erlaubt) {
    erlaubt.insert("v"); erlaubt.insert("befehl");
    for (auto it = a.begin(); it != a.end(); ++it)
        if (!erlaubt.count(it.key())) Weise("unbekanntes_feld", it.key().substr(0, 40));
}
bool Wahr(const json& a, const char* feld, bool vorgabe) {
    if (!a.contains(feld)) return vorgabe;
    if (!a[feld].is_boolean()) Weise("ungueltig", std::string(feld) + " muss true oder false sein");
    return a[feld].get<bool>();
}
uint8_t Zahl(const json& a, const char* feld, int max) {
    const json& w = a[feld];
    // Erst der Typ, dann die Grenzen in voller Breite: 4294967296 darf nicht zu 0 werden.
    if (!w.is_number_integer() || w.get<double>() < 0 || w.get<double>() > max)
        Weise("ungueltig", std::string(feld) + " muss eine ganze Zahl von 0 bis " + std::to_string(max) + " sein");
    return (uint8_t)w.get<int>();
}
std::string Text(const json& a, const char* feld) {
    if (!a[feld].is_string()) Weise("ungueltig", std::string(feld) + " muss ein Text sein");
    return a[feld].get<std::string>();
}
void Farbe(const json& a, Lichtstand& st) {
    const std::string s = Text(a, "farbe");
    bool ok = s.size() == 7 && s[0] == '#';
    for (size_t i = 1; ok && i < 7; i++) ok = isxdigit((unsigned char)s[i]) != 0;
    if (!ok) Weise("ungueltig", "farbe muss #RRGGBB sein");
    const unsigned long v = strtoul(s.c_str() + 1, nullptr, 16);
    st.red = (uint8_t)(v >> 16); st.green = (uint8_t)(v >> 8); st.blue = (uint8_t)v;
}
bool Gleich(const Lichtstand& a, const Lichtstand& b) {
    if (a.red != b.red || a.green != b.green || a.blue != b.blue || a.brightness != b.brightness ||
        a.speed != b.speed || a.kbMode != b.kbMode || a.edgeMode != b.edgeMode) return false;
    for (const auto& t : kTeile) if (a.*t.an != b.*t.an) return false;
    return true;
}
bool Sauber(const Lichtstand& st, const Anwendebefund& b) {
    for (const auto& t : kTeile)
        if (st.*t.an && b.*t.erg != Ergebnis::Bestaetigt && b.*t.erg != Ergebnis::Gesendet && b.*t.erg != Ergebnis::Trocken)
            return false;
    return true;
}

void InsBuch(RGBConfig& c, const Lichtstand& st) {
    c.red = st.red; c.green = st.green; c.blue = st.blue;
    c.brightness = st.brightness; c.speed = st.speed;
    c.kbMode = st.kbMode; c.edgeMode = st.edgeMode;
    c.enableAura = st.enableAura; c.enableMouse = st.enableMouse;
    c.enableKeyboard = st.enableKeyboard; c.enableRAM = st.enableRAM; c.enableEdge = st.enableEdge;
}
void Merke(RGBConfig& c, const Lichtstand& st) {
    c.savedR = st.red; c.savedG = st.green; c.savedB = st.blue;
    c.savedKbMode = st.kbMode; c.savedEdgeMode = st.edgeMode; c.savedBrightness = st.brightness;
}

const double kMarkenMax = 40, kMarkenJeSekunde = 20;

} // namespace

Steuerung::Steuerung(Optionen o) : opt_(o), geraete_(cfg_, nullptr, nullptr) {
    geraete_.trockenlauf = o.trocken;
    marken_ = kMarkenMax;
    markenZeit_ = GetTickCount64();
}

Steuerung::~Steuerung() {
    { std::lock_guard<std::mutex> l(m_); ende_ = true; }
    cv_.notify_all();
    if (arbeiter_.joinable()) arbeiter_.join();
}

void Steuerung::Start() {
    if (opt_.dateien) cfg_.Load();
    if (!opt_.trocken) geraete_.InitAsusHardware();
    {
        std::lock_guard<std::mutex> l(m_);
        stand_ = LichtstandAus(cfg_);
        cfg_.edgeMode = stand_.edgeMode;
        reset_ = true;
        Wuensche();
    }
    arbeiter_ = std::thread([this] { Schleife(); });
}

unsigned long long Steuerung::Wuensche() {
    ++wunsch_;
    cv_.notify_all();
    return wunsch_;
}

void Steuerung::Schleife() {
    std::unique_lock<std::mutex> l(m_);
    for (;;) {
        cv_.wait(l, [this] { return ende_ || (!schlaeft_ && wunsch_ > fertig_); });
        if (ende_) break;

        // Schnelle Folgen (Regler, Automatik) fallen zu einer Anwendung zusammen.
        // Das schont den Speicher der Tastatur, in den jede Anwendung schreibt.
        const ULONGLONG jetzt = GetTickCount64();
        if (zuletzt_ && jetzt - zuletzt_ < opt_.abstandMs) {
            cv_.wait_for(l, std::chrono::milliseconds(opt_.abstandMs - (jetzt - zuletzt_)), [this] { return ende_; });
            continue;
        }

        const unsigned long long gen = wunsch_;
        const Lichtstand st = stand_;
        const bool aus = cfg_.lightsOff, reset = reset_;
        reset_ = false;
        anwendet_ = true;
        l.unlock();

        if (reset) geraete_.FullHIDReset(st.enableRAM);
        if (aus) geraete_.ApplyLightsOff(st);
        else     geraete_.ApplyColors(st);

        l.lock();
        anwendet_ = false;
        befund_  = geraete_.befund;
        fertig_  = gen;
        zuletzt_ = GetTickCount64();
        cv_.notify_all();
        if (schmutzig_) {
            schmutzig_ = false;
            if (opt_.dateien) {
                const RGBConfig kopie = cfg_;
                l.unlock();
                kopie.Save();
                l.lock();
            }
        }
    }
    if (schmutzig_ && opt_.dateien) cfg_.Save();
}

void Steuerung::Schlafen() {
    Lichtstand st;
    // Mit Frist: Windows gibt dem Weg in den Standby rund zwei Sekunden.
    const ULONGLONG bis = GetTickCount64() + 1200;
    {
        std::unique_lock<std::mutex> l(m_);
        schlaeft_ = true;
        st = stand_;
        // Eine angefangene Anwendung erst fertig werden lassen. Sonst schreibt
        // sie nach dem Ausschalten, und der Rechner schlaeft mit Licht.
        cv_.wait_until(l, std::chrono::steady_clock::now() + std::chrono::milliseconds(1200), [this] { return !anwendet_; });
    }
    const ULONGLONG jetzt = GetTickCount64();
    geraete_.ApplyLightsOff(st, jetzt < bis ? (int)(bis - jetzt) : 0);
}

void Steuerung::Aufgewacht() {
    std::lock_guard<std::mutex> l(m_);
    schlaeft_ = false;
    reset_ = true;
    Wuensche();
}

bool Steuerung::Erlaubt() {
    const ULONGLONG jetzt = GetTickCount64();
    marken_ = (std::min)(kMarkenMax, marken_ + (jetzt - markenZeit_) * kMarkenJeSekunde / 1000.0);
    markenZeit_ = jetzt;
    if (marken_ < 1) return false;
    marken_ -= 1;
    return true;
}

std::string Steuerung::Antworte(const std::string& anfrage) {
    json r;
    try {
        { std::lock_guard<std::mutex> l(m_); if (!Erlaubt()) Weise("zu_oft", "hoechstens 20 Anfragen je Sekunde"); }
        const json a = json::parse(anfrage, nullptr, false);
        if (a.is_discarded() || !a.is_object()) Weise("kein_json", "erwartet wird ein JSON-Objekt");
        if (!a.contains("v") || !a["v"].is_number_integer() || a["v"] != 1) Weise("fassung", "dieser Dienst spricht v 1");
        if (!a.contains("befehl")) Weise("unbekannter_befehl", "befehl fehlt");
        r = Fuehre(a);
        r["ok"] = true;
    } catch (const Abweisung& w) {
        r = { {"ok", false}, {"fehler", w.fehler}, {"text", w.text} };
    } catch (const std::exception&) {
        r = { {"ok", false}, {"fehler", "intern"}, {"text", "Anfrage nicht ausgefuehrt"} };
    }
    r["v"] = 1;
    return r.dump(-1, ' ', false, json::error_handler_t::replace);
}

json Steuerung::Stand() {
    json an, erg;
    for (const auto& t : kTeile) { an[t.id] = stand_.*t.an; erg[t.id] = Wort(befund_.*t.erg); }
    char f[8]; snprintf(f, sizeof(f), "#%02X%02X%02X", stand_.red, stand_.green, stand_.blue);
    return { {"version", OCRGB_VERSION_TEXT}, {"trocken", opt_.trocken}, {"aus", cfg_.lightsOff},
             {"farbe", f}, {"helligkeit", stand_.brightness}, {"tempo", stand_.speed},
             {"tastatur", Heisst(kTastatur, stand_.kbMode)}, {"kante", Heisst(kKante, stand_.edgeMode)},
             {"an", an}, {"ergebnis", erg}, {"offen", wunsch_ > fertig_} };
}

json Steuerung::Liste() {
    json l = json::array();
    for (const auto& t : kTeile)
        l.push_back({ {"id", t.id}, {"name", t.name}, {"an", stand_.*t.an},
                      {"ruecklesbar", t.ruecklesbar}, {"ergebnis", Wort(befund_.*t.erg)} });
    json kb = json::array(), ka = json::array();
    for (const auto& n : kTastatur) kb.push_back(n.id);
    for (const auto& n : kKante) ka.push_back(n.id);
    return { {"geraete", l}, {"tastatur_effekte", kb}, {"kante_effekte", ka} };
}

json Steuerung::WarteUndAntworte(std::unique_lock<std::mutex>& l, unsigned long long gen, bool warten) {
    if (warten)
        cv_.wait_for(l, std::chrono::seconds(8), [&] { return ende_ || fertig_ >= gen; });
    return Stand();
}

json Steuerung::Setzen(const json& a) {
    NurFelder(a, {"farbe", "helligkeit", "tempo", "tastatur", "kante", "an", "einschalten", "warten"});
    const bool warten = Wahr(a, "warten", true), ein = Wahr(a, "einschalten", false);

    std::unique_lock<std::mutex> l(m_);
    Lichtstand neu = stand_;   // erst alles pruefen, dann uebernehmen
    if (a.contains("farbe")) Farbe(a, neu);
    if (a.contains("helligkeit")) neu.brightness = Zahl(a, "helligkeit", EFFECT_BRIGHTNESS_MAX);
    if (a.contains("tempo"))      neu.speed      = Zahl(a, "tempo", EFFECT_SPEED_MAX);
    if (a.contains("tastatur") && !Finde(kTastatur, Text(a, "tastatur"), neu.kbMode)) Weise("ungueltig", "tastatur: unbekannter Effekt");
    if (a.contains("kante") && !Finde(kKante, Text(a, "kante"), neu.edgeMode)) Weise("ungueltig", "kante: unbekannter Effekt");
    if (a.contains("an")) {
        if (!a["an"].is_object()) Weise("ungueltig", "an muss ein Objekt sein");
        for (auto it = a["an"].begin(); it != a["an"].end(); ++it) {
            const Teil* t = nullptr;
            for (const auto& k : kTeile) if (it.key() == k.id) t = &k;
            if (!t || !it->is_boolean()) Weise("ungueltig", "an: " + it.key().substr(0, 40));
            neu.*(t->an) = it->get<bool>();
        }
    }

    const bool warAus = cfg_.lightsOff, anders = !Gleich(neu, stand_);
    if (anders) { stand_ = neu; InsBuch(cfg_, neu); schmutzig_ = true; }
    if (warAus && anders) Merke(cfg_, neu);
    if (warAus && ein) { cfg_.lightsOff = false; schmutzig_ = true; }

    // Ausgeschaltet bleibt ausgeschaltet: eine Automatik, die nur die Farbe
    // nachzieht, darf das Licht nicht einschalten. Gemerkt wird sie trotzdem.
    const bool nurGemerkt = warAus && !ein;
    const bool noetig = !nurGemerkt && (anders || ein || (fertig_ == wunsch_ && !Sauber(stand_, befund_)));
    const unsigned long long gen = (noetig || (nurGemerkt && anders)) ? Wuensche() : wunsch_;
    json r = WarteUndAntworte(l, gen, warten);
    r["angewendet"] = noetig;
    return r;
}

json Steuerung::Fuehre(const json& a) {
    if (!a["befehl"].is_string()) Weise("unbekannter_befehl", "befehl muss ein Text sein");
    const std::string b = a["befehl"].get<std::string>();
    if (b == "setzen") return Setzen(a);
    if (b == "stand" || b == "geraete" || b == "beenden") NurFelder(a, {});
    else if (b == "aus" || b == "zurueck" || b == "anwenden") NurFelder(a, {"warten"});
    else Weise("unbekannter_befehl", b.substr(0, 40));

    const bool warten = Wahr(a, "warten", true);
    std::unique_lock<std::mutex> l(m_);
    if (b == "stand")   return Stand();
    if (b == "geraete") return Liste();
    if (b == "beenden") { if (beiBeenden) beiBeenden(); return Stand(); }
    if (b == "aus" && !cfg_.lightsOff) {
        Merke(cfg_, stand_);
        cfg_.lightsOff = true;
        schmutzig_ = true;
    }
    if (b == "zurueck") {
        if (!cfg_.lightsOff) Weise("nichts_zurueck", "die Beleuchtung ist nicht ausgeschaltet");
        stand_.red = cfg_.savedR; stand_.green = cfg_.savedG; stand_.blue = cfg_.savedB;
        stand_.kbMode = cfg_.savedKbMode; stand_.edgeMode = NormalizeEdgeMode(cfg_.savedEdgeMode);
        stand_.brightness = cfg_.savedBrightness;
        InsBuch(cfg_, stand_);
        cfg_.lightsOff = false;
        schmutzig_ = true;
    }
    if (b == "anwenden") reset_ = true;
    return WarteUndAntworte(l, Wuensche(), warten);
}
