#pragma once
// The AI player's methods of the control API: "look.*" (everything may be seen) and "play.*" (orders, given only
// through the mouse and the keyboard, as a player gives them). re/notes/mcp-control.md is the reference.
//
// An order is an action: play.* queues the first step and answers {"action": n}; the steps run at the pumps, each once
// the game has settled after the one before. play.result {"action": n} says "running", or how it ended - "done",
// "no_effect" (nothing of what the player can see changed), "failed" with the reason, "timeout" - with the list of
// what changed and what the game said meanwhile (dialogs, the battle's log).
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "app/control/api.h"

namespace h3::ui {
class Window;
class Widget;
}  // namespace h3::ui

namespace app {
class App;
}

namespace app::control {

class PlayControl {
public:
    // What GameControl lends.
    struct Host {
        std::function<std::string(const std::string&)> text;  // the game's code page -> UTF-8
        std::function<std::string()> screen;                  // ui.screen's name
        std::function<bool()> waiting;                        // a modal loop waits and no input is queued
        std::function<int(const Json& key)> scanCode;
    };
    PlayControl(App& app, Dispatcher& api, EventLog& events, Host host);
    // At the pump, before the requests.
    void Service();

    // What the game waits for.
    enum class Ready { kBusy, kMap, kBattle, kBattleTarget, kWindow };
    Ready ReadyNow() const;

private:
    enum class Step { kNext, kWait, kDone };  // the next step at the next settled moment; this one again; finished
    struct StepFailure {
        std::string reason;
    };
    using StepFn = std::function<Step()>;
    using Facts = std::vector<std::pair<std::string, std::string>>;
    struct Action {
        int id = 0;
        std::string name;
        std::vector<StepFn> steps;
        size_t at = 0;
        Facts before;
        uint64_t eventsFrom = 0;
        uint64_t startedMs = 0, timeoutMs = 0;
        std::string status = "running";
        Json result;
        std::function<void(Json&)> report;  // adds the order's own answer (arrived, position, ...)
    };

    void RegisterLook();
    void RegisterPlay();
    void RegisterOrder(const std::string& method, std::function<Json(const Json&)> order);
    Json Begin(const std::string& name, std::vector<StepFn> steps, uint64_t timeoutMs = 60000,
               std::function<void(Json&)> report = nullptr);
    void Finish(const std::string& status, const std::string& reason = "");
    Facts FactsNow() const;

    void Click(int x, int y, bool right = false);  // the front window's canvas
    void Key(int scanCode);
    // The widget of the front window with the id; throws StepFailure without one a click can reach.
    void ClickWidget(int id, bool right = false);
    // The hotkey of such a button, under the same conditions.
    void KeyWidget(int id);
    void ClickHex(int hex);
    void RequireReady(Ready r) const;  // throws ApiError
    std::vector<StepFn> SelectHeroSteps(int hero);

    Json WindowJson(bool all = false) const;  // all: the plain pictures too
    Json StateJson() const;
    Json BattleJson() const;
    Json OrdersJson(const Json& p) const;
    Json ObjectsJson(const Json& p) const;
    Json PathJson(const Json& p) const;
    Json TextsJson() const;
    Json CellObjectJson(int x, int y, int z) const;
    std::string CreatureName(int type, int count) const;
    std::string ArmyText(const int32_t* types, const int32_t* counts) const;
    int LocalPlayer() const;
    std::string ReadyName(Ready r) const;

    App& app_;
    Dispatcher& api_;
    EventLog& events_;
    Host host_;
    Action action_;
    int nextAction_ = 1;
    Ready steady_ = Ready::kBusy;  // the last thing the game waited for, and when
    uint64_t steadyMs_ = 0;
    int autoUntilRound_ = 0;  // play.battle auto: the round its button is pressed again at; 0: never
    int settled_ = 0;  // services in a row with the game ready and nothing queued
};

}  // namespace app::control
