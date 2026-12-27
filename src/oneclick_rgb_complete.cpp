/**
 * OneClickRGB Complete - Full-featured RGB Control Application
 *
 * Features:
 * - All RGB devices (ASUS Aura, SteelSeries, EVision Keyboard, G.Skill RAM)
 * - Keyboard effects (Static, Breathing, Wave, Rainbow, Reactive, etc.)
 * - Edge LED modes (Static, Breathing, Wave, Spectrum, Off)
 * - Brightness and Speed control
 * - Profile save/load
 * - System tray with quick access
 * - Autostart option
 * - Hotkey support
 */

#define _CRT_SECURE_NO_WARNINGS
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#ifndef _WIN32_IE
#define _WIN32_IE 0x0500
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0601
#endif


#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shlobj.h>
#include <iostream>
#include <fstream>
#include <iomanip>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include <string>
#include <vector>
#include <thread>
#include <atomic>
#include <mutex>
#include <condition_variable>
#include <objidl.h>
#include <objbase.h>   // CreateStreamOnHGlobal fuer das Wasserzeichen-PNG
#include <nlohmann/json.hpp>
#include <gdiplus.h>
#include <wtsapi32.h>
#include <powrprof.h>
#include <uxtheme.h>
#include <dwmapi.h>
#include "hidapi.h"
#include "version.h"         // die eine Versionsangabe
#include "channel_config.h"
#include "app_config.h"
#include "themes.h"
#include "modern_ui.h"
#include "cli_args.h"        // token-exact flag parsing (unit-tested)
#include "effect_limits.h"   // brightness/speed clamps + edge mode table
#include "keyboard_layout.h" // key matrix decoded from the device (unit-tested)
#include "kern/geraete.h"    // die Schreibwege zu den Geraeten
#include "power_manager.h"   // Systemlage und Geraeteinventar (Phase 4)

using json = nlohmann::json;

// Definition of modern dark theme
ModernTheme g_modernDark = {
    // Backgrounds - deep dark with slight blue tint
    Gdiplus::Color(255, 18, 18, 24),      // bgPrimary
    Gdiplus::Color(255, 25, 25, 35),      // bgSecondary
    Gdiplus::Color(255, 35, 35, 50),      // bgTertiary
    Gdiplus::Color(200, 40, 40, 55),      // bgCard (semi-transparent)

    // Accent - electric cyan/blue
    Gdiplus::Color(255, 0, 200, 255),     // accent
    Gdiplus::Color(255, 50, 220, 255),    // accentHover
    Gdiplus::Color(100, 0, 200, 255),     // accentGlow

    // Text
    Gdiplus::Color(255, 240, 240, 245),   // textPrimary
    Gdiplus::Color(255, 180, 180, 190),   // textSecondary
    Gdiplus::Color(255, 100, 100, 120),   // textMuted

    // Border & effects
    Gdiplus::Color(255, 60, 60, 80),      // border
    Gdiplus::Color(80, 0, 0, 0),          // shadow
    Gdiplus::Color(60, 0, 200, 255),      // glow

    // State
    Gdiplus::Color(255, 0, 255, 136),     // success (neon green)
    Gdiplus::Color(255, 255, 200, 0),     // warning
    Gdiplus::Color(255, 255, 60, 100),    // error

    true
};

ModernTheme* g_mTheme = &g_modernDark;

//=============================================================================
// SETTINGS STUBS
// Forward declarations - full implementations follow after AppState is defined
//=============================================================================

void SaveAppSettings();
void LoadAppSettings();

// SaveSettings/LoadSettings are kept for call-site compatibility;
// they delegate to the unified SaveAppSettings/LoadAppSettings.
void SaveSettings() { SaveAppSettings(); }
void LoadSettings() { LoadAppSettings(); }

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "gdiplus.lib")
#pragma comment(lib, "msimg32.lib")
#pragma comment(lib, "wtsapi32.lib")
#pragma comment(lib, "powrprof.lib")
#pragma comment(lib, "uxtheme.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "ole32.lib")

// Forward declarations for Modern UI subclass procedures
LRESULT CALLBACK SliderSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
LRESULT CALLBACK BtnCheckboxSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
LRESULT CALLBACK ComboSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
LRESULT CALLBACK StaticSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
LRESULT CALLBACK EditSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
LRESULT CALLBACK ColorPreviewSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
LRESULT CALLBACK EditBorderSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);
LRESULT CALLBACK LogWheelSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData);

// Shared helper: paint control background.
// For popup dialogs (ChanSettingsDlg, AsusTestDlg) use solid dark fill.
// For the main window use WM_PRINTCLIENT to get the gradient background.
static inline void FillCtrlBackground(HDC hdcMem, HWND hCtrl, const RECT& rc) {
    wchar_t cls[64] = {};
    GetClassNameW(GetParent(hCtrl), cls, 64);
    bool isPopup = (wcscmp(cls, L"ChanSettingsDlg") == 0 ||
                    wcscmp(cls, L"AsusTestDlg")     == 0 ||
                    wcscmp(cls, L"#32770")           == 0);
    if (isPopup) {
        RECT rf = {0, 0, rc.right - rc.left, rc.bottom - rc.top};
        HBRUSH hBr = CreateSolidBrush(RGB(30, 34, 46));
        FillRect(hdcMem, &rf, hBr);
        DeleteObject(hBr);
    } else {
        POINT pt = {0, 0};
        MapWindowPoints(hCtrl, GetParent(hCtrl), &pt, 1);
        SetWindowOrgEx(hdcMem, pt.x, pt.y, NULL);
        SendMessage(GetParent(hCtrl), WM_PRINTCLIENT, (WPARAM)hdcMem, PRF_CLIENT);
        SetWindowOrgEx(hdcMem, 0, 0, NULL);
    }
}

// Hover state for the custom-drawn controls.
//
// It used to be set only from WM_MOUSEMOVE and cleared only from
// WM_MOUSELEAVE. A click breaks exactly that pair: the control takes the mouse
// capture on WM_LBUTTONDOWN, and releasing it makes the system deliver a
// WM_MOUSELEAVE although the cursor never left. The flag was gone, and nothing
// put it back - a cursor that stays still sends no further WM_MOUSEMOVE - so
// the control kept its plain look until the mouse was jiggled. Measured on the
// preset row: glow before the click, no glow after, pointer unmoved.
//
// Both directions are therefore decided by where the cursor actually is, and
// the leave-tracking is re-armed every time, because the capture cancelled the
// previous request.
static bool HoverFromCursor(HWND hWnd) {
    POINT pt;
    RECT rc;
    if (!GetCursorPos(&pt) || !GetWindowRect(hWnd, &rc)) return false;
    if (!PtInRect(&rc, pt)) return false;
    if (!IsWindowEnabled(hWnd) || !IsWindowVisible(hWnd)) return false;
    // A control covered by a popup or another window is not hovered, whatever
    // the coordinates alone say.
    return WindowFromPoint(pt) == hWnd;
}

static void ArmMouseLeave(HWND hWnd) {
    TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hWnd, 0 };
    TrackMouseEvent(&tme);
}

// Prop-backed variant (buttons, checkboxes, comboboxes).
static void UpdateHoverState(HWND hWnd) {
    bool inside = HoverFromCursor(hWnd);
    bool had = (GetPropW(hWnd, L"hover") != NULL);
    if (inside) {
        if (!had) SetPropW(hWnd, L"hover", (HANDLE)1);
        ArmMouseLeave(hWnd);
    } else if (had) {
        RemovePropW(hWnd, L"hover");
    }
    // Sofort zeichnen, nicht nur fuer ungueltig erklaeren: zwischen dem
    // Ungueltigmachen und dem naechsten WM_PAINT kann die Standardprozedur den
    // Systemknopf auf den Fenster-DC malen - genau das sieht man als kurzes
    // Aufblitzen der Standardgestaltung beim Ueberfahren.
    if (inside != had) {
        InvalidateRect(hWnd, NULL, FALSE);
        UpdateWindow(hWnd);
    }
}

// Flag-backed variant (the sliders keep their state in their own struct).
static void UpdateHoverFlag(HWND hWnd, bool& flag) {
    bool inside = HoverFromCursor(hWnd);
    if (inside) ArmMouseLeave(hWnd);
    if (flag != inside) {
        flag = inside;
        InvalidateRect(hWnd, NULL, FALSE);
        UpdateWindow(hWnd);
    }
}

//=============================================================================
// CONSTANTS & LAYOUT
//=============================================================================

#define APP_NAME L"OneClickRGB"
#define APP_VERSION   OCRGB_VERSION_TEXT_W
#define APP_VERSION_A OCRGB_VERSION_TEXT  // ANSI version for resources

// Layout constants (responsive)
#define WINDOW_WIDTH 640
// Tall enough for every group plus the full status log and a bottom margin.
// Client height = WINDOW_HEIGHT - TITLEBAR_H; the layout runs to
// 663 (end of the action buttons) + the log card + MARGIN, so anything less
// clips the bottom of the log. The log card is GROUP_TITLE_H + STATUS_H +
// GROUP_PADDING tall (the same chrome the groups above it get), which is 44px
// more than the bare EDIT control it replaced - hence 870 + 44.
#define WINDOW_HEIGHT 914
#define TITLEBAR_H 32       // Custom titlebar height
#define MARGIN 12           // Window margin
#define GROUP_MARGIN 8      // Space between groups
#define GROUP_TITLE_H 32    // Height for group title badge + spacing below
#define GROUP_PADDING 12    // Padding inside group (uniform: left, top, bottom)
#define ITEM_SPACING 6      // Vertical spacing between items
#define ITEM_H_SPACING 8    // Horizontal spacing between items
#define BORDER_RADIUS 8     // Rounded corners for groups

// Max widths for controls (prevents over-stretching)
#define MAX_SLIDER_W 200
#define MAX_BUTTON_W 80
#define MAX_COMBO_W 160
#define LABEL_W 70
#define CHECKBOX_W 105
#define SMALL_BTN_W 85
#define COLOR_BTN_W 48      // Minimum width for color preset buttons
#define BTN_GAP 6           // Gap between buttons

// Control heights
#define CTRL_H 28           // Minimum height for buttons (includes 2px inset on each side)
#define BTN_H 28            // Explicit button height
// Trackbar height. ModernSlider draws a knob of radius 10 (20px across), plus a
// drop shadow offset 2px downwards and a 1.5px border straddling the edge. At
// the old 20px the control was exactly one knob tall, so the shadow and the
// lower half of the border were clipped away - the sliders looked cut off along
// the bottom. 28 leaves room for knob + shadow + border and matches BTN_H.
#define SLIDER_H 28
#define STATUS_H 160        // Status log height - must fit the apply output

// Watermark in the window background. The artwork ships as a PNG in RCDATA
// (see OneClickRGB.rc), is drawn after the cards so it also shows on their
// bodies, and is kept faint - it is a background mark, not a picture.
#define ID_RES_WATERMARK 200
#define WATERMARK_W      150    // width in pixels; height follows the aspect
#define WATERMARK_ALPHA  0.12f  // 0..1 - anything higher competes with the text

// Tray icon
#define WM_TRAYICON (WM_USER + 1)
#define ID_TRAY_EXIT 3000
#define ID_TRAY_SHOW 3001
#define ID_TRAY_BLUE 3010
#define ID_TRAY_RED 3011
#define ID_TRAY_GREEN 3012
#define ID_TRAY_WHITE 3013
#define ID_TRAY_OFF 3014
#define ID_TRAY_STANDBY 3015
#define ID_TRAY_SHUTDOWN 3016
#define ID_TRAY_RESTART 3017
#define ID_TIMER_RESUME 3020
#define ID_TIMER_DEBOUNCE 3021
#define APPLY_DEBOUNCE_MS 180
#define WM_APP_STATUS_APPEND (WM_APP + 10)
#define WM_APP_STATUS_CLEAR (WM_APP + 11)

// Custom titlebar buttons
#define ID_BTN_MINIMIZE 3030
#define ID_BTN_MAXIMIZE 3031
#define ID_BTN_CLOSE 3032

// Global Hotkeys
#define ID_HOTKEY_BLUE 4001
#define ID_HOTKEY_RED 4002
#define ID_HOTKEY_GREEN 4003
#define ID_HOTKEY_WHITE 4004
#define ID_HOTKEY_OFF 4005
#define ID_HOTKEY_TOGGLE 4006

// Control IDs
#define ID_BTN_APPLY 1001
// ID_BTN_PICK_COLOR (1002) ist entfallen. Der Knopf wurde bei der
// UI-Umgestaltung geloescht und durch den klickbaren Vorschau-Swatch
// ersetzt; sein Handler blieb als unerreichbarer Code stehen und liess die
// Datei behaupten, es gaebe diesen Knopf noch.
#define ID_EDIT_HEX 1003
#define ID_SLIDER_R 1004
#define ID_SLIDER_G 1005
#define ID_SLIDER_B 1006
#define ID_SLIDER_BRIGHTNESS 1007
#define ID_SLIDER_SPEED 1008
#define ID_STATIC_PREVIEW 1009
#define ID_COMBO_KB_MODE 1020
#define ID_COMBO_EDGE_MODE 1021
#define ID_CHECK_AURA 1030
#define ID_CHECK_MOUSE 1031
#define ID_CHECK_KEYBOARD 1032
#define ID_CHECK_RAM 1033
#define ID_CHECK_EDGE 1034
#define ID_CHECK_AUTOSTART 1040
#define ID_CHECK_MINIMIZE_TRAY 1041
#define ID_CHECK_AUTO_APPLY 1042
#define ID_BTN_SAVE_PROFILE 1050
#define ID_BTN_LOAD_PROFILE 1051
#define ID_COMBO_PROFILES 1052
#define ID_STATIC_STATUS 1060
#define ID_BTN_THEME 1070
#define ID_BTN_LANG 1071

// Presets (7 colors)
#define ID_BTN_PRESET_BLUE 1100
#define ID_BTN_PRESET_RED 1101
#define ID_BTN_PRESET_GREEN 1102
#define ID_BTN_PRESET_PURPLE 1103
#define ID_BTN_PRESET_WHITE 1104
#define ID_BTN_PRESET_OFF 1105
#define ID_BTN_PRESET_CYAN 1106
#define ID_BTN_CHANNEL_SETTINGS 1110
#define ID_BTN_ASUS_TEST 1111
#define ID_BTN_HID_RESET 1112
#define ID_BTN_KEY_LAYOUT 1113
#define ID_BTN_POWER_MGR 1114

// Energiemanager-Dialog. Eigener Bereich ab 6500, damit er mit den
// ASUS-Bereichen (6000-6409) nicht kollidiert - dort sitzt ID_ASUS_CH_PICK_BASE
// bereits INNERHALB des Schieberegler-Bereichs, und einen zweiten solchen Fall
// wollen wir nicht.
#define ID_PWR_PROFILE_BASE   6500   // 6500..6502
#define ID_PWR_SW_MANUAL      6510
#define ID_PWR_SW_STANDBY     6511
#define ID_PWR_SW_ACDC        6512
#define ID_PWR_SW_IDLE        6513
#define ID_PWR_LIGHTS_OFF     6514
#define ID_PWR_LIST           6520
#define ID_PWR_APPLY          6521
#define ID_PWR_RESTORE_ALL    6522
#define ID_PWR_REPORT         6523
#define ID_PWR_CLOSE          6524

// Removed struct Theme, g_darkTheme, g_lightTheme, and g_theme as part of theme consolidation
HBRUSH g_hBgBrush = NULL;
// Status log sits inside a ModernCard, so it is painted in the card body
// colour, not in bgControl - otherwise a lighter rectangle floats on the card.
HBRUSH g_hLogBrush = NULL;
HBRUSH g_hCtrlBrush = NULL;
HBRUSH g_hBtnBrush = NULL;
HBRUSH g_hWndBgBrush = NULL; // Window-class background brush (dunkles Theme, verhindert weißen Blitz)

// Trackbar background brush matching the dark theme
HBRUSH g_hTrackbarBrush = NULL;
ULONG_PTR g_gdiplusToken = 0;

// Watermark image plus the stream it was decoded from. GDI+ reads from the
// stream lazily, so the stream has to outlive the image - releasing it right
// after Image::FromStream leaves the bitmap pointing at freed memory.
// Tray icon handle - LoadImage hands out an owned icon, so it is destroyed
// again when the tray icon goes away.
HICON g_hTrayIcon = NULL;

static Gdiplus::Image* g_watermark = nullptr;
static IStream* g_watermarkStream = nullptr;

void InitTrackbarBrush() {
    if (!g_hTrackbarBrush) {
        // Use average color from gradient (27, 31, 42) - blends well with background
        g_hTrackbarBrush = CreateSolidBrush(RGB(27, 31, 42));
    }
}
HBITMAP g_hLogoBitmap = NULL;
Gdiplus::Image* g_pLogoImage = NULL;  // Keep GDI+ image for proper alpha
int g_logoWidth = 0;
int g_logoHeight = 0;
bool g_skipApplyOnStart = false;  // Skip applying colors after theme/language restart

//=============================================================================
// MODERN UI COMPONENTS
//=============================================================================

// Custom slider data for RGB
struct CustomSliderData {
    ModernSlider slider;
    bool registered;
};

CustomSliderData g_sliderR = {{}, false};
CustomSliderData g_sliderG = {{}, false};
CustomSliderData g_sliderB = {{}, false};
CustomSliderData g_sliderBrightness = {{}, false};
CustomSliderData g_sliderSpeed = {{}, false};

// Modern cards (group boxes) - the status log is the fifth card
ModernCard g_cards[5];
int g_numCards = 0;

// Modern color preview
ModernColorPreview g_colorPreview;

// Track mouse for hover effects
HWND g_hoverWnd = NULL;
TRACKMOUSEEVENT g_trackMouse = {sizeof(TRACKMOUSEEVENT), TME_LEAVE | TME_HOVER, NULL, 10};

// Animation timer
#define ID_TIMER_ANIMATION 5000
float g_animPhase = 0.0f;

// Semi-transparent control background brush
HBRUSH g_hTransparentBrush = NULL;

//=============================================================================
// i18n LOCALIZATION
//=============================================================================

enum Lang { LANG_EN, LANG_DE };
Lang g_lang = LANG_EN;

struct Strings {
    // Group titles
    const wchar_t* colorSelection;
    const wchar_t* effects;
    const wchar_t* devices;
    const wchar_t* profilesSettings;
    // Color section
    const wchar_t* red;
    const wchar_t* green;
    const wchar_t* blue;
    const wchar_t* pick;
    const wchar_t* hex;
    // Effects section
    const wchar_t* keyboardEffect;
    const wchar_t* edgeEffect;
    const wchar_t* brightness;
    const wchar_t* speed;
    // Devices section
    const wchar_t* channelCorrection;
    // Profiles section
    const wchar_t* profile;
    const wchar_t* save;
    const wchar_t* load;
    const wchar_t* autostart;
    const wchar_t* tray;
    const wchar_t* autoApply;
    // Buttons
    const wchar_t* apply;
    const wchar_t* theme;
    // Status
    const wchar_t* statusTitle;
    const wchar_t* ready;
    // Window title
    const wchar_t* windowTitle;
    // Color presets
    const wchar_t* presetBlue;
    const wchar_t* presetRed;
    const wchar_t* presetGreen;
    const wchar_t* presetCyan;
    const wchar_t* presetPurple;
    const wchar_t* presetWhite;
    const wchar_t* presetOff;
    // Keyboard modes
    const wchar_t* modeStatic;
    const wchar_t* modeBreathing;
    const wchar_t* modeWave;
    const wchar_t* modeReactive;
    const wchar_t* modeRainbow;
    // Edge modes
    const wchar_t* edgeStatic;
    const wchar_t* edgeBreathing;
    const wchar_t* edgeWave;
    const wchar_t* edgeSpectrum;
    const wchar_t* edgeOff;
    // Channel settings dialog
    const wchar_t* csTitle;
    const wchar_t* csSaveClose;
    const wchar_t* csResetAll;
    const wchar_t* csHint;
    // Tooltips
    const wchar_t* tipSliderR;
    const wchar_t* tipSliderG;
    const wchar_t* tipSliderB;
    const wchar_t* tipColorPreview;
    const wchar_t* tipHexInput;
    const wchar_t* tipPickColor;
    const wchar_t* tipPresetBlue;
    const wchar_t* tipPresetRed;
    const wchar_t* tipPresetGreen;
    const wchar_t* tipPresetCyan;
    const wchar_t* tipPresetPurple;
    const wchar_t* tipPresetWhite;
    const wchar_t* tipPresetOff;
    const wchar_t* tipKeyboardMode;
    const wchar_t* tipEdgeMode;
    const wchar_t* tipBrightness;
    const wchar_t* tipSpeed;
    const wchar_t* tipChannels;
    const wchar_t* tipProfile;
    const wchar_t* tipSave;
    const wchar_t* tipLoad;
    const wchar_t* tipAutostart;
    const wchar_t* tipTray;
    const wchar_t* tipLive;
    const wchar_t* tipApply;
    const wchar_t* tipTheme;
    const wchar_t* tipLang;
    const wchar_t* tipStatus;
};

Strings g_strEN = {
    // Group titles
    L"Color", L"Effects", L"Devices", L"Profiles",
    // Color section
    L"Red", L"Green", L"Blue", L"Pick", L"Hex:",
    // Effects section
    L"Keyboard", L"Edge", L"Brightness", L"Speed",
    // Devices section
    L"Channels...",
    // Profiles section
    L"Profile", L"Save", L"Load", L"Autostart", L"Tray", L"Live",
    // Buttons
    L"APPLY", L"Theme",
    // Status
    L"Status", L"Ready - Select color and click Apply",
    // Window title (version inserted at runtime via APP_VERSION)
    L"Complete RGB Control [Admin: %s]",
    // Color presets
    L"Blue", L"Red", L"Green", L"Cyan", L"Purple", L"White", L"Off",
    // Keyboard modes
    L"Static", L"Breathing", L"Wave", L"Reactive", L"Rainbow",
    // Edge modes
    L"Static", L"Breathing", L"Wave", L"Spectrum", L"Off",
    // Channel settings dialog
    L"Channel Color Correction", L"Save", L"Reset All",
    L"100% = no change. Adjust to correct color deviation.",
    // Tooltips
    L"Red channel (0-255)\nAdjust the red color intensity",
    L"Green channel (0-255)\nAdjust the green color intensity",
    L"Blue channel (0-255)\nAdjust the blue color intensity",
    L"Color preview\nShows the current selected color",
    L"Hex color input\nEnter color as #RRGGBB (e.g. #FF0000 for red)",
    L"Open color picker dialog\nSelect any color visually",
    L"Quick preset: Blue\nASUS Aura standard color",
    L"Quick preset: Red\nIntense red color",
    L"Quick preset: Green\nIntense green color",
    L"Quick preset: Cyan\nTurquoise/Aqua color",
    L"Quick preset: Purple\nMagenta/Violet color",
    L"Quick preset: White\nAll channels at maximum",
    L"Turn off all LEDs\nSets color to black (0,0,0)",
    L"Keyboard lighting effect\nStatic, Breathing, Wave, Reactive, Rainbow",
    L"Edge LED effect (laptop keyboard edges)\nControls the side lighting strips",
    L"Overall brightness (0-100%)\nAffects all connected devices",
    L"Animation speed\nControls breathing/wave effect timing",
    L"Per-channel color correction\nFine-tune individual device colors",
    L"Select saved profile\nQuickly switch between color configurations",
    L"Save current settings\nStore color, effects and device settings",
    L"Load selected profile\nRestore previously saved settings",
    L"Start with Windows\nLaunch minimized when Windows starts",
    L"Minimize to system tray\nHide window but keep running",
    L"Live preview\nApply changes automatically while adjusting",
    L"Apply settings to all devices\nSend current color to all RGB hardware",
    L"Switch color theme\nDark / Light / Colorblind modes",
    L"Switch language\nEnglish / Deutsch",
    L"Application log\nShows device status and applied settings"
};

Strings g_strDE = {
    // Group titles (ä=\u00E4, ö=\u00F6, ü=\u00FC, ß=\u00DF, Ä=\u00C4, Ö=\u00D6, Ü=\u00DC)
    L"Farbe", L"Effekte", L"Ger\u00E4te", L"Profile",
    // Color section
    L"Rot", L"Gr\u00FCn", L"Blau", L"W\u00E4hlen", L"Hex:",
    // Effects section
    L"Tastatur", L"Rand-LEDs", L"Helligkeit", L"Tempo",
    // Devices section
    L"Kan\u00E4le...",
    // Profiles section
    L"Profil", L"Speichern", L"Laden", L"Autostart", L"Tray", L"Live",
    // Buttons
    L"ANWENDEN", L"Design",
    // Status
    L"Status", L"Bereit - Farbe w\u00E4hlen und Anwenden klicken",
    // Window title (version inserted at runtime via APP_VERSION)
    L"Komplette RGB-Steuerung [Admin: %s]",
    // Color presets
    L"Blau", L"Rot", L"Gr\u00FCn", L"Cyan", L"Lila", L"Wei\u00DF", L"Aus",
    // Keyboard modes
    L"Statisch", L"Atmend", L"Welle", L"Reaktiv", L"Regenbogen",
    // Edge modes
    L"Statisch", L"Atmend", L"Welle", L"Spektrum", L"Aus",
    // Channel settings dialog
    L"Kanal-Farbkorrektur", L"Speichern", L"Zur\u00FCcksetzen",
    L"100% = keine \u00C4nderung. Anpassen um Farbabweichungen zu korrigieren.",
    // Tooltips
    L"Rotkanal (0-255)\nRote Farbintensit\u00E4t einstellen",
    L"Gr\u00FCnkanal (0-255)\nGr\u00FCne Farbintensit\u00E4t einstellen",
    L"Blaukanal (0-255)\nBlaue Farbintensit\u00E4t einstellen",
    L"Farbvorschau\nZeigt die aktuell gew\u00E4hlte Farbe",
    L"Hex-Farbeingabe\nFarbe als #RRGGBB eingeben (z.B. #FF0000 f\u00FCr Rot)",
    L"Farbauswahl \u00F6ffnen\nBelibige Farbe visuell ausw\u00E4hlen",
    L"Schnellauswahl: Blau\nASUS Aura Standardfarbe",
    L"Schnellauswahl: Rot\nIntensives Rot",
    L"Schnellauswahl: Gr\u00FCn\nIntensives Gr\u00FCn",
    L"Schnellauswahl: Cyan\nT\u00FCrkis/Aqua-Farbe",
    L"Schnellauswahl: Lila\nMagenta/Violett-Farbe",
    L"Schnellauswahl: Wei\u00DF\nAlle Kan\u00E4le auf Maximum",
    L"Alle LEDs ausschalten\nSetzt Farbe auf Schwarz (0,0,0)",
    L"Tastatur-Lichteffekt\nStatisch, Atmend, Welle, Reaktiv, Regenbogen",
    L"Rand-LED Effekt (Laptop-Tastaturr\u00E4nder)\nSteuert die seitlichen Lichtleisten",
    L"Gesamthelligkeit (0-100%)\nBeeinflusst alle verbundenen Ger\u00E4te",
    L"Animationsgeschwindigkeit\nSteuert Atmen/Wellen-Effekt Timing",
    L"Kanal-Farbkorrektur\nEinzelne Ger\u00E4tefarben fein abstimmen",
    L"Gespeichertes Profil ausw\u00E4hlen\nSchnell zwischen Farbkonfigurationen wechseln",
    L"Aktuelle Einstellungen speichern\nFarbe, Effekte und Ger\u00E4teeinstellungen sichern",
    L"Ausgew\u00E4hltes Profil laden\nGespeicherte Einstellungen wiederherstellen",
    L"Mit Windows starten\nMinimiert starten wenn Windows hochf\u00E4hrt",
    L"In System-Tray minimieren\nFenster verstecken aber weiterlaufen",
    L"Live-Vorschau\n\u00C4nderungen automatisch beim Anpassen anwenden",
    L"Einstellungen auf alle Ger\u00E4te anwenden\nAktuelle Farbe an alle RGB-Hardware senden",
    L"Farbschema wechseln\nDunkel / Hell / Farbenblind Modi",
    L"Sprache wechseln\nEnglish / Deutsch",
    L"Anwendungsprotokoll\nZeigt Ger\u00E4testatus und angewandte Einstellungen"
};

Strings* g_str = &g_strEN;

//=============================================================================
// ADMIN CHECK
//=============================================================================

bool IsRunningAsAdmin() {
    BOOL isAdmin = FALSE;
    PSID adminGroup = NULL;
    SID_IDENTIFIER_AUTHORITY ntAuthority = SECURITY_NT_AUTHORITY;

    if (AllocateAndInitializeSid(&ntAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID,
            DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &adminGroup)) {
        CheckTokenMembership(NULL, adminGroup, &isAdmin);
        FreeSid(adminGroup);
    }
    return isAdmin != FALSE;
}

wchar_t g_windowTitle[256] = {0};

//=============================================================================
// GERAETEKERN
//
// Die Schreibwege liegen in src/kern. Die Funktionen hier geben den Zustand des
// Fensters hinein; sie verschwinden, sobald das Fenster mit dem Dienst spricht.
//=============================================================================

void AppendStatus(const wchar_t* text);
void ClearStatus();

// Global instance - single source of truth for all persistent settings
RGBConfig g_config;
Geraete   g_geraete(g_config, AppendStatus, ClearStatus);

//=============================================================================
// GLOBAL STATE
//=============================================================================

struct AppState : Lichtstand {
    // Window handles
    HWND hWnd = NULL;
    HWND hPreview = NULL;
    HWND hSliderR = NULL, hSliderG = NULL, hSliderB = NULL;
    HWND hLabelRVal = NULL, hLabelGVal = NULL, hLabelBVal = NULL;  // Live value labels
    HWND hSliderBrightness = NULL, hSliderSpeed = NULL;
    HWND hEditHex = NULL;
    HWND hComboKbMode = NULL, hComboEdgeMode = NULL;
    HWND hComboProfiles = NULL;
    HWND hStatus = NULL;
    HWND hStatusBorder = NULL;  // Rounded border container for status log
    HWND hLogo = NULL;  // Logo control (always on top)
    HWND hCheckAura = NULL, hCheckMouse = NULL, hCheckKeyboard = NULL;
    HWND hCheckRAM = NULL, hCheckEdge = NULL;
    HWND hCheckAutostart = NULL, hCheckMinimizeTray = NULL, hCheckAutoApply = NULL;
    // Titlebar buttons
    HWND hBtnClose = NULL, hBtnMaximize = NULL, hBtnMinimize = NULL;

    // Tooltip
    HWND hTooltip = NULL;

    // Tray
    NOTIFYICONDATAW nid = {};
    bool minimizedToTray = false;

    // Settings
    bool autostart = false;
    bool minimizeToTray = true;
    bool autoApply = true;
    bool& dryRun = g_geraete.trockenlauf;  // Dry-run mode: skip hardware communication

    // Status
    std::wstring statusLog;
    std::wstring lastStatusLine;
    ULONGLONG lastStatusTick = 0;
    std::mutex statusMutex;

    // Apply queue (single worker)
    std::mutex applyMutex;
    std::condition_variable applyCv;
    bool applyWorkerRunning = false;
    bool applyRequested = false;
    std::thread applyWorker;

    // Profiles
    std::vector<std::wstring> profiles;
    std::wstring currentProfile;
    std::wstring lastProfile;
} g_state;

AsusHardwareConfig& g_asusHwConfig   = g_geraete.asus;
KbVerifyResult&     g_lastKbVerify   = g_geraete.tastaturBefund;
EdgeVerifyResult&   g_lastEdgeVerify = g_geraete.kantenBefund;

