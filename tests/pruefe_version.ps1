# Prueft, dass es nur eine Version gibt: src\version.h.
#
#   pruefe_version.ps1                 Quellen vergleichen
#   pruefe_version.ps1 -Exe <pfad>     zusaetzlich die Angabe im fertigen Programm
#   pruefe_version.ps1 -Release        unter "Unveroeffentlicht" darf nichts mehr stehen
#   pruefe_version.ps1 -Notizen        gibt den Abschnitt der Version aus CHANGELOG.md aus
#   pruefe_version.ps1 -Nur            gibt nur die Version aus (fuer Bauablaeufe)
[CmdletBinding()]
param([string]$Exe = "", [switch]$Release, [switch]$Nur, [switch]$Notizen, [string]$Wurzel = "")
$ErrorActionPreference = 'Stop'
if (-not $Wurzel) { $Wurzel = Split-Path -Parent $PSScriptRoot }
function Lies($p) { [IO.File]::ReadAllText((Join-Path $Wurzel $p), [Text.Encoding]::UTF8) }

$kopf = Lies 'src\version.h'
$teile = foreach ($n in 'MAJOR','MINOR','PATCH') {
    if ($kopf -notmatch "(?m)^#define OCRGB_VERSION_$n (\d+)\s*$") { throw "OCRGB_VERSION_$n fehlt in src\version.h" }
    $Matches[1]
}
$v = $teile -join '.'
if ($Nur) { $v; exit 0 }
if ($Notizen) {
    if ((Lies 'CHANGELOG.md') -notmatch "(?ms)^## \[$([regex]::Escape($v))\][^\n]*\n(.*?)(?=^## \[|\z)") { throw "CHANGELOG.md hat keinen Abschnitt $v" }
    $Matches[1].Trim(); exit 0
}

$fehler = @()
# Wer hier eine eigene Nummer traegt, laeuft beim naechsten Mal auseinander.
foreach ($p in 'src\oneclick_rgb_complete.cpp','src\OneClickRGB.rc','src\mess\OneClickRGBMess.rc','src\dienst\OneClickRGBDienst.rc','installer\OneClickRGB.iss') {
    $i = 0
    foreach ($z in (Lies $p) -split "`r?`n") {
        $i++
        if ($z -match '^\s*(//|;)') { continue }
        if ($z -match '(APP_VERSION|MyAppVersion|FILEVERSION|PRODUCTVERSION|"FileVersion"|"ProductVersion").*\d+[.,]\d+[.,]\d+') {
            $fehler += "${p}:$i traegt eine eigene Versionsnummer"
        }
    }
}
$kurz = ((Lies 'portable\README.txt') -split "`r?`n")[0]
if ($kurz -ne "OneClickRGB v$v") { $fehler += "portable\README.txt nennt '$kurz', erwartet 'OneClickRGB v$v'" }
foreach ($m in [regex]::Matches((Lies 'README.md'), 'OneClickRGB_(?:v|Setup_)(\d+\.\d+\.\d+)')) {
    if ($m.Groups[1].Value -ne $v) { $fehler += "README.md nennt $($m.Value), erwartet $v" }
}
$log = Lies 'CHANGELOG.md'
$abschnitte = [regex]::Matches($log, '(?m)^## \[(\d+\.\d+\.\d+)\]')
if ($abschnitte.Count -eq 0 -or $abschnitte[0].Groups[1].Value -ne $v) { $fehler += "CHANGELOG.md: juengster Abschnitt ist nicht $v" }
if ($Release -and $log -match '(?ms)^## \[Unver.ffentlicht\]\s*?\n(.*?)(?=^## \[)' -and $Matches[1].Trim()) {
    $fehler += "CHANGELOG.md: unter 'Unveroeffentlicht' steht noch etwas"
}
if ($Exe) {
    $i = (Get-Item $Exe).VersionInfo
    foreach ($w in $i.FileVersion, $i.ProductVersion) { if ($w -ne "$v.0") { $fehler += "$Exe traegt '$w', erwartet '$v.0'" } }
    $b = "$($i.FileMajorPart).$($i.FileMinorPart).$($i.FileBuildPart).$($i.FilePrivatePart)"
    if ($b -ne "$v.0") { $fehler += "$Exe traegt binaer '$b'" }
}
if ($fehler) { $fehler | ForEach-Object { "FEHLER  $_" }; exit 1 }
"OK      Version $v ueberall gleich"
