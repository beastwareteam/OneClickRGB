// Der lokale Zugang zum Dienst: eine benannte Pipe, eine JSON-Nachricht je Anfrage.
//
// Der Dienst hat Adminrechte, seine Kunden nicht. Herein darf deshalb nur
// derselbe Windows-Benutzer auf diesem Rechner, ab normaler Vertrauensstufe.
#pragma once
#include <windows.h>
#include <functional>
#include <string>
#include <thread>
#include <vector>

class Pipe {
public:
    using Antwort = std::function<std::string(const std::string&)>;
    static const DWORD GROESSTE_ANFRAGE = 4096;

    // false: der Name ist schon vergeben oder die Rechte liessen sich nicht setzen.
    bool Oeffne(const std::wstring& name, Antwort antwort);
    void Schliesse();
    ~Pipe() { Schliesse(); }

private:
    HANDLE Instanz(bool erste);
    void   Bediene(HANDLE h);

    std::wstring name_;
    Antwort antwort_;
    HANDLE ende_ = nullptr;
    PSECURITY_DESCRIPTOR rechte_ = nullptr;
    std::vector<std::thread> faeden_;
};
