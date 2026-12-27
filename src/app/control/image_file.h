#pragma once
// The control API's screenshots (ui.screenshot): the 16-bit RGB565 frame as a 24-bit PNG or BMP. Portable; the PNG is
// written with stored (uncompressed) deflate blocks, so it needs no compressor and stays exact.
#include <cstdint>
#include <string>
#include <vector>

#include "h3/ui/bitmap16.h"

namespace app::control {

// The RGB565 pixels (row by row from the top) as 8-bit RGB triplets, each channel scaled as Platform::SaveBmp does.
std::vector<uint8_t> Rgb565ToRgb(const uint16_t* pixels, int width, int height);

// A frame of either format: the 32-bit pixels' channels as they are.
std::vector<uint8_t> SurfaceToRgb(const h3::ui::Bitmap16& frame);

// The file images.
std::vector<uint8_t> EncodePng(const std::vector<uint8_t>& rgb, int width, int height);
std::vector<uint8_t> EncodeBmp(const std::vector<uint8_t>& rgb, int width, int height);

// zlib's CRC-32 and Adler-32 (the PNG's checks).
uint32_t Crc32(const uint8_t* data, size_t size, uint32_t crc = 0);
uint32_t Adler32(const uint8_t* data, size_t size, uint32_t adler = 1);

bool WriteFileBytes(const std::string& path, const std::vector<uint8_t>& bytes);

}  // namespace app::control
