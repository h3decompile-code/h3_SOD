// The dialog frames, the screen effects and the input queue (h3/ui/dialog.h, window.h, input.h, widgets.h; GOG only),
// on the UI stand (ui_stand.h):
//   Diff_UiDialogFrames - TDialogBox and CTextDialog of random sizes and texts: the window's size, the widgets each
//     builds (ids, positions, frames) and the screen after the manager opens them;
//   Diff_UiFades - fadeScreen out and in, saveFizzleSourceX + fizzleForwardX: screens, update rectangles, the fade flag;
//   Diff_UiInputHandlers - the window procedure's keyboard and mouse handlers filling the queue, getEvent/peekEvent
//     with and without the ASCII conversion;
//   Diff_UiIconAnimation - iconWidget::nextRandomFrame / nextRandomSiegeEngineFrame on creature DEFs with the game's
//     rand.
#include <array>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "app/app.h"
#include "difftest/app_dialog_probe.h"
#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "difftest/rng_trace.h"
#include "h3/mod/number_text.h"
#include "h3/mod/options.h"
#include "h3/ui/dialog.h"
#include "h3/ui/normal_dialog.h"
#include "h3/ui/screens/screen.h"
#include "h3/ui/sprite.h"
#include "h3/ui/widgets.h"
#include "test.h"

using namespace h3::ui;
namespace res = h3::res;
using uistand::RefMessage;

namespace {
namespace g {  // GOG addresses
constexpr uistand::GogAddr kDialogBox = 0x48fdc0, kTextDialog = 0x4907e0, kTextDialogSetup = 0x490820;
constexpr uistand::GogAddr kAddWindow = 0x6023b0, kRemoveWindow = 0x6024a0;
constexpr uistand::GogAddr kFadeScreen = 0x602c50, kSaveFizzle = 0x602cc0, kFizzle = 0x602dc0;
constexpr uistand::GogAddr kReleaseFizzle = 0x6030c0;  // heroWindowManager::releaseFizzleSource
constexpr uistand::GogAddr kKeyboardHandler = 0x4ec0e0, kMouseHandler = 0x4ec290, kGetEvent = 0x4ec590, kPeekEvent = 0x4ec640;
constexpr uistand::GogAddr kIcon = 0x4ea720, kNextRandomFrame = 0x4eb060, kNextSiegeFrame = 0x4eb250;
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
int Between(std::mt19937& rng, int lo, int hi) { return lo + int(rng() % uint32_t(hi - lo + 1)); }

void RefDestroy(void* obj) {
    const uint32_t vt = *static_cast<const uint32_t*>(obj);
    ref::CallThis<void*>(RdA<uint32_t>(vt), obj, 0);  // scalar deleting destructor, no free
}
void RefRelease(void* res) {
    const uint32_t vt = *static_cast<const uint32_t*>(res);
    ref::CallThis<void>(RdA<uint32_t>(vt, 4), res);  // the resource manager's dereference
}

// Where a box of ours counts its place from: the canvas, or the surface for one at the caller's own place there.
int BoxX(const NormalDialogInfo& box) { return box.wholeScreen ? 0 : uistand::CanvasX(); }
int BoxY(const NormalDialogInfo& box) { return box.wholeScreen ? 0 : uistand::CanvasY(); }

struct Diff {
    int bad = 0;
    std::string where;
    void Fail(const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, where + ": " + what);
    }
    static std::string FirstBlit(const uistand::Stand& st) {
        const auto text = [](const std::vector<uistand::Blit>& v, size_t i) {
            if (i >= v.size()) return std::string("none");
            return std::to_string(v[i].l) + "," + std::to_string(v[i].t) + "-" + std::to_string(v[i].r) + "," + std::to_string(v[i].b) +
                   " sum " + std::to_string(v[i].sum);
        };
        for (size_t i = 0; i < st.refBlits.size() || i < st.host.blits.size(); ++i)
            if (text(st.refBlits, i) != text(st.host.blits, i))
                return ", #" + std::to_string(i) + ": " + text(st.refBlits, i) + " vs " + text(st.host.blits, i);
        return "";
    }
    template <class A, class B>
    void Eq(const A& theirs, const B& ours, const char* what) {
        if (!(theirs == ours)) Fail(std::string(what) + " " + std::to_string(theirs) + " vs " + std::to_string(ours));
    }
    void Pixels(const std::vector<uint16_t>& theirs, const std::vector<uint16_t>& ours, const char* when = "") {
        const uistand::Differing d = uistand::DifferentPixels(theirs, ours);
        if (d.count)
            Fail(std::string(when) + "screen: " + std::to_string(d.count) + " pixels in (" + std::to_string(d.l) + "," +
                 std::to_string(d.t) + ")-(" + std::to_string(d.r) + "," + std::to_string(d.b) + ")");
    }
    void Screens(uistand::Stand& st) {
        Pixels(st.refScreen, st.myScreen);
        if (st.refBlits != st.host.blits)
            Fail("blits " + std::to_string(st.refBlits.size()) + " vs " + std::to_string(st.host.blits.size()) + FirstBlit(st));
    }
};

// The widget chains of an image window and a port window: ids, rectangles, status; icon frames.
void CompareChain(Diff& df, const uint8_t* rw, const Window& mw) {
    uint32_t p = Rd<uint32_t>(rw, 0x28);
    const Widget* m = mw.headWidget;
    int i = 0;
    for (; p && m; p = RdA<uint32_t>(p, 0xc), m = m->next, ++i) {
        const uint8_t* r = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(p));
        const std::string k = "widget " + std::to_string(i) + " ";
        df.Eq(Rd<int16_t>(r, 0x10), m->id, (k + "id").c_str());
        df.Eq(Rd<int16_t>(r, 0x16), m->status, (k + "status").c_str());
        df.Eq(Rd<int16_t>(r, 0x18), m->x, (k + "x").c_str());
        df.Eq(Rd<int16_t>(r, 0x1a), m->y, (k + "y").c_str());
        df.Eq(Rd<int16_t>(r, 0x1c), m->width, (k + "w").c_str());
        df.Eq(Rd<int16_t>(r, 0x1e), m->height, (k + "h").c_str());
        if (const auto* icon = dynamic_cast<const IconWidget*>(m)) df.Eq(Rd<int32_t>(r, 0x34), icon->frame, (k + "frame").c_str());
    }
    if (p || m) df.Fail("widget chain length");
}

}  // namespace

