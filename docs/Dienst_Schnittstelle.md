# Schnittstelle des Dienstes

`OneClickRGBDienst.exe` ist der einzige Teil von OneClickRGB, der dauerhaft auf Geräte schreibt. Das Fenster, Genie und
Skripte fragen ihn über eine lokale Pipe.

| | |
|---|---|
| Pipe | `\\.\pipe\OneClickRGB`, mit `--dry-run` `\\.\pipe\OneClickRGB_Probe` |
| Format | eine Nachricht je Anfrage, eine je Antwort, JSON in UTF-8, höchstens 4096 Byte je Anfrage |
| Fassung | jede Anfrage trägt `"v": 1` |
| Zugang | derselbe Windows-Benutzer, dieser Rechner, ab normaler Vertrauensstufe; Adminrechte sind nicht nötig |
| Grenze | 20 Anfragen je Sekunde, kurz bis 40; Anwendungen liegen mindestens 250 ms auseinander |

Beim Öffnen genau die Rechte `0x0012019B` verlangen. `GENERIC_WRITE` enthält „eigene Instanz anlegen“, und das weist
Windows hier ab. Danach auf Nachrichten-Lesemodus stellen. Ein Beispiel ist `tools\dienst_ruf.ps1`.

## Befehle

| Befehl | Wirkung |
|---|---|
| `stand` | aktueller Lichtstand und Ergebnis der letzten Anwendung |
| `geraete` | Geräte, was von ihnen im Rechner steckt (siehe unten), und die Namen der möglichen Effekte |
| `setzen` | ändert, was angegeben ist, und wendet es an |
| `aus` | merkt sich den Stand und schaltet dunkel |
| `zurueck` | stellt den Stand vor `aus` wieder her |
| `anwenden` | setzt die Geräte zurück und schreibt den Stand neu |
| `einstellungen` | die acht Aura-Kanäle mit Name, LED-Zahl, `korrektur`, eigener Farbe, `abstimmung` und der Farbe, die sie jetzt bekommen (`bekommt`); dasselbe für die übrigen Geräte, dazu das Board und das `thema` |
| `kanal` | ändert einen Aura-Kanal, siehe unten |
| `abstimmen` | legt fest, was ein Gerät aus der gemeinsamen Farbe macht: bei einer Farbe, unter einem Thema oder dauerhaft, siehe unten |
| `erkennen` | sieht nach, welche Hardware im Rechner steckt; liest nur, siehe unten |
| `tasten_lesen` | die Tasten, die die Tastatur meldet, mit Farbe, dazu das aktive Profil |
| `tasten_setzen` | schreibt Farben einzelner Tasten in die Tabelle der Tastatur und liest sie zurück |
| `meldungen` | die letzten höchstens 100 Zeilen des Dienstes; `seit` gibt nur neuere als diese Nummer |
| `beenden` | beendet den Dienst; die Beleuchtung bleibt, wie sie ist |

Felder von `setzen`, alle freiwillig:

| Feld | Wert |
|---|---|
| `farbe` | `"#RRGGBB"` |
| `thema` | für welches Thema eines anderen Programms die Farbe gilt, 1 bis 80 Byte, oder `null`. Es gilt, bis jemand eine andere Farbe ohne `thema` setzt |
| `helligkeit` | 0 bis 4 |
| `tempo` | 0 bis 5 |
| `tastatur`, `kante` | ein Name aus `geraete` |
| `an` | z. B. `{"maus": false}`; Geräte: `aura`, `maus`, `tastatur`, `kante`, `ram` |
| `einschalten` | `true` schaltet nach `aus` wieder ein. Ohne dieses Feld bleibt es dunkel, und die Werte werden nur gemerkt |
| `warten` | `false` antwortet sofort, ohne das Ergebnis abzuwarten; gilt auch für `aus`, `zurueck`, `anwenden` |

Felder von `kanal`: `nummer` (0 bis 7, Pflicht), `an`, `korrektur` (wie bei `abstimmen`), `farbe` (`"#RRGGBB"` oder `null`: folgt wieder der gemeinsamen Farbe), `zeigen` (`false` merkt nur). Bei
ausgeschalteter Beleuchtung bleibt der Kanal dunkel. `gesendet` sagt, ob etwas abgeschickt wurde.

