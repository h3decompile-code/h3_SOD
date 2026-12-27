#include "h3/ui/screens/hd_backpack.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <utility>

#include "h3/adv/ai_artifact.h"
#include "h3/content/text.h"
#include "h3/game/hero_level.h"
#include "h3/mod/options.h"
#include "h3/ui/hd_box.h"
#include "h3/ui/hd_spell_scroll.h"
#include "h3/ui/screens/hero_screen.h"

namespace h3::ui::screens {

using game::HeroArtifact;
using game::HeroState;

namespace {
constexpr int kNoArtifact = -1, kScroll = content::Raw(content::ArtifactId::SpellScroll);
constexpr int kAccept = 0x7805;                                                // the question's OK
constexpr int kTypeQuestion = 2, kTypePopup = 4;                               // normalDialog's types
constexpr int kPictureArtifact = 8, kPictureSpell = 9;                         // its pictures
constexpr int kTextAssemblyPrompt = 733, kTextDisassemblyPrompt = 734;        // genrltxt.txt's lines
constexpr int kIconSize = 0x2c;
constexpr int kLeftTop = 0, kCentred = 5;

// The backpack window's box (from its corner).
constexpr int kTitleY = 0x12, kTitleH = 0x1e, kGridX = 0x12, kGridY = 0x32, kStep = 0x2e, kCellSize = 0x2f;
constexpr int kIconX = 0x14, kIconY = 0x33, kStatusX = 8, kStatusY = 0x1b1, kStatusW = 0x185, kStatusH = 0x12;
// The fitting artifacts' box.
constexpr int kSlotStep = 0x2f, kSlotMargin = 0x24, kSlotAt = 0x12, kSlotIconX = 0x14, kSlotIconY = kSlotAt + 1, kEdge = 8;

const std::vector<game::ArtifactInfo>& Artifacts(const ScreenWorld& w) { return *w.heroTables->artifacts; }
bool Known(const ScreenWorld& w, int id) { return id >= 0 && size_t(id) < Artifacts(w).size(); }

// HD's 0x01005390: a picture of its own size.
void AddPicture(Window& w, int x, int y, const char* name) {
    BitmapBorder* b = w.Own(std::make_unique<BitmapBorder>(w.ui, x, y, 0, 0, 0, name, kPictureBorder));
    if (b->image) b->width = int16_t(b->image->pcx.width), b->height = int16_t(b->image->pcx.height);
}
// An artifact's icon, a scroll's with its spell's picture (HD.UI.Ext.SpellScroll).
void AddIcon(Window& w, int x, int y, int id, const HeroArtifact& a) {
    IconWidget* icon = w.Own(std::make_unique<IconWidget>(w.ui, x, y, kIconSize, kIconSize, id, "artifact.def", a.id, 0,
                                                          false, 0, IconWidget::kPlain));
    if (a.id == kScroll && mod::Current().hd.spellScroll) icon->hdSprite = HdSpellScrollArt(w.ui), icon->frame = a.extra;
}
// Both windows cover the whole surface with a widget of id 0.
void MakeWhole(AdvPopup& w) {
    w.fullScreen = true;
    w.exitCommand = 0;  // HD's vtable 0x011149e0 (hd_adv_menu.cpp)
    w.width = Layout().w, w.height = Layout().h;
    w.Own(std::make_unique<Border>(w.ui, 0, 0, w.width, w.height, 0, 0));
}

NormalDialogArgs Description(const ScreenWorld& w, const HeroArtifact& a) {
    NormalDialogArgs d;
    d.text = ArtifactDescription(w, a);
    d.type = kTypePopup;
    if (a.id == kScroll) d.res1 = kPictureSpell, d.extra1 = a.extra;
    return d;
}
}  // namespace

std::string HdWindowText(const char* key, const char* english, const std::string& creature) {
    std::string format = content::Texts().Find(content::kCoreOwner, key) ? content::CoreGameText(key, {{"creature", "%s"}})
                                                                         : std::string(english);
    const size_t at = format.find("%s");
    if (at != std::string::npos) format.replace(at, 2, creature);
    return format;
}

void HdCompactBackpack(HeroState& h) {
    int n = 0;
    for (const HeroArtifact& a : h.backpack)
        if (a.id != kNoArtifact) h.backpack[n++] = a;
    for (; n < game::kBackpackSize; ++n) h.backpack[n] = {kNoArtifact, 0};
}

// ---- 0x01011b50 ----

bool HdBackpackRightClick(ScreenWorld& world, HeroState& h, int index) {
    const HeroArtifact clicked = h.backpack[index];
    if (clicked.id == kScroll) {
        world.host->NormalDialog(Description(world, clicked));
        return false;
    }
    if (!Known(world, clicked.id)) return false;
    const game::ArtifactInfo& info = Artifacts(world)[size_t(clicked.id)];
    const int count = int(Artifacts(world).size());
    if (clicked.id > kScroll && info.comboIndex == -1 && info.partOfCombo != -1) {
        const game::CombinationArtifact& combination = world.heroTables->combinations[info.partOfCombo];
        uint32_t missing[game::kArtifactSetWords];
        std::memcpy(missing, combination.parts, sizeof missing);
        auto take = [&missing](int id) {
            const uint32_t bit = 1u << (id % 32);
            const bool needed = (missing[id / 32] & bit) != 0;
            missing[id / 32] &= ~bit;
            return needed;
        };
        HeroArtifact left[game::kBackpackSize];
        std::copy(std::begin(h.backpack), std::end(h.backpack), left);
        left[index] = {kNoArtifact, -1};
        take(clicked.id);
        int number = h.backpackCount;
        for (int i = 0; i < game::kBackpackSize; ++i) {
            const int id = h.backpack[i].id;
            if (id > kScroll && id < count && take(id)) left[i] = {kNoArtifact, -1}, --number;
        }
        if (std::all_of(std::begin(missing), std::end(missing), [](uint32_t m) { return m == 0; })) {
            // hero::showAssembleArtifactDialog GOG 0x4d9cc0 (the part's id), its question alone
            NormalDialogArgs a;
            a.text = ArtifactDescription(world, {clicked.id, -1}) + "\n\n" +
                     Format1(world.General(kTextAssemblyPrompt), Artifacts(world)[size_t(combination.id)].name.c_str());
            a.type = kTypeQuestion;
            a.y = world.InfoBoxY();
            a.res1 = kPictureArtifact;
            a.extra1 = combination.id;
            if (world.host->NormalDialog(a) != kAccept) return false;
            left[index].id = combination.id;
            std::copy(std::begin(left), std::end(left), h.backpack);
            h.backpackCount = decltype(h.backpackCount)(number);
            return true;
        }
    } else if (clicked.id > kScroll && info.comboIndex != -1) {
        const game::CombinationArtifact& combination = world.heroTables->combinations[info.comboIndex];
        auto isPart = [&combination](int id) { return (combination.parts[id / 32] >> (id % 32) & 1) != 0; };
        int parts = 0, room = 1;  // its own cell
        for (int id = 0; id < count; ++id) parts += isPart(id);
        for (const HeroArtifact& a : h.backpack) room += a.id == kNoArtifact;
        if (parts <= room) {
            NormalDialogArgs a;
            a.text = info.description + "\n\n" + world.General(kTextDisassemblyPrompt);
            a.type = kTypeQuestion;
            if (world.host->NormalDialog(a) != kAccept) return false;
            int from = 0;
            for (int id = 0; id < count; ++id) {
                if (!isPart(id)) continue;
                for (int i = from; i < game::kBackpackSize; ++i)
                    if (i == index || h.backpack[i].id == kNoArtifact) {
                        h.backpack[i].id = id;  // the entry's second word stays
                        from = i + 1;
                        break;
                    }
            }
            h.backpackCount = decltype(h.backpackCount)(h.backpackCount - 1 + parts);
            if (h.backpack[index].id == clicked.id) h.backpack[index].id = kNoArtifact;
            return true;
        }
    }
    world.host->NormalDialog(Description(world, clicked));
    return false;
}

// ---- 0x01034120, 0x01033e10 ----

HdBackpackWindow::HdBackpackWindow(ScreenWorld& w, HeroState& hero, int x, int y) : AdvPopup(w, 0, 0, 0, 0, 0), hero_(hero) {
    MakeWhole(*this);
    Own(std::make_unique<HdBox>(ui, x, y, kBoxW, kBoxH, 0, world.localPlayer, true));
    constexpr int kTitleColor = 1, kTitleJustify = 1;
    Own(std::make_unique<TextWidget>(ui, x, y + kTitleY, kBoxW, kTitleH, HdWindowText("hd.backpack.title", "Backpack").c_str(),
                                     "bigfont.fnt", kTitleColor, 0, kTitleJustify, 0, 0));
    AddPicture(*this, x + kGridX, y + kGridY, "BkPack.pcx");
    for (int i = 0; i < game::kBackpackSize; ++i) {
        const int column = i % kColumns * kStep, row = i / kColumns * kStep;
        Own(std::make_unique<Border>(ui, x + kGridX + column, y + kGridY + row, kCellSize, kCellSize, kCell0 + i, 0));
        if (hero_.backpack[i].id >= 0) AddIcon(*this, x + kIconX + column, y + kIconY + row, kIcon0 + i, hero_.backpack[i]);
    }
    status_ = Own(std::make_unique<BitmapBackedTextWidget>(ui, x + kStatusX, y + kStatusY, kStatusW, kStatusH, "", "smalfont.fnt",
                                                           "HD_TStat.pcx", 1, kStatus, kCentred, 0));
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

int HdBackpackWindow::WindowHandler(Message& msg) {
    const int result = AdvPopup::WindowHandler(msg);
    auto close = [&](int what) {
        choice = what;
        return ExitDialog(msg);
    };
    if (msg.id == kMsgMouseMove) {
        const int cell = FindWidget(msg.mouseX, msg.mouseY) - kIcon0;
        if (cell < 0 || cell >= game::kBackpackSize) return result;
        const HeroArtifact& a = hero_.backpack[cell];
        std::string name = Known(world, a.id) ? Artifacts(world)[size_t(a.id)].name : std::string();
        if (a.id == kScroll && a.extra >= 0 && size_t(a.extra) < world.db->spells.size())
            name += ". {" + world.db->spells[size_t(a.extra)].name + ".}";
        status_->SetText(name.c_str());
        status_->Draw();
        ui.wm->UpdateScreen(x + status_->x, y + status_->y, status_->width, status_->height);
        return kConsume;
    }
    if (msg.id != kMsgWidget) return result;
    const int id = msg.codeY;
    if (msg.codeX == kEvSelect && world.localPlayer == world.currentPlayer) {
        if (id >= kCell0 && id < kCell0 + game::kBackpackSize) return close(id - kCell0);
        if (id >= kIcon0 && id < kIcon0 + game::kBackpackSize) return close(id - kIcon0);
    } else if (msg.codeX == kEvRightSelect && id >= kIcon0 && id < kIcon0 + game::kBackpackSize) {
        return HdBackpackRightClick(world, hero_, id - kIcon0) ? close(kChanged) : int(kConsume);
    }
    return close(kNothing);
}

int RunHdBackpack(ScreenWorld& world, HeroState& hero, int x, int y, bool shadow) {
    mod::NoteChange("HD.UI.Ext.HeroDlg: the backpack window");
    if (shadow) world.ui->wm->HdShadow(x, y, HdBackpackWindow::kBoxW, HdBackpackWindow::kBoxH);
    HdBackpackWindow w(world, hero, x, y);
    w.DoModal(false);
    return w.choice;
}

// ---- 0x01010ea0, 0x010116e0, 0x01011ad0, 0x01011540 ----

namespace {
struct SortBy {
    const ScreenWorld* world;
    const HeroState* hero;
};
SortBy g_sortBy{};
// qsort's order: equal costs come out as its algorithm leaves them, so the same function is used.
int Compare(const void* left, const void* right) {
    const HeroArtifact& a = g_sortBy.hero->backpack[*static_cast<const int8_t*>(left)];
    const HeroArtifact& b = g_sortBy.hero->backpack[*static_cast<const int8_t*>(right)];
    if ((a.id == kScroll) != (b.id == kScroll)) return a.id == kScroll ? 1 : -1;
    if (a.id != kScroll) return Artifacts(*g_sortBy.world)[size_t(b.id)].cost - Artifacts(*g_sortBy.world)[size_t(a.id)].cost;
    const auto& spells = g_sortBy.world->db->spells;
    if (size_t(a.extra) >= spells.size() || size_t(b.extra) >= spells.size()) return b.extra - a.extra;
    const int level = spells[size_t(b.extra)].level - spells[size_t(a.extra)].level;
    return level ? level : b.extra - a.extra;
}
constexpr int Rows(int n) { return (n + HdSlotArtifacts::kColumns - 1) / HdSlotArtifacts::kColumns; }
}  // namespace

std::vector<int8_t> HdSlotArtifacts::Fitting(ScreenWorld& world, HeroState& hero, int slot) {
    std::vector<int8_t> cells;
    const game::HeroWorld hw = world.HeroWorld();
    for (int i = 0; i < game::kBackpackSize; ++i) {
        if (!Known(world, hero.backpack[i].id)) continue;
        const std::optional<bool> fits = adv::CanReplaceArtifactInSlot(hero, hero.backpack[i].id, slot, *world.heroTables, hw);
        if (!fits) world.Refuse(__LINE__);
        if (fits.value_or(false)) cells.push_back(int8_t(i));
    }
    g_sortBy = {&world, &hero};
    if (!cells.empty()) std::qsort(cells.data(), cells.size(), 1, Compare);
    return cells;
}

HdSlotArtifacts::HdSlotArtifacts(ScreenWorld& w, HeroState& hero, int slot, std::vector<int8_t> cells, int x, int y)
    : AdvPopup(w, 0, 0, 0, 0, 0), hero_(hero), slot_(slot), cells_(std::move(cells)) {
    MakeWhole(*this);
    const int scrolls = int(std::count_if(cells_.begin(), cells_.end(), [&](int8_t c) { return hero_.backpack[c].id == kScroll; }));
    const int others = int(cells_.size()) - scrolls;
    boxX = std::max(x, 0), boxY = std::max(y, 0);
    boxW = std::min(std::max(scrolls, others), int(kColumns)) * kSlotStep + kSlotMargin;
    boxH = (Rows(others) + Rows(scrolls)) * kSlotStep + kSlotMargin;
    if (height < boxY + kEdge + boxH) boxY = height - boxH - kEdge, boxX += kSlotStep;
    if (width < boxX + kEdge + boxW) boxX = width - boxW - kEdge;
    Own(std::make_unique<HdBox>(ui, boxX, boxY, boxW, boxH, 0, world.localPlayer, false));
    int column = 0, row = 0;
    bool inScrolls = false;
    for (size_t i = 0; i < cells_.size(); ++i) {
        const HeroArtifact& a = hero_.backpack[cells_[i]];
        if (!inScrolls && a.id == kScroll) {
            if (column) ++row, column = 0;
            inScrolls = true;
        }
        AddPicture(*this, boxX + kSlotAt + column * kSlotStep, boxY + kSlotAt + row * kSlotStep, "artslot.pcx");
        AddIcon(*this, boxX + kSlotIconX + column * kSlotStep, boxY + kSlotIconY + row * kSlotStep, kIcon0 + int(i), a);
        if (++column == kColumns) ++row, column = 0;
    }
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

void HdSlotArtifacts::PutOn(int cell) {
    const game::HeroTables& t = *world.heroTables;
    const HeroArtifact worn = hero_.bodyArtifacts[slot_];
    if (worn.id >= 0 && !game::RemoveArtifact(hero_, slot_, t)) world.Refuse(__LINE__);
    game::EquipArtifact(hero_, hero_.backpack[cell], slot_, t, world.HeroWorld());
    game::RemoveBackpackArtifact(hero_, int16_t(cell));
    if (worn.id >= 0) game::AddToBackpack(hero_, worn, cell);
}

int HdSlotArtifacts::WindowHandler(Message& msg) {
    const int result = AdvPopup::WindowHandler(msg);
    if (msg.id != kMsgWidget && msg.id != kMsgHdMouse) return result;
    const int i = msg.codeY - kIcon0;
    if (i >= 0 && i < int(cells_.size())) {
        if (msg.codeX == kEvSelect) {
            const int cell = cells_[size_t(i)];
            cells_.clear();
            PutOn(cell);
        } else if (msg.codeX == kEvRightSelect) {
            world.host->NormalDialog(Description(world, hero_.backpack[cells_[size_t(i)]]));
            return result;
        }
    }
    return msg.codeX == kHdRightUp || msg.codeX == kHdLeftUp ? result : ExitDialog(msg);
}

HdUnderSlotArtifacts::HdUnderSlotArtifacts(HdSlotArtifacts& window)
    : AdvPopup(window.world, 0, 0, 0, 0, kWinSaveBackground), top_(window) {
    MakeWhole(*this);
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

int HdUnderSlotArtifacts::WindowHandler(Message& msg) {
    ui.wm->HdShadow(top_.boxX, top_.boxY, top_.boxW, top_.boxH);
    top_.DoModal(false);
    return ExitDialog(msg);
}

void RunHdSlotArtifacts(ScreenWorld& world, HeroState& hero, int slot, int x, int y) {
    mod::NoteChange("HD.UI.Ext.HeroDlg: a slot's artifacts");
    std::vector<int8_t> cells = HdSlotArtifacts::Fitting(world, hero, slot);
    if (cells.empty()) return;
    HdSlotArtifacts w(world, hero, slot, std::move(cells), x, y);
    HdUnderSlotArtifacts(w).DoModal(false);
}

}  // namespace h3::ui::screens
