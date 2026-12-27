// Diff tests of the town screen's windows (src/h3/ui/screens): each window is built by the image's constructors and by
// ours over the same game state (screen_stand.h), drawn into the stand's memory screens and compared pixel for pixel;
// then the same synthetic mouse and key events run both windows modally and the screens, the update rectangles, the
// message boxes and the results are compared again.
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include <windows.h>

#include "difftest/h3m_stand.h"
#include "difftest/hero_stand.h"
#include "difftest/screen_stand.h"
#include "difftest/throw_catch.h"
#include "difftest/rng_trace.h"
#include "h3/game/town_data.h"
#include "h3/content/text.h"
#include "h3/map/game_memory.h"
#include "h3/map/player_record.h"
#include "h3/mod/hd_invite.h"
#include "h3/ui/screens/castle_window.h"
#include "h3/ui/screens/hall.h"
#include "h3/ui/screens/mage_guild.h"
#include "h3/ui/screens/recruit_window.h"
#include "h3/ui/screens/tavern.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::screens;

namespace {

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

// An image object: a buffer for the constructor's `this`.
struct RefObject {
    std::vector<uint8_t> mem;
    explicit RefObject(size_t n) : mem(n, 0) {}
    void* p() { return mem.data(); }
};

namespace mg {
constexpr uistand::GogAddr kCtor = 0x5cc980, kDtor = 0x5ce150, kSetupMage = 0x5d6ef0;
constexpr uistand::GogAddr kResCtor = 0x558ba0, kResDtor = 0x558e80, kResUpdate = 0x558f20;
constexpr uistand::GogAddr kDrawWindow = 0x5ff020, kUpdateScreen = 0x602bd0;
}  // namespace mg

// The image's small resource bar of the hall and the fort. HD's hook (HD_SOD 0x0103ac30) makes its town bar by the
// address the constructor returns to, so in the whole-picture tests it is entered as from the game's own call.
void MakeTownBar(void* bar, void* window) {
    if (!uistand::g_surface.picture) {
        ref::CallThis<void*>(mg::kResCtor, bar, window, 1);
        return;
    }
    const uint32_t after = 0x5d2c5b + 5;  // ENG: the hall's `call 0x558df0` (the fort's, 0x5d3a01, is treated alike)
    static uint8_t* code = static_cast<uint8_t*>(VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    uint8_t* p = code;
    const auto put = [&](uint8_t op, uint32_t v) { *p++ = op, std::memcpy(p, &v, 4), p += 4; };
    put(0x68, 1);                                    // push small
    put(0x68, uint32_t(uintptr_t(window)));          // push window
    put(0x68, after);                                // push the return address
    put(0xb9, uint32_t(uintptr_t(bar)));             // mov ecx, bar
    put(0xb8, uint32_t(ref::Addr(mg::kResCtor)));    // mov eax, the constructor
    *p++ = 0xff, *p++ = 0xe0;                        // jmp eax
    uint8_t* const back = p;
    *p++ = 0xc3;                                     // ret
    const uistand::BytePatch patch(after, uistand::Jump(after, back));
    reinterpret_cast<void(__cdecl*)()>(code)();
}

namespace hl {
constexpr uistand::GogAddr kCtor = 0x5c9be0, kDtor = 0x5cc910, kSetupCastle = 0x461190;
}  // namespace hl

h3::game::TownState RandomTown(std::mt19937& r, const h3::game::TownConstants& tc) {
    h3::game::TownState t;
    t.type = uint8_t(r() % 9);
    t.buildable = tc.allowed[t.type];
    for (int k = 0; k < 64; ++k)
        if (r() % 6 == 0) t.buildable &= ~h3::game::BuildingBit(k);
    t.built = 0;
    for (int k = 0; k < 44; ++k)
        if (r() % 3 == 0) t.built |= h3::game::BuildingBit(k);
    t.builtIncluded = t.built;
    if (r() % 2) t.builtIncluded |= h3::game::BuildingBit(22);
    if (r() % 3 == 0) t.builtIncluded |= h3::game::BuildingBit(26);
    for (int l = 0; l < 5; ++l) {
        t.guildSpells[l] = uint8_t(r() % 4 == 0 ? 0 : r() % 7);
        for (int s = 0; s < 6; ++s) t.spells[l][s] = int32_t(r() % 70);
    }
    return t;
}

// A hero's army (garrison heroes).
void HeroArmy(std::mt19937& r, h3::game::HeroState& h, const scrstand::PortData& d) {
    for (int k = 0; k < 7; ++k) {
        h.armyTypes[k] = r() % 3 ? -1 : int32_t(r() % 145);
        if (h.armyTypes[k] != -1) h.armyTypes[k] = scrstand::RealCreature(d, h.armyTypes[k]);
        h.armyCounts[k] = h.armyTypes[k] == -1 ? 0 : int32_t(1 + r() % 50);
    }
}

// The image's CRT rand state equals ours: one rand() on both sides.
bool SameRng(h3::Random& rng) {
    return rngtrace::SameRng(ref::Addr{0x61842c, 0}, rng);
}

void RandomGame(std::mt19937& r, scrstand::Screens& s) {
    for (auto& p : s.game.players) {
        for (auto& v : p.resources) v = int32_t(r() % 5 == 0 ? r() : r() % 100000);
        p.human = uint8_t(r() % 2);
    }
    s.game.date.day = uint16_t(1 + r() % 7);
    s.game.date.week = uint16_t(1 + r() % 4);
    s.game.date.month = uint16_t(r() % 3 == 0 ? r() : 1 + r() % 20);
    s.SetPlayers(int(r() % 8), int(r() % 8), int(r() % 8));
}

// Random gestures over a window: hovers, left and right clicks on random points (often on given rectangles), keys;
// the session ends with Escape.
struct Rect {
    int x, y, w, h;
};
void PostGestures(std::mt19937& r, scrstand::Screens& s, const std::vector<Rect>& targets, int gestures) {
    Message lost;  // the dialog loop's flush takes it
    lost.id = kMsgMouseMove;
    s.Post(lost);
    for (int i = 0; i < gestures; ++i) {
        Message m;
        int px = Between(r, 0, 799), py = Between(r, 0, 599);
        if (!targets.empty() && r() % 4 != 0) {
            const Rect& t = targets[r() % targets.size()];
            px = t.x + Between(r, 0, t.w - 1);
            py = t.y + Between(r, 0, t.h - 1);
        }
        m.codeX = m.mouseX = px;
        m.codeY = m.mouseY = py;
        switch (r() % 4) {
        case 0:
            m.id = kMsgMouseMove;
            s.Post(m);
            break;
        case 1: {
            m.id = kMsgMouseMove;
            s.Post(m);
            m.id = kMsgLeftDown;
            s.Post(m);
            m.id = kMsgLeftUp;
            s.Post(m);
            break;
        }
        case 2: {
            m.id = kMsgRightDown;
            s.Post(m);
            m.id = kMsgRightUp;
            s.Post(m);
            break;
        }
        default: {
            Message k;
            k.id = kMsgKeyDown;
            static const int kKeys[] = {0x1e, 0x30, 0x10, 0x39};
            k.codeX = kKeys[r() % 4];
            s.Post(k);
            k.id = kMsgKeyUp;
            s.Post(k);
            break;
        }
        }
    }
    Message esc;
    esc.id = kMsgKeyDown;
    esc.codeX = kKeyEscape;
    s.Post(esc);
    esc.id = kMsgKeyUp;
    s.Post(esc);
}

}  // namespace

// The mage guild: TMageGuildWindow with setupMage and the popup's small resource bar (handleMageGuildClick's window
// part) on random towns (every town type, guild levels legal or not, known spells, the Tower's library, the Conflux
// with the Grail), players and dates; then hovers (the status line), clicks and right clicks (the spell descriptions).
TEST(Diff_TownMageGuild) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    std::mt19937 r(5150);
    int bad = 0, cases = 0, dialogs = 0, refused = 0, signedCases = 0, signedCompared = 0;
    const int n = test::Cases(400);
    for (int c = 0; c < n && bad < 8; ++c) {
        s.game.towns.assign(1, RandomTown(r, s.port.townConstants));
        RandomGame(r, s);
        // TH-F14, a stream of its own: a hacked guild level's spell count 0x80..0xff, read with MOVSX (negative): no
        // spell drawn on that level, and a click on its slots shows nothing.
        static std::mt19937 signedCount(0x5ce4d6);
        bool signedCase = false;
        if (signedCount() % 4 == 0) {
            s.game.towns[0].guildSpells[signedCount() % 5] = uint8_t(0x80 + signedCount() % 0x80);
            signedCase = true;
            ++signedCases;
        }
        s.SyncGame();
        s.ViewTown(0);
        s.Reset(uint32_t(r()));

        RefObject rw(0x100), rres(0x100);
        ref::CallThis<void*>(mg::kCtor, rw.p());
        ref::CallThis<void>(mg::kSetupMage, static_cast<void*>(s.refTownManager.data()), rw.p());
        ref::CallThis<void*>(mg::kResCtor, rres.p(), rw.p(), 1);
        ref::CallThis<void>(mg::kResUpdate, rres.p(), 1, 0);
        ref::CallThis<void>(mg::kDrawWindow, rw.p(), 1, kAllWidgetsLow, kAllWidgetsHigh);
        ref::CallThis<void>(mg::kUpdateScreen, static_cast<void*>(s.st.refWm), 0, 0, 800, 600);

        auto mine = std::make_unique<MageGuildWindow>(s.world);
        SetupMage(s.world, *mine);
        auto bank = std::make_unique<ResourceDisplay>(s.world, mine.get(), true);
        bank->Update(true, false);
        mine->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        s.st.wm->UpdateScreen();
        std::string d = s.Compare();
        if (d.empty()) {
            std::vector<Rect> targets;
            for (Widget* w : mine->widgets) targets.push_back({w->x, w->y, w->width, w->height});
            PostGestures(r, s, targets, Between(r, 0, 25));
            for (int k = 0; k < 6; ++k) s.Answer(0x7801);
            const uint32_t clock0 = uint32_t(r());
            uistand::g_clock = clock0;
            const int refCalls = s.RunRef(rw.p(), 400);
            uistand::g_clock = clock0;
            const int myCalls = s.RunMine(*mine, 400);
            dialogs += int(s.refDialogs.size());
            d = s.Compare();
            if (d.empty() && refCalls != myCalls)
                d = "handler calls " + std::to_string(refCalls) + " vs " + std::to_string(myCalls);
        }
        bank.reset();
        mine.reset();
        ref::CallThis<void>(mg::kResDtor, rres.p());
        ref::CallThis<void>(mg::kDtor, rw.p());
        ++cases;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        signedCompared += signedCase;
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    std::printf("  %d windows (%d not reproduced), %d message boxes\n", cases, refused, dialogs);
    std::printf("  TH-F14: %d guild levels with a count 0x80..0xff (%d compared)\n", signedCases, signedCompared);
    CHECK(signedCompared > 0);
    CHECK_EQ(bad, 0);
}

namespace {
constexpr uistand::GogAddr kDoTavern = 0x5d7ec0, kMapTavern = 0x6aaa48, kTavernHero = 0x6aa628;

// A tavern hero: a name (the default or random), level, class, portrait, a few artifacts on the body and in the
// backpack (war machines are not counted).
h3::game::HeroState TavernHero(std::mt19937& r, int id, const scrstand::PortData& d) {
    h3::game::HeroState h;
    h.id = id;
    if (r() % 3)
        std::strncpy(h.name, d.db.heroes[size_t(id)].name.c_str(), sizeof h.name - 1);
    else
        for (int k = Between(r, 1, 12); k > 0; --k) h.name[k - 1] = char('a' + r() % 26);
    h.level = int16_t(Between(r, 1, 30));
    h.heroClass = int32_t(r() % h3::game::kHeroClassCount);
    h.picture = uint8_t(r() % h3::game::kHeroCount);
    const int arts = r() % 3 == 0 ? 1 : Between(r, 0, 4);
    for (int k = 0; k < arts; ++k) {
        const int slot = int(r() % 19);
        h.bodyArtifacts[slot].id = int32_t(r() % 141);
    }
    const int pack = r() % 3 == 0 ? 1 : Between(r, 0, 3);
    for (int k = 0; k < pack; ++k) h.backpack[k].id = int32_t(7 + r() % 130);
    h.backpackCount = uint8_t(pack);
    return h;
}
}  // namespace

namespace {
// HD's globals of the invitation (HD_SOD.dll: the list, its length, the one shown) against ours.
std::string InvitationDifference() {
    constexpr uint32_t kList = 0x119cd0, kCount = 0x119da8, kIndex = 0x114930;
    const uint8_t* dll = reinterpret_cast<const uint8_t*>(GetModuleHandleA("HD_SOD.dll"));
    if (!dll || !h3::mod::HdInviteOn()) return "";
    const auto at = [dll](uint32_t rva) { return *reinterpret_cast<const int32_t*>(dll + rva); };
    const h3::mod::HdInviteState& mine = h3::mod::HdInvite();
    if (at(kIndex) != mine.index) return "the invited one " + std::to_string(at(kIndex)) + " vs " + std::to_string(mine.index);
    if (at(kCount) != int32_t(mine.heroes.size())) return "heroes to invite " + std::to_string(at(kCount)) + " vs " + std::to_string(mine.heroes.size());
    const int32_t* list = reinterpret_cast<const int32_t*>(uintptr_t(uint32_t(at(kList))));
    return std::equal(mine.heroes.begin(), mine.heroes.end(), list) ? "" : "the list of heroes to invite";
}
}  // namespace

namespace {
// Our text of the invitation in the stand's language: HD's files there are the Russian ones.
struct InvitationText {
    explicit InvitationText(bool on) {
        if (!on) return;
        h3::content::TextStore& texts = h3::content::Texts();
        texts.LoadFolder(h3::content::kCoreOwner, std::string(H3_REPO_DIR) + "/lang");
        texts.SetLanguage("ru"), texts.SetGameLanguage("ru");
    }
    ~InvitationText() { h3::content::Texts() = saved; }
    InvitationText(const InvitationText&) = delete;
    InvitationText& operator=(const InvitationText&) = delete;
    h3::content::TextStore saved = h3::content::Texts();
};
// SoD_SP's switch 3 of the map maker (0x100666d8 + 3: no invitation, the gates run the original window), on both sides.
void SetNoInvitation(bool on) {
    constexpr uint32_t kSwitch = 0x666d8 + uint32_t(h3::mod::kFeatureNoInvitation);
    if (uint8_t* dll = reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll"))) dll[kSwitch] = on;
    h3::mod::SodSpSessionState().features[h3::mod::kFeatureNoInvitation] = on;
}
}  // namespace

// The tavern (doTavern): the two offered heroes (or none), the rumour, the price, the hire button's state (gold, eight
// heroes, a visitor in the town, the map's tavern, a current player other than the local human), then hovers (the
// rollover line), the portraits (the hero's summary; a right click opens the hero's view), the thieves' guild, hiring
// or leaving; the result and the hero shown last.
TEST(Diff_TownTavern) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    uistand::Stand& st = s.st;
    st.SetGlobal(kMapTavern, 0);
    st.SetGlobal(kTavernHero, 0);
    s.FillNewFrom(kDoTavern, kDoTavern + 0x3ea);  // the window's last hover and qualifier
    std::mt19937 r(2626);
    std::mt19937 ri(0x5d74b0);
    const InvitationText text(h3::mod::Current().hd.inviteHero);
    // With an empty slot the invitation takes a class out of a player's record ("hero -1"): any one here.
    int32_t noHeroClass = 0;
    const h3::map::ScopedPlayerRecordSource records([&noHeroClass](int player, h3::map::PlayerRecordBytes& record) {
        constexpr int64_t kHeroClass = 0x30;
        const int64_t at = h3::map::GameMemory::HeroOffset(-1) + kHeroClass - h3::map::GameMemory::PlayerOffset(player);
        record = {};
        if (at >= 0 && at + 4 <= int64_t(record.size())) std::memcpy(record.data() + at, &noHeroClass, 4);
        return true;
    });
    int views = 0, chosen = 0, withoutInvitation = 0, hotSeats = 0;
    int bad = 0, cases = 0, hires = 0, dialogs = 0, refused = 0;
    const int n = test::Cases(400);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        const int local = int(r() % 8);
        const int current = r() % 5 == 0 ? int(r() % 8) : local;
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        for (auto& p : g.players) {
            p.human = uint8_t(r() % 4 != 0);
            p.resources[6] = int32_t(r() % 3 == 0 ? 2499 + r() % 3 : r() % 10000);
            p.heroCount = int8_t(r() % 4 == 0 ? 8 : r() % 8);
            p.tavernHeroes = {-1, -1};
        }
        g.players[size_t(local)].human = 1;
        h3::map::PlayerState& lp = g.players[size_t(local)];
        for (int k = 0; k < 2; ++k)
            if (r() % 5) {
                const int id = int(r() % h3::game::kHeroCount);
                lp.tavernHeroes[size_t(k)] = id;
                g.heroes[size_t(id)] = TavernHero(r, id, s.port);
            }
        // With the first slot empty and a current player other than the local human, doTavern sets the second
        // portrait's player colours from a pointer (setPlayerPaletteColors reads far outside the palettes and faults).
        const bool localHumanCurrent = current == local || (g.players[size_t(current)].human && s.world.playerIsLocal[size_t(current)]);
        if (!localHumanCurrent && lp.tavernHeroes[0] == -1) lp.tavernHeroes[1] = -1;
        g.rumour.text = r() % 2 ? "" : herotest::RandomText(r, 120);
        // HD's invitation (the HD stand's runs with the option; random numbers of its own): who is free and may be hired.
        const bool invites = h3::mod::Current().hd.inviteHero;
        const bool switchedOff = invites && h3::mod::SodSpLoaded() && ri() % 6 == 0;
        withoutInvitation += switchedOff;
        const bool hotSeat = invites && ri() % 8 == 0;
        hotSeats += hotSeat;
        if (invites) {
            SetNoInvitation(switchedOff);
            noHeroClass = int32_t(ri() % 20);
            const int free = Between(ri, 1, 40);
            for (int id = 0; id < h3::game::kHeroCount; ++id) {
                g.map.scenario.heroOwner[size_t(id)] = int(ri() % 40) < free ? 0xff : uint8_t(ri() % 8);
                g.map.scenario.heroMayBeHiredBy[size_t(id)] = ri() % 4 ? 0xff : ri() % 256;
                h3::game::HeroState& h = g.heroes[size_t(id)];
                if (id != lp.tavernHeroes[0] && id != lp.tavernHeroes[1]) h = TavernHero(ri, id, s.port);
                h.picture = uint8_t(id);
                for (int k = 0; k < h3::game::kArmySlotCount; ++k) {
                    const bool there = ri() % 2;
                    h.armyTypes[k] = there ? int32_t(ri() % 118) : -1;
                    h.armyCounts[k] = there ? Between(ri, 1, 60) : 0;
                }
            }
        }
        g.towns.assign(1, h3::game::TownState{});
        g.towns[0].visitingHero = r() % 3 == 0 ? int32_t(r() % 156) : -1;
        const bool mapTavern = r() % 4 == 0;
        s.SetPlayers(local, local, current);
        s.SyncGame();
        s.ViewTown(0);
        s.Reset(uint32_t(r()));
        uistand::At<int32_t>(kMapTavern) = mapTavern;

        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        const int ox = 0xca, oy = 0x30;
        static const Rect kTargets[] = {{72, 299, 58, 64},  {162, 299, 58, 64}, {272, 285, 96, 54}, {272, 355, 96, 54},
                                        {22, 428, 64, 30},  {310, 428, 64, 30}, {29, 372, 234, 40}, {0, 0, 395, 504}};
        for (int i = Between(r, 0, 20); i > 0; --i) {
            const Rect& t = kTargets[r() % 8];
            Message m;
            m.codeX = m.mouseX = ox + t.x + Between(r, 0, t.w - 1);
            m.codeY = m.mouseY = oy + t.y + Between(r, 0, t.h - 1);
            const int kind = int(r() % 5);
            m.id = kMsgMouseMove;
            s.Post(m);
            if (kind == 1 || kind == 2) {
                m.id = kMsgLeftDown;
                s.Post(m);
                m.id = kMsgLeftUp;
                s.Post(m);
            } else if (kind == 3) {
                m.id = kMsgRightDown;
                s.Post(m);
                m.id = kMsgRightUp;
                s.Post(m);
            }
        }
        for (int i = invites ? Between(ri, 5, 30) : 0; i > 0; --i) {
            static const Rect kInvite[] = {{214, 427, 48, 32}, {201, 431, 11, 24}, {264, 431, 11, 24}, {121, 427, 74, 32},
                                           {72, 299, 58, 64},  {162, 299, 58, 64}};
            const int at = int(ri() % 10);
            const Rect& t = kInvite[at < 6 ? at : 1 + at % 2];
            Message m;
            m.codeX = m.mouseX = ox + t.x + Between(ri, 0, t.w - 1);
            m.codeY = m.mouseY = oy + t.y + Between(ri, 0, t.h - 1);
            const int kind = int(ri() % 8);
            if (kind == 0) {
                m.codeX = ri() % 2 ? 1 : -1;
                m.codeY = 0;
                m.id = kMsgHdWheel;
                s.Post(m);
                continue;
            }
            m.id = kMsgMouseMove;
            s.Post(m);
            if (kind == 1) continue;
            const bool right = t.x == 214 || kind == 2;
            m.id = right ? kMsgRightDown : kMsgLeftDown;
            s.Post(m);
            m.id = right ? kMsgRightUp : kMsgLeftUp;
            s.Post(m);
        }
        s.escapeWhenDone = true;
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        uint32_t& protocol = uistand::At<uint32_t>(ref::Addr{0x698a40, 0});  // 3: the hot seat (mod::MultiplayerProbe)
        const uint32_t protocolBefore = protocol;
        if (hotSeat) protocol = 3;
        const bool theirs = ref::CallFast<uint8_t>(kDoTavern) != 0;
        uistand::g_clock = clock0;
        int tavernHero = -1;
        const bool ours = RunTavern(s.world, mapTavern, tavernHero);
        dialogs += int(s.refDialogs.size());
        hires += theirs;
        std::string d = s.Compare();
        if (d.empty() && theirs != ours) d = "hire " + std::to_string(theirs) + " vs " + std::to_string(ours);
        if (invites) {
            for (const std::string& call : s.refCalls) views += call.find("heroView") == 0;
            chosen += h3::mod::HdInviteOn() && h3::mod::HdInvite().Chosen() >= 0;
            if (d.empty()) d = InvitationDifference();
            SetNoInvitation(false);
            protocol = protocolBefore;
        }
        const uint32_t refHero = uistand::At<uint32_t>(kTavernHero);
        if (d.empty() && refHero != (tavernHero < 0 ? 0u : uint32_t(uintptr_t(s.RefHero(tavernHero)))))
            d = "the tavern hero";
        if (d.empty() && uistand::At<int32_t>(scrstand::g::kCastleOpen) != s.world.castleOpen) d = "castle open";
        ++cases;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    std::printf("  %d taverns (%d not reproduced), %d hires, %d message boxes\n", cases, refused, hires, dialogs);
    if (h3::mod::Current().hd.inviteHero) {
        std::printf("  the invitation: %d heroes chosen, %d hero screens; %d taverns with the map maker's switch, %d in the "
                    "hot seat\n", chosen, views, withoutInvitation, hotSeats);
        if (h3::mod::HdInviteOn()) CHECK(chosen > 0 && views > 0);
    }
    CHECK_EQ(bad, 0);
}

// The town hall's build window (doHall's window part): random towns of every type (built, included and legal
// buildings, the levels of halls, forts, guilds and dwellings, a dock site, built this turn), owners with or without
// a capitol elsewhere, the local player's resources (what can be paid for); then hovers (the slots' states in the
// status line, the resource bar's help) and clicks (the purchase window recorded) and right clicks.
TEST(Diff_TownHall) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    std::mt19937 r(3434);
    int bad = 0, cases = 0, dialogs = 0, calls = 0, refused = 0, otherIds = 0;
    std::map<int, int> refusedAt;
    const int n = test::Cases(400);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        g.playerTowns = {};
        g.towns.clear();
        const int local = int(r() % 8);
        for (auto& p : g.players)
            for (auto& v : p.resources) v = int32_t(r() % 4 == 0 ? r() % 100 : r() % 40000);
        for (int t = 0, count = 1 + int(r() % 3); t < count; ++t) {
            h3::game::TownState town = RandomTown(r, s.port.townConstants);
            town.number = uint8_t(t);
            town.owner = int8_t(r() % 8);  // a town without an owner reads playerData[-1] (hasCapitol)
            town.builtThisTurn = uint8_t(r() % 5 == 0);
            town.boatX = uint8_t(r() % 2 ? 0xff : r() % 100);
            if (r() % 3 == 0) town.built |= h3::game::BuildingBit(13);
            town.builtIncluded |= town.built;
            if (town.owner >= 0) {
                h3::map::PlayerState& o = g.players[size_t(town.owner)];
                g.playerTowns[size_t(town.owner)].towns[size_t(o.townCount)] = int8_t(t);
                ++o.townCount;
            }
            g.towns.push_back(town);
        }
        // uitest14 (a stream of its own): one case in four with two towns or more is a hacked save's town whose id byte
        // names another town, built on this turn while the other is not (game::townAlreadyBuiltOn reads the other's
        // flag; the hall's masks are the viewed town's: nothing buildable), with the marketplace built and the resource
        // silo legal: the silo's hover is "requires" (THallWindow::windowHandler's silo name arm 0x461d72).
        static std::mt19937 idByte(0x461d72);
        const bool otherId = g.towns.size() >= 2 && idByte() % 4 == 0;
        if (otherId) {
            using h3::game::BuildingBit;
            h3::game::TownState& t0 = g.towns[0];
            t0.number = 1;
            t0.builtThisTurn = 1;
            g.towns[1].builtThisTurn = 0;
            t0.built = (t0.built | BuildingBit(14)) & ~BuildingBit(15);
            t0.builtIncluded = (t0.builtIncluded | BuildingBit(14)) & ~BuildingBit(15);
            t0.buildable |= BuildingBit(15);
            ++otherIds;
        }
        RandomGame(r, s);
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.ViewTown(0);
        s.Reset(uint32_t(r()));
        scrstand::Put32(s.refTownManager.data() + 0x194, uint32_t(-1));
        scrstand::Put32(s.refTownManager.data() + 0x10c, 0);
        TownManagerState state;

