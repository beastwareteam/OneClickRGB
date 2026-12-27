// Was der Benutzer fuer ein Geraet je Farbe eingestellt hat.
//
// Leuchtdioden zeigen dieselbe Zahl verschieden: ein Gelbgruen steht auf der einen
// Maus gruen da, ein Blau auf dem Mainboard mit Gruenstich. Wie, weiss nur, wer
// davorsitzt. Deshalb steht hier keine Formel, sondern seine Einstellung als Paar
// "bei dieser gemeinsamen Farbe bekommt das Geraet jene".
//
// Eine eingestellte Farbe kommt genau so an. Aehnliche Farbtoene ziehen mit, je
// unaehnlicher desto weniger, fremde gar nicht: ein Punkt bei Blau sagt nichts ueber Gelb.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

struct Abstimmung {
    struct Punkt { uint8_t von[3], nach[3]; };
    static constexpr size_t kHoechstens = 24;

    std::vector<Punkt> punkte;   // der aelteste zuerst

    // Schwarz ist "aus" und keine Farbe; dafuer gibt es keinen Punkt.
    bool Merke(const uint8_t von[3], const uint8_t nach[3]) {
        if (!(von[0] | von[1] | von[2])) return false;
        Vergiss(von);
        if (punkte.size() >= kHoechstens) punkte.erase(punkte.begin());
        punkte.push_back({ {von[0], von[1], von[2]}, {nach[0], nach[1], nach[2]} });
        return true;
    }

    bool Vergiss(const uint8_t von[3]) {
        for (size_t i = 0; i < punkte.size(); i++)
            if (std::equal(von, von + 3, punkte[i].von)) { punkte.erase(punkte.begin() + i); return true; }
        return false;
    }

    void Wende(uint8_t& r, uint8_t& g, uint8_t& b) const {
        if (!(r | g | b) || punkte.empty()) return;
        const uint8_t f[3] = { r, g, b };
        for (const auto& p : punkte)
            if (std::equal(f, f + 3, p.von)) { r = p.nach[0]; g = p.nach[1]; b = p.nach[2]; return; }

        // Verglichen wird der Farbton bei voller Helligkeit: ein dunkles Blau ist hier
        // dasselbe Blau und bekommt dieselbe Einstellung, nur dunkler.
        const double hell = (std::max)({ r, g, b });
        const double x[3] = { r / hell, g / hell, b / hell };
        double summe[3] = {0, 0, 0}, gewichte = 0, naechster = 9;
        for (const auto& p : punkte) {
            const double ph = (std::max)({ p.von[0], p.von[1], p.von[2] });
            double d2 = 0, y[3];
            for (int i = 0; i < 3; i++) {
                const double v = p.von[i] / ph, n = p.nach[i] / ph;
                d2 += (x[i] - v) * (x[i] - v);
                y[i] = Kurve(x[i], v, n);
            }
            const double d = std::sqrt(d2), dh = (hell - ph) / 255;
            naechster = (std::min)(naechster, d);
            if (d >= kFremd) continue;
            const double w = (kFremd - d) * (kFremd - d) / (d2 + dh * dh / 4 + 1e-6);
            for (int i = 0; i < 3; i++) summe[i] += w * y[i];
            gewichte += w;
        }
        if (gewichte <= 0) return;
        const double wirkt = (std::min)(1.0, (kFremd - naechster) / (kFremd - kAehnlich));
        uint8_t aus[3];
        for (int i = 0; i < 3; i++) {
            const double w = hell * (x[i] + wirkt * (summe[i] / gewichte - x[i]));
            aus[i] = (uint8_t)(std::min)(255.0, (std::max)(0.0, w + 0.5));
        }
        r = aus[0]; g = aus[1]; b = aus[2];
    }

private:
    // Abstand zweier Farbtoene; Blau zu Violett rund 0,5, Blau zu Gruen 1,4.
    static constexpr double kAehnlich = 0.4, kFremd = 1.0;

    // Ein Farbanteil: bei "v" ist "n" eingestellt, was wird aus "x"?
    static double Kurve(double x, double v, double n) {
        if (v <= 0) return x + n * (1 - x);      // fehlte ganz: Zugabe
        if (v >= 1) return x * n;                // voll: der Anteil insgesamt
        // Dazwischen eine Potenz: Null und Voll bleiben stehen, "v" trifft "n".
        const double e = n <= 0 ? 5 : std::log(n) / std::log(v);
        return std::pow(x, (std::min)(5.0, (std::max)(0.2, e)));
    }
};
