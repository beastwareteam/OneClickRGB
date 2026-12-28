#define _CRT_SECURE_NO_WARNINGS
#include "kern/geraete.h"

//=============================================================================
// DEVICE CONTROL - EVISION KEYBOARD
//=============================================================================

int EVisionQuery(hid_device* dev, uint8_t cmd, uint16_t offset, const uint8_t* idata, uint8_t size, uint8_t* odata) {
    uint8_t buffer[EVISION_V2_PACKET_SIZE];
    memset(buffer, 0, sizeof(buffer));
    buffer[0] = EVISION_V2_REPORT_ID;
    buffer[3] = cmd; buffer[4] = size;
    buffer[5] = offset & 0xff; buffer[6] = (offset >> 8) & 0xff;
    if (idata && size > 0) memcpy(buffer + 8, idata, size);
    uint16_t chksum = 0;
    for (int i = 3; i < EVISION_V2_PACKET_SIZE; i++) chksum += buffer[i];
    buffer[1] = chksum & 0xff; buffer[2] = (chksum >> 8) & 0xff;
    if (hid_write(dev, buffer, sizeof(buffer)) < 0) return -1;
    int bytes_read, retries = 10;
    do { bytes_read = hid_read_timeout(dev, buffer, sizeof(buffer), 100); retries--; }
    while (bytes_read > 0 && buffer[0] != EVISION_V2_REPORT_ID && retries > 0);
    if (bytes_read != sizeof(buffer)) return -2;
    if (buffer[7] != 0) return -buffer[7];
    // Nie mehr, als der Aufrufer bestellt hat, egal was das Geraet als Laenge nennt.
    if (odata && buffer[4] > 0) memcpy(odata, buffer + 8, buffer[4] < size ? buffer[4] : size);
    return buffer[4];
}

// Wer nicht weiss, was im Speicher steht, schreibt nicht hinein. Bis v4.2.1 wurde nach
// einer verlorenen Antwort trotzdem geschrieben: mit Nullen in den acht unbekannten Bytes
// hinter dem Tastenblock, oder in Profil 0, obwohl ein anderes aktiv war.
bool LiesSicher(hid_device* dev, uint16_t offset, uint8_t* out, uint8_t size) {
    for (int versuch = 0; versuch < 3; versuch++) {
        if (versuch) Sleep(20);
        if (EVisionQuery(dev, 0x05, offset, nullptr, size, out) == size) return true;
    }
    return false;
}
bool LiesProfil(hid_device* dev, uint8_t& profil) {
    profil = 0;
    if (!LiesSicher(dev, 0x00, &profil, 1)) return false;
    if (profil > 2) profil = 0;
    return true;
}

// ---------------------------------------------------------------------------
// EVision Edge LED helper – enumerates the HID device and logs the path
// ---------------------------------------------------------------------------
hid_device* OpenEVisionEdgeDev(char* pathOut, int pathMax) {
    // Try primary usage page 0xFF1C, then optional fallback 0xFF00
    const uint16_t tryPages[] = {
        Devices::EVISION_USAGE_PAGE, // 0xFF1C
        0xFF00,                      // fallback for some firmware variants
    };
    for (uint16_t page : tryPages) {
        struct hid_device_info* devs = hid_enumerate(
            Devices::EVISION_VID, Devices::EVISION_PID);
        for (auto* cur = devs; cur; cur = cur->next) {
            if (cur->usage_page == page) {
                hid_device* d = hid_open_path(cur->path);
                if (d) {
                    if (pathOut && pathMax > 0)
                        snprintf(pathOut, pathMax, "%s", cur->path);
                    hid_free_enumeration(devs);
                    return d;
                }
            }
        }
        hid_free_enumeration(devs);
    }
    return nullptr;
}

// Opens the RGB collection, reads the 10-byte edge payload of the ACTIVE
// profile, closes again. Read-only (command 0x05), therefore usable under
// --dry-run: it is how a probe records the state it is about to disturb.
// Returns false if the device could not be opened or did not answer.
bool ReadEVisionEdgePayload(uint8_t out[10], uint8_t* profileOut, uint16_t* offsetOut) {
    if (out) memset(out, 0, 10);
    if (profileOut) *profileOut = 0;
    if (offsetOut)  *offsetOut  = 0;

    hid_device* dev = OpenEVisionEdgeDev(nullptr, 0);
    if (!dev) return false;

    EVisionQuery(dev, 0x01, 0, nullptr, 0, nullptr);
    Sleep(20);
    uint8_t profile = 0;
    const bool da = LiesProfil(dev, profile);
    uint16_t off = (uint16_t)(profile * 0x40 + 0x1E);

    // Read twice and require both to agree. This value gets written back into
    // flash at the end of a probe, so a single bad read does not just spoil a
    // report - it corrupts the state the probe promised to preserve. That is
    // not theory: a snapshot taken while a second process used the same
    // collection came back as all zeros, "successfully", and was then restored.
    // Two identical reads are cheap; an unnoticed garbage restore is not.
    uint8_t buf[10] = {0}, buf2[10] = {0};
    int rr  = EVisionQuery(dev, 0x05, off, nullptr, 10, buf);
    Sleep(5);
    int rr2 = EVisionQuery(dev, 0x05, off, nullptr, 10, buf2);
    EVisionQuery(dev, 0x02, 0, nullptr, 0, nullptr);
    hid_close(dev);

    if (profileOut) *profileOut = profile;
    if (offsetOut)  *offsetOut  = off;
    if (!da || rr < 0 || rr2 < 0) return false;
    if (memcmp(buf, buf2, 10) != 0) {
        LogDebug("[EVision] Edge snapshot unstable - two reads differ, refusing to "
                 "treat it as a restore point");
        return false;
    }
    if (out) memcpy(out, buf, 10);
    return true;
}

