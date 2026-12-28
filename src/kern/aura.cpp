#define _CRT_SECURE_NO_WARNINGS
#include "kern/geraete.h"

#include <algorithm>

//=============================================================================
// DEVICE CONTROL - ASUS AURA
// Direct HID control with 65-byte buffer (Report ID 0xEC)
//=============================================================================

#define ASUS_LEDS_PER_PACKET 20
// Only used when the 0xB0 config table gives no usable per-header maximum.
// The real value is read from the table - see ParseAsusConfig().
#define ASUS_ADDRESSABLE_FALLBACK_LEDS 120
// Sanity bound for a per-header LED maximum read out of the config table.
#define ASUS_ADDRESSABLE_SANE_MAX 240
#define AURA_REQUEST_FIRMWARE_VERSION 0x82
#define AURA_REQUEST_CONFIG_TABLE 0xB0

// Fallback channel map - used only when the 0xB0 config table could not be
// parsed (asus.valid == false).
//
// Two contradictory tables used to live here: SetAsusAura drove
// {0,1,2,3,4,0x0B,0x0C} while SetAsusAuraQuick drove {0..7}, so the live
// preview and the actual apply addressed different hardware on the same
// board. This is the set both of them agreed on, with the identity
// index->channel mapping the rest of the code already assumes (see
// ShowAsusTestDialog: "Default: use index as channel") and which matches how
// ParseAsusConfig() numbers the addressable headers.
//
// OPEN (Sanierungsplan 4.3): which channels this board really exposes is
// unverified. Neither tail (0x0B/0x0C nor 5/6/7) was ever confirmed against a
// device, and there is no read-back for Aura direct-mode colours to settle it
// from software. Extend this table from a live scan only - not from a guess.
struct AuraFallbackChannel { int channel; int leds; };
static const AuraFallbackChannel AURA_FALLBACK_CHANNELS[] = {
    {0x00, 60}, {0x01, 120}, {0x02, 120}, {0x03, 60}, {0x04, 60}
};
static const int AURA_FALLBACK_COUNT =
    (int)(sizeof(AURA_FALLBACK_CHANNELS) / sizeof(AURA_FALLBACK_CHANNELS[0]));

// Der Aura-Anschluss, ohne etwas zu senden.
hid_device* SucheAura() {
    return treiber::OeffneUsb(Devices::ASUS_VID, Devices::ASUS_AURA_PID, Devices::ASUS_USAGE_PAGE).release();
}

// Read firmware version from device
bool ReadAsusFirmware(hid_device* dev, char* firmware) {
    uint8_t buf[65];
    memset(buf, 0, sizeof(buf));
    buf[0x00] = 0xEC;
    buf[0x01] = AURA_REQUEST_FIRMWARE_VERSION;

    if (hid_write(dev, buf, 65) < 0) return false;
    if (hid_read_timeout(dev, buf, 65, 1000) < 0) return false;

    if (buf[1] == 0x02) {
        memcpy(firmware, &buf[2], 16);
        firmware[16] = 0;
        return true;
    }
    return false;
}

// Read config table from device
bool ReadAsusConfigTable(hid_device* dev, uint8_t* configTable) {
    uint8_t buf[65];
    memset(buf, 0, sizeof(buf));
    buf[0x00] = 0xEC;
    buf[0x01] = AURA_REQUEST_CONFIG_TABLE;

    if (hid_write(dev, buf, 65) < 0) return false;
    if (hid_read_timeout(dev, buf, 65, 1000) < 0) return false;

    if (buf[1] == 0x30) {
        memcpy(configTable, &buf[4], 60);
        return true;
    }
    return false;
}

