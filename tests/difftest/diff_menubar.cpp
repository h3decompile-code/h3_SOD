// Diff tests of the Windows menu bar (h3/ui/menubar.h) and of the menu commands that need no map
// (h3/adv/menu_cheat.h), GOG only: the image's function and ours over the same globals, with the image's USER32 menu
// calls (its import table) and its other callees (patched to jump to recorders) traced on both sides.
//   Diff_MenuBar_Change - kbChangeMenu GOG 0x4f8180: the new / current menu, windowed and full screen;
//   Diff_MenuBar_Enable - setNoDialogMenus GOG 0x4f81e0 and setMenus GOG 0x4f8220 over random menu trees (popups,
//     separators, the table's commands, other ids), both columns of the table (g_inSetupDialog);
//   Diff_MenuBar_CleanUp - cleanUpMenus GOG 0x4f4b50 with each handle set or not;
//   Diff_MenuBar_AppCommand - appCommand GOG 0x4f8060 (About, Help, Full Screen windowed and full screen, a failed
//     switch's message, other commands to handleAppSpecificMenuCommands) and appAbout GOG 0x4f8140;
//   Diff_MenuBar_Commands - handleAppSpecificMenuCommands GOG 0x4f4350's arms that need no map, over a fake game: Exit,
//     force victory / defeat, view all, movement, resources (with and without the adventure window), the combat
//     manager's three toggles (drawFrame), the empty arm, ids no arm takes, the campaign's cheater mark.
#include <cstdio>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/adv/menu_cheat.h"
#include "h3/game/hero_state.h"
#include "h3/res/exe_image.h"
#include "h3/ui/menubar.h"
#include "test.h"

#include <windows.h>

namespace {

namespace g {  // GOG addresses
constexpr uint32_t kHandleApp = 0x4f4350, kCleanUp = 0x4f4b50, kAppCommand = 0x4f8060, kAppAbout = 0x4f8140;
constexpr uint32_t kChangeMenu = 0x4f8180, kNoDialogMenus = 0x4f81e0, kSetMenus = 0x4f8220;
constexpr uint32_t kShowSystemCursor = 0x50da20, kSetFullScreen = 0x6019a0, kNormalDialog = 0x4f6570;
constexpr uint32_t kPollSound = 0x4ed490, kCheckEndGame = 0x4f2ce0, kDrawFrame = 0x494440;
constexpr uint32_t kResourceUpdate = 0x403f00, kUpdBottomView = 0x415de0;
// The globals.
constexpr uint32_t kDfltMenu = 0x6989e4, kGameMenu = 0x6989e8, kCurrMenu = 0x6995bc, kActiveMenu = 0x699604;
constexpr uint32_t kSuppressed = 0x699618, kInSetupDialog = 0x6989d0, kFullScreen = 0x6987b8;
constexpr uint32_t kHwndApp = 0x699600, kInstance = 0x6995b4, kMouseManager = 0x699260;
constexpr uint32_t kGame = 0x6994e8, kCurrentPlayer = 0x69ccb0, kAdvManager = 0x699268, kCombatManager = 0x6993d0;
constexpr uint32_t kInCampaign = 0x69774c;
}  // namespace g

constexpr uint32_t kHwnd = 0x5a5a0010, kHinstance = 0x00400000;

// The fake menus: handle -> items (an id, or a popup's handle with the id -1).
struct Item {
    uint32_t id;
    uint32_t popup;
};
std::map<uint32_t, std::vector<Item>> g_menus;
std::vector<std::string> g_trace;
void Trace(const std::string& s) { g_trace.push_back(s); }
std::string Hex(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "%x", v);
    return b;
}

