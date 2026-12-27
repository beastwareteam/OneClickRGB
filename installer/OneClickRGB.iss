; OneClickRGB - Installer (Inno Setup 6). Gebaut von tools\paket.ps1:
;   ISCC /DMyAppVersion=x.y.z /DBau=<Paketordner> installer\OneClickRGB.iss
; Die Version steht in src\version.h.
#define MyAppName "OneClickRGB"
#ifndef MyAppVersion
  #error MyAppVersion fehlt: tools\paket.ps1 aufrufen
#endif
#ifndef Bau
  #error Bau fehlt: tools\paket.ps1 aufrufen
#endif
#define MyAppURL "https://github.com/beastwareteam/OneClickRGB"
#define MyAppExeName "OneClickRGB.exe"
#define Dienst "OneClickRGBDienst.exe"

[Setup]
AppId={{A1B2C3D4-E5F6-7890-ABCD-EF1234567890}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppName}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppURL}
AppUpdatesURL={#MyAppURL}/releases
; Fester Ordner: unter "Programme" kann ihn kein normales Programm austauschen (src\ablage.h).
; Waere er waehlbar, laegen zwei Fassungen nebeneinander.
DefaultDirName={autopf}\{#MyAppName}
UsePreviousAppDir=no
DisableDirPage=yes
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
LicenseFile=..\LICENSE
OutputBaseFilename=OneClickRGB_Setup_{#MyAppVersion}
SetupIconFile=..\src\OneClickRGB.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
PrivilegesRequired=admin
; Nur der Autostart-Eintrag unten gehoert dem Benutzer.
UsedUserAreasWarning=no
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "german"; MessagesFile: "compiler:Languages\German.isl"

[CustomMessages]
english.RamTreiber=Install the PawnIO driver (only needed for G.Skill RAM)
german.RamTreiber=PawnIO-Treiber installieren (nur für G.Skill-Arbeitsspeicher nötig)
english.DienstLaeuft=The OneClickRGB service could not be stopped. Close OneClickRGB and try again.
german.DienstLaeuft=Der Dienst von OneClickRGB ließ sich nicht beenden. Bitte OneClickRGB schließen und erneut versuchen.

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "ram"; Description: "{cm:RamTreiber}"; Flags: unchecked

[Files]
Source: "{#Bau}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\{cm:UninstallProgram,{#MyAppName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Registry]
; Den Autostart schaltet man im Fenster ein. Hier wird er nur mit abgeraeumt.
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: none; ValueName: "OneClickRGB"; Flags: dontcreatekey uninsdeletevalue

[Run]
Filename: "{app}\PawnIO_setup.exe"; Flags: waituntilterminated; Tasks: ram
; Den Dienst legt das Fenster beim ersten APPLY an: erst dort steht fest, fuer welchen
; Benutzer.
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#MyAppName}}"; Flags: nowait postinstall skipifsilent runasoriginaluser

[UninstallRun]
Filename: "{app}\{#Dienst}"; Parameters: "--entfernen --auch-daten"; Flags: runhidden waituntilterminated; RunOnceId: "DienstEntfernen"

[UninstallDelete]
; Ordner, die es vor der Installation schon gab, etwa von der Dienst-Kopie aus 4.0.0,
; laesst Inno sonst leer zurueck.
Type: dirifempty; Name: "{app}\modules"
Type: dirifempty; Name: "{app}"

[Code]
// Ein laufender Dienst haelt seine Dateien fest und liefe sonst alt weiter. Das
// naechste APPLY richtet ihn aus der neuen Fassung wieder ein.
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  Alt: String;
  Rc: Integer;
begin
  Result := '';
  Alt := ExpandConstant('{app}\{#Dienst}');
  if FileExists(Alt) then
    // 15: die Aufgabe gehoert einer Portable-Fassung in einem anderen Ordner und bleibt.
    if not Exec(Alt, '--entfernen', '', SW_HIDE, ewWaitUntilTerminated, Rc) or ((Rc <> 0) and (Rc <> 15)) then
      Result := ExpandConstant('{cm:DienstLaeuft}');
end;
