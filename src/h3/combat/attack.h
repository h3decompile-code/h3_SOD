#pragma once
// The attack procedures of a hidden (quick combat) battle: a melee strike with retaliation and the second strike, the
// multi-headed and two-hex attacks, a shot (the Magog fireball and the Lich cloud included) with the second shot and
// the ballista's Artillery shot, an arrow tower's shot, the abilities that fire on a hit, the fire shield, and the
// bookkeeping after each hit (the spells creatures cast on their targets, deaths). Reference is ENG SoD 3.2 HD (RUS in
// parentheses); every function is ported from the instructions of both builds (identical code):
//  - army::doAttack(army*, dir) 0x441330 (0x441bb0): Strike; army::doAttack(dir) 0x4419d0 (0x442250): MeleeAttack;
//    army::doMultiHeadAttack 0x440030 (0x4408b0); army::rangeAttack(army*) 0x43f620 (0x43fea0): Shoot;
//    army::rangeAttack() 0x43fe80 (0x440700): RangeAttack; combatManager::keepAttack 0x4656b0 (0x465c60): TowerShot;
//  - army::checkSpecialAttack [H3API ApplyAfterHitSpell] 0x440220 (0x440aa0), army::doPostAttack [ApplyAfterHitAbility]
//    0x4408e0 (0x441160), army::doFireShield 0x4406e0 (0x440f60);
//  - combatManager::powEffect [ApplyAnimationToLastHitArmy] 0x468570 (0x468b20), the hidden-battle path: AfterHit;
//    army::processDeath 0x443e40 (0x4446c0), army::removeBinding 0x43eb30 (0x43f3b0),
//    combatManager::makeCreaturesVanish 0x4669e0 (0x466f90, the hidden path), hero::destroySiegeWeaponArtifact
//    0x4d94d0 (0x4d91e0).
// UI-only parts not ported (all skipped or without effect on the state in a hidden battle): the luck/hate/death
// blow hints, sounds and animations, army::animateMissile, army::setupAnimation and the animations of army::turn,
// combatManager::damageMessage [ReportDamageDone], RefreshCreatures (it only clamps the update rectangle),
// Refresh, the GameTime::delay pauses between the strikes (combat speed), the resetLimitCreature update rectangle
// copied from the screen globals, and the attack animation number army::doAttack stores at +0x02 (always 12 in a
// hidden battle). Every procedure requires a hidden battle (field.hidden).
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "h3/combat/battle.h"
#include "h3/core/random.h"

