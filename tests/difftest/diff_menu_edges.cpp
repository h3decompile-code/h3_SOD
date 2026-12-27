// Edge cases of the menu screens' shared input (re/notes/branch_coverage.md, "UI test rows 2: menu / lobby /
// campaign"): direct diff tests of the functions the screen tests reach only with common input - the image's function
// and ours over every value their branches look at (GOG only).
//   Diff_MenuEdges_AsciiConvert - inputManager::asciiConvert over every scan code with each shift / control / alt state;
//   Diff_MenuEdges_ForceMouseMove - inputManager::forceMouseMove with each key state (GetKeyState), the busy flag and
//     a full ring; the keyboard handler with the same key states (the qualifiers of its messages);
//   Diff_MenuEdges_CharPressed - textEntryWidget::getCharPressed with the keypad's high-byte codes and the braces;
//   Diff_MenuEdges_NormalDialogHandler - normalDialogHandler / eventWindowHandler: an expired turn before and after
//     15 s (exitNormalDialog's answer per box type, the random choice), the deadline, the reply buttons, the network
//     handler's parked message;
//   Diff_MenuEdges_WaitHandler - waitHandler: the wait box's buttons.
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "app/app.h"
#include "difftest/app_dialog_probe.h"
#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "difftest/rng_trace.h"
#include "h3/ui/input.h"
#include "h3/ui/normal_dialog.h"
#include "h3/ui/widgets.h"
#include "test.h"

using namespace h3::ui;
using uistand::RefMessage;

namespace {
namespace g {  // GOG addresses
constexpr uint32_t kAsciiConvert = 0x4ec6f0, kForceMouseMove = 0x4ecc00, kKeyboardHandler = 0x4ec0e0;
constexpr uint32_t kMouseHandler = 0x4ec290;
constexpr uint32_t kGetCharPressed = 0x5baba0;
constexpr uint32_t kNormalDialogHandler = 0x4f08d0, kEventWindowHandler = 0x4f0fc0;
constexpr uint32_t kGameTimeGet = 0x4f82e0, kTurnExpired = 0x557aa0;
constexpr uint32_t kDialogDeadline = 0x697784, kRemoteOn = 0x69954c, kDPlay = 0x69d808, kDialogType = 0x699520;
constexpr uint32_t kSelection = 0x6993d4, kNormalDialogStart = 0x699588, kAdvManager = 0x699268, kDialogReturn = 0x38;  // +g_windowManager
}  // namespace g
constexpr ref::Addr kSrand = {0x61841f, 0x6174af};  // cdecl srand(seed)
constexpr ref::Addr kRand = {0x61842c, 0x6174bc};    // cdecl rand()

int Between(std::mt19937& rng, int lo, int hi) { return lo + int(rng() % uint32_t(hi - lo + 1)); }

struct Diff {
    int bad = 0;
    std::string where;
    template <class A, class B>
    void Eq(A a, B b, const char* what) {
        if (static_cast<long long>(a) == static_cast<long long>(b)) return;
        if (bad++ < 10)
            test::Fail(__FILE__, __LINE__, where + ": " + what + " " + std::to_string(static_cast<long long>(a)) + " vs " +
                                               std::to_string(static_cast<long long>(b)));
    }
};

// GetKeyState of the image (USER32 import, hooked for the process): the test's key state; 0 - nothing held.
int g_keys = 0;  // bit 0 Control (VK 0x11), bit 1 Alt (0x12), bit 2 Shift (0x10)
short __stdcall FakeGetKeyState(int vk) {
    const bool down = (vk == 0x11 && (g_keys & 1)) || (vk == 0x12 && (g_keys & 2)) || (vk == 0x10 && (g_keys & 4));
    return short(down ? 0x8000 : 0);
}
int Qualifiers(int keys) { return (keys & 1 ? kModControl : 0) | (keys & 2 ? kModAlt : 0) | (keys & 4 ? kModShift : 0); }

class KeyHost : public InputHost {
public:
    int CurrentQualifiers() override { return Qualifiers(g_keys); }
    void KeyCommand(int scanCode) override { commands.push_back(scanCode); }
    std::vector<int> commands;  // the F1 / F4 menu commands (uitest10)
};

// The keyboard handler's F1 / F4 menu command: appCommand GOG 0x4f8060 (fastcall hwnd, WM_COMMAND, wParam, lParam;
// RET 8) recorded instead of run (the help / full-screen menu items) while the patch lives (uitest10).
std::vector<unsigned> g_appCommands;
int __fastcall FakeAppCommand(void* /*hwnd*/, unsigned msg, unsigned wParam, long /*lParam*/) {
    g_appCommands.push_back(msg == 0x111 ? wParam : 0xffffffffu);
    return 0;
}
class ImageEntryPatch {
public:
    ImageEntryPatch(uint32_t at, const void* thunk) : at_(reinterpret_cast<uint8_t*>(uintptr_t(at))) {
        std::memcpy(saved_, at_, 5);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(thunk) - (uintptr_t(at_) + 5));
        at_[0] = 0xE9;
        std::memcpy(at_ + 1, &rel, 4);
    }
    ~ImageEntryPatch() { std::memcpy(at_, saved_, 5); }
    ImageEntryPatch(const ImageEntryPatch&) = delete;
    ImageEntryPatch& operator=(const ImageEntryPatch&) = delete;

private:
    uint8_t* at_;
    uint8_t saved_[5] = {};
};

