#pragma once
// The VC6 STL std::sort the original instantiates for its own comparators (the combat AI's move order, the AI's
// spell values, the hero meeting's spell list): the order of equal elements is the original's, which MSVC 2019's
// std::sort (a 32-element insertion threshold, another partition) does not keep.
#include <cstddef>
#include <utility>
#include <vector>

namespace h3 {

// The VC6 STL std::sort (introsort without the depth limit): while more than 16 elements, a median-of-three
// unguarded partition recursing into the smaller part; then insertion sort of the first 16 and unguarded insertion of
// the rest. The order of equal elements is the original's.
template <class T, class Less>
void Vc6Sort(std::vector<T>& v, Less less) {
    constexpr ptrdiff_t kSortMax = 16;
    auto unguardedInsert = [&](ptrdiff_t last, T value) {
        for (ptrdiff_t m = last; less(value, v[size_t(--m)]); last = m) v[size_t(last)] = v[size_t(m)];
        v[size_t(last)] = value;
    };
    auto insertionSort = [&](ptrdiff_t first, ptrdiff_t last) {
        if (first == last) return;
        for (ptrdiff_t i = first; ++i != last;) {
            T value = v[size_t(i)];
            if (less(value, v[size_t(first)])) {
                for (ptrdiff_t k = i; k > first; --k) v[size_t(k)] = v[size_t(k - 1)];
                v[size_t(first)] = value;
            } else {
                unguardedInsert(i, value);
            }
        }
    };
    auto median = [&](const T& a, const T& b, const T& c) -> T {
        if (less(a, b)) return less(b, c) ? b : less(a, c) ? c : a;
        return less(a, c) ? a : less(b, c) ? c : b;
    };
    auto partition = [&](ptrdiff_t first, ptrdiff_t last, T pivot) {
        for (;; ++first) {
            for (; less(v[size_t(first)], pivot); ++first) {
            }
            for (; less(pivot, v[size_t(--last)]);) {
            }
            if (last <= first) return first;
            std::swap(v[size_t(first)], v[size_t(last)]);
        }
    };
    struct Sorter {
        static void Sort(ptrdiff_t first, ptrdiff_t last, decltype(median)& med, decltype(partition)& part,
                         std::vector<T>& v) {
            while (kSortMax < last - first) {
                const ptrdiff_t mid =
                    part(first, last, med(v[size_t(first)], v[size_t(first + (last - first) / 2)], v[size_t(last - 1)]));
                if (last - mid <= mid - first) {
                    Sort(mid, last, med, part, v);
                    last = mid;
                } else {
                    Sort(first, mid, med, part, v);
                    first = mid;
                }
            }
        }
    };
    const ptrdiff_t n = ptrdiff_t(v.size());
    if (n <= kSortMax) {
        insertionSort(0, n);
        return;
    }
    Sorter::Sort(0, n, median, partition, v);
    insertionSort(0, kSortMax);
    for (ptrdiff_t f = kSortMax; f != n; ++f) unguardedInsert(f, v[size_t(f)]);
}

}  // namespace h3