// The image's USER32 calls.
BOOL WINAPI ImgSetMenu(HWND h, HMENU m) {
    Trace("SetMenu " + Hex(uint32_t(uintptr_t(h))) + " " + Hex(uint32_t(uintptr_t(m))));
    return TRUE;
}
BOOL WINAPI ImgDrawMenuBar(HWND h) {
    Trace("DrawMenuBar " + Hex(uint32_t(uintptr_t(h))));
    return TRUE;
}
BOOL WINAPI ImgDestroyMenu(HMENU m) {
    Trace("DestroyMenu " + Hex(uint32_t(uintptr_t(m))));
    return TRUE;
}
int WINAPI ImgGetMenuItemCount(HMENU m) {
    auto it = g_menus.find(uint32_t(uintptr_t(m)));
    return it == g_menus.end() ? -1 : int(it->second.size());
}
UINT WINAPI ImgGetMenuItemID(HMENU m, int pos) {
    auto it = g_menus.find(uint32_t(uintptr_t(m)));
    if (it == g_menus.end() || pos < 0 || size_t(pos) >= it->second.size()) return 0xffffffffu;
    return it->second[size_t(pos)].id;
}
HMENU WINAPI ImgGetSubMenu(HMENU m, int pos) {
    auto it = g_menus.find(uint32_t(uintptr_t(m)));
    if (it == g_menus.end() || pos < 0 || size_t(pos) >= it->second.size()) return nullptr;
    return reinterpret_cast<HMENU>(uintptr_t(it->second[size_t(pos)].popup));
}
BOOL WINAPI ImgEnableMenuItem(HMENU m, UINT id, UINT flags) {
    Trace("EnableMenuItem " + Hex(uint32_t(uintptr_t(m))) + " " + Hex(id) + " " + Hex(flags));
    return TRUE;
}
DWORD WINAPI ImgCheckMenuItem(HMENU m, UINT id, UINT flags) {
    Trace("CheckMenuItem " + Hex(uint32_t(uintptr_t(m))) + " " + Hex(id) + " " + Hex(flags));
    return 0;
}
BOOL WINAPI ImgPostMessageA(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    Trace("PostMessage " + Hex(uint32_t(uintptr_t(h))) + " " + Hex(msg) + " " + Hex(uint32_t(wp)) + " " +
          Hex(uint32_t(lp)));
    return TRUE;
}
INT_PTR WINAPI ImgDialogBoxParamA(HINSTANCE inst, LPCSTR tmpl, HWND parent, DLGPROC proc, LPARAM param) {
    Trace("DialogBox " + Hex(uint32_t(uintptr_t(inst))) + " " + Hex(uint32_t(uintptr_t(tmpl))) + " " +
          Hex(uint32_t(uintptr_t(parent))) + " " + Hex(uint32_t(uintptr_t(proc))) + " " + Hex(uint32_t(param)));
    return 1;
}
BOOL WINAPI ImgEndDialog(HWND h, INT_PTR r) {
    Trace("EndDialog " + Hex(uint32_t(uintptr_t(h))) + " " + Hex(uint32_t(r)));
    return TRUE;
}
BOOL WINAPI ImgWinHelpA(HWND h, LPCSTR file, UINT cmd, ULONG_PTR data) {
    Trace("WinHelp " + Hex(uint32_t(uintptr_t(h))) + " " + std::string(file ? file : "(null)") + " " + Hex(cmd) + " " +
          Hex(uint32_t(data)));
    return TRUE;
}
HWND WINAPI ImgGetDesktopWindow() { return reinterpret_cast<HWND>(uintptr_t(0xdec0)); }
BOOL WINAPI ImgSetForegroundWindow(HWND h) {
    Trace("SetForegroundWindow " + Hex(uint32_t(uintptr_t(h))));
    return TRUE;
}

// The image's other callees.
uint8_t g_fullScreenResult = 1;
int g_appSpecificResult = 0;
void __fastcall ImgShowSystemCursor(void* self, void*, int on) {
    Trace("showSystemCursor " + Hex(uint32_t(uintptr_t(self))) + " " + Hex(uint32_t(on)));
}
uint8_t __fastcall ImgSetFullScreen(int newStatus) {
    Trace("setFullScreenStatus " + Hex(uint32_t(newStatus)));
    return g_fullScreenResult;
}
void __fastcall ImgNormalDialog(const char* text, int type, int a, int b, int c, int d, int e, int f, int gg, int h,
                                int i, int j) {
    Trace(std::string("normalDialog ") + (text ? text : "(null)") + " " + Hex(uint32_t(type)) + " " + Hex(uint32_t(a)) +
          " " + Hex(uint32_t(b)) + " " + Hex(uint32_t(c)) + " " + Hex(uint32_t(d)) + " " + Hex(uint32_t(e)) + " " +
          Hex(uint32_t(f)) + " " + Hex(uint32_t(gg)) + " " + Hex(uint32_t(h)) + " " + Hex(uint32_t(i)) + " " +
          Hex(uint32_t(j)));
}
int __fastcall ImgHandleApp(int id) {
    Trace("handleAppSpecificMenuCommands " + Hex(uint32_t(id)));
    return g_appSpecificResult;
}
void __cdecl ImgPollSound() { Trace("pollSound"); }
void __fastcall ImgCheckEndGame(int forceWin) { Trace("checkEndGame " + Hex(uint32_t(forceWin))); }
void __fastcall ImgDrawFrame(void* self, void*, int a, int b, int c, int d, int e, int f) {
    Trace("drawFrame " + Hex(uint32_t(uintptr_t(self))) + " " + Hex(uint32_t(a)) + Hex(uint32_t(b)) +
          Hex(uint32_t(c)) + Hex(uint32_t(d)) + Hex(uint32_t(e)) + Hex(uint32_t(f)));
}
void __fastcall ImgBottomView(void* self, void*, int a, int b, int c) {
    Trace("updBottomView " + Hex(uint32_t(uintptr_t(self))) + " " + Hex(uint32_t(a)) + Hex(uint32_t(b)) + Hex(uint32_t(c)));
}
void __fastcall ImgResourceUpdate(void* self, void*, int a, int b) {
    Trace("updateResourceDisplay " + Hex(uint32_t(uintptr_t(self))) + " " + Hex(uint32_t(a)) + Hex(uint32_t(b)));
}

