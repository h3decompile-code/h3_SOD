#pragma once
// The obelisks' puzzle window (homm3-decomp puzzlewindow.cpp; GOG addresses): TPuzzleWindow constructor 0x52c1e0
// (getPuzzleBitmap inlined), destructor 0x52c5a0, windowHandler 0x52c640, updatePuzzle 0x52c6c0. The pieces' order
// and places are the exe's tables (h3/adv/puzzle.h); g_puzzlePiecesRemoved is game::setupPuzzlePieces' result.
// advManager::viewPuzzle 0x41a7f0 around the window (the board set up by setupPuzzlePieces, the adventure map's
// terrain under the board drawn by puzzleDraw with the grail's mark, colorized and fizzled in, the gems, the sample,
// the adventure screen redrawn after) belongs to the adventure map's view and is not ported here.
// The constructor's g_soundManager->stopAllSamples(1) goes to the host (ScreenHost::StopAllSamples).
#include <array>
#include <bitset>
#include <memory>

#include "h3/adv/puzzle.h"
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

class PuzzleWindow : public AdvPopup {
public:
    enum : int { kAccept = 0x7802, kBackground = 200 };
    // puzzle: the local player's alignment (the town type of the pictures, 0..8).
    PuzzleWindow(ScreenWorld& world, const adv::PuzzleTables& tables, const std::bitset<adv::kPuzzlePieces>& removed,
                 int puzzle);
    ~PuzzleWindow() override;
    // updatePuzzle(full): every piece (full) or those still on the board drawn into the screen at their places, then
    // the resource bar; returns the pieces drawn.
    int UpdatePuzzle(bool full);
    int WindowHandler(Message& msg) override;
    Whose OriginalPlace(int& x, int& y) const override;  // a recording's places (window.h)
    void PlaceHere(int& x, int& y) const override;
    // A piece of the picture w x h at its place in the window, cut at the edges of HD's board (HD_SOD 0x010135e0).
    struct PieceBlit {
        int x, y, w, h;
    };
    static PieceBlit HdPiece(int pieceX, int pieceY, int w, int h);

    const adv::PuzzleTables& tables;
    const std::bitset<adv::kPuzzlePieces>& removed;
    int which;                                                     // +0xf4 m_puzWhich
    std::unique_ptr<ResourceDisplay> bar;                          // +0x64
    std::array<res::Pcx8Resource*, adv::kPuzzlePieces> pieces{};   // +0x68
};

}  // namespace h3::ui::screens
