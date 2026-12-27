#pragma once
// The per-session state of SoD_SP and HD outside the option bytes (re/notes/hd-logic-specs.md sections 3 and 6; the
// HD stand's tasks HD-S2 and HD-S3). Process-wide, like the DLLs' globals: SoD_SP keeps a map's option locks for the
// rest of the session (the decision of 2026-12-16), so nothing here is reset by leaving a game. The blocks that
// port the readers (A2: the map start, the save event; A3: EventBug; A6: HeroFusion; A7: the prison hero) use it; the
// HD stand sets it to the image's state per case (hdopt::SodSpGameState::SetOurs, hdopt::LobbyHeroes).
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "h3/mod/options.h"

namespace h3::mod {

// SodSpSession::features' indexes. 1: the map maker switched the cheat codes off (the hooks of
// checkCombatCheatCode and checkAdvCheatCode 0x402450).
inline constexpr size_t kFeatureNoCombatCheats = 1;
// 2: the adventure screen opens with a multiplayer game's plain menus (advManager::open's call 0x40755f) and the
// commands of the cheat menus are refused (handleAppSpecificMenuCommands 0x4f49e0).
inline constexpr size_t kFeatureNoCheatMenus = 2;
// 0: the hidden events (FindMe) are never shown. 10: Alt does not open the windows' exact numbers.
// 3: HD's invitation in the tavern is not offered (0x100180e0, 0x100181b0 around HD's window).
inline constexpr size_t kFeatureNoInvitation = 3;
// 4: the key Q in a battle (HD's quick finish) does nothing.
inline constexpr size_t kFeatureNoQuickFinish = 4;
inline constexpr size_t kFeatureNoFindMe = 0, kFeatureNoAltDetails = 10;
// 8: the quest log is the original's, not HD's (0x10018020 around HD's doQuestLog).
inline constexpr size_t kFeaturePlainQuestLog = 8;

// SoD_SP's search on the map (Ctrl + F; h3/adv/sodsp_find.h): its state 0x10065978..0x100659a8.
struct SodSpFind {
    bool everywhere = false;  // 0x10065978: the uncharted territory too
    bool browsing = false;    // 0x1006597c: the arrows go through what was found
    int32_t tellNone = -1;    // 0x10065984: a message when nothing is found (-1: the pack's default, on)
    int32_t type = -1;        // 0x10065988: the object type looked for
    int32_t subtype = -1;     // 0x10065990 (-1: any)
    int32_t chosen = -1;      // 0x1006598c: the picture's widget id
    int32_t count = 0;        // 0x10065994
    int32_t at = 0;           // 0x10065998: the one shown
    std::vector<uint32_t> found;  // 0x1006599c: packed points
    // FUN_10011cd0: the search is over; the two switches stay.
    void End() {
        browsing = false;
        type = subtype = chosen = -1;
        count = at = 0;
        found.clear();
    }
};

// SoD_SP.dll's globals of one session (1.19.3.x; DLL addresses for its preferred base 0x10000000).
struct SodSpSession {
    static constexpr int kOptionCount = 40, kFeatureCount = 11, kQuickSpellDwords = 30;
    static constexpr int kQuickSlotDwords = 3;  // spell, hex, stack
    static constexpr uint8_t kNotLocked = 2;
    // 0x100666b0: per option the map's lock (0 / 1 force the option byte, 2 leaves it); the save reset makes them 2.
    // None before the first game too (the installer 0x1001c840 sets them to 2).
    std::array<uint8_t, kOptionCount> locks = NoLocks();
    static constexpr std::array<uint8_t, kOptionCount> NoLocks() {
        std::array<uint8_t, kOptionCount> a{};
        for (size_t i = 0; i < a.size(); ++i) a[i] = kNotLocked;
        return a;
    }
    // 0x100666d8: the map maker's features of the blob (11 flags).
    std::array<uint8_t, kFeatureCount> features{};
    uint32_t experienceMarkers = 0;  // 0x10066678: bit 0 newMap's heroes, bit 1 the cheat, bit 2 the Tree of Knowledge
    // 0x1006578c: the hero whose event box is open without EventBug, -1 none (handleMapEvent's giveBlackBoxReward call
    // 0x4a0c1a; heroView's hook 0x4e1a70 makes him the current one).
    int32_t eventBugHero = -1;
    int32_t saveVersion = 0;         // 0x10066684: the SoD_SP event's version
    uint8_t extended = 0;            // 0x1006666e: the extended save format (header 0x1f, dword pool counts)
    // 0x10065900: the quick-spell slots (10 x {spell, hex, stack}, raw dwords; h3/ui/combat/sodsp_quick.h): none, no
    // cell and no stack in the DLL as loaded.
    std::array<int32_t, kQuickSpellDwords> quickSpells = NoQuickSpells();
    static constexpr std::array<int32_t, kQuickSpellDwords> NoQuickSpells() {
        std::array<int32_t, kQuickSpellDwords> q{};
        for (size_t i = 0; i < q.size(); ++i) q[i] = i % kQuickSlotDwords == kQuickSlotDwords - 1 ? 0 : -1;
        return q;
    }
    int32_t findMe = 0;              // 0x10065980: FindMe
    SodSpFind find;
    // HeroFusion's byte in the exe: the object traits' [212].blocksLanding (ENG [0x660428] + 0xd40), set from option
    // 37 when a game loads.
    uint8_t fusionTraits = 0;
    // 0x10069a48: a random relic rolled an artifact id above 127 (processRandomObjects' HiHook 0x4c9c07); the next
    // artifact convertObject names takes it (LoHook 0x4c9700). No reset clears it.
    uint8_t relicFlag = 0;
    // 0x10069a50..0x10069a7c: the map maker's blob between the map read and newMap (h3/mod/sodsp_blob.h): the
    // decoded block (the whole allocation; empty: none held), its size, and the offsets of the hero block (o3) and
    // of the object records (o4 + 4) with their count. No reset clears it; newMap's applier frees it.
    std::vector<uint8_t> blob;
    int32_t blobSize = 0, blobHeroesAt = 0, blobRecordsAt = 0, blobRecords = 0;
    // The port's bookkeeping (no SoD_SP global): game::save's hook appends its event to the live game's timed events,
    // where it stays until the next save drops it or another game replaces the list (the first extended save appends
    // without a drop, so two can stay); ours saves a copy, so the texts of those events are kept here and put back at
    // the end of the list before the next save decides (SodSpPrepareSave), with whether a save dropped the list's own
    // last event (the map's or the loaded save's SoD_SP event).
    std::vector<std::string> liveEvents;
    bool liveDropped = false;
};
inline SodSpSession& SodSpSessionState() {
    static SodSpSession s;
    return s;
}
// Whether SoD_SP is on and the map maker set the feature.
inline bool SodSpFeature(size_t index) { return SodSpLoaded() && SodSpSessionState().features[index] != 0; }
// Whether the adventure screen opens with the plain menus (0x6e / 0x70): SoD_SP's HiHook 0x40755f on isMultiplayer.
inline bool PlainMenus(bool multiplayer) { return multiplayer || SodSpFeature(kFeatureNoCheatMenus); }
// The resets: LoHook 0x4f051b (oldmain's stopAllSamples once the adventure loop ended, FUN_1000da40: also the extended
// flag) and the entries of game::newMap 0x4bfb30 / game::loadGame 0x4beff0 (FUN_1000dee0 / FUN_1000e020: also FindMe).
// Neither restores the option bytes a lock changed.
// A new live game (its own event list): SoD_SP's save hook changes the live game's events, which ours models in the
// session (liveEvents, liveDropped). The diff tests save one state after another, each a new game.
inline void SodSpNewLiveGame(SodSpSession& s) {
    s.liveEvents.clear();
    s.liveDropped = false;
}

inline void SodSpResetOnGameEnd(SodSpSession& s) {
    s.features.fill(0);
    s.locks.fill(SodSpSession::kNotLocked);
    s.extended = 0;
    s.saveVersion = 0;
}
inline void SodSpResetOnGameStart(SodSpSession& s) {
    s.locks.fill(SodSpSession::kNotLocked);
    s.features.fill(0);
    s.saveVersion = 0;
    s.findMe = 0;
    s.liveEvents.clear();  // the map's or the save's events replace the list
    s.liveDropped = false;
    // HeroFusion's traits byte from option 37 (0x100666ad), before the map's or the save's locks change the option.
    s.fusionTraits = Current().sodsp.heroFusion ? 1 : 0;
    s.find.End();
}

// Test switch (the HD stand): SoD_SP's rand state at game::save. When set, our game::save starts with SoD_SP's rand at
// this seed (SodSpBeginSave), as the stand seeds the image's SoD_SP before its game::save, so the save event's noise
// (53+ draws per save) is drawn alike. Unset (the game): SoD_SP's rand goes on from where it is.
struct SodSpSaveSeedSwitch {
    bool set = false;
    uint32_t seed = 0;
};
inline SodSpSaveSeedSwitch& SodSpSaveSeed() {
    static SodSpSaveSeedSwitch s;
    return s;
}
inline void SodSpBeginSave() {
    if (SodSpSaveSeed().set) SodSpRandState() = SodSpSaveSeed().seed;
}

// HD.Fix.RMG.StartingHeroInPrison's lobby record (HD_SOD.dll's static int32[8] +0x116ac4): per seat position the
// starting hero chosen in the lobby (-1: random, nothing excluded), written by the lobby's random-map request
// (TSingleSelectionWindow::generateRandomMap's seat loop) and read when the generator starts. Zero until the lobby
// writes it (hero 0 then counts as chosen), never reset.
inline constexpr int kRmgLobbySeats = 8;
inline std::array<int32_t, kRmgLobbySeats>& RmgLobbyHeroes() {
    static std::array<int32_t, kRmgLobbySeats> heroes{};
    return heroes;
}

}  // namespace h3::mod
