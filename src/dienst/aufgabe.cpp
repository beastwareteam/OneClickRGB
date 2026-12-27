#include "dienst/aufgabe.h"
#include "dienst/kunde.h"
#include "ablage.h"
#include "kern/protokoll.h"

#include <sddl.h>
#include <fstream>
#include <iterator>
#include <shlobj.h>
#include <taskschd.h>
#include <tlhelp32.h>
#include <vector>
#include <wrl/client.h>

namespace aufgabe {
namespace {

const wchar_t* const kDienst = L"OneClickRGBDienst.exe";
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

// Laeuft der Dienst aus einem dieser Ordner? Die Pipe allein sagt es nicht: ein gerade
// gestarteter Dienst antwortet noch nicht, ein gehender antwortet nicht mehr.
bool Laeuft(const std::vector<std::wstring>& ordner) {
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
        if (QueryFullProcessImageNameW(h, 0, p, &n))
            for (const auto& o : ordner) da = da || ablage::Gleich(p, o + L"\\" + kDienst);
        CloseHandle(h);
    }
    CloseHandle(l);
    return da;
}

// Bittet einen laufenden Dienst zu gehen und wartet, bis er weg ist.
bool Beende(const Ort& o, const std::vector<std::wstring>& ordner) {
    const ULONGLONG bis = GetTickCount64() + 20000;
    do {
        DienstKunde k(o.pipe);
        const auto r = k.Frage({ {"befehl", "beenden"} }, 5000);
        if (r.value("fehler", "") == "nicht_erreichbar" && !Laeuft(ordner)) return true;
        Sleep(100);
    } while (GetTickCount64() < bis);
    return false;
}

// 4.0.0 legte den Dienst als Kopie unter "Programme" ab. Liegt dort kein Fenster
// daneben, hat ihn kein Installer gebracht.
bool IstAlteKopie(const std::wstring& ordner) {
    return !ordner.empty() && ablage::Gleich(ordner, ablage::Programm()) && !ablage::Da(ordner + L"\\OneClickRGB.exe");
}

// Nur, was 4.0.0 dorthin gelegt hat. Fremdes bleibt, und mit ihm der Ordner.
void RaeumeAlteKopie(const std::wstring& ordner) {
    std::vector<std::wstring> weg = { kDienst, L"hidapi.dll", L"PawnIOLib.dll" };
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW((ordner + L"\\modules\\*.bin").c_str(), &d);
    if (h != INVALID_HANDLE_VALUE) {
        do weg.push_back(std::wstring(L"modules\\") + d.cFileName); while (FindNextFileW(h, &d));
        FindClose(h);
    }
    // Ein gerade beendeter Dienst haelt seine Datei noch einen Augenblick fest.
    for (const auto& n : weg)
        for (int i = 0; i < 20 && !DeleteFileW((ordner + L"\\" + n).c_str()) && GetLastError() != ERROR_FILE_NOT_FOUND; i++) Sleep(100);
    RemoveDirectoryW((ordner + L"\\modules").c_str());
    RemoveDirectoryW(ordner.c_str());
}

// Steht im Journal des Energiemanagers ein abgeschaltetes Geraet? Dann ist es der
// einzige Rueckweg.
bool JournalVoll(const std::wstring& daten) {
    std::ifstream f(daten + L"\\power_state.json");
    const std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return s.find("instanceId") != std::string::npos;
}

// Einstellungen und Protokoll des Dienstes; ein volles Journal bleibt.
void LoescheDaten() {
    const std::wstring d = ablage::Daten();
    if (!JournalVoll(d)) DeleteFileW((d + L"\\power_state.json").c_str());
    for (const wchar_t* n : { L"config.json", L"config.json.neu", L"asus_hw_config.bin", L"debug.log", L"energie_ergebnis.txt" })
        DeleteFileW((d + L"\\" + n).c_str());
    RemoveDirectoryW(d.c_str());
}

} // namespace

Ort Echt()  { return { L"OneClickRGB Dienst", L"", L"OneClickRGB", false }; }
Ort Probe() { return { L"OneClickRGB Dienst Probe", L"--dry-run", L"OneClickRGB_Probe", true }; }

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

