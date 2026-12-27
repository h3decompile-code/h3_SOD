#pragma once
// The standard dialog frame (homm3-decomp dialogbox.cpp, GOG addresses): TDialogBox (0x54) - a window tiled with
// diboxbck.pcx in 256x256 pieces and framed with the eight dialgbox.def edge frames in 64x64 cells (constructors
// 0x48fdc0 / 0x48fe60, destructor 0x48fe90, setup 0x48ff00); CTextDialog (0x58) - a frame sized around a text
// (constructor 0x4907e0, setup 0x490820, calcDimensions 0x490a90, exitDialog 0x490b20, updateText 0x490b50).
#include "h3/ui/widgets.h"
#include "h3/ui/window.h"

namespace h3::ui {

class DialogBox : public Window {
public:
    static constexpr int kEdge = 64, kTile = 256;
    DialogBox(Ui& ui, int x, int y, int w, int h, uint32_t type);
    // TDialogBox::TDialogBox GOG 0x48fe60 (the full-screen frame; setup sizes it later)
    explicit DialogBox(Ui& ui, uint32_t type) : Window(ui, 0, 0, kScreenWidth, kScreenHeight, type) {}
    ~DialogBox() override;
    // The window's size becomes w and h rounded up to 64; the background tiles get ids from 200, then the frame
    // pieces (beginId..endId); every widget is added to the window.
    virtual bool Setup(int x, int y, int w, int h);
    int beginId = 0;
    int endId = 0;
};

class TextDialog : public DialogBox {
public:
    explicit TextDialog(Ui& ui, uint32_t type) : DialogBox(ui, type) {}
    TextDialog(Ui& ui, const char* text, res::Font* font, uint32_t type) : DialogBox(ui, type) { Setup(text, font); }
    virtual bool Setup(const char* text, res::Font* font);
    virtual void UpdateText(const char* text) {
        if (textWidget) textWidget->SetText(text);
    }
    int ExitDialog(Message& msg);
    // The text's lines wrapped at 344 pixels, padded by 20 on each side, the width rounded up to 64; centred on the
    // screen.
    static void CalcDimensions(const char* text, const res::Font& font, int& x, int& y, int& w, int& h);
    // calcDimensions as a virtual (slot 12): setup calls it through the vtable (CAnimatedDlg, CGameTransferDlg).
    // HD's middle is the whole surface's (patches 1415, 1416): the odd pixel of a surface like 1707x1067 falls as there.
    virtual void CalcDims(const char* text, res::Font& font, int& outX, int& outY, int& w, int& h) {
        CalcDimensions(text, font, outX, outY, w, h);
        if (!Layout().Original()) outX = Layout().CentredX(w), outY = Layout().CentredY(h);
    }
    TextWidget* textWidget = nullptr;
};

}  // namespace h3::ui
