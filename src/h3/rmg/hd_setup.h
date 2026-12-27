#pragma once
// What HD Mod changes in the random map generator.
//
// HdMapSetup: the scenario window's part (HD.UI.Ext.ScenarioMgr and HD.Misc.RenameRandMap, module HD.TE): the kind of
// roads, the teams and the title come from outside. The window fills it (ui/menu/hd_random_map.h).
//
// Options::Hd::randomMapRules, HD+'s part: the seed (HdPlusMapSeed), the creatures' town of a neutral zone
// (Zone::ChooseCreatureTownType) and the seed hidden in the description (Generator::WriteMapHeader).
#include <array>
#include <cstdint>
#include <ctime>
#include <optional>
#include <string>

#include "h3/core/random.h"
#include "h3/game/game_ids.h"

namespace h3::rmg {

inline constexpr int kRoadKinds = 3;  // dirt, gravel, cobblestone

struct HdMapSetup {
    static constexpr int32_t kOriginalRoads = -1, kNoRoads = 0;
    // createRoads' HiHook on its rand() 0x54878b (HD_SOD 0x010c4400): dirt 1, gravel 2, cobblestone 3; kNoRoads: every
    // kind unticked, the roads are laid out and stay invisible; kOriginalRoads: the generator's own draw.
    int32_t roadType = kOriginalRoads;
    // writeMapHeader's LoHook 0x54a8b3 (0x010b1720): the header says 8 teams and these; assignTeams does not run.
    std::optional<std::array<int8_t, game::kPlayerCount>> teams;
    // HD.File.RMG: the folder of the template whose rmg.txt the host reads; empty: the game's own.
    std::string templateName;
    // The header's title (0x54a24d, 0x54a25d); empty: "Random Map".
    std::string title;
};

// Which kinds of roads are ticked in the window: dirt, gravel, cobblestone.
using RoadTicks = std::array<bool, kRoadKinds>;
// 0x010ba2b0, at every Begin: one rand() of the game's stream, whatever is ticked, gives HdMapSetup::roadType.
int32_t DrawRoadType(const RoadTicks& ticks, Random& rng);

// 0x010991c0, in place of time() in the generator's constructor (0x536630): from the low bits, the year since 2017, a
// random pair of bits, and the second of the year with a random twist. `own` is HD+'s stream, seeded with `ticks`
// (timeGetTime) first. The generator's srand takes the result.
int32_t HdPlusMapSeed(const std::tm& utc, uint32_t ticks, Random& own);

}  // namespace h3::rmg
