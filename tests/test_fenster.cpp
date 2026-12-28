// Was das Fenster ohne Fenster koennen muss: Nachrichten uebersetzen, seine Datei
// fuehren, den Dienst fragen, die Aufgabe beschreiben. Kein Geraet, keine Einstellung
// des Benutzers, keine Aufgabe wird beruehrt. Bauen und fahren: tests\pruefe_fenster.cmd
#define _CRT_SECURE_NO_WARNINGS
#define NOMINMAX
#include <windows.h>
#include "fenster/einstellungen.h"
#include "fenster/spiegel.h"
#include "dienst/aufgabe.h"
#include "dienst/kunde.h"
#include "dienst/pipe.h"

#include <atomic>
#include <cstdio>
#include <thread>

static int g_n = 0, g_rot = 0;
#define CHECK(b) do { g_n++; if (!(b)) { g_rot++; printf("  FEHLER Zeile %d: %s\n", __LINE__, #b); } } while (0)

static void Spiegel() {
    Lichtstand st; st.red = 1; st.green = 2; st.blue = 255; st.brightness = 3; st.speed = 1; st.wahl.Setze("maus", false);
    st.kbMode = KB_MODE_RAINBOW;
    json a = spiegel::Setzen(st, true);
    CHECK(a["farbe"] == "#0102FF"); CHECK(a["helligkeit"] == 3); CHECK(a["tempo"] == 1); CHECK(a["einschalten"] == true);
    CHECK(a["tastatur"] == "rainbow"); CHECK(a["an"]["maus"] == false); CHECK(a["an"]["ram"] == true);
    CHECK(spiegel::Setzen(st, false)["einschalten"] == false);
    st.kbMode = 0xEE; CHECK(!spiegel::Setzen(st, true).contains("tastatur"));

    // Hin und zurueck ergibt dasselbe.
    st.kbMode = KB_MODE_RAINBOW;
    a["aus"] = true;
    Lichtstand r; bool aus = false;
    CHECK(spiegel::Uebernimm(a, r, aus)); CHECK(aus);
    CHECK(r.red == 1 && r.green == 2 && r.blue == 255 && r.brightness == 3 && r.speed == 1);
    CHECK(r.kbMode == KB_MODE_RAINBOW); CHECK(r.edgeMode == st.edgeMode); CHECK(!r.wahl.An("maus")); CHECK(r.wahl.An("aura"));

    // Eine kaputte Antwort aendert nichts, auch nicht halb.
    for (const char* feld : {"farbe", "helligkeit", "tempo", "tastatur", "kante", "an", "aus"}) {
        json k = a; k["farbe"] = "#999999"; k["aus"] = false; k.erase(feld);
        Lichtstand v = r; bool w = true;
        CHECK(!spiegel::Uebernimm(k, v, w)); CHECK(v.red == 1 && v.blue == 255 && w);
    }
    json k = a; k["farbe"] = "rot"; CHECK(!spiegel::Uebernimm(k, r, aus));
    CHECK(!spiegel::Uebernimm(json::object(), r, aus));

    // Das Fenster nennt danach genau die Geraete, die der Dienst nennt.
    k = a; k["an"] = { {"maus", false}, {"luefter", true} };
    CHECK(spiegel::Uebernimm(k, r, aus)); CHECK(spiegel::Setzen(r, true)["an"] == k["an"]);
    k["an"]["luefter"] = 1; CHECK(!spiegel::Uebernimm(k, r, aus));
}

// Nur ein klares Nein blendet ein Geraet aus.
static void Anwesenheit() {
    json g = { {"geraete", { { {"id", "maus"}, {"da", false}, {"modell", nullptr} }, { {"id", "aura"}, {"da", true}, {"modell", "ASUS Z790-H"} },
                             { {"id", "ram"}, {"da", nullptr}, {"modell", nullptr} }, { {"id", "kante"} } }} };
    auto l = spiegel::Anwesende(g);
    CHECK(l.size() == 4); CHECK(!l["maus"].zeigen); CHECK(l["aura"].zeigen && l["aura"].modell == "ASUS Z790-H");
    CHECK(l["ram"].zeigen && l["ram"].modell.empty()); CHECK(l["kante"].zeigen);
    g["geraete"][3].erase("id"); CHECK(spiegel::Anwesende(g).empty()); CHECK(spiegel::Anwesende(json::object()).empty());
}

