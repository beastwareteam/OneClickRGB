# Packt den fertigen Bau zum Verteilen: Zip, Installer, Pruefsummen.
#
#   paket.ps1                    ausgabe\ nach dist\<Version>\
#   paket.ps1 -MitInstaller      bricht ab, wenn Inno Setup fehlt (so ruft es GitHub)
#
# Die Version kommt aus src\version.h. Veroeffentlicht wird hier nichts.
[CmdletBinding()]
param([string]$Bau = "", [string]$Ziel = "", [switch]$MitInstaller)
$ErrorActionPreference = 'Stop'
$wurzel = Split-Path -Parent $PSScriptRoot
if (-not $Bau) { $Bau = Join-Path $wurzel 'ausgabe' }
$v = & (Join-Path $wurzel 'tests\pruefe_version.ps1') -Nur
if (-not $Ziel) { $Ziel = Join-Path $wurzel "dist\$v" }

$programme = 'OneClickRGB.exe', 'OneClickRGBDienst.exe', 'OneClickRGBMess.exe'
foreach ($p in $programme) {
    $pfad = Join-Path $Bau $p
    $nr = (Get-Item $pfad).VersionInfo.FileVersion
    if ($nr -ne "$v.0") { throw "$p traegt $nr, erwartet $v.0 - erst build_native.bat" }
    # Ohne diese Laufzeit startet das Programm auf einem frischen Windows nicht.
    $text = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($pfad))
    if ($text -match '(?i)(MSVCP|VCRUNTIME)\d+(_\d+)?\.dll') { throw "$p braucht $($Matches[0])" }
}

$name = "OneClickRGB_v${v}_Portable"
$ordner = Join-Path $Ziel $name
if (Test-Path $ordner) { Remove-Item -Recurse -Force $ordner }
New-Item -ItemType Directory -Force (Join-Path $ordner 'modules') | Out-Null
foreach ($d in $programme + 'hidapi.dll', 'PawnIOLib.dll') { Copy-Item (Join-Path $Bau $d) $ordner }
Copy-Item (Join-Path $wurzel 'dependencies\PawnIO\modules\*.bin') (Join-Path $ordner 'modules')
foreach ($d in 'portable\README.txt', 'portable\PawnIO_setup.exe', 'LICENSE') { Copy-Item (Join-Path $wurzel $d) $ordner }

$zip = Join-Path $Ziel "$name.zip"
if (Test-Path $zip) { Remove-Item $zip }
Compress-Archive -Path (Join-Path $ordner '*') -DestinationPath $zip
$fertig = @($zip)

$iscc = @((Get-Command ISCC.exe -ErrorAction SilentlyContinue).Source, "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe") |
    Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
if ($iscc) {
    & $iscc /Qp "/DMyAppVersion=$v" "/DBau=$ordner" "/O$Ziel" (Join-Path $wurzel 'installer\OneClickRGB.iss')
    if ($LASTEXITCODE -ne 0) { throw "Installer nicht gebaut (ISCC $LASTEXITCODE)" }
    $fertig += Join-Path $Ziel "OneClickRGB_Setup_$v.exe"
} elseif ($MitInstaller) { throw 'Inno Setup 6 fehlt' }
else { 'HINWEIS Inno Setup fehlt, es entsteht nur das Zip' }

$summen = foreach ($f in $fertig) { "$((Get-FileHash $f -Algorithm SHA256).Hash.ToLower())  $(Split-Path -Leaf $f)" }
[IO.File]::WriteAllText((Join-Path $Ziel 'SHA256SUMS.txt'), ($summen -join "`n") + "`n")
$summen
