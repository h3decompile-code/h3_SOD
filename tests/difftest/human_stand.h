#pragma once
// The human side's stand for the battle diff tests (diff_combat_human.cpp, diff_combat_loop.cpp): the image's drawing,
// cursor, view windows and input calls stubbed, normalDialog answering from a script, the combat manager's screen
// rectangles set (their static initialisers do not run in the stand), and a human's turn chosen at random on our
// model and replayed on the image (clicks as processCombatMsg's mouse move and select do them, buttons through
// processCombatMsg).
#include <windows.h>

#include <cstdint>
#include <memory>
#include <random>
#include <vector>

#include "difftest/combat_stand.h"
#include "h3/combat/battle_loop.h"
#include "h3/combat/human.h"

namespace human_stand {

namespace hc {
constexpr ref::Addr kIsComputerArmy = {0x474520, 0x474b80};  // thiscall cm::(army*) -> u8
constexpr ref::Addr kIsComputerNow = {0x4744d0, 0x474b30};   // thiscall cm::() -> u8
constexpr ref::Addr kGridIndex = {0x464380, 0x464930};       // thiscall cm::(x, y) -> int
constexpr ref::Addr kGetCommand = {0x475dc0, 0x476420};      // thiscall cm::(hex) -> int
constexpr ref::Addr kDirections = {0x473fc0, 0x474620};      // thiscall cm::(hex)
constexpr ref::Addr kMouseDir = {0x474330, 0x474990};        // thiscall cm::(x, y, hex) -> u8
constexpr ref::Addr kDoCommand = {0x476500, 0x476b60};       // thiscall cm::(command)
constexpr ref::Addr kProcessMsg = {0x4746b0, 0x474d10};      // thiscall cm::(message&) -> int
constexpr ref::Addr kGetControl = {0x477c00, 0x478260};      // thiscall cm::()
// Drawing and windows the tested paths reach, stubbed while a Patches object lives.
constexpr ref::Addr kSetPointer = {0x50cea0, 0};      // thiscall mouseManager::(frame, set)
constexpr ref::Addr kForceMouseMove = {0x4eccd0, 0};  // thiscall inputManager::()
constexpr ref::Addr kFlushInput = {0x4ec640, 0};      // thiscall inputManager::flush()
constexpr ref::Addr kDrawFrame = {0x493fc0, 0};       // thiscall cm::(6 args)
constexpr ref::Addr kUpdateGrid = {0x4934b0, 0};      // thiscall cm::(2 args)
constexpr ref::Addr kViewArmy = {0x468440, 0};        // thiscall cm::(army*, quick)
constexpr ref::Addr kViewTowers = {0x479cb0, 0};      // thiscall cm::(quick)
constexpr ref::Addr kNormalDialog = {0x4f6c00, 0};    // fastcall normalDialog(text, type, 10 more)
// Globals.
constexpr ref::Addr kConfig = {0x6987a8, 0};          // configStruct (+0x3c.. the combat options)
constexpr ref::Addr kGoSolo = {0x691259, 0x690279};
constexpr ref::Addr kWindowManager = {0x6992d0, 0};   // heroWindowManager* (+0x38 m_dialogReturn)
constexpr ref::Addr kSurrenderCost = {0x695080, 0x6940a0};
// combatManager's screen rectangles (SLimitData: min x, min y, max x, max y): the main building, the upper tower,
// the right hero, the left hero.
constexpr ref::Addr kLimits[4] = {{0x694ef8, 0}, {0x694f28, 0}, {0x694f40, 0}, {0x694f58, 0}};
constexpr int32_t kLimitValues[4][4] = {{742, 160, 799, 337}, {564, 0, 651, 85}, {741, 16, 799, 127}, {0, 16, 57, 127}};
constexpr uint32_t kPlayers = 0x20ad0, kPlayerSize = 0x168;
}  // namespace hc

// The image's entry jumps to a thunk while the object lives.
class EntryPatch {
public:
    EntryPatch(ref::Addr func, const void* thunk);
    ~EntryPatch();
    EntryPatch(const EntryPatch&) = delete;
    EntryPatch& operator=(const EntryPatch&) = delete;

private:
    uint8_t* at_;
    uint8_t saved_[5] = {};
};

// The stubs, the dialog script and the screen rectangles (the window manager slot filled when empty).
class Patches {
public:
    Patches();
    ~Patches();
    // normalDialog's answers from now on (questions consume them in order; every dialog is counted).
    static void Script(const std::vector<uint8_t>& answers);
    static int Dialogs();

private:
    std::vector<std::unique_ptr<EntryPatch>> patches_;
    std::vector<uint8_t> windowManager_;
    uint32_t savedWm_ = 0;
};

// The image's config combat options and g_goSolo from the model's.
void WriteOptions(const h3::combat::CombatOptions& o);

// A point inside the hex (its centre, moved by up to 21 x 20 pixels).
void PointIn(std::mt19937& r, int32_t hex, int32_t& x, int32_t& y);
// processCombatMsg's mouse move onto the cell under (x, y) and the select there, with the image's functions (the
// quick combat option must be off).
void ImageClick(combat_stand::AttackStand& s, int32_t x, int32_t y);

// One input of a human's turn: a button (its widget id), or a click at (x, y) when button is 0.
struct HumanInput {
    int32_t button = 0;
    int32_t x = 0, y = 0;
};
struct HumanTurn {
    std::vector<HumanInput> inputs;
    bool endPlacement = false;   // the last input ended the placement (replayed in a quick combat)
    bool autoCombat = false;     // the auto combat toggle turned on (getControl ran)
};
struct TurnCounters {
    int turns = 0, clicks = 0, buttons = 0, endPlacements = 0, autoOn = 0, fallbacks = 0;
    int commands[23] = {};
};

// A human's turn on our model in a visible battle (b.field.hidden false while it runs): up to a few random inputs
// — clicks on enemies, own stacks or any cell, buttons — until an action is chosen, the placement ends or auto combat
// takes over; without one, defend (wait in the placement). The end of the placement runs resetRound and nextArmy in
// the hidden battle. nullopt: the model refused.
std::optional<bool> ChooseHumanTurn(std::mt19937& r, h3::combat::Battle& b, h3::combat::LoopInputs& in,
                                    const h3::combat::PathConstants& pk, const h3::combat::CombatContext& c,
                                    h3::Random& rng, HumanTurn& turn, TurnCounters& counters);
// The same inputs on the image (the quick combat option off around the visible parts).
void ReplayHumanTurn(combat_stand::AttackStand& s, const HumanTurn& turn);

}  // namespace human_stand
