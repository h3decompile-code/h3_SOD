// The window system and the standard widgets (h3/ui/window.h, widgets.h, dialog.h; GOG only) on the UI stand
// (ui_stand.h). A random window gets the same random widgets on both sides (borders, colour frames, PCX and 16-bit
// pictures, texts, DEF icons, buttons, text buttons, sliders, edit boxes); then random operations run on both:
// drawing, synthetic mouse and keyboard messages (the drag loops of buttons and sliders read the queued events the
// test posts to both input managers), widget commands, hit tests, focus changes, removals, adding the window to the
// window manager and taking it away. After every operation the screens, the update rectangles, the returned codes and
// rewritten messages, every widget's state, the window's widget chain, the globals (timers, hover latch, left/right
// saves) and the input queues must be equal. A second test runs whole dialogs through doDialog; a third builds the
// dialog frames (TDialogBox, CTextDialog).
#include <algorithm>
#include <cctype>
#include <cstring>
#include <map>
#include <set>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/mod/options.h"
#include "h3/ui/dialog.h"
#include "h3/ui/sprite.h"
#include "h3/ui/widgets.h"
#include "test.h"

using namespace h3::ui;
namespace res = h3::res;
using uistand::RefMessage;

namespace {
namespace g {  // GOG addresses
constexpr uistand::GogAddr kBorder = 0x44ff10, kFrame = 0x450130, kBitmap = 0x4502d0, kBitmap16 = 0x450690;
constexpr uistand::GogAddr kText = 0x5bc280, kBackedText = 0x5bc760, kIcon = 0x4ea720, kButton = 0x455ef0;
constexpr uistand::GogAddr kTextButton = 0x456a50, kSlider = 0x5960d0, kEntry = 0x5ba920, kEntryAutoDraw = 0x5bbac0;
constexpr uistand::GogAddr kScroller = 0x5b9fb0, kScrollerSetText = 0x5ba6e0;
constexpr uistand::GogAddr kWindow = 0x5fe9f0, kWindowEx = 0x5ff640, kAddWidget = 0x5fecb0, kRemoveWidget = 0x5fed60;
constexpr uistand::GogAddr kBroadcast = 0x5fede0, kDrawWindow = 0x5ff020, kFindWidget = 0x5ff3b0, kSetFocus = 0x5ff490;
constexpr uistand::GogAddr kWindowHandler = 0x5ff500;
constexpr uistand::GogAddr kWmMain = 0x602320, kAddWindow = 0x6023b0, kRemoveWindow = 0x6024a0, kDoDialog = 0x602520;
constexpr uistand::GogAddr kDoDialogDraw = 0x6027a0, kCenterWindow = 0x5ff240, kDoQuickView = 0x602a40, kDPlay = 0x69d808;
constexpr uistand::GogAddr kDialogBox = 0x48fdc0, kTextDialog = 0x4907e0, kTextDialogSetup = 0x490820;
// heroWindow::broadcastMessage(id, codeX, codeY, extra), widgetSetStatus(id, status), widgetClearStatus(id, status)
constexpr uistand::GogAddr kBroadcast4 = 0x5fee40, kSetStatus = 0x5feed0, kClearStatus = 0x5fef60;
constexpr uistand::GogAddr kSleepAllWidgets = 0x5ff5b0;  // heroWindow::sleepAllWidgets (uitest11)
constexpr uistand::GogAddr kSliderDraw = 0x596c40;       // slider::draw (the scroller's slider, scroller-flake)
}  // namespace g

template <class T>
T Rd(const uint8_t* p, int off) {
    T v;
    std::memcpy(&v, p + off, sizeof v);
    return v;
}
template <class T>
T RdA(uint32_t a, int off = 0) {
    return Rd<T>(reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(a)), off);
}
std::string RefString(const uint8_t* s) {  // VC6 std::string: {alloc, ptr, len, res}
    const char* p = Rd<const char*>(s, 4);
    const uint32_t n = Rd<uint32_t>(s, 8);
    return p ? std::string(p, n) : std::string();
}

int Between(std::mt19937& rng, int lo, int hi) { return lo + int(rng() % uint32_t(hi - lo + 1)); }

// ---- resource pools ----

struct Pools {
    std::vector<std::string> interfaces;  // DEFs with frames in group 0 (buttons, interface icons)
    std::vector<std::string> sprites;     // any drawable DEF
    std::vector<std::string> creatures;   // creature DEFs with a "wait" frame (group 2)
    // DEFs of the hero (0x44), tileset (0x45), pointer (0x46) and combat hero (0x49) types (iconWidget::draw's arms
    // for them in every style; few in the archive, so the random pool rarely holds one: uitest10)
    std::vector<std::string> special;
    std::vector<std::string> pcx, pcx24, fonts;
    std::vector<std::string> palettes;  // .pal names (kCmdSetPalette)
    std::map<std::string, std::pair<int, int>> size;  // PCX name -> width, height
    std::set<std::string> signedFonts;                  // fonts with negative margins from 0x80 (ASCII texts only)
    int knobH = 0, knobV = 0, knobMaxH = 0, knobMaxV = 0;
};

bool AllFramesValid(const res::Def& d) {
    for (const auto& grp : d.groups)
        for (const res::DefFrame* f : grp.frames)
            if (!f || !res::ValidateDefFrame(*f)) return false;
    return true;
}

// The names both caches hold now, in lower case.
std::set<std::string> CachedNames(uistand::Stand& s) {
    std::set<std::string> names;
    auto add = [&names](std::string low) {
        for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
        names.insert(low);
    };
    for (const ref::RefCacheEntry& e : ref::RefCacheItems()) add(e.key);
    for (const auto& kv : s.cache.Items()) add(kv.first);
    return names;
}

// Whether a frame of the DEF has a name of the set. A DEF's frames are cache items of their own, keyed by the frame's
// name, and 125 names are shared by DEFs with different pictures (ScnrVL.def's with ScnrVict.def's and
// ScnrLoss.def's): a DEF loaded while such a name is cached gets the other DEF's picture (both sides do so, each from
// its own cache).
bool SharesFrameName(const res::Def& d, const std::set<std::string>& names) {
    for (const auto& g : d.groups)
        for (const res::DefFrame* f : g.frames) {
            std::string low = f ? f->Name() : "";
            for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
            if (names.count(low)) return true;
        }
    return false;
}

Pools MakePools(uistand::Stand& s, std::mt19937& rng) {
    Pools p;
    // The pictures the image's cache already holds as the test begins stay out of the pools: an earlier test in the
    // process left them there, used (Diff_TownScreen leaves its town outlines TO*.pcx referenced with another palette
    // in them), and the image would draw that copy against our fresh load. A fresh process holds none of the pools'.
    // The same for ours: the stand's cache lives as long as the process, and a picture an earlier test drew into (a
    // text's background) stays changed there while the image loads it afresh.
    // And for the DEFs one of whose frames has a cached name (SharesFrameName): one side would draw the frame of the
    // DEF an earlier test left, the other its own (Diff_UiDialogLoop's ScnrVL.def button).
    const std::set<std::string> cached = CachedNames(s);
    auto taken = [&cached](const std::string& n) {
        std::string low = n;
        for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
        return cached.count(low) != 0;
    };
    const res::LodArchive& spr = s.lods.Lod(1);
    std::vector<std::string> defs;
    for (const auto& e : spr.Entries()) {
        std::string n(e.name, strnlen(e.name, 16));
        std::string low = n;
        for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (taken(n)) continue;
        if (low.size() > 4 && low.compare(low.size() - 4, 4, ".def") == 0) defs.push_back(n);
    }
    std::shuffle(defs.begin(), defs.end(), rng);
    for (const std::string& n : defs) {
        if (p.sprites.size() >= 120 && p.interfaces.size() >= 60 && p.creatures.size() >= 20) break;
        res::Def* d = res::LoadDef(s.ctx, n.c_str());
        if (!d) continue;
        if (d->width > 0 && d->width < 1000 && d->height > 0 && d->height < 700 && AllFramesValid(*d) &&
            !SharesFrameName(*d, cached)) {
            const int t = int(d->Type());
            if ((t == 0x47 || t == 0x40) && SpriteFrames(*d, 0) > 0 && p.interfaces.size() < 60) p.interfaces.push_back(n);
            if (t == 0x42 && SpriteFrames(*d, 2) > 0 && p.creatures.size() < 20) p.creatures.push_back(n);
            if (p.sprites.size() < 120) p.sprites.push_back(n);
            if ((t == 0x44 || t == 0x45 || t == 0x46 || t == 0x49) && p.special.size() < 24) p.special.push_back(n);
        }
        s.cache.Release(d);
    }
    {  // the special types by the archive entry's type (a DEF's type), up to six of each (uitest10)
        int perType[10] = {};
        for (const auto& e : spr.Entries()) {
            const int t = int(e.type);
            if (t != 0x44 && t != 0x45 && t != 0x46 && t != 0x49) continue;
            if (perType[t - 0x40] >= 6) continue;
            std::string n(e.name, strnlen(e.name, 16));
            if (taken(n) || std::find(p.special.begin(), p.special.end(), n) != p.special.end()) continue;
            res::Def* d = res::LoadDef(s.ctx, n.c_str());
            if (!d) continue;
            if (int(d->Type()) == t && d->width > 0 && d->width < 1000 && d->height > 0 && d->height < 700 &&
                AllFramesValid(*d) && !SharesFrameName(*d, cached)) {
                p.special.push_back(n);
                ++perType[t - 0x40];
            }
            s.cache.Release(d);
        }
    }
    const res::LodArchive& bmp = s.lods.Lod(0);
    for (const auto& e : bmp.Entries()) {
        std::string n(e.name, strnlen(e.name, 16));
        if (taken(n) && e.type != 0x50) continue;
        if (e.type == 0x10) p.pcx.push_back(n);
        if (e.type == 0x11) p.pcx24.push_back(n);
        if (e.type == 0x50) p.fonts.push_back(n);
        std::string low = n;
        for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (low.size() > 4 && low.compare(low.size() - 4, 4, ".pal") == 0) p.palettes.push_back(n);
    }
    std::shuffle(p.pcx.begin(), p.pcx.end(), rng);
    std::shuffle(p.pcx24.begin(), p.pcx24.end(), rng);
    if (p.pcx.size() > 80) p.pcx.resize(80);
    if (p.pcx24.size() > 30) p.pcx24.resize(30);
    // A picture widget draws its own width and height from the picture: the pictures must be at least that large.
    auto keep8 = [&](const std::string& n) {
        res::Pcx8Resource* r = res::LoadPcx8(s.ctx, n.c_str());
        if (!r) return false;
        p.size[n] = {r->pcx.width, r->pcx.height};
        s.cache.Release(r);
        return p.size[n].first >= 16 && p.size[n].second >= 16;
    };
    auto keep16 = [&](const std::string& n) {
        res::Pcx16Resource* r = res::LoadPcx16(s.ctx, n.c_str());
        if (!r) return false;
        p.size[n] = {r->width, r->height};
        const bool pixels = !r->pixels.empty();  // read before the release frees it
        s.cache.Release(r);
        return p.size[n].first >= 16 && p.size[n].second >= 16 && pixels;
    };
    for (const std::string& n : p.fonts)
        if (res::Font* f = res::LoadFont(s.ctx, n.c_str())) {
            for (int c = 0x80; c < 256; ++c)
                if (f->Spec().width[c].left < 0 || f->Spec().width[c].right < 0) p.signedFonts.insert(n);
            s.cache.Release(f);
        }
    keep8("slider.pcx");
    keep8("sliderV.pcx");
    p.knobH = p.knobV = 1000;  // the slider arrows' smallest width (horizontal) and height (vertical)
    for (const char* n : {"iGPCrDiv.def", "SlideBuH.def"})
        if (res::Def* d = res::LoadDef(s.ctx, n)) {
            p.knobH = std::min(p.knobH, int(d->width));
            p.knobMaxH = std::max(p.knobMaxH, int(d->width));
            s.cache.Release(d);
        }
    for (const char* n : {"OvButn2.def", "SlideBuV.def"})
        if (res::Def* d = res::LoadDef(s.ctx, n)) {
            p.knobV = std::min(p.knobV, int(d->height));
            p.knobMaxV = std::max(p.knobMaxV, int(d->height));
            s.cache.Release(d);
        }
    p.pcx.erase(std::remove_if(p.pcx.begin(), p.pcx.end(), [&](const std::string& n) { return !keep8(n); }), p.pcx.end());
    p.pcx24.erase(std::remove_if(p.pcx24.begin(), p.pcx24.end(), [&](const std::string& n) { return !keep16(n); }),
                  p.pcx24.end());
    return p;
}

// ascii: no Cyrillic, for the fonts whose characters from 0x80 have negative margins (the reference reads those
// margins with a signed index - before the font object; the port stops there, see h3/res/font.h).
std::string RandomText(std::mt19937& rng, bool ascii = false) {
    static const char* const kWords[] = {"Ok", "Cancel", "the", "Gold", "{Heading}", "Army", "x", "W", "Castle",
                                         "123", "Vw", "J.", "\xC7\xE0\xEC\xEE\xEA", "\xC3\xE5\xF0\xEE\xE9"};
    const size_t words = sizeof kWords / sizeof kWords[0] - (ascii ? 2 : 0);
    std::string s;
    const int n = int(rng() % 8);
    for (int i = 0; i < n; ++i) {
        if (i) s += rng() % 7 == 0 ? "\n" : " ";
        s += kWords[rng() % words];
    }
    return s;
}

// ---- widgets on both sides ----

enum Kind {
    kBorder, kFrame, kBitmap, kBitmap16, kText, kBackedText, kIcon, kButton, kTextButton, kSlider, kEntry, kScroller, kKinds
};
const char* const kKindNames[kKinds] = {"border", "frame", "bitmap", "bitmap16", "text", "backedText",
                                        "icon", "button", "textButton", "slider", "entry", "scroller"};

