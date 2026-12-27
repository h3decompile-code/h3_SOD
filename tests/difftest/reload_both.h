#pragma once
// A saved game loaded back by both sides in the middle of an end-to-end run (GF-IO-05's Diff_E2E_NewMapDays reload,
// AI-20's restart mode of the computer games): the state saved by ours (alike with the image's save: the run compared
// it), then the image's game::load into its game object and ours LoadSaveData into a fresh state, both from the state
// they had; saved and compared again. The week and month globals are not saved: both sides take ours. rand() is not
// saved either: both sides are seeded with `seed` after the load (a process restart seeds it from the clock).
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "difftest/e2e_stand.h"
#include "difftest/h3m_stand.h"
#include "difftest/newmap_stand.h"
#include "difftest/save_stand.h"
#include "h3/play/game_state.h"

namespace e2etest {

namespace reload {
constexpr ref::Addr kGameLoad = {0x4bca60, 0x4bcb60};   // thiscall game::load(TAbstractFile*) -> int
constexpr ref::Addr kViewPlayer = {0x6977dc, 0x6967fc};  // i32
constexpr ref::Addr kWeekType = {0x6977a0, 0x6967c0}, kWeekCreature = {0x69844c, 0x69746c};
constexpr ref::Addr kMonthType = {0x698884, 0x6978a4}, kMonthCreature = {0x697798, 0x6967b8};
}  // namespace reload

// The week and month globals are not saved: both sides start from ours.
inline void PutWeekGlobals(const h3::map::NewMapGame& g) {
    *h3mtest::At<int32_t>(reload::kWeekType) = g.weekType;
    *h3mtest::At<int32_t>(reload::kWeekCreature) = g.weekCreature;
    *h3mtest::At<int32_t>(reload::kMonthType) = g.monthType;
    *h3mtest::At<int32_t>(reload::kMonthCreature) = g.monthCreature;
}

// On success `st` is the reloaded state. "" or the difference; `skip` set when the step does not apply (our save of
// the state fails, or our load is not reproduced, or both loads fail).
inline std::string ReloadBoth(nmtest::Stand& s, uint8_t* g, h3::play::GameState& st, uint32_t seed, std::string& skip) {
    using h3mtest::At;
    savetest::Recording rec;
    savetest::OurFile out(rec);
    if (h3::play::SaveFromState(st, out) != 0) {
        skip = "reload: our save failed";
        return {};
    }
    const std::vector<uint8_t> plain = rec.data;
    const bool forcedBinkLow =
        *reinterpret_cast<const int32_t*>(h3mtest::Ptr(h3mtest::At<const uint8_t>(ref::addr::kModePtr))) == 2;
    h3::save::SaveGameState before;
    savetest::ReadImageGame(g, before);
    h3::play::GameState back;
    if (!h3::play::FromSaveState(before, nullptr, back)) {
        skip = "reload: the state before does not convert";
        return {};
    }
    AdoptUnsaved(g, back.game);
    // The template DEFs the game holds now: the load releases them after loading the save's (as loadMapObjects
    // disposes of the old sprites), so the cache's reference counts stay the image's.
    back.game.map.map.objects.templateDefs = st.game.map.map.objects.templateDefs;
    h3::save::LoadContext lc;
    for (size_t p = 0; p < 8; ++p) lc.previousHuman[p] = g[0x20ad0 + 0x168 * p + 0xe2];
    lc.g69959c = 0;
    lc.viewPlayer = *At<int32_t>(reload::kViewPlayer);
    lc.objectTypes = &s.db.objectTypes;
    lc.forcedBinkLow = forcedBinkLow;
    lc.tables = &s.tables;
    lc.rus = !nmtest::Eng();
    h3::play::MapResources mr;
    mr.library = &s.ls->library;
    mr.sprites = &s.st.rc;
    const int ours = h3::play::LoadSaveData(plain.data(), plain.size(), back, lc, mr);
    if (ours == h3::save::kNotReproduced) {
        skip = "reload: our load not reproduced (" + lc.error + ")";
        return {};
    }
    // A load that got to the sprites released the old DEFs: the game holds the new ones from here on, whatever follows.
    if (ours == 0) st.game.map.map.objects.templateDefs = back.game.map.map.objects.templateDefs;
    // loadGame (above game::load) empties m_monsterIdentifiers (game+0x4e7bc, 8-byte records) before the load, as our
    // loadGame does (src/app/new_game.cpp): the image's vector emptied here (end = begin), ours is (no such list in a
    // save). NewfullMap::load leaves the random dwellings' list (+0xC0) as newMap left it: ours keeps its own.
    std::memcpy(g + 0x4e7bc + 8, g + 0x4e7bc + 4, 4);
    back.game.map.map.objects.randomDwellings = st.game.map.map.objects.randomDwellings;
    h3::map::MemoryMapFile mf(plain);
    const int image = ref::CallThis<int>(reload::kGameLoad, static_cast<void*>(g), static_cast<h3::map::MapFile*>(&mf));
    if (image != ours) return "reload: load results " + std::to_string(image) + " / " + std::to_string(ours);
    if (image != 0) {
        skip = "reload: failed on both sides";
        return {};
    }
    {  // as Diff_E2E_SaveDays: game::load's new stack bits in the heroes' and boats' position words
        h3::save::SaveGameState img;
        savetest::ReadImageGame(g, img);
        AdoptHeroBits(img, back);
        back.rest.extras.boatPositionBits = img.extras.boatPositionBits;
        AdoptLoadGarbage(g, back.game);
    }
    const SaveDiff d = CompareSaves(g, back);
    if (!d.bytes.empty()) return "reload: " + (d.field.empty() ? std::string("?") : d.field) + " [" + d.bytes + "]";
    // Kept by the process, not by the save: game::load leaves them, and so does the application's load (AI-20,
    // re/notes/ai-20.md): the town name pools (game.cpp's static g_randomTownNames) and g_puzzlePiecesRemoved.
    back.game.townNamePools = st.game.townNamePools;
    back.game.visits.puzzleRemoved = st.game.visits.puzzleRemoved;
    PutWeekGlobals(back.game);
    ref::CallCdecl<void>(h3mtest::o::kSrand, seed);
    back.game.rng.Seed(seed);
    st = std::move(back);
    return {};
}

}  // namespace e2etest
