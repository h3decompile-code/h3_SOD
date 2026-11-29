#pragma once
// Little-endian field codecs for the classic file formats (saves, maps, campaigns, the network game state). Every
// multi-byte value is encoded byte by byte, so the bytes in a file never depend on the host's struct layout, padding,
// pointer size or byte order: a record is written and read field by field, never by copying the struct
// (docs/architecture-plan.md 3.4: the classic files keep their 4-byte fields on x64). The inventory of the places that
// still copy records whole is re/notes/io-struct-copies.md.
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace h3::io {

constexpr size_t kBitsPerByte = 8;

// An integral value as sizeof(T) little-endian bytes.
template <class T>
constexpr void PutLe(uint8_t* p, T v) {
    static_assert(std::is_integral_v<T>, "an integral field");
    using U = std::make_unsigned_t<T>;
    const U u = U(v);
    for (size_t i = 0; i < sizeof(T); ++i) p[i] = uint8_t(uint64_t(u) >> (kBitsPerByte * i));
}

template <class T>
constexpr T GetLe(const uint8_t* p) {
    static_assert(std::is_integral_v<T>, "an integral field");
    using U = std::make_unsigned_t<T>;
    uint64_t u = 0;
    for (size_t i = 0; i < sizeof(T); ++i) u |= uint64_t(p[i]) << (kBitsPerByte * i);
    return T(U(u));
}

// n values of an integral array, each as sizeof(T) little-endian bytes (n · sizeof(T) bytes).
template <class T>
constexpr void PutLeArray(uint8_t* p, const T* a, size_t n) {
    for (size_t i = 0; i < n; ++i) PutLe(p + i * sizeof(T), a[i]);
}

template <class T>
constexpr void GetLeArray(const uint8_t* p, T* a, size_t n) {
    for (size_t i = 0; i < n; ++i) a[i] = GetLe<T>(p + i * sizeof(T));
}

}  // namespace h3::io