inline bool DryRunSkip(const wchar_t* was) { return g_geraete.DryRunSkip(was); }
inline void InitAsusHardware() { g_geraete.InitAsusHardware(); }
inline bool ScanAsusHardware() { return g_geraete.ScanAsusHardware(); }
inline bool HasAsusHardwareChanged() { return g_geraete.HasAsusHardwareChanged(); }
inline bool SetAsusAura(uint8_t r, uint8_t g, uint8_t b, bool ignoreOverride = false) { return g_geraete.SetAsusAura(r, g, b, ignoreOverride); }
inline void SetAsusAuraQuick(uint8_t r, uint8_t g, uint8_t b) { g_geraete.SetAsusAuraQuick(r, g, b); }
inline bool TestAsusChannel(int kanal, uint8_t r, uint8_t g, uint8_t b) { return g_geraete.TestAsusChannel(kanal, r, g, b); }
inline bool SetSteelSeries(uint8_t r, uint8_t g, uint8_t b) { return g_geraete.SetSteelSeries(r, g, b); }
inline bool SetSteelSeriesZones() { return g_geraete.SetSteelSeriesZones(); }
inline bool IdentifyMouseZone(int zone, int ms = 3000) { return g_geraete.IdentifyMouseZone(zone, ms); }
inline bool SetEVisionKeyboard(uint8_t r, uint8_t g, uint8_t b, uint8_t modus, uint8_t hell, uint8_t tempo) { return g_geraete.SetEVisionKeyboard(r, g, b, modus, hell, tempo); }
inline bool SetEVisionEdge(uint8_t r, uint8_t g, uint8_t b, uint8_t modus, uint8_t hell, uint8_t tempo) { return g_geraete.SetEVisionEdge(r, g, b, modus, hell, tempo); }
inline bool RestoreEVisionKeyboardPayload(const uint8_t in[18]) { return g_geraete.RestoreEVisionKeyboardPayload(in); }
inline bool RestoreEVisionEdgePayload(const uint8_t in[10]) { return g_geraete.RestoreEVisionEdgePayload(in); }
inline bool WriteEVisionRangeVerified(uint16_t lo, const uint8_t* d, int n, int* erste = nullptr) { return g_geraete.WriteEVisionRangeVerified(lo, d, n, erste); }
inline KeyApplyResult ApplyKeyColorsToDevice(const std::vector<kblayout::Key>& tasten) { return g_geraete.ApplyKeyColorsToDevice(tasten, g_state); }
inline bool SetGSkillRAM(uint8_t r, uint8_t g, uint8_t b) { return g_geraete.SetGSkillRAM(r, g, b); }
inline void FullHIDReset() { g_geraete.FullHIDReset(g_state.enableRAM); }
inline void ApplyColors() { g_geraete.ApplyColors(g_state); }
inline bool ApplyLightsOff(int fristMs = -1) { return g_geraete.ApplyLightsOff(g_state, fristMs); }

// Channels are now owned by g_config (app_config.h)

//=============================================================================
// UTILITY FUNCTIONS
//=============================================================================

// Window position storage
int g_windowX = CW_USEDEFAULT, g_windowY = CW_USEDEFAULT;

void SaveAppSettings() {
    // Sync runtime state → unified config, then persist
    g_config.red        = g_state.red;
    g_config.green      = g_state.green;
    g_config.blue       = g_state.blue;
    g_config.brightness = g_state.brightness;
    g_config.speed      = g_state.speed;
    g_config.kbMode     = g_state.kbMode;
    g_config.edgeMode   = g_state.edgeMode;
    g_config.enableAura     = g_state.enableAura;
    g_config.enableMouse    = g_state.enableMouse;
    g_config.enableKeyboard = g_state.enableKeyboard;
    g_config.enableRAM      = g_state.enableRAM;
    g_config.enableEdge     = g_state.enableEdge;
    g_config.autostart      = g_state.autostart;
    g_config.minimizeToTray = g_state.minimizeToTray;
    g_config.autoApply      = g_state.autoApply;
    g_config.themeId        = GetThemeId();
    g_config.langId         = (g_lang == LANG_DE) ? 1 : 0;
    // Mirror lastProfile unconditionally - the old "only if non-empty" guard
    // meant a cleared selection could never be written back, so a deleted or
    // renamed profile stayed in the config forever. Convert through UTF-8
    // instead of truncating each wchar_t to a char, which mangled every
    // profile name containing umlauts.
    g_config.lastProfile.clear();
    if (!g_state.lastProfile.empty()) {
        int n = WideCharToMultiByte(CP_UTF8, 0, g_state.lastProfile.c_str(), -1,
                                    nullptr, 0, nullptr, nullptr);
        if (n > 1) {
            std::string tmp(n - 1, '\0');
            WideCharToMultiByte(CP_UTF8, 0, g_state.lastProfile.c_str(), -1,
                                &tmp[0], n, nullptr, nullptr);
            g_config.lastProfile = tmp;
        }
    }
    if (g_state.hWnd) {
        RECT rc;
        GetWindowRect(g_state.hWnd, &rc);
        g_config.windowX = rc.left;
        g_config.windowY = rc.top;
    }
    g_config.Save();
}

void LoadAppSettings() {
    g_config.Load();
    // Sync unified config → runtime state
    static_cast<Lichtstand&>(g_state) = LichtstandAus(g_config);
    g_config.edgeMode  = g_state.edgeMode;
    g_state.autostart      = g_config.autostart;
    g_state.minimizeToTray = g_config.minimizeToTray;
    g_state.autoApply      = g_config.autoApply;
    // Counterpart to the UTF-8 encode in SaveAppSettings; the old byte-wise
    // widening produced mojibake for any non-ASCII profile name.
    g_state.lastProfile.clear();
    if (!g_config.lastProfile.empty()) {
        int n = MultiByteToWideChar(CP_UTF8, 0, g_config.lastProfile.c_str(), -1, nullptr, 0);
        if (n > 1) {
            std::wstring tmp(n - 1, L'\0');
            MultiByteToWideChar(CP_UTF8, 0, g_config.lastProfile.c_str(), -1, &tmp[0], n);
            g_state.lastProfile = tmp;
        }
    }
    g_windowX = (g_config.windowX != -1) ? g_config.windowX : CW_USEDEFAULT;
    g_windowY = (g_config.windowY != -1) ? g_config.windowY : CW_USEDEFAULT;
    SetTheme(g_config.themeId);
    if (g_config.langId == 1) { g_lang = LANG_DE; g_str = &g_strDE; }
}

void AppendStatus(const wchar_t* text) {
    DWORD uiThreadId = 0;
    if (g_state.hWnd) {
        uiThreadId = GetWindowThreadProcessId(g_state.hWnd, NULL);
    }

    if (g_state.hWnd && uiThreadId != 0 && GetCurrentThreadId() != uiThreadId) {
        std::wstring* msg = new std::wstring(text ? text : L"");
        if (!PostMessage(g_state.hWnd, WM_APP_STATUS_APPEND, 0, (LPARAM)msg)) {
            delete msg;
        }
        return;
    }

    std::wstring currentText;
    {
        std::lock_guard<std::mutex> lock(g_state.statusMutex);
        const wchar_t* safeText = text ? text : L"";
        ULONGLONG now = GetTickCount64();
        if (g_state.lastStatusLine == safeText && (now - g_state.lastStatusTick) < 150) {
            return;
        }
        g_state.lastStatusLine = safeText;
        g_state.lastStatusTick = now;

        g_state.statusLog += safeText;
        g_state.statusLog += L"\r\n";
        currentText = g_state.statusLog;
    }
    
    if (g_state.hStatus) {
        // Call UI functions without holding the lock to prevent deadlock
        // when worker threads update the log while UI thread is busy.
        SetWindowTextW(g_state.hStatus, currentText.c_str());
        SendMessage(g_state.hStatus, EM_SETSEL, currentText.length(), currentText.length());
        SendMessage(g_state.hStatus, EM_SCROLLCARET, 0, 0);
    }
}

void ClearStatus() {
    DWORD uiThreadId = 0;
    if (g_state.hWnd) {
        uiThreadId = GetWindowThreadProcessId(g_state.hWnd, NULL);
    }

    if (g_state.hWnd && uiThreadId != 0 && GetCurrentThreadId() != uiThreadId) {
        PostMessage(g_state.hWnd, WM_APP_STATUS_CLEAR, 0, 0);
        return;
    }

    {
        std::lock_guard<std::mutex> lock(g_state.statusMutex);
        g_state.statusLog.clear();
        g_state.lastStatusLine.clear();
        g_state.lastStatusTick = 0;
    }
    if (g_state.hStatus) SetWindowTextW(g_state.hStatus, L"");
}

//=============================================================================
// AUTOSTART
//=============================================================================

bool IsAutoStartEnabled() {
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                      0, KEY_READ, &hKey) == ERROR_SUCCESS) {
        DWORD type, size = 0;
        bool exists = RegQueryValueExW(hKey, APP_NAME, NULL, &type, NULL, &size) == ERROR_SUCCESS;
        RegCloseKey(hKey);
        return exists;
    }
    return false;
}

void SetAutoStart(bool enable) {
    HKEY hKey;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                      0, KEY_WRITE, &hKey) == ERROR_SUCCESS) {
        if (enable) {
            wchar_t path[MAX_PATH];
            GetModuleFileNameW(NULL, path, MAX_PATH);
            std::wstring cmd = std::wstring(L"\"") + path + L"\" --minimized";
            RegSetValueExW(hKey, APP_NAME, 0, REG_SZ, (BYTE*)cmd.c_str(), (DWORD)(cmd.length() + 1) * sizeof(wchar_t));
        } else {
            RegDeleteValueW(hKey, APP_NAME);
        }
        RegCloseKey(hKey);
    }
}

//=============================================================================
// PROFILE MANAGEMENT
//=============================================================================

void SaveProfile(const std::wstring& name) {
    std::wstring path = GetAppDataPath() + L"\\profiles\\" + name + L".rgb";
    CreateDirectoryW((GetAppDataPath() + L"\\profiles").c_str(), NULL);

    std::ofstream file(path);
    if (file.is_open()) {
        file << "red=" << (int)g_state.red << "\n";
        file << "green=" << (int)g_state.green << "\n";
        file << "blue=" << (int)g_state.blue << "\n";
        file << "brightness=" << (int)g_state.brightness << "\n";
        file << "speed=" << (int)g_state.speed << "\n";
        file << "kbMode=" << (int)g_state.kbMode << "\n";
        file << "edgeMode=" << (int)g_state.edgeMode << "\n";
        file << "enableAura=" << g_state.enableAura << "\n";
        file << "enableMouse=" << g_state.enableMouse << "\n";
        file << "enableKeyboard=" << g_state.enableKeyboard << "\n";
        file << "enableRAM=" << g_state.enableRAM << "\n";
        file << "enableEdge=" << g_state.enableEdge << "\n";
        file.close();
        // The profile just written becomes the active one. Without this,
        // lastProfile kept pointing at whatever was loaded before, so the next
        // Laden/Speichern - and any later restore - silently targeted the old
        // profile instead of the one the user just saved.
        g_state.currentProfile = name;
        g_state.lastProfile    = name;
        AppendStatus((L"Profile saved: " + name).c_str());
    }
}

bool LoadProfile(const std::wstring& name) {
    std::wstring path = GetAppDataPath() + L"\\profiles\\" + name + L".rgb";
    std::ifstream file(path);
    if (!file.is_open()) {
        return false;
    }

    uint8_t red = g_state.red;
    uint8_t green = g_state.green;
    uint8_t blue = g_state.blue;
    uint8_t brightness = g_state.brightness;
    uint8_t speed = g_state.speed;
    uint8_t kbMode = g_state.kbMode;
    uint8_t edgeMode = g_state.edgeMode;
    bool enableAura = g_state.enableAura;
    bool enableMouse = g_state.enableMouse;
    bool enableKeyboard = g_state.enableKeyboard;
    bool enableRAM = g_state.enableRAM;
    bool enableEdge = g_state.enableEdge;

    std::string line;
    while (std::getline(file, line)) {
        size_t pos = line.find('=');
        if (pos != std::string::npos) {
            std::string key = line.substr(0, pos);
            std::string value = line.substr(pos + 1);
            int val = 0;
            try {
                val = std::stoi(value);
            } catch (...) {
                continue;
            }

            if (key == "red") red = (uint8_t)val;
            else if (key == "green") green = (uint8_t)val;
            else if (key == "blue") blue = (uint8_t)val;
            else if (key == "brightness") brightness = (uint8_t)val;
            else if (key == "speed") speed = (uint8_t)val;
            else if (key == "kbMode") kbMode = (uint8_t)val;
            else if (key == "edgeMode") edgeMode = (uint8_t)val;
            else if (key == "enableAura") enableAura = (val != 0);
            else if (key == "enableMouse") enableMouse = (val != 0);
            else if (key == "enableKeyboard") enableKeyboard = (val != 0);
            else if (key == "enableRAM") enableRAM = (val != 0);
            else if (key == "enableEdge") enableEdge = (val != 0);
        }
    }

    file.close();

    // Atomic commit: apply loaded snapshot in one state update.
    //
    // Deliberate exception: a profile carries the global colour and the modes,
    // not per-channel overrides - the .rgb format keeps its 12 keys. An ASUS
    // channel the user overrode in the test dialog therefore keeps its colour
    // across a profile load; the precedence is resolved per channel in
    // ApplyAsusChannelColor, so nothing here has to know about it.
    g_state.red = red;
    g_state.green = green;
    g_state.blue = blue;
    // .rgb files are plain text and are also written by older builds, so the
    // values in them are input, not truth. edgeMode already went through
    // NormalizeEdgeMode; brightness and speed went in raw, straight from the
    // file into the profile block of the keyboard's flash. Clamped to the ranges
    // docs/Keyboard_Protocol.md section 3 documents (0..4 / 0..5) - the same
    // clamp the device setters now apply, so what the UI shows after a load and
    // what the hardware gets cannot drift apart.
    g_state.brightness = ClampBrightness(brightness);
    g_state.speed = ClampSpeed(speed);
    g_state.kbMode = kbMode;
    g_state.edgeMode = NormalizeEdgeMode(edgeMode);
    g_state.enableAura = enableAura;
    g_state.enableMouse = enableMouse;
    g_state.enableKeyboard = enableKeyboard;
    g_state.enableRAM = enableRAM;
    g_state.enableEdge = enableEdge;
    g_state.currentProfile = name;
    g_state.lastProfile = name;

    AppendStatus((L"Profile loaded: " + name).c_str());
    return true;
}

void RefreshProfileList() {
    g_state.profiles.clear();
    std::wstring searchPath = GetAppDataPath() + L"\\profiles\\*.rgb";
    WIN32_FIND_DATAW fd;
    HANDLE hFind = FindFirstFileW(searchPath.c_str(), &fd);
    if (hFind != INVALID_HANDLE_VALUE) {
        do {
            std::wstring name = fd.cFileName;
            name = name.substr(0, name.length() - 4);  // Remove .rgb
            g_state.profiles.push_back(name);
        } while (FindNextFileW(hFind, &fd));
        FindClose(hFind);
    }

    if (g_state.hComboProfiles) {
        SendMessage(g_state.hComboProfiles, CB_RESETCONTENT, 0, 0);
        for (const auto& p : g_state.profiles) {
            SendMessageW(g_state.hComboProfiles, CB_ADDSTRING, 0, (LPARAM)p.c_str());
        }
    }
}

//=============================================================================
// SYSTEM POWER CONTROL (Standby, Shutdown, Restart)
//=============================================================================

bool EnableShutdownPrivilege() {
    HANDLE hToken;
    TOKEN_PRIVILEGES tkp;

    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &hToken))
        return false;

    LookupPrivilegeValue(NULL, SE_SHUTDOWN_NAME, &tkp.Privileges[0].Luid);
    tkp.PrivilegeCount = 1;
    tkp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;

    AdjustTokenPrivileges(hToken, FALSE, &tkp, 0, NULL, 0);
    CloseHandle(hToken);

    return (GetLastError() == ERROR_SUCCESS);
}

// --- Resume gating -----------------------------------------------------------
// A post-resume reset is expensive: FullHIDReset() tears down and re-enumerates
// the whole HID stack and sleeps ~800ms, then every device is written again.
//
// Frueher konnten FUENF Quellen ihn anfordern: der Zeitsprung-Wachhund, die
// beiden APM-Resume-Nachrichten, Display-an und Entsperren. Drei davon feuern
// auch auf einer wachen Maschine. Jetzt ist es genau EINE - APM-Resume - und
// die Torsteuerung darunter ist die zweite Sicherung, nicht die erste.
//
// Warum der Wachhund weg ist: er verglich, ob ein Sleep(1000) laenger als 5 s
// gedauert hat, und setzte daraus g_suspendSeen - das eine Flag, dem die ganze
// Torsteuerung vertraut. Unter Last, beim Auslagern oder an einem Haltepunkt
// dauert ein Sleep(1000) laenger als 5 s, ohne dass irgendetwas geschlafen
// haette. Auf diesem Rechner ist automatischer Standby ausgeschaltet
// (powercfg: STANDBYIDLE = 0) und der Ruhezustand deaktiviert, PBT_APMSUSPEND
// kann also praktisch nie feuern - und trotzdem kamen Ausloeser. Per Ausschluss
// blieb nur der Wachhund.
//
// Ersetzt durch RegisterSuspendResumeNotification: ereignisgesteuert, im
// Leerlauf null CPU. Eine Pausenlogik "Wachhund schlaeft bei Benutzereingabe"
// haette den Sekundentakt nur ausgeduennt, nicht abgeschafft.
//
// Rules: only reset when a real suspend was observed, never more than one reset
// at a time, and at most one per cooldown window.
#define RESUME_COOLDOWN_MS 15000
std::atomic<bool> g_suspendSeen{false};        // genuine standby observed
std::atomic<bool> g_resetInFlight{false};      // reset currently running
std::atomic<bool> g_resetArmed{false};         // timer already scheduled
std::atomic<ULONGLONG> g_lastResetTick{0};     // completion time of last reset

// Ein Suspend kann uns jetzt auf zwei Wegen erreichen: als Standardnachricht an
// ein Top-Level-Fenster und ueber RegisterSuspendResumeNotification. Beide sind
// erwuenscht - der zweite traegt auch dort, wo der erste ausbleibt -, aber der
// Blackout soll deswegen nicht zweimal laufen.
#define SUSPEND_DEBOUNCE_MS 5000
std::atomic<ULONGLONG> g_lastSuspendTick{0};

// Rueckgabewerte der Benachrichtigungs-Registrierungen. Sie wurden bisher
// weggeworfen; damit war weder eine fehlgeschlagene Registrierung erkennbar
// noch das Abmelden moeglich.
HPOWERNOTIFY g_hDisplayNotify = NULL;
HPOWERNOTIFY g_hSuspendNotify = NULL;

// Die beiden Energie-GUIDs, ausgeschrieben mit ACHT gezaehlten Data4-Bytes.
//
// winnt.h deklariert sie ueber DEFINE_GUID nur als extern; die Definition kaeme
// aus einer zusaetzlichen Bibliothek. Hier stehen sie deshalb als eigene
// Konstanten, gegengelesen an Windows Kits/10/Include/10.0.26100.0/um/winnt.h
// Zeile 16306 und 16458:
//
//   GUID_CONSOLE_DISPLAY_STATE  6fe69556-704a-47a0-8f24-c28d936fda47
//   GUID_SYSTEM_AWAYMODE        98a7f580-01f7-48aa-9c0f-44352c29e5c0
//
// Genau hier stand der Fehler, der den ganzen Display-Zweig zu totem Code
// gemacht hat: Data4 mit sieben Eintraegen, das 0xc2 fehlte. Wer diese Zeilen
// aendert, zaehlt die geschweiften Klammern nach.
static const GUID kGuidConsoleDisplayState =
    { 0x6fe69556, 0x704a, 0x47a0, { 0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47 } };
static const GUID kGuidSystemAwayMode =
    { 0x98a7f580, 0x01f7, 0x48aa, { 0x9c, 0x0f, 0x44, 0x35, 0x2c, 0x29, 0xe5, 0xc0 } };

// Arm the deferred post-resume reset. Silently ignores triggers that are not
// backed by an actual suspend, and those inside the cooldown window.
static void ScheduleResumeReset(HWND hWnd) {
    if (!g_suspendSeen.load()) return;   // display-on / unlock while awake
    if (g_resetInFlight.load()) return;
    // Already scheduled: leave the pending timer alone. Re-arming on every
    // event would push the deadline out indefinitely while the display keeps
    // cycling, so the reset would never actually run.
    if (g_resetArmed.load()) return;
    ULONGLONG last = g_lastResetTick.load();
    if (last && (GetTickCount64() - last) < RESUME_COOLDOWN_MS) return;
    g_resetArmed = true;
    SetTimer(hWnd, ID_TIMER_RESUME, 3000, NULL);
}

void SystemStandby() {
    AppendStatus(L"Initiating system standby...");
    SetSuspendState(FALSE, FALSE, FALSE);  // Standby (not hibernate)
}

void SystemShutdown() {
    if (EnableShutdownPrivilege()) {
        AppendStatus(L"Initiating system shutdown...");
        ExitWindowsEx(EWX_SHUTDOWN | EWX_FORCE, SHTDN_REASON_MAJOR_OTHER);
    } else {
        AppendStatus(L"Failed to get shutdown privilege");
    }
}

void SystemRestart() {
    if (EnableShutdownPrivilege()) {
        AppendStatus(L"Initiating system restart...");
        ExitWindowsEx(EWX_REBOOT | EWX_FORCE, SHTDN_REASON_MAJOR_OTHER);
    } else {
        AppendStatus(L"Failed to get shutdown privilege");
    }
}

//=============================================================================
// APPLY ALL COLORS
//=============================================================================


void ApplyWorkerLoop() {
    while (true) {
        {
            std::unique_lock<std::mutex> lock(g_state.applyMutex);
            g_state.applyCv.wait(lock, [] {
                return !g_state.applyWorkerRunning || g_state.applyRequested;
            });
            if (!g_state.applyWorkerRunning) {
                break;
            }
            g_state.applyRequested = false;
        }
        ApplyColors();
    }
}

void StartApplyWorker() {
    std::lock_guard<std::mutex> lock(g_state.applyMutex);
    if (g_state.applyWorkerRunning) return;
    g_state.applyWorkerRunning = true;
    g_state.applyRequested = false;
    g_state.applyWorker = std::thread(ApplyWorkerLoop);
}

void StopApplyWorker() {
    {
        std::lock_guard<std::mutex> lock(g_state.applyMutex);
        g_state.applyWorkerRunning = false;
        g_state.applyRequested = false;
    }
    g_state.applyCv.notify_all();
    if (g_state.applyWorker.joinable()) {
        g_state.applyWorker.join();
    }
}

void RequestApplyColors(bool force) {
    (void)force;
    {
        std::lock_guard<std::mutex> lock(g_state.applyMutex);
        g_state.applyRequested = true;
    }
    g_state.applyCv.notify_one();
}

void CommitStateAndApply(bool forceApply) {
    SaveSettings();
    RequestApplyColors(forceApply);
}

//=============================================================================
// UI HELPER FUNCTIONS (moved from top of file)
//=============================================================================

// Oeffnet einen Farbauswahldialog und uebernimmt die gewaehlte Farbe in die UI
// Gibt zurueck, ob der Benutzer wirklich eine Farbe gewaehlt hat.
//
// Frueher void: der Aufrufer konnte "abgebrochen" nicht von "uebernommen"
// unterscheiden und musste daher entweder immer oder nie speichern. Der einzige
// verbliebene Aufrufer (der Vorschau-Swatch) hat sich fuer "nie" entschieden -
// siehe ColorPreviewSubclassProc.
bool PickColor() {
    CHOOSECOLORW cc = {0};
    static COLORREF customColors[16] = {0};
    cc.lStructSize = sizeof(cc);
    cc.hwndOwner = g_state.hWnd;
    COLORREF rgb = RGB(g_state.red, g_state.green, g_state.blue);
    cc.rgbResult = rgb;
    cc.lpCustColors = customColors;
    cc.Flags = CC_FULLOPEN | CC_RGBINIT;
    if (ChooseColorW(&cc)) {
        g_state.red = GetRValue(cc.rgbResult);
        g_state.green = GetGValue(cc.rgbResult);
        g_state.blue = GetBValue(cc.rgbResult);
        UpdateSliders();
        UpdatePreview();
        if (g_state.hEditHex) {
            wchar_t hex[10];
            swprintf(hex, 10, L"#%02X%02X%02X", g_state.red, g_state.green, g_state.blue);
            SetWindowTextW(g_state.hEditHex, hex);
        }
        return true;
    }
    return false;
}

// Parst einen Hex-String wie #RRGGBB und setzt die Farbe
void ParseHexColor(const wchar_t* hex) {
    if (!hex) return;
    int r=0, g=0, b=0;
    if (wcslen(hex) == 7 && hex[0] == L'#') {
        swscanf(hex+1, L"%02x%02x%02x", &r, &g, &b);
    } else if (wcslen(hex) == 6) {
        swscanf(hex, L"%02x%02x%02x", &r, &g, &b);
    } else {
        return;
    }
    g_state.red = (uint8_t)r;
    g_state.green = (uint8_t)g;
    g_state.blue = (uint8_t)b;
    UpdateSliders();
    UpdatePreview();
}

// Aktualisiert die Farbvorschau in der UI
void UpdatePreview() {
    if (g_state.hPreview) {
        InvalidateRect(g_state.hPreview, NULL, TRUE);
    }
    // Update modern color preview
    g_colorPreview.r = g_state.red;
    g_colorPreview.g = g_state.green;
    g_colorPreview.b = g_state.blue;
}

// Setzt die Slider-Positionen auf die aktuellen RGB-Werte
void UpdateSliders() {
    if (g_state.hSliderR) SendMessage(g_state.hSliderR, TBM_SETPOS, TRUE, g_state.red);
    if (g_state.hSliderG) SendMessage(g_state.hSliderG, TBM_SETPOS, TRUE, g_state.green);
    if (g_state.hSliderB) SendMessage(g_state.hSliderB, TBM_SETPOS, TRUE, g_state.blue);
    if (g_state.hLabelRVal) {
        wchar_t buf[8]; swprintf(buf, 8, L"%d", g_state.red);
        SetWindowTextW(g_state.hLabelRVal, buf);
    }
    if (g_state.hLabelGVal) {
        wchar_t buf[8]; swprintf(buf, 8, L"%d", g_state.green);
        SetWindowTextW(g_state.hLabelGVal, buf);
    }
    if (g_state.hLabelBVal) {
        wchar_t buf[8]; swprintf(buf, 8, L"%d", g_state.blue);
        SetWindowTextW(g_state.hLabelBVal, buf);
    }
}

//=============================================================================
// PRESET & UI UPDATE FUNCTIONS
//=============================================================================

void SetPresetColor(int r, int g, int b) {
    // Wer eine Farbe waehlt, will Licht. Bliebe lightsOff stehen, wuerde die
    // Konfiguration "aus" behaupten, waehrend die Geraete leuchten - und der
    // naechste Start haette sie wieder ausgeschaltet.
    g_config.lightsOff = false;
    g_state.red = (uint8_t)r;
    g_state.green = (uint8_t)g;
    g_state.blue = (uint8_t)b;
    UpdateSliders();
    UpdatePreview();
    if (g_state.hEditHex) {
        wchar_t hex[10];
        swprintf(hex, 10, L"#%02X%02X%02X", r, g, b);
        SetWindowTextW(g_state.hEditHex, hex);
    }
    // Save to settings
    CommitStateAndApply(false);
}

void UpdateAllControls() {
    UpdateSliders();
    UpdatePreview();
    if (g_state.hEditHex) {
        wchar_t hex[10];
        swprintf(hex, 10, L"#%02X%02X%02X", g_state.red, g_state.green, g_state.blue);
        SetWindowTextW(g_state.hEditHex, hex);
    }
    if (g_state.hCheckAura) SendMessage(g_state.hCheckAura, BM_SETCHECK, g_state.enableAura ? BST_CHECKED : BST_UNCHECKED, 0);
    if (g_state.hCheckMouse) SendMessage(g_state.hCheckMouse, BM_SETCHECK, g_state.enableMouse ? BST_CHECKED : BST_UNCHECKED, 0);
    if (g_state.hCheckKeyboard) SendMessage(g_state.hCheckKeyboard, BM_SETCHECK, g_state.enableKeyboard ? BST_CHECKED : BST_UNCHECKED, 0);
    if (g_state.hCheckRAM) SendMessage(g_state.hCheckRAM, BM_SETCHECK, g_state.enableRAM ? BST_CHECKED : BST_UNCHECKED, 0);
    if (g_state.hCheckEdge) SendMessage(g_state.hCheckEdge, BM_SETCHECK, g_state.enableEdge ? BST_CHECKED : BST_UNCHECKED, 0);
    if (g_state.hCheckAutostart) SendMessage(g_state.hCheckAutostart, BM_SETCHECK, g_state.autostart ? BST_CHECKED : BST_UNCHECKED, 0);
    if (g_state.hCheckMinimizeTray) SendMessage(g_state.hCheckMinimizeTray, BM_SETCHECK, g_state.minimizeToTray ? BST_CHECKED : BST_UNCHECKED, 0);
    if (g_state.hCheckAutoApply) SendMessage(g_state.hCheckAutoApply, BM_SETCHECK, g_state.autoApply ? BST_CHECKED : BST_UNCHECKED, 0);
    if (g_state.hSliderBrightness) SendMessage(g_state.hSliderBrightness, TBM_SETPOS, TRUE, g_state.brightness);
    if (g_state.hSliderSpeed) SendMessage(g_state.hSliderSpeed, TBM_SETPOS, TRUE, g_state.speed);
    
    // Sync Combos
    if (g_state.hComboKbMode) {
        SendMessage(g_state.hComboKbMode, CB_SETCURSEL, KbModeToIndex(g_state.kbMode), 0);
    }
    if (g_state.hComboEdgeMode) SendMessage(g_state.hComboEdgeMode, CB_SETCURSEL, EdgeModeToIndex(g_state.edgeMode), 0);
    
    // Sync Profile Combo selection
    if (g_state.hComboProfiles && !g_state.currentProfile.empty()) {
        int idx = (int)SendMessageW(g_state.hComboProfiles, CB_FINDSTRINGEXACT, -1, (LPARAM)g_state.currentProfile.c_str());
        if (idx != CB_ERR) {
            SendMessage(g_state.hComboProfiles, CB_SETCURSEL, idx, 0);
        } else {
            SetWindowTextW(g_state.hComboProfiles, g_state.currentProfile.c_str());
        }
    }
}


// Der Aus-Knopf als Schalter. Erster Druck sichert den Stand und schaltet aus,
// zweiter stellt Farbe, Modi und Helligkeit exakt wieder her.
void ToggleLightsOff() {
    if (!g_config.lightsOff) {
        g_config.savedR          = g_state.red;
        g_config.savedG          = g_state.green;
        g_config.savedB          = g_state.blue;
        g_config.savedKbMode     = (uint8_t)g_state.kbMode;
        g_config.savedEdgeMode   = (uint8_t)g_state.edgeMode;
        g_config.savedBrightness = (uint8_t)g_state.brightness;
        g_config.lightsOff       = true;
        SaveSettings();

        ClearStatus();
        AppendStatus(L"=== Beleuchtung ausschalten ===");
        // Nicht im Nachrichtenzweig: die Setter schlafen zwischen den Writes,
        // und eine blockierte Pumpe laesst das Fenster einfrieren.
        std::thread([] { ApplyLightsOff(); }).detach();
    } else {
        g_state.red        = g_config.savedR;
        g_state.green      = g_config.savedG;
        g_state.blue       = g_config.savedB;
        g_state.kbMode     = g_config.savedKbMode;
        g_state.edgeMode   = NormalizeEdgeMode(g_config.savedEdgeMode);
        g_state.brightness = g_config.savedBrightness;
        g_config.lightsOff = false;

        UpdateAllControls();
        ClearStatus();
        AppendStatus(L"=== Beleuchtung wieder an ===");
        CommitStateAndApply(true);
    }
}

// Sagt einmal beim Start, welche Aura-Kanaele nicht der Globalfarbe folgen.
//
// Der Anlass ist gemessen: auf diesem Rechner standen aura[1] und aura[2] auf
// override_active, ohne dass es dafuer irgendwo einen Hinweis gab. Gesetzt
// werden sie beilaeufig - eine Reglerbewegung im ASUS-Testdialog genuegt - und
// danach ignoriert der Kanal jede Farbwahl. Wer das nicht weiss, haelt die
// Farbknoepfe fuer kaputt.
static void AppendOverrideNotice() {
    wchar_t list[128] = L"";
    int n = 0;
    for (int i = 0; i < AURA_CONFIG_CHANNELS; i++) {
        if (!g_config.aura[i].override_active) continue;
        wchar_t one[16];
        swprintf(one, 16, n ? L", %d" : L"%d", i);
        wcscat_s(list, 128, one);
        n++;
    }
    if (n == 0) return;

    wchar_t buf[256];
    swprintf(buf, 256,
             L"Hinweis: Aura-Kanal %s folgt nicht der Globalfarbe (eigene Farbe). "
             L"\"ASUS Test\" \u2192 \"Alle folgen Global\" hebt das auf.", list);
    AppendStatus(buf);
}

//=============================================================================
// STATUS LOG SCROLLBAR
//=============================================================================
// The log had the EDIT control's own scrollbar, painted over in the card's
// colours. That was a race, and it was lost: the control's non-client area
// belongs to the system, which repaints it whenever it likes - on hover, on a
// theme change, after a caption attribute is set - without a WM_NCPAINT ever
// reaching the subclass. Measured: with the pointer resting on the bar, our
// version and the system's grey one alternated; at 40 px the strip read 240,
// 240, 240 where the card is 28, 32, 42.
//
// So the control no longer has a scrollbar at all (no WS_VSCROLL). The bar
// below is drawn by the parent window as part of the card, and the parent also
// handles the mouse for it. Nothing else draws there, so nothing can overwrite
// it.
#define LOG_SB_W    10   // width of the bar
#define LOG_SB_GAP  4    // gap between the text area and the bar

