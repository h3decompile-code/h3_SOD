#pragma once
// The thieves' guild window (homm3-decomp townmgr.cpp; GOG addresses): TThievesGuildWindow's constructor 0x5c8190,
// destructor 0x5c9690, setRolloverText 0x5c9710, windowHandler 0x5c9930, setupThievesGuild 0x5dda10, with
// getCategoryStats 0x5dee70, sortStats 0x5df160, game::getNumThievesGuilds 0x4cce30, getNumObelisks 0x4baba0 and
// aiApproximateStrength 0x427650 / 0x427690 (armyGroup::getAIValue times hero::getCombatValueModifier).
// The guild's columns (g_heroWidgetMap 0x6aa9b8, g_creatureWidgetMap1 0x6aa634, g_creatureArmies 0x6aa660) are
// statics of the original; only the ones the current window wrote are read (their widgets exist only then), so the
// port keeps them in the window. Not modelled: ResourceManager::del_Spr_from_Cache.
#include <array>
#include <memory>
#include <optional>

#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

class ThievesGuildWindow : public AdvPopup {
public:
    enum : int {
        kRankA0 = 1, kRankB0 = 10, kRankC0 = 20, kRankD0 = 30, kStatusBorder = 40, kStatusText = 41, kHero0 = 0x2ee,
        kCreature0 = 0x352, kStrip0 = 700, kHeading0 = 800, kFlag0 = 900, kExit = 0x7800
    };
    ThievesGuildWindow(ScreenWorld& world, int numGuilds);
    int WindowHandler(Message& msg) override;
    void SetupThievesGuild(int thievesGuilds);

    std::array<int, 8> owners{};       // +0x60
    std::unique_ptr<ResourceDisplay> bank;  // +0x80
    std::array<int, 8> heroOf{};       // g_heroWidgetMap
    std::array<int, 8> creatureSlot{};  // g_creatureWidgetMap1
    std::array<std::array<int32_t, 14>, 8> creatureArmy{};  // g_creatureArmies: types, then counts

private:
    void SetRolloverText(int codeY);
};

// aiApproximateStrength 0x427650 (hero): the army's AI value times hero::getCombatValueModifier, truncated.
int32_t AiApproximateStrength(const ScreenWorld& world, const game::HeroState& h);
// game::getNumThievesGuilds GOG 0x4cce30 (player): the player's towns with a tavern built (not included), or a Castle
// with its Brotherhood of the Sword (22) built.
int NumThievesGuilds(const ScreenWorld& world, int player);

// getCategoryStats GOG 0x5dee70 (category, value, index): for the first playerCount players their index and the
// category's value (-1 for a dead player): 0 towns owned, 1 heroes, 2 gold, 3 wood + ore, 4 the rare resources, 5
// obelisks visited, 6 the heroes' artifacts (backpack and body, war machines counted), 7 the heroes'
// aiApproximateStrength plus the guarded towns' garrisons (town::hasGarrison), 8 computeDailyGold(p, 1). nullopt: what
// ComputeDailyGold refuses. sortStats: descending, by swaps (the first of equal values keeps its place).
bool CategoryStats(const ScreenWorld& world, int category, std::array<int32_t, 8>& value, std::array<int8_t, 8>& index);
void SortStats(const ScreenWorld& world, std::array<int32_t, 8>& value, std::array<int8_t, 8>& index);

// The tavern's thieves' guild: the window (numGuilds -1: the local player's guilds) run modally and deleted.
void RunThievesGuild(ScreenWorld& world, int numGuilds);

}  // namespace h3::ui::screens
