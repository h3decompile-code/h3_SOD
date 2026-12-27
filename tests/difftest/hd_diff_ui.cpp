// Block B0: HD's UI options on the HD stand (re/notes/hd_mod.md "Block B0", the UI test method). HD.UI.MapGrid: HD's
// own handler (HD_SOD.dll 0x01037ce0, completeDraw's LoHook 0x40f509) drawn by the image's
// H3LoadedPcx16::DrawShadow into a stand-in window manager's screen bitmap, against ours (ui/advmap/adv_draw.cpp
// DrawMapGrid) over the same random screen: pixel for pixel, 16 bpp (565), at 800x600 and at the reference install's
// HD size, with HD.DrawMapGrid off and on. Run on the 16-bpp copy (Reference/HD_Stand/game_ui: <Graphics.Mode> 0,
// <UI.HiRezCore> 0, 800x600).
#include <windows.h>
#undef DialogBox

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/hd_stand.h"
#include "difftest/ref_image.h"
#include "difftest/screen_stand.h"
#include "h3/content/text.h"
#include "h3/mod/options.h"
#include "h3/ui/advmap/adv_view.h"
#include "h3/ui/advmap/adv_window.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/message.h"
#include "h3/ui/normal_dialog.h"
#include "h3/ui/screens/spellbook.h"
#include "h3/ui/screens/system_options.h"
#include "test.h"

namespace {

// ENG addresses (the stand's image).
constexpr uint32_t kWindowManager = 0x6992d0;  // heroWindowManager* (HD reads +0x40: the screen bitmap)
constexpr uint32_t kRedMask = 0x694db8, kGreenMask = 0x694db0, kBlueMask = 0x694db4;  // Bitmap16Bit's channel masks
// HD_SOD.dll (image base 0x01000000) relative addresses.
constexpr uint32_t kGridHandlerRva = 0x37ce0;   // HD.UI.MapGrid's LoHook handler (hook, context), RET 8
constexpr uint32_t kVarGetRva = 0x4b30;          // thiscall (variable store, name) -> int*: HdCommon's variable
constexpr uint32_t kVarStoreRva = 0x1167c4;      // the variable store HD_SOD's code passes
constexpr uint32_t kViewGrowXRva = 0x116b2c, kViewGrowYRva = 0x1168a4;  // the view's growth past 800x600

uint8_t* HdSod() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")); }

int32_t* HdVar(const char* name) {
    uint8_t* m = HdSod();
    void* store = *reinterpret_cast<void**>(m + kVarStoreRva);
    using Get = int32_t*(__thiscall*)(void*, const char*);
    return reinterpret_cast<Get>(m + kVarGetRva)(store, name);
}

template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(static_cast<uintptr_t>(a));
}

// The image's Bitmap16Bit over a buffer (Width +0x24, Height +0x28, Pitch +0x2c, the map +0x30).
struct RefBitmap {
    alignas(4) uint8_t raw[0x40] = {};
    void Set(int w, int h, int pitch, void* map) {
        std::memcpy(raw + 0x24, &w, 4);
        std::memcpy(raw + 0x28, &h, 4);
        std::memcpy(raw + 0x2c, &pitch, 4);
        std::memcpy(raw + 0x30, &map, 4);
    }
};

// One run of HD's handler and ours over the same screen; the first differing pixel's position, or "".
std::string GridCase(int width, int height, int dx, int dy, bool shown, uint32_t seed, int& darkened) {
    std::vector<uint16_t> image(size_t(width) * height), mine;
    std::mt19937 rng(seed);
    for (uint16_t& p : image) p = uint16_t(rng());
    mine = image;
    const std::vector<uint16_t> before = image;

    // The image's side: a stand-in window manager whose +0x40 points at the bitmap, HD's variables as the case.
    RefBitmap bitmap;
    bitmap.Set(width, height, width * 2, image.data());
    alignas(4) uint8_t wm[0x100] = {};
    void* bitmapPtr = &bitmap;
    std::memcpy(wm + 0x40, &bitmapPtr, 4);
    uint8_t* hd = HdSod();
    const uint32_t savedWm = At<uint32_t>(kWindowManager);
    const int32_t savedX = *reinterpret_cast<int32_t*>(hd + kViewGrowXRva);
    const int32_t savedY = *reinterpret_cast<int32_t*>(hd + kViewGrowYRva);
    int32_t* drawGrid = HdVar("HD.DrawMapGrid");
    const int32_t savedShown = *drawGrid;
    At<uint32_t>(kWindowManager) = uint32_t(uintptr_t(wm));
    *reinterpret_cast<int32_t*>(hd + kViewGrowXRva) = dx;
    *reinterpret_cast<int32_t*>(hd + kViewGrowYRva) = dy;
    *drawGrid = shown ? 1 : 0;
    using Handler = int(__stdcall*)(void*, void*);
    int ret = 0;
    {
        // The image as the original but the option's injection: DrawShadow is the 16-bit original (HD.True32's and
        // SoD_SP's HiHooks on it undone, as with <Graphics.Mode> 0-3 and SoD_SP's panels off).
        hd::OriginalWith only({0x40f509});
        ret = reinterpret_cast<Handler>(hd + kGridHandlerRva)(nullptr, nullptr);
    }
    *drawGrid = savedShown;
    *reinterpret_cast<int32_t*>(hd + kViewGrowXRva) = savedX;
    *reinterpret_cast<int32_t*>(hd + kViewGrowYRva) = savedY;
    At<uint32_t>(kWindowManager) = savedWm;
    if (ret != 1) return "HD's handler returned " + std::to_string(ret);

    // Ours.
    h3::ui::Bitmap16 screen;
    screen.Reference(width, height, width * 2, mine.data());
    h3::mod::HdDrawMapGrid() = shown;
    h3::ui::advmap::DrawMapGrid(screen, dx, dy);
    h3::mod::HdDrawMapGrid() = false;

    darkened = 0;
    for (size_t i = 0; i < image.size(); ++i) {
        if (image[i] != before[i]) ++darkened;
        if (image[i] != mine[i])
            return "pixel (" + std::to_string(i % width) + ", " + std::to_string(i / width) + ") image " +
                   std::to_string(image[i]) + " ours " + std::to_string(mine[i]);
    }
    return "";
}

}  // namespace

TEST(HdUi_MapGrid) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    // 565, as the stand's screen at 16 bpp (Graphics.Mode 0-3).
    const uint32_t savedR = At<uint32_t>(kRedMask), savedG = At<uint32_t>(kGreenMask), savedB = At<uint32_t>(kBlueMask);
    const h3::ui::ChannelMasks savedOurs = h3::ui::Bitmap16::masks;
    At<uint32_t>(kRedMask) = 0xf800, At<uint32_t>(kGreenMask) = 0x07e0, At<uint32_t>(kBlueMask) = 0x001f;
    h3::ui::Bitmap16::masks = {0xf800, 0x07e0, 0x001f};
    struct Case {
        int width, height, dx, dy;
    };
    // 800x600 (no HiRezCore) and the reference install's 1707x1067 (HD's growth of the view: 907, 467).
    const Case cases[] = {{800, 600, 0, 0}, {1707, 1067, 907, 467}};
    int n = 0;
    for (const Case& c : cases)
        for (int shown = 0; shown <= 1; ++shown)
            for (uint32_t seed = 1; seed <= 3; ++seed) {
                int darkened = 0;
                const std::string diff = GridCase(c.width, c.height, c.dx, c.dy, shown != 0, seed + 17 * n, darkened);
                if (!diff.empty())
                    test::Fail(__FILE__, __LINE__,
                               std::to_string(c.width) + "x" + std::to_string(c.height) + " shown " +
                                   std::to_string(shown) + ": " + diff);
                // Off: nothing drawn; on: the lines were drawn (some pixels changed).
                if ((shown != 0) != (darkened > 0))
                    test::Fail(__FILE__, __LINE__, "shown " + std::to_string(shown) + " darkened " + std::to_string(darkened));
                ++n;
            }
    At<uint32_t>(kRedMask) = savedR, At<uint32_t>(kGreenMask) = savedG, At<uint32_t>(kBlueMask) = savedB;
    h3::ui::Bitmap16::masks = savedOurs;
    std::printf("HdUi_MapGrid: %d screens compared pixel by pixel\n", n);
}

