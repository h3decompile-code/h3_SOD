#include "h3/ui/screens/sodsp_find_window.h"

#include <iterator>

#include "h3/content/ids.h"
#include "h3/content/text.h"
#include "h3/res/lod.h"
#include "h3/res/resources.h"
#include "h3/res/text_color.h"
#include "h3/ui/hd_box.h"
#include "h3/ui/layout.h"
#include "h3/ui/sprite.h"

namespace h3::ui::screens {

namespace {
using content::ObjectType;
using content::Raw;

constexpr int kWidth = 0x1f2, kHeight = 0x25f;
constexpr int kStatusX = 8, kStatusRise = 0x1a, kStatusHeight = 0x13, kMiddle = 5, kTextStyle = 8;
constexpr int kRow = 10, kCellX = 0x13, kCellY = 0x23, kStepX = 0x2e, kStepY = 0x1f, kCellW = 0x2c, kCellH = 0x1d;
constexpr int kPictureW = 0x2a, kPictureH = 0x1b;
constexpr int kEverywhereX = 0x13, kTellNoneX = 0x43, kChecksY = 0x21f;
constexpr int kEventsX = 0x1a3, kButtonsY = 0x218, kEventsW = 0x3c, kEventsH = 0x20, kEventStates = 3;
constexpr int kOkX = 0xd8;
constexpr int kPictureType = 0x800, kAcceptStyle = 2, kKeyE = 0x12, kKeyEnter = 0x1c;
constexpr int32_t kFrameColour = 0xe8d478;  // RRGGBB
constexpr int kFrameThickness = 2;
constexpr int kBoxHint = 4;                  // normalDialog: while the right button is held
constexpr int kLineAccept = 0x964 / 4;       // genrltxt.txt

std::unique_ptr<res::Def> ReadDef(const res::LodArchive& lod, const char* name, const res::ResourceContext& ctx) {
    const int index = lod.FindIndex(name);
    std::vector<uint8_t> data;
    if (index < 0 || !lod.Read(index, data)) return nullptr;
    return res::ParseDef(data.data(), data.size(), name, ctx.format, nullptr);
}

// A bitmapBorder16 with a bitmap made for it.
class Picture : public Border {
public:
    Picture(Ui& u, int x, int y, int w, int h, int id) : Border(u, x, y, w, h, id, kPictureType), bitmap(w, h) {
        bitmap.FillRect(0, 0, w, h, 0);
    }
    void Draw() const override { bitmap.Draw(0, 0, width, height, ui.Screen(), ScreenX(), ScreenY(), false); }
    Bitmap16 bitmap;
};

// The button of the hidden events: its pictures come from SoD_SP's archive.
class EventsButton : public Button {
public:
    EventsButton(Ui& u, int x, int y, int w, int h, int id, std::unique_ptr<res::Def> pictures, int normal, int selected)
        : Button(u, x, y, w, h, id, pictures ? "iOkay.def" : "sysopchk.def", normal, selected, false, kKeyE, kAcceptStyle),
          loaded_(icon), pictures_(std::move(pictures)) {
        if (pictures_) icon = pictures_.get();
    }
    ~EventsButton() override { icon = loaded_; }

private:
    res::Def* loaded_;
    std::unique_ptr<res::Def> pictures_;
};

// The pictures in their order: every subtype of a type (count > 0) or the type itself.
struct Run {
    ObjectType type;
    int subtypes = 0;
};
using T = ObjectType;
constexpr int kDwellingLevels = 7, kBanks = 7;
constexpr Run kRuns[] = {
    {T::Keymaster, 8}, {T::QuestGuard}, {T::SeerHut}, {T::BorderGate, 8}, {T::Garrison, 2}, {T::BorderGuard, 8},
    {T::AltarOfSacrifice}, {T::Sirens}, {T::Mine, 8}, {T::Lighthouse}, {T::FountainOfFortune},
    {T::CreatureGenerator1, kDwellingLevels}, {T::CoverOfDarkness}, {T::Whirlpool}, {T::SubterraneanGate},
    {T::MonolithOneWayEntrance, 8}, {T::WateringHole}, {T::SwanPond}, {T::MonolithOneWayExit, 8}, {T::RallyFlag},
    {T::Oasis}, {T::MonolithTwoWay, 8}, {T::FountainOfYouth}, {T::Stables}, {T::CreatureBank, kBanks}, {T::DragonUtopia},
    {T::Crypt}, {T::Pyramid}, {T::Artifact, 4}, {T::SpellScroll}, {T::PandorasBox}, {T::Event}, {T::Grail},
    {T::ShipwreckSurvivor}, {T::WarriorsTomb}, {T::Hero}, {T::Prison}, {T::Corpse}, {T::University}, {T::WitchHut},
    {T::Scholar}, {T::DerelictShip}, {T::Shipwreck}, {T::Windmill}, {T::WaterWheel}, {T::Arena}, {T::StarAxis},
    {T::GardenOfRevelation}, {T::MarlettoTower}, {T::MercenaryCamp}, {T::SchoolOfMagic}, {T::SchoolOfWar},
    {T::LibraryOfEnlightenment}, {T::LearningStone}, {T::TreeOfKnowledge}, {T::MagicWell}, {T::MagicSpring},
    {T::ShrineOfMagicIncantation}, {T::ShrineOfMagicGesture}, {T::ShrineOfMagicThought}, {T::HutOfMagi},
    {T::Cartographer, 3}, {T::Mermaid}, {T::Obelisk}, {T::PillarOfFire}, {T::IdolOfFortune}, {T::Temple},
    {T::MysticalGarden}, {T::FaerieRing}, {T::DenOfThieves}, {T::FreelancersGuild}, {T::BlackMarket},
    {T::TradingPost}, {T::Town}, {T::Tavern}, {T::HillFort}, {T::Sanctuary}, {T::Sign}, {T::OceanBottle},
    {T::WarMachineFactory}, {T::RefugeeCamp}, {T::Buoy}, {T::Resource}, {T::Campfire}, {T::TreasureChest},
    {T::Flotsam}, {T::SeaChest}, {T::LeanTo}, {T::Wagon}, {T::Monster},
};
constexpr int CountPictures() {
    int n = 0;
    for (const Run& r : kRuns) n += r.subtypes ? r.subtypes : 1;
    return n;
}
static_assert(CountPictures() == SodSpFindWindow::kObjects);

}  // namespace

SodSpFindKind SodSpFindKindOf(int id) {
    int at = id - SodSpFindWindow::kObject0;
    if (at < 0) return {};
    for (const Run& r : kRuns) {
        const int n = r.subtypes ? r.subtypes : 1;
        if (at < n) return {Raw(r.type), r.subtypes ? at : -1};
        at -= n;
    }
    return {};
}

std::string SodSpFindName(const advmap::HoverTexts& t, int id) {
    const SodSpFindKind kind = SodSpFindKindOf(id);
    if (kind.type == -1 || !t.objectNames) return {};
    const std::string object = t.objectNames[kind.type];
    const size_t sub = size_t(kind.subtype);
    switch (ObjectType(kind.type)) {
    case T::Keymaster:
    case T::BorderGate:
    case T::BorderGuard: return t.tentColors[sub] + (" " + object);
    case T::Garrison:
        if (kind.subtype == 0) return object;
        return (*t.spells)[Raw(content::SpellId::AntiMagic)].name + " " + object;
    case T::Mine: return t.mines[sub];
    case T::CreatureGenerator1: {
        // "Creature Generator 1": the level in the digit's place.
        std::string name = object;
        const size_t digit = name.find('1');
        if (digit != std::string::npos) name[digit] = char('1' + kind.subtype);
        return name;
    }
    case T::MonolithOneWayEntrance:
    case T::MonolithOneWayExit:
    case T::MonolithTwoWay: return object + " (" + std::to_string(kind.subtype) + ")";
    case T::CreatureBank: return t.bankNames && sub < t.bankNames->size() ? (*t.bankNames)[sub] : std::string();
    default: return object;
    }
}

SodSpFindWindow::SodSpFindWindow(ScreenWorld& w, mod::SodSpFind& find, const advmap::HoverTexts& texts, const std::string& archive)
    : AdvPopup(w, 0, 0, kWidth, kHeight, kWinSaveBackground | kWinShadowed), find_(find), texts_(texts) {
    fullScreen = true;  // taller than 600
    x = (Layout().w - width) >> 1;
    y = (Layout().h - height) >> 1;
    std::unique_ptr<res::Def> pictures, events;
    res::LodArchive lod;
    if (!archive.empty() && lod.Open(archive)) {
        pictures = ReadDef(lod, "FindMe.def", *ui.res);
        events = ReadDef(lod, "FMEvent.def", *ui.res);
    }
    Own(std::make_unique<HdBox>(ui, 0, 0, width, height, 0, world.localPlayer, true));
    status_ = Own(std::make_unique<BitmapBackedTextWidget>(ui, kStatusX, height - kStatusRise, width - kStatusX - kStatusX, kStatusHeight,
                                                           "", "smalfont.fnt", "HD_TStat.pcx", kColorPrimary, 0, kMiddle,
                                                           kTextStyle));
    for (int i = 0; i < kObjects; ++i) {
        auto* cell = Own(std::make_unique<Picture>(ui, i % kRow * kStepX + kCellX, i / kRow * kStepY + kCellY, kCellW, kCellH,
                                                   kObject0 + i));
        if (pictures)
            SpriteDraw(*pictures, ui.blend, 0, i, 0, 0, kPictureW, kPictureH, cell->bitmap, 1, 1, false, true);
    }
    const auto check = [&](int cx, int id, bool on) {
        auto* c = Own(std::make_unique<IconWidget>(ui, cx, kChecksY, 0, 0, id, "sysopchk.def", on ? 1 : 0, 0, false, 0,
                                                   IconWidget::kPlain));
        if (c->sprite) c->width = int16_t(c->sprite->width), c->height = uint16_t(c->sprite->height);
        return c;
    };
    everywhere_ = check(kEverywhereX, kEverywhere, find_.everywhere);
    tellNone_ = check(kTellNoneX, kTellNone, find_.tellNone != 0);
    const int state = mod::SodSpSessionState().findMe;
    events_ = Own(std::make_unique<EventsButton>(ui, kEventsX, kButtonsY, kEventsW, kEventsH, kEvents, std::move(events), state,
                                                 (state + 1) % kEventStates));
    BitmapBorder* edge = Own(std::make_unique<BitmapBorder>(ui, kOkX - 1, kButtonsY - 1, 0, 0, 0, "Box64x30.pcx", kPictureType));
    if (edge->image) edge->width = int16_t(edge->image->pcx.width), edge->height = uint16_t(edge->image->pcx.height);
    Button* ok = Own(std::make_unique<Button>(ui, kOkX, kButtonsY, 0, 0, kOk, "iOkay.def", 0, 1, true, kKeyEnter, kAcceptStyle));
    if (ok->icon) ok->width = int16_t(ok->icon->width), ok->height = uint16_t(ok->icon->height);
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

void SodSpFindWindow::Update(const Widget& w) { ui.wm->UpdateScreen(x + w.x, y + w.y, w.width, w.height); }

void SodSpFindWindow::Show(const Widget& w) {
    w.Draw();
    Update(w);
}

std::string SodSpFindWindow::HintOf(int id) const {
    switch (id) {
    case kEverywhere: return content::CoreGameText("sodsp.find.everywhereHint");
    case kTellNone: return content::CoreGameText("sodsp.find.tellNoneHint");
    case kEvents: return content::CoreGameText("sodsp.find.events");
    case kOk: return world.General(kLineAccept);
    default: return SodSpFindName(texts_, id);
    }
}

// A picture under the pointer is framed; the status line tells its name.
void SodSpFindWindow::Hover(Widget* w) {
    if (w != framed_ && framed_) {
        Show(*framed_);
        framed_ = nullptr;
    }
    if (!w) return;
    if (w != framed_ && w->id >= kObject0 && w->id < kObject0 + kObjects) {
        ui.Screen().FrameInside(x + w->x, y + w->y, w->width, w->height, kFrameThickness, kFrameColour);
        Update(*w);
        framed_ = w;
    }
    status_->SetText(HintOf(w->id).c_str());
    Show(*status_);
}

void SodSpFindWindow::Choose(int id, Message& msg) {
    find_.chosen = id;
    switch (id) {
    case kEverywhere:
        ui.host->ClickSound();
        find_.everywhere = !find_.everywhere;
        everywhere_->frame = find_.everywhere;
        Show(*everywhere_);
        return;
    case kTellNone:
        ui.host->ClickSound();
        find_.tellNone = find_.tellNone == 0 ? 1 : 0;
        tellNone_->frame = find_.tellNone;
        Show(*tellNone_);
        return;
    case kEvents: {
        int32_t& state = mod::SodSpSessionState().findMe;
        state = (state + 1) % kEventStates;
        events_->normalFrame = state;
        events_->selectedFrame = (state + 1) % kEventStates;
        Show(*events_);
        return;
    }
    default: break;
    }
    const SodSpFindKind kind = SodSpFindKindOf(id);
    if (kind.type == -1) return;
    find_.type = kind.type, find_.subtype = kind.subtype;
    ExitDialog(msg);
}

int SodSpFindWindow::WindowHandler(Message& msg) {
    if (msg.id == kMsgMouseMove) {
        Hover(FindWidgetPtr(msg.mouseX, msg.mouseY));
        return 0;
    }
    if (msg.id != kMsgWidget) return 0;
    if (msg.codeX == kEvRightSelect) {
        std::string text;
        if (msg.codeY >= kObject0 && msg.codeY < kObject0 + kObjects) text = content::CoreGameText("sodsp.find.object");
        else if (msg.codeY == kEverywhere) text = content::CoreGameText("sodsp.find.everywhere");
        else if (msg.codeY == kTellNone) text = content::CoreGameText("sodsp.find.tellNone");
        else if (msg.codeY == kEvents || msg.codeY == kOk) text = HintOf(msg.codeY);
        else return 0;
        NormalDialogArgs box;
        box.text = text, box.type = kBoxHint;
        world.host->NormalDialog(box);
        return 0;
    }
    if (msg.codeX != kEvDeselect) return 0;
    Choose(msg.codeY, msg);
    return find_.type != -1 ? kForward : 0;
}

}  // namespace h3::ui::screens
