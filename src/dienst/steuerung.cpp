#define _CRT_SECURE_NO_WARNINGS
#include "dienst/steuerung.h"
#include "dienst/namen.h"
#include "version.h"

#include <algorithm>
#include <chrono>
#include <set>

using namespace namen;

namespace {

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

template <size_t N> std::string Wort(const Name (&t)[N], uint8_t w) {
    if (const char* n = Heisst(t, w)) return n;
    char b[8]; snprintf(b, sizeof(b), "0x%02X", w); return b;
}

json Da(int da) { return da < 0 ? json() : json(da == 1); }          // null: UNBEKANNT
json Oder(const std::string& s) { return s.empty() ? json() : json(s); }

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
void Farbe(const json& a, const char* feld, uint8_t& r, uint8_t& g, uint8_t& b) {
    if (!LiesFarbe(Text(a, feld), r, g, b)) Weise("ungueltig", std::string(feld) + " muss #RRGGBB sein");
}
std::string ThemaAus(const json& a) {
    const std::string s = Text(a, "thema");
    if (!ThemaGut(s)) Weise("ungueltig", "thema muss 1 bis 80 Byte lang sein, ohne Steuerzeichen");
    return s;
}
// Prueft alles, bevor etwas gilt. null: zurueck auf neutral.
void LiesTeilkorrektur(const json& k, ChannelConfig& c) {
    if (k.is_null()) { for (const auto& f : kKorrektur) c.*f.wert = f.neutral; return; }
    if (!k.is_object() || k.empty()) Weise("ungueltig", "korrektur muss ein Objekt mit Werten sein");
    ChannelConfig neu = c;
    for (auto it = k.begin(); it != k.end(); ++it) {
        const Korrekturfeld* f = nullptr;
        for (const auto& m : kKorrektur) if (it.key() == m.id) f = &m;
        if (!f) Weise("ungueltig", "korrektur: " + it.key().substr(0, 40));
        neu.*f->wert = Zahl(k, f->id, f->hoechstens);
    }
    c = neu;
}
bool Gleich(const Lichtstand& a, const Lichtstand& b) {
    if (a.red != b.red || a.green != b.green || a.blue != b.blue || a.brightness != b.brightness ||
        a.speed != b.speed || a.kbMode != b.kbMode || a.edgeMode != b.edgeMode) return false;
    for (const auto& t : Geraete::teile) if (a.wahl.An(t.id) != b.wahl.An(t.id)) return false;
    return true;
}
bool Sauber(const Lichtstand& st, const Anwendebefund& b) {
    for (int i = 0; i < kTeile; i++) {
        const Ergebnis e = b.von[i];
        if (st.wahl.An(Geraete::teile[i].id) && e != Ergebnis::Bestaetigt && e != Ergebnis::Gesendet && e != Ergebnis::Trocken) return false;
    }
    return true;
}

void InsBuch(RGBConfig& c, const Lichtstand& st) {
    c.red = st.red; c.green = st.green; c.blue = st.blue;
    c.brightness = st.brightness; c.speed = st.speed;
    c.kbMode = st.kbMode; c.edgeMode = st.edgeMode;
    c.wahl = st.wahl;
}
void Merke(RGBConfig& c, const Lichtstand& st) {
    c.savedR = st.red; c.savedG = st.green; c.savedB = st.blue;
    c.savedKbMode = st.kbMode; c.savedEdgeMode = st.edgeMode; c.savedBrightness = st.brightness;
}

const double kMarkenMax = 40, kMarkenJeSekunde = 20;

} // namespace

Steuerung::Steuerung(Optionen o)
    : opt_(o), geraete_(cfg_, [this](const wchar_t* t) { Notiere(t); },
                        [this] { std::lock_guard<std::mutex> l(zeilenM_); if (!zeilenHalten_) zeilenAb_ = zeilenBis_ + 1; }) {
    geraete_.trockenlauf = o.trocken;
    marken_ = kMarkenMax;
    markenZeit_ = GetTickCount64();
    aenderung_ = markenZeit_;   // nach einem Neustart hoeher als zuvor: sonst haelt ein Fenster den alten Stand fuer aktuell
}