// Writes a 10-byte payload back to the edge slot of the ACTIVE profile and
// verifies it by read-back. Only ever called with a snapshot that
// ReadEVisionEdgePayload took earlier, so a probe can put the strip back the way
// it found it instead of leaving it parked on the last swept byte. Same offset,
// same 10 bytes, same production semantics - no new byte range (CLAUDE.md rule 2).
bool Geraete::RestoreEVisionEdgePayload(const uint8_t in[10]) {
    if (!in) return false;
    if (DryRunSkip(L"EVision Edge Restore")) return false;

    hid_device* dev = OpenEVisionEdgeDev(nullptr, 0);
    if (!dev) return false;

    EVisionQuery(dev, 0x01, 0, nullptr, 0, nullptr);
    Sleep(20);
    uint8_t profile = 0;
    const bool da = LiesProfil(dev, profile);
    uint16_t off = (uint16_t)(profile * 0x40 + 0x1E);

    if (da) EVisionQuery(dev, 0x06, off, in, 10, nullptr);
    Sleep(10);
    uint8_t back[10] = {0};
    int rr = EVisionQuery(dev, 0x05, off, nullptr, 10, back);
    EVisionQuery(dev, 0x02, 0, nullptr, 0, nullptr);
    hid_close(dev);

    return da && rr >= 0 && memcmp(back, in, 10) == 0;
}

// ---------------------------------------------------------------------------
// The keyboard-block counterparts of the two edge helpers above: read the
// 18-byte block at profile_base+0x01, and put it back afterwards.
//
// The keyboard sweep needs exactly what the edge sweep needed. --kbmode-sweep
// walks 21 mode bytes and used to have no rollback at all, so it left the
// keyboard parked on whatever came last - 0x14, a value that is not even in
// KB_MODE_TABLE. The edge path has restored since it was written; this closes
// the same hole on the keyboard side before the sweep is run for the first time.
//
// Range: the same 18 bytes SetEVisionKeyboard itself reads and writes, so a
// restore touches nothing the production path does not already touch
// (CLAUDE.md rule 2). OpenEVisionEdgeDev despite the name - this device exposes
// only one vendor collection (docs/Keyboard_Protocol.md section 1), and the
// keyboard block and the edge payload live in the same config memory behind it.
// ---------------------------------------------------------------------------
bool ReadEVisionKeyboardPayload(uint8_t out[18], uint8_t* profileOut, uint16_t* offsetOut) {
    if (out) memset(out, 0, 18);
    if (profileOut) *profileOut = 0;
    if (offsetOut)  *offsetOut  = 0;

    hid_device* dev = OpenEVisionEdgeDev(nullptr, 0);
    if (!dev) return false;

    EVisionQuery(dev, 0x01, 0, nullptr, 0, nullptr);
    Sleep(20);
    uint8_t profile = 0;
    const bool da = LiesProfil(dev, profile);
    uint16_t off = (uint16_t)(profile * 0x40 + 0x01);

    // Two agreeing reads before this counts as a restore point - see the same
    // guard in ReadEVisionEdgePayload. This is the exact block that was read as
    // 18 zero bytes under process contention and then written back, which put
    // mode 0, brightness 0 and commit 0 into the active profile and turned the
    // keyboard off with a report full of "verified".
    uint8_t buf[18] = {0}, buf2[18] = {0};
    int rr  = EVisionQuery(dev, 0x05, off, nullptr, 18, buf);
    Sleep(5);
    int rr2 = EVisionQuery(dev, 0x05, off, nullptr, 18, buf2);
    EVisionQuery(dev, 0x02, 0, nullptr, 0, nullptr);
    hid_close(dev);

    if (profileOut) *profileOut = profile;
    if (offsetOut)  *offsetOut  = off;
    if (!da || rr < 0 || rr2 < 0) return false;
    if (memcmp(buf, buf2, 18) != 0) {
        LogDebug("[EVision] Keyboard snapshot unstable - two reads differ, refusing to "
                 "treat it as a restore point");
        return false;
    }
    if (out) memcpy(out, buf, 18);
    return true;
}

bool Geraete::RestoreEVisionKeyboardPayload(const uint8_t in[18]) {
    if (!in) return false;
    if (DryRunSkip(L"EVision Keyboard Restore")) return false;

    hid_device* dev = OpenEVisionEdgeDev(nullptr, 0);
    if (!dev) return false;

    EVisionQuery(dev, 0x01, 0, nullptr, 0, nullptr);
    Sleep(20);
    uint8_t profile = 0;
    const bool da = LiesProfil(dev, profile);
    uint16_t off = (uint16_t)(profile * 0x40 + 0x01);

    if (da) EVisionQuery(dev, 0x06, off, in, 18, nullptr);
    Sleep(10);
    uint8_t back[18] = {0};
    int rr = EVisionQuery(dev, 0x05, off, nullptr, 18, back);
    EVisionQuery(dev, 0x02, 0, nullptr, 0, nullptr);
    hid_close(dev);

    return da && rr >= 0 && memcmp(back, in, 18) == 0;
}