void SameRing(Diff& df, const uint8_t* ref, const InputManager& mine) {
    df.Eq(*reinterpret_cast<const int32_t*>(ref + 0x838), mine.head, "head");
    df.Eq(*reinterpret_cast<const int32_t*>(ref + 0x83c), mine.tail, "tail");
    df.Eq(*reinterpret_cast<const int32_t*>(ref + 0x840), mine.bufferBusy, "busy");
    for (int k = 0; k < InputManager::kQueue; ++k) {
        const int32_t* r = reinterpret_cast<const int32_t*>(ref + 0x38 + 32 * k);
        const Message& m = mine.buffer[k];
        if (r[0] != m.id || r[1] != m.codeX || r[2] != m.codeY || r[3] != m.qualifier || r[4] != m.mouseX ||
            r[5] != m.mouseY) {
            df.Eq(r[0], m.id, ("slot " + std::to_string(k) + " id").c_str());
            df.Eq(r[1], m.codeX, "codeX");
            df.Eq(r[3], m.qualifier, "qualifier");
            return;
        }
    }
}

}  // namespace

// inputManager::asciiConvert GOG 0x4ec6f0: the scan-code table's byte (the function keys' whole word), the lower case
// of letters without a shift, the shifted digits and punctuation; every code of the 128-entry table (larger codes read
// past it in both) with every qualifier combination the two tests look at.
TEST(Diff_MenuEdges_AsciiConvert) {
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("GOG with game data only");
    KeyHost host;
    InputManager mine(host);
    mine.Open(1);
    Diff df;
    static const int kQualifiers[] = {0, kModShift, 2, kModShiftKeys, kModControl, kModAlt, kModAlt | kModShift,
                                      kModControl | 2, 0x200, 0x201, -1};
    int cases = 0, changed = 0;
    for (int code = 0; code < 0x80; ++code)
        for (int q : kQualifiers) {
            df.where = "code " + std::to_string(code) + " qualifier " + std::to_string(q);
            RefMessage r;
            r.id = kMsgKeyDown;
            r.codeX = code;
            r.qualifier = q;
            ref::CallThis<void>(g::kAsciiConvert, static_cast<void*>(st.refInput), static_cast<void*>(&r));
            Message m;
            m.id = kMsgKeyDown;
            m.codeX = code;
            m.qualifier = q;
            mine.AsciiConvert(m);
            df.Eq(r.codeX, m.codeX, "converted code");
            df.Eq(r.qualifier, m.qualifier, "qualifier");
            ++cases;
            changed += r.codeX != code;
        }
    std::printf("  %d conversions (%d changed the code)\n", cases, changed);
    CHECK_EQ(df.bad, 0);
}

