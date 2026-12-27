// The kingdom overview (h3/ui/screens/overview.h) on the screens' stand: game::overview of the image and ours over the
// same game - the local player's heroes (random stats, armies, artifacts on the body and in long backpacks, secondary
// skills and odd levels, experience, mana, heroes standing in towns) and towns (every type, halls, forts, dwellings
// and upgrades, stocks, garrisons and garrison heroes, visitors, the Dungeon's portal with and without a creature),
// the mines (owners, types, lighthouses, abandoned mines), the dwellings (objects 17 and 20, owned or not), the
// garrisons (their cells' subtypes), the shipyards, and the overview's globals left by an earlier opening (the page,
// the tops, the hero roster, the pages and backpack starts). Then the same input on both: hovers (the status line),
// clicks and right clicks on the rows (the hero screen, the creature window, the morale and luck boxes, the help
// boxes, the artifacts' descriptions and the spellbook, the artifact pages, the backpack arrows, the recruit dialogs
// and their quick views, a town's portrait that leaves the window), the flaggable strip's buttons, the slider, the
// page buttons, the paging keys. The screens, the update rectangles, the pointers, the message boxes, the other
// windows' calls, the game's changed bytes (the dwellings' classes, the stocks, the resources), the overview's globals
// and the rand state are compared.
#include <windows.h>
#undef DialogBox

#include <cstdio>
#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/blank_text.h"
#include "difftest/hero_stand.h"
#include "difftest/screen_stand.h"
#include "difftest/scroll_dress.h"
#include "difftest/rng_trace.h"
#include "h3/game/town_data.h"
#include "h3/ui/screens/overview.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::screens;

