@echo off
REM Dienst pruefen: Logik gegen nachgebaute Geraete, dann die Pipe am fertigen
REM Programm (nur --dry-run). Beruehrt keine Hardware und keine Einstellungen.
setlocal enabledelayedexpansion
set HIER=%~dp0
set WURZEL=%HIER%..
set S32=%SystemRoot%\System32
set AUS=%HIER%build\dienst
if defined AUFZ_AUS set AUS=%AUFZ_AUS%
if not exist "%AUS%" mkdir "%AUS%"
call "%WURZEL%\tools\msvc.cmd" || exit /b 2
set SRC=%WURZEL%\src
if defined AUFZ_SRC set SRC=%AUFZ_SRC%
set KERN=
for %%F in ("%SRC%\kern\*.cpp") do set KERN=!KERN! "%%~fF"
copy /y "%WURZEL%\dependencies\PawnIO\modules\SmbusI801.bin" "%AUS%\" >nul
pushd "%AUS%"
cl.exe /nologo /MP /EHsc /std:c++17 /Od /MD /W3 /utf-8 /DUNICODE /D_UNICODE /FI"%HIER%aufzeichnung\ebene.h" ^
  /I"%HIER%aufzeichnung" /I"%SRC%" /I"%WURZEL%\dependencies\hidapi" /I"%WURZEL%\dependencies" ^
  "%HIER%test_dienst.cpp" "%HIER%aufzeichnung\ebene.cpp" "%SRC%\dienst\steuerung.cpp" %KERN% /Fe"test_dienst.exe" ^
  /link /SUBSYSTEM:CONSOLE shell32.lib ole32.lib oleaut32.lib user32.lib advapi32.lib > bau.log 2>&1
if errorlevel 1 ( "%S32%\findstr.exe" /i "error" bau.log & popd & exit /b 2 )
"%AUS%\test_dienst.exe"
set RC=%ERRORLEVEL%
popd
if not "%RC%"=="0" exit /b 1
if /i "%~1"=="nurlogik" exit /b 0
powershell -NoProfile -ExecutionPolicy Bypass -File "%HIER%pruefe_pipe.ps1"
exit /b %ERRORLEVEL%