Steuerung::~Steuerung() {
    { std::lock_guard<std::mutex> l(m_); ende_ = true; }
    cv_.notify_all();
    if (arbeiter_.joinable()) arbeiter_.join();
}

void Steuerung::Start() {
    if (opt_.dateien) {
        geraete_.ablage = opt_.ordner;
        if (ablage::Da(Datei())) cfg_.Load(Datei());
        else { cfg_.Load(opt_.frueher); cfg_.Save(Datei()); }
    }
    if (!opt_.trocken) {
        const erkennung::Bestand b = opt_.lies();
        geraete_.ramFremd = erkennung::RamFremd(b);
        { std::lock_guard<std::mutex> l(m_); Sieh(b, erkennung::Ordne(b)); }
        geraete_.InitAsusHardware();
    } else if (!opt_.ohne.empty()) {
        std::lock_guard<std::mutex> l(m_);
        for (int i = 0; i < kTeile; i++) da_[i].da = ("," + opt_.ohne + ",").find(std::string(",") + Geraete::teile[i].id + ",") == std::string::npos;
    }
    board_ = geraete_.asus;
    {
        std::lock_guard<std::mutex> l(m_);
        stand_ = LichtstandAus(cfg_);
        cfg_.edgeMode = stand_.edgeMode;
        reset_ = true;
        Wuensche();
    }
    arbeiter_ = std::thread([this] { Schleife(); });
}

void Steuerung::Sieh(const erkennung::Bestand& b, const std::vector<erkennung::Fund>& funde) {
    bool anders = false;
    for (int i = 0; i < kTeile; i++) {
        const erkennung::Anwesend neu = erkennung::Suche(b, funde, Geraete::teile[i].id);
        anders = anders || !(neu == da_[i]);
        da_[i] = neu;
    }
    if (anders) ++aenderung_;   // damit nachfragt, wer die Liste zeigt; zu speichern gibt es nichts
}

// Wer eine Farbe annimmt, ist da, auch wenn er beim Nachsehen noch nicht steckte.
void Steuerung::Gefunden(const Anwendebefund& b) {
    for (int i = 0; i < kTeile; i++) {
        const Ergebnis e = b.von[i];
        if (da_[i].da == 1 || (e != Ergebnis::Bestaetigt && e != Ergebnis::Abweichung && e != Ergebnis::Gesendet)) continue;
        da_[i].da = 1;
        ++aenderung_;
    }
}

unsigned long long Steuerung::Wuensche() {
    ++wunsch_;
    cv_.notify_all();
    return wunsch_;
}

void Steuerung::Schleife() {
    std::unique_lock<std::mutex> l(m_);
    for (;;) {
        cv_.wait(l, [this] { return ende_ || (!schlaeft_ && !anwendet_ && wunsch_ > fertig_); });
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
        cfg_.VerteileThema();   // nur hier und in Abstimmen: waehrend geschrieben wird, liest es der Kern
        reset_ = false;
        anwendet_ = true;
        l.unlock();

        if (reset) {
            { std::lock_guard<std::mutex> z(zeilenM_); zeilenAb_ = zeilenBis_ + 1; zeilenHalten_ = true; }
            geraete_.FullHIDReset(st.wahl.An("ram"));
        }
        if (aus) geraete_.ApplyLightsOff(st);
        else     geraete_.ApplyColors(st);
        { std::lock_guard<std::mutex> z(zeilenM_); zeilenHalten_ = false; }

        l.lock();
        befund_  = geraete_.befund;
        Gefunden(befund_);
        board_   = geraete_.asus;
        fertig_  = gen;
        zuletzt_ = GetTickCount64();
        cv_.notify_all();
        Speichere(l);
        anwendet_ = false;
        cv_.notify_all();
    }
    if (schmutzig_ && opt_.dateien) cfg_.Save(Datei());
}

