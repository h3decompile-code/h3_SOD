#include "h3/mod/mod_json.h"

#include <cerrno>
#include <cstdlib>

namespace h3::mod::json {

namespace {

// UTF-8 lead and continuation bytes, the \u escape's digits and the surrogate range.
constexpr unsigned char kAsciiEnd = 0x80;
constexpr unsigned char kContinuationMask = 0xC0;
constexpr unsigned char kContinuationBits = 0x80;
constexpr unsigned char kLead2Mask = 0xE0, kLead2Bits = 0xC0, kLead3Mask = 0xF0, kLead3Bits = 0xE0;
constexpr unsigned char kLead4Mask = 0xF8, kLead4Bits = 0xF0;
constexpr unsigned char kLowest2ByteLead = 0xC2;
constexpr int kHexDigits = 4;
constexpr int kHexBase = 16, kDecimalBase = 10;
constexpr unsigned kHighSurrogateFirst = 0xD800, kLowSurrogateFirst = 0xDC00, kSurrogateEnd = 0xE000;
constexpr unsigned kSurrogateShift = 10, kSupplementaryBase = 0x10000;
constexpr unsigned kOneByteEnd = 0x80, kTwoByteEnd = 0x800, kThreeByteEnd = 0x10000;
constexpr unsigned kSixBits = 0x3F, kShift6 = 6, kShift12 = 12, kShift18 = 18;
constexpr unsigned char kTwoByteLead = 0xC0, kThreeByteLead = 0xE0, kFourByteLead = 0xF0;
constexpr int kMaxDepth = 64;  // nesting guard: a hostile manifest cannot exhaust the stack
constexpr unsigned char kControlEnd = 0x20;
constexpr std::string_view kBom = "\xEF\xBB\xBF";
constexpr int kTwoContinuations = 2, kThreeContinuations = 3;

class Parser {
public:
    explicit Parser(std::string_view s) : s_(s) {}

    bool Document(Value& out, ParseError* error) {
        if (s_.substr(0, kBom.size()) == kBom) pos_ = kBom.size();
        SkipSpace();
        if (!ParseValue(out, 0)) return Fail(error);
        SkipSpace();
        if (pos_ != s_.size()) {
            Error("text after the end of the document");
            return Fail(error);
        }
        return true;
    }

private:
    bool Fail(ParseError* error) {
        if (error) *error = error_;
        return false;
    }
    void Error(std::string message) {
        if (error_.message.empty()) error_ = {line_, std::move(message)};
    }
    void SkipSpace() {
        while (pos_ < s_.size()) {
            const char c = s_[pos_];
            if (c == '\n') ++line_;
            if (c != ' ' && c != '\t' && c != '\r' && c != '\n') break;
            ++pos_;
        }
    }
    bool Eat(char c) {
        SkipSpace();
        if (pos_ < s_.size() && s_[pos_] == c) {
            ++pos_;
            return true;
        }
        return false;
    }
    bool Literal(std::string_view word) {
        if (s_.substr(pos_, word.size()) != word) return false;
        pos_ += word.size();
        return true;
    }

    bool ParseValue(Value& out, int depth) {
        if (depth > kMaxDepth) {
            Error("nesting too deep");
            return false;
        }
        SkipSpace();
        if (pos_ >= s_.size()) {
            Error("unexpected end of the document");
            return false;
        }
        const int line = line_;
        const char c = s_[pos_];
        if (c == '{') return ParseObject(out, depth);
        if (c == '[') return ParseArray(out, depth);
        if (c == '"') {
            std::string str;
            if (!ParseString(str)) return false;
            out = Value::MakeString(std::move(str), line);
            return true;
        }
        if (Literal("true")) {
            out = Value::MakeBool(true, line);
            return true;
        }
        if (Literal("false")) {
            out = Value::MakeBool(false, line);
            return true;
        }
        if (Literal("null")) {
            out = Value::MakeNull(line);
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) return ParseNumber(out);
        Error(std::string("unexpected character '") + c + "'");
        return false;
    }

    bool ParseObject(Value& out, int depth) {
        out = Value::MakeObject(line_);
        ++pos_;
        if (Eat('}')) return true;
        for (;;) {
            SkipSpace();
            if (pos_ >= s_.size() || s_[pos_] != '"') {
                Error("expected a member name in quotes");
                return false;
            }
            std::string key;
            if (!ParseString(key)) return false;
            if (!Eat(':')) {
                Error("expected ':' after the member name \"" + key + "\"");
                return false;
            }
            Value v;
            if (!ParseValue(v, depth + 1)) return false;
            out.Add(std::move(key), std::move(v));
            if (Eat(',')) continue;
            if (Eat('}')) return true;
            Error("expected ',' or '}' in an object");
            return false;
        }
    }