static bool g_logSbDragging = false;
static int  g_logSbGrabOffset = 0;   // pointer offset inside the thumb, in px

// Where the bar sits, in the parent's client coordinates.
static RECT LogScrollbarRect() {
    RECT rc = { 0, 0, 0, 0 };
    if (!g_state.hStatus || !IsWindow(g_state.hStatus)) return rc;
    RECT r;
    GetWindowRect(g_state.hStatus, &r);
    MapWindowPoints(NULL, GetParent(g_state.hStatus), (POINT*)&r, 2);
    rc.left   = r.right + LOG_SB_GAP;
    rc.right  = rc.left + LOG_SB_W;
    rc.top    = r.top;
    rc.bottom = r.bottom;
    return rc;
}

// Line counts straight from the control. EM_GETLINECOUNT counts wrapped lines,
// which is what a multiline EDIT actually scrolls by.
static bool LogScrollMetrics(int& first, int& visible, int& total) {
    HWND h = g_state.hStatus;
    first = visible = total = 0;
    if (!h || !IsWindow(h)) return false;

    total = (int)SendMessage(h, EM_GETLINECOUNT, 0, 0);
    first = (int)SendMessage(h, EM_GETFIRSTVISIBLELINE, 0, 0);

    RECT rc;
    GetClientRect(h, &rc);
    HDC hdc = GetDC(h);
    HFONT hf = (HFONT)SendMessage(h, WM_GETFONT, 0, 0);
    HFONT hOld = hf ? (HFONT)SelectObject(hdc, hf) : NULL;
    TEXTMETRICW tm = {};
    GetTextMetricsW(hdc, &tm);
    if (hOld) SelectObject(hdc, hOld);
    ReleaseDC(h, hdc);

    int lineH = (tm.tmHeight > 0) ? tm.tmHeight : 16;
    visible = (rc.bottom - rc.top) / lineH;
    if (visible < 1) visible = 1;
    return total > visible;
}

// Thumb geometry inside the bar; false when there is nothing to scroll.
static bool LogThumbRect(RECT& thumb) {
    RECT bar = LogScrollbarRect();
    int first = 0, visible = 0, total = 0;
    if (bar.bottom <= bar.top || !LogScrollMetrics(first, visible, total)) return false;

    int trackH = bar.bottom - bar.top;
    int thumbH = MulDiv(trackH, visible, total);
    if (thumbH < 24) thumbH = 24;
    if (thumbH > trackH) thumbH = trackH;

    int span = total - visible;
    if (first > span) first = span;
    if (first < 0) first = 0;
    int y = bar.top + (span > 0 ? MulDiv(trackH - thumbH, first, span) : 0);

    thumb.left = bar.left;
    thumb.right = bar.right;
    thumb.top = y;
    thumb.bottom = y + thumbH;
    return true;
}

// Drawn into the parent's double buffer, right after the cards - the bar lives
// on the log card, so the card body is its track and only the thumb is needed.
static void DrawLogScrollbar(HDC hdc) {
    RECT thumb;
    if (!LogThumbRect(thumb)) return;   // nothing to scroll: no bar at all

    Gdiplus::Graphics g(hdc);
    g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);

    Gdiplus::RectF t((float)thumb.left, (float)thumb.top,
                     (float)(thumb.right - thumb.left),
                     (float)(thumb.bottom - thumb.top));
    float radius = t.Width / 2.0f;

    Gdiplus::Color shade = g_mTheme->isDark ? Gdiplus::Color(255, 255, 255, 255)
                                            : Gdiplus::Color(255, 0, 0, 0);
    Gdiplus::Color base = BlendColors(g_mTheme->bgCard, shade,
                                      g_logSbDragging ? 0.26f : 0.18f);
    Gdiplus::Color top  = BlendColors(base, shade, 0.10f);

    // A little shading: soft shadow one pixel below, then a gradient thumb.
    Gdiplus::RectF sh(t.X, t.Y + 1.0f, t.Width, t.Height);
    DrawRoundedRect(g, sh, radius, Gdiplus::Color(g_mTheme->isDark ? 70 : 40, 0, 0, 0));
    DrawGradientRoundedRect(g, t, radius, top, base,
                            BlendColors(base, shade, 0.06f), 1.0f);
}

static void InvalidateLogScrollbar(HWND hParent) {
    RECT bar = LogScrollbarRect();
    if (bar.bottom > bar.top) {
        InflateRect(&bar, 2, 2);
        InvalidateRect(hParent, &bar, FALSE);
    }
}

// Scrolls so that the given line is the first visible one.
static void LogScrollToLine(int line) {
    int first = 0, visible = 0, total = 0;
    if (!LogScrollMetrics(first, visible, total)) return;
    int span = total - visible;
    if (line < 0) line = 0;
    if (line > span) line = span;
    if (line != first) SendMessage(g_state.hStatus, EM_LINESCROLL, 0, (LPARAM)(line - first));
}

//=============================================================================
// TITLE BAR + TRAY MENU COLOURING
//=============================================================================
// The caption is drawn by the desktop window manager, not by the app, so it
// cannot be painted like the rest of the surface - it can only be told which
// colours to use. Three attributes do that on Windows 11 (build 22000 and up);
// on older systems they fail harmlessly and only the dark-mode flag applies,
// which at least turns the caption dark instead of white.
#ifndef DWMWA_USE_IMMERSIVE_DARK_MODE
#define DWMWA_USE_IMMERSIVE_DARK_MODE 20
#endif
#ifndef DWMWA_BORDER_COLOR
#define DWMWA_BORDER_COLOR 34
#endif
#ifndef DWMWA_CAPTION_COLOR
#define DWMWA_CAPTION_COLOR 35
#endif
#ifndef DWMWA_TEXT_COLOR
#define DWMWA_TEXT_COLOR 36
#endif

static void ApplyThemedTitleBar(HWND hWnd) {
    if (!hWnd || !g_currentTheme) return;

    // Dark mode first: on builds without the colour attributes this is the
    // whole effect, and on newer ones it keeps the system's own hover
    // highlights on the caption buttons in the right shade.
    BOOL dark = (g_currentTheme->id != 1) ? TRUE : FALSE;   // 1 = light theme
    DwmSetWindowAttribute(hWnd, DWMWA_USE_IMMERSIVE_DARK_MODE, &dark, sizeof(dark));

    COLORREF caption = g_currentTheme->bgWindowTop;
    COLORREF text    = g_currentTheme->textPrimary;
    COLORREF border  = g_currentTheme->border;
    DwmSetWindowAttribute(hWnd, DWMWA_CAPTION_COLOR, &caption, sizeof(caption));
    DwmSetWindowAttribute(hWnd, DWMWA_TEXT_COLOR,    &text,    sizeof(text));
    DwmSetWindowAttribute(hWnd, DWMWA_BORDER_COLOR,  &border,  sizeof(border));
}

// The tray menu is owner-drawn. A plain popup menu is painted by the system in
// its own colours; MIM_BACKGROUND alone would only repaint the ground and leave
// black system text standing on it. So every entry is drawn here - separators
// included, otherwise the system draws an etched grey line across the dark
// ground.
struct TrayMenuEntry {
    UINT id;
    const wchar_t* text;   // nullptr = separator
};

static HBRUSH g_hTrayMenuBrush = NULL;
static HFONT  g_hTrayMenuFont = NULL;

static HFONT TrayMenuFont() {
    if (!g_hTrayMenuFont) {
        g_hTrayMenuFont = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");
    }
    return g_hTrayMenuFont;
}

static void FreeTrayMenuResources() {
    if (g_hTrayMenuBrush) { DeleteObject(g_hTrayMenuBrush); g_hTrayMenuBrush = NULL; }
    if (g_hTrayMenuFont)  { DeleteObject(g_hTrayMenuFont);  g_hTrayMenuFont = NULL; }
}

//=============================================================================
// TRAY ICON FUNCTIONS
//=============================================================================

void MinimizeToTray() {
    NOTIFYICONDATAW& nid = g_state.nid;
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(nid);
    nid.hWnd = g_state.hWnd;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_TRAYICON;
    // LoadIcon always hands back the SM_CXICON size (32px) and leaves the
    // shrinking to the shell. LoadImage with the small-icon metrics picks the
    // 16/20/24px image out of the icon instead, which is the one drawn at that
    // size - on a 224x256 source the difference is the whole silhouette.
    if (g_hTrayIcon) { DestroyIcon(g_hTrayIcon); g_hTrayIcon = NULL; }
    g_hTrayIcon = (HICON)LoadImageW(GetModuleHandle(NULL), MAKEINTRESOURCEW(101),
        IMAGE_ICON, GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON),
        LR_DEFAULTCOLOR);
    if (!g_hTrayIcon) {
        LogDebug("Tray: LoadImage(101) fehlgeschlagen - Icon-Ressource pruefen");
        g_hTrayIcon = LoadIcon(GetModuleHandle(NULL), MAKEINTRESOURCE(101));
    }
    nid.hIcon = g_hTrayIcon;
    wcscpy_s(nid.szTip, APP_NAME);
    Shell_NotifyIconW(NIM_ADD, &nid);
    ShowWindow(g_state.hWnd, SW_HIDE);
    g_state.minimizedToTray = true;
}

void RestoreFromTray() {
    ShowWindow(g_state.hWnd, SW_SHOW);
    SetForegroundWindow(g_state.hWnd);
    g_state.minimizedToTray = false;
}

void RemoveTrayIcon() {
    Shell_NotifyIconW(NIM_DELETE, &g_state.nid);
    if (g_hTrayIcon) { DestroyIcon(g_hTrayIcon); g_hTrayIcon = NULL; }
    g_state.nid.hIcon = NULL;
}

void ShowTrayMenu(HWND hWnd) {
    // Static, because the entries are handed to the menu as item data and have
    // to stay valid for as long as the menu is on screen.
    static const TrayMenuEntry entries[] = {
        { ID_TRAY_SHOW,     L"Show" },
        { 0,                nullptr },
        { ID_TRAY_BLUE,     L"Blue" },
        { ID_TRAY_RED,      L"Red" },
        { ID_TRAY_GREEN,    L"Green" },
        { ID_TRAY_WHITE,    L"White" },
        { ID_TRAY_OFF,      L"Off" },
        { 0,                nullptr },
        { ID_TRAY_STANDBY,  L"Standby" },
        { ID_TRAY_SHUTDOWN, L"Shutdown" },
        { ID_TRAY_RESTART,  L"Restart" },
        { 0,                nullptr },
        { ID_TRAY_EXIT,     L"Exit" },
    };

    POINT pt;
    GetCursorPos(&pt);
    HMENU hMenu = CreatePopupMenu();

    // The ground behind and between the items - without it a light frame is
    // left standing around the owner-drawn entries.
    if (!g_hTrayMenuBrush) g_hTrayMenuBrush = CreateSolidBrush(g_currentTheme->groupBodyBg);
    MENUINFO mi = { sizeof(mi) };
    mi.fMask = MIM_BACKGROUND | MIM_APPLYTOSUBMENUS;
    mi.hbrBack = g_hTrayMenuBrush;
    SetMenuInfo(hMenu, &mi);

    for (size_t i = 0; i < ARRAYSIZE(entries); i++) {
        // Separators stay unselectable; everything is drawn in WM_DRAWITEM.
        UINT flags = MF_OWNERDRAW | (entries[i].text ? 0 : (MF_DISABLED | MF_GRAYED));
        AppendMenuW(hMenu, flags, entries[i].id, (LPCWSTR)&entries[i]);
    }

    SetForegroundWindow(hWnd);
    TrackPopupMenu(hMenu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hWnd, NULL);
    DestroyMenu(hMenu);
}

//=============================================================================
// CHANNEL SETTINGS DIALOG - Proper WndProc-based popup (not DialogBoxIndirect)
//=============================================================================

// Per-channel slider handles stored as window user data
struct ChanDlgData {
    HWND hSliderR[8];
    HWND hSliderG[8];
    HWND hSliderB[8];
    HWND hValR[8];
    HWND hValG[8];
    HWND hValB[8];
    HWND hParent;
};

static LRESULT CALLBACK ChanSettingsWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ChanDlgData* d = (ChanDlgData*)GetWindowLongPtrW(hWnd, GWLP_USERDATA);

    switch (msg) {
    case WM_CREATE: {
        d = new ChanDlgData();
        memset(d, 0, sizeof(ChanDlgData));
        SetWindowLongPtrW(hWnd, GWLP_USERDATA, (LONG_PTR)d);

        HINSTANCE hInst = GetModuleHandleW(NULL);
        // Column layout: label(90) | R-lbl(18)+slider(110)+val(32) | G | B
        int colLabel = 10;
        int colR = 104, colG = 268, colB = 432;
        int sliderW = 110;
        int y = 36;

        // Header labels
        CreateWindowW(L"STATIC", L"Channel",  WS_CHILD|WS_VISIBLE, colLabel, 10, 90,  18, hWnd, NULL, hInst, NULL);
        CreateWindowW(L"STATIC", L"Red (0-200)",   WS_CHILD|WS_VISIBLE, colR,   10, 140, 18, hWnd, NULL, hInst, NULL);
        CreateWindowW(L"STATIC", L"Green (0-200)", WS_CHILD|WS_VISIBLE, colG,   10, 140, 18, hWnd, NULL, hInst, NULL);
        CreateWindowW(L"STATIC", L"Blue (0-200)",  WS_CHILD|WS_VISIBLE, colB,   10, 140, 18, hWnd, NULL, hInst, NULL);

        for (int i = 0; i < 8; i++) {
            wchar_t label[32];
            swprintf(label, 32, L"ASUS Ch %d", i);
            CreateWindowW(L"STATIC", label, WS_CHILD|WS_VISIBLE, colLabel, y+3, 90, 20, hWnd, NULL, hInst, NULL);

            // R
            d->hSliderR[i] = CreateWindowW(TRACKBAR_CLASSW, L"",
                WS_CHILD|WS_VISIBLE|WS_TABSTOP|TBS_HORZ|TBS_NOTICKS,
                colR, y-1, sliderW, 24, hWnd, (HMENU)(INT_PTR)(7000+i*3), hInst, NULL);
            SendMessage(d->hSliderR[i], TBM_SETRANGE, TRUE, MAKELPARAM(0, 200));
            SendMessage(d->hSliderR[i], TBM_SETPOS,   TRUE, g_config.aura[i].red_adjust);
            wchar_t v[8]; swprintf(v, 8, L"%d", g_config.aura[i].red_adjust);
            d->hValR[i] = CreateWindowW(L"STATIC", v, WS_CHILD|WS_VISIBLE|SS_CENTER,
                colR+sliderW+2, y+3, 30, 18, hWnd, NULL, hInst, NULL);

            // G
            d->hSliderG[i] = CreateWindowW(TRACKBAR_CLASSW, L"",
                WS_CHILD|WS_VISIBLE|WS_TABSTOP|TBS_HORZ|TBS_NOTICKS,
                colG, y-1, sliderW, 24, hWnd, (HMENU)(INT_PTR)(7001+i*3), hInst, NULL);
            SendMessage(d->hSliderG[i], TBM_SETRANGE, TRUE, MAKELPARAM(0, 200));
            SendMessage(d->hSliderG[i], TBM_SETPOS,   TRUE, g_config.aura[i].green_adjust);
            swprintf(v, 8, L"%d", g_config.aura[i].green_adjust);
            d->hValG[i] = CreateWindowW(L"STATIC", v, WS_CHILD|WS_VISIBLE|SS_CENTER,
                colG+sliderW+2, y+3, 30, 18, hWnd, NULL, hInst, NULL);

            // B
            d->hSliderB[i] = CreateWindowW(TRACKBAR_CLASSW, L"",
                WS_CHILD|WS_VISIBLE|WS_TABSTOP|TBS_HORZ|TBS_NOTICKS,
                colB, y-1, sliderW, 24, hWnd, (HMENU)(INT_PTR)(7002+i*3), hInst, NULL);
            SendMessage(d->hSliderB[i], TBM_SETRANGE, TRUE, MAKELPARAM(0, 200));
            SendMessage(d->hSliderB[i], TBM_SETPOS,   TRUE, g_config.aura[i].blue_adjust);
            swprintf(v, 8, L"%d", g_config.aura[i].blue_adjust);
            d->hValB[i] = CreateWindowW(L"STATIC", v, WS_CHILD|WS_VISIBLE|SS_CENTER,
                colB+sliderW+2, y+3, 30, 18, hWnd, NULL, hInst, NULL);

            y += 30;
        }

        // Hint + buttons
        int btnY = y + 8;
        CreateWindowW(L"STATIC", g_str->csHint, WS_CHILD|WS_VISIBLE,
            colLabel, btnY, 420, 20, hWnd, NULL, hInst, NULL);
        HWND hBtnOk = CreateWindowW(L"BUTTON", g_str->csSaveClose,
            WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,
            colLabel, btnY+28, 100, 30, hWnd, (HMENU)IDOK, hInst, NULL);
        HWND hBtnReset = CreateWindowW(L"BUTTON", g_str->csResetAll,
            WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,
            colLabel+110, btnY+28, 120, 30, hWnd, (HMENU)IDRETRY, hInst, NULL);
        HWND hBtnCancel = CreateWindowW(L"BUTTON", L"Abbrechen",
            WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_PUSHBUTTON,
            colLabel+240, btnY+28, 100, 30, hWnd, (HMENU)IDCANCEL, hInst, NULL);

        // Apply dark-theme font and subclassing to all child controls
        HFONT hFont = CreateFontW(-13, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_SWISS, L"Segoe UI");
        EnumChildWindows(hWnd, [](HWND hChild, LPARAM lParam) -> BOOL {
            SendMessage(hChild, WM_SETFONT, lParam, TRUE);
            wchar_t cls[64];
            GetClassNameW(hChild, cls, 64);
            if (wcscmp(cls, L"Button") == 0 || wcscmp(cls, L"BUTTON") == 0) {
                SetWindowSubclass(hChild, BtnCheckboxSubclassProc, 1, 0);
                // Remove native theme so our custom WM_PAINT takes full control
                SetWindowTheme(hChild, L"", L"");
                InvalidateRect(hChild, NULL, TRUE);
            } else if (wcscmp(cls, L"Static") == 0 || wcscmp(cls, L"STATIC") == 0) {
                SetWindowSubclass(hChild, StaticSubclassProc, 1, 0);
                InvalidateRect(hChild, NULL, TRUE);
            } else if (wcscmp(cls, L"msctls_trackbar32") == 0) {
                SetWindowTheme(hChild, L"DarkMode_Explorer", NULL);
            }
            return TRUE;
        }, (LPARAM)hFont);

        (void)hBtnOk; (void)hBtnReset; (void)hBtnCancel;
        return 0;
    }

    case WM_HSCROLL: {
        if (!d) break;
        HWND hSlider = (HWND)lParam;
        for (int i = 0; i < 8; i++) {
            if (hSlider == d->hSliderR[i]) {
                int val = (int)SendMessage(hSlider, TBM_GETPOS, 0, 0);
                g_config.aura[i].red_adjust = val;
                wchar_t v[8]; swprintf(v, 8, L"%d", val);
                SetWindowTextW(d->hValR[i], v);
            } else if (hSlider == d->hSliderG[i]) {
                int val = (int)SendMessage(hSlider, TBM_GETPOS, 0, 0);
                g_config.aura[i].green_adjust = val;
                wchar_t v[8]; swprintf(v, 8, L"%d", val);
                SetWindowTextW(d->hValG[i], v);
            } else if (hSlider == d->hSliderB[i]) {
                int val = (int)SendMessage(hSlider, TBM_GETPOS, 0, 0);
                g_config.aura[i].blue_adjust = val;
                wchar_t v[8]; swprintf(v, 8, L"%d", val);
                SetWindowTextW(d->hValB[i], v);
            }
        }
        break;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (id == IDOK) {
            // Values already updated live via WM_HSCROLL; just save & close
            SaveSettings();
            HWND hPar = d ? d->hParent : GetWindow(hWnd, GW_OWNER);
            if (d) { delete d; SetWindowLongPtrW(hWnd, GWLP_USERDATA, 0); d = nullptr; }
            if (hPar) { EnableWindow(hPar, TRUE); SetForegroundWindow(hPar); }
            DestroyWindow(hWnd);
        } else if (id == IDRETRY) {
            if (!d) break;
            for (int i = 0; i < 8; i++) {
                g_config.aura[i].red_adjust = 100;
                g_config.aura[i].green_adjust = 100;
                g_config.aura[i].blue_adjust = 100;
                SendMessage(d->hSliderR[i], TBM_SETPOS, TRUE, 100);
                SendMessage(d->hSliderG[i], TBM_SETPOS, TRUE, 100);
                SendMessage(d->hSliderB[i], TBM_SETPOS, TRUE, 100);
                SetWindowTextW(d->hValR[i], L"100");
                SetWindowTextW(d->hValG[i], L"100");
                SetWindowTextW(d->hValB[i], L"100");
            }
        } else if (id == IDCANCEL) {
            HWND hPar = d ? d->hParent : GetWindow(hWnd, GW_OWNER);
            if (d) { delete d; SetWindowLongPtrW(hWnd, GWLP_USERDATA, 0); d = nullptr; }
            if (hPar) { EnableWindow(hPar, TRUE); SetForegroundWindow(hPar); }
            DestroyWindow(hWnd);
        }
        break;
    }

    case WM_CTLCOLORSTATIC: {
        HDC hdc = (HDC)wParam;
        SetTextColor(hdc, RGB(220, 225, 235));
        SetBkMode(hdc, TRANSPARENT);
        static HBRUSH hStaticBrush = CreateSolidBrush(RGB(30, 34, 46));
        return (LRESULT)hStaticBrush;
    }

    // WM_CTLCOLORBTN: return transparent brush so BtnCheckboxSubclassProc
    // can draw the full button background via WM_ERASEBKGND / WM_PAINT.
    // Native buttons only respect this if they are owner-draw; our subclass
    // handles painting itself, so we just supply the background brush.
    case WM_CTLCOLORBTN: {
        HDC hdc = (HDC)wParam;
        SetBkMode(hdc, TRANSPARENT);
        static HBRUSH hBtnBrush = CreateSolidBrush(RGB(30, 34, 46));
        return (LRESULT)hBtnBrush;
    }

    case WM_PRINTCLIENT: {
        // BtnCheckboxSubclassProc calls WM_PRINTCLIENT on parent to get bg
        HDC hdc = (HDC)wParam;
        RECT rc; GetClientRect(hWnd, &rc);
        HBRUSH hBr = CreateSolidBrush(RGB(30, 34, 46));
        FillRect(hdc, &rc, hBr);
        DeleteObject(hBr);
        return 1;
    }

    case WM_ERASEBKGND: {
        HDC hdc = (HDC)wParam;
        RECT rc; GetClientRect(hWnd, &rc);
        HBRUSH hBr = CreateSolidBrush(RGB(30, 34, 46));
        FillRect(hdc, &rc, hBr);
        DeleteObject(hBr);
        return 1;
    }

    case WM_DESTROY: {
        HWND hParent = GetWindow(hWnd, GW_OWNER);
        if (d) { delete d; SetWindowLongPtrW(hWnd, GWLP_USERDATA, 0); }
        if (hParent) { EnableWindow(hParent, TRUE); SetForegroundWindow(hParent); }
        break;
    }

    case WM_KEYDOWN:
        if (wParam == VK_ESCAPE) {
            HWND hParent = GetWindow(hWnd, GW_OWNER);
            if (d) { delete d; SetWindowLongPtrW(hWnd, GWLP_USERDATA, 0); }
            if (hParent) { EnableWindow(hParent, TRUE); SetForegroundWindow(hParent); }
            DestroyWindow(hWnd);
        }
        break;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

void ShowChannelSettingsDialog(HWND hParent) {
    static bool s_classRegistered = false;
    if (!s_classRegistered) {
        WNDCLASSW wc = {};
        wc.lpfnWndProc   = ChanSettingsWndProc;
        wc.hInstance     = GetModuleHandleW(NULL);
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        wc.hbrBackground = (HBRUSH)GetStockObject(NULL_BRUSH);
        wc.lpszClassName = L"ChanSettingsDlg";
        RegisterClassW(&wc);
        s_classRegistered = true;
    }

    // Window size: 8 rows × 30px + header(36) + buttons(70) + padding(20) = ~436 tall
    // Width: colB(432) + slider(110) + val(32) + margin(16) = ~590
    int dlgW = 596, dlgH = 450;

    // Center over parent
    RECT pr; GetWindowRect(hParent, &pr);
    int cx = pr.left + (pr.right - pr.left - dlgW) / 2;
    int cy = pr.top  + (pr.bottom - pr.top - dlgH) / 2;

    HWND hDlg = CreateWindowExW(
        WS_EX_DLGMODALFRAME | WS_EX_APPWINDOW,
        L"ChanSettingsDlg",
        g_str->csTitle,
        WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE,
        cx, cy, dlgW, dlgH,
        hParent, NULL, GetModuleHandleW(NULL), NULL);

    if (!hDlg) return;

    // Store parent ref in dialog data after WM_CREATE sets GWLP_USERDATA
    ChanDlgData* d = (ChanDlgData*)GetWindowLongPtrW(hDlg, GWLP_USERDATA);
    if (d) d->hParent = hParent;

    // Modal: disable parent, run message loop
    EnableWindow(hParent, FALSE);

    MSG msg;
    while (IsWindow(hDlg) && GetMessageW(&msg, NULL, 0, 0)) {
        if (!IsDialogMessageW(hDlg, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    EnableWindow(hParent, TRUE);
    SetForegroundWindow(hParent);
}

//=============================================================================
// ASUS AURA TEST DIALOG - Visual channel testing with live feedback
//=============================================================================

#define ID_ASUS_TEST_BASE 6000
#define ID_ASUS_CH_CHECK_BASE 6100
#define ID_ASUS_CH_TEST_BASE 6200
#define ID_ASUS_CH_PICK_BASE 6250
#define ID_ASUS_TEST_ALL 6300
#define ID_ASUS_SCAN 6301
#define ID_ASUS_RESET 6302
#define ID_ASUS_CLOSE 6303
#define ID_ASUS_FOLLOW_ALL 6304
#define ID_ASUS_CH_FOLLOW_BASE 6350

// The dialog holds only window handles and the number of channels. Every value
// the user changes goes straight into g_config.aura[i] and is saved from there,
// so closing with X, Esc or a crash cannot lose it - and the apply path reads
// exactly the same fields.
struct AsusTestDialog {
    HWND hDlg;
    HWND hStatus;
    HWND hFirmwareLabel;
    HWND hColorPreview[8];
    HWND hCheckBox[8];
    HWND hFollowBox[8];
    HWND hSliderR[8];
    HWND hSliderG[8];
    HWND hSliderB[8];
    HWND hLabelR[8];
    HWND hLabelG[8];
    HWND hLabelB[8];
    int numChannels;
};

// The colour a channel row currently shows: its override if it has one, the
// global colour otherwise. Sliders, preview and the HID write all read this, so
// they cannot disagree.
static void AsusRowColor(int ch, uint8_t& r, uint8_t& g, uint8_t& b) {
    if (ch < 0 || ch >= AURA_CONFIG_CHANNELS) { r = g = b = 0; return; }
    const ChannelConfig& c = g_config.aura[ch];
    if (c.override_active) { r = c.override_r; g = c.override_g; b = c.override_b; }
    else                   { r = g_state.red; g = g_state.green; b = g_state.blue; }
}

AsusTestDialog* g_asusTest = nullptr;

// Channel whose slider moved last. The debounce timer writes exactly this one;
// it used to be set and never read, so the timer re-sent every channel.
static int s_asusPendingChannel = -1;


// Send one dialog row to the hardware. Returns whether the write was
// acknowledged - not whether the LEDs really changed; Aura cannot be read back.
// A channel with "Aktiv" unchecked goes to 0,0,0 through ApplyCorrection.
static bool AsusApplyRow(int ch) {
    if (ch < 0 || ch >= AURA_CONFIG_CHANNELS) return false;
    uint8_t r, g, b;
    AsusRowColor(ch, r, g, b);
    return TestAsusChannel(ch, r, g, b);
}

// Pull sliders, labels and preview of one row back from g_config - used after
// something other than a slider changed what the row should show.
static void AsusSyncRowControls(int ch) {
    if (!g_asusTest || ch < 0 || ch >= g_asusTest->numChannels) return;
    uint8_t r, g, b;
    AsusRowColor(ch, r, g, b);

    SendMessage(g_asusTest->hSliderR[ch], TBM_SETPOS, TRUE, r);
    SendMessage(g_asusTest->hSliderG[ch], TBM_SETPOS, TRUE, g);
    SendMessage(g_asusTest->hSliderB[ch], TBM_SETPOS, TRUE, b);

    wchar_t v[8];
    swprintf(v, 8, L"%d", r); SetWindowTextW(g_asusTest->hLabelR[ch], v);
    swprintf(v, 8, L"%d", g); SetWindowTextW(g_asusTest->hLabelG[ch], v);
    swprintf(v, 8, L"%d", b); SetWindowTextW(g_asusTest->hLabelB[ch], v);

    InvalidateRect(g_asusTest->hColorPreview[ch], NULL, TRUE);
}

// Color preview subclass
LRESULT CALLBACK AsusColorPreviewProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    if (msg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hWnd, &ps);
        RECT rc;
        GetClientRect(hWnd, &rc);

        int index = (int)dwRefData;
        COLORREF color = RGB(128, 128, 128);
        if (g_asusTest && index < g_asusTest->numChannels) {
            uint8_t r, g, b;
            AsusRowColor(index, r, g, b);
            color = RGB(r, g, b);
        }

        HBRUSH brush = CreateSolidBrush(color);
        FillRect(hdc, &rc, brush);
        DeleteObject(brush);

        // Border
        HPEN pen = CreatePen(PS_SOLID, 1, RGB(0, 0, 0));
        SelectObject(hdc, pen);
        SelectObject(hdc, GetStockObject(NULL_BRUSH));
        Rectangle(hdc, rc.left, rc.top, rc.right, rc.bottom);
        DeleteObject(pen);

        EndPaint(hWnd, &ps);
        return 0;
    }
    else if (msg == WM_NCDESTROY) {
        RemoveWindowSubclass(hWnd, AsusColorPreviewProc, uIdSubclass);
    }
    return DefSubclassProc(hWnd, msg, wParam, lParam);
}

INT_PTR CALLBACK AsusTestDlgProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_INITDIALOG: {
        g_asusTest = new AsusTestDialog();
        memset(g_asusTest, 0, sizeof(AsusTestDialog));
        g_asusTest->hDlg = hWnd;

        // How many channels exist is hardware topology - g_asusHwConfig is the
        // right source for that. What colour they carry is user configuration
        // and comes from g_config.aura[] below.
        int numCh = g_asusHwConfig.valid ? g_asusHwConfig.numChannels : 3;
        if (numCh > 8) numCh = 8;
        if (numCh < 1) numCh = 1;
        g_asusTest->numChannels = numCh;

        // Title with firmware info
        wchar_t title[128];
        if (g_asusHwConfig.valid) {
            wchar_t fw[32];
            MultiByteToWideChar(CP_UTF8, 0, g_asusHwConfig.firmware, -1, fw, 32);
            swprintf(title, 128, L"ASUS Aura - %s (%d Kan\u00E4le)", fw, numCh);
        } else {
            wcscpy(title, L"ASUS Aura Kanalsteuerung");
        }
        CreateWindowW(L"STATIC", title,
            WS_CHILD | WS_VISIBLE | SS_CENTER,
            10, 8, 460, 20, hWnd, NULL, NULL, NULL);

        int y = 35;
        for (int i = 0; i < numCh; i++) {
            // Build channel name from hardware config
            wchar_t chName[128];
            if (g_asusHwConfig.valid && i < g_asusHwConfig.numChannels) {
                wchar_t name[64];
                MultiByteToWideChar(CP_ACP, 0, g_asusHwConfig.channels[i].name, -1, name, 64);
                swprintf(chName, 128, L"Kanal %d - %s", i, name);
            } else {
                swprintf(chName, 128, L"Kanal %d", i);
            }

            // Channel header with checkbox. The "active" flag is
            // g_config.aura[i].enabled - the same field the channel-settings
            // dialog and the apply path use. There used to be a second,
            // competing flag in g_asusHwConfig; that one is gone.
            g_asusTest->hCheckBox[i] = CreateWindowW(L"BUTTON", chName,
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                15, y, 225, 20, hWnd, (HMENU)(INT_PTR)(ID_ASUS_CH_CHECK_BASE + i), NULL, NULL);
            SendMessage(g_asusTest->hCheckBox[i], BM_SETCHECK,
                g_config.aura[i].enabled ? BST_CHECKED : BST_UNCHECKED, 0);

            // "Follows global" - checked means no override for this channel.
            g_asusTest->hFollowBox[i] = CreateWindowW(L"BUTTON", L"Folgt Global",
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                245, y, 120, 20, hWnd, (HMENU)(INT_PTR)(ID_ASUS_CH_FOLLOW_BASE + i), NULL, NULL);
            SendMessage(g_asusTest->hFollowBox[i], BM_SETCHECK,
                g_config.aura[i].override_active ? BST_UNCHECKED : BST_CHECKED, 0);

            // Color preview
            g_asusTest->hColorPreview[i] = CreateWindowW(L"STATIC", L"",
                WS_CHILD | WS_VISIBLE | SS_SUNKEN,
                420, y + 25, 50, 50, hWnd, NULL, NULL, NULL);
            SetWindowSubclass(g_asusTest->hColorPreview[i], AsusColorPreviewProc, 0, (DWORD_PTR)i);

            // Sliders start on the colour this channel currently shows: its
            // override if it has one, the global colour otherwise.
            uint8_t chR, chG, chB;
            AsusRowColor(i, chR, chG, chB);

            wchar_t valR[8], valG[8], valB[8];
            swprintf(valR, 8, L"%d", chR);
            swprintf(valG, 8, L"%d", chG);
            swprintf(valB, 8, L"%d", chB);

            // R slider row
            CreateWindowW(L"STATIC", L"R:", WS_CHILD | WS_VISIBLE,
                25, y + 25, 20, 20, hWnd, NULL, NULL, NULL);
            g_asusTest->hSliderR[i] = CreateWindowW(TRACKBAR_CLASSW, L"",
                WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS,
                50, y + 22, 300, 25, hWnd, (HMENU)(INT_PTR)(ID_ASUS_CH_TEST_BASE + i * 10 + 0), NULL, NULL);
            SendMessage(g_asusTest->hSliderR[i], TBM_SETRANGE, TRUE, MAKELPARAM(0, 255));
            SendMessage(g_asusTest->hSliderR[i], TBM_SETPOS, TRUE, chR);
                        g_asusTest->hLabelR[i] = CreateWindowW(L"STATIC", valR,
                WS_CHILD | WS_VISIBLE | SS_CENTER,
                355, y + 25, 35, 18, hWnd, NULL, NULL, NULL);

            // G slider row
            CreateWindowW(L"STATIC", L"G:", WS_CHILD | WS_VISIBLE,
                25, y + 50, 20, 20, hWnd, NULL, NULL, NULL);
            g_asusTest->hSliderG[i] = CreateWindowW(TRACKBAR_CLASSW, L"",
                WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS,
                50, y + 47, 300, 25, hWnd, (HMENU)(INT_PTR)(ID_ASUS_CH_TEST_BASE + i * 10 + 1), NULL, NULL);
            SendMessage(g_asusTest->hSliderG[i], TBM_SETRANGE, TRUE, MAKELPARAM(0, 255));
            SendMessage(g_asusTest->hSliderG[i], TBM_SETPOS, TRUE, chG);
                        g_asusTest->hLabelG[i] = CreateWindowW(L"STATIC", valG,
                WS_CHILD | WS_VISIBLE | SS_CENTER,
                355, y + 50, 35, 18, hWnd, NULL, NULL, NULL);

            // B slider row
            CreateWindowW(L"STATIC", L"B:", WS_CHILD | WS_VISIBLE,
                25, y + 75, 20, 20, hWnd, NULL, NULL, NULL);
            g_asusTest->hSliderB[i] = CreateWindowW(TRACKBAR_CLASSW, L"",
                WS_CHILD | WS_VISIBLE | TBS_HORZ | TBS_NOTICKS,
                50, y + 72, 300, 25, hWnd, (HMENU)(INT_PTR)(ID_ASUS_CH_TEST_BASE + i * 10 + 2), NULL, NULL);
            SendMessage(g_asusTest->hSliderB[i], TBM_SETRANGE, TRUE, MAKELPARAM(0, 255));
                        SendMessage(g_asusTest->hSliderB[i], TBM_SETPOS, TRUE, chB);
            g_asusTest->hLabelB[i] = CreateWindowW(L"STATIC", valB,
                WS_CHILD | WS_VISIBLE | SS_CENTER,
                355, y + 75, 35, 18, hWnd, NULL, NULL, NULL);

            y += 105;
        }

        // Action buttons
        int btnY = y + 10;
        CreateWindowW(L"BUTTON", L"Alle anwenden",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            15, btnY, 110, 28, hWnd, (HMENU)ID_ASUS_TEST_ALL, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Alle aus",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            135, btnY, 80, 28, hWnd, (HMENU)ID_ASUS_RESET, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Alle folgen Global",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            225, btnY, 150, 28, hWnd, (HMENU)ID_ASUS_FOLLOW_ALL, NULL, NULL);

        CreateWindowW(L"BUTTON", L"Schliessen",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            390, btnY, 80, 28, hWnd, (HMENU)ID_ASUS_CLOSE, NULL, NULL);

        // Status bar
        g_asusTest->hStatus = CreateWindowW(L"STATIC",
            L"Slider bewegen um Farben live anzupassen",
            WS_CHILD | WS_VISIBLE | SS_LEFT,
            15, btnY + 35, 450, 20, hWnd, NULL, NULL, NULL);

        return TRUE;
    }

    case WM_HSCROLL: {
        HWND hSlider = (HWND)lParam;
        if (!g_asusTest) break;

        const uint8_t pos = (uint8_t)SendMessage(hSlider, TBM_GETPOS, 0, 0);

        // Find which channel and color component this slider belongs to
        for (int ch = 0; ch < g_asusTest->numChannels; ch++) {
            bool updated = false;
            wchar_t val[8];

            if (hSlider == g_asusTest->hSliderR[ch]) {
                g_config.aura[ch].override_r = pos;
                swprintf(val, 8, L"%d", pos);
                SetWindowTextW(g_asusTest->hLabelR[ch], val);
                updated = true;
            }
            else if (hSlider == g_asusTest->hSliderG[ch]) {
                g_config.aura[ch].override_g = pos;
                swprintf(val, 8, L"%d", pos);
                SetWindowTextW(g_asusTest->hLabelG[ch], val);
                updated = true;
            }
            else if (hSlider == g_asusTest->hSliderB[ch]) {
                g_config.aura[ch].override_b = pos;
                swprintf(val, 8, L"%d", pos);
                SetWindowTextW(g_asusTest->hLabelB[ch], val);
                updated = true;
            }

            if (updated) {
                // Moving a slider is what makes a channel stop following the
                // global colour. The precedence is established here, not on
                // close - so it survives X, Esc and a crash alike.
                if (!g_config.aura[ch].override_active) {
                    // The other two components still hold whatever the row was
                    // showing; take them over so the channel does not jump.
                    uint8_t curR, curG, curB;
                    AsusRowColor(ch, curR, curG, curB);
                    if (hSlider != g_asusTest->hSliderR[ch]) g_config.aura[ch].override_r = curR;
                    if (hSlider != g_asusTest->hSliderG[ch]) g_config.aura[ch].override_g = curG;
                    if (hSlider != g_asusTest->hSliderB[ch]) g_config.aura[ch].override_b = curB;
                    g_config.aura[ch].override_active = true;
                    SendMessage(g_asusTest->hFollowBox[ch], BM_SETCHECK, BST_UNCHECKED, 0);
                }

                InvalidateRect(g_asusTest->hColorPreview[ch], NULL, TRUE);

                // Live apply with debouncing (150ms delay)
                s_asusPendingChannel = ch;
                KillTimer(hWnd, ID_TIMER_DEBOUNCE);
                SetTimer(hWnd, ID_TIMER_DEBOUNCE, 150, NULL);

                wchar_t buf[80];
                swprintf(buf, 80, L"Kanal %d: RGB(%d, %d, %d) - eigene Farbe", ch,
                        g_config.aura[ch].override_r, g_config.aura[ch].override_g,
                        g_config.aura[ch].override_b);
                SetWindowTextW(g_asusTest->hStatus, buf);
                break;
            }
        }
        break;
    }

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        if (!g_asusTest) break;   // WM_COMMAND can arrive before WM_INITDIALOG

        // "Aktiv" per channel -> g_config.aura[i].enabled
        for (int i = 0; i < g_asusTest->numChannels; i++) {
            if (id == ID_ASUS_CH_CHECK_BASE + i) {
                g_config.aura[i].enabled =
                    (SendMessage(g_asusTest->hCheckBox[i], BM_GETCHECK, 0, 0) == BST_CHECKED);
                AsusApplyRow(i);
                SaveSettings();
                return TRUE;
            }
        }

        // "Folgt Global" per channel -> drop the override, back to global
        for (int i = 0; i < g_asusTest->numChannels; i++) {
            if (id == ID_ASUS_CH_FOLLOW_BASE + i) {
                bool follows = (SendMessage(g_asusTest->hFollowBox[i], BM_GETCHECK, 0, 0) == BST_CHECKED);
                g_config.aura[i].override_active = !follows;
                if (follows) AsusSyncRowControls(i);   // sliders back to the global colour
                AsusApplyRow(i);
                SaveSettings();
                wchar_t buf[80];
                swprintf(buf, 80, follows ? L"Kanal %d folgt wieder der Globalfarbe"
                                          : L"Kanal %d beh\u00E4lt seine eigene Farbe", i);
                SetWindowTextW(g_asusTest->hStatus, buf);
                return TRUE;
            }
        }

        if (id == ID_ASUS_TEST_ALL) {
            int sent = 0;
            for (int i = 0; i < g_asusTest->numChannels; i++) {
                if (AsusApplyRow(i)) sent++;
            }
            SaveSettings();
            // No GET command for Aura -> "sent", never "applied". CLAUDE.md rule 1.
            wchar_t buf[128];
            swprintf(buf, 128, L"%d/%d Kan\u00E4le geschrieben (ohne Read-back - nicht verifiziert)",
                     sent, g_asusTest->numChannels);
            SetWindowTextW(g_asusTest->hStatus, buf);
        }
        else if (id == ID_ASUS_RESET) {
            // Persistent now: this used to write transient black that the next
            // apply undid.
            for (int i = 0; i < g_asusTest->numChannels; i++) {
                g_config.aura[i].enabled = false;
                SendMessage(g_asusTest->hCheckBox[i], BM_SETCHECK, BST_UNCHECKED, 0);
                AsusApplyRow(i);
            }
            SaveSettings();
            SetWindowTextW(g_asusTest->hStatus, L"Alle Kanaele deaktiviert und gespeichert");
        }
        else if (id == ID_ASUS_FOLLOW_ALL) {
            for (int i = 0; i < g_asusTest->numChannels; i++) {
                g_config.aura[i].override_active = false;
                SendMessage(g_asusTest->hFollowBox[i], BM_SETCHECK, BST_CHECKED, 0);
                AsusSyncRowControls(i);
            }
            SaveSettings();
            RequestApplyColors(true);
            SetWindowTextW(g_asusTest->hStatus, L"Alle Kanaele folgen wieder der Globalfarbe");
        }
        else if (id == ID_ASUS_CLOSE) {
            // asus_hw_config.bin stays a pure hardware cache (firmware, 0xB0
            // table, derived topology). Channel colours live in config.json.
            SaveSettings();
            EndDialog(hWnd, IDOK);
        }
        break;
    }

    case WM_TIMER:
        if (wParam == ID_TIMER_DEBOUNCE) {
            KillTimer(hWnd, ID_TIMER_DEBOUNCE);
            int ch = s_asusPendingChannel;
            s_asusPendingChannel = -1;
            if (g_asusTest && ch >= 0 && ch < g_asusTest->numChannels) {
                AsusApplyRow(ch);
                SaveSettings();   // survives X, Esc and a crash
            }
        }
        break;

    case WM_CLOSE:
        // Same as "Schliessen": the hardware was written long ago, so closing
        // must not be the one path that loses the setting.
        SaveSettings();
        EndDialog(hWnd, IDCANCEL);
        break;

    case WM_DESTROY:
        if (g_asusTest) { delete g_asusTest; g_asusTest = nullptr; }
        break;
    }
    return FALSE;
}

