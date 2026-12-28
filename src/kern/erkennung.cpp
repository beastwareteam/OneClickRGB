#include "kern/erkennung.h"
#include "kern/geraete.h"

#include <algorithm>
#include <setupapi.h>
#include <tlhelp32.h>
#pragma comment(lib, "setupapi.lib")

namespace erkennung {
namespace {

struct Nummer { uint16_t nr; const char* marke; };

// Hersteller, von denen es beleuchtete USB-Geraete gibt. Chiphersteller stehen mit
// ihren Marken da, denn dieselbe Nummer steckt in Geraeten mehrerer Haeuser.
const Nummer kUsb[] = {
    {0x0B05, "ASUS"},          {0x1038, "SteelSeries"},   {0x3299, "EVision"},      {0x320F, "EVision"},
    {0x1532, "Razer"},         {0x1B1C, "Corsair"},       {0x046D, "Logitech"},     {0x1462, "MSI"},
    {0x0DB0, "MSI"},           {0x1044, "Gigabyte"},      {0x048D, "ITE (u. a. Gigabyte)"},
    {0x26CE, "ASRock"},        {0x264A, "Thermaltake"},   {0x0951, "HyperX / Kingston"},
    {0x03F0, "HP / HyperX"},   {0x2516, "Cooler Master"}, {0x1E71, "NZXT"},         {0x046A, "Cherry"},
    {0x1E7D, "Roccat"},        {0x17EF, "Lenovo"},        {0x31E3, "Wooting"},      {0x0CF2, "ENE (u. a. Lian Li)"},
    {0x3842, "EVGA"},          {0x187C, "Alienware"},     {0x09DA, "A4Tech / Bloody"},
    {0x258A, "SinoWealth (u. a. Glorious)"},              {0x0FD9, "Elgato"},       {0x3282, "Mountain"},
    {0x3402, "HYTE"},          {0x3938, "AOC"},           {0x125F, "ADATA / XPG"},  {0x12CF, "Cougar"},
    {0x145F, "Trust"},         {0x10F5, "Turtle Beach"},  {0x1102, "Creative"},     {0x2F0E, "Fnatic"},
    {0x24F0, "Das Keyboard"},  {0x054C, "Sony"},          {0x1C57, "Zalman"},
};
// Wer die Grafikkarte gebaut hat, nicht wer den Chip.
const Nummer kKarten[] = {
    {0x1043, "ASUS"},     {0x1462, "MSI"},    {0x1458, "Gigabyte"}, {0x3842, "EVGA"},     {0x148C, "PowerColor"},
    {0x1DA2, "Sapphire"}, {0x174B, "Sapphire"}, {0x1682, "XFX"},    {0x1EAE, "XFX"},      {0x19DA, "Zotac"},
    {0x196E, "PNY"},      {0x1569, "Palit"},  {0x10B0, "Gainward"}, {0x7377, "Colorful"}, {0x1B4C, "KFA2 / Galax"},
    {0x1849, "ASRock"},   {0x10DE, "NVIDIA"}, {0x1002, "AMD"},      {0x8086, "Intel"},
};
struct Wort { const char* teil; const char* marke; };
const Wort kBoards[] = {
    {"ASUS", "ASUS"}, {"MICRO-STAR", "MSI"}, {"MSI", "MSI"}, {"GIGABYTE", "Gigabyte"}, {"ASROCK", "ASRock"},
    {"BIOSTAR", "Biostar"}, {"NZXT", "NZXT"}, {"EVGA", "EVGA"},
};
const Wort kRam[] = {
    {"G SKILL", "G.Skill"}, {"G.SKILL", "G.Skill"}, {"GSKILL", "G.Skill"}, {"CORSAIR", "Corsair"}, {"KINGSTON", "Kingston"},
    {"CRUCIAL", "Crucial"}, {"TEAM", "Team Group"}, {"A-DATA", "ADATA / XPG"}, {"ADATA", "ADATA / XPG"}, {"PATRIOT", "Patriot"},
};
// Programmdatei -> Name. Nur wer selbst Licht schreibt und uns also ueberschreibt.
const Wort kProgramme[] = {
    {"LIGHTINGSERVICE.EXE", "ASUS Aura (LightingService)"}, {"ARMOURYCRATE.EXE", "ASUS Armoury Crate"},
    {"OPENRGB.EXE", "OpenRGB"}, {"ICUE.EXE", "Corsair iCUE"}, {"SIGNALRGB.EXE", "SignalRGB"}, {"LGHUB.EXE", "Logitech G HUB"},
    {"STEELSERIESGG.EXE", "SteelSeries GG"}, {"STEELSERIESENGINE.EXE", "SteelSeries Engine"}, {"LEDKEEPER2.EXE", "MSI Mystic Light"},
    {"RGBFUSION.EXE", "Gigabyte RGB Fusion"}, {"NZXT CAM.EXE", "NZXT CAM"}, {"RAZER SYNAPSE 3.EXE", "Razer Synapse"},
    {"RAZERAPPENGINE.EXE", "Razer Synapse"},
};

std::string Gross(std::string s) {
    for (char& c : s) if (c >= 'a' && c <= 'z') c -= 32;
    return s;
}
template <size_t N> const char* Marke(const Nummer (&t)[N], uint16_t nr) {
    for (const auto& e : t) if (e.nr == nr) return e.marke;
    return nullptr;
}
template <size_t N> const char* Marke(const Wort (&t)[N], const std::string& text) {
    const std::string g = Gross(text);
    for (const auto& e : t) if (g.find(e.teil) != std::string::npos) return e.marke;
    return nullptr;
}

// Texte aus Firmware: ohne Rand, ohne Steuerzeichen, begrenzt.
std::string Sauber(std::string s) {
    s.erase(std::remove_if(s.begin(), s.end(), [](char c) { return (unsigned char)c < 32 || c == 127; }), s.end());
    const size_t a = s.find_first_not_of(' '), e = s.find_last_not_of(' ');
    s = a == std::string::npos ? "" : s.substr(a, e - a + 1);
    if (s.size() > 80) {
        size_t n = 80;
        while (n && ((unsigned char)s[n] & 0xC0) == 0x80) n--;   // kein halbes UTF-8-Zeichen
        s.resize(n);
    }
    return s;
}
std::string Utf8(const wchar_t* w) {
    const int n = w ? WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr) : 0;
    if (n <= 1) return "";
    std::string s((size_t)n - 1, 0);
    WideCharToMultiByte(CP_UTF8, 0, w, -1, &s[0], n, nullptr, nullptr);
    return Sauber(s);
}
std::string Kennung(uint16_t a, uint16_t b) {
    char k[12]; snprintf(k, sizeof(k), "%04X:%04X", a, b); return k;
}
std::string Nr(uint16_t a) { char k[8]; snprintf(k, sizeof(k), "%04X", a); return k; }

void LiesUsb(Bestand& b) {
    hid_init();
    hid_device_info* alle = hid_enumerate(0, 0);
    for (auto* d = alle; d; d = d->next)
        b.usb.push_back({ d->vendor_id, d->product_id, d->usage_page, d->usage, Utf8(d->manufacturer_string), Utf8(d->product_string) });
    hid_free_enumeration(alle);
    hid_exit();
    if (b.usb.empty()) b.nichtGelesen.push_back("usb");
}

void LiesKarten(Bestand& b) {
    static const GUID anzeige = { 0x4d36e968, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };
    const HDEVINFO alle = SetupDiGetClassDevsW(&anzeige, NULL, NULL, DIGCF_PRESENT);
    if (alle == INVALID_HANDLE_VALUE) { b.nichtGelesen.push_back("grafikkarte"); return; }
    SP_DEVINFO_DATA g = { sizeof(g) };
    for (DWORD i = 0; SetupDiEnumDeviceInfo(alle, i, &g); i++) {
        wchar_t id[512] = L"", name[256] = L"";   // nullterminiert: gelesen wird ein Zeichen weniger
        if (!SetupDiGetDeviceRegistryPropertyW(alle, &g, SPDRP_HARDWAREID, NULL, (BYTE*)id, sizeof(id) - 2, NULL)) continue;
        unsigned ven = 0, dev = 0, sub = 0;
        if (swscanf_s(id, L"PCI\\VEN_%4x&DEV_%4x&SUBSYS_%8x", &ven, &dev, &sub) != 3) continue;   // virtuelle Anzeigen
        SetupDiGetDeviceRegistryPropertyW(alle, &g, SPDRP_DEVICEDESC, NULL, (BYTE*)name, sizeof(name) - 2, NULL);
        b.karten.push_back({ Utf8(name), (uint16_t)ven, (uint16_t)dev, (uint16_t)(sub & 0xFFFF), (uint16_t)(sub >> 16) });
    }
    SetupDiDestroyDeviceInfoList(alle);
}

void LiesProgramme(Bestand& b) {
    const HANDLE bild = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (bild == INVALID_HANDLE_VALUE) { b.nichtGelesen.push_back("programme"); return; }
    PROCESSENTRY32W p = { sizeof(p) };
    for (BOOL da = Process32FirstW(bild, &p); da; da = Process32NextW(bild, &p)) {
        const std::string datei = Gross(Utf8(p.szExeFile));
        for (const auto& e : kProgramme)
            if (datei == e.teil && std::find(b.programme.begin(), b.programme.end(), e.marke) == b.programme.end())
                b.programme.push_back(e.marke);
    }
    CloseHandle(bild);
}

// Der Lichtchip eines Mainboards haengt am USB und meldet sich dort als eigenes Geraet.
bool IstBoardChip(const std::string& board, const Usb& u) {
    if (board == "ASUS")     return u.vid == Devices::ASUS_VID && u.seite == Devices::ASUS_USAGE_PAGE;
    if (board == "MSI")      return (u.vid == 0x1462 || u.vid == 0x0DB0) && Gross(u.name).find("MYSTIC LIGHT") != std::string::npos;
    if (board == "Gigabyte") return u.vid == 0x048D;
    if (board == "ASRock")   return u.vid == 0x26CE;
    return false;
}

} // namespace

