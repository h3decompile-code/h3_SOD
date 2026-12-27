// The adventure map's right-click quick views (h3/ui/screens/quick_views.h) on the screens' stand: TQuickHeroWindow
// over a random hero (owner, portrait, skills past 99 and below 1, mana, army, the Disguise levels -1..3 and an odd
// one, the three view levels, the map kinds for the expert disguise's creature range, the players' alignments),
// TQuickTownWindow over a random town (type, built and included buildings, built this turn, the silo, the garrison
// hero and army, the four view levels) and over a garrison, and TQuickCreatureWindow (creature, counts under and over
// 1000, the view levels, the four dispositions, the cost). Each window built by the image's constructor and by ours,
// placed alike (advManager's placement or TQuickTownWindow::center) and run with heroWindowManager::doQuickView until a
// right button up (mouse moves before it); the screens, the update rectangles and the pointers are compared. The view
// level choices (identify levels, teams, thieves' guilds) are covered by the adventure manager's tests of the callers.
#include <windows.h>
#undef DialogBox  // the window class of h3/ui/dialog.h

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "difftest/hd_plus_watch.h"
#include "difftest/hero_stand.h"
#include "difftest/screen_stand.h"
#include "h3/game/hero_level.h"
#include "h3/ui/screens/quick_views.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::screens;

