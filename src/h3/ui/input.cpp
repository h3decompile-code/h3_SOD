#include "h3/ui/input.h"

#include "h3/mod/options.h"

namespace h3::ui {

namespace {
bool IsFunctionKey(int scanCode) {
    return (scanCode >= kKeyF1 && scanCode <= kKeyF10) || scanCode == kKeyF11 || scanCode == kKeyF12;
}
// The virtual key of a character of the scan code table (HD_SOD 0x01038e20's switch): a digit or letter is its own
// code, the punctuation keys the US layout's VK_OEM codes; 0 for the rest.
int VirtualKeyOf(int character) {
    if ((character >= '0' && character <= '9') || (character >= 'A' && character <= 'Z')) return character;
    switch (character) {
    case '`': return 0xc0;   // VK_OEM_3
    case '-': return 0xbd;   // VK_OEM_MINUS
    case '=': return 0xbb;   // VK_OEM_PLUS
    case '[': return 0xdb;   // VK_OEM_4
    case ']': return 0xdd;   // VK_OEM_6
    case ';': return 0xba;   // VK_OEM_1
    case '\'': return 0xde;  // VK_OEM_7
    case ',': return 0xbc;   // VK_OEM_COMMA
    case '.': return 0xbe;   // VK_OEM_PERIOD
    case '/': return 0xbf;   // VK_OEM_2
    case '\\': return 0xdc;  // VK_OEM_5
    default: return 0;
    }
}
}  // namespace

int InputManager::Open(int filter) {
    for (Message& m : buffer) m = Message{};
    tail = 0;
    head = 0;
    keyboardFilter = filter;
    MakeScanCodeTable();
    status = 1;
    return 0;
}

void InputManager::Close() {
    if (status != 1) return;
    tail = 0;
    head = 0;
    keyboardFilter = 0;
    status = 0;
}

void InputManager::Flush() {
    host_.ProcessWindowsMessage();
    tail = 0;
    head = 0;
}

Message InputManager::GetEvent() {
    Message msg;
    host_.PollSound();
    if (status == 1 && head != tail) {
        msg = buffer[head];
        head = (head + 1) % kQueue;
        if (msg.id == kMsgKeyDown && keyCodeType == 0) AsciiConvert(msg);
    } else {
        msg.id = 0;
        msg.codeY = 0;
        msg.codeX = 0;
        msg.qualifier = 0;
    }
    return msg;
}

// inputManager::peekEvent GOG 0x4ec640: pollSound, then the head of the queue without taking it (an empty message when
// the queue is empty or the manager is closed).
Message InputManager::PeekEvent() {
    Message msg;
    host_.PollSound();
    if (status == 1 && head != tail) {
        msg = buffer[head];
        head = head % kQueue;
        if (msg.id == kMsgKeyDown && keyCodeType == 0) AsciiConvert(msg);
    } else {
        msg.id = 0;
        msg.codeY = 0;
        msg.codeX = 0;
        msg.qualifier = 0;
    }
    return msg;
}

// HD.UI.Ext.TextEditBox bit 1 (HiHook 0x4ec7c0, HD_SOD 0x01038e20), in place of the original: the table's character
// becomes the one its key gives in the current keyboard layout; a key without one keeps the table's (a letter stays a
// capital there, whatever Shift).
void InputManager::AsciiConvertHd(Message& msg) const {
    if (msg.codeX == kKeyGrave)
        msg.codeX = '`';  // the original's table gives this key nothing
    else if (IsFunctionKey(msg.codeX))
        msg.codeX = uint16_t(scanCodeTable[msg.codeX]);
    else
        msg.codeX = scanCodeTable[msg.codeX] & 0xff;
    if (const int key = VirtualKeyOf(msg.codeX))
        if (const int character = host_.LayoutCharacter(key, (msg.qualifier & kModShiftKeys) != 0)) msg.codeX = character;
}

void InputManager::AsciiConvert(Message& msg) const {
    if (mod::Current().hd.textEditBox) return AsciiConvertHd(msg);
    // The table index is the raw code (the original reads past the 128 entries for larger codes; callers pass scan
    // codes below 0x80).
    if (IsFunctionKey(msg.codeX))
        msg.codeX = scanCodeTable[msg.codeX];
    else
        msg.codeX = scanCodeTable[msg.codeX] & 0xff;
    if ((msg.qualifier & kModShiftKeys) == 0) {
        if (msg.codeX > '@' && msg.codeX < '[') msg.codeX += 'a' - 'A';
    }
    if ((msg.qualifier & kModShiftKeys) == 0) return;
    switch (msg.codeX) {
    case '1': msg.codeX = '!'; break;
    case '2': msg.codeX = '@'; break;
    case '3': msg.codeX = '#'; break;
    case '4': msg.codeX = '$'; break;
    case '5': msg.codeX = '%'; break;
    case '6': msg.codeX = '^'; break;
    case '7': msg.codeX = '&'; break;
    case '8': msg.codeX = '*'; break;
    case '9': msg.codeX = '('; break;
    case '0': msg.codeX = ')'; break;
    case '-': msg.codeX = '_'; break;
    case '=': msg.codeX = '+'; break;
    case '\\': msg.codeX = '|'; break;
    case ';': msg.codeX = ':'; break;
    case '\'': msg.codeX = '"'; break;
    case ',': msg.codeX = '<'; break;
    case '.': msg.codeX = '>'; break;
    case '/': msg.codeX = '?'; break;
    }
}

void InputManager::MakeScanCodeTable() {
    for (int i = 0; i < 128; ++i) scanCodeTable[i] = static_cast<int16_t>(i << 8);
    static const int16_t kLow[89] = {
        0x00,   0x1b,   '1',    '2',    '3',    '4',    '5',    '6',    '7',    '8',    '9',    '0',    '-',
        '=',    0x7f,   0x09,   'Q',    'W',    'E',    'R',    'T',    'Y',    'U',    'I',    'O',    'P',
        '[',    ']',    0x0a,   0x1d00, 'A',    'S',    'D',    'F',    'G',    'H',    'J',    'K',    'L',
        ';',    '\'',   0x2900, 0x2a00, '\\',   'Z',    'X',    'C',    'V',    'B',    'N',    'M',    ',',
        '.',    '/',    0x3600, '*',    0x3800, ' ',    0x3a00, 0x3b00, 0x3c00, 0x3d00, 0x3e00, 0x3f00, 0x4000,
        0x4100, 0x4200, 0x4300, 0x4400, 0x4500, 0x4600, 0x4700, 0x4800, 0x4900, '-',    0x4b00, 0x4c00, 0x4d00,
        '+',    0x4f00, 0x5000, 0x5100, 0x5200, 0x5300, 0x5400, 0x5500, 0x5600, 0x5700, 0x5800,
    };
    for (int i = 0; i < 89; ++i) scanCodeTable[i] = kLow[i];
}

Message* InputManager::Slot() {
    Message* e = &buffer[tail];
    e->id = e->codeX = e->codeY = e->mouseX = e->mouseY = e->qualifier = 0;
    return e;
}

void InputManager::Commit(Message* e) {
    e->qualifier = host_.CurrentQualifiers();
    tail = (tail + 1) % kQueue;
    if (head == tail) head = (head + 1) % kQueue;
}

bool InputManager::KeyboardMessage(unsigned winMsg, long lParam, bool windowManagerOpen, bool chatFocus) {
    if (status != 1) return true;
    Message* e = Slot();
    switch (winMsg) {
    case kWmKeyDown:
        e->id = kMsgKeyDown;
        e->codeX = (static_cast<unsigned long>(lParam) >> 16) & 0xff;
        break;
    case kWmKeyUp:
        e->id = kMsgKeyUp;
        e->codeX = (static_cast<unsigned long>(lParam) >> 16) & 0xff;
        break;
    }
    if (e->id != 0) {
        Commit(e);
        extendFlag = 0;
        if (windowManagerOpen && !chatFocus) {
            if (e->id == kMsgKeyDown && e->codeX == kKeyF1) host_.KeyCommand(kKeyF1);
            if (e->id == kMsgKeyDown && e->codeX == kKeyF4) host_.KeyCommand(kKeyF4);
        }
    }
    return e->id == 0;
}

bool InputManager::MouseMessage(unsigned winMsg, long lParam) {
    if (status != 1) return true;
    if (bufferBusy) return true;
    bufferBusy = 1;
    Message* e = Slot();
    bool position = true;
    switch (winMsg) {
    case kWmMouseMove: e->id = kMsgMouseMove; break;
    case kWmLButtonDblClk:
    case kWmLButtonDown: e->id = kMsgLeftDown; break;
    case kWmRButtonDown:
    case kWmRButtonDblClk: e->id = kMsgRightDown; break;
    case kWmLButtonUp: e->id = kMsgLeftUp; break;
    case kWmRButtonUp: e->id = kMsgRightUp; break;
    default: position = false; break;
    }
    if (position) {
        const int x = static_cast<int16_t>(lParam);
        const int y = static_cast<int16_t>(static_cast<unsigned long>(lParam) >> 16);
        e->codeX = x;
        e->codeY = y;
        e->mouseX = x;
        e->mouseY = y;
    }
    if (e->id != 0) Commit(e);
    bufferBusy = 0;
    return e->id == 0;
}

void InputManager::ForceMouseMove() {
    if (bufferBusy) return;
    bufferBusy = 1;
    Message* e = &buffer[tail];
    e->id = kMsgMouseMove;
    host_.MouseCoords(e->codeX, e->codeY);
    e->mouseX = e->codeX;
    e->mouseY = e->codeY;
    Commit(e);
    bufferBusy = 0;
}

void InputManager::Post(const Message& msg) {
    buffer[tail] = msg;
    tail = (tail + 1) % kQueue;
    if (head == tail) head = (head + 1) % kQueue;
}

}  // namespace h3::ui