namespace {

namespace ov {  // GOG addresses
constexpr uistand::GogAddr kOverview = 0x51e8d0, kTrimSounds = 0x41a1e0, kDemobilize = 0x417680, kAdvManager = 0x699268;
constexpr uistand::GogAddr kQuickRecruitTown = 0x551750, kQuickRecruit = 0x551780, kHeroView = 0x4e1800, kExecutive = 0x699500;
constexpr uistand::GogAddr kType = 0x69cc54, kTop = 0x69cc58, kItemCounts = 0x69cbbc, kItemCount = 0x69cc34,
                   kHeroIds = 0x69cbec, kBackpackStart = 0x69cbc4, kArtifactPage = 0x69cc10, kLastType = 0x69cbe8,
                   kLastTop = 0x69cbd0, kFlaggableTop = 0x69cbe4, kReturnAction = 0x6985c0, kReturnExtra = 0x69873c;
constexpr ref::Addr kRand = {0x61842c, 0}, kSrand = {0x61841f, 0};
constexpr uistand::GogAddr kAddManager = 0x4b0b20;
// Game object fields: the vectors (allocator, first, last, end), the map's cells and size, a player's shipyards.
constexpr uint32_t kMines = 0x4e388, kDwellings = 0x4e398, kGarrisons = 0x4e3a8, kCells = 0x1fc40, kMapSize = 0x1fc44;
constexpr uint32_t kShipyards = 0x8c;
}  // namespace ov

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

void Put32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
int32_t Get32(const uint8_t* p) {
    int32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

void RecordRef(const std::string& c) {
    if (scrstand::Screens* s = scrstand::Current()) s->refCalls.push_back(c);
}
void __fastcall RecTrim(void*, void*, int n) { RecordRef("trim " + std::to_string(n)); }
void __fastcall RecDemobilize(void*, void*, int waiting, int draw) {
    RecordRef("demobilize " + std::to_string(waiting & 0xff) + " " + std::to_string(draw & 0xff));
}
void __fastcall RecQuickRecruitTown(const uint8_t* town, int dwelling) {
    int16_t count;
    std::memcpy(&count, town + 0x16 + 2 * dwelling, 2);
    RecordRef("quickRecruit " + std::to_string(h3::game::kTownCreatures[town[4] % 9][dwelling]) + " " +
              std::to_string(count));
}
void __fastcall RecQuickRecruit(int type, const int16_t* count) {
    RecordRef("quickRecruit " + std::to_string(type) + " " + std::to_string(*count));
}
// uitest14: the hero screen's dismissal stood in for (heroView's hero taken out of the local player's list, the
// later ones moved up, as playerData::removeHero does): the image's playerData when the case dismisses, else null.
uint8_t* g_dismissPlayer = nullptr;
void RemoveHero(int8_t& count, int32_t* heroes, int id) {
    for (int k = 0; k < count && k < 8; ++k)
        if (heroes[k] == id) {
            for (int j = k; j < 7; ++j) heroes[j] = heroes[j + 1];
            heroes[7] = -1;
            --count;
            return;
        }
}

// heroView's noDismiss is the town's pointer in the town rows: recorded as set or not.
int __fastcall RecHeroView(int hero, int noDismiss, int alreadyFaded, int quick) {
    RecordRef("heroView " + std::to_string(hero) + " " + std::to_string(noDismiss != 0) + " " + std::to_string(alreadyFaded) +
              " " + std::to_string(quick & 0xff));
    if (g_dismissPlayer)
        RemoveHero(*reinterpret_cast<int8_t*>(g_dismissPlayer + 1), reinterpret_cast<int32_t*>(g_dismissPlayer + 8), hero);
    return 0;
}

// A VC6 vector over a buffer.
void PutVector(uint8_t* g, uint32_t off, std::vector<uint8_t>& buf) {
    const uint32_t first = buf.empty() ? 0 : uint32_t(uintptr_t(buf.data()));
    Put32(g + off + 4, first);
    Put32(g + off + 8, first + uint32_t(buf.size()));
    Put32(g + off + 12, first + uint32_t(buf.size()));
}

void PutArmy(uint8_t* p, const h3::map::Army& a) { std::memcpy(p, &a, 0x38); }

struct ImageObjects {
    std::vector<uint8_t> mines, dwellings, garrisons, cells, shipyards;
};

// Our mines, dwellings, garrisons, map cells and the local player's shipyards into the image's game object.
void PutObjects(uint8_t* g, const h3::map::NewMapGame& game, int local, ImageObjects& b) {
    const auto& o = game.map.map.objects;
    b.mines.assign(o.mines.size() * 0x40, 0);
    for (size_t i = 0; i < o.mines.size(); ++i) {
        uint8_t* e = b.mines.data() + i * 0x40;
        const h3::map::Mine& m = o.mines[i];
        e[0] = m.owner, e[1] = m.type, e[2] = m.abandoned;
        PutArmy(e + 4, m.guards);
        e[0x3c] = m.x, e[0x3d] = m.y, e[0x3e] = m.z;
    }
    b.dwellings.assign(o.dwellings.size() * 0x5c, 0);
    for (size_t i = 0; i < o.dwellings.size(); ++i) {
        uint8_t* e = b.dwellings.data() + i * 0x5c;
        const h3::map::Dwelling& d = o.dwellings[i];
        e[0] = d.type, e[1] = d.subtype;
        std::memcpy(e + 4, d.creatures, 16);
        std::memcpy(e + 0x14, d.counts, 8);
        PutArmy(e + 0x1c, d.guards);
        e[0x54] = d.x, e[0x55] = d.y, e[0x56] = d.z, e[0x57] = d.owner, e[0x58] = d.unknown58;
    }
    b.garrisons.assign(o.garrisons.size() * 0x40, 0);
    for (size_t i = 0; i < o.garrisons.size(); ++i) {
        uint8_t* e = b.garrisons.data() + i * 0x40;
        const h3::map::Garrison& gar = o.garrisons[i];
        e[0] = gar.owner;
        PutArmy(e + 4, gar.army);
        e[0x3c] = gar.removable, e[0x3d] = gar.x, e[0x3e] = gar.y, e[0x3f] = gar.z;
    }
    PutVector(g, ov::kMines, b.mines);
    PutVector(g, ov::kDwellings, b.dwellings);
    PutVector(g, ov::kGarrisons, b.garrisons);
    const auto& cells = game.map.map.body.cells;
    b.cells.assign(cells.size() * h3::map::kCellSize, 0);
    for (size_t i = 0; i < cells.size(); ++i) {
        uint8_t* e = b.cells.data() + i * h3::map::kCellSize;
        const h3::map::MapCell& c = cells[i];
        Put32(e, c.setup);
        e[4] = c.terrain, e[5] = c.terrainSprite, e[6] = c.river, e[7] = c.riverSprite, e[8] = c.road, e[9] = c.roadSprite;
        std::memcpy(e + 0xc, &c.flags, 2);
        Put32(e + 0x1e, uint32_t(c.objectType));
        std::memcpy(e + 0x22, &c.objectSubtype, 2);
        std::memcpy(e + 0x24, &c.drawnObject, 2);
    }
    Put32(g + ov::kCells, uint32_t(uintptr_t(b.cells.data())));
    Put32(g + ov::kMapSize, uint32_t(game.map.map.body.size));
    const std::vector<uint32_t>& yards = game.players[size_t(local)].shipyards;
    b.shipyards.assign(yards.size() * 4, 0);
    if (!yards.empty()) std::memcpy(b.shipyards.data(), yards.data(), b.shipyards.size());
    PutVector(g + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * uint32_t(local), ov::kShipyards, b.shipyards);
}

// The towns' names into the image's records (VC6 std::string at +0xc4: allocator, pointer, length, capacity; the byte
// before the text is the reference count): SyncGame leaves them alone.
void PutTownNames(scrstand::Screens& s, std::vector<std::vector<char>>& keep) {
    keep.clear();
    for (size_t i = 0; i < s.game.towns.size(); ++i) {
        const std::string& v = s.game.towns[i].name;
        keep.emplace_back(v.size() + 2, '\0');
        std::memcpy(keep.back().data() + 1, v.data(), v.size());
        uint8_t* at = s.RefTown(int(i)) + 0xc4;
        std::memset(at, 0, 16);
        // An empty name (uitest14: a map's custom town name of length 0) is a string never allocated: a null buffer.
        if (!v.empty()) Put32(at + 4, uint32_t(uintptr_t(keep.back().data() + 1)));
        Put32(at + 8, uint32_t(v.size()));
        Put32(at + 12, uint32_t(v.size()));
    }
}

// The overview's globals of the image and ours.
void PutGlobals(const OverviewState& s) {
    uistand::At<int32_t>(ov::kType) = s.type;
    for (int k = 0; k < 2; ++k) uistand::At<int32_t>(ov::kTop + 4 * k) = s.top[size_t(k)];
    for (int k = 0; k < 2; ++k) uistand::At<int32_t>(ov::kItemCounts + 4 * k) = s.itemCounts[size_t(k)];
    uistand::At<int32_t>(ov::kItemCount) = s.itemCount;
    for (int k = 0; k < 8; ++k) uistand::At<int32_t>(ov::kHeroIds + 4 * k) = s.heroIds[size_t(k)];
    for (int k = 0; k < 8; ++k) uistand::At<uint8_t>(ov::kBackpackStart + k) = s.backpackStart[size_t(k)];
    for (int k = 0; k < 8; ++k) uistand::At<uint8_t>(ov::kArtifactPage + k) = s.artifactPage[size_t(k)];
    uistand::At<int32_t>(ov::kLastType) = s.lastDynamicType;
    uistand::At<int32_t>(ov::kLastTop) = s.lastDynamicTop;
    uistand::At<int32_t>(ov::kFlaggableTop) = s.flaggableTop;
    uistand::At<int32_t>(ov::kReturnAction) = s.returnAction;
    uistand::At<int32_t>(ov::kReturnExtra) = s.returnExtra;
}

std::string CompareGlobals(const OverviewState& s) {
    auto eq = [](const char* what, int a, int b) { return a == b ? std::string() : std::string(what) + " " + std::to_string(a) + " vs " + std::to_string(b); };
    std::string d;
    if (d.empty()) d = eq("type", uistand::At<int32_t>(ov::kType), s.type);
    for (int k = 0; k < 2 && d.empty(); ++k) d = eq("top", uistand::At<int32_t>(ov::kTop + 4 * k), s.top[size_t(k)]);
    for (int k = 0; k < 2 && d.empty(); ++k)
        d = eq("item count", uistand::At<int32_t>(ov::kItemCounts + 4 * k), s.itemCounts[size_t(k)]);
    if (d.empty()) d = eq("item count (the page's)", uistand::At<int32_t>(ov::kItemCount), s.itemCount);
    for (int k = 0; k < 8 && d.empty(); ++k) d = eq("hero id", uistand::At<int32_t>(ov::kHeroIds + 4 * k), s.heroIds[size_t(k)]);
    for (int k = 0; k < 8 && d.empty(); ++k)
        d = eq("backpack start", uistand::At<uint8_t>(ov::kBackpackStart + k), s.backpackStart[size_t(k)]);
    for (int k = 0; k < 8 && d.empty(); ++k)
        d = eq("artifact page", uistand::At<uint8_t>(ov::kArtifactPage + k), s.artifactPage[size_t(k)]);
    if (d.empty()) d = eq("last type", uistand::At<int32_t>(ov::kLastType), s.lastDynamicType);
    if (d.empty()) d = eq("last top", uistand::At<int32_t>(ov::kLastTop), s.lastDynamicTop);
    if (d.empty()) d = eq("flaggable top", uistand::At<int32_t>(ov::kFlaggableTop), s.flaggableTop);
    if (d.empty()) d = eq("return action", uistand::At<int32_t>(ov::kReturnAction), s.returnAction);
    if (d.empty()) d = eq("return extra", uistand::At<int32_t>(ov::kReturnExtra), s.returnExtra);
    return d;
}

h3::game::TownState RandomTown(std::mt19937& r) {
    h3::game::TownState t;
    t.type = uint8_t(r() % 9);
    t.built = 0;
    for (int k = 0; k < 44; ++k)
        if (r() % 3 == 0) t.built |= h3::game::BuildingBit(k);
    t.builtIncluded = t.built;
    for (int k = 30; k < 44; ++k)
        if (r() % 2) t.builtIncluded |= h3::game::BuildingBit(k);
    if (r() % 3 == 0) t.builtIncluded |= h3::game::BuildingBit(22);
    if (r() % 4 == 0) t.builtIncluded |= h3::game::BuildingBit(26);
    t.builtThisTurn = uint8_t(r() % 2);
    for (auto& k : t.recruits) k = int16_t(r() % 4 == 0 ? 0 : r() % 5 == 0 ? r() % 30000 : r() % 60);
    t.name = "Town " + std::to_string(r() % 1000);
    return t;
}

struct Rect {
    int x, y, w, h;
};

// Debugging (H3_DUMP=dir): both 800 x 600 RGB565 screens as BMP files.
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

// The places the gestures aim at: the rows' widgets of both pages, the strip, the mines, the buttons, the slider.
std::vector<Rect> Targets() {
    std::vector<Rect> t;
    for (int row = 0; row < 4; ++row) {
        const int y = row * 116;
        // Heroes.
        t.push_back({27, y + 30, 58, 64});
        for (int i = 0; i < 4; ++i) t.push_back({i * 36 + 100, y + 50, 32, 32});
        t.push_back({246, y + 52, 30, 20});
        t.push_back({246, y + 77, 30, 20});
        for (int i = 0; i < 7; ++i) t.push_back({28 + 36 * i, y + 101, 32, 32});
        t.push_back({398, y + 30, 32, 32});
        t.push_back({352, y + 29, 32, 32});
        t.push_back({302, y + 29, 32, 32});
        for (int i = 0; i < 8; ++i) t.push_back({i * 36 + 433, y + 29, 32, 32});
        for (int i = 0; i < 9; ++i) t.push_back({292 + 48 * i, y + 90, 44, 44});
        t.push_back({386, y + 70, 108, 16});
        t.push_back({498, y + 70, 108, 16});
        t.push_back({610, y + 70, 108, 16});
        t.push_back({291, y + 90, 22, 46});
        t.push_back({697, y + 90, 22, 46});
        // Towns.
        t.push_back({27, y + 30, 58, 64});
        t.push_back({265, y + 30, 58, 64});
        t.push_back({497, y + 30, 58, 64});
        for (int i = 0; i < 7; ++i) t.push_back({336 + (i < 4 ? 36 * i : 18 + 36 * (i - 4)), y + 27 + (i < 4 ? 0 : 37), 32, 32});
        for (int i = 0; i < 7; ++i) t.push_back({568 + (i < 4 ? 36 * i : 18 + 36 * (i - 4)), y + 27 + (i < 4 ? 0 : 37), 32, 32});
        for (int i = 0; i < 8; ++i) t.push_back({78 + 37 * i, y + 102, 32, 32});
        for (int i = 0; i < 8; ++i) t.push_back({431 + 37 * i, y + 102, 32, 32});
    }
    for (int i = 0; i < 7; ++i) t.push_back({739, i * 57 + 47, 50, 50});
    for (int i = 0; i < 7; ++i) t.push_back({20 + 80 * i, 494, 68, 54});
    t.push_back({733, 4, 61, 18});
    t.push_back({733, 466, 61, 18});
    t.push_back({733, 24, 61, 18});
    t.push_back({733, 446, 61, 18});
    t.push_back({4, 4, 16, 482});
    t.push_back({748, 493, 48, 32});
    t.push_back({748, 528, 48, 32});
    t.push_back({590, 505, 126, 57});
    t.push_back({7, 575, 0x2e2, 0x16});
    return t;
}

}  // namespace

LONG CALLBACK TraceException(EXCEPTION_POINTERS* e) {
    static int n = 0;
    if (std::getenv("H3_TRACE") && n++ < 20) {
        std::printf("  [first chance 0x%08lx at 0x%p, base 0x%p]\n", e->ExceptionRecord->ExceptionCode,
                    e->ExceptionRecord->ExceptionAddress, static_cast<void*>(GetModuleHandleA(nullptr)));
        const uint32_t* frame = reinterpret_cast<const uint32_t*>(uintptr_t(e->ContextRecord->Ebp));
        for (int k = 0; k < 16 && frame; ++k) {
            __try {
                std::printf("    ret 0x%08x\n", frame[1]);
                frame = reinterpret_cast<const uint32_t*>(uintptr_t(frame[0]));
            } __except (EXCEPTION_EXECUTE_HANDLER) {
                break;
            }
        }
        std::fflush(stdout);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}

TEST(Diff_MapKingdomOverview) {
    void* veh = AddVectoredExceptionHandler(1, &TraceException);
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    std::vector<uint8_t> exec(0x100, 0), adv(0x400, 0);
    s.st.SetGlobal(ov::kExecutive, uint32_t(uintptr_t(exec.data())));
    const uint32_t savedAdv = uistand::At<uint32_t>(ov::kAdvManager);
    uistand::At<uint32_t>(ov::kAdvManager) = uint32_t(uintptr_t(adv.data()));
    uistand::BytePatch trimPatch(ov::kTrimSounds, uistand::Jump(ov::kTrimSounds, reinterpret_cast<const void*>(&RecTrim)));
    uistand::BytePatch demobPatch(ov::kDemobilize, uistand::Jump(ov::kDemobilize, reinterpret_cast<const void*>(&RecDemobilize)));
    uistand::BytePatch quickTownPatch(ov::kQuickRecruitTown,
                                      uistand::Jump(ov::kQuickRecruitTown, reinterpret_cast<const void*>(&RecQuickRecruitTown)));
    uistand::BytePatch quickPatch(ov::kQuickRecruit, uistand::Jump(ov::kQuickRecruit, reinterpret_cast<const void*>(&RecQuickRecruit)));
    uistand::BytePatch heroViewPatch(ov::kHeroView, uistand::Jump(ov::kHeroView, reinterpret_cast<const void*>(&RecHeroView)));
    const uint32_t savedCells = Get32(s.refGame + ov::kCells), savedSize = Get32(s.refGame + ov::kMapSize);
    std::mt19937 r(7171);
    h3::Random rng;
    s.st.ui.rng = &rng;
    const std::vector<Rect> targets = Targets();
    int bad = 0, cases = 0, refused = 0, dialogs = 0, calls = 0, towns = 0, leaves = 0, hackedCases = 0, hackedRefused = 0;
    int pastClassCases = 0, pastClassCompared = 0, pastLevelCases = 0, pastLevelCompared = 0;
    int pastTypeCases = 0, pastTypeCompared = 0;
    std::map<int, int> refusedAt;
    ImageObjects objects;
    std::vector<std::vector<char>> names;
    OverviewState state;  // carried from case to case, as the globals are
    const int n = test::Cases(600);
    int blankCases = 0;  // OORU3-T2
    for (int c = 0; c < n && bad < 8; ++c) {
        // OORU3-T2: genrltxt.txt's lines all empty on both sides (an edited LOD) on every 9th case: processIconSelect's
        // and the rows' texts formatted from empty lines (the c_str NULL arms).
        blanktext::BlankGeneralText blank(s.port.db.texts, c % 9 == 5);
        blankCases += blank.On();
        bool pastClassCase = false, pastLevelCase = false, pastTypeCase = false;
        h3::map::NewMapGame& g = s.game;
        g.mapKind = int32_t(r() % 3);
        g.players = {};
        g.playerTowns = {};
        g.towns.clear();
        const int local = int(r() % 8);
        for (auto& p : g.players) {
            for (auto& v : p.resources) v = int32_t(r() % 3 == 0 ? r() % 300 : r() % 40000);
            p.heroes.fill(-1);
            p.currentTown = -1;
        }
        g.date.day = uint16_t(1 + r() % 7);
        // The map: 18 x 18 cells.
        g.map.map.body.size = 18;
        g.map.map.body.underground = 0;
        g.map.map.body.cells.assign(18 * 18, h3::map::MapCell());
        g.map.map.body.tileVision.assign(18 * 18 * 2, 0);
        g.map.scenario.mapWidth = g.map.scenario.mapHeight = 18;
        // The local player's heroes.
        const int heroCount = r() % 6 == 0 ? 0 : Between(r, 1, 8);
        std::vector<int> used;
        for (int k = 0; k < heroCount; ++k) {
            int id;
            do id = int(r() % h3::game::kHeroCount);
            while (std::find(used.begin(), used.end(), id) != used.end());
            used.push_back(id);
            h3::game::HeroState h = herotest::GameHero(r, false);
            h.id = id;
            h.owner = int8_t(local);
            h.picture = uint8_t(r() % 156);
            h.heroClass = int32_t(r() % 18);
            // QR-F-7, a stream of its own: now and then class 18 (a hacked save: its name reads ""; the other rows past
            // the table read an unknown pointer, which ours refuses and the image may fault on).
            static std::mt19937 pastClass(0x18c1a57);
            if (pastClass() % 12 == 0) {
                h.heroClass = 18;
                pastClassCase = true;
            }
            std::snprintf(h.name, sizeof h.name, "Hero %d", int(r() % 1000));
            h.x = int16_t(r() % 18), h.y = int16_t(r() % 18), h.z = 0;
            h.isVisible = 0, h.objectTypeUnder = 0, h.objectBelowFlag = 0;
            h.experience = r() % 4 == 0 ? int32_t(r()) : int32_t(r() % 30000);
            h.spellPoints = int16_t(r() % 3 == 0 ? r() : r() % 100);
            for (int s2 = 0; s2 < h3::game::kSecondarySkillCount; ++s2) {
                h.secSkill[s2] = int8_t(r() % 3 == 0 ? 1 + r() % 3 : 0);
                h.secSkillPosition[s2] = 0;
            }
            int placed = 0;
            for (int s2 = 0; s2 < h3::game::kSecondarySkillCount && placed < 8; ++s2)
                if (h.secSkill[s2]) h.secSkillPosition[s2] = int8_t(++placed);
            h.secSkillCount = r() % 8 == 0 ? int32_t(r() % 9) : placed;
            if (r() % 25 == 0) h.secSkill[r() % 28] = int8_t(r() % 2 ? 4 : -1);  // odd levels
            // QR-F-6, a stream of its own: a placed skill with a level outside 1..3 whose secsk32.def frame
            // (skill * 3 + level + 2) exists: doRollover reads g_secondarySkillLevels[level - 1] unchecked (the help
            // texts around it, a zero cell's "(null)"); the skill icons are hovered below.
            static std::mt19937 pastLevel(0x5210ee);
            if (pastLevel() % 6 == 0) {
                static const int kLevels[] = {-5, -4, -3, -2, -1, 0, 4, 5, 6, 7, 10, 20, 40, 60, 84};
                const int level = kLevels[pastLevel() % 15];
                const int lo = std::max(0, (-level - 2 + 2) / 3), hi = std::min(27, (84 - level) / 3);
                if (lo <= hi) {
                    const int skill = lo + int(pastLevel() % uint32_t(hi - lo + 1));
                    if (!h.secSkillPosition[skill]) {
                        int last = 0;
                        for (int s2 = 0; s2 < h3::game::kSecondarySkillCount; ++s2)
                            last = std::max(last, int(h.secSkillPosition[s2]));
                        if (last < 8) h.secSkillPosition[skill] = int8_t(last + 1), h.secSkillCount = last + 1;
                    }
                    h.secSkill[skill] = int8_t(level);
                    pastLevelCase = h.secSkillPosition[skill] != 0;
                }
            }
            if (r() % 3 == 0) h.bodyArtifacts[17] = {0, -1};                     // a spellbook
            if (r() % 3 == 0) {  // a backpack past the row's 8 slots: the row's scroll arrows act
                const int pack = Between(r, 9, 64);
                for (int k = 0; k < h3::game::kBackpackSize; ++k) {
                    h.backpack[k].id = k < pack ? int32_t(7 + r() % 134) : -1;
                    h.backpack[k].extra = -1;
                }
                h.backpackCount = uint8_t(pack);
            }
            {  // A crafted save's hero stack of type -2 with creatures (uitest6, its own stream).
                std::mt19937 rh(uint32_t(c) * 7919u + uint32_t(k) * 104729u + 3u);
                if (rh() % 5 == 0) {
                    const int a = int(rh() % 7);
                    h.armyTypes[a] = -2, h.armyCounts[a] = int32_t(1 + rh() % 400);
                }
            }
            {  // uitest14, a stream of its own: a spellbook first in the backpack (showArtifact's spellbook window from
               // the backpack row), empty entries inside the backpack (a crafted save: setupDynamicStuff hides their
               // icons), a hero whose morale comes to 0 (doRollover's neutral morale text).
                std::mt19937 ru(uint32_t(c) * 2654435761u + uint32_t(k) * 40503u + 14u);
                int pack = 0;
                while (pack < h3::game::kBackpackSize && h.backpack[pack].id != -1) ++pack;
                if (pack > 1 && ru() % 3 == 0) h.backpack[0] = {0, -1};  // the row's first backpack slot
                if (pack > 2 && ru() % 3 == 0)
                    for (int e = int(ru() % 3) + 1; e > 0; --e) h.backpack[ru() % uint32_t(pack - 1)] = {-1, -1};
                if (ru() % 3 == 0) {
                    h.moraleBonus = 0;
                    h.flags &= ~0x800000u;
                    h.secSkill[6] = 0;  // Leadership
                    for (int a = 0; a < 17; ++a) h.bodyArtifacts[a] = {-1, -1};
                }
            }
            scrolldress::Dress(h, s.port.heroTables, h3::map::HeroWorldOf(g, false));
            g.heroes[size_t(id)] = h;
            g.players[size_t(local)].heroes[size_t(k)] = id;
        }
        g.players[size_t(local)].heroCount = int8_t(heroCount);
        g.players[size_t(local)].human = 1;
        // Towns: the local player's and a few others.
        const int townCount = r() % 6 == 0 ? 0 : Between(r, 1, 7);
        h3::map::PlayerTowns& pt = g.playerTowns[size_t(local)];
        for (int k = 0; k < townCount + 2; ++k) {
            h3::game::TownState t = RandomTown(r);
            t.number = uint8_t(g.towns.size());
            t.x = uint8_t(r() % 18), t.y = uint8_t(r() % 18), t.z = 0;
            t.owner = int8_t(k < townCount ? local : (local + 1) % 8);
            if (r() % 3 == 0 && !used.empty()) {
                t.visitingHero = used[r() % used.size()];
                h3::game::HeroState& v = g.heroes[size_t(t.visitingHero)];
                if (r() % 2) v.isVisible = 1, v.objectTypeUnder = 98, v.objectBelowFlag = 1, v.objectBelowSetup = t.number;
            }
            if (r() % 3 == 0 && !used.empty()) {
                const int hero = used[r() % used.size()];
                if (hero != t.visitingHero) t.garrisonHero = hero;
            }
            for (int a = 0; a < 7; ++a) {
                t.garrisonTypes[a] = r() % 3 ? -1 : scrstand::RealCreature(s.port, int(r() % 145));
                t.garrisonCounts[a] = t.garrisonTypes[a] == -1 ? 0 : int32_t(r() % 5 == 0 ? 0 : 1 + r() % 3000);
            }
            if (r() % 3 == 0) {
                t.type = 5;
                t.builtIncluded |= h3::game::BuildingBit(22);
                t.portalCreature = r() % 3 == 0 ? -1 : h3::game::kTownCreatures[r() % 9][r() % 14];
                t.portalCount = int16_t(r() % 30);
            }
            {  // A crafted save (uitest6, its own stream): a garrison stack of type -2 with creatures, the portal's
               // creature -2 (doRollover names them through getArmyName's "" arm; the portraits' frame 0 is in range).
                std::mt19937 rh(uint32_t(c) * 40503u + uint32_t(k) * 977u + 5u);
                if (rh() % 5 == 0) {
                    const int a = int(rh() % 7);
                    t.garrisonTypes[a] = -2, t.garrisonCounts[a] = int32_t(1 + rh() % 400);
                }
                if (t.type == 5 && rh() % 4 == 0) t.portalCreature = -2, t.portalCount = int16_t(1 + rh() % 30);
            }
            {  // uitest14, a stream of its own: a town whose name was never allocated (a map's custom name of length
               // 0: setupDynamicStuff's "" for the null buffer); a garrison hero with one stack (the garrison army's
               // viewArmy without its dismiss).
                std::mt19937 rt(uint32_t(c) * 69069u + uint32_t(k) * 362437u + 14u);
                if (rt() % 6 == 0) t.name.clear();
                if (t.garrisonHero != -1 && rt() % 2 == 0) {
                    h3::game::HeroState& gh = g.heroes[size_t(t.garrisonHero)];
                    const int keep = int(rt() % 7);
                    for (int a = 0; a < 7; ++a)
                        if (a != keep) gh.armyTypes[a] = -1, gh.armyCounts[a] = 0;
                    if (gh.armyTypes[keep] < 0) gh.armyTypes[keep] = scrstand::RealCreature(s.port, int(rt() % 145));
                    gh.armyCounts[keep] = int32_t(1 + rt() % 50);
                }
            }
            g.towns.push_back(t);
            if (k < townCount) pt.towns[size_t(k)] = int8_t(g.towns.size() - 1);
        }
        pt.count = townCount;
        g.players[size_t(local)].townCount = int8_t(townCount);
        g.players[size_t(local)].currentTown = int8_t(townCount && r() % 5 ? pt.towns[r() % townCount] : -1);
        // A hacked town count (re/notes/oor-player-lists.md), a stream of its own: on a quarter of the cases with towns
        // numTowns is 49..76 (or -1), the list's unused slots and the record's bytes past its 48 slots (+0x70..+0x8b,
        // written into the image before SyncGame) town indices. The original's rows read townIds[k] unchecked; ours
        // reads the bytes past the list from the record source (the stand's records after SyncGame).
        std::mt19937 rtc(uint32_t(c) * 2246822519u + 51u);
        const bool hackedTowns = townCount > 0 && rtc() % 4 == 0;
        if (hackedTowns) {
            const int count = rtc() % 8 == 0 ? -1 : 49 + int(rtc() % 28);
            uint8_t* rec = s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * uint32_t(local);
            for (uint32_t off = 0x70; off < 0x8c; ++off) rec[off] = uint8_t(rtc() % g.towns.size());
            for (int k = townCount; k < 48; ++k) pt.towns[size_t(k)] = int8_t(rtc() % g.towns.size());
            pt.count = int8_t(count);
            g.players[size_t(local)].townCount = int8_t(count);
        }
        // QR-F-5, a stream of its own: the first listed town gets a type past the 9 (a hacked save's signed byte). With
        // a fort, 9..17 (itpt.def's frames 18..35): setupDynamicStuff reads g_dwellingType's, s_constHordeEffects' and
        // g_siloIncome's .data after their rows for the built dwellings and the silo. Without a fort, -9..-1 (frames
        // 0..16) with no dwelling and no silo (those would read the run-time globals before the tables). The towns'
        // page from the top, no input: the rows as drawn.
        std::mt19937 rq5(uint32_t(c) * 2891336453u + 5u);
        if (townCount > 0 && rq5() % 5 == 0) {
            h3::game::TownState& t = g.towns[size_t(uint8_t(pt.towns[0]))];
            constexpr int kFort = 7, kSilo = 15, kFirstDwelling = 30, kLastDwelling = 43;
            if (rq5() % 4) {
                t.type = uint8_t(9 + rq5() % 9);
                t.built |= h3::game::BuildingBit(kFort);
                t.builtIncluded |= h3::game::BuildingBit(kFort);
                if (rq5() % 2) t.built |= h3::game::BuildingBit(kSilo), t.builtIncluded |= h3::game::BuildingBit(kSilo);
            } else {
                t.type = uint8_t(-1 - int(rq5() % 9));
                for (int b : {kFort, kFort + 1, kFort + 2, kSilo}) {
                    t.built &= ~h3::game::BuildingBit(b);
                    t.builtIncluded &= ~h3::game::BuildingBit(b);
                }
                for (int b = kFirstDwelling; b <= kLastDwelling; ++b) {
                    t.built &= ~h3::game::BuildingBit(b);
                    t.builtIncluded &= ~h3::game::BuildingBit(b);
                }
            }
            pastTypeCase = true;
        }
        // The flaggable objects.
        auto& o = g.map.map.objects;
        o.mines.clear();
        o.dwellings.clear();
        o.garrisons.clear();
        for (int k = Between(r, 0, 12); k > 0; --k) {
            h3::map::Mine m;
            m.owner = uint8_t(r() % 3 ? local : r() % 4 == 0 ? 0xff : r() % 8);
            static const uint8_t kTypes[] = {0, 1, 2, 3, 4, 5, 6, 6, 100, 7, 0xff};
            m.type = kTypes[r() % 11];
            m.abandoned = uint8_t(r() % 6 == 0);
            m.x = uint8_t(r() % 18), m.y = uint8_t(r() % 18), m.z = 0;
            o.mines.push_back(m);
        }
        for (int k = Between(r, 0, 10); k > 0; --k) {
            h3::map::Dwelling d;
            d.type = uint8_t(r() % 3 ? 17 : 20);
            d.subtype = uint8_t(d.type == 17 ? r() % 80 : r() % 2);
            d.owner = uint8_t(r() % 3 ? local : r() % 4 == 0 ? 0xff : r() % 8);
            for (int i = 0; i < 4; ++i) d.creatures[i] = i == 0 || r() % 2 ? scrstand::RealCreature(s.port, int(r() % 145)) : -1;
            d.x = uint8_t(r() % 18), d.y = uint8_t(r() % 18), d.z = 0;
            o.dwellings.push_back(d);
        }
        for (int k = Between(r, 0, 4); k > 0; --k) {
            h3::map::Garrison gar;
            gar.owner = uint8_t(r() % 3 ? local : r() % 8);
            gar.x = uint8_t(r() % 18), gar.y = uint8_t(r() % 18), gar.z = 0;
            g.map.map.body.cells[size_t(gar.y) * 18 + gar.x].objectSubtype = int16_t(r() % 2);
            o.garrisons.push_back(gar);
        }
        g.players[size_t(local)].shipyards.assign(size_t(r() % 4), 0x00050005u);
        // uitest9, a stream of its own (the cases' other draws stay as they were): on a third of the cases a long
        // flaggable strip (dwellings of the local player of 8 to 12 subtypes: more entries than the strip's seven
        // places; the mines count there only abandoned or as lighthouses) and its four buttons clicked first (end,
        // previous, next, home in a random order: doFlaggableButtons' every arm, updateFlaggableIcon past the end).
        static std::mt19937 strip(6007);
        const bool stripCase = strip() % 3 == 0;
        if (stripCase) {
            const int first = int(strip() % 60);
            for (int k = Between(strip, 8, 12); k > 0; --k) {
                h3::map::Dwelling d;
                d.type = 17;
                d.subtype = uint8_t(first + k);
                d.owner = uint8_t(local);
                d.creatures[0] = scrstand::RealCreature(s.port, int(strip() % 145));
                for (int i = 1; i < 4; ++i) d.creatures[i] = -1;
                d.x = uint8_t(strip() % 18), d.y = uint8_t(strip() % 18), d.z = 0;
                o.dwellings.push_back(d);
            }
        }
        {  // uitest14, a stream of its own: dwellings of hacked subtypes first in the strip (80 'P' Elementals, 81 'Q'
           // Golems, 86 'V': doRollover's labels past the creature generators and its empty default; FlagPort.def has
           // their frames, 88 in all), hovered by the aimed input below.
            std::mt19937 rs(uint32_t(c) * 1103515245u + 14u);
            if (rs() % 4 == 0)
                for (int k = 1 + int(rs() % 3); k > 0; --k) {
                    static const uint8_t kHacked[] = {80, 81, 86};
                    h3::map::Dwelling d;
                    d.type = 17;
                    d.subtype = kHacked[rs() % 3];
                    d.owner = uint8_t(local);
                    d.creatures[0] = scrstand::RealCreature(s.port, int(rs() % 145));
                    for (int i = 1; i < 4; ++i) d.creatures[i] = -1;
                    d.x = uint8_t(rs() % 18), d.y = uint8_t(rs() % 18), d.z = 0;
                    o.dwellings.insert(o.dwellings.begin(), d);
                }
        }
        for (auto& b : state.backpackStart) b = uint8_t(r() % 3 == 0 ? r() % 70 : 0);
        const bool allBackpacks = r() % 3 == 0;  // every row on its backpack page: the arrows shown
        for (auto& p : state.artifactPage) p = uint8_t(allBackpacks ? 2 : r() % 3);
        if (allBackpacks) state.type = 0;  // the heroes' page
        if (hackedTowns) state.type = 1;   // the towns' page
        if (pastTypeCase) state.type = 1, state.top[1] = 0;
        // A hero with a backpack page and a long backpack.
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        s.SetPlayers(local, local, local);
        PutObjects(s.refGame, g, local, objects);
        s.SyncGame();
        PutTownNames(s, names);
        // The current town (playerData +0x3f: m_townIds[-1] for the rows above the list) is not synced by the stand.
        s.refGame[scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * uint32_t(local) + 0x3f] =
            uint8_t(g.players[size_t(local)].currentTown);
        std::array<h3::map::PlayerRecordBytes, 8> records{};
        for (int q = 0; q < 8; ++q)
            std::memcpy(records[size_t(q)].data(),
                        s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * uint32_t(q), 0x168);
        const h3::map::ScopedPlayerRecordSource recordSource([&records](int q, h3::map::PlayerRecordBytes& out) {
            out = records[size_t(q)];
            return true;
        });
        s.Reset(uint32_t(r()));
        PutGlobals(state);
        const uint32_t seed = uint32_t(r());
        ref::CallCdecl<void>(ov::kSrand, seed);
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
        rw.currentPlayer = local;
        rw.watchPlayer = s.world.watchPlayer;
        rw.artifacts = &art;
        rw.rng = &rng;

        // The input: hovers, clicks, right clicks, keys; then Escape and Enter in turn (Escape closes the other
        // windows, Enter the overview).
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        if (pastLevelCase) {  // QR-F-6: every row's skill icons hovered (433 + 36 * item, row * 116 + 29)
            for (int row = 0; row < 4; ++row)
                for (int item = 0; item < 8; ++item) {
                    Message m;
                    m.codeX = m.mouseX = 449 + 36 * item;
                    m.codeY = m.mouseY = row * 116 + 45;
                    m.id = kMsgMouseMove;
                    s.Post(m);
                }
        }
        // uitest14, a stream of its own: on half of the cases the input starts aimed at the heroes' page - its button,
        // the first row's portrait (heroView: the dismissal above on the dismissing cases), then on each row the
        // backpack page button, a hover and a click on the first backpack slot and the two arrows (the row past the
        // player's heroes after a dismissal: getLastBackpackIndex's 0 in windowHandler, doRollover and
        // processIconSelect; a spellbook in the first slot: showArtifact's spellbook window).
        {
            std::mt19937 ra(uint32_t(c) * 1664525u + 1013904223u + 14u);
            if (ra() % 2 == 0) {
                auto click = [&s](int x, int y) {
                    Message m;
                    m.codeX = m.mouseX = x;
                    m.codeY = m.mouseY = y;
                    m.id = kMsgMouseMove;
                    s.Post(m);
                    m.id = kMsgLeftDown;
                    s.Post(m);
                    m.id = kMsgLeftUp;
                    s.Post(m);
                };
                for (int i = 0; i < 7; ++i) {  // the flaggable strip's icons hovered
                    Message m;
                    m.codeX = m.mouseX = 760;
                    m.codeY = m.mouseY = i * 57 + 70;
                    m.id = kMsgMouseMove;
                    s.Post(m);
                }
                click(760, 505);  // the heroes' page
                click(50, 60);    // the first row's portrait
                for (int row = 0; row < 4; ++row) {
                    const int y = row * 116;
                    click(650, y + 76);  // the backpack page
                    Message m;
                    m.codeX = m.mouseX = 330;
                    m.codeY = m.mouseY = y + 110;
                    m.id = kMsgMouseMove;
                    s.Post(m);
                    click(320 + int(ra() % 36), y + 95 + int(ra() % 35));  // the first backpack slot (316, y + 90)
                    click(300, y + 110);  // the left arrow (291, y + 90)
                    click(705, y + 110);  // the right arrow (697, y + 90)
                }
            }
        }
        // Half the cases start with clicks on the rows' page buttons and backpack arrows (8 of the ~300 widgets: the
        // random and aimed clicks rarely meet them), so the pages change and the arrows of a backpack page scroll.
        if (r() % 2 == 0) {
            for (int i = Between(r, 1, 12); i > 0; --i) {
                const int y = int(r() % 4) * 116;
                static const Rect kRowButtons[] = {{386, 70, 108, 16}, {498, 70, 108, 16}, {610, 70, 108, 16},
                                                   {291, 90, 22, 46},  {697, 90, 22, 46},  {291, 90, 22, 46},
                                                   {697, 90, 22, 46}};
                const Rect& t = kRowButtons[r() % std::size(kRowButtons)];
                Message m;
                m.codeX = m.mouseX = t.x + Between(r, 0, t.w - 1);
                m.codeY = m.mouseY = y + t.y + Between(r, 0, t.h - 1);
                m.id = kMsgMouseMove;
                s.Post(m);
                m.id = r() % 6 == 0 ? kMsgRightDown : kMsgLeftDown;
                m.qualifier = m.id == kMsgRightDown ? kModRight : 0;
                s.Post(m);
                m.id = m.id == kMsgRightDown ? kMsgRightUp : kMsgLeftUp;
                s.Post(m);
            }
        }
        if (stripCase) {
            static const Rect kStripButtons[] = {{733, 466, 61, 18}, {733, 24, 61, 18}, {733, 446, 61, 18},
                                                 {733, 4, 61, 18}};  // end, previous, next, home
            for (int i = Between(strip, 3, 10); i > 0; --i) {
                const Rect& t = kStripButtons[strip() % 4];
                Message m;
                m.codeX = m.mouseX = t.x + Between(strip, 0, t.w - 1);
                m.codeY = m.mouseY = t.y + Between(strip, 0, t.h - 1);
                m.id = kMsgMouseMove;
                s.Post(m);
                m.id = kMsgLeftDown;
                s.Post(m);
                m.id = kMsgLeftUp;
                s.Post(m);
            }
        }
        for (int i = Between(r, 0, 24); i > 0; --i) {
            Message m;
            const Rect& t = targets[r() % targets.size()];
            m.codeX = m.mouseX = r() % 8 == 0 ? Between(r, 0, 799) : t.x + Between(r, 0, std::max(0, t.w - 1));
            m.codeY = m.mouseY = r() % 8 == 0 ? Between(r, 0, 599) : t.y + Between(r, 0, std::max(0, t.h - 1));
            m.id = kMsgMouseMove;
            s.Post(m);
            const int kind = int(r() % 10);
            if (kind <= 3) {
                m.id = kMsgLeftDown;
                s.Post(m);
                m.id = kMsgLeftUp;
                s.Post(m);
            } else if (kind <= 5) {
                m.id = kMsgRightDown;
                m.qualifier = kModRight;
                s.Post(m);
                m.id = kMsgRightUp;
                s.Post(m);
            } else if (kind == 6 && r() % 3 == 0) {
                static const int kKeys[] = {0x49, 0x51, 0x47, 0x4f, 35, 20};
                Message k;
                k.id = kMsgKeyDown;
                k.codeX = kKeys[r() % 6];
                s.Post(k);
                k.id = kMsgKeyUp;
                s.Post(k);
            }
        }
        // Half the cases go on with input aimed at the widgets ours shows (scrstand::WidgetClicker: every button of
        // the rows, the pages and the flaggable strip), then the stand's Enters close the overview.
        scrstand::WidgetClicker clicker;
        const bool aimed = r() % 2 == 0;
        if (aimed) {
            clicker.r.seed(uint32_t(r()));
            clicker.budget = Between(r, 10, 80);
            clicker.keys = {0x49, 0x51, 0x47, 0x4f, 35, 20};
            for (int i = 0; i < 3; ++i) clicker.tail.insert(clicker.tail.end(), {int(kKeyEscape), int(kKeyEnter)});
            clicker.wm = s.st.wm.get();
            s.generator = std::ref(clicker);
        }
        for (int i = 0; i < (aimed ? 0 : 3); ++i)
            for (int key : {int(kKeyEscape), int(kKeyEnter)}) {
                Message k;
                k.id = kMsgKeyDown;
                k.codeX = key;
                s.Post(k);
                k.id = kMsgKeyUp;
                s.Post(k);
            }
        if (pastTypeCase) {  // QR-F-5: no input, the stand's Enters close the overview
            s.refScript.clear();
            s.myScript.clear();
            s.generator = nullptr;
        }
        for (int k = 0; k < 8; ++k) s.Answer(0x7801);
        s.escapeWhenDone = true;
        s.escapeKey = kKeyEnter;
        std::memset(exec.data(), 0, exec.size());
        // g_executive holds the mouse and window managers, as in the game: the town rows' recruit dialogs run on a nested
        // executive::doDialog (as Diff_TownScreen sets it up).
        ref::CallThis<int>(ov::kAddManager, static_cast<void*>(exec.data()), static_cast<void*>(s.st.refMouse), -1);
        ref::CallThis<int>(ov::kAddManager, static_cast<void*>(exec.data()), static_cast<void*>(s.st.refWm), -1);
        const uint32_t clock0 = uint32_t(r());
        if (std::getenv("H3_TRACE"))
            std::printf("== case %d: local %d heroes %d towns %d type %d top %d/%d\n", c, local, heroCount, townCount,
                        state.type, state.top[0], state.top[1]);

        // uitest14, a stream of its own: on a third of the cases each heroView dismisses its hero (the rows stay built
        // from the old count: the last row's hero is past the player's list - getLastBackpackIndex's 0 in the
        // backpack's click, hover and arrows).
        std::mt19937 rd(uint32_t(c) * 22695477u + 14u);
        const bool dismiss = rd() % 3 == 0;
        uint8_t* const refPlayer = s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * uint32_t(local);
        s.host.onHeroView = [&g, local, dismiss](int hero) {
            if (dismiss) RemoveHero(g.players[size_t(local)].heroCount, g.players[size_t(local)].heroes.data(), hero);
        };
        // Ours first: a case ours refuses (a frame the DEF lacks: the image would crash) does not run the image.
        uistand::g_clock = clock0;
        s.world.refused = false;
        OverviewWorld ow;
        ow.screens = &s.world;
        ow.recruit = &rw;
        ow.state = &state;
        ow.trimLoopingSounds = [&s](int k) { s.host.calls.push_back("trim " + std::to_string(k)); };
        ow.demobilizeCurrHero = [&s] { s.host.calls.push_back("demobilize 0 1"); };
        const auto book = s.world.spellbook;
        RunOverview(ow);
        if (s.world.refused) {
            s.world.spellbook = book;  // the image does not run this case: its book's page and hover latch stay
            ++cases;
            ++refused;
            hackedCases += hackedTowns;
            hackedRefused += hackedTowns;
            ++refusedAt[s.world.refusedAt];
            continue;
        }
        uistand::g_clock = clock0;
        if (std::getenv("H3_TRACE")) std::fflush(stdout);
        g_dismissPlayer = dismiss ? refPlayer : nullptr;
        const bool imageRan = Guarded([&] { ref::CallThis<void>(ov::kOverview, static_cast<void*>(s.refGame)); });
        g_dismissPlayer = nullptr;
        if (!imageRan) {
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": the image faulted");
            break;
        }
        dialogs += int(s.refDialogs.size());
        calls += int(s.refCalls.size());
        if (state.type == 1) ++towns;
        if (state.returnAction == 2) ++leaves;
        std::string d = s.Compare();
        if (d.empty()) d = CompareGlobals(state);
        if (d.empty()) d = s.CompareHeroes();
        if (d.empty()) {
            if (!rngtrace::SameRng(ov::kRand, rng)) d = "the rand state";
        }
        ++cases;
        hackedCases += hackedTowns;
        pastClassCases += pastClassCase;
        pastLevelCases += pastLevelCase;
        pastTypeCases += pastTypeCase;
        if (s.Refused()) {
            ++refused;
            hackedRefused += hackedTowns;
            ++refusedAt[s.world.refused ? s.world.refusedAt : 0];
            // The globals as the image left them, for the next case.
            continue;
        }
        pastClassCompared += pastClassCase;
        pastLevelCompared += pastLevelCase;
        pastTypeCompared += pastTypeCase;
        if (!d.empty() && bad < 8 && std::getenv("H3_DUMP")) {
            const std::string dir = std::getenv("H3_DUMP");
            DumpScreen(s.st.refScreen, dir + "/ov" + std::to_string(c) + "_ref.bmp");
            DumpScreen(s.st.myScreen, dir + "/ov" + std::to_string(c) + "_my.bmp");
            const size_t at = d.find('#');
            if (d.rfind("blits", 0) == 0 && at != std::string::npos) {
                const size_t k = size_t(std::atoi(d.c_str() + at + 1));
                if (k < s.st.refShots.size() && k < s.st.myShots.size()) {
                    DumpScreen(s.st.refShots[k], dir + "/ov" + std::to_string(c) + "_ref.bmp");
                    DumpScreen(s.st.myShots[k], dir + "/ov" + std::to_string(c) + "_my.bmp");
                }
            }
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    s.st.ui.rng = nullptr;
    s.host.onHeroView = nullptr;
    s.escapeKey = kKeyEscape;
    std::memset(s.refGame + ov::kMines + 4, 0, 12);
    std::memset(s.refGame + ov::kDwellings + 4, 0, 12);
    std::memset(s.refGame + ov::kGarrisons + 4, 0, 12);
    for (int p = 0; p < 8; ++p) {
        std::memset(s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * uint32_t(p) + ov::kShipyards + 4, 0, 12);
        std::memset(s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * uint32_t(p) + 0x70, 0xff, 0x18);
    }
    Put32(s.refGame + ov::kCells, uint32_t(savedCells));
    Put32(s.refGame + ov::kMapSize, uint32_t(savedSize));
    uistand::At<uint32_t>(ov::kAdvManager) = savedAdv;
    for (const auto& [line, k] : refusedAt) std::printf("  refused at line %d: %d\n", line, k);
    std::printf("  %d overviews (%d not reproduced, %d on the towns' page, %d left for a town), %d message boxes, %d "
                "other windows' calls\n",
                cases, refused, towns, leaves, dialogs, calls);
    std::printf("  %d with a hacked town count (%d not reproduced)\n", hackedCases, hackedRefused);
    std::printf("  QR-F-7: %d with a hero of class 18 (%d compared)\n", pastClassCases, pastClassCompared);
    std::printf("  QR-F-6: %d with a skill level outside 1..3 (%d compared)\n", pastLevelCases, pastLevelCompared);
    std::printf("  QR-F-5: %d with a town type past the 9 (%d compared)\n", pastTypeCases, pastTypeCompared);
    CHECK(pastTypeCases == 0 || pastTypeCompared > 0);
    RemoveVectoredExceptionHandler(veh);
    CHECK(cases > 0);
    CHECK(pastClassCompared > 0);
    CHECK(pastLevelCompared > 0);
    CHECK(hackedCases > hackedRefused);
    std::printf("  %d cases with genrltxt.txt blank (OORU3-T2)\n", blankCases);
    CHECK(blankCases > 0);
    CHECK_EQ(bad, 0);
}