namespace h3::combat {

// Every function returns false (std::nullopt) when the original's behaviour is not reproduced: a visible battle, a
// stack, cell or link index outside the arrays, a refused creature spell (CastSpell), a damage function that refuses
// (damage.h), a ballista without a hero. The state is then partially changed.

// army::removeBinding: the stack leaves its binds' "bound by" lists (a stack no longer bound loses spell 72) and its
// binders' lists.
bool RemoveBinding(Battle& b, StackRef self);
// army::processDeath(_): the aura and binding links dropped, a random hero reaction (Range(1, 100) < 60: the side's
// own, else < 80: the other's), every spell cancelled, the "gone" flag (bit 21); summoned stacks (flags bits 22, 28)
// are marked to vanish, others become dead stacks of their cells (at most 14) and leave the grid; a clone's original
// forgets it, the stack's own clone dies the same way (count 0).
bool ProcessDeath(Battle& b, StackRef self, Random& rng);
// combatManager::cheatKillSide GOG 0x4693a0 (side): the combat cheat codes' (nwcbluepill / nwcredpill)
// markGameAsCheated (cheated := true: the game's isCheater, a campaign's too, the caller's), turnOffHighlighter(1),
// then every stack of the side that is not empty or an arrow tower gets count 0 and processDeath(0).
bool CheatKillSide(Battle& b, int32_t side, bool& cheated, Random& rng);
// checkCombatCheatCode GOG 0x472010 (the combat chat line of a single-player game, CCombatChatEdit::sendChat): the line
// encoded as TCheatCode::encode GOG 0x402a30 (inlined; letters by isalpha in the C locale lower-cased and turned by
// "nopqrstuvwxyzabcdefghijklm", at most 199 characters) and compared with _strcmpi: nwcbluepill kills the current side
// (combatManager::m_currentSide, currentActiveSide), nwcredpill the other one (cheatKillSide), nwcthereisnospoon gives
// the current side's hero (if any) 999 spell points, a spellbook (hero::giveArtifact(spellbook, 1, 1) when not
// wielding one; its checkEnd arm runs checkEndGame(0) only when the map's victory condition is an artifact win: the
// caller's checkArtifactWin, nullopt when it says so) and all 70 spells (hero::addSpell). A code used replaces the line
// with cheaterText (GENERAL_TEXT_CHEATER) and marks the game (markGameAsCheated, inlined: cheated := true).
// hero: the current side's hero record (field.heroes[m_currentSide], writable), or null.
struct CombatCheatContext {
    game::HeroState* hero = nullptr;
    const game::HeroTables* tables = nullptr;
    const game::HeroWorld* heroWorld = nullptr;
    const char* cheaterText = "";
    // Without checkArtifactWin: the map's victory is acquiring the spellbook (its checkEndGame refused).
    bool artifactWin = false;
    // hero::giveArtifact GOG 0x4e3070's end after the spellbook was placed: VictoryConditionStruct::checkForArtifactWin
    // (1 met - the won flag and the winner set -, 0 not, else refused), then when met checkEndGame(0) GOG 0x4f2ce0
    // (inside the battle: a won game sets g_gameOver and shows its message; the battle goes on; 0 or refused).
    std::function<int()> checkArtifactWin, checkEndGame;
    // markGameAsCheated's campaign arm: game+0x1f458 (the campaign record's cheater flag) when g_inCampaign
    // [0x69774c]; null outside a campaign.
    uint8_t* campaignCheater = nullptr;
};
std::optional<bool> CheckCombatCheatCode(Battle& b, std::string& chat, const CombatCheatContext& c, bool& cheated,
                                         Random& rng);
// TCheatCode::encode GOG 0x402a30 (inlined into its users): the line as the codes are stored.
std::string EncodeCheatCode(const char* value);
// combatManager::makeCreaturesVanish, the hidden path: the marked stacks leave the grid.
bool MakeCreaturesVanish(Battle& b);
// hero::destroySiegeWeaponArtifact(type): the ballista (146), ammo cart (148) or first aid tent (147) artifact
// removed from the body slots (catapult 145: nothing; other types search their own number). hero: nullptr is a null
// read except for the catapult.
bool DestroySiegeWeaponArtifact(game::HeroState* hero, int32_t type, const CombatContext& c);
// combatManager::powEffect(anim, reset) in a hidden battle: every stack with a spell to apply (army +0xec) and a
// positive count casts it on itself (castSpell(spell, position, creature, -1, basic, 3 rounds)) and the spell is
// cleared; the dead stacks (+0xea) die (processDeath; a siege weapon also takes its artifact from the side's hero);
// the vanished ones leave the grid; then every stack's fire shield animation, +0xe9, state 4, +0x00 and previous count
// -1 are reset. In a visible battle the view plays the hit's frames (effect: the TSpellEffectID over the stacks
// showing it, -1 none; resetLimit: resetLimitCreature around them) before the spells and lets the sequences settle
// after them, and the frame is redrawn at the end.
bool AfterHit(Battle& b, const CombatContext& c, Random& rng, int32_t effect = -1, bool resetLimit = true);

// army::checkSpecialAttack(target) [ApplyAfterHitSpell]: dendroids bind (spell 72, the links); unicorns blind (20%),
// zombies disease (20%, living targets), black/dread knights and mummies curse (25%), ghost dragons age (20%,
// living), medusas and basilisks petrify (20%), scorpicores paralyze (20%), wyvern monarchs poison (30%, living), rust
// dragons mark the acid (80, defense > 0) -- each a random roll, then the resistance check, and the spell is stored on
// the target (+0xec). true when the target cannot retaliate (blind, stone, paralyze applied).
std::optional<bool> CheckSpecialAttack(Battle& b, StackRef self, StackRef target, const CombatContext& c, Random& rng);
// army::doPostAttack(target, damage, killed, targetHealth) [ApplyAfterHitAbility]: vampire lords drain life
// (min(damage, health, own losses) back), mighty gorgons' death stare (10% per creature, at most a tenth of the
// stack), thunderbirds' lightning (20%: count * 10 as spell 17), dragon flies dispel beneficial spells (and serpent
// flies weaken, advanced), rust dragons' acid (20%: Range(min, max) * count / 2).
bool PostAttack(Battle& b, StackRef self, StackRef target, int32_t damage, int32_t killed, int32_t targetHealth,
                const CombatContext& c, Random& rng);
// army::doFireShield(damage): the stacks marked +0xe8 get the fire shield animation flag (and a redraw mark), the
// marks are cleared, the attacker takes the damage, then AfterHit.
bool DoFireShield(Battle& b, StackRef self, int32_t damage, const CombatContext& c, Random& rng);
// army::doMultiHeadAttack(mask, &damage, &killed, &fireShield): every adjacent stack not yet hit in a direction the
// mask allows takes a strike.
bool MultiHeadAttack(Battle& b, StackRef self, uint32_t mask, int32_t* damage, int32_t* killed, int32_t* fireShield,
                     const CombatContext& c, Random& rng);

// army::doAttack(target, dir): one strike: the luck roll; multi-headed attackers hit every valid adjacent enemy (the
// Cerberus only the three directions around dir), others the target and, with the two-hex attack, the stack behind
// it; then checkSpecialAttack, AfterHit, doPostAttack and the fire shield. true when the target must not retaliate
// (an ability disabled it, or it is blind with a blind effect of 0).
std::optional<bool> Strike(Battle& b, StackRef self, StackRef target, int32_t dir, const CombatContext& c, Random& rng);
// army::doAttack(dir): state 6, the stack in direction dir turns to face the attacker if needed, keeps its blind and
// paralyze flags for the strike, retaliates (alive, the attacker not "no retaliation", not petrified, retaliations
// left, not disabled by the strike; one retaliation less), the attacker strikes again with double attack (not a
// shooter, not incapacitated), the target turns back, the attacker loses berserk and its target side.
bool MeleeAttack(Battle& b, StackRef self, int32_t dir, const CombatContext& c, Random& rng);
// army::rangeAttack(target): the luck roll, a shot used (unless the real side's hero has an ammo cart), then the
// Magog's fireball (the destination hex and its neighbours, every stack once), the Lich's cloud (the neighbours only
// living stacks) or a plain shot; AfterHit (for the splash shots only when they did damage).
bool Shoot(Battle& b, StackRef self, StackRef target, const CombatContext& c, Random& rng);
// army::rangeAttack(): +0x10c = 0; with a target (+0x10, +0x14): arrow towers shoot through keepAttack; others turn
// towards it by the cells' screen x, shoot, shoot again with double attack while it lives, the ballista a third time
// with advanced Artillery, turn back and lose berserk.
bool RangeAttack(Battle& b, StackRef self, const CombatContext& c, Random& rng);
// combatManager::keepAttack(targetIndex): the acting tower (currentMon) hits army[0][targetIndex] for
// ftol(sum of Range(2, 4) per creature * the defender's shooting reduction — the original GOG exe; the one HD Mod
// regenerates divides), at least 1; the target loses blind,
// stone gaze and paralyze; AfterHit; the tower's orientation 0, group 2, frame 0.
bool TowerShot(Battle& b, int32_t targetIndex, const CombatContext& c, Random& rng);

}  // namespace h3::combat
