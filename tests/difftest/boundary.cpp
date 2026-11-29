#include "difftest/boundary.h"

#include <algorithm>
#include <unordered_map>
#include <utility>

namespace bv {
namespace {

const std::unordered_map<uint32_t, std::vector<uint32_t>>& Table() {
    static const std::unordered_map<uint32_t, std::vector<uint32_t>> kTable = {
#include "difftest/boundary_values.inc"
    };
    return kTable;
}

}  // namespace

const std::vector<uint32_t>& Constants(uint32_t gog) {
    static const std::vector<uint32_t> kNone;
    const auto it = Table().find(gog);
    return it == Table().end() ? kNone : it->second;
}

std::vector<int32_t> Candidates(const std::vector<uint32_t>& gogFunctions, int32_t lo, int32_t hi) {
    std::vector<int64_t> all = {0, -1, 1, lo, hi, int64_t(lo) + 1, int64_t(hi) - 1};
    for (const uint32_t f : gogFunctions)
        for (const uint32_t c : Constants(f)) {
            const int64_t k = int32_t(c);
            all.push_back(k - 1), all.push_back(k), all.push_back(k + 1);
        }
    std::vector<int32_t> out;
    for (const int64_t v : all)
        if (v >= lo && v <= hi) out.push_back(int32_t(v));
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    return out;
}

}  // namespace bv
