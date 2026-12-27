#pragma once
// A little-endian, least-significant-bit-first bit reader: the bitstream order of Smacker and Bink files (bit 0 of
// byte 0 first). Reading past the end yields zero bits and sets Overrun(); the decoders check it after each unit.
#include <cstddef>
#include <cstdint>

namespace app::media {

constexpr size_t kBitsPerByte = 8;

class BitReader {
public:
    BitReader() = default;
    BitReader(const uint8_t* data, size_t size) : data_(data), size_(size) {}

    uint32_t Bit() {
        const size_t byte = pos_ / kBitsPerByte;
        if (byte >= size_) {
            overrun_ = true;
            ++pos_;
            return 0;
        }
        const uint32_t b = (data_[byte] >> (pos_ % kBitsPerByte)) & 1u;
        ++pos_;
        return b;
    }
    // n in 0..32; the first bit read is the value's lowest.
    uint32_t Bits(int n) {
        uint32_t v = 0;
        for (int i = 0; i < n; ++i) v |= Bit() << i;
        return v;
    }
    void Skip(size_t n) { pos_ += n; }
    size_t Position() const { return pos_; }
    size_t SizeBits() const { return size_ * kBitsPerByte; }
    bool Overrun() const { return overrun_ || pos_ > size_ * kBitsPerByte; }
    // To the next multiple of 32 bits from the start (Bink's planes start on one).
    void AlignTo32() {
        constexpr size_t kAlign = 32;
        pos_ = (pos_ + kAlign - 1) / kAlign * kAlign;
    }

private:
    const uint8_t* data_ = nullptr;
    size_t size_ = 0;
    size_t pos_ = 0;
    bool overrun_ = false;
};

}  // namespace app::media
