// Was nur das Fenster angeht, steht in fenster.json: Lage, Thema, Sprache, Tray,
// Energiemanager. config.json schreibt allein der Dienst. Zwei Schreiber an einer
// Datei wuerden sich gegenseitig den Stand zuruecksetzen.
#pragma once
#include "app_config.h"

namespace fensterdatei {

inline std::wstring Pfad() {
    const std::wstring p = RGBConfig::GetPath();
    return p.substr(0, p.find_last_of(L"\\/") + 1) + L"fenster.json";
}

inline bool Speichere(const RGBConfig& c, const std::wstring& pfad = Pfad()) {
    const json j = {
        {"autostart", c.autostart}, {"minimizeToTray", c.minimizeToTray}, {"autoApply", c.autoApply},
        {"windowX", c.windowX}, {"windowY", c.windowY}, {"themeId", c.themeId}, {"langId", c.langId},
        {"lastProfile", c.lastProfile}, {"powerProfile", c.powerProfile},
        {"switchManual", c.switchManual}, {"switchOnStandby", c.switchOnStandby},
        {"switchOnAcDc", c.switchOnAcDc}, {"switchOnIdle", c.switchOnIdle},
        {"lightsOffInPowerSave", c.lightsOffInPowerSave}, {"powerDeviceOptIn", c.powerDeviceOptIn},
    };
    const std::wstring neu = pfad + L".neu";
    {
        std::ofstream f(neu);
        if (!f || !(f << j.dump(4, ' ', false, json::error_handler_t::replace)) || !f.flush()) return false;
    }
    return MoveFileExW(neu.c_str(), pfad.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}

// false: es gibt keine lesbare fenster.json; c behaelt, was es hatte.
inline bool Lade(RGBConfig& c, const std::wstring& pfad = Pfad()) {
    std::ifstream f(pfad);
    if (!f) return false;
    const json j = json::parse(f, nullptr, false);
    if (!j.is_object()) return false;
    RGBConfig n = c;   // erst alles lesen, dann uebernehmen
    try {
        n.autostart = j.value("autostart", n.autostart);
        n.minimizeToTray = j.value("minimizeToTray", n.minimizeToTray);
        n.autoApply = j.value("autoApply", n.autoApply);
        n.windowX = j.value("windowX", n.windowX);
        n.windowY = j.value("windowY", n.windowY);
        n.themeId = j.value("themeId", n.themeId);
        n.langId = j.value("langId", n.langId);
        n.lastProfile = j.value("lastProfile", n.lastProfile);
        n.powerProfile = j.value("powerProfile", n.powerProfile);
        n.switchManual = j.value("switchManual", n.switchManual);
        n.switchOnStandby = j.value("switchOnStandby", n.switchOnStandby);
        n.switchOnAcDc = j.value("switchOnAcDc", n.switchOnAcDc);
        n.switchOnIdle = j.value("switchOnIdle", n.switchOnIdle);
        n.lightsOffInPowerSave = j.value("lightsOffInPowerSave", n.lightsOffInPowerSave);
        n.powerDeviceOptIn = j.value("powerDeviceOptIn", n.powerDeviceOptIn);
    } catch (const std::exception&) {
        return false;
    }
    c = n;
    return true;
}

} // namespace fensterdatei
