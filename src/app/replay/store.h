#pragma once
// The recording's file: blocks appended one after another, the tree of saves they make, cleaning and export
// (re/notes/replay-format.md). No game in it: the recorder and the viewer give and take lines and states.
#include <array>
#include <cstdint>
#include <cstdio>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "app/replay/packing.h"

namespace app::replay {

enum class BlockType : uint8_t {
    kGame = 1,
    kSteps = 2,
    kSnapshot = 3,
    kSave = 4,
    kComment = 5,
    kRules = 6,
    kModState = 7,
    kEnd = 8,
    kView = 9,
};
enum StepsFlag : uint16_t { kHasCheat = 1, kHasBattle = 2, kHasOption = 4 };
enum SaveFlag : uint16_t { kAutomatic = 1 };  // written by the game itself, not by the player's window

struct Block {
    BlockType type = BlockType::kGame;
    uint8_t packing = 0;  // 0 as is, 1 deflate
    uint16_t flags = 0;
    uint32_t id = 0;
    uint32_t after = 0;  // the block of steps it follows; 0: the start
    uint32_t base = 0;   // a snapshot's: the one it is the difference to
    uint32_t steps = 0;  // a block of steps: how many
    uint32_t day = 0;
    uint32_t packed = 0, raw = 0;  // the contents' sizes
    uint64_t at = 0;               // where the contents are in the file
};

using GameId = std::array<uint8_t, 16>;

// A saved game written on the way.
struct SaveMark {
    uint32_t id = 0, after = 0;  // its block; the steps it follows
    uint32_t day = 0;
    uint64_t hash = 0, size = 0;  // of the .GM1's bytes
    int64_t time = 0;             // when it was written, seconds since 1970
    bool automatic = false;
    std::string name;
};

struct Comment {
    uint32_t block = 0;  // of steps
    uint32_t step = 0;   // in it, from 0
    std::string author, text;
};

// A state and what holds there: the bytes of a .GM1 unpacked, and lines of settings.
struct Snapshot {
    Bytes game;
    std::vector<std::string> lines;
};

class Store {
public:
    Store() = default;
    ~Store() { Close(); }
    Store(const Store&) = delete;
    Store& operator=(const Store&) = delete;

    // A new file (never over an existing one), or an existing one to read, or to write on: then no other program can write to it, and a
    // broken end is cut off. false: `Error` says why.
    bool Create(const std::string& path, const GameId& game);
    bool Open(const std::string& path, bool write);
    // Kept aside: the new file is not made yet, or what is appended from now on is not written; all of it stands as if it were. Commit
    // writes it (a new file whose name is taken meanwhile gets a number); closed before that, nothing of it stays.
    bool CreateHeld(const std::string& path, const GameId& game);
    void Hold();
    bool Holding() const { return holding_; }
    bool HasFile() const { return file_ != nullptr; }
    bool HeldBlock(uint32_t id) const;
    bool Commit();
    void Close();  // what is held is dropped
    bool IsOpen() const { return file_ || holding_; }
    bool Writing() const { return writing_; }
    const std::string& Path() const { return path_; }
    const std::string& Error() const { return error_; }
    const GameId& Game() const { return game_; }
    // Bytes that no block explains: a broken place in the middle or at the end.
    uint64_t Damaged() const { return damaged_; }
    uint64_t Size() const { return end_; }

    const std::vector<Block>& Blocks() const { return blocks_; }
    const Block* Find(uint32_t id) const;
    bool Contents(const Block& b, Bytes& out) const;

    // Writes a block at the end; its id, 0: not written (the disk is full, or the file is open for reading).
    uint32_t Append(Block b, const Bytes& contents);

    uint32_t AppendSteps(uint32_t after, const std::vector<std::string>& lines, uint32_t day, uint32_t id = 0);  // `id`: a copy keeps its own
    // The state after the steps of `after`: a difference where one is worth it. The same as the last one there: that one's id.
    uint32_t AppendSnapshot(uint32_t after, const Snapshot& s, uint32_t day, uint32_t id = 0);  // `id`: a copy keeps its own
    uint32_t AppendSave(const SaveMark& s);
    uint32_t AppendComment(const Comment& c);
    uint32_t AppendText(BlockType type, uint32_t after, const std::vector<std::string>& lines);

    bool Steps(const Block& b, std::vector<std::string>& lines) const;
    bool ReadSnapshot(uint32_t id, Snapshot& out) const;
    bool Text(const Block& b, std::vector<std::string>& lines) const;
    std::vector<SaveMark> Saves() const;
    std::vector<Comment> Comments() const;  // those that stand
    // The latest save with these bytes; nullptr id 0: none.
    SaveMark FindSave(uint64_t hash, uint64_t size) const;

    // The blocks of steps from the start to `last`, in their order. false: a piece is missing.
    bool Way(uint32_t last, std::vector<uint32_t>& ids) const;

private:
    bool Fail(const std::string& why);
    bool ReadHeaders();
    bool ReadAt(uint64_t at, void* p, size_t n) const;
    bool RawSnapshot(uint32_t id, Bytes& out, int depth) const;

    std::string path_, error_;
    std::FILE* file_ = nullptr;
    bool writing_ = false;
    bool holding_ = false;
    Bytes held_;              // the file's end that is not written, from there on
    uint64_t heldFrom_ = 0;
    GameId game_{};
    uint64_t end_ = 0, damaged_ = 0;
    uint32_t nextId_ = 1;
    std::vector<Block> blocks_;
    std::map<uint32_t, size_t> byId_;
    // The bases last unpacked: a full one and a difference to it.
    struct Kept {
        uint32_t id = 0;
        Bytes bytes;
    };
    mutable std::array<Kept, 2> kept_;
    uint32_t full_ = 0, middle_ = 0, last_ = 0;  // the snapshots new ones are made against; the last one written
    uint32_t lastAfter_ = 0;
    uint64_t lastHash_ = 0;
};

GameId NewGameId();

// The places the kept blocks `steps` go on from. A save there is a step of the way, chosen or not: it changes the game (its
// name, the hero put down on the map), and a load after it goes back to it.
std::set<uint32_t> Passed(const Store& s, const std::set<uint32_t>& steps);
// What cleaning leaves: the ways to `saves` (their blocks' ids) and all that belongs to them. Written to `to`, a new file.
// `tip`: a block of steps whose way stays too, saved or not (a game goes on from it).
bool CopyWays(const Store& from, const std::vector<uint32_t>& saves, const std::string& to, std::string* error, uint32_t tip = 0);
// The same in place: a new file beside it takes its place when it is whole.
bool KeepWays(const std::string& path, const std::vector<uint32_t>& saves, std::string* error, uint32_t tip = 0);
// The ends of the tree: the saves no other save's way goes through.
struct Branch {
    SaveMark save;
    uint32_t steps = 0;  // from the start to it
    uint64_t own = 0;    // the bytes of the file that go with it
    bool current = false;  // the game goes on from here
};
std::vector<Branch> Branches(const Store& s, uint32_t tip = 0);
// The saves that are left without those: false and `error` when one of them is no end, or the game goes on from it.
bool Without(const Store& s, const std::vector<uint32_t>& branches, uint32_t tip, std::vector<uint32_t>& left, std::string* error);
uint64_t FreedBy(const Store& s, const std::vector<uint32_t>& kept, uint32_t tip);  // about so many bytes
// What no save needs is taken out. A game that ended and one without saves stay as they are.
bool Clean(const std::string& path, std::string* error);
// Every sum, every snapshot, every way. false: `error` names the first thing broken.
bool Check(const Store& s, std::string* error);

}  // namespace app::replay