        RefObject rw(0x100), rres(0x100);
        ref::CallThis<void*>(hl::kCtor, rw.p(), int(g.towns[0].type));
        scrstand::Put32(s.refTownManager.data() + 0x1bc, uint32_t(uintptr_t(rw.p())));
        ref::CallThis<void>(hl::kSetupCastle, static_cast<void*>(s.refTownManager.data()), rw.p(), 0);
        MakeTownBar(rres.p(), rw.p());
        ref::CallThis<void>(mg::kResUpdate, rres.p(), 1, 0);
        ref::CallThis<void>(mg::kDrawWindow, rw.p(), 1, kAllWidgetsLow, kAllWidgetsHigh);
        ref::CallThis<void>(mg::kUpdateScreen, static_cast<void*>(s.st.refWm), 0, 0, 800, 600);

        auto mine = std::make_unique<HallWindow>(s.world, state, g.towns[0].type);
        SetupCastle(s.world, state, *mine);
        auto bank = std::make_unique<ResourceDisplay>(s.world, mine.get(), true, ResourceDisplay::HdBar::kTown);
        bank->Update(true, false);
        mine->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        s.st.wm->UpdateScreen();
        std::string d = s.Compare();
        if (d.empty()) {
            std::vector<Rect> targets;
            for (Widget* w : mine->widgets) targets.push_back({w->x, w->y, w->width, w->height});
            for (int k = 0; k < 7; ++k) targets.push_back({7 + 0x1d - 0x1a + 0x4c * k, 0x23f + 3, 0x1a + 0x32, 0x12});
            PostGestures(r, s, targets, Between(r, 0, 25));
            if (otherId)  // the silo's slot hovered
                for (int i = 0; i < HallWindow::kSlots; ++i)
                    if (state.buildOrder[size_t(i)] == 15)
                        for (Widget* w : mine->widgets)
                            if (w->id == HallWindow::kIcon0 + i) {
                                Message m;
                                m.id = kMsgMouseMove;
                                m.codeX = m.mouseX = w->x + w->width / 2;
                                m.codeY = m.mouseY = w->y + w->height / 2;
                                s.Post(m);
                            }
            for (int k = 0; k < 6; ++k) s.Answer(0x7801);
            // uitest12, a stream of its own: on a third of the cases the purchase window answers "bought" (the hall
            // closes itself: windowHandler's return 10 after buyBuild).
            static std::mt19937 bought(0xb0067);
            scrstand::g_buyBuildReturn = bought() % 3 == 0 ? 1 : 0;
            const uint32_t clock0 = uint32_t(r());
            uistand::g_clock = clock0;
            const int refCalls = s.RunRef(rw.p(), 400);
            uistand::g_clock = clock0;
            const int myCalls = s.RunMine(*mine, 400);
            dialogs += int(s.refDialogs.size());
            calls += int(s.refCalls.size());
            d = s.Compare();
            if (d.empty() && refCalls != myCalls)
                d = "handler calls " + std::to_string(refCalls) + " vs " + std::to_string(myCalls);
            if (d.empty() && h3mtest::U32At(s.refTownManager.data() + 0x194) != uint32_t(state.lastHover)) d = "last hover";
        }
        scrstand::g_buyBuildReturn = 0;
        bank.reset();
        mine.reset();
        ref::CallThis<void>(mg::kResDtor, rres.p());
        ref::CallThis<void>(hl::kDtor, rw.p());
        ++cases;
        if (s.Refused()) {
            ++refused;
            ++refusedAt[s.world.refused ? s.world.refusedAt : 0];
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    for (const auto& [line, k] : refusedAt) std::printf("  refused at line %d: %d\n", line, k);
    std::printf("  %d halls (%d not reproduced), %d message boxes, %d purchase windows, %d towns of another's id byte\n",
                cases, refused, dialogs, calls, otherIds);
    CHECK_EQ(bad, 0);
}

namespace {
namespace rc {  // GOG addresses
constexpr uistand::GogAddr kTownCtor = 0x551560, kDoDialog = 0x4b0a10;
constexpr uistand::GogAddr kRemoteOn = 0x69954c, kDPlayPtr = 0x69d808;  // g_remoteOn, g_dPlay (getNetMsgHandler: +0xf0)
}  // namespace rc

// TH-F11 / TH-F12: a network session's message handler on both sides. Each side counts its checkHandleNet calls; from
// call `abortAt` on a message is received and getAbortPopupMsg() is set (a peer's popup-abort message waits).
struct FakeNetQueue {
    int calls = 0;
    int abortAt = 0x7fffffff;
};
FakeNetQueue g_refNet, g_myNet;
void __fastcall RefCheckHandleNet(void*, void*, uint32_t, uint8_t* received) {
    if (++g_refNet.calls >= g_refNet.abortAt && received) *received = 1;
}
void* __fastcall RefAbortPopupMsg(void*, void*) { return g_refNet.calls >= g_refNet.abortAt ? &g_refNet : nullptr; }
// CNetMsgHandler's vtable as recruitUnit::main calls it (GOG 0x550999 [edx+4] checkHandleNet, 0x5509a7 [edx+8]
// getAbortPopupMsg).
void* g_refNetVtable[4] = {nullptr, reinterpret_cast<void*>(&RefCheckHandleNet),
                           reinterpret_cast<void*>(&RefAbortPopupMsg), nullptr};
class FakeNetPump : public NetPopupPump {
public:
    uint8_t inPopup = 0;
    uint8_t& InPopup() override { return inPopup; }
    void CheckHandleNet(uint8_t, uint8_t* received) override {
        if (++g_myNet.calls >= g_myNet.abortAt && received) *received = 1;
    }
    bool AbortPopupMsg() override { return g_myNet.calls >= g_myNet.abortAt; }
};
}  // namespace

// The dwelling's right-click window (quickViewRecruit(creature, &count) 0x551780 with TRecruitQuickWindow and
// heroWindowManager::doQuickView): every creature (with and without a second resource in its cost), stocks from
// negative to the short's limit, RoE and later maps (the elementals' background), every local player's colours;
// a few mouse moves, then the right button's release.
TEST(Diff_TownQuickRecruit) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    std::mt19937 r(5151);
    int bad = 0, cases = 0, refused = 0, twoResources = 0;
    const int n = test::Cases(600);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        g.playerTowns = {};
        g.mapKind = int32_t(r() % 3);
        const int local = int(r() % 8);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        g.towns.assign(1, RandomTown(r, s.port.townConstants));
        s.SetPlayers(local, local, local);
        s.SyncGame();
        // Every creature in turn first (the sample covers each fourth), then random ones.
        const int creature = scrstand::RealCreature(s.port, c < 145 ? (c * 4 + c / 37) % 145 : int(r() % 145));
        static const int kCounts[] = {0, 1, 7, 99, 100, 999, 1000, 9999, 32767, -1, -32768};
        int16_t count = int16_t(r() % 3 == 0 ? kCounts[r() % 11] : int(r() % 400));
        s.Reset(uint32_t(r()));
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        for (int i = int(r() % 4); i > 0; --i) {
            Message m;
            m.id = kMsgMouseMove;
            m.codeX = m.mouseX = int(r() % 800);
            m.codeY = m.mouseY = int(r() % 600);
            s.Post(m);
        }
        s.escapeWhenDone = true;
        s.escapeAlsoRightUp = true;
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        int16_t refCount = count;
        ref::CallFast<void>(uistand::ImageAddress(0x551780), creature, static_cast<void*>(&refCount));
        uistand::g_clock = clock0;
        QuickViewRecruit(s.world, creature, count);
        s.escapeAlsoRightUp = false;
        ++cases;
        int kinds = 0;
        for (int k = 0; k < 6; ++k) kinds += s.port.db.creatures[size_t(creature)].cost[k] != 0;
        twoResources += kinds > 0;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        std::string d = s.Compare();
        if (d.empty() && refCount != count) d = "the stock changed";
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " (creature " + std::to_string(creature) + ", " +
                                               std::to_string(count) + "): " + d);
    }
    // uitest19, a crash probe (re/notes/crash_proof.md): a dwelling of type -2 (a hacked save). The image's
    // quickViewRecruit reads row -2 of akCreatureTypeTraits (the exe's data right below the table: its cost, town 0),
    // formats the name with getArmyName's "" (GOG 0x5519a5) and faults in the creature's icon (the row's DEF name
    // pointer is 0x2a); ours refuses the type.
    int probes = 0, probeFaults = 0;
    int probeRefused = 0;
    for (int k = 0; k < 2; ++k) {
        s.Reset(uint32_t(r()));
        s.escapeWhenDone = true;
        s.escapeAlsoRightUp = true;
        int16_t refCount = int16_t(5 + k), count = refCount;
        const uint32_t fault = throwcatch::CallGuarded(
            [&] { ref::CallFast<void>(uistand::ImageAddress(0x551780), -2, static_cast<void*>(&refCount)); });
        s.world.refused = false;
        QuickViewRecruit(s.world, -2, count);
        s.escapeAlsoRightUp = false;
        ++probes;
        probeFaults += fault == 0xC0000005u;
        probeRefused += s.Refused();
    }
    std::printf("  uitest19 crash probe: %d windows of type -2, %d faults in the image, %d refused by ours\n", probes,
                probeFaults, probeRefused);
    CHECK_EQ(probeFaults, probes);
    CHECK_EQ(probeRefused, probes);
    std::printf("  %d quick recruit windows (%d not reproduced, %d with a second resource)\n", cases, refused, twoResources);
    CHECK(twoResources > 0 && twoResources < cases);
    CHECK_EQ(bad, 0);
}