namespace {

namespace qv {  // GOG addresses
constexpr uistand::GogAddr kHeroCtor = 0x52ead0, kHeroDelete = 0x52f3a0, kTownCtor = 0x530120, kGarrisonCtor = 0x5307d0;
constexpr uistand::GogAddr kTownDelete = 0x5307a0, kCenter = 0x530ca0, kCreatureCtor = 0x52f8c0, kCreatureDelete = 0x52fcf0;
constexpr uistand::GogAddr kDoQuickView = 0x602a40, kWindowManager = 0x699280;
constexpr uistand::GogAddr kCreatureTable = 0x6703b8;
constexpr uint32_t kGameSetupAlignment = 0x1f6a0 + 0x10;
// heroWindow's fields.
constexpr size_t kType = 0x10, kX = 0x18, kY = 0x1c, kWidth = 0x20, kHeight = 0x24;
}  // namespace qv

int ReportFault(const EXCEPTION_POINTERS* e) {
    std::fprintf(stderr, "  [image fault 0x%08lx at 0x%p]\n", e->ExceptionRecord->ExceptionCode,
                 e->ExceptionRecord->ExceptionAddress);
    return EXCEPTION_EXECUTE_HANDLER;
}

template <class F>
bool Guarded(F f) {
    __try {
        f();
        return true;
    } __except (ReportFault(GetExceptionInformation())) {
        return false;
    }
}

int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

int32_t Get32(const uint8_t* p) {
    int32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
void Put32(uint8_t* p, int32_t v) { std::memcpy(p, &v, 4); }

void RandomArmy(std::mt19937& r, scrstand::Screens& s, int32_t* types, int32_t* counts) {
    const int fill = Between(r, 0, 7);
    for (int k = 0; k < 7; ++k) {
        types[k] = int(r() % 7) < fill ? scrstand::RealCreature(s.port, int(r() % 145)) : -1;
        const int big = int(r() % 5);
        counts[k] = types[k] == -1 ? 0 : big == 0 ? 1 + int(r() % 9) : big == 1 ? 9990 + int(r() % 30000) : 1 + int(r() % 1200);
    }
}

// The image's window at the place ours takes (advManager's limit arithmetic over the window's own size).
void PlaceRef(uint8_t* w, int x, int y, bool shadow, int margin = 1) {
    const int width = Get32(w + qv::kWidth), height = Get32(w + qv::kHeight);
    auto limit = [](int lo, int v, int hi) { return v < lo ? lo : v > hi ? hi : v; };
    Put32(w + qv::kX, limit(width / 2, x, h3::ui::Layout().w - margin - width / 2) - width / 2);
    Put32(w + qv::kY, limit(height / 2, y, h3::ui::Layout().h - margin - height / 2) - height / 2);
    if (!shadow) Put32(w + qv::kType, Get32(w + qv::kType) & ~0x10);
}

}  // namespace

TEST(Diff_MapQuickViews) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    std::mt19937 r(31337);
    QuickViewWorld qw;
    qw.screens = &s.world;
    qw.wholeScreen = h3::ui::Layout().hd;  // as the adventure screen opens them
    qw.aiValueBeforeTable = Get32(reinterpret_cast<const uint8_t*>(uintptr_t(qv::kCreatureTable - 0x74 + 0x40)));
    int bad = 0, cases = 0, refused = 0, pastArmyCases = 0, pastArmyCompared = 0;
    int kinds[4] = {};
    const int n = test::Cases(600);
    // A hero whose army QR-F-3 hacked gets its army back in the next case: the hacked types are for that hero's own
    // view; a later town with the hero in its garrison draws them unchecked (town::getArmy), and a type without a
    // cprsmall frame faults the image's CSprite::Draw (GOG 0x47c574, H3_FULL case 347).
    int hackedHero = -1;
    int32_t hackedTypes[7] = {}, hackedCounts[7] = {};
    int ownerPastCases = 0, ownerPastCompared = 0, ownerMoraleCompared = 0;
    std::array<uint8_t, 0x1cc> refSetup{};  // the image's setup record and mapInfo, read by TH-F10's owners
    h3::map::MapHeader refHeader = s.game.map.header;
    qw.setupRecord = &refSetup;
    qw.header = &refHeader;
    for (int c = 0; c < n && bad < 8; ++c) {
        bool pastArmyCase = false, ownerPastCase = false, ownerMorale = false;
        h3::map::NewMapGame& g = s.game;
        if (hackedHero >= 0) {
            std::memcpy(g.heroes[size_t(hackedHero)].armyTypes, hackedTypes, sizeof hackedTypes);
            std::memcpy(g.heroes[size_t(hackedHero)].armyCounts, hackedCounts, sizeof hackedCounts);
            hackedHero = -1;
        }
        g.players = {};
        g.playerTowns = {};
        g.towns.clear();
        g.mapKind = Between(r, 0, 2);
        const int local = int(r() % 8);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        for (int p = 0; p < 8; ++p) {
            qw.alignment[size_t(p)] = r() % 6 == 0 ? -1 : int(r() % 9);
            Put32(s.refGame + qv::kGameSetupAlignment + 4 * p, qw.alignment[size_t(p)]);
        }
        const int kind = int(r() % 4);
        ++kinds[kind];
        const int hero = int(r() % h3::game::kHeroCount);
        h3::map::Garrison garrison;
        int level = 0;
        if (kind == 0) {
            h3::game::HeroState& h = g.heroes[size_t(hero)];
            h.owner = int8_t(r() % 5 == 0 ? -1 : int(r() % 8));
            h.picture = uint8_t(r() % 156);
            for (int k = 0; k < 4; ++k) h.primarySkill[k] = int8_t(Between(r, -5, 127));
            h.spellPoints = int16_t(r() % 3 == 0 ? r() % 1000 : r() % 60);
            RandomArmy(r, s, h.armyTypes, h.armyCounts);
            static const int kDisguise[] = {-1, -1, -1, 0, 1, 2, 3, 5};
            h.disguisePower = kDisguise[r() % 8];
            level = Between(r, 0, 2);
            // QR-F-3, a stream of its own: with a disguise of none..advanced, hacked army types
            // (rows below the table, past it, the static blocks, a constant-section row) whose AI value the scan
            // compares. Kept only when every row is known and the winner has a cprsmall frame (types -2..148; past them
            // the image's draw reads heap memory).
            static std::mt19937 pastArmy(0xd15601);
            if (h.disguisePower >= 0 && h.disguisePower <= 2) {
                static const int32_t kPast[] = {-8, -7, -6, -5, -4, -3, -2, 150, 151, 155, 160, 170, 181, 555, 580, -596};
                int32_t types[7];
                std::memcpy(types, h.armyTypes, sizeof types);
                for (int k = Between(pastArmy, 1, 3); k > 0; --k)
                    types[pastArmy() % 7] = kPast[pastArmy() % (sizeof kPast / sizeof kPast[0])];
                auto ai = [&](int32_t t) -> std::optional<int32_t> {
                    if (t == -1) return qw.aiValueBeforeTable;
                    if (t >= 0 && size_t(t) < s.port.db.creatures.size()) return s.port.db.creatures[size_t(t)].aiValue;
                    return h3::game::CreatureRowI32(s.port.heroTables, t, 0x40);
                };
                bool known = true;
                int32_t winner = -1;
                for (int k = 0; k < 7 && known; ++k) {
                    const std::optional<int32_t> a = ai(types[k]), b = ai(winner);
                    known = a && b;
                    if (known && (winner == -1 || *a > *b)) winner = types[k];
                }
                // No winner (the empty slot's value, read before the table, beat every type): each slot shows its
                // own type, so every hacked type then needs a frame too (past them the image's CSprite::Draw,
                // GOG 0x47c574, reads past the def's frames).
                auto framed = [](int32_t t) { return t >= -2 && t < 149; };
                bool drawnFramed = winner != -1 ? framed(winner) : true;
                if (winner == -1)
                    for (int k = 0; k < 7; ++k) drawnFramed = drawnFramed && (types[k] == -1 || framed(types[k]));
                if (known && drawnFramed) {
                    hackedHero = hero;
                    std::memcpy(hackedTypes, h.armyTypes, sizeof hackedTypes);
                    std::memcpy(hackedCounts, h.armyCounts, sizeof hackedCounts);
                    for (int k = 0; k < 7; ++k)
                        if (types[k] != h.armyTypes[k]) {
                            h.armyTypes[k] = types[k];
                            h.armyCounts[k] = types[k] == -1 ? 0 : Between(pastArmy, 1, 50);
                        }
                    pastArmyCase = true;
                    ++pastArmyCases;
                }
            }
            // TH-F10, a stream of its own: an Expert disguise of a hacked owner 8..127 (a save's signed owner byte): the
            // scan's alignment is the dword at game +0x1f6b0 + 4 * owner, the setup record's next fields (8..110) or
            // mapInfo's first bytes (111..127). Level 2 on half of them: the morale and luck too, whose Grail town test
            // reads m_players[owner]'s towns over the hero records (QR1-T12a). The window's background takes the
            // owner's colours from the 8-player palette first (past it: memory ours does not hold), so ours refuses
            // every such case; the image's blits differ by those colours (seen 2026-12-11).
            static std::mt19937 ownerPast(0x52ead0);
            if (ownerPast() % 5 == 0) {
                h.owner = int8_t(8 + ownerPast() % 120);
                h.disguisePower = 3;
                level = ownerPast() % 2 ? 1 : 2;
                ownerMorale = level == 2;
                ownerPastCase = true;
                ++ownerPastCases;
            }
        } else if (kind == 1) {
            h3::game::TownState t;
            t.type = uint8_t(r() % 9);
            t.owner = int8_t(r() % 4 == 0 ? -1 : int(r() % 8));
            t.built = (uint64_t(r()) << 32 | r()) & (r() % 2 ? ~0ull : 0x3ffffull);
            t.builtIncluded = t.built | (r() % 2 ? (uint64_t(r()) << 32 | r()) : 0);
            t.builtThisTurn = uint8_t(r() % 2);
            t.garrisonHero = r() % 3 == 0 ? int32_t(r() % 156) : -1;
            t.name = "Town " + std::to_string(r() % 1000);
            t.x = uint8_t(r() % 36), t.y = uint8_t(r() % 36), t.z = 0;
            RandomArmy(r, s, t.garrisonTypes, t.garrisonCounts);
            g.towns.push_back(t);
            level = Between(r, 0, 3);
        } else if (kind == 2) {
            garrison.owner = uint8_t(r() % 3 == 0 ? 0xff : r() % 8);
            RandomArmy(r, s, garrison.army.types, garrison.army.counts);
            level = Between(r, 0, 3);
        } else {
            level = Between(r, 0, 1);
        }
        const int creature = scrstand::RealCreature(s.port, int(r() % 145));
        int count = r() % 3 == 0 ? 1000 + int(r() % 50000) : 1 + int(r() % 999);
        const int disposition = Between(r, 0, 3), cost = int(r() % 2000000);
        if (kind == 3) {
            // uitest9 (its own stream): a single creature (the window's singular names). A creature type outside
            // 0..148 is not drawn: the portrait's frame (type + 2) is past TwCrPort.def's 151 frames, which the
            // original's CSprite indexes unchecked.
            std::mt19937 cq(uint32_t(c) * 2711u + 5u);
            if (cq() % 3 == 0) count = 1;
        }
        s.SetPlayers(local, local, local);
        s.SetCastleOpen(0);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        std::memcpy(refSetup.data(), s.refGame + 0x1f6a0, refSetup.size());
        std::memcpy(refHeader.raw.data(), s.refGame + 0x1f86c, refHeader.raw.size());
        static char townName[32];
        if (kind == 1) {
            // The name (VC6 std::string at +0xc4: allocator, pointer, length, capacity): the stand leaves it alone.
            std::snprintf(townName, sizeof townName, "%s", g.towns[0].name.c_str());
            uint8_t* rec = s.RefTown(0) + 0xc4;
            Put32(rec + 4, int32_t(uintptr_t(townName)));
            Put32(rec + 8, int32_t(std::strlen(townName)));
            Put32(rec + 12, int32_t(sizeof townName - 1));
        }
        const int px = Between(r, -50, h3::ui::Layout().w + 50), py = Between(r, -50, h3::ui::Layout().h + 50);
        const bool shadow = r() % 3 != 0;
        // The input: mouse moves (some with buttons that do not end the view), then the right button up.
        for (int i = Between(r, 0, 5); i > 0; --i) {
            Message m;
            m.id = r() % 4 == 0 ? kMsgRightDown : kMsgMouseMove;
            m.codeX = m.mouseX = Between(r, 0, 799);
            m.codeY = m.mouseY = Between(r, 0, 599);
            s.Post(m);
        }
        Message end;
        end.id = r() % 4 == 0 ? kMsgLeftDown : kMsgRightUp;
        s.Post(end);

        const uint32_t clock0 = uint32_t(r());
        if (std::getenv("H3_TRACE")) {
            std::fprintf(stderr, "case %d: kind %d level %d hero %d", c, kind, level, hero);
            if (kind == 0) {
                const h3::game::HeroState& th = g.heroes[size_t(hero)];
                std::fprintf(stderr, " picture %d disguise %d army", int(th.picture), th.disguisePower);
                for (int k = 0; k < 7; ++k) std::fprintf(stderr, " %d", th.armyTypes[k]);
            } else if (kind == 1) {
                std::fprintf(stderr, " town type %d army", int(g.towns[0].type));
                for (int k = 0; k < 7; ++k) std::fprintf(stderr, " %d", g.towns[0].garrisonTypes[k]);
            } else if (kind == 2) {
                std::fprintf(stderr, " garrison army");
                for (int k = 0; k < 7; ++k) std::fprintf(stderr, " %d", garrison.army.types[k]);
            } else {
                std::fprintf(stderr, " creature %d count %d", creature, count);
            }
            std::fprintf(stderr, "\n");
        }
        uistand::g_clock = clock0;
        std::vector<uint8_t> window(0x200, 0);
        std::vector<uint8_t> refGarrison(0x40, 0);
        refGarrison[0] = garrison.owner;
        std::memcpy(refGarrison.data() + 4, &garrison.army, sizeof garrison.army);
        if (!Guarded([&] {
                uint8_t* w = window.data();
                switch (kind) {
                case 0: ref::CallThis<void*>(qv::kHeroCtor, static_cast<void*>(w), s.RefHero(hero), level); break;
                case 1: ref::CallThis<void*>(qv::kTownCtor, static_cast<void*>(w), s.RefTown(0), level); break;
                case 2:
                    ref::CallThis<void*>(qv::kGarrisonCtor, static_cast<void*>(w), static_cast<void*>(refGarrison.data()),
                                         level);
                    break;
                default:
                    ref::CallThis<void*>(qv::kCreatureCtor, static_cast<void*>(w), level, creature, count, disposition, cost);
                    break;
                }
                if (kind == 2)
                    ref::CallThis<void>(qv::kCenter, static_cast<void*>(w), px, py);
                else
                    PlaceRef(w, px, py, kind == 3 || shadow, kind == 3 ? MonsterViewMargin(qw) : 1);
                void* wm = reinterpret_cast<void*>(uintptr_t(uistand::At<uint32_t>(qv::kWindowManager)));
                ref::CallThis<void>(qv::kDoQuickView, wm, static_cast<void*>(w));
                const uint32_t del = kind == 0 ? qv::kHeroDelete : kind == 3 ? qv::kCreatureDelete : qv::kTownDelete;
                ref::CallThis<void*>(del, static_cast<void*>(w), 0);
            })) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
            break;
        }
        uistand::g_clock = clock0;
        switch (kind) {
        case 0: {
            QuickHeroWindow w(qw, g.heroes[size_t(hero)], level);
            PlaceQuickView(w, px, py, shadow, qw.wholeScreen);
            w.ui.wm->DoQuickView(&w);
            break;
        }
        case 1: {
            QuickTownWindow w(qw, g.towns[0], level);
            PlaceQuickView(w, px, py, shadow, qw.wholeScreen);
            w.ui.wm->DoQuickView(&w);
            break;
        }
        case 2: {
            QuickTownWindow w(qw, garrison, level);
            PlaceQuickView(w, px, py, true, qw.wholeScreen);
            w.ui.wm->DoQuickView(&w);
            break;
        }
        default: {
            QuickCreatureWindow w(qw, level, creature, count, disposition, cost);
            PlaceQuickView(w, px, py, true, qw.wholeScreen, MonsterViewMargin(qw));
            w.ui.wm->DoQuickView(&w);
            break;
        }
        }
        ++cases;
        const std::string d = s.Compare();
        if (s.Refused()) {
            ++refused;
            continue;
        }
        pastArmyCompared += pastArmyCase;
        ownerPastCompared += ownerPastCase;
        ownerMoraleCompared += ownerMorale;
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " (kind " + std::to_string(kind) + ", level " +
                                               std::to_string(level) + "): " + d);
    }
    std::printf("  %d quick views (%d not reproduced): %d heroes, %d towns, %d garrisons, %d creatures\n", cases, refused,
                kinds[0], kinds[1], kinds[2], kinds[3]);
    std::printf("  QR-F-3: %d disguised heroes with hacked army types (%d compared)\n", pastArmyCases, pastArmyCompared);
    CHECK(cases > 0);
    std::printf("  TH-F10: %d Expert disguises of an owner 8..127 (%d compared: none expected)\n", ownerPastCases,
                ownerPastCompared);
    CHECK(pastArmyCompared > 0);
    CHECK(ownerPastCases > 0);
    CHECK_EQ(ownerPastCompared, 0);
    CHECK_EQ(ownerMoraleCompared, 0);
    CHECK_EQ(bad, 0);
}

