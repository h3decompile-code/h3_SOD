#pragma once
// The resources' vtable slot 2, getSize: the bytes a cached resource holds (its object plus the data it owns). Only the
// vtables name them: the retail ResourceManager never asks (its cache is not budgeted), so the game never calls
// them. Ported for completeness: the object sizes are the original's (sizeof of its classes), the data size the field
// the original reads (named after the object's offset). Our resource cache (h3/res) keeps its own objects.
#include <cstdint>

namespace h3::res {

// Bitmap24Bit::getSize GOG 0x44f180: m_dataSize (+0x1c) + sizeof(Bitmap24Bit) 0x30.
inline uint32_t Bitmap24Size(uint32_t dataSize) { return dataSize + 0x30; }
// Bitmap816::getSize GOG 0x44fe30: DataSize (+0x1c) + sizeof(Bitmap816) 0x56c (its 256-colour palettes inside).
inline uint32_t Bitmap816Size(uint32_t dataSize) { return dataSize + 0x56c; }
// CSprite::getSize GOG 0x47bd50: sizeof(CSprite) 0x38 (its frames are resources of their own).
inline uint32_t SpriteSize() { return 0x38; }
// CSpriteFrame::getSize GOG 0x47c560: DataSize (+0x1c) + sizeof(CSpriteFrame) 0x48.
inline uint32_t SpriteFrameSize(uint32_t dataSize) { return dataSize + 0x48; }
// TPalette16::getSize GOG 0x522b40: sizeof(TPalette16) 0x21c.
inline uint32_t Palette16Size() { return 0x21c; }
// TPalette24::getSize GOG 0x522f70: sizeof(TPalette24) 0x31c.
inline uint32_t Palette24Size() { return 0x31c; }
// sample::getSize GOG 0x566e90: memSample.m_size (+0x24) + sizeof(sample) 0x34.
inline uint32_t SampleSize(uint32_t dataSize) { return dataSize + 0x34; }
// TTextResource::getSize GOG 0x5bbe20: sizeof(TTextResource) 0x30 + Text.size() - the line vector (+0x20 begin,
// +0x24 end, 4-byte pointers; a null begin is an empty vector). The pointers' difference is shifted arithmetically.
inline uint32_t TextResourceSize(uint32_t linesBegin, uint32_t linesEnd) {
    if (!linesBegin) return 0x30;
    return uint32_t(int32_t(linesEnd - linesBegin) >> 2) + 0x30;
}
// TSpreadsheetResource::getSize GOG 0x5bc160: m_dataSize (+0x30) + sizeof(TSpreadsheetResource) 0x34.
inline uint32_t SpreadsheetResourceSize(uint32_t dataSize) { return dataSize + 0x34; }

}  // namespace h3::res