// Diff_UiTextEntryKeys: most widgets are entries (narrow, with texts up to and past their maximum length) and the keys
// typed are letters, digits, the editing keys and the shift.
bool g_entryMode = false;
int g_scrolledEntries = 0;
// The entry mode's runs of left presses ending in Backspaces (RandomMessage): presses still to send; while it runs the scene
// sends only messages and goes on past its steps.
int g_leftRun = 0;
int g_leftRuns = 0, g_leftRunPresses = 0;  // TH-F18: entries whose m_type was set to 3 on both sides
// The scroller mode (Diff_UiScrollerTexts, UI round 7): most widgets are text scrollers, some lower than one line of
// their font with an empty text (no line widgets, no lines), and the scenes call setText on them.
bool g_scrollerMode = false;
// The slider mode (Diff_Uitest10_SliderKeys, UI round 10): most widgets are vertical sliders with hot keys and a
// callback (slider::keyAccel GOG 0x596230's callback arms: a state set by a message, then a keypad key); the commands
// favour the slider's state. The callbacks of both sides are logged and compared after every operation.
bool g_sliderMode = false;
bool g_slidersOnly = false;  // HD's wheel: no widget with a text (HD's hooks change how those are laid out)
int g_wheels = 0;
// The streams of their own (uitest10 / uitest11) and the slider mode's pending key: restarted by every
// RunWidgetScenes, so a test draws the same operations alone and after the others (they once carried over from the
// test before it, and a test then ran other scenes in the suite than alone: re/notes/scroller-flake.md).
std::mt19937 g_specialRng, g_more;
// uitest14: the low scrollers' text stream (restarted with the others by RunWidgetScenes).
std::mt19937 g_lowScroller;
bool g_keyAfterState = false;
struct SliderCall {
    int state;
    bool parentIsScene;
    bool operator==(const SliderCall& o) const { return state == o.state && parentIsScene == o.parentIsScene; }
};
std::vector<SliderCall> g_refSliderCalls, g_mySliderCalls;
const void* g_refSliderWindow = nullptr;
const void* g_mySliderWindow = nullptr;
// The image calls m_sliderFunction(state, parent) as __fastcall (ecx = state, edx = the parent window).
void __fastcall RefSliderFunction(int state, void* parent) {
    g_refSliderCalls.push_back({state, parent == g_refSliderWindow});
}
void MySliderFunction(int state, Window* parent) {
    g_mySliderCalls.push_back({state, parent == g_mySliderWindow});
}

struct Spec {
    Kind kind;
    int x, y, w, h, id, style = 0;
    std::string image, font, text, back;
    int color = 0, justify = 0, backColor = 0, frame = 0, seq = 0, a = 0, b = 0, c = 0, d = 0;
    bool flag = false;
    bool scrolled = false;  // TH-F18: an entry given m_type 3 (its texts are kept without '\n')
};

struct Item {
    Spec spec;
    std::vector<uint8_t> refMem = std::vector<uint8_t>(0x100, 0);
    uint8_t* ref() { return refMem.data(); }
    std::unique_ptr<Widget> mine;
};

// Every rectangle is chosen on the screen and stored relative to the window (ox, oy): FillRect, FrameRect, Darken
// and the fonts do not clip a negative position or text past the screen edge in the original.
Spec RandomSpec(std::mt19937& rng, const Pools& pools, int id, int ox, int oy) {
    Spec s;
    s.kind = g_entryMode && rng() % 3 ? kEntry : g_scrollerMode && rng() % 2 ? kScroller : Kind(rng() % kKinds);
    if (g_sliderMode && (g_slidersOnly || rng() % 3)) s.kind = kSlider;
    s.id = id;
    s.style = rng() % 4 == 0 ? int(rng() % 0x2000) : 0;
    s.w = Between(rng, 8, 300);
    s.h = Between(rng, 8, 200);
    s.x = Between(rng, 0, 800 - s.w);
    s.y = Between(rng, 0, 600 - s.h);
    auto textBox = [&] {  // text stays well inside the screen (the font does not clip)
        s.w = Between(rng, 64, 300);
        s.h = Between(rng, 16, 120);
        s.x = Between(rng, 20, 780 - s.w);
        s.y = Between(rng, 20, 520 - s.h);
        s.font = pools.fonts[rng() % pools.fonts.size()];
        s.text = RandomText(rng, pools.signedFonts.count(s.font) != 0);
        // A custom colour 0x1ff turns into 0x200 at a heading brace: the font then reads past its palette (undefined).
        s.color = rng() % 8 == 0 ? 0x100 | int(rng() % 255) : Between(rng, 1, 13);
        s.justify = int(rng() % 16);
    };
    switch (s.kind) {
    case kBorder: break;
    case kFrame: s.color = int(rng() & 0xffff); break;
    case kBitmap:
    case kBitmap16: {
        const auto& pool = s.kind == kBitmap ? pools.pcx : pools.pcx24;
        s.image = rng() % 8 == 0 || pool.empty() ? "" : pool[rng() % pool.size()];
        if (!s.image.empty()) {  // no wider or taller than the picture
            const auto wh = pools.size.at(s.image);
            s.w = std::min(s.w, wh.first);
            s.h = std::min(s.h, wh.second);
            s.x = Between(rng, 0, 800 - s.w);
            s.y = Between(rng, 0, 600 - s.h);
        }
        break;
    }
    case kText:
        textBox();
        s.backColor = rng() % 3 == 0 ? int(rng() % 256) : 0;
        break;
    case kBackedText:
        textBox();
        s.back = pools.pcx[rng() % pools.pcx.size()];
        break;
    case kIcon: {
        const int st = int(rng() % 4);
        s.style = st == 0 ? 0x10 : st == 1 ? 0x11 : st == 2 ? 0x12 : int(rng() % 0x20);
        if (s.style == 0x12) {
            if (pools.creatures.empty()) s.style = 0x10;
            else s.image = pools.creatures[rng() % pools.creatures.size()];
        }
        if (s.style != 0x12) s.image = pools.sprites[rng() % pools.sprites.size()];
        // A hero / tileset / pointer / combat hero DEF now and then, from a stream of its own (uitest10).
        if (s.style != 0x12 && !pools.special.empty() && g_specialRng() % 4 == 0)
            s.image = pools.special[g_specialRng() % pools.special.size()];
        s.flag = rng() % 4 == 0;
        s.backColor = int(rng() & 0xffff);
        break;
    }
    case kButton:
    case kTextButton:
        s.image = pools.interfaces[rng() % pools.interfaces.size()];
        s.a = int(rng() % 4);   // normal
        s.b = int(rng() % 4);   // selected
        s.flag = rng() % 3 == 0;  // end dialog
        s.c = Between(rng, 2, 0x58);  // hotkey
        s.style = rng() % 5 == 0 ? kStyleAutoRepeat : int(rng() % 3);
        if (s.kind == kTextButton) {
            const int x = s.x, y = s.y;
            textBox();
            s.x = std::min(x, 780 - s.w);
            s.y = std::min(y, 520 - s.h);
            if (s.x < 20) s.x = 20;
            if (s.y < 20) s.y = 20;
        }
        break;
    case kSlider: {
        // The bar is drawn from slider.pcx (sliderV.pcx) at the slider's thickness and length minus the two arrows
        // (the arrow DEF's width or height each): the picture must cover it. keyAccel draws the vertical layout, so only vertical sliders
        // get hot keys.
        const auto hz = pools.size.at("slider.pcx"), vt = pools.size.at("sliderV.pcx");
        if (g_sliderMode ? rng() % 5 == 0 : rng() % 2 != 0) {  // horizontal (the slider mode: mostly vertical)
            s.w = Between(rng, 3 * pools.knobMaxH + 2, std::min(400, hz.first + 2 * pools.knobH));
            s.h = Between(rng, 8, std::min(30, hz.second));
            // SoD_SP draws a horizontal slider's keys along it (0x596520 .. 0x596655): on the stand they get hot keys
            // (the original draws them down out of the slider: not made without the pack, nor a random number drawn).
            s.flag = g_sliderMode && h3::mod::SodSpLoaded() && rng() % 6 != 0;
        } else {
            s.h = Between(rng, 3 * pools.knobMaxV + 2, std::min(400, vt.second + 2 * pools.knobV));
            s.w = Between(rng, 8, std::min(30, vt.first));
            s.flag = g_sliderMode ? rng() % 6 != 0 : rng() % 2 == 0;  // hot keys
        }
        s.d = g_sliderMode && rng() % 4 != 0;  // a callback
        s.x = Between(rng, 0, 800 - s.w);
        s.y = Between(rng, 0, 600 - s.h);
        s.a = Between(rng, 1, 25);  // states
        s.b = int(rng() % 2);       // graphics
        s.c = int(rng() % 5);       // page
        break;
    }
    case kEntry:
        textBox();
        if (g_entryMode) s.w = Between(rng, 24, 140);  // texts wider than the field scroll
        s.a = g_entryMode ? Between(rng, 1, 60) : Between(rng, 1, 30);  // textSize
        s.back = rng() % 2 ? pools.pcx[rng() % pools.pcx.size()] : "";
        s.b = rng() % 2 ? 4 : 0;  // readType
        if (g_entryMode && rng() % 3) s.b = 3;  // scrolled (the lobby's and the save window's name entries)
        s.c = Between(rng, 0, 6);
        s.d = Between(rng, 0, 6);
        if (!s.back.empty()) {  // the background is drawn at the text box's size
            const auto wh = pools.size.at(s.back);
            if (wh.first < s.w || wh.second < s.h) s.back.clear();
        }
        s.flag = rng() % 2 == 0;  // autoDraw
        // (the entry mode: every fourth one built with a text longer than its maximum length)
        if (s.text.size() + 1 > size_t(s.a) && !(g_entryMode && rng() % 4 == 0))
            s.text.resize(size_t(s.a) > 0 ? size_t(s.a) - 1 : 0);
        break;
    case kScroller: {
        // A column of text lines and a vertical slider at the right edge: the slider's bar must fit sliderV.pcx, the
        // wrap width (width - 24) must hold the widest glyph.
        textBox();
        const auto vt = pools.size.at("sliderV.pcx");
        s.w = Between(rng, 96, 300);
        s.h = Between(rng, 3 * pools.knobMaxV + 2, std::min(400, vt.second + 2 * pools.knobV));
        s.x = Between(rng, 20, 780 - s.w);
        s.y = Between(rng, 20, std::max(20, 580 - s.h));
        if (s.y + s.h > 600) s.h = 600 - s.y;
        for (int k = Between(rng, 0, 6); k > 0; --k) s.text += " " + RandomText(rng, pools.signedFonts.count(s.font) != 0);
        s.color = Between(rng, 1, 13);
        s.b = int(rng() % 2);  // graphics
        // A scroller lower than any font's line holds no line widgets: only an empty text keeps its slider hidden
        // (a text needs lines; the slider's knob would not fit).
        if (g_scrollerMode && rng() % 3 == 0) {
            s.h = Between(rng, 1, 5);
            s.text.clear();
        } else if (g_scrollerMode && rng() % 4 == 0) {
            s.text.clear();
        }
        break;
    }
    default: break;
    }
    s.x -= ox;
    s.y -= oy;
    return s;
}

const char* OrNull(const std::string& s) { return s.empty() ? nullptr : s.c_str(); }

bool RefCreate(Item& it, uistand::Stand& st) {
    const Spec& s = it.spec;
    void* p = it.ref();
    switch (s.kind) {
    case kBorder: ref::CallThis<void*>(g::kBorder, p, s.x, s.y, s.w, s.h, s.id, s.style); break;
    case kFrame: ref::CallThis<void*>(g::kFrame, p, s.x, s.y, s.w, s.h, s.id, s.color, s.style); break;
    case kBitmap: ref::CallThis<void*>(g::kBitmap, p, s.x, s.y, s.w, s.h, s.id, OrNull(s.image), s.style); break;
    case kBitmap16: ref::CallThis<void*>(g::kBitmap16, p, s.x, s.y, s.w, s.h, s.id, OrNull(s.image), s.style); break;
    case kText:
        ref::CallThis<void*>(g::kText, p, s.x, s.y, s.w, s.h, s.text.c_str(), s.font.c_str(), s.color, s.id, s.justify,
                             s.backColor, s.style);
        break;
    case kBackedText:
        ref::CallThis<void*>(g::kBackedText, p, s.x, s.y, s.w, s.h, s.text.c_str(), s.font.c_str(), s.back.c_str(),
                             s.color, s.id, s.justify, s.style);
        break;
    case kIcon:
        ref::CallThis<void*>(g::kIcon, p, s.x, s.y, s.w, s.h, s.id, s.image.c_str(), s.frame, s.seq, int(s.flag),
                             s.backColor, s.style);
        break;
    case kButton:
        ref::CallThis<void*>(g::kButton, p, s.x, s.y, s.w, s.h, s.id, s.image.c_str(), s.a, s.b, int(s.flag), s.c,
                             s.style);
        break;
    case kTextButton:
        ref::CallThis<void*>(g::kTextButton, p, s.x, s.y, s.w, s.h, s.id, s.image.c_str(), s.text.c_str(),
                             s.font.c_str(), s.a, s.b, int(s.flag), s.c, s.style, s.color);
        break;
    case kSlider:
        ref::CallThis<void*>(g::kSlider, p, s.x, s.y, s.w, s.h, s.id, s.a,
                             s.d ? reinterpret_cast<void*>(&RefSliderFunction) : nullptr, s.b, s.c, int(s.flag));
        break;
    case kScroller: {
        ref::CallThis<void*>(g::kScroller, p, s.text.c_str(), s.x, s.y, s.w, s.h, s.font.c_str(), s.color, s.b);
        // slider::slider GOG 0x5960d0 leaves m_clickX / m_clickY (+0x58 / +0x5a), m_scrolling (+0x5d) and
        // m_lastFocus (+0x60) unset. A standalone slider lives in the test's zeroed buffer, but the scroller's own
        // slider (+0x54) comes from the image's operator new: those fields held whatever the image heap had there,
        // which depends on every test run before. A selected slider's draw (0x596c40) picks its arrow frames from
        // clickX / clickY, so the scroller tests failed only after some earlier tests (re/notes/scroller-flake.md).
        // The port starts them at 0 (h3/ui/widgets.h): the stand gives the image's slider the same start.
        uint8_t* inner = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(Rd<uint32_t>(static_cast<const uint8_t*>(p), 0x54)));
        std::memset(inner + 0x58, 0, 4);
        inner[0x5d] = 0;
        std::memset(inner + 0x60, 0, 4);
        break;
    }
    case kEntry:
        ref::CallThis<void*>(g::kEntry, p, s.x, s.y, s.w, s.h, s.a, s.text.c_str(), s.font.c_str(), s.color, s.justify,
                             OrNull(s.back), 0, s.id, s.style, s.b, s.c, s.d);
        if (s.flag) ref::CallThis<void>(g::kEntryAutoDraw, p, 1);
        break;
    default: return false;
    }
    (void)st;
    return true;
}

