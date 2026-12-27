#include "h3/game/command_line.h"

#include <cstring>

namespace h3::game {

namespace {
// The CRT's toupper in the C locale on a sign-extended char: only 'a'..'z' change.
int ToUpper(char c) {
    const int v = c;
    return v >= 'a' && v <= 'z' ? v - ('a' - 'A') : v;
}
}  // namespace

void SetCommandLine(CommandLineState& s, const char* cmdLine) {
    std::memset(s.commandLine, 0, sizeof s.commandLine);
    std::strncpy(s.commandLine, cmdLine, 60);
}

const char* InterpretCommandLine(CommandLineState& s, int32_t& showIntro, const res::TextFile& generalText) {
    bool showUsage = false;
    s.screenScroll = 1;
    s.blackoutPlayer = 1;
    s.mPlayer = 0;
    s.useWaveout = 0;
    s.debugLevel = 0;
    s.noSound = 0;
    s.limitPlayer = 0;
    std::strcpy(s.mapName, generalText.Line(kGeneralTextDefaultMap));
    char* cmd = s.commandLine;
    const int length = int(std::strlen(cmd));
    for (char* p = cmd; *p; ++p) *p = char(ToUpper(*p));  // _strupr
    for (int i = 0; i < length; ++i) {
        if (cmd[i] == ' ' && i + 1 < length && (cmd[i + 1] == '?' || cmd[i + 1] == 'h' || cmd[i + 1] == 'H'))
            showUsage = true;
        if (cmd[i] == '/' && i + 1 < length) {
            switch (ToUpper(cmd[i + 1])) {
            case 'I':
                if (i + 2 < length) showIntro = cmd[i + 2] - '0';
                break;
            case 'N':
                if (i + 8 < length && ToUpper(cmd[i + 2]) == 'W' && ToUpper(cmd[i + 3]) == 'C' &&
                    ToUpper(cmd[i + 4]) == 'G' && ToUpper(cmd[i + 5]) == 'R' && ToUpper(cmd[i + 6]) == 'A' &&
                    ToUpper(cmd[i + 7]) == 'I' && ToUpper(cmd[i + 8]) == 'L')
                    s.cheatMenus = 1;
                break;
            case 'S':
                if (i + 2 < length) s.noSound = '1' - cmd[i + 2];
                break;
            }
        }
    }
    return showUsage ? generalText.Line(kGeneralTextCommandLineHelp) : nullptr;
    // Inlined here: shutDown GOG 0x4f3690 (the caller's: the usage text returned goes to EarlySetupResult::ShutDown)
}

}  // namespace h3::game
