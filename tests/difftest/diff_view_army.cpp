// The creature window (TViewArmyWindow, h3/ui/screens/view_army.h) on the screens' stand: game::viewArmy GOG 0x4c6c50
// over a hero's army (with or without the town it stands in), a town's garrison (with its garrison hero or without)
// and a bare group (no hero, no town); heroes with random primary skills (past 99 and below 0), secondary skills,
// morale/luck/speed/stat artifacts, the Angelic Alliance and the Spirit of Oppression, random flags and specialties
// (the creature upgrade heroes), towns of every type with random buildings (the upgraded dwellings, the tavern, the
// Castle's and Rampart's grail-like buildings), the players' resources around the upgrade's cost, the current player
// local or not; modal (hovers over every widget, right clicks: the help, the morale and luck boxes; upgrade and
// dismiss accepted or declined; OK or Escape) and as a quick view. And the bare creature (TViewArmyWindow(type, x, y,
// buttons) 0x5f4210 with doModal or doQuickView) over every creature. The image's game::viewArmy and the creature
// window are the stand's recorders: the test restores their entries for its own calls. Compared: the screens, the
// blits, the pointers, the message boxes, the heroes and the game's changed bytes (dismiss, upgrade), the players'
// resources, the hover latch, the animation timer and the rand state.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/h3m_stand.h"
#include "difftest/hero_stand.h"
#include "difftest/screen_stand.h"
#include "difftest/throw_catch.h"
#include "difftest/rng_trace.h"
#include "h3/game/town_data.h"
#include "h3/ui/screens/view_army.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::screens;

namespace {

namespace va {  // GOG addresses
constexpr uistand::GogAddr kViewArmy = 0x4c6c50, kCtorType = 0x5f4210, kDtor = 0x5f45e0, kDoModal = 0x5f47f0;
constexpr uistand::GogAddr kCenterWindow = 0x5ff240;
constexpr uistand::GogAddr kQuickWait = 0x530d30;  // TQuickTownWindow::quickWindowWait: TViewArmyWindow::quickView folded into it
constexpr uistand::GogAddr kDoQuickView = 0x602a40, kWindowManager = 0x699280, kHoverLatch = 0x68c660;
}  // namespace va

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
            DumpScreen(s.st.refShots[i], std::string(dir) + "/va" + std::to_string(c) + "_ref.bmp");
            DumpScreen(s.st.myShots[i], std::string(dir) + "/va" + std::to_string(c) + "_my.bmp");
            return;
        }
}

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

// The image function's original first bytes over the stand's recorder jump while the object lives.
class Restore {
public:
    Restore(const scrstand::Screens& s, uint32_t at) {
        const uint8_t* b = s.port.exe.At(at, 5);
        if (b) patch_ = std::make_unique<uistand::BytePatch>(at, std::vector<uint8_t>(b, b + 5));
    }
    bool Ok() const { return patch_ != nullptr; }

private:
    std::unique_ptr<uistand::BytePatch> patch_;
};

struct Rect {
    int x, y, w, h;
};
// The window's widgets (window coordinates).
const Rect kTargets[] = {{20, 21, 258, 19},  {21, 160, 100, 20}, {21, 48, 100, 130}, {154, 48, 122, 17},
                         {154, 66, 122, 17}, {154, 85, 122, 17}, {154, 104, 122, 17}, {154, 123, 122, 17},
                         {154, 142, 122, 17}, {154, 161, 122, 17}, {23, 189, 42, 38}, {77, 189, 42, 38},
                         {127, 186, 48, 36}, {179, 186, 48, 36}, {231, 186, 48, 36}, {20, 237, 46, 32},
                         {75, 237, 46, 32},  {216, 238, 64, 30}, {7, 285, 284, 19},  {20, 232, 192, 41},
                         {0, 0, 298, 311}};
constexpr int kTargetCount = int(sizeof kTargets / sizeof kTargets[0]);
// SoD_SP's numbers (a left click on them or on the morale and the luck explains the value; the HD stand's cases).
const Rect kNumbers[] = {{23, 189, 42, 38}, {77, 189, 42, 38}, {48, 209, 17, 18}, {101, 209, 18, 18},
                         {127, 202, 46, 20}, {179, 202, 46, 20}, {231, 202, 46, 20}, {75, 237, 48, 36}};
