#pragma once
// The adventure AI's value of the object at a map cell for a hero: aiValueOfEvent. Reference is the original English
// GOG exe (ENG HD addresses in parentheses where they differ; RUS not checked); ported from homm3-decomp's source
// (src/philai.cpp), confirmed by the asm and Diff_AiValueOfEvent:
//  - aiValueOfEvent(hero, point, &moveCost) 0x528040 (ENG 0x528520) and its two-argument form 0x52bd10 (ENG 0x52c1f0),
//    the object-type dispatch with the helpers it keeps as calls: hero::moraleIncreaseValue 0x527cf0,
//    hero::luckIncreaseValue 0x527d80, netValueOfArtifact 0x529810, valueOfCustomItem 0x529890, valueOfLearning
//    0x5298d0, valueOfBank 0x529920, valueOfGenerator 0x529a30, valueOfEnemyTown 0x529cb0, valueOfMagicSchool 0x529f90,
//    valueOfMine 0x52a010, valueOfMonsters 0x52a140, valueOfMoveSource 0x52a1e0, valueOfObelisk 0x52a2b0,
//    valueOfPowerSchool 0x52a380, valueOfPrison 0x52a3a0, valueOfPyramid 0x52a410, getValueOfWell 0x52a510,
//    valueOfRallyFlag 0x52a5f0, valueOfRefugeeCamp 0x52a700, valueOfRecruiting 0x52a710, valueOfResource 0x52a7c0,
//    valueOfSeaChest 0x52a870, valueOfScroll 0x52a8c0, valueOfSirens 0x52a960, valueOfStables 0x52aac0, valueOfTown
//    0x52ab80, valueOfReinforcing 0x52b090, valueOfTownVisitBonuses 0x52b1e0, valueOfTreasure 0x52b4e0, valueOfTree
//    0x52b5a0, valueOfWagon 0x52b710, valueOfWarSchool 0x52b790, getValueOfSpring 0x52b810, valueOfWitchHut 0x52b900,
//    getArtifactPurchaseValue 0x529750, valueOfWarFactory 0x5297d0;
//  - the hero and game helpers: hero::getExperienceIncrement 0x4da420, hero::getNumberInBackpack 0x4d90c0,
//    hero::isWieldingArtifact 0x4d91f0, hero::getPlayer 0x4e56b0, armyGroup::hasAllUndead 0x44ab20, canJoin 0x44ac50,
//    getAIValue 0x44ac80, hasCreatures 0x4496a0, getNumArmies 0x44acc0, playerData::hasGivenArtifact 0x4bacb0,
//    ExtraInfoUnion::playerKnowsCell 0x529690, game::onSameTeam 0x5296d0, game::getTownId 0x4bb870,
//    game::getGeneratorId 0x4bb900, advManager::getCell 0x412bd0 with type_point::isValid 0x4b1330.
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "h3/adv/ai_artifact.h"
#include "h3/adv/ai_value.h"
#include "h3/adv/new_week.h"
#include "h3/adv/visit_state.h"
#include "h3/combat/auto_combat.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_state.h"
#include "h3/game/town_state.h"
#include "h3/map/h3m_header.h"
#include "h3/map/h3m_map.h"
#include "h3/map/h3m_objects.h"
#include "h3/map/h3m_randomize.h"