TEST(Diff_UiDialogFrames) {
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("GOG with game data only");
    std::mt19937 rng(9101);
    std::mt19937 videoRng(9102);
    std::mt19937 openRng(9103);
    int videos = 0, openedOnly = 0;
    static const char* const kFonts[] = {"smalfont.fnt", "MedFont.fnt", "bigfont.fnt", "tiny.fnt", "verd10b.fnt"};
    static const char* const kWords[] = {"The", "dragon", "guards", "a", "chest", "{of gold}", "and", "1000",
                                         "\xC7\xE0\xEC\xEE\xEA", "experience.", "Do", "you", "accept?"};
    Diff df;
    int boxes = 0, texts = 0;
    const int n = test::Cases(400);
    for (int i = 0; i < n && df.bad < 10; ++i) {
        st.Reset(rng());
        const bool textDialog = i % 2 == 1;
        const uint32_t type = rng() % 2 ? kWinSaveBackground : rng() % 2 ? kWinSaveBackground | kWinShadowed : 0;
        std::vector<uint8_t> refWin(0x80, 0);
        std::unique_ptr<Window> mine;
        void* refFont = nullptr;
        res::Font* myFont = nullptr;
        std::string text;
        if (!textDialog) {
            const int w = Between(rng, 64, 800), h = Between(rng, 64, 600);
            const int x = Between(rng, 0, 800 - w), y = Between(rng, 0, 600 - h);
            df.where = "dialog box " + std::to_string(i) + " (" + std::to_string(x) + "," + std::to_string(y) + " " +
                       std::to_string(w) + "x" + std::to_string(h) + ")";
            ref::CallThis<void*>(g::kDialogBox, static_cast<void*>(refWin.data()), x + uistand::CanvasX(), y + uistand::CanvasY(), w, h, type);
            mine = std::make_unique<DialogBox>(st.ui, x, y, w, h, type);
            df.Eq(Rd<int32_t>(refWin.data(), 0x4c), static_cast<DialogBox&>(*mine).beginId, "beginId");
            df.Eq(Rd<int32_t>(refWin.data(), 0x50), static_cast<DialogBox&>(*mine).endId, "endId");
            ++boxes;
        } else {
            const char* font = kFonts[rng() % 5];
            const int words = Between(rng, 1, 40);
            for (int k = 0; k < words; ++k) {
                if (k) text += rng() % 9 == 0 ? "\n" : " ";
                text += kWords[rng() % (sizeof kWords / sizeof kWords[0])];
            }
            df.where = "text dialog " + std::to_string(i) + " font " + font;
            refFont = uistand::Stand::RefGetFont(font);
            myFont = st.ui.GetFont(font);
            ref::CallThis<void*>(g::kTextDialog, static_cast<void*>(refWin.data()), type);
            ref::CallThis<int>(g::kTextDialogSetup, static_cast<void*>(refWin.data()), text.c_str(), refFont);
            mine = std::make_unique<TextDialog>(st.ui, text.c_str(), myFont, type);
            ++texts;
        }
        df.Eq(Rd<int32_t>(refWin.data(), 0x18) - uistand::CanvasX(), mine->x, "x");
        df.Eq(Rd<int32_t>(refWin.data(), 0x1c) - uistand::CanvasY(), mine->y, "y");
        df.Eq(Rd<int32_t>(refWin.data(), 0x20), mine->width, "width");
        df.Eq(Rd<int32_t>(refWin.data(), 0x24), mine->height, "height");
        CompareChain(df, refWin.data(), *mine);
        // Opening draws it; a window past the screen's right or bottom edge would darken without clipping on the
        // left, so only windows inside are opened.
        const bool inside = mine->x >= 0 && mine->y >= 0 && mine->x + mine->width <= 790 && mine->y + mine->height <= 590;
        if (inside && df.bad == 0) {
            const uint32_t clock0 = uint32_t(rng());
            // uitest8, its own stream: a quarter of the windows open over a playing video (heroWindow::open's video
            // arm: drawn without the update, the video's frame over it, then the window's rectangle to the screen).
            const bool video = videoRng() % 4 == 0;
            std::unique_ptr<uistand::BytePatch> videoPatch;
            if (video) {
                videoPatch = std::make_unique<uistand::BytePatch>(  // videoPlaying: mov eax,1 ; ret
                    uistand::g::kVideoPlaying, std::vector<uint8_t>{0xB8, 0x01, 0x00, 0x00, 0x00, 0xC3});
                st.host.videoPlaying = true;
                ++videos;
            }
            // uitest18, its own stream: a window that saves its background opened by heroWindow::open itself (not
            // through the manager) and destroyed while still open: ~heroWindow deletes the saved background
            // (GOG 0x5feab2); the screen keeps the window's drawing on both sides.
            const bool openOnly = (type & kWinSaveBackground) && openRng() % 4 == 0;
            uistand::g_clock = clock0;
            if (openOnly)
                ref::CallThis<int>(uistand::GogAddr(0x5feae0), static_cast<void*>(refWin.data()), -1, 1);  // heroWindow::open
            else
                ref::CallThis<void>(g::kAddWindow, static_cast<void*>(st.refWm), static_cast<void*>(refWin.data()), -1, 1);
            uistand::g_clock = clock0;
            if (openOnly)
                mine->Open(-1, true);
            else
                st.wm->AddWindow(mine.get(), -1, true);
            videoPatch.reset();
            st.host.videoPlaying = false;
            df.Screens(st);
            if (openOnly) {
                df.Eq(Rd<uint32_t>(refWin.data(), 0x44) != 0, mine->background != nullptr, "saved background");
                ++openedOnly;
            } else {
                ref::CallThis<void>(g::kRemoveWindow, static_cast<void*>(st.refWm), static_cast<void*>(refWin.data()));
                st.wm->RemoveWindow(mine.get());
                df.Screens(st);
            }
        }
        RefDestroy(refWin.data());
        mine.reset();
        if (refFont) RefRelease(refFont);
        if (myFont) st.ui.Dispose(myFont);
    }
    std::printf("  %d dialog boxes, %d text dialogs, %d opened over a video (%d frames drawn), %d destroyed while open\n",
                boxes, texts, videos, st.host.videoFrames, openedOnly);
}

TEST(Diff_UiFades) {
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("GOG with game data only");
    std::mt19937 rng(9103);
    // uitest10's choices on a stream of their own (the cases above keep their draws): a second save over a held
    // source (saveFizzleSourceX's release of the old one) and the release through releaseFizzleSource itself.
    std::mt19937 extra(9104);
    int resaved = 0, released = 0;
    Diff df;
    // A whole-picture run (hd_picture.h): the whole surface of any size and depth, each frame's pixels compared too, and
    // every fade let through (which of them HD shows at a size is HdSprites_Fades').
    const bool picture = uistand::g_surface.picture;
    const h3::ui::WindowManager::CanvasScope whole(picture ? st.wm.get() : nullptr, true);
    const int moreW = uistand::g_surface.w - 800, moreH = uistand::g_surface.h - 600;
    // HD.SoD's hook on fadeScreen (0x0103b8f0) lets only two callers through and its hook on fadeFromBlack (0x0103b830)
    // only fadeScreen's own call: the first is off here (HdSprites_Fades compares it), the fades come from fadeScreen.
    std::unique_ptr<uistand::BytePatch> anyCaller;
    if (picture) anyCaller = std::make_unique<uistand::BytePatch>(g::kFadeScreen, std::vector<uint8_t>{0x55, 0x8b, 0xec, 0x8b, 0x45, 0x08});
    if (picture) st.SumBlits(true);
    const int n = test::Cases(120);
    for (int i = 0; i < n && df.bad < 10; ++i) {
        st.Reset(rng());
        const uint32_t clock0 = uint32_t(rng());
        if (i % 2 == 0) {  // out, then in
            const int speed = Between(rng, 0, 8);
            const bool expect = rng() % 2 == 0;
            df.where = "fade " + std::to_string(i) + " expect " + std::to_string(expect);
            uistand::g_clock = clock0;
            ref::CallThis<void>(g::kFadeScreen, static_cast<void*>(st.refWm), 1, speed, int(expect));
            uistand::g_clock = clock0;
            st.wm->FadeScreen(1, speed, expect, picture);
            df.Screens(st);
            df.Eq(int(st.refWm[0x48]), int(st.wm->waitingForFadeIn), "waiting for the fade-in");
            uistand::g_clock = clock0 + 1000;
            ref::CallThis<void>(g::kFadeScreen, static_cast<void*>(st.refWm), 0, speed, 0);
            uistand::g_clock = clock0 + 1000;
            st.wm->FadeScreen(0, speed, false, picture);
            df.Screens(st);
            df.Eq(int(st.refWm[0x48]), int(st.wm->waitingForFadeIn), "waiting for the fade-in");
        } else {  // a fizzle from a saved source to the new screen
            const int x = Between(rng, -100, 750 + moreW), y = Between(rng, -100, 550 + moreH);
            const int w = Between(rng, -10, 500 + moreW), h = Between(rng, -10, 400 + moreH);
            df.where = "fizzle " + std::to_string(i);
            if (extra() % 3 == 0) {  // a source saved first, then replaced by the save below
                const int x0 = Between(extra, 0, 700), y0 = Between(extra, 0, 500);
                const int w0 = Between(extra, 1, 100), h0 = Between(extra, 1, 100);
                ref::CallThis<void>(g::kSaveFizzle, static_cast<void*>(st.refWm), x0, y0, w0, h0);
                st.wm->SaveFizzleSourceX(x0, y0, w0, h0);
                df.Eq(Rd<uint32_t>(st.refWm, 0x4c) != 0, st.wm->fizzleSource != nullptr, "first fizzle source");
                ++resaved;
            }
            ref::CallThis<void>(g::kSaveFizzle, static_cast<void*>(st.refWm), x, y, w, h);
            st.wm->SaveFizzleSourceX(x, y, w, h);
            if (const uint32_t source = Rd<uint32_t>(st.refWm, 0x4c); source && st.wm->fizzleSource) {
                df.Eq(RdA<int32_t>(source, 0x24), st.wm->fizzleSource->Width(), "the fizzle source's width");
                df.Eq(RdA<int32_t>(source, 0x28), st.wm->fizzleSource->Height(), "the fizzle source's height");
            }
            for (size_t k = 0; k < st.refScreen.size(); k += 3) st.refScreen[k] = st.myScreen[k] = uint16_t(rng());
            const int fx = rng() % 4 == 0 ? x + Between(rng, -5, 5) : x, fy = y;
            const int fade = rng() % 3 == 0 ? -1 : Between(rng, 0, 60);
            // The fizzle reads the saved source at the new rectangle's size: only the saved rectangle itself.
            const bool same = fx == x;
            if (same && st.wm->fizzleSource) {
                uistand::g_clock = clock0;
                ref::CallThis<void>(g::kFizzle, static_cast<void*>(st.refWm), fx, fy, w, h, fade);
                uistand::g_clock = clock0;
                st.wm->FizzleForwardX(fx, fy, w, h, fade);
            } else {
                // Release the saved sources on both sides (half the time by the image's releaseFizzleSource).
                if (extra() % 2 == 0) {
                    ref::CallThis<void>(g::kReleaseFizzle, static_cast<void*>(st.refWm));
                    ++released;
                } else {
                    const uint32_t src = Rd<uint32_t>(st.refWm, 0x4c);
                    if (src) RefDestroy(reinterpret_cast<void*>(static_cast<uintptr_t>(src)));
                    std::memset(st.refWm + 0x4c, 0, 4);
                }
                st.wm->ReleaseFizzleSource();
            }
            df.Screens(st);
            df.Eq(Rd<uint32_t>(st.refWm, 0x4c) != 0, st.wm->fizzleSource != nullptr, "fizzle source");
        }
    }
    std::printf("  %d fades and fizzles (%d saved over a held source, %d released by releaseFizzleSource)\n", n,
                resaved, released);
}

