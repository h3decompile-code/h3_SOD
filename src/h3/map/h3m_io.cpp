#include "h3/map/h3m_io.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "h3/mod/options.h"

namespace h3::map {

int MemoryMapFile::Read(void* buf, int n) {
    if (failed_) return -1;
    if (n <= 0) return 0;
    size_t want = size_t(n);
    if (pos_ + want > failAt_) {
        failed_ = true;
        if (pos_ >= failAt_) return -1;
        want = failAt_ - pos_;
    }
    const size_t got = std::min(want, data_.size() - std::min(pos_, data_.size()));
    if (got) std::memcpy(buf, data_.data() + pos_, got);
    pos_ += got;
    return int(got);
}

int ReadString(MapFile& f, std::string& s, bool* undefinedLen) {
    if (undefinedLen) *undefinedLen = false;
    uint32_t len = 0;
    const int r = f.Read(&len, 4);
    if (r == -1) {  // CMP EAX,4; JNC: -1 passes, len is whatever was on the stack
        if (undefinedLen) *undefinedLen = true;
        return -1;
    }
    if (uint32_t(r) < 4) return -1;
    const int32_t n = int32_t(len);
    // SoD_SP's direct write 0x4c5d0b (the `>= 0xffff` JGE's offset made 0): any positive length is read whole.
    const bool sodsp = mod::SodSpLoaded();
    if (n <= 0 || (!sodsp && n >= 0xFFFF)) {
        s.clear();
        return n;
    }
    // malloc(n + 1), memset and a read of n: from 1 MiB on (no map writes such a string) the allocation is not
    // reproduced: where malloc fails the image faults in its memset (the HD stand's image heap fails at ~23 MB).
    constexpr int32_t kHostStringLimit = 0x100000;
    if (sodsp && n >= kHostStringLimit) {
        if (undefinedLen) *undefinedLen = true;
        return -1;
    }
    std::vector<char> buf(size_t(n) + 1, 0);
    if (f.Read(buf.data(), n) < n) return -1;  // signed: -1 is an error too
    s.assign(buf.data(), std::strlen(buf.data()));
    return n;
}

bool ReadLengthPrefixedString(MapFile& f, std::string& out, uint32_t limit) {
    uint32_t len = 0;
    f.Read(&len, 4);  // not checked
    if (len == 0xFFFFFFFFu || len > limit) return false;
    out.assign(len, '\0');
    uint8_t chunk[0x200];
    for (uint32_t done = 0; done < len;) {
        const uint32_t k = std::min<uint32_t>(len - done, 0x200);
        std::memset(chunk, 0, k);
        f.Read(chunk, int(k));  // not checked
        std::memcpy(&out[done], chunk, k);
        done += k;
    }
    return true;
}

}  // namespace h3::map
