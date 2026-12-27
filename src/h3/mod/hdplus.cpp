#include "h3/mod/hdplus.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

namespace h3::mod {

namespace {
// The seed SoD_SP shows HD+ in place of -1 with OriginalRNG on (0x1000a2b0); it takes it back before the original runs.
constexpr int32_t kHiddenSeed = 0xbad4d;
constexpr uint32_t kSeedLevelBase = 0x4d;
constexpr int kSeedColumnShift = 16, kSeedRowShift = 8;  // x << 16 | y << 8 | z + 0x4d
}  // namespace

Random& HdPlusStream() {
    static Random stream;
    return stream;
}

uint32_t MapSeedPart(const std::string& mapName, int32_t mapSize) {
    uint32_t hash = uint32_t(mapSize);
    uint32_t v;
    const size_t dwords = std::strlen(mapName.c_str()) / sizeof v;
    for (size_t k = 0; k < dwords; ++k) {
        std::memcpy(&v, mapName.data() + k * sizeof v, sizeof v);
        hash ^= v;
    }
    return hash;
}

uint32_t PlaceSeed(uint32_t seed, bool Options::SodSp::*option, const std::string& mapName, int32_t mapSize) {
    if (!HdPlusInPlaceOf(option)) return seed;
    NoteChange("HD+: a battle's seed with the map's name");
    return seed ^ MapSeedPart(mapName, mapSize);
}

int32_t DefendingPlayer(int32_t rightPlayer, bool hero, int32_t heroOwner) {
    if (!hero || heroOwner == rightPlayer || !HdPlusBehind()) return rightPlayer;
    NoteChange("HD+: a hero defends an ally's town for its own player");
    return heroOwner;
}

int32_t SeedBattle(int32_t seed, int32_t x, int32_t y, int32_t z, const std::string& mapName, int32_t mapSize,
                   Random& game, bool& seeded) {
    seeded = false;
    if (!HdPlusBehind()) return seed;
    if (seed == -1 && SodSp(&Options::SodSp::originalRng)) {
        HdPlusStream().Seed(uint32_t(kHiddenSeed));
        return seed;
    }
    if (seed == -1) {
        const uint32_t place = uint32_t(x) << kSeedColumnShift | uint32_t(y) << kSeedRowShift | (uint32_t(z) + kSeedLevelBase);
        seed = int32_t(place ^ MapSeedPart(mapName, mapSize));
        game.Seed(uint32_t(seed));
        seeded = true;
        NoteChange("HD+: a battle's seed of its place");
    }
    HdPlusStream().Seed(uint32_t(seed));
    return seed;
}

std::string RoundLine(const std::string& text, int32_t turnNumber) {
    // The handler's frame: a string buffer of 32 bytes, the number's 24 bytes right behind it.
    constexpr size_t kText = 32, kNumber = 24, kKept = 31, kRoom = kText + kNumber;
    char frame[kRoom] = {};
    size_t length = std::min(std::strlen(text.c_str()), kKept);
    std::memcpy(frame, text.data(), length);
    const auto append = [&](const char* s) {  // the length first, then the bytes, then the end
        const size_t n = std::strlen(s);
        std::memmove(frame + length, s, n);
        length += n;
        frame[length] = 0;
    };
    append(" {(");
    char number[kNumber];
    std::snprintf(number, sizeof number, "%d", int(uint32_t(turnNumber) + 1u));
    std::memcpy(frame + kText, number, std::strlen(number) + 1);
    append(frame + kText);
    append(")}");
    return frame;
}

}  // namespace h3::mod
