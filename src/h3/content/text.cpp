#include "h3/content/text.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

#include "h3/res/lod.h"

namespace h3::content {

namespace {

// --- Plural rules ---
constexpr long long kDecimal = 10;
constexpr long long kHundred = 100;
constexpr long long kFewFirst = 2, kFewLast = 4;            // 2-4, 22-24, ...
constexpr long long kTeenEleven = 11;                       // 11 (111, ...) is not "one"
constexpr long long kFewTeenFirst = 12, kFewTeenLast = 14;  // 12-14 are not "few"

bool SlavicPlural(std::string_view language) { return language == "ru" || language == "uk" || language == "be"; }

std::string Lower(std::string_view s) {
    std::string r(s);
    for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}

std::string_view Trim(std::string_view s) {
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front()))) s.remove_prefix(1);
    while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back()))) s.remove_suffix(1);
    return s;
}

// The index of the brace closing the one at `open`, or npos.
size_t MatchingBrace(std::string_view s, size_t open) {
    int depth = 0;
    for (size_t k = open; k < s.size(); ++k) {
        if (s[k] == '{')
            ++depth;
        else if (s[k] == '}' && --depth == 0)
            return k;
    }
    return std::string_view::npos;
}

const TextArg* FindArg(const std::vector<TextArg>& args, std::string_view name) {
    for (const TextArg& a : args)
        if (a.name == name) return &a;
    return nullptr;
}

bool NumberOf(const TextArg& a, long long& n) {
    if (a.isNumber) return n = a.number, true;
    if (a.value.empty()) return false;
    char* end = nullptr;
    const long long v = std::strtoll(a.value.c_str(), &end, kDecimal);
    if (!end || *end != '\0') return false;
    n = v;
    return true;
}

const char* FormName(PluralForm f) {
    switch (f) {
    case PluralForm::kOne:
        return "one";
    case PluralForm::kFew:
        return "few";
    case PluralForm::kMany:
        return "many";
    default:
        return "other";
    }
}

void FormatInto(std::string& out, std::string_view text, std::string_view language, const std::vector<TextArg>& args,
                const TextArg* hashArg);

// "{count, plural, one {...} other {...}}" (the part after the second comma is `branches`). false: not plural syntax.
bool FormatPlural(std::string& out, const TextArg& arg, std::string_view branches, std::string_view language,
                  const std::vector<TextArg>& args) {
    long long n = 0;
    if (!NumberOf(arg, n)) return false;
    std::map<std::string, std::string_view, std::less<>> found;
    size_t i = 0;
    while (i < branches.size()) {
        while (i < branches.size() && std::isspace(static_cast<unsigned char>(branches[i]))) ++i;
        if (i >= branches.size()) break;
        const size_t open = branches.find('{', i);
        if (open == std::string_view::npos) return false;
        const std::string selector(Trim(branches.substr(i, open - i)));
        const size_t close = MatchingBrace(branches, open);
        if (close == std::string_view::npos || selector.empty()) return false;
        found[selector] = branches.substr(open + 1, close - open - 1);
        i = close + 1;
    }
    const std::string exact = "=" + std::to_string(n);
    for (const std::string& key :
         {exact, std::string(FormName(PluralFormOf(language, n))), std::string("other"), std::string("many")}) {
        auto it = found.find(key);
        if (it == found.end()) continue;
        FormatInto(out, it->second, language, args, &arg);
        return true;
    }
    return false;
}

void FormatPlaceholder(std::string& out, std::string_view inner, std::string_view language,
                       const std::vector<TextArg>& args) {
    const size_t comma = inner.find(',');
    const TextArg* arg = FindArg(args, Trim(inner.substr(0, comma)));
    if (arg && comma == std::string_view::npos) {
        out += arg->value;
        return;
    }
    if (arg) {
        const std::string_view rest = inner.substr(comma + 1);
        const size_t comma2 = rest.find(',');
        if (comma2 != std::string_view::npos && Trim(rest.substr(0, comma2)) == "plural" &&
            FormatPlural(out, *arg, rest.substr(comma2 + 1), language, args))
            return;
    }
    out += '{';
    out += inner;
    out += '}';
}

