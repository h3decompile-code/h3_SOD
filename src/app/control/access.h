#pragma once
// What the game's screens lend the control API while they run (App::battleAccess, App::adventureAccess): pointers the
// "look" methods read and the few questions the pointer's hover asks. Nothing here gives an order.
#include <cstdint>
#include <functional>
#include <string>

namespace h3::combat {
struct CombatSearch;
struct PathConstants;
struct CombatContext;
struct BattleResult;
struct LoopInputs;
}  // namespace h3::combat
namespace h3::adv {
struct SearchArray;
}
namespace h3::map {
struct Quest;
}
namespace h3::ui {
class Window;
class CombatManager;
}  // namespace h3::ui

namespace app::control {

// A visible battle, from its manager's start to its end (App::battle is its state).
struct BattleAccess {
    const h3::combat::PathConstants* path = nullptr;
    const h3::combat::CombatContext* context = nullptr;
    const h3::combat::LoopInputs* loop = nullptr;    // for a copy played on (battle_lab.h)
    const h3::ui::CombatManager* manager = nullptr;  // its target dialog
    const h3::ui::Window* window = nullptr;          // the combat window (its buttons)
};

// The adventure screen, while the game runs.
struct AdventureAccess {
    std::function<void(int& x, int& y, int& z)> origin;  // the view's top left cell
    std::function<const h3::ui::Window*()> window;
    // The way of the current hero to a cell, found as the pointer over it finds it; then `search` holds it.
    std::function<bool(int x, int y, int z)> seek;
    const h3::adv::SearchArray* search = nullptr;
    std::function<std::string(const h3::map::Quest& q)> questText;
    std::function<const char*(int type)> objectName;  // objnames.txt; null: none
};

}  // namespace app::control