// inputManager::forceMouseMove GOG 0x4ecc00 (a mouse-move message at the pointer with GetKeyState's qualifiers; a busy
// ring is left alone; a full ring drops its oldest message) and keyboardMessageHandler GOG 0x4ec0e0 with the same key
// states, from random ring positions; mouseMessageHandler GOG 0x4ec290 between the steps.
TEST(Diff_MenuEdges_ForceMouseMove) {
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("GOG with game data only");
    if (!ref::HookImport("USER32.dll", "GetKeyState", reinterpret_cast<const void*>(&FakeGetKeyState)))
        SKIP("no GetKeyState import");
    KeyHost host;
    InputManager mine(host);
    mine.Open(1);
    std::mt19937 rng(4417);
    Diff df;
    int calls = 0, busy = 0, wraps = 0, mice = 0, menus = 0, closedCalls = 0;
    std::mt19937 mouseRng(5531);
    std::mt19937 keyRng(6047);  // the menu keys and the closed manager (uitest10): the other streams draw as before
    const ImageEntryPatch appCommand(0x4f8060, reinterpret_cast<const void*>(&FakeAppCommand));
    const int n = test::Cases(300);
    for (int i = 0; i < n && df.bad < 10; ++i) {
        st.Reset(rng());
        df.where = "case " + std::to_string(i);
        // The same ring on both sides: empty, at a random position, or full (head one past the tail).
        const int tail = Between(rng, 0, 63);
        const int mode = int(rng() % 3);
        const int head = mode == 0 ? tail : mode == 1 ? Between(rng, 0, 63) : (tail + 1) % 64;
        std::memset(st.refInput + 0x38, 0, 32 * 64);
        for (Message& m : mine.buffer) m = Message{};
        std::memcpy(st.refInput + 0x838, &head, 4);
        std::memcpy(st.refInput + 0x83c, &tail, 4);
        mine.head = head;
        mine.tail = tail;
        const int steps = Between(rng, 1, 70);
        for (int k = 0; k < steps; ++k) {
            g_keys = int(rng() % 8);
            const int b = rng() % 6 == 0 ? 1 : 0;
            std::memcpy(st.refInput + 0x840, &b, 4);
            mine.bufferBusy = b;
            busy += b;
            const int before = mine.tail;
            if (rng() % 3) {
                ref::CallThis<void>(g::kForceMouseMove, static_cast<void*>(st.refInput));
                mine.ForceMouseMove();
            } else {
                const unsigned msg = rng() % 2 ? 0x100 : 0x101;
                int scan = Between(rng, 1, 0x58);
                // F1 / F4 (uitest10): the menu command, recorded on both sides (appCommand patched); otherwise
                // another key as before.
                const bool menuKey = (scan == 0x3b || scan == 0x3e) && keyRng() % 2 == 0;
                if ((scan == 0x3b || scan == 0x3e) && !menuKey) scan = 0x10;
                const long lp = long(uint32_t(scan) << 16 | (rng() & 0xffff));
                // A manager that is not open (status != 1: the message is not taken, 0x4ec0ff) now and then.
                const bool closed = keyRng() % 12 == 0;
                if (closed) {
                    const int status = 2;
                    std::memcpy(st.refInput + 0x34, &status, 4);
                    mine.status = status;
                }
                g_appCommands.clear();
                host.commands.clear();
                const int r = ref::CallFast<int>(g::kKeyboardHandler, nullptr, msg, 0, lp);
                const int m = mine.KeyboardMessage(msg, lp, true, false) ? 1 : 0;
                df.Eq(r, m, "keyboard handler result");
                df.Eq(g_appCommands.size(), host.commands.size(), "menu commands");
                for (size_t c = 0; c < g_appCommands.size() && c < host.commands.size(); ++c)
                    df.Eq(g_appCommands[c], host.commands[c] == kKeyF1 ? 0x9c74u : host.commands[c] == kKeyF4 ? 0x9c49u : 0u,
                          "menu command");
                menus += int(g_appCommands.size());
                if (closed) {
                    ++closedCalls;
                    const int open = 1;
                    std::memcpy(st.refInput + 0x34, &open, 4);
                    mine.status = 1;
                }
            }
            wraps += before == 63 && mine.tail == 0;
            ++calls;
            SameRing(df, st.refInput, mine);
            // mouseMessageHandler GOG 0x4ec290 between the steps (uitest4): every mouse message and a few others, the
            // key qualifiers, a busy ring, a manager not open (status != 1), a full ring dropping its oldest message.
            // From a stream of its own: the steps above draw as they did.
            if (mouseRng() % 3 == 0) {
                g_keys = int(mouseRng() % 8);
                const int b = mouseRng() % 8 == 0 ? 1 : 0;
                std::memcpy(st.refInput + 0x840, &b, 4);
                mine.bufferBusy = b;
                const int status = mouseRng() % 10 == 0 ? 2 : 1;
                std::memcpy(st.refInput + 0x34, &status, 4);
                mine.status = status;
                const unsigned msg = 0x200 + unsigned(mouseRng() % 9);
                const long lp = long(mouseRng());
                const int r = ref::CallFast<int>(g::kMouseHandler, nullptr, msg, 0, lp);
                const int m = mine.MouseMessage(msg, lp) ? 1 : 0;
                df.Eq(r, m, "mouse handler result");
                const int open = 1;
                std::memcpy(st.refInput + 0x34, &open, 4);
                mine.status = 1;
                mice += r == 0;
                SameRing(df, st.refInput, mine);
            }
        }
    }
    g_keys = 0;
    const int zero = 0;
    std::memcpy(st.refInput + 0x840, &zero, 4);
    // No input manager (g_inputManager NULL, 0x4ec0ef): the message is not taken. Ours: Platform::Feed's guard (no
    // InputManager, nothing queued).
    {
        uint32_t* global = reinterpret_cast<uint32_t*>(uintptr_t(0x6994e0));
        const uint32_t saved = *global;
        *global = 0;
        const int r = ref::CallFast<int>(g::kKeyboardHandler, nullptr, 0x100u, 0, long(0x1e0001));
        *global = saved;
        df.Eq(r, 1, "keyboard handler without a manager");
    }
    std::printf("  %d calls (%d on a busy ring, %d wraps, %d with the manager closed, %d menu commands), %d mouse "
                "messages queued\n", calls, busy, wraps, closedCalls, menus, mice);
    CHECK_EQ(df.bad, 0);
    CHECK(menus > 0);
}