void FormatInto(std::string& out, std::string_view text, std::string_view language, const std::vector<TextArg>& args,
                const TextArg* hashArg) {
    size_t i = 0;
    while (i < text.size()) {
        const char c = text[i];
        const bool doubled = i + 1 < text.size() && text[i + 1] == c;
        if ((c == '{' || c == '}') && doubled) {
            out += c;
            i += sizeof("{{") - 1;
        } else if (c == '{') {
            const size_t close = MatchingBrace(text, i);
            if (close == std::string_view::npos) {
                out.append(text.substr(i));
                return;
            }
            FormatPlaceholder(out, text.substr(i + 1, close - i - 1), language, args);
            i = close + 1;
        } else if (c == '#' && hashArg) {
            out += hashArg->value;
            ++i;
        } else {
            out += c;
            ++i;
        }
    }
}

// --- Flat JSON ---
constexpr unsigned kUtf8TwoByteLimit = 0x80, kUtf8ThreeByteLimit = 0x800, kUtf8FourByteLimit = 0x10000;
constexpr unsigned kHighSurrogateFirst = 0xd800, kLowSurrogateFirst = 0xdc00, kSurrogateEnd = 0xe000;
constexpr unsigned kSurrogateBits = 10, kSurrogateMask = 0x3ff;
constexpr unsigned kHexDigits = 4, kHexBase = 16, kHexLetterBase = 10;
constexpr unsigned kUtf8Cont = 0x80, kUtf8ContMask = 0x3f, kUtf8ContBits = 6;
constexpr unsigned kUtf8Lead2 = 0xc0, kUtf8Lead3 = 0xe0, kUtf8Lead4 = 0xf0;
constexpr unsigned kUtf8Lead2Mask = 0x1f, kUtf8Lead3Mask = 0x0f, kUtf8Lead4Mask = 0x07;
constexpr unsigned kUtf8ContTest = 0xc0, kUtf8Lead4Test = 0xf8;  // the bits that tell a byte's kind
constexpr unsigned kUtf8TwoShift = kUtf8ContBits + kUtf8ContBits, kUtf8ThreeShift = kUtf8TwoShift + kUtf8ContBits;
constexpr unsigned kMaxCodePoint = 0x10ffff;
constexpr std::string_view kBom = "\xEF\xBB\xBF";

void AppendUtf8(std::string& out, unsigned cp) {
    if (cp < kUtf8TwoByteLimit) {
        out += static_cast<char>(cp);
    } else if (cp < kUtf8ThreeByteLimit) {
        out += static_cast<char>(kUtf8Lead2 | (cp >> kUtf8ContBits));
        out += static_cast<char>(kUtf8Cont | (cp & kUtf8ContMask));
    } else if (cp < kUtf8FourByteLimit) {
        out += static_cast<char>(kUtf8Lead3 | (cp >> kUtf8TwoShift));
        out += static_cast<char>(kUtf8Cont | ((cp >> kUtf8ContBits) & kUtf8ContMask));
        out += static_cast<char>(kUtf8Cont | (cp & kUtf8ContMask));
    } else {
        out += static_cast<char>(kUtf8Lead4 | (cp >> kUtf8ThreeShift));
        out += static_cast<char>(kUtf8Cont | ((cp >> kUtf8TwoShift) & kUtf8ContMask));
        out += static_cast<char>(kUtf8Cont | ((cp >> kUtf8ContBits) & kUtf8ContMask));
        out += static_cast<char>(kUtf8Cont | (cp & kUtf8ContMask));
    }
}

class FlatJsonParser {
public:
    explicit FlatJsonParser(std::string_view s) : s_(s) {}