// Parse config table to determine channels (like OpenRGB)
void ParseAsusConfig(AsusHardwareConfig& cfg) {
    // From OpenRGB AsusAuraMainboardController:
    // config_table[0x1B] = num_total_mainboard_leds
    // config_table[0x1D] = num_rgb_headers
    // config_table[0x02] = num_addressable_headers

    cfg.numMainboardLEDs = cfg.configTable[0x1B];
    cfg.numRGBHeaders = cfg.configTable[0x1D];
    cfg.numAddressableHeaders = cfg.configTable[0x02];

    if (cfg.numMainboardLEDs < cfg.numRGBHeaders) {
        cfg.numRGBHeaders = 0;
    }

    cfg.numChannels = 0;

    // Mainboard fixed LEDs - uses direct_channel 0x04 (from OpenRGB)
    if (cfg.numMainboardLEDs > 0) {
        cfg.channels[cfg.numChannels].present = true;
        cfg.channels[cfg.numChannels].ledCount = cfg.numMainboardLEDs;
        cfg.channels[cfg.numChannels].addressable = false;
        cfg.channels[cfg.numChannels].directChannel = 0x04;  // Mainboard uses channel 4
        cfg.channels[cfg.numChannels].colorR = 0;
        cfg.channels[cfg.numChannels].colorG = 34;
        cfg.channels[cfg.numChannels].colorB = 255;
        cfg.channels[cfg.numChannels].enabled = true;
        sprintf(cfg.channels[cfg.numChannels].name, "Mainboard (%d LEDs)", cfg.numMainboardLEDs);
        cfg.numChannels++;
    }

    // OpenRGB-like: only onboard zone + addressable headers as direct channels.
    // (Legacy RGB/diagnostic zone scan removed: it caused channel drift and config mismatch.)
    for (int i = 0; i < cfg.numAddressableHeaders && cfg.numChannels < 16; i++) {
        cfg.channels[cfg.numChannels].present = true;

        // Per-header LED maximum, read from the 0xB0 table rather than assumed.
        //
        // This used to be hardcoded to 1 ("one logical LED target"), which made
        // SetAsusChannel emit colour data for the first pixel only - everything
        // further along an attached ARGB strip stayed dark.
        //
        // Layout of the table (derived from a real dump, board AULA3-AR32-0222):
        //   [0x02]            = number of addressable headers
        //   [0x03 + i*6 .. +5]= one 6-byte record per header
        //   record byte +3    = maximum LED count this header drives
        // The dump reads 03 | 01 00 00 78 3C 00 | 01 00 00 78 3C 00 | 01 00 00 78 3C 00,
        // i.e. three identical records, each reporting 0x78 = 120.
        //
        // Reading it keeps boards with a different capacity correct instead of
        // baking one machine's number into the binary. The value is only a
        // ceiling - Aura cannot know the physical strip length, so a shorter
        // strip simply ignores the surplus pixel data.
        int rec     = 0x03 + i * 6;
        int maxLeds = (rec + 3 < 60) ? (int)cfg.configTable[rec + 3] : 0;
        if (maxLeds < 1 || maxLeds > ASUS_ADDRESSABLE_SANE_MAX)
            maxLeds = ASUS_ADDRESSABLE_FALLBACK_LEDS;
        cfg.channels[cfg.numChannels].ledCount = maxLeds;
        cfg.channels[cfg.numChannels].addressable = true;
        cfg.channels[cfg.numChannels].directChannel = i;  // Addressable uses 0, 1, 2...
        cfg.channels[cfg.numChannels].colorR = 0;
        cfg.channels[cfg.numChannels].colorG = 34;
        cfg.channels[cfg.numChannels].colorB = 255;
        cfg.channels[cfg.numChannels].enabled = true;
        sprintf(cfg.channels[cfg.numChannels].name, "Addressable %d (%d LEDs)", i + 1, maxLeds);
        cfg.numChannels++;
    }

    cfg.valid = (cfg.numChannels > 0);
}

// Full hardware scan
bool Geraete::ScanAsusHardware() {
    std::lock_guard<std::mutex> ioLock(io);

    hid_init();

    hid_device* dev = SucheAura();

    if (!dev) {
        hid_exit();
        asus.valid = false;
        return false;
    }

    // Read firmware
    if (!ReadAsusFirmware(dev, asus.firmware)) {
        hid_close(dev);
        hid_exit();
        asus.valid = false;
        return false;
    }

    // Read config table
    if (!ReadAsusConfigTable(dev, asus.configTable)) {
        hid_close(dev);
        hid_exit();
        asus.valid = false;
        return false;
    }

    hid_close(dev);
    hid_exit();

    // Parse configuration
    ParseAsusConfig(asus);

    return asus.valid;
}

// Save hardware config to file
void Geraete::SaveAsusHardwareConfig() {
    if (ablage.empty()) return;
    FILE* f = _wfopen((ablage + L"\\asus_hw_config.bin").c_str(), L"wb");
    if (f) {
        fwrite(&asus, sizeof(asus), 1, f);
        fclose(f);
    }
}

