#include "app/app.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <io.h>
#include <fstream>
#include <iterator>
#include <set>

#include "app/av.h"
#include "app/control/game_control.h"
#include "app/data_folder.h"
#include "app/host_effects.h"
#include "app/net.h"
#include "app/recorder.h"
#include "app/replay/next_copy.h"
#include "app/replay/player.h"
#include "app/texts.h"
// clang-format off
#include "app/win.h"
#include <mmsystem.h>  // timeGetTime (WM_CREATE's seed)
// clang-format on
#include "h3/adv/recorded_dialog.h"
#include "h3/content/text.h"
#include "h3/game/game_unsaved.h"
#include "h3/map/game_memory.h"
#include "h3/map/h3m_io.h"
#include "h3/mod/builtin_options.h"
#include "h3/mod/mod_capi.h"
#include "h3/mod/mod_store.h"
#include "h3/mod/net_rules.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_map.h"
#include "h3/ui/advmap/mouse_manager.h"
#include "h3/ui/combat/sodsp_hints.h"
#include "h3/ui/combat/sodsp_panels.h"
#include "h3/ui/combat/sodsp_queue.h"
#include "h3/ui/combat/sodsp_quick.h"
#include "h3/ui/hd_spell_scroll.h"
#include "h3/ui/menu/menu_system_options.h"
#include "h3/ui/screens/blacksmith.h"
#include "h3/ui/screens/buy_build.h"
#include "h3/ui/screens/hd_quest_log.h"
#include "h3/ui/screens/hero_meeting.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/recruit_window.h"
#include "h3/ui/screens/sacrifice_window.h"
#include "h3/ui/screens/skeleton_window.h"
#include "h3/ui/screens/spellbook.h"
#include "h3/ui/screens/split_window.h"
#include "h3/ui/screens/tavern.h"
#include "h3/ui/screens/thieves_guild.h"
#include "h3/ui/screens/university_window.h"
#include "h3/ui/screens/view_army.h"
#include "h3/ui/sprite.h"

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
    // SoD_SP seeds its own generator from the clock, so any state is a possible one: the roll of AIMagicMirror takes the
    // game generator's, which a recording holds, and a recorded battle repeats (re/notes/paragon-replay.md).
    h3::mod::SodSpRandFollowsGame() = true;
    g_app = this;
    h3::av::GameSound() = &gameSound;  // the logic's samples and music: recorded here, played by av
    if (!opt.logFile.empty()) logFile_ = std::fopen(opt.logFile.c_str(), "w");
    platform.log = [this](const std::string& s) { Log(s); };
    platform.headless = opt.headless;
    platform.showMenuBar = opt.menuBar;
}

App::~App() {
    CloseMenuBar();
    av.reset();  // soundManager::close before the resources it plays go
    if (h3::av::GameSound() == &gameSound) h3::av::GameSound() = nullptr;
    ReleaseNet(*this);
    ReleaseNewMapTexts();
    // The object library the unchecked game-memory reads see goes with this App (a later game without an App -
    // Diff_Economy_ProductionOverlaid after the end-to-end tests - read the freed one in map::GameMemory).
    if (h3::map::CurrentGameObjectLibrary() == &data.early.library) h3::map::SetGameObjectLibrary(nullptr);
    wm.reset();
    if (logFile_) std::fclose(logFile_);
    g_app = nullptr;
}

