#pragma once
// HD Mod's window box (HD_SOD 0x010cbd20): the dialog background in tiles with the dialog's edge around it in the
// player's colours, drawn as one picture of any size. HD composes it once and keeps it; ours draws it each time.
#include "h3/ui/widgets.h"

namespace h3::ui {

class HdBox : public Border {
public:
    // bottomBar: the lower edge of a dialog with its place for the status line (the frames 8, 9 and 10).
    HdBox(Ui& ui, int x, int y, int w, int h, int id, int player, bool bottomBar);
    // The blue one of the scenario window's dialogs (0x010cb720): HD's DlgBluBk.pcx and DlgBluBo.def, no player's colour.
    HdBox(Ui& ui, int x, int y, int w, int h, int id);
    ~HdBox() override;
    void Draw() const override;
    // The same box on a picture.
    static void DrawOn(Bitmap16& to, Ui& ui, int left, int top, int w, int h, int player, bool bottomBar);
    // Its edges alone (SoD_SP's 0x1003af60).
    static void EdgesOn(Bitmap16& to, Ui& ui, int left, int top, int w, int h, int player);

private:
    static void Paint(Bitmap16& to, const Ui& ui, const res::Pcx8Resource* back, const res::Def* edge, int left, int top, int width,
                      int height, bool bottomBar);
    static void PaintEdges(Bitmap16& to, const Ui& ui, const res::Def& edge, int left, int top, int width, int height, bool bottomBar);
    res::Pcx8Resource* back_ = nullptr;  // DiBoxBck.pcx
    res::Def* edge_ = nullptr;           // dialgbox.def
    bool bottomBar_;
};

}  // namespace h3::ui
