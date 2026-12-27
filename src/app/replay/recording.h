#pragma once
// A recording of a game read back (re/notes/paragon-replay.md has the format; app/recorder.h writes it): its folder's
// line.txt with the segments, their steps, and attempts.txt with what a load dropped. No Windows, no game: only text.
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace app::replay {

// Words at the end of an "in" line. kOwnInput: on a row or in a window that only the mod version has, not for the original.
// kPlainPlace: the window stands otherwise in ours, the place is the original's.
constexpr const char* kOwnInput = " own";
constexpr const char* kPlainPlace = " plain";
constexpr const char* kDoubleClick = " double";  // the game took the click for the second of a double one
constexpr const char* kOldTownWord = "old-town-end";  // in the "made" line
struct Input {
    enum Kind { kNone, kClick, kRightClick, kDrag, kKey } kind = kNone;
    int x = 0, y = 0;    // where; a drag's start
    int x2 = 0, y2 = 0;  // a drag's end
    int scan = 0, qualifiers = 0;
    bool plain = false;  // kPlainPlace
    bool isDouble = false;  // kDoubleClick; an older recording does not say it
    int character = -1;  // what the key typed by the keyboard's layout; 0: nothing; -1: not told (an older recording, or nothing asked)
};

// A player's turn begins; a computer's may have its state as a saved game.
struct Turn {
    int day = 0, player = 0;
    bool human = false;
    uint32_t rng = 0;
    bool hasState = false;
    uint64_t state = 0;
    std::string file;
};

// One thing the player did: the place where the game waited, the state it had there, the input.
struct Step {
    std::string place;  // WaitPlace::Text
    // Its letter: M the map, T a town, B a move in a battle, S its spell waiting for a target, A an auto combat, W a window.
    char kind = 0;
    int windows = 0;
    int a = 0, b = 0, c = 0;  // M: the day and the player; B, A: the round, the side, the stack
    uint32_t rng = 0, skip = 0;
    bool hasState = false;
    uint64_t state = 0;
    // The map's view (its origin and level), when the recording says it.
    bool hasView = false;
    int viewX = 0, viewY = 0, viewZ = 0;
    Input input;
    std::vector<Turn> turns;  // begun since the step before
    // Settings changed since the step before: configStruct's words, "option=value" of the mods.
    std::vector<std::pair<int, int32_t>> config;
    std::vector<std::string> options;
    std::vector<std::pair<int, uint32_t>> heroes;  // the heroes' aggressiveness (app/recorder.h HeroTempers)
    std::vector<std::pair<int, std::string>> worths;  // app/recorder.h HeroWorths
    // The remarks that came before it: what was ordered, why, the plan (NoteKind).
    std::vector<std::string> notes;
    std::vector<std::string> cheats;  // the codes used since the step before
    std::string stateFile;  // a state that stands before it, as a saved game
    int line = 0;           // in the segment's file, from 1
    // In the recording's file (store.h): its block, the number in it.
    uint32_t block = 0, inBlock = 0;
};

struct Segment {
    std::string file;  // seg_NNNN.txt
    std::string save;  // the saved game it starts from, in the recording's folder
    std::string
        options;  // the mods' settings it was played with ("option=value" lines), in the folder; empty: not said
    bool loaded = false;  // the player loaded `save`: the segment does not go on from the one before
    // Who recorded it ("made"): the rule of its state sums and the build; 0 and empty: an older recording does not say it.
    int sums = 0;
    std::string build;
    bool oldTownEnd = false;  // made anew (remake.h) from a recording of the builds before 2026-12-26, which left a town otherwise
    int width = 0, height = 0;
    std::vector<std::pair<int, int32_t>> config;  // configStruct's words
    std::vector<uint32_t> heroes;  // the aggressiveness of each; empty: an older recording does not say it
    std::vector<std::pair<int, std::string>> worths;  // app/recorder.h HeroWorths
    std::vector<Step> steps;
    struct Save {
        std::string file;
        int step = 0;   // written before this one
        int turns = 0;  // after so many of the turns that begin before that step
    };
    std::vector<Save> saves;         // the automatic ones on the way
    std::vector<std::string> notes;  // after the last step
    std::vector<Turn> turns;
    std::string end;  // the saved game it ends with
};

// What a load threw away: played from `save` on, in a line of its own.
struct Attempt {
    std::string why;
    Segment segment;
};

struct Recording {
    std::string folder;
    std::vector<Segment> segments;
    std::vector<Attempt> attempts;
    int Steps() const;
    // A step's number in the whole line, and back.
    int Number(int segment, int step) const;
    std::pair<int, int> Of(int number) const;
};

// Among a recording's words of configStruct, past its end: the cheat nwczion is on (App::buildAllBuildings), which no saved game has.
inline constexpr int kBuildAllWord = 1000;
// The cheat nwczion before this step of a way through a recording. No saved game has it: a jump puts it back.
bool BuildsAll(const std::vector<Segment>& line, int segment, int step);
bool ParseSegment(const std::string& text, const std::string& file, Segment& out, std::string* error);
std::vector<Attempt> ParseAttempts(const std::string& text, const std::vector<Segment>& line);
bool LoadRecording(const std::string& folder, Recording& out, std::string* error);
// A place in a battle by its letter.
inline bool InBattle(char kind) { return kind == 'B' || kind == 'S' || kind == 'A'; }
bool IsRecording(const std::string& folder);

// The remarks an agent leaves (Recorder::Action, Recorder::Note): "do <the order>", "why <the reason>", "plan <its
// thoughts>"; any other text.
constexpr const char* kNotRecorded = "not recorded: ";  // "<what>, day N, hero N": the player did what no input repeats

enum class NoteKind { kOrder, kReason, kPlan, kRemark };
std::pair<NoteKind, std::string> SplitNote(const std::string& note);

}  // namespace app::replay
