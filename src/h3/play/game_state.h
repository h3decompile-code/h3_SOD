#pragma once
// The one game state of a running game (the integration block, 2026-10-27).
//
// map::NewMapGame is the model every ported subsystem already shares: newMap fills it; the adventure turn and the AI
// (h3/adv/ai_*), the objects' visits, the towns, the heroes' mechanics, the calendar (new_day, new_week), victory and
// loss read and write it. What game::save and game::load hold besides it is kept here as the save's own record
// (save::SaveGameState), so that one GameState is the whole game:
//  - `game`: the shared model (each field documented in h3/map/newmap.h);
//  - `rest`: the fields of the saved game the shared model does not own yet (SGameSetupOptions but the town types,
//    first heroes, difficulty, handicaps and bonuses; the campaign record but its two indices; the save name; game+0x1f454, +0x1f4d4, +0x1f644,
//    the cheater flag; the bytes of playerData the model does not hold; the quests' and boats' extra bits; the empty
//    vectors' buffer flags; the HD Mod / SoD_SP blocks). Everything else in `rest` is overwritten from `game` by
//    ToSaveState — the list of what the model owns is ToSaveState itself.
//  - the session's globals game::save and game::load read or write (the current player, [0x69955c]).
//
// ToSaveState / FromSaveState convert at the save's boundary; LoadIntoState / SaveFromState are game::load and
// game::save on the shared state.
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

#include "h3/game/victory.h"
#include "h3/map/newmap.h"
#include "h3/map/player_record.h"
#include "h3/res/loader.h"
#include "h3/save/load_game.h"
#include "h3/save/save_game.h"

