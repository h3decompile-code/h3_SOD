#pragma once
// The control API served by h3_game (docs/architecture-plan.md 3.7; re/notes/mcp-control.md): the queries over the
// running game's state (App::state, the screens, the frame), the safe commands (input as a player gives it, End Turn,
// quit) and the events, behind the pipe transport (pipe.h).
//
// No game logic changes: the layer exists only with --control (App::Run), reads the state, and its commands reach the
// game only as a player's input does (the platform's queued input, the window's menu commands). It runs on the game
// thread at the platform's pump (Platform::onPump), between messages.
#include <memory>
#include <memory>
#include <string>
#include <vector>

#include "app/control/api.h"
#include "app/control/pipe.h"

namespace h3::ui {
class Window;
}

namespace app {
class App;
}

namespace app::control {

class PlayControl;

class GameControl {
public:
    explicit GameControl(App& app);
    ~GameControl();
    GameControl(const GameControl&) = delete;
    GameControl& operator=(const GameControl&) = delete;

    // The pipe opened, the methods registered, the dialog hooks chained. false with *error set.
    bool Start(const std::string& pipeName, std::string* error);
    void Stop();
    // Game thread, at the pump: the events since the last call noted, then every waiting request answered.
    void Service();

    Dispatcher& Api() { return api_; }
    EventLog& Events() { return events_; }

private:
    void RegisterQueries();
    void RegisterCommands();
    void TrackEvents();
    void PhaseEvents();
    void DayEvents();
    // The game waits for input in a modal loop and no input is queued (ours or the input manager's).
    bool WaitingForInput() const;
    // App's texts (the game data's code page) as UTF-8.
    std::string Text(const std::string& s) const;
    Json DateJson() const;
    Json ArmyJson(const int32_t* types, const int32_t* counts) const;
    Json HeroSummary(int id) const;
    Json HeroDetail(int id) const;
    Json TownSummary(int id) const;
    Json TownDetail(int id) const;
    Json PlayersJson() const;
    Json ScreenJson() const;
    std::string ScreenName() const;
    void RequireGame() const;
    std::unique_ptr<PlayControl> play_;  // the AI player's methods (play_control.h)

    App& app_;
    Dispatcher api_;
    EventLog events_;
    unsigned recordedFrames_ = 0;  // ui.record
    PipeServer pipe_;
    bool serving_ = false;  // re-entry guard (a handler that pumps would come back here)
    // What TrackEvents saw last.
    struct Seen {
        bool gameReady = false;
        std::string phase;
        bool battle = false;
        int battlesFought = 0;
        uint16_t day = 0, week = 0, month = 0;
        std::vector<const h3::ui::Window*> windows;
        std::vector<std::string> windowClasses;
        std::string screen;
    } seen_;
};

}  // namespace app::control