// Nur rufen, wer anwendet_ haelt: zwei Schreiber wuerden sich die Datei zerlegen.
void Steuerung::Speichere(std::unique_lock<std::mutex>& l) {
    if (!schmutzig_) return;
    schmutzig_ = false;
    if (!opt_.dateien) return;
    const RGBConfig kopie = cfg_;
    l.unlock();
    kopie.Save(Datei());
    l.lock();
}

void Steuerung::Geaendert() { schmutzig_ = true; ++aenderung_; }

// Haelt den Arbeiter an, solange ein Befehl selbst mit einem Geraet spricht.
struct Steuerung::Allein {
    Allein(Steuerung& s, std::unique_lock<std::mutex>& l) : s(s), l(l) {
        const bool frei = s.cv_.wait_for(l, std::chrono::seconds(8), [&] { return s.ende_ || (!s.anwendet_ && !s.schlaeft_); });
        if (!frei || s.ende_) Weise("beschaeftigt", "die Geraete sind gerade nicht frei");
        s.anwendet_ = true;
    }
    ~Allein() {
        if (!l.owns_lock()) l.lock();
        s.anwendet_ = false;
        s.cv_.notify_all();
    }
    Steuerung& s;
    std::unique_lock<std::mutex>& l;
};

void Steuerung::Notiere(const wchar_t* text) {
    std::string z;
    const int n = WideCharToMultiByte(CP_UTF8, 0, text ? text : L"", -1, nullptr, 0, nullptr, nullptr);
    if (n > 1) { z.resize((size_t)n - 1); WideCharToMultiByte(CP_UTF8, 0, text, -1, &z[0], n, nullptr, nullptr); }
    std::lock_guard<std::mutex> l(zeilenM_);
    zeilen_.push_back(z);
    if (zeilen_.size() > opt_.zeilen) zeilen_.pop_front();
    ++zeilenBis_;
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
    json an, erg, da;
    for (int i = 0; i < kTeile; i++) {
        const char* id = Geraete::teile[i].id;
        an[id] = stand_.wahl.An(id);
        erg[id] = Wort(befund_.von[i]);
        da[id] = Da(da_[i].da);
    }
    return { {"version", OCRGB_VERSION_TEXT}, {"trocken", opt_.trocken}, {"aus", cfg_.lightsOff},
             {"farbe", namen::Farbe(stand_.red, stand_.green, stand_.blue)}, {"helligkeit", stand_.brightness}, {"tempo", stand_.speed},
             {"tastatur", Wort(kTastatur, stand_.kbMode)}, {"kante", Wort(kKante, stand_.edgeMode)},
             {"an", an}, {"da", da}, {"ergebnis", erg}, {"offen", wunsch_ > fertig_},
             {"thema", cfg_.thema.empty() ? json() : json(cfg_.thema)}, {"nummer", aenderung_} };
}

