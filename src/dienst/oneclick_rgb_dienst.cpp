/**
 * OneClickRGBDienst - der einzige Teil von OneClickRGB, der dauerhaft Geraete
 * anspricht. Laeuft mit Adminrechten und ohne sichtbares Fenster, haelt den
 * eingestellten Lichtstand und nimmt Anfragen ueber eine lokale Pipe an
 * (docs\Dienst_Schnittstelle.md).
 *
 *   --dry-run   nichts geht an Geraete, nichts wird gespeichert; eigene Pipe
 *               "OneClickRGB_Probe", damit er neben einem echten Dienst laeuft
 *
 *   --einrichten [--fuer=<SID>]   kopiert sich nach "Programme", legt die geplante
 *               Aufgabe an und startet sie; --entfernen macht das rueckgaengig.
 *               Beides braucht Adminrechte. Aus dem Zielordner gerufen, raeumt der
 *               Installer die Dateien; --auch-daten nimmt die Einstellungen mit. Mit --dry-run unter eigenem Namen
 *               und in einem Probeordner
 *
 * Rueckgabe: 0 beendet, 1 Pipe nicht moeglich, 3 Dienst oder Messung laeuft
 * schon, 4 ein aelteres OneClickRGB laeuft und wuerde dazwischenschreiben;
 * ab 10 Einrichtung gescheitert (aufgabe.h).
 */
#define _CRT_SECURE_NO_WARNINGS
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "dienst/aufgabe.h"
#include "dienst/pipe.h"
#include "dienst/steuerung.h"
#include "cli_args.h"

static Steuerung*  g_steuerung = nullptr;
static bool        g_schlief = false;     // ein echter Standby wurde gesehen
static ULONGLONG   g_letztesSchlafen = 0;

enum { UHR_AUFWACHEN = 1 };

// Alle Energie-Nachrichten kommen in diesem einen Faden an. Standby und Aufwachen
// melden sich mehrfach; die Uhr fasst das Aufwachen zu einem Reset zusammen.
static LRESULT CALLBACK Nachricht(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_POWERBROADCAST:
        if (w == PBT_APMSUSPEND) {
            const ULONGLONG jetzt = GetTickCount64();
            if (g_letztesSchlafen && jetzt - g_letztesSchlafen < 5000) return TRUE;
            g_letztesSchlafen = jetzt;
            g_schlief = true;
            KillTimer(h, UHR_AUFWACHEN);
            LogDebug("[dienst] Standby - Beleuchtung aus");
            g_steuerung->Schlafen();
        } else if (w == PBT_APMRESUMEAUTOMATIC || w == PBT_APMRESUMESUSPEND) {
            // RESUMESUSPEND folgt erst, wenn jemand die Maschine anfasst, auch
            // Stunden spaeter. Dann ist der Reset laengst gelaufen.
            if (g_schlief) SetTimer(h, UHR_AUFWACHEN, 3000, nullptr);
        }
        return TRUE;
    case WM_TIMER:
        if (w == UHR_AUFWACHEN) {
            KillTimer(h, UHR_AUFWACHEN);
            g_schlief = false;
            g_letztesSchlafen = 0;
            LogDebug("[dienst] aufgewacht - Geraete werden neu eingestellt");
            g_steuerung->Aufgewacht();
        }
        return 0;
    case WM_ENDSESSION:
        if (w) { LogDebug("[dienst] Abmeldung - Beleuchtung aus"); g_steuerung->Schlafen(); }
        return 0;
    case WM_CLOSE:
        DestroyWindow(h);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR lpCmdLine, int) {
    const bool trocken = cli::Find(lpCmdLine, "--dry-run").present;
    const bool einrichten = cli::Find(lpCmdLine, "--einrichten").present;
    if (einrichten || cli::Find(lpCmdLine, "--entfernen").present) {
        const aufgabe::Ort ort = trocken ? aufgabe::Probe() : aufgabe::Echt();
        if (!einrichten) return aufgabe::Entferne(ort, cli::Find(lpCmdLine, "--auch-daten").present);
        const cli::Flag fuer = cli::Find(lpCmdLine, "--fuer");
        return aufgabe::Richte(ort, fuer.hasValue ? std::wstring(fuer.value.begin(), fuer.value.end()) : aufgabe::EigeneSid());
    }
    // Ein Benutzer ohne Adminrechte darf unter "Programme" nichts schreiben. Sein Dienst
    // laeuft dann aber auch ohne, und der eigene Ordner ist ungefaehrlich.
    const std::wstring daten = aufgabe::HatAdminrechte() ? ablage::Daten() : GetAppDataPath();
    if (!trocken) {
        // Als Aufgabe gestartet waere das Arbeitsverzeichnis System32.
        SHCreateDirectoryExW(nullptr, daten.c_str(), nullptr);
        SetCurrentDirectoryW(daten.c_str());
        // Dieselbe Sperre wie das Messwerkzeug: zwei Programme an einer Tastatur
        // lesen die Antworten des jeweils anderen.
        CreateMutexW(nullptr, TRUE, L"Local\\OneClickRGB_HidProbe");
        if (GetLastError() == ERROR_ALREADY_EXISTS) {
            LogDebug("[dienst] nicht gestartet - ein Dienst oder eine Messung laeuft schon");
            return 3;
        }
        if (FindWindowW(L"OneClickRGBClass", nullptr)) {
            LogDebug("[dienst] nicht gestartet - ein aelteres OneClickRGB laeuft");
            return 4;
        }
    }

    WNDCLASSW k = {};
    k.lpfnWndProc = Nachricht;
    k.hInstance = hInstance;
    k.lpszClassName = L"OneClickRGBDienst";
    RegisterClassW(&k);
    // Unsichtbar, aber kein HWND_MESSAGE: Nachrichtenfenster bekommen weder
    // WM_POWERBROADCAST noch WM_ENDSESSION.
    HWND h = CreateWindowExW(WS_EX_TOOLWINDOW, k.lpszClassName, L"OneClickRGB-Dienst", WS_POPUP,
                             0, 0, 0, 0, nullptr, nullptr, hInstance, nullptr);
    if (!h) return 1;

    Steuerung::Optionen o;
    o.trocken = trocken;
    o.dateien = !trocken;
    o.ordner = daten;
    Steuerung steuerung(o);
    g_steuerung = &steuerung;
    steuerung.beiBeenden = [h] { PostMessageW(h, WM_CLOSE, 0, 0); };

    Pipe pipe;
    if (!pipe.Oeffne(trocken ? L"OneClickRGB_Probe" : L"OneClickRGB",
                     [&](const std::string& a) { return steuerung.Antworte(a); })) {
        LogDebug("[dienst] nicht gestartet - die Pipe ist vergeben");
        return 1;
    }
    steuerung.Start();
    HPOWERNOTIFY melder = RegisterSuspendResumeNotification(h, DEVICE_NOTIFY_WINDOW_HANDLE);
    LogDebug(trocken ? "[dienst] laeuft (dry-run)" : "[dienst] laeuft");

    MSG m;
    while (GetMessageW(&m, nullptr, 0, 0) > 0) DispatchMessageW(&m);

    if (melder) UnregisterSuspendResumeNotification(melder);
    // Die letzte Antwort soll noch beim Kunden ankommen.
    Sleep(200);
    pipe.Schliesse();
    LogDebug("[dienst] beendet");
    return 0;
}
