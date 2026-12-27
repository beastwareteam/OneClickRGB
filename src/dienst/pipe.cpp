#include "dienst/pipe.h"
#include <sddl.h>
#include <memory>

namespace {

const int   INSTANZEN   = 8;
const DWORD LEERLAUF_MS = 30000;   // ein stummer Kunde haelt keinen Platz besetzt
const DWORD SCHREIB_MS  = 5000;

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

// Wartet auf das Ende einer Pipe-Operation. false bei Frist, Dienstende oder Fehler;
// die Operation ist dann abgebrochen UND abgeschlossen, ihr Puffer also wieder frei.
bool Warte(HANDLE h, OVERLAPPED& o, HANDLE ende, DWORD frist, DWORD& n, DWORD& fehler) {
    HANDLE w[2] = {o.hEvent, ende};
    const DWORD r = WaitForMultipleObjects(2, w, FALSE, frist);
    if (r != WAIT_OBJECT_0) CancelIoEx(h, &o);
    const BOOL ok = GetOverlappedResult(h, &o, &n, TRUE);
    fehler = ok ? 0 : GetLastError();
    return ok && r == WAIT_OBJECT_0;
}

struct Ereignis {
    HANDLE h = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    ~Ereignis() { if (h) CloseHandle(h); }
};

} // namespace

HANDLE Pipe::Instanz(bool erste) {
    SECURITY_ATTRIBUTES sa = {sizeof(sa), rechte_, FALSE};
    // FIRST_PIPE_INSTANCE: hat ein anderes Programm den Namen schon besetzt,
    // scheitert der Start, statt dass Kunden bei ihm landen.
    return CreateNamedPipeW(name_.c_str(),
                            PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED | (erste ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0),
                            PIPE_TYPE_MESSAGE | PIPE_READMODE_MESSAGE | PIPE_WAIT | PIPE_REJECT_REMOTE_CLIENTS,
                            INSTANZEN, 16384, GROESSTE_ANFRAGE, 0, &sa);
}

bool Pipe::Oeffne(const std::wstring& name, Antwort antwort) {
    name_ = L"\\\\.\\pipe\\" + name;
    antwort_ = std::move(antwort);
    const std::wstring sid = EigeneSid();
    if (sid.empty()) return false;
    // Benutzer: lesen und schreiben, aber NICHT 0x4 (FILE_CREATE_PIPE_INSTANCE).
    // GENERIC_WRITE enthielte es, und ein Programm ohne Adminrechte koennte sich
    // dann als zweite Instanz neben den Dienst setzen und Anfragen abfangen.
    // ME: ab mittlerer Vertrauensstufe, Browser-Sandkaesten bleiben draussen.
    const std::wstring sddl = L"D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;0x0012019b;;;" + sid + L")S:(ML;;NWNR;;;ME)";
    if (!ConvertStringSecurityDescriptorToSecurityDescriptorW(sddl.c_str(), SDDL_REVISION_1, &rechte_, nullptr)) return false;
    ende_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!ende_) return false;
    for (int i = 0; i < INSTANZEN; i++) {
        HANDLE h = Instanz(i == 0);
        if (h == INVALID_HANDLE_VALUE) {
            if (i == 0) { Schliesse(); return false; }
            break;
        }
        faeden_.emplace_back([this, h] { Bediene(h); });
    }
    return true;
}

void Pipe::Schliesse() {
    if (ende_) SetEvent(ende_);
    for (auto& f : faeden_) f.join();
    faeden_.clear();
    if (ende_) { CloseHandle(ende_); ende_ = nullptr; }
    if (rechte_) { LocalFree(rechte_); rechte_ = nullptr; }
}

void Pipe::Bediene(HANDLE h) {
    Ereignis e;
    std::unique_ptr<char[]> puffer(new char[GROESSTE_ANFRAGE]);
    while (e.h && WaitForSingleObject(ende_, 0) != WAIT_OBJECT_0) {
        OVERLAPPED o = {}; o.hEvent = e.h; ResetEvent(e.h);
        DWORD n = 0, fehler = 0;
        bool da = ConnectNamedPipe(h, &o) != 0;
        if (!da) {
            const DWORD f = GetLastError();
            if (f == ERROR_PIPE_CONNECTED) da = true;
            else if (f == ERROR_IO_PENDING) da = Warte(h, o, ende_, INFINITE, n, fehler);
            else Sleep(50);
        }
        while (da) {
            o = {}; o.hEvent = e.h; ResetEvent(e.h);
            bool gelesen = ReadFile(h, puffer.get(), GROESSTE_ANFRAGE, nullptr, &o) || GetLastError() == ERROR_IO_PENDING;
            if (gelesen) gelesen = Warte(h, o, ende_, LEERLAUF_MS, n, fehler);
            else fehler = GetLastError();
            std::string raus;
            if (gelesen) raus = antwort_(std::string(puffer.get(), n));
            else if (fehler == ERROR_MORE_DATA)
                raus = "{\"ok\":false,\"fehler\":\"zu_gross\",\"text\":\"hoechstens 4096 Byte\",\"v\":1}";
            else break;

            o = {}; o.hEvent = e.h; ResetEvent(e.h);
            bool geschrieben = WriteFile(h, raus.data(), (DWORD)raus.size(), nullptr, &o) || GetLastError() == ERROR_IO_PENDING;
            if (geschrieben) geschrieben = Warte(h, o, ende_, SCHREIB_MS, n, fehler);
            if (!geschrieben) break;
            if (!gelesen) {
                // Der Rest der zu grossen Nachricht wird nicht gelesen. Kurz warten,
                // damit der Kunde die Antwort noch abholt, dann trennen.
                WaitForSingleObject(ende_, 200);
                break;
            }
        }
        DisconnectNamedPipe(h);
    }
    CloseHandle(h);
}
