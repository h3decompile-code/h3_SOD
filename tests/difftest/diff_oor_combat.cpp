// oor-recheck-combat (re/notes/oor-recheck-combat.md): the combat group's unreachable / dead proofs rechecked against
// values a hex-edited map or save (or an edited .txt in a LOD) can carry.
//
// Diff_OorCombat_TowerSlot: a hero's army slot of creature 149 (the arrow tower; a hex editor writes any int16 there).
// combatManager::loadArmies GOG 0x463600 runs army::init + army::loadResources for every group slot; row 149 of the
// creature table names no DEF (homm3-decomp creaturetype.cpp: "" for the tower), so GetSprite gives 0 and the wait
// frame's read faults. The image's army::initialize + loadResources against ours (InitializeStack, then
// LoadStackResources, which must refuse); OpenCombatScreen loads it (before, ours skipped every type-149 stack as if it
// were one of the towers loadArmies adds on the pseudo-hexes 0xfb / 0xfe / 0xff). So no visible battle holds a type-149
// stack on a cell: the markCreatureEffect tower arms of the cell code (checkChangeHighlighter, cycleCombatScreen,
// resetRound, processCombatMsg, resetCyclingCreatures) stay unreachable.
//
// Diff_OorCombat_SiegeTownTypes: a siege of a town whose type byte (signed char town::m_type) is outside 0..8.
// combatManager::loadIcons GOG 0x463370 reads s_wallTraits[type] (GOG 0x66d848, 9 x 18 records of 0x24 bytes)
// unchecked and passes every non-null file name pointer of the row to GetBitmap816. The image's loadIcons is run for
// every such type under CallGuarded: where it faults, the visible siege never reaches drawWall / drawMoatOverlay, whose
// clip arms are the rows; ours refuses every such type (WallTraits).
// oor-close-siege: the hidden siege reads the same rows (combatManager::open runs loadIcons in a quick combat too), and
// with a citadel initializeArchers reads s_archerTraits[type] past its rows. Ours models what each read finds
// (LoadOorSiegeRows: OorRead Runs / Faults where the bytes are static, Unknown where they are run-time memory); here
// the model's verdicts are checked against the image: a Faults row must fault the image's loadIcons (or, with a
// citadel, its initializeArchers), a Runs row must not. Unknown rows are counted only (the stand's memory there is not
// a game's). Diff_OorSiege_HiddenBattles runs the Runs rows' battles to their end.
#include <cstdio>
#include <cstring>
#include <random>
#include <vector>

#include "difftest/cache_guard.h"
#include "difftest/combat_stand.h"
#include "difftest/throw_catch.h"
#include "difftest/ui_stand.h"
#include "h3/combat/battle_start.h"
#include "h3/ui/combat/combat_screen.h"
#include "test.h"

using namespace combat_stand;

namespace {
constexpr uint32_t kInitialize = 0x43d730, kLoadResources = 0x43d9f0, kGetSample = 0x55c720;  // GOG
constexpr uint32_t kLoadIcons = 0x463370, kResourceDispose = 0x55d0f0, kWallImages = 0x13df8;  // GOG; cm offset
constexpr uint32_t kInitArchers = 0x466c50, kArchers = 0x13d78;  // GOG fastcall cm::initializeArchers; cm offset
constexpr int32_t kTower = 149;

void ReleaseSprite(uint8_t* e) {  // the image's DEF back to its cache (vftable slot 1), as the battle's end does
    if (const uint32_t sprite = U32At(e + 0x164)) {
        const uint32_t vft = U32At(reinterpret_cast<const uint8_t*>(uintptr_t(sprite)));
        ref::CallThis<void>(U32At(reinterpret_cast<const uint8_t*>(uintptr_t(vft)) + 4),
                            reinterpret_cast<void*>(uintptr_t(sprite)));
    }
    std::memset(e + 0x164, 0, 0x2c);
}
}  // namespace

