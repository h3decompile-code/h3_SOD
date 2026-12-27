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
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include <windows.h>

#include "difftest/cache_guard.h"
#include "difftest/combat_stand.h"
#include "difftest/coverage.h"
#include "difftest/throw_catch.h"
#include "difftest/ui_stand.h"
#include "h3/combat/battle_start.h"
#include "h3/ui/combat/combat_screen.h"
#include "h3/ui/combat/combat_view.h"
#include "h3/ui/screens/hero_screen.h"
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
// ORDER-DEP3: whether n bytes from va are committed, readable memory of this process (no guard page).
static bool Readable(uint32_t va, size_t n) {
    for (uint64_t at = va, end = uint64_t(va) + n; at < end;) {
        MEMORY_BASIC_INFORMATION m{};
        if (!VirtualQuery(reinterpret_cast<const void*>(uintptr_t(at)), &m, sizeof m) || m.State != MEM_COMMIT ||
            (m.Protect & (PAGE_NOACCESS | PAGE_GUARD)) || !(m.Protect & 0xee))  // 0xee: the readable PAGE_ kinds
            return false;
        at = uint64_t(uintptr_t(m.BaseAddress)) + m.RegionSize;
    }
    return true;
}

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
    Counter model, picture, byName;  // byName: QR1-T11a
    int byNameDefs = 0, byNameUnknown = 0;
    int verdicts[3] = {}, unknownFaults = 0, unknownRan = 0, townInRange = 0, oursShown = 0, otherNames = 0;
    int longNames = 0;  // ORDER-DEP3: names with no end within 4096 readable bytes (not run)
    size_t longestName = 0;  // the longest readable name the image was run with
    std::map<std::string, std::string> otherDefs;  // QR1-T11: name -> the first town and the image's lookup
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
        // A coverage run (H3_COVERAGE): the class row and the picture record may lie in the image's code, where a
        // block's int3 would change what loadIcons reads; those bytes lose their int3s for good.
        if (cov::Active()) {
            const uint32_t row = kClassTraits + uint32_t(c) * 0x40u;
            if (s.exe.AtReadOnly(row, 4)) {
                cov::Disarm(row, 0x40);
                uint32_t townRow = 0;
                cov::ReadCode(row, &townRow, 4);
                const uint32_t e = 0x63bd40u + townRow * 0x20u + uint32_t(sex) * 0x10u;  // g_combatHeroSprites
                if (s.exe.AtReadOnly(e, 4)) {
                    uint32_t name = 0;
                    cov::ReadCode(e, &name, 4);
                    cov::Disarm(e, 0x10);
                    if (s.exe.AtReadOnly(name, 1)) cov::Disarm(name, 65);
                }
            }
        }
        // ORDER-DEP3: the row, the record and the name the image reads may lie anywhere in the process (the extreme
        // classes put the row past the image) and in its run-time memory, which earlier tests leave filled (the
        // stands' screens of random pixels); a missing DEF's message then streams that run byte by byte
        // (reportMissingSpriteResource: the old stringbuf grows by a few bytes at a time), and a run of megabytes ran
        // for minutes in a full run's chain and ended in bad_alloc (0xE06D7363). The image is not run when the live
        // name has no end within kLongName readable bytes (where the reads fault, the image faults alike).
        {
            constexpr uint32_t kHeroSprites = 0x63bd40;  // GOG g_combatHeroSprites
            constexpr size_t kLongName = 0x1000;
            const uint32_t row = kClassTraits + uint32_t(c) * 0x40u;
            uint32_t e = 0, name = 0;
            if (Readable(row, 4)) e = kHeroSprites + U32At(reinterpret_cast<const uint8_t*>(uintptr_t(row))) * 0x20u +
                                      uint32_t(sex) * 0x10u;
            if (e && Readable(e, 4)) name = U32At(reinterpret_cast<const uint8_t*>(uintptr_t(e)));
            if (name && Readable(name, kLongName)) {
                const char* text = reinterpret_cast<const char*>(uintptr_t(name));
                const size_t length = size_t(std::find(text, text + kLongName, '\0') - text);
                if (length == kLongName) {
                    ++longNames;
                    continue;
                }
                longestName = std::max(longestName, length);
            }
        }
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
            // QR1-T11: the names a town outside 0..8 reads, and whether the image's GetSprite found a DEF of that
            // name (a missing one gives 0: drawCombatHero dereferences it).
            if (m.read == OorRead::Runs) {
                std::string& entry = otherDefs[s.exe.CString(m.name)];
                if (entry.empty()) entry = "town " + Str(m.town) + (sprite ? " DEF found" : " no DEF");
                // QR1-T11a: ours opens the screen with the record's name - the image's DEF when it found one, and a
                // name whose GetSprite gives 0 (the screen refused) when it did not.
                // A record ours does not know (a name in run-time memory or no printable DEF name) refuses the
                // screen; every DEF the image found by a .def name must be ours too.
                const std::optional<h3::ui::CombatHeroSprite> mine = h3::ui::CombatHeroSpriteOf(scr, h);
                const char* got = sprite ? reinterpret_cast<const char*>(uintptr_t(sprite) + 4) : "";
                const size_t gotLength = std::strlen(got);
                const bool defName = gotLength > 4 && _stricmp(got + gotLength - 4, ".def") == 0;
                h3::res::Def* def = mine ? st.ui.GetSprite(mine->name.c_str()) : nullptr;
                if (mine || (sprite && defName))
                    byName.Check(mine && (sprite ? def && _stricmp(got, mine->name.c_str()) == 0 : !def),
                                 "class " + Str(c) + ": the image's picture '" + got + "', ours '" +
                                     (mine ? mine->name : std::string("-")) + "'" + (def ? " (a DEF)" : ""));
                else
                    ++byNameUnknown;
                if (def) st.ui.Dispose(def);
                byNameDefs += sprite != 0 && mine.has_value();
            }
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
    for (const auto& [name, what] : otherDefs) std::printf("    past the records: '%s' (%s)\n", name.c_str(), what.c_str());
    std::printf("  QR1-T11a: names past the records opened by name %d of %d (%d the image's DEFs); not known %d\n",
                byName.runs - byName.bad, byName.runs, byNameDefs, byNameUnknown);
    std::printf("  ORDER-DEP3: %d classes not run (the name has no end within 4096 readable bytes); the longest name "
                "run %zu bytes\n",
                longNames, longestName);
    CHECK_EQ(model.bad, 0);
    CHECK_EQ(picture.bad, 0);
    CHECK_EQ(byName.bad, 0);
    CHECK(verdicts[1] > 0 && verdicts[2] > 0 && townInRange > 0);
}

