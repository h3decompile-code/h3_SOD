// h3_game's entry point (WinMain 0x4f8170's role): the options, the game folder (read only), the exe whose data
// sections hold the constant tables, our writable folder, then App::Run.
//
// The game folder: --game, else the folder h3_game.exe lies in or the current folder when it holds Data\H3bitmap.lod
// (a copy dropped into an installed game), else H3_ORIGINAL_DIR, else the build's own (not in a portable build).
// The tables' exe: --exe, else H3_GOG_EXE, else the game folder's English exe (GOG Complete's HEROES3.EXE or HD Mod's
// regenerated one), else the build's reference copy (not in a portable build). Configure with -DH3_GAME_PORTABLE=ON
// to leave the build machine's paths out (a binary to give away). Saves go to the game folder's Games, as the
// original's (--user DIR to put them elsewhere); our own files (the log h3_game.log: --log FILE; the ini files) in its
// H3SOD_Data folder (app/data_folder.h).
//
//   h3_game [--game DIR] [--exe FILE] [--user DIR] [--scale X] [--script FILE] [--log FILE] [--hidden] [--menu]
//           [--time-limit MS] [--map FILE (the lobby's map selected first)] [--maps DIR] [--sound | --nosound] [--mute]
//           [--first-run] [--output gdi|d3d11] [--filter nearest|linear|sharp|<HD's name>] [--display window|full]
//           [--fullscreen 0|1] [--vsync 0|1] [--fps 0|1 (a frame counter in the corner)] [--control PIPE]
//           [--mods DIR (the mod packages; default <game>\H3SOD_Data\Mods)]
//           [--resolution WxH] [--color-depth 16|32] [--record DIR] (both over the settings' own) [--rng-trace FILE (every draw of the generator: tests)]
//           [--help] [-- the game's command line]
// --menu: the exe's menu bar on the window (hidden by default; its menus are loaded and kept up to date either way).
// The output options override the [Output] section of H3SOD_Data\h3_game.ini in the writable folder
// (re/notes/gpu-output.md).
// Sound and video play through the game folder's MSS32 / SMACKW32 / BINKW32 with a visible window (--sound: also with
// a hidden one, then always muted; --mute: silent, the mixer still runs; --nosound: never). --first-run: the
// original's first start (the Bink speed test, the intro unskippable). --control PIPE: the control API (queries of the
// game's state, input as a player's) on the local named pipe \\.\pipe\PIPE, for h3_mcp and scripts
// (re/notes/mcp-control.md); off by default.
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <string>

#include "app/app.h"
#include "app/data_folder.h"
#include "app/replay/player.h"
#include "app/texts.h"
#include "app/win.h"
#include "h3/content/text.h"
#include "h3/core/random.h"

namespace {
std::string Env(const char* name) {
    const char* v = std::getenv(name);
    return v ? v : "";
}
bool Exists(const std::string& p) {
    std::error_code ec;
    return !p.empty() && std::filesystem::exists(p, ec);
}
uintmax_t FileSize(const std::string& p) {
    std::error_code ec;
    const uintmax_t n = std::filesystem::file_size(p, ec);
    return ec ? 0 : n;
}
// The English SoD 3.2 builds whose tables we read: GOG Complete's HEROES3.EXE and the exe HD Mod regenerates from it.
constexpr uintmax_t kGogExeSize = 2732032u;
constexpr uintmax_t kHdExeSize = 2826240u;
bool IsGameFolder(const std::string& d) { return Exists(d + "\\Data\\H3bitmap.lod"); }
std::string ExeFolder() {
    char path[MAX_PATH];
    GetModuleFileNameA(nullptr, path, MAX_PATH);
    return std::filesystem::path(path).parent_path().string();
}
// The game folder's English exe, or "".
std::string FindTablesExe(const std::string& game) {
    for (const char* name : {"HEROES3.EXE", "_HD3_Data\\Heroes3.exe", "Heroes3 HD.exe"}) {
        const std::string p = game + "\\" + name;
        const uintmax_t n = FileSize(p);
        if (n == kGogExeSize || n == kHdExeSize) return p;
    }
    return "";
}
// h3_game is a GUI program (no console window of its own). Started from a terminal it writes to that terminal (the
// parent's console attached); started from Explorer there is no console and the log file (h3_game.log) keeps the
// lines. Standard handles the parent redirected (a pipe, a file) are kept as they are.
bool g_console = false;
void AttachParentConsole() {
    const auto missing = [](DWORD id) {
        const HANDLE h = GetStdHandle(id);
        return h == nullptr || h == INVALID_HANDLE_VALUE;
    };
    const bool out = missing(STD_OUTPUT_HANDLE), err = missing(STD_ERROR_HANDLE);
    if (!out && !err) {
        g_console = true;
        return;
    }
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) return;
    FILE* f = nullptr;
    if (out) freopen_s(&f, "CONOUT$", "w", stdout);
    if (err) freopen_s(&f, "CONOUT$", "w", stderr);
    g_console = true;
}
// A message for the player: the console when there is one, else a message box (a copy started by a double click).
void Tell(const std::string& text, bool error) {
    std::fprintf(error ? stderr : stdout, "%s\n", text.c_str());
    if (!g_console)
        MessageBoxW(nullptr, app::Widen(text).c_str(), L"h3_game", MB_OK | (error ? MB_ICONERROR : MB_ICONINFORMATION));
}
const char kUsage[] =
    "h3_game [--game DIR] [--exe FILE] [--user DIR] [--scale X] [--script FILE] [--log FILE] [--hidden] [--menu]\n"
    "        [--time-limit MS] [--seed N] [--map FILE] [--maps DIR] [--sound | --nosound] [--mute] [--first-run]\n"
    "        [--output gdi|d3d11] [--filter nearest|linear|sharp|<HD's name>] [--display window|full] [--fullscreen 0|1]\n"
    "        [--vsync 0|1] [--fps 0|1] [--control PIPE] [--mods DIR]\n"
    "        [--resolution WxH] [--window-size WxH] [--color-depth 16|32]\n"
    "        [--record FOLDER] [--replay RECORDING [--replay-attempt N] [--replay-from STEP] [--replay-to STEP] "
    "[--replay-speed 0..5]\n"
    "        [--replay-compact 0|1] [--replay-playing]]\n"
    "        [--rng-trace FILE] [--help] [-- the game's command line]";