json Steuerung::Liste() {
    json l = json::array();
    for (int i = 0; i < kTeile; i++) {
        const Teil& t = Geraete::teile[i];
        l.push_back({ {"id", t.id}, {"name", t.name}, {"da", Da(da_[i].da)}, {"modell", Oder(da_[i].modell)},
                      {"kennung", Oder(da_[i].kennung)}, {"an", stand_.wahl.An(t.id)},
                      {"ruecklesbar", t.ruecklesbar}, {"ergebnis", Wort(befund_.von[i])} });
    }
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
    NurFelder(a, {"farbe", "helligkeit", "tempo", "tastatur", "kante", "an", "einschalten", "warten", "thema"});
    const bool warten = Wahr(a, "warten", true), ein = Wahr(a, "einschalten", false);
    std::string thema = a.contains("thema") && !a["thema"].is_null() ? ThemaAus(a) : "";

    std::unique_lock<std::mutex> l(m_);
    Lichtstand neu = stand_;   // erst alles pruefen, dann uebernehmen
    if (a.contains("farbe")) Farbe(a, "farbe", neu.red, neu.green, neu.blue);
    if (a.contains("helligkeit")) neu.brightness = Zahl(a, "helligkeit", EFFECT_BRIGHTNESS_MAX);
    if (a.contains("tempo"))      neu.speed      = Zahl(a, "tempo", EFFECT_SPEED_MAX);
    if (a.contains("tastatur") && !Finde(kTastatur, Text(a, "tastatur"), neu.kbMode)) Weise("ungueltig", "tastatur: unbekannter Effekt");
    if (a.contains("kante") && !Finde(kKante, Text(a, "kante"), neu.edgeMode)) Weise("ungueltig", "kante: unbekannter Effekt");
    if (a.contains("an")) {
        if (!a["an"].is_object()) Weise("ungueltig", "an muss ein Objekt sein");
        for (auto it = a["an"].begin(); it != a["an"].end(); ++it) {
            if (Geraete::Stelle(it.key()) < 0 || !it->is_boolean()) Weise("ungueltig", "an: " + it.key().substr(0, 40));
            neu.wahl.Setze(it.key(), it->get<bool>());
        }
    }

    // Das Thema gehoert zur Farbe: wer eine andere waehlt, verlaesst es. Wer nur
    // dieselbe noch einmal schickt, wie das Fenster mit jedem Regler, nicht.
    if (!a.contains("thema") && neu.red == stand_.red && neu.green == stand_.green && neu.blue == stand_.blue) thema = cfg_.thema;

    const bool warAus = cfg_.lightsOff, anders = !Gleich(neu, stand_) || thema != cfg_.thema;
    if (anders) { stand_ = neu; InsBuch(cfg_, neu); cfg_.thema = thema; Geaendert(); }
    if (warAus && anders) Merke(cfg_, neu);
    if (warAus && ein) { cfg_.lightsOff = false; Geaendert(); }

    // Ausgeschaltet bleibt ausgeschaltet: eine Automatik, die nur die Farbe
    // nachzieht, darf das Licht nicht einschalten. Gemerkt wird sie trotzdem.
    const bool nurGemerkt = warAus && !ein;
    const bool noetig = !nurGemerkt && (anders || ein || (fertig_ == wunsch_ && !Sauber(stand_, befund_)));
    const unsigned long long gen = (noetig || (nurGemerkt && anders)) ? Wuensche() : wunsch_;
    json r = WarteUndAntworte(l, gen, warten);
    r["angewendet"] = noetig;
    return r;
}

json Steuerung::EinKanal(int n) {
    const ChannelConfig& c = cfg_.aura[n];
    const bool da = board_.valid && n < board_.numChannels;
    json k = { {"nummer", n}, {"vorhanden", da}, {"an", c.enabled},
               {"korrektur", Korrektur(c)}, {"farbe", nullptr}, {"abstimmung", Punkte(c.abstimmung)},
               {"bekommt", Bekommt(c, cfg_.thema, stand_.red, stand_.green, stand_.blue)} };
    if (c.override_active) k["farbe"] = namen::Farbe(c.override_r, c.override_g, c.override_b);
    if (da) { k["name"] = board_.channels[n].name; k["leds"] = board_.channels[n].ledCount; }
    return k;
}

json Steuerung::Einstellungen() {
    json k = json::array(), ab, ko, be;
    for (int i = 0; i < AURA_CONFIG_CHANNELS; i++) k.push_back(EinKanal(i));
    for (const auto& [id, c] : { std::pair<const char*, const ChannelConfig*>{"maus", &cfg_.steelseries}, {"tastatur", &cfg_.keyboard},
                                 {"kante", &cfg_.edge}, {"ram", &cfg_.ram[0]} }) {
        ab[id] = Punkte(c->abstimmung);
        ko[id] = Korrektur(*c);
        be[id] = Bekommt(*c, cfg_.thema, stand_.red, stand_.green, stand_.blue);
    }
    json r = { {"board", { {"erkannt", board_.valid}, {"firmware", board_.valid ? board_.firmware : ""},
                           {"kanaele", board_.valid ? board_.numChannels : 0} }},
               {"kanaele", k}, {"tasten_modus", nullptr}, {"nummer", aenderung_},
               {"thema", cfg_.thema.empty() ? json() : json(cfg_.thema)}, {"abstimmung", ab}, {"korrektur", ko}, {"bekommt", be} };
    if (cfg_.kbCustomMode != 0xFF) r["tasten_modus"] = cfg_.kbCustomMode;
    return r;
}

