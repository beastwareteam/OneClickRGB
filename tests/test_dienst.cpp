// Der Dienst gegen nachgebaute Geraete: was antwortet er, und was kommt an?
//
// Dieselbe Geraete-Ebene wie die Byte-Aufzeichnung (tests\aufzeichnung\ebene.h),
// kein Lauf kann echte Hardware erreichen. Bauen und fahren: tests\pruefe_dienst.cmd
#include "ebene.h"
#include "dienst/steuerung.h"

#include <chrono>
#include <fstream>

static int g_n = 0, g_rot = 0;
#define CHECK(b) do { g_n++; if (!(b)) { g_rot++; printf("  FEHLER Zeile %d: %s\n", __LINE__, #b); } } while (0)

static const char* kDatei = "dienst.aufz";
static void NeuZaehlen() { aufz::Schliesse(); aufz::Oeffne(kDatei); }
static int Writes() {
    aufz::Schliesse();
    std::ifstream f(kDatei); std::string z; int n = 0;
    while (std::getline(f, z)) if (z.find("schreibe[") != std::string::npos) n++;
    f.close(); aufz::Oeffne(kDatei);
    return n;
}
static json Frage(Steuerung& s, const std::string& t) { return json::parse(s.Antworte(t)); }
static json Tu(Steuerung& s, const std::string& rest) { return Frage(s, "{\"v\":1," + rest + "}"); }
static bool Fehler(const json& r, const char* was) { return r["ok"] == false && r["fehler"] == was; }

// Profil 0 der nachgebauten Tastatur: Modus, Helligkeit, Tempo, -, -, R, G, B ab 0x01.
static bool Tastatur(int r, int g, int b) {
    const uint8_t* t = aufz::tastatur.speicher;
    return t[6] == r && t[7] == g && t[8] == b;
}
static erkennung::Bestand Eigener() { erkennung::Bestand b; b.ram = { {"G Skill Intl", "F5-6800", 0x22} }; return b; }
static std::string Aufzeichnung() {
    std::string alles;
    aufz::Schliesse(); { std::ifstream f(kDatei); std::getline(f, alles, '\0'); } aufz::Oeffne(kDatei);
    return alles;
}
static Steuerung::Optionen Optionen(unsigned abstand = 0, bool trocken = false) {
    Steuerung::Optionen o; o.dateien = false; o.abstandMs = abstand; o.trocken = trocken; o.lies = Eigener; return o;
}
static void Anfang() { aufz::AllesNeu(); aufz::tastatur.speicher[0] = 0; NeuZaehlen(); }

static void Setzt() {
    Anfang(); Steuerung s(Optionen()); s.Start();
    json r = Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#0A78FA\",\"helligkeit\":3,\"tempo\":1,\"tastatur\":\"breathing\"");
    CHECK(r["ok"] == true); CHECK(r["angewendet"] == true); CHECK(r["offen"] == false);
    CHECK(r["farbe"] == "#0A78FA"); CHECK(r["tastatur"] == "breathing");
    CHECK(Tastatur(0x0A, 0x78, 0xFA));
    CHECK(aufz::tastatur.speicher[1] == KB_MODE_BREATHING); CHECK(aufz::tastatur.speicher[2] == 3); CHECK(aufz::tastatur.speicher[3] == 1);
    // Zurueckgelesen ist etwas anderes als abgeschickt.
    CHECK(r["ergebnis"]["tastatur"] == "bestaetigt"); CHECK(r["ergebnis"]["kante"] == "bestaetigt");
    CHECK(r["ergebnis"]["aura"] == "gesendet"); CHECK(r["ergebnis"]["maus"] == "gesendet"); CHECK(r["ergebnis"]["ram"] == "gesendet");

    // Dasselbe noch einmal schreibt nichts.
    Writes(); NeuZaehlen();
    r = Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#0a78fa\"");
    CHECK(r["ok"] == true); CHECK(r["angewendet"] == false); CHECK(Writes() == 0);

    r = Tu(s, "\"befehl\":\"setzen\",\"an\":{\"maus\":false}");
    CHECK(r["ergebnis"]["maus"] == "nicht_gewaehlt"); CHECK(r["an"]["maus"] == false); CHECK(r["an"]["aura"] == true);
}

static void AusUndZurueck() {
    Anfang(); Steuerung s(Optionen()); s.Start();
    Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#102030\",\"helligkeit\":2,\"tastatur\":\"rainbow\"");
    CHECK(Fehler(Tu(s, "\"befehl\":\"zurueck\""), "nichts_zurueck"));
    json r = Tu(s, "\"befehl\":\"aus\"");
    CHECK(r["ok"] == true); CHECK(r["aus"] == true); CHECK(Tastatur(0, 0, 0)); CHECK(aufz::tastatur.speicher[2] == 0);
    CHECK(r["ergebnis"]["tastatur"] == "bestaetigt");

    // Eine Automatik zieht nur die Farbe nach: es bleibt dunkel, aber gemerkt.
    r = Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#112233\"");
    CHECK(r["ok"] == true); CHECK(r["angewendet"] == false); CHECK(r["aus"] == true); CHECK(Tastatur(0, 0, 0));

    // Nochmal aus darf den gemerkten Stand nicht mit Dunkel ueberschreiben.
    Tu(s, "\"befehl\":\"aus\"");
    r = Tu(s, "\"befehl\":\"zurueck\"");
    CHECK(r["aus"] == false); CHECK(r["farbe"] == "#112233"); CHECK(r["tastatur"] == "rainbow"); CHECK(r["helligkeit"] == 2);
    CHECK(Tastatur(0x11, 0x22, 0x33)); CHECK(aufz::tastatur.speicher[1] == KB_MODE_RAINBOW); CHECK(aufz::tastatur.speicher[2] == 2);

    Tu(s, "\"befehl\":\"aus\"");
    r = Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#445566\",\"einschalten\":true");
    CHECK(r["aus"] == false); CHECK(Tastatur(0x44, 0x55, 0x66));
}

static void Standby() {
    Anfang(); Steuerung s(Optionen()); s.Start();
    Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#102030\"");
    s.Schlafen(); CHECK(Tastatur(0, 0, 0));
    // Im Schlaf wird nur vorgemerkt.
    Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#203040\",\"warten\":false");
    std::this_thread::sleep_for(std::chrono::milliseconds(80)); CHECK(Tastatur(0, 0, 0));
    s.Aufgewacht(); json r = Tu(s, "\"befehl\":\"anwenden\"");
    CHECK(Tastatur(0x20, 0x30, 0x40)); CHECK(r["ergebnis"]["aura"] == "gesendet");

    // Wer ausgeschaltet hat, findet es nach dem Standby auch ausgeschaltet vor.
    Tu(s, "\"befehl\":\"aus\""); s.Schlafen(); s.Aufgewacht();
    r = Tu(s, "\"befehl\":\"anwenden\"");
    CHECK(r["aus"] == true); CHECK(Tastatur(0, 0, 0)); CHECK(aufz::tastatur.speicher[2] == 0);
}

