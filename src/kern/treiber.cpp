#include "kern/treiber.h"

namespace treiber {

Bild Male(const Zone& z, const Auftrag& a) {
    Farbe f = a.farbe;
    if (z.abstimmung && z.eigeneFarbe)
        ResolveChannelColor(*z.abstimmung, a.farbe.r, a.farbe.g, a.farbe.b, f.r, f.g, f.b, a.aus);
    else if (z.abstimmung)
        z.abstimmung->Faerbe(f.r, f.g, f.b);
    return Bild(z.leds > 0 ? (size_t)z.leds : 1, f);
}

Ergebnis Fahre(Treiber& t, const Auftrag& a) {
    if (!t.Oeffne()) return Ergebnis::Fehler;
    int versucht = 0, angenommen = 0;
    for (Zone z; t.Naechste(z); z = Zone{}) {
        versucht++;
        if (t.Schreibe(z, Male(z, a), a)) angenommen++;
    }
    return t.Schliesse(versucht, angenommen);
}

Hid OeffneUsb(uint16_t vid, uint16_t pid, int seite, int schnittstelle) {
    Hid dev;
    hid_device_info* alle = hid_enumerate(vid, pid);
    for (auto* c = alle; c; c = c->next) {
        if (seite >= 0 && c->usage_page != seite) continue;
        if (schnittstelle >= 0 && c->interface_number != schnittstelle) continue;
        dev.reset(hid_open_path(c->path));
        break;
    }
    hid_free_enumeration(alle);
    return dev;
}

} // namespace treiber
