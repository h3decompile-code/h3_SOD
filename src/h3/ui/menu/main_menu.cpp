#include "h3/ui/menu/main_menu.h"

#include <cstdio>
#include <memory>
#include <string>

#include "h3/content/text.h"
#include "h3/ui/normal_dialog.h"

namespace h3::ui::menu {

namespace {
// genrltxt.txt lines.
constexpr int kTextQuit = 70, kTextCdRequired = 107, kTextLowDisk = 708, kTextWrongCd = 730, kTextArmageddonsBlade = 746,
              kTextShadowOfDeath = 747, kTextRestorationOfErathia = 763;
// Help.txt blocks: g_mainMenuHelp, g_newGameHelp.
constexpr int kHelpMainMenu = 0, kHelpNewGame = 1;
constexpr uint32_t kLowDiskSpace = 5 * 1024 * 1024;
// The mod version's Mods button (gspbut2.def, the lobby's small text button) under the Quit button.
constexpr int kModsX = 579, kModsY = 572, kModsW = 128, kModsH = 20, kModsHotkey = 0, kModsStyle = 2;

struct ButtonRect {
    int x, y, w, h;
};
// g_mainMenuButtonRects 0x63ff28 (the exe's values; homm3-decomp's initializer has another build's).
constexpr ButtonRect kMainMenuRects[5] = {
    {540, 5, 207, 121}, {520, 114, 226, 120}, {520, 224, 239, 106}, {520, 334, 173, 110}, {586, 464, 114, 102}};
struct MenuButton {
    const char* image;
    int hotkey;
};
constexpr MenuButton kMainMenuButtons[5] = {
    {"mmenung.def", 49}, {"mmenulg.def", 38}, {"mmenuhs.def", 35}, {"mmenucr.def", 46}, {"mmenuqt.def", 1}};
// g_gameTypeButtonRects 0x63e6b0: single, multi, campaign, tutorial, back.
constexpr ButtonRect kGameTypeRects[5] = {
    {545, 4, 209, 123}, {568, 120, 162, 120}, {541, 233, 211, 131}, {545, 358, 205, 108}, {582, 464, 127, 107}};
// g_gameTypeBackgrounds 0x6780e8.
constexpr const char* kGameTypeBackgrounds[2] = {"newgame.pcx", "loadgame.pcx"};

MainMenu* g_mainMenu = nullptr;            // 0x699660
const RegisterWindowGlobal kRegister_g_mainMenu(&g_mainMenu);
GameTypeWindow* g_gameTypeWindow = nullptr;  // 0x6972d8
const RegisterWindowGlobal kRegister_g_gameTypeWindow(&g_gameTypeWindow);

void Dialog(MenuWorld& w, const char* text, int type) {
    screens::NormalDialogArgs a;
    a.text = text ? text : "";
    a.type = type;
    w.Screens().NormalDialog(a);
}

// formatString (misc.cpp): vsprintf into its 512-byte static buffer.
std::string Format(const char* format, const char* a, const char* b, const char* c, const char* d, const char* e) {
    char buf[4096];
    std::snprintf(buf, sizeof buf, format, a, b, c, d, e);
    return buf;
}
}  // namespace

MainMenu::MainMenu(MenuWorld& w) : Window(*w.screens->ui, 0, 0, 800, 600, 0), world(w) {
    g_mainMenu = this;
    showCdMessage = w.state->noCdRom && !w.state->cdMessageShown;
    for (int i = 0; i < 5; ++i) {
        const ButtonRect& r = kMainMenuRects[i];
        Own(std::make_unique<Button>(ui, r.x, r.y, r.w, r.h, kNewGame + i, kMainMenuButtons[i].image, 0, 1, false,
                                     kMainMenuButtons[i].hotkey, 2));
    }
    if (w.state->modsButton) {
        const std::string label = content::CoreGameText("mods.button");
        Own(std::make_unique<TextButton>(ui, kModsX, kModsY, kModsW, kModsH, kMods, "gspbut2.def", label.c_str(),
                                         "smalfont.fnt", 0, 1, false, kModsHotkey, kModsStyle, kColorPrimary))
            ->SetHelpText(content::CoreGameText("mods.button.hint").c_str(), nullptr, true);
    }
    for (Widget* wd : widgets) AddWidget(wd, -1);
    if (w.state->lobbyLaunched) {
        // The lobby's host: the high scores and credits hidden (widget::hide: their active and drawn bits cleared).
        if (w.state->dplayIsHost) {
            GetWidget(kHighScore)->SendMessage(kCmdClearStatus, kStActive | kStDrawn);
            GetWidget(kCredits)->SendMessage(kCmdClearStatus, kStActive | kStDrawn);
        }
        w.state->lastDiskSpaceCheck = ui.Time();  // GameTime::get 0x4f82e0
    }
}

MainMenu::~MainMenu() {
    g_mainMenu = nullptr;
    DeleteWidgets();
}

void MainMenu::DoModal(bool) {
    world.Screens().StartMusic("MainMenu");
    ui.wm->DoDialog(this, &MainMenu::MenuHandler, 0);
}

int MainMenu::MenuHandler(Message& msg) {
    MainMenu* m = g_mainMenu;
    MenuWorld& w = m->world;
    MenuState& s = *w.state;
    Ui& ui = m->ui;
    bool updatePlease = false, hoverChanged = false;
    if (s.checkDiskSpace) {
        if (w.host->AvailableDiskSpace() < kLowDiskSpace) {
            Dialog(w, w.screens->General(kTextLowDisk), 1);
            updatePlease = true;
            ui.wm->dialogReturn = kQuit;
        }
        s.checkDiskSpace = false;
    }
    if (m->showCdMessage && !updatePlease) {
        const char* fill = w.screens->General(kTextShadowOfDeath);
        m->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        if (s.cdDriveNumber != 5 && s.cdDriveNumber != 6) {
            Dialog(w, Format(w.screens->General(kTextCdRequired), fill, fill, fill, fill, fill).c_str(), 1);
        } else {
            const char* drive = w.screens->General(s.cdDriveNumber == 5 ? kTextRestorationOfErathia : kTextArmageddonsBlade);
            Dialog(w, Format(w.screens->General(kTextWrongCd), drive, fill, fill, fill, fill).c_str(), 1);
        }
        s.cdMessageShown = true;
        m->showCdMessage = false;
    }
    ui.host->PollSound();
    if (ui.wm->waitingForFadeIn) ui.wm->FadeScreen(0, 4, false);

    if (msg.qualifier & kModRight) {
        if (msg.codeX == kEvSelect || msg.codeX == kEvRightSelect) {
            const int help = msg.codeY >= kNewGame && msg.codeY <= kQuit ? msg.codeY - kNewGame : -1;
            if (help >= 0 && !s.lobbyLaunched)
                Dialog(w, screens::HelpText(w.screens->db->texts, kHelpMainMenu, help, true), 4);
        }
    } else if (msg.id == kMsgWidget && msg.codeY == kMods && s.modsButton) {
        // The mod version's Mods window over the menu; the menu drawn again after it.
        if (msg.codeX == kEvDeselect) {
            w.host->OpenMods();
            m->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        }
        return kConsume;
    } else if (msg.id == kMsgWidget) {
        if (msg.codeY < kNewGame || msg.codeY > kQuit) return 0;
        if (msg.codeX == kEvDeselect) {
            bool confirmed = true;
            if (msg.codeY == kQuit) {
                w.Screens().VideoPause();
                if (!s.lobbyLaunched) {
                    Dialog(w, w.screens->General(kTextQuit), 2);
                    w.Screens().VideoResume();
                    if (ui.wm->dialogReturn != kReturnAccept) {
                        updatePlease = false;
                        confirmed = false;
                    }
                }
            }
            if (confirmed) {
                updatePlease = true;
                ui.wm->dialogReturn = msg.codeY;
            }
        }
    } else if (msg.id == kMsgMouseMove) {
        // The original passes the pointer's y as x and its x as y (the hover is tested at the mirrored point).
        const int hover = m->FindWidget(msg.mouseX, msg.mouseY);
        if (hover != s.mainMenuHover) {
            hoverChanged = true;
            s.mainMenuHover = hover;
            for (int id = kNewGame; id <= kQuit; ++id)
                if (Widget* wd = m->GetWidget(id)) wd->SendMessage(kCmdClearStatus, kStHighlighted);
            if (hover != -1 && hover != kMods) m->GetWidget(hover)->SendMessage(kCmdSetStatus, kStHighlighted);
        }
    }
    if (w.host->VideoNeedsUpdate() || hoverChanged) {
        m->DrawWindow(false, kNewGame, kQuit);
        ui.wm->UpdateScreen(520, 4, 250, 567);
        if (s.modsButton) {
            m->DrawWindow(false, kMods, kMods);
            ui.wm->UpdateScreen(kModsX, kModsY, kModsW, kModsH);
        }
        w.host->VideoDrawRects();
    }
    if (!updatePlease) {
        // A lobby-launched game starts a new game ten seconds after the menu opened (GameTime::elapsedSince).
        if (!s.lobbyLaunched || ui.ElapsedSince(s.lastDiskSpaceCheck) <= 10000) return kConsume;
        ui.wm->dialogReturn = kNewGame;
    }
    msg.id = kMsgWidget;
    msg.codeY = kEvEndDialog;
    msg.codeX = kEvEndDialog;
    return kForward;
}

GameTypeWindow::GameTypeWindow(MenuWorld& w, bool loadGameMode) : Window(*w.screens->ui, 0, 0, 800, 600, 0), world(w) {
    g_gameTypeWindow = this;
    w.state->isTutorial = false;
    Own(std::make_unique<BitmapBorder16>(ui, 114, 312, 300, 48, kNewLoad, kGameTypeBackgrounds[loadGameMode ? 1 : 0],
                                         0x800));
    const ButtonRect &single = kGameTypeRects[0], &multi = kGameTypeRects[1], &campaign = kGameTypeRects[2],
                     &tutorial = kGameTypeRects[3], &back = kGameTypeRects[4];
    if (!w.state->noCdRom) {
        Own(std::make_unique<Button>(ui, single.x, single.y, single.w, single.h, kSingle, "gtsingl.def", 0, 1, false, 31, 2));
        Own(std::make_unique<Button>(ui, campaign.x, campaign.y, campaign.w, campaign.h, kCampaign, "gtcampn.def", 0, 1,
                                     false, 46, 2));
        Own(std::make_unique<Button>(ui, tutorial.x, tutorial.y, tutorial.w, tutorial.h, kTutorial, "gttutor.def", 0, 1,
                                     false, 20, 2));
    }
    Own(std::make_unique<Button>(ui, multi.x, multi.y, multi.w, multi.h, kMultiplayer, "gtmulti.def", 0, 1, false, 50, 2));
    Own(std::make_unique<Button>(ui, back.x, back.y, back.w, back.h, kBack, "gtback.def", 0, 1, false, 1, 2));
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

GameTypeWindow::~GameTypeWindow() {
    DeleteWidgets();
    g_gameTypeWindow = nullptr;
}

void GameTypeWindow::DoModal(bool) {
    world.Screens().StartMusic("MainMenu");
    ui.wm->DoDialog(this, &GameTypeWindow::TypeHandler, 0);
}

int GameTypeWindow::TypeHandler(Message& msg) {
    GameTypeWindow* g = g_gameTypeWindow;
    MenuWorld& w = g->world;
    MenuState& s = *w.state;
    Ui& ui = g->ui;
    bool exitFlag = false, redraw = false;
    ui.host->PollSound();
    if (msg.qualifier & kModRight) {
        if (msg.codeX == kEvSelect || msg.codeX == kEvRightSelect) {
            int help = -1;
            switch (msg.codeY) {
            case kSingle: help = 0; break;
            case kCampaign: help = 1; break;
            case kMultiplayer: help = 2; break;
            case kTutorial: help = 3; break;
            case kBack: help = 4; break;
            default: break;
            }
            if (help >= 0) Dialog(w, screens::HelpText(w.screens->db->texts, kHelpNewGame, help, true), 4);
        }
    } else if (msg.id == kMsgWidget) {
        if (msg.codeX == kEvDeselect && msg.codeY >= kSingle && msg.codeY <= kBack) {
            ui.wm->dialogReturn = msg.codeY;
            exitFlag = true;
        }
    } else if (msg.id == kMsgMouseMove) {
        const int hover = g->FindWidget(msg.mouseX, msg.mouseY);
        if (hover != s.gameTypeHover) {
            redraw = true;
            s.gameTypeHover = hover;
            if (!s.noCdRom) {
                for (int id = kSingle; id <= kBack; ++id) g->GetWidget(id)->SendMessage(kCmdClearStatus, kStHighlighted);
            } else {
                g->GetWidget(kMultiplayer)->SendMessage(kCmdClearStatus, kStHighlighted);
                g->GetWidget(kBack)->SendMessage(kCmdClearStatus, kStHighlighted);
            }
            if (hover != -1) g->GetWidget(hover)->SendMessage(kCmdSetStatus, kStHighlighted);
        }
    }
    if (w.host->VideoNeedsUpdate() || redraw) {
        g->DrawWindow(false, kSingle, kNewLoad);
        ui.wm->UpdateScreen(526, 7, 250, 560);
        ui.wm->UpdateScreen(114, 312, 300, 48);
        w.host->VideoDrawRects();
    }
    if (!exitFlag) return kConsume;
    msg.id = kMsgWidget;
    ui.wm->dialogReturn = msg.codeY;
    msg.codeY = kEvEndDialog;
    msg.codeX = kEvEndDialog;
    return kForward;
}

// creditsWait 0x4edda0 (showCredits draws mainmenu.pcx at 460 first): the staff text scrolls up over a copy of the
// screen at (460, 10), 328 x 580, two pixels each time the background video has a new frame; the legal text appears
// over the last part. A key other than F4 or a button press ends it; it ends by itself when the video stops.
void CreditsWait(MenuWorld& w, const char* staff, const char* legal) {
    Ui& ui = w.UI();
    res::Font* font = ui.GetFont("Credits.fnt");
    if (!font) return;
    font->SetSignedIndex(ui.signedFontIndex);
    bool done = false;
    const int textHeight = font->LineCount(staff, 328) * font->Height();
    int yOffset = 0, startOffset = 580, endOffset = 580;
    Bitmap16 background(328, 580);
    Bitmap16& screen0 = ui.Screen();
    screen0.Draw(460, 10, screen0.Width(), screen0.Height(), background.Map(0, 0), 0, 0, background.Width(),
                 background.Height(), background.Pitch(), true);
    Bitmap16 credits(328, textHeight + font->Height());
    credits.FillRect(0, 0, credits.Width(), credits.Height(), 1);
    {
        res::TextSurface surface{reinterpret_cast<uint8_t*>(credits.Map(0, 0)), credits.Pitch()};
        bool hung = false, notReproduced = false;
        font->DrawBoundedString(staff, surface, 0, 0, credits.Width(), credits.Height(), 284, 5, -1, &hung, &notReproduced);
        if (hung || notReproduced) ++ui.textNotReproduced;
    }
    ui.input->Flush();
    if (w.host->VideoNeedsUpdate()) w.host->VideoDrawRects();
    res::Font* small = ui.GetFont("smalfont.fnt");
    if (small) small->SetSignedIndex(ui.signedFontIndex);
    for (;;) {
        if (!w.host->VideoPlaying()) break;
        ui.host->PollSound();
        ui.host->ProcessWindowsMessage();
        const Message msg = ui.input->GetEvent();
        if (msg.id == kMsgLeftDown || msg.id == kMsgRightDown) break;
        if (msg.id == kMsgKeyDown && msg.codeX != kKeyF4) break;
        if (!w.host->VideoNeedsUpdate()) continue;
        Bitmap16& screen = ui.Screen();
        background.Draw(0, 0, background.Width(), background.Height(), screen.Map(0, 0), 460, 10, screen.Width(),
                        screen.Height(), screen.Pitch(), false);
        if (startOffset) {
            startOffset -= 2;
            credits.Draw(0, 0, 328, 580 - startOffset, screen.Map(0, 0), 460, startOffset + 10, screen.Width(),
                         screen.Height(), screen.Pitch(), true);
        } else if (yOffset < textHeight - 580) {
            yOffset += 2;
            credits.Draw(0, yOffset, 328, 580, screen.Map(0, 0), 460, 10, screen.Width(), screen.Height(), screen.Pitch(), true);
        } else if (endOffset >= 0) {
            endOffset -= 2;
            yOffset += 2;
            credits.Draw(0, yOffset, 328, endOffset, screen.Map(0, 0), 460, 10, screen.Width(), screen.Height(),
                         screen.Pitch(), true);
            if (endOffset < 435 && small) {
                res::TextSurface surface{reinterpret_cast<uint8_t*>(screen.Map(0, 0)), screen.Pitch()};
                bool hung = false, notReproduced = false;
                small->DrawBoundedString(legal, surface, 460, 10, 328, 580, 13, 8, -1, &hung, &notReproduced);
                if (hung || notReproduced) ++ui.textNotReproduced;
            }
        } else {
            done = true;
        }
        ui.wm->UpdateScreen(460, 10, 328, 580);
        w.host->VideoDrawRects();
        if (done) break;
    }
    if (small) ui.Dispose(small);
    ui.Dispose(font);
}

// congratsWait GOG 0x4f3ab0 (see the header).
void CongratsWait(MenuWorld& w, const char* const labels[5], const char* difficulty, const char* rank, int base, int score,
                  int days) {
    Ui& ui = w.UI();
    res::Font* font = ui.GetFont("HiScore.fnt");
    if (font) font->SetSignedIndex(ui.signedFontIndex);
    auto columns = [&] {
        if (!font) return;
        Bitmap16& screen = ui.Screen();
        res::TextSurface surface{reinterpret_cast<uint8_t*>(screen.Map(0, 0)), screen.Pitch()};
        for (int i = 0; i < 5; ++i) {
            const int x = i * 160;
            bool hung = false, notReproduced = false;
            font->DrawBoundedString(labels[i] ? labels[i] : "", surface, x, 450, 160, 100, 281, 5, -1, &hung,
                                    &notReproduced);
            std::string value;
            switch (i) {
            case 0: value = std::to_string(days); break;  // sprintf("%d")
            case 1: value = std::to_string(base); break;
            case 2: value = difficulty ? difficulty : ""; break;  // strcpy(temp, g_difficulty[...])
            case 3: value = std::to_string(score); break;
            default: value = rank ? rank : ""; break;
            }
            font->DrawBoundedString(value.c_str(), surface, x, 540, 160, 50, 281, 5, -1, &hung, &notReproduced);
            if (hung || notReproduced) ++ui.textNotReproduced;
        }
    };
    ui.input->Flush();
    w.host->VideoDrawCurrentFrame();
    columns();
    ui.wm->UpdateScreen(0, 0, 800, 600);
    while (w.host->VideoPlaying()) {
        ui.host->PollSound();
        ui.host->ProcessWindowsMessage();
        const Message msg = ui.input->GetEvent();
        if (msg.id == kMsgLeftDown || msg.id == kMsgLeftUp || msg.id == kMsgRightDown || msg.id == kMsgRightUp) break;
        if (msg.id == kMsgKeyDown && msg.codeX != kKeyF4) break;
        if (w.host->VideoNeedsUpdate()) {
            columns();
            w.host->VideoDrawRects();
        }
    }
    if (font) ui.Dispose(font);
}

// playFramedVideo GOG 0x4ee1b0 (see the header).
bool PlayFramedVideo(MenuWorld& w, int videoId, const char* frameName, bool firstTimeThrough) {
    Ui& ui = w.UI();
    res::Pcx16Resource* frame = ui.GetBitmap16(frameName);  // ResourceManager::GetBitmap16 GOG 0x55afd0
    if (!frame) return false;
    w.Screens().VideoOpen(videoId, 80, 187, 0, 0, 0, 0, 1);  // videoOpen GOG 0x597570
    {
        // Bitmap16Bit::Draw(0, 0, w, h, screen, 0, 0, false) GOG 0x44e2b0
        Bitmap16 src;
        src.Reference(frame->width, frame->height, frame->width * 2, frame->pixels.empty() ? nullptr : frame->pixels.data());
        src.Draw(0, 0, frame->width, frame->height, ui.Screen(), 0, 0, false);
    }
    w.host->VideoNextFrame();             // videoNextFrame GOG 0x5976e0
    ui.input->Flush();                    // inputManager::flush GOG 0x4ec570
    ui.wm->UpdateScreen(0, 0, 800, 600);  // heroWindowManager::updateScreen GOG 0x602bd0
    while (w.host->VideoPlaying()) {      // videoPlaying GOG 0x597990
        ui.host->ProcessWindowsMessage();  // process1WindowsMessage GOG 0x4f7fb0
        const Message msg = ui.input->GetEvent();  // inputManager::getEvent GOG 0x4ec590
        const bool press = (msg.id == kMsgKeyDown && msg.codeX != kKeyF4) || msg.id == kMsgLeftDown || msg.id == kMsgRightDown;
        if (press && !firstTimeThrough) break;
        if (w.host->VideoNeedsUpdate()) w.host->VideoDrawRects();  // videoNeedsUpdate GOG 0x597930, videoDrawRects GOG 0x5979d0
    }
    w.Screens().VideoClose();  // videoClose GOG 0x5975f0
    ui.Dispose(frame);         // resource::dispose
    return true;
}

// lostGame GOG 0x4ee2b0's wait (see the header).
bool LostGameWait(MenuWorld& w, bool firstTimeThrough) {
    Ui& ui = w.UI();
    ui.input->Flush();
    if (w.host->VideoNeedsUpdate()) w.host->VideoDrawRects();
    while (w.host->VideoPlaying()) {
        ui.host->ProcessWindowsMessage();
        const Message msg = ui.input->GetEvent();
        const bool press = (msg.id == kMsgKeyDown && msg.codeX != kKeyF4) || msg.id == kMsgLeftDown || msg.id == kMsgRightDown;
        if (press && !firstTimeThrough) return true;
        if (w.host->VideoNeedsUpdate()) w.host->VideoDrawRects();
    }
    return false;
}

}  // namespace h3::ui::menu
