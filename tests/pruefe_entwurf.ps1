# Was wirklich im Entwurf eines Release liegt: vollstaendig, unveraendert, startet.
# release.yml laedt die Dateien dafuer wieder herunter und nennt den Ordner.
[CmdletBinding()] param([Parameter(Mandatory)][string]$Ordner)
$ErrorActionPreference = 'Stop'
$wurzel = Split-Path -Parent $PSScriptRoot
$v = & (Join-Path $PSScriptRoot 'pruefe_version.ps1') -Nur
$zip = "OneClickRGB_v${v}_Portable.zip"
$soll = @($zip, "OneClickRGB_Setup_$v.exe")
$script:rot = @()
function Pruefe($was, [bool]$gut, $dazu = '') { if ($gut) { "  OK   $was" } else { $script:rot += "$was  $dazu"; "  FEHLER $was  $dazu" } }

$da = @(Get-ChildItem $Ordner -File | ForEach-Object Name | Sort-Object)
Pruefe 'genau Zip, Installer und Pruefsummen' (($da -join ' ') -eq (($soll + 'SHA256SUMS.txt' | Sort-Object) -join ' ')) ($da -join ' ')
$summen = @{}
foreach ($z in [IO.File]::ReadAllLines((Join-Path $Ordner 'SHA256SUMS.txt'))) { $s, $n = $z -split '  ', 2; if ($n) { $summen[$n] = $s } }
foreach ($d in $soll) { $p = Join-Path $Ordner $d; Pruefe "Pruefsumme $d" ((Test-Path $p) -and $summen[$d] -eq (Get-FileHash $p -Algorithm SHA256).Hash) }

$ort = Join-Path ([IO.Path]::GetTempPath()) ('ocrgb_entwurf_' + [Guid]::NewGuid().ToString('N').Substring(0, 8))
$p = $null
try {
    Expand-Archive (Join-Path $Ordner $zip) $ort
    $p = Start-Process (Join-Path $ort 'OneClickRGBDienst.exe') '--dry-run' -WorkingDirectory $ort -PassThru
    $r = $null
    foreach ($i in 1..50) {
        try { $r = (& (Join-Path $wurzel 'tools\dienst_ruf.ps1') -Pipe OneClickRGB_Probe -Roh '{"v":1,"befehl":"stand"}') | ConvertFrom-Json } catch { $r = $null }
        if ($r.ok) { break }; Start-Sleep -Milliseconds 200
    }
    Pruefe 'der Dienst aus dem Zip antwortet mit dieser Version' ($r.ok -and $r.version -eq $v -and $r.trocken) "$($r | ConvertTo-Json -Compress)"
} finally {
    if ($p -and -not $p.HasExited) { $p.Kill(); $null = $p.WaitForExit(3000) }
    Remove-Item $ort -Recurse -Force -ErrorAction SilentlyContinue
}
if ($rot) { if ($env:GITHUB_ACTIONS) { '::error title=Entwurf::' + ($rot -join '%0A') }; exit 1 }
"OK      Entwurf ${v}: $($da -join ', ')"
if ($env:GITHUB_ACTIONS) { "::notice title=Entwurf geprueft::" + ((Get-ChildItem $Ordner -File | ForEach-Object { "$($_.Name) $($_.Length) $((Get-FileHash $_.FullName).Hash.ToLower())" }) -join '%0A') }
exit 0