json Steuerung::Kanal(const json& a) {
    NurFelder(a, {"nummer", "an", "korrektur", "farbe", "zeigen"});
    if (!a.contains("nummer")) Weise("ungueltig", "nummer fehlt");
    const int n = Zahl(a, "nummer", AURA_CONFIG_CHANNELS - 1);
    const bool zeigen = Wahr(a, "zeigen", true);

    std::unique_lock<std::mutex> l(m_);
    Allein allein(*this, l);
    ChannelConfig neu = cfg_.aura[n];
    neu.enabled = Wahr(a, "an", neu.enabled);
    if (a.contains("korrektur")) LiesTeilkorrektur(a["korrektur"], neu);
    if (a.contains("farbe")) {
        neu.override_active = !a["farbe"].is_null();
        if (neu.override_active) Farbe(a, "farbe", neu.override_r, neu.override_g, neu.override_b);
    }
    cfg_.aura[n] = neu;
    Geaendert();

    // Ausgeschaltet bleibt ausgeschaltet, auch beim Einstellen eines Kanals.
    bool gesendet = false;
    if (zeigen && !cfg_.lightsOff) {
        const uint8_t r = neu.override_active ? neu.override_r : stand_.red,
                      g = neu.override_active ? neu.override_g : stand_.green,
                      b = neu.override_active ? neu.override_b : stand_.blue;
        l.unlock();
        gesendet = geraete_.TestAsusChannel(n, r, g, b);
        l.lock();
    }
    // Nur gemerkt: das Board zeigt noch das Alte. Das naechste "setzen" schreibt neu.
    if (!gesendet && stand_.wahl.An("aura")) befund_.von[Geraete::Stelle("aura")] = Ergebnis::Unbekannt;
    Speichere(l);
    return { {"kanal", EinKanal(n)}, {"gesendet", gesendet}, {"aus", cfg_.lightsOff}, {"nummer", aenderung_} };
}

