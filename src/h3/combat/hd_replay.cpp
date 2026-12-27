#include "h3/combat/hd_replay.h"

#include <algorithm>

#include "h3/adv/object_visit.h"

namespace h3::combat {
namespace {
constexpr size_t kGold = 6;  // the resource +0xb4 of the player's record
}

HdReplayRule HdReplayFor(const HdQuickFinish& sides, bool multiplayer, bool quickCombat) {
    const bool againstComputer = (sides.mine || sides.mineHero != 0) && !sides.otherHuman;
    HdReplayRule r;
    r.offered = againstComputer && (!multiplayer || quickCombat);
    r.repeats = r.offered && !multiplayer;
    return r;
}

void HdReplaySides(const HdDoCombatInput& in, HdQuickFinish& sides) {
    HdDoCombatEntry(in, sides);
    // HD's handler of the replay knows the right player without a hero too (a garrison, a town).
    if (in.rightPlayer == -1 || in.rightPlayer == in.localPlayer || sides.otherHero != 0) return;
    sides.other = true;
    sides.otherPlayer = in.rightPlayer;
    sides.otherHuman = in.human[size_t(in.rightPlayer & (game::kPlayerCount - 1))] != 0;
}

bool HdHumansFightOnScreen(const HdQuickFinish& sides) {
    // The computer's hero against another human's garrison (a hot seat game): nobody is "mine", the left hero is the other.
    const bool othersGarrison = !sides.mine && sides.otherHero != 0;
    return sides.otherHuman || othersGarrison;
}

HdBattleSnapshot::HdBattleSnapshot(const game::HeroState* left, const game::HeroState* right, const AiArmy& rightArmy,
                                   const map::NewMapGame& g) {
    if (left) left_ = *left;
    if (right) right_ = *right;
    for (size_t k = 0; k < types_.size(); ++k) types_[k] = rightArmy.types[k], counts_[k] = rightArmy.counts[k];
    for (size_t p = 0; p < gold_.size(); ++p) gold_[p] = g.players[p].resources[kGold];
}

void HdBattleSnapshot::RestoreHero(game::HeroState& h, const game::HeroState& before) {
    std::copy(std::begin(before.bodyArtifacts), std::end(before.bodyArtifacts), h.bodyArtifacts);
    std::copy(std::begin(before.backpack), std::end(before.backpack), h.backpack);
    h.backpackCount = before.backpackCount;
    std::copy(std::begin(before.blockedSlots), std::end(before.blockedSlots), h.blockedSlots);
    h.spellPoints = before.spellPoints;
    std::copy(std::begin(before.primarySkill), std::end(before.primarySkill), h.primarySkill);
    h.luckBonus = before.luckBonus;
    h.moraleBonus = before.moraleBonus;
    // HD puts back the low byte of the water walk's power only.
    constexpr uint32_t kLowByte = 0xff;
    h.waterwalkPower = int32_t((uint32_t(h.waterwalkPower) & ~kLowByte) | (uint32_t(before.waterwalkPower) & kLowByte));
    h.experience = before.experience;
    h.level = before.level;
    h.maxMovement = before.maxMovement;
    h.movement = before.movement;
    std::copy(std::begin(before.secSkill), std::end(before.secSkill), h.secSkill);
    std::copy(std::begin(before.secSkillPosition), std::end(before.secSkillPosition), h.secSkillPosition);
    h.secSkillCount = before.secSkillCount;
    std::copy(std::begin(before.learnedSpells), std::end(before.learnedSpells), h.learnedSpells);
    std::copy(std::begin(before.availableSpells), std::end(before.availableSpells), h.availableSpells);
    // The army: HD restores doCombat's two army groups, which are the heroes' own.
    std::copy(std::begin(before.armyTypes), std::end(before.armyTypes), h.armyTypes);
    std::copy(std::begin(before.armyCounts), std::end(before.armyCounts), h.armyCounts);
}

void HdBattleSnapshot::Restore(game::HeroState* left, game::HeroState* right, AiArmy& rightArmy,
                               map::NewMapGame& g) const {
    if (left) RestoreHero(*left, left_);
    if (right) RestoreHero(*right, right_);
    for (size_t k = 0; k < types_.size(); ++k) rightArmy.types[k] = types_[k], rightArmy.counts[k] = counts_[k];
    for (size_t p = 0; p < gold_.size(); ++p) g.players[p].resources[kGold] = gold_[p];
}

}  // namespace h3::combat
