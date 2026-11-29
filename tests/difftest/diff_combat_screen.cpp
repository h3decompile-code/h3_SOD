// Diff tests of the combat screen (h3/ui/combat): the battlefield's picture drawn by the image's combatManager and by
// ours over the same battle. The UI stand gives both sides a screen and the window manager; the combat stand holds the
// image's combat manager. The battle is visible (the quick combat option off); the combat window's chat text is not
// drawn on either side (the image's TCombatWindow::drawChatText returns at once) and the info panels are off.
#include <algorithm>
#include <intrin.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <numeric>
#include <random>

#include "difftest/cache_guard.h"
#include "difftest/combat_input.h"
#include "difftest/combat_ui2.h"
#include "difftest/combat_stand.h"
#include "difftest/throw_catch.h"
#include "difftest/ui_stand.h"
#include "h3/combat/battle_start.h"
#include "h3/combat/attack.h"
#include "h3/combat/battle_loop.h"
#include "h3/combat/movement.h"
#include "h3/ui/combat/combat_screen.h"
#include "h3/ui/combat/combat_view.h"
#include "h3/ui/combat/combat_window.h"
#include "h3/ui/sprite.h"
#include "h3/combat/cast_spell.h"
#include "test.h"

using namespace combat_stand;

namespace {

namespace cg {  // GOG addresses
constexpr uint32_t kLoadIcons = 0x463370, kFreeIcons = 0x463500, kLoadResources = 0x43d9f0;
constexpr uint32_t kInitArchers = 0x466c50, kBitmapCtor = 0x44df70, kBitmapDtor = 0x44e100, kGetSprite = 0x55c7b0, kGetBitmap816 = 0x55a800;
constexpr uint32_t kDrawBackground = 0x493cf0, kUpdateGrid = 0x493930, kDrawFrame = 0x494440;
constexpr uint32_t kUpdateMouseGrid = 0x494390, kComputeMaxExtent = 0x495bf0, kDrawToBuffer = 0x43e140;
constexpr uint32_t kDrawChatText = 0x473290, kInitAnimations = 0x50c810, kGetSample = 0x55c720;
constexpr uint32_t kTinyFont = 0x698a04, kConfig = 0x698758, kTimers = 0x698998;
constexpr uint32_t kCombatArea = 0x694f18, kGridArea = 0x694ec8, kNullLimits = 0x6aace8;
constexpr uint32_t kGridPosted = 0x6969d4, kProcessingAction = 0x6989ec, kWalkingYMod = 0x693858;
constexpr uint32_t kLastMouseGrid = 0x6772d8, kOldHexes = 0x6969b8;
constexpr uint32_t kLoadWalls = 0x462990, kDoAnimations = 0x474040;
constexpr uint32_t kSetupAnimation = 0x446830, kPlayAnimation = 0x446940, kEffectOnStack = 0x496840,
                   kEffectOnHex = 0x496a10;
// The sounds (the host's on our side): loadPlaySample, waitEndSample, launchSample, soundManager::memorySample,
// stopSample, waitSample; TCombatWindow::combatMessage (recorded); s_drawbridgeLimits (a static initialiser's).
constexpr uint32_t kLoadPlaySample = 0x59a470, kWaitEndSample = 0x59a4c0, kLaunchSample = 0x59a590,
                   kMemorySample = 0x59a210, kStopSample = 0x599e80, kWaitSample = 0x599ec0;
constexpr uint32_t kCombatMessage = 0x472e90, kDrawbridgeLimits = 0x694f30, kMoatMessages = 0x6a5d60;
constexpr uint32_t kWalkTo = 0x441fa0, kSimpleMove = 0x445950, kFlyTo = 0x4b49c0, kTeleportTo = 0x4b4e90;
constexpr uint32_t kDoAttack = 0x441cb0, kRangeAttack = 0x440160;
constexpr uint32_t kShootBallistic = 0x467a00;  // thiscall (startX, startY, destX, destY, const CSprite*)
// thiscall shootMissile (startX, startY, destX, destY, const float* angles, const CSprite*), shootAnimatedMissile
// (startX, startY, destX, destY, nsprites, angles, names); fastcall getMissileStartingPosition (type, x, y, facing, destX,
// destY, missile, &startX, &startY, &armyDir, &missileFrame); g_monFrameInfo (0x54 a creature).
constexpr uint32_t kShootMissile = 0x468220, kShootAnimated = 0x467db0, kMissileStart = 0x469880, kMonFrameInfo = 0x67ff24;
constexpr uint32_t kMarkAreaHighlights = 0x59f8a0;  // fastcall markAreaHighlights(spell, mastery, hex)
}  // namespace cg

// A sample record the stacks' walk sample points to (the sound calls are stubbed; army::fly reads it).
uint8_t g_walkSample[0x400] = {};

// The image's combat log (TCombatWindow::combatMessage, thiscall (text, keep, priority)).
std::vector<std::string> g_refLog;
void __fastcall RefCombatMessage(void*, void*, const char* text, int, int) {
    // The action test: processNextAction's `while (!nextArmy(true)) resetRound();` loops forever when no stack can
    // ever act (ours refuses after kMaxRoundResets); each round logs its line. A runaway log ends the guarded call.
    if (g_refLog.size() > 4000 && throwcatch::g_armed) RaiseException(0xE0525544u, 0, 0, nullptr);
    try {
        g_refLog.push_back(text ? text : "");
    } catch (const std::exception& e) {  // (a C++ throw here cannot pass through the image's frames)
        std::fprintf(stderr, "  [RefCombatMessage] %s from %p, text %p:", e.what(), _ReturnAddress(),
                     static_cast<const void*>(text));
        MEMORY_BASIC_INFORMATION mi{};
        if (VirtualQuery(text, &mi, sizeof mi) && mi.State == MEM_COMMIT)
            for (int q = 0; q < 24; ++q) std::fprintf(stderr, " %02x", uint8_t(text[q]));
        std::fprintf(stderr, " (region %p size %zx)\n", mi.BaseAddress, size_t(mi.RegionSize));
        g_refLog.push_back("<unreadable>");
    }
}

// A thiscall of the image with two arguments that checks the callee-saved registers (bit 0 ebx, 1 esi, 2 edi, 3 ebp).
uint32_t s_guardTarget, s_guardBad, s_ebx, s_esi, s_edi, s_ebp;
__declspec(naked) uint32_t __fastcall GuardedThis2(void*, uint32_t, uint32_t, uint32_t) {
    __asm {
        mov s_ebx, ebx
        mov s_esi, esi
        mov s_edi, edi
        mov s_ebp, ebp
        push dword ptr [esp+8]
        push dword ptr [esp+8]
        call dword ptr [s_guardTarget]
        mov s_guardBad, 0
        cmp ebx, s_ebx
        je l1
        or s_guardBad, 1
    l1: cmp esi, s_esi
        je l2
        or s_guardBad, 2
    l2: cmp edi, s_edi
        je l3
        or s_guardBad, 4
    l3: cmp ebp, s_ebp
        je l4
        or s_guardBad, 8
    l4: mov ebx, s_ebx
        mov esi, s_esi
        mov edi, s_edi
        mov ebp, s_ebp
        ret 8
    }
}

// The image's random(min, max) (GOG 0x50b230, __fastcall), counted (diagnostics).
int g_refRandomCalls = 0;
int __fastcall RefRandom(int min, int max) {
    ++g_refRandomCalls;
    if (min == max) return max;
    if (max < min) return min;
    return min + ref::CallCdecl<int>(ca::kRand) % (max - min + 1);
}

// The same with one argument and with none.
__declspec(naked) uint32_t __fastcall GuardedThis1(void*, uint32_t, uint32_t) {
    __asm {
        mov s_ebx, ebx
        mov s_esi, esi
        mov s_edi, edi
        mov s_ebp, ebp
        push dword ptr [esp+4]
        call dword ptr [s_guardTarget]
        mov s_guardBad, 0
        cmp ebx, s_ebx
        jne bad
        cmp esi, s_esi
        jne bad
        cmp edi, s_edi
        jne bad
        cmp ebp, s_ebp
        je done
    bad: mov s_guardBad, 1
    done: mov ebx, s_ebx
        mov esi, s_esi
        mov edi, s_edi
        mov ebp, s_ebp
        ret 4
    }
}
__declspec(naked) uint32_t __fastcall GuardedCast(void*, uint32_t, int32_t, int32_t, int32_t, int32_t, int32_t,
                                                  int32_t) {
    __asm {
        mov s_ebx, ebx
        mov s_esi, esi
        mov s_edi, edi
        mov s_ebp, ebp
        push dword ptr [esp+24]
        push dword ptr [esp+24]
        push dword ptr [esp+24]
        push dword ptr [esp+24]
        push dword ptr [esp+24]
        push dword ptr [esp+24]
        call dword ptr [s_guardTarget]
        mov s_guardBad, 0
        cmp ebx, s_ebx
        jne bad
        cmp esi, s_esi
        jne bad
        cmp edi, s_edi
        jne bad
        cmp ebp, s_ebp
        je done
    bad: mov s_guardBad, 1
    done: mov ebx, s_ebx
        mov esi, s_esi
        mov edi, s_edi
        mov ebp, s_ebp
        ret 24
    }
}
__declspec(naked) uint32_t __fastcall GuardedThis0(void*, uint32_t) {
    __asm {
        mov s_ebx, ebx
        mov s_esi, esi
        mov s_edi, edi
        mov s_ebp, ebp
        call dword ptr [s_guardTarget]
        mov s_guardBad, 0
        cmp ebx, s_ebx
        jne bad
        cmp esi, s_esi
        jne bad
        cmp edi, s_edi
        jne bad
        cmp ebp, s_ebp
        je done
    bad: mov s_guardBad, 1
    done: mov ebx, s_ebx
        mov esi, s_esi
        mov edi, s_edi
        mov ebp, s_ebp
        ret
    }
}


// Debugging (H3_HANG_WATCH): a thread that, when the image's call runs past 20 s, prints the main thread's eip and the
// image return addresses on its stack, then exits.
HANDLE g_hangThread = nullptr;
volatile LONG g_hangDone = 0;
DWORD WINAPI HangWatch(LPVOID) {
    for (int i = 0; i < 200; ++i) {
        Sleep(100);
        if (g_hangDone) return 0;
    }
    SuspendThread(g_hangThread);
    CONTEXT ctx{};
    ctx.ContextFlags = CONTEXT_FULL;
    GetThreadContext(g_hangThread, &ctx);
    std::fprintf(stderr, "[hang] eip %08lx esp %08lx stack", ctx.Eip, ctx.Esp);
    const uint32_t* sp = reinterpret_cast<const uint32_t*>(uintptr_t(ctx.Esp));
    for (int k = 0; k < 512; ++k)
        if (sp[k] >= 0x401000 && sp[k] < 0x640000) std::fprintf(stderr, " [%d]%08x", k, sp[k]);
    std::fprintf(stderr, "\n");
    std::fflush(stderr);
    ExitProcess(4);
}
LONG CALLBACK SeqVeh(EXCEPTION_POINTERS* e) {
    std::fprintf(stderr, "[veh] eip %08lx eax %08lx ecx %08lx edx %08lx stack", e->ContextRecord->Eip,
                 e->ContextRecord->Eax, e->ContextRecord->Ecx, e->ContextRecord->Edx);
    const uint32_t* sp = reinterpret_cast<const uint32_t*>(uintptr_t(e->ContextRecord->Esp));
    for (int k = 0; k < 2048; ++k)
        if (sp[k] >= 0x401000 && sp[k] < 0x640000) std::fprintf(stderr, " [%d]%08x", k, sp[k]);
    std::fprintf(stderr, "\n");
    return EXCEPTION_CONTINUE_SEARCH;
}

// The image calls into a function of ours: a jmp at its entry.
std::vector<uint8_t> JumpTo(uint32_t at, const void* target) {
    const uint32_t rel = uint32_t(uintptr_t(target)) - (at + 5);
    return {0xe9, uint8_t(rel), uint8_t(rel >> 8), uint8_t(rel >> 16), uint8_t(rel >> 24)};
}

constexpr uint32_t kCmPreGrid = 0x53ac, kCmBackgroundDrawn = 0x53b8, kCmLargeObstacle = 0x53a0;
constexpr uint32_t kCmHeroSprites = 0x5404, kCmFlagFrame = 0x5414, kCmHeroLimits = 0x541c;
constexpr uint32_t kCmPow = 0x132e8, kCmShowIt = 0x13300, kCmBackground = 0x13464, kCmExtent = 0x13d2c;
constexpr uint32_t kCmObstacles = 0x13d58, kCmDebug = 0x13d74, kCmObstacleFrame = 0x13ffc;
constexpr uint32_t kCmWallImages = 0x13df8, kCmNumBox = 0x13d54, kCmCellGrid = 0x13ff4;

template <class T>
T* Raw(uint32_t gog) {
    return reinterpret_cast<T*>(uintptr_t(gog));
}

void* RefSprite(const std::string& name) { return ref::CallFast<void*>(cg::kGetSprite, name.c_str()); }

// An image resource's release (vftable slot 1), as ResourceManager::Dispose.
void RefRelease(uint32_t item) {
    if (!item) return;
    const uint32_t vtable = U32At(reinterpret_cast<const uint8_t*>(uintptr_t(item)));
    const uint32_t fn = U32At(reinterpret_cast<const uint8_t*>(uintptr_t(vtable)) + 4);
    ref::CallThis<void>(fn, reinterpret_cast<void*>(uintptr_t(item)));
}

// A Bitmap16Bit of the image's heap (its constructor).
uint8_t* RefBitmap(int w, int h) {
    uint8_t* b = ImageNew(0x38);
    ref::CallThis<void>(cg::kBitmapCtor, Vp(b), w, h);
    return b;
}

// The image's pre-grid saved screen at an address whose low byte has bit 7 set. combatManager+0x53ac (the pointer)
// is what the original reads as m_cells[187]'s armySide/armySlot (+0x18, +0x19 of a record past the 187 cells):
// army::drawToBuffer looks at the cell next to a stack on hex 186 for its number box, and a non-negative "side" makes
// it call hexcell::getArmy with the pointer's second byte as the slot — a read of arbitrary memory that crashed the
// suite whenever the heap placed the bitmap at a low byte below 0x80 (2026-11-02, Diff_CombatSequence_Move after
// Diff_CombatAi_EnchantValues). With bit 7 set the side is negative and the original skips the lookup; ours refuses
// that neighbour (the bytes are a heap address), so the case is counted, not compared.
uint8_t* RefBitmapNegativeSide(int w, int h) {
    std::vector<uint8_t*> rejected;
    uint8_t* b = nullptr;
    for (int tries = 0; tries < 64; ++tries) {
        b = ImageNew(0x38);
        if (uintptr_t(b) & 0x80) break;
        rejected.push_back(b);
        b = nullptr;
    }
    for (uint8_t* r : rejected) ref::CallCdecl<void>(ca::kFree, Vp(r));
    if (!b) b = ImageNew(0x38);  // never seen: the heap's 8- or 16-byte steps reach bit 7 quickly
    ref::CallThis<void>(cg::kBitmapCtor, Vp(b), w, h);
    return b;
}
const uint16_t* BitmapPixels(const uint8_t* bmp) { return reinterpret_cast<const uint16_t*>(uintptr_t(U32At(bmp + 0x30))); }

// The pixels of a w x h bitmap, ours against the image's.
int CountDiff(const uint8_t* ref, const h3::ui::Bitmap16& mine) {
    const uint16_t* p = BitmapPixels(ref);
    const int32_t pitch = int32_t(U32At(ref + 0x2c)) / 2;
    int bad = 0;
    for (int y = 0; y < mine.Height(); ++y)
        for (int x = 0; x < mine.Width(); ++x)
            if (p[y * pitch + x] != *mine.Map(x, y)) ++bad;
    return bad;
}

// The cells' screen geometry as combatManager::generateMap sets it (refX, refY, the rectangle).
void Geometry(Battle& b) {
    Battle g;
    GenerateMap(g);
    b.squareX = g.squareX;
    b.squareY = g.squareY;
    b.squareRect = g.squareRect;
    b.backgroundOffset.fill(-1);
}

// The picture's sequences that have frames.
std::vector<int> Sequences(const h3::res::Def& d) {
    std::vector<int> v;
    for (int q = 0; q < int(d.groups.size()); ++q)
        if (h3::ui::SpriteFrames(d, q) > 0) v.push_back(q);
    return v;
}

}  // namespace

// The battlefield's frame (h3/ui/combat/combat_screen): random visible battles — terrain backgrounds and the large
// overlays, sieges of every town with their walls (frames), drawbridge, moat and archers, obstacles of every shape
// (hidden mines and quicksand by owner and viewer), heroes and flags in the players' colours, stacks of every creature
// in random frames and walking directions with their count boxes, tints (red, grey, stone, clone), highlights and a
// spell effect over marked stacks, dead stacks — drawn by drawBackground, updateGrid (the shades, the grid, blocked
// cells), drawFrame (every flag: limited to the stacks' extent, refreshed, delayed) and updateMouseGrid; the screens,
// the saved battlefields, the blits and the screen state must match.
// uitest18: the attack battles whose first stacks are laid out for a shot past the combat area (their own stream by
// the case): -1 none, 0 the right edge, 1 the left edge, 2 the top.
int EdgeLayout(int it) {
    std::mt19937 e(uint32_t(it) * 747796405u + 18u);
    if (e() % 4) return -1;
    return int(e() % 3);
}

