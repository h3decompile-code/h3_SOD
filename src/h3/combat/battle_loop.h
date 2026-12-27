#pragma once
// The battle loop of a hidden (quick combat) battle: the end of a round, the end of the battle, and the action a stack
// carries out once the computer (or the automated war machines) chose it, up to the next stack's turn. Reference is
// the original English GOG exe (ENG HD and RUS addresses in parentheses); ported from homm3-decomp's source, confirmed
// by the asm and Diff_CombatLoop:
//  - combatManager::combatIsOver GOG 0x465830 (ENG 0x465410, RUS 0x4659c0), checkWin 0x4762f0 (0x475c20, 0x476280),
//    resetRound 0x475ed0 (0x475800, 0x475e60), updateArmyLuckAndMorale 0x469750 (0x469330, 0x4698e0);
//  - combatManager::resetCycleTimers 0x479f30 (0x479860, 0x479ec0; inlined in its callers), resetCyclingCreatures
//    0x479de0 (0x479710, 0x479d70);
//  - army::attackHex 0x445a60 (0x445780, 0x446000), army::getBerserkTargets 0x445490 (0x4451b0, 0x445a30),
//    army::goBerserk 0x4456d0 (0x4453f0, 0x445c70), army::castSpell(hex) 0x448260 (0x447f80, 0x448800) with
//    castCaliphSpell 0x447ee0 (0x447c00, 0x448480), hero::getFirstAidFactor 0x4e4920 (0x4e4b90, 0x4e4870);
//  - combatManager::processFirstAid 0x478b90 (0x4784c0, 0x478b20), processMoveThenAttack 0x478900 (0x478230,
//    0x478890), processNextAction 0x478d80 (0x4786b0, 0x478d10), checkGetAIMove 0x477ee0 (0x477810, 0x477e70),
//    automateFirstAidTent 0x473ea0 (0x4737d0, 0x473e30), chooseArrowTowerAction 0x465f20 (0x465b00, 0x4660b0), automateCatapult 0x473c00 (0x473530, 0x473b90), main
//    0x4740d0 (0x473a00, 0x474060).
// UI-only parts not ported (skipped in a hidden battle): the combat window, the messages (their texts are still
// formatted into the game's text buffer), the network messages, the mouse, sounds and animations, doAnimations.
// checkWin auto-resolves a quick combat after round 30 (auto_combat.h). A human side's prompts take recorded answers
// (LoopInputs::answers); its own choices in a visible battle are human.h's. The end of the battle is battle_end.h
// (LoopStep::Over).
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include "h3/combat/ai_retreat.h"
#include "h3/combat/auto_combat.h"
#include "h3/combat/battle.h"
#include "h3/combat/combat_path.h"
#include "h3/combat/human.h"
#include "h3/combat/morale_luck.h"
#include "h3/core/random.h"
#include "h3/game/combat_data.h"
#include "h3/game/hero_state.h"

#include <functional>
#include <vector>

