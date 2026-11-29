#include "h3/ui/mods/mods_window.h"

#include <algorithm>
#include <cstdio>

#include "h3/content/text.h"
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

// The window: 11 x 9 cells of the dialog frame, centred.
constexpr int kWinW = 704, kWinH = 576;
constexpr int kWinX = (kScreenWidth - kWinW) / 2, kWinY = (kScreenHeight - kWinH) / 2;
constexpr int kMargin = 24;
constexpr int kTitleY = 18, kTitleH = 26;
constexpr int kTabY = 50, kTabH = 20, kTabW = 128, kTabGap = 4;
constexpr int kArrowW = 11, kArrowH = 24;  // adoplfa.def / adoprta.def
constexpr int kCrumbY = 76, kCrumbH = 22;
constexpr int kRowsTop = 102, kRowsBottom = 470;
constexpr int kRowH = 28;
constexpr int kScrollW = 16;
constexpr int kConstraintY = 472, kConstraintH = 18;
constexpr int kButtonsY = 496, kButtonW = 128, kButtonH = 20;  // gspbut2.def
constexpr int kStatusY = 526, kStatusH = 20;
constexpr int kLabelX = 34, kIndent = 18, kMarkX = 24, kMarkSize = 5;
constexpr int kAdvW = 28;
constexpr int kControlGap = 8;
constexpr int kCheckW = 32, kCheckH = 24;  // sysopchk.def
constexpr int kDropdownTextW = 168;
constexpr int kSliderW = 150, kSliderH = 16, kSliderValueW = 64;
constexpr int kFieldTextW = 140;
constexpr int kSwatchBoxW = 150, kBoxH = 22, kSwatchW = 28;
constexpr int kKeyCapW = 150;
constexpr int kSummaryW = 196;
constexpr int kPageCountW = 150;
constexpr int kRadioGap = 6;
constexpr int kLinePad = 6;
constexpr int kShiftSteps = 10;
constexpr int kFieldTextInset = 4;
// Widget ids.
constexpr int kFrameIds = 200;
constexpr int kTitleId = 100, kTabLeftId = 101, kTabRightId = 102, kCrumbId = 103, kInfoId = 104, kDefaultsId = 105,
              kReturnId = 106, kStatusId = 107, kScrollId = 108, kConstraintId = 109;
constexpr int kGlobalSwitchId = 110, kGlobalLabelId = 111;
constexpr int kGlobalY = 18, kGlobalLabelW = 150;
constexpr int kSwitchLabelW = 220;
constexpr int kTabIds = 1000;
constexpr int kRowIds = 2000, kRowStride = 16;
enum RowPart : int { kPartLabel = 0, kPartMain, kPartLeft, kPartRight, kPartValue, kPartMark, kPartAdv, kPartRadio };
// Text colours (font::TColor) and justification (DrawBoundedString: centre 1, vertical centre 4).
constexpr int kWhite = kColorPrimary, kGold = 7;
constexpr uint32_t kJustifyLeft = 4, kJustifyCenter = 5, kJustifyRight = 6, kTextStyle = 8;
constexpr int kButtonStyle = 2;
constexpr int kScanEscape = 0x01;
constexpr uint32_t kGoldRgb = 0xE7C66B, kRedRgb = 0xE03028, kBoxRgb = 0x18100A, kGreyRgb = 0x808080;
constexpr int kConflictFrame = 2;
constexpr int kHalf = 2;
constexpr int kDecimalBase = 10;
constexpr int kScrollRow = -2, kNoSlider = -1;  // pendingSliderRow_: the page's scroll bar, none
constexpr const char* kLabelFont = "medfont.fnt";
constexpr const char* kSmallFont = "smalfont.fnt";
constexpr const char* kEllipsis = "...";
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

ModsWindow::ModsWindow(Ui& u, mod::ModStore& store, LabelFit fit, std::string gameLanguage)
    : WindowEx(u, kWinX, kWinY, kWinW, kWinH, kWinSaveBackground), store_(store), fit_(fit),
      gameLanguage_(std::move(gameLanguage)) {
    order_ = store_.Order();
    labelFont_ = ui.GetFont(kLabelFont);
    smallFont_ = ui.GetFont(kSmallFont);
    grey_ = GreyTextColor(ui);
    AddDialogFrame(*this, kFrameIds);
    auto put = [&](auto w) {
        auto* p = Own(std::move(w));
        AddWidget(p, -1);
        return p;
    };
    put(std::make_unique<TextWidget>(u, kMargin, kTitleY, kWinW - kMargin - kMargin, kTitleH,
                                     Core("mods.title").c_str(), "bigfont.fnt", kGold, kTitleId, kJustifyCenter, 0,
                                     kTextStyle));
    const std::string defaults = Core("mods.defaults"), back = Core("mods.return");
    put(std::make_unique<TextButton>(u, kMargin, kButtonsY, kButtonW, kButtonH, kDefaultsId, "gspbut2.def",
                                     defaults.c_str(), kSmallFont, 0, 1, false, 0, kButtonStyle, kWhite))
        ->SetHelpText(G(content::CoreText("mods.defaults.hint")).c_str(), nullptr, true);
    put(std::make_unique<TextButton>(u, kWinW - kMargin - kButtonW, kButtonsY, kButtonW, kButtonH, kReturnId,
                                     "gspbut2.def", back.c_str(), kSmallFont, 0, 1, false, kScanEscape, kButtonStyle,
                                     kWhite))
        ->SetHelpText(G(content::CoreText("mods.return.hint")).c_str(), nullptr, true);
    status_ = put(
        std::make_unique<StatusBar>(u, kMargin, kStatusY, kWinW - kMargin - kMargin, kStatusH, kStatusId, kSmallFont));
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
    content_.push_back(std::move(w));
    widgets.push_back(p);
    AddWidget(p, -1);
    return p;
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
    scroll_ = 0;
    Rebuild();
}

