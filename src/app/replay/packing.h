#pragma once
// What the recording's file (re/notes/replay-format.md) is packed with: numbers of variable length, deflate, the lines of the steps, and
// the difference of two states. No Windows, no game: only bytes.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace app::replay {

using Bytes = std::vector<uint8_t>;

void PutNumber(Bytes& out, uint64_t v);       // 7 bits a byte, the low ones first
void PutSigned(Bytes& out, int64_t v);        // small ones of either sign short
void PutWord(Bytes& out, uint64_t v, int n);  // `n` bytes, little-endian

// Reads what the above wrote; `ok` goes false at the first thing that is not there, and every read after it gives 0.
struct ByteReader {
    const uint8_t* p = nullptr;
    size_t left = 0;
    bool ok = true;
    explicit ByteReader(const Bytes& b) : p(b.data()), left(b.size()) {}
    ByteReader(const uint8_t* data, size_t n) : p(data), left(n) {}
    uint8_t Byte();
    uint64_t Number();
    int64_t Signed();
    uint64_t Word(int n);
    const uint8_t* Take(size_t n);  // nullptr: not so many left
};

uint64_t Fnv(const uint8_t* p, size_t n);
inline uint64_t Fnv(const Bytes& b) { return Fnv(b.data(), b.size()); }

Bytes Deflated(const Bytes& raw);
bool Inflated(const uint8_t* packed, size_t n, size_t rawSize, Bytes& out);

// The lines of "h3rec 2" between two places (at, in, turn, set ...). Every line comes back letter for letter: one that its short form does not
// give back is kept as text.
Bytes PackLines(const std::vector<std::string>& lines);
bool UnpackLines(const Bytes& packed, std::vector<std::string>& out);

// `data` as pieces of `base` and new bytes. Two saved games of one game differ in a thousandth part.
Bytes Difference(const Bytes& base, const Bytes& data);
bool ApplyDifference(const Bytes& base, const Bytes& difference, Bytes& out);

}  // namespace app::replay
