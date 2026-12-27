#include "h3/ui/mods/graphics_window.h"

#include <algorithm>
#include <memory>

#include "h3/ui/mods/mods_widgets.h"
#include "h3/ui/widgets.h"

namespace h3::ui::mods {

namespace {

// 9 x 8 cells of the dialog frame, centred.
constexpr int kWinW = 576, kWinH = 512;
constexpr int kMargin = 28;
constexpr int kTitleY = 18, kTitleH = 26;
constexpr int kRowsTop = 54, kRowH = 30;
constexpr int kFieldW = 290, kFieldH = 24;
constexpr int kFieldX = kWinW - kMargin - kFieldW;
constexpr int kSliderH = 16, kSliderValueW = 52, kSliderW = kFieldW - kSliderValueW;
constexpr int kCheckW = 32, kCheckH = 24;  // sysopchk.def
constexpr int kArrowW = 9, kArrowH = 5, kArrowBoxW = 24;
constexpr int kHintH = 64, kHintPad = 6;
constexpr int kButtonW = 136, kButtonH = 28;
constexpr int kButtonsY = kWinH - 50;
constexpr int kHintY = kButtonsY - 10 - kHintH;
constexpr int kListRowH = 19, kListRowMin = 16, kListPad = 4;  // the rows of a long list stand closer
constexpr int kHalf = 2;
constexpr int kFrameIds = 200;
constexpr int kTitleId = 100, kHintId = 101, kDefaultsId = 102, kApplyId = 103, kBackId = 104;
constexpr int kRowIds = 1000, kRowStride = 4, kSliderValueId = 106;
enum RowPart : int { kPartLabel = 0, kPartControl };
constexpr int kGold = 7;
constexpr uint32_t kJustifyLeft = 4, kJustifyCenter = 5, kJustifyRight = 6, kTextStyle = 8;
constexpr int kScanEnter = 0x1c, kScanEscape = 0x01;
constexpr uint32_t kGoldRgb = 0xE7C66B, kGreyRgb = 0x808080, kBoxRgb = 0x18100A, kChosenRgb = 0x5A4218, kShade = 0x100804,
                   kEdgeRgb = 0x5A4A2A;
constexpr const char* kFont = "medfont.fnt";
constexpr const char* kSmallFont = "smalfont.fnt";

// The hint box: several lines on a dark ground.
class HintBox : public TextWidget {
public:
    HintBox(Ui& u, int left, int top, int w, int h, int ownId)
        : TextWidget(u, left, top, w, h, "", kSmallFont, kColorPrimary, ownId, kJustifyCenter, 0, kTextStyle) {}
    void Draw() const override {
        Bitmap16& s = ui.Screen();
        s.FillColour(ScreenX() - kHintPad, ScreenY(), width + kHintPad + kHintPad, height, Pack(kShade));
        s.FrameRect(ScreenX() - kHintPad, ScreenY(), width + kHintPad + kHintPad, height, Pack(kEdgeRgb));
        TextWidget::Draw();
    }
};

// A window whose widgets are added one by one.
class Panel : public WindowEx {
public:
    Panel(Ui& u, int left, int top, int w, int h, uint32_t flags = kWinSaveBackground | kWinShadowed) : WindowEx(u, left, top, w, h, flags) {}
    template <class T>
    T* Put(std::unique_ptr<T> w) {
        T* p = Own(std::move(w));
        AddWidget(p, -1);
        return p;
    }
    TextButton* PutButton(int left, int top, int id, const std::string& text, int hotkey) {
        return Put(std::make_unique<LeatherButton>(ui, left, top, kButtonW, kButtonH, id,
                text.c_str(), hotkey));
    }
    // Not before Open: its saved background must be the screen under the window, not the window itself.
    void Redraw() {
        if (status & 1) DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    }
    void Run() {
        DoModal(false);
        if (ui.input) ui.input->Flush();  // the closing key's release stays with the window
    }
};

// The list of a field's values, its first line on the field's last one (`top`: two would be a double line). It ends over
// `bottom` (the hint box, which tells about the value under the pointer: `pointed`): values that have no room there in one
// column stand in two (the sizes typed by the player make the list longer).
class ValueList : public Panel {
public:
    ValueList(Ui& u, int left, int top, int bottom, const std::vector<std::string>& values, int chosen,
              std::function<void(int)> pointed)
        : Panel(u, left, std::min(top, bottom - Height(values, bottom - top)), kFieldW, Height(values, bottom - top), kWinSaveBackground),
          rowH_(RowHeight(values, bottom - top)), count_(int(values.size())), columns_(Columns(values, bottom - top)),
          chosen_(chosen), pointed_(std::move(pointed)) {
        Put(std::make_unique<HotArea>(u, 0, 0, width, height, kGroundId, [](Bitmap16& s, int sx, int sy, const HotArea& a) {
            s.FillColour(sx, sy, a.width, a.height, Pack(kBoxRgb));
            FrameBox(s, sx, sy, a.width, a.height, Pack(kGoldRgb), 1);
        }));
        const int columnW = (width - kListPad - kListPad) / columns_, inColumn = InColumn();
        for (int i = 0; i < count_; ++i) {
            const int rowX = kListPad + i / inColumn * columnW, rowY = kListPad + i % inColumn * rowH_;
            Put(std::make_unique<HotArea>(u, rowX, rowY, columnW, rowH_, kRowIds + i,
                                          [this, i](Bitmap16& s, int sx, int sy, const HotArea& a) {
                                              if (i == hover_ || (hover_ < 0 && i == chosen_))
                                                  s.FillColour(sx, sy, a.width, a.height, Pack(kChosenRgb));
                                          }));
            Put(std::make_unique<TextWidget>(u, rowX, rowY, columnW, rowH_,
                                             values[size_t(i)].c_str(), kFont, i == chosen ? kGold : kColorPrimary,
                                             kTextIds + i, kJustifyCenter, 0, kTextStyle));
        }
    }
    int picked = -1;

protected:
    int WindowHandler(Message& msg) override {
        const bool key = msg.id == kMsgKeyDown, escape = key && msg.codeX == kScanEscape;
        // a press outside the list closes it
        const bool outside = (msg.id == kMsgLeftDown || msg.id == kMsgRightDown) &&
                             (msg.mouseX < x || msg.mouseX >= x + width || msg.mouseY < y || msg.mouseY >= y + height);
        if (msg.id == kMsgWidget && msg.codeX == kEvDeselect && msg.codeY >= kTextIds)  // a text takes the click over its row
            picked = msg.codeY - (msg.codeY >= kRowIds ? kRowIds : kTextIds);
        if (escape || outside || picked >= 0) {
            msg.id = kMsgWidget;
            msg.codeY = kEvEndDialog;
            msg.codeX = kEvEndDialog;
            return kForward;
        }
        return WindowEx::WindowHandler(msg);
    }
    bool ProcessHover(int mouseX, int mouseY) override {
        const int inX = mouseX - x - kListPad, inY = mouseY - y - kListPad, columnW = (width - kListPad - kListPad) / columns_;
        if (inX < 0 || inX >= columnW * columns_ || inY < 0 || inY >= InColumn() * rowH_) return true;
        const int row = inX / columnW * InColumn() + inY / rowH_;
        if (row == hover_ || row >= count_) return true;
        hover_ = row;
        Redraw();
        pointed_(row);
        return true;
    }

private:
    static constexpr int kGroundId = 99, kTextIds = 500;  // + the row, as kRowIds
    static int Columns(const std::vector<std::string>& values, int room) {
        return int(values.size()) * kListRowMin > room - kListPad - kListPad ? kHalf : 1;
    }
    static int InColumn(int count, int columns) { return std::max(1, (count + columns - 1) / columns); }
    int InColumn() const { return InColumn(count_, columns_); }
    static int RowHeight(const std::vector<std::string>& values, int room) {
        const int fits = (room - kListPad - kListPad) / InColumn(int(values.size()), Columns(values, room));
        return std::max(kListRowMin, std::min(fits, kListRowH));
    }
    static int Height(const std::vector<std::string>& values, int room) {
        return InColumn(int(values.size()), Columns(values, room)) * RowHeight(values, room) + kListPad + kListPad;
    }
    int rowH_, count_, columns_, chosen_, hover_ = -1;
    std::function<void(int)> pointed_;
};

// The game's entry draws the caret of an empty line at its left end, also where the text is centred: the caret would jump to the
// middle with the first letter.
class CentredEntry : public TextEntry {
public:
    using TextEntry::TextEntry;
    void Draw() const override {
        if (!text.empty() || !hasFocus || !(status & kStDrawn)) return TextEntry::Draw();
        const int half = boxWidth / kHalf;
        DrawText("", boxX + parent->x + half, boxY + parent->y, boxWidth - half, boxHeight, color, justify, 0);
    }
};

// A line to type a value into. `take` gets the text of OK; while it refuses, its reason stands over the line.
class EntryWindow : public Panel {
public:
    static constexpr int kW = 384, kH = 192, kTextId = 120, kEditId = 121, kOkId = 122, kCancelId = 123;
    using Take = std::function<bool(const std::string& text, std::string& error)>;
    EntryWindow(Ui& u, const std::string& prompt, const std::string& ok, const std::string& back, Take take)
        : Panel(u, (kScreenWidth - kW) / kHalf, (kScreenHeight - kH) / kHalf, kW, kH), take_(std::move(take)) {
        AddDialogFrame(*this, kFrameIds);
        line_ = Put(std::make_unique<TextWidget>(u, kMargin, kTop, kW - kMargin - kMargin, kEditY - kTop - kGap, prompt.c_str(),
                                                 kFont, kColorPrimary, kTextId, kJustifyCenter, 0, kTextStyle));
        Put(std::make_unique<HotArea>(u, (kW - kEditW) / kHalf, kEditY, kEditW, kFieldH, kFieldId,
                                      [](Bitmap16& s, int sx, int sy, const HotArea& a) {
                                          s.FillColour(sx, sy, a.width, a.height, Pack(kBoxRgb));
                                          FrameBox(s, sx, sy, a.width, a.height, Pack(kGoldRgb), 1);
                                      }));
        edit_ = Put(std::make_unique<CentredEntry>(u, (kW - kEditW) / kHalf + kInset, kEditY + kInset, kEditW - kInset - kInset,
                                                kFieldH - kInset - kInset, kMaxText, "", kFont, kColorPrimary, kJustifyCenter,
                                                nullptr, 0, kEditId, 0, 0, 0, 0));
        PutButton(kW / kHalf - kButtonW - kGap, kH - kButtonsFromEnd, kOkId, ok, kScanEnter);
        PutButton(kW / kHalf + kGap, kH - kButtonsFromEnd, kCancelId, back, kScanEscape);
        edit_->SetAutoDraw(false);
        SetFocus(kEditId);
    }
    bool taken = false;