// A jump at the image function's entry to a recorder (undone by the session's Disarm).
void Redirect(uistand::Stand& st, uint32_t at, const void* to) {
    const int32_t rel = int32_t(uintptr_t(to)) - int32_t(at + 5);
    std::vector<uint8_t> b(5);
    b[0] = 0xe9;
    std::memcpy(b.data() + 1, &rel, 4);
    st.Patch(at, b);
}

uint32_t& G(uint32_t at) { return *reinterpret_cast<uint32_t*>(uintptr_t(at)); }

// Our MenuApi: the same trace.
class MyMenus : public h3::ui::MenuApi {
public:
    void SetMenu(uint32_t menu) override { Trace("SetMenu " + Hex(kHwnd) + " " + Hex(menu)); }
    void DrawMenuBar() override { Trace("DrawMenuBar " + Hex(kHwnd)); }
    void DestroyMenu(uint32_t menu) override { Trace("DestroyMenu " + Hex(menu)); }
    int GetMenuItemCount(uint32_t menu) override {
        return ImgGetMenuItemCount(reinterpret_cast<HMENU>(uintptr_t(menu)));
    }
    uint32_t GetMenuItemID(uint32_t menu, int pos) override {
        return ImgGetMenuItemID(reinterpret_cast<HMENU>(uintptr_t(menu)), pos);
    }
    uint32_t GetSubMenu(uint32_t menu, int pos) override {
        return uint32_t(uintptr_t(ImgGetSubMenu(reinterpret_cast<HMENU>(uintptr_t(menu)), pos)));
    }
    void EnableMenuItem(uint32_t menu, uint32_t id, uint32_t flags) override {
        Trace("EnableMenuItem " + Hex(menu) + " " + Hex(id) + " " + Hex(flags));
    }
    void CheckMenuItem(uint32_t menu, uint32_t id, uint32_t flags) override {
        Trace("CheckMenuItem " + Hex(menu) + " " + Hex(id) + " " + Hex(flags));
    }
};

