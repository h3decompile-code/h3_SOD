#include "app/control/json.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace app::control {

namespace {
// UTF-16's halves of a character beyond 16 bits.
constexpr uint32_t kHighHalf = 0xd800, kLowHalf = 0xdc00, kHalvesEnd = 0xe000, kBeyond16 = 0x10000;
constexpr int kHalfBits = 10;
const Json kNullValue;
const std::string kEmptyString;

class Parser {
public:
    explicit Parser(const std::string& t) : t_(t) {}

    bool Run(Json& out, std::string& error) {
        SkipSpace();
        if (!Value(out, 0)) {
            error = error_ + " at offset " + std::to_string(at_);
            return false;
        }
        SkipSpace();
        if (at_ != t_.size()) {
            error = "trailing text at offset " + std::to_string(at_);
            return false;
        }
        return true;
    }

private:
    static constexpr int kMaxDepth = 128;

    bool Fail(const char* what) {
        if (error_.empty()) error_ = what;
        return false;
    }
    void SkipSpace() {
        while (at_ < t_.size() && (t_[at_] == ' ' || t_[at_] == '\t' || t_[at_] == '\n' || t_[at_] == '\r')) ++at_;
    }
    bool Literal(const char* word) {
        size_t i = 0;
        for (; word[i]; ++i)
            if (at_ + i >= t_.size() || t_[at_ + i] != word[i]) return false;
        at_ += i;
        return true;
    }
    bool Value(Json& out, int depth) {
        if (depth > kMaxDepth) return Fail("nesting too deep");
        if (at_ >= t_.size()) return Fail("unexpected end");
        const char c = t_[at_];
        if (c == '{') return ObjectValue(out, depth);
        if (c == '[') return ArrayValue(out, depth);
        if (c == '"') {
            std::string s;
            if (!StringValue(s)) return false;
            out = Json(std::move(s));
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) return NumberValue(out);
        if (Literal("true")) return out = Json(true), true;
        if (Literal("false")) return out = Json(false), true;
        if (Literal("null")) return out = Json(), true;
        return Fail("unexpected character");
    }
    bool ObjectValue(Json& out, int depth) {
        ++at_;  // {
        out = Json::Object();
        SkipSpace();
        if (at_ < t_.size() && t_[at_] == '}') return ++at_, true;
        for (;;) {
            SkipSpace();
            if (at_ >= t_.size() || t_[at_] != '"') return Fail("expected a key");
            std::string key;
            if (!StringValue(key)) return false;
            SkipSpace();
            if (at_ >= t_.size() || t_[at_] != ':') return Fail("expected ':'");
            ++at_;
            SkipSpace();
            Json v;
            if (!Value(v, depth + 1)) return false;
            out[key] = std::move(v);  // a repeated key: the last one wins
            SkipSpace();
            if (at_ < t_.size() && t_[at_] == ',') {
                ++at_;
                continue;
            }
            if (at_ < t_.size() && t_[at_] == '}') return ++at_, true;
            return Fail("expected ',' or '}'");
        }
    }
    bool ArrayValue(Json& out, int depth) {
        ++at_;  // [
        out = Json::Array();
        SkipSpace();
        if (at_ < t_.size() && t_[at_] == ']') return ++at_, true;
        for (;;) {
            SkipSpace();
            Json v;
            if (!Value(v, depth + 1)) return false;
            out.Push(std::move(v));
            SkipSpace();
            if (at_ < t_.size() && t_[at_] == ',') {
                ++at_;
                continue;
            }
            if (at_ < t_.size() && t_[at_] == ']') return ++at_, true;
            return Fail("expected ',' or ']'");
        }
    }
    static void PutUtf8(std::string& s, uint32_t cp) {
        if (cp < 0x80) {
            s += char(cp);
        } else if (cp < 0x800) {
            s += char(0xc0 | (cp >> 6));
            s += char(0x80 | (cp & 0x3f));
        } else if (cp < kBeyond16) {
            s += char(0xe0 | (cp >> 12));
            s += char(0x80 | ((cp >> 6) & 0x3f));
            s += char(0x80 | (cp & 0x3f));
        } else {
            s += char(0xf0 | (cp >> 18));
            s += char(0x80 | ((cp >> 12) & 0x3f));
            s += char(0x80 | ((cp >> 6) & 0x3f));
            s += char(0x80 | (cp & 0x3f));
        }
    }
    bool Hex4(uint32_t& v) {
        if (at_ + 4 > t_.size()) return Fail("short \\u escape");
        v = 0;
        for (int i = 0; i < 4; ++i) {
            const char c = t_[at_++];
            v <<= 4;
            if (c >= '0' && c <= '9') v |= uint32_t(c - '0');
            else if (c >= 'a' && c <= 'f') v |= uint32_t(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') v |= uint32_t(c - 'A' + 10);
            else return Fail("bad \\u escape");
        }
        return true;
    }
    bool StringValue(std::string& s) {
        ++at_;  // "
        for (;;) {
            if (at_ >= t_.size()) return Fail("unterminated string");
            const char c = t_[at_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < 0x20) return Fail("control character in a string");
            if (c != '\\') {
                s += c;
                continue;
            }
            if (at_ >= t_.size()) return Fail("unterminated escape");
            const char e = t_[at_++];
            switch (e) {
            case '"': s += '"'; break;
            case '\\': s += '\\'; break;
            case '/': s += '/'; break;
            case 'b': s += '\b'; break;
            case 'f': s += '\f'; break;
            case 'n': s += '\n'; break;
            case 'r': s += '\r'; break;
            case 't': s += '\t'; break;
            case 'u': {
                uint32_t cp = 0;
                if (!Hex4(cp)) return false;
                if (cp >= kHighHalf && cp < kLowHalf) {  // a high surrogate: its low half must follow
                    uint32_t lo = 0;
                    if (at_ + 2 > t_.size() || t_[at_] != '\\' || t_[at_ + 1] != 'u') return Fail("lone surrogate");
                    at_ += 2;
                    if (!Hex4(lo)) return false;
                    if (lo < kLowHalf || lo >= kHalvesEnd) return Fail("bad surrogate pair");
                    cp = kBeyond16 + ((cp - kHighHalf) << kHalfBits) + (lo - kLowHalf);
                } else if (cp >= kLowHalf && cp < kHalvesEnd) {
                    return Fail("lone surrogate");
                }
                PutUtf8(s, cp);
                break;
            }
            default:
                return Fail("bad escape");
            }
        }
    }
    bool NumberValue(Json& out) {
        const size_t start = at_;
        bool integral = true;
        if (t_[at_] == '-') ++at_;
        if (at_ >= t_.size() || !(t_[at_] >= '0' && t_[at_] <= '9')) return Fail("bad number");
        if (t_[at_] == '0') {
            ++at_;
        } else {
            while (at_ < t_.size() && t_[at_] >= '0' && t_[at_] <= '9') ++at_;
        }
        if (at_ < t_.size() && t_[at_] == '.') {
            integral = false;
            ++at_;
            if (at_ >= t_.size() || !(t_[at_] >= '0' && t_[at_] <= '9')) return Fail("bad fraction");
            while (at_ < t_.size() && t_[at_] >= '0' && t_[at_] <= '9') ++at_;
        }
        if (at_ < t_.size() && (t_[at_] == 'e' || t_[at_] == 'E')) {
            integral = false;
            ++at_;
            if (at_ < t_.size() && (t_[at_] == '+' || t_[at_] == '-')) ++at_;
            if (at_ >= t_.size() || !(t_[at_] >= '0' && t_[at_] <= '9')) return Fail("bad exponent");
            while (at_ < t_.size() && t_[at_] >= '0' && t_[at_] <= '9') ++at_;
        }
        const std::string text = t_.substr(start, at_ - start);
        if (integral && text.size() <= 18) {  // fits in int64 for sure
            out = Json(static_cast<long long>(std::strtoll(text.c_str(), nullptr, 10)));
        } else {
            out = Json(std::strtod(text.c_str(), nullptr));
        }
        return true;
    }

    const std::string& t_;
    size_t at_ = 0;
    std::string error_;
};
}  // namespace

bool Json::IsInteger() const {
    if (type_ != Type::kNumber) return false;
    if (isInt_) return true;
    return std::isfinite(double_) && std::floor(double_) == double_ && std::fabs(double_) < 9.0e15;
}

double Json::AsDouble(double def) const {
    if (type_ != Type::kNumber) return def;
    return isInt_ ? double(int_) : double_;
}

int64_t Json::AsInt(int64_t def) const {
    if (type_ != Type::kNumber) return def;
    if (isInt_) return int_;
    return IsInteger() ? int64_t(double_) : def;
}

const std::string& Json::AsString() const { return type_ == Type::kString ? string_ : kEmptyString; }

Json& Json::Push(Json v) {
    if (type_ == Type::kNull) type_ = Type::kArray;
    array_.push_back(std::move(v));
    return array_.back();
}

size_t Json::Size() const {
    if (type_ == Type::kArray) return array_.size();
    if (type_ == Type::kObject) return object_.size();
    return 0;
}

const Json& Json::At(size_t i) const { return type_ == Type::kArray && i < array_.size() ? array_[i] : kNullValue; }

Json& Json::operator[](const std::string& key) {
    if (type_ == Type::kNull) type_ = Type::kObject;
    for (auto& m : object_)
        if (m.first == key) return m.second;
    object_.emplace_back(key, Json());
    return object_.back().second;
}

const Json* Json::Find(const std::string& key) const {
    if (type_ != Type::kObject) return nullptr;
    for (const auto& m : object_)
        if (m.first == key) return &m.second;
    return nullptr;
}

bool Json::operator==(const Json& o) const {
    if (type_ != o.type_) return false;
    switch (type_) {
    case Type::kNull: return true;
    case Type::kBool: return bool_ == o.bool_;
    case Type::kNumber:
        if (isInt_ && o.isInt_) return int_ == o.int_;
        return AsDouble() == o.AsDouble();
    case Type::kString: return string_ == o.string_;
    case Type::kArray: return array_ == o.array_;
    case Type::kObject:
        if (object_.size() != o.object_.size()) return false;
        for (const auto& m : object_) {  // member order does not matter
            const Json* v = o.Find(m.first);
            if (!v || !(*v == m.second)) return false;
        }
        return true;
    }
    return false;
}

std::string JsonQuote(const std::string& s) {
    std::string out;
    out.reserve(s.size() + 2);
    out += '"';
    for (const char ch : s) {
        const unsigned char c = static_cast<unsigned char>(ch);
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        default:
            if (c < 0x20) {
                char b[8];
                std::snprintf(b, sizeof b, "\\u%04x", unsigned(c));
                out += b;
            } else {
                out += ch;
            }
        }
    }
    out += '"';
    return out;
}