    bool Parse(std::map<std::string, std::string>& out, std::string& error) {
        if (s_.substr(0, kBom.size()) == kBom) pos_ = kBom.size();
        Skip();
        if (!Eat('{')) return Fail(error, "expected '{'");
        Skip();
        if (Eat('}')) return End(error);
        for (;;) {
            std::string key, value;
            Skip();
            if (!String(key, error)) return false;
            Skip();
            if (!Eat(':')) return Fail(error, "expected ':' after \"" + key + "\"");
            Skip();
            if (pos_ >= s_.size() || s_[pos_] != '"')
                return Fail(error, "the value of \"" + key + "\" is not a string");
            if (!String(value, error)) return false;
            out[key] = std::move(value);
            Skip();
            if (Eat(',')) continue;
            if (Eat('}')) return End(error);
            return Fail(error, "expected ',' or '}'");
        }
    }

private:
    bool End(std::string& error) {
        Skip();
        return pos_ == s_.size() ? true : Fail(error, "text after the object");
    }
    bool Fail(std::string& error, const std::string& what) {
        error = "offset " + std::to_string(pos_) + ": " + what;
        return false;
    }
    void Skip() {
        while (pos_ < s_.size() && std::isspace(static_cast<unsigned char>(s_[pos_]))) ++pos_;
    }
    bool Eat(char c) {
        if (pos_ < s_.size() && s_[pos_] == c) return ++pos_, true;
        return false;
    }
    bool Hex4(unsigned& v) {
        if (pos_ + kHexDigits > s_.size()) return false;
        v = 0;
        for (unsigned k = 0; k < kHexDigits; ++k) {
            const char c = s_[pos_++];
            unsigned d = 0;
            if (c >= '0' && c <= '9')
                d = unsigned(c - '0');
            else if (c >= 'a' && c <= 'f')
                d = unsigned(c - 'a') + kHexLetterBase;
            else if (c >= 'A' && c <= 'F')
                d = unsigned(c - 'A') + kHexLetterBase;
            else
                return false;
            v = v * kHexBase + d;
        }
        return true;
    }
    bool String(std::string& out, std::string& error) {
        if (!Eat('"')) return Fail(error, "expected a string");
        while (pos_ < s_.size()) {
            const char c = s_[pos_++];
            if (c == '"') return true;
            if (static_cast<unsigned char>(c) < ' ') return Fail(error, "a control character in a string");
            if (c != '\\') {
                out += c;
                continue;
            }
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
                if (!Hex4(cp)) return Fail(error, "a bad \\u escape");
                if (cp >= kHighSurrogateFirst && cp < kLowSurrogateFirst) {
                    unsigned low = 0;
                    if (!Eat('\\') || !Eat('u') || !Hex4(low) || low < kLowSurrogateFirst || low >= kSurrogateEnd)
                        return Fail(error, "a lone surrogate");
                    cp = kUtf8FourByteLimit + (((cp - kHighSurrogateFirst) << kSurrogateBits) |
                                               ((low - kLowSurrogateFirst) & kSurrogateMask));
                } else if (cp >= kLowSurrogateFirst && cp < kSurrogateEnd) {
                    return Fail(error, "a lone surrogate");
                }
                AppendUtf8(out, cp);
                break;
            }
            default:
                return Fail(error, "a bad escape");
            }
        }
        return Fail(error, "an unterminated string");
    }

    std::string_view s_;
    size_t pos_ = 0;
};

// --- Code pages ---
// The code points of bytes 0x80.. (0: no character there). Code page 1252's 0xa0..0xff are Latin-1 itself, code page
// 1251's 0xc0..0xff the Cyrillic А..я (U+0410..U+044F).
constexpr unsigned kHighFirstByte = 0x80;
constexpr uint16_t kCp1252High[] = {0x20ac, 0,      0x201a, 0x0192, 0x201e, 0x2026, 0x2020, 0x2021,
                                    0x02c6, 0x2030, 0x0160, 0x2039, 0x0152, 0,      0x017d, 0,
                                    0,      0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014,
                                    0x02dc, 0x2122, 0x0161, 0x203a, 0x0153, 0,      0x017e, 0x0178};
