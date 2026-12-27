// The adventure window's frame (src/h3/ui/advmap/adv_window.h) on the screens' stand (screen_stand.h): the image's
// TAdventureMapWindow and ours are built over the same random game (the local player's heroes and towns, the current
// hero and town, the players' flags, teams and dead players), drawn, and then get the same random operations - the
// hero and town lists (locators, knobs, highlights), the buttons (sleep, spell, quest log, elevation, sleep image,
// player colours), the resource bar, the chat text, hovers over the frame (the rollover line), right clicks (the quick
// views and help popups), and advManager's bottom views (updBottomView with every override, the resource and text
// messages, the new turn and enemy turn animations on the test clock). After every operation the screens, the update
// rectangles, the pointers, the quick views and popups, the window's fields and the bottom view state are compared.
#include <windows.h>

#include <intrin.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "difftest/hero_stand.h"
#include "difftest/quest_stand.h"
#include "difftest/screen_stand.h"
#include "h3/ui/advmap/adv_window.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::advmap;

namespace {

namespace aw {  // GOG addresses
constexpr uistand::GogAddr kCtor = 0x401510, kDtor = 0x402b10, kAnimateBottom = 0x402b90, kDrawBottom = 0x402bc0;
constexpr uistand::GogAddr kRightSelect = 0x402e70, kHover = 0x403010, kHeroKnob = 0x403220, kTownKnob = 0x403280;
constexpr uistand::GogAddr kHeroLocators = 0x4032e0, kTownLocators = 0x403420, kHeroLocator = 0x403560, kTownLocator = 0x4037a0;
constexpr uistand::GogAddr kHighlight = 0x4038c0, kQuestLog = 0x4039b0, kSleepButton = 0x403ba0, kSpellButton = 0x403bf0;
constexpr uistand::GogAddr kElevation = 0x403c40, kSleepImage = 0x403cc0, kResourceDisplay = 0x403f00, kChatText = 0x403f20;
constexpr uistand::GogAddr kButtons = 0x403f60, kDrawWindow = 0x5ff020, kUpdateScreen = 0x602bd0;
constexpr uistand::GogAddr kUpdBottomView = 0x415de0, kBvResMsg = 0x416060, kBvMessage = 0x416210, kOverride = 0x415d60;
constexpr uistand::GogAddr kHeroQuickView = 0x416590, kTownQuickView = 0x4167a0, kLaunchSample = 0x59a590;
constexpr uistand::GogAddr kLastHover = 0x65f228, kLastLevel = 0x65f234, kLastImage = 0x65f240;
constexpr uistand::GogAddr kBroadcast = 0x5fede0, kSendChat = 0x5547c0, kCheatCode = 0x402450;
constexpr uistand::GogAddr kGoSolo = 0x691209, kSoloPos = 0x69120c, kVisibilityBit = 0x69ccbc, kConfig = 0x698758;
constexpr uistand::GogAddr kCompleteDrawAllCells = 0x699538, kAdvManager = 0x699268;
constexpr uint32_t kGameTeams = 0x1f879, kGameDead = 0x1f636;
}  // namespace aw

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }
template <class T>
T Rd(const uint8_t* p, int off) {
    T v;
    std::memcpy(&v, p + off, sizeof v);
    return v;
}
void Wr32(uint8_t* p, int off, uint32_t v) { std::memcpy(p + off, &v, 4); }
void Trace(const char* what, int a = 0, int b = 0) {
    static const bool on = std::getenv("H3_TRACE") != nullptr;
    if (on) std::printf("    %s %d %d\n", what, a, b), std::fflush(stdout);
}

scrstand::Screens* g_s = nullptr;
// The screens' comparison and, on a surface of HD's (whole pictures there), the rectangles of the screen updates too.
std::string Same(scrstand::Screens& s) {
    std::string d = s.Compare();
    if (!d.empty() || !uistand::g_surface.picture) return d;
    const std::vector<uistand::Blit>&image = s.st.refBlits, &ours = s.st.host.blits;
    const auto text = [](const std::vector<uistand::Blit>& v, size_t i) {
        if (i >= v.size()) return std::string("none");
        return std::to_string(v[i].l) + "," + std::to_string(v[i].t) + "-" + std::to_string(v[i].r) + "," + std::to_string(v[i].b);
    };
    for (size_t i = 0; i < image.size() || i < ours.size(); ++i)
        if (text(image, i) != text(ours, i)) return "screen update " + std::to_string(i) + ": image " + text(image, i) + ", ours " + text(ours, i);
    return d;
}
std::string Fmt(const char* f, int a, int b = 0, int c = 0, int d = 0) {
    char buf[96];
    std::snprintf(buf, sizeof buf, f, a, b, c, d);
    return buf;
}
void __fastcall RecHeroQuick(void*, void*, int hero, int x, int y, int shadow) {
    if (g_s) g_s->refCalls.push_back(Fmt("heroQuick %d %d %d %d", hero, x, y, shadow & 0xff));
}
void __fastcall RecTownQuick(void*, void*, int town, int x, int y, int shadow) {
    if (g_s) g_s->refCalls.push_back(Fmt("townQuick %d %d %d %d", town, x, y, shadow & 0xff));
}
void __fastcall RecSendChat(const char* text, int toWho) {
    if (g_s) g_s->refCalls.push_back(std::string("chat ") + text + Fmt(" %d", toWho));
}
void __fastcall RecLaunchSample(const char* name, int time, int channel) {
    if (g_s) g_s->refCalls.push_back(std::string("sample ") + name + Fmt(" %d %d", time, channel));
}