// Schlafen trifft auf eine laufende Anwendung: am Ende muss es dunkel sein.
static void SchlafenGegenAnwenden() {
    int hell = 0;
    for (int i = 0; i < 60; i++) {
        Anfang(); Steuerung s(Optionen()); s.Start();
        Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#FFFFFF\",\"warten\":false");
        if (i % 3) std::this_thread::sleep_for(std::chrono::microseconds(i * 40));
        s.Schlafen();
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        if (!Tastatur(0, 0, 0)) hell++;
    }
    CHECK(hell == 0);
}

static void GeraeteFehlen() {
    Anfang(); aufz::maus.da = false; aufz::tastatur.da = false; aufz::ram.treiber = false;
    Steuerung s(Optionen()); s.Start();
    json r = Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#010203\"");
    CHECK(r["ok"] == true); CHECK(r["ergebnis"]["maus"] == "fehler"); CHECK(r["ergebnis"]["tastatur"] == "fehler");
    CHECK(r["ergebnis"]["ram"] == "fehler"); CHECK(r["ergebnis"]["aura"] == "gesendet");
    // Nach einem Fehler versucht dieselbe Anfrage es noch einmal.
    aufz::maus.da = aufz::tastatur.da = true;
    r = Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#010203\"");
    CHECK(r["angewendet"] == true); CHECK(r["ergebnis"]["tastatur"] == "bestaetigt");

    Anfang(); aufz::tastatur.verwirft = 0x02; aufz::tastatur.speicher[2] = 1;
    Steuerung t(Optionen()); t.Start();
    CHECK(Tu(t, "\"befehl\":\"setzen\",\"helligkeit\":4,\"farbe\":\"#040506\"")["ergebnis"]["tastatur"] == "abweichung");
}

// Verliert die Tastatur eine Antwort, wird nachgefragt; bleibt sie stumm, wird nichts geschrieben.
static void TastaturStumm() {
    RGBConfig cfg; std::string zeilen;
    Geraete g(cfg, [&](const wchar_t* t) { for (; *t; t++) zeilen += (char)*t; }, nullptr);
    auto vorher = [&](int stumm, int ab) { Anfang(); aufz::tastatur.speicher[0] = 1; aufz::tastatur.profil = 1;
        aufz::tastatur.stumm = stumm; aufz::tastatur.liesFehlerAb = ab; zeilen.clear();
        return std::vector<uint8_t>(aufz::tastatur.speicher, aufz::tastatur.speicher + 0x500); };
    auto gleich = [](const std::vector<uint8_t>& v) { return !memcmp(v.data(), aufz::tastatur.speicher, v.size()); };
    const uint8_t block[18] = {9, 9, 9};

    auto v = vorher(0, 1);              // Profil ja, Block nein
    CHECK(!g.SetEVisionKeyboard(1, 2, 3, KB_MODE_STATIC, 4, 2)); CHECK(gleich(v)); CHECK(!g.tastaturBefund.valid);
    CHECK(g.tastaturBefund.writeRes < 0); CHECK(zeilen.find("nichts geschrieben") != std::string::npos);
    v = vorher(0, 0);                   // nicht einmal das Profil
    CHECK(!g.SetEVisionKeyboard(1, 2, 3, KB_MODE_STATIC, 4, 2)); CHECK(!g.SetEVisionEdge(1, 2, 3, EDGE_MODE_STATIC, 4, 2));
    CHECK(!g.RestoreEVisionKeyboardPayload(block)); CHECK(!g.RestoreEVisionEdgePayload(block)); CHECK(gleich(v));
    std::string alles = Aufzeichnung(); size_t auf = 0, zu = 0;
    for (size_t p = 0; (p = alles.find("  oeffne", p)) != std::string::npos; p++) auf++;
    for (size_t p = 0; (p = alles.find("  schliesse", p)) != std::string::npos; p++) zu++;
    CHECK(auf == 4); CHECK(zu == 4);
    vorher(2, 0x500);                   // zwei verlorene Antworten: es klappt trotzdem, im richtigen Profil
    CHECK(g.SetEVisionKeyboard(1, 2, 3, KB_MODE_STATIC, 4, 2)); CHECK(aufz::tastatur.speicher[0x46] == 1);
    v = vorher(3, 0x500); CHECK(!g.SetEVisionKeyboard(1, 2, 3, KB_MODE_STATIC, 4, 2)); CHECK(gleich(v));
}

static void WeistAb() {
    Anfang(); Steuerung s(Optionen()); s.Start();
    Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#102030\""); Writes(); NeuZaehlen();
    const char* ungueltig[] = {
        "\"farbe\":\"102030\"", "\"farbe\":\"#10203\"", "\"farbe\":\"#GG2030\"", "\"farbe\":5", "\"helligkeit\":5",
        "\"helligkeit\":-1", "\"helligkeit\":2.5", "\"helligkeit\":4294967296", "\"helligkeit\":\"2\"", "\"tempo\":6",
        "\"tastatur\":\"0x14\"", "\"tastatur\":20", "\"kante\":\"disco\"", "\"an\":[]", "\"an\":{\"tuer\":true}",
        "\"an\":{\"maus\":1}", "\"warten\":1", "\"einschalten\":\"ja\"",
        // Ein gutes Feld neben einem schlechten: nichts davon gilt.
        "\"farbe\":\"#FFFFFF\",\"tempo\":99",
    };
    for (const char* u : ungueltig) {
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        const json r = Tu(s, std::string("\"befehl\":\"setzen\",") + u);
        if (!Fehler(r, "ungueltig")) printf("  nicht abgewiesen: %s\n", u);
        CHECK(Fehler(r, "ungueltig"));
    }
    CHECK(Fehler(Tu(s, "\"befehl\":\"setzen\",\"pfad\":\"C:/x\""), "unbekanntes_feld"));
    CHECK(Fehler(Tu(s, "\"befehl\":\"stand\",\"farbe\":\"#000000\""), "unbekanntes_feld"));
    CHECK(Fehler(Tu(s, "\"befehl\":\"schreibe\""), "unbekannter_befehl"));
    CHECK(Fehler(Tu(s, "\"befehl\":7"), "unbekannter_befehl"));
    CHECK(Fehler(Tu(s, "\"x\":7"), "unbekannter_befehl"));
    CHECK(Fehler(Frage(s, "{\"befehl\":\"stand\"}"), "fassung"));
    CHECK(Fehler(Frage(s, "{\"v\":2,\"befehl\":\"stand\"}"), "fassung"));
    for (const char* m : {"", "[]", "stand", "{\"v\":1", "\xff\xfe"}) CHECK(Fehler(Frage(s, m), "kein_json"));
    CHECK(Writes() == 0); CHECK(Tastatur(0x10, 0x20, 0x30));
}

