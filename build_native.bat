@echo off
REM ================================================
REM OneClickRGB - Native GUI Build Script
REM Builds WITHOUT Qt dependency (Win32 GUI)
REM ================================================
setlocal enabledelayedexpansion

echo.
echo ================================================
echo OneClickRGB Native Build (No Qt Required)
echo ================================================
echo.

REM Find Visual Studio
set VS_FOUND=0

REM Try VS 2022
if exist "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" (
    call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
    set VS_FOUND=1
    echo Found: Visual Studio 2022 Community
    goto :vs_found
)
if exist "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat" (
    call "C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
    set VS_FOUND=1
    echo Found: Visual Studio 2022 Professional
    goto :vs_found
)
if exist "C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" (
    call "C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
    set VS_FOUND=1
    echo Found: Visual Studio 2022 Build Tools
    goto :vs_found
)

REM Try VS 2019
if exist "C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars64.bat" (
    call "C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
    set VS_FOUND=1
    echo Found: Visual Studio 2019 Community
    goto :vs_found
)
if exist "C:\Program Files (x86)\Microsoft Visual Studio\2019\Professional\VC\Auxiliary\Build\vcvars64.bat" (
    call "C:\Program Files (x86)\Microsoft Visual Studio\2019\Professional\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
    set VS_FOUND=1
    echo Found: Visual Studio 2019 Professional
    goto :vs_found
)
if exist "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvars64.bat" (
    call "C:\Program Files (x86)\Microsoft Visual Studio\2019\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
    set VS_FOUND=1
    echo Found: Visual Studio 2019 Build Tools
    goto :vs_found
)

if %VS_FOUND%==0 (
    echo ERROR: Visual Studio not found!
    echo.
    echo Please install one of:
    echo   - Visual Studio 2019/2022 Community (free)
    echo   - Visual Studio Build Tools
    echo.
    echo Download: https://visualstudio.microsoft.com/downloads/
    exit /b 1
)

:vs_found
echo.

REM Verify cl.exe is accessible
where cl.exe >nul 2>&1
if errorlevel 1 (
    echo ERROR: cl.exe not found in PATH after vcvars setup!
    echo Make sure Visual Studio is properly installed.
    exit /b 1
)

REM Set paths relative to script location
set ROOT_DIR=%~dp0
set SRC_DIR=%ROOT_DIR%src
REM Ziel ist ausgabe\, nicht mehr build\: dort traegt der Ordner noch das
REM vererbbare Nur-Lesen-Recht aus frueheren Bauten (siehe unten).
REM OCRGB_BUILD waehlt einen anderen Zielordner.
set BUILD_DIR=%ROOT_DIR%ausgabe
if defined OCRGB_BUILD set BUILD_DIR=%OCRGB_BUILD%
set DEP_DIR=%ROOT_DIR%dependencies

REM Create build directory
if not exist "%BUILD_DIR%" mkdir "%BUILD_DIR%"

echo Compiling OneClickRGB (Native GUI)...
echo.

REM Source file (all-in-one native GUI with all features)
REM Use oneclick_rgb_complete.cpp for full version with:
REM   - Resume/Standby detection
REM   - Global hotkeys
REM   - System tray
REM   - All device support
set SOURCE="%SRC_DIR%\oneclick_rgb_complete.cpp"

REM Check if source exists
if not exist %SOURCE% (
    echo ERROR: Source file not found!
    exit /b 1
)

echo Using source: %SOURCE%

REM Compiler flags
set CFLAGS=/nologo /EHsc /std:c++17 /O2 /MD /W3
set CFLAGS=%CFLAGS% /DWIN32 /D_WINDOWS /DUNICODE /D_UNICODE

REM Include paths
set INCLUDES=/I"%SRC_DIR%" /I"%DEP_DIR%\hidapi" /I"%DEP_DIR%"

REM Libraries
REM ole32.lib: COM fuer die Audio-Sonde (CoCreateInstance/CoTaskMemFree/
REM PropVariantClear in src/audio_probe.h). Die KS-Subformat-GUIDs werden dort
REM aus dem dokumentierten Bildungsgesetz gebaut, damit ksuser.lib nicht noetig ist.
set LIBS=shell32.lib advapi32.lib setupapi.lib comctl32.lib comdlg32.lib user32.lib gdi32.lib ole32.lib
REM Nur fuer Dienst und Messwerkzeug. Das Fenster wird ohne Geraetekern und ohne
REM hidapi gebunden: es kann kein Geraet ansprechen, auch nicht aus Versehen.
set HIDLIB="%DEP_DIR%\hidapi\hidapi.lib"

REM Resource file (icon)
set RES_FILE=
if exist "%SRC_DIR%\OneClickRGB.rc" (
    echo Compiling resources...
    if exist "%BUILD_DIR%\OneClickRGB.res" del /f /q "%BUILD_DIR%\OneClickRGB.res" >nul 2>&1
    rc /nologo /i"%SRC_DIR%" /fo"%BUILD_DIR%\OneClickRGB.res" "%SRC_DIR%\OneClickRGB.rc"
    if errorlevel 1 (
        echo ERROR: Resource compile failed.
        exit /b 1
    )
    rc /nologo /i"%SRC_DIR%" /fo"%BUILD_DIR%\OneClickRGBMess.res" "%SRC_DIR%\mess\OneClickRGBMess.rc" && rc /nologo /i"%SRC_DIR%" /fo"%BUILD_DIR%\OneClickRGBDienst.res" "%SRC_DIR%\dienst\OneClickRGBDienst.rc"
    if errorlevel 1 (
        echo ERROR: Resource compile failed.
        exit /b 1
    )
    if exist "%BUILD_DIR%\OneClickRGB.res" (
        set RES_FILE="%BUILD_DIR%\OneClickRGB.res"
    ) else (
        echo ERROR: Resource file was not created.
        exit /b 1
    )
)

