// The in-game scenario information window (CScenarioInfoDlg, h3/ui/screens/scenario_info.h) on the screens' stand:
// the image's window (constructor 0x567290) and ours over the same game: random map headers (the name, the
// description, the map's difficulty, the size and an odd one, every victory and loss icon, the teams, the slots a human
// or the computer may take), setups (the seated players, their handicaps, towns from random to Conflux, starting heroes
// or none, every starting bonus, the game's difficulty, every turn duration), the players' names, the starting heroes'
// portraits and names, the local player (the allies' and enemies' flags), a multiplayer game (the handicaps drawn) and
// the video game state (the town header's id); run as doModal runs it with hovers, right clicks on everything (the help
// texts, the team, town, hero and bonus popups) and the end on the button or Escape. The condition texts are
// game::getVictoryConditionText / getLossConditionText's (h3/game; their own test): both sides get the same text (the
// image's functions are replaced by stand-ins). Compared: the screens, the blits, the pointers, the message boxes.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/screen_stand.h"
#include "h3/ui/screens/scenario_info.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::screens;

namespace {

namespace si {  // GOG addresses
constexpr uistand::GogAddr kCtor = 0x567290, kDtor = 0x569800;
constexpr uint32_t kCtorSize = 0x2109;
constexpr uistand::GogAddr kVictoryText = 0x5139e0, kLossText = 0x513800;  // thiscall game::(char* text)
constexpr uint32_t kVideoGameState = 0x69928c;  // ENG: int& g_videoGameState (a pointer to the int); ref::GogOf
constexpr uint32_t kHeader = 0x1f86c, kSetup = 0x1f6a0, kNameString = 0x2d0, kDescriptionString = 0x2e0;
constexpr uint32_t kPlayerName = 0xcc;
}  // namespace si

// Debugging (H3_BLIT_SHOTS + H3_VA_DUMP=dir): both screens at the first blit that differs.
void DumpScreen(const std::vector<uint16_t>& px, const std::string& path) {
    if (px.size() < 800 * 600) return;
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    const uint32_t row = 800 * 3, size = 54 + row * 600;
    uint8_t h[54] = {'B', 'M'};
    std::memcpy(h + 2, &size, 4);
    h[10] = 54, h[14] = 40;
    const int32_t w = 800, hh = -600;
    std::memcpy(h + 18, &w, 4);
    std::memcpy(h + 22, &hh, 4);
    h[26] = 1, h[28] = 24;
    std::fwrite(h, 1, 54, f);
    std::vector<uint8_t> line(row);
    for (int y = 0; y < 600; ++y) {
        for (int x = 0; x < 800; ++x) {
            const uint16_t c = px[size_t(y) * 800 + x];
            line[size_t(x) * 3 + 0] = uint8_t((c & 0x1f) << 3);
            line[size_t(x) * 3 + 1] = uint8_t(((c >> 5) & 0x3f) << 2);
            line[size_t(x) * 3 + 2] = uint8_t(((c >> 11) & 0x1f) << 3);
        }
        std::fwrite(line.data(), 1, row, f);
    }
    std::fclose(f);
}
void DumpFirstDifference(scrstand::Screens& s, int c) {
    const char* dir = std::getenv("H3_VA_DUMP");
    if (!dir) return;
    for (size_t i = 0; i < s.st.refShots.size() && i < s.st.myShots.size(); ++i)
        if (s.st.refShots[i] != s.st.myShots[i]) {
            DumpScreen(s.st.refShots[i], std::string(dir) + "/si" + std::to_string(c) + "_ref.bmp");
            DumpScreen(s.st.myShots[i], std::string(dir) + "/si" + std::to_string(c) + "_my.bmp");
            return;
        }
}

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

char g_victory[1024], g_loss[1024];
void __fastcall FakeVictoryText(void*, void*, char* text) { std::strcpy(text, g_victory); }
void __fastcall FakeLossText(void*, void*, char* text) { std::strcpy(text, g_loss); }

// A VC6 std::string (allocator, pointer, length, capacity) over a buffer of the test's.
void PutString(uint8_t* at, char* text) {
    const uint32_t p = uint32_t(uintptr_t(text)), n = uint32_t(std::strlen(text));
    std::memcpy(at + 4, &p, 4);
    std::memcpy(at + 8, &n, 4);
    std::memcpy(at + 12, &n, 4);
}

std::string RandomText(std::mt19937& r, const scrstand::Screens& s, int words) {
    std::string t;
    const auto& creatures = s.port.db.creatures;
    for (int k = 0; k < words; ++k) {
        if (k) t += r() % 9 == 0 ? "\n" : " ";
        t += creatures[r() % 145].namePlural;
    }
    return t;
}

}  // namespace

