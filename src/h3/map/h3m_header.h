#pragma once
// .h3m map header: NewSMapHeader::read 0x4c4050 (0x4c4150) with readMapPlayerSlot 0x4c3bb0 (0x4c3cb0),
// readVictoryCondition 0x4c2ec0 (0x4c2fc0), readLossCondition 0x4c3940 (0x4c3a40) and the part of
// game::validateVictoryLossConditions 0x4bf440 (0x4bf540) that runs with full = false. All checked against the
// instructions; spec — re/notes/h3m.md §2.
//
// The header is kept as the byte image of NewSMapHeader (0x304 bytes, H3API H3MapInfo) plus the C++ containers that the
// original keeps inside it (VC6 vector/map/string), so that unchecked byte reads, bit fields and the strcpy overflow of a
// player slot's hero name land on the same bytes as in the original. The container regions of the image are unused.
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "h3/map/h3m_io.h"

namespace h3::map {

constexpr int kVersionRoE = 0x0E, kVersionAB = 0x15, kVersionSoD = 0x1C;
constexpr size_t kHeaderSize = 0x304;
constexpr size_t kSlotOffset = 0xA0, kSlotSize = 0x44;

struct HeroIdentity {  // type_map_hero_identity (0x14)
    int32_t id = -1;
    std::string name;
};

struct CustomHero {  // type_map_hero_info 0x4c4980 (0x4c4a80)
    int32_t portrait = -1;
    std::string name;
    uint8_t players = 0;  // bitset<8>
};

struct MapHeader {
    MapHeader();  // NewSMapHeader() 0x45a480 on zeroed memory (fields the constructor does not touch are 0)

    std::array<uint8_t, kHeaderSize> raw{};
    std::vector<int32_t> placeholders;                // +0x20
    std::array<std::vector<HeroIdentity>, 8> slotHeroes;  // +0xA0 + 0x44*i + 0x34
    std::map<int32_t, CustomHero> customHeroes;       // +0x2C0
    std::string name, description;                    // +0x2D0, +0x2E0

    uint8_t U8(size_t off) const { return raw[off]; }
    uint16_t U16(size_t off) const { return uint16_t(raw[off] | raw[off + 1] << 8); }
    int32_t I32(size_t off) const {
        return int32_t(uint32_t(raw[off]) | uint32_t(raw[off + 1]) << 8 | uint32_t(raw[off + 2]) << 16 |
                       uint32_t(raw[off + 3]) << 24);
    }
    void SetU8(size_t off, uint8_t v) { raw[off] = v; }
    void SetU16(size_t off, uint16_t v) { raw[off] = uint8_t(v); raw[off + 1] = uint8_t(v >> 8); }
    void SetI32(size_t off, int32_t v) {
        for (int k = 0; k < 4; ++k) raw[off + size_t(k)] = uint8_t(uint32_t(v) >> (8 * k));
    }

    int32_t Version() const { return I32(0x00); }
    int32_t Size() const { return I32(0x18); }
    bool HasUnderground() const { return U8(0x1C) != 0; }
    uint8_t VictoryType() const { return U8(0x30); }
    uint8_t LossType() const { return U8(0x7C); }
    bool HeroAllowed(int hero) const { return (raw[0x2F0 + size_t(hero >> 3)] >> (hero & 7)) & 1; }
};

// What the original takes from the game state while reading the header.
struct HeaderReadContext {
    int campaignMapArg = 0;          // second argument of read: map index within the campaign
    bool campaign = false;           // u8 [0x69779c]
    int32_t bigCampaignIndex = 0;    // pH3Main+0x1f45c
    int8_t campaignMapIndex = 0;     // pH3Main+0x1f45a (used by validateVictoryLossConditions)
    std::array<uint8_t, 8> isDead{};  // pH3Main+0x1f636
    uint8_t contextFeatures = 0xF;   // g_gameContextFeatures[resource mode] (bitset<4>: bit 1 — AB present)
    std::string oldFormatText;       // genrltxt.txt line 431 ("Old map format")
    // Initial bytes of the stack slots that readMapPlayerSlot reuses for unchecked byte reads (its file-pointer
    // argument); they only matter when such a read fails.
    uint32_t filePointer = 0;
    // readVictoryCondition ends with g_game->validateVictoryLossConditions(0) (GOG 0x4c354d): it rewrites the GAME's
    // header (its own victory type, with the campaign and dead players above), not the header being read (GF-IO-15).
    // readsGameHeader: the header being read is the game's (loadMap, initNewGame), so it is the one validated.
    // Otherwise gameHeader is validated (the game's header, when the caller has a game), and the read header keeps
    // the file's byte.
    bool readsGameHeader = true;
    MapHeader* gameHeader = nullptr;
};

// A hero placeholder count above this may make the original's vector growth run out of heap and fault (see
// ReadMapHeader; host-dependent up to 2^28, always past it); ReadMapHeader refuses it with kHeaderRefused.
constexpr uint32_t kPlaceholderGrowthLimit = 0x1000000;
// A length-prefixed string of the header (a player slot's hero names, a customized hero's name) longer than this is
// refused as unsafe: the original's resize takes that many bytes from the 32-bit heap, and a later allocation of the
// read then fails or not with the process's heap (a 160 MB name in a hex-edited header made the image's next
// allocation throw: terminate, abort; Diff_H3m_HeaderHacked, H3_FULL).
constexpr uint32_t kHeaderStringLimit = 0x1000000;
constexpr int kHeaderRefused = -2;
// Refused where the original's behaviour is undefined: a length-prefixed string longer than the reader's limit (the
// original zero-fills that many bytes into what its allocation gave: GOG 0x485e31 faults or overwrites its heap), a
// player slot's hero list beyond 0x10000 entries, a slot name past its buffer. A test must not run the image there.
constexpr int kHeaderRefusedUnsafe = -3;

// NewSMapHeader::read GOG 0x4c4390: 0 or -1 (as the original; the header then stays partially filled), or
// kHeaderRefused where the original faults (callers that test for < 0 treat it as a failed read).
int ReadMapHeader(MapFile& f, MapHeader& h, const HeaderReadContext& ctx);

// game::validateVictoryLossConditions(false) as applied while reading (on pH3Main->mapInfo).
void ValidateVictoryOnRead(MapHeader& h, const HeaderReadContext& ctx);

}  // namespace h3::map
