#pragma once
// Not the original's: the pictures of the main menu's own entries (Options, Graphics, Mods) and of the original's
// entries that stand at another place there. They are made when a menu opens, from the player's own files: the emblems
// are secondary skills of SecSk82.def, the pictures the original's entries are made of too (Offense's swords, Earth
// Magic's globe, Necromancy's skulls), cut out of their leather; the letters are drawn by the system in the face of the
// original's (Times New Roman Bold) with its gold, edge, shadow and glow.
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "h3/ui/layer.h"
#include "h3/ui/menu/main_menu.h"
#include "h3/ui/widgets.h"

namespace h3::ui::menu {

// A button's frames as opaque pictures over the screen's background; a pixel no frame changes is Bitmap16::kKey.
struct ArtFrames {
    enum : int { kNormal, kPressed, kLit, kCount };
    int w = 0, h = 0;
    std::vector<uint8_t> pixels[kCount];  // in the screen's format, rows of w pixels
    explicit operator bool() const { return w > 0; }
};

// The emblems: frames of SecSk82.def (three levels a skill, the first three frames are no skill).
enum class Emblem : int {
    Target = 8,     // Archery, expert
    Spyglass = 14,  // Scouting, expert
    Books = 59,     // Learning, expert
};

class MenuArt {
public:
    // background: the menus' 800x600 picture (GamSelBk.pcx).
    MenuArt(Ui& ui, const res::Pcx16Resource& background, LetterMaker letters);
    ~MenuArt();
    // An entry centred at (cx, cy); its rectangle to `at`. Empty when something of it is missing.
    ArtFrames Entry(Emblem emblem, const std::string& text, int cx, int cy, MenuRect& at) const;
    // An entry of the original drawn for the place (fromX, fromY), at (toX, toY): the background painted into it is
    // taken off and the new place's put under it.
    ArtFrames Moved(const char* image, int fromX, int fromY, int toX, int toY) const;
    // The chosen menu's name as "NEW GAME" (newgame.pcx) stands beside the buttons, in the rectangle `at`: one frame.
    ArtFrames Title(const std::string& text, const MenuRect& at, bool halo) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// A push button that shows ArtFrames.
class ArtButton : public Button {
public:
    ArtButton(Ui& ui, const MenuRect& at, int id, ArtFrames frames, int hotkey);
    int RealWidth() const override { return width; }
    int RealHeight() const override { return height; }
    void Draw() const override;

private:
    ArtFrames frames_;
};

// A picture without a click.
class ArtPicture : public Widget {
public:
    ArtPicture(Ui& ui, const MenuRect& at, int id, ArtFrames frames);
    void Draw() const override;

private:
    ArtFrames frames_;
};

}  // namespace h3::ui::menu