namespace {

namespace qa {  // GOG addresses
constexpr uistand::GogAddr kHeroQuickView = 0x416590, kTownQuickView = 0x4167a0, kGarrisonQuickView = 0x416f80;
constexpr uistand::GogAddr kMonsterQuickView = 0x417150, kQuickWait = 0x530d30, kCreatureCtor = 0x52f8c0;
constexpr uistand::GogAddr kCurWatchPlayer = 0x69778c, kNetLocalGamePos = 0x69cca8, kAdvManager = 0x699268;
constexpr uint32_t kGameTeams = 0x1f879, kGameGarrisons = 0x4e3ac;
}  // namespace qa

// What the image's quick view showed: the window's place, type and widget count (the view level shows in the count),
// or the creature window's arguments.
struct Shown {
    int x = 0, y = 0, type = 0, widgets = 0;
    int level = -1, creature = 0, count = 0, disposition = 0, cost = 0;
    int calls = 0;
};
Shown g_shown;
uint32_t g_fakeVtable[8];
void* __fastcall FakeDelete(void* self, void*, int) { return self; }
// TQuickCreatureWindow's constructor (thiscall, five arguments): the arguments kept, a stand-in object (its scalar
// deleting destructor does nothing; 256 x 256 as the dialog's size).
void* __fastcall FakeCreatureCtor(uint8_t* self, void*, int level, int creature, int count, int disposition, int cost) {
    g_shown.level = level, g_shown.creature = creature, g_shown.count = count, g_shown.disposition = disposition;
    g_shown.cost = cost;
    for (uint32_t& e : g_fakeVtable) e = uint32_t(uintptr_t(&FakeDelete));
    Put32(self, int32_t(uintptr_t(g_fakeVtable)));
    Put32(self + qv::kWidth, 256);
    Put32(self + qv::kHeight, 256);
    Put32(self + qv::kType, 0x12);
    return self;
}
void __fastcall RecQuickWait(const uint8_t* window) {
    ++g_shown.calls;
    g_shown.x = Get32(window + qv::kX);
    g_shown.y = Get32(window + qv::kY);
    g_shown.type = Get32(window + qv::kType);
    g_shown.widgets = (Get32(window + 0x38) - Get32(window + 0x34)) / 4;  // m_widgets (VC6: allocator, first, last)
}

}  // namespace

