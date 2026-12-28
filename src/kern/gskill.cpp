#define _CRT_SECURE_NO_WARNINGS
#include "kern/smbus.h"

//=============================================================================
// DEVICE CONTROL - G.SKILL RAM
//
// ENE-Lichtchip je Riegel an 0x70..0x77. Der Name in 0x1000 sagt, ob es einer ist,
// 0x1C02 die Zahl der Leuchtdioden. Farben ab 0x8100 in der Folge Rot, Blau, Gruen;
// 0x80A0 uebernimmt sie.
//=============================================================================

namespace {
class GSkill : public treiber::Treiber {
public:
    GSkill(treiber::Melder m, const RGBConfig& cfg, bool fremd) : Treiber(std::move(m)), cfg_(cfg), fremd_(fremd) {}

    bool Oeffne() override {
        // Schon die Frage nach dem Namen schreibt auf den SMBus. Bei fremden Riegeln
        // koennte an diesen Adressen etwas anderes antworten.
        if (fremd_) {
            Melde(L"[G.Skill] Kein G.Skill-DDR5 verbaut, SMBus bleibt unber\u00FChrt");
            return false;
        }
        const wchar_t* grund = bus_.Oeffne();
        if (grund && *grund) Melde((std::wstring(L"[G.Skill] ") + grund).c_str());
        return !grund;
    }
    bool Naechste(treiber::Zone& z) override {
        while (adresse_ <= 0x77) {
            const uint8_t adr = adresse_++;
            if (bus_.Byte(adr) < 0) continue;

            char name[17] = {0};
            for (int i = 0; i < 16; i++) name[i] = (char)Lies(adr, (uint16_t)(0x1000 + i));
            if (!strstr(name, "AUDA") && !strstr(name, "DIMM") && !strstr(name, "Trident")) continue;

            const int leds = Lies(adr, 0x1C02);
            z.adresse = adr;
            z.leds = leds == 0 || leds > 20 ? 8 : leds;
            z.abstimmung = riegel_ < 4 ? &cfg_.ram[riegel_] : nullptr;
            riegel_++;
            return true;
        }
        return false;
    }
    bool Schreibe(const treiber::Zone& z, const treiber::Bild& bild, const treiber::Auftrag&) override {
        const uint8_t adr = (uint8_t)z.adresse;
        Setze(adr, 0x8020, 0x01); Sleep(5);
        for (size_t i = 0; i < bild.size(); i++) {
            const uint16_t reg = (uint16_t)(0x8100 + i * 3);
            Setze(adr, reg + 0, bild[i].r);
            Setze(adr, reg + 1, bild[i].b);  // ENE uses RBG
            Setze(adr, reg + 2, bild[i].g);
        }
        Sleep(5);
        Setze(adr, 0x80A0, 0x01);
        return true;
    }
    Ergebnis Schliesse(int, int angenommen) override {
        bus_.Schliesse();
        if (angenommen == 0) {
            Melde(L"[G.Skill] No RAM modules found on SMBus");
            return Ergebnis::Fehler;
        }
        wchar_t buf[64];
        swprintf(buf, 64, L"[G.Skill] %d module(s) set", angenommen);
        Melde(buf);
        return Ergebnis::Gesendet;
    }

private:
    static uint16_t Gedreht(uint16_t reg) { return (uint16_t)((reg << 8) | (reg >> 8)); }
    void Setze(uint8_t adr, uint16_t reg, uint8_t wert) {
        bus_.SchreibeWort(adr, 0x00, Gedreht(reg)); Sleep(1);
        bus_.Schreibe(adr, 0x01, wert); Sleep(1);
    }
    uint8_t Lies(uint8_t adr, uint16_t reg) {
        bus_.SchreibeWort(adr, 0x00, Gedreht(reg)); Sleep(1);
        return bus_.Lies(adr, 0x81);
    }

    const RGBConfig& cfg_;
    const bool       fremd_;
    Smbus   bus_;
    uint8_t adresse_ = 0x70;
    int     riegel_ = 0;
};
} // namespace

std::unique_ptr<treiber::Treiber> Geraete::RamTreiber() {
    return std::make_unique<GSkill>(melde_, cfg, ramFremd);
}

bool Geraete::SetGSkillRAM(uint8_t r, uint8_t g, uint8_t b) {
    return Schreibe(teile[4], {{r, g, b}}) == Ergebnis::Gesendet;
}
