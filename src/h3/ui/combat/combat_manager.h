#pragma once
// The combat manager of a visible battle as the executive runs it: combatManager::main GOG 0x4740d0 (the idle
// animations, the auto-combat interruption, the automated war machines, checkWin, berserk, the computer's or the
// human's choice, processNextAction) with processCombatMsg 0x474d80 (the battlefield's click, the buttons, the mouse
// moves with the pointer, the highlighter, the info panels and the hint line, the keys), checkChangeHighlighter
// 0x477c20, getPointer (inlined), combatMessage(command) 0x492840, the end of the battle (checkWin's doVictory) and the
// window's control buttons of getControl 0x4782d0. Reference: homm3-decomp command.cpp, drawing.cpp; the logic is
// h3/combat's (battle_loop.h, human.h), drawn through the combat view.
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "h3/combat/battle_end.h"
#include "h3/combat/battle_loop.h"
#include "h3/combat/human.h"
#include "h3/ui/combat/combat_screen.h"
#include "h3/ui/combat/combat_view.h"
#include "h3/ui/combat/combat_window.h"
#include "h3/ui/combat/spell_hints.h"
#include "h3/ui/screens/screen.h"

namespace h3::ui {

// What the manager reads and calls outside the battle.
struct CombatManagerWorld {
    combat::LoopInputs* loop = nullptr;
    combat::BattleEndInputs* end = nullptr;
    const combat::CombatContext* context = nullptr;
    Random* rng = nullptr;
    const game::GameDatabase* db = nullptr;
    std::array<int32_t, kPlayerColors>* gold = nullptr;  // the players' gold (the surrender)
    // Before the logic acts for a side: the retreat world of that side (aiCheckRetreat's gold, towns, player).
    std::function<void(int32_t side)> prepareSide;
    // normalDialog(text, type) (1 a message, 2 a question): the window manager's dialog return.
    std::function<int32_t(const std::string& text, int32_t type)> dialog;
    // The spell book of the side's hero (viewSpells' book): the spell chosen, -1 closed.
    std::function<int32_t(int32_t side)> spellBook;
    // combatSystemOptions' window (TCombatOptionsWindow::doModal, h3/ui/combat/combat_options.h); the host applies the
    // changed options to the screen and the battle.
    std::function<void(int32_t side)> optionsWindow;
    std::function<void(int32_t frame, int32_t set)> setPointer;
    std::function<void(combat::StackRef r, bool quickView)> viewArmy;  // combatManager::viewArmy
    // Diagnostics: a refusal of the logic (the battle cannot go on as the original would).
    std::function<void(const std::string& what)> refused;
    // Diagnostics: the manager's decisions (auto combat on / off, the computer's moves) for a host's log.
    std::function<void(const std::string& what)> trace;
    // Diagnostics: combatMessage(command)'s line and priority as it goes to the window (the tests).
    std::function<void(const std::string& text, bool priority)> hintLine;
};

class CombatManager : public screens::Manager {
public:
    CombatManager(Ui& ui, CombatScreen& screen, CombatView& view, CombatWindow& window, combat::Battle& battle,
                  CombatManagerWorld& world);
    int Open() override;
    void Close() override {}
    int Main(Message& msg) override;

    // The battle ended (checkWin): the result of doVictory, or nullopt when it was refused.
    bool over = false;
    std::optional<combat::BattleResult> result;
    bool failed = false;
    std::string failure;

    // processCombatMsg itself (the tests; Main runs it inside the battle loop).
    int ProcessMessage(Message& msg) { return ProcessCombatMsg(msg); }
    // combatManager::combatMessage(command): the hint line for the command under the pointer.
    void CommandMessage(int32_t command);
    // getControl's buttons: dimmed or enabled for the acting side, the bar redrawn.
    void ControlButtons();
    // g_text as combatMessage(command) last formatted it: the line its arms that format nothing show again. The
    // original's g_text is a buffer every formatting function shares (176 functions write it: the combat log's lines,
    // the info panels, the dialogs); ours keeps combatMessage's own writes only (see re/notes/uitest11-combat.md).
    const std::string& HintText() const { return gText_; }
    // combatManager::setCombatGrid GOG 0x479fc0 (the F5..F7 keys, initiateSpell's area and wall spells).
    void SetCombatGrid(int showGrid, int showMouseHex, int shadeLevel, bool drawItNow);
    // combatManager::initiateSpell GOG 0x59ec50 (the book's spell, the faerie dragon's F and its window's cast
    // button): the order with its target dialogs run on the screen. false: refused (Fail).
    bool InitiateSpell(int32_t spell, bool creatureSpell);

