#pragma once
// What happened, in words: the game's facts before an input and after it, the battle's own lines, the phases of the
// turn.
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "app/recorder.h"
#include "app/replay/entries.h"
#include "app/replay/recording.h"

namespace app {
class App;
}

namespace app::replay {

class Watcher {
public:
    using Tell = std::function<void(const Entry&)>;
    Watcher(App& app, Tell tell);
    Watcher(const Watcher& other, bool hooked);  // knows what the other one knows; hooked: takes its place
    ~Watcher();
    // The game waits before step `number`: what the inputs since the last call did is told.
    void Before(int number, const Step* step, const WaitPlace& at);
    void Turn(int number, int turn, int32_t player);  // a player's turn begins, `turn` of those before the step
    // The saved game that the last step led to was loaded: what that step did is told by it.
    void GoesOn(int number);
    void Did(int number, const Step& step);           // the input is about to be given
    // After Before, on the map: what it knows beside the game, for one that goes on from this place; empty: it is in the middle of
    // something. Remember stands for the call of Before.
    std::string Memory() const;
    bool Remember(const std::string& memory, int number);

private:
    struct Parts;
    void Hook();
    std::unique_ptr<Parts> parts_;
    bool hooked_ = true;
};

}  // namespace app::replay
