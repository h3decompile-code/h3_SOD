// The recordings behind the load window's tab "Replays": the one that leads to a save is found by the save's contents, and
// is watched in the viewer, a process of its own (it plays with the recording's settings, not with the viewer's), which draws
// inside this very window while the menu waits under it.
#include <algorithm>
#include <cstdio>
#include <ctime>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <utility>
#include <vector>

#include "app/app.h"
#include "app/data_folder.h"
#include "app/replay/clean_old.h"
#include "app/replay/next_copy.h"
#include "app/replay/packing.h"
#include "app/replay/player.h"
#include "app/replay/tape.h"
#include "app/win.h"
#include "h3/content/text.h"
#include "h3/ui/normal_dialog.h"

namespace app {

using h3::content::CoreGameText;

namespace {

constexpr DWORD kPollMs = 30;
constexpr int kPollsPerSegment = 4, kLastSegment = 18;  // the loading bar while the viewer gets ready

std::string Hex(uint64_t hash) {
    char text[17];
    std::snprintf(text, sizeof text, "%016llx", static_cast<unsigned long long>(hash));
    return text;
}

replay::Bytes FileBytes(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}

std::string SizeOf(uint64_t bytes) {
    constexpr double kMega = 1024 * 1024;
    char text[32];
    std::snprintf(text, sizeof text, "%.1f", std::max(0.1, double(bytes) / kMega));
    return text;
}

// What the window tells of the way to a save.
std::string About(const replay::Store& s, const replay::SaveMark& save) {
    std::vector<uint32_t> way;
    if (!s.Way(save.after, way)) return "";
    int steps = 0;
    uint32_t first = save.day;
    bool cheats = false;
    for (const uint32_t id : way) {
        const replay::Block& b = *s.Find(id);
        steps += int(b.steps), cheats |= (b.flags & replay::kHasCheat) != 0;
        if (b.day) first = std::min(first, b.day);
    }
    std::string text = CoreGameText(first == save.day ? "load.replay.day" : "load.replay.days", {{"first", int(first)}, {"last", int(save.day)}});
    text += "\n" + CoreGameText("load.replay.steps", {{"steps", steps}});
    text += "\n" + CoreGameText("load.replay.size", {{"size", SizeOf(s.Size())}});
    for (const replay::Block& b : s.Blocks()) {
        std::vector<uint32_t> whole;
        std::vector<std::string> lines;
        if (b.type != replay::BlockType::kEnd || !s.Way(b.after, whole) || !s.Text(b, lines)) continue;
        if (save.after && std::find(whole.begin(), whole.end(), save.after) == whole.end()) continue;
        text += "\n" + CoreGameText(std::find(lines.begin(), lines.end(), "result won") != lines.end() ? "load.replay.won" : "load.replay.lost");
        break;
    }
    if (cheats) text += "\n" + CoreGameText("load.replay.cheats");
    return text;
}

}  // namespace

std::string App::RecordingsFolder() const { return DataFolder(opt.userDir) + "\\Replays"; }

namespace {
replay::OldAttempts OldAttemptsOf(const App& a) {
    replay::OldAttempts o;
    o.recordings = a.RecordingsFolder();
    o.games = a.opt.userDir + "\\Games";
    o.notes = DataFileToWrite(a.opt.userDir, "replay_saves.txt");
    o.now = int64_t(std::time(nullptr));
    return o;
}
}  // namespace

void App::RecordingPlayed(const std::string& path) {
    if (!opt.headless && opt.recordFolder.empty()) replay::NotePlayed(OldAttemptsOf(*this), path);
}

void App::CleanRecording() {
    if (opt.headless || opt.replay || !opt.recordFolder.empty()) return;
    StopCleaning();
    cleaning = std::make_unique<Cleaning>();
    replay::OldAttempts o = OldAttemptsOf(*this);
    o.stop = &cleaning->stop;
    cleaning->thread = std::thread([o, told = &cleaning->told] {
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        try {
            *told = replay::CleanOldAttempts(o);
        } catch (const std::exception& e) {
            *told = std::string("old attempts: ") + e.what();
        }
    });
}

void App::StopCleaning() {
    if (!cleaning) return;
    cleaning->stop = true;
    cleaning->thread.join();
    if (!cleaning->told.empty()) Log(cleaning->told);
    cleaning.reset();
}

bool App::ReplaysListed() { return !opt.headless; }

h3::ui::menu::SaveReplay App::ReplayOf(const std::string& dir, const std::string& name) {
    const replay::Bytes bytes = FileBytes(DiskDir(dir) + "\\" + name);
    const replay::Found found = bytes.empty() ? replay::Found{} : replay::FindSave(RecordingsFolder(), replay::Fnv(bytes), bytes.size(), name);
    if (found.path.empty()) return {false, CoreGameText("load.replay.none")};
    replay::Store s;
    if (!s.Open(found.path, false)) return {false, CoreGameText("load.replay.broken")};
    if (!found.save.after) return {false, CoreGameText("load.replay.start"), int(found.save.day)};
    std::string about = About(s, found.save);
    if (about.empty()) return {false, CoreGameText("load.replay.broken")};
    return {true, std::move(about), int(found.save.day)};
}

App::Watched App::WatchReplay(const std::string& dir, const std::string& name) {
    if (opt.replay) return Watched::kNot;  // a watched game has this window open: what was pressed in it shows nothing more
    const replay::Bytes bytes = FileBytes(DiskDir(dir) + "\\" + name);
    const uint64_t hash = replay::Fnv(bytes);
    const replay::Found found = replay::FindSave(RecordingsFolder(), hash, bytes.size(), name);
    if (found.path.empty()) return Watched::kNot;
    // The viewer has its own music; what played here goes on after it.
    const std::function<void()> music = musicNow;
    SoundStopMp3();
    const Watched watched = WatchRecording(found.path, Hex(hash) + ":" + std::to_string(found.save.id));
    if (music) music();
    toMainMenu = watched == Watched::kClosed;
    return watched;
}

// The viewer's copies take each other's places (a jump back is a new process): each says that it is ready, and the last
// one is waited for.
App::Watched App::WatchRecording(const std::string& file, const std::string& save) {
    StopCleaning();
    const std::string window = std::to_string(uintptr_t(platform.Hwnd()));
    std::vector<std::string> args{"--game",
                                  opt.gameDir,
                                  "--exe",
                                  opt.exePath,
                                  "--user",
                                  opt.userDir,
                                  "--replay",
                                  file,
                                  "--replay-save",
                                  save,
                                  "--back-to",
                                  window,
                                  "--take-window",
                                  window};
    const std::vector<std::string> look = replay::WindowArguments(platform);
    args.insert(args.end(), look.begin(), look.end());
    if (!opt.modsDir.empty()) args.insert(args.end(), {"--mods", opt.modsDir});
    // It stands on a pause at its first step (no --replay-playing): the player starts it.
    if (!opt.viewerCommands.empty()) args.insert(args.end(), {"--replay-commands", opt.viewerCommands});
    if (opt.hidden) args.push_back("--hidden");
    if (opt.noSound) args.push_back("--nosound");
    if (opt.mute) args.push_back("--mute");
    HANDLE process = static_cast<HANDLE>(replay::RunSelf(args, false));
    if (!process) return Log("replays: the viewer does not start"), Watched::kNot;
    const HWND own = static_cast<HWND>(platform.Hwnd());
    // The list stays until the viewer is there; only when that takes long the game's loading screen says that something goes on. The
    // menu's picture is put back after it.
    constexpr ULONGLONG kLoadingAfter = 800;  // ms
    const ULONGLONG started = GetTickCount64();
    bool loading = false;
    h3::ui::Bitmap16& screen = *wm->Full();
    const size_t bytes = size_t(screen.Pitch()) * size_t(screen.Height());
    const std::vector<uint8_t> menu(screen.Bytes(0, 0), screen.Bytes(0, 0) + bytes);
    bool waiting = true, back = false;
    Watched watched = Watched::kNot;
    const auto comeBack = [&] {
        if (std::exchange(back, true)) return;
        if (loading) UnloadProgressBar();
        if (watched == Watched::kClosed) DrawMenuBackground();  // the main menu comes next: the list is not to be seen again
        else if (size_t(screen.Pitch()) * size_t(screen.Height()) == bytes) std::copy(menu.begin(), menu.end(), screen.Bytes(0, 0));
        wm->UpdateFull(0, 0, screen.Width(), screen.Height());
        platform.SetCopy(0);
    };
    platform.onWindowMessage = [&](unsigned msg, uintptr_t wp, intptr_t lp) {
        if (const DWORD id = DWORD(replay::ReadyProcess(msg, wp))) {
            if (const HANDLE next = OpenProcess(SYNCHRONIZE, FALSE, id)) {
                CloseHandle(process);
                process = next;
            }
            platform.SetCopy(uintptr_t(lp));
            waiting = false;
            return true;
        }
        if (replay::IsGivenBack(msg)) {
            waiting = false;
            const auto how = replay::Closed(wp);
            watched = how == replay::Closed::kFailed ? Watched::kNot : how == replay::Closed::kToLoad ? Watched::kToLoad : Watched::kClosed;
            comeBack();
            return true;
        }
        if (replay::IsToldToQuit(msg)) {
            ShowWindow(own, SW_HIDE);
            waiting = false;
            return back = platform.quit = true;
        }
        // Nothing reaches the menu meanwhile.
        return msg == WM_CLOSE || (msg >= WM_MOUSEFIRST && msg <= WM_MOUSELAST) ||
               (msg >= WM_KEYFIRST && msg <= WM_KEYLAST);
    };
    for (int polls = 1; replay::IsRunning(process); ++polls) {
        platform.DispatchMessages();
        // A copy waits for the window's answers: they are given at once.
        const auto rest = [&](DWORD ms) { MsgWaitForMultipleObjects(1, &process, FALSE, ms, QS_ALLINPUT); };
        if (waiting && !loading && GetTickCount64() - started >= kLoadingAfter) loading = true, ProgressBar(true);
        if (waiting && loading && polls % kPollsPerSegment == 0 && loadingBar.count < kLastSegment) ProgressBar(false);
        rest(kPollMs);
    }
    platform.DispatchMessages();  // a ready message of a copy that took over just now
    while (replay::IsRunning(process)) {
        platform.DispatchMessages();
        Sleep(kPollMs);
    }
    constexpr DWORD kTold = 1;  // it could not open the recording and has said why (CannotView)
    DWORD code = 0;
    GetExitCodeProcess(process, &code);
    CloseHandle(process);
    platform.onWindowMessage = nullptr;
    comeBack();
    input->Flush();
    Log(std::string("replays: back in the menu") + (watched == Watched::kToLoad ? ", to load" : watched == Watched::kNot ? ", nothing was shown" : ""));
    if (watched == Watched::kNot && code != kTold && !platform.quit) {
        h3::ui::screens::NormalDialogArgs a;
        a.text = h3::content::CoreGameText("load.replay.notShown"), a.type = h3::ui::kMbOk;
        RunNormalDialog(a);
    }
    return watched;
}

}  // namespace app