    bool ParseArray(Value& out, int depth) {
        out = Value::MakeArray(line_);
        ++pos_;
        if (Eat(']')) return true;
        for (;;) {
            Value v;
            if (!ParseValue(v, depth + 1)) return false;
            out.Push(std::move(v));
            if (Eat(',')) continue;
            if (Eat(']')) return true;
            Error("expected ',' or ']' in an array");
            return false;
        }
    }

    bool ParseNumber(Value& out) {
        const int line = line_;
        const size_t start = pos_;
        bool integral = true;
        if (s_[pos_] == '-') ++pos_;
        while (pos_ < s_.size()) {
            const char c = s_[pos_];
            if (c >= '0' && c <= '9') {
                ++pos_;
            } else if (c == '.' || c == 'e' || c == 'E' || c == '+' || c == '-') {
                integral = false;
                ++pos_;
            } else {
                break;
            }
        }
        const std::string text(s_.substr(start, pos_ - start));
        char* end = nullptr;
        errno = 0;
        if (integral) {
            const long long v = std::strtoll(text.c_str(), &end, kDecimalBase);
            if (end && *end == '\0' && errno == 0 && text != "-") {
                out = Value::MakeInt(v, line);
                return true;
            }
        }
        errno = 0;
        const double d = std::strtod(text.c_str(), &end);
        if (!end || *end != '\0' || text == "-") {
            Error("malformed number " + text);
            return false;
        }
        out = Value::MakeDouble(d, line);
        return true;
    }

    static void AppendUtf8(std::string& out, unsigned cp) {
        if (cp < kOneByteEnd) {
            out += static_cast<char>(cp);
        } else if (cp < kTwoByteEnd) {
            out += static_cast<char>(kTwoByteLead | (cp >> kShift6));
            out += static_cast<char>(kContinuationBits | (cp & kSixBits));
        } else if (cp < kThreeByteEnd) {
            out += static_cast<char>(kThreeByteLead | (cp >> kShift12));
            out += static_cast<char>(kContinuationBits | ((cp >> kShift6) & kSixBits));
            out += static_cast<char>(kContinuationBits | (cp & kSixBits));
        } else {
            out += static_cast<char>(kFourByteLead | (cp >> kShift18));
            out += static_cast<char>(kContinuationBits | ((cp >> kShift12) & kSixBits));
            out += static_cast<char>(kContinuationBits | ((cp >> kShift6) & kSixBits));
            out += static_cast<char>(kContinuationBits | (cp & kSixBits));
        }
    }

    bool Hex4(unsigned& cp) {
        if (pos_ + kHexDigits > s_.size()) return false;
        cp = 0;
        for (int i = 0; i < kHexDigits; ++i) {
            const char c = s_[pos_++];
            int d = -1;
            if (c >= '0' && c <= '9')
                d = c - '0';
            else if (c >= 'a' && c <= 'f')
                d = c - 'a' + kDecimalBase;
            else if (c >= 'A' && c <= 'F')
                d = c - 'A' + kDecimalBase;
            if (d < 0) return false;
            cp = cp * kHexBase + static_cast<unsigned>(d);
        }
        return true;
    }

    // One UTF-8 sequence copied as it is; false when it is malformed.
    bool CopyUtf8(std::string& out) {
        const unsigned char lead = static_cast<unsigned char>(s_[pos_]);
        int more = 0;
        if ((lead & kLead2Mask) == kLead2Bits && lead >= kLowest2ByteLead)
            more = 1;
        else if ((lead & kLead3Mask) == kLead3Bits)
            more = kTwoContinuations;
        else if ((lead & kLead4Mask) == kLead4Bits)
            more = kThreeContinuations;
        else
            return false;
        if (pos_ + static_cast<size_t>(more) >= s_.size()) return false;
        for (int i = 1; i <= more; ++i)
            if ((static_cast<unsigned char>(s_[pos_ + static_cast<size_t>(i)]) & kContinuationMask) !=
                kContinuationBits)
                return false;
        out.append(s_.substr(pos_, static_cast<size_t>(more) + 1));
        pos_ += static_cast<size_t>(more) + 1;
        return true;
    }

