// TGzInflateBuf GOG 0x4d6050 (h3/campaign/gz_inflate_buf) run directly over malformed gzip members: the image's
// constructor, its xsgetn (basic_streambuf's, through underflow 0x4d6920) and its destructor 0x4d6820 over a source
// streambuf of ours (a fake object whose vtable has VC6 basic_streambuf's thirteen slots: xsgetn and seekoff are the
// two the inflater calls), next to h3::campaign::GzInflateBuf over the same bytes. The members: random payloads
// (empty, a few bytes, around the 512-byte windows, large), deflated at levels 0..9, with every header flag
// (FHCRC, FEXTRA with its length, FNAME, FCOMMENT, the reserved bits 0xe0), a method other than 8, then cut at a
// random point or at every byte of the header and the trailer, a byte of the deflate data changed, trailing bytes
// after the member. Compared per read: the bytes delivered; the image's TDataError throw (caught, throw_catch.h)
// against ours refusing that read; after the destructor, the source position (where ours models it).
// A source not starting with the gzip magic: the constructor finds the raw mode by a throw (bool) it catches itself,
// which the stand cannot run; the stand stops it at the throw and does what the catch does (the put-backs, m_ok =
// false), then the reads and the destructor run in the image. Not run in the image: a read ours marks Endless (the
// original's underflow loops forever after the stream end while input is left).
#include <cstdint>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/throw_catch.h"
#include "h3/campaign/gz_inflate_buf.h"
#include "h3/res/deflate.h"
#include "test.h"

namespace {

constexpr uint32_t kCtor = 0x4d6050;        // thiscall TGzInflateBuf::TGzInflateBuf(std::streambuf* src)
constexpr uint32_t kDtor = 0x4d6820;        // thiscall TGzInflateBuf::~TGzInflateBuf()
constexpr uint32_t kDataErrorVtbl = 0x63e704;  // TGzInflateBuf::TDataError's vftable: the thrown object's first dword

// The source streambuf: VC6 basic_streambuf<char>'s virtual slots in order (the image calls only xsgetn, slot 6, and
// seekoff, slot 8: pubseekoff's pos_type comes back through a hidden pointer).
class FakeSource {
public:
    virtual void* Slot0(int) { return this; }  // the deleting destructor
    virtual int Overflow(int) { return -1; }
    virtual int Pbackfail(int) { return -1; }
    virtual int Showmanyc() { return 0; }
    virtual int Underflow() { return -1; }
    virtual int Uflow() { return -1; }
    virtual int Xsgetn(char* p, int n) {
        ++gets;
        if (n < 0) return 0;
        const size_t k = std::min(size_t(n), data.size() - pos);
        std::memcpy(p, data.data() + pos, k);
        pos += k;
        return int(k);
    }
    virtual int Xsputn(const char*, int) { return 0; }
    virtual void* Seekoff(void* ret, long off, int way, int which) {
        ++seeks;
        if (way == 1 && (which & 1)) {
            const long long np = (long long)pos + off;
            if (np < 0 || np > (long long)data.size()) badSeek = true;
            else pos = size_t(np);
        } else {
            badSeek = true;
        }
        std::memset(ret, 0, 16);
        std::memcpy(ret, &pos, 4);
        return ret;
    }
    virtual void* Seekpos(void* ret, int, int, int, int, int) { badSeek = true; return ret; }
    virtual void* Setbuf(char*, int) { return this; }
    virtual int Sync() { return 0; }
    virtual void Imbue(const void*) {}

