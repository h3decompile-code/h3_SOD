#include "h3/ui/screens/sodsp_options_window.h"

#include <algorithm>
#include <cstdio>

#include "h3/content/text.h"
#include "h3/ui/hd_box.h"
#include "h3/ui/layout.h"
#include "h3/ui/normal_dialog.h"

namespace h3::ui::screens {

namespace {
using content::CoreGameText;
using mod::SodSpDialog;

constexpr const char *kMediumFont = "medfont.fnt", *kSmallFont = "smalfont.fnt", *kCheck = "sysopchk.def";
constexpr const char *kPlainBack = "diboxbck.pcx", *kStripe = "stripe3d.bmp";
constexpr const char *kOkWide = "iOkay32.def", *kEdgeWide = "box66x32.pcx", *kSavePicture = "iSAVE.def";
constexpr const char *kOkSmall = "iOkay.def", *kCancelSmall = "iCancel.def", *kEdgeSmall = "Box64x30.pcx";
constexpr const char* kVersion = "v1.19.3.15";
constexpr int kTextStyle = 8, kPictureStyle = 0x800, kFrameStyle = 0x400, kButtonStyle = 2;
constexpr int kKeyF12 = 0x58, kKeyEnter = 0x1c, kKeyEscape = 1, kKeyS = 0x1f;
constexpr int kColourTitle = 2, kCentred = 1, kCentredBoth = 5, kLeftMiddle = 4;  // justify
constexpr uint16_t kSaveFrameColour = 0xeeaf;
constexpr int kBoxMessage = 1, kBoxQuestion = 2;

// The two lists of rows.
constexpr int kRowY = 0x50, kRowStep = 0x1e, kLabelHeight = 0x1a, kCheckX = 0x2d;
constexpr int kTitleY = 0x14, kTitleHeight = 0x2a, kTitleLess = 5, kAboutX = 0x14, kAboutY = 0x32, kAboutHeight = 0x14;

// The options window: its width follows the longest label's number of letters.
constexpr int kLabelX = 0x54, kLetterWidth = 3, kLabelLetters = 0x23, kColumnBase = 0x7c, kWidthBase = 0x55, kHeight = 0x1b3;
constexpr int kButtonsY = 0x17f, kScrollX = 0x13, kScrollY = 0x51, kScrollWidth = 0x10, kScrollHeight = 0x126, kScrollPage = 5;
constexpr int kAnchorBug = 31, kShown = 2 * SodSpOptionsWindow::kRows;
constexpr int kScrollPlaces = SodSpOptionsWindow::kOptions / 2 - SodSpOptionsWindow::kRows + 1;

constexpr int kColoursWidth = 0x17c, kColoursHeight = 0x140, kColoursTextWidth = 0x154, kColoursLabelX = 0x55;
constexpr int kColoursButtonsY = 0x10c, kColoursSaveX = 0x10f;

constexpr int kPickerWidth = 300, kPickerHeight = 0xe0, kPickerButtonRise = 0x32, kPickerOkX = 0x19, kPickerCancelLeft = 0x59;
struct Place {
    int x, y, w, h;
};
constexpr Place kPickerTitle{0x19, 0x1e, 0xfa, 0x3c};
constexpr Place kPickerBlack{0x1e, 0x44, 0xf0, 0x44};
constexpr Place kPickerSample{0x20, 0x46, 0xec, 0x40};
constexpr Place kPickerStripe{0x19, 0x38, 0xfa, 2};
constexpr Place kPickerScroll{0x1e, 0x92, 0xf0, 0x10};
constexpr int kPickerPage = 10;

// SoD_SP.ini's [options] and [color] in their order: the label; with ".about" the text of the right button.
constexpr const char* kOptionKeys[SodSpDialog::kOptions][2] = {
    {"sodsp.option.DisablePlague", "sodsp.option.DisablePlague.about"},
    {"sodsp.option.DisableDoubleGrowth", "sodsp.option.DisableDoubleGrowth.about"},
    {"sodsp.option.DisableWeeklyGrowth", "sodsp.option.DisableWeeklyGrowth.about"},
    {"sodsp.option.FixTurretBug", "sodsp.option.FixTurretBug.about"},
    {"sodsp.option.FixCreaturesOverflow", "sodsp.option.FixCreaturesOverflow.about"},
    {"sodsp.option.FixResourcesOverflow", "sodsp.option.FixResourcesOverflow.about"},
    {"sodsp.option.FixPrimaryOverflow", "sodsp.option.FixPrimaryOverflow.about"},
    {"sodsp.option.CombatObstacles", "sodsp.option.CombatObstacles.about"},
    {"sodsp.option.CreaturesSplit", "sodsp.option.CreaturesSplit.about"},
    {"sodsp.option.OriginalRNG", "sodsp.option.OriginalRNG.about"},
    {"sodsp.option.BerserkAI", "sodsp.option.BerserkAI.about"},
    {"sodsp.option.ResourcesFormat", "sodsp.option.ResourcesFormat.about"},
    {"sodsp.option.CombatRMBTextbox", "sodsp.option.CombatRMBTextbox.about"},
    {"sodsp.option.CombatCoordinates", "sodsp.option.CombatCoordinates.about"},
    {"sodsp.option.ShowHitPoints", "sodsp.option.ShowHitPoints.about"},
    {"sodsp.option.ShowMoveSequence", "sodsp.option.ShowMoveSequence.about"},
    {"sodsp.option.TurboAnimation", "sodsp.option.TurboAnimation.about"},
    {"sodsp.option.AICheats", "sodsp.option.AICheats.about"},
    {"sodsp.option.SpellDetails", "sodsp.option.SpellDetails.about"},
    {"sodsp.option.AdventureCoordinates", "sodsp.option.AdventureCoordinates.about"},
    {"sodsp.option.RealKills", "sodsp.option.RealKills.about"},
    {"sodsp.option.QuickSpellPanel", "sodsp.option.QuickSpellPanel.about"},
    {"sodsp.option.BattleQueuePanel", "sodsp.option.BattleQueuePanel.about"},
    {"sodsp.option.BattleQueueText", "sodsp.option.BattleQueueText.about"},
    {"sodsp.option.AdmiralBugFix", "sodsp.option.AdmiralBugFix.about"},
    {"sodsp.option.MovementBugs", "sodsp.option.MovementBugs.about"},
    {"sodsp.option.CloneBug", "sodsp.option.CloneBug.about"},
    {"sodsp.option.Earthquake", "sodsp.option.Earthquake.about"},
    {"sodsp.option.EventBug", "sodsp.option.EventBug.about"},
    {"sodsp.option.AIMinimap", "sodsp.option.AIMinimap.about"},
    {"sodsp.option.Vanish", "sodsp.option.Vanish.about"},
    {"sodsp.option.AnchorBug", "sodsp.option.AnchorBug.about"},
    {"sodsp.option.FastBattleBugs", "sodsp.option.FastBattleBugs.about"},
    {"sodsp.option.NagaBank", "sodsp.option.NagaBank.about"},
    {"sodsp.option.Hireable", "sodsp.option.Hireable.about"},
    {"sodsp.option.QCoverflow", "sodsp.option.QCoverflow.about"},
    {"sodsp.option.AINecromancy", "sodsp.option.AINecromancy.about"},
    {"sodsp.option.HeroFusion", "sodsp.option.HeroFusion.about"},
    {"sodsp.option.AIMagicMirror", "sodsp.option.AIMagicMirror.about"},
    {"sodsp.option.EnchantersFix", "sodsp.option.EnchantersFix.about"},
};
constexpr const char* kColourKeys[SodSpDialog::kColours][2] = {
    {"sodsp.color.AdventureCoord", "sodsp.color.AdventureCoord.about"},
    {"sodsp.color.HitPoints", "sodsp.color.HitPoints.about"},
    {"sodsp.color.KillAll", "sodsp.color.KillAll.about"},
    {"sodsp.color.KillSome", "sodsp.color.KillSome.about"},
    {"sodsp.color.MoveSequence", "sodsp.color.MoveSequence.about"},
    {"sodsp.color.BattleCoord", "sodsp.color.BattleCoord.about"},
};

// printf of a text with "%s" only.
std::string Fill(const std::string& format, std::initializer_list<const std::string*> args) {
    std::string out;
    auto next = args.begin();
    for (size_t i = 0; i < format.size(); ++i) {
        if (format[i] == '%' && i + 1 < format.size() && format[i + 1] == 's' && next != args.end()) {
            out += **next++;
            ++i;
        } else {
            out += format[i];
        }
    }
    return out;
}

int LongestLabel() {
    size_t most = 0;
    for (const auto& k : kOptionKeys) most = std::max(most, CoreGameText(k[0]).size());
    return int(most);
}
int ColumnStep() { return LongestLabel() * kLetterWidth + kColumnBase; }

// The black field behind the colour's sample, a part of the window's background.
class BlackField : public Border {
public:
    BlackField(Ui& u, const Place& p) : Border(u, p.x, p.y, p.w, p.h, 0, kPictureStyle) {}
    void Draw() const override { ui.Screen().FillRect(ScreenX(), ScreenY(), width, height, 0); }
};
}  // namespace

// ---- the common part ----

SodSpDialogWindow::SodSpDialogWindow(ScreenWorld& w, const SodSpOptionsWorld& options, int wide, int high)
    : AdvPopup(w, 0, 0, wide, high, kWinSaveBackground | kWinShadowed), options_(options) {
    fullScreen = true;
    x = (Layout().w - width) >> 1;
    y = (Layout().h - height) >> 1;
    Own(std::make_unique<HdBox>(ui, 0, 0, width, height, 0, world.localPlayer, false));
}

void SodSpDialogWindow::Run() {
    world.host->SetPointer(0, 0);
    DoModal(false);
    world.host->SetPointer(options_.pointerFrame, options_.pointerSet);
}

void SodSpDialogWindow::AddText(int tx, int ty, int w, int h, const std::string& text, const char* font, int color, int id,
                                uint32_t justify, TextWidget** out) {
    TextWidget* t = Own(std::make_unique<TextWidget>(ui, tx, ty, w, h, text.c_str(), font, color, id, justify, 0, kTextStyle));
    if (out) *out = t;
}

Button* SodSpDialogWindow::AddCheck(int cx, int cy, int id, int frame, const std::string& hint) {
    Button* b = Own(std::make_unique<Button>(ui, cx, cy, 0, 0, id, kCheck, frame, 1 - frame, false, 0, kButtonStyle));
    if (b->icon) b->width = int16_t(b->icon->width), b->height = int16_t(b->icon->height);
    b->SetHelpText(nullptr, hint.c_str(), true);
    return b;
}

Button* SodSpDialogWindow::AddFramedButton(int bx, int by, int id, const char* image, const char* edge, int key) {
    BitmapBorder* frame = Own(std::make_unique<BitmapBorder>(ui, bx - 1, by - 1, 0, 0, 0, edge, kPictureStyle));
    if (frame->image) frame->width = int16_t(frame->image->pcx.width), frame->height = int16_t(frame->image->pcx.height);
    Button* b = Own(std::make_unique<Button>(ui, bx, by, 0, 0, id, image, 0, 1, true, key, kButtonStyle));
    if (b->icon) b->width = int16_t(b->icon->width), b->height = int16_t(b->icon->height);
    return b;
}

void SodSpDialogWindow::AddOkAndSave(int okX, int saveX, int by) {
    AddFramedButton(okX, by, kOk, kOkWide, kEdgeWide, kKeyEnter)->SetHelpText(nullptr, CoreGameText("sodsp.options.ok").c_str(), true);
    auto save = std::make_unique<Button>(ui, saveX, by, 0, 0, kSave, kSavePicture, 0, 1, false, kKeyS, kButtonStyle);
    if (save->icon) save->width = int16_t(save->icon->width), save->height = int16_t(save->icon->height);
    Own(std::make_unique<ColoredBorderFrame>(ui, saveX - 1, by - 1, save->width + 2, save->height + 2, 0, kSaveFrameColour,
                                             kFrameStyle));
    Own(std::move(save))->SetHelpText(nullptr, CoreGameText("sodsp.options.save").c_str(), true);
}

void SodSpDialogWindow::AddAll() {
    for (Widget* w : widgets) AddWidget(w, -1);
}

void SodSpDialogWindow::Update(const Widget& w) { ui.wm->UpdateScreen(x + w.x, y + w.y, w.width, w.height); }

void SodSpDialogWindow::Box(const std::string& text, int type) {
    NormalDialogArgs box;
    box.text = text, box.type = type;
    world.host->NormalDialog(box);
}

void SodSpDialogWindow::AskAndSave() {
    Box(CoreGameText("sodsp.options.saveAsk"), kBoxQuestion);
    if (ui.wm->dialogReturn != kReturnAccept) return;
    Box(options_.save && options_.save() ? CoreGameText("sodsp.options.saved") : CoreGameText("sodsp.options.saveFailed"), kBoxMessage);
}

int SodSpDialogWindow::WindowHandler(Message& msg) {
    if (msg.id == kMsgWidget && msg.codeX == kEvDeselect && !Click(msg.codeY)) return 0;
    return AdvPopup::WindowHandler(msg);
}

// ---- F12: the options ----

SodSpOptionsWindow::SodSpOptionsWindow(ScreenWorld& w, const SodSpOptionsWorld& options)
    : SodSpDialogWindow(w, options, 2 * ColumnStep() + kWidthBase, kHeight) {
    const int column = ColumnStep(), labelWidth = (LongestLabel() + kLabelLetters) * kLetterWidth;
    AddText(kCheckX, kTitleY, 2 * column - kTitleLess, kTitleHeight, CoreGameText("sodsp.options.title") + " " + kVersion, kMediumFont,
            kColourTitle, 0, kCentred);
    AddText(kAboutX, kAboutY, 2 * column + kCheckX, kAboutHeight, CoreGameText("sodsp.options.about"), kSmallFont, kColorPrimary, 0,
            kCentred);
    Slider* scroll = Own(std::make_unique<Slider>(
        ui, kScrollX, kScrollY, kScrollWidth, kScrollHeight, kScroll, kScrollPlaces,
        [](int state, Window* parent) { static_cast<SodSpOptionsWindow*>(parent)->ScrollTo(state); }, Slider::kBrown, 0, true));
    scroll->pageSize = kScrollPage;
    AddOkAndSave(kLabelX, column + kLabelX, kButtonsY);
    const SodSpDialog& dialog = *options.dialog;
    for (int i = 0; i < kOptions; ++i) {
        const int left = (i & 1) * column, top = i < kShown ? kRowY + i / 2 * kRowStep : kRowY;
        checks_[size_t(i)] = AddCheck(left + kCheckX, top, kOption0 + i, dialog.Value(i), CoreGameText(kOptionKeys[i][1]));
        AddText(left + kLabelX, top, labelWidth, kLabelHeight, CoreGameText(kOptionKeys[i][0]), kSmallFont, kColorPrimary, kLabel0 + i,
                kLeftMiddle, &labels_[size_t(i)]);
        if (i < kShown) continue;
        checks_[size_t(i)]->status &= ~kStDrawn;
        labels_[size_t(i)]->status &= ~kStDrawn;
    }
    // An option that cannot be changed is greyed; the obstacles' one in a battle too.
    const auto lock = [&](int i, bool hint) {
        const Button& b = *checks_[size_t(i)];
        auto* frame = Own(std::make_unique<ColoredBorderFrame>(ui, b.x, b.y, b.width, b.height, kLock0 + i, 0, kFrameStyle));
        frame->colorize = true;
        if (hint) frame->SetHelpText(nullptr, CoreGameText(kOptionKeys[i][1]).c_str(), true);
        if (i >= kShown) {
            frame->Enable(false);
            frame->status &= ~kStDrawn;
        }
        locks_[size_t(i)] = frame;
    };
    for (int i = 0; i < kOptions; ++i)
        if (dialog.StateOf(i) != SodSpDialog::State::kFree) lock(i, true);
    if (options.inBattle && !locks_[kAnchorBug]) lock(kAnchorBug, true);
    AddAll();
}

void SodSpOptionsWindow::ScrollTo(int row) {
    for (size_t i = 0; i < size_t(kOptions); ++i) {
        checks_[i]->status &= ~kStDrawn;
        labels_[i]->status &= ~kStDrawn;
        if (!locks_[i]) continue;
        locks_[i]->status &= ~kStDrawn;
        locks_[i]->Enable(false);
    }
    for (int k = 0; k < kShown && 2 * row + k < kOptions; ++k) {
        const size_t i = size_t(2 * row + k);
        const auto show = [top = int16_t(kRowY + k / 2 * kRowStep)](Widget& w) {
            w.y = top;
            w.status |= kStDrawn;
        };
        show(*checks_[i]), show(*labels_[i]);
        if (!locks_[i]) continue;
        show(*locks_[i]);
        locks_[i]->Enable(true);
    }
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

bool SodSpOptionsWindow::Click(int id) {
    if (id == kSave) return AskAndSave(), false;
    const int i = id >= kLock0 ? id - kLock0 : id - kOption0;
    if (i < 0 || i >= kOptions) return false;
    SodSpDialog& dialog = *options_.dialog;
    const SodSpDialog::State state = dialog.StateOf(i);
    if (state == SodSpDialog::State::kMissing) {
        const std::string name = CoreGameText(kOptionKeys[i][0]);
        return Box(Fill(CoreGameText("sodsp.options.missing"), {&name}), kBoxMessage), false;
    }
    if (id >= kLock0 || state == SodSpDialog::State::kLocked) return Box(CoreGameText("sodsp.options.locked"), kBoxMessage), false;
    if (i == kAnchorBug && options_.inBattle) return false;
    if (!dialog.Flip(i)) return false;
    Button& b = *checks_[size_t(i)];
    std::swap(b.normalFrame, b.selectedFrame);
    b.Draw();
    Update(b);
    if (options_.changed) options_.changed(i);
    return false;
}

// ---- Ctrl + F12: the colours ----

SodSpColoursWindow::SodSpColoursWindow(ScreenWorld& w, const SodSpOptionsWorld& options)
    : SodSpDialogWindow(w, options, kColoursWidth, kColoursHeight) {
    AddText(kAboutX, kTitleY, kColoursTextWidth, kTitleHeight, CoreGameText("sodsp.colors.title"), kMediumFont, kColourTitle, 0,
            kCentred);
    AddText(kAboutX, kAboutY, kColoursTextWidth, kAboutHeight, CoreGameText("sodsp.colors.about"), kSmallFont, kColorPrimary, 0,
            kCentred);
    for (int i = 0; i < SodSpDialog::kColours; ++i) {
        const int top = kRowY + i * kRowStep;
        AddCheck(kCheckX, top, kOption0 + i, 1, CoreGameText(kColourKeys[i][1]));
        AddText(kColoursLabelX, top, kColoursTextWidth, kLabelHeight, CoreGameText(kColourKeys[i][0]), kSmallFont, kColorPrimary, 0,
                kLeftMiddle);
    }
    AddOkAndSave(kCheckX, kColoursSaveX, kColoursButtonsY);
    AddAll();
}

bool SodSpColoursWindow::Click(int id) {
    if (id == kSave) return AskAndSave(), false;
    const int i = id - kOption0;
    if (i < 0 || i >= SodSpDialog::kColours) return false;
    SodSpDialog& dialog = *options_.dialog;
    SodSpColourPicker picker(world, options_, dialog.Colour(i));
    picker.Run();
    const int chosen = picker.Chosen();
    if (chosen < 0) return false;
    const std::string& name = mod::SodSpColourNames()[size_t(chosen)];
    if (name == dialog.Colour(i) || !dialog.SetColour(i, name)) return false;
    const std::string label = CoreGameText(kColourKeys[i][0]);
    Box(Fill(CoreGameText("sodsp.colors.changed"), {&label, &name, &name}), kBoxMessage);
    return false;
}

// ---- one colour ----

SodSpColourPicker::SodSpColourPicker(ScreenWorld& w, const SodSpOptionsWorld& options, const std::string& current)
    : SodSpDialogWindow(w, options, kPickerWidth, kPickerHeight) {
    const std::vector<std::string>& names = mod::SodSpColourNames();
    place_ = mod::SodSpColourPlace(names, current);
    Own(std::make_unique<BlackField>(ui, kPickerBlack));
    AddText(kPickerTitle.x, kPickerTitle.y, kPickerTitle.w, kPickerTitle.h, CoreGameText("sodsp.colors.about"), kMediumFont,
            kColorPrimary, 0, kCentred);
    sample_ = Own(std::make_unique<BitmapBackedTextWidget>(ui, kPickerSample.x, kPickerSample.y, kPickerSample.w, kPickerSample.h, "",
                                                           kMediumFont, kPlainBack, kColorPrimary, 0, kCentredBoth, kTextStyle));
    Own(std::make_unique<BitmapBorder>(ui, kPickerStripe.x, kPickerStripe.y, kPickerStripe.w, kPickerStripe.h, 0, kStripe,
                                       kPictureStyle));
    scroll_ = Own(std::make_unique<Slider>(
        ui, kPickerScroll.x, kPickerScroll.y, kPickerScroll.w, kPickerScroll.h, 0, int(names.size()),
        [](int state, Window* parent) { static_cast<SodSpColourPicker*>(parent)->Show(state); }, Slider::kBrown, 0, true));
    scroll_->currentState = place_;
    scroll_->knobPos = scroll_->knobRange * place_ / (scroll_->numStates - 1) + scroll_->knobStart;
    scroll_->pageSize = kPickerPage;
    AddFramedButton(kPickerOkX, height - kPickerButtonRise, kOk, kOkSmall, kEdgeSmall, kKeyEnter);
    AddFramedButton(width - kPickerCancelLeft, height - kPickerButtonRise, kCancel, kCancelSmall, kEdgeSmall, kKeyEscape);
    sample_->SetText(Fill("~%s\n{~%s}Lorem ipsum dolor sit amet}", {&names[size_t(place_)], &names[size_t(place_)]}).c_str());
    AddAll();
}

int SodSpColourPicker::Chosen() const { return ui.wm->dialogReturn == kOk ? place_ : -1; }

void SodSpColourPicker::Show(int place) {
    const std::vector<std::string>& names = mod::SodSpColourNames();
    if (place >= 0 && place < int(names.size())) {
        place_ = place;
        const std::string& name = names[size_t(place)];
        sample_->SetText(Fill("~%s\n{~%s}Lorem ipsum dolor sit amet}", {&name, &name}).c_str());
        sample_->Draw();
        Update(*sample_);
    }
    scroll_->Draw();
    Update(*scroll_);
}

// ---- opening ----

void RunSodSpOptions(ScreenWorld& w, const SodSpOptionsWorld& options, bool colours) {
    if (!colours) {
        SodSpOptionsWindow(w, options).Run();
    } else if (mod::Current().hd.textColors) {
        SodSpColoursWindow(w, options).Run();
    } else {
        NormalDialogArgs box;
        box.text = CoreGameText("sodsp.colors.off"), box.type = kBoxMessage;
        w.host->NormalDialog(box);
    }
}

void SodSpOptionsKey(ScreenHost& host, const Message& msg, int keyMessage) {
    if (!mod::SodSpLoaded() || msg.id != keyMessage || msg.codeX != kKeyF12) return;
    if (msg.qualifier == 0) host.SodSpOptions(false);
    else if (msg.qualifier == kModControl) host.SodSpOptions(true);
}

}  // namespace h3::ui::screens