// config.json: die alten Schluessel bleiben, damit eine aeltere Fassung die Datei weiter liest.
static void Auswahldatei() {
    const std::wstring p = L"auswahl.test.json";
    RGBConfig a, b;
    a.wahl.Setze("ram", false); a.Save(p);
    json d; { std::ifstream f(p); d = json::parse(f); }
    CHECK(d["enableRAM"] == false && d["enableAura"] == true && d["enableMouse"] == true && d["enableKeyboard"] == true && d["enableEdge"] == true);
    CHECK(!d.contains("geraete"));
    b.Load(p); CHECK(!b.wahl.An("ram")); CHECK(b.wahl.An("kante")); CHECK(b.wahl.An("noch_nie_gehoert"));
    a.wahl.Setze("luefter", false); a.Save(p);
    { std::ifstream f(p); d = json::parse(f); } CHECK(d["geraete"] == json({ {"luefter", false} }));
    d.erase("enableMouse"); d["geraete"]["uhr"] = "ja"; { std::ofstream f(p); f << d; }
    RGBConfig c; c.Load(p); CHECK(!c.wahl.An("luefter")); CHECK(!c.wahl.An("ram")); CHECK(c.wahl.An("maus")); CHECK(!c.wahl.von.count("uhr"));
    DeleteFileW(p.c_str());
}

static json Kanaele() {
    json l = json::array();
    for (int i = 0; i < 8; i++)
        l.push_back({ {"nummer", i}, {"an", i != 2}, {"vorhanden", i < 3}, {"farbe", nullptr}, {"name", "K" + std::to_string(i)},
                      {"leds", 10 + i}, {"korrektur", { {"r", 100}, {"g", 90}, {"b", 80} }} });
    l[1]["farbe"] = "#010203";
    return { {"board", { {"erkannt", true}, {"firmware", "AULA3"}, {"kanaele", 3} }}, {"kanaele", l}, {"tasten_modus", nullptr} };
}

