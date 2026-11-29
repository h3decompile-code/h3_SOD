#pragma once
// The Victor image library's PCX reader (ZSoft PCX, homm3-decomp victor*.cpp) and the two importers the resource
// manager's disk branch builds on: a picture file in the data directory (g_resourcePath + name) takes the place of the
// LOD entry for GetBitmap816 and GetBitmap16 (loose .pcx files of mods). GOG addresses:
//   victor.cpp: allocimage 0x603590, victorAllocateImage 0x6035c0, freeimage 0x6037a0, victorUploadPalette 0x603810,
//     victorValidateImage 0x6038b0, victorValidateBitmap 0x6039a0, victorInitializeGrayscalePalette 0x6039c0,
//     victorMinimumDimensions 0x603ac0, victorReleaseNothing 0x603b10;
//   victor_loadpcx.cpp: loadpcx 0x603e00; victor_pcxinfo.cpp: pcxinfo 0x6042a0, victorReadPcxPalette 0x6043d0;
//   victor_pcx_kernels.cpp: victorDecodeRleBytes 0x604510, victorUnpackFourPlanes 0x604570,
//     victorConvertRgbPlanesToBgr 0x6045e0; victor_flip.cpp: flipimage 0x603b20;
//   bitmap816.cpp: Bitmap816::Bitmap816(name, path, bits, shifts) 0x44f8d0, importPCXFile 0x44fa40;
//   bitmap24.cpp: Bitmap24Bit::Bitmap24Bit(name, path) 0x44ee00, importPCXFile 0x44eef0.
// The image is a bottom-up DIB in one GlobalAlloc block (BITMAPINFOHEADER, the palette, the pixels); the game never
// asks for a DIB section (g_victorUseDibSection 0), so there is no GDI bitmap and victorUploadPalette does nothing.
//
// Not reproduced (nullopt): what reads memory the original never wrote or reads past a block - a file shorter than
// the 128-byte header whose first bytes pass the signature test, the data ending before the last row (rows left as
// GlobalAlloc gave them; LoadPcx itself keeps them), a row whose run-length data reaches past the bytes read, an image row wider than the
// file's bytes per line, a 1-bit image in the importers (they read 8 / 24 bits per pixel of it; LoadPcx
// itself fills one), an invalid plane layout (loadpcx
// refuses, the importer copies the untouched buffer), an importer whose image has a different layout than it copies
// (Bitmap816 of a 24-bit file reads its palette from the pixels' padding, Bitmap24Bit of an 8-bit one reads three
// bytes per pixel), sizes the allocations cannot take, and a path + name longer than the importer's buffer.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "h3/res/pcx.h"

namespace h3::res::victor {

// PcxData (pcxinfo's result).
struct PcxData {
    int32_t version = 0;
    uint32_t width = 0, length = 0;
    int32_t bitsPerPixel = 0, planes = 0, bytesPerLine = 0, paletteType = 0, vbitcount = 0;
};

// pcxinfo GOG 0x6042a0 over the file's bytes: 0, or -16 when the manufacturer is not 10 or the encoding not 1.
// nullopt: the header's bytes the test reads are past a short file (uninitialized stack in the original).
std::optional<int> PcxInfo(const std::vector<uint8_t>& file, PcxData& d);

// imgdes with its GlobalAlloc block (BITMAPINFOHEADER, RGBQUAD palette, pixels).
struct Image {
    std::vector<uint8_t> block;
    bool allocated = false;
    uint32_t ibuff = 0;  // the pixels' offset in block
    uint32_t stx = 0, sty = 0, endx = 0, endy = 0, buffwidth = 0;
    int colors = 0, imgtype = 0;
    int32_t biWidth = 0, biHeight = 0;
    uint16_t bitCount = 0;
    uint32_t clrUsed = 0, compression = 0;
    uint8_t* Pal(int i) { return block.data() + 40 + 4 * size_t(i); }  // B, G, R, reserved (after the 40-byte header)
};

// allocimage GOG 0x603590 -> victorAllocateImage GOG 0x6035c0 (useDibSection 0): 0, an error code, or 1 for a block
// this port does not take (not reproduced). The pixels are zeroed here (GlobalAlloc leaves them undefined).
int AllocImage(Image& img, int width, int height, int bitsPerPixel);

// loadpcx GOG 0x603e00 into an allocated image. nullopt: not reproduced (see above). rowsLeft (optional): the rows the
// file's data did not reach - they keep the block's bytes; without it such a file is refused.
std::optional<int> LoadPcx(const std::vector<uint8_t>& file, Image& img, uint32_t* rowsLeft = nullptr);

// victorDecodeRleBytes GOG 0x604510: count bytes of PCX run-length data from source into destination; a run that
// does not fit is cut, its rest written back over its two source bytes (0xc0 | rest) for the next call. Returns the
// source bytes taken.
int DecodeRleBytes(uint8_t* destination, uint8_t* source, int count);

// victorInsertBits GOG 0x604720 (destination, source, offset, count): count bits of source into destination from bit
// offset & 7 (the bits before the range and after it kept). victorExtractBits GOG 0x6047b0: count bits of source from
// bit offset & 7, left-aligned into destination, the bits past the range cleared. The 1-bit paths of flipimage and
// loadpcx call them (both refused here, see victor.cpp); Diff_VictorBits compares them with the image's. A count
// whose last byte index ((offset & 7) + count - 1) / 8 is negative reads before destination, as in the original.
void InsertBits(uint8_t* destination, const uint8_t* source, int offset, int count);
void ExtractBits(uint8_t* destination, const uint8_t* source, int offset, int count);

// Bitmap816::Bitmap816(name, path, rBits, rShift, gBits, gShift, bBits, bShift) GOG 0x44f8d0 with importPCXFile
// GOG 0x44fa40: the file's indices and its palette converted by the bit depths (the 888 palette stays undefined: the
// constructor never sets it). A file pcxinfo refuses gives an empty bitmap (0 x 0, no pixels).
struct DiskPcx8 {
    Pcx8 pcx;
    bool pal888Undefined = true;  // TPalette24's default constructor leaves it as allocated
};
std::optional<DiskPcx8> ImportPcx8(const std::vector<uint8_t>& file, const std::string& path, const std::string& name,
                                   const PixelFormat& fmt);
// Bitmap24Bit::Bitmap24Bit(name, path) GOG 0x44ee00 with importPCXFile GOG 0x44eef0: the file's B, G, R rows.
std::optional<Pcx24> ImportPcx24(const std::vector<uint8_t>& file, const std::string& path, const std::string& name);

}  // namespace h3::res::victor