// ---------------------------------------------------------------------------
// Generic config-memory access: read a byte range, write a byte range.
//
// Pulled out of the --kbdump branch, where the read loop used to sit inline
// with a hardcoded 0x000..0x3FF window. That window is the reason the per-key
// colour table has never been seen whole: going by the matrix size it ends at
// 0x43A, i.e. 58 bytes past where the dump stopped looking. A dump that cannot
// be pointed at an address cannot answer a question about that address.
//
// Both work in 16-byte chunks, which is what EVisionQuery's size byte carries,
// and both take an already-open device inside an already-open configure session
// (0x01 ... 0x02) so a caller can bracket several operations in one session
// instead of opening one per chunk.
//
// ReadEVisionConfig is pure reads (command 0x05) and therefore safe under
// --dry-run: recording the state a probe is about to disturb is not a write.
// Returns the number of bytes actually read; a chunk the device refuses stops
// the read there, so the caller learns the real extent of the memory instead of
// getting a zero-filled tail that looks like data.
// ---------------------------------------------------------------------------
int ReadEVisionConfig(hid_device* dev, uint16_t lo, uint16_t hi, uint8_t* out,
                             int* lastResOut) {
    if (lastResOut) *lastResOut = 0;
    if (!dev || !out || hi < lo) return 0;

    const int total = (int)hi - (int)lo + 1;
    int done = 0;
    while (done < total) {
        const int want = (total - done) > 16 ? 16 : (total - done);
        uint8_t buf[16] = {0};
        const int rr = EVisionQuery(dev, 0x05, (uint16_t)(lo + done), nullptr,
                                    (uint8_t)want, buf);
        if (lastResOut) *lastResOut = rr;
        if (rr < 0) break;
        memcpy(out + done, buf, want);
        done += want;
    }
    return done;
}

// Writes a byte range and verifies it by reading the same range back. Returns
// true only when every byte matches - CLAUDE.md rule 1: the caller may report
// success for exactly what came back, never for what it sent.
//
// Callers are responsible for staying inside a range docs/Keyboard_Protocol.md
// documents (rule 2); this helper deliberately does no range policy of its own,
// because the one place that would be enforced is the one place a future caller
// would forget to update. The per-key paths above it each state their bounds.
bool WriteEVisionConfigVerified(hid_device* dev, uint16_t lo, const uint8_t* data,
                                       int len, int* firstBadOffsetOut) {
    if (firstBadOffsetOut) *firstBadOffsetOut = -1;
    if (!dev || !data || len <= 0) return false;

    int done = 0;
    while (done < len) {
        const int want = (len - done) > 16 ? 16 : (len - done);
        const int wr = EVisionQuery(dev, 0x06, (uint16_t)(lo + done), data + done,
                                    (uint8_t)want, nullptr);
        if (wr < 0) {
            if (firstBadOffsetOut) *firstBadOffsetOut = (int)lo + done;
            return false;
        }
        done += want;
        Sleep(5);
    }

    std::vector<uint8_t> back((size_t)len, 0);
    const int got = ReadEVisionConfig(dev, lo, (uint16_t)(lo + len - 1), back.data());
    if (got != len) {
        if (firstBadOffsetOut) *firstBadOffsetOut = (int)lo + got;
        return false;
    }
    for (int i = 0; i < len; i++) {
        if (back[(size_t)i] != data[i]) {
            if (firstBadOffsetOut) *firstBadOffsetOut = (int)lo + i;
            return false;
        }
    }
    return true;
}

// ---------------------------------------------------------------------------
// The key layout, read from the device.
//
// The remap table at 0xC0 says which key sits at which matrix position, so the
// layout is a measurement rather than a picture of a keyboard someone assumed
// this is. A device that does not answer produces an empty layout, and every
// caller has to handle that - showing a plausible default grid instead would
// mean the UI offers keys nobody has confirmed exist.
//
// `dev` must be open and inside a configure session (0x01 ... 0x02). Read-only.
// `colorsCompleteOut` reports whether the colour table could be read over its
// full assumed extent; it is false whenever the device stops answering early,
// which is itself the open question about where that table ends.
// ---------------------------------------------------------------------------
// `probeColorTable` decides whether the 0x2C0 region is read at all. The probes
// want the byte count (how far the device answers is part of what they report);
// the editor does not, because it does not paint those bytes - see
// kblayout::SeedKeyColors for why.
std::vector<kblayout::Key> ReadKeyLayout(hid_device* dev,
                                                bool* colorsCompleteOut,
                                                int* colorBytesReadOut,
                                                bool probeColorTable) {
    if (colorsCompleteOut) *colorsCompleteOut = false;
    if (colorBytesReadOut) *colorBytesReadOut = 0;

    std::vector<kblayout::Key> keys;
    if (!dev) return keys;

    const int remapLen = (int)kblayout::REMAP_END - (int)kblayout::REMAP_BASE;
    std::vector<uint8_t> remap((size_t)remapLen, 0);
    const int gotRemap = ReadEVisionConfig(dev, kblayout::REMAP_BASE,
                                           (uint16_t)(kblayout::REMAP_END - 1), remap.data());
    if (gotRemap <= 0) return keys;
    keys = kblayout::BuildLayout(remap.data(), (size_t)gotRemap);

    if (probeColorTable) {
        const int colLen = (int)kblayout::KEYCOLOR_REGION_END - (int)kblayout::KEYCOLOR_BASE;
        std::vector<uint8_t> cols((size_t)colLen, 0);
        const int gotCols = ReadEVisionConfig(dev, kblayout::KEYCOLOR_BASE,
                                              (uint16_t)(kblayout::KEYCOLOR_REGION_END - 1),
                                              cols.data());
        if (colorsCompleteOut) *colorsCompleteOut = (gotCols == colLen);
        if (colorBytesReadOut) *colorBytesReadOut = gotCols;
    }
    return keys;
}

