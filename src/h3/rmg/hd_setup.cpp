#include "h3/rmg/hd_setup.h"

#include <vector>

namespace h3::rmg {

int32_t DrawRoadType(const RoadTicks& ticks, Random& rng) {
    const int drawn = rng.Next();
    std::vector<int32_t> kinds;
    for (int32_t i = 0; i < int32_t(ticks.size()); ++i)
        if (ticks[size_t(i)]) kinds.push_back(i + 1);
    return kinds.empty() ? HdMapSetup::kNoRoads : kinds[size_t(drawn) % kinds.size()];
}

int32_t HdPlusMapSeed(const std::tm& utc, uint32_t ticks, Random& own) {
    constexpr uint32_t kSecondsMask = 0x1ffffff, kSecondsShift = 6, kPairShift = 4, kYearMask = 0xf, kSeedMask = 0x7fffffff;
    constexpr int kFirstYear = 2017 - 1900;
    own.Seed(ticks);
    const uint32_t minutes = uint32_t((utc.tm_yday * 24 + utc.tm_hour) * 60 + utc.tm_min);
    const uint32_t seconds = minutes * 60 + (uint32_t(utc.tm_sec) ^ uint32_t(own.Range(1, 59)));
    const uint32_t pair = uint32_t(own.Range(0, 3));
    return int32_t(((seconds & kSecondsMask) << kSecondsShift | pair << kPairShift |
                    (uint32_t(utc.tm_year - kFirstYear) & kYearMask)) & kSeedMask);
}

}  // namespace h3::rmg
