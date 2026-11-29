// The net-leftovers block (re/notes/net-leftovers.md).
// Diff_EventSound: advManager::eventSound GOG 0x4ab410 against h3::adv::EventSoundName (h3/adv/env_sounds.h): every event id from -2
// to 260 (the switch's table covers 2..215), and the mine arm over a guarded and an unguarded record. The image's
// launchSample (GOG 0x59a590, fastcall name, maxTime; channel on the stack) is trapped and records its arguments; the
// image's g_game points at a buffer whose mine vector (+0x4e38c) holds the same records as the port's game. GOG only.
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/advmap_stand.h"
#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/adv/env_sounds.h"
#include "h3/game/startup.h"
#include "h3/net/net_game.h"
#include "h3/save/load_game.h"
#include "h3/map/newmap.h"
#include "test.h"

namespace {

constexpr uint32_t kEventSound = 0x4ab410;    // thiscall advManager::eventSound(eventID, extraInfo)
constexpr uint32_t kLaunchSample = 0x59a590;  // fastcall launchSample(name, maxTime, channel)
constexpr uint32_t kGame = 0x6994e8;          // g_game
constexpr uint32_t kMinesBegin = 0x4e38c;     // game::m_mines' first element pointer
constexpr uint32_t kMineSize = 0x40, kMineGuards = 0x04;

std::vector<std::string> g_log;

void __fastcall RefLaunchSample(const char* name, int32_t maxTime, int32_t channel) {
    g_log.push_back(std::string(name) + " " + std::to_string(maxTime) + " " + std::to_string(channel));
}

}  // namespace

TEST(Diff_EventSound) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    uistand::BytePatch patch(kLaunchSample, uistand::Jump(kLaunchSample, reinterpret_cast<const void*>(&RefLaunchSample)));
    advstand::SavedGlobal savedGame(kGame, 4);

    // Two mine records: 0 unguarded, 1 guarded in its last slot (hasCreatures looks at all seven).
    h3::map::NewMapGame game;
    game.map.map.objects.mines.resize(2);
    game.map.map.objects.mines[1].guards.types[6] = 13;
    game.map.map.objects.mines[1].guards.counts[6] = 5;
    std::vector<uint8_t> mines(2 * kMineSize, 0);
    for (size_t m = 0; m < 2; ++m)
        for (int i = 0; i < 7; ++i) {
            const int32_t t = game.map.map.objects.mines[m].guards.types[i];
            const int32_t c = game.map.map.objects.mines[m].guards.counts[i];
            std::memcpy(&mines[m * kMineSize + kMineGuards + 4 * i], &t, 4);
            std::memcpy(&mines[m * kMineSize + kMineGuards + 28 + 4 * i], &c, 4);
        }
    std::vector<uint8_t> fakeGame(kMinesBegin + 16, 0);
    const uint32_t minesAt = uint32_t(uintptr_t(mines.data()));
    std::memcpy(&fakeGame[kMinesBegin], &minesAt, 4);
    uistand::At<uint32_t>(kGame) = uint32_t(uintptr_t(fakeGame.data()));
    std::vector<uint8_t> adv(0x400, 0);  // the advManager: not read

    int bad = 0, cases = 0, played = 0;
    for (int32_t id = -2; id <= 260 && bad < 10; ++id) {
        for (uint32_t extra = 0; extra < (id == 53 ? 2u : 1u); ++extra) {
            g_log.clear();
            ref::CallThis<void>(kEventSound, static_cast<void*>(adv.data()), id, extra);
            const std::optional<const char*> ours = h3::adv::EventSoundName(game, id, extra);
            std::string mine = !ours ? "refused" : *ours ? std::string(*ours) + " -1 3" : "";
            const std::string theirs = g_log.empty() ? "" : g_log.size() == 1 ? g_log[0] : "several";
            ++cases;
            played += !theirs.empty();
            if (theirs != mine) {
                ++bad;
                test::Fail(__FILE__, __LINE__, "event " + std::to_string(id) + " extra " + std::to_string(extra) +
                                                   ": image '" + theirs + "', port '" + mine + "'");
            }
        }
    }
    // A mine record past the vector: ours refuses (the original reads past it).
    CHECK(!h3::adv::EventSoundName(game, 53, 2).has_value());
    std::printf("  eventSound: %d cases, %d with a sample\n", cases, played);
    CHECK(played > 60);
    CHECK_EQ(bad, 0);
}

// The small wrappers the block claims: combatManager::freeArmies GOG 0x4639e0 calls only
// soundManager::stopAllSamples(1) (GOG 0x599d90, trapped: app/combat.cpp's FreeArmies does the same through the
// playback host); setupCDDrive GOG 0x50c1c0 returns SetupCdDrive()'s value; CNewPlayerUpdateMan's constructor GOG
// 0x57c9b0 zeroes its eight slots and returns this (h3::ui::menu::NewPlayerUpdateMan's empty procs). GOG only.
namespace {
std::vector<int32_t> g_stops;
void __fastcall RefStopAllSamples(void*, void*, int32_t stopMusicToo) { g_stops.push_back(stopMusicToo); }
}  // namespace