//=============================================================================
// ENERGIEMANAGER-DIALOG (Phase 5)
//
// Alle Optionen an EINER Stelle - so lautete der Auftrag. Die Umschaltarten
// sind deshalb Kaestchen und keine Alternativen; angehakt ist zu Beginn nur
// "manuell", damit sich ohne Zutun nichts am System aendert.
//
// Was dieser Dialog NICHT tut: von sich aus etwas abschalten. Die Liste zeigt
// Vorschlaege mit Ampel; angehakt wird von Hand, geschaltet erst auf
// "Anwenden", und jede Aenderung steht danach im Journal, aus dem
// "Alles zuruecknehmen" sie wieder holt.
//=============================================================================

struct PowerMgrDialog {
    HWND hDlg          = NULL;
    HWND hList         = NULL;
    HWND hStatus       = NULL;
    HWND hProfile[3]   = {NULL, NULL, NULL};
    HWND hSwitch[4]    = {NULL, NULL, NULL, NULL};
    HWND hLightsOff    = NULL;
    std::vector<powermgr::DeviceEntry> devs;
    std::vector<int> shown;      // Indizes in devs, in Reihenfolge der Liste
};
static PowerMgrDialog* g_pwrDlg = nullptr;

// EcoQoS fuer den eigenen Prozess - an das Profil gebunden, nicht dauerhaft an.
//
// PROCESS_POWER_THROTTLING_EXECUTION_SPEED laesst Windows den Prozess auf
// effizienten Kernen und niedrigerer Taktrate fahren. Das ist genau richtig fuer
// eine Anwendung, die im Tray sitzt und alle paar Minuten ein paar HID-Pakete
// schickt - aber es ist eben auch spuerbar, wenn jemand gerade einen Regler
// zieht. Die Zusage lautete "die Bedienung bleibt unveraendert", deshalb wird
// hier NICHT dauerhaft gedrosselt, sondern nur im Profil "Energiesparen", und
// die uebrigen Profile heben es ausdruecklich wieder auf.
//
// Der eigentliche Gewinn liegt ohnehin woanders: mit dem Wegfall des
// Sekundentakts aus Phase 3 laeuft im Leerlauf gar kein Zeitgeber und kein
// Thread mehr. EcoQoS ist die Zugabe, nicht die Hauptsache.
// SetProcessInformation wird zur Laufzeit geholt statt gelinkt: die Funktion
// gibt es erst ab Windows 8, die Drosselklasse ProcessPowerThrottling erst ab
// Windows 10 1809. Statisch gebunden liefe die App auf aelteren Systemen gar
// nicht mehr an - fuer eine Zugabe ein schlechter Tausch. Fehlt sie, wird das
// protokolliert und sonst nichts getan.
static void ApplyProcessQoS(int profile) {
    typedef BOOL (WINAPI *SetProcInfoFn)(HANDLE, PROCESS_INFORMATION_CLASS, LPVOID, DWORD);

    static SetProcInfoFn s_fn     = nullptr;
    static bool          s_looked = false;
    if (!s_looked) {
        s_looked = true;
        HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
        if (k32) s_fn = (SetProcInfoFn)GetProcAddress(k32, "SetProcessInformation");
        if (!s_fn) LogDebug("[power] SetProcessInformation nicht vorhanden - EcoQoS entfaellt");
    }
    if (!s_fn) return;

    PROCESS_POWER_THROTTLING_STATE pt = {};
    pt.Version     = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    pt.ControlMask = PROCESS_POWER_THROTTLING_EXECUTION_SPEED;
    pt.StateMask   = (profile == 2) ? PROCESS_POWER_THROTTLING_EXECUTION_SPEED : 0;

    const BOOL ok = s_fn(GetCurrentProcess(), ProcessPowerThrottling, &pt, sizeof(pt));
    char dbg[128];
    snprintf(dbg, sizeof(dbg), "[power] EcoQoS %s: %s",
             (profile == 2) ? "an" : "aus", ok ? "gesetzt" : "abgelehnt");
    LogDebug(dbg);
}

static bool PwrIsOptedIn(const std::wstring& instanceId) {
    const std::string id = powermgr::W2U8(instanceId);
    for (size_t i = 0; i < g_config.powerDeviceOptIn.size(); ++i)
        if (g_config.powerDeviceOptIn[i] == id) return true;
    return false;
}

static void PwrSetOptIn(const std::wstring& instanceId, bool on) {
    const std::string id = powermgr::W2U8(instanceId);
    for (size_t i = 0; i < g_config.powerDeviceOptIn.size(); ++i) {
        if (g_config.powerDeviceOptIn[i] == id) {
            if (!on) g_config.powerDeviceOptIn.erase(g_config.powerDeviceOptIn.begin() + i);
            return;
        }
    }
    if (on) g_config.powerDeviceOptIn.push_back(id);
}

static void PwrFillList(PowerMgrDialog* d) {
    SendMessage(d->hList, LB_RESETCONTENT, 0, 0);
    d->shown.clear();

    for (size_t i = 0; i < d->devs.size(); ++i) {
        const powermgr::DeviceEntry& e = d->devs[i];
        // Gesperrte Geraete werden gar nicht erst angeboten. Sie in der Liste
        // zu zeigen und den Haken zu verweigern waere eine Einladung, es doch
        // zu versuchen.
        if (e.safety == powermgr::SAFE_BLOCKED) continue;

        wchar_t line[320];
        swprintf(line, 320, L"%s %-9s [%s] %s",
                 PwrIsOptedIn(e.instanceId) ? L"[x]" : L"[ ]",
                 powermgr::SafetyName(e.safety),
                 (e.powerState == 1) ? L"D0" : L"D3",
                 e.description.c_str());
        SendMessageW(d->hList, LB_ADDSTRING, 0, (LPARAM)line);
        d->shown.push_back((int)i);
    }

    if (d->shown.empty())
        SendMessageW(d->hList, LB_ADDSTRING, 0,
                     (LPARAM)L"(kein Geraet ist zum Abschalten freigegeben)");
}

INT_PTR CALLBACK PowerMgrDlgProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_INITDIALOG: {
        g_pwrDlg = new PowerMgrDialog();
        g_pwrDlg->hDlg = hWnd;
        SetWindowTextW(hWnd, L"Energiemanager");

        powermgr::SystemInfo sys;
        const bool sysOk = powermgr::QuerySystemInfo(sys);

        wchar_t lage[256];
        if (sysOk) {
            swprintf(lage, 256,
                     L"Systemlage:  Standby S3 %s  |  Ruhezustand %s  |  Modern Standby %s",
                     sys.s3 ? L"ja" : L"nein",
                     sys.hiberFilePresent ? L"eingerichtet" : L"nicht eingerichtet",
                     sys.aoac ? L"ja" : L"nein");
        } else {
            // Keine Quelle -> UNBEKANNT, nicht "kann nichts".
            wcscpy_s(lage, 256, L"Systemlage: UNBEKANNT (CallNtPowerInformation lieferte nichts)");
        }
        CreateWindowW(L"STATIC", lage, WS_CHILD | WS_VISIBLE, 12, 10, 620, 18, hWnd, NULL, NULL, NULL);

        CreateWindowW(L"STATIC", L"Profil:", WS_CHILD | WS_VISIBLE, 12, 38, 50, 18, hWnd, NULL, NULL, NULL);
        const wchar_t* profNames[3] = { L"Leistung", L"Ausgeglichen", L"Energiesparen" };
        for (int i = 0; i < 3; i++) {
            g_pwrDlg->hProfile[i] = CreateWindowW(L"BUTTON", profNames[i],
                WS_CHILD | WS_VISIBLE | BS_AUTORADIOBUTTON | (i == 0 ? WS_GROUP : 0),
                65 + i * 110, 37, 105, 20, hWnd,
                (HMENU)(INT_PTR)(ID_PWR_PROFILE_BASE + i), NULL, NULL);
            SendMessage(g_pwrDlg->hProfile[i], BM_SETCHECK,
                        (g_config.powerProfile == i) ? BST_CHECKED : BST_UNCHECKED, 0);
        }

        CreateWindowW(L"STATIC", L"Umschalten:", WS_CHILD | WS_VISIBLE, 12, 66, 75, 18, hWnd, NULL, NULL, NULL);
        struct { int id; const wchar_t* text; bool on; } sw[4] = {
            { ID_PWR_SW_MANUAL,  L"manuell",                    g_config.switchManual    },
            { ID_PWR_SW_STANDBY, L"automatisch beim Standby",   g_config.switchOnStandby },
            { ID_PWR_SW_ACDC,    L"automatisch nach Netz/Akku", g_config.switchOnAcDc    },
            { ID_PWR_SW_IDLE,    L"automatisch nach Leerlauf",  g_config.switchOnIdle    }
        };
        for (int i = 0; i < 4; i++) {
            g_pwrDlg->hSwitch[i] = CreateWindowW(L"BUTTON", sw[i].text,
                WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                90, 64 + i * 20, 220, 18, hWnd, (HMENU)(INT_PTR)sw[i].id, NULL, NULL);
            SendMessage(g_pwrDlg->hSwitch[i], BM_SETCHECK,
                        sw[i].on ? BST_CHECKED : BST_UNCHECKED, 0);
        }

        g_pwrDlg->hLightsOff = CreateWindowW(L"BUTTON", L"Beleuchtung im Energiesparmodus ausschalten",
            WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
            330, 64, 300, 18, hWnd, (HMENU)ID_PWR_LIGHTS_OFF, NULL, NULL);
        SendMessage(g_pwrDlg->hLightsOff, BM_SETCHECK,
                    g_config.lightsOffInPowerSave ? BST_CHECKED : BST_UNCHECKED, 0);

        CreateWindowW(L"STATIC",
            L"Geraete (Klick schaltet den Haken um). Gesperrte werden nicht angeboten.",
            WS_CHILD | WS_VISIBLE, 12, 150, 620, 18, hWnd, NULL, NULL, NULL);

        g_pwrDlg->hList = CreateWindowW(L"LISTBOX", L"",
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_BORDER | LBS_NOTIFY,
            12, 170, 620, 160, hWnd, (HMENU)ID_PWR_LIST, NULL, NULL);

        std::string invErr;
        if (!powermgr::Inventory(g_pwrDlg->devs, invErr))
            g_pwrDlg->devs.clear();
        PwrFillList(g_pwrDlg);

        CreateWindowW(L"BUTTON", L"Anwenden", WS_CHILD | WS_VISIBLE,
            12, 340, 100, 26, hWnd, (HMENU)ID_PWR_APPLY, NULL, NULL);
        CreateWindowW(L"BUTTON", L"Alles zuruecknehmen", WS_CHILD | WS_VISIBLE,
            122, 340, 160, 26, hWnd, (HMENU)ID_PWR_RESTORE_ALL, NULL, NULL);
        CreateWindowW(L"BUTTON", L"Bericht speichern", WS_CHILD | WS_VISIBLE,
            292, 340, 140, 26, hWnd, (HMENU)ID_PWR_REPORT, NULL, NULL);
        CreateWindowW(L"BUTTON", L"Schliessen", WS_CHILD | WS_VISIBLE,
            552, 340, 80, 26, hWnd, (HMENU)ID_PWR_CLOSE, NULL, NULL);

        g_pwrDlg->hStatus = CreateWindowW(L"STATIC", L"", WS_CHILD | WS_VISIBLE,
            12, 372, 620, 36, hWnd, NULL, NULL, NULL);

        // Steht noch etwas aus einer frueheren Sitzung offen, wird das SOFORT
        // gesagt. Ein deaktiviertes Geraet, von dem niemand mehr weiss, wer es
        // abgeschaltet hat, ist der schlimmste Zustand dieses Werkzeugs.
        {
            std::vector<powermgr::JournalEntry> jr;
            powermgr::JournalLoad(jr);
            if (!jr.empty()) {
                wchar_t buf[256];
                swprintf(buf, 256,
                         L"%u Geraet(e) sind noch aus einer frueheren Sitzung deaktiviert. "
                         L"\"Alles zuruecknehmen\" stellt sie wieder her.",
                         (unsigned)jr.size());
                SetWindowTextW(g_pwrDlg->hStatus, buf);
            } else if (!IsUserAnAdmin()) {
                SetWindowTextW(g_pwrDlg->hStatus,
                    L"Ohne Adminrechte laesst sich kein Geraet schalten - "
                    L"die Liste zeigt trotzdem den gemessenen Stand.");
            }
        }
        return TRUE;
    }

    case WM_COMMAND: {
        if (!g_pwrDlg) break;
        const int id   = LOWORD(wParam);
        const int code = HIWORD(wParam);

        if (id >= ID_PWR_PROFILE_BASE && id <= ID_PWR_PROFILE_BASE + 2) {
            g_config.powerProfile = id - ID_PWR_PROFILE_BASE;
            ApplyProcessQoS(g_config.powerProfile);
            SaveSettings();
            SetWindowTextW(g_pwrDlg->hStatus,
                (g_config.powerProfile == 2)
                  ? L"Profil Energiesparen: die App selbst laeuft jetzt gedrosselt (EcoQoS)."
                  : L"Profil gewechselt. Die App selbst laeuft ungedrosselt.");
            return TRUE;
        }
        if (id == ID_PWR_SW_MANUAL || id == ID_PWR_SW_STANDBY ||
            id == ID_PWR_SW_ACDC   || id == ID_PWR_SW_IDLE    ||
            id == ID_PWR_LIGHTS_OFF) {
            g_config.switchManual        = SendMessage(g_pwrDlg->hSwitch[0], BM_GETCHECK, 0, 0) == BST_CHECKED;
            g_config.switchOnStandby     = SendMessage(g_pwrDlg->hSwitch[1], BM_GETCHECK, 0, 0) == BST_CHECKED;
            g_config.switchOnAcDc        = SendMessage(g_pwrDlg->hSwitch[2], BM_GETCHECK, 0, 0) == BST_CHECKED;
            g_config.switchOnIdle        = SendMessage(g_pwrDlg->hSwitch[3], BM_GETCHECK, 0, 0) == BST_CHECKED;
            g_config.lightsOffInPowerSave= SendMessage(g_pwrDlg->hLightsOff, BM_GETCHECK, 0, 0) == BST_CHECKED;
            SaveSettings();
            return TRUE;
        }

        if (id == ID_PWR_LIST && code == LBN_DBLCLK) {
            const int sel = (int)SendMessage(g_pwrDlg->hList, LB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < (int)g_pwrDlg->shown.size()) {
                const powermgr::DeviceEntry& e = g_pwrDlg->devs[g_pwrDlg->shown[sel]];
                PwrSetOptIn(e.instanceId, !PwrIsOptedIn(e.instanceId));
                SaveSettings();
                PwrFillList(g_pwrDlg);
                SendMessage(g_pwrDlg->hList, LB_SETCURSEL, sel, 0);
            }
            return TRUE;
        }

        if (id == ID_PWR_APPLY) {
            if (!IsUserAnAdmin()) {
                SetWindowTextW(g_pwrDlg->hStatus,
                    L"Abgebrochen: Geraete schalten braucht Adminrechte. Es wurde nichts geaendert.");
                return TRUE;
            }
            int ok = 0, reboot = 0, bad = 0;
            std::wstring lastDetail;
            for (size_t k = 0; k < g_pwrDlg->shown.size(); ++k) {
                const powermgr::DeviceEntry& e = g_pwrDlg->devs[g_pwrDlg->shown[k]];
                if (!PwrIsOptedIn(e.instanceId)) continue;
                std::wstring detail;
                const powermgr::SwitchResult r =
                    powermgr::DisableAndRecord(e.instanceId, e.description, detail);
                if (r == powermgr::SW_OK)                 ok++;
                else if (r == powermgr::SW_NEEDS_REBOOT)  reboot++;
                else { bad++; lastDetail = detail; }
            }
            wchar_t buf[320];
            swprintf(buf, 320,
                     L"%d verifiziert deaktiviert, %d erst nach Neustart, %d fehlgeschlagen%s%s",
                     ok, reboot, bad,
                     bad ? L" - " : L"", bad ? lastDetail.c_str() : L"");
            SetWindowTextW(g_pwrDlg->hStatus, buf);

            std::string ie;
            powermgr::Inventory(g_pwrDlg->devs, ie);
            PwrFillList(g_pwrDlg);
            return TRUE;
        }

        if (id == ID_PWR_RESTORE_ALL) {
            std::vector<std::wstring> failed;
            const int n = powermgr::RestoreAll(failed);
            wchar_t buf[320];
            if (failed.empty())
                swprintf(buf, 320, L"%d Geraet(e) wiederhergestellt. Das Journal ist leer.", n);
            else
                swprintf(buf, 320, L"%d wiederhergestellt, %u NICHT: %s",
                         n, (unsigned)failed.size(), failed[0].c_str());
            SetWindowTextW(g_pwrDlg->hStatus, buf);

            std::string ie;
            powermgr::Inventory(g_pwrDlg->devs, ie);
            PwrFillList(g_pwrDlg);
            return TRUE;
        }

        if (id == ID_PWR_REPORT) {
            std::wstring dir = GetAppDataPath() + L"\\docs";
            SHCreateDirectoryExW(NULL, dir.c_str(), NULL);
            const std::wstring path = dir + L"\\power_inventory.txt";
            FILE* fp = _wfopen(path.c_str(), L"w");
            if (fp) {
                powermgr::SystemInfo sys;
                powermgr::QuerySystemInfo(sys);
                powermgr::WriteReport(fp, sys, g_pwrDlg->devs,
                                      (unsigned)(GetTickCount64() / 1000ULL));
                fclose(fp);
                SetWindowTextW(g_pwrDlg->hStatus, path.c_str());
            }
            return TRUE;
        }

        if (id == ID_PWR_CLOSE || id == IDCANCEL) {
            EndDialog(hWnd, 0);
            return TRUE;
        }
        break;
    }

    case WM_DESTROY:
        if (g_pwrDlg) { delete g_pwrDlg; g_pwrDlg = nullptr; }
        break;

    case WM_CLOSE:
        EndDialog(hWnd, 0);
        return TRUE;
    }
    return FALSE;
}

void ShowPowerMgrDialog(HWND hWnd) {
    BYTE dlgTemplate[512] = {0};
    DLGTEMPLATE* pDlg = (DLGTEMPLATE*)dlgTemplate;
    pDlg->style = DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    pDlg->cx = 430;
    pDlg->cy = 270;
    DialogBoxIndirectW(GetModuleHandle(NULL), pDlg, hWnd, PowerMgrDlgProc);
}

void ShowAsusTestDialog(HWND hWnd) {
    // Calculate dialog size based on number of channels
    int numCh = g_asusHwConfig.valid ? g_asusHwConfig.numChannels : 3;
    if (numCh > 8) numCh = 8;
    if (numCh < 1) numCh = 1;
    int dlgHeight = 35 + numCh * 105 + 80;

    // Create dialog template in memory
    BYTE dlgTemplate[512] = {0};
    DLGTEMPLATE* pDlg = (DLGTEMPLATE*)dlgTemplate;
    pDlg->style = DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    pDlg->cx = 260; pDlg->cy = (short)(dlgHeight * 8 / 13);
    DialogBoxIndirectW(GetModuleHandle(NULL), pDlg, hWnd, AsusTestDlgProc);
}

//=============================================================================
// PER-KEY LIGHTING - visual layout editor
//
// A custom-drawn grid instead of ~120 button controls: one child window paints
// every key from the model in WM_PAINT and resolves clicks with a hit test.
// 120 HWNDs would each need their own subclass, their own colour, their own
// focus handling and would repaint one at a time; the grid is one surface.
//
// What the grid shows is the key MATRIX as the device reports it (column,
// row) - not the physical geometry of the keycaps. That is deliberate: the
// matrix is what the remap table at 0xC0 actually contains, and the physical
// shape of a GK650 keycap is not in the config memory anywhere. Drawing a
// pretty keyboard picture would mean inventing the part that is not measured,
// and the write path addresses matrix slots regardless.
//
// The honesty rule this dialog is built around: it may state that N triples
// were written and read back identically, because it verifies that. It may NOT
// state that the keyboard now shows those colours - which mode byte makes the
// firmware render the table is unmeasured (docs section 5 item 5), and the
// status line says so instead of implying success.
//=============================================================================

#define ID_KEY_GRID       6400
#define ID_KEY_PICK       6401
#define ID_KEY_APPLY      6402
#define ID_KEY_SELECT_ALL 6403
#define ID_KEY_SELECT_NONE 6404
#define ID_KEY_RELOAD     6405
#define ID_KEY_CLOSE      6406
#define ID_KEY_MODE       6407
#define ID_KEY_STATUS     6408
#define ID_KEY_PREVIEW    6409

// One key unit in pixels, plus the inset that turns touching unit rectangles
// into separate-looking keycaps.
static const int KEYUNIT_PX  = 40;
static const int KEYCAP_GAP  = 3;
static const int KEYGRID_PAD = 8;

struct KeyLayoutDialog {
    HWND hDlg      = nullptr;
    HWND hGrid     = nullptr;
    HWND hStatus   = nullptr;
    HWND hPreview  = nullptr;
    HWND hModeCombo = nullptr;

    std::vector<kblayout::Key>    keys;
    std::vector<kblayout::KeyBox> boxes;    // parallel to keys, in key units
    std::vector<char>             selected; // parallel to keys; char, not bool,
                                            // so &selected[i] stays addressable

