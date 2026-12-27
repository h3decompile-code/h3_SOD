// Block B6: HD's system widgets and fonts on the HD stand (re/notes/hd_mod.md "Block B6"), each option against HD's
// own handlers, on and off:
//   HdWidgets_Fonts - Fix.Font.HighlightedText, Fix.Font.NegativeShift and the pack H3.TextColor, in every
//     combination: font::DrawBoundedString over the game's fonts, 565 pixel for pixel;
//   HdWidgets_TextColorNames - the pack's names as it reads them from its file against ours;
//   HdWidgets_KeyLayout - UI.Ext.TextEditBox bit 1 (asciiConvert) in every loaded keyboard layout;
//   HdWidgets_TextEditBox - its bit 2 (textEntryWidget::main): keys, the mouse and the clipboard;
//   HdWidgets_WindowMessages - UI.ClipCursor's values and UI.MsgBox.DblClickSelect: HD's window procedure;
//   HdWidgets_MenuSystemOptions - UI.MainMenu.ShowSysMenu: the changed window and the order of the calls.
// Neither the real clipboard nor the real pointer is touched: the imports of HD_SOD.dll and of this program are
// replaced for the test (ImportPatch).
#define NOMINMAX
#include <windows.h>
// macros of windows.h over names of the port
#undef DialogBox
#undef SendMessage
#undef DrawText

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "app/hd_window.h"
#include "difftest/call_trap.h"
#include "difftest/hd_stand.h"
#include "difftest/screen_stand.h"
#include "difftest/ref_image.h"
#include "h3/mod/options.h"
#include "h3/res/font.h"
#include "h3/res/loader.h"
#include "h3/res/lod.h"
#include "h3/res/lodset.h"
#include "h3/res/text_color.h"
#include "h3/ui/input.h"
#include "h3/ui/menu/menu_system_options.h"
#include "h3/ui/normal_dialog.h"
#include "h3/ui/widgets.h"
#include "h3/ui/window.h"
#include "test.h"

namespace {

using calltrap::Call;
using calltrap::Conv;
using HdOptions = h3::mod::Options::Hd;

uint8_t* HdSod() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")); }
uint8_t* TextColorDll() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("H3.TextColor.dll")); }

template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(static_cast<uintptr_t>(a));
}
template <class T>
T& Mem(void* base, uint32_t offset) {
    return *reinterpret_cast<T*>(static_cast<uint8_t*>(base) + offset);
}
uint32_t U32(const void* p) { return uint32_t(uintptr_t(p)); }

// HD's variable by its name (HdCommon's store, HD_SOD.dll +0x4b30).
int32_t* HdVar(const char* name) {
    using Get = int32_t*(__thiscall*)(void*, const char*);
    return reinterpret_cast<Get>(HdSod() + 0x4b30)(Mem<void*>(HdSod(), 0x1167c4), name);
}

// Our options for a scope.
struct OurOptions {
    h3::mod::Options saved = h3::mod::Current();
    ~OurOptions() { h3::mod::Current() = saved; }
    HdOptions& operator*() { return h3::mod::Current().hd; }
};

std::string Text(const char* format, ...) {
    char b[2048];
    va_list args;
    va_start(args, format);
    std::vsnprintf(b, sizeof b, format, args);
    va_end(args);
    return b;
}

// Up to a few reports of a test.
struct Report {
    int bad = 0;
    void Fail(int line, const std::string& what) {
        if (bad++ < 6) test::Fail(__FILE__, line, what);
    }
};

// ---- Fonts ----

constexpr uint32_t kFontCtor = 0x4b4dd0, kFontDtor = 0x4b4e70, kDrawBounded = 0x4b51f0;
constexpr uint32_t kFontPalette = 0x1058, kFontObject = 0x1260;
const std::vector<uint32_t> kHighlightSites = {0x4b51f0, 0x4b50a8, 0x4b50b5, 0x4b4f00};
const std::vector<uint32_t> kShiftSites = {0x4b534a, 0x4b53e6};
const std::vector<uint32_t> kColourSites = {0x4b51fa, 0x4b54d4, 0x4b5196};  // and 0x4b4f74 (ColourPixelHook)

struct FontFile {
    std::string name;
    std::vector<uint8_t> bytes;
};
const std::vector<FontFile>& GameFonts() {
    static const std::vector<FontFile> fonts = [] {
        std::vector<FontFile> f;
        h3::res::LodArchive lod;
        if (lod.Open(test::OriginalDir() + "/Data/H3bitmap.lod"))
            for (int i = 0; i < int(lod.Entries().size()); ++i) {
                FontFile file;
                if (lod.Entries()[size_t(i)].type == 0x50 && lod.Read(i, file.bytes)) {
                    file.name = lod.Entries()[size_t(i)].name;
                    f.push_back(std::move(file));
                }
            }
        return f;
    }();
    return fonts;
}

// The image's font object; zeros before it (the signed index of the original reads there).
struct ImageFont {
    static constexpr size_t kBefore = 0x800;
    std::vector<uint8_t> block = std::vector<uint8_t>(kBefore + kFontObject + 0x40, 0);
    void* Object() { return block.data() + kBefore; }
    explicit ImageFont(const FontFile& f) {
        ref::CallThis<void*>(ref::Addr{kFontCtor, 0}, Object(), f.name.c_str(), static_cast<const void*>(f.bytes.data()),
                             int(f.bytes.size() - sizeof(h3::res::FontSpec)),
                             static_cast<const void*>(f.bytes.data() + sizeof(h3::res::FontSpec)));
    }
    ~ImageFont() { ref::CallThis<void>(ref::Addr{kFontDtor, 0}, Object()); }
};

// H3.TextColor.dll (preferred base 0x10000000). At the game's start its one-shot hook (0x601bcf -> +0x15f0) reads the
// names and installs the LoHook 0x4b4f74 on DrawCharacter's pixel; the stand never starts the game, so the test calls
// that handler with stand-ins for the patcher's objects (nothing is installed) and puts the hook there itself.
constexpr uint32_t kColourInit = 0x15f0, kColourPixel = 0x14d0;
constexpr uint32_t kColourPatcher = 0x16214, kColourMap = 0x16284, kColourMapFirst = 0x16280, kColourList = 0x16240, kColourMode = 0x15764;
int __stdcall StubWriteHook(void*, uint32_t, void*) { return 0; }
int __stdcall StubUndo(void*) { return 0; }

// The first call decides the colours' form: 565, or (`deep`) the 32-bit screen's.
bool LoadColourNames(bool deep = false) {
    static const bool loaded = [deep] {
        uint8_t* dll = TextColorDll();
        if (!dll) return false;
        void* vtable[16] = {};
        vtable[0x18 / 4] = reinterpret_cast<void*>(&StubWriteHook);
        void* patcher[1] = {vtable};
        void* hookTable[16] = {};
        hookTable[0x1c / 4] = reinterpret_cast<void*>(&StubUndo);
        void* hook[1] = {hookTable};
        void* saved = Mem<void*>(dll, kColourPatcher);
        Mem<void*>(dll, kColourPatcher) = patcher;
        uint32_t context[9] = {};
        context[2] = 0x7e0;  // edx: the green mask of a 565 screen
        constexpr uint32_t kPixelBytes = 0x5fa22b;  // HD.True32: 4 bytes a pixel
        hd::OriginalWith only(deep ? std::vector<uint32_t>{kPixelBytes} : std::vector<uint32_t>{});
        using Handler = int(__stdcall*)(void*, void*);
        reinterpret_cast<Handler>(dll + kColourInit)(hook, context);
        Mem<void*>(dll, kColourPatcher) = saved;
        // The DLL's destructors would free what it allocated with the image's CRT, which is gone by then (the process
        // hung at its end): both containers are left to the process.
        std::atexit([] {
            uint8_t* d = TextColorDll();
            Mem<void*>(d, kColourMapFirst) = Mem<void*>(d, kColourMap);
            Mem<void*>(d, kColourList) = nullptr;
        });
        return true;
    }();
    return loaded;
}

