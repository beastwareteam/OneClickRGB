// Der Weg zum SMBus ueber PawnIO (Modul SmbusI801).
//
// Am SMBus haengen neben den Leuchtdioden auch der Datenspeicher der Riegel und bei DDR5
// ihre Spannungsregler. Hier wird deshalb nie gesucht oder ausprobiert: ein Treiber nennt
// die Adresse, die er kennt.
#pragma once
#include "kern/geraete.h"

class Smbus {
public:
    Smbus() = default;
    ~Smbus() { Schliesse(); }
    Smbus(const Smbus&) = delete;
    Smbus& operator=(const Smbus&) = delete;

    // nullptr: offen. Sonst der Grund, "" wenn es dafuer keinen Text gibt.
    const wchar_t* Oeffne();
    void Schliesse();

    int     Byte(uint8_t adr);                                  // -1: niemand antwortet
    void    Schreibe(uint8_t adr, uint8_t befehl, uint8_t wert);
    void    SchreibeWort(uint8_t adr, uint8_t befehl, uint16_t wert);
    uint8_t Lies(uint8_t adr, uint8_t befehl);

private:
    int Tausche(uint8_t adr, char lesen, uint8_t befehl, int art, i2c_smbus_data& d);

    HMODULE          dll_ = NULL;
    HANDLE           griff_ = NULL;
    pawnio_execute_t exec_ = nullptr;
    pawnio_close_t   zu_ = nullptr;
};