    // Rubber-band state
    bool  dragging   = false;
    bool  additive   = false;   // Ctrl was held when the drag started
    POINT dragStart  = {0, 0};
    POINT dragNow    = {0, 0};

    // Colour the picker last produced; applied to the selection.
    uint8_t r = 255, g = 255, b = 255;

    bool    layoutFromDevice  = false;
    bool    profileColorRead  = false;   // the live colour could be read
    uint8_t profileMode       = 0;       // what the profile block's mode byte holds

    HFONT font = nullptr;   // owned; released in WM_DESTROY
};

static KeyLayoutDialog* g_keyDlg = nullptr;

// The five bytes that are candidates for "renders the per-key table": every
// mode byte the 2026-08-17 keyboard sweep stored without animating anything.
// A mode that animates cannot be the one that shows a static per-key pattern,
// so these are the ones worth asking about - and until --ask=perkey has named
// one, the list is a list of candidates and nothing more.
static const uint8_t KEY_CUSTOM_MODE_CANDIDATES[] = { 0x00, 0x04, 0x09, 0x13, 0x14 };
static const int KEY_CUSTOM_MODE_COUNT =
    (int)(sizeof(KEY_CUSTOM_MODE_CANDIDATES) / sizeof(KEY_CUSTOM_MODE_CANDIDATES[0]));

// Unit box -> pixel keycap. The gap is taken out of the box rather than added
// between boxes, so a 2-unit key stays exactly twice as wide as a 1-unit one
// and the rows keep lining up.
static RECT KeyCapRect(const kblayout::KeyBox& b) {
    RECT r;
    r.left   = KEYGRID_PAD + (int)(b.x * KEYUNIT_PX) + KEYCAP_GAP;
    r.top    = KEYGRID_PAD + (int)(b.y * KEYUNIT_PX) + KEYCAP_GAP;
    r.right  = KEYGRID_PAD + (int)((b.x + b.w) * KEYUNIT_PX) - KEYCAP_GAP;
    r.bottom = KEYGRID_PAD + (int)((b.y + b.h) * KEYUNIT_PX) - KEYCAP_GAP;
    return r;
}

static int KeyGridWidth()  { return KEYGRID_PAD * 2 + (int)(kblayout::BOARD_WIDTH  * KEYUNIT_PX); }
static int KeyGridHeight() { return KEYGRID_PAD * 2 + (int)(kblayout::BOARD_HEIGHT * KEYUNIT_PX); }

static int KeyHitTest(int x, int y) {
    if (!g_keyDlg) return -1;
    for (size_t i = 0; i < g_keyDlg->boxes.size(); i++) {
        const RECT c = KeyCapRect(g_keyDlg->boxes[i]);
        if (x >= c.left && x < c.right && y >= c.top && y < c.bottom) return (int)i;
    }
    return -1;
}

static int KeySelectionCount() {
    if (!g_keyDlg) return 0;
    int n = 0;
    for (char s : g_keyDlg->selected) if (s) n++;
    return n;
}

static void KeySetStatus(const wchar_t* text) {
    if (g_keyDlg && g_keyDlg->hStatus) SetWindowTextW(g_keyDlg->hStatus, text);
}

// Reads the layout from the device, seeds every key with the colour the
// keyboard is actually showing, then overlays the colours the user last saved.
//
// The order is the whole point:
//   1. matrix + labels from the device - hardware facts, never from a stale
//      config file;
//   2. the profile's live colour (profile_base+0x06..0x08, section 3 [HIGH]) as
//      the starting point, because that IS what the board displays right now;
//   3. the user's own per-key choices on top, because those are settings and
//      have to survive a restart.
static void KeyReloadLayout() {
    if (!g_keyDlg) return;

    std::lock_guard<std::mutex> ioLock(g_geraete.io);
    hid_init();
    // The editor does not paint the 0x2C0 bytes, so it does not read them.
    std::vector<kblayout::Key> keys = ReadKeyLayoutStandalone(nullptr, nullptr, false);

    // The 18-byte keyboard block: [mode, bright, speed, dir, rand, R, G, B, ...]
    // starting at profile_base+0x01, so R/G/B are indices 5..7.
    uint8_t  kbBlock[18] = {0};
    uint8_t  prof = 0;
    uint16_t off  = 0;
    const bool haveProfile = ReadEVisionKeyboardPayload(kbBlock, &prof, &off);
    hid_exit();

    g_keyDlg->layoutFromDevice = !keys.empty();
    g_keyDlg->profileColorRead = haveProfile;
    g_keyDlg->profileMode      = haveProfile ? kbBlock[0] : (uint8_t)0;

    if (keys.empty()) {
        // No fallback board. A layout nobody read is not a layout, and offering
        // 126 clickable caps for a keyboard that did not answer would invite
        // writes to slots whose existence is unconfirmed.
        g_keyDlg->keys.clear();
        g_keyDlg->boxes.clear();
        g_keyDlg->selected.clear();
        KeySetStatus(L"Tastatur nicht erreichbar - kein Layout gelesen. "
                     L"Es wird nichts angezeigt und nichts geschrieben.");
    } else {
        // Live colour first, saved per-key choices second.
        if (haveProfile) {
            kblayout::SeedKeyColors(keys, kbBlock[5], kbBlock[6], kbBlock[7]);
            // Keep the picker on the same colour, so the first click does not
            // jump the board to something the user never chose.
            g_keyDlg->r = kbBlock[5];
            g_keyDlg->g = kbBlock[6];
            g_keyDlg->b = kbBlock[7];
            if (g_keyDlg->hPreview) InvalidateRect(g_keyDlg->hPreview, NULL, TRUE);
        }
        ZonesToKeyLayout(g_config.keyboardZones, keys);

        g_keyDlg->keys  = keys;
        g_keyDlg->boxes = kblayout::ComputeKeyBoxes(keys);
        g_keyDlg->selected.assign(keys.size(), 0);

        wchar_t msg[420];
        if (!haveProfile) {
            swprintf(msg, 420,
                     L"%d Tasten vom Ger\u00E4t gelesen. Die aktuelle Profilfarbe war nicht "
                     L"lesbar - die Tasten zeigen deshalb keine Farbe an.",
                     (int)keys.size());
        } else if (kbBlock[0] == (uint8_t)KB_MODE_STATIC) {
            swprintf(msg, 420,
                     L"%d Tasten. Aktuelle Profilfarbe %02X%02X%02X (P%d, Modus 0x%02X = "
                     L"statisch) - das zeigt die Tastatur gerade. Taste anklicken oder "
                     L"doppelklicken zum \u00C4ndern.",
                     (int)keys.size(), kbBlock[5], kbBlock[6], kbBlock[7],
                     (int)prof, (unsigned)kbBlock[0]);
        } else {
            // Not static: the board is running an effect, so what it shows is
            // not this one colour. Saying "das zeigt die Tastatur gerade" here
            // would be wrong, so it does not say it.
            swprintf(msg, 420,
                     L"%d Tasten. Profilfarbe %02X%02X%02X (P%d), aber Modus 0x%02X ist nicht "
                     L"statisch - die Tastatur l\u00E4uft gerade auf einem Effekt, die "
                     L"gezeigten Farben sind die Grundfarbe des Profils.",
                     (int)keys.size(), kbBlock[5], kbBlock[6], kbBlock[7],
                     (int)prof, (unsigned)kbBlock[0]);
        }
        KeySetStatus(msg);
    }
    if (g_keyDlg->hGrid) InvalidateRect(g_keyDlg->hGrid, NULL, TRUE);
}

static void KeyPaintGrid(HWND hWnd) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hWnd, &ps);
    RECT client;
    GetClientRect(hWnd, &client);

    // Double buffered: 126 cells drawn straight onto the DC flicker visibly on
    // every selection change.
    HDC     mem = CreateCompatibleDC(hdc);
    HBITMAP bmp = CreateCompatibleBitmap(hdc, client.right, client.bottom);
    HBITMAP old = (HBITMAP)SelectObject(mem, bmp);

    HBRUSH bg = CreateSolidBrush(g_currentTheme->groupBodyBg);
    FillRect(mem, &client, bg);
    DeleteObject(bg);

    HFONT font = CreateFontW(-11, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                             OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                             CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    HFONT oldFont = (HFONT)SelectObject(mem, font);
    SetBkMode(mem, TRANSPARENT);

    if (g_keyDlg) {
        for (size_t i = 0; i < g_keyDlg->keys.size() && i < g_keyDlg->boxes.size(); i++) {
            const kblayout::Key& k = g_keyDlg->keys[i];
            RECT c = KeyCapRect(g_keyDlg->boxes[i]);

            // A key whose colour was never read is drawn as "unknown", not as
            // black: black is a colour someone might have chosen, and claiming
            // it for a byte nobody read would be the same lie as a status line
            // reporting an unverified write.
            const bool known = k.colorKnown;
            COLORREF fill = known ? RGB(k.r, k.g, k.b) : g_currentTheme->bgControl;

            const bool sel = (i < g_keyDlg->selected.size() && g_keyDlg->selected[i]);

            // Rounded caps, so the board reads as keys rather than as a table.
            HBRUSH capBrush = CreateSolidBrush(fill);
            HPEN   pen = CreatePen(PS_SOLID, sel ? 3 : 1,
                                   sel ? g_currentTheme->borderFocus : g_currentTheme->border);
            HGDIOBJ oldBr  = SelectObject(mem, capBrush);
            HPEN    oldPen = (HPEN)SelectObject(mem, pen);
            RoundRect(mem, c.left, c.top, c.right, c.bottom, 6, 6);
            SelectObject(mem, oldBr);
            SelectObject(mem, oldPen);
            DeleteObject(capBrush);
            DeleteObject(pen);

            // Label in whichever of black/white reads on this fill.
            COLORREF text = g_currentTheme->textSecondary;
            if (known) {
                const int lum = (k.r * 299 + k.g * 587 + k.b * 114) / 1000;
                text = (lum > 140) ? RGB(0, 0, 0) : RGB(255, 255, 255);
            }
            SetTextColor(mem, text);

            wchar_t label[32] = {0};
            MultiByteToWideChar(CP_ACP, 0, kblayout::ShortLabel(k.label), -1, label, 32);
            RECT t = c;
            t.left += 2; t.right -= 2;
            DrawTextW(mem, label, -1, &t,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        }

        if (g_keyDlg->dragging) {
            RECT band;
            band.left   = std::min(g_keyDlg->dragStart.x, g_keyDlg->dragNow.x);
            band.right  = std::max(g_keyDlg->dragStart.x, g_keyDlg->dragNow.x);
            band.top    = std::min(g_keyDlg->dragStart.y, g_keyDlg->dragNow.y);
            band.bottom = std::max(g_keyDlg->dragStart.y, g_keyDlg->dragNow.y);
            HPEN pen = CreatePen(PS_DOT, 1, g_currentTheme->borderFocus);
            HPEN oldPen = (HPEN)SelectObject(mem, pen);
            HGDIOBJ oldBr = SelectObject(mem, GetStockObject(NULL_BRUSH));
            Rectangle(mem, band.left, band.top, band.right, band.bottom);
            SelectObject(mem, oldBr);
            SelectObject(mem, oldPen);
            DeleteObject(pen);
        }
    }

    SelectObject(mem, oldFont);
    DeleteObject(font);
    BitBlt(hdc, 0, 0, client.right, client.bottom, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hWnd, &ps);
}

static void KeyUpdateSelectionStatus() {
    if (!g_keyDlg) return;
    const int n = KeySelectionCount();
    wchar_t msg[256];
    if (n == 0) {
        swprintf(msg, 256, L"Keine Taste ausgew\u00E4hlt. Klicken, Strg+Klick f\u00FCr mehrere, "
                           L"Ziehen f\u00FCr ein Rechteck.");
    } else if (n == 1) {
        for (size_t i = 0; i < g_keyDlg->selected.size(); i++) {
            if (!g_keyDlg->selected[i]) continue;
            const kblayout::Key& k = g_keyDlg->keys[i];
            wchar_t label[32] = {0};
            MultiByteToWideChar(CP_ACP, 0, k.label.c_str(), -1, label, 32);
            swprintf(msg, 256, L"%s ausgew\u00E4hlt - Matrix (%d,%d), Farb-Offset 0x%04X",
                     label, k.col, k.row, (unsigned)k.colorOffset);
            break;
        }
    } else {
        swprintf(msg, 256, L"%d Tasten ausgew\u00E4hlt.", n);
    }
    KeySetStatus(msg);
}

LRESULT CALLBACK KeyGridProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_ERASEBKGND:
        return 1;   // WM_PAINT fills everything; erasing first only flickers

    case WM_PAINT:
        KeyPaintGrid(hWnd);
        return 0;

    case WM_LBUTTONDOWN: {
        if (!g_keyDlg) break;
        const int x = GET_X_LPARAM(lParam), y = GET_Y_LPARAM(lParam);
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        const int hit = KeyHitTest(x, y);

        if (hit >= 0) {
            if (ctrl) {
                g_keyDlg->selected[(size_t)hit] = g_keyDlg->selected[(size_t)hit] ? 0 : 1;
            } else {
                std::fill(g_keyDlg->selected.begin(), g_keyDlg->selected.end(), (char)0);
                g_keyDlg->selected[(size_t)hit] = 1;
            }
        } else if (!ctrl) {
            std::fill(g_keyDlg->selected.begin(), g_keyDlg->selected.end(), (char)0);
        }

        // A drag always starts, even on a hit: press-and-drag from a key is the
        // natural way to extend a selection, and a click that never moves is
        // just a click.
        g_keyDlg->dragging  = true;
        g_keyDlg->additive  = ctrl;
        g_keyDlg->dragStart.x = x; g_keyDlg->dragStart.y = y;
        g_keyDlg->dragNow     = g_keyDlg->dragStart;
        SetCapture(hWnd);
        InvalidateRect(hWnd, NULL, FALSE);
        KeyUpdateSelectionStatus();
        return 0;
    }

    case WM_LBUTTONDBLCLK: {
        // The shortest path to "colour this one key": double-click it. The
        // select-then-pick flow still exists for multiple keys, but making the
        // single-key case take two clicks in two different places is the kind of
        // friction that makes a working feature feel like it is not there.
        if (!g_keyDlg) break;
        const int hit = KeyHitTest(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
        if (hit < 0) break;
        g_keyDlg->dragging = false;
        ReleaseCapture();
        std::fill(g_keyDlg->selected.begin(), g_keyDlg->selected.end(), (char)0);
        g_keyDlg->selected[(size_t)hit] = 1;
        InvalidateRect(hWnd, NULL, FALSE);
        PostMessageW(GetParent(hWnd), WM_COMMAND, MAKEWPARAM(ID_KEY_PICK, BN_CLICKED), 0);
        return 0;
    }

    case WM_MOUSEMOVE:
        if (g_keyDlg && g_keyDlg->dragging) {
            g_keyDlg->dragNow.x = GET_X_LPARAM(lParam);
            g_keyDlg->dragNow.y = GET_Y_LPARAM(lParam);
            InvalidateRect(hWnd, NULL, FALSE);
        }
        return 0;

    case WM_LBUTTONUP: {
        if (!g_keyDlg || !g_keyDlg->dragging) break;
        ReleaseCapture();
        g_keyDlg->dragging = false;

        RECT band;
        band.left   = std::min(g_keyDlg->dragStart.x, g_keyDlg->dragNow.x);
        band.right  = std::max(g_keyDlg->dragStart.x, g_keyDlg->dragNow.x);
        band.top    = std::min(g_keyDlg->dragStart.y, g_keyDlg->dragNow.y);
        band.bottom = std::max(g_keyDlg->dragStart.y, g_keyDlg->dragNow.y);

        // Anything smaller than a few pixels was a click, and the click was
        // already handled in WM_LBUTTONDOWN.
        if ((band.right - band.left) > 3 || (band.bottom - band.top) > 3) {
            if (!g_keyDlg->additive)
                std::fill(g_keyDlg->selected.begin(), g_keyDlg->selected.end(), (char)0);
            for (size_t i = 0; i < g_keyDlg->boxes.size(); i++) {
                RECT c = KeyCapRect(g_keyDlg->boxes[i]);
                RECT tmp;
                if (IntersectRect(&tmp, &c, &band)) g_keyDlg->selected[i] = 1;
            }
        }
        InvalidateRect(hWnd, NULL, FALSE);
        KeyUpdateSelectionStatus();
        return 0;
    }

    case WM_GETDLGCODE:
        return DLGC_WANTARROWS | DLGC_WANTCHARS;
    }
    return DefWindowProcW(hWnd, msg, wParam, lParam);
}

// Applies the picked colour to every selected key in the MODEL only. Nothing
// reaches the device until "Uebernehmen" - so a user can build a whole scheme
// and pay for one verified write instead of one per click.
static void KeyApplyColorToSelection(uint8_t r, uint8_t g, uint8_t b) {
    if (!g_keyDlg) return;
    int n = 0;
    for (size_t i = 0; i < g_keyDlg->keys.size(); i++) {
        if (!g_keyDlg->selected[i]) continue;
        g_keyDlg->keys[i].r = r;
        g_keyDlg->keys[i].g = g;
        g_keyDlg->keys[i].b = b;
        g_keyDlg->keys[i].colorKnown = true;   // now known: the user chose it
        n++;
    }
    if (g_keyDlg->hGrid) InvalidateRect(g_keyDlg->hGrid, NULL, FALSE);

    wchar_t msg[192];
    if (n == 0) swprintf(msg, 192, L"Keine Auswahl - die Farbe wurde nirgends gesetzt.");
    else        swprintf(msg, 192, L"Farbe %02X%02X%02X auf %d Taste%s gesetzt. "
                                   L"Noch nicht geschrieben - daf\u00FCr \"\u00DCbernehmen\".",
                         r, g, b, n, n == 1 ? L"" : L"n");
    KeySetStatus(msg);
}

INT_PTR CALLBACK KeyLayoutDlgProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_INITDIALOG: {
        g_keyDlg = new KeyLayoutDialog();
        g_keyDlg->hDlg = hWnd;
        g_keyDlg->r = g_state.red; g_keyDlg->g = g_state.green; g_keyDlg->b = g_state.blue;

        SetWindowTextW(hWnd, L"Tastenbeleuchtung - Layout aus dem Ger\u00E4t");

        const int gridW = KeyGridWidth();
        const int gridH = KeyGridHeight();
        const int clientW = gridW + 24;
        const int clientH = gridH + 190;

        RECT want = {0, 0, clientW, clientH};
        AdjustWindowRect(&want, (DWORD)GetWindowLongPtrW(hWnd, GWL_STYLE), FALSE);
        const int wndW = want.right - want.left, wndH = want.bottom - want.top;
        const int sx = (GetSystemMetrics(SM_CXSCREEN) - wndW) / 2;
        const int sy = (GetSystemMetrics(SM_CYSCREEN) - wndH) / 2;
        SetWindowPos(hWnd, NULL, sx > 0 ? sx : 0, sy > 0 ? sy : 0, wndW, wndH, SWP_NOZORDER);

        HFONT font = CreateFontW(-12, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                                 CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        g_keyDlg->font = font;

        int y = 8;
        HWND hInfo = CreateWindowW(L"STATIC",
            L"Klick w\u00E4hlt eine Taste, Doppelklick \u00F6ffnet gleich die Farbwahl. "
            L"Strg+Klick w\u00E4hlt mehrere, Ziehen w\u00E4hlt ein Rechteck. "
            L"Welche Tasten es gibt, kommt aus dem Ger\u00E4t.",
            WS_CHILD | WS_VISIBLE, 12, y, clientW - 24, 16, hWnd, NULL, NULL, NULL);
        SendMessageW(hInfo, WM_SETFONT, (WPARAM)font, TRUE);
        y += 22;

        g_keyDlg->hGrid = CreateWindowExW(0, L"OCRGBKeyGrid", L"",
            WS_CHILD | WS_VISIBLE, 12, y, gridW, gridH,
            hWnd, (HMENU)(INT_PTR)ID_KEY_GRID, GetModuleHandleW(NULL), NULL);
        y += gridH + 10;

        // Colour row
        g_keyDlg->hPreview = CreateWindowW(L"STATIC", L"",
            WS_CHILD | WS_VISIBLE | SS_OWNERDRAW, 12, y, 40, 24,
            hWnd, (HMENU)(INT_PTR)ID_KEY_PREVIEW, NULL, NULL);
        HWND hPick = CreateWindowW(L"BUTTON", L"Farbe w\u00E4hlen...",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 60, y, 120, 24,
            hWnd, (HMENU)(INT_PTR)ID_KEY_PICK, NULL, NULL);
        HWND hAll = CreateWindowW(L"BUTTON", L"Alle ausw\u00E4hlen",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 188, y, 120, 24,
            hWnd, (HMENU)(INT_PTR)ID_KEY_SELECT_ALL, NULL, NULL);
        HWND hNone = CreateWindowW(L"BUTTON", L"Auswahl aufheben",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 316, y, 130, 24,
            hWnd, (HMENU)(INT_PTR)ID_KEY_SELECT_NONE, NULL, NULL);
        HWND hReload = CreateWindowW(L"BUTTON", L"Neu vom Ger\u00E4t lesen",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 454, y, 150, 24,
            hWnd, (HMENU)(INT_PTR)ID_KEY_RELOAD, NULL, NULL);

        HWND hModeLbl = CreateWindowW(L"STATIC", L"Custom-Modus:",
            WS_CHILD | WS_VISIBLE, 616, y + 4, 90, 18, hWnd, NULL, NULL, NULL);
        g_keyDlg->hModeCombo = CreateWindowW(L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            710, y, 170, 200, hWnd, (HMENU)(INT_PTR)ID_KEY_MODE, NULL, NULL);
        SendMessageW(g_keyDlg->hModeCombo, CB_ADDSTRING, 0,
                     (LPARAM)L"nicht gesetzt (ungemessen)");
        for (int i = 0; i < KEY_CUSTOM_MODE_COUNT; i++) {
            wchar_t item[48];
            swprintf(item, 48, L"0x%02X (Kandidat)", (unsigned)KEY_CUSTOM_MODE_CANDIDATES[i]);
            SendMessageW(g_keyDlg->hModeCombo, CB_ADDSTRING, 0, (LPARAM)item);
        }
        int modeSel = 0;
        for (int i = 0; i < KEY_CUSTOM_MODE_COUNT; i++)
            if (KEY_CUSTOM_MODE_CANDIDATES[i] == g_config.kbCustomMode) modeSel = i + 1;
        SendMessage(g_keyDlg->hModeCombo, CB_SETCURSEL, modeSel, 0);
        y += 32;

        HWND hApply = CreateWindowW(L"BUTTON", L"\u00DCbernehmen (schreibt die Tabelle)",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 12, y, 240, 26,
            hWnd, (HMENU)(INT_PTR)ID_KEY_APPLY, NULL, NULL);
        HWND hClose = CreateWindowW(L"BUTTON", L"Schlie\u00DFen",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON, 260, y, 100, 26,
            hWnd, (HMENU)(INT_PTR)ID_KEY_CLOSE, NULL, NULL);
        y += 34;

        g_keyDlg->hStatus = CreateWindowW(L"STATIC", L"",
            WS_CHILD | WS_VISIBLE | SS_LEFT, 12, y, clientW - 24, 48,
            hWnd, (HMENU)(INT_PTR)ID_KEY_STATUS, NULL, NULL);

        HWND fontTargets[] = { hInfo, hPick, hAll, hNone, hReload, hModeLbl,
                               g_keyDlg->hModeCombo, hApply, hClose, g_keyDlg->hStatus };
        for (HWND h : fontTargets)
            if (h) SendMessageW(h, WM_SETFONT, (WPARAM)font, TRUE);

        KeyReloadLayout();
        return TRUE;
    }

    case WM_CTLCOLORDLG:
    case WM_CTLCOLORSTATIC: {
        HDC hdc = (HDC)wParam;
        SetTextColor(hdc, g_currentTheme->textPrimary);
        SetBkColor(hdc, g_currentTheme->groupBodyBg);
        // Kept alive for the lifetime of the process and rebuilt only when the
        // theme colour actually changes. Returning a brush and deleting it on
        // the next message hands Windows a handle it is still painting with.
        static HBRUSH   brush     = NULL;
        static COLORREF brushColor = 0;
        if (!brush || brushColor != g_currentTheme->groupBodyBg) {
            if (brush) DeleteObject(brush);
            brushColor = g_currentTheme->groupBodyBg;
            brush = CreateSolidBrush(brushColor);
        }
        return (INT_PTR)brush;
    }

    case WM_DRAWITEM: {
        LPDRAWITEMSTRUCT dis = (LPDRAWITEMSTRUCT)lParam;
        if (dis->CtlID == ID_KEY_PREVIEW && g_keyDlg) {
            HBRUSH br = CreateSolidBrush(RGB(g_keyDlg->r, g_keyDlg->g, g_keyDlg->b));
            FillRect(dis->hDC, &dis->rcItem, br);
            DeleteObject(br);
            FrameRect(dis->hDC, &dis->rcItem, (HBRUSH)GetStockObject(BLACK_BRUSH));
            return TRUE;
        }
        break;
    }

    case WM_COMMAND: {
        const int id = LOWORD(wParam);
        // IDCANCEL can arrive before WM_INITDIALOG has built the state (Esc on a
        // dialog that is still coming up), so every branch below needs it to
        // exist first.
        if (!g_keyDlg) { if (id == IDCANCEL) EndDialog(hWnd, IDCANCEL); break; }
        if (id == ID_KEY_PICK) {
            CHOOSECOLORW cc = {0};
            static COLORREF custom[16] = {0};
            cc.lStructSize = sizeof(cc);
            cc.hwndOwner = hWnd;
            cc.lpCustColors = custom;
            cc.rgbResult = RGB(g_keyDlg->r, g_keyDlg->g, g_keyDlg->b);
            cc.Flags = CC_FULLOPEN | CC_RGBINIT;
            if (ChooseColorW(&cc)) {
                g_keyDlg->r = GetRValue(cc.rgbResult);
                g_keyDlg->g = GetGValue(cc.rgbResult);
                g_keyDlg->b = GetBValue(cc.rgbResult);
                InvalidateRect(g_keyDlg->hPreview, NULL, TRUE);
                KeyApplyColorToSelection(g_keyDlg->r, g_keyDlg->g, g_keyDlg->b);
            }
        }
        else if (id == ID_KEY_SELECT_ALL) {
            std::fill(g_keyDlg->selected.begin(), g_keyDlg->selected.end(), (char)1);
            InvalidateRect(g_keyDlg->hGrid, NULL, FALSE);
            KeyUpdateSelectionStatus();
        }
        else if (id == ID_KEY_SELECT_NONE) {
            std::fill(g_keyDlg->selected.begin(), g_keyDlg->selected.end(), (char)0);
            InvalidateRect(g_keyDlg->hGrid, NULL, FALSE);
            KeyUpdateSelectionStatus();
        }
        else if (id == ID_KEY_RELOAD) {
            KeyReloadLayout();
        }
        else if (id == ID_KEY_MODE && HIWORD(wParam) == CBN_SELCHANGE) {
            const int sel = (int)SendMessage(g_keyDlg->hModeCombo, CB_GETCURSEL, 0, 0);
            g_config.kbCustomMode = (sel > 0 && sel <= KEY_CUSTOM_MODE_COUNT)
                                  ? KEY_CUSTOM_MODE_CANDIDATES[sel - 1]
                                  : (uint8_t)0xFF;
            SaveSettings();
            if (g_config.kbCustomMode == 0xFF) {
                KeySetStatus(L"Kein Custom-Modus gesetzt: \u00DCbernehmen schreibt nur die "
                             L"Farbtabelle und fasst den Profilblock nicht an.");
            } else {
                wchar_t msg[256];
                swprintf(msg, 256,
                         L"Custom-Modus 0x%02X - ungemessener Kandidat. \u00DCbernehmen setzt "
                         L"ihn vor der Tabelle und meldet nur, was zur\u00FCckgelesen wurde.",
                         (unsigned)g_config.kbCustomMode);
                KeySetStatus(msg);
            }
        }
        else if (id == ID_KEY_APPLY) {
            if (g_keyDlg->keys.empty()) {
                KeySetStatus(L"Kein Layout geladen - es wird nichts geschrieben.");
                break;
            }
            KeySetStatus(L"Schreibe Farbtabelle...");
            UpdateWindow(g_keyDlg->hStatus);

            KeyApplyResult res;
            {
                std::lock_guard<std::mutex> ioLock(g_geraete.io);
                hid_init();
                res = ApplyKeyColorsToDevice(g_keyDlg->keys);
                hid_exit();
            }

            // The model is persisted regardless of what the hardware did: the
            // user's colour choices are settings, and losing them because a
            // write failed would punish them for a device problem.
            KeyLayoutToZones(g_keyDlg->keys, g_config.keyboardZones);
            SaveSettings();

            // Every clause below is something that was read back. What the
            // keyboard SHOWS is deliberately not claimed - no measurement names
            // the mode byte that renders this table yet (docs section 5 item 5).
            wchar_t msg[640];
            if (g_state.dryRun) {
                swprintf(msg, 640, L"[DRY] Kein Write gesendet. Auswahl gespeichert.");
            } else if (!res.deviceFound) {
                swprintf(msg, 640,
                         L"Kein stabiler Snapshot der Farbtabelle - es wurde NICHTS "
                         L"geschrieben. Ohne Wiederherstellungspunkt wird hier nicht "
                         L"geschrieben.");
            } else if (res.tableVerified) {
                swprintf(msg, 640,
                         L"%d Tasten-Tripel geschrieben und zur\u00FCckgelesen: identisch "
                         L"(0x%04X, %d Bytes).%s%s\n"
                         L"Verifiziert ist damit der Speicher - ob die Tastatur diese Farben "
                         L"ANZEIGT, ist ungemessen.",
                         res.keysPatched, (unsigned)kblayout::KEYCOLOR_BASE, res.stableBytes,
                         res.modeAttempted
                            ? (res.modeVerified ? L"  Custom-Modus verifiziert."
                                                : L"  Custom-Modus NICHT best\u00E4tigt.")
                            : L"  Kein Custom-Modus gesetzt.",
                         res.stableBytes < (int)kblayout::KEYCOLOR_REGION_END - (int)kblayout::KEYCOLOR_BASE
                            ? L"  Die Tabelle ist k\u00FCrzer als angenommen." : L"");
            } else {
                swprintf(msg, 640,
                         L"Schreiben NICHT best\u00E4tigt: R\u00FCcklesung weicht ab "
                         L"(erste Abweichung 0x%04X). Es wird kein Erfolg gemeldet.",
                         (unsigned)(res.firstBadOffset >= 0 ? res.firstBadOffset : 0));
            }
            KeySetStatus(msg);

            // Show what the device holds now rather than what we sent.
            if (!g_state.dryRun && res.deviceFound) KeyReloadLayout();
        }
        else if (id == ID_KEY_CLOSE || id == IDCANCEL) {
            EndDialog(hWnd, IDOK);
        }
        break;
    }

    case WM_CLOSE:
        EndDialog(hWnd, IDCANCEL);
        break;

    case WM_DESTROY:
        if (g_keyDlg) {
            if (g_keyDlg->font) DeleteObject(g_keyDlg->font);
            delete g_keyDlg;
            g_keyDlg = nullptr;
        }
        break;
    }
    return FALSE;
}

void ShowKeyLayoutDialog(HWND hWnd) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc = {sizeof(WNDCLASSEXW)};
        wc.style         = CS_DBLCLKS;   // without this the grid never sees a double click
        wc.lpfnWndProc   = KeyGridProc;
        wc.hInstance     = GetModuleHandleW(NULL);
        wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
        wc.lpszClassName = L"OCRGBKeyGrid";
        RegisterClassExW(&wc);
        registered = true;
    }

    BYTE dlgTemplate[512] = {0};
    DLGTEMPLATE* pDlg = (DLGTEMPLATE*)dlgTemplate;
    // Size is set for real in WM_INITDIALOG via AdjustWindowRect - dialog units
    // depend on the dialog font, and this grid has to line up with pixels.
    pDlg->style = DS_MODALFRAME | WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_VISIBLE;
    pDlg->cx = 400; pDlg->cy = 260;
    DialogBoxIndirectW(GetModuleHandle(NULL), pDlg, hWnd, KeyLayoutDlgProc);
}

//=============================================================================
// MAIN WINDOW PROCEDURE
//=============================================================================

// Helper: Create a tooltip for a control
void AddTooltip(HWND hTip, HWND hCtrl, const wchar_t* text) {
    if (!hTip || !hCtrl || !text) return;
    TOOLINFOW ti = {sizeof(ti)};
    ti.uFlags = TTF_SUBCLASS | TTF_IDISHWND;
    ti.hwnd = GetParent(hCtrl);
    ti.uId = (UINT_PTR)hCtrl;
    ti.lpszText = (LPWSTR)text;
    SendMessage(hTip, TTM_ADDTOOLW, 0, (LPARAM)&ti);
}

