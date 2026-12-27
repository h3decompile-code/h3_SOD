#include "app/replay/next_copy.h"

#include <map>

#include "app/platform.h"
#include "app/win.h"

namespace app::replay {

namespace {

constexpr UINT kProgressMessage = WM_APP + 0x52, kReadyMessage = WM_APP + 0x53, kStopMessage = WM_APP + 0x54, kBackMessage = WM_APP + 0x55, kQuitMessage = WM_APP + 0x56;
constexpr UINT kBackWait = 3000;  // ms

// One argument as CommandLineToArgvW and the C runtime read it back.
std::string Quoted(const std::string& a) {
    if (!a.empty() && a.find_first_of(" \t\"") == std::string::npos) return a;
    std::string out = "\"";
    size_t slashes = 0;
    for (const char c : a) {
        if (c == '\\') {
            ++slashes;
            continue;
        }
        out.append(c == '"' ? slashes * 2 + 1 : slashes, '\\');
        slashes = 0;
        out += c;
    }
    out.append(slashes * 2, '\\');
    return out + "\"";
}

}  // namespace

std::vector<std::string> WindowArguments(const Platform& p) {
    std::vector<std::string> a;
    for (const auto& [key, value] : OutputIniValues(p.output)) {
        static const std::map<std::string, const char*> kNames{{"Mode", "--output"}, {"Display", "--display"}, {"WindowSize", "--window-size"},
                                                               {"WindowScale", "--window-scale"}, {"FullScale", "--full-scale"}, {"ColorDepth", "--color-depth"},
                                                               {"Filter", "--filter"}, {"VSync", "--vsync"}, {"Fps", "--fps"}};
        if (const auto name = kNames.find(key); name != kNames.end()) a.insert(a.end(), {name->second, value});
    }
    const WindowPlacing w = p.Placing();
    std::string place;
    for (const int v : {w.x, w.y, w.w, w.h, int(w.maximized)}) place += (place.empty() ? "" : ",") + std::to_string(v);
    a.insert(a.end(), {"--window", place});
    return a;
}

void* RunSelf(const std::vector<std::string>& arguments, bool idle) {
    char self[MAX_PATH];
    if (!GetModuleFileNameA(nullptr, self, MAX_PATH)) return nullptr;
    std::string line = Quoted(self);
    for (const std::string& a : arguments) line += " " + Quoted(a);
    std::vector<char> text(line.begin(), line.end());
    text.push_back(0);
    STARTUPINFOA si{};
    si.cb = sizeof si;
    PROCESS_INFORMATION pi{};
    if (!CreateProcessA(self, text.data(), nullptr, nullptr, FALSE, idle ? IDLE_PRIORITY_CLASS : 0, nullptr, nullptr,
                        &si, &pi))
        return nullptr;
    CloseHandle(pi.hThread);
    AllowSetForegroundWindow(pi.dwProcessId);
    return pi.hProcess;
}

void* OpenSelf(uint32_t number) {
    const HANDLE process = number ? OpenProcess(SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION, FALSE, number)
                                  : nullptr;
    if (!process) return nullptr;
    char self[MAX_PATH] = "", its[MAX_PATH] = "";
    DWORD size = MAX_PATH;
    GetModuleFileNameA(nullptr, self, MAX_PATH);
    if (IsRunning(process) && QueryFullProcessImageNameA(process, 0, its, &size) && !_stricmp(self, its))
        return process;
    CloseHandle(process);
    return nullptr;
}

uint32_t ProcessNumber(void* process) { return GetProcessId(process); }

bool IsRunning(void* process) { return process && WaitForSingleObject(process, 0) == WAIT_TIMEOUT; }

void Forget(void* process) {
    if (process) CloseHandle(process);
}

NextCopy::~NextCopy() { GiveUp(); }

void NextCopy::GiveUp() {
    Forget(process_);
    process_ = nullptr;
    state_ = State::kNone;
}

bool NextCopy::Start(const std::vector<std::string>& arguments) {
    GiveUp();
    progress_ = 0, window_ = 0, stop_ = false;
    process_ = RunSelf(arguments, false);
    if (process_) state_ = State::kStarting;
    return process_ != nullptr;
}

NextCopy::State NextCopy::Look() {
    if (state_ == State::kStarting && !IsRunning(process_)) state_ = State::kDead;
    return state_;
}

void NextCopy::StopHere() {
    stop_ = !window_;  // asked before its first word: told then
    if (window_) PostMessageA(reinterpret_cast<HWND>(window_), kStopMessage, 0, 0);
}
bool IsStopHere(unsigned msg) { return msg == kStopMessage; }

bool NextCopy::Take(unsigned msg, uintptr_t wp, intptr_t lp) {
    if (msg == kProgressMessage) {
        progress_ = int(wp), window_ = uintptr_t(lp);
        if (stop_) StopHere();
    } else if (msg == kReadyMessage) {
        state_ = State::kReady;
    } else {
        return false;
    }
    return true;
}

void TellProgress(uintptr_t window, int step, uintptr_t own) {
    if (window) PostMessageA(reinterpret_cast<HWND>(window), kProgressMessage, WPARAM(step), LPARAM(own));
}
void TellReady(uintptr_t window, uintptr_t own) {
    if (window) PostMessageA(reinterpret_cast<HWND>(window), kReadyMessage, GetCurrentProcessId(), LPARAM(own));
}
void GiveBack(uintptr_t window, Closed how) {
    if (!window) return;
    DWORD_PTR result = 0;
    SendMessageTimeoutA(reinterpret_cast<HWND>(window), kBackMessage, WPARAM(how), 0, SMTO_ABORTIFHUNG, kBackWait, &result);
}
void TellToQuit(uintptr_t window) {
    if (window) PostMessageA(reinterpret_cast<HWND>(window), kQuitMessage, 0, 0);
}
bool IsToldToQuit(unsigned msg) { return msg == kQuitMessage; }
bool IsGivenBack(unsigned msg) { return msg == kBackMessage; }
unsigned long ReadyProcess(unsigned msg, uintptr_t wp) { return msg == kReadyMessage ? DWORD(wp) : 0; }

}  // namespace app::replay
