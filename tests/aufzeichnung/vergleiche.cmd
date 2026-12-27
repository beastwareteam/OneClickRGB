@echo off
REM ================================================
REM OneClickRGB - Byte-Vergleich gegen v3.6.0
REM
REM   vergleiche.cmd            aktuelle Fassung gegen v3.6.0.soll
REM   vergleiche.cmd referenz   v3.6.0.soll aus der Marke v3.6.0 neu erzeugen
REM
REM Beruehrt keine Hardware: hidapi ist nicht gelinkt, PawnIO nachgebaut.
REM ================================================
setlocal enabledelayedexpansion
set HIER=%~dp0
set WURZEL=%HIER%..\..
set S32=%SystemRoot%\System32
REM AUFZ_SRC / AUFZ_AUS: andere Quelle und Ablage, damit Gegenproben an Kopien
REM nebeneinander laufen koennen.
set AUS=%HIER%..\build\aufzeichnung
if defined AUFZ_AUS set AUS=%AUFZ_AUS%
if not exist "%AUS%" mkdir "%AUS%"

"%S32%\where.exe" cl.exe >nul 2>&1
if errorlevel 1 (
    for %%B in ("C:\Program Files" "C:\Program Files (x86)") do for %%Y in (2022 2019) do for %%E in (Community Professional BuildTools) do (
        if not defined VCVARS if exist "%%~B\Microsoft Visual Studio\%%Y\%%E\VC\Auxiliary\Build\vcvars64.bat" set "VCVARS=%%~B\Microsoft Visual Studio\%%Y\%%E\VC\Auxiliary\Build\vcvars64.bat"
    )
    if not defined VCVARS ( echo FEHLER: Visual Studio nicht gefunden & exit /b 2 )
    call "!VCVARS!" >nul 2>&1
)

set SRC=%WURZEL%\src
if defined AUFZ_SRC set SRC=%AUFZ_SRC%
set ZIEL=%AUS%\ist.aufz
set KERN=
REM v3.6.0 war eine Datei. Heute stehen die Schreibwege in src\kern.
set QUELLE=%HIER:\=/%huellen.h
if /i "%~1"=="referenz" (
    if exist "%AUS%\v360" rmdir /s /q "%AUS%\v360"
    mkdir "%AUS%\v360"
    git -C "%WURZEL%" archive -o "%AUS%\v360.tar" v3.6.0 src || exit /b 2
    "%SystemRoot%\System32\tar.exe" -xf "%AUS%\v360.tar" -C "%AUS%\v360" || exit /b 2
    set SRC=%AUS%\v360\src
    set ZIEL=%HIER%v3.6.0.soll
    set QUELLE=!SRC:\=/!/oneclick_rgb_complete.cpp
) else (
    for %%F in ("%SRC%\kern\*.cpp") do set KERN=!KERN! "%%~fF"
)

copy /y "%WURZEL%\dependencies\PawnIO\modules\SmbusI801.bin" "%AUS%\" >nul
pushd "%AUS%"
del /q *.obj faelle.exe >nul 2>&1
cl.exe /nologo /MP /EHsc /std:c++17 /Od /MD /W3 /DUNICODE /D_UNICODE /FI"%HIER%ebene.h" ^
  /DQUELLE="\"%QUELLE%\"" ^
  /I"%HIER%." /I"%SRC%" /I"%WURZEL%\dependencies\hidapi" /I"%WURZEL%\dependencies" ^
  "%HIER%faelle.cpp" "%HIER%ebene.cpp" %KERN% /Fe"faelle.exe" ^
  /link /SUBSYSTEM:CONSOLE shell32.lib advapi32.lib setupapi.lib comctl32.lib comdlg32.lib user32.lib gdi32.lib ole32.lib > bau.log 2>&1
if errorlevel 1 ( "%S32%\findstr.exe" /i "error" bau.log & popd & exit /b 2 )
"%AUS%\faelle.exe" "%ZIEL%"
set RC=%ERRORLEVEL%
popd
if not %RC%==0 ( echo FEHLER: Aufzeichnung brach ab & exit /b 2 )
if /i "%~1"=="referenz" ( echo Referenz geschrieben: %ZIEL% & exit /b 0 )

"%S32%\fc.exe" /b "%HIER%v3.6.0.soll" "%ZIEL%" >nul
if errorlevel 1 (
    echo ABWEICHUNG von v3.6.0 - erste Unterschiede:
    git --no-pager diff --no-index --no-color -U2 "%HIER%v3.6.0.soll" "%ZIEL%" 2>nul > "%AUS%\unterschied.log"
    powershell -NoProfile -Command "Get-Content -Encoding UTF8 -TotalCount 40 '%AUS%\unterschied.log'"
    exit /b 1
)
"%S32%\findstr.exe" /b /c:"## " "%ZIEL%" > "%AUS%\faelle.log"
for /f %%N in ('%S32%\find.exe /c /v "" ^< "%AUS%\faelle.log"') do echo GLEICH: %%N Faelle, Bytes, Pausen und Meldungen wie v3.6.0
exit /b 0
