#pragma once
// game::newMap 0x4bfb30 (0x4bfc30) besides the steps ported elsewhere (spec — re/notes/h3m.md §13): its own code after
// the town heroes (the dead players, the week, the tavern heroes, campaign 14's hero, the starting bonuses,
// the artifact merchant) and its small callees: game::setupAdjacentMons 0x4ca0d0 (0x4ca1d0) with
// advManager::findAdjacentMonster 0x41a3c0 (0x41a4f0), NewmapCell::cellIsTrigger 0x4fd2d0 (0x4fcff0),
// NewmapCell::getMapObject 0x4fd220 (0x4fcf40), [H3TileVision::GetTile] 0x4f8070 (0x4f7d90); the rumour:
// game::setCannedRumour 0x4ccbe0 (0x4ccce0), game::setMapRumour 0x4ccc70 (0x4ccd70), game::setSpecialRumour 0x4cce30
// (0x4ccf30) with sortStats 0x5df560 (0x5df940) and the frame of getCategoryStats 0x5df270 (0x5df650), type_point::
// isValid 0x4b1090, [H3AdventureManager::GetMapItem] 0x412b30 (0x412c30); the hero's artifacts: hero::removeArtifact
// [RemoveArtifact] 0x4e2e40 (0x4e2b40) and the owner branches of hero::giveArtifact 0x4e32e0 (0x4e2fe0) with
// VictoryConditionStruct::checkForArtifactWin 0x5f19b0 (0x5f1dd0). The quests' texts are in quest_texts.h.
// Checked against the instructions of both builds: identical code (removeArtifact differs only in a signed/unsigned
// loop compare; giveArtifact in RUS has no SoD check). HD Mod: HD.SoD hooks setCannedRumour at 0x4ccc40 (LoHook #66, the
// read of the rumour text) — not ported; SoD_SP (0x4bfee3) and wzx_HW (0x4bff6c, 0x4c004f..0x4c0062) hook the starting
// bonus loop — not ported.
//
// Not ported here (inputs or other modules): the campaign functions SCampaign::doPreLoadCustomization 0x485f60
// (0x4865b0), TCampaignBrief::ScenarioStruct::placeCrossoverHeroes 0x486db0 (0x487400) and giveCrossoverArtifacts
// 0x487420 (0x487a70) (callbacks or not run); getCategoryStats' categories (a callback). Ported elsewhere: the players
// loop after loadMap and H3Main::GetRandomArtifactOfLevel 0x4c9190 (0x4c9290) (h3m_random.h), setWeeklyRecruits
// (newmap_recruits.h).
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "h3/core/random.h"
#include "h3/game/adventure_data.h"
#include "h3/game/hero_state.h"
#include "h3/map/h3m_header.h"
#include "h3/map/h3m_map.h"
#include "h3/map/h3m_objects.h"
#include "h3/map/h3m_random.h"
#include "h3/map/h3m_scenario.h"
#include "h3/map/newmap_gates_grail.h"

