// SoD_SP's adventure fixes (block A3, re/notes/hd-logic-specs.md section 4): the WoG monoliths' exit list, the 12-bit
// monster record index, EventBug's record, the object index read unsigned, the artifact slots' second dword, and
// Development's artifact quests. The diff tests are the HD stand's option runs (re/notes/hd_mod.md "Block A3").
#include <cstdint>
#include <vector>

#include "h3/adv/ai_value.h"
#include "h3/map/h3m_map.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_adventure.h"
#include "h3/mod/sodsp_fusion.h"
#include "h3/mod/sodsp_state.h"
#include "h3/ui/screens/screen.h"
#include "h3/ui/screens/split_window.h"
#include "test.h"

using namespace h3;

namespace {
struct LoadedScope {
    mod::Options saved = mod::Current();
    bool mp = mod::Multiplayer();
    explicit LoadedScope(bool loaded) {
        mod::Current().sodsp.loaded = loaded;
        mod::Multiplayer() = false;
    }
    ~LoadedScope() {
        mod::Current() = saved;
        mod::Multiplayer() = mp;
    }
};

map::MapCell& Cell(map::MapBody& b, int x, int y, int z) { return b.cells[size_t((z * b.size + y) * b.size + x)]; }
}  // namespace

TEST(SodSpAdventure_WogLithExits) {
    map::MapBody body;
    CHECK(map::InitMapBody(body, 4, 1));
    std::vector<game::HeroState> heroes(3);
    auto lith = [&](int x, int y, int z, int16_t subtype) {
        map::MapCell& c = Cell(body, x, y, z);
        c.objectType = 45;
        c.objectSubtype = subtype;
        c.flags = 0x1000;
        c.setup = 7;
    };
    lith(1, 1, 0, 9);  // the source
    lith(3, 0, 0, 9);
    lith(2, 2, 1, 9);
    lith(0, 3, 0, 8);  // another colour
    // A hero standing on a two-way monolith of the colour (its record of the object under it).
    map::MapCell& standing = Cell(body, 0, 2, 1);
    standing.objectType = 0x22;
    standing.objectSubtype = 9;
    standing.flags = 0x1000;
    standing.setup = 2;
    heroes[2].objectTypeUnder = 45;
    const int64_t source = (0 * 4 + 1) * 4 + 1;
    std::vector<uint32_t> exits;
    {
        LoadedScope off(false);
        CHECK_EQ(mod::WogLithExits(body, &heroes, source, 45, true, exits), 0);
    }
    LoadedScope on(true);
    CHECK_EQ(mod::WogLithExits(body, &heroes, source, 45, true, exits), 1);
    // Index order: level 0 (3, 0), then level 1 (0, 2) the hero, (2, 2).
    CHECK_EQ(int(exits.size()), 3);
    if (exits.size() == 3) {
        CHECK(exits[0] == 3u);
        CHECK(exits[1] == ((1u << 10 | 2u) << 16));
        CHECK(exits[2] == (((1u << 10 | 2u) << 16) | 2u));
    }
    // enterLith leaves whirlpools to the pool; getRandomLith does not (its test looks at the result pointer).
    CHECK_EQ(mod::WogLithExits(body, &heroes, source, 0x6f, false, exits), 0);
    // A subtype of 7 or below: the pool.
    Cell(body, 1, 1, 0).objectSubtype = 7;
    CHECK_EQ(mod::WogLithExits(body, &heroes, source, 45, true, exits), 0);
    Cell(body, 1, 1, 0).objectSubtype = 9;
    // A hero id past the heroes is read unchecked: refused.
    standing.setup = 40;
    CHECK_EQ(mod::WogLithExits(body, &heroes, source, 45, true, exits), mod::kWogLithBad);
    standing.setup = 0xffffffffu;  // getHero(-1): none
    CHECK_EQ(mod::WogLithExits(body, &heroes, source, 45, true, exits), 1);
    CHECK_EQ(int(exits.size()), 2);
    mod::Multiplayer() = true;
    CHECK_EQ(mod::WogLithExits(body, &heroes, source, 45, true, exits), 0);
}

TEST(SodSpAdventure_SmallFixes) {
    const uint32_t setup = 0x80000000u | (0x123u << 19);
    {
        LoadedScope off(false);
        CHECK(mod::MonsterRecordIndex(setup, 4096) == 0x23u);
        CHECK(mod::ObjectIndex(0x8001) == -0x7fff);
        CHECK(mod::ObjectIndex(0xffff) == -1);
        CHECK(!mod::SodSpArtifactSlotKeepsExtra(0, 1, -1));
    }
    LoadedScope on(true);
    CHECK(mod::MonsterRecordIndex(setup, 0x124) == 0x123u);
    CHECK(mod::MonsterRecordIndex(setup, 0x123) == 0x23u);  // 12 bits past the records: the 8 bits
    CHECK(mod::ObjectIndex(0x8001) == 0x8001);
    CHECK(mod::ObjectIndex(0xffff) == -1);
    CHECK(mod::SodSpArtifactSlotKeepsExtra(0, 1, -1));
    CHECK(mod::SodSpArtifactSlotKeepsExtra(3, 1, -1));
    CHECK(!mod::SodSpArtifactSlotKeepsExtra(1, 1, -1));

    int32_t under = 26;
    uint32_t setupUnder = 0x80000;
    CHECK(!mod::EventBugClearUnder(1, under, setupUnder));  // the option off
    mod::Current().sodsp.eventBug = true;
    CHECK(!mod::EventBugClearUnder(0, under, setupUnder));  // not visible
    CHECK(mod::EventBugClearUnder(1, under, setupUnder));
    CHECK(under == 0 && setupUnder == 0);
    under = 26;
    setupUnder = 0x80000;
    mod::Multiplayer() = true;
    CHECK(!mod::EventBugClearUnder(1, under, setupUnder));
}

