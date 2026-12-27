#pragma once
// Not the original's: the faces of our windows' buttons and the system options' background with one row more, made at
// run time from the player's own files (h3/ui/layer.h). No picture of the game is kept with us.
#include <functional>
#include <string>

#include "h3/ui/layer.h"
#include "h3/ui/widgets.h"

namespace h3::ui::mods {

// The message box's OK button (iOKAY.def, dark leather with a raised edge) without its check mark, at any size: the
// edges are the picture's own, the leather between them has its shades and its grain. Empty when the picture is another.
Layer LeatherFace(const Layer& okay, int w, int h);
// A gold plate of the system options (soquit.def) without its word.
Layer PlateFace(const Layer& plate);
// Letters pressed into a plate, dark with a light lower edge; `strength` 1, less for a button that cannot be used.
constexpr int kPlateLetters = 17;  // the size on the plates of the system options
void Emboss(Layer& plate, const LetterMask& letters, float strength, int size = kPlateLetters);

// A text in a colour of its own, not one of the palette's: 0xRRGGBB. In a 32-bit picture the glyph has HD's shades of it.
void DrawColouredText(res::Font& font, const char* text, Bitmap16& screen, int x, int y, int w, int h, uint32_t rgb, uint32_t align);

// A gold plate as "Load Game" in the system options, with our word on it.
class PlateButton : public Button {
public:
    static constexpr int kWidth = 100, kHeight = 48;
    // The plates there are: the system options', and the scenario window's wide one between its two carved ends.
    enum class Kind { kOptions, kWide };
    // label: UTF-8. Without `letters` the word is written in the game's font.
    PlateButton(Ui& ui, int x, int y, int id, const std::string& label, const LetterMaker& letters, Kind kind = Kind::kOptions, int hotkey = 0);
    ~PlateButton() override;
    void Draw() const override;

private:
    const Kind kind_;
    int size_ = kPlateLetters;
    enum Face { kNormal, kPressed, kDimmed, kFaces };
    LetterMask word_;
    std::string plain_;  // the label for the font
    res::Font* font_ = nullptr;
    mutable ScreenPicture faces_[kFaces];
};

// The system options' background (SysOpBck.pcx, 481x487) with room for a seventh check box and, `tall`, for one more row of
// buttons, over the last one.
class TallOptionsBack : public BitmapBorder {
public:
    static constexpr int kMore = 59;  // the rows' distance
    static constexpr int kWidth = 481, kHeight = 487;
    TallOptionsBack(Ui& ui, int id, const char* image, int style, bool tall);
    void Draw() const override;
    int RealHeight() const override { return height; }
    // How much lower a widget of the original's window stands in the taller one.
    static int Lower(int x, int y);

private:
    bool tall_;
    mutable ScreenPicture picture_;
};

}  // namespace h3::ui::mods
