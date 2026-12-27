#pragma once
// SoD_SP's movement records (re/notes/hd_mod.md, "SoD_SP's movement records"). With the pack loaded SoD_SP keeps two
// numbers in every hero record, in the unused second dwords of the catapult's and the spellbook's artifact slots:
// +0x1b1 (bodyArtifacts[16].extra) the land maximum and +0x1b9 (bodyArtifacts[17].extra) the sea maximum of the day.
// Its hooks write them whatever the options (hero::initialize, game::nextPlayer's refills, the stables) and two options
// read them: AdmiralBugFix (boarding and landing with the Admiral's Hat) and MovementBugs (game::nextPlayer's heroes
// without an owner, hero::deallocate in a boat). Off (the pack not loaded): nothing is written.
#include <cstdint>
#include <optional>
#include <vector>

#include "h3/game/hero_state.h"

namespace h3::mod {

inline int32_t& LandRecord(game::HeroState& h) { return h.bodyArtifacts[16].extra; }  // +0x1b1
inline int32_t& SeaRecord(game::HeroState& h) { return h.bodyArtifacts[17].extra; }   // +0x1b9

// hero::initialize(setup)'s movement (LoHook 0x4d91c5, handler 0x10015230): the land record is the movement just set
// (getMobility of the hero's boat state), the sea record getMobility(sea) with the hat's and necklace's bonus.
// false: getMobility not reproduced.
bool RecordAfterInitialize(game::HeroState& h, int32_t current, const game::HeroTables& t, const game::HeroWorld& w);

// game::nextPlayer's refill of a hero of the new player, its tavern heroes and its towns' garrison heroes (LoHooks
// 0x4c70b0, 0x4c7103, 0x4c717b, handler 0x10015300): the movement just set is the record of the hero's element, the
// other one is getMobility of it.
bool RecordAfterRefill(game::HeroState& h, int32_t current, const game::HeroTables& t, const game::HeroWorld& w);

// game::nextPlayer after the refills (LoHook 0x4c7196, handler 0x10015400): every hero without an owner gets both
// records, and with MovementBugs its movement and maximum the land record.
bool RecordUnownedHeroes(std::vector<game::HeroState>& heroes, const game::HeroTables& t, const game::HeroWorld& w);

// The stables (advManager::doEventStables LoHook 0x4a5d32, handler 0x10015760; town::applySpecialBuildingEffect's
// Castle stables LoHook 0x5bddde, handler 0x10015830), the stables flag already set: the land record grows by the
// bonus (from getMobility(land) when it is below 1). Returns whether the maximum movement gets the bonus (not in a
// boat: the handler skips the load of the bonus for the maximum; the points still get it). nullopt: getMobility.
std::optional<bool> RecordStables(game::HeroState& h, int32_t stablesBonus, const game::HeroTables& t,
                                  const game::HeroWorld& w);

// advManager::doEventBoat (LoHook 0x4a0cfb, handler 0x10015520) and doEventAnchor (LoHook 0x49e334, handler
// 0x100155c0) with the Admiral's Hat: the movement's new share is multiplier * movement / divisor (boarding: the new
// sea maximum over the old land maximum; landing: the new land maximum over the old sea maximum). With
// AdmiralBugFix the records stand for the maxima (a record below 1 takes the value first).
void AdmiralShare(game::HeroState& h, bool boarding, int32_t& multiplier, int32_t& divisor);

// SoD_SP's refreshes of the maximum movement (hero +0x49) after events that change it, with the pack loaded (no
// option; single player and multiplayer alike): maxMovement = getMobility(sea), sea -1 for the hero's boat state
// (hero::getMobility() 0x4e5000), 0 land, 1 sea. Sites: doEventAnchor's landing without the Admiral's Hat (LoHook
// 0x49e340, land), doEventHero (HiHook 0x4a2470: the met hero of the visitor's owner, a human visit), doEvent after
// dispatchEvent (LoHook 0x4aa76b), town::view (LoHook 0x5be69a). Returns false when getMobility is not reproduced; does
// nothing when the pack is not loaded.
bool RefreshMaxMovement(game::HeroState& h, int sea, const game::HeroTables& t, const game::HeroWorld& w);

// FUN_10004ba0: every hero of the list (g_currentPlayer's heroes; getHero: -1 none, any other id read unchecked) that
// is in a boat gets maxMovement = getMobility(1). The Lighthouse's claim (LoHook 0x4a9173, a human visit) and
// town::createBuilding's Castle lighthouse (HiHook 0x5bed30). false: an id past the heroes or getMobility.
bool RefreshBoatHeroesMax(std::vector<game::HeroState>& heroes, const int32_t* ids, size_t count,
                          const game::HeroTables& t, const game::HeroWorld& w);

// hero::deallocate of a hero in a boat (LoHook 0x4da26b, handler 0x10015900): with MovementBugs the movement becomes
// land record * movement / sea record. false: a sea record of 0 (the handler divides by it).
bool DeallocateInBoat(game::HeroState& h);

}  // namespace h3::mod