void __stdcall RefExitProcess(unsigned code) {
    std::printf("    the image called ExitProcess(%u) from 0x%x\n", code, unsigned(uintptr_t(_ReturnAddress())));
    if (g_s)
        for (const std::string& e : g_s->st.refErrors) std::printf("    error box: %s\n", e.c_str());
    std::fflush(stdout);
    ExitProcess(code);
}

class Host : public AdvWindowHost {
public:
    void HeroQuickView(int hero, int x, int y, bool shadow) override {
        s->host.calls.push_back(Fmt("heroQuick %d %d %d %d", hero, x, y, shadow));
    }
    void TownQuickView(int town, int x, int y, bool shadow) override {
        s->host.calls.push_back(Fmt("townQuick %d %d %d %d", town, x, y, shadow));
    }
    // updateQuestLogButton's scan: the case's huts and guards (uitest9; none on most cases: the image's lists are
    // empty then). A quest text ours does not reproduce refuses the case where the scan reaches it.
    bool QuestActive(int player) override {
        if (!quests) return false;
        const h3::map::MapObjects& o = s->game.map.map.objects;
        auto one = [&](int32_t quest, uint8_t visited) {
            if (quest < 0 || size_t(quest) >= o.quests.size()) return false;
            const std::optional<bool> a = h3::ui::screens::QuestActiveForPlayer(o.quests[size_t(quest)], visited, player, *quests->log.quests);
            if (!a) s->world.Refuse(__LINE__);
            return a.value_or(false);
        };
        for (const h3::map::SeerHut& h : o.seerHuts)
            if (one(h.quest, h.visited)) return true;
        for (const h3::map::QuestGuard& g : o.questGuards)
            if (one(g.quest, g.visited)) return true;
        return false;
    }
    void LaunchSample(const char* name, int time, int channel) override {
        s->host.calls.push_back(std::string("sample ") + name + Fmt(" %d %d", time, channel));
    }
    void CheckCheatCode(std::string&) override {}
    void SendChat(const char* text, int toWho) override {
        s->host.calls.push_back(std::string("chat ") + text + Fmt(" %d", toWho));
    }
    scrstand::Screens* s = nullptr;
    const queststand::Texts* quests = nullptr;
};

h3::game::HeroState RandomHero(std::mt19937& r, int id, int owner, const scrstand::PortData& d) {
    h3::game::HeroState h;
    h.id = id;
    h.owner = int8_t(r() % 6 == 0 ? -1 : owner);
    if (r() % 3)
        std::strncpy(h.name, d.db.heroes[size_t(id)].name.c_str(), sizeof h.name - 1);
    else
        for (int k = Between(r, 1, 12); k > 0; --k) h.name[k - 1] = char('a' + r() % 26);
    h.heroClass = int32_t(r() % h3::game::kHeroClassCount);
    h.picture = uint8_t(r() % h3::game::kHeroCount);
    h.movement = r() % 5 == 0 ? 0 : Between(r, 0, 3200);
    h.maxMovement = Between(r, 1000, 2500);
    h.spellPoints = int16_t(r() % 5 == 0 ? Between(r, 0, 400) : Between(r, 0, 60));
    for (int k = 0; k < 4; ++k) h.primarySkill[k] = int8_t(r() % 8 == 0 ? Between(r, -5, 120) : Between(r, 0, 15));
    for (int k = 0; k < 7; ++k) {
        h.armyTypes[k] = r() % 3 ? -1 : scrstand::RealCreature(d, int(r() % 145));
        h.armyCounts[k] = h.armyTypes[k] == -1 ? 0 : (r() % 6 == 0 ? Between(r, 9990, 60000) : Between(r, 1, 300));
    }
    h.level = int16_t(Between(r, 1, 30));
    return h;
}

h3::game::TownState RandomTown(std::mt19937& r, int owner, const scrstand::PortData& d) {
    h3::game::TownState t;
    t.type = uint8_t(r() % 9);
    t.owner = int8_t(owner);
    t.builtThisTurn = uint8_t(r() % 4 == 0);
    t.built = 0;
    for (int k = 0; k < 44; ++k)
        if (r() % 3 == 0) t.built |= h3::game::BuildingBit(k);
    t.builtIncluded = t.built;
    if (r() % 2) t.builtIncluded |= h3::game::BuildingBit(15);
    for (int k = 0; k < 7; ++k) {
        t.garrisonTypes[k] = r() % 3 ? -1 : scrstand::RealCreature(d, int(r() % 145));
        t.garrisonCounts[k] = t.garrisonTypes[k] == -1 ? 0 : (r() % 6 == 0 ? Between(r, 9990, 60000) : Between(r, 1, 300));
    }
    t.garrisonHero = r() % 4 == 0 ? int32_t(r() % 20) : -1;
    t.name = r() % 2 ? std::string("Town") + char('A' + r() % 26) : std::string("Steadwick");
    return t;
}

}  // namespace

