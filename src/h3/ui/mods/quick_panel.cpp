#include "h3/ui/mods/quick_panel.h"

#include <algorithm>
#include <memory>

#include "h3/content/text.h"
#include "h3/ui/mods/mods_widgets.h"
#include "h3/ui/widgets.h"

namespace h3::ui::mods {

namespace {

// 9 x 7 cells of the dialog frame, centred.
constexpr int kWinW = 576, kWinH = 448;
constexpr int kMargin = 24;
constexpr int kTitleY = 18, kTitleH = 26;
constexpr int kGridTop = 56;
constexpr int kRowH = 28;
constexpr int kRows = 10;  // visible rows of the grid
constexpr int kColumns = 2;
constexpr int kColumnGap = 8;
constexpr int kScrollW = 16;
constexpr int kCheckW = 32, kCheckH = 24;  // sysopchk.def
constexpr int kLabelGap = 4;
constexpr int kStatusH = 20;
constexpr int kOkW = 64, kOkH = 30;       // iOKAY.def
constexpr int kSaveW = 128, kSaveH = 30;
constexpr int kBottomMargin = 22;
constexpr int kButtonGap = 16;
constexpr int kHalf = 2;
constexpr int kGold = 7;
constexpr uint32_t kJustifyLeft = 4, kJustifyCenter = 5, kTextStyle = 8;
constexpr int kButtonStyle = 2;
constexpr int kScanEnter = 0x1c, kScanEscape = 0x01;
constexpr int kFrameIds = 200;
constexpr int kTitleId = 100, kStatusId = 101, kOkId = 102, kSaveId = 103, kScrollId = 104;
constexpr int kItemIds = 1000, kItemStride = 4;  // per item: the check, the label
enum ItemPart : int { kPartCheck = 0, kPartLabel };

std::string FirstSentence(const std::string& s) {
    const size_t dot = s.find(". ");
    return dot == std::string::npos ? s : s.substr(0, dot + 1);
}

class QuickPanel : public WindowEx {
public:
    QuickPanel(Ui& u, PanelSource& source, const PanelTexts& texts)
        : WindowEx(u, (kScreenWidth - kWinW) / kHalf, (kScreenHeight - kWinH) / kHalf, kWinW, kWinH,
                   kWinSaveBackground | kWinShadowed),
          source_(source), texts_(texts) {
        AddDialogFrame(*this, kFrameIds);
        const std::string title = source_.Title();
        Put(std::make_unique<TextWidget>(u, kMargin, kTitleY, kWinW - kMargin - kMargin, kTitleH, title.c_str(),
                                         "bigfont.fnt", kGold, kTitleId, kJustifyCenter, 0, kTextStyle));
        const int by = kWinH - kBottomMargin - kOkH;
        status_ = Put(std::make_unique<StatusBar>(u, kMargin, by - kButtonGap / kHalf - kStatusH,
                                                  kWinW - kMargin - kMargin, kStatusH, kStatusId, "smalfont.fnt"));
        Put(std::make_unique<Button>(u, kWinW / kHalf - kButtonGap / kHalf - kOkW, by, kOkW, kOkH, kOkId, "iOKAY.def",
                                     0, 1, false, kScanEnter, kButtonStyle))
            ->SetHotkey(kScanEscape);
        Put(std::make_unique<LeatherButton>(u, kWinW / kHalf + kButtonGap / kHalf, by + (kOkH - kSaveH) / kHalf, kSaveW, kSaveH, kSaveId,
                texts_.save.c_str()));
        Rebuild();
    }
    ~QuickPanel() override { Clear(false); }
    int WindowHandler(Message& msg) override {
        int result = 0;
        bool exit = false;
        if (msg.id == kMsgWidget && msg.codeX == kEvDeselect && !(msg.qualifier & kModRight)) {
            const int id = msg.codeY;
            if (id == kOkId) {
                exit = true;
            } else if (id == kSaveId) {
                std::string why;
                status_->SetText((source_.Save(&why) ? texts_.saved : why).c_str());
                Redraw();
            } else if (id >= kItemIds) {
                Click((id - kItemIds) / kItemStride);
            }
        } else {
            result = WindowEx::WindowHandler(msg);
        }
        if (scrollTo_ >= 0) {
            first_ = scrollTo_;
            scrollTo_ = -1;
            Rebuild();
        }
        if (exit) {
            msg.id = kMsgWidget;
            msg.codeY = kEvEndDialog;
            msg.codeX = kEvEndDialog;
            return kForward;
        }
        return result;
    }

protected:
    TextWidget* GetRolloverWidget() override { return status_; }

private:
    template <class T>
    T* Put(std::unique_ptr<T> w) {
        T* p = Own(std::move(w));
        AddWidget(p, -1);
        return p;
    }
    template <class T>
    T* Add(std::unique_ptr<T> w) {
        T* p = w.get();
        content_.push_back(std::move(w));
        widgets.push_back(p);
        AddWidget(p, -1);
        return p;
    }
    void Clear(bool unlink = true) {
        for (const std::unique_ptr<Widget>& w : content_) {
            if (unlink) RemoveWidget(w.get());  // a closed window has unlinked every widget already
            widgets.erase(std::remove(widgets.begin(), widgets.end(), w.get()), widgets.end());
            if (ui.lastHoverWidget == w.get()) ui.lastHoverWidget = nullptr;
        }
        content_.clear();
        rolloverId = -1;
    }
    // Not before Open: its saved background must be the screen under the window, not the window itself.
    void Redraw() {
        if (status & 1) DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    }

