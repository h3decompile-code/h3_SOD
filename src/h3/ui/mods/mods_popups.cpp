#include "h3/ui/mods/mods_popups.h"

#include <algorithm>
#include <cstdio>
#include <memory>

#include "h3/mod/mod_keys.h"
#include "h3/mod/mod_manifest.h"
#include "h3/res/font.h"
#include "h3/ui/mods/mods_widgets.h"
#include "h3/ui/widgets.h"

namespace h3::ui::mods {

namespace {

constexpr int kCell = 64;  // the dialog frame's cell (h3/ui/dialog.h)
constexpr int kMargin = 24;
constexpr int kTitleY = 20, kTitleH = 24;
constexpr int kOkW = 64, kOkH = 30;
constexpr int kButtonGap = 16;
constexpr int kBottomMargin = 22;
constexpr int kStatusH = 18;
constexpr int kTextW = 128, kTextH = 24;
constexpr int kCheckW = 32, kCheckH = 24;  // sysopchk.def
constexpr int kRowH = 26, kRowGap = 4;  // the gap: from the last box to the buttons under it
constexpr int kSwatchW = 24, kSwatchH = 16;
constexpr int kColorRowW = 150, kColorRowH = 22, kColorColumns = 2, kColorGap = 8;
constexpr int kSliderW = 180, kSliderH = 16, kSliderLabelW = 60, kSliderStates = 256;
constexpr int kKeyBoxW = 200, kKeyBoxH = 30;
constexpr int kFrameIds = 200;
constexpr int kTitleId = 100, kStatusId = 101, kOkId = 102, kCancelId = 103, kAllId = 104, kNoneId = 105;
constexpr int kItemIds = 300;  // + index
constexpr int kSliderIds = 400, kPreviewId = 410, kKeyBoxId = 420, kConflictId = 421, kPromptId = 422;
constexpr int kHeading = 7;  // font::HEADING (gold)
constexpr uint32_t kJustifyCenter = 5, kJustifyLeft = 4, kTextStyle = 8;
constexpr int kButtonStyle = 2;
constexpr int kScanEnter = 0x1c, kScanEscape = 0x01;
constexpr uint32_t kGold = 0xE7C66B, kDark = 0x101010;
constexpr int kRedShift = 16, kGreenShift = 8;
constexpr uint32_t kByte = 0xFF;
constexpr int kSelectionFrame = 2;  // the gold frame of the chosen colour
constexpr int kHalf = 2;

int RoundUp(int v) { return (v + kCell - 1) / kCell * kCell; }

class Popup : public WindowEx {
public:
    Popup(Ui& u, int w, int h, const PopupTexts& t, const std::string& title, bool enterIsOk, bool statusLine = true)
        : WindowEx(u, (kScreenWidth - RoundUp(w)) / kHalf, (kScreenHeight - RoundUp(h)) / kHalf, RoundUp(w), RoundUp(h),
                   kWinSaveBackground | kWinShadowed),
          texts(t) {
        AddDialogFrame(*this, kFrameIds);
        Put(std::make_unique<TextWidget>(u, kMargin, kTitleY, width - kMargin - kMargin, kTitleH, title.c_str(),
                                         "medfont.fnt", kHeading, kTitleId, kJustifyCenter, 0, kTextStyle));
        const int by = height - kBottomMargin - kOkH;
        if (statusLine)
            status_ = Put(std::make_unique<StatusBar>(u, kMargin, by - kStatusH - kButtonGap / kHalf,
                                                      width - kMargin - kMargin, kStatusH, kStatusId, "smalfont.fnt"));
        const int center = width / kHalf;
        Put(std::make_unique<Button>(u, center - kOkW - kButtonGap / kHalf, by, kOkW, kOkH, kOkId, "iOKAY.def", 0, 1,
                                     false, enterIsOk ? kScanEnter : 0, kButtonStyle));
        Put(std::make_unique<Button>(u, center + kButtonGap / kHalf, by, kOkW, kOkH, kCancelId, "iCANCEL.def", 0, 1,
                                     false, kScanEscape, kButtonStyle));
    }
    template <class T>
    T* Put(std::unique_ptr<T> w) {
        T* p = Own(std::move(w));
        AddWidget(p, -1);
        return p;
    }
    void SetStatus(const std::string& s) {
        status_->SetText(s.c_str());
        Redraw();
    }
    // Not before Open: its saved background must be the screen under the window, not the window itself.
    void Redraw() {
        if (status & 1) DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    }
    bool Run() {
        DoModal(false);
        // the closing key's release must not reach the window under the popup (Esc would close it too)
        if (ui.input) ui.input->Flush();
        return accepted;
    }
    const PopupTexts& texts;
    bool accepted = false;

protected:
    int OnWidgetDeselect(int id, bool& exitFlag) override {
        if (id == kOkId) {
            if (Accept()) {
                accepted = true;
                exitFlag = true;
            }
        } else if (id == kCancelId) {
            exitFlag = true;
        } else {
            OnClick(id);
        }
        return 0;
    }
    TextWidget* GetRolloverWidget() override { return nullptr; }
    virtual bool Accept() { return true; }
    virtual void OnClick(int id) { (void)id; }
    TextWidget* status_ = nullptr;
};

int Count(uint64_t mask) {
    int n = 0;
    for (; mask; mask &= mask - 1) ++n;
    return n;
}

class SetPopup : public Popup {
public:
    SetPopup(Ui& u, const PopupTexts& t, const std::string& title, const std::vector<std::string>& names,
             uint64_t& mask, int minCount, int maxCount, const std::function<std::string(int)>& problem)
        : Popup(u, kSetWidth,
                kTitleY + kTitleH + kRowH * int(names.size()) + kRowGap + kRowH + kButtonGap + kStatusH + kOkH + kBottomMargin, t,
                title, true),
          mask_(mask), value_(mask), min_(minCount), max_(maxCount), problem_(problem) {
        int rowY = kTitleY + kTitleH + kButtonGap / kHalf;
        for (size_t i = 0; i < names.size(); ++i) {
            checks_.push_back(Put(std::make_unique<CheckBox>(u, kMargin, rowY, kItemIds + int(i), false)));
            Put(std::make_unique<Label>(u, kMargin + kCheckW + kButtonGap / kHalf, rowY,
                                             width - kMargin - kMargin - kCheckW - kButtonGap / kHalf, kCheckH, names[i].c_str(),
                                             "medfont.fnt", kColorPrimary, kItemIds + kItemLabels + int(i),
                                             kJustifyLeft, 0, kTextStyle));
            rowY += kRowH;
        }
        rowY += kRowGap;
        Put(std::make_unique<LeatherButton>(u, kMargin, rowY, kTextW, kTextH, kAllId,
                t.all.c_str()));
        Put(std::make_unique<LeatherButton>(u, width - kMargin - kTextW, rowY, kTextW, kTextH, kNoneId,
                t.none.c_str()));
        Sync();
    }
    static constexpr int kSetWidth = 320;
    static constexpr int kItemLabels = 64;

private:
    void Sync() {
        for (size_t i = 0; i < checks_.size(); ++i) checks_[i]->SetIconFrame((value_ >> i) & 1 ? 1 : 0);
    }
    void OnClick(int id) override {
        const int n = int(checks_.size());
        if (id == kAllId) {
            value_ = n >= int(sizeof(uint64_t) * kBitsPerByte) ? ~uint64_t(0) : (uint64_t(1) << n) - 1;
        } else if (id == kNoneId) {
            value_ = 0;
        } else if (id >= kItemIds && id < kItemIds + n) {
            value_ ^= uint64_t(1) << (id - kItemIds);
        } else if (id >= kItemIds + kItemLabels && id < kItemIds + kItemLabels + n) {
            value_ ^= uint64_t(1) << (id - kItemIds - kItemLabels);
        } else {
            return;
        }
        Sync();
        SetStatus("");
    }
    bool Accept() override {
        const int c = Count(value_);
        if (c < min_ || (max_ && c > max_)) {
            SetStatus(problem_ ? problem_(c) : "");
            return false;
        }
        mask_ = value_;
        return true;
    }
    static constexpr int kBitsPerByte = 8;
    uint64_t& mask_;
    uint64_t value_;
    int min_, max_;
    std::function<std::string(int)> problem_;
    std::vector<CheckBox*> checks_;
};

class ColorPopup : public Popup {
public:
    ColorPopup(Ui& u, const PopupTexts& t, const std::string& title, const std::vector<std::string>& names,
               std::string& colour)
        : Popup(u, kColorWidth, kColorHeight, t, title, true, false), colour_(colour), value_(colour) {
        const auto& colors = mod::GameTextColors();
        const int rows = (int(colors.size()) + kColorColumns - 1) / kColorColumns;
        const int top = kTitleY + kTitleH + kButtonGap / kHalf;
        for (size_t i = 0; i < colors.size(); ++i) {
            const int col = int(i) / rows, row = int(i) % rows;
            const std::string name = i < names.size() ? names[i] : colors[i].first;
            const uint32_t rgb = colors[i].second;
            const std::string id = colors[i].first;
            Put(std::make_unique<HotArea>(
                u, kMargin + col * (kColorRowW + kColorGap), top + row * kColorRowH, kColorRowW, kColorRowH,
                kItemIds + int(i), [this, rgb, name, id](Bitmap16& s, int sx, int sy, const HotArea& self) {
                    s.FillColour(sx + kSelectionFrame, sy + (kColorRowH - kSwatchH) / kHalf, kSwatchW, kSwatchH,
                               Pack(rgb));
                    s.FrameRect(sx + kSelectionFrame, sy + (kColorRowH - kSwatchH) / kHalf, kSwatchW, kSwatchH,
                                Pack(kDark));
                    res::Font* f = self.ui.GetFont("smalfont.fnt");
                    const res::TextSurface surface = s.Text();
                    f->DrawBoundedString(name.c_str(), surface, sx + kSwatchW + kButtonGap / kHalf, sy,
                                         kColorRowW - kSwatchW, kColorRowH, kColorPrimary,
                                         res::kAlignLeft | res::kAlignVCenter, -1);
                    self.ui.Dispose(f);
                    if (value_ == id) FrameBox(s, sx, sy, kColorRowW, kColorRowH, Pack(kGold), kSelectionFrame);
                }));
        }
        int rowY = top + rows * kColorRowH + kButtonGap / kHalf;
        Put(std::make_unique<TextWidget>(u, kMargin, rowY, kColorRowW, kRowH, t.custom.c_str(), "medfont.fnt", kHeading,
                                         -1, kJustifyLeft, 0, kTextStyle));
        Put(std::make_unique<HotArea>(u, width - kMargin - kKeyBoxH * kHalf, rowY, kKeyBoxH * kHalf, kRowH, kPreviewId,
                                      [this](Bitmap16& s, int sx, int sy, const HotArea& self) {
                                          uint32_t rgb = 0;
                                          mod::ColorRgb(value_, rgb);
                                          s.FillColour(sx, sy, self.width, self.height, Pack(rgb));
                                          FrameBox(s, sx, sy, self.width, self.height, Pack(kGold), 1);
                                      }));
        rowY += kRowH;
        const std::string* labels[] = {&t.red, &t.green, &t.blue};
        for (int c = 0; c < kChannels; ++c) {
            Put(std::make_unique<TextWidget>(u, kMargin, rowY, kSliderLabelW, kRowH, labels[c]->c_str(), "smalfont.fnt",
                                             kColorPrimary, -1, kJustifyLeft, 0, kTextStyle));
            sliders_[c] = Put(std::make_unique<ReportingSlider>(
                u, kMargin + kSliderLabelW, rowY + (kRowH - kSliderH) / kHalf, kSliderW, kSliderH, kSliderIds + c,
                kSliderStates, [this, c](int state) { Channel(c, state); }));
            rowY += kRowH;
        }
        SyncSliders();
    }
    static constexpr int kColorWidth = 384, kColorHeight = 384;

private:
    static constexpr int kChannels = 3;
    void SyncSliders() {
        uint32_t rgb = 0;
        mod::ColorRgb(value_, rgb);
        const int shifts[kChannels] = {kRedShift, kGreenShift, 0};
        for (int c = 0; c < kChannels; ++c) {
            placed_[c] = ColourSliderPlace(value_, int((rgb >> shifts[c]) & kByte));
            sliders_[c]->Place(placed_[c]);
        }
    }
    void Channel(int c, int state) {
        const int shifts[kChannels] = {kRedShift, kGreenShift, 0};
        // a click that leaves the slider where it is keeps the colour's name
        if (placed_[c] == state) return;
        placed_[c] = state;
        uint32_t rgb = 0;  // what the three sliders show, whatever named colour it began from
        for (int k = 0; k < kChannels; ++k) rgb |= uint32_t(placed_[k]) << shifts[k];
        char buf[sizeof("#rrggbb")] = {};
        std::snprintf(buf, sizeof buf, "#%02x%02x%02x", (rgb >> kRedShift) & kByte, (rgb >> kGreenShift) & kByte,
                      rgb & kByte);
        value_ = buf;
        dirty_ = true;
    }
    int WindowHandler(Message& msg) override {
        const int r = Popup::WindowHandler(msg);
        if (dirty_) {
            dirty_ = false;
            Redraw();
        }
        return r;
    }
    void OnClick(int id) override {
        const auto& colors = mod::GameTextColors();
        if (id >= kItemIds && id < kItemIds + int(colors.size())) {
            value_ = colors[size_t(id - kItemIds)].first;
            SyncSliders();
            Redraw();
        }
    }
    bool Accept() override {
        colour_ = value_;
        return true;
    }
    std::string& colour_;
    std::string value_;
    bool dirty_ = false;
    ReportingSlider* sliders_[kChannels] = {};
    int placed_[kChannels] = {};  // where each slider stands
};

class KeyPopup : public Popup {
public:
    KeyPopup(Ui& u, const PopupTexts& t, const std::string& prompt, std::string& chord,
             const std::function<std::string(const std::string&)>& conflicts)
        : Popup(u, kKeyWidth, kKeyHeight, t, prompt, false, false), chord_(chord), value_(chord), conflicts_(conflicts) {
        const int rowY = kTitleY + kTitleH + kRowH;
        Put(std::make_unique<HotArea>(u, (width - kKeyBoxW) / kHalf, rowY, kKeyBoxW, kKeyBoxH, kKeyBoxId,
                                      [this](Bitmap16& s, int sx, int sy, const HotArea& self) {
                                          s.FillColour(sx, sy, self.width, self.height, Pack(kDark));
                                          FrameBox(s, sx, sy, self.width, self.height, Pack(kGold), 1);
                                          res::Font* f = self.ui.GetFont("medfont.fnt");
                                          const res::TextSurface surface = s.Text();
                                          const std::string text = value_.empty() ? texts.unbound : value_;
                                          f->DrawBoundedString(text.c_str(), surface, sx, sy, self.width, self.height,
                                                               kHeading, res::kAlignCenter | res::kAlignVCenter, -1);
                                          self.ui.Dispose(f);
                                      }));
        conflict_ = Put(std::make_unique<TextWidget>(u, kMargin, rowY + kKeyBoxH + kButtonGap / kHalf,
                                                     width - kMargin - kMargin, kRowH + kRowH, "", "smalfont.fnt",
                                                     kColorPrimary, kConflictId, kJustifyCenter, 0, kTextStyle));
        Put(std::make_unique<LeatherButton>(u, (width - kTextW) / kHalf, rowY + kKeyBoxH + kRowH + kRowH + kButtonGap, kTextW, kTextH, kAllId,
                t.clear.c_str()));
        Update();
    }
    static constexpr int kKeyWidth = 448, kKeyHeight = 256;

private:
    void Update() {
        conflict_->SetText(value_.empty() ? "" : conflicts_(value_).c_str());
        Redraw();
    }
    int WindowHandler(Message& msg) override {
        if (msg.id == kMsgKeyDown) {
            mod::KeyChord k;
            if (mod::ChordFromKey(msg.codeX, ui.host->CurrentQualifiers(), k)) {
                value_ = mod::ChordText(k);
                Update();
                return kConsume;
            }
        }
        return Popup::WindowHandler(msg);
    }
    void OnClick(int id) override {
        if (id == kAllId) {
            value_.clear();
            Update();
        }
    }
    bool Accept() override {
        chord_ = value_;
        return true;
    }
    std::string& chord_;
    std::string value_;
    std::function<std::string(const std::string&)> conflicts_;
    TextWidget* conflict_ = nullptr;
};

}  // namespace

int ColourSliderPlace(const std::string& colour, int part) {
    constexpr int kFiveBitsStep = 8, kSixBitsStep = 4, kFiveBits = 5, kSixBits = 6;
    if (!colour.empty() && colour[0] == '#') return part;  // the player's own: to the unit
    if (part % kFiveBitsStep == 0) return part | part >> kFiveBits;
    if (part % kSixBitsStep == 0) return part | part >> kSixBits;
    return part;
}

bool ChooseSet(Ui& ui, const PopupTexts& t, const std::string& title, const std::vector<std::string>& names,
               uint64_t& mask, int minCount, int maxCount, const std::function<std::string(int count)>& countProblem) {
    SetPopup p(ui, t, title, names, mask, minCount, maxCount, countProblem);
    return p.Run();
}

bool ChooseColor(Ui& ui, const PopupTexts& t, const std::string& title, const std::vector<std::string>& names,
                 std::string& colour) {
    ColorPopup p(ui, t, title, names, colour);
    return p.Run();
}

bool CaptureKey(Ui& ui, const PopupTexts& t, const std::string& prompt, std::string& chord,
                const std::function<std::string(const std::string& chord)>& conflicts) {
    KeyPopup p(ui, t, prompt, chord, conflicts);
    return p.Run();
}

namespace {

constexpr int kAskW = 512, kAskTextW = kAskW - 2 * kMargin, kAskButtonW = 144, kAskButtonH = 28, kAskWideW = 320, kAskRow = kAskButtonH + 6;
constexpr int kAskButtonPad = 16;  // beside a button's words

// A path has no spaces: it goes on in the next line at one of its own places.
std::string Broken(const res::Font& f, const std::string& text) {
    std::string out;
    int wide = 0;  // of the word so far
    for (const char c : text) {
        const char one[] = {c, 0};
        wide = c == ' ' || c == '\n' ? 0 : wide + f.StringWidth(one);
        if (wide > kAskTextW - kMargin) out += '\n', wide = f.StringWidth(one);
        out += c;
    }
    return out;
}

class AskPopup : public WindowEx {
public:
    AskPopup(Ui& u, const std::string& title, const std::string& text, int textH, const std::vector<std::string>& buttons, bool column)
        : WindowEx(u, (kScreenWidth - kAskW) / kHalf, (kScreenHeight - High(textH, Rows(buttons, column))) / kHalf, kAskW, High(textH, Rows(buttons, column)),
                   kWinSaveBackground | kWinShadowed),
          pressed(int(buttons.size()) - 1) {
        AddDialogFrame(*this, kFrameIds);
        Put(std::make_unique<TextWidget>(u, kMargin, kTitleY, kAskTextW, kTitleH, title.c_str(), "medfont.fnt", kHeading, kTitleId, kJustifyCenter, 0,
                                         kTextStyle));
        Put(std::make_unique<TextWidget>(u, kMargin, kTitleY + kTitleH + kButtonGap / kHalf, kAskTextW, textH, text.c_str(), "medfont.fnt", kColorPrimary,
                                         kPromptId, 0, 0, kTextStyle));
        const int n = int(buttons.size()), all = n * kAskButtonW + (n - 1) * kButtonGap;
        for (int i = 0; i < n; ++i)
            Put(std::make_unique<LeatherButton>(u, column ? (kAskW - kAskWideW) / kHalf : (kAskW - all) / kHalf + i * (kAskButtonW + kButtonGap),
                                                height - kBottomMargin - kAskButtonH - (column ? (n - 1 - i) * kAskRow : 0), column ? kAskWideW : kAskButtonW, kAskButtonH, kItemIds + i, buttons[size_t(i)].c_str(), i == n - 1 ? kScanEscape : i == 0 ? kScanEnter : 0));
    }
    int Run() {
        DoModal(false);
        if (ui.input) ui.input->Flush();
        return pressed;
    }

private:
    static int Rows(const std::vector<std::string>& buttons, bool column) { return column ? int(buttons.size()) : 1; }
    static int High(int textH, int rows) {
        return RoundUp(kTitleY + kTitleH + kButtonGap / kHalf + textH + kButtonGap / kHalf + kAskButtonH + (rows - 1) * kAskRow + kBottomMargin);
    }
    void Put(std::unique_ptr<Widget> w) { AddWidget(Own(std::move(w)), -1); }
    int OnWidgetDeselect(int id, bool& exitFlag) override {
        if (id < kItemIds) return 0;
        pressed = id - kItemIds;
        exitFlag = true;
        return 0;
    }
    TextWidget* GetRolloverWidget() override { return nullptr; }
    int pressed;
};

}  // namespace

int AskWithButtons(Ui& ui, const std::string& title, const std::string& text, const std::vector<std::string>& buttons, int leastLines) {
    res::Font* f = ui.GetFont("medfont.fnt");
    const std::string shown = Broken(*f, text);
    const int high = std::max(leastLines, int(f->FillLines(shown.c_str(), kAskTextW).size())) * f->Height();
    // Beside each other, or under each other where the words of one are too long for that.
    const bool column = std::any_of(buttons.begin(), buttons.end(), [&](const std::string& b) { return f->StringWidth(b.c_str()) > kAskButtonW - kAskButtonPad; });
    ui.Dispose(f);
    return AskPopup(ui, title, shown, high, buttons, column).Run();
}

}  // namespace h3::ui::mods
