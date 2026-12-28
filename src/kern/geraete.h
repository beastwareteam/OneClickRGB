// Der Geraetekern von OneClickRGB.
//
// Die Schreibwege zu den Geraeten liegen hier. Ausserhalb spricht nur das
// Messwerkzeug (src/mess) selbst mit der Hardware. Der Kern kennt kein Fenster und keinen globalen Zustand: Einstellungen und
// Meldeweg bekommt er beim Anlegen, den gewuenschten Lichtstand je Aufruf.
// tests\pruefe_kern.ps1 haelt das fest.
#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>

#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "hidapi.h"
#include "app_config.h"
#include "effect_limits.h"
#include "keyboard_layout.h"
#include "kern/protokoll.h"
#include "kern/treiber.h"

//=============================================================================
// DEVICE CONSTANTS
//=============================================================================

namespace Devices {
    constexpr uint16_t ASUS_VID = 0x0B05;
    constexpr uint16_t ASUS_AURA_PID = 0x19AF;
    constexpr uint16_t ASUS_USAGE_PAGE = 0xFF72;

    constexpr uint16_t STEELSERIES_VID = 0x1038;
    constexpr uint16_t RIVAL_600_PID = 0x1724;

    constexpr uint16_t EVISION_VID = 0x3299;
    constexpr uint16_t EVISION_PID = 0x4E9F;
    constexpr uint16_t EVISION_USAGE_PAGE = 0xFF1C;
}

// EVision constants
constexpr uint8_t EVISION_V2_REPORT_ID = 4;
constexpr uint8_t EVISION_V2_PACKET_SIZE = 64;

// Keyboard modes
enum KeyboardMode {
    KB_MODE_STATIC = 0x06,
    KB_MODE_BREATHING = 0x05,
    KB_MODE_SPECTRUM = 0x04,
    KB_MODE_WAVE_SHORT = 0x01,
    KB_MODE_WAVE_LONG = 0x02,
    KB_MODE_COLOR_WHEEL = 0x03,
    KB_MODE_REACTIVE = 0x07,
    KB_MODE_RIPPLE = 0x08,
    KB_MODE_STARLIGHT = 0x0A,
    KB_MODE_RAINBOW = 0x0C,
    KB_MODE_HURRICANE = 0x0D
};

// Maps KB_MODE_* enum values to ComboBox indices (order must match WM_CREATE combo population)
static const uint8_t KB_MODE_TABLE[] = {
    KB_MODE_STATIC, KB_MODE_BREATHING, KB_MODE_SPECTRUM, KB_MODE_WAVE_SHORT,
    KB_MODE_WAVE_LONG, KB_MODE_COLOR_WHEEL, KB_MODE_REACTIVE, KB_MODE_RIPPLE,
    KB_MODE_STARLIGHT, KB_MODE_RAINBOW, KB_MODE_HURRICANE
};
static const int KB_MODE_COUNT = 11;

// Returns ComboBox index for a given kbMode byte value (-1 if not found)
inline int KbModeToIndex(uint8_t mode) {
    for (int i = 0; i < KB_MODE_COUNT; i++)
        if (KB_MODE_TABLE[i] == mode) return i;
    return 0; // fallback: Static
}

// Returns kbMode byte value for a given ComboBox index
inline uint8_t IndexToKbMode(int idx) {
    if (idx >= 0 && idx < KB_MODE_COUNT) return KB_MODE_TABLE[idx];
    return KB_MODE_STATIC;
}

// Edge modes (Endorfy), the ComboBox index mapping, NormalizeEdgeMode() and the
// brightness/speed clamps now live in src/effect_limits.h - they are the values
// that reach the keyboard's flash, and there they can be unit-tested without
// hardware (tests/test_cli_args.cpp) instead of only by looking at a light.

//=============================================================================
// Ergebnisse und Geraetedaten
//=============================================================================

#define AURA_CONFIG_CHANNELS 8

// Hardware configuration from device scan. Pure cache of what the board
// reported (firmware string, 0xB0 table, derived topology) - never user
// settings. Those live in RGBConfig::aura[] and config.json, because
// ParseAsusConfig() rebuilds this struct from the device on every start and
// would clobber them.
struct AsusHardwareConfig {
    bool valid = false;
    char firmware[17] = {0};
    uint8_t configTable[60] = {0};
    int numMainboardLEDs = 0;
    int numRGBHeaders = 0;
    int numAddressableHeaders = 0;

