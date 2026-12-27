#include "h3/map/overlaid_player.h"

#include "h3/map/game_memory.h"

namespace h3::map {

OverlaidPlayer::OverlaidPlayer(NewMapGame& g, int32_t p)
    : g_(g), player_(p), base_(GameMemory::PlayerOffset(p)) {}

std::optional<uint8_t> OverlaidPlayer::U8(uint32_t off) const { return GameMemory(g_).U8(base_ + int64_t(off)); }

std::optional<int8_t> OverlaidPlayer::I8(uint32_t off) const {
    const std::optional<uint8_t> v = U8(off);
    if (!v) return std::nullopt;
    return int8_t(*v);
}

std::optional<int32_t> OverlaidPlayer::I32(uint32_t off) const { return GameMemory(g_).I32(base_ + int64_t(off)); }

bool OverlaidPlayer::PutU8(uint32_t off, uint8_t v) { return GameMemory(g_).PutU8(base_ + int64_t(off), v); }

bool OverlaidPlayer::PutI32(uint32_t off, int32_t v) { return GameMemory(g_).PutI32(base_ + int64_t(off), v); }

std::optional<std::string> OverlaidPlayer::CString(uint32_t off) const {
    std::string s;
    for (uint32_t k = off;; ++k) {
        const std::optional<uint8_t> b = U8(k);
        if (!b) return std::nullopt;
        if (*b == 0) return s;
        s.push_back(char(*b));
    }
}

std::optional<bool> OverlaidPlayer::Human() const {
    const std::optional<uint8_t> h = U8(player_field::kHuman);
    if (!h) return std::nullopt;
    return *h != 0;
}

std::optional<bool> OverlaidPlayer::LocalHuman() const {
    const std::optional<bool> h = Human();
    if (!h) return std::nullopt;
    if (!*h) return false;
    const std::optional<uint8_t> l = U8(player_field::kLocal);
    if (!l) return std::nullopt;
    return *l != 0;
}

int OfferOwnerCombinationAssembly(NewMapGame& g, game::HeroState& h, int slot, const std::function<bool(int32_t)>& ask,
                                  const game::HeroTables& t, const game::HeroWorld& hw) {
    if (!IsOverlaid(h.owner))
        return game::OfferCombinationAssembly(h, slot, g.players[size_t(h.owner)].combinations, ask, t, hw);
    OverlaidPlayer player(g, h.owner);
    const std::optional<int32_t> read = player.I32(player_field::kCombinations);
    if (!read) return game::kOfferNotReproduced;
    const uint32_t before = uint32_t(*read);
    uint32_t bits = before;
    bool asked = false, unwritable = false;
    auto flushThenAsk = [&](int32_t assembled) {
        asked = true;
        if (!player.PutI32(player_field::kCombinations, int32_t(bits))) {
            unwritable = true;
            return false;
        }
        return ask(assembled);
    };
    const int r = game::OfferCombinationAssembly(h, slot, bits, flushThenAsk, t, hw);
    if (unwritable) return game::kOfferNotReproduced;
    if (!asked && bits != before && !player.PutI32(player_field::kCombinations, int32_t(bits)))
        return game::kOfferNotReproduced;
    return r;
}

}  // namespace h3::map
