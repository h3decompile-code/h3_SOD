#pragma once
// The HD stand's option switches: SoD_SP's [options] bytes in the loaded SoD_SP.dll and h3::mod's options set alike,
// and the game's multiplayer mode (game::isMultiplayer) on both sides.
#include <windows.h>

#include <cstdint>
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
    kSodSpOptionCount = 40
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
// hero::initialize, game::nextPlayer's refills and unowned heroes, the two stables).
inline const std::vector<uint32_t>& LoadedInjections() {
    static const std::vector<uint32_t> injections = {0x4c8872, 0x4d7bf0, 0x4a3d14, 0x4d91c5, 0x4c70b0,
                                                     0x4c7103, 0x4c717b, 0x4c7196, 0x4a5d32, 0x5bddde};
    return injections;
}

inline uint8_t* SodSpOption(int index) {
    HMODULE m = GetModuleHandleA("SoD_SP.dll");
    return m ? reinterpret_cast<uint8_t*>(m) + kSodSpOptions + index : nullptr;
}

constexpr uint32_t kRemoteOn = 0x69959c;    // g_remoteOn (ENG HD)
constexpr uint32_t kNetProtocol = 0x698a40; // g_mpNetProtocol: 3 hot seat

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
