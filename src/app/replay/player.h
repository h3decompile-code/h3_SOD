#pragma once
// A recorded game played again in the game's own window (re/notes/replay-viewer.md): h3_game --replay FOLDER, or the
// "Replays" entry of the menu for loading.
//
// The recorded inputs are given where the game waits at the recorded place, exactly as the stand of tests/oracle does;
// the state's hash and the generator are compared at every step. What is the viewer's own is the clock: the game's time
// (Platform::clock) stands still, runs at the chosen speed, or runs ahead with nothing shown.
//
// Everything the viewer does happens inside Platform::Pump, which every loop of the game calls, so it can stop in the
// middle of an animation. It never changes the game's state.
//
// Going back is not possible inside a running game (its loops are nested in one another), so a jump back starts another
// copy of the program, hidden: it loads the nearest checkpoint, plays ahead to the asked step and then takes the
// window's place. Until then this one stays, stopped.
#include <climits>
#include <cstdint>
#include <fstream>
#include <functional>
#include <map>
#include <set>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "app/recorder.h"
#include "app/replay/entries.h"
#include "app/replay/folder.h"
#include "app/replay/index_file.h"
#include "app/platform.h"
#include "app/replay/recording.h"
#include "h3/core/random.h"
#include "h3/ui/layout.h"

namespace app {
class App;
class Platform;
}
namespace h3::play {
struct GameState;
}
namespace h3::ui {
struct ScreenLayout;
}

namespace app::replay {

constexpr uint32_t kKeyReleased = 0xc0000000u;  // WM_KEYUP's lParam: it was down, it goes up

class NextCopy;
class Panel;
class Watcher;

// How a viewer starts (the command line's --replay... options; a jump hands its own over to the next copy).
struct PlayOptions {
    std::string folder;  // or a recording's file (store.h)
    std::string save;    // of a file: the saved game whose way is played (its bytes' hash, 16 digits); empty: the last one
    int attempt = -1;  // of attempts.txt; -1: the line that stands
    int from = -1;     // the checkpoint to load: before this step; -1: the best one for `to`
    int fromTurn =
        0;       // that checkpoint is at the beginning of this one of the step's turns (counted from 1; 0: at the step)
    int to = 0;  // played ahead to this step
    int toTurn = 0;               // or to the beginning of this one of its turns
    int toPart = 0;               // or of this one of the things told there (EntryPlace)
    int toAction = 0;             // or of this one of its battle's actions
    bool playing = false;         // goes on from there; false: stands
    int speed = 2;                // of kSpeeds
    bool compact = false;         // the small panel, without the list
    bool reveal = false;          // the whole map shown rather than what the player sees
    bool indexOnly = false;       // no window: plays everything, writes the index and the checkpoints
    std::string remake;           // the same, but the file with its states made anew is written there instead (remake.h)
    std::string log;              // the log asked for on the command line
    uintptr_t backTo = 0;         // the game's window (HWND) whose menu opened the viewer: shown again when we close
    bool newProcess = false;      // a jump back by a new copy of the program (to compare with)
    uintptr_t replaces = 0;       // the window (HWND) of the copy whose place this one takes
    WindowPlacing place;  // the window's
    std::string commands;         // a file of the viewer's commands (the tests)
    int commandsFrom = 0;         // the first of them to run
};

struct Checkpoint {
    int step = 0;      // the step that follows it
    int turn = 0;      // at the beginning of this one of the step's turns (from 1)
    std::string file;  // full path
};

class Remake;

class Player {
public:
    // A walk into a town selects the hero once only, as the builds before 2026-12-26 had it: the recording is of one.
    bool OldTownEnd();
    int Typed() const { return typed_; }  // the character of the key given last; -1: the recording does not tell
    bool TakeDouble() { return std::exchange(double_, false); }  // the click given last was the second of a double one, as the recording says
    static constexpr double kSpeeds[] = {0.5, 1, 2, 4, 8, 16};
    static constexpr int kSpeedCount = 6;
    enum class Until { kEnd, kAction, kRound, kBattle, kTurn, kDay, kStep, kSelected };
    enum class Trouble { kNone, kDiffers, kLost, kNoSave };

    Player(App& app, PlayOptions options);
    ~Player();
    Player(const Player&) = delete;
    Player& operator=(const Player&) = delete;