void Json::DumpTo(std::string& out) const {
    switch (type_) {
    case Type::kNull: out += "null"; break;
    case Type::kBool: out += bool_ ? "true" : "false"; break;
    case Type::kNumber:
        if (isInt_) {
            out += std::to_string(int_);
        } else if (!std::isfinite(double_)) {
            out += "null";
        } else {
            char b[40];
            std::snprintf(b, sizeof b, "%.17g", double_);
            out += b;
        }
        break;
    case Type::kString: out += JsonQuote(string_); break;
    case Type::kArray:
        out += '[';
        for (size_t i = 0; i < array_.size(); ++i) {
            if (i) out += ',';
            array_[i].DumpTo(out);
        }
        out += ']';
        break;
    case Type::kObject:
        out += '{';
        for (size_t i = 0; i < object_.size(); ++i) {
            if (i) out += ',';
            out += JsonQuote(object_[i].first);
            out += ':';
            object_[i].second.DumpTo(out);
        }
        out += '}';
        break;
    }
}

std::string Json::Dump() const {
    std::string out;
    DumpTo(out);
    return out;
}

std::optional<Json> Json::Parse(const std::string& text, std::string* error) {
    Json v;
    std::string e;
    if (!Parser(text).Run(v, e)) {
        if (error) *error = e;
        return std::nullopt;
    }
    return v;
}

}  // namespace app::control
