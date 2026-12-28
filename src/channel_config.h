/**
 * Channel Configuration - Per-channel color correction and settings
 *
 * ChannelConfig: lightweight struct, one instance per device zone.
 * Management (Save/Load/enumerate) is handled by RGBConfig in app_config.h.
 */

#pragma once
#include <cmath>
#include <cstdint>
#include <string>
#include "abstimmung.h"

struct ChannelConfig {
    std::string name;
    bool enabled = true;

    // Color correction (0-200, 100 = neutral)
    int red_adjust   = 100;
    int green_adjust = 100;
    int blue_adjust  = 100;

    // Brightness (0-100)
    int brightness = 100;

    // Senkt alles zwischen Null und Voll ab (0-200, 0 = gar nicht): der Anteil x wird
    // zu x hoch (1 + absenkung/100). Volle Anteile bleiben voll, Beimischungen gehen
    // zurueck. 120 nimmt einem Streifen, der Blau tuerkis zeigt, den Gruenstich.
    int absenkung = 0;

    // Per-channel override: this channel ignores the global colour and keeps
    // the colour the user dialled in for it. Set when a slider in the ASUS test
    // dialog is moved, cleared again by "Folgt Global". Default false, so a
    // channel nobody touched follows the global colour exactly as before.
    bool    override_active = false;
    uint8_t override_r = 0, override_g = 34, override_b = 255;

    // Wie der Benutzer dieses Geraet je Farbe und Thema abgestimmt hat.
    Abstimmung abstimmung;

    // Aus der gemeinsamen Farbe die dieses Geraets. Ein Punkt kommt genau so an, wie er
    // eingestellt wurde; fuer jede andere Farbe gilt die dauerhafte Korrektur.
    void Faerbe(uint8_t& r, uint8_t& g, uint8_t& b) const {
        const uint8_t f[3] = { r, g, b };
        const Abstimmung::Punkt* p = enabled ? abstimmung.Gilt(f) : nullptr;
        if (p) { r = p->nach[0]; g = p->nach[1]; b = p->nach[2]; }
        else ApplyCorrection(r, g, b);
    }

    // Apply color correction in-place
    void ApplyCorrection(uint8_t& r, uint8_t& g, uint8_t& b) const {
        if (!enabled) { r = g = b = 0; return; }
        if (absenkung > 0)
            for (uint8_t* w : { &r, &g, &b })
                *w = (uint8_t)(255 * std::pow(*w / 255.0, 1 + absenkung / 100.0) + 0.5);
        int nr = (r * red_adjust   * brightness) / 10000;
        int ng = (g * green_adjust * brightness) / 10000;
        int nb = (b * blue_adjust  * brightness) / 10000;
        r = (nr > 255) ? 255 : (nr < 0 ? 0 : (uint8_t)nr);
        g = (ng > 255) ? 255 : (ng < 0 ? 0 : (uint8_t)ng);
        b = (nb > 255) ? 255 : (nb < 0 ? 0 : (uint8_t)nb);
    }
};

// Which colour a channel actually gets. The *only* place where the precedence
// between the global colour and a per-channel override is decided - every apply
// path (startup, slider, preset, profile load, resume) funnels through here, so
// they cannot drift apart.
//
// The channel correction stays in effect for overridden channels too: the
// dialog's sliders and the apply path must compute the same bytes, otherwise
// closing and reopening the dialog would shift the colour.
//
// ignoreOverride ist der Ausschaltweg, und er hat genau einen Grund:
// "aus" ist keine Farbe, sondern ein Zustand. Ein Kanal mit eigener Farbe
// ignoriert jede globale Farbe - richtig fuer Blau, Rot und Weiss, falsch fuer
// Schwarz. Gemessen an einer echten config.json dieses Rechners: aura[1] und
// aura[2] standen auf override_active mit (0,3,255) und blieben deshalb bei
// JEDEM Ausschalten an, auch beim Blackout vor dem Standby. Der Bediener sah
// zwei leuchtende Kanaele und schloss daraus, der Aus-Knopf sei kaputt.
//
// Der Bypass sitzt hier und nirgendwo sonst, damit diese Funktion die einzige
// Stelle bleibt, an der die Rangfolge entschieden wird.
inline void ResolveChannelColor(const ChannelConfig& c,
                                uint8_t gr, uint8_t gg, uint8_t gb,
                                uint8_t& r, uint8_t& g, uint8_t& b,
                                bool ignoreOverride = false) {
    if (c.override_active && !ignoreOverride) {
        r = c.override_r; g = c.override_g; b = c.override_b;
        c.ApplyCorrection(r, g, b);   // handles !enabled -> 0,0,0
    } else {
        r = gr; g = gg; b = gb;
        c.Faerbe(r, g, b);
    }
}

