# Einrichten und Entfernen des Dienstes als Rundlauf, nur mit --dry-run: eigener
# Aufgabenname, eigener Ordner unter %TEMP%, der gestartete Dienst schreibt nichts.
[CmdletBinding()] param([string]$Ordner = '')
$ErrorActionPreference = 'Stop'
$wurzel = Split-Path -Parent $PSScriptRoot
if (-not $Ordner) { $Ordner = Join-Path $wurzel 'ausgabe' }
$dienst = (Resolve-Path (Join-Path $Ordner 'OneClickRGBDienst.exe')).Path
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) { Write-Host 'FEHLER  Einrichten: UEBERSPRUNGEN, dafuer braucht es eine Konsole mit Adminrechten'; exit 1 }
$name = 'OneClickRGB Dienst Probe'
$ziel = Join-Path ([IO.Path]::GetTempPath()) 'OneClickRGB_Dienst_Probe'
$script:n = 0; $script:rot = 0
function Pruefe($was, [bool]$gut, $dazu = '') { $script:n++; if ($gut) { Write-Host "  OK   $was" } else { $script:rot++; Write-Host "  FEHLER $was  $dazu" } }
function Rufe($argumente) { $p = Start-Process $dienst $argumente -PassThru; if (-not $p.WaitForExit(40000)) { return 'haengt' }; $p.ExitCode }
function Aufgabe($t) { Get-ScheduledTask -TaskPath '\' -TaskName $t -ErrorAction SilentlyContinue }
# %TEMP% kann ein Kurzname sein (C:\Users\RUNNER~1). .NET loest ihn auf, der Dienst nicht.
function Lang($p) { if ($p) { [IO.Path]::GetFullPath($p) } }
function Laeufer { @(Get-Process OneClickRGBDienst -ErrorAction SilentlyContinue | Where-Object { (Lang $_.Path) -like "$ziel\*" }) }
function Bis([scriptblock]$b) { foreach ($i in 1..60) { if (& $b) { return $true }; Start-Sleep -Milliseconds 100 }; return $false }
# Was dem Benutzer gehoert: die echten Aufgaben und der echte Ordner.
function Echtes {
    $t = foreach ($e in 'OneClickRGB Autostart', 'OneClickRGB Dienst') { if ($a = Aufgabe $e) { "$($a.State)" + (Export-ScheduledTask -TaskName $e) } else { 'fehlt' } }
    ($t + (Test-Path (Join-Path $env:ProgramFiles 'OneClickRGB'))) -join '|'
}
if ((Aufgabe $name) -or (Test-Path $ziel)) { Write-Host "FEHLER  Einrichten: Reste einer frueheren Probe ($name, $ziel)"; exit 1 }
$vorher = Echtes
try {
    Pruefe 'ein Systemkonto wird abgelehnt' ((Rufe '--dry-run --einrichten --fuer=S-1-5-18') -eq 10)
    Pruefe 'und nichts angelegt' (-not (Aufgabe $name) -and -not (Test-Path $ziel))

    $rc = Rufe '--dry-run --einrichten'; Pruefe 'Einrichten gelingt' ($rc -eq 0) $rc
    $a = Aufgabe $name
    Pruefe 'Aufgabe startet den kopierten Dienst' ((Lang $a.Actions[0].Execute) -eq "$ziel\OneClickRGBDienst.exe" -and $a.Actions[0].Arguments -eq '--dry-run') $a.Actions[0].Execute
    Pruefe 'mit hoechsten Rechten, ohne Zeitgrenze, auch im Akkubetrieb' ($a.Principal.RunLevel -eq 'Highest' -and $a.Settings.ExecutionTimeLimit -eq 'PT0S' -and -not $a.Settings.DisallowStartIfOnBatteries -and -not $a.Settings.StopIfGoingOnBatteries)
    Pruefe 'bei der Anmeldung dieses Benutzers' ($a.Triggers[0].CimClass.CimClassName -eq 'MSFT_TaskLogonTrigger' -and $a.Principal.LogonType -eq 'Interactive')
    Pruefe 'Dienst laeuft von dort' (Bis { (Laeufer).Count -eq 1 })
    Pruefe 'mit allem, was er braucht' ((Test-Path "$ziel\hidapi.dll") -and (Test-Path "$ziel\PawnIOLib.dll") -and @(Get-ChildItem "$ziel\modules\*.bin").Count -gt 0)
    Pruefe 'die Beschreibung bleibt nicht liegen' (-not (Test-Path "$ziel\aufgabe.xml"))

    $alt = @(Laeufer | ForEach-Object Id)[0]
    $rc = Rufe '--dry-run --einrichten'; Pruefe 'noch einmal ersetzt den laufenden Dienst' ($rc -eq 0) $rc
    Pruefe 'danach laeuft genau ein neuer' (Bis { $l = Laeufer; $l.Count -eq 1 -and $l[0].Id -ne $alt })

    $rc = Rufe '--dry-run --entfernen'; Pruefe 'Entfernen gelingt' ($rc -eq 0) $rc
    Pruefe 'Dienst und Aufgabe sind weg' ((Bis { (Laeufer).Count -eq 0 }) -and -not (Aufgabe $name))
    $rest = @(Get-ChildItem $ziel -Recurse -File -ErrorAction SilentlyContinue | Where-Object Name -ne 'debug.log')
    Pruefe 'und die Dateien' ($rest.Count -eq 0) ($rest -join ', ')
    # Wer sofort wieder entfernt, trifft einen Dienst, der noch nicht antwortet.
    foreach ($i in 1..3) {
        $rc = "$(Rufe '--dry-run --einrichten'),$(Rufe '--dry-run --entfernen')"
        Start-Sleep -Milliseconds 700   # ein uebersehener Dienst waere jetzt da
        $rest = @(Get-ChildItem $ziel -Recurse -File -ErrorAction SilentlyContinue | Where-Object Name -ne 'debug.log')
        Pruefe "sofort nach dem Start entfernt, bleibt nichts ($i)" ($rc -eq '0,0' -and (Laeufer).Count -eq 0 -and $rest.Count -eq 0) "$rc, laeuft: $((Laeufer).Count), $($rest -join ', ')"
        Laeufer | Stop-Process -Force
    }
    Pruefe 'noch einmal Entfernen schadet nicht' ((Rufe '--dry-run --entfernen') -eq 0)
    Pruefe 'echte Aufgaben und Programmordner unveraendert' ((Echtes) -eq $vorher)
} finally {
    Laeufer | Stop-Process -Force
    if (Aufgabe $name) { Unregister-ScheduledTask -TaskName $name -Confirm:$false }
    Start-Sleep -Milliseconds 200
    Remove-Item $ziel -Recurse -Force -ErrorAction SilentlyContinue
}
Write-Host ("{0} Einrichten: {1} Pruefungen, {2} falsch" -f $(if ($rot) { 'FEHLER ' } else { 'OK     ' }), $n, $rot)
exit [int]($rot -gt 0)