Felder von `abstimmen`: `geraet` (Pflicht, wie bei `an`), `kanal` (nur bei `aura`; ohne ihn alle Kanäle), `zeigen` (`false`
merkt nur) und genau eines von dreien:

| Feld | Wirkung |
|---|---|
| `farbe` | was das Gerät bei der gemeinsamen Farbe `bei` bekommt (ohne `bei` die jetzige, Schwarz geht nicht). Mit `thema` gilt es nur, solange dieses Thema gilt. `null` vergisst die Einstellung |
| `korrektur` | gilt dauerhaft für alle Farben: `r`, `g`, `b` in Prozent (0 bis 200, neutral 100), `absenkung` (0 bis 200, neutral 0), `helligkeit` in Prozent (0 bis 100). Nicht genannte Werte bleiben, `null` stellt alle auf neutral |
| `alle` | `true` vergisst alle Farben des Geräts, auch die mit Thema. Die Korrektur bleibt |

Es gilt immer nur eines: die Einstellung des Themas, sonst die der Farbe, sonst die Korrektur. Eine eingestellte Farbe kommt
genau so an, andere Farben berührt sie nicht. `absenkung` rechnet jeden Farbanteil x (0 bis 1) zu x hoch (1 + absenkung/100):
Volle Anteile bleiben, Beimischungen gehen zurück; bei 120 wird aus `#0022FF` `#0003FF`. Gemerkt werden bis zu 100 Farben je
Gerät, danach fällt die älteste weg. Ein Kanal mit fester `farbe` folgt nach dem Einstellen einer Farbe wieder der
gemeinsamen. Die Antwort nennt `abstimmung`, `korrektur` und `bekommt` des Geräts.

    {"v":1,"befehl":"abstimmen","geraet":"maus","bei":"#86FF10","farbe":"#B4DC00"}

    {"v":1,"befehl":"abstimmen","geraet":"aura","kanal":1,"korrektur":{"absenkung":120}}

`erkennen` antwortet mit `funde`, `programme` (andere Lichtsoftware, die läuft) und `nicht_gelesen` (`mainboard`, `usb`,
`ram`, `grafikkarte`, `programme`: diese Quelle gab nichts her, der Befund dort ist unbekannt). Ein Fund nennt `art`, `marke`,
`name`, `kennung`, `anzahl` und `stand`:

| `stand` | Bedeutung |
|---|---|
| `gesteuert` | OneClickRGB hat einen Treiber; `geraet` ist der Name aus `an`, `ergebnis` das der letzten Anwendung. Beim Arbeitsspeicher ist erst mit `ergebnis` belegt, dass die Riegel Leuchtdioden haben |
| `windows` | meldet sich als HID LampArray; die Dynamische Beleuchtung von Windows kann es |
| `marke` | die Marke ist bekannt, einen Treiber gibt es noch nicht. Ob dieses Modell leuchtet, ist offen |
| `offen` | keiner Marke zugeordnet |

Felder von `tasten_setzen`: `farben` nennt Tasten als `"Spalte,Reihe"`, z. B. `{"0,1": "#FF0000"}`; nicht genannte Tasten
behalten ihre Farbe. `modus` ist 0, 4, 9, 19, 20 oder `null`. Allein geschickt wird er nur gemerkt. Welcher dieser Modi die
Tastenfarben anzeigt, ist nicht gemessen; `bestaetigt` belegt den Speicher der Tastatur, nicht das Licht.

Eine Anfrage gilt ganz oder gar nicht. Ein unbekanntes Feld wird abgewiesen, nicht übergangen.

    {"v":1,"befehl":"setzen","farbe":"#0022FF"}

    {"v":1,"ok":true,"angewendet":true,"offen":false,"aus":false,"trocken":false,"version":"4.3.0",
     "farbe":"#0022FF","helligkeit":4,"tempo":2,"tastatur":"static","kante":"static",
     "an":{"aura":true,"maus":true,"tastatur":true,"kante":true,"ram":true},
     "da":{"aura":true,"maus":true,"tastatur":true,"kante":true,"ram":true},
     "ergebnis":{"aura":"gesendet","maus":"gesendet","tastatur":"bestaetigt","kante":"bestaetigt","ram":"gesendet"}}

## Was `da` bedeutet

`stand` nennt je Gerät, ob es im Rechner steckt; `geraete` dazu `modell` und `kennung`, wie sie sich melden.