    bool Open(std::string* error);  // the recording read, the first checkpoint chosen
    bool ModsHere(std::string* error) const;  // those it was played with; asked once the mods are loaded
    std::string SaveToLoad();
    std::string OptionsOf(const Segment& s) const;                // "option=value" lines, as this version knows them
    std::string RecordedOptions(const Segment& s) const;          // as they were written
    // The human player's name, which no saved game holds and the rumours say; `computer`: what the computers are called.
    std::string HumanName(const std::string& computer) const;
    const Segment& SegmentToLoad() const;                         // whose settings they are
    int TurnToLoad() const;  // whose turn begins in the save to load; -1: the human's own
    int Seat() const;                                             // the player whose game it is
    void SettingsOfSegment();  // the mods' options that hold where the save to load stands
    void Start();                                                 // the hooks set, before the game is loaded
    void GameEnded();                                             // the game's loop is over
    bool TakeLoad() { return std::exchange(loadAgain_, false); }  // another save is to be loaded
    bool Detached() const { return detached_; }
    void GameSaved(const std::string& name);  // the game itself wrote one: only --replay-remake looks at it
    void AtTurn(int32_t player);  // the adventure's loop begins a player's turn
    // The adventure's loop was left for a map kept in memory: the game is that map's again, the loop begins anew with its turn; false: it was not.
    bool PutKeptMap();
    void MapBack();  // that turn has begun
    bool SkipsSaves() const { return !remake_ && !detached_; }  // the game's own before a battle: nobody loads them here

