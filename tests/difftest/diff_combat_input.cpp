// The combat screen's input (Diff_CombatInput): see combat_input.h. Each battle of ScreenTest's mode 8 gets the image's
// TCombatWindow (at combatManager +0x132fc) and ours, the current stack's grid set up (updateGrid(0, 1): the search
// array both sides read), then random messages through the image's combatManager::processCombatMsg GOG 0x474d80 and
// ours: mouse moves over the cells, the heroes, the towers and the bar (the hint line, the pointer, the highlighter,
// the hero and creature panels at the three info levels), the keys (F5..F8, the log's scroll, F, T), right clicks on
// the field (rightClick: the stacks' quick view, the heroes' panels held by doQuickView, the towers) and on the
// window's widgets (processRightSelect), the buttons (defend, wait, retreat and surrender with their questions, the
// options window, the spell book, the placement's buttons) and the select on the field (doCommand). After each
// message the whole combat manager, the heroes, the dialogs' texts, the pointers, the windows the manager opens, the
// log's state and the panels' shown flags must match; the screen and the blits are compared at the end of the battle.
#include "difftest/combat_input.h"

#include <windows.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <vector>

#include "difftest/hd_picture.h"
#include "difftest/human_stand.h"
#include "difftest/throw_catch.h"
#include "h3/combat/battle_loop.h"
#include "h3/combat/hd_quick_finish.h"
#include "h3/combat/siege.h"
#include "h3/mod/options.h"
#include "h3/ui/combat/combat_manager.h"
#include "h3/ui/combat/combat_options.h"
#include "h3/ui/combat/combat_view.h"
#include "h3/ui/combat/combat_window.h"
#include "h3/ui/combat/sodsp_hints.h"
#include "h3/ui/sprite.h"
#include "test.h"

using namespace combat_stand;
using namespace h3::combat;