std::unique_ptr<Widget> MyCreate(const Spec& s, Ui& ui) {
    switch (s.kind) {
    case kBorder: return std::make_unique<Border>(ui, s.x, s.y, s.w, s.h, s.id, s.style);
    case kFrame: return std::make_unique<ColoredBorderFrame>(ui, s.x, s.y, s.w, s.h, s.id, s.color, s.style);
    case kBitmap: return std::make_unique<BitmapBorder>(ui, s.x, s.y, s.w, s.h, s.id, OrNull(s.image), s.style);
    case kBitmap16: return std::make_unique<BitmapBorder16>(ui, s.x, s.y, s.w, s.h, s.id, OrNull(s.image), s.style);
    case kText:
        return std::make_unique<TextWidget>(ui, s.x, s.y, s.w, s.h, s.text.c_str(), s.font.c_str(), s.color, s.id,
                                            uint32_t(s.justify), s.backColor, s.style);
    case kBackedText:
        return std::make_unique<BitmapBackedTextWidget>(ui, s.x, s.y, s.w, s.h, s.text.c_str(), s.font.c_str(),
                                                        s.back.c_str(), s.color, s.id, uint32_t(s.justify), s.style);
    case kIcon:
        return std::make_unique<IconWidget>(ui, s.x, s.y, s.w, s.h, s.id, s.image.c_str(), s.frame, s.seq, s.flag,
                                            uint32_t(s.backColor), s.style);
    case kButton:
        return std::make_unique<Button>(ui, s.x, s.y, s.w, s.h, s.id, s.image.c_str(), s.a, s.b, s.flag, s.c, s.style);
    case kTextButton:
        return std::make_unique<TextButton>(ui, s.x, s.y, s.w, s.h, s.id, s.image.c_str(), s.text.c_str(),
                                            s.font.c_str(), s.a, s.b, s.flag, s.c, s.style, s.color);
    case kSlider:
        return std::make_unique<Slider>(ui, s.x, s.y, s.w, s.h, s.id, s.a,
                                        s.d ? &MySliderFunction : nullptr, Slider::Graphics(s.b), s.c, s.flag);
    case kScroller:
        return std::make_unique<TextScroller>(ui, s.text.c_str(), s.x, s.y, s.w, s.h, s.font.c_str(), s.color,
                                              Slider::Graphics(s.b));
    case kEntry: {
        auto e = std::make_unique<TextEntry>(ui, s.x, s.y, s.w, s.h, s.a, s.text.c_str(), s.font.c_str(), s.color,
                                             uint32_t(s.justify), OrNull(s.back), 0, s.id, s.style, s.b, s.c, s.d);
        if (s.flag) e->SetAutoDraw(true);
        return e;
    }
    default: return nullptr;
    }
}

void RefDestroy(uint8_t* obj) {
    const uint32_t vt = Rd<uint32_t>(obj, 0);
    ref::CallThis<void*>(RdA<uint32_t>(vt), static_cast<void*>(obj), 0);  // scalar deleting destructor, no free
}

// ---- comparison ----

struct Checker {
    int bad = 0;
    std::string where;
    std::vector<std::string> log;  // the scene's operations, printed with the first difference
    void Fail(const std::string& what) {
        if (bad++ < 12) test::Fail(__FILE__, __LINE__, where + ": " + what);
    }
    template <class A, class B>
    void Eq(const A& theirs, const B& ours, const char* what) {
        if (!(theirs == ours)) Fail(std::string(what) + " " + std::to_string(theirs) + " vs " + std::to_string(ours));
    }
    void Str(const std::string& theirs, const std::string& ours, const char* what) {
        if (theirs != ours) Fail(std::string(what) + " \"" + theirs + "\" vs \"" + ours + "\"");
    }
};

void CompareWidget(Checker& ck, Item& it) {
    const uint8_t* r = it.ref();
    const Widget& m = *it.mine;
    const std::string k = std::string(kKindNames[it.spec.kind]) + "#" + std::to_string(it.spec.id) + " ";
    auto eq = [&](auto theirs, auto ours, const char* what) { ck.Eq(theirs, ours, (k + what).c_str()); };
    eq(Rd<int16_t>(r, 0x10), m.id, "id");
    eq(Rd<int16_t>(r, 0x12), m.priority, "priority");
    eq(Rd<int16_t>(r, 0x14), m.style, "style");
    eq(Rd<int16_t>(r, 0x16), m.status, "status");
    eq(Rd<int16_t>(r, 0x18), m.x, "x");
    eq(Rd<int16_t>(r, 0x1a), m.y, "y");
    eq(Rd<int16_t>(r, 0x1c), m.width, "width");
    eq(Rd<int16_t>(r, 0x1e), m.height, "height");
    eq(Rd<int32_t>(r, 0x2c), m.sleepCount, "sleepCount");
    // The reference counts of the widget's resources (leaks of the original included).
    auto refs = [&](int off, const res::ResourceItem* mine, const char* what) {
        const uint32_t p = Rd<uint32_t>(r, off);
        eq(p ? RdA<int32_t>(p, 0x18) - uistand::BaseRefs(p) : -99, mine ? mine->Refs() - uistand::OurBaseRefs(mine) : -99, what);
    };
    switch (it.spec.kind) {
    case kBitmap: refs(0x30, static_cast<const BitmapBorder&>(m).image, "image refs"); break;
    case kBitmap16: refs(0x30, static_cast<const BitmapBorder16&>(m).image, "image refs"); break;
    case kText: refs(0x40, static_cast<const TextWidget&>(m).font, "font refs"); break;
    case kBackedText: refs(0x50, static_cast<const BitmapBackedTextWidget&>(m).image, "image refs"); break;
    case kEntry: refs(0x50, static_cast<const TextEntry&>(m).textBack, "back refs"); break;
    case kIcon: refs(0x30, static_cast<const IconWidget&>(m).sprite, "sprite refs"); break;
    case kButton:
    case kTextButton: refs(0x30, static_cast<const Button&>(m).icon, "icon refs"); break;
    case kSlider:
        refs(0x30, static_cast<const Slider&>(m).sprite, "sprite refs");
        refs(0x34, static_cast<const Slider&>(m).bitmap, "bitmap refs");
        break;
    default: break;
    }
    switch (it.spec.kind) {
    case kFrame: {
        const auto& f = static_cast<const ColoredBorderFrame&>(m);
        eq(Rd<int32_t>(r, 0x30), f.color, "color");
        eq(int(r[0x34]), int(f.colorize), "colorize");
        break;
    }
    case kText:
    case kBackedText:
    case kEntry: {
        const auto& t = static_cast<const TextWidget&>(m);
        ck.Str(RefString(r + 0x30), t.text, (k + "text").c_str());
        eq(Rd<int32_t>(r, 0x44), t.color, "color");
        eq(Rd<int32_t>(r, 0x48), t.backColor, "backColor");
        eq(Rd<uint32_t>(r, 0x4c), t.justify, "justify");
        if (it.spec.kind == kEntry) {
            const auto& e = static_cast<const TextEntry&>(m);
            eq(Rd<uint16_t>(r, 0x58), e.cursorIndex, "cursorIndex");
            eq(Rd<uint16_t>(r, 0x5a), e.maxLength, "maxLength");
            eq(Rd<int16_t>(r, 0x5c), e.boxWidth, "boxWidth");
            eq(Rd<int16_t>(r, 0x5e), e.boxHeight, "boxHeight");
            eq(Rd<int16_t>(r, 0x60), e.boxX, "boxX");
            eq(Rd<int16_t>(r, 0x62), e.boxY, "boxY");
            eq(Rd<int16_t>(r, 0x68), e.type, "type");
            eq(Rd<int16_t>(r, 0x6a), e.displayStart, "displayStart");
            eq(int(r[0x6c]), int(e.cursorFlashOn), "cursorFlashOn");
            eq(int(r[0x6d]), int(e.hasFocus), "hasFocus");
            eq(int(r[0x6e]), int(e.autoDraw), "autoDraw");
            eq(Rd<uint32_t>(r, 0x54) != 0, e.saveBack != nullptr, "saveBack");
        }
        break;
    }
    case kIcon: {
        const auto& i = static_cast<const IconWidget&>(m);
        eq(Rd<int32_t>(r, 0x34), i.frame, "frame");
        eq(Rd<int32_t>(r, 0x38), i.seqId, "seq");
        eq(int(r[0x3c]), int(i.flipped), "flipped");
        eq(Rd<uint16_t>(r, 0x44), i.backColor, "backColor");
        break;
    }
    case kButton:
    case kTextButton: {
        const auto& b = static_cast<const Button&>(m);
        eq(Rd<int32_t>(r, 0x34), b.normalFrame, "normal");
        eq(Rd<int32_t>(r, 0x38), b.selectedFrame, "selected");
        eq(int(r[0x44]), int(b.endDialog), "endDialog");
        ck.Str(RefString(r + 0x58), b.text, (k + "text").c_str());
        break;
    }
    case kSlider: {
        const auto& s = static_cast<const Slider&>(m);
        eq(Rd<int32_t>(r, 0x38), s.oldState, "oldState");
        eq(Rd<int32_t>(r, 0x3c), s.currentState, "currentState");
        eq(Rd<int32_t>(r, 0x40), s.knobPos, "knobPos");
        eq(Rd<int32_t>(r, 0x44), s.knobRange, "knobRange");
        eq(Rd<int32_t>(r, 0x48), s.numStates, "numStates");
        eq(Rd<int32_t>(r, 0x4c), s.length, "length");
        eq(Rd<int32_t>(r, 0x50), s.pageSize, "pageSize");
        eq(Rd<int32_t>(r, 0x54), s.knobStart, "knobStart");
        eq(Rd<int16_t>(r, 0x58), s.clickX, "clickX");
        eq(Rd<int16_t>(r, 0x5a), s.clickY, "clickY");
        break;
    }
    case kScroller: {  // the scroller's own slider (+0x54): its status and state (the uninitialised click fields)
        const auto& s = *static_cast<const TextScroller&>(m).slider;
        const uint32_t sl = Rd<uint32_t>(r, 0x54);
        eq(RdA<int16_t>(sl, 0x16), s.status, "slider status");
        eq(RdA<int32_t>(sl, 0x3c), s.currentState, "slider currentState");
        eq(RdA<int32_t>(sl, 0x40), s.knobPos, "slider knobPos");
        eq(RdA<int32_t>(sl, 0x48), s.numStates, "slider numStates");
        eq(RdA<int16_t>(sl, 0x58), s.clickX, "slider clickX");
        eq(RdA<int16_t>(sl, 0x5a), s.clickY, "slider clickY");
        break;
    }
    default: break;
    }
}

struct Scene {
    std::vector<std::unique_ptr<Item>> items;
    std::vector<uint8_t> refWin = std::vector<uint8_t>(0x80, 0);
    std::vector<uint32_t> refVector;  // the image window's m_widgets storage
    std::unique_ptr<Window> mine;
    bool inWm = false;
    uint8_t* rw() { return refWin.data(); }
    uint32_t rwa() { return uint32_t(uintptr_t(refWin.data())); }
    int IndexOfRef(uint32_t p) const {
        for (size_t i = 0; i < items.size(); ++i)
            if (uint32_t(uintptr_t(items[i]->refMem.data())) == p) return int(i);
        return p ? -2 : -1;
    }
    int IndexOfMine(const Widget* p) const {
        for (size_t i = 0; i < items.size(); ++i)
            if (items[i]->mine.get() == p) return int(i);
        return p ? -2 : -1;
    }
};

void Describe(const Scene& sc) {
    std::printf("  window (%d,%d %dx%d) type %u\n", sc.mine->x, sc.mine->y, sc.mine->width, sc.mine->height,
                sc.mine->type);
    for (const auto& it : sc.items) {
        const Spec& s = it->spec;
        const Widget& w = *it->mine;
        std::printf("  %s id %d screen (%d,%d %dx%d) style %#x status %#x image '%s' font '%s' back '%s' text '%s' "
                    "frame %d seq %d a %d b %d c %d d %d flag %d color %d\n",
                    kKindNames[s.kind], s.id, w.x + sc.mine->x, w.y + sc.mine->y, w.width, w.height, s.style,
                    unsigned(uint16_t(w.status)), s.image.c_str(), s.font.c_str(), s.back.c_str(), s.text.c_str(),
                    s.frame, s.seq, s.a, s.b, s.c, s.d, int(s.flag), s.color);
        if (s.kind == kBitmap && static_cast<const BitmapBorder&>(w).image) {
            const res::Pcx8& mp = static_cast<const BitmapBorder&>(w).image->pcx;
            const uint8_t* rb = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(Rd<uint32_t>(it->refMem.data(), 0x30)));
            std::printf("    pcx %dx%d vs %dx%d; pal16 %s; pixels %s; refs %d vs %d\n", Rd<int32_t>(rb, 0x24),
                        Rd<int32_t>(rb, 0x28), mp.width, mp.height,
                        std::memcmp(rb + 0x50, mp.pal16.data(), 0x200) == 0 ? "equal" : "differs",
                        std::memcmp(Rd<const uint8_t*>(rb, 0x30), mp.pixels.data(), mp.pixels.size()) == 0 ? "equal"
                                                                                                     : "differ",
                        Rd<int32_t>(rb, 0x18), static_cast<const BitmapBorder&>(w).image->Refs());
            for (int k = 0; k < 256; ++k)  // the palette entries that differ
                if (Rd<uint16_t>(rb, 0x50 + 2 * k) != mp.pal16[size_t(k)])
                    std::printf("      pal16[%d] %04x vs %04x\n", k, Rd<uint16_t>(rb, 0x50 + 2 * k), mp.pal16[size_t(k)]);
        }
    }
}

std::string MsgText(const Message& m) {
    return "msg " + std::to_string(m.id) + " x " + std::to_string(m.codeX) + " y " + std::to_string(m.codeY) + " q " +
           std::to_string(m.qualifier) + " extra " + std::to_string(m.extra) + (m.text ? std::string(" text '") + m.text + "'" : "");
}