constexpr uint16_t kCp1251High[] = {
    0x0402, 0x0403, 0x201a, 0x0453, 0x201e, 0x2026, 0x2020, 0x2021, 0x20ac, 0x2030, 0x0409, 0x2039, 0x040a,
    0x040c, 0x040b, 0x040f, 0x0452, 0x2018, 0x2019, 0x201c, 0x201d, 0x2022, 0x2013, 0x2014, 0,      0x2122,
    0x0459, 0x203a, 0x045a, 0x045c, 0x045b, 0x045f, 0x00a0, 0x040e, 0x045e, 0x0408, 0x00a4, 0x0490, 0x00a6,
    0x00a7, 0x0401, 0x00a9, 0x0404, 0x00ab, 0x00ac, 0x00ad, 0x00ae, 0x0407, 0x00b0, 0x00b1, 0x0406, 0x0456,
    0x0491, 0x00b5, 0x00b6, 0x00b7, 0x0451, 0x2116, 0x0454, 0x00bb, 0x0458, 0x0405, 0x0455, 0x0457};
constexpr unsigned kCyrillicA = 0x0410, kCyrillicYaSmall = 0x044f;
constexpr unsigned kCp1251CyrillicFirstByte = kHighFirstByte + unsigned(std::size(kCp1251High));
constexpr unsigned kLatin1First = kHighFirstByte + unsigned(std::size(kCp1252High)), kLatin1Last = 0xff;
static_assert(kCp1251CyrillicFirstByte == 0xc0 && kLatin1First == 0xa0);
constexpr uint8_t kUnknownChar = '?';

// The byte of `cp` in a table of bytes 0x80..; false when the table does not have it.
template <size_t N>
bool Lookup(const uint16_t (&table)[N], unsigned cp, uint8_t& byte) {
    for (size_t k = 0; k < N; ++k)
        if (table[k] != 0 && table[k] == cp) return byte = static_cast<uint8_t>(kHighFirstByte + k), true;
    return false;
}

// The next code point of a UTF-8 text; an invalid sequence yields one U+FFFD per byte.
constexpr unsigned kReplacement = 0xfffd;
unsigned NextCodePoint(std::string_view s, size_t& i) {
    const unsigned b = static_cast<unsigned char>(s[i++]);
    if (b < kUtf8Cont) return b;
    int extra = 0;
    unsigned cp = 0;
    constexpr int kThreeByteExtra = 2, kFourByteExtra = 3;
    if ((b & kUtf8Lead3) == kUtf8Lead2)
        extra = 1, cp = b & kUtf8Lead2Mask;
    else if ((b & kUtf8Lead4) == kUtf8Lead3)
        extra = kThreeByteExtra, cp = b & kUtf8Lead3Mask;
    else if ((b & kUtf8Lead4Test) == kUtf8Lead4)
        extra = kFourByteExtra, cp = b & kUtf8Lead4Mask;
    else
        return kReplacement;
    size_t k = i;
    for (int e = 0; e < extra; ++e, ++k) {
        if (k >= s.size() || (static_cast<unsigned char>(s[k]) & kUtf8ContTest) != kUtf8Cont) return kReplacement;
        cp = (cp << kUtf8ContBits) | (static_cast<unsigned char>(s[k]) & kUtf8ContMask);
    }
    i = k;
    return cp > kMaxCodePoint ? kReplacement : cp;
}

// --- Game text classification ---
constexpr unsigned kYo = 0x0401, kYoSmall = 0x0451;  // Ё, ё
constexpr size_t kMinLetters = 32;                   // fewer letters than this: cannot tell
constexpr const char* kGameTextFile = "GENRLTXT.TXT";
constexpr const char* kTextLod = "H3bitmap.lod";

}  // namespace

PluralForm PluralFormOf(std::string_view language, long long n) {
    const long long a = n < 0 ? -n : n;
    if (!SlavicPlural(language)) return a == 1 ? PluralForm::kOne : PluralForm::kOther;
    const long long last = a % kDecimal, lastTwo = a % kHundred;
    if (last == 1 && lastTwo != kTeenEleven) return PluralForm::kOne;
    if (last >= kFewFirst && last <= kFewLast && (lastTwo < kFewTeenFirst || lastTwo > kFewTeenLast))
        return PluralForm::kFew;
    return PluralForm::kMany;
}

