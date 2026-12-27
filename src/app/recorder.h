#pragma once
// The recording of a live game (re/notes/replay-format.md, re/notes/paragon-replay.md): the option "Record the game", or h3_game --record FOLDER.
//
// One file for each game started, with every input the player gave, from the first turn on. Its saves make a tree: a load goes on from the
// place of that save in the file that knows it; a save no file knows starts a file of its own (app/replay/tape.h).
//
// While it records:
// - an input is held back until the game waits for the player (as the control API's player gives it anyway), so that it
//   can be repeated at the same place whatever the frame rate; only the pointer's moves pass at once;
// - the draws that only choose what is shown or heard come from a generator of their own (Random::shown). What the
//   animations would have done to the rules' numbers is one recorded shift: so many numbers skipped at each of the player's
//   decisions in a battle.
// A normal game has no recorder: nothing of this happens.
//
// For a viewer the recording also says where every player's turn and every battle begins, with the state and the generator there, and tells
// the settings, their changes and the reasons of the actions.
#include <cstdint>
#include <cstdio>
#include <functional>
#include <future>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "app/replay/tape.h"
#include "h3/core/random.h"

namespace h3::combat {
struct Battle;
}

namespace app {

class App;

// What the game waits for; the same questions are asked of the original (tests/replay).
struct WaitPlace {
    char kind = 0;  // 'M' the map, 'T' a town, 'B' the player's move in a battle, 'S' its spell's target, 'A' an auto combat runs, 'W' a window,
                    // 0: it does not wait for the player
    int windows = 0;
    int32_t a = 0, b = 0, c = 0;  // M: the day and the player; B, A: the round, the side and the stack that acts
    std::string Text() const;
};
// The place now. `battleWindows`: the battle's own windows (NoteBattleWindows keeps it: -1 outside a visible battle).
// `pastMoves`: also when the pointer's moves are still to be taken.
WaitPlace WhereItWaits(const App& app, int battleWindows, bool pastMoves = false);
void NoteBattleWindows(const App& app, int& battleWindows);

// Every option of every mod as h3_mod.ini writes it, and which mods are on: "mod.key" -> value, "mod" -> on / off.
std::map<std::string, std::string> ModOptions();

// The state's bytes: game::save's data of the game as it stands (no mod's part in it), then the current player and the
// end of the game: what the stand of tests/oracle hashes too.
// older: with SoD_SP's own entry of the map's events and a lifted hero's last cell, as recordings before 2026-12-26 have it.
bool GameStateBytes(const App& app, std::vector<uint8_t>& out, bool older = false);
// The rule of those bytes: another number whenever other bytes are taken for the same game. A recording says which one its sums have
// ("made sums N build ID" in every piece's head) and which build played it: another build may go on in the same file. 1: before 2026-12-26.
constexpr int kStateSums = 2;
std::string ThisBuild();  // the program's own mark: another one for every link
std::string MadeLine();   // the line of both
uint64_t GameStateHash(const App& app, bool older = false);  // of those bytes; 0: the state cannot be written

// hero +0x47a, the aggressiveness of every hero, as the floats' bits. It is drawn at the heroes' set-up (a new game,
// and anew at every load, from the generator the program started with), the computers weigh every battle with it, and
// no saved game holds it: without it the same save and the same generator give another computer's turn.
std::vector<uint32_t> HeroTempers(const App& app);
void SetHeroTemper(App& app, size_t hero, uint32_t bits);

// What the computers think a hero's experience, spell power, spell length, knowledge and spell points are worth (+0x109, +0x47e..+0x48e).
// No saved game holds them and a load leaves them as the game before it in this process had them; a computer works them out for its own
// heroes as its turn begins, but weighs a hero it may hire with what stands there. So: every hero that is no computer's and has any.
// Six numbers in hexadecimal with commas; "0": none.
std::map<int, std::string> HeroWorths(const App& app);
void SetHeroWorth(App& app, size_t hero, const std::string& worth);
void ClearHeroWorths(App& app);  // as in a process that has loaded nothing yet

// A save of a recording, and the state of the game that stands there.
struct RecordedPlace {
    replay::Found at;
    uint64_t state = 0;
};

class Recorder {
public:
    // ownNumbers: the draws that are only seen or heard have a generator of their own, and a battle's decision skips a random count of the
    // rules' numbers in their stead. Without it (the comparisons with the original) the numbers are drawn as in a game not recorded.
    // late: of one game, switched on by its save, by a replay played on or by hand. What it tells is kept aside and goes into the folder at the
    // first of: the player saves, the player's turn is ended, the game ends. Left before, nothing of it stays.
    Recorder(App& app, std::string folder, bool ownNumbers = true, bool late = false);
    ~Recorder();
    bool Late() const { return late_; }
    bool Over() const { return over_; }  // the disk took no more
    replay::Found Knows(uint64_t hash, uint64_t size, const std::string& name) const;  // what it holds aside too
    struct Facts {
        bool file = false;  // it is there already
        std::string path;
        int firstDay = 0, lastDay = 0, steps = 0;  // of the way that is played
        uint64_t size = 0;
    };
    Facts Tell();
    // Platform::Feed's gate: true: the message is kept until the game waits.
    bool Hold(unsigned msg, long lParam);
    // At the end of a pump: the next kept input, once the game waits.
    void Service();
    // A saved game was written; byPlayer: through the save window (whose own inputs are not part of the line).
    // `held`: its bytes, when the file is written later.
    void Saved(const std::string& path, bool byPlayer, const std::vector<uint8_t>* held = nullptr);
    void BeginAt(const std::string& save);  // a game that runs already, at the map: a new file from the save it has just made
    void Loaded(const std::string& path);
    void NewGame();
    void GameOver();  // won or lost: the file is of a finished game
    int Given() const { return given_; }
    // The press's place for the recording: "X Y", in a window we laid out in another way the original's; `end`: the words behind it.
    std::string PlaceInOriginal(long lParam, std::string* end) const;
    bool Holds() const { return !held_.empty(); }  // an input waits for the game to wait for it
    bool Recording() const { return tape_.Running() && !away_; }
    bool On() const { return !over_ && (Recording() || here_ || newGame_); }  // or begins at the next wait at the map
    void GoesOnIn(replay::Found f) { goesOn_ = std::move(f); }  // switched on at a save of that recording
    // To the menus: what is not written yet stays aside for a load of a save in it (the game's own before a battle). false: nothing is.
    bool Leave();
    replay::Tape& File() { return tape_; }
    // The line ends at the map. Left: the player goes, what is held aside is gone; kept: switched off, it goes into the file; dropped: neither.
    enum class Ending { kLeft, kKept, kDropped };
    void Stop(Ending how = Ending::kLeft);
    char ScriptPlace() const;  // Platform::waitPlace; before a recording begins the script goes by its own times ('-')
    // A line "# text" in the recording. The AI player's: "do ..." and "why ..." before an order's inputs, "plan ..." for more.
    void Note(const std::string& text);
    // Something was done that no input repeats: a remark in the file and a line in the log, a row of the viewer.
    void NotRecorded(const std::string& what);
    void Doubled();  // the game took the click given last for the second of a double one
    void Typed(int character);  // the key given last typed it by the keyboard's layout; 0: nothing
    // The map scrolled under a pointer resting at the screen's edge: no input, so the next one at the map tells the view.
    void ViewMoved() { viewMoved_ = true; }
    void Cheat(const std::string& text);  // used by the input just given: "cheat nwc...", the piece's mark (store.h kHasCheat)
    // The saved game that stands for this moment, as a recording keeps it; turnOf: whose turn begins with it.
    replay::Snapshot State(int32_t turnOf = -1);
    // A player's turn begins (the loaded player's too); a battle's first round is about to run; it is over.
    void Turn(int32_t player);
    void BattleBegins(const h3::combat::Battle& b);
    void BattleEnds(const h3::combat::Battle& b);

private:
    struct Input {
        unsigned msg = 0;
        long lParam = 0;
        int keys = 0;  // held then: Platform::HeldNow
    };
    void Release(const WaitPlace& at);
    void Add(const std::string& text) { tape_.Line(text); }
    std::vector<std::string> Head();  // all the settings that hold now; they count as told
    void Settings();                  // what changed in the settings since they were told last
    // The game as it stands, copied: writing it out, its sum and its packing take many times longer than the copy and go on in the
    // background while the game runs on.
    struct Frozen;
    void Freeze(Frozen& f);
    std::string SumLater(Frozen& f);  // " state ...", a stand-in until the sum is there (SumDone)
    void SumDone();
    // A saved game of it, made when called; turnOf: whose turn begins with it.
    std::function<replay::Snapshot()> Later(const Frozen& f, int32_t turnOf = -1);
    bool StartFile(const replay::Snapshot& state, const std::string& from);
    void SettingsAfterLoad(const replay::Snapshot& there);
    bool GoOn(const replay::Found& f);
    void Commit();
    void Failed();  // the disk took no more: told once, and the recording is over

