// Nachgebaute Geraete hinter hidapi und PawnIO. Siehe ebene.h.
#define AUFZ_EBENE_SELBST
#include "ebene.h"
#include "hidapi.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>

namespace aufz {

static FILE* g_datei = nullptr;

Aura     aura;
Maus     maus;
Tastatur tastatur;
Ram      ram;

void Oeffne(const char* pfad) {
    g_datei = std::fopen(pfad, "wb");
    if (!g_datei) { std::printf("Kann %s nicht anlegen\n", pfad); std::exit(2); }
}
void Schliesse() { if (g_datei) std::fclose(g_datei); g_datei = nullptr; }

void Zeile(const std::string& text) {
    if (!g_datei) return;
    std::fwrite(text.data(), 1, text.size(), g_datei);
    std::fputc('\n', g_datei);
}

static std::string Hex(const uint8_t* d, size_t n) {
    // Nullen am Ende werden gezaehlt statt ausgeschrieben, sonst ist jede
    // 65-Byte-Zeile unlesbar. Die Laenge steht immer dabei.
    size_t ende = n;
    while (ende > 0 && d[ende - 1] == 0) ende--;
    std::string s;
    char b[8];
    for (size_t i = 0; i < ende; i++) { std::snprintf(b, sizeof b, "%02X ", d[i]); s += b; }
    if (ende < n) { std::snprintf(b, sizeof b, "+%u", (unsigned)(n - ende)); s += b; s += "x00"; }
    return s;
}

void AllesNeu() {
    aura = Aura{};
    maus = Maus{};
    tastatur = Tastatur{};
    ram = Ram{};

    // 0xB0-Tabelle nach dem in ParseAsusConfig zitierten Abzug: drei Anschluesse
    // zu je 120 LEDs. Dazu feste LEDs auf dem Mainboard.
    aura.tabelle[0x02] = 3;
    for (int i = 0; i < 3; i++) {
        aura.tabelle[3 + i * 6] = 1;
        aura.tabelle[3 + i * 6 + 3] = 0x78;
        aura.tabelle[3 + i * 6 + 4] = 0x3C;
    }
    aura.tabelle[0x1B] = 4;
    aura.tabelle[0x1D] = 1;

    // Tastatur: gut unterscheidbare Bytes, damit ein ueberschriebenes auffaellt.
    for (int i = 0; i < 0x500; i++) tastatur.speicher[i] = (uint8_t)((i * 7 + 3) & 0xFF);
    // Belegungstabelle: Standardtasten ab Usage 0x04.
    for (int i = 0; i < 126; i++) {
        tastatur.speicher[0xC0 + i * 3 + 0] = 0x20;
        tastatur.speicher[0xC0 + i * 3 + 1] = (uint8_t)(i < 90 ? 0x04 + i : 0);
        tastatur.speicher[0xC0 + i * 3 + 2] = 0;
    }

    ram.riegel = { {0x70, "AUDA0-E6K5-0101", 8}, {0x72, "AUDA0-E6K5-0101", 10} };
}

static void Pause(DWORD ms) {
    char b[32];
    std::snprintf(b, sizeof b, "  pause %lu", (unsigned long)ms);
    Zeile(b);
}

} // namespace aufz

using namespace aufz;

void aufz_Sleep(DWORD ms) { Pause(ms); }

//--- hidapi -------------------------------------------------------------------

enum Art { AURA = 1, MAUS = 2, TASTATUR = 3 };

struct hid_device_ {
    Art art;
    std::vector<uint8_t> antwort;
};

int HID_API_CALL hid_init(void) { Zeile("  hid_init"); return 0; }
int HID_API_CALL hid_exit(void) { Zeile("  hid_exit"); return 0; }

static hid_device_info* Eintrag(const char* pfad, unsigned short v, unsigned short p,
                                unsigned short seite, int schnittstelle, hid_device_info* danach) {
    auto* e = (hid_device_info*)std::calloc(1, sizeof(hid_device_info));
    e->path = _strdup(pfad);
    e->vendor_id = v; e->product_id = p; e->usage_page = seite;
    e->interface_number = schnittstelle; e->next = danach;
    return e;
}

