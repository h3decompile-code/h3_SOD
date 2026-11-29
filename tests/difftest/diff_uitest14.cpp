// UI round 14 (campaign, dialogs, RMG rows of re/audit/branch_gaps.csv): small diff tests of single functions.
//
// Diff_Uitest14_Bitmap816: Bitmap816::Bitmap816 GOG 0x44f800 (h3::res::ParsePcx8) for a PCX entry whose header gives
// the data size 0 (a modded LOD): the constructor takes width * height instead (0x44f874). GetBitmap816 reads the
// entry's `size` bytes into a block of operator new(size) and the constructor copies DataSize bytes from it: with
// width * height 0 too (a zero width or height, or a product that wraps to 0 in 32 bits) nothing is read past the
// block, so the picture loads (an empty one); a non-zero product with size 0 reads past a one-byte block (refused).
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/res/pcx.h"
#include "test.h"

namespace {
constexpr uint32_t kBitmap816Ctor = 0x44f800;  // thiscall(name, w, h, data, TPalette16*, size)
constexpr uint32_t kImageNew = 0x616ed2;

template <class T>
T Rd(const uint8_t* p, int off) {
    T v;
    std::memcpy(&v, p + off, sizeof(T));
    return v;
}
}  // namespace

TEST(Diff_Uitest14_Bitmap816) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    struct Case {
        int32_t w, h;
    };
    const Case cases[] = {{0, 7}, {9, 0}, {0, 0}, {0x10000, 0x10000}, {-3, 0}, {0, 640}};
    const h3::res::PixelFormat fmt = h3::res::PixelFormat::Rgb565();
    int compared = 0, bad = 0;
    for (const Case& c : cases) {
        const std::string where = "w " + std::to_string(c.w) + " h " + std::to_string(c.h);
        // The LOD entry: the header (size 0, width, height) and the 888 palette.
        std::vector<uint8_t> entry(sizeof(h3::res::PcxHeader) + 0x300);
        const h3::res::PcxHeader hdr{0, c.w, c.h};
        std::memcpy(entry.data(), &hdr, sizeof hdr);
        for (int i = 0; i < 0x300; ++i) entry[sizeof hdr + size_t(i)] = uint8_t(i * 7 + 3);
        h3::res::Pcx8 ours;
        if (!h3::res::ParsePcx8(entry.data(), entry.size(), "crafted.pcx", fmt, ours)) {
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, where + ": ours refused the entry");
            continue;
        }
        // The image's constructor as GetBitmap816 calls it: the data block of operator new(size = 0), a TPalette16
        // (its copy constructor takes the 0x200 colours at +0x1c) made from ours.
        uint8_t* data = ref::CallCdecl<uint8_t*>(kImageNew, 0u);
        std::vector<uint8_t> pal16(0x1c + 0x200, 0);
        std::memcpy(pal16.data() + 0x1c, ours.pal16.data(), 0x200);
        uint8_t* obj = ref::CallCdecl<uint8_t*>(kImageNew, 0x56cu);
        std::memset(obj, 0, 0x56c);
        ref::CallThis<void*>(kBitmap816Ctor, static_cast<void*>(obj), "crafted.pcx", c.w, c.h, static_cast<void*>(data),
                             static_cast<void*>(pal16.data()), 0);
        ++compared;
        std::string d;
        if (Rd<uint32_t>(obj, 0x1c) != ours.bufSize) d += " data size";
        if (Rd<int32_t>(obj, 0x24) != ours.width || Rd<int32_t>(obj, 0x28) != ours.height) d += " size";
        if (Rd<int32_t>(obj, 0x2c) != ours.scanline) d += " scanline";
        if (Rd<uint32_t>(obj, 0x20) != uint32_t(ours.width) * uint32_t(ours.height)) d += " pixel count";
        if (!ours.pixels.empty()) d += " pixels";
        if (std::memcmp(obj + 0x50, ours.pal16.data(), 0x200) != 0) d += " palette 16";
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, where + ":" + d);
        // Destroyed (the scalar deleting destructor frees the object and its data), the size-0 block freed.
        ref::CallThis<void>(Rd<uint32_t>(Rd<const uint8_t*>(obj, 0), 0), static_cast<void*>(obj), 1);
        ref::CallCdecl<void>(0x60ab30, static_cast<void*>(data));
    }
    // A non-zero product with size 0: the original copies past the block (unknown memory): ours refuses.
    {
        std::vector<uint8_t> entry(sizeof(h3::res::PcxHeader) + 0x300, 0);
        const h3::res::PcxHeader hdr{0, 4, 4};
        std::memcpy(entry.data(), &hdr, sizeof hdr);
        h3::res::Pcx8 ours;
        CHECK(!h3::res::ParsePcx8(entry.data(), entry.size(), "crafted.pcx", fmt, ours));
    }
    std::printf("  %d size-0 entries compared\n", compared);
    CHECK_EQ(bad, 0);
}