    // What the recording costs the game: told in the log when it ends.
    struct Cost {
        const char* what;
        int times = 0;
        double all = 0, most = 0;  // milliseconds as the player feels them, a busy processor's too
        double cycles = 0;         // of the game's thread itself
    };
    Cost turns_{"turns"}, saves_{"saves"}, inputs_{"inputs"}, loads_{"loads"};
    void TellCost();

    App& app_;
    std::string root_;
    replay::Tape tape_;
    h3::Random shown_;
    bool ownNumbers_, late_, over_ = false;
    bool away_ = false;
    replay::Found goesOn_;
    bool turnRuns_ = false;  // the player's: the next turn ends it
    int given_ = 0;  // the inputs passed on
    std::vector<Input> held_;
    bool passing_ = false;
    bool viewMoved_ = false;
    bool atEdge_ = false;  // the last input's pointer is where the map scrolls: a repeat may scroll where the game did not
    bool newGame_ = false;  // its first turn has not begun
    bool here_ = true;      // a game that runs already is recorded from its next wait at the map
    std::unique_ptr<Frozen> atMap_, elsewhere_;  // the state at the last wait there: a battle begins with that step; at another place
    bool atMapThere_ = false;
    std::shared_future<std::string> sum_;
    int sinceState_ = 0;      // steps since a state was written
    int32_t configTold_[64] = {};
    std::map<std::string, std::string> optionsTold_;
    std::vector<uint32_t> tempersTold_;  // the heroes' aggressiveness (HeroTempers)
    std::map<int, std::string> worthsTold_;  // HeroWorths
    int battleWindows_ = -1;  // the battle's own windows at its first wait
    std::string keyLine_;     // the key told last, "" after another input
    std::string clickLine_;   // the left click or drag told last, "" after another input
    bool doubled_ = false;    // it was the second of a double one
    int downKeys_ = 0;        // the keys held at that press
    std::string downPlace_, downEnd_;  // of the press, as recorded
    int ownBelow_ = 0;  // the windows under what an input of our own opened; 0: none
    std::map<int, int> pressed_;  // a key's scan code -> the keys held as it was pressed: its release has the same
    long downAt_ = 0;         // the left button pressed: its place, and the line that says so
    bool down_ = false;
};

}  // namespace app
