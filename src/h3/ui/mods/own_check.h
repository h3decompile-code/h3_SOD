#pragma once
// A switch of the mod version that is no option of a mod: it stands in the system options' window and on a mod's page in the Mods window.
#include <functional>
#include <string>

namespace h3::ui::mods {

struct OwnCheck {
    std::function<bool()> get;
    std::function<void(bool on)> set;           // may ask the player and leave it as it was: the box shows `get` after it
    std::function<std::string()> label, about;  // in the game's code page, as things stand now
    bool forbidden = false;                     // drawn grey; `about` says why
};

}  // namespace h3::ui::mods
