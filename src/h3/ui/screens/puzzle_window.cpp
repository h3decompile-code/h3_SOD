#include "h3/ui/screens/puzzle_window.h"

#include <algorithm>

#include "h3/ui/sprite.h"

namespace h3::ui::screens {

namespace {
constexpr int kTextPuzzleWindow = 464;  // genrltxt.txt: the window's title
constexpr const char* kHdPicture = "hd_puzzl.pcx";

constexpr int kCloseKey = 1, kAcceptKey = 28;
}  // namespace

PuzzleWindow::PieceBlit PuzzleWindow::HdPiece(int pieceX, int pieceY, int w, int h) {
    constexpr int kBoardW = 600, kBoardH = 0x228;
    return {pieceX, pieceY, pieceX + w > kBoardW ? kBoardW - pieceX : w, pieceY + h > kBoardH ? kBoardH - pieceY : h};
}

PuzzleWindow::PuzzleWindow(ScreenWorld& w, const adv::PuzzleTables& t, const std::bitset<adv::kPuzzlePieces>& r,
                           int puzzle)
    : AdvPopup(w, 0, 0, 800, 600, 0), tables(t), removed(r), which(puzzle) {
    Ui& u = *w.ui;
    const bool hd = u.hd && res::HasPcx8(*u.res, kHdPicture);
    if (hd) {  // HD_SOD 0x01013f90: on the map's cells, lower than the screen by the resource bar, with a shadow
        fullScreen = true;
        x = Layout().PuzzleX(), y = Layout().PuzzleY();
        height = ScreenLayout::kPuzzleH;
        hdLook = kHdShadow;
    }
    BitmapBorder* background =
        Own(std::make_unique<BitmapBorder>(u, 0, 0, 800, height, kBackground, hd ? kHdPicture : "puzzle.pcx", kPictureBorder));
    background->SetPlayerColors(w.localPlayer);
    Own(std::make_unique<BitmapBorder>(u, 607, 3, 190, 71, -1, "puzzlogo.pcx", kPictureBorder));
    Own(std::make_unique<TextWidget>(u, 607, 73, 190, 40, w.General(kTextPuzzleWindow), "BigFont.fnt", 7, -1, 1 | 4, 0, kTextKind));
    Own(std::make_unique<BitmapBorder>(u, 669, 537, 68, 34, -1, "box66x32.pcx", kPictureBorder));
    Button* accept = Own(std::make_unique<Button>(u, 670, 538, 66, 32, kAccept, "iOkay32.def", 0, 1, false, kAcceptKey, kButtonStyle));
    accept->SetHotkey(kCloseKey);
    for (Widget* wd : widgets) AddWidget(wd, -1);
    w.host->StopAllSamples();  // g_soundManager->stopAllSamples(1)
    if (which < 0 || which >= adv::kPuzzleCount) {
        w.Refuse(__LINE__);  // g_puzzleFilePrefixes[which] outside the table
        which = 0;
    }
    for (int i = 0; i < adv::kPuzzlePieces; ++i)
        pieces[size_t(i)] = u.GetBitmap816(adv::PuzzlePieceName(which, i).c_str());
    bar = std::make_unique<ResourceDisplay>(w, this, false, hd ? ResourceDisplay::HdBar::kPuzzle : ResourceDisplay::HdBar::kSame);
    ui.wm->ShowLookFirst(*this);
    DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
}

PuzzleWindow::~PuzzleWindow() {
    for (res::Pcx8Resource* p : pieces)
        if (p) ui.Dispose(p);
    DeleteWidgets();
    bar.reset();
}

int PuzzleWindow::UpdatePuzzle(bool full) {
    int drawn = 0;
    for (int i = 0; i < adv::kPuzzlePieces; ++i) {
        if (!full && removed[size_t(i)]) continue;
        const int piece = tables.order[size_t(which)][size_t(i)];
        if (piece < 0 || piece >= adv::kPuzzlePieces || !pieces[size_t(piece)]) {
            world.Refuse(__LINE__);
            continue;
        }
        const res::Pcx8& p = pieces[size_t(piece)]->pcx;
        const int pieceX = tables.x[size_t(which)][size_t(piece)], pieceY = tables.y[size_t(which)][size_t(piece)];
        const PieceBlit b = fullScreen ? HdPiece(pieceX, pieceY, p.width, p.height) : PieceBlit{pieceX, pieceY, p.width, p.height};
        DrawPcx8(p, 0, 0, b.w, b.h, ui.Screen(), x + b.x, y + b.y, true);
        ++drawn;
    }
    bar->Update(true, false);
    return drawn;
}

int PuzzleWindow::WindowHandler(Message& msg) {
    const int result = AdvPopup::WindowHandler(msg);
    if (result) return result;
    ui.host->PollSound();
    if (msg.id == kMsgKeyDown) {
        if (msg.codeX != kCloseKey && msg.codeX != kAcceptKey) return kConsume;
        msg.codeY = kAccept;
    } else if (msg.id != kMsgWidget || msg.codeX != kEvDeselect || msg.codeY != kAccept) {
        return kConsume;
    }
    msg.id = kMsgWidget;
    ui.wm->dialogReturn = msg.codeY;
    msg.codeY = kEvEndDialog;
    msg.codeX = kEvEndDialog;
    return kForward;
}

// HD's window stands in the map's middle and takes the mouse of the whole screen.
Window::Whose PuzzleWindow::OriginalPlace(int& px, int& py) const {
    px = std::clamp(px - x, 0, width - 1), py = std::clamp(py - y, 0, height - 1);
    return Whose::kMoved;
}
void PuzzleWindow::PlaceHere(int& px, int& py) const { px += x, py += y; }

}  // namespace h3::ui::screens
