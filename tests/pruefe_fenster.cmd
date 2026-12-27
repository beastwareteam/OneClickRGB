@echo off
REM Fenster pruefen: seine Teile einzeln, dann das fertige Programm gegen einen
REM Probedienst, dann Einrichten und Entfernen. Alles mit --dry-run; keine Hardware,
REM keine Einstellungen, kein Fokus. Die drei teilen sich eine Pipe und laufen
REM deshalb nacheinander, auch nicht neben pruefe_pipe.ps1.
setlocal enabledelayedexpansion
set HIER=%~dp0
set WURZEL=%HIER%..
set S32=%SystemRoot%\System32
set AUS=%HIER%build\fenster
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
pushd "%AUS%"
cl.exe /nologo /MP /EHsc /std:c++17 /Od /MD /W3 /utf-8 /DUNICODE /D_UNICODE /I"%SRC%" /I"%WURZEL%\dependencies\hidapi" /I"%WURZEL%\dependencies" ^
  "%HIER%test_fenster.cpp" "%SRC%\dienst\kunde.cpp" "%SRC%\dienst\pipe.cpp" "%SRC%\dienst\aufgabe.cpp" /Fe"test_fenster.exe" ^
  /link /SUBSYSTEM:CONSOLE shell32.lib ole32.lib user32.lib advapi32.lib > bau.log 2>&1
if errorlevel 1 ( "%S32%\findstr.exe" /i "error" bau.log & popd & exit /b 2 )
"%AUS%\test_fenster.exe"
set RC=%ERRORLEVEL%
popd
if not "%RC%"=="0" exit /b 1
if /i "%~1"=="nurteile" exit /b 0
powershell -NoProfile -ExecutionPolicy Bypass -File "%HIER%pruefe_fenster.ps1"
if errorlevel 1 set RC=1
powershell -NoProfile -ExecutionPolicy Bypass -File "%HIER%pruefe_einrichten.ps1"
if errorlevel 1 set RC=1
exit /b %RC%
