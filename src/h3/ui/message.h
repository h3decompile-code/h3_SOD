#pragma once
// The UI message record (class message, 32 bytes: id, codeX, codeY, qualifier, mouseX, mouseY, extra, window) and the
// constants of the window/widget protocol (homm3-decomp message.h, message_record.h, widget.h, inputmgr.h).
#include <cstdint>

namespace h3::ui {

class Window;

enum MessageId : int32_t {
    kMsgNone = 0,
    kMsgKeyDown = 1,
    kMsgKeyUp = 2,
    kMsgMouseMove = 4,
    kMsgLeftDown = 8,
    kMsgLeftUp = 0x10,
    kMsgRightDown = 0x20,
    kMsgRightUp = 0x40,
    kMsgWidget = 0x200,
    // HD Mod's: WM_MOUSEWHEEL posted by its window procedure (codeX: the notches, positive away from the player).
    kMsgHdWheel = 0x20a,
    // HD Mod's: its window procedure posts each mouse button message under this id (codeX: the Windows message).
    kMsgHdMouse = 0x309,
    kMsgExecutive = 0x4000,
};

// What a widget/window main returns: 1 - consumed, 2 - forwarded (the message was rewritten into a widget message).
enum DispatchResult : int32_t { kConsume = 1, kForward = 2 };

enum Modifier : int32_t {
    kModShift = 1,
    kModShiftKeys = 3,
    kModControl = 4,
    kModAlt = 0x20,
    kModRight = 0x200,
    kModMask = 0x300,
};

// widget::ECommands (codeX of a kMsgWidget message).
enum WidgetCommand : int32_t {
    kCmdActivate = 1,
    kCmdDraw = 2,
    kCmdSetText = 3,
    kCmdSetIconFrame = 4,
    kCmdSetStatus = 5,
    kCmdClearStatus = 6,
    kCmdGetText = 7,
    kCmdSetColor = 8,  // also SET_ICON_COLOR
    kCmdSetIconName = 9,
    kCmdSetPalette = 10,
    kCmdSetImage = 11,
    kCmdSetIconSequence = 12,
    kCmdSetPlayerColors = 13,
    kCmdSetSliderState = 49,
    kCmdSetSliderResolution = 50,
    kCmdSetTextLen = 51,
    kCmdSetX = 52,
    kCmdSetY = 53,
    kCmdSetWidth = 61,
    kCmdSetColorize = 63,
    kCmdSetFocus = 64,
};

// widget::EReturnCodes (codeX of a forwarded widget message).
enum WidgetEvent : int32_t { kEvEndDialog = 10, kEvSelect = 12, kEvDeselect = 13, kEvRightSelect = 14, kEvRedraw = 0x20 };

// widget::EStatusFlags.
enum WidgetStatus : int32_t {
    kStSelected = 1,
    kStActive = 2,
    kStDrawn = 4,
    kStDimmed = 8,
    kStHighlighted = 16,
    kStDisabled = 32,
    kStDimmedNoDraw = 4096,
    kStAsleep = 8192,
    kStUpdate = 16384,
};
constexpr int16_t kStyleAutoRepeat = 0x1000;

// Scan codes the widgets test (EKeyCodes, PC values).
enum KeyCode : int32_t {
    kKeyEscape = 0x01,
    kKeyTab = 0x0f,
    kKeyBackspace = 0x0e,
    kKeyEnter = 0x1c,
    kKeyGrave = 0x29,
    kKeyF1 = 0x3b,
    kKeyF4 = 0x3e,
    kKeyF10 = 0x44,
    kKeyKp7 = 0x47,
    kKeyKp8 = 0x48,
    kKeyKp9 = 0x49,
    kKeyKp4 = 0x4b,
    kKeyKp5 = 0x4c,
    kKeyKp6 = 0x4d,
    kKeyKp1 = 0x4f,
    kKeyKp2 = 0x50,
    kKeyKp3 = 0x51,
    kKeyKp0 = 0x52,
    kKeyKpDecimal = 0x53,
    kKeyF11 = 0x57,
    kKeyF12 = 0x58,
    kKeyAsciiBackspace = 0x7f,
};

struct Message {
    int32_t id = 0;
    int32_t codeX = 0;
    int32_t codeY = 0;
    int32_t qualifier = 0;
    int32_t mouseX = 0;
    int32_t mouseY = 0;
    // extra: an integer argument or a text pointer (the original's union).
    int32_t extra = 0;
    const char* text = nullptr;
    Window* window = nullptr;
};

}  // namespace h3::ui
