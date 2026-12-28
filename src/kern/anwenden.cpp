#define _CRT_SECURE_NO_WARNINGS
#include "kern/geraete.h"

const Teil Geraete::teile[5] = {
    {"aura", "ASUS Aura", L"ASUS Aura", L"ASUS Aura", L"ASUS Aura",
     &Lichtstand::enableAura, &Anwendebefund::aura, false, nullptr, 0, &Geraete::AuraTreiber},
    {"maus", "SteelSeries Rival 600", L"SteelSeries", L"SteelSeries", L"SteelSeries",
     &Lichtstand::enableMouse, &Anwendebefund::maus, false, nullptr, 0, &Geraete::MausTreiber},
    // KB_MODE_STATIC statt eines undokumentierten "Aus"-Modusbytes: ausserhalb belegter
    // Werte wird nicht geschrieben (Projektregel 2). Ob Helligkeit 0 die Tastatur wirklich
    // dunkel schaltet, sagt das Zuruecklesen - nicht diese Zeile.
    {"tastatur", "EVision-Tastatur", L"Tastatur", L"EVision Keyboard", L"Keyboard mode ",
     &Lichtstand::enableKeyboard, &Anwendebefund::tastatur, true, &Lichtstand::kbMode, KB_MODE_STATIC, &Geraete::TastaturTreiber},
    {"kante", "Tastatur-Kante", L"Edge", L"EVision Edge", L"Edge LEDs",
     &Lichtstand::enableEdge, &Anwendebefund::kante, true, &Lichtstand::edgeMode, EDGE_MODE_OFF, &Geraete::KanteTreiber},
    {"ram", "G.Skill RAM", L"G.Skill RAM", L"G.Skill RAM", L"G.Skill RAM",
     &Lichtstand::enableRAM, &Anwendebefund::ram, false, nullptr, 0, &Geraete::RamTreiber},
};

// Vorbelegung: jedes gewaehlte Geraet traegt "wert", jedes andere NichtGewaehlt.
static Anwendebefund Vorgabe(const Lichtstand& st, Ergebnis wert) {
    Anwendebefund b;
    for (const auto& t : Geraete::teile) b.*t.erg = st.*t.an ? wert : Ergebnis::NichtGewaehlt;
    return b;
}
static bool Gut(Ergebnis e) { return e == Ergebnis::Bestaetigt || e == Ergebnis::Gesendet; }

static treiber::Auftrag Leuchte(const Teil& t, const Lichtstand& st) {
    return {{st.red, st.green, st.blue}, t.modus ? st.*t.modus : (uint8_t)0, st.brightness, st.speed};
}
static treiber::Auftrag Dunkel(const Teil& t, const Lichtstand& st) {
    return {{0, 0, 0}, t.modusAus, 0, st.speed, true};
}

// Der Treiber entsteht vor der Frage nach dem Probelauf: er verwirft den letzten Befund.
Ergebnis Geraete::Schreibe(const Teil& t, const treiber::Auftrag& a) {
    auto treiber = (this->*t.neu)();
    if (DryRunSkip(t.probe)) return Ergebnis::Trocken;
    return treiber::Fahre(*treiber, a);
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
    hid_device* dev = SucheAura();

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

    const bool dryRun = trockenlauf;
    befund = Vorgabe(st, dryRun ? Ergebnis::Trocken : Ergebnis::Unbekannt);

    Loesche();

    if (dryRun) {
        Melde(L"=== DRY RUN MODE ===");
    }
    Melde(L"=== Applying RGB Settings ===");

    wchar_t buf[128];
    swprintf(buf, 128, L"Color: #%02X%02X%02X", st.red, st.green, st.blue);
    Melde(buf);

    // Skip hardware communication in dry-run mode
    if (dryRun) {
        for (const auto& t : teile) {
            if (!(st.*t.an)) continue;
            std::wstring zeile = std::wstring(L"[DRY] ") + t.probeAlle;
            if (t.an == &Lichtstand::enableKeyboard) zeile += std::to_wstring(st.kbMode);
            Melde((zeile + L": skipped").c_str());
        }
        Melde(L"=== DRY RUN Complete ===");
        applying = false;
        return;
    }

    {
        std::lock_guard<std::mutex> ioLock(io);

        hid_init();

        // Deterministic adapter order.
        //
        // Every result is collected instead of dropped: "=== Done! ===" used to
        // print even when the line right above it said "Edge ABWEICHUNG", and the
        // final line is the one people read.
        //
        // What success means differs per device and the wording below keeps that
        // apart: keyboard and edge read the value back and compare, so theirs is
        // "verified". Aura, mouse and RAM only report that the write was handed to
        // the device.
        std::wstring nichtVerifiziert, fehlgeschlagen;
        for (const auto& t : teile) {
            if (!(st.*t.an)) continue;
            const Ergebnis e = Schreibe(t, Leuchte(t, st));
            befund.*t.erg = e;
            if (Gut(e)) continue;
            std::wstring& namen = t.ruecklesbar ? nichtVerifiziert : fehlgeschlagen;
            namen += (namen.empty() ? L"" : L", ") + std::wstring(t.kurz);
        }

        hid_exit();

        if (nichtVerifiziert.empty() && fehlgeschlagen.empty()) {
            Melde(L"=== Done! ===");
        } else {
            if (!nichtVerifiziert.empty()) Melde((L"=== NICHT VERIFIZIERT: " + nichtVerifiziert + L" ===").c_str());
            if (!fehlgeschlagen.empty()) Melde((L"=== FEHLGESCHLAGEN: " + fehlgeschlagen + L" ===").c_str());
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
// Auftrag::aus: "aus" ist kein Farbwunsch, sondern ein Zustand (siehe
// ResolveChannelColor in channel_config.h).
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

    std::wstring nichtVerifiziert;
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

        for (const auto& t : teile) {
            if (!(st.*t.an)) continue;
            const Ergebnis e = Schreibe(t, Dunkel(t, st));
            befund.*t.erg = e;
            if (!t.ruecklesbar) {
                unverifiedTried++;
                if (Gut(e)) unverifiedAcked++;
            } else if (!Gut(e)) {
                nichtVerifiziert += (nichtVerifiziert.empty() ? L"" : L", ") + std::wstring(t.kurz);
            }
        }

        hid_exit();
    }

    const bool verified = nichtVerifiziert.empty();
    if (verified) Melde(L"=== Aus verifiziert (Tastatur und Edge zur\u00FCckgelesen) ===");
    else Melde((L"=== Aus NICHT verifiziert: " + nichtVerifiziert + L" ===").c_str());

    if (unverifiedTried > 0) {
        wchar_t line[192];
        swprintf(line, 192,
                 L"Aura/Maus/RAM: %d/%d geschrieben (ohne Read-back - nicht verifiziert)",
                 unverifiedAcked, unverifiedTried);
        Melde(line);
    }

    return verified;
}