    bool ParseString(std::string& out) {
        ++pos_;  // the opening quote
        while (pos_ < s_.size()) {
            const char c = s_[pos_];
            if (c == '"') {
                ++pos_;
                return true;
            }
            if (static_cast<unsigned char>(c) < kControlEnd) {
                Error("a control character inside a string");
                return false;
            }
            if (c == '\\') {
                ++pos_;
                if (pos_ >= s_.size()) break;
                const char e = s_[pos_++];
                switch (e) {
                case '"':
                    out += '"';
                    break;
                case '\\':
                    out += '\\';
                    break;
                case '/':
                    out += '/';
                    break;
                case 'b':
                    out += '\b';
                    break;
                case 'f':
                    out += '\f';
                    break;
                case 'n':
                    out += '\n';
                    break;
                case 'r':
                    out += '\r';
                    break;
                case 't':
                    out += '\t';
                    break;
                case 'u': {
                    unsigned cp = 0;
                    if (!Hex4(cp)) {
                        Error("a malformed \\u escape");
                        return false;
                    }
                    if (cp >= kHighSurrogateFirst && cp < kLowSurrogateFirst) {
                        unsigned low = 0;
                        if (!Literal("\\u") || !Hex4(low) || low < kLowSurrogateFirst || low >= kSurrogateEnd) {
                            Error("an unpaired surrogate in a \\u escape");
                            return false;
                        }
                        cp = kSupplementaryBase + ((cp - kHighSurrogateFirst) << kSurrogateShift) +
                             (low - kLowSurrogateFirst);
                    } else if (cp >= kLowSurrogateFirst && cp < kSurrogateEnd) {
                        Error("an unpaired surrogate in a \\u escape");
                        return false;
                    }
                    AppendUtf8(out, cp);
                    break;
                }
                default:
                    Error(std::string("an unknown escape \\") + e);
                    return false;
                }
                continue;
            }
            if (static_cast<unsigned char>(c) >= kAsciiEnd) {
                if (!CopyUtf8(out)) {
                    Error("invalid UTF-8");
                    return false;
                }
                continue;
            }
            out += c;
            ++pos_;
        }
        Error("a string without its closing quote");
        return false;
    }

    std::string_view s_;
    size_t pos_ = 0;
    int line_ = 1;
    ParseError error_;
};

void DumpString(const std::string& s, std::string& out) {
    out += '"';
    for (const char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        if (c == '\n') {
            out += "\\n";
            continue;
        }
        out += c;
    }
    out += '"';
}

void DumpTo(const Value& v, std::string& out) {
    switch (v.type()) {
    case Value::Type::kNull:
        out += "null";
        break;
    case Value::Type::kBool:
        out += v.AsBool() ? "true" : "false";
        break;
    case Value::Type::kInt:
        out += std::to_string(v.AsInt());
        break;
    case Value::Type::kDouble:
        out += std::to_string(v.AsDouble());
        break;
    case Value::Type::kString:
        DumpString(v.AsString(), out);
        break;
    case Value::Type::kArray: {
        out += '[';
        bool first = true;
        for (const Value& e : v.Elements()) {
            if (!first) out += ',';
            first = false;
            DumpTo(e, out);
        }
        out += ']';
        break;
    }
    case Value::Type::kObject: {
        out += '{';
        bool first = true;
        for (const auto& [k, e] : v.Members()) {
            if (!first) out += ',';
            first = false;
            DumpString(k, out);
            out += ':';
            DumpTo(e, out);
        }
        out += '}';
        break;
    }
    }
}

}  // namespace

const Value* Value::Find(std::string_view key) const {
    for (const auto& [k, v] : members_)
        if (k == key) return &v;
    return nullptr;
}

Value Value::MakeNull(int l) {
    Value v;
    v.line = l;
    return v;
}
Value Value::MakeBool(bool b, int l) {
    Value v;
    v.type_ = Type::kBool;
    v.bool_ = b;
    v.line = l;
    return v;
}
Value Value::MakeInt(int64_t i, int l) {
    Value v;
    v.type_ = Type::kInt;
    v.int_ = i;
    v.line = l;
    return v;
}
Value Value::MakeDouble(double d, int l) {
    Value v;
    v.type_ = Type::kDouble;
    v.double_ = d;
    v.line = l;
    return v;
}
Value Value::MakeString(std::string s, int l) {
    Value v;
    v.type_ = Type::kString;
    v.string_ = std::move(s);
    v.line = l;
    return v;
}
Value Value::MakeArray(int l) {
    Value v;
    v.type_ = Type::kArray;
    v.line = l;
    return v;
}
Value Value::MakeObject(int l) {
    Value v;
    v.type_ = Type::kObject;
    v.line = l;
    return v;
}

std::string Value::Dump() const {
    std::string out;
    DumpTo(*this, out);
    return out;
}

bool Value::operator==(const Value& o) const {
    if (type_ != o.type_) return false;
    switch (type_) {
    case Type::kNull:
        return true;
    case Type::kBool:
        return bool_ == o.bool_;
    case Type::kInt:
        return int_ == o.int_;
    case Type::kDouble:
        return double_ == o.double_;
    case Type::kString:
        return string_ == o.string_;
    case Type::kArray:
        return elements_ == o.elements_;
    case Type::kObject:
        return members_ == o.members_;
    }
    return false;
}

bool Parse(std::string_view text, Value& out, ParseError* error) { return Parser(text).Document(out, error); }

}  // namespace h3::mod::json
