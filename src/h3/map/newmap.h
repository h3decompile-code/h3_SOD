#pragma once
// game::newMap(TAbstractFile* file, HeroId* heroes, ScenarioStruct* campaign, int mapKind) 0x4bfb30 (0x4bfc30) end to
// end: the orchestrator of the steps ported in the other modules (spec — re/notes/h3m.md §13, §13.8), on one game state
// that holds what the steps share. newMap's own code that is not in a step module is here: the map kind, the chosen
// heroes before loadMap and the order of the calls. Checked against the instructions of both builds (identical code;
// the offsets in newMap are the same).
//
// The order (each step's module in brackets):
//   [0x698450] := 1; the hero loop (NewMapHeroes, game_setup.h); +0x1f634 := 8, +0x1f635 := 0; the map kind; the chosen
//   heroes (here); loadMap (LoadMap, h3m_load.h; the result is not checked by the original); the players loop,
//   clearEventRecords, initRandomArtifacts, processRandomObjects (h3m_random.h); randomizeEvents (h3m_randomize.h);
//   matchUndergroundGates, randomizeHolyGrail (newmap_gates_grail.h); processOnMapTowns (town_setup.h); aiExamineMap
//   (h3/adv/terrain_cost.h); (campaign) doPreLoadCustomization; processOnMapHeroes; (campaign) placeCrossoverHeroes;
//   createTownHeroes (newmap_heroes.h); the quests' setDefaultText (quest_texts.h); the dead players, the week, the
//   tavern heroes (newmap_tail.h); setWeeklyRecruits for the living players (newmap_recruits.h);
//   validateVictoryLossConditions(true) (newmap_victory.h); campaign 14's hero 45, the starting bonuses, (campaign)
//   giveCrossoverArtifacts, setupAdjacentMons, the rumour, the merchant's artifacts (newmap_tail.h); [0x698450] := 0.
//
// HD Mod / SoD_SP / plugins hook newMap and several steps (see each module); the hooks are not ported.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "h3/adv/terrain_cost.h"
#include "h3/adv/visit_state.h"
#include "h3/core/random.h"
#include "h3/game/adventure_data.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_state.h"
#include "h3/game/town_state.h"
#include "h3/map/game_setup.h"
#include "h3/map/h3m_heroes.h"
#include "h3/map/h3m_load.h"
#include "h3/map/h3m_objects.h"
#include "h3/map/h3m_random.h"
#include "h3/map/h3m_randomize.h"
#include "h3/map/newmap_gates_grail.h"
#include "h3/map/newmap_heroes.h"
#include "h3/map/newmap_tail.h"
#include "h3/map/quest_texts.h"
#include "h3/map/town_setup.h"

namespace h3::map {

// The game object (H3API H3Main) and the globals as game::newMap reads and writes them: one owner for every field the
// steps share. Where two step modules model the same game field differently, this struct holds it once and NewMap
// converts at the step's boundary:
//  - the hero class (hero +0x30): heroes[i].heroClass; GameStart::heroClasses is a copy made before the readers that
//    take it from GameStart (loadMap's random heroes; createTownHeroes refreshes it itself);
//  - the players' town lists (playersInfo +0x3e count, +0x40 list): playerTowns (town_setup.h) with the count mirrored
//    in players[p].townCount (PlayerState, h3m_random.h) before and after processOnMapTowns;
//  - the towns as other steps see them (HeroWorld::towns, VictoryTown, RefreshMapItemAppearance's towns): made from
//    `towns` (TownState) when the step runs;
//  - the taverns (playersInfo +0x28, +0x2c): players[p].tavernHeroes, copied into RecruitWorld::recruits for
//    setWeeklyRecruits and back;
//  - the grail (game+0x1f690): `grail`; the grail object loadMap reads (MapObjects::grail) is applied over it;
//  - the event records (game+0x4e7ac): the shroud records (randomizeEvents, processOnMapTowns) come first, the show-hero
//    records (createTownHeroes) after them — no step adds a shroud record after a show-hero record.
struct NewMapGame {
    NewMapGame();
    NewMapGame(const NewMapGame&) = default;
    NewMapGame(NewMapGame&&) = default;
    NewMapGame& operator=(const NewMapGame&) = default;
    NewMapGame& operator=(NewMapGame&&) = default;
    ~NewMapGame();

    // game::getWorldMapData GOG 0x4bb160: the game's NewfullMap (m_worldMap).
    FullMap& WorldMapData() { return map.map; }

