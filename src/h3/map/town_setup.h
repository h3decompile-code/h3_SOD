#pragma once
// The towns of a new game: game::processOnMapTowns 0x4ca730 (0x4ca830), which game::newMap 0x4bfb30 (0x4bfc30) calls
// after the random objects are resolved, with town::initialize 0x5c0a70 (0x5c0e50), initializeBuildings 0x5c0cc0
// (0x5c10a0), checkShipyardSquare 0x5c1090 (0x5c1470), VictoryConditionStruct::isGrailTarget 0x5f2500 (0x5f2920),
// game::claimTown 0x4c5ea0 (0x4c5fa0), game::getAlignment 0x4c6350 (0x4c6450), armyGroup::initialize 0x44a7d0
// (0x44b060), town::getArmy 0x5c1860 (0x5c1c40) and game::setVisibility 0x49cdd0 (0x49cf00) with
// [H3TileVision::GetTile] 0x4f8070 (0x4f7d90). Checked against the instructions; the code of both builds is identical.
// The town model and the town functions that need no map state are in h3/game/town_state.h. No HD Mod or SoD_SP patch
// touches these functions (hd_sodsp_patches.csv).
#include <array>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "h3/core/random.h"
#include "h3/game/hero_state.h"
#include "h3/game/town_state.h"
#include "h3/map/h3m_header.h"
#include "h3/map/h3m_map.h"
#include "h3/map/h3m_objects.h"