namespace h3::combat {

// Counters a whole battle accumulates (LoopInputs::trace).
struct LoopCounters {
    int autoResolved = 0;
    int nextActions = 0;  // combatManager::main's processNextAction calls (an action chosen, received or automatic)
};

// The network battle's side of the loop (g_remoteOn; command.cpp's arms of combatManager::main GOG 0x4740d0,
// processNextAction and the end of the placement): the session is the host's.
//   CCombatMainMsg (RS_COMBAT_MAIN 1006, 0x28): the next action +0x14, its extra +0x18, the two grid indexes +0x1c /
//   +0x20, the seed +0x24; CEndPlacementPhaseMsg (RS_COMBAT_END_PLACEMENT 1008, the 0x14-byte header alone).
struct LoopNet {
    enum : int32_t { kRsChat = 1004, kRsCombatMain = 1006, kRsCombatEndPlacement = 1008, kRsPlayerDropped = 1014 };
    // getRemoteData(1, 0) GOG 0x554400: the next message of the session's queue (its bytes; the original's
    // CMessageKill destroys it), empty when there is none.
    std::function<std::vector<uint8_t>()> getRemoteData;
    std::function<void(const char* text, int32_t from)> receiveChat;  // receiveChat GOG 0x554a20
    // combatManager::handleCombatPlayerDrop GOG 0x47a500 (CPlayerDropMsg's id): true - the battle ends.
    std::function<bool(uint32_t dpid)> playerDrop;
    // transmitRemoteData(msg, g_combatControlNetPos[1 - m_currentSide], 0, 1) GOG 0x5545f0; false: the send failed
    // and processNextAction calls shutDown.
    std::function<bool(const std::vector<uint8_t>& msg, int32_t currentSide)> transmit;
    // shutDown(0) GOG 0x4f3690 after a failed send: the host's (the original closes the sound and exits the process;
    // the step then returns LoopStep::ShutDown).
    std::function<void()> shutDown;
    std::function<uint32_t()> time;  // GameTime::get GOG 0x4f82e0 (the action's seed)
    // RS_COMBAT_END_PLACEMENT: finishCreaturePlacement and nextArmy(1) with the window's part (the combat manager's).
    std::function<bool()> endPlacement;
};
// The two messages' bytes (the sender's seat and id are stamped by the session).
std::vector<uint8_t> CombatMainMsg(int32_t action, int32_t extra, int32_t grid, int32_t grid2, int32_t seed);
std::vector<uint8_t> EndPlacementPhaseMsg();

// What the loop needs beyond the battle.
struct LoopInputs {
    std::array<game::HeroState*, kSides> heroes{};  // the two heroes as mutable records (spells cost mana)
    CombatSearch* search = nullptr;            // the combat pathfinder's search array
    const RetreatWorld* retreat = nullptr;     // aiCheckRetreat's inputs; its difficulty is the game's
    const PathConstants* path = nullptr;
    const std::vector<game::BallisticsLevel>* ballistics = nullptr;
    uint32_t now = 0;                          // GameTime::get (timeGetTime) for resetCycleTimers
    // A hidden battle's timeGetTime read at the moment resetCycleTimers runs (h3_game's quick combat: the host's
    // clock, which moves while the step runs); empty: `now`.
    std::function<uint32_t()> clock;
    int32_t surrenderCost = 0;                 // g_surrenderCost (GOG 0x695030): checkGetAIMove writes it
    // The players' gold (player +0xb4): a surrender (action 5) moves nextActionExtra from the surrendering side's
    // player to the other's (null: not reproduced).
    std::array<int32_t, 8>* gold = nullptr;
    // With army groups, updateArmyLuckAndMorale's armyGroup::getLuck / getMorale: the players' towns and the
    // defending town (+0x53c8; null: none).
    const LuckMoraleWorld* luckWorld = nullptr;
    const TownBuildings* town = nullptr;
    // autoResolveCombat after round 30: the combat cell's special terrain (nullopt: no cell) and the defending town's
    // fortifications.
    std::optional<int32_t> cellSpecial;
    const AiTown* aiTown = nullptr;
    LoopCounters* trace = nullptr;     // optional coverage counters
    DialogAnswers* answers = nullptr;  // a human side's answers to checkGetAIMove's prompts (null: not reproduced)
    // A visible battle: the human's choice for the acting stack when the computer does not act for it
    // (processCombatMsg of the message main is processing); it may leave the next action 0 (nothing chosen yet).
    std::function<std::optional<bool>()> human;
    LoopNet* net = nullptr;  // a network game's session (null: g_remoteOn 0)
    // After processNextAction of a battle that goes on: SoD_SP's HiHook 0x4786b0 (the order of moves drawn again).
    std::function<void()> afterAction;
};

// What a loop step went through (for the tests' coverage counters).
struct LoopTrace {
    int32_t action = 0;           // the action processNextAction carried out (0: none)
    int roundsReset = 0, cycleTimers = 0, berserk = 0, automated = 0, retreatChecks = 0;
    bool placementEnded = false;
};

// Exit: a network battle left without a result (the attacking player dropped: handleCombatPlayerDrop turns main's
// message into the manager's exit). ShutDown: processNextAction's send of the action failed and the original called
// shutDown(0), which exits the process (L2A-G2-1): nothing after it runs (no checkWin, no resetMouse); the host has
// had LoopNet::shutDown and leaves the battle as it stands.
enum class LoopStep { Continue, Over, Exit, ShutDown };

// SoD_SP's Ctrl + Z in a battle (main's HiHook 0x473a00 and the LoHook 0x473f5d, handler 0x10006170): until the round
// ends, each stack of the local human that has its turn and no order defends. Single player only.
struct SodSpDefend {
    bool armed = false;  // 0x10067798
    int32_t round = -1;  // 0x1006779c: the round it was asked for in
    void Arm(const Battle& b) { armed = true, round = b.turnNumber; }
    void Apply(Battle& b);  // before main looks at the order given
};
SodSpDefend& SodSpDefendAll();  // forgotten when a battle starts (0x1000dde0)

// combatManager::resetCycleTimers: the heroes' fidget times (+0x53fc) become now; each stack (stackCount of each side)
// whose fidget frequency (+0x154) exceeds 51 gets now + 2 * Range(50, frequency) - frequency at +0xfc.
void ResetCycleTimers(Battle& b, uint32_t now, Random& rng);
// combatManager::combatIsOver: a side surrendered (+0x132b2) or retreated (+0x132b0), or has no stack among slots
// 0..19 that is not empty (type -1), gone or a siege weapon.
bool CombatIsOver(const Battle& b);
// combatManager::resetRound: the round count (+0x13d6c) goes up; in tactics, when no stack acted this round or from
// the third round on, the placement ends (tactics off, the current stack (1, 0), the count 0) and the round is reset
// again. Otherwise: the highlighter off, the action, wait phase, vanish marks and castle attack flags cleared, per side
// the hero reactions and the hero's spell this round cleared, the enchanters' round count up, army::resetRound for
// every stack of slots 0..19 with a type; the marked summoned stacks vanish; spell obstacles run down (removed at 0);
// the selector cleared. false: not reproduced.
// A visible battle ends the placement only on the computer's acting stack (isComputerAction) and then swaps the
// window's bar (BattleView::PlacementEnded); with `net` in a network game it sends CEndPlacementPhaseMsg.
bool ResetBattleRound(Battle& b, const CombatContext& c, Random& rng, LoopTrace* trace = nullptr, LoopNet* net = nullptr);
// combatManager::updateArmyLuckAndMorale: every stack's luck and morale from its controlling side's hero against the
// other: with the side's army group, armyGroup::getLuck(hero, town, enemy hero, enemy group, 0, 0) and
// getMorale(.., 0, the Angelic Alliance +0x54b2, 0); the town only for side 1. nullopt: an army group without the
// world (in.luckWorld), or a refused group value.
std::optional<bool> UpdateArmyLuckAndMorale(Battle& b, const LoopInputs& in, const CombatContext& c);
// hero::getFirstAidFactor GOG 0x4e4920: the First Aid table by the skill level (+ the First Aid specialty: x (level *
// 0.05 + 1)), plus 1 (the x87 value). nullopt: a specialty past the table.
std::optional<double> FirstAidFactor(const game::HeroState& h, const CombatContext& c);

// army::attackHex(hex, restoreFacing): the target cleared; the stack on the hex (not itself) becomes the target
// (+0x10/+0x14, +0x1c the hex), the selector and highlighter off; a stack that can shoot shoots, else it turns to the
// direction that reaches it (army::getAttackDirection) when needed, attacks in melee and turns back (restoreFacing,
// unless it is gone); the selector back on it; checkRebirth. false: no target there.
std::optional<bool> AttackHex(Battle& b, StackRef self, int32_t hex, bool restoreFacing, const CombatContext& c,
                              Random& rng);
// HD+'s distance between two stacks (0x01097fc0): the least over the cells of both.
int32_t HdPlusStackDistance(const BattleStack& a, const BattleStack& b);
// army::getBerserkTargets GOG 0x445490: the nearest stacks of both sides (by hex distance for a stack that can shoot,
// else by the search cost to a valid move) but gone ones, itself and arrow towers.
std::optional<std::vector<StackRef>> BerserkTargets(Battle& b, CombatSearch& s, StackRef self, const PathConstants& k,
                                                    const CombatContext& c);
// army::goBerserk: no target: next action 12; else Range(0, n - 1) picks one: a stack that can shoot shoots it (7;
// hitting its own side sets the side's "doh" +0x53dc), others attack it (berserkAttack).
std::optional<bool> GoBerserk(Battle& b, CombatSearch& s, StackRef self, int32_t difficulty, const PathConstants& k,
                              const CombatContext& c, Random& rng);
// army::castSpell GOG 0x448260 (hex): a spell charge used; the archangel resurrects the stack (or corpse) of its side
// there with count * 100 hit points, the pit lord raises demons from a corpse of its side there
// (findDemonicResurrectionTarget GOG 0x5a3e40, demonicResurrection 0x5a7390), the master genie casts a random useful
// spell (10..69, flag 0x800), the ogre mage Bloodlust, the ice, magma, storm and energy elementals Protection from
// Water, Earth, Air and Fire (advanced, power 6), the faerie dragon its chosen spell (advanced, power count * 5).
// nullopt: a refused cast.
std::optional<bool> CreatureCastSpell(Battle& b, StackRef self, int32_t hex, LoopInputs& in, const CombatContext& c,
                                      Random& rng);
// combatManager::findDemonicResurrectionTarget(side, hex) GOG 0x5a3e40: on a cell without obstacle bit 1 and without
// a stack, the last corpse of the side's living creatures whose other half is free. Null: none. nullopt: a read outside
// the cells.
std::optional<StackRef> DemonicResurrectionTarget(const Battle& b, int32_t side, int32_t hex);

// combatManager::chooseBallistaTarget(targetGroup, _, averageDamage) GOG 0x41e190 (ENG 0x41e310, RUS 0x41e240): the
// estimate for the other side (type_AI_combat_parameters), findAITargets of the target side, then among its stacks
// that are not gone the best (the later on a tie) getLossCombatValue(.., ranged, ftol(averageDamage * the defender's
// damage reduction), killsOnly) divided by the AI target time at its speed (5 when it cannot attack, has no AI target
// or needs more than 5); with killsOnly and no positive value the scan repeats without it. -1: none.
std::optional<int32_t> ChooseBallistaTarget(Battle& b, CombatSearch& s, int32_t targetGroup, int32_t averageDamage,
                                            int32_t difficulty, const PathConstants& k, const CombatContext& c);
// combatManager::checkGetAIMove: outside tactics aiCheckRetreat; a computer side then retreats (next action 4; with
// both heroes the surrender cost is computed into g_surrenderCost on the way); a human side (quick combat or auto
// combat) retreats only with auto retreat (+0x1402f) on and its consent (a refusal turns auto retreat off), and is
// first offered to buy its army free (5 with the cost) when not defending a town and its gold covers the cost plus
// 2500, below the army's gold value; else doCompAI. nullopt: a missing answer or a refused choice.
std::optional<bool> CheckGetAiMove(Battle& b, LoopInputs& in, const CombatContext& c, Random& rng,
                                   LoopTrace* trace = nullptr);
// combatManager::processNextAction(msg, automaticTurn): the action (+0x3c) of the current stack: 1 the hero's spell,
// 2 move, 3 defend, 4 retreat, 5 surrender, 6 move and attack, 7 shoot, 8 wait, 9 attack the wall, 10 the creature's
// spell, 11 first aid, 12 nothing; then, unless the battle is over, testRaiseDoor, nextArmy until a stack is found
// (resetRound between), updateArmyLuckAndMorale. Over: the battle ended (not reproduced further).
// Not the original's: told before and after each action (the replay viewer's list); null: nobody listens.
using ActionObserver = void (*)(const Battle& b, bool done);
extern ActionObserver g_actionObserver;

std::optional<LoopStep> ProcessNextAction(Battle& b, bool automaticTurn, LoopInputs& in, const CombatContext& c,
                                          Random& rng, LoopTrace* trace = nullptr);
// combatManager::main(msg) in a hidden battle: outside tactics with no action chosen, the first aid tent, the arrow
// towers and the catapult choose their own; checkWin; a berserk stack chooses its target; with no action
// checkGetAIMove; then processNextAction.
std::optional<LoopStep> CombatMain(Battle& b, LoopInputs& in, const CombatContext& c, Random& rng,
                                   LoopTrace* trace = nullptr);

}  // namespace h3::combat