namespace h3::map {

using NewMapPlayers = std::array<PlayerState, kPlayerCount>;  // playersInfo (h3m_random.h)
constexpr size_t kPlayerNameSize = 21;                         // +0xCC .. +0xE0

// H3Main::Date, game+0x1f63e.
struct GameDate {
    uint16_t day = 0, week = 0, month = 0;
};

// --- newMap's own code ---

// After createTownHeroes and the quests' texts: isDead[p] = the player has no heroes and no towns; the week (+0x1f640)
// = 1; each of the two tavern heroes (+0x28, +0x2C) that is >= 0 is released (heroOwner = 0xFF, the slot −1) unless
// bit 17 of the hero's flags (+0x107 & 2) is set. isDead is the whole 8 bytes +0x1f636 (cleared first, as the two
// dwords are). 0 or kNotReproduced: a tavern hero past the 156 heroes (the original reads and writes past them).
int ReleaseTavernHeroes(NewMapPlayers& players, std::array<uint8_t, kPlayerCount>& isDead, GameDate& date,
                        std::array<uint8_t, game::kHeroCount>& heroOwner, const std::vector<game::HeroState>& heroes);

// --- hero artifacts with an owner ---

// What the owner branches of hero::giveArtifact read and write.
struct OwnedArtifactContext {
    const game::HeroTables* tables = nullptr;  // artifacts, slots, combinations, constants, spells
    const game::HeroWorld* world = nullptr;    // mapKind, rus (the SoD check), ...
    NewMapPlayers* players = nullptr;          // the combination bits (+0xE8) of the hero's owner
    // checkForArtifactWin (giveArtifact's third argument):
    const MapHeader* header = nullptr;         // the victory type (+0x30)
    const std::array<uint8_t, kPlayerCount>* isDead = nullptr;
    bool activePlayerSet = false;              // [0x69ccfc] (0x69bd20) is not NULL
    int32_t currentPlayer = 0;                 // [0x69ccf4] (0x69bd18)
    int32_t bigCampaignIndex = 0;              // game+0x1f45c (read whether or not the game is a campaign)
    int8_t campaignMapIndex = 0;               // game+0x1f45a
    // notify (the second argument) with the last part of a combination put on: game::getLocalPlayerGamePos, and the
    // assembly question normalDialog asks the local player (accepted: true; unset: not reproduced when asked).
    int32_t localPlayer = -1;  // -1: unknown (notify with a completed combination is then not reproduced)
    std::function<bool(int32_t combinationArtifact)> askAssembly;
    // VictoryConditionStruct::checkForArtifactWin (game::CheckForArtifactWin): 0 (not met), 1 (met: checkEndGame(0)
    // follows) or kNotReproduced. Unset: the checks that would go on to the heroes refuse.
    std::function<int()> checkArtifactWin;
    // checkEndGame(0) GOG 0x4f2ce0 after checkArtifactWin met the victory: 0 or kNotReproduced (the caller says whether
    // the game ended). Unset: a met victory is not reproduced.
    std::function<int()> checkEndGame;
};

// hero::giveArtifact(art, notify, checkWin): game::GiveArtifact (h3/game/hero_state.h), then for an owner 0..7: an
// artifact that went to the body and is a part of a combination (in SoD, always in RUS) whose other parts the hero all
// wears sets the combination's bit in the owner's +0xE8 — with notify first assembled (hero::assembleCombinationArtifact,
// h3/game/hero_artifacts.h) when the owner is the local player whose bit is clear and accepts the question, or when
// the owner is not human; a combination artifact sets its own bit; then with checkWin, checkForArtifactWin. Nothing of this after
// an artifact that found no place. 0 or kNotReproduced: GiveArtifact's NotModelled, the cases above, a combination
// number above 11 (std::bitset throws), a won artifact victory without checkEndGame, or without checkArtifactWin a
// check that would go on to the heroes (campaign 7 map 1 or 18 maps 8/9, or victory type 0 with an active player that
// is alive). placed (when given): whether the body or the backpack took the artifact (giveArtifact's result).
int GiveArtifactToHero(game::HeroState& h, const game::HeroArtifact& art, bool notify, bool checkWin,
                       OwnedArtifactContext& c, bool* placed = nullptr);

// hero::removeArtifact(slot): nothing for an empty slot; a combination artifact takes back its parts' primary skills
// and unblocks their positions (all but the first part of its own position); the slot is emptied, the artifact's
// primary skills are taken back and the spells are updated when it or a part grants spells. slot: 0..18.
void RemoveArtifact(game::HeroState& h, int slot, const game::HeroTables& t);

// Campaign 14 (the campaign flag and game+0x1f45c == 14): hero 45 loses the artifact in slot 17 (the spellbook) if it
// has one, and on map 2 (game+0x1f45a) gets artifact 129 (giveArtifact(art, false, false)). 0 or kNotReproduced (as
// GiveArtifactToHero).
int Campaign14Artifacts(bool campaign, int32_t bigCampaignIndex, int8_t campaignMapIndex,
                        std::vector<game::HeroState>& heroes, OwnedArtifactContext& c);

// --- the starting bonuses ---

// Starting resources by difficulty: human 0x678170 (0x677190), computer 0x6781fc (0x67721c) (int32[5][7]; difficulty
// 5+ reads on into the computer table), the tutorial 0x6779c8 (0x6769e8) (int32[7]). A diff test checks them.
extern const int32_t kStartingResourcesHuman[5][7];
extern const int32_t kStartingResourcesComputer[5][7];
extern const int32_t kStartingResourcesTutorial[7];
constexpr double kHandicapFactor1 = 0.85;  // the immediates 0x3feb3333'33333333
constexpr double kHandicapFactor2 = 0.7;   // and 0x3fe66666'66666666

struct StartingBonusContext {
    NewMapPlayers* players = nullptr;
    const std::array<uint8_t, kPlayerCount>* isDead = nullptr;  // game+0x1f636
    std::vector<game::HeroState>* heroes = nullptr;
    int8_t difficulty = 0;            // game+0x1f6d8 (playersInfo.difficulty)
    bool tutorial = false;            // game+0x1f69d
    bool campaign = false;            // u8 [0x69779c] (0x6967bc)
    std::array<int32_t, kPlayerCount> lobbyBonus{};      // [0x69fc54] (0x69ec70): 0 artifact, 1 gold, 2 resource, 3 random
    std::array<int32_t, kPlayerCount> startingHero{};    // pH3Main+0x1f844 (playersInfo.heroMaybe)
    std::array<int32_t, kPlayerCount> townType{};        // game+0x1f6b0 (playersInfo.townType)
    std::array<int8_t, kPlayerCount> handicap{};         // game+0x1f6a8
    std::array<uint8_t, kPlayerCount>* bonus = nullptr;  // pH3Main+0x1f864: the bonus taken (written)
    // H3Main::GetRandomArtifactOfLevel (RandomArtifactOfLevel, h3m_random.h): artifacts, artifactBanned,
    // randomArtifacts (game+0x4e224) and the RNG of this context are used (the game has one RNG: random->rng must be
    // rng below).
    const RandomObjectsContext* random = nullptr;
    OwnedArtifactContext give;  // the bonus artifact: giveArtifact(art, true, true)
    Random* rng = nullptr;
};

// The loop after validateVictoryLossConditions, for every living player (isDead 0):
//  - a computer player (+0xE2 == 0): AI type (+0x34) = Range(0, 2), resources = the computer row of the difficulty;
//    a human: AI type 3, resources = the human row, or the tutorial row in the tutorial;
//  - outside campaigns, the bonus [0x69fc54 + 4p]: 3 is replaced by Range(1, 2) for a player without a first hero
//    (+0x08 == −1), else Range(0, 2); the value's low byte goes into the bonus byte; 0: the starting hero (+0x1f844, or
//    the first hero; none: nothing) gets GetRandomArtifactOfLevel(2) through giveArtifact(art, true, true); 1: gold
//    += Range(5, 10) · 100; 2: r = Range(3, 6), then by the town type: Castle, Necropolis, Stronghold, Fortress (0, 4,
//    6, 7) wood and ore += Range(5, 10) (r is dropped); Rampart crystal, Tower gems, Inferno and Conflux mercury,
//    Dungeon sulfur += r; other types nothing;
//  - a handicap (+0x1f6a8 non-zero): every resource = _ftol(resource · 0.85) for handicap 1, · 0.7 otherwise.
// 0 or kNotReproduced: a difficulty outside 0..4, a starting hero outside 0..155, RandomArtifactOfLevel or
// GiveArtifactToHero not reproduced.
int GiveStartingBonuses(StartingBonusContext& c);

// --- the adjacent monsters ---

struct AdjacentMonsterContext {
    MapBody* body = nullptr;  // NewfullMap (advManager+0x5c): cells, size, underground (+0xD8); the visibility words
    int32_t mapWidth = 0, mapHeight = 0;                    // globals 0x6783c8, 0x6783cc (0x6773e8, 0x6773ec)
    const std::vector<game::HeroState>* heroes = nullptr;   // a hero cell's (34) visibility and object underneath
    const std::vector<Boat>* boats = nullptr;               // a boat cell's (8) (+0x06, +0x0C, +0x10)
    const std::vector<game::ObjectTypeTraits>* types = nullptr;  // pH3GlobalObjectSettings: exitTop (+0x01)
};

// advManager::findAdjacentMonster(pos, &found, ignore): a wandering monster (object type 54, entrance flag) in the 3×3
// square around (x, y) on level z, clipped to 0..W−1 × 0..H−1 (the row above is skipped when the cell's object is a
// trigger whose type does not allow leaving to the top, exitTop 0), on water exactly when the centre is, and not at
// the ignored position (x, y as 10-bit, z as 4 bits). Columns outer, rows inner. 1 (found, *found = its x, y, z), 0,
// or kNotReproduced: a cell outside the cells, a hero cell with data −1 or past the heroes, a boat past the boats, an
// object type past the settings.
struct CellPoint {
    int32_t x = 0, y = 0, z = 0;
};
int FindAdjacentMonster(const CellPoint& pos, const CellPoint& ignore, const AdjacentMonsterContext& c,
                        CellPoint* found = nullptr);

// game::setupAdjacentMons GOG 0x4ca410: for every level (underground + 1), column and row, bit 8 of the cell's
// visibility word (pH3TileVision, (H·z + y)·W + x) is set when findAdjacentMonster finds a monster (ignoring (255, 255,
// 15)), cleared otherwise. 0 or kNotReproduced (as FindAdjacentMonster, or a visibility word outside the array).
int SetupAdjacentMonsters(AdjacentMonsterContext& c);

// --- the rumour ---

constexpr size_t kRumourTextSize = 0x12d;  // game+0x4e419 .. +0x4e545
constexpr int kCannedRumours = 256;        // game+0x4e546: u8[256] used flags; randtvrn.txt 0..255 at [0x696dec]

struct RumourState {
    std::string text;                                  // game+0x4e419 (char[0x12d]); 0x12d chars: no NUL in it
    std::array<uint8_t, kCannedRumours> cannedUsed{};  // game+0x4e546
};
// strcpy of a rumour into game+0x4e419: a text longer than the buffer (a map's rumour) runs on over the canned
// rumours' used flags right after it (they then hold its tail and the NUL; text keeps the buffer's 0x12d chars), then
// over 2 padding bytes and the map rumours vector's allocator word, which nothing reads (not modelled).
// false: the copy would reach the vector's pointers (a text of 0x233 chars or more).
constexpr size_t kRumourUnusedAfterFlags = 6;
bool StoreRumourText(RumourState& s, const std::string& text);
// The current rumour as the original's C string: the buffer, and without a NUL in it the flags after it up to the
// first zero. nullopt: no zero in the flags either (the string runs into the padding and the vector).
std::optional<std::string> RumourCString(const RumourState& s);

// The human player's default name setSpecialRumour compares with: one of the few strings the RUS exe has in Russian.
constexpr const char* kHumanPlayerNameEng = "Player";                 // 0x677d30
constexpr const char* kHumanPlayerNameRus = "\xC8\xE3\xF0\xEE\xEA";  // 0x676d50: "Igrok" in cp1251

struct RumourContext {
    RumourState* state = nullptr;
    std::vector<Rumor>* mapRumours = nullptr;           // game+0x4e648 (TRumour, 0x14: text, used +0x10)
    const std::vector<std::string>* canned = nullptr;   // randtvrn.txt lines 0..255 ([0x696dec] (0x695e0c))
    Random* rng = nullptr;
    // setSpecialRumour:
    GameDate date;                                      // game+0x1f63e
    GrailState grail;                                   // game+0x1f690
    int32_t mapSize = 0;                                // mapInfo+0x18 (game+0x1f884)
    int32_t mapWidth = 0, mapHeight = 0;                // globals 0x6783c8, 0x6783cc
    const MapBody* body = nullptr;                      // advManager's map: the grail cell's terrain
    NewMapPlayers* players = nullptr;                   // names (+0xCC, written), owner (+0x00), +0xE2
    std::array<uint8_t, kPlayerCount> isDead{};             // game+0x1f636
    int8_t playerCount = kPlayerCount;                      // game+0x1f634 (newMap sets 8)
    // getCategoryStats GOG 0x5dee70 (category, values, order) for a living player and category 6..8 (6: artifacts of
    // the heroes, 7: the heroes' power and the towns' garrisons, 8: daily gold). nullopt: not reproduced.
    std::function<std::optional<int32_t>(int32_t category, int32_t player)> categoryStat;
    // value[8] of setSpecialRumour's frame as it is before the first attempt (what perWeek's callees and the C
    // runtime's and Windows' frames left there: return addresses, a heap pointer, stack addresses, kernel words; it
    // differs from process to process, see re/notes/integration.md, Part 5). Not set or nullopt: category 9 on the
    // first attempt is refused. The E2E tests take it from the image's run.
    std::function<std::optional<std::array<int32_t, kPlayerCount>>()> uninitializedStats;
    const std::vector<std::string>* general = nullptr;  // genrltxt.txt: 209..213, 264, 265, 469
    const char* humanPlayerName = kHumanPlayerNameEng;  // kHumanPlayerNameRus for the RUS build
    std::array<std::string, 9> directions;              // cDirections [0x6a5cb0] (0x6a4cc8)
    std::array<std::string, 10> terrains;               // cRumourTerrainDescriptions [0x6a5d8c] (0x6a4da4)
    std::array<std::string, kPlayerCount> playerColors;     // [0x6a7e60] (0x6a6e78)
};

// game::setCannedRumour: n = the unused canned rumours (all 256 made unused when none is); r = Range(1, n); the r-th
// unused one is marked used, but the text copied is line r ([0x696dec + 4r]), not that rumour's. 0 or kNotReproduced:
// r = 256 (the line past the table) or a text too long for the buffer.
int SetCannedRumour(RumourContext& c);
// game::setMapRumour: without map rumours setCannedRumour; otherwise as setCannedRumour over the map rumours' used
// flags (the text is the chosen rumour's own). 0 or kNotReproduced.
int SetMapRumour(RumourContext& c);
// game::setSpecialRumour: Range(1, 100) < 80 and the date ((month·4 + week − 5)·7 + day, 16-bit) above 1: up to 200
// times a category Range(6, 9) whose stats (getCategoryStats; dead players −1) sorted (sortStats, descending, stable
// order of the first) do not tie at the top names its leader: the player's name (+0xCC) becomes its color when it is
// genrltxt line 469 (a computer player) or humanPlayerName (a human one) (ASCII case-insensitive), its first letter is
// uppercased (ASCII), and the text is genrltxt line 209 + category − 6 with the name. Else with a grail: Range(1, 100)
// <= 50 — the direction of the grail's x against the map size (< 0.33: 7, > 0.66: 3, else 8) in line 264 (level 0) or
// 265; otherwise the description of the terrain at the grail (an invalid position: cell 0) in line 213. Else
// setCannedRumour. Category 9 has no case in getCategoryStats: a living player's value stays what the previous
// attempt's sort left in the slot (the arrays are setSpecialRumour's locals). 0 or kNotReproduced: category 9 with a
// living player on the first attempt without uninitializedStats (the original sorts the frame's uninitialized values),
// fewer than 2 players, the callback, a leader index or id outside 0..7, a name without terminator or a color that
// does not fit, a terrain outside 0..9, a cell outside the cells, a text too long for the buffer.
int SetSpecialRumour(RumourContext& c);
// newMap's choice: Range(1, 100) < 33 setCannedRumour, < 66 setMapRumour, else setSpecialRumour.
int SetNewMapRumour(RumourContext& c);

// --- the end of newMap ---

struct NewMapEndContext {
    // TCampaignBrief::ScenarioStruct::giveCrossoverArtifacts (campaigns only; not ported). Returns 0 or kNotReproduced.
    std::function<int()> giveCrossoverArtifacts;
    bool campaign = false;  // newMap's third argument is not NULL
    AdjacentMonsterContext adjacent;
    RumourContext rumour;
    const RandomObjectsContext* random = nullptr;  // GetRandomArtifactOfLevel (RandomArtifactOfLevel, h3m_random.h)
    std::array<int32_t, 7>* merchant = nullptr;  // game+0x1f664 (H3API artifactMerchant): written
};

// After the starting bonuses: (campaign) giveCrossoverArtifacts, setupAdjacentMons, the rumour, the merchant's 7
// artifacts GetRandomArtifactOfLevel(2, 2, 2, 4, 4, 4, 8). 0 or kNotReproduced.
int NewMapEnd(NewMapEndContext& c);

}  // namespace h3::map
