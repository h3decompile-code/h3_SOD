// h3_game's entry point (WinMain 0x4f8170's role): the options, the game folder (read only), the exe whose data
// sections hold the constant tables, our writable folder, then App::Run.
//
// The game folder: --game, else the folder h3_game.exe lies in or the current folder when it holds Data\H3bitmap.lod
// (a copy dropped into an installed game), else H3_ORIGINAL_DIR, else the build's own (not in a portable build).
// The tables' exe: --exe, else H3_GOG_EXE, else the game folder's English exe (GOG Complete's HEROES3.EXE or HD Mod's
// regenerated one), else the build's reference copy (not in a portable build). Configure with -DH3_GAME_PORTABLE=ON
// to leave the build machine's paths out (a binary to give away). Saves go to the game folder's Games, as the
// original's (--user DIR to put them elsewhere); the log to h3_game.log there (--log FILE).
//
//   h3_game [--game DIR] [--exe FILE] [--user DIR] [--scale N] [--script FILE] [--log FILE] [--hidden]
//           [--time-limit MS] [--map FILE (the lobby's map selected first)] [--maps DIR] [--sound | --nosound] [--mute]
//           [--first-run] [--output gdi|d3d11] [--filter nearest|linear|sharp] [--fullscreen 0|1] [--vsync 0|1]
//           [--aspect 0|1] [--fps 0|1 (a frame counter in the corner)] [--control PIPE]
//           [--mods DIR (the mod packages; default <game>\Mods)] [--mod-labels cut|wrap]
//           [-- the game's command line]
// The output options override the [Output] section of h3_game.ini in the writable folder (re/notes/gpu-output.md).
// Sound and video play through the game folder's MSS32 / SMACKW32 / BINKW32 with a visible window (--sound: also with
// a hidden one, then always muted; --mute: silent, the mixer still runs; --nosound: never). --first-run: the
// original's first start (the Bink speed test, the intro unskippable). --control PIPE: the control API (queries of the
// game's state, input as a player's) on the local named pipe \\.\pipe\PIPE, for h3_mcp and scripts
// (re/notes/mcp-control.md); off by default.
#include "app/win.h"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <string>

#include "app/app.h"
#include "app/texts.h"
#include "h3/content/text.h"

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
// Errors go to the console and, unless the run is unattended, to a message box (a copy started by a double click).
int Fail(const app::Options& o, const std::string& text) {
    std::fprintf(stderr, "%s\n", text.c_str());
    if (!o.hidden && o.scriptFile.empty())
        MessageBoxW(nullptr, app::Widen(text).c_str(), L"h3_game", MB_OK | MB_ICONERROR);
    return 1;
}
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
    app::Options o;
    for (int i = 1; i < argc; ++i) {
        const std::string a = argv[i];
        auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
        if (a == "--game") o.gameDir = next();
        else if (a == "--exe") o.exePath = next();
        else if (a == "--user") o.userDir = next();
        else if (a == "--scale") o.scale = std::atoi(next().c_str());
        else if (a == "--script") o.scriptFile = next();
        else if (a == "--log") o.logFile = next();
        else if (a == "--hidden") o.hidden = true;
        else if (a == "--sound") o.sound = true;
        else if (a == "--nosound") o.noSound = true;
        else if (a == "--mute") o.mute = true;
        else if (a == "--first-run") o.firstRun = true;
        else if (a == "--time-limit") o.timeLimitMs = std::atoi(next().c_str());
        else if (a == "--map") o.mapFile = next();
        else if (a == "--output") o.output.mode = next();
        else if (a == "--filter") o.output.filter = next();
        else if (a == "--fullscreen") o.output.fullscreen = next();
        else if (a == "--vsync") o.output.vsync = next();
        else if (a == "--aspect") o.output.aspect = next();
        else if (a == "--fps") o.output.fps = next();
        else if (a == "--maps") o.mapsDir = next();
        else if (a == "--control") o.controlPipe = next();
        else if (a == "--mods") o.modsDir = next();
        else if (a == "--mod-labels") o.modLabels = next();
        else if (a == "--") {
            for (++i; i < argc; ++i) o.commandLine += std::string(o.commandLine.empty() ? "" : " ") + argv[i];
        } else {
            std::fprintf(stderr, "unknown option %s\n", a.c_str());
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
    // A log by default (the reason a game stopped: a stub, a crash address), next to the saves.
    if (o.logFile.empty()) o.logFile = (std::filesystem::path(o.userDir) / "h3_game.log").string();
    app::App game(o);
    // The GOG exe's tables are read through the ENG->GOG address map.
    game.data.gog = std::filesystem::path(o.exePath).filename().string().find("GOG") != std::string::npos ||
                    FileSize(o.exePath) == kGogExeSize;
    return game.Run();
}
