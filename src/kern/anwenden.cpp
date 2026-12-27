#define _CRT_SECURE_NO_WARNINGS
#include "kern/geraete.h"

static Ergebnis Gesendet(bool ok) { return ok ? Ergebnis::Gesendet : Ergebnis::Fehler; }
static Ergebnis Gelesen(bool ok, bool antwort) {
    return ok ? Ergebnis::Bestaetigt : antwort ? Ergebnis::Abweichung : Ergebnis::Fehler;
}
// Vorbelegung: jedes gewaehlte Geraet traegt "wert", jedes andere NichtGewaehlt.
static Anwendebefund Vorgabe(const Lichtstand& st, Ergebnis wert) {
    const Ergebnis n = Ergebnis::NichtGewaehlt;
    Anwendebefund b;
    b.aura = st.enableAura ? wert : n;         b.maus  = st.enableMouse ? wert : n;
    b.tastatur = st.enableKeyboard ? wert : n; b.kante = st.enableEdge ? wert : n;
    b.ram = st.enableRAM ? wert : n;
    return b;
}

Lichtstand LichtstandAus(const RGBConfig& cfg) {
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
// DRY-RUN GUARD
//
// --dry-run has to reach every writing path, not just ApplyColors. It used to
// be parsed only at line ~4794, i.e. *after* --probe, --kbdump, --kbtest,
// --kbmode* and --mouse-zones-test had already run and returned, so
// "--dry-run --kbmode-sweep" stamped 21 mode bytes into the keyboard flash.
//
// The flag is now the first thing WinMain reads, and every public device
// setter asks this guard before it opens a handle - so a path added later
// cannot quietly bypass it.
//
// Returns false ("nothing was verified"), never true: a dry run proves
// nothing about the hardware, and claiming success for a write that never
// left the process is exactly the blind success CLAUDE.md rule 1 forbids.
//=============================================================================

bool Geraete::DryRunSkip(const wchar_t* what) {
    if (!trockenlauf) return false;
    wchar_t buf[160];
    swprintf(buf, 160, L"[DRY] %s: kein Write gesendet", what);
    Melde(buf);
    return true;
}

//=============================================================================
// FULL SYSTEM RESET (after standby/resume)
//=============================================================================

void Geraete::FullHIDReset(bool enableRAM) {
    if (DryRunSkip(L"HID-Reset")) return;

    Melde(L"Resetting all RGB devices...");

    std::lock_guard<std::mutex> ioLock(io);

    // === 1. Reset ASUS Aura (HID) ===
    hid_exit();
    Sleep(500);
    if (hid_init() != 0) {
        Melde(L"[ERROR] HID init failed");
        return;
    }
    Sleep(200);

    // Open ASUS Aura device
    hid_device* dev = nullptr;
    struct hid_device_info* devs = hid_enumerate(Devices::ASUS_VID, Devices::ASUS_AURA_PID);
    for (auto* cur = devs; cur; cur = cur->next) {
        if (cur->usage_page == Devices::ASUS_USAGE_PAGE) {
            dev = hid_open_path(cur->path);
            break;
        }
    }
    hid_free_enumeration(devs);

    if (dev) {
        uint8_t buf[65];

        // Request Config Table (0xB0)
        memset(buf, 0, sizeof(buf));
        buf[0x00] = 0xEC;
        buf[0x01] = 0xB0;
        hid_write(dev, buf, 65);
        hid_read_timeout(dev, buf, 65, 500);
        Sleep(20);

        // SetGen1 - Required before Direct Mode
        memset(buf, 0, sizeof(buf));
        buf[0x00] = 0xEC;
        buf[0x01] = 0x52;
        buf[0x02] = 0x53;
        buf[0x03] = 0x00;
        buf[0x04] = 0x01;
        hid_write(dev, buf, 65);
        Sleep(50);

        // Switch all channels to Direct Mode (0x35 with mode 0xFF)
        for (int ch = 0; ch < 8; ch++) {
            memset(buf, 0, sizeof(buf));
            buf[0x00] = 0xEC;
            buf[0x01] = 0x35;
            buf[0x02] = ch;
            buf[0x03] = 0x00;
            buf[0x04] = 0x00;
            buf[0x05] = 0xFF;
            hid_write(dev, buf, 65);
            Sleep(5);
        }

        hid_close(dev);
        Melde(L"ASUS Aura reset OK");
    } else {
        Melde(L"[WARN] ASUS Aura not found");
    }

    hid_exit();

    // === 2. Reset G.Skill RAM (SMBus) ===
    // G.Skill RAM uses SMBus, not HID - reset separately
    if (enableRAM) {
        Melde(L"Resetting G.Skill RAM...");
        // Brief reset pulse: turn off, wait, then ApplyColors will set correct color
        SetGSkillRAM(0, 0, 0);
        Sleep(100);
        Melde(L"G.Skill RAM reset OK");
    }
}

void Geraete::ApplyColors(const Lichtstand& st) {
    if (applying.exchange(true)) return;

    // Copy values to local vars to avoid thread issues
    uint8_t r = st.red;
    uint8_t g = st.green;
    uint8_t b = st.blue;
    bool doAura = st.enableAura;
    bool doMouse = st.enableMouse;
    bool doKeyboard = st.enableKeyboard;
    bool doEdge = st.enableEdge;
    bool doRAM = st.enableRAM;
    int kbMode = st.kbMode;
    int brightness = st.brightness;
    int speed = st.speed;
    int edgeMode = st.edgeMode;
    bool dryRun = trockenlauf;
    befund = Vorgabe(st, dryRun ? Ergebnis::Trocken : Ergebnis::Unbekannt);

    Loesche();

    if (dryRun) {
        Melde(L"=== DRY RUN MODE ===");
    }
    Melde(L"=== Applying RGB Settings ===");

    wchar_t buf[128];
    swprintf(buf, 128, L"Color: #%02X%02X%02X", r, g, b);
    Melde(buf);

    // Skip hardware communication in dry-run mode
    if (dryRun) {
        if (doAura) Melde(L"[DRY] ASUS Aura: skipped");
        if (doMouse) Melde(L"[DRY] SteelSeries: skipped");
        if (doKeyboard) {
            swprintf(buf, 128, L"[DRY] Keyboard mode %d: skipped", kbMode);
            Melde(buf);
        }
        if (doEdge) Melde(L"[DRY] Edge LEDs: skipped");
        if (doRAM) Melde(L"[DRY] G.Skill RAM: skipped");
        Melde(L"=== DRY RUN Complete ===");
        applying = false;
        return;
    }

    {
        std::lock_guard<std::mutex> ioLock(io);

        hid_init();

        // Deterministic adapter order.
        //
        // Every setter's bool is collected instead of dropped. It used to be
        // discarded for all five devices, so "=== Done! ===" printed even when
        // the line right above it said "Edge ABWEICHUNG" or "Keyboard MISMATCH"
        // - the final line of the log contradicted the finding two lines up, and
        // the final line is the one people read. Same class of bug as reporting
        // an unverified write as success (CLAUDE.md rule 1), one level up.
        //
        // What the bool means differs per device and the wording below keeps
        // that apart: keyboard and edge read the value back and compare, so
        // theirs is "verified". Aura, mouse and RAM only report that the write
        // was handed to the device - their read-back verification is Phase 1 of
        // the remediation plan and is not done yet.
        const wchar_t* failedUnverified[3] = {nullptr, nullptr, nullptr};
        int nFailedUnverified = 0;
        const wchar_t* failedVerified[2] = {nullptr, nullptr};
        int nFailedVerified = 0;

        if (doAura) {
            const bool ok = SetAsusAura(r, g, b);
            befund.aura = Gesendet(ok);
            if (!ok) failedUnverified[nFailedUnverified++] = L"ASUS Aura";
        }
        if (doMouse) {
            const bool ok = SetSteelSeries(r, g, b);
            befund.maus = Gesendet(ok);
            if (!ok) failedUnverified[nFailedUnverified++] = L"SteelSeries";
        }
        if (doKeyboard) {
            const bool ok = SetEVisionKeyboard(r, g, b, kbMode, brightness, speed);
            befund.tastatur = Gelesen(ok, tastaturBefund.valid);
            if (!ok)
                failedVerified[nFailedVerified++] = L"Tastatur";
        }
        if (doEdge) {
            const bool ok = SetEVisionEdge(r, g, b, edgeMode, (uint8_t)brightness, (uint8_t)speed);
            befund.kante = Gelesen(ok, kantenBefund.valid);
            if (!ok)
                failedVerified[nFailedVerified++] = L"Edge";
        }
        if (doRAM) {
            const bool ok = SetGSkillRAM(r, g, b);
            befund.ram = Gesendet(ok);
            if (!ok) failedUnverified[nFailedUnverified++] = L"G.Skill RAM";
        }

        hid_exit();

        if (nFailedVerified == 0 && nFailedUnverified == 0) {
            Melde(L"=== Done! ===");
        } else {
            wchar_t line[256];
            if (nFailedVerified > 0) {
                std::wstring names = failedVerified[0];
                for (int i = 1; i < nFailedVerified; i++) names += L", " + std::wstring(failedVerified[i]);
                swprintf(line, 256, L"=== NICHT VERIFIZIERT: %s ===", names.c_str());
                Melde(line);
            }
            if (nFailedUnverified > 0) {
                std::wstring names = failedUnverified[0];
                for (int i = 1; i < nFailedUnverified; i++) names += L", " + std::wstring(failedUnverified[i]);
                swprintf(line, 256, L"=== FEHLGESCHLAGEN: %s ===", names.c_str());
                Melde(line);
            }
            Melde(L"=== Mit Abweichungen beendet - Details oben ===");
        }
    }

    applying = false;
}

//=============================================================================
// ECHTES AUSSCHALTEN
//
// Es gab zwei verschiedene Vorstellungen von "aus", und die schwaechere sass am
// Knopf:
//
//   * Der Aus-Knopf setzte die Farbe auf 0,0,0 und liess Modus und Helligkeit
//     stehen. Bei jedem Nicht-Statik-Effekt (Spektrum, Regenbogen, Welle) ist
//     die Farbe aber gar nicht das, was die Firmware zeichnet - die Animation
//     lief weiter, und der Knopf sah kaputt aus.
//   * Der Suspend-Zweig kannte das echte Aus: EDGE_MODE_OFF und Helligkeit 0.
//
// ApplyLightsOff ist jetzt der eine Weg, den beide gehen. Zwei Fassungen
// derselben Sache laufen auseinander, sobald jemand nur eine pflegt.
//
// ignoreOverride=true bei Aura: "aus" ist kein Farbwunsch, sondern ein Zustand
// (siehe ResolveChannelColor in channel_config.h).
//
// Gemeldet wird nur, was zurueckgelesen wurde. Tastatur und Edge koennen das,
// Aura, Maus und RAM nicht - deren Zeilen sagen "geschrieben", nie "verifiziert"
// (Projektregel 1).
//=============================================================================

// lockTimeoutMs < 0 wartet auf den Geraetemutex, >= 0 gibt nach dieser Frist auf.
//
// Die Frist ist fuer die Nachrichtenzweige da (Standby, Herunterfahren).
// Windows gibt einem PBT_APMSUSPEND rund zwei Sekunden; haelt gerade ein Apply
// den Mutex, wuerde blockierendes Warten die Nachrichtenschleife anhalten und
// der Rechner schliefe mitten in unserem Write ein. Lieber melden, dass es
// nicht ging, als es zu erzwingen.
bool Geraete::ApplyLightsOff(const Lichtstand& st, int lockTimeoutMs) {
    if (DryRunSkip(L"Beleuchtung aus")) {
        befund = Vorgabe(st, Ergebnis::Trocken);
        return false;
    }

    bool kbOk = true, edgeOk = true;
    int  unverifiedTried = 0, unverifiedAcked = 0;

    std::unique_lock<std::mutex> ioLock(io, std::defer_lock);
    if (lockTimeoutMs < 0) {
        ioLock.lock();
    } else {
        const ULONGLONG deadline = GetTickCount64() + (ULONGLONG)lockTimeoutMs;
        while (!ioLock.try_lock()) {
            if (GetTickCount64() >= deadline) {
                Melde(L"=== Aus NICHT ausgeführt: Gerät belegt (Frist abgelaufen) ===");
                LogDebug("[lightsoff] device mutex busy - nothing was written");
                return false;
            }
            Sleep(20);
        }
    }

    befund = Vorgabe(st, Ergebnis::Unbekannt);
    {
        hid_init();

        if (st.enableAura) {
            unverifiedTried++;
            const bool ok = SetAsusAura(0, 0, 0, /*ignoreOverride*/ true);
            befund.aura = Gesendet(ok);
            if (ok) unverifiedAcked++;
        }
        if (st.enableMouse) {
            unverifiedTried++;
            const bool ok = SetSteelSeries(0, 0, 0);
            befund.maus = Gesendet(ok);
            if (ok) unverifiedAcked++;
        }
        if (st.enableKeyboard) {
            // KB_MODE_STATIC statt eines undokumentierten "Aus"-Modusbytes:
            // ausserhalb belegter Werte wird nicht geschrieben (Projektregel 2).
            // Ob Helligkeit 0 die Tastatur wirklich dunkel schaltet, sagt der
            // Read-back im Setter - nicht diese Zeile.
            kbOk = SetEVisionKeyboard(0, 0, 0, KB_MODE_STATIC, 0, st.speed);
            befund.tastatur = Gelesen(kbOk, tastaturBefund.valid);
        }
        if (st.enableEdge) {
            edgeOk = SetEVisionEdge(0, 0, 0, EDGE_MODE_OFF, 0, 0);
            befund.kante = Gelesen(edgeOk, kantenBefund.valid);
        }
        if (st.enableRAM) {
            unverifiedTried++;
            const bool ok = SetGSkillRAM(0, 0, 0);
            befund.ram = Gesendet(ok);
            if (ok) unverifiedAcked++;
        }

        hid_exit();
    }

    const bool verified = kbOk && edgeOk;

    if (verified) {
        Melde(L"=== Aus verifiziert (Tastatur und Edge zur\u00FCckgelesen) ===");
    } else {
        std::wstring names;
        if (!kbOk)   names = L"Tastatur";
        if (!edgeOk) names += (names.empty() ? L"Edge" : L", Edge");
        wchar_t line[192];
        swprintf(line, 192, L"=== Aus NICHT verifiziert: %s ===", names.c_str());
        Melde(line);
    }

    if (unverifiedTried > 0) {
        wchar_t line[192];
        swprintf(line, 192,
                 L"Aura/Maus/RAM: %d/%d geschrieben (ohne Read-back - nicht verifiziert)",
                 unverifiedAcked, unverifiedTried);
        Melde(line);
    }

    return verified;
}
