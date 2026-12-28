# Das fertige Fenster gegen einen Probedienst, beide mit --dry-run und unsichtbar.
#
# Das Fenster startet mit der Vertrauensstufe eines normalen Programms. Dass sein
# Manifest keine Adminrechte verlangt, prueft pruefe_kern.ps1. Geklickt wird mit
# Nachrichten an die Bedienelemente; Maus und Fokus bleiben unberuehrt.
[CmdletBinding()] param([string]$Ordner = '')
$ErrorActionPreference = 'Stop'
$wurzel = Split-Path -Parent $PSScriptRoot
if (-not $Ordner) { $Ordner = Join-Path $wurzel 'ausgabe' }
$Ordner = (Resolve-Path $Ordner).Path
$ruf = Join-Path $wurzel 'tools\dienst_ruf.ps1'
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) { Write-Host 'FEHLER  Fenster: UEBERSPRUNGEN, dafuer braucht es eine Konsole mit Adminrechten'; exit 1 }
. (Join-Path $PSScriptRoot 'abgesenkt.ps1')
Add-Type @'
using System; using System.Runtime.InteropServices; using System.Text;
public static class F {
    [DllImport("user32", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindowW(string k, string t);
    [DllImport("user32", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindowExW(IntPtr e, IntPtr n, string k, string t);
    [DllImport("user32")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32")] public static extern IntPtr SendMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32", CharSet = CharSet.Unicode, EntryPoint = "SendMessageW")] static extern IntPtr Hole(IntPtr h, uint m, IntPtr w, StringBuilder s);
    [DllImport("user32")] public static extern IntPtr GetDlgItem(IntPtr h, int id);
    [DllImport("user32")] public static extern IntPtr GetWindow(IntPtr h, uint n);
    [DllImport("user32")] public static extern bool IsWindow(IntPtr h);
    [DllImport("user32")] public static extern int GetWindowLongW(IntPtr h, int n);
    [DllImport("user32")] public static extern bool GetWindowRect(IntPtr h, int[] r);
    [DllImport("user32")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32")] public static extern bool ShowWindow(IntPtr h, int n);
    [DllImport("user32")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32")] public static extern bool SetWindowPos(IntPtr h, IntPtr n, int x, int y, int b, int c, uint f);
    public static string Text(IntPtr h) { var s = new StringBuilder(32768); Hole(h, 13, (IntPtr)s.Capacity, s); return s.ToString(); }
}
'@
$script:n = 0; $script:rot = 0
function Pruefe($name, [bool]$gut, $dazu = '') { $script:n++; if ($gut) { Write-Host "  OK   $name" } else { $script:rot++; Write-Host "  FEHLER $name  $dazu" } }
function Bis([scriptblock]$b, $ms = 6000) { $u = [Diagnostics.Stopwatch]::StartNew(); while ($u.ElapsedMilliseconds -lt $ms) { if (& $b) { return $true }; Start-Sleep -Milliseconds 60 }; return $false }
function Dienst([string]$felder) { (& $ruf -Pipe OneClickRGB_Probe -Roh "{`"v`":1,$felder}") | ConvertFrom-Json }
function Stand { Dienst '"befehl":"stand"' }
function Klick($id, $code = 0) { $null = [F]::PostMessageW($script:h, 0x111, [IntPtr]($id + $code * 65536), [IntPtr]::Zero) }
function Hex { [F]::Text([F]::GetDlgItem($script:h, 1003)) }
function Regler($id, $wert) { $s = [F]::GetDlgItem($script:h, $id); $null = [F]::SendMessageW($s, 0x405, [IntPtr]1, [IntPtr]$wert); $null = [F]::PostMessageW($script:h, 0x114, [IntPtr]4, $s) }
function StarteDienst($dazu = '') { Start-Process $dienst "--dry-run $dazu" -WorkingDirectory $ort -PassThru }
function Kaesten { (1030..1035 | Where-Object { [F]::GetWindowLongW([F]::GetDlgItem($script:h, $_), -16) -band 0x10000000 }) -join ' ' }   # WS_VISIBLE: das Fenster selbst ist versteckt

$ort = Join-Path ([IO.Path]::GetTempPath()) ('ocrgb_fenster_' + [Guid]::NewGuid().ToString('N').Substring(0, 8))
New-Item -ItemType Directory $ort | Out-Null
$fenster = "$ort\OneClickRGB.exe"; $dienst = "$ort\OneClickRGBDienst.exe"
foreach ($x in 'OneClickRGB.exe', 'OneClickRGBDienst.exe', 'hidapi.dll') { Copy-Item (Join-Path $Ordner $x) $ort }
$daten = Join-Path $env:APPDATA 'OneClickRGB'
function Pruefsumme($p) { [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([IO.File]::ReadAllBytes($p))) }   # Get-FileHash fehlt, wenn PowerShell 7 der Aufrufer ist
function Spur { ('config.json', 'fenster.json' | ForEach-Object { $p = Join-Path $daten $_; if (Test-Path $p) { (Pruefsumme $p) } else { 'fehlt' } }) + "$((Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' -ErrorAction SilentlyContinue).OneClickRGB)" -join '|' }
$vorher = Spur; $vorn = [F]::GetForegroundWindow()
$d = StarteDienst; $f = $null
try {
    $f = Get-Process -Id ([Abgesenkt]::Starte("`"$fenster`" --dry-run --minimized", 8192, $ort))
    $da = Bis { $script:h = [F]::FindWindowW('OneClickRGBFenster_Probe', [NullString]::Value); $script:h -ne [IntPtr]::Zero }
    Pruefe 'startet ohne Adminrechte' ($da -and -not $f.HasExited)
    if (-not $da) { throw 'das Fenster kam nicht' }
    $gruen = [string][char]0x2705
    Pruefe 'findet den Dienst' (Bis { [F]::Text($h).Contains($gruen) }) ([F]::Text($h))
    Pruefe 'bleibt unsichtbar' (-not [F]::IsWindowVisible($h))

    Klick 1101; Pruefe 'Rot kommt beim Dienst an' (Bis { (Stand).farbe -eq '#FF0000' })
    Regler 1007 2; Pruefe 'Helligkeitsregler kommt an' (Bis { (Stand).helligkeit -eq 2 })
    Klick 1105; Pruefe 'Aus schaltet aus' (Bis { (Stand).aus })
    Klick 1105; Pruefe 'noch einmal stellt wieder her' (Bis { $s = Stand; -not $s.aus -and $s.farbe -eq '#FF0000' })

    Start-Sleep -Milliseconds 1300   # die eigene Antwort muss durch sein
    $null = Dienst '"befehl":"setzen","farbe":"#123456","tastatur":"rainbow"'
    Pruefe 'fremde Aenderung erscheint im Fenster' (Bis { (Hex) -eq '#123456' }) (Hex)
    Pruefe 'auch der Effekt' ([int][F]::SendMessageW([F]::GetDlgItem($h, 1020), 0x147, [IntPtr]::Zero, [IntPtr]::Zero) -eq 9)

    $null = Dienst '"befehl":"aus"'; $null = Bis { [F]::Text([F]::GetDlgItem($h, 0)) -or $true } 1500; Start-Sleep -Milliseconds 1300
    Klick 1003 0x200; Start-Sleep -Milliseconds 700
    Pruefe 'ein verlassenes Farbfeld schaltet nichts ein' ((Stand).aus)
    Klick 1105; Pruefe 'Aus-Knopf schaltet nach fremdem Aus wieder ein' (Bis { $s = Stand; -not $s.aus -and $s.farbe -eq '#123456' })

    Start-Sleep -Milliseconds 1200
    Regler 1004 200; Klick 1105
    Pruefe 'Aus direkt nach dem Regler' (Bis { $s = Stand; $s.aus -and $s.farbe -eq '#C83456' }) ((Stand) | ConvertTo-Json -Compress)
    Start-Sleep -Milliseconds 700; Pruefe 'und es bleibt aus' ((Stand).aus)
    Klick 1105; $null = Bis { -not (Stand).aus }

    $ab = (Dienst '"befehl":"meldungen"').bis
    Klick 1112; Pruefe 'Geraete zuruecksetzen kommt an' (Bis { (Dienst "`"befehl`":`"meldungen`",`"seit`":$ab").zeilen -match 'Reset' })

    # Erkennen: liest nur, und der Bericht bleibt im eigenen Ordner.
    function ErkFenster { $x = [IntPtr]::Zero; while (($x = [F]::FindWindowExW([IntPtr]::Zero, $x, '#32770', 'Erkannte Hardware')) -ne [IntPtr]::Zero) { if ([F]::GetWindow($x, 4) -eq $h) { return $x } }; [IntPtr]::Zero }
    $vorErk = (Stand).nummer
    Klick 1116; Pruefe 'Erkennen oeffnet sich' (Bis { ($script:e2 = ErkFenster) -ne [IntPtr]::Zero })
    Pruefe 'unsichtbar wie das Hauptfenster' (-not [F]::IsWindowVisible($e2))
    Pruefe 'und zeigt einen Befund' (Bis { [F]::Text([F]::GetDlgItem($e2, 6600)) -like 'Nur gelesen*' } 15000) ([F]::Text([F]::GetDlgItem($e2, 6600)))
    $null = [F]::PostMessageW($e2, 0x111, [IntPtr]6502, [IntPtr]::Zero)
    Pruefe 'der Bericht ist gespeichert' (Bis { [F]::Text([F]::GetDlgItem($e2, 6600)) -like 'Gespeichert:*' }) ([F]::Text([F]::GetDlgItem($e2, 6600)))
    $bericht = ([F]::Text([F]::GetDlgItem($e2, 6600)) -replace '^Gespeichert: ', '')
    Pruefe 'ohne Pfade und Seriennummern' ((Test-Path $bericht) -and [IO.File]::ReadAllText($bericht) -match '"funde"' -and [IO.File]::ReadAllText($bericht) -notmatch 'HID#|Users|serial')
    $null = [F]::PostMessageW($e2, 0x111, [IntPtr]2, [IntPtr]::Zero); Pruefe 'und wieder zu' (Bis { -not [F]::IsWindow($e2) })
    Pruefe 'verstellt wurde nichts' ((Stand).nummer -eq $vorErk)

    # Abstimmen: ein eigenes Fenster neben dem Hauptfenster, das nichts sperrt.
    $null = Dienst '"befehl":"setzen","farbe":"#0022FF"'; $null = Bis { (Hex) -eq '#0022FF' }
    function Abst { (Dienst '"befehl":"einstellungen"').abstimmung }
    function AbstFenster { $x = [IntPtr]::Zero; while (($x = [F]::FindWindowExW([IntPtr]::Zero, $x, '#32770', 'Abstimmen')) -ne [IntPtr]::Zero) { if ([F]::GetWindow($x, 4) -eq $h) { return $x } }; [IntPtr]::Zero }
    function Zug($id, $wert) { $s = [F]::GetDlgItem($script:a, $id); $null = [F]::SendMessageW($s, 0x405, [IntPtr]1, [IntPtr]$wert); $null = [F]::PostMessageW($script:a, 0x114, [IntPtr]8, $s) }
    Klick 1115; Pruefe 'Abstimmen oeffnet sich' (Bis { ($script:a = AbstFenster) -ne [IntPtr]::Zero })
    Pruefe 'unsichtbar wie das Hauptfenster' (-not [F]::IsWindowVisible($a))
    Pruefe 'mit der Maus und der gemeinsamen Farbe' (Bis { [int][F]::SendMessageW([F]::GetDlgItem($a, 6412), 0x400, [IntPtr]::Zero, [IntPtr]::Zero) -eq 255 })
    Zug 6411 3; Pruefe 'der Regler stimmt die Maus ab' (Bis { $m = (Abst).maus; $m -and $m[0].bei -eq '#0022FF' -and $m[0].farbe -eq '#0003FF' }) ((Abst) | ConvertTo-Json -Compress -Depth 4)
    Pruefe 'die gemeinsame Farbe bleibt' ((Stand).farbe -eq '#0022FF' -and (Hex) -eq '#0022FF')
    Start-Sleep -Milliseconds 1600
    $null = Dienst '"befehl":"setzen","farbe":"#86FF10"'
    Pruefe 'eine neue gemeinsame Farbe erscheint auch hier' (Bis { [int][F]::SendMessageW([F]::GetDlgItem($a, 6410), 0x400, [IntPtr]::Zero, [IntPtr]::Zero) -eq 0x86 })
    Zug 6413 60; Pruefe 'der Farbton laesst sich schieben' (Bis { @((Abst).maus).Count -eq 2 -and (Abst).maus[1].farbe -eq '#FFFF10' }) ((Abst) | ConvertTo-Json -Compress -Depth 4)
    $null = [F]::PostMessageW($a, 0x111, [IntPtr]6420, [IntPtr]::Zero); Pruefe 'diese Farbe zuruecksetzen' (Bis { @((Abst).maus).Count -eq 1 })
    $null = [F]::PostMessageW($a, 0x111, [IntPtr]6421, [IntPtr]::Zero); Pruefe 'alle zuruecksetzen' (Bis { @((Abst).maus).Count -eq 0 })
    # Gilt fuer: ohne Thema zwei Eintraege, der letzte ist dauerhaft; mit Thema steht es obenan.
    function Gilt($i) { $s = [F]::GetDlgItem($a, 6401); $null = [F]::SendMessageW($s, 0x14E, [IntPtr]$i, [IntPtr]::Zero); $null = [F]::PostMessageW($a, 0x111, [IntPtr](6401 + 65536), $s) }
    function Eintraege { [int][F]::SendMessageW([F]::GetDlgItem($a, 6401), 0x146, [IntPtr]::Zero, [IntPtr]::Zero) }
    function Korr { (Dienst '"befehl":"einstellungen"').korrektur.maus }
    Pruefe 'ohne Thema zwei Geltungen' ((Eintraege) -eq 2)
    Gilt 1; Start-Sleep -Milliseconds 300; Zug 6413 120
    Pruefe 'dauerhaft absenken' (Bis { (Korr).absenkung -eq 120 }) ((Korr) | ConvertTo-Json -Compress)
    Pruefe 'das ist kein Farbpunkt' (@((Abst).maus).Count -eq 0)
    $null = [F]::PostMessageW($a, 0x111, [IntPtr]6420, [IntPtr]::Zero); Pruefe 'und wieder neutral' (Bis { (Korr).absenkung -eq 0 })
    Start-Sleep -Milliseconds 1600
    $null = Dienst '"befehl":"setzen","farbe":"#0022FF","thema":"ozean"'
    Pruefe 'ein Thema erscheint in der Auswahl' (Bis { (Eintraege) -eq 3 })
    Gilt 0; Start-Sleep -Milliseconds 300; Zug 6411 9
    Pruefe 'nur fuer das Thema abgestimmt' (Bis { $m = (Abst).maus; $m -and $m[0].thema -eq 'ozean' -and $m[0].farbe -eq '#0009FF' }) ((Abst) | ConvertTo-Json -Compress -Depth 4)
    $null = [F]::PostMessageW($a, 0x111, [IntPtr]6421, [IntPtr]::Zero); $null = Bis { @((Abst).maus).Count -eq 0 }
    $null = [F]::PostMessageW($a, 0x111, [IntPtr]6422, [IntPtr]::Zero); Pruefe 'und wieder zu' (Bis { -not [F]::IsWindow($a) })

    $z = Start-Process $fenster '--dry-run --minimized' -WorkingDirectory $ort -PassThru
    Pruefe 'zweiter Start endet von selbst' ($z.WaitForExit(5000) -and $z.ExitCode -eq 0)
    Pruefe 'und holt aus dem Autostart nichts hervor' (-not [F]::IsWindowVisible($h))
    $null = [F]::SetWindowPos($h, [IntPtr]::Zero, -9000, -9000, 0, 0, 0x15)
    $z = Start-Process $fenster '--dry-run' -WorkingDirectory $ort -PassThru
    Pruefe 'zweiter Start holt das erste hervor' ((Bis { [F]::IsWindowVisible($h) }) -and $z.WaitForExit(5000))
    Pruefe 'es bleibt bei einem Fenster' ([F]::FindWindowExW([IntPtr]::Zero, $h, 'OneClickRGBFenster_Probe', [NullString]::Value) -eq [IntPtr]::Zero)
    $null = [F]::ShowWindow($h, 0)

    $null = Dienst '"befehl":"beenden"'; $null = $d.WaitForExit(5000)
    Pruefe 'merkt, dass der Dienst fehlt' (Bis { -not [F]::Text($h).Contains($gruen) })
    Klick 1101; Start-Sleep -Milliseconds 2500   # lang genug fuer vergebliche Versuche; nicht Blau, damit startet der Dienst
    Pruefe 'ohne Nachricht stehen alle Geraete da' ((Kaesten) -eq '1030 1031 1032 1033 1034') (Kaesten)
    $d = StarteDienst '--ohne=maus,ram'
    Pruefe 'der Wunsch wartet auf den Dienst' (Bis { (Stand).farbe -eq '#FF0000' } 9000)

    # Was nicht im Rechner steckt, verschwindet aus der Auswahl; der Rest rueckt auf, seine Wahl bleibt.
    Pruefe 'fehlende Geraete verschwinden' (Bis { (Kaesten) -eq '1030 1032 1034' }) (Kaesten)
    function Links($id) { $r = New-Object int[] 4; $null = [F]::GetWindowRect([F]::GetDlgItem($h, $id), $r); $r[0] }
    Pruefe 'ohne Luecke' ((Links 1032) - (Links 1030) -eq 120 -and (Links 1034) - (Links 1032) -eq 120)
    Pruefe 'gewaehlt bleibt gewaehlt' ((Stand).an.maus -and (Stand).an.ram)
    Klick 1115; $null = Bis { ($script:a = AbstFenster) -ne [IntPtr]::Zero }
    Pruefe 'auch beim Abstimmen fehlen sie' ([int][F]::SendMessageW([F]::GetDlgItem($a, 6400), 0x146, [IntPtr]::Zero, [IntPtr]::Zero) -eq 6)
    $null = [F]::PostMessageW($a, 0x111, [IntPtr]6422, [IntPtr]::Zero); $null = Bis { -not [F]::IsWindow($a) }
    $null = Dienst '"befehl":"beenden"'; $null = $d.WaitForExit(5000)   # gleich weiter: das Fenster hat die Luecke vielleicht nie bemerkt
    $d = StarteDienst '--ohne=aura,maus,tastatur,kante,ram'
    Pruefe 'ganz ohne Geraete steht dort ein Satz' (Bis { (Kaesten) -eq '1035' } 9000) (Kaesten)
    Klick 1115; $null = Bis { ($script:a = AbstFenster) -ne [IntPtr]::Zero }; Zug 6411 3; $null = [F]::PostMessageW($a, 0x111, [IntPtr]6420, [IntPtr]::Zero); Start-Sleep -Milliseconds 600
    $null = [F]::PostMessageW($a, 0x111, [IntPtr]6422, [IntPtr]::Zero); Pruefe 'Abstimmen ohne Geraete schadet nicht' ((Bis { -not [F]::IsWindow($a) }) -and -not $f.HasExited)
    $null = Dienst '"befehl":"beenden"'; $null = $d.WaitForExit(5000); $null = Bis { -not [F]::Text($h).Contains($gruen) }
    $d = StarteDienst
    Pruefe 'und sie kommen wieder' (Bis { (Kaesten) -eq '1030 1031 1032 1033 1034' } 9000) (Kaesten)
    Klick 1101; $null = Bis { (Stand).farbe -eq '#FF0000' }

    $null = $f.Handle   # ohne ihn gibt es nachher keinen Ausgangswert
    $u = [Diagnostics.Stopwatch]::StartNew(); Klick 3000
    Pruefe 'Beenden dauert keine Ewigkeit' ($f.WaitForExit(4000)) $u.ElapsedMilliseconds
    Pruefe 'und ist kein Absturz' ($f.HasExited -and $f.ExitCode -eq 0) ('Ausgang 0x{0:X}' -f $f.ExitCode)
    Pruefe 'das Licht bleibt dabei, wie es ist' ((Stand).farbe -eq '#FF0000' -and -not (Stand).aus)

    # Der Schritt mit Adminrechten: nur fuer dasselbe Konto, im Probelauf ohne Wirkung.
    $e = "$ort\daten\energie_ergebnis.txt"
    $z = Start-Process $fenster '--dry-run --energie-anwenden --fuer=S-1-5-21-1-2-3-4' -WorkingDirectory $ort -PassThru -Wait
    Pruefe 'Energieschritt fuer ein anderes Konto wird abgelehnt' ($z.ExitCode -eq 5 -and -not (Test-Path $e))
    $sid = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
    $z = Start-Process $fenster "--dry-run --energie-zurueck --fuer=$sid" -WorkingDirectory $ort -PassThru -Wait
    Pruefe 'Energieschritt meldet sein Ergebnis' ($z.ExitCode -eq 0 -and [IO.File]::ReadAllText($e) -like '`[DRY`]*')
    Pruefe 'und nichts davon unter APPDATA' (-not (Test-Path (Join-Path $daten 'energie_ergebnis.txt')))

    Pruefe 'Einstellungen und Autostart unveraendert' ((Spur) -eq $vorher)
    Pruefe 'niemandem den Fokus genommen' ([F]::GetForegroundWindow() -ne $h)
} finally {
    if ($f -and -not $f.HasExited) { $f.Kill() }
    if (-not $d.HasExited) { $d.Kill() }
    Start-Sleep -Milliseconds 300
    Remove-Item $ort -Recurse -Force -ErrorAction SilentlyContinue
}
Write-Host ("{0} Fenster: {1} Pruefungen, {2} falsch" -f $(if ($rot) { 'FEHLER ' } else { 'OK     ' }), $n, $rot)
exit [int]($rot -gt 0)
