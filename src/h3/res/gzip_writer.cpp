#include "h3/res/gzip_writer.h"

#include <cerrno>

#include "h3/res/inflate.h"

namespace h3::res {

namespace {
// The .gz header gz_open writes (gzio.c gz_magic, zutil.h OS_CODE of WIN32).
constexpr int kGzMagic0 = 0x1f;
constexpr int kGzMagic1 = 0x8b;
constexpr int kOsCode = 0x0b;
}  // namespace

// TGzFile::~TGzFile GOG 0x4d6d60
GzWriter::~GzWriter() {
    if (open_) Close();
}

bool GzWriter::Open(const std::string& path, const char* mode) {
    if (open_) Close();
    memory_ = false;
    return OpenImpl(path.c_str(), mode);
}

bool GzWriter::OpenMemory(const char* mode) {
    if (open_) Close();
    memory_ = true;
    mem_.clear();
    return OpenImpl(nullptr, mode);
}

// gz_open 0x6067f0 (0x605890), the write branch.
bool GzWriter::OpenImpl(const char* path, const char* mode) {
    if (mode == nullptr) return false;
    int level = zlib::kDefaultCompression;
    int strategy = zlib::kDefaultStrategy;
    const char* p = mode;
    char fmode[80];  // copy of mode, without the compression level
    char* m = fmode;
    stream_ = zlib::Stream{};
    z_err_ = zlib::kOk;
    crc_ = 0;  // crc32(0L, Z_NULL, 0)
    mode_ = '\0';
    do {
        if (*p == 'r') mode_ = 'r';
        if (*p == 'w' || *p == 'a') mode_ = 'w';
        if (*p >= '0' && *p <= '9') {
            level = *p - '0';
        } else if (*p == 'f') {
            strategy = zlib::kFiltered;
        } else if (*p == 'h') {
            strategy = zlib::kHuffmanOnly;
        } else {
            *m++ = *p;  // copy the mode (the terminating NUL too)
        }
    } while (*p++ && m != fmode + sizeof(fmode));
    if (mode_ != 'w') return false;  // no mode (NULL in zlib) or a read mode (GzReader)

    const int err = zlib::DeflateInit2(&stream_, level, zlib::kDeflated, -zlib::kMaxWbits, zlib::kDefMemLevel, strategy);
    outbuf_.assign(kBufSize, 0);
    stream_.next_out = outbuf_.data();
    if (err != zlib::kOk) {
        Destroy();
        return false;
    }
    stream_.avail_out = kBufSize;
    if (!memory_) {
        file_ = std::fopen(path, fmode);
        if (file_ == nullptr) {
            Destroy();
            return false;
        }
        // A very simple .gz header: magic, Z_DEFLATED, flags 0, time 0, xflags 0, OS_CODE.
        std::fprintf(file_, "%c%c%c%c%c%c%c%c%c%c", kGzMagic0, kGzMagic1, zlib::kDeflated, 0, 0, 0, 0, 0, 0, kOsCode);
    } else {
        const uint8_t header[10] = {kGzMagic0, kGzMagic1, zlib::kDeflated, 0, 0, 0, 0, 0, 0, kOsCode};
        mem_.insert(mem_.end(), header, header + sizeof(header));
    }
    open_ = true;
    return true;
}

size_t GzWriter::Put(const uint8_t* p, size_t n) {
    if (memory_) {
        mem_.insert(mem_.end(), p, p + n);
        return n;
    }
    return std::fwrite(p, 1, n, file_);
}

// gzwrite 0x606ef0 (0x605f90).
int GzWriter::Write(const void* buf, unsigned len) {
    if (!open_ || mode_ != 'w') return zlib::kStreamError;
    stream_.next_in = static_cast<const uint8_t*>(buf);
    stream_.avail_in = len;
    while (stream_.avail_in != 0) {
        if (stream_.avail_out == 0) {
            stream_.next_out = outbuf_.data();
            if (Put(outbuf_.data(), kBufSize) != kBufSize) {
                z_err_ = zlib::kErrno;
                break;
            }
            stream_.avail_out = kBufSize;
        }
        z_err_ = zlib::Deflate(&stream_, zlib::kNoFlush);
        if (z_err_ != zlib::kOk) break;
    }
    // crc32(crc, buf, len): the whole len; a NULL buffer gives 0.
    crc_ = buf == nullptr ? 0 : Crc32(static_cast<const uint8_t*>(buf), len, crc_);
    return int(len - stream_.avail_in);
}

// do_flush 0x606f80 (0x606020): deflate with the flush until it leaves free room in the output buffer.
int GzWriter::DoFlush(int flush) {
    if (!open_ || mode_ != 'w') return zlib::kStreamError;
    bool done = false;
    stream_.avail_in = 0;  // should be zero already anyway
    for (;;) {
        const unsigned len = kBufSize - stream_.avail_out;
        if (len != 0) {
            if (Put(outbuf_.data(), len) != len) {
                z_err_ = zlib::kErrno;
                return zlib::kErrno;
            }
            stream_.next_out = outbuf_.data();
            stream_.avail_out = kBufSize;
        }
        if (done) break;
        z_err_ = zlib::Deflate(&stream_, flush);
        // Ignore the second of two consecutive flushes.
        if (len == 0 && z_err_ == zlib::kBufError) z_err_ = zlib::kOk;
        // deflate has finished flushing only when it has not used up all the available output space.
        done = stream_.avail_out != 0 || z_err_ == zlib::kStreamEnd;
        if (z_err_ != zlib::kOk && z_err_ != zlib::kStreamEnd) break;
    }
    return z_err_ == zlib::kStreamEnd ? zlib::kOk : z_err_;
}

// putLong 0x6070d0 (0x606170): LSB first, fputc without checks.
void GzWriter::PutLong(uint32_t x) {
    for (int n = 0; n < 4; n++) {
        const uint8_t c = uint8_t(x & 0xff);
        if (memory_) {
            mem_.push_back(c);
        } else {
            std::fputc(c, file_);
        }
        x >>= 8;
    }
}

// gzclose 0x607080 (0x606120).
int GzWriter::Close() {
    if (!open_) return zlib::kStreamError;
    if (mode_ == 'w') {
        if (DoFlush(zlib::kFinish) != zlib::kOk) return Destroy();
        PutLong(crc_);
        PutLong(stream_.total_in);
    }
    return Destroy();
}

// destroy 0x606c00 (0x605ca0).
int GzWriter::Destroy() {
    int err = zlib::kOk;
    if (stream_.state != nullptr) err = zlib::DeflateEnd(&stream_);
    if (file_ != nullptr && std::fclose(file_)) {
        if (errno != ESPIPE) err = zlib::kErrno;  // fclose is broken for pipes in HP/UX
    }
    file_ = nullptr;
    if (z_err_ < 0) err = z_err_;
    outbuf_.clear();
    outbuf_.shrink_to_fit();
    open_ = false;
    return err;
}

}  // namespace h3::res
