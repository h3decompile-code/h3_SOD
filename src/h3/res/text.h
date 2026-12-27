#pragma once
// The game's text resources (TXT from H3bitmap.lod). Reference in Heroes3.exe (RUS):
//   H3TextFile  - vftable 0x641d80, constructor 0x5bc000 (this, name, size, data): a list of lines;
//   H3TextTable - vftable 0x641d8c, constructor 0x5bc2d0 (this, name, size, data): rows split into cells by '\t'.
// Parsing is done in place in a copy of the data (size bytes, no terminating zero), strings are pointers into it.
// Quirks of the original, ported literally:
//   - number of lines = number of '\r' characters in the whole file; after '\r' exactly 2 bytes are skipped ("\r\n"
//     is expected);
//   - a line (H3TextFile) or a cell (H3TextTable) starting with '"' loses that quote, and the character before the
//     end (usually the closing quote) is overwritten with a zero;
//   - H3TextFile lines have trailing '\t' trimmed (H3TextTable cells do not);
//   - any run of consecutive '"' inside a string collapses into one quote (not pairwise, as in CSV).
// Undefined behaviour of the original: if '\r' is not followed by '\n' or the file does not end with "\r\n", the
// original reads past the buffer. Here the buffer is zero-padded and the search is bounded - results on such inputs
// are not compared.
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace h3::res {

class TextFile {
public:
    void Parse(const uint8_t* data, size_t size);
    size_t Count() const { return lines_.size(); }
    const char* Line(size_t i) const { return buffer_.data() + lines_[i]; }
    char* MutableLine(size_t i) { return buffer_.data() + lines_[i]; }  // initializePlayerColors modifies the buffer
    // HD's text fix: the line becomes a copy of `text` (HD points it into the other file).
    void SetLine(size_t i, const char* text);

private:
    std::vector<char> buffer_;
    std::vector<size_t> lines_;  // line offsets in buffer_
};

class TextTable {
public:
    void Parse(const uint8_t* data, size_t size);
    size_t Rows() const { return rows_.size(); }
    size_t Columns(size_t row) const { return rows_[row].size(); }
    const char* Cell(size_t row, size_t col) const { return buffer_.data() + rows_[row][col]; }
    char* MutableCell(size_t row, size_t col) { return buffer_.data() + rows_[row][col]; }
    bool HasCell(size_t row, size_t col) const { return row < rows_.size() && col < rows_[row].size(); }
    void SwapCells(size_t row, size_t a, size_t b) { std::swap(rows_[row][a], rows_[row][b]); }

private:
    std::vector<char> buffer_;
    std::vector<std::vector<size_t>> rows_;
};

}  // namespace h3::res