// textEntryWidget::getCharPressed GOG 0x5baba0 (static in effect: ECX unused): the keypad digits in a code's high
// byte (0x47..0x52 and the two non-digits between them), any other high byte, the braces, negative codes.
TEST(Diff_MenuEdges_CharPressed) {
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("GOG with game data only");
    TextEntry entry(st.ui, 10, 10, 100, 20, 10, "", "smalfont.fnt", 1, 0, nullptr, 0, 5, 0, 0, 0, 0);
    Diff df;
    std::vector<int> codes;
    for (int c = -300; c < 0x200; ++c) codes.push_back(c);
    for (int hi = 0; hi < 0x100; ++hi)
        for (int lo : {0, 0x7b, 0x7d, 0xff}) codes.push_back(hi << 8 | lo);
    for (int c : {0x10000, 0x14700, 0x7fffffff, int(0x80000000u), int(0xffff4700u), int(0xffffff7bu)}) codes.push_back(c);
    int digits = 0;
    for (int c : codes) {
        df.where = "code " + std::to_string(c);
        RefMessage r;
        r.id = kMsgKeyDown;
        r.codeX = c;
        const char ref = static_cast<char>(ref::CallThis<uint8_t>(g::kGetCharPressed, nullptr, static_cast<void*>(&r)));
        Message m;
        m.id = kMsgKeyDown;
        m.codeX = c;
        const char ours = entry.CharPressed(m);
        df.Eq(int(ref), int(ours), "char");
        digits += c >= 0x100 && ref != 0;
    }
    std::printf("  %zu codes (%d keypad digits)\n", codes.size(), digits);
    CHECK_EQ(df.bad, 0);
}