namespace h3::adv {

// The game state aiValueOfEvent reads.
struct AiEventWorld {
    const map::MapBody* body = nullptr;          // NewfullMap +0xD0..+0xD8
    const map::MapObjects* objects = nullptr;    // treasures, black boxes, garrisons, mines, dwellings, seer huts
    const map::ObjectLists* lists = nullptr;     // black markets, universities, creature banks
    const map::MapHeader* header = nullptr;      // game +0x1f86c: the victory (+0x30) and loss (+0x7c) conditions
    int32_t mapWidth = 0, mapHeight = 0;         // globals 0x6783c8, 0x6783cc (type_point::isValid)
    std::vector<game::HeroState>* heroes = nullptr;          // game +0x21620 (156)
    const std::vector<game::TownState>* towns = nullptr;     // game +0x21614
    struct Player {                              // playerData (game +0x20ad0 + p·0x168)
        int8_t heroCount = 0;                    // +0x01
        std::array<int32_t, 8> heroes{-1, -1, -1, -1, -1, -1, -1, -1};  // +0x08
        uint32_t puzzleGuess = 0;                // +0x39: type_point
        int8_t townCount = 0;                    // +0x3e
        std::array<int8_t, 48> towns{};          // +0x40
        std::array<int32_t, 7> resources{};      // +0x9c
        uint32_t gardenFlags = 0;                // +0xb8: mystical gardens visited
        uint32_t springFlags = 0;                // +0xbc
        uint32_t deadGuyFlags = 0;               // +0xc0
        uint32_t leanToFlags = 0;                // +0xc4
        std::array<double, 7> resourceValue{};   // +0x128: AI::m_resourceValue
        int32_t averageResourceValue = 0;        // +0x160
        float turnValueOfAvgArtifact = 0;        // +0x164
    };
    std::array<Player, 8> players{};
    std::array<int32_t, 8> magusHutValue{};      // g_aiPlayers 0x692950 (ENG 0x6929a0) +0x04, 0x98 each
    std::array<int8_t, 8> teams{};               // game +0x1f879
    std::array<uint8_t, 8> keymasters{};         // game +0x4e364: per keymaster colour, the players that visited
    const VisitState* visits = nullptr;          // what a keymaster colour past 7 reads (KeymasterByte); null: refused
    std::array<int8_t, 48> obeliskVisits{};      // game +0x4e3e9: per obelisk, the players that visited
    int8_t obeliskCount = 0;                     // game +0x4e3e8
    uint8_t grailPresent = 0;                    // game +0x1f696
    int16_t grailX = 0, grailY = 0;              // game +0x1f690, +0x1f692
    uint8_t grailZ = 0;                          // game +0x1f694
    uint16_t day = 1;                            // game +0x1f63e: the day of the week
    GameDate date;                               // game +0x1f63e: day, week, month (the seer huts' quest deadlines)
    const std::vector<QuestState>* questStates = nullptr;  // the quests' run-time fields (parallel to objects->quests)
    const std::vector<game::CreatureInfo>* creatureInfos = nullptr;  // the quests' creature payments (AI values)
    int32_t stablesBonus = 0;                    // [0x698a94] (ENG 0x698ae4): movement.txt's stables bonus
    int8_t difficulty = 0;                       // game +0x1f6d8
    int32_t mapKind = 2;                         // game +0x1f698
    uint8_t inCampaign = 0;                      // u8 0x69774c (ENG 0x69779c)
    int32_t bigCampaignIndex = 0;                // game +0x1f45c
    int32_t localPlayer = 0;                     // g_netLocalGamePos 0x69cca8 (ENG 0x69ccf4)
    int32_t currentPlayer = 0;                   // g_currentPlayer 0x69ccb0 (ENG 0x69ccfc) points at players[currentPlayer]
    uint8_t playerBit = 0;                       // u8 0x69ccc4 (ENG 0x69cd10)
    // The valuations the dispatch calls: aiGetValueOfArtifact and aiGetSpellValue (with their combat context and the
    // towns' luck and morale), aiValueOfCombat, the experience table.
    AiArtifactWorld* artifacts = nullptr;
    const combat::AiCombatWorld* combat = nullptr;
    const game::HeroLevelConstants* levels = nullptr;
    // getSkillValue / wantsSkill with the army weighed (the witch hut, the university).
    const game::HeroLevelWorld* level = nullptr;
    // town::getGrowthRate (valueOfEnemyTown counts a week's growth when the hero arrives after it).
    const GrowthWorld* growth = nullptr;
};

// aiValueOfObservatory(point, player, range) 0x432220: the cells within range + 0.5 (CRT sqrt; the square clipped to
// the global map size) the player (bit 1 << player of the vision word) has not seen, plus g_aiEventVisibilityValues of
// each entrance among them. nullopt: a cell past the arrays, an object type past the table.
std::optional<int32_t> AiValueOfObservatory(uint32_t point, int32_t player, int32_t range, const map::MapBody& body,
                                            int32_t mapWidth, int32_t mapHeight);

// aiValueOfEvent(hero, point, moveCost): 0 unless the cell at point (cell 0 for a point outside the map) is an
// entrance; else the value of its object type for the hero (the movement points the way costs may change: the clover
// field, the fountain of youth, the oasis, the watering hole, the rally flag and the stables count their movement
// bonus). aiGetValueOfArtifact may take artifacts off the players' heroes and put them back (w.artifacts->heroes).
// nullopt: not reproduced — an index past the game's lists or tables (a lighthouse without its mine record, a hero
// target past the map), a division by zero, a seer hut's luck reward (the original falls through into the resource
// arm and reads a field the map leaves undefined), an endless creature swap, or the refusals of the valuations called.
std::optional<int32_t> AiValueOfEvent(const game::HeroState& hero, uint32_t point, int32_t& moveCost,
                                      const AiEventWorld& w);

// TSeerHut::getValue(hero) 0x5735a0 (ENG 0x573970) of the seer hut at the point (the cell's data): the reward (at least
// 20) for a player that has not visited; after a visit the reward less the quest's price when the quest is satisfied
// and not expired, else 0. nullopt: as AiValueOfEvent (a cell that is not a seer hut's entrance too).
std::optional<int32_t> AiSeerHutValue(const game::HeroState& hero, uint32_t point, const AiEventWorld& w);

// valueOfWarFactory(hero, engine, moveCost) 0x525120: the engine's (4 ballista, 5 ammo cart, 6 first aid tent) value
// less its price, as aiValueOfEvent counts it; aiVisitWarFactory 0x524fc0 asks it with moveCost 0. nullopt: an engine
// outside 3..6, AiValueOfArtifact's refusals.
std::optional<int32_t> AiWarFactoryValue(const game::HeroState& hero, int32_t engine, int32_t moveCost,
                                         const AiEventWorld& w);

}  // namespace h3::adv