TEST(Diff_UiInputHandlers) {
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("GOG with game data only");
    std::mt19937 rng(9105);
    Diff df;
    int events = 0;
    const int n = test::Cases(400);
    static const unsigned kMouse[] = {0x200, 0x201, 0x202, 0x203, 0x204, 0x205, 0x206, 0x207, 0x20a};
    for (int i = 0; i < n && df.bad < 10; ++i) {
        st.Reset(rng());
        df.where = "input " + std::to_string(i);
        const int keyCodeType = int(rng() % 2);
        std::memcpy(st.refInput + 0x950, &keyCodeType, 4);
        st.input->keyCodeType = keyCodeType;
        const int count = Between(rng, 1, 90);
        for (int k = 0; k < count; ++k) {
            const int what = int(rng() % 4);
            if (what < 2) {  // a key (F1 and F4 open menus in the original: not sent)
                const unsigned msg = rng() % 2 ? 0x100 : 0x101;
                int scan = Between(rng, 1, 0x58);
                if (scan == 0x3b || scan == 0x3e) scan = 0x10;
                const long lp = long(uint32_t(scan) << 16 | (rng() & 0xffff) | (rng() % 2 ? 0x1000000u : 0u));
                const int r = ref::CallFast<int>(g::kKeyboardHandler, nullptr, msg, 0, lp);
                const int m = st.input->KeyboardMessage(msg, lp, true, false) ? 1 : 0;
                df.Eq(r, m, "keyboard handler result");
            } else if (what == 2) {
                const unsigned msg = kMouse[rng() % (sizeof kMouse / sizeof kMouse[0])];
                const long lp = long(uint32_t(Between(rng, -50, 900) & 0xffff) | uint32_t(Between(rng, -50, 700)) << 16);
                const int r = ref::CallFast<int>(g::kMouseHandler, nullptr, msg, 0, lp);
                const int m = st.input->MouseMessage(msg, lp) ? 1 : 0;
                df.Eq(r, m, "mouse handler result");
            } else {  // drain one
                RefMessage r;
                const bool peek = rng() % 4 == 0;
                ref::CallThis<void*>(peek ? g::kPeekEvent : g::kGetEvent, static_cast<void*>(st.refInput),
                                     static_cast<void*>(&r));
                const Message m = peek ? st.input->PeekEvent() : st.input->GetEvent();
                df.Eq(r.id, m.id, "event id");
                df.Eq(r.codeX, m.codeX, "event codeX");
                df.Eq(r.codeY, m.codeY, "event codeY");
                df.Eq(r.qualifier, m.qualifier, "event qualifier");
                if (r.id) {
                    df.Eq(r.mouseX, m.mouseX, "event mouseX");
                    df.Eq(r.mouseY, m.mouseY, "event mouseY");
                }
            }
            ++events;
            df.Eq(st.RefInputHead(), st.input->head, "head");
            df.Eq(st.RefInputTail(), st.input->tail, "tail");
        }
        for (int k = 0; k < 64; ++k) {
            const uint8_t* r = st.refInput + 0x38 + 32 * k;
            const Message& m = st.input->buffer[k];
            if (Rd<int32_t>(r, 0) != m.id || Rd<int32_t>(r, 4) != m.codeX || Rd<int32_t>(r, 8) != m.codeY ||
                Rd<int32_t>(r, 12) != m.qualifier || Rd<int32_t>(r, 16) != m.mouseX || Rd<int32_t>(r, 20) != m.mouseY) {
                df.Fail("queue slot " + std::to_string(k));
                break;
            }
        }
    }
    const int one = 1;
    std::memcpy(st.refInput + 0x950, &one, 4);
    st.input->keyCodeType = 1;
    std::printf("  %d handler calls and reads\n", events);
}

TEST(Diff_UiIconAnimation) {
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("GOG with game data only");
    std::mt19937 rng(9107);
    std::vector<std::string> creatures;
    for (const auto& e : st.lods.Lod(1).Entries()) {
        std::string nme(e.name, strnlen(e.name, 16));
        if (nme.size() > 4 && (nme[0] == 'C' || nme[0] == 'c') && rng() % 6 == 0) {
            res::Def* d = res::LoadDef(st.ctx, nme.c_str());
            if (d && d->Type() == 0x42 && SpriteFrames(*d, 0) > 0) creatures.push_back(nme);
            if (d) st.cache.Release(d);
        }
        if (creatures.size() >= 40) break;
    }
    if (creatures.empty()) SKIP("no creature DEFs");
    Diff df;
    h3::Random myRng;
    int steps = 0, missing = 0;
    std::mt19937 seqRng(7121);
    const int n = test::Cases(160);
    for (int i = 0; i < n && df.bad < 10; ++i) {
        const std::string& name = creatures[rng() % creatures.size()];
        df.where = "icon " + name;
        const uint32_t seed = uint32_t(rng());
        ref::CallCdecl<void>(ref::Addr{0x61841f, 0}, seed);
        myRng.Seed(seed);
        std::vector<uint8_t> refIcon(0x80, 0);
        ref::CallThis<void*>(g::kIcon, static_cast<void*>(refIcon.data()), 0, 0, 100, 100, 1, name.c_str(), 0, 0, 0, 0,
                             0x10);
        IconWidget mine(st.ui, 0, 0, 100, 100, 1, name.c_str(), 0, 0, false, 0, 0x10);
        const bool siege = i % 4 == 3;
        for (int k = 0; k < 200 && df.bad < 10; ++k) {
            // Now and then a current sequence the DEF lacks (past its 22 groups or a group with no frames) at a frame
            // of -1 or more: GetNumFrames' 0 (0x4eb08c / 0x4eb27b), then a new sequence is chosen (a frame below -1
            // divides by zero in the original). From a stream of its own (uitest10).
            if (seqRng() % 16 == 0) {
                int32_t seq = int32_t(22 + seqRng() % 10);
                const res::Def* d = mine.sprite;
                if (d && seqRng() % 2)
                    for (int32_t g = 0; g < int32_t(d->groups.size()); ++g)
                        if (!d->groups[size_t(g)].active || d->groups[size_t(g)].frames.empty()) {
                            seq = g;
                            break;
                        }
                const int32_t frame = int32_t(seqRng() % 6) - 1;
                std::memcpy(refIcon.data() + 0x38, &seq, 4);
                std::memcpy(refIcon.data() + 0x34, &frame, 4);
                mine.seqId = seq;
                mine.frame = frame;
                ++missing;
            }
            ref::CallThis<void>(siege ? g::kNextSiegeFrame : g::kNextRandomFrame, static_cast<void*>(refIcon.data()));
            if (siege)
                mine.NextRandomSiegeEngineFrame(myRng);
            else
                mine.NextRandomFrame(myRng);
            df.Eq(Rd<int32_t>(refIcon.data(), 0x34), mine.frame, "frame");
            df.Eq(Rd<int32_t>(refIcon.data(), 0x38), mine.seqId, "sequence");
            df.Eq(Rd<int32_t>(refIcon.data(), 0x40), mine.postPostWalkSequence, "after-walk sequence");
            ++steps;
        }
        df.Eq(int(rngtrace::SameRng(ref::Addr{0x61842c, 0}, myRng)), 1, "rand");
        RefDestroy(refIcon.data());
    }
    std::printf("  %d animation steps (%d from a sequence the DEF lacks)\n", steps, missing);
    CHECK(missing > 0);
}

// ---- the message box ----

