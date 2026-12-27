#pragma once
// A computer hero's visit to a town (philAI's aiEnterTown and what it buys). Reference is the original English GOG
// exe (ENG HD addresses in parentheses; RUS not checked); ported from homm3-decomp's source (src/philai.cpp,
// ai_player.cpp, armygrp.cpp, victorylossconditions.cpp), checked against the instructions and the diff test
// Diff_AiEnterTown (tests/difftest/diff_ai_enter_town.cpp):
//  - aiEnterTown 0x5253d0 (0x5258b0) with the inlined upgradeCreatures and buySpecialBuilding, town::isLegalBuilding,
//    hero::removeArtifact(id) 0x4e2dd0, VictoryConditionStruct::checkForGrailBuildingWin 0x5f1ef0 (0x5f2290), the
//    spellbook (hero::giveArtifact 0x4e3070), town::giveSpells, town::applySpecialBuildingEffect (h3/adv/town_buy.h);
//  - considerGarrisoning 0x525200 (0x5256e0) with the inlined shouldGarrisonTown and getBestHero, the creature
//    swapper's doSwap, armyGroup::mergeArmies 0x44b820 and armyGroup::initialize;
//  - type_AI_player::buyCreatures 0x42ba60 (the inlined doSwap, the purchaser's set and doPurchase) and buyMageGuild
//    0x42beb0;
//  - buyArtifacts(hero, town) 0x5259e0 (0x525ec0), buyArtifacts(hero, list, markets) 0x524400 with
//    getArtifactPurchasePrice 0x524550 and the inlined getArtifactPurchaseValue; buySiegeEngine 0x525ca0 (0x526180);
//    aiVisitUniversity 0x524ed0 (0x5253b0) with valueOfUniversity 0x525bf0 and type_university::initializeMagicSkills.
// advManager::demobilizeCurrHero is a callback (the hero context of the adventure screen).
#include <array>
#include <cstdint>
#include <functional>
#include <optional>

#include "h3/adv/ai_creatures.h"
#include "h3/adv/ai_equip.h"
#include "h3/adv/ai_player.h"
#include "h3/adv/town_buy.h"

