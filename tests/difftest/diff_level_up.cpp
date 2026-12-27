// The hero's level-up window (h3/ui/screens/level_up.h) against the image's TLevelUpWindow: the same hero, gained
// primary skill and skill choices; the windows run on the screens' stand (scrstand) with the same input - clicks on
// the skills, their borders and the accept button, right clicks (the skills' descriptions), the keys 1 and 2, Enter -
// and the screens, the blits, the dialogs and the dialog return are compared.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/cache_guard.h"
#include "difftest/screen_stand.h"
#include "h3/ui/screens/level_up.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::screens;
using h3::game::HeroState;

namespace {

namespace lvl {  // GOG addresses
constexpr uistand::GogAddr kCtor = 0x4f8880, kDtor = 0x4f9730, kDialogDeadline = 0x697784, kLastHover = 0x67fa34;
constexpr uistand::GogAddr kRemoteOn = 0x69954c, kTurnDuration = 0x69d630, kGoSolo = 0x691209, kInCampaign = 0x69774c;
constexpr uistand::GogAddr kDPlayPtr = 0x69d808, kPauseHandlerVtable = 0x640f04;  // g_dPlay, CNetMsgHandlerPause
}  // namespace lvl

// Ours: CNetMsgHandlerPause's behaviour (its checkHandleNet does nothing), as Diff_TownBuyBuild's.
class PausePump : public NetPopupPump {
public:
    uint8_t& InPopup() override { return inPopup; }
    void CheckHandleNet(uint8_t, uint8_t*) override {}
    bool AbortPopupMsg() override { return false; }
    uint8_t inPopup = 0;
};

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

// A secskill.def frame of a choice: skill * 3 + 3 + the level the hero has (0..2).
int Choice(std::mt19937& r, int except) {
    int skill;
    do skill = int(r() % h3::game::kSecondarySkillCount);
    while (skill == except);
    return skill * 3 + 3 + int(r() % 3);
}

}  // namespace