static void KanaeleUndTasten() {
    RGBConfig c; AsusHardwareConfig b;
    CHECK(spiegel::Uebernimm(Kanaele(), c, b));
    CHECK(b.valid); CHECK(b.numChannels == 3); CHECK(!strcmp(b.firmware, "AULA3")); CHECK(b.channels[2].ledCount == 12); CHECK(!b.channels[3].present);
    CHECK(!c.aura[2].enabled); CHECK(c.aura[1].override_active && c.aura[1].override_b == 3); CHECK(!c.aura[0].override_active);
    CHECK(c.aura[0].blue_adjust == 80); CHECK(c.kbCustomMode == 0xFF);
    json k = Kanaele(); k["tasten_modus"] = 19; CHECK(spiegel::Uebernimm(k, c, b)); CHECK(c.kbCustomMode == 19);

    // Ein langer Name laeuft nicht ueber; eine fremde Nummer trifft keinen Speicher.
    k = Kanaele(); k["kanaele"][0]["name"] = std::string(500, 'x'); k["kanaele"][7]["nummer"] = 99; k["board"]["kanaele"] = 50;
    CHECK(spiegel::Uebernimm(k, c, b)); CHECK(strlen(b.channels[0].name) < sizeof(b.channels[0].name)); CHECK(b.numChannels <= AURA_CONFIG_CHANNELS);
    k = Kanaele(); k["kanaele"][5].erase("korrektur"); k["kanaele"][0]["an"] = false;
    CHECK(!spiegel::Uebernimm(k, c, b)); CHECK(c.aura[0].enabled);

    // Abstimmungen: ohne sie wie frueher, mit ihnen je Geraet; eine kaputte aendert nichts.
    k = Kanaele();
    k["kanaele"][0]["abstimmung"] = json::array({ { {"bei", "#0022FF"}, {"farbe", "#0003FF"} } });
    k["abstimmung"] = { {"maus", k["kanaele"][0]["abstimmung"]}, {"tastatur", json::array()}, {"kante", json::array()}, {"ram", k["kanaele"][0]["abstimmung"]} };
    CHECK(spiegel::Uebernimm(k, c, b)); CHECK(c.aura[0].abstimmung.punkte.size() == 1); CHECK(c.aura[1].abstimmung.punkte.empty());
    CHECK(c.steelseries.abstimmung.punkte.size() == 1 && c.steelseries.abstimmung.punkte[0].nach[1] == 3); CHECK(c.ram[3].abstimmung.punkte.size() == 1);
    k["abstimmung"]["maus"][0]["farbe"] = "blau"; CHECK(!spiegel::Uebernimm(k, c, b)); CHECK(c.steelseries.abstimmung.punkte.size() == 1);
    const uint8_t bei[3] = {0, 34, 255}, nach[3] = {0, 3, 255};
    CHECK(spiegel::Abstimmen("aura", 1, bei, nach) == json({ {"befehl", "abstimmen"}, {"geraet", "aura"}, {"kanal", 1}, {"bei", "#0022FF"}, {"farbe", "#0003FF"} }));
    CHECK(spiegel::Abstimmen("maus", -1, bei, nullptr)["farbe"].is_null()); CHECK(!spiegel::Abstimmen("maus", -1, bei, nach).contains("kanal"));
    CHECK(spiegel::Uebernimm(Kanaele(), c, b)); CHECK(c.steelseries.abstimmung.punkte.empty());
    CHECK(spiegel::Abstimmen("maus", -1, bei, nach, "ozean")["thema"] == "ozean"); CHECK(!spiegel::Abstimmen("maus", -1, bei, nach).contains("thema"));

    // Thema und dauerhafte Korrektur: ein Dienst, der sie nicht nennt, meint neutral.
    k = Kanaele(); k["thema"] = "ozean"; k["kanaele"][1]["korrektur"]["absenkung"] = 120; k["kanaele"][1]["korrektur"]["helligkeit"] = 70;
    k["korrektur"] = json::object();
    for (const char* n : {"maus", "tastatur", "kante", "ram"}) k["korrektur"][n] = { {"r", 90}, {"g", 80}, {"b", 70}, {"absenkung", 60}, {"helligkeit", 50} };
    CHECK(spiegel::Uebernimm(k, c, b)); CHECK(c.thema == "ozean" && c.aura[1].abstimmung.thema == "ozean" && c.ram[2].abstimmung.thema == "ozean");
    CHECK(c.aura[1].absenkung == 120 && c.aura[1].brightness == 70); CHECK(c.aura[0].absenkung == 0 && c.aura[0].brightness == 100);
    CHECK(c.keyboard.green_adjust == 80 && c.keyboard.absenkung == 60); CHECK(c.ram[3].brightness == 50);
    k["korrektur"]["ram"].erase("g"); k["thema"] = nullptr; CHECK(!spiegel::Uebernimm(k, c, b)); CHECK(c.thema == "ozean");
    c = RGBConfig(); CHECK(spiegel::Uebernimm(Kanaele(), c, b)); CHECK(c.thema.empty());

    // Und in der Datei: hin und zurueck, ein kaputter Punkt faellt allein weg.
    {
        const std::wstring p = L"abstimmung.test.json";
        RGBConfig x, y;
        x.edge.abstimmung.Merke(bei, nach); x.Save(p);
        { json d; { std::ifstream f(p); d = json::parse(f); } CHECK(!d.contains("thema")); CHECK(!d["edge"].contains("absenkung")); }
        x.edge.abstimmung.Merke(bei, bei, "ozean"); x.edge.absenkung = 120; x.thema = "ozean"; x.Save(p); y.Load(p);
        CHECK(y.thema == "ozean" && y.edge.abstimmung.thema == "ozean" && y.edge.absenkung == 120);
        CHECK(y.edge.abstimmung.punkte.size() == 2 && y.edge.abstimmung.punkte[1].thema == "ozean" && y.edge.abstimmung.punkte[1].nach[1] == 34);
        y.edge.abstimmung.Vergiss(bei, "ozean");
        CHECK(y.edge.abstimmung.punkte.size() == 1 && y.edge.abstimmung.punkte[0].nach[1] == 3); CHECK(y.keyboard.abstimmung.punkte.empty());
        json d; { std::ifstream f(p); d = json::parse(f); }
        CHECK(!d["keyboard"].contains("abstimmung"));
        d["edge"]["abstimmung"].push_back({1, 2, 3, 4, 5, 256}); d["edge"]["abstimmung"].push_back("x"); d["red"] = 77;
        { std::ofstream f(p); f << d; }
        RGBConfig z; z.Load(p); CHECK(z.edge.abstimmung.punkte.size() == 2); CHECK(z.red == 77);
        DeleteFileW(p.c_str());
    }

    json a = spiegel::Kanal(1, c.aura[1], false);
    CHECK(a["nummer"] == 1); CHECK(a["farbe"] == "#010203"); CHECK(a["zeigen"] == false); CHECK(a["korrektur"]["g"] == 90);
    CHECK(spiegel::Kanal(0, c.aura[0], true)["farbe"].is_null());

    json t = { {"tasten", { { {"spalte", 0}, {"reihe", 1}, {"name", "Esc"}, {"farbe", "#0A0B0C"} },
                            { {"spalte", 1}, {"reihe", 1}, {"name", "F1"}, {"farbe", nullptr} },
                            { {"spalte", 900}, {"reihe", 1}, {"name", "?"}, {"farbe", nullptr} } }} };
    auto l = spiegel::Tasten(t);
    CHECK(l.size() == 2); CHECK(l[0].colorKnown && l[0].g == 0x0B); CHECK(!l[1].colorKnown);
    CHECK(l[0].colorOffset == kblayout::KeyColorOffset(0, 1));
    a = spiegel::TastenSetzen(l);
    // Eine Taste ohne bekannte Farbe wird nicht als Schwarz verschickt.
    CHECK(a["farben"].size() == 1); CHECK(a["farben"]["0,1"] == "#0A0B0C");
    CHECK(spiegel::Tasten(json::object()).empty());
    t["tasten"][1].erase("name"); CHECK(spiegel::Tasten(t).empty());
}

