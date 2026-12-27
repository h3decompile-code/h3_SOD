#pragma once
// HD Mod's replay of a battle (HD_SOD.dll, "HD+.ReplayableQB": always on in a game that is not a network one; no key in
// the files). After any battle against the computer the results window also has a Cancel button and the question "Apply
// battle result". Cancel throws the result away: both heroes, their armies and the gold are put back and the battle is
// fought again on the combat screen, with the same seed, as often as the player likes.
//  - doCombat's HiHook 0x4ad160 (0x01089da0): the snapshot, the fight, the restore and the next fight;
//  - TCombatResultsWindow's constructor HiHook 0x46fe20 (0x010895b0): the button (0x1e61) and the text;
//  - doVictory 0x477254 / 0x4772f4 and doCombat 0x4ad2f7 / 0x4ae121 (0x01089810): after Cancel the experience, Eagle
//    Eye, the loot's pages, the levels, the quests, the necromancy message and the defeated heroes' end are skipped.
#include <array>
#include <cstdint>

#include "h3/combat/hd_quick_finish.h"
#include "h3/game/hero_state.h"
#include "h3/map/newmap.h"

namespace h3::combat {

struct AiArmy;

// The state 0x01119278 before the fight. A battle nobody local takes part in, or against another human: no replay.
// A network or hot seat game: only a quick combat, once; otherwise every battle, again and again.
struct HdReplayRule {
    bool offered = false;   // the first fight's window has the button
    bool repeats = false;   // so have the replays' windows
};
HdReplayRule HdReplayFor(const HdQuickFinish& sides, bool multiplayer, bool quickCombat);
// The sides as the replay's handler sees them (0x01089da0): doCombat's, and the right player without a hero.
void HdReplaySides(const HdDoCombatInput& in, HdQuickFinish& sides);
// In the same handler: a battle of two humans is never a quick combat, nor is one of a human who is not at the screen.
bool HdHumansFightOnScreen(const HdQuickFinish& sides);

// What the handler keeps of the sides before the fight and puts back after Cancel.
class HdBattleSnapshot {
public:
    HdBattleSnapshot(const game::HeroState* left, const game::HeroState* right, const AiArmy& rightArmy,
                     const map::NewMapGame& g);
    void Restore(game::HeroState* left, game::HeroState* right, AiArmy& rightArmy, map::NewMapGame& g) const;
    // The hero's fields HD copies back (the others stay as the battle left them).
    static void RestoreHero(game::HeroState& h, const game::HeroState& before);

private:
    game::HeroState left_, right_;
    std::array<int32_t, game::kArmySlotCount> types_{}, counts_{};
    std::array<int32_t, game::kPlayerCount> gold_{};
};

}  // namespace h3::combat
