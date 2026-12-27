# Der Prueflauf auf GitHub. Was fehlschlaegt, steht zusaetzlich als Meldung am
# Lauf: die Protokolle selbst liest nur, wer angemeldet ist.
$block = ''
$rot = [Collections.Generic.List[string]]::new()
& cmd.exe /c "$PSScriptRoot\run_all.cmd" 2>&1 | ForEach-Object {
    $z = "$_"
    $z
    if ($z -match '^# (\d)/\d') { $block = $Matches[1] }
    # Die Pruefungen melden Erfolge mit "OK", deren Namen duerfen "Fehler" enthalten.
    elseif ($z -notmatch '^\s*OK\b' -and $z -cmatch 'FAIL|FEHLER|ABWEICHUNG|\berror [A-Z]|Exception|^\s+\+ ') { $rot.Add("[$block] $z") }
}
$rc = $LASTEXITCODE
if ($rc -ne 0) { "::error title=Prueflauf::" + (($rot | Select-Object -First 60) -join '%0A') }
exit $rc
