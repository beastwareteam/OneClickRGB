@echo off
setlocal
REM OneClickRGB Dry Run - Build, Start (without hardware), Screenshot
REM Usage: dryrun.bat [--no-screenshot]
REM
REM This starts the app with --dry-run flag, which skips all hardware
REM communication. Use this for UI development and testing.

cd /d "%~dp0"

echo ================================================
echo OneClickRGB Dry Run
echo ================================================

REM A running OneClickRGB is left alone: the dry run has its own window class, its
REM own pipe and its own folder.

REM Build
echo [1/3] Building...
call "%~dp0build_native.bat" >nul 2>&1
if errorlevel 1 (
    echo BUILD FAILED - Running full build for details:
    call "%~dp0build_native.bat"
    exit /b 1
)
echo Build successful.

REM Start with --dry-run flag (no hardware communication)
echo [2/3] Starting service and window (DRY RUN mode)...
start "" "%~dp0ausgabe\OneClickRGBDienst.exe" --dry-run
start "" "%~dp0ausgabe\OneClickRGB.exe" --dry-run

REM Screenshot (unless --no-screenshot)
if "%1"=="--no-screenshot" (
    echo [3/3] Screenshot skipped.
) else (
    echo [3/3] Waiting for window and capturing screenshot...
    REM Wait for window to appear (up to 5 seconds)
    powershell -Command "for ($i=0; $i -lt 10; $i++) { $p = Get-Process -Name 'OneClickRGB' -ErrorAction SilentlyContinue; if ($p -and $p.MainWindowHandle -ne 0) { break }; Start-Sleep -Milliseconds 500 }"
    powershell -ExecutionPolicy Bypass -File "%~dp0docs\screenshots\capture_window.ps1"
)

echo ================================================
echo Dry Run Complete
echo ================================================
echo.
echo App running: ausgabe\OneClickRGB.exe
echo Stop the dry-run service: tools\dienst_ruf.ps1 beenden -Pipe OneClickRGB_Probe
if not "%1"=="--no-screenshot" (
    echo Screenshot: docs\screenshots\02_main_window.png
)
endlocal