void CompareAll(Checker& ck, uistand::Stand& st, Scene& sc) {
    if (ck.bad == 0 && (st.refScreen != st.myScreen || st.refBlits != st.host.blits)) {
        Describe(sc);
        for (const std::string& l : ck.log) std::printf("    %s\n", l.c_str());
    }
    if (st.refScreen != st.myScreen) {
        size_t k = 0, differ = 0;
        while (st.refScreen[k] == st.myScreen[k]) ++k;
        for (size_t i = k; i < st.refScreen.size(); ++i) differ += st.refScreen[i] != st.myScreen[i];
        ck.Fail("screen pixel (" + std::to_string(k % 800) + "," + std::to_string(k / 800) + ") " +
                std::to_string(st.refScreen[k]) + " vs " + std::to_string(st.myScreen[k]) + ", the first of " +
                std::to_string(differ));
    }
    if (st.refBlits != st.host.blits) {
        std::string s = "blits " + std::to_string(st.refBlits.size()) + " vs " + std::to_string(st.host.blits.size());
        for (size_t i = 0; i < std::min(st.refBlits.size(), st.host.blits.size()); ++i)
            if (!(st.refBlits[i] == st.host.blits[i])) {
                const auto& a = st.refBlits[i];
                const auto& b = st.host.blits[i];
                s += " #" + std::to_string(i) + " (" + std::to_string(a.l) + "," + std::to_string(a.t) + "," +
                     std::to_string(a.r) + "," + std::to_string(a.b) + ") vs (" + std::to_string(b.l) + "," +
                     std::to_string(b.t) + "," + std::to_string(b.r) + "," + std::to_string(b.b) + ")";
                break;
            }
        ck.Fail(s);
    }
    if (st.refPointers != st.host.pointers) ck.Fail("pointer calls");
    if (st.refHelp != st.host.help) ck.Fail("help popups");
    for (int i = 0; i < 10; ++i) ck.Eq(RdA<uint32_t>(uistand::g::kTimers + 4 * i), st.ui.timers[i], "timer");
    ck.Eq(sc.IndexOfRef(RdA<uint32_t>(uistand::g::kLastHover)), sc.IndexOfMine(st.ui.lastHoverWidget), "hover widget");
    ck.Eq(RdA<int>(uistand::g::kButtonLeftRight), st.ui.buttonLeftRightSave, "button left/right");
    ck.Eq(RdA<int>(uistand::g::kSliderLeftRight), st.ui.sliderLeftRightSave, "slider left/right");
    ck.Eq(st.RefInputHead(), st.input->head, "input head");
    ck.Eq(st.RefInputTail(), st.input->tail, "input tail");
    for (auto& it : sc.items) CompareWidget(ck, *it);
    // The window's widget chain.
    const uint8_t* w = sc.rw();
    std::vector<int> refChain, myChain;
    for (uint32_t p = Rd<uint32_t>(w, 0x28); p && refChain.size() < 200; p = RdA<uint32_t>(p, 0xc))
        refChain.push_back(sc.IndexOfRef(p));
    for (Widget* p = sc.mine->headWidget; p && myChain.size() < 200; p = p->next) myChain.push_back(sc.IndexOfMine(p));
    if (refChain != myChain) ck.Fail("widget chain");
    ck.Eq(sc.IndexOfRef(Rd<uint32_t>(w, 0x2c)), sc.IndexOfMine(sc.mine->tailWidget), "tail widget");
    ck.Eq(Rd<int32_t>(w, 0x04), sc.mine->priority, "window priority");
    ck.Eq(Rd<int32_t>(w, 0x14), sc.mine->status, "window status");
    ck.Eq(Rd<int32_t>(w, 0x18), sc.mine->x, "window x");
    ck.Eq(Rd<int32_t>(w, 0x1c), sc.mine->y, "window y");
    ck.Eq(Rd<int32_t>(w, 0x40), sc.mine->focusId, "focus");
    ck.Eq(Rd<int32_t>(w, 0x48), sc.mine->sleepCount, "window sleep");
    ck.Eq(Rd<uint32_t>(st.refWm, 0x50) == sc.rwa(), st.wm->headWindow == sc.mine.get(), "wm head");
    ck.Eq(Rd<uint32_t>(st.refWm, 0x58) == sc.rwa(), st.wm->lastActive == sc.mine.get(), "wm lastActive");
    ck.Eq(Rd<int32_t>(st.refWm, 0x38), st.wm->dialogReturn, "dialogReturn");
}

void CompareMessage(Checker& ck, const RefMessage& r, const Message& m, bool textOut) {
    ck.Eq(r.id, m.id, "msg id");
    ck.Eq(r.codeX, m.codeX, "msg codeX");
    ck.Eq(r.codeY, m.codeY, "msg codeY");
    ck.Eq(r.qualifier, m.qualifier, "msg qualifier");
    if (textOut) {
        const char* rt = reinterpret_cast<const char*>(static_cast<uintptr_t>(uint32_t(r.extra)));
        ck.Str(rt ? rt : "", m.text ? m.text : "", "msg text");
    } else if (!m.text) {
        ck.Eq(r.extra, m.extra, "msg extra");
    }
}

// ---- building a scene ----

void Build(Scene& sc, uistand::Stand& st, const Pools& pools, std::mt19937& rng, bool ex) {
    int x = Between(rng, -20, 600), y = Between(rng, -20, 450);
    int w = Between(rng, 50, 800), h = Between(rng, 50, 600);
    uint32_t type = 0;
    switch (rng() % 4) {
    case 1: type = kWinSaveBackground; break;
    case 2: type = kWinSaveBackground | kWinShadowed; break;
    case 3: type = kWinShadowed; break;
    }
    if (type & (kWinShadowed | kWinSaveBackground)) {  // the shadow does not clip; the grab must stay in the buffer
        x = std::max(x, 0);
        y = std::max(y, 0);
        w = std::max(20, std::min(w, 790 - x));
        h = std::max(20, std::min(h, 590 - y));
    }
    const int count = Between(rng, 1, 9);
    for (int i = 0; i < count; ++i) {
        auto it = std::make_unique<Item>();
        it->spec = RandomSpec(rng, pools, Between(rng, 1, 12), x, y);
        Spec& s = it->spec;
        if (s.kind == kIcon) {  // a valid sequence and frame of the chosen DEF
            res::Def* d = res::LoadDef(st.ctx, s.image.c_str());
            std::vector<int> seqs;
            for (int q = 0; q < int(d->groups.size()); ++q)
                if (SpriteFrames(*d, q) > 0) seqs.push_back(q);
            if (s.style == 0x12) seqs = {2};
            s.seq = seqs.empty() ? 0 : seqs[rng() % seqs.size()];
            s.frame = SpriteFrames(*d, s.seq) > 0 ? int(rng() % uint32_t(SpriteFrames(*d, s.seq))) : 0;
            st.cache.Release(d);
            if (seqs.empty()) s.kind = kBorder;
        }
        RefCreate(*it, st);
        it->mine = MyCreate(s, st.ui);
        // TH-F18: textEntryWidget's m_type (+0x68) is never written by the exe: an entry made with operator new holds
        // whatever the heap block held before (3 seen once in Diff_MapRecruitWindow). The game's entries take the
        // port's fixed stand-in 0 (policy, 2026-12-05); here, in the entry mode, a third of the entries
        // get 3 on both sides, so the scrolled arms (onKeyPress without the rollback, setupDisplayString's
        // displayStart, draw's substring, Home / left / backspace moving displayStart back) are compared too.
        // Only boxes at least twice as wide as the font's widest glyph: with a glyph wider than the box (25 pixels and
        // CREDITS.FNT) the original's draw never ends (font::DrawBoundedString's wrap goes back to the line's start).
        auto roomy = [&] {
            res::Font* f = st.ui.GetFont(s.font.c_str());  // a reference of ours: given back below
            if (!f) return false;
            int widest = 0;
            for (int ch = 32; ch < 256; ++ch) {
                const char one[2] = {char(ch), 0};
                widest = std::max(widest, f->LineWidth(one));
            }
            st.ui.Dispose(f);
            const int box = s.b == TextEntry::kReadInset ? s.w - 2 * s.c : s.w;
            return box >= 2 * widest;
        };
        // And no '\n' in the text: the scrolled arms measure it with font::LineWidth, which never ends on a '\n' in the
        // original (ours notes it, Font::LineWidth's hung). setText's texts for these entries are kept without one too.
        if (g_entryMode && s.kind == kEntry && std::mt19937(uint32_t(s.id * 7919 + s.x * 31 + s.y + 0x5bb861))() % 3 == 0 &&
            s.text.find('\n') == std::string::npos && roomy()) {
            s.scrolled = true;
            const int16_t scrolled = TextEntry::kScrolled;
            std::memcpy(it->ref() + 0x68, &scrolled, 2);
            static_cast<TextEntry&>(*it->mine).type = scrolled;
            ++g_scrolledEntries;
        }
        sc.items.push_back(std::move(it));
    }
    if (ex) {
        ref::CallThis<void*>(g::kWindowEx, static_cast<void*>(sc.rw()), x, y, w, h, type);
        sc.mine = std::make_unique<WindowEx>(st.ui, x, y, w, h, type);
    } else {
        ref::CallThis<void*>(g::kWindow, static_cast<void*>(sc.rw()), x, y, w, h, type);
        sc.mine = std::make_unique<Window>(st.ui, x, y, w, h, type);
    }
    // Widgets: some go into the vector (hit tests, sleeping), all are added to the chain with random priorities.
    // A scroller links its lines before itself: as the first widget of a window it would go in before them as the
    // head without linking the first line back (the original's head-insertion bug; closing then crashes). Scrollers
    // are added after the others, and only to a window that has some.
    std::stable_partition(sc.items.begin(), sc.items.end(), [](const auto& it) { return it->spec.kind != kScroller; });
    for (auto& it : sc.items) {
        if (it->spec.kind == kScroller && !sc.mine->headWidget) continue;
        const bool inVector = rng() % 4 != 0;
        if (inVector) {
            sc.refVector.push_back(uint32_t(uintptr_t(it->ref())));
            sc.mine->widgets.push_back(it->mine.get());
        }
        // An explicit priority below every widget's is put before the head without linking the old head back (the
        // original's bug: closing the window then dereferences null); the test only inserts after the head.
        int prio = rng() % 3 == 0 ? Between(rng, 0, 5) : -1;
        if (prio != -1 && !(sc.mine->headWidget && sc.mine->headWidget->priority <= prio)) prio = -1;
        ref::CallThis<void>(g::kAddWidget, static_cast<void*>(sc.rw()), static_cast<void*>(it->ref()), prio);
        sc.mine->AddWidget(it->mine.get(), prio);
    }
    sc.refVector.reserve(sc.refVector.size() + 1);
    const uint32_t first = sc.refVector.empty() ? 0 : uint32_t(uintptr_t(sc.refVector.data()));
    const uint32_t last = first + uint32_t(sc.refVector.size() * 4);
    std::memcpy(sc.rw() + 0x34, &first, 4);
    std::memcpy(sc.rw() + 0x38, &last, 4);
    std::memcpy(sc.rw() + 0x3c, &last, 4);
    // A scroller keeps the screen under it at its first draw, and its slider redraws from that copy: the original
    // dereferences null when the slider moves before. Scenes with one draw the window first.
    bool scroller = false;
    for (const auto& it : sc.items) scroller |= it->spec.kind == kScroller;
    if (scroller) {
        ref::CallThis<void>(g::kDrawWindow, static_cast<void*>(sc.rw()), 0, kAllWidgetsLow, kAllWidgetsHigh);
        sc.mine->DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    }
}

// uitest10: two more (empty) windows of the window manager with priorities of their own (addWindow's insertion before
// and between windows, removeWindow of the head, the tail and a middle window).
struct ExtraWindow {
    std::vector<uint8_t> ref = std::vector<uint8_t>(0x80, 0);
    std::unique_ptr<Window> mine;
    uint8_t* rw() { return ref.data(); }
    uint32_t rwa() { return uint32_t(uintptr_t(ref.data())); }
};

bool InWm(const uistand::Stand& st, const Window* w) {
    for (const Window* p = st.wm->headWindow; p; p = p->nextWindow)
        if (p == w) return true;
    return false;
}

// The window manager's whole chain (head to tail through m_next +8), its tail, last and active windows, by window:
// 0 the scene's, 1.. the extra ones.
void CompareWmChain(Checker& ck, uistand::Stand& st, Scene& sc, std::vector<ExtraWindow>& ex) {
    auto refIndex = [&](uint32_t p) {
        if (p == sc.rwa()) return 0;
        for (size_t i = 0; i < ex.size(); ++i)
            if (p == ex[i].rwa()) return int(i) + 1;
        return p ? -2 : -1;
    };
    auto myIndex = [&](const Window* p) {
        if (p == sc.mine.get()) return 0;
        for (size_t i = 0; i < ex.size(); ++i)
            if (p == ex[i].mine.get()) return int(i) + 1;
        return p ? -2 : -1;
    };
    std::vector<int> a, b;
    for (uint32_t p = Rd<uint32_t>(st.refWm, 0x50); p && a.size() < 20; p = RdA<uint32_t>(p, 8)) a.push_back(refIndex(p));
    for (const Window* p = st.wm->headWindow; p && b.size() < 20; p = p->nextWindow) b.push_back(myIndex(p));
    if (a != b) ck.Fail("window manager chain");
    ck.Eq(refIndex(Rd<uint32_t>(st.refWm, 0x54)), myIndex(st.wm->tailWindow), "wm tail");
    ck.Eq(refIndex(Rd<uint32_t>(st.refWm, 0x58)), myIndex(st.wm->lastActive), "wm last active");
    ck.Eq(refIndex(Rd<uint32_t>(st.refWm, 0x5c)), myIndex(st.wm->activeWindow), "wm active");
    for (ExtraWindow& e : ex) ck.Eq(Rd<int32_t>(e.rw(), 4), e.mine->priority, "extra window priority");
}

void Teardown(Scene& sc, uistand::Stand& st) {
    if (sc.inWm) {
        ref::CallThis<void>(g::kRemoveWindow, static_cast<void*>(st.refWm), static_cast<void*>(sc.rw()));
        st.wm->RemoveWindow(sc.mine.get());
        sc.inWm = false;
    }
    std::memset(sc.rw() + 0x34, 0, 12);  // the vector is the test's
    for (auto& it : sc.items) {
        RefDestroy(it->ref());
        it->mine.reset();
    }
    // The image window's saved background (an open window that was never closed).
    const uint32_t bg = Rd<uint32_t>(sc.rw(), 0x44);
    if (bg) RefDestroy(reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(bg)));
}

// ---- operations ----