    LoadedMap map;    // mapInfo, the scenario data (setups, heroOwner, ...), NewfullMap and the map's lists
    GameStart start;  // townType, heroMaybe, lobby heroes, the campaign flag (GameStart::campaign mirrors `campaign`)
    std::vector<game::HeroState> heroes;  // game+0x21620: the 156 heroes
    std::vector<game::TownState> towns;   // game+0x21610
    NewMapPlayers players;                // playersInfo (game+0x20ad0 + p·0x168): the modelled fields
    std::array<PlayerTowns, kPlayerCount> playerTowns{};  // playersInfo +0x3e, +0x40
    std::array<game::NameIndex, game::kTownTypeCount> townNamePools;  // 0x6971f0 (0x696210)
    std::vector<ShroudRecord> shroudRecords;      // game+0x4e7ac: type_record_shroud
    std::vector<ShowHeroRecord> showHeroRecords;  // game+0x4e7ac: type_record_show_hero (after the shroud records)
    PlayRecordList playRecords;                   // game+0x4e7ac: the records added during play (after those)
    ObjectLists lists;                            // black markets, banks, universities, monoliths, gates, obelisks
    ArtifactFlags randomArtifacts{};              // game+0x4e224
    GrailState grail;                             // game+0x1f690
    GameDate date;                                // game+0x1f63e
    std::array<uint8_t, kPlayerCount> isDead{};   // game+0x1f636
    uint8_t playerCount = 0;                      // game+0x1f634 (newMap: 8)
    uint8_t unk1f635 = 0;                         // game+0x1f635 (newMap: 0)
    int32_t mapKind = 0;                          // game+0x1f698: 0 RoE, 1 AB, 2 SoD (game::game leaves 0)
    int8_t difficulty = 0;                        // game+0x1f6d8
    bool tutorial = false;                        // game+0x1f69d
    std::array<int8_t, kPlayerCount> handicap{};  // game+0x1f6a8
    std::array<uint8_t, kPlayerCount> bonus{};    // game+0x1f864: the starting bonus taken
    // game+0x1f6a0: the SGameSetupOptions record as the host set it (play::SetSetupOptions); the map's random towns read
    // its other fields through out-of-range players (ObjectReadContext::setup). Unset: those reads are not reproduced.
    std::optional<std::array<uint8_t, kSetupRecordSize>> setupRecord;
    std::array<int32_t, kPlayerCount> lobbyBonus{};  // [0x69fc54] (0x69ec70): the bonus chosen in the lobby
    std::array<int32_t, 7> merchant{};            // game+0x1f664: the artifact merchant
    RumourState rumour;                           // game+0x4e419, +0x4e546
    adv::AiTerrainStats terrain;                  // aiExamineMap's globals 0x6818b0..0x6818c8 (0x6808b8..)
    uint32_t lastSeed = 0x08156a03;               // sRand's seed [0x67fbe4] (GOG 0x67fb94): its .data value until a first sRand
    bool campaign = false;                        // u8 [0x69779c] (0x6967bc)
    // SCampaign::SCampaign GOG 0x489500 (game::game's member): no campaign (21) and no map (-1) until a campaign sets
    // them; a game that is not a campaign keeps these.
    int32_t bigCampaignIndex = 21;                // game+0x1f45c
    int8_t campaignMapIndex = -1;                 // game+0x1f45a
    uint8_t flag90 = 0;                           // game+0x90: cleared every day (game::perDay)
    bool newMapFlag = false;                      // [0x698450] (0x697470): set while newMap runs
    // game::perWeek / perMonth (h3/adv/new_week.h); newMap does not touch them.
    int32_t weekType = 0;                         // [0x6977a0] (0x6967c0): 0, 1 a creature's, 2 the imp's
    int32_t weekCreature = 0;                     // [0x69844c] (0x69746c)
    int32_t monthType = 0;                        // [0x698884] (0x6978a4): 0, 1 a creature's, 2 the plague
    int32_t monthCreature = 0;                    // [0x697798] (0x6967b8)
    Random rng;                                  // the CRT rand state (srand/rand; sRand reseeds it)
    adv::VisitState visits;                       // what the objects' visits use (h3/adv/visit_state.h)
};

// What setupOrigData (game_setup.h) leaves in the fields NewMapGame owns: the lobby heroes, isDead, the date, the grail,
// the obelisk count and visits, the cartographers bought, the week's and month's types. The rest of OrigData lives in
// the game's other state (play::ApplyOrigData).
void ApplyOrigData(const OrigData& d, NewMapGame& g);

// The HeroWorld view of the game (mapKind, difficulty, the players' human and AI-type fields, the mines, the towns'
// type and buildings, the campaign) that the hero functions read.
game::HeroWorld HeroWorldOf(const NewMapGame& g, bool rus);

// The rest of what newMap reads: tables, texts, the session's globals and the callbacks of what is not ported.
struct NewMapContext {
    // Tables.
    const game::HeroTables* tables = nullptr;  // heroes, classes, specialties, creatures (with advMapLow/High, names),
                                               // artifacts (with names), slots, spells, movement, constants
    const game::HeroLevelConstants* levelConstants = nullptr;
    const game::TownConstants* townConstants = nullptr;
    const std::vector<game::CreatureBankSetup>* banks = nullptr;      // crbanks.txt
    const std::vector<game::ObjectTypeTraits>* objectTypes = nullptr;  // exitTop (setupAdjacentMons)
    const std::vector<const char*>* townNames = nullptr;               // townname.txt, 16 per town type
    // loadMap: the caller sets the parts that are not game state — scenario.header (oldFormatText, contextFeatures,
    // campaignMapArg, filePointer), map.objects.templates (lods, mode, object types, object names, messages),
    // map.objects.resources, map.objects.objects (seerHut, resourceMode, filePointer), map.library, the progress
    // callbacks. NewMap sets the rest from the game state.
    LoadMapContext load;
    // Texts.
    const QuestTexts* questTexts = nullptr;
    const std::vector<std::string>* cannedRumours = nullptr;  // randtvrn.txt lines 0..255
    const std::vector<std::string>* general = nullptr;        // genrltxt.txt
    std::array<std::string, 10> terrainTexts;                 // cRumourTerrainDescriptions
    const char* humanPlayerName = kHumanPlayerNameEng;         // kHumanPlayerNameRus for the RUS build
    // The session's globals.
    bool rus = false;               // the RUS build (giveArtifact, canEquip, town::giveSpells, ...)
    int32_t currentPlayer = 0;      // [0x69ccf4] (0x69bd18)
    bool activePlayer = false;      // [0x69ccfc] (0x69bd20) != NULL
    bool replaying = false;         // u8 [0x696a54] (0x695a74)
    // processOnMapTowns' town prototype is a stack local: the memory under it (what earlier calls left on the stack)
    // gives new towns the fields town::town does not set. The original's value is undefined; the caller chooses it.
    game::TownState townPrototype;
    // Messages: randomizeEvents' MessageBoxA texts ("caption|text").
    std::vector<std::string>* messages = nullptr;
    // A campaign (newMap's ScenarioStruct* is not NULL): SCampaign::doPreLoadCustomization 0x485f60 (0x4865b0),
    // TCampaignBrief::ScenarioStruct::placeCrossoverHeroes 0x486db0 (0x487400) (given processOnMapHeroes' placement
    // context) and giveCrossoverArtifacts 0x487420 (0x487a70): callbacks returning 0 or kNotReproduced (none set:
    // kNotReproduced). h3/campaign/campaign_place.h's WireNewMapCampaign sets them to the ported steps.
    bool campaignScenario = false;
    std::function<int()> doPreLoadCustomization, giveCrossoverArtifacts;
    std::function<int(HeroPlacement&)> placeCrossoverHeroes;
    // setSpecialRumour's getCategoryStats (see RumourContext::categoryStat).
    std::function<std::optional<int32_t>(int32_t category, int32_t player)> categoryStat;
    // setSpecialRumour's uninitialized value[8] (see RumourContext::uninitializedStats).
    std::function<std::optional<std::array<int32_t, kPlayerCount>>()> uninitializedStats;
    // Output: the step that returned kNotReproduced (diagnostics), and loadMap's result.
    const char* failedStep = nullptr;
    int loadResult = 0;
};

// game::newMap(file, chosen, campaign, mapKindArg). chosen: newMap's HeroId* (NULL: none) — the heroes the human
// players chose; mapKindArg −1 or a campaign: SoD, in a campaign by bigCampaignIndex (< 7 RoE, < 13 AB, else SoD).
// Before loadMap, for each player that is human (+0xE2) and whose slot generates a hero (mapInfo slot +0x0b, as the
// lobby read the header) with a chosen hero other than −1: heroOwner[hero] := p and heroMaybe[p] := hero if unset.
// 0 or kNotReproduced (ctx.failedStep names the step; the state is then partly changed): a step that does not reproduce
// the original, a chosen hero outside 0..155 (the original writes outside heroOwner), or a failed loadMap (the original
// goes on with the partly read map; that is not reproduced).
int NewMap(MapFile& f, const std::array<int32_t, kPlayerCount>* chosen, int32_t mapKindArg, NewMapGame& g,
           NewMapContext& ctx);

// game::clearEventRecords() GOG 0x49d630 once more after newMap(stream) (HD.SoD's LoHook 0x4c02aa on newMap(path, name)
// +0xca, mod::Options::Hd::sodNewMapClearRecords; the caller tests the option): every record newMap pushed is deleted,
// so the play records start at the vector's index 0.
void ClearNewMapRecords(NewMapGame& g);

// game::setMapSize GOG 0x4ccef0 (width, height): g_mapWidth / g_mapHeight. Inlined here: searchArray::close
// GOG 0x4b1500 frees the pathfinder's buffers (our searches own sized arrays: re/audit/implicit.csv).
void SetMapSize(NewMapGame& g, int32_t width, int32_t height);

}  // namespace h3::map
