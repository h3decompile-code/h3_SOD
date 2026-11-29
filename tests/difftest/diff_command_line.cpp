// Command line diff test (h3/game/command_line.h): interpretCommandLine 0x4f0690 against the port on random and
// hand-written command lines. The image's general text pointer is pointed at a stand-in object whose line array holds
// the port's TextFile lines; shutDown is patched to record its message and return. Compared: the upper-cased command
// line, the map name, every global the function writes, showIntro and the usage message.
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/game/command_line.h"
#include "test.h"

namespace {
namespace a {
constexpr ref::Addr kInterpret = {0x4f0d20, 0x4f0a40};  // fastcall() -> int
constexpr ref::Addr kShutDown = {0x4f3d20, 0x4f3a40};   // fastcall(const char* message)
constexpr ref::Addr kCommandLine = {0x699610, 0x698638};
constexpr ref::Addr kMapName = {0x699430, 0x698458};
constexpr ref::Addr kScreenScroll = {0x6783d8, 0x6773f8};
constexpr ref::Addr kBlackoutPlayer = {0x69942c, 0x698454};
constexpr ref::Addr kMPlayer = {0x6995a0, 0x6985c8};  // u8
constexpr ref::Addr kUseWaveout = {0x698a88, 0x697aa8};
constexpr ref::Addr kDebugLevel = {0x698a18, 0x697a38};
constexpr ref::Addr kNoSound = {0x6992e0, 0x698308};
constexpr ref::Addr kLimitPlayer = {0x699540, 0x698568};
constexpr ref::Addr kCheatMenus = {0x698a84, 0x697aa4};
constexpr ref::Addr kShowIntro = {0x699410, 0x698438};
constexpr ref::Addr kGeneralText = {0x6a5dc4, 0x6a4ddc};  // H3TextFile*: +0x20 -> char* lines[]
}  // namespace a

uint8_t* At(uint32_t va) { return reinterpret_cast<uint8_t*>(uintptr_t(va)); }
int32_t Get(uint32_t va) {
    int32_t v;
    std::memcpy(&v, At(va), 4);
    return v;
}
void Put(uint32_t va, int32_t v) { std::memcpy(At(va), &v, 4); }

const char* g_shutDownMessage = nullptr;
int g_shutDowns = 0;
void __fastcall RecordShutDown(const char* message) {
    g_shutDownMessage = message;
    ++g_shutDowns;
}

std::string RandomCommandLine(std::mt19937& rng) {
    static const char kPieces[][12] = {"/nwcgrail", "/NWCGRAIL", "/NwCgRaIl", "/nwcgrai", " -h", " ?", " h", " H",
                                       "/i0", "/I1", "/i9", "/s0", "/S1", "/s", "/i", "/n", "/", " ", "\\h",
                                       "x.h3m", "/sx", "/Iz"};
    std::string s;
    const int parts = int(rng() % 8);
    for (int i = 0; i < parts; ++i) {
        if (rng() % 3) {
            s += kPieces[rng() % (sizeof kPieces / sizeof kPieces[0])];
        } else {
            const int n = int(rng() % 6);
            for (int k = 0; k < n; ++k) {
                const uint32_t r = rng() % 10;
                s += r < 6 ? char('a' + rng() % 26) : r < 8 ? char(' ' + rng() % 95) : char(0x80 + rng() % 0x7f);
            }
        }
    }
    return s;
}

}  // namespace