TEST(Diff_OorCombat_TowerSlot) {
    uistand::Session ses;
    uistand::Stand& st = ses.st;
    if (!st.Ok()) SKIP("no game data");
    cacheguard::Guard guard(st.cache);
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    const h3::ui::CombatScreenExeData cd = ref::ExeFor<h3::ui::CombatScreenExeData>();
    h3::ui::CombatScreenTables tables;
    CHECK(h3::ui::LoadCombatScreenTables(s.exe, cd, tables));
    CHECK(s.db.creatures.size() > size_t(kTower) && s.db.creatures[size_t(kTower)].defName.empty());
    const uint32_t quick = *At<uint32_t>(ca::kQuickCombat);
    *At<uint32_t>(ca::kQuickCombat) = 0;  // a visible battle: loadResources runs
    st.Patch(kGetSample, {0x31, 0xc0, 0xc3});  // the samples: none (the host's)
    h3::ui::CombatScreen scr;
    scr.ui = &st.ui;
    scr.data.tables = &tables;
    scr.data.db = &s.db;
    scr.data.heroTables = &s.tables;
    std::mt19937 r(0x463600);
    Counter init;
    int faults = 0, refused = 0, cases = 0;
    uint32_t faultAt = 0;
    for (int it = 0; it < test::Cases(24); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        const int side = int(r() % 2);
        if (b.stackCount[size_t(side)] <= 0) continue;
        const int32_t pos = b.stacks[size_t(side)][0].position;
        if (pos < 0 || pos >= kHexCount) continue;
        const bool hero = w.hasHero[size_t(side)];
        h3::game::HeroState* h = hero ? &w.heroes[size_t(side)] : nullptr;
        const int32_t count = int32_t(1 + r() % 50);
        const CombatContext c = s.Context(b.field, mapKind);
        BattleStack ours = b.stacks[size_t(side)][0];
        if (!InitializeStack(ours, kTower, count, h, side, 0, pos, 0, c)) {
            test::Fail(__FILE__, __LINE__, "InitializeStack(149) refused");
            continue;
        }
        WriteWorld(s, w);
        uint8_t* e = s.Stack(side, 0);
        std::memset(e + 0x164, 0, 0x2c);
        ref::CallThis<void>(kInitialize, Vp(e), kTower, count, Vp(hero ? s.heroes[size_t(side)] : nullptr), side, 0,
                            pos);
        const uint32_t now = U32At(e + 0xfc);  // GameTime::get
        ours = b.stacks[size_t(side)][0];
        InitializeStack(ours, kTower, count, h, side, 0, pos, now, c);
        uint8_t buf[kBattleStackSize] = {};
        StackToBytes(ours, buf);
        init.Check(std::memcmp(e, buf, 0x164) == 0, "army::initialize(149) case " + Str(it));
        // army::loadResources: GetSprite("") is 0, GetFrame(cs_wait, 0) on it faults.
        const uint32_t fault = throwcatch::CallGuarded([&] { ref::CallThis<void>(kLoadResources, Vp(e)); });
        ++cases;
        if (fault) {
            ++faults;
            faultAt = throwcatch::g_faultAt;
        }
        ReleaseSprite(e);
        b.stacks[size_t(side)][0] = ours;
        b.field.hidden = false;
        scr.refused = 0;
        h3::ui::LoadStackResources(scr, b, {int8_t(side), 0});
        refused += scr.refused > 0;
        if (scr.stackSprites[size_t(side)][0]) st.ui.Dispose(scr.stackSprites[size_t(side)][0]);
        scr.stackSprites[size_t(side)][0] = nullptr;
    }
    *At<uint32_t>(ca::kQuickCombat) = quick;
    Put32(s.Game() + ca::kMapKind, 0);
    std::printf("  type-149 group slot: %d cases, army::initialize equal %d, loadResources faulted %d (at %08x), ours "
                "refused %d\n", cases, init.runs - init.bad, faults, faultAt, refused);
    CHECK(cases > 0);
    CHECK_EQ(init.bad, 0);
    CHECK_EQ(faults, cases);
    CHECK_EQ(refused, cases);
}