// Block B2: HD.UI.Ext.SpellBook. The constructor's table patches as the patched image holds them (with only the
// option's injections kept) against ours' SpellbookLayoutOf(true), and the original's bytes against
// SpellbookLayoutOf(false).
namespace {
struct LoopSites {
    uint32_t id, row, column, columnStep, columnEnd, rowEnd;  // immediates (rowStep: the imm8 before rowEnd's CMP)
};
// ENG TSpellbookWindow::TSpellbookWindow 0x59c0f0: the six widget loops (level icons, spell icons, names; page 0, 1).
constexpr LoopSites kLoops[6] = {
    {0x59c291, 0x59c298, 0x59c29d, 0x59c2f4, 0x59c2f7, 0x59c304}, {0x59c30e, 0x59c315, 0x59c31a, 0x59c371, 0x59c374, 0x59c381},
    {0x59c3a2, 0x59c3a9, 0x59c3ae, 0x59c408, 0x59c40b, 0x59c418}, {0x59c422, 0x59c429, 0x59c42e, 0x59c488, 0x59c48b, 0x59c498},
    {0x59c4b9, 0x59c4c0, 0x59c4c5, 0x59c51f, 0x59c522, 0x59c52f}, {0x59c539, 0x59c540, 0x59c545, 0x59c59f, 0x59c5a2, 0x59c5af}};
constexpr uint32_t kNameWidth[2] = {0x59c4f6, 0x59c576};  // PUSH imm8: the names' width
constexpr uint32_t kPicture = 0x59c21e, kStatusBar = 0x59ca0d;  // PUSH imm32: the picture's and the status bar's names
constexpr uint32_t kPlayerColours = 0x59c260;  // CALL SetPlayerColors (HD: ADD ESP, 4; NOP; NOP)
constexpr uint32_t kStatusX = 0x59ca25, kStatusW = 0x59ca1b, kStatusH = 0x59ca19, kStatusY = 0x59ca20;

int32_t I32(uint32_t a) { return At<int32_t>(a); }
int32_t I8(uint32_t a) { return int32_t(At<int8_t>(a)); }

std::string CompareTables(bool hd) {
    const h3::ui::screens::SpellbookLayout& lay = h3::ui::screens::SpellbookLayoutOf(hd);
    const h3::ui::screens::SpellbookGrid* grids[3] = {&lay.levels, &lay.icons, &lay.names};
    std::string bad;
    auto check = [&](const char* what, int k, int image, int ours) {
        if (image != ours && bad.size() < 600)
            bad += std::string(what) + "[" + std::to_string(k) + "] image " + std::to_string(image) + " ours " +
                   std::to_string(ours) + "; ";
    };
    for (int k = 0; k < 6; ++k) {
        const LoopSites& l = kLoops[k];
        const h3::ui::screens::SpellbookGrid& g = *grids[k / 2];
        const int side = k % 2;
        check("firstId", k, I32(l.id), g.firstId[side]);
        check("row", k, I32(l.row), g.row);
        check("column", k, I32(l.column), g.column[side]);
        check("columnStep", k, I8(l.columnStep), g.step);
        check("columnEnd", k, I32(l.columnEnd), g.columnEnd[side]);
        check("rowStep", k, I8(l.rowEnd - 2), 96);
        check("rowEnd", k, I32(l.rowEnd), g.rowEnd);
    }
    for (int k = 0; k < 2; ++k) check("nameWidth", k, I8(kNameWidth[k]), lay.names.step);
    const char* picture = reinterpret_cast<const char*>(uintptr_t(At<uint32_t>(kPicture)));
    const char* status = reinterpret_cast<const char*>(uintptr_t(At<uint32_t>(kStatusBar)));
    if (_stricmp(picture, lay.picture)) bad += std::string("picture ") + picture + "; ";
    if (_stricmp(status, lay.statusBar)) bad += std::string("status bar ") + status + "; ";
    const bool colours = At<uint8_t>(kPlayerColours) == 0xe8;
    if (colours != lay.playerColors) bad += "player colours; ";
    check("statusX", 0, I8(kStatusX), lay.statusRect[0]);
    check("statusY", 0, I32(kStatusY), lay.statusRect[1]);
    check("statusW", 0, I32(kStatusW), lay.statusRect[2]);
    check("statusH", 0, I8(kStatusH), lay.statusRect[3]);
    return bad;
}

// The constructor HiHook's handler (HD_SOD 0x01013c10, __stdcall(hook, this, hero, enemy, context, terrain)) over a
// stand-in window: the original's body is a stub (the hook object's default function), the widgets a linked list of
// stand-ins (+8 next, +0x10 id, +0x18 x, +0x1a y, +0x1c w, +0x1e h) the image's heroWindow::GetItem 0x5ff5b0 walks from
// the window's +0x2c.
constexpr uint32_t kSpellbookCtorHandlerRva = 0x13c10;
void* __fastcall OriginalCtorStub(void* self, void*, uint32_t, uint32_t, uint32_t, uint32_t) { return self; }
void* __fastcall DefaultFunc(void*) { return reinterpret_cast<void*>(&OriginalCtorStub); }
}  // namespace

TEST(HdUi_SpellBookTables) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    const std::vector<uint32_t> keep = hd::InjectionsOf("HD.UI.Ext.SpellBook");
    // The stand's list holds one row per address (injection_map.csv's 122 rows of the option, some at one address).
    std::printf("HdUi_SpellBookTables: %d injection addresses kept\n", int(keep.size()));
    CHECK(keep.size() >= 100);
    {
        hd::OriginalWith only(keep);
        CHECK(only.Found() == int(keep.size()));
        const std::string bad = CompareTables(true);
        if (!bad.empty()) std::printf("HdUi_SpellBookTables (HD): %s\n", bad.c_str());
        CHECK(bad.empty());
    }
    {
        hd::OriginalWith plain;
        const std::string bad = CompareTables(false);
        if (!bad.empty()) std::printf("HdUi_SpellBookTables (original): %s\n", bad.c_str());
        CHECK(bad.empty());
    }
}

// re/patchmap/hd_spellbook_bytes.csv (what Diff_HdSpellbook writes into the GOG image) is what HD Mod holds in the image
// now, and lists every injection of the option but the constructor's hook. The bytes of the two picture names are
// pointers into HD_SOD.dll, different every run: their texts are compared by HdUi_SpellBookTables.
TEST(HdUi_SpellBookBytes) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    constexpr uint32_t kCtorHook = 0x59c0f0;
    std::vector<uint32_t> keep = hd::InjectionsOf("HD.UI.Ext.SpellBook");
    hd::OriginalWith only(keep);
    std::ifstream f(std::string(H3_REPO_DIR) + "/re/patchmap/hd_spellbook_bytes.csv");
    std::string line;
    std::getline(f, line);
    std::set<uint32_t> listed = {kCtorHook};
    int bad = 0;
    while (std::getline(f, line)) {
        const uint32_t at = uint32_t(std::stoul(line, nullptr, 16));
        listed.insert(at);
        if (at == kPicture || at == kStatusBar) continue;
        const std::string hex = line.substr(line.rfind(',') + 1);
        for (size_t i = 0; i + 1 < hex.size() && std::isxdigit(static_cast<unsigned char>(hex[i])); i += 2)
            if (std::stoi(hex.substr(i, 2), nullptr, 16) != At<uint8_t>(at + uint32_t(i / 2))) {
                if (bad++ < 5) test::Fail(__FILE__, __LINE__, "byte at " + std::to_string(at + i / 2));
                break;
            }
    }
    for (uint32_t a : keep)
        if (!listed.count(a)) ++bad, test::Fail(__FILE__, __LINE__, "not listed: " + std::to_string(a));
    std::printf("HdUi_SpellBookBytes: %d patches\n", int(listed.size()) - 1);
    CHECK_EQ(bad, 0);
}

