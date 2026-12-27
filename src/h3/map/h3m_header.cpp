#include "h3/map/h3m_header.h"

#include <algorithm>
#include <cstring>

#include "h3/map/map_ids.h"
#include "h3/mod/options.h"

namespace h3::map {

MapHeader::MapHeader() {
    raw[0x30] = 0xFF;  // victory type
    raw[0x78] = 0;
    raw[0x79] = 0xFF;
    raw[0x7C] = 0xFF;  // loss type
    raw[0x9E] = 0;
    raw[0x9F] = 0xFF;
    for (size_t i = 0; i < size_t(game::kPlayerCount); ++i) {  // TPlayerSlotAttributes() 0x45a630
        const size_t s = kSlotOffset + kSlotSize * i;
        SetI32(s + 0x04, -1);
        SetI32(s + 0x1C, -1);
        SetI32(s + 0x20, -1);
    }
}

namespace {

// Bytes of a 32-bit stack slot (an argument the original reuses as a scratch buffer for unchecked reads).
struct Slot4 {
    uint8_t b[4];
    explicit Slot4(uint32_t v) { std::memcpy(b, &v, 4); }
    int32_t I32() const { int32_t v; std::memcpy(&v, b, 4); return v; }
    uint16_t U16Hi() const { return uint16_t(b[kHighWord] | b[kTopByte] << 8); }
};

int32_t Hero(uint8_t b, int32_t version) {
    if (b == 0xFF) return -1;
    if (version == kVersionRoE && b == kRoeByteCatherine) return kHeroCatherine;
    if (version == kVersionRoE && b == kRoeByteGeneralKendal) return kHeroGeneralKendal;
    return b;
}

// readMapPlayerSlot 0x4c3bb0. Unchecked byte reads go to the bytes of its own arguments: [EBP+0xb] (top byte of the
// file pointer), [EBP+0xa..0xb] for the u16, [EBP+8] (bottom byte) for hero numbers, [EBP+0xc] (version) for the
// placeholder power and count.
bool ReadPlayerSlot(MapFile& f, MapHeader& h, size_t i, const HeaderReadContext& ctx) {
    const size_t s = kSlotOffset + kSlotSize * i;
    const int32_t version = h.Version();
    Slot4 a8{ctx.filePointer}, aC{uint32_t(version)};
    f.Read(&a8.b[kTopByte], 1);
    h.SetU8(s + 0x00, a8.b[kTopByte] != 0);
    f.Read(&a8.b[kTopByte], 1);
    h.SetU8(s + 0x01, a8.b[kTopByte] != 0);
    f.Read(&a8.b[kTopByte], 1);
    h.SetI32(s + 0x04, int8_t(a8.b[kTopByte]));
    if (version == kVersionRoE) {
        f.Read(&a8.b[kTopByte], 1);
        h.SetU16(s + 0x08, a8.b[kTopByte]);
    } else {
        if (version != kVersionAB) f.Read(&a8.b[kTopByte], 1);  // SoD: a byte that is read and dropped
        f.Read(&a8.b[kHighWord], 2);
        h.SetU16(s + 0x08, a8.U16Hi());
    }
    f.Read(&a8.b[kTopByte], 1);
    h.SetU8(s + 0x0A, a8.b[kTopByte] != 0);
    if (h.U8(s + 0x0A)) h.SetU8(s + 0x09, uint8_t(h.U8(s + 0x09) | 1));
    if (!(ctx.contextFeatures & 2)) h.SetU16(s + 0x08, uint16_t(h.U16(s + 0x08) & 0xFEFF));
    f.Read(&a8.b[kTopByte], 1);
    h.SetU8(s + 0x0C, a8.b[kTopByte] != 0);
    h.SetI32(s + 0x10, -1);
    if (!h.U8(s + 0x0C)) {
        h.SetU8(s + 0x0B, 0);
    } else {
        if (version == kVersionRoE) {
            h.SetU8(s + 0x0B, 1);
        } else {
            f.Read(&a8.b[kTopByte], 1);
            h.SetU8(s + 0x0B, a8.b[kTopByte] != 0);
            f.Read(&a8.b[kTopByte], 1);
            h.SetI32(s + 0x10, int8_t(a8.b[kTopByte]));
        }
        f.Read(&a8.b[kTopByte], 1);
        h.SetU16(s + 0x14, uint16_t((h.U16(s + 0x14) & ~0x3FF) | a8.b[kTopByte]));
        f.Read(&a8.b[kTopByte], 1);
        h.SetU16(s + 0x16, uint16_t((h.U16(s + 0x16) & ~0x3FF) | a8.b[kTopByte]));
        f.Read(&a8.b[kTopByte], 1);
        h.SetU16(s + 0x16, uint16_t((h.U16(s + 0x16) & 0xC3FF) | (a8.b[kTopByte] & 0xF) << 10));
    }
    f.Read(&h.raw[s + 0x18], 1);
    f.Read(&a8.b[kBottomByte], 1);
    const int32_t hero = Hero(a8.b[kBottomByte], version);
    h.SetI32(s + 0x1C, hero);
    h.SetI32(s + 0x30, 0);
    if (hero != -1) {
        f.Read(&a8.b[kBottomByte], 1);
        h.SetI32(s + 0x20, Hero(a8.b[kBottomByte], version));
        std::string name;
        if (!ReadLengthPrefixedString(f, name, kHeaderStringLimit)) return false;
        const size_t n = std::strlen(name.c_str());
        // strcpy into the 12-byte name at +0x24 with no limit: 12..19 characters overwrite m_defaultPlaceholders
        // (+0x30..+0x37, modelled in raw). GF-IO-04a: exactly 20 write only the terminator into the low byte of
        // m_heroes' begin pointer (+0x38), which changes nothing while the vector never held anything (NULL: a fresh
        // header; capacity 0 here); a vector that held heroes has a heap pointer there, and 21+ characters put a
        // name byte into it - clear() below then erases from a corrupt pointer: refused.
        if (n > 0x14 || (n == 0x14 && h.slotHeroes[i].capacity() != 0)) return false;
        std::memcpy(&h.raw[s + 0x24], name.c_str(), n + 1);
    } else {
        h.SetI32(s + 0x20, -1);
        h.SetU8(s + 0x24, 0);
    }
    std::vector<HeroIdentity>& heroes = h.slotHeroes[i];
    heroes.clear();
    // [EBP+8] = vector::erase(begin, end), i.e. begin: NULL for a vector that never held anything, otherwise a heap
    // pointer (only matters if a later hero byte read fails).
    a8 = Slot4{0};
    if (version == kVersionRoE) return true;
    f.Read(&aC.b[kBottomByte], 1);
    h.SetI32(s + 0x30, aC.b[kBottomByte]);
    f.Read(&aC.b[kBottomByte], 4);  // on failure: power byte + upper bytes of the version
    const uint32_t count = uint32_t(aC.I32());
    // GF-IO-04b: m_heroes.resize(count) (0x14-byte elements), then count reads of a hero byte and a string; past the
    // file's end every read fails quietly (the byte stays in [EBP+8], the string empty), so any count the heap gives
    // loads. Above that (and the wrapping sizes of 0x80000000 and more) host-dependent: refused.
    constexpr uint64_t kImageSlotHeroSize = 0x14;
    if (!HostAllocates(count, kImageSlotHeroSize)) return false;
    heroes.resize(count);
    if (int32_t(count) > 0)
        for (uint32_t k = 0; k < count; ++k) {
            f.Read(&a8.b[kBottomByte], 1);
            heroes[k].id = a8.b[kBottomByte] == 0xFF ? -1 : a8.b[kBottomByte];
            if (!ReadLengthPrefixedString(f, heroes[k].name, kHeaderStringLimit)) return false;
        }
    return true;
}

// readVictoryCondition 0x4c2ec0: the type argument's slot ([EBP+8], top bytes from the caller's uninitialized
// local — 0 here) and the file pointer's top byte ([EBP+0xf]) are the scratch bytes.
void ReadVictory(MapFile& f, MapHeader& h, uint8_t type, const HeaderReadContext& ctx) {
    Slot4 a8{type}, aC{ctx.filePointer};
    const bool roe = h.Version() == kVersionRoE;
    f.Read(&aC.b[kTopByte], 1);
    h.SetU8(0x31, aC.b[kTopByte] != 0);
    f.Read(&aC.b[kTopByte], 1);
    h.SetU8(0x32, aC.b[kTopByte] != 0);
    auto byte = [&]() { f.Read(&a8.b[kBottomByte], 1); return int32_t(a8.b[kBottomByte]); };
    auto i16OrByte = [&]() {
        if (roe) return byte();
        f.Read(&a8.b[kHighWord], 2);
        return int32_t(int16_t(a8.U16Hi()));
    };
    auto dword = [&]() { f.Read(a8.b, 4); return a8.I32(); };
    auto xyz = [&](size_t off, bool ffIsMinus1) {
        for (size_t k = 0; k < 3; ++k) {
            const int32_t v = byte();
            h.SetI32(off + 4 * k, ffIsMinus1 && v == 0xFF ? -1 : v);
        }
    };
    switch (int8_t(type)) {
    case kVictoryArtifact: h.SetI32(0x34, i16OrByte()); break;
    case kVictoryCreatures:
        h.SetI32(0x38, i16OrByte());
        h.SetI32(0x3C, dword());
        break;
    case kVictoryResources:
        f.Read(&a8.b[kTopByte], 1);
        h.SetI32(0x40, int8_t(a8.b[kTopByte]));
        h.SetI32(0x44, dword());
        break;
    case kVictoryUpgradeTown:
        xyz(0x48, false);
        f.Read(&a8.b[kTopByte], 1);
        h.SetU8(0x54, a8.b[kTopByte]);
        f.Read(&a8.b[kTopByte], 1);
        h.SetU8(0x55, a8.b[kTopByte]);
        break;
    case kVictoryGrail: xyz(0x48, true); break;
    case kVictoryDefeatHero: xyz(0x58, false); break;
    case kVictoryCaptureTown: xyz(0x48, false); break;
    case kVictoryDefeatMonster: xyz(0x68, false); break;
    case kVictoryTransportArtifact:
        h.SetI32(0x34, byte());
        xyz(0x48, false);
        break;
    case kVictorySurvive: h.SetI32(0x74, dword()); break;
    default: break;  // flag dwellings / mines, all monsters and the rest carry no data
    }
    if (ctx.readsGameHeader) ValidateVictoryOnRead(h, ctx);
    else if (ctx.gameHeader) ValidateVictoryOnRead(*ctx.gameHeader, ctx);
}

// readLossCondition 0x4c3940: coordinates go through the file pointer's bottom byte ([EBP+0xc]).
int ReadLoss(MapFile& f, MapHeader& h, uint8_t type, const HeaderReadContext& ctx) {
    Slot4 a8{type}, aC{ctx.filePointer};
    auto xyz = [&](size_t off) {
        for (size_t k = 0; k < 3; ++k) {
            f.Read(&aC.b[kBottomByte], 1);
            h.SetI32(off + 4 * k, aC.b[kBottomByte]);
        }
    };
    switch (int8_t(type)) {
    case kLossTown: xyz(0x80); break;
    case kLossHero: xyz(0x8C); break;
    case kLossTime:
        if (uint32_t(f.Read(&a8.b[kHighWord], 2)) < 2) return -1;
        h.SetU16(0x9C, a8.U16Hi());
        break;
    default: break;
    }
    return 0;
}

}  // namespace

void ValidateVictoryOnRead(MapHeader& h, const HeaderReadContext& ctx) {
    // Inlined here: game::validateVictoryLossConditions GOG 0x4bf780 (its checkMapLocations = 0 part, on the game's header)
    const uint8_t type = h.U8(0x30);
    if (type == kVictoryArtifact || type == kVictoryGrail || type == kVictoryTransportArtifact) {
        int alive = 0;
        for (uint8_t d : ctx.isDead) alive += d == 0;
        const int idx = ctx.campaignMapIndex;
        bool allow = true;
        if (alive == 1) {
            allow = false;
        } else if (ctx.campaign) {
            switch (ctx.bigCampaignIndex) {
            case 3:
            case 5: allow = idx != 0; break;
            case 2: allow = idx != 1; break;
            case 8: allow = idx != 2; break;
            case 7: allow = !(idx == 1 || idx == 3 || idx == 6); break;
            case 15:
            case 16: allow = !(idx == 1 || idx == 2 || idx == 3); break;
            case 18: allow = !(idx == 1 || idx == 8 || idx == 9); break;
            case 14: allow = !(idx == 2 || idx == 3 || idx == 4); break;
            default: break;
            }
        }
        h.SetU8(0x31, allow ? 1 : 0);
    }
    if (type == kVictoryDefeatHero) h.SetU8(0x31, 1);
}

int ReadMapHeader(MapFile& f, MapHeader& h, const HeaderReadContext& ctx) {
    h.name.clear();
    h.description.clear();
    auto failed = [](int r, uint32_t n) { return uint32_t(r) < n; };  // CMP EAX,n; JNC — -1 passes
    if (failed(f.Read(&h.raw[0x00], 4), 4)) return -1;
    const int32_t version = h.Version();
    const int32_t edition = mod::SodSpEditionVersion(version);  // SoD_SP: 0x1f read as SoD, kept 0x1f
    if (edition != kVersionSoD && edition != kVersionRoE && edition != kVersionAB) {
        h.name = ctx.oldFormatText;
        return -1;
    }
    uint8_t b0d = 0, b1a = 0, b19 = 0;  // stack locals (uninitialized in the original)
    if (failed(f.Read(&b0d, 1), 1)) return -1;
    h.SetU8(0x04, b0d != 0);
    if (failed(f.Read(&h.raw[0x18], 4), 4)) return -1;
    if (failed(f.Read(&b0d, 1), 1)) return -1;
    h.SetU8(0x1C, b0d != 0);
    if (ReadString(f, h.name) < 0) return -1;
    if (ReadString(f, h.description) < 0) return -1;
    if (failed(f.Read(&b1a, 1), 1)) return -1;
    h.SetU8(0x05, b1a);
    if (version != kVersionRoE) {
        f.Read(&b19, 1);
        h.SetU8(0x0B, b19);
    } else {
        h.SetU8(0x0B, 0);
    }
    h.SetU8(0x08, 0);
    h.SetU8(0x07, 0);
    h.SetU8(0x06, 0);
    for (size_t i = 0; i < size_t(game::kPlayerCount); ++i) {
        if (!ReadPlayerSlot(f, h, i, ctx)) return kHeaderRefusedUnsafe;  // undefined behaviour in the original
        const size_t s = kSlotOffset + kSlotSize * i;
        const bool human = h.U8(s) != 0, computer = h.U8(s + 1) != 0;
        if (human) {
            if (!computer) h.SetU8(0x07, uint8_t(h.U8(0x07) + 1));
            h.SetU8(0x08, uint8_t(h.U8(0x08) + 1));
        }
        if (computer || human) h.SetU8(0x06, uint8_t(h.U8(0x06) + 1));
    }
    if (h.U8(0x07) == 0) h.SetU8(0x07, 1);

    uint8_t t20 = 0;  // [EBP-0x20]
    if (failed(f.Read(&t20, 1), 1)) return -1;
    h.SetU8(0x30, t20);
    h.SetU8(0x78, 0);
    h.SetU8(0x79, 0xFF);
    if (t20 != 0xFF) ReadVictory(f, h, t20, ctx);
    if (ctx.campaign) {
        if (ctx.bigCampaignIndex == 10 && ctx.campaignMapArg == 2) {
            h.SetU8(0x30, kVictoryAllMonsters);
            h.SetU8(0x31, 0);
        } else if (ctx.bigCampaignIndex == 11 && ctx.campaignMapArg == 2) {
            h.SetU8(0x30, kVictorySurvive);
            h.SetI32(0x74, 0x70);
        } else if (ctx.bigCampaignIndex == 12 && ctx.campaignMapArg == 0) {
            h.SetU8(0x30, kVictoryAllMonsters);
            h.SetU8(0x31, 1);
        }
    }
    if (failed(f.Read(&t20, 1), 1)) return -1;
    h.SetU8(0x9E, 0);
    h.SetU8(0x7C, t20);
    h.SetU8(0x9F, 0xFF);
    if (t20 != 0xFF) ReadLoss(f, h, t20, ctx);  // result ignored
    if (failed(f.Read(&t20, 1), 1)) return -1;
    h.SetU8(0x0C, t20);
    if (t20) {
        if (failed(f.Read(&h.raw[0x0D], game::kPlayerCount), game::kPlayerCount)) return -1;
    } else {
        for (uint8_t i = 0; i < game::kPlayerCount; ++i) h.SetU8(0x0D + i, i);
    }

    // Allowed heroes (bitset<156> at +0x2F0).
    if (version == kVersionRoE) {
        for (size_t k = 0x2F0; k < 0x304; ++k) h.raw[k] = 0;
        uint8_t buf[kRoeHeroBits / 8] = {};  // stack buffer: stale bytes in the original if the read is short
        f.Read(buf, kRoeHeroBits / 8);
        for (int i = 0; i < kRoeHeroBits; ++i)
            if (buf[i >> 3] >> (i & 7) & 1) h.raw[0x2F0 + size_t(i >> 3)] |= uint8_t(1 << (i & 7));
        if (!ctx.campaign)
            for (int i = kRoeHeroBits; i <= kLastConfluxHero; ++i) h.raw[0x2F0 + size_t(i >> 3)] |= uint8_t(1 << (i & 7));
    } else {
        constexpr int kBytes = (kAllowedHeroBits + 7) / 8;  // 20
        uint8_t buf[kBytes] = {};
        f.Read(buf, kBytes);
        uint8_t bits[kBytes] = {};
        for (int i = 0; i < kAllowedHeroBits; ++i)
            if (buf[i >> 3] >> (i & 7) & 1) bits[i >> 3] |= uint8_t(1 << (i & 7));
        std::memcpy(&h.raw[0x2F0], bits, kBytes);
    }

    // Hero placeholders (+0x20). The count is read into [EBP+0xc], which holds the vector::erase result (begin: NULL
    // for a vector that never held anything); each byte goes into [EBP-0x14] — the slot loop counter, 0 by now.
    h.placeholders.clear();
    Slot4 cnt{0};  // a heap pointer in the original if the vector held something
    uint8_t b14 = 0;
    if (version != kVersionRoE) {
        f.Read(cnt.b, 4);
        const uint32_t n = uint32_t(cnt.I32());
        // The original loops n times (DEC/JNZ), one push_back (vector<HeroId>::insert GOG 0x54d120) per byte. A
        // corrupt count (a hex-edited victory or loss type reads the rest of the header misaligned) grows the vector
        // past what the image's heap can give: VC6's operator new returns NULL and insert's copy into it faults at
        // GOG 0x54d195. Where that happens depends on the process's heap: in the 32-bit image the growth to 2^28
        // entries (a 1 GB block next to the 512 MB one) always failed, the ones to 2^26 and 2^27 failed or not with
        // the heap's fragmentation (Diff_H3m_HeaderHacked, H3_GROWTH_PROBE). The counts above kPlaceholderGrowthLimit
        // (2^24: a 64 MB block) are refused as host-dependent; the ones below run like the original.
        if (n > kPlaceholderGrowthLimit) return kHeaderRefused;
        h.placeholders.reserve(std::min<uint32_t>(n, 0x10000));
        for (uint32_t k = n; k != 0; --k) {
            const int r = f.Read(&b14, 1);
            if (r == 0) {
                // The end of the data: every later read returns 0 too, so the custom heroes' count byte stays 0 and
                // the closing 31-byte read fails: the original returns -1 after the pushes (not materialized here).
                return -1;
            }
            if (r < 0) {
                // A stream error stays: every later byte read leaves [EBP-0x14] as it is, so the rest of the loop
                // pushes the same value (and the later reads' -1 passes their checks).
                if (k > 0x1000000) return kHeaderRefusedUnsafe;  // not materialized here
                h.placeholders.resize(h.placeholders.size() + k, int32_t(b14));
                break;
            }
            h.placeholders.push_back(int32_t(b14));
        }
        cnt = Slot4{0};  // the loop counter ends at 0
    }

    // Customized heroes (+0x2C0, SoD only). The count byte goes into the bottom byte of [EBP+0xc] (0 by now), the
    // players byte into its top byte [EBP+0xf].
    h.customHeroes.clear();
    if (version != kVersionRoE && version != kVersionAB) {
        f.Read(&cnt.b[kBottomByte], 1);
        uint32_t n = cnt.b[kBottomByte];
        uint8_t key = 0, portrait = 0;  // [EBP-0x58], [EBP-0xa4]: uninitialized in the original
        for (; n != 0; --n) {
            f.Read(&key, 1);
            f.Read(&portrait, 1);
            CustomHero info;
            info.portrait = portrait == 0xFF ? -1 : portrait;
            // A length past ReadLengthPrefixedString's limit: the original's resize allocates (or fails to) and
            // zero-fills that many bytes (GOG 0x485e31): a fault or a corrupted heap.
            if (!ReadLengthPrefixedString(f, info.name, kHeaderStringLimit)) return kHeaderRefusedUnsafe;
            f.Read(&cnt.b[kTopByte], 1);
            info.players = cnt.b[kTopByte];
            h.customHeroes.insert({int32_t(key), info});  // std::map::insert: a repeated key keeps the first entry
        }
    }
    uint8_t pad[31];
    if (failed(f.Read(pad, 31), 31)) return -1;
    return 0;
}

}  // namespace h3::map
