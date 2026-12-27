#pragma once
// SoD_SP's search window (Ctrl + F on the adventure screen; SoD_SP.dll 1.19.3: 0x100131c0, the widgets 0x100137e0, the
// handler 0x10013bd0, the names 0x100120e0): 157 pictures of map objects, whether to look under the shroud, whether to
// tell when nothing is found, and how the hidden events are shown. A click on a picture closes it; the search itself is
// h3/adv/sodsp_find.h.
#include <string>

#include "h3/mod/sodsp_state.h"
#include "h3/ui/advmap/adv_hover.h"
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

class SodSpFindWindow : public AdvPopup {
public:
    enum : int { kObject0 = 0x65, kObjects = 157, kEverywhere = 1000, kTellNone = 0x4d2, kEvents = 0x539, kOk = 0x7805 };
    // archive: SoD_SP.lod's path, with the pictures (FindMe.def, FMEvent.def); without the file the cells stay black.
    SodSpFindWindow(ScreenWorld& world, mod::SodSpFind& find, const advmap::HoverTexts& texts, const std::string& archive);
    // The arrow while it is open, then the pointer that was there.
    void Run(int pointerFrame, int pointerSet) {
        world.host->SetPointer(0, 0);
        DoModal(false);
        world.host->SetPointer(pointerFrame, pointerSet);
    }
    int WindowHandler(Message& msg) override;

private:
    void Hover(Widget* w);
    void Show(const Widget& w);
    void Update(const Widget& w);
    void Choose(int id, Message& msg);
    std::string HintOf(int id) const;

    mod::SodSpFind& find_;
    const advmap::HoverTexts& texts_;
    TextWidget* status_ = nullptr;
    IconWidget* everywhere_ = nullptr;
    IconWidget* tellNone_ = nullptr;
    Button* events_ = nullptr;
    Widget* framed_ = nullptr;
};

// The object type and subtype (-1: any) of a picture; the original's switch.
struct SodSpFindKind {
    int32_t type = -1, subtype = -1;
};
SodSpFindKind SodSpFindKindOf(int id);
// What a picture's object is called.
std::string SodSpFindName(const advmap::HoverTexts& texts, int id);

}  // namespace h3::ui::screens
