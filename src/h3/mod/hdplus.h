#pragma once
// The part of HD+ (HD Mod's module behind `<HD+> = 1`, HD_SOD.dll) that stands behind SoD_SP's options CombatObstacles,
// OriginalRNG, CreaturesSplit, CloneBug and BerserkAI: with one of them on in single player SoD_SP runs the original
// code, otherwise HD+'s handler runs (re/notes/hd_mod.md "HD+ behind SoD_SP's options"); and HdPlus, what HD+ changes whatever they say.
// Here too: whose data its hints and windows show (Options::Hd::plus, "HD+: the town and the other windows").
#include <cstdint>
#include <string>

#include "h3/core/random.h"
#include "h3/mod/options.h"

namespace h3::mod {

// HD+'s handlers are there: behind SoD_SP's gates with that group on in the game (the stand's runs without HD+ keep
// `hdPlus` off), or HD Mod alone, whose `<HD+> = 1` puts the same hooks in with nothing before them.
inline bool HdPlusBehind() { return SodSpLoaded() ? Current().sodsp.hdPlus : Current().hd.plus; }
// HD+'s handler runs in place of the original code that `option` restores: SoD_SP's gates let it through with the option
// off, and in a multiplayer game (remote or hot seat) whatever the option says; without SoD_SP it always runs.
inline bool HdPlusInPlaceOf(bool Options::SodSp::*option) {
    return HdPlusBehind() && (!SodSp(option) || Multiplayer());
}

// `<HD+> = 1` (Options::Hd::plus): the handlers of HD+, HD.TE and wzx_HW without an option of their own
// (re/notes/hd_mod.md "Block C7"). The rows are listed at each use with the site's address.
inline bool HdPlus() { return Current().hd.plus; }


// wzx_HW's call hook 0x475b19 (HW_SOD.dll 0x10004de0) on resetRound's log line: the text and " {(n)}", the round's
// number from 1, built in a 32-byte buffer that runs over into the number's own when the text is long (the English line
// has 32 characters: "The next round of combat begins 2" is what HD shows, "... 1010)}" from the 10th round).
std::string RoundLine(const std::string& text, int32_t turnNumber);

// HD+'s random numbers: the C runtime's generator of HD_SOD.dll (the same formula as the game's, a state of its own).
// Seeded by every battle (SeedBattle).
Random& HdPlusStream();

// random 0x50c7c0 as HD+'s HiHook (0x010988f0) answers it for the calls that only choose sounds, idle animations and the
// bolts' shapes: from its own stream, so the game's is not moved by what is shown. The sites (ENG): combatManager::open's
// music 0x462c3a (and, without SoD_SP, its opening sample 0x4626cf), resetCycleTimers 0x4798ac and its copies in processMoveThenAttack 0x47847d and processNextAction
// 0x4789db, 0x478b4f, 0x478c59, 0x478d2b, 0x4794a6 (not the copies after a retreat, a surrender and a lost player),
// iconWidget's frames 0x4eb256, 0x4eb3cc, setMusicVolume 0x5998f8, the bolts 0x5a570c, 0x5a5788, 0x5a61f2, 0x5a6262,
// 0x5a6283, 0x5a62aa. SoD_SP's gate (LoHook 0x1000a1d0) is the option CombatObstacles.
inline Random& ShownStream(Random& game) {
    if (Random::shown) return *Random::shown;  // a recorded game
    return HdPlusInPlaceOf(&Options::SodSp::combatObstacles) ? HdPlusStream() : game;
}
// The opening sound's draw in combatManager::open (0x4626cf) is HD+'s 18th site. SoD_SP's hook there (0x1000ffd0) makes the
// call itself, in every state of CombatObstacles, so HD+ no longer knows the site: its own stream only without SoD_SP.
inline Random& OpeningSoundStream(Random& game) {
    return HdPlusBehind() && !Current().sodsp.loaded ? HdPlusStream() : game;
}
// rand 0x61842c (HD+'s 0x01098870): only safeRandom's call 0x50b3df. SoD_SP's gate (LoHook 0x1000a5c0): OriginalRNG.
inline Random& SafeStream(Random& game) {
    if (Random::shown) return *Random::shown;
    return HdPlusInPlaceOf(&Options::SodSp::originalRng) ? HdPlusStream() : game;
}

// The map's part of HD+'s seeds (0x01089ac0): the map name's whole dwords and the map's size, xored.
uint32_t MapSeedPart(const std::string& mapName, int32_t mapSize);
// The seed of a creature bank's battle (sRand's call 0x4abba9, SoD_SP's gate 0x1000a6a0: OriginalRNG) and of a wandering
// monster's (0x4ac2d6, gate 0x1000a350: CreaturesSplit): HD+ (0x01089c20) mixes the map's part in.
uint32_t PlaceSeed(uint32_t seed, bool Options::SodSp::*option, const std::string& mapName, int32_t mapSize);
// The same handler's first act: the defending player is the defending hero's owner. The original takes the town's: a
// player's hero in an ally's town was fought by the computers' quick calculation, without a battle.
int32_t DefendingPlayer(int32_t rightPlayer, bool hero, int32_t heroOwner);
// advManager::doCombat's entry (HD+'s 0x01089da0 between SoD_SP's 0x1000a2b0 and 0x1000dde0): a battle without a seed
// (-1) gets one of its place and seeds the game's stream with it, unless OriginalRNG is on (single player or not); HD+'s
// own stream starts from the seed in every battle. Returns the seed the original goes on with; `seeded`: the game's
// stream was seeded.
int32_t SeedBattle(int32_t seed, int32_t x, int32_t y, int32_t z, const std::string& mapName, int32_t mapSize,
                   Random& game, bool& seeded);

// HD+'s own windows and texts (Options::Hd::plus): the player whose data they show, the one watched at this computer in
// place of the player in turn.
inline int ShownPlayer(int inTurn, int watched) { return Current().hd.plus ? watched : inTurn; }

// The network's waits (HD.TE's data patches at 0x55521b, 0x5555b9, 0x555626 and 0x578e43: the signed jumps after the
// comparisons made unsigned): the milliseconds since `then`. The original counts them signed, so a wait lasts for good
// once the clock is 2^31 ms past a time that was never set.
inline int64_t NetWaited(uint32_t now, uint32_t then) {
    return HdPlus() ? int64_t(now - then) : int64_t(int32_t(now - then));
}
// Whether such a wait of `intervalMs` goes on after `elapsedMs`.
inline bool WaitsStill(uint32_t elapsedMs, uint32_t intervalMs) { return NetWaited(elapsedMs, 0) < int64_t(intervalMs); }

}  // namespace h3::mod
