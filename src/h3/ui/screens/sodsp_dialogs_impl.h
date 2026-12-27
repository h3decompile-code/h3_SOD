#pragma once
// SoD_SP's Advanced Dialogs: what the files of sodsp_dialogs.h share.
#include <string>

#include "h3/ui/screens/sodsp_dialogs.h"
#include "h3/ui/widgets.h"

namespace h3::ui::screens::sodsp {

using Result = SodSpDialogResult;

// An object as the mod's functions get it.
struct Object {
    const SodSpDialogWorld& world;
    std::string title;
    int32_t type = 0, subtype = 0;
    uint32_t setup = 0;
    int32_t cell = 0;  // the cell the data are of (the entrance), an index into the map's

    map::NewMapGame& Game() const { return *world.quick->screens->game; }
    const map::MapObjects& Lists() const { return Game().map.map.objects; }
    uint32_t Bits(int from, uint32_t mask) const { return setup >> from & mask; }
};

constexpr int32_t kGold = content::Raw(content::Resource::Gold);
constexpr int kSlots = game::kArmySlotCount;  // an army's slots; as many resources
static_assert(kSlots == game::kResourceCount);
constexpr int kSmallStep = 0x22;             // creatures and resources in a row
constexpr int kLargeStep = 0x2e;             // artifacts and skills in a row
constexpr int kEdges = 0x28;                 // a row's or a title's distance from the window's sides, both
constexpr int kEmpty = SodSpCanvas::kEmpty, kMiddle = SodSpCanvas::kCentre, kFirstRow = SodSpCanvas::kFirstRow;
constexpr uint32_t kCentreAll = 5, kCentreAcross = 1;
constexpr int kTitleColour = 2, kYellow = 0xd, kRed = 0x1b;
constexpr uint32_t kArtifactBits = 0x3ff, kAmountBits = 0xf;
constexpr int kExperienceFrame = 4, kManaFrame = 3;  // pskil42.def after the primary skills; knowledge is the last

// pskil42.def's frame of a primary skill.
constexpr int kKnowledge = 3, kKnowledgeFrame = 5;
constexpr int PrimaryFrame(int32_t skill) { return skill == kKnowledge ? kKnowledgeFrame : skill; }

// The window's whole picture.
class PictureWidget : public Border {
public:
    PictureWidget(Ui& u, const Bitmap16& image) : Border(u, 0, 0, image.Width(), image.Height(), 0, kPictureBorder), image_(image) {}
    void Draw() const override { image_.Draw(0, 0, width, height, ui.Screen(), ScreenX(), ScreenY(), false); }

private:
    const Bitmap16& image_;
};

Result Show(SodSpCanvas& canvas);
// A window as wide as its title, at least `least`.
SodSpCanvas Make(const Object& o, int least, int height);
// How many of the seven are not 0.
int Filled(const int32_t values[kSlots]);

// The contents (sodsp_dialogs_contents.cpp).
Result Artifact(const Object& o);
Result Resource(const Object& o);
Result Scroll(const Object& o);
Result Campfire(const Object& o);
Result Corpse(const Object& o);
Result Flotsam(const Object& o);
Result LeanTo(const Object& o);
Result Garden(const Object& o);
Result SeaChest(const Object& o);
Result Survivor(const Object& o);
Result Chest(const Object& o);
Result Wagon(const Object& o);
Result Tomb(const Object& o);
Result WaterWheel(const Object& o);
Result Windmill(const Object& o);
Result Bank(const Object& o, int bank);
Result Box(const Object& o, bool event);

// Places and people (sodsp_dialogs_places.cpp).
Result BlackMarket(const Object& o);
Result University(const Object& o);
Result Dwelling(const Object& o);
Result Mine(const Object& o);
Result Monster(const Object& o);
Result Sign(const Object& o);
Result Pyramid(const Object& o);
Result RefugeeCamp(const Object& o);
Result Scholar(const Object& o);
Result Shrine(const Object& o);
Result TreeOfKnowledge(const Object& o);
Result WitchHut(const Object& o);
Result Hero(const Object& o);
Result Tavern(const Object& o);

// sodsp_dialogs_town.cpp
Result Town(const Object& o);

// Quests (sodsp_dialogs_quests.cpp).
Result SeerHut(const Object& o);
Result QuestGuard(const Object& o);

}  // namespace h3::ui::screens::sodsp