namespace {
uint32_t g_now = 0;
bool g_expired = false;
// The network arm: g_remoteOn, a stand-in g_dPlay (+0xf0 its message handler: CDPlayHeroes::getNetMsgHandler GOG
// 0x5537a0) and handler. checkHandleNet (vtable +4, thiscall (popup, &received)) sets the case's received flag,
// getAbortPopupMsg (+8) returns the case's parked message. Ours: App::DialogNetCheck over the same values.
int g_remote = 0, g_dplayKind = 0;  // g_dplayKind: 0 no g_dPlay, 1 no handler, 2 a handler
int g_netReceived = 0, g_netAbort = 0, g_refChecks = 0, g_ourChecks = 0, g_refPopupArg = -1;
void __fastcall FakeCheckHandleNet(void*, int, int popup, uint8_t* received) {
    ++g_refChecks;
    g_refPopupArg = popup;
    *received = uint8_t(g_netReceived);
}
int __fastcall FakeGetAbortPopupMsg(void*, int) { return g_netAbort; }
const void* const kFakeHandlerVtable[3] = {nullptr, reinterpret_cast<const void*>(&FakeCheckHandleNet),
                                           reinterpret_cast<const void*>(&FakeGetAbortPopupMsg)};
struct FakeHandler {
    const void* vtable;
} g_fakeHandler{kFakeHandlerVtable};
uint8_t g_fakeDPlay[0x100] = {};
class ClockApp : public app::App {
public:
    explicit ClockApp(app::Options o) : App(std::move(o)) {}
    uint32_t Time() override { return g_now; }
    bool TurnExpired() override { return g_expired; }
    bool DialogNetCheck(uint8_t& received, bool& abort) override {
        if (!g_remote || g_dplayKind != 2) return false;
        ++g_ourChecks;
        received = uint8_t(g_netReceived);
        abort = g_netAbort != 0;
        return true;
    }
};
}  // namespace

