# Einrichten und Entfernen des Dienstes als Rundlauf, nur mit --dry-run: eigener
# Aufgabenname, zwei Kopien der Programme unter %TEMP% (A wie entpackt, B wie
# verschoben oder neu geladen), der gestartete Dienst schreibt nichts an Geraete.
[CmdletBinding()] param([string]$Ordner = '')
$ErrorActionPreference = 'Stop'
$wurzel = Split-Path -Parent $PSScriptRoot
if (-not $Ordner) { $Ordner = Join-Path $wurzel 'ausgabe' }
$Ordner = (Resolve-Path $Ordner).Path
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) { Write-Host 'FEHLER  Einrichten: UEBERSPRUNGEN, dafuer braucht es eine Konsole mit Adminrechten'; exit 1 }
$name = 'OneClickRGB Dienst Probe'
$oben = Join-Path ([IO.Path]::GetFullPath([IO.Path]::GetTempPath())) 'OneClickRGB_Dienst_Probe'
$ziel = "$oben\A"; $neu = "$oben\B ä & x"
$script:n = 0; $script:rot = 0
function Pruefe($was, [bool]$gut, $dazu = '') { $script:n++; if ($gut) { Write-Host "  OK   $was" } else { $script:rot++; Write-Host "  FEHLER $was  $dazu" } }
function Rufe($argumente, $aus = $ziel) { $p = Start-Process "$aus\OneClickRGBDienst.exe" $argumente -PassThru; if (-not $p.WaitForExit(40000)) { return 'haengt' }; $p.ExitCode }
function Aufgabe($t) { Get-ScheduledTask -TaskPath '\' -TaskName $t -ErrorAction SilentlyContinue }
# %TEMP% kann ein Kurzname sein (C:\Users\RUNNER~1). .NET loest ihn auf, der Dienst nicht.
function Lang($p) { if ($p) { [IO.Path]::GetFullPath($p) } }
function Laeufer($in = $oben) { @(Get-Process OneClickRGBDienst -ErrorAction SilentlyContinue | Where-Object { $_.Path -and (Lang $_.Path).StartsWith("$in\") }) }
function Bis([scriptblock]$b) { foreach ($i in 1..60) { if (& $b) { return $true }; Start-Sleep -Milliseconds 100 }; return $false }
# Was dem Benutzer gehoert: die echten Aufgaben und der echte Ordner.
function Echtes {
    $t = foreach ($e in 'OneClickRGB Autostart', 'OneClickRGB Dienst') { if ($a = Aufgabe $e) { "$($a.State)" + (Export-ScheduledTask -TaskName $e) } else { 'fehlt' } }
    ($t + (Test-Path (Join-Path $env:ProgramFiles 'OneClickRGB'))) -join '|'
}
if ((Aufgabe $name) -or (Test-Path $oben)) { Write-Host "FEHLER  Einrichten: Reste einer frueheren Probe ($name, $oben)"; exit 1 }
$vorher = Echtes
function Pruefsumme($p) { [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([IO.File]::ReadAllBytes($p))) }   # Get-FileHash fehlt, wenn PowerShell 7 der Aufrufer ist
function Inhalt($o) { (Get-ChildItem $o -Recurse -File | Where-Object { $_.FullName -notlike "$o\daten\*" -and $_.Name -ne 'debug.log' } | ForEach-Object { "$($_.FullName.Substring($o.Length)) $((Pruefsumme $_.FullName))" }) -join "`n" }
try {
    foreach ($o in $ziel, $neu) {
        New-Item -ItemType Directory $o | Out-Null
        foreach ($d in 'OneClickRGB.exe', 'OneClickRGBDienst.exe', 'hidapi.dll', 'PawnIOLib.dll', 'modules') { Copy-Item "$Ordner\$d" $o -Recurse }
    }
    New-Item -ItemType Directory "$ziel\daten\profiles" | Out-Null
    $rot11 = '{"red":11,"green":22,"blue":33}'
    [IO.File]::WriteAllText("$ziel\daten\config.json", $rot11); [IO.File]::WriteAllText("$ziel\daten\fenster.json", '{"themeId":2}')
    [IO.File]::WriteAllText("$ziel\daten\profiles\Abend.rgb", 'red=1')
    $programme = Inhalt $ziel
    Pruefe 'ein Systemkonto wird abgelehnt' ((Rufe '--dry-run --einrichten --fuer=S-1-5-18') -eq 10)
    Pruefe 'und nichts angelegt' (-not (Aufgabe $name))

    $rc = Rufe '--dry-run --einrichten'; Pruefe 'Einrichten gelingt' ($rc -eq 0) $rc
    $a = Aufgabe $name
    Pruefe 'Aufgabe startet den Dienst aus diesem Ordner' ((Lang $a.Actions[0].Execute) -eq "$ziel\OneClickRGBDienst.exe" -and $a.Actions[0].Arguments -eq '--dry-run') $a.Actions[0].Execute
    Pruefe 'mit hoechsten Rechten, ohne Zeitgrenze, auch im Akkubetrieb' ($a.Principal.RunLevel -eq 'Highest' -and $a.Settings.ExecutionTimeLimit -eq 'PT0S' -and -not $a.Settings.DisallowStartIfOnBatteries -and -not $a.Settings.StopIfGoingOnBatteries)
    Pruefe 'bei der Anmeldung dieses Benutzers' ($a.Triggers[0].CimClass.CimClassName -eq 'MSFT_TaskLogonTrigger' -and $a.Principal.LogonType -eq 'Interactive')
    Pruefe 'Dienst laeuft von dort' (Bis { (Laeufer $ziel).Count -eq 1 })
    Pruefe 'nichts wird kopiert oder bleibt liegen' ((Inhalt $ziel) -eq $programme)
    Pruefe 'die eigenen Einstellungen bleiben' ([IO.File]::ReadAllText("$ziel\daten\config.json") -eq $rot11)

    $alt = @(Laeufer | ForEach-Object Id)[0]
    $rc = Rufe '--dry-run --einrichten'; Pruefe 'noch einmal ersetzt den laufenden Dienst' ($rc -eq 0) $rc
    Pruefe 'danach laeuft genau ein neuer' (Bis { $l = Laeufer; $l.Count -eq 1 -and $l[0].Id -ne $alt })

    # Verschoben oder neu entpackt: der zweite Ordner uebernimmt Aufgabe, Dienst und Einstellungen.
    $rc = Rufe '--dry-run --entfernen' $neu; Pruefe 'ein fremder Ordner entfernt die Aufgabe nicht' ($rc -eq 15 -and (Aufgabe $name) -and (Laeufer $ziel).Count -eq 1) $rc
    $rc = Rufe '--dry-run --einrichten' $neu; Pruefe 'Einrichten aus einem zweiten Ordner' ($rc -eq 0) $rc
    Pruefe 'die Aufgabe zeigt dorthin' ((Lang (Aufgabe $name).Actions[0].Execute) -eq "$neu\OneClickRGBDienst.exe") (Aufgabe $name).Actions[0].Execute
    Pruefe 'nur der neue Dienst laeuft' ((Bis { (Laeufer $neu).Count -eq 1 }) -and (Laeufer $ziel).Count -eq 0)
    Pruefe 'mit den bisherigen Einstellungen' ((Test-Path "$neu\daten\profiles\Abend.rgb") -and [IO.File]::ReadAllText("$neu\daten\config.json") -eq $rot11 -and [IO.File]::ReadAllText("$neu\daten\fenster.json") -eq '{"themeId":2}')
    [IO.File]::WriteAllText("$neu\daten\config.json", '{"red":44}'); [IO.File]::WriteAllText("$neu\daten\fenster.json", '{"themeId":1}')
    $rc = Rufe '--dry-run --einrichten'; Pruefe 'und zurueck: der juengste Lichtstand zieht mit' ($rc -eq 0 -and [IO.File]::ReadAllText("$ziel\daten\config.json") -eq '{"red":44}') $rc
    Pruefe 'alles andere bleibt, wie es dort war' ([IO.File]::ReadAllText("$ziel\daten\fenster.json") -eq '{"themeId":2}')

    $rc = Rufe '--dry-run --entfernen'; Pruefe 'Entfernen gelingt' ($rc -eq 0) $rc
    Pruefe 'Dienst und Aufgabe sind weg' ((Bis { (Laeufer).Count -eq 0 }) -and -not (Aufgabe $name))
    Pruefe 'Programme und Einstellungen bleiben' ((Inhalt $ziel) -eq $programme -and (Test-Path "$ziel\daten\config.json"))
    # Wer sofort wieder entfernt, trifft einen Dienst, der noch nicht antwortet.
    foreach ($i in 1..3) {
        $rc = "$(Rufe '--dry-run --einrichten'),$(Rufe '--dry-run --entfernen')"
        Start-Sleep -Milliseconds 700   # ein uebersehener Dienst waere jetzt da
        Pruefe "sofort nach dem Start entfernt, bleibt nichts ($i)" ($rc -eq '0,0' -and (Laeufer).Count -eq 0) "$rc, laeuft: $((Laeufer).Count)"
        Laeufer | Stop-Process -Force
    }
    $rc = Rufe '--dry-run --entfernen --auch-daten'
    Pruefe 'auf Wunsch gehen auch die Einstellungen des Dienstes' ($rc -eq 0 -and -not (Test-Path "$ziel\daten\config.json") -and (Test-Path "$ziel\daten\profiles\Abend.rgb")) $rc
    Pruefe 'noch einmal Entfernen schadet nicht' ((Rufe '--dry-run --entfernen') -eq 0)
    Pruefe 'echte Aufgaben und Programmordner unveraendert' ((Echtes) -eq $vorher)
} finally {
    Laeufer | Stop-Process -Force
    if (Aufgabe $name) { Unregister-ScheduledTask -TaskName $name -Confirm:$false }
    Start-Sleep -Milliseconds 200
    Remove-Item $oben -Recurse -Force -ErrorAction SilentlyContinue
}
Write-Host ("{0} Einrichten: {1} Pruefungen, {2} falsch" -f $(if ($rot) { 'FEHLER ' } else { 'OK     ' }), $n, $rot)
exit [int]($rot -gt 0)
