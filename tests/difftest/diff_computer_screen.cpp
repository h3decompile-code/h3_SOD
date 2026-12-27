// The hot-seat handover screen and the computer's turn screen (src/h3/ui/advmap/computer_screen.h) on the screens'
// stand (screen_stand.h): the image's TAdventureMapWindow and ours are built over the same random game (as
// Diff_AdvWindow builds them), then get the same random calls of game::waitForPlayer 0x4ca840, showComputerScreen
// 0x4ca5b0, cancelComputerScreen 0x4ca530 and showHeroesLogo 0x4ca780 (directly too, with the network popup's arms:
// g_remoteOn, g_dPlay, CDPlayHeroes::getNetMsgHandler 0x5537a0 and its m_inPopup) under random g_blackoutPlayer,
// g_numHumanPlayers, g_remoteOn, "Blackout Computer", current and local players. The map drawing (completeDraw
// 0x40f870), the radar (updateRadar 0x413790), advManager::updateScreen 0x40f270 and the sounds (stopMP3 0x59b010,
// loadPlaySample 0x59a470, waitEndSample 0x59a4c0) are recorded on both sides with the globals they would read
// (g_completeDrawAllCells, the current player's local flag); they are diff-tested elsewhere (Diff_AdvMap,
// Diff_AdvMapControl). Compared after each call: the screens, the blits, the pointers, the message boxes with all
// their arguments, the records, g_completeDrawEnabled, the bottom view state, heroLogoShowing, the current player's
// local flag and m_playSounds.
#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/hero_stand.h"
#include "difftest/screen_stand.h"
#include "h3/ui/advmap/adv_view.h"
#include "h3/ui/advmap/computer_screen.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::advmap;

namespace {

namespace cs {  // GOG addresses
constexpr uistand::GogAddr kWaitForPlayer = 0x4ca840, kShowComputer = 0x4ca5b0, kCancelComputer = 0x4ca530;
constexpr uistand::GogAddr kShowLogo = 0x4ca780, kAdvCtor = 0x401510, kAdvDtor = 0x402b10, kDrawWindow = 0x5ff020;
constexpr uistand::GogAddr kUpdateScreen = 0x602bd0, kUpdBottomView = 0x415de0, kOverride = 0x415d60;
constexpr uistand::GogAddr kCompleteDraw = 0x40f870, kUpdateRadar = 0x413790, kAdvUpdateScreen = 0x40f270;
constexpr uistand::GogAddr kStopMp3 = 0x59b010, kLoadPlaySample = 0x59a470, kWaitEndSample = 0x59a4c0;
constexpr uistand::GogAddr kGetNetMsgHandler = 0x5537a0, kHeroQuickView = 0x416590, kTownQuickView = 0x4167a0;
constexpr uistand::GogAddr kLaunchSample = 0x59a590, kSendChat = 0x5547c0, kCheatCode = 0x402450;
constexpr uistand::GogAddr kAdvManager = 0x699268, kSoundManager = 0x6993c4, kDPlay = 0x69d808, kConfig = 0x698758;
constexpr uistand::GogAddr kBlackoutComputer = 0x698790, kBlackoutPlayer = 0x6993dc, kNumHumans = 0x699274;
constexpr uistand::GogAddr kRemoteOn = 0x69954c, kCompleteDrawEnabled = 0x6989c0, kCompleteDrawAllCells = 0x699538;
constexpr uistand::GogAddr kCurrentPlayer = 0x69ccb0, kLastHover = 0x65f228, kLastLevel = 0x65f234, kLastImage = 0x65f240;
constexpr uistand::GogAddr kGoSolo = 0x691209, kVisibilityBit = 0x69ccbc;
constexpr uint32_t kGameTeams = 0x1f879, kGameDead = 0x1f636;
constexpr int kPlaySounds = 0x84, kLogoShowing = 0x38c;
}  // namespace cs

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }
template <class T>
T Rd(const uint8_t* p, int off) {
    T v;
    std::memcpy(&v, p + off, sizeof v);
    return v;
}
void Wr32(uint8_t* p, int off, uint32_t v) { std::memcpy(p + off, &v, 4); }
std::string Fmt(const char* f, int a, int b = 0, int c = 0, int d = 0, int e = 0) {
    char buf[128];
    std::snprintf(buf, sizeof buf, f, a, b, c, d, e);
    return buf;
}