Message RandomMessage(std::mt19937& rng, Scene& sc, const Pools& pools, bool* textOut) {
    Message m;
    *textOut = false;
    // The slider mode: a keypad key right after a slider's state was set by a message (keyAccel finds the old state
    // differing from the current one at its start: onValueChanged and the callback before the step).
    if (g_sliderMode && g_keyAfterState) {
        g_keyAfterState = false;
        static const int kPad[] = {kKeyKp9, kKeyKp3, kKeyKp4, kKeyKp8, kKeyKp6, kKeyKp2};
        m.id = rng() % 2 ? kMsgKeyDown : kMsgKeyUp;
        m.codeX = kPad[rng() % (sizeof kPad / sizeof kPad[0])];
        return m;
    }
    // The entry mode, a stream of its own (0x5bade4 / 0x5baeb5): now and then a click on a scrolled entry, End, then a
    // run of 25..90 left presses in a row (two runs in three turn to 1..12 Backspaces once the cursor stands on the
    // start), so the cursor goes back past
    // the entry's display start (onKeyPress moves the start back to the cursor).
    if (g_entryMode) {
        static std::mt19937 run(0x5bade4u);
        int& left = g_leftRun;
        static int tail = 0;  // Backspaces once the cursor stands on the display start (0: lefts only)
        static bool end = false, back = false;
        static int atStart = 0;
        static const TextEntry* entry = nullptr;  // ours (the image's is equal: the same input)
        if (left == 0 && run() % 12 == 0) {
            // A left press on a scrolled entry first (textEntryWidget::main gives it the focus), then End.
            const Item* target = nullptr;
            for (const auto& it : sc.items)
                if (it->spec.scrolled && it->mine && (!target || run() % 2)) target = it.get();
            if (target) {
                left = Between(run, 25, 90);
                ++g_leftRuns;
                // Backspace at the end of the text moves the start back with it: the backspace arm needs the cursor
                // on the start first (lefts), then Backspace.
                tail = run() % 3 ? Between(run, 1, 12) : 0;
                back = false;
                atStart = 0;
                entry = dynamic_cast<const TextEntry*>(target->mine.get());
                end = true;
                const Widget& w = *target->mine;
                m.id = kMsgLeftDown;
                m.codeX = m.mouseX = sc.mine->x + w.x + Between(run, 0, std::max(0, int(w.width) - 1));
                m.codeY = m.mouseY = sc.mine->y + w.y + Between(run, 0, std::max(0, int(w.height) - 1));
                return m;
            }
        }
        if (end) {
            end = false;
            m.id = kMsgKeyDown;
            m.codeX = kKeyKp1;
            return m;
        }
        if (left > 0) {
            --left;
            ++g_leftRunPresses;
            // (one more left on the start first: the left arm's move of the start)
            if (tail && !back && entry && entry->cursorIndex > 0 && entry->cursorIndex <= entry->displayStart &&
                ++atStart >= 2) {
                back = true;
                left = std::min(left, tail);
            }
            m.id = kMsgKeyDown;
            m.codeX = back ? 0x0e : kKeyKp4;
            return m;
        }
    }
    auto pointInside = [&](int& px, int& py) {
        if (!sc.items.empty() && rng() % 4 != 0) {
            const Widget& w = *sc.items[rng() % sc.items.size()]->mine;
            px = sc.mine->x + w.x + Between(rng, -2, std::max(0, int(w.width)) + 1);
            py = sc.mine->y + w.y + Between(rng, -2, std::max(0, int(w.height)) + 1);
        } else {
            px = Between(rng, -10, 810);
            py = Between(rng, -10, 610);
        }
    };
    // HD.Misc.Misc's slider::main HiHook (0x5967d0 -> HD_SOD 0x01023270), a stream of its own: HD's wheel message on a
    // slider of two states or more, near it and off it.
    if (h3::mod::Current().hd.sliderWheel) {
        static std::mt19937 wheel(0x5967d0u);
        if (wheel() % (g_slidersOnly ? 2 : 6) == 0)
            for (const auto& it : sc.items)
                if (it->spec.kind == kSlider && it->spec.a > 1 && wheel() % 2) {
                    const Widget& w = *it->mine;
                    m.id = h3::ui::kMsgHdWheel;
                    m.codeX = Between(wheel, -4, 4);
                    m.mouseX = sc.mine->x + w.x + Between(wheel, -20, w.width + 20);
                    m.mouseY = sc.mine->y + w.y + Between(wheel, -20, w.height + 20);
                    ++g_wheels;
                    return m;
                }
    }
    const int kind = int(rng() % 10);
    if (kind < 3) {
        static const int kIds[] = {kMsgMouseMove, kMsgLeftDown, kMsgLeftUp, kMsgRightDown, kMsgRightUp};
        m.id = kIds[rng() % 5];
        pointInside(m.codeX, m.codeY);
        m.mouseX = m.codeX;
        m.mouseY = m.codeY;
        m.qualifier = rng() % 4 == 0 ? int(rng() % 0x400) : 0;
    } else if (kind < 5) {
        m.id = rng() % 2 ? kMsgKeyDown : kMsgKeyUp;
        static const int kKeys[] = {kKeyKp9, kKeyKp3, kKeyKp4, kKeyKp8, kKeyKp6, kKeyKp2, kKeyKp7, kKeyKp1,
                                    kKeyKpDecimal, 0x0e, 0x10, 0x1e, 0x2c, 0x39, 0x02, 0x0b, 0x1c, 0x01, 0x0f};
        bool hot = false;
        if (rng() % 3 == 0)
            for (auto& it : sc.items)
                if ((it->spec.kind == kButton || it->spec.kind == kTextButton) && rng() % 2) {
                    m.codeX = it->spec.c;
                    hot = true;
                    break;
                }
        if (!hot) m.codeX = kKeys[rng() % (sizeof kKeys / sizeof kKeys[0])];
        if (!hot && g_entryMode) {  // typing: letters, digits, punctuation, the editing keys
            static const int kTyping[] = {kKeyKp4, kKeyKp6, kKeyKp7, kKeyKp1, kKeyKpDecimal, 0x0e, 0x0e, 0x39, 0x1a,
                                          0x1b, 0x27, 0x28, 0x2b, 0x33, 0x34, 0x35, 0x0c, 0x0d};
            m.id = rng() % 5 ? kMsgKeyDown : kMsgKeyUp;
            m.codeX = rng() % 2 ? Between(rng, 0x02, 0x32) : kTyping[rng() % (sizeof kTyping / sizeof kTyping[0])];
        }
        m.qualifier = rng() % 4 == 0 ? kModShift : 0;
    } else {
        m.id = kMsgWidget;
        const int target = sc.items.empty() ? 0 : Between(rng, 0, int(sc.items.size()) - 1);
        Item* it = sc.items.empty() ? nullptr : sc.items[target].get();
        m.codeY = it && rng() % 6 != 0 ? it->spec.id : Between(rng, 0, 14);
        const Kind k = it ? it->spec.kind : kBorder;
        const bool isText = k == kText || k == kBackedText || k == kEntry || k == kTextButton;
        int command = int(rng() % 14);
        if (g_sliderMode && rng() % 2) command = 4;  // a slider's state
        switch (command) {
        case 0: m.codeX = kCmdDraw; break;
        case 1:
        case 2: {
            m.codeX = rng() % 2 ? kCmdSetStatus : kCmdClearStatus;
            static const int kFlags[] = {kStSelected, kStActive, kStDrawn, kStDimmed, kStHighlighted, kStDisabled,
                                         kStDimmedNoDraw, kStUpdate, kStDimmed | kStUpdate, kStActive | kStDrawn};
            m.extra = kFlags[rng() % (sizeof kFlags / sizeof kFlags[0])];
            break;
        }
        case 3: {
            static std::vector<std::string> pool;
            bool ascii = false;
            for (const auto& other : sc.items)
                if (other->spec.id == m.codeY && !other->spec.font.empty())
                    ascii |= pools.signedFonts.count(other->spec.font) != 0;
            pool.push_back(RandomText(rng, ascii));
            if (pool.size() > 4096) pool.erase(pool.begin(), pool.begin() + 2048);
            for (const auto& other : sc.items)
                if (other->spec.id == m.codeY && other->spec.scrolled) {
                    std::replace(pool.back().begin(), pool.back().end(), '\n', ' ');
                    // FULL-CRASH-14: no shorter than the entry's display start. textEntryWidget::setText (GOG 0x5bb950)
                    // keeps m_displayStart, and the next draw (0x5bb400) takes m_text.substr(m_displayStart) past the
                    // end: the image's string throws out_of_range, which nothing catches (the game ends; ours' substr
                    // throws alike). The pools follow the caches earlier tests leave, so only some orders got there.
                    const int16_t start = static_cast<const TextEntry&>(*other->mine).displayStart;
                    if (start > 0 && pool.back().size() < size_t(start)) pool.back().resize(size_t(start), ' ');
                }
            m.codeX = kCmdSetText;
            m.text = pool.back().c_str();
            break;
        }
        case 4:
            if (k == kIcon) {
                m.codeX = kCmdSetIconFrame;
                m.extra = int(rng() % 40);
            } else if (k == kSlider) {
                m.codeX = kCmdSetSliderState;
                m.extra = Between(rng, -3, 30);
                g_keyAfterState = g_sliderMode && rng() % 3 != 0;
            } else {
                // A text widget with the same id takes it as a font colour: an index past the font's palette
                // is undefined, so the value is always a valid colour (a frame takes it as a 16-bit pixel).
                m.codeX = kCmdSetColor;
                m.extra = rng() % 3 == 0 ? 0x100 | int(rng() % 255) : Between(rng, 1, 13);
                (void)isText;
            }
            break;
        case 5:
            if (k == kSlider) {
                m.codeX = kCmdSetSliderResolution;
                m.extra = Between(rng, -2, 25);
            } else if (k == kEntry) {
                m.codeX = kCmdSetTextLen;
                m.extra = Between(rng, 0, 40);
            } else {
                m.codeX = kCmdSetColorize;
                m.extra = int(rng() % 2);
            }
            break;
        case 6:
            if (!isText && it) {  // a text widget's glyphs could leave the screen; others stay on it
                m.codeX = kCmdSetX + int(rng() % 2);
                const Widget& w = *it->mine;
                m.extra = m.codeX == kCmdSetX ? Between(rng, 0, std::max(0, 800 - w.width)) - sc.mine->x
                                              : Between(rng, 0, std::max(0, 600 - w.height)) - sc.mine->y;
            } else {
                m.codeX = kCmdDraw;
            }
            break;
        case 7: m.codeX = kCmdSetFocus; break;
        case 8:
            m.codeX = kCmdGetText;
            *textOut = k == kEntry;
            break;
        case 9:
            m.codeX = kCmdSetPlayerColors;
            m.extra = int(rng() % 8);
            break;
        case 10:
            if (k == kBitmap && !pools.pcx.empty()) {
                const std::string& n = pools.pcx[rng() % pools.pcx.size()];
                const auto wh = pools.size.at(n);
                m.codeX = wh.first >= it->mine->width && wh.second >= it->mine->height ? kCmdSetImage : kCmdDraw;
                m.text = n.c_str();
            } else if (k == kButton || k == kTextButton) {
                m.codeX = kCmdSetIconName;
                m.text = pools.interfaces[rng() % pools.interfaces.size()].c_str();
            } else {
                m.codeX = kCmdDraw;
            }
            break;
        case 12:  // a palette by name: picture, icon and button widgets take it (bitmapBorder / iconWidget /
                  // button::main's GetPalette and SetPalette arms); a 16-bit picture ignores it
            if (!pools.palettes.empty()) {
                m.codeX = kCmdSetPalette;
                m.text = pools.palettes[rng() % pools.palettes.size()].c_str();
            } else {
                m.codeX = kCmdDraw;
            }
            break;
        case 13:
            if (k == kIcon) {  // a sequence the icon's DEF has (iconWidget::main's arm), or its own DEF again
                if (rng() % 2) {
                    m.codeX = kCmdSetIconSequence;
                    m.extra = int(rng() % 12);
                } else {
                    m.codeX = kCmdSetIconName;
                    m.text = it->spec.image.c_str();
                }
            } else if (k == kBitmap16 && !pools.pcx24.empty()) {  // bitmapBorder16::main's new picture
                // A picture at least as large as the widget (several tries), or the widget's own one again.
                const std::string* n = &pools.pcx24[rng() % pools.pcx24.size()];
                for (int t = 0; t < 8; ++t) {
                    const auto wh = pools.size.at(*n);
                    if (wh.first >= it->mine->width && wh.second >= it->mine->height) break;
                    n = &pools.pcx24[rng() % pools.pcx24.size()];
                }
                if (rng() % 4 == 0 && !it->spec.image.empty()) n = &it->spec.image;
                m.codeX = kCmdSetImage;
                m.text = n->c_str();
            } else {
                m.codeX = kCmdDraw;
            }
            break;
        default: m.codeX = rng() % 2 ? kCmdActivate : 99; break;
        }
        // Every widget with the id takes the command: commands undefined for one of them in the original become a
        // plain redraw - player colours of a picture widget without a picture, a picture smaller than a picture
        // widget (or a 16-bit picture widget given an 8-bit name), a new DEF for an icon (its frame may not exist),
        // a move of a text widget (its glyphs could leave the screen).
        for (const auto& other : sc.items) {
            if (other->spec.id != m.codeY) continue;
            const Kind ok = other->spec.kind;
            const Widget& ow = *other->mine;
            switch (m.codeX) {
            case kCmdSetPlayerColors:
                if (ok == kBitmap && !static_cast<const BitmapBorder&>(ow).image) m.codeX = kCmdDraw;
                break;
            case kCmdSetImage: {
                // An 8-bit name for a 16-bit picture widget (or a 24-bit one for an 8-bit widget), or a picture
                // smaller than the widget: undefined in the original.
                const bool name24 =
                    m.text && std::find(pools.pcx24.begin(), pools.pcx24.end(), std::string(m.text)) != pools.pcx24.end();
                if ((ok == kBitmap16) != name24 && (ok == kBitmap || ok == kBitmap16)) m.codeX = kCmdDraw;
                if ((ok == kBitmap || ok == kBitmap16) && m.text && m.codeX == kCmdSetImage) {
                    const auto wh = pools.size.at(m.text);
                    if (wh.first < ow.width || wh.second < ow.height) m.codeX = kCmdDraw;
                }
                break;
            }
            case kCmdSetIconName:
                // An icon keeps its frame and sequence: only its own DEF again is defined for it.
                if (ok == kIcon && !(m.text && other->spec.image == m.text)) m.codeX = kCmdDraw;
                if ((ok == kButton || ok == kTextButton) && m.text &&
                    std::find(pools.interfaces.begin(), pools.interfaces.end(), std::string(m.text)) ==
                        pools.interfaces.end())
                    m.codeX = kCmdDraw;
                break;
            case kCmdSetIconSequence:
                // A sequence the DEF lacks: the frame's modulo divides by zero in the original.
                if (ok == kIcon) {
                    const auto& icon = static_cast<const IconWidget&>(ow);
                    if (!icon.sprite || SpriteFrames(*icon.sprite, m.extra & 0xffff) <= 0) m.codeX = kCmdDraw;
                }
                break;
            case kCmdSetX:
            case kCmdSetY:
                if (ok == kText || ok == kBackedText || ok == kEntry || ok == kTextButton) m.codeX = kCmdDraw;
                break;
            default: break;
            }
        }
        if (m.codeX == kCmdDraw) m.text = nullptr;
    }
    return m;
}

// The press loops of buttons and sliders read the queue until a button comes up: a left press always comes with a
// few moves and the release, posted to both queues.
void PostGesture(std::mt19937& rng, uistand::Stand& st, const Message& down) {
    const int moves = int(rng() % 4);
    for (int i = 0; i < moves; ++i) {
        Message mv;
        mv.id = kMsgMouseMove;
        mv.codeX = mv.mouseX = down.codeX + Between(rng, -30, 30);
        mv.codeY = mv.mouseY = down.codeY + Between(rng, -30, 30);
        st.PostRef(mv);
        st.input->Post(mv);
    }
    Message up;
    up.id = rng() % 6 == 0 ? kMsgRightUp : kMsgLeftUp;
    up.codeX = up.mouseX = down.codeX + Between(rng, -5, 5);
    up.codeY = up.mouseY = down.codeY + Between(rng, -5, 5);
    up.qualifier = rng() % 3 == 0 ? kModRight : 0;
    st.PostRef(up);
    st.input->Post(up);
    if (up.id == kMsgRightUp) {  // a right release does not end the loop of a slider... the left one does
        Message l = up;
        l.id = kMsgLeftUp;
        st.PostRef(l);
        st.input->Post(l);
    }
}

}  // namespace