    struct Channel {
        bool present = false;
        int ledCount = 0;
        bool addressable = false;
        int directChannel = 0;  // The actual channel number to send to device
        char name[64] = {0};
        // Dead fields, kept only so the on-disk layout of asus_hw_config.bin
        // stays readable. Colour and enable state come from RGBConfig::aura[]
        // now; nothing reads these any more.
        uint8_t colorR = 0;
        uint8_t colorG = 34;
        uint8_t colorB = 255;
        bool enabled = true;
    };
    Channel channels[16];
    int numChannels = 0;
};

// Result of the last SetEVisionKeyboard read-back. Filled on every call so the
// headless --kbmode probes can report what the firmware really stored without
// duplicating the write path (see CLAUDE.md rule 1: tests read live values).
struct KbVerifyResult {
    bool    valid    = false;   // read-back succeeded
    int     writeRes = 0;
    int     readRes  = 0;
    uint8_t want[9]  = {0};     // mode,bright,speed,dir,rand,R,G,B,coloff
    uint8_t got[18]  = {0};     // what the profile block actually holds now
};

// Result of the last SetEVisionEdge read-back, mirroring KbVerifyResult above.
// The edge path used to keep its read-back in locals, so the headless probes had
// no way to report what the firmware stored other than re-implementing the write
// - and a probe that does not drive the production path proves nothing about it
// (CLAUDE.md rule 1). All ten payload bytes are kept, including the commit flag
// at +0x27, because "mode stored but effect frozen" is exactly the class of bug
// where the bytes nobody prints are the interesting ones.
struct EdgeVerifyResult {
    bool     valid    = false;   // read-back succeeded
    int      writeRes = 0;
    int      readRes  = 0;
    uint8_t  profile  = 0;
    uint16_t offset   = 0;
    uint8_t  want[10] = {0};     // mode,bright,speed,dir,rand,R,G,B,coloff,save
    uint8_t  got[10]  = {0};     // what the edge slot actually holds now
};

// ---------------------------------------------------------------------------
// The per-key write path.
//
// Read-modify-write over the documented colour-table extent, then read back and
// compare (rules 1 and 3). Only the triples of the keys handed in are changed;
// every other byte in the range keeps what the snapshot found, including the
// slots of unassigned matrix positions whose meaning nobody has established.
//
// Order matters and is deliberate. If a custom mode byte is configured it is
// written FIRST, through SetEVisionKeyboard: that write also carries the global
// colour into the profile block, and if the firmware fills the per-key table
// from that colour - the leading explanation for why 0x2C0.. was full of the
// profile's own colour - then doing it afterwards would erase the table we just
// wrote. With kbCustomMode still at the 0xFF sentinel nothing is written to the
// profile block at all, and the caller must not claim the keyboard shows
// anything.
// ---------------------------------------------------------------------------
struct KeyApplyResult {
    bool    deviceFound    = false;
    int     stableBytes    = 0;    // readable+stable extent of the colour table
    int     keysPatched    = 0;
    bool    tableVerified  = false;
    int     firstBadOffset = -1;
    bool    modeAttempted  = false;
    bool    modeVerified   = false;
    uint8_t modeWanted     = 0;
    uint8_t modeGot        = 0;
};

typedef HRESULT (__stdcall *pawnio_open_t)(PHANDLE);
typedef HRESULT (__stdcall *pawnio_load_t)(HANDLE, const UCHAR*, SIZE_T);
typedef HRESULT (__stdcall *pawnio_execute_t)(HANDLE, PCSTR, const ULONG64*, SIZE_T, PULONG64, SIZE_T, PSIZE_T);
typedef HRESULT (__stdcall *pawnio_close_t)(HANDLE);

union i2c_smbus_data { uint8_t byte; uint16_t word; uint8_t block[34]; };

//=============================================================================
// Was leuchten soll. Traegt keine Einstellungen, nur den Wunsch.
//=============================================================================

struct Lichtstand {
    uint8_t red = 0, green = 34, blue = 255;
    uint8_t brightness = 4;  // 0-4
    uint8_t speed = 2;       // 0-5
    uint8_t kbMode = KB_MODE_STATIC;
    uint8_t edgeMode = EDGE_MODE_STATIC;

    // Device selection
    bool enableAura = true;
    bool enableMouse = true;
    bool enableKeyboard = true;
    bool enableRAM = true;
    bool enableEdge = true;
};

