// uitest22 (re/notes/uitest22-battle.md): battle stacks of a creature type outside 0..150 as a hacked army's int16 slot
// brings them. army::initialize GOG 0x43d730 copies akCreatureTypeTraits[type] unchecked (through the pointer at
// 0x6747b0) and army::loadResources GOG 0x43d9f0 copies g_monFrameInfo[type] (through the pointer at 0x67ff24), formats
// the samples' names with the row's prefix and loads the row's DEF. Type -596 is the one row a visible battle takes:
// its row is advmgr.obj's DEF name pointer tables (GOG 0x65f5a8: g_cursorIconNames, g_flagIconNames,
// g_boatFlagIconNames - town "ah00_.def", sample prefix "ah02_.def", DEF "ah03_.def", flags 0x65ff58: a siege weapon,
// immobilized, fire immune), its frame record the Victor library's TIFF IFD template (GOG 0x68d550); its town is a
// pointer, so initialize's getNativeTerrain faults unless the battlefield is cursed ground (m_magicTerrain 2).
// Here: the two static blocks are the file's bytes in the image's memory (no code writes them), ours serves row -596
// and no row around it, and the image's initialize + loadResources (the samples none: the stand's GetSample returns 0,
// the sounds are the host's) against ours (combat::InitializeStack, ui::LoadStackResources) on cursed ground with and
// without a hero; off cursed ground ours refuses (the original faults at GOG 0x43d7d2).
#include <cstdio>
#include <cstring>
#include <random>

#include "difftest/cache_guard.h"
#include "difftest/combat_stand.h"
#include "difftest/ui_stand.h"
#include "h3/game/hero_level.h"
#include "h3/ui/combat/combat_screen.h"
#include "test.h"

using namespace combat_stand;

namespace {
constexpr uint32_t kInitialize = 0x43d730, kLoadResources = 0x43d9f0, kGetSample = 0x55c720;  // GOG
constexpr int32_t kType = -596;

// The stack's bytes ours and the image's must agree on: all but the resource handles (+0x164..+0x18f, the image
// height +0x16c compared), the spell deque (+0x420..+0x44f) and the aura / binding vectors with the record's tail
// (+0x4f4..+0x547, not modelled: the stand's earlier contents).
std::string DiffStackBytes(const uint8_t* e, const BattleStack& s) {
    uint8_t buf[kBattleStackSize] = {};
    StackToBytes(s, buf);
    std::string out;
    const uint32_t ranges[][2] = {{0, 0x164}, {0x16c, 0x170}, {0x190, 0x420}, {0x450, 0x4f4}};
    for (const auto& rg : ranges)
        for (uint32_t k = rg[0]; k < rg[1]; ++k)
            if (e[k] != buf[k]) {
                char tmp[64];
                std::snprintf(tmp, sizeof tmp, "+0x%x %02x/%02x ", k, e[k], buf[k]);
                out += tmp;
                break;
            }
    return out;
}
}  // namespace