namespace {
// Where the window stands on the surface: ours places it on the 800x600 canvas, which is centred, or on the whole screen.
int OnScreenX(const h3::ui::Window& w) { return w.x + (w.fullScreen ? 0 : h3::ui::Layout().centerX); }
int OnScreenY(const h3::ui::Window& w) { return w.y + (w.fullScreen ? 0 : h3::ui::Layout().centerY); }
}  // namespace

// The quick views' choices: advManager::heroQuickView / townQuickView / garrisonQuickView / monsterQuickView of the
// image against ours over random players, teams, heroes with Visions (identify levels and ranges), thieves' guilds,
// the debug view and the watching player; the windows' place, type and widget count (the view level) are compared,
// and the creature window's level, disposition and cost (the image's constructor is replaced by a recorder).
TEST(Diff_MapQuickViewLevels) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    std::mt19937 r(4242);
    QuickViewWorld qw;
    qw.screens = &s.world;
    qw.wholeScreen = h3::ui::Layout().hd;  // as the adventure screen opens them
    qw.aiValueBeforeTable = Get32(reinterpret_cast<const uint8_t*>(uintptr_t(qv::kCreatureTable - 0x74 + 0x40)));
    qw.spells = &s.port.db.spells;
    uistand::BytePatch waitPatch(qa::kQuickWait, uistand::Jump(qa::kQuickWait, reinterpret_cast<const void*>(&RecQuickWait)));
    uistand::BytePatch ctorPatch(qa::kCreatureCtor,
                                 uistand::Jump(qa::kCreatureCtor, reinterpret_cast<const void*>(&FakeCreatureCtor)));
    const uint32_t savedAdv = uistand::At<uint32_t>(qa::kAdvManager);
    const int32_t savedWatch = uistand::At<int32_t>(qa::kCurWatchPlayer), savedNet = uistand::At<int32_t>(qa::kNetLocalGamePos);
    std::vector<uint8_t> adv(0x400, 0);
    uistand::At<uint32_t>(qa::kAdvManager) = uint32_t(uintptr_t(adv.data()));
    std::vector<uint8_t> refGarrisons(0x40 * 4, 0);
    int bad = 0, cases = 0, refused = 0, debugTexts = 0;
    int kinds[4] = {}, levels[4][4] = {};
    int hackedMonsters[2] = {};  // BT-Q7-7: types -1/-2 by view level
    const int n = test::Cases(2000);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        g.playerTowns = {};
        g.towns.clear();
        g.mapKind = 2;
        const int local = int(r() % 8);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        for (int p = 0; p < 8; ++p) {
            const uint8_t team = uint8_t(r() % 3 == 0 ? p : r() % 3);
            g.map.header.SetU8(0x0d + size_t(p), team);
            s.refGame[qa::kGameTeams + p] = team;
        }
        // The watching player's heroes on the map with random Visions and armies (the Rogues raise the level).
        qw.curWatchPlayer = r() % 4 == 0 ? int(r() % 8) : local;
        qw.netLocalGamePos = r() % 4 == 0 ? int(r() % 8) : local;
        qw.debugViewAll = r() % 4 == 0;
        h3::map::PlayerState& watch = g.players[size_t(qw.curWatchPlayer)];
        const int heroCount = Between(r, 0, 4);
        std::vector<int> used;
        for (int k = 0; k < heroCount; ++k) {
            int id;
            do id = int(r() % 156); while (std::find(used.begin(), used.end(), id) != used.end());
            used.push_back(id);
            h3::game::HeroState& h = g.heroes[size_t(id)];
            h.owner = int8_t(qw.curWatchPlayer);
            h.x = int16_t(r() % 72), h.y = int16_t(r() % 72), h.z = int16_t(r() % 2);
            h.visionPower = r() % 6 == 0 ? -1 : int32_t(r() % 4);  // the Visions level hero::getIdentifyLevel reads
            h.primarySkill[2] = int8_t(Between(r, 0, 30));
            for (int k2 = 0; k2 < 7; ++k2) h.armyTypes[k2] = -1, h.armyCounts[k2] = 0;
            if (r() % 5 == 0) h.armyTypes[0] = 143, h.armyCounts[0] = 3;  // Rogues
            {
                // cov19 (its own stream): one hero in two gets a real army, up to thousands of a strong creature:
                // the monster view's strength ratio above 0.5, 1 and 7 (advManager::getForceModifier's -1, 2r - 2
                // and 11 arms; doWanderingMonsterResult inlines its own copy).
                std::mt19937 hq(uint32_t(c) * 6151u + uint32_t(k) * 31u + 5u);
                if (hq() % 2) {
                    const int stacks = Between(hq, 1, 3);
                    for (int k2 = 0; k2 < stacks; ++k2) {
                        h.armyTypes[6 - k2] = scrstand::RealCreature(s.port, int(hq() % 145));
                        h.armyCounts[6 - k2] = Between(hq, 1, hq() % 2 ? 50 : 5000);
                    }
                }
            }
            watch.heroes[size_t(k)] = id;
        }
        watch.heroCount = heroCount;
        // A few towns of the players (taverns count as thieves' guilds).
        for (int t = 0; t < 6; ++t) {
            h3::game::TownState town;
            town.type = uint8_t(r() % 9);
            town.owner = int8_t(r() % 4 == 0 ? -1 : int(r() % 8));
            town.built = (uint64_t(r()) << 32 | r()) & 0x3fffffull;
            town.builtIncluded = town.built;
            town.x = uint8_t(r() % 72), town.y = uint8_t(r() % 72), town.z = uint8_t(r() % 2);
            town.garrisonHero = -1;
            town.buildable = r() % 3 ? (uint64_t(r()) << 32 | r()) : 0;  // the debug text lists the legal built ones
            if (r() % 4 == 0) {  // a garrison hero (its name and army in the debug text)
                town.garrisonHero = int32_t(r() % 156);
                if (std::find(used.begin(), used.end(), town.garrisonHero) != used.end()) town.garrisonHero = -1;
            }
            g.towns.push_back(town);
            if (town.owner >= 0) {
                h3::map::PlayerTowns& pt = g.playerTowns[size_t(town.owner)];
                if (pt.count < 48) pt.towns[size_t(pt.count++)] = int8_t(g.towns.size() - 1);
                g.players[size_t(town.owner)].townCount = int8_t(pt.count);
            }
        }
        g.map.map.objects.garrisons.clear();
        for (int k = 0; k < 4; ++k) {
            h3::map::Garrison gar;
            gar.owner = uint8_t(r() % 4 == 0 ? 0xff : r() % 8);
            RandomArmy(r, s, gar.army.types, gar.army.counts);
            gar.x = uint8_t(r() % 72), gar.y = uint8_t(r() % 72), gar.z = uint8_t(r() % 2);
            g.map.map.objects.garrisons.push_back(gar);
            uint8_t* rg = refGarrisons.data() + 0x40 * k;
            std::memset(rg, 0, 0x40);
            rg[0] = gar.owner;
            std::memcpy(rg + 4, &gar.army, sizeof gar.army);
            rg[0x3d] = gar.x, rg[0x3e] = gar.y, rg[0x3f] = gar.z;
        }
        Put32(s.refGame + qa::kGameGarrisons, int32_t(uintptr_t(refGarrisons.data())));
        Put32(s.refGame + qa::kGameGarrisons + 4, int32_t(uintptr_t(refGarrisons.data() + refGarrisons.size())));
        Put32(s.refGame + qa::kGameGarrisons + 8, int32_t(uintptr_t(refGarrisons.data() + refGarrisons.size())));
        g.players[size_t(local)].human = 1;
        // The local player's current hero for the monster view.
        const int current = used.empty() || r() % 5 == 0 ? -1 : used[r() % used.size()];
        g.players[size_t(local)].currentHero = current;
        {
            // uitest13 (its own stream): the current hero with Diplomacy on half of the cases - the monster view's
            // "join for a price" mood (disposition above diplomacy + like + 1, at most like + 2 * diplomacy + 1:
            // 0x4172e8) needs a diplomacy level.
            std::mt19937 dq(uint32_t(c) * 6151u + 13u);
            if (current >= 0 && dq() % 2) g.heroes[size_t(current)].secSkill[4] = int8_t(1 + dq() % 3);
        }
        qw.radarOriginX = Between(r, -10, 60), qw.radarOriginY = Between(r, -10, 60), qw.radarOriginZ = int(r() % 2);
        s.SetPlayers(local, qw.curWatchPlayer, local);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        uistand::At<int32_t>(qa::kCurWatchPlayer) = qw.curWatchPlayer;
        hdopt::HdPlusWatch();
        uistand::At<int32_t>(qa::kNetLocalGamePos) = qw.netLocalGamePos;
        adv[0x3d] = uint8_t(qw.debugViewAll);
        Put32(adv.data() + 0xe4, int32_t((uint32_t(qw.radarOriginX) & 0x3ff) | (uint32_t(qw.radarOriginY) & 0x3ff) << 16 |
                                         (uint32_t(qw.radarOriginZ) & 0xf) << 26));

        const int kind = int(r() % 4);
        ++kinds[kind];
        const h3::ui::ScreenLayout& lay = h3::ui::Layout();
        const int px = Between(r, -20, lay.w + 20), py = Between(r, -20, lay.h + 20);
        const bool shadow = r() % 2 != 0;
        g_shown = Shown{};
        Shown mine;
        bool reproduced = true, ran = true, hacked = false;
        h3::map::MapCell cell;
        const int cellx = Between(r, 0, lay.viewW - 1), celly = Between(r, 0, lay.viewH - 1);
        if (kind == 0) {
            const int id = r() % 2 && !used.empty() ? used[r() % used.size()] : int(r() % 156);
            h3::game::HeroState& h = g.heroes[size_t(id)];
            if (std::find(used.begin(), used.end(), id) == used.end()) {
                h.owner = int8_t(r() % 8);
                h.x = int16_t(r() % 72), h.y = int16_t(r() % 72), h.z = int16_t(r() % 2);
                herotest::WriteHero(s.RefHero(id), h);
            }
            ran = Guarded([&] { ref::CallThis<void>(qa::kHeroQuickView, static_cast<void*>(adv.data()), id, px, py, int(shadow)); });
            const std::optional<int> level = HeroQuickViewLevel(qw, h);
            if (!level) {
                reproduced = false;
            } else {
                ++levels[0][*level];
                QuickHeroWindow w(qw, h, *level);
                PlaceQuickView(w, px, py, shadow, qw.wholeScreen);
                mine.x = OnScreenX(w), mine.y = OnScreenY(w), mine.type = int(w.type), mine.widgets = int(w.widgets.size()), mine.calls = 1;
            }
        } else if (kind == 1) {
            const int id = int(r() % g.towns.size());
            const bool debugText = qw.debugViewAll && g.towns[size_t(id)].owner != qw.netLocalGamePos;
            static char debugName[32];
            if (debugText) {
                // The debug text names the town (VC6 std::string at +0xc4: pointer, length, capacity), its garrison
                // hero, army, buildings, the owner's resources and its income after calculateProduction.
                h3::game::TownState& t = g.towns[size_t(id)];
                t.name = "Town " + std::to_string(r() % 1000);
                std::snprintf(debugName, sizeof debugName, "%s", t.name.c_str());
                uint8_t* rec = s.RefTown(id) + 0xc4;
                Put32(rec + 4, int32_t(uintptr_t(debugName)));
                Put32(rec + 8, int32_t(std::strlen(debugName)));
                Put32(rec + 12, int32_t(sizeof debugName - 1));
                RandomArmy(r, s, t.garrisonTypes, t.garrisonCounts);
                {
                    // uitest9 (its own stream): a garrison stack of a creature type outside 0..150 (a hacked save):
                    // getArmyName's empty name in the debug text.
                    std::mt19937 dq(uint32_t(c) * 9157u + 1u);
                    if (dq() % 3 == 0) {
                        const int k = int(dq() % 7);
                        t.garrisonTypes[k] = dq() % 2 ? Between(dq, 151, 32767) : -Between(dq, 2, 32768);
                        if (t.garrisonCounts[k] == 0) t.garrisonCounts[k] = Between(dq, 1, 500);
                    }
                }
                std::memcpy(s.RefTown(id) + 0xe0, t.garrisonTypes, sizeof t.garrisonTypes);
                std::memcpy(s.RefTown(id) + 0xfc, t.garrisonCounts, sizeof t.garrisonCounts);
            }
            ran = Guarded([&] { ref::CallThis<void>(qa::kTownQuickView, static_cast<void*>(adv.data()), id, px, py, int(shadow)); });
            if (debugText) {
                ++debugTexts;
                if (!TownQuickView(qw, id, px, py, shadow)) {
                    reproduced = false;
                } else {
                    // No window: the quick dialog only, and every living player's income from calculateProduction.
                    std::string d;
                    if (s.refDialogs.size() != 1 || s.host.dialogs.size() != 1)
                        d = "dialogs " + std::to_string(s.refDialogs.size()) + "/" + std::to_string(s.host.dialogs.size());
                    else if (!(s.refDialogs[0] == s.host.dialogs[0]))
                        d = "the text:\n    image \"" + s.refDialogs[0].text + "\"\n    ours  \"" + s.host.dialogs[0].text + "\"";
                    for (int p = 0; p < 8 && d.empty(); ++p)
                        for (int i = 0; i < 7 && d.empty(); ++i) {
                            const int32_t theirs = Get32(s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * uint32_t(p) +
                                                         0x108 + 4 * uint32_t(i));
                            if (theirs != g.players[size_t(p)].income[size_t(i)])
                                d = "player " + std::to_string(p) + " income " + std::to_string(i) + ": " +
                                    std::to_string(theirs) + " / " + std::to_string(g.players[size_t(p)].income[size_t(i)]);
                        }
                    if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " debug text: " + d);
                    s.refDialogs.clear();
                    s.host.dialogs.clear();
                }
            } else {
                const std::optional<int> level = TownQuickViewLevel(qw, g.towns[size_t(id)]);
                if (!level) {
                    reproduced = false;
                } else {
                    ++levels[1][*level];
                    QuickTownWindow w(qw, g.towns[size_t(id)], *level);
                    PlaceQuickView(w, px, py, shadow, qw.wholeScreen);
                    mine.x = OnScreenX(w), mine.y = OnScreenY(w), mine.type = int(w.type), mine.widgets = int(w.widgets.size()), mine.calls = 1;
                }
            }
        } else if (kind == 2) {
            const int id = int(r() % 4);
            ran = Guarded([&] { ref::CallThis<void>(qa::kGarrisonQuickView, static_cast<void*>(adv.data()), id, px, py); });
            const std::optional<int> level = GarrisonQuickViewLevel(qw, g.map.map.objects.garrisons[size_t(id)]);
            if (!level) {
                reproduced = false;
            } else {
                ++levels[2][*level];
                QuickTownWindow w(qw, g.map.map.objects.garrisons[size_t(id)], *level);
                PlaceQuickView(w, px, py, true, qw.wholeScreen);
                mine.x = OnScreenX(w), mine.y = OnScreenY(w), mine.type = int(w.type), mine.widgets = int(w.widgets.size()), mine.calls = 1;
            }
        } else {
            cell.objectType = 54;
            cell.objectSubtype = int16_t(scrstand::RealCreature(s.port, int(r() % 145)));
            cell.setup = uint32_t(1 + r() % 4000) | uint32_t(r() % 11) << 12 | (r() % 4 == 0 ? 0x20000u : 0u);
            {
                // uitest9 (its own stream): the 5-bit signed disposition over its whole range (a hacked map's values
                // too), small counts (a strong hero against a weak stack: the join and flee moods).
                std::mt19937 mq(uint32_t(c) * 7349u + 3u);
                if (mq() % 2) cell.setup = (cell.setup & ~0x1f000u) | (uint32_t(Between(mq, -16, 15)) & 0x1fu) << 12;
                if (mq() % 2) cell.setup = (cell.setup & ~0xfffu) | uint32_t(Between(mq, 1, 9));
                // BT-Q7-7 (its own stream): a hacked object index 0xffff / 0xfffe - type -1 / -2 through the movsx,
                // akCreatureTypeTraits' static rows before the table; counts below and above 1000.
                std::mt19937 hq(uint32_t(c) * 4421u + 7u);
                if (hq() % 4 == 0) {
                    cell.objectSubtype = int16_t(hq() % 2 ? -1 : -2);
                    cell.setup = (cell.setup & ~0xfffu) | uint32_t(hq() % 2 ? Between(hq, 1, 999) : Between(hq, 1000, 4095));
                    hacked = true;
                }
            }
            std::vector<uint8_t> refCell(h3::map::kCellSize, 0);
            Put32(refCell.data(), int32_t(cell.setup));
            Put32(refCell.data() + 0x1e, cell.objectType);
            std::memcpy(refCell.data() + 0x22, &cell.objectSubtype, 2);
            ran = Guarded([&] {
                ref::CallThis<void>(qa::kMonsterQuickView, static_cast<void*>(adv.data()), static_cast<void*>(refCell.data()),
                                    cellx, celly);
            });
            const std::optional<MonsterView> v = MonsterQuickViewChoice(qw, cell, cellx, celly);
            if (!v) {
                reproduced = false;
            } else {
                ++levels[3][v->viewLevel];
                if (hacked) ++hackedMonsters[v->viewLevel];
                h3::ui::Window w(s.st.ui, 0, 0, 256, 256, 0x12);  // the recorder's size
                PlaceQuickView(w, cellx * 32, celly * 32, true, qw.wholeScreen, MonsterViewMargin(qw));
                mine.level = v->viewLevel, mine.disposition = v->disposition, mine.cost = v->cost;
                mine.creature = cell.objectSubtype, mine.count = int(cell.setup & 0xfff);
                mine.x = OnScreenX(w), mine.y = OnScreenY(w);
                mine.type = 0x12, mine.widgets = 0, mine.calls = 1;
                g_shown.widgets = 0;
            }
        }
        if (!ran) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
            break;
        }
        ++cases;
        if (!reproduced || s.Refused()) {
            ++refused;
            continue;
        }
        if (kind != 3) mine.level = -1;
        const Shown& t = g_shown;
        if (t.calls != mine.calls || t.x != mine.x || t.y != mine.y || t.type != mine.type || t.widgets != mine.widgets ||
            t.level != mine.level || (kind == 3 && t.level == 1 && (t.disposition != mine.disposition || t.cost != mine.cost)) ||
            (kind == 3 && (t.creature != mine.creature || t.count != mine.count))) {
            char buf[320];
            std::snprintf(buf, sizeof buf,
                          "case %d kind %d: image calls %d at %d,%d type %x widgets %d level %d mood %d cost %d / ours %d "
                          "at %d,%d type %x widgets %d level %d mood %d cost %d",
                          c, kind, t.calls, t.x, t.y, t.type, t.widgets, t.level, t.disposition, t.cost, mine.calls, mine.x,
                          mine.y, mine.type, mine.widgets, mine.level, mine.disposition, mine.cost);
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, buf);
        }
    }
    uistand::At<uint32_t>(qa::kAdvManager) = savedAdv;
    uistand::At<int32_t>(qa::kCurWatchPlayer) = savedWatch;
    uistand::At<int32_t>(qa::kNetLocalGamePos) = savedNet;
    std::printf("  %d choices (%d not reproduced): heroes %d (levels %d/%d/%d), towns %d (%d/%d/%d/%d), garrisons %d "
                "(%d/%d/%d/%d), monsters %d (%d/%d)\n",
                cases, refused, kinds[0], levels[0][0], levels[0][1], levels[0][2], kinds[1], levels[1][0], levels[1][1],
                levels[1][2], levels[1][3], kinds[2], levels[2][0], levels[2][1], levels[2][2], levels[2][3], kinds[3],
                levels[3][0], levels[3][1]);
    std::printf("  %d debug-view town texts\n", debugTexts);
    std::printf("  BT-Q7-7: %d monsters of type -1/-2 shown (%d with details)\n", hackedMonsters[0] + hackedMonsters[1],
                hackedMonsters[1]);
    CHECK(cases > 0);
    CHECK_EQ(bad, 0);
}
