#pragma once
// The puzzle map's stand on both sides (Diff_AiPuzzleGuess, the AI's turn, the obelisk's visit): the exe's puzzle
// tables and our pieces from H3bitmap.lod, the image's pieces as Bitmap816 stand-ins (aiAttemptPuzzleGuess's
// ResourceManager::GetBitmap816 call patched to FakeBitmap).
#include <cctype>
#include <map>
#include <string>
#include <vector>

#include "difftest/newmap_stand.h"
#include "h3/adv/puzzle.h"
#include "h3/res/lod.h"
#include "h3/res/pcx.h"
#include "test.h"

namespace puzzletest {

constexpr ref::Addr kPuzzleGuess = {0x52ce90, 0};     // fastcall aiAttemptPuzzleGuess(type_point* result, player)
constexpr ref::Addr kGetBitmap816 = {0x55aa10, 0};    // fastcall ResourceManager::GetBitmap816(name) -> Bitmap816*

// Bitmap816 stand-ins for the image: vtable (+4 dispose), width +0x24, height +0x28, scanline +0x2c, pixels +0x30.
struct FakeBitmaps {
    std::map<std::string, std::vector<uint32_t>> objects;
    int requests = 0, missing = 0;
};
inline FakeBitmaps g_bitmaps;
inline void __fastcall FakeDispose(void*, void*) {}
inline const void* g_fakeVtable[2] = {nullptr, reinterpret_cast<const void*>(&FakeDispose)};
inline std::string Lower(std::string s) {
    for (char& c : s) c = char(std::tolower(uint8_t(c)));
    return s;
}
inline void* __fastcall FakeBitmap(const char* name, void*) {
    ++g_bitmaps.requests;
    auto it = g_bitmaps.objects.find(Lower(name));
    if (it == g_bitmaps.objects.end()) {
        ++g_bitmaps.missing;
        return nullptr;
    }
    return it->second.data();
}

// The puzzle tables, our pieces from H3bitmap.lod and the image's stand-ins. "" or a failure ("-..." to skip).
inline std::string LoadPuzzle(nmtest::Stand& s, h3::adv::PuzzleTables& tables) {
    h3::res::LodArchive lod;
    if (!lod.Open(test::OriginalDir() + "/Data/H3bitmap.lod")) return "-no H3bitmap.lod";
    if (!h3::adv::LoadPuzzleTables(s.exe, ref::ExeFor<h3::adv::PuzzleExeData>(), tables)) return "the puzzle tables";
    std::vector<uint8_t> data;
    for (int p = 0; p < h3::adv::kPuzzleCount; ++p)
        for (int i = 0; i < h3::adv::kPuzzlePieces; ++i) {
            const std::string name = h3::adv::PuzzlePieceName(p, i);
            const int index = lod.FindIndex(name.c_str());
            h3::res::Pcx8 pcx;
            if (index < 0 || !lod.Read(index, data) ||
                !h3::res::ParsePcx8(data.data(), data.size(), name, h3::res::PixelFormat::Rgb565(), pcx))
                return "piece " + name;
            h3::adv::PuzzlePiece& piece = tables.pieces[size_t(p)][size_t(i)];
            piece.width = pcx.width;
            piece.height = pcx.height;
            piece.scanline = pcx.scanline;
            piece.pixels = pcx.pixels;
            std::vector<uint32_t>& o = g_bitmaps.objects[Lower(name)];
            o.assign(0x34 / 4, 0);
            o[0] = uint32_t(uintptr_t(g_fakeVtable));
            o[0x24 / 4] = uint32_t(piece.width);
            o[0x28 / 4] = uint32_t(piece.height);
            o[0x2c / 4] = uint32_t(piece.scanline);
            o[0x30 / 4] = uint32_t(uintptr_t(piece.pixels.data()));
        }
    return {};
}

// ADV-F15: every piece of the puzzles enlarged on both sides, as a modded LOD's bigger piece PCX gives it: `grow`
// pixels more to the right and below (the new area opaque: pixel 1), the scanline the new width. Pieces near the view's
// right or bottom edge then end past 608 x 544, and Bitmap816::mark_puzzle clamps their width / height (GOG 0x52c8ff,
// 0x52c919). The stock pieces come back (both sides) with the destructor. `clamped` counts the pieces whose stock
// position ends past the edge with the new size.
class EnlargedPieces {
public:
    EnlargedPieces(h3::adv::PuzzleTables& t, int grow) : t_(t) {
        for (int p = 0; p < h3::adv::kPuzzleCount; ++p)
            for (int i = 0; i < h3::adv::kPuzzlePieces; ++i) {
                h3::adv::PuzzlePiece& piece = t.pieces[size_t(p)][size_t(i)];
                saved_.push_back(piece);
                h3::adv::PuzzlePiece big;
                big.width = piece.width + grow;
                big.height = piece.height + grow;
                big.scanline = big.width;
                big.pixels.assign(size_t(big.scanline) * size_t(big.height), 1);
                for (int32_t y = 0; y < piece.height; ++y)
                    for (int32_t x = 0; x < piece.width; ++x)
                        big.pixels[size_t(y) * size_t(big.scanline) + size_t(x)] =
                            piece.pixels[size_t(y) * size_t(piece.scanline) + size_t(x)];
                piece = std::move(big);
                const int32_t x0 = t.x[size_t(p)][size_t(i)] - 8, y0 = t.y[size_t(p)][size_t(i)] - 8;
                clamped += x0 + piece.width > 608 || y0 + piece.height > 544;
                Point(p, i);
            }
    }
    ~EnlargedPieces() {
        size_t k = 0;
        for (int p = 0; p < h3::adv::kPuzzleCount; ++p)
            for (int i = 0; i < h3::adv::kPuzzlePieces; ++i) {
                t_.pieces[size_t(p)][size_t(i)] = std::move(saved_[k++]);
                Point(p, i);
            }
    }
    EnlargedPieces(const EnlargedPieces&) = delete;
    EnlargedPieces& operator=(const EnlargedPieces&) = delete;
    int clamped = 0;

private:
    // The image's stand-in of the piece to our current record.
    void Point(int p, int i) {
        const h3::adv::PuzzlePiece& piece = t_.pieces[size_t(p)][size_t(i)];
        std::vector<uint32_t>& o = g_bitmaps.objects[Lower(h3::adv::PuzzlePieceName(p, i))];
        o[0x24 / 4] = uint32_t(piece.width);
        o[0x28 / 4] = uint32_t(piece.height);
        o[0x2c / 4] = uint32_t(piece.scanline);
        o[0x30 / 4] = uint32_t(uintptr_t(piece.pixels.data()));
    }
    h3::adv::PuzzleTables& t_;
    std::vector<h3::adv::PuzzlePiece> saved_;
};

}  // namespace puzzletest
