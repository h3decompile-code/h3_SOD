#pragma once
// The human side of a battle: who controls the acting stack, what a click on a cell means, the attack direction the
// mouse picks around an enemy, the command that click gives, the combat window's buttons (surrender, retreat, auto
// combat, wait, defend, the end of the tactics placement) and the dialogs a human answers (recorded choices). The
// drawing (cursors, highlighters, the hint line, the information windows) is not ported. Reference is the original
// English GOG exe (ENG HD and RUS addresses in parentheses); ported from homm3-decomp's src/command.cpp and
// src/cmbtmgr.cpp, confirmed by the asm and Diff_CombatHuman_*:
//  - combatManager::isComputerAction GOG 0x474ba0 (0x4744d0, 0x474b30) and isComputerAction(army) 0x474bf0 (0x474520,
//    0x474b80);
//  - combatManager::getGridIndex GOG 0x4647a0 (0x464380, 0x464930);
//  - combatManager::setCombatDirections GOG 0x474690 (0x473fc0, 0x474620), checkSetMouseDirection 0x474a00
//    (0x474330, 0x474990), getCommand 0x476490 (0x475dc0, 0x476420), doCommand 0x476bd0 (0x476500, 0x476b60);
//  - combatManager::processCombatMsg GOG 0x474d80 (0x4746b0, 0x474d10): the button (WIDGET_DESELECT) branches and the
//    state a mouse move onto a cell leaves; doSurrender (inlined), resetMouse 0x478890 (0x4781c0, 0x478820),
//    finishCreaturePlacement (inlined), checkChangeSelector 0x477ac0 (0x4773f0, 0x477a50), getControl 0x4782d0
//    (0x477c00, 0x478260), the human branches of checkGetAIMove 0x477ee0 (0x477810, 0x477e70) and
//    doSpellAI 0x422da0 (in battle_loop.cpp and ai_retreat.cpp);
//  - combatManager::viewSpells GOG 0x59e900 (0x59ec10, 0x59ed70), initiateSpell 0x59ec50 (0x59ef60, 0x59f0c0) with
//    updateSpellTarget 0x59f700 (0x59fa10, 0x59fb50) and the target handlers handleCastSpell GOG 0x5a3070,
//    handleCastWallSpell GOG 0x5a3250, handleCastTeleport GOG 0x5a3570, handleGetTeleportDestination GOG 0x5a37d0,
//    handleSacrificeBeneficiary GOG 0x5a2d00, handleCastSacrifice GOG 0x5a2e90, ableToSummonElemental GOG 0x5a93a0.
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "h3/combat/ai_retreat.h"
#include "h3/combat/battle.h"
#include "h3/combat/combat_path.h"
#include "h3/core/random.h"