// Finds the key a colour-table offset is predicted to belong to. "Predicted",
// not "belongs to": the mapping slot -> key is the [MED] inference the
// --keyidentify probe exists to confirm or break.
const kblayout::Key* PredictKeyForColorOffset(const std::vector<kblayout::Key>& keys,
                                                     uint16_t off) {
    for (const kblayout::Key& k : keys)
        if (k.colorOffset == off) return &k;
    return nullptr;
}

// Self-contained wrappers: open, one configure session, close. Used by the
// per-key probes and by the layout dialog, none of which want to hold a session
// open across a modal dialog or a user's thinking time.

// Reads a range twice and hands back only the prefix both reads agreed on. Two
// separate guards in one function, and both earn their place:
//
//  * Two agreeing reads - the same discipline ReadEVisionEdgePayload and
//    ReadEVisionKeyboardPayload carry. This value gets written back into flash
//    at the end of a probe, so a single bad read does not merely spoil a report,
//    it destroys the state the probe promised to preserve. That is not theory:
//    a snapshot taken while a second process used the collection came back as
//    all zeros, "successfully", and was restored.
//  * A short answer is a result, not a failure. Where the config memory ends is
//    one of the open questions here, so the caller is told how far the device
//    answered instead of getting a zero-padded buffer that looks complete.
//
// Returns the number of stable bytes; `out` is sized to exactly that.
int SnapshotEVisionRange(uint16_t lo, int len, std::vector<uint8_t>& out) {
    out.clear();
    if (len <= 0) return 0;

    hid_device* dev = OpenEVisionEdgeDev(nullptr, 0);
    if (!dev) return 0;
    EVisionQuery(dev, 0x01, 0, nullptr, 0, nullptr);
    Sleep(20);

    std::vector<uint8_t> a((size_t)len, 0), b((size_t)len, 0);
    const int ga = ReadEVisionConfig(dev, lo, (uint16_t)(lo + len - 1), a.data());
    Sleep(5);
    const int gb = ReadEVisionConfig(dev, lo, (uint16_t)(lo + len - 1), b.data());

    EVisionQuery(dev, 0x02, 0, nullptr, 0, nullptr);
    hid_close(dev);

    const int common = ga < gb ? ga : gb;
    if (common <= 0) return 0;
    if (memcmp(a.data(), b.data(), (size_t)common) != 0) {
        LogDebug("[EVision] config snapshot unstable - two reads differ, refusing to "
                 "treat it as a restore point");
        return 0;
    }
    a.resize((size_t)common);
    out.swap(a);
    return common;
}

bool Geraete::WriteEVisionRangeVerified(uint16_t lo, const uint8_t* data, int len,
                                      int* firstBadOffsetOut) {
    if (firstBadOffsetOut) *firstBadOffsetOut = -1;
    if (DryRunSkip(L"EVision Tastenfarben")) return false;

    hid_device* dev = OpenEVisionEdgeDev(nullptr, 0);
    if (!dev) return false;
    EVisionQuery(dev, 0x01, 0, nullptr, 0, nullptr);
    Sleep(20);
    const bool ok = WriteEVisionConfigVerified(dev, lo, data, len, firstBadOffsetOut);
    EVisionQuery(dev, 0x02, 0, nullptr, 0, nullptr);
    hid_close(dev);
    return ok;
}

std::vector<kblayout::Key> ReadKeyLayoutStandalone(bool* colorsCompleteOut,
                                                          int* colorBytesReadOut,
                                                          bool probeColorTable) {
    if (colorsCompleteOut) *colorsCompleteOut = false;
    if (colorBytesReadOut) *colorBytesReadOut = 0;

    hid_device* dev = OpenEVisionEdgeDev(nullptr, 0);
    if (!dev) return std::vector<kblayout::Key>();
    EVisionQuery(dev, 0x01, 0, nullptr, 0, nullptr);
    Sleep(20);
    std::vector<kblayout::Key> keys = ReadKeyLayout(dev, colorsCompleteOut, colorBytesReadOut,
                                                    probeColorTable);
    EVisionQuery(dev, 0x02, 0, nullptr, 0, nullptr);
    hid_close(dev);
    return keys;
}