namespace {
void RunWidgetScenes(uint32_t seed, int cases);
}  // namespace

// Two DEFs whose frames share names with different pictures (125 names in the sprite archive): the DEF loaded second
// takes the first one's frames from the cache, in the image and in ours - so a DEF an earlier test left in one of the
// caches changes what a later test draws. MakePools leaves such DEFs out (SharesFrameName): Diff_UiDialogLoop's
// ScnrVL.def button after a test that left ScnrVict.def's frames was drawn with another picture.
TEST(Diff_UiSharedFrameNames) {
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("GOG with game data only");
    constexpr ref::Addr kLoadDef = {0x55c9c0, 0};  // fastcall ResourceManager::GetSprite(name)
    auto load = [&](const char* n) { return ref::CallFast<uint8_t*>(uint32_t(kLoadDef), n); };
    auto release = [](uint8_t* d) {  // resource::dispose, the second virtual function
        if (d) ref::CallThis<void>(RdA<uint32_t>(Rd<uint32_t>(d, 0) + 4), static_cast<void*>(d));
    };
    auto frame = [](const uint8_t* d, size_t i) {  // group 0's frame
        const uint32_t group = RdA<uint32_t>(Rd<uint32_t>(d, 0x1c));
        return RdA<uint32_t>(RdA<uint32_t>(group + 8) + uint32_t(4 * i));
    };
    static const char* const kPairs[][2] = {{"ScnrVict.def", "ScnrVL.def"}, {"ScnrLoss.def", "ScnrVL.def"}};
    for (const auto& pair : kPairs) {
        // The names of the first DEF's frames, as our cache holds them.
        res::Def* a = res::LoadDef(st.ctx, pair[0]);
        CHECK(a != nullptr);
        if (!a) return;
        std::set<std::string> names;
        for (const res::DefFrame* f : a->groups[0].frames) {
            std::string low = f->Name();
            for (char& c : low) c = char(std::tolower(static_cast<unsigned char>(c)));
            names.insert(low);
        }
        res::Def* b = res::LoadDef(st.ctx, pair[1]);
        uint8_t* ra = load(pair[0]);
        uint8_t* rb = load(pair[1]);
        CHECK(b != nullptr && ra != nullptr && rb != nullptr);
        if (!b || !ra || !rb) return;
        CHECK(SharesFrameName(*b, names));
        // The same frames of the second DEF are the first one's on both sides.
        int shared = 0;
        const auto& fa = a->groups[0].frames;
        const auto& fb = b->groups[0].frames;
        for (size_t i = 0; i < fb.size(); ++i)
            for (size_t j = 0; j < fa.size(); ++j) {
                const bool ours = fb[i] == fa[j], theirs = frame(rb, i) == frame(ra, j);
                CHECK(ours == theirs);
                shared += theirs;
            }
        std::printf("  %s after %s: %d shared frames of %zu\n", pair[1], pair[0], shared, fb.size());
        CHECK(shared > 0);
        release(rb);
        release(ra);
        st.cache.Release(b);
        st.cache.Release(a);
    }
}

TEST(Diff_UiWidgets) { RunWidgetScenes(7301, test::Cases(2000)); }

// The entry mode (g_entryMode): long texts scrolled in narrow entries, typed into, edited and moved through.
TEST(Diff_UiTextEntryKeys) {
    g_entryMode = true;
    g_scrolledEntries = 0;
    g_leftRun = g_leftRuns = g_leftRunPresses = 0;
    RunWidgetScenes(7331, test::Cases(600));
    g_leftRun = 0;
    g_entryMode = false;
    std::printf("  TH-F18: %d entries with m_type 3 (the scrolled arms); %d runs of left / Backspace presses (%d presses)\n",
                g_scrolledEntries, g_leftRuns, g_leftRunPresses);
    CHECK(g_scrolledEntries > 0);
}

// The slider mode (g_sliderMode, UI round 10): vertical sliders with hot keys and callbacks, their states set by
// messages and stepped by the keypad (slider::keyAccel GOG 0x596230's callback arms).
TEST(Diff_Uitest10_SliderKeys) {
    g_sliderMode = true;
    RunWidgetScenes(7391, test::Cases(300));
    g_sliderMode = false;
}

// HD's wheel over the sliders (HD.Misc.Misc's HiHook on slider::main, ENG 0x5967d0): the stand's run with the setting on.
TEST(Diff_UiSliderWheel) {
    if (!h3::mod::Current().hd.sliderWheel) SKIP("HD's stand with HD.Misc.Misc only");
    g_sliderMode = g_slidersOnly = true;
    g_wheels = 0;
    RunWidgetScenes(7411, test::Cases(300));
    g_sliderMode = g_slidersOnly = false;
    CHECK(g_wheels > 0);
}

// The scroller mode (g_scrollerMode): scrollers with empty texts and below one line, setText on them (type_text_scroller
// GOG 0x5b9fb0 / open 0x5ba2e0 / main 0x5ba4c0 / setText 0x5ba6e0 over empty line vectors).
TEST(Diff_UiScrollerTexts) {
    g_scrollerMode = true;
    RunWidgetScenes(7351, test::Cases(400));
    g_scrollerMode = false;
}