// L2A-G4-1: getArmyName GOG 0x440100 (a fastcall inline of the combat lines: the damage message, the spell damage, the
// resurrection lines) guards `type < 0 || type > g_creatureTypeLast` (150) and the table holds 150 rows, so type 150
// reads the name pointer of the row past it (the town creature table's ints: not a string; ADV-F10). The image's
// names of -3..152 against CombatView::CreatureName: equal strings for 0..149 and "" outside 0..150; for 150 the
// image's pointer must fault when read and ours must refuse the battle.
TEST(Diff_OorCombat_CreatureName150) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    constexpr uint32_t kGetArmyName = 0x440100;  // GOG
    h3::ui::CombatScreen scr;
    World w;
    h3::ui::CombatView view(scr, w.b, s.db);
    int equal = 0, faults = 0;
    for (int32_t type = -3; type <= 152; ++type)
        for (int32_t count : {1, 2}) {
            const uint32_t p = ref::CallFast<uint32_t>(kGetArmyName, type, count);
            scr.refused = 0;
            const std::string ours = view.CreatureName(type, count);
            if (type == 150) {
                std::string image;
                const uint32_t fault = throwcatch::CallGuarded([&] {
                    image = reinterpret_cast<const char*>(uintptr_t(p));
                });
                faults += fault != 0;
                CHECK(fault != 0);
                CHECK_EQ(scr.refused, 1);
                continue;
            }
            CHECK_EQ(scr.refused, 0);
            const std::string image = p ? reinterpret_cast<const char*>(uintptr_t(p)) : "";
            if (image == ours) ++equal;
            else test::Fail(__FILE__, __LINE__, "getArmyName(" + Str(type) + ", " + Str(count) + "): image '" + image +
                                                    "', ours '" + ours + "'");
        }
    std::printf("  getArmyName -3..152: equal %d of 310, type 150 faulted %d of 2 (ours refused)\n", equal, faults);
    CHECK_EQ(equal, 310);
    CHECK_EQ(faults, 2);
}

