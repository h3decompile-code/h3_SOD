#include "app/pointer_lag.h"

// clang-format off
#include "app/win.h"
#include <mmsystem.h>
// clang-format on

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace app {

namespace {
constexpr double kMs = 1000;
constexpr double kAcross = 900, kDown = 1700;  // ms from one side to the other and back
constexpr double kHigh = 0.4, kMiddle = 0.5;   // of the height
constexpr double kPercent = 100;
constexpr size_t kNamed = 6;                   // the longest waits told each with its moment
}  // namespace

PointerLag::PointerLag(void* hwnd, Way way) : hwnd_(hwnd), way_(way) {
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    begun_ = now.QuadPart;
    hand_ = std::thread([this] { Run(); });
}

PointerLag::~PointerLag() {
    stop_ = true;
    hand_.join();
}

double PointerLag::Now() const {
    LARGE_INTEGER now, freq;
    QueryPerformanceCounter(&now);
    QueryPerformanceFrequency(&freq);
    return double(now.QuadPart - begun_) * kMs / double(freq.QuadPart);
}

void PointerLag::Run() {
    const HWND window = static_cast<HWND>(hwnd_);
    const double turn = 2 * std::acos(-1.0);
    timeBeginPeriod(1);
    for (double at = 0; !stop_ && at < way_.ms; Sleep(1), at = Now()) {
        if (way_.rests > 0 && std::fmod(at, way_.moves + way_.rests) >= way_.moves) continue;
        if (sent_ >= 0) continue;
        RECT inside{};
        GetClientRect(window, &inside);
        const double middle = (way_.left + way_.right) / (2 * kPercent), wide = (way_.right - way_.left) / (2 * kPercent);
        const int x = int(inside.right * (middle + wide * std::sin(turn * at / kAcross))), y = int(inside.bottom * (kMiddle + kHigh * std::sin(turn * at / kDown)));
        sent_ = at;
        if (!PostMessageA(window, WM_MOUSEMOVE, 0, MAKELPARAM(x, y))) break;
    }
    timeEndPeriod(1);
    over_ = true;
}

void PointerLag::Taken(bool byWindows) {
    const double sent = sent_.exchange(-1);
    if (sent < 0) return;
    taken_.push_back({sent, Now() - sent});
    if (byWindows) ++windows_;
    else if (unshown_ < 0) unshown_ = sent;
}

void PointerLag::Kept() {
    if (taken_.empty()) return;
    const double sent = taken_.back().at;
    taken_.pop_back();
    if (unshown_ == sent) unshown_ = -1;
    sent_ = sent;
}

void PointerLag::Shown() {
    if (unshown_ < 0) return;
    shown_.push_back({unshown_, Now() - unshown_});
    unshown_ = -1;
}

std::string PointerLag::Report() const {
    const auto words = [](std::vector<Wait> all) {
        if (all.empty()) return std::string("never");
        std::sort(all.begin(), all.end(), [](const Wait& a, const Wait& b) { return a.ms > b.ms; });
        constexpr double kLong = 50;
        const auto late = std::count_if(all.begin(), all.end(), [](const Wait& w) { return w.ms > kLong; });
        char text[96];
        std::snprintf(text, sizeof text, "median %.1f worst %.1f ms, over 50 ms %d, longest", all[all.size() / 2].ms, all[0].ms, int(late));
        std::string s = text;
        for (size_t i = 0; i < std::min(kNamed, all.size()); ++i) std::snprintf(text, sizeof text, " %.0f@%.0f", all[i].ms, all[i].at), s += text;
        return s;
    };
    return "pointer: " + std::to_string(taken_.size()) + " moves in " + std::to_string(way_.ms) + " ms, " + std::to_string(shown_.size()) + " drawn; taken: " + words(taken_) +
           "; shown: " + words(shown_) + "; by Windows: " + std::to_string(windows_);
}

}  // namespace app