// normalDialogHandler GOG 0x4f08d0 and eventWindowHandler GOG 0x4f0fc0 over the box types, the turn expired or not
// with the box open shorter and longer than 15 s, a deadline set and passed or not, the network arm (g_remoteOn with
// g_dPlay NULL, a g_dPlay without a handler, a handler that received a message or not, with a parked message or not),
// and the reply buttons' messages.
TEST(Diff_MenuEdges_NormalDialogHandler) {
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("GOG with game data only");
    app::Options o;
    o.headless = true;
    ClockApp a(o);
    a.ui.host = &a;  // (App::Run sets it)
    a.wm = std::make_unique<WindowManager>(a.ui);
    a.ui.wm = a.wm.get();
    // The image's clock and turn timer read the test's values.
    const uint32_t nowAt = uint32_t(uintptr_t(&g_now)), expAt = uint32_t(uintptr_t(&g_expired));
    st.Patch(g::kGameTimeGet, {0xA1, uint8_t(nowAt), uint8_t(nowAt >> 8), uint8_t(nowAt >> 16), uint8_t(nowAt >> 24), 0xC3});
    st.Patch(g::kTurnExpired, {0xA0, uint8_t(expAt), uint8_t(expAt >> 8), uint8_t(expAt >> 16), uint8_t(expAt >> 24), 0xC3});
    st.SetGlobal(g::kAdvManager, 0);
    st.SetGlobal(g::kDPlay, 0);
    std::mt19937 rng(5023);
    Diff df;
    int cases = 0, exits = 0, deadlines = 0, timeouts = 0, netAborts = 0;
    static const int kSelections[] = {0x7809, 0x780a, -1};  // g_normalDialogSelection
    static const int kTypes[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 0, 11, -1};
    static const int kCodes[] = {0x7800, kReturnCancel, kReturnOk, 0x7803, 0x7804, kReturnAccept, kReturnDecline,
                                 0x7807, 0x7808, 0x780b, 5, 0};
    const int n = 4000;  // (fast: the whole set in the sample too)
    for (int i = 0; i < n && df.bad < 10; ++i) {
        const int type = kTypes[rng() % (sizeof kTypes / sizeof kTypes[0])];
        g_now = uint32_t(Between(rng, 0, 200000)) + (rng() % 8 == 0 ? 0xfffe0000u : 0u);
        const uint32_t start = g_now - uint32_t(Between(rng, 0, 30000)) + (rng() % 10 == 0 ? 30000u : 0u);
        uint32_t deadline = 0;
        if (rng() % 3 == 0) deadline = rng() % 2 ? g_now + uint32_t(Between(rng, -500, 500)) : uint32_t(Between(rng, 1, 15000));
        g_expired = rng() % 2 == 0;
        const int remote = rng() % 3 == 0 ? 1 : 0;
        g_remote = remote;
        g_dplayKind = rng() % 4 ? 2 : int(rng() % 2);
        g_netReceived = int(rng() % 3 != 0);
        g_netAbort = rng() % 2 ? 0 : int(1 + rng() % 0x1000);
        {
            const uint32_t h = g_dplayKind == 2 ? uint32_t(uintptr_t(&g_fakeHandler)) : 0;
            std::memcpy(g_fakeDPlay + 0xf0, &h, 4);
        }
        g_refChecks = g_ourChecks = 0;
        g_refPopupArg = -1;
        const bool viaEvent = rng() % 5 == 0;
        const uint32_t seed = rng();
        const int selection = kSelections[rng() % 3];
        Message m;
        const int what = int(rng() % 4);
        if (what == 0) {
            m.id = kMsgWidget;
            m.codeX = kEvDeselect;
            m.codeY = kCodes[rng() % (sizeof kCodes / sizeof kCodes[0])];
        } else if (what == 1) {
            m.id = kMsgWidget;
            m.codeX = Between(rng, 0, 15);
            m.codeY = kCodes[rng() % (sizeof kCodes / sizeof kCodes[0])];
        } else {
            static const int kIds[] = {kMsgKeyDown, kMsgLeftDown, kMsgMouseMove, kMsgNone};
            m.id = kIds[rng() % 4];
            m.codeX = Between(rng, 0, 800);
            m.codeY = Between(rng, 0, 600);
        }
        df.where = "case " + std::to_string(i) + " type " + std::to_string(type) + (viaEvent ? " event" : "");
        st.SetGlobal(g::kDialogType, uint32_t(type));
        st.SetGlobal(g::kDialogDeadline, deadline);
        st.SetGlobal(g::kNormalDialogStart, start);
        st.SetGlobal(g::kRemoteOn, uint32_t(remote));
        st.SetGlobal(g::kDPlay, g_dplayKind ? uint32_t(uintptr_t(g_fakeDPlay)) : 0);
        st.SetGlobal(g::kSelection, uint32_t(selection));
        const int sentinel = 0x5a5a;
        std::memcpy(st.refWm + g::kDialogReturn, &sentinel, 4);
        RefMessage r = uistand::ToRef(m, 0);
        ref::CallCdecl<void>(kSrand, seed);
        const int rr = ref::CallFast<int>(viaEvent ? g::kEventWindowHandler : g::kNormalDialogHandler,
                                          static_cast<void*>(&r));
        app::NormalDialogHandlerProbe::Set(a, type, deadline, start, selection);
        a.wm->dialogReturn = sentinel;
        a.state.game.rng.Seed(seed);  // exitNormalDialog's choice draws the game's generator (RNG-F2)
        const int mr = viaEvent ? app::NormalDialogHandlerProbe::EventHandler(m) : app::NormalDialogHandlerProbe::Handler(m);
        df.Eq(rr, mr, "result");
        df.Eq(r.id, m.id, "msg id");
        df.Eq(r.codeX, m.codeX, "msg codeX");
        df.Eq(r.codeY, m.codeY, "msg codeY");
        int32_t refReturn;
        std::memcpy(&refReturn, st.refWm + g::kDialogReturn, 4);
        df.Eq(refReturn, a.wm->dialogReturn, "dialog return");
        df.Eq(uistand::At<uint32_t>(g::kDialogDeadline), app::NormalDialogHandlerProbe::Deadline(a), "deadline");
        df.Eq(g_refChecks, g_ourChecks, "checkHandleNet calls");
        if (g_refChecks) df.Eq(g_refPopupArg, 1, "checkHandleNet's popup argument");
        // The generator after the step (the choice's draw or none): the next draw on both sides.
        df.Eq(int(rngtrace::SameRng(kRand, a.state.game.rng)), 1, "rand state after");
        netAborts += g_refChecks && g_netReceived && g_netAbort;
        ++cases;
        exits += refReturn != sentinel && m.codeX == 10 && m.codeY == 10;
        deadlines += !deadline && uistand::At<uint32_t>(g::kDialogDeadline) != 0;
        timeouts += refReturn == 9999;
    }
    st.SetGlobal(g::kDPlay, 0);
    std::printf("  %d handler calls (%d ended the box at once, %d set a deadline, %d timed out, %d parked messages)\n",
                cases, exits, deadlines, timeouts, netAborts);
    CHECK_EQ(df.bad, 0);
}