// Load hardware config from file
bool Geraete::LoadAsusHardwareConfig() {
    if (ablage.empty()) return false;
    FILE* f = _wfopen((ablage + L"\\asus_hw_config.bin").c_str(), L"rb");
    if (!f) return false;
    const size_t read = fread(&asus, sizeof(asus), 1, f);
    fclose(f);
    if (read != 1) return false;
    // Re-derive the channel list from the cached raw 0xB0 table instead
    // of trusting the parsed channels in the file. The cache stores the
    // *result* of ParseAsusConfig, so any later change to how channels
    // or LED counts are derived would otherwise stay masked behind a
    // stale file until the hardware itself changed.
    ParseAsusConfig(asus);
    return asus.valid;
}

// Check if hardware config has changed
bool Geraete::HasAsusHardwareChanged() {
    AsusHardwareConfig current;

    std::lock_guard<std::mutex> ioLock(io);

    hid_init();
    hid_device* dev = SucheAura();

    if (!dev) {
        hid_exit();
        return !asus.valid;  // Changed if we had valid config but no device now
    }

    ReadAsusFirmware(dev, current.firmware);
    ReadAsusConfigTable(dev, current.configTable);
    hid_close(dev);
    hid_exit();

    // Compare firmware and config table
    if (strcmp(asus.firmware, current.firmware) != 0) return true;
    if (memcmp(asus.configTable, current.configTable, 60) != 0) return true;

    return false;
}

// Initialize ASUS hardware on startup
void Geraete::InitAsusHardware() {
    bool needScan = true;

    // Try to load saved config
    if (LoadAsusHardwareConfig()) {
        // Check if hardware changed
        if (!HasAsusHardwareChanged()) {
            needScan = false;  // Config still valid
        }
    }

    if (needScan) {
        if (ScanAsusHardware()) {
            SaveAsusHardwareConfig();
        }
    }
}

hid_device* OpenAsusAura() {
    hid_device* dev = SucheAura();

    // SetGen1() - Required initialization before Direct Mode (from OpenRGB)
    if (dev) {
        uint8_t buf[65];
        memset(buf, 0, sizeof(buf));
        buf[0x00] = 0xEC;
        buf[0x01] = 0x52;
        buf[0x02] = 0x53;
        buf[0x03] = 0x00;
        buf[0x04] = 0x01;
        hid_write(dev, buf, 65);
        Sleep(5);
    }

    return dev;
}

namespace {
class Aura : public treiber::Treiber {
public:
    Aura(treiber::Melder m, const RGBConfig& cfg, const AsusHardwareConfig& board, int nurKanal)
        : Treiber(std::move(m)) {
        auto nimm = [&](int i, int kanal, int leds) {
            zonen_.push_back({kanal, leds, &cfg.aura[i], /*eigeneFarbe*/ true});
        };
        if (nurKanal >= 0) {
            // Unbekannter Kanal: Nummer gleich Anschluss.
            const bool bekannt = board.valid && nurKanal < board.numChannels;
            nimm(nurKanal, bekannt ? board.channels[nurKanal].directChannel : nurKanal,
                 bekannt ? board.channels[nurKanal].ledCount : 120);
            return;
        }
        const int n = !board.valid ? AURA_FALLBACK_COUNT
                    : board.numChannels > AURA_CONFIG_CHANNELS ? AURA_CONFIG_CHANNELS : board.numChannels;
        for (int i = 0; i < n; i++) {
            if (!cfg.aura[i].enabled) continue;
            if (board.valid) nimm(i, board.channels[i].directChannel, board.channels[i].ledCount);
            else             nimm(i, AURA_FALLBACK_CHANNELS[i].channel, AURA_FALLBACK_CHANNELS[i].leds);
        }
    }

