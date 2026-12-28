#define _CRT_SECURE_NO_WARNINGS
#include "kern/geraete.h"

//=============================================================================
// DEVICE CONTROL - STEELSERIES
//=============================================================================

// Rival 600: acht feste Zonen, je Zone {0x1C,0x27,0x00,Zonenbit,r,g,b}, danach 0x09 zum
// Uebernehmen. Zonen und Anordnung: docs/Mouse_Protocol.md. Kein Ruecklesen moeglich.
hid_device* OpenRival600() {
    return treiber::OeffneUsb(Devices::STEELSERIES_VID, Devices::RIVAL_600_PID, -1, 0).release();
}

void SSWriteZone(hid_device* dev, uint8_t zoneBit, uint8_t r, uint8_t g, uint8_t b) {
    uint8_t pkt[8] = {0x1C, 0x27, 0x00, zoneBit, r, g, b, 0};
    hid_write(dev, pkt, 7);
    Sleep(10);
}
static void SSSave(hid_device* dev) { uint8_t save[10] = {0x09}; hid_write(dev, save, 9); }

namespace {
class Rival600 : public treiber::Treiber {
public:
    Rival600(treiber::Melder m, const ChannelConfig& c) : Treiber(std::move(m)), cfg_(c) {}

    bool Oeffne() override {
        dev_.reset(OpenRival600());
        if (!dev_) Melde(L"[SteelSeries] Not found");
        return dev_ != nullptr;
    }
    bool Naechste(treiber::Zone& z) override {
        if (zone_ >= 8) return false;
        z.adresse = 1 << zone_++;
        z.abstimmung = &cfg_;
        return true;
    }
    bool Schreibe(const treiber::Zone& z, const treiber::Bild& bild, const treiber::Auftrag&) override {
        SSWriteZone(dev_.get(), (uint8_t)z.adresse, bild[0].r, bild[0].g, bild[0].b);
        return true;
    }
    Ergebnis Schliesse(int, int) override {
        SSSave(dev_.get());
        dev_.reset();
        Melde(L"[SteelSeries] Rival 600 set");
        return Ergebnis::Gesendet;
    }

private:
    const ChannelConfig& cfg_;
    treiber::Hid dev_;
    int zone_ = 0;
};
} // namespace

std::unique_ptr<treiber::Treiber> Geraete::MausTreiber() {
    return std::make_unique<Rival600>(melde_, cfg.steelseries);
}

bool Geraete::SetSteelSeries(uint8_t r, uint8_t g, uint8_t b) {
    if (DryRunSkip(L"SteelSeries")) return false;
    auto t = MausTreiber();
    return treiber::Fahre(*t, {{r, g, b}}) == Ergebnis::Gesendet;
}

// Write each mouse zone its own (corrected) colour.
bool Geraete::SetSteelSeriesZones() {
    if (DryRunSkip(L"SteelSeries Zonen")) return false;

    hid_device* dev = OpenRival600();
    if (!dev) { Melde(L"[SteelSeries] Not found"); return false; }
    int n = 0;
    for (const auto& z : cfg.mouseZones) {
        uint8_t cr = z.color.r, cg = z.color.g, cb = z.color.b;
        cfg.steelseries.ApplyCorrection(cr, cg, cb);  // global mouse enable/correction
        if (!z.enabled) { cr = cg = cb = 0; }
        SSWriteZone(dev, (uint8_t)z.hwIndex, cr, cg, cb);
        n++;
    }
    SSSave(dev);
    hid_close(dev);
    wchar_t buf[64]; swprintf(buf, 64, L"[SteelSeries] %d zones set", n); Melde(buf);
    return true;
}

// Identify: blink exactly one mouse zone white<->off for ~durationMs, all others
// off, then restore every zone's real colour. Used to verify the zoneBit ->
// physical-zone mapping against the SteelSeries DB names. Self-contained
// (own hid_init/exit + deviceIoMutex); do not call while holding that mutex.
bool Geraete::IdentifyMouseZone(int idx, int durationMs) {
    if (idx < 0 || idx >= (int)cfg.mouseZones.size()) return false;
    if (DryRunSkip(L"SteelSeries Identify")) return false;
    std::lock_guard<std::mutex> ioLock(io);
    hid_init();
    hid_device* dev = OpenRival600();
    if (!dev) { hid_exit(); Melde(L"[SteelSeries] Identify: device not found"); return false; }

    uint8_t bit = (uint8_t)cfg.mouseZones[idx].hwIndex;
    int elapsed = 0; bool on = true;
    while (elapsed < durationMs) {
        for (const auto& z : cfg.mouseZones) SSWriteZone(dev, (uint8_t)z.hwIndex, 0, 0, 0);
        if (on) SSWriteZone(dev, bit, 255, 255, 255);
        SSSave(dev);
        Sleep(350); elapsed += 350; on = !on;
    }
    // restore real colours
    for (const auto& z : cfg.mouseZones) {
        uint8_t cr = z.color.r, cg = z.color.g, cb = z.color.b;
        cfg.steelseries.ApplyCorrection(cr, cg, cb);
        if (!z.enabled) { cr = cg = cb = 0; }
        SSWriteZone(dev, (uint8_t)z.hwIndex, cr, cg, cb);
    }
    SSSave(dev);
    hid_close(dev);
    hid_exit();
    Melde(L"[SteelSeries] Identify done");
    return true;
}