    void Rebuild() {
        Clear();
        items_ = source_.Items();
        const int total = int(items_.size());
        const int rowsNeeded = (total + kColumns - 1) / kColumns;
        const bool scroll = rowsNeeded > kRows;
        const int gridW = kWinW - kMargin - kMargin - (scroll ? kScrollW + kColumnGap : 0);
        const int columnW = (gridW - kColumnGap) / kColumns;
        first_ = std::clamp(first_, 0, std::max(0, rowsNeeded - kRows));
        for (int row = first_; row < std::min(rowsNeeded, first_ + kRows); ++row)
            for (int col = 0; col < kColumns; ++col) {
                const int i = row * kColumns + col;
                if (i >= total) break;
                const PanelItem& it = items_[size_t(i)];
                const int x0 = kMargin + col * (columnW + kColumnGap);
                const int y0 = kGridTop + (row - first_) * kRowH;
                const int id = kItemIds + i * kItemStride;
                const std::string statusLine = FirstSentence(it.hint);  // a click on a disabled one tells the reason
                const std::string rclick = it.label + "\n\n" + it.hint + (it.enabled ? "" : "\n\n" + it.reason);
                int labelX = x0;
                if (it.kind == PanelItem::Kind::kToggle) {
                    auto* check = Add(std::make_unique<CheckBox>(ui, x0, y0 + (kRowH - kCheckH) / kHalf, id + kPartCheck, it.on));
                    check->SetHelpText(statusLine.c_str(), rclick.c_str(), true);
                    if (!it.enabled) check->status = int16_t(check->status | kStDimmed), Add(HintOver(*check));
                    labelX += kCheckW + kLabelGap;
                }
                const std::string text = it.kind == PanelItem::Kind::kToggle ? it.label
                                                                             : it.label + ": {" + it.value + "}";
                // a long one in the small font, whose two lines the row holds
                const std::string shown = it.kind == PanelItem::Kind::kToggle ? it.label : it.label + ": " + it.value;
                res::Font* medium = ui.GetFont("medfont.fnt");
                const bool fits = medium->StringWidth(shown.c_str()) <= x0 + columnW - labelX;
                ui.Dispose(medium);
                Add(std::make_unique<Label>(ui, labelX, y0, x0 + columnW - labelX, kRowH, text.c_str(),
                                                 fits ? "medfont.fnt" : "smalfont.fnt", it.enabled ? kColorPrimary : Label::kGrey, id + kPartLabel,
                                                 kJustifyLeft, 0, kTextStyle))
                    ->SetHelpText(statusLine.c_str(), rclick.c_str(), true);
            }
        if (scroll) {
            auto* s = Add(std::make_unique<ReportingSlider>(ui, kWinW - kMargin - kScrollW, kGridTop, kScrollW,
                                                            kRows * kRowH, kScrollId, rowsNeeded - kRows + 1,
                                                            [this](int state) { scrollTo_ = state; }, kRows));
            s->Place(first_);
        }
        Redraw();
    }

    void Click(int i) {
        if (i < 0 || i >= int(items_.size())) return;
        const PanelItem& it = items_[size_t(i)];
        if (!it.enabled) {
            status_->SetText(it.reason.c_str());
            Redraw();
            return;
        }
        std::string why;
        if (!source_.Activate(i, &why)) {
            status_->SetText(why.c_str());
            Redraw();
            return;
        }
        Rebuild();
    }