// BT-Q8-1: a stack of type -595 (a hacked army's int16 slot): army::initialize copies the exe's row past
// akCreatureTypeTraits (advmgr's DEF name tables: the shooter flag set, sprite abf01w.def), loadResources reads
// g_monFrameInfo[-595] (the Victor TIFF IFD template) and, the type being outside the missile switch, takes the default
// arm GOG 0x43ddfa: ECX = [ebp-4], the prologue's `push ecx` slot (this), so GetSprite looks the army record's first
// bytes up as a name - two "could not find" message boxes, NULL, and +0x168 = NULL; the battle goes on. Ours (before:
// a refusal at load) must load the same: no refusal, the same two message texts (the image's hooked MessageBoxA, ours
// the host's onMissing), the missile null.
TEST(Diff_OorCombat_ShooterMissile) {
    uistand::Session ses;
    uistand::Stand& st = ses.st;
    if (!st.Ok()) SKIP("no game data");
    cacheguard::Guard guard(st.cache);
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    constexpr int32_t kType = -595;
    const h3::ui::CombatScreenExeData cd = ref::ExeFor<h3::ui::CombatScreenExeData>();
    h3::ui::CombatScreenTables tables;
    CHECK(h3::ui::LoadCombatScreenTables(s.exe, cd, tables));
    const uint32_t quick = *At<uint32_t>(ca::kQuickCombat);
    *At<uint32_t>(ca::kQuickCombat) = 0;  // a visible battle: loadResources runs
    st.Patch(kGetSample, {0x31, 0xc0, 0xc3});  // the samples: none (the host's)
    h3::ui::CombatScreen scr;
    scr.ui = &st.ui;
    scr.data.tables = &tables;
    scr.data.db = &s.db;
    scr.data.heroTables = &s.tables;
    std::vector<std::string> ourBoxes;
    auto savedMissing = st.ctx.onMissing;
    st.ctx.onMissing = [&](const char* f, int t, const char* n) {
        ourBoxes.push_back(h3::res::MissingResourceText(f, t, n));
    };
    std::mt19937 r(0x43ddfa);
    Counter init, boxes;
    int cases = 0, refused = 0, imageNull = 0, oursNull = 0, faults = 0, shooters = 0;
    for (int it = 0; it < test::Cases(24); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        b.field.specialTerrain = 2;  // cursed ground: initialize skips getNativeTerrain (the row's town is a pointer)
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
        if (!InitializeStack(ours, kType, count, h, side, 0, pos, 0, c)) {
            test::Fail(__FILE__, __LINE__, "InitializeStack(-595) refused");
            continue;
        }
        WriteWorld(s, w);
        uint8_t* e = s.Stack(side, 0);
        std::memset(e + 0x164, 0, 0x2c);
        ref::CallThis<void>(kInitialize, Vp(e), kType, count, Vp(hero ? s.heroes[size_t(side)] : nullptr), side, 0, pos);
        const uint32_t now = U32At(e + 0xfc);  // GameTime::get
        ours = b.stacks[size_t(side)][0];
        InitializeStack(ours, kType, count, h, side, 0, pos, now, c);
        uint8_t buf[kBattleStackSize] = {};
        StackToBytes(ours, buf);
        init.Check(std::memcmp(e, buf, 0x164) == 0, "army::initialize(-595) case " + Str(it));
        shooters += (ours.info.flags & kShooter) != 0;
        st.refErrors.clear();
        const uint32_t fault = throwcatch::CallGuarded([&] { ref::CallThis<void>(kLoadResources, Vp(e)); });
        ++cases;
        faults += fault != 0;
        imageNull += U32At(e + 0x168) == 0;
        const std::vector<std::string> imageBoxes = st.refErrors;
        ReleaseSprite(e);
        b.stacks[size_t(side)][0] = ours;
        b.field.hidden = false;
        scr.refused = 0;
        ourBoxes.clear();
        h3::ui::LoadStackResources(scr, b, {int8_t(side), 0});
        refused += scr.refused > 0;
        oursNull += scr.missileSprites[size_t(side)][0] == nullptr && b.stacks[size_t(side)][0].resources[1] == 0;
        std::string a, o;
        for (const std::string& x : imageBoxes) a += "[" + x + "]";
        for (const std::string& x : ourBoxes) o += "[" + x + "]";
        boxes.Check(imageBoxes.size() == 2 && imageBoxes == ourBoxes,
                    "case " + Str(it) + " message boxes: image " + a + ", ours " + o);
        if (scr.stackSprites[size_t(side)][0]) st.ui.Dispose(scr.stackSprites[size_t(side)][0]);
        scr.stackSprites[size_t(side)][0] = nullptr;
    }
    st.ctx.onMissing = savedMissing;
    *At<uint32_t>(ca::kQuickCombat) = quick;
    Put32(s.Game() + ca::kMapKind, 0);
    std::printf("  type -595 shooter: %d cases (shooter flag %d), army::initialize equal %d, image faulted %d, missile "
                "null image %d / ours %d, message boxes alike %d, ours refused %d\n", cases, shooters,
                init.runs - init.bad, faults, imageNull, oursNull, boxes.runs - boxes.bad, refused);
    CHECK(cases > 0);
    CHECK_EQ(shooters, cases);
    CHECK_EQ(init.bad, 0);
    CHECK_EQ(faults, 0);
    CHECK_EQ(imageNull, cases);
    CHECK_EQ(oursNull, cases);
    CHECK_EQ(boxes.bad, 0);
    CHECK_EQ(refused, 0);
}

