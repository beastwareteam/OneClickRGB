OneClickRGB v4.2.0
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
   Windows fragt einmal nach Administratorrechten. Danach startet der Dienst
   bei jeder Anmeldung aus diesem Ordner.
3. Nur für G.Skill-Arbeitsspeicher: PawnIO_setup.exe einmal ausführen und den
   Rechner neu starten.

Ein älteres OneClickRGB vorher beenden. Sein Autostart über die
Aufgabenplanung wird dabei abgeschaltet, nicht gelöscht.

Alles bleibt in diesem Ordner. Einstellungen, Profile und Protokoll liegen in
"daten". Vorhandene Einstellungen werden beim ersten Start übernommen.

Der Dienst hat Administratorrechte. Andere Programme können diesen Ordner
ändern; ein Schadprogramm könnte den Dienst austauschen. Wer das ausschließen
will, nimmt den Installer.


FARBEN ABSTIMMEN
----------------
Sieht eine Farbe auf einem Gerät anders aus als auf den übrigen: Farbe wählen,
"Abstimmen" klicken, Gerät wählen und an den Reglern ziehen, bis es passt.
"Gilt für" entscheidet, ob das nur bei dieser Farbe gilt oder dauerhaft bei
allen. Dauerhaft hilft "Absenkung" gegen einen Stich, etwa Grün im Blau.


NEUE VERSION ODER ANDERER ORDNER
--------------------------------
Neue Version in einen neuen Ordner entpacken oder diesen Ordner verschieben,
dann OneClickRGB.exe starten und APPLY klicken. Die Einstellungen ziehen mit.
Sind Dateien in Benutzung: Fenster beenden und den Dienst wie unten entfernen.


ENTFERNEN
---------
In diesem Ordner eine Eingabeaufforderung als Administrator öffnen:
  OneClickRGBDienst.exe --entfernen
Danach den Ordner löschen. Einstellungen älterer Fassungen können noch in
%APPDATA%\OneClickRGB liegen.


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
