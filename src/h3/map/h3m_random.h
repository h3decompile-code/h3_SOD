#pragma once
// game::newMap(file, heroes, campaign, mapKind) 0x4bfb30 (0x4bfc30) right after game::loadMap: the players loop,
// game::clearEventRecords, game::initRandomArtifacts and game::processRandomObjects with their callees
// (H3Main::GetRandomArtifactOfLevel, game::getRandomMonster, H3Main::RefreshMapItemAppearance), checked against the
// instructions (identical in both builds); spec — re/notes/h3m.md §13.4.
//
// SoD_SP hooks processRandomObjects (HiHook on the GetRandomArtifactOfLevel call 0x4c9c07) and
// RefreshMapItemAppearance (LoHook 0x4c9700 on the artifact DEF name); they are not ported (SoD_SP comes last).
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "h3/adv/visit_state.h"
#include "h3/core/random.h"
#include "h3/game/artifacts.h"
#include "h3/game/creatures.h"
#include "h3/map/h3m_heroes.h"
#include "h3/map/h3m_library.h"
#include "h3/map/h3m_map.h"
#include "h3/map/h3m_objects.h"
#include "h3/map/player_record.h"
#include "h3/map/town_setup.h"
#include "h3/res/loader.h"

namespace h3::map {

// The fields of playersInfo (game+0x20ad0 + p·0x168, H3API H3Player) the newMap steps here read or write. The rest of
// the player is not modelled yet.
struct PlayerState {
    PlayerState();
    int8_t owner = 0;          // +0x00: ownerID
    int8_t heroCount = 0;      // +0x01
    int32_t currentHero = 0;   // +0x04
    std::array<int32_t, 8> heroes{};  // +0x08: the player's heroes (processOnMapHeroes, hero::placeInMap append)
    int8_t townCount = 0;      // +0x3E
    int8_t currentTown = 0;    // +0x3F
    std::vector<uint32_t> shipyards;  // +0x8c: VC6 vector of the owned shipyards' packed points (h3m_randomize.h)
    uint8_t human = 0;         // +0xE2: H3Main::IsHuman 0x4ce600 (0x4ce700) reads it (H3API is_human2)
    // The fields the rest of game::newMap reads or writes (h3/map/newmap_tail.h):
    std::array<int32_t, 2> tavernHeroes{};  // +0x28, +0x2C
    int32_t aiType = 0;                     // +0x34
    std::array<int32_t, 7> resources{};     // +0x9C: wood, mercury, ore, sulfur, crystal, gems, gold
    std::array<char, 21> name{};            // +0xCC
    uint32_t combinations = 0;              // +0xE8: bitset<12> of the combination artifacts the player knows
    // The daily economy (h3/adv/economy.h):
    std::array<int32_t, 7> income{};        // +0x108: the resources gained each day (calculateProduction)
    // The AI's block (h3/adv/ai_player.h; not written into or compared with the image by the newMap stands):
    std::array<double, 7> aiResourceValue{};  // +0x128: type_AI_player::calculateDemand
    int32_t aiAverageResourceValue = 0;       // +0x160
    float aiTurnValueOfAvgArtifact = 0;       // +0x164: philAI::getTurnAIVars
};

// The loop of newMap right after loadMap (0x4bfc7e..0x4bfca5, inline): player p gets owner p, no heroes, no current
// hero (−1), no towns and no current town (0xFF).
void ResetPlayers(std::array<PlayerState, kPlayerCount>& players);

// playerData::init 0x4b9e20 (ENG 0x4b9ae0), the fields the model keeps: no heroes and every hero slot -1 (the
// adventure window's hero buttons and the other lists show a slot as empty by its -1, not by the count), current hero
// -1, current town 0, no shipyards, the tavern heroes -1, personality 0, the AI block zeroed (its income row too), no
// towns and every town slot -1, not human, no combinations known; clearNetInfo's name is defaultName (genrltxt's
// default player name; strcpy: the bytes after its terminator stay) and its DirectPlay id (record +0xc8) 0. The game
// calls it for every player when the scenario selection or the campaign briefing opens and when a game is reset.
// visits (optional): no extra puzzle pieces, the puzzle guess's x, y and z all ones (init ORs 0x3ff and 0x3fff into
// its two words: the other bits stay), no gardens, springs, corpses or lean-tos visited. record (optional): playerData's
// bytes the shared model does not hold (play::GameState::rest): the starting hero count (+0x30) 0, the death countdown
// (+0x3d) -1, the town row past the model's 48 slots (+0x70..+0x87; init clears 0x48) -1, placement help (+0x88) 1,
// local (+0xe1) 0, quick combat (+0xe4) 0, the AI block (+0xf0..+0x167) 0. Diff_PlayerDataInit compares the whole
// record.
void InitPlayerData(PlayerState& p, PlayerTowns& towns, const char* defaultName,
                    adv::VisitState::Player* visits = nullptr, std::array<uint8_t, 0x168>* record = nullptr);

// game+0x4e7ac (begin at +0x4e7b0): the vector of pointers to the recorded events that replay the other players' moves
// to a human player (polymorphic records: +0 vtable — scalar deleting destructor, type, save, play, ... —, +4 the
// player). A new map only gets type_record_shroud records (game::setVisibility; ShroudRecord in town_setup.h); the
// other record types belong to the replay and are not modelled.
// game::clearEventRecords() 0x49d2a0 (0x49d3d0): every record is deleted (from the last to the first, NULL entries
// skipped) and the list emptied (its buffer kept).
void ClearEventRecords(std::vector<ShroudRecord>& records);

using ArtifactFlags = std::array<uint8_t, game::kArtifactCount>;

// What processRandomObjects and its callees read and write besides the map's objects (MapObjects).
struct RandomObjectsContext {
    MapBody* body = nullptr;               // NewfullMap+0xD0 (cells), +0xD4 (size), +0xD8 (underground)
    int32_t mapWidth = 0, mapHeight = 0;   // globals 0x6783c8, 0x6783cc (the map size)
    const std::vector<game::ArtifactInfo>* artifacts = nullptr;  // [0x660b68]: class (+0x0C), disabled (+0x1C)
    const std::vector<game::CreatureInfo>* creatures = nullptr;  // [0x6747b0]: level (+0x04) of creatures 0..144
    const ArtifactFlags* artifactBanned = nullptr;  // game+0x4e2b4 (ScenarioState::artifactBanned)
    ArtifactFlags* randomArtifacts = nullptr;       // game+0x4e224: artifacts used up (or banned) for random picks
    int32_t mapKind = 2;           // game+0x1f698: 0 RoE, 1 AB, 2 SoD
    bool campaign = false;         // u8 [0x69779c] (0x6967bc)
    int32_t bigCampaignIndex = 0;  // game+0x1f45c
    Random* rng = nullptr;
    const ObjectLibrary* library = nullptr;     // NewfullMap+0xDC (findObjectType)
    res::ResourceContext* resources = nullptr;  // H3LoadedDef::Load 0x55c9c0 (0x55c7a0) of the new templates' DEFs
    // The town branch of RefreshMapItemAppearance (cell types 77 and 98): pH3Main->towns (game+0x21610), the picture
    // by game::TownMapArt. Right after loadMap the vector is empty (processOnMapTowns fills it later); a town index
    // outside it is not reproduced (the original reads past the vector or through NULL).
    const std::vector<game::TownState>* towns = nullptr;
    // During play (PlayObjectsContext): a hero standing in a recalculated cell (PlaceContext::heroes, heroCell). Unset:
    // a hero cell is not reproduced.
    std::vector<game::HeroState>* heroes = nullptr;
    std::function<int(game::HeroState& hero, bool obscure)> heroCell;
    // initRandomArtifacts' unchecked write (GF-GAME-09): an artifact cell's subtype outside 0..143 marks the game byte
    // game+0x4e224 + subtype (GameTailByte over `scenario` and `tail`). Unset: not reproduced.
    ScenarioState* scenario = nullptr;
    ScenarioTail tail;
};

// game::initRandomArtifacts 0x4c0760 (0x4c0860): randomArtifacts := artifactBanned, then every entrance cell (flag
// 0x1000) of an artifact (type 5) marks its subtype — levels, then columns, then rows inside the map size. A subtype
// outside 0..143 (MOVSX of the cell's word, GOG 0x4c0b22) writes 1 into the game byte there (GF-GAME-09: the hero
// pools below, artifactBanned and the visit bytes above, through GameTailByte). false (not reproduced): such a byte
// ctx.scenario / ctx.tail do not hold (the hero records, the vectors' heap pointers) or a cell outside the cell array.
bool InitRandomArtifacts(const RandomObjectsContext& ctx);

// H3Main::GetRandomArtifactOfLevel 0x4c9190 (0x4c9290)(level): level is a mask of artifact classes (2 treasure,
// 4 minor, 8 major, 16 relic). The candidates are the enabled artifacts whose class meets the mask and that are not in
// randomArtifacts; with none, randomArtifacts of every enabled artifact of the mask is reset to artifactBanned and the
// search starts again — with the mask 0x1E if that left none either. Then the Range(0, n − 1)-th candidate is marked
// in randomArtifacts and returned. nullopt (not reproduced): nothing qualifies even with 0x1E (the original loops
// forever).
std::optional<int32_t> RandomArtifactOfLevel(int32_t level, const RandomObjectsContext& ctx);

// game::getRandomMonster 0x4c8f80 (0x4c9080)(minLevel, maxLevel): a bitset<145> of all creatures without, for RoE maps
// (mapKind 0), creatures 118..144, otherwise 132..137 and — in a campaign whose bigCampaignIndex is 13 or more — also
// 118..121, 123, 125, 127, 129..131; then without the creatures whose level is outside [minLevel, maxLevel]. Returns
// the Range(0, count − 1)-th remaining creature. nullopt (not reproduced): none remains (the original's
// bitset::test(145) throws).
std::optional<int32_t> RandomMonster(int32_t minLevel, int32_t maxLevel, const RandomObjectsContext& ctx);

// NewmapCell::getMapObject 0x4fd220 (0x4fcf40): the cell's object type, or for a boat (8) / hero (34) the type of the
// cell under it (0 when it obscures none: the boat's flag, the hero's +0x06). nullopt: a boat or hero index past its
// list, or a hero without `heroes`. ADV-F11a: with `scenario`, a hero cell's id past `heroes` reads the record over the
// game's tail (156: +0x06 and +0x0c of game+0x4df18.., GameTailByte; a byte not held: nullopt).
std::optional<int32_t> CellObjectType(const MapCell& c, const MapObjects& s,
                                      const std::vector<game::HeroState>* heroes = nullptr,
                                      ScenarioState* scenario = nullptr, const ScenarioTail& tail = {});
// NewmapCell::getMapExtraInfo 0x4fd280 (0x4fcfa0): the cell's object data, or for a boat / hero the data saved under
// it. nullopt as CellObjectType.
std::optional<uint32_t> CellObjectData(const MapCell& c, const MapObjects& s,
                                       const std::vector<game::HeroState>* heroes = nullptr,
                                       ScenarioState* scenario = nullptr, const ScenarioTail& tail = {});

// H3Main::RefreshMapItemAppearance 0x4c9650 (0x4c9750)(cell): the object drawn in the cell gets a new template — a copy
// of its template appended to the map's templates — named after the cell's new object (artifact "ava%04d.def" of the
// subtype; monster: the name of the last library template of type 54 with the cell's subtype; town 77/98: the
// AVCxxxx0/x/z DEF of the subtype by whether a capitol, or a fort, citadel or castle is built; resource: avtXXXX0.def),
// with that type (54 for a monster) and the cell's subtype, and its DEF (appended to the template DEFs). Then over the
// template's cells inside the map (rows from the bottom, columns from the right): where the object is drawn its
// template index is updated and a non-entrance cell still showing the old type gets the new one; every such cell is
// recalculated (CalculateCellExtra with flag 0). 0 or kNotReproduced: a cell without the entrance flag or of another
// type (the original copies an uninitialized name), a drawn object or template past its list, a hero cell, no library
// template of the subtype, a town without data or a subtype past a DEF table, or what CalculateCellExtra does not
// reproduce.
int RefreshMapItemAppearance(MapCell& c, MapObjects& s, const RandomObjectsContext& ctx);

// NewfullMap::findObjectType GOG 0x505ea0: the last library template of the type with that subtype; nullptr where the
// original returns entry −1 (no such template).
const ObjectTemplate* FindObjectType(const ObjectLibrary& library, int32_t type, int32_t extra);

// game::processRandomObjects 0x4c9a90 (0x4c9b90): over the levels, rows and columns inside the map size, every entrance
// cell of a random object gets its real type and a random subtype, then RefreshMapItemAppearance: random artifacts
// 65..69 → artifact (5) of class mask 14, 2, 4, 8, 16 (RandomArtifactOfLevel); random monsters 71 → 54 of levels 0..6,
// 72..75 and 162..164 → 54 of level 0..6 (RandomMonster); random resource 76 → 79 of Range(0, 6). 0 or kNotReproduced
// (the state is then not meaningful).
int ProcessRandomObjects(MapObjects& s, const RandomObjectsContext& ctx);

}  // namespace h3::map
