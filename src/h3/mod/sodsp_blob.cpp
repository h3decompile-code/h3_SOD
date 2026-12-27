#include "h3/mod/sodsp_blob.h"

#include <cstring>

#include "h3/mod/options.h"
#include "h3/mod/sodsp_state.h"

namespace h3::mod {

namespace {
constexpr uint8_t kInvalid = 0x80;

// A read of `n` bytes at `at` inside the decoded allocation.
bool Inside(const std::vector<uint8_t>& b, int64_t at, int64_t n) { return at >= 0 && at + n <= int64_t(b.size()); }
// 32-bit wrapping addition (the handler's ADD).
int32_t Add(int32_t a, int32_t b) { return int32_t(uint32_t(a) + uint32_t(b)); }
int32_t I32(const std::vector<uint8_t>& b, int64_t at) {
    int32_t v = 0;
    std::memcpy(&v, b.data() + at, 4);
    return v;
}
}  // namespace

// FUN_10017d40.
bool SodSpBase64Decode(const uint8_t* p, size_t n, std::vector<uint8_t>& out, int32_t& size) {
    static const char kLetters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    uint8_t table[256];
    std::memset(table, kInvalid, sizeof table);
    for (uint32_t i = 0; i < 64; ++i) table[uint8_t(kLetters[i])] = uint8_t(i);
    table[uint8_t('=')] = 0;
    uint32_t count = 0;
    for (size_t i = 0; i < n; ++i) count += table[p[i]] != kInvalid;
    if (n == 0 || count == 0 || (count & 3) != 0) return false;
    out.assign(size_t(count >> 2) * 3, 0);
    uint8_t quad[4] = {};
    int filled = 0, pads = 0;
    size_t w = 0;
    for (size_t i = 0; i < n; ++i) {
        const uint8_t c = p[i];
        if (table[c] == kInvalid) continue;
        quad[filled++] = table[c];
        if (c == '=') ++pads;
        if (filled != 4) continue;
        out[w] = uint8_t(quad[0] << 2 | quad[1] >> 4);
        out[w + 1] = uint8_t(quad[2] >> 2 | quad[1] << 4);
        out[w + 2] = uint8_t(quad[2] << 6 | quad[3]);
        filled = 0;
        if (pads != 0) {
            if (pads == 1) {
                size = int32_t(w + 2);
                return true;
            }
            if (pads != 2) {
                out.clear();
                return false;
            }
            size = int32_t(w + 1);
            return true;
        }
        w += 3;
    }
    size = int32_t(w);
    return true;
}

SodSpBlobTake SodSpTakeMapBlob(std::string& message) {
    SodSpSession& s = SodSpSessionState();
    if (!s.blob.empty()) return SodSpBlobTake::NotMarker;
    // FUN_10017f70: three decodes, each of the previous result (its size; the allocation's slack stays unread).
    std::vector<uint8_t> a, b;
    int32_t size = 0;
    bool ok = SodSpBase64Decode(reinterpret_cast<const uint8_t*>(message.data()), message.size(), a, size);
    for (int k = 0; ok && k < 2; ++k) {
        ok = SodSpBase64Decode(a.data(), size_t(uint32_t(size)), b, size);
        a.swap(b);
    }
    message.clear();  // zeroed and its length set to 0 either way
    if (!ok) return SodSpBlobTake::Taken;
    s.blob = std::move(a);
    s.blobSize = size;
    const std::vector<uint8_t>& d = s.blob;
    auto drop = [&] {
        SodSpDropMapBlob();
        return SodSpBlobTake::Taken;
    };
    // The checks (signed, as the handler's JGE / JL), with the reads they guard.
    if (size <= 0x5f) return drop();
    const int32_t o1 = I32(d, 0x0b);
    if (!(Add(o1, 4) < size)) return drop();
    if (!Inside(d, o1, 4)) return SodSpBlobTake::Undefined;
    const uint32_t n1 = uint32_t(I32(d, o1));
    if (!(int32_t(n1 + 99) < size)) return drop();
    const int32_t o2 = I32(d, 0x10);
    if (!(Add(o2, 4) < size)) return drop();
    if (!Inside(d, o2, 4)) return SodSpBlobTake::Undefined;
    const uint32_t n2 = uint32_t(I32(d, o2));
    const int32_t blocks = int32_t(n2 + n1 + 0x67);
    if (!(blocks < size)) return drop();
    const int32_t o3 = I32(d, 0x15);
    if (!(Add(o3, 0x138) < size)) return drop();
    const int32_t o4 = I32(d, 0x1a);
    if (!(o4 < size)) return drop();
    if (!Inside(d, o4, 4)) return SodSpBlobTake::Undefined;
    const int32_t records = I32(d, o4);
    if (records != 0 && uint32_t(size) < uint32_t(records) * 16u + uint32_t(blocks) + 0x13cu) return drop();
    const uint32_t features = n2 < 11 ? n2 : 11, locks = n1 < 40 ? n1 : 40;
    if ((features && !Inside(d, int64_t(o2) + 4, features)) || (locks && !Inside(d, int64_t(o1) + 4, locks)))
        return SodSpBlobTake::Undefined;
    s.blobHeroesAt = o3;
    s.blobRecordsAt = o4 + 4;
    s.blobRecords = records;
    for (uint32_t i = 0; i < features; ++i) s.features[i] = d[size_t(o2) + 4 + i];
    for (uint8_t& f : s.features) f &= 1;
    for (uint32_t i = 0; i < locks; ++i) s.locks[i] = d[size_t(o1) + 4 + i];
    for (uint8_t& l : s.locks) l = uint8_t(l % 3);  // FUN_1001a540
    for (uint32_t i = 0; i < locks; ++i) {
        if (s.locks[i] == SodSpSession::kNotLocked) continue;
        if (bool Options::SodSp::*field = SodSpOptionField(int(i))) Current().sodsp.*field = s.locks[i] != 0;
    }
    return SodSpBlobTake::Taken;
}

bool SodSpBlobHeld() { return !SodSpSessionState().blob.empty(); }
int32_t SodSpBlobRecordCount() { return SodSpSessionState().blobRecords; }

bool SodSpMapBlobRecords(std::vector<std::array<uint8_t, 16>>& records) {
    const SodSpSession& s = SodSpSessionState();
    records.clear();
    if (s.blobRecords <= 0) return true;
    if (!Inside(s.blob, s.blobRecordsAt, int64_t(s.blobRecords) * 16)) return false;
    records.resize(size_t(s.blobRecords));
    for (size_t i = 0; i < records.size(); ++i)
        for (size_t k = 0; k < 16; ++k) records[i][k] = s.blob[size_t(s.blobRecordsAt) + 16 * i + k];
    return true;
}

bool SodSpMapBlobHeroSeeds(std::vector<uint8_t>& seeds, int heroCount) {
    const SodSpSession& s = SodSpSessionState();
    seeds.assign(heroCount > 0 ? size_t(heroCount) : 0, 0);
    if (heroCount <= 0) return true;
    if (!Inside(s.blob, int64_t(s.blobHeroesAt) + 1, int64_t(heroCount) * 2 - 1)) return false;
    for (int h = 0; h < heroCount; ++h) seeds[size_t(h)] = s.blob[size_t(s.blobHeroesAt) + 1 + 2 * size_t(h)];
    return true;
}

void SodSpDropMapBlob() {
    SodSpSession& s = SodSpSessionState();
    s.blob.clear();
    s.blobSize = s.blobHeroesAt = s.blobRecordsAt = s.blobRecords = 0;
}

}  // namespace h3::mod
