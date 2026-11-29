#pragma once
// TGzInflateBuf (homm3-decomp gzinflatebuf.cpp): the streambuf the campaign code reads a .h3c through (the campaign
// header, each scenario's map header and the scenario's whole map). GOG addresses:
//   TGzInflateBuf::TGzInflateBuf 0x4d6050, _getC 0x4d5fd0, _mustGetC 0x4d6ba0, underflow 0x4d6920,
//   ~TGzInflateBuf 0x4d6820, TDataError::TDataError 0x4d65e0.
// Reproduced step by step over the game's zlib 1.1.3 inflate (h3/res/zinflate.h): the source is the streambuf at its
// current position (here: the bytes from there to the end), pulled in 512-byte windows (sgetn; a short one marks the
// source's end); the output window is 512 bytes per underflow (Z_SYNC_FLUSH). The constructor reads the gzip header
// byte by byte from the input window:
//   - no 0x1f 0x8b at the start (or the source ends inside it): the bytes are put back and the buffer copies the source
//     as it is ("not ok": every underflow copies min(input, output) bytes);
//   - method other than 8, flag bits 0xe0, or the source ending inside the header: TDataError (an exception);
//   - FEXTRA, FNAME, FCOMMENT, FHCRC are skipped; then raw inflate (inflateInit2 with -MAX_WBITS).
// A corrupt stream (Z_DATA_ERROR) throws TDataError in the underflow whose inflate call meets it; at the stream end
// the 8-byte trailer is read (not checked: no CRC or size test; a source ending inside it throws TDataError) and
// inflation stops. The destructor seeks the source back by the input not consumed (and, when not ok, by the output
// not read), so the source then stands right after what the inflater used.
// Refused() (a read or the constructor that does not return normally in the original): a TDataError throw, or an
// underflow after the stream end while input is left - the original's loop never ends there (m_ok with nothing to
// inflate; Endless()).
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "h3/map/h3m_io.h"
#include "h3/res/zinflate.h"

namespace h3::campaign {

class GzInflateBuf : public map::MapFile {
public:
    // TGzInflateBuf::TGzInflateBuf GOG 0x4d6050 over the source bytes [data, data + len).
    GzInflateBuf(const uint8_t* data, size_t len);
    ~GzInflateBuf() override;
    GzInflateBuf(const GzInflateBuf&) = delete;
    GzInflateBuf& operator=(const GzInflateBuf&) = delete;

    // TStreamBufFile::read over this buffer: sgetn(buf, n) (basic_streambuf::xsgetn through underflow) - the bytes
    // delivered (fewer at the end of the data). After a refusal every read returns 0.
    int Read(void* buf, int n) override;

    bool Gzip() const { return ok_; }        // the gzip header was found ("m_ok")
    bool Refused() const { return refused_; }
    // The refusal was a read the original never returns from (its underflow loops after the stream end while input is
    // left); false for a refusal that is the original's TDataError throw.
    bool Endless() const { return endless_; }
    // ~TGzInflateBuf GOG 0x4d6820: where the source stands after the destructor's seek-backs, relative to data.
    // nullopt after a refusal.
    std::optional<size_t> SourcePosition() const;

private:
    int GetC();      // _getC GOG 0x4d5fd0
    int MustGetC();  // _mustGetC GOG 0x4d6ba0 (-1: TDataError)
    void PutBackC();
    size_t SourceGet(uint8_t* dst, size_t n);  // the source's sgetn
    bool Underflow();  // underflow GOG 0x4d6920: false - refused

    const uint8_t* src_;
    size_t len_;
    size_t srcPos_ = 0;  // the source's position (bytes taken by sgetn)
    std::vector<uint8_t> in_, out_;  // the 512-byte input and output windows (the original's one 0x400 buffer)
    res::zlib::InflateStream z_;
    bool sourceEof_ = false;
    bool ok_ = true;
    bool inflating_ = false;
    bool refused_ = false;
    bool endless_ = false;
    size_t gnext_ = 0, gend_ = 0;  // the get area [gnext_, gend_) of out_
};

}  // namespace h3::campaign