// Errors go to the console and, unless the run is unattended, to a message box (a copy started by a double click).
int Fail(const app::Options& o, const std::string& text) {
    std::fprintf(stderr, "%s\n", text.c_str());
    if (!o.hidden && o.scriptFile.empty())
        MessageBoxW(nullptr, app::Widen(text).c_str(), L"h3_game", MB_OK | MB_ICONERROR);
    return 1;
}
// --rng-trace FILE: every draw and seed of the game's generator, one line each (tests/layout_smoke.cpp: the same draws
// in the same order at every resolution). "shown": a draw of the pictures' own stream (Random::shown), no part of the game.
class RngTrace : public h3::RandomObserver {
public:
    explicit RngTrace(const std::string& path) : file_(std::fopen(path.c_str(), "w")) {}
    ~RngTrace() {
        h3::Random::observer = nullptr;
        if (file_) std::fclose(file_);
    }
    RngTrace(const RngTrace&) = delete;
    RngTrace& operator=(const RngTrace&) = delete;
    void Drawn(const h3::Random& from, bool ranged, int lo, int hi, int result, const void* caller) override {
        if (file_) std::fprintf(file_, "%s%s %d %d %d @%x\n", &from == h3::Random::shown ? "shown " : "", ranged ? "range" : "rand", lo, hi, result, Offset(caller));
    }
    void Seeded(const h3::Random&, uint32_t seed, const void* caller) override {
        if (file_) std::fprintf(file_, "seed %u @%x\n", unsigned(seed), Offset(caller));
    }

private:
    static unsigned Offset(const void* p) { return unsigned(uintptr_t(p) - uintptr_t(GetModuleHandleA(nullptr))); }
    std::FILE* file_;
};
// A crash is reported with its address in the module (the map file gives the function).
LONG __stdcall CrashFilter(EXCEPTION_POINTERS* e) {
    HMODULE m = GetModuleHandleA(nullptr);
    const uintptr_t at = uintptr_t(e->ExceptionRecord->ExceptionAddress);
    std::fprintf(stderr, "crash: code %08lx at %08x (module offset %08x)\n", e->ExceptionRecord->ExceptionCode,
                 unsigned(at), unsigned(at - uintptr_t(m)));
    if (app::App* a = app::CurrentApp()) {
        char line[160];
        std::snprintf(line, sizeof line, "crash: code %08lx at module offset %08x", e->ExceptionRecord->ExceptionCode,
                      unsigned(at - uintptr_t(m)));
        a->Log(line);
        // A crude backtrace: the stack's words that point into the module's code (return addresses and leftovers).
        const uintptr_t base = uintptr_t(m);
#if defined(_M_X64)
        const uintptr_t* sp = reinterpret_cast<const uintptr_t*>(uintptr_t(e->ContextRecord->Rsp));
#else
        const uintptr_t* sp = reinterpret_cast<const uintptr_t*>(uintptr_t(e->ContextRecord->Esp));
#endif
        std::string trace = "stack:";
        int found = 0;
        for (int i = 0; i < 2048 && found < 24; ++i) {
            MEMORY_BASIC_INFORMATION mi;
            if (i % 1024 == 0 && (!VirtualQuery(sp + i, &mi, sizeof mi) || mi.State != MEM_COMMIT)) break;
            const uintptr_t v = sp[i];
            if (v > base + 0x1000 && v < base + 0x400000) {
                char b[16];
                std::snprintf(b, sizeof b, " %06x", unsigned(v - base));
                trace += b;
                ++found;
            }
        }
        a->Log(trace);
        a->Log("the last box: " + a->lastBox);
    }
    return EXCEPTION_EXECUTE_HANDLER;
}
}  // namespace

