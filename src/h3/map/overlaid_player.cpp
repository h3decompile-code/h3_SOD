#include "h3/map/overlaid_player.h"

#include <array>

#include "h3/game/hero_state.h"

namespace h3::map {

namespace {
constexpr uint32_t kBiographyBytes = 16;  // the biography's VC6 std::string: allocator, pointer, size, capacity
constexpr uint32_t kWordBytes = 4;        // an int field, little-endian
constexpr uint32_t kByteBits = 8;
}  // namespace

OverlaidPlayer::OverlaidPlayer(NewMapGame& g, int32_t p)
    : g_(g), player_(p), base_(int64_t(kGamePlayers) + int64_t(p) * int64_t(kPlayerRecordSize)) {}

bool OverlaidPlayer::Locate(uint32_t off, size_t& hero, uint32_t& at) const {
    const int64_t o = base_ + int64_t(off) - int64_t(game::kGameHeroes);
    if (o < 0) return false;
    hero = size_t(o / int64_t(game::kHeroStateSize));
    at = uint32_t(o % int64_t(game::kHeroStateSize));
    if (hero >= g_.heroes.size()) return false;
    // The biography's VC6 std::string (allocator byte, heap pointer, size, capacity): unknown memory.
    return at < game::kHeroBiographyOffset || at >= game::kHeroBiographyOffset + kBiographyBytes;
}

std::optional<uint8_t> OverlaidPlayer::U8(uint32_t off) const {
    size_t hero = 0;
    uint32_t at = 0;
    if (!Locate(off, hero, at)) return std::nullopt;
    std::array<uint8_t, game::kHeroStateSize> b{};
    game::HeroToBytes(g_.heroes[hero], b.data());
    return b[at];
}

std::optional<int8_t> OverlaidPlayer::I8(uint32_t off) const {
    const std::optional<uint8_t> v = U8(off);
    if (!v) return std::nullopt;
    return int8_t(*v);
}

std::optional<int32_t> OverlaidPlayer::I32(uint32_t off) const {
    uint32_t v = 0;
    for (uint32_t k = 0; k < kWordBytes; ++k) {
        const std::optional<uint8_t> b = U8(off + k);
        if (!b) return std::nullopt;
        v |= uint32_t(*b) << (kByteBits * k);
    }
    return int32_t(v);
}

bool OverlaidPlayer::PutU8(uint32_t off, uint8_t v) {
    size_t hero = 0;
    uint32_t at = 0;
    if (!Locate(off, hero, at)) return false;
    std::array<uint8_t, game::kHeroStateSize> b{};
    game::HeroToBytes(g_.heroes[hero], b.data());
    b[at] = v;
    game::HeroFromBytes(b.data(), g_.heroes[hero]);
    return true;
}

bool OverlaidPlayer::PutI32(uint32_t off, int32_t v) {
    // All four bytes known first: a write the model cannot hold in full is refused before any byte changes.
    for (uint32_t k = 0; k < kWordBytes; ++k) {
        size_t hero = 0;
        uint32_t at = 0;
        if (!Locate(off + k, hero, at)) return false;
    }
    for (uint32_t k = 0; k < kWordBytes; ++k) PutU8(off + k, uint8_t(uint32_t(v) >> (kByteBits * k)));
    return true;
}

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

}  // namespace h3::map