// ---------------------------------------------------------------------------
// Bridge between the decoded layout and RGBConfig::keyboardZones.
//
// keyboardZones has existed as an empty vector with a "filled from KB segment
// map (later)" note since the generic zone model went in; this is that later.
// No new persistence format - LightZone already saves everything a key needs,
// and it is already written and read by RGBConfig::Save/Load.
//
// The zone id is the matrix position (kblayout::KeyId), not the key's label.
// Colour belongs to a place on the board, not to a letter: remapping Y to Z must
// not swap two keys' colours behind the user's back.
// ---------------------------------------------------------------------------
void KeyLayoutToZones(const std::vector<kblayout::Key>& keys,
                             std::vector<LightZone>& out) {
    out.clear();
    out.reserve(keys.size());
    for (const kblayout::Key& k : keys) {
        LightZone z;
        z.id      = kblayout::KeyId(k.col, k.row);
        z.name    = k.label;
        z.x       = k.col;
        z.y       = k.row;
        z.hwIndex = (int)k.colorOffset;
        z.enabled = true;
        // "verified" stays false: it means Identify confirmed the physical
        // mapping, and for these keys that is exactly what --keyidentify has to
        // establish first. Setting it here would be a claim, not a fact.
        z.color   = { k.r, k.g, k.b };
        out.push_back(z);
    }
}

// Copies saved colours onto a freshly read layout, matched by matrix position.
// A key the saved config does not know keeps whatever the device reported, so an
// added or newly assigned key shows its real colour rather than a default.
void ZonesToKeyLayout(const std::vector<LightZone>& zones,
                             std::vector<kblayout::Key>& keys) {
    for (kblayout::Key& k : keys) {
        const std::string id = kblayout::KeyId(k.col, k.row);
        for (const LightZone& z : zones) {
            if (z.id != id) continue;
            k.r = z.color.r; k.g = z.color.g; k.b = z.color.b;
            k.colorKnown = true;
            break;
        }
    }
}

KeyApplyResult Geraete::ApplyKeyColorsToDevice(const std::vector<kblayout::Key>& keys, const Lichtstand& st) {
    KeyApplyResult res;
    if (keys.empty()) return res;
    if (trockenlauf) { DryRunSkip(L"EVision Tastenfarben"); return res; }

    // A configured custom mode goes down the production path, commit flag and
    // all (docs section 3.2), so this cannot become a second, divergent way of
    // writing the profile block.
    if (cfg.kbCustomMode != 0xFF) {
        res.modeAttempted = true;
        res.modeWanted    = cfg.kbCustomMode;
        SetEVisionKeyboard(st.red, st.green, st.blue,
                           cfg.kbCustomMode, st.brightness, st.speed);
        res.modeVerified = tastaturBefund.valid && tastaturBefund.got[0] == cfg.kbCustomMode;
        res.modeGot      = tastaturBefund.valid ? tastaturBefund.got[0] : (uint8_t)0;
    }

    const int tableLen = (int)kblayout::KEYCOLOR_REGION_END - (int)kblayout::KEYCOLOR_BASE;
    std::vector<uint8_t> table;
    res.stableBytes = SnapshotEVisionRange(kblayout::KEYCOLOR_BASE, tableLen, table);
    if (res.stableBytes <= 0) return res;   // no restore point -> no write
    res.deviceFound = true;

    for (const kblayout::Key& k : keys) {
        const int idx = (int)k.colorOffset - (int)kblayout::KEYCOLOR_BASE;
        if (idx < 0 || idx + 2 >= (int)table.size()) continue;   // past the readable end
        table[(size_t)idx + 0] = k.r;
        table[(size_t)idx + 1] = k.g;
        table[(size_t)idx + 2] = k.b;
        res.keysPatched++;
    }

    res.tableVerified = WriteEVisionRangeVerified(kblayout::KEYCOLOR_BASE, table.data(),
                                                  (int)table.size(), &res.firstBadOffset);
    return res;
}

// brightness 0-4, speed 0-5 - both come from the Effects group sliders. They
// used to be hardcoded here (brightness 4, speed 2) and were not even function
// parameters, which is why the Tempo slider had no effect on the edge strips
// and every effect always animated at the same rate.
namespace {

const wchar_t* const kStumm = L"[EVision] Tastatur antwortet nicht, nichts geschrieben";

//-----------------------------------------------------------------------------
// Tastenbeleuchtung. Block von 18 Byte ab Profil+0x01: lesen, bekannte Felder
// aendern, schreiben, zuruecklesen.
//-----------------------------------------------------------------------------
class Tastatur : public treiber::Treiber {
public:
    Tastatur(treiber::Melder m, const ChannelConfig& c, KbVerifyResult& befund)
        : Treiber(std::move(m)), cfg_(c), befund_(befund) {}

