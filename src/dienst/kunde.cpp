#include "dienst/kunde.h"

using nlohmann::json;

DienstKunde::DienstKunde(const std::wstring& name)
    : fertig_(CreateEventW(nullptr, TRUE, FALSE, nullptr)), abbruch_(CreateEventW(nullptr, TRUE, FALSE, nullptr)) {
    Nimm(name);
}

DienstKunde::~DienstKunde() {
    Trenne();
    CloseHandle(fertig_);
    CloseHandle(abbruch_);
}

void DienstKunde::Trenne() {
    if (h_ != INVALID_HANDLE_VALUE) CloseHandle(h_);
    h_ = INVALID_HANDLE_VALUE;
}

bool DienstKunde::Verbinde() {
    for (int i = 0; i < 2; i++) {
        // Genau diese Rechte (docs\Dienst_Schnittstelle.md). IDENTIFICATION: wer immer
        // am anderen Ende sitzt, darf nachsehen, wer fragt, aber nicht als er handeln.
        h_ = CreateFileW(name_.c_str(), 0x0012019B, 0, nullptr, OPEN_EXISTING,
                         FILE_FLAG_OVERLAPPED | SECURITY_SQOS_PRESENT | SECURITY_IDENTIFICATION, nullptr);
        if (h_ != INVALID_HANDLE_VALUE) {
            DWORD art = PIPE_READMODE_MESSAGE;
            if (SetNamedPipeHandleState(h_, &art, nullptr, nullptr)) return true;
            Trenne();
            return false;
        }
        if (GetLastError() != ERROR_PIPE_BUSY || !WaitNamedPipeW(name_.c_str(), 2000)) return false;
    }
    return false;
}

bool DienstKunde::Warte(OVERLAPPED& o, ULONGLONG bis, DWORD& n, DWORD& fehler) {
    const ULONGLONG jetzt = GetTickCount64();
    HANDLE w[2] = {o.hEvent, abbruch_};
    const DWORD r = WaitForMultipleObjects(2, w, FALSE, jetzt < bis ? (DWORD)(bis - jetzt) : 0);
    if (r == WAIT_TIMEOUT) zeitUm_ = true;
    if (r != WAIT_OBJECT_0) CancelIoEx(h_, &o);
    const BOOL ok = GetOverlappedResult(h_, &o, &n, TRUE);
    fehler = ok ? 0 : GetLastError();
    return r == WAIT_OBJECT_0 && (ok || fehler == ERROR_MORE_DATA);
}

bool DienstKunde::Tausche(const std::string& raus, std::string& rein, DWORD fristMs) {
    const ULONGLONG bis = GetTickCount64() + fristMs;
    DWORD n = 0, fehler = 0;
    OVERLAPPED o = {};
    o.hEvent = fertig_;
    ResetEvent(fertig_);
    if (!WriteFile(h_, raus.data(), (DWORD)raus.size(), nullptr, &o) && GetLastError() != ERROR_IO_PENDING) return false;
    if (!Warte(o, bis, n, fehler)) return false;

    rein.clear();
    char puffer[8192];
    do {
        o = {};
        o.hEvent = fertig_;
        ResetEvent(fertig_);
        if (!ReadFile(h_, puffer, sizeof(puffer), nullptr, &o)) {
            const DWORD f = GetLastError();
            if (f != ERROR_IO_PENDING && f != ERROR_MORE_DATA) return false;
        }
        if (!Warte(o, bis, n, fehler)) return false;
        rein.append(puffer, n);
    } while (fehler == ERROR_MORE_DATA);
    return true;
}

json DienstKunde::Frage(json a, DWORD fristMs) {
    std::lock_guard<std::mutex> l(m_);
    a["v"] = 1;
    const std::string raus = a.dump(-1, ' ', false, json::error_handler_t::replace);
    std::string rein;
    // Der Dienst trennt nach 30 Sekunden Stille. Eine alte Verbindung darf deshalb
    // einmal scheitern; auf einer frischen gibt es keinen zweiten Versuch.
    for (bool alt = h_ != INVALID_HANDLE_VALUE;; alt = false) {
        if (WaitForSingleObject(abbruch_, 0) == WAIT_OBJECT_0) break;
        if (h_ == INVALID_HANDLE_VALUE && !Verbinde()) break;
        zeitUm_ = false;
        if (Tausche(raus, rein, fristMs)) {
            json r = json::parse(rein, nullptr, false);
            if (r.is_object() && r.contains("ok") && r["ok"].is_boolean()) return r;
            break;
        }
        Trenne();
        // Wer die Frist ausgeschoepft hat, fragt nicht noch einmal dasselbe. Die Uhr taugt
        // dafuer nicht: das Warten endet manchmal ein paar Millisekunden zu frueh.
        if (!alt || zeitUm_) break;
    }
    Trenne();
    return { {"ok", false}, {"fehler", "nicht_erreichbar"}, {"text", "der Dienst antwortet nicht"} };
}
