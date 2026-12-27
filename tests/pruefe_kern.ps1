# Haelt die Grenze des Geraetekerns fest.
#
#   pruefe_kern.ps1            prueft src\
#   pruefe_kern.ps1 -Wurzel    andere Quelle, fuer Gegenproben
#
# 1. src\kern kennt weder Fenster noch den globalen Zustand der Oberflaeche.
# 2. Ausserhalb sprechen nur die unten genannten Dateien selbst mit der Hardware.
[CmdletBinding()]
param([string]$Wurzel = "")
$ErrorActionPreference = 'Stop'
if (-not $Wurzel) { $Wurzel = Split-Path -Parent $PSScriptRoot }
$src = Join-Path $Wurzel 'src'
# Noch nicht umgezogen: die Messfunktionen. Diese Liste wird nur kuerzer.
$ausnahmen = 'hardware_probe.h', 'oneclick_rgb_complete.cpp'

$fehler = @()
$kern = @(Get-ChildItem (Join-Path $src 'kern') -File | Where-Object { $_.Extension -in '.h', '.cpp' })
if ($kern.Count -eq 0) { Write-Host 'FEHLER  src\kern ist leer'; exit 1 }
foreach ($f in $kern) {
    foreach ($t in Select-String -LiteralPath $f.FullName -CaseSensitive -Pattern '\bg_[A-Za-z]|\bHWND\b|\bMessageBox|\b(Post|Send)Message|oneclick_rgb_complete|modern_ui') {
        $fehler += "kern\$($f.Name):$($t.LineNumber) greift nach aussen: $($t.Line.Trim())"
    }
}
$zugriff = '\bhid_(open|open_path|write|send_feature_report|read|read_timeout|get_feature_report)\s*\(|pawnio_execute'
$benutzt = @()
foreach ($f in Get-ChildItem $src -File | Where-Object { $_.Extension -in '.h', '.cpp' }) {
    $t = @(Select-String -LiteralPath $f.FullName -CaseSensitive -Pattern $zugriff)
    if ($t.Count -eq 0) { continue }
    if ($f.Name -in $ausnahmen) { $benutzt += $f.Name; continue }
    $fehler += "$($f.Name):$($t[0].LineNumber) spricht am Kern vorbei mit der Hardware"
}
foreach ($a in $ausnahmen) { if ($a -notin $benutzt) { $fehler += "Ausnahme $a wird nicht mehr gebraucht, bitte streichen" } }

if ($fehler) { $fehler | ForEach-Object { Write-Host "FEHLER  $_" }; exit 1 }
Write-Host "OK      Kern ohne Fenster und Globales ($($kern.Count) Dateien), Ausnahmen: $($benutzt -join ', ')"
exit 0