TEST(HdUi_SpellBookHook) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    using namespace h3::ui::screens;
    // The widgets the hook moves (and the background it resizes) plus a few it leaves, at the original's places.
    const std::vector<int> ids = {SpellbookWindow::kBackground,   SpellbookWindow::kSchoolTabs,
                                  SpellbookWindow::kAirSchool,    SpellbookWindow::kAirSchool + 1,
                                  SpellbookWindow::kAirSchool + 2, SpellbookWindow::kAirSchool + 3,
                                  SpellbookWindow::kAllSchool,    SpellbookWindow::kCombatSpells,
                                  SpellbookWindow::kAdventureSpells, SpellbookWindow::kSpellPoints,
                                  SpellbookWindow::kPreviousPage, SpellbookWindow::kNextPage,
                                  SpellbookWindow::kSchoolHeading, SpellbookWindow::kCancel,
                                  SpellbookWindow::kRollover,     SpellbookWindow::kHdSpell0};
    const uint32_t dx = uint32_t(*HdVar("HD.Rez.X") - 800) / 2, dy = uint32_t(*HdVar("HD.Rez.Y") - 600) / 2;
    // The window's type: 0x1e on a screen of at least 817 x 617 (room for the frame and the shadow), else 2.
    const uint32_t type0 = *HdVar("HD.Rez.X") >= 817 && *HdVar("HD.Rez.Y") >= 617 ? 0x1e : 2;
    std::mt19937 rng(0xb2);
    int bad = 0;
    for (int c = 0; c < 20 && bad < 4; ++c) {
        std::vector<std::vector<uint8_t>> widgets(ids.size(), std::vector<uint8_t>(0x40, 0));
        std::vector<uint8_t> window(0x200, 0);
        struct Place {
            int x, y, w, h;
        };
        std::vector<Place> ours(ids.size());
        for (size_t i = 0; i < ids.size(); ++i) {
            uint8_t* wd = widgets[i].data();
            const int16_t id = int16_t(ids[i]);
            const Place p = {int(rng() % 700), int(rng() % 500), int(rng() % 200), int(rng() % 200)};
            ours[i] = p;
            std::memcpy(wd + 0x10, &id, 2);
            const int16_t f[4] = {int16_t(p.x), int16_t(p.y), int16_t(p.w), int16_t(p.h)};
            std::memcpy(wd + 0x18, f, 8);
            uint8_t* next = i + 1 < ids.size() ? widgets[i + 1].data() : nullptr;
            std::memcpy(wd + 8, &next, 4);
        }
        uint8_t* head = widgets[0].data();
        std::memcpy(window.data() + 0x2c, &head, 4);
        const uint32_t type = rng(), x0 = rng() % 100, y0 = rng() % 100;
        std::memcpy(window.data() + 0x10, &type, 4);
        std::memcpy(window.data() + 0x18, &x0, 4);
        std::memcpy(window.data() + 0x1c, &y0, 4);
        void* vtable[16] = {};
        vtable[0x2c / 4] = reinterpret_cast<void*>(&DefaultFunc);
        void* hook[4] = {vtable};
        using Handler = void*(__stdcall*)(void*, void*, uint32_t, uint32_t, uint32_t, uint32_t);
        void* ret = reinterpret_cast<Handler>(HdSod() + kSpellbookCtorHandlerRva)(hook, window.data(), 0, 0, 1, 0);
        if (ret != window.data()) {
            ++bad;
            std::printf("HdUi_SpellBookHook: the handler returned %p\n", ret);
            continue;
        }
        // Ours: SpellbookWindow::HdLayout's rules at 800x600 (type 2, 800 x 600, the background 800 x 600, then the
        // moves in order), the window in the middle of the stand's screen ((0, 0) at 800x600).
        for (size_t i = 0; i < ids.size(); ++i)
            if (ids[i] == SpellbookWindow::kBackground) ours[i].w = 800, ours[i].h = 600;
        const SpellbookMove* moves = SpellbookHdMoves();
        for (int m = 0; m < kSpellbookHdMoveCount; ++m)
            for (size_t i = 0; i < ids.size(); ++i)
                if (ids[i] == moves[m].id) {
                    ours[i].x = moves[m].x, ours[i].y = moves[m].y;
                    break;
                }
        uint32_t wf[5];
        std::memcpy(&wf[0], window.data() + 0x10, 4);
        std::memcpy(&wf[1], window.data() + 0x18, 16);
        if (wf[0] != type0 || wf[1] != dx || wf[2] != dy || wf[3] != 800 || wf[4] != 600) {
            ++bad;
            std::printf("HdUi_SpellBookHook: the window type %u at (%u, %u) %u x %u\n", wf[0], wf[1], wf[2], wf[3], wf[4]);
        }
        for (size_t i = 0; i < ids.size(); ++i) {
            int16_t f[4];
            std::memcpy(f, widgets[i].data() + 0x18, 8);
            if (f[0] != ours[i].x || f[1] != ours[i].y || f[2] != ours[i].w || f[3] != ours[i].h) {
                ++bad;
                std::printf("HdUi_SpellBookHook: widget %d image (%d, %d) %d x %d ours (%d, %d) %d x %d\n", ids[i],
                            f[0], f[1], f[2], f[3], ours[i].x, ours[i].y, ours[i].w, ours[i].h);
            }
        }
    }
    CHECK(bad == 0);
}