// waitHandler GOG 0x4f7620 (the wait box's handler): every message kind, the dialog buttons' ids around
// 0x7800..0x7802; the window manager's answer and the message it forwards. (pollSound GOG 0x4ed490, the sound poll,
// returns at once in the image; g_waitDialogActive 0x699254 is read by nothing ported: not compared.)
TEST(Diff_MenuEdges_WaitHandler) {
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("GOG with game data only");
    app::Options o;
    o.headless = true;
    ClockApp a(o);
    a.ui.host = &a;
    a.wm = std::make_unique<WindowManager>(a.ui);
    a.ui.wm = a.wm.get();
    constexpr uint32_t kWaitHandler = 0x4f7620, kPollSound = 0x4ed490;
    st.Patch(kPollSound, {0xC3});
    std::mt19937 rng(7620);
    Diff df;
    int cases = 0, ended = 0;
    static const int kIds[] = {kMsgWidget, kMsgWidget, kMsgWidget, kMsgKeyDown, kMsgLeftDown, kMsgMouseMove, kMsgNone};
    for (int i = 0; i < 2000 && df.bad < 10; ++i) {
        Message m;
        m.id = kIds[rng() % (sizeof kIds / sizeof kIds[0])];
        m.codeX = rng() % 3 ? kEvDeselect : Between(rng, 0, 15);
        m.codeY = rng() % 4 ? Between(rng, 0x77fe, 0x7804) : Between(rng, -5, 0x10000);
        df.where = "case " + std::to_string(i);
        const int sentinel = 0x5a5a;
        std::memcpy(st.refWm + g::kDialogReturn, &sentinel, 4);
        a.wm->dialogReturn = sentinel;
        RefMessage r = uistand::ToRef(m, 0);
        const int rr = ref::CallFast<int>(kWaitHandler, static_cast<void*>(&r));
        const int mr = app::NormalDialogHandlerProbe::Wait(m);
        df.Eq(rr, mr, "result");
        df.Eq(r.id, m.id, "msg id");
        df.Eq(r.codeX, m.codeX, "msg codeX");
        df.Eq(r.codeY, m.codeY, "msg codeY");
        int32_t refReturn;
        std::memcpy(&refReturn, st.refWm + g::kDialogReturn, 4);
        df.Eq(refReturn, a.wm->dialogReturn, "dialog return");
        ++cases;
        ended += refReturn != sentinel;
    }
    std::printf("  %d messages (%d ended the wait box)\n", cases, ended);
    CHECK_EQ(df.bad, 0);
}
