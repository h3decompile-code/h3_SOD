#include "h3/res/gzip.h"

#include <share.h>
#include <cstring>
#include <fstream>
#include <iterator>

#include "h3/res/inflate.h"

namespace h3::res {

namespace {
constexpr size_t kBufSize = 16384;  // Z_BUFSIZE
// The gzip header's flag byte (gzio.c).
constexpr int kHeadCrc = 0x02;     // HEAD_CRC: a header CRC16 follows
constexpr int kExtraField = 0x04;  // EXTRA_FIELD
constexpr int kOrigName = 0x08;    // ORIG_NAME: a zero-terminated file name
constexpr int kComment = 0x10;     // COMMENT: a zero-terminated comment
constexpr int kReserved = 0xE0;    // RESERVED: must be zero
}  // namespace

// TGzFile::~TGzFile GOG 0x4d6d60
GzReader::~GzReader() {
    if (inflateOpen_) zlib::InflateEnd(&stream_);
}

bool GzReader::Open(const std::string& path) {
    std::FILE* f = _fsopen(path.c_str(), "rb", _SH_DENYNO);  // a reader keeps nobody from writing the file (as fopen)
    if (!f) return false;
    disk_.reset(f);
    std::setvbuf(f, nullptr, _IONBF, 0);  // the pieces are kBufSize already
    path_ = path;
    file_.clear();
    OpenStream();
    return true;
}

void GzReader::OpenMemory(const uint8_t* data, size_t len) {
    disk_.reset();
    file_.assign(data, data + len);
    OpenStream();
}

// gz_open for reading: the input buffer, inflateInit2(-MAX_WBITS), check_header.
void GzReader::OpenStream() {
    if (inflateOpen_) zlib::InflateEnd(&stream_);
    stream_ = zlib::InflateStream();
    filePos_ = 0;
    inbuf_.assign(kBufSize, 0);
    stream_.next_in = inbuf_.data();
    zErr_ = zlib::kOk;
    zEof_ = false;
    crc_ = 0;  // crc32(0L, Z_NULL, 0)
    transparent_ = false;
    drained_ = false;
    data_.clear();
    zlib::InflateInit2(&stream_, -zlib::kMaxWbits);
    inflateOpen_ = true;
    CheckHeader();
}

size_t GzReader::FRead(uint8_t* dst, size_t n) {
    if (disk_) return std::fread(dst, 1, n, disk_.get());
    const size_t k = std::min(n, file_.size() - filePos_);
    std::memcpy(dst, file_.data() + filePos_, k);
    filePos_ += k;
    return k;
}

// get_byte: the next input byte, the buffer refilled by fread; EOF (-1) at the end (z_eof).
int GzReader::GetByte() {
    if (zEof_) return -1;
    if (stream_.avail_in == 0) {
        stream_.avail_in = unsigned(FRead(inbuf_.data(), kBufSize));
        if (stream_.avail_in == 0) {
            zEof_ = true;
            return -1;
        }
        stream_.next_in = inbuf_.data();
    }
    stream_.avail_in--;
    return *stream_.next_in++;
}

// check_header: the gzip magic (else transparent mode, or Z_STREAM_END at the end), method and flags, the skipped
// fields; Z_DATA_ERROR when the file ends inside the header.
void GzReader::CheckHeader() {
    static const int kMagic[2] = {0x1f, 0x8b};
    int c;
    for (int len = 0; len < 2; len++) {
        c = GetByte();
        if (c != kMagic[len]) {
            if (len != 0) stream_.avail_in++, stream_.next_in--;
            if (c != -1) {
                stream_.avail_in++, stream_.next_in--;
                transparent_ = true;
            }
            zErr_ = stream_.avail_in != 0 ? zlib::kOk : zlib::kStreamEnd;
            return;
        }
    }
    const int method = GetByte();
    const int flags = GetByte();
    if (method != zlib::kDeflated || (flags & kReserved) != 0) {
        zErr_ = zlib::kDataError;
        return;
    }
    for (int len = 0; len < 6; len++) (void)GetByte();  // time, xflags and OS code
    if (flags & kExtraField) {  // len is garbage at EOF, but the loop then quits
        unsigned len = unsigned(GetByte());
        len += unsigned(GetByte()) << 8;
        while (len-- != 0 && GetByte() != -1) {}
    }
    if (flags & kOrigName)
        while ((c = GetByte()) != 0 && c != -1) {}
    if (flags & kComment)
        while ((c = GetByte()) != 0 && c != -1) {}
    if (flags & kHeadCrc)
        for (int len = 0; len < 2; len++) (void)GetByte();
    zErr_ = zEof_ ? zlib::kDataError : zlib::kOk;
}

// getLong: four bytes little-endian; EOF at the last one sets Z_DATA_ERROR.
uint32_t GzReader::GetLong() {
    uint32_t x = uint32_t(GetByte());
    x += uint32_t(GetByte()) << 8;
    x += uint32_t(GetByte()) << 16;
    const int c = GetByte();
    if (c == -1) zErr_ = zlib::kDataError;
    x += uint32_t(c) << 24;
    return x;
}

// gzread.
int GzReader::Read(void* buf, unsigned len) {
    if (file_.empty() && !inflateOpen_) return -1;  // not opened
    uint8_t* start = static_cast<uint8_t*>(buf);  // starting point for the crc
    if (zErr_ == zlib::kDataError || zErr_ == zlib::kErrno) return -1;
    if (zErr_ == zlib::kStreamEnd) return 0;  // EOF
    uint8_t* nextOut = static_cast<uint8_t*>(buf);
    stream_.next_out = nextOut;
    stream_.avail_out = len;
    while (stream_.avail_out != 0) {
        if (transparent_) {
            // The lookahead bytes first, then fread.
            unsigned n = stream_.avail_in;
            if (n > stream_.avail_out) n = stream_.avail_out;
            if (n > 0) {
                std::memcpy(stream_.next_out, stream_.next_in, n);
                nextOut += n;
                stream_.next_out = nextOut;
                stream_.next_in += n;
                stream_.avail_out -= n;
                stream_.avail_in -= n;
            }
            if (stream_.avail_out > 0) stream_.avail_out -= unsigned(FRead(nextOut, stream_.avail_out));
            len -= stream_.avail_out;
            stream_.total_in += len;
            stream_.total_out += len;
            if (len == 0) zEof_ = true;
            return int(len);
        }
        if (stream_.avail_in == 0 && !zEof_) {
            stream_.avail_in = unsigned(FRead(inbuf_.data(), kBufSize));
            if (stream_.avail_in == 0) zEof_ = true;
            stream_.next_in = inbuf_.data();
        }
        zErr_ = zlib::Inflate(&stream_, zlib::kNoFlush);
        if (zErr_ == zlib::kStreamEnd) {
            // The CRC and the original size.
            crc_ = Crc32(start, size_t(stream_.next_out - start), crc_);
            start = stream_.next_out;
            if (GetLong() != crc_) {
                zErr_ = zlib::kDataError;
            } else {
                (void)GetLong();
                // A concatenated .gz file goes on here.
                CheckHeader();
                if (zErr_ == zlib::kOk) {
                    const uint32_t totalIn = stream_.total_in, totalOut = stream_.total_out;
                    zlib::InflateReset(&stream_);
                    stream_.total_in = totalIn;
                    stream_.total_out = totalOut;
                    crc_ = 0;
                }
            }
        }
        if (zErr_ != zlib::kOk || zEof_) break;
    }
    crc_ = Crc32(start, size_t(stream_.next_out - start), crc_);
    return int(len - stream_.avail_out);
}

void GzReader::Drain() const {
    if (drained_) return;
    drained_ = true;
    GzReader r;
    if (!disk_) r.OpenMemory(file_.data(), file_.size());
    else if (!r.Open(path_)) return void(error_ = true);
    std::vector<uint8_t> buf(1u << 16);
    for (;;) {
        const int n = r.Read(buf.data(), unsigned(buf.size()));
        if (n < 0) {
            error_ = true;
            break;
        }
        if (n == 0) {
            // A 0 can come before an error (a member's end at EOF of a call cut short): one more look.
            const int m = r.Read(buf.data(), unsigned(buf.size()));
            if (m < 0) error_ = true;
            if (m <= 0) break;
            data_.insert(data_.end(), buf.begin(), buf.begin() + m);
            continue;
        }
        data_.insert(data_.end(), buf.begin(), buf.begin() + n);
    }
}

const std::vector<uint8_t>& GzReader::Data() const {
    Drain();
    return data_;
}

bool GzReader::HasError() const {
    Drain();
    return error_;
}

}  // namespace h3::res
