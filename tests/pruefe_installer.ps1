# Installer wie beim Nutzer: installieren, Dienst einrichten, aktualisieren, entfernen.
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
if ($rot) { '::error title=Installer::' + ($rot -join '%0A'); exit 1 }
'OK      Installer'
exit 0
