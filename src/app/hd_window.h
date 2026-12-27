#pragma once
// HD Mod's part of the window procedure (HiHook on appWndProc, HD_SOD.dll 0x0101b090 with its key part 0x0101ae40),
// for three of its options (h3::mod::Options::Hd):
//   msgBoxDblClick - a double click while a choice box is open is Enter's press and release;
//   mainMenuSysMenu - the middle button's release goes to the windows as {kMsgHdMouse, WM_MBUTTONUP}. HD posts every
//     mouse button message so; the other releases and the wheel only while a window that reads them is open
//     (InputManager::hdMouseWindows);
//   clipCursor / clipCursorToggle - the pointer kept inside the window (its values 1 and 2).
// And the Windows calls of textEditBox: the keyboard layout's characters and the clipboard.
#include <cstdint>
#include <functional>
#include <string>

#include "h3/ui/input.h"

namespace app {

// A rectangle in pixels (Windows' RECT).
struct ClipRect {
    int left = 0, top = 0, right = 0, bottom = 0;
};

class HdWindow {
public:
    // What the class asks Windows for; the tests put their own here, so no test ever confines the real pointer.
    struct System {
        std::function<bool(int virtualKey)> keyDown;              // GetKeyState's down bit
        std::function<void(const ClipRect* screenRect)> clipCursor;  // ClipCursor (null: free)
        // The client area's size and its corner's place on the screen (ClientToScreen).
        std::function<ClipRect()> clientOnScreen;
    };
    explicit HdWindow(System system) : system_(std::move(system)) {}

    // A message before the game's own handling. True: taken, the game does not see it.
    bool Before(unsigned message, uintptr_t wParam, h3::ui::InputManager* input);
    // A mouse button message after the game's own handling; the pointer's position on the 800x600 screen.
    // One notch of the wheel for HD's windows. false: none is open.
    static bool Wheel(int notches, int mouseX, int mouseY, h3::ui::InputManager* input);
    void AfterMouseButton(unsigned message, int mouseX, int mouseY, h3::ui::InputManager* input);

    // normalDialog's HiHook 0x4f6c00 (HD_SOD 0x0101b330) around one box: the flag is set by a choice box and stays set
    // until the outermost box closes.
    class DialogScope {
    public:
        DialogScope(HdWindow& window, int dialogType);
        ~DialogScope();
        DialogScope(const DialogScope&) = delete;
        DialogScope& operator=(const DialogScope&) = delete;

    private:
        HdWindow& window_;
    };
    bool DoubleClickIsEnter() const { return doubleClickIsEnter_; }

private:
    bool KeyDown(uintptr_t virtualKey);
    bool KeyUp(uintptr_t virtualKey);
    void Clip(bool on);
    System system_;
    int dialogDepth_ = 0;              // 0x020bb300
    bool doubleClickIsEnter_ = false;  // 0x011167cc
    bool clipLocked_ = false;          // HD.ClipCursor, Ctrl+Tab's switch
    bool tabHeld_ = false;             // 0x020bb32c: Tab's repeats do not switch again
};

// The real Windows calls for the window (HWND).
HdWindow::System WindowsSystem(std::function<void*()> hwnd);

// h3::ui::InputHost::LayoutCharacter: HD_SOD 0x01038e20's GetKeyboardState, MapVirtualKeyA and ToAscii.
int LayoutCharacter(int virtualKey, bool shift);
// h3::ui::UiHost::ReadClipboard / WriteClipboard: HD_SOD 0x01021bd0's calls (Unicode text before ANSI; ANSI written).
bool ReadClipboard(void* hwnd, std::string& text, int maxChars);
bool WriteClipboard(void* hwnd, const std::string& text);
// h3::ui::UiHost::OpenWebAddress: HD_SOD 0x01076000's calls. All windows are minimized, then the browser opens the page.
void OpenWebAddress(void* hwnd, const std::string& address);

}  // namespace app