| Wert | Bedeutung |
|---|---|
| `true` | gefunden, oder es hat eine Farbe angenommen. Beim Arbeitsspeicher heißt es: passende Riegel; ob sie leuchten, sagt `ergebnis` |
| `false` | nicht gefunden. Geschrieben wird trotzdem, wenn es in `an` gewählt ist; gelingt das, wird daraus `true` |
| `null` | unbekannt: nicht lesbar, oder der Dienst läuft mit `--dry-run` |

Nachgesehen wird beim Start des Dienstes und bei `erkennen`. Ändert sich etwas, steigt `nummer`.

## Was `ergebnis` bedeutet

| Wert | Bedeutung |
|---|---|
| `bestaetigt` | geschrieben, zurückgelesen und gleich. Das sagt, was das Gerät gespeichert hat, nicht ob es leuchtet |
| `gesendet` | geschrieben; dieses Gerät lässt sich nicht zurücklesen |
| `abweichung` | zurückgelesen, aber anders als gewünscht |
| `fehler` | Gerät fehlt oder antwortet nicht |
| `nicht_gewaehlt` | in `an` abgeschaltet |
| `trocken` | der Dienst läuft mit `--dry-run` |
| `unbekannt` | noch nichts angewendet, oder ein Kanal wurde nur gemerkt; das nächste `setzen` schreibt neu |

`angewendet: false` heißt: Es war nichts zu tun, oder die Beleuchtung ist ausgeschaltet. `offen: true` heißt: Eine
Anwendung läuft noch. `nummer` steigt mit jeder Änderung: ist sie gleich geblieben, hat niemand etwas verstellt. Nach
einem Neustart des Dienstes beginnt sie höher als zuvor.

## Fehler

`{"v":1,"ok":false,"fehler":"…","text":"…"}` mit `kein_json`, `fassung`, `unbekannter_befehl`, `unbekanntes_feld`,
`ungueltig`, `nichts_zurueck`, `beschaeftigt`, `nicht_erreichbar`, `zu_oft`, `zu_gross` oder `intern`.

`nicht_erreichbar` kommt nicht vom Dienst, sondern vom Fenster selbst: Es hat keine Antwort bekommen.

## Einrichten und Entfernen

Das Fenster richtet den Dienst beim ersten APPLY ein; Windows fragt dabei einmal nach Adminrechten. Von Hand, in einer
Konsole mit Adminrechten:

    OneClickRGBDienst.exe --einrichten [--fuer=<SID>]
    OneClickRGBDienst.exe --entfernen [--auch-daten]

`--einrichten` legt die Aufgabe „OneClickRGB Dienst“ an und startet sie. Sie startet den Dienst bei der Anmeldung mit
Adminrechten, und zwar aus dem Ordner, in dem er liegt; kopiert wird nichts. Zeigte sie auf einen anderen Ordner, wird
der Dienst dort beendet und sein Lichtstand übernommen. Eine Aufgabe „OneClickRGB Autostart“ älterer Fassungen wird
angehalten, nicht gelöscht; `--entfernen` schaltet sie wieder ein. `--auch-daten` löscht die Einstellungen des Dienstes.
`--fuer` nennt das Konto, wenn die Adminrechte von einem anderen kommen. Mit `--dry-run` geschieht dasselbe unter
eigenem Namen.

| Rückgabe | Bedeutung |
|---|---|
| 0 | fertig, oder der Dienst wurde beendet |
| 1 | die Pipe ist vergeben |
| 3 | ein Dienst oder eine Messung läuft schon |
| 4 | ein älteres OneClickRGB läuft und würde dazwischenschreiben |
| 10 | kein gültiges Benutzerkonto |
| 12 | die Aufgabe ließ sich nicht anlegen oder löschen |
| 13 | der laufende Dienst beendet sich nicht |
| 14 | keine Adminrechte |
| 15 | die Aufgabe gehört einem anderen Ordner und bleibt |

## Was der Dienst bewusst nicht kann

Keine Dateipfade, keine freien Bytes, keine Modusbytes außerhalb der Liste, kein Abschalten von Geräten in Windows. Er
läuft mit Adminrechten und nimmt Anfragen ohne Adminrechte an; alles, was hier steht, darf jedes Programm des Benutzers.
