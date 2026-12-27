#pragma once
// What the stand tests of SoD_SP's combat handlers share: the DLL's globals and hook stand-ins, its options alike on
// both sides, random battles with the manager's fields those handlers read (hd_diff_combat_sodsp.cpp,
// hd_diff_combat_panels.cpp).
#include <windows.h>
#undef DialogBox

#include <array>
#include <cstdint>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/combat_stand.h"
#include "difftest/hd_options.h"
#include "difftest/hd_stand.h"
#include "h3/mod/options.h"
#include "h3/ui/combat/sodsp_hints.h"

using namespace combat_stand;
using namespace h3::combat;

namespace {

using calltrap::Call;
using calltrap::Conv;
using S = h3::mod::Options::SodSp;

uint8_t* Dll() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll")); }
template <class T>
T& DllAt(uint32_t rva) {
    return *reinterpret_cast<T*>(Dll() + rva);
}
template <class T>
T& Mem(uint32_t a) {
    return *reinterpret_cast<T*>(uintptr_t(a));
}
uint32_t Addr32(const void* p) { return uint32_t(uintptr_t(p)); }

// SoD_SP.dll, relative to its base.
constexpr uint32_t kOptionBytes = 0x66688, kColors = 0x666fc, kTexts = 0x66a28, kHighRva = 0x69a28, kLowRva = 0x69a2c;
constexpr uint32_t kCaptureRva = 0xb270, kMoveOrderRva = 0xb380, kCombatHintRva = 0xb5d0, kSpellHintRva = 0xbbe0;
constexpr uint32_t kTeleportHintRva = 0xc070;
// The image (ENG).
constexpr uint32_t kGText = 0x697428, kNetProtocol = 0x698a40;
constexpr size_t kGTextSize = 768;

// A std::string of the DLL (the text or a pointer at +0, the size at +0x10, the capacity at +0x14).
std::string DllString(uint32_t rva) {
    const char* p = reinterpret_cast<const char*>(Dll() + rva);
    if (DllAt<uint32_t>(rva + 0x14) >= 16) p = DllAt<const char*>(rva);
    return std::string(p, DllAt<uint32_t>(rva + 0x10));
}

// A HiHook stand-in: its vtable's GetDefaultFunc (+0x2c, stdcall(hook)) returns `original`.
struct FakeHook {
    void** vtable = nullptr;
    std::vector<void*> slots;
    FakeHook(calltrap::Traps& traps, void* original) : slots(16, nullptr) {
        slots[0x2c / 4] = traps.Thunk(1, Conv::Callee, [original](const Call&) { return Addr32(original); });
        vtable = slots.data();
    }
};

// The LoHook handlers' register block: eax ecx edx ebx esp ebp esi edi, the return address.
struct HookContext {
    uint32_t r[9] = {};
};
using LoHandler = int(__stdcall*)(void* hook, HookContext* c);
int CallLo(uint32_t rva, HookContext& c) {
    uint8_t hook[64] = {};
    return reinterpret_cast<LoHandler>(Dll() + rva)(hook, &c);
}

// The options, the colours, the texts and the game's mode alike on both sides; all put back at the end.
class OptionState {
public:
    OptionState() : saved_(h3::mod::Current()), texts_(h3::ui::SodSpTexts()), multiplayer_(h3::mod::Multiplayer()) {
        std::memcpy(bytes_, Dll() + kOptionBytes, sizeof bytes_);
        std::memcpy(colors_, Dll() + kColors, sizeof colors_);
        protocol_ = Mem<uint32_t>(kNetProtocol);
        S& s = h3::mod::Current().sodsp;
        s = {};
        s.loaded = true;
        h3::ui::SodSpColorTags() = true;
        h3::ui::SodSpTexts() = {DllString(kTexts), DllString(kTexts + 0x18), DllString(kTexts + 0x30),
                                DllString(kTexts + 0x48), DllString(kTexts + 0x60), DllString(kTexts + 0x78)};
        // Our colours into the DLL's slots: short names, the slot itself when its pointer (+0) is null is the DLL's
        // other form.
        const std::string* names[5] = {&s.colorHitPoints, &s.colorKillAll, &s.colorKillSome, &s.colorMoveSequence,
                                       &s.colorBattleCoord};
        for (int i = 0; i < 5; ++i) DllAt<const char*>(kColors + uint32_t(i) * 16) = names[i]->c_str();
    }
    ~OptionState() {
        std::memcpy(Dll() + kOptionBytes, bytes_, sizeof bytes_);
        std::memcpy(Dll() + kColors, colors_, sizeof colors_);
        Mem<uint32_t>(kNetProtocol) = protocol_;
        h3::mod::Current() = saved_;
        h3::ui::SodSpTexts() = texts_;
        h3::mod::Multiplayer() = multiplayer_;
    }
    void Set(int index, bool on) {
        *(Dll() + kOptionBytes + index) = on;
        // null: an option ours keeps no field for (OriginalRNG)
        if (const auto field = h3::mod::SodSpOptionField(index)) h3::mod::Current().sodsp.*field = on;
    }
    void SetMultiplayer(bool on) {
        Mem<uint32_t>(kNetProtocol) = on ? 3u : 0u;  // the hot seat
        h3::mod::Multiplayer() = on;
    }

private:
    h3::mod::Options saved_;
    h3::ui::SodSpHintTexts texts_;
    bool multiplayer_;
    uint8_t bytes_[hdopt::kSodSpOptionCount] = {}, colors_[5 * 16] = {};
    uint32_t protocol_ = 0;
};

// The battle written to the image's manager, with the fields WriteWorld leaves out.
void WriteHintWorld(AttackStand& s, World& w) {
    const Battle& b = w.b;
    WriteWorld(s, w);
    Put32(s.cm + 0x13de4, b.waitPhase);
    Put32(s.cm + 0x132c0, uint32_t(b.currentActiveSide));
    Put32(s.cm + 0x132c8, Addr32(s.Stack(b.activeStack)));
    Put32(s.cm + 0x132d4, uint32_t(b.lastCellIndex));
    Put32(s.cm + 0x132d8, uint32_t(b.lastMoveToIndex));
    Put32(s.cm + 0x132dc, uint32_t(b.lastCommand));
    Put32(s.cm + 0x53d4, uint32_t(b.spellPower[0]));
    Put32(s.cm + 0x53d8, uint32_t(b.spellPower[1]));
}

// A battle for the hints: ordinary ones and the random stands' (odd values), with speeds and flags that make ties in
// the order of moves, and the manager's fields the handlers read.
bool MakeHintWorld(std::mt19937& r, AttackStand& s, World& w) {
    RandomWorld(r, s, w);
    if (r() % 3 && !MakeWorldInRange(r, s, w)) return false;
    Battle& b = w.b;
    const bool ties = r() % 2;
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < kStacksPerSide; ++i) {
            BattleStack& st = b.stacks[size_t(side)][size_t(i)];
            st.side = side;
            st.sideIndex = i;
            if (ties) st.info.speed = int32_t(r() % 4) + (r() % 6 ? 3 : -3);
            st.info.flags &= ~0x7000000u;
            if (r() % 4 == 0) st.info.flags |= 0x1000000u;
            if (r() % 5 == 0) st.info.flags |= 0x2000000u;
            if (r() % 4 == 0) st.info.flags |= 0x4000000u;
            for (int spell : {62, 70, 74})
                st.spellDuration[spell] = r() % 12 ? 0 : int32_t(r() % 3) - 1;
            if (r() % 8 == 0) st.count = 0;
            if (st.info.hitPoints <= 0) st.info.hitPoints = 1 + int32_t(r() % 100);
        }
    b.field.hidden = false;
    b.waitPhase = uint8_t(r() % 2);
    b.currentActiveSide = int32_t(r() % 2);
    b.activeStack = PickStack(r, b);
    if (b.activeStack.Null()) b.activeStack = StackRef{0, 0};
    b.lastCellIndex = int32_t(r() % kHexCount);
    if (r() % 3) {
        const StackRef t = PickStack(r, b);
        if (!t.Null() && b.At(t).position >= 0 && b.At(t).position < kHexCount) b.lastCellIndex = b.At(t).position;
    }
    b.lastMoveToIndex = int32_t(r() % kHexCount);
    b.lastCommand = int32_t(r() % 3 ? r() % 16 : 7);
    b.spellPower = {int32_t(r() % 60), int32_t(r() % 60)};
    WriteHintWorld(s, w);
    return true;
}

}  // namespace