// OOR-12: the hero screen's getArmyName (screens::ArmyName, the army slots' rollover texts: a hacked map's or save's
// creature type) against the image's GOG 0x440100 over -3..152: equal strings for 0..149, "" outside 0..150, and for
// 150 (the row past the table: the image's pointer faults when read) ours refuses.
TEST(Diff_OorScreens_HeroScreenArmyName) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    constexpr uint32_t kGetArmyName = 0x440100;  // GOG
    h3::ui::screens::ScreenWorld w;
    w.heroTables = &s.tables;
    int equal = 0, faults = 0;
    for (int32_t type = -3; type <= 152; ++type)
        for (int32_t count : {1, 2}) {
            const uint32_t p = ref::CallFast<uint32_t>(kGetArmyName, type, count);
            w.refused = false;
            const std::string ours = h3::ui::screens::ArmyName(w, type, count);
            if (type == 150) {
                std::string image;
                const uint32_t fault = throwcatch::CallGuarded([&] {
                    image = reinterpret_cast<const char*>(uintptr_t(p));
                });
                faults += fault != 0;
                CHECK(fault != 0);
                CHECK(w.refused);
                continue;
            }
            CHECK(!w.refused);
            const std::string image = p ? reinterpret_cast<const char*>(uintptr_t(p)) : "";
            if (image == ours) ++equal;
            else test::Fail(__FILE__, __LINE__, "getArmyName(" + Str(type) + ", " + Str(count) + "): image '" + image +
                                                    "', ours '" + ours + "'");
        }
    std::printf("  hero screen getArmyName -3..152: equal %d of 310, type 150 faulted %d of 2 (ours refused)\n", equal,
                faults);
    CHECK_EQ(equal, 310);
    CHECK_EQ(faults, 2);
}
