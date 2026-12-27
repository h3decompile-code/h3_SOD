#include "h3/ui/mods/mods_window.h"

#include <algorithm>
#include <cstdio>

#include "h3/content/text.h"
#include "h3/mod/builtin_options.h"
#include "h3/mod/mod_keys.h"
#include "h3/ui/mods/mods_popups.h"
#include "h3/ui/mods/mods_widgets.h"
#include "h3/ui/mods/quick_panel.h"

namespace h3::ui::mods {

namespace {

using mod::Control;
using mod::LayoutItem;
using mod::OptType;
using mod::OptValue;
using mod::Scope;

// The window: the chosen mod's frame (9 x 9 cells) and the list of the mods in a frame of its own (3 x 9) at its left.
constexpr int kMainW = 576, kPanelW = 192, kWinW = kMainW + kPanelW, kWinH = 576;
constexpr int kWinX = (kScreenWidth - kWinW) / 2, kWinY = (kScreenHeight - kWinH) / 2;
constexpr int kMargin = 24;
constexpr int kCheckW = 32, kCheckH = 24;  // sysopchk.def
constexpr int kArrowW = ArrowButton::kWidth, kArrowH = ArrowButton::kHeight;
constexpr int kButtonW = 128, kButtonH = 26;
constexpr int kScrollW = 16;
constexpr int kControlGap = 8;
// The header of the chosen mod: its name and switch, its version or the page's path, its set of settings.
constexpr int kNameY = 17, kNameH = 26, kSwitchTextW = 90;
constexpr int kInfoY = 44, kInfoH = 16;
constexpr int kSetY = 62, kSetH = 28, kSetLabelW = 120, kSetNameW = 148;
constexpr int kRuleY = 94;  // the line under it
// The options.
constexpr int kRowsTop = 100, kRowsBottom = 496;
constexpr int kRowH = 28;
constexpr int kRowLeft = kMargin, kRowRight = kMainW - kMargin - kScrollW - 4;
constexpr int kLabelX = 30, kColumnGap = 8, kCellW = (kRowRight - kLabelX - kColumnGap) / 2;
constexpr int kBoxGap = 6;  // from a check box to its text
constexpr int kCellLines = 2;  // a longer text takes the whole line
constexpr int kConstraintH = 36;  // over the hint box while the values break a constraint
constexpr int kStatusY = 502, kStatusW = kMainW - kMargin - kMargin;
// The panel of the mods.
constexpr int kRuleH = 2, kCheckColumns = 2;
constexpr int kPanelX = 0, kMainX = kPanelW, kPanelMargin = 20;
constexpr int kGlobalY = 48;
constexpr int kListTop = 82, kListBottom = 514, kListPad = 4;
constexpr int kReturnY = kStatusY + StatusBar::kHintH - kButtonH;
constexpr int kMarkSize = 5;
constexpr int kAdvW = 28;
constexpr int kDropdownTextW = 168;
constexpr int kSliderW = 150, kSliderH = 16, kSliderValueW = 64;
constexpr int kFieldTextW = 140;
constexpr int kSwatchBoxW = 150, kBoxH = 22, kSwatchW = 28;
constexpr int kKeyCapW = 150;
constexpr int kSummaryW = 196;
// A quick panel's row: its title, the mark of a taken key, the key, "Open".
constexpr int kPanelTitleW = kRowRight - kButtonW - kKeyCapW - kMarkSize - 3 * kControlGap - kLabelX;
constexpr int kPageCountW = 150;
constexpr int kRadioGap = 12;
constexpr int kLinePad = 6;
constexpr int kShiftSteps = 10;
constexpr int kFieldTextInset = 4;
// Widget ids.
constexpr int kFrameIds = 200, kPanelFrameIds = 400;
constexpr int kTitleId = 100, kNameId = 101, kNoteId = 102, kCrumbId = 103, kInfoId = 104, kDefaultsId = 105,
              kReturnId = 106, kStatusId = 107, kScrollId = 108, kConstraintId = 109;
constexpr int kGlobalSwitchId = 110, kGlobalLabelId = 111, kModSwitchId = 112, kModSwitchLabelId = 113, kSetLabelId = 114,
              kSetLeftId = 115, kSetNameId = 116, kSetRightId = 117, kRuleId = 118, kListId = 119, kListScrollId = 120;
constexpr int kTabIds = 1000;
constexpr int kRowIds = 2000, kRowStride = 16;
enum RowPart : int { kPartLabel = 0, kPartMain, kPartLeft, kPartRight, kPartValue, kPartMark, kPartAdv, kPartRadio };
// Text colours (font::TColor) and justification (DrawBoundedString: centre 1, vertical centre 4).
constexpr int kWhite = kColorPrimary, kGold = 7;
constexpr uint32_t kJustifyLeft = 4, kJustifyCenter = 5, kJustifyRight = 6, kTextStyle = 8;
constexpr int kScanEscape = 0x01;
constexpr uint32_t kGoldRgb = 0xE7C66B, kRedRgb = 0xE03028, kBoxRgb = 0x18100A, kGreyRgb = 0x808080, kChosenRgb = 0x5A4218,
                   kListRgb = 0x100804, kEdgeRgb = 0x5A4A2A, kRuleDark = 0x1C120A;
constexpr int kConflictFrame = 2;
constexpr int kHalf = 2;
constexpr int kDecimalBase = 10;
constexpr int kRolloverUnknown = -2;  // WindowEx::rolloverId: no widget's id and not "none" (-1)
constexpr int kNoSlider = -1;  // pendingSliderRow_: none
constexpr const char* kLabelFont = "medfont.fnt";
constexpr const char* kSmallFont = "smalfont.fnt";
constexpr const char* kGameOwner = "game:";  // ModStore::ChordConflicts' owners
constexpr const char* kPanelOwner = "panel.";

// The game colours' shown names (core texts), in mod::GameTextColors()' order.
const char* const kColorNameKeys[] = {"mods.color.white",  "mods.color.gold",  "mods.color.yellow", "mods.color.orange",
                                      "mods.color.red",    "mods.color.green", "mods.color.cyan",   "mods.color.blue",
                                      "mods.color.purple", "mods.color.grey",  "mods.color.brown",  "mods.color.black"};

std::string FirstSentence(const std::string& s) {
    const size_t dot = s.find(". ");
    return dot == std::string::npos ? s : s.substr(0, dot + 1);
}

int RowId(int row, int part) { return kRowIds + row * kRowStride + part; }

}  // namespace

ModsWindow::ModsWindow(Ui& u, mod::ModStore& store, std::string gameLanguage)
    : WindowEx(u, kWinX, kWinY, kWinW, kWinH, kWinSaveBackground | kWinShadowed), store_(store),
      gameLanguage_(std::move(gameLanguage)) {
    order_ = store_.Order();
    labelFont_ = ui.GetFont(kLabelFont);
    smallFont_ = ui.GetFont(kSmallFont);
    AddDialogFrame(*this, kFrameIds, kMainX, 0, kMainW, kWinH);
    AddDialogFrame(*this, kPanelFrameIds, kPanelX, 0, kPanelW, kWinH);
    auto put = [&](auto w) {
        auto* p = Own(std::move(w));
        AddWidget(p, -1);
        return p;
    };
    put(std::make_unique<Label>(u, kPanelX + kPanelMargin, kNameY, kPanelW - kPanelMargin - kPanelMargin, kNameH,
                                     Core("mods.title").c_str(), "bigfont.fnt", kGold, kTitleId, kJustifyCenter, 0, kTextStyle));
    put(std::make_unique<HotArea>(u, kPanelX + kPanelMargin, kListTop, kPanelW - kPanelMargin - kPanelMargin, kListBottom - kListTop,
                                  kListId, [](Bitmap16& s, int sx, int sy, const HotArea& self) {
                                      s.FillColour(sx, sy, self.width, self.height, Pack(kListRgb));
                                      FrameBox(s, sx, sy, self.width, self.height, Pack(kEdgeRgb), 1);
                                  }));
    put(std::make_unique<LeatherButton>(u, kPanelX + (kPanelW - kButtonW) / kHalf, kReturnY, kButtonW, kButtonH, kReturnId,
                                        Core("mods.return").c_str(), kScanEscape))
        ->SetHelpText(Core("mods.return.hint").c_str(), nullptr, true);
    status_ = put(std::make_unique<StatusBar>(u, kMainX + kMargin, kStatusY, kStatusW, StatusBar::kHintH, kStatusId, kSmallFont));
    status_->SetText(Core("mods.intro").c_str());  // until the pointer moves
    SelectTab(0);
}

ModsWindow::~ModsWindow() {
    ClearContent(false);
    ui.Dispose(labelFont_);
    ui.Dispose(smallFont_);
}

void ModsWindow::DoModal(bool fadeIn) { WindowEx::DoModal(fadeIn); }

std::string ModsWindow::G(const std::string& utf8) const { return content::ToGameCodepage(utf8, gameLanguage_); }
std::string ModsWindow::Core(const char* key) const { return G(content::CoreText(key)); }

template <class T>
T* ModsWindow::Add(std::unique_ptr<T> w) {
    T* p = w.get();
    p->x = int16_t(p->x + contentX_);
    content_.push_back(std::move(w));
    widgets.push_back(p);
    AddWidget(p, -1);
    return p;
}

void ModsWindow::AddHintOver(const Widget& dimmed) {
    std::unique_ptr<HotArea> area = HintOver(dimmed);
    area->x = int16_t(area->x - contentX_);  // the dimmed widget has its place in the window already
    Add(std::move(area));
}

void ModsWindow::ClearContent(bool unlink) {
    for (const std::unique_ptr<Widget>& w : content_) {
        if (unlink) RemoveWidget(w.get());  // a closed window has unlinked every widget already
        widgets.erase(std::remove(widgets.begin(), widgets.end(), w.get()), widgets.end());
    }
    if (ui.lastHoverWidget && std::any_of(content_.begin(), content_.end(), [&](const std::unique_ptr<Widget>& w) {
            return w.get() == ui.lastHoverWidget;
        }))
        ui.lastHoverWidget = nullptr;
    content_.clear();
    sliderValues_.clear();
    rolloverId = -1;
}

void ModsWindow::SelectTab(int tab) {
    if (order_.empty()) {
        mod_ = -1;
    } else {
        tab_ = std::clamp(tab, 0, int(order_.size()) - 1);
        mod_ = order_[size_t(tab_)];
    }
    path_.clear();
    pageScroll_.clear();
    scroll_ = 0;
    showChosen_ = true;  // the list follows it; its bar and the wheel move it freely
    Rebuild();
}

void ModsWindow::EnterPage(const LayoutItem* page) {
    path_.push_back(page);
    pageScroll_.push_back(scroll_);
    scroll_ = 0;
    Rebuild();
}

void ModsWindow::LeavePage() {
    path_.pop_back();
    scroll_ = pageScroll_.back();  // the list as it was left
    pageScroll_.pop_back();
    Rebuild();
}

bool ModsWindow::OpenPage(const std::string& pageId) {
    if (pageId.empty()) {
        path_.clear();
        pageScroll_.clear();
        Rebuild();
        return true;
    }
    for (const LayoutItem& it : CurrentItems())
        if (it.kind == LayoutItem::Kind::kPage && it.id == pageId) {
            EnterPage(&it);
            return true;
        }
    return false;
}

const std::vector<LayoutItem>& ModsWindow::CurrentItems() const {
    static const std::vector<LayoutItem> kNone;
    if (mod_ < 0) return kNone;
    return path_.empty() ? store_.Mod(mod_).pkg.decl.layout : path_.back()->items;
}

// ---- texts ----

std::string ModsWindow::OptionLabel(int option) const {
    const mod::OptionDecl& d = store_.Mod(mod_).pkg.decl.options[size_t(option)];
    return G(store_.Text(mod_, d.labelId) + (d.inDevelopment ? " " + content::CoreText("mods.inDevelopment.mark") : ""));
}

std::string ModsWindow::OptionHint(int option) const {
    const mod::OptionDecl& d = store_.Mod(mod_).pkg.decl.options[size_t(option)];
    return G(store_.HasText(mod_, d.hintId) ? store_.Text(mod_, d.hintId) : store_.Text(mod_, d.labelId));
}

std::string ModsWindow::ValueName(int option, int value) const {
    const mod::OptionDecl& d = store_.Mod(mod_).pkg.decl.options[size_t(option)];
    if (value < 0 || value >= int(d.values.size())) return "";
    if (!d.domain.empty()) {
        if (domainName) {
            const std::string n = domainName(d.domain, d.values[size_t(value)]);
            if (!n.empty()) return n;
        }
        return d.values[size_t(value)];
    }
    if (d.type == OptType::kFile) {
        if (size_t(value) < d.fileNameIds.size() && store_.HasText(mod_, d.fileNameIds[size_t(value)]))
            return G(store_.Text(mod_, d.fileNameIds[size_t(value)]));
        const std::string& path = d.values[size_t(value)];
        const size_t slash = path.rfind('/'), dot = path.rfind('.');
        const size_t start = slash == std::string::npos ? 0 : slash + 1;
        return G(path.substr(start, dot == std::string::npos || dot < start ? std::string::npos : dot - start));
    }
    return G(store_.Text(mod_, "option." + d.key + ".value." + d.values[size_t(value)]));
}

std::string ModsWindow::ValueText(int option) const { return ValueText(option, store_.Value(mod_, option)); }

// What the gold mark compares with, said plainly: the value in the original game (a mod's option: its default), the
// value in the selected preset (the built-in groups: always the shipped one), and why the mark is there.
std::string ModsWindow::OriginText(int option) const {
    const mod::ModDecl& decl = store_.Mod(mod_).pkg.decl;
    const mod::OptionDecl& d = decl.options[size_t(option)];
    if (d.type == OptType::kAction) return "";
    auto text = [&](const OptValue& v) {
        return d.type == OptType::kBool ? Core(v.i ? "mods.cond.on" : "mods.cond.off") : ValueText(option, v);
    };
    // the values are in the game's code page already: put in after the conversion of the core text
    auto line = [&](const char* key, const std::string& value) { return Core(key) + " " + value; };
    std::string s = line(decl.builtin ? "mods.origin.original" : "mods.origin.default", text(d.def));
    std::string preset = store_.Mod(mod_).preset;
    if (preset.empty() && decl.builtin) preset = decl.defaultPreset;
    if (!preset.empty())
        s += "\n" + G(content::CoreText("mods.origin.preset", {{"preset", store_.Text(mod_, "preset." + preset)}})) +
             " " + text(store_.PresetValue(mod_, option, preset));
    if (store_.DiffersFromDefault(mod_, option))
        s += "\n" + Core(decl.builtin ? "mods.origin.markOriginal" : "mods.origin.markDefault");
    return s;
}

std::string ModsWindow::ValueText(int option, const OptValue& v) const {
    const mod::OptionDecl& d = store_.Mod(mod_).pkg.decl.options[size_t(option)];
    switch (d.type) {
    case OptType::kBool:
        return "";
    case OptType::kEnum:
        return ValueName(option, v.i);
    case OptType::kFile:
        return ValueName(option, d.IndexOf(v.text));
    case OptType::kInt:
        return IntText(option, v.i);
    case OptType::kSet: {
        const int n = int(d.values.size());
        int count = 0;
        std::string names;
        for (int k = 0; k < n; ++k)
            if (v.mask & (uint64_t(1) << k)) {
                ++count;
                names += (names.empty() ? "" : ", ") + ValueName(option, k);
            }
        if (count == 0) return Core("mods.set.none");
        if (count == n) return Core("mods.set.all");
        if (smallFont_->StringWidth(names.c_str()) <= kSummaryW - kArrowW - kArrowW) return names;
        return G(content::CoreText("mods.set.count", {{"count", count}, {"total", n}}));
    }
    case OptType::kColor: {
        const auto& colors = mod::GameTextColors();
        for (size_t i = 0; i < colors.size() && i < std::size(kColorNameKeys); ++i)
            if (colors[i].first == v.text) return Core(kColorNameKeys[i]);
        return v.text;
    }
    case OptType::kKey:
        return v.text.empty() ? Core("mods.key.unbound") : v.text;
    case OptType::kTable: {
        const int cells = int(v.cells.size());
        return G(content::CoreText("mods.table.cells", {{"count", cells}}));
    }
    default:
        return "";
    }
}

std::string ModsWindow::IntText(int option, int32_t value) const {
    const mod::OptionDecl& d = store_.Mod(mod_).pkg.decl.options[size_t(option)];
    if (value == 0 && d.zeroLabel) return G(store_.Text(mod_, "option." + d.key + ".zero"));
    std::string number;
    if (d.scale > 1) {
        int decimals = 0;
        for (int sc = d.scale; sc > 1; sc /= kDecimalBase) ++decimals;
        char buf[sizeof("-2147483648.000")] = {};
        const int whole = value / d.scale, frac = std::abs(value % d.scale);
        std::snprintf(buf, sizeof buf, "%s%d.%0*d", value < 0 && whole == 0 ? "-" : "", whole, decimals, frac);
        number = buf;
    } else {
        number = std::to_string(value);
    }
    switch (d.unit) {
    case mod::Unit::kPercent:
        return number + "%";
    case mod::Unit::kSigned:
        return (value > 0 ? "+" : "") + number;
    case mod::Unit::kMs:
        return G(content::CoreText("mods.unit.ms", {{"value", number}}));
    case mod::Unit::kDays:
        return G(content::CoreText("mods.unit.days", {{"value", value}}));
    case mod::Unit::kCells:
        return G(content::CoreText("mods.unit.cells", {{"value", value}}));
    case mod::Unit::kModText:
        return G(
            content::FormatLocalized(store_.Text(mod_, d.unitText), content::Texts().Language(), {{"value", number}}));
    case mod::Unit::kNone:
        break;
    }
    return number;
}

std::string ModsWindow::ConditionText(const mod::Condition& c) const {
    using K = mod::Condition::Kind;
    switch (c.kind) {
    case K::kAll:
    case K::kAny: {
        std::string s;
        const std::string sep = content::CoreText(c.kind == K::kAll ? "mods.cond.and" : "mods.cond.or");
        for (const mod::Condition& ch : c.children) s += (s.empty() ? "" : sep) + ConditionText(ch);
        return s;
    }
    case K::kNot:
        return content::CoreText("mods.cond.not", {{"condition", ConditionText(c.children.front())}});
    case K::kMod:
        return content::CoreText("mods.cond.mod", {{"mod", c.mod}});
    case K::kContext:
        return c.context;
    case K::kCompare:
    case K::kContains: {
        // own option: its label and value names; another's: the id as written
        const int o = store_.Mod(mod_).pkg.decl.IndexOf(c.option);
        std::string label = c.option, value = c.operand.Dump();
        if (o >= 0) {
            const mod::OptionDecl& d = store_.Mod(mod_).pkg.decl.options[size_t(o)];
            label = store_.Text(mod_, d.labelId);
            if (c.operand.IsString() && d.IndexOf(c.operand.AsString()) >= 0) {
                const std::string id = "option." + d.key + ".value." + c.operand.AsString();
                value = store_.HasText(mod_, id) ? store_.Text(mod_, id) : c.operand.AsString();
            } else if (c.operand.IsBool()) {
                value = content::CoreText(c.operand.AsBool() ? "mods.cond.on" : "mods.cond.off");
            }
        }
        if (c.kind == K::kContains)
            return content::CoreText("mods.cond.contains", {{"option", label}, {"value", value}});
        const char* key = "mods.cond.eq";
        switch (c.op) {
        case mod::Condition::Op::kNe:
        case mod::Condition::Op::kNotIn:
            key = "mods.cond.ne";
            break;
        case mod::Condition::Op::kLt:
            key = "mods.cond.lt";
            break;
        case mod::Condition::Op::kLe:
            key = "mods.cond.le";
            break;
        case mod::Condition::Op::kGt:
            key = "mods.cond.gt";
            break;
        case mod::Condition::Op::kGe:
            key = "mods.cond.ge";
            break;
        default:
            break;
        }
        return content::CoreText(key, {{"option", label}, {"value", value}});
    }
    case K::kTrue:
        break;
    }
    return "";
}

std::string ModsWindow::ConflictText(const std::string& chord, const std::string& owner) const {
    // owner: "game:<key>", "<mod>.<option key>" or "<mod>.panel.<panel id>"
    std::string what = owner;
    if (owner.rfind(kGameOwner, 0) == 0) {
        what = content::CoreText("mods.key.conflictGame", {{"key", owner.substr(std::string(kGameOwner).size())}});
    } else {
        const size_t dot = owner.find('.');
        const int om = store_.Find(owner.substr(0, dot));
        const std::string rest = owner.substr(dot + 1);
        if (om >= 0 && rest.rfind(kPanelOwner, 0) == 0) {
            what = store_.ModName(om) + ": " + store_.Text(om, "panel." + rest.substr(std::string(kPanelOwner).size()));
        } else if (const int oo = om < 0 ? -1 : store_.Mod(om).pkg.decl.IndexOf(rest); oo >= 0) {
            what = store_.ModName(om) + ": " + store_.Text(om, store_.Mod(om).pkg.decl.options[size_t(oo)].labelId);
        }
    }
    return content::CoreText("mods.key.conflict", {{"chord", chord}, {"what", what}});
}

std::string ModsWindow::NeedsText(int option) const {
    const mod::OptionDecl& d = store_.Mod(mod_).pkg.decl.options[size_t(option)];
    if (store_.lockedBy) {
        const std::string lock = store_.lockedBy(mod_, option);
        if (!lock.empty()) return lock;
    }
    if (d.inDevelopment) return content::CoreText("mods.inDevelopment.hint");
    if (!store_.Editable(mod_, option))
        return content::CoreText(store_.Context().multiplayer && d.midGame ? "mods.fixedInNetwork" : "mods.fixedInGame");
    const std::string own = "option." + d.key + ".disabled";
    if (store_.HasText(mod_, own)) return store_.Text(mod_, own);
    if (d.enabledIf) return content::CoreText("mods.needs", {{"condition", ConditionText(*d.enabledIf)}});
    return "";
}

std::string ModsWindow::ScopeSummary() const {
    const mod::ModDecl& d = store_.Mod(mod_).pkg.decl;
    bool hasUi = false, hasRule = false, hasSystem = false;
    for (const mod::OptionDecl& o : d.options) {
        hasUi = hasUi || o.scope == Scope::kUi;
        hasRule = hasRule || o.scope == Scope::kRule;
        hasSystem = hasSystem || o.scope == Scope::kSystem;
    }
    std::string s = content::CoreText(hasRule && hasUi ? "mods.scope.both"
                                      : hasRule        ? "mods.scope.rules"
                                                       : "mods.scope.ui");
    if (hasSystem) s += content::CoreText("mods.scope.system");
    // the built-in groups have the mods' own versions in their descriptions
    return d.builtin ? s : content::CoreText("mods.version", {{"version", d.version}}) + "  " + s;
}

std::string ModsWindow::Breadcrumb() const {
    std::string s = store_.ModName(mod_);
    for (const LayoutItem* p : path_) s += " > " + store_.Text(mod_, "page." + p->id);
    return s;
}

void ModsWindow::Status(const std::string& utf8) { ShowStatus(G(utf8)); }

void ModsWindow::ShowStatus(const std::string& text) {
    status_->SetText(text.c_str());
    if (!(status & 1)) return;  // not open yet: Open draws everything
    DrawWindow(false, kStatusId, kStatusId);
    ui.wm->UpdateScreen(x + status_->x, y + status_->y, status_->width, status_->height);
}

// ---- the rows ----

int ModsWindow::ChangedInside(const std::vector<LayoutItem>& items) const {
    int n = 0;
    for (const LayoutItem& it : items) {
        if (it.kind == LayoutItem::Kind::kOption) {
            const int o = store_.Mod(mod_).pkg.decl.IndexOf(it.id);
            if (o >= 0 && store_.Visible(mod_, o) && store_.DiffersFromDefault(mod_, o)) ++n;  // what the page will show
        } else {
            n += ChangedInside(it.items);
        }
    }
    return n;
}

bool ModsWindow::AnyVisibleInside(const std::vector<LayoutItem>& items) const {
    for (const LayoutItem& it : items) {
        if (it.kind == LayoutItem::Kind::kOption) {
            const int o = store_.Mod(mod_).pkg.decl.IndexOf(it.id);
            if (o >= 0 && store_.Visible(mod_, o)) return true;
        } else if (AnyVisibleInside(it.items)) {
            return true;
        }
    }
    return false;
}

void ModsWindow::PageOptions(const std::vector<LayoutItem>& items, std::vector<int>& out) const {
    for (const LayoutItem& it : items) {
        if (it.kind == LayoutItem::Kind::kOption) {
            const int o = store_.Mod(mod_).pkg.decl.IndexOf(it.id);
            if (o >= 0) out.push_back(o);
        } else {
            PageOptions(it.items, out);
        }
    }
}

// The check boxes of a group come first, two in a line; the other options after them, a line each.
void ModsWindow::AddRows(const std::vector<LayoutItem>& items) {
    const mod::ModDecl& d = store_.Mod(mod_).pkg.decl;
    std::vector<Row> rest;
    const auto flush = [&] {
        rows_.insert(rows_.end(), rest.begin(), rest.end());
        rest.clear();
    };
    for (const LayoutItem& it : items) {
        switch (it.kind) {
        case LayoutItem::Kind::kGroup: {
            const bool advanced = path_.empty() && &it == advancedGroup_;
            if (!advanced && !AnyVisibleInside(it.items)) break;
            flush();
            rows_.push_back({Row::Kind::kGroup, -1, -1, &it, store_.Text(mod_, "group." + it.id)});
            if (folded_.count(&it)) break;
            // the mod's own advanced group holds the "Show advanced options" box (no second heading)
            if (advanced) rows_.push_back({Row::Kind::kAdvanced});
            AddRows(it.items);
            break;
        }
        case LayoutItem::Kind::kPage:
            if (AnyVisibleInside(it.items)) rest.push_back({Row::Kind::kPage, -1, -1, &it});
            break;
        case LayoutItem::Kind::kOption: {
            const int o = d.IndexOf(it.id);
            if (o < 0 || !store_.Visible(mod_, o)) break;
            const mod::OptionDecl& od = d.options[size_t(o)];
            (od.control == Control::kCheck ? rows_ : rest).push_back({Row::Kind::kOption, o});
            if (od.type == OptType::kSet && od.control == Control::kChecklist)
                for (size_t k = 0; k < od.values.size(); ++k) rest.push_back({Row::Kind::kChecklistItem, o, int(k)});
            break;
        }
        }
    }
    flush();
}

// The font a text fits `width` with: the first of the two, or the small one over several lines.
res::Font* ModsWindow::FontFor(const std::string& text, int room) const {
    return labelFont_->StringWidth(text.c_str()) <= room ? labelFont_ : smallFont_;
}

// The panel at the left: the switch of all mods and the mods, a line each.
void ModsWindow::BuildPanel() {
    bool waits = false;  // a switch that takes effect later: said at once, as the pointer is still on the box
    for (int m = 0; m < store_.Count(); ++m) {
        const mod::ModStore::ModState& s = store_.Mod(m);
        waits = waits || (!s.pkg.broken && !s.pkg.decl.hdPack && store_.Wanted(m) != s.active);
    }
    const std::string globalHint =
        Core(!waits ? "mods.switch.globalHint" : store_.ModsOn() ? "mods.switch.globalWaitsOn" : "mods.switch.globalWaitsOff");
    const int left = kPanelX + kPanelMargin, listW = kPanelW - kPanelMargin - kPanelMargin;
    Add(std::make_unique<CheckBox>(ui, left, kGlobalY, kGlobalSwitchId, store_.ModsOn()))
        ->SetHelpText(globalHint.c_str(), nullptr, true);
    Add(std::make_unique<Label>(ui, left + kCheckW + kBoxGap, kGlobalY, listW - kCheckW - kBoxGap, kCheckH,
                                     Core("mods.switch.global").c_str(), kSmallFont, kWhite, kGlobalLabelId, kJustifyLeft, 0,
                                     kTextStyle))
        ->SetHelpText(globalHint.c_str(), nullptr, true);

    // the names whole: in the small font when long, over several lines when longer still
    const int n = int(order_.size()), room = kListBottom - kListTop - kListPad - kListPad;
    std::vector<std::string> names;
    std::vector<int> heights;
    int entryW = 0, total = 0;
    const auto measure = [&](int w) {
        entryW = w, total = 0;
        names.clear(), heights.clear();
        for (const int m : order_) {
            names.push_back(G(store_.ModName(m)));
            const res::Font* f = FontFor(names.back(), entryW - kLinePad - kLinePad);
            const int lines = std::max(1, int(f->FillLines(names.back().c_str(), entryW - kLinePad - kLinePad).size()));
            heights.push_back(lines * f->Height() + kLinePad + kLinePad);
            total += heights.back();
        }
    };
    measure(listW - kListPad - kListPad);
    const bool bar = total > room;
    if (bar) measure(listW - kListPad - kListPad - kScrollW);
    int fit = 0;
    maxTabStart_ = n;
    while (maxTabStart_ > 0 && fit + heights[size_t(maxTabStart_ - 1)] <= room) fit += heights[size_t(--maxTabStart_)];
    if (showChosen_ && n) {
        showChosen_ = false;
        tabStart_ = std::min(tabStart_, tab_);
        int need = 0;
        for (int k = tabStart_; k <= tab_; ++k) need += heights[size_t(k)];
        while (need > room && tabStart_ < tab_) need -= heights[size_t(tabStart_++)];
    }
    tabStart_ = std::clamp(tabStart_, 0, maxTabStart_);
    int top = kListTop + kListPad;
    for (int k = tabStart_; k < n && top + heights[size_t(k)] <= kListBottom - kListPad; ++k) {
        const int m = order_[size_t(k)];
        const bool chosen = k == tab_, off = !store_.Wanted(m) || store_.Mod(m).pkg.broken;
        const std::string name = names[size_t(k)];
        const std::string desc = store_.HasText(m, "mod.description") ? store_.Text(m, "mod.description") : "";
        Add(std::make_unique<HotArea>(ui, left + kListPad, top, entryW, heights[size_t(k)], kTabIds + k,
                                      [this, name, chosen, off](Bitmap16& s, int sx, int sy, const HotArea& self) {
                                          if (chosen) {
                                              s.FillColour(sx, sy, self.width, self.height, Pack(kChosenRgb));
                                              FrameBox(s, sx, sy, self.width, self.height, Pack(kGoldRgb), 1);
                                          }
                                          const int w = self.width - kLinePad - kLinePad;
                                          FontFor(name, w)->DrawBoundedString(name.c_str(), s.Text(), sx + kLinePad, sy, w, self.height,
                                                                              off ? GreyTextColor(ui) : chosen ? kGold : kWhite,
                                                                              res::kAlignLeft | res::kAlignVCenter, -1);
                                      }))
            ->SetHelpText(G(store_.ModName(m) + (desc.empty() ? "" : ": " + FirstSentence(desc))).c_str(),
                          G(store_.ModName(m) + "\n\n" + desc).c_str(), true);
        top += heights[size_t(k)];
    }
    PlaceBar(panelBar_, kListScrollId, left + listW - kListPad - kScrollW + 1, kListTop + kListPad, room, maxTabStart_, tabStart_, std::max(1, n - maxTabStart_),
             [this](int state) { ScrollPanelTo(state); });
}

void ModsWindow::ScrollPanelTo(int first) {
    first = std::clamp(first, 0, maxTabStart_);
    if (first == tabStart_) return;
    tabStart_ = first;
    Rebuild();
}

// A list's scroll bar: there while the list is longer than its place.
void ModsWindow::PlaceBar(std::unique_ptr<ReportingSlider>& bar, int id, int left, int top, int h, int last, int now, int page,
                          std::function<void(int)> moved) {
    if (last <= 0) {
        if (!bar) return;
        RemoveWidget(bar.get());
        widgets.erase(std::remove(widgets.begin(), widgets.end(), bar.get()), widgets.end());
        if (ui.lastHoverWidget == bar.get()) ui.lastHoverWidget = nullptr;
        bar.reset();
        return;
    }
    if (bar && bar->height != h) PlaceBar(bar, id, left, top, h, 0, 0, 0, {});
    if (!bar) {
        bar = std::make_unique<ReportingSlider>(ui, left, top, kScrollW, h, id, last + 1, std::move(moved));
        widgets.push_back(bar.get());
        AddWidget(bar.get(), -1);
    } else {
        bar->UpdateResolution(last + 1);
    }
    bar->pageSize = page;
    bar->Place(now);  // set here, not moved: no report back
}

// The header: the mod's name and switch, its version (on a sub-page the path), its set of settings with the reset.
void ModsWindow::BuildHeader() {
    const mod::ModStore::ModState& s = store_.Mod(mod_);
    const mod::ModDecl& d = s.pkg.decl;
    const auto text = [&](int left, int top, int w, int h, const std::string& t, const char* font, int color, int id, uint32_t justify,
                          const std::string& hint = "") {
        Add(std::make_unique<Label>(ui, left, top, w, h, t.c_str(), font, color, id, justify, 0, kTextStyle))
            ->SetHelpText(hint.c_str(), nullptr, true);
    };
    const int right = kMainW - kMargin, box = right - kCheckW, nameW = box - kSwitchTextW - kBoxGap - kControlGap - kMargin;
    const std::string name = G(store_.ModName(mod_));
    res::Font* big = ui.GetFont("bigfont.fnt");
    const bool fits = big->StringWidth(name.c_str()) <= nameW;
    ui.Dispose(big);
    text(kMargin, kNameY, nameW, kNameH, name, fits ? "bigfont.fnt" : FontFor(name, nameW) == labelFont_ ? kLabelFont : kSmallFont, kGold,
         kNameId, kJustifyLeft);
    Add(std::make_unique<HotArea>(ui, kMargin, kRuleY, kMainW - kMargin - kMargin, kRuleH, kRuleId,
                                  [](Bitmap16& b, int sx, int sy, const HotArea& self) {
                                      b.FillColour(sx, sy, self.width, 1, Pack(kRuleDark));
                                      b.FillColour(sx, sy + 1, self.width, 1, Pack(kGoldRgb));
                                  }));
    if (s.pkg.broken) return;

    const std::string hint = store_.HasText(mod_, "switch.hint") ? G(store_.Text(mod_, "switch.hint")) : Core("mods.switch.modHint");
    Add(std::make_unique<CheckBox>(ui, box, kNameY + (kNameH - kCheckH) / kHalf, kModSwitchId, s.enabled))
        ->SetHelpText(hint.c_str(), nullptr, true);
    text(box - kBoxGap - kSwitchTextW, kNameY, kSwitchTextW, kNameH, Core("mods.switch.on"), kLabelFont, kWhite, kModSwitchLabelId,
         kJustifyRight, hint);
    int infoW = right - kMargin;
    if (store_.Wanted(mod_) != (d.hdPack ? s.activeAtStart : s.active)) {
        const std::string note =
            Core(store_.SwitchTimeOf(mod_) == mod::ModStore::SwitchTime::kRestart ? "mods.switch.restart" : "mods.switch.nextGame");
        const int w = smallFont_->StringWidth(note.c_str()) + kLinePad;
        infoW -= w + kControlGap;
        text(right - w, kInfoY, w, kInfoH, note, kSmallFont, kGold, kNoteId, kJustifyRight, hint);
    }
    if (path_.empty()) text(kMargin, kInfoY, infoW, kInfoH, G(ScopeSummary()), kSmallFont, kWhite, kInfoId, kJustifyLeft);
    else text(kMargin, kInfoY, infoW, kInfoH, G(Breadcrumb()), kSmallFont, kGold, kCrumbId, kJustifyLeft);

    if (!s.active || d.options.empty()) return;  // nothing to choose or to reset
    const bool own = store_.Custom(mod_), two = store_.TwoSets(mod_);
    const std::string set = own                ? Core("mods.preset.custom")
                            : two              ? Core("mods.defaults")
                            : s.preset.empty() ? Core("mods.preset.default")
                                               : G(store_.Text(mod_, "preset." + s.preset));
    const std::string setHint = Core(two ? "mods.preset.hintBuiltin" : "mods.preset.hint");
    const int cy = kSetY + (kSetH - kArrowH) / kHalf, from = kMargin + kSetLabelW;
    text(kMargin, kSetY, kSetLabelW, kSetH, Core("mods.preset"), kLabelFont, kWhite, kSetLabelId, kJustifyLeft, setHint);
    auto* l = Add(std::make_unique<ArrowButton>(ui, from, cy, kSetLeftId, ArrowButton::kLeft));
    text(from + kArrowW, kSetY, kSetNameW, kSetH, set, FontFor(set, kSetNameW) == labelFont_ ? kLabelFont : kSmallFont,
         own ? kWhite : kGold, kSetNameId, kJustifyCenter, setHint);
    auto* r = Add(std::make_unique<ArrowButton>(ui, from + kArrowW + kSetNameW, cy, kSetRightId, ArrowButton::kRight));
    if (two && !own && !store_.HasOwn(mod_))  // no other set yet
        for (ArrowButton* a : {l, r}) a->status = int16_t(a->status | kStDimmed);
    auto* reset = Add(std::make_unique<LeatherButton>(ui, right - kButtonW, kSetY + (kSetH - kButtonH) / kHalf, kButtonW, kButtonH,
                                                      kDefaultsId, Core("mods.reset").c_str()));
    reset->SetHelpText(Core("mods.defaults.hint").c_str(), nullptr, true);
    if (!own) reset->status = int16_t(reset->status | kStDimmed), AddHintOver(*reset);
}

void ModsWindow::NextSet(int step) {
    const mod::ModStore::ModState& s = store_.Mod(mod_);
    const bool own = store_.Custom(mod_);
    if (store_.TwoSets(mod_)) {
        if (own) store_.ApplyPreset(mod_, s.pkg.decl.builtin ? s.pkg.decl.defaultPreset : "");
        else if (store_.HasOwn(mod_)) store_.ApplyOwn(mod_);
        else return;
    } else {
        std::vector<std::string> ids = {""};
        for (const mod::Preset& p : s.pkg.decl.presets) ids.push_back(p.id);
        const int n = int(ids.size()), at = int(std::find(ids.begin(), ids.end(), s.preset) - ids.begin());
        store_.ApplyPreset(mod_, ids[size_t(s.custom ? at : (at + n + step) % n)]);  // from changes back to their set first
    }
    Changed();
    Rebuild();
}

void ModsWindow::BuildOptionControl(const Row& row, int index, int rowTop, int& controlLeft) {
    const mod::OptionDecl& d = store_.Mod(mod_).pkg.decl.options[size_t(row.option)];
    const int right = controlLeft;
    const int cy = rowTop + (kRowH - kCheckH) / kHalf;
    const int by = rowTop + (kRowH - kBoxH) / kHalf;
    const OptValue& v = store_.Value(mod_, row.option);
    auto dropdown = [&](const std::string& text) {
        controlLeft = right - kArrowW - kDropdownTextW - kArrowW;
        Add(std::make_unique<ArrowButton>(ui, controlLeft, cy, RowId(index, kPartLeft), ArrowButton::kLeft));
        Add(std::make_unique<Label>(ui, controlLeft + kArrowW, rowTop, kDropdownTextW, kRowH, text.c_str(),
                                         kLabelFont, kWhite, RowId(index, kPartMain), kJustifyCenter, 0, kTextStyle));
        Add(std::make_unique<ArrowButton>(ui, right - kArrowW, cy, RowId(index, kPartRight), ArrowButton::kRight));
    };
    switch (d.control) {
    case Control::kCheck:
        break;  // BuildCheck
    case Control::kRadio: {
        int xr = right;
        for (int k = int(d.values.size()) - 1; k >= 0; --k) {
            const std::string name = ValueName(row.option, k);
            const int w = labelFont_->StringWidth(name.c_str());
            xr -= w;
            Add(std::make_unique<Label>(ui, xr, rowTop, w, kRowH, name.c_str(), kLabelFont,
                                             v.i == k ? kGold : kWhite, RowId(index, kPartRadio + k), kJustifyLeft, 0,
                                             kTextStyle));
            xr -= kCheckW + kBoxGap;
            Add(std::make_unique<CheckBox>(ui, xr, cy, RowId(index, kPartRadio + k + int(d.values.size())), v.i == k));
            xr -= kRadioGap;
        }
        controlLeft = xr;
        break;
    }
    case Control::kDropdown:
        dropdown(ValueText(row.option));
        break;
    case Control::kSlider: {
        controlLeft = right - kSliderW - kControlGap - kSliderValueW;
        const int states = (d.max - d.min) / d.step + 1;
        const int r = index;
        auto* s = Add(std::make_unique<ReportingSlider>(ui, controlLeft, rowTop + (kRowH - kSliderH) / kHalf, kSliderW,
                                                        kSliderH, RowId(index, kPartMain), states,
                                                        [this, r](int state) { SliderMoved(r, state); }));
        s->Place((v.i - d.min) / d.step);
        sliderValues_[size_t(index)] = Add(std::make_unique<Label>(
            ui, right - kSliderValueW, rowTop, kSliderValueW, kRowH, ValueText(row.option).c_str(), kLabelFont, kWhite,
            RowId(index, kPartValue), kJustifyRight, 0, kTextStyle));
        break;
    }
    case Control::kField: {
        controlLeft = right - kArrowW - kFieldTextW - kArrowW;
        Add(std::make_unique<ArrowButton>(ui, controlLeft, cy, RowId(index, kPartLeft), ArrowButton::kLeft));
        const std::string text = ValueText(row.option);
        Add(std::make_unique<HotArea>(
            ui, controlLeft + kArrowW + kFieldTextInset, by, kFieldTextW - kFieldTextInset - kFieldTextInset, kBoxH,
            RowId(index, kPartMain), [this, text](Bitmap16& s, int sx, int sy, const HotArea& self) {
                s.FillColour(sx, sy, self.width, self.height, Pack(kBoxRgb));
                FrameBox(s, sx, sy, self.width, self.height, Pack(kGreyRgb), 1);
                const res::TextSurface surface = s.Text();
                // the small font when the value's text does not fit the box
                res::Font* f = labelFont_->StringWidth(text.c_str()) <= self.width ? labelFont_ : smallFont_;
                f->DrawBoundedString(text.c_str(), surface, sx, sy, self.width, self.height, kWhite,
                                     res::kAlignCenter | res::kAlignVCenter, -1);
            }));
        Add(std::make_unique<ArrowButton>(ui, right - kArrowW, cy, RowId(index, kPartRight), ArrowButton::kRight));
        break;
    }
    case Control::kSwatch: {
        controlLeft = right - kSwatchBoxW;
        uint32_t rgb = 0;
        mod::ColorRgb(v.text, rgb);
        const std::string name = ValueText(row.option);
        Add(std::make_unique<HotArea>(
            ui, controlLeft, by, kSwatchBoxW, kBoxH, RowId(index, kPartMain),
            [this, rgb, name](Bitmap16& s, int sx, int sy, const HotArea& self) {
                s.FillColour(sx, sy, self.width, self.height, Pack(kBoxRgb));
                s.FillColour(sx + kHalf, sy + kHalf, kSwatchW, self.height - kHalf - kHalf, Pack(rgb));
                FrameBox(s, sx, sy, self.width, self.height, Pack(kGreyRgb), 1);
                const res::TextSurface surface = s.Text();
                smallFont_->DrawBoundedString(name.c_str(), surface, sx + kSwatchW + kLinePad, sy,
                                              self.width - kSwatchW - kLinePad, self.height, kWhite,
                                              res::kAlignLeft | res::kAlignVCenter, -1);
            }));
        break;
    }
    case Control::kKeyCap: {
        controlLeft = right - kKeyCapW;
        const std::string chord = ValueText(row.option);
        const bool conflict = !store_.KeyConflicts(mod_, row.option).empty();
        Add(std::make_unique<HotArea>(ui, controlLeft, by, kKeyCapW, kBoxH, RowId(index, kPartMain),
                                      [this, chord, conflict](Bitmap16& s, int sx, int sy, const HotArea& self) {
                                          s.FillColour(sx, sy, self.width, self.height, Pack(kBoxRgb));
                                          FrameBox(s, sx, sy, self.width, self.height,
                                                   Pack(conflict ? kRedRgb : kGoldRgb), conflict ? kConflictFrame : 1);
                                          const res::TextSurface surface = s.Text();
                                          labelFont_->DrawBoundedString(chord.c_str(), surface, sx, sy, self.width,
                                                                        self.height, kGold,
                                                                        res::kAlignCenter | res::kAlignVCenter, -1);
                                      }));
        if (conflict) {
            controlLeft -= kControlGap + kMarkSize;
            Add(std::make_unique<HotArea>(
                ui, controlLeft, rowTop + (kRowH - kMarkSize) / kHalf, kMarkSize, kMarkSize,
                RowId(index, kPartMark), [](Bitmap16& s, int sx, int sy, const HotArea& self) {
                    s.FillColour(sx, sy, self.width, self.height, Pack(kRedRgb));
                }));
        }
        break;
    }
    case Control::kPopup: {
        controlLeft = right - kSummaryW;
        const std::string summary = ValueText(row.option);
        Add(std::make_unique<HotArea>(ui, controlLeft, by, kSummaryW, kBoxH, RowId(index, kPartMain),
                                      [this, summary](Bitmap16& s, int sx, int sy, const HotArea& self) {
                                          s.FillColour(sx, sy, self.width, self.height, Pack(kBoxRgb));
                                          FrameBox(s, sx, sy, self.width, self.height, Pack(kGreyRgb), 1);
                                          const res::TextSurface surface = s.Text();
                                          smallFont_->DrawBoundedString(
                                              (summary + "  ...").c_str(), surface, sx + kLinePad, sy,
                                              self.width - kLinePad - kLinePad, self.height, kWhite,
                                              res::kAlignLeft | res::kAlignVCenter, -1);
                                      }));
        break;
    }
    case Control::kChecklist:
        controlLeft = right;
        break;  // the items are rows of their own
    case Control::kButton: {
        controlLeft = right - kButtonW;
        Add(std::make_unique<LeatherButton>(ui, controlLeft, rowTop + (kRowH - kButtonH) / kHalf, kButtonW, kButtonH, RowId(index, kPartMain),
                G(store_.Text(mod_, "option." + d.key + ".button")).c_str()));
        break;
    }
    case Control::kTable: {
        controlLeft = right - kPageCountW;
        Add(std::make_unique<Label>(ui, controlLeft, rowTop, kPageCountW, kRowH, ValueText(row.option).c_str(),
                                         kSmallFont, Label::kGrey, RowId(index, kPartValue), kJustifyRight, 0, kTextStyle));
        break;
    }
    }
}

// The width of a check box's text in a row `w` wide.
int ModsWindow::CheckTextWidth(const Row& row, int w) const {
    const bool adv = row.kind == Row::Kind::kOption &&
                     store_.Mod(mod_).pkg.decl.options[size_t(row.option)].visibility == mod::Visibility::kAdvanced;
    return w - kCheckW - kBoxGap - (adv ? kAdvW : 0);
}

// A check box with its text at its right (an option, an item of a checklist, the box of the advanced options).
void ModsWindow::BuildCheck(const Row& row, int index, int rowTop, bool on, const std::string& label, bool enabled) {
    Add(std::make_unique<CheckBox>(ui, row.x, rowTop + (row.height - kCheckH) / kHalf, RowId(index, kPartMain), on));
    const int textW = CheckTextWidth(row, row.w);
    int left = row.x + kCheckW + kBoxGap;
    if (row.x + row.w - left > textW) {
        Add(std::make_unique<Label>(ui, left, rowTop, kAdvW, row.height, Core("mods.advanced.mark").c_str(), kSmallFont, Label::kGrey,
                                         RowId(index, kPartAdv), kJustifyLeft, 0, kTextStyle));
        left += kAdvW;
    }
    Add(std::make_unique<Label>(ui, left, rowTop, textW, row.height, label.c_str(), kLabelFont, enabled ? kWhite : Label::kGrey,
                                     RowId(index, kPartLabel), kJustifyLeft, 0, kTextStyle));
}

void ModsWindow::BuildRow(const Row& row, int index, int rowTop) {
    const int rowRight = kRowRight;
    switch (row.kind) {
    case Row::Kind::kGroup: {
        const std::string text = G((!row.page ? "" : folded_.count(row.page) ? FoldLabel::kFolded : FoldLabel::kOpen) + row.text);
        const int w = rowRight - kRowLeft, id = RowId(index, kPartLabel);
        std::unique_ptr<Label> heading;
        if (row.page) heading = std::make_unique<FoldLabel>(ui, kRowLeft, rowTop, w, row.height, text.c_str(), kLabelFont, kGold, id, kJustifyLeft, 0, kTextStyle);
        else heading = std::make_unique<Label>(ui, kRowLeft, rowTop, w, row.height, text.c_str(), kLabelFont, kGold, id, kJustifyLeft, 0, kTextStyle);
        Add(std::move(heading))->SetHelpText(row.page ? Core("mods.group.hint").c_str() : "", nullptr, true);
        return;
    }
    case Row::Kind::kMessage:
        Add(std::make_unique<Label>(ui, kLabelX, rowTop, rowRight - kLabelX, row.height, G(row.text).c_str(),
                                         kSmallFont, row.error ? kGold : kWhite, RowId(index, kPartLabel), kJustifyLeft,
                                         0, kTextStyle));
        return;
    case Row::Kind::kPage: {
        const std::string name = G(store_.Text(mod_, "page." + row.page->id));
        const int changedCount = ChangedInside(row.page->items);
        const std::string count =
            (changedCount ? G(content::CoreText("mods.page.changed", {{"count", changedCount}})) + "  " : "") + ">";
        auto* label = Add(std::make_unique<Label>(ui, kLabelX, rowTop, rowRight - kPageCountW - kLabelX,
                                                       row.height, name.c_str(), kLabelFont, kWhite,
                                                       RowId(index, kPartLabel), kJustifyLeft, 0, kTextStyle));
        const std::string hint = G(
            content::CoreText("mods.page.hint", {{"page", store_.Text(mod_, "page." + row.page->id)}}));
        label->SetHelpText(hint.c_str(), nullptr, true);
        Add(std::make_unique<Label>(ui, rowRight - kPageCountW, rowTop, kPageCountW, row.height, count.c_str(),
                                         kLabelFont, changedCount ? kGold : kWhite, RowId(index, kPartMain),
                                         kJustifyRight, 0, kTextStyle))
            ->SetHelpText(hint.c_str(), nullptr, true);
        return;
    }
    case Row::Kind::kAdvanced: {
        const size_t before = content_.size();
        BuildCheck(row, index, rowTop, store_.Mod(mod_).showAdvanced, Core("mods.advanced.label"), true);
        for (size_t i = before; i < content_.size(); ++i) content_[i]->SetHelpText(Core("mods.advanced.hint").c_str(), nullptr, true);
        return;
    }
    case Row::Kind::kOwn: {
        const size_t before = content_.size();
        BuildCheck(row, index, rowTop, own_.get(), own_.label(), !own_.forbidden);
        for (size_t i = before; i < content_.size(); ++i) content_[i]->SetHelpText(own_.about().c_str(), nullptr, true);
        return;
    }
    case Row::Kind::kPanel: {
        // a quick panel: its title, its hotkey (a key cap like a key binding) and Open
        const mod::PanelDecl& p = store_.Mod(mod_).pkg.decl.panels[size_t(row.item)];
        const std::string title = G(store_.Text(mod_, "panel." + p.id));
        const std::string chord = store_.Mod(mod_).panelKeys[size_t(row.item)];
        const std::vector<std::string> conflicts = store_.PanelKeyConflicts(mod_, row.item);
        const bool conflict = !conflicts.empty();
        const int by = rowTop + (row.height - kBoxH) / kHalf;
        const int open = rowRight - kButtonW;
        const int cap = open - kControlGap - kKeyCapW;
        std::string statusText = G(
            content::CoreText("mods.panel.hint", {{"title", store_.Text(mod_, "panel." + p.id)}}));
        if (conflict) statusText = G(ConflictText(chord, conflicts.front()));
        Add(std::make_unique<Label>(ui, kLabelX, rowTop, kPanelTitleW, row.height, title.c_str(),
                                         kLabelFont, kWhite, RowId(index, kPartLabel), kJustifyLeft, 0, kTextStyle))
            ->SetHelpText(statusText.c_str(), nullptr, true);
        const std::string capText = chord.empty() ? Core("mods.key.unbound") : chord;
        Add(std::make_unique<HotArea>(ui, cap, by, kKeyCapW, kBoxH, RowId(index, kPartMain),
                                      [this, capText, conflict](Bitmap16& s, int sx, int sy, const HotArea& self) {
                                          s.FillColour(sx, sy, self.width, self.height, Pack(kBoxRgb));
                                          FrameBox(s, sx, sy, self.width, self.height,
                                                   Pack(conflict ? kRedRgb : kGoldRgb), conflict ? kConflictFrame : 1);
                                          const res::TextSurface surface = s.Text();
                                          labelFont_->DrawBoundedString(capText.c_str(), surface, sx, sy, self.width,
                                                                        self.height, kGold,
                                                                        res::kAlignCenter | res::kAlignVCenter, -1);
                                      }))
            ->SetHelpText(statusText.c_str(), nullptr, true);
        if (conflict)
            Add(std::make_unique<HotArea>(ui, cap - kControlGap - kMarkSize, rowTop + (row.height - kMarkSize) / kHalf,
                                          kMarkSize, kMarkSize, RowId(index, kPartMark),
                                          [](Bitmap16& s, int sx, int sy, const HotArea& self) {
                                              s.FillColour(sx, sy, self.width, self.height, Pack(kRedRgb));
                                          }));
        Add(std::make_unique<LeatherButton>(ui, open, rowTop + (row.height - kButtonH) / kHalf, kButtonW, kButtonH, RowId(index, kPartRight),
                Core("mods.panel.open").c_str()))
            ->SetHelpText(statusText.c_str(), nullptr, true);
        return;
    }
    case Row::Kind::kChecklistItem:
    case Row::Kind::kOption:
        break;
    }
    // an option: a check box in its half of the line, any other control at the right of its label
    const mod::OptionDecl& d = store_.Mod(mod_).pkg.decl.options[size_t(row.option)];
    const bool enabled = store_.Enabled(mod_, row.option) && store_.Editable(mod_, row.option);
    const size_t before = content_.size();
    if (row.kind == Row::Kind::kChecklistItem) {
        BuildCheck(row, index, rowTop, (store_.Value(mod_, row.option).mask >> row.item) & 1, ValueName(row.option, row.item), enabled);
    } else if (d.control == Control::kCheck) {
        BuildCheck(row, index, rowTop, store_.Value(mod_, row.option).i != 0, OptionLabel(row.option), enabled);
    } else {
        int controlLeft = kRowRight;
        BuildOptionControl(row, index, rowTop + (row.height - kRowH) / kHalf, controlLeft);
        int labelX = kLabelX;
        if (d.visibility == mod::Visibility::kAdvanced) {
            Add(std::make_unique<Label>(ui, kLabelX, rowTop, kAdvW, row.height, Core("mods.advanced.mark").c_str(), kSmallFont,
                                             Label::kGrey, RowId(index, kPartAdv), kJustifyLeft, 0, kTextStyle));
            labelX += kAdvW;
        }
        Add(std::make_unique<Label>(ui, labelX, rowTop, controlLeft - kControlGap - labelX, row.height,
                                         OptionLabel(row.option).c_str(), kLabelFont, enabled ? kWhite : Label::kGrey,
                                         RowId(index, kPartLabel), kJustifyLeft, 0, kTextStyle));
    }
    // hints: the first sentence in the status bar, everything on a right click
    std::string hint = OptionHint(row.option);
    std::string rclick = hint;
    std::string statusText = FirstSentence(hint);
    if (const std::string origin = OriginText(row.option); !origin.empty()) rclick += "\n\n" + origin;
    if (!enabled) {
        const std::string needs = G(NeedsText(row.option));
        if (!needs.empty()) {
            statusText = static_cast<const StatusBar*>(status_)->WithReason(statusText, FirstSentence(hint), needs);
            rclick += "\n\n" + needs;
        }
    }
    if (d.type == OptType::kKey)
        for (const std::string& c : store_.KeyConflicts(mod_, row.option)) {
            const std::string line = G(ConflictText(store_.Value(mod_, row.option).text, c));
            statusText = line;
            rclick += "\n\n" + line;
        }
    if (d.type == OptType::kTable) rclick += "\n\n" + Core("mods.table.hint");
    for (size_t i = before, end = content_.size(); i < end; ++i) {
        Widget* w = content_[i].get();
        w->SetHelpText(statusText.c_str(), rclick.c_str(), true);
        if (enabled) continue;
        // a disabled row: texts grey, controls darkened and deaf
        if (auto* t = dynamic_cast<Label*>(w))
            t->color = Label::kGrey;
        else
            w->status = int16_t(w->status | kStDimmed), AddHintOver(*w);
    }
}

void ModsWindow::ShowOwnCheck(const std::string& modId, OwnCheck check) {
    ownMod_ = modId, own_ = std::move(check);
    Rebuild();
}

void ModsWindow::BuildRows() {
    rows_.clear();
    if (mod_ < 0) {
        rows_.push_back({Row::Kind::kMessage, -1, -1, nullptr, content::CoreText("mods.none")});
    } else if (store_.Mod(mod_).pkg.broken) {
        const mod::ModPackage& p = store_.Mod(mod_).pkg;
        Row head{Row::Kind::kMessage, -1, -1, nullptr, content::CoreText("mods.broken", {{"count", p.ErrorCount()}})};
        head.error = true;
        rows_.push_back(head);
        for (const mod::Diagnostic& dg : p.diagnostics)
            if (dg.error) rows_.push_back({Row::Kind::kMessage, -1, -1, nullptr, dg.Text()});
    } else if (path_.empty() && !store_.Mod(mod_).active) {
        // why nothing shows: an inactive mod is not loaded (a built-in group: the original game)
        const bool builtin = store_.Mod(mod_).pkg.decl.builtin;
        const char* why = !store_.ModsOn()           ? "mods.switch.allOff"
                          : store_.Mod(mod_).enabled   ? "mods.switch.waitsOn"
                                                       : "mods.switch.off";
        const std::string own = std::string("switch.") + (store_.Mod(mod_).enabled ? "waitsOn" : "off");
        rows_.push_back({Row::Kind::kMessage, -1, -1, nullptr,
                         store_.ModsOn() && (builtin || store_.Mod(mod_).pkg.decl.hdPack) && store_.HasText(mod_, own) ? store_.Text(mod_, own) : content::CoreText(why)});
    } else {
        const mod::ModDecl& d = store_.Mod(mod_).pkg.decl;
        // A group "advanced" of the mod's own with nothing but advanced options (wider_world's) takes the box. Any other
        // heading over it would name something else: SoD_SP's section with its one experimental option did.
        constexpr const char* kAdvancedGroup = "advanced";
        advancedGroup_ = nullptr;
        if (d.HasAdvanced())
            for (const LayoutItem& it : d.layout) {
                if (it.kind != LayoutItem::Kind::kGroup || it.id != kAdvancedGroup || it.items.empty()) continue;
                bool allAdvanced = true;
                for (const LayoutItem& ch : it.items) {
                    const mod::OptionDecl* od = ch.kind == LayoutItem::Kind::kOption ? d.Find(ch.id) : nullptr;
                    if (!od || od->visibility != mod::Visibility::kAdvanced) allAdvanced = false;
                }
                if (allAdvanced) advancedGroup_ = &it;
            }
        AddRows(CurrentItems());
        if (path_.empty() && !d.panels.empty()) {
            rows_.push_back({Row::Kind::kGroup, -1, -1, nullptr, content::CoreText("mods.panel.group")});
            for (size_t p = 0; p < d.panels.size(); ++p) rows_.push_back({Row::Kind::kPanel, -1, int(p)});
        }
        if (path_.empty() && d.HasAdvanced() && !advancedGroup_) {
            rows_.push_back({Row::Kind::kGroup, -1, -1, nullptr, content::CoreText("mods.advanced.group")});
            rows_.push_back({Row::Kind::kAdvanced});
        }
        // a mod without settings: what it is
        if (rows_.empty() && store_.HasText(mod_, "mod.description"))
            rows_.push_back({Row::Kind::kMessage, -1, -1, nullptr, store_.Text(mod_, "mod.description")});
    }
    // After the options: a recording's clicks from before it meet the rows they were made on.
    if (own_.get && mod_ >= 0 && path_.empty() && store_.Mod(mod_).pkg.decl.id == ownMod_) {
        rows_.push_back({Row::Kind::kGroup, -1, -1, nullptr, content::CoreText("mods.record.group")});
        rows_.push_back({Row::Kind::kOwn});
    }
    PlaceRows();
}

// Every row's place: a check box takes half a line (its text on two lines at the most, else the whole line), two of them
// share one; any other row has a line of its own. A line is as high as its texts need.
void ModsWindow::PlaceRows() {
    lines_.clear();
    sliderValues_.assign(rows_.size(), nullptr);
    const auto textHeight = [&](const std::string& text, int room) {
        const int n = std::max(1, int(labelFont_->FillLines(text.c_str(), room).size()));
        return std::pair<int, int>(n, std::max(kRowH, n * labelFont_->Height() + kLinePad));
    };
    bool half = false;  // the last line has room for one more check box
    for (int i = 0; i < int(rows_.size()); ++i) {
        Row& r = rows_[size_t(i)];
        r.x = kLabelX, r.w = kRowRight - kLabelX, r.height = kRowH;
        const bool item = r.kind == Row::Kind::kChecklistItem;
        const bool check = item || (r.kind == Row::Kind::kOption &&
                                    store_.Mod(mod_).pkg.decl.options[size_t(r.option)].control == Control::kCheck);
        if (check) {
            const std::string text = item ? ValueName(r.option, r.item) : OptionLabel(r.option);
            const auto [n, high] = textHeight(text, CheckTextWidth(r, kCellW));
            if (n <= kCellLines) {
                r.w = kCellW, r.height = high;
                if (half) {
                    r.x = kLabelX + kCellW + kColumnGap;
                    lines_.back().count = kCheckColumns;
                    Row& other = rows_[size_t(i - 1)];
                    other.height = r.height = lines_.back().height = std::max(other.height, r.height);
                    half = false;
                    continue;
                }
                half = true;
            } else {
                r.height = textHeight(text, CheckTextWidth(r, r.w)).second;
                half = false;
            }
        } else {
            half = false;
            if (r.kind == Row::Kind::kMessage)
                r.height = std::max(kRowH, int(smallFont_->FillLines(G(r.text).c_str(), r.w).size()) * smallFont_->Height() + kLinePad);
            else if (r.kind == Row::Kind::kPanel)
                r.height = textHeight(G(store_.Text(mod_, "panel." + store_.Mod(mod_).pkg.decl.panels[size_t(r.item)].id)), kPanelTitleW).second;
            else if (r.kind == Row::Kind::kOption)
                r.height = textHeight(OptionLabel(r.option), LabelWidth(i)).second;
        }
        lines_.push_back({i, 1, r.height});
    }
}

// What an option's control leaves to its label (the control is built at a scratch position and taken away).
int ModsWindow::LabelWidth(int index) {
    const Row& r = rows_[size_t(index)];
    const size_t mark = content_.size();
    int controlLeft = kRowRight;
    BuildOptionControl(r, index, kRowsTop, controlLeft);
    while (content_.size() > mark) {
        Widget* w = content_.back().get();
        RemoveWidget(w);
        widgets.erase(std::remove(widgets.begin(), widgets.end(), w), widgets.end());
        content_.pop_back();
    }
    sliderValues_[size_t(index)] = nullptr;
    const bool adv = store_.Mod(mod_).pkg.decl.options[size_t(r.option)].visibility == mod::Visibility::kAdvanced;
    return controlLeft - kControlGap - kLabelX - (adv ? kAdvW : 0);
}

// The first line of the list's last page: as many of the last lines as fit.
int ModsWindow::LastFirstLine() const {
    int first = int(lines_.size()), left = rowsBottom_ - kRowsTop;
    while (first > 0 && (left -= lines_[size_t(first - 1)].height) >= 0) --first;
    return std::clamp(first, 0, std::max(0, int(lines_.size()) - 1));
}

int ModsWindow::LineOf(Row::Kind kind) const {
    for (size_t l = 0; l < lines_.size(); ++l)
        if (rows_[size_t(lines_[l].first)].kind == kind) return int(l);
    return -1;
}

void ModsWindow::Rebuild() {
    ClearContent();
    contentX_ = 0;
    BuildPanel();
    contentX_ = kMainX;
    // the constraints the values break, over the hint box
    rowsBottom_ = kRowsBottom;
    if (mod_ >= 0) {
        BuildHeader();
        std::string broken;
        for (const mod::Constraint* c : store_.Violated(mod_))
            broken += (broken.empty() ? "" : "  ") + store_.Text(mod_, "constraint." + c->id);
        if (!broken.empty()) {
            rowsBottom_ -= kConstraintH;
            Add(std::make_unique<Label>(ui, kMargin, rowsBottom_, kMainW - kMargin - kMargin, kConstraintH, G(broken).c_str(),
                                             kSmallFont, kGold, kConstraintId, kJustifyCenter, 0, kTextStyle));
        }
    }
    BuildRows();
    // the lines that fit from the scroll position; the list may have become shorter (the advanced options hidden, the mod
    // switched off)
    maxScroll_ = LastFirstLine();
    scroll_ = std::clamp(scroll_, 0, maxScroll_);
    int top = kRowsTop, last = scroll_;
    for (; last < int(lines_.size()) && top + lines_[size_t(last)].height <= rowsBottom_; ++last) {
        const Line& line = lines_[size_t(last)];
        // an open group's name never stands alone at the page's end
        const Row& head = rows_[size_t(line.first)];
        if (last > scroll_ && head.kind == Row::Kind::kGroup && last + 1 < int(lines_.size()) && !(head.page && folded_.count(head.page)) &&
            top + line.height + lines_[size_t(last + 1)].height > rowsBottom_)
            break;
        for (int i = line.first; i < line.first + line.count; ++i) BuildRow(rows_[size_t(i)], i, top);
        top += line.height;
    }
    pageLines_ = std::max(1, last - scroll_);
    PlaceBar(scrollBar_, kScrollId, kMainX + kMainW - kMargin - kScrollW, kRowsTop, rowsBottom_ - kRowsTop, maxScroll_, scroll_, pageLines_,
             [this](int state) { ScrollTo(state); });
    // Not before Open (the constructor builds the first page): Open saves the screen under the window first, and the
    // close puts that back. A draw here before it would save the window itself as its background.
    if (!(status & 1)) return;
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    HintUnderPointer();
}

// As WindowEx's, but over nothing the box says how to read the hints.
bool ModsWindow::ProcessHover(int mouseX, int mouseY) {
    const int was = rolloverId;
    WindowEx::ProcessHover(mouseX, mouseY);
    if (rolloverId != was && status_->text.empty()) ShowStatus(Core("mods.intro"));
    return true;
}

// The hint line is of what is under the pointer now, not of the row that was there.
void ModsWindow::HintUnderPointer() {
    int mouseX = 0, mouseY = 0;
    ui.host->MouseCoords(mouseX, mouseY);
    rolloverId = kRolloverUnknown;
    ProcessHover(mouseX, mouseY);
}

void ModsWindow::ScrollTo(int first) {
    first = std::clamp(first, 0, maxScroll_);
    if (first == scroll_) return;
    scroll_ = first;
    Rebuild();
}

// ---- input ----

void ModsWindow::SliderMoved(int row, int state) {
    pendingSliderRow_ = row;
    pendingSliderState_ = state;
    if (row < 0 || row >= int(rows_.size()) || !sliderValues_[size_t(row)]) return;
    // the value text follows the drag at once
    const int o = rows_[size_t(row)].option;
    const mod::OptionDecl& d = store_.Mod(mod_).pkg.decl.options[size_t(o)];
    sliderValues_[size_t(row)]->SetText(IntText(o, d.min + state * d.step).c_str());
    if (status & 1) DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

void ModsWindow::Changed() {
    changed = true;
    if (onChanged) onChanged();
}

void ModsWindow::ChangeOption(int option, const OptValue& v) {
    if (store_.ReplacesOwn(mod_, option, v)) {
        if (ask && !ask(Core("mods.preset.replace"))) {
            Rebuild();  // a slider goes back
            return;
        }
        store_.DropOwn(mod_);
    }
    std::string why;
    if (!store_.Set(mod_, option, v, mod::ChangeReason::kUser, &why)) {
        Status(why);
        return;
    }
    Changed();
    Rebuild();
}

void ModsWindow::OnRowClick(int row, int part) {
    if (row < 0 || row >= int(rows_.size())) return;
    const Row& r = rows_[size_t(row)];
    mod::ModStore::ModState const& s = store_.Mod(mod_);
    switch (r.kind) {
    case Row::Kind::kOwn:
        own_.set(!own_.get());
        Rebuild();
        return;
    case Row::Kind::kGroup:
        if (!r.page) return;
        if (!folded_.erase(r.page)) folded_.insert(r.page);
        Rebuild();
        return;
    case Row::Kind::kPage:
        EnterPage(r.page);
        return;
    case Row::Kind::kAdvanced: {
        const auto above = [&](int line) {  // how far under the list's top edge
            int h = 0;
            for (int l = scroll_; l < line; ++l) h += lines_[size_t(l)].height;
            return h;
        };
        const int shownAt = above(LineOf(Row::Kind::kAdvanced));
        store_.SetShowAdvanced(mod_, !s.showAdvanced);
        Changed();
        Rebuild();
        // the box stays near the pointer and in sight: the advanced options come and go above it too
        int first = LineOf(Row::Kind::kAdvanced), h = 0;
        while (first > 0 && (h += lines_[size_t(first - 1)].height) <= shownAt) --first;
        ScrollTo(first);
        return;
    }
    case Row::Kind::kPanel: {
        if (part == kPartRight) {
            OpenPanel(mod_, r.item);
            return;
        }
        if (part != kPartMain) return;
        const mod::PanelDecl& p = s.pkg.decl.panels[size_t(r.item)];
        std::string chord = s.panelKeys[size_t(r.item)];
        const std::string self = s.pkg.decl.id + ".panel." + p.id;
        const std::string prompt = G(
            content::CoreText("mods.key.prompt", {{"label", store_.Text(mod_, "panel." + p.id)}}));
        if (CaptureKey(ui, PopupTextsNow(), prompt, chord, [this, self](const std::string& c) {
                const std::vector<std::string> others = store_.ChordConflicts(c, self);
                return others.empty() ? std::string() : G(ConflictText(c, others.front()));
            })) {
            store_.SetPanelKey(mod_, r.item, chord);
            Changed();
            Rebuild();
        } else {
            HintUnderPointer();
        }
        return;
    }
    case Row::Kind::kChecklistItem: {
        if (!store_.Enabled(mod_, r.option) || !store_.Editable(mod_, r.option)) return;
        OptValue v = store_.Value(mod_, r.option);
        v.mask ^= uint64_t(1) << r.item;
        ChangeOption(r.option, v);
        return;
    }
    case Row::Kind::kOption:
        break;
    default:
        return;
    }
    const int o = r.option;
    const mod::OptionDecl& d = s.pkg.decl.options[size_t(o)];
    if (!store_.Enabled(mod_, o) || !store_.Editable(mod_, o)) {
        ShowStatus(static_cast<const StatusBar*>(status_)->WithReason("", FirstSentence(OptionHint(o)), G(NeedsText(o))));
        return;
    }
    OptValue v = store_.Value(mod_, o);
    const bool shift = (ui.host->CurrentQualifiers() & kModShift) != 0;
    switch (d.type) {
    case OptType::kBool:
        if (part != kPartMain && part != kPartLabel) return;
        v.i = v.i ? 0 : 1;
        ChangeOption(o, v);
        return;
    case OptType::kEnum: {
        const int n = int(d.values.size());
        if (part >= kPartRadio) {
            v.i = (part - kPartRadio) % n;
        } else if (part == kPartLeft) {
            v.i = (v.i + n - 1) % n;
        } else if (part == kPartRight || part == kPartMain) {
            v.i = (v.i + 1) % n;
        } else {
            return;
        }
        ChangeOption(o, v);
        return;
    }
    case OptType::kFile: {
        const int n = int(d.values.size());
        int k = std::max(0, d.IndexOf(v.text));
        if (part == kPartLeft)
            k = (k + n - 1) % n;
        else if (part == kPartRight || part == kPartMain)
            k = (k + 1) % n;
        else
            return;
        v.text = d.values[size_t(k)];
        ChangeOption(o, v);
        return;
    }
    case OptType::kInt: {
        if (d.control == Control::kSlider) return;  // the slider reports itself
        const int steps = shift ? kShiftSteps : 1;
        if (part == kPartLeft)
            v.i = std::max(d.min, v.i - d.step * steps);
        else if (part == kPartRight)
            v.i = std::min(d.max, v.i + d.step * steps);
        else {
            Status(content::CoreText("mods.field.range", {{"min", d.min}, {"max", d.max}, {"step", d.step}}));
            return;
        }
        ChangeOption(o, v);
        return;
    }
    case OptType::kSet: {
        if (part != kPartMain) return;
        PopupTexts t = {Core("mods.ok"),           Core("mods.cancel"),     Core("mods.set.all"), Core("mods.set.none"),
                        Core("mods.color.custom"), Core("mods.key.clear"),  Core("mods.color.r"), Core("mods.color.g"),
                        Core("mods.color.b"),      Core("mods.key.unbound")};
        std::vector<std::string> names;
        for (int k = 0; k < int(d.values.size()); ++k) names.push_back(ValueName(o, k));
        uint64_t mask = v.mask;
        const int minCount = d.minCount, maxCount = d.maxCount;
        if (ChooseSet(ui, t, OptionLabel(o), names, mask, minCount, maxCount, [this, minCount, maxCount](int count) {
                return count < minCount ? G(content::CoreText("mods.set.tooFew", {{"count", minCount}}))
                                        : G(content::CoreText("mods.set.tooMany", {{"count", maxCount}}));
            })) {
            v.mask = mask;
            ChangeOption(o, v);
        } else {
            HintUnderPointer();
        }
        return;
    }
    case OptType::kColor: {
        if (part != kPartMain) return;
        PopupTexts t = {Core("mods.ok"),           Core("mods.cancel"),     Core("mods.set.all"), Core("mods.set.none"),
                        Core("mods.color.custom"), Core("mods.key.clear"),  Core("mods.color.r"), Core("mods.color.g"),
                        Core("mods.color.b"),      Core("mods.key.unbound")};
        std::vector<std::string> names;
        for (const char* k : kColorNameKeys) names.push_back(Core(k));
        std::string colour = v.text;
        if (ChooseColor(ui, t, OptionLabel(o), names, colour)) {
            v.text = colour;
            ChangeOption(o, v);
        } else {
            HintUnderPointer();
        }
        return;
    }
    case OptType::kKey: {
        if (part != kPartMain) return;
        PopupTexts t = {Core("mods.ok"),           Core("mods.cancel"),     Core("mods.set.all"), Core("mods.set.none"),
                        Core("mods.color.custom"), Core("mods.key.clear"),  Core("mods.color.r"), Core("mods.color.g"),
                        Core("mods.color.b"),      Core("mods.key.unbound")};
        std::string chord = v.text;
        const std::string prompt = G(content::CoreText("mods.key.prompt", {{"label", store_.Text(mod_, d.labelId)}}));
        const std::string self = store_.Mod(mod_).pkg.decl.id + "." + d.key;
        if (CaptureKey(ui, t, prompt, chord, [this, self](const std::string& c) {
                const std::vector<std::string> others = store_.ChordConflicts(c, self);
                return others.empty() ? std::string() : G(ConflictText(c, others.front()));
            })) {
            v.text = chord;
            ChangeOption(o, v);
        } else {
            HintUnderPointer();
        }
        return;
    }
    case OptType::kAction:
        if (part != kPartMain) return;
        store_.Press(mod_, o);
        Status(content::CoreText("mods.action.done", {{"label", store_.Text(mod_, d.labelId)}}));
        return;
    default:
        return;
    }
}

PopupTexts ModsWindow::PopupTextsNow() const {
    return {Core("mods.ok"),           Core("mods.cancel"),     Core("mods.set.all"), Core("mods.set.none"),
            Core("mods.color.custom"), Core("mods.key.clear"),  Core("mods.color.r"), Core("mods.color.g"),
            Core("mods.color.b"),      Core("mods.key.unbound")};
}

void ModsWindow::OpenPanel(int m, int panel) {
    ModPanelSource source(store_, m, panel, gameLanguage_, [this] {
        if (onChanged) onChanged();
        return true;
    });
    source.ask = ask;
    const PanelTexts texts{Core("mods.panel.save"), Core("mods.panel.saved")};
    RunQuickPanel(ui, source, texts);
    if (source.changed) changed = true;
    Rebuild();
}

void ModsWindow::OnClick(int id) {
    if (id >= kTabIds && id < kRowIds) {
        if (id - kTabIds != tab_ || !path_.empty()) SelectTab(id - kTabIds);  // its own tab: back from a sub-page
        return;
    }
    if (id >= kRowIds) {
        OnRowClick((id - kRowIds) / kRowStride, (id - kRowIds) % kRowStride);
        return;
    }
    switch (id) {
    case kGlobalSwitchId:
    case kGlobalLabelId:
        store_.SetModsOn(!store_.ModsOn());
        Changed();
        Rebuild();
        return;
    case kModSwitchId:
    case kModSwitchLabelId:
        store_.SetEnabled(mod_, !store_.Mod(mod_).enabled);
        Changed();
        Rebuild();
        return;
    case kSetLeftId:
        NextSet(-1);
        return;
    case kSetRightId:
    case kSetNameId:
        NextSet(1);
        return;
    case kDefaultsId: {
        if (mod_ < 0 || store_.Mod(mod_).pkg.broken) return;
        if (path_.empty()) {
            store_.RestoreDefaults(mod_);
        } else {
            std::vector<int> options;
            PageOptions(CurrentItems(), options);
            store_.RestoreDefaults(mod_, options);
        }
        Changed();
        Rebuild();
        return;
    }
    default:
        return;
    }
}

int ModsWindow::WindowHandler(Message& msg) {
    int result = 0;
    bool exit = false;
    // the wheel (every pass of the dialog loop, an event or not) and the list keys scroll the rows
    if (takeWheel)
        if (const int notches = takeWheel()) {
            int mouseX = 0, mouseY = 0;
            ui.host->MouseCoords(mouseX, mouseY);
            if (mouseX - x < kMainX) ScrollPanelTo(tabStart_ - notches);
            else ScrollTo(scroll_ - notches);
        }
    if (msg.id == kMsgKeyDown) {
        switch (msg.codeX) {
        case kKeyKp8: ScrollTo(scroll_ - 1); return kConsume;           // Up
        case kKeyKp2: ScrollTo(scroll_ + 1); return kConsume;           // Down
        case kKeyKp9: ScrollTo(scroll_ - pageLines_); return kConsume;   // Page Up
        case kKeyKp3: ScrollTo(scroll_ + pageLines_); return kConsume;   // Page Down
        case kKeyKp7: ScrollTo(0); return kConsume;                     // Home
        case kKeyKp1: ScrollTo(maxScroll_); return kConsume;            // End
        case kKeyKp4:  // Left, Right: the mod before and after
        case kKeyKp6: {
            const int to = tab_ + (msg.codeX == kKeyKp4 ? -1 : 1);
            if (to >= 0 && to < int(order_.size())) SelectTab(to);
            return kConsume;
        }
        default: break;
        }
    }
    if (msg.id == kMsgWidget && msg.codeX == kEvDeselect && !(msg.qualifier & kModRight)) {
        if (msg.codeY == kReturnId) {
            if (path_.empty()) {
                exit = true;
            } else {
                LeavePage();
            }
        } else {
            OnClick(msg.codeY);
        }
    } else {
        result = WindowEx::WindowHandler(msg);
    }
    // a slider let go: the scroll position or an option's value
    if (pendingSliderRow_ != kNoSlider) {
        const int row = pendingSliderRow_, state = pendingSliderState_;
        pendingSliderRow_ = kNoSlider;
        if (row >= 0 && row < int(rows_.size()) && rows_[size_t(row)].option >= 0) {
            const int o = rows_[size_t(row)].option;
            const mod::OptionDecl& d = store_.Mod(mod_).pkg.decl.options[size_t(o)];
            OptValue v = store_.Value(mod_, o);
            v.i = d.min + state * d.step;
            if (v != store_.Value(mod_, o) && store_.Enabled(mod_, o) && store_.Editable(mod_, o)) ChangeOption(o, v);
        }
    }
    if (exit) {
        msg.id = kMsgWidget;
        msg.codeY = kEvEndDialog;
        msg.codeX = kEvEndDialog;
        return kForward;
    }
    return result;
}

bool RunModsWindow(Ui& ui, mod::ModStore& store, const std::string& gameLanguage, int tab,
                   const std::string& page) {
    ModsWindow w(ui, store, gameLanguage);
    if (tab) w.SelectTab(tab);
    if (!page.empty()) w.OpenPage(page);
    w.DoModal(false);
    return w.changed;
}

}  // namespace h3::ui::mods
