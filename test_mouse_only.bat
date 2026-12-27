@echo off
setlocal
cd /d "%~dp0"

echo ================================================
echo OneClickRGB Mouse Switch Test
echo ================================================

REM Ein laufendes OneClickRGB wird nicht beendet. Haelt es die Geraete, sagt das
REM Messwerkzeug das und bricht ab.
echo [1/2] Building...
call "%~dp0build_native.bat"
if errorlevel 1 (
    echo Build failed.
    exit /b 1
)

echo [2/2] Starting mouse switch test...
echo Command: OneClickRGBMess.exe --switch-test=mouse
"%~dp0ausgabe\OneClickRGBMess.exe" --switch-test=mouse

echo.
echo Check sequence (13s): OFF(2s) -> BLUE(4s) -> RED(4s) -> OFF(3s)
echo Target: mouse only.
endlocal
