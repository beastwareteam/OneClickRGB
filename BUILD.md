# Building OneClickRGB

## Quick Build (Recommended)

```batch
git clone https://github.com/beastwareteam/OneClickRGB.git
cd OneClickRGB
build_native.bat
```

Output: `ausgabe\` with `OneClickRGB.exe` (window), `OneClickRGBDienst.exe` (service) and `OneClickRGBMess.exe` (measuring tool)

---

## Requirements

### Minimum
- **Windows 10/11** (x64)
- **Visual Studio Build Tools 2019 or newer** (any edition)
  - Download: https://visualstudio.microsoft.com/downloads/#build-tools-for-visual-studio-2022
  - Select: "Desktop development with C++"

### All Dependencies Bundled
No manual installation needed:
- HIDAPI (`dependencies/hidapi/`)
- PawnIO (`dependencies/PawnIO/`)

---

## What the script does

1. Finds the compiler with Microsoft's `vswhere` (`tools\msvc.cmd`)
2. Compiles the device core (`src\kern`) once and links the three programs from it.
   The window is linked without the core and without hidapi: it cannot reach a device.
3. Copies `hidapi.dll`, `PawnIOLib.dll` and the PawnIO modules next to them

Set `OCRGB_BUILD` to build into another folder.

---

## Tests

```batch
tests\run_all.cmd
```

Nothing in there writes to hardware. It compares every byte sent to the devices with
version 3.6.0, checks the service, the window against a test service, and that only one
version number exists. The same script runs on GitHub for every change to `main`.

---

## Package and Release

```batch
powershell -ExecutionPolicy Bypass -File tools\paket.ps1
```

writes the zip, the installer (if Inno Setup 6 is installed) and `SHA256SUMS.txt` to
`dist\<version>\`.

A release:

1. Set the three numbers in `src\version.h`, add the section to `CHANGELOG.md`,
   update `README.md` and `portable\README.txt`. `tests\pruefe_version.ps1 -Release`
   reports every place that differs.
2. Merge to `main` and push the tag `v<version>`.
3. GitHub builds, tests and packs, then creates a **draft** release. Publish it by hand.

---

## Troubleshooting

### No C++ compiler found
Install the Build Tools with "Desktop development with C++"; the script finds them in any folder

### PowerShell start command fails
In PowerShell, run executables from current folder with `./` or `.\\`:

```powershell
cd ausgabe
.\OneClickRGB.exe
```

### "Cannot find hidapi.lib"
Check `dependencies/hidapi/hidapi.lib` exists

### "LNK2019: unresolved external"
Make sure all libraries are linked (see manual build command)

### Build works but app crashes
Ensure `hidapi.dll` is next to the exe

---

## Compiler Warnings

Expected and harmless:

- `C4005: UNICODE macro redefinition` - Intentional, ensures Unicode build
- `C4996: sprintf unsafe` - Legacy code, works correctly
- `C4244: conversion from LRESULT to int` - Windows API quirk