TEST(Diff_LevelUpWindow) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    cacheguard::Guard guard(s.st.cache);
    std::mt19937 r(0x1e7e1);
    int bad = 0, cases = 0, refused = 0, chosen[3] = {}, timings[4] = {};
    int expiredDeadlines = 0;  // TH-T3
    for (int c = 0; c < test::Cases(160) && bad < 8; ++c) {
        if (std::getenv("H3_TRACE")) std::printf("  case %d\n", c);
        h3::map::NewMapGame& g = s.game;
        const int local = int(r() % 8);
        g.players = {};
        g.towns.clear();
        g.playerTowns = {};
        g.players[size_t(local)].human = 1;
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        int id = int(r() % h3::game::kHeroCount);
        // uitest13, its own stream: hero 27 in campaign 15 on a sixth of the cases (hero::getClassName's sorceress
        // override 0x4d8f8d: the window's title names the class).
        std::mt19937 rk(uint32_t(c) * 2654435761u + 27u);
        const bool camp27 = rk() % 6 == 0;
        if (camp27) id = 27;
        g.campaign = camp27;
        g.bigCampaignIndex = camp27 ? 15 : 21;
        HeroState h;
        h.id = id;
        const h3::game::HeroInfo& info = s.port.db.heroes[size_t(id)];
        h.heroClass = info.heroClass;
        h.picture = uint8_t(r() % 4 == 0 ? r() % h3::game::kHeroCount : uint32_t(id));
        std::strncpy(h.name, info.name.c_str(), sizeof h.name - 1);
        h.level = int16_t(Between(r, 2, 40));
        h.owner = int8_t(local);
        g.heroes[size_t(id)] = h;
        // The constructor's g_dialogDeadline (uitest6, a stream of its own): 0 none, 1 a network game whose current
        // player is not a local human, 2 the turn timer on with less than 15 s left, 3 the solo seat; and, on a
        // quarter of the cases, the turn timer expiring while the window runs (the handler's isExpired: 9999).
        std::mt19937 rt(uint32_t(c) * 2246822519u + 17u);
        const int timing = rt() % 2 ? 0 : int(1 + rt() % 3);
        const bool expire = rt() % 4 == 0 && !camp27;  // (the turn timer is off in a campaign)
        const int current = timing == 1 ? (local + 1 + int(rt() % 7)) % 8 : local;
        s.SetPlayers(local, local, current);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        s.world.refused = false;

        const int gained = int(r() % 4);
        const int kind = int(r() % 4);  // 0 no skill, 1 one, 2-3 two
        const int first = kind == 0 ? -1 : Choice(r, -1);
        const int second = kind < 2 ? -1 : Choice(r, first / 3 - 1);
        uistand::At<uint32_t>(lvl::kDialogDeadline) = 0;
        uistand::At<int32_t>(lvl::kLastHover) = -1;

        // The input: mouse moves and clicks over the window's parts, right clicks, the keys 1 and 2, then Enter.
        const int wx = 205, wy = 65;
        const int spots[][2] = {{124 + 22, 326 + 22}, {222 + 22, 326 + 22}, {170 + 22, 326 + 22}, {123, 330},
                                {265, 368}, {296 + 32, 413 + 15}, {190, 210}, {20, 20}};
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        for (int i = Between(r, 0, 8); i > 0; --i) {
            const int* p = spots[r() % (sizeof spots / sizeof spots[0])];
            Message m;
            m.codeX = m.mouseX = wx + p[0];
            m.codeY = m.mouseY = wy + p[1];
            m.id = kMsgMouseMove;
            s.Post(m);
            const int what = int(r() % 5);
            if (what <= 2) {
                m.id = kMsgLeftDown;
                s.Post(m);
                m.id = kMsgLeftUp;
                s.Post(m);
            } else if (what == 3) {
                m.id = kMsgRightDown;
                s.Post(m);
                m.id = kMsgRightUp;
                s.Post(m);
            } else {
                Message k;
                k.id = kMsgKeyDown;
                k.codeX = r() % 2 ? 2 : 3;  // the keys 1 and 2
                s.Post(k);
                k.id = kMsgKeyUp;
                s.Post(k);
            }
        }
        if (expire) {  // the turn timer expires before the keys (CAdvPopup's handler: exitDialog)
            s.onHook = [&s](bool image, int32_t) { s.ExpireTurn(image); };
            s.PostHook(1);
        }

        // Enter ends it once a skill is chosen; the keys 1 and Enter otherwise pick the first.
        for (int key : {2, 0x1c}) {
            Message k;
            k.id = kMsgKeyDown;
            k.codeX = key;
            s.Post(k);
            k.id = kMsgKeyUp;
            s.Post(k);
        }
        s.escapeWhenDone = true;
        s.escapeKey = 0x1c;

        std::vector<uint8_t> rw(0x100, 0);
        h3::adv::TurnDuration turn;
        if (timing == 2) turn.turnStartTime = uistand::g_clock, turn.currDuration = uint32_t(Between(rt, 1, 14000));
        uint32_t savedTurn[5];
        std::memcpy(savedTurn, reinterpret_cast<void*>(uintptr_t(lvl::kTurnDuration)), sizeof savedTurn);
        const uint32_t turnImage[5] = {turn.lastWarned, turn.turnStartTime, turn.currDuration, turn.nextWarning,
                                       turn.pauseTime};
        std::memcpy(reinterpret_cast<void*>(uintptr_t(lvl::kTurnDuration)), turnImage, sizeof turnImage);
        const uint8_t savedCampaign = uistand::At<uint8_t>(lvl::kInCampaign);
        uistand::At<uint8_t>(lvl::kInCampaign) = camp27 ? 1 : 0;
        uint32_t savedCampaignIndex = 0;
        std::memcpy(&savedCampaignIndex, s.refGame + 0x1f45c, 4);
        scrstand::Put32(s.refGame + 0x1f45c, uint32_t(g.bigCampaignIndex));
        // A network game for the window's whole life: g_remoteOn with a session whose message handler is the image's
        // CNetMsgHandlerPause (CAdvPopup's popup latch).
        alignas(4) static uint8_t refHandler[0x10], refDPlay[0x100];
        std::memset(refHandler, 0, sizeof refHandler);
        std::memset(refDPlay, 0, sizeof refDPlay);
        scrstand::Put32(refHandler, lvl::kPauseHandlerVtable);
        scrstand::Put32(refDPlay + 0xf0, uint32_t(uintptr_t(refHandler)));
        const uint32_t savedDPlay = uistand::At<uint32_t>(lvl::kDPlayPtr);
        uistand::At<uint32_t>(lvl::kRemoteOn) = timing == 1 ? 1u : 0u;
        if (timing == 1) uistand::At<uint32_t>(lvl::kDPlayPtr) = uint32_t(uintptr_t(refDPlay));
        uistand::At<uint8_t>(lvl::kGoSolo) = timing == 3 ? 1 : 0;
        const uint32_t clock0 = uistand::g_clock;
        ref::CallThis<void*>(lvl::kCtor, rw.data(), s.RefHero(id), gained, first, second);
        const uint32_t clock1 = uistand::g_clock, refDeadline = uistand::At<uint32_t>(lvl::kDialogDeadline);
        uistand::At<uint8_t>(lvl::kGoSolo) = 0;
        std::memcpy(reinterpret_cast<void*>(uintptr_t(lvl::kTurnDuration)), savedTurn, sizeof savedTurn);
        uistand::At<uint8_t>(lvl::kInCampaign) = savedCampaign;
        scrstand::Put32(s.refGame + 0x1f45c, savedCampaignIndex);
        uistand::g_clock = clock0;
        LevelUpTimes times;
        times.remoteOn = timing == 1;
        times.currentLocalHuman = s.world.LocalHuman(current);
        times.turn = &turn;
        times.turnWorld.time = [] { return uistand::g_clock += 7; };
        times.turnWorld.inCampaign = camp27;  // CTurnDuration::isOn: no turn timer in a campaign
        times.goSolo = timing == 3;
        uint32_t deadline = LevelUpDeadline(0, times);
        std::string d0;
        if (deadline != refDeadline || uistand::g_clock != clock1)
            d0 = "deadline " + std::to_string(refDeadline) + "/" + std::to_string(deadline) + " clock " +
                 std::to_string(clock1 - clock0) + "/" + std::to_string(uistand::g_clock - clock0) + " ";
        uistand::g_clock = clock1;
        ++timings[timing];
        if (deadline) {  // the window then waits for the deadline: a near one on both sides
            deadline = uistand::g_clock + uint32_t(rt() % 3 == 0 ? Between(rt, 1, 20) : Between(rt, 30, 900));
            uistand::At<uint32_t>(lvl::kDialogDeadline) = deadline;
        }
        // TH-T3 (a stream of its own): one window in five as hero::checkLevel opens it in a multiplayer game whose turn
        // timer ran out: g_dialogDeadline = 15000 after the constructor (an absolute tick: the window times out).
        static std::mt19937 expiredStream(0x4daa7f);
        if (expiredStream() % 5 == 0) {
            if (uistand::g_clock <= kCheckLevelExpiredDeadline) uistand::g_clock += kCheckLevelExpiredDeadline;
            deadline = CheckLevelDeadline(deadline, true, [] { return true; });
            uistand::At<uint32_t>(lvl::kDialogDeadline) = kCheckLevelExpiredDeadline;
            ++expiredDeadlines;
        }
        PausePump myPump;
        s.world.remoteOn = timing == 1;
        s.world.netPump = timing == 1 ? &myPump : nullptr;
        auto mine = std::make_unique<LevelUpWindow>(s.world, g.heroes[size_t(id)], gained, first, second, deadline);
        // Both windows from the same clock (the deadline is read against it): its reads compared too.
        const uint32_t runClock = uistand::g_clock;
        s.RunRef(rw.data(), 400);
        const uint32_t refEnd = uistand::g_clock;
        uistand::g_clock = runClock;
        s.RunMine(*mine, 400);
        // (Not in the whole-picture runs: HD's side reads the clock another number of times. Which of its hooks does is
        // not traced; the pictures and the results are equal.)
        if (uistand::g_clock != refEnd && !scrstand::Screens::pictures)
            d0 += "clock " + std::to_string(refEnd - runClock) + "/" + std::to_string(uistand::g_clock - runClock) + " ";
        std::string d = d0 + s.Compare();
        uistand::At<uint32_t>(lvl::kDialogDeadline) = 0;
        const int ret = mine->ui.wm->dialogReturn;
        chosen[ret == LevelUpWindow::kSkillIcon1 ? 1 : ret == LevelUpWindow::kSkillIcon2 ? 2 : 0]++;
        mine.reset();
        ref::CallThis<void>(lvl::kDtor, rw.data());
        if (timing == 1 && refHandler[4] != myPump.inPopup) d += "the popup latch ";
        s.world.remoteOn = false;
        s.world.netPump = nullptr;
        uistand::At<uint32_t>(lvl::kRemoteOn) = 0;
        uistand::At<uint32_t>(lvl::kDPlayPtr) = savedDPlay;
        ++cases;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__,
                       "case " + std::to_string(c) + " (hero " + std::to_string(id) + ", gained " +
                           std::to_string(gained) + ", choices " + std::to_string(first) + "/" +
                           std::to_string(second) + ", deadline kind " + std::to_string(timing) + (expire ? ", expired" : "") + "): " + d);
    }
    s.escapeWhenDone = false;
    s.escapeKey = kKeyEscape;
    std::printf("  level-up windows: %d (refused %d; no choice %d, first %d, second %d); deadlines: none %d, remote %d, "
                "turn timer %d, solo %d\n", cases, refused, chosen[0], chosen[1], chosen[2], timings[0], timings[1],
                timings[2], timings[3]);
    std::printf("  TH-T3: %d windows with checkLevel's expired-turn deadline (15000)\n", expiredDeadlines);
    CHECK(expiredDeadlines > 3);
    CHECK_EQ(bad, 0);
}
