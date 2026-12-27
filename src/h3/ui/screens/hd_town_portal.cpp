#include "h3/ui/screens/hd_town_portal.h"

#include "h3/adv/pathfinder.h"
#include "h3/content/ids.h"
#include "h3/game/town_state.h"
#include "h3/game/victory.h"
#include "h3/mod/hdplus.h"
#include "h3/ui/hd_box.h"

namespace h3::ui::screens {

namespace {
HdTownPortalWindow* g_window = nullptr;  // the scroll bar's function has no other way to it

constexpr int kWidth = 0x145, kHeight = 0x237;
constexpr int kRowX = 0x20, kRowY = 0xa3, kRowH = 0x20, kNameX = 0x56, kNameW = 200;
constexpr int kLineW = 0x105, kLineH = 2;
constexpr int kSliderX = 0x115, kSliderW = 0x10, kSliderPage = 0x12;
constexpr int kButtonY = 0x1e3, kOkX = 0x20, kCancelX = 0xe4, kButtonW = 0x40, kButtonH = 0x1e;
constexpr int kHeading = 7, kFree = 1, kOccupied = 8;  // the texts' colours
constexpr int kTownPortal = 9, kSpellFrame = 9, kGateFrame = 22;
constexpr int kTextChooseTown = 687;                  // genrltxt.txt
constexpr int kCastleGateRow = 0x26;                  // BldgSpec.txt: the Inferno's Castle Gate
constexpr int kInferno = content::Raw(content::TownType::Inferno), kCastleGateBuilding = 22;
constexpr int kTitleY = 0x20, kTitleH = 0x1e, kChooseX = 0x21, kChooseY = 0x8e, kChooseW = 0x106, kChooseH = 0x14;
constexpr int kSpellX = 0x79, kSpellY = 0x3d, kSpellW = 0x53, kSpellH = 0x3d;  // the picture: the spell's
constexpr int kGateX = 0x58, kGateY = 0x39, kGateW = 0x96, kGateH = 0x46;      // or the Castle Gate's
constexpr int kAcceptStyle = 2, kNameAlign = 4, kChooseId = 2;
constexpr int kKeyEnterCode = 0x1c, kKeyEscapeCode = 1;

void SliderMoved(int state, Window*) {
    if (g_window) g_window->Scroll(state);
}

const map::PlayerTowns& LocalTowns(const ScreenWorld& w) { return w.game->playerTowns[size_t(w.localPlayer & 7)]; }

// The local player's towns, a broken entry left out (HD would read past the towns).
template <class F>
void EachLocalTown(const ScreenWorld& w, F f) {
    const map::PlayerTowns& own = LocalTowns(w);
    for (int i = 0; i < own.count && i < map::kPlayerTownCapacity; ++i) {
        const int id = own.towns[size_t(i)];
        if (id < 0 || size_t(id) >= w.game->towns.size()) {
            w.Refuse(__LINE__);
            continue;
        }
        f(id);
    }
}

// The other towns of the local player's team, in the game's order.
template <class F>
void EachAlliedTown(const ScreenWorld& w, F f) {
    const map::NewMapGame& g = *w.game;
    for (size_t i = 0; i < g.towns.size(); ++i) {
        const int owner = int8_t(g.towns[i].owner);
        if (owner != w.localPlayer && owner != -1 && game::OnSameTeam(g, w.localPlayer, owner)) f(int(i));
    }
}
}  // namespace

std::vector<int> HdTownPortalTowns(ScreenWorld& w) {
    std::vector<int> towns;
    EachLocalTown(w, [&](int id) { towns.push_back(id); });
    EachAlliedTown(w, [&](int id) { towns.push_back(id); });
    map::NewMapGame& g = *w.game;
    const int hero = g.players[size_t(w.localPlayer & 7)].currentHero;
    if (hero >= 0 && size_t(hero) < g.heroes.size()) {
        const game::HeroState& h = g.heroes[size_t(hero)];
        for (game::TownState& t : g.towns)  // game::getTownAt
            if (t.x == h.x && t.y == h.y && t.z == h.z) {
                t.visitingHero = hero;
                break;
            }
    }
    return towns;
}

std::vector<int> HdCastleGateTowns(const ScreenWorld& w) {
    std::vector<int> towns;
    const auto hasGate = [&](int id) {
        const game::TownState& t = w.game->towns[size_t(id)];
        return int8_t(t.type) == kInferno && ((t.builtIncluded >> kCastleGateBuilding) & 1);
    };
    EachLocalTown(w, [&](int id) {
        if (hasGate(id)) towns.push_back(id);
    });
    if (mod::HdPlus()) EachAlliedTown(w, [&](int id) {  // 0x011167dc: `<HD+> = 1`
        if (hasGate(id)) towns.push_back(id);
    });
    return towns;
}

HdTownPortalWindow::HdTownPortalWindow(ScreenWorld& w, bool castleGate, std::vector<int> list)
    : AdvPopup(w, Layout().CentredX(kWidth), Layout().CentredY(kHeight), kWidth, kHeight,
               kWinSaveBackground | kWinShadowed),
      towns(std::move(list)), castleGate_(castleGate) {
    exitCommand = 0;  // HD's vtable 0x011149e0 (hd_adv_menu.cpp)
    g_window = this;
    Own(std::make_unique<HdBox>(ui, 0, 0, width, height, 0, world.localPlayer, true));
    const game::GameTexts& texts = world.db->texts;
    std::string title;
    ui.host->SetPointer(0);
    if (!castleGate_) {
        title = world.db->spells[kTownPortal].name;
    } else {
        const auto* special = texts.Table(game::TextTableId::SpecialBuildings).res;
        if (special && special->table.Rows() > kCastleGateRow) title = special->table.Cell(kCastleGateRow, 0);
    }
    Own(std::make_unique<TextWidget>(ui, 0, kTitleY, width, kTitleH, title.c_str(), "bigfont.fnt", kHeading, 1, 1, 0, 0));
    if (!castleGate_)
        Own(std::make_unique<IconWidget>(ui, kSpellX, kSpellY, kSpellW, kSpellH, kIcon, "SpellScr.def", kSpellFrame, 0, false, 0,
                                         IconWidget::kPlain));
    else
        Own(std::make_unique<IconWidget>(ui, kGateX, kGateY, kGateW, kGateH, kIcon, "hallinfr.def", kGateFrame, 0, false, 0,
                                         IconWidget::kPlain));
    Own(std::make_unique<TextWidget>(ui, kChooseX, kChooseY, kChooseW, kChooseH, world.General(kTextChooseTown),
                                     "smalfont.fnt", 1, kChooseId, 1,
                                     0, 0));
    for (int i = 0; i <= kRows; ++i)
        Own(std::make_unique<BitmapBorder>(ui, kRowX, kRowY - 1 + i * kRowH, kLineW, kLineH, 0, "stripe3d.pcx", kPictureBorder));
    auto icon = [&](int i, int id, const char* def, int frame) {
        IconWidget* p = Own(std::make_unique<IconWidget>(ui, kRowX, kRowY + i * kRowH, 0, 0, id, def, frame, 0, false, 0,
                                                         IconWidget::kPlain));
        if (p->sprite) p->width = int16_t(p->sprite->width), p->height = uint16_t(p->sprite->height);
    };
    for (int i = 0; i < kRows; ++i) {
        if (i >= Shown()) {
            icon(i, kPicture0 + i, "itpa.def", 0);
            continue;
        }
        const game::TownState& t = Town(i);
        icon(i, kPicture0 + i, "itpa.def", game::TownPortraitFrame(t, true));
        Own(std::make_unique<TextWidget>(ui, kNameX, kRowY + i * kRowH, kNameW, kRowH, t.name.c_str(), "smalfont.fnt",
                                         t.visitingHero != -1 ? kOccupied : kFree, kName0 + i, kNameAlign, 0, 0));
        icon(i, kFrame0 + i, "tp_sel.def", 0);
    }
    Slider* slider = Own(std::make_unique<Slider>(ui, kSliderX, kRowY, kSliderW, kRows * kRowH, kSlider,
                                                  int(towns.size()) - kRows + 1, &SliderMoved, Slider::kBrown, kSliderPage,
                                                  false));
    if (int(towns.size()) < kRows) slider->Enable(false);
    for (int x : {kOkX, kCancelX}) {
        BitmapBorder* b = Own(std::make_unique<BitmapBorder>(ui, x - 1, kButtonY - 1, 0, 0, 0, "Box64x30.pcx", kPictureBorder));
        if (b->image) b->width = int16_t(b->image->pcx.width), b->height = uint16_t(b->image->pcx.height);
    }
    Own(std::make_unique<Button>(ui, kOkX, kButtonY, kButtonW, kButtonH, kOk, "iOkay.def", 0, 1, false, kKeyEnterCode,
                                 kAcceptStyle));
    Own(std::make_unique<Button>(ui, kCancelX, kButtonY, kButtonW, kButtonH, kCancel, "iCancel.def", 0, 1, false,
                                 kKeyEscapeCode, kAcceptStyle));
    for (Widget* wd : widgets) AddWidget(wd, -1);
    GetWidget(kOk)->Enable(false);
}

HdTownPortalWindow::~HdTownPortalWindow() {
    if (g_window == this) g_window = nullptr;
}

void HdTownPortalWindow::MarkChosen() {
    for (int i = 0; i < Shown(); ++i)
        static_cast<IconWidget*>(GetWidget(kFrame0 + i))->frame = chosen >= 0 && top + i == chosen ? 1 : 0;
}

void HdTownPortalWindow::Scroll(int first) {
    top = first;
    for (int i = 0; i < Shown() && top + i < int(towns.size()); ++i) {
        const game::TownState& t = Town(top + i);
        static_cast<IconWidget*>(GetWidget(kPicture0 + i))->frame = game::TownPortraitFrame(t, true);
        TextWidget* name = static_cast<TextWidget*>(GetWidget(kName0 + i));
        name->SetText(t.name.c_str());
        name->color = t.visitingHero != -1 ? kOccupied : kFree;
    }
    MarkChosen();
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

int HdTownPortalWindow::WindowHandler(Message& msg) {
    const int result = AdvPopup::WindowHandler(msg);
    if (result && msg.id != kMsgWidget) return result;
    if (msg.id != kMsgWidget) return kConsume;
    if (msg.codeX == kEvDeselect) {
        if (msg.codeY == kCancel) {
            if (!castleGate_ && showOnRadar) showOnRadar(-1);
            chosen = -1;
            return ExitDialog(msg);
        }
        if (msg.codeY == kOk) return ExitDialog(msg);
    }
    if (msg.codeX == kEvSelect && msg.codeY >= kFrame0 && msg.codeY < kFrame0 + Shown()) {
        chosen = top + msg.codeY - kFrame0;
        if (!castleGate_ && showOnRadar) showOnRadar(towns[size_t(chosen)]);
        GetWidget(kOk)->Enable(Town(chosen).visitingHero == -1);
        MarkChosen();
        DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    }
    return kConsume;
}

int HdTownPortalWindow::Run() {
    DoModal(false);
    return chosen >= 0 && size_t(chosen) < towns.size() ? towns[size_t(chosen)] : -1;
}

}  // namespace h3::ui::screens