void App::Log(const std::string& line) {
    if (onLog) onLog(line);
    std::fprintf(stderr, "%s\n", line.c_str());
    static const bool times = std::getenv("H3_LOG_TIMES") != nullptr;  // the machine's milliseconds before each line
    if (logFile_) {
        if (times) std::fprintf(logFile_, "[%lu] ", (unsigned long)GetTickCount());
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
    if (opt.replay && !PrepareViewer()) return 1;
    const std::string ini = DataFileToRead(opt.userDir, "h3_game.ini");  // H3SOD_Data's, else release-1's loose one
    InitTexts(opt.gameDir, ini, [this](const std::string& line) { Log(line); });
    {  // SoD_SP's hint line speaks the game's language (its Lang texts)
        using h3::content::CoreGameText;
        h3::ui::SodSpTexts() = {CoreGameText("combat.sodsp.kill"),       CoreGameText("combat.sodsp.damage"),
                                CoreGameText("combat.sodsp.hpRestored"), CoreGameText("combat.sodsp.raises"),
                                CoreGameText("combat.sodsp.hitPoints"),  CoreGameText("combat.sodsp.killRange")};
        h3::ui::SodSpQueueText() = {CoreGameText("combat.sodsp.queueTop"), CoreGameText("combat.sodsp.queueKeep"),
                                    CoreGameText("combat.sodsp.queueBottom")};
        h3::ui::SodSpEffectText() = {CoreGameText("combat.sodsp.effectActive"), CoreGameText("combat.sodsp.effectWaiting"),
                                     CoreGameText("combat.sodsp.effectMoved"), CoreGameText("combat.sodsp.effectDefending"),
                                     CoreGameText("combat.sodsp.effectStatus"),
                                     CoreGameText("combat.sodsp.effectRetaliations"),
                                     CoreGameText("combat.sodsp.effectCharges")};
        h3::ui::SodSpQuickText() = {
            CoreGameText("combat.sodsp.quickTargetCreature"), CoreGameText("combat.sodsp.quickTargetHex"),
            CoreGameText("combat.sodsp.quickNoSpell"),        CoreGameText("combat.sodsp.quickNewCreature"),
            CoreGameText("combat.sodsp.quickSetSpell"),       CoreGameText("combat.sodsp.quickList"),
            CoreGameText("combat.sodsp.quickReset")};
        h3::ui::screens::SodSpSpellText() = {
            CoreGameText("spellbook.sodsp.elementals"),
            CoreGameText("spellbook.sodsp.cure"),
            CoreGameText("spellbook.sodsp.hypnotize"),
            CoreGameText("spellbook.sodsp.resurrection"),
            CoreGameText("spellbook.sodsp.visions"),
            CoreGameText("spellbook.sodsp.flyWaterWalk"),
            CoreGameText("spellbook.sodsp.increase"),
            CoreGameText("spellbook.sodsp.reduce"),
            CoreGameText("spellbook.sodsp.reduceByPercentage"),
            CoreGameText("spellbook.sodsp.dimensionDoorTownPortal"),
            CoreGameText("spellbook.sodsp.sacrifice"),
            CoreGameText("spellbook.sodsp.fireShield")};
    }
    Log("texts: language " + h3::content::Texts().Language() + " (game " + h3::content::Texts().GameLanguage() + ")");
    data.rc.onDefaultDef = [this, told = std::set<std::string>()](const char* name) mutable {
        if (told.insert(name).second) Log(std::string("no such DEF, default.def instead: ") + name);
    };
    ReadOutputSettings(ini);  // the surface's size and pixels before anything is made of it
    // A copy that takes another one's place is shown when it is ready.
    const bool later = opt.replay && (opt.replay->replaces || opt.replay->indexOnly);
    if (opt.replay && !opt.replay->indexOnly) platform.host = opt.replay->backTo;
    platform.unattended = opt.hidden;
    if (!platform.Create("Heroes of Might and Magic III (h3_game)", !opt.hidden && !later)) {
        Log("cannot create the window");
        return 1;
    }
    // The menus are the exe's resources (initVars' LoadMenuA): the exe loaded as a data file on a visible window.
    if (!opt.headless) {
        exeModule = LoadLibraryExA(opt.exePath.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
        // The window's icon: the installed game's own (a game asset, never in our binary), else ours.
        platform.SetWindowIcons(exeModule);
        if (exeModule)
            startupHost.loadMenu = [this](int id) {
                return uint32_t(uintptr_t(LoadMenuA(static_cast<HMODULE>(exeModule), MAKEINTRESOURCEA(id))));
            };
    }
    if (!opt.headless || opt.headlessMods) ApplyFileOptions();
    if (!opt.headless && !opt.firstRun) LoadPreferences();
    data.russian = h3::content::Texts().GameLanguage() == h3::content::kRussian;
    if (!data.Load(opt.gameDir, opt.exePath, opt.commandLine.c_str(), startupHost)) {
        Log("startup failed: " + data.error);
        return 1;
    }
    if (h3::mod::Current().hd.commonFiles)
        Log("HD files: " + std::to_string(data.overlay.Size()) + " in _HD3_Data\\Common, " +
            std::to_string(data.cosmeticFiles.Size()) + " in Fix.Cosmetic, " + std::to_string(data.russianFonts.Size()) +
            " in Rus.Fonts");
    if (!data.packFolders.empty())
        Log("HD packs: " + std::to_string(data.packFolders.size()) + ", loose files " +
            std::to_string(data.packFiles.Size()) + ", archives " + std::to_string(data.early.lods.PackArchives()));
    // WM_CREATE's srand(GameTime::get()) (appWndProc GOG 0x4f7c00): the original creates its window after earlySetup,
    // so the seed replaces the state earlySetup's draws left; the game's draws start from it (state.game.rng is the
    // one generator from here on). Headless (the end-to-end stand): no window, holdrand stays 1.
    if (!opt.headless) {
        state.game.rng.Seed(h3::StartupSeed(opt.fixedSeed, opt.seed, [] { return uint32_t(timeGetTime()); }));  // rng: GOG 0x4f7c40
        Log("rng seed " + std::to_string(state.game.rng.State()));
    }
    // SoD_SP.Development's getNewHeroId reseed takes GetTickCount (h3/mod/sodsp_map.h).
    h3::mod::SodSpHeroSeed().tickCount = [] { return uint32_t(GetTickCount()); };
    // NewfullMap+0xDC for the unchecked reads that land on it (map::GameMemory: an unowned hero's playerData).
    h3::map::SetGameObjectLibrary(&data.early.library);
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
    MakeHdPictures();
    ui.blend = h3::res::BlendMasks::FromFormat(h3::res::PixelFormat::Rgb565());
    ui.systemPalette = &data.systemPalette;
    ui.playerPalette = &data.playerPalette;
    ui.playerPalette24 = &data.playerPalette24;
    ui.rng = &state.game.rng;
    // The installed texts are Russian: the unsigned margin index (HD.SoD's fix of the English exe's font reader).
    ui.signedFontIndex = false;
    // The Russian exe's room for its longer texts; the headless stands compare the screens with the GOG image's.
    h3::mod::Current().russianPlaces = !opt.headless && h3::content::Texts().GameLanguage() == h3::content::kRussian;
    if (h3::mod::Current().russianPlaces) {
        using h3::content::CoreGameText;
        h3::mod::ExeTexts() = {CoreGameText("exe.faerieReady"), CoreGameText("exe.faeriesReady"),
                               CoreGameText("exe.alwaysLucky"), CoreGameText("exe.acidBreath")};
    }
    input = std::make_unique<h3::ui::InputManager>(*this);
    input->Open(1);
    ui.input = input.get();
    platform.input = input.get();
    wm = std::make_unique<h3::ui::WindowManager>(ui);
    ui.wm = wm.get();
    wm->Open(-1, platform.Buffer());
    platform.windowManagerOpen = [this] { return wm && wm->status == 1; };
    platform.closeQuestion = [this] { return CloseQuestion(); };
    platform.appActivated = [this](bool active) { Activated(active); };

    // The screens' and menus' worlds.
    world.ui = &ui;
    world.host = this;
    world.game = &state.game;
    world.db = &data.early.db;
    world.townConstants = &data.townConstants;
    world.heroTables = &data.heroTables;
    // ADV-F09: the unchecked writes into the hero records, and past them into the game object (a scroll spell past
    // the spells on hero 155: heroOwner[...]), as the original's updateSpellList writes them.
    h3::map::BindHeroRecords(data.heroTables, state.game);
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
    menuState.optionsEntry = !opt.headless;
    // The menus' button places for the installed pictures (the Russian data's pictures at the Russian exe's places);
    // the headless stands compare the screens with the GOG image's: its places.
    menuState.layout = opt.headless ? h3::ui::menu::MenuLayout::Reference : h3::ui::menu::DetectMenuLayout(ui);
    LoadMods();
    if (std::string why; viewer.player && !viewer.player->ModsHere(&why)) return CannotView(why), 1;
    {  // SoD_SP's combat speeds 3..9: checkConfigFile ran before the options were in force
        const int32_t speed = h3::mod::ResetCombatSpeed();
        if (speed >= 0 && speed <= h3::mod::LastCombatSpeed()) data.early.startup.prefs.config.combatSpeed = speed;
    }
    ScreenPreferences();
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
    }
    // button::s_clickSample (earlySetup loads it with or without a sound device; the click is a host effect).
    ui.clickSample = data.early.clickSample != nullptr;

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
            else if (c == "lag") s.kind = ScriptStep::kLag, std::sscanf(rest, "%d %d %d", &s.ms, &s.x, &s.y);  // for so long, moving, resting (ms)
            else if (c == "until") s.kind = ScriptStep::kUntil, s.text = rest;
            else if (c == "click") s.kind = ScriptStep::kClick, std::sscanf(rest, "%d %d", &s.x, &s.y);
            else if (c == "rclick") s.kind = ScriptStep::kRightClick, std::sscanf(rest, "%d %d", &s.x, &s.y);
            else if (c == "dblclick") s.kind = ScriptStep::kDoubleClick, std::sscanf(rest, "%d %d", &s.x, &s.y);
            else if (c == "mclick") s.kind = ScriptStep::kMiddleClick, std::sscanf(rest, "%d %d", &s.x, &s.y);
            else if (c == "rdown") s.kind = ScriptStep::kRightDown, std::sscanf(rest, "%d %d", &s.x, &s.y);
            else if (c == "rup") s.kind = ScriptStep::kRightUp, std::sscanf(rest, "%d %d", &s.x, &s.y);
            else if (c == "move") s.kind = ScriptStep::kMove, std::sscanf(rest, "%d %d", &s.x, &s.y);
            else if (c == "key") s.kind = ScriptStep::kKey, s.x = int(std::strtol(rest, nullptr, 0));
            else if (c == "hold") s.kind = ScriptStep::kHold, s.x = std::atoi(rest);
            else if (c == "shot") s.kind = ScriptStep::kShot, s.text = rest;
            else if (c == "shotbuf") s.kind = ScriptStep::kShotBuffer, s.text = rest;
            else if (c == "settling") s.kind = ScriptStep::kSettled;  // from here on "settled" has what to compare
            else if (c == "settled") s.kind = ScriptStep::kSettled, s.text = rest;  // is what was presented last what the game shows now?
            else if (c == "log") s.kind = ScriptStep::kLog, s.text = rest;
            else if (c == "quit") s.kind = ScriptStep::kQuit;
            else if (c == "wheel") s.kind = ScriptStep::kWheel, s.x = std::atoi(rest);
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

    if (!opt.recordFolder.empty())
        StartRecorder(opt.recordFolder);
    else
        CleanRecording();
    int result = 0;
    try {
        if (opt.replay)
            ViewRecording();
        else
            result = OldMain(*this);
    } catch (const QuitRequested&) {
        Log("quit");
    }
    if (viewer.player && viewer.quitsAll)
        replay::TellToQuit(opt.replay->backTo);
    else if (viewer.player && !viewer.player->HandedOver() && !opt.replay->indexOnly)
        replay::GiveBack(opt.replay->backTo, viewer.failed ? replay::Closed::kFailed : viewer.toLoad ? replay::Closed::kToLoad : replay::Closed::kToMenu);
    viewer.player.reset();
    StopRecorder();
    if (!viewer.workDir.empty()) {
        std::error_code ec;
        std::filesystem::remove_all(viewer.workDir, ec);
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

void App::StartRecorder(const std::string& folder, bool ownNumbers, bool late) {
    recorder = std::make_unique<Recorder>(*this, folder, ownNumbers, late);
    platform.onInput = [this](unsigned msg, long lParam) { return recorder->Hold(msg, lParam); };
    platform.afterInput = [this] { recorder->Service(); };
    platform.onWheel = [this] { recorder->NotRecorded("wheel"); };
    platform.waitPlace = [this] { return recorder->ScriptPlace(); };
    Log("the game is recorded in " + folder);
}
int App::LayoutCharacter(int virtualKey, bool shift) {
    if (viewer.player && viewer.player->Typed() >= 0) return viewer.player->Typed();
    if (typedCharacter >= 0) return typedCharacter;
    const int character = opt.headless ? 0 : app::LayoutCharacter(virtualKey, shift);
    if (recorder) recorder->Typed(character);
    return character;
}

bool App::DoubleClick(bool byClock) {
    if (viewer.player && viewer.player->TakeDouble()) return true;
    if (byClock && recorder) recorder->Doubled();
    return byClock;
}

void App::NoteCheat(const std::string& text) {
    if (recorder) recorder->Cheat(text);
    if (onCheat) onCheat(text);
}

void App::StopRecorder() {
    StopCleaning();
    platform.onInput = nullptr;
    platform.afterInput = nullptr;
    platform.waitPlace = nullptr;
    recorder.reset();
}

void App::ProcessWindowsMessage() {
    if (opt.timeLimitMs) {
        static const uint32_t start = timeGetTime();
        if (timeGetTime() - start > uint32_t(opt.timeLimitMs)) {
            Log("time limit");
            platform.quit = true;
        }
    }
    platform.Pump();
    AnimatePointer();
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
// button::select's click: memorySample(s_clickSample) at volume 0x40, loop count 1, channel 3 (Av::ClickSound).
void App::ClickSound() {
    constexpr int32_t kClickChannel = 3, kClickVolume = 0x40, kClickLooping = 1;
    if (data.early.clickSample)
        HostEffect(fx::MemorySample(data.early.clickSample->Name(), kClickChannel, kClickVolume, kClickLooping));
    if (av && platform.sound) av->ClickSound();
}

// --- host effects (app/host_effects.h): recorded, then the playback host ---
// startAITheme's startMP3("AITheme<drawn - 1>", 0, 1).
void App::GameSoundSeam::PlayAiTheme(int32_t drawn) {
    const std::string name = "AITheme" + std::to_string(drawn - 1);
    app.SoundStartMp3(name.c_str(), 0, true);
}
void App::GameSoundSeam::SetPlaySounds(int32_t on) {
    app.playSounds = on;
    if (app.av) app.av->SetPlaySounds(on);
}
void App::GameSoundSeam::LaunchSample(const char* name, int32_t maxTime, int32_t channel) {
    app.SoundLaunchSample(name, maxTime, channel);
}
int32_t App::GameSoundSeam::LoadPlaySampleHandle(const char* name) {
    app.HostEffect(fx::LoadPlaySample(name));
    return app.av && app.platform.sound ? app.av->LoadPlaySampleHandle(name) : -1;
}
void App::GameSoundSeam::WaitEndSampleHandle(int32_t handle, int32_t milliWait) {
    if (app.av) app.av->WaitEndSampleHandle(handle, milliWait);
}
void App::GameSoundSeam::ClearSampleHandle(int32_t handle) {
    if (app.av) app.av->ClearSampleHandle(handle);
}
void App::SoundLaunchSample(const char* name, int32_t maxTime, int32_t channel) {
    if (soundHeld) return;
    HostEffect(fx::LaunchSample(name, maxTime, channel));
    if (av && platform.sound) av->LaunchSample(name, maxTime, channel);
}
void App::SoundStartMp3(const char* name, int32_t loopCount, bool stopSamples) {
    if (soundHeld) return;
    HostEffect(fx::StartMp3(name, loopCount, stopSamples ? 1 : 0));
    musicNow = [this, track = std::string(name), loopCount, stopSamples] { SoundStartMp3(track.c_str(), loopCount, stopSamples); };
    AskMusic({Music::kPlays, name, loopCount, stopSamples});
    if (av && platform.sound) av->StartMp3(name, loopCount, stopSamples);
}
// As soundManager's own requests: none is taken while its m_playSounds is 0 (the computers' turns), and then nothing changes.
void App::AskMusic(Music m) {
    if (!playSounds && !goSolo) return;
    asked = std::move(m);
    musicOwed_ = !platform.sound;
    musicWrong_ = 0;
}
void App::PlayAsked() {
    if (!av || asked.kind == Music::kNone) return;
    if (asked.kind == Music::kStops) return av->StopMp3();
    const int32_t was = std::exchange(playSounds, 1);  // it was 1 when this was asked for
    av->StartMp3(asked.name.c_str(), asked.loops, asked.stopSamples);
    playSounds = was;
}
// A request for the tune that is just fading out is lost in the sound manager, and its resumeStream plays a tune that was stopped: both come of
// jumps and pauses, where the game itself has none.
void App::KeepMusic() {
    if (!av || !av->SoundActive() || !platform.sound || soundHeld || deactivated || asked.kind == Music::kNone || !data.early.startup.prefs.config.musicVolume) return;
    const std::string plays = av->Plays();
    const bool right = asked.kind == Music::kStops ? plays.empty() : plays == asked.name || (asked.loops && plays.empty() && av->LastPlayed() == asked.name);
    if (right) return void(musicWrong_ = 0);
    constexpr uint32_t kFades = 1500;  // ms: one tune goes and the next one comes
    const uint32_t now = std::max(1u, unsigned(timeGetTime()));  // Time() stands while a recording is paused
    if (!musicWrong_) musicWrong_ = now;
    if (now - musicWrong_ < kFades) return;
    musicWrong_ = 0;
    PlayAsked();
}
h3::av::Sample2 App::SoundLoadPlaySample(const char* name) {
    if (soundHeld) return {};
    HostEffect(fx::LoadPlaySample(name));
    return av && platform.sound ? av->LoadPlaySample(name) : h3::av::Sample2{};
}
void App::SoundMemorySample(h3::res::SampleResource* sample) {
    if (soundHeld) return;
    if (!sample) return;
    HostEffect(fx::MemorySample(sample->Name(), sample->param0, sample->param1, sample->param2));
    if (av && platform.sound) av->MemorySample(sample);
}
h3::av::MilesHandle App::SoundMemorySampleHandle(h3::res::SampleResource* sample) {
    if (soundHeld) return {};
    if (!sample) return {};
    HostEffect(fx::MemorySample(sample->Name(), sample->param0, sample->param1, sample->param2));
    return av && platform.sound ? av->MemorySample(sample) : h3::av::MilesHandle{};
}
void App::SoundMemorySampleNamed(const char* name, int32_t channel, int32_t volume, int32_t looping) {
    if (soundHeld) return;
    HostEffect(fx::MemorySample(name, channel, volume, looping));
}
void App::SoundSwitchAmbientMusic(int32_t musicFileId) {
    if (soundHeld) return;
    constexpr int32_t kFirstMusic = 2, kLastMusic = 10;
    musicNow = [this, musicFileId] { SoundSwitchAmbientMusic(musicFileId); };
    if (musicFileId >= kFirstMusic && musicFileId <= kLastMusic)
        HostEffect(fx::StartMp3(h3::av::kTerrainMusic[size_t(musicFileId - kFirstMusic)], 0, 0));
    if (musicFileId >= kFirstMusic && musicFileId <= kLastMusic) AskMusic({Music::kPlays, h3::av::kTerrainMusic[size_t(musicFileId - kFirstMusic)]});
    if (av && platform.sound) av->SwitchAmbientMusic(musicFileId);
}
void App::SoundStopAllSamples(bool stopMusicToo) {
    if (soundHeld) return;
    HostEffect(fx::StopAllSamples(stopMusicToo ? 1 : 0));
    if (stopMusicToo) AskMusic({Music::kStops});
    if (av) av->StopAllSamples(stopMusicToo && platform.sound);
}
bool App::SoundMusicPlaying() { return av && av->MusicPlaying(); }
void App::SoundStopMp3() {
    if (soundHeld) return;
    musicNow = nullptr;
    HostEffect(fx::StopMp3());
    const int32_t was = std::exchange(playSounds, 1);  // stopMP3 asks nothing of it
    AskMusic({Music::kStops});
    playSounds = was;
    if (av && platform.sound) av->StopMp3();
}
void App::SoundResumeStream() {
    if (soundHeld) return;
    HostEffect(fx::ResumeStream());
    if (av) av->ResumeStream();
}
void App::Activated(bool active) {
    // not ported: mouseManager::reset GOG 0x50cc80 of WM_ACTIVATE - it forgets what the drawn pointer covered; the platform's own keeps nothing under it
    // not ported: soundManager::musicPlaying GOG 0x59a3f0 — its stream alone is asked (StreamStatus), for the log only
    foreground = active;
    if (av) av->SetForeground(active);
    if (!av || !av->Started() || (active && !deactivated)) return;
    const NetSession* net = FindNet(*this);
    const bool remote = net && net->RemoteOn();
    const bool playing = av->StreamStatus() == h3::av::kStreamPlaying;
    if (active) {
        av->ResumeStream();
        av->ResumeSamples();
        if (!remote) av->VideoResume();
    } else {
        av->PauseSamples();
        if (!remote) av->VideoPause();
    }
    deactivated = !active;
    Log(std::string(active ? "the game is in front again: the sound resumes" : "another program is in front: the sound stops") +
        (playing ? " (the music played)" : " (no music played)"));
}
void App::ServiceSounds() {
    if (av) av->ServiceSounds();
}

// --- the pointer ---

// mouseManager::setPointer GOG 0x50cca0 (the platform's pointer image)
void App::SetPointer(int frame, int set) {
    if (onSetPointer) onSetPointer(frame, set);
    using h3::ui::advmap::MouseManager;
    const bool sameSet = set < 0 || set >= int(pointerSprites.size()) || set == pointerSet;
    if (!sameSet) pointerSet = set;
    // The spell set starts at its first frame, whatever frame is asked for; checkUpdate moves it on.
    pointerScroll = false;
    if (h3::mod::Current().hd.spellScroll) {
        const h3::game::HeroArtifact held = HeldArtifact();
        const int spell = h3::ui::HdPointerScroll(set, frame, held.id, held.extra);
        if (spell >= 0) {
            pointerScroll = true;
            frame = spell;
            h3::mod::NoteChange("spellScroll");
        }
    }
    if (pointerSet != MouseManager::kSpellSet) pointerFrame = frame;
    else if (!sameSet || frame != pointerFrame) pointerFrame = 0;
    DrawPointerFrame();
}

h3::game::HeroArtifact App::HeldArtifact() const {
    const h3::ui::Window* top = wm ? wm->lastActive : nullptr;
    if (const auto* altar = dynamic_cast<const h3::ui::screens::SacrificeWindow*>(top))
        return {altar->holding.id, altar->holding.extra};
    if (const auto* hero = dynamic_cast<const h3::ui::screens::HeroScreenWindow*>(top))
        return hero->state.dragged;
    if (const auto* meeting = dynamic_cast<const h3::ui::screens::SwapWindow*>(top); meeting && meeting->state)
        return meeting->state->dragged;
    return {-1, -1};
}

// mouseManager::loadFrame GOG 0x50d8b0's part: the frame with its hot spot.
void App::DrawPointerFrame() {
    const int frame = pointerFrame;
    h3::res::Def*& sprite = pointerSprites[size_t(pointerSet)];
    if (!sprite) sprite = ui.GetSprite(h3::ui::advmap::MouseManager::kSetSprites[pointerSet]);
    const auto [hx, hy] = PointerHotSpot(hotSpots, pointerSet, frame);
    const h3::res::Def* scroll = pointerScroll ? h3::ui::HdSpellScrollArt(ui) : nullptr;
    platform.SetPointerImage(scroll ? scroll : sprite, ui.blend, frame, hx, hy);
}

void App::AnimatePointer() {
    constexpr uint32_t kInterval = 100;
    if (opt.headless || pointerSet != h3::ui::advmap::MouseManager::kSpellSet) return;
    const uint32_t now = Time();
    if (now - pointerAnimateTime < kInterval) return;
    pointerAnimateTime = now;
    h3::res::Def* const sprite = pointerSprites[size_t(pointerSet)];
    const int frames = sprite ? h3::ui::SpriteFrames(*sprite, 0) : 0;
    if (frames <= 1) return;
    pointerFrame = (pointerFrame + 1) % frames;
    DrawPointerFrame();
}

// mouseManager::showPointer GOG 0x50d5b0 (the platform's pointer)
void App::ShowPointer(bool) {
    pointerHide = 0;
    platform.ShowPointer(true);
}

// mouseManager::hidePointer GOG 0x50d540 (the platform's pointer)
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
    // host: RunNormalDialog — normalDialog GOG 0x4f6570 (the popup: type 4)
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
    // host: advAnimateBottomView - TAdventureMapWindow::animateBottomView GOG 0x402b90 (1) on the adventure window
    if (app.advAnimateBottomView) app.advAnimateBottomView(true);
    // host: Time — GameTime::get GOG 0x4f82e0 (Ui::Time / ElapsedSince / IsPast: the app's clock)
    // exitNormalDialog (expanded twice in the handler): the box's default answer.
    auto exitNormalDialog = [&app, &msg] {
        switch (app.dialogType_) {
        case 1:
        case 5: app.wm->dialogReturn = kReturnOk; break;
        case kMbYesNo: app.wm->dialogReturn = kReturnDecline; break;
        case kMbChoose:
        case kMbChooseOptional:  // the game's generator (the CRT's rand): DIALOG_RETURN_CHOICE_1 or _2 (0x4f0a36 / 0x4f0a44)
            app.wm->dialogReturn = app.state.game.rng.Next() % 2 == 0 ? 0x7809 : 0x780a;  // rng: GOG 0x4f09e5 0x4f0a23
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
    // The network arm (0x4f0937): g_remoteOn, no deadline, the net message handler asked to check
    // host: dialogNetHandler - CDPlayHeroes::getNetMsgHandler GOG 0x5537a0 (DialogNetCheck)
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
    // host: Time — GameTime::get GOG 0x4f82e0 (Ui::Time / ElapsedSince / IsPast: the app's clock)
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
    // g_waitDialogActive (set while the box waits) is read by nothing ported.
    TheApp().PollSound();  // pollSound GOG 0x4ed490: first, for every message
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
    const HdWindow::DialogScope hdScope(platform.hd, a.type);
    if (onNormalDialog) onNormalDialog(a);
    const auto answered = [this](int32_t r) {
        if (onNormalDialogAnswer) onNormalDialogAnswer(r);
        return r;
    };
    if (!NormalDialogClosable(a.type)) {  // a caller's mistake: never a box the player cannot leave
        Log("normalDialog of type " + std::to_string(a.type) + " has no way to close it: " + a.text);
        return answered(wm->dialogReturn = kReturnOk);
    }
    if (!smallFont || !mediumFont) return answered(wm->dialogReturn = kReturnOk);
    NormalDialogInfo info = MakeNormalDialogInfo(ui, a.text.c_str(), a.type, a.x, a.y, a.res1, a.extra1, a.res2,
                                                 a.extra2, a.special, a.timeout, a.res3, a.extra3, *smallFont, this);
    CalculateNormalDialogSize(info, *mediumFont);
    return answered(DoNormalDialog(info));
}

void App::OpenSystemOptions() {
    namespace screens = h3::ui::screens;
    screens::SystemOptionsWorld o;
    o.config = &data.early.startup.prefs.config;
    o.tutorial = state.game.tutorial;
    o.writePrefs = [this] { WritePrefs(); };
    o.soundAvailable = av && av->SoundActive();
    o.clickSample = [this] { ClickSound(); };
    if (Av* sound = av.get()) {
        o.adjustMusicVolumes = [sound] { sound->AdjustMusicVolumes(); };
        o.adjustSoundVolumes = [sound] { sound->AdjustSoundVolumes(); };
    }
    // No network arms: no game runs under the menus, so there is no player record to change. HD's hooks are in the window
    // itself: its switch and the saved options are there over the menu too.
    o.russian = h3::content::Texts().GameLanguage() == h3::content::kRussian;
    if (!opt.headless)
        o.recording = RecordingCheck();
    o.setQuickCombat = [this](bool on) { SetHdSwitch("quickCombat", &h3::mod::Options::Hd::quickCombat, on, OwnSet::kAsk); };
    o.setSkipMapMessages = [this](bool on) { SetHdSwitch("skipMapMessages", &h3::mod::Options::Hd::skipMapMessages, on, OwnSet::kAsk); };
    h3::ui::menu::RunMenuSystemOptions(world, o);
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
    case RecordedDialog::kScreen: return 0;  // a screen call (the visit's VisitWorld::screen did it)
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
    for (const DialogIcon& icon : info.icons)
        if (icon.captionUndefined) {  // BT2-B4: a name read past its table in type_dialog_icon::set
            Log("normalDialog not reproduced: the caption of resource " + std::to_string(icon.resource) +
                " qualifier " + std::to_string(icon.qualifier) + " reads past its table: " + info.text);
            return wm->dialogReturn = kReturnOk;
        }
    const NormalDialogInfo& a = info;
    const std::string levelUpOr = data.general.size() > 5 ? data.general[5] : "";
    const std::vector<DialogWidgetSpec> specs = NormalDialogWidgets(info, *mediumFont, levelUpOr.c_str());
    // Inlined here: game::getLocalPlayer GOG 0x4ce9b0 (never null) and game::getLocalPlayerGamePos GOG 0x4cea20
    // (world.localPlayer, the player colours BuildNormalDialog broadcasts).
    // not ported: shutDown GOG 0x4f3690 - memError's (inlined) call when `new` of the box or a widget fails (an
    // allocation failure only).
    std::unique_ptr<DialogBox> box = BuildNormalDialog(ui, info, specs, world.localPlayer);
    // For this box alone: a replay's jump leaves an open box by an exception, and the next one would stand at its place.
    if (const auto at = std::exchange(popupAt, std::nullopt)) {
        box->fullScreen = true;
        box->x = at->first;
        box->y = at->second;
        box->played.reset();
    }
    lastBox = std::to_string(box->x) + "," + std::to_string(box->y) + " " + std::to_string(box->width) + "x" + std::to_string(box->height) + " " + info.text;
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
    const bool oldScroll = pointerScroll;
    // showPointer(1): a pointer hidden by the caller (a walk's hidePointer before its event) shown for the box
    // (ADV-F44), then setPointer(0, DEFAULT_SET).
    // drawing only: mouseManager::showPointer GOG 0x50d5b0 and setPointer GOG 0x50cca0 are App::ShowPointer /
    // drawing only: App::SetPointer (the platform's pointer).
    ShowPointer(true);
    SetPointer(0, 0);
    // videoPause GOG 0x5977a0 / videoResume GOG 0x597850 around the box: a video playing under it (the main menu's,
    // the tavern's) stops drawing into the screen and its sound is off while the box waits.
    VideoPause();
    NormalDialogSoloDeadline(times, dialogDeadline_);
    if (a.type == 6 || a.type == kMbWait)
        wm->DoDialog(box.get(), &App::WaitHandler, 0);
    else if (a.type == kMbPopup)
        wm->DoQuickView(box.get());
    else
        wm->DoDialog(box.get(), &App::NormalDialogHandler, 0);
    VideoResume();
    box.reset();
    SetPointer(oldFrame, oldSet);
    if (oldScroll) pointerScroll = true, pointerFrame = oldFrame, DrawPointerFrame();
    normalDialogWindow_ = savedWindow;
    dialogType_ = savedType;
    dialogSelection_ = savedSelection;
    return wm->dialogReturn;
}

// pollSound GOG 0x4ed490: h3::av::PollSound with the app as its host (the latch and both timers in pollState).
void App::PollSound() {
    struct Host : h3::av::PollSoundHost {
        App& a;
        explicit Host(App& app) : a(app) {}
        // drawing only: mouseManager::checkUpdate GOG 0x50d680 - the software pointer's move (the platform draws it).
        void CheckMouseUpdate() override {}
        // host: Time - GameTime::get GOG 0x4f82e0 (the app's clock)
        uint32_t Time() override { return a.Time(); }
        int32_t CombatActive() override { return a.combatActive ? *a.combatActive : 0; }
        bool ColorCyclingEnabled() override { return a.colorCyclingEnabled; }
        bool HasSprite(h3::av::CycleSprite s) override { return a.hasCycleSprite && a.hasCycleSprite(s); }
        void ColorCycle(h3::av::CycleSprite s, int32_t first, int32_t last) override {
            if (a.colorCycle) a.colorCycle(s, first, last);  // CSprite::ColorCycle GOG 0x47bcd0
        }
        // host: onPoll - pollRemote GOG 0x5546b0 (the adventure screen's PollRemote)
        void PollRemote() override {
            if (a.onPoll) a.onPoll();
        }
        // host: onTurnWarning - CTurnDuration::checkForWarning GOG 0x557af0 (the adventure screen's TurnTimerPoll)
        void CheckTurnWarning() override {
            if (a.onTurnWarning) a.onTurnWarning();
        }
    } host(*this);
    // A nested poll (the 60 ms arm's handlers pump their own waits) sees the latch set and returns.
    h3::av::PollSound(pollState, host);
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
// ui only: TQuickTownWindow::quickWindowWait GOG 0x530d30 (right mouse) is ui::screens::ViewArmy's DoQuickView.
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
    if (h3::mod::Current().hd.loaded)
        h3::ui::screens::HdViewArmyArguments(state.game.heroes, group, t, world.localPlayer, h, showDismiss);
    world.refused = false;
    // Inlined here (town::ViewArmyUpgrade): town::upgradedDwellingID GOG 0x5c14a0 (dwelling + kDwellingUpgradeStep)
    // Inlined here (town::ViewArmyUpgrade): UpgradedCreatureType GOG 0x47b1a0 (town::UpgradedCreature)

    // Inlined here: armyGroup::dismiss GOG 0x44ab60 (town::ViewArmyResult's DISMISS_ID arm: the slot's type -1, count 0).
    h3::ui::screens::ViewArmy(world, group, slot, h, t, x, y, showDismiss, rightMouse);
    if (world.refused) Log("game::viewArmy met what is not reproduced (line " + std::to_string(world.refusedAt) + ")");
}
// game::showMoraleInfo GOG 0x4f32a0 (hero, mbType): the box of ScreenWorld::MoraleInfoDialog.
void App::MoraleInfo(int hero, int type) {
    // host: RunNormalDialog — normalDialog GOG 0x4f6570 (the morale box)
    h3::ui::screens::NormalDialogArgs a;
    a.type = type;
    if (hero < 0 || size_t(hero) >= state.game.heroes.size() || !world.MoraleInfoDialog(state.game.heroes[size_t(hero)], a))
        return Stub("showMoraleInfo: refused");
    RunNormalDialog(a);
}
// game::showLuckInfo GOG 0x4f3540 (hero, mbType).
void App::LuckInfo(int hero, int type) {
    // host: RunNormalDialog — normalDialog GOG 0x4f6570 (the luck box)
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
    if (h3::ui::screens::HdQuestLogOn(*world.ui)) {
        h3::mod::NoteChange("HD.SoD.QuestLog");
        const std::optional<uint32_t> origin = h3::ui::screens::DoHdQuestLog(world, questLog, pointerFrame, pointerSet);
        if (origin && questLog.moveView) questLog.moveView(*origin);
    } else {
        h3::ui::screens::DoQuestLog(world, questLog, player);
    }
    if (world.refused) Log("the quest log met what is not reproduced (line " + std::to_string(world.refusedAt) + ")");
}
// The screens' TQuickHeroWindow(hero, ViewAll) with quickWindowWait: the town screen's portraits put it at (0x140,
// 0x172) (townManager's right click), the hero screen's locators at (0x1a4, 0x172) (heroWindow's; HD's: ScreenPlace).
void App::QuickHero(int hero) {
    if (hero < 0 || size_t(hero) >= state.game.heroes.size()) {
        // OOR-12: townManager tests the town's visiting / garrison hero only against -1; getHero's &m_heroes[id] past
        // the heroes (a hacked map's or save's id) reads memory not modelled here: refused.
        Log("quickHero: the hero " + std::to_string(hero) + " past the heroes is not reproduced");
        return;
    }
    const h3::ui::screens::QuickViewWorld qw = QuickViews();
    h3::ui::screens::QuickHeroWindow w(qw, state.game.heroes[size_t(hero)], h3::ui::screens::QuickHeroWindow::kViewAll);
    const auto [x, y] = h3::ui::screens::QuickHeroWindow::ScreenPlace(ui, world.castleOpen != 0);
    w.x = x, w.y = y;
    wm->DoQuickView(&w);
}

void App::WritePrefs() {
    h3::game::WritePrefsToRegistry(data.early.startup.prefs, startupHost);
    ScreenPreferences();
}

namespace {
constexpr char kPreferences[] = "Preferences";  // of h3_game.ini
constexpr size_t kSectionRoom = 1u << 15;       // what the longest section takes
}

// The values the original keeps in the registry. A file without them (or a cut one): the first run's defaults.
void App::LoadPreferences() {
    std::vector<char> text(kSectionRoom);
    const DWORD n = GetPrivateProfileSectionA(kPreferences, text.data(), DWORD(text.size()),
                                              DataFileToRead(opt.userDir, "h3_game.ini").c_str());
    std::vector<std::pair<std::string, std::string>> values;
    for (const char* p = text.data(); p < text.data() + n && *p; p += std::strlen(p) + 1) {
        const std::string line = p;
        const size_t eq = line.find('=');
        if (eq != std::string::npos) values.emplace_back(line.substr(0, eq), line.substr(eq + 1));
    }
    constexpr size_t kWhole = 30;  // writePrefs' numbers
    if (values.size() >= kWhole) startupHost.PresetIniValues(values);
    startupHost.written = [this] {
        const std::string path = DataFileToUpdate(opt.userDir, "h3_game.ini");
        std::ifstream in(path, std::ios::binary);
        const std::string old((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        in.close();
        const std::string now = SetIniValues(old, kPreferences, startupHost.IniValues());
        if (now == old) return;
        std::ofstream f(path, std::ios::binary | std::ios::trunc);
        f << now;
        if (!f) Log("preferences: cannot write " + path);
    };
}

// The preferences the screens read as their world's: the spell book's page videos, the towns' outlines.
void App::ScreenPreferences() {
    const h3::game::Config& c = data.early.startup.prefs.config;
    world.animateSpellBook = c.animateSpellBook != 0;
    world.townOutlines = c.townOutlines != 0;
}

h3::ui::screens::QuickViewWorld App::QuickViews() {
    h3::ui::screens::QuickViewWorld qw;
    qw.screens = &world;
    constexpr uint32_t kCreatureTableGog = 0x6703b8;  // akCreatureTypeTraits: the AI value of the record before it
    qw.aiValueBeforeTable = int32_t(data.exe.U32(kCreatureTableGog - 0x74 + 0x40));  // the same address in the ENG HD exe
    for (int p = 0; p < 8; ++p)
        qw.alignment[size_t(p)] = h3::ui::menu::SetupI32(lobby.setup, h3::ui::menu::setup::kAlignment + 4 * size_t(p));
    qw.setupRecord = &lobby.setup;     // an Expert disguise of a hacked owner 8..127 reads past m_alignment (TH-F10)
    qw.header = &state.game.map.header;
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
    HostEffect(fx::VideoPlay(index, x, y, -1, -1));
    if (av && av->VideoActive()) {
        av->VideoPlay(index, x, y, -1, -1);
        return;
    }
    Stub("videoPlay " + std::to_string(index));
}
void App::VideoOpen(int id, int x, int y, int w, int h, int loop, int autoDraw, int advance) {
    HostEffect(fx::VideoOpen(id, x, y, w, h, loop));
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
    // not ported: shutDown GOG 0x4f3690 - WM_CLOSE's fall-through into WM_DESTROY / WM_QUIT (shutDown(0)): the process
    // ends; here Platform::Pump throws QuitRequested and App::Run ends the game.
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
    HostEffect(fx::VideoRestart());
    if (av) av->VideoRestart();
}
// The tavern's button and HD's town key: TThievesGuildWindow(numGuilds) run modally.
void App::ThievesGuild(int numGuilds) { h3::ui::screens::RunThievesGuild(world, numGuilds); }
// heroView GOG 0x4e1800 for the screens (the town screen, the hero meeting, the overview, the tavern, the thieves'
// guild): ui::screens::HeroViewFramed around the window, with the adventure game's hooks (heroViewHooks).
// host: dismissed - TAdventureMapWindow::updateHeroLocators GOG 0x4032e0 (-1, 1, 1) after a dismissal (HumanTurn::
// HeroViewDismissed's heroLostShown).
int App::HeroView(int hero, int noDismiss, int alreadyFaded, bool quickView) {
    static h3::ui::screens::HeroScreenState screenState;
    h3::ui::screens::HeroViewFrame f = heroViewHooks;
    f.game = &state.game;
    f.tables = &data.heroTables;
    f.currentPlayer = world.currentPlayer;
    f.localPlayer = world.localPlayer;
    for (int p = 0; p < h3::game::kPlayerCount; ++p) f.localHuman[size_t(p)] = uint8_t(world.LocalHuman(p));
    screenState.viewOnly = f.viewOnly = lookOnly;
    f.window = [&] {
        h3::ui::screens::RunHeroView(world, screenState, hero, noDismiss, quickView);
        return wm ? wm->dialogReturn : 0;
    };
    const int r = h3::ui::screens::HeroViewFramed(f, hero, alreadyFaded, quickView);
    if (r < 0) Log("heroView met what is not reproduced");
    if (onHeroViewDone) onHeroViewDone();
    return r == 1 ? 1 : 0;
}
void App::LookAtHero(int hero) {
    const int frame = pointerFrame, set = pointerSet;
    SetPointer(0, 0);
    const bool was = std::exchange(lookOnly, true);
    HeroView(hero, 0, 0, false);
    lookOnly = was;
    SetPointer(frame, set);
}
// SoD_SP's window of a tavern on the map (0x100214f0, 0x10021690).
void App::LookAtTavern() {
    const int frame = pointerFrame, set = pointerSet;
    SetPointer(0, 0);
    int shown = -1;
    h3::ui::screens::RunTavern(world, true, shown, true);
    SetPointer(frame, set);
}
// quickViewRecruit GOG 0x551780: the right click on a dwelling (the creature and its stock).
void App::QuickViewRecruit(int creature, int count) { h3::ui::screens::QuickViewRecruit(world, creature, count); }
// The town screen's TQuickTownWindow(town, ViewAll) at (0x208, 0x172) with quickWindowWait.
void App::QuickTown(int town) {
    if (town < 0 || size_t(town) >= state.game.towns.size()) {  // TQuickTownWindow(NULL / past m_towns): BT-Q8-4
        world.Refuse(__LINE__);
        return;
    }
    const h3::ui::screens::QuickViewWorld qw = QuickViews();
    h3::ui::screens::QuickTownWindow w(qw, state.game.towns[size_t(town)], h3::ui::screens::QuickTownWindow::kViewAll);
    w.x = 0x208;
    w.y = 0x172;
    wm->DoQuickView(&w);
}
// townManager::doUniversity GOG 0x5d2da0's window: the Conflux's Magic University over the hero (the four schools).
// ui only: CAdvPopup::~CAdvPopup GOG 0x41b120 is the university window's end (ui::screens::RunTownUniversity).
void App::University(int hero) {
    if (hero < 0 || size_t(hero) >= state.game.heroes.size()) return Stub("type_university_window: no hero");
    h3::ui::screens::RunTownUniversity(world, hero);
}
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
// ResourceManager::GetSample GOG 0x55c720 loads the sample whether or not a sound device is open: without one a
// sample of the name with no data stands in (it names the host effect; nothing plays it).
void* App::GetSample(const char* name) {
    if (av) return av->GetSample(name);
    noDeviceSamples_.push_back(std::make_unique<h3::res::SampleResource>(name ? name : ""));
    return noDeviceSamples_.back().get();
}
void App::MemorySample(void* sample) { SoundMemorySample(static_cast<h3::res::SampleResource*>(sample)); }
void App::StopSample(void* sample) {
    if (av && sample) av->StopSample(static_cast<h3::res::SampleResource*>(sample)->hsample);
}
void App::DisposeSample(void* sample) {
    if (av) {
        av->DisposeSample(static_cast<h3::res::SampleResource*>(sample));
        return;
    }
    for (auto it = noDeviceSamples_.begin(); it != noDeviceSamples_.end(); ++it)
        if (it->get() == sample) {
            noDeviceSamples_.erase(it);
            return;
        }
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
void App::StartMusic(const char* name) { SoundStartMp3(name, 0, true); }
uint32_t App::ChatMemorySample(int sample) {
    static constexpr const char* kNames[] = {nullptr, "chat.wav", "playexit.wav", "sysmsg.wav", "timeover.wav",
                                             "playcome.wav"};
    if (sample <= 0 || size_t(sample) >= std::size(kNames)) return 0;
    {
        // The request as memorySample receives it: the chat manager's samples keep sample::sample's channel, volume
        // and loop count (a record with or without the playback host).
        const h3::res::SampleResource defaults(kNames[sample]);
        SoundMemorySampleNamed(kNames[sample], defaults.param0, defaults.param1, defaults.param2);
    }
    if (!av) return 0;
    h3::res::SampleResource* s = av->GetSample(kNames[sample]);
    if (!s) return 0;
    chatHandles.push_back(av->MemorySample(s));
    return uint32_t(chatHandles.size());
}
bool App::ChatSamplePlaying(uint32_t handle) {
    constexpr int16_t kInfoPlaying = 4;  // SAMPLE_INFO_PLAYING
    return av && handle && handle <= chatHandles.size() && av->SampleInfo(chatHandles[handle - 1], kInfoPlaying) != 0;
}

// loadPlaySample(name): the sample plays on; the handle is an index of playedSamples.
int32_t App::LoadPlaySample(const char* name) {
    const h3::av::Sample2 s = SoundLoadPlaySample(name);
    if (!av) return -1;
    playedSamples.push_back(s);
    return int32_t(playedSamples.size() - 1);
}
// waitEndSample(sample, -1): until it stops (4 s at most), the window messages and the poll on; then released.
void App::WaitEndSample(int32_t sample) {
    if (!av || sample < 0 || size_t(sample) >= playedSamples.size()) return;
    const h3::av::Sample2 s = playedSamples[size_t(sample)];
    playedSamples[size_t(sample)] = {};
    av->WaitEndSample(s, -1);
}

// --- the lobby's files ---
// The maps are the game folder's (read only); the saved games and the generated maps are our folder's.

namespace {
// "maps" or one of its folders ("maps\a": HD's folders).
bool UnderMaps(const std::string& dir) {
    constexpr size_t kLength = 4;
    return _strnicmp(dir.c_str(), "maps", kLength) == 0 && (dir.size() == kLength || dir[kLength] == '\\');
}
std::string Dir(const App& a, const std::string& dir) {
    if (UnderMaps(dir) && !a.opt.mapsDir.empty()) return a.opt.mapsDir + dir.substr(4);
    if (UnderMaps(dir) || dir.empty()) return a.opt.gameDir + (dir.empty() ? "" : "\\" + dir);
    return a.opt.userDir + "\\" + dir;
}
}  // namespace

// HD_SOD 0x01038540: the file of the game's setup record (+0x1f6d9 the name, +0x1f7d4 the folder).
bool App::MapFileGone() {
    namespace setup = h3::ui::menu::setup;
    if (lobby.inCampaign) return false;  // g_inCampaign
    const h3::ui::menu::SetupOptions r = GameSetup();  // what RestartGame starts again
    const auto text = [&r](size_t at, size_t size) {
        const char* s = reinterpret_cast<const char*>(r.data() + at);
        return std::string(s, strnlen(s, size));
    };
    const std::string path = Dir(*this, text(setup::kPath, setup::kPathSize)) + "\\" + text(setup::kFilename, setup::kFilenameSize);
    return GetFileAttributesA(path.c_str()) == INVALID_FILE_ATTRIBUTES;
}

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

std::vector<std::string> App::FindFolders(const std::string& dir) {
    std::vector<std::string> out;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((Dir(*this, dir) + "\\*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) out.push_back(fd.cFileName);
    while (FindNextFileA(h, &fd));
    FindClose(h);
    return out;
}

bool App::FolderExists(const std::string& dir) {
    return GetFileAttributesA(Dir(*this, dir).c_str()) != INVALID_FILE_ATTRIBUTES;
}

std::string App::DiskDir(const std::string& dir) const { return Dir(*this, dir); }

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

const char* App::GameVersion() {
    if (!gameVersionRead) {
        gameVersionRead = true;
        app::FileVersionInfo info(opt.exePath.c_str());
        std::string productVersion;
        gameVersionText = info.GetVersionInfo("ProductVersion", &productVersion) ? productVersion.c_str() : "";
    }
    return gameVersionText.c_str();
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

std::string App::HdFile(const std::string& path) const {
    const std::string* loose = h3::res::LooseFilesOf(data.rc).Find(path.c_str());
    return loose ? *loose : path;
}

bool App::ReadGz(const std::string& dir, const std::string& name, std::vector<uint8_t>& out, size_t* errorAt, size_t most) {
    h3::map::GzMapFile f;
    if (!f.Open(HdFile(Dir(*this, dir) + "\\" + name))) return false;
    uint8_t buf[4096];
    while (out.size() < most) {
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
    if (UnderMaps(dir)) return;  // never in the game folder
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
