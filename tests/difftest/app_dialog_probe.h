// The App's normal dialog state and handlers for the diff tests (a friend of app::App): normalDialogHandler,
// eventWindowHandler and waitHandler with the state the image keeps in g_normalDialogMbType, g_normalDialogSelection,
// g_dialogDeadline, g_normalDialogStart and g_normalDialogWindow.
#pragma once
#include <cstdint>

#include "app/app.h"
#include "h3/ui/input.h"

namespace app {
struct NormalDialogHandlerProbe {
    static void Set(App& a, int type, uint32_t deadline, uint32_t start, int selection, h3::ui::Window* window = nullptr) {
        a.dialogType_ = type;
        a.dialogSelection_ = selection;
        a.dialogDeadline_ = deadline;
        a.normalDialogStart_ = start;
        a.normalDialogWindow_ = window;
    }
    static uint32_t Deadline(App& a) { return a.dialogDeadline_; }
    static int Selection(App& a) { return a.dialogSelection_; }
    static int Handler(h3::ui::Message& m) { return App::NormalDialogHandler(m); }
    static int EventHandler(h3::ui::Message& m) { return App::EventWindowHandler(m); }
    static int Wait(h3::ui::Message& m) { return App::WaitHandler(m); }
};
}  // namespace app
