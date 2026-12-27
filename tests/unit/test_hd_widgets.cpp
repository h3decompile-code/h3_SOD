// Block B6 without HD: app::HdWindow's messages, the coloured text's tags and the menus' system options request.
// The comparison with HD's own handlers is on the stand (tests/difftest/hd_diff_widgets.cpp).
#include <memory>
#include <string>
#include <vector>

#include "app/hd_window.h"
#include "h3/mod/options.h"
#include "h3/res/text_color.h"
#include "h3/ui/input.h"
#include "h3/ui/menu/menu_system_options.h"
#include "h3/ui/normal_dialog.h"
#include "test.h"

namespace {
constexpr unsigned kKeyDownMsg = 0x100, kKeyUpMsg = 0x101, kDoubleClick = 0x203, kMiddleUp = 0x208, kMove = 3, kActivate = 6;
constexpr uintptr_t kControl = 0x11, kTab = 9;

struct SavedOptions {
    h3::mod::Options saved = h3::mod::Current();
    SavedOptions() { h3::mod::Current() = {}; }
    ~SavedOptions() { h3::mod::Current() = saved; }
    h3::mod::Options::Hd* operator->() { return &h3::mod::Current().hd; }
};
struct Host : h3::ui::UiHost {
    uint32_t Time() override { return 0; }
};
struct Fixture {
    SavedOptions options;
    Host host;
    h3::ui::InputManager input{host};
    std::string log;
    bool control = false;
    app::HdWindow window{{[this](int) { return control; },
                          [this](const app::ClipRect* r) {
                              log += r ? "clip " + std::to_string(r->left) + "," + std::to_string(r->right) + " " : "free ";
                          },
                          [] { return app::ClipRect{10, 20, 810, 620}; }}};
    Fixture() { input.Open(1); }
};
}  // namespace

TEST(HdWidgets_ClipCursor) {
    Fixture f;
    // off: nothing is taken and the pointer is left alone
    f.control = true;
    CHECK(!f.window.Before(kKeyDownMsg, kControl, &f.input) && !f.window.Before(kKeyDownMsg, kTab, &f.input));
    CHECK(!f.window.Before(kMove, 0, &f.input) && !f.window.Before(kActivate, 1, &f.input));
    CHECK(f.log.empty());
    // 1: while Ctrl is held
    f.options->clipCursor = true;
    f.window.Before(kKeyDownMsg, kControl, &f.input);
    f.window.Before(kKeyUpMsg, kControl, &f.input);
    CHECK(f.log == "clip 11,810 free ");
    // 2: Ctrl+Tab switches; a held Tab's repeats do not
    f.log.clear();
    f.options->clipCursorToggle = true;
    CHECK(f.window.Before(kKeyDownMsg, kTab, &f.input) && f.window.Before(kKeyDownMsg, kTab, &f.input));
    CHECK(f.window.Before(kKeyUpMsg, kTab, &f.input));
    f.window.Before(kActivate, 0, &f.input);
    f.window.Before(kActivate, 1, &f.input);
    f.window.Before(kKeyDownMsg, kTab, &f.input);
    CHECK(f.log == "clip 11,810 free clip 11,810 free ");
}

TEST(HdWidgets_DoubleClickSelect) {
    Fixture f;
    using Scope = app::HdWindow::DialogScope;
    {
        const Scope box(f.window, h3::ui::kMbChoose);
        CHECK(!f.window.Before(kDoubleClick, 1, &f.input));  // the option is off
    }
    f.options->msgBoxDblClick = true;
    CHECK(!f.window.Before(kDoubleClick, 1, &f.input));  // no box
    {
        const Scope plain(f.window, h3::ui::kMbOk);
        CHECK(!f.window.DoubleClickIsEnter());
        {
            const Scope choice(f.window, h3::ui::kMbChooseOptional);
            CHECK(f.window.Before(kDoubleClick, 1, &f.input));
        }
        CHECK(f.window.DoubleClickIsEnter());  // HD's flag goes with the outermost box
    }
    CHECK(!f.window.DoubleClickIsEnter());
    CHECK_EQ(int(f.input.tail), 2);
    CHECK_EQ(int(f.input.buffer[0].id), int(h3::ui::kMsgKeyDown));
    CHECK_EQ(int(f.input.buffer[1].id), int(h3::ui::kMsgKeyUp));
    CHECK_EQ(int(f.input.buffer[0].codeX), int(h3::ui::kKeyEnter));
}

TEST(HdWidgets_MenuRequest) {
    Fixture f;
    f.window.AfterMouseButton(kMiddleUp, 5, 6, &f.input);
    CHECK_EQ(int(f.input.tail), 0);
    f.options->mainMenuSysMenu = true;
    f.window.AfterMouseButton(kMiddleUp, 5, 6, &f.input);
    CHECK_EQ(int(f.input.tail), 1);
    CHECK(h3::ui::menu::IsSystemOptionsRequest(f.input.buffer[0]));
    h3::ui::Message key;
    key.id = h3::ui::kMsgKeyDown;
    key.codeX = 0x3f;  // F5
    CHECK(h3::ui::menu::IsSystemOptionsRequest(key));
    key.id = h3::ui::kMsgKeyUp;
    CHECK(!h3::ui::menu::IsSystemOptionsRequest(key));
}

TEST(HdWidgets_TextColours) {
    h3::res::TextColours colours;
    CHECK_EQ(h3::res::TextColourTo565(0xffffff), 0xffff);
    CHECK_EQ(h3::res::TextColourTo565(0xff0000), 0xf800);
    CHECK_EQ(uint32_t(h3::res::TextColourTo32(0x123456)), 0xff123456u);
    CHECK_EQ(h3::res::TextColourTo32(0xffffff), h3::res::TextColours::kNone);  // as in the pack: white keeps the palette's
    const std::string text = colours.Begin("a{~#FF0000}bc}d");
    CHECK(text == "abc}d");  // the closing brace stays: the font's own drawing leaves it out
    colours.StartLine(0);
    const int want[] = {h3::res::TextColours::kNone, 0xf800, 0xf800, h3::res::TextColours::kNone,
                        h3::res::TextColours::kNone};
    for (int colour : want) {
        CHECK_EQ(int(colours.Colour()), colour);
        colours.NextCharacter();
    }
    CHECK(std::string(colours.Begin("{plain}")) == "{plain}");
}