// The recruit dialog of a town's dwelling (recruitUnit(town, dwelling, 1) through executive::doDialog): random towns
// (types, dwellings and their upgrades, stocks, garrisons and garrison heroes' armies, owners other than the local
// player: view only), the current player's resources; then hovers, the slider, the quantity line (typed digits read
// back by a click), the maximum button, accepting (joining, a full garrison) and cancelling, with the creatures'
// animation on the game's rand. The creature window (clicking the selected creature) is not opened.
namespace {
// TH-T6: the image's kbChangeMenu (fastcall menu) recorded with the blits so far, as UiStandHost records ours.
std::vector<std::string> g_refMenus, g_myMenus;
void __fastcall RefKbChangeMenu(uint32_t) {
    if (uistand::Stand* st = uistand::Current()) g_refMenus.push_back("menu " + std::to_string(st->refBlits.size()));
}
}  // namespace

TEST(Diff_TownRecruitWindow) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    s.st.Patch(uistand::ImageAddress(0x4f8180), uistand::Jump(uistand::ImageAddress(0x4f8180), reinterpret_cast<const void*>(&RefKbChangeMenu)));
    s.st.host.effects = &g_myMenus;
    struct MenusOff {
        scrstand::Screens& s;
        ~MenusOff() { s.st.host.effects = nullptr; }
    } menusOff{s};
    int menuChanges = 0;
    std::mt19937 r(5757);
    h3::Random rng;
    s.st.ui.rng = &rng;
    std::vector<uint8_t> exec(0x100, 0);
    int bad = 0, cases = 0, dialogs = 0, bought = 0, refused = 0, negatives = 0;
    std::array<int, 3> netKinds{}, netCompared{};
    const int n = test::Cases(400);
    for (int c = 0; c < n && bad < 8; ++c) {
        std::string netDiff;
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        g.playerTowns = {};
        h3::game::TownState town = RandomTown(r, s.port.townConstants);
        town.number = 0;
        const int local = int(r() % 8);
        town.owner = int8_t(r() % 4 == 0 ? int(r() % 8) : local);
        for (int k = 0; k < 14; ++k) town.recruits[k] = int16_t(r() % 4 == 0 ? 0 : r() % 40);
        for (int k = 0; k < 7; ++k) {
            town.garrisonTypes[k] = r() % 3 ? -1 : scrstand::RealCreature(s.port, int(r() % 145));
            town.garrisonCounts[k] = town.garrisonTypes[k] == -1 ? 0 : int32_t(1 + r() % 50);
        }
        if (r() % 4 == 0) {
            const int hero = int(r() % h3::game::kHeroCount);
            town.garrisonHero = hero;
            HeroArmy(r, g.heroes[size_t(hero)], s.port);
        }
        g.towns.assign(1, town);
        for (auto& p : g.players)
            for (auto& v : p.resources) v = int32_t(r() % 3 == 0 ? r() % 200 : r() % 30000);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        // TH-F11 / TH-F12 (a stream of its own): one window in four in a network game. Kind 1: another machine's human
        // is the current player (update() disables accept, maximum and the slider; no message arrives). Kind 2: the
        // local player's turn, and a peer's popup-abort message arrives on the 1st..3rd checkHandleNet (main() ends
        // the dialog as on the timeout, before a purchase).
        static std::mt19937 netStream(0x5509ce);
        const int netKind = netStream() % 4 == 0 ? int(1 + netStream() % 2) : 0;
        int current = local;
        if (netKind == 1) {
            current = int((local + 1 + netStream() % 7) % 8);
            g.players[size_t(current)].human = 1;
        }
        g_refNet = g_myNet = FakeNetQueue{};
        if (netKind == 2) g_refNet.abortAt = g_myNet.abortAt = Between(netStream, 1, 3);
        ++netKinds[netKind];
        s.SetPlayers(local, local, current);
        s.SyncGame();
        s.ViewTown(0);
        s.Reset(uint32_t(r()));
        const int dwelling = int(r() % 14);
        const uint32_t seed = uint32_t(r());
        ref::CallCdecl<void>(ref::Addr{0x61841f, 0}, seed);
        rng.Seed(seed);

        h3::map::OwnedArtifactContext art;
        const h3::game::HeroWorld hw = h3::map::HeroWorldOf(g, false);
        art.tables = &s.port.heroTables;
        art.world = &hw;
        art.players = &g.players;
        art.header = &g.map.header;
        art.isDead = &g.isDead;
        art.currentPlayer = local;
        art.localPlayer = local;
        h3::town::RecruitWorld rw;
        rw.game = &g;
        rw.creatures = &s.port.db.creatures;
        rw.tables = &s.port.heroTables;
        rw.localPlayer = local;
        rw.currentPlayer = current;
        rw.watchPlayer = s.world.watchPlayer;
        rw.artifacts = &art;
        rw.rng = &rng;

        // The gestures: the window is at (143, 16).
        static const Rect kTargets[] = {{0xb0, 0x117, 0x87, 0x10}, {0xf8, 0xf5, 0x3f, 0x11}, {0x86, 0x139, 0x40, 0x20},
                                        {0xd4, 0x139, 0x40, 0x20}, {0x122, 0x139, 0x40, 0x20}, {8, 0x172, 0x1d4, 0x12},
                                        {0, 0xd0, 0x1e5, 0xbb},
                                        // The creatures' portraits (one creature at 0xc1, two at 0x85 and 0xfd): a click
                                        // selects, a second click or a right click opens the creature window.
                                        {0x85, 0x41, 100, 130}, {0xc1, 0x41, 100, 130}, {0xfd, 0x41, 100, 130}};
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        if (dwelling >= 7 && r() % 2) {  // the base creature of an upgraded dwelling (slot 1)
            Message m;
            m.codeX = m.mouseX = 143 + 0xfd + 50;
            m.codeY = m.mouseY = 16 + 0x41 + 60;
            m.id = kMsgLeftDown;
            s.Post(m);
            m.id = kMsgLeftUp;
            s.Post(m);
        }
        for (int i = Between(r, 0, 20); i > 0; --i) {
            const Rect& t = kTargets[r() % std::size(kTargets)];
            Message m;
            m.codeX = m.mouseX = 143 + t.x + Between(r, 0, t.w - 1);
            m.codeY = m.mouseY = 16 + t.y + Between(r, 0, t.h - 1);
            m.id = kMsgMouseMove;
            s.Post(m);
            const int kind = int(r() % 5);
            if (kind == 4) {  // a right click
                m.id = kMsgRightDown;
                m.qualifier = kModRight;
                s.Post(m);
                m.id = kMsgRightUp;
                s.Post(m);
                continue;
            }
            if (kind <= 1) {
                m.id = kMsgLeftDown;
                s.Post(m);
                if (r() % 3 == 0) {
                    Message drag = m;
                    drag.id = kMsgMouseMove;
                    drag.codeX = drag.mouseX = m.codeX + Between(r, -40, 40);
                    s.Post(drag);
                }
                m.id = kMsgLeftUp;
                s.Post(m);
            } else if (kind == 2) {
                Message k;
                k.id = kMsgKeyDown;
                static const int kKeys[] = {0x02, 0x03, 0x05, 0x0b, 0x0e, 0x4b, 0x4d};
                k.codeX = kKeys[r() % 7];
                s.Post(k);
                k.id = kMsgKeyUp;
                s.Post(k);
            }
        }
        // uitest14 (a stream of its own): one window in four types a negative quantity: the box clicked (focus), then
        // Home, '-' and '5' with the right button held (each key answers the box's select; with the right bit the
        // manager does not read and rewrite the text, so the cursor stays: "0" becomes "-50"), the box clicked again
        // (its select reads the text: atoi's negative count set to 0, recruitUnit::main 0x550ef3).
        static std::mt19937 minus(0x550ef3);
        if (minus() % 4 == 0) {
            const Rect& box = kTargets[1];
            auto clickBox = [&] {
                Message m;
                m.codeX = m.mouseX = 143 + box.x + box.w / 2;
                m.codeY = m.mouseY = 16 + box.y + box.h / 2;
                m.id = kMsgMouseMove;
                s.Post(m);
                m.id = kMsgLeftDown;
                s.Post(m);
                m.id = kMsgLeftUp;
                s.Post(m);
            };
            clickBox();
            for (const int key : {0x47, 0x0c, 0x06}) {
                Message k;
                k.id = kMsgKeyDown;
                k.codeX = key;
                k.qualifier = kModRight;
                s.Post(k);
                k.id = kMsgKeyUp;
                s.Post(k);
            }
            clickBox();
            ++negatives;
        }
        if (r() % 2) {  // the maximum, then accept
            for (const Rect& t : {kTargets[2], kTargets[3]}) {
                Message m;
                m.codeX = m.mouseX = 143 + t.x + t.w / 2;
                m.codeY = m.mouseY = 16 + t.y + t.h / 2;
                m.id = kMsgMouseMove;
                s.Post(m);
                m.id = kMsgLeftDown;
                s.Post(m);
                m.id = kMsgLeftUp;
                s.Post(m);
            }
        }
        for (int k = 0; k < 6; ++k) s.Answer(0x7801);
        s.escapeWhenDone = true;
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        g_refMenus.clear();
        g_myMenus.clear();
        std::vector<uint8_t> unit(0x200, 0);
        alignas(4) static uint8_t refHandler[0x10], refDPlay[0x100];
        std::memset(refHandler, 0, sizeof refHandler);
        std::memset(refDPlay, 0, sizeof refDPlay);
        scrstand::Put32(refHandler, uint32_t(uintptr_t(g_refNetVtable)));
        scrstand::Put32(refDPlay + 0xf0, uint32_t(uintptr_t(refHandler)));
        const uint32_t savedDPlay = uistand::At<uint32_t>(rc::kDPlayPtr);
        if (netKind) {
            uistand::At<uint32_t>(rc::kRemoteOn) = 1;
            uistand::At<uint32_t>(rc::kDPlayPtr) = uint32_t(uintptr_t(refDPlay));
        }
        ref::CallThis<void*>(rc::kTownCtor, static_cast<void*>(unit.data()), static_cast<void*>(s.RefTown(0)), dwelling, 1);
        std::memset(exec.data(), 0, exec.size());
        ref::CallThis<int>(rc::kDoDialog, static_cast<void*>(exec.data()), static_cast<void*>(unit.data()));
        uistand::At<uint32_t>(rc::kRemoteOn) = 0;
        uistand::At<uint32_t>(rc::kDPlayPtr) = savedDPlay;
        uistand::g_clock = clock0;
        FakeNetPump myPump;
        s.world.remoteOn = netKind != 0;
        s.world.netPump = netKind ? &myPump : nullptr;
        RunTownRecruit(s.world, rw, 0, dwelling, 1);
        s.world.remoteOn = false;
        s.world.netPump = nullptr;
        if (netKind && g_refNet.calls != g_myNet.calls)
            netDiff = "checkHandleNet calls " + std::to_string(g_refNet.calls) + "/" + std::to_string(g_myNet.calls);
        dialogs += int(s.refDialogs.size());
        std::string d = netDiff + s.Compare();
        // (UiStandHost records its pollSound calls into the same list: only the menu changes are compared here.)
        g_myMenus.erase(std::remove_if(g_myMenus.begin(), g_myMenus.end(),
                                       [](const std::string& e) { return e.rfind("menu", 0) != 0; }),
                        g_myMenus.end());
        if (d.empty() && (scrstand::Screens::pictures ? g_refMenus.size() != g_myMenus.size()  // (HD blits otherwise)
                                                      : g_refMenus != g_myMenus))
            d = "kbChangeMenu " + (g_refMenus.empty() ? std::string("-") : g_refMenus[0]) + " / " +
                (g_myMenus.empty() ? std::string("-") : g_myMenus[0]);
        menuChanges += int(g_myMenus.size());
        if (d.empty()) d = s.CompareHeroes();
        if (d.empty()) {
            h3::game::TownState back;
            h3::game::TownFromBytes(s.RefTown(0), back);
            if (std::memcmp(back.recruits, g.towns[0].recruits, sizeof back.recruits) != 0)
                d = "the stock";
            else if (std::memcmp(back.garrisonTypes, g.towns[0].garrisonTypes, sizeof back.garrisonTypes) != 0 ||
                     std::memcmp(back.garrisonCounts, g.towns[0].garrisonCounts, sizeof back.garrisonCounts) != 0)
                d = "the garrison";
            bought += back.recruits[dwelling] != town.recruits[dwelling];
        }
        if (d.empty()) {
            const uint8_t* pl = s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * local;
            for (int k = 0; k < 7; ++k)
                if (h3mtest::U32At(pl + 0x9c + 4 * k) != uint32_t(g.players[size_t(local)].resources[size_t(k)])) d = "resources";
        }
        if (d.empty() && !SameRng(rng)) d = "the rand state";
        ++cases;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        ++netCompared[size_t(netKind)];
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    s.st.ui.rng = nullptr;
    std::printf("  TH-F11/F12: %d / %d network windows (another machine's turn / an abort message), %d / %d compared\n",
                netKinds[1], netKinds[2], netCompared[1], netCompared[2]);
    CHECK(netCompared[1] > 0 && netCompared[2] > 0);
    std::printf("  %d dialogs (%d not reproduced), %d message boxes, %d with creatures bought\n", cases, refused, dialogs, bought);
    std::printf("  %d negative quantities typed (uitest14)\n", negatives);
    std::printf("  TH-T6: %d menu changes compared with their place among the blits\n", menuChanges);
    CHECK(menuChanges > 0);
    CHECK_EQ(bad, 0);
}