// WinMain GOG 0x4f7a30's role: the options, then App::Run (earlySetup, the window, oldmain).
// not ported: the single-instance event ("Heroes III", CreateEventA) and its "already running" box — the platform's
// not ported: appInit (inlined; RegisterClassA / CreateWindowExA at the configured place) — app::Platform::Create
// not ported: initGraphics GOG 0x6014e0 (DirectDraw) and initImmMouse GOG 0x4b6890 — the platform's window and pointer
int main(int argc, char** argv) {
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
    SetUnhandledExceptionFilter(&CrashFilter);
    AttachParentConsole();
    app::Options o;
    std::string rngTrace;
    const auto replay = [&o]() -> app::replay::PlayOptions& {
        if (!o.replay) o.replay = std::make_shared<app::replay::PlayOptions>();
        return *o.replay;
    };
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--game") o.gameDir = next();
        else if (a == "--exe") o.exePath = next();
        else if (a == "--user") o.userDir = next();
        else if (a == "--scale") o.output.scale = next();         // how much larger than the game the picture is
        else if (a == "--window-scale") o.output.windowScale = next();
        else if (a == "--full-scale") o.output.fullScale = next();
        else if (a == "--resolution") o.output.resolution = next();   // WxH, what the game draws
        else if (a == "--color-depth") o.output.colorDepth = next();  // 16 or 32
        else if (a == "--script") o.scriptFile = next();
        else if (a == "--log") o.logFile = next();
        else if (a == "--hidden") o.hidden = true;
        else if (a == "--first-start") o.firstStart = true;
        else if (a == "--recommended-output") o.recommendedOutput = true;
        else if (a == "--menu") o.menuBar = true;
        else if (a == "--sound") o.sound = true;
        else if (a == "--nosound") o.noSound = true;
        else if (a == "--mute") o.mute = true;
        else if (a == "--first-run") o.firstRun = true;
        else if (a == "--time-limit") o.timeLimitMs = std::atoi(next().c_str());
        else if (a == "--seed") {
            o.fixedSeed = true;
            o.seed = uint32_t(std::strtoul(next().c_str(), nullptr, 0));
        }
        else if (a == "--rng-trace") rngTrace = next();
        else if (a == "--map") o.mapFile = next();
        else if (a == "--output") o.output.mode = next();
        else if (a == "--filter") o.output.filter = next();
        else if (a == "--fullscreen") o.output.fullscreen = next();
        else if (a == "--display") o.output.display = next();
        else if (a == "--vsync") o.output.vsync = next();
        else if (a == "--system-cursor") o.output.systemCursor = next();
        else if (a == "--dark-transitions") o.output.darkTransitions = next();
        else if (a == "--window-size") o.output.windowSize = next();  // WxH, the picture on the screen
        else if (a == "--fps") o.output.fps = next();
        else if (a == "--maps") o.mapsDir = next();
        else if (a == "--control") o.controlPipe = next();
        else if (a == "--record") o.recordFolder = next();
        else if (a == "--recycle-to") o.recycleFolder = next();
        else if (a == "--replay")
            replay().folder = next();
        else if (a == "--replay-new-process")
            replay().newProcess = true;
        else if (a == "--replay-save")
            replay().save = next();
        else if (a == "--replay-attempt")
            replay().attempt = std::atoi(next().c_str()) - 1;
        else if (a == "--replay-from")
            replay().from = std::atoi(next().c_str());
        else if (a == "--replay-from-turn")
            replay().fromTurn = std::atoi(next().c_str());
        else if (a == "--replay-to")
            replay().to = std::atoi(next().c_str());
        else if (a == "--replay-to-turn")
            replay().toTurn = std::atoi(next().c_str());
        else if (a == "--replay-to-part")
            replay().toPart = std::atoi(next().c_str());
        else if (a == "--replay-to-action")
            replay().toAction = std::atoi(next().c_str());
        else if (a == "--replay-speed")
            replay().speed = std::atoi(next().c_str());
        else if (a == "--replay-reveal")
            replay().reveal = next() != "0";
        else if (a == "--replay-compact")
            replay().compact = next() != "0";
        else if (a == "--replay-playing")
            replay().playing = true;
        else if (a == "--replay-index")
            replay().indexOnly = true;
        else if (a == "--replay-remake")
            replay().indexOnly = true, replay().remake = next();
        else if (a == "--replay-commands")
            replay().commands = next();
        else if (a == "--viewer-commands")
            o.viewerCommands = next();
        else if (a == "--replay-commands-from")
            replay().commandsFrom = std::atoi(next().c_str());
        else if (a == "--take-window")
            replay().replaces = uintptr_t(std::strtoull(next().c_str(), nullptr, 0));
        else if (a == "--back-to")
            replay().backTo = uintptr_t(std::strtoull(next().c_str(), nullptr, 0));
        else if (a == "--window") {
            app::WindowPlacing& w = replay().place;
            int maximized = 0;
            std::sscanf(next().c_str(), "%d,%d,%d,%d,%d", &w.x, &w.y, &w.w, &w.h, &maximized);
            w.maximized = maximized != 0;
        } else if (a == "--mods")
            o.modsDir = next();
        else if (a == "--help" || a == "-h" || a == "/?") {
            Tell(kUsage, false);
            return 0;
        } else if (a == "--") {
            for (++i; i < argc; ++i) o.commandLine += std::string(o.commandLine.empty() ? "" : " ") + argv[i];
        } else {
            Tell("unknown option " + a + "\n\n" + kUsage, true);
            return 2;
        }
    }
    if (o.gameDir.empty()) {
        std::error_code ec;
        for (const std::string& d : {ExeFolder(), std::filesystem::current_path(ec).string(), Env("H3_ORIGINAL_DIR")})
            if (!d.empty() && IsGameFolder(d)) {
                o.gameDir = d;
                break;
            }
    }
