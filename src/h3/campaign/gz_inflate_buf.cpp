#include "h3/campaign/gz_inflate_buf.h"

#include <algorithm>
#include <cstring>

namespace h3::campaign {

namespace {
constexpr size_t kWindow = 512;  // GZ_WINDOW_SIZE: the input and the output windows
// The gzip member header (RFC 1952).
constexpr int kGzMagic1 = 0x1f, kGzMagic2 = 0x8b;
constexpr int kGzDeflated = 8;  // CM: Z_DEFLATED
constexpr int kGzFlagHeaderCrc = 0x02, kGzFlagExtra = 0x04, kGzFlagName = 0x08, kGzFlagComment = 0x10,
              kGzFlagReserved = 0xe0;
constexpr int kGzFixedTail = 6;   // MTIME (4), XFL, OS after the flags
constexpr int kGzHeaderCrcSize = 2;
constexpr int kGzTrailerSize = 8;  // CRC32 and ISIZE
}  // namespace

// TGzInflateBuf::TGzInflateBuf GOG 0x4d6050.
GzInflateBuf::GzInflateBuf(const uint8_t* data, size_t len) : src_(data), len_(len), in_(kWindow), out_(kWindow) {
    // not ported: TRuntimeError::TRuntimeError GOG 0x49a0c0 - the TAllocationFailure thrown when a window's new[]
    // fails (here std::vector's bad_alloc; a 512-byte allocation, never reached in play).
    z_.next_in = in_.data();
    z_.avail_in = 0;
    z_.next_out = out_.data();
    z_.avail_out = unsigned(kWindow);
    // The magic: a missing or wrong byte is put back and the buffer copies the source ("not ok"); an end of the
    // source before the first byte (magic -1) puts nothing back.
    const int magic = GetC();
    if (magic != kGzMagic1) {
        if (magic != -1) PutBackC();
        ok_ = false;
        return;
    }
    const int next = GetC();
    if (next != kGzMagic2) {
        if (next != -1) PutBackC();
        PutBackC();
        ok_ = false;
        return;
    }
    // TGzInflateBuf::TDataError::TDataError GOG 0x4d65e0: thrown at every _mustGetC past the source end, a method
    // other than Z_DEFLATED, or a reserved flag bit.
    if (MustGetC() != kGzDeflated) { refused_ = true; return; }
    const int flags = MustGetC();
    if (flags < 0 || (flags & kGzFlagReserved)) { refused_ = true; return; }
    for (int skip = kGzFixedTail; skip > 0; --skip)
        if (MustGetC() < 0) { refused_ = true; return; }
    if (flags & kGzFlagExtra) {
        const int lo = MustGetC();
        if (lo < 0) { refused_ = true; return; }
        const int hi = MustGetC();
        if (hi < 0) { refused_ = true; return; }
        for (unsigned extra = unsigned(lo) + (unsigned(hi) << 8); extra > 0; --extra)
            if (MustGetC() < 0) { refused_ = true; return; }
    }
    for (const int bit : {kGzFlagName, kGzFlagComment})
        if (flags & bit)
            for (;;) {
                const int c = MustGetC();
                if (c < 0) { refused_ = true; return; }
                if (c == 0) break;
            }
    if (flags & kGzFlagHeaderCrc)
        for (int i = 0; i < kGzHeaderCrcSize; ++i)
            if (MustGetC() < 0) { refused_ = true; return; }
    res::zlib::InflateInit2(&z_, -res::zlib::kMaxWbits);
    inflating_ = true;
}

GzInflateBuf::~GzInflateBuf() {
    if (inflating_) res::zlib::InflateEnd(&z_);
}

size_t GzInflateBuf::SourceGet(uint8_t* dst, size_t n) {
    const size_t count = std::min(n, len_ - srcPos_);
    std::memcpy(dst, src_ + srcPos_, count);
    srcPos_ += count;
    return count;
}

// TGzInflateBuf::_getC GOG 0x4d5fd0: the next input byte; an empty window is refilled by sgetn(512) (a short read
// marks the source's end); -1 at the end.
int GzInflateBuf::GetC() {
    if (z_.avail_in == 0) {
        if (sourceEof_) return -1;
        const size_t count = SourceGet(in_.data(), kWindow);
        if (count < kWindow) sourceEof_ = true;
        z_.next_in = in_.data();
        z_.avail_in = unsigned(count);
        if (z_.avail_in == 0) return -1;
    }
    --z_.avail_in;
    return *z_.next_in++;
}

// TGzInflateBuf::_mustGetC GOG 0x4d6ba0: _getC; -1 throws TDataError.
int GzInflateBuf::MustGetC() {
    return GetC();  // -1 stands for the throw of TGzInflateBuf::TDataError::TDataError GOG 0x4d65e0: the callers refuse
}

// _putBackC (inlined into the constructor): the byte goes back into the input window.
void GzInflateBuf::PutBackC() {
    --z_.next_in;
    ++z_.avail_in;
}

// TGzInflateBuf::underflow GOG 0x4d6920: a new output window. false: not reproduced (a throw or an endless loop).
// The trailer's _mustGetLong is eight inlined _mustGetC: _getC GOG 0x4d5fd0 and the throw of TDataError GOG 0x4d65e0.
bool GzInflateBuf::Underflow() {
    while (z_.avail_out > 0) {
        if (z_.avail_in == 0 && sourceEof_) break;
        if (z_.avail_in == 0) {
            const size_t count = SourceGet(in_.data(), kWindow);
            if (count < kWindow) sourceEof_ = true;
            z_.next_in = in_.data();
            z_.avail_in = unsigned(count);
        }
        if (z_.avail_in > 0) {
            if (ok_) {
                if (inflating_) {
                    const int result = res::zlib::Inflate(&z_, res::zlib::kSyncFlush);
                    // not ported: TAllocationFailure::TAllocationFailure GOG 0x4d6b80 - Z_MEM_ERROR, an allocation failure only.
                    if (result == res::zlib::kDataError) return false;  // TDataError
                    if (result == res::zlib::kStreamEnd) {
                        res::zlib::InflateEnd(&z_);
                        inflating_ = false;
                        // The trailer: _mustGetLong twice (eight _mustGetC, not checked).
                        for (int i = 0; i < kGzTrailerSize; ++i)
                            if (MustGetC() < 0) return false;
                        break;
                    }
                } else {
                    // After the stream end with input left: nothing changes, the original's loop never ends.
                    endless_ = true;
                    return false;
                }
            } else {
                const unsigned count = std::min(z_.avail_in, z_.avail_out);
                std::memcpy(z_.next_out, z_.next_in, count);
                z_.next_in += count;
                z_.avail_in -= count;
                z_.next_out += count;
                z_.avail_out -= count;
            }
        }
    }
    gnext_ = 0;
    gend_ = kWindow - z_.avail_out;
    z_.next_out = out_.data();
    z_.avail_out = unsigned(kWindow);
    return true;
}

int GzInflateBuf::Read(void* buf, int n) {
    if (refused_ || n <= 0) return 0;
    uint8_t* out = static_cast<uint8_t*>(buf);
    int got = 0;
    while (got < n) {
        if (gnext_ == gend_) {  // uflow: underflow, EOF when the new window is empty
            if (!Underflow()) {
                refused_ = true;
                return 0;
            }
            if (gend_ == 0) break;
        }
        const size_t k = std::min(size_t(n - got), gend_ - gnext_);
        std::memcpy(out + got, out_.data() + gnext_, k);
        gnext_ += k;
        got += int(k);
    }
    return got;
}

// ~TGzInflateBuf GOG 0x4d6820: the source is sought back by the input left in the window (and, not ok, by the
// output not read), so it stands right after what was used.
std::optional<size_t> GzInflateBuf::SourcePosition() const {
    if (refused_) return std::nullopt;
    size_t pos = srcPos_ - z_.avail_in;
    if (!ok_) pos -= gend_ - gnext_;
    return pos;
}

}  // namespace h3::campaign