std::string FormatLocalized(std::string_view text, std::string_view language, const std::vector<TextArg>& args) {
    std::string out;
    out.reserve(text.size());
    FormatInto(out, text, language, args, nullptr);
    return out;
}

std::string FormatLocalized(std::string_view text, std::string_view language, std::initializer_list<TextArg> args) {
    return FormatLocalized(text, language, std::vector<TextArg>(args));
}

bool ParseFlatJson(std::string_view json, std::map<std::string, std::string>& out, std::string* error) {
    std::map<std::string, std::string> parsed;
    std::string e;
    if (!FlatJsonParser(json).Parse(parsed, e)) {
        if (error) *error = e;
        return false;
    }
    for (auto& kv : parsed) out[kv.first] = std::move(kv.second);
    return true;
}

// --- TextStore ---
void TextStore::SetDefaultLanguage(std::string_view owner, std::string language) {
    auto it = owners_.find(owner);
    if (it == owners_.end()) it = owners_.emplace(std::string(owner), Owner{}).first;
    it->second.defaultLanguage = std::move(language);
}

void TextStore::AddTexts(std::string_view owner, std::string_view language, std::map<std::string, std::string> texts) {
    auto it = owners_.find(owner);
    if (it == owners_.end()) it = owners_.emplace(std::string(owner), Owner{}).first;
    auto lang = it->second.byLanguage.find(language);
    if (lang == it->second.byLanguage.end())
        lang = it->second.byLanguage.emplace(std::string(language), std::map<std::string, std::string, std::less<>>{})
                   .first;
    for (auto& kv : texts) lang->second[kv.first] = std::move(kv.second);
}

bool TextStore::LoadFile(std::string_view owner, std::string_view language, const std::string& path,
                         std::string* error) {
    std::ifstream f(PathFromUtf8(path), std::ios::binary);
    if (!f) {
        if (error) *error = path + ": cannot be read";
        return false;
    }
    const std::string data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    std::map<std::string, std::string> texts;
    std::string e;
    if (!ParseFlatJson(data, texts, &e)) {
        if (error) *error = path + ": " + e;
        return false;
    }
    AddTexts(owner, language, std::move(texts));
    return true;
}

int TextStore::LoadFolder(std::string_view owner, const std::string& folder, std::vector<std::string>* errors) {
    std::error_code ec;
    const std::filesystem::path dir = PathFromUtf8(folder);
    if (!std::filesystem::is_directory(dir, ec)) return 0;
    int loaded = 0;
    for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) {
        if (!entry.is_regular_file(ec) || Lower(Utf8FromPath(entry.path().extension())) != ".json") continue;
        std::string e;
        if (LoadFile(owner, Lower(Utf8FromPath(entry.path().stem())), Utf8FromPath(entry.path()), &e))
            ++loaded;
        else if (errors)
            errors->push_back(e);
    }
    return loaded;
}

void TextStore::Clear() {
    owners_.clear();
    missing_.clear();
}

const std::string* TextStore::FindIn(const Owner& owner, std::string_view language, std::string_view key) const {
    auto lang = owner.byLanguage.find(language);
    if (lang == owner.byLanguage.end()) return nullptr;
    auto it = lang->second.find(key);
    return it == lang->second.end() ? nullptr : &it->second;
}

const std::string* TextStore::FindWithLanguage(std::string_view owner, std::string_view key,
                                               std::string* language) const {
    auto it = owners_.find(owner);
    if (it == owners_.end()) return nullptr;
    for (std::string_view lang :
         {std::string_view(language_), kEnglish, std::string_view(it->second.defaultLanguage)}) {
        if (const std::string* t = FindIn(it->second, lang, key)) {
            if (language) *language = lang;
            return t;
        }
    }
    return nullptr;
}

const std::string* TextStore::Find(std::string_view owner, std::string_view key) const {
    return FindWithLanguage(owner, key, nullptr);
}