// Block B0 part 3: HD.TE's TBottomViewResourceMessage constructor HiHook (0x450ef0 -> HD_SOD 0x010b20a0,
// __stdcall(hook, this, parent, res, quantity, message), RET 0x18) called on the stand with every image callee it
// reaches trapped (method 2: the state it leaves): the original constructor is a stub that records its arguments and
// gives the three widgets HD reads (0x834 the message, 0x837 the icon, 0x836 the amount) at random places; GetItem
// returns them, GetFont / GetSprite answer stand-in resources (a table of sprite sizes), the widget constructors
// record their arguments and fill the stand-ins, sendMessage records the cleared flags, the vector insert and
// TSubWindow::addWidget record (addWidget moves by the view's origin as the original does). HD's two icon records
// (HD_SOD 0x01119d54 / 0x01119d4c) are set per case and restored. Ours: ui::advmap::HdStatusLayout over the same input.
namespace {
constexpr uint32_t kStatusHandlerRva = 0xb20a0;
constexpr uint32_t kHdIconRecordRva[2] = {0x119d54, 0x119d4c};
// ENG callees of the handler.
constexpr uint32_t kGetItem = 0x5ff5b0, kSendMessage = 0x5fed80, kGetFont = 0x55bd10, kGetSprite = 0x55c9c0,
                   kIconCtor = 0x4ea800, kTextCtor = 0x5bc6a0, kVectorInsert = 0x5fe2d0, kSubAddWidget = 0x5aa7b0,
                   kStringAssign = 0x404180;

struct FakeResource {  // +0 vtable (slot 1: dispose), the font's name at +4, the sprite's size at +0x30 / +0x34
    void** vt = nullptr;
    char name[0x2c] = {};
    int32_t width = 0, height = 0;
};
static_assert(offsetof(FakeResource, width) == 0x30, "sprite width at +0x30");

struct StatusCase {
    int x, y, w, h, type, value;
    h3::ui::advmap::HdStatusIconRecord icons[2];
    h3::ui::advmap::HdStatusWidget text, icon, quantity;
    std::map<std::string, std::pair<int, int>> sprites;
};

std::string WidgetDiff(const char* what, const h3::ui::advmap::HdStatusWidget& a, const h3::ui::advmap::HdStatusWidget& b) {
    char buf[512];
    std::string d;
    if (a.x != b.x || a.y != b.y || a.width != b.width || a.height != b.height) {
        std::snprintf(buf, sizeof buf, "%s rect image (%d,%d,%d,%d) ours (%d,%d,%d,%d); ", what, a.x, a.y, a.width, a.height,
                      b.x, b.y, b.width, b.height);
        d += buf;
    }
    if (a.cleared != b.cleared) d += std::string(what) + " cleared " + std::to_string(a.cleared) + "/" + std::to_string(b.cleared) + "; ";
    if (a.fontSet != b.fontSet || (a.fontSet && _stricmp(a.font.c_str(), b.font.c_str())))
        d += std::string(what) + " font " + a.font + "/" + b.font + "; ";
    if (a.justifySet != b.justifySet || (a.justifySet && a.justify != b.justify))
        d += std::string(what) + " justify " + std::to_string(a.justify) + "/" + std::to_string(b.justify) + "; ";
    if (a.textSet != b.textSet || (a.textSet && a.text != b.text))
        d += std::string(what) + " text '" + a.text + "'/'" + b.text + "'; ";
    if (a.spriteSet != b.spriteSet || (a.spriteSet && (a.sprite != b.sprite || a.frame != b.frame)))
        d += std::string(what) + " sprite " + a.sprite + ":" + std::to_string(a.frame) + "/" + b.sprite + ":" +
             std::to_string(b.frame) + "; ";
    return d;
}

std::string RunStatusCase(const StatusCase& c) {
    using namespace h3::ui::advmap;
    calltrap::Traps traps;
    std::vector<std::string> log;
    std::vector<std::unique_ptr<FakeResource>> resources;
    void* disposeThunk = traps.Thunk(0, calltrap::Conv::Callee, [&log](const calltrap::Call& k) {
        log.push_back("dispose " + std::string(reinterpret_cast<FakeResource*>(uintptr_t(k.ecx))->name));
        return 0u;
    });
    static void* resourceVt[4];
    resourceVt[1] = disposeThunk;
    auto font = [&](const char* name) {
        auto r = std::make_unique<FakeResource>();
        r->vt = resourceVt;
        strncpy_s(r->name, name, _TRUNCATE);
        resources.push_back(std::move(r));
        return resources.back().get();
    };
    auto sprite = [&](const char* name) -> FakeResource* {
        if (!name) return nullptr;
        const auto it = c.sprites.find(name);
        if (it == c.sprites.end()) return nullptr;
        FakeResource* r = font(name);
        r->width = it->second.first, r->height = it->second.second;
        return r;
    };
    // the three widgets of the original constructor
    struct FakeWidget {
        uint8_t raw[0x60] = {};
    };
    FakeWidget widgets[3];
    void* setTextThunk = traps.Thunk(1, calltrap::Conv::Callee, [&log](const calltrap::Call& k) {
        const int16_t id = *reinterpret_cast<int16_t*>(uintptr_t(k.ecx) + 0x10);
        const char* t = reinterpret_cast<const char*>(uintptr_t(k.A(0)));
        log.push_back("settext " + std::to_string(id) + " " + (t ? t : "(null)"));
        return 0u;
    });
    static void* widgetVt[16];
    widgetVt[0x34 / 4] = setTextThunk;
    const int ids[3] = {0x834, 0x837, 0x836};
    const HdStatusWidget* starts[3] = {&c.text, &c.icon, &c.quantity};
    FakeResource* startFont[3] = {font("smalfont.fnt"), nullptr, font("smalfont.fnt")};
    FakeResource* startSprite = font("resour82.def");
    for (int k = 0; k < 3; ++k) {
        uint8_t* w = widgets[k].raw;
        void** vt = widgetVt;
        std::memcpy(w, &vt, 4);
        const int16_t f[5] = {int16_t(ids[k]), 0, 0, 0, 0};
        std::memcpy(w + 0x10, f, 2);
        const int16_t r[4] = {starts[k]->x, starts[k]->y, starts[k]->width, starts[k]->height};
        std::memcpy(w + 0x18, r, 8);
        if (k == 1) {
            std::memcpy(w + 0x30, &startSprite, 4);
        } else {
            std::memcpy(w + 0x40, &startFont[k], 4);
            const int32_t color = k == 0 ? 4 : 1;
            std::memcpy(w + 0x4c, &color, 4);
        }
    }
    // the view (TSubWindow: +4 x, +8 y, +0xc w, +0x10 h, +0x14 the widget vector) and a parent sentinel
    alignas(4) uint8_t view[0x40] = {};
    const int32_t vr[4] = {c.x, c.y, c.w, c.h};
    std::memcpy(view + 4, vr, 16);
    alignas(4) uint8_t parent[0x40] = {};
    int ctorRes = -100, ctorQty = -100;
    void* ctorThunk = traps.Thunk(4, calltrap::Conv::Callee, [&](const calltrap::Call& k) {
        ctorRes = k.I(1), ctorQty = k.I(2);
        if (k.ecx != uint32_t(uintptr_t(view)) || k.A(0) != uint32_t(uintptr_t(parent))) log.push_back("ctor: wrong this / parent");
        return k.ecx;
    });
    void* getDefault = traps.Thunk(1, calltrap::Conv::Callee, [ctorThunk](const calltrap::Call&) {
        return uint32_t(uintptr_t(ctorThunk));
    });
    static void* hookVt[16];
    hookVt[0x2c / 4] = getDefault;
    void* hook[4] = {hookVt};
    traps.Add(kGetItem, 1, calltrap::Conv::Callee, [&](const calltrap::Call& k) -> uint32_t {
        if (k.ecx != uint32_t(uintptr_t(parent))) log.push_back("getitem: not the parent");
        for (int i = 0; i < 3; ++i)
            if (k.I(0) == ids[i]) return uint32_t(uintptr_t(widgets[i].raw));
        log.push_back("getitem " + std::to_string(k.I(0)));
        return 0;
    });
    std::map<uintptr_t, uint16_t> cleared;
    traps.Add(kSendMessage, 2, calltrap::Conv::Callee, [&](const calltrap::Call& k) -> uint32_t {
        if (k.I(0) == 6)
            cleared[k.ecx] |= uint16_t(k.A(1));
        else
            log.push_back("sendmessage " + std::to_string(k.I(0)));
        return 1;
    });
    traps.Add(kGetFont, 0, calltrap::Conv::Callee, [&](const calltrap::Call& k) {
        return uint32_t(uintptr_t(font(reinterpret_cast<const char*>(uintptr_t(k.ecx)))));
    });
    traps.Add(kGetSprite, 0, calltrap::Conv::Callee, [&](const calltrap::Call& k) {
        return uint32_t(uintptr_t(sprite(reinterpret_cast<const char*>(uintptr_t(k.ecx)))));
    });
    struct Made {
        uint8_t* w;
        std::vector<uint32_t> args;
        std::string image;  // the icon's sprite name or the text's font
        std::string text;
        bool textNull = true;
    };
    std::vector<Made> made;
    traps.Add(kIconCtor, 11, calltrap::Conv::Callee, [&](const calltrap::Call& k) {
        uint8_t* w = reinterpret_cast<uint8_t*>(uintptr_t(k.ecx));
        std::memset(w, 0, 0x48);
        const int16_t r[4] = {int16_t(k.I(0)), int16_t(k.I(1)), int16_t(k.I(2)), int16_t(k.I(3))};
        std::memcpy(w + 0x18, r, 8);
        const int16_t id = int16_t(k.I(4));
        std::memcpy(w + 0x10, &id, 2);
        const char* name = reinterpret_cast<const char*>(uintptr_t(k.A(5)));
        FakeResource* s = sprite(name);
        std::memcpy(w + 0x30, &s, 4);
        std::memcpy(w + 0x34, &k.args[6], 4);
        Made m{w, std::vector<uint32_t>(k.args, k.args + 11), name ? name : "(null)", "", true};
        made.push_back(m);
        return k.ecx;
    });
    traps.Add(kTextCtor, 11, calltrap::Conv::Callee, [&](const calltrap::Call& k) {
        uint8_t* w = reinterpret_cast<uint8_t*>(uintptr_t(k.ecx));
        std::memset(w, 0, 0x50);
        const int16_t r[4] = {int16_t(k.I(0)), int16_t(k.I(1)), int16_t(k.I(2)), int16_t(k.I(3))};
        std::memcpy(w + 0x18, r, 8);
        const int16_t id = int16_t(k.I(7));
        std::memcpy(w + 0x10, &id, 2);
        const char* t = reinterpret_cast<const char*>(uintptr_t(k.A(4)));
        const char* f = reinterpret_cast<const char*>(uintptr_t(k.A(5)));
        Made m{w, std::vector<uint32_t>(k.args, k.args + 11), f ? f : "(null)", t ? t : "", t == nullptr};
        made.push_back(m);
        return k.ecx;
    });
    traps.Add(kVectorInsert, 3, calltrap::Conv::Callee, [&](const calltrap::Call& k) {
        if (k.ecx != uint32_t(uintptr_t(view)) + 0x14) log.push_back("insert: not the view's vector");
        return 0u;
    });
    traps.Add(kSubAddWidget, 2, calltrap::Conv::Callee, [&](const calltrap::Call& k) {
        uint8_t* w = reinterpret_cast<uint8_t*>(uintptr_t(k.A(0)));
        int16_t x, y;
        std::memcpy(&x, w + 0x18, 2), std::memcpy(&y, w + 0x1a, 2);
        x = int16_t(x + int16_t(c.x)), y = int16_t(y + int16_t(c.y));
        std::memcpy(w + 0x18, &x, 2), std::memcpy(w + 0x1a, &y, 2);
        if (k.I(1) != -1) log.push_back("addwidget priority " + std::to_string(k.I(1)));
        return 0u;
    });
    bool filled = false;
    static char kSpace[] = " ";
    traps.Add(kStringAssign, 2, calltrap::Conv::Callee, [&](const calltrap::Call& k) {
        uint8_t* s = reinterpret_cast<uint8_t*>(uintptr_t(k.ecx));
        const char* p = reinterpret_cast<const char*>(uintptr_t(k.A(0)));
        filled = std::string(p, k.A(1)) == " ";
        char* sp = kSpace;
        std::memcpy(s + 4, &sp, 4);
        const uint32_t one = 1;
        std::memcpy(s + 8, &one, 4);
        return k.ecx;
    });
    // HD's records
    uint8_t* recs[2];
    uint8_t saved[2][0x4c];
    std::string names[2], captions[2];
    for (int k = 0; k < 2; ++k) {
        recs[k] = *reinterpret_cast<uint8_t**>(HdSod() + kHdIconRecordRva[k]);
        std::memcpy(saved[k], recs[k], 0x4c);
        const HdStatusIconRecord& r = c.icons[k];
        names[k] = r.def, captions[k] = r.caption;
        const int32_t type = r.type, q = -1, frame = r.frame;
        std::memcpy(recs[k], &type, 4), std::memcpy(recs[k] + 4, &q, 4), std::memcpy(recs[k] + 0x28, &frame, 4);
        const char* np = r.defNull ? nullptr : names[k].c_str();
        const char* cp = r.captionNull ? nullptr : captions[k].c_str();
        const uint32_t nl = np ? uint32_t(names[k].size()) : 0, cl = cp ? uint32_t(captions[k].size()) : 0;
        std::memcpy(recs[k] + 0xc, &np, 4), std::memcpy(recs[k] + 0x10, &nl, 4);
        std::memcpy(recs[k] + 0x1c, &cp, 4), std::memcpy(recs[k] + 0x20, &cl, 4);
    }
    using Handler = void(__stdcall*)(void*, void*, void*, int32_t, int32_t, const void*);
    static const char kMsg[] = "message";
    reinterpret_cast<Handler>(HdSod() + kStatusHandlerRva)(hook, view, parent, c.type, c.value, kMsg);
    for (int k = 0; k < 2; ++k) std::memcpy(recs[k], saved[k], 0x4c);

    // HD's end state in our words
    HdStatusLayoutResult image;
    image.hd = !(c.type >= 0 && c.type <= 6);
    image.fillCaption = filled;
    HdStatusWidget* outs[3] = {&image.text, &image.icon, &image.quantity};
    for (int k = 0; k < 3; ++k) {
        const uint8_t* w = widgets[k].raw;
        HdStatusWidget& o = *outs[k];
        int16_t r[4];
        std::memcpy(r, w + 0x18, 8);
        o.x = r[0], o.y = r[1], o.width = r[2], o.height = r[3];
        o.cleared = cleared.count(uintptr_t(w)) ? cleared[uintptr_t(w)] : 0;
        if (k == 1) {
            FakeResource* s;
            std::memcpy(&s, w + 0x30, 4);
            if (s != startSprite) {
                o.spriteSet = true;
                o.sprite = s ? s->name : "(null)";
                std::memcpy(&o.frame, w + 0x34, 4);
            }
        } else {
            FakeResource* f;
            std::memcpy(&f, w + 0x40, 4);
            if (f != startFont[k]) o.fontSet = true, o.font = f ? f->name : "(null)";
            int32_t justify;
            std::memcpy(&justify, w + 0x4c, 4);
            if (justify != (k == 0 ? 4 : 1)) o.justifySet = true, o.justify = uint32_t(justify);
        }
    }
    for (const std::string& l : log)
        if (l.rfind("settext ", 0) == 0) {
            const int id = std::atoi(l.c_str() + 8);
            const std::string t = l.substr(l.find(' ', 8) + 1);
            for (int k = 0; k < 3; ++k)
                if (id == ids[k]) outs[k]->textSet = true, outs[k]->text = t;
        }
    std::string bad;
    for (const std::string& l : log)
        if (l.rfind("settext ", 0) && l.rfind("dispose ", 0)) bad += l + "; ";
    // the original constructor's arguments: res 0, quantity 0 for HD's types, else the call's
    const int wantRes = image.hd ? 0 : c.type, wantQty = image.hd ? 0 : c.value;
    if (ctorRes != wantRes || ctorQty != wantQty)
        bad += "ctor (" + std::to_string(ctorRes) + ", " + std::to_string(ctorQty) + "); ";
    if (made.size() == 2) {
        image.second = true;
        const Made& j = made[0];
        const Made& t = made[1];
        // the constructors' fixed arguments
        const std::vector<uint32_t> jf = {0, 0, 0, 0, uint32_t(kHdStatusSecondIconId)};
        if (!std::equal(jf.begin(), jf.end(), j.args.begin()) || j.args[7] != 0 || j.args[8] != 0 || j.args[9] != 0 ||
            j.args[10] != 0x10)
            bad += "icon ctor args; ";
        if (t.args[0] != 0 || t.args[1] != 0 || t.args[2] != 1 || t.args[3] != 1 || t.args[6] != 1 ||
            t.args[7] != uint32_t(kHdStatusSecondTextId) || t.args[8] != 1 || t.args[9] != 0 || t.args[10] != 0)
            bad += "text ctor args; ";
        image.secondSprite = j.image, image.secondFrame = int32_t(j.args[6]);
        image.secondFont = t.image, image.secondCaption = t.text, image.secondCaptionNull = t.textNull;
        auto rect = [](const uint8_t* w, HdStatusWidget& o) {
            int16_t r[4];
            std::memcpy(r, w + 0x18, 8);
            o.x = r[0], o.y = r[1], o.width = r[2], o.height = r[3];
        };
        rect(j.w, image.secondIcon);
        rect(t.w, image.secondText);
        image.secondIcon.cleared = cleared.count(uintptr_t(j.w)) ? cleared[uintptr_t(j.w)] : 0;
        image.secondText.cleared = cleared.count(uintptr_t(t.w)) ? cleared[uintptr_t(t.w)] : 0;
    } else if (!made.empty()) {
        bad += "made " + std::to_string(made.size()) + " widgets; ";
    }

    HdStatusInput in;
    in.x = c.x, in.y = c.y, in.width = c.w, in.height = c.h, in.type = c.type;
    in.icons[0] = c.icons[0], in.icons[1] = c.icons[1];
    in.text = c.text, in.icon = c.icon, in.quantity = c.quantity;
    in.spriteSize = [&c](const std::string& n, int& w, int& h) {
        const auto it = c.sprites.find(n);
        if (it == c.sprites.end()) return false;
        w = it->second.first, h = it->second.second;
        return true;
    };
    const HdStatusLayoutResult ours = HdStatusLayout(in);
    if (ours.refused) bad += "ours refused; ";
    if (ours.hd != image.hd) bad += "hd; ";
    if (image.hd) {
        if (ours.fillCaption != image.fillCaption) bad += "fill caption; ";
        bad += WidgetDiff("text", image.text, ours.text);
        bad += WidgetDiff("icon", image.icon, ours.icon);
        bad += WidgetDiff("quantity", image.quantity, ours.quantity);
        if (ours.second != image.second) bad += "second; ";
        if (image.second && ours.second) {
            if (image.secondSprite != ours.secondSprite || image.secondFrame != ours.secondFrame) bad += "second sprite; ";
            if (_stricmp(image.secondFont.c_str(), ours.secondFont.c_str()) || image.secondCaption != ours.secondCaption ||
                image.secondCaptionNull != ours.secondCaptionNull)
                bad += "second text '" + image.secondCaption + "' / '" + ours.secondCaption + "'; ";
            bad += WidgetDiff("secondIcon", image.secondIcon, ours.secondIcon);
            bad += WidgetDiff("secondText", image.secondText, ours.secondText);
        }
    }
    return bad;
}
}  // namespace