bool LiesSmbios(const uint8_t* d, size_t n, Bestand& b) {
    if (n < 8) return false;
    uint32_t laenge; memcpy(&laenge, d + 4, 4);
    if (laenge > n - 8) return false;
    const uint8_t *p = d + 8, *ende = p + laenge;
    bool etwas = false;
    while (ende - p >= 4 && p[1] >= 4 && p[1] <= ende - p) {
        const uint8_t art = p[0], len = p[1];
        // Hinter dem festen Teil stehen die Texte, jeder mit 0 beendet, das Ende doppelt.
        const uint8_t* t = p + len;
        std::vector<std::string> texte;
        while (t < ende && *t) {
            const uint8_t* e = std::find(t, ende, (uint8_t)0);
            std::string s(t, e);
            for (char& c : s) if ((unsigned char)c > 126) c = '?';   // SMBIOS kennt keinen Zeichensatz
            texte.push_back(Sauber(s));
            t = e == ende ? ende : e + 1;
        }
        auto text = [&](size_t stelle) -> std::string {
            const size_t i = stelle < len ? p[stelle] : 0;
            return i && i <= texte.size() ? texte[i - 1] : "";
        };
        if (art == 2 && b.boardName.empty()) { b.boardHersteller = text(4); b.boardName = text(5); etwas = true; }
        if (art == 17 && len > 0x1A && (p[0x0C] | p[0x0D])) {        // Groesse 0: Steckplatz leer
            b.ram.push_back({ text(0x17), text(0x1A), p[0x12] });
            etwas = true;
        }
        if (art == 127) break;
        if (texte.empty()) t++;                    // ohne Texte stehen trotzdem zwei Nullen
        if (ende - t < 1) break;
        p = t + 1;
    }
    return etwas;
}