    // The panel's.
    const Recording& Record() const { return recording_; }
    const std::vector<Segment>& Line() const { return line_; }
    int FirstOrder(int first, int last) const;  // of a battle's steps: the first the game waits for in it; without one its results
    int ResultsOf(int first, int last) const;  // of a battle's steps: where its results stand open; without them the step after it
    int StepNow() const { return Global(segment_, step_); }
    int StepCount() const { return total_; }
    int TurnNow() const { return turnsBegun_; }        // of the turns before that step: begun
    bool AtNextStep() const { return readyAt_ >= 0; }  // the game waits for it
    bool Playing() const { return playing_; }
    bool GoesOn() const;  // what the player chose, play or pause: on the way to a place what is to be done there
    int Speed() const { return options_.speed; }
    void SetSpeed(int index);
    bool Reveal() const { return options_.reveal; }
    void SetReveal(bool on);
    void Play();
    // The free camera of a pause at the map: where the view is; it goes back before the recording goes on (its clicks
    // are places of the screen).
    bool Camera(int& x, int& y, int& z) const;
    void MoveCamera(int x, int y, int z);
    void Scroll(int dx, int dy);  // cells
    // The look at things on a pause (look.cpp).
    bool AtMap() const;                                    // it stands at the map, nothing is open
    bool Looking() const { return looking_ || passing_; }  // the game's windows are the viewer's now
    void Click(int gameX, int gameY);
    bool RightPress(int gameX, int gameY);  // false: the press is the game's
    void RightRelease() { rightDown_ = false; }
    // The pause as a live game (trial.cpp).
    bool InTrial() const { return trial_ != nullptr; }
    bool Tried() const;           // the game is another than the recording's now
    void TrialInput(bool acts);   // the viewer's hand goes to the game
    void MouseAt(int x, int y) { mouseX_ = x, mouseY_ = y; }  // of the board
    int Current(bool actions = false) const;                  // the entry the play stands in
    void Pause();
    void PauseSoon();  // a walk under way ends first
    void RunTo(Until what);
    void JumpTo(int step, int turn = 0, bool goOn = false, int part = 0, int action = 0);  // goOn: plays on from there
    void JumpTo(const EntryPlace& at, bool goOn, bool into = false) { into_ = into, JumpTo(at.step, at.turn, goOn, at.part, at.action); }
    bool StandsAt(const EntryPlace& at) const;
    bool IsAt(const EntryPlace& at) const;  // the game is at that place, whatever was done on the pause  // there already, and nobody has touched anything: a jump would change nothing
    bool Altered() const;                       // the viewer has changed the game on this pause, not only looked round
    bool Compact() const { return options_.compact; }
    void SetCompact(bool on);
    void FoldNow();     // what SetCompact asked for, where the game waits
    void MouseFromHand();  // the game's pointer to where the system's is over its picture
    bool FollowSize();  // the game takes the size it is to have, whatever is open; false: nothing to do, or not here
    void Close();
    // The game is the viewer's from this moment. False: not here (`why` says it).
    bool PlayOn(std::string& why);
    bool Asking() const { return asking_; }
    void AskToClose(bool all = false, bool toLoad = false);
    void Answer(const std::string& how, const std::string& picture);  // by the tests: "yes", "no", or a key's number  // all: the program, not the viewer alone; toLoad: into the menu's load window
    bool Leaves(int command);  // the game's own ways out, in a trial: closes the viewer, or says why not; false: no trial
    bool InTrialNow() const { return trial_ != nullptr; }
    bool HandedOver() const { return handedOver_; }  // another copy of the viewer stands where this one did
    bool CanPlayOn() const;
    // The game's own box over whatever is on the screen: a question; a word.
    bool Ask(const std::string& text);
    void Say(const std::string& text);
    void Detach();
    void Loaded();  // the saved game is read, its map is not open yet
    bool Ended() const { return ended_; }
    bool Over() const { return over_; }  // won, lost or left: there is no game to go on with
    bool Jumping() const { return child_ != nullptr; }
    bool OnTheWay() const { return hold_ && !child_; }  // to a place that was asked for, its picture not shown yet
    bool Stands() const;  // on a pause, with no jump on its way
    struct Rest {
        double whole = 0, left = 0;  // ms; whole 0: not known
    };
    Rest JumpRest() const;
    bool Rewinding() const;  // long enough to be told
    void StopHere();         // the rewinding ends where it has got to
    Trouble What() const { return trouble_; }
    const std::string& TroubleText() const { return troubleText_; }
    const std::string& Notice() const { return notice_; }  // said while it plays on; empty: nothing
    const std::vector<Entry>& Entries() const { return entries_; }
    const Days& DayStarts() const;
    uint32_t Changes() const { return changes_; }  // another number once the entries or the comments are others
    void Told(const std::string& what) const;  // for the checks: into the log, once "times" asks for it
    bool IndexReady() const { return indexReady_; }
    int IndexPercent() const { return total_ ? int(int64_t(std::min(indexedStep_, total_)) * 100 / total_) : 0; }
    const PlayOptions& Options() const { return options_; }
    void SetComment(int step, const std::string& text);  // UTF-8; empty: taken away
    struct Comment {
        int step = 0;
        std::string text;
    };
    const std::vector<Comment>& Comments() const { return comments_; }
    std::string Title() const;

private:
    enum class Mode { kShow, kAhead };  // ahead: as fast as it goes, nothing shown
    void AtPump();
    void Wait();                       // stopped: only the window's messages
    void AtStep(const WaitPlace& at);  // the game waits at the next step's place
    void Perform(Step& s);
    bool Check(const Step& s, const WaitPlace& at);
    void NextSegment();
    bool Saved(const Segment& next, const Step& first);
    void SetMode(Mode m);
    void SkipFrames(bool on);  // of a battle nobody sees
    int DrawnFrom() const;     // the step from which the battle is drawn again on the way to the goal
    void Arrived();
    void ShowTurn();
    void Stop(Trouble what, const std::string& text);
    uint32_t Clock();
    bool ReachedGoal(const Step& next) const;
    int Global(int segment, int step) const;
    bool SameAsRecorded(uint64_t state);  // after a load
    bool SameHash(uint64_t state);
    bool SameHash(uint64_t state, const Segment& piece);
    // A recording another build made: its sums may be others for the same game, so what counts are the random numbers, the places and the states.
    bool OfAnotherBuild(const Segment& s) const;
    bool LikeTheFile(const std::string& name, int32_t turnOf = -1);  // the game is the recorded state's; also when there is none
    void GoOnAsRecorded(int turn);  // from the next recorded state, at this place or behind it: does not come back; comes back: there is none
    void ServiceNotice();
    std::string notice_;
    bool MayResize() const;
    bool along_ = false, alongStays_ = false;  // the commands go on while it is played
    std::optional<bool> fold_;
    uint32_t foldAt_ = 0;
    bool remaking_ = false;  // a pause left for the screen to be made anew
    uint32_t noticeEnds_ = 0;
    int wentOn_ = 0, wentOnAt_ = -1;  // so many times; the last one's place (Entry::OrderOf)
    int otherSums_ = 0;  // state sums of another build's recording that this one does not have
    bool sumsHold_ = false;  // a recorded sum was this build's
    bool TrustsSums() const;
    bool OtherSum();     // counts one, the first is logged; true
    bool SavedByWindow(const Segment& s) const;
    bool olderStates_ = false;
    void KeepState(const std::string& name) const;
    // --replay-remake.
    std::unique_ptr<Remake> remake_;
    void RemakeState(const std::string& name, int32_t turnOf = -1);
    void RemakeFails(const std::string& why);
    void RemakeDone();
    size_t automaticSaves_ = 0;  // so many of the way's came by
    bool oldTownEnd_ = false;    // the file says it
    bool townEndAsked_ = false;
    bool SelectAsSaved();  // false: it is selected already
    bool ChooseAs(int hero, int town);
    bool AsRecordedAfterLoad(const Step& s);
    void KeepCheckpoint(int step, bool always);
    bool BattleBefore(const Segment& s, int step) const;  // one begins before the map is played on again
    void CameraBack();
    int Box(const std::string& text, int type);
    void Look(const std::function<void()>& show);
    void BeginLook();
    void EndLook();
    void MapAgain();
    void AtLook();
    bool AfterLook(std::function<void()> then);
    void ShowCell(int x, int y, int z);
    void ShowHero(int hero);
    void ShowTown(int town);
    void EdgeScroll();
    void ScrollAsRecorded(const Step& s);
    void ShowComing();
    std::optional<Entry::Cell> OrderedCell(int hero, int first, int last, const std::vector<Entry::Cell>& way) const;
    std::optional<Entry::Cell> TargetOf(const Entry& e, const Entry& led) const;
    const Entry* ThingOf(size_t entry) const;
    bool NotYetAtRest();  // for the checks: it will wait somewhere in a moment
    uint32_t restAsked_ = 0;
    std::string endsAt_;  // where the game waits after the last step, since
    uint32_t endsSince_ = 0;
    bool EndSettles() const;  // it is not yet known where it stays
    bool over_ = false;
    void SayWay(const std::string& how) const;  // the way that is shown and where it is to end, into the log
    void BeforeBattle();
    void PaceBattle();  // its animations and the pauses between its actions at one speed
    uint32_t battleDrawnAt_ = 0;
    bool tellSteps_ = false;  // the test command "times"
    void Frame(int hero);  // drawn as the selected one; -1: none
    std::vector<Checkpoint> Checkpoints() const;
    int PieceEndingWith(int step, int turn) const;
    std::optional<Checkpoint> CheckpointFor(int step, int turn) const;
    void PlayAtItsSize();
    void BeginSegment(uint32_t rng);
    void ChangeSettings(const Step& s);
    void SetConfig(const std::vector<std::pair<int, int32_t>>& config);
    std::string IndexPath() const;
    bool ReadIndex();
    // The hidden copy that makes it: what is there already stays, as far as the way is the same.
    void TakeIndex();
    void BeginIndex();  // from start_
    void AddToIndex(IndexLine l);
    void EndIndex(const std::string& stopped = "");
    void StartIndexing();
    std::vector<std::string> BaseArguments() const;
    void WatchChild();
    void LoadAt(const Checkpoint& c);  // this window's game becomes the one of that checkpoint
    struct Fight;
    size_t FightGames() const;  // the game's states the kept fights hold: many have one together
    // The way back inside a battle: the fight as it was at some of its steps (battle_back.cpp).
    void KeepBattle(bool here = false);     // now, when it is time for it, or at any rate
    void KeepMap(bool here = false);
    void KeepTurn();  // a computer's turn begins
    void Keep(int turn);
    std::shared_ptr<const Fight> KeptMap(int step, int turn) const;
    static int StepOf(const std::shared_ptr<const Fight>& kept);
    std::vector<int32_t> ConfigWords() const;
    double CostOfWay(int from, int to) const;
    bool OptionsChange(int a, int b) const;  // between two steps
    bool HasKeptBattle(int step) const;     // one nearer to that step than where the play stands
    bool PutBattle();                       // the nearest to the goal
    void BackInBattle(const WaitPlace& at);  // once the game waits for an order; else by a checkpoint
    bool InLoop() const;
    void AskClosing();
    void LeaveIfAsked();               // on the game's own stack, never inside a window message
    [[noreturn]] void Restart(
        bool earlier);  // from the last checkpoint before the start's; else from this segment's save
    void ReadComments();
    void WriteComments() const;
    std::string ViewerFolder() const;
    bool OpenFile(std::string* error);
    std::string FileNamed(const std::string& name) const;  // a state of the recording; empty: not there
    void KeepComment(int step, const std::string& text);
    void RunCommands();
    void Watch(const std::string& file);
    bool Walk(const std::string& how);  // false: there is no such row
    int walkedFrom_ = -1, walkedNext_ = -1;
    void WalkedTo() const;
    bool Quick();  // the command "quick"; true: it is the one that runs
    void LeaveCommands();  // what is left of them, once the viewer plays on: the game's own script
    static void PlaceInPanel(int& x, int& y, const h3::ui::ScreenLayout& was, const h3::ui::ScreenLayout& now);
    static void PlaceOnMapScreen(int& x, int& y, const h3::ui::ScreenLayout& was, const h3::ui::ScreenLayout& now);
    Input Placed(const Step& s) const;  // its input where the same thing stands on this screen
    void MovePointer(const Step& s, double part);