    int WindowHandler(Message& msg) override {
        const bool click = msg.id == kMsgWidget && msg.codeX == kEvDeselect;
        if (click && msg.codeY == kOkId) {
            std::string error;
            taken = take_(edit_->text, error);
            if (!taken) {
                line_->SetText(error.c_str());
                Redraw();
                return 0;
            }
        }
        if (taken || (click && msg.codeY == kCancelId)) {
            msg.id = kMsgWidget;
            msg.codeY = kEvEndDialog;
            msg.codeX = kEvEndDialog;
            return kForward;
        }
        const int result = WindowEx::WindowHandler(msg);
        if (msg.id == kMsgWidget && msg.codeX == kEvSelect && msg.codeY == kEditId) Redraw();  // the caret
        return result;
    }

private:
    static constexpr int kTop = 22, kEditY = 104, kEditW = 160, kInset = 2, kGap = 12, kButtonsFromEnd = 48, kMaxText = 12,
                         kFieldId = 124;
    Take take_;
    TextWidget* line_ = nullptr;
    TextEntry* edit_ = nullptr;
};

class GraphicsWindow : public Panel {
public:
    GraphicsWindow(Ui& u, GraphicsSource& source, const GraphicsTexts& texts)
        : Panel(u, (kScreenWidth - kWinW) / kHalf, (kScreenHeight - kWinH) / kHalf, kWinW, kWinH), source_(source),
          texts_(texts), message_(texts.said.empty() ? texts.intro : texts.said) {
        AddDialogFrame(*this, kFrameIds);
        Put(std::make_unique<TextWidget>(u, kMargin, kTitleY, kWinW - kMargin - kMargin, kTitleH, texts_.title.c_str(),
                                         "bigfont.fnt", kGold, kTitleId, kJustifyCenter, 0, kTextStyle));
        hint_ = Put(std::make_unique<HintBox>(u, kMargin + kHintPad, kHintY, kWinW - kMargin - kMargin - kHintPad - kHintPad,
                                              kHintH, kHintId));
        Say(message_);  // until the pointer moves
        PutButton(kMargin, kButtonsY, kDefaultsId, texts_.defaults, 0)->SetHelpText(texts_.defaultsHint.c_str(), nullptr, true);
        apply_ = PutButton((kWinW - kButtonW) / kHalf, kButtonsY, kApplyId, texts_.apply, kScanEnter);
        apply_->SetHelpText(texts_.applyHint.c_str(), nullptr, true);
        PutButton(kWinW - kMargin - kButtonW, kButtonsY, kBackId, texts_.back, kScanEscape)
            ->SetHelpText(texts_.backHint.c_str(), nullptr, true);
        Rebuild();
    }
    ~GraphicsWindow() override { Clear(false); }
    bool applied = false;

