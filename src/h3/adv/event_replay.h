#pragma once
// The replay of the recorded events (the adventure options' Replay: what the other players did since the local
// player's last turn). Reference is the original English GOG exe (ENG HD addresses in parentheses); ported from
// homm3-decomp's source (src/event_record.cpp), proven by the diff test of the end-to-end games
// (tests/difftest/diff_object_visit.cpp: Diff_E2E_AiDays / Diff_E2E_HumanDays end each game with the image's
// game::playRecordedEvents against ours, the screen calls patched at their entries):
//  - game::playRecordedEvents 0x49d7a0 (0x49d410), game::replayAvailable 0x49da70 (0x49d6e0), the file's static
//    setPlayer (inlined into the replays);
//  - the replay and undo of each record class: type_record_move_hero 0x49a7c0 / 0x49a910, type_record_teleport
//    0x49a9c0 (its undo is move_hero's), type_record_claim_mine 0x49ab40 / 0x49abc0, type_record_claim_town 0x49ac20 /
//    0x49aca0, type_record_hide_boat 0x49ae80 / 0x49aed0, type_record_show_boat 0x49b040 / 0x49b100,
//    type_record_erase 0x49b280 / 0x49b370, type_record_hide_hero 0x49b570 / 0x49b680, type_record_show_hero
//    0x49b800 / 0x49b960, type_record_player_death 0x49bab0 (its undo is the base's empty one), type_record_shroud
//    0x49be60 / 0x49bf20.
// The records are the game's (game+0x4e7ac) in the shared model's order: newMap's shroud records, its show-hero
// records, then the play records (map::NewMapGame). A player-death record is never created by the exe (no recorder
// is left in it); a save can carry one (map::PlayRecord::kPlayerDeath): its replay is the "player defeated" dialog.
// Not modelled: the screen (completeDraw, updateScreen, the walk frames, the dialogs) goes to the host's callbacks;
// network play.
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "h3/adv/adv_spells.h"
#include "h3/adv/adv_step.h"
#include "h3/game/victory.h"
#include "h3/map/newmap.h"

namespace h3::adv {

// The input messages playRecordedEvents tells apart (message::m_id).
enum ReplayMessage : int32_t {
    kMessageNone = 0, kMessageKeyDown = 1, kMessageLeftButtonDown = 8, kMessageRightButtonDown = 0x20,
    kMessageWidget = 0x200
};
constexpr int32_t kKeyEscape = 1;  // the Esc key's code in a KEY_DOWN message

// What the replay reads besides the records.
struct ReplayWorld {
    AdvStepWorld* step = nullptr;      // context (the game, the search world, advManager), own (the local player),
                                       // animateMove (the walk frames)
    AdvSpellWorld* spells = nullptr;   // teleportTo
    game::VictoryContext* victory = nullptr;  // claimMine's flagged-mine check (checkEndGame)
    const std::vector<game::ObjectTypeTraits>* objectTypes = nullptr;  // eraseObj's setupAdjacentMons
    int32_t walkSpeed = 0;             // g_config.m_walkSpeed[0] [0x698758] (ENG 0x6987a8): at most 4 while replaying
    // advManager::completeDraw(0) and updateScreen(0, 0): the host's screen (counted).
    std::function<void()> screen;
    int screens = 0;
    // type_record_player_death's normalDialog(the "player defeated" text of the player (genrltxt.txt 6 with its
    // name), 1, -1, -1, 10, player, -1, -1, -1, 5000, -1, 0). Unset: nothing.
    std::function<void(int32_t player, const std::string& text)> playerDefeated;
    // inputManager::getEvent after each record: the message's id (kMessageNone: none). Unset: none.
    std::function<int32_t()> getEvent;
    // Set by PlayRecordedEvents: an input stopped the replay's drawing.
    bool interrupted = false;
    // The key code (message::m_subtype) of the message getEvent returned last; read only by HD.SoD's replay
    // (mod::SodReplay), which stops on Esc alone. Unset: 0.
    std::function<int32_t()> eventKey;
    // process1WindowsMessage for any other message (HD.SoD's replay: after every poll while not interrupted). Unset:
    // nothing.
    std::function<void()> processMessage;
    // HD's replay of the player's own turn (HD_SOD 0x01049f80, Options::Hd::replayOwnTurn): HD.SoD's body, but the records
    // of the local player are the drawn ones.
    bool ownTurn = false;
    const char* failed = nullptr;      // what refused
};

// The player byte (+0x04) of the record at index i of the game's records (shroud, show-hero, play records).
size_t RecordCount(const map::NewMapGame& g);
uint8_t RecordPlayer(const map::NewMapGame& g, size_t i);

// The replay (draw: the changes drawn for the local player) and the undo of the record at index i. 0 or
// kNotReproduced (w.failed).
int ReplayRecord(ReplayWorld& w, size_t i, bool draw);
int UndoRecord(ReplayWorld& w, size_t i);

// type_record_player_death::replay GOG 0x49bab0 (draw): with draw the defeat dialog of the player.
void ReplayPlayerDeath(ReplayWorld& w, int32_t player, bool draw);

// game::playRecordedEvents GOG 0x49d7a0: the current player's hero (or town; else its first hero, else its first
// town) kept, every record undone from the last to the first (recordings off), the screen; then each record replayed
// in order, drawn while not interrupted and not the local player's own, with the walk speed at most 4 and no blackout
// of the computers; a key or button press (or a widget message) after a record stops the drawing, other messages are
// processed; then the recordings on, the drawing on, the local player again, the hero's (then the town's) context,
// the walk speed and blackout back (blackout as 0 or 1), the screen. 0 or kNotReproduced (w.failed; the game is then
// partly changed).
int PlayRecordedEvents(ReplayWorld& w);

// game::replayAvailable GOG 0x49da70: a record of another player than the local one (localPlayer).
bool ReplayAvailable(const map::NewMapGame& g, int32_t localPlayer);

}  // namespace h3::adv