// Was ein Geraet bei der gemeinsamen Farbe "bei" bekommen soll, auf Wunsch nur unter
// einem Thema; oder mit "korrektur", was fuer alle Farben gilt. Geschrieben wird
// danach nur dieses eine: jede Anwendung kostet die Tastatur einen Schreibvorgang.
json Steuerung::Abstimmen(const json& a) {
    NurFelder(a, {"geraet", "kanal", "bei", "farbe", "thema", "alle", "korrektur", "zeigen"});
    if (!a.contains("geraet")) Weise("ungueltig", "geraet fehlt");
    const std::string id = Text(a, "geraet");
    const int stelle = Geraete::Stelle(id);
    if (stelle < 0) Weise("ungueltig", "geraet: " + id.substr(0, 40));
    const bool aura = id == "aura", alle = Wahr(a, "alle", false), zeigen = Wahr(a, "zeigen", true);
    if (a.contains("kanal") && !aura) Weise("ungueltig", "kanal gibt es nur bei aura");
    const int kanal = a.contains("kanal") ? Zahl(a, "kanal", AURA_CONFIG_CHANNELS - 1) : -1;
    const bool dauerhaft = a.contains("korrektur"), punkt = a.contains("farbe");
    if (alle + punkt + dauerhaft != 1) Weise("ungueltig", "genau eines von farbe, alle und korrektur");
    if (!punkt && (a.contains("bei") || a.contains("thema"))) Weise("ungueltig", "bei und thema gehoeren zu farbe");
    const std::string thema = a.contains("thema") ? ThemaAus(a) : "";
    if (dauerhaft) { ChannelConfig probe; LiesTeilkorrektur(a["korrektur"], probe); }
    uint8_t von[3] = {0, 0, 0}, nach[3] = {0, 0, 0};
    if (a.contains("bei")) Farbe(a, "bei", von[0], von[1], von[2]);
    const bool merken = punkt && !a["farbe"].is_null();
    if (merken) Farbe(a, "farbe", nach[0], nach[1], nach[2]);

    std::unique_lock<std::mutex> l(m_);
    Allein allein(*this, l);
    if (!a.contains("bei")) { von[0] = stand_.red; von[1] = stand_.green; von[2] = stand_.blue; }
    if (punkt && !(von[0] | von[1] | von[2])) Weise("ungueltig", "Schwarz ist aus und laesst sich nicht abstimmen");

    std::vector<ChannelConfig*> ziele;
    if (id == "maus") ziele = { &cfg_.steelseries };
    else if (id == "tastatur") ziele = { &cfg_.keyboard };
    else if (id == "kante") ziele = { &cfg_.edge };
    else if (id == "ram") for (auto& c : cfg_.ram) ziele.push_back(&c);
    else for (int i = 0; i < AURA_CONFIG_CHANNELS; i++) if (kanal < 0 || kanal == i) ziele.push_back(&cfg_.aura[i]);
    for (ChannelConfig* c : ziele) {
        if (dauerhaft) LiesTeilkorrektur(a["korrektur"], *c);
        else if (alle) c->abstimmung.punkte.clear();
        else if (merken) {
            c->abstimmung.Merke(von, nach, thema);
            c->override_active = false;   // eine feste Farbe wuerde die Abstimmung verdecken
        }
        else c->abstimmung.Vergiss(von, thema);
    }
    cfg_.VerteileThema();
    Geaendert();

    bool gesendet = false;
    const bool an = stand_.wahl.An(id);
    if (zeigen && !cfg_.lightsOff && an) {
        Lichtstand nur = stand_;
        for (const auto& k : Geraete::teile) nur.wahl.Setze(k.id, id == k.id);
        l.unlock();
        geraete_.ApplyColors(nur);
        l.lock();
        const Ergebnis e = geraete_.befund.von[stelle];
        befund_.von[stelle] = e;
        Gefunden(geraete_.befund);   // die uebrigen stehen dort auf "nicht gewaehlt"
        gesendet = e == Ergebnis::Gesendet || e == Ergebnis::Bestaetigt || e == Ergebnis::Abweichung;
    } else if (an) befund_.von[stelle] = Ergebnis::Unbekannt;
    Speichere(l);
    return { {"geraet", id}, {"abstimmung", Punkte(ziele[0]->abstimmung)}, {"korrektur", Korrektur(*ziele[0])},
             {"bekommt", Bekommt(*ziele[0], cfg_.thema, stand_.red, stand_.green, stand_.blue)}, {"gesendet", gesendet},
             {"ergebnis", Wort(befund_.von[stelle])}, {"an", stand_.wahl.An(id)}, {"aus", cfg_.lightsOff},
             {"farbe", namen::Farbe(stand_.red, stand_.green, stand_.blue)}, {"nummer", aenderung_} };
}

// Liest, welche Tasten es gibt. Farben: erst die Profilfarbe, die das Geraet gerade
// fuehrt, darueber die gespeicherte Wahl. Ohne beides bleibt eine Taste ohne Farbe.
json Steuerung::LiesTasten(std::unique_lock<std::mutex>& l) {
    tasten_.clear();
    if (opt_.trocken) return { {"gelesen", false} };
    uint8_t  block[18] = {0}, profil = 0;
    uint16_t adresse = 0;
    l.unlock();
    std::vector<kblayout::Key> t;
    bool haben = false;
    {
        std::lock_guard<std::mutex> io(geraete_.io);
        hid_init();
        t = ReadKeyLayoutStandalone(nullptr, nullptr, false);
        haben = ReadEVisionKeyboardPayload(block, &profil, &adresse);
        hid_exit();
    }
    l.lock();
    if (haben) kblayout::SeedKeyColors(t, block[5], block[6], block[7]);
    ZonesToKeyLayout(cfg_.keyboardZones, t);
    tasten_ = t;
    if (!haben) return { {"gelesen", false} };
    return { {"gelesen", true}, {"nummer", profil}, {"modus", block[0]},
             {"farbe", namen::Farbe(block[5], block[6], block[7])} };
}

