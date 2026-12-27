# Installer wie beim Nutzer: installieren, Dienst einrichten, aktualisieren, entfernen;
# danach die Portable-Fassung, auch neben einem Installer.
# Richtet wirklich ein und laeuft deshalb nur auf einem Wegwerf-Rechner von GitHub.
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true') { 'UEBERSPRUNGEN  Installer: nur auf GitHub, hier wuerde er echt installieren'; exit 0 }
$wurzel = Split-Path -Parent $PSScriptRoot
$v = & (Join-Path $PSScriptRoot 'pruefe_version.ps1') -Nur
$setup = Join-Path $wurzel "dist\$v\OneClickRGB_Setup_$v.exe"
$ziel = Join-Path $env:ProgramFiles 'OneClickRGB'
$script:rot = @()
function Pruefe($was, [bool]$gut, $dazu = '') { if ($gut) { "  OK   $was" } else { $script:rot += "$was  $dazu"; "  FEHLER $was  $dazu" } }
function Rufe($exe, $argumente) { $p = Start-Process $exe $argumente -PassThru; if (-not $p.WaitForExit(120000)) { $p.Kill(); return 'haengt' }; $p.ExitCode }
function Aufgabe { [bool](Get-ScheduledTask -TaskPath '\' -TaskName 'OneClickRGB Dienst' -ErrorAction SilentlyContinue) }
function Laeufer { @(Get-Process OneClickRGBDienst -ErrorAction SilentlyContinue).Count }
function Bis([scriptblock]$b) { foreach ($i in 1..100) { if (& $b) { return $true }; Start-Sleep -Milliseconds 100 }; $false }
# Schreibrechte ausser fuer SYSTEM, Administratoren, TrustedInstaller und den Eigentuemer.
function Fremde($pfad) {
    @((Get-Acl $pfad).Access | Where-Object { $_.AccessControlType -eq 'Allow' -and ([int]$_.FileSystemRights -band 0x500D0156) -and
        $_.IdentityReference.Translate([Security.Principal.SecurityIdentifier]).Value -notmatch '^(S-1-5-18|S-1-5-32-544|S-1-3-0|S-1-5-80-.*)$' } | ForEach-Object { "$($_.IdentityReference)" })
}
function Farbe($datei) { $j = [IO.File]::ReadAllText($datei) | ConvertFrom-Json; '{0},{1},{2}' -f $j.red, $j.green, $j.blue }
# Einstellungen einer aelteren Fassung: der Dienst uebernimmt sie und laesst sie liegen.
$alt = Join-Path $env:APPDATA 'OneClickRGB'
New-Item -ItemType Directory -Force $alt | Out-Null
[IO.File]::WriteAllText("$alt\config.json", '{"red":11,"green":22,"blue":33}')
$still = '/VERYSILENT /SUPPRESSMSGBOXES /NORESTART'

$rc = Rufe $setup "$still /LOG=`"$PSScriptRoot\build\setup1.log`""
Pruefe 'installieren' ($rc -eq 0) $rc
foreach ($d in 'OneClickRGB.exe', 'OneClickRGBDienst.exe', 'hidapi.dll', 'PawnIOLib.dll', 'modules\SmbusI801.bin', 'unins000.exe') { Pruefe "$d liegt da" (Test-Path "$ziel\$d") }
Pruefe 'noch kein Dienst: den richtet das erste APPLY ein' (-not (Aufgabe))

$rc = Rufe "$ziel\OneClickRGBDienst.exe" '--einrichten'
Pruefe 'Dienst einrichten' ($rc -eq 0 -and (Aufgabe)) $rc
Pruefe 'Dienst laeuft' (Bis { (Laeufer) -eq 1 }) (Laeufer)

$daten = "$ziel\daten"
Pruefe 'er uebernimmt die alten Einstellungen in den geschuetzten Ordner' ((Bis { Test-Path "$daten\config.json" }) -and (Farbe "$daten\config.json") -eq '11,22,33')
Pruefe 'dort schreiben nur Administratoren' ((Fremde $daten).Count -eq 0 -and (Fremde "$daten\config.json").Count -eq 0) ((Fremde $daten) -join ', ')
Pruefe 'die Gegenprobe erkennt einen offenen Ordner' ((Fremde $alt).Count -gt 0)
Pruefe 'unter APPDATA schreibt er nichts mehr' ((@(Get-ChildItem $alt | ForEach-Object Name) -join ' ') -eq 'config.json') (@(Get-ChildItem $alt | ForEach-Object Name) -join ' ')

$rc = Rufe $setup "$still /LOG=`"$PSScriptRoot\build\setup2.log`""
Pruefe 'aktualisieren bei laufendem Dienst' ($rc -eq 0) $rc
Pruefe 'der alte Dienst ist beendet und ausgetragen' ((Bis { (Laeufer) -eq 0 }) -and -not (Aufgabe))
Pruefe 'die Einstellungen bleiben beim Aktualisieren' ((Farbe "$daten\config.json") -eq '11,22,33')
$rc = Rufe "$ziel\OneClickRGBDienst.exe" '--einrichten'
Pruefe 'und laesst sich wieder einrichten' ($rc -eq 0 -and (Bis { (Laeufer) -eq 1 })) $rc

$rc = Rufe "$ziel\unins000.exe" $still
Pruefe 'entfernen' ($rc -eq 0) $rc
Pruefe 'Dienst und Aufgabe sind weg' ((Bis { (Laeufer) -eq 0 }) -and -not (Aufgabe))
Pruefe 'der Programmordner ist weg' (Bis { -not (Test-Path $ziel) }) ((Get-ChildItem $ziel -Recurse -ErrorAction SilentlyContinue).FullName -join ', ')

# Die Portable-Fassung: alles im eigenen Ordner, auch neben einem Installer.
function Wohin { (Get-ScheduledTask -TaskPath '\' -TaskName 'OneClickRGB Dienst' -ErrorAction SilentlyContinue).Actions[0].Execute }
$port = 'C:\OneClickRGB Portable'
Copy-Item (Join-Path $wurzel "dist\$v\OneClickRGB_v${v}_Portable") $port -Recurse
$inhalt = @(Get-ChildItem $port -Recurse -File).Count
# Erster Start des Fensters: es holt die alten Einstellungen in den eigenen Ordner.
[IO.File]::WriteAllText("$alt\fenster.json", '{"themeId":2}'); New-Item -ItemType Directory "$alt\profiles" | Out-Null; [IO.File]::WriteAllText("$alt\profiles\Abend.rgb", "red=1`n")
$f = Start-Process "$port\OneClickRGB.exe" '--minimized' -PassThru
Pruefe 'erster Start uebernimmt Einstellungen und Profile' ((Bis { (Test-Path "$port\daten\profiles\Abend.rgb") -and (Test-Path "$port\daten\debug.log") }) -and (Farbe "$port\daten\config.json") -eq '11,22,33' -and [IO.File]::ReadAllText("$port\daten\fenster.json") -match '"themeId": *2')
Start-Sleep 2; Pruefe 'und richtet ungefragt keinen Dienst ein' (-not $f.HasExited -and -not (Aufgabe) -and (Laeufer) -eq 0)
Stop-Process -Id $f.Id -Force; $f.WaitForExit()
Remove-Item "$alt\fenster.json", "$alt\profiles" -Recurse -Force
# So sah es nach dem Einrichten von 4.0.0 aus: eine Kopie nur des Dienstes unter "Programme".
New-Item -ItemType Directory "$ziel\modules" | Out-Null
foreach ($d in 'OneClickRGBDienst.exe', 'hidapi.dll', 'PawnIOLib.dll') { Copy-Item "$port\$d" $ziel }
Copy-Item "$port\modules\*.bin" "$ziel\modules"
$rc = Rufe "$ziel\OneClickRGBDienst.exe" '--einrichten'
Pruefe 'Vorbereitung: die Kopie laeuft' ($rc -eq 0 -and (Bis { (Laeufer) -eq 1 }) -and (Wohin) -like "$ziel\*") $rc
$rc = Rufe "$port\OneClickRGBDienst.exe" '--einrichten'
Pruefe 'Portable einrichten' ($rc -eq 0 -and (Bis { (Laeufer) -eq 1 })) $rc
Pruefe 'der Dienst startet aus dem eigenen Ordner' ((Wohin) -eq "$port\OneClickRGBDienst.exe") (Wohin)
Pruefe 'die Kopie von 4.0.0 ist abgeraeumt' (-not (Test-Path "$ziel\OneClickRGBDienst.exe") -and -not (Test-Path "$ziel\modules"))
Pruefe 'mit den alten Einstellungen' ((Bis { Test-Path "$port\daten\config.json" }) -and (Farbe "$port\daten\config.json") -eq '11,22,33')
Pruefe 'neu ist im Ordner nur daten' (@(Get-ChildItem $port -Recurse -File | Where-Object FullName -notlike "$port\daten\*").Count -eq $inhalt)
$null = & (Join-Path $wurzel 'tools\dienst_ruf.ps1') -Pipe OneClickRGB -Roh '{"v":1,"befehl":"beenden"}'
$weg = Bis { (Laeufer) -eq 0 }
$f = Start-Process "$port\OneClickRGB.exe" '--minimized' -PassThru
Pruefe 'ist der Dienst weg, holt ihn das Fenster ohne Rueckfrage zurueck' ($weg -and (Bis { (Laeufer) -eq 1 }))
Stop-Process -Id $f.Id -Force; $f.WaitForExit()
Remove-Item "$ziel\daten" -Recurse -Force -ErrorAction SilentlyContinue   # von der nachgestellten Kopie

$rc = Rufe $setup "$still /LOG=`"$PSScriptRoot\build\setup3.log`""
Pruefe 'ein Installer daneben laesst sie in Ruhe' ($rc -eq 0 -and (Laeufer) -eq 1 -and (Wohin) -like "$port\*") $rc
$rc = Rufe $setup "$still /LOG=`"$PSScriptRoot\build\setup4.log`""
Pruefe 'auch beim Aktualisieren' ($rc -eq 0 -and (Laeufer) -eq 1 -and (Wohin) -like "$port\*") $rc
# Vom Installer zur Portable-Fassung in einem neuen Ordner: der Lichtstand kommt vom Dienst, der Rest vom Fenster.
$null = Rufe "$port\OneClickRGBDienst.exe" '--entfernen'
$rc = Rufe "$ziel\OneClickRGBDienst.exe" '--einrichten'
$null = & (Join-Path $wurzel 'tools\dienst_ruf.ps1') -Pipe OneClickRGB -Roh '{"v":1,"befehl":"setzen","farbe":"#2C3742"}'
$da = Bis { (Test-Path "$ziel\daten\config.json") -and (Farbe "$ziel\daten\config.json") -eq '44,55,66' }
[IO.File]::WriteAllText("$alt\fenster.json", '{"themeId":2}')
$port2 = 'C:\OneClickRGB Neu'; Copy-Item (Join-Path $wurzel "dist\$v\OneClickRGB_v${v}_Portable") $port2 -Recurse
$rc = "$rc,$(Rufe "$port2\OneClickRGBDienst.exe" '--einrichten')"
Pruefe 'vom Installer zur Portable-Fassung ziehen alle Einstellungen mit' ($da -and $rc -eq '0,0' -and (Farbe "$port2\daten\config.json") -eq '44,55,66' -and (Test-Path "$port2\daten\fenster.json")) $rc
Remove-Item "$alt\fenster.json"
$rc = Rufe "$port\OneClickRGBDienst.exe" '--einrichten'
Pruefe 'zurueck in den ersten Ordner' ($rc -eq 0 -and (Wohin) -like "$port\*" -and (Farbe "$port\daten\config.json") -eq '44,55,66') $rc
$rc = Rufe "$ziel\unins000.exe" $still
Pruefe 'und beim Entfernen' ($rc -eq 0 -and (Laeufer) -eq 1 -and (Wohin) -like "$port\*") "$rc, laeuft: $(Laeufer), $(Wohin)"
Pruefe 'der Programmordner ist auch dann weg, wenn es ihn vorher schon gab' (Bis { -not (Test-Path $ziel) }) ("Rest: " + ((Get-ChildItem $ziel -Recurse -Force -ErrorAction SilentlyContinue).FullName -join ', '))
$rc = Rufe "$port\OneClickRGBDienst.exe" '--entfernen'
Pruefe 'Portable entfernen' ($rc -eq 0 -and (Bis { (Laeufer) -eq 0 }) -and -not (Aufgabe)) $rc
Pruefe 'ihre Einstellungen bleiben im Ordner' ((Farbe "$port\daten\config.json") -eq '44,55,66')
Pruefe 'unter APPDATA ist weiter nur das Alte' ((@(Get-ChildItem $alt | ForEach-Object Name) -join ' ') -eq 'config.json')
if ($rot) { '::error title=Installer::' + ($rot -join '%0A'); exit 1 }
'OK      Installer'
exit 0
