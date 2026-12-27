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
static Steuerung::Optionen Optionen(unsigned abstand = 0, bool trocken = false) {
    Steuerung::Optionen o; o.dateien = false; o.abstandMs = abstand; o.trocken = trocken; return o;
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

int main() {
    Einstellungen(); Setzt(); AusUndZurueck(); Standby(); SchlafenGegenAnwenden(); GeraeteFehlen(); WeistAb(); Grenzen(); Trocken(); ListeUndEnde();
    aufz::Schliesse();
    printf(g_rot ? "FEHLER  Dienst: %d Pruefungen, %d falsch\n" : "OK      Dienst: %d Pruefungen, %d falsch\n", g_n, g_rot);
    return g_rot ? 1 : 0;
}