hid_device_info* HID_API_CALL hid_enumerate(unsigned short v, unsigned short p) {
    // Je Geraet ein Koeder davor: gleiche Kennung, falsche Seite. Wer den ersten
    // Treffer nimmt, statt die Seite zu pruefen, schreibt sichtbar daneben.
    if (v == 0x0B05 && p == 0x19AF && aura.da)
        return Eintrag("koeder-aura", v, p, 0x0001, 0, Eintrag("aura", v, p, 0xFF72, 2, nullptr));
    if (v == 0x1038 && p == 0x1724 && maus.da)
        return Eintrag("koeder-maus", v, p, 0x0001, 1, Eintrag("maus", v, p, 0xFFC0, 0, nullptr));
    if (v == 0x3299 && p == 0x4E9F && tastatur.da)
        return Eintrag("koeder-tastatur", v, p, 0x0001, 0,
                       Eintrag("tastatur", v, p, tastatur.seite, 1, nullptr));
    return nullptr;
}

void HID_API_CALL hid_free_enumeration(hid_device_info* d) {
    while (d) { auto* n = d->next; std::free(d->path); std::free(d); d = n; }
}

hid_device* HID_API_CALL hid_open_path(const char* pfad) {
    Zeile(std::string("  oeffne ") + pfad);
    auto* d = new hid_device_();
    d->art = std::strstr(pfad, "aura") ? AURA : std::strstr(pfad, "maus") ? MAUS : TASTATUR;
    return d;
}

void HID_API_CALL hid_close(hid_device* d) { Zeile("  schliesse"); delete d; }

int HID_API_CALL hid_write(hid_device* d, const unsigned char* daten, size_t n) {
    Zeile("  schreibe[" + std::to_string(n) + "] " + Hex(daten, n));
    if (d->art == AURA) {
        if (aura.schreibfehler) return -1;
        d->antwort.clear();
        if (aura.antwortet && n > 1 && daten[1] == 0x82) {
            d->antwort.assign(65, 0);
            d->antwort[0] = 0xEC; d->antwort[1] = 0x02;
            std::memcpy(&d->antwort[2], "AULA3-AR32-0222", 15);
        } else if (aura.antwortet && n > 1 && daten[1] == 0xB0) {
            d->antwort.assign(65, 0);
            d->antwort[0] = 0xEC; d->antwort[1] = 0x30;
            std::memcpy(&d->antwort[4], aura.tabelle, 60);
        }
    } else if (d->art == TASTATUR && n == 64) {
        const uint8_t  befehl = daten[3], groesse = daten[4];
        const uint16_t adr = (uint16_t)(daten[5] | (daten[6] << 8));
        uint16_t summe = 0;
        for (int i = 3; i < 64; i++) summe = (uint16_t)(summe + daten[i]);
        d->antwort.assign(64, 0);
        d->antwort[0] = 4; d->antwort[3] = befehl; d->antwort[4] = groesse;
        if (summe != (uint16_t)(daten[1] | (daten[2] << 8))) { d->antwort[7] = 0x55; return (int)n; }
        if (befehl == 0x05) {
            if (tastatur.stumm > 0) { tastatur.stumm--; d->antwort.clear(); return (int)n; }
            if (adr + groesse > tastatur.liesFehlerAb) { d->antwort[7] = 0x07; return (int)n; }
            for (int i = 0; i < groesse; i++) d->antwort[8 + i] = tastatur.speicher[adr + i];
            if (adr == 0) d->antwort[8] = tastatur.profil;
        } else if (befehl == 0x06) {
            for (int i = 0; i < groesse && adr + i < 0x500; i++)
                if (adr + i != tastatur.verwirft) tastatur.speicher[adr + i] = daten[8 + i];
        }
    }
    return (int)n;
}

int HID_API_CALL hid_read_timeout(hid_device* d, unsigned char* ziel, size_t n, int ms) {
    Zeile("  lies[" + std::to_string(n) + "] frist " + std::to_string(ms));
    if (d->antwort.empty()) return 0;
    const size_t k = d->antwort.size() < n ? d->antwort.size() : n;
    std::memcpy(ziel, d->antwort.data(), k);
    d->antwort.clear();
    return (int)k;
}

// Von der Anwendung an anderer Stelle referenziert, in keinem Fall benutzt.
int HID_API_CALL hid_read(hid_device* d, unsigned char* z, size_t n) { return hid_read_timeout(d, z, n, -1); }
int HID_API_CALL hid_send_feature_report(hid_device*, const unsigned char* b, size_t n) {
    Zeile("  FEATURE-SCHREIBEN " + Hex(b, n)); return -1; }