void ScreenTest(int mode) {
    const bool idle = mode == 1, anim = mode == 2, moves = mode == 3, attacks = mode == 4, spells = mode == 5,
               ballistic = mode == 6, walls = mode == 7, input = mode == 8, prims = mode == 9, actions = mode == 10,
               seq = moves || attacks || spells || walls || actions;
    const bool tracing = std::getenv("H3_SCREEN_TRACE") != nullptr;
    auto trace = [&](const char* what, int n) {
        if (tracing) {
            std::fprintf(stderr, "  [trace] %s %d\n", what, n);
            std::fflush(stderr);
        }
    };
    uistand::Session ses;
    uistand::Stand& st = ses.st;
    if (!st.Ok()) SKIP("no game data");
    cacheguard::Guard guard(st.cache);
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    h3::ui::CombatScreenTables tables;
    trace("tables", 0);
    CHECK(h3::ui::LoadCombatScreenTables(s.exe, ref::ExeFor<h3::ui::CombatScreenExeData>(), tables));
    StartConstants k;
    CHECK(LoadStartConstants(s.exe, ref::ExeFor<StartExeData>(), k));
    CHECK(ref::CallFast<uint8_t>(cg::kLoadWalls) == 1);
    CHECK(ref::CallCdecl<uint8_t>(cg::kInitAnimations) == 1);
    if (mode == 7) CHECK(ref::CallFast<uint8_t>(ref::Addr{0x4d74b0, 0x4d71c0}) == 1);  // initializeBallistics
    for (ref::Addr init : {ref::Addr{0x4e6850, 0x4e6530}, ref::Addr{0x4e69d0, 0x4e66b0}})
        CHECK(ref::CallFast<uint8_t>(init) == 1);  // the hero and class tables (the heroes' sprites)
    *At<uint32_t>(ca::kQuickCombat) = 0;  // a visible battle (restored by the stand)
    st.Patch(cg::kDrawChatText, {0xc2, 0x04, 0x00});
    st.Patch(cg::kGetSample, {0x31, 0xc0, 0xc3});  // army::loadResources' samples: none (the sounds are the host's)
    const int32_t areas[4][4] = {{0, 0, 799, 555}, {58, 86, 740, 557}, {799, 599, 0, 0}, {365, 211, 542, 380}};
    for (int q = 0; q < 4; ++q)
        std::memcpy(Raw<uint8_t>(q == 0 ? cg::kCombatArea : q == 1 ? cg::kGridArea : q == 2 ? cg::kNullLimits
                                                                                         : cg::kDrawbridgeLimits),
                    areas[q], 16);
    // The logic's visible branches (mode 3): the sounds silenced, the log recorded, the pathfinder's search array.
    PathConstants pk;
    CHECK(LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk));
    uint8_t* searchArray = ImageNew(0x100);
    Put32(searchArray + 0x24, uint32_t(uintptr_t(SearchCells())));
    Put32(searchArray + 0x68, uint32_t(uintptr_t(SearchMoat())));
    const ref::Addr kPathfinderPtr = {0x6992d4, 0x6982fc};
    uint32_t* pfSlot = At<uint32_t>(kPathfinderPtr);
    const uint32_t savedPf = *pfSlot;
    if (input) combat_input::Arm(st);
    combat_ui2::Arm(st);
    if (seq || input) {
        *pfSlot = uint32_t(uintptr_t(searchArray));
        st.Patch(cg::kLoadPlaySample, {0x31, 0xc0, 0x31, 0xd2, 0xc3});
        st.Patch(cg::kWaitEndSample, {0xc2, 0x08, 0x00});  // __fastcall (ECX the wait, the SAMPLE2 on the stack)
        st.Patch(cg::kLaunchSample, {0xc2, 0x04, 0x00});   // __fastcall (ECX the name, EDX the time, the channel)
        st.Patch(cg::kMemorySample, {0x31, 0xc0, 0xc2, 0x04, 0x00});
        st.Patch(cg::kStopSample, {0xc2, 0x04, 0x00});
        st.Patch(cg::kWaitSample, {0xc2, 0x08, 0x00});
        if (seq)  // the input test keeps the image's own combat window
            st.Patch(cg::kCombatMessage, JumpTo(cg::kCombatMessage, reinterpret_cast<const void*>(&RefCombatMessage)));
        if (std::getenv("H3_RANDOM_TRACE")) st.Patch(0x50b230, JumpTo(0x50b230, reinterpret_cast<const void*>(&RefRandom)));
    }
    if (seq && tracing) AddVectoredExceptionHandler(1, &SeqVeh);
    // hero::useSpell reads g_advManager->m_status (+0x34): a zeroed stand-in while the spells run.
    const ref::Addr kAdvManager = {0x6992b8, 0x6982e0};
    uint32_t* advSlot = At<uint32_t>(kAdvManager);
    const uint32_t savedAdv = *advSlot;
    if (spells || actions) *advSlot = uint32_t(uintptr_t(ImageNew(0x400)));
    // The action test: the image's doVictory (GOG 0x477470, thiscall (winner)) returns at once - a visible battle's end
    // shows the results window (another test's); the ends are counted, ours stops before FinishBattle.
    if (actions) st.Patch(0x477470, {0xc2, 0x04, 0x00});
    int actionOps[13] = {}, actionRefused = 0, actionEnds = 0, actionSkipped = 0, actionWipes = 0, actionImageEnded = 0;
    int turnTypes[4] = {};  // the next stack's turn: wraiths draining, azure dragons' fear, enchanters, tents
    Counter moved, logs;
    int edgeShots = 0, edgeLayouts[3] = {};  // uitest18: the volleys of the edge layouts; the layouts made
    int moveOps[4] = {}, moveRefused = 0, traps = 0, doors = 0, clobbered = 0, trapHits = 0, lucky = 0, kills = 0;
    int channels = 0, familiarSides = 0, singleFamiliar = 0, towerStacks = 0;
    std::array<int, 0x51> spellOps{}, spellRefused{};
    void* refTiny = uistand::Stand::RefGetFont("tiny.fnt");
    st.SetGlobal(cg::kTinyFont, uint32_t(uintptr_t(refTiny)));
    h3::ui::CombatScreen scr;
    scr.ui = &st.ui;
    scr.data.tables = &tables;
    scr.data.db = &s.db;
    scr.data.heroTables = &s.tables;  // uitest22: the rows past the creature table
    scr.tinyFont = st.ui.GetFont("tiny.fnt");
    CHECK(refTiny && scr.tinyFont);
    if (!refTiny || !scr.tinyFont) return;
    // The creatures with a sprite (not the placeholder slots).
    std::vector<int32_t> types;
    for (int t = 0; t < 150; ++t)
        if (size_t(t) < s.db.creatures.size() && !s.db.creatures[size_t(t)].defName.empty() &&
            s.db.creatures[size_t(t)].defName.find("bad") == std::string::npos && t != 149)
            types.push_back(t);
    std::mt19937 r(0xc0ba7);
    Counter screens, saved, state;
    std::map<int, int> refusedLines;  // the port's refusals by source line
    int garbageShots = 0;
    int spellPastTable = 0, incantations = 0;  // cov23
    int oor596Stacks = 0, oor596Blows = 0;      // uitest22
    int cranimNoFrames = 0, cranimStraight = 0;  // oor-recheck-combat: the wall shooter's edited CRANIM.TXT row
    int cases = 0, sieges = 0, obstacles = 0, frames = 0, mouse = 0, refusedCases = 0, fidgets = 0, netCases = 0, areaCalls = 0,
        areaMarked = 0;
    // The spells and the attacks take three times the cases: their arms (the bolts, the kill lines, the channel, the
    // abilities after the blow) are rare per cast or blow.
    for (int it = 0; it < test::Cases(spells || attacks || input || actions ? 1200 : 400); ++it) {
        if (std::getenv("H3_ESP_TRACE")) {  // debugging: the stack pointer per case (a drift is a convention mismatch)
            uint32_t espNow = 0;
            __asm mov espNow, esp
            std::fprintf(stderr, "  [esp] case %d: %08x\n", it, espNow);
        }
        st.Reset(uint32_t(r()));
        // uitest22 (a stream of its own): in one attack battle in six (not an edge layout) on cursed ground a Rust
        // Dragon (side 0's first stack) hits side 1's first stack, of type -596 as a hacked army's int16 slot brings
        // it: army::init copies the exe's row past akCreatureTypeTraits (advmgr's DEF names: a siege weapon,
        // immobilized, defense 6684288; the town a pointer, so only on cursed ground, where initialize skips
        // getNativeTerrain), loadResources reads g_monFrameInfo[-596] (the Victor TIFF IFD template) and ah03_.def as
        // its sprite. The acid breath's message names it with getName's "" (castSpell GOG 0x5a1f15).
        const bool oor596 = attacks && EdgeLayout(it) < 0 && std::mt19937(uint32_t(it) * 2246822519u + 596u)() % 6 == 0;
        // The action test's order (its own stream: the caster's type below depends on it).
        static const int32_t kActionPicks[] = {3, 3, 8, 8, 12, 11, 11, 10, 10, 10, 10, 7, 7, 2, 4, 5, 6, 6, 6, 6, 6, 6, 6, 6};
        const int32_t actionPick =
            actions ? kActionPicks[std::mt19937(uint32_t(it) * 0x85ebca6bu + 0x478d80u)() % 24] : 0;
        bool actionWiped = false;
        World w;
        w.town.assign(0x200, 0);
        Battle& b = w.b;
        b = Battle{};
        SetupAdjacency(b);
        Geometry(b);
        BattleField& f = b.field;
        f.hidden = false;
        f.cellSide.fill(-1);
        f.cellIndex.fill(-1);
        f.cellSecondHex.fill(-1);
        b.obstacleIndex.fill(-1);
        const int32_t mapKind = int32_t(r() % 3);
        Put32(s.Game() + ca::kMapKind, uint32_t(mapKind));
        for (int q = 0; q < 2; ++q) {
            w.heroes[q] = RandomHero(r);
            w.heroes[q].heroClass = int32_t(r() % 18);
            w.hasHero[q] = r() % 5 != 0;
            f.heroes[size_t(q)] = w.hasHero[q] ? &w.heroes[q] : nullptr;
            b.playerIds[size_t(q)] = int32_t(r() % 8);
            if (spells) {  // a spellbook, no Orb of Inhibition, the schools, the power and the mana
                HeroState& h = w.heroes[q];
                for (h3::game::HeroArtifact& a : h.bodyArtifacts)
                    if (a.id == 0x7e) a.id = -1;
                h.bodyArtifacts[17] = {0, -1};
                // cov23 (a stream of its own): one case in eight without the spellbooks - a hero's cast is then
                // castSpell's incantation without effect (canCastSpells false: GOG 0x59fef8..0x59ff3f, an OK box).
                if (std::mt19937(uint32_t(it) * 1597334677u + 0x59fef8u)() % 8 == 0) h.bodyArtifacts[17] = {-1, -1};
                h.name[sizeof h.name - 1] = 0;  // the messages read the name as a C string
                for (int sk : {14, 15, 16, 17}) h.secSkill[sk] = combat_stand::SchoolLevel(r);
                h.spellPoints = int16_t(r() % 60);
                b.spellPower[size_t(q)] = int32_t(r() % 12);
            }
        }
        if (actions)  // the heroes' mana (the wraiths drain it) and their names as C strings (the messages)
            for (int q = 0; q < 2; ++q) {
                std::mt19937 rh(uint32_t(it) * 1597334677u + uint32_t(q) + 10u);
                w.heroes[q].spellPoints = int16_t(rh() % 3 ? rh() % 40 : 0);
                w.heroes[q].name[sizeof w.heroes[q].name - 1] = 0;
            }
        int32_t spellPick = -1;
        Caster spellCaster = Caster::Hero;
        if (spells) {
            static const int32_t kVisibleSpells[] = {0x0f, 0x10, 0x11, 0x12, 0x39, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x20,
                                                     0x21, 0x22, 0x23, 0x24, 0x25, 0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e,
                                                     0x2f, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38, 0x3a,
                                                     0x3b, 0x3c, 0x3d, 0x3e, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x4b, 0x4e,
                                                     0x50, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x3f, 0x40, 0x26,
                                                     0x28, 0x0c, 0x0d, 0x0a, 0x0b, 0x41, 0x42, 0x43, 0x44, 0x45,
                                                     0x13, 0x13, 0x13, 0x0e, 0x0e, 0x0e, 0x0e};
            spellPick = kVisibleSpells[r() % (sizeof kVisibleSpells / sizeof kVisibleSpells[0])];
            spellCaster = r() % 5 == 0 ? Caster::Creature : r() % 6 == 0 ? Caster::Artifact : Caster::Hero;
        }
        f.townType = uint8_t(r() % 9);
        f.siege = r() % 3 == 0 ? int32_t(1 + r() % 3) : 0;
        if (walls) f.siege = int32_t(1 + it % 3);  // a siege: a fort, a citadel, a castle
        f.hasTown = f.siege > 0 || r() % 4 == 0;
        f.hasMoat = uint8_t(f.siege > 0 && r() % 2);
        b.moatSecond = uint8_t(r() % 3 == 0);
        f.siegeKind = int32_t(r() % 4);  // the drawbridge
        sieges += f.siege > 0;
        for (int32_t& fr : b.wallFrame) fr = int32_t(r() % 3);
        if (spells && spellPick == 0x0e && f.siege > 0)  // Earthquake: walls standing to hit
            for (int32_t& wl : b.wallLevel) wl = int32_t(r() % 4);
        if (walls) {  // the sections standing, damaged or fallen; the hero's Ballistics
            std::mt19937 rw(uint32_t(it) * 2654435761u + 77u);
            for (int32_t& wl : b.wallLevel) wl = int32_t(rw() % 4);
            w.hasHero[0] = true;
            f.heroes[0] = &w.heroes[0];
            w.heroes[0].secSkill[10] = int8_t(rw() % 4);
        }
        const int32_t bg = int32_t(r() % 6);
        b.background = bg == 0 ? kSiegeBackground + int32_t(f.townType)
                     : bg == 1 ? kMagicBackground + int32_t(r() % 10)
                     : bg == 2 ? kBoatBackground + int32_t(r() % 3)
                               : int32_t(r() % 30);
        b.largeObstacle = r() % 3 == 0 ? int32_t(r() % 34) : -1;
        // Stacks on the grid (columns 1..15), some dead lists.
        for (int side = 0; side < 2; ++side) {
            const int32_t n = int32_t(1 + r() % 7);
            b.stackCount[size_t(side)] = n;
            for (int32_t i = 0; i < kStacksPerSide; ++i) {
                BattleStack& x = b.stacks[size_t(side)][size_t(i)];
                x = RandomStack(r, s.stats, side, i);
                x.type = types[r() % types.size()];
                // castSpell's Magic Channel: Familiars (0x2b) on a side give its hero mana back with the message and
                // the channel's two effects (the sides' rows walked with the other side's count).
                if (spells && i < 2 && r() % 6 == 0) x.type = 0x2b;
                // The action test (its own stream): stacks whose turn has a visible part - wraiths draining the other
                // hero's mana (setNextArmy), azure dragons (applyAzureDragonFear), enchanters (castEnchanterSpell),
                // faerie dragons, first aid tents (processFirstAid: their hero's First Aid), wights (regeneration).
                if (actions && actionPick == 10 && i == 0) {  // the first stacks: casters
                    std::mt19937 rt(uint32_t(it) * 2246822519u + uint32_t(side) + 0x448260u);
                    static const int32_t kCasters[] = {0x0d, 0x0d, 0x33, 0x33, 0x25, 0x5b, 0x7b, 0x7d, 0x7f, 0x81, 0x86};
                    x.type = kCasters[rt() % 11];
                } else if (actions && actionPick == 6 && i == 0) {  // the striker: now and then an ability's
                    std::mt19937 rt(uint32_t(it) * 1103515245u + uint32_t(side) + 0x440bc0u);
                    static const int32_t kAbility[] = {0x16, 0x17, 0x18, 0x19, 0x3b, 0x42, 0x43, 0x8d, 0x45, 0x4c,
                                                       0x4d, 0x6a, 0x6b, 0x51, 0x6d, 0x87, 0x3f, 0x67, 0x5d, 0x3e,
                                                       0x3f, 0x6d, 0x6d, 0x6c, 0x5c};
                    const uint32_t k = rt() % 4;  // a thunderbird in half (its lightning is one blow in five)
                    if (k < 2) x.type = 0x5d;
                    else if (k == 2) x.type = kAbility[rt() % (sizeof kAbility / sizeof kAbility[0])];
                } else if (actions && actionPick == 11 && i == 1 && w.hasHero[side]) {
                    x.type = 0x93;  // the first aid tent (its hero's First Aid)
                } else if (actions && i < 4) {
                    std::mt19937 rt(uint32_t(it) * 2891336453u + uint32_t(side * 8 + i) * 7u + 10u);
                    if (rt() % 2 == 0) {
                        static const int32_t kTurn[] = {0x3d, 0x3d, 0x3d, 0x84, 0x84, 0x88, 0x86, 0x93, 0x3c};
                        x.type = kTurn[rt() % 9];
                        if (x.type == 0x93 && !w.hasHero[side]) x.type = 0x3d;
                    }
                }
                if (input && i == 0 && r() % 3 == 0) {  // the casters' and the siege's commands and hints
                    static const int32_t kSpecial[] = {0x0d, 0x25, 0x33, 0x5b, 0x7b, 0x7d, 0x7f, 0x81, 0x86, 0x91, 0x5e, 0x93};
                    x.type = kSpecial[r() % (sizeof kSpecial / sizeof kSpecial[0])];
                    // The catapult and the first aid tent read their hero's Ballistics / First Aid.
                    if ((x.type == 0x91 || x.type == 0x93) && !w.hasHero[side]) x.type = 0x5e;
                }
                // The attack test's blows with an ability after the hit (doPostAttack: binding, blinding, disease,
                // curse, aging, stone gaze, paralysis, poison, acid, life drain, death stare, lightning) in a third of
                // the battles: showSpellMessage's creature arms and the messages; their own stream.
                if (attacks && side == 0 && i == 0) {
                    std::mt19937 rab(uint32_t(it) * 1103515245u + 12345u);
                    static const int32_t kAbility[] = {0x16, 0x17, 0x18, 0x19, 0x3b, 0x42, 0x43, 0x8d, 0x45, 0x4c,
                                                       0x4d, 0x6a, 0x6b, 0x51, 0x6d, 0x87, 0x3f, 0x67, 0x5d};
                    if (rab() % 3 == 0) x.type = kAbility[rab() % (sizeof kAbility / sizeof kAbility[0])];
                }
                // uitest18 (its own stream, EdgeLayout): in a quarter of the attack battles a Greater Titan (missile
                // offsets 76 right, 11 / -131 up; its bolt CPRGTIX.DEF is 78 wide) shoots so that the missile starts
                // past the combat area and army::animateMissile clips its update area: on the right (0x43f7e6, the
                // Titan at column 15 of an odd row, its target at column 15 of the row above), on the left (0x43f7c7,
                // mirrored at column 1) and at the top (0x43f7d6, both in row 0, the target a tall dragon right of
                // the Titan: the shot goes up, the bolt starts at y -3). The stacks are placed below.
                if (attacks && i == 0 && EdgeLayout(it) >= 0) {
                    const int layout = EdgeLayout(it);
                    if (side == (layout == 1 ? 1 : 0)) x.type = 41;  // the shooter
                    else if (layout == 2) x.type = std::array<int32_t, 4>{26, 27, 82, 83}[size_t(it % 4)];
                }
                // The input test's sieges: the catapult acting now and then (its hint over the walls), own stream.
                if (input && side == 0 && i == 0 && f.siege > 0 && w.hasHero[0] &&
                    std::mt19937(uint32_t(it) * 69069u + 3u)() % 3 == 0)
                    x.type = 0x91;
                if (walls && side == 0 && i == 0)  // the shooter: the catapult, a Cyclops, a Cyclops King
                    x.type = std::array<int32_t, 3>{0x91, 0x5e, 0x5f}[size_t(it / 3 % 3)];
                // The action test: a catapult or a tent reads its controller's skill without a null test
                // (isComputerAction in getControl): only with both heroes there.
                if (actions && (x.type == 0x91 || x.type == 0x93) && !(w.hasHero[0] && w.hasHero[1])) x.type = 0x3d;
                x.info = s.stats[size_t(x.type)];
                if (oor596 && i == 0) {  // uitest22: the Rust Dragon and the stack of type -596 (initialized below)
                    // oor-recheck-combat (its own stream): in half the battles another striker with an ability after
                    // the blow that names the -596 target - a Vampire Lord missing some troops (the life drain's
                    // target name, doPostAttack GOG 0x440d1a), a Mighty Gorgon (the death stare) or a Thunderbird
                    // (the lightning).
                    static const int32_t kOorStrikers[] = {0x87, 0x87, 0x87, 0x3f, 0x3f, 0x67, 0x5d};
                    const int32_t striker = kOorStrikers[std::mt19937(uint32_t(it) * 2654435761u + 0x440d1au)() % 7];
                    x.type = side == 0 ? striker : -596;
                    const std::optional<CreatureStats> row = CreatureStatsAt(s.Context(f, mapKind), x.type);
                    if (row) x.info = *row;
                    if (x.type == 0x3f) x.startCount = x.count + 1 + int32_t(it % 7);  // troops to drain back
                }
                // The shooters' last shot and no shots left (combatMessage's hint lines).
                if (input && r() % 4 == 0) x.info.shots = int32_t(r() % 2);
                x.side = side;
                x.sideIndex = i;
                x.position = -1;
            }
            for (int32_t i = 0; i < n; ++i) {
                BattleStack& x = b.stacks[size_t(side)][size_t(i)];
                // Stacks on the moat's cells now and then (drawOccupant's moat overlay), from their own stream.
                std::mt19937 rmoat(uint32_t(it) * 40503u + uint32_t(side * 32 + i));
                for (int tries = 0; tries < 60; ++tries) {
                    int32_t p = int32_t(r() % kHexCount);
                    if (f.hasMoat && (mode == 0 || input) && tries < 2 && rmoat() % 2)
                        p = int32_t(rmoat() % 2 ? tables.moat[rmoat() % 11] : tables.innerMoat[rmoat() % 11]);
                    const int32_t col = p % 17;
                    if (col < 2 || col > 14 || f.cellSide[size_t(p)] >= 0) continue;
                    const bool wide = (x.info.flags & 1) != 0;
                    const int32_t second = p + (x.orientation != 0 ? 1 : -1);
                    if (wide && f.cellSide[size_t(second)] >= 0) continue;
                    x.position = p;
                    f.cellSide[size_t(p)] = int8_t(side);
                    f.cellIndex[size_t(p)] = int8_t(i);
                    f.cellSecondHex[size_t(p)] = int8_t(wide ? x.orientation == 0 : -1);
                    if (wide) {
                        f.cellSide[size_t(second)] = int8_t(side);
                        f.cellIndex[size_t(second)] = int8_t(i);
                        f.cellSecondHex[size_t(second)] = int8_t(x.orientation != 0);
                    }
                    break;
                }
                if (x.position < 0) {  // no free cell: the side ends here
                    b.stackCount[size_t(side)] = i;
                    break;
                }
            }
            if (b.stackCount[size_t(side)] == 0) {
                b.stackCount[size_t(side)] = 1;
                b.stacks[size_t(side)][0].position = -1;
            }
            // The input test's sieges: the defender's arrow towers as setupCombat deploys them (type 149 on the keep's
            // 0xfe, the lower tower's 0xff, the upper tower's 0xfb, past the living stacks, their slots in the towers'
            // records): resetRound and resetCyclingCreatures skip them at the end of the placement. Their own stream.
            // (uitest8: the idle test's sieges too - a tower as the last moved stack marks its archer.)
            if ((input || idle || actions) && side == 1 && f.siege >= 2) {
                std::mt19937 rt(uint32_t(it) * 16807u + 5u);
                if (rt() % 2) {
                    static const int32_t kTowerHex[3] = {0xfe, 0xfb, 0xff};  // towers[0..2]
                    for (int q = 0; q < (f.siege == 3 ? 3 : 1); ++q) {
                        const int32_t slot = b.stackCount[1];
                        if (slot >= kStacksPerSide - 2) break;
                        BattleStack& x = b.stacks[1][size_t(slot)];
                        x.type = kArrowTower;
                        x.info = s.stats[size_t(kArrowTower)];
                        x.position = kTowerHex[q];
                        x.count = int32_t(1 + rt() % 20);
                        if (actions) {  // as setupCombat deploys them: no morale, standing (cs_wait, not fidgeting)
                            x.morale = x.luck = 0;
                            x.animation = 2;
                            x.animationFrame = 0;
                        }
                        b.towers[size_t(q)].armySlot = slot;
                        ++b.stackCount[1];
                        ++towerStacks;
                    }
                }
            }
            if (spells || actions)  // free slots past the dead ones for the stacks the spells add (summoning, clone; after the
                                    // towers)
                for (int32_t i = b.stackCount[size_t(side)] + 2; i < kStacksPerSide; ++i)
                    b.stacks[size_t(side)][size_t(i)].type = -1;
            // Dead stacks (slots past the living ones) in some cells.
            for (int32_t i = b.stackCount[size_t(side)]; i < b.stackCount[size_t(side)] + 2 && i < kStacksPerSide; ++i) {
                if (r() % 2) continue;
                const int32_t p = int32_t(18 + r() % 150);
                if (p % 17 == 0 || p % 17 == 16) continue;
                BattleStack& x = b.stacks[size_t(side)][size_t(i)];
                x.position = p;
                DeadList& d = b.dead[size_t(p)];
                if (d.count >= kDeadPerHex) continue;
                d.side[d.count] = int8_t(side);
                d.index[d.count] = int8_t(i);
                d.second[d.count] = int8_t(r() % 3 == 0 ? x.orientation : -1);
                ++d.count;
            }
        }
        // Obstacles anchored on free cells, of every shape.
        for (int n = int(r() % 6); n > 0; --n) {
            const int32_t p = int32_t(18 + r() % 150);
            if (p % 17 == 0 || p % 17 == 16 || (f.obstacleBits[size_t(p)] & 1)) continue;
            Battle::Obstacle o;
            o.anchor = uint8_t(p);
            o.shape = int16_t(r() % h3::ui::kShapeCount);
            o.ownerSide = int8_t(int32_t(r() % 3) - 1);
            o.triggered = uint8_t(r() % 2);
            b.obstacles.push_back(o);
            f.obstacleBits[size_t(p)] |= 1;
            b.obstacleIndex[size_t(p)] = int32_t(b.obstacles.size() - 1);
            ++obstacles;
        }
        for (int q = 0; q < 12; ++q) f.obstacleBits[r() % kHexCount] |= uint8_t(r() % 2 ? 2 : 0x20);
        if (seq) {  // traps on some obstacles' anchors: quicksand, a land mine, a fire wall
            for (Battle::Obstacle& o : b.obstacles) {
                if (r() % 2) continue;
                const int kind = int(r() % 3);
                o.shape = int16_t(kind == 0 ? h3::ui::kShapeQuicksand : kind == 1 ? h3::ui::kShapeLandMine : 97);
                o.ownerSide = int8_t(r() % 2);
                o.damage = int32_t(r() % 120);
                f.obstacleBits[o.anchor] = uint8_t((f.obstacleBits[o.anchor] & ~3) | (kind == 0 ? 4 : kind == 1 ? 8 : 0x10));
                // The shape's cells (TObstacleInfo +6 count, +8 offsets): removeObstacle clears them.
                const uint8_t* info = Raw<uint8_t>(h3::ui::ShapeAddress(ref::ExeFor<h3::ui::CombatScreenExeData>(), o.shape));
                o.cells.assign(reinterpret_cast<const int8_t*>(info + 8), reinterpret_cast<const int8_t*>(info + 8) + info[6]);
                ++traps;
            }
            if (spells)  // every obstacle's cells from its shape (removeObstacle clears them)
                for (Battle::Obstacle& o : b.obstacles) {
                    const uint8_t* info = Raw<uint8_t>(h3::ui::ShapeAddress(ref::ExeFor<h3::ui::CombatScreenExeData>(), o.shape));
                    o.cells.assign(reinterpret_cast<const int8_t*>(info + 8), reinterpret_cast<const int8_t*>(info + 8) + info[6]);
                }
            for (int q = 0; q < 6; ++q) {  // walls and blocked cells off the anchors
                const int32_t p = int32_t(r() % kHexCount);
                if (b.obstacleIndex[size_t(p)] < 0) f.obstacleBits[size_t(p)] &= 0xfc;
            }
        }
        if (attacks) {  // side 1's first single-hex stack moved next to side 0's first stack
            const BattleStack& a = b.stacks[0][0];
            BattleStack& d = b.stacks[1][0];
            if (a.position >= 0 && d.position >= 0 && !(d.info.flags & 1)) {
                for (int dir = 0; dir < 6; ++dir) {
                    const int32_t n = Neighbour(b, a.position, dir);
                    if (n < 0 || f.cellSide[size_t(n)] >= 0 || (f.obstacleBits[size_t(n)] & 3) || n % 17 < 1 ||
                        n % 17 > 15)
                        continue;
                    f.cellSide[size_t(d.position)] = -1;
                    f.cellIndex[size_t(d.position)] = -1;
                    f.cellSecondHex[size_t(d.position)] = -1;
                    d.position = n;
                    f.cellSide[size_t(n)] = 1;
                    f.cellIndex[size_t(n)] = 0;
                    f.cellSecondHex[size_t(n)] = -1;
                    break;
                }
            }
        }
        if (attacks && EdgeLayout(it) >= 0) {  // the uitest18 layouts (above): the two first stacks moved
            const int layout = EdgeLayout(it);
            BattleStack& a = b.stacks[0][0];
            BattleStack& d = b.stacks[1][0];
            auto cellsOf = [](const BattleStack& x) {
                std::vector<int32_t> c;
                if (x.position < 0) return c;
                c.push_back(x.position);
                if (x.info.flags & 1) c.push_back(x.position + (x.orientation != 0 ? 1 : -1));
                return c;
            };
            auto freeFor = [&](int32_t n) {
                if (n < 0 || n >= kHexCount || (f.obstacleBits[size_t(n)] & 3)) return false;
                if (f.cellSide[size_t(n)] < 0) return true;
                for (const BattleStack* x : {&a, &d})
                    for (int32_t c : cellsOf(*x))
                        if (c == n) return true;
                return false;
            };
            auto place = [&](BattleStack& x, int side, int32_t n) {
                const bool wide = (x.info.flags & 1) != 0;
                const int32_t second = n + (x.orientation != 0 ? 1 : -1);
                f.cellSide[size_t(n)] = int8_t(side);
                f.cellIndex[size_t(n)] = 0;
                f.cellSecondHex[size_t(n)] = int8_t(wide ? x.orientation == 0 : -1);
                if (wide) {
                    f.cellSide[size_t(second)] = int8_t(side);
                    f.cellIndex[size_t(second)] = 0;
                    f.cellSecondHex[size_t(second)] = int8_t(x.orientation != 0);
                }
                x.position = n;
            };
            const bool shooterWide = ((layout == 1 ? d : a).info.flags & 1) != 0;
            if (a.position >= 0 && d.position >= 0 && !shooterWide) {
                // The shooter's cell and its target's (a dragon's two in the top layout: the second on the left).
                std::vector<std::pair<int32_t, std::vector<int32_t>>> tries;  // shooter cell, target cells
                if (layout == 0)
                    for (int row = 1; row < 11; row += 2) tries.push_back({row * 17 + 15, {(row - 1) * 17 + 15}});
                else if (layout == 1)
                    for (int row = 2; row < 11; row += 2) tries.push_back({row * 17 + 1, {(row - 1) * 17 + 1}});
                else
                    for (int col = 2; col < 13; ++col) tries.push_back({col, {col + 2, col + 1}});
                BattleStack& shooter = layout == 1 ? d : a;
                BattleStack& victim = layout == 1 ? a : d;
                const bool victimWide = (victim.info.flags & 1) != 0;
                for (const auto& t : tries) {
                    // The target's cells: one for a single-hex stack, two (the second on the side its orientation
                    // gives) for a wide one; the layouts with one target cell take only a single-hex target.
                    if (victimWide != (t.second.size() == 2)) continue;
                    if (victimWide && t.second[1] != t.second[0] + (victim.orientation != 0 ? 1 : -1)) continue;
                    bool ok = freeFor(t.first);
                    for (int32_t c : t.second) ok = ok && freeFor(c) && c != t.first;
                    if (!ok) continue;
                    for (const BattleStack* x : {&a, &d})
                        for (int32_t c : cellsOf(*x)) {
                            f.cellSide[size_t(c)] = -1;
                            f.cellIndex[size_t(c)] = -1;
                            f.cellSecondHex[size_t(c)] = -1;
                        }
                    place(shooter, layout == 1 ? 1 : 0, t.first);
                    place(victim, layout == 1 ? 0 : 1, t.second[0]);
                    ++edgeLayouts[layout];
                    break;
                }
            }
        }
        b.obstacleFrame = int32_t(r() % 40);
        b.currentActiveSide = int32_t(r() % 2);
        b.currentMonSide = int32_t(r() % 2);
        b.currentMonIndex = int32_t(r() % uint32_t(b.stackCount[size_t(b.currentMonSide)]));
        // An arrow tower acts through keepAttack, never as the stack under the player's control.
        if (b.stacks[size_t(b.currentMonSide)][size_t(b.currentMonIndex)].type == kArrowTower) b.currentMonIndex = 0;
        b.localHuman = {uint8_t(r() % 2), uint8_t(r() % 2)};
        // A spell's caster: castSpell dims the spell button of a human's window unless m_debugNoSpellLimit (+0x13d74).
        // A spell's caster: castSpell dims a human hero's spell button unless m_debugNoSpellLimit (+0x13d74) - the
        // spell test builds the combat windows for it.
        b.debugFlags = {uint8_t(spells ? r() % 3 == 0 : 0), uint8_t(r() % 8 == 0), uint8_t(r() % 8 == 0)};
        if (spells) {  // the sides' human flags (game::isHuman of their players)
            b.notAi = {uint8_t(r() % 2), uint8_t(r() % 2)};
            if (b.playerIds[0] == b.playerIds[1]) b.notAi[1] = b.notAi[0];
        }
        b.blueHighlight = uint8_t(r() % 3 == 0);
        b.creatureAtMousePos = int32_t(r() % kHexCount);
        if ((idle || seq) && b.blueHighlight && b.field.cellSide[size_t(b.creatureAtMousePos)] < 0) b.blueHighlight = 0;
        if (r() % 3 == 0) {
            const int8_t side = int8_t(r() % 2);
            const int8_t index = int8_t(r() % uint32_t(b.stackCount[size_t(side)]));
            const int32_t at = b.stacks[size_t(side)][size_t(index)].position;
            if (at >= 0 && at < kHexCount) b.activeStack = {side, index};
        }
        if (idle) {  // uitest8: an arrow tower as the last moved stack (after its shot), its own stream
            std::mt19937 rs(uint32_t(it) * 2891336453u + 1u);
            if (rs() % 2)
                for (int32_t i = 0; i < b.stackCount[1]; ++i)
                    if (b.stacks[1][size_t(i)].type == kArrowTower) {
                        b.activeStack = {1, int8_t(i)};
                        break;
                    }
        }
        for (uint8_t& v : b.gridShade) v = uint8_t(r() % 6 == 0 ? 1 + r() % 3 : 0);
        // The redraw marks (computeMaxExtent) of what is there: stacks on the grid, heroes, archers.
        b.redraw.fill(0);
        for (int side = 0; side < 2; ++side)
            for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i)
                if (b.stacks[size_t(side)][size_t(i)].position >= 0) b.redraw[size_t(side * 20 + i)] = uint8_t(r() % 4 == 0);
        for (size_t q = 0; q < 2; ++q)
            if (w.hasHero[q]) b.redraw[40 + q] = b.redraw[42 + q] = uint8_t(r() % 4 == 0);
        for (size_t q = 0; q < 3; ++q) b.redraw[44 + q] = uint8_t(r() % 4 == 0);
        if (actions)  // a tower's stack is never marked (markCreatureEffect marks its turret): it has no sprite
            for (int32_t i = 0; i < b.stackCount[1]; ++i)
                if (b.stacks[1][size_t(i)].type == kArrowTower) b.redraw[size_t(20 + i)] = 0;
        if (f.siege >= 2) InitializeArchers(b, k);
        scr.prefs.showGrid = int32_t(r() % 2);
        scr.prefs.showMouseHex = int32_t(r() % 2);
        scr.prefs.shadeLevel = int32_t(r() % 2);
        scr.prefs.armyInfoLevel = 0;
        scr.prefs.speed = int32_t(r() % 3);
        uint8_t* config = Raw<uint8_t>(cg::kConfig);
        Put32(config + 0x64, uint32_t(scr.prefs.showGrid));
        Put32(config + 0x68, uint32_t(scr.prefs.showMouseHex));
        Put32(config + 0x6c, uint32_t(scr.prefs.shadeLevel));
        Put32(config + 0x70, 0);
        Put32(config + 0x94, uint32_t(scr.prefs.speed));
        scr.data.mapKind = mapKind;

        // Ours: the pictures, then the frames and tints chosen on them.
        trace("ours", it);
        scr.refused = 0;
        h3::ui::OpenCombatScreen(scr, b);
        scr.combatShowIt = 1;
        // The original draws the gate's and the back wall's pictures without a null test: a town without them
        // (the closed gate's frame, a Tower's moat) keeps the drawbridge up.
        if (f.siege > 0 && f.siegeKind != 3 && !scr.wallImages[h3::ui::kWallDoor][size_t(f.siegeKind)]) f.siegeKind = 3;
        const bool noBackWall = f.siege > 0 && !scr.wallImages[h3::ui::kWallBack][0];  // drawn without a null test
        scr.heroLimits = {};
        scr.flagLimits = {};
        if (noBackWall) {  // the image would read the null picture
            h3::ui::CloseCombatScreen(scr, b);
            ++refusedCases;
            continue;
        }
        for (int side = 0; side < 2; ++side) {
            for (int32_t i = 0; i < b.stackCount[size_t(side)] + 2 && i < kStacksPerSide; ++i) {
                if (i >= b.stackCount[size_t(side)]) h3::ui::LoadStackResources(scr, b, {int8_t(side), int8_t(i)});
                BattleStack& x = b.stacks[size_t(side)][size_t(i)];
                const h3::res::Def* icon = scr.stackSprites[size_t(side)][size_t(i)];
                if (!icon) continue;
                const std::vector<int> seqs = Sequences(*icon);
                if (seqs.empty()) continue;
                const int seq = r() % 3 ? int(r() % 3) : seqs[r() % seqs.size()];
                h3::ui::stackfield::FrameType(x) = h3::ui::SpriteFrames(*icon, seq) ? seq : seqs[0];
                if (idle) h3::ui::stackfield::FrameType(x) = h3::ui::SpriteFrames(*icon, 1) && r() % 3 == 0 ? 1 : 2;
                h3::ui::stackfield::FrameIndex(x) =
                    int32_t(r() % uint32_t(h3::ui::SpriteFrames(*icon, h3::ui::stackfield::FrameType(x))));
                h3::ui::stackfield::WalkDirection(x) = int32_t(r() % 9);
                x.lastAnimationTime = uistand::g_clock - uint32_t(r() % 12000);
                h3::ui::stackfield::IsMoving(x) = uint8_t(r() % 6 == 0);
                h3::ui::stackfield::NotHere(x) = uint8_t(r() % 15 == 0);
                h3::ui::stackfield::CountOverride(x) = r() % 4 ? -1 : int32_t(r() % 100);
                h3::ui::stackfield::XSpecialMod(x) = r() % 5 ? 0 : int32_t(r() % 21) - 10;
                h3::ui::stackfield::YSpecialMod(x) = r() % 5 ? 0 : int32_t(r() % 21) - 10;
                h3::ui::stackfield::DrawPriority(x) = int32_t(r() % 9);
                h3::ui::stackfield::AreaEffectTarget(x) = uint8_t(r() % 8 == 0);
                h3::ui::stackfield::ShowPowEffect(x) = uint8_t(r() % 4 == 0);
                if (anim || spells || input) h3::ui::stackfield::ShowPowEffect(x) = 0;  // the effects set it while they play
                const uint32_t tint = r() % 10;
                if (tint == 0) x.info.flags |= 0x20000000u;
                if (tint == 1) x.info.flags |= 0x40000000u;
                if (tint == 2) x.info.flags |= 0x800000u;
                if (tint == 3) x.spellDuration[70] = 1;
                h3::ui::stackfield::SetPaletteEffect(x, float(r() % 200) / 100.0f);
                x.count = int32_t(1 + r() % 999);
                // A single creature now and then in the sequences: the messages' singular forms (one killed, one
                // Familiar, a lone target petrified or aged).
                if ((seq || input) && r() % 5 == 0) x.count = 1;
                // The attack's target alone in half of the battles, facing a lone attacker (the abilities' one-creature
                // messages: the target must live through the blow).
                if (attacks && i == 0 && std::mt19937(uint32_t(it) * 69069u + 3u)() % 2) x.count = 1;
                if (seq || input) {  // no hit pending: powEffect plays the sequences these name
                    x.attackedAlready = 0;
                    x.unk01[0] = x.unk01[1] = x.unk01[2] = 0;
                    x.hasLosses = 0;
                    x.isDead = 0;
                    x.spellToApply = -1;
                }
                x.activeSpellCount = int32_t(r() % 3);
                for (int q = 0; q < 3; ++q) x.spellDuration[r() % 81] = int32_t(r() % 3);

                ++frames;
            }
        }
        for (size_t q = 0; q < 2; ++q) {
            b.heroFlagFrame[q] = 0;
            if (scr.flagSprites[q]) b.heroFlagFrame[q] = int32_t(r() % uint32_t(std::max(1, h3::ui::SpriteFrames(*scr.flagSprites[q], 0))));
            if (const h3::res::Def* h = scr.heroSprites[q]) {
                const std::vector<int> seqs = Sequences(*h);
                if (!seqs.empty()) {
                    b.heroFrameType[q] = seqs[r() % seqs.size()];
                    b.heroFrameIndex[q] = int32_t(r() % uint32_t(h3::ui::SpriteFrames(*h, b.heroFrameType[q])));
                }
            }
        }
        for (size_t q = 0; q < 3; ++q) {
            TowerState& a = b.towers[q];
            a.orientation = int32_t(r() % 2);
            if (const h3::res::Def* d = scr.archerSprites[q]) {
                const std::vector<int> seqs = Sequences(*d);
                a.defGroup = seqs.empty() ? 2 : seqs[r() % seqs.size()];
                a.frame = int32_t(r() % uint32_t(std::max(1, h3::ui::SpriteFrames(*d, a.defGroup))));
            }
        }
        int32_t powEffect = -1;
        if (r() % 2) {
            // An effect placed over a stack (the other placements leave the coordinates uninitialised).
            do powEffect = int32_t(r() % 83);
            while ((tables.spellEffects[size_t(powEffect)].flags & 0xf) > 3);
            // uitest18, its own stream: a quarter of the effects get a placement past 3 instead (Firestorm, the
            // rays, the fire walls, land mines, quicksand, Death Cloud): army::drawToBuffer's switch default
            // 0x43e98e draws them at (flags, flags).
            if (std::mt19937(uint32_t(it) * 2246822519u + 18u)() % 4 == 0) {
                static const int32_t kFarPlacements[] = {12, 13, 43, 44, 47, 55, 66, 72};
                powEffect = kFarPlacements[std::mt19937(uint32_t(it) * 3266489917u + 18u)() % 8];
            }
            scr.powSprite = st.ui.GetSprite(tables.spellEffects[size_t(powEffect)].sprite.c_str());
            scr.powSpellEffect = powEffect;
            scr.powFrameIndex = scr.powSprite ? int32_t(r() % uint32_t(h3::ui::SpriteFrames(*scr.powSprite, 0) + 1)) : 0;
        } else {  // no effect playing: no stack shows it (the original reads the null sprite)
            for (auto& sideStacks : b.stacks)
                for (BattleStack& x : sideStacks) h3::ui::stackfield::ShowPowEffect(x) = 0;
        }

        if (seq || input)  // no hit pending on any stack (powEffect plays the sequences these name)
            for (auto& sideStacks : b.stacks)
                for (BattleStack& x : sideStacks) {
                    x.attackedAlready = 0;
                    x.unk01[0] = x.unk01[1] = x.unk01[2] = 0;
                    x.hasLosses = 0;
                    x.isDead = 0;
                    x.spellToApply = -1;
                }
        // The image: the battle, its pictures, the same frames.
        trace("image", it);
        if (oor596) {
            // uitest22: cursed ground; the -596 stack as army::init leaves it at its cell (after the random states
            // above: they are no part of it).
            f.specialTerrain = 2;
            BattleStack& d = b.stacks[1][0];
            // At most 300 of them: the row's 6684324 hit points times the count stay below 2^31 (a larger stack's
            // total wraps, the blow kills it all, and a hero-less side's siege weapon dying reads the null hero in
            // hero::destroySiegeWeaponArtifact GOG 0x4d9298: the original's fault, ours refuses).
            int32_t count = 1 + int32_t(std::mt19937(uint32_t(it) * 2654435761u + 22u)() % 300);
            // oor-recheck-combat: a Mighty Gorgon's death stare kills at most (gorgons + 9) / 10 of them: some live
            // (the last one dying is a hero-less side's siege weapon: the original's fault, see above).
            if (b.stacks[0][0].type == 0x67 && count <= (b.stacks[0][0].count + 9) / 10)
                count = (b.stacks[0][0].count + 9) / 10 + 1;
            if (d.type == -596 && d.position >= 0 && b.stackCount[1] > 0) {
                const CombatContext c = s.Context(f, mapKind);
                if (InitStack(d, -596, count, f.heroes[1], 1, 0, d.position, 0, 0, f, c)) ++oor596Stacks;
                // army::loadResources again after the initialisation (the screen opened above loaded the stack
                // before it: initClean dropped the handles and the image height).
                if (scr.stackSprites[1][0]) st.ui.Dispose(scr.stackSprites[1][0]);
                scr.stackSprites[1][0] = nullptr;
                h3::ui::LoadStackResources(scr, b, {1, 0});
            }
        }
        if (input) combat_input::Prepare(r, w, scr);
        if (actions) {
            // The action test's order for the acting stack (its own stream, ActionPick): defend, wait, none, a first
            // aid tent of either side healing one of the side's stacks, a creature's spell (side 0's or 1's first
            // stack is a caster: an archangel's resurrection, a pit lord's demons, the enchanting casters), a shot
            // (an arrow tower in a castle, else a shooter), a step to a free neighbouring cell, a retreat or a
            // surrender (the battle ends: checkWin after the action), or any order with the other side already gone
            // (checkWin before it). The ends now and then with a human side (resetMouse's human arm).
            std::mt19937 ra(uint32_t(it) * 0x9e3779b9u + 0x478d80u);
            int32_t action = actionPick;
            b.nextActionExtra = b.nextActionGridIndex = b.nextActionGridIndex2 = -1;
            b.thisNetHasControl = 1;
            auto onGrid = [&](int32_t sd, int32_t i) {
                const BattleStack& x = b.stacks[size_t(sd)][size_t(i)];
                return x.position >= 0 && x.position < kHexCount && x.count > 0 && !(x.info.flags & kStackGone);
            };
            if (action == 11) {
                int32_t side = b.currentMonSide, tent = -1;
                for (int32_t sd = 0; sd < 2 && tent < 0; ++sd)
                    for (int32_t i = 0; i < b.stackCount[size_t(sd)]; ++i)
                        if (b.stacks[size_t(sd)][size_t(i)].type == 0x93 && onGrid(sd, i)) {
                            side = sd;
                            tent = i;
                        }
                std::vector<int32_t> patients;
                for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
                    const BattleStack& x = b.stacks[size_t(side)][size_t(i)];
                    if (i != tent && onGrid(side, i) && !(x.info.flags & kSiegeWeapon)) patients.push_back(i);
                }
                if (tent < 0 || patients.empty()) {
                    action = 3;
                } else {
                    b.currentMonSide = side;
                    b.currentMonIndex = tent;
                    BattleStack& x = b.stacks[size_t(side)][size_t(patients[ra() % patients.size()])];
                    x.healthLost = x.info.hitPoints > 1 ? int32_t(ra() % uint32_t(x.info.hitPoints)) : 0;
                    b.nextActionGridIndex = x.position;
                }
            } else if (action == 10) {  // the caster (a first stack, see the type loop) at a target
                const int32_t side = int32_t(ra() % 2);
                const int32_t other = 1 - side;
                const int32_t casterSide = onGrid(side, 0) ? side : other;
                if (!onGrid(casterSide, 0)) {
                    action = 3;
                } else {
                    b.currentMonSide = casterSide;
                    b.currentMonIndex = 0;
                    BattleStack& st = b.stacks[size_t(casterSide)][0];
                    st.info.spellCharges = int32_t(1 + ra() % 3);
                    static const int32_t kFaerie[] = {22, 23, 21, 15, 16, 19, 24, 25};
                    st.faerieDragonSpell = kFaerie[ra() % 8];
                    if (st.type == 0x0d) {  // the archangel: one of its side's stacks below its count
                        std::vector<int32_t> hurt;
                        for (int32_t i = 1; i < b.stackCount[size_t(casterSide)]; ++i)
                            if (onGrid(casterSide, i)) hurt.push_back(i);
                        if (!hurt.empty()) {
                            BattleStack& x = b.stacks[size_t(casterSide)][size_t(hurt[ra() % hurt.size()])];
                            x.startCount = x.count + 1 + int32_t(ra() % 40);
                            b.nextActionGridIndex = x.position;
                        }
                    } else if (st.type == 0x33) {  // the pit lord: a corpse of its side
                        for (int32_t h = 0; h < kHexCount && b.nextActionGridIndex < 0; ++h) {
                            const DeadList& dl = b.dead[size_t(h)];
                            for (int32_t q = 0; q < dl.count; ++q)
                                if (dl.side[q] == casterSide && f.cellSide[size_t(h)] < 0) b.nextActionGridIndex = h;
                        }
                    } else {  // a stack of either side
                        const StackRef t = PickStack(ra, b, ra() % 2 ? casterSide : other);
                        if (!t.Null()) b.nextActionGridIndex = b.At(t).position;
                    }
                    if (b.nextActionGridIndex < 0) b.nextActionGridIndex = int32_t(ra() % kHexCount);
                }
            } else if (action == 7) {  // a shot: an arrow tower, else a shooter with shots, at an enemy
                StackRef shooter{};
                for (int32_t i = 0; i < b.stackCount[1]; ++i)
                    if (b.stacks[1][size_t(i)].type == kArrowTower && ra() % 2) shooter = StackRef{1, int8_t(i)};
                if (shooter.Null())
                    for (int32_t sd = 0; sd < 2 && shooter.Null(); ++sd)
                        for (int32_t i = 0; i < b.stackCount[size_t(sd)]; ++i)
                            if (onGrid(sd, i) && (b.stacks[size_t(sd)][size_t(i)].info.flags & 4) &&
                                b.stacks[size_t(sd)][size_t(i)].type != kArrowTower &&
                                !(b.stacks[size_t(sd)][size_t(i)].info.flags & kSiegeWeapon)) {  // (the ballista: no turns)
                                shooter = StackRef{int8_t(sd), int8_t(i)};
                                b.stacks[size_t(sd)][size_t(i)].info.shots = int32_t(1 + ra() % 4);
                                break;
                            }
                const StackRef t = shooter.Null() ? StackRef{} : PickStack(ra, b, 1 - shooter.side);
                if (shooter.Null() || t.Null() || !onGrid(t.side, t.index)) {
                    action = 3;
                } else {
                    b.currentMonSide = shooter.side;
                    b.currentMonIndex = shooter.index;
                    b.nextActionGridIndex = b.At(t).position;
                }
            } else if (action == 2) {  // a step to a free cell of the row
                const StackRef c0{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)};
                const BattleStack& st = b.At(c0);
                const int32_t at = st.position, to = at + (ra() % 2 ? 1 : -1);
                const bool free = at >= 0 && at < kHexCount && to >= 0 && to < kHexCount && to % 17 != 0 &&
                                  to % 17 != 16 && at / 17 == to / 17 && !(st.info.flags & 1) &&
                                  f.cellSide[size_t(to)] < 0 && f.obstacleBits[size_t(to)] == 0 &&
                                  !(st.info.flags & 0x200040);
                if (free) {
                    b.nextActionGridIndex = to;
                    b.stacks[size_t(c0.side)][size_t(c0.index)].spellDuration[kSpellBinding] = 0;
                } else {
                    action = 8;
                }
            } else if (action == 6) {  // a blow from where the first stack stands at an enemy brought next to it
                const int32_t side = int32_t(ra() % 2);
                const StackRef a{int8_t(side), 0};
                StackRef t{};
                if (onGrid(side, 0) && !(b.At(a).info.flags & kSiegeWeapon) &&  // (two-hex strikers too: thunderbirds)
                    b.At(a).type != kArrowTower) {
                    BringEnemy(ra, w, a);
                    for (int32_t d = 0; d < 6 && t.Null(); ++d) {
                        const std::optional<int32_t> h = AdjacentHex(b.At(a), b, b.At(a).position, d);
                        if (h && OnGrid(*h) && f.cellSide[size_t(*h)] == 1 - side)
                            t = StackRef{int8_t(1 - side), f.cellIndex[size_t(*h)]};
                    }
                }
                if (t.Null() || (b.At(t).info.flags & kSiegeWeapon)) {
                    action = 3;
                } else {
                    b.currentMonSide = side;
                    b.currentMonIndex = 0;
                    b.nextActionExtra = -1;  // no move
                    b.nextActionGridIndex = b.At(t).position;
                }
            } else if (action == 4 || action == 5) {  // a retreat or a surrender (the cost), no Shackles of War
                b.nextActionExtra = action == 5 ? int32_t(ra() % 5000) : -1;
                for (int k = 0; k < 2; ++k)
                    for (h3::game::HeroArtifact& a : w.heroes[k].bodyArtifacts)
                        if (a.id == 0x7d) a.id = -1;
            }
            b.nextAction = action;
            for (int32_t& t : b.turnSinceLastEnchanter) t = int32_t(ra() % 6);  // an enchanter's turn casts past 2
            // resetRound's expiring spells are taken off the queue (army::cancelSpell throws on a spell missing from
            // it): every stack's queue holds the spells with rounds left on it, as the game keeps them.
            // Only the spells that last rounds keep their rounds; Hypnotize's end rebuilds the auras (removeAura /
            // addAura) from the stand's random aura links, which the game never holds: not here either.
            static const int32_t kLasting[] = {27, 28, 29, 30, 31, 32, 33, 34, 36, 41, 42, 43, 44, 45, 46, 47, 48, 49,
                                               50, 51, 52, 53, 54, 55, 56, 58, 59, 61, 62};
            // The dead slots past the living stacks hold no creatures (combatManager::resetRound walks all 20 slots).
            for (int sd = 0; sd < 2; ++sd)
                for (int32_t i = b.stackCount[size_t(sd)]; i < kStacksPerSide; ++i)
                    if (b.stacks[size_t(sd)][size_t(i)].type != -1) b.stacks[size_t(sd)][size_t(i)].count = 0;
            for (auto& sideStacks : b.stacks)
                for (BattleStack& x : sideStacks) {
                    for (int32_t k = 0; k < 81; ++k)
                        if (std::find(std::begin(kLasting), std::end(kLasting), k) == std::end(kLasting))
                            x.spellDuration[size_t(k)] = 0;
                    x.spellQueue.clear();
                    for (int32_t k = 0; k < 81; ++k)
                        if (x.spellDuration[size_t(k)] > 0) x.spellQueue.push_back(k);
                }
            // The heroes have cast this round: getControl's doSpellAI leaves the next stack's turn alone (the computer's
            // spell choice is the AI tests'; its army copies here read the stand's random stacks).
            b.spellsCast = {1, 1};
            b.currentActiveSide = ControllingSide(b.At(StackRef{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)}));
            b.notAi = {0, 0};  // computer sides: getControl leaves the turn to main
            // The other side gone before the order (one case in eight): checkWin ends the battle first.
            actionWiped = ra() % 8 == 0 && b.currentActiveSide >= 0 && b.currentActiveSide < 2;
            if (actionWiped)
                for (BattleStack& gone : b.stacks[size_t(1 - b.currentActiveSide)])
                    if (gone.type != -1) {
                        gone.count = 0;
                        gone.info.flags |= kStackGone;
                    }
            // A human side when the battle ends (no next turn waits for the human's input).
            if ((actionWiped || action == 4 || action == 5) && ra() % 2 && b.currentActiveSide >= 0 &&
                b.currentActiveSide < 2 && b.playerIds[size_t(b.currentActiveSide)] >= 0)
                b.notAi[size_t(b.currentActiveSide)] = 1;
        }
        WriteWorld(s, w);
        uint8_t* cm = s.cm;
        for (int i = 0; i < kHexCount; ++i) {
            uint8_t* sq = cm + ca::kCmSquares + size_t(i) * ca::kSquareSize;
            for (int q = 0; q < 5; ++q) Put16(sq + 4 + 2 * q, uint16_t(b.squareRect[size_t(i)][size_t(q)]));
            sq[0x4d] = uint8_t(b.backgroundOffset[size_t(i)]);
        }
        Put32(cm + kCmLargeObstacle, uint32_t(b.largeObstacle));
        std::memcpy(cm + kCmFlagFrame, b.heroFlagFrame.data(), 8);
        Put32(cm + kCmObstacleFrame, uint32_t(b.obstacleFrame));
        std::memcpy(cm + kCmDebug, b.debugFlags.data(), 3);
        Put32(cm + kCmShowIt, 1);
        {
            std::string name;
            const int32_t code = b.background;
            if (code >= kSiegeBackground && code < kSiegeBackground + 9) name = tables.siegeNames[size_t(code - kSiegeBackground)];
            else if (code >= kMagicBackground && code < kMagicBackground + 10) name = tables.magicNames[size_t(code - kMagicBackground)];
            else if (code == kBoatBackground) name = "CmBkBoat.pcx";
            else if (code == kDeckBackground) name = "CmBkDeck.pcx";
            else if (code == kBeachBackground) name = "CmBkBch.pcx";
            else name = tables.terrainNames[size_t(code)];
            uint8_t* text = ImageNew(name.size() + 1);
            std::memcpy(text, name.c_str(), name.size() + 1);
            Put32(cm + kCmBackground, uint32_t(uintptr_t(text)));
        }
        uint8_t* preGrid = RefBitmapNegativeSide(683, 472);
        uint8_t* postGrid = RefBitmap(800, 600);
        uint8_t* mouseBg = RefBitmap(855, 52);
        // The saved screens start as ours (the original's are fresh heap memory) and so does the extent.
        for (auto [ref, mine] : {std::pair<uint8_t*, h3::ui::Bitmap16*>{preGrid, scr.preGrid.get()},
                                 {postGrid, scr.postGrid.get()}, {mouseBg, scr.mouseBackground.get()}})
            std::memcpy(reinterpret_cast<void*>(uintptr_t(U32At(ref + 0x30))), mine->Map(0, 0),
                        size_t(mine->Width()) * size_t(mine->Height()) * 2);
        std::memcpy(cm + kCmExtent + 0xc, &scr.extent, 16);
        Put32(cm + kCmPreGrid, uint32_t(uintptr_t(preGrid)));
        Put32(cm + kCmPreGrid + 4, uint32_t(uintptr_t(postGrid)));
        Put32(cm + kCmPreGrid + 8, uint32_t(uintptr_t(mouseBg)));
        ref::CallThis<void>(cg::kLoadIcons, Vp(cm));
        trace("loadIcons", it);
        trace("archers", it);
        if (f.siege >= 2) ref::CallThis<void>(cg::kInitArchers, Vp(cm));
        trace("stacks", it);
        for (int q = 0; q < 3; ++q) {
            uint8_t* t = cm + ca::kCmTowers + size_t(q) * 0x24;
            Put32(t + 0x14, uint32_t(b.towers[size_t(q)].orientation));
            Put32(t + 0x18, uint32_t(b.towers[size_t(q)].defGroup));
            Put32(t + 0x1c, uint32_t(b.towers[size_t(q)].frame));
            Put32(t + 0x20, uint32_t(b.towers[size_t(q)].armySlot));
        }
        std::memcpy(cm + 0x53e4, b.heroFrameType.data(), 8);
        std::memcpy(cm + 0x53ec, b.heroFrameIndex.data(), 8);
        for (int side = 0; side < 2; ++side)
            for (int32_t i = 0; i < b.stackCount[size_t(side)] + 2 && i < kStacksPerSide; ++i) {
                uint8_t* e = s.Stack(side, i);
                std::memset(e + 0x164, 0, 0x2c);  // the handles (an assignment releases the previous resource)
                if (b.stacks[size_t(side)][size_t(i)].type != kArrowTower)  // loadArmies leaves the towers out
                    ref::CallThis<void>(cg::kLoadResources, Vp(e));
                const BattleStack& x = b.stacks[size_t(side)][size_t(i)];
                std::vector<uint8_t> bytes(kBattleStackSize);
                StackToBytes(x, bytes.data());
                // The drawing fields and the tints (the pictures and the sounds stay the image's).
                for (uint32_t off : {0x08u, 0x20u, 0x30u, 0x31u, 0x3cu, 0x40u, 0x48u, 0x4cu, 0x50u, 0x100u, 0x104u,
                                     0x194u, 0x450u, 0x4f1u})
                    std::memcpy(e + off, bytes.data() + off, off == 0x20 || off == 0x30 || off == 0x31 || off == 0x4f1 ? 1 : 4);
                std::memcpy(e + 0x84, bytes.data() + 0x84, 4);              // the flags
                std::memcpy(e + 0x198, bytes.data() + 0x198, 4 * 81);      // the spell durations
            }
        std::vector<uint8_t> obs(b.obstacles.size() * 0x18 + 4, 0);
        trace("obstacles", it);
        uint8_t* refObs = ImageNew(obs.size());
        for (size_t q = 0; q < b.obstacles.size(); ++q) {
            const Battle::Obstacle& o = b.obstacles[q];
            uint8_t* e = refObs + q * 0x18;
            Put32(e, uint32_t(uintptr_t(RefSprite(tables.shapes[size_t(o.shape)].sprite))));
            Put32(e + 4, h3::ui::ShapeAddress(ref::ExeFor<h3::ui::CombatScreenExeData>(), o.shape));
            e[8] = o.anchor;
            e[9] = uint8_t(o.ownerSide);
            e[0xa] = o.triggered;
            Put32(e + 0xc, uint32_t(o.damage));
        }
        Put32(cm + kCmObstacles + 4, uint32_t(uintptr_t(refObs)));
        Put32(cm + kCmObstacles + 8, uint32_t(uintptr_t(refObs + b.obstacles.size() * 0x18)));
        Put32(cm + kCmObstacles + 12, uint32_t(uintptr_t(refObs + b.obstacles.size() * 0x18)));
        if (powEffect >= 0) {
            Put32(cm + kCmPow, uint32_t(uintptr_t(RefSprite(tables.spellEffects[size_t(powEffect)].sprite))));
            Put32(cm + kCmPow + 4, uint32_t(powEffect));
            Put32(cm + kCmPow + 8, uint32_t(scr.powFrameIndex));
        } else {
            Put32(cm + kCmPow, 0);
            Put32(cm + kCmPow + 4, uint32_t(-1));  // open: no effect loaded
            Put32(cm + kCmPow + 8, uint32_t(scr.powFrameIndex));  // the last effect's frame (kept between battles)
        }
        *Raw<int32_t>(cg::kGridPosted) = scr.gridPosted = 0;
        *Raw<int32_t>(cg::kProcessingAction) = scr.processingAction = 0;
        *Raw<int32_t>(cg::kWalkingYMod) = scr.walkingYMod = 0;
        *Raw<int32_t>(cg::kLastMouseGrid) = scr.lastMouseGridIndex = -1;
        scr.oldMouseHexes.clear();
        {  // the image's static vector of the last mouse hexes: emptied (its guard set: constructed)
            uint8_t* v = Raw<uint8_t>(cg::kOldHexes);
            Put32(v + 8, U32At(v + 4));
        }
        const uint32_t now = uistand::g_clock;
        st.ui.timers[0] = *Raw<uint32_t>(cg::kTimers) = now;
        ++cases;
        if (idle) {
            // The reactions, the heroes' fidget times, the players' local flags, the timers.
            for (uint8_t& v : b.heroReaction) v = uint8_t(r() % 3 == 0);
            for (uint8_t& v : b.reactionPlayed) v = uint8_t(r() % 3 == 0);
            for (uint32_t& t : b.heroFidgetTime) t = now - uint32_t(r() % 9000);
            std::memcpy(cm + 0x53dc, b.heroReaction.data(), 4);
            std::memcpy(cm + 0x53e0, b.reactionPlayed.data(), 4);
            std::memcpy(cm + 0x53fc, b.heroFidgetTime.data(), 8);
            for (int p = 0; p < 8; ++p) {
                uint8_t* pe = s.Game() + ca::kPlayers + p * ca::kPlayerSize;
                pe[0xe2] = uint8_t(r() % 2);
                pe[0xe1] = uint8_t(r() % 2);
                scr.localHumanPlayers[size_t(p)] = uint8_t(pe[0xe2] && pe[0xe1]);
            }
            for (int side = 0; side < 2; ++side)
                for (int32_t i = 0; i < kStacksPerSide; ++i)
                    Put32(s.Stack(side, i) + 0xfc, b.stacks[size_t(side)][size_t(i)].lastAnimationTime);
            st.ui.timers[0] = *Raw<uint32_t>(cg::kTimers) = now - uint32_t(r() % 300);
            st.ui.timers[8] = Raw<uint32_t>(cg::kTimers)[8] = now - uint32_t(r() % 300);
            scr.systemPalette = &st.systemPalette;
        }

        // The steps, the same on both sides.
        trace("steps", it);
        std::string what;
        if (idle) {
            ref::CallThis<void>(cg::kDrawBackground, Vp(cm));
            h3::ui::DrawBackground(scr, b);
            h3::Random rng;
            std::vector<uint32_t> before;
            for (const auto& sideStacks : b.stacks)
                for (const BattleStack& x : sideStacks) before.push_back(x.lastAnimationTime);
            // A network game in a third of the cases: safeRandom takes the clock instead of the random sequence.
            const bool remote = r() % 3 == 0;
            netCases += remote;
            scr.remoteOn = remote;
            int32_t& imageRemoteOn = *Raw<int32_t>(0x69954c);  // g_remoteOn
            const int32_t savedRemoteOn = imageRemoteOn;
            for (int step = 0; step < 24; ++step) {
                uistand::g_clock += uint32_t(r() % 160);
                Seed(rng, r());
                const uint32_t c0 = uistand::g_clock;
                imageRemoteOn = remote;
                ref::CallThis<void>(cg::kDoAnimations, Vp(cm));
                imageRemoteOn = savedRemoteOn;
                const uint32_t c1 = uistand::g_clock;
                uistand::g_clock = c0;
                const bool ok = h3::ui::DoAnimations(scr, b, rng);
                if (!ok) {
                    ++scr.refused;
                    break;
                }
                state.Check(c1 == uistand::g_clock && SameRng(rng), "clock or RNG step " + std::to_string(step) +
                                                                        " case " + std::to_string(it));
                uistand::g_clock = c1;
            }
            // The animation state.
            {
                size_t q = 0;
                for (const auto& sideStacks : b.stacks)
                    for (const BattleStack& x : sideStacks) fidgets += x.lastAnimationTime != before[q++];
            }
            std::string diff;
            for (int side = 0; side < 2; ++side)
                for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
                    const uint8_t* e = s.Stack(side, i);
                    const BattleStack& x = b.stacks[size_t(side)][size_t(i)];
                    if (int32_t(U32At(e + 0x3c)) != x.animation || int32_t(U32At(e + 0x40)) != x.animationFrame ||
                        U32At(e + 0xfc) != x.lastAnimationTime)
                        diff += " stack" + std::to_string(side * 100 + i);
                }
            if (std::memcmp(cm + 0x53e4, b.heroFrameType.data(), 8) || std::memcmp(cm + 0x53ec, b.heroFrameIndex.data(), 8) ||
                std::memcmp(cm + 0x53fc, b.heroFidgetTime.data(), 8))
                diff += " heroes";
            if (std::memcmp(cm + kCmFlagFrame, b.heroFlagFrame.data(), 8)) diff += " flags";
            if (std::memcmp(cm + 0x53dc, b.heroReaction.data(), 4) || std::memcmp(cm + 0x53e0, b.reactionPlayed.data(), 4))
                diff += " reactions";
            if (int32_t(U32At(cm + kCmObstacleFrame)) != b.obstacleFrame) diff += " obstacleFrame";
            if (std::memcmp(cm + ca::kCmRedraw, b.redraw.data(), b.redraw.size())) diff += " redraw";
            if (Raw<uint32_t>(cg::kTimers)[0] != st.ui.timers[0] || Raw<uint32_t>(cg::kTimers)[8] != st.ui.timers[8])
                diff += " timers";
            if (std::memcmp(st.refSystemPalette + 0x1c, st.systemPalette.data(), 0x200)) diff += " palette";
            if (!scr.refused) state.Check(diff.empty(), "idle:" + diff + " case " + std::to_string(it));
            what = " idle";
        }
        if (ballistic) {
            // combatManager::shootBallisticMissile: the catapult's stone (or another missile DEF) on its arc between
            // random points whose arc stays on the screen; the clock, the blits and the screen must match.
            ref::CallThis<void>(cg::kDrawBackground, Vp(cm));
            h3::ui::DrawBackground(scr, b);
            static const char* const kMissiles[] = {"SMCatx.def", "SMBalx.def", "plcbowx.def", "pelfx.def", "PLICH.def"};
            // isQuickCombat's arms in a quarter of the shots: the network game with both sides human and the players'
            // quick combat flags (+0xe4), or the option.
            int32_t& imageRemoteOn = *Raw<int32_t>(0x69954c);      // g_remoteOn
            int32_t& imageQuick = *At<int32_t>(ca::kQuickCombat);  // g_config.m_quickCombat
            const int32_t savedRemoteOn = imageRemoteOn, savedQuick = imageQuick;
            auto hideBegin = [&]() -> bool {
                if (r() % 4) return false;
                HiddenBattleInput hi;
                hi.network = 1;
                hi.notAi[0] = uint8_t(r() % 3 != 0);
                hi.notAi[1] = uint8_t(r() % 3 != 0);
                hi.quickCombat = int32_t(r() % 2);
                cm[0x54a4] = hi.notAi[0];
                cm[0x54a5] = hi.notAi[1];
                for (int q = 0; q < 2; ++q) {
                    hi.playerFlag[q] = int32_t(r() % 3 != 0);
                    Put32(s.Game() + ca::kPlayers + size_t(b.playerIds[size_t(q)]) * ca::kPlayerSize + 0xe4,
                          uint32_t(hi.playerFlag[q]));
                }
                imageRemoteOn = 1;
                imageQuick = hi.quickCombat;
                if (b.playerIds[0] == b.playerIds[1]) hi.playerFlag[0] = hi.playerFlag[1];  // the second write is read
                f.hidden = IsHiddenBattle(hi);
                return true;
            };
            auto hideEnd = [&] {
                imageRemoteOn = savedRemoteOn;
                imageQuick = savedQuick;
                cm[0x54a4] = cm[0x54a5] = 0;
                f.hidden = false;
            };
            for (int shot = 0; shot < 3; ++shot) {
                const char* name = kMissiles[r() % (sizeof kMissiles / sizeof kMissiles[0])];
                void* refMissile = RefSprite(name);
                h3::res::Def* myMissile = st.ui.GetSprite(name);
                const bool hide = hideBegin();
                const int32_t sx = int32_t(20 + r() % 300), sy = int32_t(150 + r() % 380);
                int32_t dx = int32_t(20 + r() % 760), dy = int32_t(150 + r() % 380);
                if (r() % 5 == 0) dx = int32_t(770 + r() % 30);  // the update rectangle clipped on the right
                if (r() % 5 == 0) dy = int32_t(540 + r() % 40);  // and at the combat area's bottom
                const bool fits = refMissile && myMissile &&
                                  std::abs(dx - sx) / 2 + int32_t(myMissile->height) + 4 < std::min(sx, dx) + 1000 &&
                                  std::abs(dx - sx) / 2 + int32_t(myMissile->height) + 4 < std::min(sy, dy);
                if (fits) {
                    const uint32_t c0 = uistand::g_clock;
                    ref::CallThis<void>(cg::kShootBallistic, Vp(cm), sx, sy, dx, dy, refMissile);
                    const uint32_t c1 = uistand::g_clock;
                    uistand::g_clock = c0;
                    h3::ui::ShootBallisticMissile(scr, b, sx, sy, dx, dy, *myMissile);
                    state.Check(c1 == uistand::g_clock, "ballistic clock case " + std::to_string(it));
                    ++moveOps[0];
                }
                if (hide) hideEnd();
                RefRelease(uint32_t(uintptr_t(refMissile)));
                if (myMissile) st.ui.Dispose(myMissile);
            }
            // shootMissile (the towers' arrows), shootAnimatedMissile (the enchanters' and the spells' missiles) and
            // getMissileStartingPosition, called directly: straight, vertical and short flights, the angles of a
            // creature's SMonFrameInfo, a hidden battle by isQuickCombat's every arm (the network game with both sides
            // human reads the players' quick combat flags).
            const uint8_t* monFrameInfo = reinterpret_cast<const uint8_t*>(uintptr_t(*Raw<uint32_t>(cg::kMonFrameInfo)));
            bool sameBefore = st.refScreen == st.myScreen;
            for (int shot = 0; shot < 4; ++shot) {
                const int kind = int(r() % 3);
                const int32_t type = types[r() % types.size()];
                const uint8_t* info = monFrameInfo + size_t(type) * 0x54;
                const float* angles = reinterpret_cast<const float*>(info + 0xc);
                const char* name = kMissiles[r() % (sizeof kMissiles / sizeof kMissiles[0])];
                int32_t sx = int32_t(60 + r() % 680), sy = int32_t(80 + r() % 440);
                int32_t dx = int32_t(60 + r() % 680), dy = int32_t(80 + r() % 440);
                if (r() % 6 == 0) sx = int32_t(780 + r() % 20);  // a flight along the right edge
                if (r() % 6 == 0) dy = int32_t(545 + r() % 30);  // past the combat area's bottom (556): clipped
                if (r() % 3 == 0) dx = r() % 2 ? int32_t(r() % 8) : int32_t(792 + r() % 8);  // past the sides
                if (r() % 4 == 0) dy = int32_t(r() % 8);                                     // past the top
                const int shape = int(r() % 6);
                if (shape == 0) dx = sx;                              // straight up or down
                if (shape == 1) dx = sx, dy = sy;                     // no flight
                if (shape == 2) dx = sx + int32_t(r() % 31) - 15, dy = sy + int32_t(r() % 31) - 15;  // shorter than a step
                const bool hide = hideBegin();
                void* refMissile = RefSprite(name);
                h3::res::Def* myMissile = st.ui.GetSprite(name);
                const uint32_t c0 = uistand::g_clock;
                const size_t blits0 = st.refBlits.size(), myBlits0 = st.host.blits.size();
                if (kind == 0 && refMissile && myMissile) {
                    ref::CallThis<void>(cg::kShootMissile, Vp(cm), sx, sy, dx, dy, angles, refMissile);
                    const uint32_t c1 = uistand::g_clock;
                    uistand::g_clock = c0;
                    h3::ui::ShootMissile(scr, b, sx, sy, dx, dy, angles, *myMissile);
                    state.Check(c1 == uistand::g_clock, "shootMissile clock case " + std::to_string(it));
                    ++moveOps[1];
                } else if (kind == 1) {
                    static const char* const kArrows[5] = {"c20spx0.def", "c20spx1.def", "c20spx2.def", "c20spx3.def",
                                                           "c20spx4.def"};
                    static const float kArrowAngles[5] = {0.0f, -16.0f, -34.0f, -56.0f, -83.0f};
                    static const char* const kRay[1] = {"c07spA0.def"};
                    static const float kRayAngles[1] = {0.0f};
                    const bool ray = r() % 3 == 0;
                    const int32_t n = ray ? 1 : 5;
                    ref::CallThis<void>(cg::kShootAnimated, Vp(cm), sx, sy, dx, dy, n, ray ? kRayAngles : kArrowAngles,
                                        ray ? kRay : kArrows);
                    const uint32_t c1 = uistand::g_clock;
                    uistand::g_clock = c0;
                    if (!h3::ui::ShootAnimatedMissile(scr, b, sx, sy, dx, dy, n, ray ? kRayAngles : kArrowAngles,
                                                      ray ? kRay : kArrows))
                        scr.refused = true, scr.refusedAt = __LINE__;
                    state.Check(c1 == uistand::g_clock, "shootAnimatedMissile clock case " + std::to_string(it));
                    ++moveOps[2];
                } else if (kind == 2) {
                    const int32_t facing = int32_t(r() % 2);
                    const bool none = r() % 4 == 0;
                    int32_t ro[4] = {}, mo[4] = {};
                    ref::CallFast<void>(cg::kMissileStart, type, sx, sy, facing, dx, dy, none ? nullptr : refMissile,
                                        &ro[0], &ro[1], &ro[2], &ro[3]);
                    h3::ui::MissileStart(info, sx, sy, facing, dx, dy, none ? nullptr : myMissile, &mo[0], &mo[1], &mo[2],
                                         &mo[3]);
                    state.Check(std::memcmp(ro, mo, sizeof ro) == 0,
                                "getMissileStartingPosition " + std::to_string(ro[0]) + "," + std::to_string(ro[1]) + "," +
                                    std::to_string(ro[2]) + "," + std::to_string(ro[3]) + " vs " + std::to_string(mo[0]) +
                                    "," + std::to_string(mo[1]) + "," + std::to_string(mo[2]) + "," +
                                    std::to_string(mo[3]) + " case " + std::to_string(it));
                    ++moveOps[3];
                }
                if (st.refBlits.size() - blits0 != st.host.blits.size() - myBlits0 && !scr.refused)
                    state.Check(false, "missile blits " + std::to_string(st.refBlits.size() - blits0) + "/" +
                                           std::to_string(st.host.blits.size() - myBlits0) + " kind " +
                                           std::to_string(kind) + " shape " + std::to_string(shape) + " hidden " +
                                           std::to_string(f.hidden) + " (" + std::to_string(sx) + "," +
                                           std::to_string(sy) + ")-(" + std::to_string(dx) + "," + std::to_string(dy) +
                                           ") " + name + " case " + std::to_string(it));
                // A flight shorter than one step (shootMissile under 20 pixels, shootAnimatedMissile under 16): the
                // loop does not run and the original draws its saved-pixels bitmap back without having grabbed into
                // it - fresh heap memory (ours: zeros). The rectangle is the heap's garbage: the screens are made
                // alike there again (the blits and the clock were compared).
                const int32_t ddx = dx - sx, ddy = dy - sy;
                const int32_t dist = int32_t(std::sqrt(double(ddy * ddy + ddx * ddx)));
                if ((kind == 0 && (dist + 20) / 40 == 0) || (kind == 1 && (dist + 15) / 31 == 0)) {
                    if (!f.hidden) ++garbageShots;
                    st.myScreen = st.refScreen;
                }
                if (st.refScreen != st.myScreen && !scr.refused && sameBefore) {
                    sameBefore = false;
                    state.Check(false, "missile screen kind " + std::to_string(kind) + " shape " + std::to_string(shape) +
                                           " hidden " + std::to_string(f.hidden) + " (" + std::to_string(sx) + "," +
                                           std::to_string(sy) + ")-(" + std::to_string(dx) + "," + std::to_string(dy) +
                                           ") " + name + " case " + std::to_string(it));
                }
                RefRelease(uint32_t(uintptr_t(refMissile)));
                if (myMissile) st.ui.Dispose(myMissile);
                if (hide) hideEnd();
            }
            what = " ballistic";
        }
        if (anim) {
            ref::CallThis<void>(cg::kDrawBackground, Vp(cm));
            h3::ui::DrawBackground(scr, b);
            for (int step = 0; step < 4 && !scr.refused; ++step) {
                const int op = int(r() % 4);
                // A stack on the grid.
                const int side = int(r() % 2);
                const int32_t index = int32_t(r() % uint32_t(b.stackCount[size_t(side)]));
                const StackRef sr{int8_t(side), int8_t(index)};
                if (b.At(sr).position < 0) continue;
                const h3::res::Def* icon = scr.stackSprites[size_t(side)][size_t(index)];
                if (!icon) continue;
                uistand::g_clock += uint32_t(r() % 160);
                const uint32_t c0 = uistand::g_clock;
                bool ok = true;
                trace("anim op", op * 1000 + it);
                if (tracing)
                    std::fprintf(stderr, "    stack %d/%d type %d seq %d frame %d\n", side, index, b.At(sr).type,
                                 b.At(sr).animation, b.At(sr).animationFrame);
                if (op == 0) {
                    ref::CallThis<void>(cg::kSetupAnimation, Vp(s.Stack(side, index)));
                    uistand::g_clock = c0;
                    h3::ui::SetupAnimation(scr, b, sr);
                    what += " setup";
                } else if (op == 1) {
                    const std::vector<int> seqs = Sequences(*icon);
                    const int seq = seqs[r() % seqs.size()];
                    const int32_t total = h3::ui::SpriteFrames(*icon, seq);
                    const int32_t start = int32_t(r() % uint32_t(total));
                    const int32_t n = r() % 3 == 0 ? -1 : int32_t(r() % uint32_t(total - start + 1));
                    ref::CallThis<void>(cg::kPlayAnimation, Vp(s.Stack(side, index)), seq, n, start);
                    const uint32_t c1 = uistand::g_clock;
                    uistand::g_clock = c0;
                    ok = h3::ui::PlayAnimation(scr, b, sr, seq, n, start);
                    state.Check(c1 == uistand::g_clock, "play clock case " + std::to_string(it));
                    what += " play";
                } else if (op == 2) {
                    int32_t effect;
                    do effect = int32_t(r() % 83);
                    while ((tables.spellEffects[size_t(effect)].flags & 0xf) > 3 || tables.spellEffects[size_t(effect)].sprite.empty());
                    const int32_t delay = int32_t(r() % 120);
                    const bool wince = r() % 2 != 0;
                    ref::CallThis<void>(cg::kEffectOnStack, Vp(cm), effect, Vp(s.Stack(side, index)), delay, uint32_t(wince));
                    const uint32_t c1 = uistand::g_clock;
                    uistand::g_clock = c0;
                    ok = h3::ui::SpellEffectOnStack(scr, b, effect, sr, delay, wince);
                    state.Check(c1 == uistand::g_clock, "effect clock case " + std::to_string(it));
                    what += " effect";
                } else {
                    int32_t effect;
                    do effect = int32_t(r() % 83);
                    while (((tables.spellEffects[size_t(effect)].flags & 0xf) != 0 &&
                            (tables.spellEffects[size_t(effect)].flags & 0xf) != 1 &&
                            (tables.spellEffects[size_t(effect)].flags & 0xf) != 4) ||
                           tables.spellEffects[size_t(effect)].sprite.empty());
                    {  // uitest14, a stream of its own: one hex effect in four of a placement the switch has no arm
                       // for (Firestorm 12, Disruptive Ray 13, Death Cloud 72: 0xf; the bolts 1 / 37: 2; Magic
                       // Resistance 79: 3) - drawn at the leaveLastFrame argument's (x, y) (GOG 0x496b3d).
                        static std::mt19937 oddPlace(0x496b3du);
                        static const int32_t kOdd[] = {12, 13, 72, 1, 37, 79};
                        if (oddPlace() % 4 == 0) {
                            const int32_t e = kOdd[oddPlace() % 6];
                            if (!tables.spellEffects[size_t(e)].sprite.empty()) effect = e;
                        }
                    }
                    const int32_t hex = int32_t(r() % kHexCount);
                    const int32_t delay = int32_t(r() % 120);
                    const bool leave = r() % 2 != 0;
                    ref::CallThis<void>(cg::kEffectOnHex, Vp(cm), effect, hex, delay, uint32_t(leave));
                    const uint32_t c1 = uistand::g_clock;
                    uistand::g_clock = c0;
                    ok = h3::ui::SpellEffectOnHex(scr, b, effect, hex, delay, leave);
                    state.Check(c1 == uistand::g_clock, "hex effect clock case " + std::to_string(it));
                    what += " hexEffect";
                }
                if (!ok) ++scr.refused;
            }
            std::string diff;
            for (int sd = 0; sd < 2; ++sd)
                for (int32_t i = 0; i < b.stackCount[size_t(sd)]; ++i) {
                    const uint8_t* e = s.Stack(sd, i);
                    const BattleStack& x = b.stacks[size_t(sd)][size_t(i)];
                    if (int32_t(U32At(e + 0x3c)) != x.animation || int32_t(U32At(e + 0x40)) != x.animationFrame ||
                        e[0x20] != x.fireShieldAnimation || e[0x31] != x.unk31)
                        diff += " stack" + std::to_string(sd * 100 + i);
                }
            if (int32_t(U32At(cm + kCmPow + 4)) != scr.powSpellEffect || int32_t(U32At(cm + kCmPow + 8)) != scr.powFrameIndex)
                diff += " pow " + std::to_string(int32_t(U32At(cm + kCmPow + 4))) + "/" +
                        std::to_string(int32_t(U32At(cm + kCmPow + 8))) + " vs " + std::to_string(scr.powSpellEffect) +
                        "/" + std::to_string(scr.powFrameIndex) + what;
            if (Raw<uint32_t>(cg::kTimers)[0] != st.ui.timers[0]) diff += " timer";
            if (!scr.refused) state.Check(diff.empty(), "animation:" + diff + " case " + std::to_string(it));
        }
        if (attacks) {
            // The image's army::doAttack(dir) and army::rangeAttack() and ours with the combat view: side 0's first
            // stack against side 1's (either way), a melee blow with the retaliation or the shooter's volley.
            ref::CallThis<void>(cg::kDrawBackground, Vp(cm));
            h3::ui::DrawBackground(scr, b);
            for (int side = 0; side < 2; ++side)
                for (int32_t i = 0; i < kStacksPerSide; ++i)
                    Put32(s.Stack(side, i) + 0x170, uint32_t(uintptr_t(g_walkSample)));
            const bool reverse = r() % 2 != 0 && !oor596;  // uitest22: the Rust Dragon hits the -596 stack
            const StackRef self{int8_t(reverse ? 1 : 0), 0}, target{int8_t(reverse ? 0 : 1), 0};
            const int op = (b.At(self).info.flags & 4) && r() % 2 ? 1 : 0;
            bool sprites = true;
            for (int side = 0; side < 2; ++side)
                for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i)
                    if (!scr.stackSprites[size_t(side)][size_t(i)]) {
                        sprites = false;
                    } else {  // the image's sprites of the stand: a sequence the DEF lacks is a null record there
                        // (uitest22: the -596 stack's ah03_.def has the sequences 0..9; as the blow's target it plays
                        // none past them)
                        const bool target596 = oor596 && side == 1 && i == 0;
                        for (int seqNo : {0, 2, 3, 4, 5, 7, 8, 9, 10, 11, 12, 13})
                            if ((!target596 || seqNo <= 9) &&
                                h3::ui::SpriteFrames(*scr.stackSprites[size_t(side)][size_t(i)], seqNo) <= 0)
                                sprites = false;
                    }
            const BattleStack& sa = b.At(self);
            const BattleStack& ta = b.At(target);
            std::optional<int32_t> dir;
            if (sa.position >= 0 && ta.position >= 0) dir = DirectionToStack(b, sa, sa.position, target);
            // (uitest22: the -596 stack is immobilized and a siege weapon by its row: a hacked army's target.)
            const bool ok = sprites && dir && (op == 1 || *dir >= 0) && !(sa.info.flags & 0x200040) &&
                            (oor596 || !(ta.info.flags & 0x200040)) && sa.count > 0 && ta.count > 0 &&
                            (op == 0 || scr.missileSprites[size_t(self.side)][size_t(self.index)]);
            if (ok) {
                if (op == 1) {
                    b.At(self).targetSide = target.side;
                    b.At(self).targetIndex = target.index;
                    b.At(self).info.shots = 1 + int32_t(r() % 3);
                    // From their own stream (the cases above keep theirs): animateMissile's rarer arms - a shooter
                    // flagged with the ray that is none of the ray casters the switch names (colour 0; the flag is
                    // the army record's), and a stack whose frame record has no attack frames (the shooting
                    // sequence's own frames instead).
                    std::mt19937 rx(uint32_t(it) * 2654435761u + 911u);
                    if (rx() % 5 == 0) b.At(self).info.flags |= 0x800u;
                    if (rx() % 5 == 0) {
                        std::memset(reinterpret_cast<uint8_t*>(&b.At(self).creatureAnimation[0]) + 0x40, 0, 4);
                        Put32(s.Stack(self) + 0x150, 0);
                    }
                    std::vector<uint8_t> bytes(kBattleStackSize);
                    StackToBytes(b.At(self), bytes.data());
                    std::memcpy(s.Stack(self) + 0x10, bytes.data() + 0x10, 8);
                    std::memcpy(s.Stack(self) + 0x74, bytes.data() + 0x74, 0x74);
                    // uitest18's top layout: the target's image height (army +0x16c: 267 less the wait frame's
                    // cropped top) as a creature DEF drawn from its frame's first row gives it (260; the game's
                    // creatures reach 75..125): its middle is above the screen, the Titan's shot goes up and the
                    // update area is clipped at the combat area's top (0x43f7d6).
                    if (EdgeLayout(it) == 2) {
                        b.At(target).resources[2] = 260;
                        Put32(s.Stack(target) + 0x16c, 260);
                    }
                }
                h3::ui::CombatView view(scr, b, s.db);
                view.strict = true;
                CombatSearch q;
                view.search = &q;
                std::vector<std::string> ourLog;
                view.message = [&](const std::string& text, bool, bool) { ourLog.push_back(text); };
                b.view = &view;
                const CombatContext c = s.Context(b.field, mapKind);
                const std::vector<uint8_t> snapshot = Snapshot(s);
                const uint32_t seed = r();
                g_refLog.clear();
                uistand::g_clock += uint32_t(r() % 160);
                const uint32_t c0 = uistand::g_clock;
                ref::CallCdecl<void>(ca::kSrand, seed);
                uint8_t* e = s.Stack(self);
                *At<uint8_t>(ca::kDelay) = s.savedDelay;  // GameTime::delay as it is (the stand stubs it)
                if (op == 0) {
                    s_guardTarget = cg::kDoAttack;
                    GuardedThis1(Vp(e), 0, uint32_t(*dir));
                } else {
                    s_guardTarget = cg::kRangeAttack;
                    GuardedThis0(Vp(e), 0);
                }
                *At<uint8_t>(ca::kDelay) = 0xc3;
                clobbered += s_guardBad != 0;
                const uint32_t c1 = uistand::g_clock;
                uistand::g_clock = c0;
                h3::Random rng;
                rng.Seed(seed);
                const int32_t before = b.At(target).count;
                const bool ro = op == 0 ? MeleeAttack(b, self, *dir, c, rng) : RangeAttack(b, self, c, rng);
                b.view = nullptr;
                ++moveOps[op];
                lucky += b.At(self).isLucky != 0;
                kills += b.At(target).count < before;
                oor596Blows += oor596 && b.At(target).type == -596;
                what += op == 0 ? " doAttack" : " rangeAttack";
                what += " type " + std::to_string(b.At(self).type) + " vs " + std::to_string(b.At(target).type);
                if (op == 1 && EdgeLayout(it) >= 0) ++edgeShots;
                if (op == 1 && EdgeLayout(it) >= 0 && std::getenv("H3_EDGE_TRACE"))
                    std::printf("  [edge] case %d layout %d%s pos %d/%d height %d\n", it, EdgeLayout(it), what.c_str(),
                                b.At(self).position, b.At(target).position,
                                int32_t(U32At(s.Stack(target) + 0x16c)));
                if (!ro) {
                    ++moveRefused;
                    ++scr.refused;
                    if (std::getenv("H3_EDGE_TRACE"))
                        std::printf("  [edge] case %d refused%s edge %d pos %d/%d orient %d\n", it, what.c_str(),
                                    EdgeLayout(it), b.At(self).position, b.At(target).position,
                                    b.At(self).orientation);
                } else {
                    auto screenField = [](uint32_t off) {
                        if (off >= 0x53ac && off < 0x53bc) return true;
                        if (off >= 0x5404 && off < 0x545c) return true;
                        if (off >= 0x132e8 && off < 0x132f4) return true;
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
                    std::string d = DiffWorld(s, w, snapshot, nullptr, screenField);
                    if (c1 != uistand::g_clock)
                        d += "clock " + std::to_string(c1 - c0) + "/" + std::to_string(uistand::g_clock - c0) + " ";
                    if (!SameRng(rng)) d += "rng ";
                    moved.Check(d.empty(), "attack:" + what + " case " + std::to_string(it) + ": " + d);
                    std::string first;
                    for (const std::string& t : g_refLog) first += " [" + t + "]";
                    first += " |";
                    for (const std::string& t : ourLog) first += " [" + t + "]";
                    logs.Check(ourLog == g_refLog, "log:" + what + " case " + std::to_string(it) + " " +
                                                       std::to_string(g_refLog.size()) + "/" +
                                                       std::to_string(ourLog.size()) + first);
                }
            }
        }
        if (walls) {
            // The image's army::attackWall(hex) GOG 0x445d30 and ours with the combat view: side 0's first stack (the
            // catapult, a Cyclops, a Cyclops King) bombards a wall section - the shots by the Ballistics row, each with
            // its pose and attack cycle, the stone's arc, the rock of a miss or the explosion with the wall damaged
            // on its frame 5, the target chosen again when the section falls; the shooter's Berserk cancelled.
            ref::CallThis<void>(cg::kDrawBackground, Vp(cm));
            h3::ui::DrawBackground(scr, b);
            const StackRef self{0, 0};
            BattleStack& sa = b.At(self);
            const h3::res::Def* icon = scr.stackSprites[0][0];
            bool sprites = icon && scr.missileSprites[0][0];
            if (sprites)
                for (int seqNo : {2, 14, 15, 16})
                    if (h3::ui::SpriteFrames(*icon, seqNo) <= 0) sprites = false;
            std::mt19937 rw(uint32_t(it) * 2246822519u + 13u);
            const int32_t hex = kWallTargets[size_t(rw() % 8)].targetHex;
            if (rw() % 3 == 0) sa.spellDuration[kSpellBerserk] = int32_t(1 + rw() % 3);
            std::memcpy(s.Stack(self) + 0x198 + 4 * kSpellBerserk, &sa.spellDuration[kSpellBerserk], 4);
            // The catapult reads its controller's Ballistics without a null test: hypnotized to a side without a
            // hero the original faults (an H3_FULL case).
            const int32_t controller = ControllingSide(sa);
            const bool heroOk = sa.type != 0x91 || (controller >= 0 && controller < 2 && w.hasHero[controller]);
            const bool ok = sprites && heroOk && sa.position >= 0 && !(sa.info.flags & 0x200000) && sa.count > 0 &&
                            s.db.ballistics.size() >= 4;
            if (!ok && tracing)
                std::fprintf(stderr, "    wall case %d skipped: type %d icon %d missile %d seqs %d %d %d %d pos %d flags %x\n",
                             it, sa.type, icon != nullptr, scr.missileSprites[0][0] != nullptr,
                             icon ? h3::ui::SpriteFrames(*icon, 2) : -1, icon ? h3::ui::SpriteFrames(*icon, 14) : -1,
                             icon ? h3::ui::SpriteFrames(*icon, 15) : -1, icon ? h3::ui::SpriteFrames(*icon, 16) : -1,
                             sa.position, sa.info.flags);
            if (ok) {
                // oor-recheck-combat (its own stream): the shooter's frame record as an edited CRANIM.TXT leaves it
                // (army::loadResources copies g_monFrameInfo[type], the text's row, into +0x110 unchecked): no attack
                // frames (the shooting sequence's own count instead, GOG 0x446232..0x446249), or the straight pose's
                // missile x offset that puts the launch point right above the target's impact point (dx 0: the
                // straight up / down angle, GOG 0x44609f).
                {
                    std::mt19937 rcr(uint32_t(it) * 2654435761u + 0x446232u);
                    const uint32_t pick = rcr() % 4;
                    uint8_t* info = reinterpret_cast<uint8_t*>(&sa.creatureAnimation[0]);
                    if (pick == 0) {
                        std::memset(info + 0x40, 0, 4);
                        Put32(s.Stack(self) + 0x110 + 0x40, 0);
                        ++cranimNoFrames;
                    } else if (pick == 1) {
                        for (const auto& t : kWallTargets)
                            if (t.targetHex == hex) {
                                const int32_t refX = b.squareX[size_t(sa.position)];
                                const int16_t off = int16_t(sa.orientation == 1 ? t.hitX - refX : refX - t.hitX);
                                std::memcpy(info + 4, &off, 2);
                                std::memcpy(s.Stack(self) + 0x110 + 4, &off, 2);
                                ++cranimStraight;
                                break;
                            }
                    }
                }
                h3::ui::CombatView view(scr, b, s.db);
                view.strict = true;
                CombatSearch q;
                view.search = &q;
                std::vector<std::string> ourLog;
                view.message = [&](const std::string& text, bool, bool) { ourLog.push_back(text); };
                b.view = &view;
                const std::vector<uint8_t> snapshot = Snapshot(s);
                const uint32_t seed = r();
                g_refLog.clear();
                uistand::g_clock += uint32_t(r() % 160);
                const uint32_t c0 = uistand::g_clock;
                ref::CallCdecl<void>(ca::kSrand, seed);
                *At<uint8_t>(ca::kDelay) = s.savedDelay;  // GameTime::delay as it is (the stand stubs it)
                s_guardTarget = 0x445d30;
                GuardedThis1(Vp(s.Stack(self)), 0, uint32_t(hex));
                *At<uint8_t>(ca::kDelay) = 0xc3;
                clobbered += s_guardBad != 0;
                const uint32_t c1 = uistand::g_clock;
                uistand::g_clock = c0;
                h3::Random rng;
                rng.Seed(seed);
                int32_t standing = 0;
                for (int32_t wl : b.wallLevel) standing += wl;
                const std::optional<bool> ro = AttackWall(b, self, hex, s.db.ballistics, s.constants.wallColumns, rng);
                b.view = nullptr;
                ++moveOps[sa.type == 0x91 ? 0 : 1];
                for (int32_t wl : b.wallLevel) standing -= wl;
                kills += standing;
                what += " attackWall type " + std::to_string(sa.type) + " hex " + std::to_string(hex);
                if (!ro || !*ro) {
                    ++moveRefused;
                    ++scr.refused;
                } else {
                    auto screenField = [](uint32_t off) {
                        if (off >= 0x53ac && off < 0x53bc) return true;
                        if (off >= 0x5404 && off < 0x545c) return true;
                        if (off >= 0x132e8 && off < 0x132f4) return true;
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
                    std::string d = DiffWorld(s, w, snapshot, nullptr, screenField);
                    if (c1 != uistand::g_clock)
                        d += "clock " + std::to_string(c1 - c0) + "/" + std::to_string(uistand::g_clock - c0) + " ";
                    if (!SameRng(rng)) d += "rng ";
                    moved.Check(d.empty(), "walls:" + what + " case " + std::to_string(it) + ": " + d);
                    logs.Check(ourLog == g_refLog, "log:" + what + " case " + std::to_string(it));
                }
            }
        }
        if (actions) {
            // The image's combatManager::processNextAction(msg, false) GOG 0x478d80 and ours with the combat view: the
            // acting stack's order (defend, wait, none, a first aid tent's heal) with its log line and effect, then
            // nextArmy and the next stack's turn - its regeneration, bad morale, the azure dragons' fear, the wraiths'
            // mana drain, an enchanter's spell, a faerie dragon's choice - getControl, checkChangeSelector and
            // resetMouse; a round reset when every stack is done. The battle's state, the log, the RNG, the clock, the
            // frames and the screen must match.
            ref::CallThis<void>(cg::kDrawBackground, Vp(cm));
            h3::ui::DrawBackground(scr, b);
            for (int side = 0; side < 2; ++side)
                for (int32_t i = 0; i < kStacksPerSide; ++i)
                    Put32(s.Stack(side, i) + 0x170, uint32_t(uintptr_t(g_walkSample)));
            bool sprites = true;
            for (int side = 0; side < 2; ++side)
                for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
                    const int32_t type = b.stacks[size_t(side)][size_t(i)].type;
                    if (type == kArrowTower) continue;  // drawn as the archers
                    if (!scr.stackSprites[size_t(side)][size_t(i)]) {
                        sprites = false;
                        if (std::getenv("H3_ACTION_TRACE"))
                            std::fprintf(stderr, "  [skip] case %d: no sprite for type %d\n", it,
                                         b.stacks[size_t(side)][size_t(i)].type);
                    } else {
                        for (int seqNo : {0, 2, 3, 4, 5, 7, 8, 9, 10, 11, 12, 13})
                            if (h3::ui::SpriteFrames(*scr.stackSprites[size_t(side)][size_t(i)], seqNo) <= 0 &&
                                !(type >= 0x91 && type <= 0x94 && (seqNo == 0 || (seqNo >= 7 && seqNo <= 13)))) {
                                // (the war machines never walk, turn nor strike here)
                                if (sprites && std::getenv("H3_ACTION_TRACE"))
                                    std::fprintf(stderr, "  [skip] case %d: type %d lacks sequence %d\n", it,
                                                 b.stacks[size_t(side)][size_t(i)].type, seqNo);
                                sprites = false;
                            }
                    }
                }
            {
                const h3::game::TextFileSlot& arrayText = s.db.texts.File(h3::game::TextFileId::ArrayText);
                for (int q = 0; q < 9 && arrayText.lines.size() >= 9; ++q)  // g_moatDamageMessages (the text loader's)
                    Raw<uint32_t>(cg::kMoatMessages)[q] =
                        uint32_t(uintptr_t(arrayText.lines[arrayText.lines.size() - 9 + size_t(q)]));
            }
            const StackRef cur{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)};
            const BattleStack& ca0 = b.At(cur);
            const int32_t curType = ca0.type;
            const bool ok = sprites && b.nextAction != 0 && ca0.position >= 0 && ca0.count > 0 &&
                            !(ca0.info.flags & kStackGone);
            if (!ok) {
                ++actionSkipped;
            } else {
                for (int p = 0; p < 8; ++p) s.Game()[ca::kPlayers + size_t(p) * ca::kPlayerSize + 0x3e] = 0;  // no towns
                if (b.playerIds[0] == b.playerIds[1]) b.notAi[0] = b.notAi[1] = uint8_t(b.notAi[0] | b.notAi[1]);
                for (int k = 0; k < 2; ++k)
                    if (b.playerIds[size_t(k)] >= 0)
                        s.Game()[ca::kPlayers + size_t(b.playerIds[size_t(k)]) * ca::kPlayerSize + 0xe2] = b.notAi[size_t(k)];
                cm[0x54a4] = b.notAi[0];  // (SerializeBattle wrote them before the flags were final)
                cm[0x54a5] = b.notAi[1];
                std::array<int32_t, 8> gold{};
                for (int p = 0; p < 8; ++p)
                    gold[size_t(p)] = int32_t(U32At(s.Game() + ca::kPlayers + size_t(p) * ca::kPlayerSize + 0xb4));
                for (int k = 0; k < 2; ++k) Put32(cm + 0x54c4 + 4 * k, 0);  // no army groups
                uint8_t* refWindow = ImageNew(0x8c);
                ref::CallThis<void*>(0x4721d0, Vp(refWindow), 0u);
                Put32(cm + 0x132fc, uint32_t(uintptr_t(refWindow)));
                CombatContext c = s.Context(b.field, mapKind);
                constexpr uint32_t kNow = 0x5eed0000;
                c.now = kNow;
                h3::ui::CombatView view(scr, b, s.db);
                view.strict = true;
                CombatSearch q;
                view.search = &q;
                view.path = &pk;
                view.context = &c;
                std::vector<std::string> ourLog;
                view.message = [&](const std::string& text, bool, bool) { ourLog.push_back(text); };
                std::vector<std::string> ourBoxes;
                view.noticeDialog = [&](const std::string& text) { ourBoxes.push_back(text); };
                st.refHelp.clear();
                // Ours: the window processNextAction's visible start clears (the log's passing lines, the info panels).
                h3::ui::CombatWindowWorld windowWorld;
                windowWorld.texts = &s.db.texts;
                windowWorld.panelPlayer = b.playerIds[size_t(b.currentActiveSide & 1)];
                windowWorld.localPlayer = *Raw<int32_t>(0x699554);
                windowWorld.bothHuman = false;
                auto myWindow = std::make_unique<h3::ui::CombatWindow>(st.ui, windowWorld, false);
                view.actionStart = [&myWindow](bool) {
                    myWindow->ClearCombatMessages();
                    for (auto& p : myWindow->heroPanels)
                        if (p) p->UnShow();
                    for (auto& p : myWindow->creaturePanels)
                        if (p) p->UnShow();
                };
                view.mouseReset = [&](bool humanSide) {  // resetMouse's drawing half (h3_game's)
                    if (humanSide) {
                        myWindow->ClearCombatMessages();
                        st.input->ForceMouseMove();
                    }
                };
                // getControl's buttons for the acting side (no local human: the computer's bar).
                TownBuildings defending;
                defending.type = b.field.townType;
                std::memcpy(defending.built, &b.field.townBuilt, 8);
                std::memcpy(defending.built2, w.town.data() + 0x158, 8);
                view.controlButtons = [&] {
                    h3::ui::CombatControlButtons(*myWindow, b, false, b.field.hasTown ? &defending : nullptr, s.masks,
                                                 s.tables);
                };
                b.view = &view;
                LuckMoraleWorld lw;
                lw.masks = &s.masks;
                lw.mapKind = mapKind;
                RetreatWorld rw;
                rw.difficulty = s.Game()[0x1f6d8];
                LoopInputs in;
                in.heroes = {w.hasHero[0] ? &w.heroes[0] : nullptr, w.hasHero[1] ? &w.heroes[1] : nullptr};
                in.search = &q;
                in.retreat = &rw;
                in.path = &pk;
                in.ballistics = &s.db.ballistics;
                in.luckWorld = &lw;
                in.gold = &gold;
                for (int k = 0; k < 2; ++k)  // the Eagle Eye sets (std::set<SpellID>, the constructor's)
                    ref::CallThis<void*>(ref::Addr{0x462470, 0x462a20}, Vp(cm + 0x545c + 0x10 * k));
                const int32_t action = b.nextAction;
                const std::vector<uint8_t> snapshot = Snapshot(s);
                const uint32_t seed = r();
                g_refLog.clear();
                uistand::g_clock += uint32_t(r() % 160);
                const uint32_t c0 = uistand::g_clock;
                ref::CallCdecl<void>(ca::kSrand, seed);
                *At<uint8_t>(ca::kDelay) = s.savedDelay;  // GameTime::delay as it is (the stand stubs it)
                uint8_t msg[0x20] = {};
                for (int sd = 0; sd < 2; ++sd)  // the free slots' handles (addArmy's loadResources releases them)
                    for (int32_t i = b.stackCount[size_t(sd)] + 2; i < kStacksPerSide; ++i)
                        std::memset(s.Stack(sd, i) + 0x164, 0, 0x2c);
                trace("processNextAction", action);
                if (std::getenv("H3_ACTION_TRACE")) {  // debugging: the case before the image's call
                    std::fprintf(stderr, "  [action] case %d order %d stack %d/%d type %d hex %d wiped %d\n", it, action,
                                 cur.side, cur.index, curType, b.nextActionGridIndex, int(actionWiped));
                    for (int sd = 0; sd < 2; ++sd)
                        for (int32_t i = 0; i < b.stackCount[size_t(sd)] + 2 && i < kStacksPerSide; ++i) {
                            const BattleStack& x = b.stacks[size_t(sd)][size_t(i)];
                            std::fprintf(stderr, "    %d/%d type %d count %d pos %d seq %d frame %d flags %08x icon %d\n", sd, i,
                                         x.type, x.count, x.position, x.animation, x.animationFrame, x.info.flags,
                                         scr.stackSprites[size_t(sd)][size_t(i)] != nullptr);
                        }
                    std::fflush(stderr);
                }
                // The image's throws and faults are caught (a state the game never holds: the original would end
                // there): ours must refuse such a case.
                int32_t refResult = 0;
                uint32_t refFault = 0;
                throwcatch::g_throwFrom = 0;
                {
                    throwcatch::ThrowCatcher catcher;
                    refFault = throwcatch::CallGuarded(
                        [&] { refResult = ref::CallThis<int32_t>(0x478d80u, Vp(cm), Vp(msg), 0u); });
                }
                const bool refThrew = throwcatch::g_throwFrom != 0;
                if (refThrew || refFault) *Raw<int32_t>(cg::kProcessingAction) = 0;  // left set by the dropped frames
                if ((refThrew || refFault) && std::getenv("H3_ACTION_TRACE"))
                    std::fprintf(stderr, "  [image] case %d threw at %08x / fault %08x at %08x\n", it,
                                 throwcatch::g_throwFrom, refFault, throwcatch::g_faultAt);
                *At<uint8_t>(ca::kDelay) = 0xc3;
                const uint32_t c1 = uistand::g_clock;
                uistand::g_clock = c0;
                h3::Random rng;
                rng.Seed(seed);
                LoopTrace tr;
                trace("ours", action);
                const std::optional<LoopStep> ro = ProcessNextAction(b, false, in, c, rng, &tr);
                b.view = nullptr;
                for (int sd = 0; sd < 2; ++sd)
                    for (int i = 0; i < kStacksPerSide; ++i) {
                        BattleStack& o = b.stacks[size_t(sd)][size_t(i)];
                        if (o.lastAnimationTime == kNow) o.lastAnimationTime = U32At(s.Stack(sd, i) + 0xfc);
                    }
                ++actionOps[size_t(action)];
                actionWipes += actionWiped;
                if (b.currentMonSide >= 0 && b.currentMonSide < 2 && b.currentMonIndex >= 0 &&
                    b.currentMonIndex < kStacksPerSide) {
                    const int32_t nt = b.stacks[size_t(b.currentMonSide)][size_t(b.currentMonIndex)].type;
                    turnTypes[0] += nt == 0x3d;
                    turnTypes[1] += nt == 0x84;
                    turnTypes[2] += nt == 0x88;
                }
                turnTypes[3] += action == 11;
                what += " processNextAction " + std::to_string(action) + " stack " + std::to_string(cur.side) + "/" +
                        std::to_string(cur.index) + " type " + std::to_string(curType);
                if (refThrew || refFault) {
                    ++actionImageEnded;
                    moved.Check(!ro, "action:" + what + " case " + std::to_string(it) +
                                         ": the image threw or faulted, ours did not refuse");
                    ++scr.refused;  // the screens are not compared
                    scr.refusedAt = __LINE__;
                } else if (!ro) {
                    ++actionRefused;
                    ++scr.refused;
                    scr.refusedAt = __LINE__;
                } else {
                    actionEnds += *ro == LoopStep::Over;
                    if (*ro == LoopStep::Over) {
                        // checkWin's head before doVictory (the image's returns at once here): FinishBattle's first
                        // lines - the battle over, the winner by isWinner of both sides.
                        const int32_t side = b.currentActiveSide;
                        b.battleOver = 1;
                        b.winner = -1;
                        const std::optional<bool> mine = IsWinner(b, side), theirs = IsWinner(b, 1 - side);
                        if (mine && *mine) b.winner = side;
                        if (theirs && *theirs) b.winner = b.winner == -1 ? 1 - side : -1;
                    }
                    auto screenField = [](uint32_t off) {
                        if (off >= 0x53ac && off < 0x53bc) return true;
                        if (off >= 0x5404 && off < 0x545c) return true;
                        if (off >= 0x132e8 && off < 0x132f4) return true;
                        if (off >= 0x132fc && off < 0x13300) return true;  // the window
                        if (off >= 0x13d2c && off < 0x13d48) return true;
                        if (off >= 0x13d54 && off < 0x13d58) return true;
                        if (off >= 0x13d58 && off < 0x13d68) return true;  // the obstacles' vector
                        if (off >= 0x13df8 && off < 0x13f60) return true;
                        if (off >= 0x13ff4 && off < 0x13ffc) return true;
                        if (off >= 0x545c && off < 0x547c) return true;  // the Eagle Eye sets
                        if (off >= 0x13d78 && off < 0x13de4) {
                            const uint32_t in2 = (off - 0x13d78) % 0x24;
                            if (in2 >= 4 && in2 < 0xc) return true;
                        }
                        if (off >= kStacksOffset && off < kStacksOffset + 2 * kStacksPerSide * kBattleStackSize) {
                            const uint32_t in2 = (off - kStacksOffset) % kBattleStackSize;
                            if (in2 >= 0x164 && in2 < 0x190) return true;
                        }
                        return false;
                    };
                    auto shades = [&scr](uint8_t* e) { std::memcpy(e + 0x4c, scr.lastDrawGridShade.data(), kHexCount); };
                    std::string d = DiffWorld(s, w, snapshot, shades, screenField);
                    const int32_t expected = *ro == LoopStep::Over ? (tr.action == 0 ? 1 : 2) : 1;
                    if (refResult != expected) d += "result " + std::to_string(refResult) + "/" + std::to_string(expected) + " ";
                    if (c1 != uistand::g_clock)
                        d += "clock " + std::to_string(c1 - c0) + "/" + std::to_string(uistand::g_clock - c0) + " ";
                    if (!SameRng(rng)) d += "rng ";
                    if (ourBoxes != st.refHelp) d += "boxes ";
                    for (int p = 0; p < 8; ++p)
                        if (int32_t(U32At(s.Game() + ca::kPlayers + size_t(p) * ca::kPlayerSize + 0xb4)) != gold[size_t(p)])
                            d += "gold" + std::to_string(p) + " ";
                    moved.Check(d.empty(), "action:" + what + " case " + std::to_string(it) + ": " + d);
                    std::string first;
                    for (const std::string& tx : g_refLog) first += " [" + tx + "]";
                    first += " |";
                    for (const std::string& tx : ourLog) first += " [" + tx + "]";
                    logs.Check(ourLog == g_refLog, "log:" + what + " case " + std::to_string(it) + " " +
                                                       std::to_string(g_refLog.size()) + "/" +
                                                       std::to_string(ourLog.size()) + first);
                }
                myWindow.reset();
                Put32(cm + 0x132fc, 0);
                ref::CallThis<void>(0x472900, Vp(refWindow));
                ref::CallCdecl<void>(ca::kFree, Vp(refWindow));
            }
        }
        if (spells) {
            // The image's combatManager::castSpell and ours with the combat view: a hero's spell (or an artifact's, a
            // creature's) on a stack, a hex or the whole field - the hero's cast frames, the missiles, the effects,
            // the mass frames, the tints, the messages, the resistance, the familiars' channel.
            ref::CallThis<void>(cg::kDrawBackground, Vp(cm));
            h3::ui::DrawBackground(scr, b);
            for (int side = 0; side < 2; ++side)
                for (int32_t i = 0; i < kStacksPerSide; ++i)
                    Put32(s.Stack(side, i) + 0x170, uint32_t(uintptr_t(g_walkSample)));
            bool sprites = true;
            for (int side = 0; side < 2; ++side)
                for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i)
                    if (!scr.stackSprites[size_t(side)][size_t(i)]) {
                        sprites = false;
                    } else {
                        for (int seqNo : {0, 2, 3, 4, 5, 7, 8, 9, 10, 11, 12, 13})
                            if (h3::ui::SpriteFrames(*scr.stackSprites[size_t(side)][size_t(i)], seqNo) <= 0) sprites = false;
                    }
            const int32_t side = b.currentActiveSide;
            const bool heroSprite = w.hasHero[side] && scr.heroSprites[size_t(side)] && scr.heroSprites[1] &&
                                    h3::ui::SpriteFrames(*scr.heroSprites[size_t(side)], 4) > 0;
            if (sprites) {
                const int32_t spell = spellPick;
                const Caster caster = w.hasHero[side] ? spellCaster : Caster::Creature;
                StackRef t = PickStack(r, b);
                if (spell == 0x26 || spell == 0x28) {  // the resurrection's target: the caster's side
                    t = StackRef{};
                    for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
                        const BattleStack& x = b.stacks[size_t(side)][size_t(i)];
                        if (x.position >= 0 && x.count > 0 && !(x.info.flags & kStackGone) && (t.Null() || r() % 2))
                            t = StackRef{int8_t(side), int8_t(i)};
                    }
                }
                // A stack under the target (the single-target spells read it without a null test).
                const int32_t hex = t.Null() ? -1 : b.At(t).position;
                int32_t hex2 = -1;
                if (spell == 0x3f) {  // Teleport's destination: a free cell
                    for (int tries = 0; tries < 40; ++tries) {
                        const int32_t p = int32_t(r() % kHexCount);
                        if (p % 17 == 0 || p % 17 == 16 || f.cellSide[size_t(p)] >= 0 || (f.obstacleBits[size_t(p)] & 3))
                            continue;
                        hex2 = p;
                        break;
                    }
                } else if (spell == 0x28) {  // Sacrifice's victim: another stack
                    const StackRef v = PickStack(r, b);
                    hex2 = v.Null() || v == t ? -1 : b.At(v).position;
                }
                // (A Magic Mirror's redirection is not drawn here: a mass cast with a second hex shows the mirror's
                // effect over no stack - the original's null read - and the probe below runs hidden.)
                int32_t castHex = hex;
                if (spell == 0x40) castHex = b.obstacles.empty() ? -1 : b.obstacles[r() % b.obstacles.size()].anchor;
                if ((spell == 0x26 || spell == 0x28) && !t.Null()) {  // a living target below its count
                    BattleStack& x = b.At(t);
                    x.startCount = x.count + 1 + int32_t(r() % 40);
                    Put32(s.Stack(t) + 0x60, uint32_t(x.startCount));
                    for (int32_t& p : b.spellPower) p += int32_t(r() % 40);
                    for (int k = 0; k < 2; ++k) Put32(cm + 0x53d4 + 4 * k, uint32_t(b.spellPower[size_t(k)]));
                }
                // cov23 (a stream of its own): now and then the resurrection's or the sacrifice's target is of a type past
                // the table (a hacked map's stack) whose record the original reads from the exe's data after it
                // (151..181): the cast's lines name it with getName's "" (castSpell 0x5a1f15 / 0x5a200b). Its sprites
                // stay the loaded ones (the image's stack keeps its pointers).
                if ((spell == 0x26 || spell == 0x28) && !t.Null() &&
                    std::mt19937(uint32_t(it) * 2654435761u + 0x5a1f15u)() % 4 == 0) {
                    BattleStack& x = b.At(t);
                    x.type = int32_t(151 + std::mt19937(uint32_t(it) + 0x5a200bu)() % 31);
                    Put32(s.Stack(t) + 0x34, uint32_t(x.type));
                    ++spellPastTable;
                }
                const int32_t level = int32_t(r() % 4), power = int32_t(r() % 10);
                bool ok = (caster == Caster::Creature || heroSprite) && castHex >= 0 && (spell != 0x28 || hex2 >= 0);
                // The summons' and the mass damage spells' messages name the side's hero (no hero: a null read).
                if ((spell >= 0x42 && spell <= 0x45) || spell == 0x18 || spell == 0x19) ok = ok && w.hasHero[side];
                // Berserk past expert (a hacked school level) reads g_berserkRadius past its table: a radius in the
                // millions, which the original walks cell by cell (it hangs the stand).
                if (spell == 0x3b && caster != Caster::Creature && w.hasHero[side])
                    for (int sk : {14, 15, 16, 17})
                        if (w.heroes[side].secSkill[sk] < 0 || w.heroes[side].secSkill[sk] > 3) ok = false;
                // A hero's cast the side cannot make (no spellbook: the case above) ends in castSpell's OK box before
                // any target is read: no probe (the hidden port has no host for the box).
                const bool incantation = ok && caster == Caster::Hero &&
                                         !CanCastSpells(b, side, true, s.Context(b.field, mapKind));
                if (ok && !incantation) {
                    // The cases the hidden battle's port refuses are the original's null reads (a missing target, a
                    // creature's resurrection without a hero, ...): the image would fault. A hidden probe on a copy.
                    World probe = w;
                    probe.b.view = nullptr;
                    probe.b.field.hidden = true;
                    CombatContext pc = s.Context(probe.b.field, mapKind);
                    h3::Random prng;
                    prng.Seed(1);
                    const std::optional<StackRef> pre =
                        spell == 0x40 ? std::optional<StackRef>(StackRef{0, 0})
                                      : FindSpellTarget(b, spell, side, castHex, true, int32_t(caster), pc);
                    ok = pre && !pre->Null() &&
                         CastSpell(probe.b, spell, castHex, caster, hex2, level, power,
                                   {probe.hasHero[0] ? &probe.heroes[0] : nullptr,
                                    probe.hasHero[1] ? &probe.heroes[1] : nullptr},
                                   pc, prng)
                             .has_value();
                }
                // The combat windows (the image's at +0x132fc, its log trapped; ours behind the view's hooks): castSpell
                // dims a human hero's spell button.
                uint8_t* refWindow = nullptr;
                std::unique_ptr<h3::ui::CombatWindow> myWindow;
                h3::ui::CombatWindowWorld windowWorld;
                if (ok) {
                    for (int k = 0; k < 2; ++k)
                        s.Game()[ca::kPlayers + size_t(b.playerIds[size_t(k)]) * ca::kPlayerSize + 0xe2] = b.notAi[size_t(k)];
                    refWindow = ImageNew(0x8c);
                    ref::CallThis<void*>(0x4721d0, Vp(refWindow), 0u);
                    Put32(cm + 0x132fc, uint32_t(uintptr_t(refWindow)));
                    windowWorld.texts = &s.db.texts;
                    windowWorld.panelPlayer = b.playerIds[size_t(side)];
                    windowWorld.localPlayer = *Raw<int32_t>(0x699554);
                    windowWorld.bothHuman = b.notAi[0] && b.notAi[1];
                    myWindow = std::make_unique<h3::ui::CombatWindow>(st.ui, windowWorld, false);
                }
                if (ok) {
                    CombatContext c = s.Context(b.field, mapKind);
                    constexpr uint32_t kNow = 0x5eed0000;
                    c.now = kNow;
                    h3::ui::CombatView view(scr, b, s.db);
                    view.strict = true;
                    CombatSearch q;
                    view.search = &q;
                    view.path = &pk;  // checkChangeSelector's updateGrid
                    view.context = &c;
                    std::vector<std::string> ourLog;
                    view.message = [&](const std::string& text, bool, bool) { ourLog.push_back(text); };
                    std::vector<std::string> ourBoxes;  // normalDialog (the image's: st.refHelp)
                    view.noticeDialog = [&](const std::string& text) { ourBoxes.push_back(text); };
                    st.refHelp.clear();
                    view.spellButtonDimmed = [&] { myWindow->WidgetSetStatus(h3::ui::kCombatSpell, 0x4008); };
                    b.view = &view;
                    const std::vector<uint8_t> snapshot = Snapshot(s);
                    const uint32_t seed = r();
                    g_refLog.clear();
                    uistand::g_clock += uint32_t(r() % 160);
                    const uint32_t c0 = uistand::g_clock;
                    ref::CallCdecl<void>(ca::kSrand, seed);
                    for (int sd = 0; sd < 2; ++sd)  // the free slots' handles (addArmy's loadResources releases them)
                        for (int32_t i = b.stackCount[size_t(sd)] + 2; i < kStacksPerSide; ++i)
                            std::memset(s.Stack(sd, i) + 0x164, 0, 0x2c);
                    trace("castSpell", spell);
                    s_guardTarget = uint32_t(ca::kCastSpell);
                    for (int k = 0; k < 2; ++k)  // the Eagle Eye sets (std::set<SpellID>, the constructor's)
                        ref::CallThis<void*>(ref::Addr{0x462470, 0x462a20}, Vp(cm + 0x545c + 0x10 * k));
                    std::vector<uint32_t> refReads;
                    if (std::getenv("H3_CLOCK_TRACE")) uistand::g_clockCallers = &refReads;
                    // GameTime::delay as it is for Chain Lightning's pauses (the stand stubs it; with it live a Berserk
                    // case waits on a deadline the stand's clock never reaches: not diagnosed).
                    if (spell == 0x13) *At<uint8_t>(ca::kDelay) = s.savedDelay;
                    uistand::g_clockReads = 0;
                    uistand::g_clockReadLimit = std::getenv("H3_CLOCK_LIMIT") ? 2000000 : 0;
                    HANDLE watch = nullptr;
                    if (std::getenv("H3_HANG_WATCH")) {
                        DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &g_hangThread, 0,
                                        FALSE, DUPLICATE_SAME_ACCESS);
                        g_hangDone = 0;
                        watch = CreateThread(nullptr, 0, HangWatch, nullptr, 0, nullptr);
                    }
                    GuardedCast(Vp(cm), 0, spell, castHex, int32_t(caster), hex2, level, power);
                    if (watch) {
                        g_hangDone = 1;
                        WaitForSingleObject(watch, INFINITE);
                        CloseHandle(watch);
                        CloseHandle(g_hangThread);
                    }
                    uistand::g_clockReadLimit = 0;
                    *At<uint8_t>(ca::kDelay) = 0xc3;
                    uistand::g_clockCallers = nullptr;
                    if (!refReads.empty()) {
                        std::map<uint32_t, int> hist;
                        for (uint32_t a : refReads) ++hist[a];
                        std::fprintf(stderr, "  [clock] spell %d: %d reads:", spell, int(refReads.size()));
                        for (const auto& [a, n] : hist) std::fprintf(stderr, " %08x:%d", a, n);
                        std::fprintf(stderr, "\n  [clock] runs:");
                        for (size_t q = 0; q < refReads.size();) {
                            size_t e = q;
                            while (e < refReads.size() && refReads[e] == refReads[q]) ++e;
                            std::fprintf(stderr, " %x*%d", refReads[q] & 0xffff, int(e - q));
                            q = e;
                        }
                        std::fprintf(stderr, "\n");
                    }
                    clobbered += s_guardBad != 0;
                    const uint32_t c1 = uistand::g_clock;
                    uistand::g_clock = c0;
                    h3::Random rng;
                    rng.Seed(seed);
                    trace("ours", spell);
                    std::vector<uint32_t> ourReads;
                    if (std::getenv("H3_CLOCK_TRACE")) uistand::g_clockCallers = &ourReads;
                    const std::optional<bool> ro =
                        CastSpell(b, spell, castHex, caster, hex2, level, power,
                                  {w.hasHero[0] ? &w.heroes[0] : nullptr, w.hasHero[1] ? &w.heroes[1] : nullptr}, c, rng);
                    uistand::g_clockCallers = nullptr;
                    if (!refReads.empty()) std::fprintf(stderr, "  [clock] ours: %d reads\n", int(ourReads.size()));
                    b.view = nullptr;
                    for (int sd = 0; sd < 2; ++sd)
                        for (int i = 0; i < kStacksPerSide; ++i) {
                            BattleStack& o = b.stacks[size_t(sd)][size_t(i)];
                            if (o.lastAnimationTime == kNow) o.lastAnimationTime = U32At(s.Stack(sd, i) + 0xfc);
                        }
                    ++spellOps[size_t(spell)];
                    {  // the Magic Channel's cases: a hero's cast with Familiars against it (castSpell's tail)
                        bool familiar = false;
                        int32_t familiars = 0;
                        for (int sd = 0; sd < 2; ++sd)
                            for (int32_t i = 0; i < b.stackCount[size_t(sd)]; ++i)
                                if (b.stacks[size_t(sd)][size_t(i)].type == 0x2b && sd != side) {
                                    familiar = true;
                                    familiars += b.stacks[size_t(sd)][size_t(i)].count;
                                }
                        familiarSides += familiar;
                        singleFamiliar += familiars == 1 && caster == Caster::Hero && w.hasHero[1 - side];
                        channels += familiar && caster == Caster::Hero && w.hasHero[1 - side];
                    }
                    what += " castSpell " + std::to_string(spell) + " caster " + std::to_string(int(caster)) + " hex " +
                            std::to_string(castHex) + "/" + std::to_string(hex2) + " level " + std::to_string(level);
                    if (!ro) {
                        ++moveRefused;
                        ++scr.refused;
                        ++spellRefused[size_t(spell)];
                    } else {
                        auto screenField = [](uint32_t off) {
                            if (off >= 0x53ac && off < 0x53bc) return true;
                            if (off >= 0x5404 && off < 0x545c) return true;
                            if (off >= 0x132e8 && off < 0x132f4) return true;
                            if (off >= 0x13d2c && off < 0x13d48) return true;
                            if (off >= 0x13d54 && off < 0x13d58) return true;
                            if (off >= 0x13d58 && off < 0x13d68) return true;  // the obstacles' vector (compared apart)
                            if (off >= 0x13df8 && off < 0x13f60) return true;
                            if (off >= 0x13ff4 && off < 0x13ffc) return true;
                            if (off >= 0x545c && off < 0x547c) return true;  // the Eagle Eye sets (compared apart)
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
                        // The grid's last drawn shades (the screen's: compared at the end of the case too).
                        auto shades = [&scr](uint8_t* e) { std::memcpy(e + 0x4c, scr.lastDrawGridShade.data(), kHexCount); };
                        std::string d = DiffWorld(s, w, snapshot, shades, [&](uint32_t off) {
                            return screenField(off) || (off >= 0x132fc && off < 0x13300);  // the window
                        });
                        {  // the spell button's status (widget +0x16)
                            const uint8_t* rb = static_cast<const uint8_t*>(ref::CallThis<void*>(0x5feff0, Vp(refWindow), 0x7d8));
                            const h3::ui::Widget* mb = myWindow->GetWidget(h3::ui::kCombatSpell);
                            if (rb && mb && int16_t(rb[0x16] | (rb[0x17] << 8)) != mb->status)
                                d += "spell button " + std::to_string(int16_t(rb[0x16] | (rb[0x17] << 8))) + "/" +
                                     std::to_string(mb->status) + " ";
                            if ((rb != nullptr) != (mb != nullptr)) d += "spell button presence ";
                        }
                        if (c1 != uistand::g_clock)
                            d += "clock " + std::to_string(c1 - c0) + "/" + std::to_string(uistand::g_clock - c0) + " ";
                        if (!SameRng(rng)) d += "rng ";
                        if (incantation && (ourBoxes != st.refHelp || ourBoxes.empty()))
                            d += "boxes " + std::to_string(st.refHelp.size()) + "/" + std::to_string(ourBoxes.size()) +
                                 (st.refHelp.empty() ? "" : " [" + st.refHelp[0] + "]") +
                                 (ourBoxes.empty() ? "" : " [" + ourBoxes[0] + "]") + " ";
                        incantations += incantation;
                        moved.Check(d.empty(), "spell:" + what + " case " + std::to_string(it) + ": " + d);
                        std::string first;
                        for (const std::string& tx : g_refLog) first += " [" + tx + "]";
                        first += " |";
                        for (const std::string& tx : ourLog) first += " [" + tx + "]";
                        logs.Check(ourLog == g_refLog, "log:" + what + " case " + std::to_string(it) + " " +
                                                           std::to_string(g_refLog.size()) + "/" +
                                                           std::to_string(ourLog.size()) + first);
                    }
                }
                if (refWindow) {  // the windows go
                    myWindow.reset();
                    Put32(cm + 0x132fc, 0);
                    ref::CallThis<void>(0x472900, Vp(refWindow));
                    ref::CallCdecl<void>(ca::kFree, Vp(refWindow));
                }
            }
        }
        if (moves) {
            // The image's army::walkTo / simpleMove / flyTo / teleportTo (ENG addresses, GOG through the map) and ours
            // with the combat view, on a stack of the grid: the state, the log, the RNG, the clock, the frames.
            ref::CallThis<void>(cg::kDrawBackground, Vp(cm));
            h3::ui::DrawBackground(scr, b);
            for (int side = 0; side < 2; ++side)  // a walk sample (army::fly stops it without a null test)
                for (int32_t i = 0; i < kStacksPerSide; ++i)
                    Put32(s.Stack(side, i) + 0x170, uint32_t(uintptr_t(g_walkSample)));
            const int op = int(r() % 4);
            const StackRef self = PickStack(r, b);
            int32_t hex = int32_t(r() % kHexCount);
            if (!self.Null() && r() % 3 == 0) {
                const int32_t p = b.At(self).position;
                hex = std::max(0, std::min(kHexCount - 1, p + int32_t(r() % 7) - 3 + (r() % 3 == 0 ? kHexColumns : 0)));
            }
            if (!self.Null() && r() % 2 == 0) {  // onto a trap (or the moat in a siege) and the cells around it
                std::vector<int32_t> trapCells;
                for (int32_t p = 0; p < kHexCount; ++p)
                    if (f.obstacleBits[size_t(p)] & 0x1c) trapCells.push_back(p);
                if (!trapCells.empty() && r() % 3) hex = trapCells[r() % trapCells.size()];
                else if (f.hasMoat) hex = int32_t(r() % 11) * kHexColumns + 7 + int32_t(r() % 3);
                else if (!trapCells.empty()) hex = trapCells[r() % trapCells.size()];
            }
            const h3::game::TextFileSlot& arrayText = s.db.texts.File(h3::game::TextFileId::ArrayText);
            for (int q = 0; q < 9 && arrayText.lines.size() >= 9; ++q)  // g_moatDamageMessages (the text loader's)
                Raw<uint32_t>(cg::kMoatMessages)[q] =
                    uint32_t(uintptr_t(arrayText.lines[arrayText.lines.size() - 9 + size_t(q)]));
            const bool turnBack = r() % 2 != 0;
            bool sprites = true;  // powEffect reads every stack's sprite without a null test
            for (int side = 0; side < 2; ++side)
                for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i)
                    if (!scr.stackSprites[size_t(side)][size_t(i)]) {
                        sprites = false;
                    } else {  // the image's sprites of the stand: a sequence the DEF lacks is a null record there
                        for (int seqNo : {0, 2, 3, 4, 5, 7, 8, 9, 10, 11, 12, 13})
                            if (h3::ui::SpriteFrames(*scr.stackSprites[size_t(side)][size_t(i)], seqNo) <= 0) sprites = false;
                    }
            // (Siege weapons never move: isComputerAction reads a catapult's or tent's missing hero.)
            if (!self.Null() && b.At(self).position >= 0 && !(b.At(self).info.flags & 0x200040) && b.At(self).count > 0 &&
                sprites) {
                h3::ui::CombatView view(scr, b, s.db);
                view.strict = true;
                CombatSearch q;
                view.search = &q;
                std::vector<std::string> ourLog;
                view.message = [&](const std::string& text, bool, bool) { ourLog.push_back(text); };
                b.view = &view;
                const CombatContext c = s.Context(b.field, mapKind);
                const std::vector<uint8_t> snapshot = Snapshot(s);
                const World w0 = w;
                const uint32_t seed = r();
                g_refLog.clear();
                g_refRandomCalls = 0;
                const int32_t siegeBefore = f.siegeKind;
                uistand::g_clock += uint32_t(r() % 160);
                const uint32_t c0 = uistand::g_clock;
                ref::CallCdecl<void>(ca::kSrand, seed);
                uint8_t* e = s.Stack(self);
                uint8_t ri = 1;
                // The image's drawing returns with ebx / edi changed at times: the calls restore them.
                trace("image move", op * 1000 + it);
                s_guardTarget = op == 0 ? cg::kWalkTo : op == 1 ? cg::kSimpleMove : op == 2 ? cg::kFlyTo : cg::kTeleportTo;
                const uint32_t result = GuardedThis2(Vp(e), 0, uint32_t(hex), uint32_t(turnBack));
                if (op <= 1) ri = uint8_t(result);
                clobbered += s_guardBad != 0;
                const uint32_t c1 = uistand::g_clock;
                uistand::g_clock = c0;
                h3::Random rng;
                rng.Seed(seed);  // (the image's generator goes on from where its call left it)
                trace("our move", op * 1000 + it);
                std::optional<bool> ro;
                switch (op) {
                case 0: ro = WalkTo(b, q, self, hex, turnBack, c, pk, rng); break;
                case 1: ro = SimpleMove(b, q, self, hex, turnBack, c, pk, rng); break;
                default: ro = FlyTo(b, self, hex, turnBack, op == 3, c, pk, rng); break;
                }
                b.view = nullptr;
                ++moveOps[op];
                doors += f.siegeKind != siegeBefore;
                what += op == 0 ? " walkTo" : op == 1 ? " simpleMove" : op == 2 ? " flyTo" : " teleportTo";
                what += " type " + std::to_string(b.At(self).type) + " hex " + std::to_string(hex);
                if (!ro) {
                    ++moveRefused;
                    ++scr.refused;
                } else {
                    // The screen's own fields are compared below (and the stacks' resource handles are the image's).
                    auto screenField = [](uint32_t off) {
                        if (off >= 0x53ac && off < 0x53bc) return true;    // the saved screens, background drawn
                        if (off >= 0x5404 && off < 0x545c) return true;    // the heroes' and flags' sprites and limits
                        if (off >= 0x132e8 && off < 0x132f4) return true;  // the pow effect
                        if (off >= 0x13d2c && off < 0x13d48) return true;  // the extent
                        if (off >= 0x13d54 && off < 0x13d58) return true;
                        if (off >= 0x13df8 && off < 0x13f60) return true;  // the wall pictures
                        if (off >= 0x13ff4 && off < 0x13ffc) return true;
                        if (off >= 0x13d78 && off < 0x13de4) {  // the archers' sprites
                            const uint32_t in = (off - 0x13d78) % 0x24;
                            if (in >= 4 && in < 0xc) return true;
                        }
                        if (off >= kStacksOffset && off < kStacksOffset + 2 * kStacksPerSide * kBattleStackSize) {
                            const uint32_t in = (off - kStacksOffset) % kBattleStackSize;
                            if (in >= 0x164 && in < 0x190) return true;
                        }
                        return false;
                    };
                    std::string d = DiffWorld(s, w, snapshot, nullptr, screenField);
                    if (uint8_t(*ro) != ri) d += "result " + std::to_string(ri) + "/" + std::to_string(*ro) + " ";
                    if (c1 != uistand::g_clock)
                        d += "clock " + std::to_string(c1 - c0) + "/" + std::to_string(uistand::g_clock - c0) + " ";
                    {
                        h3::Random from;  // the calls each side made (diagnostics)
                        from.Seed(seed);
                        int ours = 0;
                        while (from.State() != rng.State() && ours < 5000) from.Next(), ++ours;
                        const int vi = ref::CallCdecl<int>(ca::kRand);
                        from.Seed(seed);
                        int image = 0;
                        while (from.Next() != vi && image < 5000) ++image;
                        if (image != ours) d += "rng calls " + std::to_string(image) + "/" + std::to_string(ours) + " ";
                        if (image != ours) d += "random() " + std::to_string(g_refRandomCalls) + " ";
                    }
                    if (!d.empty()) {
                        std::vector<int32_t> ipath;
                        for (uint32_t pp = U32At(searchArray + 0x4c), pe = U32At(searchArray + 0x50); pp && pp != pe; pp += 4)
                            ipath.push_back(int32_t((*At<uint32_t>(pp) - uint32_t(uintptr_t(SearchCells()))) / 0x1e));
                        d += "| self " + std::to_string(self.side) + "/" + std::to_string(self.index) + " from " +
                             std::to_string(w0.b.At(self).position) + " o" + std::to_string(w0.b.At(self).orientation) +
                             " to " + std::to_string(b.At(self).position) + " path " + std::to_string(ipath.size()) + "/" +
                             std::to_string(q.path.size()) + " speed " + std::to_string(b.At(self).info.speed) +
                             " flags " + std::to_string(b.At(self).info.flags) + " back " + std::to_string(turnBack) + " ri " + std::to_string(ri) + " hyp " +
                             std::to_string(w0.b.At(self).spellDuration[60]) + " flags0 " + std::to_string(w0.b.At(self).info.flags) +
                             " count " + std::to_string(w0.b.At(self).count) + "->" + std::to_string(b.At(self).count) +
                             " pos " + std::to_string(b.At(self).position) + " imgflags " + std::to_string(U32At(s.Stack(self) + 0x84)) +
                             " imgcount " + std::to_string(U32At(s.Stack(self) + 0x4c)) + " imghyp " + std::to_string(U32At(s.Stack(self) + 0x288));
                    }
                    moved.Check(d.empty(), "move:" + what + " case " + std::to_string(it) + ": " + d);
                    std::string first;
                    for (const std::string& t : g_refLog) first += " [" + t + "]";
                    first += " |";
                    for (const std::string& t : ourLog) first += " [" + t + "]";
                    trapHits += !g_refLog.empty();
                    logs.Check(ourLog == g_refLog, "log:" + what + " case " + std::to_string(it) + " " +
                                                       std::to_string(g_refLog.size()) + "/" +
                                                       std::to_string(ourLog.size()) + first);
                }
            }
        }
        if (input) {
            ref::CallThis<void>(cg::kDrawBackground, Vp(cm));
            h3::ui::DrawBackground(scr, b);
            combat_input::Case ic{st, s, w, scr, cm, r, it, mapKind, pk, state, what};
            combat_input::Steps(ic);
        }
        if (prims) {
            ref::CallThis<void>(cg::kDrawBackground, Vp(cm));
            h3::ui::DrawBackground(scr, b);
            combat_input::Case ic{st, s, w, scr, cm, r, it, mapKind, pk, state, what};
            combat_ui2::Steps(ic);
        }
        for (int step = 0; step < (idle || anim || seq || input || prims ? 0 : 6); ++step) {
            const int op = step == 0 ? 0 : int(r() % 4);
            trace("op", op);
            if (op == 0) {
                ref::CallThis<void>(cg::kDrawBackground, Vp(cm));
                h3::ui::DrawBackground(scr, b);
                what += " background";
            } else if (op == 1) {
                const bool flags[6] = {r() % 2 != 0, r() % 3 == 0, r() % 4 == 0, false, r() % 3 != 0, r() % 4 == 0};
                const int32_t delay = int32_t(r() % 100);
                ref::CallThis<void>(cg::kDrawFrame, Vp(cm), uint32_t(flags[0]), uint32_t(flags[1]), uint32_t(flags[2]),
                                    delay, uint32_t(flags[4]), uint32_t(flags[5]));
                trace("our frame", 0);
                h3::ui::DrawFrame(scr, b, flags[0], flags[1], flags[2], delay, flags[4], flags[5]);
                what += " frame";
            } else if (op == 2) {
                for (uint8_t& v : b.gridShade) v = uint8_t(r() % 6 == 0 ? 1 + r() % 3 : 0);
                std::memcpy(cm + 0x107, b.gridShade.data(), b.gridShade.size());
                const bool clean = r() % 2 != 0;
                const int32_t refUpdate = ref::CallThis<int32_t>(cg::kUpdateGrid, Vp(cm), uint32_t(clean), 0u);
                CombatSearch unused;
                PathConstants pk;
                CombatContext c;
                const std::optional<int32_t> myUpdate = h3::ui::UpdateGrid(scr, b, clean, false, false, unused, pk, c);
                state.Check(myUpdate && *myUpdate == refUpdate, "updateGrid result" + what);
                what += " grid";
            } else {
                const int32_t hex = r() % 8 == 0 ? -1 : int32_t(r() % kHexCount);
                ref::CallThis<void>(cg::kUpdateMouseGrid, Vp(cm), hex, 0u);
                h3::ui::UpdateMouseGrid(scr, b, hex, false);
                what += " mouse";
                ++mouse;
            }
        }
        // markAreaHighlights (an area spell's hover) with its own random numbers (the cases above keep theirs).
        if (!idle && !anim && !seq && !input && !prims && !scr.refused) {
            std::mt19937 ra(uint32_t(it) * 7919u + 17u);
            static const int32_t kAreaSpells[] = {20, 21, 22, 23, 59};
            for (int k = 0; k < 2; ++k) {
                const int32_t spell = kAreaSpells[ra() % 5], mastery = int32_t(ra() % 4);
                int32_t hex = int32_t(ra() % kHexCount);
                const StackRef on = PickStack(ra, b);
                if (ra() % 2 && !on.Null()) hex = b.At(on).position;
                b.currentActiveSide = int32_t(ra() % 2);
                Put32(cm + 0x132c0, uint32_t(b.currentActiveSide));
                const CombatContext c = s.Context(b.field, mapKind);
                ref::CallFast<void>(cg::kMarkAreaHighlights, spell, mastery, hex);
                if (!h3::ui::MarkAreaHighlights(scr, b, spell, mastery, hex, c)) {
                    scr.refused = true;  // the case is not compared
                    scr.refusedAt = __LINE__;
                    break;
                }
                what += " area " + std::to_string(spell) + "/" + std::to_string(mastery) + "@" + std::to_string(hex);
                ++areaCalls;
                std::string d;
                for (int sd = 0; sd < 2; ++sd)
                    for (int32_t i = 0; i < kStacksPerSide; ++i) {
                        const uint8_t* e = s.Stack(sd, i);
                        const BattleStack& x = b.stacks[size_t(sd)][size_t(i)];
                        if (x.highlightContour) ++areaMarked;
                        if (e[0x4f1] != x.highlightContour || int32_t(U32At(e + 0x3c)) != x.animation ||
                            int32_t(U32At(e + 0x40)) != x.animationFrame)
                            d += " stack " + std::to_string(sd) + "/" + std::to_string(i);
                    }
                if (std::memcmp(cm + 0x547c, b.massSpellTarget.data(), b.massSpellTarget.size()) != 0) d += " effected";
                state.Check(d.empty(), "markAreaHighlights:" + d + " case " + std::to_string(it) + what);
            }
        }
        if (scr.refused) {
            ++refusedCases;
            ++refusedLines[scr.refusedAt];
        } else {
            const int bad = int(std::inner_product(st.refScreen.begin(), st.refScreen.end(), st.myScreen.begin(), size_t(0),
                                                   std::plus<size_t>(), [](uint16_t a, uint16_t c) { return a != c ? 1 : 0; }));
            std::string where;
            if (bad) {
                int minX = 800, minY = 600, maxX = -1, maxY = -1;
                for (int y = 0; y < 600; ++y)
                    for (int x = 0; x < 800; ++x)
                        if (st.refScreen[size_t(y * 800 + x)] != st.myScreen[size_t(y * 800 + x)]) {
                            minX = std::min(minX, x), minY = std::min(minY, y), maxX = std::max(maxX, x), maxY = std::max(maxY, y);
                        }
                where = " in (" + std::to_string(minX) + "," + std::to_string(minY) + ")-(" + std::to_string(maxX) + "," +
                        std::to_string(maxY) + ")";
            }
            screens.Check(bad == 0, "screen pixels differ: " + std::to_string(bad) + where + " case " + std::to_string(it) + what);
            const int badPost = CountDiff(postGrid, *scr.postGrid), badPre = CountDiff(preGrid, *scr.preGrid),
                      badMouse = CountDiff(mouseBg, *scr.mouseBackground);
            saved.Check(badPost == 0 && badPre == 0 && badMouse == 0,
                        "saved screens differ " + std::to_string(badPost) + "/" + std::to_string(badPre) + "/" +
                            std::to_string(badMouse) + " case " + std::to_string(it) + what);
            std::string diff;
            if (std::memcmp(cm + 0x4c, scr.lastDrawGridShade.data(), kHexCount) != 0) diff += " lastShade";
            if (int32_t(U32At(cm + kCmBackgroundDrawn)) != scr.backgroundDrawn) diff += " drawn";
            const h3::ui::CombatLimits ext{int32_t(U32At(cm + kCmExtent + 0xc)), int32_t(U32At(cm + kCmExtent + 0x10)),
                                           int32_t(U32At(cm + kCmExtent + 0x14)), int32_t(U32At(cm + kCmExtent + 0x18))};
            if (!(ext == scr.extent)) diff += " extent";
            if (int32_t(U32At(cm + kCmExtent + 4)) != scr.limitToExtent) diff += " limit";
            if (*Raw<int32_t>(cg::kGridPosted) != scr.gridPosted) diff += " posted";
            if (*Raw<int32_t>(cg::kWalkingYMod) != scr.walkingYMod) diff += " walkY";
            if (*Raw<int32_t>(cg::kLastMouseGrid) != scr.lastMouseGridIndex) diff += " lastMouse";
            for (int i = 0; i < kHexCount; ++i)
                if (int8_t(cm[ca::kCmSquares + size_t(i) * ca::kSquareSize + 0x4d]) != b.backgroundOffset[size_t(i)]) {
                    diff += " offset";
                    break;
                }
            for (int q = 0; q < 2; ++q) {
                const uint8_t* hl = cm + kCmHeroLimits + 0x10 * q;
                const h3::ui::CombatLimits a{int32_t(U32At(hl)), int32_t(U32At(hl + 4)), int32_t(U32At(hl + 8)),
                                             int32_t(U32At(hl + 12))};
                if (w.hasHero[q] && !(a == scr.heroLimits[size_t(q)])) diff += " heroLimits";
            }
            for (int side = 0; side < 2; ++side)  // army::loadResources: the frame traits, walk time, image height
                for (int32_t i = 0; i < b.stackCount[size_t(side)] + 2 && i < kStacksPerSide; ++i) {
                    const uint8_t* e = s.Stack(side, i);
                    const BattleStack& x = b.stacks[size_t(side)][size_t(i)];
                    if (std::memcmp(e + 0x110, x.creatureAnimation, 0x54) != 0 || int32_t(U32At(e + 0x68)) != x.unk68 ||
                        U32At(e + 0x16c) != x.resources[2] || (U32At(e + 0x168) != 0) != (x.resources[1] != 0)) {
                        diff += " resources " + std::to_string(side) + "/" + std::to_string(i) + " type " +
                                std::to_string(x.type) + " (" +
                                std::to_string(int(std::memcmp(e + 0x110, x.creatureAnimation, 0x54) != 0)) + " " +
                                std::to_string(int32_t(U32At(e + 0x68))) + "/" + std::to_string(x.unk68) + " " +
                                std::to_string(U32At(e + 0x16c)) + "/" + std::to_string(x.resources[2]) + ")";
                        side = 2;
                        break;
                    }
                }
            if (st.refBlits.size() != st.host.blits.size() ||
                !std::equal(st.refBlits.begin(), st.refBlits.end(), st.host.blits.begin())) {
                diff += " blits " + std::to_string(st.refBlits.size()) + "/" + std::to_string(st.host.blits.size());
                for (size_t q = 0; q < st.refBlits.size() && q < st.host.blits.size(); ++q)
                    if (!(st.refBlits[q] == st.host.blits[q])) {
                        const auto& a = st.refBlits[q];
                        const auto& c = st.host.blits[q];
                        diff += " #" + std::to_string(q) + " " + std::to_string(a.l) + "," + std::to_string(a.t) + "," +
                                std::to_string(a.r) + "," + std::to_string(a.b) + " vs " + std::to_string(c.l) + "," +
                                std::to_string(c.t) + "," + std::to_string(c.r) + "," + std::to_string(c.b);
                        break;
                    }
            }
            state.Check(diff.empty(), "state:" + diff + " case " + std::to_string(it) + what);
        }
        // Release the pictures on both sides.
        trace("release", it);
        ref::CallThis<void>(cg::kFreeIcons, Vp(cm));
        for (int side = 0; side < 2; ++side)
            for (int32_t i = 0; i < kStacksPerSide; ++i) {
                uint8_t* e = s.Stack(side, i);
                RefRelease(U32At(e + 0x164));
                RefRelease(U32At(e + 0x168));
                Put32(e + 0x164, 0);
                Put32(e + 0x168, 0);
            }
        for (int q = 0; q < 3; ++q)
            for (uint32_t off : {4u, 8u}) {
                uint8_t* slot = cm + ca::kCmTowers + 0x24 * q + off;
                RefRelease(U32At(slot));
                Put32(slot, 0);
            }
        h3::ui::CloseCombatScreen(scr, b);
        for (uint8_t* bmp : {preGrid, postGrid, mouseBg}) {  // the image's saved screens (~1 MB each battle)
            ref::CallThis<void>(cg::kBitmapDtor, Vp(bmp));
            ref::CallCdecl<void>(ca::kFree, Vp(bmp));
        }
        st.refBlits.clear();
        st.host.blits.clear();
    }
    std::printf("  %s: %d battles (%d sieges, %d obstacles, %d stack frames, %d mouse moves), %d "
                "refused; screens %d/%d, saved %d/%d, state %d/%d\n",
                idle ? "Diff_CombatScreen_Idle" : anim ? "Diff_CombatScreen_Animation" : "Diff_CombatScreen", cases, sieges, obstacles, frames, mouse, refusedCases, screens.runs - screens.bad, screens.runs,
                saved.runs - saved.bad, saved.runs, state.runs - state.bad, state.runs);
    RefRelease(uint32_t(uintptr_t(refTiny)));
    st.ui.Dispose(scr.tinyFont);
    if (idle) std::printf("    fidget sequences ended: %d, %d cases with g_remoteOn\n", fidgets, netCases);
    if (areaCalls) std::printf("    markAreaHighlights %d (stacks highlighted %d)\n", areaCalls, areaMarked);
    if (moves)
        std::printf("    walkTo %d, simpleMove %d, flyTo %d, teleportTo %d (refused %d; traps %d, hit %d, doors %d); state %d/%d, "
                    "logs %d/%d\n",
                    moveOps[0], moveOps[1], moveOps[2], moveOps[3], moveRefused, traps, trapHits, doors, moved.runs - moved.bad,
                    moved.runs, logs.runs - logs.bad, logs.runs);
    if (seq) std::printf("    the image's calls that changed ebx/edi: %d\n", clobbered);
    if (input) {
        std::printf("    arrow tower stacks %d\n", towerStacks);
        combat_input::Report();
        combat_input::Release();
    }
    if (prims) combat_ui2::Report();
    if (ballistic)
        std::printf("    shootBallisticMissile %d, shootMissile %d, shootAnimatedMissile %d (%d without a step), "
                    "getMissileStartingPosition %d\n",
                    moveOps[0], moveOps[1], moveOps[2], garbageShots, moveOps[3]);
    if (attacks)
        std::printf("    doAttack %d, rangeAttack %d (refused %d; lucky %d, killed %d); state %d/%d, logs %d/%d\n", moveOps[0],
                    moveOps[1], moveRefused, lucky, kills, moved.runs - moved.bad, moved.runs, logs.runs - logs.bad,
                    logs.runs);
    if (attacks)
        std::printf("    uitest22: stacks of type -596 set up %d, hit by their striker (a Rust Dragon, a Vampire Lord, a Mighty Gorgon, a Thunderbird) %d\n", oor596Stacks, oor596Blows);
    if (attacks)
        std::printf("    uitest18: edge layouts right %d, left %d, top %d; their volleys %d\n", edgeLayouts[0],
                    edgeLayouts[1], edgeLayouts[2], edgeShots);
    if (actions)
        std::printf("    processNextAction: defend %d, wait %d, none %d, first aid %d, spell %d, shot %d, move %d, "
                    "retreat %d, surrender %d, blow %d, other side gone %d; skipped %d, refused %d, "
                    "battle ends %d; next turns: wraith %d, azure dragon %d, enchanter %d; state %d/%d, logs %d/%d; the "
                    "image threw or faulted %d (ours refused)\n",
                    actionOps[3], actionOps[8], actionOps[12], actionOps[11], actionOps[10], actionOps[7], actionOps[2],
                    actionOps[4], actionOps[5], actionOps[6], actionWipes, actionSkipped, actionRefused, actionEnds,
                    turnTypes[0], turnTypes[1], turnTypes[2], moved.runs - moved.bad, moved.runs, logs.runs - logs.bad,
                    logs.runs, actionImageEnded);
    if (walls)
        std::printf("    attackWall with an edited CRANIM.TXT row: no attack frames %d, launch above the impact %d\n",
                    cranimNoFrames, cranimStraight);
    if (walls)
        std::printf("    attackWall: catapult %d, cyclopes %d (refused %d; wall levels destroyed %d); state %d/%d, logs "
                    "%d/%d\n",
                    moveOps[0], moveOps[1], moveRefused, kills, moved.runs - moved.bad, moved.runs, logs.runs - logs.bad,
                    logs.runs);
    if (spells)
        std::printf("    resurrection / sacrifice targets of a type past the table (cov23): %d; incantations without "
                    "effect (no spellbook) %d\n", spellPastTable, incantations);
    if (spells) {
        std::printf("    castSpell: state %d/%d, logs %d/%d, refused %d; Familiars against the caster %d (a hero's cast with "
                    "the other hero %d, one Familiar left %d)\n",
                    moved.runs - moved.bad, moved.runs, logs.runs - logs.bad, logs.runs, moveRefused, familiarSides,
                    channels, singleFamiliar);
        std::string by;
        for (size_t k = 0; k < spellOps.size(); ++k)
            if (spellOps[k]) by += " " + std::to_string(k) + ":" + std::to_string(spellOps[k] - spellRefused[k]) + "/" +
                                   std::to_string(spellOps[k]);
        std::printf("    spells run (done/tried):%s\n", by.c_str());
    }
    *advSlot = savedAdv;
    *pfSlot = savedPf;
    for (const auto& [line, n] : refusedLines) std::printf("    refused at combat_screen.cpp:%d: %d\n", line, n);
}

