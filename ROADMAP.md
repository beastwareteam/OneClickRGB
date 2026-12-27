# OneClickRGB Roadmap

What is already there is listed in [CHANGELOG.md](CHANGELOG.md).

## Planned

### Smaller Improvements
- [ ] **Tray icon tooltip** - Show current color/profile
- [ ] **Custom hotkey configuration** - User-definable shortcuts
- [ ] USB reconnection handling

### Hardware Support
- [ ] Corsair devices (iCUE protocol)
- [ ] Razer devices (Chroma SDK)
- [ ] NZXT devices (HUE 2, Kraken)
- [ ] Gigabyte RGB Fusion 2.0
- [ ] MSI Mystic Light
- [ ] More RAM vendors (Corsair, Kingston)

### Advanced Effects
- [ ] Audio-reactive mode
- [ ] Screen color sync (ambient light)
- [ ] Temperature-based colors
- [ ] Custom effect editor

### Platform Support
- [ ] Linux support (libusb)
- [ ] macOS support (IOKit)
- [ ] CLI-only mode

---

## Device Compatibility

| Device | Status | VID:PID | Notes |
|--------|--------|---------|-------|
| **ASUS Aura Mainboard** | ✅ Working | 0B05:19AF | OpenRGB protocol |
| **ASUS Aura Addressable** | ✅ Working | 0B05:19AF | 8 channels |
| **SteelSeries Rival 600** | ✅ Working | 1038:1724 | Full RGB |
| **EVision Keyboard** | ✅ Working | 3299:4E9F | All effects |
| **G.Skill Trident Z5** | ✅ Working | SMBus | Via PawnIO |
| **G.Skill Trident Z5 Neo** | ✅ Working | SMBus | Via PawnIO |
| Corsair RAM | ❌ Planned | - | iCUE protocol |
| Razer devices | ❌ Planned | - | Chroma SDK |
| NZXT HUE 2 | ❌ Planned | 1E71:2006 | USB HID |

---

## System Requirements

| Requirement | Minimum | Recommended |
|-------------|---------|-------------|
| OS | Windows 10 1809 | Windows 11 |
| Architecture | x64 | x64 |
| RAM | 50 MB | 100 MB |
| Disk | 5 MB | 10 MB |
| Privileges | User, administrator once for setup | |

---

## Contributing

Help wanted for:

1. **Hardware Testing** - Test on your RGB devices
2. **Protocol Research** - Reverse-engineer new devices
3. **Code** - Bug fixes and new features
4. **Documentation** - Improve guides and translations

See [CODE_OF_CONDUCT.md](CODE_OF_CONDUCT.md) for guidelines.

