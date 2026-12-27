// Was der Dienst tut, ohne zu wissen, wer fragt.
//
// Haelt den gewuenschten Lichtstand, wendet ihn an und beantwortet Anfragen.
// Kennt weder Pipe noch Fenster; tests\test_dienst.cpp faehrt ihn gegen
// nachgebaute Geraete. Die Anfragen stehen in docs\Dienst_Schnittstelle.md.
#pragma once
#include "kern/geraete.h"

#include <condition_variable>
#include <functional>
#include <string>
#include <thread>

class Steuerung {
public:
    struct Optionen {
        bool     trocken   = false;  // kein Write an Geraete
        bool     dateien   = true;   // Einstellungen lesen und speichern
        unsigned abstandMs = 250;    // Mindestabstand zweier Anwendungen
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
    json WarteUndAntworte(std::unique_lock<std::mutex>& l, unsigned long long gen, bool warten);
    unsigned long long Wuensche();  // Aufrufer haelt m_
    bool Erlaubt();
    void Schleife();

    Optionen  opt_;
    RGBConfig cfg_;
    Geraete   geraete_;

    std::mutex              m_;      // alles ab hier
    std::condition_variable cv_;
    Lichtstand              stand_;
    Anwendebefund           befund_;
    unsigned long long      wunsch_ = 0, fertig_ = 0;
    ULONGLONG               zuletzt_ = 0;
    bool                    reset_ = false, schlaeft_ = false, ende_ = false, schmutzig_ = false,
                            anwendet_ = false;
    double                  marken_ = 0;
    ULONGLONG               markenZeit_ = 0;
    std::thread             arbeiter_;
};
