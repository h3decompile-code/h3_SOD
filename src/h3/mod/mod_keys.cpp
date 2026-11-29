#include "h3/mod/mod_keys.h"

#include <cctype>

namespace h3::mod {

namespace {

// UI message qualifiers (h3/ui/message.h).
constexpr int kQualShift = 3, kQualCtrl = 4, kQualAlt = 0x20;

// Scan codes and virtual keys of the bindable keys (set 1 scan codes; Windows VK_* values).
const std::vector<KeyName> kKeys = {
    {"A", 30, 'A'},         {"B", 48, 'B'},          {"C", 46, 'C'},       {"D", 32, 'D'},       {"E", 18, 'E'},
    {"F", 33, 'F'},         {"G", 34, 'G'},          {"H", 35, 'H'},       {"I", 23, 'I'},       {"J", 36, 'J'},
    {"K", 37, 'K'},         {"L", 38, 'L'},          {"M", 50, 'M'},       {"N", 49, 'N'},       {"O", 24, 'O'},
    {"P", 25, 'P'},         {"Q", 16, 'Q'},          {"R", 19, 'R'},       {"S", 31, 'S'},       {"T", 20, 'T'},
    {"U", 22, 'U'},         {"V", 47, 'V'},          {"W", 17, 'W'},       {"X", 45, 'X'},       {"Y", 21, 'Y'},
    {"Z", 44, 'Z'},         {"1", 2, '1'},           {"2", 3, '2'},        {"3", 4, '3'},        {"4", 5, '4'},
    {"5", 6, '5'},          {"6", 7, '6'},           {"7", 8, '7'},        {"8", 9, '8'},        {"9", 10, '9'},
    {"0", 11, '0'},         {"F1", 59, 0x70},        {"F2", 60, 0x71},     {"F3", 61, 0x72},     {"F4", 62, 0x73},
    {"F5", 63, 0x74},       {"F6", 64, 0x75},        {"F7", 65, 0x76},     {"F8", 66, 0x77},     {"F9", 67, 0x78},
    {"F10", 68, 0x79},      {"F11", 87, 0x7A},       {"F12", 88, 0x7B},    {"Up", 72, 0x26},     {"Down", 80, 0x28},
    {"Left", 75, 0x25},     {"Right", 77, 0x27},     {"Num8", 72, 0x68},   {"Num2", 80, 0x62},   {"Num4", 75, 0x64},
    {"Num6", 77, 0x66},     {"Num7", 71, 0x67},      {"Num9", 73, 0x69},   {"Num1", 79, 0x61},   {"Num3", 81, 0x63},
    {"Num5", 76, 0x65},     {"Num0", 82, 0x60},      {"Home", 71, 0x24},   {"PageUp", 73, 0x21}, {"End", 79, 0x23},
    {"PageDown", 81, 0x22}, {"Insert", 82, 0x2D},    {"Delete", 83, 0x2E}, {"Space", 57, 0x20},  {"Enter", 28, 0x0D},
    {"Tab", 15, 0x09},      {"Backspace", 14, 0x08}, {"Minus", 12, 0xBD},  {"Equals", 13, 0xBB}, {"Comma", 51, 0xBC},
    {"Period", 52, 0xBE},
};

// Modifier names in the order they are written.
struct ModifierName {
    const char* name;
    uint32_t bit;
};
const ModifierName kModifiers[] = {{"Ctrl", kChordCtrl}, {"Alt", kChordAlt}, {"Shift", kChordShift}};

// Scan codes of the modifier keys themselves and of Esc (the capture popup's cancel).
constexpr int kScanEsc = 1, kScanCtrl = 29, kScanLeftShift = 42, kScanRightShift = 54, kScanAlt = 56;

bool SameName(const std::string& a, const char* b) {
    size_t i = 0;
    for (; i < a.size() && b[i]; ++i)
        if (std::tolower(static_cast<unsigned char>(a[i])) != std::tolower(static_cast<unsigned char>(b[i])))
            return false;
    return i == a.size() && !b[i];
}

const KeyName* FindScan(int scan) {
    for (const KeyName& k : kKeys)
        if (k.scan == scan) return &k;
    return nullptr;
}

KeyChord Key(const char* name, uint32_t modifiers = 0) {
    KeyChord c;
    ParseChord(name, c);
    c.modifiers |= modifiers;
    return c;
}

}  // namespace

const std::vector<KeyName>& KeyNames() { return kKeys; }

bool ParseChord(const std::string& text, KeyChord& out) {
    out = KeyChord{};
    if (text.empty()) return true;
    size_t start = 0;
    for (;;) {
        const size_t plus = text.find('+', start);
        const std::string part = text.substr(start, plus == std::string::npos ? std::string::npos : plus - start);
        if (part.empty()) return false;
        if (plus == std::string::npos) {
            for (const KeyName& k : kKeys)
                if (SameName(part, k.name)) {
                    out.scan = k.scan;
                    return true;
                }
            return false;
        }
        bool found = false;
        for (const ModifierName& m : kModifiers)
            if (SameName(part, m.name)) {
                if (out.modifiers & m.bit) return false;
                out.modifiers |= m.bit;
                found = true;
            }
        if (!found) return false;
        start = plus + 1;
    }
}

std::string ChordText(const KeyChord& k) {
    if (!k.scan) return "";
    std::string s;
    for (const ModifierName& m : kModifiers)
        if (k.modifiers & m.bit) s += std::string(m.name) + "+";
    const KeyName* name = FindScan(k.scan);
    return name ? s + name->name : "";
}

bool ChordFromKey(int scan, int qualifier, KeyChord& out) {
    if (scan == kScanEsc || scan == kScanCtrl || scan == kScanLeftShift || scan == kScanRightShift || scan == kScanAlt)
        return false;
    if (!FindScan(scan)) return false;
    out.scan = scan;
    out.modifiers = 0;
    if (qualifier & kQualCtrl) out.modifiers |= kChordCtrl;
    if (qualifier & kQualAlt) out.modifiers |= kChordAlt;
    if (qualifier & kQualShift) out.modifiers |= kChordShift;
    return true;
}

uint32_t ChordVirtualKey(const KeyChord& k) {
    const KeyName* name = FindScan(k.scan);
    return name ? name->vk : 0;
}

const std::vector<GameHotKey>& GameHotKeys() {
    // The adventure screen's keys (Help.txt's adventure map entries).
    static const std::vector<GameHotKey> kHotKeys = {
        {Key("A"), "A"},   {Key("C"), "C"},  {Key("D"), "D"}, {Key("E"), "E"},         {Key("H"), "H"},
        {Key("K"), "K"},   {Key("L"), "L"},  {Key("M"), "M"}, {Key("N"), "N"},         {Key("O"), "O"},
        {Key("Q"), "Q"},   {Key("R"), "R"},  {Key("S"), "S"}, {Key("T"), "T"},         {Key("U"), "U"},
        {Key("V"), "V"},   {Key("W"), "W"},  {Key("Z"), "Z"}, {Key("Space"), "Space"}, {Key("Tab"), "Tab"},
        {Key("F1"), "F1"}, {Key("F4"), "F4"}};
    return kHotKeys;
}

}  // namespace h3::mod
