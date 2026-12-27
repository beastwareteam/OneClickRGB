// Die eine Versionsangabe von OneClickRGB.
//
// Quelltext, Windows-Ressource, Installer und Release-Ablauf lesen hier. Wer die
// Version aendert, aendert die drei Zahlen unten und traegt im CHANGELOG den
// Abschnitt nach; tests\pruefe_version.ps1 meldet jede Stelle, die abweicht.
//
// Nur Praeprozessor, denn rc.exe liest diese Datei auch.
#pragma once

#define OCRGB_VERSION_MAJOR 4
#define OCRGB_VERSION_MINOR 1
#define OCRGB_VERSION_PATCH 0

#define OCRGB_TEXT2(x) #x
#define OCRGB_TEXT(x)  OCRGB_TEXT2(x)

#define OCRGB_VERSION_TEXT OCRGB_TEXT(OCRGB_VERSION_MAJOR) "." OCRGB_TEXT(OCRGB_VERSION_MINOR) "." OCRGB_TEXT(OCRGB_VERSION_PATCH)
#define OCRGB_WEIT2(x)     L##x
#define OCRGB_WEIT(x)      OCRGB_WEIT2(x)
#define OCRGB_VERSION_TEXT_W L"" OCRGB_WEIT(OCRGB_TEXT(OCRGB_VERSION_MAJOR)) L"." OCRGB_WEIT(OCRGB_TEXT(OCRGB_VERSION_MINOR)) L"." OCRGB_WEIT(OCRGB_TEXT(OCRGB_VERSION_PATCH))