namespace h3::adv {

// What a town visit reads besides the game.
struct TownVisitWorld {
    map::NewMapGame* game = nullptr;
    TownBuyContext* buy = nullptr;            // buildings (own: tables, constants, local player, checkEndGame)
    EquipWorld equip;                         // the artifact valuations, hero::equipArtifact
    const AiCreatureWorld* creatures = nullptr;  // the swapper and the purchaser
    std::array<AiPlayerState, 8>* ai = nullptr;  // g_aiPlayers: buyMageGuild's supply and demand
    const game::HeroLevelWorld* level = nullptr;  // wantsSkill and getSkillValue (the university)
    // g_blacksmithArtifacts 0x6aa9f8 (ENG 0x6aaa60): the blacksmith's war machine by town type (type_artifact records
    // the CRT initializer 0x5c2e20 constructs: the ballista 4, first aid tent 6, ammo cart 5).
    std::array<int32_t, 9> blacksmithArtifacts{4, 6, 5, 5, 6, 4, 5, 6, 4};
    // oor-close-hero: a hacked save's town type outside 0..8. aiEnterTown reads g_blacksmithArtifacts[type] unchecked
    // with the type sign-extended (GOG 0x5258fa movsx, 0x525900): types 9..127 read the .bss globals after the table
    // (from 0x6aaa40: g_mapTavern, g_currentTownIndex, the market windows' state, the view-world state, palettes,
    // DirectDraw pointers...), types 128..255 (-128..-1) the globals before it. The port models none of those UI
    // globals: this gives the dword the exe holds at 0x6aa9f8 + 8 * type (type = int8_t of the town's byte), nullopt or
    // unset = unknown memory (refused).
    std::function<std::optional<int32_t>(int32_t type)> blacksmithPastTable;
    int32_t currentPlayer = 0;                // g_currentPlayer (whose resources the purchases spend)
    // advManager::demobilizeCurrHero(0, 0). 0 or kNotReproduced; unset: kNotReproduced when called.
    std::function<int()> demobilize;
    // The valuation worlds keep copies of the towns and resources: called after a purchase.
    std::function<void()> playersChanged;
    // hero::giveArtifact's assembly question to the local player (the combination's artifact; true: accepted). Unset:
    // a completed combination of the local player's hero is not reproduced.
    std::function<bool(int32_t combinationArtifact)> askAssembly;
    // giveArtifact's checkForArtifactWin (OwnedArtifactContext::checkArtifactWin).
    std::function<int()> checkArtifactWin;
    const char* failedStep = nullptr;         // the first refusal (diagnostics)
};

// buySpecialBuilding's experience test (aiEnterTown, GOG 0x52575c..0x525894): the cost converted to float (FSTP
// float) below the x87 product of the experience (Dungeon 1000.0f, Stronghold / Fortress float(the level's experience
// increment)) and the hero's value of experience. The product is kept unrounded (53-bit precision control: a product
// of two floats is exact in a double), so a cost the float product rounds onto is still bought.
bool ExperienceWorthCost(int32_t cost, float experience, float ratio);

// armyGroup::mergeArmies(source): while some source stack gains (AI value · count, less the weakest own stack's value
// when it cannot join), the best joins (add, the source slot dismissed) or swaps places with the weakest stack.
// false: a creature past the table.
bool MergeArmies(int32_t types[7], int32_t counts[7], int32_t sourceTypes[7], int32_t sourceCounts[7],
                 const combat::CombatContext& c);

// getArtifactPurchasePrice GOG 0x524550 (artifact, markets, &resource): the gold price (cost /
// g_artifactPurchaseEfficency[markets], as floats), or a cheaper (by the current player's AI resource values) resource
// the current player has enough of at twice the gold price over its market value. nullopt: an artifact past the table,
// markets outside 0..10.
std::optional<int32_t> ArtifactPurchasePrice(const TownVisitWorld& w, int32_t artifact, int32_t markets,
                                             int32_t& resource);

// aiEnterTown(hero, town): the Grail into the town (building 26, a legal one not built yet; the grail-building
// victory), considerGarrisoning, buyCreatures and buyMageGuild in an own town while the hero can move, the spellbook
// (500 gold of the hero's owner, a mage guild included), giveSpells, then upgradeCreatures, buySpecialBuilding,
// buyArtifacts, the artifact swaps with the garrison hero and buySiegeEngine (above the easiest difficulty), Conflux's
// university, demobilizeCurrHero(0, 0), the special building effects on the garrison and the visiting hero. 0 or
// kNotReproduced (the game is then partly changed).
int AiEnterTown(TownVisitWorld& w, int32_t hero, int32_t town);

// One of aiEnterTown's steps on its own (the original's functions): considerGarrisoning(hero, town),
// g_aiPlayers[hero owner].buyCreatures(hero, town) / buyMageGuild(hero, town), buyArtifacts(hero, town). 0 or
// kNotReproduced.
// aiVisitUniversity(hero, university) 0x524ed0 (0x5253b0) for a university of the map: while g_currentPlayer has
// 2000 gold and the hero fewer than 8 skills, the best wanted skill of the four its class may learn (getSkillValue,
// the later of equal values) for 2000 gold. 0 or kNotReproduced.
int AiVisitUniversity(TownVisitWorld& w, int32_t hero, const std::array<int32_t, 4>& skills);

// aiVisitBlackMarket(hero, market) 0x5243f0 (0x5248d0): buyArtifacts(hero, the market's artifacts, 5 marketplaces);
// the bought ones become −1. 0 or kNotReproduced.
int AiVisitBlackMarket(TownVisitWorld& w, int32_t hero, int32_t artifacts[7]);

// aiPurchaseCreatures(hero, dwelling) 0x527b00 (0x527fe0): the dwelling's creatures (level 0: free) bought into the
// hero's army with g_currentPlayer's resources (doPurchase, trades allowed); the numbers left written back. 0 or
// kNotReproduced.
int AiPurchaseCreatures(TownVisitWorld& w, int32_t hero, map::Dwelling& d);

// aiRecruitRefugees(hero, type, &number) 0x527e10 (0x5282f0): the refugee camp's creatures bought likewise. 0 or
// kNotReproduced.
int AiRecruitRefugees(TownVisitWorld& w, int32_t hero, int32_t type, int16_t& number);

// aiJoinDecision(hero, type, amount) 0x52bc60 (0x52c140): creatures offered free (a Pandora's box, monsters that
// join) taken into the hero's army as worth it (doPurchase with getMorale(0, 0, 0), no trades). 0 or kNotReproduced.
int AiJoinDecision(TownVisitWorld& w, int32_t hero, int32_t type, int16_t amount);

// aiEnterGarrison(hero, garrison) 0x524370 (0x524850): the hero's owner's garrison with removable troops (not in a
// campaign before campaign 7: campaignBefore7) swaps creatures with the hero (doSwap). 0 or kNotReproduced.
int AiEnterGarrison(TownVisitWorld& w, int32_t hero, map::Garrison& garrison, bool campaignBefore7);

enum class TownVisitPart { ConsiderGarrisoning, BuyCreatures, BuyMageGuild, BuyArtifacts };
int AiTownVisitPart(TownVisitWorld& w, TownVisitPart part, int32_t hero, int32_t town);

}  // namespace h3::adv
