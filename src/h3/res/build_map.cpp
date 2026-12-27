#include "h3/res/build_map.h"

#include <algorithm>
#include <iterator>

namespace h3::res {

namespace {
#include "h3/res/gog_map.inc"

// The range holding a, or nullptr.
template <size_t N>
const BuildRange* Find(const BuildRange (&ranges)[N], uint32_t a) {
    const BuildRange* it = std::upper_bound(std::begin(ranges), std::end(ranges), a,
                                            [](uint32_t v, const BuildRange& r) { return v < r.first; });
    if (it == std::begin(ranges)) return nullptr;
    --it;
    return a < it->end ? it : nullptr;
}
}  // namespace

std::optional<uint32_t> GogFromEng(uint32_t eng) {
    if (const BuildRange* r = Find(kGogCode, eng)) return uint32_t(int64_t(eng) + r->delta);
    if (const BuildRange* r = Find(kGogData, eng)) return uint32_t(int64_t(eng) + r->delta);
    return std::nullopt;
}

std::optional<uint32_t> EngFromGog(uint32_t gog) {
    // The deltas differ, so the ranges are not sorted by their GOG addresses.
    const auto in = [gog](const BuildRange& r) {
        const int64_t eng = int64_t(gog) - r.delta;
        return eng >= int64_t(r.first) && eng < int64_t(r.end);
    };
    for (const BuildRange& r : kGogCode)
        if (in(r)) return uint32_t(int64_t(gog) - r.delta);
    for (const BuildRange& r : kGogData)
        if (in(r)) return uint32_t(int64_t(gog) - r.delta);
    return std::nullopt;
}

}  // namespace h3::res