namespace combat_input {

namespace {

namespace ci {  // GOG addresses
constexpr uistand::GogAddr kProcessCombatMsg = 0x474d80;  // thiscall (message&) -> int
constexpr uistand::GogAddr kWindowCtor = 0x4721d0, kWindowDtor = 0x472900, kDrawWindow = 0x4732f0;
constexpr uistand::GogAddr kViewArmy = 0x468860;            // thiscall (army*, int quick), ret 8
// viewSpells' book (the spell book's own tests build it): the constructor's, doModal(0)'s and the destructor's calls.
constexpr uistand::GogAddr kSpellbookCtorCall = 0x59ea09, kSpellbookModalCall = 0x59ea1d, kSpellbookDtorCall = 0x59ea2f;
constexpr uistand::GogAddr kSoundManager = 0x6993c4;  // TCombatOptionsWindow's constructor reads its DirectSound flag
constexpr uistand::GogAddr kOptionsModalCall = 0x4686e0;    // combatSystemOptions' TCombatOptionsWindow::doModal() call
constexpr uistand::GogAddr kWritePrefs = 0x50c1b0;          // the registry (the installed game's options): not written
constexpr uistand::GogAddr kUpdateGrid = 0x493930;          // thiscall (postGridIsClean, setupGrid) -> int
constexpr uistand::GogAddr kSetCombatGrid = 0x479fc0;       // thiscall (showEntireGrid, showMouseHex, gridLevel, u8 drawItNow)
constexpr uistand::GogAddr kSmallFont = 0x698a08;
constexpr uint32_t kWindowSize = 0x8c;
// initializeHelpText's tables and g_helpText (0x6a7518): its stores lie in [0x6a52c8, 0x6a7ec0).
constexpr uistand::GogAddr kHelpTablesFrom = 0x6a52c8, kHelpTablesTo = 0x6a7f00;
}  // namespace ci
// The words of that range initializeHelpText changed (offset, the value before): put back by Release. Only those: the
// range also holds other text tables' globals the test's resources may reload meanwhile.
std::vector<std::pair<uint32_t, uint32_t>> g_helpWords;

// The image's windows the manager opens, recorded (its other calls run).
std::vector<std::string> g_refCalls;
int32_t g_bookReturn = -1;
void __fastcall RefViewArmy(uint8_t* cm, void*, uint8_t* army, int quick) {
    if (!army) {  // hexcell::getArmy of an empty cell
        g_refCalls.push_back("viewArmy null " + std::to_string(quick));
        return;
    }
    const uint32_t flat = uint32_t((army - cm - kStacksOffset) / kBattleStackSize);
    g_refCalls.push_back("viewArmy " + std::to_string(flat / kStacksPerSide) + "/" + std::to_string(flat % kStacksPerSide) +
                         " " + std::to_string(quick));
}
void __fastcall RefSpellbookModal(void*, void*, int) {
    g_refCalls.push_back("spellbook");
    std::memcpy(static_cast<uistand::Stand*>(uistand::Current())->refWm + 0x38, &g_bookReturn, 4);
}
void __fastcall RefOptionsModal(void*, void*) { g_refCalls.push_back("options"); }
void __fastcall RefSpellbookCtor(void*, void*, void*, void*, int, int) {}
void __fastcall RefSpellbookDtor(void*, void*) {}
uint8_t g_soundManager[0x200] = {};

// combatManager::main's network part (uitest7): a battle where the other machine has the control runs its messages
// through main (GOG 0x4740d0) on both sides, and now and then a message of the session comes first - a chat line, the
// end of the placement, a dropped player (CCombatMainMsg's action is not sent: it would play the action). The image's
// getRemoteData(1, 0) hands over the step's message, destroyMsg, receiveChat and handleCombatPlayerDrop (the battle
// goes on) are logged; ours is h3::combat::LoopNet.
constexpr uistand::GogAddr kMain = 0x4740d0;              // thiscall combatManager::main(message&) -> int
constexpr uistand::GogAddr kGetRemoteData = 0x554400;     // fastcall (u8 remove, u8* wasCompressed) -> CNetMsg*
constexpr uistand::GogAddr kDestroyMsg = 0x555910;        // thiscall CNetMsg::destroy... (the CMessageKill's delete)
constexpr uistand::GogAddr kReceiveChat = 0x554a20;       // fastcall (char* text, int fromWho)
constexpr uistand::GogAddr kHandlePlayerDrop = 0x47a500;  // thiscall combatManager::handleCombatPlayerDrop(dpid, message&)
constexpr uistand::GogAddr kTimers = 0x698998;            // g_timers[]
constexpr uistand::GogAddr kProcessingAction = 0x6989ec;  // g_processingCombatAction
constexpr uistand::GogAddr kChatChanged = 0x69d7c4, kChatKilled = 0x69d7d4;  // g_chatMan (0x69d7b0) +0x14, +0x24
// uitest8: the network battle's own sends and the auto-combat / solo seat flags.
constexpr uistand::GogAddr kTransmit = 0x5545f0;          // fastcall transmitRemoteData(CNetMsg*, int dest, u8, u8) -> bool
constexpr uistand::GogAddr kSetAbortPopup = 0x557910;     // thiscall CNetMsgHandler::setAbortPopupMsg(CNetMsg*)
constexpr uistand::GogAddr kCombatMessage = 0x472e90;    // thiscall TCombatWindow::combatMessage(text, keep, priority)
constexpr uistand::GogAddr kGoSolo = 0x691209;            // g_goSolo (byte)
constexpr uistand::GogAddr kRemoteOn = 0x69954c;          // g_remoteOn
constexpr uistand::GogAddr kControlNetPos = 0x69773c;     // g_combatControlNetPos[2]
constexpr int32_t kNetPos[2] = {3, 6};            // the two seats the stand gives the sides in a network battle
alignas(4) uint8_t g_netMsg[0x80] = {};
bool g_netPending = false;
bool g_dropAnswer = false;  // handleCombatPlayerDrop's answer (true: the battle ends with the abort popup)
std::vector<std::string> g_refNet;
void* __fastcall RefGetRemoteData(int, int) {
    if (!g_netPending) return nullptr;
    g_netPending = false;
    return g_netMsg;
}
void __fastcall RefDestroyMsg(void*, void*) { g_refNet.push_back("destroy"); }
void __fastcall RefReceiveChat(const char* text, int from) {
    g_refNet.push_back("chat " + std::to_string(from) + " " + (text ? text : ""));
}
int __fastcall RefPlayerDrop(void*, void*, uint32_t dpid, void*) {
    g_refNet.push_back("drop " + std::to_string(dpid));
    return g_dropAnswer ? 1 : 0;
}
void __fastcall RefSetAbortPopup(void*, void*, void*) { g_refNet.push_back("abort popup"); }
int __fastcall RefTransmit(const uint8_t* msg, int dest, int, int) {
    int32_t sub = 0;
    if (msg) std::memcpy(&sub, msg + 8, 4);
    int32_t action[4] = {};
    if (msg && sub == LoopNet::kRsCombatMain) std::memcpy(action, msg + 0x14, sizeof action);
    g_refNet.push_back("transmit " + std::to_string(sub) + " to " + std::to_string(dest) + " action " +
                       std::to_string(action[0]) + "," + std::to_string(action[1]) + "," + std::to_string(action[2]) +
                       "," + std::to_string(action[3]));
    return 1;
}

// The line combatManager::combatMessage(command) gives the window: the text argument of its last call. g_text holds the
// game's own line only; on the HD stand SoD_SP's hook of that call (ENG 0x492e4f) passes its own text (the kills instead
// of the closing bracket).
std::string g_refHint;
bool g_refHintShown = false;
uint32_t g_combatMessageBody = 0;  // the entry past its first instructions
void __stdcall NoteHint(const char* text) {
    g_refHint = text ? text : "";
    g_refHintShown = true;
}
__declspec(naked) void CombatMessageNoted() {
    __asm {
        push ecx
        mov eax, [esp + 8]
        push eax
        call NoteHint
        pop ecx
        push ebp  // the entry's first five bytes
        mov ebp, esp
        push -1
        jmp dword ptr [g_combatMessageBody]
    }
}
// The same where a mod's jump stands at the entry (SoD_SP's panels on a larger screen): on to the mod's handler.
__declspec(naked) void HookedCombatMessageNoted() {
    __asm {
        push ecx
        mov eax, [esp + 8]
        push eax
        call NoteHint
        pop ecx
        jmp dword ptr [g_combatMessageBody]
    }
}
// TCombatWindow::combatMessage noted and run, for a scope.
class HintRecorder {
public:
    HintRecorder() {
        g_refHint.clear();
        g_refHintShown = false;
        static const uint8_t kEntry[5] = {0x55, 0x8b, 0xec, 0x6a, 0xff};
        const uint32_t at = kCombatMessage;
        constexpr uint8_t kJump = 0xe9;
        if (*reinterpret_cast<const uint8_t*>(uintptr_t(at)) == kJump) {
            int32_t rel;
            std::memcpy(&rel, reinterpret_cast<const void*>(uintptr_t(at + 1)), sizeof rel);
            g_combatMessageBody = at + 5 + uint32_t(rel);
            patch_ = std::make_unique<uistand::BytePatch>(at, uistand::Jump(at, reinterpret_cast<const void*>(&HookedCombatMessageNoted)));
            return;
        }
        if (std::memcmp(reinterpret_cast<const void*>(uintptr_t(at)), kEntry, sizeof kEntry) != 0) {
            test::Fail(__FILE__, __LINE__, "TCombatWindow::combatMessage's entry is not the original's");
            return;
        }
        g_combatMessageBody = at + 5;
        patch_ = std::make_unique<uistand::BytePatch>(at, uistand::Jump(at, reinterpret_cast<const void*>(&CombatMessageNoted)));
    }

private:
    std::unique_ptr<uistand::BytePatch> patch_;
};

std::vector<uint8_t> CallTo(uint32_t at, const void* target) {
    const int32_t rel = int32_t(uint32_t(uintptr_t(target)) - (at + 5));
    std::vector<uint8_t> b(5, 0xe8);
    std::memcpy(b.data() + 1, &rel, 4);
    return b;
}

void* g_fonts[3] = {};  // g_smallFont, g_medFont, g_bigFont (references taken by Arm)
struct Totals {
    int cases = 0, messages = 0, refused = 0, moves = 0, keys = 0, rights = 0, buttons = 0, selects = 0;
    int obstacleMoves = 0, obstacleLines = 0;  // CMB-F02: moves onto an obstacle with "show blocked hexes" on; lines
    int panels = 0, calls = 0, dialogs = 0, grids = 0, mainBattles = 0, netMessages = 0, chatSteps = 0;
    int autoCombat = 0, goSolo = 0, network = 0, controlMain = 0, actionsSkipped = 0, fewMoves = 0, packFaults = 0, heroFaults = 0, dropped = 0, sends = 0;
    int towerActs = 0, towerMain = 0, catapultActs = 0, resets = 0;
    int hints = 0, hintsOutOfRange = 0;  // uitest11: combatMessage(command) called directly
    int dragonKeys = 0, dragonDialogs = 0, dragonCast = 0, dragonNoHero = 0;  // uitest21: F with its target dialog
    int hypnotizedDragons = 0;  // COV-4
    int humanTents = 0;         // COV-4: a human's first aid tent acting (its hero with First Aid)
    int noShotHints = 0;  // COV-4: the no-command hint of a shooter with no shots and a target
} g_t;

// The image's main. On a screen wider than 955 HD's handler 0x01048ec0 goes around it, whatever the option says; its hook
// shares the address with others, so it is not kept in the image: the same calls of the image's hero panels are made
// here (HdCombat_HeroInfo compares the handler itself with CombatManager::Main's rule). The whole-picture runs keep all
// of HD's hooks, that handler with them.
void HdMain(uint8_t* cm, uint8_t* rw, uistand::RefMessage& rm, bool hd, uint16_t (&mana)[2]) {
    using h3::ui::HdHeroInfo;
    hd = hd && !hdpicture::Asked() && h3::ui::Layout().w > HdHeroInfo::kWiderThan;
    const bool key = rm.id == h3::ui::kMsgKeyDown;
    const bool stays = hd && h3::mod::Current().hd.alwaysHeroInfo && int32_t(U32At(reinterpret_cast<const uint8_t*>(uintptr_t(0x698818)))) != 0;
    for (int side = 0; hd && !key && stays && side < 2; ++side) {
        const uint32_t hero = U32At(cm + 0x53cc + 4 * side);
        uint8_t* panel = reinterpret_cast<uint8_t*>(uintptr_t(U32At(rw + 0x74 + 4 * side)));
        if (!hero || int32_t(U32At(reinterpret_cast<const uint8_t*>(uintptr_t(0x6987cc)))) != 0) continue;
        uint16_t now = 0;
        std::memcpy(&now, reinterpret_cast<const uint8_t*>(uintptr_t(hero)) + 0x18, 2);
        if (mana[side] != now) panel[0x58] = 0;
        mana[side] = now;
        if (panel[0x58]) continue;
        ref::CallThis<void>(ref::Addr{0x46c760, 0} /* GOG 0x46cc10 */, Vp(panel), hero, U32At(cm + 0x53cc + 4 * (1 - side)),
                            uint32_t(int32_t(U32At(cm + 0x53c0)) == 2));
        ref::CallThis<void>(ref::Addr{0x46c940, 0}, Vp(panel));
    }
    ref::CallThis<int32_t>(kMain, Vp(cm), &rm);
    for (int side = 0; hd && key && side < 2; ++side)  // (HD's unShow leaves them while they stay)
        ref::CallThis<void>(ref::Addr{0x46c9c0, 0}, Vp(reinterpret_cast<void*>(uintptr_t(U32At(rw + 0x74 + 4 * side)))));
}

// SoD_SP's hint line of an attack (0x1000ba96) reads the flags of the acting stack without a check: a stand's battle with
// none faults there, a game has one. Ours keeps the game's line (sodsp_hints.cpp). True: this was that fault; the damage
// range it leaves for the next hint is taken away on both sides.
bool FaultInAttackHint() {
    constexpr uint32_t kReadsActingStack = 0xba96, kDamageHigh = 0x69a28;
    uint8_t* dll = reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll"));
    if (!dll || throwcatch::g_faultAt != uint32_t(uintptr_t(dll)) + kReadsActingStack) return false;
    std::memset(dll + kDamageHigh, 0, 2 * sizeof(int32_t));
    h3::ui::SodSpDamage() = {};
    return true;
}

// A side without a hero, on HD's stand: SoD_SP's line of a spell's target (0x1000bbe0) reads the hero's bonus (0x4e59d0) and
// faults; the game's own hint of a ballista's attack reads the hero's attack (0x4435e6), in a battle no game has: the machine
// comes with a hero.
bool FaultWithoutHero(const h3::combat::Battle& b) {
    if (!GetModuleHandleA("HD_SOD.dll") || (b.field.heroes[0] && b.field.heroes[1])) return false;
    constexpr uint32_t kSpellBonus = 0x4e5a02, kBallista = 0x4435e6;
    return throwcatch::g_faultAt == kBallista || (h3::mod::SodSpLoaded() && throwcatch::g_faultAt == kSpellBonus);
}

// SoD_SP's hint of a damage spell calls getSpellDamageBonus (0x4e59d0) for the casting side's hero: without one it reads
// the artifacts at 0x12d. Ours leaves the hint as it was (sodsp_hints.cpp).
bool FaultInSpellHint() {
    constexpr uint32_t kReadsArtifacts = 0x4e5a02;
    return GetModuleHandleA("SoD_SP.dll") && throwcatch::g_faultAt == kReadsArtifacts;
}

// SoD_SP's queue as each side shows it: the first cell that differs, for the report beside the pixels.
std::string QueueDifference(const uint8_t* cm, const h3::ui::SodSpPanels& ours) {
    constexpr uint32_t kCells = 0x6768c, kCellSize = 0x14;  // SoD_SP.dll: the stack, the round, the player
    const uint8_t* dll = reinterpret_cast<const uint8_t*>(GetModuleHandleA("SoD_SP.dll"));
    if (!dll || !ours.set.queue) return "";
    for (size_t i = 0; i < ours.Cells().size(); ++i) {
        const uint8_t* cell = dll + kCells + i * kCellSize;
        const uint32_t stack = U32At(cell);
        const int n = stack ? int((stack - uint32_t(uintptr_t(cm + kStacksOffset))) / kBattleStackSize) : -1;
        const h3::ui::QueueCell& c = ours.Cells()[i];
        const int mine = c.stack.Null() ? -1 : c.stack.side * kStacksPerSide + c.stack.index;
        if (n != mine || int32_t(U32At(cell + 4)) != c.round || int32_t(U32At(cell + 8)) != c.player)
            return "queue cell " + std::to_string(i) + ": stack " + std::to_string(n) + " round " + std::to_string(int32_t(U32At(cell + 4))) +
                   " player " + std::to_string(int32_t(U32At(cell + 8))) + " / " + std::to_string(mine) + " " + std::to_string(c.round) +
                   " " + std::to_string(c.player) + " ";
    }
    return "";
}

// HD.TE's hover statics (HD_SOD.dll, HdCombatHover) outlive a battle on both sides. A step ours refused did not run in the
// image, so each case starts them anew, alike.
struct HdHoverStatics {
    HdHoverStatics() {
        h3::combat::HdCombatHoverState() = h3::combat::HdCombatHover{};
        uint8_t* dll = reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll"));
        if (!dll) return;
        const auto put = [&](uint32_t rva, int32_t v) { std::memcpy(dll + rva, &v, sizeof v); };
        put(0x119da4, 0);   // the stack whose reach is shown
        put(0x119db0, 0);   // Ctrl or Shift down
        put(0x119aac, 0);   // the key was Ctrl
        put(0x114944, 1);   // the reach may be drawn
        put(0x114914, -1);  // the last attack cursor and its hex
        put(0x11491c, -1);
    }
    // The attack shadow's statics after a step: HD's and ours, "" when alike.
    static std::string Difference() {
        const uint8_t* dll = reinterpret_cast<const uint8_t*>(GetModuleHandleA("HD_SOD.dll"));
        if (!dll) return "";
        int32_t cursor, hex;
        std::memcpy(&cursor, dll + 0x114914, sizeof cursor);
        std::memcpy(&hex, dll + 0x11491c, sizeof hex);
        const h3::combat::HdCombatHover& h = h3::combat::HdCombatHoverState();
        if (cursor == h.lastCursor && hex == h.lastHex) return "";
        return "attack shadow " + std::to_string(cursor) + ", " + std::to_string(hex) + " / " +
               std::to_string(h.lastCursor) + ", " + std::to_string(h.lastHex) + " ";
    }
};

// Debugging (H3_INPUT_WATCH=<combat manager offset>): a hardware write watch on that byte while the image's
// processCombatMsg runs; each write prints the writer's address.
uintptr_t g_watch = 0;
HANDLE g_mainThread = nullptr;
LONG CALLBACK WatchVeh(EXCEPTION_POINTERS* e) {
    if (e->ExceptionRecord->ExceptionCode != EXCEPTION_SINGLE_STEP || !g_watch) return EXCEPTION_CONTINUE_SEARCH;
    std::fprintf(stderr, "    [watch] write at eip %08lx (byte %02x)\n", e->ContextRecord->Eip,
                 *reinterpret_cast<uint8_t*>(g_watch));
    e->ContextRecord->Dr6 = 0;
    return EXCEPTION_CONTINUE_EXECUTION;
}
DWORD WINAPI SetWatch(LPVOID on) {
    SuspendThread(g_mainThread);
    CONTEXT ctx{};
    ctx.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    GetThreadContext(g_mainThread, &ctx);
    ctx.Dr0 = on ? DWORD(g_watch) : 0;
    ctx.Dr7 = on ? 0x00010001u : 0;  // L0, write, one byte
    SetThreadContext(g_mainThread, &ctx);
    ResumeThread(g_mainThread);
    return 0;
}
void Watch(bool on) {
    if (!g_watch) return;
    if (!g_mainThread) {
        DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_mainThread, 0, FALSE,
                        DUPLICATE_SAME_ACCESS);
        AddVectoredExceptionHandler(1, &WatchVeh);
    }
    HANDLE t = CreateThread(nullptr, 0, &SetWatch, on ? reinterpret_cast<LPVOID>(1) : nullptr, 0, nullptr);
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
}

int32_t I32(const uint8_t* p) {
    int32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

// uitest21: the target dialog of a faerie dragon's F (initiateSpell's doDialog with handleCastSpell GOG 0x5a3070): both
// sides' input feeders (process1WindowsMessage, called by the dialog loops) post the step's script one entry at a time
// whenever the queue is empty (an entry of two mouse moves: the handler's queued-move test), then Escape (the
// dialog's cancel) for good.
std::deque<std::vector<h3::ui::Message>> g_refDialogScript, g_myDialogScript;
int g_refDialogEscapes = 0, g_myDialogEscapes = 0;
h3::ui::Message DialogEscape(int& count) {
    if (++count > 1000) {  // a dialog that does not end on Escape: a port bug (the watchdog would wait for nothing)
        std::fprintf(stderr, "    input: the target dialog does not end\n");
        std::fflush(stderr);
        std::abort();
    }
    h3::ui::Message m{};
    m.id = h3::ui::kMsgKeyDown;
    m.codeX = h3::ui::kKeyEscape;
    return m;
}
void RefDialogFeed() {
    uistand::Stand* st = uistand::Current();
    if (!st || st->RefInputHead() != st->RefInputTail()) return;
    if (g_refDialogScript.empty()) return st->PostRef(DialogEscape(g_refDialogEscapes));
    for (const h3::ui::Message& m : g_refDialogScript.front()) st->PostRef(m);
    g_refDialogScript.pop_front();
}
void MyDialogFeed() {
    uistand::Stand* st = uistand::Current();
    if (!st || st->input->head != st->input->tail) return;
    if (g_myDialogScript.empty()) return st->input->Post(DialogEscape(g_myDialogEscapes));
    for (const h3::ui::Message& m : g_myDialogScript.front()) st->input->Post(m);
    g_myDialogScript.pop_front();
}
// The target handlers' file statics (h3::ui::CombatManager::TargetStatics), the image's addresses in that order.
constexpr uistand::GogAddr kTargetStatics[] = {0x688324, 0x688328, 0x68832c, 0x688330, 0x688334, 0x688338, 0x68831c, 0x688320};
constexpr uistand::GogAddr kSacrificeBeneficiaryValid = 0x6a3cd4, kSacrificeValid = 0x6a3cd8;
std::vector<int32_t> StaticsOf(const h3::ui::CombatManager::TargetStatics& t) {
    return {t.castSpellIndex, t.castWallIndex, t.teleportArmyHex, t.teleportPreviousHex, t.teleportHoverHex,
            t.teleportDestinationHex, t.sacrificeBeneficiaryLastIndex, t.sacrificeLastIndex,
            int32_t(t.sacrificeBeneficiaryValid), t.sacrificeValid};
}
std::vector<int32_t> RefStatics() {
    std::vector<int32_t> v;
    for (uint32_t a : kTargetStatics) v.push_back(*reinterpret_cast<const int32_t*>(uintptr_t(a)));
    v.push_back(*reinterpret_cast<const uint8_t*>(uintptr_t(kSacrificeBeneficiaryValid)));
    v.push_back(*reinterpret_cast<const int32_t*>(uintptr_t(kSacrificeValid)));
    return v;
}
void SetRefStatics(const std::vector<int32_t>& v) {
    for (size_t k = 0; k < 8; ++k) *reinterpret_cast<int32_t*>(uintptr_t(kTargetStatics[k])) = v[k];
    *reinterpret_cast<uint8_t*>(uintptr_t(kSacrificeBeneficiaryValid)) = uint8_t(v[8]);
    *reinterpret_cast<int32_t*>(uintptr_t(kSacrificeValid)) = v[9];
}

}  // namespace

void Arm(uistand::Stand& st) {
    st.Patch(ci::kWritePrefs, {0xc3});
    st.Patch(ci::kViewArmy, uistand::Jump(ci::kViewArmy, reinterpret_cast<const void*>(&RefViewArmy)));
    st.Patch(ci::kSpellbookCtorCall, CallTo(ci::kSpellbookCtorCall, reinterpret_cast<const void*>(&RefSpellbookCtor)));
    st.Patch(ci::kSpellbookModalCall, CallTo(ci::kSpellbookModalCall, reinterpret_cast<const void*>(&RefSpellbookModal)));
    st.Patch(ci::kSpellbookDtorCall, CallTo(ci::kSpellbookDtorCall, reinterpret_cast<const void*>(&RefSpellbookDtor)));
    st.SetGlobal(ci::kSoundManager, uint32_t(uintptr_t(g_soundManager)));
    st.Patch(ci::kOptionsModalCall, CallTo(ci::kOptionsModalCall, reinterpret_cast<const void*>(&RefOptionsModal)));
    // combatManager's screen rectangles getGridIndex reads (their static initialisers do not run in the stand).
    for (int q = 0; q < 4; ++q)
        for (int k = 0; k < 4; ++k)
            st.SetGlobal(uint32_t(ref::Addr{human_stand::hc::kLimits[q].eng, 0}) + 4 * uint32_t(k),
                         uint32_t(human_stand::hc::kLimitValues[q][k]));
    // Help.txt's tables (processRightSelect's popups): initializeHelpText GOG 0x5b98b0. The tables point into the
    // Help.txt spreadsheet, which the stand's resources outlive only for this test: they are saved before and put back
    // by Release (a later test's TCombatWindow read the stale pointers into the freed sheet and faulted, 2026-11-14).
    std::vector<uint32_t> before((ci::kHelpTablesTo - ci::kHelpTablesFrom) / 4);
    std::memcpy(before.data(), reinterpret_cast<const void*>(uintptr_t(ci::kHelpTablesFrom)), before.size() * 4);
    ref::CallCdecl<uint8_t>(ref::Addr{0x5b9c20, 0} /* GOG 0x5b98b0 */);
    g_helpWords.clear();
    const uint32_t* now = reinterpret_cast<const uint32_t*>(uintptr_t(ci::kHelpTablesFrom));
    for (size_t k = 0; k < before.size(); ++k)
        if (now[k] != before[k]) g_helpWords.emplace_back(uint32_t(k), before[k]);
    static const char* const kFonts[3] = {"smalfont.fnt", "medfont.fnt", "bigfont.fnt"};
    for (uint32_t k = 0; k < 3; ++k) {
        if (!g_fonts[k]) g_fonts[k] = uistand::Stand::RefGetFont(kFonts[k]);
        st.SetGlobal(ci::kSmallFont + 4 * k, uint32_t(uintptr_t(g_fonts[k])));
    }
}

void Release() {
    uint32_t* words = reinterpret_cast<uint32_t*>(uintptr_t(ci::kHelpTablesFrom));
    for (const auto& [k, v] : g_helpWords) words[k] = v;
    g_helpWords.clear();
    for (void*& f : g_fonts) {
        if (!f) continue;
        const uint32_t vtable = U32At(static_cast<const uint8_t*>(f));
        ref::CallThis<void>(U32At(reinterpret_cast<const uint8_t*>(uintptr_t(vtable)) + 4), f);
        f = nullptr;
    }
}

void Report() {
    if (g_t.fewMoves) std::printf("    SoD_SP's queue with fewer moves than it reads: %d battles not compared further\n", g_t.fewMoves);
    if (g_t.heroFaults) std::printf("    a hint that reads the hero of a side without one: %d battles\n", g_t.heroFaults);
    if (g_t.packFaults) std::printf("    SoD_SP's hint of an attack without an acting stack: %d battles\n", g_t.packFaults);
    std::printf("    input: %d battles, %d messages (moves %d, keys %d, right clicks %d, buttons %d, selects %d, "
                "setCombatGrid %d), %d refused; panels shown %d, windows %d, dialogs %d; %d battles through main with "
                "%d network messages; %d steps with the chat changed\n",
                g_t.cases, g_t.messages, g_t.moves, g_t.keys, g_t.rights, g_t.buttons, g_t.selects, g_t.grids,
                g_t.refused, g_t.panels, g_t.calls, g_t.dialogs, g_t.mainBattles, g_t.netMessages, g_t.chatSteps);
    std::printf("    input (uitest8): auto combat %d, solo %d, network %d battles (%d sends); main with the control %d; "
                "%d cases ended where ours played an action (not compared further), %d dropped players ending the "
                "battle\n",
                g_t.autoCombat, g_t.goSolo, g_t.network, g_t.sends, g_t.controlMain, g_t.actionsSkipped, g_t.dropped);
    std::printf("    input (uitest8): an arrow tower acting in %d battles (%d through main), the catapult in %d\n",
                g_t.towerActs, g_t.towerMain, g_t.catapultActs);
    std::printf("    input (uitest8): resetMouse called directly %d times\n", g_t.resets);
    std::printf("    input (CMB-F02): moves onto an obstacle with \"show blocked hexes\" on %d, the obstacle's line shown %d\n",
                g_t.obstacleMoves, g_t.obstacleLines);
    std::printf("    input (uitest11): combatMessage(command) called directly %d times (%d with a stack of a type outside "
                "0..150; COV-4: %d no-command hints of a shooter with no shots and a target)\n", g_t.hints,
                g_t.hintsOutOfRange, g_t.noShotHints);
    std::printf("    input (uitest21): F for a faerie dragon %d times (%d of a side without a hero), %d target dialogs "
                "compared, %d ending in the cast; COV-4: %d hypnotized dragons, %d human tents\n", g_t.dragonKeys,
                g_t.dragonNoHero, g_t.dragonDialogs, g_t.dragonCast, g_t.hypnotizedDragons, g_t.humanTents);
}

void Prepare(std::mt19937& r, World& w, h3::ui::CombatScreen& scr) {
    Battle& b = w.b;
    b.thisNetHasControl = r() % 8 ? 1 : 0;
    if (r() % 2) {  // the acting stack: a side's first (a caster or a siege machine now and then)
        b.currentMonSide = int32_t(r() % 2);
        b.currentMonIndex = 0;
    }
    b.tacticsPhase = uint8_t(r() % 5 == 0);
    b.lastCellIndex = -1;
    b.lastCommand = -99;
    b.combatCommand = 0;
    b.autoCombat = 0;
    b.nextAction = 0;
    for (int q = 0; q < 2; ++q) b.spellsCast[size_t(q)] = int32_t(r() % 4 == 0);
    b.antiMagicGarrison = uint8_t(r() % 10 == 0);
    b.field.specialTerrain = r() % 6 == 0 ? 2 : int32_t(r() % 2);
    scr.prefs.armyInfoLevel = int32_t(r() % 3);
    // The highlighter is on a stack's cell (a stale one on an empty cell: the refusal, now and then).
    if (b.blueHighlight && b.field.cellSide[size_t(b.creatureAtMousePos)] < 0 && r() % 10) b.blueHighlight = 0;
    for (int k = 0; k < 2; ++k) {
        w.heroes[k].owner = int8_t(b.playerIds[size_t(k)]);  // the panels' colours
        w.heroes[k].name[sizeof w.heroes[k].name - 1] = 0;   // the questions read the name as a C string
        // The hero panel's portrait (akHeroTraits[portrait]: past the table the original copies a garbage name and
        // faults; ours refuses).
        if (w.heroes[k].picture >= 163) w.heroes[k].picture = decltype(w.heroes[k].picture)(r() % 163);
    }
    // The dead stacks (past the living ones) have no troops left (army::resetRound skips them; a poisoned corpse with
    // troops would show the pow effect without its sprite loaded).
    for (int side = 0; side < 2; ++side)
        for (int32_t i = b.stackCount[size_t(side)]; i < kStacksPerSide; ++i) b.stacks[size_t(side)][size_t(i)].count = 0;
    // The sides' human flags (+0x54a4) are the players' (combatManager::open sets them from game::isHuman).
    for (int k = 0; k < 2; ++k) b.notAi[size_t(k)] = uint8_t(r() % 3 != 0);
    if (b.playerIds[0] == b.playerIds[1]) b.notAi[1] = b.notAi[0];
    // uitest8: auto combat, the solo seat and a network battle now and then, from a copy of the stream (the earlier
    // draws stay as they were): processCombatMsg's and main's isComputerAction arms, the placement's end sent to the
    // other machine.
    std::mt19937 rx = r;
    rx.discard(4096);
    b.autoCombat = int32_t(rx() % 8 == 0);
    b.options.goSolo = uint8_t(rx() % 12 == 0);
    b.options.network = int32_t(rx() % 6 == 0);
    // The auto-combat options isComputerAction reads (g_config +0x3c creatures, +0x44 catapult, +0x48 ballista,
    // +0x4c first aid tent; +0x40 the spells): put into the image's g_config by Steps.
    b.options.autoCreatures = int32_t(rx() % 2);
    b.options.autoSpells = int32_t(rx() % 2);
    b.options.catapult = int32_t(rx() % 2);
    b.options.ballista = int32_t(rx() % 2);
    b.options.firstAidTent = int32_t(rx() % 2);
    // The walls standing, damaged or fallen in a siege (the generator leaves them fallen): the catapult's targets,
    // the towers' walls.
    if (b.field.siege > 0 && rx() % 4)
        for (int32_t& level : b.wallLevel) level = rx() % 4 ? int32_t(1 + rx() % 2) : 0;
    // An arrow tower of a citadel or castle acting now and then (main's automateTower: a human's tower - its hero
    // with Artillery - is aimed by the player), the defending hero given Artillery half of those times.
    if (b.field.siege >= 2 && rx() % 2 == 0) {
        for (int32_t i = 0; i < b.stackCount[1]; ++i) {
            const BattleStack& t = b.stacks[1][size_t(i)];
            if (t.type != kArrowTower || t.count <= 0 || (t.position != 0xfb && t.position != 0xfe && t.position != 0xff))
                continue;
            b.currentMonSide = b.currentActiveSide = 1;
            b.currentMonIndex = i;
            b.tacticsPhase = 0;
            if (w.hasHero[1] && rx() % 4) w.heroes[1].secSkill[20] = uint8_t(1 + rx() % 3);  // Artillery
            // The tower's wall standing (automateTower: a fallen tower is gone).
            const size_t wall = t.position == 0xfb ? 13 : t.position == 0xfe ? 14 : 5;
            if (b.wallLevel[wall] == 0 && rx() % 4) b.wallLevel[wall] = int32_t(1 + rx() % 2);
            break;
        }
    }
    // The catapult aimed by its hero (Ballistics; the generator's siege catapult) and single creatures
    // (combatMessage's last shot at one creature).
    if (b.stacks[0][0].type == 0x91 && w.hasHero[0] && b.field.siege > 0 && rx() % 2) {
        b.currentMonSide = b.currentActiveSide = 0;
        b.currentMonIndex = 0;
        w.heroes[0].secSkill[10] = uint8_t(rx() % 4);  // Ballistics (none now and then)
    }
    for (int side = 0; side < 2; ++side)
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i)
            if (b.stacks[size_t(side)][size_t(i)].count > 0 && rx() % 8 == 0) b.stacks[size_t(side)][size_t(i)].count = 1;
    // uitest21 (the same copy of the stream, after its earlier draws): the faerie dragons' spells from
    // chooseFaerieDragonSpell GOG 0x447510's lottery (setNextArmy draws one for the acting dragon; the generator's may be
    // any), and half of the times a side's first dragon acts (its F: initiateSpell's target dialog), with a spell left;
    // a side without a hero then on the magic plains half of the times (getSpellLevel of the null hero answers expert
    // there; updateSpellTarget's level is none, 0x59f748).
    // COV-4 (a stream of its own, seeded from a copy of the stream): in one battle in four the faerie dragons are
    // hypnotized (Hypnotize, +0x288): chooseFaerieDragonSpell on the screen then reads the other side's view
    // (GOG 0x4475ab).
    {
        std::mt19937 rc = r;
        std::mt19937 rh(rc() ^ 0x4475abu);
        if (rh() % 4 == 0)
            for (auto& sideStacks : b.stacks)
                for (BattleStack& x : sideStacks)
                    if (x.type == 0x86 && x.count > 0) {
                        x.spellDuration[60] = int32_t(1 + rh() % 3);
                        ++g_t.hypnotizedDragons;
                    }
    }
    static const int32_t kLottery[][2] = {{16, 22}, {17, 22}, {21, 21}, {15, 10}, {20, 10}, {19, 5}, {23, 5}, {22, 5}};
    for (auto& sideStacks : b.stacks)
        for (BattleStack& x : sideStacks) {
            if (x.type != 0x86) continue;
            int32_t roll = int32_t(rx() % 100);
            for (const auto& e : kLottery)
                if ((roll -= e[1]) < 0) {
                    x.faerieDragonSpell = e[0];
                    break;
                }
        }
    if (rx() % 2) {
        const int side = int(rx() % 2);
        for (int k = 0; k < 2; ++k) {
            const int sd = (side + k) % 2;
            BattleStack& x = b.stacks[size_t(sd)][0];
            if (b.stackCount[size_t(sd)] < 1 || x.type != 0x86 || x.count <= 0) continue;
            b.currentMonSide = sd;
            b.currentMonIndex = 0;
            const int32_t control = ControllingSide(x);
            b.currentActiveSide = control == 0 || control == 1 ? control : sd;
            b.tacticsPhase = 0;
            if (x.info.spellCharges == 0) x.info.spellCharges = int32_t(1 + rx() % 3);
            if (!w.hasHero[size_t(b.currentActiveSide)] && rx() % 2) b.field.specialTerrain = 1;
            break;
        }
    }
    // COV-4 (a stream of its own, seeded from a copy of the stream): in one battle in four a side's first aid tent
    // acts for a human player whose hero has First Aid, with a hurt stack beside it: main's automateFirstAidTent
    // leaves the turn to the player (GOG 0x473f9e..0x473fec).
    {
        std::mt19937 rc = r;
        rc.discard(2);
        std::mt19937 rt(rc() ^ 0x473f9eu);
        if (rt() % 4 == 0)
            for (int sd = 0; sd < 2; ++sd) {
                int32_t tent = -1, hurt = -1;
                for (int32_t i = 0; i < b.stackCount[size_t(sd)]; ++i) {
                    const BattleStack& x = b.stacks[size_t(sd)][size_t(i)];
                    if (x.count <= 0 || (x.info.flags & (kStackGone | 0x200000u))) continue;
                    if (x.type == 0x93 && tent < 0) tent = i;
                    else if (x.type != 0x93 && !(x.info.flags & kSiegeWeapon) && x.info.hitPoints > 1 && hurt < 0) hurt = i;
                }
                if (tent < 0 || hurt < 0 || !w.hasHero[size_t(sd)] || ControllingSide(b.stacks[size_t(sd)][size_t(tent)]) != sd)
                    continue;
                BattleStack& h = b.stacks[size_t(sd)][size_t(hurt)];
                h.healthLost = int32_t(1 + rt() % uint32_t(h.info.hitPoints - 1));
                w.heroes[size_t(sd)].secSkill[27] = uint8_t(1 + rt() % 3);  // First Aid
                b.currentMonSide = b.currentActiveSide = sd;
                b.currentMonIndex = tent;
                b.tacticsPhase = 0;
                b.notAi[size_t(sd)] = 1;
                if (b.playerIds[0] == b.playerIds[1]) b.notAi = {1, 1};  // one player's flag
                b.autoCombat = 0;
                b.options.goSolo = 0;
                b.thisNetHasControl = 1;
                ++g_t.humanTents;
                break;
            }
    }
}

