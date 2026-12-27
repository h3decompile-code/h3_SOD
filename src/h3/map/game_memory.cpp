#include "h3/map/game_memory.h"

#include <array>
#include <cstring>

#include "h3/game/hero_state.h"
#include "h3/map/h3m_objects.h"   // HeaderContainerByte
#include "h3/map/h3m_scenario.h"  // GameTailByte
#include "h3/map/player_record.h"

namespace h3::map {

namespace {

namespace o = game_offset;
constexpr int64_t kWord = 4, kByteBits = 8;
constexpr int64_t kVectorBytes = 16;  // a VC6 vector: allocator byte (padded) + _First, _Last, _End

// SGameSetupOptions' fields the game keeps live elsewhere (NewMapGame / GameStart), by setup offset.
constexpr int64_t kSetupHandicap = 0x08, kSetupTownTypes = 0x10, kSetupDifficulty = 0x38;
constexpr int64_t kSetupHeroMaybeBefore = 0x1a0, kSetupHeroMaybe = 0x1a4, kSetupBonus = 0x1c4;
constexpr int64_t kPlayerDwords = kWord * kPlayerCount;

template <class T>
uint8_t* BytesOf(T& v) {
    return reinterpret_cast<uint8_t*>(&v);
}

// The byte's home: a pointer into a field held as bytes, or a hero record / player record (converted).
struct Home {
    enum Kind { None, Byte, Hero, Player, Zero } kind = None;
    uint8_t* byte = nullptr;
    size_t index = 0;   // the hero or the player
    uint32_t at = 0;    // the offset in its record
    bool discard = false;  // a write lands in a byte no code reads (the sign vector's allocator byte)
};

const ObjectLibrary* g_library = nullptr;

// NewfullMap+0xDC, the library's 232 vectors: the constructor's closure (GOG 0x4fd1c0) stores the allocator byte from
// its own stack (the high byte of the vector's address: heap) and zeroes _First, _Last, _End; LoadObjectTypeTemplates
// only appends. A class the library has no template of keeps its three NULL pointers for good.
constexpr int64_t kLibrary = o::kWorldMap + 0xdc;
constexpr int64_t kLibraryEnd = kLibrary + kVectorBytes * game::kObjectTypeCount;

Home Locate(NewMapGame& g, int64_t off) {
    Home h;
    auto byte = [&h](uint8_t* p) {
        h.kind = p ? Home::Byte : Home::None;
        h.byte = p;
        return h;
    };
    if (off >= o::kHeroSetups && off < o::kHeroSetupsEnd) {
        const size_t s = size_t(off - o::kHeroSetups);
        const size_t in = s % kHeroSetupSize;
        if (in >= kBiographyOffset && in < kBiographyOffset + size_t(kVectorBytes)) return h;  // a std::string
        if (s >= g.map.scenario.heroSetups.size()) return h;
        return byte(&g.map.scenario.heroSetups[s]);
    }
    if (off == o::kNumPlayers) return byte(&g.playerCount);
    if (off == o::kNumDeadPlayers) return byte(&g.unk1f635);
    if (off >= o::kPlayerDisabled && off < o::kPlayerDisabled + kPlayerCount)
        return byte(&g.isDead[size_t(off - o::kPlayerDisabled)]);
    if (off >= o::kDate && off < o::kDate + 6) {
        uint16_t* words[] = {&g.date.day, &g.date.week, &g.date.month};
        const int64_t k = off - o::kDate;
        return byte(BytesOf(*words[k / 2]) + k % 2);
    }
    if (off >= o::kMarketArtifacts && off < o::kBlackMarkets) {
        const int64_t k = off - o::kMarketArtifacts;
        return byte(BytesOf(g.merchant[size_t(k / kWord)]) + k % kWord);
    }
    if (off >= o::kGrail && off < o::kGrail + 7) {
        const int64_t k = off - o::kGrail;
        if (k < 2) return byte(BytesOf(g.grail.x) + k);
        if (k < 4) return byte(BytesOf(g.grail.y) + (k - 2));
        if (k == 4) return byte(&g.grail.z);
        if (k == 5) return byte(&g.grail.radius);
        return byte(&g.grail.present);
    }
    if (off >= o::kGameVersion && off < o::kGameVersion + kWord) return byte(BytesOf(g.mapKind) + (off - o::kGameVersion));
    if (off == o::kTutorial) return byte(reinterpret_cast<uint8_t*>(&g.tutorial));
    if (off >= o::kSetup && off < o::kHeader) {
        const int64_t k = off - o::kSetup;
        if (k >= kSetupHandicap && k < kSetupHandicap + kPlayerCount)
            return byte(BytesOf(g.handicap[size_t(k - kSetupHandicap)]));
        if (k >= kSetupTownTypes && k < kSetupTownTypes + kPlayerDwords)
            return byte(BytesOf(g.start.townType[size_t((k - kSetupTownTypes) / kWord)]) + (k - kSetupTownTypes) % kWord);
        if (k == kSetupDifficulty) return byte(BytesOf(g.difficulty));
        if (k >= kSetupHeroMaybeBefore && k < kSetupHeroMaybe)
            return byte(BytesOf(g.start.heroMaybeBefore) + (k - kSetupHeroMaybeBefore));
        if (k >= kSetupHeroMaybe && k < kSetupHeroMaybe + kPlayerDwords)
            return byte(BytesOf(g.start.heroMaybe[size_t((k - kSetupHeroMaybe) / kWord)]) + (k - kSetupHeroMaybe) % kWord);
        if (k >= kSetupBonus && k < kSetupBonus + kPlayerCount) return byte(&g.bonus[size_t(k - kSetupBonus)]);
        if (!g.setupRecord) return h;
        return byte(&(*g.setupRecord)[size_t(k)]);
    }
    if (off >= o::kHeader && off < o::kWorldMap) {
        const size_t k = size_t(off - o::kHeader);
        if (k >= kHeaderSize || HeaderContainerByte(k)) return h;
        return byte(&g.map.header.raw[k]);
    }
    if (off >= kLibrary && off < kLibraryEnd) {
        const int64_t k = off - kLibrary;
        if (g_library && k % kVectorBytes >= kWord && (*g_library)[size_t(k / kVectorBytes)].empty()) h.kind = Home::Zero;
        return h;
    }
    if (off >= o::kPlayers && off < o::kTowns) {
        const int64_t k = off - o::kPlayers;
        h.index = size_t(k / kPlayerRecordSize);
        h.at = uint32_t(k % kPlayerRecordSize);
        if (h.at >= kRecordShipyards && h.at < kRecordShipyards + kVectorBytes) return h;  // heap pointers
        h.kind = Home::Player;
        return h;
    }
    if (off >= o::kHeroes && off < o::kHeroAvailability) {
        const int64_t k = off - o::kHeroes;
        h.index = size_t(k / int64_t(game::kHeroStateSize));
        h.at = uint32_t(k % int64_t(game::kHeroStateSize));
        if (h.index >= g.heroes.size()) return h;
        if (h.at >= game::kHeroBiographyOffset && h.at < game::kHeroBiographyOffset + game::kHeroBiographySize) return h;
        h.kind = Home::Hero;
        return h;
    }
    if (off >= o::kHeroAvailability && off < o::kSigns + kWord) {
        const ScenarioTail tail{&g.randomArtifacts, &g.visits};
        bool discard = false;
        uint8_t* p = GameTailByte(g.map.scenario, tail, off, &discard);
        h.discard = discard;
        return byte(p);
    }
    return h;
}

}  // namespace

void SetGameObjectLibrary(const ObjectLibrary* library) { g_library = library; }
const ObjectLibrary* CurrentGameObjectLibrary() { return g_library; }

int64_t GameMemory::HeroOffset(int64_t id) { return o::kHeroes + id * int64_t(game::kHeroStateSize); }

std::optional<uint8_t> GameMemory::U8(int64_t off) const {
    const Home h = Locate(g_, off);
    switch (h.kind) {
    case Home::Byte:
        return *h.byte;
    case Home::Hero: {
        std::array<uint8_t, game::kHeroStateSize> b{};
        game::HeroToBytes(g_.heroes[h.index], b.data());
        return b[h.at];
    }
    case Home::Player: {
        const PlayerRecordSource& source = CurrentPlayerRecordSource();
        PlayerRecordBytes record{};
        if (!source || !source(int(h.index), record)) return std::nullopt;
        return record[h.at];
    }
    case Home::Zero:
        return uint8_t(0);
    case Home::None:
        break;
    }
    return std::nullopt;
}

std::optional<int8_t> GameMemory::I8(int64_t off) const {
    const std::optional<uint8_t> v = U8(off);
    if (!v) return std::nullopt;
    return int8_t(*v);
}

std::optional<int16_t> GameMemory::I16(int64_t off) const {
    const std::optional<uint8_t> lo = U8(off), hi = U8(off + 1);
    if (!lo || !hi) return std::nullopt;
    return int16_t(uint16_t(*lo | *hi << kByteBits));
}

std::optional<int32_t> GameMemory::I32(int64_t off) const {
    uint32_t v = 0;
    for (int64_t k = 0; k < kWord; ++k) {
        const std::optional<uint8_t> b = U8(off + k);
        if (!b) return std::nullopt;
        v |= uint32_t(*b) << (kByteBits * k);
    }
    return int32_t(v);
}

void BindHeroRecords(game::HeroTables& t, NewMapGame& g) {
    t.records = &g.heroes;
    t.gameByte = [&g](int64_t off, uint8_t v) { return GameMemory(g).PutU8(off, v); };
}

bool GameMemory::PutU8(int64_t off, uint8_t v) {
    const Home h = Locate(g_, off);
    switch (h.kind) {
    case Home::Byte:
        *h.byte = v;
        return true;
    case Home::Hero: {
        std::array<uint8_t, game::kHeroStateSize> b{};
        game::HeroToBytes(g_.heroes[h.index], b.data());
        b[h.at] = v;
        game::HeroFromBytes(b.data(), g_.heroes[h.index]);
        return true;
    }
    case Home::Player:
        return PutPlayerRecordByte(int(h.index), h.at, v);
    case Home::Zero:  // the library's pointers: read only
    case Home::None:
        break;
    }
    return h.discard;
}

bool GameMemory::Writable(int64_t off, int64_t n) const {
    for (int64_t k = 0; k < n; ++k) {
        const Home h = Locate(g_, off + k);
        if ((h.kind == Home::None || h.kind == Home::Zero) && !h.discard) return false;
        if (h.kind == Home::Player && !PlayerRecordWritable(int(h.index))) return false;
    }
    return true;
}

bool GameMemory::PutI32(int64_t off, int32_t v) {
    if (!Writable(off, kWord)) return false;
    for (int64_t k = 0; k < kWord; ++k) PutU8(off + k, uint8_t(uint32_t(v) >> (kByteBits * k)));
    return true;
}

std::optional<int8_t> AnyPlayerTownCount(const NewMapGame& g, int32_t p) {
    if (p >= 0 && p < kPlayerCount) return g.playerTowns[size_t(p)].count;
    return GameMemory(const_cast<NewMapGame&>(g)).I8(GameMemory::PlayerOffset(p) + 0x3e);
}

std::optional<int8_t> AnyPlayerTownAt(const NewMapGame& g, int32_t p, int k) {
    if (p >= 0 && p < kPlayerCount) return PlayerTownAt(g.playerTowns[size_t(p)].towns, p, k);
    return GameMemory(const_cast<NewMapGame&>(g)).I8(GameMemory::PlayerOffset(p) + kRecordTownList + k);
}

std::optional<int32_t> HeroRecordI32(const NewMapGame& g, int32_t id, uint32_t off) {
    if (id == -1) return std::nullopt;  // getHero(-1): NULL
    return GameMemory(const_cast<NewMapGame&>(g)).I32(GameMemory::HeroOffset(id) + int64_t(off));
}

bool HeroRecordArmy(const NewMapGame& g, int32_t id, int32_t types[7], int32_t counts[7]) {
    constexpr uint32_t kArmyTypes = 0x91, kArmyCounts = 0xad, kSlots = 7;
    if (id >= 0 && size_t(id) < g.heroes.size()) {
        const game::HeroState& h = g.heroes[size_t(id)];
        std::memcpy(types, h.armyTypes, kSlots * sizeof(int32_t));
        std::memcpy(counts, h.armyCounts, kSlots * sizeof(int32_t));
        return true;
    }
    for (uint32_t k = 0; k < kSlots; ++k) {
        const std::optional<int32_t> t = HeroRecordI32(g, id, kArmyTypes + 4 * k);
        const std::optional<int32_t> n = HeroRecordI32(g, id, kArmyCounts + 4 * k);
        if (!t || !n) return false;
        types[k] = *t;
        counts[k] = *n;
    }
    return true;
}

}  // namespace h3::map
