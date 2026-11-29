#pragma once
// Small helpers of the save writers: the original copies a field into a stack slot and writes 1, 2 or 4 bytes of it.
#include <cstdint>
#include <cstring>

#include "h3/io/le.h"
#include "h3/save/save_game.h"

namespace h3::save::io {

inline int32_t Byte(SaveFile& f, uint8_t v) { return f.Write(&v, 1); }
inline int32_t Word(SaveFile& f, uint16_t v) {
    uint8_t b[2];
    ::h3::io::PutLe(b, v);
    return f.Write(b, 2);
}
// The low n bytes of a dword (little endian).
inline int32_t Dword(SaveFile& f, uint32_t v, int32_t n = 4) {
    uint8_t b[4];
    ::h3::io::PutLe(b, v);
    return f.Write(b, n);
}
// The original's "CMP EAX, n; JC fail": an unsigned compare, so a negative result passes.
inline bool Short(int32_t written, uint32_t n) { return uint32_t(written) < n; }
inline uint32_t U32(const uint8_t* p) { return ::h3::io::GetLe<uint32_t>(p); }

}  // namespace h3::save::io