TEST(SodSpAdventure_DevelopmentArtifactQuest) {
    map::Quest q;
    q.type = 5;
    q.artifacts = {7, 7, 1, 1};
    game::HeroState h;
    for (game::HeroArtifact& a : h.bodyArtifacts) a = game::HeroArtifact{};
    for (game::HeroArtifact& a : h.backpack) a = game::HeroArtifact{};
    h.backpack[0].id = 7;
    h.backpack[1].id = 1;  // one spell scroll: removeArtifact(id) skips scrolls
    const adv::QuestState s{0, -1};
    LoadedScope on(true);
    std::vector<bool> m = adv::QuestArtifactsMissing(q, h);
    CHECK(!m[0] && !m[1] && !m[2] && !m[3]);
    CHECK(adv::QuestIsSatisfied(q, s, h, nullptr) == std::optional<bool>(true));
    mod::Current().sodsp.development = true;
    m = adv::QuestArtifactsMissing(q, h);
    CHECK(!m[0] && m[1] && !m[2] && !m[3]);
    CHECK(adv::QuestIsSatisfied(q, s, h, nullptr) == std::optional<bool>(false));
    h.bodyArtifacts[6].id = 7;
    m = adv::QuestArtifactsMissing(q, h);
    CHECK(!m[0] && !m[1]);
    CHECK(adv::QuestIsSatisfied(q, s, h, nullptr) == std::optional<bool>(true));
}

// HeroFusion (block A6, re/notes/hd-logic-specs.md 5): the option field, the Border Gate's traits byte and the Angel
// Wings' condition. The guards themselves are diff-tested on the HD stand (re/notes/hd_mod.md "Block A6").
TEST(SodSpAdventure_HeroFusion) {
    {
        LoadedScope off(false);
        CHECK(mod::SodSpOptionField(mod::kSodSpHeroFusionOption) == &mod::Options::SodSp::heroFusion);
        mod::Current().sodsp.heroFusion = true;
        CHECK(!mod::HeroFusionOn());
        CHECK(mod::BlocksLanding(212, 0) == 0);  // not loaded: the table's byte
        CHECK(!mod::AngelWingsFlyNext(34));
    }
    LoadedScope on(true);
    const mod::SodSpSession savedSession = mod::SodSpSessionState();
    mod::SodSpSession& s = mod::SodSpSessionState();
    mod::Current().sodsp.heroFusion = true;
    mod::SodSpResetOnGameStart(s);
    CHECK(s.fusionTraits == 1);
    CHECK(mod::BlocksLanding(212, 0) == 1);
    CHECK(mod::BlocksLanding(33, 0) == 0);  // other types: the table's
    CHECK(mod::BlocksLanding(33, 1) == 1);
    CHECK(mod::AngelWingsFlyNext(34));
    CHECK(!mod::AngelWingsFlyNext(33));
    CHECK(mod::HeroFusionSp());
    mod::Multiplayer() = true;
    CHECK(mod::HeroFusionOn() && !mod::HeroFusionSp());
    CHECK(!mod::AngelWingsFlyNext(34));
    mod::Multiplayer() = false;
    mod::Current().sodsp.heroFusion = false;
    mod::SodSpResetOnGameStart(s);
    CHECK(s.fusionTraits == 0);
    CHECK(mod::BlocksLanding(212, 1) == 0);  // loaded: SoD_SP's byte wins
    mod::SodSpSessionState() = savedSession;
}

// HD-A6b: splitArmy onto the same army and slot returns before the window with HeroFusion (the HD stand runs no screen
// tests: Diff_SplitWindow is GOG only). The world is never touched on that path.
TEST(SodSpAdventure_HeroFusionSelfSplit) {
    LoadedScope on(true);
    mod::Current().sodsp.heroFusion = true;
    const int before = mod::Changes()["HeroFusion: splitArmy onto itself"];
    ui::screens::ScreenWorld world{};
    int32_t types[7] = {1, 2, 3, -1, -1, -1, -1}, counts[7] = {5, 6, 7, 0, 0, 0, 0};
    const town::ArmyRef army{types, counts};
    ui::screens::SplitArmy(world, army, 1, army, 1, false, false);
    CHECK(mod::Changes()["HeroFusion: splitArmy onto itself"] == before + 1);
    CHECK(types[1] == 2 && counts[1] == 6);
}
