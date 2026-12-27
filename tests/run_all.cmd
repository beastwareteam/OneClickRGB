@echo off
REM ================================================
REM OneClickRGB - alle automatisierbaren Pruefungen
REM
REM Keine dieser Pruefungen schreibt auf Hardware. Sie belegen, dass die App nur
REM dort schreibt, wo sie darf, nur meldet, was sie zurueckgelesen hat, und unter
REM --dry-run gar nicht schreibt.
REM
REM Was hier NICHT geprueft werden kann: ob ein Effekt sichtbar laeuft. Dafuer
REM gibt es tools\edge_probe_session.ps1 - die schreibt auf Hardware und braucht
REM einen Menschen davor.
REM
REM Aufruf: tests\run_all.cmd
REM ================================================
setlocal enabledelayedexpansion

cd /d "%~dp0.."
set FAIL=0

echo.
echo ################################################
echo # 1/7  Unit-Tests (cli_args.h, effect_limits.h, channel_config.h)
echo ################################################
call "%~dp0run_tests.cmd"
if errorlevel 1 set /a FAIL+=1

echo.
echo ################################################
echo # 2/7  Selbsttest kbdump_diff.ps1
echo ################################################
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0test_kbdump_diff.ps1"
if errorlevel 1 set /a FAIL+=1

echo.
echo ################################################
echo # 3/7  Build
echo ################################################
REM Das laufende OneClickRGB wird nicht mehr beendet: es kommt aus einem anderen
REM Ordner und sperrt ausgabe\ nicht.
call "%~dp0..\build_native.bat" >"%~dp0build\build.log" 2>&1
if errorlevel 1 (
    echo [FAIL] Build fehlgeschlagen - siehe tests\build\build.log
    type "%~dp0build\build.log"
    set /a FAIL+=1
) else (
    echo [OK] Build erfolgreich
)

echo.
echo ################################################
echo # 4/7  Dry-Run-Wache am fertigen Binary
echo ################################################
if not exist "%~dp0..\ausgabe\OneClickRGBMess.exe" (
    echo [SKIP] kein Binary vorhanden
    set /a FAIL+=1
) else (
    powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0..\tools\check_dryrun_flags.ps1"
    if errorlevel 1 set /a FAIL+=1
)

echo.
echo ################################################
echo # 5/7  Bytes wie v3.6.0, Grenze des Kerns, eine Version
echo ################################################
call "%~dp0aufzeichnung\vergleiche.cmd"
if errorlevel 1 set /a FAIL+=1
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0pruefe_kern.ps1" -Ordner "%~dp0..\ausgabe"
if errorlevel 1 set /a FAIL+=1
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0pruefe_version.ps1" -Exe "%~dp0..\ausgabe\OneClickRGB.exe"
if errorlevel 1 set /a FAIL+=1
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0pruefe_version.ps1" -Exe "%~dp0..\ausgabe\OneClickRGBMess.exe"
if errorlevel 1 set /a FAIL+=1
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0pruefe_version.ps1" -Exe "%~dp0..\ausgabe\OneClickRGBDienst.exe"
if errorlevel 1 set /a FAIL+=1

echo.
echo ################################################
echo # 6/7  Dienst: Logik und Pipe
echo ################################################
call "%~dp0pruefe_dienst.cmd"
if errorlevel 1 set /a FAIL+=1

echo.
echo ################################################
echo # 7/7  Fenster gegen einen Probedienst, Einrichten und Entfernen
echo ################################################
call "%~dp0pruefe_fenster.cmd"
if errorlevel 1 set /a FAIL+=1

echo.
echo ################################################
if %FAIL%==0 (
    echo # ALLES OK
    echo ################################################
    exit /b 0
)
echo # %FAIL% Testblock^(e^) fehlgeschlagen
echo ################################################
exit /b 1