    // The target handlers' file statics (process-wide in the original, -1 / 0 at the start): g_castSpellIndexToCastOn
    // GOG 0x688324, g_castWallIndexToCastOn 0x688328 (never reset), the Teleport handlers' 0x68832c / 0x688330 and
    // 0x688334 / 0x688338, the Sacrifice handlers' 0x68831c with its flag 0x6a3cd4 and 0x688320 with 0x6a3cd8.
    struct TargetStatics {
        int32_t castSpellIndex = -1, castWallIndex = -1;
        int32_t teleportArmyHex = -1, teleportPreviousHex = -1, teleportHoverHex = -1, teleportDestinationHex = -1;
        int32_t sacrificeBeneficiaryLastIndex = -1, sacrificeLastIndex = -1;
        uint8_t sacrificeBeneficiaryValid = 0;
        int32_t sacrificeValid = 0;
    };
    static TargetStatics targetStatics_;

private:
    int ProcessCombatMsg(Message& msg);
    void MouseMove(const Message& msg);
    void Deselect(int32_t id);
    void KeyDown(int32_t code);
    void RightClick(int32_t newIndex);
    void ViewCastleBallista(bool quickInfo);
    std::optional<int32_t> ViewSpellBook();
    std::optional<int32_t> RunTargetDialog(int32_t spell, bool creatureSpell, combat::TargetDialog kind);
    // The running target dialog's state, reached through castWait_ (the dialog handlers are plain functions): the
    // order's spell and creature flag, the cell taken (-1 cancelled, -2 none yet).
    struct CastWait {
        CombatManager* self = nullptr;
        int32_t spell = -1;
        bool creatureSpell = false;
        int32_t hex = -2;
    };
    static CastWait* castWait_;
    // The target handlers (doDialog's handlers, GOG 0x5a3070 / 0x5a3250 / 0x5a3570 / 0x5a37d0 / 0x5a2d00 / 0x5a2e90).
    static int HandleCastSpell(Message& m);
    static int HandleCastWallSpell(Message& m);
    static int HandleCastTeleport(Message& m);
    static int HandleGetTeleportDestination(Message& m);
    static int HandleSacrificeBeneficiary(Message& m);
    static int HandleCastSacrifice(Message& m);
    void CheckChangeHighlighter(int32_t index);
    void UnshowPanels();
    void ShowInfoPanels(int32_t gridIndex);
    // A viewSpells message: GENERAL_TEXT's line, the artifact refusals formatted with the heroes' and artifacts' names.
    std::string SpellBookMessage(int32_t text) const;
    // combatManager::showCreatureSpellError GOG 0x4922f0 (buffer, current stack): why the current archangel, pit lord
    // or ogre mage cannot cast on the hovered cell's stack (or the side's newest corpse there). nullopt: no message.
    std::optional<std::string> CreatureSpellError(combat::StackRef cur);
    // updateSpellTarget GOG 0x59f700: the hover of handleCastSpell (and updateSpellTargetFromMouse): the hex when it is
    // a valid target, else -1.
    int32_t UpdateSpellTarget(int32_t spell, bool creatureSpell, int32_t hex);
    void HintTexts(SpellHintTexts& t, std::vector<std::string>& keep);
    std::optional<int32_t> CastingHeroLevel(int32_t spell);
    void TargetAccepted(int32_t spell, int32_t hex, int32_t frame, int32_t set, bool first, bool sourcePicked,
                        bool highlighter);
    void TargetRefused(int32_t spell, int32_t hex, int32_t line);
    void Fail(const std::string& what);
    std::optional<std::string> CreatureSpellCursorText(combat::StackRef cur);
    std::string gText_;  // g_text as combatMessage(command) last formatted it (its arms that leave it as it was)
    std::string EstimatedDamageText(combat::StackRef cur, combat::StackRef target, bool ranged, int32_t distance);
    std::optional<bool> Computer();

    Ui& ui_;
    CombatScreen& screen_;
    CombatView& view_;
    CombatWindow& window_;
    combat::Battle& b_;
    CombatManagerWorld& world_;
    Message* current_ = nullptr;  // the message main is processing (processCombatMsg's)
};

}  // namespace h3::ui