TEST(Diff_LeftoverWrappers) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    {
        uistand::BytePatch patch(0x599d90, uistand::Jump(0x599d90, reinterpret_cast<const void*>(&RefStopAllSamples)));
        std::vector<uint8_t> combat(0x100, 0);
        g_stops.clear();
        ref::CallThis<void>(0x4639e0, static_cast<void*>(combat.data()));
        CHECK(g_stops.size() == 1 && g_stops[0] == 1);
    }
    CHECK_EQ(ref::CallCdecl<int32_t>(0x50c1c0), h3::game::SetupCdDrive());
    {
        uint32_t man[9];
        for (uint32_t& w : man) w = 0xcccccccc;
        void* const r = ref::CallThis<void*>(0x57c9b0, static_cast<void*>(man));
        CHECK(r == static_cast<void*>(man));
        bool zero = true;
        for (int i = 0; i < 8; ++i) zero = zero && man[i] == 0;
        CHECK(zero && man[8] == 0xcccccccc);
    }
}

// CNetMsgHandler::copy GOG 0x555150 (the wait's handler swap back: inPopup and the source's getAbortPopupMsg through
// its vtable, here CNetMsgHandlerPause's 0x640f04) against NetMsgHandlerBase::Copy, both handlers' fields afterwards.
TEST(Diff_NetRows_HandlerCopy) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    std::mt19937 r(777);
    int bad = 0;
    uint8_t tokens[8];
    for (int it = 0; it < 64; ++it) {
        uint32_t src[3] = {0x640f04, r() % 2 ? 0u : uint32_t(r() % 256), r() % 3 ? uint32_t(uintptr_t(&tokens[r() % 8])) : 0u};
        uint32_t dst[3] = {0x640f04, uint32_t(r() % 256), uint32_t(r())};
        h3::net::NetMsgHandlerPause os, od;
        os.inPopup = uint8_t(src[1]);
        os.abortPopupMsg = reinterpret_cast<h3::net::NetMsg*>(uintptr_t(src[2]));
        od.inPopup = uint8_t(dst[1]);
        od.abortPopupMsg = reinterpret_cast<h3::net::NetMsg*>(uintptr_t(dst[2]));
        ref::CallThis<void>(0x555150, static_cast<void*>(dst), static_cast<void*>(src));
        od.Copy(os);
        if (uint8_t(dst[1]) != od.inPopup || dst[2] != uint32_t(uintptr_t(od.abortPopupMsg)) ||
            uint8_t(src[1]) != os.inPopup || src[2] != uint32_t(uintptr_t(os.abortPopupMsg))) {
            ++bad;
            test::Fail(__FILE__, __LINE__, "copy " + std::to_string(it));
        }
    }
    CHECK_EQ(bad, 0);
}

// game::loadGame GOG 0x4bf330's file name against h3::save::LoadGamePath: setupOrigData (0x4bf1a0), the gzip file's
// constructor (0x4d6c50: records the name), game::load (0x4bcda0) and the file's destructor (0x4d6d60) trapped, over a
// zeroed scratch game (its pool vectors empty). The received network saves ("RMT..." in any case) and others.
namespace {
std::string g_opened;
void __fastcall RefSetupOrigData(void*, void*) {}
void* __fastcall RefGzOpen(void* self, void*, const char* path, const char*) {
    g_opened = path;
    return self;
}
void __fastcall RefGameLoad(void*, void*, void*) {}
void __fastcall RefGzClose(void*, void*) {}
}  // namespace

TEST(Diff_LoadGamePath) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    uistand::BytePatch p1(0x4bf1a0, uistand::Jump(0x4bf1a0, reinterpret_cast<const void*>(&RefSetupOrigData)));
    uistand::BytePatch p2(0x4d6c50, uistand::Jump(0x4d6c50, reinterpret_cast<const void*>(&RefGzOpen)));
    uistand::BytePatch p3(0x4bcda0, uistand::Jump(0x4bcda0, reinterpret_cast<const void*>(&RefGameLoad)));
    uistand::BytePatch p4(0x4d6d60, uistand::Jump(0x4d6d60, reinterpret_cast<const void*>(&RefGzClose)));
    advstand::SavedGlobal gameOver(0x6972b8, 4);
    const std::string gamesPrefix = reinterpret_cast<const char*>(uintptr_t(0x63e65c));
    std::vector<uint8_t> game(0x50000, 0);
    int remote = 0;
    for (const char* name : {"RMT1RC.BIN", "rmtsc.bin", "RmTx", "RM", "MyGame.GM1", "xRMT.GM2", "RMT"}) {
        g_opened.clear();
        const int r = ref::CallThis<int>(0x4bf330, static_cast<void*>(game.data()), name, 0, 1);
        const std::string ours = h3::save::LoadGamePath(name, gamesPrefix);
        remote += ours.rfind(".\\DATA\\", 0) == 0;
        if (g_opened != ours || r != 1)
            test::Fail(__FILE__, __LINE__, std::string(name) + ": image '" + g_opened + "', port '" + ours + "'");
    }
    CHECK_EQ(remote, 4);
}