    PanelSource& source_;
    const PanelTexts& texts_;
    std::vector<PanelItem> items_;
    std::vector<std::unique_ptr<Widget>> content_;
    StatusBar* status_ = nullptr;
    int first_ = 0;      // the first visible row
    int scrollTo_ = -1;  // a scroll bar move, applied after the drag
};

}  // namespace

void RunQuickPanel(Ui& ui, PanelSource& source, const PanelTexts& texts) {
    QuickPanel p(ui, source, texts);
    p.DoModal(false);
    if (ui.input) ui.input->Flush();  // the closing key's release stays with the panel
}

// ---- a mod's panel ----

std::string ModPanelSource::G(const std::string& utf8) const { return content::ToGameCodepage(utf8, gameLanguage_); }

std::string ModPanelSource::Title() const {
    return G(store_.Text(mod_, "panel." + store_.Mod(mod_).pkg.decl.panels[size_t(panel_)].id));
}

std::string ModPanelSource::ValueName(int option) const {
    const mod::OptionDecl& d = store_.Mod(mod_).pkg.decl.options[size_t(option)];
    const mod::OptValue& v = store_.Value(mod_, option);
    if (d.type == mod::OptType::kEnum && v.i >= 0 && v.i < int(d.values.size())) {
        const std::string id = "option." + d.key + ".value." + d.values[size_t(v.i)];
        return G(store_.HasText(mod_, id) ? store_.Text(mod_, id) : d.values[size_t(v.i)]);
    }
    if (d.type == mod::OptType::kFile) {
        const int k = d.IndexOf(v.text);
        if (k >= 0 && size_t(k) < d.fileNameIds.size() && store_.HasText(mod_, d.fileNameIds[size_t(k)]))
            return G(store_.Text(mod_, d.fileNameIds[size_t(k)]));
    }
    if (d.type == mod::OptType::kInt) {
        if (d.unit == mod::Unit::kPercent) return std::to_string(v.i) + "%";
        if (d.unit == mod::Unit::kSigned && v.i > 0) return "+" + std::to_string(v.i);
    }
    return G(mod::ValueToIni(d, v));
}

std::vector<PanelItem> ModPanelSource::Items() const {
    std::vector<PanelItem> out;
    const mod::ModStore::ModState& s = store_.Mod(mod_);
    for (const int o : s.pkg.decl.panels[size_t(panel_)].options) {
        const mod::OptionDecl& d = s.pkg.decl.options[size_t(o)];
        PanelItem it;
        it.kind = d.type == mod::OptType::kBool                                    ? PanelItem::Kind::kToggle
                  : d.type == mod::OptType::kEnum || d.type == mod::OptType::kFile ? PanelItem::Kind::kChoice
                                                                                   : PanelItem::Kind::kValue;
        it.label = G(store_.Text(mod_, d.labelId));
        it.hint = G(store_.HasText(mod_, d.hintId) ? store_.Text(mod_, d.hintId) : store_.Text(mod_, d.labelId));
        it.on = store_.Value(mod_, o).i != 0;
        if (it.kind != PanelItem::Kind::kToggle) it.value = ValueName(o);
        // dimmed: locked by the map, fixed during the game, or its condition is false
        const std::string lock = store_.lockedBy ? store_.lockedBy(mod_, o) : "";
        if (!lock.empty()) {
            it.enabled = false;
            it.reason = G(lock);
        } else if (!store_.Editable(mod_, o)) {
            it.enabled = false;
            it.reason = content::CoreGameText("mods.fixedInGame");
        } else if (!store_.Enabled(mod_, o)) {
            it.enabled = false;
            const std::string own = "option." + d.key + ".disabled";
            it.reason = store_.HasText(mod_, own) ? G(store_.Text(mod_, own))
                                                  : content::CoreGameText("mods.panel.needs");
        } else if (it.kind == PanelItem::Kind::kValue) {
            it.reason = content::CoreGameText("mods.panel.valueOnly");
        }
        out.push_back(std::move(it));
    }
    return out;
}

bool ModPanelSource::Activate(int item, std::string* why) {
    const std::vector<int>& options = store_.Mod(mod_).pkg.decl.panels[size_t(panel_)].options;
    if (item < 0 || item >= int(options.size())) return false;
    const int o = options[size_t(item)];
    const mod::OptionDecl& d = store_.Mod(mod_).pkg.decl.options[size_t(o)];
    mod::OptValue v = store_.Value(mod_, o);
    switch (d.type) {
    case mod::OptType::kBool:
        v.i = v.i ? 0 : 1;
        break;
    case mod::OptType::kEnum:
        v.i = (v.i + 1) % int(d.values.size());
        break;
    case mod::OptType::kFile: {
        const int k = std::max(0, d.IndexOf(v.text));
        v.text = d.values[size_t((k + 1) % int(d.values.size()))];
        break;
    }
    default:
        if (why) *why = content::CoreGameText("mods.panel.valueOnly");
        return false;
    }
    if (store_.ReplacesOwn(mod_, o, v)) {
        if (ask && !ask(content::CoreGameText("mods.preset.replace"))) return true;
        store_.DropOwn(mod_);
    }
    std::string problem;
    if (!store_.Set(mod_, o, v, mod::ChangeReason::kUser, &problem)) {
        if (why) *why = G(problem);
        return false;
    }
    changed = true;
    return true;
}

bool ModPanelSource::Save(std::string* why) {
    if (save_ && save_()) return true;
    if (why) *why = content::CoreGameText("mods.panel.notSaved");
    return false;
}

}  // namespace h3::ui::mods