namespace h3::map {

constexpr int kPlayerTownCapacity = 48;

// playersInfo (game+0x20ad0 + p * 0x168): the player's towns.
struct PlayerTowns {
    int8_t count = 0;                                      // +0x3e
    std::array<int8_t, kPlayerTownCapacity> towns{};       // +0x40: indices into the town vector
};

// type_record_shroud (0x18; vftable 0x63df7c (0x63cf5c)): the cells setVisibility revealed, kept in the game's event
// records (game+0x4e7ac) for replays.
struct ShroudEntry {
    uint16_t x = 0;       // bits 0..9: x (the upper bits are those of the (double) radius stored there first: 0)
    uint16_t yz = 0;      // bits 0..9: y, 10..13: z
    uint16_t before = 0;  // the cell's visibility bits before
    uint16_t after = 0;   // and after
};
struct ShroudRecord {
    uint8_t player = 0;   // +0x04: the byte [0x69ccf4] (0x69bd18)
    std::vector<ShroudEntry> entries;  // +0x0c
};

// type_record_show_hero (0x1c; vftable 0x63df4c (0x63cf2c)), appended to the game's event records (game+0x4e7ac) by
// game::recordShowHero, also while replaying. The packed positions hold x in bits 0..9, y in 16..25 and z in 26..29;
// the other bits are the original's stack bytes (0 here).
struct ShowHeroRecord {
    uint8_t currentPlayer = 0;  // +0x04: [0x69ccf4] (0x69bd18)
    int32_t hero = 0;           // +0x08: the hero (a pointer in the original; here its index in the 156)
    uint8_t player = 0;         // +0x0c: the new owner
    int8_t oldOwner = 0;        // +0x0d
    uint32_t position = 0;      // +0x10: the new position (hero::placeInMap's argument)
    uint32_t oldPosition = 0;   // +0x14: the hero's position before
    uint8_t unk18 = 0;          // +0x18: recordShowHero's last argument (0)
    uint8_t inBoat = 0;         // +0x19: bit 18 of the hero's flags
};

// The event records added during play (game+0x4e7ac, after newMap's shroud and show-hero records), in order:
// type_record_hide_hero (0x10; vftable 0x63df34) from hero::deallocate's game::recordHideHero 0x49c720,
// type_record_claim_town (0x10; vftable 0x63ded4) from game::recordClaimTown 0x49c190, and the shroud records of
// game::setVisibility, type_record_show_hero from hero::placeInMap's game::recordShowHero (town::hire),
// type_record_show_boat (0x20; vftable 0x63df04) from game::createBoat's game::recordShowBoat 0x49c900;
// type_record_hide_boat (0x18; vftable 0x63deec) from game::recordHideBoat 0x49c560 (the same fields to +0x14).
struct ShowBoatRecord {
    int32_t boat = 0;              // +0x08: the boat (a pointer in the original; here its index)
    uint8_t occupied = 0;          // +0x0c: 0
    uint8_t previousOccupied = 0;  // +0x0d: the boat's occupied byte (+0x24) before
    int32_t occupyingHero = 0;     // +0x10: the boat's hero (+0x20) before
    int32_t previousHero = 0;      // +0x14: the same
    uint32_t location = 0;         // +0x18: the new position (x, y, z bits; the other bits garbage)
    uint32_t previousLocation = 0;  // +0x1c: the boat's x, y, z before (the same bits)
    // A boat record appended by getNewBoatId: its occupied byte and hero are the caller's stack bytes in the original
    // (previousOccupied, occupyingHero and previousHero are then garbage; here the new record's 0).
    bool fresh = false;
};
// type_record_move_hero (0x18; vftable 0x63de8c) from game::recordMove 0x49cd50 and type_record_teleport (vftable
// 0x63dea4) from game::recordTeleport 0x49cf50 (the hero's facing as the direction).
struct MoveRecord {
    int32_t hero = 0;           // +0x08: the hero (a pointer in the original; here its index)
    uint32_t source = 0;        // +0x0c: the hero's position (x, y, z bits; the other bits garbage)
    uint8_t restoreFacing = 0;  // +0x10: the hero's facing before
    uint8_t direction = 0;      // +0x11
    uint32_t destination = 0;   // +0x12 (unaligned)
};
// type_record_erase (vftable 0x63df1c, 0x18 bytes; game::recordEraseObject 0x49c390 (0x49c4c0)): the erased object's
// cell as it was.
struct EraseRecord {
    uint32_t point = 0;   // +0x08: the type_point argument (the other bits as the caller's)
    int32_t object = 0;   // +0x0c: the cell's drawn object (+0x24, sign-extended)
    uint32_t setup = 0;   // +0x10: the cell's data
    int32_t subtype = 0;  // +0x14: the cell's subtype (+0x22, sign-extended)
};
struct PlayRecord {
    enum Kind : uint8_t {
        kShroud, kHideHero, kClaimTown, kShowHero, kShowBoat, kMove, kTeleport, kHideBoat, kClaimMine, kErase,
        // type_record_player_death (0xc; vftable GOG 0x63df64): the exe has no recorder left for it, a save can
        // carry one (type 10). target: the dead player (+0x08, a signed char).
        kPlayerDeath
    };
    Kind kind = kShroud;
    uint8_t player = 0;   // +0x04: the byte of g_netLocalGamePos [0x69cca8] (ENG 0x69ccf4)
    int32_t target = 0;   // +0x08: the hero (a pointer in the original; here its index), the town or mine number
    uint8_t owner = 0;    // +0x0c: the new owner
    int8_t oldOwner = 0;  // +0x0d: the hero's or the town's owner before
    uint8_t garrison = 0;  // +0x0e (hide hero): the hero left a town's garrison slot
    ShroudRecord shroud;  // kShroud: the record (player and entries)
    ShowHeroRecord show;  // kShowHero: the record (the fields above are not used)
    ShowBoatRecord boat;  // kShowBoat, kHideBoat (no locations): the record (player above)
    MoveRecord move;      // kMove, kTeleport: the record (player above)
    EraseRecord erase;    // kErase: the record (player above)
};

// The records added during play: the tail of game+0x4e7ac (m_eventRecords, after newMap's shroud and show-hero records
// that the other lists hold). GF-IO-26: the game object's block of that vector may be poisoned (save::RecordStorage: an
// earlier load's negative record count left its capacity past the block); each push_back (vector::insert GOG 0x54d120)
// at index >= the block's room then writes past it: the original's heap is corrupt from that push on (it faults at
// some later heap call). `overrun` notes the first such push; nextPlayer refuses the game at the turn's change.
struct PlayRecordList : std::vector<PlayRecord> {
    int32_t poisonRoom = -1;  // the poisoned block's room, or -1 (a sound block: pushes grow it)
    size_t before = 0;        // the vector's records ahead of these (newMap's shroud and show-hero records)
    bool overrun = false;
    void push_back(const PlayRecord& r) {
        Note();
        std::vector<PlayRecord>::push_back(r);
    }
    void push_back(PlayRecord&& r) {
        Note();
        std::vector<PlayRecord>::push_back(std::move(r));
    }

private:
    void Note() {
        if (poisonRoom >= 0 && before + size() >= size_t(poisonRoom)) overrun = true;
    }
};

// The game state town::initialize and game::claimTown read and write.
struct TownWorld {
    const game::TownConstants* constants = nullptr;
    const std::vector<game::CreatureInfo>* creatures = nullptr;  // [0x6747b0] (0x6737d0): town, growth (150)
    const std::vector<game::SpellInfo>* spells = nullptr;        // [0x687fa8] (0x686fc8): level, chance (70)
    const uint8_t* disabledSpells = nullptr;                     // game+0x4a (70 bytes)
    int32_t mapKind = 2;                                         // game+0x1f698
    const MapHeader* header = nullptr;  // mapInfo: teams (+0x0d), the victory condition (+0x30), underground (+0x1c)
    MapBody* body = nullptr;            // the cells and pH3TileVision
    int32_t mapWidth = 0, mapHeight = 0;  // globals 0x6783c8, 0x6783cc (0x6773e8, 0x6773ec)
    const std::vector<Dwelling>* dwellings = nullptr;  // game+0x4e398: owner (+0x57) and first creature (+0x04)
    std::array<PlayerTowns, 8>* players = nullptr;
    std::vector<ShroudRecord>* records = nullptr;      // game+0x4e7ac
    uint8_t currentPlayer = 0;          // [0x69ccf4] (0x69bd18)
    bool replaying = false;             // [0x696a54] (0x695a74): records are dropped
    // [0x698450] (0x697470), set by game::newMap: claimTown records the claim (game::recordClaimTown) when it is 0
    // (into playRecords, required then).
    bool newMap = true;
    std::vector<game::HeroState>* heroes = nullptr;    // game+0x21620: the armies of garrison heroes (156)
    std::vector<game::TownState>* towns = nullptr;     // game+0x21610
    // During play (ClaimTownInPlay): the records go here in order (setVisibility's too, instead of `records`).
    PlayRecordList* playRecords = nullptr;
};

// The generator bonus loops of claimTown: every dwelling owned by oldOwner or owner (0..7; its first creature, by the
// town of the creature: game::getAlignment in the first loop, the creature table in the second — the same but for
// the elementals in RoE, skipped by both) changes the dwelling bonus of its owner's towns of that type by delta.
// 0 or kNotReproduced (a creature past the table, a town list past 48 or with an index outside the towns).
int OwnerDwellingBonus(int32_t oldOwner, int32_t owner, int32_t delta, TownWorld& w);

// town::getArmy GOG 0x5c1460 cleared (armyGroup::initialize): the town's own army, or its garrison hero's. false: a
// garrison hero past the heroes.
bool ClearTownArmy(game::TownState& t, TownWorld& w);

// game::setVisibility(x, y, z, player, radius, dropRecord): for a player 0..7, the cells within radius + 0.5 (Euclidean,
// the square clipped to the map) get the bits of the players on the player's team in pH3TileVision; each changed cell
// goes into a shroud record, which is kept in records unless dropRecord, replaying, or nothing changed. false (not
// reproduced): a cell outside the visibility array.
bool SetVisibility(int32_t x, int32_t y, int32_t z, int32_t player, int32_t radius, bool dropRecord, TownWorld& w);

// checkShipyardSquare(town, x, y): a water cell (terrain 8) inside the map, on the town's level, not blocked (flag
// 0x100) and without an entrance (0x1000) other than a boat's (type 8) becomes the town's boat cell. false: no.
bool CheckShipyardSquare(game::TownState& t, int32_t x, int32_t y, const TownWorld& w);

// VictoryConditionStruct::isGrailTarget(town): the victory position (x and y: 10 bits, z: 4 bits) is the town's, or
// is all ones (any town).
bool IsGrailTarget(const MapHeader& h, const game::TownState& t);

// game::claimTown(number, owner, false, false) for a town whose owner changes from -1 (as town::initialize calls it):
// nothing if the owner stays -1; otherwise unk32 = 0, the generator bonus of the owner's dwellings is taken from the
// owner's towns (-1), the owner is set, the town's army (or its garrison hero's) is cleared, the town joins the owner's
// list, the owner sees radius 5 around it (a Tower with the lookout tower 21: 20, with the grail 26: the whole map on
// every level), and the bonus is given back to all the owner's towns (+1). 0 or kNotReproduced: the town's current
// owner is not -1, the claim would be recorded (newMap false), an owner outside -1..7, a full town list (48), a town
// index outside the vector or above 127, a list entry outside the vector, a dwelling creature outside the table, a
// garrison hero outside the heroes, or a visibility cell outside the array.
int ClaimTown(int32_t number, int32_t owner, TownWorld& w);

// initializeBuildings(town, setup) with the RNG for the second dwelling. 0 or kNotReproduced (as CreateBuilding).
int InitializeBuildings(game::TownState& t, const TownSetup& s, TownWorld& w, Random& rng);

// town::initialize GOG 0x5c0670 (setup) on (*w.towns)[index]: type and owner -1, the dwelling bonus cleared,
// claimTown(number, setup owner), the garrison (the setup's, random levels -2.. resolved by the town's creatures; or
// empty, with random troops of levels 1..4 for a neutral town), the buildings, builtIncluded, the excluded spells and
// the mage guild. 0 or kNotReproduced: a setup type outside 0..8, a random garrison level past the creature table, or
// what the called functions do not reproduce.
int InitializeTown(size_t index, const TownSetup& s, TownWorld& w, Random& rng);

// What game::processOnMapTowns uses besides the town world.
struct OnMapTowns {
    TownWorld world;                                      // towns, cells, header, ... as above
    const std::vector<TownSetup>* setups = nullptr;       // game+0x94
    std::array<game::NameIndex, game::kTownTypeCount>* names = nullptr;  // 0x6971f0 (0x696210)
    const std::vector<const char*>* townNames = nullptr;  // 0x6a60b0 (0x6a50c8): townname.txt, 16 per town type
    Random* rng = nullptr;
    // game::convertObject GOG 0x4c9990 (H3Main::RefreshMapItemAppearance, h3/map/h3m_random.h) of the cell with this
    // index; the caller sets it (newMap: map::RefreshMapItemAppearance).
    std::function<void(size_t cell)> refresh;
    // The memory under the town prototype (a stack local of processOnMapTowns): the fields town::town does not set
    // come from it into the towns the vector gains.
    game::TownState prototypeMemory;
};

// game::processOnMapTowns: the 9 name pools made full again, the town vector resized to the number of setups with
// town::town prototypes (VC6 insert/erase: the kept towns are unchanged), then every cell of type 98 (town) or 77
// (random town) with the entrance flag, level by level, row by row: the town of the cell's setup gets x, y, z and its
// number, a random town becomes type 98 with the setup's type as subtype (refresh), the name (the setup's custom name,
// or a random unused one of the type's pool, another random type while the pool is empty), town::initialize, refresh.
// 0 or kNotReproduced: a setup index outside the vector, every name pool empty (the original loops forever), a setup
// type outside 0..8, or what InitializeTown does not reproduce.
int ProcessOnMapTowns(OnMapTowns& c);

}  // namespace h3::map