namespace {
namespace ct {  // GOG addresses
constexpr uistand::GogAddr kCtor = 0x5d86f0, kDtor = 0x5dcb80, kSetupWell = 0x5dd390, kExecutive = 0x699500;
}  // namespace ct
}  // namespace

// The fort (TCastleWindow with setupWell and the small resource bar, the fort's arm of townManager::main): random
// towns of every type (dwellings and upgrades built or not, stocks, the castle level, the Dungeon's summoning portal
// with a creature), owners local or not, garrison and visiting heroes (the growth's Statue of Legion); then hovers,
// left and right clicks on the rows (the recruit dialogs, recruitUnit(town, dwelling, 1) or the portal's
// recruitUnit(army, ...)), the resource bar's help and the creatures' animation on the game's rand.
TEST(Diff_TownCastle) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    std::vector<uint8_t> exec(0x100, 0);
    s.st.SetGlobal(ct::kExecutive, uint32_t(uintptr_t(exec.data())));
    s.st.SetGlobal(scrstand::g::kCastleOpen, 0);
    std::mt19937 r(6161);
    h3::Random rng;
    s.st.ui.rng = &rng;
    int bad = 0, cases = 0, dialogs = 0, refused = 0, portals = 0, bought = 0, portal555s = 0, portal555Faults = 0, portal555Refused = 0;
    std::map<int, int> refusedAt;
    const int n = test::Cases(400);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.mapKind = int32_t(r() % 3);
        g.players = {};
        g.playerTowns = {};
        const int local = int(r() % 8);
        for (auto& p : g.players)
            for (auto& v : p.resources) v = int32_t(r() % 3 == 0 ? r() % 300 : r() % 40000);
        h3::game::TownState town = RandomTown(r, s.port.townConstants);
        town.number = 0;
        town.owner = int8_t(r() % 4 == 0 ? r() % 8 : local);
        for (int k = 30; k < 44; ++k) {
            if (r() % 3) town.built |= h3::game::BuildingBit(k);
            else town.built &= ~h3::game::BuildingBit(k);
        }
        town.built &= ~(h3::game::BuildingBit(7) | h3::game::BuildingBit(8) | h3::game::BuildingBit(9));
        town.built |= h3::game::BuildingBit(7 + int(r() % 3));
        town.builtIncluded = town.built;
        for (auto& k : town.recruits) k = int16_t(r() % 4 == 0 ? 0 : r() % 60);
        if (r() % 3 == 0) {
            town.type = 5;
            town.built |= h3::game::BuildingBit(22);
            town.builtIncluded |= h3::game::BuildingBit(22);
            town.portalCreature = h3::game::kTownCreatures[r() % 9][r() % 14];  // a creature of a dwelling
            town.portalCount = int16_t(r() % 30);
        }
        // uitest12, a stream of its own: on a fifth of the cases a Dungeon whose portal holds an elemental (112..115)
        // on a RoE map (the constructor's background: no town for the elementals there).
        static std::mt19937 elemental(0xe1e3);
        if (elemental() % 5 == 0) {
            town.type = 5;
            town.built |= h3::game::BuildingBit(22);
            town.builtIncluded |= h3::game::BuildingBit(22);
            town.portalCreature = int32_t(112 + elemental() % 4);
            town.portalCount = int16_t(elemental() % 30);
            g.mapKind = 0;
        }
        // uitest21, a stream of its own: on a sixth of the cases a hacked save's Dungeon whose portal holds type 555 (its
        // akCreatureTypeTraits row is the static .data at GOG 0x67ff34: town 0, crcombat.DEF, all stats 0): the fort
        // loads it, setupWell's portal line takes getArmyName's "" (GOG 0x5dd669), then drawing the window faults: a crash
        // probe below. Only hovers and keys are posted (the probe never runs them).
        static std::mt19937 farType(0x5dd669);
        const bool portal555 = farType() % 6 == 0;
        if (portal555) {
            town.type = 5;
            town.built |= h3::game::BuildingBit(22);
            town.builtIncluded |= h3::game::BuildingBit(22);
            town.portalCreature = 555;
            town.portalCount = int16_t(farType() % 30);
            ++portal555s;
        }
        // The growth reads the heroes (the Statue of Legion); a town without a visiting hero reads the map's cell.
        const int visitor = int(r() % h3::game::kHeroCount);
        town.visitingHero = visitor;
        g.heroes[size_t(visitor)] = h3::game::HeroState();
        g.heroes[size_t(visitor)].id = visitor;
        if (r() % 3 == 0)
            for (int k = 0; k < 5; ++k)
                if (r() % 2) g.heroes[size_t(visitor)].bodyArtifacts[9 + k % 4] = {118 + k, -1};
        if (r() % 3 == 0) {
            int hero;
            do hero = int(r() % h3::game::kHeroCount);
            while (hero == visitor);
            town.garrisonHero = hero;
            g.heroes[size_t(hero)] = h3::game::HeroState();
            g.heroes[size_t(hero)].id = hero;
            HeroArmy(r, g.heroes[size_t(hero)], s.port);
        }
        g.towns.assign(1, town);
        if (town.owner >= 0) {
            g.playerTowns[size_t(town.owner)].towns[0] = 0;
            g.players[size_t(town.owner)].townCount = 1;
        }
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.ViewTown(0);
        s.Reset(uint32_t(r()));
        s.world.castleOpen = 0;
        uistand::At<int32_t>(scrstand::g::kCastleOpen) = 0;
        scrstand::Put32(s.refTownManager.data() + 0x194, uint32_t(-1));
        scrstand::Put32(s.refTownManager.data() + 0x198, uint32_t(-1));
        std::memset(s.refTownManager.data() + 0x1cc, 0, 7);
        const uint32_t seed = uint32_t(r());
        ref::CallCdecl<void>(ref::Addr{0x61841f, 0}, seed);
        rng.Seed(seed);
        if (town.portalCreature != -1) ++portals;

        h3::map::OwnedArtifactContext art;
        const h3::game::HeroWorld hw = h3::map::HeroWorldOf(g, false);
        art.tables = &s.port.heroTables;
        art.world = &hw;
        art.players = &g.players;
        art.header = &g.map.header;
        art.isDead = &g.isDead;
        art.currentPlayer = local;
        art.localPlayer = local;
        h3::town::RecruitWorld rw;
        rw.game = &g;
        rw.creatures = &s.port.db.creatures;
        rw.tables = &s.port.heroTables;
        rw.localPlayer = local;
        rw.currentPlayer = local;
        rw.watchPlayer = s.world.watchPlayer;
        rw.artifacts = &art;
        rw.rng = &rng;

        TownManagerState state;
        std::vector<Rect> targets;
        {
            CastleWindow probe(s.world, state, rw);
            for (Widget* w : probe.widgets)
                if (w->id > 0) targets.push_back({w->x, w->y, w->width, w->height});
            for (int k = 0; k < 7; ++k) targets.push_back({7 + 0x1d - 0x1a + 0x4c * k, 0x23f + 3, 0x1a + 0x32, 0x12});
        }
        s.world.refused = false;
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        for (int i = Between(r, 0, 16); i > 0; --i) {
            const Rect& t = targets[r() % targets.size()];
            Message m;
            m.codeX = m.mouseX = t.x + Between(r, 0, t.w - 1);
            m.codeY = m.mouseY = t.y + Between(r, 0, t.h - 1);
            m.id = kMsgMouseMove;
            s.Post(m);
            const int kind = int(r() % 6);
            if (portal555 && kind <= 1) continue;  // no clicks over the 555 portal (uitest21)
            if (kind == 0) {
                m.id = kMsgLeftDown;
                s.Post(m);
                m.id = kMsgLeftUp;
                s.Post(m);
            } else if (kind == 1) {
                m.id = kMsgRightDown;
                s.Post(m);
                m.id = kMsgRightUp;
                s.Post(m);
            } else if (kind == 2) {
                Message k;
                k.id = kMsgKeyDown;
                k.codeX = 0x39;
                s.Post(k);
                k.id = kMsgKeyUp;
                s.Post(k);
            }
        }
        if (r() % 2 && !portal555) {  // a row (its frame), then the recruit dialog's maximum and accept
            const int k = int(r() % (town.portalCreature != -1 ? 8 : 7));
            const bool centred = town.portalCreature == -1 && k == 6;
            const int x = centred ? 206 : (k % 2 ? 404 : 10), y = 22 + 133 * (k / 2);
            for (const auto& [px, py] : {std::pair<int, int>{x + 120, y + 60}, {143 + 0x86 + 32, 16 + 0x139 + 16},
                                         {143 + 0xd4 + 32, 16 + 0x139 + 16}}) {
                Message m;
                m.codeX = m.mouseX = px;
                m.codeY = m.mouseY = py;
                for (int e : {kMsgMouseMove, kMsgLeftDown, kMsgLeftUp}) {
                    m.id = e;
                    s.Post(m);
                }
            }
        }
        for (int k = 0; k < 6; ++k) s.Answer(0x7801);
        s.escapeWhenDone = true;
        const uint32_t clock0 = uint32_t(r());
        if (std::getenv("H3_TRACE"))
            std::printf("== case %d: type %d built %llx portal %d owner %d local %d\n", c, town.type,
                        (unsigned long long)town.built, town.portalCreature, town.owner, local);

        std::memset(exec.data(), 0, exec.size());
        if (portal555) {
            // uitest21, a crash probe (re/notes/crash_proof.md): the image's fort over the 555 portal under
            // throwcatch::CallGuarded. TCastleWindow loads the row's background (town 0) and crcombat.DEF, setupWell
            // writes the portal line with getArmyName's "" (GOG 0x5dd669) and the row's stats, then drawWindow faults
            // in iconWidget::draw (the creature style reads the DEF's sequence 2, frame 0: a cursor DEF has one
            // sequence; GOG 0x4eab9b). Ours must refuse.
            uistand::g_clock = clock0;
            RefObject rwin(0x100), rres(0x100);
            const uint32_t fault = throwcatch::CallGuarded([&] {
                ref::CallThis<void*>(ct::kCtor, rwin.p());
                ref::CallThis<void>(ct::kSetupWell, static_cast<void*>(s.refTownManager.data()), rwin.p());
                MakeTownBar(rres.p(), rwin.p());
                scrstand::Put32(static_cast<uint8_t*>(rwin.p()) + 0x64, uint32_t(uintptr_t(rres.p())));
                ref::CallThis<void>(mg::kResUpdate, rres.p(), 1, 0);
                ref::CallThis<void>(mg::kDrawWindow, rwin.p(), 1, kAllWidgetsLow, kAllWidgetsHigh);
            });
            portal555Faults += fault != 0;
            if (fault == 0 || throwcatch::g_faultAt != 0x4eab9b)
                std::printf("  uitest21 probe case %d: image fault %08x at %08x\n", c, fault, throwcatch::g_faultAt);
            uistand::g_clock = clock0;
            s.world.refused = false;
            {
                CastleWindow mine(s.world, state, rw);
                SetupWell(s.world, state, mine);
            }
            portal555Refused += s.Refused();
            ++cases;
            continue;
        }
        uistand::g_clock = clock0;
        RefObject rwin(0x100), rres(0x100);
        ref::CallThis<void*>(ct::kCtor, rwin.p());
        ref::CallThis<void>(ct::kSetupWell, static_cast<void*>(s.refTownManager.data()), rwin.p());
        MakeTownBar(rres.p(), rwin.p());
        scrstand::Put32(static_cast<uint8_t*>(rwin.p()) + 0x64, uint32_t(uintptr_t(rres.p())));
        ref::CallThis<void>(mg::kResUpdate, rres.p(), 1, 0);
        ref::CallThis<void>(mg::kDrawWindow, rwin.p(), 1, kAllWidgetsLow, kAllWidgetsHigh);
        uistand::At<uint32_t>(uistand::g::kTimers) = uistand::ClockTime() + 100;
        const int refCalls = s.RunRef(rwin.p(), 600);
        ref::CallThis<void>(mg::kResDtor, rres.p());
        ref::CallThis<void>(ct::kDtor, rwin.p());

        uistand::g_clock = clock0;
        int myCalls = 0;
        {
            CastleWindow mine(s.world, state, rw);
            SetupWell(s.world, state, mine);
            ResourceDisplay bank(s.world, &mine, true, ResourceDisplay::HdBar::kTown);
            mine.bank = &bank;
            bank.Update(true, false);
            mine.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
            s.st.ui.timers[0] = s.st.ui.Time() + 100;
            if (!s.world.refused) myCalls = s.RunMine(mine, 600);
        }
        dialogs += int(s.refDialogs.size());
        std::string d = s.Compare();
        if (d.empty() && refCalls != myCalls) d = "handler calls " + std::to_string(refCalls) + " vs " + std::to_string(myCalls);
        if (d.empty()) d = s.CompareHeroes();
        if (d.empty()) {
            h3::game::TownState back;
            h3::game::TownFromBytes(s.RefTown(0), back);
            if (std::memcmp(back.recruits, g.towns[0].recruits, sizeof back.recruits) != 0) d = "the stock";
            else if (back.portalCount != g.towns[0].portalCount || back.portalCreature != g.towns[0].portalCreature)
                d = "the portal";
            else if (std::memcmp(back.garrisonTypes, g.towns[0].garrisonTypes, sizeof back.garrisonTypes) != 0 ||
                     std::memcmp(back.garrisonCounts, g.towns[0].garrisonCounts, sizeof back.garrisonCounts) != 0)
                d = "the garrison";
            for (int k = 0; k < 14; ++k) bought += back.recruits[k] != town.recruits[k];
        }
        if (d.empty()) {
            const uint8_t* pl = s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * local;
            for (int k = 0; k < 7; ++k)
                if (h3mtest::U32At(pl + 0x9c + 4 * k) != uint32_t(g.players[size_t(local)].resources[size_t(k)])) d = "resources";
        }
        if (d.empty() && h3mtest::U32At(s.refTownManager.data() + 0x194) != uint32_t(state.lastHover)) d = "last hover";
        if (d.empty() && h3mtest::U32At(s.refTownManager.data() + 0x198) != uint32_t(state.lastQualifier)) d = "last qualifier";
        if (d.empty() && std::memcmp(s.refTownManager.data() + 0x1cc, state.currentDwelling.data(), 7) != 0) d = "the rows' dwellings";
        if (d.empty() && uistand::At<int32_t>(scrstand::g::kCastleOpen) != s.world.castleOpen) d = "castle open";
        if (d.empty() && !SameRng(rng)) d = "the rand state";
        ++cases;
        if (s.Refused()) {
            ++refused;
            ++refusedAt[s.world.refused ? s.world.refusedAt : 0];
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    s.st.ui.rng = nullptr;
    for (const auto& [line, k] : refusedAt) std::printf("  refused at line %d: %d\n", line, k);
    std::printf("  %d forts (%d not reproduced, %d with the portal), %d message boxes, %d stocks bought from\n", cases,
                refused, portals, dialogs, bought);
    std::printf("  uitest21 crash probe: %d forts over a 555 portal, %d faults in the image, %d refused by ours\n", portal555s, portal555Faults,
                portal555Refused);
    CHECK(portal555s > 0);
    CHECK_EQ(portal555Faults, portal555s);
    CHECK_EQ(portal555Refused, portal555s);
    CHECK_EQ(bad, 0);
}