TEST(Diff_OorCombat_SiegeTownTypes) {
    uistand::Session ses;
    uistand::Stand& st = ses.st;
    if (!st.Ok()) SKIP("no game data");
    cacheguard::Guard guard(st.cache);
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only (the rows are GOG data)");
    uint8_t* cm = s.cm;
    std::vector<uint8_t> savedCm(cm, cm + 0x14000);
    uint8_t* town = ImageNew(0x200);
    std::memset(town, 0, 0x200);
    const uint32_t savedVersion = U32At(s.Game() + ca::kMapKind);
    Put32(s.Game() + ca::kMapKind, 2);
    int faults = 0, ran = 0, oursRefused = 0, picturesLoaded = 0;
    std::string survivors;
    const h3::ui::CombatScreenExeData cd = ref::ExeFor<h3::ui::CombatScreenExeData>();
    h3::ui::CombatScreenTables tables;
    CHECK(h3::ui::LoadCombatScreenTables(s.exe, cd, tables));
    h3::ui::CombatScreen scr;
    scr.ui = &st.ui;
    scr.data.tables = &tables;
    scr.data.db = &s.db;
    scr.data.heroTables = &s.tables;
    StartConstants k;
    CHECK(LoadStartConstants(s.exe, ref::ExeFor<StartExeData>(), k));
    CHECK(LoadOorSiegeRows(s.exe, k));
    Counter iconsModel, archersModel;
    int verdicts[2][3] = {};  // [icons, archers][Unknown, Faults, Runs]
    int unknownFaults[2] = {}, unknownRan[2] = {};
    std::string runsList;
    for (int type = -128; type < 128; ++type) {
        if (type >= 0 && type <= 8) continue;
        const OorSiegeRow& row = k.oorSiege[size_t(type + 128)];
        town[4] = uint8_t(int8_t(type));
        Put32(cm + ca::kCmTown, uint32_t(uintptr_t(town)));
        Put32(cm + ca::kCmSiege, 1);  // a fort
        Put32(cm + ca::kCmHeroes, 0);
        Put32(cm + ca::kCmHeroes + 4, 0);
        std::memset(cm + kWallImages, 0, 18 * 5 * 4);
        const uint32_t fault = throwcatch::CallGuarded([&] { ref::CallThis<void>(kLoadIcons, Vp(cm)); });
        ++verdicts[0][int(row.icons)];
        if (row.icons == OorRead::Unknown) {
            ++(fault ? unknownFaults[0] : unknownRan[0]);
        } else {
            iconsModel.Check((row.icons == OorRead::Faults) == (fault != 0), "loadIcons, type " + Str(type));
        }
        // With a citadel: initializeArchers after a loadIcons that ran.
        if (!fault) {
            Put32(cm + ca::kCmSiege, 2);
            std::memset(cm + kArchers, 0, 3 * 0x24);
            const uint32_t archerFault = throwcatch::CallGuarded([&] { ref::CallFast<void>(kInitArchers, Vp(cm)); });
            ++verdicts[1][int(row.archers)];
            if (row.archers == OorRead::Unknown) {
                ++(archerFault ? unknownFaults[1] : unknownRan[1]);
            } else {
                archersModel.Check((row.archers == OorRead::Faults) == (archerFault != 0),
                                   "initializeArchers, type " + Str(type));
            }
            for (int q = 0; q < 3; ++q)  // the DEFs it loaded go back to the cache
                for (uint32_t off : {4u, 8u})
                    if (const uint32_t sprite = U32At(cm + kArchers + 0x24 * q + off)) {
                        const uint32_t vft = U32At(reinterpret_cast<const uint8_t*>(uintptr_t(sprite)));
                        ref::CallThis<void>(U32At(reinterpret_cast<const uint8_t*>(uintptr_t(vft)) + 4),
                                            reinterpret_cast<void*>(uintptr_t(sprite)));
                    }
            std::memset(cm + kArchers, 0, 3 * 0x24);
            Put32(cm + ca::kCmSiege, 1);
            if (row.icons == OorRead::Runs && row.hitPointsKnown) runsList += " " + Str(type);
        }
        if (fault) {
            ++faults;
        } else {
            ++ran;
            int loaded = 0;
            for (int k = 0; k < 18 * 5; ++k) loaded += U32At(cm + kWallImages + 4 * k) != 0;
            char tmp[48];
            std::snprintf(tmp, sizeof tmp, " %d (%d pictures)", type, loaded);
            survivors += tmp;
            picturesLoaded += loaded;
        }
        for (int k = 0; k < 18 * 5; ++k)  // the wall pictures it loaded go back to the cache
            if (const uint32_t bm = U32At(cm + kWallImages + 4 * k))
                ref::CallThis<void>(kResourceDispose, reinterpret_cast<void*>(uintptr_t(bm)));
        // Ours: the siege of such a town refuses at loadIcons (WallTraits).
        World w;
        Battle& b = w.b;
        b.field.townType = uint8_t(int8_t(type));
        b.field.siege = 1;
        b.field.hasTown = true;
        b.stackCount = {0, 0};
        scr.refused = 0;
        h3::ui::OpenCombatScreen(scr, b);
        oursRefused += scr.refused > 0;
        h3::ui::CloseCombatScreen(scr, b);
    }
    std::memcpy(cm, savedCm.data(), savedCm.size());
    Put32(s.Game() + ca::kMapKind, savedVersion);
    std::printf("  loadIcons over the town types outside 0..8: faulted %d, ran %d (%s), ours refused %d\n", faults, ran,
                survivors.empty() ? "none" : survivors.c_str(), oursRefused);
    std::printf("  the model (LoadOorSiegeRows): loadIcons unknown %d (the stand: faulted %d, ran %d), faults %d, runs %d;"
                " initializeArchers unknown %d (faulted %d, ran %d), faults %d, runs %d; fort battles with static walls:%s\n",
                verdicts[0][0], unknownFaults[0], unknownRan[0], verdicts[0][1], verdicts[0][2], verdicts[1][0],
                unknownFaults[1], unknownRan[1], verdicts[1][1], verdicts[1][2], runsList.c_str());
    CHECK_EQ(oursRefused, 247);
    CHECK_EQ(iconsModel.bad, 0);
    CHECK_EQ(archersModel.bad, 0);
    CHECK(verdicts[0][1] > 0 && verdicts[0][2] > 0 && verdicts[1][1] > 0);
}