static void Grenzen() {
    Anfang(); Steuerung s(Optionen(120)); s.Start(); Tu(s, "\"befehl\":\"stand\"");
    // 30 schnelle Farben: angewendet werden wenige, die letzte gewinnt.
    char b[64];
    std::this_thread::sleep_for(std::chrono::milliseconds(300)); NeuZaehlen();
    const auto t0 = std::chrono::steady_clock::now();
    for (int i = 1; i <= 30; i++) {
        snprintf(b, sizeof(b), "\"befehl\":\"setzen\",\"farbe\":\"#0000%02X\",\"warten\":false", i);
        CHECK(Tu(s, b)["ok"] == true);
    }
    json r = Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#00001E\"");
    CHECK(r["offen"] == false); CHECK(Tastatur(0, 0, 30));
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    std::string alles; { aufz::Schliesse(); std::ifstream f(kDatei); std::getline(f, alles, '\0'); aufz::Oeffne(kDatei); }
    int laeufe = 0; for (size_t p = 0; (p = alles.find("  hid_init", p)) != std::string::npos; p++) laeufe++;
    CHECK(laeufe >= 1); CHECK(laeufe <= 2 + ms / 120);
    int abgewiesen = 0;
    for (int i = 0; i < 80; i++) if (Fehler(Tu(s, "\"befehl\":\"stand\""), "zu_oft")) abgewiesen++;
    CHECK(abgewiesen > 20);
    std::this_thread::sleep_for(std::chrono::milliseconds(200)); CHECK(Tu(s, "\"befehl\":\"stand\"")["ok"] == true);
}

static void Trocken() {
    Anfang(); Steuerung s(Optionen(0, true)); s.Start();
    json r = Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#123456\"");
    CHECK(r["trocken"] == true); CHECK(r["ergebnis"]["tastatur"] == "trocken");
    Tu(s, "\"befehl\":\"aus\""); s.Schlafen(); s.Aufgewacht(); Tu(s, "\"befehl\":\"anwenden\"");
    CHECK(Writes() == 0);
}

static void ListeUndEnde() {
    Anfang(); Steuerung s(Optionen()); bool ende = false; s.beiBeenden = [&] { ende = true; }; s.Start();
    json r = Tu(s, "\"befehl\":\"geraete\"");
    CHECK(r["geraete"].size() == 5); CHECK(r["tastatur_effekte"].size() == 11); CHECK(r["kante_effekte"].size() == 5);
    for (const auto& g : r["geraete"]) CHECK(g["ruecklesbar"] == (g["id"] == "tastatur" || g["id"] == "kante"));
    CHECK(!ende); CHECK(Tu(s, "\"befehl\":\"beenden\"")["ok"] == true); CHECK(ende);
}

static void Kanaele() {
    Anfang(); Steuerung s(Optionen()); s.Start();
    json r = Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#102030\"");
    const auto vorher = r["nummer"].get<unsigned long long>();
    r = Tu(s, "\"befehl\":\"einstellungen\"");
    CHECK(r["ok"] == true); CHECK(r["kanaele"].size() == 8); CHECK(r["board"]["erkannt"] == true);
    CHECK(r["kanaele"][0]["vorhanden"] == true); CHECK(r["kanaele"][0]["leds"].get<int>() > 0);
    CHECK(r["kanaele"][1]["an"] == true); CHECK(r["kanaele"][1]["farbe"].is_null()); CHECK(r["tasten_modus"].is_null());

    Writes(); NeuZaehlen();
    r = Tu(s, "\"befehl\":\"kanal\",\"nummer\":1,\"farbe\":\"#0A0B0C\",\"korrektur\":{\"g\":50}");
    CHECK(r["ok"] == true); CHECK(r["gesendet"] == true); CHECK(Writes() > 0);
    CHECK(r["kanal"]["farbe"] == "#0A0B0C"); CHECK(r["kanal"]["korrektur"]["g"] == 50); CHECK(r["kanal"]["korrektur"]["r"] == 100);
    CHECK(r["nummer"].get<unsigned long long>() > vorher);
    // Nur dieser Kanal; die uebrigen folgen weiter der gemeinsamen Farbe.
    r = Tu(s, "\"befehl\":\"einstellungen\"");
    CHECK(r["kanaele"][1]["farbe"] == "#0A0B0C"); CHECK(r["kanaele"][0]["farbe"].is_null());

    Writes(); NeuZaehlen();
    r = Tu(s, "\"befehl\":\"kanal\",\"nummer\":1,\"an\":false,\"zeigen\":false");
    CHECK(r["kanal"]["an"] == false); CHECK(r["kanal"]["farbe"] == "#0A0B0C"); CHECK(r["gesendet"] == false); CHECK(Writes() == 0);
    // Nur gemerkt ist nicht gezeigt: das naechste setzen holt es nach, genau einmal.
    r = Tu(s, "\"befehl\":\"stand\""); CHECK(r["ergebnis"]["aura"] == "unbekannt");
    r = Tu(s, "\"befehl\":\"setzen\""); CHECK(r["angewendet"] == true); CHECK(r["ergebnis"]["aura"] == "gesendet"); CHECK(Writes() > 0);
    CHECK(Tu(s, "\"befehl\":\"setzen\"")["angewendet"] == false);
    r = Tu(s, "\"befehl\":\"kanal\",\"nummer\":1,\"an\":true,\"farbe\":null");
    CHECK(r["kanal"]["farbe"].is_null());

    // Ausgeschaltet: gemerkt, aber dunkel.
    Tu(s, "\"befehl\":\"aus\""); Writes(); NeuZaehlen();
    r = Tu(s, "\"befehl\":\"kanal\",\"nummer\":2,\"farbe\":\"#FFFFFF\"");
    CHECK(r["ok"] == true); CHECK(r["gesendet"] == false); CHECK(r["aus"] == true); CHECK(Writes() == 0);

    for (const char* u : {"", "\"nummer\":8", "\"nummer\":-1", "\"nummer\":\"1\"", "\"nummer\":1,\"korrektur\":{\"r\":201}",
                          "\"nummer\":1,\"korrektur\":{\"x\":1}", "\"nummer\":1,\"korrektur\":5", "\"nummer\":1,\"farbe\":7",
                          "\"nummer\":1,\"an\":0,\"farbe\":\"#111111\""}) {
        std::string z = "\"befehl\":\"kanal\""; if (*u) z += std::string(",") + u;
        const json w = Tu(s, z); if (!Fehler(w, "ungueltig")) printf("  nicht abgewiesen: %s\n", u);
        CHECK(Fehler(w, "ungueltig"));
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
    }
    CHECK(Tu(s, "\"befehl\":\"einstellungen\"")["kanaele"][1]["farbe"].is_null());

    // Im Schlaf spricht kein Befehl mit einem Geraet. Geweckt geht es sofort weiter.
    s.Schlafen(); Writes(); NeuZaehlen();
    std::thread wecker([&] { std::this_thread::sleep_for(std::chrono::milliseconds(150)); CHECK(Writes() == 0); s.Aufgewacht(); });
    r = Tu(s, "\"befehl\":\"kanal\",\"nummer\":3,\"farbe\":\"#010101\"");
    wecker.join(); CHECK(r["ok"] == true);
}