    bool Oeffne() override {
        dev_ = treiber::OeffneUsb(Devices::EVISION_VID, Devices::EVISION_PID, Devices::EVISION_USAGE_PAGE);
        if (!dev_) {
            Melde(L"[EVision] Keyboard not found");
            return false;
        }
        EVisionQuery(dev_.get(), 0x01, 0, nullptr, 0, nullptr);  // Begin configure
        Sleep(20);
        if (LiesProfil(dev_.get(), profil_)) return true;
        EVisionQuery(dev_.get(), 0x02, 0, nullptr, 0, nullptr);
        dev_.reset();
        Melde(kStumm);
        return false;
    }
    bool Naechste(treiber::Zone& z) override {
        if (fertig_) return false;
        fertig_ = true;
        z.abstimmung = &cfg_;
        return true;
    }
    bool Schreibe(const treiber::Zone&, const treiber::Bild& bild, const treiber::Auftrag& a) override {
        const uint8_t  mode = a.modus, cr = bild[0].r, cg = bild[0].g, cb = bild[0].b;
        const uint16_t off = (uint16_t)(profil_ * 0x40 + 0x01);

        // Clamp to the ranges the protocol documents (brightness 0..4, speed 0..5).
        // SetEVisionEdge has always done this; the keyboard path wrote both bytes
        // through unchecked, so a hand-edited .rgb profile or a probe argument could
        // put an out-of-range value into the flash and the read-back would then
        // "verify" that out-of-range value as faithfully stored.
        const uint8_t br = ClampBrightness(a.hell);
        const uint8_t sp = ClampSpeed(a.tempo);

        // Read existing keyboard profile first, then patch only known fields.
        // This preserves unknown bytes that may store vendor-specific layout/profile state.
        uint8_t config[18] = {0};
        gelesen_ = LiesSicher(dev_.get(), off, config, 18);
        if (!gelesen_) { befund_.writeRes = befund_.readRes = -1; return false; }

        // Update known keyboard fields.
        //
        // The keyboard block uses the same 10-byte layout as the edge payload at
        // +0x1E (docs/Keyboard_Protocol.md 3.1):
        //   [mode, brightness, speed, direction, random, R, G, B, colorOffset, save]
        // Only the first nine were ever written here, so the trailing commit/save
        // byte at profile_base+0x0A stayed whatever it was - a live read-back after
        // selecting Breathing showed the block as "05 04 04 00 00 00 13 FF 00 [00]".
        // The mode byte reaches the flash but the firmware never applies it, which
        // is exactly the reported symptom: the colour changes, the effect does not.
        config[0] = mode;           // +0x01 Mode
        config[1] = br;             // +0x02 Brightness (0-4, clamped)
        // +0x03 Speed (0-5). Polarity is NOT established: the old comment here
        // claimed "inverted" while the --kbmode probe next door assumed the
        // opposite, and neither had been checked against a moving light. Until
        // --edgespeed-sweep has settled it on the edge strip (which shares this
        // payload layout), the value is passed through as the slider gives it.
        config[2] = sp;
        config[3] = 0;              // +0x04 Direction
        config[4] = 0;              // +0x05 Random color off
        config[5] = cr;             // +0x06 Red (corrected)
        config[6] = cg;             // +0x07 Green (corrected)
        config[7] = cb;             // +0x08 Blue (corrected)
        config[8] = 0;              // +0x09 Color offset
        config[9] = 0x01;           // +0x0A Commit/save - same flag the edge path sets

        int writeRes = EVisionQuery(dev_.get(), 0x06, off, config, 18, nullptr);
        Sleep(10);

        // Read back what the firmware actually stored. The write result alone is no
        // proof: the device ACKs writes whose payload it silently discards, so a
        // mode byte it does not implement produced a cheerful "Keyboard set" while
        // the lighting never changed. Only the read-back is reported below.
        befund_.writeRes = writeRes;
        memcpy(befund_.want, config, 9);
        befund_.readRes = EVisionQuery(dev_.get(), 0x05, off, nullptr, 18, befund_.got);
        befund_.valid = (befund_.readRes >= 0);

        const uint8_t* got = befund_.got;
        bool verified = befund_.valid &&
                        got[0] == mode && got[1] == br && got[2] == sp &&
                        got[5] == cr && got[6] == cg && got[7] == cb;

        {
            char dbg[224];
            snprintf(dbg, sizeof(dbg),
                     "[EVision] KB profile=%d off=0x%02X writeRes=%d readRes=%d "
                     "want[mode=%02X br=%02X sp=%02X rgb=%02X%02X%02X] "
                     "got[mode=%02X br=%02X sp=%02X rgb=%02X%02X%02X] verified=%d",
                     (int)profil_, (unsigned)off, writeRes,
                     befund_.readRes,
                     mode, br, sp, cr, cg, cb,
                     got[0], got[1], got[2], got[5], got[6], got[7], (int)verified);
            LogDebug(dbg);
        }

        // No "Win-key unlock" write here anymore.
        //
        // What used to stand at this spot was an unconditional, unverified
        // EVisionQuery(0x06, profile*0x40 + 0x14, {0x00,0x00}) on *every* apply.
        // Three things were wrong with it at once:
        //
        //  * It writes into +0x14..0x1D, whose field semantics are unknown
        //    (docs/Keyboard_Protocol.md section 3 marks the region [?]) - CLAUDE.md
        //    rule 2 forbids exactly that, and rule 3 forbids the blind write.
        //  * Its result was never read back, so it reported nothing either way -
        //    rule 1.
        //  * Section 4.1 of the same document already disproves its purpose: with
        //    the Win key locked, a live dump shows the remap table fully intact and
        //    clearing the per-profile flag at +0x2E did not unlock it either. The
        //    lock is keyboard-side Fn-layer state that this config memory does not
        //    expose. The comment that used to sit here argued from the *correlation*
        //    that the old brute-force stamped "04 02" into 0x14/0x15 - but that is
        //    evidence about the brute-force, not about a lock field.
        //
        // And if +0x14/+0x15 do hold the edge zone's brightness/speed - the open
        // suspicion this whole investigation started from - then zeroing them here,
        // on the keyboard path that runs *before* the edge write in ApplyColors, is
        // what freezes every edge animation at speed 0.
        //
        // The write survives as an explicit, read-back-verified one-shot action:
        // OneClickRGB.exe --unlock-winkey. It is not part of an apply.
        bestaetigt_ = verified;
        return verified;
    }
    Ergebnis Schliesse(int, int) override {
        EVisionQuery(dev_.get(), 0x02, 0, nullptr, 0, nullptr);  // End configure
        dev_.reset();

        if (!gelesen_) { Melde(kStumm); return Ergebnis::Fehler; }

        const uint8_t* want = befund_.want;
        const uint8_t* got  = befund_.got;
        wchar_t buf[192];
        if (!befund_.valid) {
            swprintf(buf, 192, L"[EVision] Keyboard mode 0x%02X written, read-back failed (%d)",
                     want[0], befund_.readRes);
        } else if (bestaetigt_) {
            swprintf(buf, 192, L"[EVision] Keyboard verified: mode 0x%02X, brightness %d, speed %d",
                     want[0], want[1], want[2]);
        } else {
            // Report the mismatch instead of a blanket success - this is how a mode
            // the firmware refuses becomes visible instead of silently doing nothing.
            swprintf(buf, 192,
                     L"[EVision] Keyboard MISMATCH - mode 0x%02X->0x%02X, brightness %d->%d, speed %d->%d",
                     want[0], got[0], want[1], got[1], want[2], got[2]);
        }
        Melde(buf);
        return bestaetigt_ ? Ergebnis::Bestaetigt : befund_.valid ? Ergebnis::Abweichung : Ergebnis::Fehler;
    }

private:
    const ChannelConfig& cfg_;
    KbVerifyResult&      befund_;
    treiber::Hid dev_;
    uint8_t profil_ = 0;
    bool    fertig_ = false, bestaetigt_ = false, gelesen_ = false;
};

//-----------------------------------------------------------------------------
// Leuchtkante derselben Tastatur: 10 Byte ab Profil+0x1E, eigene Sitzung.
//-----------------------------------------------------------------------------
class Kante : public treiber::Treiber {
public:
    Kante(treiber::Melder m, const ChannelConfig& c, EdgeVerifyResult& befund)
        : Treiber(std::move(m)), cfg_(c), befund_(befund) {}

