#include "h3/ui/menu/main_menu.h"

#include <algorithm>
#include <cstdio>
#include <iterator>
#include <memory>
#include <string>

#include "h3/content/text.h"
#include "h3/mod/options.h"
#include "h3/ui/menu/menu_art.h"
#include "h3/ui/menu/menu_system_options.h"
#include "h3/ui/mods/mods_widgets.h"
#include "h3/ui/normal_dialog.h"
#include "h3/ui/screens/sodsp_options_window.h"
#include "h3/ui/sprite.h"

namespace h3::ui::menu {

namespace {
constexpr int kHintDialog = 4;  // Dialog's kind for a right click: no button
constexpr int kHalf = 2;
// genrltxt.txt lines.
constexpr int kTextQuit = 70, kTextCdRequired = 107, kTextLowDisk = 708, kTextWrongCd = 730, kTextArmageddonsBlade = 746,
              kTextShadowOfDeath = 747, kTextRestorationOfErathia = 763;
// Help.txt blocks: g_mainMenuHelp, g_newGameHelp.
constexpr int kHelpMainMenu = 0, kHelpNewGame = 1;
constexpr uint32_t kLowDiskSpace = 5 * 1024 * 1024;
// The keys of the mod version's entries: O, G, M (the original's are the English names' first letters too).
constexpr int kKeyOptions = 24, kKeyGraphics = 34, kKeyMods = 50, kKeyCredits = 46, kKeyBack = 1;
constexpr const char* kScoresImage = "mmenuhs.def";
constexpr const char* kCreditsImage = "mmenucr.def";
constexpr const char* kBackImage = "gtback.def";
constexpr const char* kMenuBackground = "GamSelBk.pcx";

using ButtonRect = MenuRect;
// Reference: the GOG exe's values (homm3-decomp's initializer has the ENG SoD exe's; its exit plate says 576).
// Russian: the Russian exe's tables (RUS 0x63ef18, 0x63d690, 0x63abd0), each rectangle its picture's size in the
// Russian H3sprite.lod; the numbers HD Mod writes into the English exe from _HD3_Data\Compability\#sod_ru\Pack.ini
// (_HD3_.dll 0x10072080) are the same. The Russian exe has no Restoration of Erathia plate: its place is HD's.
// MegaPack: SUPER_RUS.DLL 0x100013db.
constexpr MenuPlaces kPlaces[kMenuLayouts] = {
    {{{540, 5, 207, 121}, {520, 114, 226, 120}, {520, 224, 239, 106}, {520, 334, 173, 110}, {586, 464, 114, 102}},
     {{545, 4, 209, 123}, {568, 120, 162, 120}, {541, 233, 211, 131}, {545, 358, 205, 108}, {582, 464, 127, 107}},
     {114, 312, 300, 48},
     {534, 8, 201, 119}, {486, 242, 305, 119}, {494, 116, 287, 130}, {554, 358, 169, 110}, {582, 464, 126, 108}},
    {{{525, 13, 219, 117}, {534, 136, 196, 111}, {560, 255, 156, 105}, {541, 361, 192, 112}, {569, 471, 125, 90}},
     {{521, 15, 228, 117}, {500, 136, 264, 114}, {519, 247, 211, 114}, {530, 362, 199, 106}, {568, 466, 117, 92}},
     {118, 310, 291, 55},
     {500, 21, 243, 117}, {486, 242, 305, 119}, {519, 119, 269, 123}, {529, 319, 210, 118}, {559, 451, 150, 102}},
    {{{594, 6, 133, 125}, {561, 130, 204, 123}, {576, 259, 173, 107}, {554, 364, 215, 120}, {593, 488, 139, 107}},
     {{549, 6, 225, 124}, {538, 124, 250, 118}, {560, 238, 205, 134}, {565, 381, 195, 107}, {596, 488, 132, 107}},
     {77, 312, 304, 41},
     {567, 8, 192, 116}, {531, 232, 263, 161}, {529, 119, 269, 123}, {580, 379, 165, 106}, {596, 488, 132, 107}}};
// mainMenuHandler's screen update of the buttons' column: GOG 0x4fbaf4 (520, 4, 250, 567), RUS 0x4fbea4 (480, 4, 300,
// 567).
constexpr ButtonRect kMainMenuUpdate = {520, 4, 250, 567}, kMainMenuUpdateRus = {480, 4, 300, 567};
constexpr ButtonRect kHdUpdate = {HdMenuColumn::kX, HdMenuColumn::kY, HdMenuColumn::kW, HdMenuColumn::kH};
struct MenuButton {
    const char* image;
    int hotkey;
};
constexpr MenuButton kMainMenuButtons[5] = {
    {"mmenung.def", 49}, {"mmenulg.def", 38}, {"mmenuhs.def", 35}, {"mmenucr.def", 46}, {"mmenuqt.def", 1}};
// The new/load picture: GOG 0x4d55d3, RUS 0x4d5543. The handler's screen
// update of the buttons: GOG 0x4d5add (526, 7, 250, 560), RUS 0x4d5a4d (480, 7, 280, 560); its update of the picture
// is (114, 312, 300, 48) in both.
constexpr ButtonRect kGameTypeUpdate = {526, 7, 250, 560}, kGameTypeUpdateRus = {480, 7, 280, 560};
// g_gameTypeBackgrounds 0x6780e8.
constexpr const char* kGameTypeBackgrounds[2] = {"newgame.pcx", "loadgame.pcx"};

MainMenu* g_mainMenu = nullptr;            // 0x699660
const RegisterWindowGlobal kRegister_g_mainMenu(&g_mainMenu);
OptionsMenu* g_optionsMenu = nullptr;  // not the original's
const RegisterWindowGlobal kRegister_g_optionsMenu(&g_optionsMenu);
GameTypeWindow* g_gameTypeWindow = nullptr;  // 0x6972d8
const RegisterWindowGlobal kRegister_g_gameTypeWindow(&g_gameTypeWindow);

bool Russian(const MenuWorld& w) { return w.state->layout == MenuLayout::Russian; }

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

// The mod version's entries: ours, and the original's at other places.
class OwnEntries {
public:
    OwnEntries(Window& window, MenuWorld& w) : window_(window), w_(w), ui_(w.UI()) {
        back_ = ui_.GetBitmap16(kMenuBackground);
        if (back_)
            art_ = std::make_unique<MenuArt>(ui_, *back_, [&w](const std::string& text, int size, int spacing, LetterMask& out) {
                return w.host->Letters(text, size, spacing, out);
            });
    }
    ~OwnEntries() {
        art_.reset();
        if (back_) ui_.Dispose(back_);
    }
    void Entry(int id, Emblem emblem, const char* label, int hotkey, int cx, int cy) {
        MenuRect at{};
        ArtFrames frames = art_ ? art_->Entry(emblem, content::CoreText(label), cx, cy, at) : ArtFrames{};
        if (frames) {
            window_.Own(std::make_unique<ArtButton>(ui_, at, id, std::move(frames), hotkey));
            return;
        }
        // Without the skills' pictures or a font: the name on a plain button.
        constexpr int kW = 120, kH = 24;
        window_.Own(std::make_unique<mods::LeatherButton>(ui_, cx - kW / kHalf, cy - kH / kHalf, kW, kH, id, content::CoreGameText(label).c_str(), hotkey));
    }
    // `from`: the rectangle the picture was drawn for; its middle goes to (cx, cy).
    void Moved(int id, const char* image, const MenuRect& from, int hotkey, int cx, int cy) {
        const MenuRect at = {cx - from.w / 2, cy - from.h / 2, from.w, from.h};
        ArtFrames frames = art_ ? art_->Moved(image, from.x, from.y, at.x, at.y) : ArtFrames{};
        if (frames) window_.Own(std::make_unique<ArtButton>(ui_, at, id, std::move(frames), hotkey));
        else window_.Own(std::make_unique<Button>(ui_, at.x, at.y, at.w, at.h, id, image, 0, 1, false, hotkey, kButtonStyle));
    }
    void Title(int id, const char* label, const MenuRect& at) {
        // The original's titles have a light halo, the MegaPack's a dark shadow.
        const bool halo = w_.state->layout != MenuLayout::MegaPack;
        ArtFrames frames = art_ ? art_->Title(content::CoreText(label), at, halo) : ArtFrames{};
        if (frames) window_.Own(std::make_unique<ArtPicture>(ui_, at, id, std::move(frames)));
    }

private:
    Window& window_;
    MenuWorld& w_;
    Ui& ui_;
    res::Pcx16Resource* back_ = nullptr;
    std::unique_ptr<MenuArt> art_;
};
int MiddleX(const MenuRect& r) { return r.x + r.w / kHalf; }
int MiddleY(const MenuRect& r) { return r.y + r.h / kHalf; }
}  // namespace

const MenuPlaces& PlacesOf(MenuLayout layout) { return kPlaces[size_t(layout)]; }

MenuLayout DetectMenuLayout(Ui& ui) {
    if (mod::Current().superRus) return MenuLayout::MegaPack;
    bool russian = true;
    for (size_t i = 0; i < std::size(kMainMenuButtons); ++i) {
        res::Def* def = ui.GetSprite(kMainMenuButtons[i].image);
        const ButtonRect& r = PlacesOf(MenuLayout::Russian).mainMenu[i];
        if (!def || int(def->width) != r.w || int(def->height) != r.h) russian = false;
        if (def) ui.Dispose(def);
    }
    return russian ? MenuLayout::Russian : MenuLayout::Reference;
}

// TMainMenu::TMainMenu GOG 0x4fb2a0.
MainMenu::MainMenu(MenuWorld& w) : Window(*w.screens->ui, 0, 0, 800, 600, 0), world(w) {
    hdLook = kHdMenu;
    g_mainMenu = this;
    showCdMessage = w.state->noCdRom && !w.state->cdMessageShown;
    const ButtonRect* rects = PlacesOf(w.state->layout).mainMenu;
    for (int i = 0; i < 5; ++i) {
        const ButtonRect& r = rects[i];
        if (w.state->optionsEntry && (kNewGame + i == kHighScore || kNewGame + i == kCredits)) continue;
        Own(std::make_unique<Button>(ui, r.x, r.y, r.w, r.h, kNewGame + i, kMainMenuButtons[i].image, 0, 1, false,
                                     kMainMenuButtons[i].hotkey, kButtonStyle));
    }
    if (w.state->optionsEntry) {
        constexpr int kScores = kHighScore - kNewGame, kCredit = kCredits - kNewGame;
        const ButtonRect &third = rects[kScores], &fourth = rects[kCredit];
        OwnEntries own(*this, w);
        own.Entry(kOptions, Emblem::Target, "menu.options", kKeyOptions, MiddleX(third), MiddleY(third));
        own.Moved(kHighScore, kScoresImage, third, kMainMenuButtons[kScores].hotkey, MiddleX(fourth), MiddleY(fourth));
    }
    for (Widget* wd : widgets) AddWidget(wd, -1);
    if (w.state->lobbyLaunched) {
        // The lobby's host: the high scores and credits hidden (widget::hide: their active and drawn bits cleared).
        if (w.state->dplayIsHost) {
            GetWidget(kHighScore)->SendMessage(kCmdClearStatus, kStActive | kStDrawn);
            if (Widget* credits = GetWidget(kCredits)) credits->SendMessage(kCmdClearStatus, kStActive | kStDrawn);
        }
        // host: Time - GameTime::get GOG 0x4f82e0 (Ui::Time: the app's clock)
        w.state->lastDiskSpaceCheck = ui.Time();  // GameTime::get 0x4f82e0
    }
}

// TMainMenu::~TMainMenu GOG 0x4fb660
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
    screens::SodSpOptionsKey(w.Screens(), msg, kMsgKeyUp);
    SystemOptionsHook(w, msg);
    bool updatePlease = false, hoverChanged = false;
    if (s.checkDiskSpace) {
        // host: AvailableDiskSpace - getAvailableDiskSpace GOG 0x50c7a0 (the free bytes of the game's drive)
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
        // Inlined here: formatString GOG 0x50c600 (Format's snprintf of the CD messages).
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
    if (s.optionsEntry && !updatePlease && w.host->PictureIdle()) {
        ui.wm->dialogReturn = kRebuildScreen;
        msg.id = kMsgWidget;
        msg.codeY = kEvEndDialog;
        msg.codeX = kEvEndDialog;
        return kForward;
    }

    if (msg.qualifier & kModRight) {
        if (msg.codeX == kEvSelect || msg.codeX == kEvRightSelect) {
            const int help = msg.codeY >= kNewGame && msg.codeY <= kQuit ? msg.codeY - kNewGame : -1;
            if (help >= 0 && !s.lobbyLaunched)
                Dialog(w, screens::HelpText(w.screens->db->texts, kHelpMainMenu, help, true), 4);
            else if (msg.codeY == kOptions && s.optionsEntry && !s.lobbyLaunched)
                Dialog(w, content::CoreGameText("menu.options.help").c_str(), kHintDialog);
        }
    } else if (msg.id == kMsgWidget && msg.codeY == kOptions && s.optionsEntry) {
        if (msg.codeX != kEvDeselect) return kConsume;
        updatePlease = true;
        ui.wm->dialogReturn = kOptions;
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
            if (s.optionsEntry) m->GetWidget(kOptions)->SendMessage(kCmdClearStatus, kStHighlighted);
            if (hover != -1) m->GetWidget(hover)->SendMessage(kCmdSetStatus, kStHighlighted);
        }
    }
    if (w.host->VideoNeedsUpdate() || hoverChanged) {
        m->DrawWindow(false, kNewGame, kQuit);
        if (s.optionsEntry) m->DrawWindow(false, kOptions, kOptions);
        const ButtonRect& u = ui.hd ? kHdUpdate : Russian(w) ? kMainMenuUpdateRus : kMainMenuUpdate;
        ui.wm->UpdateScreen(u.x, u.y, u.w, u.h);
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

// TGameTypeWindow::TGameTypeWindow GOG 0x4d54c0
GameTypeWindow::GameTypeWindow(MenuWorld& w, bool loadGameMode) : Window(*w.screens->ui, 0, 0, 800, 600, 0), world(w) {
    g_gameTypeWindow = this;
    hdLook = kHdMenu;
    w.state->isTutorial = false;
    const MenuPlaces& places = PlacesOf(w.state->layout);
    const ButtonRect& picture = places.newLoad;
    Own(std::make_unique<BitmapBorder16>(ui, picture.x, picture.y, picture.w, picture.h, kNewLoad,
                                         kGameTypeBackgrounds[loadGameMode ? 1 : 0], kPictureBorder));
    const ButtonRect* rects = places.gameType;
    const ButtonRect &single = rects[0], &multi = rects[1], &campaign = rects[2], &tutorial = rects[3], &back = rects[4];
    if (!w.state->noCdRom) {
        Own(std::make_unique<Button>(ui, single.x, single.y, single.w, single.h, kSingle, "gtsingl.def", 0, 1, false, 31, kButtonStyle));
        Own(std::make_unique<Button>(ui, campaign.x, campaign.y, campaign.w, campaign.h, kCampaign, "gtcampn.def", 0, 1,
                                     false, 46, kButtonStyle));
        Own(std::make_unique<Button>(ui, tutorial.x, tutorial.y, tutorial.w, tutorial.h, kTutorial, "gttutor.def", 0, 1,
                                     false, 20, kButtonStyle));
    }
    Own(std::make_unique<Button>(ui, multi.x, multi.y, multi.w, multi.h, kMultiplayer, "gtmulti.def", 0, 1, false, 50, kButtonStyle));
    Own(std::make_unique<Button>(ui, back.x, back.y, back.w, back.h, kBack, "gtback.def", 0, 1, false, 1, kButtonStyle));
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

// TGameTypeWindow::~TGameTypeWindow GOG 0x4d5890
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
    if (mod::SodSpLoaded() && msg.id == kMsgWidget && msg.codeX == kEvDeselect && msg.codeY == kMultiplayer) {
        // SoD_SP is for one player (0x4d5b50 -> 0x10015180): a message in the multiplayer window's place.
        Dialog(w, content::CoreGameText("sodsp.multiplayerOff").c_str(), 1);
        return kConsume;
    }
    screens::SodSpOptionsKey(w.Screens(), msg, kMsgKeyUp);
    SystemOptionsHook(w, msg);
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
        const ButtonRect& u = ui.hd ? kHdUpdate : Russian(w) ? kGameTypeUpdateRus : kGameTypeUpdate;
        ui.wm->UpdateScreen(u.x, u.y, u.w, u.h);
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

OptionsMenu::OptionsMenu(MenuWorld& w) : Window(*w.screens->ui, 0, 0, ScreenLayout::kBaseW, ScreenLayout::kBaseH, 0), world(w) {
    hdLook = kHdMenu;
    g_optionsMenu = this;
    const MenuPlaces& places = PlacesOf(w.state->layout);
    const ButtonRect &first = places.mainMenu[0], &back = places.gameType[MenuPlaces::kButtons - 1];
    const ButtonRect& credits = places.mainMenu[MainMenu::kCredits - MainMenu::kNewGame];
    // Between the main menu's first place and the way back, evenly.
    const int middle = MiddleX(back), top = MiddleY(first), step = (MiddleY(back) - top) / (kBack - kGraphics);
    OwnEntries own(*this, w);
    own.Title(kTitle, "menu.options", places.newLoad);
    own.Entry(kGraphics, Emblem::Spyglass, "menu.graphics", kKeyGraphics, middle, top);
    own.Entry(kMods, Emblem::Books, "menu.mods", kKeyMods, middle, top + step);
    own.Moved(kCredits, kCreditsImage, credits, kKeyCredits, middle, top + step + step);
    Own(std::make_unique<Button>(ui, back.x, back.y, back.w, back.h, kBack, kBackImage, 0, 1, false, kKeyBack, kButtonStyle));
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

OptionsMenu::~OptionsMenu() {
    DeleteWidgets();
    g_optionsMenu = nullptr;
}

void OptionsMenu::DoModal(bool) {
    world.Screens().StartMusic("MainMenu");
    ui.wm->DoDialog(this, &OptionsMenu::OptionsHandler, 0);
}

bool OptionsMenu::LightUnder(int mouseX, int mouseY) {
    const int hover = FindWidget(mouseX, mouseY);
    if (hover == hover_) return false;
    hover_ = hover;
    for (int id = kGraphics; id <= kBack; ++id) GetWidget(id)->SendMessage(kCmdClearStatus, kStHighlighted);
    if (hover >= kGraphics && hover <= kBack) GetWidget(hover)->SendMessage(kCmdSetStatus, kStHighlighted);
    return true;
}

int OptionsMenu::OptionsHandler(Message& msg) {
    OptionsMenu* o = g_optionsMenu;
    MenuWorld& w = o->world;
    MenuState& s = *w.state;
    Ui& ui = o->ui;
    const auto end = [&](int command) {
        ui.wm->dialogReturn = command;
        msg.id = kMsgWidget;
        msg.codeY = kEvEndDialog;
        msg.codeX = kEvEndDialog;
        return kForward;
    };
    screens::SodSpOptionsKey(w.Screens(), msg, kMsgKeyUp);
    SystemOptionsHook(w, msg);
    bool redraw = false;
    ui.host->PollSound();
    if (w.host->PictureIdle()) return end(MainMenu::kRebuildScreen);
    const bool own = msg.codeY >= kGraphics && msg.codeY <= kBack;
    if (msg.qualifier & kModRight) {
        if ((msg.codeX == kEvSelect || msg.codeX == kEvRightSelect) && own) {
            constexpr int kHelpBack = 4;
            const auto& texts = w.screens->db->texts;
            if (msg.codeY == kCredits) Dialog(w, screens::HelpText(texts, kHelpMainMenu, MainMenu::kCredits - MainMenu::kNewGame, true), kHintDialog);
            else if (msg.codeY == kBack) Dialog(w, screens::HelpText(texts, kHelpNewGame, kHelpBack, true), kHintDialog);
            else Dialog(w, content::CoreGameText(msg.codeY == kMods ? "menu.mods.help" : "menu.graphics.help").c_str(), kHintDialog);
        }
    } else if (msg.id == kMsgWidget) {
        if (msg.codeX != kEvDeselect || !own) return kConsume;
        if (msg.codeY == kCredits || msg.codeY == kBack) return end(msg.codeY);
        // The menu's video paused around the window, as the original pauses it around its own modal window over the
        // menu (the quit question): the Smacker player decodes each frame straight into the screen buffer from the
        // message pump (videoNextFrame), which the window's modal loop keeps running (re/tasks/mods-window-bleed.md).
        w.Screens().VideoPause();
        if (msg.codeY == kMods) w.host->OpenMods();
        else w.host->OpenGraphics();
        w.Screens().VideoResume();
        int mouseX = 0, mouseY = 0;  // what is lit is under the pointer now, not where the click was
        ui.host->MouseCoords(mouseX, mouseY);
        o->LightUnder(mouseX, mouseY);
        o->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        return kConsume;
    } else if (msg.id == kMsgMouseMove) {
        redraw = o->LightUnder(msg.mouseX, msg.mouseY);
    }
    if (w.host->VideoNeedsUpdate() || redraw) {
        o->DrawWindow(false, kGraphics, kTitle);
        const ButtonRect &u = kHdUpdate, &title = PlacesOf(s.layout).newLoad;
        ui.wm->UpdateScreen(u.x, u.y, u.w, u.h);
        ui.wm->UpdateScreen(title.x, title.y, title.w, title.h);
        w.host->VideoDrawRects();
    }
    return kConsume;
}

// creditsWait 0x4edda0 (showCredits draws mainmenu.pcx at 460 first): the staff text scrolls up over a copy of the
// screen at (460, 10), 328 x 580, two pixels each time the background video has a new frame; the legal text appears
// over the last part. A key other than F4 or a button press ends it; it ends by itself when the video stops.
void CreditsWait(MenuWorld& w, const char* staff, const char* legal) {
    // not ported: shutDown GOG 0x4f3690 - only in the inlined memError, when new Bitmap16Bit fails (an allocation failure)
    Ui& ui = w.UI();
    res::Font* font = ui.GetFont("Credits.fnt");
    if (!font) return;
    font->SetSignedIndex(ui.signedFontIndex);
    bool done = false;
    constexpr int kCreditsX = 460, kCreditsY = 10, kCreditsW = 328, kCreditsH = 580, kCreditsStep = 2;
    const int textHeight = font->LineCount(staff, kCreditsW) * font->Height();
    int yOffset = 0, startOffset = kCreditsH, endOffset = kCreditsH;
    Bitmap16 background(kCreditsW, kCreditsH);
    Bitmap16& screen0 = ui.Screen();
    screen0.Draw(kCreditsX, kCreditsY, screen0.Width(), screen0.Height(), background, 0, 0, true);
    Bitmap16 credits(kCreditsW, textHeight + font->Height());
    credits.FillRect(0, 0, credits.Width(), credits.Height(), 1);
    {
        const res::TextSurface surface = credits.Text();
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
        background.Draw(0, 0, background.Width(), background.Height(), screen, kCreditsX, kCreditsY, false);
        if (startOffset) {
            startOffset -= kCreditsStep;
            credits.Draw(0, 0, kCreditsW, kCreditsH - startOffset, screen, kCreditsX, startOffset + kCreditsY, true);
        } else if (yOffset < textHeight - kCreditsH) {
            yOffset += kCreditsStep;
            credits.Draw(0, yOffset, kCreditsW, kCreditsH, screen, kCreditsX, kCreditsY, true);
        } else if (endOffset >= 0) {
            endOffset -= kCreditsStep;
            yOffset += kCreditsStep;
            credits.Draw(0, yOffset, kCreditsW, endOffset, screen, kCreditsX, kCreditsY, true);
            if (endOffset < 435 && small) {
                // HD moves the scrolling text to the centred 800x600 but not this one: it stays at the surface's own
                // (460, 10), and what of it lies in the updated rectangle shows.
                const res::TextSurface surface = ui.hd && ui.wm->Full() ? ui.wm->Full()->Text() : screen.Text();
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
        const res::TextSurface surface = screen.Text();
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
        DrawPcx16(*frame, frame->width, frame->height, ui.Screen(), 0, 0);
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