uint32_t g_colourPixelHandler = 0;
// The LoHook of `mov ax, [ecx + eax * 2 + 0x1058]` at 0x4b4f74 (8 bytes): the registers as patcher_x86 passes them.
__declspec(naked) void ColourPixelThunk() {
    __asm {
        push 0
        push edi
        push esi
        push ebp
        push esp
        push ebx
        push edx
        push ecx
        push eax
        mov eax, esp
        push eax
        push 0
        call g_colourPixelHandler
        test eax, eax
        pop eax
        pop ecx
        pop edx
        pop ebx
        lea esp, [esp + 4]
        pop ebp
        pop esi
        pop edi
        lea esp, [esp + 4]
        jz done
        mov ax, word ptr [ecx + eax * 2 + 0x1058]
    done:
        push 0x4b4f7c
        ret
    }
}

std::string RandomText(std::mt19937& rng, bool tags) {
    static const char* const kWords[] = {"a", "the", "jump", "fox", "Vw", "J.", "AWAY", "test", "\xcf\xf0\xe8\xe2\xe5\xf2"};
    static const char* const kTags[] = {"{~Red}",  "{~r}",      "{~h3cyan}",  "{~#12F0a7}", "{~#}",    "{~#0x80}",
                                        "{~#-1}", "{~Nothing}", "{~}",        "{~Gold",     "{~white}{", "{~b}}",
                                        "{~g}{~y}", "{~LightGoldenRodYellow}", "{~aVeryLongNameThatPassesThirtyOne}"};
    std::string s;
    for (int n = int(rng() % 24); n > 0; --n) switch (rng() % 9) {
        case 0: s += '\n'; break;
        case 1: s += '{'; break;
        case 2: s += '}'; break;
        case 3: s += char(0xc0 + rng() % 64); break;
        case 4:
            if (tags) s += kTags[rng() % std::size(kTags)];
            break;
        case 5: s += char(33 + rng() % 220); break;
        default:
            s += kWords[rng() % std::size(kWords)];
            s += ' ';
            break;
        }
    return s;
}

}  // namespace

// H3.TextColor's names read and its hooks of the 16-bit fonts, for the other tests (hd_diff_sodsp_options.cpp).
namespace hd {
bool LoadTextColours() {
    // (Whole pictures: the stage has started H3.TextColor; a second start would take its hook 0x4b4f74 away.)
    if (scrstand::Screens::pictures) return TextColorDll() != nullptr;
    return LoadColourNames();
}
const std::vector<uint32_t>& TextColourSites() { return kColourSites; }
std::shared_ptr<void> HookTextColourPixel() {
    g_colourPixelHandler = U32(TextColorDll() + kColourPixel);
    std::vector<uint8_t> jump = uistand::Jump(0x4b4f74, reinterpret_cast<void*>(&ColourPixelThunk));
    jump.resize(8, 0x90);
    return std::make_shared<uistand::BytePatch>(0x4b4f74, jump);
}
}  // namespace hd

TEST(HdWidgets_Fonts) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    if (GameFonts().empty()) SKIP("no fonts");
    if (!LoadColourNames()) SKIP("H3.TextColor.dll not loaded");
    g_colourPixelHandler = U32(TextColorDll() + kColourPixel);
    constexpr int kW = 360, kH = 200, kMargin = 120, kStride = kW + 2 * kMargin;
    Report report;
    OurOptions ours;
    int draws = 0, drawn = 0, changed = 0, notReproduced = 0, hangs = 0;
    std::mt19937 rng(0xb6);
    for (int combination = 0; combination < 8; ++combination) {
        const bool highlight = combination & 1, shift = combination & 2, colours = combination & 4;
        (*ours).fixFontHighlight = highlight;
        (*ours).fixFontNegativeShift = shift;
        (*ours).textColors = colours;
        std::vector<uint32_t> keep;
        if (highlight) keep.insert(keep.end(), kHighlightSites.begin(), kHighlightSites.end());
        if (shift) keep.insert(keep.end(), kShiftSites.begin(), kShiftSites.end());
        if (colours) keep.insert(keep.end(), kColourSites.begin(), kColourSites.end());
        hd::OriginalWith only(keep);
        if (only.Found() != int(keep.size())) report.Fail(__LINE__, "injections missing");
        std::unique_ptr<uistand::BytePatch> pixelHook;
        if (colours) {
            std::vector<uint8_t> jump = uistand::Jump(0x4b4f74, reinterpret_cast<void*>(&ColourPixelThunk));
            jump.resize(8, 0x90);
            pixelHook = std::make_unique<uistand::BytePatch>(0x4b4f74, jump);
        }
        for (const FontFile& file : GameFonts()) {
            std::unique_ptr<h3::res::Font> mine =
                h3::res::Font::Parse(file.name.c_str(), file.bytes.data(), file.bytes.size());
            if (!mine) continue;
            mine->SetSignedIndex(true);
            for (int i = 0; i < 256; ++i) mine->palette[size_t(i)] = uint16_t(0x4000 | i);
            ImageFont image(file);
            std::memcpy(static_cast<uint8_t*>(image.Object()) + kFontPalette, mine->palette.data(), 0x200);
            for (int t = 0; t < 60; ++t) {
                const std::string text = RandomText(rng, combination >= 4 || t % 3 == 0);
                std::vector<char> buffer(text.size() + 16, 0);
                std::memcpy(buffer.data() + 1, text.data(), text.size());
                const char* s = buffer.data() + 1;
                std::vector<uint16_t> a(size_t(kStride) * (kH + 2 * kMargin), 0xffff), b = a;
                const int x = int(rng() % 120), y = int(rng() % 60), w = 20 + int(rng() % (kW - x - 20));
                const int h = 10 + int(rng() % (kH - y - 10));
                const int colour = rng() % 5 == 0 ? int(0x100 | (rng() % 200)) : int(rng() % 40);
                const uint32_t align = rng() % 16;
                const int cursor = rng() % 2 ? -1 : int(rng() % 12);
                alignas(4) uint8_t bitmap[0x38] = {};
                Mem<int32_t>(bitmap, 0x2c) = kStride * 2;
                Mem<uint16_t*>(bitmap, 0x30) = a.data() + kMargin * kStride + kMargin;
                const h3::res::TextSurface surface{reinterpret_cast<uint8_t*>(b.data() + kMargin * kStride + kMargin),
                                                   kStride * 2};
                // The pack's list and position run on from string to string: ours starts each pair where it stands.
                const h3::res::TextColours before = h3::res::HdTextColours();
                bool hung = false, outside = false;
                mine->DrawBoundedString(s, surface, x, y, w, h, colour, align, cursor, &hung, &outside);
                if (hung || outside) {
                    ++(hung ? hangs : notReproduced);
                    h3::res::HdTextColours() = before;
                    continue;
                }
                ref::CallThis<void>(ref::Addr{kDrawBounded, 0}, image.Object(), s, static_cast<void*>(bitmap), x, y, w, h,
                                    colour, align, cursor);
                ++draws;
                const std::vector<uint16_t> empty(a.size(), 0xffff);
                if (a != empty) ++drawn;
                if (a != b) report.Fail(__LINE__, Text("options %d, %s, align %u, cursor %d, width %d: '%s'", combination,
                                                       file.name.c_str(), align, cursor, w, text.c_str()));
                if (combination) {  // how often the options change the original's picture
                    const HdOptions with = *ours;
                    (*ours).fixFontHighlight = (*ours).fixFontNegativeShift = (*ours).textColors = false;
                    std::vector<uint16_t> plain = empty;
                    const h3::res::TextSurface to{reinterpret_cast<uint8_t*>(plain.data() + kMargin * kStride + kMargin),
                                                  kStride * 2};
                    const h3::res::TextColours after = h3::res::HdTextColours();
                    mine->DrawBoundedString(s, to, x, y, w, h, colour, align, cursor);
                    h3::res::HdTextColours() = after;
                    *ours = with;
                    changed += plain != b;
                }
            }
        }
    }
    std::printf("HdWidgets_Fonts: %d strings compared (%d drew something, the options changed %d), %d hangs, %d reads "
                "before the font left out\n",
                draws, drawn, changed, hangs, notReproduced);
    CHECK_EQ(report.bad, 0);
    CHECK(changed > 100);
}

