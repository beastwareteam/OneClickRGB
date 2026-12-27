#define _CRT_SECURE_NO_WARNINGS
#include "kern/geraete.h"

//=============================================================================
// DEVICE CONTROL - STEELSERIES
//=============================================================================

bool Geraete::SetSteelSeries(uint8_t r, uint8_t g, uint8_t b) {
    if (DryRunSkip(L"SteelSeries")) return false;

    hid_device* dev = nullptr;
    struct hid_device_info* devs = hid_enumerate(Devices::STEELSERIES_VID, Devices::RIVAL_600_PID);
    for (auto* cur = devs; cur; cur = cur->next) {
        if (cur->interface_number == 0) {
            dev = hid_open_path(cur->path);
            break;
        }
    }
    hid_free_enumeration(devs);

    if (!dev) {
        Melde(L"[SteelSeries] Not found");
        return false;
    }

    // Apply color correction for SteelSeries
    uint8_t cr = r, cg = g, cb = b;
    cfg.steelseries.ApplyCorrection(cr, cg, cb);

    for (int i = 0; i < 8; i++) {
        uint8_t pkt[8] = {0x1C, 0x27, 0x00, (uint8_t)(1 << i), cr, cg, cb, 0};
        hid_write(dev, pkt, 7);
        Sleep(10);
    }
    uint8_t save[10] = {0x09};
    hid_write(dev, save, 9);
    hid_close(dev);
    Melde(L"[SteelSeries] Rival 600 set");
    return true;
}

// ---------------------------------------------------------------------------
// Per-zone SteelSeries control (Rival 600, 8 zones from cfg.mouseZones)
// Zone identity/layout comes from the SteelSeries GG DB; see docs/Mouse_Protocol.md.
// Same wire format as SetSteelSeries: per-zone {0x1C,0x27,0x00,zoneBit,r,g,b} + save 0x09.
// ---------------------------------------------------------------------------
hid_device* OpenRival600() {
    hid_device* dev = nullptr;
    struct hid_device_info* devs = hid_enumerate(Devices::STEELSERIES_VID, Devices::RIVAL_600_PID);
    for (auto* cur = devs; cur; cur = cur->next) {
        if (cur->interface_number == 0) { dev = hid_open_path(cur->path); break; }
    }
    hid_free_enumeration(devs);
    return dev;
}

void SSWriteZone(hid_device* dev, uint8_t zoneBit, uint8_t r, uint8_t g, uint8_t b) {
    uint8_t pkt[8] = {0x1C, 0x27, 0x00, zoneBit, r, g, b, 0};
    hid_write(dev, pkt, 7);
    Sleep(10);
}
static void SSSave(hid_device* dev) { uint8_t save[10] = {0x09}; hid_write(dev, save, 9); }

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
