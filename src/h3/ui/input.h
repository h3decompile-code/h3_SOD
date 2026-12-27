#pragma once
// The input manager (class inputManager, 0x960 bytes; homm3-decomp inputmgr.cpp, GOG addresses): a ring of 64
// messages filled by the window procedure's keyboard and mouse handlers (0x4ec0e0, 0x4ec290) and drained by
// getEvent (0x4ec590); constructor 0x4ec460, open 0x4ec4d0 with makeScanCodeTable 0x4ec8c0, close 0x4ec540, flush
// 0x4ec570, peekEvent 0x4ec640, asciiConvert 0x4ec6f0, forceMouseMove 0x4ecc00. The Windows parts (GetKeyState for
// the qualifiers, SetCapture, F1/F4 menu commands, the mouse position) go through InputHost.
#include <cstdint>

#include "h3/ui/message.h"

namespace h3::ui {

class InputHost {
public:
    virtual ~InputHost() = default;
    virtual int CurrentQualifiers() { return 0; }  // getCurrQuals: Ctrl 4, Alt 0x20, Shift 1 (GetKeyState)
    virtual bool VirtualKeyHeld(int /*virtualKey*/) { return false; }  // GetKeyState's down bit
    virtual void PollSound() {}                    // pollSound 0x4ed490 (getEvent, peekEvent)
    virtual void ProcessWindowsMessage() {}        // process1WindowsMessage 0x4f7fb0 (flush)
    virtual void MouseCoords(int& x, int& y) { x = y = 0; }  // mouseManager::mouseCoords GOG 0x50d500 (forceMouseMove)
    // The keyboard handler's F1 (help) and F4 (full screen) menu commands while the window manager is open and the
    // adventure chat line has no focus.
    virtual void KeyCommand(int /*scanCode*/) {}
    // HD.UI.Ext.TextEditBox: the character the current keyboard layout gives the virtual key (ToAscii with Shift as
    // `shift`), 0 when it is not exactly one character from 0x20.
    virtual int LayoutCharacter(int /*virtualKey*/, bool /*shift*/) { return 0; }
};

class InputManager {
public:
    static constexpr int kQueue = 64;
    // Windows messages the handlers take.
    enum : unsigned {
        kWmKeyDown = 0x100, kWmKeyUp = 0x101, kWmMouseMove = 0x200, kWmLButtonDown = 0x201, kWmLButtonUp = 0x202,
        kWmLButtonDblClk = 0x203, kWmRButtonDown = 0x204, kWmRButtonUp = 0x205, kWmRButtonDblClk = 0x206,
    };

    explicit InputManager(InputHost& host) : host_(host) {
        // Inlined here: baseManager::baseManager GOG 0x44d530 - the base part's links, priority, id and name; this
        // class has no base part (no game state: the executive opens the input manager directly, never in its list)
    }

    int Open(int keyboardFilter);
    void Close();
    void Flush();
    Message GetEvent();
    Message PeekEvent();
    void AsciiConvert(Message& msg) const;
    void ForceMouseMove();
    // keyboardMessageHandler GOG 0x4ec0e0 / mouseMessageHandler: true - the message was not taken (the caller passes it
    // on). windowManagerOpen/chatFocus: the F1/F4 condition of the keyboard handler.
    bool KeyboardMessage(unsigned winMsg, long lParam, bool windowManagerOpen, bool chatFocus);
    bool MouseMessage(unsigned winMsg, long lParam);
    // Puts a ready message in the ring as the handlers do (the tests' and the stand's way in).
    void Post(const Message& msg);

    int status = 0;
    int head = 0, tail = 0;
    int bufferBusy = 0;
    int keyboardFilter = 1;
    int keyCodeType = 1;  // 0: getEvent converts key-down codes to ASCII
    int extendFlag = 0;
    // HD.SoD's own messages (the wheel, the released mouse buttons) are posted while one of its windows is open.
    int hdMouseWindows = 0;
    int currWidgetId = -1;
    int prevDialog = 0;
    Message buffer[kQueue];
    int16_t scanCodeTable[128] = {};

private:
    void AsciiConvertHd(Message& msg) const;
    void MakeScanCodeTable();
    Message* Slot();
    void Commit(Message* e);
    InputHost& host_;
};

// A window that takes HD's own mouse messages, for its life.
class HdMouseScope {
public:
    HdMouseScope(InputManager* input, bool on) : input_(on ? input : nullptr) {
        if (input_) ++input_->hdMouseWindows;
    }
    ~HdMouseScope() {
        if (input_) --input_->hdMouseWindows;
    }
    HdMouseScope(const HdMouseScope&) = delete;
    HdMouseScope& operator=(const HdMouseScope&) = delete;

private:
    InputManager* input_;
};

}  // namespace h3::ui