namespace {
// H3.TextColor's hook inside HD's 32-bit character drawing (HD_TC2.dll +0x4939, right after the character's colour is
// taken from the palette into ebp): the tag's colour in its place (its handler +0x1530).
constexpr uint32_t kDeepColour = 0x1530, kDeepColourSite = 0x4939;
uint32_t g_deepColourHandler = 0, g_deepColourBack = 0, g_deepColourValue = 0;
__declspec(naked) void DeepColourThunk() {
    __asm {
        push 0
        push edi
        push esi
        push ebp
        push esp
        push ebx
        push edx
        push ecx
        push eax
        mov eax, esp
        push eax
        push 0
        call g_deepColourHandler
        pop eax
        pop ecx
        pop edx
        pop ebx
        lea esp, [esp + 4]
        pop ebp
        pop esi
        pop edi
        lea esp, [esp + 4]
        mov eax, g_deepColourValue  // the instruction the hook stands on
        mov eax, [eax]
        jmp g_deepColourBack
    }
}
}  // namespace

// The colour tags on a 32-bit surface: HD.True32's drawing with H3.TextColor's hooks against ours (stand game_tc32).
TEST(HdTrue32_ColourTags) {
    uint8_t* deepDll = reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_TC2.dll"));
    if (!deepDll) SKIP("HD.True32 is not installed on this stand");
    if (!LoadColourNames(true)) SKIP("H3.TextColor.dll not loaded");
    if (GameFonts().empty()) SKIP("no fonts");
    constexpr int kMode32 = 2;
    if (Mem<int32_t>(TextColorDll(), kColourMode) != kMode32) SKIP("the names are loaded for 16 bits by a test before this one");
    uint8_t* const site = deepDll + kDeepColourSite;
    CHECK_EQ(int(site[0]), 0xa1);  // mov eax, [address]
    std::memcpy(&g_deepColourValue, site + 1, 4);
    g_deepColourHandler = U32(TextColorDll() + kDeepColour), g_deepColourBack = U32(site + 5);
    std::vector<uint32_t> keep = hd::True32Injections();
    keep.insert(keep.end(), kColourSites.begin(), kColourSites.end());
    hd::OriginalWith only(keep);
    DWORD protection = 0;
    VirtualProtect(site, 16, PAGE_EXECUTE_READWRITE, &protection);
    const uistand::BytePatch hook(U32(site), uistand::Jump(U32(site), reinterpret_cast<void*>(&DeepColourThunk)));
    OurOptions ours;
    (*ours).textColors = true, (*ours).fixFontHighlight = (*ours).fixFontNegativeShift = false;
    constexpr int kW = 360, kH = 200, kMargin = 120, kStride = kW + 2 * kMargin;
    constexpr uint32_t kColourBits = 0xffffff, kWidePalette = 0x1254;
    Report report;
    int draws = 0, drawn = 0, tagged = 0, left = 0;
    std::mt19937 rng(0x4939);
    for (const FontFile& file : GameFonts()) {
        std::unique_ptr<h3::res::Font> mine = h3::res::Font::Parse(file.name.c_str(), file.bytes.data(), file.bytes.size());
        if (!mine) continue;
        mine->SetSignedIndex(true);
        ImageFont image(file);
        for (uint32_t& p : mine->palette.deep) p = 0xff000000u | (uint32_t(rng()) & kColourBits);
        uint8_t* object = static_cast<uint8_t*>(image.Object());
        std::memcpy(Mem<void*>(object, kWidePalette), mine->palette.deep.data(), 0x400);
        for (int t = 0; t < 60; ++t) {
            const std::string text = RandomText(rng, true);
            std::vector<char> buffer(text.size() + 16, 0);
            std::memcpy(buffer.data() + 1, text.data(), text.size());
            const char* s = buffer.data() + 1;
            std::vector<uint32_t> a(size_t(kStride) * (kH + 2 * kMargin));
            for (uint32_t& p : a) p = 0xff000000u | (uint32_t(rng()) & kColourBits);
            std::vector<uint32_t> b = a;
            const std::vector<uint32_t> before = a;
            const int x = int(rng() % 120), y = int(rng() % 60), w = 20 + int(rng() % (kW - x - 20)), h = 10 + int(rng() % (kH - y - 10));
            const int colour = int(rng() % 40);
            const uint32_t align = rng() % 16;
            alignas(4) uint8_t bitmap[0x38] = {};
            constexpr int kRows = kH + kMargin;  // the glyphs' shadows and outlines stop at the surface's end
            Mem<int32_t>(bitmap, 0x28) = kRows, Mem<int32_t>(bitmap, 0x2c) = kStride * 4;
            Mem<uint32_t*>(bitmap, 0x30) = a.data() + kMargin * kStride + kMargin;
            const auto surfaceOf = [&](std::vector<uint32_t>& p) {
                uint8_t* const at = reinterpret_cast<uint8_t*>(p.data() + kMargin * kStride + kMargin);
                return h3::res::TextSurface{at, kStride * 4, true, at + kRows * kStride * 4};
            };
            const h3::res::TextSurface surface = surfaceOf(b);
            const h3::res::TextColours colours = h3::res::HdTextColours();
            bool hung = false, outside = false;
            mine->DrawBoundedString(s, surface, x, y, w, h, colour, align, -1, &hung, &outside);
            if (hung || outside) {
                ++left;
                h3::res::HdTextColours() = colours;
                continue;
            }
            ref::CallThis<void>(ref::Addr{kDrawBounded, 0}, image.Object(), s, static_cast<void*>(bitmap), x, y, w, h, colour, align, -1);
            ++draws, drawn += a != before;
            int differ = 0;
            for (size_t i = 0; i < a.size(); ++i) differ += ((a[i] ^ b[i]) & kColourBits) != 0;
            if (differ)
                report.Fail(__LINE__, Text("%s, align %u, width %d, %d pixels: '%s'", file.name.c_str(), align, w, differ, text.c_str()));
            // Whether a tag changed the picture.
            (*ours).textColors = false;
            std::vector<uint32_t> plain = before;
            const h3::res::TextSurface to = surfaceOf(plain);
            const h3::res::TextColours after = h3::res::HdTextColours();
            mine->DrawBoundedString(s, to, x, y, w, h, colour, align, -1);
            h3::res::HdTextColours() = after;
            (*ours).textColors = true;
            tagged += plain != b;
        }
    }
    std::printf("HdTrue32_ColourTags: %d strings (%d drew something, the tags changed %d), %d left out, %d differ\n", draws, drawn,
                tagged, left, report.bad);
    CHECK_EQ(report.bad, 0);
    CHECK(tagged > 50);
}

TEST(HdWidgets_TextColorNames) {
    if (!LoadColourNames()) SKIP("H3.TextColor.dll not loaded");
    // The names' tree (a sentinel at +0x16284: [node] is the left child, +8 the right, +0xc the name, +0x2c the colour).
    uint8_t* sentinel = Mem<uint8_t*>(TextColorDll(), kColourMap);
    std::map<std::string, int32_t> image;
    std::function<void(uint8_t*)> walk = [&](uint8_t* node) {
        if (!node || image.size() > 1000) return;
        walk(Mem<uint8_t*>(node, 0));
        image[reinterpret_cast<const char*>(node + 0xc)] = Mem<int32_t>(node, 0x2c);
        walk(Mem<uint8_t*>(node, 8));
    };
    if (sentinel) walk(Mem<uint8_t*>(sentinel, 0));
    std::map<std::string, int32_t> ours;
    constexpr int kMode32 = 2;  // the pack's format: 0 555, 1 565, 2 the 32-bit screen (the stand copy game_tc32)
    const int mode = Mem<int32_t>(TextColorDll(), kColourMode);
    for (int i = 0; i < h3::res::kNamedTextColourCount; ++i) {
        const int32_t rgb = int32_t(h3::res::kNamedTextColours[i].rgb);
        ours[h3::res::kNamedTextColours[i].name] = mode == kMode32 ? h3::res::TextColourTo32(rgb) : h3::res::TextColourTo565(rgb);
    }
    std::printf("HdWidgets_TextColorNames: the pack %d names, ours %d, mode %d\n", int(image.size()), int(ours.size()), mode);
    CHECK(image.size() > 100);
    CHECK(image == ours);
}

