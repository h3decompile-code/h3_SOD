#include "app/replay/packing.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "h3/res/deflate.h"
#include "h3/res/inflate.h"

namespace app::replay {

// --- numbers ---

namespace {
constexpr int kNumberBits = 7;
constexpr uint8_t kNumberMore = 0x80;
constexpr int kNumberLongest = 10;  // bytes of 64 bits
constexpr int kByteBits = 8;
}  // namespace

void PutNumber(Bytes& out, uint64_t v) {
    for (; v >= kNumberMore; v >>= kNumberBits) out.push_back(uint8_t(v) | kNumberMore);
    out.push_back(uint8_t(v));
}
void PutSigned(Bytes& out, int64_t v) { PutNumber(out, (uint64_t(v) << 1) ^ uint64_t(v >> 63)); }
void PutWord(Bytes& out, uint64_t v, int n) {
    for (int i = 0; i < n; ++i) out.push_back(uint8_t(v >> (i * kByteBits)));
}

uint8_t ByteReader::Byte() {
    const uint8_t* at = Take(1);
    return at ? *at : uint8_t(0);
}
uint64_t ByteReader::Number() {
    uint64_t v = 0;
    for (int i = 0; i < kNumberLongest; ++i) {
        const uint8_t b = Byte();
        v |= uint64_t(b & (kNumberMore - 1)) << (i * kNumberBits);
        if (!(b & kNumberMore)) return ok ? v : 0;
    }
    ok = false;
    return 0;
}
int64_t ByteReader::Signed() {
    const uint64_t v = Number();
    return int64_t(v >> 1) ^ -int64_t(v & 1);
}
uint64_t ByteReader::Word(int n) {
    const uint8_t* at = Take(size_t(n));
    uint64_t v = 0;
    for (int i = 0; at && i < n; ++i) v |= uint64_t(at[i]) << (i * kByteBits);
    return v;
}
const uint8_t* ByteReader::Take(size_t n) {
    if (!ok || n > left) {
        ok = false;
        return nullptr;
    }
    const uint8_t* at = p;
    p += n;
    left -= n;
    return at;
}

uint64_t Fnv(const uint8_t* p, size_t n) {
    constexpr uint64_t kStart = 0xcbf29ce484222325ull, kPrime = 0x100000001b3ull;
    uint64_t h = kStart;
    for (size_t i = 0; i < n; ++i) h = (h ^ p[i]) * kPrime;
    return h;
}

// --- deflate ---

Bytes Deflated(const Bytes& raw) {
    namespace z = h3::res::zlib;
    constexpr int kLevel = 6;
    constexpr size_t kPiece = 64 * 1024;
    z::Stream s;
    if (z::DeflateInit(&s, kLevel) != z::kOk) return {};
    Bytes out;
    s.next_in = raw.data();
    s.avail_in = unsigned(raw.size());
    for (int r = z::kOk; r == z::kOk;) {
        const size_t at = out.size();
        out.resize(at + kPiece);
        s.next_out = out.data() + at;
        s.avail_out = unsigned(kPiece);
        r = z::Deflate(&s, z::kFinish);
        out.resize(out.size() - s.avail_out);
    }
    z::DeflateEnd(&s);
    return out;
}

bool Inflated(const uint8_t* packed, size_t n, size_t rawSize, Bytes& out) {
    out.resize(rawSize);
    size_t size = rawSize;
    uint8_t none = 0;
    const auto status = h3::res::Uncompress(rawSize ? out.data() : &none, &size, packed, n);
    return status == h3::res::InflateStatus::Ok && size == rawSize;
}

// --- the lines ---

namespace {

constexpr int kHexBase = 16, kTenBase = 10;
constexpr int kRngBytes = 4, kStateBytes = 8, kRngDigits = 8, kStateDigits = 16;

enum LineTag : uint8_t { kText, kAt, kInClick, kInRightClick, kInDrag, kInKey, kTurn, kSetHero };
// What an "at" or a "turn" line has besides its place.
enum LineHas : uint8_t { kHasRng = 1, kSameRng = 2, kHasSkip = 4, kHasState = 8, kSameState = 16, kHasMs = 32, kHuman = 64 };

struct LineState {
    uint32_t rng = 0;
    uint64_t state = 0;
    int64_t x = 0, y = 0;
    int64_t place[2][3] = {};  // the numbers of the last place on the map, in a battle
    int64_t day = 0, hero = 0;
};

struct LineStreams {
    Bytes lines, noise;  // `noise`: generators and states, which do not pack
};

std::vector<std::string> Words(const std::string& line) {
    std::vector<std::string> words;
    for (size_t from = 0; from <= line.size();) {
        const size_t end = std::min(line.find(' ', from), line.size());
        words.push_back(line.substr(from, end - from));
        from = end + 1;
    }
    return words;
}

std::string Hex(uint64_t v, int digits) {
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string s(size_t(digits), '0');
    for (int i = digits; i-- > 0; v /= kHexBase) s[size_t(i)] = kDigits[v % kHexBase];
    return s;
}

int64_t Number(const std::string& word) { return std::strtoll(word.c_str(), nullptr, kTenBase); }

int PlaceNumbers(char kind) { return kind == 'M' ? 2 : kind == 'B' || kind == 'S' || kind == 'A' ? 3 : 0; }

// "rng X", "skip N", "state X", "ms N" from words[i] on. false: something else is there.
bool PackMarks(const std::vector<std::string>& words, size_t i, uint8_t has, LineState& st, LineStreams& out) {
    uint64_t skip = 0, ms = 0;
    for (; i + 1 < words.size(); i += 2) {
        const std::string& name = words[i];
        if (name == "rng") {
            const uint32_t v = uint32_t(std::strtoul(words[i + 1].c_str(), nullptr, kHexBase));
            has |= v == st.rng ? kHasRng | kSameRng : kHasRng;
            if (v != st.rng) PutWord(out.noise, v, kRngBytes);
            st.rng = v;
        } else if (name == "state") {
            const uint64_t v = std::strtoull(words[i + 1].c_str(), nullptr, kHexBase);
            has |= v == st.state ? kHasState | kSameState : kHasState;
            if (v != st.state) PutWord(out.noise, v, kStateBytes);
            st.state = v;
        } else if (name == "skip") {
            has |= kHasSkip, skip = std::strtoull(words[i + 1].c_str(), nullptr, kTenBase);
        } else if (name == "ms") {
            has |= kHasMs, ms = std::strtoull(words[i + 1].c_str(), nullptr, kTenBase);
        } else {
            return false;
        }
    }
    out.lines.push_back(has);
    if (has & kHasSkip) PutNumber(out.lines, skip);
    if (has & kHasMs) PutNumber(out.lines, ms);
    return i == words.size();
}

std::string UnpackMarks(uint8_t has, LineState& st, ByteReader& in, ByteReader& noise) {
    std::string s;
    const uint64_t skip = has & kHasSkip ? in.Number() : 0, ms = has & kHasMs ? in.Number() : 0;
    if (has & kHasRng) {
        if (!(has & kSameRng)) st.rng = uint32_t(noise.Word(kRngBytes));
        s += " rng " + Hex(st.rng, kRngDigits);
    }
    if (has & kHasSkip) s += " skip " + std::to_string(skip);
    if (has & kHasState) {
        if (!(has & kSameState)) st.state = noise.Word(kStateBytes);
        s += " state " + Hex(st.state, kStateDigits);
    }
    if (has & kHasMs) s += " ms " + std::to_string(ms);
    return s;
}

// The short form of a line, if it has one.
bool PackLine(const std::string& line, LineState& st, LineStreams& out) {
    const std::vector<std::string> w = Words(line);
    const auto moved = [&](int64_t& last, const std::string& word) {
        const int64_t v = Number(word);
        PutSigned(out.lines, v - last);
        last = v;
    };
    if (w[0] == "at" && w.size() > 1 && !w[1].empty()) {
        const char kind = w[1][0];
        const size_t n = size_t(PlaceNumbers(kind));
        if (w.size() < 2 + n) return false;
        out.lines.push_back(kAt);
        out.lines.push_back(uint8_t(kind));
        PutNumber(out.lines, uint64_t(Number(w[1].substr(1))));
        for (size_t i = 0; i < n; ++i) moved(st.place[kind != 'M'][i], w[2 + i]);
        return PackMarks(w, 2 + n, 0, st, out);
    }
    if (w[0] == "in" && w.size() > 2) {
        const bool drag = w[1] == "drag", key = w[1] == "key";
        const size_t n = key ? 1 : drag ? 4 : 2;  // its numbers; one more is the held keys
        if ((!drag && !key && w[1] != "click" && w[1] != "rclick") || w.size() < 2 + n || w.size() > 3 + n) return false;
        out.lines.push_back(key ? kInKey : drag ? kInDrag : w[1] == "click" ? kInClick : kInRightClick);
        if (key)
            PutNumber(out.lines, std::strtoull(w[2].c_str(), nullptr, 0));
        else
            for (size_t i = 0; i < n; ++i) moved(i % 2 ? st.y : st.x, w[2 + i]);
        PutNumber(out.lines, w.size() > 2 + n ? uint64_t(Number(w[2 + n])) : 0);
        return true;
    }
    if (w[0] == "turn" && w.size() > 3) {
        out.lines.push_back(kTurn);
        moved(st.day, w[1]);
        PutNumber(out.lines, uint64_t(Number(w[2])));
        return PackMarks(w, 4, w[3] == "human" ? kHuman : 0, st, out);
    }
    if (w[0] == "set" && w.size() == 3 && w[1] == "hero") {
        const size_t eq = w[2].find('=');
        if (eq == std::string::npos) return false;
        out.lines.push_back(kSetHero);
        moved(st.hero, w[2]);
        PutWord(out.noise, std::strtoul(w[2].c_str() + eq + 1, nullptr, kHexBase), kRngBytes);
        return true;
    }
    return false;
}

std::string UnpackLine(ByteReader& in, ByteReader& noise, LineState& st) {
    const auto moved = [&](int64_t& last) { return std::to_string(last += in.Signed()); };
    const uint8_t tag = in.Byte();
    switch (tag) {
    case kText: {
        const size_t n = size_t(in.Number());
        const uint8_t* text = in.Take(n);
        return text ? std::string(text, text + n) : std::string();
    }
    case kAt: {
        const char kind = char(in.Byte());
        std::string s = std::string("at ") + kind + std::to_string(in.Number());
        for (int i = 0; i < PlaceNumbers(kind); ++i) s += " " + moved(st.place[kind != 'M'][i]);
        const uint8_t has = in.Byte();
        return s + UnpackMarks(has, st, in, noise);
    }
    case kInClick:
    case kInRightClick:
    case kInDrag: {
        std::string s = tag == kInDrag ? "in drag" : tag == kInClick ? "in click" : "in rclick";
        for (int i = 0; i < (tag == kInDrag ? 4 : 2); ++i) s += " " + moved(i % 2 ? st.y : st.x);
        const uint64_t keys = in.Number();
        return keys ? s + " " + std::to_string(keys) : s;
    }
    case kInKey: {
        const std::string s = "in key 0x" + Hex(in.Number(), 2);
        const uint64_t keys = in.Number();
        return keys ? s + " " + std::to_string(keys) : s;
    }
    case kTurn: {
        std::string s = "turn " + moved(st.day);
        s += " " + std::to_string(in.Number());
        const uint8_t has = in.Byte();
        s += has & kHuman ? " human" : " computer";
        return s + UnpackMarks(has, st, in, noise);
    }
    case kSetHero: {
        const std::string s = "set hero " + moved(st.hero);
        return s + "=" + Hex(noise.Word(kRngBytes), kRngDigits);
    }
    default: in.ok = false; return {};
    }
}

}  // namespace

Bytes PackLines(const std::vector<std::string>& lines) {
    LineStreams all;
    LineState state;
    for (const std::string& line : lines) {
        LineStreams one;
        LineState next = state, back = state;
        bool short_ = PackLine(line, next, one);
        if (short_) {
            ByteReader in(one.lines), noise(one.noise);
            short_ = UnpackLine(in, noise, back) == line && in.ok && noise.ok && !in.left && !noise.left;
        }
        if (short_) {
            state = next;
        } else {
            one = {};
            one.lines.push_back(kText);
            PutNumber(one.lines, line.size());
            one.lines.insert(one.lines.end(), line.begin(), line.end());
        }
        all.lines.insert(all.lines.end(), one.lines.begin(), one.lines.end());
        all.noise.insert(all.noise.end(), one.noise.begin(), one.noise.end());
    }
    const Bytes packed = Deflated(all.lines);
    Bytes out;
    PutNumber(out, lines.size());
    PutNumber(out, all.lines.size());
    PutNumber(out, packed.size());
    out.insert(out.end(), packed.begin(), packed.end());
    out.insert(out.end(), all.noise.begin(), all.noise.end());
    return out;
}

bool UnpackLines(const Bytes& packed, std::vector<std::string>& out) {
    out.clear();
    ByteReader head(packed);
    const size_t count = size_t(head.Number()), raw = size_t(head.Number()), size = size_t(head.Number());
    const uint8_t* body = head.Take(size);
    Bytes lines;
    // A line has a byte at least: a count that cannot be is not asked memory for.
    if (!body || count > raw || !Inflated(body, size, raw, lines)) return false;
    ByteReader in(lines), noise(head.p, head.left);
    LineState state;
    out.reserve(count);
    for (size_t i = 0; i < count && in.ok && noise.ok; ++i) out.push_back(UnpackLine(in, noise, state));
    return in.ok && noise.ok && !in.left;
}

// --- the difference of two states ---

namespace {

constexpr size_t kGrain = 32;  // the shortest piece looked for in the base

uint64_t GrainHash(const uint8_t* p) {
    constexpr uint64_t kMix = 0x9e3779b97f4a7c15ull;
    uint64_t h = 0;
    for (size_t i = 0; i < kGrain; i += sizeof h) {
        uint64_t v;
        std::memcpy(&v, p + i, sizeof v);
        h = (h ^ v) * kMix;
        h ^= h >> 32;
    }
    return h;
}

// Where each grain of the base stands first.
class Grains {
public:
    explicit Grains(const Bytes& base) : base_(base) {
        size_t slots = 1024;
        while (slots < base.size() / kGrain * 2) slots *= 2;
        at_.assign(slots, kNone);
        for (size_t i = 0; i + kGrain <= base.size(); i += kGrain) {
            const size_t slot = Slot(base.data() + i);
            if (at_[slot] == kNone) at_[slot] = uint32_t(i);
        }
    }
    // The place of these bytes in the base, or kNone.
    uint32_t Find(const uint8_t* p) const { return at_[Slot(p)]; }
    static constexpr uint32_t kNone = 0xffffffff;

private:
    size_t Slot(const uint8_t* p) const {
        size_t slot = size_t(GrainHash(p)) & (at_.size() - 1);
        while (at_[slot] != kNone && std::memcmp(base_.data() + at_[slot], p, kGrain) != 0) slot = (slot + 1) & (at_.size() - 1);
        return slot;
    }
    const Bytes& base_;
    std::vector<uint32_t> at_;
};

size_t SameLength(const uint8_t* a, const uint8_t* b, size_t most) {
    constexpr size_t kStride = 4096;
    size_t n = 0;
    while (n + kStride <= most && std::memcmp(a + n, b + n, kStride) == 0) n += kStride;
    while (n < most && a[n] == b[n]) ++n;
    return n;
}

}  // namespace

// The size, then for each piece: new bytes, copied bytes, and how far the copy's place moved against the one before; then the new bytes.
Bytes Difference(const Bytes& base, const Bytes& data) {
    const Grains grains(base);
    Bytes ops, fresh;
    size_t i = 0, freshFrom = 0;
    int64_t shift = 0;  // the copied place in the base less the place in the data
    while (i + kGrain <= data.size()) {
        int64_t from = int64_t(i) + shift;
        if (from < 0 || size_t(from) + kGrain > base.size() || std::memcmp(base.data() + from, data.data() + i, kGrain) != 0) {
            const uint32_t found = grains.Find(data.data() + i);
            if (found == Grains::kNone) {
                ++i;
                continue;
            }
            from = found;
        }
        while (i > freshFrom && from > 0 && base[size_t(from) - 1] == data[i - 1]) --i, --from;
        const size_t n = SameLength(base.data() + from, data.data() + i, std::min(base.size() - size_t(from), data.size() - i));
        PutNumber(ops, i - freshFrom);
        PutNumber(ops, n);
        PutSigned(ops, from - int64_t(i) - shift);
        fresh.insert(fresh.end(), data.begin() + ptrdiff_t(freshFrom), data.begin() + ptrdiff_t(i));
        shift = from - int64_t(i);
        i += n;
        freshFrom = i;
    }
    fresh.insert(fresh.end(), data.begin() + ptrdiff_t(freshFrom), data.end());
    Bytes out;
    PutNumber(out, data.size());
    PutNumber(out, ops.size());
    out.insert(out.end(), ops.begin(), ops.end());
    out.insert(out.end(), fresh.begin(), fresh.end());
    return out;
}

bool ApplyDifference(const Bytes& base, const Bytes& difference, Bytes& out) {
    out.clear();
    ByteReader head(difference);
    const size_t size = size_t(head.Number()), opBytes = size_t(head.Number());
    const uint8_t* opsAt = head.Take(opBytes);
    if (!opsAt) return false;
    ByteReader ops(opsAt, opBytes);
    int64_t shift = 0;
    while (ops.left) {
        const size_t fresh = size_t(ops.Number()), copied = size_t(ops.Number());
        shift += ops.Signed();
        const uint8_t* bytes = head.Take(fresh);
        if (!ops.ok || !bytes || out.size() + fresh > size) return false;
        out.insert(out.end(), bytes, bytes + fresh);
        const int64_t from = int64_t(out.size()) + shift;
        if (from < 0 || uint64_t(from) > base.size() || copied > base.size() - size_t(from) || copied > size - out.size()) return false;
        out.insert(out.end(), base.begin() + ptrdiff_t(from), base.begin() + ptrdiff_t(size_t(from) + copied));
    }
    out.insert(out.end(), head.p, head.p + head.left);
    return out.size() == size;
}

}  // namespace app::replay
