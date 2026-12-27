// SoD_SP 1.19.3.15's map-start fixes (task A2, re/notes/hd-logic-specs.md section 3): helpers that the ported
// newMap / map readers call when SoD_SP is loaded (mod::SodSpLoaded(); none has an option byte).
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "h3/mod/options.h"
#include "h3/mod/sodsp_state.h"

namespace h3::mod {

// LoHook 0x4bfee3 (game::newMap +0x3b3, handler 0x10010170), a computer player after its personality roll: the map's
// AI tactic (mapInfo slot +0x04, the h3m byte sign-extended; -1 by the constructor) replaces the roll when non-zero,
// minus one, unclamped (-1 gives -2). The roll still draws.
inline int32_t SodSpMapAiType(int32_t rolled, int32_t tactic) { return tactic != 0 ? tactic - 1 : rolled; }

// HiHook 0x4b8150 (HeroExtra::reset entry, handler 0x100104f0): before the original reset of a hero setup (0x334
// bytes) its stale artifacts, backpack count, custom skills and spells of the previous game are cleared.
inline void SodSpClearHeroSetup(uint8_t* setup) {
    std::memset(setup + 0x68, 0xff, 0x300 - 0x68);  // the 83 type_artifact (worn and backpack)
    setup[0x300] = 0;                               // the backpack count
    std::memset(setup + 0x28, 0xff, 8);             // custom skill ids
    std::memset(setup + 0x30, 0, 8);                // their levels
    std::memset(setup + 0x320, 0, 12);              // the spell bitset (96 bits)
}

// LoHooks 0x574d5c / 0x574df2 (TSeerHut::read +0x37c / +0x412, handlers 0x1000ce10 / 0x1000cef0) when 48 or more huts
// were read (huts = the seer vector's size): the name table frees nothing for the original's loop; instead the names
// of huts B-1 .. B+m-2 are marked taken (B = huts / 48 * 48, m = huts % 48: one before the block, as the handler's
// `add eax, -2` reads), and the divisor is N - huts % 48.
constexpr size_t kSodSpSeerBlock = 48;
inline bool SodSpSeerBlock(size_t huts) { return huts >= kSodSpSeerBlock; }

// LoHooks 0x4c1313 / 0x4c140c (game::randomizeEvents +0x993 / +0xa8c, handler 0x10014d30): in single player a
// monolith or gate of subtype 8+ (WoG's) joins no teleport pool. Negative subtypes take the original path.
inline bool SodSpSkipWogMonolith(int16_t subtype, bool multiplayer) { return !multiplayer && subtype > 7; }

// HiHook 0x4c9c07 / LoHook 0x4c9700 (processRandomObjects' random relic, convertObject +0xb0; handlers 0x10010070 /
// 0x100100b0): a random relic that rolled an artifact id above 127 sets SoD_SP's flag (DAT_10069a48); the next
// artifact name convertObject formats takes it and gets the def `ava%04d.def` of id + 1, with the colors and shadow
// masks of that id's .msk (RefreshMapItemAppearance). Direct write 0x4c9662: convertObject reads the cell's object
// index unsigned (movsx -> movzx).
// SoD_SP's direct writes on the map reader (installers FUN_10010c10 / FUN_1000d0e0, always with the pack):
// readBlackBoxData +0x152 / readEventData +0x1ba 400 -> 0x400 boxes and events; readMonsterData +0x256 4000 -> 0x1000
// monster messages, +0x274 the message index `and 0xff` -> 0xfff (setup bits 19..30), +0x32e the "does not grow"
// store's keep mask 0x87fbffff -> 0xfffbffff (bits 27..30 kept).
struct SodSpMapLimits {
    int32_t blackBoxes;
    size_t monsterMessages;
    uint32_t monsterMessageMask;
    uint32_t monsterNoGrowKeep;
};
inline SodSpMapLimits MapReaderLimits() {
    if (SodSpLoaded()) return {0x400, 0x1000, 0xfff, 0xfffbffffu};
    return {400, 4000, 0xff, 0x87fbffffu};
}

inline uint8_t& SodSpRelicFlag() { return SodSpSessionState().relicFlag; }

// HiHook 0x4c2145 (game::loadMap +0x35 on NewSMapHeader::read, handler 0x10010010), SoD_SP.Development: the version
// already in the game's mapInfo before the read (the lobby's header) below 0x1c makes an RoE (0x0e) or AB (0x15) game.
inline int32_t SodSpDevelopmentMapKind(int32_t mapKind, int32_t previousVersion) {
    if (!Current().sodsp.development || previousVersion >= 0x1c) return mapKind;
    if (previousVersion == 0x0e) return 0;
    if (previousVersion == 0x15) return 1;
    return mapKind;
}

// LoHook 0x502b9c (NewfullMap::readHeroData +0x38c, handler 0x1001c390): a game whose map kind is 0x1f reads 19 worn
// slots for a map hero, whatever the header's version says. A new game's kind is 0, 1 or 2; a scenario started again
// takes the kind of the game being left, and that can come from a save's header with any number in it.
inline constexpr int32_t kSodSpMapKind = 0x1f;
inline bool SodSpAllWornSlots(int32_t mapKind) { return SodSpLoaded() && mapKind == kSodSpMapKind; }

// SoD_SP.Development's getNewHeroId reseed (HiHook 0x4bb2a0): GetTickCount() at the call. The host sets tickCount
// (the game: GetTickCount); the HD stand sets `fixed` so both sides seed alike. Neither set: 0.
struct SodSpHeroSeedSwitch {
    uint32_t (*tickCount)() = nullptr;
    bool fixed = false;
    uint32_t seed = 0;
};
inline SodSpHeroSeedSwitch& SodSpHeroSeed() {
    static SodSpHeroSeedSwitch s;
    return s;
}
inline uint32_t SodSpDevelopmentHeroSeed() {
    const SodSpHeroSeedSwitch& s = SodSpHeroSeed();
    if (s.fixed) return s.seed;
    return s.tickCount ? s.tickCount() : 0;
}

}  // namespace h3::mod
