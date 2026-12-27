@echo off
setlocal
cd /d "%~dp0"

echo ================================================
echo OneClickRGB Aura-Only Test
echo ================================================
echo.

echo [1/2] Building...
call "%~dp0build_native.bat"
if errorlevel 1 (
    echo Build failed.
    exit /b 1
)

echo [2/2] Aus, Blau, Rot, Aus - nur die Mainboard-Kanaele...
echo Command: OneClickRGBMess.exe --switch-test=aura
"%~dp0ausgabe\OneClickRGBMess.exe" --switch-test=aura

echo.
echo Check: only mainboard/onboard Aura channels should have reacted.
endlocal