static void Datei() {
    const std::wstring p = L"fenster.test.json";
    DeleteFileW(p.c_str());
    RGBConfig a, b;
    CHECK(!fensterdatei::Lade(b, p));
    a.windowX = 123; a.themeId = 2; a.minimizeToTray = !b.minimizeToTray; a.red = 42;
    CHECK(fensterdatei::Speichere(a, p)); CHECK(fensterdatei::Lade(b, p));
    CHECK(b.windowX == 123); CHECK(b.themeId == 2); CHECK(b.minimizeToTray == a.minimizeToTray);
    // Die Beleuchtung gehoert dem Dienst und steht hier nicht.
    { std::ifstream f(p); const json j = json::parse(f); CHECK(!j.contains("red")); CHECK(!j.contains("lightsOff")); }
    CHECK(b.red != 42);
    CHECK(GetFileAttributesW((p + L".neu").c_str()) == INVALID_FILE_ATTRIBUTES);
    for (const char* kaputt : {"", "{", "[]", "{\"windowX\":7,\"windowY\":\"links\"}"}) {
        { std::ofstream f(p); f << kaputt; }
        RGBConfig c; c.windowX = 5;
        CHECK(!fensterdatei::Lade(c, p)); CHECK(c.windowX == 5);
    }
    DeleteFileW(p.c_str());
    // Ausserhalb von "Programme" liegt alles im eigenen Ordner.
    CHECK(!ablage::Installiert()); CHECK(fensterdatei::Pfad() == ablage::Eigener() + L"\\daten\\fenster.json");
}