json Steuerung::TastenLesen(const json& a) {
    NurFelder(a, {});
    std::unique_lock<std::mutex> l(m_);
    Allein allein(*this, l);
    const json profil = LiesTasten(l);
    json t = json::array();
    for (const auto& k : tasten_) {
        json e = { {"spalte", k.col}, {"reihe", k.row}, {"name", k.label}, {"farbe", nullptr} };
        if (k.colorKnown) e["farbe"] = namen::Farbe(k.r, k.g, k.b);
        t.push_back(e);
    }
    return { {"tasten", t}, {"profil", profil} };
}

json Steuerung::TastenSetzen(const json& a) {
    NurFelder(a, {"farben", "modus"});
    std::unique_lock<std::mutex> l(m_);
    Allein allein(*this, l);

    uint8_t modus = cfg_.kbCustomMode;
    if (a.contains("modus")) {
        if (a["modus"].is_null()) modus = 0xFF;
        else {
            modus = Zahl(a, "modus", 255);
            if (std::find(kTastenModus, kTastenModus + kTastenModusZahl, modus) == kTastenModus + kTastenModusZahl)
                Weise("ungueltig", "modus steht nicht auf der Liste");
        }
    }
    if (!a.contains("farben")) {
        if (modus != cfg_.kbCustomMode) { cfg_.kbCustomMode = modus; Geaendert(); Speichere(l); }
        return { {"geschrieben", nullptr} };
    }

    const json& f = a["farben"];
    if (!f.is_object() || f.empty()) Weise("ungueltig", "farben muss Tasten nennen");
    if (tasten_.empty()) LiesTasten(l);
    if (tasten_.empty() && !opt_.trocken) Weise("nicht_erreichbar", "die Tastatur nennt keine Tasten");
    std::vector<kblayout::Key> neu = tasten_;
    for (auto it = f.begin(); it != f.end(); ++it) {
        uint8_t r, g, b;
        Farbe(f, it.key().c_str(), r, g, b);
        int s = -1, z = -1;
        // Zurueckuebersetzt und verglichen: "1,2x" oder " 1,2" sind keine Tasten.
        if (sscanf(it.key().c_str(), "%d,%d", &s, &z) != 2 || std::to_string(s) + "," + std::to_string(z) != it.key())
            Weise("ungueltig", "Taste: " + it.key().substr(0, 40));
        auto k = std::find_if(neu.begin(), neu.end(), [&](const kblayout::Key& k) { return k.col == s && k.row == z; });
        if (k == neu.end()) {
            if (opt_.trocken) continue;
            Weise("ungueltig", "diese Taste gibt es nicht: " + it.key().substr(0, 40));
        }
        k->r = r; k->g = g; k->b = b; k->colorKnown = true;
    }
    tasten_ = neu;
    cfg_.kbCustomMode = modus;
    // Eine Taste, deren Farbe niemand kennt, wird weder geraten noch gemerkt.
    std::vector<kblayout::Key> bekannt;
    for (const auto& k : neu) if (k.colorKnown) bekannt.push_back(k);
    if (!bekannt.empty()) KeyLayoutToZones(bekannt, cfg_.keyboardZones);
    Geaendert();

    KeyApplyResult w;
    if (!opt_.trocken) {
        const Lichtstand st = stand_;
        l.unlock();
        {
            std::lock_guard<std::mutex> io(geraete_.io);
            hid_init();
            w = geraete_.ApplyKeyColorsToDevice(bekannt, st);
            hid_exit();
        }
        l.lock();
    }
    Speichere(l);
    return { {"geschrieben", { {"geraet", w.deviceFound}, {"tasten", w.keysPatched}, {"bestaetigt", w.tableVerified},
                               {"bytes", w.stableBytes}, {"abweichung_bei", w.firstBadOffset},
                               {"modus_versucht", w.modeAttempted}, {"modus_bestaetigt", w.modeVerified} }} };
}

