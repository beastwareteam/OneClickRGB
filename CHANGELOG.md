# Änderungen

Die Version steht in `src/version.h`. Jeder Abschnitt hier trägt genau diese Nummer;
`tests\pruefe_version.ps1` vergleicht beides.

## [4.0.1] - 2026-12-27

### Sicherheit

- Was mit Adminrechten geschrieben wird, liegt jetzt in `%ProgramFiles%\OneClickRGB\daten` statt unter `%APPDATA%`. Dort
  hätte ein anderes Programm desselben Benutzers den Ordner umlenken und den Dienst an eine fremde Stelle schreiben
  lassen können. Das betraf den Dienst und den Schritt „Anwenden“ im Energiemanager, und auch Version 3.6.0.
- `PawnIOLib.dll` und `SmbusI801.bin` werden nur noch aus dem Programmordner geladen.

### Geändert

- Der Dienst übernimmt die bisherigen Einstellungen beim ersten Start; die alte Datei bleibt unverändert liegen.
- Beim Entfernen werden auch die Einstellungen des Dienstes gelöscht, beim Aktualisieren bleiben sie.

## [4.0.0] - 2026-12-27

### Neu

- `OneClickRGBDienst.exe`: hält die Beleuchtung ohne Fenster und nimmt Anfragen anderer Programme an
  (`docs/Dienst_Schnittstelle.md`). Beim ersten APPLY richtet das Fenster ihn ein.
- Ändert ein anderes Programm die Beleuchtung, zeigt das Fenster es an.
- Byte-Aufzeichnung (`tests\aufzeichnung`): vergleicht, was bei den Geräten ankommt, mit Version 3.6.0.
- Die Versionsnummer steht nur noch in `src/version.h`.
- Zip und Installer mit Prüfsummen (`SHA256SUMS.txt`), gebaut und geprüft auf GitHub.

### Geändert

- Das Fenster läuft ohne Adminrechte und spricht nur noch mit dem Dienst. Es schreibt selbst auf kein Gerät.
- Schließt man das Fenster, bleibt die Beleuchtung bestehen; Standby und Aufwachen übernimmt der Dienst.
- Fensterlage, Thema, Sprache und Energiemanager stehen in `fenster.json`, der Lichtstand weiter in `config.json`.
- Der Energiemanager fragt erst beim Anwenden oder Zurücknehmen nach Adminrechten.
- Ein zweiter Start holt das laufende Fenster nach vorn.
- Die Schreibwege zu den Geräten liegen als eigener Kern in `src/kern`, ohne Fenster und ohne globalen Zustand.
- Alle Mess- und Testschalter liegen in einem eigenen Programm, `OneClickRGBMess.exe`. Das Fenster weist sie ab.
- Die Programme brauchen keine installierte Visual-C++-Laufzeit mehr.
- Der Installer beendet beim Aktualisieren den alten Dienst und räumt ihn beim Entfernen ab. Die früheren
  `install.bat`, `install_manual.bat` und `uninstall.bat` entfallen.

### Behoben

- Die Einstellungen werden erst fertig geschrieben und dann ausgetauscht; ein Abbruch hinterlässt keine halbe Datei.
- `dryrun.bat`, `test_edge_only.bat` und `test_mouse_only.bat` beenden kein laufendes OneClickRGB mehr.
- Der Autostart lässt sich auch bei einem frischen Benutzerkonto einschalten.
- „Exit“ im Symbol neben der Uhr und der Neustart nach einem Sprachwechsel beenden das Programm sauber statt mit
  einem Absturz.
- Entfernen und Aktualisieren erkennen auch einen Dienst, der gerade erst startet.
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
