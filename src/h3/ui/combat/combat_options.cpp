#include "h3/ui/combat/combat_options.h"
#include "h3/mod/options.h"

#include <algorithm>

#include "h3/ui/screens/screen.h"

namespace h3::ui {

namespace {

// GENERAL_TEXT_* of the window.
enum : int32_t {
    kTextBallista = 152,
    kTextAudioUnavailable = 151,
    kTextCombatOptions = 393,
    kTextAnimationSpeed,
    kTextMusicVolume,
    kTextEffectsVolume,
    kTextAutoCombatOptions,
    kTextCreatureInfo,
    kTextCreatures,
    kTextSpells,
    kTextCatapult,
    kTextFirstAidTent,
    kTextAllStatistics,
    kTextSpellsOnly,
    kTextViewHexGrid,
    kTextMovementShadow,
    kTextCursorShadow,
    kTextSpellBookAnimation = 578,
};
constexpr int kHelpBlockCombatOptions = 8;  // Help.txt "Combat Options" (39 entries)
constexpr int kHeading = 7, kPrimary = 1;   // font::TColor
constexpr int kInfoLevelVerbose = 1, kInfoLevelCompact = 2;
constexpr int kAcceptKey = kKeyEnter, kCloseKey = kKeyEscape;
constexpr int kVolumeLevels = 10;  // the volume marks 0..9 (kMusicVolume0.., kEffectsVolume0..)
constexpr int kPlayerColors = content::IdTraits<content::PlayerColor>::kOriginalCount;  // 8

// FUN_10038d50: 195 x 40 pixels of the picture from (25, 300) to (25, 222), what of them lies inside.
void CopySpeedStrip(res::Pcx8& p) {
    constexpr int kX = 25, kFromY = 300, kToY = 222, kWidth = 195, kHeight = 40;
    const int w = std::min(kWidth, p.width - kX), h = std::min(kHeight, p.height - kFromY);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            p.pixels[size_t((kToY + y) * p.scanline + kX + x)] = p.pixels[size_t((kFromY + y) * p.scanline + kX + x)];
}

}  // namespace

// TCombatOptionsWindow::TCombatOptionsWindow GOG 0x46e3b0 (highlightCombatSpeed, highlightGrid,
// highlightMovementShadow and highlightMouseShadow inlined)
CombatOptionsWindow::CombatOptionsWindow(Ui& u, const CombatOptionsInputs& in)
    : Window(u, 159, 84, 481, 431, 0x12), in_(in) {
    // Inlined here: heroWindow::heroWindow 0x5fe9f0 (Window), bitmapBorder::bitmapBorder 0x4502d0,
    // textWidget::textWidget 0x5bc280, iconWidget::iconWidget 0x4ea720, button::button 0x455ef0 (our widget classes);
    // m_widgets' growth 0x404140, 0x48d940, 0x54d120 (vector insert) and memError 0x4f42c0 (std::vector).
    const game::Config& cfg = *in.config;
    auto general = [&in](int32_t line) { return screens::TextLine(*in.texts, game::TextFileId::General, line); };
    BitmapBorder* background = Own(std::make_unique<BitmapBorder>(u, 0, 0, 481, 431, kBackground, "comopbck.pcx", 0x800));
    // A side without a player (-1) would read before g_playerPalette: not reproduced (the button acts for the human's
    // side, which has one).
    if (in.panelPlayer >= 0 && in.panelPlayer < kPlayerColors)
        background->SetPlayerColors(in.panelPlayer);
    else
        refused = true;
    Own(std::make_unique<Button>(u, 246, 359, 100, 48, kDefault, "codefaul.def", 1, 0, false, 0, 2));
    Button* accept = Own(std::make_unique<Button>(u, 357, 359, 100, 48, kAccept, "soretrn.def", 1, 0, false, kAcceptKey, 2));
    accept->SetHotkey(kCloseKey);
    for (int i = 0; i < kVolumeLevels; ++i)
        Own(std::make_unique<IconWidget>(u, 29 + i * 19, 303, 18, 36, kMusicVolume0 + i, "syslb.def", 0, 0, false, 0, 0x10));
    for (int i = 0; i < kVolumeLevels; ++i)
        Own(std::make_unique<IconWidget>(u, 29 + i * 19, 369, 18, 36, kEffectsVolume0 + i, "syslb.def", 0, 0, false, 0,
                                         0x10));
    // SoD_SP loaded: ten speed marks as the volumes' instead of the three buttons (added last, below).
    sodSpSpeeds_ = mod::SodSpLoaded();
    if (!sodSpSpeeds_) {
        Own(std::make_unique<Button>(u, 28, 225, 62, 32, kCombatSpeed0, "sysopb9.def", 0, 1, false, 0, 2));
        Own(std::make_unique<Button>(u, 92, 225, 62, 32, kCombatSpeed1, "sysob10.def", 0, 1, false, 0, 2));
        Own(std::make_unique<Button>(u, 156, 225, 62, 32, kCombatSpeed2, "sysob11.def", 0, 1, false, 0, 2));
    }
    static const struct {
        int x, y, id;
    } kChecks[] = {{246, 84, kAutoCreatures}, {246, 114, kAutoSpells},   {246, 144, kAutoCatapult},
                   {246, 174, kAutoBallista}, {246, 204, kAutoFirstAidTent}, {246, 283, kInfoVerbose},
                   {246, 313, kInfoCompact},  {24, 55, kShowGrid},       {24, 88, kMovementShadow},
                   {24, 122, kMouseShadow},   {24, 154, kAnimateSpellbook}};
    for (const auto& c : kChecks)
        Own(std::make_unique<IconWidget>(u, c.x, c.y, 32, 24, c.id, "sysopchk.def", 0, 0, false, 0, 0x10));
    static const struct {
        int x, y, w, h, text, color;
        const char* font;
        uint32_t justify;
    } kTexts[] = {
        {26, 19, 432, 28, kTextCombatOptions, kHeading, "bigfont.fnt", 5},
        {26, 204, 193, 20, kTextAnimationSpeed, kHeading, "medfont.fnt", 5},
        {26, 283, 193, 20, kTextMusicVolume, kHeading, "medfont.fnt", 5},
        {26, 349, 193, 20, kTextEffectsVolume, kHeading, "medfont.fnt", 5},
        {248, 56, 211, 20, kTextAutoCombatOptions, kHeading, "medfont.fnt", 5},
        {248, 255, 211, 20, kTextCreatureInfo, kHeading, "medfont.fnt", 5},
        {283, 84, 182, 24, kTextCreatures, kPrimary, "medfont.fnt", 4},
        {283, 114, 182, 24, kTextSpells, kPrimary, "medfont.fnt", 4},
        {283, 144, 182, 24, kTextCatapult, kPrimary, "medfont.fnt", 4},
        {283, 174, 182, 24, kTextBallista, kPrimary, "medfont.fnt", 4},
        {283, 204, 182, 24, kTextFirstAidTent, kPrimary, "medfont.fnt", 4},
        {283, 283, 182, 24, kTextAllStatistics, kPrimary, "medfont.fnt", 4},
        {283, 313, 182, 24, kTextSpellsOnly, kPrimary, "medfont.fnt", 4},
        {61, 55, 168, 24, kTextViewHexGrid, kPrimary, "medfont.fnt", 4},
        {61, 88, 168, 24, kTextMovementShadow, kPrimary, "medfont.fnt", 4},
        {61, 122, 168, 24, kTextCursorShadow, kPrimary, "medfont.fnt", 4},
        {61, 154, 168, 24, kTextSpellBookAnimation, kPrimary, "medfont.fnt", 4},
    };
    for (const auto& t : kTexts)
        Own(std::make_unique<TextWidget>(u, t.x, t.y, t.w, t.h, general(t.text), t.font, t.color, -1, t.justify, 0, 8));
    for (Widget* wd : widgets) AddWidget(wd, -1);
    ShowVolume(kMusicVolume0, cfg.musicVolume);
    ShowVolume(kEffectsVolume0, cfg.soundVolume);
    HighlightCombatSpeed();
    SetFrame(kShowGrid, cfg.showCombatGrid);
    SetFrame(kMovementShadow, cfg.combatShadeLevel);
    SetFrame(kMouseShadow, cfg.showCombatMouseHex);
    SetFrame(kAutoCreatures, cfg.combatAutoCreatures);
    SetFrame(kAutoSpells, cfg.combatAutoSpells);
    SetFrame(kAutoCatapult, cfg.combatCatapult);
    SetFrame(kAutoBallista, cfg.combatBallista);
    SetFrame(kAutoFirstAidTent, cfg.combatFirstAidTent);
    SetFrame(kInfoVerbose, cfg.combatArmyInfoLevel == kInfoLevelVerbose);
    SetFrame(kInfoCompact, cfg.combatArmyInfoLevel == kInfoLevelCompact);
    SetFrame(kAnimateSpellbook, cfg.animateSpellBook);
    ui.host->SetPointer(0);  // mouseManager::setPointer(0, DEFAULT_SET)
    HdMakeWidgets(*background);  // HD's hook on the constructor, so before SoD_SP's in the caller
    if (sodSpSpeeds_) {
        // SoD_SP's LoHook after the constructor (0x4682b9, handler 0x10001c10): the music volume's strip of the
        // picture over the buttons' place, then the marks.
        if (background->image) CopySpeedStrip(background->image->pcx);
        for (int i = 0; i <= mod::kSodSpLastCombatSpeed; ++i) {
            Widget* mark = Own(std::make_unique<IconWidget>(u, 29 + i * 19, 225, 18, 36, kSodSpSpeed0 + i, "syslb.def",
                                                            i, 0, false, 0, 0x10));
            AddWidget(mark, -1);
        }
        ShowSodSpSpeed();
        mod::NoteChange("SoD_SP loaded: ten combat speeds");
    }
}

// TCombatOptionsWindow::~TCombatOptionsWindow GOG 0x46f700
CombatOptionsWindow::~CombatOptionsWindow() {
    DeleteWidgets();  // then heroWindow::~heroWindow 0x5fea80 (Window's destructor)
}

// The widget's getWidget(id)->sendMessage(SET_ICON_FRAME, frame); an id outside the window: the original's null
// widget (not reached with the config's own values).
void CombatOptionsWindow::SetFrame(int id, int frame) {
    if (Widget* w = GetWidget(id)) w->SendMessage(kCmdSetIconFrame, frame);
}

// The ten volume marks: all cleared, the volume's drawn with its frame.
void CombatOptionsWindow::ShowVolume(int first, int volume) {
    for (int i = first; i < first + kVolumeLevels; ++i)
        if (Widget* w = GetWidget(i)) w->SendMessage(kCmdClearStatus, kStDrawn);
    if (Widget* w = GetWidget(volume + first)) {
        w->SendMessage(kCmdSetStatus, kStDrawn);
        w->SendMessage(kCmdSetIconFrame, volume);
    }
}

// TCombatOptionsWindow::highlightCombatSpeed (inlined in the original)
void CombatOptionsWindow::HighlightCombatSpeed() {
    // SoD_SP's own Default reads the missing buttons here (null); ours moves the mark to the default speed.
    if (sodSpSpeeds_) return ShowSodSpSpeed();
    for (int id = kCombatSpeed0; id <= kCombatSpeed2; ++id)
        if (Widget* w = GetWidget(id)) w->SendMessage(kCmdClearStatus, kStDimmedNoDraw);
    if (Widget* w = GetWidget(in_.config->combatSpeed + kCombatSpeed0)) w->SendMessage(kCmdSetStatus, kStDimmedNoDraw);
}

// SoD_SP's marks: only the current speed's is drawn.
void CombatOptionsWindow::ShowSodSpSpeed() {
    for (int i = 0; i <= mod::kSodSpLastCombatSpeed; ++i)
        if (Widget* w = GetWidget(kSodSpSpeed0 + i)) {
            if (i == in_.config->combatSpeed)
                w->status = int16_t(w->status | kStDrawn);
            else
                w->status = int16_t(w->status & ~kStDrawn);
        }
}

// TCombatOptionsWindow::doModal GOG 0x46f780 (updateCombatOptions(1) draws nothing)
void CombatOptionsWindow::RunModal() {
    prefsChanged = false;
    ui.wm->DoDialog(this, OptionsHandler, 0);
    if (leave == -1 && !quit && prefsChanged && in_.writePrefs) in_.writePrefs();  // writePrefs GOG 0x50c1b0
}

// combatOptionsWindowHandler GOG 0x46f7b0
int CombatOptionsWindow::OptionsHandler(Message& msg) {
    CombatOptionsWindow& w = *static_cast<CombatOptionsWindow*>(msg.window);
    game::Config& cfg = *w.in_.config;
    // SoD_SP's HiHook 0x46f300 (handler 0x10001de0), before the original: a click on a speed mark (the prefs are not
    // written for it alone), a right click on one as on the button it stands for (the first as on none).
    if (w.sodSpSpeeds_ && msg.id == kMsgWidget) {
        const uint32_t mark = uint32_t(msg.codeY) - uint32_t(kSodSpSpeed0);
        if (mark <= uint32_t(mod::kSodSpLastCombatSpeed)) {
            if (msg.codeX == kEvDeselect) {
                cfg.combatSpeed = int32_t(mark);
                w.ShowSodSpSpeed();
                w.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
                return kConsume;
            }
            if (msg.codeX == kEvRightSelect) msg.codeY = int32_t((mark - 1) / 3 + uint32_t(kCombatSpeed0));
        }
    }
    bool exit = w.HdHandler(msg);
    if (exit) {
        msg.id = kMsgWidget;
        msg.codeX = msg.codeY = kEvEndDialog;
        return kForward;
    }
    w.ui.host->PollSound();
    // The host's: normalDialog (HelpPopup, the inputs' message), soundManager::memorySample (ClickSound), the volumes
    // (the inputs' adjustMusicVolumes / adjustSoundVolumes).
    if (msg.qualifier & kModRight) {
        if (msg.codeX == kEvSelect || msg.codeX == kEvRightSelect) {
            const int id = msg.codeY;
            if (id >= 0) {
                // convertID2HelpID (inlined)
                const int help = id == kAccept ? 0 : id >= kDefault && id <= kAnimateSpellbook ? id - kBackground : -1;
                if (help >= 0)
                    w.ui.host->HelpPopup(screens::HelpText(*w.in_.texts, kHelpBlockCombatOptions, help, true));
            }
        }
    } else if (msg.id != kMsgKeyDown && msg.id == kMsgWidget) {
        if (msg.codeX == kEvSelect) {
            const int id = w.FindWidget(msg.mouseX, msg.mouseY);
            if (id >= kAutoCreatures && id <= kAnimateSpellbook && w.ui.clickSample) w.ui.host->ClickSound();
            return kConsume;
        }
        if (msg.codeX == kEvDeselect) {
            const int id = msg.codeY;
            if (id == kAccept) {
                exit = true;
            } else {
                bool changed = false;
                if (id == kDefault) {
                    game::SetDefaultCombatOptions(cfg);
                    w.HighlightCombatSpeed();
                    w.SetFrame(kShowGrid, cfg.showCombatGrid);
                    w.SetFrame(kMovementShadow, cfg.combatShadeLevel);
                    w.SetFrame(kMouseShadow, cfg.showCombatMouseHex);
                    w.SetFrame(kAutoCreatures, cfg.combatAutoCreatures);
                    w.SetFrame(kAutoSpells, cfg.combatAutoSpells);
                    w.SetFrame(kAutoCatapult, cfg.combatCatapult);
                    w.SetFrame(kAutoBallista, cfg.combatBallista);
                    w.SetFrame(kAutoFirstAidTent, cfg.combatFirstAidTent);
                    w.SetFrame(kInfoVerbose, cfg.combatArmyInfoLevel == kInfoLevelVerbose);
                    w.SetFrame(kInfoCompact, cfg.combatArmyInfoLevel == kInfoLevelCompact);
                    w.SetFrame(kAnimateSpellbook, cfg.animateSpellBook);
                    changed = true;
                } else if (id >= kMusicVolume0 && id < kMusicVolume0 + kVolumeLevels) {
                    if (!cfg.musicVolume && !w.in_.directSound) {
                        if (w.in_.message) w.in_.message(screens::TextLine(*w.in_.texts, game::TextFileId::General,
                                                                           kTextAudioUnavailable));
                    } else {
                        cfg.musicVolume = id - kMusicVolume0;
                        w.ShowVolume(kMusicVolume0, cfg.musicVolume);
                        if (w.in_.adjustMusicVolumes) w.in_.adjustMusicVolumes();
                        changed = true;
                    }
                } else if (id >= kEffectsVolume0 && id < kEffectsVolume0 + kVolumeLevels) {
                    if (!cfg.soundVolume && !w.in_.directSound) {
                        if (w.in_.message) w.in_.message(screens::TextLine(*w.in_.texts, game::TextFileId::General,
                                                                           kTextAudioUnavailable));
                    } else {
                        cfg.soundVolume = id - kEffectsVolume0;
                        cfg.lastSoundVolume = cfg.soundVolume;
                        w.ShowVolume(kEffectsVolume0, cfg.soundVolume);
                        if (w.in_.adjustSoundVolumes) w.in_.adjustSoundVolumes();
                        changed = true;
                    }
                } else {
                    switch (id) {
                    case kAnimateSpellbook:
                        cfg.animateSpellBook ^= 1;
                        w.SetFrame(kAnimateSpellbook, cfg.animateSpellBook);
                        changed = true;
                        break;
                    case kAutoCreatures:
                        cfg.combatAutoCreatures ^= 1;
                        w.SetFrame(kAutoCreatures, cfg.combatAutoCreatures);
                        changed = true;
                        break;
                    case kAutoSpells:
                        cfg.combatAutoSpells ^= 1;
                        w.SetFrame(kAutoSpells, cfg.combatAutoSpells);
                        changed = true;
                        break;
                    case kAutoCatapult:
                        cfg.combatCatapult ^= 1;
                        w.SetFrame(kAutoCatapult, cfg.combatCatapult);
                        changed = true;
                        break;
                    case kAutoBallista:
                        cfg.combatBallista ^= 1;
                        w.SetFrame(kAutoBallista, cfg.combatBallista);
                        changed = true;
                        break;
                    case kAutoFirstAidTent:
                        cfg.combatFirstAidTent ^= 1;
                        w.SetFrame(kAutoFirstAidTent, cfg.combatFirstAidTent);
                        changed = true;
                        break;
                    case kCombatSpeed0:
                    case kCombatSpeed1:
                    case kCombatSpeed2:
                        cfg.combatSpeed = id - kCombatSpeed0;
                        w.HighlightCombatSpeed();
                        changed = true;
                        break;
                    case kInfoVerbose:
                    case kInfoCompact: {
                        const int level = id == kInfoVerbose ? kInfoLevelVerbose : kInfoLevelCompact;
                        if (cfg.combatArmyInfoLevel != level) {
                            cfg.combatArmyInfoLevel = level;
                            w.SetFrame(id == kInfoVerbose ? kInfoCompact : kInfoVerbose, 0);
                        } else {
                            cfg.combatArmyInfoLevel = 0;
                        }
                        w.SetFrame(id, cfg.combatArmyInfoLevel == level);
                        changed = true;
                        break;
                    }
                    case kShowGrid:
                        cfg.showCombatGrid ^= 1;
                        w.SetFrame(kShowGrid, cfg.showCombatGrid);
                        changed = true;
                        break;
                    case kMovementShadow:
                        cfg.combatShadeLevel ^= 1;
                        w.SetFrame(kMovementShadow, cfg.combatShadeLevel);
                        changed = true;
                        break;
                    case kMouseShadow:
                        cfg.showCombatMouseHex ^= 1;
                        w.SetFrame(kMouseShadow, cfg.showCombatMouseHex);
                        changed = true;
                        break;
                    default:
                        break;
                    }
                }
                if (changed) {
                    w.prefsChanged = true;
                    // updateCombatOptions(0) (inlined)
                    w.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
                }
            }
        }
    }
    if (!exit) return kConsume;
    msg.id = kMsgWidget;
    w.ui.wm->dialogReturn = kAccept;
    msg.codeY = kEvEndDialog;
    msg.codeX = kEvEndDialog;
    return kForward;
}

}  // namespace h3::ui