    int WindowHandler(Message& msg) override {
        const bool held = slider_ && (slider_->status & kStSelected);
        if (!held && (source_.ChangedOutside() || stale_)) Rebuild();
        if (msg.id != kMsgWidget || msg.codeX != kEvDeselect || (msg.qualifier & kModRight))
            return WindowEx::WindowHandler(msg);
        const int id = msg.codeY;
        if (id == kBackId || (id == kApplyId && ApplyChoices())) {
            msg.codeY = kEvEndDialog;
            msg.codeX = kEvEndDialog;
            return kForward;
        }
        if (id == kDefaultsId) {
            source_.Defaults();
            Rebuild();
        } else if (id >= kRowIds) {
            Click((id - kRowIds) / kRowStride);
        }
        return 0;
    }

protected:
    TextWidget* GetRolloverWidget() override { return hint_; }
    // As WindowEx's, but the box keeps the message with the pointer on nothing.
    bool ProcessHover(int mouseX, int mouseY) override {
        const std::string now = HintAt(mouseX, mouseY);
        if (now != shownHint_) ShowHint(now);
        return true;
    }

private:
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
        slider_ = nullptr;
    }
    void ShowHint(const std::string& text) {
        shownHint_ = text;
        hint_->SetText(text.c_str());
        const WindowManager::CanvasScope canvas(ui.wm, OwnCanvas());
        hint_->Draw();  // not by the window's message: under an open list its widgets sleep
        ui.wm->UpdateScreen(x + kMargin, y + hint_->y, kWinW - kMargin - kMargin, kHintH);
    }
    std::string HintAt(int mouseX, int mouseY) const {
        const Widget* hit = FindWidgetPtr(mouseX, mouseY);
        const char* text = hit ? hit->HelpText() : nullptr;
        return text && *text ? text : message_;
    }
    void Say(const std::string& message) {
        message_ = shownHint_ = message.empty() ? texts_.intro : message;
        hint_->SetText(message_.c_str());
    }
    static int RowY(int row) { return kRowsTop + row * kRowH; }

