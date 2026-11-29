#pragma once
// Boundary values for the random-state generators (the verification block, layer 2; docs/status.md).
//
// The original takes some branches only at one value: `cmp x, K` splits at K, a switch has a case per value, a mask
// test needs that bit. boundary_values.inc (tools/scripts/branch_coverage.py boundary, from the Ghidra export) lists
// per ported original function the constants its comparisons use. A generator draws a field as before and passes it
// through Mix: with probability 1 / share the value is replaced by one of K - 1, K, K + 1 for a constant K of the
// named functions, or by a type limit (0, -1, the range's ends), kept inside [lo, hi] (the range the test may use:
// some values make the image write past its data). The random draws stay the majority, so the old coverage is kept.
#include <cstdint>
#include <initializer_list>
#include <random>
#include <vector>

namespace bv {

// The constants of one original function (GOG address); empty when it has none or is not in the table.
const std::vector<uint32_t>& Constants(uint32_t gog);

// The candidate values of the functions within [lo, hi]: K - 1, K, K + 1 of each constant (as signed 32-bit),
// 0, -1, 1, lo, hi, lo + 1, hi - 1, deduplicated and sorted.
std::vector<int32_t> Candidates(const std::vector<uint32_t>& gogFunctions, int32_t lo, int32_t hi);

// A precomputed candidate list for a generator's field (build it once outside the loop).
class Field {
public:
    Field(const std::vector<uint32_t>& gogFunctions, int32_t lo, int32_t hi, unsigned share = 4)
        : values_(Candidates(gogFunctions, lo, hi)), share_(share) {}
    // `random` most of the time; a boundary value once in `share` draws.
    int32_t operator()(std::mt19937& r, int32_t random) const {
        if (values_.empty() || r() % share_ != 0) return random;
        return values_[r() % values_.size()];
    }
    const std::vector<int32_t>& Values() const { return values_; }

private:
    std::vector<int32_t> values_;
    unsigned share_;
};

}  // namespace bv