namespace h3::play {

struct GameState {
    map::NewMapGame game;
    save::SaveGameState rest;
    int32_t currentPlayer = 0;  // [0x69ccf4] (0x69bd18)
    uint8_t g69955c = 0;        // u8 [0x69955c] (0x698584)
    // The end of the game as a turn's victory and loss checks left it (game::EndGameState: g_gameOver,
    // defeatedAllPlayers, g_normalVictory); kept by ~AiTurn so that the game's host sees how it ended.
    int32_t gameOver = 0;
    int32_t defeatedAllPlayers = 0;
    uint8_t normalVictory = 0;
};

// After game::newMap: the seer huts' and boats' extra bits (save::SaveExtras) as the objects' constructors leave them
// (0), one per object of the new map.
void ResetObjectExtras(GameState& st);

// GF-IO-26: after game::newMap, the records it pushed into m_eventRecords (clearEventRecords keeps the block: the shroud
// and show-hero records) against the game object's block (rest.recordStorage); the play records learn the block's state.
// kNotReproduced: the block is poisoned (an earlier load's negative record count) and newMap pushed past its room - the
// original's heap is corrupt from there on.
int NewMapRecords(GameState& st);

// playerData (0x168) as the shared model holds it: PlayerState (h3m_random.h), PlayerTowns (town_setup.h) and the
// visits' fields (VisitState::Player): written over the record's bytes (the others stay).
void PutPlayerRecord(const map::PlayerState& p, const map::PlayerTowns& t, const adv::VisitState::Player& v,
                     std::array<uint8_t, 0x168>& raw);
void GetPlayerRecord(const std::array<uint8_t, 0x168>& raw, map::PlayerState& p, map::PlayerTowns& t,
                     adv::VisitState::Player& v);

// The state's eight records (`rest`'s playerData bytes with the model's fields over them, PutPlayerRecord) as the
// process's record source and sink (map/player_record.h) while it lives; the previous ones back after. Game::Setup
// registers the same for play; newMap and the campaign's placement use this one (ADV-F10a: a 49th town or a ninth
// hero of one colour appends over the record's next bytes, as the lobby's playerData::init left them).
class ScopedStateRecords {
public:
    explicit ScopedStateRecords(GameState& st);
    ~ScopedStateRecords();
    ScopedStateRecords(const ScopedStateRecords&) = delete;
    ScopedStateRecords& operator=(const ScopedStateRecords&) = delete;

private:
    map::PlayerRecordSource savedSource_;
    map::PlayerRecordSink savedSink_;
};

// The saved game of the state: `rest` with every field the shared model owns written from `game` (the event records
// in their order: newMap's shroud records, its show-hero records, then the play records). false: a record names a
// hero or boat outside the lists (the original reads through its pointer; not reproduced).
bool ToSaveState(const GameState& st, save::SaveGameState& s);

// The other way: the shared model's fields from a saved game (every event record becomes a play record), `rest` :=
// s. The session's state game::load rebuilds (the shipyards, the terrain statistics, the human flags) comes from the
// load's context. false: a record the play-record model does not hold (a player death record, a record whose hero or
// boat is not in the lists).
bool FromSaveState(const save::SaveGameState& s, const save::LoadContext* loaded, GameState& st);

// game::m_setup (SGameSetupOptions, game+0x1f6a0): the lobby edits the game's own setup options in the original and
// game::newMap reads them there. The lobby's copy (ui::menu::LobbyGame::setup) becomes the game's: the raw record
// (rest.setupOptions) and the fields the shared model keeps of it (the handicaps, the towns chosen, the first heroes,
// the difficulty, the starting bonuses), as FromSaveState reads them.
void SetSetupOptions(GameState& st, const std::array<uint8_t, 0x1cc>& setup);

// What game::setupOrigData GOG 0x4bf1a0 leaves in the game outside NewMapGame (map::ApplyOrigData writes those):
// game+0x1f454, the name at +0x1f4d5 (strncpy of genrltxt line 12: zeros after it), the grail's finder (the saved byte
// of [0x69955c]), isCheater, the low bytes of the dwords at +0x1f644. gameWon [0x69956c] and advManager +0x20c are
// not held by the state (the adventure's session starts with the latter 0).
void ApplyOrigData(const map::OrigData& d, GameState& st);

// g_grailOwner GOG 0x69950c as the score reads it (getBaseMapScore 0x4f3e30): an int the state keeps as its byte
// (game::load's readValue<char>, setupOrigData's -1, processSearch's g_netLocalGamePos): sign-extended.
inline int32_t GrailOwner(const GameState& st) { return int32_t(int8_t(st.g69955c)); }

// The death countdowns a turn's checks changed (EndGameState::deathCountDown) back into playerData +0x3d of the
// saved game's records (the shared model does not own the byte yet).
void KeepDeathCountdowns(GameState& st, const game::EndGameState& es);

// What NewfullMap::loadMapObjects (GOG 0x504b70) sets up besides the saved data: the library's index of the loaded
// templates (rebuildObjectTypeIndex; setObjectType finds templates through it) and the templates' sprites
// (ResourceManager::GetSprite). Null: not set up.
// not called here: NewfullMap::loadObjectType GOG 0x503f00 and loadObject GOG 0x5036d0 — the reads are
// save::ReadFullMap's (save_read.cpp: LoadObjectType, LoadObject), run inside LoadGame before AfterLoad.
// not called here: random GOG 0x50b230 - loadMapObjects' random(0, 255) draws are src/app/new_game's (GOG 0x504fda).
struct MapResources {
    map::ObjectLibrary* library = nullptr;
    res::ResourceContext* sprites = nullptr;
};

// game::load of a saved file (gzip) into the state: LoadGameFile on the state's saved game, then FromSaveState, then
// the map's resources. The result of LoadGameFile (0, −1, kNotReproduced), or kNotReproduced when FromSaveState or
// the sprites refuse.
// A load that fails (-1) leaves the state as it was; `partial` (optional) then gets the saved game as the read left
// it (GF-IO-27: the original's game object after its failed game::load, for GoOnAfterFailedLoad).
int LoadIntoState(const uint8_t* file, size_t size, GameState& st, save::LoadContext& ctx, const MapResources& mr = {},
                  save::SaveGameState* partial = nullptr);

// The same from a saved game's plain (decompressed) data: LoadGame instead of LoadGameFile.
int LoadSaveData(const uint8_t* data, size_t size, GameState& st, save::LoadContext& ctx, const MapResources& mr = {},
                 save::SaveGameState* partial = nullptr);

// GF-IO-27: game::loadGame (GOG 0x4bf330) ignores game::load's result, so after a load that failed (-1) the game goes
// on with what the read left in the game object. The partial saved game into the state: FromSaveState and the map's
// resources as after a whole load, but game::load returned before its tail - setupShipyards, setupAdjacentMons and
// aiExamineMap did not run - so the players' shipyards and the terrain statistics stay the previous game's. 0, or
// kNotReproduced when FromSaveState or the sprites refuse.
int GoOnAfterFailedLoad(const save::SaveGameState& partial, const save::LoadContext& ctx, GameState& st,
                        const MapResources& mr = {});

// NewfullMap::loadMapObjects' sprites: ResourceManager::GetSprite of every template's DEF, then the DEFs held before
// released (old: the list before the load; a NULL entry is refused — the original disposes through it).
int LoadTemplateSprites(map::MapObjects& o, const std::vector<res::Def*>& old, res::ResourceContext& rc,
                        const std::function<void()>& progress = {});

// game::save of the state through f. The result of SaveGame, or kNotReproduced when ToSaveState refuses.
int SaveFromState(const GameState& st, save::SaveFile& f);

}  // namespace h3::play