void Steps(Case& c) {
    uistand::Stand& st = c.st;
    AttackStand& s = c.s;
    World& w = c.w;
    Battle& b = w.b;
    h3::ui::CombatScreen& scr = c.scr;
    uint8_t* cm = c.cm;
    std::mt19937& r = c.r;
    const std::string where = " case " + std::to_string(c.it);
    // The end of the placement runs resetRound and nextArmy: powEffect and the deaths read the stacks' sequences (the
    // stand's image sprites: a sequence the DEF lacks is a null record there).
    bool fullSprites = true;
    for (int side = 0; side < 2; ++side)
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            const h3::res::Def* icon = scr.stackSprites[size_t(side)][size_t(i)];
            if (!icon) {
                fullSprites = false;
                continue;
            }
            for (int seqNo : {0, 2, 3, 4, 5, 7, 8, 9, 10, 11, 12, 13})
                if (h3::ui::SpriteFrames(*icon, seqNo) <= 0) fullSprites = false;
        }
    ++g_t.cases;
    // The flags Prepare drew: g_goSolo and g_remoteOn are the image's globals (put back at the end).
    uint8_t& refGoSolo = *reinterpret_cast<uint8_t*>(uintptr_t(kGoSolo));
    int32_t& refRemoteOn = *reinterpret_cast<int32_t*>(uintptr_t(kRemoteOn));
    int32_t* refNetPos = reinterpret_cast<int32_t*>(uintptr_t(kControlNetPos));
    const uint8_t goSoloWas = refGoSolo;
    const int32_t remoteOnWas = refRemoteOn, netPosWas[2] = {refNetPos[0], refNetPos[1]};
    refGoSolo = b.options.goSolo;
    refRemoteOn = b.options.network ? 1 : 0;
    Put32(cm + 0x132c4, uint32_t(b.autoCombat));  // m_autoCombatOn (not in SerializeBattle: other stands set it alone)
    uint8_t* refConfig = reinterpret_cast<uint8_t*>(uintptr_t(uistand::ImageAddress(0x698758)));
    const bool sodSpPanels = hdpicture::Asked() && h3::mod::SodSpLoaded();
    if (sodSpPanels && !hdpicture::SodSpQueueDefined(cm)) {
        ++g_t.fewMoves;
        return;
    }
    uint8_t autoOptionsWere[0x14];
    std::memcpy(autoOptionsWere, refConfig + 0x3c, sizeof autoOptionsWere);
    Put32(refConfig + 0x3c, uint32_t(b.options.autoCreatures));
    Put32(refConfig + 0x40, uint32_t(b.options.autoSpells));
    Put32(refConfig + 0x44, uint32_t(b.options.catapult));
    Put32(refConfig + 0x48, uint32_t(b.options.ballista));
    Put32(refConfig + 0x4c, uint32_t(b.options.firstAidTent));
    g_t.autoCombat += b.autoCombat != 0;
    g_t.goSolo += b.options.goSolo != 0;
    g_t.network += b.options.network != 0;
    if (b.options.network) refNetPos[0] = kNetPos[0], refNetPos[1] = kNetPos[1];

    Put32(reinterpret_cast<uint8_t*>(uintptr_t(uistand::ImageAddress(0x698758))) + 0x70, uint32_t(scr.prefs.armyInfoLevel));  // g_config
    // The players have no towns (the morale and luck of the hero panels read the players' towns).
    LuckMoraleWorld lw;
    lw.masks = &s.masks;
    lw.mapKind = c.mapKind;
    for (int p = 0; p < 8; ++p) s.Game()[ca::kPlayers + size_t(p) * ca::kPlayerSize + 0x3e] = 0;
    for (int p = 0; p < 8; ++p) s.Game()[ca::kPlayers + size_t(p) * ca::kPlayerSize + 0xe1] = uint8_t(r() % 4 != 0);  // local
    for (int k = 0; k < 2; ++k)
        s.Game()[ca::kPlayers + size_t(b.playerIds[size_t(k)]) * ca::kPlayerSize + 0xe2] = b.notAi[size_t(k)];
    // getControl's network test reads game::isLocalHuman of the acting side's player (player +0xe1); ours keeps it per
    // side (+0x54a6): the same flags (uitest8).
    for (int k = 0; k < 2; ++k) {
        const int32_t player = b.playerIds[size_t(k)];
        b.localHuman[size_t(k)] = player >= 0 && player < 8 ? s.Game()[ca::kPlayers + size_t(player) * ca::kPlayerSize + 0xe1] : 0;
        // HD asks the player's record itself (playerData::isLocalHuman: +0xe1 local and +0xe2 human), as the battle's copy
        // is made in the game.
        if (hdpicture::Asked() && player >= 0 && player < 8 && !s.Game()[ca::kPlayers + size_t(player) * ca::kPlayerSize + 0xe2])
            b.localHuman[size_t(k)] = 0;
        cm[0x54a6 + size_t(k)] = b.localHuman[size_t(k)];
    }
    std::array<int32_t, 8> gold{};
    for (int p = 0; p < 8; ++p) {
        gold[size_t(p)] = int32_t(r() % 3 ? r() % 5000 : r() % 50);
        Put32(s.Game() + ca::kPlayers + size_t(p) * ca::kPlayerSize + 0xb4, uint32_t(gold[size_t(p)]));
    }

    // The windows: the image's at +0x132fc, ours with the link the screen draws the panels through.
    const bool placement = b.tacticsPhase != 0;
    uint8_t* rw = ImageNew(ci::kWindowSize);
    uistand::MakeImageBattleWindow(st.refScreen, rw, uint32_t(placement));
    Put32(cm + 0x132fc, uint32_t(uintptr_t(rw)));
    h3::ui::CombatWindowWorld cw;
    cw.texts = &s.db.texts;
    cw.panelPlayer = b.playerIds[size_t(b.currentActiveSide)];
    // game::getLocalPlayerGamePos GOG 0x4cea20: in the hot seat the current or the last human player.
    cw.localPlayer = ref::CallThis<int32_t>(ref::Addr{0x4ce6e0, 0}, Vp(s.Game()));
    cw.bothHuman = b.notAi[0] && b.notAi[1];
    cw.infoLevel = [&scr] { return scr.prefs.armyInfoLevel; };
    if (sodSpPanels) {  // its panels beside the field, as the game asks for them
        static const bool sprites = hdpicture::LoadSodSpBattleSprites();
        CHECK(sprites);
        hdpicture::OpenSodSpBattlePanels();
        cw.panels = h3::ui::SodSpPanelSet::Of(st.ui, b);
        cw.sodSpArchive = hdpicture::SodSpArchive();
    }
    std::vector<std::string> myHelp;
    cw.rightClickHelp = [&myHelp](const char* text, int, int) { myHelp.push_back(text ? text : ""); };
    // uitest14: g_chatMan's two flags drawFrame reads (CChatManager::chatChanged: m_changed +0x14, m_chatKilled
    // +0x24), set on some steps below. Ours without a chat host: its drawChatText draws the empty line, as the
    // image's patched one draws nothing (the stand's line is empty on both).
    h3::ui::advmap::ChatManager chat;
    chat.changed = 0;
    cw.chat = &chat;
    const std::vector<uint16_t> before = st.myScreen;
    auto window = std::make_unique<h3::ui::CombatWindow>(st.ui, cw, placement);
    if (uistand::g_surface.Large()) st.myScreen = before;  // as the image's (MakeImageBattleWindow)
    h3::ui::CombatWindowLink link(*window);
    scr.window = &link;
    ref::CallThis<void>(ci::kDrawWindow, Vp(rw), 1u, h3::ui::kAllWidgetsLow, h3::ui::kAllWidgetsHigh);
    window->DrawWindow(true, h3::ui::kAllWidgetsLow, h3::ui::kAllWidgetsHigh);
    if (window->panels) {  // as the game opens the battle
        window->panels->RefreshQueue(b);
        window->panels->DrawQuick();
    }
    if (uistand::g_surface.Large() || hdpicture::Asked()) {  // HD's window type (0x5e): the image's shows the window twice
        st.refBlits.clear();
        st.host.blits.clear();
    }

    // Ours: the view, the loop's inputs and the manager's world.
    h3::ui::CombatView view(scr, b, s.db);
    CombatSearch q;
    view.search = &q;
    view.path = &c.pk;
    const CombatContext ctx = s.Context(b.field, c.mapKind);
    view.context = &ctx;
    view.message = [&window](const std::string& text, bool keep, bool priority) {
        window->CombatMessage(text.c_str(), keep, priority);
    };
    std::vector<int>& myPointers = st.host.pointers;  // the manager's and the windows' pointers in call order
    // getControl GOG 0x4782d0's start (h3_game's): the input flushed unless auto combat or the solo seat, the combat
    // arrow while the manager is active (baseManager::m_status +0x34 is 1: the executive's state, read from the
    // image). uitest11: the stand had none (a state reached through main's RS_COMBAT_END_PLACEMENT outside the
    // placement showed it: the image's flush took a pending mouse move).
    view.placementEnded = [&window] { window->EndPlacementPhase(); };  // resetRound's computer placement end
    view.controlStart = [&] {
        if (!b.autoCombat && !b.options.goSolo) st.input->Flush();
        if (I32(cm + 0x34) == 1) myPointers.push_back(6 | (2 << 16));
    };
    view.mouseReset = [&](bool humanSide) {  // resetMouse's drawing half (h3_game's)
        if (humanSide) {
            window->ClearCombatMessages();
            st.input->ForceMouseMove();
        } else {
            myPointers.push_back(6 | (2 << 16));
        }
    };
    // getControl's buttons (nextArmy at the end of the placement).
    TownBuildings defending;
    defending.type = b.field.townType;
    std::memcpy(defending.built, &b.field.townBuilt, 8);
    std::memcpy(defending.built2, w.town.data() + 0x158, 8);
    view.controlButtons = [&] {
        const int32_t player = b.playerIds[size_t(b.currentActiveSide & 1)];
        const uint8_t* pe = s.Game() + ca::kPlayers + size_t(player & 7) * ca::kPlayerSize;
        h3::ui::CombatControlButtons(*window, b, player >= 0 && pe[0xe2] && pe[0xe1],
                                     b.field.hasTown ? &defending : nullptr, s.masks, s.tables);
    };
    b.view = &view;
    RetreatWorld retreat;
    LoopInputs loop;
    loop.heroes = {w.hasHero[0] ? &w.heroes[0] : nullptr, w.hasHero[1] ? &w.heroes[1] : nullptr};
    loop.search = &q;
    loop.retreat = &retreat;
    loop.path = &c.pk;
    loop.luckWorld = &lw;
    loop.gold = &gold;
    loop.ballistics = &s.db.ballistics;  // an action main plays before the case ends (the catapult's shot)
    h3::Random rng;
    h3::ui::CombatManagerWorld mw;
    mw.loop = &loop;
    mw.context = &ctx;
    mw.rng = &rng;
    mw.db = &s.db;
    mw.gold = &gold;
    std::vector<std::string> myCalls, myDialogs;
    int32_t answer = kDialogAccept;
    bool refused = false;
    std::string refusal;
    mw.dialog = [&](const std::string& text, int32_t) {
        myDialogs.push_back(text);
        return answer;
    };
    mw.spellBook = [&](int32_t) {
        myCalls.push_back("spellbook");
        return g_bookReturn == 0x7801 ? -1 : g_bookReturn;
    };
    // combatSystemOptions' window: built and destroyed as the image's is (its modal loop is the options test's).
    mw.optionsWindow = [&](int32_t side) {
        myCalls.push_back("options");
        h3::game::Config cfg = *reinterpret_cast<const h3::game::Config*>(uintptr_t(uistand::ImageAddress(0x698758)));
        h3::ui::CombatOptionsInputs oi;
        oi.config = &cfg;
        oi.texts = &s.db.texts;
        oi.panelPlayer = b.playerIds[size_t(side)];
        oi.directSound = false;
        h3::ui::CombatOptionsWindow options(st.ui, oi);
    };
    mw.setPointer = [&](int32_t frame, int32_t set) { myPointers.push_back(frame | (set << 16)); };
    mw.viewArmy = [&](StackRef ref, bool quick) {
        if (ref.Null()) {
            myCalls.push_back("viewArmy null " + std::to_string(quick ? 1 : 0));
            return;
        }
        myCalls.push_back("viewArmy " + std::to_string(ref.side) + "/" + std::to_string(ref.index) + " " +
                          std::to_string(quick ? 1 : 0));
    };
    mw.refused = [&](const std::string& what) {
        refused = true;
        refusal = what;
    };
    if (std::getenv("H3_SCREEN_TRACE"))  // debugging: the manager's own trace
        mw.trace = [](const std::string& t) { std::fprintf(stderr, "    [manager] %s\n", t.c_str()); };
    h3::ui::CombatManager manager(st.ui, scr, view, *window, b, mw);

    // The current stack's grid (updateGrid with the setup: the search array the commands read).
    {
        // isComputerAction first: a catapult or a first aid tent without its hero (or under a hypnotizing one)
        // reads the null hero's skill in the original (it faults): ours refuses and the image is not run.
        const std::optional<bool> comp = IsComputerAction(b);
        if (!comp) {
            refused = true, refusal = "isComputerAction";
        } else {
            const int32_t ri = ref::CallThis<int32_t>(ci::kUpdateGrid, Vp(cm), 0u, 1u);
            const std::optional<int32_t> mi = h3::ui::UpdateGrid(scr, b, false, true, *comp, q, c.pk, ctx);
            if (!mi) refused = true, refusal = "updateGrid";
            else c.state.Check(*mi == ri, "input: updateGrid " + std::to_string(ri) + "/" + std::to_string(*mi) + where);
        }
    }

    auto skip = [](uint32_t off) {
        if (off >= 0x53ac && off < 0x53bc) return true;  // the saved screens
        if (off >= 0x5404 && off < 0x545c) return true;  // the heroes' pictures
        if (off >= 0x132e8 && off < 0x132f4) return true;
        if (off >= 0x132fc && off < 0x13300) return true;  // the window
        if (off >= 0x13d2c && off < 0x13d48) return true;
        if (off >= 0x13d54 && off < 0x13d58) return true;
        if (off >= 0x13df8 && off < 0x13f60) return true;
        if (off >= 0x13ff4 && off < 0x13ffc) return true;
        if (off >= 0x13d78 && off < 0x13de4) {
            const uint32_t in = (off - 0x13d78) % 0x24;
            if (in >= 4 && in < 0xc) return true;
        }
        if (off >= kStacksOffset && off < kStacksOffset + 2 * kStacksPerSide * kBattleStackSize) {
            const uint32_t in = (off - kStacksOffset) % kBattleStackSize;
            if (in >= 0x164 && in < 0x190) return true;
        }
        return false;
    };
    const uint32_t flushInput = uint32_t(ref::Addr{0x4ec640, 0});
    // The network's main (see kMain): a battle the other machine controls, from its own stream; since uitest8 also a
    // third of the battles this machine controls (the automatic turns, the auto combat's interruption, berserk; a step
    // where ours plays an action ends the case before the image runs it: its animations are not the stand's).
    std::mt19937 rn(uint32_t(c.it) * 2246822519u + 5u);
    const uint32_t mainPick = rn();
    // An acting arrow tower goes through main more often (automateTower's arms).
    const bool towerActs = b.currentMonSide >= 0 && b.currentMonSide < 2 && b.currentMonIndex >= 0 &&
                           b.currentMonIndex < kStacksPerSide &&
                           b.stacks[size_t(b.currentMonSide)][size_t(b.currentMonIndex)].type == kArrowTower;
    const bool viaMain = (b.thisNetHasControl ? towerActs || mainPick % 3 == 0 : mainPick % 2 == 0) &&
                         !std::getenv("H3_INPUT_NOMAIN");  // (debugging)
    g_t.towerActs += towerActs;
    g_t.towerMain += towerActs && viaMain;
    g_t.catapultActs += b.currentMonSide == 0 && b.currentMonIndex == 0 && b.stacks[0][0].type == 0x91;
    if (std::getenv("H3_SCREEN_TRACE") && (towerActs || (b.currentMonSide == 0 && b.currentMonIndex == 0 &&
                                                          b.stacks[0][0].type == 0x91))) {
        std::string walls;
        for (int32_t v : b.wallLevel) walls += std::to_string(v);
        std::fprintf(stderr, "    [input] %s acting: siege %d tactics %d control %d main %d side %d walls %s heroes %d%d "
                     "ballistics %d artillery %d auto %d\n", towerActs ? "tower" : "catapult", b.field.siege,
                     b.tacticsPhase, b.thisNetHasControl, int(viaMain), b.currentActiveSide, walls.c_str(),
                     int(w.hasHero[0]), int(w.hasHero[1]), int(w.heroes[0].secSkill[10]), int(w.heroes[1].secSkill[20]),
                     b.autoCombat);
    }
    LoopNet net;
    LoopCounters counters;
    loop.trace = &counters;
    std::vector<uint8_t> myNetMsg;
    std::vector<std::string> myNet;
    net.getRemoteData = [&myNetMsg] {
        std::vector<uint8_t> m;
        m.swap(myNetMsg);
        return m;
    };
    net.receiveChat = [&myNet](const char* text, int32_t from) {
        myNet.push_back("chat " + std::to_string(from) + " " + (text ? text : ""));
    };
    net.playerDrop = [&myNet](uint32_t dpid) {
        myNet.push_back("drop " + std::to_string(dpid));
        if (g_dropAnswer) myNet.push_back("abort popup");  // main's setAbortPopupMsg right after a true answer
        return g_dropAnswer;
    };
    net.transmit = [&myNet](const std::vector<uint8_t>& msg, int32_t side) {
        int32_t sub = 0;
        if (msg.size() >= 12) std::memcpy(&sub, msg.data() + 8, 4);
        int32_t action[4] = {};
        if (sub == LoopNet::kRsCombatMain && msg.size() >= 0x24) std::memcpy(action, msg.data() + 0x14, sizeof action);
        myNet.push_back("transmit " + std::to_string(sub) + " to " + std::to_string(kNetPos[(1 - side) & 1]) + " action " +
                        std::to_string(action[0]) + "," + std::to_string(action[1]) + "," + std::to_string(action[2]) +
                        "," + std::to_string(action[3]));
        ++g_t.sends;
        return true;
    };
    std::vector<std::unique_ptr<uistand::BytePatch>> netPatches;
    if (b.options.network) {
        loop.net = &net;
        netPatches.push_back(std::make_unique<uistand::BytePatch>(
            kTransmit, uistand::Jump(kTransmit, reinterpret_cast<const void*>(&RefTransmit))));
    }
    if (viaMain) {
        loop.net = &net;
        ++g_t.mainBattles;
        g_t.controlMain += b.thisNetHasControl != 0;
        netPatches.push_back(std::make_unique<uistand::BytePatch>(
            kSetAbortPopup, uistand::Jump(kSetAbortPopup, reinterpret_cast<const void*>(&RefSetAbortPopup))));
        netPatches.push_back(std::make_unique<uistand::BytePatch>(
            kGetRemoteData, uistand::Jump(kGetRemoteData, reinterpret_cast<const void*>(&RefGetRemoteData))));
        netPatches.push_back(std::make_unique<uistand::BytePatch>(
            kDestroyMsg, uistand::Jump(kDestroyMsg, reinterpret_cast<const void*>(&RefDestroyMsg))));
        netPatches.push_back(std::make_unique<uistand::BytePatch>(
            kReceiveChat, uistand::Jump(kReceiveChat, reinterpret_cast<const void*>(&RefReceiveChat))));
        netPatches.push_back(std::make_unique<uistand::BytePatch>(
            kHandlePlayerDrop, uistand::Jump(kHandlePlayerDrop, reinterpret_cast<const void*>(&RefPlayerDrop))));
    }
    uint16_t hdMana[2] = {};
    const HdHoverStatics hover;
    for (int step = 0; step < 14 && !refused; ++step) {
        h3::ui::Message m{};
        int32_t x = 0, y = 0;
        // combatManager::setCombatGrid called directly now and then (initiateSpell's area and wall spells call it;
        // the keys' copies are inlined): the three options and the redraw, from its own stream.
        std::mt19937 rg(uint32_t(c.it) * 7907u + uint32_t(step) * 31u + 1u);
        const bool directGrid = rg() % 8 == 0;
        const int32_t grid[4] = {int32_t(rg() % 2), int32_t(rg() % 2), int32_t(rg() % 2), int32_t(rg() % 2)};
        // uitest8: combatManager::resetMouse GOG 0x478890 called directly now and then (its out-of-line copy: main's
        // automateTower after a computer's tower turn and combatManager::open; ours combat::ResetMouse).
        const bool directReset = !directGrid && rg() % 12 == 0;
        // uitest11: combatManager::combatMessage(command) GOG 0x492840 called directly now and then (its own stream;
        // not on a step main may take, whose network stream must stay as it was): the hover commands with their
        // targets, now and then a stack of a type outside 0..150 (a hacked map's stack: getName's "" arms) where
        // neither side reads the creature's record by the type (the original reads the exe past akCreatureTypeTraits;
        // ours refuses such stacks when the battle is set up).
        std::mt19937 rh(uint32_t(c.it) * 6151u + uint32_t(step) * 53u + 7u);
        const bool directHint = !directGrid && !directReset && !(viaMain && b.nextAction == 0) && rh() % 10 == 0;
        int kind = int(r() % 10);
        // uitest21: an acting faerie dragon with a spell left presses F on a step in three (its own stream).
        std::mt19937 rk(uint32_t(c.it) * 69069u + uint32_t(step) * 362437u + 0x475cf2u);
        bool forceF = false;
        if (b.currentMonSide >= 0 && b.currentMonSide < 2 && b.currentMonIndex >= 0 && b.currentMonIndex < kStacksPerSide) {
            const BattleStack& d0 = b.stacks[size_t(b.currentMonSide)][size_t(b.currentMonIndex)];
            if (d0.type == 0x86 && d0.info.spellCharges != 0 && rk() % 3 == 0) kind = 5, forceF = true;
        }
        std::string op;
        bool quickView = false;
        bool dragonKey = false;  // uitest21
        if (kind < 5) {  // a mouse move
            const int at = int(r() % 20);
            if (at < 12) {
                human_stand::PointIn(r, int32_t(r() % kHexCount), x, y);
            } else if (at < 15) {  // a hero's rectangle
                const bool right = r() % 2 != 0;
                x = right ? int32_t(741 + r() % 59) : int32_t(r() % 58);
                y = int32_t(16 + r() % 112);
            } else if (at < 16) {  // the towers
                x = r() % 2 ? int32_t(742 + r() % 58) : int32_t(564 + r() % 88);
                y = x >= 742 ? int32_t(160 + r() % 178) : int32_t(r() % 86);
            } else if (at < 18) {  // the bar and the chat line
                x = int32_t(r() % 800);
                y = int32_t(556 + r() % 44);
            } else {
                x = int32_t(r() % 800);
                y = int32_t(r() % 600);
            }
            if (b.lastCellIndex >= 0 && r() % 6 == 0) human_stand::PointIn(r, b.lastCellIndex, x, y);  // the same cell
            if (at < 12 && r() % 3 == 0) {  // onto a stack (the attack, shot and spell commands, the panels)
                const StackRef on = PickStack(r, b);
                if (!on.Null()) human_stand::PointIn(r, b.At(on).position, x, y);
            }
            // uitest8: the pointer onto the acting caster's or catapult's targets half the time (own stream): a Pit
            // Lord over the dead, a faerie dragon over an empty cell, the catapult over the wall targets.
            if (at < 12 && b.currentMonSide >= 0 && b.currentMonSide < 2 && b.currentMonIndex >= 0 &&
                b.currentMonIndex < kStacksPerSide) {
                std::mt19937 rp(uint32_t(c.it) * 2654435761u + uint32_t(step) * 97u + 11u);
                const int32_t type = b.stacks[size_t(b.currentMonSide)][size_t(b.currentMonIndex)].type;
                std::vector<int32_t> cells;
                if (type == 0x33) {
                    for (int32_t i = 0; i < kHexCount; ++i)
                        if (b.dead[size_t(i)].count > 0) cells.push_back(i);
                } else if (type == 0x0d || type == 0x5b) {  // an archangel / ogre mage over its side's living stacks
                    const int own = b.currentMonSide;
                    for (int32_t i = 0; i < b.stackCount[size_t(own)]; ++i) {
                        const BattleStack& t = b.stacks[size_t(own)][size_t(i)];
                        if (t.position >= 0 && t.position < kHexCount) cells.push_back(t.position);
                    }
                } else if (type == 0x86) {
                    for (int32_t i = 0; i < kHexCount; ++i)
                        if (b.field.cellSide[size_t(i)] < 0) cells.push_back(i);
                } else if (type == 0x91) {
                    for (const WallTarget& t : kWallTargets)
                        if (t.targetHex >= 0 && t.targetHex < kHexCount) cells.push_back(t.targetHex);
                } else if (b.stacks[size_t(b.currentMonSide)][size_t(b.currentMonIndex)].info.shots == 1) {
                    const int other = 1 - b.currentMonSide;  // a shooter's last shot at a single creature
                    for (int32_t i = 0; i < b.stackCount[size_t(other)]; ++i) {
                        const BattleStack& t = b.stacks[size_t(other)][size_t(i)];
                        if (t.count == 1 && t.position >= 0 && t.position < kHexCount) cells.push_back(t.position);
                    }
                }
                if (!cells.empty() && rp() % 2) human_stand::PointIn(rp, cells[rp() % cells.size()], x, y);
            }
            // CMB-F02 (a stream of its own): with the cheat menu's "show blocked hexes" on, two moves in three onto a
            // blocked cell with an obstacle and no stack - processCombatMsg's obstacle line (GOG 0x4757ed), which
            // consumes the move.
            if (at < 12 && b.debugFlags[2]) {
                std::mt19937 rd(uint32_t(c.it) * 0x4757edu + uint32_t(step) * 31u + 2u);
                if (rd() % 3 != 0) {
                    std::vector<int32_t> cells;
                    for (int32_t i = 0; i < kHexCount; ++i)
                        if ((b.field.obstacleBits[size_t(i)] & 2) && b.obstacleIndex[size_t(i)] != -1 &&
                            h3::combat::CellStack(b, i).Null())
                            cells.push_back(i);
                    if (!cells.empty()) {
                        human_stand::PointIn(rd, cells[rd() % cells.size()], x, y);
                        ++g_t.obstacleMoves;
                    }
                }
            }
            m.id = h3::ui::kMsgMouseMove;
            m.mouseX = x;
            m.mouseY = y;
            op = "move " + std::to_string(x) + "," + std::to_string(y);
            ++g_t.moves;
        } else if (kind < 6) {  // a key
            static const int32_t kKeys[] = {0x3f, 0x40, 0x41, 0x42, 0x48, 0x4a, 0x50, 0x21, 0x14, 0x1c, 0x39};
            m.id = h3::ui::kMsgKeyDown;
            m.codeX = kKeys[r() % (sizeof kKeys / sizeof kKeys[0])];
            // uitest21: F for an acting faerie dragon with a spell half of the times (its own stream): initiateSpell's
            // target dialog, run on both sides with the same script (see RefDialogFeed).
            const BattleStack& cur = b.At(StackRef{int8_t(b.currentMonSide & 1), int8_t(b.currentMonIndex)});
            std::mt19937 rf(uint32_t(c.it) * 40503u + uint32_t(step) * 2654435761u + 21u);
            if (cur.type == 0x86 && cur.info.spellCharges != 0 && (forceF || rf() % 2)) m.codeX = 0x21;
            dragonKey = m.codeX == 0x21 && cur.type == 0x86 && cur.info.spellCharges != 0;
            op = "key " + std::to_string(m.codeX);
            ++g_t.keys;
        } else if (kind < 7) {  // a right click: on the field or a widget of the window
            static const int32_t kIds[] = {0, 1, 0, 1, 0x7d1, 0x7d2, 0x7d3, 0x7d4, 0x7d5, 0x7d6, 0x7d7, 0x7d8, 0x7d9,
                                           0x7da, 0x8fc, 0x7802, 0x7d0, 5};
            m.id = h3::ui::kMsgWidget;
            m.qualifier = h3::ui::kModRight;
            m.codeX = r() % 4 ? h3::ui::kEvSelect : r() % 2 ? h3::ui::kEvRightSelect : h3::ui::kEvDeselect;
            m.codeY = kIds[r() % (sizeof kIds / sizeof kIds[0])];
            quickView = true;
            op = "right " + std::to_string(m.codeX) + "/" + std::to_string(m.codeY) + " at " + std::to_string(b.lastCellIndex);
            ++g_t.rights;
        } else if (kind < 9) {  // a button
            // The buttons getControl leaves lit (a dimmed button sends nothing): surrender with both heroes, retreat
            // and the spell book with the side's hero; the placement bar's two in the tactics phase.
            std::vector<int32_t> buttons;
            const int32_t side = b.currentActiveSide;
            if (b.tacticsPhase) {
                buttons = {0x8fc};
                if (fullSprites) buttons.push_back(0x7802);
            } else {
                buttons = {0x7d3, 0x7d9, 0x7da, 0x7d5};
                if (w.hasHero[side]) buttons.push_back(0x7d2), buttons.push_back(0x7d8);
                if (w.hasHero[0] && w.hasHero[1]) buttons.push_back(0x7d1);
            }
            m.id = h3::ui::kMsgWidget;
            m.codeX = h3::ui::kEvDeselect;
            m.codeY = buttons[r() % buttons.size()];
            op = "button " + std::to_string(m.codeY);
            ++g_t.buttons;
        } else if (b.lastCellIndex == -1 && r() % 8) {  // a click on the field comes over a cell (its move first)
            continue;
        } else {  // the select on the field (doCommand)
            m.id = h3::ui::kMsgWidget;
            m.codeX = h3::ui::kEvSelect;
            m.codeY = r() % 5 ? int32_t(r() % 2) : int32_t(r() % 4);
            op = "select " + std::to_string(m.codeY) + " command " + std::to_string(b.combatCommand);
            ++g_t.selects;
        }
        if (directGrid) {
            op = "setCombatGrid " + std::to_string(grid[0]) + std::to_string(grid[1]) + std::to_string(grid[2]) +
                 std::to_string(grid[3]);
            quickView = false;
            ++g_t.grids;
        }
        if (directReset) {
            op = "resetMouse";
            quickView = false;
            ++g_t.resets;
        }
        int32_t hintCmd = -1, hintCell = -1, hintTarget[2] = {-1, -1};
        std::vector<std::pair<StackRef, int32_t>> hintTypes;  // the stacks given a type out of range, their types
        if (directHint && b.currentMonSide >= 0 && b.currentMonSide < 2 && b.currentMonIndex >= 0 &&
            b.currentMonIndex < b.stackCount[size_t(b.currentMonSide)]) {
            static const int32_t kCommands[] = {kCommandNone, kCommandWalk, kCommandFly, kCommandShoot, kCommandViewArmy,
                                                kCommandAttack, kCommandFirstAid, kCommandCreatureSpell};
            static const int32_t kOutOfRange[] = {-1, -2, -149, 151, 152, 200, 1000, 0x7fff, -0x8000};
            const StackRef cur{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)};
            BattleStack& cs = b.At(cur);
            uint8_t* curImage = s.Stack(cur);
            const int32_t curType = cs.type;
            const bool caster = curType == 0x0d || curType == 0x33 || curType == 0x5b;
            const bool oor = rh() % 2 != 0;
            // Not with SoD_SP's queue: a step may draw its cells again, and the pack draws the portrait of any type.
            const bool poison = !window->panels || !window->panels->set.cells;
            auto outOfRange = [&](StackRef t) {
                if (!poison) return;
                hintTypes.emplace_back(t, b.At(t).type);
                const int32_t type = kOutOfRange[rh() % 9];
                b.At(t).type = type;
                Put32(s.Stack(t) + 0x34, uint32_t(type));
            };
            // cov23 (a stream of its own, seeded per case and step): the shot's or the estimated attack's target of a
            // type past the table whose record the original reads from the exe's data after it (151..181): the lines
            // with the damage estimate name it with getName's "" (combatMessage 0x492a76 / 0x492b7f / 0x492c15 /
            // 0x492ca0).
            std::mt19937 rw23(uint32_t(c.it) * 2246822519u + uint32_t(step) * 3266489917u + 0x492a76u);
            auto pastTable = [&](StackRef t) {
                if (!poison) return;
                hintTypes.emplace_back(t, b.At(t).type);
                const int32_t type = int32_t(151 + rw23() % 31);
                b.At(t).type = type;
                Put32(s.Stack(t) + 0x34, uint32_t(type));
            };
            auto setCell = [&](int32_t hex) {
                b.lastCellIndex = hex;
                Put32(cm + 0x132d4, uint32_t(hex));
            };
            hintCell = b.lastCellIndex;
            hintTarget[0] = cs.targetSide;
            hintTarget[1] = cs.targetIndex;
            hintCmd = kCommands[rh() % 8];
            // getCommand gives the creature spell's cursor to the casters only: another acting creature is made an
            // ogre mage for the call (its Bloodlust line names the cell's stack inline, 0x4931c3; the type is put back
            // afterwards).
            bool genie = false;
            if (hintCmd == kCommandCreatureSpell && !caster && curType != 0x25 && curType != 0x86 && curType != 0x7b &&
                curType != 0x7d && curType != 0x7f && curType != 0x81) {
                hintTypes.emplace_back(cur, curType);
                cs.type = 0x5b;
                Put32(curImage + 0x34, 0x5bu);
                genie = true;
            }
            // COV-4 (a stream of its own, per case and step): the "no shots left" line of the no-command hint
            // (combatMessage GOG 0x49290f): the acting stack a shooter with no shots and a target of the other side.
            std::mt19937 rc4(uint32_t(c.it) * 0x49290fu + uint32_t(step) * 0x9e3779b9u + 4u);
            switch (hintCmd) {
            case kCommandNone:
                if (rc4() % 2 == 0) {
                    const StackRef t = PickStack(rc4, b, 1 - cur.side);
                    if (!t.Null()) {
                        cs.info.flags |= kShooter;
                        cs.info.shots = 0;
                        cs.targetSide = t.side;
                        cs.targetIndex = t.index;
                        Put32(curImage + 0x84, cs.info.flags);
                        Put32(curImage + 0xd8, 0u);
                        Put32(curImage + 0x10, uint32_t(t.side));
                        Put32(curImage + 0x14, uint32_t(t.index));
                        ++g_t.noShotHints;
                    }
                }
                if (oor && !caster) outOfRange(cur);
                break;
            case kCommandWalk:
            case kCommandFly:
                if (oor && !caster) outOfRange(cur);
                break;
            case kCommandShoot:
            case kCommandAttack: {
                // A target of the other side (the image reads targetArmy without a test); a type out of range only
                // for the attack without the damage estimate (getEstimatedDamage / aiGetAttackDamage read the
                // creature's record).
                const StackRef t = PickStack(rh, b, 1 - cur.side);
                if (t.Null()) {
                    hintCmd = -1;
                    break;
                }
                cs.targetSide = t.side;
                cs.targetIndex = t.index;
                Put32(curImage + 0x10, uint32_t(t.side));
                Put32(curImage + 0x14, uint32_t(t.index));
                if (oor && hintCmd == kCommandAttack && scr.prefs.armyInfoLevel == 0) outOfRange(t);
                else if (rw23() % 3 == 0 && (hintCmd == kCommandShoot || scr.prefs.armyInfoLevel != 0)) {
                    pastTable(t);
                    if (hintCmd == kCommandShoot && rw23() % 2) {  // the last shot's line (0x492c15)
                        cs.info.shots = 1;
                        Put32(curImage + 0xd8, 1u);
                    }
                }
                break;
            }
            case kCommandViewArmy:
            case kCommandFirstAid:
            case kCommandCreatureSpell: {
                const StackRef t = PickStack(rh, b);
                // A faerie dragon's spell is one of akSpellTraits' in the game (the stand's random one may lie past
                // the table: the image faults on its name at 0x493026).
                const bool badSpell = curType == 0x86 && (cs.faerieDragonSpell < 0 ||
                                                          size_t(cs.faerieDragonSpell) >= s.db.spells.size());
                if (badSpell || t.Null() || b.At(t).position < 0 || b.At(t).position >= kHexCount) {
                    hintCmd = -1;
                    break;
                }
                const int32_t hex = b.At(t).position;
                setCell(hex);
                const bool named = hintCmd == kCommandFirstAid || (hintCmd == kCommandViewArmy && !caster) ||
                                   (hintCmd == kCommandCreatureSpell &&
                                    (genie || curType == 0x25 || curType == 0x86 || curType == 0x7b ||
                                     curType == 0x7d || curType == 0x7f || curType == 0x81));
                if (oor && named && b.field.cellSide[size_t(hex)] >= 0) {
                    const StackRef on = h3::combat::CellStack(b, hex);
                    if (!on.Null() && !on.Bad()) outOfRange(on);
                }
                break;
            }
            default:
                break;
            }
            if (hintCmd < 0) {  // no call: the types back at once
                for (auto it = hintTypes.rbegin(); it != hintTypes.rend(); ++it) {
                    b.At(it->first).type = it->second;
                    Put32(s.Stack(it->first) + 0x34, uint32_t(it->second));
                }
                hintTypes.clear();
            }
            if (hintCmd >= 0) {
                op = "combatMessage " + std::to_string(hintCmd) + (hintTypes.empty() ? "" : " out of range");
                quickView = false;
                ++g_t.hints;
                g_t.hintsOutOfRange += !hintTypes.empty();
            }
        }
        ++g_t.messages;
        c.what += " " + op;
        answer = r() % 2 ? kDialogAccept : 0x7801;
        std::memcpy(st.refWm + 0x38, &answer, 4);
        g_bookReturn = 0x7801;  // the book closed
        // The queue processCombatMsg peeks at and doQuickView reads: empty, a pending mouse move, or the button let go.
        ref::CallThis<void>(flushInput, Vp(st.refInput));
        st.input->Flush();
        h3::ui::Message pending{};
        if (quickView) pending.id = h3::ui::kMsgRightUp;
        else if (m.id == h3::ui::kMsgMouseMove && r() % 8 == 0) pending.id = h3::ui::kMsgMouseMove;
        if (pending.id) {
            st.PostRef(pending);
            st.input->Post(pending);
        }
        g_refCalls.clear();
        myCalls.clear();
        myDialogs.clear();
        myPointers.clear();
        myHelp.clear();
        st.refHelp.clear();
        st.refPointers.clear();
        const std::vector<uint8_t> before = Snapshot(s);
        Seed(rng, r());  // both sides' random numbers (the turn's start after the placement: the faerie dragon's spell)
        const uint32_t c0 = uistand::g_clock;
        // uitest14, a stream of its own: on a step in five the chat changed (a received line: m_changed) or timed out
        // (m_chatKilled) on both sides - drawFrame's chat arm (0x49449e: the line's rectangle redrawn from the saved
        // background, the limits off).
        {
            std::mt19937 rch(uint32_t(c.it) * 1664525u + uint32_t(step) * 1013904223u + 14u);
            const int chatFlag = rch() % 5 == 0 ? int(1 + rch() % 2) : 0;
            chat.changed = uint8_t(chatFlag == 1);
            chat.chatKilled = uint8_t(chatFlag == 2);
            *reinterpret_cast<uint8_t*>(uintptr_t(kChatChanged)) = chat.changed;
            *reinterpret_cast<uint8_t*>(uintptr_t(kChatKilled)) = chat.chatKilled;
            g_t.chatSteps += chatFlag != 0;
        }
        // uitest21: F's target dialog: the script both feeders post (its own stream: mouse moves onto the enemies, the
        // dragon's side, empty cells, the same point or anywhere, now and then a second move queued behind one or a key
        // the handler ignores; then a left or right button press or Escape), the image's handler statics set to ours.
        const bool dragonDialog = dragonKey && !directGrid && !directReset && hintCmd < 0;
        if (dragonDialog) {
            std::mt19937 rd(uint32_t(c.it) * 9973u + uint32_t(step) * 7919u + 0x59f700u);
            auto move = [](int32_t px, int32_t py) {
                h3::ui::Message mv{};
                mv.id = h3::ui::kMsgMouseMove;
                mv.codeX = mv.mouseX = px;
                mv.codeY = mv.mouseY = py;
                return mv;
            };
            std::deque<std::vector<h3::ui::Message>> script;
            const int side = b.currentActiveSide & 1;
            int32_t px = int32_t(rd() % 800), py = int32_t(rd() % 600);
            for (int k = int(1 + rd() % 5); k > 0; --k) {
                const uint32_t pick = rd() % 20;
                int32_t hex = -1;
                if (pick < 11) {
                    const StackRef t = PickStack(rd, b, pick < 8 ? 1 - side : side);
                    if (!t.Null()) hex = b.At(t).position;
                } else if (pick < 15) {
                    std::vector<int32_t> empty;
                    for (int32_t i = 0; i < kHexCount; ++i)
                        if (b.field.cellSide[size_t(i)] < 0) empty.push_back(i);
                    if (!empty.empty()) hex = empty[rd() % empty.size()];
                } else if (pick < 17) {
                    hex = -2;  // the same point
                }
                if (hex >= 0 && hex < kHexCount) {
                    human_stand::PointIn(rd, hex, px, py);
                } else if (hex != -2) {
                    px = int32_t(rd() % 800);
                    py = int32_t(rd() % 600);
                }
                std::vector<h3::ui::Message> entry{move(px, py)};
                if (rd() % 5 == 0) {  // a move queued behind it: the handler skips the first
                    int32_t qx = 0, qy = 0;
                    human_stand::PointIn(rd, int32_t(rd() % kHexCount), qx, qy);
                    entry.push_back(move(qx, qy));
                    px = qx, py = qy;
                }
                script.push_back(entry);
                if (rd() % 6 == 0) {
                    h3::ui::Message key{};
                    key.id = h3::ui::kMsgKeyDown;
                    key.codeX = 0x1c;
                    script.push_back({key});
                }
            }
            h3::ui::Message last{};
            const uint32_t end = rd() % 10;
            last.id = end < 6 ? h3::ui::kMsgLeftDown : end < 8 ? h3::ui::kMsgRightDown : h3::ui::kMsgKeyDown;
            if (last.id == h3::ui::kMsgKeyDown) {
                last.codeX = h3::ui::kKeyEscape;
            } else {
                last.codeX = last.mouseX = px;
                last.codeY = last.mouseY = py;
            }
            script.push_back({last});
            g_refDialogScript = script;
            g_myDialogScript = script;
            g_refDialogEscapes = g_myDialogEscapes = 0;
            st.refPump = &RefDialogFeed;
            st.host.pump = &MyDialogFeed;
            SetRefStatics(StaticsOf(h3::ui::CombatManager::targetStatics_));
            ++g_t.dragonKeys;
            g_t.dragonNoHero += !w.hasHero[size_t(side)];
        }
        // Ours first: where the port refuses (a state the original faults on) the image is not run.
        const bool tracing = std::getenv("H3_SCREEN_TRACE") != nullptr;
        if (tracing)
            std::fprintf(stderr, "    [input] %s: tactics %d control %d side %d mon %d/%d image quick %d computer %d auto %d\n",
                         op.c_str(), b.tacticsPhase, b.thisNetHasControl, b.currentActiveSide, b.currentMonSide,
                         b.currentMonIndex, int(ref::CallThis<uint8_t>(ref::Addr{0x46a080, 0} /* GOG 0x46a4a0 */, Vp(cm))),
                         int(ref::CallThis<uint8_t>(ref::Addr{0x474520, 0} /* GOG 0x474bf0 */, Vp(cm), Vp(s.Stack(b.currentMonSide & 1, b.currentMonIndex)))),
                         I32(cm + 0x132c4));
        // main only while no action is chosen and the other machine has the control, outside the placement: an action
        // chosen (or taken by the computer once nextArmy hands the control over) would play with its animations, and
        // the placement's end (RS_COMBAT_END_PLACEMENT) leads there - left (see the notes).
        const bool mainStep = viaMain && b.nextAction == 0 && !directReset;  // (never with directHint)
        // The step's network message (both sides the same bytes): a chat line or a dropped player.
        g_refNet.clear();
        myNet.clear();
        g_netPending = false;
        g_dropAnswer = false;
        myNetMsg.clear();
        if (mainStep && !directGrid && rn() % 3 == 0) {
            // A chat line, a dropped player (now and then one that ends the battle: the abort popup), the other
            // machine's action message with no action (main goes straight to process_action with its seed) or the end
            // of the placement (finishCreaturePlacement, nextArmy(1)) - uitest8 added the last two and the drop's end.
            const int kind = int(rn() % 6);
            std::memset(g_netMsg, 0, sizeof g_netMsg);
            int32_t header[5] = {int32_t(rn() % 8), 0, 0, 0x14, 0};
            if (kind == 0) {
                const std::string text = "line " + std::to_string(rn() % 1000);
                header[2] = LoopNet::kRsChat;
                header[3] = int32_t(0x14 + text.size() + 1);
                std::memcpy(g_netMsg + 0x14, text.c_str(), text.size() + 1);
            } else if (kind <= 2) {
                header[2] = LoopNet::kRsPlayerDropped;
                header[3] = 0x18;
                Put32(g_netMsg + 0x14, uint32_t(rn()));
                g_dropAnswer = kind == 2 && rn() % 3 == 0;
            } else if (kind <= 4) {
                header[2] = LoopNet::kRsCombatMain;  // CCombatMainMsg: action, extra, two grid indexes, the seed
                header[3] = 0x28;
                Put32(g_netMsg + 0x24, uint32_t(rn()));
            } else {
                header[2] = LoopNet::kRsCombatEndPlacement;
            }
            std::memcpy(g_netMsg, header, sizeof header);
            myNetMsg.assign(g_netMsg, g_netMsg + header[3]);
            g_netPending = true;
            op += " + net " + std::to_string(header[2]);
            ++g_t.netMessages;
        }
        // main's doAnimations reads g_timers[0] and [8] (processCombatMsg does not): the image's are set to ours.
        uint32_t* refTimers = reinterpret_cast<uint32_t*>(uintptr_t(kTimers));
        // and g_processingCombatAction (0x6989ec), ours the screen's processingAction.
        // The timers are put ahead of the clock: the idle cycle (Diff_CombatScreen_Idle's) and the sound poll read
        // the clock a different number of times on the two sides (the image's pollSound reads it, the stand's has no
        // sound), so a timer due at this very step would fire on one side only.
        const uint32_t timersWere[2] = {st.ui.timers[0], st.ui.timers[8]};
        if (mainStep || dragonDialog) {  // uitest21: the target dialog's handler runs doAnimations too
            st.ui.timers[0] = st.ui.timers[8] = uistand::g_clock + 0x40000000u;
            refTimers[0] = st.ui.timers[0], refTimers[8] = st.ui.timers[8];
            *reinterpret_cast<int32_t*>(uintptr_t(kProcessingAction)) = int32_t(scr.processingAction);
        }
        const int actionsBefore = counters.nextActions;
        const h3::ui::Message sent = m;  // the image gets the message as sent (ours may rewrite it: main's terminate)
        // g_text (0x6973d8) is the image's shared text buffer: combatMessage(command) leaves it as it was where it
        // formats nothing (VIEW_ARMY off the field: the heroes' and towers' pseudo-hexes while the other machine has
        // the control), and other image code writes it between the hovers (the info panels, the earlier cases). Ours
        // keeps combatMessage's own last line (CombatManager::HintText): the image gets ours before each step
        // (uitest11; the divergence is in the notes).
        const std::string hintBefore = manager.HintText();
        std::string myHint;
        bool myHintShown = false;
        mw.hintLine = [&](const std::string& text, bool) {
            myHint = text;
            myHintShown = true;
        };
        const auto screenRefusedBefore = scr.refused;
        if (directGrid)
            manager.SetCombatGrid(grid[0], grid[1], grid[2], grid[3] != 0);
        else if (directReset)
            ResetMouse(b);
        else if (hintCmd >= 0)
            manager.CommandMessage(hintCmd);
        else if (mainStep)
            manager.Main(m);
        else
            manager.ProcessMessage(m);
        // CMB-F02: the moves that put the obstacle's debug line into ours' status bar (combatMessage(text, 0, 0): the
        // rollover, compared with the image's window).
        if (m.id == h3::ui::kMsgMouseMove && window->bar && window->bar->rollover &&
            window->bar->rollover->text.rfind("Obstacle name: ", 0) == 0)
            ++g_t.obstacleLines;
        if (manager.failed) {
            refused = true;
            refusal = manager.failure;
        }
        if (!refused && scr.refused > screenRefusedBefore) {
            // The screen refused a read the original makes outside its arrays (e.g. computeMaxExtent over an arrow
            // tower on its pseudo-hex: no sprite, army::drawToBuffer faults in the image): the image does not run it.
            refused = true;
            refusal = "the screen refused at line " + std::to_string(scr.refusedAt);
        }
        if (mainStep && !refused && (counters.nextActions != actionsBefore || (manager.over && !g_dropAnswer))) {
            // Ours played an action (or checkWin ended the battle): the image would play it with its animations,
            // which the stand's sprites do not carry (the fly animation faulted at 0x4b4e4a, uitest7). The case ends
            // here; the image does not run the step.
            refused = true;
            refusal = "main played an action";
            ++g_t.actionsSkipped;
        }
        if (refused) {
            st.refPump = nullptr;
            st.host.pump = nullptr;
            break;
        }
        if (sodSpPanels && !hdpicture::SodSpQueueDefined(cm)) {
            ++g_t.fewMoves;
            refused = true;
            refusal = "SoD_SP's queue has fewer moves than it reads";
            st.refPump = nullptr;
            st.host.pump = nullptr;
            break;
        }
        const uint32_t cMine = uistand::g_clock;
        uistand::g_clock = c0;
        uistand::RefMessage rm = uistand::ToRef(sent, 0);
        std::memcpy(reinterpret_cast<char*>(uintptr_t(uistand::ImageAddress(0x6973d8))), hintBefore.c_str(),
                    std::min<size_t>(hintBefore.size() + 1, 768));
        if (const char* wv = std::getenv("H3_INPUT_WATCH")) g_watch = uintptr_t(cm) + std::strtoul(wv, nullptr, 16);
        Watch(true);
        // Guarded: a fault of the image where ours went on is a divergence reported for this case, not the end of the
        // run (an H3_FULL case faulted in army::drawToBuffer over a stack without a sprite).
        const uint32_t refFault = throwcatch::CallGuarded([&] {
            if (directGrid)
                ref::CallThis<void>(ci::kSetCombatGrid, Vp(cm), grid[0], grid[1], grid[2], uint32_t(grid[3]));
            else if (directReset)
                ref::CallThis<void>(ref::Addr{0x4781c0, 0} /* GOG 0x478890 */, Vp(cm));  // combatManager::resetMouse
            else if (hintCmd >= 0) {
                HintRecorder recorder;
                ref::CallThis<void>(ref::Addr{0x4923c0, 0} /* GOG 0x492840 */, Vp(cm), hintCmd);  // combatManager::combatMessage(command)
            }
            else if (mainStep)
                HdMain(cm, rw, rm, st.ui.hd != nullptr, hdMana);
            else
                ref::CallThis<int32_t>(ci::kProcessCombatMsg, Vp(cm), &rm);
        });
        Watch(false);
        const bool spellHint = refFault && FaultInSpellHint();
        if (spellHint || (refFault && b.activeStack.Null() && FaultInAttackHint())) {
            ++g_t.packFaults;
            refused = true;
            refusal = spellHint ? "SoD_SP's hint of a spell reads the hero, there is none"
                                : "SoD_SP's hint of an attack reads the acting stack, there is none";
            st.refPump = nullptr;
            st.host.pump = nullptr;
            break;
        }
        if (refFault && FaultWithoutHero(b)) {
            ++g_t.heroFaults;
            refused = true;
            refusal = "a hint reads the hero of a side that has none";
            st.refPump = nullptr;
            st.host.pump = nullptr;
            break;
        }
        if (refFault) {
            std::string sprites;
            for (int sd = 0; sd < 2; ++sd)
                for (int i = 0; i < kStacksPerSide; ++i) {
                    const uint8_t* e = cm + kStacksOffset + (size_t(sd) * kStacksPerSide + size_t(i)) * kBattleStackSize;
                    if (I32(e + 0x34) != -1 && I32(e + 0x164) == 0)
                        sprites += " [" + std::to_string(sd) + "." + std::to_string(i) + " type " +
                                   std::to_string(I32(e + 0x34)) + " hex " + std::to_string(I32(e + 0x38)) + "]";
                }
            char code[16];
            std::snprintf(code, sizeof code, "%08x", unsigned(refFault));
            char at[24];
            std::snprintf(at, sizeof at, " at %08x", unsigned(throwcatch::g_faultAt));
            test::Fail(__FILE__, __LINE__, "the image faulted (" + std::string(code) + at + ")" + where + ", stacks without a sprite:" + sprites);
            st.refPump = nullptr;
            st.host.pump = nullptr;
            break;
        }
        const uint32_t c1 = uistand::g_clock;
        uistand::g_clock = cMine;
        if (tracing)
            std::fprintf(stderr, "    [input] after: tactics %d/%d log %d/%d start %d/%d size %d/%d bar %08x\n", cm[0x13d68],
                         b.tacticsPhase, I32(rw + 0x64), window->messageCount, I32(rw + 0x68), window->messageStart,
                         int((U32At(rw + 0x5c) - U32At(rw + 0x58)) / 4), int(window->messages.size()), U32At(cm + 0x132fc) == uint32_t(uintptr_t(rw)) ? U32At(rw + 0x70) : 0xdeadu);
        std::string d;
        if (sodSpPanels && window->panels) d += QueueDifference(cm, *window->panels);
        if (hintCmd >= 0) {  // the line the window got; the stacks' types back
            if (myHintShown != g_refHintShown || myHint != g_refHint)
                d += "combatMessage " + std::to_string(g_refHintShown) + "/" + std::to_string(myHintShown) + " [" + g_refHint +
                     "] / [" + myHint + "] ";
            for (auto it = hintTypes.rbegin(); it != hintTypes.rend(); ++it) {
                b.At(it->first).type = it->second;
                Put32(s.Stack(it->first) + 0x34, uint32_t(it->second));
            }
            // The hovered cell and the target back as they were (the later steps' draws read them).
            BattleStack& cs = b.At(StackRef{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)});
            b.lastCellIndex = hintCell;
            Put32(cm + 0x132d4, uint32_t(hintCell));
            cs.targetSide = hintTarget[0];
            cs.targetIndex = hintTarget[1];
            Put32(s.Stack(b.currentMonSide, b.currentMonIndex) + 0x10, uint32_t(hintTarget[0]));
            Put32(s.Stack(b.currentMonSide, b.currentMonIndex) + 0x14, uint32_t(hintTarget[1]));
        }
        mw.hintLine = nullptr;
        if (dragonDialog) {  // uitest21: the handlers' statics and the input both dialogs took
            st.refPump = nullptr;
            st.host.pump = nullptr;
            ++g_t.dragonDialogs;
            g_t.dragonCast += b.nextAction == 10;
            const std::vector<int32_t> refStatics = RefStatics(),
                                       myStatics = StaticsOf(h3::ui::CombatManager::targetStatics_);
            if (refStatics != myStatics) {
                d += "target statics";
                for (size_t k = 0; k < refStatics.size(); ++k)
                    d += " " + std::to_string(refStatics[k]) + "/" + std::to_string(myStatics[k]);
                d += " ";
            }
            if (g_refDialogEscapes != g_myDialogEscapes || g_refDialogScript.size() != g_myDialogScript.size())
                d += "dialog input " + std::to_string(g_refDialogScript.size()) + "+" +
                     std::to_string(g_refDialogEscapes) + "/" + std::to_string(g_myDialogScript.size()) + "+" +
                     std::to_string(g_myDialogEscapes) + " ";
        }
        if (!SameRng(rng)) d += "rng ";
        if (hdpicture::Asked()) d += HdHoverStatics::Difference();
        {  // g_config's combat grid options (+0x64 grid, +0x68 mouse hex, +0x6c shade) and ours
            const uint8_t* config = reinterpret_cast<const uint8_t*>(uintptr_t(uistand::ImageAddress(0x698758)));
            if (I32(config + 0x64) != scr.prefs.showGrid || I32(config + 0x68) != scr.prefs.showMouseHex ||
                I32(config + 0x6c) != scr.prefs.shadeLevel)
                d += "grid options ";
        }
        if (c1 != uistand::g_clock) d += "clock " + std::to_string(c1 - c0) + "/" + std::to_string(uistand::g_clock - c0) + " ";
        uistand::g_clock = c1;
        // The screen's cell bytes the model keeps outside SerializeBattle: the mouse hexes' background lanes.
        auto extra = [&b, &scr](uint8_t* e) {
            for (int i = 0; i < kHexCount; ++i)
                e[ca::kCmSquares + size_t(i) * ca::kSquareSize + 0x4d] = uint8_t(b.backgroundOffset[size_t(i)]);
            std::memcpy(e + 0x4c, scr.lastDrawGridShade.data(), kHexCount);  // the grid's last drawn shades
            Put32(e + 0x53b8, uint32_t(scr.backgroundDrawn));
            Put32(e + 0x132c4, uint32_t(b.autoCombat));
        };
        const std::string dw = DiffWorld(s, w, before, extra, skip);
        if (!dw.empty()) d += "battle: " + dw;
        std::vector<std::string> refDialogs = st.refHelp;
        std::vector<std::string> ourDialogs = myDialogs;
        for (const std::string& h : myHelp) ourDialogs.push_back(h);
        g_t.dialogs += int(refDialogs.size());
        if (refDialogs != ourDialogs) {
            d += "dialogs " + std::to_string(refDialogs.size()) + "/" + std::to_string(ourDialogs.size());
            auto esc = [](const std::string& t) {  // the texts are cp1251: bytes as hex past ASCII
                std::string o;
                for (unsigned char ch : t) {
                    char tmp[8];
                    if (ch >= 32 && ch < 127) o += char(ch);
                    else std::snprintf(tmp, sizeof tmp, "\\x%02x", ch), o += tmp;
                }
                return o;
            };
            if (!refDialogs.empty()) d += " [" + esc(refDialogs[0]) + "]";
            if (!ourDialogs.empty()) d += " vs [" + esc(ourDialogs[0]) + "]";
            d += " ";
        }
        if (st.refPointers != myPointers) {
            d += "pointers";
            for (int p : st.refPointers) d += " " + std::to_string(p);
            d += " /";
            for (int p : myPointers) d += " " + std::to_string(p);
            d += " ";
        }
        {  // the network's calls (destroyMsg is the image's alone: ours drops the bytes)
            std::vector<std::string> refNet;
            for (const std::string& t : g_refNet)
                if (t != "destroy") refNet.push_back(t);
            if (refNet != myNet) {
                d += "network calls " + std::to_string(refNet.size()) + "/" + std::to_string(myNet.size());
                for (const std::string& t : refNet) d += " [" + t + "]";
                d += " /";
                for (const std::string& t : myNet) d += " [" + t + "]";
                d += " ";
            }
            if (g_netPending) d += "the image did not take the network message ";
            if ((mainStep || dragonDialog) && (refTimers[0] != st.ui.timers[0] || refTimers[8] != st.ui.timers[8])) d += "timers ";
            if (mainStep || dragonDialog) {  // back as they were (the later cases' idle timing)
                st.ui.timers[0] = refTimers[0] = timersWere[0];
                st.ui.timers[8] = refTimers[8] = timersWere[1];
            }
        }
        g_t.calls += int(g_refCalls.size());
        if (g_refCalls != myCalls) {
            d += "calls";
            for (const std::string& t : g_refCalls) d += " [" + t + "]";
            d += " /";
            for (const std::string& t : myCalls) d += " [" + t + "]";
            d += " ";
        }
        // The window: the log and the panels.
        if (I32(rw + 0x64) != window->messageCount || I32(rw + 0x68) != window->messageStart ||
            U32At(rw + 0x6c) != window->messageTime ||
            (U32At(rw + 0x5c) - U32At(rw + 0x58)) / 4 != window->messages.size())
            d += "log " + std::to_string(I32(rw + 0x64)) + "/" + std::to_string(window->messageCount) + " ";
        for (int p = 0; p < 2; ++p) {
            const uint8_t* panel = reinterpret_cast<const uint8_t*>(uintptr_t(U32At(rw + 0x74 + 4 * p)));
            if ((panel[0x58] != 0) != window->heroPanels[p]->shown) d += "hero panel " + std::to_string(p) + " ";
            g_t.panels += panel[0x58] != 0;
        }
        for (int p = 0; p < 4; ++p) {
            const uint8_t* panel = reinterpret_cast<const uint8_t*>(uintptr_t(U32At(rw + 0x7c + 4 * p)));
            if ((panel[0x68] != 0) != window->creaturePanels[p]->shown) d += "creature panel " + std::to_string(p) + " ";
            g_t.panels += panel[0x68] != 0;
        }
        if (!d.empty() && std::getenv("H3_SCREEN_TRACE")) {  // debugging: both logs
            for (uint32_t q = U32At(rw + 0x58); q < U32At(rw + 0x5c); q += 4) {
                const uint8_t* str = reinterpret_cast<const uint8_t*>(uintptr_t(U32At(reinterpret_cast<const uint8_t*>(uintptr_t(q)))));
                std::fprintf(stderr, "    [log] image: %s\n", h3mtest::VcStr(str).c_str());
            }
            for (const std::string& t : window->messages) std::fprintf(stderr, "    [log] ours: %s\n", t.c_str());
        }
        if (uistand::DifferentPixels(st.refScreen, st.myScreen).count) {
            d += "screen ";
            if (const char* dump = std::getenv("H3_INPUT_DUMP")) {  // debugging: both screens as raw 565
                for (int k = 0; k < 2; ++k) {
                    const std::string name = std::string(dump) + (k ? "/mine.raw" : "/ref.raw");
                    if (FILE* fp = std::fopen(name.c_str(), "wb")) {
                        const std::vector<uint16_t>& scrn = k ? st.myScreen : st.refScreen;
                        std::fwrite(scrn.data(), 2, scrn.size(), fp);
                        std::fclose(fp);
                    }
                }
            }
        }
        if (!d.empty() && std::getenv("H3_SCREEN_TRACE") && b.currentMonSide >= 0 && b.currentMonSide < 2 &&
            b.currentMonIndex >= 0 && b.currentMonIndex < kStacksPerSide) {  // debugging: both sides' isComputerAction
            const std::optional<bool> mine = IsComputerAction(b);
            const uint8_t theirs = ref::CallThis<uint8_t>(ref::Addr{0x474520, 0} /* GOG 0x474bf0 */, Vp(cm), Vp(s.Stack(b.currentMonSide, b.currentMonIndex)));
            std::fprintf(stderr, "    [input] computer %d/%d control %d/%d auto %d/%d solo %d/%d players %d %d human %d %d/%d %d\n",
                         int(theirs), mine ? int(*mine) : -1, I32(cm + 0x132b4), b.thisNetHasControl, I32(cm + 0x132c4),
                         b.autoCombat, *reinterpret_cast<uint8_t*>(uintptr_t(kGoSolo)), b.options.goSolo, b.playerIds[0],
                         b.playerIds[1], cm[0x54a4], cm[0x54a5], b.notAi[0], b.notAi[1]);
        }
        c.state.Check(d.empty(), "input: " + op + ": " + d + where + (mainStep ? " (main)" : ""));
        if (!d.empty()) break;
        if (manager.over) {  // a dropped player ended the battle (main returned with the abort popup)
            ++g_t.dropped;
            break;
        }
    }
    loop.net = nullptr;
    loop.trace = nullptr;
    netPatches.clear();
    g_netPending = false;
    g_dropAnswer = false;
    refGoSolo = goSoloWas;
    refRemoteOn = remoteOnWas;
    // m_autoCombatOn back to the constructor's 0: the image's combat manager is shared with the later tests, whose
    // battles SerializeBattle compares with it (uitest8 added the field).
    Put32(cm + 0x132c4, 0);
    std::memcpy(refConfig + 0x3c, autoOptionsWere, sizeof autoOptionsWere);
    refNetPos[0] = netPosWas[0], refNetPos[1] = netPosWas[1];
    if (refused) {
        ++g_t.refused;
        scr.refused = true;
        if (std::getenv("H3_SCREEN_TRACE")) std::fprintf(stderr, "    input refused: %s\n", refusal.c_str());
    }
    // The windows go: ours, then the image's (the subwindows' backgrounds are not drawn back).
    b.view = nullptr;
    *reinterpret_cast<uint8_t*>(uintptr_t(kChatChanged)) = 0;
    *reinterpret_cast<uint8_t*>(uintptr_t(kChatKilled)) = 0;
    scr.window = nullptr;
    window.reset();
    if (sodSpPanels) hdpicture::ForgetSodSpBattlePanels();
    Put32(cm + 0x132fc, 0);
    ref::CallThis<void>(ci::kWindowDtor, Vp(rw));
    ref::CallCdecl<void>(ca::kFree, Vp(rw));
    ref::CallThis<void>(flushInput, Vp(st.refInput));
    st.input->Flush();
}

}  // namespace combat_input