TEST(HdUi_StatusLayout) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    using namespace h3::ui::advmap;
    std::mt19937 rng(0xb03);
    const int types[] = {-1, 1000, 0x3f0, 0x7d9, 7, 99, -2, 0, 3, 6};
    const char* defs[] = {"pskill.def", "resour82.def", "artifact.def", "spellScr.def"};
    const char* captions[] = {"", "+12", "Wood", "a longer caption for the line"};
    int n = 0, bad = 0;
    for (int t = 0; t < int(sizeof types / sizeof *types); ++t)
        for (int rep = 0; rep < 24 && bad < 6; ++rep) {
            StatusCase c;
            c.x = int(rng() % 900), c.y = int(rng() % 700), c.w = 100 + int(rng() % 200), c.h = 100 + int(rng() % 200);
            c.type = types[t], c.value = int(rng() % 1000) - 10;
            for (const char* d : defs) c.sprites[d] = {1 + int(rng() % 120), 1 + int(rng() % 120)};
            for (int k = 0; k < 2; ++k) {
                HdStatusIconRecord& r = c.icons[k];
                r.type = k == 1 && rng() % 2 ? -1 : int(rng() % 30);
                r.defNull = false;
                r.def = defs[rng() % 4];
                r.captionNull = rng() % 4 == 0;
                r.caption = r.captionNull ? "" : captions[rng() % 4];
                r.frame = int(rng() % 40) - 1;
            }
            auto rect = [&](HdStatusWidget& w) {
                w.x = int16_t(rng() % 1000), w.y = int16_t(rng() % 800), w.width = int16_t(rng() % 200),
                w.height = int16_t(rng() % 200);
            };
            rect(c.text), rect(c.icon), rect(c.quantity);
            const std::string d = RunStatusCase(c);
            ++n;
            if (!d.empty()) {
                ++bad;
                std::printf("HdUi_StatusLayout: type %d case %d: %s\n", c.type, rep, d.c_str());
            }
        }
    std::printf("HdUi_StatusLayout: %d cases\n", n);
    CHECK(bad == 0);
}

