// SoD_SP's panels beside the battle (sodsp_panels.h).
#include "h3/ui/combat/sodsp_panels.h"

#include <algorithm>

#include "h3/combat/battle_loop.h"
#include "h3/combat/turn.h"
#include "h3/ui/combat/combat_view.h"
#include "h3/mod/options.h"
#include "h3/res/lod.h"
#include "h3/res/text_color.h"
#include "h3/res/resources.h"
#include "h3/ui/hd_box.h"
#include "h3/ui/hd_pictures.h"
#include "h3/ui/layout.h"
#include "h3/ui/message.h"
#include "h3/ui/sprite.h"

namespace h3::ui {

namespace {

constexpr int kPanelTop = -4, kPanelHeight = 0x276;
constexpr int kQuickX = -0x3f, kQuickWidth = 0x3c;
constexpr int kSlotX = -0x3a, kSlotTop = 0x16, kSlotStep = 0x3c, kSlotWidth = 0x32, kSlotHeight = 0x26, kDigitX = -0x3c;
constexpr int kQueueX = 0x323, kQueueWidth = 0x36;
constexpr int kCellX = 0x329, kCellStep = 0x34, kCellWidth = 0x2a, kCellHeight = 0x32;
constexpr int kRoundX = 0x324, kRoundRise = 2, kRoundWidth = 0x2e, kRoundHeight = 0x20;
constexpr int kPortraitX = 5, kPortraitY = 4, kCountX = 1, kCountY = 0x22, kCountWidth = 0x29, kCountHeight = 0xf;
constexpr uint32_t kCentre = 1, kRight = 2, kBottom = 8;
constexpr uint32_t kDigitPlace = 10;    // right and bottom
constexpr int kTextStyle = 8;
constexpr int kFrameThickness = 2;
constexpr int32_t kActingCell = 0xffff00, kOtherCell = 0x00ffff, kSlotFrame = 0x00fcf8, kPickerFrame = 0xe8d478;  // RRGGBB
constexpr uint32_t kPictureType = 0x800, kPickerIconType = 0x10;
constexpr int32_t kPortraitFrameBias = 2;  // cprsmall.def: creature t is the frame t + 2

// The window's canvas exchanged for the whole surface while a panel widget draws or updates.
class OnSurface {
public:
    explicit OnSurface(Window& w) : canvas_(w.ui.wm, Canvas::kWhole), window_(w), whole_(w.fullScreen) {
        if (!whole_ && w.ui.wm) {
            const WindowManager::Rect at = w.ui.wm->CanvasRect(w.OwnCanvas());
            dx_ = at.x, dy_ = at.y;
        }
        window_.x += dx_, window_.y += dy_;
        window_.fullScreen = true;
    }
    ~OnSurface() {
        window_.x -= dx_, window_.y -= dy_;
        window_.fullScreen = whole_;
    }
    OnSurface(const OnSurface&) = delete;
    OnSurface& operator=(const OnSurface&) = delete;

private:
    WindowManager::CanvasScope canvas_;
    Window& window_;
    bool whole_;
    int dx_ = 0, dy_ = 0;
};

std::unique_ptr<res::Def> ReadDef(const res::LodArchive& lod, const char* name, const res::ResourceContext& ctx) {
    const int index = lod.FindIndex(name);
    std::vector<uint8_t> data;
    if (index < 0 || !lod.Read(index, data)) return nullptr;
    return res::ParseDef(data.data(), data.size(), name, ctx.format, nullptr);
}

}  // namespace

// A battle the computer plays for the player, a hidden one and one that is over have the panels without the order.
static bool ShowsOrder(const combat::Battle& b) { return !b.field.hidden && !b.options.goSolo && !combat::CombatIsOver(b); }

SodSpPanelSet SodSpPanelSet::Of(const Ui& ui, const combat::Battle& b) {
    using S = mod::Options::SodSp;
    SodSpPanelSet s;
    const ScreenLayout& l = Layout();
    if (!ui.hd || l.w < kMinWidth || l.h < kMinHeight || mod::Multiplayer()) return s;
    s.quick = mod::SodSp(&S::quickSpellPanel);
    s.queue = mod::SodSp(&S::battleQueuePanel);
    s.cells = s.queue && ShowsOrder(b);
    if (s.quick) mod::NoteChange("QuickSpellPanel");
    if (s.queue) mod::NoteChange("BattleQueuePanel");
    return s;
}

bool SodSpPanels::QuickOn() const { return set.quick && mod::SodSp(&mod::Options::SodSp::quickSpellPanel); }
bool SodSpPanels::QueueOn() const { return set.queue && mod::SodSp(&mod::Options::SodSp::battleQueuePanel); }

PanelPicture::PanelPicture(Ui& u, int x0, int y0, int w, int h, int id0)
    : Border(u, x0, y0, w, h, id0, kPictureType), picture(std::make_unique<Bitmap16>(w, h)) {
    picture->FillRect(0, 0, w, h, 0);
}

void PanelPicture::Draw() const {
    const OnSurface scope(*parent);
    picture->Draw(0, 0, width, height, ui.Screen(), ScreenX(), ScreenY(), false);
}

void PanelText::Draw() const {
    const OnSurface scope(*parent);
    TextWidget::Draw();
}

SodSpPanels::SodSpPanels(Ui& ui, Window& window, SodSpPanelSet panels, const std::string& archive)
    : set(panels), ui_(ui), window_(window) {
    if (set.quick) {
        spells_ = ui.GetSprite("spellint.def");
        quickBackground_ = AddBackground(kQuickX, kPanelTop, kQuickWidth, kPanelHeight, kQuickBackground);
        for (int i = 0; i < kQuickSlots; ++i) {
            Slot& s = slots_[size_t(i)];
            const int y = kSlotTop + i * kSlotStep;
            s.picture = window.Own(std::make_unique<PanelPicture>(ui, kSlotX, y, kSlotWidth, kSlotHeight, kQuickSlot0 + i));
            window.AddWidget(s.picture, -1);
            // The DLL draws spellint.def's frame 0 here and the slot's own at the first redraw.
            s.picture->picture->FrameInside(0, 0, kSlotWidth, kSlotHeight, 1, 0);
            DrawSlot(size_t(i));
            s.digit = AddText(kDigitX, y, kSlotWidth, kSlotHeight, std::to_string(QuickDigit(i)).c_str(), kQuickSlot0 + i,
                              kDigitPlace);
        }
        window.shadowLeft = kQuickShadow;
    }
    if (set.queue) {
        portraits_ = ui.GetSprite("cprsmall.def");
        tiny_ = ui.GetFont("tiny.fnt");
        res::LodArchive lod;
        if (!archive.empty() && lod.Open(archive)) {
            frames_ = ReadDef(lod, "BQframes.def", *ui.res);
            tower_ = ReadDef(lod, "BQturret.def", *ui.res);
        }
        queueBackground_ = AddBackground(kQueueX, kPanelTop, kQueueWidth, kPanelHeight, kQueueBackground);
        for (int i = 0; set.cells && i < kQueueCells; ++i) {
            Cell& c = cellWidgets_[size_t(i)];
            const int y = i * kCellStep;
            c.picture = window.Own(std::make_unique<PanelPicture>(ui, kCellX, y, kCellWidth, kCellHeight, kQueueCell0 + i));
            window.AddWidget(c.picture, -1);
            c.round = AddText(kRoundX, y - kRoundRise, kRoundWidth, kRoundHeight, "", 0, kRight);
            c.round->status = int16_t(c.round->status & ~kStActive);  // the pointer finds the picture under it
        }
        window.shadowRight = kQueueShadow;
    }
}

std::vector<Window::Part> SodSpPanels::Places() const {
    std::vector<Window::Part> all;
    if (set.quick) all.push_back({kQuickX, kPanelTop, kQuickWidth, kPanelHeight});
    if (set.queue) all.push_back({kQueueX, kPanelTop, kQueueWidth, kPanelHeight});
    return all;
}

void SodSpPanels::TakeOut() {
    std::vector<Widget*> all{quickBackground_, queueBackground_};
    for (const Slot& s : slots_) all.push_back(s.picture), all.push_back(s.digit);
    for (const Cell& c : cellWidgets_) all.push_back(c.picture), all.push_back(c.round);
    for (Widget* w : all) {
        if (!w) continue;
        window_.RemoveWidget(w);
        std::erase(window_.widgets, w);
    }
    window_.shadowLeft = window_.shadowRight = 0;
}

SodSpPanels::~SodSpPanels() {
    if (portraits_) ui_.Dispose(portraits_);
    if (spells_) ui_.Dispose(spells_);
    if (tiny_) ui_.Dispose(tiny_);
}

// 0x1003ab40, 0x1003ac30: the dialogs' background in tiles with HD's border inside the edge.
PanelPicture* SodSpPanels::AddBackground(int x, int y, int w, int h, int id) {
    PanelPicture* p = window_.Own(std::make_unique<PanelPicture>(ui_, x, y, w, h, id));
    Bitmap16& dst = *p->picture;
    if (res::Pcx8Resource* tile = ui_.GetBitmap816("DiBoxBck.pcx")) {
        const int tw = tile->pcx.width, th = tile->pcx.height;
        for (int ty = 0; ty < h; ty += th)
            for (int tx = 0; tx < w; tx += tw)
                DrawPcx8(tile->pcx, 0, 0, std::min(tw, w - tx), std::min(th, h - ty), dst, tx, ty, false);
        ui_.Dispose(tile);
    }
    constexpr int kEdge = HdPictures::kBorder, kBothEdges = 2 * kEdge;
    if (ui_.hd) ui_.hd->DrawBorder(dst, kEdge, kEdge, w - kBothEdges, h - kBothEdges);
    window_.AddWidget(p, -1);
    return p;
}

PanelText* SodSpPanels::AddText(int x, int y, int w, int h, const char* text, int id, uint32_t justify) {
    PanelText* t = window_.Own(std::make_unique<PanelText>(ui_, x, y, w, h, text, "Verd10B.fnt", kColorPrimary, id,
                                                           justify, 0, kTextStyle));
    window_.AddWidget(t, -1);
    return t;
}

int SodSpPanels::SlotOf(const Widget* w) {
    const int i = w ? w->id - kQuickSlot0 : -1;
    return i >= 0 && i < kQuickSlots ? i : -1;
}
int SodSpPanels::CellOf(const Widget* w) {
    const int i = w ? w->id - kQueueCell0 : -1;
    return i >= 0 && i < kQueueCells ? i : -1;
}

void SodSpPanels::Update(const Widget& w) const {
    const OnSurface scope(window_);
    ui_.wm->UpdateScreen(window_.x + w.x, window_.y + w.y, w.width, w.height);
}
void SodSpPanels::Show(const Widget& w) const {
    w.Draw();
    Update(w);
}
void SodSpPanels::Frame(const Widget& w, int32_t rgb) const {
    {
        const OnSurface scope(window_);
        ui_.Screen().FrameInside(window_.x + w.x, window_.y + w.y, w.width, w.height, kFrameThickness, uint32_t(rgb));
    }
    Update(w);
}

// --- the order of moves ---

void SodSpPanels::DrawCell(size_t i, const combat::Battle& b, int round) {
    const QueueCell& c = cells_[i];
    Bitmap16& dst = *cellWidgets_[i].picture->picture;
    const auto put = [&](const res::Def* d, int frame, int x, int y) {
        if (d) SpriteDraw(*d, ui_.blend, 0, frame, 0, 0, int(d->width), int(d->height), dst, x, y, false, true);
    };
    put(frames_.get(), c.player, 0, 0);
    const combat::BattleStack* s = c.stack.Null() ? nullptr : &b.At(c.stack);
    if (s && s->type == combat::kArrowTower && tower_) put(tower_.get(), 0, kPortraitX, kPortraitY);
    else put(portraits_, s ? s->type + kPortraitFrameBias : 0, kPortraitX, kPortraitY);
    if (s && tiny_) {
        const std::string text = SodSpQueueCellText(*s, mod::SodSp(&mod::Options::SodSp::battleQueueText));
        res::TextSurface to = dst.Text();
        tiny_->DrawBoundedString(text.c_str(), to, kCountX, kCountY, kCountWidth, kCountHeight, kColorPrimary,
                                 kCentre | kBottom, -1);
    }
    cellWidgets_[i].round->SetText(round < 0 ? "" : std::to_string(round).c_str());
}

void SodSpPanels::DrawQueue(const combat::Battle& b, bool background) {
    if (!set.queue) return;
    if (background) queueBackground_->Draw();
    if (!set.cells) return;
    // After a placement phase the first round is the turn 1.
    const int base = b.turnNumber - (!b.tacticsPhase && b.placementDepth != 0 ? 1 : 0);
    int shown = -1;
    for (size_t i = 0; i < cells_.size(); ++i) {
        const bool first = cells_[i].round != shown;
        shown = cells_[i].round;
        DrawCell(i, b, first ? shown + base + 1 : -1);
        Show(*cellWidgets_[i].picture);
        Show(*cellWidgets_[i].round);
    }
}

void SodSpPanels::RefreshQueue(const combat::Battle& b) {
    if (!QueueOn() || !set.cells || !ShowsOrder(b)) return;
    SodSpQueue(b, cells_);
    if (!ui_.skipBattleFrames) DrawQueue(b, false);
}

void SodSpPanels::FrameCell(int cell, bool byField) {
    if (!QueueOn()) return;
    byField_ = byField;
    if (cell != framedCell_) {
        if (framedCell_ >= 0) Show(*cellWidgets_[size_t(framedCell_)].picture);
        const PanelPicture& p = *cellWidgets_[size_t(cell)].picture;
        if (cell == 0) Frame(p, kActingCell);
        else Frame(p, kOtherCell);
        framedCell_ = cell;
    }
    for (const Cell& c : cellWidgets_)
        if (!c.round->text.empty()) Show(*c.round);
}

void SodSpPanels::FrameStack(combat::StackRef stack) {
    if (!QueueOn() || stack.Null()) return;
    for (size_t i = 0; i < cells_.size(); ++i)
        if (cells_[i].stack == stack) return FrameCell(int(i), true);
}

void SodSpPanels::UnframeQueue(const combat::Battle& b) {
    if (!QueueOn()) return;
    byField_ = false;
    if (framedCell_ < 0) return;
    Show(*cellWidgets_[size_t(framedCell_)].picture);
    framedCell_ = -1;
    DrawQueue(b, false);
}

// --- the quick spells ---

void SodSpPanels::DrawSlot(size_t i) {
    Bitmap16& dst = *slots_[i].picture->picture;
    if (spells_)
        SpriteDraw(*spells_, ui_.blend, 0, GetQuickSlot(int32_t(i)).spell + 1, 0, 0, int(spells_->width),
                   int(spells_->height), dst, 1, 1, false, true);
}

void SodSpPanels::DrawQuick() {
    if (!set.quick) return;
    quickBackground_->Draw();
    for (size_t i = 0; i < slots_.size(); ++i) {
        DrawSlot(i);
        slots_[i].picture->Draw();
        slots_[i].digit->Draw();
        // The whole panel after each slot, a column less, as the DLL.
        const OnSurface scope(window_);
        ui_.wm->UpdateScreen(window_.x + kQuickX, window_.y + kPanelTop, kQuickWidth - 1, kPanelHeight);
    }
}

bool SodSpPanels::FrameSlot(int slot) {
    if (!set.quick || (slot < 0 && framedSlot_ < 0)) return false;
    if (slot != framedSlot_) {
        if (framedSlot_ >= 0) Show(*slots_[size_t(framedSlot_)].picture);
        if (slot >= 0) Frame(*slots_[size_t(slot)].picture, kSlotFrame);
        framedSlot_ = slot;
    }
    for (const Slot& s : slots_) Show(*s.digit);
    return true;
}

void SodSpPanels::ForgetSlotFrame() {
    if (framedSlot_ >= 0) Show(*slots_[size_t(framedSlot_)].picture);
    framedSlot_ = -1;
}

void SodSpPanels::Redraw(const combat::Battle& b) {
    if (!ShowsOrder(b)) return;
    if (QueueOn()) DrawQueue(b, true);
    if (QuickOn()) DrawQuick();
}

// --- the picker ---

namespace {
constexpr uint32_t kPickerStatusPlace = 5;  // centred both ways
constexpr int kPickerRow = 8, kPickerStepX = 0x32, kPickerStepY = 0x26, kPickerEdge = 0x14;
constexpr int kPickerFullWidth = 0x1b8, kPickerSides = 0x28, kPickerEnds = 0x61;
constexpr int kPickerStatusX = 8, kPickerStatusRise = 0x1a, kPickerStatusHeight = 0x13, kPickerRightRoom = 200,
              kPickerBottomRoom = 0x30;

int PickerWidth(size_t n) { return n < size_t(kPickerRow) ? int(n) * kPickerStepX + kPickerSides : kPickerFullWidth; }
int PickerHeight(size_t n) { return (int(n) - 1) / kPickerRow * kPickerStepY + kPickerEnds; }
}  // namespace

std::vector<int32_t> QuickSpellPicker::SpellsOf(const game::HeroState* hero, const std::vector<game::SpellInfo>& traits) {
    constexpr size_t kBookSlot = 17;
    constexpr uint32_t kInCombat = 1;
    std::vector<int32_t> spells;
    if (!hero || hero->bodyArtifacts[kBookSlot].id != 0) return spells;
    for (size_t i = 0; i < size_t(game::kHeroSpellCount) && i < traits.size(); ++i)
        if ((hero->learnedSpells[i] || hero->availableSpells[i]) && (traits[i].flags & kInCombat))
            spells.push_back(int32_t(i));
    return spells;
}

QuickSpellPicker::QuickSpellPicker(Ui& u, const std::vector<int32_t>& spells, const std::vector<game::SpellInfo>& traits,
                                   int localPlayer)
    : Window(u, 0, 0, PickerWidth(spells.size()), PickerHeight(spells.size()), kWinSaveBackground | kWinShadowed),
      spells_(spells), traits_(traits) {
    fullScreen = true;
    int mouseX = 0, mouseY = 0;
    u.wm->MouseOnSurface(mouseX, mouseY);
    x = std::clamp(mouseX, 0, std::max(0, Layout().w - width - kPickerRightRoom));
    y = std::clamp(mouseY, 0, std::max(0, Layout().h - height - kPickerBottomRoom));
    Own(std::make_unique<HdBox>(u, 0, 0, width, height, 0, localPlayer, true));
    status_ = Own(std::make_unique<BitmapBackedTextWidget>(u, kPickerStatusX, height - kPickerStatusRise, width - 2 * kPickerStatusX,
                                                 kPickerStatusHeight, "", "smalfont.fnt", "HD_TStat.pcx", kColorPrimary,
                                                 0, kPickerStatusPlace, kTextStyle));
    for (size_t i = 0; i < spells.size(); ++i) {
        const int px = int(i) % kPickerRow * kPickerStepX + kPickerEdge, py = int(i) / kPickerRow * kPickerStepY + kPickerEdge;
        auto* icon = Own(std::make_unique<IconWidget>(u, px, py, 0, 0, kIcon0 + int(i), "spellint.def", spells[i] + 1, 0,
                                                      false, 0, kPickerIconType));
        if (icon->sprite) icon->width = int16_t(icon->sprite->width), icon->height = int16_t(icon->sprite->height);
        icon->SetHelpText(traits[size_t(spells[i])].name.c_str(), nullptr, true);
    }
    for (Widget* w : widgets) AddWidget(w, -1);
}

void QuickSpellPicker::HandleWidgetHover(Widget* w) {
    // A widget without a text leaves the last name in the line (0x10039960).
    const char* name = w ? w->HelpText() : nullptr;
    if (TextWidget* line = status_; line && name && *name) {
        line->SetText(name);
        line->Draw();
        ui.wm->UpdateScreen(x + line->x, y + line->y, line->width, line->height);
    }
    Widget* now = w && w->id >= kIcon0 && w->id < kIcon0 + int(spells_.size()) ? w : nullptr;
    if (now == framed_) return;
    if (framed_) {
        framed_->Draw();
        ui.wm->UpdateScreen(x + framed_->x, y + framed_->y, framed_->width, framed_->height);
    }
    if (now) {
        ui.Screen().FrameInside(x + now->x, y + now->y, now->width, now->height, kFrameThickness, uint32_t(kPickerFrame));
        ui.wm->UpdateScreen(x + now->x, y + now->y, now->width, now->height);
    }
    framed_ = now;
}

int QuickSpellPicker::HandleMessage(Message& msg) {
    const auto close = [&] {
        ui.wm->dialogReturn = 0;
        msg.id = kMsgWidget;
        msg.codeX = msg.codeY = kEvEndDialog;
        return int(kForward);
    };
    if (msg.id == kMsgRightDown || msg.id == kMsgLeftDown || msg.id == kMsgKeyDown || msg.id == kMsgKeyUp) return close();
    if (msg.id == kMsgMouseMove) {
        // HD's dialog looks for the widget itself (0x10039960): the game does not pass the mouse's moves to a window's widgets.
        if (Widget* over = FindWidgetPtr(msg.mouseX, msg.mouseY)) HandleWidgetHover(over);
        return 0;
    }
    if (msg.id != kMsgWidget) return 0;
    const int i = msg.codeY - kIcon0;
    if (i < 0 || i >= int(spells_.size())) return 0;
    if (msg.codeX == kEvRightSelect && quickInfo) {
        const int32_t spell = spells_[size_t(i)];
        quickInfo(spell, traits_[size_t(spell)].description[0]);
    }
    if (msg.codeX == kEvDeselect) {
        chosen = spells_[size_t(i)];
        return close();
    }
    return 0;
}

// --- a stack's spells ---

namespace {
constexpr int32_t kNoRounds = 300;  // the spells without a number: after the others
constexpr int kEffectStepY = 0x32, kEffectsHeight = 0x6e, kEffectTextRise = 0x24, kEffectTextWidth = 0x32,
              kEffectTextHeight = 0x14;
constexpr int kEffectsRise = 14;  // above the place of an 800x600 screen
// Disrupting Ray lasts the whole battle; 80 is a creature's (the last slot).
constexpr int32_t kSpellDisruptingRay = 47, kLastSlot = 80;
bool Endless(int32_t spell) { return spell == kSpellDisruptingRay || spell == kLastSlot; }
}  // namespace

SodSpEffectTexts& SodSpEffectText() {
    static SodSpEffectTexts t;
    return t;
}

std::vector<StackEffectsWindow::Effect> StackEffectsWindow::EffectsOf(const combat::BattleStack& stack) {
    std::vector<Effect> e;
    for (int32_t i = 0; i < combat::kSpellSlots; ++i)
        if (stack.spellDuration[i]) e.push_back({i, Endless(i) ? kNoRounds : stack.spellDuration[i]});
    // A selection sort: equal ones change places as the DLL's do.
    for (size_t i = 0; i < e.size(); ++i) {
        size_t least = i;
        for (size_t k = i + 1; k < e.size(); ++k)
            if (e[k].rounds < e[least].rounds) least = k;
        std::swap(e[i], e[least]);
    }
    return e;
}

std::string StackEffectsWindow::StatusOf(const combat::BattleStack& stack) {
    const SodSpEffectTexts& t = SodSpEffectText();
    const std::string* state = &t.active;
    if (stack.info.flags & combat::kWaiting) state = &t.waiting;
    if (stack.info.flags & combat::kSkipsTurn) state = &t.moved;
    if (stack.info.flags & combat::kDefending) state = &t.defending;
    return FormatText("{%s:} %s      {%s:} %d      {%s:} %d", t.status.c_str(), state->c_str(), t.retaliations.c_str(),
                      stack.retaliations, t.charges.c_str(), stack.info.spellCharges);
}

StackEffectsWindow::StackEffectsWindow(Ui& u, const combat::BattleStack& stack, int localPlayer)
    : Window(u, 0, 0, kPickerFullWidth, kEffectsHeight, kWinSaveBackground | kWinShadowed) {
    const std::vector<Effect> effects = EffectsOf(stack);
    const int last = std::max(0, int(effects.size()) - 1);
    height = kEffectsHeight + last / kPickerRow * kEffectStepY;
    fullScreen = true;
    x = std::max(0, (Layout().w - width) >> 1);
    y = std::max(0, ((Layout().h - kScreenHeight) >> 1) - kEffectsRise);
    Own(std::make_unique<HdBox>(u, 0, 0, width, height, 0, localPlayer, true));
    Own(std::make_unique<BitmapBackedTextWidget>(u, kPickerStatusX, height - kPickerStatusRise, width - 2 * kPickerStatusX,
                                                 kPickerStatusHeight, StatusOf(stack).c_str(), "smalfont.fnt",
                                                 "HD_TStat.pcx", kColorPrimary, 0, kPickerStatusPlace, kTextStyle));
    const int places = (last / kPickerRow + 1) * kPickerRow;
    for (int i = 0; i < places; ++i) {
        const int px = i % kPickerRow * kPickerStepX + kPickerEdge, py = i / kPickerRow * kEffectStepY + kPickerEdge;
        const bool there = i < int(effects.size());
        auto* icon = Own(std::make_unique<IconWidget>(u, px, py, 0, 0, 0, "spellint.def",
                                                      there ? effects[size_t(i)].spell + 1 : 0, 0, false, 0, kPickerIconType));
        if (icon->sprite) icon->width = int16_t(icon->sprite->width), icon->height = int16_t(icon->sprite->height);
        if (there && !Endless(effects[size_t(i)].spell))
            Own(std::make_unique<TextWidget>(u, px, py + kEffectTextRise, kEffectTextWidth, kEffectTextHeight,
                                             FormatText("{x}%d", effects[size_t(i)].rounds).c_str(), "smalfont.fnt",
                                             kColorPrimary, 0, kCentre, 0, kTextStyle));
    }
    for (Widget* w : widgets) AddWidget(w, -1);
}

}  // namespace h3::ui