constexpr int kNumberCount = int(sizeof kNumbers / sizeof kNumbers[0]);
const Rect kDismiss{20, 237, 46, 32}, kUpgrade{75, 237, 46, 32}, kOk{216, 238, 64, 30};

void Click(scrstand::Screens& s, int x, int y, bool right) {
    Message m;
    m.codeX = m.mouseX = x;
    m.codeY = m.mouseY = y;
    m.id = kMsgMouseMove;
    s.Post(m);
    m.id = right ? kMsgRightDown : kMsgLeftDown;
    s.Post(m);
    m.id = right ? kMsgRightUp : kMsgLeftUp;
    s.Post(m);
}

// Hovers and right clicks over the window at (wx, wy), the upgrade or dismiss buttons now and then, the end (OK,
// Escape) or the quick view's right button up.
void PostGestures(std::mt19937& r, scrstand::Screens& s, int wx, int wy, bool quick, bool upgrade,
                  std::mt19937* sodsp = nullptr) {
    Message lost;
    lost.id = kMsgMouseMove;
    s.Post(lost);
    for (int i = Between(r, 0, 14); i > 0; --i) {
        const Rect& t = kTargets[r() % kTargetCount];
        const int px = wx + t.x + Between(r, 0, t.w - 1), py = wy + t.y + Between(r, 0, t.h - 1);
        if (quick || r() % 3) {
            Message m;
            m.codeX = m.mouseX = px;
            m.codeY = m.mouseY = py;
            m.id = kMsgMouseMove;
            s.Post(m);
        } else {
            Click(s, px, py, true);
        }
    }
    for (int i = sodsp ? int((*sodsp)() % 6) : 0; i > 0; --i) {
        const Rect& t = kNumbers[(*sodsp)() % (kNumberCount - 1)];
        const int px = wx + t.x + Between(*sodsp, 0, t.w - 1), py = wy + t.y + Between(*sodsp, 0, t.h - 1);
        const int how = quick ? 0 : int((*sodsp)() % 3);
        Message m;
        m.codeX = m.mouseX = px;
        m.codeY = m.mouseY = py;
        m.id = kMsgMouseMove;
        if (how == 0) s.Post(m);
        else Click(s, px, py, how == 1);
    }
    if (quick) {
        Message m;
        m.id = kMsgRightUp;
        s.Post(m);
        return;
    }
    const int end = upgrade ? 1 : int(r() % 3);
    if (end == 0) Click(s, wx + kDismiss.x + 10, wy + kDismiss.y + 10, false);
    if (end == 1) Click(s, wx + kUpgrade.x + 10, wy + kUpgrade.y + 10, false);
    if (r() % 2) Click(s, wx + kOk.x + 10, wy + kOk.y + 10, false);
    s.escapeWhenDone = true;
}

void RandomHero(std::mt19937& r, h3::game::HeroState& h, int id, const scrstand::PortData& d) {
    h = h3::game::HeroState();
    h.id = id;
    h.owner = int8_t(r() % 6 == 0 ? -1 : int(r() % 8));
    static const int8_t kPrimary[] = {-128, -5, -1, 0, 1, 2, 5, 12, 50, 98, 99, 100, 127};
    for (int k = 0; k < 4; ++k) h.primarySkill[k] = r() % 3 ? int8_t(r() % 20) : kPrimary[r() % 13];
    for (int k = 0; k < h3::game::kSecondarySkillCount; ++k)
        h.secSkill[k] = int8_t(r() % 3 == 0 ? r() % 4 : 0);
    static const int kArtifacts[] = {45, 46, 47, 48, 49, 50, 51, 84, 85, 96, 98, 99, 108, 129, 131, 132, 133, 0x60,
                                     4,  5,  6,  7,  8,  9,  10, 11, 12, 13, 14, 15, 16, 17, 34, 35, 36, 37, 38, 39};
    for (int k = 0; k < 19; ++k) h.bodyArtifacts[k] = {-1, -1};
    for (int k = Between(r, 0, 6); k > 0; --k)
        h.bodyArtifacts[r() % 13] = {kArtifacts[r() % (sizeof kArtifacts / sizeof kArtifacts[0])], -1};
    if (r() % 3 == 0) h.flags = uint32_t(r()) & 0x3fffffffu;
    for (int k = 0; k < 7; ++k) {
        h.armyTypes[k] = r() % 3 ? int32_t(r() % 150) : -1;
        if (h.armyTypes[k] != -1) h.armyTypes[k] = scrstand::RealCreature(d, h.armyTypes[k] % 145);
        const int big = int(r() % 6);
        h.armyCounts[k] = h.armyTypes[k] == -1 ? 0 : big == 0 ? int32_t(r() % 100000) : big == 1 ? 0 : 1 + int32_t(r() % 60);
    }
}

}  // namespace