// The session with the image's menu imports hooked (and its globals saved for the session).
struct MenuSession {
    uistand::Session session;
    uistand::Stand& st;
    bool ok = false;
    MenuSession() : st(session.st) {
        if (!st.Ok()) return;
        struct Imp {
            const char* name;
            const void* fn;
        };
        const Imp imps[] = {
            {"SetMenu", reinterpret_cast<const void*>(&ImgSetMenu)},
            {"DrawMenuBar", reinterpret_cast<const void*>(&ImgDrawMenuBar)},
            {"DestroyMenu", reinterpret_cast<const void*>(&ImgDestroyMenu)},
            {"GetMenuItemCount", reinterpret_cast<const void*>(&ImgGetMenuItemCount)},
            {"GetMenuItemID", reinterpret_cast<const void*>(&ImgGetMenuItemID)},
            {"GetSubMenu", reinterpret_cast<const void*>(&ImgGetSubMenu)},
            {"EnableMenuItem", reinterpret_cast<const void*>(&ImgEnableMenuItem)},
            {"CheckMenuItem", reinterpret_cast<const void*>(&ImgCheckMenuItem)},
            {"PostMessageA", reinterpret_cast<const void*>(&ImgPostMessageA)},
            {"DialogBoxParamA", reinterpret_cast<const void*>(&ImgDialogBoxParamA)},
            {"EndDialog", reinterpret_cast<const void*>(&ImgEndDialog)},
            {"WinHelpA", reinterpret_cast<const void*>(&ImgWinHelpA)},
            {"GetDesktopWindow", reinterpret_cast<const void*>(&ImgGetDesktopWindow)},
            {"SetForegroundWindow", reinterpret_cast<const void*>(&ImgSetForegroundWindow)},
        };
        ok = true;
        for (const Imp& i : imps) {
            originals_.push_back({i.name, reinterpret_cast<const void*>(GetProcAddress(GetModuleHandleA("user32.dll"), i.name))});
            if (!ref::HookImport("USER32.dll", i.name, i.fn)) {
                std::printf("  no import USER32.dll!%s\n", i.name);
                ok = false;
            }
        }
        for (uint32_t at : {g::kDfltMenu, g::kGameMenu, g::kCurrMenu, g::kActiveMenu, g::kSuppressed, g::kInSetupDialog,
                            g::kFullScreen, g::kHwndApp, g::kInstance, g::kMouseManager, g::kGame, g::kCurrentPlayer,
                            g::kAdvManager, g::kCombatManager, g::kInCampaign})
            st.SetGlobal(at, G(at));
        G(g::kHwndApp) = kHwnd;
        G(g::kInstance) = kHinstance;
        // The stand traps setNoDialogMenus (a `ret`): its own code back for the session.
        h3::res::ExeImage exe;
        const uint8_t* code = exe.Open(ref::ExePath()) ? exe.At(g::kNoDialogMenus, 0x31) : nullptr;
        if (code)
            st.Patch(g::kNoDialogMenus, std::vector<uint8_t>(code, code + 0x31));
        else
            ok = false;
    }
    ~MenuSession() {
        for (const auto& o : originals_) ref::HookImport("USER32.dll", o.first, o.second);
    }
    std::vector<std::pair<const char*, const void*>> originals_;
};

// The menus' globals of both sides.
void SetState(const h3::ui::MenuBarState& s) {
    G(g::kDfltMenu) = s.defaultMenu;
    G(g::kGameMenu) = s.gameMenu;
    G(g::kCurrMenu) = s.currMenu;
    G(g::kActiveMenu) = s.activeMenu;
    G(g::kSuppressed) = uint32_t(s.menusSuppressed);
    G(g::kInSetupDialog) = uint32_t(s.inSetupDialog);
    G(g::kFullScreen) = uint32_t(s.fullScreen);
}
std::string StateDiff(const h3::ui::MenuBarState& s) {
    std::string d;
    if (G(g::kDfltMenu) != s.defaultMenu) d += "g_dfltMenu ";
    if (G(g::kGameMenu) != s.gameMenu) d += "g_gameMenu ";
    if (G(g::kCurrMenu) != s.currMenu) d += "g_currMenu ";
    if (G(g::kActiveMenu) != s.activeMenu) d += "g_activeMenu ";
    if (G(g::kSuppressed) != uint32_t(s.menusSuppressed)) d += "g_menusSuppressed ";
    return d;
}

struct Checker {
    int bad = 0, cases = 0;
    void Compare(const std::string& where, const std::vector<std::string>& img, const std::vector<std::string>& mine,
                 const std::string& extra = "") {
        ++cases;
        if (img == mine && extra.empty()) return;
        if (++bad > 10) return;
        std::printf("  %s: %s\n    image:", where.c_str(), extra.c_str());
        for (const std::string& t : img) std::printf(" [%s]", t.c_str());
        std::printf("\n    ours: ");
        for (const std::string& t : mine) std::printf(" [%s]", t.c_str());
        std::printf("\n");
    }
};

// A random menu tree under handle `root` (handles from `next`).
void MakeTree(std::mt19937& r, uint32_t root, uint32_t& next, int depth) {
    std::vector<Item>& items = g_menus[root];
    items.clear();
    const int n = int(r() % 7);
    static const uint32_t kIds[] = {0, 0x9c49, 0x9c74, 0x9c75, 0x9ccc, 0x9c7b, 0xb798, 0xafc8, 0x1234, 0xffff};
    for (int i = 0; i < n; ++i) {
        if (depth < 3 && r() % 4 == 0) {
            const uint32_t sub = next++;
            items.push_back({0xffffffffu, sub});
            MakeTree(r, sub, next, depth + 1);
        } else {
            items.push_back({kIds[r() % (sizeof kIds / sizeof kIds[0])], 0});
        }
    }
}

}  // namespace

