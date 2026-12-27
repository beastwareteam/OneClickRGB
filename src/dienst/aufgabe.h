// Wie der Dienst auf den Rechner kommt und ohne Rueckfrage startet: eine Kopie
// unter "Programme", die normale Programme nicht austauschen koennen, und eine
// geplante Aufgabe mit hoechsten Rechten bei der Anmeldung.
#pragma once
#include <windows.h>
#include <string>

namespace aufgabe {

struct Ort {
    std::wstring name;       // der geplanten Aufgabe
    std::wstring ordner;     // dorthin wird der Dienst kopiert
    std::wstring argumente;  // damit startet er
    std::wstring pipe;       // darueber ist er zu erreichen
    bool         probe;
};
Ort Echt();
Ort Probe();   // eigener Name, eigener Ordner, Dienst mit --dry-run

enum Rueckgabe { OK = 0, KEIN_BENUTZER = 10, KOPIEREN = 11, ANLEGEN = 12, LAEUFT_NOCH = 13, KEINE_RECHTE = 14 };

bool Vorhanden(const Ort& o);
bool Starte(const Ort& o);
int  Richte(const Ort& o, const std::wstring& sid);   // braucht Adminrechte
int  Entferne(const Ort& o, bool auchDaten);          // braucht Adminrechte
std::wstring Daten(const Ort& o);                     // was mit Adminrechten geschrieben wird

std::wstring EigeneSid();
bool         GueltigeSid(const std::wstring& sid);
bool         HatAdminrechte();
std::wstring EigenerOrdner();
std::wstring Xml(const std::wstring& exe, const std::wstring& argumente, const std::wstring& sid);

} // namespace aufgabe
