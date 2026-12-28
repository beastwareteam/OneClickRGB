// Was der Dienst tut, ohne zu wissen, wer fragt.
//
// Haelt den gewuenschten Lichtstand, wendet ihn an und beantwortet Anfragen.
// Kennt weder Pipe noch Fenster; tests\test_dienst.cpp faehrt ihn gegen
// nachgebaute Geraete. Die Anfragen stehen in docs\Dienst_Schnittstelle.md.
#pragma once
#include "kern/erkennung.h"
#include "kern/geraete.h"

#include <condition_variable>
#include <deque>
#include <functional>
#include <string>
#include <thread>

class Steuerung {
public:
    struct Optionen {
        bool     trocken   = false;  // kein Write an Geraete
        bool     dateien   = true;   // Einstellungen lesen und speichern
        std::wstring ordner;         // dort liegen sie
        std::wstring frueher = RGBConfig::Frueher();   // von hier einmal uebernommen
        unsigned abstandMs = 250;    // Mindestabstand zweier Anwendungen
        size_t   zeilen    = 100;    // so viele Meldungen bleiben abrufbar
        std::string ohne;            // nur im Probelauf: diese Geraete gelten als nicht da, durch Komma getrennt
        std::function<erkennung::Bestand()> lies = erkennung::Lies;   // was im Rechner steckt; Tests geben etwas vor
    };

    explicit Steuerung(Optionen o);
    ~Steuerung();
    Steuerung(const Steuerung&) = delete;
    Steuerung& operator=(const Steuerung&) = delete;

    // Liest die Einstellungen und stellt den gespeicherten Lichtstand her.
    void Start();

    // Eine Anfrage, eine Antwort, beides JSON. Wirft nie.
    std::string Antworte(const std::string& anfrage);

    // Dunkel vor Standby und Abmeldung; danach der alte Stand, auch wenn der "aus" war.
    void Schlafen();
    void Aufgewacht();

    std::function<void()> beiBeenden;  // Befehl "beenden"

private:
    json Fuehre(const json& a);
    json Setzen(const json& a);
    json Stand();
    json Liste();
    json Einstellungen();
    json EinKanal(int n);
    json Kanal(const json& a);
    json Abstimmen(const json& a);
    json TastenLesen(const json& a);
    json TastenSetzen(const json& a);
    json LiesTasten(std::unique_lock<std::mutex>& l);
    json Meldungen(const json& a);
    json Erkennen();
    json WarteUndAntworte(std::unique_lock<std::mutex>& l, unsigned long long gen, bool warten);
    unsigned long long Wuensche();  // Aufrufer haelt m_
    bool Erlaubt();
    void Geaendert();               // Aufrufer haelt m_
    void Sieh(const erkennung::Bestand& b, const std::vector<erkennung::Fund>& funde);   // Aufrufer haelt m_
    void Gefunden(const Anwendebefund& b);   // Aufrufer haelt m_
    void Speichere(std::unique_lock<std::mutex>& l);
    void Notiere(const wchar_t* text);
    std::wstring Datei() const { return opt_.ordner + L"\\config.json"; }
    struct Allein;
    void Schleife();

    Optionen  opt_;
    RGBConfig cfg_;
    Geraete   geraete_;

    std::mutex              m_;      // alles ab hier
    std::condition_variable cv_;
    Lichtstand              stand_;
    Anwendebefund           befund_;
    AsusHardwareConfig      board_;
    erkennung::Anwesend     da_[kTeile];          // im Probelauf bleibt alles unbekannt
    std::vector<kblayout::Key> tasten_;   // zuletzt vom Geraet gelesen
    unsigned long long      wunsch_ = 0, fertig_ = 0, aenderung_ = 0;
    ULONGLONG               zuletzt_ = 0;
    bool                    reset_ = false, schlaeft_ = false, ende_ = false, schmutzig_ = false,
                            anwendet_ = false;
    double                  marken_ = 0;
    ULONGLONG               markenZeit_ = 0;
    std::thread             arbeiter_;

    // Was der Kern zu sagen hatte. Eigene Sperre: er meldet aus jedem Faden.
    std::mutex              zeilenM_;
    std::deque<std::string> zeilen_;
    unsigned long long      zeilenBis_ = 0, zeilenAb_ = 1;
    bool                    zeilenHalten_ = false;   // die Zeilen eines Resets gehoeren zur folgenden Anwendung
};
