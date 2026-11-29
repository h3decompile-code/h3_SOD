// uitest21 (re/notes/uitest21-types.md): battle stacks of creature types outside 0..150, as a hex-edited army brings
// them into a visible battle (combatManager::castSpell's getName "" arms, GOG 0x5a1f15 / 0x5a200b, need such a stack as
// the target of Acid Breath or of a failed spell). A probe of the image only, evidence for the note: army::initialize
// GOG 0x43d730 copies the type's akCreatureTypeTraits row (the exe's data around the table) and, unless the battlefield
// refuses creature spells (m_magicTerrain 2), compares getNativeTerrain(the row's town) - a table read that faults for a
// far row's town; then army::loadResources GOG 0x43d9f0 with the quick combat option off formats the samples' names
// with the row's prefix (sprintf: a prefix pointer outside the image faults, GOG 0x61da42), looks them up, then reads
// the row's DEF sequence 2 (cs_wait), frame 0. The sample look-up faults in this stand at GOG 0x55c24d
// (ResourceManager::GetSoundFile: the stand opens no sound archive), so what follows it is not probed here.
// The types are the rows of the image whose DEF name is in the LODs and has a sequence 2 (-1849 CH11.DEF, -596 ah03_.def,
// -595 abf01w.def), the portal's 555 and the window rows 151 / -2.
#include <cstdio>
#include <cstring>

#include "difftest/cache_guard.h"
#include "difftest/combat_stand.h"
#include "difftest/throw_catch.h"
#include "difftest/ui_stand.h"
#include "test.h"

using namespace combat_stand;

TEST(Diff_Uitest21_BattleTypes) {
    uistand::Session ses;
    uistand::Stand& st = ses.st;
    if (!st.Ok()) SKIP("no game data");
    cacheguard::Guard guard(st.cache);
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only (the rows are GOG data)");
    static const int kTypes[] = {-1849, -596, -595, 555, 151, -2};
    const uint32_t quick = *At<uint32_t>(ca::kQuickCombat);
    *At<uint32_t>(ca::kQuickCombat) = 0;
    int prefixFaults = 0;
    // m_magicTerrain (cm +0x53c0): -1, and 2 (initialize skips getNativeTerrain).
    for (const int32_t magic : {-1, 2})
        for (const int type : kTypes) {
            std::memcpy(s.cm + 0x53c0, &magic, 4);
            uint8_t* e = s.Stack(0, 0);
            std::memset(e, 0, kBattleStackSize);
            uint32_t fault = throwcatch::CallGuarded([&] {
                ref::CallThis<void>(0x43d730, static_cast<void*>(e), type, 5, static_cast<void*>(nullptr), 0, 0, 50);
            });
            const char* where = "initialize";
            if (!fault) {
                where = "loadResources";
                fault = throwcatch::CallGuarded([&] { ref::CallThis<void>(0x43d9f0, static_cast<void*>(e)); });
            }
            const uint32_t at = fault ? throwcatch::g_faultAt : 0;
            std::printf("  magic terrain %d, type %d: %s %s (%08x at %08x)\n", magic, type, where,
                        fault ? "faulted" : "ran", fault, at);
            // Row -1849 (.rdata) names its sample prefix by the pointer 5: the first sample name's sprintf faults.
            if (type == -1849) {
                CHECK(fault != 0 && at == 0x61da42);
                prefixFaults += fault != 0 && at == 0x61da42;
            }
            std::memset(e + 0x164, 0, 0x2c);  // the resource handles (the image's cache keeps the resources)
        }
    *At<uint32_t>(ca::kQuickCombat) = quick;
    std::printf("  uitest21 battle probe: row -1849's prefix faults %d of 2\n", prefixFaults);
}
