<#
    dienst_ruf.ps1 - eine Anfrage an den OneClickRGB-Dienst. Braucht keine Adminrechte.

    .\tools\dienst_ruf.ps1 stand
    .\tools\dienst_ruf.ps1 setzen farbe=#0022FF helligkeit=3
    .\tools\dienst_ruf.ps1 aus
    .\tools\dienst_ruf.ps1 -Roh '{"v":1,"befehl":"stand"}'

    Alle Befehle: docs\Dienst_Schnittstelle.md. Rueckgabe: 0 ok, 1 abgewiesen,
    2 Dienst nicht erreichbar.
#>
[CmdletBinding(PositionalBinding = $false)]
param([Parameter(Position = 0)][string]$Befehl = 'stand', [string]$Roh = '', [string]$Pipe = 'OneClickRGB', [string]$Rechner = '.',
      [string]$Ausgabe = '', [Parameter(ValueFromRemainingArguments = $true)][string[]]$Felder)
$ErrorActionPreference = 'Stop'
if (-not $Roh) {
    $a = [ordered]@{ v = 1; befehl = $Befehl }
    foreach ($f in $Felder) {
        $n, $w = $f -split '=', 2
        $a[$n] = if ($w -match '^\d+$') { [int]$w } elseif ($w -in 'true', 'false') { $w -eq 'true' } else { $w }
    }
    $Roh = $a | ConvertTo-Json -Compress
}
try {
    # Genau diese Rechte: GENERIC_WRITE enthielte "eigene Instanz anlegen", und das weist der Dienst ab.
    $r = [IO.Pipes.PipeAccessRights]'ReadData, WriteData, ReadAttributes, WriteAttributes, ReadExtendedAttributes, WriteExtendedAttributes, ReadPermissions, Synchronize'
    $p = New-Object IO.Pipes.NamedPipeClientStream($Rechner, $Pipe, $r, [IO.Pipes.PipeOptions]::None,
        [Security.Principal.TokenImpersonationLevel]::Identification, [IO.HandleInheritability]::None)
    $p.Connect(2000)
    $p.ReadMode = 'Message'
    $b = [Text.Encoding]::UTF8.GetBytes($Roh)
    $p.Write($b, 0, $b.Length)
    $puffer = New-Object byte[] 16384
    $s = New-Object IO.MemoryStream
    do { $n = $p.Read($puffer, 0, $puffer.Length); $s.Write($puffer, 0, $n) } while (-not $p.IsMessageComplete)
    $antwort = [Text.Encoding]::UTF8.GetString($s.ToArray())
    $p.Dispose()
    $rc = if ($antwort -match '"ok":true') { 0 } else { 1 }
} catch {
    $antwort = "nicht erreichbar: $($_.Exception.InnerException.GetType().Name) $($_.Exception.Message)"
    $rc = 2
}
if ($Ausgabe) { [IO.File]::WriteAllText($Ausgabe, "$rc $antwort") } else { $antwort }
exit $rc
