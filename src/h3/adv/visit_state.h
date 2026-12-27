#pragma once
// The game state the visits of the adventure map's objects use (h3/adv/object_visit.h) that the rest of the game
// model does not hold yet: game::NewMapGame::visits.
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "h3/game/game_ids.h"

namespace h3::adv {

struct VisitState {
    static constexpr int kKeymasterColours = game::kPlayerCount;  // keymaster / border guard / gate colours (subtypes)
    static constexpr int kCartographerKinds = 3;                  // water, land, underground
    static constexpr int kObeliskCount = 48;

    std::array<uint8_t, 32> infoFlags{};   // game+0x4e344: per InfoFlag kind, the players that visited (setInfoFlag)
    std::array<uint8_t, kKeymasterColours> keymasters{};  // game+0x4e364: per keymaster colour, the players that visited
    // game+0x4e36c: per cartographer subtype, makeTerrainVisible's mask (game::game: water 0x100, land 0xbf,
    // underground 0x40).
    std::array<uint16_t, kCartographerKinds> cartographerMasks{0x100, 0xbf, 0x40};
    std::array<uint8_t, kCartographerKinds> cartographers{};  // game+0x4e372: per cartographer subtype, the players that bought
    // game+0x4e375..+0x4e377, the padding before the sign vector: the game constructor never writes it (the object's
    // allocation at startup: 0), only a keymaster colour 17..19 does (KeymasterBytePtr). Not saved.
    std::array<uint8_t, 3> padding4e375{};
    // game+0x4e379..+0x4e37b: the padding after the sign vector's allocator byte (game+0x4e378): no code addresses it,
    // only a keymaster colour 21..23 (KeymasterBytePtr; 0 as allocated). Not saved.
    std::array<uint8_t, 3> paddingSigns{};
    std::array<uint8_t, kObeliskCount> obelisks{};  // game+0x4e3e9: per obelisk, the players that visited
    // HD+'s own (no field of the game): per university, the players that visited it; in the tail of its saved games
    // (h3/save/hd_tail.h).
    std::vector<uint8_t> universities;
    struct Player {                        // playerData (game+0x20ad0 + p·0x168)
        uint32_t gardens = 0;              // +0xb8: the mystical gardens visited (by the cell's id)
        uint32_t springs = 0;              // +0xbc: the magic springs
        uint32_t corpses = 0;              // +0xc0: the corpses
        uint32_t leanTos = 0;              // +0xc4: the lean-tos
        int8_t extraPieces = 0;            // +0x38: the puzzle pieces won (the seer huts' rewards)
        uint32_t puzzleGuess = 0xffffffffu;  // +0x39: the AI's guess of the grail (computeUALoc), type_point
    };
    std::array<Player, game::kPlayerCount> players{};
    uint64_t puzzleRemoved = 0;            // g_puzzlePiecesRemoved 0x6976e8 (ENG 0x697738): bitset<48>
};

// The byte at game+0x4e364 + colour, as an unchecked keymaster colour (a cell's subtype) reads or writes it: 0..7
// the keymasters, 8..13 the cartographer masks (little-endian), 14..16 the cartographers, 17..19 the padding before the
// sign vector, 21..23 the padding after its allocator byte (border gates of subtype 22 on extended-editor maps such as
// Astralium). nullptr for 20 (the allocator byte: VC6's vector constructor may copy an uninitialized temporary's byte
// there, not proven), further on (the vector's heap pointers) or below 0.
inline uint8_t* KeymasterBytePtr(VisitState& v, int32_t colour) {
    if (colour < 0) return nullptr;
    constexpr int kMasks = VisitState::kKeymasterColours;                        // 8: the first byte of the masks
    constexpr int kCartographers = kMasks + 2 * VisitState::kCartographerKinds;  // 14
    constexpr int kPadding = kCartographers + VisitState::kCartographerKinds;    // 17
    if (colour < kMasks) return &v.keymasters[size_t(colour)];
    if (colour < kCartographers) return reinterpret_cast<uint8_t*>(v.cartographerMasks.data()) + (colour - kMasks);
    if (colour < kPadding) return &v.cartographers[size_t(colour - kCartographers)];
    if (colour < 20) return &v.padding4e375[size_t(colour - kPadding)];
    if (colour >= 21 && colour < 24) return &v.paddingSigns[size_t(colour - 21)];
    return nullptr;
}
inline std::optional<uint8_t> KeymasterByte(const VisitState& v, int32_t colour) {
    const uint8_t* p = KeymasterBytePtr(const_cast<VisitState&>(v), colour);
    if (!p) return std::nullopt;
    return *p;
}

}  // namespace h3::adv