std::string TextStore::Missing(std::string_view owner, std::string_view key) const {
    if (missing_.emplace(std::string(owner), std::string(key)).second && log_)
        log_("text missing: " + std::string(owner) + ":" + std::string(key) + " (language " + language_ + ")");
    return std::string(key);
}

std::string TextStore::Get(std::string_view owner, std::string_view key, const std::vector<TextArg>& args) const {
    std::string language;
    const std::string* t = FindWithLanguage(owner, key, &language);
    return t ? FormatLocalized(*t, language, args) : Missing(owner, key);
}

std::string TextStore::Get(std::string_view owner, std::string_view key, std::initializer_list<TextArg> args) const {
    return Get(owner, key, std::vector<TextArg>(args));
}

bool TextStore::HasOwner(std::string_view owner) const { return owners_.find(owner) != owners_.end(); }

std::vector<std::string> TextStore::Languages(std::string_view owner) const {
    std::vector<std::string> r;
    auto it = owners_.find(owner);
    if (it != owners_.end())
        for (const auto& kv : it->second.byLanguage) r.push_back(kv.first);
    return r;
}

TextStore& Texts() {
    static TextStore store;
    return store;
}

std::string CoreGameText(std::string_view key, std::initializer_list<TextArg> args) {
    return ToGameCodepage(CoreText(key, args), Texts().GameLanguage());
}

// --- The game's language ---
std::string ClassifyGameText(const uint8_t* data, size_t size) {
    size_t cyrillic = 0, latin = 0;
    for (size_t i = 0; i < size; ++i) {
        const unsigned b = data[i];
        const unsigned high = b >= kHighFirstByte && b < kCp1251CyrillicFirstByte ? kCp1251High[b - kHighFirstByte] : 0;
        if (b >= kCp1251CyrillicFirstByte || high == kYo || high == kYoSmall)
            ++cyrillic;
        else if (std::isalpha(static_cast<int>(b)) && b < kUtf8Cont)
            ++latin;
    }
    if (cyrillic + latin < kMinLetters) return "";
    return std::string(cyrillic >= latin ? kRussian : kEnglish);
}

std::string DetectGameLanguage(const std::string& dataDir) {
    res::LodArchive lod;
    if (!lod.Open(dataDir + "\\" + kTextLod) && !lod.Open(dataDir + "/" + kTextLod)) return "";
    const int index = lod.FindIndex(kGameTextFile);
    std::vector<uint8_t> bytes;
    if (index < 0 || !lod.Read(index, bytes)) return "";
    return ClassifyGameText(bytes.data(), bytes.size());
}

std::string ResolveLanguage(std::string_view setting, std::string_view detected) {
    const std::string s = Lower(Trim(setting));
    if (!s.empty() && s != "auto") return s;
    if (!detected.empty()) return std::string(detected);
    return std::string(kEnglish);
}

std::string ToGameCodepage(std::string_view utf8, std::string_view gameLanguage) {
    const bool cyrillic = gameLanguage == kRussian;
    std::string out;
    out.reserve(utf8.size());
    size_t i = 0;
    while (i < utf8.size()) {
        const unsigned cp = NextCodePoint(utf8, i);
        uint8_t byte = kUnknownChar;
        if (cp < kUtf8Cont) {
            byte = static_cast<uint8_t>(cp);
        } else if (cyrillic) {
            if (cp >= kCyrillicA && cp <= kCyrillicYaSmall)
                byte = static_cast<uint8_t>(kCp1251CyrillicFirstByte + (cp - kCyrillicA));
            else
                Lookup(kCp1251High, cp, byte);
        } else if (cp >= kLatin1First && cp <= kLatin1Last) {
            byte = static_cast<uint8_t>(cp);
        } else {
            Lookup(kCp1252High, cp, byte);
        }
        out += static_cast<char>(byte);
    }
    return out;
}

std::filesystem::path PathFromUtf8(std::string_view utf8) {
    return std::filesystem::path(std::u8string(utf8.begin(), utf8.end()));
}

std::string Utf8FromPath(const std::filesystem::path& path) {
    const std::u8string u = path.u8string();
    return std::string(u.begin(), u.end());
}

}  // namespace h3::content
