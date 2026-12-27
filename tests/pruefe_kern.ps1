# Haelt die Grenze des Geraetekerns fest.
#
#   pruefe_kern.ps1            prueft src\
#   pruefe_kern.ps1 -Wurzel    andere Quelle, fuer Gegenproben
#   pruefe_kern.ps1 -Ordner    dazu die fertigen Programme dort
#
# 1. src\kern kennt weder Fenster noch den globalen Zustand der Oberflaeche.
# 2. Ausserhalb spricht nur das Messwerkzeug (src\mess) selbst mit der Hardware.
# 2b. Was mit Adminrechten laeuft, schreibt nicht unter %APPDATA% (src\ablage.h) und
#    laedt nichts ohne Ordner: beides liesse sich von einem normalen Programm umlenken.
# 3. Das fertige Fenster kann es gar nicht: keine hidapi, kein PawnIO, keine Adminrechte.
[CmdletBinding()]
param([string]$Wurzel = "", [string]$Ordner = "")
$ErrorActionPreference = 'Stop'
if (-not $Wurzel) { $Wurzel = Split-Path -Parent $PSScriptRoot }
$src = Join-Path $Wurzel 'src'

$fehler = @()
$kern = @(Get-ChildItem (Join-Path $src 'kern') -File | Where-Object { $_.Extension -in '.h', '.cpp' })
if ($kern.Count -eq 0) { Write-Host 'FEHLER  src\kern ist leer'; exit 1 }
foreach ($f in $kern) {
    foreach ($t in Select-String -LiteralPath $f.FullName -CaseSensitive -Pattern '\bg_[A-Za-z]|\bHWND\b|\bMessageBox|\b(Post|Send)Message|oneclick_rgb_complete|modern_ui') {
        $fehler += "kern\$($f.Name):$($t.LineNumber) greift nach aussen: $($t.Line.Trim())"
    }
}
$zugriff = '\bhid_(open|open_path|write|send_feature_report|read|read_timeout|get_feature_report)\s*\(|pawnio_execute'
foreach ($f in Get-ChildItem $src -File -Recurse | Where-Object { $_.Extension -in '.h', '.cpp' -and (Split-Path -Leaf $_.DirectoryName) -notin 'kern', 'mess' }) {
    $t = @(Select-String -LiteralPath $f.FullName -CaseSensitive -Pattern $zugriff)
    if ($t.Count -eq 0) { continue }
    $fehler += "$($f.Name):$($t[0].LineNumber) spricht am Kern vorbei mit der Hardware"
}

foreach ($f in $kern + @(Get-ChildItem (Join-Path $src 'dienst') -File | Where-Object { $_.Extension -in '.h', '.cpp' })) {
    foreach ($t in Select-String -LiteralPath $f.FullName -CaseSensitive -Pattern 'GetAppDataPath\(\)|CSIDL_APPDATA|RoamingAppData') {
        if ($f.Name -eq 'protokoll.h' -or $t.Line -match 'HatAdminrechte\(\) \?') { continue }
        $fehler += "$($f.Name):$($t.LineNumber) schreibt mit Adminrechten unter APPDATA: $($t.Line.Trim())"
    }
}
foreach ($f in $kern + @(Get-ChildItem (Join-Path $src 'mess') -File | Where-Object { $_.Extension -in '.h', '.cpp' })) {
    foreach ($t in Select-String -LiteralPath $f.FullName -Pattern '^\s*"[\w.]+\.(dll|bin)"|LoadLibrary\w*\(L?"') { $fehler += "$($f.Name):$($t.LineNumber) laedt ohne Ordner: $($t.Line.Trim())" }
}

if ($Ordner) {
    # Der Dienst ist die Gegenprobe: bei ihm muss die Suche fuendig werden.
    foreach ($p in @{ n = 'OneClickRGB.exe'; hw = $false }, @{ n = 'OneClickRGBDienst.exe'; hw = $true }) {
        $t = [Text.Encoding]::GetEncoding(28591).GetString([IO.File]::ReadAllBytes((Join-Path $Ordner $p.n)))
        foreach ($s in 'hidapi.dll', 'pawnio_execute', 'requireAdministrator') {
            if ($t.Contains($s) -ne $p.hw) { $fehler += "$($p.n): '$s' $(if ($p.hw) { 'fehlt' } else { 'gehoert nicht hinein' })" }
        }
    }
}

if ($fehler) { $fehler | ForEach-Object { Write-Host "FEHLER  $_" }; exit 1 }
Write-Host "OK      Kern ohne Fenster und Globales ($($kern.Count) Dateien), Hardware sonst nur in src\mess"
exit 0