// ---- The imports of a module replaced for a scope ----

namespace {
class ImportPatch {
public:
    ImportPatch(HMODULE module, const char* function, void* replacement) {
        uint8_t* base = reinterpret_cast<uint8_t*>(module);
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
        const auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        for (auto* d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); d->Name; ++d) {
            const auto* names = reinterpret_cast<const IMAGE_THUNK_DATA32*>(base + d->OriginalFirstThunk);
            auto* slots = reinterpret_cast<uint32_t*>(base + d->FirstThunk);
            if (!d->OriginalFirstThunk) continue;
            for (int i = 0; names[i].u1.AddressOfData; ++i) {
                if (names[i].u1.Ordinal & IMAGE_ORDINAL_FLAG32) continue;
                const auto* by = reinterpret_cast<const IMAGE_IMPORT_BY_NAME*>(base + names[i].u1.AddressOfData);
                if (std::strcmp(reinterpret_cast<const char*>(by->Name), function) != 0) continue;
                slot_ = slots + i;
                saved_ = *slot_;
                Write(U32(replacement));
                return;
            }
        }
    }
    ~ImportPatch() {
        if (slot_) Write(saved_);
    }
    ImportPatch(const ImportPatch&) = delete;
    ImportPatch& operator=(const ImportPatch&) = delete;
    bool Found() const { return slot_ != nullptr; }

private:
    void Write(uint32_t value) {
        DWORD old = 0;
        VirtualProtect(slot_, 4, PAGE_READWRITE, &old);
        *slot_ = value;
        VirtualProtect(slot_, 4, old, &old);
    }
    uint32_t* slot_ = nullptr;
    uint32_t saved_ = 0;
};
// The same replacement in HD_SOD.dll and in this program.
struct BothImports {
    ImportPatch hd, ours;
    BothImports(const char* function, void* replacement)
        : hd(GetModuleHandleA("HD_SOD.dll"), function, replacement), ours(GetModuleHandleA(nullptr), function, replacement) {}
    bool Found() const { return hd.Found() && ours.Found(); }
};

// A hook object of patcher_x86 with a default function of ours (HD's handlers call hook->vtable[0x2c](hook)).
void* g_defaultFunction = nullptr;
void* __stdcall GetDefault(void*) { return g_defaultFunction; }
struct FakeHook {
    void* vtable[16] = {};
    void* object[4] = {vtable};
    explicit FakeHook(void* original) {
        g_defaultFunction = original;
        vtable[0x2c / 4] = reinterpret_cast<void*>(&GetDefault);
    }
};

// The image's inputManager for HD's posts: status +0x34, the ring +0x38 (32 bytes each), head +0x838, tail +0x83c, the
// scan code table +0x848.
constexpr uint32_t kInputManager = 0x699530;
struct ImageInput {
    std::vector<uint8_t> object = std::vector<uint8_t>(0x960, 0);
    uint32_t saved = At<uint32_t>(kInputManager);
    ImageInput() {
        Mem<int32_t>(object.data(), 0x34) = 1;
        At<uint32_t>(kInputManager) = U32(object.data());
    }
    ~ImageInput() { At<uint32_t>(kInputManager) = saved; }
    std::string Posts() {
        std::string s;
        for (int i = 0; i < Mem<int32_t>(object.data(), 0x83c); ++i) {
            const int32_t* m = &Mem<int32_t>(object.data(), 0x38 + 32u * unsigned(i));
            s += Text("[%x %x %x q%x %d,%d]", m[0], m[1], m[2], m[3], m[4], m[5]);
        }
        return s;
    }
};
std::string Posts(const h3::ui::InputManager& input) {
    std::string s;
    for (int i = 0; i < input.tail; ++i) {
        const h3::ui::Message& m = input.buffer[i];
        s += Text("[%x %x %x q%x %d,%d]", m.id, m.codeX, m.codeY, m.qualifier, m.mouseX, m.mouseY);
    }
    return s;
}

// The game's resources for the port's widgets.
struct Resources {
    h3::res::LodSet lods;
    h3::res::ResourceCache cache;
    h3::res::ResourceContext context;
    Resources() {
        lods.Open(test::OriginalDir() + "/Data");
        context.cache = &cache;
        context.lods = &lods;
        context.mode = 3;
    }
};
struct NullUiHost : h3::ui::UiHost {
    uint32_t Time() override { return 0; }
};
struct LayoutHost : NullUiHost {
    int LayoutCharacter(int key, bool shift) override { return app::LayoutCharacter(key, shift); }
};
}  // namespace

TEST(HdWidgets_KeyLayout) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    constexpr uint32_t kAsciiConvertRva = 0x38e20;  // HiHook 0x4ec7c0's handler (hook, inputManager, message)
    LayoutHost host;
    h3::ui::InputManager input(host);
    input.Open(1);
    std::vector<uint8_t> image(0x960, 0);
    std::memcpy(image.data() + 0x848, input.scanCodeTable, sizeof input.scanCodeTable);
    HKL layouts[32] = {};
    const int count = GetKeyboardLayoutList(32, layouts);  // only the ones already loaded; this thread's is put back
    const HKL savedLayout = GetKeyboardLayout(0);
    BYTE savedKeys[256] = {};
    GetKeyboardState(savedKeys);
    OurOptions ours;
    Report report;
    int compared = 0, differFromOriginal = 0;
    using Handler = void(__stdcall*)(void*, void*, void*);
    for (int k = 0; k < count; ++k) {
        ActivateKeyboardLayout(layouts[k], 0);
        for (int caps = 0; caps <= 1; ++caps) {
            BYTE keys[256] = {};
            keys[VK_CAPITAL] = BYTE(caps);
            SetKeyboardState(keys);
            for (int code = 0; code < 0x80; ++code)
                for (int qualifier : {0, 1, 2, 4, 5, 0x20}) {
                    int32_t message[8] = {1, code, 0, qualifier, 0, 0, 0, 0};
                    reinterpret_cast<Handler>(HdSod() + kAsciiConvertRva)(nullptr, image.data(), message);
                    h3::ui::Message mine;
                    mine.id = h3::ui::kMsgKeyDown;
                    mine.codeX = code;
                    mine.qualifier = qualifier;
                    h3::ui::Message plain = mine;
                    (*ours).textEditBox = true;
                    input.AsciiConvert(mine);
                    (*ours).textEditBox = false;
                    input.AsciiConvert(plain);
                    ++compared;
                    differFromOriginal += plain.codeX != mine.codeX;
                    if (message[1] != mine.codeX || message[3] != mine.qualifier)
                        report.Fail(__LINE__, Text("layout %p, key %x, qualifier %x: HD %x, ours %x", layouts[k], code,
                                                   qualifier, message[1], mine.codeX));
                }
        }
    }
    ActivateKeyboardLayout(savedLayout, 0);
    SetKeyboardState(savedKeys);
    std::printf("HdWidgets_KeyLayout: %d layouts, %d keys compared (%d unlike the original's)\n", count, compared,
                differFromOriginal);
    CHECK(compared > 0);
    CHECK_EQ(report.bad, 0);
}

// ---- The edit box ----