// oor-close-siege: a hero class outside 0..17 (hero +0x30, an int32 a hacked save sets to anything). loadIcons (in a
// quick combat too) gives GetSprite g_combatHeroSprites[akHeroClassTraits[class].m_townType][akHeroTraits[id].m_sex]:
// the class row past the 18 rows names a town, a town outside 0..8 a record past the 9 x 2. combat::HeroSpriteRead
// models what the reads find; the image's loadIcons runs for the classes whose row lies in the exe's read-only
// sections (every one under H3_FULL, a sample else) and a band around the table: a Faults verdict must fault it, a
// Runs one must not; a Runs class whose row names a town 0..8 gets that town's picture on both sides (the image's
// sprite name against CombatHeroTown's).
TEST(Diff_OorCombat_HeroClassSprite) {
    uistand::Session ses;
    uistand::Stand& st = ses.st;
    if (!st.Ok()) SKIP("no game data");
    cacheguard::Guard guard(st.cache);
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only (the rows are GOG data)");
    StartConstants k;
    CHECK(LoadStartConstants(s.exe, ref::ExeFor<StartExeData>(), k));
    CHECK(LoadOorSiegeRows(s.exe, k));
    const h3::ui::CombatScreenExeData cd = ref::ExeFor<h3::ui::CombatScreenExeData>();
    h3::ui::CombatScreenTables tables;
    CHECK(h3::ui::LoadCombatScreenTables(s.exe, cd, tables));
    h3::ui::CombatScreen scr;
    scr.ui = &st.ui;
    scr.data.tables = &tables;
    scr.data.db = &s.db;
    scr.data.heroTables = &s.tables;
    scr.data.start = &k;
    uint8_t* cm = s.cm;
    std::vector<uint8_t> savedCm(cm, cm + 0x14000);
    uint8_t* hero = ImageNew(0x500);
    std::memset(hero, 0, 0x500);
    constexpr uint32_t kClassTraits = 0x67d868, kHeroSpritesCm = 0x5404, kFlagsCm = 0x540c;  // GOG; cm offsets
    // The classes: those whose row lies in .text / .rdata (the image's own bytes), a band around the table, a few
    // extremes.
    std::vector<int32_t> classes;
    const int step = test::Full() ? 1 : 8;
    int n = 0;
    for (int64_t c = -(int64_t(kClassTraits) - 0x400000) / 0x40; c < 0; ++c)
        if (s.exe.AtReadOnly(uint32_t(kClassTraits + c * 0x40), 4) && n++ % step == 0) classes.push_back(int32_t(c));
    for (int32_t c = -64; c < 82; ++c)
        if (c < 0 || c > 17) classes.push_back(c);
    for (int32_t c : {0x7fffffff, int32_t(0x80000000), 0x10000, -0x10000, 1 << 24}) classes.push_back(c);
    std::mt19937 r(0x67d868);
    Counter model, picture;
    int verdicts[3] = {}, unknownFaults = 0, unknownRan = 0, townInRange = 0, oursShown = 0, otherNames = 0;
    for (int32_t c : classes) {
        const int32_t id = int32_t(r() % 156);
        const int32_t sex = s.db.heroes[size_t(id)].female;
        Put32(hero + 0x1a, uint32_t(id));  // hero::m_id (int16 +0x1a; the two bytes after it 0)
        Put32(hero + 0x30, uint32_t(c));   // hero::m_heroClass
        const int side = int(r() % 2);
        Put32(cm + ca::kCmTown, 0);
        Put32(cm + ca::kCmSiege, 0);
        Put32(cm + ca::kCmHeroes, side == 0 ? uint32_t(uintptr_t(hero)) : 0);
        Put32(cm + ca::kCmHeroes + 4, side == 1 ? uint32_t(uintptr_t(hero)) : 0);
        std::memset(cm + kHeroSpritesCm, 0, 16);
        const uint32_t fault = throwcatch::CallGuarded([&] { ref::CallThis<void>(kLoadIcons, Vp(cm)); });
        const h3::combat::HeroSpriteName m = HeroSpriteRead(k, c, sex);
        ++verdicts[int(m.read)];
        if (m.read == OorRead::Unknown) {
            ++(fault ? unknownFaults : unknownRan);
        } else {
            model.Check((m.read == OorRead::Faults) == (fault != 0),
                        "class " + Str(c) + " (town " + Str(m.town) + ", sex " + Str(sex) + "): loadIcons " +
                            (fault ? "faulted" : "ran"));
        }
        const uint32_t sprite = fault ? 0 : U32At(cm + kHeroSpritesCm + 4 * side);
        // Ours on the screen: the town's picture when the row names a town 0..8, else refused.
        h3::game::HeroState h;
        h.id = id;
        h.heroClass = c;
        const std::optional<int32_t> town = h3::ui::CombatHeroTown(scr, h);
        if (m.read == OorRead::Runs && m.town >= 0 && m.town <= 8) {
            ++townInRange;
            const std::string want = tables.heroSprites[size_t(m.town)][size_t(sex)];
            const char* got = sprite ? reinterpret_cast<const char*>(uintptr_t(sprite) + 4) : "";
            picture.Check(town && *town == m.town && sprite && _stricmp(got, want.c_str()) == 0,
                          "class " + Str(c) + ": the image's picture " + got + ", ours " + want);
            oursShown += town.has_value();
        } else {
            picture.Check(!town, "class " + Str(c) + ": ours shows a picture past the 9 x 2 records");
            otherNames += m.read == OorRead::Runs;
        }
        for (uint32_t off : {kHeroSpritesCm, kHeroSpritesCm + 4, kFlagsCm, kFlagsCm + 4})  // back to the cache
            if (const uint32_t sp = fault ? 0 : U32At(cm + off)) {
                const uint32_t vft = U32At(reinterpret_cast<const uint8_t*>(uintptr_t(sp)));
                ref::CallThis<void>(U32At(reinterpret_cast<const uint8_t*>(uintptr_t(vft)) + 4),
                                    reinterpret_cast<void*>(uintptr_t(sp)));
            }
        std::memset(cm + kHeroSpritesCm, 0, 16);
    }
    std::memcpy(cm, savedCm.data(), savedCm.size());
    std::printf("  hero classes outside 0..17: %zu tried; the model unknown %d (the stand: faulted %d, ran %d), faults "
                "%d, runs %d (a town 0..8 %d: the same picture, ours shows %d; a name past the records %d)\n",
                classes.size(), verdicts[0], unknownFaults, unknownRan, verdicts[1], verdicts[2], townInRange,
                oursShown, otherNames);
    CHECK_EQ(model.bad, 0);
    CHECK_EQ(picture.bad, 0);
    CHECK(verdicts[1] > 0 && verdicts[2] > 0 && townInRange > 0);
}
