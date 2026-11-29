#pragma once
// The HD stand's option switches: SoD_SP's [options] bytes in the loaded SoD_SP.dll and h3::mod's options set alike,
// and the game's multiplayer mode (game::isMultiplayer) on both sides.
#include <windows.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "h3/mod/options.h"

namespace hdopt {

// SoD_SP 1.19.3.x keeps its [options] as bytes at its image +0x66688 + index (tools/scripts/hd_sodsp_options.py prints
// the index of each name).
constexpr uint32_t kSodSpOptions = 0x66688;
enum SodSpIndex {
    kDisablePlague = 0,
    kDisableDoubleGrowth = 1,
    kDisableWeeklyGrowth = 2,
    kFixTurretBug = 3,
    kFixCreaturesOverflow = 4,
    kFixResourcesOverflow = 5,
    kFixPrimaryOverflow = 6,
    kCombatObstacles = 7,
    kCreaturesSplit = 8,
    kOriginalRng = 9,
    kBerserkAi = 10,
    kAiCheats = 17,
    kAdmiralBugFix = 24,
    kMovementBugs = 25,
    kCloneBug = 26,
    kEarthquake = 27,
    kEventBug = 28,
    kAiMinimap = 29,
    kVanish = 30,
    kAnchorBug = 31,
    kFastBattleBugs = 32,
    kNagaBank = 33,
    kHireable = 34,
    kQcOverflow = 35,
    kAiNecromancy = 36,
    kHeroFusion = 37,
    kAiMagicMirror = 38,
    kEnchantersFix = 39,
    kSodSpOptionCount = 40,
    // SoD_SP.ini [other] Development: its byte 0x1006666d, before the [options] (not one of the 40).
    kDevelopment = 0x6666d - int(kSodSpOptions)
};

// The SoD_SP options our mod has (name as in SoD_SP.ini, byte index, our field) and the injections of each the mod
// reproduces (an option run keeps these in the image; the option's other injections stay undone).
struct SodSpOptionInfo {
    const char* name;
    int index;
    bool h3::mod::Options::SodSp::*field;
    std::vector<uint32_t> injections;
};
inline const std::vector<SodSpOptionInfo>& PortedSodSpOptions() {
    using S = h3::mod::Options::SodSp;
    static const std::vector<SodSpOptionInfo> options = {
        // Not ported: NewfullMap::load 0x4fe541 and readResourceData 0x4ffbdd (SoD_SP's own data in saved games).
        {"DisablePlague", kDisablePlague, &S::disablePlague, {0x4c8c1e}},
        {"DisableDoubleGrowth", kDisableDoubleGrowth, &S::disableDoubleGrowth, {0x4c8c1e}},
        {"DisableWeeklyGrowth", kDisableWeeklyGrowth, &S::disableWeeklyGrowth, {0x4c848e}},
        {"FixResourcesOverflow", kFixResourcesOverflow, &S::fixResourcesOverflow,
         {0x4e38a6, 0x4c7ead, 0x4cd43e, 0x5ed47b, 0x5ee360}},
        {"Hireable", kHireable, &S::hireable, {0x4d7bf0, 0x4a3d14}},
        // hero::checkLevel 0x4dab67 with the flag of newMap's processOnMapHeroes call 0x4bfcf7;
        // combatManager::initNonVisualVars 0x463976..0x463a64.
        {"FixPrimaryOverflow", kFixPrimaryOverflow, &S::fixPrimaryOverflow,
         {0x4a1d50, 0x4a2410, 0x4a35b0, 0x4a3ac0, 0x49e543, 0x4a2f92, 0x4a31d4, 0x4a786e, 0x4a4b7f, 0x49f8a2, 0x574157,
          0x5bdea0, 0x5bdf55, 0x5be143, 0x5be224, 0x4e2d73, 0x4e2dfe, 0x4dab67, 0x4bfcf7, 0x463976, 0x4639a4, 0x4639d2,
          0x4639fc, 0x463a2f, 0x463a64}},
        // game::nextPlayer 0x4c7196 is among the loaded fixes (its handler keeps the records whatever the option).
        {"MovementBugs", kMovementBugs, &S::movementBugs, {0x4e4d40, 0x4b2855, 0x573ed2, 0x480158, 0x4da26b}},
        {"AdmiralBugFix", kAdmiralBugFix, &S::admiralBugFix, {0x4a0cfb, 0x49e334}},
        {"NagaBank", kNagaBank, &S::nagaBank, {0x47a460}},
        {"Vanish", kVanish, &S::vanish, {0x4ac5f5}},
        {"Earthquake", kEarthquake, &S::earthquake, {0x465656}},
        {"EnchantersFix", kEnchantersFix, &S::enchantersFix, {0x447da5, 0x447e53}},
        {"AINecromancy", kAiNecromancy, &S::aiNecromancy, {0x426ee0, 0x426fe4}},
        {"FastBattleBugs", kFastBattleBugs, &S::fastBattleBugs, {0x425ad9, 0x4265af}},
        {"AICheats", kAiCheats, &S::aiCheats, {0x42b146, 0x43020e, 0x4b2991, 0x56b344}},
        // SoD_SP's naked stubs at chooseBallistaTarget 0x41e39e, 0x41e4da and keepAttack 0x46593e are its own direct
        // writes (no patcher injection): an option run writes them (InstallSodSpStubs(TurretStubs())).
        {"FixTurretBug", kFixTurretBug, &S::fixTurretBug, {}},
        // doWhirlpool's HiHook; the four stubs (armyGroup::swap 0x44aa4f, aiArrangeArmy 0x42d922, 0x42da39, 0x42dad9)
        // are SoD_SP's direct jumps under HD.TE's LoHooks: an option run writes them again
        // (InstallSodSpStubs(CreaturesOverflowStubs())).
        {"FixCreaturesOverflow", kFixCreaturesOverflow, &S::fixCreaturesOverflow, {0x4ac790}},
        // setupAndLoadObstacles' HiHook and drawFrame's two LoHooks.
        {"AnchorBug", kAnchorBug, &S::anchorBug, {0x465e70, 0x4941fe, 0x494523}},
        // castSpell's HiHook 0x5a0140 is a chain with HD_SOD's and HD.TE's links: keeping the injection would keep
        // theirs too, so an option run puts SoD_SP's link alone at the site (InstallSodSpCastSpellLink).
        {"AIMagicMirror", kAiMagicMirror, &S::aiMagicMirror, {}},
        // doVictory's LoHook 0x476e12 is among the loaded fixes (its handler runs the original pass with the byte 0).
        {"Development", kDevelopment, &S::development, {}},
    };
    return options;
}

// HD Mod's settings our mod has (the setting's name in sod.ini, our field) and their injections. HD installs them at
// start-up: an option run keeps the injections for 1 and undoes them for 0 (the copy's sod.ini has them on).
struct HdOptionInfo {
    const char* name;
    bool h3::mod::Options::Hd::*field;
    std::vector<uint32_t> injections;
};
inline const std::vector<HdOptionInfo>& PortedHdOptions() {
    using H = h3::mod::Options::Hd;
    static const std::vector<HdOptionInfo> options = {
        {"HD.Fix.Crit.RandHeroRandCreatures", &H::fixRandHeroRandCreatures, {0x4d91c0}},
        {"HD.Fix.Crit.Tavern.Rumors", &H::fixTavernRumours, {0x4ccc40}},
    };
    return options;
}

// The injections of SoD_SP's fixes without an option that the mod has (Options::SodSp::loaded): with ours loaded they
// stay in the image too. The monster growth in perWeek; the hiring bit in hero::placeInMap and the prison (Hireable's
// handler, which also acts in single player whatever the option); the movement records (h3/mod/sodsp_movement.h:
// hero::initialize, game::nextPlayer's refills and unowned heroes, the two stables). Block A1's combat fixes:
// considerSingleEnchantment's Clone test, newTurn in the wait phase (nextArmy's patch and newTurn's LoHook), getCommand's
// First Aid Tent and own stack, doVictory's pass (Development), handleCastWallSpell's Force Field cells (two patches and
// a LoHook); setupCombat's and checkWin's hooks only keep and reset SoD_SP's own state (no effect on the game).
inline const std::vector<uint32_t>& LoadedInjections() {
    static const std::vector<uint32_t> injections = {
        0x4c8872, 0x4d7bf0, 0x4a3d14, 0x4d91c5, 0x4c70b0, 0x4c7103, 0x4c717b, 0x4c7196, 0x4a5d32, 0x5bddde,
        0x43a2c0, 0x446bcd, 0x464df1, 0x476143, 0x47617b, 0x476e12, 0x5a365d, 0x5a36a5, 0x5a37b9, 0x463606, 0x475c51};
    return injections;
}


inline uint8_t* SodSpOption(int index) {
    HMODULE m = GetModuleHandleA("SoD_SP.dll");
    return m ? reinterpret_cast<uint8_t*>(m) + kSodSpOptions + index : nullptr;
}

// SoD_SP's naked stubs (re/notes/hd-sodsp-handlers.md "The naked stubs"): the exe site, the stub's offset in
// SoD_SP.dll, the offset of the dword holding the address the stub continues at and the length of the original
// instructions the stub stands for (it continues at site + length). SoD_SP writes `E9 rel32` at each site itself, so
// the sites are no injections of the stand. On the stand they are not in force: the turret stubs' jumps are absolute
// for SoD_SP's preferred base 0x10000000, which _HD3_.dll holds in the stand (the sites keep the file's bytes), and
// <HD+> = 1 puts HD.TE's LoHooks over the four FixCreaturesOverflow stubs (the stub then serves them in multiplayer
// only). The mod models SoD_SP without HD+, so an option run writes SoD_SP's jumps again (InstallSodSpStubs).
struct SodSpStub {
    uint32_t site, stub, back, length;
};
inline const std::vector<SodSpStub>& TurretStubs() {
    static const std::vector<SodSpStub> stubs = {
        {0x41e39e, 0x3f90, 0x65764, 8},  // chooseBallistaTarget: call computeDefenderDamageReduction; fdivr [ebp-8]
        {0x41e4da, 0x3fd0, 0x65760, 8},  // the same, the second scan
        {0x46593e, 0x4010, 0x65768, 8},  // keepAttack: the same on [ebp-0x2c]
    };
    return stubs;
}
inline const std::vector<SodSpStub>& CreaturesOverflowStubs() {
    static const std::vector<SodSpStub> stubs = {
        {0x44aa4f, 0xf020, 0x659bc, 16},  // armyGroup::swap: the moved count
        {0x42d922, 0xf080, 0x659c4, 11},  // aiArrangeArmy: the amount stored
        {0x42da39, 0xf0d0, 0x659b8, 5},   // aiArrangeArmy: read back (shooters)
        {0x42dad9, 0xf110, 0x659c0, 5},   // aiArrangeArmy: read back (the rest)
    };
    return stubs;
}
// What InstallSodSpStubs overwrote: the site's 5 bytes and the continuation dword.
struct SavedSite {
    uint32_t site;
    uint8_t bytes[5];
    uint32_t* back;
    uint32_t backValue;
};
inline void WriteCode(uint32_t site, const uint8_t* bytes) {
    uint8_t* p = reinterpret_cast<uint8_t*>(uintptr_t(site));
    DWORD old = 0;
    VirtualProtect(p, 5, PAGE_EXECUTE_READWRITE, &old);
    std::memcpy(p, bytes, 5);
    VirtualProtect(p, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), p, 5);
}
// Writes `E9 rel32` to SoD_SP's stub at each site and the stub's continuation (site + length) where SoD_SP's dword
// holds 0 (a dword holding another address: the site is skipped); `saved` gets what was there (RestoreStubs). Returns how many sites were written.
inline int InstallSodSpStubs(const std::vector<SodSpStub>& stubs, std::vector<SavedSite>* saved = nullptr) {
    HMODULE m = GetModuleHandleA("SoD_SP.dll");
    if (!m) return 0;
    const uintptr_t base = reinterpret_cast<uintptr_t>(m);
    int n = 0;
    for (const SodSpStub& s : stubs) {
        uint32_t* back = reinterpret_cast<uint32_t*>(base + s.back);
        if (*back != 0 && *back != s.site + s.length) continue;  // not this site's stub
        if (saved) {
            SavedSite v{s.site, {}, back, *back};
            std::memcpy(v.bytes, reinterpret_cast<const void*>(uintptr_t(s.site)), 5);
            saved->push_back(v);
        }
        *back = s.site + s.length;
        uint8_t jump[5] = {0xe9};
        const uint32_t rel = uint32_t(base + s.stub) - (s.site + 5);
        std::memcpy(jump + 1, &rel, 4);
        WriteCode(s.site, jump);
        ++n;
    }
    return n;
}
inline void RestoreStubs(const std::vector<SavedSite>& saved) {
    for (auto v = saved.rbegin(); v != saved.rend(); ++v) {
        WriteCode(v->site, v->bytes);
        *v->back = v->backValue;
    }
}