namespace {
// The clipboard of the test, behind the replaced imports.
struct FakeClipboard {
    bool opens = true;
    std::string ansi;
    std::wstring wide;
    bool hasAnsi = false, hasWide = false;
    std::string written;
    int opened = 0, writes = 0;
    HGLOBAL handle = nullptr;
};
FakeClipboard g_clipboard;
BOOL WINAPI FakeIsAvailable(UINT format) {
    return format == CF_UNICODETEXT ? g_clipboard.hasWide : format == CF_TEXT && g_clipboard.hasAnsi;
}
BOOL WINAPI FakeOpen(HWND) {
    if (!g_clipboard.opens) return FALSE;
    ++g_clipboard.opened;
    return TRUE;
}
BOOL WINAPI FakeClose() {
    --g_clipboard.opened;
    return TRUE;
}
BOOL WINAPI FakeEmpty() { return TRUE; }
HANDLE WINAPI FakeGet(UINT format) {
    if (g_clipboard.handle) GlobalFree(g_clipboard.handle);
    const void* from = format == CF_UNICODETEXT ? static_cast<const void*>(g_clipboard.wide.c_str()) : g_clipboard.ansi.c_str();
    const size_t bytes = format == CF_UNICODETEXT ? (g_clipboard.wide.size() + 1) * 2 : g_clipboard.ansi.size() + 1;
    g_clipboard.handle = GlobalAlloc(GMEM_MOVEABLE, bytes);
    std::memcpy(GlobalLock(g_clipboard.handle), from, bytes);
    GlobalUnlock(g_clipboard.handle);
    return g_clipboard.handle;
}
HANDLE WINAPI FakeSet(UINT, HANDLE memory) {
    g_clipboard.written = static_cast<const char*>(GlobalLock(memory));
    ++g_clipboard.writes;
    GlobalUnlock(memory);
    GlobalFree(memory);
    return reinterpret_cast<HANDLE>(1);
}

// One case's input and result.
struct BoxCase {
    std::string text;
    int cursor = 0, maxLength = 0, status = 0, focus = 1;
    int boxX = 0, x = 0, y = 0, w = 0, h = 0, parentX = 0, parentY = 0;
    h3::ui::Message message;
};
struct BoxResult {
    std::string text, log, posts, written;
    int cursor = 0, result = 0;
    std::string Describe() const {
        return Text("text '%s' cursor %d result %d log %s posts %s written '%s'", text.c_str(), cursor, result, log.c_str(),
                    posts.c_str(), written.c_str());
    }
    bool operator==(const BoxResult& o) const {
        return text == o.text && log == o.log && posts == o.posts && written == o.written && cursor == o.cursor &&
               result == o.result;
    }
};
constexpr const char* kBoxFont = "smalfont.fnt";
constexpr int kOriginalRan = 77;  // the original main's stand-in answer

int __fastcall OriginalMain(void*, void*, int32_t*) { return kOriginalRan; }

// HD's handler over a stand-in textEntryWidget: its text, the vtable's setText (+0x34) and draw (+0x10) ours.
BoxResult RunHd(const BoxCase& c, void* imageFont) {
    constexpr uint32_t kMainRva = 0x21bd0;
    constexpr uint32_t kSetupDisplayString = 0x5bba10, kUpdateScreen = 0x603190, kMemorySample = 0x59a510;
    constexpr uint32_t kClickSample = 0x694df4, kSoundManager = 0x699414;
    BoxResult r;
    std::vector<char> text(4096, 0);  // zeros after the text: HD reads past its end for a caret beyond it
    std::memcpy(text.data(), c.text.c_str(), c.text.size());
    std::vector<uint8_t> widget(0x80, 0), parent(0x60, 0), sample(0x40, 0), sound(0x100, 0);
    calltrap::Traps traps;
    void* vtable[32] = {};
    vtable[0x34 / 4] = traps.Thunk(1, Conv::Callee, [&](const Call& call) {
        const std::string s = reinterpret_cast<const char*>(uintptr_t(call.A(0)));
        std::fill(text.begin(), text.end(), '\0');
        std::memcpy(text.data(), s.c_str(), s.size());
        Mem<uint16_t>(widget.data(), 0x58) = uint16_t(s.size());
        return 0u;
    });
    vtable[0x10 / 4] = traps.Thunk(0, Conv::Callee, [&](const Call&) { return r.log += "draw ", 0u; });
    traps.Add(kSetupDisplayString, 2, Conv::Callee, [&](const Call& call) {
        r.log += Text("setup %u ", call.A(1) & 0xffff);
        return 0u;
    });
    traps.Add(kUpdateScreen, 4, Conv::Callee, [&](const Call& call) {
        r.log += Text("update %d,%d %dx%d ", call.I(0), call.I(1), call.I(2), call.I(3));
        return 0u;
    });
    traps.Add(kMemorySample, 3, Conv::Callee, [&](const Call&) { return r.log += "click ", 0u; });
    uint8_t* w = widget.data();
    Mem<void*>(w, 0) = vtable;
    Mem<void*>(w, 4) = parent.data();
    Mem<int32_t>(parent.data(), 0x18) = c.parentX;
    Mem<int32_t>(parent.data(), 0x1c) = c.parentY;
    Mem<int16_t>(w, 0x16) = int16_t(c.status);
    Mem<int16_t>(w, 0x18) = int16_t(c.x);
    Mem<int16_t>(w, 0x1a) = int16_t(c.y);
    Mem<int16_t>(w, 0x1c) = int16_t(c.w);
    Mem<int16_t>(w, 0x1e) = int16_t(c.h);
    Mem<char*>(w, 0x34) = text.data();
    Mem<uint32_t>(w, 0x38) = uint32_t(c.text.size());
    Mem<void*>(w, 0x40) = imageFont;
    Mem<uint16_t>(w, 0x58) = uint16_t(c.cursor);
    Mem<uint16_t>(w, 0x5a) = uint16_t(c.maxLength);
    Mem<int16_t>(w, 0x60) = int16_t(c.boxX);
    Mem<uint8_t>(w, 0x6d) = uint8_t(c.focus);
    const uint32_t savedSample = At<uint32_t>(kClickSample), savedSound = At<uint32_t>(kSoundManager);
    At<uint32_t>(kClickSample) = U32(sample.data());
    At<uint32_t>(kSoundManager) = U32(sound.data());
    ImageInput input;
    g_clipboard.written.clear();
    int32_t message[8] = {c.message.id, c.message.codeX, c.message.codeY, c.message.qualifier,
                          c.message.mouseX, c.message.mouseY, 0, 0};
    FakeHook hook(reinterpret_cast<void*>(&OriginalMain));
    using Handler = int(__stdcall*)(void*, void*, int32_t*);
    r.result = reinterpret_cast<Handler>(HdSod() + kMainRva)(hook.object, w, message);
    At<uint32_t>(kClickSample) = savedSample;
    At<uint32_t>(kSoundManager) = savedSound;
    r.text = text.data();
    r.cursor = Mem<uint16_t>(w, 0x58);
    r.posts = input.Posts();
    r.written = g_clipboard.written;
    return r;
}

struct BoxHost : LayoutHost {
    std::string* log = nullptr;
    void Blit(int l, int t, int r, int b) override { *log += Text("update %d,%d %dx%d ", l, t, r - l, b - t); }
    void ClickSound() override { *log += "click "; }
    bool ReadClipboard(std::string& text, int maxChars) override { return app::ReadClipboard(nullptr, text, maxChars); }
    bool WriteClipboard(const std::string& text) override { return app::WriteClipboard(nullptr, text); }
};
struct LoggedEntry : h3::ui::TextEntry {
    using TextEntry::TextEntry;
    std::string* log = nullptr;
    void Draw() const override { *log += "draw "; }
    // The original main's arms the test's messages reach (the stand-in answers for HD's side).
    void SetFocus(bool on) override { hasFocus = on; }
};
}  // namespace

