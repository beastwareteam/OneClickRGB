// Wie der Dienst ohne Rueckfrage startet: eine geplante Aufgabe mit hoechsten
// Rechten bei der Anmeldung. Er laeuft aus dem Ordner, in dem er liegt; kopiert
// wird nichts.
#pragma once
#include <windows.h>
#include <string>

namespace aufgabe {

struct Ort {
    std::wstring name;       // der geplanten Aufgabe
    std::wstring argumente;  // damit startet sie den Dienst
    std::wstring pipe;       // darueber ist er zu erreichen
    bool         probe;
};
Ort Echt();
Ort Probe();   // eigener Name, Dienst mit --dry-run

enum Rueckgabe { OK = 0, KEIN_BENUTZER = 10, ANLEGEN = 12, LAEUFT_NOCH = 13, KEINE_RECHTE = 14, ANDERER_ORDNER = 15 };

bool Vorhanden(const Ort& o);
std::wstring Ordner(const Ort& o);   // von dort startet die Aufgabe den Dienst; leer: keine oder nicht lesbar
bool Starte(const Ort& o);
void Uebernimm(const Ort& o);        // Einstellungen beim ersten Start in einem neuen Ordner
int  Richte(const Ort& o, const std::wstring& sid);   // braucht Adminrechte
int  Entferne(const Ort& o, bool auchDaten);          // braucht Adminrechte

std::wstring EigeneSid();
bool         GueltigeSid(const std::wstring& sid);
bool         HatAdminrechte();
std::wstring Xml(const std::wstring& exe, const std::wstring& argumente, const std::wstring& sid);

} // namespace aufgabe
