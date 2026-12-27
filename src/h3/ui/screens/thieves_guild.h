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
    Whose OriginalPlace(int& x, int& y) const override;  // a recording's places (window.h)
    void PlaceHere(int& x, int& y) const override;
    void SetupThievesGuild(int thievesGuilds);

    std::array<int, game::kPlayerCount> owners{};  // +0x60
    std::unique_ptr<ResourceDisplay> bank;  // +0x80
    std::array<int, game::kPlayerCount> heroOf{};  // g_heroWidgetMap
    std::array<int, game::kPlayerCount> creatureSlot{};  // g_creatureWidgetMap1
    // g_creatureArmies: types, then counts
    std::array<std::array<int32_t, 2 * game::kArmySlotCount>, game::kPlayerCount> creatureArmy{};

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
bool CategoryStats(const ScreenWorld& world, int category, std::array<int32_t, game::kPlayerCount>& value,
                   std::array<int8_t, game::kPlayerCount>& index);
// One player's value of getCategoryStats for category 0..8 (any index: m_players[i] unchecked, players outside 0..7
// read from the overlaid record; their m_playerDisabled byte is the game's): -1 for a disabled player. nullopt: not
// reproduced (a byte not held, a hero or town id the original turns into NULL or reads past the arrays).
std::optional<int32_t> PlayerCategoryStat(const ScreenWorld& world, int category, int player);
void SortStats(const ScreenWorld& world, std::array<int32_t, game::kPlayerCount>& value,
               std::array<int8_t, game::kPlayerCount>& index);

// The tavern's thieves' guild: the window (numGuilds -1: the local player's guilds) run modally and deleted.
void RunThievesGuild(ScreenWorld& world, int numGuilds);

// The ids and codes thieves_guild.cpp uses (its anonymous namespace pulls them in; the .cpp's line numbers are recorded
// by its refusals, so they live here).
namespace thieves_guild_ids {
constexpr int kTavern = content::Raw(content::BuildingId::Tavern), kCastle = content::Raw(content::TownType::Castle),
              kBrotherhood = content::Raw(content::BuildingId::CastleBrotherhoodOfTheSword);
constexpr int kWood = content::Raw(content::Resource::Wood), kMercury = content::Raw(content::Resource::Mercury),
              kOre = content::Raw(content::Resource::Ore), kSulfur = content::Raw(content::Resource::Sulfur),
              kCrystal = content::Raw(content::Resource::Crystal), kGems = content::Raw(content::Resource::Gems),
              kGold = content::Raw(content::Resource::Gold);
// CategoryStats' categories (the guild's rows).
enum : int {
    kCatTowns = 0, kCatHeroes = 1, kCatGold = 2, kCatWoodOre = 3, kCatRareResources = 4, kCatObelisks = 5,
    kCatArtifacts = 6, kCatStrength = 7, kCatIncome = 8
};
}  // namespace thieves_guild_ids

}  // namespace h3::ui::screens