    bool Oeffne() override {
        dev_.reset(OpenAsusAura());
        if (!dev_) Melde(L"[ASUS Aura] Not found");
        return dev_ != nullptr;
    }
    bool Naechste(treiber::Zone& z) override {
        if (naechste_ >= zonen_.size()) return false;
        z = zonen_[naechste_++];
        return true;
    }
    // Returns true only if every packet of the channel was accepted by the driver.
    // That is an *acknowledged send*, not a verified colour: Aura has no GET
    // command, so nothing here can prove what the LEDs are actually showing.
    bool Schreibe(const treiber::Zone& z, const treiber::Bild& bild, const treiber::Auftrag&) override {
        const int leds = (int)bild.size();
        bool allAcked = true;
        for (int offset = 0; offset < leds; offset += ASUS_LEDS_PER_PACKET) {
            const int count = std::min(ASUS_LEDS_PER_PACKET, leds - offset);
            const bool last = offset + count >= leds;

            uint8_t buf[65] = {0};
            buf[0x00] = 0xEC;  // Report ID
            buf[0x01] = 0x40;  // Direct mode
            buf[0x02] = (uint8_t)((last ? 0x80 : 0x00) | z.adresse);
            buf[0x03] = (uint8_t)offset;
            buf[0x04] = (uint8_t)count;
            for (int i = 0; i < count; i++) {
                buf[0x05 + i*3 + 0] = bild[offset + i].r;
                buf[0x05 + i*3 + 1] = bild[offset + i].g;
                buf[0x05 + i*3 + 2] = bild[offset + i].b;
            }
            if (hid_write(dev_.get(), buf, 65) < 0) allAcked = false;
            Sleep(2);
        }
        return allAcked;
    }
    Ergebnis Schliesse(int versucht, int angenommen) override {
        dev_.reset();
        // Aura has no GET command (see the note at AURA_FALLBACK_CHANNELS), so the
        // strongest true statement is "the driver took the packets". CLAUDE.md
        // rule 1 forbids calling that "set".
        wchar_t buf[128];
        swprintf(buf, 128, L"[ASUS Aura] %d/%d Kan\u00E4le geschrieben (ohne Read-back - nicht verifiziert)",
                 angenommen, versucht);
        Melde(buf);
        // "Every channel I tried was acked." All channels switched off means
        // versucht == 0 -> nothing was tried, so there is nothing to report as
        // failed; the 0/0 in the status line says so plainly.
        return angenommen == versucht ? Ergebnis::Gesendet : Ergebnis::Fehler;
    }

private:
    std::vector<treiber::Zone> zonen_;
    size_t       naechste_ = 0;
    treiber::Hid dev_;
};
} // namespace

std::unique_ptr<treiber::Treiber> Geraete::AuraTreiber(bool melden, int nurKanal) {
    return std::make_unique<Aura>(melden ? melde_ : Meldung(), cfg, asus, nurKanal);
}

// ignoreOverride ist der Ausschaltweg (siehe ResolveChannelColor).
bool Geraete::SetAsusAura(uint8_t r, uint8_t g, uint8_t b, bool ignoreOverride) {
    if (DryRunSkip(L"ASUS Aura")) return false;
    auto t = AuraTreiber(true, -1);
    return treiber::Fahre(*t, {{r, g, b}, 0, 0, 0, ignoreOverride}) == Ergebnis::Gesendet;
}

// Quick update for live preview (single call, no status messages)
void Geraete::SetAsusAuraQuick(uint8_t r, uint8_t g, uint8_t b) {
    if (DryRunSkip(L"ASUS Aura (Vorschau)")) return;

    std::lock_guard<std::mutex> ioLock(io);
    hid_init();
    auto t = AuraTreiber(false, -1);
    treiber::Fahre(*t, {{r, g, b}});
    hid_exit();
}

// Test a single ASUS channel with a specific color
// 'channel' is the UI index (0, 1, 2...), we map it to the actual direct_channel
bool Geraete::TestAsusChannel(int channel, uint8_t r, uint8_t g, uint8_t b) {
    // The caller has already written the value to the settings by the time we get
    // here, so --dry-run suppresses the HID write only - the setting itself is
    // still stored.
    if (DryRunSkip(L"ASUS Aura (Testmen\u00FC)")) return false;

    std::lock_guard<std::mutex> ioLock(io);
    if (channel < 0 || channel >= AURA_CONFIG_CHANNELS) return false;

    hid_init();
    auto t = AuraTreiber(false, channel);
    const Ergebnis e = treiber::Fahre(*t, {{r, g, b}});
    hid_exit();
    return e == Ergebnis::Gesendet;
}
