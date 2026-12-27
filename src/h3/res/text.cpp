#include "h3/res/text.h"

#include <cstring>

namespace h3::res {
namespace {

constexpr size_t kPad = 16;  // zeros after the data: strings that "ran away" past the end (see text.h) stop at them

// Quote collapsing (shared fragment of 0x5bc000 and 0x5bc2d0): for each '"', while the next character is also '"' and
// index < length, the length is decreased and the tail with the zero is shifted one byte to the left.
void Unquote(char* s) {
    int len = static_cast<int>(std::strlen(s));
    for (int i = 0; i < len; ++i) {
        if (s[i] != '"') continue;
        while (s[i + 1] == '"' && i < len) {
            --len;
            std::memmove(s + i + 1, s + i + 2, static_cast<size_t>(len - i));
        }
    }
}

// Search for '\r' (H3TextFile) bounded by the end of the padded buffer.
char* ScanTo(char* p, char* end, char a, char b) {
    while (p < end && *p != a && *p != b) ++p;
    return p;
}

size_t CountCr(const char* p, size_t n) {
    size_t c = 0;
    for (size_t i = 0; i < n; ++i) c += p[i] == '\r';
    return c;
}

}  // namespace

// TTextResource::TTextResource GOG 0x5bbba0 (RUS 0x5bc000).
void TextFile::Parse(const uint8_t* data, size_t size) {
    buffer_.assign(size + kPad, 0);
    if (size) std::memcpy(buffer_.data(), data, size);
    char* const base = buffer_.data();
    char* const limit = base + size + kPad - 1;
    lines_.assign(CountCr(base, size), 0);
    char* p = base;
    for (size_t& slot : lines_) {
        char* text;
        char* end;
        if (*p == '"') {
            text = ++p;
            p = ScanTo(p, limit, '\r', '\r');
            for (end = p; text < end && end[-1] == '\t'; --end) {}
            --end;  // overwrites the character before the end (the closing quote)
        } else {
            text = p;
            p = ScanTo(p, limit, '\r', '\r');
            for (end = p; text < end && end[-1] == '\t'; --end) {}
        }
        *end = '\0';
        p = p + 2 <= limit ? p + 2 : limit;
        slot = static_cast<size_t>(text - base);
        Unquote(text);
    }
}

void TextFile::SetLine(size_t i, const char* text) {
    const size_t at = buffer_.size();
    buffer_.insert(buffer_.end(), text, text + std::strlen(text) + 1);
    lines_[i] = at;
}

// TSpreadsheetResource::TSpreadsheetResource GOG 0x5bbe70 (RUS 0x5bc2d0).
void TextTable::Parse(const uint8_t* data, size_t size) {
    buffer_.assign(size + kPad, 0);
    if (size) std::memcpy(buffer_.data(), data, size);
    char* const base = buffer_.data();
    char* const limit = base + size + kPad - 1;
    rows_.assign(CountCr(base, size), {});
    char* p = base;
    for (auto& row : rows_) {
        size_t tabs = 0;
        for (char* q = p; q < limit && *q != '\r'; ++q) tabs += *q == '\t';
        row.assign(tabs + 1, 0);
        for (size_t& cell : row) {
            char* text;
            if (*p == '"') {
                text = ++p;
                p = ScanTo(p, limit, '\t', '\r');
                p[-1] = '\0';
            } else {
                text = p;
                p = ScanTo(p, limit, '\t', '\r');
            }
            *p = '\0';
            if (p < limit) ++p;
            cell = static_cast<size_t>(text - base);
            Unquote(text);
        }
        if (p < limit) ++p;  // '\n' after '\r'
    }
}

}  // namespace h3::res
