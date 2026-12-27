#include "h3/map/h3m_scenario.h"

#include <algorithm>
#include <bitset>
#include <cstring>

#include "h3/map/map_ids.h"

namespace h3::map {

namespace {

using content::Raw;

constexpr int32_t kCatapult = Raw(content::ArtifactId::Catapult);
// The first artifact a map of an older format does not have: AB added 127 (Vial of Dragon Blood) and 128
// (Armageddon's Blade), SoD the combination artifacts from 129 (Angelic Alliance) on.
constexpr int kFirstAbArtifact = Raw(content::ArtifactId::VialOfDragonBlood);
constexpr int kFirstSodArtifact = Raw(content::ArtifactId::AngelicAlliance);
constexpr int kSpellFlagFromArtifact = 13;  // SpellInfo::flags bit 13 (0x2000)

using game::kArtifactCount;
using game::kHeroCount;
using game::kHeroSpellCount;
using game::kSecondarySkillCount;

bool Bit(const uint8_t* buf, int i) { return (buf[i >> 3] >> (i & 7)) & 1; }

// Writes into the byte image of the hero setups; false where the original would hit a biography string or run past
// the 156 entries (into the rest of the game object).
class SetupWriter {
public:
    explicit SetupWriter(ScenarioState& s) : s_(s) {}
    bool Put(size_t off, const void* v, size_t n) {
        for (size_t k = 0; k < n; ++k) {
            const size_t b = off + k;
            if (b >= s_.heroSetups.size()) return false;
            const size_t in = b % kHeroSetupSize;
            if (in >= kBiographyOffset && in < kBiographyOffset + 16) return false;
        }
        std::memcpy(&s_.heroSetups[off], v, n);
        return true;
    }
    bool U8(size_t off, uint8_t v) { return Put(off, &v, 1); }
    bool I32(size_t off, int32_t v) { return Put(off, &v, 4); }

private:
    ScenarioState& s_;
};

}  // namespace

uint8_t* GameTailByte(ScenarioState& s, const ScenarioTail& tail, int64_t offset, bool* discard) {
    if (discard) *discard = false;
    constexpr int64_t kHeroOwner = 0x4df18, kHeroPool = 0x4dfb4, kArtifactUsed = 0x4e224, kArtifactDisabled = 0x4e2b4,
                      kInfoFlags = 0x4e344, kKeymasters = 0x4e364, kSignAllocator = 0x4e378, kEnd = 0x4e37c;
    if (offset < kHeroOwner || offset >= kEnd) return nullptr;
    if (offset < kHeroPool) return &s.heroOwner[size_t(offset - kHeroOwner)];
    if (offset < kArtifactUsed) return reinterpret_cast<uint8_t*>(s.heroMayBeHiredBy.data()) + (offset - kHeroPool);
    if (offset < kArtifactDisabled)
        return tail.randomArtifacts ? &(*tail.randomArtifacts)[size_t(offset - kArtifactUsed)] : nullptr;
    if (offset < kInfoFlags) return &s.artifactBanned[size_t(offset - kArtifactDisabled)];
    if (!tail.visits) return nullptr;
    if (offset < kKeymasters) return &tail.visits->infoFlags[size_t(offset - kInfoFlags)];
    if (offset == kSignAllocator) {
        if (discard) *discard = true;
        return nullptr;
    }
    return adv::KeymasterBytePtr(*tail.visits, int32_t(offset - kKeymasters));
}

bool ApplyMapHeaderAvailability(const MapHeader& h, ScenarioState& s, const ScenarioTail& tail) {
    constexpr int64_t kHeroPool = 0x4dfb4, kArtifactDisabled = 0x4e2b4;
    constexpr int kPoolEntryBytes = int(sizeof(uint32_t)), kBitsPerByte = 8;  // a hero pool entry: a player-mask dword
    constexpr size_t kConditionArtifact = 0x34;  // the artifact victory condition's id dword in the header
    for (int i = 0; i < kHeroCount; ++i) s.heroOwner[size_t(i)] = h.HeroAllowed(i) ? kHeroOwnerNone : kHeroOwnerUnavailable;
    for (const auto& kv : h.customHeroes) {
        if (kv.second.players == 0xFF) continue;
        // MOV [game + key*4 + 0x4dfb4], players (GOG 0x4c4ec4): the bitset<8>'s dword, players then three zeros.
        const uint32_t players = kv.second.players;
        for (int b = 0; b < kPoolEntryBytes; ++b) {
            bool discard = false;
            uint8_t* p = GameTailByte(s, tail, kHeroPool + kPoolEntryBytes * int64_t(kv.first) + b, &discard);
            if (discard) continue;
            if (!p) return false;
            *p = uint8_t(players >> (kBitsPerByte * b));
        }
    }
    const uint8_t type = h.VictoryType();
    if (type == kVictoryArtifact || type == kVictoryTransportArtifact) {
        // MOV byte [game + id + 0x4e2b4], 1 (GOG 0x4c4ef4): the id is the condition's dword, unchecked.
        bool discard = false;
        uint8_t* p = GameTailByte(s, tail, kArtifactDisabled + int64_t(h.I32(kConditionArtifact)), &discard);
        if (!discard) {
            if (!p) return false;
            *p = 1;
        }
    }
    return true;
}

bool ReadMapHeroSetups(MapFile& f, ScenarioState& s, uint32_t filePointer) {
    SetupWriter w(s);
    // "has setup" goes into the top byte of the file argument's stack slot [EBP+0xb]; the other bytes are locals of the
    // original (uninitialized there, 0 here; they keep their values between heroes, which matters for failed reads).
    uint8_t slot[4];
    std::memcpy(slot, &filePointer, 4);
    uint8_t hasExp = 0, hasSkills = 0, skillId = 0, skillLevel = 0, hasArts = 0, hasBio = 0, gender = 0, hasSpells = 0,
            hasPrimary = 0, primary = 0;
    int32_t exp = 0, skillCount = 0;
    uint16_t slotArt = 0, backpackCount = 0, backpackArt = 0;
    uint8_t spellBits[9] = {};
    // None of the reads is checked. A short read into a local the original never filled leaves stack garbage there
    // (a garbage skill or backpack count writes past the record and crashes): refused. A local filled before keeps
    // its old bytes past the short read, as here.
    uint32_t filled = 0;
    auto read = [&](void* dst, int n, int local) {
        const int got = f.Read(dst, n);
        if (got >= n) filled |= 1u << local;
        return got >= n || (filled >> local & 1) != 0;
    };
    for (int hero = 0; hero < kHeroCount; ++hero) {
        const size_t base = size_t(hero) * kHeroSetupSize;
        uint8_t* p = s.Setup(hero);
        f.Read(&slot[kTopByte], 1);
        if (!slot[kTopByte]) continue;

        if (!read(&hasExp, 1, 0)) return false;
        if (hasExp) {
            p[0x1A] = 1;
            if (!read(&exp, 4, 1)) return false;
            std::memcpy(p + 0x1C, &exp, 4);
        }

        if (!read(&hasSkills, 1, 2)) return false;
        if (hasSkills) {
            p[0x22] = 1;
            if (!read(&skillCount, 4, 3)) return false;
            std::memcpy(p + 0x24, &skillCount, 4);
            if (skillCount > 0) {
                // No limit of 8: ids at +0x28+i and levels at +0x30+i run over the following fields.
                int32_t i = 0;
                do {
                    if (!read(&skillId, 1, 4)) return false;
                    if (!w.U8(base + 0x28 + size_t(i), skillId)) return false;
                    if (!read(&skillLevel, 1, 5)) return false;
                    if (!w.U8(base + 0x30 + size_t(i), skillLevel)) return false;
                    ++i;
                } while (i < skillCount);
            }
        }

        if (!read(&hasArts, 1, 6)) return false;
        if (hasArts) {
            p[0x67] = 1;
            for (size_t k = 0; k < size_t(game::kArtifactSlotCount); ++k) {
                if (!read(&slotArt, 2, 7)) return false;
                const int32_t id = int16_t(slotArt);
                std::memcpy(p + 0x68 + 8 * k, &id, 4);
                std::memset(p + 0x6C + 8 * k, 0xFF, 4);
            }
            if (!read(&backpackCount, 2, 8)) return false;
            p[0x300] = uint8_t(backpackCount);  // the low byte only
            if (p[0x300] != 0) {
                // 64 entries fit before +0x300; the 65th overwrites the count itself (re-read every iteration).
                int i = 0;
                do {
                    if (!read(&backpackArt, 2, 9)) return false;
                    if (!w.I32(base + 0x100 + 8 * size_t(i), int16_t(backpackArt))) return false;
                    if (!w.I32(base + 0x104 + 8 * size_t(i), -1)) return false;
                    ++i;
                } while (i < s.heroSetups[base + 0x300]);
            }
            const int32_t catapult = kCatapult, none = -1;  // slot 16
            std::memcpy(p + 0xE8, &catapult, 4);
            std::memcpy(p + 0xEC, &none, 4);
        }

        if (!read(&hasBio, 1, 10)) return false;
        if (hasBio) {
            p[0x306] = 1;
            std::string bio;
            if (!ReadLengthPrefixedString(f, bio)) return false;
            s.biographies[size_t(hero)] = bio;
        }

        if (!read(&gender, 1, 11)) return false;
        if (int8_t(gender) != -1) {
            const int32_t g = int8_t(gender);  // an int into +0x318
            std::memcpy(p + 0x318, &g, 4);
        }

        if (!read(&hasSpells, 1, 12)) return false;
        if (hasSpells) {
            p[0x31C] = 1;
            if (!read(spellBits, 9, 13)) return false;
            for (int i = 0; i < kHeroSpellCount; ++i) {  // bitset<70> at +0x320; bits 70..95 are left alone
                const uint8_t m = uint8_t(1 << (i & 7));
                if (Bit(spellBits, i)) p[0x320 + size_t(i >> 3)] |= m;
                else p[0x320 + size_t(i >> 3)] &= uint8_t(~m);
            }
        }

        if (!read(&hasPrimary, 1, 14)) return false;
        if (hasPrimary) {
            p[0x32C] = 1;
            for (size_t k = 0; k < size_t(game::kPrimarySkillCount); ++k) {
                if (!read(&primary, 1, 15)) return false;
                p[0x32D + k] = primary;
            }
        }
    }
    return true;
}

ScenarioResult ReadScenario(MapFile& f, MapHeader& h, ScenarioState& s, const ScenarioReadContext& ctx) {
    const std::vector<game::ArtifactInfo>& arts = *ctx.artifacts;
    const std::vector<game::SpellInfo>& spells = *ctx.spells;

    // §3.1
    HeaderReadContext hc = ctx.header;
    hc.campaignMapArg = ctx.header.campaignMapIndex;
    const int headerRead = ReadMapHeader(f, h, hc);
    if (headerRead == kHeaderRefused || headerRead == kHeaderRefusedUnsafe) return ScenarioResult::Unsupported;  // the original faults in the read
    if (headerRead < 0) return ScenarioResult::Failed;
    if (!ApplyMapHeaderAvailability(h, s, ctx.tail)) return ScenarioResult::Unsupported;
    s.mapWidth = s.mapHeight = h.Size();
    if (ctx.mapKind < 1)
        for (int i = kRoeHeroBits; i < kHeroCount; ++i) s.heroOwner[size_t(i)] = kHeroOwnerUnavailable;

    // §3.2 Banned artifacts.
    for (int i = 0; i < kArtifactCount; ++i) s.artifactBanned[size_t(i)] = arts[size_t(i)].disabled;
    if (ctx.mapKind < 2)
        for (int i = ctx.mapKind >= 1 ? kFirstSodArtifact : kFirstAbArtifact; i < kArtifactCount; ++i)
            s.artifactBanned[size_t(i)] = 1;
    const int32_t version = h.Version();
    if (version != kVersionRoE) {
        uint8_t buf[(kArtifactCount + 7) / 8] = {};  // 18, [EBP-0x70]: stale stack bytes in the original after a short read
        std::bitset<kArtifactCount> bits;
        if (version == kVersionAB) {
            for (int i = 0; i < kArtifactCount; ++i) bits[size_t(i)] = arts[size_t(i)].comboIndex != -1;
            f.Read(buf, (kFirstSodArtifact + 7) / 8);
            for (int i = 0; i < kFirstSodArtifact; ++i) bits[size_t(i)] = Bit(buf, i);
        } else {
            f.Read(buf, (kArtifactCount + 7) / 8);
            for (int i = 0; i < kArtifactCount; ++i) bits[size_t(i)] = Bit(buf, i);
        }
        for (int i = 0; i < kArtifactCount; ++i)
            s.artifactBanned[size_t(i)] = (s.artifactBanned[size_t(i)] != 0 || bits[size_t(i)]) ? 1 : 0;
    }

    // §3.3 Spells and skills.
    auto fromArtifact = [&](int sp) { return ((spells[size_t(sp)].flags >> kSpellFlagFromArtifact) & 1) != 0; };
    if (version == kVersionRoE || version == kVersionAB) {
        for (int sp = 0; sp < kHeroSpellCount; ++sp) s.disabledSpells[size_t(sp)] = fromArtifact(sp) ? 1 : 0;
        s.bannedSkills.fill(0);
    } else {
        uint8_t spellBuf[9] = {};  // [EBP-0x30]
        f.Read(spellBuf, 9);
        for (int sp = 0; sp < kHeroSpellCount; ++sp) {
            const bool banned = Bit(spellBuf, sp);
            if (banned)  // a banned spell bans the artifacts that grant it
                for (int j = 0; j < kArtifactCount; ++j) {
                    if (!arts[size_t(j)].grantsSpells) continue;
                    uint8_t& ban = s.artifactBanned[size_t(j)];
                    ban = (ban != 0 || game::ArtifactSpells(j, spells)[size_t(sp)]) ? 1 : 0;
                }
            s.disabledSpells[size_t(sp)] = (banned || fromArtifact(sp)) ? 1 : 0;
        }
        uint8_t skillBuf[4] = {};  // [EBP-0x2c]
        f.Read(skillBuf, 4);
        for (int i = 0; i < kSecondarySkillCount; ++i) s.bannedSkills[size_t(i)] = Bit(skillBuf, i) ? 1 : 0;
    }
    s.disabledShrines = s.disabledSpells;

    // §3.4 Rumors.
    uint32_t count = 0;
    const int r = f.Read(&count, 4);
    if (uint32_t(r) < 4) return ScenarioResult::Failed;
    if (r < 0) return ScenarioResult::Unsupported;  // -1 passes the check; the count is then stale stack
    // The original resizes m_rumours to the count (0x14 bytes each) and reads on: it fails at a checked string read
    // and faults only where the allocation fails. GF-IO-04b: past kHostBlockLimit (map_ids.h) refused as
    // host-dependent; below it read entry by entry (the file must hold them: a short file fails as the original's
    // string read does, without allocating the whole count first).
    constexpr uint64_t kImageRumourSize = 0x14;
    constexpr uint32_t kRumourReserve = 0x10000;  // reserved up front at most; a larger count grows while it reads
    if (!HostAllocates(count, kImageRumourSize)) return ScenarioResult::Unsupported;
    s.rumors.clear();
    s.rumors.reserve(std::min<uint32_t>(count, kRumourReserve));
    for (uint32_t k = 0; k < count; ++k) {
        Rumor rumor;
        std::string name;  // read and dropped
        bool undefined = false;
        if (ReadString(f, name, &undefined) < 0) return undefined ? ScenarioResult::Unsupported : ScenarioResult::Failed;
        if (ReadString(f, rumor.text, &undefined) < 0)
            return undefined ? ScenarioResult::Unsupported : ScenarioResult::Failed;
        rumor.used = 0;
        s.rumors.push_back(std::move(rumor));
    }

    // §3.5 Hero setups (SoD).
    if (version != kVersionRoE && version != kVersionAB) {
        // The SoD loop GOG 0x4c2ac8..0x4c2b3b: the setup at game + 0xa4 + key * 0x334 with no bound, written only for a
        // portrait other than -1 or a non-empty name (DI-Q8-1: an entry with neither loads whatever its key). A key past
        // the 156 setups writes over the game's fields from +0x1f454 (difficultyRating, the campaign, numPlayers,
        // playerDisabled, the date, the map header ...; see the setup-156 note in re/tasks/game-flow.md): refused.
        for (const auto& kv : h.customHeroes) {
            const bool writes = kv.second.portrait != -1 || !kv.second.name.empty();
            if (!writes) continue;
            if (kv.first < 0 || kv.first >= kHeroCount) return ScenarioResult::Unsupported;
            uint8_t* p = s.Setup(kv.first);
            if (kv.second.portrait != -1) {
                p[0x20] = 1;
                p[0x21] = uint8_t(kv.second.portrait);
            }
            if (!kv.second.name.empty()) {
                p[0x0C] = 1;
                const char* name = kv.second.name.c_str();  // strncpy(+0x0D, name, 13): stops at a zero byte, pads
                size_t k = 0;
                for (; k < 13 && name[k]; ++k) p[0x0D + k] = uint8_t(name[k]);
                for (; k < 13; ++k) p[0x0D + k] = 0;
                p[0x19] = 0;
            }
        }
        if (!ReadMapHeroSetups(f, s, ctx.header.filePointer)) return ScenarioResult::Unsupported;
    }
    return ScenarioResult::Ok;
}

}  // namespace h3::map
