#pragma once
// A check's hand on the mouse: a thread sends the window WM_MOUSEMOVE as a mouse of 1000 reports a second does - a new one only once the last was
// taken, as Windows keeps no more than one - and measures how long each waits for the game to take it and for the picture that shows it.
#include <atomic>
#include <cstdint>
#include <string>
#include <thread>
#include <vector>

namespace app {

class PointerLag {
public:
    static constexpr int kLeft = 5, kRight = 95;
    struct Way {
        int ms = 0;               // of it all
        int moves = 0, rests = 0;  // ms of moving, then of rest, again and again; rests 0: no rest
        int left = kLeft, right = kRight;  // of the window's width, percent
    };
    PointerLag(void* hwnd, Way way);
    ~PointerLag();
    PointerLag(const PointerLag&) = delete;
    PointerLag& operator=(const PointerLag&) = delete;

    void Taken(bool byWindows);  // the window has a move now; byWindows: the pointer is Windows' cursor, no picture is needed for it
    void Kept();   // and puts it aside: it comes again
    void Shown();  // a picture with the pointer where it is has gone to the window
    bool Over() const { return over_; }
    std::string Report() const;

private:
    struct Wait {
        double at, ms;
    };
    void Run();
    double Now() const;

    void* hwnd_;
    Way way_;
    long long begun_ = 0;
    std::atomic<double> sent_{-1};  // the move under way; -1: none
    std::atomic<bool> stop_{false}, over_{false};
    double unshown_ = -1;           // the oldest move taken and not shown
    std::vector<Wait> taken_, shown_;
    int windows_ = 0;  // moves Windows showed
    std::thread hand_;
};

}  // namespace app
