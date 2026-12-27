#include "h3/res/lod.h"

#include "h3/core/text.h"
#include "h3/res/zinflate.h"

namespace h3::res {

// LODFile::~LODFile GOG 0x4fa800.
LodArchive::~LodArchive() { Close(); }

// LODFile::clear GOG 0x4fa590: the entries, the file and the inflate buffer.
void LodArchive::Close() {
    if (file_) std::fclose(file_);
    file_ = nullptr;
    entries_.clear();
}

// LODFile::open GOG 0x4fa8a0 (flags 1: "rb"; the game always opens read-only).
bool LodArchive::Open(const std::string& path) {
    Close();
    file_ = std::fopen(path.c_str(), "rb");
    if (!file_) return false;
    path_ = path;
    // Original: fread(header, 0x5c, 1), resize(count), fread(entries, 0x20, count), fseek(0). It does not check
    // fread results: a short header keeps the bytes it does not reach (the constructor's, or an earlier open's).
    // Not reproduced: entries past a short read are copies of resize's T() temporary, which VC6 leaves uninitialized
    // for a POD (stack garbage); zeros here.
    std::fread(&header_, sizeof(header_), 1, file_);
    entries_.assign(header_.count, LodEntry{});
    if (header_.count) std::fread(entries_.data(), sizeof(LodEntry), header_.count, file_);
    std::fseek(file_, 0, SEEK_SET);
    return true;
}

// LODFile::getItemIndex GOG 0x4fa610: nothing while the archive is not open.
int LodArchive::FindIndex(const char* name) const {
    if (!file_) return -1;
    return FindIndex(entries_.data(), 0, static_cast<uint32_t>(header_.count), name);
}

// LODFile::Find GOG 0x4fa660 (RUS 0x4faa10), iterative. The original's quirks are preserved:
//  - middle = lo + (hi - lo) / 2, name is compared with entries[mid].name via StrCmpI;
//  - if the range is shorter than 5 entries, instead of further halving - a linear scan of [lo, hi) of the CURRENT
//    range (before narrowing); with name < mid the scan goes over [lo, hi), and with name > mid - also over [lo, hi);
//  - with name > mid the new lower bound = mid (not mid + 1).
int LodArchive::FindIndex(const LodEntry* entries, uint32_t lo, uint32_t hi, const char* name) {
    if (lo != hi) {
        uint32_t newLo;
        do {
            uint32_t span = hi - lo;
            uint32_t mid = (span >> 1) + lo;
            int c = StrCmpI(name, entries[mid].name);
            if (c == 0) return static_cast<int>(mid);
            if (c < 0) {
                newLo = lo;
                if (span < 5) {
                    for (; lo < hi; ++lo)
                        if (StrCmpI(name, entries[lo].name) == 0) return static_cast<int>(lo);
                    break;
                }
            } else {
                newLo = mid;
                mid = hi;
                if (span < 5) {
                    for (; lo < hi; ++lo)
                        if (StrCmpI(name, entries[lo].name) == 0) return static_cast<int>(lo);
                    return -1;
                }
            }
            hi = mid;
            lo = newLo;
        } while (newLo != hi);
    }
    return -1;
}

// LODFile::pointAt GOG 0x4faa70 (the entry, seek to its offset) and the uncompressed path of LODFile::read
// GOG 0x4fab20 (fread of the whole entry).
bool LodArchive::ReadRaw(int index, std::vector<uint8_t>& out) const {
    // Inlined here: LODFile::Find GOG 0x4fa660 (pointAt's lookup, by another split: the caller's FindIndex; index)
    if (!file_ || index < 0 || static_cast<size_t>(index) >= entries_.size()) return false;
    const LodEntry& e = entries_[index];
    size_t n = e.packedSize ? e.packedSize : e.size;
    out.resize(n);
    if (std::fseek(file_, static_cast<long>(e.offset), SEEK_SET) != 0) return false;
    return n == 0 || std::fread(out.data(), 1, n, file_) == n;
}

// LODFile::read GOG 0x4fab20 of the whole entry: a packed entry is inflated once into the item buffer (uncompress;
// the original ignores its result: a corrupt stream leaves the rest of the new[] buffer undefined, a refusal here).
bool LodArchive::Read(int index, std::vector<uint8_t>& out) const {
    std::vector<uint8_t> raw;
    if (!ReadRaw(index, raw)) return false;
    const LodEntry& e = entries_[index];
    if (!e.packedSize) { out.swap(raw); return true; }
    out.resize(e.size);
    uint32_t len = uint32_t(out.size());
    const int st = zlib::Uncompress(out.data(), &len, raw.data(), uint32_t(raw.size()));
    return st == zlib::kOk && len == e.size;
}

bool LodArchive::ReadStream(int index, size_t count, std::vector<uint8_t>& out) const {
    if (!file_ || index < 0 || static_cast<size_t>(index) >= entries_.size()) return false;
    const LodEntry& e = entries_[index];
    if (e.packedSize) {
        if (!Read(index, out) || out.size() < count) return false;
        out.resize(count);
        return true;
    }
    out.resize(count);
    if (std::fseek(file_, static_cast<long>(e.offset), SEEK_SET) != 0) return false;
    return count == 0 || std::fread(out.data(), 1, count, file_) == count;
}

}  // namespace h3::res