TEST(Diff_CombatScreen) { ScreenTest(0); }

// combatManager::shootBallisticMissile (h3/ui/combat/combat_missiles: the catapult's stone on its arc) on the same
// battles: three shots a battle between random points with the missile DEFs; the clock, the blits and the screen must
// match.
TEST(Diff_CombatScreen_Ballistic) { ScreenTest(6); }

// The combat screen's input (combat_input.h, diff_combat_input.cpp): combatManager::processCombatMsg and ours over the
// same battles with the combat window - mouse moves, keys, right clicks, the buttons and the field's select.
TEST(Diff_CombatInput) { ScreenTest(8); }

// The combat screen's drawing primitives called directly (combat_ui2.h, diff_combat_ui2.cpp): doBolt over every
// argument (forks, colours, thicknesses, wander, clamps, the attack sequence after it) on the same battles.
TEST(Diff_CombatScreen_Primitives) { ScreenTest(9); }

// The idle animations (combatManager::doAnimations -> cycleCombatScreen) on the same battles: the flags wave, stacks
// start and run their fidget sequences on the game's RNG with random delays, the heroes fidget and play their doh /
// yeah reactions for a local human, the obstacles animate and the palette cycles, each frame drawn limited to the
// creatures' extent; 24 frames a battle with the clock advancing. The frames, timers, palette, screens and RNG must
// match.
TEST(Diff_CombatScreen_Idle) { ScreenTest(1); }