TEST(Diff_AdvWindow) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    uistand::Stand& st = s.st;
    g_s = &s;
    st.Patch(aw::kHeroQuickView, uistand::Jump(aw::kHeroQuickView, reinterpret_cast<const void*>(&RecHeroQuick)));
    st.Patch(aw::kTownQuickView, uistand::Jump(aw::kTownQuickView, reinterpret_cast<const void*>(&RecTownQuick)));
    st.Patch(aw::kLaunchSample, uistand::Jump(aw::kLaunchSample, reinterpret_cast<const void*>(&RecLaunchSample)));
    ref::HookImport("KERNEL32.dll", "ExitProcess", reinterpret_cast<const void*>(&RefExitProcess));
    // The game's fonts (g_tinyFont, g_smallFont, g_mediumFont: the bottom views' measurements, the help popups' size).
    st.SetGlobal(uistand::GogAddr(0x698a04), uint32_t(uintptr_t(uistand::Stand::RefGetFont("tiny.fnt"))));
    st.SetGlobal(uistand::GogAddr(0x698a08), uint32_t(uintptr_t(uistand::Stand::RefGetFont("smalfont.fnt"))));
    st.SetGlobal(uistand::GogAddr(0x698a0c), uint32_t(uintptr_t(uistand::Stand::RefGetFont("medfont.fnt"))));
    Host host;
    host.s = &s;
    queststand::Texts questTexts;
    queststand::MakeTexts(s, questTexts);
    queststand::ImageSeerNames seerNames;
    seerNames.Install(s);
    queststand::ImageLists imageQuests;
    int questCases = 0, extraOps = 0, extraKinds[5] = {}, helpIds[16] = {};
    std::vector<uint8_t> refAdv(0x400, 0);
    st.SetGlobal(aw::kAdvManager, uint32_t(uintptr_t(refAdv.data())));

    std::mt19937 r(4401);
    int bad = 0, cases = 0, ops = 0, refused = 0, hovers = 0, texts = 0, quicks = 0, popups = 0, views[9] = {};
    int animations = 0, keyPresses = 0, goSolos = 0, chatsSent = 0;
    size_t lastChatCalls = 0;
    st.Patch(aw::kSendChat, uistand::Jump(aw::kSendChat, reinterpret_cast<const void*>(&RecSendChat)));
    st.Patch(aw::kCheatCode, {0xC3});  // checkAdvCheatCode: the host's (not compared)
    st.SetGlobal(aw::kGoSolo, 0);
    st.SetGlobal(aw::kSoloPos, 0);
    st.SetGlobal(aw::kVisibilityBit & ~3u, uistand::At<uint32_t>(aw::kVisibilityBit & ~3u));
    std::vector<uint8_t> config(0x100);
    std::memcpy(config.data(), reinterpret_cast<void*>(uintptr_t(aw::kConfig)), config.size());
    const int n = test::Cases(160);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        g.playerTowns = {};
        g.towns.clear();
        for (int i = 0; i < h3::game::kHeroCount; ++i) g.heroes[size_t(i)] = h3::game::HeroState{}, g.heroes[size_t(i)].id = i;
        g.date.day = uint16_t(1 + r() % 7);
        g.date.week = uint16_t(1 + r() % 4);
        g.date.month = uint16_t(1 + r() % 12);
        if (r() % 6 == 0) g.date.day = 1;
        std::vector<int> pool;
        for (int i = 0; i < h3::game::kHeroCount; ++i) pool.push_back(i);
        std::shuffle(pool.begin(), pool.end(), r);
        size_t next = 0;
        AdvWindowWorld w;
        for (int p = 0; p < 8; ++p) {
            h3::map::PlayerState& ps = g.players[size_t(p)];
            ps.human = uint8_t(r() % 2);
            const int heroes = r() % 4 == 0 ? Between(r, 6, 8) : Between(r, 0, 6);
            ps.heroCount = int8_t(heroes);
            ps.heroes.fill(-1);
            for (int k = 0; k < heroes; ++k) {
                const int id = pool[next++];
                ps.heroes[size_t(k)] = id;
                g.heroes[size_t(id)] = RandomHero(r, id, p, s.port);
            }
            ps.currentHero = heroes && r() % 3 ? ps.heroes[size_t(r() % uint32_t(heroes))] : -1;
            const int towns = r() % 4 == 0 ? Between(r, 6, 10) : Between(r, 0, 5);
            h3::map::PlayerTowns& pt = g.playerTowns[size_t(p)];
            pt.towns.fill(-1);
            pt.count = int8_t(towns);
            ps.townCount = int8_t(towns);
            for (int k = 0; k < towns; ++k) {
                pt.towns[size_t(k)] = int8_t(g.towns.size());
                g.towns.push_back(RandomTown(r, p, s.port));
            }
            ps.currentTown = int8_t(towns && r() % 3 ? pt.towns[size_t(r() % uint32_t(towns))] : -1);
            const std::string nm = r() % 2 ? "Red" : "Someone";
            ps.name.fill(0);
            std::memcpy(ps.name.data(), nm.c_str(), nm.size());
            w.isDead[size_t(p)] = uint8_t(r() % 5 == 0);
            w.teams[size_t(p)] = int8_t(r() % 3 ? p : r() % 3);
            s.world.playerIsLocal[size_t(p)] = 0;
        }
        const int local = int(r() % 8);
        s.world.playerIsLocal[size_t(local)] = uint8_t(r() % 4 != 0);
        if (r() % 4) g.players[size_t(local)].human = 1;
        s.SetPlayers(local, r() % 3 ? local : int(r() % 8), r() % 3 ? local : int(r() % 8));
        s.SyncGame();
        for (size_t t = 0; t < g.towns.size(); ++t) herotest::PutVcStr(s.RefTown(int(t)) + h3::game::kTownNameOffset, g.towns[t].name);
        for (int p = 0; p < 8; ++p) {
            uint8_t* e = s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * p;
            e[0x3f] = uint8_t(g.players[size_t(p)].currentTown);
            std::memcpy(e + 0xcc, g.players[size_t(p)].name.data(), 21);
            s.refGame[aw::kGameTeams + p] = uint8_t(w.teams[size_t(p)]);
            s.refGame[aw::kGameDead + p] = w.isDead[size_t(p)];
        }
        s.Reset(uint32_t(r()));
        // uitest9: seer huts and quest guards on half the cases (their own stream): the quest log button's scan.
        std::mt19937 rq(uint32_t(c) * 7919u + 13u);
        {
            h3::map::MapObjects& o = g.map.map.objects;
            o.quests.clear();
            o.seerHuts.clear();
            o.questGuards.clear();
            host.quests = nullptr;
            if (rq() % 2) {
                auto met = [&] { return uint8_t(rq() % 3 == 0 ? rq() : rq() % 2 ? 0 : 1u << local); };
                for (int k = queststand::Between(rq, 0, 4); k > 0; --k) {
                    h3::map::SeerHut h;
                    if (rq() % 8 != 0) {
                        h.quest = int32_t(o.quests.size());
                        o.quests.push_back(queststand::RandomQuest(rq, true, s));
                        if (rq() % 5 == 0) o.quests.back().seerHut = 0;  // a save's flag (type_quest::load reads it)
                    }
                    h.visited = met();
                    h.name = uint8_t(rq() % std::max<size_t>(1, s.port.db.texts.seerHut.names.size()));
                    o.seerHuts.push_back(h);
                }
                for (int k = queststand::Between(rq, 0, 4); k > 0; --k) {
                    h3::map::QuestGuard q;
                    if (rq() % 8 != 0) {
                        q.quest = int32_t(o.quests.size());
                        o.quests.push_back(queststand::RandomQuest(rq, false, s));
                        if (rq() % 5 == 0) o.quests.back().seerHut = 1;
                    }
                    q.visited = met();
                    o.questGuards.push_back(q);
                }
                imageQuests.Install(s.refGame, o);
                if (imageQuests.built) {
                    host.quests = &questTexts;
                    ++questCases;
                } else {
                    imageQuests.Restore();
                    o.quests.clear();
                    o.seerHuts.clear();
                    o.questGuards.clear();
                }
            }
        }
        std::mt19937 r9(uint32_t(c) * 104723u + 9u);  // uitest9: the extra operations' stream
        w.sw = &s.world;
        w.host = &host;
        w.completeDrawAllCells = r() % 8 == 0;
        uint8_t visibility = uint8_t(1u << (r() % 8));
        uistand::At<uint8_t>(aw::kVisibilityBit) = visibility;
        w.mapVisibilityBit = &visibility;
        uistand::At<uint8_t>(aw::kGoSolo) = 0;
        w.goSolo = 0;
        st.SetGlobal(aw::kCompleteDrawAllCells, uint32_t(w.completeDrawAllCells));
        uistand::At<int32_t>(aw::kLastHover) = -1;
        uistand::At<int32_t>(aw::kLastLevel) = -1;
        uistand::At<int32_t>(aw::kLastImage) = -1;
        std::fill(refAdv.begin(), refAdv.end(), uint8_t(0));
        BottomViewState bv;

        std::vector<uint8_t> refWin(0xa0, 0);
        void* rw = refWin.data();
        Trace("case", c);
        ref::CallThis<void*>(aw::kCtor, rw);
        Trace("ref built");
        Wr32(refAdv.data(), 0x44, uint32_t(uintptr_t(rw)));
        ref::CallThis<void>(aw::kDrawWindow, rw, 1, kAllWidgetsLow, kAllWidgetsHigh);
        const uistand::Surface& surface = uistand::g_surface;  // the window is the whole screen's (HD: of any size)
        const int updateW = surface.picture ? surface.w : 800, updateH = surface.picture ? surface.h : 600;
        ref::CallThis<void>(aw::kUpdateScreen, static_cast<void*>(st.refWm), 0, 0, updateW, updateH);
        Trace("ref drawn");
        auto mine = std::make_unique<AdvWindow>(w);
        Trace("mine built");
        mine->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        st.wm->UpdateFull(0, 0, updateW, updateH);
        std::string d = Same(s);
        const int steps = Between(r, 8, 40);
        for (int k = 0; k < steps && d.empty() && !s.Refused(); ++k) {
            if (r() % 3 == 0) uistand::g_clock += uint32_t(Between(r, 0, 6000));
            const uint32_t clock0 = uistand::g_clock;
            uint32_t refEnd = clock0;
            const int a = Between(r, -1, 6), b = int(r() % 2), u = int(r() % 2);
            const int op = int(r() % 23);
            Trace("op", k, op);
            auto runRef = [&](auto f) {
                f();
                refEnd = uistand::g_clock;
                uistand::g_clock = clock0;
            };
            switch (op) {
            case 0:
                runRef([&] { ref::CallThis<void>(aw::kHeroLocators, rw, a, b, u); });
                mine->UpdateHeroLocators(a, b != 0, u != 0);
                break;
            case 1:
                runRef([&] { ref::CallThis<void>(aw::kTownLocators, rw, a, b, u); });
                mine->UpdateTownLocators(a, b != 0, u != 0);
                break;
            case 2: {
                const int which = Between(r, -1, 4);
                runRef([&] { ref::CallThis<void>(aw::kHeroLocator, rw, which, b, u); });
                mine->UpdateHeroLocator(which, b != 0, u != 0);
                break;
            }
            case 3: {
                const int which = Between(r, 0, 4);
                runRef([&] { ref::CallThis<void>(aw::kTownLocator, rw, which, b, u); });
                mine->UpdateTownLocator(which, b != 0, u != 0);
                break;
            }
            case 4:
                runRef([&] { ref::CallThis<void>(aw::kHighlight, rw, b); });
                mine->HighlightLocators(b != 0);
                break;
            case 5:
                runRef([&] { ref::CallThis<void>(aw::kHeroKnob, rw, b); });
                mine->DoHeroKnob(b != 0);
                break;
            case 6:
                runRef([&] { ref::CallThis<void>(aw::kTownKnob, rw, b); });
                mine->DoTownKnob(b != 0);
                break;
            case 7:
                runRef([&] { ref::CallThis<void>(aw::kQuestLog, rw, b); });
                mine->UpdateQuestLogButton(b != 0);
                break;
            case 8:
            case 9: {
                const int hero = r() % 4 == 0 ? -1 : int(r() % h3::game::kHeroCount);
                void* rh = hero == -1 ? nullptr : static_cast<void*>(s.RefHero(hero));
                if (op == 8) {
                    runRef([&] { ref::CallThis<void>(aw::kSleepButton, rw, rh); });
                    mine->UpdateSleepButton(hero);
                } else {
                    runRef([&] { ref::CallThis<void>(aw::kSpellButton, rw, rh); });
                    mine->UpdateSpellButton(hero);
                }
                break;
            }
            case 10: {
                const int level = int(r() % 2);
                bool ra = false;
                runRef([&] { ra = ref::CallThis<uint8_t>(aw::kElevation, rw, level) != 0; });
                if (ra != mine->SetElevationToggleImage(level)) d = "elevation result";
                break;
            }
            case 11: {
                const int image = int(r() % 2);
                runRef([&] { ref::CallThis<void>(aw::kSleepImage, rw, image); });
                mine->SetSleepImage(image);
                break;
            }
            case 12:
                runRef([&] { ref::CallThis<void>(aw::kButtons, rw, b, u); });
                mine->UpdateButtons(b != 0, u != 0);
                break;
            case 13:
                runRef([&] { ref::CallThis<void>(aw::kResourceDisplay, rw, b, u); });
                mine->UpdateResourceDisplay(b != 0, u != 0);
                break;
            case 14:
                runRef([&] { ref::CallThis<void>(aw::kChatText, rw, b); });
                mine->DrawChatText(b != 0);
                break;
            case 15:
            case 16: {
                // A point over the frame's widgets (or anywhere).
                int hx = Between(r, 0, 799), hy = Between(r, 0, 599);
                if (r() % 4) {
                    const Widget* t = mine->widgets[r() % mine->widgets.size()];
                    hx = t->x + Between(r, 0, std::max(0, t->width - 1));
                    hy = t->y + Between(r, 0, std::max(0, t->height - 1));
                }
                if (r() % 5 == 0) uistand::At<int32_t>(aw::kLastHover) = w.lastHover = -2;
                bool ra = false;
                runRef([&] { ra = ref::CallThis<uint8_t>(uistand::CalledAt(0x40eb47, aw::kHover), rw, hx, hy) != 0; });  // (HD.TE's movement points)
                if (ra != mine->ProcessHover(hx, hy)) d = "hover result";
                ++hovers;
                if (!mine->rolloverTextWidget->text.empty()) ++texts;
                break;
            }
            case 17: {
                const int id = r() % 3 ? int(r() % 44) : (r() % 2 ? 200 : Between(r, 1000, 1016));
                // The movement bar of an empty row: HD.TE's handler (0x010bd8a0) shows the bytes before the heroes. The bar
                // is not active then, so no click finds it.
                if (surface.picture)
                    if (const Widget* bar = mine->GetWidget(id); bar && !(bar->status & kStActive) &&
                                                                 Lists().HeroSlot(id) >= 0)
                        break;
                uistand::RefMessage m;
                m.id = kMsgMouseMove;
                m.codeX = kEvRightSelect;
                m.codeY = id;
                bool ra = false;
                const size_t callsBefore = s.host.calls.size(), dialogsBefore = s.host.dialogs.size();
                runRef([&] { ra = ref::CallThis<uint8_t>(uistand::CalledAt(0x408955, aw::kRightSelect), rw, static_cast<void*>(&m)) != 0; });
                if (ra != mine->ProcessRightSelect(id)) d = "right select result of " + std::to_string(id) + ": " + std::to_string(ra);
                if (s.host.calls.size() > callsBefore) ++quicks;
                if (s.host.dialogs.size() > dialogsBefore) ++popups;
                break;
            }
            case 18:
            case 19: {
                // advManager's bottom view: an override first (sometimes), then the update.
                if (r() % 2) {
                    int view = int(r() % 9);
                    const int time = r() % 3 ? -1 : Between(r, 0, 9000);
                    // The hero and town views of a player without a current hero or town dereference null in the
                    // original (the game never asks for them then).
                    const h3::map::PlayerState& cur = g.players[size_t(s.world.currentPlayer)];
                    if ((view == 3 && cur.currentHero == -1) || (view == 4 && cur.currentTown == -1)) view = 0;
                    runRef([&] { ref::CallThis<void>(aw::kOverride, static_cast<void*>(refAdv.data()), view, time); });
                    OverrideBottomView(bv, w, view, time);
                    if (uistand::g_clock != refEnd) d = "clock reads (override)";
                }
                const int force = int(r() % 2);
                const uint32_t c1 = uistand::g_clock;
                Trace("upd", force, Rd<int32_t>(refAdv.data(), 0x398));
                ref::CallThis<void>(aw::kUpdBottomView, static_cast<void*>(refAdv.data()), force, b, u);
                Trace("ref upd done", Rd<int32_t>(refAdv.data(), 0x394));
                refEnd = uistand::g_clock;
                uistand::g_clock = c1;
                UpdBottomView(bv, *mine, force != 0, b != 0, u != 0);
                if (bv.type >= 0 && bv.type < 9) ++views[bv.type];
                break;
            }
            case 20: {
                std::string text;
                for (int q = Between(r, 0, 12); q > 0; --q) text += std::string(r() % 5 ? " " : "\n") + char('a' + r() % 26) + "word";
                if (r() % 2) {
                    const int res = r() % 4 == 0 ? -1 : int(r() % 7), qty = r() % 3 ? Between(r, 0, 2000) : int(r());
                    runRef([&] { ref::CallThis<void>(aw::kBvResMsg, static_cast<void*>(refAdv.data()), text.c_str(), res, qty); });
                    BvResMsg(bv, *mine, text.c_str(), res, qty);
                } else {
                    runRef([&] { ref::CallThis<void>(aw::kBvMessage, static_cast<void*>(refAdv.data()), text.c_str()); });
                    BvMessage(bv, *mine, text.c_str());
                }
                // bvMessage's own time is -1, already past: its view is never seen. Shown here with a time of its own.
                if (uistand::g_clock != refEnd) d = "clock reads (message)";
                constexpr int kShownFor = 3000;
                const uint32_t shownAt = uistand::g_clock;
                ref::CallThis<void>(aw::kOverride, static_cast<void*>(refAdv.data()), int(BottomViewState::kMessage), kShownFor);
                ref::CallThis<void>(aw::kUpdBottomView, static_cast<void*>(refAdv.data()), 1, 1, 1);
                refEnd = uistand::g_clock;
                uistand::g_clock = shownAt;
                OverrideBottomView(bv, mine->world, BottomViewState::kMessage, kShownFor);
                UpdBottomView(bv, *mine, true, true, true);
                if (bv.type >= 0 && bv.type < 9) ++views[bv.type];
                break;
            }
            case 22: {
                // Keys through the window: the chat edit activates on Tab, takes the letters, sends on Enter or F1..F8
                // (sendChat's cheat scanner off, ::sendChat recorded), clears on Escape.
                const int keys = Between(r, 1, 8);
                for (int q = 0; q < keys && d.empty(); ++q) {
                    Message m;
                    uint32_t ck = uistand::g_clock;
                    m.id = kMsgKeyDown;
                    switch (r() % 8) {
                    case 0: m.codeX = kKeyTab; break;
                    case 1: m.codeX = kKeyEnter; break;
                    case 2: m.codeX = kKeyEscape; break;
                    case 3: m.codeX = 0x3b + int(r() % 8); break;
                    default: m.codeX = 'a' + int(r() % 26); break;
                    }
                    if (r() % 12 == 0) {  // "gosolo" typed whole
                        for (char ch : std::string("gosolo")) {
                            Message t = m;
                            t.codeX = ch;
                            uistand::RefMessage rm = uistand::ToRef(t, uint32_t(uintptr_t(rw)));
                            ref::CallThis<int>(aw::kBroadcast, rw, static_cast<void*>(&rm));
                            uistand::g_clock = ck;
                            mine->BroadcastMessage(t);
                            ck = uistand::g_clock;
                        }
                        ++goSolos;
                    }
                    uistand::RefMessage rm = uistand::ToRef(m, uint32_t(uintptr_t(rw)));
                    const int ra = ref::CallThis<int>(aw::kBroadcast, rw, static_cast<void*>(&rm));
                    refEnd = uistand::g_clock;
                    uistand::g_clock = ck;
                    const int ma = mine->BroadcastMessage(m);
                    if (ra != ma) d = "key result " + std::to_string(ra) + " vs " + std::to_string(ma);
                    const uint8_t* edit = Rd<const uint8_t*>(refWin.data(), 0x58);
                    if (d.empty() && (herotest::VcStr(edit + 0x30) != mine->chatEdit->text || edit[0x70] != mine->chatEdit->activated))
                        d = "chat edit '" + herotest::VcStr(edit + 0x30) + "' vs '" + mine->chatEdit->text + "'";
                    if (d.empty() && (uistand::At<uint8_t>(aw::kGoSolo) != w.goSolo ||
                                      uistand::At<uint8_t>(aw::kVisibilityBit) != visibility))
                        d = "gosolo state";
                    if (d.empty() && uistand::g_clock != refEnd) d = "clock reads (keys)";
                    if (d.empty()) d = Same(s);
                    ++keyPresses;
                    if (!s.host.calls.empty() && s.host.calls.back().compare(0, 5, "chat ") == 0 && s.host.calls.size() != lastChatCalls)
                        ++chatsSent, lastChatCalls = s.host.calls.size();
                }
                break;
            }
            case 21: {
                uistand::g_clock += uint32_t(Between(r, 0, 300));
                const uint32_t c1 = uistand::g_clock;
                ref::CallThis<void>(aw::kAnimateBottom, rw, b);
                refEnd = uistand::g_clock;
                uistand::g_clock = c1;
                mine->AnimateBottomView(b != 0);
                ++animations;
                break;
            }
            }
            ++ops;
            if (s.Refused()) break;
            if (d.empty() && uistand::g_clock != refEnd) d = "clock reads";
            if (d.empty()) d = Same(s);
            if (d.empty() && (Rd<int32_t>(refWin.data(), 0x64) != mine->topHero || Rd<int32_t>(refWin.data(), 0x68) != mine->topTown))
                d = "top hero/town " + std::to_string(Rd<int32_t>(refWin.data(), 0x64)) + "/" +
                    std::to_string(Rd<int32_t>(refWin.data(), 0x68)) + " vs " + std::to_string(mine->topHero) + "/" +
                    std::to_string(mine->topTown);
            if (d.empty() && (Rd<int32_t>(refAdv.data(), 0x394) != bv.type || Rd<int32_t>(refAdv.data(), 0x398) != bv.override_ ||
                              Rd<uint32_t>(refAdv.data(), 0x39c) != bv.deadline))
                d = "bottom view state";
            if (d.empty() && uistand::At<int32_t>(aw::kLastHover) != w.lastHover) d = "hover latch";
            if (!d.empty() && bv.type == 3) {
                const h3::game::HeroState& hh = g.heroes[size_t(g.players[size_t(s.world.currentPlayer)].currentHero)];
                for (int q = 0; q < 7; ++q) d += " " + std::to_string(hh.armyTypes[q]) + "/" + std::to_string(hh.armyCounts[q]);
            }
            if (!d.empty()) d = "view " + std::to_string(bv.type) + " op " + std::to_string(k) + " (" + std::to_string(op) + "): " + d;
            // uitest9: an extra operation after a third of the steps (its own stream): a right click on the rollover
            // text or the resource bar's help widgets (convertID2HelpID's last ids), a burst of bottom view animations
            // (the enemy turn's sand wraps), the same after the local game position changed (the enemy turn view's
            // player switch), an override and the update twice (forced, then not: the views' early returns), the
            // quest log button.
            if (d.empty() && !s.Refused() && r9() % 3 == 0) {
                const int x = int(r9() % 5);
                ++extraOps;
                ++extraKinds[x];
                const int xb = int(r9() % 2), xu = int(r9() % 2);
                uint32_t xEnd = uistand::g_clock;
                switch (x) {
                case 0: {
                    static const int kIds[] = {200,  1001, 1002, 1003, 1004, 1005, 1006, 1007,
                                               1008, 1009, 1010, 1011, 1012, 1013, 1014, 1015};
                    const int id = kIds[r9() % std::size(kIds)];
                    uistand::RefMessage m;
                    m.id = kMsgMouseMove;
                    m.codeX = kEvRightSelect;
                    m.codeY = id;
                    const uint32_t c1 = uistand::g_clock;
                    const bool ra = ref::CallThis<uint8_t>(uistand::CalledAt(0x408955, aw::kRightSelect), rw, static_cast<void*>(&m)) != 0;
                    xEnd = uistand::g_clock;
                    uistand::g_clock = c1;
                    if (ra != mine->ProcessRightSelect(id)) d = "right select result of " + std::to_string(id) + ": " + std::to_string(ra);
                    ++helpIds[id == 200 ? 0 : id - 1000];
                    break;
                }
                case 1:
                case 2: {
                    if (x == 2) {
                        // The lists' first rows back to 0 (as a turn change leaves them): the new local player's
                        // lists may be shorter than the old one's.
                        s.SetPlayers(int(r9() % 8), s.world.watchPlayer, s.world.currentPlayer);
                        Wr32(refWin.data(), 0x64, 0);
                        Wr32(refWin.data(), 0x68, 0);
                        mine->topHero = mine->topTown = 0;
                    }
                    for (int q = queststand::Between(r9, 4, 30); q > 0 && d.empty(); --q) {
                        uistand::g_clock += uint32_t(queststand::Between(r9, 30, 160));
                        const uint32_t c1 = uistand::g_clock;
                        ref::CallThis<void>(aw::kAnimateBottom, rw, xb);
                        const uint32_t e1 = uistand::g_clock;
                        uistand::g_clock = c1;
                        mine->AnimateBottomView(xb != 0);
                        ++animations;
                        if (uistand::g_clock != e1) d = "clock reads (animation burst)";
                        if (d.empty()) d = Same(s);
                        if (s.Refused()) break;
                    }
                    xEnd = uistand::g_clock;
                    break;
                }
                case 3: {
                    static const int kViews[] = {1, 2, 2, 3, 4, 6, 7};
                    int view = kViews[r9() % std::size(kViews)];
                    const h3::map::PlayerState& cur = g.players[size_t(s.world.currentPlayer)];
                    if ((view == 3 && cur.currentHero == -1) || (view == 4 && cur.currentTown == -1)) view = 2;
                    const uint32_t c1 = uistand::g_clock;
                    ref::CallThis<void>(aw::kOverride, static_cast<void*>(refAdv.data()), view, -1);
                    ref::CallThis<void>(aw::kUpdBottomView, static_cast<void*>(refAdv.data()), 1, xb, xu);
                    ref::CallThis<void>(aw::kUpdBottomView, static_cast<void*>(refAdv.data()), 0, xb, xu);
                    xEnd = uistand::g_clock;
                    uistand::g_clock = c1;
                    OverrideBottomView(bv, w, view, -1);
                    UpdBottomView(bv, *mine, true, xb != 0, xu != 0);
                    UpdBottomView(bv, *mine, false, xb != 0, xu != 0);
                    if (bv.type >= 0 && bv.type < 9) ++views[bv.type];
                    break;
                }
                case 4: {
                    const uint32_t c1 = uistand::g_clock;
                    ref::CallThis<void>(aw::kQuestLog, rw, xb);
                    xEnd = uistand::g_clock;
                    uistand::g_clock = c1;
                    mine->UpdateQuestLogButton(xb != 0);
                    break;
                }
                }
                if (!s.Refused()) {
                    if (d.empty() && uistand::g_clock != xEnd) d = "clock reads";
                    if (d.empty()) d = Same(s);
                    if (d.empty() && (Rd<int32_t>(refAdv.data(), 0x394) != bv.type || Rd<int32_t>(refAdv.data(), 0x398) != bv.override_ ||
                                      Rd<uint32_t>(refAdv.data(), 0x39c) != bv.deadline))
                        d = "bottom view state";
                    if (!d.empty())
                        d = "view " + std::to_string(bv.type) + " uitest9 op " + std::to_string(k) + " (" + std::to_string(x) + "): " + d;
                }
            }
        }
        mine.reset();
        ref::CallThis<void>(aw::kDtor, rw);
        imageQuests.Restore();
        g.map.map.objects.quests.clear();
        g.map.map.objects.seerHuts.clear();
        g.map.map.objects.questGuards.clear();
        host.quests = nullptr;
        ++cases;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    g_s = nullptr;
    std::memcpy(reinterpret_cast<void*>(uintptr_t(aw::kConfig)), config.data(), config.size());
    std::printf("  %d windows (%d not reproduced), %d operations, %d hovers (%d with text), %d quick views, %d popups, "
                "%d animations; bottom views:",
                cases, refused, ops, hovers, texts, quicks, popups, animations);
    for (int v : views) std::printf(" %d", v);
    std::printf("\n");
    std::printf("  %d keys (%d gosolo), %d lines sent\n", keyPresses, goSolos, chatsSent);
    std::printf("  uitest9: %d cases with quests, %d extra operations (help clicks %d, bursts %d, bursts after a local "
                "player change %d, view pairs %d, quest buttons %d)\n",
                questCases, extraOps, extraKinds[0], extraKinds[1], extraKinds[2], extraKinds[3], extraKinds[4]);
    std::printf("  uitest9: help clicks by id (200, 1001..1015):");
    for (int v : helpIds) std::printf(" %d", v);
    std::printf("\n");
    CHECK(questCases > 0);
    CHECK(extraOps > 0);
    CHECK(texts > 0);
    CHECK(keyPresses > 0);
    CHECK(chatsSent > 0);
    CHECK(quicks > 0);
    CHECK(views[3] > 0 && views[4] > 0 && views[1] > 0);
    CHECK_EQ(bad, 0);
}