// uitest21 (re/notes/uitest21-types.md): akCreatureTypeTraits' row 555 lies in the static .data block around
// g_pointerSetSprites (game::kCreatureStaticBefore / After: "cranim.txt", the cursor DEF names and g_mouseHotSpots),
// which ours serves from the exe file (game::CreatureRowAt). First the image's memory over the whole block is compared
// with the file. Then a crash probe (re/notes/crash_proof.md): the portal's recruit dialog over type 555 -
// recruitUnit(army, 1, 555, &n, -1, ...) GOG 0x551350 and open 0x54fea0 under throwcatch::CallGuarded. The original
// builds TRecruitWindow (background CrBkgCas.pcx, crcombat.DEF), formats the title with getArmyName's "" (GOG 0x54ff8c)
// and faults in update(1, 0): the row's war-machine bit reads m_thisHero (NULL); ours refuses the type.
TEST(Diff_Uitest21_PortalTypes) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    const h3::game::HeroTables& t = *s.world.heroTables;
    if (!t.exe || !t.creatureStatic) SKIP("no static creature block");
    const uint32_t first = t.creatureStatic - h3::game::kCreatureStaticBefore;
    const size_t size = h3::game::kCreatureStaticBefore + h3::game::kCreatureStaticAfter;
    const uint8_t* file = t.exe->At(first, size);
    CHECK(file != nullptr);
    if (!file) return;
    CHECK(std::memcmp(file, reinterpret_cast<const void*>(uintptr_t(first)), size) == 0);
    const std::optional<h3::game::CreatureInfo> row = h3::game::CreatureInfoAt(t, 555);
    CHECK(row.has_value());
    if (!row) return;
    std::printf("  row 555: town %d, DEF %s, flags %08x, gold %d, attack %d\n", row->town, row->defName.c_str(),
                row->flags, row->cost[6], row->attack);
    CHECK_EQ(row->town, 0);
    CHECK(row->defName == "crcombat.DEF");

    h3::map::NewMapGame& g = s.game;
    g.players = {};
    g.playerTowns = {};
    const int local = 0;
    s.world.playerIsLocal = {};
    s.world.playerIsLocal[size_t(local)] = 1;
    g.players[size_t(local)].human = 1;
    for (auto& v : g.players[size_t(local)].resources) v = 5000;
    s.SetPlayers(local, local, local);
    s.SyncGame();
    int probes = 0, faults = 0, refusedByOurs = 0;
    for (int k = 0; k < 2; ++k) {
        s.Reset(uint32_t(0x54ff8c + k));
        s.escapeWhenDone = true;
        int32_t army[14];
        for (int i = 0; i < 7; ++i) army[i] = -1, army[7 + i] = 0;
        int16_t refCount = int16_t(3 + k), count = refCount;
        std::vector<uint8_t> unit(0x200, 0);
        const uint32_t fault = throwcatch::CallGuarded([&] {
            ref::CallThis<void*>(uistand::ImageAddress(0x551350), static_cast<void*>(unit.data()), static_cast<void*>(army), 1, 555,
                                 static_cast<void*>(&refCount), -1, static_cast<void*>(nullptr), -1,
                                 static_cast<void*>(nullptr), -1, static_cast<void*>(nullptr));
            ref::CallThis<int>(uistand::ImageAddress(0x54fea0), static_cast<void*>(unit.data()), 0);
        });
        ++probes;
        faults += fault != 0;
        std::printf("  probe %d: image fault %08x at %08x\n", k, fault, throwcatch::g_faultAt);

        h3::town::RecruitWorld rw;
        rw.game = &g;
        rw.creatures = &s.port.db.creatures;
        rw.tables = &s.port.heroTables;
        rw.localPlayer = local;
        rw.currentPlayer = local;
        rw.watchPlayer = s.world.watchPlayer;
        int32_t mine[14];
        for (int i = 0; i < 7; ++i) mine[i] = -1, mine[7 + i] = 0;
        s.world.refused = false;
        std::optional<h3::town::RecruitUnit> u =
            h3::town::ArmyRecruit(rw, {mine, mine + 7}, true, -1, {555, -1, -1, -1}, {&count, nullptr, nullptr, nullptr});
        if (!u)
            ++refusedByOurs;
        else if (RunRecruit(s.world, *u, rw) == -1 || s.Refused())
            ++refusedByOurs;
    }
    std::printf("  uitest21 crash probe: %d recruit dialogs of type 555, %d faults in the image, %d refused by ours\n",
                probes, faults, refusedByOurs);
    // The other rows whose background pointer names a picture in the LODs and whose DEF name is a LOD entry (a PCX
    // there: GetSprite parses it as a DEF): the image only, printed for the note.
    static const int kPcxRows[] = {-1832, -536, -507, -493, -479, -454, -167, -165, -163, -161, -72, -66, -54, -48, 342, 916};
    for (const int type : kPcxRows) {
        s.Reset(uint32_t(type));
        s.escapeWhenDone = true;
        int32_t army[14];
        for (int i = 0; i < 7; ++i) army[i] = 1, army[7 + i] = 1;
        int16_t refCount = 3;
        std::vector<uint8_t> unit(0x200, 0);
        int stage = 0;
        const uint32_t fault = throwcatch::CallGuarded([&] {
            ref::CallThis<void*>(uistand::ImageAddress(0x551350), static_cast<void*>(unit.data()), static_cast<void*>(army), 0, type,
                                 static_cast<void*>(&refCount), -1, static_cast<void*>(nullptr), -1,
                                 static_cast<void*>(nullptr), -1, static_cast<void*>(nullptr));
            stage = 1;
            ref::CallThis<int>(uistand::ImageAddress(0x54fea0), static_cast<void*>(unit.data()), 0);
            stage = 2;
            ref::CallThis<void>(uistand::ImageAddress(0x5502d0), static_cast<void*>(unit.data()));  // recruitUnit::close
            stage = 3;
        });
        std::printf("  uitest21 pcx row %d: stage %d, image fault %08x at %08x\n", type, stage, fault,
                    throwcatch::g_faultAt);

        // With a hero (an adventure dwelling's recruitUnit(hero, ...) GOG 0x551460): the war-machine rows read its
        // artifacts instead of NULL's. A blank record (every slot -1).
        std::vector<uint8_t> heroRec(0x500, 0xff);
        int heroStage = 0;
        const uint32_t heroFault = throwcatch::CallGuarded([&] {
            ref::CallThis<void*>(uistand::ImageAddress(0x551460), static_cast<void*>(unit.data()), static_cast<void*>(heroRec.data()), type,
                                 static_cast<void*>(&refCount), -1, static_cast<void*>(nullptr), -1,
                                 static_cast<void*>(nullptr), -1, static_cast<void*>(nullptr));
            heroStage = 1;
            ref::CallThis<int>(uistand::ImageAddress(0x54fea0), static_cast<void*>(unit.data()), 0);
            heroStage = 2;
            ref::CallThis<void>(uistand::ImageAddress(0x5502d0), static_cast<void*>(unit.data()));
            heroStage = 3;
        });
        std::printf("    with a hero: stage %d, image fault %08x at %08x\n", heroStage, heroFault, throwcatch::g_faultAt);
        CHECK(fault != 0 && heroFault != 0 && stage == 1 && heroStage == 1);
    }
    CHECK_EQ(faults, probes);
    CHECK_EQ(refusedByOurs, probes);
}