// The cases, called by the test below and by the HD stand's (hd_diff_sodsp_windows.cpp) with SoD_SP's hooks kept:
// `sodsp` then sets the case's options and the mode on both sides.
void ViewArmyWindowCases(const std::function<void()>& sodsp);
TEST(Diff_ViewArmyWindow) { ViewArmyWindowCases({}); }

void ViewArmyWindowCases(const std::function<void()>& sodsp) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    std::mt19937 r(60606);
    h3::Random rng;
    s.st.ui.rng = &rng;
    int bad = 0, cases = 0, refused = 0, quick = 0, kinds[5] = {}, dialogs = 0, upgraded = 0, dismissed = 0;
    const int n = test::Cases(1200);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        g.playerTowns = {};
        g.mapKind = r() % 4 == 0 ? 0 : 2;
        const int local = int(r() % 8);
        for (auto& p : g.players)
            for (auto& v : p.resources) v = int32_t(r() % 3 == 0 ? r() % 40 : r() % 30000);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        const int current = r() % 5 == 0 ? int(r() % 8) : local;
        s.SetPlayers(local, local, current);
        // The heroes: one with the army, another as the town's garrison hero.
        const int heroA = int(r() % h3::game::kHeroCount), heroB = (heroA + 1 + int(r() % 100)) % h3::game::kHeroCount;
        RandomHero(r, g.heroes[size_t(heroA)], heroA, s.port);
        RandomHero(r, g.heroes[size_t(heroB)], heroB, s.port);
        h3::game::TownState town;
        town.type = uint8_t(r() % 9);
        town.owner = int8_t(r() % 5 == 0 ? -1 : int(r() % 8));
        town.built = (uint64_t(r()) << 32 | r()) & (r() % 2 ? ~0ull : 0x3ffffffffull);
        town.builtIncluded = town.built | (r() % 2 ? (uint64_t(r()) << 32 | r()) : 0);
        for (int k = 0; k < 7; ++k) {
            town.garrisonTypes[k] = r() % 3 ? scrstand::RealCreature(s.port, int(r() % 145)) : -1;
            town.garrisonCounts[k] = town.garrisonTypes[k] == -1 ? 0 : int32_t(r() % 3 == 0 ? r() % 5000 : 1 + r() % 30);
        }
        town.garrisonHero = r() % 2 ? heroB : -1;
        g.towns.assign(1, town);
        // The players' towns (the heroes' morale and luck read the owner's towns).
        for (int p = 0; p < 8; ++p) g.players[size_t(p)].townCount = 0;
        if (town.owner >= 0) {
            g.players[size_t(town.owner)].townCount = 1;
            g.playerTowns[size_t(town.owner)].count = 1;
            g.playerTowns[size_t(town.owner)].towns[0] = 0;
        }
        const int kind = int(r() % 5);  // 0 hero, 1 hero in the town, 2 garrison, 3 bare group, 4 bare creature
        ++kinds[kind];
        h3::game::HeroState* hero = kind <= 1 ? &g.heroes[size_t(heroA)]
                                    : kind == 2 && town.garrisonHero >= 0 ? &g.heroes[size_t(heroB)]
                                                                          : nullptr;
        h3::game::TownState* townPtr = kind == 1 || kind == 2 ? &g.towns[0] : nullptr;
        int32_t* types = kind <= 1 ? hero->armyTypes : g.towns[0].garrisonTypes;
        int32_t* counts = kind <= 1 ? hero->armyCounts : g.towns[0].garrisonCounts;
        int slot = -1;
        for (int k = 0, start = int(r() % 7); k < 7 && slot < 0; ++k)
            if (types[(start + k) % 7] != -1) slot = (start + k) % 7;
        if (kind != 4 && slot < 0) continue;
        bool upgradeEnd = false;
        if (kind != 4 && kind != 3 && r() % 2) {  // the town's base creature with its upgraded dwelling (the upgrade)
            const int level = int(r() % 7);
            types[slot] = h3::game::kTownCreatures[town.type][level];
            if (r() % 4) g.towns[0].builtIncluded |= h3::game::BuildingBit(37 + level);
            upgradeEnd = r() % 2;
            if (r() % 2)
                for (auto& v : g.players[size_t(current)].resources) v = int32_t(r() % 4 == 0 ? r() % 100 : 50000 + r() % 1000);
        }
        const int creature = scrstand::RealCreature(s.port, int(r() % 145));
        const bool quickView = r() % 4 == 0;
        const bool showDismiss = r() % 2 != 0;
        const bool centered = kind == 4 && r() % 2;  // the Hill Fort's, the altar's and the transformer's
        const int wx = r() % 3 ? 0x77 : Between(r, 0, 502), wy = r() % 3 ? 0x14 : Between(r, 0, 289);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        const int hover = r() % 2 ? -1 : 200 + int(r() % 26);
        uistand::At<int32_t>(va::kHoverLatch) = hover;
        s.world.viewArmyHover = hover;
        std::mt19937 rs(uint32_t(c) * 2654435761u + 0x5f439bu);  // the SoD_SP cases' own stream
        if (sodsp) sodsp();
        PostGestures(r, s, wx, wy, quickView, upgradeEnd, sodsp ? &rs : nullptr);
        for (int k = 0; k < 8; ++k) s.Answer(r() % 2 ? 0x7805 : 0x7806);
        const uint32_t seed = uint32_t(r());
        ref::CallCdecl<void>(ref::Addr{0x61841f, 0}, seed);
        rng.Seed(seed);
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        {
            Restore a(s, va::kViewArmy), b(s, va::kCtorType), d(s, va::kDtor), e(s, va::kDoModal), q(s, va::kQuickWait);
            if (!a.Ok() || !b.Ok() || !d.Ok() || !e.Ok() || !q.Ok()) {
                test::Fail(__FILE__, __LINE__, "the image's entries");
                return;
            }
            if (kind == 4) {
                std::vector<uint8_t> window(0x100, 0);
                ref::CallThis<void*>(va::kCtorType, static_cast<void*>(window.data()), creature, wx, wy, int(!quickView));
                if (centered) ref::CallThis<void>(va::kCenterWindow, static_cast<void*>(window.data()), -1, -1);
                if (quickView) {
                    void* wm = reinterpret_cast<void*>(uintptr_t(uistand::At<uint32_t>(va::kWindowManager)));
                    ref::CallThis<void>(va::kDoQuickView, wm, static_cast<void*>(window.data()));
                } else {
                    ref::CallThis<void>(va::kDoModal, static_cast<void*>(window.data()));
                }
                ref::CallThis<void>(va::kDtor, static_cast<void*>(window.data()));
            } else {
                uint8_t* group = kind <= 1 ? s.RefHero(heroA) + 0x91 : s.RefTown(0) + 0xe0;
                void* refHero = hero ? static_cast<void*>(s.RefHero(hero->id)) : nullptr;
                void* refTown = townPtr ? static_cast<void*>(s.RefTown(0)) : nullptr;
                void* game = static_cast<void*>(s.refGame);
                ref::CallThis<void>(va::kViewArmy, game, static_cast<void*>(group), slot, refHero, refTown, wx, wy,
                                    int(showDismiss), int(quickView));
            }
        }
        uistand::g_clock = clock0;
        const int32_t before = kind == 4 ? 0 : types[slot];
        if (kind == 4)
            ViewCreature(s.world, creature, wx, wy, !quickView, quickView, centered);
        else
            ViewArmy(s.world, h3::town::ArmyRef{types, counts}, slot, hero, townPtr, wx, wy, showDismiss, quickView);
        quick += quickView;
        dialogs += int(s.refDialogs.size());
        if (kind != 4) {
            upgraded += types[slot] != before && types[slot] != -1;
            dismissed += types[slot] == -1;
        }
        std::string d = s.Compare();
        if (d.empty()) d = s.CompareHeroes();
        if (d.empty()) {
            h3::game::TownState back;
            h3::game::TownFromBytes(s.RefTown(0), back);
            if (std::memcmp(back.garrisonTypes, g.towns[0].garrisonTypes, sizeof back.garrisonTypes) != 0 ||
                std::memcmp(back.garrisonCounts, g.towns[0].garrisonCounts, sizeof back.garrisonCounts) != 0)
                d = "the garrison";
        }
        for (int p = 0; p < 8 && d.empty(); ++p) {
            const uint8_t* pl = s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * p;
            for (int k = 0; k < 7; ++k)
                if (h3mtest::U32At(pl + 0x9c + 4 * k) != uint32_t(g.players[size_t(p)].resources[size_t(k)]))
                    d = "the resources of player " + std::to_string(p);
        }
        if (d.empty() && uistand::At<int32_t>(va::kHoverLatch) != s.world.viewArmyHover) d = "the hover latch";
        if (d.empty() && uistand::At<uint32_t>(uistand::g::kTimers) != s.st.ui.timers[0]) d = "the animation timer";
        if (d.empty() && !(rngtrace::SameRng(ref::Addr{0x61842c, 0}, rng))) d = "the rand state";
        ++cases;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty()) DumpFirstDifference(s, c);
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " (kind " + std::to_string(kind) + ", slot " +
                                               std::to_string(slot) + ", quick " + std::to_string(quickView) + "): " + d);
    }
    // uitest19, a crash probe (re/notes/crash_proof.md): a bare group whose stack has type -2 (a hacked save). The
    // image's TViewArmyWindow(group, ...) GOG 0x5f3b50 copies row -2 of akCreatureTypeTraits (the exe's data right
    // below the table: readable), formats the name with getArmyName's "" (0x5f3d4a) and faults in the portrait (the
    // row's DEF name pointer is 0x2a); ours refuses the type (Creature: past the table).
    int probes = 0, probeFaults = 0, probeRefused = 0;
    for (int k = 0; k < 2; ++k) {
        h3::map::NewMapGame& g = s.game;
        h3::game::TownState town = g.towns.empty() ? h3::game::TownState() : g.towns[0];
        for (int q = 0; q < 7; ++q) {
            town.garrisonTypes[q] = -1;
            town.garrisonCounts[q] = 0;
        }
        town.garrisonTypes[0] = -2;
        town.garrisonCounts[0] = 1 + k * 20;
        town.garrisonHero = -1;
        g.towns.assign(1, town);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        PostGestures(r, s, 0x77, 0x14, false, false);
        uint32_t fault = 0;
        {
            Restore a(s, va::kViewArmy), b(s, va::kCtorType), d(s, va::kDtor), e(s, va::kDoModal), q(s, va::kQuickWait);
            if (!a.Ok() || !b.Ok() || !d.Ok() || !e.Ok() || !q.Ok()) {
                test::Fail(__FILE__, __LINE__, "the image's entries");
                return;
            }
            void* group = static_cast<void*>(s.RefTown(0) + 0xe0);
            void* game = static_cast<void*>(s.refGame);
            fault = throwcatch::CallGuarded([&] {
                ref::CallThis<void>(va::kViewArmy, game, group, 0, static_cast<void*>(nullptr),
                                    static_cast<void*>(nullptr), 0x77, 0x14, 0, 0);
            });
        }
        ViewArmy(s.world, h3::town::ArmyRef{g.towns[0].garrisonTypes, g.towns[0].garrisonCounts}, 0, nullptr, nullptr,
                 0x77, 0x14, false, false);
        ++probes;
        probeFaults += fault == 0xC0000005u;
        probeRefused += s.Refused();
    }
    std::printf("  uitest19 crash probe: %d windows over a type -2 stack, %d faults in the image, %d refused by ours\n",
                probes, probeFaults, probeRefused);
    CHECK_EQ(probeFaults, probes);
    CHECK_EQ(probeRefused, probes);
    s.st.ui.rng = nullptr;
    std::printf("  %d windows (%d not reproduced, %d quick): %d hero, %d hero in town, %d garrison, %d bare group, "
                "%d creature; %d message boxes, %d upgraded, %d dismissed\n",
                cases, refused, quick, kinds[0], kinds[1], kinds[2], kinds[3], kinds[4], dialogs, upgraded, dismissed);
    CHECK(cases > 0 && upgraded > 0 && dismissed > 0);
    CHECK_EQ(bad, 0);
}
