# Das Soll der Byte-Aufzeichnung: v3.6.0.soll, darin ersetzt die Faelle aus geaendert.soll.
#
# v3.6.0.soll bleibt unberuehrt. Jede bewusste Aenderung steht als ganzer Fall in
# geaendert.soll und muss einen Fall ersetzen, der in v3.6.0 anders war.
param([Parameter(Mandatory)][string]$Ziel)
$ErrorActionPreference = 'Stop'
$u = New-Object Text.UTF8Encoding $false
function Faelle([string]$datei) {
    $t = [IO.File]::ReadAllText((Join-Path $PSScriptRoot $datei), $u) -replace "`r", ''
    [regex]::Split($t, '(?m)^(?=## )') | Where-Object { $_.StartsWith('## ') }
}
$neu = @{}
foreach ($f in Faelle 'geaendert.soll') { $neu[$f.Split("`n")[0]] = $f }
$aus = foreach ($f in Faelle 'v3.6.0.soll') {
    $n = $f.Split("`n")[0]
    if (-not $neu.ContainsKey($n)) { $f; continue }
    if ($neu[$n] -ceq $f) { Write-Host "FEHLER  geaendert.soll: '$n' ist wie v3.6.0"; exit 1 }
    $neu[$n]; $neu.Remove($n)
}
if ($neu.Count) { Write-Host "FEHLER  geaendert.soll: kein Fall in v3.6.0: $($neu.Keys -join '; ')"; exit 1 }
[IO.File]::WriteAllText($Ziel, -join $aus, $u)