    App& app_;
    PlayOptions options_;
    Recording recording_;
    std::vector<Segment> line_;  // what is played: the recording's segments, or an attempt
    int total_ = 0;
    std::string load_;
    // The recording's file: its states by the names the text has for them.
    std::unique_ptr<Store> store_;
    WayText way_;
    SaveMark save_;
    std::vector<std::string> rules_;  // the lines of its rules
    std::optional<std::string> humanName_;  // the file's own word of the player, as its first game began
    Checkpoint start_;
    h3::Random shown_;
    h3::ui::ScreenLayout playedAt_;  // the segment's size
    std::unique_ptr<Panel> panel_;
    std::unique_ptr<Watcher> watcher_;

    int segment_ = 0, step_ = 0;  // the next one
    int typed_ = -1;
    bool double_ = false;
    int battleWindows_ = -1;
    bool started_ = false;  // the segment's settings are in force
    bool loadAgain_ = false, shownOnce_ = false;
    bool goesOn_ = false;  // the save to load is where the last step led to
    bool leaveGame_ = false;  // the game's loop is to be left for loadAgain_
    // Where the last run began: the day, the player, the battle (counted), its round.
    struct Stand {
        int day = 0, player = 0, battle = 0, round = -1;
    } from_;
    Stand Now() const;
    int battles_ = 0;
    std::map<int, std::vector<std::shared_ptr<const Fight>>> fights_;  // of a battle, by the step it begins at; by the step
    std::vector<std::shared_ptr<const Fight>> maps_;  // by the step
    std::shared_ptr<const Fight> toPut_;            // the map the game's loop is left for
    uint32_t mapKeptAt_ = 0, fightKeptAt_ = 0;
    // Looking ahead unseen while the viewer looks at the picture (scout.cpp).
    enum class Scout { kNone, kLeaves, kGoes, kComesBack };
    Scout scouting_ = Scout::kNone;
    std::shared_ptr<const Fight> scoutFrom_;
    std::set<int> scouted_;  // steps
    uint32_t scoutAt_ = 0, handAt_ = 0, handBack_ = 0;  // handBack_: it moved while the game was away
    int metAt_ = -1;  // the pause where it did
    intptr_t handLay_ = -1;
    bool scoutEnds_ = false;
    struct Hand {
        unsigned msg;
        uintptr_t wp;
        intptr_t lp;
    };
    std::vector<Hand> scoutInput_;
    void DrawOwedMap();
    void KeepTheme();
    // From the order to go elsewhere until the picture of that place is whole nothing is shown: neither the place left, drawn once more, nor what lies between.
    std::optional<Platform::Hold> hold_;
    void GoUnseen(Until what);  // the picture stays meanwhile
    void KeepPicture();
    void ShowWhole();
    void IsThere(bool goOn);
    void LetGo();  // of the picture that was held while something was on its way
    EntryPlace reached_{-1};  // where the last jump led to, and the place of the play there
    std::pair<int, int> reachedAt_{-1, -1};
    uint32_t restSince_ = 0;
    double CostOfPlace(int step, int turn) const;
    const Entry* RowToScout() const;
    bool Scouts();
    void ScoutBack();
    void ScoutIsBack();
    bool ScoutArrived();
    bool ScoutLost();
    bool HandMoved(unsigned msg, uintptr_t wp, intptr_t lp);
    bool CommandDue() const;
    bool TrialUntouched() const;
    void AfterQuietTrial(std::function<void()> then);
    std::map<int, float> costs_;  // ms, of each step played ahead
    int costOf_ = -1;
    uint64_t costWas_ = 0;
    int fightsOf_ = -1;  // the battle that goes on; -1: none
    int heardFight_ = -1;  // the one shown before the way ahead began
    bool putBattle_ = false, putAnyway_ = false;  // anyway: the game there now is a trial's
    bool inBattle_ = false;
    bool playing_ = false, ended_ = false, detached_ = false, inWait_ = false, leaving_ = false;
    // closing_: to be asked at the next pump; asking_: it is asked now, and all else stands still.
    bool closing_ = false, closingAll_ = false, closingLoads_ = false, asking_ = false, handedOver_ = false;
    std::string answer_, answerPicture_;  // the tests': how it is answered, a picture of it
    Mode mode_ = Mode::kShow;
    Until until_ = Until::kEnd;
    int untilStep_ = 0, untilTurn_ = 0, untilPart_ = 0, untilAction_ = 0;
    int beginsAt_ = -1;  // a jump to what the day began with (EntryPlace::kBegins): that is marked while the game waits for this step
    void SetGoal(const EntryPlace& at) {
        until_ = Until::kStep, untilStep_ = at.step, untilTurn_ = at.turn, untilPart_ = std::max(at.part, 0), untilAction_ = at.action;
    }
    // The step whose input leads there: an action comes after it, not before the next one.
    int GoalInput() const { return untilStep_ - (untilAction_ && untilTurn_ == Entry::kGoesOn ? 1 : 0); }
    void StandAtAction();
    void SayAction(const std::string& what) const;
    EntryPlace toldAction_;  // the battle's action told last
    bool atAction_ = false;  // it stands right before it
    bool sums_ = false;      // each action is written into the log, with the battle's sum
    int turnsBegun_ = 0;  // of the next step's turns
    // The clock.
    double inputAt_ = 0;  // when the last input was given
    double now_ = 0;
    uint32_t lastReal_ = 0;
    uint64_t reads_ = 0;
    uint64_t waited_ = 0;  // pumps of an idle loop at another place than the next step's
    std::string waitedAt_;
    double readyAt_ = -1;  // the game's time when the next step's place was reached
    int fromX_ = -1, fromY_ = 0;  // where the last click was; -1: not known since a load or on a new screen (PointerBefore)
    void PointerBefore();
    Trouble trouble_ = Trouble::kNone;
    std::string troubleText_;
    bool differed_ = false;
    bool sinceLoad_ = true;       // no step since the load: the checkpoint is being proved
    std::vector<Entry> entries_;  // sorted: the index's as far as it got, then what was seen here
    mutable Days days_;
    mutable uint32_t daysOf_ = 0;
    uint32_t changes_ = 1;
    void Told(const Entry& e);
    void Keep(const Entry& e);  // in the list
    struct Standing {
        std::tuple<uint32_t, int, int, bool, int> at{0, -1, -1, false, 0};
        int entry = -1;
        int shown = -1;  // the answer before, and its step and changes_
        std::pair<int, uint32_t> shownAt{INT_MAX, 0};
    };
    mutable Standing standing_[2];  // Current's last answers: without a battle's actions, with them
    int ActionNow(int last) const;
    int Doing(int current) const;  // of several things of one turn: the one that is done now
    std::optional<Entry> doing_;   // the last thing told
    EntryPlace toldPlace_;         // where, and how many of them
    bool arrives_ = false;         // it is the one jumped to
    std::vector<Checkpoint> kept_;
    std::vector<std::string> bad_;  // checkpoints that did not bring their state back
    bool indexReady_ = false;
    int indexTo_ = -1;  // the last place it tells of (Entry::Order)
    void* indexer_ = nullptr;
    bool ownIndexer_ = false;  // started by us: for our way
    uint32_t indexLooked_ = 0;
    std::vector<uint32_t> wayHashes_;  // WayHashes
    // Of the copy that makes the index: it as it is written, the file, the memory the watcher begins with.
    IndexFile index_;
    std::unique_ptr<std::ofstream> indexOut_;
    std::string memory_;
    int64_t indexSize_ = -1;  // of the file as it was read last
    int olderTo_ = -1;        // as indexTo_, of another build's index
    int indexedStep_ = 0;
    std::unique_ptr<NextCopy> child_;
    int childStep_ = 0, childTarget_ = 0;
    int jumpFrom_ = 0;
    uint32_t aheadSince_ = 0, plateAt_ = 0;
    bool told_ = false;    // something happened since the run began
    uint32_t toldAt_ = 0;  // the other window was told how far we are
    std::vector<Comment> comments_;
    std::vector<std::string> commands_;
    size_t commandAt_ = 0;
    uint32_t commandUntil_ = 0, placeSince_ = 0, placePressed_ = 0;
    bool AtPlace(bool own) const;
    void PressKey(int key);
    static constexpr uint32_t kCommandAgain = 200;
    int checkpointDay_ = 0;
    struct View {
        int x = 0, y = 0, z = 0;
    };
    struct Under {  // what a hero stands on: hero +0x07 to +0x14
        uint32_t position = 0;
        int32_t type = 0;
        uint8_t flag = 0;
        uint32_t setup = 0;
    };
    std::vector<Under> under_;                       // the heroes' as the saved game has it
    int32_t selectedHero_ = -1, selectedTown_ = -1;  // the current player's in the saved game
    View restView_;                     // the map's, once it was shown whole
    uint64_t HashApart();               // the game's sum without what looking round leaves: who is selected, whether he stands on his cell
    std::optional<View> viewWas_;       // the game's own, while the camera is moved
    bool goOn_ = false;                 // plays on when it is where it was sent
    std::function<void()> nextJump_;    // asked for while the state of the one before was still being put there: the last one counts
    bool pauseNext_ = false;            // stands at the next place the game waits at
    // A look: windows of the viewer's own (looking_), or the game's by a right click (passing_).
    bool looking_ = false, passing_ = false, closeLook_ = false, rightDown_ = false;
    std::string passedAt_;
    std::unique_ptr<h3::play::GameState> keptState_;
    uint64_t keptHash_ = 0;
    std::function<void()> afterLook_;
    uint32_t escapedAt_ = 0, scrolledAt_ = 0;
    int clickedHero_ = -1, clickedTown_ = -1;
    int mouseX_ = -1, mouseY_ = -1;
    struct Trial;
    std::shared_ptr<Trial> trial_;
    bool dirty_ = false, battleGone_ = false;  // what is left is no recorded game: back even to where it stands; nor is its battle there
    std::function<void()> afterArrive_;
    bool busy_ = false;  // our own redraws read the messages as well: nothing begins inside them
    void Monkey();
    std::mt19937 monkey_;
    int monkeyLeft_ = 0;
    uint32_t monkeyAt_ = 0;
    bool monkeyRight_ = false;
    bool CanTry() const;
    void BeginTrial();
    void AtTrial();
    bool PutViewBack();
    bool WithRecordedView(const std::function<void()>& run);
    struct Selected {
        int hero = -1, town = -1;
    };
    Selected ComingOne() const;
    bool OtherSelected() const;  // than the one of what comes
    void ChooseComing();  // selected in the trial's game
    void KeepRecorded();
    void PutRecorded();
    const h3::play::GameState& RecordedGame() const;  // in a trial: as it was before another was selected
    std::optional<View> RecordedView() const;          // the map's, before the viewer moved it
    void HearChosen();
    bool TrialUndone();
    void EndTrial();
    void TrialOver();  // the trial's game itself has ended
    bool AfterTrial(std::function<void()> then, bool jumps = false);
    bool NotInTrial(const char* why);  // true: refused, and said
    void LookAfterIndex();
    bool into_ = false;      // a jump to a battle of another player's turn goes into it, not before it
    bool atBattle_ = false;  // stands before one
    bool covered_ = false;  // a load within the recording: the last picture stays
    int comingAt_ = -1;  // the entry whose picture is shown
};

std::string LogName(const PlayOptions& o);

// about.txt in a recording: what the agent says of it, "key: words" lines in UTF-8 (title, result, why, ask; "main:
// yes" is the game's own line, which the list has first). Words without a key are the result.
struct About {
    std::string title, result, why, ask;  // UTF-8
    bool main = false;
    std::string Words() const;  // all but the title, for the reader, in the game's letters
};
About ReadAbout(const std::string& folder);


}  // namespace app::replay