// Was die letzte Anwendung je Geraet ergab (Ergebnis: kern/treiber.h).
struct Anwendebefund {
    Ergebnis aura = Ergebnis::Unbekannt, maus = Ergebnis::Unbekannt, tastatur = Ergebnis::Unbekannt,
             kante = Ergebnis::Unbekannt, ram = Ergebnis::Unbekannt;
};

class Geraete;

// Ein Eintrag der Geraeteliste: wie es heisst, was es braucht, wer es schreibt. Anwenden,
// Ausschalten und der Dienst gehen dieselbe Liste durch (Geraete::teile, anwenden.cpp).
struct Teil {
    const char*    id;           // Name in Schnittstelle und Einstellungen
    const char*    name;         // fuer Menschen
    const wchar_t* kurz;         // in der Schlusszeile einer Anwendung
    const wchar_t* probe;        // in der Zeile eines verhinderten Schreibens
    const wchar_t* probeAlle;    // dasselbe beim Anwenden aller Geraete
    bool     Lichtstand::*an;
    Ergebnis Anwendebefund::*erg;
    bool     ruecklesbar;
    uint8_t  Lichtstand::*modus; // nullptr: kennt nur eine Farbe
    uint8_t  modusAus;
    std::unique_ptr<treiber::Treiber> (Geraete::*neu)();
};

// Der gespeicherte Lichtstand. Ein unbekannter Kantenmodus wird dabei gueltig.
inline Lichtstand LichtstandAus(const RGBConfig& cfg) {
    Lichtstand st;
    st.red        = cfg.red;
    st.green      = cfg.green;
    st.blue       = cfg.blue;
    st.brightness = cfg.brightness;
    st.speed      = cfg.speed;
    st.kbMode     = cfg.kbMode;
    st.edgeMode   = NormalizeEdgeMode(cfg.edgeMode);
    st.enableAura     = cfg.enableAura;
    st.enableMouse    = cfg.enableMouse;
    st.enableKeyboard = cfg.enableKeyboard;
    st.enableRAM      = cfg.enableRAM;
    st.enableEdge     = cfg.enableEdge;
    return st;
}

//=============================================================================
// Funktionen ohne Zustand. Der Aufrufer haelt das Geraet offen und die Sperre.
//=============================================================================

bool ReadAsusFirmware(hid_device* dev, char* firmware);
bool ReadAsusConfigTable(hid_device* dev, uint8_t* configTable);
void ParseAsusConfig(AsusHardwareConfig& cfg);
hid_device* SucheAura();
hid_device* OpenAsusAura();
hid_device* OpenRival600();
void SSWriteZone(hid_device* dev, uint8_t zoneBit, uint8_t r, uint8_t g, uint8_t b);
int EVisionQuery(hid_device* dev, uint8_t cmd, uint16_t offset, const uint8_t* idata, uint8_t size, uint8_t* odata);
bool LiesSicher(hid_device* dev, uint16_t offset, uint8_t* out, uint8_t size);
bool LiesProfil(hid_device* dev, uint8_t& profil);   // false: unbekannt, dann nicht schreiben
hid_device* OpenEVisionEdgeDev(char* pathOut, int pathMax);
bool ReadEVisionEdgePayload(uint8_t out[10], uint8_t* profileOut, uint16_t* offsetOut);
bool ReadEVisionKeyboardPayload(uint8_t out[18], uint8_t* profileOut, uint16_t* offsetOut);
int ReadEVisionConfig(hid_device* dev, uint16_t lo, uint16_t hi, uint8_t* out, int* lastResOut = nullptr);
bool WriteEVisionConfigVerified(hid_device* dev, uint16_t lo, const uint8_t* data, int len, int* firstBadOffsetOut = nullptr);
std::vector<kblayout::Key> ReadKeyLayout(hid_device* dev, bool* colorsCompleteOut = nullptr, int* colorBytesReadOut = nullptr, bool probeColorTable = true);
int SnapshotEVisionRange(uint16_t lo, int len, std::vector<uint8_t>& out);
std::vector<kblayout::Key> ReadKeyLayoutStandalone(bool* colorsCompleteOut = nullptr, int* colorBytesReadOut = nullptr, bool probeColorTable = true);
void KeyLayoutToZones(const std::vector<kblayout::Key>& keys, std::vector<LightZone>& out);
void ZonesToKeyLayout(const std::vector<LightZone>& zones, std::vector<kblayout::Key>& keys);
std::string GetExeDirA();
const kblayout::Key* PredictKeyForColorOffset(const std::vector<kblayout::Key>& keys, uint16_t off);

