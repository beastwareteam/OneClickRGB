// Der Geraetekern unter den Namen, die v3.6.0 im Fenster hatte.
//
// faelle.cpp laeuft damit unveraendert gegen beide: v3.6.0 bindet es als ganze
// Anwendung ein, die heutige Fassung ueber diese Huellen direkt am Kern. Dazu die
// Statuszeile wie damals im Fenster, samt Entdopplung innerhalb von 150 ms.
#pragma once
#include "kern/geraete.h"

void AppendStatus(const wchar_t* text);
void ClearStatus();

RGBConfig g_config;
Geraete   g_geraete(g_config, AppendStatus, ClearStatus);

// v3.6.0 hatte je Geraet ein eigenes Feld.
struct Schalter {
    Auswahl& wahl; const char* id;
    Schalter& operator=(bool an) { wahl.Setze(id, an); return *this; }
    Schalter& operator=(const Schalter& s) { return *this = (bool)s; }
    operator bool() const { return wahl.An(id); }
};

struct Zustand : Lichtstand {
    Schalter enableAura{wahl, "aura"}, enableMouse{wahl, "maus"}, enableKeyboard{wahl, "tastatur"},
             enableRAM{wahl, "ram"}, enableEdge{wahl, "kante"};
    bool& dryRun = g_geraete.trockenlauf;
    std::wstring statusLog, lastStatusLine;
    ULONGLONG lastStatusTick = 0;
} g_state;

void AppendStatus(const wchar_t* text) {
    const ULONGLONG jetzt = GetTickCount64();
    if (g_state.lastStatusLine == text && jetzt - g_state.lastStatusTick < 150) return;
    g_state.lastStatusLine = text;
    g_state.lastStatusTick = jetzt;
    g_state.statusLog += text;
    g_state.statusLog += L"\r\n";
}
void ClearStatus() {
    g_state.statusLog.clear();
    g_state.lastStatusLine.clear();
    g_state.lastStatusTick = 0;
}

AsusHardwareConfig& g_asusHwConfig   = g_geraete.asus;
KbVerifyResult&     g_lastKbVerify   = g_geraete.tastaturBefund;
EdgeVerifyResult&   g_lastEdgeVerify = g_geraete.kantenBefund;

inline bool DryRunSkip(const wchar_t* was) { return g_geraete.DryRunSkip(was); }
inline void InitAsusHardware() { g_geraete.InitAsusHardware(); }
inline bool ScanAsusHardware() { return g_geraete.ScanAsusHardware(); }
inline bool HasAsusHardwareChanged() { return g_geraete.HasAsusHardwareChanged(); }
inline bool SetAsusAura(uint8_t r, uint8_t g, uint8_t b, bool ignoreOverride = false) { return g_geraete.SetAsusAura(r, g, b, ignoreOverride); }
inline void SetAsusAuraQuick(uint8_t r, uint8_t g, uint8_t b) { g_geraete.SetAsusAuraQuick(r, g, b); }
inline bool TestAsusChannel(int kanal, uint8_t r, uint8_t g, uint8_t b) { return g_geraete.TestAsusChannel(kanal, r, g, b); }
inline bool SetSteelSeries(uint8_t r, uint8_t g, uint8_t b) { return g_geraete.SetSteelSeries(r, g, b); }
inline bool SetSteelSeriesZones() { return g_geraete.SetSteelSeriesZones(); }
inline bool IdentifyMouseZone(int zone, int ms = 3000) { return g_geraete.IdentifyMouseZone(zone, ms); }
inline bool SetEVisionKeyboard(uint8_t r, uint8_t g, uint8_t b, uint8_t modus, uint8_t hell, uint8_t tempo) { return g_geraete.SetEVisionKeyboard(r, g, b, modus, hell, tempo); }
inline bool SetEVisionEdge(uint8_t r, uint8_t g, uint8_t b, uint8_t modus, uint8_t hell, uint8_t tempo) { return g_geraete.SetEVisionEdge(r, g, b, modus, hell, tempo); }
inline bool RestoreEVisionKeyboardPayload(const uint8_t in[18]) { return g_geraete.RestoreEVisionKeyboardPayload(in); }
inline bool RestoreEVisionEdgePayload(const uint8_t in[10]) { return g_geraete.RestoreEVisionEdgePayload(in); }
inline bool WriteEVisionRangeVerified(uint16_t lo, const uint8_t* d, int n, int* erste = nullptr) { return g_geraete.WriteEVisionRangeVerified(lo, d, n, erste); }
inline KeyApplyResult ApplyKeyColorsToDevice(const std::vector<kblayout::Key>& tasten) { return g_geraete.ApplyKeyColorsToDevice(tasten, g_state); }
inline bool SetGSkillRAM(uint8_t r, uint8_t g, uint8_t b) { return g_geraete.SetGSkillRAM(r, g, b); }
inline void FullHIDReset() { g_geraete.FullHIDReset(g_state.enableRAM); }
inline void ApplyColors() { g_geraete.ApplyColors(g_state); }
inline bool ApplyLightsOff(int fristMs = -1) { return g_geraete.ApplyLightsOff(g_state, fristMs); }
