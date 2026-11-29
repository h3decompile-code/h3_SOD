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

bool PlayerHeroesReadable(int player, int count) {
    if (count <= kHeroListSize) return true;
    return count <= kHeroSlotsReadable && RecordOf(player).has_value();
}

bool PlayerTownsReadable(int player, int count) {
    if (count <= kTownListSize) return true;
    return count <= kTownSlotsReadable && RecordOf(player).has_value();
}

}  // namespace h3::map