//=============================================================================
// Die Geraete eines Rechners.
//=============================================================================

class Geraete {
public:
    using Meldung = std::function<void(const wchar_t*)>;

    // cfg muss den Kern ueberleben. melde darf aus jedem Faden gerufen werden.
    Geraete(RGBConfig& cfg, Meldung melde, std::function<void()> loesche)
        : cfg(cfg), melde_(std::move(melde)), loesche_(std::move(loesche)) {}
    Geraete(const Geraete&) = delete;
    Geraete& operator=(const Geraete&) = delete;

    bool trockenlauf = false;         // --dry-run: kein Write verlaesst den Prozess
    std::mutex io;                    // eine Hardware-Unterhaltung zur Zeit
    std::atomic<bool> applying{false};

    AsusHardwareConfig asus;          // was das Board zuletzt gemeldet hat
    bool               ramFremd = false;   // kein G.Skill-DDR5 verbaut: den SMBus nicht anfassen
    std::wstring       ablage;        // Ordner dafuer; leer: jedes Mal neu fragen, nichts schreiben
    KbVerifyResult     tastaturBefund;
    EdgeVerifyResult   kantenBefund;
    Anwendebefund      befund;        // von ApplyColors und ApplyLightsOff

    static const Teil teile[5];       // in der Reihenfolge, in der geschrieben wird

    // ApplyColors, ApplyLightsOff, FullHIDReset, SetAsusAuraQuick, TestAsusChannel,
    // IdentifyMouseZone sowie Scan/HasChanged/InitAsusHardware nehmen die Sperre
    // selbst: nie rufen, waehrend man sie haelt. Alle anderen erwarten, dass der
    // Aufrufer sie haelt.
    bool DryRunSkip(const wchar_t* what);
    bool ScanAsusHardware();
    void SaveAsusHardwareConfig();
    bool LoadAsusHardwareConfig();
    bool HasAsusHardwareChanged();
    void InitAsusHardware();
    bool SetAsusAura(uint8_t r, uint8_t g, uint8_t b, bool ignoreOverride = false);
    void SetAsusAuraQuick(uint8_t r, uint8_t g, uint8_t b);
    bool SetSteelSeries(uint8_t r, uint8_t g, uint8_t b);
    bool SetSteelSeriesZones();
    bool IdentifyMouseZone(int idx, int durationMs = 3000);
    bool SetEVisionKeyboard(uint8_t r, uint8_t g, uint8_t b, uint8_t mode, uint8_t brightness, uint8_t speed);
    bool RestoreEVisionEdgePayload(const uint8_t in[10]);
    bool RestoreEVisionKeyboardPayload(const uint8_t in[18]);
    bool WriteEVisionRangeVerified(uint16_t lo, const uint8_t* data, int len, int* firstBadOffsetOut = nullptr);
    KeyApplyResult ApplyKeyColorsToDevice(const std::vector<kblayout::Key>& keys, const Lichtstand& st);
    bool SetEVisionEdge(uint8_t r, uint8_t g, uint8_t b, uint8_t mode, uint8_t brightness, uint8_t speed);
    bool SetGSkillRAM(uint8_t r, uint8_t g, uint8_t b);
    void FullHIDReset(bool enableRAM);
    void ApplyColors(const Lichtstand& st);
    bool ApplyLightsOff(const Lichtstand& st, int lockTimeoutMs = -1);
    bool TestAsusChannel(int channel, uint8_t r, uint8_t g, uint8_t b);

private:
    Ergebnis Schreibe(const Teil& t, const treiber::Auftrag& a);

    // nurKanal >= 0: genau dieser Kanal, auch wenn er abgeschaltet ist.
    std::unique_ptr<treiber::Treiber> AuraTreiber(bool melden, int nurKanal);
    std::unique_ptr<treiber::Treiber> AuraTreiber() { return AuraTreiber(true, -1); }
    std::unique_ptr<treiber::Treiber> MausTreiber();
    std::unique_ptr<treiber::Treiber> TastaturTreiber();
    std::unique_ptr<treiber::Treiber> KanteTreiber();
    std::unique_ptr<treiber::Treiber> RamTreiber();

    void Melde(const wchar_t* text) { if (melde_) melde_(text); }
    void Loesche() { if (loesche_) loesche_(); }

    RGBConfig& cfg;
    Meldung melde_;
    std::function<void()> loesche_;
};
