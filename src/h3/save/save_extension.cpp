#include "h3/save/save_extension.h"

#include <algorithm>
#include <array>
#include <type_traits>

#include "h3/io/le.h"
#include "h3/res/inflate.h"

namespace h3::save {

namespace {

// Three zero bytes first: HD's wzx_HW reads the first dword & 0xffffff as a count of blocks (docs/save-extension.md).
constexpr std::array<uint8_t, 16> kMagic = {0,   0,   0,   'X', 'H', '3', 'S', 'O',
                                            'D', 'M', 'O', 'D', 'S', 'A', 'V', 'E'};
constexpr size_t kFormatAt = kMagic.size();
constexpr size_t kOldestReaderAt = kFormatAt + sizeof(uint16_t);
constexpr size_t kSizeAt = kOldestReaderAt + sizeof(uint16_t);
constexpr size_t kCountAt = kSizeAt + sizeof(uint32_t);
constexpr size_t kHeaderSize = kCountAt + sizeof(uint32_t);
constexpr size_t kChecksumSize = sizeof(uint32_t);
constexpr uint16_t kOldestReader = 1;  // what a reader must know to use what we write
constexpr size_t kMaxShortText = UINT8_MAX;
constexpr size_t kMaxText = UINT16_MAX;
constexpr uint8_t kNumberRule = 0, kTextRule = 1;

template <class T>
void Put(std::vector<uint8_t>& out, T v) {
    uint8_t b[sizeof(T)];
    io::PutLe(b, v);
    out.insert(out.end(), b, b + sizeof b);
}

template <class Bytes>
void PutBytes(std::vector<uint8_t>& out, const Bytes& b) {
    out.insert(out.end(), b.begin(), b.end());
}

// Reads in order; a read past the end clears ok and gives zeros.
class Cursor {
public:
    Cursor(const uint8_t* data, size_t size) : data_(data), left_(size) {}
    template <class T>
    T Get() {
        static_assert(std::is_integral_v<T>);
        const uint8_t* p = Take(sizeof(T));
        return p ? io::GetLe<T>(p) : T(0);
    }
    template <class Bytes>
    Bytes GetBytes(size_t n) {
        const uint8_t* p = Take(n);
        return p ? Bytes(p, p + n) : Bytes();
    }
    bool Done() const { return ok && left_ == 0; }
    bool ok = true;

private:
    const uint8_t* Take(size_t n) {
        if (!ok || n > left_) {
            ok = false;
            return nullptr;
        }
        const uint8_t* p = data_;
        data_ += n;
        left_ -= n;
        return p;
    }
    const uint8_t* data_;
    size_t left_;
};

bool ReadEntries(const uint8_t* data, size_t size, uint32_t count, std::vector<ExtensionEntry>& entries) {
    Cursor c(data, size);
    for (uint32_t i = 0; i < count && c.ok; ++i) {
        ExtensionEntry e;
        e.id = c.GetBytes<std::string>(c.Get<uint8_t>());
        e.version = c.Get<uint16_t>();
        e.data = c.GetBytes<std::vector<uint8_t>>(c.Get<uint32_t>());
        if (c.ok && !e.id.empty()) entries.push_back(std::move(e));
    }
    return c.Done();
}

}  // namespace

SaveTail ReadSaveTail(const uint8_t* data, size_t size) {
    SaveTail tail;
    const uint8_t* const end = data + size;
    const uint8_t* const chunk = std::search(data, end, kMagic.begin(), kMagic.end());
    tail.foreign.assign(data, chunk);
    if (chunk == end) return tail;
    tail.state = ExtensionState::kDamaged;
    const size_t left = size_t(end - chunk);
    if (left < kHeaderSize + kChecksumSize) return tail;
    const size_t chunkSize = io::GetLe<uint32_t>(chunk + kSizeAt);
    if (chunkSize < kHeaderSize + kChecksumSize || chunkSize > left) return tail;
    const size_t checked = chunkSize - kChecksumSize;
    if (res::Crc32(chunk, checked) != io::GetLe<uint32_t>(chunk + checked)) return tail;
    if (io::GetLe<uint16_t>(chunk + kOldestReaderAt) > kExtensionFormat) {
        tail.state = ExtensionState::kNewer;
        tail.newerChunk.assign(chunk, chunk + chunkSize);
    } else if (ReadEntries(chunk + kHeaderSize, checked - kHeaderSize, io::GetLe<uint32_t>(chunk + kCountAt),
                           tail.entries)) {
        tail.state = ExtensionState::kRead;
    } else {
        tail.entries.clear();
    }
    tail.foreign.insert(tail.foreign.end(), chunk + chunkSize, end);
    return tail;
}

std::vector<uint8_t> WriteExtension(const std::vector<ExtensionEntry>& entries) {
    std::vector<uint8_t> out(kMagic.begin(), kMagic.end());
    Put(out, kExtensionFormat);
    Put(out, kOldestReader);
    Put(out, uint32_t(0));  // the size and the count, known at the end
    Put(out, uint32_t(0));
    uint32_t count = 0;
    for (const ExtensionEntry& e : entries) {
        if (e.id.empty() || e.id.size() > kMaxShortText || e.data.size() > size_t(INT32_MAX)) continue;
        Put(out, uint8_t(e.id.size()));
        PutBytes(out, e.id);
        Put(out, e.version);
        Put(out, uint32_t(e.data.size()));
        PutBytes(out, e.data);
        ++count;
    }
    io::PutLe(out.data() + kSizeAt, uint32_t(out.size() + kChecksumSize));
    io::PutLe(out.data() + kCountAt, count);
    Put(out, res::Crc32(out.data(), out.size()));
    return out;
}

std::vector<uint8_t> WriteSaveTail(const SaveTail& tail) {
    std::vector<uint8_t> out = tail.foreign;
    PutBytes(out, tail.state == ExtensionState::kNewer ? tail.newerChunk : WriteExtension(tail.entries));
    return out;
}

const ExtensionEntry* FindEntry(const std::vector<ExtensionEntry>& entries, const std::string& id) {
    const auto it = std::find_if(entries.begin(), entries.end(), [&](const ExtensionEntry& e) { return e.id == id; });
    return it == entries.end() ? nullptr : &*it;
}

ExtensionEntry WriteRules(const std::vector<SavedRule>& rules) {
    ExtensionEntry e{kRulesEntry, kRulesVersion, {}};
    Put(e.data, uint16_t(0));  // the count, known at the end
    uint16_t count = 0;
    for (const SavedRule& r : rules) {
        if (r.id.empty() || r.id.size() > kMaxShortText || r.text.size() > kMaxText || count == UINT16_MAX) continue;
        Put(e.data, uint8_t(r.id.size()));
        PutBytes(e.data, r.id);
        Put(e.data, r.isText ? kTextRule : kNumberRule);
        if (r.isText) {
            Put(e.data, uint16_t(r.text.size()));
            PutBytes(e.data, r.text);
        } else {
            Put(e.data, r.number);
        }
        Put(e.data, r.changedDay);
        ++count;
    }
    io::PutLe(e.data.data(), count);
    return e;
}

bool ReadRules(const ExtensionEntry& entry, std::vector<SavedRule>& rules) {
    rules.clear();
    if (entry.version != kRulesVersion) return false;
    Cursor c(entry.data.data(), entry.data.size());
    const uint16_t count = c.Get<uint16_t>();
    for (uint16_t i = 0; i < count && c.ok; ++i) {
        SavedRule r;
        r.id = c.GetBytes<std::string>(c.Get<uint8_t>());
        const uint8_t kind = c.Get<uint8_t>();
        if (kind > kTextRule) c.ok = false;
        r.isText = kind == kTextRule;
        if (r.isText)
            r.text = c.GetBytes<std::string>(c.Get<uint16_t>());
        else
            r.number = c.Get<int32_t>();
        r.changedDay = c.Get<uint32_t>();
        if (c.ok) rules.push_back(std::move(r));
    }
    if (c.Done()) return true;
    rules.clear();
    return false;
}

}  // namespace h3::save