// The animation primitives on the same battles: army::setupAnimation (the battlefield saved without the stack),
// army::playAnimation of any sequence from any frame (paced by the frame timer), combatManager::spellEffect over a
// stack (with or without its wince) and at a hex (leaving the last frame or not). The screens, saved battlefields,
// frames, the effect's state, the timer and the clock reads must match.
TEST(Diff_CombatScreen_Animation) { ScreenTest(2); }

// The visible moves (h3/combat/movement with the combat view, h3/ui/combat/combat_sequences): army::walkTo,
// simpleMove, flyTo and teleportTo of a stack in a visible battle - the walk's steps with their sequences (start,
// walk, stop, the turns), the flight's flap loop, the teleport, the drawbridge lowered and raised, the traps' hits
// (fire walls, land mines with their explosion, the moat) with powEffect's frames and the damage messages. The battle's
// state, the combat log's lines, the RNG, the clock, the frames and the screen must match.
TEST(Diff_CombatSequence_Move) { ScreenTest(3); }

// The visible attacks (h3/combat/attack with the combat view, h3/ui/combat/combat_missiles, combat_bolts):
// army::doAttack(dir) - the target turning to the blow, the luck, the attack sequence by the direction, powEffect's
// frames, the damage message, the post-attack abilities (life drain, death stare, lightning, acid breath) with their
// messages and effects, the retaliation and the second blow - and army::rangeAttack() with the shooting sequence, the
// missile's flight or the ray, the Magog's and the Lich's clouds. The battle's state, the combat log, the RNG, the
// clock, the frames and the screen must match.
TEST(Diff_CombatSequence_Attack) { ScreenTest(4); }

