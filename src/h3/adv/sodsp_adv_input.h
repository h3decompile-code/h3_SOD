#pragma once
// What SoD_SP adds to the adventure screen's keys and clicks whenever its pack is loaded (no option byte; mod::SodSpLoaded(),
// re/notes/hd_mod.md "Block B3 part 1"):
//   processKeyPress' call 0x4089dc -> 0x10006250: F9 saves the game at once under a name with the date, Shift + F9 opens
//     the load list without a question, Ctrl + F9 names the quick saves; a digit counts the current hero's movement of a
//     whole day anew. The first three in a single-player game only.
//     F12 opens SoD_SP's option window, Ctrl + F12 its colours (h3/ui/screens/sodsp_options_window.h).
//     Ctrl + F looks for objects of the map; the arrows and Esc while going through them (h3/adv/sodsp_find.h).
//   processSelect's call 0x4089ab -> 0x10006670: on the current hero's panel, in the player's own turn, a Shift or Ctrl
//     click on a stack without creatures is taken away; after any other click that left the army as it was the hero's
//     route is counted and shown anew.
//   heroQuickView's call 0x40a716 -> 0x1000d2f0: Ctrl + a right click on a hero of the map shows his biography.
#include <array>
#include <optional>
#include <string>

#include "h3/adv/adv_manager.h"

namespace h3::adv {

// The quick saves' names of one run of the game: "<prefix>_<month>_<week>_<day>_<number>", the numbers of one day going
// up from 0. The default prefix and the player's own have numbers of their own.
class SodSpQuickSaves {
public:
    static constexpr int kDays = 2000;       // SoD_SP keeps the numbers of this many days
    static constexpr size_t kMaxPrefix = 31;  // characters of the player's own prefix

    // The name of the next save on this day, counted; "" past kDays.
    std::string Next(const std::string& defaultPrefix, int month, int week, int day);
    // The player's own prefix ("": the default one): a new one starts its numbers anew.
    void SetPrefix(const std::string& prefix);
    const std::string& Prefix() const { return prefix_; }
    // Characters a file name cannot have; true: some were taken out.
    static bool Strip(std::string& name);

private:
    std::string prefix_;
    std::array<uint16_t, kDays> defaultNumbers_{}, ownNumbers_{};
};
inline SodSpQuickSaves& SodSpSaves() {
    static SodSpQuickSaves s;
    return s;
}

// Before processKeyPress. A value: the message is done with, its result (the load list was asked for, or the search's keys).
std::optional<int> SodSpKeyBefore(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg);
// After it.
void SodSpKeyAfter(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, int key);

// Around processSelect: made before it, After() behind it. Does nothing without SoD_SP or away from the hero's panel.
class SodSpPanelSelect {
public:
    SodSpPanelSelect(const AdvInputState& s, const AdvInputWorld& w, const ui::Message& msg);
    bool Eats() const { return eats_; }
    void After(AdvInputState& s, AdvInputHost& host) const;

private:
    const game::HeroState* hero_ = nullptr;
    std::array<int32_t, 2 * game::kArmySlotCount> army_{};
    bool eats_ = false;
};

}  // namespace h3::adv