// Block B0 part 3: HD.TE's system options check box. The code patch 0x5b2dd5 (`mov edx, text`: the last label), the
// constructor HiHook's handler (0x5b1aa0 -> HD_SOD 0x010b3200, __stdcall(hook, this)) and the handler HiHook's
// (0x5b3450 -> HD_SOD 0x010b3260, __stdcall(hook, this, msg)) called on stand-ins with the image's callees and HD's
// ini writes trapped, HD.UI.AdvMgr.SkipMapMsgs 0 and 1, HD.Language "#ru" and not: the label, the box's frame, the
// click's variable / ini key / frame / redraw / return, the right click's popup (text and normalDialog's arguments)
// and the other messages passed to the original, against ours' rules (ui/screens/system_options.cpp: the same texts,
// frame = skipMapMessages ^ 1; ours writes the option's row instead of HD's ini key). Diff_MapSystemOptionsHdBox
// checks that our window follows these rules.
namespace {
constexpr uint32_t kBoxCtorRva = 0xb3200, kBoxHandlerRva = 0xb3260;
constexpr uint32_t kIniBeginRva = 0x6f90, kIniSetRva = 0x7c20, kIniEndRva = 0x7130;
constexpr uint32_t kLabelPatch = 0x5b2dd5, kNormalDialog = 0x4f6c00;
}  // namespace