TEST(Diff_MenuBar_Change) {
    MenuSession ms;
    if (!ms.st.Ok()) SKIP("GOG with game data only");
    CHECK(ms.ok);
    if (!ms.ok) return;
    Checker ck;
    MyMenus my;
    for (uint32_t menu : {0u, 0x6eu, 0x71u})
        for (uint32_t curr : {0u, 0x6eu, 0x6fu})
            for (int32_t full : {0, 1, 2})
                for (uint32_t active : {0u, 0x70u}) {
                    h3::ui::MenuBarState s;
                    s.currMenu = curr;
                    s.activeMenu = active;
                    s.fullScreen = full;
                    s.defaultMenu = 0x6e;
                    s.gameMenu = 0x70;
                    SetState(s);
                    g_trace.clear();
                    ref::CallFast<void>(g::kChangeMenu, menu);
                    const std::vector<std::string> img = g_trace;
                    g_trace.clear();
                    h3::ui::KbChangeMenu(menu, s, my);
                    ck.Compare("kbChangeMenu " + Hex(menu) + " curr " + Hex(curr) + " full " + Hex(uint32_t(full)), img,
                               g_trace, StateDiff(s));
                }
    std::printf("  %d cases\n", ck.cases);
    CHECK_EQ(ck.bad, 0);
}

TEST(Diff_MenuBar_Enable) {
    MenuSession ms;
    if (!ms.st.Ok()) SKIP("GOG with game data only");
    CHECK(ms.ok);
    if (!ms.ok) return;
    Checker ck;
    MyMenus my;
    std::mt19937 r(4242);
    int items = 0;
    for (int it = 0; it < test::Cases(600); ++it) {
        g_menus.clear();
        uint32_t next = 0x1001;
        const uint32_t root = next++;
        MakeTree(r, root, next, 0);
        for (const auto& m : g_menus) items += int(m.second.size());
        h3::ui::MenuBarState s;
        s.activeMenu = r() % 5 == 0 ? 0 : root;
        s.menusSuppressed = int32_t(r() % 3 == 0 ? 2 : r() % 2);
        s.inSetupDialog = int32_t(r() % 2);
        SetState(s);
        const int32_t arg = int32_t(r() % 4 == 0 ? 3 : r() % 2);
        g_trace.clear();
        const bool direct = r() % 3 == 0;
        if (direct)
            ref::CallFast<void>(g::kSetMenus, root, arg);
        else
            ref::CallFast<void>(g::kNoDialogMenus, arg);
        const std::vector<std::string> img = g_trace;
        g_trace.clear();
        if (direct)
            h3::ui::SetMenus(root, arg, s, my);
        else
            h3::ui::SetNoDialogMenus(arg, s, my);
        ck.Compare(std::string(direct ? "setMenus" : "setNoDialogMenus") + " it " + std::to_string(it) + " arg " +
                       std::to_string(arg),
                   img, g_trace, StateDiff(s));
    }
    std::printf("  %d cases, %d items\n", ck.cases, items);
    CHECK_EQ(ck.bad, 0);
}

TEST(Diff_MenuBar_CleanUp) {
    MenuSession ms;
    if (!ms.st.Ok()) SKIP("GOG with game data only");
    CHECK(ms.ok);
    if (!ms.ok) return;
    Checker ck;
    MyMenus my;
    for (uint32_t active : {0u, 0x6eu})
        for (uint32_t dflt : {0u, 0x6fu})
            for (uint32_t game : {0u, 0x71u}) {
                h3::ui::MenuBarState s;
                s.activeMenu = active;
                s.defaultMenu = dflt;
                s.gameMenu = game;
                s.currMenu = 0x6e;
                SetState(s);
                g_trace.clear();
                ref::CallCdecl<void>(g::kCleanUp);
                const std::vector<std::string> img = g_trace;
                g_trace.clear();
                h3::ui::CleanUpMenus(s, my);
                ck.Compare("cleanUpMenus " + Hex(active) + " " + Hex(dflt) + " " + Hex(game), img, g_trace, StateDiff(s));
            }
    CHECK_EQ(ck.bad, 0);
}