namespace {
namespace nd {  // GOG addresses
constexpr uistand::GogAddr kIconCtor = 0x4f6490, kIconDtor = 0x4f64c0, kIconSet = 0x4f4eb0, kCalculate = 0x4f5d80;
constexpr uistand::GogAddr kNormalDialog = 0x4f6570, kDoDialog = 0x602520, kDoQuickView = 0x602a40;
constexpr uistand::GogAddr kVideoPause = 0x5977a0, kVideoResume = 0x597850;
constexpr uistand::GogAddr kMediumFont = 0x698a0c, kSmallFont = 0x698a08, kGame = 0x6994e8, kDPlay = 0x69d808;
constexpr uistand::GogAddr kLocalGamePos = 0x4cea20;
// doNormalDialog's deadline: what it reads and writes, and its clock reads' return addresses.
constexpr uistand::GogAddr kRemoteOn = 0x69954c, kGoSolo = 0x691209, kGameOver = 0x6972b8, kTurnDuration = 0x69d630;
constexpr uistand::GogAddr kInCampaign = 0x69774c, kDeadline = 0x697784;
constexpr uistand::GogAddr kDoNormalDialog = 0x4f6990, kDoNormalDialogEnd = 0x4f75e8, kStartRead = 0x4f6a70,
                   kSoloRead = 0x4f74c4, kIsClose = 0x557d00, kIsCloseEnd = 0x557d60;
}  // namespace nd

// The image's bytes at an address, put back when the test ends.
struct SavedImageBytes {
    uint32_t at;
    std::vector<uint8_t> b;
    SavedImageBytes(uint32_t a, size_t n) : at(a), b(n) { std::memcpy(b.data(), reinterpret_cast<void*>(uintptr_t(a)), n); }
    ~SavedImageBytes() { std::memcpy(reinterpret_cast<void*>(uintptr_t(at)), b.data(), b.size()); }
};

// A stand-in g_dPlay (its +0xf0 the network handler) and handler (vtable +8 getAbortPopupMsg).
int g_abortPopup = 0;
int __fastcall FakeGetAbortPopupMsg(void*, int) { return g_abortPopup; }
struct FakeNetHandler {
    const void* vtable;
};
const void* const kFakeHandlerVtable[3] = {nullptr, nullptr, reinterpret_cast<const void*>(&FakeGetAbortPopupMsg)};

std::string RefStr(const uint8_t* s) {  // VC6 std::string: {alloc, ptr, len, res}
    const char* p = Rd<const char*>(s, 4);
    return p ? std::string(p, Rd<uint32_t>(s, 8)) : std::string();
}

// Icon kinds whose captions need no game tables, with their qualifiers.
void RandomIcon(std::mt19937& rng, int& res, int& q) {
    switch (rng() % 7) {
    case 0:
    case 1:
        res = rng() % 8 == 0 ? kResSmallGold : int(rng() % 7);
        q = rng() % 3 == 0 ? 0 : rng() % 4 == 0 ? -100000 - int(rng() % 5000) : int(rng() % 100000);
        break;
    case 2: res = kResGoodLuck + int(rng() % 6); q = int(rng() % 9); break;
    case 3: res = kResExperience; q = rng() % 4 == 0 ? 0 : int(rng() % 200000); break;
    case 4: res = kResAttack + int(rng() % 4); q = 0; break;
    default: res = kResNone; q = 0; break;  // (the default arm draws resour82.def's frame 7, which it lacks)
    }
}

std::string RandomBoxText(std::mt19937& rng, bool longOne) {
    static const char* const kWords[] = {"You", "find", "a", "small", "chest", "of", "gold", "and", "1500",
                                         "experience", "{Treasure}", "\xC7\xE0\xEC\xEE\xEA", "wandering", "the"};
    std::string s;
    const int words = longOne ? Between(rng, 60, 220) : Between(rng, 1, 40);
    for (int i = 0; i < words; ++i) {
        if (i) s += rng() % 12 == 0 ? "\n" : " ";
        s += kWords[rng() % (sizeof kWords / sizeof kWords[0])];
    }
    return s;
}

// The image's message box, captured where doNormalDialog hands it to the window manager.
struct Captured {
    bool seen = false;
    int x = 0, y = 0, w = 0, h = 0;
    struct W {
        int16_t id, status, x, y, w, h;
        uint32_t vtable;
    };
    std::vector<W> chain;
    std::vector<uint16_t> screen;
    std::vector<uistand::Blit> blits;
};
Captured g_captured;
uint32_t g_capturedDeadline = 0;
// Diff_UiNormalDialog's choose boxes: the picture choices clicked in the open box (eventWindowHandler GOG 0x4f0fc0's
// DIALOG_RETURN_CHOICE_1 / _2 arms over g_normalDialogWindow, which doNormalDialog set): after each click the
// widgets' statuses, g_normalDialogSelection and the screen.
constexpr uistand::GogAddr kEventWindowHandler = 0x4f0fc0, kNormalDialogSelection = 0x6993d4;
std::vector<int> g_choiceClicks;
struct ChoiceStep {
    std::vector<int16_t> statuses;
    int selection = 0;
    std::vector<uint16_t> screen;
};
std::vector<ChoiceStep> g_choiceSteps;
// Diff_UiExtendedDialog: every box of a call (one per page).
bool g_collectPages = false;
std::vector<Captured> g_pages;

void Capture(void* window) {
    uistand::Stand& st = *uistand::Current();
    const uint8_t* w = static_cast<const uint8_t*>(window);
    if (g_collectPages) g_captured = Captured{};
    g_captured.seen = true;
    g_capturedDeadline = *reinterpret_cast<const uint32_t*>(uintptr_t(nd::kDeadline));
    g_captured.x = Rd<int32_t>(w, 0x18);
    g_captured.y = Rd<int32_t>(w, 0x1c);
    g_captured.w = Rd<int32_t>(w, 0x20);
    g_captured.h = Rd<int32_t>(w, 0x24);
    // Open it (the window manager draws it), keep the screen, close it.
    st.refBlits.clear();
    ref::CallThis<void>(g::kAddWindow, static_cast<void*>(st.refWm), window, -1, 1);
    for (uint32_t p = Rd<uint32_t>(w, 0x28); p; p = RdA<uint32_t>(p, 0xc)) {
        const uint8_t* r = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(p));
        g_captured.chain.push_back({Rd<int16_t>(r, 0x10), Rd<int16_t>(r, 0x16), Rd<int16_t>(r, 0x18),
                                    Rd<int16_t>(r, 0x1a), Rd<int16_t>(r, 0x1c), Rd<int16_t>(r, 0x1e),
                                    Rd<uint32_t>(r, 0)});
    }
    g_captured.screen = st.refScreen;
    g_captured.blits = st.refBlits;
    g_choiceSteps.clear();
    // (both choice arms touch both pictures: a box without one of them faults in the original - no click there)
    bool first = false, second = false;
    for (const Captured::W& c : g_captured.chain) first |= c.id == 0x7809, second |= c.id == int16_t(0x780a);
    if (!first || !second) g_choiceClicks.clear();
    if (std::getenv("H3_TRACE") && !g_choiceClicks.empty())
        std::printf("  image type %d window %08x (this %p) selection %d\n", *reinterpret_cast<const int32_t*>(uintptr_t(uistand::ImageAddress(0x699520))),
                    *reinterpret_cast<const uint32_t*>(uintptr_t(uistand::ImageAddress(0x699590))), window,
                    *reinterpret_cast<const int32_t*>(uintptr_t(kNormalDialogSelection)));
    // (the clicks with no deadline - ours has none -, the box's own put back after them)
    const uint32_t deadline = *reinterpret_cast<const uint32_t*>(uintptr_t(nd::kDeadline));
    if (!g_choiceClicks.empty()) *reinterpret_cast<uint32_t*>(uintptr_t(nd::kDeadline)) = 0;
    for (const int code : g_choiceClicks) {
        uistand::RefMessage m{};
        m.id = h3::ui::kMsgWidget;
        m.codeX = h3::ui::kEvDeselect;
        m.codeY = code;
        const int rr = ref::CallFast<int>(kEventWindowHandler, static_cast<void*>(&m));
        if (std::getenv("H3_TRACE")) {
            std::printf("  click %x: result %d msg %d/%d/%d deadline %u, chain", code, rr, m.id, m.codeX, m.codeY,
                        *reinterpret_cast<const uint32_t*>(uintptr_t(nd::kDeadline)));
            for (uint32_t p = Rd<uint32_t>(w, 0x28); p; p = RdA<uint32_t>(p, 0xc)) {
                const uint8_t* q = reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(p));
                if (Rd<int16_t>(q, 0x10) >= 0x7800) std::printf(" %x:%d", Rd<int16_t>(q, 0x10), Rd<int16_t>(q, 0x16));
            }
            std::printf("\n");
        }
        ChoiceStep c;
        for (uint32_t p = Rd<uint32_t>(w, 0x28); p; p = RdA<uint32_t>(p, 0xc))
            c.statuses.push_back(Rd<int16_t>(reinterpret_cast<const uint8_t*>(static_cast<uintptr_t>(p)), 0x16));
        c.selection = *reinterpret_cast<const int32_t*>(uintptr_t(kNormalDialogSelection));
        c.screen = st.refScreen;
        g_choiceSteps.push_back(std::move(c));
    }
    *reinterpret_cast<uint32_t*>(uintptr_t(nd::kDeadline)) = deadline;
    ref::CallThis<void>(g::kRemoveWindow, static_cast<void*>(st.refWm), window);
    if (g_collectPages) g_pages.push_back(g_captured);
}
int __fastcall StubDoDialog(void*, int, void* window, void*, int) {
    Capture(window);
    return 0;
}
void __fastcall StubQuickView(void*, int, void* window) { Capture(window); }

}  // namespace