TEST(Diff_ScenarioInfoWindow) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    s.st.Patch(si::kVictoryText, uistand::Jump(si::kVictoryText, reinterpret_cast<const void*>(&FakeVictoryText)));
    s.st.Patch(si::kLossText, uistand::Jump(si::kLossText, reinterpret_cast<const void*>(&FakeLossText)));
    // g_smallFont and g_tinyFont (the player rows draw with them; set at the game's start).
    s.st.SetGlobal(uistand::GogAddr(0x698a08), uint32_t(uintptr_t(uistand::Stand::RefGetFont("smalfont.fnt"))));
    s.st.SetGlobal(uistand::GogAddr(0x698a04), uint32_t(uintptr_t(uistand::Stand::RefGetFont("tiny.fnt"))));
    int32_t* videoState = reinterpret_cast<int32_t*>(uintptr_t(uistand::At<uint32_t>(ref::Addr{si::kVideoGameState, 0})));
    const int32_t savedVideoState = videoState ? *videoState : 0;
    uint8_t* refHeader = s.refGame + si::kHeader;
    uint8_t savedStrings[32];
    std::memcpy(savedStrings, refHeader + si::kNameString, 16);
    std::memcpy(savedStrings + 16, refHeader + si::kDescriptionString, 16);
    static char name[128], description[2048];
    std::mt19937 r(0x567290);
    int bad = 0, cases = 0, refused = 0, dialogs = 0, rows = 0, multi = 0, pastRatingCases = 0, pastRatingCompared = 0;
    int pastDurationCases = 0;
    std::map<int, int> refusedAt;  // the port's refusals by source line
    const int n = test::Cases(240);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        h3::map::MapHeader& h = g.map.header;
        auto set8 = [&](size_t off, int v) {
            h.SetU8(off, uint8_t(v));
            refHeader[off] = uint8_t(v);
        };
        set8(0x05, r() % 30 == 0 ? Between(r, 5, 255) : Between(r, 0, 4));
        static const int kSizes[] = {36, 72, 108, 144, 50};
        const int size = kSizes[r() % 5];
        h.SetI32(0x18, size);
        std::memcpy(refHeader + 0x18, &size, 4);
        set8(0x30, r() % 4 == 0 ? 0xff : Between(r, 0, 10));
        set8(0x7c, r() % 3 == 0 ? 0xff : Between(r, 0, 2));
        set8(0x0c, Between(r, 0, 4));
        for (int p = 0; p < 8; ++p) {
            set8(0x0d + size_t(p), Between(r, 0, 3));
            set8(0xa0 + 0x44 * size_t(p), r() % 3 != 0);
            set8(0xa0 + 0x44 * size_t(p) + 1, r() % 3 != 0);
        }
        std::snprintf(name, sizeof name, "%s", RandomText(r, s, Between(r, 1, 4)).c_str());
        std::snprintf(description, sizeof description, "%s", RandomText(r, s, Between(r, 0, 80)).c_str());
        h.name = name;
        h.description = description;
        PutString(refHeader + si::kNameString, name);
        PutString(refHeader + si::kDescriptionString, description);
        std::snprintf(g_victory, sizeof g_victory, "%s", RandomText(r, s, Between(r, 1, 8)).c_str());
        std::snprintf(g_loss, sizeof g_loss, "%s", RandomText(r, s, Between(r, 1, 8)).c_str());

        h3::ui::menu::SetupOptions setup = h3::ui::menu::DefaultSetup();
        namespace st = h3::ui::menu::setup;
        for (int p = 0; p < 8; ++p) {
            setup[st::kPlayerPos + size_t(p)] = uint8_t(r() % 3 == 0 ? -1 : p);
            setup[st::kHandicap + size_t(p)] = uint8_t(r() % 60 == 0 ? 5 : Between(r, 0, 2));
            // In a game the seated players' towns are chosen; a town or bonus frame past the sprites' crashes the
            // image (CSprite::Draw), so the odd values stay out of the bonus: -1 only with another bonus.
            const int town = r() % 15 == 0 ? -1 : Between(r, 0, 8);
            h3::ui::menu::SetSetupI32(setup, st::kAlignment + 4 * size_t(p), town);
            h3::ui::menu::SetSetupI32(setup, st::kStartingHero + 4 * size_t(p),
                                      r() % 3 == 0 ? -1 : Between(r, 0, h3::game::kHeroCount - 1));
            int bonus = r() % 60 == 0 ? 4 : Between(r, 0, 3);
            if (town == -1 && bonus == 2) bonus = 3;
            setup[st::kStartingBonus + size_t(p)] = uint8_t(bonus);
        }
        setup[st::kDifficulty] = uint8_t(r() % 30 == 0 ? 7 : Between(r, 0, 4));
        // QR-F-10, a stream of its own: on a fifth of the cases a difficulty past the rating's five entries: the
        // static words (6..10, 13..127, drawn) or run-time ones (5, 11, 12, negative: refused).
        static std::mt19937 pastRating(0xd1ff10);
        bool pastRatingCase = false;
        if (pastRating() % 5 == 0) {
            static const int8_t kPast[] = {6, 8, 10, 13, 14, 50, 100, 127, 5, 11, 12, -1, -128};
            setup[st::kDifficulty] = uint8_t(kPast[pastRating() % (sizeof kPast)]);
            pastRatingCase = true;
            ++pastRatingCases;
        }
        setup[st::kTurnDuration] = uint8_t(Between(r, 0, 10));
        std::memcpy(s.refGame + si::kSetup, setup.data(), setup.size());
        for (int p = 0; p < 8; ++p) {
            std::snprintf(g.players[size_t(p)].name.data(), g.players[size_t(p)].name.size(), "%s",
                          s.port.db.creatures[r() % 145].nameSingular.c_str());
            std::memcpy(s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * size_t(p) + si::kPlayerName,
                        g.players[size_t(p)].name.data(), g.players[size_t(p)].name.size());
        }
        for (auto& hero : g.heroes) hero.picture = uint8_t(r() % 10 == 0 ? Between(r, 0, 155) : hero.id);
        const int local = int(r() % 8);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        for (auto& pl : g.players) pl.human = 0;
        g.players[size_t(local)].human = 1;  // getLocalPlayerGamePos of a hot-seat game: the net position, a human
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        s.FillNewFrom(si::kCtor, si::kCtor + si::kCtorSize);

        ScenarioInfoData data;
        data.header = &h;
        data.setup = &setup;
        data.victoryText = g_victory;
        data.lossText = g_loss;
        data.videoGameState = Between(r, 0, 3);
        data.multiplayer = r() % 3 == 0;
        if (videoState) *videoState = data.videoGameState;
        uistand::At<uint32_t>(scrstand::g::kNetProtocol) = data.multiplayer ? 3 : 0;
        multi += data.multiplayer;

        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        static const int kTargets[][4] = {{173, 124, 48, 32}, {249, 124, 48, 32}, {325, 124, 48, 32}, {453, 396, 310, 25},
                                          {55, 84, 332, 36},  {411, 429, 334, 70}, {419, 21, 320, 50}, {0, 0, 763, 585},
                                          {581, 529, 166, 40}, {503, 450, 160, 46}};
        for (int i = Between(r, 0, 12); i > 0; --i) {
            const int* t = kTargets[r() % 10];
            Message m;
            m.codeX = m.mouseX = 18 + t[0] + Between(r, 0, t[2] - 1);
            m.codeY = m.mouseY = 7 + t[1] + (t[0] < 400 && t[1] == 124 ? 50 * Between(r, 0, 7) : 0) + Between(r, 0, t[3] - 1);
            m.id = kMsgMouseMove;
            s.Post(m);
            if (r() % 2) {
                m.id = kMsgRightDown;
                s.Post(m);
                m.id = kMsgRightUp;
                s.Post(m);
            } else if (r() % 4 == 0) {
                m.id = kMsgLeftDown;
                s.Post(m);
                m.id = kMsgLeftUp;
                s.Post(m);
            }
        }
        s.escapeWhenDone = true;
        s.escapeAlsoRightUp = true;
        s.returnIsMouseY = true;
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        std::vector<uint8_t> window(0x400, 0);
        ref::CallThis<void*>(si::kCtor, static_cast<void*>(window.data()));
        s.RunRef(window.data(), 400);
        ref::CallThis<void>(si::kDtor, static_cast<void*>(window.data()));
        s.FillNewFrom(0, 0);
        uistand::g_clock = clock0;
        s.world.refused = false;
        s.world.hotseat = data.multiplayer;
        {
            ScenarioInfoDlg mine(s.world, data);
            s.RunMine(mine, 400);
        }
        for (int p = 0; p < 8; ++p) rows += int8_t(setup[st::kPlayerPos + size_t(p)]) >= 0;
        ++cases;
        dialogs += int(s.refDialogs.size()) + int(s.st.refHelp.size());
        const std::string d = s.Compare();
        // TH-F13, a stream of its own: a save's turn-duration byte outside 0..10 makes the constructor read past
        // g_turnDurationText's 11 pointers (GOG 0x69fb44: unknown memory); ours must refuse (the image is not run).
        static std::mt19937 durationPast(0x567290);
        if (durationPast() % 8 == 0) {
            const bool wasRefused = s.world.refused;
            const int wasAt = s.world.refusedAt;
            static const int8_t kPast[] = {11, 12, 64, 127, -1, -128};
            const uint8_t saved = setup[st::kTurnDuration];
            setup[st::kTurnDuration] = uint8_t(kPast[durationPast() % (sizeof kPast)]);
            s.world.refused = false;
            { ScenarioInfoDlg hacked(s.world, data); }
            if (!s.world.refused && bad++ < 8)
                test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": TH-F13 turn duration " +
                                                   std::to_string(int8_t(setup[st::kTurnDuration])) + " not refused");
            ++pastDurationCases;
            setup[st::kTurnDuration] = saved;
            s.world.refused = wasRefused;
            s.world.refusedAt = wasAt;
        }
        if (s.Refused()) {
            ++refusedAt[s.world.refusedAt];
            ++refused;
            continue;
        }
        pastRatingCompared += pastRatingCase;
        if (!d.empty()) DumpFirstDifference(s, c);
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    std::memcpy(refHeader + si::kNameString, savedStrings, 16);
    std::memcpy(refHeader + si::kDescriptionString, savedStrings + 16, 16);
    if (videoState) *videoState = savedVideoState;
    uistand::At<uint32_t>(scrstand::g::kNetProtocol) = 0;
    std::printf("  %d windows (%d not reproduced, %d multiplayer), %d player rows, %d message boxes and help popups\n",
                cases, refused, multi, rows, dialogs);
    for (const auto& e : refusedAt) std::printf("    refused at scenario_info.cpp:%d: %d\n", e.first, e.second);
    std::printf("  QR-F-10: %d with a difficulty past the rating's entries (%d compared)\n", pastRatingCases,
                pastRatingCompared);
    std::printf("  TH-F13: %d turn durations past the 11 texts refused\n", pastDurationCases);
    CHECK(pastDurationCases > 0);
    CHECK(cases > 0 && refused < cases);
    CHECK(pastRatingCompared > 0);
    CHECK_EQ(bad, 0);
}
