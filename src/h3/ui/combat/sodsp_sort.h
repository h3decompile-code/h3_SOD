#pragma once
// The sort SoD_SP's orders of moves go through. Their comparisons are not consistent, so the result depends on the
// algorithm's steps, which are reproduced here (sodsp_hints.cpp, sodsp_queue.cpp).
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace h3::ui {

// The C runtime's qsort 0x10040f90 (the UCRT's): a median-of-three quicksort, 8 entries or fewer by the selection
// sort 0x10040eb0, the smaller part first.
inline constexpr int32_t kSelectionSortSize = 8;
template <class Entry, size_t N, class Compare>
void RuntimeSort(std::array<Entry, N>& v, Compare compare) {
    auto comp = [&](int32_t a, int32_t b) { return compare(v[size_t(a)], v[size_t(b)]); };
    auto swap = [&v](int32_t a, int32_t b) {
        if (a != b) std::swap(v[size_t(a)], v[size_t(b)]);
    };
    constexpr size_t kPartsKept = 30;
    std::array<std::pair<int32_t, int32_t>, kPartsKept> stack{};
    size_t depth = 0;
    int32_t lo = 0, hi = int32_t(N) - 1;
    for (;;) {
        const int32_t size = hi - lo + 1;
        if (size <= kSelectionSortSize) {
            for (; hi > lo; --hi) {
                int32_t max = lo;
                for (int32_t p = lo + 1; p <= hi; ++p)
                    if (comp(p, max) > 0) max = p;
                swap(max, hi);
            }
        } else {
            int32_t mid = lo + size / 2;
            if (comp(lo, mid) > 0) swap(lo, mid);
            if (comp(lo, hi) > 0) swap(lo, hi);
            if (comp(mid, hi) > 0) swap(mid, hi);
            int32_t up = lo, down = hi;
            for (;;) {
                if (mid > up) do ++up; while (up < mid && comp(up, mid) <= 0);
                if (mid <= up) do ++up; while (up <= hi && comp(up, mid) <= 0);
                do --down; while (down > mid && comp(down, mid) > 0);
                if (down < up) break;
                swap(up, down);
                if (mid == down) mid = up;
            }
            ++down;
            if (mid < down) do --down; while (down > mid && comp(down, mid) == 0);
            if (mid >= down) do --down; while (down > lo && comp(down, mid) == 0);
            if (down - lo >= hi - up) {
                if (lo < down) stack[depth++] = {lo, down};
                if (up < hi) {
                    lo = up;
                    continue;
                }
            } else {
                if (up < hi) stack[depth++] = {up, hi};
                if (lo < down) {
                    hi = down;
                    continue;
                }
            }
        }
        if (depth == 0) return;
        --depth;
        lo = stack[depth].first, hi = stack[depth].second;
    }
}

}  // namespace h3::ui