namespace {
// One of uitest10's operations: the status helpers and the four-argument broadcast (to a focus id no widget has,
// now and then: their search loops' end), or an extra window into the window manager or out of it.
void ExtraOp(Checker& ck, uistand::Stand& st, Scene& sc, std::vector<ExtraWindow>& ex, std::mt19937& extra,
             int* counts, const Pools& pools) {
    // uitest11 (a stream of its own): a message to the window while its widgets sleep (heroWindow::sleepAllWidgets:
    // the widgets' main return 0 at once - a dialog's parent window), or WIDGET_SET_WIDTH (61) to a widget's id
    // (widget::main's arm; the width only shrinks: every widget stays drawable on the screen).
    std::mt19937& more = g_more;
    if (more() % 3 == 0) {
        if (more() % 2 == 0) {
            bool textOut = false;
            Message m = RandomMessage(more, sc, pools, &textOut);
            // A press needs its release queued (a slider's drag loop polls the input until it comes).
            if (m.id == kMsgLeftDown) PostGesture(more, st, m);
            RefMessage r = uistand::ToRef(m, 0);
            ck.log.push_back("asleep: " + MsgText(m));
            if (std::getenv("H3_TRACE")) std::fprintf(stderr, "%s %s\n", ck.where.c_str(), ck.log.back().c_str());
            // The same clock on both sides (a button's wake-up and repeat timers read it).
            const uint32_t clock0 = uint32_t(more());
            uistand::g_clock = clock0;
            ref::CallThis<void>(g::kSleepAllWidgets, static_cast<void*>(sc.rw()), 1);
            const int rr = ref::CallThis<int>(g::kBroadcast, static_cast<void*>(sc.rw()), static_cast<void*>(&r));
            ref::CallThis<void>(g::kSleepAllWidgets, static_cast<void*>(sc.rw()), 0);
            uistand::g_clock = clock0;
            sc.mine->SleepAllWidgets(true);
            const int mr = sc.mine->BroadcastMessage(m);
            sc.mine->SleepAllWidgets(false);
            ck.Eq(rr, mr, "asleep result");
            CompareMessage(ck, r, m, textOut);
            ++counts[5];
        } else if (!sc.items.empty()) {
            // Only the widgets whose drawing does not depend on the width's lower bound (no texts: a box narrower
            // than a glyph; no sliders: the bar between the arrows).
            const auto shrinkable = [](Kind k) {
                return k == kBorder || k == kFrame || k == kBitmap || k == kBitmap16 || k == kIcon || k == kButton;
            };
            Item& it = *sc.items[more() % sc.items.size()];
            if (!shrinkable(it.spec.kind)) return;
            Message m;
            m.id = kMsgWidget;
            m.codeX = kCmdSetWidth;
            m.codeY = more() % 6 ? it.spec.id : Between(more, 0, 14);
            m.extra = Between(more, 1, std::max(1, int(it.mine->width)));
            // Several widgets can share an id: none may grow.
            for (const auto& o : sc.items)
                if (o->spec.id == m.codeY) {
                    if (!shrinkable(o->spec.kind)) return;
                    m.extra = std::min(m.extra, std::max(1, int(o->mine->width)));
                }
            RefMessage r = uistand::ToRef(m, 0);
            ck.log.push_back("set width " + MsgText(m));
            if (std::getenv("H3_TRACE")) std::fprintf(stderr, "%s %s\n", ck.where.c_str(), ck.log.back().c_str());
            const uint32_t clock0 = uint32_t(more());
            uistand::g_clock = clock0;
            const int rr = ref::CallThis<int>(g::kBroadcast, static_cast<void*>(sc.rw()), static_cast<void*>(&r));
            uistand::g_clock = clock0;
            const int mr = sc.mine->BroadcastMessage(m);
            ck.Eq(rr, mr, "set width result");
            CompareMessage(ck, r, m, false);
            ++counts[5];
        }
        return;
    }
    if (extra() % 2 == 0) {
        if (extra() % 2 == 0) {
            const int focus = 40 + int(extra() % 4);  // no widget has these ids
            ck.log.push_back("setFocus " + std::to_string(focus));
            ref::CallThis<void>(g::kSetFocus, static_cast<void*>(sc.rw()), focus);
            sc.mine->SetFocus(focus);
            ++counts[1];
        }
        const int kind = int(extra() % 3), id = Between(extra, 0, 14);
        static const int kStatus[] = {kStActive, kStDimmed, kStDisabled, kStHighlighted, kStSelected};
        const int status = kStatus[extra() % 5];
        ck.log.push_back("status helper " + std::to_string(kind) + " " + std::to_string(id) + " " + std::to_string(status));
        int rr = 0, mr = 0;
        if (kind == 0) {
            const int cmd = extra() % 2 == 0 ? kCmdSetStatus : kCmdClearStatus;
            rr = ref::CallThis<int>(g::kBroadcast4, static_cast<void*>(sc.rw()), int(kMsgWidget), cmd, id, status);
            mr = sc.mine->BroadcastMessage(kMsgWidget, cmd, id, status);
        } else if (kind == 1) {
            rr = ref::CallThis<int>(g::kSetStatus, static_cast<void*>(sc.rw()), id, status);
            mr = sc.mine->WidgetSetStatus(id, status);
        } else {
            rr = ref::CallThis<int>(g::kClearStatus, static_cast<void*>(sc.rw()), id, status);
            mr = sc.mine->WidgetClearStatus(id, status);
        }
        ck.Eq(rr, mr, "status helper result");
        ++counts[0];
        return;
    }
    if (ex.empty()) {
        for (int i = 0; i < 2; ++i) {
            ExtraWindow e;
            const int x = Between(extra, 0, 600), y = Between(extra, 0, 400);
            const int w = Between(extra, 20, 200), h = Between(extra, 20, 200);
            ref::CallThis<void*>(g::kWindow, static_cast<void*>(e.rw()), x, y, w, h, 0);
            e.mine = std::make_unique<Window>(st.ui, x, y, w, h, 0);
            ex.push_back(std::move(e));
        }
    }
    ExtraWindow& e = ex[extra() % ex.size()];
    if (!InWm(st, e.mine.get())) {
        const int prio = extra() % 3 == 0 ? -1 : Between(extra, 0, 6);
        const int update = int(extra() % 2);
        ck.log.push_back("addWindow extra " + std::to_string(prio) + " " + std::to_string(update));
        // A priority below every window's goes in before the head without linking the old head back (the original's
        // bug: removing the old head later as the tail dereferences NULL): such a window is taken out again at once
        // (the head's removal relinks the chain).
        bool beforeHead = prio != -1 && st.wm->headWindow != nullptr;
        for (const Window* p = st.wm->headWindow; p && beforeHead; p = p->nextWindow) beforeHead = p->priority > prio;
        ref::CallThis<void>(g::kAddWindow, static_cast<void*>(st.refWm), static_cast<void*>(e.rw()), prio, update);
        st.wm->AddWindow(e.mine.get(), prio, update != 0);
        ++counts[4];
        if (beforeHead && InWm(st, e.mine.get())) {
            CompareWmChain(ck, st, sc, ex);
            ck.log.push_back("removeWindow extra (the new head)");
            ref::CallThis<void>(g::kRemoveWindow, static_cast<void*>(st.refWm), static_cast<void*>(e.rw()));
            st.wm->RemoveWindow(e.mine.get());
            ++counts[2];
        }
    } else {
        ck.log.push_back("removeWindow extra");
        ref::CallThis<void>(g::kRemoveWindow, static_cast<void*>(st.refWm), static_cast<void*>(e.rw()));
        st.wm->RemoveWindow(e.mine.get());
        ++counts[2];
    }
}

// The scroller mode: the same values in the click fields of a scroller's slider on both sides (the fields the
// original's constructor leaves to the heap: once the cause of an order-dependent failure, re/notes/scroller-flake.md).
// A selected slider's draw (slider::draw GOG 0x596c40) picks the pressed arrow frames from them: values before the
// top arrow, at and past both knob bounds, the image heap's 10037,17333 of the failure; then, now and then, the slider
// is selected and drawn at once on both sides.
void ScrollerClicks(Checker& ck, Scene& sc, std::mt19937& clicks, int* counts) {
    for (auto& it : sc.items) {
        if (it->spec.kind != kScroller || clicks() % 3) continue;
        TextSlider& s = *static_cast<TextScroller&>(*it->mine).slider;
        uint8_t* inner = reinterpret_cast<uint8_t*>(static_cast<uintptr_t>(Rd<uint32_t>(it->ref(), 0x54)));
        const int lo = s.knobStart, hi = s.length - s.knobStart;
        const int picks[] = {-30000, -1, 0, lo - 1, lo, lo + 1, hi - 1, hi, hi + 1, 10037, 17333, 32767};
        auto pick = [&](int base) {
            return int16_t(clicks() % 4 == 0 ? int(clicks() % 0x10000) - 0x8000
                                             : picks[clicks() % (sizeof picks / sizeof picks[0])] + base);
        };
        s.clickX = pick(clicks() % 2 ? s.x : 0);
        s.clickY = pick(clicks() % 2 ? s.y : 0);
        std::memcpy(inner + 0x58, &s.clickX, 2);
        std::memcpy(inner + 0x5a, &s.clickY, 2);
        ck.log.push_back("slider clicks " + std::to_string(it->spec.id) + " " + std::to_string(s.clickX) + " " +
                         std::to_string(s.clickY));
        ++counts[0];
        // Drawn only in a window (the scroller opened: its slider has a parent); a hidden one too (the draw itself
        // does not look at the status).
        if (!s.parent || clicks() % 3 == 0) continue;
        s.status = int16_t(s.status | kStSelected);
        inner[0x16] = uint8_t(inner[0x16] | kStSelected);
        ck.log.push_back("slider selected and drawn " + std::to_string(it->spec.id));
        ref::CallThis<void>(g::kSliderDraw, static_cast<void*>(inner));
        s.Draw();
        ++counts[1];
    }
}

void RunWidgetScenes(uint32_t seed, int n) {
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("GOG with game data only");
    // The scenes build the image's widgets in this test's buffers and never run their destructors: every picture and
    // sprite the image loaded for them stays in its cache with the references they took (ours keep the references our
    // widgets leave as the original's do, in the stand's cache that lives as long as the process). Left there, a later
    // test's DEF takes such a picture as one of its frames - the original looks a DEF's frames up in the cache by name,
    // and the bitmap archive holds pictures named as frames (UNIVGOLD.PCX is Univcolr.def's frame 0:
    // Diff_TownUniversity drew the picture after Diff_UiScrollerTexts left it, or died), and a picture a scene drew into
    // stays changed. At the end the DEFs and pictures this test added are released on both sides (the fonts and texts
    // stay: the image's globals use them).
    struct ReleaseScenePictures {
        res::ResourceCache& cache;
        std::set<std::string> before, oursBefore;
        explicit ReleaseScenePictures(res::ResourceCache& c) : cache(c) {
            for (const ref::RefCacheEntry& e : ref::RefCacheItems()) before.insert(Lower(e.key));
            for (const auto& kv : cache.Items()) oursBefore.insert(Lower(kv.first));
        }
        static bool Added(const std::set<std::string>& was, const std::string& k, const char* ext) {
            return !was.count(k) && k.size() >= 4 && k.compare(k.size() - 4, 4, ext) == 0;
        }
        static std::string Lower(std::string k) {
            for (char& c : k) c = char(std::tolower(static_cast<unsigned char>(c)));
            return k;
        }
        bool Release(const char* ext) {  // one added entry of that extension released; false when none is left
            for (const ref::RefCacheEntry& e : ref::RefCacheItems()) {
                const std::string k = Lower(e.key);
                if (!Added(before, k, ext) || !e.item) continue;
                ref::CallThis<void>((*reinterpret_cast<uint32_t* const*>(e.item))[1], e.item);  // its release (slot 1)
                return true;
            }
            return false;
        }
        bool ReleaseOurs(const char* ext) {
            for (res::ResourceItem* it : cache.MutableItems())
                if (Added(oursBefore, Lower(it->Name()), ext)) {
                    cache.Release(it);
                    return true;
                }
            return false;
        }
        ~ReleaseScenePictures() {
            for (int guard = 0; guard < 100000 && Release(".def"); ++guard) {
            }
            for (int guard = 0; guard < 100000 && Release(".pcx"); ++guard) {
            }
            for (int guard = 0; guard < 100000 && ReleaseOurs(".def"); ++guard) {
            }
            for (int guard = 0; guard < 100000 && ReleaseOurs(".pcx"); ++guard) {
            }
        }
    } releaseScenePictures(st.cache);
    std::mt19937 rng(seed);
    g_specialRng.seed(8807);
    g_more.seed(0x11a7u);
    g_lowScroller.seed(0x5ba858u);
    g_keyAfterState = false;
    const Pools pools = MakePools(st, rng);
    if (pools.fonts.empty() || pools.interfaces.empty() || pools.pcx.empty()) SKIP("no resources");
    Checker ck;
    int ops = 0, scenes = 0, sliderCalls = 0;
    // uitest10's operations on a stream of their own (the scenes keep their draws).
    std::mt19937 extra(seed ^ 0x75a10u);
    std::vector<ExtraWindow> extraWindows;
    int extraCounts[6] = {};  // status helpers, focus on a missing id, windows removed, low widgets, windows added
    // The scroller mode: the click fields of the scrollers' sliders (left unset by the original) on a stream of their own.
    std::mt19937 clicks(seed ^ 0xc11c5u);
    int clickCounts[2] = {};  // click fields written, selected sliders drawn
    std::mt19937 helpRng(seed ^ 0x18e1u);
    int helpCounts[4] = {};  // right clicks over an empty right-click text, an empty rollover, a text, none
    for (int sceneNo = 0; sceneNo < n && ck.bad < 12; ++sceneNo) {
        st.Reset(rng());
        Scene sc;
        ck.log.clear();
        ck.where = "scene " + std::to_string(sceneNo) + " build";
        Build(sc, st, pools, rng, rng() % 2 == 0);
        ++scenes;
        g_refSliderWindow = sc.rw();
        g_mySliderWindow = sc.mine.get();
        g_refSliderCalls.clear();
        g_mySliderCalls.clear();
        if (g_scrollerMode) ScrollerClicks(ck, sc, clicks, clickCounts);
        CompareAll(ck, st, sc);
        const int steps = Between(rng, 1, 25);
        for (int step = 0; (step < steps || g_leftRun > 0) && ck.bad < 12; ++step) {
            int op = int(rng() % 13);
            if (g_leftRun > 0) op = 1;  // a run of left / Backspace presses goes on (RandomMessage)
            ck.where = "scene " + std::to_string(sceneNo) + " step " + std::to_string(step) + " op " + std::to_string(op);
            if (std::getenv("H3_TRACE")) std::fprintf(stderr, "%s\n", ck.where.c_str());
            const uint32_t clock0 = uint32_t(rng());
            ++ops;
            switch (op) {
            case 0: {  // drawWindow
                const bool update = rng() % 2 == 0;
                int lo = kAllWidgetsLow, hi = kAllWidgetsHigh;
                if (rng() % 3 == 0) {
                    lo = Between(rng, 0, 8);
                    hi = lo + Between(rng, 0, 6);
                }
                ck.log.push_back("drawWindow " + std::to_string(update) + " " + std::to_string(lo) + " " + std::to_string(hi));
                uistand::g_clock = clock0;
                ref::CallThis<void>(g::kDrawWindow, static_cast<void*>(sc.rw()), int(update), lo, hi);
                uistand::g_clock = clock0;
                sc.mine->DrawWindow(update, lo, hi);
                break;
            }
            case 1:
            case 2:
            case 3:
            case 4:
            case 5: {  // a message to the window (or, when it is in the manager, through the manager)
                bool textOut = false;
                Message m = RandomMessage(rng, sc, pools, &textOut);
                if (m.id == kMsgLeftDown) PostGesture(rng, st, m);
                RefMessage r = uistand::ToRef(m, 0);
                const bool viaWm = sc.inWm && rng() % 2 == 0;
                ck.log.push_back(std::string(viaWm ? "wm " : "window ") + MsgText(m));
                uistand::g_clock = clock0;
                const int rr = viaWm ? ref::CallThis<int>(g::kWmMain, static_cast<void*>(st.refWm), static_cast<void*>(&r))
                                     : ref::CallThis<int>(g::kBroadcast, static_cast<void*>(sc.rw()), static_cast<void*>(&r));
                uistand::g_clock = clock0;
                const int mr = viaWm ? st.wm->Main(m) : sc.mine->BroadcastMessage(m);
                ck.Eq(rr, mr, "result");
                CompareMessage(ck, r, m, textOut);
                break;
            }
            case 6: {  // findWidget
                const int mx = Between(rng, -10, 810), my = Between(rng, -10, 610);
                ck.Eq(ref::CallThis<int>(g::kFindWidget, static_cast<void*>(sc.rw()), mx, my), sc.mine->FindWidget(mx, my),
                      "findWidget");
                break;
            }
            case 7: {  // setFocus
                const int id = rng() % 4 == 0 ? -1 : Between(rng, 0, 12);
                ck.log.push_back("setFocus " + std::to_string(id));
                uistand::g_clock = clock0;
                ref::CallThis<void>(g::kSetFocus, static_cast<void*>(sc.rw()), id);
                uistand::g_clock = clock0;
                sc.mine->SetFocus(id);
                break;
            }
            case 8:  // removeWidget (rarely: removing the head empties the whole chain)
                if (!sc.items.empty() && rng() % 3 == 0) {
                    Item& it = *sc.items[rng() % sc.items.size()];
                    bool linked = false;  // removing a widget twice is undefined in the original
                    for (Widget* p = sc.mine->headWidget; p; p = p->next) linked |= p == it.mine.get();
                    if (!linked) break;
                    ck.log.push_back("removeWidget " + std::to_string(it.spec.id));
                    ref::CallThis<void>(g::kRemoveWidget, static_cast<void*>(sc.rw()), static_cast<void*>(it.ref()));
                    sc.mine->RemoveWidget(it.mine.get());
                }
                break;
            case 9:
            case 10:  // into the window manager / out of it
                uistand::g_clock = clock0;
                if (!sc.inWm) {
                    const bool update = rng() % 2 == 0;
                    ref::CallThis<void>(g::kAddWindow, static_cast<void*>(st.refWm), static_cast<void*>(sc.rw()), -1,
                                        int(update));
                    uistand::g_clock = clock0;
                    st.wm->AddWindow(sc.mine.get(), -1, update);
                    ck.log.push_back("addWindow " + std::to_string(update));
                    sc.inWm = true;
                } else if (rng() % 3 == 0) {
                    ref::CallThis<void>(g::kRemoveWindow, static_cast<void*>(st.refWm), static_cast<void*>(sc.rw()));
                    uistand::g_clock = clock0;
                    st.wm->RemoveWindow(sc.mine.get());
                    sc.inWm = false;
                    ck.log.push_back("removeWindow");
                }
                break;
            case 12: {  // centerWindow: a window with a saved background moves (only where every widget stays on the
                        // screen: the fills do not clip a negative position and the fonts nothing)
                if (!sc.inWm || !(sc.mine->type & kWinSaveBackground)) break;
                const int cx = rng() % 3 == 0 ? -1 : Between(rng, -50, 800), cy = rng() % 3 == 0 ? -1 : Between(rng, -50, 600);
                int nx = cx == -1 ? (800 - sc.mine->width) / 2 : cx, ny = cy == -1 ? (600 - sc.mine->height) / 2 : cy;
                nx = std::max(nx, 0);
                ny = std::max(ny, 0);
                if (sc.mine->width + nx > 800) nx = 800 - sc.mine->width;
                if (sc.mine->height + ny > 600) ny = 600 - sc.mine->height;
                bool safe = nx >= 0 && ny >= 0;
                for (const auto& it : sc.items) {
                    const Widget& w = *it->mine;
                    const int wx = nx + w.x, wy = ny + w.y;
                    const Kind k = it->spec.kind;
                    const bool text = k == kText || k == kBackedText || k == kEntry || k == kTextButton || k == kScroller;
                    if (text ? (wx < 20 || wy < 20 || wx + w.width > 780 || wy + w.height > 520)
                             : (wx < 0 || wy < 0 || wx + w.width > 800 || wy + w.height > 600))
                        safe = false;
                }
                if (!safe) break;
                ck.log.push_back("centerWindow " + std::to_string(cx) + " " + std::to_string(cy));
                uistand::g_clock = clock0;
                ref::CallThis<void>(g::kCenterWindow, static_cast<void*>(sc.rw()), cx, cy);
                uistand::g_clock = clock0;
                sc.mine->CenterWindow(cx, cy);
                break;
            }
            case 11:
                if (g_scrollerMode) {  // setText on a scroller: an empty text, or new lines for one with line widgets
                    Item* target = nullptr;
                    for (const auto& it : sc.items)
                        if (it->spec.kind == kScroller && (!target || rng() % 2)) target = it.get();
                    if (!target) break;
                    auto* scroller = static_cast<TextScroller*>(target->mine.get());
                    static std::string text;
                    text.clear();
                    if (!scroller->lineWidgets.empty() && rng() % 3)
                        for (int k = Between(rng, 1, 6); k > 0; --k)
                            text += " " + RandomText(rng, pools.signedFonts.count(target->spec.font) != 0);
                    // uitest14 (a stream of its own): now and then a scroller without line widgets (lower than one
                    // line) gets a text and at once an empty one again: the first setText counts the lines against a
                    // line vector never allocated (type_text_scroller::setText's size() of NULL, GOG 0x5ba858), the
                    // second hides the slider again before anything draws it (its knob would not fit).
                    const bool lowText = scroller->lineWidgets.empty() && g_lowScroller() % 3 == 0;
                    if (lowText) {
                        std::string words;
                        for (int k = Between(g_lowScroller, 1, 4); k > 0; --k)
                            words += " " + RandomText(g_lowScroller, pools.signedFonts.count(target->spec.font) != 0);
                        ck.log.push_back("setText low " + std::to_string(target->spec.id) + " (" +
                                         std::to_string(words.size()) + ")");
                        uistand::g_clock = clock0;
                        ref::CallThis<void>(g::kScrollerSetText, static_cast<void*>(target->ref()), words.c_str());
                        uistand::g_clock = clock0;
                        scroller->SetText(words.c_str());
                    }
                    ck.log.push_back("setText " + std::to_string(target->spec.id) + " (" + std::to_string(text.size()) + ")");
                    uistand::g_clock = clock0;
                    ref::CallThis<void>(g::kScrollerSetText, static_cast<void*>(target->ref()), text.c_str());
                    uistand::g_clock = clock0;
                    scroller->SetText(text.c_str());
                    break;
                }
                [[fallthrough]];
            default: {  // a press and release on a random widget
                if (sc.items.empty()) break;
                const Widget& w = *sc.items[rng() % sc.items.size()]->mine;
                Message m;
                m.id = kMsgLeftDown;
                m.codeX = m.mouseX = sc.mine->x + w.x + Between(rng, 0, std::max(0, w.width - 1));
                m.codeY = m.mouseY = sc.mine->y + w.y + Between(rng, 0, std::max(0, w.height - 1));
                PostGesture(rng, st, m);
                ck.log.push_back("press " + MsgText(m));
                RefMessage r = uistand::ToRef(m, 0);
                uistand::g_clock = clock0;
                const int rr = ref::CallThis<int>(g::kBroadcast, static_cast<void*>(sc.rw()), static_cast<void*>(&r));
                uistand::g_clock = clock0;
                const int mr = sc.mine->BroadcastMessage(m);
                ck.Eq(rr, mr, "press result");
                CompareMessage(ck, r, m, false);
                break;
            }
            }
            CompareAll(ck, st, sc);
            // The sliders' callbacks (the slider mode): the same calls with the same states, in the same order.
            ck.Eq(g_refSliderCalls.size(), g_mySliderCalls.size(), "slider callbacks");
            for (size_t i = 0; i < std::min(g_refSliderCalls.size(), g_mySliderCalls.size()); ++i) {
                ck.Eq(g_refSliderCalls[i].state, g_mySliderCalls[i].state, "slider callback state");
                ck.Eq(int(g_refSliderCalls[i].parentIsScene), int(g_mySliderCalls[i].parentIsScene),
                      "slider callback parent");
            }
            sliderCalls += int(g_refSliderCalls.size());
            g_refSliderCalls.clear();
            g_mySliderCalls.clear();
            if (extra() % 5 == 0) {
                ck.where += " extra";
                ExtraOp(ck, st, sc, extraWindows, extra, extraCounts, pools);
                CompareAll(ck, st, sc);
                CompareWmChain(ck, st, sc, extraWindows);
            }
            // uitest18, a stream of its own: a right click on a widget of a CHeroWindowEx whose help texts are set
            // here - an empty right-click text, no right-click text and an empty rollover, a real text or none
            // (CHeroWindowEx::processRightSelect: the strlen 0 arm GOG 0x5ff7e4, the popup, the NULL arms).
            if (auto* ex = dynamic_cast<WindowEx*>(sc.mine.get()); ex && !sc.items.empty() && helpRng() % 6 == 0) {
                Item& it = *sc.items[helpRng() % sc.items.size()];
                static const char kEmpty[] = "", kHelp[] = "A right click's help text.";
                const int variant = int(helpRng() % 4);
                const char* rollover = variant == 1 ? kEmpty : variant == 3 ? nullptr : kHelp;
                const char* rclick = variant == 0 ? kEmpty : variant == 2 ? kHelp : nullptr;
                const uint32_t ro = uint32_t(uintptr_t(rollover)), rc = uint32_t(uintptr_t(rclick));
                std::memcpy(it.ref() + 0x20, &ro, 4);  // m_rollOver, m_rightClick (m_freeText stays 0)
                std::memcpy(it.ref() + 0x24, &rc, 4);
                it.mine->SetHelpText(rollover, rclick, false);
                Message m;
                m.id = kMsgWidget;
                m.qualifier = kModRight;
                m.codeX = helpRng() % 2 ? kEvSelect : kEvRightSelect;
                m.codeY = it.spec.id;
                ck.where += " help " + std::to_string(variant);
                ck.log.push_back("right click help " + std::to_string(variant) + " " + MsgText(m));
                RefMessage r = uistand::ToRef(m, 0);
                const uint32_t clock0 = uint32_t(helpRng());
                uistand::g_clock = clock0;
                const uint32_t vt = *reinterpret_cast<const uint32_t*>(sc.rw());
                const int rr = ref::CallThis<int>(RdA<uint32_t>(vt, 0x0c), static_cast<void*>(sc.rw()), static_cast<void*>(&r));
                uistand::g_clock = clock0;
                const int mr = ex->HandleMessage(m);
                ck.Eq(rr, mr, "right click help result");
                CompareMessage(ck, r, m, false);
                CompareAll(ck, st, sc);
                ++helpCounts[variant];
            }
        }
        ck.where = "scene " + std::to_string(sceneNo) + " teardown";
        // addWidget with an explicit priority below every linked widget's (the walk from the tail ends without a
        // widget: the insertion before the head that does not link the old head back), then that widget removed
        // again: the head's removal empties the chain (the original's second unlink), so nothing walks the broken
        // links. The widget is first taken out of the chain where it is linked and not the head.
        if (extra() % 4 == 0 && !sc.items.empty()) {
            Item& it = *sc.items[extra() % sc.items.size()];
            Widget* w = it.mine.get();
            bool linked = false;
            for (Widget* p = sc.mine->headWidget; p; p = p->next) linked |= p == w;
            if (it.spec.kind != kScroller && w != sc.mine->headWidget) {
                if (linked) {
                    ref::CallThis<void>(g::kRemoveWidget, static_cast<void*>(sc.rw()), static_cast<void*>(it.ref()));
                    sc.mine->RemoveWidget(w);
                }
                Widget* head = sc.mine->headWidget;
                if (head) {
                    // Below the head's priority (the head's is mostly 0: a negative one; -1 means "after the tail").
                    int prio = head->priority - 1 - Between(extra, 0, 3);
                    if (prio == -1) prio = -2;
                    ck.log.push_back("addWidget below the head " + std::to_string(it.spec.id) + " " + std::to_string(prio));
                    ref::CallThis<void>(g::kAddWidget, static_cast<void*>(sc.rw()), static_cast<void*>(it.ref()), prio);
                    sc.mine->AddWidget(w, prio);
                    CompareAll(ck, st, sc);
                    ref::CallThis<void>(g::kRemoveWidget, static_cast<void*>(sc.rw()), static_cast<void*>(it.ref()));
                    sc.mine->RemoveWidget(w);
                    ++extraCounts[3];
                }
                CompareAll(ck, st, sc);
            }
        }
        for (ExtraWindow& e : extraWindows)
            if (InWm(st, e.mine.get())) {
                ref::CallThis<void>(g::kRemoveWindow, static_cast<void*>(st.refWm), static_cast<void*>(e.rw()));
                st.wm->RemoveWindow(e.mine.get());
            }
        extraWindows.clear();
        Teardown(sc, st);
    }
    std::printf("  %d scenes, %d operations (pools: %zu pcx, %zu pcx24, %zu palettes)\n", scenes, ops, pools.pcx.size(),
                pools.pcx24.size(), pools.palettes.size());
    if (g_sliderMode) std::printf("  %d slider callbacks compared\n", sliderCalls);
    if (g_wheels) std::printf("  %d turns of the wheel (HD's message 0x20a)\n", g_wheels);
    std::printf("  extra: %d status calls, %d focus on a missing id, %d windows added, %d removed, %d widgets below "
                "the head\n", extraCounts[0], extraCounts[1], extraCounts[4], extraCounts[2], extraCounts[3]);
    std::printf("  uitest11: %d messages to a sleeping window or WIDGET_SET_WIDTH\n", extraCounts[5]);
    if (g_scrollerMode)
        std::printf("  scroller sliders: %d with click fields set on both sides, %d drawn selected\n", clickCounts[0],
                    clickCounts[1]);
    std::printf("  uitest18: right clicks over help texts: %d empty right-click, %d empty rollover, %d texts, %d none\n",
                helpCounts[0], helpCounts[1], helpCounts[2], helpCounts[3]);
    if (ck.bad) test::Fail(__FILE__, __LINE__, std::to_string(ck.bad) + " differences");
}
}  // namespace

