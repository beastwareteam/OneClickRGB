// Der Weg zum Dienst, fuer Fenster und Einrichtung. Eine Frage, eine Antwort.
#pragma once
#include <windows.h>
#include <mutex>
#include <string>
#include <nlohmann/json.hpp>

class DienstKunde {
public:
    // Name wie in docs\Dienst_Schnittstelle.md, ohne "\\.\pipe\".
    explicit DienstKunde(const std::wstring& name);
    ~DienstKunde();
    DienstKunde(const DienstKunde&) = delete;
    DienstKunde& operator=(const DienstKunde&) = delete;

    void Nimm(const std::wstring& name) { name_ = L"\\\\.\\pipe\\" + name; }

    // Wirft nie. Ohne Dienst: {"ok":false,"fehler":"nicht_erreichbar"}.
    nlohmann::json Frage(nlohmann::json a, DWORD fristMs = 30000);

    // Aus einem anderen Faden: die laufende und alle weiteren Fragen enden sofort.
    void BrichAb() { SetEvent(abbruch_); }

private:
    bool Verbinde();
    void Trenne();
    bool Tausche(const std::string& raus, std::string& rein, DWORD fristMs);
    bool Warte(OVERLAPPED& o, ULONGLONG bis, DWORD& n, DWORD& fehler);

    std::wstring name_;
    std::mutex   m_;
    HANDLE       h_ = INVALID_HANDLE_VALUE;
    HANDLE       fertig_, abbruch_;
    bool         zeitUm_ = false;   // die letzte Frage ist an der Frist gescheitert
};
