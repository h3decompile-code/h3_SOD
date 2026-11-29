#pragma once
// Combination artifacts on a hero: the parts check, assembling and disassembling, and the offer the hero screen makes
// after an artifact is put on. Reference is the original English GOG exe (GOG addresses; the ENG HD ones in
// parentheses); ported from homm3-decomp's source (src/hero.cpp) and checked against the instructions and the diff
// test Diff_HeroCombinations (tests/difftest/diff_hero_skills.cpp):
//  - hero::hasCombinationArtifactComponents 0x4dbe80 (0x4dc0f0);
//  - hero::assembleCombinationArtifact 0x4dbf30 (0x4dc1a0), hero::disassembleCombinationArtifact 0x4dc070
//    (0x4dc2e0), both through hero::removeArtifact(slot) and hero::equipArtifact (h3/game/hero_level.h,
//    hero_state.h);
//  - hero::offerCombinationArtifactAssembly 0x4dc100 (0x4dc370): the question is normalDialog 0x4f6570 with
//    genrltxt.txt line 733 formatted with the combination's name; the answer is the window manager's return
//    ([0x699280] + 0x38, 0x7805 accepts).
#include <cstdint>
#include <functional>
#include <optional>

#include "h3/game/hero_state.h"

namespace h3::game {

// hero::hasCombinationArtifactComponents GOG 0x4dbe80 (combo): the combination's parts minus the artifacts in the 19
// body slots is empty. nullopt: a body artifact other than -1 outside 0..143 (std::bitset::set throws). combo: 0..11.
std::optional<bool> HasCombinationParts(const HeroState& h, int combo, const HeroTables& t);

// hero::assembleCombinationArtifact GOG 0x4dbf30 (combo, slot): the parts set of the combination; a slot other than -1
// loses its artifact first (taken out of the set, hero::removeArtifact); then from slot 18 down, while parts remain, a
// slot holding a remaining part loses it; then the combination artifact is put on the first slot that takes it
// (equipArtifact(-1); its result is returned). nullopt (not reproduced; the hero may be partly changed): a removed
// artifact outside 0..143, or parts still missing below slot 0 (the original reads before the body slots).
std::optional<bool> AssembleCombination(HeroState& h, int combo, int slot, const HeroTables& t, const HeroWorld& w);

// hero::disassembleCombinationArtifact GOG 0x4dc070 (slot): the slot's combination artifact is removed and each of its
// parts (in id order) put on the first slot that takes it (equipArtifact(-1)); a part no slot takes is lost. false (not
// reproduced): the slot's artifact is not a combination or outside 0..143.
bool DisassembleCombination(HeroState& h, int slot, const HeroTables& t, const HeroWorld& w);

// hero::offerCombinationArtifactAssembly(slot) with the owner's assembled-combination bits (playerData +0xe8, a
// bitset<12>): a combination artifact in the slot sets its own bit; else a part of a combination whose bit is clear
// and whose parts the hero all wears sets the bit and asks (ask(combination artifact)); a yes assembles it in place of
// the slot. 0, or kOfferNotReproduced: a combination number outside 0..11 (bitset throws), a body artifact outside
// 0..143 (with -1 empty), the slot's artifact outside 0..143, or what AssembleCombination does not reproduce.
constexpr int kOfferNotReproduced = -1;
int OfferCombinationAssembly(HeroState& h, int slot, uint32_t& combinationBits, const std::function<bool(int32_t)>& ask,
                             const HeroTables& t, const HeroWorld& w);

}  // namespace h3::game