// The records of both sides.
std::vector<std::string>* g_refLog = nullptr;
uint8_t g_handler[8] = {};  // CNetMsgHandler: m_inPopup at +4
bool g_handlerNull = false;
constexpr uint64_t kSample = 0x1234567890abcdefull;

uint8_t RefCurrentLocal() {
    const uint8_t* p = reinterpret_cast<const uint8_t*>(uintptr_t(uistand::At<uint32_t>(cs::kCurrentPlayer)));
    return p ? p[0xe1] : 0;
}
void __fastcall RecCompleteDraw(void*, void*, int force) {
    g_refLog->push_back(Fmt("completeDraw %d allCells %d local %d", force, uistand::At<int32_t>(cs::kCompleteDrawAllCells),
                            RefCurrentLocal()));
}
void __fastcall RecUpdateRadar(void*, void*, int a, int b, int c, int d, int e) {
    g_refLog->push_back(Fmt("updateRadar %d %d %d %d %d", a & 0xff, b & 0xff, c & 0xff, d & 0xff, e & 0xff));
}
void __fastcall RecAdvUpdateScreen(void*, void*, int a, int b) {
    g_refLog->push_back(Fmt("advUpdateScreen %d %d allCells %d local %d", a & 0xff, b & 0xff,
                            uistand::At<int32_t>(cs::kCompleteDrawAllCells), RefCurrentLocal()));
}
void __fastcall RecStopMp3(void*, void*) { g_refLog->push_back("stopMP3"); }
uint64_t __fastcall RecLoadPlaySample(const char* name) {
    g_refLog->push_back(std::string("loadPlaySample ") + name);
    return kSample;
}
void __fastcall RecWaitEndSample(int time, int, uint32_t lo, uint32_t hi) {
    g_refLog->push_back(Fmt("waitEndSample %d %d", int(lo == uint32_t(kSample & 0xffffffffu) && hi == uint32_t(kSample >> 32)), time));
}
void* __fastcall RecGetNetMsgHandler(void*, void*) { return g_handlerNull ? nullptr : g_handler; }
void __fastcall RecQuick(void*, void*, int, int, int, int) {}
void __fastcall RecSendChat(const char*, int) {}
void __fastcall RecLaunchSample(const char*, int, int) {}

class Host : public AdvWindowHost {
public:
    void HeroQuickView(int, int, int, bool) override {}
    void TownQuickView(int, int, int, bool) override {}
    bool QuestActive(int) override { return false; }
    void LaunchSample(const char*, int, int) override {}
    void CheckCheatCode(std::string&) override {}
    void SendChat(const char*, int) override {}
};

h3::game::HeroState RandomHero(std::mt19937& r, int id, int owner, const scrstand::PortData& d) {
    h3::game::HeroState h;
    h.id = id;
    h.owner = int8_t(owner);
    std::strncpy(h.name, d.db.heroes[size_t(id)].name.c_str(), sizeof h.name - 1);
    h.heroClass = int32_t(r() % h3::game::kHeroClassCount);
    h.picture = uint8_t(r() % h3::game::kHeroCount);
    h.movement = r() % 5 == 0 ? 0 : Between(r, 0, 3200);
    h.maxMovement = Between(r, 1000, 2500);
    h.spellPoints = int16_t(Between(r, 0, 60));
    for (int k = 0; k < 4; ++k) h.primarySkill[k] = int8_t(Between(r, 0, 15));
    for (int k = 0; k < 7; ++k) {
        h.armyTypes[k] = r() % 3 ? -1 : scrstand::RealCreature(d, int(r() % 145));
        h.armyCounts[k] = h.armyTypes[k] == -1 ? 0 : Between(r, 1, 300);
    }
    h.level = int16_t(Between(r, 1, 30));
    return h;
}