// Lesen darf das auch ein Programm ohne Adminrechte (gemessen 2026-12-27).
std::wstring Ordner(const Ort& o) {
    using Microsoft::WRL::ComPtr;
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::wstring s;
    {
        ComPtr<ITaskService> dienst; ComPtr<ITaskFolder> wurzel; ComPtr<IRegisteredTask> t; ComPtr<ITaskDefinition> d;
        ComPtr<IActionCollection> l; ComPtr<IAction> a; ComPtr<IExecAction> e;
        VARIANT leer; VariantInit(&leer);
        BSTR oben = SysAllocString(L"\\"), name = SysAllocString(o.name.c_str()), pfad = nullptr;
        if (SUCCEEDED(CoCreateInstance(__uuidof(TaskScheduler), nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dienst))) &&
            SUCCEEDED(dienst->Connect(leer, leer, leer, leer)) && SUCCEEDED(dienst->GetFolder(oben, &wurzel)) &&
            SUCCEEDED(wurzel->GetTask(name, &t)) && SUCCEEDED(t->get_Definition(&d)) && SUCCEEDED(d->get_Actions(&l)) &&
            SUCCEEDED(l->get_Item(1, &a)) && SUCCEEDED(a.As(&e)) && SUCCEEDED(e->get_Path(&pfad)) && pfad)
            s = pfad;
        SysFreeString(pfad); SysFreeString(name); SysFreeString(oben);
    }
    if (SUCCEEDED(com)) CoUninitialize();
    const size_t n = s.find_last_of(L'\\');
    return n == std::wstring::npos ? L"" : s.substr(0, n);
}

void Uebernimm(const Ort& o) {
    const std::wstring hier = ablage::Daten();
    if (ablage::Installiert() || ablage::Da(hier + L"\\config.json") || ablage::Da(hier + L"\\fenster.json")) return;
    // Zuerst der Ordner, aus dem der Dienst bisher startet. Fenster und Profile einer
    // installierten Fassung liegen nicht dort, sondern am alten Platz.
    const std::wstring bisher = Ordner(o);
    if (!bisher.empty() && !ablage::Gleich(bisher, ablage::Eigener())) ablage::Uebernimm(bisher + L"\\daten", hier);
    if (!ablage::Da(hier + L"\\fenster.json")) ablage::Uebernimm(ablage::Frueher(), hier);
}

int Richte(const Ort& o, const std::wstring& sid) {
    if (!HatAdminrechte()) return KEINE_RECHTE;
    if (!GueltigeSid(sid)) return KEIN_BENUTZER;
    const std::wstring hier = ablage::Eigener(), bisher = Ordner(o);
    if (!Beende(o, { hier, bisher })) return LAEUFT_NOCH;

    if (!ablage::Installiert()) {
        Uebernimm(o);
        if (!bisher.empty() && !ablage::Gleich(bisher, hier)) {
            // Der bisherige Dienst lief bis eben: sein Lichtstand ist der juengste.
            const std::wstring alt = bisher + L"\\daten", neu = ablage::Daten();
            CopyFileW((alt + L"\\config.json").c_str(), (neu + L"\\config.json").c_str(), FALSE);
            if (!JournalVoll(neu)) CopyFileW((alt + L"\\power_state.json").c_str(), (neu + L"\\power_state.json").c_str(), FALSE);
        }
    }

    const std::wstring xml = hier + L"\\aufgabe.xml";
    const bool ok = Schreibe(xml, Xml(hier + L"\\" + kDienst, o.argumente, sid)) &&
                    Schtasks(L"/Create /F /TN \"" + o.name + L"\" /XML \"" + xml + L"\"") == 0;
    DeleteFileW(xml.c_str());
    if (!ok) return ANLEGEN;
    if (!o.probe) Schtasks(std::wstring(L"/Change /DISABLE /TN \"") + kAlteAufgabe + L"\"");
    if (!ablage::Gleich(bisher, hier) && IstAlteKopie(bisher)) RaeumeAlteKopie(bisher);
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
    const std::wstring hier = ablage::Eigener(), bisher = Ordner(o);
    const bool kopie = !ablage::Gleich(bisher, hier) && IstAlteKopie(bisher);
    // Gehoert die Aufgabe einem anderen Ordner, in dem der Dienst noch liegt, bleibt sie.
    if (!bisher.empty() && !ablage::Gleich(bisher, hier) && !kopie && ablage::Da(bisher + L"\\" + kDienst)) {
        if (auchDaten) LoescheDaten();
        return ANDERER_ORDNER;
    }
    if (!Beende(o, { hier, bisher })) return LAEUFT_NOCH;
    if (Vorhanden(o) && Schtasks(L"/Delete /F /TN \"" + o.name + L"\"") != 0) return ANLEGEN;
    // Ein offenes Fenster kann ihn bis eben noch einmal gestartet haben.
    if (!Beende(o, { hier, bisher })) return LAEUFT_NOCH;
    if (!o.probe) Schtasks(std::wstring(L"/Change /ENABLE /TN \"") + kAlteAufgabe + L"\"");
    if (kopie) RaeumeAlteKopie(bisher);
    if (auchDaten) LoescheDaten();
    return OK;
}

} // namespace aufgabe