Bestand Lies() {
    Bestand b;
    LiesUsb(b);
    const DWORD rsmb = 0x52534D42;   // 'RSMB'
    std::vector<uint8_t> d(GetSystemFirmwareTable(rsmb, 0, NULL, 0));
    if (d.empty() || GetSystemFirmwareTable(rsmb, 0, d.data(), (DWORD)d.size()) != d.size() || !LiesSmbios(d.data(), d.size(), b))
        b.nichtGelesen.push_back("mainboard");
    if (b.ram.empty()) b.nichtGelesen.push_back("ram");
    LiesKarten(b);
    LiesProgramme(b);
    return b;
}

std::vector<Fund> Ordne(const Bestand& b) {
    std::vector<Fund> l;

    // Das Mainboard nimmt seinen Lichtchip mit, sonst staende es zweimal da.
    const char* bm = Marke(kBoards, b.boardHersteller);
    const std::string board = bm ? bm : "";
    std::vector<std::string> chips;
    bool aura = false;
    for (const auto& u : b.usb) {
        const std::string k = Kennung(u.vid, u.pid);
        if (!IstBoardChip(board, u)) continue;
        if (std::find(chips.begin(), chips.end(), k) == chips.end()) chips.push_back(k);
        if (u.vid == Devices::ASUS_VID && u.pid == Devices::ASUS_AURA_PID) aura = true;
    }
    if (!b.boardName.empty() || !b.boardHersteller.empty()) {
        Fund f{ "mainboard", bm ? board : b.boardHersteller, b.boardName, "", bm ? Stand::Marke : Stand::Offen };
        for (const auto& k : chips) f.kennung += (f.kennung.empty() ? "" : ", ") + k;
        if (aura) { f.stand = Stand::Gesteuert; f.geraet = "aura"; }
        l.push_back(f);
    }

    // Ein USB-Geraet meldet meist mehrere Teile; hier zaehlt es einmal.
    std::vector<std::string> gesehen;
    for (const auto& u : b.usb) {
        const std::string k = Kennung(u.vid, u.pid);
        if (!u.vid || std::find(chips.begin(), chips.end(), k) != chips.end() || std::find(gesehen.begin(), gesehen.end(), k) != gesehen.end()) continue;
        gesehen.push_back(k);
        const char* m = Marke(kUsb, u.vid);
        Fund f{ "usb", m ? m : u.hersteller, u.name, k, m ? Stand::Marke : Stand::Offen };
        // Dieselben Bedingungen, unter denen der Kern das Geraet oeffnet.
        const char* g = nullptr;
        for (const auto& v : b.usb) {
            if (v.vid != u.vid || v.pid != u.pid) continue;
            if (v.vid == Devices::ASUS_VID && v.pid == Devices::ASUS_AURA_PID && v.seite == Devices::ASUS_USAGE_PAGE) g = "aura";
            if (v.vid == Devices::EVISION_VID && v.pid == Devices::EVISION_PID && v.seite == Devices::EVISION_USAGE_PAGE) g = "tastatur";
            if (v.vid == Devices::STEELSERIES_VID && v.pid == Devices::RIVAL_600_PID) g = "maus";
            if (f.name.empty()) f.name = v.name;
            if (v.seite == 0x59) f.stand = Stand::Windows;      // HID-Seite "Lighting and Illumination"
        }
        if (g) { f.stand = Stand::Gesteuert; f.geraet = g; }
        l.push_back(f);
    }

    for (const auto& r : b.ram) {
        const char* m = Marke(kRam, r.hersteller);
        Fund f{ "ram", m ? m : r.hersteller, r.teil, r.typ == 0x22 ? "DDR5" : r.typ == 0x1A ? "DDR4" : "", m ? Stand::Marke : Stand::Offen };
        // Der Treiber kennt G.Skill mit DDR5. Ob die Riegel LEDs haben, sagt erst seine Antwort.
        if (m && !strcmp(m, "G.Skill") && r.typ == 0x22) { f.stand = Stand::Gesteuert; f.geraet = "ram"; }
        auto da = std::find_if(l.begin(), l.end(), [&](const Fund& x) {
            return !strcmp(x.art, "ram") && x.marke == f.marke && x.name == f.name && x.kennung == f.kennung; });
        if (da != l.end()) da->anzahl++; else l.push_back(f);
    }

    for (const auto& k : b.karten) {
        const char* m = Marke(kKarten, k.hersteller);
        l.push_back({ "grafikkarte", m ? m : Nr(k.hersteller), k.name, Kennung(k.chip, k.geraet) + " " + Kennung(k.hersteller, k.modell),
                      m ? Stand::Marke : Stand::Offen });
    }
    std::stable_sort(l.begin(), l.end(), [](const Fund& x, const Fund& y) { return x.stand < y.stand; });
    return l;
}

Anwesend Suche(const Bestand& b, const std::vector<Fund>& funde, const std::string& geraet) {
    // Die Lichtkante ist ein Teil der Tastatur und meldet sich nicht selbst.
    const std::string wer = geraet == "kante" ? "tastatur" : geraet;
    for (const auto& f : funde) {
        if (wer != f.geraet) continue;
        const bool mitMarke = f.name.compare(0, f.marke.size(), f.marke) != 0;
        return { 1, Sauber(mitMarke ? f.marke + " " + f.name : f.name), f.kennung };
    }
    const char* quelle = wer == "ram" ? "ram" : "usb";
    const bool blind = std::find(b.nichtGelesen.begin(), b.nichtGelesen.end(), quelle) != b.nichtGelesen.end();
    return { blind ? -1 : 0, "", "" };
}

bool RamFremd(const Bestand& b) {
    if (b.ram.empty()) return false;
    for (const auto& f : Ordne(b)) if (!strcmp(f.geraet, "ram")) return false;
    return true;
}

} // namespace erkennung
