#pragma once
// Our mod's exchange between the heroes of a town (h3/mod/our_mod.h, "exchangeHeroes"): the button between the two
// portraits that does what the key E does. Not the original's and not the pack's: TownManager makes it only when the
// host asks for it (TownScreenWorld::exchangeButton) and shows it only with the option on.
#include "h3/ui/layer.h"
#include "h3/ui/widgets.h"

namespace h3::ui::screens {

// Brown leather in a thin gold frame, a little wider than the portraits, with an arrow up and an arrow down.
class ExchangeButton : public Button {
public:
    static constexpr int kId = 7002;  // free: the town's chat has 7000 and 7001
    explicit ExchangeButton(Ui& ui);
    void Draw() const override;
    void Redraw() const;  // and on the screen
    // Shown or not; usable: both heroes are there. One that is not usable still has its hints. True: it changed.
    bool Show(bool on, bool usable);

private:
    enum Face { kNormal, kPressed, kUnusable, kFaces };
    mutable ScreenPicture faces_[kFaces];
    Layer Picture(Face face) const;
    void WipeLines(Bitmap16& screen) const;
};

}  // namespace h3::ui::screens
