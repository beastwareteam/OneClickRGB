# Änderungen

Die Version steht in `src/version.h`. Jeder Abschnitt hier trägt genau diese Nummer;
`tests\pruefe_version.ps1` vergleicht beides.

## [Unveröffentlicht]

### Neu

- `OneClickRGBDienst.exe`: hält die Beleuchtung ohne Fenster und nimmt Anfragen anderer Programme an
  (`docs/Dienst_Schnittstelle.md`). Das Fenster nutzt ihn noch nicht.
- Byte-Aufzeichnung (`tests\aufzeichnung`): vergleicht, was bei den Geräten ankommt, mit Version 3.6.0.
- Die Versionsnummer steht nur noch in `src/version.h`.

### Geändert

- Die Schreibwege zu den Geräten liegen als eigener Kern in `src/kern`, ohne Fenster und ohne globalen Zustand.
- Alle Mess- und Testschalter liegen in einem eigenen Programm, `OneClickRGBMess.exe`. Das Fenster weist sie ab.

### Behoben

- Die Einstellungen werden erst fertig geschrieben und dann ausgetauscht; ein Abbruch hinterlässt keine halbe Datei.
- `build_native.bat` sperrte mit einem vererbbaren Nur-Lesen-Recht den eigenen nächsten Bau.

## [3.6.0] - 2026-08-31

### Neu

- Energiemanager: Systemlage, Geräteliste, Abschalten mit Rückweg.
- Beleuchtung einzelner Tasten, Belegung aus der Tastatur gelesen.
- Eigene Farbe je ASUS-Kanal.

### Behoben

- Der Aus-Knopf schaltet wirklich aus und stellt beim zweiten Druck den alten Stand her.
- Farbwahl über das Vorschaufeld wird gespeichert und angewendet.
- Die drei Farbregler zeichnen ihre Zahlen und Spuren wieder sauber.
- Schreibwege, die in undokumentierte Bereiche der Tastatur schrieben, sind entfernt.
- `--dry-run` gilt für jeden Schreibweg.
