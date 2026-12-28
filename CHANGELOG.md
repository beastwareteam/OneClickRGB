# Änderungen

Die Version steht in `src/version.h`. Jeder Abschnitt hier trägt genau diese Nummer;
`tests\pruefe_version.ps1` vergleicht beides.

## [4.3.0] - 2026-12-28

### Neu

- Das Fenster zeigt nur noch die Geräte, die im Rechner stecken, in der Auswahl und beim Abstimmen. Der Hinweis über dem
  Kästchen nennt das Modell. Lässt sich etwas nicht lesen, bleibt das Gerät stehen. Wer später etwas einsteckt, klickt
  „Hardware erkennen“, oder es erscheint mit der nächsten Farbe von selbst.
- Dienst: `stand` nennt mit `da`, was vorhanden ist, `geraete` dazu `modell` und `kennung`. Alles Bisherige bleibt.

### Geändert

- Innen: Die Auswahl läuft über den Namen des Geräts statt über fünf feste Felder. `config.json` und Profile behalten ihre
  Schlüssel; 4.2.0 liest sie weiter.

### Behoben

- Startete der Dienst schnell neu, konnte das Fenster den alten Stand für aktuell halten.

## [4.2.2] - 2026-12-28

### Behoben

- EVision-Tastatur: Verlor sie beim Lesen eine Antwort, wurde trotzdem geschrieben, mit Nullen in acht unbekannten Bytes ihres
  Speichers oder in Profil 0, obwohl ein anderes aktiv war. Jetzt wird bis zu dreimal gefragt; bleibt die Antwort aus, wird
  nichts geschrieben, und das Protokoll sagt es. Das gilt auch für die Kante, das Zurückspielen und das Messwerkzeug.

## [4.2.1] - 2026-12-28

### Geändert

- Der Arbeitsspeicher wird nur noch angesprochen, wenn G.Skill mit DDR5 verbaut ist. Bei anderen Riegeln bleibt der SMBus
  unberührt, und das Protokoll nennt den Grund. Lässt sich die Bestückung nicht lesen, bleibt es wie bisher.
- Innen: Alle Geräte gehen denselben Weg (öffnen, vorbereiten, Farben je Zone schreiben, abschließen, zurücklesen). An den
  gesendeten Bytes ändert sich nichts; 58 aufgezeichnete Fälle sind gleich mit v3.6.0.

## [4.2.0] - 2026-12-28

### Neu

- „Hardware erkennen“: zeigt, was im Rechner steckt und wer es beleuchten kann: Mainboard mit Lichtchip, USB-Geräte,
  Arbeitsspeicher und Grafikkarte. Vier Stufen: OneClickRGB steuert es, Windows kann es (Dynamische Beleuchtung), die Marke
  ist bekannt, aber noch nicht steuerbar, oder keiner Lichtmarke zugeordnet. Dazu nennt es andere Lichtsoftware, die
  gerade läuft.
- „Bericht speichern“ legt den Befund als `daten\erkannte_hardware.json` ab, mit Modellnamen und Kennungen, ohne
  Seriennummern. Verschickt wird nichts.
- Dienst: Befehl `erkennen` (`docs/Dienst_Schnittstelle.md`).

Die Erkennung liest nur. Weitere Marken steuern kann diese Fassung noch nicht.

## [4.1.0] - 2026-12-28

### Neu

- „Abstimmen“: Jedes Gerät lässt sich eigens einstellen, die Aura-Kanäle auch einzeln. „Gilt für“ sagt, wofür:
  - „Nur diese Farbe“: Kommt sie wieder, egal ob aus dem Fenster, einem Profil oder einem anderen Programm, bekommt das Gerät
    genau die abgestimmte. Andere Farben bleiben unberührt.
  - „Alle Farben, dauerhaft“: Rot, Grün, Blau und Helligkeit in Prozent, dazu die „Absenkung“. Sie nimmt Beimischungen zurück
    und lässt volle Farbanteile stehen.
  - „Nur das Thema …“: erscheint, wenn ein anderes Programm sein Thema nennt. Zwei Themen mit derselben Farbe lassen sich so
    verschieden einstellen.
- Dienst: Befehl `abstimmen`, bei `setzen` das Feld `thema` (`docs/Dienst_Schnittstelle.md`).

### Geändert

- Ein Aura-Kanal mit fester Farbe folgt der gemeinsamen wieder, sobald er unter „Abstimmen“ eingestellt wird.
- Das Fenster meldet eine Änderung durch andere Programme nur noch, wenn sich der Lichtstand ändert.

## [4.0.1] - 2026-12-27

### Geändert

- Die Portable-Fassung bleibt vollständig in ihrem Ordner. Der Dienst startet von dort und wird nicht mehr nach
  „Programme“ kopiert; Einstellungen, Profile, Protokoll und Berichte liegen in `daten\` daneben.
- Beim ersten Start werden vorhandene Einstellungen und Profile übernommen: aus dem Ordner, aus dem der Dienst bisher
  startet, sonst aus `%APPDATA%\OneClickRGB`. Die alten Dateien bleiben liegen.
- Wird der Ordner verschoben oder eine neue Fassung woanders entpackt, richtet das nächste APPLY den Dienst von dort ein.
  Eine Dienst-Kopie, die 4.0.0 unter „Programme“ angelegt hat, wird dabei abgeräumt.
- Installierte Fassung: Der Dienst speichert in `%ProgramFiles%\OneClickRGB\daten`, das Fenster weiter unter `%APPDATA%`.
  Eine Portable-Fassung daneben lässt der Installer in Ruhe.

### Behoben

- Antwortete der Dienst nicht rechtzeitig, schickte das Fenster denselben Auftrag in seltenen Fällen ein zweites Mal.
- Nach dem Entfernen konnte ein leerer Ordner unter „Programme“ zurückbleiben.

### Sicherheit

- `PawnIOLib.dll` und `SmbusI801.bin` werden nur noch aus dem Programmordner geladen.
- Installierte Fassung: Was mit Adminrechten geschrieben wird, liegt nicht mehr unter `%APPDATA%`, wo ein anderes
  Programm desselben Benutzers es hätte umlenken können.
- Portable-Fassung: Der Dienst startet mit Adminrechten aus einem Ordner, den Programme des Benutzers ändern können. Ein
  Schadprogramm könnte ihn dort austauschen und so Adminrechte bekommen. Wer das ausschließen will, nimmt den Installer
  (`SECURITY.md`).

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
