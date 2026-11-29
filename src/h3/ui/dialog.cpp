#include "h3/ui/dialog.h"

namespace h3::ui {

DialogBox::DialogBox(Ui& u, int x0, int y0, int w, int h, uint32_t t) : Window(u, x0, y0, w, h, t) {
    DialogBox::Setup(x0, y0, w, h);
}

DialogBox::~DialogBox() {
    // The widgets of the vector are destroyed with the window (the original deletes them here).
}

bool DialogBox::Setup(int x0, int y0, int w, int h) {
    x = x0;
    y = y0;
    int wid = 200;
    const int tilesWide = w / kTile, tilesHigh = h / kTile;
    const int cellsWide = (w + kEdge - 1) / kEdge, cellsHigh = (h + kEdge - 1) / kEdge;
    width = cellsWide * kEdge;
    height = cellsHigh * kEdge;
    widgets.reserve(static_cast<size_t>(tilesWide * tilesHigh + cellsWide * cellsHigh));
    auto tile = [&](int tx, int ty, int tw, int th) {
        Own(std::make_unique<BitmapBorder>(ui, tx, ty, tw, th, wid++, "diboxbck.pcx", 0x800));
    };
    for (int row = 0; row < tilesHigh; ++row)
        for (int column = 0; column < tilesWide; ++column) tile(column * kTile, row * kTile, kTile, kTile);
    const int moreWidth = width - tilesWide * kTile;
    if (moreWidth > 0 && tilesHigh > 0)
        for (int row = 0; row < tilesHigh; ++row) tile(tilesWide * kTile, row * kTile, moreWidth, kTile);
    const int moreHeight = height - tilesHigh * kTile;
    if (moreHeight > 0 && tilesWide > 0)
        for (int column = 0; column < tilesWide; ++column) tile(column * kTile, tilesHigh * kTile, kTile, moreHeight);
    if (moreWidth > 0 && moreHeight > 0) tile(tilesWide * kTile, tilesHigh * kTile, moreWidth, moreHeight);
    beginId = wid;
    auto edge = [&](int ex, int ey, int frame) {
        Own(std::make_unique<IconWidget>(ui, ex, ey, kEdge, kEdge, wid++, "dialgbox.def", frame, 0, false, 0,
                                         IconWidget::kPlain));
    };
    edge(0, 0, 0);
    edge(width - kEdge, 0, 1);
    edge(0, height - kEdge, 2);
    edge(width - kEdge, height - kEdge, 3);
    for (int e = 1; e < cellsWide - 1; ++e) {
        edge(e * kEdge, 0, 6);
        edge(e * kEdge, height - kEdge, 7);
    }
    for (int e = 1; e < cellsHigh - 1; ++e) {
        edge(0, e * kEdge, 4);
        edge(width - kEdge, e * kEdge, 5);
    }
    endId = wid - 1;
    for (Widget* w0 : widgets)
        if (w0) AddWidget(w0, -1);
    return true;
}

bool TextDialog::Setup(const char* text, res::Font* font) {
    int wx, wy, ww, wh;
    CalcDims(text, *font, wx, wy, ww, wh);
    x = wx;
    y = wy;
    width = ww;
    height = wh;
    DialogBox::Setup(wx, wy, ww, wh);
    textWidget = Own(std::make_unique<TextWidget>(ui, 20, 40, ww - 40, wh - 40, text, font->Name(), kColorPrimary, -1, 1,
                                                  0, 8));
    AddWidget(textWidget, -1);
    return true;
}

void TextDialog::CalcDimensions(const char* text, const res::Font& font, int& wx, int& wy, int& ww, int& wh) {
    const int lines = font.LineCount(text, 344);
    wh = font.Height();
    wh *= lines;
    ww = font.LongestLineWidth(text);
    if (ww > 344) ww = font.LongestWrappedLineWidth(text, 344);
    ww = ((ww + kEdge - 1) & ~(kEdge - 1)) + 40;
    wh += 40;
    wx = (kScreenWidth - ww) / 2;
    wy = (kScreenHeight - wh) / 2;
}

int TextDialog::ExitDialog(Message& msg) {
    msg.id = kMsgWidget;
    ui.wm->dialogReturn = msg.codeY;
    msg.codeY = kEvEndDialog;
    msg.codeX = kEvEndDialog;
    return kForward;
}

}  // namespace h3::ui
