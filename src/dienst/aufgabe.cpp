#include "dienst/aufgabe.h"
#include "dienst/kunde.h"
#include "ablage.h"
#include "kern/protokoll.h"

#include <sddl.h>
#include <fstream>
#include <iterator>
#include <shlobj.h>
#include <tlhelp32.h>
#include <vector>

namespace aufgabe {
namespace {

const wchar_t* const kDienst = L"OneClickRGBDienst.exe";
const wchar_t* const kDateien[] = { kDienst, L"hidapi.dll", L"PawnIOLib.dll" };
// Die Aufgabe aelterer Fassungen startet das alte Programm. Sie wird angehalten,
// nicht geloescht: wer zurueck will, bekommt sie mit --entfernen wieder.
const wchar_t* const kAlteAufgabe = L"OneClickRGB Autostart";

// schtasks ohne Konsolenfenster. -1: nicht gestartet oder nach 30 s nicht fertig.
int Schtasks(const std::wstring& argumente) {
    const std::wstring exe = ablage::Bekannt(FOLDERID_System) + L"\\schtasks.exe";
    std::wstring zeile = L"schtasks.exe " + argumente;
    STARTUPINFOW si = {sizeof(si)};
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(exe.c_str(), &zeile[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) return -1;
    DWORD rc = (DWORD)-1;
    if (WaitForSingleObject(pi.hProcess, 30000) == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &rc);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return (int)rc;
}

std::wstring Sicher(const std::wstring& s) {
    std::wstring r;
    for (wchar_t c : s) {
        if (c == L'&') r += L"&amp;";
        else if (c == L'<') r += L"&lt;";
        else if (c == L'>') r += L"&gt;";
        else r += c;
    }
    return r;
}

bool Schreibe(const std::wstring& pfad, const std::wstring& text) {
    HANDLE h = CreateFileW(pfad.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    const std::wstring mitMarke = L"\xFEFF" + text;   // schtasks erwartet UTF-16 mit Marke
    DWORD n = 0;
    const DWORD soll = (DWORD)(mitMarke.size() * sizeof(wchar_t));
    const bool ok = WriteFile(h, mitMarke.data(), soll, &n, nullptr) && n == soll;
    CloseHandle(h);
    return ok;
}

std::wstring Lang(const std::wstring& pfad) {
    wchar_t p[1024];
    const DWORD n = GetLongPathNameW(pfad.c_str(), p, 1024);
    return n && n < 1024 ? std::wstring(p, n) : pfad;
}

// Laeuft der Dienst aus diesem Ordner? Die Pipe allein sagt es nicht: ein gerade
// gestarteter Dienst antwortet noch nicht, ein gehender antwortet nicht mehr.
bool Laeuft(const Ort& o) {
    const std::wstring soll = Lang(o.ordner + L"\\" + kDienst);
    HANDLE l = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (l == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W e = {sizeof(e)};
    bool da = false;
    for (BOOL ok = Process32FirstW(l, &e); ok && !da; ok = Process32NextW(l, &e)) {
        if (_wcsicmp(e.szExeFile, kDienst) != 0 || e.th32ProcessID == GetCurrentProcessId()) continue;
        HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, e.th32ProcessID);
        if (!h) continue;
        wchar_t p[1024];
        DWORD n = 1024;
        da = QueryFullProcessImageNameW(h, 0, p, &n) && _wcsicmp(Lang(p).c_str(), soll.c_str()) == 0;
        CloseHandle(h);
    }
    CloseHandle(l);
    return da;
}

// Bittet einen laufenden Dienst zu gehen und wartet, bis er weg ist.
bool Beende(const Ort& o) {
    const ULONGLONG bis = GetTickCount64() + 20000;
    do {
        DienstKunde k(o.pipe);
        const auto r = k.Frage({ {"befehl", "beenden"} }, 5000);
        if (r.value("fehler", "") == "nicht_erreichbar" && !Laeuft(o)) return true;
        Sleep(100);
    } while (GetTickCount64() < bis);
    return false;
}

bool Kopiere(const std::wstring& von, const std::wstring& nach) {
    // Ein gerade beendeter Dienst haelt seine Datei noch einen Augenblick fest.
    for (int i = 0; i < 20; i++) {
        if (CopyFileW(von.c_str(), nach.c_str(), FALSE)) return true;
        if (GetLastError() != ERROR_SHARING_VIOLATION && GetLastError() != ERROR_ACCESS_DENIED) return false;
        Sleep(250);
    }
    return false;
}

std::vector<std::wstring> Module(const std::wstring& ordner) {
    std::vector<std::wstring> l;
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW((ordner + L"\\modules\\*.bin").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return l;
    do l.push_back(std::wstring(L"modules\\") + d.cFileName); while (FindNextFileW(h, &d));
    FindClose(h);
    return l;
}

// Einstellungen und Protokoll. Das Journal des Energiemanagers bleibt, solange
// darin ein abgeschaltetes Geraet steht: es ist der einzige Rueckweg.
void LoescheDaten(const Ort& o) {
    const std::wstring d = Daten(o) + L"\\";
    std::ifstream f(d + L"power_state.json");
    const std::string journal((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    f.close();
    if (journal.find("instanceId") == std::string::npos) DeleteFileW((d + L"power_state.json").c_str());
    for (const wchar_t* n : { L"config.json", L"config.json.neu", L"asus_hw_config.bin", L"debug.log", L"energie_ergebnis.txt" })
        DeleteFileW((d + n).c_str());
    RemoveDirectoryW(Daten(o).c_str());
}

} // namespace

std::wstring Daten(const Ort& o) { return o.ordner + L"\\daten"; }

Ort Echt()  { return { L"OneClickRGB Dienst", ablage::Programm(), L"", L"OneClickRGB", false }; }
Ort Probe() {
    wchar_t t[MAX_PATH] = L"";
    GetTempPathW(MAX_PATH, t);
    return { L"OneClickRGB Dienst Probe", std::wstring(t) + L"OneClickRGB_Dienst_Probe", L"--dry-run", L"OneClickRGB_Probe", true };
}

std::wstring EigeneSid() {
    std::wstring sid;
    HANDLE t = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &t)) return sid;
    BYTE puffer[256]; DWORD n = 0; LPWSTR s = nullptr;
    if (GetTokenInformation(t, TokenUser, puffer, sizeof(puffer), &n) &&
        ConvertSidToStringSidW(((TOKEN_USER*)puffer)->User.Sid, &s)) {
        sid = s;
        LocalFree(s);
    }
    CloseHandle(t);
    return sid;
}

bool GueltigeSid(const std::wstring& sid) {
    PSID p = nullptr;
    if (!ConvertStringSidToSidW(sid.c_str(), &p)) return false;
    // Nur ein Benutzerkonto dieses Rechners, seiner Domaene oder von Entra ID, und
    // nur in der Schreibweise, die Windows selbst dafuer hat.
    LPWSTR s = nullptr;
    const bool ok = (sid.compare(0, 9, L"S-1-5-21-") == 0 || sid.compare(0, 9, L"S-1-12-1-") == 0) &&
                    *GetSidSubAuthorityCount(p) == 5 && ConvertSidToStringSidW(p, &s) && sid == s;
    if (s) LocalFree(s);
    LocalFree(p);
    return ok;
}

bool HatAdminrechte() {
    HANDLE t = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &t)) return false;
    TOKEN_ELEVATION e = {};
    DWORD n = 0;
    const bool ok = GetTokenInformation(t, TokenElevation, &e, sizeof(e), &n) && e.TokenIsElevated;
    CloseHandle(t);
    return ok;
}

std::wstring EigenerOrdner() {
    wchar_t p[MAX_PATH] = L"";
    const DWORD n = GetModuleFileNameW(nullptr, p, MAX_PATH);
    std::wstring s(p, n);
    return s.substr(0, s.find_last_of(L'\\'));
}

std::wstring Xml(const std::wstring& exe, const std::wstring& argumente, const std::wstring& sid) {
    const std::wstring ordner = exe.substr(0, exe.find_last_of(L'\\')), wer = Sicher(sid);
    return L"<?xml version=\"1.0\" encoding=\"UTF-16\"?>\n"
        L"<Task version=\"1.2\" xmlns=\"http://schemas.microsoft.com/windows/2004/02/mit/task\">\n"
        L"  <RegistrationInfo><Description>OneClickRGB: stellt die Beleuchtung bei der Anmeldung her und nimmt "
        L"Anfragen des Fensters entgegen.</Description></RegistrationInfo>\n"
        L"  <Triggers><LogonTrigger><Enabled>true</Enabled><UserId>" + wer + L"</UserId></LogonTrigger></Triggers>\n"
        L"  <Principals><Principal id=\"Author\"><UserId>" + wer + L"</UserId>"
        // Ohne hoechste Rechte erreicht der Dienst den Arbeitsspeicher nicht.
        L"<LogonType>InteractiveToken</LogonType><RunLevel>HighestAvailable</RunLevel></Principal></Principals>\n"
        L"  <Settings>\n"
        L"    <MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>\n"
        L"    <DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>\n"
        L"    <StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>\n"
        L"    <AllowStartOnDemand>true</AllowStartOnDemand>\n"
        L"    <Enabled>true</Enabled>\n"
        // Ohne diese Zeile beendet Windows den Dienst nach drei Tagen.
        L"    <ExecutionTimeLimit>PT0S</ExecutionTimeLimit>\n"
        L"  </Settings>\n"
        L"  <Actions Context=\"Author\"><Exec><Command>" + Sicher(exe) + L"</Command>" +
        (argumente.empty() ? L"" : L"<Arguments>" + Sicher(argumente) + L"</Arguments>") +
        L"<WorkingDirectory>" + Sicher(ordner) + L"</WorkingDirectory></Exec></Actions>\n</Task>\n";
}

bool Vorhanden(const Ort& o) { return Schtasks(L"/Query /TN \"" + o.name + L"\"") == 0; }
bool Starte(const Ort& o)    { return Schtasks(L"/Run /TN \"" + o.name + L"\"") == 0; }

int Richte(const Ort& o, const std::wstring& sid) {
    if (!HatAdminrechte()) return KEINE_RECHTE;
    if (!GueltigeSid(sid)) return KEIN_BENUTZER;
    if (!Beende(o)) return LAEUFT_NOCH;

    const std::wstring von = EigenerOrdner();
    // Hat ein Installer schon alles an Ort und Stelle gelegt, bleibt nur die Aufgabe.
    if (_wcsicmp(von.c_str(), o.ordner.c_str()) != 0) {
        SHCreateDirectoryExW(nullptr, (o.ordner + L"\\modules").c_str(), nullptr);
        for (const wchar_t* d : kDateien)
            if (!Kopiere(von + L"\\" + d, o.ordner + L"\\" + d)) return KOPIEREN;
        for (const auto& d : Module(von))
            if (!Kopiere(von + L"\\" + d, o.ordner + L"\\" + d)) return KOPIEREN;
    }

    // Die Beschreibung liegt im geschuetzten Zielordner und nicht in %TEMP%: dort
    // koennte sie ein fremdes Programm austauschen, bevor schtasks sie liest.
    const std::wstring xml = o.ordner + L"\\aufgabe.xml";
    const bool ok = Schreibe(xml, Xml(o.ordner + L"\\" + kDienst, o.argumente, sid)) &&
                    Schtasks(L"/Create /F /TN \"" + o.name + L"\" /XML \"" + xml + L"\"") == 0;
    DeleteFileW(xml.c_str());
    if (!ok) return ANLEGEN;
    if (!o.probe) Schtasks(std::wstring(L"/Change /DISABLE /TN \"") + kAlteAufgabe + L"\"");
    Starte(o);
    // Windows startet die Aufgabe erst nach der Rueckkehr von schtasks. "Eingerichtet"
    // soll heissen, dass der Dienst da ist; antwortet er nicht, meldet es das Fenster.
    for (const ULONGLONG bis = GetTickCount64() + 10000; GetTickCount64() < bis; Sleep(100)) {
        DienstKunde k(o.pipe);
        if (k.Frage({ {"befehl", "stand"} }, 1000)["ok"] == true) break;
    }
    return OK;
}

int Entferne(const Ort& o, bool auchDaten) {
    if (!HatAdminrechte()) return KEINE_RECHTE;
    if (!Beende(o)) return LAEUFT_NOCH;
    if (Vorhanden(o) && Schtasks(L"/Delete /F /TN \"" + o.name + L"\"") != 0) return ANLEGEN;
    // Ein offenes Fenster kann ihn bis eben noch einmal gestartet haben.
    if (!Beende(o)) return LAEUFT_NOCH;
    if (!o.probe) Schtasks(std::wstring(L"/Change /ENABLE /TN \"") + kAlteAufgabe + L"\"");
    const bool installiert = _wcsicmp(EigenerOrdner().c_str(), o.ordner.c_str()) == 0;
    if (auchDaten || !installiert) LoescheDaten(o);
    if (installiert) return OK;   // die Programme raeumt der Installer
    // Nur, was Richte dorthin gelegt hat. Fremdes bleibt, und mit ihm der Ordner.
    std::vector<std::wstring> weg = Module(o.ordner);
    for (const wchar_t* d : kDateien) weg.push_back(d);
    for (const auto& d : weg)
        for (int i = 0; i < 20 && !DeleteFileW((o.ordner + L"\\" + d).c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND; i++) Sleep(100);
    RemoveDirectoryW((o.ordner + L"\\modules").c_str());
    RemoveDirectoryW(o.ordner.c_str());
    return OK;
}

} // namespace aufgabe