    // `said`: the hint box has a message to read; else it goes on with the hint of what is under the pointer.
    void Rebuild(bool said = false) {
        Clear();
        stale_ = false;
        rows_ = source_.Rows();
        for (int i = 0; i < int(rows_.size()); ++i) {
            const GraphicsRow& row = rows_[size_t(i)];
            const int rowY = RowY(i), id = kRowIds + i * kRowStride;
            const std::string popup = "{" + row.label + "}\n\n" + row.hint;
            const auto help = [&](Widget* w) { w->SetHelpText(row.hint.c_str(), popup.c_str(), true); };
            help(Add(std::make_unique<Label>(ui, kMargin, rowY, kFieldX - kMargin, kRowH, row.label.c_str(), kFont,
                                                  row.enabled ? kColorPrimary : Label::kGrey, id + kPartLabel, kJustifyLeft, 0,
                                                  kTextStyle)));
            if (row.states > 1 && row.enabled) {
                sliderRow_ = i;
                slider_ = Add(std::make_unique<ReportingSlider>(ui, kFieldX, rowY + (kRowH - kSliderH) / kHalf, kSliderW, kSliderH,
                                                                id + kPartControl, row.states,
                                                                [this](int state) { SliderMoved(state); }, 0));
                slider_->Place(row.chosen);
                help(slider_);
                sliderValue_ = Add(std::make_unique<TextWidget>(ui, kFieldX + kSliderW, rowY, kSliderValueW, kRowH, row.shown.c_str(),
                                                                kFont, kColorPrimary, kSliderValueId, kJustifyRight, 0, kTextStyle));
                help(sliderValue_);
                continue;
            }
            if (row.choices.empty() && !row.states) {
                auto* check = Add(std::make_unique<CheckBox>(ui, kFieldX, rowY + (kRowH - kCheckH) / kHalf, id + kPartControl, row.chosen != 0));
                help(check);
                if (!row.enabled) check->status = int16_t(check->status | kStDimmed), help(Add(HintOver(*check)));
                continue;
            }
            const std::string value = row.shown.empty() ? row.choices[size_t(row.chosen)] : row.shown;
            const bool enabled = row.enabled;
            const int fieldY = rowY + (kRowH - kFieldH) / kHalf;
            help(Add(std::make_unique<HotArea>(ui, kFieldX, fieldY, kFieldW, kFieldH, id + kPartControl,
                                               [enabled](Bitmap16& s, int sx, int sy, const HotArea& a) {
                                                   DrawField(s, sx, sy, a, enabled);
                                               })));
            auto* text = Add(std::make_unique<Label>(ui, kFieldX + kArrowBoxW, fieldY, kFieldW - kArrowBoxW - kArrowBoxW,  // in the middle, as in its list
                                                         
                                                          kFieldH, value.c_str(), kFont, enabled ? kColorPrimary : Label::kGrey,
                                                          id + kPartControl + 1, kJustifyCenter, 0, kTextStyle));
            help(text);
        }
        const bool changed = source_.Changed();
        apply_->Enable(changed);
        apply_->status = int16_t(changed ? apply_->status & ~kStDimmed : apply_->status | kStDimmed);
        if ((status & 1) && !said) {
            int mouseX = 0, mouseY = 0;
            ui.host->MouseCoords(mouseX, mouseY);
            shownHint_ = HintAt(mouseX, mouseY);
            hint_->SetText(shownHint_.c_str());
        }
        Redraw();
    }
    // While the knob is held only the value and the hint follow it; the rows that depend on it wait until it is let go.
    void SliderMoved(int state) {
        if (state == rows_[size_t(sliderRow_)].chosen) return;
        source_.Choose(sliderRow_, state);
        rows_ = source_.Rows();
        stale_ = true;
        if (!(status & 1)) return;
        const GraphicsRow& row = rows_[size_t(sliderRow_)];
        sliderValue_->SetText(row.shown.c_str());
        const int left = kFieldX + kSliderW, top = RowY(sliderRow_);
        DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
        ui.wm->UpdateScreen(x + left, y + top, kSliderValueW, kRowH);
        const std::string popup = "{" + row.label + "}\n\n" + row.hint;
        for (Widget* w : {static_cast<Widget*>(slider_), static_cast<Widget*>(sliderValue_)})
            w->SetHelpText(row.hint.c_str(), popup.c_str(), true);
        ShowHint(row.hint);
    }
    static void DrawField(Bitmap16& s, int sx, int sy, const HotArea& a, bool enabled) {
        const uint16_t line = Pack(enabled ? kGoldRgb : kGreyRgb);
        s.FillColour(sx, sy, a.width, a.height, Pack(kBoxRgb));
        FrameBox(s, sx, sy, a.width, a.height, line, 1);
        if (!enabled) return;  // no arrow
        const int ax = sx + a.width - (kArrowBoxW + kArrowW) / kHalf, ay = sy + (a.height - kArrowH) / kHalf;
        for (int i = 0; i < kArrowH; ++i) s.FillColour(ax + i, ay + i, kArrowW - i - i, 1, line);
    }