bool ModsWindow::OpenPage(const std::string& pageId) {
    if (pageId.empty()) {
        path_.clear();
        Rebuild();
        return true;
    }
    for (const LayoutItem& it : CurrentItems())
        if (it.kind == LayoutItem::Kind::kPage && it.id == pageId) {
            path_.push_back(&it);
            scroll_ = 0;
            Rebuild();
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
    return G(store_.Text(mod_, d.labelId));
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

std::string ModsWindow::ValueText(int option) const {
    const mod::OptionDecl& d = store_.Mod(mod_).pkg.decl.options[size_t(option)];
    const OptValue& v = store_.Value(mod_, option);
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
    if (!store_.Editable(mod_, option)) return content::CoreText("mods.fixedInGame");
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
    return content::CoreText("mods.version", {{"version", d.version}}) + "  " + s;
}

std::string ModsWindow::Breadcrumb() const {
    std::string s = store_.ModName(mod_);
    for (const LayoutItem* p : path_) s += " > " + store_.Text(mod_, "page." + p->id);
    return s;
}

void ModsWindow::Status(const std::string& utf8) {
    status_->SetText(G(utf8).c_str());
    DrawWindow(false, kStatusId, kStatusId);
    ui.wm->UpdateScreen(x + status_->x, y + status_->y, status_->width, status_->height);
}

// ---- the rows ----

int ModsWindow::ChangedInside(const std::vector<LayoutItem>& items) const {
    int n = 0;
    for (const LayoutItem& it : items) {
        if (it.kind == LayoutItem::Kind::kOption) {
            const int o = store_.Mod(mod_).pkg.decl.IndexOf(it.id);
            if (o >= 0 && store_.DiffersFromDefault(mod_, o)) ++n;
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

void ModsWindow::AddRows(const std::vector<LayoutItem>& items) {
    const mod::ModDecl& d = store_.Mod(mod_).pkg.decl;
    for (const LayoutItem& it : items) {
        switch (it.kind) {
        case LayoutItem::Kind::kGroup:
            if (path_.empty() && &it == advancedGroup_) {
                // the mod's own advanced group holds the "Show advanced options" box (no second heading)
                rows_.push_back({Row::Kind::kGroup, -1, -1, nullptr, store_.Text(mod_, "group." + it.id)});
                rows_.push_back({Row::Kind::kAdvanced});
                AddRows(it.items);
                break;
            }
            if (!AnyVisibleInside(it.items)) break;
            rows_.push_back({Row::Kind::kGroup, -1, -1, nullptr, store_.Text(mod_, "group." + it.id)});
            AddRows(it.items);
            break;
        case LayoutItem::Kind::kPage:
            if (!AnyVisibleInside(it.items)) break;
            rows_.push_back({Row::Kind::kPage, -1, -1, &it});
            break;
        case LayoutItem::Kind::kOption: {
            const int o = d.IndexOf(it.id);
            if (o < 0 || !store_.Visible(mod_, o)) break;
            rows_.push_back({Row::Kind::kOption, o});
            const mod::OptionDecl& od = d.options[size_t(o)];
            if (od.type == OptType::kSet && od.control == Control::kChecklist)
                for (size_t k = 0; k < od.values.size(); ++k) rows_.push_back({Row::Kind::kChecklistItem, o, int(k)});
            break;
        }
        }
    }
}

void ModsWindow::BuildTabs() {
    const int n = int(order_.size());
    const int stripLeft = kMargin + kArrowW + kTabGap;
    const int stripW = kWinW - stripLeft - stripLeft;
    const int visible = std::max(1, (stripW + kTabGap) / (kTabW + kTabGap));
    tabStart_ = std::clamp(tabStart_, 0, std::max(0, n - visible));
    if (tab_ < tabStart_) tabStart_ = tab_;
    if (tab_ >= tabStart_ + visible) tabStart_ = tab_ - visible + 1;
    const int shown = std::min(visible, n - tabStart_);
    const int left = (kWinW - shown * kTabW - (shown - 1) * kTabGap) / kHalf;
    for (int k = 0; k < shown; ++k) {
        const int m = order_[size_t(tabStart_ + k)];
        std::string name = G(store_.ModName(m));
        if (smallFont_->StringWidth(name.c_str()) > kTabW - kLinePad) {
            while (!name.empty() && smallFont_->StringWidth((name + kEllipsis).c_str()) > kTabW - kLinePad)
                name.pop_back();
            name += kEllipsis;
        }
        const bool broken = store_.Mod(m).pkg.broken;
        auto* b = Add(std::make_unique<TextButton>(
            ui, left + k * (kTabW + kTabGap), kTabY, kTabW, kTabH, kTabIds + tabStart_ + k, "gspbut2.def", name.c_str(),
            kSmallFont, 0, 1, false, 0, kButtonStyle, tabStart_ + k == tab_ ? kGold : (broken ? grey_ : kWhite)));
        const std::string desc = store_.HasText(m, "mod.description") ? store_.Text(m, "mod.description") : "";
        b->SetHelpText(G(store_.ModName(m) + (desc.empty() ? "" : ": " + FirstSentence(desc))).c_str(),
                       G(store_.ModName(m) + "\n\n" + desc).c_str(), true);
    }
    if (n > visible) {
        auto* l = Add(std::make_unique<Button>(ui, kMargin, kTabY + (kTabH - kArrowH) / kHalf, kArrowW, kArrowH,
                                               kTabLeftId, "adoplfa.def", 0, 1, false, 0, kButtonStyle));
        auto* r = Add(std::make_unique<Button>(ui, kWinW - kMargin - kArrowW, kTabY + (kTabH - kArrowH) / kHalf,
                                               kArrowW, kArrowH, kTabRightId, "adoprta.def", 1, 0, false, 0,
                                               kButtonStyle));
        if (tabStart_ == 0) l->status = int16_t(l->status | kStDimmed);
        if (tabStart_ + visible >= n) r->status = int16_t(r->status | kStDimmed);
    }
}

int ModsWindow::LabelWidth(int controlLeft) const { return controlLeft - kControlGap - kLabelX; }

std::string ModsWindow::FitLabel(const std::string& text, int maxWidth, int* lines) const {
    *lines = 1;
    if (labelFont_->StringWidth(text.c_str()) <= maxWidth) return text;
    if (fit_ == LabelFit::kWrap) {
        *lines = std::max(1, int(labelFont_->FillLines(text.c_str(), maxWidth).size()));
        return text;
    }
    std::string cut = text;
    while (!cut.empty() && labelFont_->StringWidth((cut + kEllipsis).c_str()) > maxWidth) cut.pop_back();
    while (!cut.empty() && cut.back() == ' ') cut.pop_back();
    return cut + kEllipsis;
}

void ModsWindow::BuildOptionControl(const Row& row, int index, int rowTop, int& controlLeft) {
    const mod::OptionDecl& d = store_.Mod(mod_).pkg.decl.options[size_t(row.option)];
    const int right = controlLeft;
    const int cy = rowTop + (kRowH - kCheckH) / kHalf;
    const int by = rowTop + (kRowH - kBoxH) / kHalf;
    const OptValue& v = store_.Value(mod_, row.option);
    auto dropdown = [&](const std::string& text) {
        controlLeft = right - kArrowW - kDropdownTextW - kArrowW;
        Add(std::make_unique<Button>(ui, controlLeft, cy, kArrowW, kArrowH, RowId(index, kPartLeft), "adoplfa.def", 0,
                                     1, false, 0, kButtonStyle));
        Add(std::make_unique<TextWidget>(ui, controlLeft + kArrowW, rowTop, kDropdownTextW, kRowH, text.c_str(),
                                         kLabelFont, kWhite, RowId(index, kPartMain), kJustifyCenter, 0, kTextStyle));
        Add(std::make_unique<Button>(ui, right - kArrowW, cy, kArrowW, kArrowH, RowId(index, kPartRight), "adoprta.def",
                                     1, 0, false, 0, kButtonStyle));
    };
    switch (d.control) {
    case Control::kCheck:
        controlLeft = right - kCheckW;
        Add(std::make_unique<IconWidget>(ui, controlLeft, cy, kCheckW, kCheckH, RowId(index, kPartMain), "sysopchk.def",
                                         v.i ? 1 : 0, 0, false, 0, IconWidget::kPlain));
        break;
    case Control::kRadio: {
        int xr = right;
        for (int k = int(d.values.size()) - 1; k >= 0; --k) {
            const std::string name = ValueName(row.option, k);
            const int w = labelFont_->StringWidth(name.c_str()) + kLinePad;
            xr -= w;
            Add(std::make_unique<TextWidget>(ui, xr, rowTop, w, kRowH, name.c_str(), kLabelFont,
                                             v.i == k ? kGold : kWhite, RowId(index, kPartRadio + k), kJustifyLeft, 0,
                                             kTextStyle));
            xr -= kCheckW;
            Add(std::make_unique<IconWidget>(ui, xr, cy, kCheckW, kCheckH,
                                             RowId(index, kPartRadio + k + int(d.values.size())), "sysopchk.def",
                                             v.i == k ? 1 : 0, 0, false, 0, IconWidget::kPlain));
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
        s->SetState((v.i - d.min) / d.step);
        sliderValues_[size_t(index)] = Add(std::make_unique<TextWidget>(
            ui, right - kSliderValueW, rowTop, kSliderValueW, kRowH, ValueText(row.option).c_str(), kLabelFont, kWhite,
            RowId(index, kPartValue), kJustifyRight, 0, kTextStyle));
        break;
    }
    case Control::kField: {
        controlLeft = right - kArrowW - kFieldTextW - kArrowW;
        Add(std::make_unique<Button>(ui, controlLeft, cy, kArrowW, kArrowH, RowId(index, kPartLeft), "adoplfa.def", 0,
                                     1, false, 0, kButtonStyle));
        const std::string text = ValueText(row.option);
        Add(std::make_unique<HotArea>(
            ui, controlLeft + kArrowW + kFieldTextInset, by, kFieldTextW - kFieldTextInset - kFieldTextInset, kBoxH,
            RowId(index, kPartMain), [this, text](Bitmap16& s, int sx, int sy, const HotArea& self) {
                s.FillRect(sx, sy, self.width, self.height, Pack(kBoxRgb));
                FrameBox(s, sx, sy, self.width, self.height, Pack(kGreyRgb), 1);
                res::TextSurface surface{reinterpret_cast<uint8_t*>(s.Map(0, 0)), s.Pitch()};
                // the small font when the value's text does not fit the box
                res::Font* f = labelFont_->StringWidth(text.c_str()) <= self.width ? labelFont_ : smallFont_;
                f->DrawBoundedString(text.c_str(), surface, sx, sy, self.width, self.height, kWhite,
                                     res::kAlignCenter | res::kAlignVCenter, -1);
            }));
        Add(std::make_unique<Button>(ui, right - kArrowW, cy, kArrowW, kArrowH, RowId(index, kPartRight), "adoprta.def",
                                     1, 0, false, 0, kButtonStyle));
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
                s.FillRect(sx, sy, self.width, self.height, Pack(kBoxRgb));
                s.FillRect(sx + kHalf, sy + kHalf, kSwatchW, self.height - kHalf - kHalf, Pack(rgb));
                FrameBox(s, sx, sy, self.width, self.height, Pack(kGreyRgb), 1);
                res::TextSurface surface{reinterpret_cast<uint8_t*>(s.Map(0, 0)), s.Pitch()};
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
                                          s.FillRect(sx, sy, self.width, self.height, Pack(kBoxRgb));
                                          FrameBox(s, sx, sy, self.width, self.height,
                                                   Pack(conflict ? kRedRgb : kGoldRgb), conflict ? kConflictFrame : 1);
                                          res::TextSurface surface{reinterpret_cast<uint8_t*>(s.Map(0, 0)), s.Pitch()};
                                          labelFont_->DrawBoundedString(chord.c_str(), surface, sx, sy, self.width,
                                                                        self.height, kGold,
                                                                        res::kAlignCenter | res::kAlignVCenter, -1);
                                      }));
        if (conflict)
            Add(std::make_unique<HotArea>(
                ui, controlLeft - kControlGap - kMarkSize, rowTop + (kRowH - kMarkSize) / kHalf, kMarkSize, kMarkSize,
                RowId(index, kPartMark), [](Bitmap16& s, int sx, int sy, const HotArea& self) {
                    s.FillRect(sx, sy, self.width, self.height, Pack(kRedRgb));
                }));
        break;
    }
    case Control::kPopup: {
        controlLeft = right - kSummaryW;
        const std::string summary = ValueText(row.option);
        Add(std::make_unique<HotArea>(ui, controlLeft, by, kSummaryW, kBoxH, RowId(index, kPartMain),
                                      [this, summary](Bitmap16& s, int sx, int sy, const HotArea& self) {
                                          s.FillRect(sx, sy, self.width, self.height, Pack(kBoxRgb));
                                          FrameBox(s, sx, sy, self.width, self.height, Pack(kGreyRgb), 1);
                                          res::TextSurface surface{reinterpret_cast<uint8_t*>(s.Map(0, 0)), s.Pitch()};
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
        Add(std::make_unique<TextButton>(ui, controlLeft, rowTop + (kRowH - kButtonH) / kHalf, kButtonW, kButtonH,
                                         RowId(index, kPartMain), "gspbut2.def",
                                         G(store_.Text(mod_, "option." + d.key + ".button")).c_str(), kSmallFont, 0, 1,
                                         false, 0, kButtonStyle, kWhite));
        break;
    }
    case Control::kTable: {
        controlLeft = right - kPageCountW;
        Add(std::make_unique<TextWidget>(ui, controlLeft, rowTop, kPageCountW, kRowH, ValueText(row.option).c_str(),
                                         kSmallFont, grey_, RowId(index, kPartValue), kJustifyRight, 0, kTextStyle));
        break;
    }
    }
}

void ModsWindow::BuildRow(const Row& row, int index, int rowTop) {
    const int rowRight = kWinW - kMargin - kScrollW - kControlGap;
    switch (row.kind) {
    case Row::Kind::kGroup:
        Add(std::make_unique<TextWidget>(ui, kMargin, rowTop, rowRight - kMargin, row.height, G(row.text).c_str(),
                                         kLabelFont, kGold, RowId(index, kPartLabel), kJustifyLeft, 0, kTextStyle));
        return;
    case Row::Kind::kMessage:
        Add(std::make_unique<TextWidget>(ui, kLabelX, rowTop, rowRight - kLabelX, row.height, G(row.text).c_str(),
                                         kSmallFont, row.error ? kGold : kWhite, RowId(index, kPartLabel), kJustifyLeft,
                                         0, kTextStyle));
        return;
    case Row::Kind::kPage: {
        const std::string name = G(store_.Text(mod_, "page." + row.page->id));
        const int changedCount = ChangedInside(row.page->items);
        const std::string count =
            (changedCount ? G(content::CoreText("mods.page.changed", {{"count", changedCount}})) + "  " : "") + ">";
        auto* label = Add(std::make_unique<TextWidget>(ui, kLabelX, rowTop, rowRight - kPageCountW - kLabelX,
                                                       row.height, name.c_str(), kLabelFont, kWhite,
                                                       RowId(index, kPartLabel), kJustifyLeft, 0, kTextStyle));
        const std::string hint = G(
            content::CoreText("mods.page.hint", {{"page", store_.Text(mod_, "page." + row.page->id)}}));
        label->SetHelpText(hint.c_str(), nullptr, true);
        Add(std::make_unique<TextWidget>(ui, rowRight - kPageCountW, rowTop, kPageCountW, row.height, count.c_str(),
                                         kLabelFont, changedCount ? kGold : kWhite, RowId(index, kPartMain),
                                         kJustifyRight, 0, kTextStyle))
            ->SetHelpText(hint.c_str(), nullptr, true);
        return;
    }
    case Row::Kind::kPreset: {
        const mod::ModStore::ModState& s = store_.Mod(mod_);
        const std::string name = s.custom           ? Core("mods.preset.custom")
                                 : s.preset.empty() ? Core("mods.preset.default")
                                                    : G(store_.Text(mod_, "preset." + s.preset));
        int left = rowRight;
        const int cy = rowTop + (row.height - kCheckH) / kHalf;
        left = rowRight - kArrowW - kDropdownTextW - kArrowW;
        Add(std::make_unique<Button>(ui, left, cy, kArrowW, kArrowH, RowId(index, kPartLeft), "adoplfa.def", 0, 1,
                                     false, 0, kButtonStyle));
        Add(std::make_unique<TextWidget>(ui, left + kArrowW, rowTop, kDropdownTextW, row.height, name.c_str(),
                                         kLabelFont, s.custom ? kWhite : kGold, RowId(index, kPartMain), kJustifyCenter,
                                         0, kTextStyle));
        Add(std::make_unique<Button>(ui, rowRight - kArrowW, cy, kArrowW, kArrowH, RowId(index, kPartRight),
                                     "adoprta.def", 1, 0, false, 0, kButtonStyle));
        auto* label = Add(std::make_unique<TextWidget>(ui, kLabelX, rowTop, left - kControlGap - kLabelX, row.height,
                                                       Core("mods.preset").c_str(), kLabelFont, kWhite,
                                                       RowId(index, kPartLabel), kJustifyLeft, 0, kTextStyle));
        label->SetHelpText(Core("mods.preset.hint").c_str(), nullptr, true);
        return;
    }
    case Row::Kind::kAdvanced: {
        const int cy = rowTop + (row.height - kCheckH) / kHalf;
        Add(std::make_unique<IconWidget>(ui, rowRight - kCheckW, cy, kCheckW, kCheckH, RowId(index, kPartMain),
                                         "sysopchk.def", store_.Mod(mod_).showAdvanced ? 1 : 0, 0, false, 0,
                                         IconWidget::kPlain))
            ->SetHelpText(Core("mods.advanced.hint").c_str(), nullptr, true);
        Add(std::make_unique<TextWidget>(ui, kLabelX, rowTop, rowRight - kCheckW - kControlGap - kLabelX, row.height,
                                         Core("mods.advanced.label").c_str(), kLabelFont, kWhite,
                                         RowId(index, kPartLabel), kJustifyLeft, 0, kTextStyle))
            ->SetHelpText(Core("mods.advanced.hint").c_str(), nullptr, true);
        return;
    }
    case Row::Kind::kSwitch: {
        // the mod's on / off switch, with when the change takes effect
        const mod::ModStore::ModState& s = store_.Mod(mod_);
        const int cy = rowTop + (row.height - kCheckH) / kHalf;
        const std::string hint = Core("mods.switch.modHint");
        Add(std::make_unique<IconWidget>(ui, rowRight - kCheckW, cy, kCheckW, kCheckH, RowId(index, kPartMain),
                                         "sysopchk.def", s.enabled ? 1 : 0, 0, false, 0, IconWidget::kPlain))
            ->SetHelpText(hint.c_str(), nullptr, true);
        std::string note;
        if (s.enabled != s.active && store_.ModsOn())
            note = Core(store_.SwitchTimeOf(mod_) == mod::ModStore::SwitchTime::kRestart ? "mods.switch.restart"
                                                                                         : "mods.switch.nextGame");
        Add(std::make_unique<TextWidget>(ui, kLabelX, rowTop, kSwitchLabelW, row.height,
                                         Core("mods.switch.mod").c_str(), kLabelFont, kWhite, RowId(index, kPartLabel),
                                         kJustifyLeft, 0, kTextStyle))
            ->SetHelpText(hint.c_str(), nullptr, true);
        if (!note.empty())
            Add(std::make_unique<TextWidget>(
                ui, kLabelX + kSwitchLabelW, rowTop, rowRight - kCheckW - kControlGap - kLabelX - kSwitchLabelW,
                row.height, note.c_str(), kSmallFont, kGold, RowId(index, kPartValue), kJustifyRight, 0, kTextStyle));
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
        Add(std::make_unique<TextWidget>(ui, kLabelX, rowTop, cap - kControlGap - kLabelX, row.height, title.c_str(),
                                         kLabelFont, kWhite, RowId(index, kPartLabel), kJustifyLeft, 0, kTextStyle))
            ->SetHelpText(statusText.c_str(), nullptr, true);
        const std::string capText = chord.empty() ? Core("mods.key.unbound") : chord;
        Add(std::make_unique<HotArea>(ui, cap, by, kKeyCapW, kBoxH, RowId(index, kPartMain),
                                      [this, capText, conflict](Bitmap16& s, int sx, int sy, const HotArea& self) {
                                          s.FillRect(sx, sy, self.width, self.height, Pack(kBoxRgb));
                                          FrameBox(s, sx, sy, self.width, self.height,
                                                   Pack(conflict ? kRedRgb : kGoldRgb), conflict ? kConflictFrame : 1);
                                          res::TextSurface surface{reinterpret_cast<uint8_t*>(s.Map(0, 0)), s.Pitch()};
                                          labelFont_->DrawBoundedString(capText.c_str(), surface, sx, sy, self.width,
                                                                        self.height, kGold,
                                                                        res::kAlignCenter | res::kAlignVCenter, -1);
                                      }))
            ->SetHelpText(statusText.c_str(), nullptr, true);
        if (conflict)
            Add(std::make_unique<HotArea>(ui, cap - kControlGap - kMarkSize, rowTop + (row.height - kMarkSize) / kHalf,
                                          kMarkSize, kMarkSize, RowId(index, kPartMark),
                                          [](Bitmap16& s, int sx, int sy, const HotArea& self) {
                                              s.FillRect(sx, sy, self.width, self.height, Pack(kRedRgb));
                                          }));
        Add(std::make_unique<TextButton>(ui, open, rowTop + (row.height - kButtonH) / kHalf, kButtonW, kButtonH,
                                         RowId(index, kPartRight), "gspbut2.def", Core("mods.panel.open").c_str(),
                                         kSmallFont, 0, 1, false, 0, kButtonStyle, kWhite))
            ->SetHelpText(statusText.c_str(), nullptr, true);
        return;
    }
    case Row::Kind::kChecklistItem: {
        const OptValue& v = store_.Value(mod_, row.option);
        const bool on = (v.mask >> row.item) & 1;
        const bool enabled = store_.Enabled(mod_, row.option) && store_.Editable(mod_, row.option);
        auto* check = Add(std::make_unique<IconWidget>(ui, rowRight - kCheckW, rowTop + (row.height - kCheckH) / kHalf,
                                                       kCheckW, kCheckH, RowId(index, kPartMain), "sysopchk.def",
                                                       on ? 1 : 0, 0, false, 0, IconWidget::kPlain));
        const std::string name = ValueName(row.option, row.item);
        auto* label = Add(std::make_unique<TextWidget>(
            ui, kLabelX + kIndent, rowTop, rowRight - kCheckW - kLabelX - kIndent, row.height, name.c_str(), kLabelFont,
            enabled ? kWhite : grey_, RowId(index, kPartLabel), kJustifyLeft, 0, kTextStyle));
        const std::string hint = FirstSentence(OptionHint(row.option));
        label->SetHelpText(hint.c_str(), OptionHint(row.option).c_str(), true);
        check->SetHelpText(hint.c_str(), OptionHint(row.option).c_str(), true);
        if (!enabled) check->status = int16_t(check->status | kStDimmed);
        return;
    }
    case Row::Kind::kOption:
        break;
    }
    // an option row: the control at the right, the label in what is left
    const mod::OptionDecl& d = store_.Mod(mod_).pkg.decl.options[size_t(row.option)];
    const bool enabled = store_.Enabled(mod_, row.option) && store_.Editable(mod_, row.option);
    const size_t before = content_.size();
    int controlLeft = rowRight;
    BuildOptionControl(row, index, rowTop + (row.height - kRowH) / kHalf, controlLeft);
    const std::string full = OptionLabel(row.option);
    int labelX = kLabelX;
    if (d.visibility == mod::Visibility::kAdvanced) {
        Add(std::make_unique<TextWidget>(ui, kLabelX, rowTop, kAdvW, row.height, Core("mods.advanced.mark").c_str(),
                                         kSmallFont, grey_, RowId(index, kPartAdv), kJustifyLeft, 0, kTextStyle));
        labelX += kAdvW;
    }
    int lines = 1;
    const std::string label = FitLabel(full, controlLeft - kControlGap - labelX, &lines);
    auto* lw = Add(std::make_unique<TextWidget>(ui, labelX, rowTop, controlLeft - kControlGap - labelX, row.height,
                                                label.c_str(), kLabelFont, enabled ? kWhite : grey_,
                                                RowId(index, kPartLabel), kJustifyLeft, 0, kTextStyle));
    if (store_.DiffersFromDefault(mod_, row.option))
        Add(std::make_unique<HotArea>(ui, kMarkX, rowTop + (row.height - kMarkSize) / kHalf, kMarkSize, kMarkSize,
                                      RowId(index, kPartMark), [](Bitmap16& s, int sx, int sy, const HotArea& self) {
                                          s.FillRect(sx, sy, self.width, self.height, Pack(kGoldRgb));
                                      }));
    // hints: the first sentence in the status bar, everything on a right click
    std::string hint = OptionHint(row.option);
    std::string rclick = (label != full ? full + "\n\n" : std::string()) + hint;
    std::string statusText = FirstSentence(hint);
    if (!enabled) {
        const std::string needs = G(NeedsText(row.option));
        if (!needs.empty()) {
            statusText = needs;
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
    for (size_t i = before; i < content_.size(); ++i) {
        Widget* w = content_[i].get();
        w->SetHelpText(statusText.c_str(), rclick.c_str(), true);
        if (enabled || w == lw || w->id == RowId(index, kPartMark)) continue;
        // a disabled row: texts grey, controls darkened and deaf
        if (auto* t = dynamic_cast<TextWidget*>(w))
            t->color = grey_;
        else
            w->status = int16_t(w->status | kStDimmed);
    }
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
        // the switch, and why nothing else shows: an inactive mod is not loaded
        rows_.push_back({Row::Kind::kSwitch});
        const char* why = !store_.ModsOn()           ? "mods.switch.allOff"
                          : store_.Mod(mod_).enabled ? "mods.switch.waitsOn"
                                                     : "mods.switch.off";
        rows_.push_back({Row::Kind::kMessage, -1, -1, nullptr, content::CoreText(why)});
    } else {
        const mod::ModDecl& d = store_.Mod(mod_).pkg.decl;
        if (path_.empty()) rows_.push_back({Row::Kind::kSwitch});
        if (path_.empty() && !d.presets.empty()) rows_.push_back({Row::Kind::kPreset});
        // the top-level group whose visible options are all advanced (wider_world's "advanced") takes the box
        advancedGroup_ = nullptr;
        if (d.HasAdvanced())
            for (const LayoutItem& it : d.layout) {
                if (it.kind != LayoutItem::Kind::kGroup || it.items.empty()) continue;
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
    }
    // heights: one row, or the wrapped label's lines
    const int rowRight = kWinW - kMargin - kScrollW - kControlGap;
    for (Row& r : rows_) {
        r.height = kRowH;
        int lines = 1;
        if (r.kind == Row::Kind::kMessage) {
            lines = int(smallFont_->FillLines(G(r.text).c_str(), rowRight - kLabelX).size());
            r.height = std::max(kRowH, lines * smallFont_->Height() + kLinePad);
        }
    }
}

void ModsWindow::Rebuild() {
    ClearContent();
    BuildRows();
    BuildTabs();
    // the global switch "Mods on / off" (section 14.3)
    const std::string globalHint = Core("mods.switch.globalHint");
    Add(std::make_unique<IconWidget>(ui, kMargin, kGlobalY, kCheckW, kCheckH, kGlobalSwitchId, "sysopchk.def",
                                     store_.ModsOn() ? 1 : 0, 0, false, 0, IconWidget::kPlain))
        ->SetHelpText(globalHint.c_str(), nullptr, true);
    Add(std::make_unique<TextWidget>(ui, kMargin + kCheckW + kControlGap, kGlobalY, kGlobalLabelW, kCheckH,
                                     Core("mods.switch.global").c_str(), kSmallFont, kWhite, kGlobalLabelId,
                                     kJustifyLeft, 0, kTextStyle))
        ->SetHelpText(globalHint.c_str(), nullptr, true);
    // the breadcrumb and the mod's version / scope
    if (mod_ >= 0) {
        Add(std::make_unique<TextWidget>(ui, kMargin, kCrumbY, kWinW / kHalf, kCrumbH, G(Breadcrumb()).c_str(),
                                         kLabelFont, kGold, kCrumbId, kJustifyLeft, 0, kTextStyle));
        if (!store_.Mod(mod_).pkg.broken)
            Add(std::make_unique<TextWidget>(ui, kWinW / kHalf, kCrumbY, kWinW / kHalf - kMargin, kCrumbH,
                                             G(ScopeSummary()).c_str(), kSmallFont, kWhite, kInfoId, kJustifyRight, 0,
                                             kTextStyle));
    }
    // the rows that fit from the scroll position; a wrapped label makes its row taller
    sliderValues_.assign(rows_.size(), nullptr);
    const int rowRight = kWinW - kMargin - kScrollW - kControlGap;
    int rowTop = kRowsTop;
    int last = scroll_;
    for (int i = scroll_; i < int(rows_.size()); ++i) {
        Row& r = rows_[size_t(i)];
        if (r.kind == Row::Kind::kOption && fit_ == LabelFit::kWrap) {
            // measure the label against the control's left edge (built at a scratch position first)
            const size_t mark = content_.size();
            int controlLeft = rowRight;
            BuildOptionControl(r, i, rowTop, controlLeft);
            while (content_.size() > mark) {
                Widget* w = content_.back().get();
                RemoveWidget(w);
                widgets.erase(std::remove(widgets.begin(), widgets.end(), w), widgets.end());
                content_.pop_back();
            }
            sliderValues_[size_t(i)] = nullptr;
            const mod::OptionDecl& d = store_.Mod(mod_).pkg.decl.options[size_t(r.option)];
            const int labelX = kLabelX + (d.visibility == mod::Visibility::kAdvanced ? kAdvW : 0);
            int lines = 1;
            FitLabel(OptionLabel(r.option), controlLeft - kControlGap - labelX, &lines);
            r.height = std::max(kRowH, lines * labelFont_->Height() + kLinePad);
        }
        if (rowTop + r.height > kRowsBottom) break;
        BuildRow(r, i, rowTop);
        rowTop += r.height;
        last = i + 1;
    }
    // the scroll bar when the rows do not fit
    const int total = int(rows_.size());
    if (scroll_ > 0 || last < total) {
        const int states = std::max(1, total - (last - scroll_) + 1);
        auto* s = Add(std::make_unique<ReportingSlider>(ui, kWinW - kMargin - kScrollW, kRowsTop, kScrollW,
                                                        kRowsBottom - kRowsTop, kScrollId, states, [this](int state) {
                                                            pendingSliderRow_ = kScrollRow;
                                                            pendingSliderState_ = state;
                                                        }));
        s->SetState(scroll_);
    }
    // the constraints the values break, Defaults' and Return's meaning
    if (mod_ >= 0) {
        std::string line;
        for (const mod::Constraint* c : store_.Violated(mod_))
            line += (line.empty() ? "" : "  ") + store_.Text(mod_, "constraint." + c->id);
        if (!line.empty())
            Add(std::make_unique<TextWidget>(ui, kMargin + kButtonW, kConstraintY,
                                             kWinW - kMargin - kMargin - kButtonW - kButtonW,
                                             kConstraintH + kConstraintH, G(line).c_str(), kSmallFont, kGold,
                                             kConstraintId, kJustifyCenter, 0, kTextStyle));
    }
    if (Widget* d = GetWidget(kDefaultsId)) {
        const bool can = mod_ >= 0 && store_.Active(mod_);
        d->status = int16_t(can ? d->status & ~kStDimmed : d->status | kStDimmed);
    }
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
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
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

void ModsWindow::Changed() {
    changed = true;
    if (onChanged) onChanged();
}

void ModsWindow::ChangeOption(int option, const OptValue& v) {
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
    case Row::Kind::kPage:
        path_.push_back(r.page);
        scroll_ = 0;
        Rebuild();
        return;
    case Row::Kind::kPreset: {
        // Default, the presets, (Custom is not chosen: it is what a change makes)
        std::vector<std::string> ids = {""};
        for (const mod::Preset& p : s.pkg.decl.presets) ids.push_back(p.id);
        int at = int(std::find(ids.begin(), ids.end(), s.preset) - ids.begin());
        const int n = int(ids.size());
        if (part == kPartLeft)
            at = s.custom ? at : (at + n - 1) % n;
        else if (part == kPartRight || part == kPartMain)
            at = s.custom ? at : (at + 1) % n;
        else
            return;
        store_.ApplyPreset(mod_, ids[size_t(at)]);
        Changed();
        Rebuild();
        return;
    }
    case Row::Kind::kAdvanced:
        store_.SetShowAdvanced(mod_, !s.showAdvanced);
        Changed();
        Rebuild();
        return;
    case Row::Kind::kSwitch:
        if (part != kPartMain && part != kPartLabel) return;
        store_.SetEnabled(mod_, !s.enabled);
        Changed();
        Rebuild();
        return;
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
        Status(NeedsText(o));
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
    const PanelTexts texts{Core("mods.panel.save"), Core("mods.panel.saved")};
    RunQuickPanel(ui, source, texts);
    if (source.changed) changed = true;
    Rebuild();
}

void ModsWindow::OnClick(int id) {
    if (id >= kTabIds && id < kRowIds) {
        if (id - kTabIds != tab_) SelectTab(id - kTabIds);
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
    case kTabLeftId:
        if (tabStart_ > 0) --tabStart_;
        Rebuild();
        return;
    case kTabRightId:
        ++tabStart_;
        Rebuild();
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
    if (msg.id == kMsgWidget && msg.codeX == kEvDeselect && !(msg.qualifier & kModRight)) {
        if (msg.codeY == kReturnId) {
            if (path_.empty()) {
                exit = true;
            } else {
                path_.pop_back();
                scroll_ = 0;
                Rebuild();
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
        if (row == kScrollRow) {
            if (state != scroll_) {
                scroll_ = state;
                Rebuild();
            }
        } else if (row >= 0 && row < int(rows_.size()) && rows_[size_t(row)].option >= 0) {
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

bool RunModsWindow(Ui& ui, mod::ModStore& store, LabelFit fit, const std::string& gameLanguage, int tab,
                   const std::string& page) {
    ModsWindow w(ui, store, fit, gameLanguage);
    if (tab) w.SelectTab(tab);
    if (!page.empty()) w.OpenPage(page);
    w.DoModal(false);
    return w.changed;
}

}  // namespace h3::ui::mods