TEST(HdUi_ObjectMessagesBox) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    using namespace h3::ui::screens;
    int32_t* skipVar = HdVar("HD.UI.AdvMgr.SkipMapMsgs");
    int32_t* langVar = HdVar("HD.Language");
    if (!skipVar || !langVar) {
        test::Fail(__FILE__, __LINE__, "HD's variables");
        return;
    }
    const int32_t savedSkip = *skipVar, savedLang = *langVar;
    int bad = 0;
    auto fail = [&](const std::string& what) {
        ++bad;
        std::printf("HdUi_ObjectMessagesBox: %s\n", what.c_str());
    };
    // the label, as the installer patched it for the stand's language
    {
        const char* lang = reinterpret_cast<const char*>(uintptr_t(*langVar));
        const bool ru = lang && _strnicmp(lang, "#ru", 3) == 0;
        // HD's asm patch "mov edx, %d" lands as a jump to the assembled instruction (the patcher's LoHook entry)
        const uint8_t* code = reinterpret_cast<const uint8_t*>(uintptr_t(kLabelPatch));
        if (code[0] == 0xe9) {
            int32_t rel;
            std::memcpy(&rel, code + 1, 4);
            code = code + 5 + rel;
        }
        // the patcher's assembler may encode it as BA imm32 or C7 C2 imm32
        const uint8_t* imm = code[0] == 0xba ? code + 1 : code[0] == 0xc7 && code[1] == 0xc2 ? code + 2 : nullptr;
        if (!imm) {
            char b[64];
            std::snprintf(b, sizeof b, "0x5b2dd5 does not reach mov edx, imm32: %02x %02x", code[0], code[1]);
            fail(b);
        } else {
            uint32_t text;
            std::memcpy(&text, imm, 4);
            const char* label = reinterpret_cast<const char*>(uintptr_t(text));
            if (std::strcmp(label, HdObjectMessagesLabel(ru))) fail(std::string("label '") + label + "'");
        }
    }
    static char kRu[] = "#ru", kEn[] = "#en";
    // HD_SOD's code is not writable: the three ini functions' entries are made so for their traps.
    const uint32_t iniRvas[3] = {kIniBeginRva, kIniSetRva, kIniEndRva};
    DWORD oldProtect[3] = {};
    for (int k = 0; k < 3; ++k) VirtualProtect(HdSod() + iniRvas[k], 16, PAGE_EXECUTE_READWRITE, &oldProtect[k]);
    for (int skip = 0; skip <= 1; ++skip)
        for (int ru = 0; ru <= 1; ++ru) {
            calltrap::Traps traps;
            std::vector<std::string> log;
            alignas(4) uint8_t box[0x50] = {};
            const int16_t id = SystemOptionsWindow::kAnimateSpellbook;
            std::memcpy(box + 0x10, &id, 2);
            alignas(4) uint8_t window[0x60] = {};
            void* drawThunk = traps.Thunk(3, calltrap::Conv::Callee, [&log](const calltrap::Call& k) {
                char b[64];
                std::snprintf(b, sizeof b, "draw %u %08x %08x", k.A(0), k.A(1), k.A(2));
                log.push_back(b);
                return 0u;
            });
            static void* windowVt[16];
            windowVt[5] = drawThunk;
            void** wv = windowVt;
            std::memcpy(window, &wv, 4);
            int originals = 0;
            void* ctorStub = traps.Thunk(0, calltrap::Conv::Callee, [&](const calltrap::Call&) {
                ++originals;
                return 0u;
            });
            void* handlerStub = traps.Thunk(1, calltrap::Conv::Callee, [&](const calltrap::Call&) {
                ++originals;
                return 77u;
            });
            void* current = ctorStub;
            void* getDefault = traps.Thunk(1, calltrap::Conv::Callee, [&current](const calltrap::Call&) {
                return uint32_t(uintptr_t(current));
            });
            static void* hookVt[16];
            hookVt[0x2c / 4] = getDefault;
            void* hook[4] = {hookVt};
            traps.Add(kGetItem, 1, calltrap::Conv::Callee, [&](const calltrap::Call& k) -> uint32_t {
                if (k.ecx != uint32_t(uintptr_t(window)) || k.I(0) != id) log.push_back("getitem " + std::to_string(k.I(0)));
                return uint32_t(uintptr_t(box));
            });
            traps.Add(kSendMessage, 2, calltrap::Conv::Callee, [&](const calltrap::Call& k) {
                log.push_back("send " + std::to_string(k.I(0)) + " " + std::to_string(k.I(1)) +
                              (k.ecx == uint32_t(uintptr_t(box)) ? "" : " (not the box)"));
                return 1u;
            });
            traps.Add(uint32_t(uintptr_t(HdSod() + kIniBeginRva)), 2, calltrap::Conv::Callee, [&log](const calltrap::Call&) {
                log.push_back("ini begin");
                return 0u;
            });
            traps.Add(uint32_t(uintptr_t(HdSod() + kIniSetRva)), 3, calltrap::Conv::Callee, [&log](const calltrap::Call& k) {
                log.push_back("ini " + std::string(reinterpret_cast<const char*>(uintptr_t(k.A(0)))) + " " +
                              std::to_string(k.I(1)) + " " + std::to_string(k.I(2)));
                return 0u;
            });
            traps.Add(uint32_t(uintptr_t(HdSod() + kIniEndRva)), 2, calltrap::Conv::Callee, [&log](const calltrap::Call&) {
                log.push_back("ini end");
                return 0u;
            });
            NormalDialogArgs popup;
            int popups = 0;
            traps.Add(kNormalDialog, 10, calltrap::Conv::Callee, [&](const calltrap::Call& k) {
                ++popups;
                popup.text = reinterpret_cast<const char*>(uintptr_t(k.ecx));
                popup.type = int32_t(k.edx);
                popup.x = k.I(0), popup.y = k.I(1), popup.res1 = k.I(2), popup.extra1 = k.I(3), popup.res2 = k.I(4);
                popup.extra2 = k.I(5), popup.special = k.I(6), popup.timeout = k.I(7), popup.res3 = k.I(8);
                popup.extra3 = k.I(9);
                return 0u;
            });
            alignas(4) uint8_t wm[0x80] = {};
            const uint32_t savedWm = At<uint32_t>(kWindowManager);
            At<uint32_t>(kWindowManager) = uint32_t(uintptr_t(wm));
            *skipVar = skip;
            *langVar = int32_t(uintptr_t(ru ? kRu : kEn));
            const std::string tag = "skip " + std::to_string(skip) + " ru " + std::to_string(ru) + ": ";
            // the constructor: the original, then the box's frame
            using Ctor = void*(__stdcall*)(void*, void*);
            void* ret = reinterpret_cast<Ctor>(HdSod() + kBoxCtorRva)(hook, window);
            const std::string wantCtor = "send 4 " + std::to_string(skip ^ 1);  // ours: skipMapMessages ? 0 : 1
            if (ret != window || originals != 1 || log.size() != 1 || log[0] != wantCtor)
                fail(tag + "ctor: " + (log.empty() ? std::string("(nothing)") : log[0]));
            // the click
            log.clear(), originals = 0, current = handlerStub;
            using Handler = int32_t(__stdcall*)(void*, void*, int32_t*);
            int32_t msg[8] = {0x200, 13, id, 0, 0, 0, 0, 0};
            int32_t r = reinterpret_cast<Handler>(HdSod() + kBoxHandlerRva)(hook, window, msg);
            const int now = skip ^ 1;
            const std::vector<std::string> wantClick = {"ini begin", "ini UI.AdvMgr.SkipMapMsgs 0 " + std::to_string(now),
                                                        "ini end", "send 4 " + std::to_string(now ^ 1),
                                                        "draw 1 ffff0001 0000ffff"};
            if (r != h3::ui::kConsume || originals != 0 || *skipVar != now || log != wantClick) {
                std::string l;
                for (const std::string& s : log) l += s + "; ";
                fail(tag + "click: return " + std::to_string(r) + " var " + std::to_string(*skipVar) + " " + l);
            }
            // the right click
            log.clear();
            std::memset(wm, 0, sizeof wm);
            msg[1] = 14;
            r = reinterpret_cast<Handler>(HdSod() + kBoxHandlerRva)(hook, window, msg);
            NormalDialogArgs want;
            want.text = HdObjectMessagesPopup(ru != 0);
            want.type = h3::ui::kMbPopup;
            int32_t ret38;
            std::memcpy(&ret38, wm + 0x38, 4);
            if (r != h3::ui::kConsume || originals != 0 || popups != 1 || !(popup == want) || ret38 != -1 || !log.empty())
                fail(tag + "right click: text '" + popup.text + "' type " + std::to_string(popup.type));
            // the other messages: the original's
            const int32_t others[][3] = {{0x200, 13, id - 1}, {0x200, 12, id}, {0x200, 2, id}, {0x100, 13, id}};
            for (const auto& o : others) {
                originals = 0;
                int32_t m[8] = {o[0], o[1], o[2], 0, 0, 0, 0, 0};
                const int32_t before = *skipVar;
                r = reinterpret_cast<Handler>(HdSod() + kBoxHandlerRva)(hook, window, m);
                if (r != 77 || originals != 1 || *skipVar != before || popups != 1)
                    fail(tag + "message " + std::to_string(o[0]) + "," + std::to_string(o[1]) + "," + std::to_string(o[2]));
            }
            At<uint32_t>(kWindowManager) = savedWm;
        }
    for (int k = 0; k < 3; ++k) {
        DWORD unused;
        VirtualProtect(HdSod() + iniRvas[k], 16, oldProtect[k], &unused);
    }
    *skipVar = savedSkip, *langVar = savedLang;
    CHECK(bad == 0);
}

