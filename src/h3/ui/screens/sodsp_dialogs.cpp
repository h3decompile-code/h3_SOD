#include "h3/ui/screens/sodsp_dialogs.h"

#include <algorithm>
#include <array>

#include "h3/map/map_ids.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_state.h"
#include "h3/ui/advmap/adv_cells.h"
#include "h3/ui/combat/sodsp_queue.h"
#include "h3/ui/hd_box.h"
#include "h3/ui/layout.h"
#include "h3/ui/message.h"
#include "h3/ui/screens/sodsp_dialogs_impl.h"
#include "h3/ui/sprite.h"

namespace h3::ui::screens {

using namespace sodsp;

namespace {
constexpr const char *kTitleFont = "medfont.fnt", *kSmallFont = "tiny.fnt";
constexpr const char *kCreatures = "cprsmall.def", *kResources = "resource.def", *kArtifacts = "artifact.def",
                     *kSecondary = "secskill.def", *kPrimary = "pskil42.def", *kSpells = "spellint.def";
constexpr int kTitleY = 0xe, kTitleHeight = 0x26;
constexpr int kSmall = 0x20, kLarge = 0x2c;       // the sides of the pictures
constexpr int kCountHeight = 0x14, kCountGap = 2;
constexpr int kCreatureFrame0 = 2;                // cprsmall.def: creature t is the frame t + 2
constexpr int kSlotBack = 0, kSlotEdge = 1;       // cprsmall.def's empty slot and its edge
constexpr int kArtifactEdge = 0x90;               // artifact.def's edge of a chosen one
constexpr int kEmptySlot = 0;                     // secskill.def's empty place
constexpr int kLevels = 3;                        // of a secondary skill, three frames each
constexpr int kPrimaryHalf = 0x15, kSpellHalf = 0x18;
constexpr int kSpellsInRow = 7, kSpellStepX = 0x34, kSpellStepY = 0x2a;
constexpr int kArtifactsInRow = 8, kArtifactStepY = 0x30;
constexpr int kTextNothing = 508;                 // genrltxt.txt: nothing here
constexpr int kTextX = 0x14, kObjectTypes = 232;
constexpr uint32_t kFrameColour = 0xe8d478;       // RRGGBB
constexpr int kKeepRight = 200, kKeepBottom = 0x30;  // the window's distance from the screen's edges
}  // namespace

int SodSpCanvas::TitleWidth(const SodSpDialogWorld& w, const std::string& title, int least) {
    Ui& ui = *w.quick->screens->ui;
    res::Font* font = ui.GetFont(kTitleFont);
    const int width = font ? font->LongestLineWidth(title.c_str()) : 0;
    ui.Dispose(font);
    return std::max(width + kEdges, least);
}

SodSpCanvas::SodSpCanvas(const SodSpDialogWorld& w, int width, int height, const std::string& title)
    : world(w), ui(*w.quick->screens->ui), image(width, height) {
    HdBox::DrawOn(image, ui, 0, 0, width, height, w.quick->screens->localPlayer, false);
    Text(kTitleFont, title, 0, kTitleY, width, kTitleHeight, kTitleColour, kCentreAll);
}

void SodSpCanvas::Text(const char* fontName, const std::string& text, int x, int y, int w, int h, int colour, uint32_t justify) {
    res::Font* font = ui.GetFont(fontName);
    if (!font) return;
    bool hung = false, notReproduced = false;
    font->DrawBoundedString(text.c_str(), image.Text(), x, y, w, h, colour, justify, -1, &hung, &notReproduced);
    if (hung || notReproduced) ++ui.textNotReproduced;
    ui.Dispose(font);
}

void SodSpCanvas::SmallText(const std::string& text, int x, int y, int w, int h, int colour, uint32_t justify) {
    Text(kSmallFont, text, x, y, w, h, colour, justify);
}

void SodSpCanvas::Picture(const char* name, int frame, int x, int y, int w, int h) {
    res::Def* def = ui.GetSprite(name);
    if (!def) return;
    SpriteDraw(*def, ui.blend, 0, frame, 0, 0, w, h, image, x, y, false, true);
    ui.Dispose(def);
}

constexpr int kAround = 2;  // a frame of one pixel on both sides
void SodSpCanvas::Portrait(int x, int32_t hero, bool large, int y, bool blackFrame) {
    const std::vector<game::HeroState>& heroes = world.quick->screens->game->heroes;
    if (hero < 0 || size_t(hero) >= heroes.size()) return;
    res::Pcx8Resource* picture = ui.GetBitmap816(world.quick->screens->Portrait(heroes[size_t(hero)].picture, large));
    if (!picture) return;
    const int w = picture->pcx.width, h = picture->pcx.height;
    if (x == kCentre) x = (Width() - w) >> 1;
    DrawPcx8(picture->pcx, 0, 0, w, h, image, x, y, false);
    ui.Dispose(picture);
    if (blackFrame) image.FrameInside(x - 1, y - 1, w + kAround, h + kAround, 1, 0);
    else Frame(x - 1, y - 1, w + kAround, h + kAround);
}

// Every colour goes four fifths of the way to the brightest of the three.
void SodSpCanvas::Pale(int x, int y) {
    constexpr int kSpellW = 48, kSpellH = 36, kPart = 4, kParts = 5;
    constexpr uint32_t kByte = 0xff, kFive = 0x1f, kSix = 0x3f;  // the largest of 8, 5 and 6 bits
    constexpr uint32_t kColours = 0xffffff;
    constexpr int kRedShift = 16, kGreenShift = 8, kRed565 = 11, kGreen565 = 5, kLostOfFive = 3, kLostOfSix = 2;
    if (x < 0 || y < 0) return;
    const int right = std::min(x + kSpellW, Width()), bottom = std::min(y + kSpellH, Height());
    const auto paled = [](uint32_t r, uint32_t g, uint32_t b) {
        const uint32_t most = std::max({r, g, b});
        const auto one = [&](uint32_t v) { return v + (most - v) * kPart / kParts; };
        return std::array<uint32_t, 3>{one(r), one(g), one(b)};
    };
    for (int row = y; row < bottom; ++row)
        for (int column = x; column < right; ++column) {
            if (image.Deep()) {
                uint32_t& p = *image.Row<uint32_t>(column, row);
                const auto [r, g, b] = paled(p >> kRedShift & kByte, p >> kGreenShift & kByte, p & kByte);
                p = (p & ~kColours) | r << kRedShift | g << kGreenShift | b;
            } else {
                uint16_t& p = *image.Row<uint16_t>(column, row);
                const auto widened = [](uint32_t v, uint32_t top) { return (v * kByte + top / 2) / top; };
                const auto [r, g, b] = paled(widened(p >> kRed565, kFive), widened(p >> kGreen565 & kSix, kSix), widened(p & kFive, kFive));
                p = uint16_t((r >> kLostOfFive) << kRed565 | (g >> kLostOfSix) << kGreen565 | b >> kLostOfFive);
            }
        }
}

void SodSpCanvas::Frame(int x, int y, int w, int h) { image.FrameInside(x, y, w, h, 1, kFrameColour); }

void SodSpCanvas::Creature(int x, int y, int32_t creature, int32_t count, bool yellow) {
    if (x == kCentre) x = (Width() >> 1) - (kSmall >> 1);
    for (int frame : {kSlotBack, creature + kCreatureFrame0, kSlotEdge}) Picture(kCreatures, frame, x, y, kSmall, kSmall);
    SmallText(SodSpShortNumber(count), x, y + kSmall, kSmall, kCountHeight, yellow ? kYellow : kColorPrimary, kCentreAcross);
}

void SodSpCanvas::Resource(int x, int y, int32_t resource, int32_t amount) {
    if (x == kCentre) x = (Width() >> 1) - (kSmall >> 1);
    Picture(kCreatures, kSlotBack, x, y, kSmall, kSmall);
    Picture(kResources, resource, x, y, kSmall, kSmall);
    Picture(kCreatures, kSlotEdge, x, y, kSmall, kSmall);
    SmallText(SodSpShortNumber(amount), x, y + kSmall, kSmall, kCountHeight, kColorPrimary, kCentreAcross);
}

void SodSpCanvas::Artifact(int x, int y, int32_t artifact) {
    if (x == kCentre) x = (Width() >> 1) - (kLarge >> 1);
    Picture(kSecondary, kEmptySlot, x, y, kLarge, kLarge);
    if (artifact != kEmpty) Picture(kArtifacts, artifact, x, y, kLarge, kLarge);
    Picture(kArtifacts, kArtifactEdge, x, y, kLarge, kLarge);
}

void SodSpCanvas::Nothing(int y) {
    Artifact(kCentre, y, kEmpty);
    res::Font* font = ui.GetFont(kSmallFont);
    const int height = font ? font->Height() + kCountGap : 0;
    ui.Dispose(font);
    SmallText(GeneralLine(kTextNothing), kTextX, y + kLargeStep, Width() - kEdges, height, kColorPrimary, kCentreAll);
}

void SodSpCanvas::PrimarySkill(int x, int y, int frame, int32_t value, bool number) {
    if (x == kCentre) x = (Width() >> 1) - kPrimaryHalf;
    res::Def* def = ui.GetSprite(kPrimary);
    if (!def) return;
    const int w = int(def->width), h = int(def->height);
    ui.Dispose(def);
    Picture(kPrimary, frame, x, y, w, h);
    Frame(x - 1, y - 1, w + kAround, h + kAround);
    if (number) SmallText(SodSpShortNumber(value), x, y + h + kCountGap, w, kCountHeight, kColorPrimary, kCentreAcross);
}

void SodSpCanvas::SecondarySkill(int x, int y, int32_t skill, int32_t level) {
    if (x == kCentre) x = (Width() >> 1) - (kLarge >> 1);
    Picture(kSecondary, level + kLevels * (skill + 1), x, y, kLarge, kLarge);
    Picture(kArtifacts, kArtifactEdge, x, y, kLarge, kLarge);
}

void SodSpCanvas::Spell(int x, int y, int32_t spell) {
    if (x == kCentre) x = (Width() >> 1) - kSpellHalf;
    res::Def* def = ui.GetSprite(kSpells);
    if (!def) return;
    const int w = int(def->width), h = int(def->height);
    ui.Dispose(def);
    Picture(kSpells, spell + 1, x, y, w, h);
    Frame(x - 1, y - 1, w + kAround, h + kAround);
}

void SodSpCanvas::Resources(int y, const int32_t amounts[kSlots], int places) {
    if (places < 0) places = Filled(amounts);
    int x = (Width() - places * kSmallStep) >> 1;
    for (int i = 0; places && i < kSlots; ++i) {
        if (!amounts[i]) continue;
        Resource(x, y, i, amounts[i]);
        x += kSmallStep;
    }
}

void SodSpCanvas::Army(int y, const int32_t types[kSlots], const int32_t counts[kSlots], int places, bool yellow) {
    if (places < 0) places = Filled(counts);
    int x = (Width() - places * kSmallStep) >> 1;
    for (int i = 0; places && i < kSlots; ++i) {
        if (!counts[i]) continue;
        Creature(x, y, types[i], counts[i], yellow);
        x += kSmallStep;
    }
}

// Full rows first, then the rest (the last row is full when nothing is left over), each in the middle.
template <class F>
static int Grid(int width, int y, size_t count, int inRow, int stepX, int stepY, F&& draw) {
    for (size_t from = 0; from < count; from += size_t(inRow), y += stepY) {
        const int n = int(std::min(count - from, size_t(inRow)));
        int x = (width - n * stepX) >> 1;
        for (int i = 0; i < n; ++i, x += stepX) draw(x, y, from + size_t(i));
    }
    return y;
}

int SodSpCanvas::Spells(int y, const std::vector<int32_t>& spells) {
    return Grid(Width(), y, spells.size(), kSpellsInRow, kSpellStepX, kSpellStepY, [&](int x, int at, size_t i) { Spell(x, at, spells[i]); });
}

int SodSpCanvas::Artifacts(int y, const std::vector<int32_t>& artifacts) {
    return Grid(Width(), y, artifacts.size(), kArtifactsInRow, kLargeStep, kArtifactStepY,
                [&](int x, int at, size_t i) { Artifact(x, at, artifacts[i]); });
}

std::string SodSpCanvas::GeneralLine(int line) const {
    const res::TextFile* general = world.texts->general;
    return general && size_t(line) < general->Count() ? general->Line(size_t(line)) : "";
}

void PlaceSodSpDialog(Window& window, const SodSpDialogWorld& w) {
    window.fullScreen = true;
    window.x = std::min(std::max(w.mouseX, 0), Layout().w - window.width - kKeepRight);  // a window too large goes past the corner
    window.y = std::min(std::max(w.mouseY, 0), Layout().h - window.height - kKeepBottom);
}

SodSpPictureWindow::SodSpPictureWindow(SodSpCanvas& canvas)
    : Window(canvas.ui, 0, 0, canvas.Width(), canvas.Height(), kWinSaveBackground | kWinShadowed) {
    PlaceSodSpDialog(*this, canvas.world);
    AddWidget(Own(std::make_unique<PictureWidget>(ui, canvas.image)), -1);
}

bool SodSpDialogsOn(int qualifiers) {
    return mod::SodSpLoaded() && qualifiers == kModAlt && !mod::SodSpFeature(mod::kFeatureNoAltDetails) && !mod::Multiplayer();
}

namespace sodsp {

Result Show(SodSpCanvas& canvas) {
    SodSpPictureWindow window(canvas);
    if (!canvas.world.shown || !canvas.world.shown(canvas, window, false)) canvas.ui.wm->DoQuickView(&window);
    return Result::kShown;
}

SodSpCanvas Make(const Object& o, int least, int height) {
    return SodSpCanvas(o.world, SodSpCanvas::TitleWidth(o.world, o.title, least), height, o.title);
}

int Filled(const int32_t values[kSlots]) { return int(kSlots - std::count(values, values + kSlots, 0)); }

}  // namespace sodsp

SodSpDialogResult SodSpObjectDialog(const SodSpDialogWorld& w, int32_t cellIndex) {
    using T = content::ObjectType;
    map::NewMapGame& game = *w.quick->screens->game;
    const std::vector<map::MapCell>& cells = game.map.map.body.cells;
    if (cellIndex < 0 || size_t(cellIndex) >= cells.size()) return Result::kNotReproduced;
    const map::MapCell& cell = cells[size_t(cellIndex)];
    advmap::AdvMapWorld map;
    map.game = &game, map.mapWidth = w.mapWidth, map.mapHeight = w.mapHeight;
    const map::MapCell* entrance = advmap::TriggerCell(map, cell);
    Object o{w, "", 0, 0, 0};
    if (!entrance) {  // an event has no entrance
        if (cell.objectType != content::Raw(T::Event)) return Result::kOriginal;
        entrance = &cell;
    }
    o.type = entrance->objectType, o.subtype = entrance->objectSubtype, o.setup = entrance->setup;
    o.cell = int32_t(entrance - cells.data());
    if (entrance != &cell && T(o.type) == T::Hero) {  // another cell of an object a hero stands on
        if (o.setup == uint32_t(-1)) return Result::kOriginal;  // nobody
        if (o.setup >= game.heroes.size()) return Result::kNotReproduced;
        const game::HeroState& hero = game.heroes[o.setup];
        o.type = hero.objectTypeUnder, o.setup = uint32_t(hero.objectBelowSetup);
    }
    if (o.type < 0 || o.type >= kObjectTypes || !w.texts->objectNames) return Result::kOriginal;
    o.title = w.texts->objectNames[o.type];

    switch (T(o.type)) {
    case T::Artifact: return Artifact(o);
    case T::PandorasBox: return Box(o, false);
    case T::Event: return Box(o, true);
    case T::Campfire: return Campfire(o);
    case T::CreatureBank: return Bank(o, o.subtype);
    case T::DerelictShip: return Bank(o, map::kBankDerelictShip);
    case T::DragonUtopia: return Bank(o, map::kBankDragonUtopia);
    case T::Crypt: return Bank(o, map::kBankCrypt);
    case T::Shipwreck: return Bank(o, map::kBankShipwreck);
    case T::Corpse: return Corpse(o);
    case T::Flotsam: return Flotsam(o);
    case T::LeanTo: return LeanTo(o);
    case T::MysticalGarden: return Garden(o);
    case T::Resource: return Resource(o);
    case T::SeaChest: return SeaChest(o);
    case T::ShipwreckSurvivor: return Survivor(o);
    case T::SpellScroll: return Scroll(o);
    case T::TreasureChest: return Chest(o);
    case T::Wagon: return Wagon(o);
    case T::WarriorsTomb: return Tomb(o);
    case T::WaterWheel: return WaterWheel(o);
    case T::Windmill: return Windmill(o);
    case T::BlackMarket: return BlackMarket(o);
    case T::University: return University(o);
    case T::CreatureGenerator1:
    case T::CreatureGenerator4: return Dwelling(o);
    case T::Mine: return Mine(o);
    case T::Monster: return Monster(o);
    case T::OceanBottle:
    case T::Sign: return Sign(o);
    case T::Pyramid: return Pyramid(o);
    case T::RefugeeCamp: return RefugeeCamp(o);
    case T::Scholar: return Scholar(o);
    case T::ShrineOfMagicIncantation:
    case T::ShrineOfMagicGesture:
    case T::ShrineOfMagicThought: return Shrine(o);
    case T::TreeOfKnowledge: return TreeOfKnowledge(o);
    case T::WitchHut: return WitchHut(o);
    case T::Hero:
    case T::Prison: return Hero(o);
    case T::Tavern: return Tavern(o);
    case T::Town: return Town(o);
    case T::SeerHut: return SeerHut(o);
    case T::QuestGuard: return QuestGuard(o);
    default: return Result::kOriginal;
    }
}

}  // namespace h3::ui::screens