namespace h3::combat {

// The cursor commands of combatManager::getCommand (command.h).
enum CombatCommand : int32_t {
    kCommandNone = 0,
    kCommandWalk = 1,
    kCommandFly = 2,
    kCommandShoot = 3,
    kCommandSpellBook = 4,
    kCommandViewArmy = 5,
    kCommandHover = 6,
    kCommandAttack = 7,
    kCommandShootPenalty = 15,
    kCommandBombardWall = 16,
    kCommandFirstAid = 17,
    kCommandCreatureSpell = 20,
    kCommandViewOtherHero = 21,
    kCommandViewTowers = 22,
};

// The combat window's buttons (TCombatWindow widget ids).
enum CombatButton : int32_t {
    kButtonSurrender = 0x7d1,
    kButtonRetreat = 0x7d2,
    kButtonOptions = 0x7d3,
    kButtonAutoCombat = 0x7d4,
    kButtonCastSpell = 0x7d8,
    kButtonWait = 0x7d9,
    kButtonDefend = 0x7da,
    kButtonPlacementWait = 0x8fc,
    kButtonEndPlacement = 0x7802,
};

// The hexes past the field getGridIndex returns for the heroes and the castle's towers.
constexpr int32_t kHexLowerTower = 0xfb, kHexAttackerHero = 0xfc, kHexDefenderHero = 0xfd, kHexKeep = 0xfe,
                  kHexUpperTower = 0xff;

// normalDialog's dialog returns (winmgr.h).
constexpr int32_t kDialogAccept = 0x7805, kDialogDecline = 0x7806;

// The human player's answers to the battle's modal dialogs, in the order they come, and a log of the dialogs shown
// (their general-text ids; a missing answer is not reproduced).
struct DialogAnswers {
    std::vector<uint8_t> answers;  // 1: accept (OK / yes), 0: decline (no)
    size_t next = 0;
    std::vector<int32_t> shown;    // the general-text ids of every dialog shown, answered or not
    // The host's question once the script has no answers left (h3_game): the general text formatted with the side's
    // hero's name (and value: checkGetAIMove's surrender cost) shown as normalDialog(text, 2, ...); true: accepted.
    // Unset: such a question is refused.
    std::function<bool(int32_t textId, int32_t side, int32_t value)> ask;
    // A question (two buttons): the answer, nullopt when neither the script nor the host gives one.
    std::optional<bool> Ask(int32_t textId, int32_t side = -1, int32_t value = 0);
    // A message (one button): only logged.
    void Tell(int32_t textId) {
        shown.push_back(textId);
        told.push_back(textId);
    }
    std::vector<int32_t> told;     // the messages only (Tell), for a host that shows them
};

// The general texts of the battle's dialogs (GENERAL_TEXT_*).
enum CombatText : int32_t {
    kTextRetreatPrompt = 29,
    kTextNotEnoughGold = 30,
    kTextSurrenderOffer = 33,
    kTextNoHeroForSpell = 128,
    kTextSpellAlreadyCast = 129,
    kTextSaveArmyPrompt = 130,
    kTextRetreatOverwhelmed = 414,
};

// combatManager::isComputerAction(army): a quick combat; the war machines (outside the placement) with auto combat
// and their option, without a controlling hero (ballista, arrow towers), without the hero's Artillery / Ballistics /
// First Aid; any stack with auto combat and the auto creatures option; the solo seat with the net control; else the
// controlling side's player is none or a computer. nullopt: a catapult or tent without a controlling hero (a null
// read) or a controlling side outside 0..1.
std::optional<bool> IsComputerAction(const Battle& b, StackRef stack);
// isComputerAction(): of the acting stack (combatManager +0x132b8 / +0x132bc).
std::optional<bool> IsComputerAction(const Battle& b);
// combatManager::checkChangeSelector: in a visible battle the selector (+0x132c8) moves to the acting stack, which
// stands still (animation cs_wait 2, frame 0) unless it left the field. false: the view refused its updateGrid (e.g.
// setupGridForArmy's search on a state the original reads wildly), the case is not reproduced.
bool CheckChangeSelector(Battle& b);
// combatManager::getControl in a visible battle: the last cell and command forgotten, the selector, the net control
// (a network game leaves a remote human's turn to the other seat), resetMouse, next action 0, doSpellAI (which leaves
// a human's hero to the player unless auto combat casts for it). The input flush, the pointer and the control
// panel's buttons are drawing. nullopt: as DoSpellAi.
std::optional<bool> GetControl(Battle& b, CombatSearch& s, const RetreatWorld& w, const PathConstants& k,
                               const CombatContext& c, Random& rng);
// combatManager::resetMouse: in a visible battle the last cell is forgotten for a human side with the net control.
void ResetMouse(Battle& b);

// combatManager::getGridIndex GOG 0x4647a0 (x, y): the heroes (252, 253), the keep (254) and the upper tower (255) by
// their screen rectangles, else the hex under the point (rows 42 pixels from y 86, columns 44 from x 14, odd rows
// shifted by 22, the top 10 pixels of a row split along the hexagon's edges); -1 outside the field.
int32_t GridIndex(int32_t x, int32_t y);

// combatManager::getCommand(hex): what the cursor does there for the acting stack — the heroes' cells the spell book
// (own) or a view; a castle's towers bombarded by a catapult or viewed; a stack: view, the creature's spell, first aid,
// shoot (with the wall or distance penalty), attack (the ballista shoots) when a path reaches it; walls a catapult can
// hit; an archangel's or pit lord's resurrection; a cell the stack can move to (walk / fly). Sets the stack's target
// (+0x10 / +0x14), and on a valid path its destination (+0x1c). nullopt: not reproduced.
std::optional<int32_t> GetCommand(Battle& b, CombatSearch& s, int32_t hex, const PathConstants& k,
                                  const CombatContext& c);
// combatManager::setCombatDirections(hex) for a human's acting stack: the search of the stack's moves, then for each
// of the 12 attack angles around the target hex the cell to attack from (both halves of a double-wide attacker; the
// moat and cells it cannot fit excluded) and the cursor frame; angles without a cell copy the nearest one's (the
// original's wrap-around distance 6 - d is negative: ported). nullopt: not reproduced.
std::optional<bool> SetCombatDirections(Battle& b, CombatSearch& s, int32_t hex, const PathConstants& k,
                                        const CombatContext& c);
// combatManager::checkSetMouseDirection(x, y, hex): the attack angle from the mouse's offset to the hex's centre (the
// slope against 0.58 and 1.73), its move-to hex (+0x132d8) and cursor (+0x1342c). Whether the cursor changed.
// nullopt: as IsComputerAction.
std::optional<bool> CheckSetMouseDirection(Battle& b, int32_t x, int32_t y, int32_t hex);
// combatManager::doCommand(command): the order for the acting stack — walk / fly (2; a double-wide stack on its tail
// cell moves the head), shoot (7), the creature's spell (10), attack (6, from +0x132d8), bombard (9), first aid (11);
// the views reset the mouse. The spell book is CastHeroSpell's (refused here).
std::optional<bool> DoCommand(Battle& b, int32_t command);

// processCombatMsg's mouse move onto a cell and the click there: the cell (+0x132d4), the command (+0x132e0), the
// attack directions and the cursor from the mouse position, then doCommand (with the net control). The highlighter,
// the information windows and the hint are drawing. nullopt: not reproduced.
std::optional<bool> ClickCell(Battle& b, CombatSearch& s, int32_t x, int32_t y, const PathConstants& k,
                              const CombatContext& c);

// The state a button needs beyond the battle.
struct ButtonInputs {
    DialogAnswers* answers = nullptr;
    const std::array<int32_t, 8>* gold = nullptr;  // the players' gold (player +0xb4): the surrender's check
    int32_t* surrenderCost = nullptr;              // g_surrenderCost
};
// What a button leads to that the battle loop carries out (the auto-combat toggle's getControl, the end of the
// placement's resetRound and nextArmy).
enum class ButtonEffect { None, GetControl, EndPlacement };
// processCombatMsg's buttons (WIDGET_DESELECT, with the net control): auto combat toggles +0x132c4 (on: getControl);
// defend 3; wait 8; the spell needs a hero (else a message); retreat asks (accept: 4); surrender asks the offer
// (getSurrenderCost into g_surrenderCost) and, with the gold, 5 with the cost; the end of the placement
// (finishCreaturePlacement, nextArmy). nullopt: not reproduced (a missing answer, a surrender without both heroes).
std::optional<ButtonEffect> PressButton(Battle& b, int32_t button, ButtonInputs& in, const CombatContext& c);
// The human's hero spell (or a faerie dragon's, creatureSpell): the cells clicked for its targets in order, each a
// mouse move there and a left click (-1: a right click, the cast cancelled).
// The target dialogs initiateSpell runs (heroWindowManager::doDialog with a handler), by the arm that runs them.
enum class TargetDialog : int32_t {
    kSingleArmy,            // handleCastSpell GOG 0x5a3070 after updateSpellTargetFromMouse: a single stack's spell
    kArea,                  // handleCastSpell after updateSpellTargetFromMouse, between the two setCombatGrid calls
    kCastSpell,             // handleCastSpell alone: Remove Obstacle, Clone
    kWall,                  // handleCastWallSpell GOG 0x5a3250 between the two setCombatGrid calls
    kTeleport,              // handleCastTeleport GOG 0x5a3570: the stack to move
    kTeleportDestination,   // handleGetTeleportDestination GOG 0x5a37d0 (g_teleportSourcePicked 1)
    kSacrificeBeneficiary,  // handleSacrificeBeneficiary GOG 0x5a2d00: the stack to raise
    kSacrifice,             // handleCastSacrifice GOG 0x5a2e90: the victim
};
struct SpellClicks {
    std::vector<int32_t> hexes;
    // Set (the screen): each target loop runs this dialog instead of the scripted hexes - the handler's own checks
    // and hover, the cell it took (checked again here) or -1 when it was cancelled; nullopt: refused.
    std::function<std::optional<int32_t>(TargetDialog)> dialog;
};
// clearAreaHighlights (inlined in handleCastSpell's accept and cancel arms): army::setInsideAreaEffect(0) of every
// stack not gone. false: a redraw mark outside the arrays.
bool ClearAreaHighlights(Battle& b);
// combatManager::viewSpells' checks before the spell book: the side's hero, a spell this round, the anti-magic
// garrison, the Orb of Inhibition (messages); then the book's choice (spell, -1 closed), its level on cursed ground
// (above 1) and against the Recanter's Cloak (above 2) (messages). The spell or -1. nullopt: no answers to log in.
std::optional<int32_t> ViewSpells(const Battle& b, int32_t chosen, DialogAnswers* log, const CombatContext& c);
// viewSpells' checks before the book (the first half of ViewSpells): whether the book opens. nullopt as ViewSpells.
std::optional<bool> SpellBookOpens(const Battle& b, DialogAnswers* log, const CombatContext& c);
// The hero (side 0 or 1, the first) wearing the Orb of Inhibition (or the Recanter's Cloak): the name viewSpells'
// messages format (GENERAL_TEXT 684 with the hero's and the artifact's names; 537 with the artifact's and the acting
// hero's). -1: none.
int32_t SpellBlockerHero(const Battle& b, bool recantersCloak, const CombatContext& c);
// combatManager::initiateSpell(spell, creatureSpell): the order (1, or 10 for the creature's spell) and its targets —
// Quicksand, Land Mine (not on the enemy's native terrain), Earthquake (a castle), the summons (a slot and the same
// elemental) at once; the spells aimed at a stack or a hex need a valid target and take the first click on one
// (updateSpellTarget: off the edge columns, validSpellTarget, Chain Lightning not on the caster's stacks); a single
// target of the enemy's may bounce off its Magic Mirror (Range(1, 100) against its chance: a random stack of the
// caster's that is not gone or an arrow tower, TPickANumber, into +0x48); the walls their free cells; Teleport the
// stack and a valid destination (isValidTeleport); Sacrifice the raised stack and a different victim; Remove Obstacle
// and Clone (fewer than 20 stacks) a valid cell. A missing target or a refused spell shows a message (logged). The area
// spells' hover highlighting (army +0x4f1 and the redraw marks) is drawing. nullopt: the clicks ran out, or not
// reproduced.
std::optional<bool> InitiateSpell(Battle& b, int32_t spell, bool creatureSpell, const SpellClicks& clicks,
                                  DialogAnswers* log, const CombatContext& c, Random& rng);

// finishCreaturePlacement: the tactics phase ends (the acting stack (1, 0), round 0); resetRound follows (the caller).
// false: not in the placement.
bool FinishCreaturePlacement(Battle& b);

}  // namespace h3::combat
