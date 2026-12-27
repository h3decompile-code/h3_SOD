#include "h3/map/player_record.h"

#include <cstring>
#include <utility>

#include "h3/game/game_ids.h"

namespace h3::map {
namespace {
PlayerRecordSource& Source() {
    static PlayerRecordSource source;
    return source;
}

PlayerRecordSink& Sink() {
    static PlayerRecordSink sink;
    return sink;
}

std::optional<PlayerRecordBytes> RecordOf(int player) {
    const PlayerRecordSource& source = Source();
    PlayerRecordBytes record{};
    if (player < 0 || player >= game::kPlayerCount || !source || !source(player, record)) return std::nullopt;
    return record;
}
}  // namespace

const PlayerRecordSource& CurrentPlayerRecordSource() { return Source(); }
void SetPlayerRecordSource(PlayerRecordSource source) { Source() = std::move(source); }

ScopedPlayerRecordSource::ScopedPlayerRecordSource(PlayerRecordSource source) : previous_(Source()) {
    Source() = std::move(source);
}
ScopedPlayerRecordSource::~ScopedPlayerRecordSource() { Source() = std::move(previous_); }

const PlayerRecordSink& CurrentPlayerRecordSink() { return Sink(); }
void SetPlayerRecordSink(PlayerRecordSink sink) { Sink() = std::move(sink); }

ScopedPlayerRecordSink::ScopedPlayerRecordSink(PlayerRecordSink sink) : previous_(Sink()) { Sink() = std::move(sink); }
ScopedPlayerRecordSink::~ScopedPlayerRecordSink() { Sink() = std::move(previous_); }

bool PlayerRecordWritable(int player) { return RecordOf(player).has_value() && Sink(); }

bool PutPlayerRecordByte(int player, uint32_t off, uint8_t v) {
    std::optional<PlayerRecordBytes> record = RecordOf(player);
    if (!record || !Sink() || off >= kPlayerRecordSize) return false;
    (*record)[off] = v;
    return Sink()(player, *record);
}

bool RecordAppendWritable(int player, uint32_t listOff, uint32_t elemSize, int count) {
    const int64_t off = int64_t(listOff) + int64_t(elemSize) * count;
    return off >= 0 && off + int64_t(elemSize) <= int64_t(kRecordShipyards) && PlayerRecordWritable(player);
}

bool RecordAppend(int player, uint32_t listOff, uint32_t elemSize, int count, uint32_t countOff, int32_t value) {
    if (!RecordAppendWritable(player, listOff, elemSize, count) || countOff >= kPlayerRecordSize) return false;
    const uint32_t off = uint32_t(int64_t(listOff) + int64_t(elemSize) * count);
    for (uint32_t k = 0; k < elemSize; ++k)
        if (!PutPlayerRecordByte(player, off + k, uint8_t(uint32_t(value) >> (8 * k)))) return false;
    const std::optional<PlayerRecordBytes> record = RecordOf(player);
    return record && PutPlayerRecordByte(player, countOff, uint8_t((*record)[countOff] + 1));
}

std::optional<int32_t> HeroSlotInRecord(const PlayerRecordBytes& record, int k) {
    const int64_t off = int64_t(kRecordHeroList) + 4 * int64_t(k);
    if (off < 0 || off + 4 > int64_t(kRecordShipyards)) return std::nullopt;
    int32_t id = 0;
    std::memcpy(&id, record.data() + off, 4);
    return id;
}

std::optional<int8_t> TownSlotInRecord(const PlayerRecordBytes& record, int k) {
    const int64_t off = int64_t(kRecordTownList) + int64_t(k);
    if (off < 0 || off >= int64_t(kRecordShipyards)) return std::nullopt;
    return int8_t(record[size_t(off)]);
}

std::optional<int32_t> PlayerHeroAt(const int32_t* heroes, int player, int k) {
    if (k >= 0 && k < kHeroListSize) return heroes[k];
    const std::optional<PlayerRecordBytes> record = RecordOf(player);
    if (!record) return std::nullopt;
    return HeroSlotInRecord(*record, k);
}

std::optional<int8_t> PlayerTownAt(const int8_t* towns, int player, int k) {
    if (k >= 0 && k < kTownListSize) return towns[k];
    const std::optional<PlayerRecordBytes> record = RecordOf(player);
    if (!record) return std::nullopt;
    return TownSlotInRecord(*record, k);
}

std::optional<int32_t> PlayerRecordDword(int player, int64_t off) {
    const int64_t size = kPlayerRecordSize;
    const int64_t shift = off >= 0 ? off / size : -((-off + size - 1) / size);
    const int64_t at = off - shift * size;
    const int64_t p = int64_t(player) + shift;
    constexpr int64_t kWord = int64_t(sizeof(int32_t)), kVectorBytes = 16;  // a VC6 vector: allocator + 3 pointers
    if (p < 0 || p >= game::kPlayerCount || at + kWord > size) return std::nullopt;
    if (at + kWord > int64_t(kRecordShipyards) && at < int64_t(kRecordShipyards) + kVectorBytes) return std::nullopt;
    const std::optional<PlayerRecordBytes> record = RecordOf(int(p));
    if (!record) return std::nullopt;
    int32_t v = 0;
    std::memcpy(&v, record->data() + at, size_t(kWord));
    return v;
}

bool PlayerHeroesReadable(int player, int count) {
    if (count <= kHeroListSize) return true;
    return count <= kHeroSlotsReadable && RecordOf(player).has_value();
}

bool PlayerTownsReadable(int player, int count) {
    if (count <= kTownListSize) return true;
    return count <= kTownSlotsReadable && RecordOf(player).has_value();
}

}  // namespace h3::map