static void Ablage() {
    CHECK(ablage::Unter(L"C:\\Program Files\\OneClickRGB", L"C:\\Program Files")); CHECK(ablage::Unter(L"c:\\program files", L"C:\\Program Files"));
    CHECK(!ablage::Unter(L"C:\\Program Files Alt\\x", L"C:\\Program Files")); CHECK(!ablage::Unter(L"D:\\x", L"C:\\Program Files")); CHECK(!ablage::Unter(L"C:\\x", L""));

    // Uebernehmen fuellt nur auf und laesst das Original stehen.
    const std::wstring a = L"von.test", b = L"nach.test";
    const auto lege = [](const std::wstring& p, const char* t) { std::ofstream f(p); f << t; };
    const auto lies = [](const std::wstring& p) { std::ifstream f(p); std::string s; std::getline(f, s); return s; };
    CreateDirectoryW(a.c_str(), nullptr); CreateDirectoryW((a + L"\\profiles").c_str(), nullptr); CreateDirectoryW(b.c_str(), nullptr);
    lege(a + L"\\config.json", "alt"); lege(a + L"\\fenster.json", "alt"); lege(a + L"\\profiles\\x.rgb", "p"); lege(a + L"\\debug.log", "l");
    lege(b + L"\\config.json", "neu");
    ablage::Uebernimm(a, b);
    CHECK(lies(b + L"\\config.json") == "neu"); CHECK(lies(b + L"\\fenster.json") == "alt"); CHECK(lies(b + L"\\profiles\\x.rgb") == "p");
    CHECK(!ablage::Da(b + L"\\debug.log")); CHECK(lies(a + L"\\fenster.json") == "alt");
    for (const auto& o : {a, b}) {
        for (const wchar_t* n : {L"\\config.json", L"\\fenster.json", L"\\debug.log", L"\\profiles\\x.rgb"}) DeleteFileW((o + n).c_str());
        RemoveDirectoryW((o + L"\\profiles").c_str()); RemoveDirectoryW(o.c_str());
    }
}

static void Aufgabe() {
    const std::wstring x = aufgabe::Xml(L"C:\\A & B\\d.exe", L"--x=<1>", L"S-1-5-21-1-2-3-1001");
    auto hat = [&](const wchar_t* s) { return x.find(s) != std::wstring::npos; };
    CHECK(hat(L"<Command>C:\\A &amp; B\\d.exe</Command>")); CHECK(hat(L"<Arguments>--x=&lt;1&gt;</Arguments>"));
    CHECK(hat(L"<WorkingDirectory>C:\\A &amp; B</WorkingDirectory>")); CHECK(hat(L"HighestAvailable")); CHECK(hat(L"PT0S"));
    CHECK(hat(L"<UserId>S-1-5-21-1-2-3-1001</UserId>"));
    CHECK(aufgabe::Xml(L"C:\\d.exe", L"", L"S").find(L"<Arguments>") == std::wstring::npos);
    CHECK(aufgabe::GueltigeSid(aufgabe::EigeneSid()));
    // Weder Systemkonten noch Gruppen noch etwas, das in der Befehlszeile weiterredet.
    for (const wchar_t* s : {L"", L"S-1-5-18", L"S-1-5-32-544", L"S-1-1-0", L"BA", L"S-1-5-21", L"S-1-5-21-1\" /RU SYSTEM", L"x",
                             L"S-1-5-21-1-2-3", L"S-1-5-21-0x1-2-3-1001", L"S-1-5-21-1-2-3-1001 "})
        CHECK(!aufgabe::GueltigeSid(s));
    CHECK(aufgabe::Probe().probe && !aufgabe::Echt().probe);
    CHECK(aufgabe::Probe().name != aufgabe::Echt().name && aufgabe::Probe().pipe != aufgabe::Echt().pipe);
}

static bool Weg(const json& r) { return r["ok"] == false && r["fehler"] == "nicht_erreichbar"; }