// The image's CRT rand state (_getptd()->_holdrand, +0x14; the ENG rand 0x61842c starts with the call to _getptd).
inline uint32_t ImageRandState() {
    constexpr uint32_t kRand = 0x61842c;
    const uint32_t getptd = kRand + 5 + *reinterpret_cast<const uint32_t*>(uintptr_t(kRand + 1));
    const uint8_t* ptd = reinterpret_cast<uint8_t* (*)()>(uintptr_t(getptd))();
    return *reinterpret_cast<const uint32_t*>(ptd + 0x14);
}

// SoD_SP's link of combatManager::castSpell's HiHook chain (0x5a0140; HD_SOD's and HD.TE's links stay undone, as the
// mod keeps them the original): a jump at the site to a thunk that calls SoD_SP's handler (+0xb0c0, stdcall (hook,
// this, six arguments)) with a stand-in hook object whose default function (vtable +0x2c, stdcall (hook)) is a bridge
// to the original - castSpell's first 5 bytes (push ebp; mov ebp, esp; push -1) and a jump back. With
// mod::SodSpRandFollowsGame the thunk first seeds SoD_SP's rand (its srand +0x4134b) with the image's rand state, as
// ours takes the game generator's at the same point.
struct CastSpellLink {
    uint8_t* code = nullptr;  // the thunk, then the bridge
    uint32_t object[1] = {};
    uint32_t vtable[16] = {};
    uint8_t saved[5] = {};
};
inline CastSpellLink& CastSpellLinkState() {
    static CastSpellLink link;
    return link;
}
inline void* __stdcall CastSpellDefault(void*) { return CastSpellLinkState().code + 32; }
inline void __cdecl SyncSodSpRand() {
    if (!h3::mod::SodSpRandFollowsGame()) return;
    HMODULE m = GetModuleHandleA("SoD_SP.dll");
    if (!m) return;
    reinterpret_cast<void(__cdecl*)(uint32_t)>(reinterpret_cast<uintptr_t>(m) + 0x4134b)(ImageRandState());
}
// Returns false without SoD_SP or when the site does not hold castSpell's original first bytes.
inline bool InstallSodSpCastSpellLink() {
    constexpr uint32_t kCastSpell = 0x5a0140;
    static const uint8_t kPrologue[5] = {0x55, 0x8b, 0xec, 0x6a, 0xff};
    HMODULE m = GetModuleHandleA("SoD_SP.dll");
    if (!m || std::memcmp(reinterpret_cast<const void*>(uintptr_t(kCastSpell)), kPrologue, 5) != 0) return false;
    CastSpellLink& l = CastSpellLinkState();
    if (!l.code)
        l.code = static_cast<uint8_t*>(VirtualAlloc(nullptr, 64, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!l.code) return false;
    l.vtable[0x2c / 4] = uint32_t(uintptr_t(&CastSpellDefault));
    l.object[0] = uint32_t(uintptr_t(l.vtable));
    uint8_t* p = l.code;
    auto put8 = [&](uint8_t v) { *p++ = v; };
    auto put32 = [&](uint32_t v) {
        std::memcpy(p, &v, 4);
        p += 4;
    };
    auto rel = [&](uint32_t to) { return to - (uint32_t(uintptr_t(p)) + 4); };
    put8(0x60);  // pushad
    put8(0x9c);  // pushfd
    put8(0xe8);  // call SyncSodSpRand
    put32(rel(uint32_t(uintptr_t(&SyncSodSpRand))));
    put8(0x9d);  // popfd
    put8(0x61);  // popad
    put8(0x58);  // pop eax: the return address
    put8(0x51);  // push ecx: this
    put8(0x68);  // push the hook object
    put32(uint32_t(uintptr_t(l.object)));
    put8(0x50);  // push eax
    put8(0xe9);  // jmp the handler
    put32(rel(uint32_t(reinterpret_cast<uintptr_t>(m)) + 0xb0c0));
    p = l.code + 32;  // the bridge
    for (uint8_t b : kPrologue) put8(b);
    put8(0xe9);
    put32(rel(kCastSpell + 5));
    FlushInstructionCache(GetCurrentProcess(), l.code, 64);
    std::memcpy(l.saved, reinterpret_cast<const void*>(uintptr_t(kCastSpell)), 5);
    uint8_t jump[5] = {0xe9};
    const uint32_t to = uint32_t(uintptr_t(l.code)) - (kCastSpell + 5);
    std::memcpy(jump + 1, &to, 4);
    WriteCode(kCastSpell, jump);
    return true;
}

constexpr uint32_t kRemoteOn = 0x69959c;    // g_remoteOn (ENG HD)
constexpr uint32_t kNetProtocol = 0x698a40; // g_mpNetProtocol: 3 hot seat
// game::isMultiplayer 0x4ce950 of the image: g_remoteOn or the hot seat protocol.
inline bool ImageIsMultiplayer() {
    return *reinterpret_cast<const uint32_t*>(uintptr_t(kRemoteOn)) != 0 ||
           *reinterpret_cast<const uint32_t*>(uintptr_t(kNetProtocol)) == 3;
}

// One state of the options under test (the others off) and the game mode.
struct SodSpState {
    bool disablePlague = false, disableDoubleGrowth = false, disableWeeklyGrowth = false;
    bool fixResourcesOverflow = false, hireable = false;
    bool hotSeat = false;  // game::isMultiplayer through the hot seat protocol (g_remoteOn stays 0)
    bool loaded = true;    // ours: SoD_SP's fixes without an option (off while the image runs as the original)

    std::string Describe() const {
        std::string s;
        auto add = [&](bool on, const char* name) {
            if (on) s += (s.empty() ? "" : " ") + std::string(name);
        };
        add(disablePlague, "DisablePlague");
        add(disableDoubleGrowth, "DisableDoubleGrowth");
        add(disableWeeklyGrowth, "DisableWeeklyGrowth");
        add(fixResourcesOverflow, "FixResourcesOverflow");
        add(hireable, "Hireable");
        add(hotSeat, "hot seat");
        return s.empty() ? "none" : s;
    }
};

// For the length of a test: SoD_SP's option bytes and the image's multiplayer globals are saved and restored, the
// mod's SoD_SP is loaded (its fixes without an option on, as in the image).
class SodSpRun {
public:
    SodSpRun() : base_(SodSpOption(0)) {
        if (!base_) return;
        for (int i = 0; i < kSodSpOptionCount; ++i) saved_[i] = base_[i];
        remote_ = *reinterpret_cast<uint32_t*>(uintptr_t(kRemoteOn));
        protocol_ = *reinterpret_cast<uint32_t*>(uintptr_t(kNetProtocol));
        Set({});
    }
    ~SodSpRun() {
        if (!base_) return;
        for (int i = 0; i < kSodSpOptionCount; ++i) base_[i] = saved_[i];
        *reinterpret_cast<uint32_t*>(uintptr_t(kRemoteOn)) = remote_;
        *reinterpret_cast<uint32_t*>(uintptr_t(kNetProtocol)) = protocol_;
        h3::mod::Current() = h3::mod::Options{};
        h3::mod::Multiplayer() = false;
    }
    SodSpRun(const SodSpRun&) = delete;
    SodSpRun& operator=(const SodSpRun&) = delete;
    bool Ok() const { return base_ != nullptr; }

    // Both sides: every SoD_SP option byte 0 but those of the state and OriginalRNG (1: the game's own rand(), not
    // HD+'s); the image's g_remoteOn 0 and the protocol 3 for the hot seat (else 0).
    void Set(const SodSpState& s) {
        for (int i = 0; i < kSodSpOptionCount; ++i) base_[i] = 0;
        base_[kOriginalRng] = 1;
        base_[kDisablePlague] = s.disablePlague;
        base_[kDisableDoubleGrowth] = s.disableDoubleGrowth;
        base_[kDisableWeeklyGrowth] = s.disableWeeklyGrowth;
        base_[kFixResourcesOverflow] = s.fixResourcesOverflow;
        base_[kHireable] = s.hireable;
        *reinterpret_cast<uint32_t*>(uintptr_t(kRemoteOn)) = 0;
        *reinterpret_cast<uint32_t*>(uintptr_t(kNetProtocol)) = s.hotSeat ? 3 : 0;
        SetOurs(s);
    }
    // Ours only (the image keeps what Set gave it).
    static void SetOurs(const SodSpState& s) {
        h3::mod::Options o;
        o.sodsp.loaded = s.loaded;
        o.sodsp.disablePlague = s.disablePlague;
        o.sodsp.disableDoubleGrowth = s.disableDoubleGrowth;
        o.sodsp.disableWeeklyGrowth = s.disableWeeklyGrowth;
        o.sodsp.fixResourcesOverflow = s.fixResourcesOverflow;
        o.sodsp.hireable = s.hireable;
        h3::mod::Current() = o;
        h3::mod::Multiplayer() = s.hotSeat;
    }

private:
    uint8_t* base_;
    uint8_t saved_[kSodSpOptionCount] = {};
    uint32_t remote_ = 0, protocol_ = 0;
};

}  // namespace hdopt