TEST(HdWidgets_TextEditBox) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    if (GameFonts().empty()) SKIP("no fonts");
    BothImports imports[] = {{"IsClipboardFormatAvailable", reinterpret_cast<void*>(&FakeIsAvailable)},
                             {"OpenClipboard", reinterpret_cast<void*>(&FakeOpen)},
                             {"CloseClipboard", reinterpret_cast<void*>(&FakeClose)},
                             {"EmptyClipboard", reinterpret_cast<void*>(&FakeEmpty)},
                             {"GetClipboardData", reinterpret_cast<void*>(&FakeGet)},
                             {"SetClipboardData", reinterpret_cast<void*>(&FakeSet)}};
    for (const BothImports& i : imports)
        if (!i.Found()) {
            test::Fail(__FILE__, __LINE__, "a clipboard import was not found: the test does not run");
            return;
        }
    hd::OriginalWith only;
    OurOptions ours;
    (*ours).textEditBox = true;
    const auto small = std::find_if(GameFonts().begin(), GameFonts().end(), [](const FontFile& f) {
        return _stricmp(f.name.c_str(), kBoxFont) == 0;
    });
    if (small == GameFonts().end()) SKIP("no smalfont.fnt");
    const FontFile& fontFile = *small;
    ImageFont imageFont(fontFile);
    BoxHost host;
    std::string setupLog;
    host.log = &setupLog;
    Resources resources;
    h3::ui::Ui ui;
    ui.res = &resources.context;
    ui.host = &host;
    ui.clickSample = true;
    h3::ui::InputManager input(host);
    ui.input = &input;
    h3::ui::WindowManager wm(ui);
    ui.wm = &wm;
    std::vector<uint16_t> screen(800 * 600);
    wm.Open(-1, 800, 600, 1600, screen.data());

    struct Key {
        int code, qualifier;
        const char* name;
    };
    const Key keys[] = {{0x2f, 4, "paste"},      {0x52, 1, "paste (Ins)"}, {0x2e, 4, "copy"},     {0x52, 4, "copy (Ins)"},
                        {0x0e, 4, "delete word"}, {0x4b, 4, "word left"},   {0x4d, 4, "word right"}, {0x52, 5, "paste (both)"},
                        {0x1e, 0, "a letter"},   {0x2f, 0, "V alone"},     {0x2f, 0x20, "Alt+V"}, {0x4b, 1, "Shift+Left"}};
    std::mt19937 rng(0xb61);
    Report report;
    std::map<std::string, int> counts;
    int changedText = 0, originals = 0;
    for (int t = 0; t < 6000; ++t) {
        BoxCase c;
        for (int n = int(rng() % 30); n > 0; --n) c.text += rng() % 4 == 0 ? ' ' : char('a' + rng() % 26);
        const int size = int(c.text.size());
        c.cursor = int(rng() % unsigned(size + 1));
        // The box no shorter than its text: HD's paste faults on a longer one (HdPaste).
        c.maxLength = size + int(rng() % 3 == 0 ? rng() % 4 : rng() % 60);
        c.status = 6;
        if (rng() % 12 == 0) c.status ^= h3::ui::kStDrawn;
        if (rng() % 12 == 0) c.status |= h3::ui::kStDimmed;
        if (rng() % 12 == 0) c.status |= h3::ui::kStDisabled;
        c.focus = rng() % 10 != 0;
        c.parentX = int(rng() % 200), c.parentY = int(rng() % 200);
        c.x = int(rng() % 100), c.y = int(rng() % 100), c.w = 60 + int(rng() % 200), c.h = 10 + int(rng() % 30);
        c.boxX = c.x + int(rng() % 8);
        std::string name = "mouse";
        if (rng() % 3 == 0) {
            c.message.id = h3::ui::kMsgLeftDown;
            c.message.mouseX = c.message.codeX = c.parentX + c.x - 5 + int(rng() % unsigned(c.w + 10));
            c.message.mouseY = c.message.codeY = c.parentY + c.y - 3 + int(rng() % unsigned(c.h + 6));
        } else {
            const Key& k = keys[rng() % std::size(keys)];
            c.message.id = h3::ui::kMsgKeyDown;
            c.message.codeX = k.code;
            c.message.qualifier = k.qualifier;
            name = k.name;
        }
        // The clipboard: Unicode, ANSI or nothing; breaks and braces cut it.
        g_clipboard.opens = rng() % 10 != 0;
        g_clipboard.hasWide = rng() % 2 == 0;
        g_clipboard.hasAnsi = rng() % 4 != 0;
        g_clipboard.ansi.clear();
        g_clipboard.wide.clear();
        for (int n = rng() % 20 == 0 ? 700 : int(rng() % 24); n > 0; --n) {
            const char ch = rng() % 24 == 0 ? "\r\n{}"[rng() % 4] : char('A' + rng() % 26);
            g_clipboard.ansi += ch;
            g_clipboard.wide += rng() % 8 == 0 ? wchar_t(0x410 + rng() % 64) : wchar_t(ch);
        }
        const BoxResult hd = RunHd(c, imageFont.Object());

        BoxResult mine;
        host.log = &mine.log;
        input.Open(1);
        {
            h3::ui::Window window(ui, c.parentX, c.parentY, 400, 400, 0);
            LoggedEntry e(ui, c.x, c.y, c.w, c.h, c.maxLength, c.text.c_str(), kBoxFont, 1, 0, nullptr, 0, 5, 0, 0, 0, 0);
            e.log = &mine.log;
            e.parent = &window;
            e.cursorIndex = uint16_t(c.cursor);
            e.status = int16_t(c.status);
            e.boxX = int16_t(c.boxX);
            e.hasFocus = c.focus != 0;
            g_clipboard.written.clear();
            h3::ui::Message m = c.message;
            // Which part ran: the sleeping widget's original answers 0 at once, so its own arms do nothing here.
            e.sleepCount = 1;
            const int result = e.Main(m);
            mine.result = result == 0 ? kOriginalRan : result;
            mine.text = e.text;
            mine.cursor = e.cursorIndex;
        }
        mine.posts = Posts(input);
        mine.written = g_clipboard.written;
        BoxResult want = hd;
        const size_t setup = want.log.find("setup ");
        if (setup != std::string::npos) want.log.erase(setup, want.log.find(' ', setup + 6) + 1 - setup);
        if (!(want == mine))
            report.Fail(__LINE__, Text("%s, text '%s' cursor %d of %d status %x focus %d at %d,%d:\n  HD   %s\n  ours %s",
                                       name.c_str(), c.text.c_str(), c.cursor, c.maxLength, c.status, c.focus, c.message.mouseX,
                                       c.message.mouseY, want.Describe().c_str(), mine.Describe().c_str()));
        ++counts[name];
        changedText += mine.text != c.text;
        originals += mine.result == kOriginalRan;
        if (g_clipboard.opened != 0) report.Fail(__LINE__, "the clipboard left open"), g_clipboard.opened = 0;
    }
    std::printf("HdWidgets_TextEditBox: ");
    for (const auto& [name, n] : counts) std::printf("%s %d, ", name.c_str(), n);
    std::printf("the text changed %d times, passed to the original %d\n", changedText, originals);
    CHECK_EQ(report.bad, 0);
    // Off: the box never touches the clipboard and Ctrl+V is the original's key.
    (*ours).textEditBox = false;
    {
        std::string log;
        host.log = &log;
        g_clipboard = FakeClipboard{};
        g_clipboard.hasAnsi = true;
        g_clipboard.ansi = "XYZ";
        h3::ui::Window window(ui, 0, 0, 400, 400, 0);
        LoggedEntry e(ui, 0, 0, 200, 20, 50, "ab", kBoxFont, 1, 0, nullptr, 0, 5, 0, 0, 0, 0);
        e.log = &log;
        e.parent = &window;
        e.hasFocus = true;
        h3::ui::Message m;
        m.id = h3::ui::kMsgKeyDown;
        m.codeX = 0x2f;  // V
        m.qualifier = h3::ui::kModControl;
        e.Main(m);
        CHECK(e.text == "abv");
    }
}

// ---- The window procedure ----

namespace {
std::string* g_windowLog = nullptr;
bool g_keys[256] = {};
SHORT WINAPI FakeGetKeyState(int key) { return g_keys[key & 0xff] ? SHORT(0x8000) : 0; }
BOOL WINAPI FakeClipCursor(const RECT* r) {
    *g_windowLog += r ? Text("clip %ld,%ld,%ld,%ld ", r->left, r->top, r->right, r->bottom) : "free ";
    return TRUE;
}
BOOL WINAPI FakeClientToScreen(HWND, POINT* p) {
    p->x += 100, p->y += 50;
    return TRUE;
}
int g_originalRuns = 0;
LRESULT CALLBACK OriginalProcedure(HWND, UINT, WPARAM, LPARAM) { return ++g_originalRuns, 1; }

// One step of a script: a Windows message, or a box opened (type) or closed (0) around the following steps.
struct Step {
    unsigned message;
    uintptr_t wParam;
};

int __fastcall NestedDialog(const char*, int, int, int, int, int, int, int, int, int, int, int);
std::function<void()> g_insideDialog;
int __fastcall NestedDialog(const char*, int, int, int, int, int, int, int, int, int, int, int) {
    if (g_insideDialog) g_insideDialog();
    return 0;
}
}  // namespace