TEST(Diff_UiNormalDialog) {
    uistand::Session session(false);
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("GOG with game data only");
    // The fonts the message box measures with, a stand-in game (zeros), no network.
    void* refMedium = uistand::Stand::RefGetFont("medfont.fnt");
    void* refSmall = uistand::Stand::RefGetFont("smalfont.fnt");
    res::Font* medium = st.ui.GetFont("medfont.fnt");
    res::Font* small = st.ui.GetFont("smalfont.fnt");
    static std::vector<uint8_t> fakeGame(0x100000, 0);
    st.SetGlobal(nd::kMediumFont, uint32_t(uintptr_t(refMedium)));
    st.SetGlobal(nd::kSmallFont, uint32_t(uintptr_t(refSmall)));
    st.SetGlobal(nd::kGame, uint32_t(uintptr_t(fakeGame.data())));
    st.SetGlobal(nd::kDPlay, 0);
    st.Patch(nd::kDoDialog, uistand::Jump(nd::kDoDialog, reinterpret_cast<const void*>(&StubDoDialog)));
    st.Patch(nd::kDoQuickView, uistand::Jump(nd::kDoQuickView, reinterpret_cast<const void*>(&StubQuickView)));
    st.Patch(nd::kVideoPause, {0xC3});
    st.Patch(nd::kVideoResume, {0xC3});
    const int localPos = ref::CallThis<int>(nd::kLocalGamePos, static_cast<void*>(fakeGame.data()));
    // g_generalText for the special line (GENERAL_TEXT_LEVEL_UP_OR, row 5): a stand-in object whose +0x20 holds the
    // lines.
    static const char* const kGeneralLines[8] = {"", "", "", "", "", "or", "", ""};
    alignas(4) static uint8_t generalText[0x40] = {};
    {
        const uint32_t lines = uint32_t(uintptr_t(kGeneralLines));
        std::memcpy(generalText + 0x20, &lines, 4);
    }
    st.SetGlobal(uistand::ImageAddress(0x6a5d5c), uint32_t(uintptr_t(generalText)));

    // doNormalDialog's deadline inputs (net/debug coverage round 2), drawn per box and put back at the end.
    SavedImageBytes savedRemote(nd::kRemoteOn, 4), savedSolo(nd::kGoSolo, 1), savedOver(nd::kGameOver, 4),
        savedTurn(nd::kTurnDuration, 0x14), savedCampaign(nd::kInCampaign, 1), savedDeadline(nd::kDeadline, 4);
    static uint8_t fakeDPlay[0x100] = {};
    static FakeNetHandler fakeHandler{kFakeHandlerVtable};
    std::vector<uint32_t> clockCallers;
    int deadlines = 0, choiceClicks = 0;
    // The App whose eventWindowHandler takes our box's choice clicks (headless: no window, no data).
    app::Options appOptions;
    appOptions.headless = true;
    app::App handlerApp(appOptions);

    std::mt19937 rng(9111);
    Diff df;
    int layouts = 0, boxes = 0, expanded = 0, chests = 0;
    const int n = test::Cases(800);
    static const int kTypes[] = {kMbOk, kMbYesNo, kMbOkCancel, kMbPopup, kMbWait, kMbCancel, kMbChoose, kMbChooseOptional};
    for (int i = 0; i < n && df.bad < 10; ++i) {
        st.Reset(rng());
        std::string text = rng() % 25 == 0 ? std::string() : RandomBoxText(rng, rng() % 10 == 0);  // "": the null text
        int type = kTypes[rng() % 8];
        int res[3], q[3];
        for (int k = 0; k < 3; ++k) RandomIcon(rng, res[k], q[k]);
        // uitest14 (no draws of the main stream): every 16th box a pop-up without pictures whose text is empty or
        // narrower than 15 pixels - the width rounds to 64 (calculateNormalDialogSize's pop-up minimum of 128,
        // GOG 0x4f5fe6); every 16th (another phase) a single picture whose sprite and caption widths are made 0 in
        // the layout record on both sides (a DEF whose header width is -2: the pictures' width at its floor of 40,
        // 0x4f5ebb).
        const bool tinyPopup = i % 16 == 7, zeroPicture = i % 16 == 11;
        if (tinyPopup) {
            static const char* const kTiny[] = {"", "a", ",", "1", "ii"};
            text = kTiny[(i / 16) % 5];
            type = kMbPopup;
            for (int k = 0; k < 3; ++k) res[k] = kResNone, q[k] = 0;
        }
        if (zeroPicture) res[1] = res[2] = kResNone;
        const int x0 = rng() % 2 ? -1 : Between(rng, 0, 600), y0 = rng() % 2 ? -1 : Between(rng, 0, 400);
        // The call as the visits record it (normalDialog's order after the text); every fifth one the treasure
        // chest's (gold or experience: special 1, no third icon). Ours goes through screens::NormalDialogFromCall,
        // the image takes the record's values as its arguments in order.
        std::array<int32_t, 11> rec = {type, x0, y0, res[0], q[0], res[1], q[1], 0, 0, res[2], q[2]};
        if (i % 5 == 4) {
            rec = {kMbChoose, -1, -1, 6, Between(rng, 1000, 1500), kResExperience, Between(rng, 500, 1500), 1, 0, -1, 0};
            ++chests;
        }
        if (rng() % 2) {  // a timeout (normalDialog's tenth argument)
            static const int32_t kTimeouts[] = {1, 2, 500, 15000, 19999, 20000, 30000, -5};
            rec[8] = kTimeouts[rng() % 8];
        }
        const screens::NormalDialogArgs call = screens::NormalDialogFromCall(text, rec);
        type = call.type;
        const int x = call.x, y = call.y;
        res[0] = call.res1, q[0] = call.extra1, res[1] = call.res2, q[1] = call.extra2, res[2] = call.res3, q[2] = call.extra3;
        df.where = "box " + std::to_string(i) + " type " + std::to_string(type);

        // (a) The layout: the image's set + calculateNormalDialogSize on a hand-built record.
        std::vector<uint8_t> info(0x2a0, 0);
        std::vector<char> textBuf(text.size() + 2, 0);
        std::memcpy(textBuf.data() + 1, text.data(), text.size());
        const char* tp = textBuf.data() + 1;
        const uint32_t tlen = uint32_t(text.size());
        std::memcpy(info.data() + 4, &tp, 4);
        std::memcpy(info.data() + 8, &tlen, 4);
        std::memcpy(info.data() + 12, &tlen, 4);
        const int32_t init[8] = {x, y, 256, 128, 20, 30, 0, 0};
        std::memcpy(info.data() + 0x10, init, sizeof init);
        std::memcpy(info.data() + 0x294, &type, 4);
        for (int k = 0; k < 8; ++k) {
            uint8_t* icon = info.data() + 0x34 + 0x4c * k;
            ref::CallThis<void*>(nd::kIconCtor, static_cast<void*>(icon));
            const int r = k < 3 ? res[k] : -1, qq = k < 3 ? q[k] : -1;
            ref::CallThis<void>(nd::kIconSet, static_cast<void*>(icon), r, qq);
        }
        NormalDialogInfo mine = MakeNormalDialogInfo(st.ui, text.c_str(), type, x, y, res[0], q[0], res[1], q[1],
                                                     call.special, call.timeout, res[2], q[2], *small, nullptr);
        const bool zeroed = zeroPicture && res[0] != kResNone && res[1] == kResNone && res[2] == kResNone;
        if (zeroed) {
            const int32_t zero = 0;
            std::memcpy(info.data() + 0x34 + 0x38, &zero, 4);  // the sprite width
            std::memcpy(info.data() + 0x34 + 0x48, &zero, 4);  // the caption width
            mine.icons[0].spriteWidth = 0;
            mine.icons[0].textWidth = 0;
        }
        ref::CallFast<void>(nd::kCalculate, static_cast<void*>(info.data()));
        CalculateNormalDialogSize(mine, *medium);
        const int32_t* ri = reinterpret_cast<const int32_t*>(info.data() + 0x10);
        df.Eq(ri[0] - BoxX(mine), mine.x, "x");
        df.Eq(ri[1] - BoxY(mine), mine.y, "y");
        df.Eq(ri[2], mine.width, "width");
        df.Eq(ri[3], mine.height, "height");
        df.Eq(ri[4], mine.textX, "text x");
        df.Eq(ri[5], mine.textY, "text y");
        df.Eq(ri[6], mine.textWidth, "text width");
        df.Eq(ri[7], mine.textHeight, "text height");
        df.Eq(int(info[0x30]), int(mine.textExpansion), "text expansion");
        if (ri[3] != mine.height && df.bad <= 3) {
            std::printf("    icons:");
            for (int k = 0; k < 3; ++k)
                std::printf(" (%d,%d: sprite %dx%d text %dx%d)", res[k], q[k], mine.icons[k].spriteWidth,
                            mine.icons[k].spriteHeight, mine.icons[k].textWidth, mine.icons[k].textHeight);
            std::printf("\n    text height %d, width %d\n", mine.textHeight, mine.textWidth);
        }
        for (int k = 0; k < 8; ++k) {
            const uint8_t* icon = info.data() + 0x34 + 0x4c * k;
            const DialogIcon& m = mine.icons[k];
            const std::string w = "icon " + std::to_string(k) + " ";
            df.Eq(Rd<int32_t>(icon, 0), m.resource, (w + "resource").c_str());
            if (m.resource == kResNone) continue;
            if (RefStr(icon + 8) != m.spriteName) df.Fail(w + "sprite " + RefStr(icon + 8) + " vs " + m.spriteName);
            if (RefStr(icon + 0x18) != m.text) df.Fail(w + "text '" + RefStr(icon + 0x18) + "' vs '" + m.text + "'");
            const int32_t* f = reinterpret_cast<const int32_t*>(icon + 0x28);
            const int ours[9] = {m.frame, m.spriteX, m.spriteY, m.spriteHeight, m.spriteWidth,
                                 m.textX, m.textY, m.textHeight, m.textWidth};
            static const char* const kNames[9] = {"frame", "sprite x", "sprite y", "sprite h", "sprite w",
                                                  "text x", "text y", "text h", "text w"};
            for (int z = 0; z < 9; ++z) df.Eq(f[z], ours[z], (w + kNames[z]).c_str());
        }
        for (int k = 0; k < 8; ++k) ref::CallThis<void>(nd::kIconDtor, static_cast<void*>(info.data() + 0x34 + 0x4c * k));
        if (zeroed) {  // the whole box below is the image's normalDialog with the picture's real widths
            mine = MakeNormalDialogInfo(st.ui, text.c_str(), type, x, y, res[0], q[0], res[1], q[1], call.special,
                                        call.timeout, res[2], q[2], *small, nullptr);
            CalculateNormalDialogSize(mine, *medium);
        }
        const bool commas = h3::mod::SodSpNumbers();
        ++layouts;
        if (mine.textExpansion) ++expanded;

        // (b) The whole box: the image's normalDialog up to the window manager, against the port's widget list.
        g_captured = Captured{};
        const uint32_t clock0 = uint32_t(rng());
        // The deadline's inputs on both sides: network play, solo mode, the game's end, the turn timer (off, on,
        // started or paused, a campaign), g_dPlay without or with a handler holding an abort-popup message.
        h3::ui::NormalDialogTimes times;
        h3::adv::TurnDuration turn;
        {
            times.remoteOn = rng() % 3 == 0;
            times.goSolo = rng() % 4 == 0;
            times.gameOver = rng() % 6 == 0;
            if (rng() % 2) {
                turn.currDuration = rng() % 4 == 0 ? 0 : 60000u * (1 + rng() % 5);
                turn.turnStartTime = rng() % 4 == 0 ? 0 : clock0 - uint32_t(rng() % (turn.currDuration + 1));
                turn.pauseTime = rng() % 5 == 0 ? clock0 : 0;
            }
            times.turnWorld.inCampaign = rng() % 5 == 0;
            const uint32_t dplay = rng() % 3;
            g_abortPopup = rng() % 2 ? 0 : int(1 + rng() % 0x1000);
            std::memset(fakeDPlay, 0, sizeof fakeDPlay);
            if (dplay == 2) {
                const uint32_t h = uint32_t(uintptr_t(&fakeHandler));
                std::memcpy(fakeDPlay + 0xf0, &h, 4);
                times.abortPopup = [] { return g_abortPopup != 0; };
            }
            *reinterpret_cast<int32_t*>(uintptr_t(nd::kRemoteOn)) = times.remoteOn;
            *reinterpret_cast<uint8_t*>(uintptr_t(nd::kGoSolo)) = times.goSolo;
            *reinterpret_cast<int32_t*>(uintptr_t(nd::kGameOver)) = times.gameOver;
            *reinterpret_cast<uint8_t*>(uintptr_t(nd::kInCampaign)) = times.turnWorld.inCampaign;
            const uint32_t tb[5] = {turn.lastWarned, turn.turnStartTime, turn.currDuration, turn.nextWarning, turn.pauseTime};
            std::memcpy(reinterpret_cast<void*>(uintptr_t(nd::kTurnDuration)), tb, sizeof tb);
            *reinterpret_cast<uint32_t*>(uintptr_t(nd::kDPlay)) = dplay ? uint32_t(uintptr_t(fakeDPlay)) : 0;
            times.turn = &turn;
        }
        // SoD_SP's commas in the captions ask game::isMultiplayer: the box is made with this case's g_remoteOn.
        h3::mod::Multiplayer() = times.remoteOn;
        if (commas && times.remoteOn) {
            mine = MakeNormalDialogInfo(st.ui, text.c_str(), type, x, y, res[0], q[0], res[1], q[1], call.special,
                                        call.timeout, res[2], q[2], *small, nullptr);
            CalculateNormalDialogSize(mine, *medium);
        }
        g_choiceClicks.clear();
        if (type == kMbChoose || type == kMbChooseOptional)
            for (int k = Between(rng, 1, 4); k > 0; --k) g_choiceClicks.push_back(rng() % 2 ? 0x7809 : 0x780a);
        clockCallers.clear();
        uistand::g_clockCallers = &clockCallers;
        uistand::g_clock = clock0;
        ref::CallFast<void>(nd::kNormalDialog, text.c_str(), rec[0], rec[1], rec[2], rec[3], rec[4], rec[5], rec[6], rec[7],
                            rec[8], rec[9], rec[10]);
        uistand::g_clockCallers = nullptr;
        *reinterpret_cast<uint32_t*>(uintptr_t(nd::kDPlay)) = 0;
        h3::mod::Multiplayer() = false;
        *reinterpret_cast<int32_t*>(uintptr_t(nd::kRemoteOn)) = 0;
        if (!g_captured.seen) {
            df.Fail("the image's box never reached the window manager");
            continue;
        }
        {  // ours from the image's clock: the reads of doNormalDialog before g_normalDialogStart's, then the solo one
            const size_t none = clockCallers.size();
            size_t first = none, start = none, solo = none;
            for (size_t k = 0; k < clockCallers.size(); ++k) {
                const uint32_t a = clockCallers[k];
                if (((a >= nd::kDoNormalDialog && a < nd::kDoNormalDialogEnd) || (a >= nd::kIsClose && a < nd::kIsCloseEnd)) &&
                    first == none)
                    first = k;  // (isClose's own read too)
                if (a == nd::kStartRead && start == none) start = k;
                if (a == nd::kSoloRead) solo = k;
            }
            if (start == none) {
                df.Fail("doNormalDialog's g_normalDialogStart read not seen");
            } else {
                uint32_t clock = clock0 + 7 * uint32_t(first), reads = 0;
                times.turnWorld.time = [&clock, &reads] {
                    ++reads;
                    return clock += 7;
                };
                uint32_t deadline = h3::ui::NormalDialogDeadline(times, call.timeout);
                df.Eq(int(start - first), int(reads), "the deadline's clock reads");
                clock = clock0 + 7 * uint32_t(solo);
                h3::ui::NormalDialogSoloDeadline(times, deadline);
                df.Eq(solo != none, times.goSolo, "the solo arm's clock read");
                df.Eq(g_capturedDeadline, deadline, "the dialog's deadline");
                deadlines += deadline != 0;
            }
        }
        const auto specs = NormalDialogWidgets(mine, *medium, kGeneralLines[5]);
        st.host.blits.clear();
        std::unique_ptr<DialogBox> box = BuildNormalDialog(st.ui, mine, specs, localPos);
        df.Eq(g_captured.x - BoxX(mine), box->x, "box x");
        df.Eq(g_captured.y - BoxY(mine), box->y, "box y");
        df.Eq(g_captured.w, box->width, "box width");
        df.Eq(g_captured.h, box->height, "box height");
        size_t k = 0;
        for (Widget* w = box->headWidget; w; w = w->next, ++k) {
            if (k >= g_captured.chain.size()) break;
            const auto& r = g_captured.chain[k];
            const std::string wn = "widget " + std::to_string(k) + " ";
            df.Eq(r.id, w->id, (wn + "id").c_str());
            df.Eq(r.status, w->status, (wn + "status").c_str());
            df.Eq(r.x, w->x, (wn + "x").c_str());
            df.Eq(r.y, w->y, (wn + "y").c_str());
            df.Eq(r.w, w->width, (wn + "w").c_str());
            df.Eq(r.h, w->height, (wn + "h").c_str());
        }
        df.Eq(g_captured.chain.size(), k, "widget count");
        st.wm->AddWindow(box.get(), -1, true);
        df.Pixels(g_captured.screen, st.myScreen);
        if (g_captured.blits != st.host.blits) df.Fail("blits");
        // The picture choices (eventWindowHandler's choice arms) on ours, step by step against the image's.
        app::NormalDialogHandlerProbe::Set(handlerApp, type, 0, 0, -1, box.get());
        for (size_t c = 0; c < g_choiceClicks.size() && c < g_choiceSteps.size(); ++c) {
            Message m;
            m.id = kMsgWidget;
            m.codeX = kEvDeselect;
            m.codeY = g_choiceClicks[c];
            app::NormalDialogHandlerProbe::EventHandler(m);
            const ChoiceStep& ref = g_choiceSteps[c];
            const std::string cs = "choice " + std::to_string(c) + " ";
            size_t k = 0;
            for (Widget* w = box->headWidget; w && k < ref.statuses.size(); w = w->next, ++k)
                df.Eq(ref.statuses[k], w->status, (cs + "(" + std::to_string(g_choiceClicks[c]) + ") widget " + std::to_string(k) +
                                                   " id " + std::to_string(w->id) + " status").c_str());
            df.Eq(ref.selection, app::NormalDialogHandlerProbe::Selection(handlerApp), (cs + "selection").c_str());
            df.Pixels(ref.screen, st.myScreen, cs.c_str());
            ++choiceClicks;
        }
        app::NormalDialogHandlerProbe::Set(handlerApp, 1, 0, 0, -1, nullptr);
        st.wm->RemoveWindow(box.get());
        ++boxes;
    }
    st.ui.Dispose(medium);
    st.ui.Dispose(small);
    RefRelease(refMedium);
    RefRelease(refSmall);
    std::printf("  %d layouts (%d with a scrolling text), %d boxes built (%d treasure chest calls), %d with a deadline, "
                "%d picture choices clicked\n",
                layouts, expanded, boxes, chests, deadlines, choiceClicks);
}

