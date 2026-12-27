#pragma once
// SoD_SP's ResourcesFormat (Options::SodSp::resourcesFormat): long numbers that are easier to read.
#include <cstdint>
#include <cstdio>
#include <string>

#include "h3/mod/options.h"

namespace h3::mod {

// The numbers up to this one stay as the game prints them.
inline constexpr int32_t kSodSpPlainNumber = 999;

// The option in force: single player only.
inline bool SodSpNumbers() { return SodSp(&Options::SodSp::resourcesFormat) && !Multiplayer(); }

// FUN_100376c0: a comma before every three digits from the right ("-1,234,567").
inline std::string SodSpCommas(int32_t value) {
    constexpr int kGroup = 3;
    std::string s = std::to_string(value);
    const int first = value < 0 ? 1 : 0;
    for (int at = int(s.size()) - kGroup; at > first; at -= kGroup) s.insert(size_t(at), 1, ',');
    return s;
}

// The resource bar's number (handler 0x1000ae20): whole up to a million, then in thousands and in millions, the unit
// highlighted by the font ("12,345{k}"). `value` above kSodSpPlainNumber.
inline std::string SodSpBarNumber(int32_t value) {
    constexpr int32_t kThousand = 1000, kMillion = 1000000, kBillion = 1000000000, kInThousands = 100 * kMillion;
    constexpr size_t kLongest = 32;
    char buf[kLongest];
    const int millions = int(value / kMillion % kThousand), thousands = int(value / kThousand % kThousand);
    if (value < kMillion)
        std::snprintf(buf, sizeof buf, "%d,%03d", int(value / kThousand), int(value % kThousand));
    else if (value < kInThousands)
        std::snprintf(buf, sizeof buf, "%d,%03d{k}", millions, thousands);
    else if (value < kBillion)
        std::snprintf(buf, sizeof buf, "%d{M}", millions);
    else
        std::snprintf(buf, sizeof buf, "%d,%03d{M}", int(value / kBillion), millions);
    return buf;
}

}  // namespace h3::mod
