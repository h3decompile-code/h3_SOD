#include "h3/ui/screens/puzzle_window.h"

#include "h3/ui/sprite.h"

namespace h3::ui::screens {

namespace {
constexpr int kTextPuzzleWindow = 464;  // genrltxt.txt: the window's title
constexpr int kCloseKey = 1, kAcceptKey = 28;
}  // namespace

PuzzleWindow::PuzzleWindow(ScreenWorld& w, const adv::PuzzleTables& t, const std::bitset<adv::kPuzzlePieces>& r,
                           int puzzle)
    : AdvPopup(w, 0, 0, 800, 600, 0), tables(t), removed(r), which(puzzle) {
    Ui& u = *w.ui;
    BitmapBorder* background = Own(std::make_unique<BitmapBorder>(u, 0, 0, 800, 600, kBackground, "puzzle.pcx", 0x800));
    background->SetPlayerColors(w.localPlayer);
    Own(std::make_unique<BitmapBorder>(u, 607, 3, 190, 71, -1, "puzzlogo.pcx", 0x800));
    Own(std::make_unique<TextWidget>(u, 607, 73, 190, 40, w.General(kTextPuzzleWindow), "BigFont.fnt", 7, -1, 1 | 4, 0, 8));
    Own(std::make_unique<BitmapBorder>(u, 669, 537, 68, 34, -1, "box66x32.pcx", 0x800));
    Button* accept = Own(std::make_unique<Button>(u, 670, 538, 66, 32, kAccept, "iOkay32.def", 0, 1, false, kAcceptKey, 2));
    accept->SetHotkey(kCloseKey);
    for (Widget* wd : widgets) AddWidget(wd, -1);
    if (which < 0 || which >= adv::kPuzzleCount) {
        w.Refuse(__LINE__);  // g_puzzleFilePrefixes[which] outside the table
        which = 0;
    }
    for (int i = 0; i < adv::kPuzzlePieces; ++i)
        pieces[size_t(i)] = u.GetBitmap816(adv::PuzzlePieceName(which, i).c_str());
    bar = std::make_unique<ResourceDisplay>(w, this, false);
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
        DrawPcx8(p, 0, 0, p.width, p.height, ui.Screen(), tables.x[size_t(which)][size_t(piece)],
                 tables.y[size_t(which)][size_t(piece)], true);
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

}  // namespace h3::ui::screens