    bool Oeffne() override {
        char devPath[256] = "<not opened>";
        dev_.reset(OpenEVisionEdgeDev(devPath, sizeof(devPath)));
        if (!dev_) {
            Melde(L"[EVision] Edge: device not found (VID=0x3299 PID=0x4E9F)");
            LogDebug("[EVision] Edge: device not found – check USB connection");
            return false;
        }
        const int wakeRes = EVisionQuery(dev_.get(), 0x01, 0, nullptr, 0, nullptr);  // Begin configure
        Sleep(25);
        const bool da = LiesProfil(dev_.get(), profil_);

        char dbg[352];
        snprintf(dbg, sizeof(dbg), "[EVision] Edge: opened path=%s wake=%d profile=%d", devPath, wakeRes, da ? (int)profil_ : -1);
        LogDebug(dbg);
        if (da) return true;
        EVisionQuery(dev_.get(), 0x02, 0, nullptr, 0, nullptr);
        dev_.reset();
        Melde(L"[EVision] Edge: Tastatur antwortet nicht, nichts geschrieben");
        return false;
    }
    bool Naechste(treiber::Zone& z) override {
        if (fertig_) return false;
        fertig_ = true;
        z.abstimmung = &cfg_;
        return true;
    }
    bool Schreibe(const treiber::Zone&, const treiber::Bild& bild, const treiber::Auftrag& a) override {
        const uint8_t mode = a.modus;
        // OFF heisst lauter Nullen, egal was die Farbkorrektur ergibt.
        const treiber::Farbe f = mode == EDGE_MODE_OFF ? treiber::Farbe{} : bild[0];
        const uint8_t cr = f.r, cg = f.g, cb = f.b;

        // ------------------------------------------------------------------
        // Build 10-byte edge payload
        // Layout: [mode, brightness, speed, direction, random, R, G, B, colorOff, save]
        // ------------------------------------------------------------------
        uint8_t bright = (mode == EDGE_MODE_OFF) ? 0 : ClampBrightness(a.hell);
        uint8_t spd    = ClampSpeed(a.aus ? 0 : a.tempo);
        uint8_t edgeData[10] = {
            mode,        // [0] effect mode
            bright,      // [1] brightness (0-4, from the Helligkeit slider)
            spd,         // [2] speed      (0-5, from the Tempo slider)
            0x00,        // [3] direction
            0x00,        // [4] random color = off (use given color)
            cr, cg, cb,  // [5][6][7] RGB
            0x00,        // [8] color offset
            0x01         // [9] commit/save to flash
        };

        // ------------------------------------------------------------------
        // Single targeted write to the edge payload slot of the ACTIVE profile.
        //
        // This used to brute-force the same 10 bytes onto 15 offsets (0x13/0x16/
        // 0x19/0x1B/0x1E in every one of the three profile blocks). Only +0x1E is
        // the edge slot - see docs/Keyboard_Protocol.md section 3.1, where the live
        // dump reads exactly [mode,bright,speed,dir,rand,R,G,B,coloff,save] there.
        // The other four offsets land 3-11 bytes earlier and therefore scribble the
        // payload straight through +0x14..0x1D, the still-undecoded per-zone tuple
        // region, five times over at overlapping positions. The captured config
        // dump shows the damage plainly: "04 02 00 04 02 00 04 00 04 02 00 04 02"
        // is nothing but those overlapping brightness/speed bytes.
        //
        // That stray writing is what corrupted the keyboard's on-board config and
        // produced the unwanted Windows-key lock. It also hit profiles 1 and 2,
        // which the user may not even be using. One profile, one offset, one write.
        // ------------------------------------------------------------------
        uint16_t edgeOff = (uint16_t)(profil_ * 0x40 + 0x1E);
        int res = EVisionQuery(dev_.get(), 0x06, edgeOff, edgeData, 10, nullptr);
        Sleep(10);

        // Read back rather than trusting the write result (CLAUDE.md rule 1). The
        // device ACKs writes it discards, so res>=0 on its own is not evidence that
        // the strip changed.
        befund_.profile  = profil_;
        befund_.offset   = edgeOff;
        befund_.writeRes = res;
        memcpy(befund_.want, edgeData, 10);

        uint8_t* edgeBack = befund_.got;
        int edgeRead = EVisionQuery(dev_.get(), 0x05, edgeOff, nullptr, 10, edgeBack);
        befund_.readRes = edgeRead;
        befund_.valid   = (edgeRead >= 0);

        bool edgeVerified = (edgeRead >= 0) &&
                            edgeBack[0] == mode   && edgeBack[1] == bright &&
                            edgeBack[2] == spd    && edgeBack[5] == cr &&
                            edgeBack[6] == cg     && edgeBack[7] == cb;

        char dbg[256];
        snprintf(dbg, sizeof(dbg),
                 "[EVision] Edge write off=0x%02X (P%d+0x1E) res=%d readRes=%d "
                 "want[%02X %02X %02X %02X%02X%02X] got[%02X %02X %02X %02X%02X%02X] verified=%d",
                 (unsigned)edgeOff, (int)profil_, res, edgeRead,
                 mode, bright, spd, cr, cg, cb,
                 edgeBack[0], edgeBack[1], edgeBack[2],
                 edgeBack[5], edgeBack[6], edgeBack[7], (int)edgeVerified);
        LogDebug(dbg);
        Sleep(3);
        bestaetigt_ = edgeVerified;
        return edgeVerified;
    }
    Ergebnis Schliesse(int, int) override {
        EVisionQuery(dev_.get(), 0x02, 0, nullptr, 0, nullptr);  // End configure
        dev_.reset();

        const uint8_t* want = befund_.want;
        const uint8_t* got  = befund_.got;
        wchar_t wbuf[192];
        if (!befund_.valid) {
            swprintf(wbuf, 192,
                     L"[EVision] Edge: P%d+0x1E mode=0x%02X geschrieben, R\u00FCcklesen fehlgeschlagen (%d)",
                     (int)profil_, want[0], befund_.readRes);
        } else if (bestaetigt_) {
            swprintf(wbuf, 192,
                     L"[EVision] Edge: P%d+0x1E mode=0x%02X rgb=%d,%d,%d verifiziert",
                     (int)profil_, want[0], want[5], want[6], want[7]);
        } else {
            swprintf(wbuf, 192,
                     L"[EVision] Edge ABWEICHUNG - mode 0x%02X->0x%02X, Helligkeit %d->%d, Tempo %d->%d",
                     want[0], got[0], want[1], got[1], want[2], got[2]);
        }
        Melde(wbuf);
        return bestaetigt_ ? Ergebnis::Bestaetigt : befund_.valid ? Ergebnis::Abweichung : Ergebnis::Fehler;
    }

private:
    const ChannelConfig& cfg_;
    EdgeVerifyResult&    befund_;
    treiber::Hid dev_;
    uint8_t profil_ = 0;
    bool    fertig_ = false, bestaetigt_ = false;
};
} // namespace