// ---- whole dialogs ----

namespace {
int g_handlerCalls = 0, g_handlerLimit = 0, g_drawCalls = 0;
bool g_redraws = false;
uint8_t* g_refDialog = nullptr;
Window* g_myDialog = nullptr;

// The dialog handlers: the window's own handler (heroWindowHandler), a redraw request now and then (doDialogDraw), and
// the end of the dialog after a fixed number of calls (the queue is empty by then).
int __fastcall RefDialogHandler(RefMessage* msg) {
    const int r = ref::CallFast<int>(g::kWindowHandler, static_cast<void*>(msg));
    ++g_handlerCalls;
    if (g_handlerCalls >= g_handlerLimit) {
        msg->id = kMsgWidget;
        msg->codeX = kEvEndDialog;
        return 2;
    }
    if (g_redraws && g_handlerCalls % 5 == 3) {
        msg->id = kMsgWidget;
        msg->codeX = kEvRedraw;
        return 2;
    }
    return r;
}
int MyDialogHandler(Message& msg) {
    const int r = Window::Handler(msg);
    ++g_handlerCalls;
    if (g_handlerCalls >= g_handlerLimit) {
        msg.id = kMsgWidget;
        msg.codeX = kEvEndDialog;
        return 2;
    }
    if (g_redraws && g_handlerCalls % 5 == 3) {
        msg.id = kMsgWidget;
        msg.codeX = kEvRedraw;
        return 2;
    }
    return r;
}
int __fastcall RefDrawHandler(RefMessage*) {
    ++g_drawCalls;
    ref::CallThis<void>(g::kDrawWindow, static_cast<void*>(g_refDialog), 1, kAllWidgetsLow, kAllWidgetsHigh);
    return 0;
}
int MyDrawHandler(Message&) {
    ++g_drawCalls;
    g_myDialog->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    return 0;
}

// Posts a random sequence of user actions to both queues; returns the number of messages.
int PostSession(std::mt19937& rng, uistand::Stand& st, Scene& sc) {
    int posted = 0;
    const int gestures = Between(rng, 0, 10);
    auto post = [&](const Message& m) {
        st.PostRef(m);
        st.input->Post(m);
        ++posted;
    };
    for (int i = 0; i < gestures && posted < 48; ++i) {
        Message m;
        int px = Between(rng, 0, 799), py = Between(rng, 0, 599);
        if (!sc.items.empty() && rng() % 3 != 0) {
            const Widget& w = *sc.items[rng() % sc.items.size()]->mine;
            px = sc.mine->x + w.x + Between(rng, 0, std::max(0, w.width - 1));
            py = sc.mine->y + w.y + Between(rng, 0, std::max(0, w.height - 1));
        }
        m.codeX = m.mouseX = px;
        m.codeY = m.mouseY = py;
        switch (rng() % 5) {
        case 0:
            m.id = kMsgMouseMove;
            post(m);
            break;
        case 1:
        case 2: {  // a left click: press, a few moves, release
            m.id = kMsgLeftDown;
            post(m);
            for (int k = int(rng() % 3); k > 0; --k) {
                Message mv = m;
                mv.id = kMsgMouseMove;
                mv.codeX = mv.mouseX = px + Between(rng, -20, 20);
                mv.codeY = mv.mouseY = py + Between(rng, -20, 20);
                post(mv);
            }
            Message up = m;
            up.id = kMsgLeftUp;
            post(up);
            break;
        }
        case 3: {  // a right click
            m.id = kMsgRightDown;
            post(m);
            Message up = m;
            up.id = kMsgRightUp;
            post(up);
            break;
        }
        default: {  // a key
            static const int kKeys[] = {kKeyKp8, kKeyKp2, kKeyKp4, kKeyKp6, 0x10, 0x1e, 0x02, 0x0e, 0x1c, 0x01};
            Message k;
            k.id = kMsgKeyDown;
            k.codeX = kKeys[rng() % (sizeof kKeys / sizeof kKeys[0])];
            post(k);
            k.id = kMsgKeyUp;
            post(k);
            break;
        }
        }
    }
    return posted;
}
}  // namespace

TEST(Diff_UiDialogLoop) {
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("GOG with game data only");
    std::mt19937 rng(7307);
    g_specialRng.seed(8807);  // the widgets' own DEF stream, as every RunWidgetScenes restarts it
    const Pools pools = MakePools(st, rng);
    if (pools.fonts.empty() || pools.interfaces.empty() || pools.pcx.empty()) SKIP("no resources");
    st.SetGlobal(g::kDPlay, 0);  // doQuickView polls the network when there is one
    Checker ck;
    int dialogs = 0, messages = 0;
    // uitest10: doDialogDraw's fade-in argument (fadeFromBlack, and the pointer shown again when a fade-out waited
    // for it), drawn from a stream of its own.
    std::mt19937 extra(7308);
    int fades = 0;
    const int n = test::Cases(600);
    for (int sceneNo = 0; sceneNo < n && ck.bad < 12; ++sceneNo) {
        st.Reset(rng());
        Scene sc;
        ck.log.clear();
        ck.where = "dialog " + std::to_string(sceneNo);
        Build(sc, st, pools, rng, rng() % 2 == 0);
        const int posted = PostSession(rng, st, sc);
        messages += posted;
        const int mouseMoves = int(rng() % 2);
        uistand::At<int>(uistand::g::kSendMouseMove) = st.ui.sendMouseMoveMessages = mouseMoves;
        const bool draw = rng() % 3 == 0;
        // doQuickView ends at the first button release or left press: the session always ends with a release.
        const bool quick = !draw && rng() % 4 == 0;
        if (quick) {
            Message up;
            up.id = kMsgLeftUp;
            st.PostRef(up);
            st.input->Post(up);
        }
        g_redraws = draw && rng() % 2 == 0;
        g_handlerLimit = posted + Between(rng, 1, 4);
        g_refDialog = sc.rw();
        g_myDialog = sc.mine.get();
        ck.log.push_back(std::string(quick ? "doQuickView" : draw ? "doDialogDraw" : "doDialog") + " posted " +
                         std::to_string(posted));
        const uint32_t clock0 = uint32_t(rng());
        const int fade = draw && extra() % 3 == 0 ? 1 : 0;
        if (fade) {
            ++fades;
            const bool waiting = extra() % 2 == 0;
            st.refWm[0x48] = uint8_t(waiting);
            st.wm->waitingForFadeIn = waiting;
            ck.log.push_back(std::string("fade in, waiting ") + (waiting ? "1" : "0"));
        }
        uistand::g_clock = clock0;
        g_handlerCalls = g_drawCalls = 0;
        if (quick)
            ref::CallThis<void>(g::kDoQuickView, static_cast<void*>(st.refWm), static_cast<void*>(sc.rw()));
        else if (draw)
            ref::CallThis<int>(g::kDoDialogDraw, static_cast<void*>(st.refWm), static_cast<void*>(sc.rw()),
                               reinterpret_cast<void*>(&RefDialogHandler), reinterpret_cast<void*>(&RefDrawHandler), fade);
        else
            ref::CallThis<int>(g::kDoDialog, static_cast<void*>(st.refWm), static_cast<void*>(sc.rw()),
                               reinterpret_cast<void*>(&RefDialogHandler), 0);
        const int refCalls = g_handlerCalls, refDraws = g_drawCalls;
        uistand::g_clock = clock0;
        g_handlerCalls = g_drawCalls = 0;
        if (quick)
            st.wm->DoQuickView(sc.mine.get());
        else if (draw)
            st.wm->DoDialogDraw(sc.mine.get(), MyDialogHandler, MyDrawHandler, fade);
        else
            st.wm->DoDialog(sc.mine.get(), MyDialogHandler, 0);
        ++dialogs;
        ck.Eq(refCalls, g_handlerCalls, "handler calls");
        ck.Eq(refDraws, g_drawCalls, "draw handler calls");
        ck.Eq(uistand::At<int>(uistand::g::kInDialog), st.ui.inDialog, "inDialog");
        ck.Eq(uistand::At<int>(uistand::g::kDialogNest), st.ui.dialogNestCount, "dialog nesting");
        ck.Eq(int(st.refWm[0x48]), int(st.wm->waitingForFadeIn), "waiting for the fade-in");
        CompareAll(ck, st, sc);
        Teardown(sc, st);
    }
    std::printf("  %d dialogs, %d posted messages, %d faded in\n", dialogs, messages, fades);
    if (ck.bad) test::Fail(__FILE__, __LINE__, std::to_string(ck.bad) + " differences");
}
