#pragma once
// The computer player's guess of the grail's position from its puzzle map (playerData::guessGrailLocation). Reference
// is the original English GOG exe (ENG HD addresses in parentheses; RUS not checked); ported from homm3-decomp's
// source (src/puzzlewindow.cpp, game.cpp), checked against the instructions and Diff_AiPuzzleGuess:
//  - playerData::guessGrailLocation 0x4bae50 (0x4bab10): aiAttemptPuzzleGuess 0x52c9b0 (0x52ce90) with the inlined
//    markAIPuzzle (Bitmap816::mark_puzzle 0x52c8b0 (0x52cd90) of every piece still on the board) and
//    createAIPuzzleMap, type_AI_puzzle_tile::type_AI_puzzle_tile(cell, point) 0x52c770 (0x52cc50), matchPuzzle
//    0x52cf10 (0x52d3f0) with the inlined checkMatch;
//  - game::setupPuzzlePieces 0x4baf00 (0x4babc0), game::getPuzzleOrigin 0x4cea70 (0x4ce730), getMapExtra 0x4f79b0
//    (0x4f8040), NewmapCell::isDiggable (h3/map/newmap_gates_grail.h).
#include <array>
#include <bitset>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "h3/core/random.h"
#include "h3/game/game_ids.h"
#include "h3/map/newmap.h"
#include "h3/res/exe_image.h"

namespace h3::adv {

constexpr int kPuzzleCount = 9, kPuzzlePieces = 48;

// The exe's puzzle tables (ENG HD addresses; Rus() for RUS).
struct PuzzleExeData {
    uint32_t order = 0x681fb4;        // i16[9][48]: g_puzzlePieceOrder, the order the pieces leave the board
    uint32_t coordinates = 0x6818f4;  // {i16 x[48], y[48]}[9]: g_puzzleCoordinates, each piece's place
    uint32_t thresholds = 0x682318;   // double[5]: g_puzzleGuessThreshold by difficulty (1.1, 0.5, 0.25, 0, 0)
    static PuzzleExeData Rus() { return {0x680fbc, 0x6808fc, 0x681320}; }
};

// One piece's image (Bitmap816 / H3LoadedPcx: width +0x24, height +0x28, scanline +0x2c, pixels +0x30).
struct PuzzlePiece {
    int32_t width = 0, height = 0, scanline = 0;
    std::vector<uint8_t> pixels;
};

struct PuzzleTables {
    std::array<std::array<int16_t, kPuzzlePieces>, kPuzzleCount> order{};
    std::array<std::array<int16_t, kPuzzlePieces>, kPuzzleCount> x{}, y{};
    std::array<double, 5> thresholds{};
    // "puz" + {cas, ram, tow, inf, nec, dun, str, for, Ele} + the piece number (two digits) + ".pcx".
    std::array<std::array<PuzzlePiece, kPuzzlePieces>, kPuzzleCount> pieces;
};

// The tables from the exe (the pieces are loaded by the caller: PuzzlePieceName). false: the exe does not hold them.
bool LoadPuzzleTables(const res::ExeImage& exe, const PuzzleExeData& data, PuzzleTables& out);
// The resource name of a piece (getPuzzleBitmap): "puz%s%02d.pcx".
std::string PuzzlePieceName(int puzzle, int piece);

// What the guess reads and writes besides the game.
struct PuzzleWorld {
    const PuzzleTables* tables = nullptr;
    std::array<int8_t, kPuzzlePieces> obeliskVisits{};  // game+0x4e3e9: per obelisk, the players who visited (bits)
    std::array<int8_t, game::kPlayerCount> extraPieces{};                // playerData +0x38: pieces won (the seer huts' rewards)
    std::bitset<kPuzzlePieces>* removed = nullptr;     // g_puzzlePiecesRemoved 0x6976e8 (ENG 0x697738), written
    uint32_t* lastSeed = nullptr;                       // sRand's seed (written)
};

// game::setupPuzzlePieces(player, countOnly): the pieces off the board — the player's obelisks, plus the other
// obelisks' 48 − count pieces times (p² + p) / 2 of the share p found (floats), all 48 when every obelisk was found,
// plus the player's extra pieces, at most 48, none without obelisks. Unless countOnly the board is set: all 48 off,
// or sRand(player · 424909 + 423869) and for each piece off a walk from 0 by Range(1, 5) over the removed ones (at 47
// or past: the Range(1, 47 − i)-th piece still on, 47 if none). nullopt: a player outside 0..7.
std::optional<int32_t> SetupPuzzlePieces(int32_t player, bool countOnly, const map::NewMapGame& g, PuzzleWorld& w,
                                         Random& rng);
// game::getPuzzleOrigin GOG 0x4cea70 (ENG 0x4ce730): the grail - (9, 8) shifted by Range(-2, 2) twice after
// sRand(grail y * 81901 + x * 67843 + 79451) (sRand's seed into *lastSeed); viewPuzzle calls it with obelisks on the
// map (its board drawing). The packed point.
uint32_t PuzzleOrigin(const map::NewMapGame& g, Random& rng, uint32_t* lastSeed);

// aiAttemptPuzzleGuess(player): the packed point the AI guesses (−1, −1, −1 when it does not): with enough of the
// puzzle uncovered for the difficulty, a grail, and the pieces set, the visible 19×17 window (the pieces' 32-pixel
// blocks with a pixel cover their tiles) around the puzzle's origin (the grail − (9, 8) shifted by Range(−2, 2)
// twice after sRand(y · 81901 + x · 67843 + 79451)) is matched against every position of the map the player has
// seen (object type and offset, terrain, river, road, diggable; the first visible tile's window clipped — the bottom by
// the map WIDTH); the best match (more than two near ties: none) gives the grail's estimate, then within ±2 of it a
// diggable tile of the puzzle with the grail, else the nearest diggable cell outside the puzzle's tiles. nullopt: not
// reproduced (a puzzle type past 8, a cell, an object or a template past the lists, isDiggable's refusals, a piece
// image missing).
std::optional<uint32_t> AiAttemptPuzzleGuess(int32_t player, const map::NewMapGame& g, PuzzleWorld& w, Random& rng);

}  // namespace h3::adv
