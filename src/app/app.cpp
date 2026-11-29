#include "app/app.h"
#include "app/control/game_control.h"
#include "app/av.h"
#include "app/net.h"
#include "app/gpu_output.h"

#include "h3/game/game_unsaved.h"
#include "h3/mod/mod_capi.h"
#include "h3/ui/screens/recruit_window.h"
#include "h3/ui/screens/buy_build.h"

#include "app/win.h"
#include <io.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>

#include "h3/adv/recorded_dialog.h"
#include "h3/ui/screens/blacksmith.h"
#include "h3/map/h3m_io.h"
#include "h3/ui/advmap/mouse_manager.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/split_window.h"
#include "h3/ui/screens/skeleton_window.h"
#include "h3/ui/screens/view_army.h"
#include "app/texts.h"
#include "h3/content/text.h"

namespace app {

namespace {
App* g_app = nullptr;
const h3::ui::RegisterWindowGlobal kRegisterApp(&g_app);
using h3::game::TextFileId;
constexpr uint32_t kMouseHotSpotsGog = 0x67ff50;  // g_mouseHotSpots: 5 sets of 144 points
constexpr uint32_t kMouseHotSpotsEng = 0x67ffa0;  // the same table in the ENG HD exe (found by its bytes)

const char* Line(const h3::game::GameTexts& t, TextFileId id, int line) {
    const h3::game::TextFileSlot& s = t.File(id);
    if (line < 0 || size_t(line) >= s.lines.size() || !s.lines[size_t(line)]) return "";
    return s.lines[size_t(line)];
}
}  // namespace

App& TheApp() { return *g_app; }
App* CurrentApp() { return g_app; }
void SetCurrentApp(App* app) { g_app = app; }

App::App(Options o) : opt(std::move(o)), startupHost(opt.gameDir) {
    g_app = this;
    if (!opt.logFile.empty()) logFile_ = std::fopen(opt.logFile.c_str(), "w");
    platform.log = [this](const std::string& s) { Log(s); };
    platform.headless = opt.headless;
}

App::~App() {
    CloseMenuBar();
    av.reset();  // soundManager::close before the resources it plays go
    ReleaseNet(*this);
    ReleaseNewMapTexts();
    wm.reset();
    if (logFile_) std::fclose(logFile_);
    g_app = nullptr;
}

void App::Log(const std::string& line) {
    std::fprintf(stderr, "%s\n", line.c_str());
    if (logFile_) {
        std::fprintf(logFile_, "%s\n", line.c_str());
        std::fflush(logFile_);
    }
}

void App::Stub(const std::string& what) {
    for (auto& s : stubs)
        if (s.first == what) {
            ++s.second;
            return;
        }
    stubs.push_back({what, 1});
    Log("stub: " + what);
}

int App::Run() {
    InitTexts(opt.gameDir, opt.userDir + "/h3_game.ini", [this](const std::string& line) { Log(line); });
    Log("texts: language " + h3::content::Texts().Language() + " (game " + h3::content::Texts().GameLanguage() + ")");
    if (!opt.headless) {
        std::vector<std::string> warnings;
        platform.output = ResolveOutputSettings(ReadOutputIni(opt.userDir + "/h3_game.ini"), opt.output, warnings);
        for (const std::string& w : warnings) Log(w);
    }
    if (!platform.Create("Heroes of Might and Magic III (h3_game)", opt.scale, !opt.hidden)) {
        Log("cannot create the window");
        return 1;
    }
    // The menus are the exe's resources (initVars' LoadMenuA): the exe loaded as a data file on a visible window.
    if (!opt.headless) {
        exeModule = LoadLibraryExA(opt.exePath.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
        if (exeModule)
            startupHost.loadMenu = [this](int id) {
                return uint32_t(uintptr_t(LoadMenuA(static_cast<HMODULE>(exeModule), MAKEINTRESOURCEA(id))));
            };
    }
    if (!data.Load(opt.gameDir, opt.exePath, opt.commandLine.c_str(), startupHost)) {
        Log("startup failed: " + data.error);
        return 1;
    }
    OpenMenuBar();
    Log("earlySetup done: " + std::to_string(data.early.library.size()) + " object types, exe " + data.exePath +
        (data.gog ? " (GOG)" : " (ENG HD)"));

    // The pointer's hot spots (the exe's table in either layout; without it every pointer's hot spot was its corner).
    hotSpots.assign(5 * 144, {0, 0});
    if (const uint8_t* p = data.exe.At(data.gog ? kMouseHotSpotsGog : kMouseHotSpotsEng, 5 * 144 * 8))
        std::memcpy(hotSpots.data(), p, 5 * 144 * 8);

    // initMainClasses' window and input managers over our screen.
    ui.host = this;
    ui.res = &data.rc;
    ui.blend = h3::res::BlendMasks::FromFormat(h3::res::PixelFormat::Rgb565());
    ui.systemPalette = &data.systemPalette;
    ui.playerPalette = &data.playerPalette;
    ui.playerPalette24 = &data.playerPalette24;
    ui.rng = &state.game.rng;
    // The installed texts are Russian: the unsigned margin index (HD.SoD's fix of the English exe's font reader).
    ui.signedFontIndex = false;
    input = std::make_unique<h3::ui::InputManager>(*this);
    input->Open(1);
    ui.input = input.get();
    platform.input = input.get();
    wm = std::make_unique<h3::ui::WindowManager>(ui);
    ui.wm = wm.get();
    wm->Open(-1, Platform::kWidth, Platform::kHeight, Platform::kWidth * 2, platform.Pixels());
    platform.windowManagerOpen = [this] { return wm && wm->status == 1; };
    platform.closeQuestion = [this] { return CloseQuestion(); };

    // The screens' and menus' worlds.
    world.ui = &ui;
    world.host = this;
    world.game = &state.game;
    world.db = &data.early.db;
    world.townConstants = &data.townConstants;
    world.heroTables = &data.heroTables;
    world.combatConstants = &data.combatConstants;
    world.attackConstants = &data.attackConstants;
    world.buildingMasks = &data.buildingMasks;
    world.levelConstants = &data.levelConstants;
    menuWorld.screens = &world;
    menuWorld.host = this;
    menuWorld.state = &menuState;
    menuState.noCdRom = false;
    menuState.cdDriveNumber = data.early.cdDrive;
    // The mod version's Mods window (app/mods.cpp): its buttons only in a game with a window, never in the headless
    // stands (the end-to-end tests compare the screens with the original's).
    menuState.modsButton = !opt.headless;
    LoadMods();
    lobbyWorld.menu = &menuWorld;
    lobbyWorld.exe = &data.exe;
    lobbyWorld.host = this;
    lobbyWorld.lobby = &lobby;
    lobbyWorld.heroTables = &data.heroTables;
    for (size_t p = 0; p < 8; ++p) lobbyWorld.playerRecords[p] = &state.rest.players[p].raw;
    lobby.networkDefaultName = "Player";
    if (!opt.mapFile.empty()) lobby.mapFileName = opt.mapFile;
    LoadHighScores();
    // The town name pools (0x6971f0) as the game's static initializers leave them.
    for (h3::game::NameIndex& v : state.game.townNamePools) v = h3::game::MakeNameIndex(0, 15);

    smallFont = ui.GetFont("smalfont.fnt");
    mediumFont = ui.GetFont("medfont.fnt");

    if (!opt.headless) {
        // h3_game's registry lives in memory: a start is the original's first run only when asked (av.h).
        if (!opt.firstRun) data.early.startup.prefs.firstTimeThrough = 0;
        // WinMain's soundManager::open(-1) after the fonts: the playback host over the game folder's DLLs.
        if (!opt.noSound && (!opt.hidden || opt.sound)) {
            av = std::make_unique<Av>(*this);
            av->mute = opt.mute || opt.hidden;  // an unattended check is never heard
            const bool on = av->Start();
            Log(std::string("sound and video: ") + (on ? "" : "off; ") + av->report);
            if (!on) av.reset();
        }
        // A later start keeps what the first run's Bink speed test decided; with the game's archives that is Bink (the
        // test video "Testing" is not in them: its empty summary passes the original's comparisons).
        if (av && !opt.firstRun) data.early.startup.prefs.config.binkVideo = 1;
        ui.clickSample = av && data.early.clickSample;  // button::s_clickSample
    }

    if (!opt.scriptFile.empty()) {
        FILE* f = std::fopen(opt.scriptFile.c_str(), "r");
        if (!f) {
            Log("cannot read the script " + opt.scriptFile);
            return 1;
        }
        char line[512];
        while (std::fgets(line, sizeof line, f)) {
            char cmd[32] = {};
            ScriptStep s;
            char rest[480] = {};
            if (std::sscanf(line, "%31s %479[^\r\n]", cmd, rest) < 1 || cmd[0] == '#') continue;
            const std::string c = cmd;
            if (c == "wait") s.kind = ScriptStep::kWait, s.ms = std::atoi(rest);
            else if (c == "click") s.kind = ScriptStep::kClick, std::sscanf(rest, "%d %d", &s.x, &s.y);
            else if (c == "rclick") s.kind = ScriptStep::kRightClick, std::sscanf(rest, "%d %d", &s.x, &s.y);
            else if (c == "rdown") s.kind = ScriptStep::kRightDown, std::sscanf(rest, "%d %d", &s.x, &s.y);
            else if (c == "rup") s.kind = ScriptStep::kRightUp, std::sscanf(rest, "%d %d", &s.x, &s.y);
            else if (c == "move") s.kind = ScriptStep::kMove, std::sscanf(rest, "%d %d", &s.x, &s.y);
            else if (c == "key") s.kind = ScriptStep::kKey, s.x = int(std::strtol(rest, nullptr, 0));
            else if (c == "shot") s.kind = ScriptStep::kShot, s.text = rest;
            else if (c == "log") s.kind = ScriptStep::kLog, s.text = rest;
            else if (c == "quit") s.kind = ScriptStep::kQuit;
            else if (c == "menu") s.kind = ScriptStep::kMenu, s.x = int(std::strtol(rest, nullptr, 0));
            else continue;
            platform.script.push_back(s);
        }
        std::fclose(f);
    }

    if (!opt.controlPipe.empty()) {
        controlApi = std::make_unique<control::GameControl>(*this);
        std::string error;
        if (!controlApi->Start(opt.controlPipe, &error)) {
            Log("the control API: " + error);
            controlApi.reset();
            return 1;
        }
        Log("the control API serves " + control::PipePath(opt.controlPipe));
        platform.onPump = [this] { controlApi->Service(); };
    }

    int result = 0;
    try {
        result = OldMain(*this);
    } catch (const QuitRequested&) {
        Log("quit");
    }
    if (controlApi) {
        platform.onPump = nullptr;
        controlApi->Stop();
        controlApi.reset();
    }
    for (const auto& s : stubs) Log("stub total: " + s.first + " x" + std::to_string(s.second));
    av.reset();
    return result;
}

void App::ProcessWindowsMessage() {
    if (opt.timeLimitMs && int32_t(platform.Time() - 0) >= 0) {
        static const uint32_t start = platform.Time();
        if (platform.Time() - start > uint32_t(opt.timeLimitMs)) {
            Log("time limit");
            platform.quit = true;
        }
    }
    platform.Pump();
    // process1WindowsMessage's end: videoNextFrame (and the sample releases the sound threads queued).
    if (av) {
        av->Service();
        av->VideoNextFrame();
    }
}

// --- the videos and the sounds (the playback host's; without it the calls are logged stubs) ---

bool App::VideoPlaying() {
    if (av && av->VideoActive()) return av->VideoPlaying();
    return creditsRunning;
}
bool App::VideoNeedsUpdate() {
    if (av && av->VideoActive()) return av->VideoNeedsUpdate();
    if (!creditsRunning || Time() - lastVideoFrame < 66) return false;
    lastVideoFrame = Time();
    return true;
}
void App::VideoNextFrame() {
    if (av) av->VideoNextFrame();
}
void App::VideoDrawRects() {
    if (av) av->VideoDrawRects();
}
void App::VideoDrawCurrentFrame() {
    if (av) av->VideoDrawCurrentFrame();
}
void App::ClickSound() {
    if (av) av->ClickSound();
}
void App::ServiceSounds() {
    if (av) av->ServiceSounds();
}

// --- the pointer ---

void App::SetPointer(int frame, int set) {
    if (set >= 0 && set < 5) pointerSet = set;
    pointerFrame = frame;
    h3::res::Def*& sprite = pointerSprites[size_t(pointerSet)];
    if (!sprite) sprite = ui.GetSprite(h3::ui::advmap::MouseManager::kSetSprites[pointerSet]);
    int hx = 0, hy = 0;
    if (frame >= 0 && frame < 144 && hotSpots.size() == 5 * 144) {
        hx = hotSpots[size_t(pointerSet) * 144 + size_t(frame)][0];
        hy = hotSpots[size_t(pointerSet) * 144 + size_t(frame)][1];
    }
    platform.SetPointerImage(sprite, ui.blend, frame, hx, hy);
}

void App::ShowPointer(bool) {
    pointerHide = 0;
    platform.ShowPointer(true);
}

void App::HidePointer() {
    ++pointerHide;
    platform.ShowPointer(false);
}

void App::HelpPopup(const char* text) {
    h3::ui::screens::NormalDialogArgs a;
    a.text = text ? text : "";
    a.type = h3::ui::kMbPopup;
    RunNormalDialog(a);
}

// type_normal_dialog_frame::handleClick GOG 0x4f0b20's popup (h3/ui/screens ResourceHelpDialog).
void App::ResourceHelp(int resource, int qualifier) {
    h3::ui::screens::NormalDialogArgs a;
    const int r = h3::ui::screens::ResourceHelpDialog(world, resource, qualifier, a);
    if (r < 0) Log("resource help popup not reproduced: " + std::to_string(resource) + "/" + std::to_string(qualifier));
    if (r == 1) RunNormalDialog(a);
}

// --- normalDialog ---

int App::NormalDialog(const h3::ui::screens::NormalDialogArgs& a) { return RunNormalDialog(a); }

// normalDialogHandler GOG 0x4f08d0: an expired turn closes the box within 15 s of its start (the original stores the
// time left, not a deadline, in g_dialogDeadline: the box closes at the next message - ported as it is); then
// eventWindowHandler.
int App::NormalDialogHandler(h3::ui::Message& msg) {
    App& app = TheApp();
    using namespace h3::ui;
    // not ported: TAdventureMapWindow::animateBottomView GOG 0x402b90 — the bottom view's animation (drawing only).
    // GameTime::get GOG 0x4f82e0 is the app's clock (ui.ElapsedSince).
    // exitNormalDialog (expanded twice in the handler): the box's default answer.
    auto exitNormalDialog = [&app, &msg] {
        switch (app.dialogType_) {
        case 1:
        case 5: app.wm->dialogReturn = kReturnOk; break;
        case kMbYesNo: app.wm->dialogReturn = kReturnDecline; break;
        case kMbChoose:
        case kMbChooseOptional:  // the CRT's rand: DIALOG_RETURN_CHOICE_1 or _2 (0x4f0a36 / 0x4f0a44)
            app.wm->dialogReturn = std::rand() % 2 == 0 ? 0x7809 : 0x780a;
            break;
        default: app.wm->dialogReturn = kReturnCancel; break;
        }
        msg.id = kMsgWidget;
        msg.codeY = 10;
        msg.codeX = 10;
        return kForward;
    };
    if (!app.dialogDeadline_ && app.TurnExpired()) {
        if (app.ui.ElapsedSince(app.normalDialogStart_) < 15000)
            app.dialogDeadline_ = 15000 - uint32_t(app.ui.ElapsedSince(app.normalDialogStart_));
        else
            return exitNormalDialog();
    }
    // The network arm (0x4f0937): g_remoteOn, no deadline, g_dPlay->getNetMsgHandler() (GOG 0x5537a0) asked to check
    // the queue as a popup; a message that waits for the box (getAbortPopupMsg) closes it within 15 s of its start.
    uint8_t received = 0;
    bool abort = false;
    if (!app.dialogDeadline_ && app.DialogNetCheck(received, abort) && received && abort) {
        if (app.ui.ElapsedSince(app.normalDialogStart_) < 15000)
            app.dialogDeadline_ = 15000 - uint32_t(app.ui.ElapsedSince(app.normalDialogStart_));
        else
            return exitNormalDialog();
    }
    return EventWindowHandler(msg);
}

bool App::DialogNetCheck(uint8_t& received, bool& abort) {
    const NetSession* net = FindNet(*this);
    if (!net || !net->RemoteOn() || !net->dplay || !dialogNetHandler) return false;
    abort = dialogNetHandler(received);
    return true;
}

// eventWindowHandler GOG 0x4f0fc0 (also trueFalseDialogHandler's body): a passed deadline ends the box with 9999
// (0x270f at 0x4f0fe8, not DIALOG_RETURN_TIMEOUT); the choice icons select one of the two (shown, the other hidden,
// OK enabled, redrawn) in the choose boxes; OK returns the selection there, else its id; close, cancel, accept and
// decline return their ids.
int App::EventWindowHandler(h3::ui::Message& msg) {
    App& app = TheApp();
    using namespace h3::ui;
    if (app.dialogDeadline_ && app.ui.IsPast(app.dialogDeadline_)) {
        msg.id = kMsgWidget;
        app.wm->dialogReturn = 9999;  // the timeout answer (0x270f; not DIALOG_RETURN_TIMEOUT 0x7807)
        msg.codeY = kEvEndDialog;
        msg.codeX = kEvEndDialog;
        app.dialogDeadline_ = 0;
        return kForward;
    }
    if (msg.id == kMsgWidget && msg.codeX == kEvDeselect) {
        const bool choose = app.dialogType_ == kMbChoose || app.dialogType_ == kMbChooseOptional;
        Window* w = app.normalDialogWindow_;
        switch (msg.codeY) {
        case 0x7809:  // DIALOG_RETURN_CHOICE_1: the first icon's frame
        case 0x780a:  // DIALOG_RETURN_CHOICE_2
            if (choose && w) {
                const bool first = msg.codeY == 0x7809;
                if (Widget* a = w->GetWidget(0x7809)) a->status = int16_t(first ? a->status | kStDrawn : a->status & ~kStDrawn);
                if (Widget* b = w->GetWidget(0x780a)) b->status = int16_t(first ? b->status & ~kStDrawn : b->status | kStDrawn);
                if (Widget* ok = w->GetWidget(kReturnOk)) ok->Enable(true);
                app.dialogSelection_ = msg.codeY;
                w->DrawWindow(true, -65535, 65535);
            }
            break;
        case kReturnOk:
            app.wm->dialogReturn = choose ? app.dialogSelection_ : msg.codeY;
            msg.codeY = kEvEndDialog;
            msg.codeX = kEvEndDialog;
            app.dialogDeadline_ = 0;
            return kForward;
        case 0x7800:  // g_dialogReturnClose
        case kReturnCancel:
        case kReturnAccept:
        case kReturnDecline:
            app.wm->dialogReturn = msg.codeY;
            msg.codeY = kEvEndDialog;
            msg.codeX = kEvEndDialog;
            app.dialogDeadline_ = 0;
            return kForward;
        default:
            break;
        }
    }
    return kConsume;
}

// waitHandler GOG 0x4f7620: any dialog button ends the wait box with DIALOG_RETURN_CANCEL.
int App::WaitHandler(h3::ui::Message& msg) {
    using namespace h3::ui;
    // not ported: pollSound GOG 0x4ed490 — the sound poll (App::PollSound runs in the platform loop);
    // g_waitDialogActive (set while the box waits) is read by nothing ported.
    if (msg.id == kMsgWidget && msg.codeX == kEvDeselect && msg.codeY >= 0x7800 && msg.codeY <= kReturnOk) {
        TheApp().wm->dialogReturn = kReturnCancel;
        msg.id = kMsgWidget;
        msg.codeY = kEvEndDialog;
        msg.codeX = kEvEndDialog;
        return kForward;
    }
    return kConsume;
}

int App::RunNormalDialog(const h3::ui::screens::NormalDialogArgs& a) {
    using namespace h3::ui;
    if (onNormalDialog) onNormalDialog(a);
    if (!NormalDialogClosable(a.type)) {  // a caller's mistake: never a box the player cannot leave
        Log("normalDialog of type " + std::to_string(a.type) + " has no way to close it: " + a.text);
        return wm->dialogReturn = kReturnOk;
    }
    if (!smallFont || !mediumFont) return wm->dialogReturn = kReturnOk;
    NormalDialogInfo info = MakeNormalDialogInfo(ui, a.text.c_str(), a.type, a.x, a.y, a.res1, a.extra1, a.res2,
                                                 a.extra2, a.special, a.timeout, a.res3, a.extra3, *smallFont, this);
    CalculateNormalDialogSize(info, *mediumFont);
    return DoNormalDialog(info);
}

void App::RunExtendedDialog(const std::string& text, const std::vector<std::pair<int32_t, int32_t>>& rewards, int x,
                            int y, int timeout) {
    using namespace h3::ui;
    if (onExtendedDialog) onExtendedDialog(text, rewards);
    if (!smallFont || !mediumFont) return;
    size_t i = 0;
    std::string pageText = text;
    do {
        const NormalDialogInfo info = ExtendedDialogPage(ui, pageText, rewards, i, x, y, timeout, *smallFont, *mediumFont, this);
        pageText.clear();  // only the first page shows the text
        DoNormalDialog(info);
    } while (i < rewards.size());
}

int32_t App::ShowRecordedDialog(const h3::game::EndGameDialog& e, const std::function<int(int32_t)>& townScreen) {
    using h3::adv::RecordedDialog;
    switch (h3::adv::ClassifyRecordedDialog(e.args)) {
    case RecordedDialog::kBottomViewMessage: return 0;  // shown through the bottom view (bvResMsg)
    case RecordedDialog::kShipyard:                      // doShipyard(type) 0x5d2720: OK (0x7802) buys
        if (!smallFont || !mediumFont) return wm->dialogReturn = h3::ui::kReturnCancel;
        h3::ui::screens::RunShipyard(world, e.args[1]);
        return wm->dialogReturn;
    case RecordedDialog::kRewards: {  // extendedDialog(msg, rewards, x, y, timeout) 0x4f7690
        std::string msg;
        std::vector<std::pair<int32_t, int32_t>> rewards;
        if (!h3::adv::ParseRewardsRecord(e.text, msg, rewards)) break;
        RunExtendedDialog(msg, rewards, e.args[1], e.args[2], e.args[3]);
        return wm->dialogReturn = h3::ui::kReturnOk;
    }
    case RecordedDialog::kTownScreen: return townScreen ? townScreen(e.args[1]) : 0;  // town::view
    case RecordedDialog::kNormal:
        // The recorded call in normalDialog's order (special and timeout before the third icon).
        return RunNormalDialog(h3::ui::screens::NormalDialogFromCall(e.text, e.args));
    case RecordedDialog::kUnclosable: break;
    }
    Log("a recorded dialog of type " + std::to_string(e.args[0]) + " no window stands for: " + e.text);
    return wm->dialogReturn = h3::ui::kReturnOk;
}

int App::DoNormalDialog(const h3::ui::NormalDialogInfo& info) {
    using namespace h3::ui;
    if (info.layoutUndefined) {
        Log("normalDialog: the layout is past the original's frame: " + info.text);
        return wm->dialogReturn = kReturnOk;
    }
    const NormalDialogInfo& a = info;
    const std::string levelUpOr = data.general.size() > 5 ? data.general[5] : "";
    const std::vector<DialogWidgetSpec> specs = NormalDialogWidgets(info, *mediumFont, levelUpOr.c_str());
    std::unique_ptr<DialogBox> box = BuildNormalDialog(ui, info, specs, world.localPlayer);
    const int savedType = dialogType_, savedSelection = dialogSelection_;
    Window* savedWindow = normalDialogWindow_;
    dialogType_ = a.type;
    dialogSelection_ = -1;
    normalDialogWindow_ = box.get();
    // doNormalDialog 0x4f6990's deadline (h3::ui::NormalDialogDeadline). h3_game sets no network message handler
    // (abortPopup empty); g_gameOver is never set while a box opens here.
    NormalDialogTimes times;
    const NetSession* net = FindNet(*this);
    times.remoteOn = net && net->RemoteOn();
    times.goSolo = goSolo;
    times.turn = &turnDuration;
    times.turnWorld = TurnWorld();
    dialogDeadline_ = NormalDialogDeadline(times, a.timeout);
    normalDialogStart_ = Time();
    const int oldFrame = pointerFrame, oldSet = pointerSet;
    SetPointer(0, 0);
    NormalDialogSoloDeadline(times, dialogDeadline_);
    if (a.type == 6 || a.type == kMbWait)
        wm->DoDialog(box.get(), &App::WaitHandler, 0);
    else if (a.type == kMbPopup)
        wm->DoQuickView(box.get());
    else
        wm->DoDialog(box.get(), &App::NormalDialogHandler, 0);
    box.reset();
    SetPointer(oldFrame, oldSet);
    normalDialogWindow_ = savedWindow;
    dialogType_ = savedType;
    dialogSelection_ = savedSelection;
    return wm->dialogReturn;
}

void App::PollSound() {
    // pollSound's g_timers[7] arm: every 200 ms (110 in a battle) the map's animated colours one step on.
    // partial: g_combatActive GOG 0x698a18 is not modelled here (always the 200 ms of the adventure map).
    if (ui.IsPast(ui.timers[7])) {
        ui.timers[7] = Time() + 200;
        if (colorCyclingEnabled && onColorCycle) onColorCycle();  // CSprite::ColorCycle GOG 0x47bcd0 per range
    }
    // pollSound's g_timers[5] arm (kb.cpp): every 60 ms pollRemote (no network) and the turn timer's warning.
    if (ui.IsPast(ui.timers[5])) {
        ui.timers[5] = Time() + 60;
        if (onPoll) onPoll();
    }
}

h3::adv::TurnDurationWorld App::TurnWorld() {
    h3::adv::TurnDurationWorld w;
    w.time = [this] { return Time(); };
    w.inCampaign = lobby.inCampaign;
    const int p = state.currentPlayer;
    w.hasCurrentPlayer = gameReady && p >= 0 && p < 8;
    w.currentPlayerLocalHuman = w.hasCurrentPlayer && state.game.players[size_t(p)].human && world.playerIsLocal[size_t(p)];
    return w;
}

// --- the windows of other parts not ported into the app yet ---

// game::viewArmy GOG 0x4c6c50 over a hero's army (no town).
void App::ViewArmy(int hero, int slot, int x, int y, bool showDismiss, bool rightMouse) {
    if (hero < 0 || size_t(hero) >= state.game.heroes.size())
        return Stub("game::viewArmy without the army (hero " + std::to_string(hero) + ")");
    h3::game::HeroState& h = state.game.heroes[size_t(hero)];
    ViewArmyOf({h.armyTypes, h.armyCounts}, slot, hero, -1, x, y, showDismiss, rightMouse);
}
// game::viewArmy GOG 0x4c6c50: TViewArmyWindow (h3/ui/screens/view_army.h) and the dismiss or upgrade.
void App::ViewArmyOf(const h3::town::ArmyRef& group, int slot, int hero, int town, int x, int y, bool showDismiss,
                     bool rightMouse) {
    const h3::game::HeroState* h =
        hero >= 0 && size_t(hero) < state.game.heroes.size() ? &state.game.heroes[size_t(hero)] : nullptr;
    const h3::game::TownState* t =
        town >= 0 && size_t(town) < state.game.towns.size() ? &state.game.towns[size_t(town)] : nullptr;
    world.refused = false;
    h3::ui::screens::ViewArmy(world, group, slot, h, t, x, y, showDismiss, rightMouse);
    if (world.refused) Log("game::viewArmy met what is not reproduced (line " + std::to_string(world.refusedAt) + ")");
}
// game::showMoraleInfo GOG 0x4f32a0 (hero, mbType): the box of ScreenWorld::MoraleInfoDialog.
void App::MoraleInfo(int hero, int type) {
    h3::ui::screens::NormalDialogArgs a;
    a.type = type;
    if (hero < 0 || size_t(hero) >= state.game.heroes.size() || !world.MoraleInfoDialog(state.game.heroes[size_t(hero)], a))
        return Stub("showMoraleInfo: refused");
    RunNormalDialog(a);
}
// game::showLuckInfo GOG 0x4f3540 (hero, mbType).
void App::LuckInfo(int hero, int type) {
    h3::ui::screens::NormalDialogArgs a;
    a.type = type;
    if (hero < 0 || size_t(hero) >= state.game.heroes.size() || !world.LuckInfoDialog(state.game.heroes[size_t(hero)], a))
        return Stub("showLuckInfo: refused");
    RunNormalDialog(a);
}
// doQuestLog (h3/ui/screens/quest_log.h) over the adventure screen's quest texts.
void App::QuestLog(int player) {
    if (!questLog.quests) {
        Stub("doQuestLog (no game)");
        return;
    }
    world.refused = false;
    h3::ui::screens::DoQuestLog(world, questLog, player);
    if (world.refused) Log("the quest log met what is not reproduced (line " + std::to_string(world.refusedAt) + ")");
}
// The screens' TQuickHeroWindow(hero, ViewAll) with quickWindowWait: the town screen's portraits put it at (0x140,
// 0x172) (townManager's right click), the hero screen's locators at (0x1a4, 0x172) (heroWindow's).
void App::QuickHero(int hero) {
    if (hero < 0 || size_t(hero) >= state.game.heroes.size()) return;
    const h3::ui::screens::QuickViewWorld qw = QuickViews();
    h3::ui::screens::QuickHeroWindow w(qw, state.game.heroes[size_t(hero)], h3::ui::screens::QuickHeroWindow::kViewAll);
    w.x = world.castleOpen ? 0x140 : 0x1a4;
    w.y = 0x172;
    wm->DoQuickView(&w);
}

void App::WritePrefs() { h3::game::WritePrefsToRegistry(data.early.startup.prefs, startupHost); }

h3::ui::screens::QuickViewWorld App::QuickViews() {
    h3::ui::screens::QuickViewWorld qw;
    qw.screens = &world;
    constexpr uint32_t kCreatureTableGog = 0x6703b8;  // akCreatureTypeTraits: the AI value of the record before it
    qw.aiValueBeforeTable = int32_t(data.exe.U32(kCreatureTableGog - 0x74 + 0x40));  // the same address in the ENG HD exe
    for (int p = 0; p < 8; ++p)
        qw.alignment[size_t(p)] = h3::ui::menu::SetupI32(lobby.setup, h3::ui::menu::setup::kAlignment + 4 * size_t(p));
    qw.spells = &data.early.db.spells;
    qw.curWatchPlayer = world.watchPlayer;
    qw.netLocalGamePos = world.localPlayer;
    return qw;
}
// armyGroup::splitArmy GOG 0x449e90 within a hero's army (the hero screen) and between two heroes (the meeting).
void App::SplitArmy(int hero, int srcSlot, int destSlot) {
    h3::game::HeroState& h = state.game.heroes[size_t(hero)];
    const h3::town::ArmyRef army{h.armyTypes, h.armyCounts};
    h3::ui::screens::SplitArmy(world, army, srcSlot, army, destSlot, false, false);
}
void App::SplitArmyBetween(int srcHero, int srcSlot, int destHero, int destSlot) {
    h3::game::HeroState& s = state.game.heroes[size_t(srcHero)];
    h3::game::HeroState& d = state.game.heroes[size_t(destHero)];
    h3::ui::screens::SplitArmy(world, {s.armyTypes, s.armyCounts}, srcSlot, {d.armyTypes, d.armyCounts}, destSlot, true,
                               true);
}
void App::AdvButtons(bool) {}
void App::AdvBottomView() {}
void App::ViewCreatureCentered(int creature, int x, int y, bool buttons, bool quickView) {
    world.refused = false;
    h3::ui::screens::ViewCreature(world, creature, x, y, buttons, quickView, true);
    if (world.refused) Log("TViewArmyWindow met what is not reproduced (line " + std::to_string(world.refusedAt) + ")");
}
// TViewArmyWindow(creature, x, y, buttons) modally or as a quick view.
void App::ViewCreature(int creature, int x, int y, bool buttons, bool quickView) {
    world.refused = false;
    h3::ui::screens::ViewCreature(world, creature, x, y, buttons, quickView);
    if (world.refused) Log("TViewArmyWindow met what is not reproduced (line " + std::to_string(world.refusedAt) + ")");
}
int App::HeroMagicTerrain(int) { return -1; }
// townManager::buyBuild GOG 0x5d5f30 (h3/ui/screens/buy_build: the window and the payment; objToBuild is the open town
// manager's).
int App::BuyBuild(int building, bool infoOnly, bool quickView) {
    const bool before = world.refused;
    const int r = h3::ui::screens::RunBuyBuild(world, building, infoOnly, quickView);
    if (world.refused && !before) Log("TBuyBuildWindow met what is not reproduced (line " + std::to_string(world.refusedAt) + ")");
    return r;
}
// videoPlay(index, x, y, -1, -1): the spellbook's page turns.
void App::VideoPlay(int index, int x, int y) {
    if (av && av->VideoActive()) {
        av->VideoPlay(index, x, y, -1, -1);
        return;
    }
    Stub("videoPlay " + std::to_string(index));
}
void App::VideoOpen(int id, int x, int y, int w, int h, int loop, int autoDraw, int advance) {
    if (av && av->VideoActive()) {
        av->VideoOpen(id, x, y, w, h, loop, autoDraw != 0, advance != 0);
        return;
    }
    Stub("videoOpen " + std::to_string(id));
}
void App::VideoClose() {
    if (av) av->VideoClose();
}
// appWndProc GOG 0x4f7c00's WM_CLOSE (see the header).
bool App::CloseQuestion() {
    const int32_t combat = combatNode.status;
    if (!h3::game::GameUnsaved(advManagerStatus, &combat, townManagerStatus)) return true;
    if (!wm) return true;
    VideoPause();  // videoPause GOG 0x5977a0
    h3::ui::screens::NormalDialogArgs a;
    a.text = data.general.size() > 70 ? data.general[70] : "";  // GENERAL_TEXT_QUIT
    a.type = 2;
    NormalDialog(a);  // normalDialog GOG 0x4f6570
    VideoResume();    // videoResume GOG 0x597850
    return wm->dialogReturn == h3::ui::kReturnAccept;
}

void App::VideoPause() {
    if (av) av->VideoPause();
}
void App::VideoResume() {
    if (av) av->VideoResume();
}
void App::OpenCampaignVideo() { VideoOpen(33, 0, av ? av->CampaignVideoY() : 0, 800, 600, 1, 0, 1); }
void App::VideoRestart() {
    if (av) av->VideoRestart();
}
void App::ThievesGuild(int) { Stub("TThievesGuildWindow"); }
int App::HeroView(int hero, int noDismiss, int, bool quickView) {
    // The screens' own heroView (the town screen's hero portraits): the window part only.
    static h3::ui::screens::HeroScreenState state;
    h3::ui::screens::RunHeroView(world, state, hero, noDismiss, quickView);
    return 0;
}
// quickViewRecruit GOG 0x551780: the right click on a dwelling (the creature and its stock).
void App::QuickViewRecruit(int creature, int count) { h3::ui::screens::QuickViewRecruit(world, creature, count); }
// The town screen's TQuickTownWindow(town, ViewAll) at (0x208, 0x172) with quickWindowWait.
void App::QuickTown(int town) {
    if (town < 0 || size_t(town) >= state.game.towns.size()) return;
    const h3::ui::screens::QuickViewWorld qw = QuickViews();
    h3::ui::screens::QuickTownWindow w(qw, state.game.towns[size_t(town)], h3::ui::screens::QuickTownWindow::kViewAll);
    w.x = 0x208;
    w.y = 0x172;
    wm->DoQuickView(&w);
}
void App::University(int) { Stub("type_university_window"); }
// townManager::doTownGate: the adventure game's (onTownGate: TTownGateWindow and the visitor's move).
int App::TownGate(int town) {
    if (onTownGate) return onTownGate(town);
    Stub("TTownGateWindow");
    return town;
}
// townManager::doSkeletonTransformer GOG 0x5d2f90's window over the hero's army (the visitor or the garrison hero),
// else town::getArmy (the town's garrison).
void App::SkeletonTransformer(int hero, int town) {
    std::optional<h3::town::ArmyRef> army;
    if (hero >= 0 && size_t(hero) < state.game.heroes.size()) {
        h3::game::HeroState& h = state.game.heroes[size_t(hero)];
        army = h3::town::ArmyRef{h.armyTypes, h.armyCounts};
    } else if (town >= 0 && size_t(town) < state.game.towns.size()) {
        army = h3::town::TownArmy(state.game, state.game.towns[size_t(town)]);
    }
    if (!army) return Stub("type_skeleton_window: no army");
    world.refused = false;
    h3::ui::screens::RunSkeletonTransformer(world, *army);
    if (world.refused) Log("the skeleton transformer met what is not reproduced (line " + std::to_string(world.refusedAt) + ")");
}
// armyGroup::splitArmy GOG 0x449e90 between two strips (a hero's army, or the garrison of the town `town`).
void App::SplitStacks(int srcHero, int srcTown, int srcSlot, int destHero, int destTown, int destSlot,
                      bool srcRestricted, bool destRestricted) {
    auto army = [&](int hero, int town) -> h3::town::ArmyRef {
        if (hero >= 0) {
            h3::game::HeroState& h = state.game.heroes[size_t(hero)];
            return {h.armyTypes, h.armyCounts};
        }
        h3::game::TownState& t = state.game.towns[size_t(town)];
        return {t.garrisonTypes, t.garrisonCounts};
    };
    h3::ui::screens::SplitArmy(world, army(srcHero, srcTown), srcSlot, army(destHero, destTown), destSlot,
                               srcRestricted, destRestricted);
}
// soundManager::startMP3(name, 0, 1).
void App::StartMusic(const char* name) {
    if (av) return av->StartMp3(name, 0, true);
    Stub(std::string("startMP3 ") + (name ? name : ""));
}
// loadPlaySample(name): the sample plays on; the handle is an index of playedSamples.
int32_t App::LoadPlaySample(const char* name) {
    if (!av) {
        Stub(std::string("loadPlaySample ") + (name ? name : ""));
        return -1;
    }
    const h3::av::Sample2 s = av->LoadPlaySample(name);
    playedSamples.push_back({uint32_t(uintptr_t(s.resource)), s.playing});
    return int32_t(playedSamples.size() - 1);
}
// waitEndSample(sample, -1): until it stops (4 s at most), the window messages and the poll on; then released.
void App::WaitEndSample(int32_t sample) {
    if (!av || sample < 0 || size_t(sample) >= playedSamples.size()) return;
    const auto p = playedSamples[size_t(sample)];
    h3::av::Sample2 s;
    s.resource = reinterpret_cast<h3::res::SampleResource*>(uintptr_t(p.first));
    s.playing = p.second;
    playedSamples[size_t(sample)] = {0, 0};
    av->WaitEndSample(s, -1);
}

// --- the lobby's files ---
// The maps are the game folder's (read only); the saved games and the generated maps are our folder's.

namespace {
std::string Dir(const App& a, const std::string& dir) {
    if (_stricmp(dir.c_str(), "maps") == 0 && !a.opt.mapsDir.empty()) return a.opt.mapsDir;
    if (_stricmp(dir.c_str(), "maps") == 0 || dir.empty()) return a.opt.gameDir + (dir.empty() ? "" : "\\" + dir);
    return a.opt.userDir + "\\" + dir;
}
}  // namespace

std::vector<std::string> App::FindFiles(const std::string& dir, const char* spec) {
    std::vector<std::string> out;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((Dir(*this, dir) + "\\" + spec).c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) out.push_back(fd.cFileName);
    while (FindNextFileA(h, &fd));
    FindClose(h);
    return out;
}

std::vector<std::pair<std::string, int32_t>> App::FindFilesWithTimes(const std::string& dir, const char* spec) {
    std::vector<std::pair<std::string, int32_t>> out;
    _finddata_t fd;
    const intptr_t h = _findfirst((Dir(*this, dir) + "\\" + spec).c_str(), &fd);
    if (h == -1) return out;
    do out.push_back({fd.name, int32_t(fd.time_write)});
    while (_findnext(h, &fd) == 0);
    _findclose(h);
    return out;
}

std::unique_ptr<h3::map::MapFile> App::OpenGz(const std::string& dir, const std::string& name) {
    auto f = std::make_unique<h3::map::GzMapFile>();
    if (!f->Open(Dir(*this, dir) + "\\" + name)) return nullptr;
    return f;
}

bool App::FileTime(const std::string& dir, const std::string& name, uint64_t& time) {
    HANDLE h = CreateFileA((Dir(*this, dir) + "\\" + name).c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                           OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    FILETIME ft;
    GetFileTime(h, nullptr, nullptr, &ft);
    CloseHandle(h);
    time = uint64_t(ft.dwHighDateTime) << 32 | ft.dwLowDateTime;
    return true;
}

void App::LocalTime(uint64_t time, int out[5]) {
    FILETIME ft{DWORD(time), DWORD(time >> 32)}, local;
    SYSTEMTIME st;
    FileTimeToLocalFileTime(&ft, &local);
    FileTimeToSystemTime(&local, &st);
    out[0] = st.wMonth, out[1] = st.wDay, out[2] = st.wYear, out[3] = st.wHour, out[4] = st.wMinute;
}

void App::MouseThread(bool on) {
    if (on)
        h3::ui::StartMouseThread(mouseThread, *this);
    else
        h3::ui::StopMouseThread(mouseThread, *this);
}

// showProgressBar GOG 0x4ed350 (show) or incProgressBar GOG 0x4ed2a0 (1) of the loading screen (h3/ui/menu/progress_bar.h).
void App::ProgressBar(bool show) {
    if (show)
        h3::ui::ShowProgressBar(ui, loadingBar);
    else
        h3::ui::IncProgressBar(ui, loadingBar, true);
}

// unloadProgressBar GOG 0x4ed450.
void App::UnloadProgressBar() { h3::ui::UnloadProgressBar(ui, loadingBar); }

bool App::ReadGz(const std::string& dir, const std::string& name, std::vector<uint8_t>& out, size_t* errorAt) {
    h3::map::GzMapFile f;
    if (!f.Open(Dir(*this, dir) + "\\" + name)) return false;
    uint8_t buf[4096];
    for (;;) {
        const int n = f.Read(buf, int(sizeof buf));
        if (n < 0) {
            *errorAt = out.size();
            break;
        }
        if (n == 0) break;
        out.insert(out.end(), buf, buf + n);
    }
    return true;
}

void App::RemoveFile(const std::string& dir, const std::string& name) {
    if (_stricmp(dir.c_str(), "maps") == 0) return;  // never in the game folder
    DeleteFileA((Dir(*this, dir) + "\\" + name).c_str());
}

// --- the dialogs' texts ---

std::string App::BuildingName(int townType, int building) {
    return h3::ui::screens::BuildingName(data.early.db.texts, townType, building);
}
std::string App::ArtifactName(int a) {
    const auto& v = data.early.db.artifacts;
    return a >= 0 && size_t(a) < v.size() ? v[size_t(a)].name : std::string();
}
std::string App::SpellName(int s) {
    const auto& v = data.early.db.spells;
    return s >= 0 && size_t(s) < v.size() ? v[size_t(s)].name : std::string();
}
std::string App::ResourceName(int k) { return Line(data.early.db.texts, TextFileId::ResourceNames, k); }
std::string App::ColorName(int p) { return Line(data.early.db.texts, TextFileId::PlayerColors, p); }
std::string App::StatName(int s) { return Line(data.early.db.texts, TextFileId::PrimaryStatNames, s); }
std::string App::ArmyName(int c, int count) {
    const auto& v = data.early.db.creatures;
    if (c < 0 || size_t(c) >= v.size()) return {};
    return count == 1 ? v[size_t(c)].nameSingular : v[size_t(c)].namePlural;
}
std::string App::SkillLevel(int l) { return Line(data.early.db.texts, TextFileId::SkillLevelNames, l); }
std::string App::SkillName(int s) {
    const auto& v = data.early.db.secondarySkills;
    return s >= 0 && size_t(s) < v.size() ? v[size_t(s)].name : std::string();
}
std::string App::PerDayFormat() { return data.general.size() > 4 ? data.general[4] : ""; }
std::string App::OneLevelBonus() { return data.general.size() > 443 ? data.general[443] : ""; }
std::string App::SpellPointsLabel() { return data.general.size() > 388 ? data.general[388] : ""; }

}  // namespace app
