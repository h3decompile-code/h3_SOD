#pragma once
// SoD_SP's window for the quick saves' name (Ctrl + F9 on the adventure screen; SoD_SP.dll 0x10008920): a line of text
// that takes no character a file name cannot have.
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

class SodSpSaveNameWindow : public AdvPopup {
public:
    SodSpSaveNameWindow(ScreenWorld& world, const std::string& prefix);
    // True: OK, with the text in `prefix`. The arrow while it is open, then the pointer that was there.
    bool Run(std::string& prefix, int pointerFrame, int pointerSet);
    int WindowHandler(Message& msg) override;

private:
    TextEntry* edit_ = nullptr;
};

}  // namespace h3::ui::screens