// Sieht nach, welche Hardware da ist. Schreibt nichts, auch nicht ohne --dry-run.
json Steuerung::Erkennen() {
    std::unique_lock<std::mutex> l(m_);
    Allein allein(*this, l);
    l.unlock();
    erkennung::Bestand b;
    {
        std::lock_guard<std::mutex> io(geraete_.io);
        b = opt_.lies();
    }
    const auto funde = erkennung::Ordne(b);
    l.lock();
    if (!opt_.trocken) Sieh(b, funde);
    static const char* const stand[] = { "gesteuert", "windows", "marke", "offen" };
    json f = json::array();
    for (const auto& x : funde) {
        json e = { {"art", x.art}, {"marke", x.marke}, {"name", x.name}, {"kennung", x.kennung},
                   {"stand", stand[(int)x.stand]}, {"anzahl", x.anzahl} };
        const int s = Geraete::Stelle(x.geraet);
        if (s >= 0) { e["geraet"] = x.geraet; e["ergebnis"] = Wort(befund_.von[s]); }
        f.push_back(e);
    }
    return { {"funde", f}, {"programme", b.programme}, {"nicht_gelesen", b.nichtGelesen}, {"version", OCRGB_VERSION_TEXT} };
}

json Steuerung::Meldungen(const json& a) {
    NurFelder(a, {"seit"});
    unsigned long long seit = 0;
    if (a.contains("seit")) {
        if (!a["seit"].is_number_unsigned()) Weise("ungueltig", "seit muss eine ganze Zahl ab 0 sein");
        seit = a["seit"].get<unsigned long long>();
    }
    std::lock_guard<std::mutex> l(zeilenM_);
    json z = json::array();
    const unsigned long long erste = zeilenBis_ + 1 - zeilen_.size();
    for (size_t i = 0; i < zeilen_.size(); i++)
        if (erste + i > seit && erste + i >= zeilenAb_) z.push_back(zeilen_[i]);
    return { {"zeilen", z}, {"bis", zeilenBis_}, {"ab", zeilenAb_} };
}

json Steuerung::Fuehre(const json& a) {
    if (!a["befehl"].is_string()) Weise("unbekannter_befehl", "befehl muss ein Text sein");
    const std::string b = a["befehl"].get<std::string>();
    if (b == "setzen")        return Setzen(a);
    if (b == "kanal")         return Kanal(a);
    if (b == "abstimmen")     return Abstimmen(a);
    if (b == "tasten_lesen")  return TastenLesen(a);
    if (b == "tasten_setzen") return TastenSetzen(a);
    if (b == "meldungen")     return Meldungen(a);
    if (b == "stand" || b == "geraete" || b == "einstellungen" || b == "erkennen" || b == "beenden") NurFelder(a, {});
    else if (b == "aus" || b == "zurueck" || b == "anwenden") NurFelder(a, {"warten"});
    else Weise("unbekannter_befehl", b.substr(0, 40));

    if (b == "erkennen") return Erkennen();
    const bool warten = Wahr(a, "warten", true);
    std::unique_lock<std::mutex> l(m_);
    if (b == "stand")   return Stand();
    if (b == "geraete") return Liste();
    if (b == "einstellungen") return Einstellungen();
    if (b == "beenden") { if (beiBeenden) beiBeenden(); return Stand(); }
    if (b == "aus" && !cfg_.lightsOff) {
        Merke(cfg_, stand_);
        cfg_.lightsOff = true;
        Geaendert();
    }
    if (b == "zurueck") {
        if (!cfg_.lightsOff) Weise("nichts_zurueck", "die Beleuchtung ist nicht ausgeschaltet");
        stand_.red = cfg_.savedR; stand_.green = cfg_.savedG; stand_.blue = cfg_.savedB;
        stand_.kbMode = cfg_.savedKbMode; stand_.edgeMode = NormalizeEdgeMode(cfg_.savedEdgeMode);
        stand_.brightness = cfg_.savedBrightness;
        InsBuch(cfg_, stand_);
        cfg_.lightsOff = false;
        Geaendert();
    }
    if (b == "anwenden") reset_ = true;
    return WarteUndAntworte(l, Wuensche(), warten);
}
