# OneClickRGB

**Lightweight RGB controller for Windows** - Control all your RGB devices with one unified interface.

[![Build Status](https://github.com/beastwareteam/OneClickRGB/actions/workflows/build.yml/badge.svg)](https://github.com/beastwareteam/OneClickRGB/actions)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
[![Windows](https://img.shields.io/badge/Platform-Windows%2010%2F11-blue.svg)]()

---

## Screenshots

![Main Window](docs/screenshots/02_main_window.png)

| | |
|---|---|
| ![RGB Sliders](docs/screenshots/03_sliders.png) | ![Presets](docs/screenshots/05_presets.png) |
| RGB sliders with live values | One-click colour presets |
| ![Devices](docs/screenshots/06_devices.png) | ![Effects](docs/screenshots/12_keyboard_effects.png) |
| Per-device selection | Keyboard and edge effects |

Every write is read back and reported as verified or rejected - the status log
says what the hardware actually confirmed, not what was sent:

![Status log](docs/screenshots/status_log.png)

More pictures in the [visual guide](docs/GUIDE.md).

---

## Features

- **Multi-Device Support** - ASUS Aura, SteelSeries, EVision Keyboard, G.Skill RAM
- **One-Click Colors** - Set all devices to one color instantly
- **Profile System** - Save and load color configurations
- **System Tray** - Quick access to presets and power controls
- **Global Hotkeys** - Change colors without switching windows
- **Standby Recovery** - Automatic RGB restore after Windows sleep/resume
- **Background Service** - Holds the lighting while the window is closed; the window itself runs without administrator rights
- **Local Interface** - Other programs can set the lighting through a local pipe, see [docs/Dienst_Schnittstelle.md](docs/Dienst_Schnittstelle.md)
- **Themes** - Dark, Light, and Colorblind-friendly modes
- **Tooltips** - Hover over any control for help
- **Accessibility** - Full keyboard navigation (Tab, Enter, Arrow keys)
- **No Runtime Installation** - Runs on a plain Windows, no Visual C++ package needed
- **Modern UI** - GDI+ rendered with shadows and rounded corners

---

## Supported Devices

Two columns, deliberately kept apart: **written** means the app sent the
command and the device acknowledged it. **Verified** means the app read the
value back off the device and compared it against what it asked for. A write
that is only acknowledged is not proof - firmware acknowledges writes it
silently discards, which is how several bugs in this project were born.

| Device | Protocol | Write | Read-back verified |
|--------|----------|-------|--------------------|
| **EVision Keyboard** | USB HID - Static, Breathing, Wave, Spectrum, Rainbow, Reactive, Ripple, Starlight | yes | **yes** - mode, brightness and speed are read back |
| **EVision Edge LEDs** | USB HID, profile block `P0+0x1E` | yes | **yes** - mode and RGB are read back |
| **ASUS Aura Mainboard** | USB HID (`0x0B05:0x19AF`) | yes, 4/4 channels | no - written without read-back |
| **ASUS Aura Addressable** | 8 channels, 60 LEDs each | yes | no - written without read-back |
| **SteelSeries Rival 600** | USB HID | yes | no |
| **G.Skill Trident Z5 RGB** | SMBus via PawnIO | yes, per module | no |
| **G.Skill Trident Z5 Neo** | SMBus via PawnIO | yes, per module | no |

The status log reports exactly this per run - see the picture above: the
keyboard line ends in `verified`, the Aura line says
`written (no read-back - not verified)`. Nothing in the app claims success it
did not check.

### Compatibility

- **OS**: Windows 10 (1809+), Windows 11
- **Architecture**: x64 only
- **Privileges**: The window runs as a normal user. Windows asks for administrator
  rights once, on the first APPLY, to set up the service that talks to the devices.
- **G.Skill RAM**: needs the PawnIO driver (`PawnIO_setup.exe`, once) plus
  `modules\SmbusI801.bin`. Intel I801 chipsets are covered by the shipped module;
  other chipsets need the matching module from `dependencies/PawnIO/modules/`.
- **Untested hardware**: devices not in the table above are not addressed at
  all - the app does not probe unknown vendors.

---

## Installation

### Option 1: Installer

Download `OneClickRGB_Setup_4.2.1.exe` from [Releases](https://github.com/beastwareteam/OneClickRGB/releases) and run it. It installs to Program Files; a desktop icon and the PawnIO driver for G.Skill RAM are optional.

### Option 2: Portable Package

1. Download `OneClickRGB_v4.2.1_Portable.zip` from [Releases](https://github.com/beastwareteam/OneClickRGB/releases)
2. Extract to any folder
3. Start `OneClickRGB.exe`, pick a colour and click APPLY. Windows asks once for administrator rights; from then on the service starts from this folder at logon.
4. Only for G.Skill RAM: run `PawnIO_setup.exe` once

Everything stays in this folder: programs, settings and logs (`daten\`). To update, extract the new version over it or into a new folder and click APPLY; settings move along. If the files are in use, run the command below first.

To remove the service, run `OneClickRGBDienst.exe --entfernen` from this folder as administrator, then delete the folder.

The service has administrator rights, so choose a folder other programs have no business in. If you want Windows to protect it from being replaced, use the installer ([SECURITY.md](SECURITY.md)).

Both downloads are listed with their checksums in `SHA256SUMS.txt`. They are not code-signed, so Windows SmartScreen may warn on the first start.

### Option 3: Build from Source

```batch
git clone https://github.com/beastwareteam/OneClickRGB.git
cd OneClickRGB
build_native.bat
```

**Requirements**: Visual Studio 2019/2022 Build Tools

See [BUILD.md](BUILD.md) for detailed instructions.

---

## Portable Package Contents

```
OneClickRGB/
├── OneClickRGB.exe         The window
├── OneClickRGBDienst.exe   The service, the only part that writes to devices
├── OneClickRGBMess.exe     Measuring and test tool for development
├── hidapi.dll              USB HID library
├── PawnIOLib.dll           SMBus interface (G.Skill RAM)
├── modules/                PawnIO modules, one per SMBus controller
├── PawnIO_setup.exe        Driver installer (run once, G.Skill RAM only)
├── LICENSE
└── README.txt              Quick reference
```

---

## Usage

### Global Hotkeys

| Hotkey | Action |
|--------|--------|
| `Ctrl+Alt+B` | Blue |
| `Ctrl+Alt+R` | Red |
| `Ctrl+Alt+G` | Green |
| `Ctrl+Alt+W` | White |
| `Ctrl+Alt+0` | Toggle off / restore |

### Keyboard Navigation

| Key | Action |
|-----|--------|
| `Tab` | Move between controls |
| `Enter` / `Space` | Activate button/checkbox |
| `Arrow Keys` | Adjust sliders |

### System Tray

Right-click the tray icon for quick access to:
- Color presets
- Profiles
- Power controls (Standby, Shutdown, Restart)
- Settings

---

## Themes

Switch between themes using the Theme button:

| Theme | Description |
|-------|-------------|
| **Dark** | Default dark mode with blue accent |
| **Light** | Bright mode with clean appearance |
| **Colorblind** | Warm cream tones, Orange/Blue palette |

---

## Configuration

Portable: everything is in `daten\` next to the programs.

| File | Description |
|------|-------------|
| `config.json` | Lighting: colour, effects, devices, channels (written by the service) |
| `fenster.json` | Window position, language, theme |
| `profiles/*.rgb` | Saved color profiles |
| `debug.log` | Log of window and service |

Installed: the service keeps `config.json` in `%ProgramFiles%\OneClickRGB\daten\`, the window keeps the rest in `%APPDATA%\OneClickRGB\`.

------|-------------|
| `config.json` | Lighting: colour, effects, devices, channels |

The window keeps its own in `%APPDATA%\OneClickRGB\`:

| File | Description |
|------|-------------|
| `fenster.json` | Window position, language, theme |
| `profiles/*.rgb` | Saved color profiles |

---

## Version History

See [CHANGELOG.md](CHANGELOG.md). Planned features are in [ROADMAP.md](ROADMAP.md).

---

## Troubleshooting

### "Device not found"
- Click APPLY once and allow the administrator prompt; without the service nothing reaches the devices
- Check if device is connected
- Some devices need specific USB ports

### "RAM not detected"
- Run `PawnIO_setup.exe` once as Administrator
- Restart PC after driver installation
- Check `PawnIOLib.dll` and `modules\SmbusI801.bin` are present

### "Colors don't persist after sleep"
- The service restores them. It starts at logon; check the task "OneClickRGB Dienst" in Windows Task Scheduler

---

## Source Structure

```
src/
├── oneclick_rgb_complete.cpp   The window
├── kern/                       Device protocols, the only code that writes to devices
├── dienst/                     Service, pipe, scheduled task
├── mess/                       Measuring and test tool
├── themes.h, modern_ui.h       Look of the window
└── version.h                   The one version number
```

---

## Contributing

Contributions welcome! See [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md).

---

## License

MIT License - see [LICENSE](LICENSE)

---

## Credits

- **HIDAPI** - Cross-platform HID library
- **PawnIO** - SMBus access for RAM control
- **OpenRGB** - Protocol documentation