// A recording made at one screen size and watched at another: a click recorded in a message box meets the same button or
// picture there (Window::PlacePlayed), though a long text makes the box higher on a higher screen.
TEST(Replay_MessageBoxAtAnotherSize) {
    uistand::Session session(false);
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("GOG with game data only");
    h3::res::Font* medium = st.ui.GetFont("medfont.fnt");
    h3::res::Font* small = st.ui.GetFont("smalfont.fnt");
    CHECK(medium && small);
    if (!medium || !small) return;
    std::mt19937 rng(2149);
    static constexpr int kSizes[][2] = {{800, 600}, {1024, 768}, {1707, 1067}};
    static const int kTypes[] = {kMbOk, kMbYesNo, kMbOkCancel, kMbChoose};
    int boxes = 0, higher = 0, places = 0, wrong = 0;
    for (const auto& made : kSizes)
        for (const auto& shown : kSizes) {
            if (made[0] == shown[0]) continue;
            for (int i = 0; i < 60; ++i) {
                std::string text;
                for (int words = i % 2 ? 150 + int(rng() % 250) : 1 + int(rng() % 60); words > 0; --words) text += "word ";
                int res[3], q[3];
                for (int k = 0; k < 3; ++k) RandomIcon(rng, res[k], q[k]);
                const int type = kTypes[rng() % 4];
                const auto info = [&] {
                    h3::ui::NormalDialogInfo box = MakeNormalDialogInfo(st.ui, text.c_str(), type, -1, -1, res[0], q[0], res[1], q[1], 0, 0, res[2], q[2], *small, nullptr);
                    CalculateNormalDialogSize(box, *medium);
                    return box;
                };
                h3::ui::SetLayout(made[0], made[1]);
                const h3::ui::NormalDialogInfo there = info();
                CHECK(!there.played);
                h3::ui::ScreenLayout played = h3::ui::Layout();
                h3::ui::SetLayout(shown[0], shown[1]);
                h3::ui::SetRulesLayout(&played);
                const h3::ui::NormalDialogInfo here = info();
                h3::ui::SetRulesLayout(nullptr);
                const auto from = NormalDialogWidgets(there, *medium, "or"), to = NormalDialogWidgets(here, *medium, "or");
                std::unique_ptr<DialogBox> box = BuildNormalDialog(st.ui, here, to, 0);
                CHECK(box->played && from.size() == to.size());
                if (!box->played || from.size() != to.size()) continue;
                ++boxes, higher += there.height != here.height;
                for (size_t k = 0; k < from.size(); ++k) {
                    if (from[k].kind != DialogWidgetSpec::kButton && from[k].kind != DialogWidgetSpec::kFrame) continue;
                    int px = there.x + from[k].x + 5, py = there.y + from[k].y + 5;
                    box->PlacePlayed(px, py);
                    ++places, wrong += px != box->x + to[k].x + 5 || py != box->y + to[k].y + 5;
                }
            }
        }
    h3::ui::SetLayout(800, 600);
    st.ui.Dispose(medium);
    st.ui.Dispose(small);
    std::printf("  %d boxes, %d of another height, %d places\n", boxes, higher, places);
    CHECK_EQ(wrong, 0);
    CHECK(higher > 20 && places > 300);
}