TEST(Diff_Uitest22_BattleTypes) {
    uistand::Session ses;
    uistand::Stand& st = ses.st;
    if (!st.Ok()) SKIP("no game data");
    cacheguard::Guard guard(st.cache);
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only (the rows are GOG data)");
    const h3::game::CreatureWindowExeData cw = ref::ExeFor<h3::game::CreatureWindowExeData>();
    const h3::ui::CombatScreenExeData cd = ref::ExeFor<h3::ui::CombatScreenExeData>();

    // The static blocks: the image's memory is the file's (nothing wrote them since the image was loaded and run).
    struct Block {
        const char* name;
        uint32_t va, size;
    };
    for (const Block& k : {Block{"advmgr's DEF name tables", cw.advNameTables, h3::game::kAdvNameTablesSize},
                           Block{"the Victor TIFF IFD template", cd.victorTiffIfd, h3::ui::kVictorTiffIfdSize}}) {
        const uint8_t* file = s.exe.At(k.va, k.size);
        const bool same = file && std::memcmp(reinterpret_cast<const uint8_t*>(uintptr_t(k.va)), file, k.size) == 0;
        std::printf("  %s (%08x, %u bytes): %s\n", k.name, k.va, k.size, same ? "the file's bytes" : "DIFFERS");
        CHECK(same);
    }
    // The rows ours serves: -596 inside advmgr's tables, -595 ending in the 8 unreferenced bytes after them (BT-Q8-1);
    // -597 starts before them, -594 at g_completeDrawFpsFrame (unknown memory).
    CHECK(h3::game::CreatureRowAt(s.tables, kType) != nullptr);
    CHECK(h3::game::CreatureRowAt(s.tables, kType - 1) == nullptr);
    CHECK(h3::game::CreatureRowAt(s.tables, kType + 1) != nullptr);
    CHECK(h3::game::CreatureRowAt(s.tables, kType + 2) == nullptr);
    h3::ui::CombatScreenTables tables;
    CHECK(h3::ui::LoadCombatScreenTables(s.exe, cd, tables));
    CHECK(h3::ui::MonFrameInfoOutside(tables, kType) != nullptr);
    CHECK(h3::ui::MonFrameInfoOutside(tables, kType - 1) == nullptr);
    CHECK(h3::ui::MonFrameInfoOutside(tables, 150) == nullptr);  // the .bss after the table

    const uint32_t quick = *At<uint32_t>(ca::kQuickCombat);
    *At<uint32_t>(ca::kQuickCombat) = 0;  // a visible battle: loadResources runs
    st.Patch(kGetSample, {0x31, 0xc0, 0xc3});  // the samples: none (the host's)
    h3::ui::CombatScreen scr;
    scr.ui = &st.ui;
    scr.data.tables = &tables;
    scr.data.db = &s.db;
    scr.data.heroTables = &s.tables;
    std::mt19937 r(22596);
    Counter init, load;
    int refusedOff = 0, withHero = 0;
    for (int it = 0; it < test::Cases(96); ++it) {
        World w;
        RandomWorld(r, s, w);
        Battle& b = w.b;
        const bool cursed = it % 4 != 3;
        b.field.specialTerrain = cursed ? 2 : int32_t(r() % 2);
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        if (b.stackCount[1] <= 0) continue;
        const bool hero = w.hasHero[1];
        const int32_t count = int32_t(1 + r() % 3000);
        const int32_t pos = b.stacks[1][0].position;
        BattleStack ours = b.stacks[1][0];
        const CombatContext c = s.Context(b.field, mapKind);
        // Ours decides first: off cursed ground the row's town (a pointer) indexes the native terrain table.
        BattleStack probe = ours;
        if (!InitializeStack(probe, kType, count, hero ? &w.heroes[1] : nullptr, 1, 0, pos, 0, c)) {
            CHECK(!cursed);
            ++refusedOff;
            continue;
        }
        WriteWorld(s, w);
        uint8_t* e = s.Stack(1, 0);
        std::memset(e + 0x164, 0, 0x2c);  // the handles (an assignment releases the previous resource)
        ref::CallThis<void>(kInitialize, Vp(e), kType, count, Vp(hero ? s.heroes[1] : nullptr), 1, 0, pos);
        const uint32_t now = U32At(e + 0xfc);  // GameTime::get
        InitializeStack(ours, kType, count, hero ? &w.heroes[1] : nullptr, 1, 0, pos, now, c);
        withHero += hero;
        const std::string d = DiffStackBytes(e, ours);
        init.Check(d.empty(), "army::initialize(-596) case " + Str(it) + (hero ? " with a hero: " : ": ") + d);
        // army::loadResources: g_monFrameInfo[-596], the walk cycle, ah03_.def's wait frame for the image height.
        ref::CallThis<void>(kLoadResources, Vp(e));
        b.stacks[1][0] = ours;
        b.field.hidden = false;
        scr.refused = 0;
        h3::ui::LoadStackResources(scr, b, {1, 0});
        const BattleStack& loaded = b.stacks[1][0];
        const std::string d2 = DiffStackBytes(e, loaded);
        load.Check(scr.refused == 0 && scr.stackSprites[1][0] != nullptr && d2.empty(),
                   "army::loadResources(-596) case " + Str(it) + ": refused " + Str(scr.refused) + " " + d2);
        if (it == 0)
            std::printf("  -596: flags %08x, defense %d, image height %u, walk cycle %d\n", loaded.info.flags,
                        loaded.info.defence, U32At(e + 0x16c), loaded.unk68);
        // The image's sprite goes back to its cache (vftable slot 1: the release), as the battle's end does; the
        // handles then cleared.
        if (const uint32_t sprite = U32At(e + 0x164)) {
            const uint32_t release =
                U32At(reinterpret_cast<const uint8_t*>(uintptr_t(U32At(reinterpret_cast<const uint8_t*>(uintptr_t(sprite)))))
                      + 4);
            ref::CallThis<void>(release, reinterpret_cast<void*>(uintptr_t(sprite)));
        }
        std::memset(e + 0x164, 0, 0x2c);
        if (scr.stackSprites[1][0]) st.ui.Dispose(scr.stackSprites[1][0]);
        scr.stackSprites[1][0] = nullptr;
    }
    *At<uint32_t>(ca::kQuickCombat) = quick;
    Put32(s.Game() + ca::kMapKind, 0);
    std::printf("  uitest22: army::initialize %d (with a hero %d), loadResources %d, refused off cursed ground %d\n",
                init.runs, withHero, load.runs, refusedOff);
    CHECK(init.runs > 0);
    CHECK(refusedOff > 0);
    CHECK_EQ(init.bad, 0);
    CHECK_EQ(load.bad, 0);
}