int HID_API_CALL hid_get_feature_report(hid_device*, unsigned char*, size_t) { return -1; }
int HID_API_CALL hid_set_nonblocking(hid_device*, int) { return 0; }
const wchar_t* HID_API_CALL hid_error(hid_device*) { return L"nachgebaut"; }

//--- PawnIO -------------------------------------------------------------------

static const HMODULE FALSCHE_DLL = (HMODULE)(uintptr_t)0x1234;
static std::map<uint8_t, uint16_t> g_register;

static HRESULT __stdcall P_Open(PHANDLE h) {
    Zeile("  pawnio_open");
    *h = (HANDLE)(uintptr_t)0x77;
    return ram.treiber ? S_OK : E_FAIL;
}
static HRESULT __stdcall P_Load(HANDLE, const UCHAR*, SIZE_T n) {
    Zeile("  pawnio_load " + std::string(n > 0 ? "modul" : "leer"));
    return ram.modul ? S_OK : E_FAIL;
}
static HRESULT __stdcall P_Close(HANDLE) { Zeile("  pawnio_close"); return S_OK; }

static HRESULT __stdcall P_Exec(HANDLE, PCSTR name, const ULONG64* ein, SIZE_T, PULONG64 aus,
                                SIZE_T, PSIZE_T n) {
    const uint8_t adr = (uint8_t)ein[0], lesen = (uint8_t)ein[1], bef = (uint8_t)ein[2];
    const int groesse = (int)ein[3];
    // Nur die Bytes, die das Protokoll traegt. Der Rest des Puffers war in 3.6.0
    // nicht vorbelegt und ist Zufall, kein Verhalten.
    const uint16_t wert = groesse == 3 ? (uint16_t)(ein[4] & 0xFFFF)
                        : groesse == 2 ? (uint16_t)(ein[4] & 0xFF) : (uint16_t)0;
    char b[96];
    if (lesen) std::snprintf(b, sizeof b, "  smbus lies %02X bef %02X art %d", adr, bef, groesse);
    else       std::snprintf(b, sizeof b, "  smbus schreibe %02X bef %02X art %d wert %04X", adr, bef, groesse, wert);
    Zeile(b);
    if (std::strcmp(name, "ioctl_smbus_xfer") != 0) { Zeile(std::string("  FREMDER AUFRUF ") + name); return E_FAIL; }
    if (n) *n = 5;
    const Riegel* r = nullptr;
    for (const auto& x : ram.riegel) if (x.adresse == adr) r = &x;
    if (!r) return E_FAIL;
    if (!lesen && groesse == 3 && bef == 0x00)
        g_register[adr] = (uint16_t)(((wert & 0xFF) << 8) | (wert >> 8));
    if (lesen) {
        uint8_t antwort = 0;
        const uint16_t reg = g_register[adr];
        if (groesse == 2 && bef == 0x81) {
            if (reg >= 0x1000 && reg < 0x1010 && (size_t)(reg - 0x1000) < r->name.size())
                antwort = (uint8_t)r->name[reg - 0x1000];
            if (reg == 0x1C02) antwort = r->leds;
        }
        aus[0] = antwort;
    }
    return S_OK;
}

HMODULE aufz_LoadLibraryA(LPCSTR name) {
    if (std::strstr(name, "PawnIO")) {
        const bool erster = std::strchr(name, '\\') != nullptr && !std::strstr(name, "dependencies");
        if (!ram.dll) { if (erster) Zeile("  PawnIOLib.dll fehlt"); return NULL; }
        Zeile("  lade PawnIOLib.dll");
        return FALSCHE_DLL;
    }
    return ::LoadLibraryA(name);
}
FARPROC aufz_GetProcAddress(HMODULE m, LPCSTR name) {
    if (m != FALSCHE_DLL) return ::GetProcAddress(m, name);
    if (!std::strcmp(name, "pawnio_open"))    return (FARPROC)P_Open;
    if (!std::strcmp(name, "pawnio_load"))    return (FARPROC)P_Load;
    if (!std::strcmp(name, "pawnio_execute")) return (FARPROC)P_Exec;
    if (!std::strcmp(name, "pawnio_close"))   return (FARPROC)P_Close;
    return NULL;
}
BOOL aufz_FreeLibrary(HMODULE m) {
    if (m == FALSCHE_DLL) { Zeile("  entlade PawnIOLib.dll"); return TRUE; }
    return ::FreeLibrary(m);
}
