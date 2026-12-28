// Die einheitliche Struktur: jedes Geraet ist eine Folge von Zonen, und jeder Treiber
// geht dieselben Schritte. Fahre() ist der einzige Ort, der sie aneinanderreiht.
//
//   Auftrag -> Abstimmung je Zone -> Bild (eine Farbe je LED) -> Treiber -> Geraet
//
// Ein Treiber kennt nur sein Protokoll. Farbkorrektur, eigene Kanalfarben, Probelauf und
// Reihenfolge der Geraete liegen ausserhalb, damit ein neuer Treiber sie nicht vergessen kann.
#pragma once
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include "hidapi.h"
#include "channel_config.h"

// Was ein Schreibversuch ergab. Bestaetigt heisst zurueckgelesen und verglichen; wer das
// nicht kann, meldet hoechstens Gesendet.
enum class Ergebnis : uint8_t { Unbekannt, NichtGewaehlt, Bestaetigt, Abweichung, Gesendet, Fehler, Trocken };

namespace treiber {

using Melder = std::function<void(const wchar_t*)>;

struct Farbe { uint8_t r = 0, g = 0, b = 0; };
using Bild = std::vector<Farbe>;     // eine Farbe je LED

struct Auftrag {
    Farbe   farbe;
    uint8_t modus = 0, hell = 0, tempo = 0;   // nur fuer Geraete mit eigenen Effekten
    bool    aus = false;                      // "aus" ist ein Zustand, keine Farbe
};

struct Zone {
    int                  adresse = 0;             // Zonenbit, Kanal, Riegel
    int                  leds = 1;
    const ChannelConfig* abstimmung = nullptr;    // nullptr: Farbe unveraendert
    bool                 eigeneFarbe = false;     // darf der gemeinsamen Farbe widersprechen
};

class Treiber {
public:
    explicit Treiber(Melder m) : melde_(std::move(m)) {}
    virtual ~Treiber() = default;
    Treiber(const Treiber&) = delete;
    Treiber& operator=(const Treiber&) = delete;

    // Oeffnen und vorbereiten. false: nicht da; den Grund meldet der Treiber selbst.
    virtual bool Oeffne() = 0;
    // Die naechste Zone, false am Ende. Einzeln statt als Liste: der Arbeitsspeicher sucht
    // seinen naechsten Riegel erst, wenn der vorige geschrieben ist.
    virtual bool Naechste(Zone& z) = 0;
    // true: das Geraet hat alles angenommen (oder bestaetigt, wenn es ruecklesbar ist).
    virtual bool Schreibe(const Zone& z, const Bild& bild, const Auftrag& a) = 0;
    // Abschliessen, freigeben, melden.
    virtual Ergebnis Schliesse(int versucht, int angenommen) = 0;

protected:
    void Melde(const wchar_t* text) const { if (melde_) melde_(text); }

private:
    Melder melde_;
};

Bild     Male(const Zone& z, const Auftrag& a);
Ergebnis Fahre(Treiber& t, const Auftrag& a);

struct HidZu { void operator()(hid_device* d) const { hid_close(d); } };
using Hid = std::unique_ptr<hid_device, HidZu>;

// Oeffnet den ersten Anschluss, auf den alles passt; -1 heisst beliebig. Geschrieben wird
// nur bei genau passender Kennung, deshalb ist das die eine Stelle dafuer.
Hid OeffneUsb(uint16_t vid, uint16_t pid, int seite, int schnittstelle = -1);

} // namespace treiber