static void Kunde() {
    const std::wstring name = L"OneClickRGB_Test_" + std::to_wstring(GetCurrentProcessId());
    std::atomic<int> fragen{0};
    auto antwort = [&](const std::string& s) -> std::string {
        fragen++;
        const json a = json::parse(s, nullptr, false);
        const std::string b = a.is_object() ? a.value("befehl", "") : "";
        if (b == "gross") return json{ {"ok", true}, {"x", std::string(100000, 'y')} }.dump();
        if (b == "langsam") Sleep(1500);
        if (b == "unsinn") return "kein json";
        if (b == "ohne") return "{\"a\":1}";
        return json{ {"ok", true}, {"v", a.value("v", 0)}, {"echo", b} }.dump();
    };
    DienstKunde k(name);
    ULONGLONG t = GetTickCount64();
    CHECK(Weg(k.Frage({ {"befehl", "stand"} }))); CHECK(GetTickCount64() - t < 500);

    Pipe p; CHECK(p.Oeffne(name, antwort));
    json r = k.Frage({ {"befehl", "stand"} });
    CHECK(r["ok"] == true); CHECK(r["v"] == 1); CHECK(r["echo"] == "stand");
    CHECK(k.Frage({ {"befehl", "gross"} })["x"].get<std::string>().size() == 100000);
    CHECK(k.Frage({ {"befehl", "nach_gross"} })["echo"] == "nach_gross");
    CHECK(Weg(k.Frage({ {"befehl", "unsinn"} }))); CHECK(Weg(k.Frage({ {"befehl", "ohne"} })));
    CHECK(k.Frage({ {"befehl", "danach"} })["echo"] == "danach");

    // Der Dienst hat getrennt (Stille, Neustart): die naechste Frage merkt nichts davon.
    p.Schliesse(); CHECK(p.Oeffne(name, antwort));
    CHECK(k.Frage({ {"befehl", "wieder"} })["echo"] == "wieder");

    // Nach der Frist ist Schluss, ohne dass ein Auftrag doppelt ankommt; die
    // verspaetete Antwort landet nicht bei der naechsten Frage.
    int vorher = fragen; t = GetTickCount64();
    CHECK(Weg(k.Frage({ {"befehl", "langsam"} }, 200))); CHECK(GetTickCount64() - t < 900);
    CHECK(k.Frage({ {"befehl", "neu"} })["echo"] == "neu"); CHECK(fragen == vorher + 2);

    std::thread ab([&] { Sleep(200); k.BrichAb(); });
    t = GetTickCount64();
    CHECK(Weg(k.Frage({ {"befehl", "langsam"} }))); CHECK(GetTickCount64() - t < 900);
    ab.join(); vorher = fragen;
    CHECK(Weg(k.Frage({ {"befehl", "stand"} }))); CHECK(fragen == vorher);
    p.Schliesse();
}

static void Erkennung() {
    const json r = json::parse(R"({"funde":[
        {"art":"mainboard","marke":"ASUS","name":"Z790-H","kennung":"0B05:19AF","stand":"gesteuert","anzahl":1,"geraet":"aura","ergebnis":"fehler"},
        {"art":"ram","marke":"G.Skill","name":"F5-6800","kennung":"DDR5","stand":"gesteuert","anzahl":2,"geraet":"ram","ergebnis":"gesendet"},
        {"art":"usb","marke":"Razer","name":"Razer Viper","kennung":"1532:0084","stand":"marke","anzahl":1},
        {"art":"usb","marke":"","name":"","kennung":"0D8C:0134","stand":"offen","anzahl":1}],
        "programme":["OpenRGB"],"nicht_gelesen":["grafikkarte"]})");
    const std::string t = spiegel::ErkennungText(r);
    auto da = [&](const char* s) { return t.find(s) != std::string::npos; };
    CHECK(t.compare(0, 19, "OneClickRGB steuert") == 0);
    CHECK(da("   ASUS Z790-H  \xC2\xB7  Mainboard 0B05:19AF  \xC2\xB7  antwortet nicht\r\n"));
    CHECK(da("   2 x G.Skill F5-6800  \xC2\xB7  Arbeitsspeicher DDR5\r\n"));
    CHECK(da("   Razer Viper  \xC2\xB7")); CHECK(!da("Razer Razer")); CHECK(da("ohne Namen")); CHECK(!da("Windows kann"));
    CHECK(da("   OpenRGB\r\n")); CHECK(da("UNBEKANNT, weil nicht lesbar\r\n   Grafikkarte"));
    bool wirft = false;
    try { spiegel::ErkennungText(json::object()); } catch (const std::exception&) { wirft = true; }
    CHECK(wirft);       // das Fenster faengt es und sagt "unlesbar"
}

int main() {
    Ablage(); Spiegel(); Auswahldatei(); Anwesenheit(); KanaeleUndTasten(); Datei(); Aufgabe(); Kunde(); Erkennung();
    printf(g_rot ? "FEHLER  Fensterteile: %d Pruefungen, %d falsch\n" : "OK      Fensterteile: %d Pruefungen, %d falsch\n", g_n, g_rot);
    return g_rot ? 1 : 0;
}
