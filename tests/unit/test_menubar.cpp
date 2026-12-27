// The Windows menu bar (h3/ui/menubar.h) on the exe's own menus: the four menu resources h3_game loads (LoadMenuA on
// the GOG exe as a data file, as app/app.cpp does), greyed and enabled again by setNoDialogMenus through real HMENUs,
// kbChangeMenu's and cleanUpMenus' calls, and appCommand's routing. The diff tests against the image are
// tests/difftest/diff_menubar.cpp; this checks the platform's side (the resources and the Windows menu calls).
#ifdef _WIN32
#include <cstdint>
#include <cstdlib>
#include <string>
#include <vector>

#include <windows.h>

#include "h3/mod/options.h"
#include "h3/ui/menubar.h"
#include "test.h"

using namespace h3::ui;

namespace {

std::string GogExe() {
    if (const char* e = std::getenv("H3_GOG_EXE"))
        if (*e) return e;
#ifdef H3_GOG_EXE
    return H3_GOG_EXE;
#else
    return {};
#endif
}

// The Windows calls on real menus; the window's calls only counted (no window).
class RealMenus : public MenuApi {
public:
    void SetMenu(uint32_t menu) override { setMenus.push_back(menu); }
    void DrawMenuBar() override { ++draws; }
    void DestroyMenu(uint32_t menu) override {
        destroyed.push_back(menu);
        ::DestroyMenu(H(menu));
    }
    int GetMenuItemCount(uint32_t menu) override { return ::GetMenuItemCount(H(menu)); }
    uint32_t GetMenuItemID(uint32_t menu, int pos) override { return uint32_t(::GetMenuItemID(H(menu), pos)); }
    uint32_t GetSubMenu(uint32_t menu, int pos) override { return uint32_t(uintptr_t(::GetSubMenu(H(menu), pos))); }
    void EnableMenuItem(uint32_t menu, uint32_t id, uint32_t flags) override { ::EnableMenuItem(H(menu), id, flags); }
    void CheckMenuItem(uint32_t menu, uint32_t id, uint32_t flags) override { ::CheckMenuItem(H(menu), id, flags); }
    static HMENU H(uint32_t m) { return reinterpret_cast<HMENU>(uintptr_t(m)); }
    std::vector<uint32_t> setMenus, destroyed;
    int draws = 0;
};

// Every command item of the menu and its popups: {id, greyed}.
void Commands(HMENU menu, std::vector<std::pair<uint32_t, bool>>& out) {
    const int n = ::GetMenuItemCount(menu);
    for (int i = 0; i < n; ++i) {
        const UINT id = ::GetMenuItemID(menu, i);
        if (id == 0xffffffffu) {
            Commands(::GetSubMenu(menu, i), out);
            continue;
        }
        const UINT state = ::GetMenuState(menu, UINT(i), MF_BYPOSITION);
        out.push_back({id, (state & MF_SEPARATOR) == 0 && (state & MF_GRAYED) != 0});
    }
}

bool Kept(uint32_t id) {
    for (const MenuEnableStatus& r : kMenuEnableStatus)
        if (r.command && r.command == id) return true;
    return false;
}

}  // namespace

