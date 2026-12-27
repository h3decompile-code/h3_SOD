#pragma once
// What SoD_SP's own two option windows (h3/ui/screens/sodsp_options_window.h) read and change: the 40 options by their
// numbers and the six text colours, over the mods' options store. The Mods window edits the same store: one state, two
// views. Values are those in force (Options::SodSp), so an option a map holds shows the map's value.
#include <array>
#include <functional>
#include <string>
#include <vector>

#include "h3/mod/options.h"
#include "h3/mod/sodsp_state.h"

namespace h3::mod {

class ModStore;
struct OptValue;

class SodSpDialog {
public:
    static constexpr int kOptions = SodSpSession::kOptionCount, kColours = 6;
    enum class State {
        kFree,
        kLocked,   // the map maker fixed it
        kMissing,  // the port has no such option yet
    };
    explicit SodSpDialog(ModStore& store);
    // Asked before a change that begins another own set of the mod's options, the former one lost (ModStore::ReplacesOwn):
    // false leaves everything as it is. Unset: the former set is kept and takes the change.
    std::function<bool()> replaceOwn;

    State StateOf(int option) const;
    bool Value(int option) const;
    // The option turned over, in force at once. false: it is not free, or the store refuses (a network game).
    bool Flip(int option);
    // The colours in the order of the ini: the adventure map's coordinates, hit points, a whole stack, a part of a
    // stack, the move sequence, the battle's coordinates. A name of H3.TextColor or "#rrggbb".
    const std::string& Colour(int i) const;
    bool SetColour(int i, const std::string& name);

private:
    bool Change(int o, const OptValue& v);
    ModStore& store_;
    int mod_ = -1;
    std::array<int, kOptions> options_{};  // the option's place in the store's package, -1 none
    std::array<int, kColours> colours_{};
};

// The names the colour window offers, in the order H3.TextColor.dll lists them (by name, without regard to case).
const std::vector<std::string>& SodSpColourNames();
// The name's place in the list; 0 when it has none (FUN_100346f0's search).
int SodSpColourPlace(const std::vector<std::string>& names, const std::string& name);

}  // namespace h3::mod