REM Output
set OUTPUT=%BUILD_DIR%\OneClickRGB.exe
set MESS=%BUILD_DIR%\OneClickRGBMess.exe
set DIENST=%BUILD_DIR%\OneClickRGBDienst.exe

echo Source: %SOURCE%
echo Output: %OUTPUT%
echo.

REM Kern einmal uebersetzen, dann drei Programme daraus binden: Fenster, Messwerkzeug, Dienst.
set KERN=
for %%F in ("%SRC_DIR%\kern\*.cpp") do set KERN=!KERN! "%BUILD_DIR%\%%~nF.obj"
set BAUFEHLER=0
cl.exe /c /MP %CFLAGS% %INCLUDES% %SOURCE% "%SRC_DIR%\mess\oneclick_rgb_mess.cpp" "%SRC_DIR%\dienst\*.cpp" "%SRC_DIR%\kern\*.cpp" /Fo"%BUILD_DIR%\\" /Fd"%BUILD_DIR%\OneClickRGB.pdb"
if errorlevel 1 set BAUFEHLER=1
if %BAUFEHLER%==0 link.exe /nologo /OUT:"%OUTPUT%" /SUBSYSTEM:WINDOWS "%BUILD_DIR%\oneclick_rgb_complete.obj" "%BUILD_DIR%\kunde.obj" "%BUILD_DIR%\aufgabe.obj" %RES_FILE% %LIBS%
if errorlevel 1 set BAUFEHLER=1
if %BAUFEHLER%==0 link.exe /nologo /OUT:"%MESS%" /SUBSYSTEM:WINDOWS "%BUILD_DIR%\oneclick_rgb_mess.obj" %KERN% "%BUILD_DIR%\OneClickRGBMess.res" %LIBS% %HIDLIB%
if errorlevel 1 set BAUFEHLER=1
if %BAUFEHLER%==0 link.exe /nologo /OUT:"%DIENST%" /SUBSYSTEM:WINDOWS "%BUILD_DIR%\oneclick_rgb_dienst.obj" "%BUILD_DIR%\steuerung.obj" "%BUILD_DIR%\pipe.obj" "%BUILD_DIR%\kunde.obj" "%BUILD_DIR%\aufgabe.obj" %KERN% "%BUILD_DIR%\OneClickRGBDienst.res" %LIBS% %HIDLIB%
if errorlevel 1 set BAUFEHLER=1

if %BAUFEHLER%==1 (
    echo.
    echo ================================================
    echo BUILD FAILED
    echo ================================================
    exit /b 1
)

if not exist "%OUTPUT%" (
    echo.
    echo ================================================
    echo BUILD FAILED - Executable was not created
    echo Expected: %OUTPUT%
    echo ================================================
    exit /b 1
)

REM Copy dependencies
echo.
echo Copying dependencies...
copy /Y "%DEP_DIR%\hidapi\hidapi.dll" "%BUILD_DIR%\" >nul 2>&1
copy /Y "%DEP_DIR%\PawnIO\PawnIOLib.dll" "%BUILD_DIR%\" >nul 2>&1

if not exist "%BUILD_DIR%\modules" mkdir "%BUILD_DIR%\modules"
copy /Y "%DEP_DIR%\PawnIO\modules\*.bin" "%BUILD_DIR%\modules\" >nul 2>&1

if not exist "%BUILD_DIR%\config" mkdir "%BUILD_DIR%\config"
if exist "%ROOT_DIR%\config\*.json" (
    copy /Y "%ROOT_DIR%\config\*.json" "%BUILD_DIR%\config\" >nul 2>&1
)

REM Ensure non-elevated users can execute build artifacts (prevents 0xc0000222)
REM Nie (OI)(CI) am Ordner: neue Dateien bekaemen dann NUR dieses Leserecht, und
REM der naechste Bau scheiterte an den eigenen .obj mit "Permission denied".
icacls "%BUILD_DIR%" /grant *S-1-5-32-545:(RX) >nul 2>&1
for %%D in (modules config) do icacls "%BUILD_DIR%\%%D" /grant *S-1-5-32-545:(RX) /T >nul 2>&1
icacls "%OUTPUT%" /grant *S-1-5-32-545:(RX) >nul 2>&1
icacls "%MESS%" /grant *S-1-5-32-545:(RX) >nul 2>&1
icacls "%DIENST%" /grant *S-1-5-32-545:(RX) >nul 2>&1
if exist "%BUILD_DIR%\hidapi.dll" icacls "%BUILD_DIR%\hidapi.dll" /grant *S-1-5-32-545:(RX) >nul 2>&1
if exist "%BUILD_DIR%\PawnIOLib.dll" icacls "%BUILD_DIR%\PawnIOLib.dll" /grant *S-1-5-32-545:(RX) >nul 2>&1

echo.
echo ================================================
echo BUILD SUCCESSFUL!
echo ================================================
echo.
echo Executable: %OUTPUT%
echo Messwerkzeug: %MESS%
echo Dienst: %DIENST%
echo.
echo To run (PowerShell): cd ausgabe ; .\OneClickRGB.exe
echo To run (cmd.exe):    cd ausgabe ^&^& OneClickRGB.exe
echo.

endlocal
exit /b 0
