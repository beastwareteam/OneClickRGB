@echo off
REM Stellt cl.exe bereit, wenn es noch nicht da ist. Ohne setlocal: der Aufrufer
REM braucht die Umgebung. Die Suche uebernimmt vswhere von Microsoft; es liegt immer
REM an derselben Stelle und kennt jede Ausgabe, auch Enterprise und andere Laufwerke.
REM Rueckgabe: 0 = cl.exe steht im Pfad.
"%SystemRoot%\System32\where.exe" cl.exe >nul 2>&1 && exit /b 0
set "OCRGB_VCVARS="
pushd "%ProgramFiles(x86)%\Microsoft Visual Studio\Installer" 2>nul || goto :fehlt
for /f "delims=" %%I in ('.\vswhere.exe -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath') do set "OCRGB_VCVARS=%%I\VC\Auxiliary\Build\vcvars64.bat"
popd
if not defined OCRGB_VCVARS goto :fehlt
call "%OCRGB_VCVARS%" >nul 2>&1
"%SystemRoot%\System32\where.exe" cl.exe >nul 2>&1 && exit /b 0
:fehlt
echo FEHLER: Kein C++-Compiler gefunden. Noetig sind die Visual Studio Build Tools mit
echo "Desktopentwicklung mit C++": https://visualstudio.microsoft.com/downloads/
exit /b 1