TEST(Diff_CommandLine) {
    // The port's general text: 450 lines, line 101 and line 444 replaced per case through the stand-in's array.
    std::string file;
    for (int i = 0; i < 450; ++i) file += "line " + std::to_string(i) + "\r\n";
    h3::res::TextFile text;
    text.Parse(reinterpret_cast<const uint8_t*>(file.data()), file.size());
    CHECK_EQ(int(text.Count()), 450);
    std::vector<const char*> lines(450);
    for (size_t i = 0; i < lines.size(); ++i) lines[i] = text.Line(i);
    uint8_t standIn[0x30] = {};
    const uint32_t linesVa = uint32_t(uintptr_t(lines.data()));
    std::memcpy(standIn + 0x20, &linesVa, 4);
    const int32_t savedText = Get(a::kGeneralText);
    Put(a::kGeneralText, int32_t(uintptr_t(standIn)));
    uint8_t savedEntry[5];
    std::memcpy(savedEntry, At(a::kShutDown), 5);
    {
        uint8_t* p = At(a::kShutDown);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(&RecordShutDown) - (uint32_t(a::kShutDown) + 5));
        p[0] = 0xE9;
        std::memcpy(p + 1, &rel, 4);
    }
    const uint32_t ints[] = {a::kScreenScroll, a::kBlackoutPlayer, a::kUseWaveout, a::kDebugLevel, a::kNoSound,
                             a::kLimitPlayer, a::kCheatMenus, a::kShowIntro};
    std::vector<int32_t> savedInts;
    for (uint32_t va : ints) savedInts.push_back(Get(va));
    const uint8_t savedMPlayer = *At(a::kMPlayer);
    const std::vector<uint8_t> savedCommandLine(At(a::kCommandLine), At(a::kCommandLine) + 61);
    const std::vector<uint8_t> savedMapName(At(a::kMapName), At(a::kMapName) + 256);

    std::mt19937 rng(4210);
    const int cases = test::Cases(20000);
    int bad = 0, usage = 0, cheats = 0, intros = 0;
    for (int n = 0; n < cases && bad < 5; ++n) {
        const std::string cmd = n == 0 ? "" : RandomCommandLine(rng);
        h3::game::CommandLineState s;
        h3::game::SetCommandLine(s, cmd.c_str());
        // Random starting globals on both sides.
        for (char& c : s.mapName) c = char(rng());
        s.screenScroll = int32_t(rng());
        s.blackoutPlayer = int32_t(rng());
        s.mPlayer = uint8_t(rng());
        s.useWaveout = int32_t(rng());
        s.debugLevel = int32_t(rng());
        s.noSound = int32_t(rng());
        s.limitPlayer = int32_t(rng());
        s.cheatMenus = int32_t(rng() % 2);
        int32_t showIntro = int32_t(rng() % 3);
        std::string mapLine = "map";
        for (int k = int(rng() % 200); k > 0; --k) mapLine += char('A' + rng() % 26);
        lines[h3::game::kGeneralTextDefaultMap] = mapLine.c_str();
        const std::string help = "usage " + std::to_string(n);
        lines[h3::game::kGeneralTextCommandLineHelp] = help.c_str();
        // The port reads its TextFile: put the same strings there by pointing the array at copies kept alive here.
        h3::res::TextFile caseText;
        {
            std::string f;
            for (int i = 0; i < 450; ++i) {
                f += i == h3::game::kGeneralTextDefaultMap ? mapLine
                     : i == h3::game::kGeneralTextCommandLineHelp ? help
                                                                   : "line " + std::to_string(i);
                f += "\r\n";
            }
            caseText.Parse(reinterpret_cast<const uint8_t*>(f.data()), f.size());
        }
        std::memcpy(At(a::kCommandLine), s.commandLine, sizeof s.commandLine);
        std::memcpy(At(a::kMapName), s.mapName, sizeof s.mapName);
        const int32_t values[] = {s.screenScroll, s.blackoutPlayer, s.useWaveout, s.debugLevel, s.noSound,
                                  s.limitPlayer, s.cheatMenus, showIntro};
        for (size_t i = 0; i < sizeof ints / sizeof ints[0]; ++i) Put(ints[i], values[i]);
        *At(a::kMPlayer) = s.mPlayer;
        g_shutDownMessage = nullptr;
        g_shutDowns = 0;

        const int theirResult = ref::CallFast<int>(a::kInterpret);
        const char* ourMessage = h3::game::InterpretCommandLine(s, showIntro, caseText);

        const int32_t ours[] = {s.screenScroll, s.blackoutPlayer, s.useWaveout, s.debugLevel, s.noSound,
                                s.limitPlayer, s.cheatMenus, showIntro};
        bool same = theirResult == 1 && std::memcmp(At(a::kCommandLine), s.commandLine, sizeof s.commandLine) == 0 &&
                    std::memcmp(At(a::kMapName), s.mapName, sizeof s.mapName) == 0 && *At(a::kMPlayer) == s.mPlayer &&
                    g_shutDowns == (ourMessage ? 1 : 0) &&
                    (!ourMessage || std::strcmp(ourMessage, g_shutDownMessage) == 0);
        for (size_t i = 0; i < sizeof ints / sizeof ints[0]; ++i) same = same && Get(ints[i]) == ours[i];
        usage += ourMessage != nullptr;
        cheats += s.cheatMenus && !values[6];
        intros += showIntro != values[7];
        if (!same && bad++ < 5) test::Fail(__FILE__, __LINE__, "case " + std::to_string(n) + ": \"" + cmd + "\"");
    }

    std::memcpy(At(a::kShutDown), savedEntry, 5);
    Put(a::kGeneralText, savedText);
    for (size_t i = 0; i < savedInts.size(); ++i) Put(ints[i], savedInts[i]);
    *At(a::kMPlayer) = savedMPlayer;
    std::memcpy(At(a::kCommandLine), savedCommandLine.data(), savedCommandLine.size());
    std::memcpy(At(a::kMapName), savedMapName.data(), savedMapName.size());
    std::printf("  %d command lines: %d usage messages, %d cheat menus turned on, %d intro changes\n", cases, usage,
                cheats, intros);
    CHECK_EQ(bad, 0);
}
