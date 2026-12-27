OneClickRGB v4.0.1
==================

INHALT
------
OneClickRGB.exe        Das Fenster
OneClickRGBDienst.exe  Der Dienst, er spricht mit den Geräten
OneClickRGBMess.exe    Mess- und Testwerkzeug für die Entwicklung
hidapi.dll             USB-Geräte (ASUS Aura, Tastatur, Maus)
PawnIOLib.dll          Arbeitsspeicher (G.Skill)
modules\               Bausteine für PawnIO
PawnIO_setup.exe       PawnIO-Treiber, nur für G.Skill nötig


EINRICHTEN
----------
1. Alle Dateien zusammen in einen Ordner entpacken.
2. OneClickRGB.exe starten, Farbe wählen, APPLY klicken.
   Windows fragt einmal nach Administratorrechten: dabei wird der Dienst nach
   "Programme\OneClickRGB" kopiert und startet künftig mit der Anmeldung.
3. Nur für G.Skill-Arbeitsspeicher: PawnIO_setup.exe einmal ausführen und den
   Rechner neu starten.

Ein älteres OneClickRGB vorher beenden. Sein Autostart über die
Aufgabenplanung wird dabei abgeschaltet, nicht gelöscht.


ENTFERNEN
---------
In diesem Ordner eine Eingabeaufforderung als Administrator öffnen:
  OneClickRGBDienst.exe --entfernen
Danach den Ordner löschen. Die Einstellungen des Fensters liegen in %APPDATA%\OneClickRGB.


GERÄTE
------
- ASUS Aura Mainboard (USB)
- EVision-Tastatur mit Kante (USB)
- SteelSeries Rival 600 (USB)
- G.Skill Trident Z5 RGB und Neo (über PawnIO)

Windows 10 oder 11, 64 Bit.


WENN ETWAS NICHT GEHT
---------------------
Kein Gerät reagiert:
  APPLY klicken und die Frage von Windows bestätigen.
Arbeitsspeicher wird nicht erkannt:
  PawnIO_setup.exe ausführen und den Rechner neu starten.

https://github.com/beastwareteam/OneClickRGB