TEST(Diff_MenuBar_AppCommand) {
    MenuSession ms;
    if (!ms.st.Ok()) SKIP("GOG with game data only");
    CHECK(ms.ok);
    if (!ms.ok) return;
    uistand::Stand& st = ms.st;
    Redirect(st, g::kShowSystemCursor, reinterpret_cast<const void*>(&ImgShowSystemCursor));
    Redirect(st, g::kSetFullScreen, reinterpret_cast<const void*>(&ImgSetFullScreen));
    Redirect(st, g::kNormalDialog, reinterpret_cast<const void*>(&ImgNormalDialog));
    Redirect(st, g::kHandleApp, reinterpret_cast<const void*>(&ImgHandleApp));
    Redirect(st, g::kPollSound, reinterpret_cast<const void*>(&ImgPollSound));
    const uint32_t mouse = 0x6d6f7573;
    G(g::kMouseManager) = mouse;
    Checker ck;
    static const uint32_t kParams[] = {0x9c49, 0x9c74, 0x9c75, 0x00019c75, 0xffff9c74, 0x9ccc, 0x9c48, 0x9c76, 0,
                                       0xffff, 0x12340000, 0xb798};
    for (uint32_t wp : kParams)
        for (int32_t full : {0, 1})
            for (uint8_t switched : {uint8_t(0), uint8_t(1)})
                for (int specific : {0, 1, 7}) {
                    G(g::kFullScreen) = uint32_t(full);
                    g_fullScreenResult = switched;
                    g_appSpecificResult = specific;
                    g_trace.clear();
                    const long imgR = ref::CallFast<long>(g::kAppCommand, kHwnd, uint32_t(WM_COMMAND), wp, uint32_t(0));
                    const std::vector<std::string> img = g_trace;
                    g_trace.clear();
                    h3::ui::AppCommandHooks h;
                    h.showSystemCursor = [mouse](bool on) { ImgShowSystemCursor(reinterpret_cast<void*>(uintptr_t(mouse)), nullptr, on ? 1 : 0); };
                    h.aboutBox = [] {
                        ImgDialogBoxParamA(reinterpret_cast<HINSTANCE>(uintptr_t(kHinstance)), MAKEINTRESOURCEA(0x67),
                                           reinterpret_cast<HWND>(uintptr_t(kHwnd)),
                                           reinterpret_cast<DLGPROC>(uintptr_t(g::kAppAbout)), 0);
                    };
                    h.foregroundDesktop = [] { ImgSetForegroundWindow(ImgGetDesktopWindow()); };
                    h.winHelp = [](const char* file, uint32_t cmd, uint32_t data) {
                        ImgWinHelpA(reinterpret_cast<HWND>(uintptr_t(kHwnd)), file, cmd, data);
                    };
                    h.setFullScreenStatus = [](int32_t s) { return ImgSetFullScreen(s) != 0; };
                    h.normalDialog = [](const char* text) { ImgNormalDialog(text, 1, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0); };
                    h.appSpecific = [](uint32_t c) -> long { return ImgHandleApp(int(c)); };
                    const long myR = h3::ui::AppCommand(wp, full, h);
                    ck.Compare("appCommand " + Hex(wp) + " full " + Hex(uint32_t(full)) + " switched " +
                                   Hex(switched) + " specific " + Hex(uint32_t(specific)),
                               img, g_trace, imgR != myR ? "result " + Hex(uint32_t(imgR)) + "/" + Hex(uint32_t(myR)) : "");
                }
    // appAbout (stdcall: dialog, message, wParam, lParam).
    static const uint32_t kMessages[] = {0x110, 0x111, 0x10f, 0x112, 0x0f, 0x200, 0};
    static const uint32_t kWps[] = {1, 2, 0x10001, 0x20001, 0, 0xffff};
    for (uint32_t msg : kMessages)
        for (uint32_t wp : kWps) {
            const uint32_t dlg = 0xd1a1;
            g_trace.clear();
            const int imgR = reinterpret_cast<int(__stdcall*)(uint32_t, uint32_t, uint32_t, uint32_t)>(
                uintptr_t(g::kAppAbout))(dlg, msg, wp, 0x77);
            const std::vector<std::string> img = g_trace;
            g_trace.clear();
            const int myR = h3::ui::AppAbout(
                msg, wp, [dlg] { ImgEndDialog(reinterpret_cast<HWND>(uintptr_t(dlg)), 1); }, [] { ImgPollSound(); });
            ck.Compare("appAbout " + Hex(msg) + " " + Hex(wp), img, g_trace,
                       imgR != myR ? "result " + Hex(uint32_t(imgR)) + "/" + Hex(uint32_t(myR)) : "");
        }
    std::printf("  %d cases\n", ck.cases);
    CHECK_EQ(ck.bad, 0);
}