h3::game::TownState RandomTown(std::mt19937& r, int owner) {
    h3::game::TownState t;
    t.type = uint8_t(r() % 9);
    t.owner = int8_t(owner);
    t.builtThisTurn = uint8_t(r() % 4 == 0);
    t.built = 0;
    for (int k = 0; k < 44; ++k)
        if (r() % 3 == 0) t.built |= h3::game::BuildingBit(k);
    t.builtIncluded = t.built;
    for (int k = 0; k < 7; ++k) t.garrisonTypes[k] = -1, t.garrisonCounts[k] = 0;
    t.garrisonHero = -1;
    t.name = std::string("Town") + char('A' + r() % 26);
    return t;
}

}  // namespace

TEST(Diff_ComputerScreen) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    uistand::Stand& st = s.st;
    std::vector<std::string> refLog, myLog;
    g_refLog = &refLog;
    st.Patch(cs::kHeroQuickView, uistand::Jump(cs::kHeroQuickView, reinterpret_cast<const void*>(&RecQuick)));
    st.Patch(cs::kTownQuickView, uistand::Jump(cs::kTownQuickView, reinterpret_cast<const void*>(&RecQuick)));
    st.Patch(cs::kLaunchSample, uistand::Jump(cs::kLaunchSample, reinterpret_cast<const void*>(&RecLaunchSample)));
    st.Patch(cs::kSendChat, uistand::Jump(cs::kSendChat, reinterpret_cast<const void*>(&RecSendChat)));
    st.Patch(cs::kCheatCode, {0xC3});
    st.Patch(cs::kCompleteDraw, uistand::Jump(cs::kCompleteDraw, reinterpret_cast<const void*>(&RecCompleteDraw)));
    st.Patch(cs::kUpdateRadar, uistand::Jump(cs::kUpdateRadar, reinterpret_cast<const void*>(&RecUpdateRadar)));
    st.Patch(cs::kAdvUpdateScreen, uistand::Jump(cs::kAdvUpdateScreen, reinterpret_cast<const void*>(&RecAdvUpdateScreen)));
    st.Patch(cs::kStopMp3, uistand::Jump(cs::kStopMp3, reinterpret_cast<const void*>(&RecStopMp3)));
    st.Patch(cs::kLoadPlaySample, uistand::Jump(cs::kLoadPlaySample, reinterpret_cast<const void*>(&RecLoadPlaySample)));
    st.Patch(cs::kWaitEndSample, uistand::Jump(cs::kWaitEndSample, reinterpret_cast<const void*>(&RecWaitEndSample)));
    st.Patch(cs::kGetNetMsgHandler, uistand::Jump(cs::kGetNetMsgHandler, reinterpret_cast<const void*>(&RecGetNetMsgHandler)));
    st.SetGlobal(uistand::GogAddr(0x698a04), uint32_t(uintptr_t(uistand::Stand::RefGetFont("tiny.fnt"))));
    st.SetGlobal(uistand::GogAddr(0x698a08), uint32_t(uintptr_t(uistand::Stand::RefGetFont("smalfont.fnt"))));
    st.SetGlobal(uistand::GogAddr(0x698a0c), uint32_t(uintptr_t(uistand::Stand::RefGetFont("medfont.fnt"))));
    std::vector<uint8_t> refAdv(0x400, 0), refSound(0x100, 0);
    st.SetGlobal(cs::kAdvManager, uint32_t(uintptr_t(refAdv.data())));
    st.SetGlobal(cs::kSoundManager, uint32_t(uintptr_t(refSound.data())));
    st.SetGlobal(cs::kDPlay, 0);
    st.SetGlobal(cs::kBlackoutPlayer, 0);
    st.SetGlobal(cs::kNumHumans, 0);
    st.SetGlobal(cs::kRemoteOn, 0);
    st.SetGlobal(cs::kCompleteDrawEnabled, 1);
    st.SetGlobal(cs::kCompleteDrawAllCells, 0);
    st.SetGlobal(cs::kGoSolo & ~3u, uistand::At<uint32_t>(cs::kGoSolo & ~3u));
    st.SetGlobal(cs::kVisibilityBit & ~3u, uistand::At<uint32_t>(cs::kVisibilityBit & ~3u));
    std::vector<uint8_t> config(0x100);
    std::memcpy(config.data(), reinterpret_cast<void*>(uintptr_t(cs::kConfig)), config.size());
    Host host;

    std::mt19937 r(5501);
    int bad = 0, cases = 0, refused = 0, calls[4] = {}, blackouts = 0, computerBlackouts = 0, logosDrawn = 0;
    int netBlocked = 0;
    const int n = test::Cases(96);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        g.playerTowns = {};
        g.towns.clear();
        for (int i = 0; i < h3::game::kHeroCount; ++i) g.heroes[size_t(i)] = h3::game::HeroState{}, g.heroes[size_t(i)].id = i;
        g.date.day = uint16_t(1 + r() % 7);
        g.date.week = uint16_t(1 + r() % 4);
        g.date.month = uint16_t(1 + r() % 12);
        std::vector<int> pool;
        for (int i = 0; i < h3::game::kHeroCount; ++i) pool.push_back(i);
        std::shuffle(pool.begin(), pool.end(), r);
        size_t next = 0;
        AdvWindowWorld w;
        for (int p = 0; p < 8; ++p) {
            h3::map::PlayerState& ps = g.players[size_t(p)];
            ps.human = uint8_t(r() % 2);
            const int heroes = Between(r, 0, 6);
            ps.heroCount = int8_t(heroes);
            ps.heroes.fill(-1);
            for (int k = 0; k < heroes; ++k) {
                const int id = pool[next++];
                ps.heroes[size_t(k)] = id;
                g.heroes[size_t(id)] = RandomHero(r, id, p, s.port);
            }
            ps.currentHero = heroes && r() % 3 ? ps.heroes[size_t(r() % uint32_t(heroes))] : -1;
            const int towns = Between(r, 0, 5);
            h3::map::PlayerTowns& pt = g.playerTowns[size_t(p)];
            pt.towns.fill(-1);
            pt.count = int8_t(towns);
            ps.townCount = int8_t(towns);
            for (int k = 0; k < towns; ++k) {
                pt.towns[size_t(k)] = int8_t(g.towns.size());
                g.towns.push_back(RandomTown(r, p));
            }
            ps.currentTown = int8_t(towns && r() % 3 ? pt.towns[size_t(r() % uint32_t(towns))] : -1);
            for (int k = 0; k < 7; ++k) ps.resources[size_t(k)] = r() % 4 ? Between(r, 0, 50000) : int32_t(r());
            ps.name.fill(0);
            std::memcpy(ps.name.data(), "Player", 6);
            w.isDead[size_t(p)] = 0;
            w.teams[size_t(p)] = int8_t(p);
            s.world.playerIsLocal[size_t(p)] = uint8_t(r() % 2);
        }
        auto pick = [&] { return int(r() % 8); };
        int local = pick(), current = r() % 2 ? local : pick();
        s.SetPlayers(local, r() % 2 ? current : pick(), current);
        s.SyncGame();
        for (size_t t = 0; t < g.towns.size(); ++t) herotest::PutVcStr(s.RefTown(int(t)) + h3::game::kTownNameOffset, g.towns[t].name);
        for (int p = 0; p < 8; ++p) {
            uint8_t* e = s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * p;
            e[0x3f] = uint8_t(g.players[size_t(p)].currentTown);
            std::memcpy(e + 0xcc, g.players[size_t(p)].name.data(), 21);
            s.refGame[cs::kGameTeams + p] = uint8_t(w.teams[size_t(p)]);
            s.refGame[cs::kGameDead + p] = 0;
        }
        s.Reset(uint32_t(r()));
        refLog.clear();
        myLog.clear();
        w.sw = &s.world;
        w.host = &host;
        uint8_t visibility = uistand::At<uint8_t>(cs::kVisibilityBit);
        w.mapVisibilityBit = &visibility;
        uistand::At<int32_t>(cs::kLastHover) = -1;
        uistand::At<int32_t>(cs::kLastLevel) = -1;
        uistand::At<int32_t>(cs::kLastImage) = -1;
        std::fill(refAdv.begin(), refAdv.end(), uint8_t(0));
        std::fill(refSound.begin(), refSound.end(), uint8_t(0));
        BottomViewState bv;
        int32_t completeDrawEnabled = r() % 2;
        uistand::At<int32_t>(cs::kCompleteDrawEnabled) = completeDrawEnabled;
        int32_t playSounds = 0;

        std::vector<uint8_t> refWin(0xa0, 0);
        void* rw = refWin.data();
        ref::CallThis<void*>(cs::kAdvCtor, rw);
        Wr32(refAdv.data(), 0x44, uint32_t(uintptr_t(rw)));
        ref::CallThis<void>(cs::kDrawWindow, rw, 1, kAllWidgetsLow, kAllWidgetsHigh);
        const uistand::Surface& surface = uistand::g_surface;  // the window is the whole screen's (HD: of any size)
        const int updateW = surface.picture ? surface.w : 800, updateH = surface.picture ? surface.h : 600;
        ref::CallThis<void>(cs::kUpdateScreen, static_cast<void*>(st.refWm), 0, 0, updateW, updateH);
        auto mine = std::make_unique<AdvWindow>(w);
        mine->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        st.wm->UpdateFull(0, 0, updateW, updateH);

        // Our side's world for showHeroesLogo (adv_radar.cpp): the radar widget's rectangle, the screen, the LODs.
        AdvMapView view;
        AdvMapWorld mapWorld;
        mapWorld.screen = st.wm->Full() ? st.wm->Full() : &st.ui.Screen();
        mapWorld.res = &st.ctx;
        mapWorld.radarRect = {mine->radarWidget->x, mine->radarWidget->y, mine->radarWidget->width, mine->radarWidget->height};
        mapWorld.updateScreen = [&](int x, int y, int cw, int ch) { st.wm->UpdateFull(x, y, cw, ch); };
        bool dPlay = false;
        mapWorld.netPopupBlocks = [&] { return dPlay && !g_handlerNull && g_handler[4] != 0; };

        ComputerScreen cs;
        cs.window = mine.get();
        cs.bottomView = &bv;
        cs.completeDrawEnabled = &completeDrawEnabled;
        cs.playSounds = &playSounds;
        auto localFlag = [&] { return int(s.world.playerIsLocal[size_t(s.world.currentPlayer)]); };
        cs.completeDraw = [&](bool force) {
            myLog.push_back(Fmt("completeDraw %d allCells %d local %d", force, mine->world.completeDrawAllCells, localFlag()));
        };
        cs.updateRadar = [&] { myLog.push_back("updateRadar 1 1 0 0 0"); };
        cs.advUpdateScreen = [&](int a, int b) {
            myLog.push_back(Fmt("advUpdateScreen %d %d allCells %d local %d", a, b, mine->world.completeDrawAllCells, localFlag()));
        };
        cs.showHeroesLogo = [&] {
            mapWorld.remoteOn = cs.remoteOn;
            ShowHeroesLogo(view, mapWorld);
        };
        cs.stopMp3 = [&] { myLog.push_back("stopMP3"); };
        cs.loadPlaySample = [&](const char* name) {
            myLog.push_back(std::string("loadPlaySample ") + name);
            return kSample;
        };
        cs.waitEndSample = [&](uint64_t sample, int time) { myLog.push_back(Fmt("waitEndSample %d %d", int(sample == kSample), time)); };

        std::string d = s.Compare();
        // H3_PROBE_OUT=<dir>: both screens of the first case whose first draw differs (an order-dependence probe).
        if (!d.empty() && bad == 0 && std::getenv("H3_PROBE_OUT")) {
            std::printf("  probe: protocol %d local %d netLocal %d current %d; image's local pos %d\n",
                        uistand::At<int32_t>(scrstand::g::kNetProtocol), uistand::At<int32_t>(scrstand::g::kLocalGamePos),
                        uistand::At<int32_t>(scrstand::g::kNetLocalGamePos), uistand::At<int32_t>(scrstand::g::kCurrentPlayer),
                        ref::CallThis<int>(uistand::GogAddr(0x4cea20), s.refGame));
        }
        if ((!d.empty() || std::getenv("H3_PROBE_ALWAYS")) && bad == 0 && cases == 0 && std::getenv("H3_PROBE_OUT"))
            for (int side = 0; side < 2; ++side) {
                const std::vector<uint16_t>& scr = side ? s.st.myScreen : s.st.refScreen;
                FILE* f = std::fopen((std::string(std::getenv("H3_PROBE_OUT")) + (side ? "/cs_my.ppm" : "/cs_ref.ppm")).c_str(), "wb");
                if (!f) continue;
                std::fprintf(f, "P6 800 600 255\n");
                for (uint16_t px : scr) {
                    const uint8_t rgb[3] = {uint8_t((px >> 11) << 3), uint8_t(((px >> 5) & 63) << 2), uint8_t((px & 31) << 3)};
                    std::fwrite(rgb, 1, 3, f);
                }
                std::fclose(f);
            }
        const int steps = Between(r, 3, 12);
        for (int k = 0; k < steps && d.empty() && !s.Refused(); ++k) {
            // The globals of this call on both sides.
            if (r() % 3 == 0) {
                current = pick();
                if (r() % 2) local = current;
                s.SetPlayers(local, r() % 2 ? current : pick(), current);
            }
            if (r() % 4 == 0) {
                const int p = pick();
                s.world.playerIsLocal[size_t(p)] ^= 1;
                (s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * p)[0xe1] = s.world.playerIsLocal[size_t(p)];
            }
            const int op = int(r() % 8);
            cs.blackoutPlayer = r() % 5 ? 1 : 0;
            cs.numHumanPlayers = r() % 5 ? Between(r, 2, 8) : Between(r, 0, 1);
            cs.remoteOn = op == 7 ? r() % 2 == 0 : r() % 6 == 0;
            cs.blackoutComputer = r() % 2;
            dPlay = cs.remoteOn && r() % 4 != 0;
            g_handlerNull = r() % 4 == 0;
            g_handler[4] = uint8_t(r() % 2);
            if (r() % 3 == 0) view.heroLogoShowing = int32_t(r() % 2);
            Wr32(refAdv.data(), cs::kLogoShowing, uint32_t(view.heroLogoShowing));
            uistand::At<int32_t>(cs::kBlackoutPlayer) = cs.blackoutPlayer;
            uistand::At<int32_t>(cs::kNumHumans) = cs.numHumanPlayers;
            uistand::At<int32_t>(cs::kRemoteOn) = cs.remoteOn;
            uistand::At<uint32_t>(cs::kDPlay) = dPlay ? 0x10u : 0u;  // only tested against null (getNetMsgHandler trapped)
            uistand::At<int32_t>(cs::kBlackoutComputer) = cs.blackoutComputer;
            // Whole pictures: a band below the original's 600 rows not on the screen yet, which an update of the whole
            // surface shows.
            if (const uistand::Surface& whole = uistand::g_surface; whole.picture && whole.h > 700)
                for (size_t w = s.st.refScreen.size() - size_t(whole.Pitch()) / 2 * 20; w < s.st.refScreen.size(); ++w)
                    s.st.refScreen[w] = s.st.myScreen[w] = uint16_t(w * 7919u + uint32_t(k));
            const int logoBefore = view.heroLogoShowing;
            // Both sides start from the same clock (the bottom view's deadline reads it); the image's end is compared.
            const uint32_t clock0 = uistand::g_clock;
            uint32_t refEnd = clock0;
            auto runRef = [&](auto f) {
                f();
                refEnd = uistand::g_clock;
                uistand::g_clock = clock0;
            };
            switch (op) {
            case 0:
            case 1:
            case 2: {
                std::string text = "Player's turn";
                for (int q = Between(r, 0, 6); q > 0; --q) text += std::string(" ") + char('a' + r() % 26) + "word";
                const int player = r() % 8 == 0 ? Between(r, -1, 9) : int(r() % 8);
                s.Answer(1);
                runRef([&] { ref::CallThis<void>(cs::kWaitForPlayer, static_cast<void*>(s.refGame), text.c_str(), player); });
                WaitForPlayer(cs, text.c_str(), player);
                if (cs.blackoutPlayer && cs.numHumanPlayers > 1 && !cs.remoteOn) ++blackouts;
                break;
            }
            case 3:
            case 4:
                runRef([&] { ref::CallThis<void>(cs::kShowComputer, static_cast<void*>(s.refGame)); });
                ShowComputerScreen(cs);
                if (cs.blackoutComputer && !g.players[size_t(current)].human) ++computerBlackouts;
                break;
            case 5:
            case 6:
                runRef([&] { ref::CallThis<void>(cs::kCancelComputer, static_cast<void*>(s.refGame)); });
                CancelComputerScreen(cs);
                break;
            case 7:
                runRef([&] { ref::CallThis<void>(cs::kShowLogo, static_cast<void*>(s.refGame)); });
                cs.showHeroesLogo();
                if (cs.remoteOn && dPlay && !g_handlerNull && g_handler[4]) ++netBlocked;
                break;
            }
            ++calls[op <= 2 ? 0 : op <= 4 ? 1 : op <= 6 ? 2 : 3];
            if (!logoBefore && view.heroLogoShowing) ++logosDrawn;
            if (s.Refused()) break;
            if (d.empty() && refLog != myLog) {
                d = "records:";
                for (const std::string& e : refLog) d += " [" + e + "]";
                d += " vs";
                for (const std::string& e : myLog) d += " [" + e + "]";
            }
            if (d.empty() && uistand::g_clock != refEnd) d = "clock reads";
            if (d.empty()) d = s.Compare();
            if (d.empty() && uistand::At<int32_t>(cs::kCompleteDrawEnabled) != completeDrawEnabled) d = "g_completeDrawEnabled";
            if (d.empty() && uistand::At<int32_t>(cs::kCompleteDrawAllCells) != mine->world.completeDrawAllCells)
                d = "g_completeDrawAllCells";
            if (d.empty() && Rd<int32_t>(refAdv.data(), cs::kLogoShowing) != view.heroLogoShowing) d = "heroLogoShowing";
            if (d.empty() && Rd<int32_t>(refSound.data(), cs::kPlaySounds) != playSounds) d = "m_playSounds";
            if (d.empty() && RefCurrentLocal() != s.world.playerIsLocal[size_t(s.world.currentPlayer)]) d = "local flag";
            if (d.empty() && (Rd<int32_t>(refAdv.data(), 0x394) != bv.type || Rd<int32_t>(refAdv.data(), 0x398) != bv.override_ ||
                              Rd<uint32_t>(refAdv.data(), 0x39c) != bv.deadline))
                d = "bottom view state " + Fmt("%d %d %u", Rd<int32_t>(refAdv.data(), 0x394), Rd<int32_t>(refAdv.data(), 0x398),
                                                 Rd<uint32_t>(refAdv.data(), 0x39c)) +
                    Fmt(" vs %d %d %u", bv.type, bv.override_, int(bv.deadline));
            if (!d.empty()) d = "op " + std::to_string(k) + " (" + std::to_string(op) + "): " + d;
            refLog.clear();
            myLog.clear();
        }
        mine.reset();
        ref::CallThis<void>(cs::kAdvDtor, rw);
        ++cases;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    g_refLog = nullptr;
    std::memcpy(reinterpret_cast<void*>(uintptr_t(cs::kConfig)), config.data(), config.size());
    std::printf("  %d cases (%d not reproduced): %d waitForPlayer (%d blackouts), %d showComputerScreen (%d drawn as "
                "local), %d cancelComputerScreen, %d showHeroesLogo (%d blocked by a network popup); %d logos drawn\n",
                cases, refused, calls[0], blackouts, calls[1], computerBlackouts, calls[2], calls[3], netBlocked,
                logosDrawn);
    CHECK(blackouts > 0);
    CHECK(computerBlackouts > 0);
    CHECK(netBlocked > 0);
    CHECK_EQ(bad, 0);
}
