#pragma once
// The Mods window's popups (docs/mod-settings.md 4.7-4.9): the multi-select popup of a set, the colour palette (the
// game's text colours and a custom RGB), and the key capture with its conflict line. Each runs modally over the Mods
// window and returns true when the player pressed OK. Texts are in the game's code page.
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "h3/ui/window.h"

namespace h3::ui::mods {

struct PopupTexts {
    std::string ok, cancel, all, none, custom, clear, red, green, blue, unbound;
};

// A set: one check box per value; All / None; OK refuses a count outside minCount..maxCount (maxCount 0: no limit)
// with `countProblem(count)` in the popup's status line.
bool ChooseSet(Ui& ui, const PopupTexts& t, const std::string& title, const std::vector<std::string>& names,
               uint64_t& mask, int minCount, int maxCount, const std::function<std::string(int count)>& countProblem);

// A colour: the game's text colours by name (names: the shown names of mod::GameTextColors() in its order) and a
// custom RGB with three sliders; the value is a colour name or "#rrggbb".
bool ChooseColor(Ui& ui, const PopupTexts& t, const std::string& title, const std::vector<std::string>& names,
                 std::string& colour);

// Where a part (red, green or blue) of `colour` stands on its slider of 256 places. The game's own colours have 5 or 6
// bits a part, so their brightest is 0xF8 or 0xFC: at the slider's end all the same, or two equal parts stand apart.
int ColourSliderPlace(const std::string& colour, int part);

// A key binding: the next key press with its modifiers becomes the chord (Esc cancels; Clear unbinds); `conflicts`
// describes the other users of a chord ("" when none).
bool CaptureKey(Ui& ui, const PopupTexts& t, const std::string& prompt, std::string& chord,
                const std::function<std::string(const std::string& chord)>& conflicts);

// A question with buttons of their own words under a text of any length ("{...}" is gold; a word too long for a line is broken). Which
// one was pressed; the last one is also Esc. The text has the room of `leastLines` lines at least.
int AskWithButtons(Ui& ui, const std::string& title, const std::string& text, const std::vector<std::string>& buttons, int leastLines = 0);

}  // namespace h3::ui::mods