TEST(Diff_MenuBar_Commands) {
    MenuSession ms;
    if (!ms.st.Ok()) SKIP("GOG with game data only");
    CHECK(ms.ok);
    if (!ms.ok) return;
    uistand::Stand& st = ms.st;
    Redirect(st, g::kCheckEndGame, reinterpret_cast<const void*>(&ImgCheckEndGame));
    Redirect(st, g::kDrawFrame, reinterpret_cast<const void*>(&ImgDrawFrame));
    Redirect(st, g::kResourceUpdate, reinterpret_cast<const void*>(&ImgResourceUpdate));
    Redirect(st, g::kUpdBottomView, reinterpret_cast<const void*>(&ImgBottomView));
    // The fake image game (the players, the heroes 0 and 1, the cheater marks), adventure and combat managers.
    std::vector<uint8_t> game(0x21620 + 2 * 0x492 + 0x100, 0);
    std::vector<uint8_t> adv(0x400, 0), cm(0x14000, 0);
    uint8_t* gm = game.data();
    G(g::kGame) = uint32_t(uintptr_t(gm));
    G(g::kAdvManager) = uint32_t(uintptr_t(adv.data()));
    G(g::kCombatManager) = uint32_t(uintptr_t(cm.data()));
    const uint32_t advWindow = 0xad0e;
    Checker ck;
    MyMenus my;
    std::mt19937 r(777);
    static const int32_t kIds[] = {0x9ccc, 0x9c7b, 0x9c7c, 0x9c7e, 0x9cce, 0x9cd0, 0xb798, 0xb79b, 0xb79c, 0xb79e,
                                   0x9c7d, 0x9ccf, 0x9c7a, 0x9cd1, 0x1234, 0, -1, 0xb79f, 0xb797, 0xa027, 0xa480,
                                   0xa40f, 0xb058, 0xafc7, 0xb3af, 0xb415, 0xffff, 0xa028, 0xa029, 0xa0b8, 0xa09c,
                                   0xa050};
    int arms = 0;
    for (int it = 0; it < test::Cases(400); ++it) {
        const int32_t id = kIds[r() % (sizeof kIds / sizeof kIds[0])];
        const bool inCampaign = r() % 3 == 0;
        const int32_t cur = r() % 6 == 0 ? -1 : int32_t(r() % 8);
        const int32_t heroId = r() % 3 == 0 ? -1 : int32_t(r() % 2);
        const bool hasWindow = r() % 2 == 0;
        // The image's state.
        std::fill(game.begin(), game.end(), uint8_t(0));
        std::fill(adv.begin(), adv.end(), uint8_t(0));
        std::fill(cm.begin(), cm.end(), uint8_t(0));
        G(g::kInCampaign) = inCampaign ? 1 : 0;
        uint8_t* player = cur >= 0 ? gm + 0x20ad0 + size_t(cur) * 0x168 : nullptr;
        G(g::kCurrentPlayer) = uint32_t(uintptr_t(player));
        h3::map::NewMapGame my_g;
        my_g.heroes.resize(2);
        int32_t resources[7];
        for (int k = 0; k < 7; ++k) resources[k] = int32_t(r() % 3 == 0 ? 0x7fffff00 + r() % 0x200 : r() % 5000);
        if (player) {
            std::memcpy(player + 4, &heroId, 4);
            std::memcpy(player + 0x9c, resources, 28);
            my_g.players[size_t(cur)].currentHero = heroId;
            for (int k = 0; k < 7; ++k) my_g.players[size_t(cur)].resources[size_t(k)] = resources[k];
        }
        for (int h = 0; h < 2; ++h) {
            h3::game::HeroState& hs = my_g.heroes[size_t(h)];
            hs.movement = int32_t(r() % 3000);
            for (int k = 0; k < 7; ++k) {  // the army: empty slots, the menu's type, others (giveArmy's three arms)
                hs.armyTypes[k] = r() % 3 == 0 ? -1 : r() % 4 == 0 ? int32_t(0x28 + r() % 3) : int32_t(r() % 145);
                hs.armyCounts[k] = hs.armyTypes[k] < 0 ? 0 : int32_t(1 + r() % 50);
            }
            h3::game::HeroToBytes(hs, gm + 0x21620 + h * 0x492);
        }
        const uint32_t advAddr = uint32_t(uintptr_t(adv.data()));
        uint8_t viewAll = uint8_t(r() % 2);
        adv[0x3d] = viewAll;
        if (hasWindow) std::memcpy(adv.data() + 0x44, &advWindow, 4);
        uint8_t flags[3] = {uint8_t(r() % 2), uint8_t(r() % 2), uint8_t(r() % 2)};
        std::memcpy(cm.data() + 0x13d74, flags, 3);
        int32_t background = int32_t(1 + r() % 5);
        std::memcpy(cm.data() + 0x53b8, &background, 4);
        G(g::kActiveMenu) = 0x6e;
        // Ours first (a refusal where the image reads through a null g_currentPlayer: the image is not run).
        g_trace.clear();
        h3::adv::MenuCheatWorld w;
        w.game = &my_g;
        w.currentPlayer = cur;
        uint8_t cheater = 0, campaignCheater = 0;
        w.cheater = &cheater;
        w.campaignCheater = inCampaign ? &campaignCheater : nullptr;
        w.viewAll = &viewAll;
        w.combatDebugFlags = flags;
        w.combatBackgroundDrawn = &background;
        w.postClose = [] { ImgPostMessageA(reinterpret_cast<HWND>(uintptr_t(kHwnd)), WM_CLOSE, 0, 0); };
        w.checkMenuItem = [&my](uint32_t item, uint32_t f) { my.CheckMenuItem(0x6e, item, f); };
        w.checkEndGame = [](int32_t forceWin) {
            ImgCheckEndGame(forceWin);
            return 0;
        };
        const uint32_t cmAddr = uint32_t(uintptr_t(cm.data()));
        w.drawFrame = [cmAddr] { ImgDrawFrame(reinterpret_cast<void*>(uintptr_t(cmAddr)), nullptr, 1, 0, 0, 0, 1, 0); };
        w.updateBottomView = [advAddr] { ImgBottomView(reinterpret_cast<void*>(uintptr_t(advAddr)), nullptr, 1, 1, 1); };
        if (hasWindow)
            w.updateResourceDisplay = [advWindow] {
                ImgResourceUpdate(reinterpret_cast<void*>(uintptr_t(advWindow)), nullptr, 1, 1);
            };
        int32_t myR = -1;
        const char* why = nullptr;
        const int v = h3::adv::HandleAppSpecificMenuCommands(id, w, &myR, &why);
        const std::vector<std::string> mine = g_trace;
        int imgR = -1;
        std::vector<std::string> img;
        if (v == 0 || cur >= 0) {
            g_trace.clear();
            imgR = ref::CallFast<int>(g::kHandleApp, id);
            img = g_trace;
        }
        g_trace = mine;
        std::string d;
        if (v != 0) {
            // Ours refuses only where the image reads through a null g_currentPlayer (it would fault).
            if (cur >= 0) d += std::string("refused: ") + (why ? why : "?") + " ";
        } else {
            ++arms;
            if (imgR != myR) d += "result " + Hex(uint32_t(imgR)) + "/" + Hex(uint32_t(myR)) + " ";
            if ((gm[0x1f69c] != 0) != (cheater != 0)) d += "cheater ";
            if ((gm[0x1f458] != 0) != (campaignCheater != 0)) d += "campaign cheater ";
            if (adv[0x3d] != viewAll) d += "viewAll ";
            if (std::memcmp(cm.data() + 0x13d74, flags, 3) != 0) d += "combat flags ";
            int32_t bg = 0;
            std::memcpy(&bg, cm.data() + 0x53b8, 4);
            if (bg != background) d += "backgroundDrawn ";
            for (int h = 0; h < 2; ++h) {
                uint8_t mine[h3::game::kHeroStateSize] = {};
                h3::game::HeroToBytes(my_g.heroes[size_t(h)], mine);
                if (std::memcmp(mine, gm + 0x21620 + h * 0x492, sizeof mine) != 0) d += "hero " + std::to_string(h) + " ";
            }
            if (player)
                for (int k = 0; k < 7; ++k) {
                    int32_t res = 0;
                    std::memcpy(&res, player + 0x9c + 4 * k, 4);
                    if (res != my_g.players[size_t(cur)].resources[size_t(k)]) d += "resource " + std::to_string(k) + " ";
                }
        }
        if (v != 0) g_trace = img;  // (not compared: refused)
        ck.Compare("id " + Hex(uint32_t(id)) + " player " + std::to_string(cur) + " hero " + std::to_string(heroId), img,
                   g_trace, d);
    }
    std::printf("  %d cases, %d ran on both sides\n", ck.cases, arms);
    CHECK_EQ(ck.bad, 0);
}