// Invalidate the read-back record FIRST, before anything can return early.
// It used to be reset only just before the read-back itself, i.e. behind
// the "keyboard not found" bail-out - so if the keyboard dropped off the
// bus mid --kbmode-sweep, every following row in kbmode_probe.txt printed
// the last successful read-back as though it were fresh. An old dump
// reported as a live value, in the very probe built to prevent that.
std::unique_ptr<treiber::Treiber> Geraete::TastaturTreiber() {
    tastaturBefund = KbVerifyResult{};
    return std::make_unique<Tastatur>(melde_, cfg.keyboard, tastaturBefund);
}
std::unique_ptr<treiber::Treiber> Geraete::KanteTreiber() {
    kantenBefund = EdgeVerifyResult{};
    return std::make_unique<Kante>(melde_, cfg.edge, kantenBefund);
}

bool Geraete::SetEVisionKeyboard(uint8_t r, uint8_t g, uint8_t b, uint8_t mode, uint8_t brightness, uint8_t speed) {
    return Schreibe(teile[2], {{r, g, b}, mode, brightness, speed}) == Ergebnis::Bestaetigt;
}
bool Geraete::SetEVisionEdge(uint8_t r, uint8_t g, uint8_t b, uint8_t mode, uint8_t brightness, uint8_t speed) {
    return Schreibe(teile[3], {{r, g, b}, mode, brightness, speed}) == Ergebnis::Bestaetigt;
}
