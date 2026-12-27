#pragma once
// The graphics settings window (docs/mod-settings.md "The graphics window") and the question after a change of the
// picture's mode or size. Our own windows in the game's style, over the main menu and over the system options.
//
// The window knows nothing of the settings themselves: a GraphicsSource (app/graphics.cpp) gives the rows and takes the
// choices. A row is a check box, a field that opens a list of values or a slider. Nothing is in force before Apply.
#include <functional>
#include <string>
#include <vector>

#include "h3/ui/window.h"

namespace h3::ui::mods {

struct GraphicsRow {
    std::string label;
    std::string hint;                  // the hint box and the right click
    std::vector<std::string> choices;  // a field's; without them and without states: a check box
    std::vector<std::string> choiceHints;  // the hint of each while the pointer is on it in the list; empty: none
    int states = 0;                    // a slider's
    int chosen = 0;                    // the choice, the slider's state, or the check box's
    std::string shown;                 // the field's text when it is not the choice's (a greyed row); the slider's value
    bool enabled = true;
    std::string enter;        // the list's last line, which opens a window to type a value; empty: none
    std::string enterPrompt;  // that window's text
};

class GraphicsSource {
public:
    virtual ~GraphicsSource() = default;
    virtual std::vector<GraphicsRow> Rows() = 0;
    virtual void Choose(int row, int choice) = 0;
    // A typed value of a row with `enter`. False: not taken, `error` says why and the window stays.
    virtual bool Enter(int row, const std::string& text, std::string& error) = 0;
    virtual void Defaults() = 0;
    virtual bool Changed() = 0;  // something waits for Apply
    // True once after the settings in force have changed past the window (Alt+Enter, Ctrl with + and -, the window's
    // edge): the rows are to be shown anew.
    virtual bool ChangedOutside() { return false; }
    // The choices in force. True: the window has to close (the screen is made anew where no window is open); else
    // `message` is shown.
    virtual bool Apply(std::string& message) = 0;
};

struct GraphicsTexts {
    std::string title, defaults, defaultsHint, apply, applyHint, back, backHint, enterOk;
    std::string intro;  // the hint box with the pointer on no row
    std::string said;   // what the box says first instead (the window opened again after a change); empty: the intro
};

// Runs the window; true when it closed for Apply (GraphicsSource::Apply's answer), false when the player went back.
bool RunGraphicsWindow(Ui& ui, GraphicsSource& source, const GraphicsTexts& texts);

// "Keep these settings?" with a count-down of `seconds`: `text(left)` is asked for every second. True: kept; false:
// refused or the time ran out.
bool AskKeepSettings(Ui& ui, int seconds, const std::function<std::string(int left)>& text, const std::string& keep,
                     const std::string& back);

}  // namespace h3::ui::mods