#if defined(H3_ORIGINAL_DIR) && !defined(H3_GAME_PORTABLE)
    if (o.gameDir.empty()) o.gameDir = H3_ORIGINAL_DIR;
#endif
    for (char& c : o.gameDir)
        if (c == '/') c = '\\';
    if (o.gameDir.empty() || !Exists(o.gameDir + "\\Data")) {
        app::InitTexts("", "");
        return Fail(o, h3::content::CoreText("app.error.gameNotFound"));
    }
    app::InitTexts(o.gameDir, "");
    if (o.exePath.empty()) o.exePath = Env("H3_GOG_EXE");
    if (o.exePath.empty()) o.exePath = FindTablesExe(o.gameDir);
#if defined(H3_GOG_EXE) && !defined(H3_GAME_PORTABLE)
    if (o.exePath.empty() && Exists(H3_GOG_EXE)) o.exePath = H3_GOG_EXE;
#endif
    if (!Exists(o.exePath)) return Fail(o, h3::content::CoreText("app.error.exeNotFound", {{"folder", o.gameDir}}));
    // The writable folder: like the original, the game folder itself (its Games, Random_Maps, Maps, DATA), unless the
    // game folder is the build machine's reference copy (H3_ORIGINAL_DIR), which stays read only: then h3_user next to
    // the exe.
    if (o.userDir.empty()) {
        std::error_code ec;
        auto same = [&](const std::string& a, const std::string& b) {
            return !a.empty() && !b.empty() && std::filesystem::equivalent(a, b, ec);
        };
        bool reference = same(o.gameDir, Env("H3_ORIGINAL_DIR"));
#if defined(H3_ORIGINAL_DIR) && !defined(H3_GAME_PORTABLE)
        reference = reference || same(o.gameDir, H3_ORIGINAL_DIR);
#endif
        o.userDir = reference ? (std::filesystem::path(ExeFolder()) / "h3_user").string() : o.gameDir;
    }
    std::error_code ec;
    for (const char* d : {"Games", "Random_Maps", "Maps"}) std::filesystem::create_directories(std::filesystem::path(o.userDir) / d, ec);
    // A log by default (the reason a game stopped: a stub, a crash address): H3SOD_Data in the writable folder.
    if (o.replay) o.replay->log = o.logFile;
    if (o.logFile.empty() && o.replay) o.logFile = app::DataFileToWrite(o.userDir, app::replay::LogName(*o.replay));
    if (o.logFile.empty()) o.logFile = app::DataFileToWrite(o.userDir, "h3_game.log");
    app::App game(o);
    // The GOG exe's tables are read through the ENG->GOG address map.
    game.data.gog = std::filesystem::path(o.exePath).filename().string().find("GOG") != std::string::npos ||
                    FileSize(o.exePath) == kGogExeSize;
    std::unique_ptr<RngTrace> trace;
    if (!rngTrace.empty()) {
        trace = std::make_unique<RngTrace>(rngTrace);
        h3::Random::observer = trace.get();
    }
    return game.Run();
}