static void Abstimmen() {
    Anfang(); Steuerung s(Optionen()); s.Start();
    Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#0022FF\"");
    Tu(s, "\"befehl\":\"kanal\",\"nummer\":1,\"farbe\":\"#0003FF\"");

    // Die Tastatur bekommt ihre eigene Farbe; die gemeinsame bleibt, und die Kante ebenso.
    json r = Tu(s, "\"befehl\":\"abstimmen\",\"geraet\":\"tastatur\",\"farbe\":\"#0103FF\"");
    CHECK(r["ok"] == true); CHECK(r["gesendet"] == true); CHECK(r["ergebnis"] == "bestaetigt"); CHECK(r["farbe"] == "#0022FF");
    CHECK(r["abstimmung"].size() == 1); CHECK(r["abstimmung"][0]["bei"] == "#0022FF"); CHECK(r["abstimmung"][0]["farbe"] == "#0103FF");
    CHECK(Tu(s, "\"befehl\":\"tasten_lesen\"")["profil"]["farbe"] == "#0103FF");
    r = Tu(s, "\"befehl\":\"stand\""); CHECK(r["farbe"] == "#0022FF"); CHECK(r["ergebnis"]["maus"] == "gesendet"); CHECK(r["ergebnis"]["kante"] == "bestaetigt");
    CHECK(Tu(s, "\"befehl\":\"setzen\"")["angewendet"] == false);
    // Eine fremde Farbe geht unveraendert durch, zurueck gilt wieder die Abstimmung.
    Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#FF0000\""); CHECK(Tu(s, "\"befehl\":\"tasten_lesen\"")["profil"]["farbe"] == "#FF0000");
    Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#0022FF\""); CHECK(Tu(s, "\"befehl\":\"tasten_lesen\"")["profil"]["farbe"] == "#0103FF");

    // Fuer eine Farbe, die gerade nicht leuchtet: gemerkt, das Licht bleibt.
    r = Tu(s, "\"befehl\":\"abstimmen\",\"geraet\":\"maus\",\"bei\":\"#86FF10\",\"farbe\":\"#C0B000\",\"zeigen\":false");
    CHECK(r["gesendet"] == false); CHECK(r["ergebnis"] == "unbekannt");

    // Ein Kanal mit fester Farbe folgt danach wieder, sein Nachbar bleibt unberuehrt.
    r = Tu(s, "\"befehl\":\"abstimmen\",\"geraet\":\"aura\",\"kanal\":1,\"farbe\":\"#0003FF\"");
    CHECK(r["gesendet"] == true);
    r = Tu(s, "\"befehl\":\"einstellungen\"");
    CHECK(r["kanaele"][1]["farbe"].is_null()); CHECK(r["kanaele"][1]["abstimmung"][0]["farbe"] == "#0003FF"); CHECK(r["kanaele"][0]["abstimmung"].empty());
    CHECK(r["abstimmung"]["maus"][0]["bei"] == "#86FF10"); CHECK(r["abstimmung"]["ram"].empty()); CHECK(r["abstimmung"]["tastatur"].size() == 1);
    Tu(s, "\"befehl\":\"abstimmen\",\"geraet\":\"aura\",\"farbe\":\"#0004FF\"");
    r = Tu(s, "\"befehl\":\"einstellungen\""); CHECK(r["kanaele"][0]["abstimmung"].size() == 1); CHECK(r["kanaele"][1]["abstimmung"][0]["farbe"] == "#0004FF");

    // Zuruecknehmen: eine Farbe, dann alle.
    r = Tu(s, "\"befehl\":\"abstimmen\",\"geraet\":\"tastatur\",\"farbe\":null");
    CHECK(r["abstimmung"].empty()); CHECK(Tu(s, "\"befehl\":\"tasten_lesen\"")["profil"]["farbe"] == "#0022FF");
    CHECK(Tu(s, "\"befehl\":\"abstimmen\",\"geraet\":\"maus\",\"alle\":true")["abstimmung"].empty());

    std::this_thread::sleep_for(std::chrono::milliseconds(1500));   // hoechstens 20 Anfragen je Sekunde
    // Je Thema: nur solange es gilt. Dieselbe Farbe ohne Thema ist eine andere Einstellung.
    auto profil = [&] { return Tu(s, "\"befehl\":\"tasten_lesen\"")["profil"]["farbe"]; };
    r = Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#0022FF\",\"thema\":\"ozean\""); CHECK(r["angewendet"] == true); CHECK(r["thema"] == "ozean");
    r = Tu(s, "\"befehl\":\"abstimmen\",\"geraet\":\"tastatur\",\"thema\":\"ozean\",\"farbe\":\"#0009C8\"");
    CHECK(r["abstimmung"][0]["thema"] == "ozean"); CHECK(r["bekommt"] == "#0009C8"); CHECK(profil() == "#0009C8");
    Tu(s, "\"befehl\":\"setzen\",\"tempo\":3"); CHECK(Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#0022FF\"")["thema"] == "ozean");
    r = Tu(s, "\"befehl\":\"setzen\",\"thema\":\"wald\""); CHECK(r["angewendet"] == true); CHECK(profil() == "#0022FF");
    Tu(s, "\"befehl\":\"setzen\",\"thema\":\"ozean\""); CHECK(profil() == "#0009C8"); CHECK(Tu(s, "\"befehl\":\"einstellungen\"")["thema"] == "ozean");
    r = Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#00FF00\""); CHECK(r["thema"].is_null());
    Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#0022FF\""); CHECK(profil() == "#0022FF");

    std::this_thread::sleep_for(std::chrono::milliseconds(1500));   // hoechstens 20 Anfragen je Sekunde
    // Dauerhaft: jede Farbe, nur dieses Geraet, ein Teil laesst den Rest stehen, null ist neutral.
    r = Tu(s, "\"befehl\":\"abstimmen\",\"geraet\":\"tastatur\",\"korrektur\":{\"absenkung\":120}");
    CHECK(r["gesendet"] == true); CHECK(r["korrektur"]["absenkung"] == 120); CHECK(r["korrektur"]["r"] == 100); CHECK(profil() == "#0003FF");
    Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#FF8000\""); CHECK(profil() == "#FF3800");
    Tu(s, "\"befehl\":\"abstimmen\",\"geraet\":\"tastatur\",\"korrektur\":{\"r\":50}"); CHECK(profil() == "#7F3800");
    r = Tu(s, "\"befehl\":\"einstellungen\""); CHECK(r["korrektur"]["tastatur"]["absenkung"] == 120); CHECK(r["korrektur"]["maus"]["absenkung"] == 0);
    CHECK(r["bekommt"]["tastatur"] == "#7F3800"); CHECK(r["bekommt"]["kante"] == "#FF8000"); CHECK(r["kanaele"][0]["bekommt"] == "#FF8000");
    Tu(s, "\"befehl\":\"abstimmen\",\"geraet\":\"aura\",\"kanal\":1,\"korrektur\":{\"absenkung\":120}");
    r = Tu(s, "\"befehl\":\"einstellungen\""); CHECK(r["kanaele"][1]["bekommt"] == "#FF3800"); CHECK(r["kanaele"][2]["bekommt"] == "#FF8000");
    Tu(s, "\"befehl\":\"abstimmen\",\"geraet\":\"tastatur\",\"korrektur\":null"); CHECK(profil() == "#FF8000");
    std::this_thread::sleep_for(std::chrono::milliseconds(1500));   // hoechstens 20 Anfragen je Sekunde

    // Ausgeschaltet: gemerkt, aber dunkel.
    Tu(s, "\"befehl\":\"aus\""); Writes(); NeuZaehlen();
    r = Tu(s, "\"befehl\":\"abstimmen\",\"geraet\":\"maus\",\"farbe\":\"#111111\"");
    CHECK(r["ok"] == true); CHECK(r["gesendet"] == false); CHECK(r["aus"] == true); CHECK(Writes() == 0);

    for (const char* u : {"", ",\"geraet\":\"maus\"", ",\"geraet\":\"lampe\",\"farbe\":null", ",\"geraet\":\"maus\",\"kanal\":1,\"farbe\":null",
                          ",\"geraet\":\"aura\",\"kanal\":8,\"farbe\":null", ",\"geraet\":\"maus\",\"farbe\":\"rot\"",
                          ",\"geraet\":\"maus\",\"farbe\":null,\"korrektur\":null", ",\"geraet\":\"maus\",\"korrektur\":{\"absenkung\":201}",
                          ",\"geraet\":\"maus\",\"korrektur\":{\"gamma\":1}", ",\"geraet\":\"maus\",\"korrektur\":{}", ",\"geraet\":\"maus\",\"korrektur\":null,\"thema\":\"x\"",
                          ",\"geraet\":\"maus\",\"farbe\":null,\"thema\":\"\"", ",\"geraet\":\"maus\",\"farbe\":null,\"thema\":\"a\\nb\"",
                          ",\"geraet\":\"maus\",\"farbe\":null,\"alle\":true", ",\"geraet\":\"maus\",\"alle\":true,\"bei\":\"#010101\"",
                          ",\"geraet\":\"maus\",\"farbe\":\"#111111\",\"bei\":\"#000000\""}) {
        const json w = Tu(s, std::string("\"befehl\":\"abstimmen\"") + u); if (!Fehler(w, "ungueltig")) printf("  nicht abgewiesen: %s\n", u);
        CHECK(Fehler(w, "ungueltig"));
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
    }
}

static void Tasten() {
    Anfang(); Steuerung s(Optionen()); s.Start();
    Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#102030\"");
    json r = Tu(s, "\"befehl\":\"tasten_lesen\"");
    CHECK(r["ok"] == true); CHECK(r["tasten"].size() == 90); CHECK(r["profil"]["gelesen"] == true); CHECK(r["profil"]["farbe"] == "#102030");
    CHECK(r["tasten"][0]["farbe"] == "#102030"); CHECK(r["profil"]["modus"] == KB_MODE_STATIC);

    // Eine Taste umfaerben: ihr Tripel aendert sich, der Nachbar traegt die Profilfarbe.
    r = Tu(s, "\"befehl\":\"tasten_setzen\",\"farben\":{\"0,1\":\"#FF0102\"}");
    CHECK(r["ok"] == true); CHECK(r["geschrieben"]["bestaetigt"] == true); CHECK(r["geschrieben"]["tasten"] == 90); CHECK(r["geschrieben"]["modus_versucht"] == false);
    const uint8_t* t = aufz::tastatur.speicher + kblayout::KeyColorOffset(0, 1);
    CHECK(t[0] == 0xFF); CHECK(t[1] == 1); CHECK(t[2] == 2); CHECK(t[3] == 0x10);
    r = Tu(s, "\"befehl\":\"tasten_lesen\"");
    CHECK(r["tasten"][1]["farbe"] == "#FF0102"); CHECK(r["tasten"][0]["farbe"] == "#102030");

    // Ein Modus allein wird nur gemerkt.
    Writes(); NeuZaehlen();
    r = Tu(s, "\"befehl\":\"tasten_setzen\",\"modus\":19");
    CHECK(r["ok"] == true); CHECK(r["geschrieben"].is_null()); CHECK(Writes() == 0);
    CHECK(Tu(s, "\"befehl\":\"einstellungen\"")["tasten_modus"] == 19);

    for (const char* u : {"\"modus\":6", "\"modus\":255", "\"modus\":\"19\"", "\"farben\":{}", "\"farben\":[]", "\"farben\":{\"0,1\":\"rot\"}",
                          "\"farben\":{\"0,1x\":\"#000000\"}", "\"farben\":{\" 0,1\":\"#000000\"}", "\"farben\":{\"20,5\":\"#000000\"}",
                          "\"farben\":{\"0,1\":\"#000000\",\"-1,0\":\"#000000\"}"}) {
        const json w = Tu(s, std::string("\"befehl\":\"tasten_setzen\",") + u);
        if (!Fehler(w, "ungueltig")) printf("  nicht abgewiesen: %s\n", u);
        CHECK(Fehler(w, "ungueltig"));
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
    }
    CHECK(Writes() == 0); CHECK(t[0] == 0xFF);

    // Uebernimmt das Geraet ein Byte nicht, steht das in der Antwort.
    aufz::tastatur.verwirft = kblayout::KeyColorOffset(0, 1);
    r = Tu(s, "\"befehl\":\"tasten_setzen\",\"farben\":{\"0,1\":\"#030405\"},\"modus\":null");
    CHECK(r["ok"] == true); CHECK(r["geschrieben"]["bestaetigt"] == false); CHECK(r["geschrieben"]["abweichung_bei"] == kblayout::KeyColorOffset(0, 1));

    {   // eigener Block: sein Arbeiter muss fertig sein, bevor unten gezaehlt wird
    Anfang(); aufz::tastatur.da = false; Steuerung u(Optionen()); u.Start();
    r = Tu(u, "\"befehl\":\"tasten_lesen\""); CHECK(r["ok"] == true); CHECK(r["tasten"].empty()); CHECK(r["profil"]["gelesen"] == false);
    CHECK(Fehler(Tu(u, "\"befehl\":\"tasten_setzen\",\"farben\":{\"0,1\":\"#000000\"}"), "nicht_erreichbar"));
    }

    Anfang(); Steuerung k(Optionen(0, true)); k.Start();
    Tu(k, "\"befehl\":\"tasten_lesen\""); r = Tu(k, "\"befehl\":\"tasten_setzen\",\"farben\":{\"0,1\":\"#000000\"}");
    CHECK(r["ok"] == true); CHECK(Tu(k, "\"befehl\":\"kanal\",\"nummer\":0")["gesendet"] == false); CHECK(Writes() == 0);
}

static void MeldungenUndNummer() {
    Anfang(); Steuerung s(Optionen()); s.Start();
    json r = Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#102030\"");
    const auto n1 = r["nummer"].get<unsigned long long>();
    r = Tu(s, "\"befehl\":\"meldungen\"");
    CHECK(r["ok"] == true); CHECK(r["zeilen"].size() > 2); const auto bis = r["bis"].get<unsigned long long>();
    CHECK(Tu(s, "\"befehl\":\"meldungen\",\"seit\":" + std::to_string(bis))["zeilen"].empty());
    CHECK(Tu(s, "\"befehl\":\"stand\"")["nummer"] == n1);
    r = Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#102031\"");
    CHECK(r["nummer"].get<unsigned long long>() > n1);
    // Eine neue Anwendung faengt ein neues Protokoll an.
    r = Tu(s, "\"befehl\":\"meldungen\",\"seit\":" + std::to_string(bis));
    CHECK(!r["zeilen"].empty()); CHECK(r["ab"].get<unsigned long long>() > bis);
    CHECK(Fehler(Tu(s, "\"befehl\":\"meldungen\",\"seit\":-1"), "ungueltig"));
    // Was das Zuruecksetzen meldet, bleibt mit der folgenden Anwendung lesbar.
    Tu(s, "\"befehl\":\"anwenden\""); const std::string z = Tu(s, "\"befehl\":\"meldungen\"")["zeilen"].dump();
    CHECK(z.find("Resetting all") != std::string::npos); CHECK(z.find("Applying") != std::string::npos);
    Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#102032\"");
    CHECK(Tu(s, "\"befehl\":\"meldungen\"")["zeilen"].dump().find("Resetting all") == std::string::npos);
    // Der Speicher dafuer ist begrenzt.
    Steuerung::Optionen o = Optionen(0, true); o.zeilen = 5;
    Steuerung k(o); k.Start(); Tu(k, "\"befehl\":\"anwenden\"");
    for (int i = 0; i < 12; i++) Tu(k, "\"befehl\":\"kanal\",\"nummer\":" + std::to_string(i % 8));
    r = Tu(k, "\"befehl\":\"meldungen\""); CHECK(r["zeilen"].size() == 5); CHECK(r["bis"].get<int>() >= 12);
}

// Speichern ersetzt die Datei in einem Stueck und laesst nichts daneben liegen.
static void Einstellungen() {
    const std::wstring p = L"einstellungen.test.json";
    DeleteFileW(p.c_str());
    RGBConfig a; a.red = 12; a.lightsOff = true; a.savedB = 77; a.aura[2].red_adjust = 55; a.Save(p);
    RGBConfig b; b.Load(p);
    CHECK(b.red == 12); CHECK(b.lightsOff); CHECK(b.savedB == 77); CHECK(b.aura[2].red_adjust == 55);
    a.red = 13; a.Save(p); RGBConfig c; c.Load(p); CHECK(c.red == 13);
    CHECK(GetFileAttributesW((p + L".neu").c_str()) == INVALID_FILE_ATTRIBUTES);

    // Kann die neue Fassung nicht geschrieben werden, bleibt die alte ganz.
    CreateDirectoryW((p + L".neu").c_str(), nullptr);
    a.red = 99; a.Save(p); RGBConfig d; d.Load(p); CHECK(d.red == 13);
    RemoveDirectoryW((p + L".neu").c_str()); DeleteFileW(p.c_str());
}

// Geschrieben wird nur im Ordner des Dienstes. Die Datei der alten Fassung wird
// einmal uebernommen und bleibt, wie sie ist.
static void Ablage() {
    const std::wstring neu = L"ablage.test", alt = L"frueher.test.json";
    const auto weg = [&] { DeleteFileW((neu + L"\\config.json").c_str()); DeleteFileW((neu + L"\\asus_hw_config.bin").c_str()); RemoveDirectoryW(neu.c_str()); };
    weg(); CreateDirectoryW(neu.c_str(), nullptr);
    RGBConfig a; a.red = 1; a.green = 2; a.blue = 3; a.aura[2].red_adjust = 55; a.Save(alt);
    Steuerung::Optionen o = Optionen(); o.dateien = true; o.ordner = neu; o.frueher = alt;
    Anfang();
    { Steuerung s(o); s.Start(); CHECK(Tu(s, "\"befehl\":\"stand\"")["farbe"] == "#010203");
      CHECK(ablage::Da(neu + L"\\config.json")); CHECK(ablage::Da(neu + L"\\asus_hw_config.bin"));
      Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#0A0B0C\""); }
    RGBConfig b; b.Load(neu + L"\\config.json"); CHECK(b.red == 0x0A); CHECK(b.aura[2].red_adjust == 55);
    RGBConfig c; c.Load(alt); CHECK(c.red == 1);
    { Steuerung s(o); s.Start(); CHECK(Tu(s, "\"befehl\":\"stand\"")["farbe"] == "#0A0B0C"); }
    weg(); DeleteFileW(alt.c_str());
    // Ohne Dateien schreibt der Kern auch seinen Zwischenspeicher nicht.
    { Steuerung s(Optionen()); s.Start(); } CHECK(!ablage::Da(L"asus_hw_config.bin"));
}

static erkennung::Bestand Fremd() {
    erkennung::Bestand b;
    b.boardHersteller = "Micro-Star International Co., Ltd."; b.boardName = "MAG B650 TOMAHAWK";
    b.usb = { {0x1462, 0x7D75, 0x0001, 0x00, "MSI", "MYSTIC LIGHT "}, {0x1532, 0x0084, 1, 2, "Razer", "Razer DeathAdder V2"},
              {0x1532, 0x0084, 1, 6, "Razer", "Razer DeathAdder V2"}, {0x046D, 0xC33C, 1, 6, "Logitech", "G513"},
              {0x046D, 0xC33C, 0x59, 1, "Logitech", "G513"}, {0x0D8C, 0x0134, 0x0C, 1, "C-Media", "USB Audio"}, {0, 0, 1, 2, "", ""} };
    b.ram = { {"Kingston", "KF560C36-16", 0x22}, {"Kingston", "KF560C36-16", 0x22}, {"G Skill Intl", "F4-3600C16", 0x1A} };
    b.karten = { {"NVIDIA GeForce RTX 4070", 0x10DE, 0x2786, 0x1458, 0x40EE}, {"Karte", 0x10DE, 0x2786, 0xABCD, 1} };
    b.programme = { "MSI Mystic Light" };
    return b;
}
static json Fund(const json& r, const char* name) {
    for (const auto& f : r["funde"]) if (f["name"] == name) return f;
    return json::object();
}

static void Erkennung() {
    auto o = Optionen(); o.lies = Fremd;
    Anfang(); Steuerung s(o); s.Start(); Tu(s, "\"befehl\":\"anwenden\""); NeuZaehlen();
    json r = Tu(s, "\"befehl\":\"erkennen\"");
    CHECK(r["ok"] == true); CHECK(r["funde"].size() == 8); CHECK(Writes() == 0);
    json f = Fund(r, "MAG B650 TOMAHAWK");      // der Lichtchip gehoert zum Board
    CHECK(f["marke"] == "MSI"); CHECK(f["stand"] == "marke"); CHECK(f["kennung"] == "1462:7D75"); CHECK(Fund(r, "MYSTIC LIGHT ").empty());
    CHECK(Fund(r, "Razer DeathAdder V2")["stand"] == "marke"); CHECK(Fund(r, "G513")["stand"] == "windows");
    f = Fund(r, "USB Audio"); CHECK(f["stand"] == "offen"); CHECK(f["marke"] == "C-Media");
    f = Fund(r, "KF560C36-16"); CHECK(f["marke"] == "Kingston"); CHECK(f["anzahl"] == 2); CHECK(f["stand"] == "marke");
    CHECK(Fund(r, "F4-3600C16")["stand"] == "marke");      // DDR4 kennt der Treiber nicht
    CHECK(Fund(r, "NVIDIA GeForce RTX 4070")["marke"] == "Gigabyte"); CHECK(Fund(r, "Karte")["marke"] == "ABCD");
    CHECK(r["programme"][0] == "MSI Mystic Light"); CHECK(r["nicht_gelesen"].empty());
    for (const auto& x : r["funde"]) CHECK(!x.contains("geraet"));

    // Fremder Arbeitsspeicher: kein Zugriff auf den SMBus, auch kein lesender.
    NeuZaehlen(); r = Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#0A0B0C\"");
    CHECK(r["ergebnis"]["ram"] == "fehler"); CHECK(r["ergebnis"]["aura"] == "gesendet");
    CHECK(Aufzeichnung().find("smbus") == std::string::npos); CHECK(Tu(s, "\"befehl\":\"meldungen\"").dump().find("SMBus bleibt") != std::string::npos);
    CHECK(!erkennung::RamFremd(erkennung::Bestand{}));      // nicht lesbar ist nicht fremd
    CHECK(Fehler(Tu(s, "\"befehl\":\"erkennen\",\"warten\":false"), "unbekanntes_feld"));

    // Der Rechner, fuer den OneClickRGB gebaut ist.
    o.lies = [] { erkennung::Bestand b; b.boardHersteller = "ASUSTeK COMPUTER INC."; b.boardName = "Z790-H";
        b.usb = { {0x0B05, 0x19AF, 0xFF72, 0xA1, "AsusTek", "AURA LED Controller"}, {0x3299, 0x4E9F, 1, 6, "", ""}, {0x3299, 0x4E9F, 0xFF1C, 0x92, "", "Tastatur"},
                  {0x1038, 0x1724, 1, 2, "", "Rival 600"} };
        b.ram = { {"G Skill Intl", "F5-6800", 0x22}, {"G Skill Intl", "F5-6800", 0x22} }; b.nichtGelesen = {"grafikkarte"}; return b; };
    Anfang(); Steuerung t(o); t.Start();
    r = Tu(t, "\"befehl\":\"erkennen\"");
    CHECK(r["funde"].size() == 4); CHECK(Fund(r, "Z790-H")["geraet"] == "aura"); CHECK(Fund(r, "Tastatur")["geraet"] == "tastatur");
    CHECK(Fund(r, "Rival 600")["geraet"] == "maus"); CHECK(Fund(r, "F5-6800")["geraet"] == "ram"); CHECK(Fund(r, "F5-6800")["anzahl"] == 2);
    for (const auto& x : r["funde"]) { CHECK(x["stand"] == "gesteuert"); CHECK(x.contains("ergebnis")); }
    CHECK(r["nicht_gelesen"][0] == "grafikkarte");

    // Dieselbe Tastatur ohne ihren Lichtanschluss oeffnet der Kern nicht.
    erkennung::Bestand b; b.usb = { {0x3299, 0x4E9F, 1, 6, "", "Tastatur"} };
    CHECK(erkennung::Ordne(b)[0].stand == erkennung::Stand::Marke);

    // SMBIOS: ein Board, ein leerer Steckplatz, ein Riegel, eine Struktur ohne Texte davor.
    std::vector<uint8_t> d = { 0,3,0,0, 0,0,0,0 };
    auto dazu = [&](uint8_t art, std::vector<uint8_t> fest, const char* texte, size_t n) {
        d.push_back(art); d.push_back((uint8_t)(fest.size() + 4)); d.push_back(0); d.push_back(0);
        d.insert(d.end(), fest.begin(), fest.end()); d.insert(d.end(), texte, texte + n);
        const uint32_t l = (uint32_t)d.size() - 8; memcpy(&d[4], &l, 4);
    };
    dazu(32, {1,2,3}, "\0\0", 2);
    dazu(2, {1,2}, "ASRock\0X670E \xFF\0\0", 16);
    std::vector<uint8_t> riegel(0x24, 0); riegel[0x12 - 4] = 0x22; riegel[0x17 - 4] = 1; riegel[0x1A - 4] = 2;
    dazu(17, riegel, "leer\0-\0\0", 8);
    riegel[0x0C - 4] = 1;
    dazu(17, riegel, "Corsair\0CMH32  \0\0", 17);
    erkennung::Bestand x;
    CHECK(erkennung::LiesSmbios(d.data(), d.size(), x)); CHECK(x.boardHersteller == "ASRock"); CHECK(x.boardName == "X670E ?");
    CHECK(x.ram.size() == 1); if (x.ram.size() == 1) { CHECK(x.ram[0].teil == "CMH32"); CHECK(x.ram[0].typ == 0x22); }
    // Abgeschnitten darf es enden, wo es will; gelesen wird nie dahinter.
    for (size_t n = 0; n < d.size(); n++) {
        std::vector<uint8_t> kurz(d.begin(), d.begin() + n);
        if (n >= 8) { const uint32_t l = (uint32_t)n - 8; memcpy(&kurz[4], &l, 4); }
        erkennung::Bestand y; erkennung::LiesSmbios(kurz.data(), n, y); CHECK(y.ram.size() <= 1);
    }
    CHECK(!erkennung::LiesSmbios(d.data(), 20, x));     // Laenge groesser als die Daten
}

static json Eines(Steuerung& s, const char* id) {
    const json r = Tu(s, "\"befehl\":\"geraete\"");
    for (const auto& g : r["geraete"]) if (g["id"] == id) return g;
    return json::object();
}
// Was wirklich im Rechner steckt: beim Start gelesen, durch Erfolg belegt, beim Erkennen neu.
static void Anwesenheit() {
    static erkennung::Bestand b;
    b = {}; b.boardHersteller = "ASUSTeK COMPUTER INC."; b.boardName = "Z790-H";
    b.usb = { {0x0B05, 0x19AF, 0xFF72, 0xA1, "AsusTek", "AURA"}, {0x3299, 0x4E9F, 0xFF1C, 0x92, "", "Gaming Keyboard"} };
    b.ram = { {"Kingston", "KF560", 0x22} };
    auto o = Optionen(); o.lies = [] { return b; };
    Anfang(); aufz::maus.da = false; Steuerung s(o); s.Start();
    json r = Tu(s, "\"befehl\":\"setzen\",\"farbe\":\"#102030\"");
    CHECK(r["da"] == json({ {"aura", true}, {"maus", false}, {"tastatur", true}, {"kante", true}, {"ram", false} }));
    json g = Eines(s, "aura"); CHECK(g["da"] == true); CHECK(g["modell"] == "ASUS Z790-H"); CHECK(g["kennung"] == "0B05:19AF"); CHECK(g["name"] == "ASUS Aura");
    g = Eines(s, "kante"); CHECK(g["modell"] == "EVision Gaming Keyboard"); CHECK(g["kennung"] == "3299:4E9F");
    g = Eines(s, "maus"); CHECK(g["da"] == false); CHECK(g["modell"].is_null()); CHECK(g["kennung"].is_null()); CHECK(g["ergebnis"] == "fehler");

    // Eingesteckt und beschrieben: sie ist da, auch ohne neues Nachsehen. Eine Farbe spaeter aendert sich daran nichts.
    const auto nummer = [&] { return Tu(s, "\"befehl\":\"stand\"")["nummer"].get<unsigned long long>(); };
    auto n = nummer(); aufz::maus.da = true;
    r = Tu(s, "\"befehl\":\"abstimmen\",\"geraet\":\"maus\",\"farbe\":\"#010203\"");
    CHECK(r["gesendet"] == true); r = Tu(s, "\"befehl\":\"stand\""); CHECK(r["da"]["maus"] == true); CHECK(r["da"]["ram"] == false); CHECK(nummer() > n);

    // Abgezogen: das naechste Nachsehen merkt es. Ein altes "gesendet" holt sie nicht zurueck.
    n = nummer(); Tu(s, "\"befehl\":\"erkennen\""); CHECK(Tu(s, "\"befehl\":\"stand\"")["da"]["maus"] == false); CHECK(nummer() > n);
    n = nummer(); Tu(s, "\"befehl\":\"erkennen\""); CHECK(nummer() == n);
    Tu(s, "\"befehl\":\"abstimmen\",\"geraet\":\"tastatur\",\"farbe\":\"#010203\""); CHECK(Tu(s, "\"befehl\":\"stand\"")["da"]["maus"] == false);

    // Nicht lesbar ist UNBEKANNT, nicht "fehlt".
    b = {}; b.nichtGelesen = {"usb", "ram"}; Tu(s, "\"befehl\":\"erkennen\"");
    r = Tu(s, "\"befehl\":\"stand\"")["da"]; for (const char* id : {"aura", "maus", "tastatur", "kante", "ram"}) CHECK(r[id].is_null());
    b.nichtGelesen = {"ram"}; Tu(s, "\"befehl\":\"erkennen\""); r = Tu(s, "\"befehl\":\"stand\"")["da"];
    CHECK(r["ram"].is_null()); CHECK(r["kante"] == false); CHECK(r["aura"] == false);

    // Im Probelauf wird beim Start nicht gelesen; dort bleibt alles unbekannt, auch nach dem Erkennen.
    auto p = Optionen(0, true); bool gelesen = false; p.lies = [&] { gelesen = true; return b; };
    Steuerung t(p); t.Start(); Tu(t, "\"befehl\":\"anwenden\""); CHECK(!gelesen); Tu(t, "\"befehl\":\"erkennen\""); CHECK(gelesen);
    r = Tu(t, "\"befehl\":\"stand\""); for (const auto& x : r["da"]) CHECK(x.is_null());
    CHECK(r["da"].size() == 5);

    // Ein neu gestarteter Dienst faengt nicht bei einer Nummer an, die ein Fenster schon kennt.
    n = nummer(); std::this_thread::sleep_for(std::chrono::milliseconds(50)); Steuerung u(o); u.Start(); CHECK(Tu(u, "\"befehl\":\"stand\"")["nummer"].get<unsigned long long>() > n);
}

// Ein Geraet mit drei Zonen; die zweite lehnt ab.
struct Muster : treiber::Treiber {
    explicit Muster(bool da) : Treiber(nullptr), da(da) {}
    bool da; int n = 0; std::string weg;
    std::vector<treiber::Bild> bilder;
    ChannelConfig c;
    bool Oeffne() override { weg += "o"; Melde(L"ohne Empfaenger"); return da; }
    bool Naechste(treiber::Zone& z) override {
        CHECK(z.abstimmung == nullptr && z.leds == 1 && !z.eigeneFarbe);     // jede Zone beginnt leer
        if (n == 3) return false;
        z.adresse = n; z.leds = n * 3; z.abstimmung = n ? &c : nullptr; z.eigeneFarbe = n == 2; n++;
        return true;
    }
    bool Schreibe(const treiber::Zone& z, const treiber::Bild& b, const treiber::Auftrag&) override {
        weg += std::to_string(z.adresse); bilder.push_back(b); return z.adresse != 1;
    }
    Ergebnis Schliesse(int v, int a) override { weg += "s"; CHECK(v == 3); CHECK(a == 2); return Ergebnis::Gesendet; }
};
static void Ablauf() {
    Muster m(true);
    m.c.red_adjust = 50; m.c.override_active = true; m.c.override_r = 200; m.c.override_g = 7; m.c.override_b = 9;
    CHECK(treiber::Fahre(m, {{100, 20, 30}}) == Ergebnis::Gesendet); CHECK(m.weg == "o012s");
    CHECK(m.bilder[0].size() == 1); CHECK(m.bilder[1].size() == 3); CHECK(m.bilder[2].size() == 6);     // eine Farbe je LED, mindestens eine
    CHECK(m.bilder[0][0].r == 100); CHECK(m.bilder[1][2].r == 50); CHECK(m.bilder[1][2].g == 20);
    CHECK(m.bilder[2][5].r == 100); CHECK(m.bilder[2][5].g == 7);
    Muster aus(true); aus.c = m.c;
    treiber::Fahre(aus, {{0, 0, 0}, 0, 0, 0, true}); CHECK(aus.bilder[2][0].g == 0);
    Muster weg(false); CHECK(treiber::Fahre(weg, {}) == Ergebnis::Fehler); CHECK(weg.weg == "o");
}

int main() {
    Ablauf(); Ablage(); Einstellungen(); Setzt(); AusUndZurueck(); Standby(); SchlafenGegenAnwenden(); GeraeteFehlen(); TastaturStumm(); WeistAb(); Grenzen(); Trocken(); ListeUndEnde();
    Kanaele(); Abstimmen(); Tasten(); MeldungenUndNummer(); Erkennung(); Anwesenheit();
    aufz::Schliesse();
    printf(g_rot ? "FEHLER  Dienst: %d Pruefungen, %d falsch\n" : "OK      Dienst: %d Pruefungen, %d falsch\n", g_n, g_rot);
    return g_rot ? 1 : 0;
}