TEST(MenuBar_ExeMenus) {
    const std::string exe = GogExe();
    HMODULE m = exe.empty() ? nullptr : LoadLibraryExA(exe.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
    if (!m) SKIP("no GOG exe");
    uint32_t menus[4] = {};
    for (int q = 0; q < 4; ++q) menus[q] = uint32_t(uintptr_t(LoadMenuA(m, MAKEINTRESOURCEA(0x6e + q))));
    CHECK(menus[0] && menus[1] && menus[2] && menus[3]);
    if (!menus[0]) {
        FreeLibrary(m);
        return;
    }
    // The plain menu holds exactly the commands appCommand and the table name (Quit, Full Screen, the manual, About).
    std::vector<std::pair<uint32_t, bool>> items;
    Commands(RealMenus::H(menus[0]), items);
    std::vector<uint32_t> ids;
    for (const auto& i : items)
        if (i.first) ids.push_back(i.first);
    CHECK((ids == std::vector<uint32_t>{0x9ccc, kMenuFullScreen, kMenuHelp, kMenuAbout}));
    RealMenus api;
    for (int q = 0; q < 4; ++q) {
        MenuBarState s;
        s.defaultMenu = menus[0];
        s.gameMenu = menus[2];
        KbChangeMenu(menus[q], s, api);
        CHECK_EQ(s.activeMenu, menus[q]);
        CHECK_EQ(s.currMenu, menus[q]);
        // A modal dialog greys every command but the table's, its end enables them all again.
        SetNoDialogMenus(0, s, api);
        CHECK_EQ(s.menusSuppressed, 1);
        items.clear();
        Commands(RealMenus::H(menus[q]), items);
        int greyed = 0, commands = 0;
        for (const auto& i : items) {
            if (!i.first) continue;
            ++commands;
            greyed += i.second;
            CHECK(i.second == !Kept(i.first));
        }
        CHECK(commands > 0);
        if (q & 1) CHECK(greyed > 100);  // the cheat menus: the artifacts, creatures, skills, spells
        SetNoDialogMenus(0, s, api);  // already greyed: nothing
        SetNoDialogMenus(1, s, api);
        CHECK_EQ(s.menusSuppressed, 0);
        items.clear();
        Commands(RealMenus::H(menus[q]), items);
        for (const auto& i : items) CHECK(!i.second);
    }
    // Full screen: the window loses its menu; kbChangeMenu(0) keeps the current one.
    MenuBarState s;
    s.defaultMenu = menus[1];
    s.gameMenu = menus[3];
    s.fullScreen = 1;
    api.setMenus.clear();
    KbChangeMenu(menus[3], s, api);
    s.fullScreen = 0;
    KbChangeMenu(0, s, api);
    CHECK((api.setMenus == std::vector<uint32_t>{0, menus[3]}));
    CHECK_EQ(s.activeMenu, menus[3]);
    // appExit's cleanUpMenus destroys the two menus of the game (the other two are freed with the module's data).
    CleanUpMenus(s, api);
    CHECK((api.destroyed == std::vector<uint32_t>{menus[1], menus[3]}));
    CHECK_EQ(s.activeMenu, 0u);
    DestroyMenu(RealMenus::H(menus[0]));
    DestroyMenu(RealMenus::H(menus[2]));
    FreeLibrary(m);
}

TEST(MenuBar_AppCommand) {
    std::vector<std::string> calls;
    AppCommandHooks h;
    h.showSystemCursor = [&](bool on) { calls.push_back(on ? "cursor on" : "cursor off"); };
    h.aboutBox = [&] { calls.push_back("about"); };
    h.foregroundDesktop = [&] { calls.push_back("desktop"); };
    h.winHelp = [&](const char* file, uint32_t cmd, uint32_t) { calls.push_back(std::string("help ") + file + " " + std::to_string(cmd)); };
    bool switched = false;
    h.setFullScreenStatus = [&](int32_t st) {
        calls.push_back("full " + std::to_string(st));
        return switched;
    };
    h.normalDialog = [&](const char* text) { calls.push_back(text); };
    h.appSpecific = [&](uint32_t c) -> long {
        calls.push_back("app " + std::to_string(c));
        return 1;
    };
    CHECK_EQ(AppCommand(0x10000 | kMenuAbout, 0, h), 0);
    CHECK((calls == std::vector<std::string>{"cursor on", "about", "cursor off"}));
    calls.clear();
    CHECK_EQ(AppCommand(kMenuHelp, 1, h), 0);
    CHECK((calls == std::vector<std::string>{"desktop", "help .\\HEROES3.HLP 11"}));
    calls.clear();
    const bool pack = h3::mod::Current().sodsp.loaded;
    h3::mod::Current().sodsp.loaded = true;  // SoD_SP: the help command does nothing
    CHECK_EQ(AppCommand(kMenuHelp, 1, h), 0);
    CHECK(calls.empty());
    h3::mod::Current().sodsp.loaded = pack;
    AppCommand(kMenuFullScreen, 0, h);
    CHECK_EQ(calls.size(), size_t(2));
    CHECK(calls.size() == 2 && calls[0] == "full 1" && calls[1] == kColorModeText);
    calls.clear();
    switched = true;
    AppCommand(kMenuFullScreen, 1, h);
    CHECK((calls == std::vector<std::string>{"full 0"}));
    calls.clear();
    CHECK_EQ(AppCommand(0x9ccc, 0, h), 1);
    CHECK((calls == std::vector<std::string>{"app 40140"}));
    int ended = 0, polled = 0;
    CHECK_EQ(AppAbout(0x110, 0, [&] { ++ended; }, [&] { ++polled; }), 1);
    CHECK_EQ(AppAbout(0x111, 1, [&] { ++ended; }, [&] { ++polled; }), 1);
    CHECK_EQ(AppAbout(0x111, 2, [&] { ++ended; }, [&] { ++polled; }), 1);
    CHECK_EQ(AppAbout(0x200, 1, [&] { ++ended; }, [&] { ++polled; }), 0);
    CHECK(ended == 1 && polled == 1);
}
#endif
