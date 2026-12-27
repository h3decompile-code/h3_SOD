#pragma once
// SoD_SP's save data (re/notes/hd-logic-specs.md 3, "SoD_SP save: the decision and the event" and "SoD_SP save / load
// format"): SoD_SP 1.19.3.x keeps its per-game state (the map's option locks and features, the quick-spell slots,
// FindMe, its save version) in an ordinary global timed event appended as the last element of the list, its text the
// base64 of the base64 of the base64 of a 96-byte blob; a game it decides to save "extended" gets header version 0x1f
// and dword sign / mine / garrison counts. Nothing is written after the game's records. Active only with
// rules.sodsp loaded (mod::SodSpLoaded()); the plain game writes and reads as the original.
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "h3/map/h3m_events.h"
#include "h3/mod/sodsp_state.h"

namespace h3::save {

struct SaveGameState;

// FUN_10017be0: base64 with the alphabet A-Za-z0-9+/, '=' padding, a '\n' after every 72 output characters of full
// groups and one at the end unless the count of characters since the last '\n' is 0.
std::string SodSpBase64Encode(const uint8_t* data, size_t size);
// FUN_10017d40: the characters outside the alphabet are skipped, '=' counts as a character of value 0; the count of
// counted characters must be a non-zero multiple of 4; a group with one '=' ends the data after its second byte, with
// two after its first, with more fails. false: refused (out untouched).
bool SodSpBase64Decode(const uint8_t* data, size_t size, std::vector<uint8_t>& out);
// FUN_10017ec0 / FUN_10017f70: three rounds.
std::string SodSpBase64x3Encode(const uint8_t* data, size_t size);
bool SodSpBase64x3Decode(const uint8_t* data, size_t size, std::vector<uint8_t>& out);

// The save blob (FUN_1001a760's prefill and FUN_1001b420). Draws SoD_SP's rand (mod::SodSpRand): the 40 lock noises
// (each redrawn while above 0x7fd4), the 11 feature noises, byte 0, byte 5. combatManager: the address the quick-spell
// slots' targets are relative to (the exe's g_combatManager [0x699420]; the stand passes the image's).
inline constexpr size_t kSodSpBlobSize = 0x60;
inline constexpr int32_t kSodSpSaveVersion = 0x1229ab;
inline constexpr int32_t kSodSpHeaderVersion = 0x1f;  // the extended save's map header version (NewSMapHeader::save)
std::array<uint8_t, kSodSpBlobSize> SodSpSaveBlob(const mod::SodSpSession& s, uint32_t combatManager);

// The game's combat manager address for the blob's quick-spell targets (test switch: the HD stand sets the image's).
uint32_t& SodSpCombatManagerAddress();

// FUN_1001a6e0: the last timed event is SoD_SP's (no players, humans, computers or first day; period 0, or 0x493 and
// above with the signature as its resources' C string; a non-empty text).
bool IsSodSpEvent(const std::vector<map::TimedEvent>& events);
// Its text decoded and without the random noise SoD_SP writes around its options and features anew at every load: for comparing
// states only (the recorder's check sums, the stands), never for a file. Nothing changes without that event.
void StripSodSpNoise(std::vector<map::TimedEvent>& events);
// The whole entry taken out: a new game has none before its first save or load, with the same rules.
void DropSodSpEvent(std::vector<map::TimedEvent>& events);
// What two equal games can differ in is taken out before their states are compared: that entry, and what a hero off its cell (the current one
// while it can walk) stood on when it was put down last: nothing reads it, and it is written anew when the hero is put down.
void DropNoState(SaveGameState& s);
// The event FUN_1001a760 appends: the encoded blob, the signature (strncpy into the 28 resource bytes), period 0x4a6.
map::TimedEvent SodSpEvent(const std::string& text);

// SoD_SP's HiHook on game::save's entry (handler SoD_SP.dll 0x1001c670) on s before the original save: the plain / extended decision,
// SoD_SP's event dropped and appended (draws SoD_SP's rand), and with the extended format NewSMapHeader::save's 0x1f
// and the dword pool counts. Changes the session (extended, saveVersion) as the DLL's globals.
void SodSpPrepareSave(SaveGameState& s, mod::SodSpSession& session);
// The live game's events as the image has them after the earlier saves of this game: s's list with the session's
// model applied (liveDropped, liveEvents). SodSpPrepareSave starts with it; the tests compare a whole game with it.
void SodSpApplyLiveEvents(SaveGameState& s, const mod::SodSpSession& session);

// NewfullMap::load's HiHook (0x4fe541, handler 0x1001ae80): SoD_SP's event decoded after the timed events are read.
struct SodSpLoadedEvent {
    bool valid = false;
    int32_t version = 0;
    std::vector<uint8_t> features, locks;  // the first min(n, 11) / min(n, 40) bytes, raw
    bool hasQuickSpells = false;
    std::array<uint8_t, 30> quickSpells{};
    bool hasFindMe = false;
    int8_t findMe = 0;
};
SodSpLoadedEvent SodSpDecodeEvent(const std::vector<map::TimedEvent>& events);
// The decoded event into the session (version, features & 1, locks % 3, the quick-spell slots against
// combatManager, FindMe % 3) and the locked options into ours (option[i] := lock[i] where not 2: the options we have,
// mod::SodSpOptionField). HeroFusion's traits byte follows a lock of option 37 (the option itself is A6's).
void SodSpApplyLoadedEvent(const SodSpLoadedEvent& e, mod::SodSpSession& session, mod::Options::SodSp& options,
                           uint32_t combatManager);
// game::load with SoD_SP loaded, after the read: the header's 0x1f into the session's extended flag (HiHook 0x4bcb59)
// and the decoded event (HiHook 0x4fe541) into the session and mod::Current().
void SodSpAfterLoad(const SaveGameState& s);

}  // namespace h3::save
