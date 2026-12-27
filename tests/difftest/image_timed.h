#pragma once
// A call into the image with a time limit, and the image's creature swap steps recorded (AI-11's refused cases of
// Diff_AiChooseDestinationObjects, re/tasks/ai.md AI-21).
//
// CallTimed runs f under throw_catch.h's CallGuarded with a watchdog thread: when f has not returned after the limit,
// the watchdog suspends the calling thread at a point inside the image's own code (the game code below the CRT, so
// that no lock of the CRT's heap is held) and sends it back to CallCatching the way a caught fault is (the image's
// frames are dropped without unwinding; the map's state is left as the image had it then, so the caller ends the map).
//
// SwapRecorder patches the image's four calls of type_AI_creature_swapper::doBestSwap (GOG 0x42c280: doSwap's loop
// GOG 0x42c47a, getSwapValue's 0x42c58c and the copies of doSwap inlined in buyCreatures 0x42bba2 and valueOfHiring
// 0x431d8e) with a thunk that runs the real step and records the swapper's two armies after it. A loop is a run of
// gaining steps on one swapper; when a gaining step brings both armies back to a state of the same loop, the loop
// never ends (doBestSwap reads nothing else that changes: the armies, the swapper's morale, improvement and alliance),
// and the thunk raises kEndlessSwap, which CallGuarded's handler turns into an escape like a fault's.
#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

#include "difftest/newmap_stand.h"
#include "difftest/ref_image.h"
#include "difftest/throw_catch.h"
#include "h3/adv/ai_creatures.h"

namespace imagetimed {

// The escape codes CallGuarded returns (application exception codes, never raised by the image).
constexpr DWORD kTimedOut = 0xE0071E00;    // the watchdog's limit
constexpr DWORD kEndlessSwap = 0xE0071E01;  // SwapRecorder saw a repeated state

// The image's game code (GOG): the watchdog stops the thread only between these (the CRT and libraries follow).
constexpr uint32_t kGameCodeFirst = 0x401000, kGameCodeEnd = 0x604800;

enum class Outcome { Returned, Threw, Faulted, TimedOut, EndlessSwap };
inline const char* OutcomeName(Outcome o) {
    switch (o) {
    case Outcome::Returned: return "returned";
    case Outcome::Threw: return "threw";
    case Outcome::Faulted: return "faulted";
    case Outcome::TimedOut: return "timed out";
    case Outcome::EndlessSwap: return "endless doSwap";
    }
    return "?";
}

struct Watchdog {
    HANDLE thread = nullptr, target = nullptr, done = nullptr;
    DWORD limitMs = 0;
    std::atomic<bool> finished{false};
    std::atomic<uint32_t> stoppedAt{0};  // the EIP the thread was sent back from (0: not stopped)
    static DWORD WINAPI Main(void* self) {
        Watchdog& w = *static_cast<Watchdog*>(self);
        if (WaitForSingleObject(w.done, w.limitMs) != WAIT_TIMEOUT) return 0;
        for (;;) {
            if (SuspendThread(w.target) == DWORD(-1)) return 0;
            if (w.finished) {
                ResumeThread(w.target);
                return 0;
            }
            CONTEXT c{};
            c.ContextFlags = CONTEXT_CONTROL | CONTEXT_INTEGER;
            if (GetThreadContext(w.target, &c) && c.Eip >= kGameCodeFirst && c.Eip < kGameCodeEnd &&
                throwcatch::g_armed) {
                // As throwcatch::FaultHandler: back to CallCatching's return with 0xFFFFFFFE.
                throwcatch::g_armed = false;
                throwcatch::g_fault = kTimedOut;
                throwcatch::g_faultAt = c.Eip;
                w.stoppedAt = c.Eip;
                uint32_t ret;
                std::memcpy(&ret, reinterpret_cast<const void*>(uintptr_t(throwcatch::g_savedEsp)), 4);
                c.Esp = throwcatch::g_savedEsp + 4 + 16;
                c.Eip = ret;
                c.Eax = 0xFFFFFFFE;
                SetThreadContext(w.target, &c);
                ResumeThread(w.target);
                return 0;
            }
            ResumeThread(w.target);
            Sleep(1);
        }
    }
};

// f() with the time limit and the image's C++ throws caught (throw_catch.h); `stoppedAt` gets the image's EIP when the
// limit stopped it.
template <class F>
Outcome CallTimed(F f, DWORD limitMs, uint32_t* stoppedAt = nullptr) {
    throwcatch::ThrowCatcher catcher;
    throwcatch::g_throwFrom = 0;
    throwcatch::g_thrown = 0;
    Watchdog w;
    w.limitMs = limitMs;
    w.done = CreateEventA(nullptr, TRUE, FALSE, nullptr);
    DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &w.target, 0, FALSE,
                    DUPLICATE_SAME_ACCESS);
    w.thread = CreateThread(nullptr, 0, &Watchdog::Main, &w, 0, nullptr);
    const uint32_t fault = throwcatch::CallGuarded(f);
    w.finished = true;
    SetEvent(w.done);
    WaitForSingleObject(w.thread, INFINITE);
    CloseHandle(w.thread);
    CloseHandle(w.target);
    CloseHandle(w.done);
    if (stoppedAt) *stoppedAt = w.stoppedAt;
    if (fault == kTimedOut) return Outcome::TimedOut;
    if (fault == kEndlessSwap) return Outcome::EndlessSwap;
    if (fault) return Outcome::Faulted;
    return throwcatch::g_throwFrom ? Outcome::Threw : Outcome::Returned;
}