// extendedDialog GOG 0x4f7690 (fastcall text, std::vector<type_dialog_resource>*, x, y, timeout): the rewards in pages
// of eight, the text on the first page only (net/debug coverage round 2: no test had run it with rewards). Each page's
// box at the window manager against ExtendedDialogPage + NormalDialogWidgets + BuildNormalDialog: the box, the widget
// chain, the screen and the blits.
TEST(Diff_UiExtendedDialog) {
    uistand::Session session(false);
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("GOG with game data only");
    constexpr uistand::GogAddr kExtendedDialog = 0x4f7690;
    void* refMedium = uistand::Stand::RefGetFont("medfont.fnt");
    void* refSmall = uistand::Stand::RefGetFont("smalfont.fnt");
    res::Font* medium = st.ui.GetFont("medfont.fnt");
    res::Font* small = st.ui.GetFont("smalfont.fnt");
    static std::vector<uint8_t> fakeGame(0x100000, 0);
    st.SetGlobal(nd::kMediumFont, uint32_t(uintptr_t(refMedium)));
    st.SetGlobal(nd::kSmallFont, uint32_t(uintptr_t(refSmall)));
    st.SetGlobal(nd::kGame, uint32_t(uintptr_t(fakeGame.data())));
    st.SetGlobal(nd::kDPlay, 0);
    st.Patch(nd::kDoDialog, uistand::Jump(nd::kDoDialog, reinterpret_cast<const void*>(&StubDoDialog)));
    st.Patch(nd::kDoQuickView, uistand::Jump(nd::kDoQuickView, reinterpret_cast<const void*>(&StubQuickView)));
    st.Patch(nd::kVideoPause, {0xC3});
    st.Patch(nd::kVideoResume, {0xC3});
    SavedImageBytes savedRemote(nd::kRemoteOn, 4), savedSolo(nd::kGoSolo, 1), savedOver(nd::kGameOver, 4),
        savedTurn(nd::kTurnDuration, 0x14);
    *reinterpret_cast<int32_t*>(uintptr_t(nd::kRemoteOn)) = 0;
    *reinterpret_cast<uint8_t*>(uintptr_t(nd::kGoSolo)) = 0;
    std::memset(reinterpret_cast<void*>(uintptr_t(nd::kTurnDuration)), 0, 0x14);
    const int localPos = ref::CallThis<int>(nd::kLocalGamePos, static_cast<void*>(fakeGame.data()));
    static const char* const kGeneralLines[8] = {"", "", "", "", "", "or", "", ""};
    alignas(4) static uint8_t generalText[0x40] = {};
    {
        const uint32_t lines = uint32_t(uintptr_t(kGeneralLines));
        std::memcpy(generalText + 0x20, &lines, 4);
    }
    st.SetGlobal(uistand::ImageAddress(0x6a5d5c), uint32_t(uintptr_t(generalText)));

    std::mt19937 rng(7307);
    Diff df;
    int calls = 0, pages = 0, many = 0;
    const int n = test::Cases(240);
    for (int i = 0; i < n && df.bad < 10; ++i) {
        st.Reset(rng());
        const std::string text = rng() % 8 == 0 ? std::string() : RandomBoxText(rng, rng() % 10 == 0);
        static const int kCounts[] = {0, 1, 2, 3, 4, 5, 7, 8, 9, 12, 16, 17, 23};
        const int count = kCounts[rng() % (sizeof kCounts / sizeof kCounts[0])];
        std::vector<std::pair<int32_t, int32_t>> rewards;
        std::vector<int32_t> flat;
        for (int k = 0; k < count; ++k) {
            int r, q;
            RandomIcon(rng, r, q);
            if (r == kResNone) r = int(rng() % 7), q = int(rng() % 1000);  // the empty icon is the pages' filler
            rewards.push_back({r, q});
            flat.push_back(r);
            flat.push_back(q);
        }
        const int x = rng() % 2 ? -1 : Between(rng, 0, 600), y = rng() % 2 ? -1 : Between(rng, 0, 400);
        df.where = "call " + std::to_string(i) + " with " + std::to_string(count) + " rewards";
        // The image's std::vector<type_dialog_resource>: {allocator, first, last, end}.
        uint32_t vec[4] = {0, 0, 0, 0};
        if (!flat.empty()) {
            vec[1] = uint32_t(uintptr_t(flat.data()));
            vec[2] = vec[3] = uint32_t(uintptr_t(flat.data() + flat.size()));
        }
        g_pages.clear();
        g_collectPages = true;
        uistand::g_clock = uint32_t(rng());
        ref::CallFast<void>(kExtendedDialog, text.c_str(), static_cast<void*>(vec), x, y, 0);
        g_collectPages = false;
        size_t at = 0, page = 0;
        std::string pageText = text;
        do {
            const NormalDialogInfo info = ExtendedDialogPage(st.ui, pageText, rewards, at, x, y, 0, *small, *medium, nullptr);
            pageText.clear();
            const std::string pw = df.where;
            df.where = pw + " page " + std::to_string(page);
            if (page >= g_pages.size()) {
                df.Fail("the image showed fewer pages");
                df.where = pw;
                break;
            }
            const Captured& c = g_pages[page];
            const auto specs = NormalDialogWidgets(info, *medium, kGeneralLines[5]);
            st.host.blits.clear();
            std::unique_ptr<DialogBox> box = BuildNormalDialog(st.ui, info, specs, localPos);
            df.Eq(c.x - BoxX(info), box->x, "box x");
            df.Eq(c.y - BoxY(info), box->y, "box y");
            df.Eq(c.w, box->width, "box width");
            df.Eq(c.h, box->height, "box height");
            size_t k = 0;
            for (Widget* w = box->headWidget; w; w = w->next, ++k) {
                if (k >= c.chain.size()) break;
                const auto& r = c.chain[k];
                const std::string wn = "widget " + std::to_string(k) + " ";
                df.Eq(r.id, w->id, (wn + "id").c_str());
                df.Eq(r.status, w->status, (wn + "status").c_str());
                df.Eq(r.x, w->x, (wn + "x").c_str());
                df.Eq(r.y, w->y, (wn + "y").c_str());
                df.Eq(r.w, w->width, (wn + "w").c_str());
                df.Eq(r.h, w->height, (wn + "h").c_str());
            }
            df.Eq(c.chain.size(), k, "widget count");
            st.wm->AddWindow(box.get(), -1, true);
            df.Pixels(c.screen, st.myScreen);
            if (c.blits != st.host.blits) df.Fail("blits");
            st.wm->RemoveWindow(box.get());
            df.where = pw;
            ++page;
        } while (at < rewards.size());
        df.Eq(g_pages.size(), page, "pages");
        ++calls;
        pages += int(page);
        many += page > 1;
    }
    st.ui.Dispose(medium);
    st.ui.Dispose(small);
    RefRelease(refMedium);
    RefRelease(refSmall);
    std::printf("  %d calls, %d pages (%d calls of more than one page)\n", calls, pages, many);
}

// ---- subwindows ----