// SoD_SP's SpellDetails (block B2 part 2): the image's getSpellDescription (ENG 0x59bda0) with only SoD_SP's two LoHooks
// of the option (0x59bfbe -> SoD_SP+0xaa10, 0x59c002 -> SoD_SP+0xace0) against ours (SpellDescriptionOf), for random
// heroes (spell power -3..110, the four school skills and Sorcery, the heroes with Fire Wall's and Magic Arrow's
// specialty among them), every spell, magic ground or not, the right click's text and the hover line, the option on and
// off (SoD_SP's option byte and ours). SoD_SP's texts are read from the pack and checked against our language files.
TEST(HdUi_SodSpSpellDetails) {
    uint8_t* pack = reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll"));
    if (!pack) SKIP("SoD_SP.dll not loaded");
    constexpr uint32_t kOptionRva = 0x6669a, kTextsRva = 0x66908, kGetDescription = 0x59bda0, kTerrainAt = 0x6c;
    constexpr int kSpells = 70, kSorcery = 25;
    hd::OriginalWith original({0x59bfbe, 0x59c002});
    scrstand::Screens s;
    if (!s.Ok()) SKIP("no game data");
    // SoD_SP's 12 texts (std::string of its CRT: 16 bytes in place or a pointer, size +0x10, capacity +0x14).
    using h3::ui::screens::SodSpSpellTexts;
    SodSpSpellTexts theirs;
    std::string* fields[] = {&theirs.elementals, &theirs.cure, &theirs.hypnotize, &theirs.resurrection,
                             &theirs.visions, &theirs.flyWaterWalk, &theirs.increase, &theirs.reduce,
                             &theirs.reduceByPercentage, &theirs.dimensionDoorTownPortal, &theirs.sacrifice,
                             &theirs.fireShield};
    static const char* const kKeys[] = {"elementals", "cure",     "hypnotize", "resurrection", "visions",
                                        "flyWaterWalk", "increase", "reduce", "reduceByPercentage",
                                        "dimensionDoorTownPortal", "sacrifice", "fireShield"};
    auto& texts = h3::content::Texts();
    const std::string language = texts.Language(), gameLanguage = texts.GameLanguage();
    char exe[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, exe, MAX_PATH);  // <checkout>/build/<configuration>/tests/h3_hdstand.exe
    std::string folder = exe;
    for (int up = 0; up < 4; ++up) folder = folder.substr(0, folder.find_last_of("\\/"));
    texts.LoadFolder(h3::content::kCoreOwner, folder + "\\lang");
    bool russian = false;
    for (int k = 0; k < 12; ++k) {
        const uint8_t* e = pack + kTextsRva + 0x18 * k;
        uint32_t size = 0, capacity = 0;
        std::memcpy(&size, e + 0x10, 4), std::memcpy(&capacity, e + 0x14, 4);
        const char* data = capacity > 15 ? *reinterpret_cast<const char* const*>(e) : reinterpret_cast<const char*>(e);
        *fields[k] = std::string(data, size);
        for (char ch : *fields[k]) russian = russian || uint8_t(ch) >= 0x80;
    }
    texts.SetGameLanguage(russian ? "ru" : "en"), texts.SetLanguage(russian ? "ru" : "en");
    int bad = 0;
    for (int k = 0; k < 12; ++k) {
        const std::string mine = h3::content::CoreGameText(std::string("spellbook.sodsp.") + kKeys[k]);
        if (mine != *fields[k] && ++bad <= 4)
            test::Fail(__FILE__, __LINE__, std::string(kKeys[k]) + ": SoD_SP \"" + *fields[k] + "\" ours \"" + mine + "\"");
    }
    texts.SetLanguage(language), texts.SetGameLanguage(gameLanguage);
    const SodSpSpellTexts savedTexts = h3::ui::screens::SodSpSpellText();
    h3::ui::screens::SodSpSpellText() = theirs;
    const h3::mod::Options savedOptions = h3::mod::Current();
    const uint8_t savedOption = pack[kOptionRva];
    // the heroes with a spell specialty in Fire Wall (13) or Magic Arrow (15)
    std::vector<int> specialists;
    const auto& specialties = *s.world.heroTables->specialties;
    for (size_t id = 0; id < specialties.size() && id < size_t(h3::game::kHeroCount); ++id)
        if (specialties[id].type == 3 && (specialties[id].bonusId == 13 || specialties[id].bonusId == 15))
            specialists.push_back(int(id));
    std::mt19937 r(0x59bfbe);
    auto between = [&](int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); };
    int cases = 0, refused = 0, detailed = 0, specialtyCases = 0;
    const int n = test::Cases(3000);
    for (int c = 0; c < n && bad < 8; ++c) {
        const bool on = c % 4 != 0, roll = c % 8 == 1;
        pack[kOptionRva] = on ? 1 : 0;
        h3::mod::Current().sodsp.spellDetails = on;
        const bool specialist = !specialists.empty() && r() % 3 == 0;
        const int id = specialist ? specialists[r() % specialists.size()] : int(r() % uint32_t(h3::game::kHeroCount));
        h3::game::HeroState h;
        h.id = id;
        h.heroClass = s.port.db.heroes[size_t(id)].heroClass;
        for (int8_t& p : h.primarySkill) p = int8_t(between(-3, 110));
        if (r() % 8 == 0) h.primarySkill[2] = int8_t(between(-128, 127));
        for (int k : {14, 15, 16, 17, kSorcery}) h.secSkill[k] = int8_t(r() % 2 ? between(0, 3) : 0);
        h.level = int16_t(between(1, 40));
        // a specialist mostly looks at the spell of the specialty (the doubled / increased damage)
        const int spell = c < kSpells                   ? c
                          : specialist && r() % 2 == 0 ? int(int8_t(specialties[size_t(id)].bonusId))
                                                        : int(r() % kSpells);
        const int terrain = r() % 4 == 0 ? int(r() % 11) : -1;
        s.game.heroes[size_t(id)] = h;
        s.SyncGame();
        std::vector<uint8_t> window(0x100, 0);
        std::memcpy(&window[kTerrainAt], &terrain, 4);
        alignas(4) uint8_t result[16] = {};
        ref::CallThis<void*>(ref::Addr{kGetDescription, 0}, static_cast<void*>(window.data()),
                             static_cast<void*>(result), spell, static_cast<void*>(s.RefHero(id)), roll ? 1u : 0u);
        const char* data = *reinterpret_cast<const char* const*>(result + 4);
        uint32_t size = 0;
        std::memcpy(&size, result + 8, 4);
        const std::string image = data ? std::string(data, size) : std::string();
        s.world.refused = false;
        const std::string mine = h3::ui::screens::SpellDescriptionOf(s.world, h, spell, roll, terrain);
        if (s.world.refused) {
            ++refused;
            continue;
        }
        ++cases;
        detailed += on && !roll && image.size() > s.port.db.spells[size_t(spell)].description[0].size() + 1;
        specialtyCases += on && (spell == 13 || spell == 15) &&
                          std::find(specialists.begin(), specialists.end(), id) != specialists.end();
        if (image != mine && ++bad <= 8)
            test::Fail(__FILE__, __LINE__, "spell " + std::to_string(spell) + " hero " + std::to_string(id) +
                                               " power " + std::to_string(h.primarySkill[2]) + (on ? " on" : " off") +
                                               (roll ? " hover" : "") + ": image \"" + image + "\" ours \"" + mine + "\"");
    }
    pack[kOptionRva] = savedOption;
    h3::mod::Current() = savedOptions;
    h3::ui::screens::SodSpSpellText() = savedTexts;
    std::printf("HdUi_SodSpSpellDetails: %d cases (%d refused), %d with details, %d specialty cases, %d differ (%s texts)\n",
                cases, refused, detailed, specialtyCases, bad, russian ? "Russian" : "English");
    CHECK_EQ(bad, 0);
    CHECK(detailed > 0 && specialtyCases > 0);
}