    std::vector<uint8_t> data;
    size_t pos = 0;
    int gets = 0, seeks = 0;
    bool badSeek = false;
};

struct ReadCtx {
    const int* chunks = nullptr;
    int count = 0;
    int done = 0;         // completed reads
    int rets[64] = {};
    uint8_t* out = nullptr;  // the bytes of the completed reads, concatenated
    size_t outLen = 0;
};

// fastcall(gz, -, ctx): the reads one by one through the object's xsgetn (vtable slot 6); a throw leaves through
// throwcatch's stub (no destructors here).
uint32_t __fastcall ReadAll(void* gz, void*, ReadCtx* c) {
    using Xsgetn = int(__thiscall*)(void*, char*, int);
    const Xsgetn fn = reinterpret_cast<Xsgetn>(uintptr_t((*reinterpret_cast<uint32_t**>(gz))[6]));
    for (int i = 0; i < c->count; ++i) {
        const int r = fn(gz, reinterpret_cast<char*>(c->out + c->outLen), c->chunks[i]);
        c->rets[i] = r;
        if (r > 0) c->outLen += size_t(r);
        c->done = i + 1;
    }
    return 0;
}

std::vector<uint8_t> RawDeflate(const std::vector<uint8_t>& in, int level) {
    std::vector<uint8_t> z(in.size() + in.size() / 100 + 64);
    uint32_t len = uint32_t(z.size());
    if (h3::res::zlib::Compress2(z.data(), &len, in.data(), uint32_t(in.size()), level) != 0 || len < 6) return {};
    return std::vector<uint8_t>(z.begin() + 2, z.begin() + (len - 4));  // the zlib header and the adler-32 dropped
}

std::string Hex(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "0x%x", v);
    return b;
}

}  // namespace

