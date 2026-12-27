#pragma once
// Buying a town building during play. Reference is the original English GOG exe (ENG HD addresses in parentheses;
// RUS not checked); ported from homm3-decomp's source (src/town.cpp, castle.cpp, victorylossconditions.cpp), checked
// against the instructions and Diff_AiGarrisonPurchase:
//  - town::buyBuilding 0x5bf3c0 (0x5bf7c0) with tradePlayerResources 0x526d20 (0x527200) for a computer owner;
//  - town::buildBuilding 0x5bede0 (0x5bf1e0) with the inlined updateFullBuildingMask and setSpellsAvailable, town::
//    giveSpells (h3/map/newmap_heroes.h), VictoryConditionStruct::checkForUpgradedTown 0x5f1d40 (0x5f20e0);
//  - town::applySpecialBuildingEffect 0x5bd8e0 (0x5bdce0) with hero::getPrimarySkill 0x5bde40 (0x5be240);
//  - canBuy 0x461130 (0x460d10).
// The dialogs of a local human player (normalDialog) are not modelled: they change nothing.
#include <array>
#include <cstdint>
#include <functional>

#include "h3/adv/ownership.h"
#include "h3/combat/auto_combat.h"
#include "h3/combat/battle_end.h"
#include "h3/game/game_ids.h"
#include "h3/game/hero_level.h"
#include "h3/game/town_build.h"
#include "h3/map/h3m_random.h"
#include "h3/map/newmap.h"

namespace h3::adv {

// What buying and building read besides the game.
struct TownBuyContext {
    OwnershipContext* own = nullptr;  // tables, townConstants, localPlayer, activePlayer, replaying, checkEndGame
    const game::BuildingCosts* costs = nullptr;
    const combat::CombatContext* combat = nullptr;  // getExperienceBonusFactor (Dungeon's academy)
    game::HeroLevelWorld* level = nullptr;          // giveExperience and checkLevel (Dungeon's academy)
    int32_t stablesBonus = 0;                       // [0x698a94] (ENG 0x698ae4): movement.txt's stables bonus
    // game::convertObject = RefreshMapItemAppearance (h3/map/h3m_random.h) of a town with a new fort or capitol
    // (PlayObjectsContext); unset: kNotReproduced when needed.
    const map::RandomObjectsContext* objects = nullptr;
    // A stand-in for that conversion where the stand has no map objects (the town screen stand): called instead of
    // RefreshMapItemAppearance with the town's number; 0 or kNotReproduced. Unset: the objects above.
    std::function<int(int32_t town)> convertObject;
    // tradePlayerResources(owner, cost, 1): type_AI_player::tradeResources GOG 0x42a470 of a computer owner
    // (h3/adv/ai_player.h).
    // 0 or kNotReproduced; unset: kNotReproduced when called.
    std::function<int(int32_t owner, const int32_t cost[game::kResourceCount])> tradeResources;
    // town::applySpecialBuildingEffect's messages: called where the original tests game::isLocalHuman(owner) (the
    // town's owner for the mana vortex, the hero's for the rest) and shows normalDialog(genrltxt[text], 1, -1, -1,
    // pictureType, pictureExtra, ...). The callee decides whether the owner is the local human. Unset: no message
    // (the hidden game).
    std::function<void(int32_t owner, int32_t text, int32_t pictureType, int32_t pictureExtra)> effectMessage;
};

// canBuy(town, b): the building's cost against the resources of the LOCAL player (g_netLocalGamePos), not the town's
// owner. nullopt: the cost past the tables, a local player outside 0..7.
std::optional<bool> CanBuy(const game::TownState& t, int32_t b, int32_t localPlayer, const map::NewMapGame& g,
                           const TownBuyContext& c);

// town::applySpecialBuildingEffect(hero): Dungeon's mana vortex (21, while full: the hero's mana up to twice its
// maximum, the vortex emptied), Castle's stables (21: hero flag 2, movement and maximum + the stables bonus), and the
// once-per-hero buildings 23 (Tower +1 knowledge, Inferno +1 power, Dungeon the experience 1000 · the hero's bonus
// factor with level-ups, Stronghold +1 attack) and Fortress' 17 (+1 defence), each marked in the hero's visited towns
// (+0x121, by the town's number as a signed byte). 0 or kNotReproduced: a town number past 47 (bitset::test throws),
// the refusals of giveExperience (a local human's level-up window) and getMaxMana.
int ApplySpecialBuildingEffect(map::NewMapGame& g, game::TownState& t, game::HeroState& h, TownBuyContext& c);
// Whether town::applySpecialBuildingEffect reads its hero for this town: one of its tests above passes up to the hero's
// fields. doTownGate hands it getHero(m_visitingHeroId), NULL for -1 (a visitor the teleport did not place): the
// original faults exactly when this is true and does nothing otherwise.
bool SpecialBuildingEffectReadsHero(const game::TownState& t);

// town::buildBuilding(b, setBuiltFlag, applySpecialEffect) on g.towns[town]: createBuilding; builtThisTurn 1 (difficulty
// 2+ or a town of a human ally) or 2 unless b is 20; the built-and-included mask; a mage guild level b + 1 for b 0..4
// with the spells offered (also for the Tower's library 22); giveSpells; a new fort (7..9) or capitol (13) converts the
// map object (game::convertObject 0x4c9990 (0x4c9650): RefreshMapItemAppearance of the town's cell, c.objects); the
// upgraded-town victory (checkEndGame); the Tower's
// lookout (21: visibility 20) and grail (26: the whole map, every level); the garrison's and the visitor's special
// building effects. 0 or kNotReproduced (the state is then partly changed).
int BuildBuilding(map::NewMapGame& g, int32_t town, int32_t b, bool setBuiltFlag, bool applySpecialEffect,
                  TownBuyContext& c);

// town::buyBuilding(b): an owned town that canBuild it; a computer owner first trades for its cost
// (c.tradeResources) and gives up if the town has built this turn; then the owner's resources must cover the cost,
// which is paid, and buildBuilding(b, true, true). bought: the result. 0 or kNotReproduced (CanBuild's, BuildCost's,
// the trade's and BuildBuilding's refusals).
int BuyBuilding(map::NewMapGame& g, int32_t town, int32_t b, TownBuyContext& c, bool& bought);

}  // namespace h3::adv
