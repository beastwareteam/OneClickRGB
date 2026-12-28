// Was der Benutzer fuer ein Geraet eingestellt hat.
//
// Leuchtdioden zeigen dieselbe Zahl verschieden: ein Gelbgruen steht auf der einen
// Maus gruen da, ein Blau auf dem Mainboard mit Gruenstich. Wie, weiss nur, wer
// davorsitzt. Deshalb steht hier keine Formel, sondern seine Einstellung als Paar
// "bei dieser gemeinsamen Farbe bekommt das Geraet jene".
//
// Ein Punkt gilt genau dort, wo er eingestellt wurde: bei dieser Farbe, und wenn er
// ein Thema nennt, nur unter diesem. Was fuer alle Farben gelten soll, steht als
// dauerhafte Korrektur daneben (channel_config.h).
#pragma once
#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

struct Abstimmung {
    struct Punkt { uint8_t von[3], nach[3]; std::string thema; };
    static constexpr size_t kHoechstens = 100;

    std::vector<Punkt> punkte;   // der aelteste zuerst
    std::string thema;           // das jetzige, leer ohne; gehoert zum Lichtstand, nicht zur Einstellung

    // Schwarz ist "aus" und keine Farbe; dafuer gibt es keinen Punkt.
    bool Merke(const uint8_t von[3], const uint8_t nach[3], const std::string& fuer = "") {
        if (!(von[0] | von[1] | von[2])) return false;
        Vergiss(von, fuer);
        if (punkte.size() >= kHoechstens) punkte.erase(punkte.begin());
        punkte.push_back({ {von[0], von[1], von[2]}, {nach[0], nach[1], nach[2]}, fuer });
        return true;
    }

    bool Vergiss(const uint8_t von[3], const std::string& fuer = "") {
        const Punkt* p = Finde(von, fuer);
        if (p) punkte.erase(punkte.begin() + (p - punkte.data()));
        return p != nullptr;
    }

    const Punkt* Finde(const uint8_t von[3], const std::string& fuer) const {
        for (const auto& p : punkte)
            if (p.thema == fuer && std::equal(von, von + 3, p.von)) return &p;
        return nullptr;
    }

    // Was jetzt gilt: die Einstellung des Themas, sonst die der Farbe, sonst keine.
    const Punkt* Gilt(const uint8_t farbe[3]) const {
        const Punkt* p = thema.empty() ? nullptr : Finde(farbe, thema);
        return p ? p : Finde(farbe, "");
    }
};