TEST(Diff_UiSubWindow) {
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("GOG with game data only");
    constexpr uistand::GogAddr kWindow = 0x5fe9f0, kFrame = 0x450130;
    constexpr uistand::GogAddr kSubCtor = 0x5aa3c0, kSubAdd = 0x5aa4a0, kSubDraw = 0x5aa4f0, kSubSave = 0x5aa560,
                       kSubRestore = 0x5aa610;
    std::mt19937 rng(9113);
    Diff df;
    const int n = test::Cases(400);
    for (int i = 0; i < n && df.bad < 10; ++i) {
        st.Reset(rng());
        df.where = "subwindow " + std::to_string(i);
        const int wx = Between(rng, 0, 400), wy = Between(rng, 0, 300);
        std::vector<uint8_t> refWin(0x80, 0), refSub(0x40, 0);
        ref::CallThis<void*>(kWindow, static_cast<void*>(refWin.data()), wx + uistand::CanvasX(), wy + uistand::CanvasY(),
                             800 - wx, 600 - wy, 0);
        Window win(st.ui, wx, wy, 800 - wx, 600 - wy, 0);
        const int sx = Between(rng, 0, 200), sy = Between(rng, 0, 150);
        const int sw = Between(rng, 1, 800 - wx - sx), sh = Between(rng, 1, 600 - wy - sy);
        ref::CallThis<void*>(kSubCtor, static_cast<void*>(refSub.data()), sx, sy, sw, sh, static_cast<void*>(refWin.data()));
        SubWindow sub(sx, sy, sw, sh, &win);
        // Coloured frames inside the subwindow (FrameRect clips only the right and bottom edges).
        std::vector<std::vector<uint8_t>> refFrames;
        std::vector<std::unique_ptr<ColoredBorderFrame>> frames;
        const int count = Between(rng, 0, 8);
        for (int k = 0; k < count; ++k) {
            const int fw = Between(rng, 1, sw), fh = Between(rng, 1, sh);
            const int fx = Between(rng, 0, sw - fw), fy = Between(rng, 0, sh - fh);
            const int id = Between(rng, -5, 40), color = int(rng() & 0xffff);
            refFrames.emplace_back(size_t(0x80), uint8_t(0));
            ref::CallThis<void*>(kFrame, static_cast<void*>(refFrames.back().data()), fx, fy, fw, fh, id, color, 0);
            frames.push_back(std::make_unique<ColoredBorderFrame>(st.ui, fx, fy, fw, fh, id, color, 0));
            ref::CallThis<void>(kSubAdd, static_cast<void*>(refSub.data()), static_cast<void*>(refFrames.back().data()), -1);
            sub.AddWidget(frames.back().get(), -1);
        }
        df.Eq(Rd<int32_t>(refSub.data(), 0x28), sub.lowId, "low id");
        df.Eq(Rd<int32_t>(refSub.data(), 0x2c), sub.highId, "high id");
        for (int k = 0; k < count; ++k) {
            df.Eq(Rd<int16_t>(refFrames[k].data(), 0x18), frames[k]->x, "widget x");
            df.Eq(Rd<int16_t>(refFrames[k].data(), 0x1a), frames[k]->y, "widget y");
        }
        const uint32_t clock0 = uint32_t(rng());
        uistand::g_clock = clock0;
        ref::CallThis<void>(kSubSave, static_cast<void*>(refSub.data()));
        uistand::g_clock = clock0;
        sub.SaveBackground();
        const bool update = rng() % 2 == 0;
        const int lo = rng() % 2 ? kAllWidgetsLow : Between(rng, -5, 20), hi = rng() % 2 ? kAllWidgetsHigh : Between(rng, 0, 40);
        ref::CallThis<void>(kSubDraw, static_cast<void*>(refSub.data()), int(update), lo, hi);
        sub.Draw(update, lo, hi);
        df.Screens(st);
        ref::CallThis<void>(kSubRestore, static_cast<void*>(refSub.data()));
        sub.RestoreBackground();
        df.Screens(st);
        df.Eq(Rd<uint32_t>(refSub.data(), 0x30) != 0, sub.background != nullptr, "background");
        for (auto& f : refFrames) RefDestroy(f.data());
        RefDestroy(refSub.data());
    }
    std::printf("  %d subwindows\n", n);
}

namespace {
std::vector<std::string>* g_videoCalls = nullptr;
void __cdecl RecordVideoPause() {
    if (g_videoCalls) g_videoCalls->push_back("videoPause");
}
void __cdecl RecordVideoResume() {
    if (g_videoCalls) g_videoCalls->push_back("videoResume");
}
void __fastcall RecordQuickView(void*, int, void*) {
    if (g_videoCalls) g_videoCalls->push_back("dialog");
}
int __fastcall RecordDoDialog(void*, int, void*, void*, int) {
    if (g_videoCalls) g_videoCalls->push_back("dialog");
    return 0;
}

// The App's video calls recorded instead of the playback host's.
struct VideoCallApp : app::App {
    using App::App;
    std::vector<std::string>* calls = nullptr;
    void VideoPause() override { calls->push_back("videoPause"); }
    void VideoResume() override { calls->push_back("videoResume"); }
};
}  // namespace

// doNormalDialog GOG 0x4f6990's videoPause GOG 0x5977a0 before the box's modal loop and videoResume GOG 0x597850 after
// it (AUD-AVNET-13: App::DoNormalDialog had neither, so a video under a message box went on drawing and playing):
// the image's normalDialog with both recorded and the window manager's loop stubbed, against App::RunNormalDialog with
// the App's video calls recorded and the quick view's loop ended at its first pass (a pop-up: doQuickView; the image's
// doDialog is recorded too in case a box goes there).
TEST(Diff_UiNormalDialogVideoPause) {
    uistand::Session session(false);
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("GOG with game data only");
    void* refMedium = uistand::Stand::RefGetFont("medfont.fnt");
    void* refSmall = uistand::Stand::RefGetFont("smalfont.fnt");
    res::Font* medium = st.ui.GetFont("medfont.fnt");
    res::Font* small = st.ui.GetFont("smalfont.fnt");
    static std::vector<uint8_t> fakeGame(0x100000, 0);
    st.SetGlobal(nd::kMediumFont, uint32_t(uintptr_t(refMedium)));
    st.SetGlobal(nd::kSmallFont, uint32_t(uintptr_t(refSmall)));
    st.SetGlobal(nd::kGame, uint32_t(uintptr_t(fakeGame.data())));
    st.SetGlobal(nd::kDPlay, 0);
    static const char* const kGeneralLines[8] = {"", "", "", "", "", "or", "", ""};
    alignas(4) static uint8_t generalText[0x40] = {};
    {
        const uint32_t lines = uint32_t(uintptr_t(kGeneralLines));
        std::memcpy(generalText + 0x20, &lines, 4);
    }
    st.SetGlobal(uistand::ImageAddress(0x6a5d5c), uint32_t(uintptr_t(generalText)));
    SavedImageBytes savedRemote(nd::kRemoteOn, 4), savedSolo(nd::kGoSolo, 1), savedOver(nd::kGameOver, 4),
        savedTurn(nd::kTurnDuration, 0x14);
    *reinterpret_cast<int32_t*>(uintptr_t(nd::kRemoteOn)) = 0;
    *reinterpret_cast<uint8_t*>(uintptr_t(nd::kGoSolo)) = 0;
    std::memset(reinterpret_cast<void*>(uintptr_t(nd::kTurnDuration)), 0, 0x14);
    st.Patch(nd::kDoDialog, uistand::Jump(nd::kDoDialog, reinterpret_cast<const void*>(&RecordDoDialog)));
    st.Patch(nd::kDoQuickView, uistand::Jump(nd::kDoQuickView, reinterpret_cast<const void*>(&RecordQuickView)));
    st.Patch(nd::kVideoPause, uistand::Jump(nd::kVideoPause, reinterpret_cast<const void*>(&RecordVideoPause)));
    st.Patch(nd::kVideoResume, uistand::Jump(nd::kVideoResume, reinterpret_cast<const void*>(&RecordVideoResume)));

    // Ours: a headless App over the stand's resources and fonts, its own window manager on a scratch screen.
    app::Options o;
    o.headless = true;
    VideoCallApp a(o);
    std::vector<std::string> ours;
    a.calls = &ours;
    a.ui.host = &a;
    a.ui.res = st.ui.res;
    a.ui.blend = st.ui.blend;
    a.ui.systemPalette = st.ui.systemPalette;
    a.ui.playerPalette = st.ui.playerPalette;
    a.ui.playerPalette24 = st.ui.playerPalette24;
    a.ui.input = st.ui.input;
    a.smallFont = small;
    a.mediumFont = medium;
    static std::vector<uint16_t> screen(800 * 600);
    a.wm = std::make_unique<WindowManager>(a.ui);
    a.ui.wm = a.wm.get();
    a.wm->Open(-1, 800, 600, 800 * 2, screen.data());
    // The quick view's loop ends at its first pass.
    a.wm->quickViewNet = [&ours] {
        ours.push_back("dialog");
        return true;
    };

    std::vector<std::string> image;
    for (const int type : {kMbPopup}) {
        image.clear();
        ours.clear();
        g_videoCalls = &image;
        ref::CallFast<void>(nd::kNormalDialog, "The box", type, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0);
        g_videoCalls = nullptr;
        screens::NormalDialogArgs call;
        call.text = "The box";
        call.type = type;
        a.RunNormalDialog(call);
        const std::vector<std::string> want = {"videoPause", "dialog", "videoResume"};
        CHECK(image == want);
        CHECK(ours == image);
        if (ours != image) {
            std::printf("  type %d: image", type);
            for (const std::string& s : image) std::printf(" %s", s.c_str());
            std::printf("; ours");
            for (const std::string& s : ours) std::printf(" %s", s.c_str());
            std::printf("\n");
        }
    }
    a.wm.reset();
    st.ui.Dispose(medium);
    st.ui.Dispose(small);
    RefRelease(refMedium);
    RefRelease(refSmall);
}
