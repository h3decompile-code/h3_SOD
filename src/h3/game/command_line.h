#pragma once
// interpretCommandLine 0x4f0690 (ENG HD 0x4f0d20, RUS 0x4f0a40), the last gate of earlySetup (homm3-decomp src/kb.cpp).
// WinMain copies at most 60 bytes of lpCmdLine into g_commandLine 0x6995c0 (char[61]); this function upper-cases it in
// place (the CRT's _strupr, C locale: only a-z) and scans it once:
//   ' ' followed by '?', 'h' or 'H'  -> the usage message (genrltxt line 444) via shutDown;
//   "/I<c>"                          -> showIntro = c - '0';
//   "/S<c>"                          -> noSound = '1' - c;
//   "/NWCGRAIL"                      -> the cheat menus.
// Every read is guarded by the length; the switch letters go through the CRT's toupper. The result is always 1.
#include <cstdint>

#include "h3/res/text.h"

namespace h3::game {

struct CommandLineState {
    char commandLine[61]{};  // g_commandLine 0x6995c0
    char mapName[256]{};     // g_mapName 0x6993e0: genrltxt line 101 (the default scenario name)
    int32_t screenScroll = 0;    // 0x6783d8
    int32_t blackoutPlayer = 0;  // 0x6993dc
    uint8_t mPlayer = 0;         // 0x699550
    int32_t useWaveout = 0;      // 0x698a38
    int32_t debugLevel = 0;      // 0x6989c8
    int32_t noSound = 0;         // 0x699290
    int32_t limitPlayer = 0;     // 0x6994f0
    int32_t cheatMenus = 0;      // 0x698a34 (not reset here)
};

constexpr int kGeneralTextDefaultMap = 101;
constexpr int kGeneralTextCommandLineHelp = 444;

// WinMain: memset(g_commandLine, 0, 61); strncpy(g_commandLine, cmdLine, 60).
void SetCommandLine(CommandLineState& s, const char* cmdLine);

// Returns the usage text the original passes to shutDown (which does not return), or nullptr. showIntro is
// g_showIntro 0x6993c0 (Prefs::showIntro).
const char* InterpretCommandLine(CommandLineState& s, int32_t& showIntro, const res::TextFile& generalText);

}  // namespace h3::game
