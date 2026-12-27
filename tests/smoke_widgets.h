// The smokes' way to a button of the front window: by its id, wherever it stands (the control API's look.window).
#pragma once
#include <optional>
#include <string>
#include <utility>

#include "app/control/json.h"

namespace test {

// SystemOptionsWindow's ids (its header does not go with windows.h; diff_options_windows.cpp holds them equal).
struct SystemOptionsId {
    enum : int { kLoadGame = 102, kQuit = 105, kMainMenu = 108, kReturn = 0x7802, kMods = 250, kGraphics = 251 };
};

// The middle of the widget on the 800x600 canvas; none: the answer has no such widget.
inline std::optional<std::pair<int, int>> WidgetMiddle(const app::control::Json& window, int id) {
    const app::control::Json* widgets = window.Find("widgets");
    if (!widgets) return std::nullopt;
    for (const app::control::Json& w : widgets->Elements()) {
        const app::control::Json *of = w.Find("id"), *rect = w.Find("rect");
        if (!of || !rect || of->AsInt() != id) continue;
        const auto& r = rect->Elements();  // x, y, width, height
        return std::pair<int, int>{int(r[0].AsInt() + r[2].AsInt() / 2), int(r[1].AsInt() + r[3].AsInt() / 2)};
    }
    return std::nullopt;
}

}  // namespace test
