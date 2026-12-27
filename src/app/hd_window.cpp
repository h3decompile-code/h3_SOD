#include "app/hd_window.h"

#include <algorithm>
#include <cstring>
#include <cwchar>

#include "app/win.h"
#include <shellapi.h>
#include "h3/mod/options.h"
#include "h3/ui/normal_dialog.h"

namespace app {

namespace {
using h3::ui::Message;

const h3::mod::Options::Hd& HdOptions() { return h3::mod::Current().hd; }

// HD.UI.ClipCursor's value.
enum class ClipMode { kOff = 0, kWhileControl = 1, kToggle = 2 };
ClipMode CurrentClipMode() {
    if (HdOptions().clipCursorToggle) return ClipMode::kToggle;
    return HdOptions().clipCursor ? ClipMode::kWhileControl : ClipMode::kOff;
}

// HD.SoD takes Ctrl+Tab whatever UI.ClipCursor says.
bool HdTakesControlTab() { return HdOptions().loaded || CurrentClipMode() != ClipMode::kOff; }

void PostKey(h3::ui::InputManager& input, int id, int scanCode) {
    Message key;
    key.id = id;
    key.codeX = scanCode;
    input.Post(key);
}
}  // namespace

// HD_SOD 0x0101ada0: HD.ClipRect is {1, 0, width, height} of the client area.
void HdWindow::Clip(bool on) {
    if (!on) return system_.clipCursor(nullptr);
    const ClipRect client = system_.clientOnScreen();
    const ClipRect area = {client.left + 1, client.top, client.right, client.bottom};
    system_.clipCursor(&area);
}

bool HdWindow::KeyDown(uintptr_t virtualKey) {
    const ClipMode mode = CurrentClipMode();
    if (virtualKey == VK_TAB && system_.keyDown(VK_CONTROL)) {
        if (!HdTakesControlTab()) return false;
        if (mode == ClipMode::kToggle && !tabHeld_) {
            clipLocked_ = !clipLocked_;
            Clip(clipLocked_);
            tabHeld_ = true;
        }
        return true;
    }
    if (virtualKey == VK_CONTROL && mode == ClipMode::kWhileControl) Clip(true);
    return false;
}

bool HdWindow::KeyUp(uintptr_t virtualKey) {
    const ClipMode mode = CurrentClipMode();
    if (virtualKey == VK_TAB && system_.keyDown(VK_CONTROL)) {
        tabHeld_ = false;
        return HdTakesControlTab();
    }
    if (virtualKey == VK_CONTROL && mode == ClipMode::kWhileControl) Clip(false);
    if (virtualKey == VK_F4 && mode == ClipMode::kToggle) Clip(clipLocked_);  // the window changed its size
    return false;
}

bool HdWindow::Before(unsigned message, uintptr_t wParam, h3::ui::InputManager* input) {
    switch (message) {
    case WM_KEYDOWN:
    case WM_SYSKEYDOWN: return KeyDown(wParam);
    case WM_KEYUP:
    case WM_SYSKEYUP: return KeyUp(wParam);
    case WM_LBUTTONDBLCLK:
        if (!doubleClickIsEnter_ || !input) return false;
        PostKey(*input, h3::ui::kMsgKeyDown, h3::ui::kKeyEnter);
        PostKey(*input, h3::ui::kMsgKeyUp, h3::ui::kKeyEnter);
        return true;
    case WM_MOVE:
    case WM_SIZE:
        if (CurrentClipMode() == ClipMode::kToggle) Clip(clipLocked_);
        return false;
    case WM_ACTIVATE:
        if (CurrentClipMode() == ClipMode::kToggle) Clip(wParam != 0 && clipLocked_);
        return false;
    default: return false;
    }
}

void HdWindow::AfterMouseButton(unsigned message, int mouseX, int mouseY, h3::ui::InputManager* input) {
    if (!input || input->status != 1) return;
    const bool wanted = input->hdMouseWindows > 0 ||
                        (message == WM_MBUTTONUP && (HdOptions().mainMenuSysMenu || HdOptions().extAdvMgr));
    if (!wanted) return;
    Message event;
    event.id = h3::ui::kMsgHdMouse;
    event.codeX = int32_t(message);
    event.mouseX = mouseX;
    event.mouseY = mouseY;
    input->Post(event);
}

bool HdWindow::Wheel(int notches, int mouseX, int mouseY, h3::ui::InputManager* input) {
    if (!input || input->status != 1 || input->hdMouseWindows <= 0) return false;
    constexpr int kWheel = WM_MOUSEWHEEL;  // the message's own number is its id
    for (; notches; notches += notches > 0 ? -1 : 1) {
        Message event;
        event.id = kWheel;
        event.codeX = notches > 0 ? 1 : -1;
        event.mouseX = mouseX;
        event.mouseY = mouseY;
        input->Post(event);
    }
    return true;
}

HdWindow::DialogScope::DialogScope(HdWindow& window, int dialogType) : window_(window) {
    ++window_.dialogDepth_;
    if (HdOptions().msgBoxDblClick && (dialogType == h3::ui::kMbChoose || dialogType == h3::ui::kMbChooseOptional))
        window_.doubleClickIsEnter_ = true;
}
HdWindow::DialogScope::~DialogScope() {
    if (--window_.dialogDepth_ <= 0) window_.doubleClickIsEnter_ = false;
}

HdWindow::System WindowsSystem(std::function<void*()> hwnd) {
    HdWindow::System s;
    s.keyDown = [](int virtualKey) { return (GetKeyState(virtualKey) & 0x8000) != 0; };
    s.clipCursor = [](const ClipRect* r) {
        if (!r) {
            ::ClipCursor(nullptr);
            return;
        }
        const RECT rect = {r->left, r->top, r->right, r->bottom};
        ::ClipCursor(&rect);
    };
    s.clientOnScreen = [hwnd] {
        RECT client{};
        POINT corner{};
        const HWND h = static_cast<HWND>(hwnd());
        GetClientRect(h, &client);
        ClientToScreen(h, &corner);
        return ClipRect{corner.x, corner.y, corner.x + client.right, corner.y + client.bottom};
    };
    return s;
}

int LayoutCharacter(int virtualKey, bool shift) {
    constexpr BYTE kKeyDown = 0x80;
    BYTE state[256] = {};
    GetKeyboardState(state);
    state[VK_SHIFT] = shift ? kKeyDown : 0;
    WORD character = 0;
    const int count = ToAscii(UINT(virtualKey), MapVirtualKeyA(UINT(virtualKey), MAPVK_VK_TO_VSC), state, &character, 0);
    return count == 1 && character >= ' ' ? character & 0xff : 0;
}

bool ReadClipboard(void* hwnd, std::string& text, int maxChars) {
    const bool unicode = IsClipboardFormatAvailable(CF_UNICODETEXT) != 0;
    if (!unicode && !IsClipboardFormatAvailable(CF_TEXT)) return false;
    if (!OpenClipboard(static_cast<HWND>(hwnd))) return false;
    bool read = false;
    if (HANDLE data = GetClipboardData(unicode ? CF_UNICODETEXT : CF_TEXT)) {
        if (const void* locked = GlobalLock(data)) {
            if (unicode) {
                const wchar_t* wide = static_cast<const wchar_t*>(locked);
                const int count = int(wcsnlen(wide, size_t(maxChars)));
                text.assign(size_t(count), '\0');
                if (count) WideCharToMultiByte(CP_ACP, 0, wide, count, &text[0], count, nullptr, nullptr);
            } else {
                const char* ansi = static_cast<const char*>(locked);
                text.assign(ansi, strnlen(ansi, size_t(maxChars)));
            }
            GlobalUnlock(data);
            read = true;
        }
    }
    CloseClipboard();
    return read;
}

bool WriteClipboard(void* hwnd, const std::string& text) {
    if (!OpenClipboard(static_cast<HWND>(hwnd))) return false;
    bool written = false;
    if (HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, text.size() + 1)) {
        EmptyClipboard();
        if (void* locked = GlobalLock(memory)) {
            std::memcpy(locked, text.c_str(), text.size() + 1);
            GlobalUnlock(memory);
            written = SetClipboardData(CF_TEXT, memory) != nullptr;
        }
        if (!written) GlobalFree(memory);
    }
    CloseClipboard();
    return written;
}

void OpenWebAddress(void* hwnd, const std::string& address) {
    ShowWindow(GetAncestor(static_cast<HWND>(hwnd), GA_ROOT), SW_FORCEMINIMIZE);
    const BYTE keys[] = {VK_LWIN, 'M'};  // Win+M
    keybd_event(keys[0], 0, 0, 0);
    keybd_event(keys[1], 0, 0, 0);
    keybd_event(keys[1], 0, KEYEVENTF_KEYUP, 0);
    keybd_event(keys[0], 0, KEYEVENTF_KEYUP, 0);
    ShellExecuteA(GetParent(static_cast<HWND>(hwnd)), "open", address.c_str(), nullptr, nullptr, SW_SHOW);
}

}  // namespace app
