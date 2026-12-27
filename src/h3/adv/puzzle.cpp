#include "h3/adv/puzzle.h"

#include <cstdio>
#include <cstdlib>

#include "h3/map/newmap_gates_grail.h"
#include "h3/mod/options.h"
#include "h3/ui/layout.h"

namespace h3::adv {

namespace {

using map::MapCell;

// A 10-bit (4-bit) bit-field of type_point after an assignment: the low bits, sign-extended.
int32_t F10(int32_t v) { return int32_t(uint32_t(v) << 22) >> 22; }
int32_t F4(int32_t v) { return int32_t(uint32_t(v) << 28) >> 28; }

struct Point {
    int32_t x = -1, y = -1, z = -1;
};
uint32_t Pack(const Point& p) {
    return (uint32_t(p.x) & 0x3ff) | (uint32_t(p.y) & 0x3ff) << 16 | (uint32_t(p.z) & 0xf) << 26;
}
constexpr uint32_t kNoPoint = 0x3ff | 0x3ffu << 16 | 0xfu << 26;

// type_AI_puzzle_tile (0x10): the fields the guess compares and reads.
struct Tile {
    int32_t objectType = 0;  // 10 bits
    uint8_t objectXY = 0xff; // two 4-bit offsets
    int32_t terrain = -1;    // 5 bits, signed
    uint8_t riverRoad = 0;   // two 4-bit fields
    bool diggable = true;
    bool hasGrail = false;
    bool visible = false;
    bool operator==(const Tile& o) const {
        return objectType == o.objectType && objectXY == o.objectXY && (terrain & 0x1f) == (o.terrain & 0x1f) &&
               riverRoad == o.riverRoad && diggable == o.diggable;
    }
};

using Board = std::array<std::array<Tile, 17>, 19>;  // [column][row]

struct Guess {
    const map::NewMapGame& g;
    PuzzleWorld& w;
    Random& rng;
    bool bad = false;

    int32_t W() const { return g.map.scenario.mapWidth; }
    int32_t H() const { return g.map.scenario.mapHeight; }
    // type_point::isValid.
    bool Valid(const Point& p) const { return p.x >= 0 && p.x < W() && p.y >= 0 && p.y < H(); }
    const MapCell* Cell(const Point& p) {
        const map::MapBody& b = g.map.map.body;
        const int64_t i = (int64_t(p.z) * b.size + p.y) * b.size + p.x;
        if (i < 0 || uint64_t(i) >= b.cells.size()) {
            bad = true;
            return nullptr;
        }
        return &b.cells[size_t(i)];
    }
    // getMapExtra: the cell's vision word by the global map size.
    uint16_t Vision(const Point& p) {
        // Inlined here: getMapExtra GOG 0x4f79b0 (the vision word by the global map size)
        const map::MapBody& b = g.map.map.body;
        const int64_t i = (int64_t(H()) * p.z + p.y) * W() + p.x;
        if (i < 0 || 2 * i + 1 >= int64_t(b.tileVision.size())) {
            bad = true;
            return 0;
        }
        return uint16_t(b.tileVision[size_t(2 * i)] | b.tileVision[size_t(2 * i + 1)] << 8);
    }
    std::optional<bool> Diggable(const MapCell& c) const {
        map::DigContext dc;
        dc.objects = &g.map.map.objects;
        dc.heroes = &g.heroes;
        const int d = map::IsDiggable(c, dc);
        if (d < 0) return std::nullopt;
        return d != 0;
    }
    // type_AI_puzzle_tile::type_AI_puzzle_tile(cell, point) GOG 0x52c770.
    std::optional<Tile> MakeTile(const MapCell& c, const Point& p) const {
        Tile t;
        t.visible = true;
        t.terrain = c.terrain & 0x1f;
        t.riverRoad = uint8_t((c.river & 0xf) | (c.road & 0xf) << 4);
        const std::optional<bool> d = Diggable(c);
        if (!d) return std::nullopt;
        t.diggable = *d;
        t.hasGrail = p.x == g.grail.x && p.y == g.grail.y && p.z == int32_t(g.grail.z);
        const int32_t index = mod::ObjectIndex(c.drawnObject);  // SoD_SP: 0x52cd26..0x52cd36
        if (index >= 0) {
            const map::MapObjects& o = g.map.map.objects;
            if (size_t(index) >= o.objects.size()) return std::nullopt;
            const map::MapObject& object = o.objects[size_t(index)];
            if (object.templateIndex >= o.templates.size()) return std::nullopt;
            // Inlined here: CObject::getObjectTypePtr GOG 0x4fec10 (CObject::getType's template).
            t.objectType = int32_t(uint32_t(o.templates[object.templateIndex].type) << 22) >> 22;
            t.objectXY = uint8_t(((object.x - p.x) & 0xf) | ((object.y - p.y) & 0xf) << 4);
        }
        return t;
    }

