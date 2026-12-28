# Die Pipe des fertigen Dienstes, nur mit --dry-run: wer kommt herein, wer nicht?
#
# Die Rechtefragen brauchen eine Konsole mit Adminrechten (daraus werden Kunden mit
# weniger Rechten gestartet). Ohne sie stehen diese Faelle als UEBERSPRUNGEN da.
[CmdletBinding()] param([string]$Exe = '')
$ErrorActionPreference = 'Stop'
$wurzel = Split-Path -Parent $PSScriptRoot
if (-not $Exe) { $Exe = Join-Path $wurzel 'ausgabe\OneClickRGBDienst.exe' }
$ruf = Join-Path $wurzel 'tools\dienst_ruf.ps1'
$ort = Join-Path ([IO.Path]::GetTempPath()) ('ocrgb_pipe_' + [Guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory $ort | Out-Null
. (Join-Path $PSScriptRoot 'abgesenkt.ps1')
$script:n = 0; $script:rot = 0; $script:aus = 0
function Pruefe($name, [bool]$gut, $dazu = '') {
    $script:n++
    if ($gut) { Write-Host "  OK   $name" } else { $script:rot++; Write-Host "  FEHLER $name  $dazu" }
}
function Rufe([string]$roh) { (& $ruf -Pipe OneClickRGB_Probe -Roh $roh) | ConvertFrom-Json }
# Wartet auf den Kunden. Kommt nichts, steht da, was aus ihm wurde.
function WarteKunde($kunde, $datei) {
    for ($i = 0; $i -lt 300 -and -not (Test-Path $datei) -and $null -eq [Abgesenkt]::Rueckgabe($kunde); $i++) { Start-Sleep -Milliseconds 100 }
    if (Test-Path $datei) { return [IO.File]::ReadAllText($datei) }
    $rc = [Abgesenkt]::Rueckgabe($kunde)
    if ($null -ne $rc) { 'Kunde endete ohne Ausgabe, Rueckgabe 0x{0:X8}' -f $rc } else { 'Kunde antwortet nach 30 s nicht'; Stop-Process -Id $kunde -Force }
}
function Warte($datei) { for ($i = 0; $i -lt 100 -and -not (Test-Path $datei); $i++) { Start-Sleep -Milliseconds 100 }; Start-Sleep -Milliseconds 100; if (Test-Path $datei) { [IO.File]::ReadAllText($datei) } else { 'keine Ausgabe' } }

$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
$einst = Join-Path (Split-Path -Parent $Exe) 'daten\config.json'
function Pruefsumme($p) { [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([IO.File]::ReadAllBytes($p))) }   # Get-FileHash fehlt, wenn PowerShell 7 der Aufrufer ist
$vorher = if (Test-Path $einst) { (Pruefsumme $einst) }
# Ein fremdes Programm war schneller und haelt den Namen, mit freien Plaetzen:
# der Dienst darf sich nicht danebensetzen, sonst teilen sich beide die Kunden.
$fremd = New-Object IO.Pipes.NamedPipeServerStream('OneClickRGB_Probe', 'InOut', 8, 'Message', 'Asynchronous')
$z = Start-Process $Exe '--dry-run' -WorkingDirectory $ort -PassThru
$zu = $z.WaitForExit(3000); if (-not $zu) { $z.Kill(); $z.WaitForExit() }
$fremd.Dispose()
Pruefe 'besetzter Name: der Dienst startet nicht' ($zu -and $z.ExitCode -eq 1)

$d = Start-Process $Exe '--dry-run' -WorkingDirectory $ort -PassThru
try {
    $r = Rufe '{"v":1,"befehl":"stand"}'
    Pruefe 'stand' ($r.ok -and $r.trocken)
    $r = Rufe '{"v":1,"befehl":"setzen","farbe":"#0022FF"}'
    Pruefe 'setzen antwortet mit dem Ergebnis je Geraet' ($r.ok -and $r.farbe -eq '#0022FF' -and $r.ergebnis.tastatur -in 'trocken', 'nicht_gewaehlt')
    $r = Rufe '{"v":1,"befehl":"erkennen"}'
    Pruefe 'erkennen liest den echten Rechner' ($r.ok -and $r.funde -is [array] -and $r.nicht_gelesen -is [array]) ($r | ConvertTo-Json -Compress -Depth 4)
    $r = Rufe '{"v":1,"befehl":"loesche"}'
    Pruefe 'unbekannter Befehl wird abgewiesen' (-not $r.ok -and $r.fehler -eq 'unbekannter_befehl')
    $r = Rufe ('{"v":1,"befehl":"' + ('x' * 6000) + '"}')
    Pruefe 'zu grosse Nachricht wird abgewiesen' (-not $r.ok -and $r.fehler -eq 'zu_gross') ($r | ConvertTo-Json -Compress)
    Pruefe 'danach geht es weiter' (Rufe '{"v":1,"befehl":"stand"}').ok

    $z = Start-Process $Exe '--dry-run' -WorkingDirectory $ort -PassThru
    $zu = $z.WaitForExit(5000); if (-not $zu) { $z.Kill() }
    Pruefe 'zweiter Dienst startet nicht' ($zu -and $z.ExitCode -eq 1)

    $t = $t2 = ''
    & $ruf -Pipe OneClickRGB_Probe -Rechner $env:COMPUTERNAME -Ausgabe "$ort\netz.txt"; $t = Warte "$ort\netz.txt"
    & $ruf -Pipe OneClickRGB_Probe -Rechner '127.0.0.1' -Ausgabe "$ort\netz2.txt"; $t2 = Warte "$ort\netz2.txt"
    Write-Verbose "$t | $t2"; Pruefe 'uebers Netz kommt niemand herein' ($t -like '2 *' -and $t2 -like '2 *') "$t / $t2"

    if ($admin) {
        # Mittlere Stufe ist ein normal gestartetes Programm, also Genie und das
        # Fenster; niedrige Stufe ein Browser-Sandkasten. Jeder Kunde meldet seine
        # Stufe selbst: "runas /trustlevel" und "icacls L" liessen beide auf "hoch".
        $kunde = "$ort\kunde.ps1"
        [IO.File]::WriteAllText($kunde, @"
param(`$aus)
`$g = & "`$env:SystemRoot\System32\whoami.exe" /groups | Out-String
`$stufe = [regex]::Match(`$g, 'S-1-16-(\d+)').Groups[1].Value
`$r = & '$ruf' setzen farbe=#010203 -Pipe OneClickRGB_Probe
try { `$s = New-Object IO.Pipes.NamedPipeServerStream('OneClickRGB_Probe', 'InOut', 8, 'Message'); `$i = 'ANGELEGT'; `$s.Dispose() } catch { `$i = `$_.Exception.InnerException.GetType().Name }
[IO.File]::WriteAllText("`$aus.neu", "`$stufe|`$i|`$r"); [IO.File]::Move("`$aus.neu", `$aus)
"@)
        # Dem Benutzer selbst geben: gehoert %TEMP% nur den Administratoren, duerfte der
        # abgesenkte Kunde nicht einmal sein eigenes Skript lesen.
        & "$env:SystemRoot\System32\icacls.exe" $ort /grant "*$([Security.Principal.WindowsIdentity]::GetCurrent().User.Value):(OI)(CI)F" /T | Out-Null
        foreach ($x in 'm', 'l') { New-Item -ItemType Directory "$ort\$x" | Out-Null }
        & "$env:SystemRoot\System32\icacls.exe" "$ort\l" /setintegritylevel '(OI)(CI)L' | Out-Null
        $ps = "$env:SystemRoot\System32\WindowsPowerShell\v1.0\powershell.exe"
        $km = [Abgesenkt]::Starte("`"$ps`" -NoProfile -ExecutionPolicy Bypass -File `"$kunde`" `"$ort\m\a.txt`"", 8192, "$ort\m")
        $kl = [Abgesenkt]::Starte("`"$ps`" -NoProfile -ExecutionPolicy Bypass -File `"$kunde`" `"$ort\l\a.txt`"", 4096, "$ort\l")
        $m = WarteKunde $km "$ort\m\a.txt"; $l = WarteKunde $kl "$ort\l\a.txt"
        Write-Verbose "mittel: $m"; Write-Verbose "niedrig: $l"
        Pruefe 'ohne Adminrechte: Farbe setzen geht' ($m -like '8192|*"farbe":"#010203"*"ok":true*') $m
        Pruefe 'ohne Adminrechte: danebensetzen geht nicht' ($m -like '8192|UnauthorizedAccessException|*') $m
        Pruefe 'aus einem Sandkasten kommt niemand herein' ($l -like '4096|UnauthorizedAccessException|nicht erreichbar*') $l
    } else { $script:aus += 3; Write-Host '  UEBERSPRUNGEN  drei Rechtefragen, dafuer braucht es Adminrechte' }

    $r = Rufe '{"v":1,"befehl":"beenden"}'
    $zu = $d.WaitForExit(5000)
    Pruefe 'beenden: Antwort kommt noch an, Rueckgabe 0' ($r.ok -and $zu -and $d.ExitCode -eq 0)
    $nachher = if (Test-Path $einst) { (Pruefsumme $einst) }
    Pruefe 'Einstellungen unveraendert' ($vorher -eq $nachher)
} finally {
    if (-not $d.HasExited) { $d.Kill() }
    Start-Sleep -Milliseconds 300
    Remove-Item $ort -Recurse -Force -ErrorAction SilentlyContinue
}
Write-Host ("{0} Pipe: {1} Pruefungen, {2} falsch, {3} uebersprungen" -f $(if ($rot) { 'FEHLER ' } else { 'OK     ' }), $n, $rot, $aus)
exit [int]($rot -gt 0)