// The visible spells (h3/combat/cast_spell with the combat view, h3/ui/combat/combat_spells, combat_bolts):
// combatManager::castSpell by a hero (its cast frames), an artifact or a creature - the missiles, the effects over
// stacks and hexes, the mass frames, Stone's and Bloodlust's tints, Armageddon, the area spells, Chain Lightning's
// bolts, Teleport's and Remove Obstacle's fizzles, the walls and mines, the summons and the clone, the resistance, the
// messages. The battle's state, the combat log, the RNG, the clock, the frames and the screen must match.
TEST(Diff_CombatSequence_Spell) { ScreenTest(5); }

// The visible bombardment (h3/combat/siege with the combat view, h3/ui/combat/combat_missiles WallShotFrames):
// army::attackWall(hex) of the catapult, a Cyclops and a Cyclops King in a siege - every shot's pose and attack cycle,
// the stone's arc, the rock of a miss or the explosion with the wall section damaged on its frame 5, the next target
// when a section falls, the shooter's Berserk cancelled. The battle's state, the RNG, the clock, the frames and the
// screen must match.
TEST(Diff_CombatSequence_Wall) { ScreenTest(7); }

// The visible actions (h3/combat/battle_loop with the combat view; re/notes/visible-battle-rows.md):
// combatManager::processNextAction of a given order - defend, wait, none, a first aid tent's heal - with its line and
// effect, then nextArmy and the next stack's turn (regeneration, bad morale, the azure dragons' fear, the wraiths'
// mana drain, an enchanter's spell), getControl, checkChangeSelector and resetMouse. The battle's state, the combat
// log, the RNG, the clock, the frames and the screen must match.
TEST(Diff_CombatSequence_Action) { ScreenTest(10); }
