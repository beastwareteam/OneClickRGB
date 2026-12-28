#define _CRT_SECURE_NO_WARNINGS
#include "kern/smbus.h"

// Helper to get exe directory as narrow string
std::string GetExeDirA() {
    char path[MAX_PATH];
    GetModuleFileNameA(NULL, path, MAX_PATH);
    std::string dir(path);
    size_t pos = dir.find_last_of("\\/");
    return pos != std::string::npos ? dir.substr(0, pos) : ".";
}

const wchar_t* Smbus::Oeffne() {
    const std::string exeDir = GetExeDirA();

    // Nur mit vollem Pfad: ohne Ordner sucht Windows auch im Arbeitsverzeichnis, und
    // was dort liegt, liefe mit den Rechten des Dienstes.
    for (const auto& path : { exeDir + "\\PawnIOLib.dll", exeDir + "\\dependencies\\PawnIO\\PawnIOLib.dll" }) {
        dll_ = LoadLibraryA(path.c_str());
        if (dll_) break;
    }
    if (!dll_) return L"PawnIOLib.dll not found";

    auto auf  = (pawnio_open_t)GetProcAddress(dll_, "pawnio_open");
    auto lade = (pawnio_load_t)GetProcAddress(dll_, "pawnio_load");
    exec_ = (pawnio_execute_t)GetProcAddress(dll_, "pawnio_execute");
    zu_   = (pawnio_close_t)GetProcAddress(dll_, "pawnio_close");
    if (!auf || !lade || !exec_ || !zu_) { Schliesse(); return L""; }

    HANDLE h = NULL;
    if (auf(&h) != S_OK) { Schliesse(); return L"PawnIO driver not running"; }
    griff_ = h;

    HANDLE datei = INVALID_HANDLE_VALUE;
    for (const auto& path : { exeDir + "\\SmbusI801.bin", exeDir + "\\modules\\SmbusI801.bin",
                              exeDir + "\\dependencies\\PawnIO\\modules\\SmbusI801.bin" }) {
        datei = CreateFileA(path.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
        if (datei != INVALID_HANDLE_VALUE) break;
    }
    if (datei == INVALID_HANDLE_VALUE) { Schliesse(); return L"SmbusI801.bin not found"; }

    DWORD size = GetFileSize(datei, NULL);
    std::vector<uint8_t> blob(size);
    ReadFile(datei, blob.data(), size, &size, NULL);
    CloseHandle(datei);

    if (lade(griff_, blob.data(), blob.size()) != S_OK) { Schliesse(); return L"Failed to load SMBus module"; }
    return nullptr;
}

void Smbus::Schliesse() {
    if (griff_) zu_(griff_);
    if (dll_) FreeLibrary(dll_);
    griff_ = NULL;
    dll_ = NULL;
}

int Smbus::Tausche(uint8_t adr, char lesen, uint8_t befehl, int art, i2c_smbus_data& d) {
    ULONG64 in[9] = {adr, (ULONG64)lesen, befehl, (ULONG64)art};
    memcpy(&in[4], &d, sizeof(d));
    ULONG64 out[5] = {0};
    SIZE_T  n = 0;
    const HRESULT hr = exec_(griff_, "ioctl_smbus_xfer", in, 9, out, 5, &n);
    memcpy(&d, &out[0], sizeof(d));
    return hr == S_OK ? 0 : -1;
}

int Smbus::Byte(uint8_t adr) {
    i2c_smbus_data d = {};
    return Tausche(adr, 1, 0, 1, d) < 0 ? -1 : d.byte;
}
void Smbus::Schreibe(uint8_t adr, uint8_t befehl, uint8_t wert) {
    i2c_smbus_data d = {};
    d.byte = wert;
    Tausche(adr, 0, befehl, 2, d);
}
void Smbus::SchreibeWort(uint8_t adr, uint8_t befehl, uint16_t wert) {
    i2c_smbus_data d = {};
    d.word = wert;
    Tausche(adr, 0, befehl, 3, d);
}
uint8_t Smbus::Lies(uint8_t adr, uint8_t befehl) {
    i2c_smbus_data d = {};
    Tausche(adr, 1, befehl, 2, d);
    return d.byte;
}