    void Click(int i) {
        if (i < 0 || i >= int(rows_.size())) return;
        const GraphicsRow row = rows_[size_t(i)];
        if (!row.enabled || row.states) return;
        int choice = row.chosen ? 0 : 1;
        if (!row.choices.empty()) {
            std::vector<std::string> lines = row.choices;
            if (!row.enter.empty()) lines.push_back(row.enter);
            constexpr int kAboveHint = 4;
            ValueList list(ui, x + kFieldX, y + RowY(i) + (kRowH + kFieldH) / kHalf - 1, y + kHintY - kAboveHint, lines, row.chosen,
                           [&](int value) {
                               const bool own = size_t(value) < row.choiceHints.size();
                               ShowHint(own ? row.choiceHints[size_t(value)] : row.hint);
                           });
            list.Run();
            choice = list.picked;
        }
        if (!row.choices.empty() && choice == int(row.choices.size())) {
            EntryWindow entry(ui, row.enterPrompt, texts_.enterOk, texts_.back,
                              [&](const std::string& text, std::string& error) { return source_.Enter(i, text, error); });
            entry.Run();
            if (!entry.taken) return;
            message_ = texts_.intro;
            Rebuild();
            return;
        }
        if (choice < 0 || choice == row.chosen) return;
        source_.Choose(i, choice);
        message_ = texts_.intro;
        Rebuild();
    }
    bool ApplyChoices() {
        if (!source_.Changed()) return false;
        std::string message;
        applied = source_.Apply(message);
        if (applied) return true;
        Say(message);
        Rebuild(true);
        return false;
    }