TEST(Diff_GzInflateBuf_Malformed) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    throwcatch::ThrowCatcher catcher;
    std::mt19937 rng(4096);
    alignas(16) static uint8_t object[0x100];
    std::vector<uint8_t> imageOut(1u << 20), ourOut(1u << 20);
    int cases = 0, thrown = 0, refusedEndless = 0, raw = 0, positions = 0, bad = 0;
    const int total = test::Cases(6000);
    for (int it = 0; it < total && bad < 8; ++it) {
        // The payload.
        const int sizeKind = int(rng() % 8);
        size_t n = sizeKind == 0 ? 0 : sizeKind == 1 ? rng() % 8 : sizeKind == 2 ? 500 + rng() % 30
                 : sizeKind == 3 ? 1024 + rng() % 3 - 1 : sizeKind == 7 && rng() % 4 == 0 ? 60000 + rng() % 10000
                 : rng() % 5000;
        std::vector<uint8_t> payload(n);
        const bool text = rng() % 2;
        for (auto& b : payload) b = uint8_t(text ? 'a' + rng() % 4 : rng());
        const std::vector<uint8_t> deflated = RawDeflate(payload, int(rng() % 10));
        if (deflated.empty() && n > 0) continue;
        // The header.
        std::vector<uint8_t> f = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 0, 3};
        uint8_t flags = 0;
        if (rng() % 2) flags |= 0x02;
        if (rng() % 2) flags |= 0x04;
        if (rng() % 2) flags |= 0x08;
        if (rng() % 2) flags |= 0x10;
        if (rng() % 10 == 0) flags |= uint8_t(0x20 << (rng() % 3));
        if (rng() % 15 == 0) f[2] = uint8_t(rng() % 3 == 0 ? 0 : rng());
        f[3] = flags;
        for (int i = 4; i < 10; ++i) f[size_t(i)] = uint8_t(rng());
        if (flags & 0x04) {
            const unsigned len = rng() % 3 == 0 ? 0 : rng() % 4 == 0 ? 500 + rng() % 600 : rng() % 40;
            f.push_back(uint8_t(len));
            f.push_back(uint8_t(len >> 8));
            for (unsigned i = 0; i < len; ++i) f.push_back(uint8_t(rng()));
        }
        for (const uint8_t bit : {uint8_t(0x08), uint8_t(0x10)})
            if (flags & bit) {
                const unsigned len = rng() % 4 == 0 ? 520 + rng() % 600 : rng() % 30;
                for (unsigned i = 0; i < len; ++i) f.push_back(uint8_t(1 + rng() % 255));
                f.push_back(0);
            }
        if (flags & 0x02) {
            f.push_back(uint8_t(rng()));
            f.push_back(uint8_t(rng()));
        }
        const size_t headerEnd = f.size();
        f.insert(f.end(), deflated.begin(), deflated.end());
        const size_t deflateEnd = f.size();
        for (int i = 0; i < 8; ++i) f.push_back(uint8_t(rng()));  // the trailer is not checked
        // The damage.
        const int damage = int(rng() % 9);
        if (damage == 1) {
            f.resize(rng() % (f.size() + 1));                           // cut anywhere
        } else if (damage == 2) {
            f.resize(std::min(f.size(), size_t(rng() % (headerEnd + 2))));  // cut in the header
        } else if (damage == 3) {
            f.resize(deflateEnd + rng() % 8);                           // cut in the trailer
        } else if (damage == 4 && deflateEnd > headerEnd) {
            f[headerEnd + rng() % (deflateEnd - headerEnd)] ^= uint8_t(1 + rng() % 255);  // corrupt deflate data
        } else if (damage == 5) {
            const size_t extra = rng() % 3 == 0 ? 512 - (f.size() % 512) : 1 + rng() % 600;
            for (size_t i = 0; i < extra; ++i) f.push_back(uint8_t(rng()));  // bytes after the member
        } else if (damage == 6 && f.size() >= 512) {
            f.resize(f.size() / 512 * 512);  // cut at a window's end: the next sgetn gives 0 (not a short window)
        } else if (damage == 7) {
            // Not gzip (the raw copy): no magic, a lone 0x1f, 0x1f and a wrong second byte, or an empty source.
            const int r = int(rng() % 4);
            if (r == 0) f[0] = uint8_t(rng() % 0x1f);
            else if (r == 1) f.resize(1);
            else if (r == 2) f[1] = uint8_t(rng() % 0x8b);
            else f.clear();
            if (rng() % 3 == 0 && f.size() > 1) f.resize(rng() % 3 == 0 ? f.size() / 512 * 512 : rng() % f.size());
        }
        const bool rawMode = f.size() < 2 || f[0] != 0x1f || f[1] != 0x8b;
        if (rawMode) ++raw;
        // The reads.
        std::vector<int> chunks;
        const size_t want = payload.size() + 1024;
        size_t asked = 0;
        while (asked < want && chunks.size() < 60) {
            const int c = rng() % 3 == 0 ? 1 + int(rng() % 16) : rng() % 3 == 0 ? 512 : 1 + int(rng() % 3000);
            chunks.push_back(c);
            asked += size_t(c);
        }
        if (rng() % 4 == 0) chunks.push_back(1);  // a read past the end again
        // Ours first: it tells which reads the image may never return from.
        h3::campaign::GzInflateBuf ours(f.data(), f.size());
        const bool ctorRefused = ours.Refused();
        std::vector<int> ourRets;
        size_t ourLen = 0;
        bool endless = ours.Refused() && ours.Endless();
        int imageReads = int(chunks.size());
        if (!ours.Refused()) {
            for (size_t i = 0; i < chunks.size(); ++i) {
                const int r = ours.Read(ourOut.data() + ourLen, chunks[i]);
                if (ours.Refused()) {
                    if (ours.Endless()) {
                        endless = true;
                        imageReads = int(i);  // the image is not asked for this read
                    }
                    break;
                }
                ourRets.push_back(r);
                ourLen += size_t(r);
            }
        }
        if (endless) ++refusedEndless;
        // The image.
        FakeSource src;
        src.data = f;
        std::memset(object, 0xCD, sizeof object);
        ++cases;
        std::string d;
        uint32_t ctor = throwcatch::CallCatching(kCtor, uint32_t(uintptr_t(object)), 0, uint32_t(uintptr_t(&src)));
        if (ctor == 0xFFFFFFFF && rawMode) {
            // The constructor's own catches (bool) of the magic test, done here: the inner one puts the first byte
            // back (not reached when the source was empty: that throw is outside it; a wrong second byte was put
            // back before its throw), the outer one sets m_ok = false, and the constructor ends (its buffer owner
            // released).
            const int putBacks = f.empty() ? 0 : 1;
            uint32_t nextIn, availIn;
            std::memcpy(&nextIn, object + 0x3c, 4);
            std::memcpy(&availIn, object + 0x40, 4);
            nextIn -= uint32_t(putBacks);
            availIn += uint32_t(putBacks);
            std::memcpy(object + 0x3c, &nextIn, 4);
            std::memcpy(object + 0x40, &availIn, 4);
            object[0x80] = 0;  // m_ok
            ctor = 0;
        }
        if (ctor == 0xFFFFFFFF) {
            if (throwcatch::g_thrown != kDataErrorVtbl) d += "ctor threw " + Hex(throwcatch::g_thrown) + " ";
            ++thrown;
            if (!ctorRefused) d += "ctor threw, ours did not refuse ";
        } else if (ctorRefused) {
            d += "ours refused the constructor, the image did not throw ";
        }
        if (d.empty() && ctor != 0xFFFFFFFF) {
            ReadCtx c;
            c.chunks = chunks.data();
            c.count = imageReads;
            c.out = imageOut.data();
            const uint32_t r = throwcatch::CallCatching(uint32_t(uintptr_t(&ReadAll)), uint32_t(uintptr_t(object)), 0,
                                                        uint32_t(uintptr_t(&c)));
            const bool threw = r == 0xFFFFFFFF;
            if (threw) {
                ++thrown;
                if (throwcatch::g_thrown != kDataErrorVtbl) d += "read threw " + Hex(throwcatch::g_thrown) + " ";
            }
            // Ours: the same reads, refused at the one the image threw at.
            const int ourDone = int(ourRets.size());
            if (threw) {
                if (!ours.Refused() || ours.Endless() || ourDone != c.done)
                    d += "image threw at read " + std::to_string(c.done) + ", ours " +
                         (ours.Refused() ? "refused at " + std::to_string(ourDone) : std::string("did not refuse")) + " ";
            } else if (ours.Refused() && !ours.Endless()) {
                d += "ours refused read " + std::to_string(ourDone) + ", the image did not throw (image read " +
                     std::to_string(ourDone < c.done ? c.rets[ourDone] : -99) + ", payload " +
                     std::to_string(payload.size()) + ", header " + std::to_string(headerEnd) + ", deflate end " +
                     std::to_string(deflateEnd) + ", chunk " + std::to_string(chunks[size_t(ourDone)]) + ") ";
            }
            const int k = std::min(c.done, ourDone);
            for (int i = 0; i < k && d.empty(); ++i)
                if (c.rets[i] != ourRets[size_t(i)])
                    d += "read " + std::to_string(i) + ": " + std::to_string(c.rets[i]) + "/" +
                         std::to_string(ourRets[size_t(i)]) + " ";
            if (d.empty()) {
                size_t len = 0;
                for (int i = 0; i < k; ++i) len += size_t(std::max(0, c.rets[i]));
                if (std::memcmp(imageOut.data(), ourOut.data(), len) != 0) d += "data ";
            }
            if (!threw && d.empty()) {
                ref::CallThis<void>(kDtor, static_cast<void*>(object));
                const std::optional<size_t> pos = ours.SourcePosition();
                if (src.badSeek) d += "seek ";
                if (pos) {
                    ++positions;
                    if (*pos != src.pos) d += "source position " + std::to_string(src.pos) + "/" + std::to_string(*pos) + " ";
                }
            }
        }
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + " size " + std::to_string(f.size()) +
                                               " flags " + Hex(flags) + " damage " + std::to_string(damage) + ": " + d);
    }
    std::printf("  members %d, image throws %d, ours endless %d, raw %d, positions compared %d\n", cases, thrown,
                refusedEndless, raw, positions);
    CHECK(cases > 100);
    CHECK_EQ(bad, 0);
}
