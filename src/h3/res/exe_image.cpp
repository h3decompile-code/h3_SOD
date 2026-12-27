#include "h3/res/exe_image.h"

#include <cstring>
#include <fstream>
#include <iterator>

namespace h3::res {
namespace {
template <class T>
bool Read(const std::vector<uint8_t>& f, size_t at, T& out) {
    if (at > f.size() || f.size() - at < sizeof(T)) return false;
    std::memcpy(&out, f.data() + at, sizeof(T));
    return true;
}
// PE optional header (32-bit): the data directory count and the directories (8 bytes each) after it.
constexpr size_t kOptDirCountOffset = 92, kOptDirsOffset = 96, kDirEntrySize = 8;
constexpr uint32_t kDirImportAddressTable = 12;  // IMAGE_DIRECTORY_ENTRY_IAT
}  // namespace

bool ExeImage::Open(const std::string& path) {
    file_.clear();
    sections_.clear();
    std::ifstream in(path, std::ios::binary);
    if (!in) return false;
    std::vector<uint8_t> f((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    uint32_t pe = 0, imageBase = 0;
    uint16_t machine = 0, nsec = 0, optSize = 0;
    if (!Read(f, 0x3c, pe) || !Read(f, pe + 4, machine) || machine != 0x14c) return false;
    if (!Read(f, pe + 6, nsec) || !Read(f, pe + 20, optSize) || !Read(f, pe + 24 + 28, imageBase)) return false;
    // The import address table (data directory 12): the loader writes the DLL functions' addresses there, in .rdata.
    uint32_t iat = 0, iatSize = 0, dirCount = 0;
    const size_t opt = size_t(pe) + 24;  // the optional header follows the PE signature and the file header
    const size_t iatDir = kOptDirsOffset + kDirImportAddressTable * kDirEntrySize;
    if (optSize >= iatDir + kDirEntrySize && Read(f, opt + kOptDirCountOffset, dirCount) &&
        dirCount > kDirImportAddressTable) {
        if (!Read(f, opt + iatDir, iat) || !Read(f, opt + iatDir + sizeof(uint32_t), iatSize)) return false;
        if (iat) iat += imageBase;
    }
    std::vector<Section> secs;
    for (uint32_t i = 0; i < nsec; ++i) {
        const size_t o = size_t(pe) + 24 + optSize + 40 * i;
        // IMAGE_SECTION_HEADER: VirtualSize, VirtualAddress, SizeOfRawData, PointerToRawData, Characteristics.
        constexpr size_t kVirtualSize = 8, kVirtualAddress = 12, kRawSize = 16, kRawOffset = 20, kFlags = 36;
        uint32_t virtualSize, va, rawSize, rawOff, flags;
        if (!Read(f, o + kVirtualSize, virtualSize) || !Read(f, o + kVirtualAddress, va) || !Read(f, o + kRawSize, rawSize) ||
            !Read(f, o + kRawOffset, rawOff) || !Read(f, o + kFlags, flags))
            return false;
        if (rawOff > f.size() || f.size() - rawOff < rawSize) return false;
        // The loader copies min(raw, virtual) bytes of a section; the rest of its pages are zero in memory (the file's
        // padding after the virtual size, e.g. GOG .text 0x639612..0x63a000, is not what the running exe holds).
        if (virtualSize && virtualSize < rawSize)
            std::memset(f.data() + rawOff + virtualSize, 0, rawSize - virtualSize);
        secs.push_back({imageBase + va, rawSize, rawOff, flags});
    }
    file_ = std::move(f);
    sections_ = std::move(secs);
    iat_ = iat;
    iatSize_ = iat ? iatSize : 0;
    return true;
}

const uint8_t* ExeImage::At(uint32_t va, size_t n) const {
    for (const Section& s : sections_)
        if (va >= s.va && va - s.va < s.rawSize && s.rawSize - (va - s.va) >= n) return file_.data() + s.rawOffset + (va - s.va);
    return nullptr;
}

bool ExeImage::InImportTable(uint32_t va, size_t n) const {
    return iatSize_ && uint64_t(va) + n > iat_ && va < uint64_t(iat_) + iatSize_;
}

const uint8_t* ExeImage::AtConstant(uint32_t va, size_t n) const {
    if (InImportTable(va, n)) return nullptr;
    constexpr uint32_t kWrite = 0x80000000u, kExecute = 0x20000000u, kCode = 0x20u;  // IMAGE_SCN_MEM_WRITE, ..
    for (const Section& s : sections_)
        if (va >= s.va && va - s.va < s.rawSize && s.rawSize - (va - s.va) >= n)
            return (s.flags & (kWrite | kExecute | kCode)) ? nullptr : file_.data() + s.rawOffset + (va - s.va);
    return nullptr;
}

const uint8_t* ExeImage::AtReadOnly(uint32_t va, size_t n) const {
    if (InImportTable(va, n)) return nullptr;
    constexpr uint32_t kWrite = 0x80000000u;  // IMAGE_SCN_MEM_WRITE
    for (const Section& s : sections_)
        if (va >= s.va && va - s.va < s.rawSize && s.rawSize - (va - s.va) >= n)
            return (s.flags & kWrite) ? nullptr : file_.data() + s.rawOffset + (va - s.va);
    return nullptr;
}

bool ExeImage::ReadOnlyString(uint32_t va, std::string& out) const {
    out.clear();
    for (uint32_t a = va;; ++a) {
        const uint8_t* p = AtReadOnly(a, 1);
        if (!p) return false;
        if (*p == 0) return true;
        out.push_back(char(*p));
    }
}

uint32_t ExeImage::U32(uint32_t va) const {
    const uint8_t* p = At(va, 4);
    uint32_t v = 0;
    if (p) std::memcpy(&v, p, 4);
    return v;
}

std::string ExeImage::CString(uint32_t va) const {
    std::string s;
    if (!va) return s;
    for (;; ++va) {
        const uint8_t* p = At(va, 1);
        if (!p || *p == 0) break;
        s.push_back(char(*p));
    }
    return s;
}

}  // namespace h3::res