    // markAIPuzzle with the pieces off the board already set: the 19×17 blocks a piece still covers are not visible.
    bool Mark(int puzzle, std::array<uint8_t, 17 * 19>& visible) const {
        visible.fill(1);
        const PuzzleTables& t = *w.tables;
        for (int i = 0; i < kPuzzlePieces; ++i) {
            if ((*w.removed)[size_t(i)]) continue;
            const int piece = t.order[size_t(puzzle)][size_t(i)];
            if (piece < 0 || piece >= kPuzzlePieces) return false;
            // by design: ResourceManager::GetBitmap816 GOG 0x55a800 (getPuzzleBitmap's) - the pieces come loaded in
            // PuzzleTables::pieces (res::LoadPcx8 by the caller); dispose is the resource cache's.
            const PuzzlePiece& b = t.pieces[size_t(puzzle)][size_t(piece)];
            if (b.pixels.empty()) return false;
            // Inlined here: Bitmap816::mark_puzzle GOG 0x52c8b0 (visible, x − 8, y − 8).
            int32_t destX = t.x[size_t(puzzle)][size_t(piece)] - 8, destY = t.y[size_t(puzzle)][size_t(piece)] - 8;
            const int32_t offsetX = (-16 - destX) & 31, offsetY = (-16 - destY) & 31;
            int32_t width = b.width - offsetX, height = b.height - offsetY;
            destX += offsetX;
            destY += offsetY;
            if (destX + width > 608) width = 608 - destX;
            if (destY + height > 544) height = 544 - destY;
            if (width <= 0 || height <= 0) continue;
            int64_t source = int64_t(b.scanline) * offsetY + offsetX;
            int64_t row = int64_t(destY / 32) * 19 + destX / 32;
            for (int32_t y = 0; y < height; y += 32) {
                int64_t s = source, d = row;
                for (int32_t x = 0; x < width; x += 32) {
                    if (s < 0 || uint64_t(s) >= b.pixels.size() || d < 0 || d >= int64_t(visible.size())) return false;
                    if (b.pixels[size_t(s)]) visible[size_t(d)] = 0;
                    s += 32;
                    ++d;
                }
                row += 19;
                source += int64_t(b.scanline) * 32;
            }
        }
        return true;
    }

    // checkMatch(player, firstX, firstY, origin, board): the visible tiles from row firstY on, at their place relative
    // to origin, against the map cells the player has seen; 0 at the first that differs.
    std::optional<int32_t> CheckMatch(int32_t player, int32_t firstX, int32_t firstY, Point origin, const Board& board) {
        origin.x = F10(origin.x - firstX);
        origin.y = F10(origin.y - firstY);
        const uint32_t mask = 1u << player;
        int32_t matches = 0;
        Point p;
        p.z = origin.z;
        for (int32_t y = firstY; y < 17; ++y) {
            p.y = F10(origin.y + y);
            for (int32_t x = 0; x < 19; ++x) {
                p.x = F10(origin.x + x);
                if (!Valid(p)) continue;  // Inlined here: type_point::isValid GOG 0x4b1330
                const Tile& t = board[size_t(x)][size_t(y)];
                if (!t.visible) continue;
                if (!(Vision(p) & mask)) continue;
                const MapCell* c = Cell(p);
                if (!c) return std::nullopt;
                const std::optional<Tile> here = MakeTile(*c, p);
                if (!here) return std::nullopt;
                if (!(t == *here)) return 0;
                ++matches;
            }
        }
        if (bad) return std::nullopt;
        return matches;
    }