    GraphicsSource& source_;
    const GraphicsTexts& texts_;
    std::vector<GraphicsRow> rows_;
    std::vector<std::unique_ptr<Widget>> content_;
    HintBox* hint_ = nullptr;
    TextButton* apply_ = nullptr;
    ReportingSlider* slider_ = nullptr;
    TextWidget* sliderValue_ = nullptr;
    int sliderRow_ = 0;
    bool stale_ = false;  // the slider has moved: the other rows are not shown anew yet
    std::string message_, shownHint_;
};

// The question's window: 6 x 3 cells.
class KeepWindow : public Panel {
public:
    static constexpr int kW = 384, kH = 192, kTextId = 110, kKeepId = 111, kRefuseId = 112;
    KeepWindow(Ui& u, int seconds, const std::function<std::string(int)>& text, const std::string& keep, const std::string& back)
        : Panel(u, (kScreenWidth - kW) / kHalf, (kScreenHeight - kH) / kHalf, kW, kH), text_(text), left_(seconds),
          end_(u.Time() + uint32_t(seconds) * kSecond) {
        AddDialogFrame(*this, kFrameIds);
        line_ = Put(std::make_unique<TextWidget>(u, kMargin, kMargin, kW - kMargin - kMargin, kH - kButtonsFromEnd - kMargin,
                                                 text(seconds).c_str(), kFont, kColorPrimary, kTextId, kJustifyCenter, 0,
                                                 kTextStyle));
        PutButton(kW / kHalf - kButtonW - kGap, kH - kButtonsFromEnd, kKeepId, keep, kScanEnter);
        PutButton(kW / kHalf + kGap, kH - kButtonsFromEnd, kRefuseId, back, kScanEscape);
    }
    bool kept = false;

    int WindowHandler(Message& msg) override {
        const bool click = msg.id == kMsgWidget && msg.codeX == kEvDeselect;
        kept = click && msg.codeY == kKeepId;
        const int32_t rest = int32_t(end_ - ui.Time());
        if (kept || (click && msg.codeY == kRefuseId) || rest <= 0) {
            msg.id = kMsgWidget;
            msg.codeY = kEvEndDialog;
            msg.codeX = kEvEndDialog;
            return kForward;
        }
        const int left = int((uint32_t(rest) + kSecond - 1) / kSecond);
        if (left != left_) {
            left_ = left;
            line_->SetText(text_(left).c_str());
            Redraw();
        }
        return WindowEx::WindowHandler(msg);
    }

private:
    static constexpr uint32_t kSecond = 1000;
    static constexpr int kButtonsFromEnd = 48, kGap = 12;
    std::function<std::string(int)> text_;
    TextWidget* line_ = nullptr;
    int left_;
    uint32_t end_;
};

}  // namespace

bool RunGraphicsWindow(Ui& ui, GraphicsSource& source, const GraphicsTexts& texts) {
    GraphicsWindow w(ui, source, texts);
    w.Run();
    return w.applied;
}

bool AskKeepSettings(Ui& ui, int seconds, const std::function<std::string(int left)>& text, const std::string& keep,
                     const std::string& back) {
    KeepWindow w(ui, seconds, text, keep, back);
    w.Run();
    return w.kept;
}

}  // namespace h3::ui::mods