//=============================================================================
// BACKGROUND WATERMARK
//=============================================================================
// The artwork sits in the EXE as an RCDATA PNG. It is decoded once through an
// IStream over a copy of the resource bytes - GDI+ needs a stream it may keep
// reading from, and the resource block itself is read-only and unmovable.
static void LoadWatermarkImage() {
    if (g_watermark) return;

    HMODULE hMod = GetModuleHandle(NULL);
    HRSRC hRes = FindResourceW(hMod, MAKEINTRESOURCEW(ID_RES_WATERMARK), RT_RCDATA);
    if (!hRes) { LogDebug("Wasserzeichen: Ressource 200 nicht gefunden"); return; }
    DWORD size = SizeofResource(hMod, hRes);
    HGLOBAL hData = LoadResource(hMod, hRes);
    if (!hData || size == 0) { LogDebug("Wasserzeichen: Ressource leer"); return; }
    const void* pRes = LockResource(hData);
    if (!pRes) return;

    HGLOBAL hMem = GlobalAlloc(GMEM_MOVEABLE, size);
    if (!hMem) return;
    void* pMem = GlobalLock(hMem);
    if (!pMem) { GlobalFree(hMem); return; }
    memcpy(pMem, pRes, size);
    GlobalUnlock(hMem);

    // TRUE: the stream owns hMem and frees it when released.
    if (CreateStreamOnHGlobal(hMem, TRUE, &g_watermarkStream) != S_OK) {
        GlobalFree(hMem);
        return;
    }
    g_watermark = Gdiplus::Image::FromStream(g_watermarkStream);
    if (!g_watermark || g_watermark->GetLastStatus() != Gdiplus::Ok) {
        LogDebug("Wasserzeichen: PNG konnte nicht dekodiert werden");
        if (g_watermark) { delete g_watermark; g_watermark = nullptr; }
        g_watermarkStream->Release();
        g_watermarkStream = nullptr;
    }
}

static void FreeWatermarkImage() {
    if (g_watermark) { delete g_watermark; g_watermark = nullptr; }
    if (g_watermarkStream) { g_watermarkStream->Release(); g_watermarkStream = nullptr; }
}

// Drawn after the cards, so it lies on a card body rather than only in the gaps
// between them - at WATERMARK_ALPHA the card's own surface still reads through
// it. The host is the empty column between the colour preview and the slider
// labels in the first card: the one block of the layout that is free of
// controls in both directions, so the mark is never cut by a control edge or by
// a card border. Two places it must NOT go: across a card boundary (the border
// line runs straight through the artwork) and anywhere on the status card,
// whose body is covered by the log's EDIT - a child window that paints over
// everything the parent drew.
static void DrawWatermark(HDC hdc, const RECT& client) {
    if (!g_watermark || g_numCards < 1) return;
    float iw = (float)g_watermark->GetWidth();
    float ih = (float)g_watermark->GetHeight();
    if (iw <= 0.0f || ih <= 0.0f) return;

    RECT host = { g_colorPreview.rect.right + 12,
                  g_cards[0].rect.top + GROUP_TITLE_H + 4,
                  g_colorPreview.rect.right + 12 + 180,
                  g_cards[0].rect.bottom - 58 };
    if (host.right > client.right - MARGIN) host.right = client.right - MARGIN;
    float hostW = (float)(host.right - host.left);
    float hostH = (float)(host.bottom - host.top);
    if (hostW < 24.0f || hostH < 24.0f) return;

    // Fit inside the host, never wider than WATERMARK_W, aspect kept.
    float w = (float)WATERMARK_W;
    if (w > hostW) w = hostW;
    float h = w * ih / iw;
    if (h > hostH) { h = hostH; w = h * iw / ih; }

    float x = host.left + (hostW - w) / 2.0f;
    float y = host.top  + (hostH - h) / 2.0f;

    Gdiplus::ColorMatrix cm = {
        1.0f, 0.0f, 0.0f, 0.0f,            0.0f,
        0.0f, 1.0f, 0.0f, 0.0f,            0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,            0.0f,
        0.0f, 0.0f, 0.0f, WATERMARK_ALPHA, 0.0f,
        0.0f, 0.0f, 0.0f, 0.0f,            1.0f
    };
    Gdiplus::ImageAttributes attr;
    attr.SetColorMatrix(&cm, Gdiplus::ColorMatrixFlagsDefault,
                        Gdiplus::ColorAdjustTypeBitmap);

    Gdiplus::Graphics g(hdc);
    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
    g.DrawImage(g_watermark, Gdiplus::RectF(x, y, w, h),
                0.0f, 0.0f, iw, ih, Gdiplus::UnitPixel, &attr);
}

LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {

    switch (msg) {

    case WM_CREATE: {
        LogDebug("WM_CREATE started");
        LoadWatermarkImage();
        HINSTANCE hInst = ((LPCREATESTRUCT)lParam)->hInstance;
        HFONT hFont = CreateFontW(-13, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Segoe UI");

        // Create tooltip control
        g_state.hTooltip = CreateWindowExW(WS_EX_TOPMOST, TOOLTIPS_CLASSW, NULL,
            WS_POPUP | TTS_ALWAYSTIP | TTS_BALLOON | TTS_NOPREFIX,
            CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
            hWnd, NULL, hInst, NULL);
        SendMessage(g_state.hTooltip, TTM_SETMAXTIPWIDTH, 0, 300);
        SendMessage(g_state.hTooltip, TTM_SETDELAYTIME, TTDT_AUTOPOP, 15000);

        int clientW = WINDOW_WIDTH - 2 * MARGIN;
        int groupW = clientW;
        int innerW = groupW - 2 * GROUP_PADDING;
        int curY = MARGIN;
        LogDebug("WM_CREATE variables initialized");

        // ============= COLOR SELECTION GROUP =============
        g_cards[0].rect = {MARGIN, curY, MARGIN + groupW, curY + GROUP_TITLE_H + 240};
        wcscpy_s(g_cards[0].title, g_str->colorSelection);
        g_numCards = 1;

        int gx = MARGIN + GROUP_PADDING;
        int gy = curY + GROUP_TITLE_H;
        int innerAvailableW = groupW - 2 * GROUP_PADDING;

        // 5 rows evenly dividing the 240px card body height
        int rowsTotalH = 240;
        int rowH = 48;

        int row1Y = gy + (rowH * 0) + (rowH - SLIDER_H) / 2;
        int row2Y = gy + (rowH * 1) + (rowH - SLIDER_H) / 2;
        int row3Y = gy + (rowH * 2) + (rowH - SLIDER_H) / 2;

        // Color Preview (Left side, repositioned with equal gaps)
        int previewSize = 100;
        int previewGap = 20;
        int previewX = gx + previewGap;
        int previewY = gy + previewGap;
        
        g_state.hPreview = CreateWindowW(L"STATIC", L"",
            WS_CHILD | WS_VISIBLE | SS_OWNERDRAW | SS_NOTIFY,
            previewX, previewY, previewSize, previewSize, hWnd, (HMENU)ID_STATIC_PREVIEW, hInst, NULL);
        g_colorPreview.rect = {previewX, previewY, previewX + previewSize, previewY + previewSize};
        SetWindowSubclass(g_state.hPreview, ColorPreviewSubclassProc, 1, 0);
        AddTooltip(g_state.hTooltip, g_state.hPreview, g_str->tipColorPreview);

        // Hex input (Directly under preview)
        int hexInputY = previewY + previewSize + 15;
        int hexLblW = 35;
        int hexInputW = 80;
        int hexStartX = previewX + (previewSize - (hexLblW + hexInputW + 2)) / 2;
        
        CreateWindowW(L"STATIC", g_str->hex, WS_CHILD | WS_VISIBLE, hexStartX, hexInputY + 4, hexLblW, 18, hWnd, NULL, hInst, NULL);
        g_state.hEditHex = CreateWindowExW(0, L"EDIT", L"#0022FF",
            WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_UPPERCASE, 
            hexStartX + hexLblW + 2, hexInputY, hexInputW, 24, hWnd, (HMENU)ID_EDIT_HEX, hInst, NULL);
        SetWindowSubclass(g_state.hEditHex, EditBorderSubclassProc, 1, 0);
        AddTooltip(g_state.hTooltip, g_state.hEditHex, g_str->tipHexInput);

        // Sliders (Right side, adjusted to avoid preview)
        int valueLabelW = 35;
        int maxSliderW = 200;
        int labelW = 40;
        int rightEdge = gx + innerAvailableW;
        
        // Dynamic slider width
        int sliderStartX = previewX + previewSize + 40; 
        int sliderW = rightEdge - sliderStartX - labelW - valueLabelW - 10;
        if (sliderW > maxSliderW) sliderW = maxSliderW;

        int valueLabelX = rightEdge - valueLabelW;
        int sliderX = valueLabelX - sliderW - 5;
        int labelX = sliderX - labelW - 5;

        // R slider row
        CreateWindowW(L"STATIC", g_str->red, WS_CHILD | WS_VISIBLE | SS_RIGHT, labelX, row1Y+2, labelW, 18, hWnd, NULL, hInst, NULL);
        g_state.hSliderR = CreateWindowW(TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS,
            sliderX, row1Y, sliderW, SLIDER_H, hWnd, (HMENU)ID_SLIDER_R, hInst, NULL);
        SendMessage(g_state.hSliderR, TBM_SETRANGE, TRUE, MAKELPARAM(0, 255));
        SendMessage(g_state.hSliderR, TBM_SETPOS, TRUE, g_state.red);
        SetWindowSubclass(g_state.hSliderR, SliderSubclassProc, 1, (DWORD_PTR)&g_sliderR);
        g_sliderR.slider.hWnd = g_state.hSliderR;
        g_sliderR.slider.channel = 'R';
        g_sliderR.slider.maxValue = 255;
        g_state.hLabelRVal = CreateWindowW(L"STATIC", L"0", WS_CHILD | WS_VISIBLE | SS_CENTER,
            valueLabelX, row1Y+2, valueLabelW, 18, hWnd, NULL, hInst, NULL);
        AddTooltip(g_state.hTooltip, g_state.hSliderR, g_str->tipSliderR);

        // G slider row
        CreateWindowW(L"STATIC", g_str->green, WS_CHILD | WS_VISIBLE | SS_RIGHT, labelX, row2Y+2, labelW, 18, hWnd, NULL, hInst, NULL);
        g_state.hSliderG = CreateWindowW(TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS,
            sliderX, row2Y, sliderW, SLIDER_H, hWnd, (HMENU)ID_SLIDER_G, hInst, NULL);
        SendMessage(g_state.hSliderG, TBM_SETRANGE, TRUE, MAKELPARAM(0, 255));
        SendMessage(g_state.hSliderG, TBM_SETPOS, TRUE, g_state.green);
        SetWindowSubclass(g_state.hSliderG, SliderSubclassProc, 2, (DWORD_PTR)&g_sliderG);
        g_sliderG.slider.hWnd = g_state.hSliderG;
        g_sliderG.slider.channel = 'G';
        g_sliderG.slider.maxValue = 255;
        g_state.hLabelGVal = CreateWindowW(L"STATIC", L"0", WS_CHILD | WS_VISIBLE | SS_CENTER,
            valueLabelX, row2Y+2, valueLabelW, 18, hWnd, NULL, hInst, NULL);
        AddTooltip(g_state.hTooltip, g_state.hSliderG, g_str->tipSliderG);

        // B slider row
        CreateWindowW(L"STATIC", g_str->blue, WS_CHILD | WS_VISIBLE | SS_RIGHT, labelX, row3Y+2, labelW, 18, hWnd, NULL, hInst, NULL);
        g_state.hSliderB = CreateWindowW(TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS,
            sliderX, row3Y, sliderW, SLIDER_H, hWnd, (HMENU)ID_SLIDER_B, hInst, NULL);
        SendMessage(g_state.hSliderB, TBM_SETRANGE, TRUE, MAKELPARAM(0, 255));
        SendMessage(g_state.hSliderB, TBM_SETPOS, TRUE, g_state.blue);
        SetWindowSubclass(g_state.hSliderB, SliderSubclassProc, 3, (DWORD_PTR)&g_sliderB);
        g_sliderB.slider.hWnd = g_state.hSliderB;
        g_sliderB.slider.channel = 'B';
        g_sliderB.slider.maxValue = 255;
        g_state.hLabelBVal = CreateWindowW(L"STATIC", L"0", WS_CHILD | WS_VISIBLE | SS_CENTER,
            valueLabelX, row3Y+2, valueLabelW, 18, hWnd, NULL, hInst, NULL);
        AddTooltip(g_state.hTooltip, g_state.hSliderB, g_str->tipSliderB);

        // Color preset buttons
        int row5Y = gy + (rowH * 4) + (rowH - BTN_H) / 2;
        int px = gx;
        int pbwTotalAvailable = innerAvailableW - (6 * BTN_GAP);
        int pbw = pbwTotalAvailable / 7;
        int rem = pbwTotalAvailable % 7;
        
        struct { int id; const wchar_t* label; } presets[] = {
            {ID_BTN_PRESET_BLUE, g_str->presetBlue}, {ID_BTN_PRESET_RED, g_str->presetRed},
            {ID_BTN_PRESET_GREEN, g_str->presetGreen}, {ID_BTN_PRESET_CYAN, g_str->presetCyan},
            {ID_BTN_PRESET_PURPLE, g_str->presetPurple}, {ID_BTN_PRESET_WHITE, g_str->presetWhite},
            {ID_BTN_PRESET_OFF, g_str->presetOff}
        };
        for (int i = 0; i < 7; i++) {
            int currentPbw = pbw + (i < rem ? 1 : 0);
            CreateWindowW(L"BUTTON", presets[i].label, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
                px, row5Y, currentPbw, BTN_H, hWnd, (HMENU)(INT_PTR)presets[i].id, hInst, NULL);
            px += currentPbw + BTN_GAP;
        }

        curY = g_cards[0].rect.bottom + GROUP_MARGIN;
        // ============= EFFECTS GROUP =============
        g_cards[1].rect = {MARGIN, curY, MARGIN + groupW, curY + GROUP_TITLE_H + 85};
        wcscpy_s(g_cards[1].title, g_str->effects);
        g_numCards = 2;
        
        gx = MARGIN + GROUP_PADDING;
        gy = curY + GROUP_TITLE_H;

        // Keyboard mode combo
        CreateWindowW(L"STATIC", g_str->keyboardEffect, WS_CHILD | WS_VISIBLE, gx, gy+3, 70, 18, hWnd, NULL, hInst, NULL);
        g_state.hComboKbMode = CreateWindowW(L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            gx+75, gy, MAX_COMBO_W, 200, hWnd, (HMENU)ID_COMBO_KB_MODE, hInst, NULL);
        const wchar_t* kbModes[] = {g_str->modeStatic, g_str->modeBreathing, L"Spectrum", L"Wave Short",
            L"Wave Long", L"Color Wheel", g_str->modeReactive, L"Ripple", L"Starlight", g_str->modeRainbow, L"Hurricane"};
        for (int i = 0; i < 11; i++) SendMessageW(g_state.hComboKbMode, CB_ADDSTRING, 0, (LPARAM)kbModes[i]);
        SendMessage(g_state.hComboKbMode, CB_SETCURSEL, KbModeToIndex(g_state.kbMode), 0);
        AddTooltip(g_state.hTooltip, g_state.hComboKbMode, g_str->tipKeyboardMode);

        // Edge mode combo
        int edgeX = gx + 75 + MAX_COMBO_W + 20;
        CreateWindowW(L"STATIC", g_str->edgeEffect, WS_CHILD | WS_VISIBLE, edgeX, gy+3, 50, 18, hWnd, NULL, hInst, NULL);
        g_state.hComboEdgeMode = CreateWindowW(L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWNLIST | WS_VSCROLL,
            edgeX+55, gy, MAX_COMBO_W, 200, hWnd, (HMENU)ID_COMBO_EDGE_MODE, hInst, NULL);
        const wchar_t* edgeModes[] = {g_str->edgeStatic, g_str->edgeBreathing, g_str->edgeWave, g_str->edgeSpectrum, g_str->edgeOff};
        for (int i = 0; i < 5; i++) SendMessageW(g_state.hComboEdgeMode, CB_ADDSTRING, 0, (LPARAM)edgeModes[i]);
        SendMessage(g_state.hComboEdgeMode, CB_SETCURSEL, EdgeModeToIndex(g_state.edgeMode), 0);
        AddTooltip(g_state.hTooltip, g_state.hComboEdgeMode, g_str->tipEdgeMode);

        // Brightness slider
        int effY2 = gy + CTRL_H + ITEM_SPACING + 15;
        CreateWindowW(L"STATIC", g_str->brightness, WS_CHILD | WS_VISIBLE, gx, effY2+2, 70, 18, hWnd, NULL, hInst, NULL);
        g_state.hSliderBrightness = CreateWindowW(TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS,
            gx+75, effY2, 150, SLIDER_H, hWnd, (HMENU)ID_SLIDER_BRIGHTNESS, hInst, NULL);
        SendMessage(g_state.hSliderBrightness, TBM_SETRANGE, TRUE, MAKELPARAM(0, 4));
        SendMessage(g_state.hSliderBrightness, TBM_SETPOS, TRUE, g_state.brightness);
        SetWindowSubclass(g_state.hSliderBrightness, SliderSubclassProc, 4, (DWORD_PTR)&g_sliderBrightness);
        g_sliderBrightness.slider.hWnd = g_state.hSliderBrightness;
        g_sliderBrightness.slider.channel = 'X';
        g_sliderBrightness.slider.maxValue = 4;

        // Speed slider
        CreateWindowW(L"STATIC", g_str->speed, WS_CHILD | WS_VISIBLE, edgeX, effY2+2, 50, 18, hWnd, NULL, hInst, NULL);
        g_state.hSliderSpeed = CreateWindowW(TRACKBAR_CLASSW, L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | TBS_HORZ | TBS_NOTICKS,
            edgeX+55, effY2, 150, SLIDER_H, hWnd, (HMENU)ID_SLIDER_SPEED, hInst, NULL);
        SendMessage(g_state.hSliderSpeed, TBM_SETRANGE, TRUE, MAKELPARAM(0, 5));
        SendMessage(g_state.hSliderSpeed, TBM_SETPOS, TRUE, g_state.speed);
        SetWindowSubclass(g_state.hSliderSpeed, SliderSubclassProc, 5, (DWORD_PTR)&g_sliderSpeed);
        g_sliderSpeed.slider.hWnd = g_state.hSliderSpeed;
        g_sliderSpeed.slider.channel = 'X';
        g_sliderSpeed.slider.maxValue = 5;
        AddTooltip(g_state.hTooltip, g_state.hSliderSpeed, g_str->tipSpeed);
        curY = g_cards[1].rect.bottom + GROUP_MARGIN;

        // ============= DEVICES GROUP =============
        g_cards[2].rect = {MARGIN, curY, MARGIN + groupW, curY + GROUP_TITLE_H + 65};
        wcscpy_s(g_cards[2].title, g_str->devices);
        g_numCards = 3;
        
        gx = MARGIN + GROUP_PADDING;
        gy = curY + GROUP_TITLE_H;
        // Device checkboxes (first row)
        // Set the positioning step wider than the control width to prevent 
        // expanded client areas (from Modern UI glow) from overlapping.
        int ck_width = 105;
        int ck_step = 120;
        g_state.hCheckAura = CreateWindowW(L"BUTTON", L"Aura", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
            gx, gy, ck_width, 20, hWnd, (HMENU)ID_CHECK_AURA, hInst, NULL);
        g_state.hCheckMouse = CreateWindowW(L"BUTTON", L"Mouse", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
            gx+ck_step, gy, ck_width, 20, hWnd, (HMENU)ID_CHECK_MOUSE, hInst, NULL);
        g_state.hCheckKeyboard = CreateWindowW(L"BUTTON", L"Keyboard", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
            gx+ck_step*2, gy, ck_width, 20, hWnd, (HMENU)ID_CHECK_KEYBOARD, hInst, NULL);
        g_state.hCheckRAM = CreateWindowW(L"BUTTON", L"RAM", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
            gx+ck_step*3, gy, ck_width, 20, hWnd, (HMENU)ID_CHECK_RAM, hInst, NULL);
        g_state.hCheckEdge = CreateWindowW(L"BUTTON", L"Edge", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
            gx+ck_step*4, gy, ck_width, 20, hWnd, (HMENU)ID_CHECK_EDGE, hInst, NULL);
        SendMessage(g_state.hCheckAura, BM_SETCHECK, g_state.enableAura ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessage(g_state.hCheckMouse, BM_SETCHECK, g_state.enableMouse ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessage(g_state.hCheckKeyboard, BM_SETCHECK, g_state.enableKeyboard ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessage(g_state.hCheckRAM, BM_SETCHECK, g_state.enableRAM ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessage(g_state.hCheckEdge, BM_SETCHECK, g_state.enableEdge ? BST_CHECKED : BST_UNCHECKED, 0);

        // Utility buttons (second row)
        int btnY2 = gy + 24;
        CreateWindowW(L"BUTTON", g_str->channelCorrection, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            gx, btnY2, 100, BTN_H, hWnd, (HMENU)ID_BTN_CHANNEL_SETTINGS, hInst, NULL);
        CreateWindowW(L"BUTTON", L"ASUS Test", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            gx+106, btnY2, 80, BTN_H, hWnd, (HMENU)ID_BTN_ASUS_TEST, hInst, NULL);
        CreateWindowW(L"BUTTON", L"HID Reset", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            gx+192, btnY2, 80, BTN_H, hWnd, (HMENU)ID_BTN_HID_RESET, hInst, NULL);
        CreateWindowW(L"BUTTON", L"Tastenfarben", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            gx+278, btnY2, 110, BTN_H, hWnd, (HMENU)ID_BTN_KEY_LAYOUT, hInst, NULL);
        CreateWindowW(L"BUTTON", L"Energie", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            gx+394, btnY2, 90, BTN_H, hWnd, (HMENU)ID_BTN_POWER_MGR, hInst, NULL);
        curY = g_cards[2].rect.bottom + GROUP_MARGIN;

        // ============= PROFILES & SETTINGS GROUP =============
        g_cards[3].rect = {MARGIN, curY, MARGIN + groupW, curY + GROUP_TITLE_H + 65};
        wcscpy_s(g_cards[3].title, g_str->profilesSettings);
        g_numCards = 4;
        gx = MARGIN + GROUP_PADDING;
        gy = curY + GROUP_TITLE_H;

        // Profile row
        // Account for +5px glow expansion on each side of buttons/combos:
        // leave 15px gap between elements (5px own expansion + 5px neighbor + 5px margin)
        int profLabelW = 50;
        int profComboW = 140;
        int profBtnW = 75;
        // One uniform gap for the whole row. The old code used 15 between the
        // combo and the buttons but only 5 after the label, which is what made
        // the spacing look wrong. The 15 was originally chosen to leave room for
        // a +5px "glow" expansion, but comboboxes and buttons are both created
        // with expand=false further down, so nothing expands and the extra
        // allowance is dead - hence a single, honest gap value.
        int profGap = 10;
        int profX = gx;
        // Centre the label against the control height instead of a fixed +3.
        CreateWindowW(L"STATIC", g_str->profile, WS_CHILD | WS_VISIBLE,
            profX, gy + (BTN_H - 18) / 2, profLabelW, 18, hWnd, NULL, hInst, NULL);
        profX += profLabelW + profGap;
        g_state.hComboProfiles = CreateWindowW(L"COMBOBOX", L"",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | CBS_DROPDOWN | WS_VSCROLL,
            profX, gy, profComboW, 200, hWnd, (HMENU)ID_COMBO_PROFILES, hInst, NULL);
        // Match the closed combo height to the buttons next to it, otherwise the
        // row sits on three different baselines. -1 addresses the edit field.
        SendMessage(g_state.hComboProfiles, CB_SETITEMHEIGHT, (WPARAM)-1, BTN_H - 8);
        profX += profComboW + profGap;
        CreateWindowW(L"BUTTON", g_str->save, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            profX, gy, profBtnW, BTN_H, hWnd, (HMENU)ID_BTN_SAVE_PROFILE, hInst, NULL);
        profX += profBtnW + profGap;
        CreateWindowW(L"BUTTON", g_str->load, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            profX, gy, profBtnW, BTN_H, hWnd, (HMENU)ID_BTN_LOAD_PROFILE, hInst, NULL);

        // Settings checkboxes row
        int setY = gy + CTRL_H + ITEM_SPACING;
        g_state.hCheckAutostart = CreateWindowW(L"BUTTON", g_str->autostart, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
            gx, setY, ck_width, 20, hWnd, (HMENU)ID_CHECK_AUTOSTART, hInst, NULL);
        g_state.hCheckMinimizeTray = CreateWindowW(L"BUTTON", g_str->tray, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
            gx+ck_step, setY, ck_width, 20, hWnd, (HMENU)ID_CHECK_MINIMIZE_TRAY, hInst, NULL);
        g_state.hCheckAutoApply = CreateWindowW(L"BUTTON", g_str->autoApply, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_AUTOCHECKBOX,
            gx+ck_step*2, setY, ck_width, 20, hWnd, (HMENU)ID_CHECK_AUTO_APPLY, hInst, NULL);
        SendMessage(g_state.hCheckAutostart, BM_SETCHECK, g_state.autostart ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessage(g_state.hCheckMinimizeTray, BM_SETCHECK, g_state.minimizeToTray ? BST_CHECKED : BST_UNCHECKED, 0);
        SendMessage(g_state.hCheckAutoApply, BM_SETCHECK, g_state.autoApply ? BST_CHECKED : BST_UNCHECKED, 0);
        curY = g_cards[3].rect.bottom + GROUP_MARGIN;

        // ============= ACTION BUTTONS =============
        CreateWindowW(L"BUTTON", g_str->apply, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON,
            MARGIN, curY, MAX_BUTTON_W + 20, BTN_H + 4, hWnd, (HMENU)ID_BTN_APPLY, hInst, NULL);
        CreateWindowW(L"BUTTON", g_str->theme, WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            MARGIN + MAX_BUTTON_W + 30, curY, 65, BTN_H, hWnd, (HMENU)ID_BTN_THEME, hInst, NULL);
        CreateWindowW(L"BUTTON", L"DE/EN", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            MARGIN + MAX_BUTTON_W + 100, curY, 55, BTN_H, hWnd, (HMENU)ID_BTN_LANG, hInst, NULL);
        curY += BTN_H + 8;

        // ============= STATUS LOG GROUP =============
        // Same chrome as the four groups above: title bar, accent line, rounded
        // card body. The EDIT itself carries no border any more - the card is
        // the frame - and is painted in the card body colour so it blends in
        // exactly like the controls in the other groups.
        g_cards[4].rect = {MARGIN, curY, MARGIN + groupW,
                           curY + GROUP_TITLE_H + STATUS_H + GROUP_PADDING};
        wcscpy_s(g_cards[4].title, g_str->statusTitle);
        g_numCards = 5;
        gx = MARGIN + GROUP_PADDING;
        gy = curY + GROUP_TITLE_H;
        // No WS_VSCROLL: the bar is drawn and driven by the parent (see STATUS
        // LOG SCROLLBAR above). ES_AUTOVSCROLL keeps the text scrolling; only
        // the system's own bar is gone, and with it the repaint race.
        g_state.hStatus = CreateWindowExW(0, L"EDIT", L"",
            WS_CHILD | WS_VISIBLE | ES_MULTILINE | ES_READONLY | ES_AUTOVSCROLL,
            gx, gy, innerW - LOG_SB_W - LOG_SB_GAP, STATUS_H,
            hWnd, (HMENU)ID_STATIC_STATUS, hInst, NULL);
        SetWindowSubclass(g_state.hStatus, LogWheelSubclassProc, 3, 0);
        curY = g_cards[4].rect.bottom + GROUP_MARGIN;

        // Apply font to all child windows
        EnumChildWindows(hWnd, [](HWND hChild, LPARAM lParam) -> BOOL {
            SendMessage(hChild, WM_SETFONT, (WPARAM)lParam, TRUE);
            
            // Auto-subclass all buttons and checkboxes for Modern UI
            wchar_t className[256];
            GetClassNameW(hChild, className, 256);
            bool expand = false;
            
            if (wcscmp(className, L"Button") == 0 || wcscmp(className, L"BUTTON") == 0) {
                LONG style = GetWindowLong(hChild, GWL_STYLE);
                if ((style & BS_TYPEMASK) == BS_AUTOCHECKBOX) {
                    SetWindowLong(hChild, GWL_STYLE, (style & ~BS_TYPEMASK) | BS_CHECKBOX);
                    SetWindowPos(hChild, NULL, 0, 0, 0, 0,
                        SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
                }
                SetWindowSubclass(hChild, BtnCheckboxSubclassProc, 1, 0);
                expand = false;
            } else if (wcscmp(className, L"ComboBox") == 0 || wcscmp(className, L"COMBOBOX") == 0) {
                SetWindowSubclass(hChild, ComboSubclassProc, 1, 0);
                // Do NOT expand comboboxes - glow expansion breaks native dropdown functionality
                expand = false;
                
                // Find and fix the internal Edit control (inside CBS_DROPDOWN)
                HWND hEdit = FindWindowExW(hChild, NULL, L"EDIT", NULL);
                if (hEdit) {
                    SetWindowSubclass(hEdit, EditSubclassProc, 1, 0);
                    // Remove native border from internal Edit
                    SetWindowLong(hEdit, GWL_EXSTYLE, GetWindowLong(hEdit, GWL_EXSTYLE) & ~WS_EX_CLIENTEDGE);
                    // Position Edit so it doesn't overlap our custom arrow (which is at end - 30)
                    RECT rc; GetClientRect(hChild, &rc);
                    SetWindowPos(hEdit, NULL, 10, 4, rc.right - 40, rc.bottom - 8, SWP_NOZORDER | SWP_FRAMECHANGED);
                }
            } else if (wcscmp(className, L"Static") == 0 || wcscmp(className, L"STATIC") == 0) {
                // SS_OWNERDRAW is the value 13 inside SS_TYPEMASK, not a single
                // bit - so the old test "!(style & SS_OWNERDRAW)" also excluded
                // every SS_CENTER static, because 1 & 13 is 1. The three RGB
                // value labels are exactly those, and they were therefore the
                // only controls in the window left with the default STATIC
                // painting: text set through WM_SETTEXT, background erased with
                // the HOLLOW_BRUSH from WM_CTLCOLORSTATIC, nothing erased at
                // all. Measured (Ctrl+Alt+W then Ctrl+Alt+B on the 3.5.1 build):
                // "255" and "0" stood on top of each other, unreadable. The same
                // labels inside the channel dialog were fine - that enum
                // subclasses statics without this test.
                //
                // Compare against the type, and take only the text styles: an
                // icon, bitmap or frame static would lose its content in
                // drawStatic, which only draws text.
                LONG ssType = GetWindowLong(hChild, GWL_STYLE) & SS_TYPEMASK;
                if (ssType == SS_LEFT || ssType == SS_CENTER ||
                    ssType == SS_RIGHT || ssType == SS_LEFTNOWORDWRAP) {
                    SetWindowSubclass(hChild, StaticSubclassProc, 1, 0);
                }
            } else if (wcscmp(className, L"msctls_trackbar32") == 0 || wcscmp(className, L"Trackbar") == 0) {
                // Keep trackbar geometry unchanged to avoid overlap/input blocking
                expand = false;
            }
            
            if (expand) {
                // Expand window by 5px on all sides to allow rendering glow effects naturally
                RECT rcC; GetWindowRect(hChild, &rcC);
                MapWindowPoints(HWND_DESKTOP, GetParent(hChild), (LPPOINT)&rcC, 2);
                SetWindowPos(hChild, NULL, rcC.left - 5, rcC.top - 5, (rcC.right - rcC.left) + 10, (rcC.bottom - rcC.top) + 10, SWP_NOZORDER);
            }
            
            return TRUE;
        }, (LPARAM)hFont);

        // Settings are already loaded via LoadAppSettings() in WinMain
        RefreshProfileList();
        UpdateSliders();
        UpdatePreview();

        // Deliberately NOT auto-loading lastProfile here. The colours the user
        // last had are already in g_state from LoadAppSettings(); applying the
        // profile on top would silently discard every manual change made since
        // that profile was last used - the classic "I changed the colour, went
        // away, came back and the old profile is on again". The name is only
        // preselected in the combo so that Laden/Speichern target it with one
        // click. A profile is applied when the user asks for it, never on its own.
        g_state.currentProfile = g_state.lastProfile;

        // Register global hotkeys
        RegisterHotKey(hWnd, ID_HOTKEY_BLUE, MOD_CONTROL | MOD_ALT, 'B');
        RegisterHotKey(hWnd, ID_HOTKEY_RED, MOD_CONTROL | MOD_ALT, 'R');
        RegisterHotKey(hWnd, ID_HOTKEY_GREEN, MOD_CONTROL | MOD_ALT, 'G');
        RegisterHotKey(hWnd, ID_HOTKEY_WHITE, MOD_CONTROL | MOD_ALT, 'W');
        RegisterHotKey(hWnd, ID_HOTKEY_OFF, MOD_CONTROL | MOD_ALT, '0');

        // Final sync of all UI elements to the loaded config
        UpdateAllControls();

        // Start centralized apply worker queue
        StartApplyWorker();

        // Wer beim Beenden ausgeschaltet hatte, will beim Start nicht
        // geblendet werden.
        AppendOverrideNotice();

        // Das eigene Profil auf den Prozess anwenden.
        ApplyProcessQoS(g_config.powerProfile);

        // Steht noch ein deaktiviertes Geraet aus einer frueheren Sitzung
        // offen, wird das gesagt - und zwar hier, nicht erst wenn jemand
        // zufaellig den Energiemanager oeffnet. Ein Geraet, das die App
        // abgeschaltet hat und niemand mehr zuordnet, ist der schlimmste
        // Zustand dieses Werkzeugs.
        {
            std::vector<powermgr::JournalEntry> jr;
            powermgr::JournalLoad(jr);
            if (!jr.empty()) {
                wchar_t buf[256];
                swprintf(buf, 256,
                         L"Energiemanager: %u Geraet(e) sind noch deaktiviert "
                         L"(\"Energie\" \u2192 \"Alles zuruecknehmen\").",
                         (unsigned)jr.size());
                AppendStatus(buf);
            }
        }
        if (!g_skipApplyOnStart) {
            if (g_config.lightsOff) {
                AppendStatus(L"Beleuchtung war ausgeschaltet - bleibt aus");
                std::thread([] { ApplyLightsOff(); }).detach();
            } else {
                RequestApplyColors(true);
            }
        }
        LogDebug("WM_CREATE finished");
        AppendStatus(L"OneClickRGB started");
        break;
    }
    case WM_ERASEBKGND:
        return 1; // Handled, prevent flicker

    case WM_PRINTCLIENT:
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = (msg == WM_PRINTCLIENT) ? (HDC)wParam : BeginPaint(hWnd, &ps);

        // Double buffering to prevent flicker
        RECT rcClient;
        GetClientRect(hWnd, &rcClient);
        HDC hdcMem = CreateCompatibleDC(hdc);
        HBITMAP hbmMem = CreateCompatibleBitmap(hdc, rcClient.right, rcClient.bottom);
        HBITMAP hOldBm = (HBITMAP)SelectObject(hdcMem, hbmMem);

        // Fill background
        HBRUSH bgBrush = CreateSolidBrush(g_currentTheme->bgWindowTop);
        FillRect(hdcMem, &rcClient, bgBrush);
        DeleteObject(bgBrush);

        // Draw modern cards globally
        for (int i = 0; i < g_numCards; i++) {
            g_cards[i].Draw(hdcMem);
        }

        // The log's scrollbar belongs to this window now, so it is drawn with
        // the cards rather than fought over with the system.
        DrawLogScrollbar(hdcMem);

        // Watermark last: on top of the card bodies, but faint enough that the
        // cards keep reading as the surface. Controls that take their
        // background from the parent (FillCtrlBackground -> WM_PRINTCLIENT)
        // pick it up here too, so it does not break at their edges.
        DrawWatermark(hdcMem, rcClient);

        // Blit and cleanup
        BitBlt(hdc, 0, 0, rcClient.right, rcClient.bottom, hdcMem, 0, 0, SRCCOPY);
        SelectObject(hdcMem, hOldBm);
        DeleteObject(hbmMem);
        DeleteDC(hdcMem);

        if (msg == WM_PAINT) EndPaint(hWnd, &ps);
        return 0;
    }

    case WM_MOUSEWHEEL: {
        // Ohne WS_VSCROLL rollt das EDIT nicht mehr von selbst - der Rad-Weg
        // hing am Systembalken, der jetzt weg ist. lParam steht hier in
        // Bildschirm-, nicht in Fensterkoordinaten.
        if (!g_state.hStatus) break;
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        RECT rEdit;
        GetWindowRect(g_state.hStatus, &rEdit);
        RECT rBar = LogScrollbarRect();
        MapWindowPoints(hWnd, NULL, (POINT*)&rBar, 2);
        if (PtInRect(&rEdit, pt) || PtInRect(&rBar, pt)) {
            int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            int lines = -(delta / WHEEL_DELTA) * 3;
            if (lines != 0) {
                SendMessage(g_state.hStatus, EM_LINESCROLL, 0, (LPARAM)lines);
                InvalidateLogScrollbar(hWnd);
            }
            return 0;
        }
        break;
    }

    case WM_LBUTTONDOWN: {
        POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
        RECT bar = LogScrollbarRect();
        if (bar.bottom > bar.top && PtInRect(&bar, pt)) {
            RECT thumb;
            if (LogThumbRect(thumb)) {
                if (PtInRect(&thumb, pt)) {
                    g_logSbDragging = true;
                    g_logSbGrabOffset = pt.y - thumb.top;
                    SetCapture(hWnd);
                } else {
                    // Click beside the thumb pages, like a system scrollbar.
                    int first = 0, visible = 0, total = 0;
                    if (LogScrollMetrics(first, visible, total)) {
                        LogScrollToLine(pt.y < thumb.top ? first - visible
                                                         : first + visible);
                    }
                }
                InvalidateLogScrollbar(hWnd);
            }
            return 0;
        }
        break;
    }

    case WM_MOUSEMOVE: {
        if (!g_logSbDragging) break;
        RECT bar = LogScrollbarRect();
        RECT thumb;
        int first = 0, visible = 0, total = 0;
        if (!LogThumbRect(thumb) || !LogScrollMetrics(first, visible, total)) break;
        int thumbH = thumb.bottom - thumb.top;
        int trackH = (bar.bottom - bar.top) - thumbH;
        int y = GET_Y_LPARAM(lParam) - g_logSbGrabOffset - bar.top;
        if (y < 0) y = 0;
        if (y > trackH) y = trackH;
        int span = total - visible;
        LogScrollToLine(trackH > 0 ? MulDiv(span, y, trackH) : 0);
        InvalidateLogScrollbar(hWnd);
        return 0;
    }

    case WM_LBUTTONUP:
        if (g_logSbDragging) {
            g_logSbDragging = false;
            if (GetCapture() == hWnd) ReleaseCapture();
            InvalidateLogScrollbar(hWnd);
            return 0;
        }
        break;

    case WM_HSCROLL: {
        HWND hSlider = (HWND)lParam;
        UINT scrollCode = LOWORD(wParam);
        if (hSlider == g_state.hSliderR) {
            g_state.red = (uint8_t)SendMessage(hSlider, TBM_GETPOS, 0, 0);
        } else if (hSlider == g_state.hSliderG) {
            g_state.green = (uint8_t)SendMessage(hSlider, TBM_GETPOS, 0, 0);
        } else if (hSlider == g_state.hSliderB) {
            g_state.blue = (uint8_t)SendMessage(hSlider, TBM_GETPOS, 0, 0);
        } else if (hSlider == g_state.hSliderBrightness) {
            g_state.brightness = (uint8_t)SendMessage(hSlider, TBM_GETPOS, 0, 0);
        } else if (hSlider == g_state.hSliderSpeed) {
            g_state.speed = (uint8_t)SendMessage(hSlider, TBM_GETPOS, 0, 0);
        }
        if (g_state.hLabelRVal) {
            wchar_t buf[8]; swprintf(buf, 8, L"%d", g_state.red);
            SetWindowTextW(g_state.hLabelRVal, buf);
        }
        if (g_state.hLabelGVal) {
            wchar_t buf[8]; swprintf(buf, 8, L"%d", g_state.green);
            SetWindowTextW(g_state.hLabelGVal, buf);
        }
        if (g_state.hLabelBVal) {
            wchar_t buf[8]; swprintf(buf, 8, L"%d", g_state.blue);
            SetWindowTextW(g_state.hLabelBVal, buf);
        }
        UpdatePreview();
        // Update hex display
        if (g_state.hEditHex) {
            wchar_t hex[10];
            swprintf(hex, 10, L"#%02X%02X%02X", g_state.red, g_state.green, g_state.blue);
            SetWindowTextW(g_state.hEditHex, hex);
        }
        // Persist immediately when drag ends or auto-apply is disabled
        if (!g_state.autoApply || scrollCode == TB_ENDTRACK || scrollCode == TB_THUMBPOSITION || scrollCode == SB_ENDSCROLL) {
            SaveSettings();
        }
        // Live preview if enabled
        if (g_state.autoApply) {
            KillTimer(hWnd, ID_TIMER_DEBOUNCE);
            SetTimer(hWnd, ID_TIMER_DEBOUNCE, APPLY_DEBOUNCE_MS, NULL);
        }
        break;
    }

    case WM_DRAWITEM: {
        DRAWITEMSTRUCT* dis = (DRAWITEMSTRUCT*)lParam;
        if (!dis) break;

        // Owner-drawn tray menu. It shares this message with the colour
        // preview below, which is an ODT_STATIC control - hence the type test
        // first, before anything looks at CtlID.
        if (dis->CtlType == ODT_MENU) {
            const TrayMenuEntry* e = (const TrayMenuEntry*)dis->itemData;

            HBRUSH bg = CreateSolidBrush(g_currentTheme->groupBodyBg);
            FillRect(dis->hDC, &dis->rcItem, bg);
            DeleteObject(bg);

            if (!e || !e->text) {           // separator: one hairline, no etching
                RECT r = dis->rcItem;
                int y = (r.top + r.bottom) / 2;
                HPEN pen = CreatePen(PS_SOLID, 1, g_currentTheme->border);
                HPEN oldPen = (HPEN)SelectObject(dis->hDC, pen);
                MoveToEx(dis->hDC, r.left + 8, y, NULL);
                LineTo(dis->hDC, r.right - 8, y);
                SelectObject(dis->hDC, oldPen);
                DeleteObject(pen);
                return TRUE;
            }

            bool selected = (dis->itemState & ODS_SELECTED) != 0;
            if (selected) {
                RECT r = dis->rcItem;
                InflateRect(&r, -2, -1);
                HBRUSH sel = CreateSolidBrush(g_currentTheme->bgAccent);
                FillRect(dis->hDC, &r, sel);
                DeleteObject(sel);
            }

            HFONT hOldFont = (HFONT)SelectObject(dis->hDC, TrayMenuFont());
            SetBkMode(dis->hDC, TRANSPARENT);
            SetTextColor(dis->hDC, selected ? g_currentTheme->textOnAccent
                                            : g_currentTheme->textPrimary);
            RECT tr = dis->rcItem;
            tr.left += 12;
            DrawTextW(dis->hDC, e->text, -1, &tr, DT_SINGLELINE | DT_VCENTER | DT_LEFT);
            SelectObject(dis->hDC, hOldFont);
            return TRUE;
        }

        if (dis->CtlID == ID_STATIC_PREVIEW) {
            Gdiplus::Graphics g(dis->hDC);
            g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
            Gdiplus::RectF r(0, 0, (float)(dis->rcItem.right - dis->rcItem.left), (float)(dis->rcItem.bottom - dis->rcItem.top));
            
            float radius = 12.0f;
            Gdiplus::Color color((BYTE)g_state.red, (BYTE)g_state.green, (BYTE)g_state.blue);
            
            // Draw background fill with rounded corners
            DrawRoundedRect(g, r, radius, color, g_mTheme->border, 1.5f);
            
            // Add a subtle inner shadow/depth
            Gdiplus::Color shadowCol(40, 0, 0, 0);
            Gdiplus::Pen shadowPen(shadowCol, 2.0f);
            Gdiplus::GraphicsPath path;
            float d = radius * 2;
            path.AddArc(r.X + 1, r.Y + 1, d, d, 180, 90);
            path.AddLine(r.X + radius + 1, r.Y + 1, r.X + r.Width - radius - 1, r.Y + 1);
            path.AddArc(r.X + r.Width - d - 1, r.Y + 1, d, d, 270, 90);
            g.DrawPath(&shadowPen, &path);
            
            return TRUE;
        }
        break;
    }

    case WM_MEASUREITEM: {
        MEASUREITEMSTRUCT* mis = (MEASUREITEMSTRUCT*)lParam;
        if (!mis || mis->CtlType != ODT_MENU) break;
        const TrayMenuEntry* e = (const TrayMenuEntry*)mis->itemData;
        if (!e || !e->text) {           // separator
            mis->itemWidth = 0;
            mis->itemHeight = 7;
            return TRUE;
        }
        HDC hdc = GetDC(hWnd);
        HFONT hOld = (HFONT)SelectObject(hdc, TrayMenuFont());
        SIZE sz = {};
        GetTextExtentPoint32W(hdc, e->text, (int)wcslen(e->text), &sz);
        SelectObject(hdc, hOld);
        ReleaseDC(hWnd, hdc);
        mis->itemWidth = sz.cx + 24;    // room for the left inset
        mis->itemHeight = sz.cy + 12;
        return TRUE;
    }

    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN: {
        HDC hdcCtrl = (HDC)wParam;
        SetTextColor(hdcCtrl, g_currentTheme->textPrimary);
        // A read-only EDIT is coloured via WM_CTLCOLORSTATIC, not
        // WM_CTLCOLOREDIT. The status log is exactly such a control: with a
        // hollow brush its background is never erased, so every append - and
        // every EM_SCROLLCARET scroll - leaves the previous text standing and
        // the lines pile up on top of each other. Give it the same opaque
        // brush the editable fields get; real STATIC labels keep the
        // transparent treatment so the gradient shows through.
        if ((HWND)lParam == g_state.hStatus) {
            SetBkMode(hdcCtrl, OPAQUE);
            SetBkColor(hdcCtrl, g_currentTheme->groupBodyBg);
            if (!g_hLogBrush) g_hLogBrush = CreateSolidBrush(g_currentTheme->groupBodyBg);
            return (LRESULT)g_hLogBrush;
        }
        SetBkMode(hdcCtrl, TRANSPARENT);
        return (LRESULT)GetStockObject(HOLLOW_BRUSH);
    }
    case WM_CTLCOLOREDIT: {
        HDC hdcCtrl = (HDC)wParam;
        SetTextColor(hdcCtrl, g_currentTheme->textPrimary);
        SetBkMode(hdcCtrl, OPAQUE);
        SetBkColor(hdcCtrl, g_currentTheme->bgControl);
        if (!g_hBgBrush) g_hBgBrush = CreateSolidBrush(g_currentTheme->bgControl);
        return (LRESULT)g_hBgBrush;
    }

    case WM_HOTKEY:
        switch (wParam) {
        case ID_HOTKEY_BLUE: SetPresetColor(0, 34, 255); RequestApplyColors(true); break;
        case ID_HOTKEY_RED: SetPresetColor(255, 0, 0); RequestApplyColors(true); break;
        case ID_HOTKEY_GREEN: SetPresetColor(0, 255, 0); RequestApplyColors(true); break;
        case ID_HOTKEY_WHITE: SetPresetColor(255, 255, 255); RequestApplyColors(true); break;
        case ID_HOTKEY_OFF: ToggleLightsOff(); break;
        }
        break;

    case WM_COMMAND: {
        int id = LOWORD(wParam);
        int code = HIWORD(wParam);

        if (id == ID_BTN_APPLY) {
            // Das Hex-Feld einlesen, wenn es noch den Fokus hat.
            //
            // Die Nachrichtenschleife ruft IsDialogMessage; Enter aktiviert
            // damit den BS_DEFPUSHBUTTON APPLY, OHNE dass das Edit-Feld den
            // Fokus verliert. EN_KILLFOCUS - der einzige Ort, an dem der
            // Hex-Text bisher gelesen wurde - feuert dann nie, und APPLY schickt
            // die vorherige Farbe an die Hardware, waehrend im Feld die neue
            // steht. Ein Klick auf APPLY nimmt dem Feld den Fokus und lief
            // deshalb richtig; nur Enter war betroffen.
            if (g_state.hEditHex && GetFocus() == g_state.hEditHex) {
                wchar_t hex[16];
                GetWindowTextW(g_state.hEditHex, hex, 16);
                ParseHexColor(hex);
                UpdatePreview();
                UpdateSliders();
            }
            CommitStateAndApply(true);
        }
        else if (id == ID_EDIT_HEX && code == EN_KILLFOCUS) {
            wchar_t hex[16];
            GetWindowTextW(g_state.hEditHex, hex, 16);
            ParseHexColor(hex);
            UpdatePreview();
            UpdateSliders();
            // Hex-Änderung speichern
            CommitStateAndApply(false);
        }
        else if (id == ID_COMBO_KB_MODE && code == CBN_SELCHANGE) {
            int sel = (int)SendMessage(g_state.hComboKbMode, CB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < KB_MODE_COUNT) {
                g_state.kbMode = IndexToKbMode(sel);
                CommitStateAndApply(false);
            }
        }
        else if (id == ID_COMBO_EDGE_MODE && code == CBN_SELCHANGE) {
            int sel = (int)SendMessage(g_state.hComboEdgeMode, CB_GETCURSEL, 0, 0);
            if (sel >= 0 && sel < EDGE_MODE_COUNT) {
                g_state.edgeMode = IndexToEdgeMode(sel);
                CommitStateAndApply(false);
            }
        }
        else if (id == ID_CHECK_AURA) { g_state.enableAura = (SendMessage(g_state.hCheckAura, BM_GETCHECK, 0, 0) == BST_CHECKED); CommitStateAndApply(false); }
        else if (id == ID_CHECK_MOUSE) { g_state.enableMouse = (SendMessage(g_state.hCheckMouse, BM_GETCHECK, 0, 0) == BST_CHECKED); CommitStateAndApply(false); }
        else if (id == ID_CHECK_KEYBOARD) { g_state.enableKeyboard = (SendMessage(g_state.hCheckKeyboard, BM_GETCHECK, 0, 0) == BST_CHECKED); CommitStateAndApply(false); }
        else if (id == ID_CHECK_RAM) { g_state.enableRAM = (SendMessage(g_state.hCheckRAM, BM_GETCHECK, 0, 0) == BST_CHECKED); CommitStateAndApply(false); }
        else if (id == ID_CHECK_EDGE) { g_state.enableEdge = (SendMessage(g_state.hCheckEdge, BM_GETCHECK, 0, 0) == BST_CHECKED); CommitStateAndApply(false); }
        else if (id == ID_CHECK_AUTOSTART) {
            g_state.autostart = (SendMessage(g_state.hCheckAutostart, BM_GETCHECK, 0, 0) == BST_CHECKED);
            SetAutoStart(g_state.autostart);
            SaveSettings();
        }
        else if (id == ID_CHECK_MINIMIZE_TRAY) {
            g_state.minimizeToTray = (SendMessage(g_state.hCheckMinimizeTray, BM_GETCHECK, 0, 0) == BST_CHECKED);
            SaveSettings();
        }
        else if (id == ID_CHECK_AUTO_APPLY) {
            g_state.autoApply = (SendMessage(g_state.hCheckAutoApply, BM_GETCHECK, 0, 0) == BST_CHECKED);
            SaveSettings();
        }
        else if (id == ID_BTN_CHANNEL_SETTINGS) {
            // Open integrated Channel Settings dialog
            // Dialog commits through SaveSettings() on OK
            ShowChannelSettingsDialog(hWnd);
            AppendStatus(L"Channel corrections updated");
            CommitStateAndApply(false);
        }
        else if (id == ID_BTN_ASUS_TEST) {
            // Open ASUS Test dialog. It saves its own changes as they happen;
            // there is no read-back for Aura, so no success is claimed here.
            ShowAsusTestDialog(hWnd);
            AppendStatus(L"ASUS-Kanaleinstellungen gespeichert (Hardware nicht r\u00FCcklesbar)");
        }
        else if (id == ID_BTN_POWER_MGR) {
            ShowPowerMgrDialog(hWnd);
        }
        else if (id == ID_BTN_KEY_LAYOUT) {
            // Per-key lighting. The dialog reads the layout from the device and
            // reports only what it read back, so nothing is claimed here.
            ShowKeyLayoutDialog(hWnd);
        }
        else if (id == ID_BTN_HID_RESET) {
            // Manual HID reset and re-apply
            FullHIDReset();
            Sleep(500);
            AppendStatus(L"Re-applying colors...");
            CommitStateAndApply(true);
        }
        else if (id == ID_BTN_SAVE_PROFILE) {
            wchar_t name[64];
            GetWindowTextW(g_state.hComboProfiles, name, 64);
            if (wcslen(name) > 0) {
                SaveProfile(name);      // also makes it the active profile
                RefreshProfileList();
                SaveSettings();         // persist the new lastProfile right away
                UpdateAllControls();    // reselect it in the combo
            }
        }
        else if (id == ID_BTN_LOAD_PROFILE) {
            wchar_t name[64];
            GetWindowTextW(g_state.hComboProfiles, name, 64);
            if (wcslen(name) > 0) {
                if (LoadProfile(name)) {
                    UpdateAllControls();
                    CommitStateAndApply(true);
                } else {
                    AppendStatus(L"Profile load failed");
                }
            }
        }
        // Presets
        else if (id == ID_BTN_PRESET_BLUE) SetPresetColor(0, 34, 255);
        else if (id == ID_BTN_PRESET_RED) SetPresetColor(255, 0, 0);
        else if (id == ID_BTN_PRESET_GREEN) SetPresetColor(0, 255, 0);
        else if (id == ID_BTN_PRESET_CYAN) SetPresetColor(0, 255, 255);
        else if (id == ID_BTN_PRESET_PURPLE) SetPresetColor(128, 0, 255);
        else if (id == ID_BTN_PRESET_WHITE) SetPresetColor(255, 255, 255);
        else if (id == ID_BTN_PRESET_OFF) ToggleLightsOff();
        else if (id == ID_BTN_THEME) {
            // Cycle through themes: Dark -> Light -> Colorblind -> Dark
            int nextTheme = (GetThemeId() + 1) % 3;
            SetTheme(nextTheme);
            SaveAppSettings();

            // Restart application with focus using CreateProcess
            wchar_t exePath[MAX_PATH];
            GetModuleFileNameW(NULL, exePath, MAX_PATH);
            wchar_t cmdLine[MAX_PATH + 64];
            swprintf(cmdLine, MAX_PATH + 64, L"\"%s\" --no-apply --foreground", exePath);

            STARTUPINFOW si = { sizeof(si) };
            si.dwFlags = STARTF_USESHOWWINDOW;
            si.wShowWindow = SW_SHOWNORMAL;
            PROCESS_INFORMATION pi;

            RemoveTrayIcon();
            CreateProcessW(NULL, cmdLine, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi);
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
            PostQuitMessage(0);
        }
        else if (id == ID_BTN_LANG) {
            // Toggle language and restart app (without re-applying colors)
            g_lang = (g_lang == LANG_EN) ? LANG_DE : LANG_EN;
            g_str = (g_lang == LANG_EN) ? &g_strEN : &g_strDE;
            SaveAppSettings();

            // Restart application with focus using CreateProcess
            wchar_t exePath[MAX_PATH];
            GetModuleFileNameW(NULL, exePath, MAX_PATH);
            wchar_t cmdLine[MAX_PATH + 64];
            swprintf(cmdLine, MAX_PATH + 64, L"\"%s\" --no-apply --foreground", exePath);

            STARTUPINFOW si = { sizeof(si) };
            si.dwFlags = STARTF_USESHOWWINDOW;
            si.wShowWindow = SW_SHOWNORMAL;
            PROCESS_INFORMATION pi;

            RemoveTrayIcon();
            CreateProcessW(NULL, cmdLine, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi);
            CloseHandle(pi.hProcess);
            CloseHandle(pi.hThread);
            PostQuitMessage(0);
        }
        // Tray menu
        else if (id == ID_TRAY_SHOW) RestoreFromTray();
        else if (id == ID_TRAY_EXIT) {
            RemoveTrayIcon();
            PostQuitMessage(0);
        }
        else if (id == ID_TRAY_BLUE) { SetPresetColor(0, 34, 255); RequestApplyColors(true); }
        else if (id == ID_TRAY_RED) { SetPresetColor(255, 0, 0); RequestApplyColors(true); }
        else if (id == ID_TRAY_GREEN) { SetPresetColor(0, 255, 0); RequestApplyColors(true); }
        else if (id == ID_TRAY_WHITE) { SetPresetColor(255, 255, 255); RequestApplyColors(true); }
        else if (id == ID_TRAY_OFF) { ToggleLightsOff(); }
        else if (id == ID_TRAY_STANDBY) { SystemStandby(); }
        else if (id == ID_TRAY_SHUTDOWN) {
            if (MessageBoxW(hWnd, L"Are you sure you want to shutdown?", L"Confirm Shutdown", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                SystemShutdown();
            }
        }
        else if (id == ID_TRAY_RESTART) {
            if (MessageBoxW(hWnd, L"Are you sure you want to restart?", L"Confirm Restart", MB_YESNO | MB_ICONQUESTION) == IDYES) {
                SystemRestart();
            }
        }
        break;
    }

    case WM_TRAYICON:
        if (lParam == WM_RBUTTONUP) {
            ShowTrayMenu(hWnd);
        } else if (lParam == WM_LBUTTONDBLCLK) {
            RestoreFromTray();
        }
        break;

    case WM_SYSCOMMAND:
        // Handle minimize button -> minimize to tray if enabled
        if (wParam == SC_MINIMIZE && g_state.minimizeToTray) {
            MinimizeToTray();
            return 0;
        }
        // Handle close button (X) -> minimize to tray if enabled
        if (wParam == SC_CLOSE && g_state.minimizeToTray) {
            MinimizeToTray();
            return 0;
        }
        // All other syscommands go to DefWindowProc
        return DefWindowProc(hWnd, msg, wParam, lParam);

    case WM_CLOSE:
        // This handles programmatic close (not from X button)
        if (g_state.minimizeToTray) {
            MinimizeToTray();
            return 0;
        }
        return DefWindowProc(hWnd, msg, wParam, lParam);

    case WM_APP_STATUS_APPEND: {
        InvalidateLogScrollbar(hWnd);
        std::wstring* msg = (std::wstring*)lParam;
        if (msg) {
            AppendStatus(msg->c_str());
            delete msg;
        }
        return 0;
    }

    case WM_APP_STATUS_CLEAR:
        InvalidateLogScrollbar(hWnd);
        ClearStatus();
        return 0;

    case WM_POWERBROADCAST: {
        // Energiesparmodus betreten. Standby und Ruhezustand melden sich beide
        // hier - unterscheidbar sind sie an dieser Stelle nicht, und sie muessen
        // es auch nicht sein: dunkelschalten ist fuer beide richtig.
        if (wParam == PBT_APMSUSPEND) {
            const ULONGLONG now  = GetTickCount64();
            const ULONGLONG last = g_lastSuspendTick.load();
            if (last && (now - last) < SUSPEND_DEBOUNCE_MS) {
                LogDebug("[power] PBT_APMSUSPEND doppelt innerhalb der Entprellung - ignoriert");
                return TRUE;
            }
            g_lastSuspendTick = now;
            g_suspendSeen     = true;

            ClearStatus();
            AppendStatus(L"Energiesparmodus - Beleuchtung wird ausgeschaltet");
            // Derselbe Weg wie der Aus-Knopf. Mit Frist statt blockierend: haelt
            // gerade ein Apply den Geraetemutex, wuerde ein blockierendes Warten
            // die Nachrichtenschleife anhalten, und Windows gibt einem
            // PBT_APMSUSPEND nur rund zwei Sekunden.
            ApplyLightsOff(1200);
        }
        // Aufwachen. Der EINZIGE verbliebene Ausloeser des HID-Resets.
        else if (wParam == PBT_APMRESUMEAUTOMATIC || wParam == PBT_APMRESUMESUSPEND) {
            g_suspendSeen = true;   // authoritative: we really were suspended
            ScheduleResumeReset(hWnd);
        }
        // Eine registrierte Energieeinstellung hat sich geaendert.
        //
        // Nach pbs->PowerSetting verzweigen, nicht nur nach der Nutzlast: es ist
        // mehr als eine GUID registriert, und die Nutzlast der einen als
        // Display-Zustand der anderen zu lesen waere ein Messfehler, den nichts
        // mehr auffangen kann.
        else if (wParam == PBT_POWERSETTINGCHANGE) {
            const POWERBROADCAST_SETTING* pbs = (const POWERBROADCAST_SETTING*)lParam;
            if (pbs && pbs->DataLength >= 4) {
                const DWORD value = *((const DWORD*)pbs->Data);

                if (IsEqualGUID(pbs->PowerSetting, kGuidConsoleDisplayState)) {
                    // Die erste eintreffende Nachricht ist der einzige Beleg
                    // dafuer, dass die Anmeldung nicht nur angenommen, sondern
                    // auch bedient wird. Mit der alten, um ein Byte verkuerzten
                    // GUID kam hier nie etwas an, obwohl die Anmeldung gelang.
                    static bool s_firstDisplayNotify = true;
                    if (s_firstDisplayNotify) {
                        s_firstDisplayNotify = false;
                        LogDebug("[power] erste Display-Benachrichtigung erhalten "
                                 "- die GUID stimmt");
                    }
                    // Monitor aus/an loest NICHTS mehr aus, es wird nur
                    // protokolliert. Auf diesem Rechner geht der Monitor alle
                    // 15 Minuten aus (powercfg: VIDEOIDLE = 900 s), waehrend
                    // automatischer Standby ganz abgeschaltet ist - Display-an
                    // war hier also nie ein Aufwachen, sondern der Normalfall.
                    LogDebug(value == 0 ? "[power] Display aus"
                           : value == 1 ? "[power] Display an"
                                        : "[power] Display gedimmt");
                }
                else if (IsEqualGUID(pbs->PowerSetting, kGuidSystemAwayMode)) {
                    LogDebug(value ? "[power] Abwesenheitsmodus betreten"
                                   : "[power] Abwesenheitsmodus verlassen");
                }
            }
        }
        return TRUE;
    }

    // Sperren und Entsperren loesen nichts mehr aus.
    //
    // Entsperren war einer von fuenf Wegen zum HID-Reset und der
    // irrefuehrendste: es feuert Sekunden bis Stunden nach dem eigentlichen
    // Aufwachen, und genauso nach einer Mittagspause, in der die Maschine
    // durchgelaufen ist. Was ein Aufwachen ist, sagt PBT_APMRESUME* - und sonst
    // nichts.
    case WM_WTSSESSION_CHANGE: {
        if (wParam == WTS_SESSION_LOCK)        LogDebug("[power] Sitzung gesperrt");
        else if (wParam == WTS_SESSION_UNLOCK) LogDebug("[power] Sitzung entsperrt");
        return TRUE;
    }

    // Herunterfahren und Abmelden. Bisher gar nicht behandelt: die Beleuchtung
    // blieb an, waehrend Standby sie dunkel schaltete - dieselbe Maschine, zwei
    // Ergebnisse. Viele Boards halten die RGB-Schienen in S5 unter Spannung,
    // also bleibt es sichtbar stehen.
    case WM_QUERYENDSESSION:
        // Nicht widersprechen; nur ankuendigen, dass wir gleich aufraeumen.
        return TRUE;

    case WM_ENDSESSION:
        if (wParam) {
            LogDebug("[power] WM_ENDSESSION - Beleuchtung wird ausgeschaltet");
            ApplyLightsOff(1200);
        }
        return 0;

    case WM_TIMER:
        if (wParam == ID_TIMER_RESUME) {
            KillTimer(hWnd, ID_TIMER_RESUME);
            g_resetArmed = false;

            // Laeuft schon einer, wird NEU scharfgestellt statt aufzugeben.
            //
            // Vorher stand die Ruecknahme von g_suspendSeen VOR diesem Test: der
            // Suspend war damit verbraucht, der Reset fand aber nicht statt, und
            // ein neuer war bis zum naechsten echten Standby nicht mehr moeglich.
            // Die Geraete blieben dunkel oder falsch, bis jemand einen Regler
            // anfasste.
            if (g_resetInFlight.load()) {
                g_resetArmed = true;
                SetTimer(hWnd, ID_TIMER_RESUME, 3000, NULL);
                break;
            }

            // Erst jetzt den Suspend verbrauchen - ab hier laeuft der Reset
            // wirklich.
            g_suspendSeen = false;
            if (g_resetInFlight.exchange(true)) break;
            ClearStatus();
            AppendStatus(L"System resumed - resetting RGB...");
            // Off the UI thread: FullHIDReset() sleeps ~800ms and re-enumerates
            // the HID stack. Blocking the pump here lets power events pile up
            // and re-arm this timer over and over.
            std::thread([] {
                FullHIDReset();
                RequestApplyColors(true);
                g_lastResetTick = GetTickCount64();  // cooldown starts at completion
                g_resetInFlight = false;
            }).detach();
        }
        else if (wParam == ID_TIMER_DEBOUNCE) {
            KillTimer(hWnd, ID_TIMER_DEBOUNCE);
            CommitStateAndApply(true);
        }
       
        break;

    case WM_DESTROY:
        // Save window position before exit
        SaveAppSettings();
        StopApplyWorker();
        // Unregister hotkeys
        UnregisterHotKey(hWnd, ID_HOTKEY_BLUE);
        UnregisterHotKey(hWnd, ID_HOTKEY_RED);
        UnregisterHotKey(hWnd, ID_HOTKEY_GREEN);
        UnregisterHotKey(hWnd, ID_HOTKEY_WHITE);
        UnregisterHotKey(hWnd, ID_HOTKEY_OFF);
        UnregisterHotKey(hWnd, ID_HOTKEY_TOGGLE);
        WTSUnRegisterSessionNotification(hWnd);
        // Die Rueckgabewerte wurden bisher weggeworfen, also konnte sich nichts
        // abmelden.
        if (g_hDisplayNotify) { UnregisterPowerSettingNotification(g_hDisplayNotify); g_hDisplayNotify = NULL; }
        if (g_hSuspendNotify) { UnregisterSuspendResumeNotification(g_hSuspendNotify); g_hSuspendNotify = NULL; }
        RemoveTrayIcon();
        FreeWatermarkImage();
        FreeTrayMenuResources();
        if (g_hBgBrush) DeleteObject(g_hBgBrush);
        if (g_hLogBrush) DeleteObject(g_hLogBrush);
        if (g_hCtrlBrush) DeleteObject(g_hCtrlBrush);
        if (g_hBtnBrush) DeleteObject(g_hBtnBrush);
        if (g_hLogoBitmap) DeleteObject(g_hLogoBitmap);
        if (g_pLogoImage) { delete g_pLogoImage; g_pLogoImage = NULL; }
        if (g_hTransparentBrush) DeleteObject(g_hTransparentBrush);
        if (g_hWndBgBrush) { DeleteObject(g_hWndBgBrush); g_hWndBgBrush = NULL; }
        PostQuitMessage(0);
        break;

    default:
        break;
    }
    return DefWindowProc(hWnd, msg, wParam, lParam);
}

// Forward declarations already at top: StaticSubclassProc
LRESULT CALLBACK StaticSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    auto drawStatic = [&](HDC hdc, const RECT& rc) {
        HDC hdcMem = CreateCompatibleDC(hdc);
        HBITMAP hbmMem = CreateCompatibleBitmap(hdc, rc.right - rc.left, rc.bottom - rc.top);
        HBITMAP hOldBm = (HBITMAP)SelectObject(hdcMem, hbmMem);

        FillCtrlBackground(hdcMem, hWnd, rc);

        wchar_t text[256];
        GetWindowTextW(hWnd, text, 256);

        SetBkMode(hdcMem, TRANSPARENT);
        SetTextColor(hdcMem, g_currentTheme->textPrimary);
        HFONT hFont = (HFONT)SendMessage(hWnd, WM_GETFONT, 0, 0);
        HFONT hOldFont = (HFONT)SelectObject(hdcMem, hFont);

        // Alignment comes from the control's own style. Drawing every static
        // DT_LEFT ignored the SS_CENTER of the RGB value labels and the
        // SS_RIGHT of the "Rot"/"Gruen"/"Blau" captions, so a one-digit and a
        // three-digit value started at the same x instead of ending there.
        LONG ssAlign = GetWindowLong(hWnd, GWL_STYLE) & SS_TYPEMASK;
        UINT dtAlign = (ssAlign == SS_CENTER) ? DT_CENTER
                     : (ssAlign == SS_RIGHT)  ? DT_RIGHT
                                              : DT_LEFT;
        RECT rcText = rc;
        DrawTextW(hdcMem, text, -1, &rcText, dtAlign | DT_VCENTER | DT_SINGLELINE);

        SelectObject(hdcMem, hOldFont);
        BitBlt(hdc, 0, 0, rc.right - rc.left, rc.bottom - rc.top, hdcMem, 0, 0, SRCCOPY);
        SelectObject(hdcMem, hOldBm);
        DeleteObject(hbmMem);
        DeleteDC(hdcMem);
    };

    if (uMsg == WM_ERASEBKGND) return 1;
    // A STATIC does not route a text change through WM_PAINT: its own
    // WM_SETTEXT handler takes a DC and draws the new text right away, erasing
    // the background with the brush WM_CTLCOLORSTATIC hands out. The main
    // window hands out HOLLOW_BRUSH there so the gradient shows through - which
    // means nothing erases the old text and every value is drawn on top of its
    // predecessor. Measured on the colour rows (screenshot, 2026-08-31): red
    // stood at 0 and green at 34, both labels showed an unreadable pile of the
    // digits they had gone through.
    //
    // The default handler still runs - it stores the text - and the repaint
    // right behind it goes through drawStatic, which fills the background from
    // the parent before it draws. The pile is therefore gone inside the same
    // call, not at the next WM_PAINT.
    if (uMsg == WM_SETTEXT) {
        LRESULT res = DefSubclassProc(hWnd, uMsg, wParam, lParam);
        InvalidateRect(hWnd, NULL, FALSE);
        UpdateWindow(hWnd);
        return res;
    }
    if (uMsg == WM_PRINTCLIENT) {
        HDC hdc = (HDC)wParam;
        if (!hdc) return 0;
        RECT rc; GetClientRect(hWnd, &rc);
        drawStatic(hdc, rc);
        return 0;
    }
    if (uMsg == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hWnd, &ps);
        RECT rc; GetClientRect(hWnd, &rc);
        drawStatic(hdc, rc);
        EndPaint(hWnd, &ps);
        return 0;
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

LRESULT CALLBACK SliderSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    CustomSliderData* data = (CustomSliderData*)dwRefData;
    ModernSlider& mslider = data->slider;

    auto drawSlider = [&](HDC hdc, const RECT& rc) {
        HDC hdcMem = CreateCompatibleDC(hdc);
        HBITMAP hbmMem = CreateCompatibleBitmap(hdc, rc.right - rc.left, rc.bottom - rc.top);
        HBITMAP hOldBm = (HBITMAP)SelectObject(hdcMem, hbmMem);

        FillCtrlBackground(hdcMem, hWnd, rc);

        mslider.value = (int)SendMessage(hWnd, TBM_GETPOS, 0, 0);
        mslider.rect = {10, 10, rc.right - 10, rc.bottom - 10};
        mslider.Draw(hdcMem);

        BitBlt(hdc, 0, 0, rc.right - rc.left, rc.bottom - rc.top, hdcMem, 0, 0, SRCCOPY);
        SelectObject(hdcMem, hOldBm);
        DeleteObject(hbmMem);
        DeleteDC(hdcMem);
    };

    switch (uMsg) {
        // The trackbar answers TBM_SETPOS by invalidating only the two thumb
        // rectangles - the old position and the new one. drawSlider paints the
        // whole control, but BeginPaint clips it to exactly that update region,
        // so everything between the thumbs keeps its old pixels and the filled
        // part of the track never follows. Measured on the 3.6.0 build via
        // Ctrl+Alt+W: red stood at 255, the label read 255, and the track was
        // empty with the old thumb still sitting at the left end.
        //
        // Dragging never showed this, because the mouse path below invalidates
        // the whole control. This does the same: let the trackbar store the
        // position, then declare the entire client invalid and paint it in one
        // piece.
        case TBM_SETPOS: {
            LRESULT posRes = DefSubclassProc(hWnd, uMsg, wParam, lParam);
            InvalidateRect(hWnd, NULL, FALSE);
            UpdateWindow(hWnd);
            return posRes;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_PRINTCLIENT: {
            HDC hdc = (HDC)wParam;
            if (!hdc) return 0;
            RECT rc;
            GetClientRect(hWnd, &rc);
            drawSlider(hdc, rc);
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hWnd, &ps);
            RECT rc;
            GetClientRect(hWnd, &rc);

            drawSlider(hdc, rc);
            EndPaint(hWnd, &ps);
            return 0;
        }
        case WM_MOUSEMOVE:
        case WM_MOUSELEAVE:
            UpdateHoverFlag(hWnd, mslider.isHovered);
            break;
        case WM_LBUTTONDOWN:
            mslider.isDragging = true;
            InvalidateRect(hWnd, NULL, FALSE);
            break;
        case WM_LBUTTONUP:
        case WM_CAPTURECHANGED:
            // After a drag the cursor is usually still on the knob, so the
            // hover state is recomputed instead of being left where the
            // capture's WM_MOUSELEAVE put it.
            mslider.isDragging = false;
            UpdateHoverFlag(hWnd, mslider.isHovered);
            InvalidateRect(hWnd, NULL, FALSE);
            break;
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

LRESULT CALLBACK BtnCheckboxSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    LONG style = GetWindowLong(hWnd, GWL_STYLE) & BS_TYPEMASK;
    bool isCheckbox = (style == BS_AUTOCHECKBOX || style == BS_CHECKBOX);


    auto drawCustom = [&](HDC hdcTarget, const RECT& rc) {
        HDC hdcMem = CreateCompatibleDC(hdcTarget);
        HBITMAP hbmMem = CreateCompatibleBitmap(hdcTarget, rc.right - rc.left, rc.bottom - rc.top);
        HBITMAP hOldBm = (HBITMAP)SelectObject(hdcMem, hbmMem);

        FillCtrlBackground(hdcMem, hWnd, rc);

        bool isHovered = (bool)GetPropW(hWnd, L"hover");

        if (isCheckbox) {
            ModernCheckbox cb;
            cb.rect = {5, 5, rc.right - 5, rc.bottom - 5};
            GetWindowTextW(hWnd, cb.text, 64);
            cb.isChecked = (SendMessage(hWnd, BM_GETCHECK, 0, 0) == BST_CHECKED);
            cb.isEnabled = IsWindowEnabled(hWnd);
            cb.isHovered = isHovered;
            cb.Draw(hdcMem);
        } else {
            ModernButton btn;
            btn.rect = {5, 5, rc.right - 5, rc.bottom - 5};
            GetWindowTextW(hWnd, btn.text, 64);
            btn.isPressed = (SendMessage(hWnd, BM_GETSTATE, 0, 0) & BST_PUSHED);
            btn.isEnabled = IsWindowEnabled(hWnd);
            btn.isHovered = isHovered;
            btn.isAccent = (GetWindowLong(hWnd, GWLP_ID) == ID_BTN_APPLY);

            int btnId = GetWindowLong(hWnd, GWLP_ID);
            btn.hasCustomGlow = false;
            if (btnId >= ID_BTN_PRESET_BLUE && btnId <= ID_BTN_PRESET_CYAN) {
                // Glow strength of the seven preset buttons, halved on request.
                // DrawGlow scales every ring by this alpha, so 128 instead of
                // 255 is exactly half the opacity at unchanged reach (the
                // radius stays 8 in ModernButton::Draw, so the halo keeps its
                // size and only stops shouting).
                const BYTE GLOW_A = 128;
                btn.hasCustomGlow = true;
                if (btnId == ID_BTN_PRESET_BLUE) btn.customGlowColor = Gdiplus::Color(GLOW_A, 0, 34, 255);
                else if (btnId == ID_BTN_PRESET_RED) btn.customGlowColor = Gdiplus::Color(GLOW_A, 255, 0, 0);
                else if (btnId == ID_BTN_PRESET_GREEN) btn.customGlowColor = Gdiplus::Color(GLOW_A, 0, 255, 0);
                else if (btnId == ID_BTN_PRESET_CYAN) btn.customGlowColor = Gdiplus::Color(GLOW_A, 0, 255, 255);
                else if (btnId == ID_BTN_PRESET_PURPLE) btn.customGlowColor = Gdiplus::Color(GLOW_A, 128, 0, 255);
                else if (btnId == ID_BTN_PRESET_WHITE) btn.customGlowColor = Gdiplus::Color(GLOW_A, 255, 255, 255);
                else if (btnId == ID_BTN_PRESET_OFF) btn.customGlowColor = Gdiplus::Color(GLOW_A, 100, 100, 100);
            }

            btn.Draw(hdcMem);
        }

        BitBlt(hdcTarget, 0, 0, rc.right - rc.left, rc.bottom - rc.top, hdcMem, 0, 0, SRCCOPY);
        SelectObject(hdcMem, hOldBm);
        DeleteObject(hbmMem);
        DeleteDC(hdcMem);
    };

    switch (uMsg) {
        case WM_ERASEBKGND:
            return 1;
        case WM_PRINTCLIENT: {
            HDC hdc = (HDC)wParam;
            if (!hdc) return 0;
            RECT rc;
            GetClientRect(hWnd, &rc);
            drawCustom(hdc, rc);
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hWnd, &ps);
            RECT rc;
            GetClientRect(hWnd, &rc);

            drawCustom(hdc, rc);
            EndPaint(hWnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN:
            if (isCheckbox) {
                SetCapture(hWnd);
                SetPropW(hWnd, L"pressed", (HANDLE)1);
                InvalidateRect(hWnd, NULL, FALSE);
                return 0;
            }
            break;
        case WM_LBUTTONUP:
            if (isCheckbox) {
                RECT rc;
                GetClientRect(hWnd, &rc);
                POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
                bool inside = PtInRect(&rc, pt) != FALSE;

                if (GetCapture() == hWnd) {
                    ReleaseCapture();
                }
                RemovePropW(hWnd, L"pressed");

                if (inside) {
                    LRESULT chk = SendMessage(hWnd, BM_GETCHECK, 0, 0);
                    SendMessage(hWnd, BM_SETCHECK, (chk == BST_CHECKED) ? BST_UNCHECKED : BST_CHECKED, 0);
                    HWND hParent = GetParent(hWnd);
                    if (hParent) {
                        SendMessage(hParent, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(hWnd), BN_CLICKED), (LPARAM)hWnd);
                    }
                }

                UpdateHoverState(hWnd);
                InvalidateRect(hWnd, NULL, FALSE);
                return 0;
            }
            // Push buttons run the click through the default proc, which holds
            // the capture and - this is the part that showed - paints the
            // classic button straight onto the window DC on the way. Nothing
            // invalidates afterwards, so with the pointer held still the grey
            // system button just stayed there. Hence: recompute the hover
            // state, then repaint unconditionally.
            {
                LRESULT r = DefSubclassProc(hWnd, uMsg, wParam, lParam);
                if (IsWindow(hWnd)) {
                    UpdateHoverState(hWnd);
                    InvalidateRect(hWnd, NULL, FALSE);
                    UpdateWindow(hWnd);
                }
                return r;
            }
        case WM_KEYDOWN:
            if (isCheckbox && (wParam == VK_SPACE || wParam == VK_RETURN)) {
                LRESULT chk = SendMessage(hWnd, BM_GETCHECK, 0, 0);
                SendMessage(hWnd, BM_SETCHECK, (chk == BST_CHECKED) ? BST_UNCHECKED : BST_CHECKED, 0);
                HWND hParent = GetParent(hWnd);
                if (hParent) {
                    SendMessage(hParent, WM_COMMAND, MAKEWPARAM(GetDlgCtrlID(hWnd), BN_CLICKED), (LPARAM)hWnd);
                }
                InvalidateRect(hWnd, NULL, FALSE);
                return 0;
            }
            break;
        case WM_CAPTURECHANGED:
            if (isCheckbox) {
                RemovePropW(hWnd, L"pressed");
                UpdateHoverState(hWnd);
                InvalidateRect(hWnd, NULL, FALSE);
                return 0;
            }
            {
                LRESULT r = DefSubclassProc(hWnd, uMsg, wParam, lParam);
                if (IsWindow(hWnd)) {
                    UpdateHoverState(hWnd);
                    InvalidateRect(hWnd, NULL, FALSE);
                    UpdateWindow(hWnd);
                }
                return r;
            }
        case WM_MOUSEMOVE:
        case WM_MOUSELEAVE: {
            LRESULT r = DefSubclassProc(hWnd, uMsg, wParam, lParam);
            if (IsWindow(hWnd)) {
                UpdateHoverState(hWnd);
                InvalidateRect(hWnd, NULL, FALSE);
                UpdateWindow(hWnd);
            }
            return r;
        }
        case WM_SETFOCUS:
        case WM_KILLFOCUS:
        case WM_ENABLE:
        case BM_SETSTATE:
        case BM_SETCHECK: {
            // Same story as the click: the control draws itself for these
            // messages without going through WM_PAINT. The old code invalidated
            // BEFORE letting the default proc run, so the default's drawing was
            // the last thing on screen and survived until the next repaint.
            LRESULT r = DefSubclassProc(hWnd, uMsg, wParam, lParam);
            if (IsWindow(hWnd)) {
                InvalidateRect(hWnd, NULL, FALSE);
                UpdateWindow(hWnd);
            }
            return r;
        }
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

LRESULT CALLBACK ComboSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    auto drawCombo = [&](HDC hdc, const RECT& rc) {
        HDC hdcMem = CreateCompatibleDC(hdc);
        HBITMAP hbmMem = CreateCompatibleBitmap(hdc, rc.right - rc.left, rc.bottom - rc.top);
        HBITMAP hOldBm = (HBITMAP)SelectObject(hdcMem, hbmMem);

        FillCtrlBackground(hdcMem, hWnd, rc);

        ModernCombo combo;
        combo.rect = {0, 0, rc.right, rc.bottom};
        combo.isHovered = (bool)GetPropW(hWnd, L"hover");
        GetWindowTextW(hWnd, combo.selectedText, 128);
        combo.Draw(hdcMem);

        BitBlt(hdc, 0, 0, rc.right - rc.left, rc.bottom - rc.top, hdcMem, 0, 0, SRCCOPY);
        SelectObject(hdcMem, hOldBm);
        DeleteObject(hbmMem);
        DeleteDC(hdcMem);
    };

    switch (uMsg) {
    case WM_ERASEBKGND:
        return 1;
    case WM_PRINTCLIENT: {
        HDC hdc = (HDC)wParam;
        if (!hdc) return 0;
        RECT rc;
        GetClientRect(hWnd, &rc);
        drawCombo(hdc, rc);
        return 0;
    }
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hWnd, &ps);
        RECT rc;
        GetClientRect(hWnd, &rc);

        drawCombo(hdc, rc);
        EndPaint(hWnd, &ps);
        return 0; // Skip native rendering wrapper
    } 
    case WM_CTLCOLOREDIT:
    case WM_CTLCOLORSTATIC: {
        HDC hdc = (HDC)wParam;
        SetTextColor(hdc, RGB(g_mTheme->textPrimary.GetR(), g_mTheme->textPrimary.GetG(), g_mTheme->textPrimary.GetB()));
        SetBkMode(hdc, TRANSPARENT);
        // Use bgControl brush (g_hBgBrush is initialized in WndProc::WM_CTLCOLOREDIT)
        if (!g_hBgBrush) g_hBgBrush = CreateSolidBrush(g_currentTheme->bgControl);
        return (LRESULT)g_hBgBrush;
    }
    case WM_MOUSEMOVE:
        UpdateHoverState(hWnd);
        break;
    case WM_LBUTTONUP:
    case WM_CAPTURECHANGED:
    case WM_SETFOCUS:
    case WM_KILLFOCUS: {
        LRESULT r = DefSubclassProc(hWnd, uMsg, wParam, lParam);
        if (IsWindow(hWnd)) {
            UpdateHoverState(hWnd);
            InvalidateRect(hWnd, NULL, FALSE);
            UpdateWindow(hWnd);
        }
        return r;
    }
    case WM_LBUTTONDOWN: {
        int x = LOWORD(lParam);
        RECT rc; GetClientRect(hWnd, &rc);
        // If click is in the arrow area (right side), toggle dropdown
        if (x > rc.right - 35) {
            BOOL dropped = (BOOL)SendMessage(hWnd, CB_GETDROPPEDSTATE, 0, 0);
            SendMessage(hWnd, CB_SHOWDROPDOWN, !dropped, 0);
            return 0;
        }
        break;
    }
    case WM_MOUSELEAVE:
        UpdateHoverState(hWnd);
        break;
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

// Das Log-Textfeld hat keinen eigenen Scrollbalken mehr; das Rad wird deshalb
// hier auf EM_LINESCROLL umgelegt und der selbst gezeichnete Balken nachgezogen.
LRESULT CALLBACK LogWheelSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    if (uMsg == WM_MOUSEWHEEL) {
        int delta = GET_WHEEL_DELTA_WPARAM(wParam);
        int lines = -(delta / WHEEL_DELTA) * 3;
        if (lines != 0) {
            SendMessage(hWnd, EM_LINESCROLL, 0, (LPARAM)lines);
            HWND hParent = GetParent(hWnd);
            if (hParent) InvalidateLogScrollbar(hParent);
        }
        return 0;
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

LRESULT CALLBACK EditSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    if (uMsg == WM_ERASEBKGND) {
        // Transparent edit requires parent to draw background
        return 1;
    }
    if (uMsg == WM_PAINT) {
        // Standard edit controls don't support true transparency easily without help.
        // But since we handle WM_CTLCOLOREDIT in the parent, native painting works.
        // We just need to make sure we don't accidentally draw native boundaries.
    }
    // No parent invalidation here - it causes full UI flicker on focus changes.
    // Parent painting is already handled via WM_CTLCOLOREDIT.
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

//=============================================================================
// CUSTOM UI SUBCLASSES
//=============================================================================

LRESULT CALLBACK ColorPreviewSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    switch (uMsg) {
    case WM_SETCURSOR:
        SetCursor(LoadCursor(NULL, IDC_HAND));
        return TRUE;
    case WM_LBUTTONDOWN:
        // Der Swatch hat den geloeschten Knopf ID_BTN_PICK_COLOR ersetzt, aber
        // dessen zweite Zeile nicht mitgenommen: der Knopf rief PickColor() UND
        // CommitStateAndApply(). Ohne das schreibt PickColor() nur g_state und
        // die Oberflaeche - die gewaehlte Farbe erreichte weder die Hardware
        // noch config.json, und der Bediener sah eine Farbe, die es nirgends
        // sonst gab.
        //
        // Nur bei tatsaechlicher Auswahl committen: ein abgebrochener Dialog
        // darf keinen Schreibvorgang und keinen Apply ausloesen.
        if (PickColor()) CommitStateAndApply(false);
        return 0;
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}


LRESULT CALLBACK EditBorderSubclassProc(HWND hWnd, UINT uMsg, WPARAM wParam, LPARAM lParam, UINT_PTR uIdSubclass, DWORD_PTR dwRefData) {
    switch (uMsg) {
    case WM_NCPAINT: {
        // Draw modern rounded border — paint ONLY the NC area (4px ring), never the client area
        HDC hdc = GetWindowDC(hWnd);
        RECT rcWin; GetWindowRect(hWnd, &rcWin);
        OffsetRect(&rcWin, -rcWin.left, -rcWin.top);

        // Exclude client area (NC inset = 4px, see WM_NCCALCSIZE) so we do not
        // overdraw the control's content and trigger a recursive repaint
        ExcludeClipRect(hdc, 4, 4, rcWin.right - 4, rcWin.bottom - 4);

        Gdiplus::Graphics g(hdc);
        g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
        Gdiplus::RectF r(0.0f, 0.0f, (float)rcWin.right, (float)rcWin.bottom);

        // Fill corners outside the rounded rect with the parent background colour
        Gdiplus::SolidBrush bgBrush(g_mTheme->bgPrimary);
        g.FillRectangle(&bgBrush, r);

        // Draw the themed rounded border
        DrawRoundedRect(g, r, 6.0f, Gdiplus::Color(0,0,0,0), g_mTheme->border, 1.0f);

        ReleaseDC(hWnd, hdc);
        return 0;
    }
    case WM_NCCALCSIZE:
        if (wParam) {
            NCCALCSIZE_PARAMS* pnc = (NCCALCSIZE_PARAMS*)lParam;
            pnc->rgrc[0].left += 4;
            pnc->rgrc[0].top += 4;
            pnc->rgrc[0].right -= 4;
            pnc->rgrc[0].bottom -= 4;
            return 0;
        }
        break;
    }
    return DefSubclassProc(hWnd, uMsg, wParam, lParam);
}

//=============================================================================
// MAIN
//=============================================================================

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE, LPSTR lpCmdLine, int nCmdShow) {
    LogDebug("WinMain started");

    // Die Messschalter liegen in OneClickRGBMess.exe. Hier still durchzufallen
    // hiesse: Fenster auf, Farben auf die Geraete - wo eine Messung verlangt war.
    if (cli::IsMeasureCommand(lpCmdLine)) {
        LogDebug("measuring switches moved to OneClickRGBMess.exe - nothing was done");
        return 2;
    }

    bool startMinimized = (strstr(lpCmdLine, "--minimized") != nullptr);
    g_skipApplyOnStart  = (strstr(lpCmdLine, "--no-apply") != nullptr);
    g_state.dryRun      = (strstr(lpCmdLine, "--dry-run") != nullptr);
    bool forceForeground = (strstr(lpCmdLine, "--foreground") != nullptr);
    if (g_state.dryRun) LogDebug("[dry-run] active - no device writes will be sent");

    // Initialize GDI+ for PNG loading
    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    Gdiplus::GdiplusStartup(&g_gdiplusToken, &gdiplusStartupInput, NULL);
    LogDebug("GDI+ started");

    // Load saved settings (language, theme)
    LoadAppSettings();
    LogDebug("Settings loaded");
    SyncModernTheme();
    LogDebug("Modern theme synced");

    // Initialize ASUS hardware scan (checks for config changes)
    InitAsusHardware();

    // Full HID reset on startup to ensure proper device state after boot/restart
    if (!g_skipApplyOnStart) {
        FullHIDReset();
    }

    // Init common controls (including tooltips)
    INITCOMMONCONTROLSEX icc = {sizeof(icc), ICC_BAR_CLASSES | ICC_STANDARD_CLASSES};
    InitCommonControlsEx(&icc);

    // Register window class
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    // Hintergrundfarbe direkt aus dem aktiven Theme: verhindert den weißen Blitz
    // ("FOUC") bevor WM_PAINT die dunkle Oberfläche zeichnet.
    if (!g_hWndBgBrush)
        g_hWndBgBrush = CreateSolidBrush(g_currentTheme->bgWindowTop);
    wc.hbrBackground = g_hWndBgBrush;
    wc.lpszClassName = L"OneClickRGBClass";
    wc.hIcon = LoadIcon(hInstance, MAKEINTRESOURCE(101));  // Custom icon from resource
    RegisterClassW(&wc);

    // Standard Windows window - fixed size (no resize handles)
    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;

    // Build window title with version, admin status and dry-run indicator
    // Format: "OneClickRGB v3.5.1 - Complete RGB Control [Admin: ✅]"
    bool isAdmin = IsRunningAsAdmin();
    wchar_t titleSuffix[128];
    swprintf_s(titleSuffix, 128, g_str->windowTitle, isAdmin ? L"\x2705" : L"\x274C");
    swprintf_s(g_windowTitle, 256, L"%s v%s - %s", APP_NAME, APP_VERSION, titleSuffix);
    if (g_state.dryRun) {
        wcscat_s(g_windowTitle, 256, L" [DRY RUN]");
    }

    // Calculate window size to get exact client area
    RECT rc = {0, 0, WINDOW_WIDTH, WINDOW_HEIGHT - TITLEBAR_H};  // Subtract custom titlebar height we're not using
    AdjustWindowRect(&rc, style, FALSE);

    // Create window with saved position
    LogDebug("Creating Window...");
    g_state.hWnd = CreateWindowW(L"OneClickRGBClass", g_windowTitle,
        style,
        g_windowX, g_windowY, rc.right - rc.left, rc.bottom - rc.top,
        NULL, NULL, hInstance, NULL);
    LogDebug("Window Created");

    ApplyThemedTitleBar(g_state.hWnd);

    // The class only carries the large icon; the caption and the Alt-Tab list
    // draw the small one and would otherwise shrink the 32px image themselves.
    {
        HICON hBig = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(101), IMAGE_ICON,
            GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), LR_DEFAULTCOLOR);
        HICON hSmall = (HICON)LoadImageW(hInstance, MAKEINTRESOURCEW(101), IMAGE_ICON,
            GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), LR_DEFAULTCOLOR);
        if (hBig)   SendMessageW(g_state.hWnd, WM_SETICON, ICON_BIG,   (LPARAM)hBig);
        if (hSmall) SendMessageW(g_state.hWnd, WM_SETICON, ICON_SMALL, (LPARAM)hSmall);
        if (!hBig || !hSmall) LogDebug("Fenstericon: LoadImage(101) fehlgeschlagen");
    }

    if (!g_state.hWnd) {
        wchar_t err[256];
        swprintf_s(err, 256, L"CreateWindowW failed! Error: %lu", GetLastError());
        MessageBoxW(NULL, err, L"Error", MB_OK);
        return 1;
    }

    // Energiebenachrichtigungen anmelden.
    //
    // Hier stand eine von Hand getippte GUID mit SIEBEN statt acht Data4-Bytes -
    // das 0xc2 fehlte, der Compiler fuellte den achten mit 0 auf.
    //
    // Wichtig fuer jeden, der das nachprueft: die Anmeldung GELINGT damit
    // trotzdem. RegisterPowerSettingNotification prueft die GUID nicht und gibt
    // ein gueltiges Handle zurueck. Nur ankommen tut nie etwas. A/B gemessen
    // auf diesem Rechner, je 2 s Nachrichten gepumpt:
    //
    //     alte GUID (0xc2 fehlt) -> Anmeldung gelungen, 0 Benachrichtigungen
    //     korrekte GUID          -> Anmeldung gelungen, 1 Benachrichtigung
    //
    // Der PBT_POWERSETTINGCHANGE-Zweig war also toter Code, aber nicht wegen
    // einer fehlgeschlagenen Anmeldung - dieser Erklaerungsversuch war falsch.
    // Deshalb sagt die Statuszeile unten "angemeldet" und nicht "OK": ein
    // Handle ist keine Zustellung. Belegt ist die Zustellung erst, wenn
    // tatsaechlich eine Nachricht eintrifft - und genau das protokolliert der
    // Zweig beim ersten Mal.
    g_hDisplayNotify = RegisterPowerSettingNotification(
        g_state.hWnd, &kGuidConsoleDisplayState, DEVICE_NOTIFY_WINDOW_HANDLE);
    g_hSuspendNotify = RegisterSuspendResumeNotification(
        g_state.hWnd, DEVICE_NOTIFY_WINDOW_HANDLE);

    const BOOL wtsOk = WTSRegisterSessionNotification(g_state.hWnd, NOTIFY_FOR_THIS_SESSION);

    {
        // "angemeldet", nicht "OK": das Handle beweist nur, dass Windows die
        // Anmeldung entgegengenommen hat, nicht dass je eine Nachricht kommt.
        wchar_t line[256];
        swprintf(line, 256,
                 L"Energie-Benachrichtigungen angemeldet: Display %s, Suspend/Resume %s, Sitzung %s",
                 g_hDisplayNotify ? L"ja" : L"NEIN",
                 g_hSuspendNotify ? L"ja" : L"NEIN",
                 wtsOk            ? L"ja" : L"NEIN");
        AppendStatus(line);

        char dbg[224];
        snprintf(dbg, sizeof(dbg),
                 "[power] register display=%s suspend=%s session=%s",
                 g_hDisplayNotify ? "ok" : "FAILED",
                 g_hSuspendNotify ? "ok" : "FAILED",
                 wtsOk            ? "ok" : "FAILED");
        LogDebug(dbg);
    }

    if (startMinimized) {
        MinimizeToTray();
    } else {
        ShowWindow(g_state.hWnd, nCmdShow);
        LogDebug("Window shown");
        // Erzwinge einen vollständigen Repaint aller Child-Controls sofort,
        // bevor DWM den ersten Frame kompostiert → kein FOUC/Flicker.
        RedrawWindow(g_state.hWnd, NULL, NULL,
            RDW_INVALIDATE | RDW_UPDATENOW | RDW_ALLCHILDREN);

        // Force foreground when restarting from theme/language change
        if (forceForeground) {
            // Allow SetForegroundWindow to work by attaching to foreground thread
            DWORD foreThread = GetWindowThreadProcessId(GetForegroundWindow(), NULL);
            DWORD appThread = GetCurrentThreadId();
            if (foreThread != appThread) {
                AttachThreadInput(foreThread, appThread, TRUE);
                BringWindowToTop(g_state.hWnd);
                SetForegroundWindow(g_state.hWnd);
                AttachThreadInput(foreThread, appThread, FALSE);
            } else {
                BringWindowToTop(g_state.hWnd);
                SetForegroundWindow(g_state.hWnd);
            }
        }
    }
    UpdateWindow(g_state.hWnd);

    LogDebug("Entering Message Loop");
    // Message loop with keyboard navigation support
    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0)) {
        // Enable Tab/Arrow key navigation and Enter to activate buttons
        if (!IsDialogMessage(g_state.hWnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
    }

    // Cleanup GDI+
    Gdiplus::GdiplusShutdown(g_gdiplusToken);

    return (int)msg.wParam;
}