// The image's swap steps (see the file comment).
using SwapState = std::array<int32_t, 28>;  // both armies' types then counts, the hero's army first (as ours)
struct SwapLoop {
    uint32_t swapper = 0;
    std::vector<SwapState> states;  // after each gaining step
    std::vector<int32_t> values;
    bool endless = false;
};
inline std::vector<SwapLoop> g_swapLoops;
inline bool g_swapOpen = false;  // the last loop is still running (its last step gained)
constexpr ref::Addr kDoBestSwap = {0x42c280, 0};  // thiscall type_AI_creature_swapper::doBestSwap(bool) -> long

inline SwapState ReadSwapState(const uint8_t* swapper) {
    SwapState s{};
    uint32_t army, adjacent;  // swapper +0 m_army, +4 m_adjacentArmy (armyGroup: i32 types[7], i32 counts[7])
    std::memcpy(&army, swapper, 4);
    std::memcpy(&adjacent, swapper + 4, 4);
    std::memcpy(s.data(), reinterpret_cast<const void*>(uintptr_t(army)), 14 * 4);
    std::memcpy(s.data() + 14, reinterpret_cast<const void*>(uintptr_t(adjacent)), 14 * 4);
    // Ours lists the hero's types, its counts, the source's types, its counts: the same order.
    return s;
}

inline int32_t __fastcall SwapStepThunk(uint8_t* swapper, void*, uint32_t canTakeAll) {
    const int32_t v = ref::CallThis<int32_t>(kDoBestSwap, static_cast<void*>(swapper), canTakeAll);
    if (v <= 0) {
        g_swapOpen = false;
        return v;
    }
    if (!g_swapOpen || g_swapLoops.empty() || g_swapLoops.back().swapper != uint32_t(uintptr_t(swapper))) {
        g_swapLoops.emplace_back();
        g_swapLoops.back().swapper = uint32_t(uintptr_t(swapper));
    }
    g_swapOpen = true;
    SwapLoop& loop = g_swapLoops.back();
    const SwapState s = ReadSwapState(swapper);
    const bool repeated = std::find(loop.states.begin(), loop.states.end(), s) != loop.states.end();
    loop.states.push_back(s);
    loop.values.push_back(v);
    if (repeated) {
        loop.endless = true;
        RaiseException(kEndlessSwap, 0, 0, nullptr);
    }
    return v;
}

struct SwapRecorder {
    std::vector<std::unique_ptr<nmtest::CallPatch>> patches;
    SwapRecorder() {
        g_swapLoops.clear();
        g_swapOpen = false;
        // {function, the call's offset range}: doSwap, getSwapValue, buyCreatures, valueOfHiring.
        static const struct {
            ref::Addr func;
            uint32_t from, to;
        } kSites[] = {{{0x42c3b0, 0}, 0xca, 0xcf}, {{0x42c4a0, 0}, 0xec, 0xf1}, {{0x42ba60, 0}, 0x142, 0x147},
                      {{0x431bd0, 0}, 0x1be, 0x1c3}};
        for (const auto& site : kSites)
            patches.push_back(std::make_unique<nmtest::CallPatch>(site.func, kDoBestSwap, site.from, site.to,
                                                                  reinterpret_cast<const void*>(&SwapStepThunk)));
    }
    bool Ok() const {
        for (const auto& p : patches)
            if (!p->Ok()) return false;
        return true;
    }
};

// The time limit of an image call that may not return (seconds; H3_AI_IMAGE_LIMIT, default 120).
inline DWORD ImageLimitMs() {
    const char* e = std::getenv("H3_AI_IMAGE_LIMIT");
    return DWORD(e ? std::atoi(e) : 120) * 1000;
}

// Ours said a doSwap loop never ends (EndlessSwapCount moved): runs the image's call with the swap steps recorded and
// the time limit, and compares its endless loop with ours (h3::adv::LastEndlessSwap: the states after each gaining
// step through the repeated one, and the values). Empty: alike; else what differs. `steps` gets the loop's length.
template <class F>
std::string ProveEndlessSwap(F imageCall, size_t* steps = nullptr) {
    SwapRecorder recorder;
    if (!recorder.Ok()) return "the doBestSwap call patches";
    uint32_t stoppedAt = 0;
    const Outcome outcome = CallTimed(imageCall, ImageLimitMs(), &stoppedAt);
    if (outcome != Outcome::EndlessSwap) {
        char at[16];
        std::snprintf(at, sizeof at, "%08x",
                      outcome == Outcome::TimedOut ? stoppedAt
                      : outcome == Outcome::Threw  ? throwcatch::g_throwFrom
                                                   : throwcatch::g_faultAt);
        return std::string("ours: an endless doSwap loop; the image ") + OutcomeName(outcome) +
               (outcome == Outcome::Returned ? "" : std::string(" at ") + at);
    }
    const SwapLoop& theirs = g_swapLoops.back();
    const h3::adv::AiEndlessSwap& ours = h3::adv::LastEndlessSwap();
    bool same = theirs.states.size() == ours.states.size() && theirs.values == ours.values;
    for (size_t k = 0; same && k < ours.states.size(); ++k)
        same = std::equal(ours.states[k].begin(), ours.states[k].end(), theirs.states[k].begin());
    if (steps) *steps = ours.states.size();
    if (!same)
        return "the image's endless doSwap loop (" + std::to_string(theirs.states.size()) + " steps) differs from ours (" +
               std::to_string(ours.states.size()) + " steps)";
    return {};
}

}  // namespace imagetimed