TEST(HdWidgets_WindowMessages) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    constexpr uint32_t kProcedureRva = 0x1b090, kDialogRva = 0x1b330;
    constexpr uint32_t kProcedureHook = 0x116b04;  // the window procedure's hook object (its original)
    constexpr uint32_t kFullScreen = 0x698808, kMouseCoords = 0x50d700;
    constexpr uint32_t kDepth = 0x10bb300, kDoubleClick = 0x1167cc, kTabHeld = 0x10bb32c;  // HD_SOD's variables
    ImportPatch keyState(GetModuleHandleA("HD_SOD.dll"), "GetKeyState", reinterpret_cast<void*>(&FakeGetKeyState));
    ImportPatch clip(GetModuleHandleA("HD_SOD.dll"), "ClipCursor", reinterpret_cast<void*>(&FakeClipCursor));
    ImportPatch corner(GetModuleHandleA("HD_SOD.dll"), "ClientToScreen", reinterpret_cast<void*>(&FakeClientToScreen));
    if (!keyState.Found() || !clip.Found() || !corner.Found()) {
        test::Fail(__FILE__, __LINE__, "an import was not found: the test does not run");
        return;
    }
    hd::OriginalWith only;
    calltrap::Traps traps;
    traps.Add(kMouseCoords, 2, Conv::Callee, [](const Call& c) {
        *reinterpret_cast<int32_t*>(uintptr_t(c.A(0))) = 321;
        *reinterpret_cast<int32_t*>(uintptr_t(c.A(1))) = 123;
        return 0u;
    });
    FakeHook hook(reinterpret_cast<void*>(&OriginalProcedure));
    uint8_t* hd = HdSod();
    void* savedHook = Mem<void*>(hd, kProcedureHook);
    const int32_t savedFull = At<int32_t>(kFullScreen);
    int32_t* option = HdVar("HD.Option.ClipCursor");
    int32_t* locked = HdVar("HD.ClipCursor");
    int32_t* rectVar = HdVar("HD.ClipRect");
    const int32_t savedOption = *option, savedLocked = *locked, savedRect = *rectVar;
    int32_t rect[4] = {1, 0, 800, 600};
    *rectVar = int32_t(U32(rect));
    Mem<void*>(hd, kProcedureHook) = hook.object;
    At<int32_t>(kFullScreen) = 0;

    OurOptions ours;
    (*ours).loaded = (*ours).msgBoxDblClick = (*ours).mainMenuSysMenu = true;
    LayoutHost host;
    std::mt19937 rng(0xb62);
    Report report;
    int messages = 0, clips = 0, enters = 0, middles = 0, taken = 0;
    for (int run = 0; run < 400; ++run) {
        const int mode = run % 3;
        *option = mode;
        (*ours).clipCursor = mode == 1;
        (*ours).clipCursorToggle = mode == 2;
        *locked = 0;
        Mem<int32_t>(hd, kDepth) = 0;
        Mem<int32_t>(hd, kDoubleClick) = 0;
        Mem<int32_t>(hd, kTabHeld) = 0;
        std::fill(std::begin(g_keys), std::end(g_keys), false);
        std::string logHd, logOurs;
        ImageInput image;
        h3::ui::InputManager input(host);
        input.Open(1);
        app::HdWindow window({[](int key) { return g_keys[key & 0xff]; },
                              [&](const app::ClipRect* r) {
                                  logOurs += r ? Text("clip %d,%d,%d,%d ", r->left, r->top, r->right, r->bottom) : "free ";
                              },
                              [] { return app::ClipRect{100, 50, 900, 650}; }});
        g_windowLog = &logHd;
        std::vector<int> dialogTypes;
        const auto message = [&](unsigned msg, uintptr_t wParam) {
            if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) g_keys[wParam & 0xff] = true;
            const int before = g_originalRuns;
            using Procedure = LRESULT(__stdcall*)(HWND, UINT, WPARAM, LPARAM);
            reinterpret_cast<Procedure>(hd + kProcedureRva)(nullptr, msg, wParam, 0);
            const bool hdTook = g_originalRuns == before;
            const bool weTook = window.Before(msg, wParam, &input);
            if (!weTook) window.AfterMouseButton(msg, 321, 123, &input);
            if (msg == WM_KEYUP || msg == WM_SYSKEYUP) g_keys[wParam & 0xff] = false;
            ++messages;
            taken += weTook;
            if (hdTook != weTook)
                report.Fail(__LINE__, Text("mode %d message %x wParam %x: HD took it %d, ours %d", mode, msg, unsigned(wParam),
                                           hdTook, weTook));
        };
        std::function<void(int)> script = [&](int depth) {
            for (int n = 3 + int(rng() % 12); n > 0; --n) switch (rng() % 10) {
                case 0: message(WM_KEYDOWN, VK_CONTROL); break;
                case 1: message(WM_KEYUP, VK_CONTROL); break;
                case 2: message(WM_KEYDOWN, VK_TAB); break;
                case 3: message(WM_KEYUP, VK_TAB); break;
                case 4: message(WM_KEYUP, VK_F4); break;
                case 5: message(rng() % 2 ? WM_MOVE : WM_SIZE, 0); break;
                case 6: message(WM_ACTIVATE, rng() % 2); break;
                case 7:
                case 8: message(WM_LBUTTONDBLCLK, 1); break;
                default:
                    if (depth < 3) {  // a box: both sides enter it, the rest of its script runs inside
                        static const int kTypes[] = {1, 2, 4, h3::ui::kMbChoose, h3::ui::kMbChooseOptional};
                        const int type = kTypes[rng() % std::size(kTypes)];
                        FakeHook dialogHook(reinterpret_cast<void*>(&NestedDialog));
                        const std::function<void()> outer = g_insideDialog;
                        g_insideDialog = [&] {
                            g_defaultFunction = reinterpret_cast<void*>(&OriginalProcedure);
                            const app::HdWindow::DialogScope scope(window, type);
                            script(depth + 1);
                        };
                        using Dialog = int(__stdcall*)(void*, const char*, int, int, int, int, int, int, int, int, int, int, int);
                        reinterpret_cast<Dialog>(hd + kDialogRva)(dialogHook.object, "", type, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0);
                        g_insideDialog = outer;
                        g_defaultFunction = reinterpret_cast<void*>(&OriginalProcedure);
                    } else {
                        message(WM_KEYDOWN, 'A');
                    }
                    break;
                }
        };
        g_defaultFunction = reinterpret_cast<void*>(&OriginalProcedure);
        script(0);
        if (logHd != logOurs) report.Fail(__LINE__, Text("mode %d\n  HD   %s\n  ours %s", mode, logHd.c_str(), logOurs.c_str()));
        if (image.Posts() != Posts(input))
            report.Fail(__LINE__, "posts\n  HD   " + image.Posts() + "\n  ours " + Posts(input));
        clips += !logOurs.empty();
        enters += input.tail != 0;
        // The middle button's release, posted after the original (HD posts the other buttons' messages too).
        const int hdTail = Mem<int32_t>(image.object.data(), 0x83c);
        if (hdTail < 60 && input.tail < 60) {
            message(WM_MBUTTONUP, 0);
            if (image.Posts() != Posts(input))
                report.Fail(__LINE__, "middle button\n  HD   " + image.Posts() + "\n  ours " + Posts(input));
            ++middles;
        }
    }
    // Off: nothing is taken, clipped or posted.
    {
        std::string log;
        h3::ui::InputManager input(host);
        input.Open(1);
        h3::mod::Current().hd = HdOptions{};
        app::HdWindow window({[](int) { return true; }, [&](const app::ClipRect*) { log += "clip "; },
                              [] { return app::ClipRect{}; }});
        const app::HdWindow::DialogScope scope(window, h3::ui::kMbChoose);
        for (unsigned m : {WM_KEYDOWN, WM_KEYUP, WM_LBUTTONDBLCLK, WM_MOVE, WM_SIZE, WM_ACTIVATE, WM_MBUTTONUP})
            for (uintptr_t w : {VK_CONTROL, VK_TAB, VK_F4, 0}) {
                CHECK(!window.Before(m, w, &input));
                window.AfterMouseButton(m, 1, 2, &input);
            }
        CHECK(log.empty());
        CHECK_EQ(input.tail, 0);
    }
    Mem<void*>(hd, kProcedureHook) = savedHook;
    At<int32_t>(kFullScreen) = savedFull;
    *option = savedOption, *locked = savedLocked, *rectVar = savedRect;
    Mem<int32_t>(hd, kDepth) = 0;
    Mem<int32_t>(hd, kDoubleClick) = 0;
    std::printf("HdWidgets_WindowMessages: %d messages (%d taken), %d scripts moved the pointer's clip, %d pressed Enter, "
                "%d middle buttons\n",
                messages, taken, clips, enters, middles);
    CHECK(clips > 20 && enters > 20 && middles > 100);
    CHECK_EQ(report.bad, 0);
}