    // matchPuzzle GOG 0x52cf10 (player, board). HD.UI.HiRezCore writes its view's centre cell into the two constants of
    // the result (ENG 0x52d882, 0x52d89f) and of getPuzzleOrigin (AiAttemptPuzzleGuess), not into the search
    // rectangle's; the layout's centre is (9, 8), the original's, without HD's interface and at 800x600.
    std::optional<uint32_t> Match(int32_t player, const Board& board) {
        bool found = false;
        int32_t firstX = 0, firstY = 0;
        int32_t left = 19, right = 0, top = 17, bottom = 0;
        for (int32_t x = 0; x < 19; ++x)
            for (int32_t y = 0; y < 17; ++y) {
                if (!board[size_t(x)][size_t(y)].visible) continue;
                if (!found) {
                    firstX = x;
                    firstY = y;
                    found = true;
                }
                left = std::min(left, x);
                right = std::max(right, x + 1);
                top = std::min(top, y);
                bottom = std::max(bottom, y + 1);
            }
        if (!found) return kNoPoint;
        const int32_t width = W(), height = H();
        const int32_t rectLeft = std::max(std::max(firstX - 9, firstX - left), 0);
        const int32_t rectRight = std::min(std::min(width + firstX - 9, width - right + firstX), width);
        const int32_t rectTop = std::max(std::max(firstY - 8, firstY - top), 0);
        const int32_t rectBottom = std::min(std::min(height + firstY - 8, width - bottom + firstY), height);
        int32_t ties = 0, best = 0;
        Point result;
        const int32_t levels = int32_t(g.map.map.body.underground) + 1;
        Point p;
        for (p.z = 0; p.z < levels; ++p.z)
            for (p.y = rectTop; p.y < rectBottom; ++p.y)
                for (p.x = rectLeft; p.x < rectRight; ++p.x) {
                    const std::optional<int32_t> count = CheckMatch(player, firstX, firstY, p, board);
                    if (!count) return std::nullopt;
                    if (*count != 0 && *count >= best && *count * 2 >= best) {
                        ++ties;
                        if (*count > best) {
                            if (*count > best * 2) ties = 1;
                            best = *count;
                            result.x = F10(p.x - firstX + ui::RulesLayout().viewCX);
                            result.y = F10(p.y - firstY + ui::RulesLayout().viewCY);
                            result.z = p.z;
                        }
                    }
                }
        if (ties > 2) return kNoPoint;
        return Pack(result);
    }
};

}  // namespace

bool LoadPuzzleTables(const res::ExeImage& exe, const PuzzleExeData& data, PuzzleTables& out) {
    const uint8_t* order = exe.At(data.order, kPuzzleCount * kPuzzlePieces * 2);
    const uint8_t* coords = exe.At(data.coordinates, kPuzzleCount * kPuzzlePieces * 4);
    const uint8_t* thresholds = exe.At(data.thresholds, 5 * 8);
    if (!order || !coords || !thresholds) return false;
    for (int p = 0; p < kPuzzleCount; ++p)
        for (int i = 0; i < kPuzzlePieces; ++i) {
            const auto read16 = [](const uint8_t* b, size_t k) { return int16_t(uint16_t(b[2 * k] | b[2 * k + 1] << 8)); };
            out.order[size_t(p)][size_t(i)] = read16(order, size_t(p * kPuzzlePieces + i));
            out.x[size_t(p)][size_t(i)] = read16(coords, size_t(p * 2 * kPuzzlePieces + i));
            out.y[size_t(p)][size_t(i)] = read16(coords, size_t(p * 2 * kPuzzlePieces + kPuzzlePieces + i));
        }
    std::memcpy(out.thresholds.data(), thresholds, 5 * 8);
    return true;
}

std::string PuzzlePieceName(int puzzle, int piece) {
    static const char* const kPrefixes[kPuzzleCount] = {"cas", "ram", "tow", "inf", "nec", "dun", "str", "for", "Ele"};
    char name[40];
    std::snprintf(name, sizeof name, "puz%s%02d.pcx", kPrefixes[puzzle], piece);
    return name;
}

std::optional<int32_t> SetupPuzzlePieces(int32_t player, bool countOnly, const map::NewMapGame& g, PuzzleWorld& w,
                                         Random& rng) {
    if (player < 0 || player >= map::kPlayerCount) return std::nullopt;
    auto visited = [&] {
        int32_t n = 0;
        for (const int8_t v : w.obeliskVisits) n += (int32_t(v) & (1 << player)) != 0;
        return n;
    };
    const int32_t obelisks = g.lists.obeliskCount;
    int32_t removed = visited();
    const int32_t extra = kPuzzlePieces - obelisks;
    // (float) visited / obelisks: without obelisks the share is not used (0/0 on the FPU).
    const float share = obelisks != 0 ? float(visited()) / float(obelisks) : 0.0f;
    // (p + 1.0) * p / 2.0 on the x87 stack (GOG 0x4baf71..0x4bafb0), rounded to a float only by its FSTP: a float
    // computation differs by a piece for some hacked (negative) obelisk counts (Diff_PuzzleShare).
    const float extraShare = float((double(share) + 1.0) * double(share) / 2.0);
    removed = int32_t(int64_t(double(float(extra)) * double(extraShare) + double(float(removed))));
    if (visited() == obelisks) removed = kPuzzlePieces;
    removed += w.extraPieces[size_t(player)];
    if (removed > kPuzzlePieces) removed = kPuzzlePieces;
    if (obelisks == 0) removed = 0;
    if (countOnly) return removed;
    std::bitset<kPuzzlePieces>& r = *w.removed;
    if (removed == kPuzzlePieces) {
        r.set();
        return removed;
    }
    r.reset();
    const uint32_t seed = uint32_t(player) * 424909u + 423869u;
    *w.lastSeed = seed;
    rng.Seed(seed);  // Inlined here: sRand GOG 0x50c5f0
    for (int32_t i = 0; i < removed; ++i) {
        int32_t piece = 0;
        while (piece < kPuzzlePieces - 1 && r[size_t(piece)]) piece += rng.Range(1, 5);
        if (piece >= kPuzzlePieces - 1) {
            int32_t j = rng.Range(1, kPuzzlePieces - 1 - i);
            for (piece = 0; piece < kPuzzlePieces - 1; ++piece)
                if (!r[size_t(piece)] && --j == 0) break;
        }
        r.set(size_t(piece));
    }
    return removed;
}

std::optional<uint32_t> AiAttemptPuzzleGuess(int32_t player, const map::NewMapGame& g, PuzzleWorld& w, Random& rng) {
    const std::optional<int32_t> found = SetupPuzzlePieces(player, true, g, w, rng);
    if (!found) return std::nullopt;
    const double uncovered = double(*found) / 48.0;
    const int32_t difficulty = g.difficulty;
    if (difficulty < 0 || difficulty > 4) return std::nullopt;
    if (!(w.tables->thresholds[size_t(difficulty)] <= uncovered)) return kNoPoint;
    int32_t puzzle = g.start.townType[size_t(player)];
    if (puzzle == -1) puzzle = 0;
    if (puzzle < 0 || puzzle >= kPuzzleCount) return std::nullopt;
    if (g.grail.x < 0 || !g.grail.present) return kNoPoint;
    const std::optional<int32_t> pieces = SetupPuzzlePieces(player, false, g, w, rng);
    if (!pieces) return std::nullopt;
    if (*pieces == 0) return kNoPoint;
    Guess e{g, w, rng};
    std::array<uint8_t, 17 * 19> visible;
    if (!e.Mark(puzzle, visible)) return std::nullopt;
    // Inlined here: game::getPuzzleOrigin GOG 0x4cea70 (the origin with its sRand and two sRandom). The guess calls it
    // (ENG 0x52cfd9), so HD's constants there (0x4ce744, 0x4ce762: the view's centre) move the 19 x 17 board the
    // computer compares: at large sizes the grail's own cell is outside it.
    Point origin;
    origin.x = F10(g.grail.x - ui::RulesLayout().viewCX);
    origin.y = F10(g.grail.y - ui::RulesLayout().viewCY);
    origin.z = F4(g.grail.z);
    const uint32_t seed = uint32_t(int32_t(g.grail.y) * 81901 + int32_t(g.grail.x) * 67843 + 79451);
    *w.lastSeed = seed;
    rng.Seed(seed);  // Inlined here: sRand GOG 0x50c5f0
    origin.x = F10(origin.x + rng.Range(-2, 2));
    origin.y = F10(origin.y + rng.Range(-2, 2));
    // createAIPuzzleMap.
    Board board;
    Point p;
    p.z = F4(g.grail.z);
    for (int32_t row = 0; row < 17; ++row) {
        p.y = F10(origin.y + row);
        for (int32_t col = 0; col < 19; ++col) {
            p.x = F10(origin.x + col);
            // Inlined here: type_point::isValid GOG 0x4b1330 (Guess::Valid)
            // Inlined here: NewfullMap::zCell GOG 0x408770 (Guess::Cell)
            if (!e.Valid(p) || !visible[size_t(row * 19 + col)]) continue;
            const MapCell* c = e.Cell(p);
            if (!c) return std::nullopt;
            const std::optional<Tile> t = e.MakeTile(*c, p);
            if (!t) return std::nullopt;
            board[size_t(col)][size_t(row)] = *t;
        }
    }
    const std::optional<uint32_t> matched = e.Match(player, board);
    if (!matched) return std::nullopt;
    Point guess;
    guess.x = F10(int32_t(*matched));
    guess.y = F10(int32_t(*matched >> 16));
    guess.z = F4(int32_t(*matched >> 26));
    if (guess.x < 0) return *matched;
    Point result;
    int32_t best = 0x7fff;
    Point current;
    current.z = guess.z;
    for (current.x = F10(guess.x - 2); current.x <= guess.x + 2; current.x = F10(current.x + 1))
        for (current.y = F10(guess.y - 2); current.y <= guess.y + 2; current.y = F10(current.y + 1)) {
            if (!e.Valid(current)) continue;
            const MapCell* c = e.Cell(current);
            if (!c) return std::nullopt;
            const std::optional<bool> d = e.Diggable(*c);
            if (!d) return std::nullopt;
            if (!*d) continue;
            const int32_t ix = current.x - guess.x + 9, iy = current.y - guess.y + 8;
            if (ix < 0 || ix >= 19 || iy < 0 || iy >= 17) return std::nullopt;
            const Tile& t = board[size_t(ix)][size_t(iy)];
            if (t.terrain >= 0) {
                if (t.hasGrail) return Pack(current);
            } else {
                const int32_t distance = std::abs(guess.y - current.y) + std::abs(guess.x - current.x);
                if (result.x < 0 || distance < best) {
                    result = current;
                    best = distance;
                }
            }
        }
    return Pack(result);
}


uint32_t PuzzleOrigin(const map::NewMapGame& g, Random& rng, uint32_t* lastSeed) {
    const uint32_t seed = uint32_t(int32_t(g.grail.y) * 81901 + int32_t(g.grail.x) * 67843 + 79451);
    if (lastSeed) *lastSeed = seed;
    rng.Seed(seed);  // Inlined here: sRand GOG 0x50c5f0
    // The puzzle window's board (viewPuzzle): (9, 8) at every size. HD moves the origin by its larger view's centre and
    // draws that whole view; ours moves it where the view is drawn (ui/advmap PuzzleDraw).
    Point origin;  // type_point's bit fields
    origin.x = F10(g.grail.x - 9);
    origin.y = F10(g.grail.y - 8);
    origin.z = F4(g.grail.z);
    origin.x = F10(origin.x + rng.Range(-2, 2));
    origin.y = F10(origin.y + rng.Range(-2, 2));
    return Pack(origin);
}

}  // namespace h3::adv
