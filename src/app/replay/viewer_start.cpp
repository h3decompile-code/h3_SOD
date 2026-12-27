// h3_game as a viewer of a recording: the start, the folder of its own, the way out of it into a game of the viewer's.
//
// The viewer writes nothing into the viewer's folder but what belongs to the recording (its viewer\ and comments.txt):
// the game's saves, settings and records of a watched game go to a folder of this process, removed at its end.
#include <algorithm>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>

#include "app/app.h"
#include "app/data_folder.h"
#include "app/gpu_output.h"
#include "app/graphics_model.h"
#include "app/replay/player.h"
#include "app/replay/text_code.h"
#include "app/texts.h"
#include "app/win.h"
#include "h3/content/text.h"
#include "h3/ui/sodsp_frames.h"

namespace app {

namespace fs = std::filesystem;

namespace {

constexpr const char* kWorkFolder = "replay_work";

std::string ReadText(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

// The folders of viewers that ended without tidying up.
void RemoveStale(const fs::path& all) {
    std::error_code ec;
    std::vector<fs::path> stale;
    for (const auto& e : fs::directory_iterator(all, ec)) {
        const DWORD id = DWORD(std::strtoul(e.path().filename().string().c_str(), nullptr, 10));
        const HANDLE process = id ? OpenProcess(SYNCHRONIZE, FALSE, id) : nullptr;
        const bool runs = process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT;
        if (process) CloseHandle(process);
        if (id && !runs && id != GetCurrentProcessId()) stale.push_back(e.path());
    }
    for (const fs::path& p : stale) fs::remove_all(p, ec);
}

OutputSettings UserOutput(const std::string& userDir) {
    std::vector<std::string> warnings;
    const Desktop desktop = Platform::PrimaryDesktop();
    OutputSettings o = ResolveOutputSettings(ReadOutputIni(DataFileToRead(userDir, "h3_game.ini")), {}, warnings,
                                             RecommendedOutput(desktop, true), desktop);
    o.window = FitWindowSize(o.window, desktop.monitor);
    return o;
}

// The lobby's part of loading a single player's game (LobbyWindow::BeginSavedGame, UpdatePlayerPositions): who is human
// and sits at this machine, and what the players are called, is not in the saved game.
void TakeSeat(App& app, int seat) {
    if (seat < 0 || seat >= h3::map::kPlayerCount) return;
    constexpr size_t kTextDefaultPlayerName = 469;  // genrltxt.txt: "Computer"
    const std::string computer = app.world.General(kTextDefaultPlayerName), human = app.viewer.player->HumanName(computer);
    for (int p = 0; p < h3::map::kPlayerCount; ++p) {
        const std::string& said = p == seat ? human : computer;
        std::array<char, 21>& name = app.state.game.players[size_t(p)].name;
        const size_t size = std::min(said.size(), name.size() - 1);
        std::memcpy(name.data(), said.c_str(), size);
        name[size] = 0;
    }
    for (int p = 0; p < h3::map::kPlayerCount; ++p) {
        app.state.game.players[size_t(p)].human = p == seat;
        app.world.playerIsLocal[size_t(p)] = p == seat;
    }
    auto& l = app.lobby;
    l.numHumanPlayers = 1;
    l.localGamePos = l.netLocalGamePos = l.currentPlayer = l.playerTurn = l.curWatchPlayer = seat;
    l.curPlayerBit = l.mapVisibilityBit = uint8_t(1 << seat);
    l.completeDrawEnabled = 1;
}

}  // namespace

void App::CannotView(const std::string& why) {
    Log("replay: " + why);
    if (!opt.hidden && !opt.replay->indexOnly)
        MessageBoxW(nullptr, Widen(h3::content::CoreText("replay.error.open", {{"reason", replay::ToUtf8(why)}})).c_str(), L"h3_game", MB_OK | MB_ICONERROR);
}

bool App::PrepareViewer() {
    viewer.player = std::make_unique<replay::Player>(*this, *opt.replay);
    std::string error;
    if (!viewer.player->Open(&error)) return CannotView(error), false;
    viewer.townEndOnce = [this] { return viewer.player && viewer.player->OldTownEnd(); };
    viewer.userDir = opt.userDir;
    const fs::path all = fs::path(DataFolder(opt.userDir)) / kWorkFolder,
                   own = all / std::to_string(GetCurrentProcessId());
    std::error_code ec;
    RemoveStale(all);
    for (const char* d : {"games", "Random_Maps", "Maps", "DATA", kDataFolderName}) fs::create_directories(own / d, ec);
    // The game's options are the recording's alone: what it does not name has the program's own default.
    const replay::Segment& s = viewer.player->SegmentToLoad();
    std::vector<const char*> settings{"h3_game.ini"};
    if (s.options.empty()) settings.push_back("h3_mod.ini");
    for (const char* name : settings) {
        const std::string users = DataFileToRead(opt.userDir, name);
        if (fs::exists(users, ec))
            fs::copy_file(users, own / kDataFolderName / name, fs::copy_options::overwrite_existing, ec);
    }
    opt.userDir = viewer.workDir = own.string();
    // The settings the recording was played with.
    if (!s.options.empty()) {
        std::vector<std::string> lines;
        std::istringstream in(viewer.player->OptionsOf(s));
        for (std::string line; std::getline(in, line);) {
            while (!line.empty() && line.back() == '\r') line.pop_back();
            if (!line.empty()) lines.push_back(line);
        }
        WriteModIni((own / kDataFolderName / "h3_mod.ini").string(), lines);
    }
    // The window, the scale and the size are those of the viewer's own game (its h3_game.ini is copied above) or of the copy before
    // this one (WindowArguments): the recorded clicks are moved to them (Player::Placed). The hidden copy that makes the list plays at
    // the recording's size.
    if (opt.output.resolution.empty() && opt.replay->indexOnly && s.width > 0 && s.height > 0)
        opt.output.resolution = std::to_string(s.width) + "x" + std::to_string(s.height);
    if (!opt.fixedSeed)
        opt.fixedSeed = true, opt.seed = 1;  // what an older recording does not say: at least always the same
    if (opt.replay->indexOnly) opt.output.mode = "gdi", opt.output.display = "window";
    return true;
}

void App::StartViewer() {
    replay::Player& player = *viewer.player;
    platform.PlaceWindow(opt.replay->place);
    player.Start();
}

void App::ViewRecording() {
    InitExecutive(*this);
    menuLoadGame = true;
    if (h3::mod::SodSpLoaded()) h3::ui::AddSodSpFrames(data.rc, h3::ui::FindSodSpArchive(data.gameDir));
    lobby.numHumanPlayers = 1;
    ShowPointer(false);
    SetPointer(0, 0);
    wm->colorCyclingOn = 1;
    StartViewer();
    data.rc.cache->keepSprites = true;
    if (SurfaceOutdated()) RebuildScreen();  // without the viewer's column
    // Every load begins as the program's first one: what a game leaves behind for the next is put back.
    const auto advFirst = advStatics;
    const auto aiFirst = aiStatics;
    const uint32_t seed = state.game.rng.State();
    for (;;) {
        gameCommand = -1;
        advStatics = advFirst, aiStatics = aiFirst;
        ClearHeroWorths(*this);
        state.game.rng.Seed(seed);
        viewer.player->SettingsOfSegment();
        startTurnOf = viewer.player->TurnToLoad();
        LoadGame(viewer.player->SaveToLoad());
        if (!gameReady) {
            Log("replay: the saved game does not load: " + viewer.player->SaveToLoad());
            viewer.failed = true;
            return;
        }
        lobby.inCampaign = state.game.campaign;
        viewer.player->Loaded();
        TakeSeat(*this, viewer.player->Seat());
        adventureControl = true;
        SoundStopAllSamples(true);
        if (onRunGame) onRunGame();
        RunAdventure(*this);
        UnloadProgressBar();
        if (viewer.player->TakeLoad()) {
            viewer.player->Start();
            continue;
        }
        if (viewer.player->Detached()) {  // the viewer's own game is over: left the way it was left
            using h3::ui::screens::SystemOptionsWindow;
            viewer.toLoad = gameCommand == SystemOptionsWindow::kLoadGame, viewer.quitsAll = gameCommand == SystemOptionsWindow::kQuit;
            return;
        }
        viewer.player->GameEnded();
        if (!viewer.player->TakeLoad()) return;
        viewer.player->Start();
    }
}

void App::LeaveViewer() {
    const std::string own = opt.userDir;
    opt.userDir = viewer.userDir;
    viewer.wholeMap = false;
    platform.closeQuestion = [this] { return viewer.quitsAll = CloseQuestion(); };
    platform.column = nullptr;
    platform.SetBoard({0, 0}, 0, 0);
    storedOutput = UserOutput(opt.userDir);
    platform.ApplyOutput(storedOutput);  // the surface follows where no window is open (SurfaceOutdated)
    Log("replay: the window goes on: " + platform.WindowText());
    ui.darkTransitions = platform.output.darkTransitions;
    if (redrawMapView && !battle && !viewer.overBattle) redrawMapView();
}

namespace replay {

constexpr const char* kAboutFile = "about.txt";

std::string LogName(const PlayOptions& o) {
    if (o.indexOnly) return "h3_replay_index.log";
    return o.replaces ? "h3_replay_next.log" : "h3_replay.log";
}

namespace {
// "20261225_185326": Recorder::NewLine's name.
}  // namespace

About ReadAbout(const std::string& folder) {
    About about;
    std::ifstream f(fs::path(folder) / kAboutFile, std::ios::binary);
    const std::pair<const char*, std::string*> keys[] = {
        {"title:", &about.title}, {"result:", &about.result}, {"why:", &about.why}, {"ask:", &about.ask}};
    constexpr const char* kMain = "main:";
    std::string* to = &about.result;  // a line without a key goes on with the last one
    for (std::string line; std::getline(f, line);) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
        if (line.rfind(kMain, 0) == 0) {
            about.main = line.find("yes") != std::string::npos;
            continue;
        }
        for (const auto& [key, text] : keys)
            if (line.rfind(key, 0) == 0) to = text, line.erase(0, std::strlen(key));
        line.erase(0, line.find_first_not_of(' ') == std::string::npos ? line.size() : line.find_first_not_of(' '));
        if (!line.empty()) *to += (to->empty() ? "" : " ") + line;
    }
    return about;
}

std::string About::Words() const {
    std::string all = FromUtf8(result);
    for (const auto& [key, text] : {std::pair{"replay.why", &why}, std::pair{"replay.ask", &ask}})
        if (!text->empty()) all += (all.empty() ? "" : "\n") + h3::content::CoreGameText(key) + " " + FromUtf8(*text);
    return all;
}


}  // namespace replay
}  // namespace app