// ---- The main menu's system options ----

TEST(HdWidgets_MenuSystemOptions) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    using Options = h3::ui::screens::SystemOptionsWindow;
    constexpr uint32_t kHandlerRva = 0x39080;
    constexpr uint32_t kConstructor = 0x5b1aa0, kAddWidget = 0x5ff270, kGetBitmap = 0x55aa10, kBorder = 0x44ffa0;
    constexpr uint32_t kVideoPause = 0x597aa0, kVideoResume = 0x597b50, kWritePrefs = 0x50c370;
    // The window's widgets in its constructor's order (the ids HD looks for and a few it leaves).
    const std::vector<int> ids = {Options::kBackground, Options::kLoadGame, Options::kSaveGame, Options::kRestart,
                                  Options::kMainMenu,   Options::kQuit,     Options::kReturn,   Options::kMusic0,
                                  Options::kEffects0,   Options::kHeroWalk, Options::kShowPath, -1};
    // HD's side: a stand-in window whose lists the handler rebuilds (head +0x28, a widget's next +0xc, id +0x10, the
    // end-dialog flag +0x44; the vector +0x34 .. +0x3c).
    std::string log, order;
    std::vector<std::vector<uint8_t>> widgets(ids.size(), std::vector<uint8_t>(0x80, 0));
    std::vector<uint8_t> bitmap(0x40, 0);
    uint8_t* window = nullptr;
    int flag = 0;
    std::vector<uint8_t*> added;
    {
        hd::OriginalWith only;
        calltrap::Traps traps;
        void* vtable[16] = {};
        vtable[0x18 / 4] = traps.Thunk(1, Conv::Callee, [&](const Call&) {
            log += "modal ";
            order.clear();
            for (uint8_t* w : added) order += Text("%d ", Mem<int16_t>(w, 0x10));
            flag = Mem<int16_t>(widgets[6].data(), 0x44);
            return 0u;
        });
        vtable[0] = traps.Thunk(1, Conv::Callee, [&](const Call&) { return log += "delete ", 0u; });
        const auto link = [&](std::vector<uint8_t*> list) {
            for (size_t i = 0; i < list.size(); ++i) {
                Mem<uint8_t*>(list[i], 0xc) = i + 1 < list.size() ? list[i + 1] : nullptr;
                Mem<uint8_t*>(list[i], 0x8) = i ? list[i - 1] : nullptr;
            }
            Mem<uint8_t*>(window, 0x28) = list.empty() ? nullptr : list.front();
            Mem<uint8_t*>(window, 0x2c) = list.empty() ? nullptr : list.back();
        };
        traps.Add(kConstructor, 0, Conv::Callee, [&](const Call& c) {
            log += "open ";
            window = reinterpret_cast<uint8_t*>(uintptr_t(c.ecx));
            std::memset(window, 0, 0x68);
            Mem<void*>(window, 0) = vtable;
            for (size_t i = 0; i < ids.size(); ++i) {
                Mem<int16_t>(widgets[i].data(), 0x10) = int16_t(ids[i]);
                added.push_back(widgets[i].data());
            }
            link(added);
            return c.ecx;
        });
        // heroWindow::addWidget: HD empties the list and adds every kept widget again.
        traps.Add(kAddWidget, 2, Conv::Callee, [&](const Call& c) {
            if (!Mem<uint8_t*>(window, 0x28)) added.clear();
            if (c.I(1) != -1) log += Text("priority %d ", c.I(1));
            added.push_back(reinterpret_cast<uint8_t*>(uintptr_t(c.A(0))));
            link(added);
            return 0u;
        });
        traps.Add(kGetBitmap, 0, Conv::Callee, [&](const Call& c) {
            log += Text("picture %s ", reinterpret_cast<const char*>(uintptr_t(c.ecx)));
            return U32(bitmap.data());
        });
        traps.Add(kBorder, 7, Conv::Callee, [&](const Call& c) {
            uint8_t* w = reinterpret_cast<uint8_t*>(uintptr_t(c.ecx));
            std::memset(w, 0, 0x34);
            Mem<int16_t>(w, 0x10) = int16_t(c.I(4));
            log += Text("panel %d,%d %dx%d id %d style %x ", c.I(0), c.I(1), c.I(2), c.I(3), c.I(4), c.A(6));
            return c.ecx;
        });
        traps.Add(kVideoPause, 0, Conv::Callee, [&](const Call&) { return log += "pause ", 0u; });
        traps.Add(kVideoResume, 0, Conv::Callee, [&](const Call&) { return log += "resume ", 0u; });
        traps.Add(kWritePrefs, 0, Conv::Callee, [&](const Call&) { return log += "prefs ", 0u; });
        FakeHook hook(reinterpret_cast<void*>(+[](int32_t*) -> int { return 5; }));
        using Handler = int(__stdcall*)(void*, int32_t*);
        const auto run = [&](int id, int codeX) {
            int32_t m[8] = {id, codeX, 0, 0, 0, 0, 0, 0};
            CHECK_EQ(reinterpret_cast<Handler>(HdSod() + kHandlerRva)(hook.object, m), 5);  // the original always runs
        };
        // The messages that open it, and some that do not.
        for (int id : {1, 2, 4, 8, 0x200, 0x309})
            for (int codeX : {0x3e, 0x3f, 0x205, 0x207, 0x208}) {
                log.clear();
                added.clear();
                run(id, codeX);
                h3::ui::Message m;
                m.id = id, m.codeX = codeX;
                CHECK_EQ(!log.empty(), h3::ui::menu::IsSystemOptionsRequest(m));
            }
        log.clear();
        added.clear();
        run(1, 0x3f);
    }
    std::printf("HdWidgets_MenuSystemOptions: HD's calls: %s\n  the window's widgets: %s(the return button's end flag %d)\n",
                log.c_str(), order.c_str(), flag);

    // Ours: the same list of widgets through MakeMenuSystemOptions, and the hook's calls.
    NullUiHost host;
    h3::ui::Ui ui;
    ui.host = &host;
    Resources resources;
    ui.res = &resources.context;
    std::string ourOrder, ourPanel;
    {
        h3::ui::Window w(ui, 159, 56, 481, 487, 0x12);
        h3::ui::Button* back = nullptr;
        for (int id : ids) {
            if (id == Options::kReturn)
                back = w.Own(std::make_unique<h3::ui::Button>(ui, 357, 415, 100, 48, id, "soretrn.def", 1, 0, false, 1, 2));
            else
                w.Own(std::make_unique<h3::ui::Border>(ui, 0, 0, 10, 10, id, 1));
        }
        w.AddWidgetsToMessageStream();
        h3::ui::menu::MakeMenuSystemOptions(w);
        for (h3::ui::Widget* wd = w.headWidget; wd; wd = wd->next) {
            ourOrder += Text("%d ", wd->id);
            if (wd->id == -2)
                ourPanel = Text("picture %s panel %d,%d %dx%d id %d style %x ",
                                static_cast<h3::ui::BitmapBorder*>(wd)->image ? "DiBoxBck.pcx" : "?", wd->x, wd->y, wd->width,
                                wd->height, wd->id, unsigned(uint16_t(wd->style)));
        }
        CHECK_EQ(int(back->endDialog), flag);
    }
    CHECK(ourOrder == order);
    const std::string ourCalls = "pause open " + ourPanel + "modal delete prefs resume ";
    std::printf("  ours: %s\n  ours: %s\n", ourCalls.c_str(), ourOrder.c_str());
    CHECK(ourCalls == log);
}
