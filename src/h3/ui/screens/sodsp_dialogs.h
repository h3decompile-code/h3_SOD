#pragma once
// SoD_SP's Advanced Dialogs (SoD_SP.dll 1.19.3.15): Alt + right click on an object of the adventure map opens a window
// with what the object holds. The hook 0x40a6dd of advManager::processMapSelect, its condition 0x10022960, the choice
// by the object's type 0x10022fb0; each type's window is a function of its own (named in the .cpp files):
//   sodsp_dialogs.cpp           the choice and the drawing all windows share;
//   sodsp_dialogs_places.cpp    places and people: dwellings, mines, monsters, shrines, huts, signs, the tavern;
//   sodsp_dialogs_quests.cpp    seer huts and quest guards;
//   sodsp_dialogs_town.cpp      towns;
//   sodsp_dialogs_contents.cpp  what lies on the map or is taken from it: banks, boxes and events, chests, artifacts.
// A window is one picture, made whole before it is shown, beside the pointer, until the button is released.
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "h3/ui/advmap/adv_hover.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/screens/quick_views.h"

namespace h3::ui::screens {

class SodSpCanvas;

struct SodSpDialogWorld {
    const QuickViewWorld* quick = nullptr;
    const advmap::HoverTexts* texts = nullptr;
    const map::QuestTexts* quests = nullptr;
    const std::vector<std::string>* randomSigns = nullptr;  // randsign.txt
    int32_t mapWidth = 0, mapHeight = 0;
    int mouseX = 0, mouseY = 0;  // the pointer on the whole surface
    int pointerFrame = 0, pointerSet = 0;  // the pointer's picture, put back after a window with buttons
    std::function<void(int32_t hero)> lookAtHero;  // the hero's screen, to look at only
    std::function<void()> lookAtTavern;            // the tavern's window, to look at only
    // Told of each window before it is shown; true: it is not to be shown (the tests).
    std::function<bool(SodSpCanvas& canvas, Window& window, bool buttons)> shown;
};

// The picture of a window and the drawing of the mod's helpers on it. x = kCentre: the middle of the window.
class SodSpCanvas {
public:
    static constexpr int kCentre = -1, kEmpty = -1;
    static constexpr int kFirstRow = 0x2e;  // under the title

    // 0x1001cc20: the box with the title.
    SodSpCanvas(const SodSpDialogWorld& world, int width, int height, const std::string& title);
    // The width a title needs (0x4b56f0 and the edges), at least `least`.
    static int TitleWidth(const SodSpDialogWorld& world, const std::string& title, int least);

    int Width() const { return image.Width(); }
    int Height() const { return image.Height(); }

    void Creature(int x, int y, int32_t creature, int32_t count, bool yellow);    // 0x1001ccb0
    void Resource(int x, int y, int32_t resource, int32_t amount);                // 0x1001ce80
    void Artifact(int x, int y, int32_t artifact);                                // 0x1001d130; kEmpty: the frame alone
    void Nothing(int y = kFirstRow);                                              // 0x1001ce20: "nothing here"
    void PrimarySkill(int x, int y, int frame, int32_t value, bool number = true);  // 0x1001d280
    void SecondarySkill(int x, int y, int32_t skill, int32_t level);              // 0x1001d3c0; level 0 is basic
    void Spell(int x, int y, int32_t spell);                                      // 0x1001d500
    // Rows of what is there, in the middle; places: how many (-1: counted).
    void Resources(int y, const int32_t amounts[game::kResourceCount], int places = -1);             // 0x1001d010
    void Army(int y, const int32_t types[game::kArmySlotCount], const int32_t counts[game::kArmySlotCount], int places = -1, bool yellow = false);  // 0x1001d0a0
    // Rows of 7 spells or 8 artifacts; the place under them.
    int Spells(int y, const std::vector<int32_t>& spells);                        // 0x1001d5f0
    int Artifacts(int y, const std::vector<int32_t>& artifacts);                  // 0x1001d6e0

    std::string GeneralLine(int line) const;  // genrltxt.txt
    void Text(const char* font, const std::string& text, int x, int y, int w, int h, int colour, uint32_t justify);
    void SmallText(const std::string& text, int x, int y, int w, int h, int colour, uint32_t justify);
    void Picture(const char* def, int frame, int x, int y, int w, int h);
    void Portrait(int x, int32_t hero, bool large, int y = kFirstRow, bool blackFrame = false);  // 0x1001d7c0
    void Pale(int x, int y);                 // 0x1003a880: a spell's place, for one the guild does not offer yet
    void Frame(int x, int y, int w, int h);  // 0x1003a7e0 in the windows' colour

    const SodSpDialogWorld& world;
    Ui& ui;
    Bitmap16 image;
};

// 0x100397a0: the window's place, beside the pointer.
void PlaceSodSpDialog(Window& window, const SodSpDialogWorld& world);

// The picture shown there while the button is held (0x5f4b90).
class SodSpPictureWindow : public Window {
public:
    explicit SodSpPictureWindow(SodSpCanvas& canvas);
};

// What a function answers: the window was shown, the original's own view follows, or the object's data lie outside the
// lists (the mod reads past them: nothing is shown).
enum class SodSpDialogResult { kShown, kOriginal, kNotReproduced };

// 0x10022960: Alt alone is held, one player's game, the map maker allows it.
bool SodSpDialogsOn(int qualifiers);
// 0x10022fb0 for a cell of the map.
SodSpDialogResult SodSpObjectDialog(const SodSpDialogWorld& world, int32_t cellIndex);

}  // namespace h3::ui::screens
