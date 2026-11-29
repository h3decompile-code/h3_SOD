#include "h3/ui/screens/system_options.h"

#include <cstring>

#include "h3/content/text.h"
#include "h3/ui/normal_dialog.h"

namespace h3::ui::screens {

namespace {
constexpr int kHelpSystemOptions = 5;  // Help.txt's block (g_systemOptionsHelp, 48 entries)
constexpr int kHeading = 7;            // font::HEADING
// The mod version's Mods button (gspbut2.def) in the free space under the check boxes.
constexpr int kModsX = 282, kModsY = 258, kModsW = 128, kModsH = 20, kModsStyle = 2;
// genrltxt.txt lines.
constexpr int kTextAudioUnavailable = 151, kTextTitle = 569, kTextHeroSpeed = 570, kTextEnemySpeed = 571,
              kTextScrollSpeed = 572, kTextVideoQuality = 21, kTextMusicVolume = 395, kTextEffectsVolume = 396,
              kTextShowPath = 573, kTextReminder = 574, kTextQuickCombat = 575, kTextSubtitles = 576,
              kTextOutlines = 577, kTextSpellbook = 578, kTextUnsavedConfirm = 579;

// convertID2HelpID (inlined into the handler).
int HelpId(int id) {
    if (id < 0) return -1;
    if (id >= SystemOptionsWindow::kMusic0 && id <= SystemOptionsWindow::kAnimateSpellbook) return id - 195;
    switch (id) {
    case SystemOptionsWindow::kMainMenu: return 0;
    case SystemOptionsWindow::kLoadGame: return 1;
    case SystemOptionsWindow::kSaveGame: return 2;
    case SystemOptionsWindow::kRestart: return 3;
    case SystemOptionsWindow::kQuit: return 4;
    case SystemOptionsWindow::kReturn: return 5;
    default: return -1;
    }
}
}  // namespace

// TSystemOptionsWindow::TSystemOptionsWindow GOG 0x5b1790 (CAdvPopup, bitmapBorder, button, iconWidget and textWidget
// are ours; widget::sendMessage is Widget::SendMessage).
SystemOptionsWindow::SystemOptionsWindow(ScreenWorld& w, SystemOptionsWorld& o) : AdvPopup(w, 159, 56, 481, 487, 0x12), options(o) {
    // bitmapBorder 0x4502d0, button 0x455ef0, iconWidget 0x4ea720, textWidget 0x5bc280 and heroWindow::broadcastMessage
    // 0x5fede0 (Widget::SendMessage) are ours. CAdvPopup::CAdvPopup 0x41b040 is AdvPopup's; the vector's reserve / push_back 0x404140, 0x54d120 and
    // 0x48d940 ours; memError 0x4f42c0 cannot happen here; game::getLocalPlayerGamePos 0x4cea20 is the world's.
    Ui& u = *w.ui;
    game::Config& c = *o.config;
    quickCombatSave = c.quickCombat;
    widgets.reserve(44);
    BitmapBorder* background = Own(std::make_unique<BitmapBorder>(u, 0, 0, 481, 487, kBackground, "SysOpBck.pcx", 0x800));
    background->SetPlayerColors(w.localPlayer);
    Own(std::make_unique<Button>(u, 246, 298, 100, 48, kLoadGame, "soload.def", 1, 0, false, 38, 2));
    Own(std::make_unique<Button>(u, 357, 298, 100, 48, kSaveGame, "sosave.def", 1, 0, false, 31, 2));
    Own(std::make_unique<Button>(u, 246, 357, 100, 48, kRestart, "sorstrt.def", 1, 0, false, 19, 2));
    Own(std::make_unique<Button>(u, 357, 357, 100, 48, kMainMenu, "somain.def", 1, 0, false, 50, 2));
    Own(std::make_unique<Button>(u, 246, 415, 100, 48, kQuit, "soquit.def", 1, 0, false, 16, 2));
    Own(std::make_unique<Button>(u, 357, 415, 100, 48, kReturn, "soretrn.def", 1, 0, false, 1, 2));
    for (int slot = 0; slot < 10; ++slot)
        Own(std::make_unique<IconWidget>(u, 29 + slot * 19, 359, 18, 36, kMusic0 + slot, "syslb.def", 0, 0, false, 0, 0x10));
    for (int slot = 0; slot < 10; ++slot)
        Own(std::make_unique<IconWidget>(u, 29 + slot * 19, 425, 18, 36, kEffects0 + slot, "syslb.def", 0, 0, false, 0, 0x10));
    struct Spec {
        int x, y, w, id;
        const char* def;
    };
    static const Spec kButtons[13] = {
        {28, 77, 46, kHeroWalk, "sysopb1.def"},      {76, 77, 46, kHeroWalk + 1, "sysopb2.def"},
        {124, 77, 46, kHeroWalk + 2, "sysopb3.def"}, {172, 77, 46, kHeroJump, "sysopb4.def"},
        {28, 144, 46, kAiCanter, "sysopb5.def"},     {76, 144, 46, kAiCanter + 1, "sysopb6.def"},
        {124, 144, 46, kAiCanter + 2, "sysopb7.def"}, {172, 144, 46, kAiNone, "sysopb8.def"},
        {28, 210, 62, kScrollSlow, "sysopb9.def"},   {92, 210, 62, kScrollSlow + 1, "sysob10.def"},
        {156, 210, 62, kScrollFast, "sysob11.def"},  {28, 276, 94, kVideoHigh, "sysob12.def"},
        {124, 276, 94, kVideoLow, "sysob13.def"}};
    for (const Spec& b : kButtons) Own(std::make_unique<Button>(u, b.x, b.y, b.w, 32, b.id, b.def, 0, 1, false, 0, 2));
    static const int kChecks[6] = {kShowPath, kMoveReminder, kQuickCombat, kVideoSubtitles, kTownOutlines, kAnimateSpellbook};
    for (int k = 0; k < 6; ++k)
        Own(std::make_unique<IconWidget>(u, 246, 55 + 32 * k, 32, 24, kChecks[k], "sysopchk.def", 0, 0, false, 0, 0x10));
    Own(std::make_unique<TextWidget>(u, 26, 19, 432, 28, w.General(kTextTitle), "bigfont.fnt", kHeading, -1, 5, 0, 8));
    static const int kHeadings[6][2] = {{56, kTextHeroSpeed},    {122, kTextEnemySpeed},  {188, kTextScrollSpeed},
                                        {254, kTextVideoQuality}, {339, kTextMusicVolume}, {406, kTextEffectsVolume}};
    for (const auto& h : kHeadings)
        Own(std::make_unique<TextWidget>(u, 26, h[0], 193, 20, w.General(h[1]), "medfont.fnt", kHeading, -1, 5, 0, 8));
    static const int kLabels[6] = {kTextShowPath, kTextReminder, kTextQuickCombat, kTextSubtitles, kTextOutlines, kTextSpellbook};
    for (int k = 0; k < 6; ++k)
        Own(std::make_unique<TextWidget>(u, 282, 55 + 32 * k, 182, 24, w.General(kLabels[k]), "medfont.fnt", kColorPrimary,
                                         -1, 4, 0, 8));
    if (o.openMods) {
        const std::string label = content::CoreGameText("mods.button");
        Own(std::make_unique<TextButton>(u, kModsX, kModsY, kModsW, kModsH, kMods, "gspbut2.def", label.c_str(),
                                         "smalfont.fnt", 0, 1, false, 0, kModsStyle, kColorPrimary))
            ->SetHelpText(content::CoreGameText("mods.button.hint").c_str(), nullptr, true);
    }
    for (Widget* wd : widgets) AddWidget(wd, -1);

    for (int id = kMusic0; id < kMusic0 + 10; ++id) GetWidget(id)->SendMessage(kCmdClearStatus, kStDrawn);
    // The volumes and speeds index the widgets without a range check: a value outside the registry's range finds no
    // widget (the original dereferences NULL).
    auto widget = [&](int id) -> Widget* {
        Widget* wd = GetWidget(id);
        if (!wd) w.Refuse(__LINE__);
        return wd;
    };
    if (Widget* wd = widget(c.musicVolume + kMusic0)) {
        wd->SendMessage(kCmdSetStatus, kStDrawn);
        wd->SendMessage(kCmdSetIconFrame, c.musicVolume);
    }
    for (int id = kEffects0; id < kEffects0 + 10; ++id) GetWidget(id)->SendMessage(kCmdClearStatus, kStDrawn);
    if (Widget* wd = widget(c.soundVolume + kEffects0)) {
        wd->SendMessage(kCmdSetStatus, kStDrawn);
        wd->SendMessage(kCmdSetIconFrame, c.soundVolume);
    }
    for (int id = kHeroWalk; id <= kHeroJump; ++id) GetWidget(id)->SendMessage(kCmdClearStatus, kStDimmedNoDraw);
    if (Widget* wd = widget(c.walkSpeed[1] + kMusicTypeMidi)) wd->SendMessage(kCmdSetStatus, kStDimmedNoDraw);
    for (int id = kAiCanter; id <= kAiNone; ++id) GetWidget(id)->SendMessage(kCmdClearStatus, kStDimmedNoDraw);
    if (Widget* wd = widget(c.walkSpeed[0] + kHeroWalk + 2)) wd->SendMessage(kCmdSetStatus, kStDimmedNoDraw);
    GetWidget(kShowPath)->SendMessage(kCmdSetIconFrame, c.showRoute);
    if (!o.tutorial) {
        GetWidget(kMoveReminder)->SendMessage(kCmdSetIconFrame, c.moveReminder);
        GetWidget(kQuickCombat)->SendMessage(kCmdSetIconFrame, c.quickCombat);
    } else {
        for (int id : {int(kMoveReminder), int(kQuickCombat)}) {
            GetWidget(id)->SendMessage(kCmdSetIconFrame, 0);
            GetWidget(id)->SendMessage(kCmdSetStatus, kStDimmedNoDraw);
            GetWidget(id)->SendMessage(kCmdClearStatus, kStActive);
        }
    }
    GetWidget(kVideoSubtitles)->SendMessage(kCmdSetIconFrame, c.videoSubtitles);
    GetWidget(kTownOutlines)->SendMessage(kCmdSetIconFrame, c.townOutlines);
    GetWidget(kAnimateSpellbook)->SendMessage(kCmdSetIconFrame, c.animateSpellBook);
    for (int id = kScrollSlow; id <= kScrollFast; ++id) GetWidget(id)->SendMessage(kCmdClearStatus, kStDimmedNoDraw);
    if (Widget* wd = widget(c.windowScrollSpeed + kScrollSlow)) wd->SendMessage(kCmdSetStatus, kStDimmedNoDraw);
    for (int id = kVideoLow; id <= kVideoHigh; ++id) GetWidget(id)->SendMessage(kCmdClearStatus, kStDimmedNoDraw);
    if (Widget* wd = widget(c.binkVideo + kVideoLow)) wd->SendMessage(kCmdSetStatus, kStDimmedNoDraw);
    UpdateSystemOptions(true);
}

// TSystemOptionsWindow::~TSystemOptionsWindow GOG 0x5b3040.
SystemOptionsWindow::~SystemOptionsWindow() {
    DeleteWidgets();  // then CAdvPopup::~CAdvPopup 0x41b120 (AdvPopup's)
}

// TSystemOptionsWindow::doModal GOG 0x5b30b0 (heroWindow::doModal, then writePrefs 0x50c1b0 when a preference changed;
// in a network game a changed quick combat goes to the local player's record and to every player).
// not ported (the host's): game::getLocalPlayer 0x4ce9b0, transmitRemoteData 0x5545f0
void SystemOptionsWindow::DoModal(bool) {
    prefsChanged = false;
    AdvPopup::DoModal(false);  // heroWindow::doModal 0x5ff460
    if (prefsChanged) {
        if (options.remoteOn && options.config->quickCombat != quickCombatSave) {
            const int32_t quick = options.config->quickCombat;
            if (options.setLocalQuickCombat) options.setLocalQuickCombat(quick);
            // CCombatTypeMsg(quick): the CNetMsg header (from -1, dpid 0, RS_COMBAT_TYPE, size 0x18, 0) and the flag.
            uint8_t msg[0x18] = {};
            const int32_t header[5] = {-1, 0, 0x3f1, 0x18, 0};
            std::memcpy(msg, header, sizeof header);
            std::memcpy(msg + 0x14, &quick, 4);
            if (options.transmit) options.transmit(msg, sizeof msg, 0x7f, false, true);
        }
        if (options.writePrefs) options.writePrefs();
    }
}

// The group's buttons: the chosen one dimmed (drawn as pressed), the others not.
void SystemOptionsWindow::Select(int first, int last, int chosen, int status) {
    for (int i = first; i <= last; ++i) GetWidget(i)->SendMessage(kCmdClearStatus, status);
    if (Widget* wd = GetWidget(chosen))
        wd->SendMessage(kCmdSetStatus, status);
    else
        world.Refuse(__LINE__);
}

// TSystemOptionsWindow::windowHandler GOG 0x5b3140 (soundManager::memorySample, adjustMusicVolumes and
// adjustSoundVolumes are the options world's).
int SystemOptionsWindow::WindowHandler(Message& msg) {
    const int result = AdvPopup::WindowHandler(msg);  // CAdvPopup::windowHandler 0x41b1c0
    // soundManager::adjustSoundVolumes 0x59a0c0, adjustMusicVolumes 0x59a1b0 and memorySample 0x59a210 (the click
    // sample) are the options world's.
    if (result) return result;
    ui.host->PollSound();
    game::Config& c = *options.config;
    bool exitFlag = false;
    if (msg.qualifier & kModRight) {
        if (msg.codeX == kEvSelect || msg.codeX == kEvRightSelect) {
            const int help = HelpId(msg.codeY);
            if (help >= 0) {
                NormalDialogArgs a;
                a.text = HelpText(world.db->texts, kHelpSystemOptions, help, true);
                a.type = kMbPopup;
                world.host->NormalDialog(a);
            }
        }
    } else if (msg.id != 1 && msg.id == kMsgWidget) {  // m_id against MESSAGE_DISPATCH_CONSUME (1) first
        if (msg.codeX == kEvSelect) {
            const int id = FindWidget(msg.mouseX, msg.mouseY);
            if (id >= kShowPath && id <= kAnimateSpellbook && options.clickSample) options.clickSample();
        } else if (msg.codeX == kEvDeselect) {
            const int id = msg.codeY;
            if (id == kLoadGame || id == kMainMenu || id == kQuit) {
                NormalDialogArgs a;
                a.text = world.General(kTextUnsavedConfirm);
                a.type = kMbYesNo;
                world.host->NormalDialog(a);
                if (ui.wm->dialogReturn == kReturnAccept) exitFlag = true;
            } else if (id == kSaveGame || id == kRestart || id == kReturn) {
                exitFlag = true;
            } else if (id == kMods && options.openMods) {
                options.openMods();
                DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
            } else {
                bool changed = false;
                if (id == kVideoLow || id == kVideoHigh) {
                    c.binkVideo = id - kVideoLow;
                    Select(kVideoLow, kVideoHigh, c.binkVideo + kVideoLow, kStDimmed);
                    changed = true;
                } else if (id >= kScrollSlow && id <= kScrollFast) {
                    c.windowScrollSpeed = id - kScrollSlow;
                    Select(kScrollSlow, kScrollFast, c.windowScrollSpeed + kScrollSlow, kStDimmed);
                    changed = true;
                } else if (id >= kHeroWalk && id <= kHeroJump) {
                    c.walkSpeed[1] = id - kMusicTypeMidi;
                    Select(kHeroWalk, kHeroJump, c.walkSpeed[1] + kMusicTypeMidi, kStDimmed);
                    changed = true;
                } else if (id >= kAiCanter && id <= kAiNone) {
                    c.walkSpeed[0] = id - (kHeroWalk + 2);
                    c.blackoutComputer = c.walkSpeed[0] == kAiNone - (kHeroWalk + 2);
                    Select(kAiCanter, kAiNone, c.walkSpeed[0] + kHeroWalk + 2, kStDimmed);
                    changed = true;
                } else if (id >= kMusic0 && id < kMusic0 + 10) {
                    if (!c.musicVolume && !options.soundAvailable) {
                        NormalDialogArgs a;
                        a.text = world.General(kTextAudioUnavailable);
                        world.host->NormalDialog(a);
                        return kConsume;
                    }
                    c.musicVolume = id - kMusic0;
                    for (int i = kMusic0; i < kMusic0 + 10; ++i) GetWidget(i)->SendMessage(kCmdClearStatus, kStDrawn);
                    GetWidget(c.musicVolume + kMusic0)->SendMessage(kCmdSetStatus, kStDrawn);
                    GetWidget(c.musicVolume + kMusic0)->SendMessage(kCmdSetIconFrame, c.musicVolume);
                    if (options.adjustMusicVolumes) options.adjustMusicVolumes();
                    changed = true;
                } else if (id >= kEffects0 && id < kEffects0 + 10) {
                    if (!c.soundVolume && !options.soundAvailable) {
                        NormalDialogArgs a;
                        a.text = world.General(kTextAudioUnavailable);
                        a.type = 1;  // MESSAGE_DISPATCH_CONSUME as the box's type
                        world.host->NormalDialog(a);
                        return kConsume;
                    }
                    c.soundVolume = id - kEffects0;
                    c.lastSoundVolume = c.soundVolume;
                    for (int i = kEffects0; i < kEffects0 + 10; ++i) GetWidget(i)->SendMessage(kCmdClearStatus, kStDrawn);
                    GetWidget(c.soundVolume + kEffects0)->SendMessage(kCmdSetStatus, kStDrawn);
                    GetWidget(c.soundVolume + kEffects0)->SendMessage(kCmdSetIconFrame, c.soundVolume);
                    if (options.adjustSoundVolumes) options.adjustSoundVolumes();
                    changed = true;
                } else {
                    int32_t* flag = id == kShowPath         ? &c.showRoute
                                    : id == kMoveReminder    ? &c.moveReminder
                                    : id == kQuickCombat     ? &c.quickCombat
                                    : id == kTownOutlines    ? &c.townOutlines
                                    : id == kVideoSubtitles  ? &c.videoSubtitles
                                    : id == kAnimateSpellbook ? &c.animateSpellBook
                                                              : nullptr;
                    if (flag) {
                        *flag ^= 1;
                        GetWidget(id)->SendMessage(kCmdSetIconFrame, *flag);
                        changed = true;
                    }
                }
                if (changed) {
                    prefsChanged = true;
                    UpdateSystemOptions(false);
                }
            }
        }
    }
    if (exitFlag) {
        const int command = msg.codeY;
        msg.id = kMsgWidget;
        ui.wm->dialogReturn = command;
        msg.codeY = kEvEndDialog;
        msg.codeX = kEvEndDialog;
        return kForward;
    }
    return kConsume;
}

// updateSystemOptions (inlined): in a network game's first update the restart button is disabled and the load
// button dimmed (three broadcasts of one message: the first goes out before its widget id is set - the original's
// stack word, which names no widget of the window); later the whole window is drawn.
void SystemOptionsWindow::UpdateSystemOptions(bool firstUpdate) {
    if (firstUpdate && options.remoteOn) {
        GetWidget(kRestart)->Enable(false);
        Message msg;
        msg.id = kMsgWidget;
        msg.codeY = -1;  // no widget's id (the original's uninitialized word)
        msg.codeX = kCmdClearStatus;
        msg.extra = kStActive;
        BroadcastMessage(msg);
        msg.codeY = kLoadGame;
        msg.codeX = kCmdSetStatus;
        msg.extra = kStDimmedNoDraw;
        BroadcastMessage(msg);
        msg.codeX = kCmdClearStatus;
        msg.extra = kStActive;
        BroadcastMessage(msg);
    }
    if (!firstUpdate) DrawWindow(true, int(0xffff0001), 0xffff);
}

}  // namespace h3::ui::screens
