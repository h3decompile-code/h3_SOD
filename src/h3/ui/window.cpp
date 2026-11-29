#include "h3/ui/window.h"

#include <cstdlib>
#include <cstring>

#include "h3/ui/widgets.h"

namespace h3::ui {

std::vector<void**>& WindowGlobals() {
    static std::vector<void**> g;
    return g;
}

// ---- Ui ----

void Ui::DelayTil(uint32_t t) {
    while (!IsPast(t)) {
        host->ProcessWindowsMessage();
        host->PollSound();
    }
}

// GameTime::delay GOG 0x4f83c0: delayTil(GameTime::get() + interval).
void Ui::Delay(int interval) {
    // Inlined there: GameTime::delayTil GOG 0x4f82f0 (DelayTil); its process1WindowsMessage (the host's) calls
    // videoNextFrame GOG 0x5976e0.
    DelayTil(Time() + uint32_t(interval));
}

void Ui::IdlePoll() {
    idlePoll = true;
    host->ProcessWindowsMessage();
    idlePoll = false;
}

Bitmap16& Ui::Screen() { return *wm->screen; }

res::Def* Ui::GetSprite(const char* name) { return res::LoadDef(*res, name); }
res::Pcx8Resource* Ui::GetBitmap816(const char* name) { return res::LoadPcx8(*res, name); }
res::Pcx16Resource* Ui::GetBitmap16(const char* name) { return res::LoadPcx16(*res, name); }
res::Font* Ui::GetFont(const char* name) {
    res::Font* f = res::LoadFont(*res, name);
    if (f) f->SetSignedIndex(signedFontIndex);
    return f;
}
void Ui::Dispose(res::ResourceItem* item) {
    if (item) res->cache->Release(item);
}

// ---- Widget ----

Widget::Widget(Ui& u, int x0, int y0, int w, int h, int id0, int style0)
    : ui(u), id(static_cast<int16_t>(id0)), style(static_cast<int16_t>(style0)), x(static_cast<int16_t>(x0)),
      y(static_cast<int16_t>(y0)), width(static_cast<int16_t>(w)), height(static_cast<int16_t>(h)) {}

Widget::~Widget() {
    if (ui.lastHoverWidget == this) ui.lastHoverWidget = nullptr;
}

void Widget::Initialize(int x0, int y0, int w, int h, int id0, int style0) {
    parent = nullptr;
    prev = nullptr;
    next = nullptr;
    x = static_cast<int16_t>(x0);
    y = static_cast<int16_t>(y0);
    width = static_cast<int16_t>(w);
    height = static_cast<int16_t>(h);
    id = static_cast<int16_t>(id0);
    status = kStActive | kStDrawn;
    priority = -1;
    style = static_cast<int16_t>(style0);
}

int Widget::Open(int newPriority, Window* p) {
    priority = static_cast<int16_t>(newPriority);
    parent = p;
    return 0;
}

int Widget::ScreenX() const { return x + parent->x; }
int Widget::ScreenY() const { return y + parent->y; }

int Widget::Main(Message& msg) {
    if (sleepCount > 0) return 0;
    switch (msg.id) {
    case kMsgMouseMove: {
        if (!(status & kStActive)) break;
        const int16_t mx = static_cast<int16_t>(msg.codeX - parent->x);
        const int16_t my = static_cast<int16_t>(msg.codeY - parent->y);
        if (!Hit(mx, my)) break;
        msg.codeY = id;
        if (ui.lastHoverWidget != this) {
            ui.lastHoverWidget = this;
            ProcessHover();
        }
        return 2;
    }
    case kMsgWidget:
        switch (msg.codeX) {
        case kCmdDraw:
            if (status & kStDrawn) Draw();
            if ((status & (kStDrawn | kStDimmed)) == (kStDrawn | kStDimmed)) Dim();
            break;
        case kCmdSetStatus:
            if (msg.codeY != id) break;
            if (msg.extra == kStDimmedNoDraw) {
                status |= kStDimmed;
                return 1;
            }
            status = static_cast<int16_t>(status | msg.extra);
            if (msg.extra == kStDisabled) return 1;
            if (status & kStDimmed) {
                Draw();
                Dim();
            }
            if (status & kStUpdate) {
                ui.wm->UpdateScreen(ScreenX(), ScreenY(), width, height);
                status = static_cast<int16_t>(status & ~kStUpdate);
            }
            return 1;
        case kCmdClearStatus: {
            if (msg.codeY != id) break;
            const int16_t flags = static_cast<int16_t>(msg.extra);
            if (msg.extra == kStDimmedNoDraw) {
                status = static_cast<int16_t>(status & ~kStDimmed);
                return 1;
            }
            status = static_cast<int16_t>(status & ~flags);
            if (flags & kStDimmed) Draw();
            if (flags & kStUpdate) ui.wm->UpdateScreen(ScreenX(), ScreenY(), width, height);
            return 1;
        }
        case kCmdSetX:
            if (msg.codeY != id) break;
            x = static_cast<int16_t>(msg.extra);
            return 1;
        case kCmdSetY:
            if (msg.codeY != id) break;
            y = static_cast<int16_t>(msg.extra);
            return 1;
        case kCmdSetWidth:
            if (msg.codeY != id) break;
            width = static_cast<int16_t>(msg.extra);
            return 1;
        }
        break;
    }
    return 0;
}

int Widget::SendMessage(int command, int extra) {
    Message msg;
    msg.id = kMsgWidget;
    msg.codeX = command;
    msg.codeY = id;
    msg.extra = extra;
    msg.window = parent;
    return Main(msg);
}

void Widget::Dim() const { ui.Screen().Darken(ScreenX(), ScreenY(), width, height); }

void Widget::SetHelpText(const char* text, const char* rclick, bool copyText) {
    rollOver_ = nullptr;
    rightClick_ = nullptr;
    if (copyText) {
        freeText_ = true;
        if (text) {
            ownRollOver_ = text;
            rollOver_ = ownRollOver_.c_str();
        }
        if (rclick) {
            ownRightClick_ = rclick;
            rightClick_ = ownRightClick_.c_str();
        }
    } else {
        freeText_ = false;
        rollOver_ = text;
        rightClick_ = rclick;
    }
}

void Widget::ProcessHover() { parent->HandleWidgetHover(this); }

void Widget::Enable(bool on) {
    if (on)
        SendMessage(kCmdClearStatus, kStDisabled);
    else
        SendMessage(kCmdSetStatus, kStDisabled);
}

// ---- Window ----

Window::Window(Ui& u, int x0, int y0, int w, int h, uint32_t t) : ui(u), type(t), x(x0), y(y0), width(w), height(h) {}

Window::~Window() = default;

int Window::Open(int newPriority, bool update) {
    if (status & 1) return 3;
    if (type & kWinSaveBackground) {
        if (SaveBackground()) return 3;
    }
    priority = newPriority;
    if (type & kWinShadowed) {
        Bitmap16& s = ui.Screen();
        s.Darken(x + width, y + 9, 7, height - 9);
        s.Darken(x + width, y + 8, 8, height - 8);
        s.Darken(x + 9, y + height, width - 2, 7);
        s.Darken(x + 8, y + height, width, 8);
    }
    if (ui.host->VideoPlaying()) {
        DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
        ui.host->VideoDrawCurrentFrame();
        if (update && !(type & kWinFixedLayer)) {
            if (type & kWinShadowed)
                ui.wm->UpdateScreen(x, y, width + 8, height + 8);
            else
                ui.wm->UpdateScreen(x, y, width, height);
        }
    } else {
        DrawWindow(update, kAllWidgetsLow, kAllWidgetsHigh);
    }
    status = 1;
    return 0;
}

void Window::Close(bool update) {
    if ((type & kWinSaveBackground) && (status & 1)) RestoreBackground(update);
    Widget* current = tailWidget;
    while (current) {
        Widget* p = current->prev;
        RemoveWidget(current);
        current = p;
    }
    status = 0;
}

void Window::AddWidget(Widget* w, int newPriority) {
    Widget* current = tailWidget;
    if (newPriority == -1) newPriority = current ? current->priority + 1 : 0;
    if (w->Open(newPriority, this)) return;
    while (current && current->priority > newPriority) current = current->prev;
    if (!current) {
        w->next = headWidget;
        w->prev = nullptr;
        headWidget = w;
        if (!tailWidget) tailWidget = w;
    } else if (!current->next) {
        w->prev = tailWidget;
        w->next = nullptr;
        tailWidget->next = w;
        tailWidget = w;
    } else {
        w->prev = current;
        w->next = current->next;
        current->next->prev = w;
        current->next = w;
    }
}

void Window::RemoveWidget(Widget* w) {
    if (!w) return;
    w->Close();
    if (w == headWidget) {
        Widget* n = w->next;
        headWidget = n;
        if (!n)
            tailWidget = nullptr;
        else
            n->prev = nullptr;
    } else if (w == tailWidget) {
        Widget* p = w->prev;
        tailWidget = p;
        p->next = nullptr;
    } else {
        w->prev->next = w->next;
        w->next->prev = w->prev;
    }
    // The original unlinks a second time: a widget without a predecessor (the head) empties the whole list.
    Widget* p = w->prev;
    if (!p) {
        headWidget = tailWidget = nullptr;
    } else {
        Widget* n = w->next;
        p->next = n;
        if (n) n->prev = p;
    }
}

void Window::RemoveAndDeleteWidget(int wid) {
    Widget* current = headWidget;
    while (current) {
        Widget* n = current->next;
        if (current->id == wid) RemoveWidget(current);
        current = n;
    }
}

int Window::BroadcastMessage(Message& msg) {
    int result = 0;
    Widget* current = tailWidget;
    if (focusId != -1) {
        if (Widget* focused = GetWidget(focusId)) {
            result = focused->Main(msg);
            if (result) return result;
        }
    }
    while (current) {
        result = current->Main(msg);
        if (result > 0 && result <= 2) return result;
        current = current->prev;
    }
    return result;
}

int Window::BroadcastMessage(int mid, int codeX, int codeY, int extra) {
    Message msg;
    msg.id = mid;
    msg.codeX = codeX;
    msg.codeY = codeY;
    msg.extra = extra;
    return BroadcastMessage(msg);
}

Widget* Window::GetWidget(int wid) {
    for (Widget* current = tailWidget; current; current = current->prev)
        if (current->id == wid) return current;
    return nullptr;
}

void Window::DrawWindow(bool update, int lowId, int highId) {
    Message msg;
    msg.id = kMsgWidget;
    msg.codeX = kCmdDraw;
    for (Widget* current = headWidget; current;) {
        ui.host->PollSound();
        if (lowId == kAllWidgetsLow && highId == kAllWidgetsHigh)
            current->Main(msg);
        else if (lowId <= current->id && current->id <= highId)
            current->Main(msg);
        current = current->next;
    }
    if (update && !(type & kWinFixedLayer)) {
        ui.host->VideoDrawCurrentFrame();
        if (type & kWinShadowed)
            ui.wm->UpdateScreen(x, y, width + 8, height + 8);
        else
            ui.wm->UpdateScreen(x, y, width, height);
    }
}

int Window::SaveBackground() {
    if (type & kWinShadowed)
        background = std::make_unique<Bitmap16>(width + 8, height + 8);
    else
        background = std::make_unique<Bitmap16>(width, height);
    background->Grab(ui.Screen(), x, y);
    return 0;
}

void Window::RestoreBackground(bool update) {
    if (!background) return;
    Bitmap16& s = ui.Screen();
    background->Draw(0, 0, background->Width(), background->Height(), s.Map(0, 0), x, y, s.Width(), s.Height(), s.Pitch(),
                     false);
    if (update) ui.wm->UpdateScreen(x, y, background->Width(), background->Height());
    background.reset();
}

void Window::CenterWindow(int cx, int cy) {
    int startX = x, startY = y, startW = width, startH = height;
    if (cx == -1) cx = (kScreenWidth - width) / 2;
    if (cy == -1) cy = (kScreenHeight - height) / 2;
    if (cx < 0) cx = 0;
    if (cy < 0) cy = 0;
    if (width + cx > kScreenWidth) cx = kScreenWidth - width;
    if (height + cy > kScreenHeight) cy = kScreenHeight - height;
    if (!background) {
        x = cx;
        y = cy;
        return;
    }
    background->Draw(0, 0, background->Width(), background->Height(), ui.Screen(), x, y, false);
    x = cx;
    y = cy;
    background->Grab(ui.Screen(), x, y);
    DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    startW += std::abs(x - startX);
    startH += std::abs(y - startY);
    if (x < startX) startX = x;
    if (y < startY) startY = y;
    ui.wm->UpdateScreen(startX, startY, startW, startH);
}

int Window::FindWidget(int mx, int my) const {
    Widget* w = FindWidgetPtr(mx, my);
    return w ? w->id : -1;
}

Widget* Window::FindWidgetPtr(int mx, int my) const {
    mx -= x;
    my -= y;
    for (size_t i = widgets.size(); i-- > 0;) {
        Widget* w = widgets[i];
        if (mx >= w->x && my >= w->y && mx < w->x + w->width && my < w->y + w->height && (w->status & kStActive) &&
            !(w->status & kStDimmed) && !(w->status & kStDimmedNoDraw))
            return w;
    }
    return nullptr;
}

void Window::EnableAllWidgets(bool enable) {
    for (Widget* current = headWidget; current; current = current->next) current->Enable(enable);
}

void Window::DoModal(bool fadeIn) { ui.wm->DoDialog(this, Handler, fadeIn); }

void Window::SetFocus(int wid) {
    if (focusId != -1) {
        Widget* current = GetWidget(focusId);
        focusId = -1;
        if (current) current->OnKillFocus();
    }
    focusId = wid;
    if (wid != -1) {
        if (Widget* current = GetWidget(wid)) current->OnSetFocus();
    }
}

int Window::Handler(Message& msg) { return msg.window->HandleMessage(msg); }

void Window::DeleteWidgets() {
    for (Widget*& w : widgets) {
        for (auto it = owned_.begin(); it != owned_.end(); ++it)
            if (it->get() == w) {
                owned_.erase(it);
                break;
            }
    }
    widgets.clear();
}

void Window::AddWidgetsToMessageStream() {
    // A null entry is memError in the original (the game ends); the port skips it.
    for (Widget* w : widgets)
        if (w) AddWidget(w, -1);
}

void Window::SleepAllWidgets(bool sleep) {
    if (sleep) {
        if (sleepCount++ == 0) OnSleepChange(true);
    } else {
        if (--sleepCount == 0) OnSleepChange(false);
    }
}

void Window::OnSleepChange(bool on) {
    for (Widget* w : widgets) w->Sleep(on);
}

// ---- WindowEx ----

bool WindowEx::ProcessHover(int mouseX, int mouseY) {
    TextWidget* rollover = GetRolloverWidget();
    if (!rollover) return false;
    Widget* hit = FindWidgetPtr(mouseX, mouseY);
    const int hid = hit ? hit->id : -1;
    if (hid != rolloverId) {
        rolloverId = hid;
        const char* text = "";
        if (hit) {
            text = hit->HelpText();
            if (!text) text = "";
            ui.host->SetPointer(1);
        } else {
            ui.host->SetPointer(0);
        }
        rollover->SetText(text);
        DrawWindow(false, rollover->id, rollover->id);
        ui.wm->UpdateScreen(rollover->x + x, rollover->y + y, rollover->width, rollover->height);
    }
    return true;
}

bool WindowEx::ProcessRightSelect(int wid) {
    Widget* current = GetWidget(wid);
    if (!current) return false;
    const char* text = current->RclickText();
    if (!text || !*text) return false;
    ui.host->HelpPopup(text);
    return true;
}

int WindowEx::WindowHandler(Message& msg) {
    bool exitFlag = false;
    if ((msg.qualifier & kModRight) && (msg.codeX == kEvSelect || msg.codeX == kEvRightSelect)) {
        if (ProcessRightSelect(msg.codeY)) return 1;
    } else if (msg.id == kMsgMouseMove) {
        if (ProcessHover(msg.mouseX, msg.mouseY)) return 1;
    } else if (msg.id == kMsgWidget && msg.codeX == kEvDeselect) {
        OnWidgetDeselect(msg.codeY, exitFlag);
    } else {
        return 0;
    }
    if (exitFlag) {
        msg.id = kMsgWidget;
        msg.codeY = kEvEndDialog;
        msg.codeX = kEvEndDialog;
        return 2;
    }
    return 0;
}

void WindowEx::SetHelpText(const HelpText* help, int start, int stop, bool copyText) {
    for (int i = start; i < stop; ++i)
        if (Widget* w = GetWidget(i)) w->SetHelpText(help[i - start].text, help[i - start].rclick, copyText);
}

// ---- SubWindow ----

void SubWindow::AddWidget(Widget* w, int newPriority) {
    w->x = static_cast<int16_t>(w->x + static_cast<int16_t>(x));
    w->y = static_cast<int16_t>(w->y + static_cast<int16_t>(y));
    if (w->id < lowId) lowId = w->id;
    if (w->id > highId) highId = w->id;
    parent->AddWidget(w, newPriority);
}

void SubWindow::Draw(bool update, int lowIdArg, int highIdArg) {
    if (lowIdArg == kAllWidgetsLow) lowIdArg = lowId;
    if (highIdArg == kAllWidgetsHigh) highIdArg = highId;
    parent->DrawWindow(false, lowIdArg, highIdArg);
    if (update) parent->ui.wm->UpdateScreen(x + parent->x, y + parent->y, width, height);
}

void SubWindow::SaveBackground() {
    Ui& ui = parent->ui;
    background = std::make_unique<Bitmap16>(width, height);
    ui.host->PollSound();
    background->Grab(ui.Screen(), x + parent->x, y + parent->y);
    ui.host->PollSound();
}

void SubWindow::RestoreBackground() {
    if (!background) return;
    Ui& ui = parent->ui;
    const int dx = x + parent->x, dy = y + parent->y;
    background->Draw(0, 0, background->Width(), background->Height(), ui.Screen(), dx, dy, false);
    ui.wm->UpdateScreen(dx, dy, width + 1, height);
    background.reset();
}

// ---- WindowManager ----

WindowManager::WindowManager(Ui& u) : ui(u) {}

WindowManager::~WindowManager() = default;

int WindowManager::Open(int newPriority, int w, int h, int pitch, uint16_t* pixels) {
    screen = std::make_unique<Bitmap16>(0, 0);
    screen->Reference(w, h, pitch, pixels);
    screen->FillRect(0, 0, kScreenWidth, kScreenHeight, 0);
    ui.host->Blit(0, 0, kScreenWidth, kScreenHeight);
    ui.host->SetPointer(0);
    ui.host->ShowPointer(true);
    priority = newPriority;
    id = 32;
    status = 1;
    return 0;
}

void WindowManager::Close() {
    if (status != 1) return;
    Window* w = tailWindow;
    while (w) {
        Window* p = w->prevWindow;
        RemoveWindow(w);
        w = p;
    }
    screen.reset();
    fizzleSource.reset();
    status = 0;
}

int WindowManager::Main(Message& msg) {
    int result = 0;
    for (Window* w = tailWindow; w; w = w->prevWindow) {
        if (w->sleepCount > 0) continue;
        result = w->BroadcastMessage(msg);
        if (result > 0 && result <= kForward) break;
    }
    return result;
}

int WindowManager::BroadcastMessage(int msgId, int codeX, int codeY, int extra) {
    Message msg;
    msg.id = msgId;
    msg.codeX = codeX;
    msg.codeY = codeY;
    msg.extra = extra;
    return Main(msg);
}

void WindowManager::AddWindow(Window* nw, int newPriority, bool update) {
    Window* at = tailWindow;
    if (nw->type & kWinFixedLayer) {
        newPriority = 0;
    } else {
        if (newPriority == -1) newPriority = tailWindow ? tailWindow->priority + 1 : 0;
        if (newPriority != 0 && !headWindow) return;
    }
    if (nw->Open(newPriority, update)) return;
    while (at && at->priority > newPriority) at = at->prevWindow;
    if (!at) {
        nw->nextWindow = headWindow;
        nw->prevWindow = nullptr;
        headWindow = nw;
        if (!tailWindow) tailWindow = nw;
    } else if (!at->nextWindow) {
        nw->prevWindow = tailWindow;
        nw->nextWindow = nullptr;
        tailWindow->nextWindow = nw;
        tailWindow = nw;
    } else {
        nw->prevWindow = at;
        nw->nextWindow = at->nextWindow;
        at->nextWindow->prevWindow = nw;
        at->nextWindow = nw;
    }
    activeWindow = lastActive;
    lastActive = nw;
}

void WindowManager::RemoveWindow(Window* kw) {
    if (!kw) return;
    kw->Close(true);
    if (kw == headWindow) {
        headWindow = kw->nextWindow;
        if (!headWindow)
            tailWindow = nullptr;
        else
            headWindow->prevWindow = nullptr;
    } else if (kw == tailWindow) {
        tailWindow = kw->prevWindow;
        tailWindow->nextWindow = nullptr;
    } else {
        if (Window* p = kw->prevWindow) p->nextWindow = kw->nextWindow;
        if (Window* n = kw->nextWindow) n->prevWindow = kw->prevWindow;
    }
    if (activeWindow == kw) activeWindow = nullptr;
    lastActive = activeWindow ? activeWindow : tailWindow;
}

void WindowManager::SleepAllWindows(bool sleep) {
    if (sleep) {
        for (Window* w = tailWindow; w; w = w->prevWindow) w->SleepAllWidgets(true);
    } else {
        for (Window* w = headWindow; w; w = w->nextWindow) w->SleepAllWidgets(false);
    }
}

int WindowManager::DoDialog(Window* dialog, DialogHandler handler, int fadeIn) {
    if (ui.dialogNestCount++ == 0) ui.host->SetNoDialogMenus(0);
    ui.inDialog = 1;
    SleepAllWindows(true);
    lastHover = -1;
    if (dialog) AddWindow(dialog, -1, true);
    if (fadeIn) FadeScreen(0, 4, false);
    ui.input->Flush();
    Message msg;
    dialogReturn = -1;
    bool endFlag = false;
    while (!endFlag) {
        ui.host->PollSound();
        ui.IdlePoll();
        msg = ui.input->GetEvent();
        msg.window = dialog;
        ui.host->MouseMain(msg);
        if (dialog && (msg.id != kMsgMouseMove || ui.sendMouseMoveMessages)) {
            const int result = dialog->BroadcastMessage(msg);
            if (result == kConsume) continue;
            if (result == kForward && msg.id == kMsgWidget && msg.codeX == kEvEndDialog) {
                dialogReturn = msg.codeY;
                endFlag = true;
            }
        }
        msg.window = dialog;
        if (handler(msg) == kForward && msg.id == kMsgWidget && msg.codeX == kEvEndDialog) endFlag = true;
    }
    if (dialog) RemoveWindow(dialog);
    SleepAllWindows(false);
    ui.inDialog = 0;
    if (--ui.dialogNestCount == 0) ui.host->SetNoDialogMenus(1);
    return 0;
}

int WindowManager::DoDialogDraw(Window* dialog, DialogHandler handler, DialogHandler drawHandler, int fadeIn) {
    if (ui.dialogNestCount++ == 0) ui.host->SetNoDialogMenus(0);
    ui.inDialog = 1;
    SleepAllWindows(true);
    lastHover = -1;
    if (dialog) AddWindow(dialog, -1, true);
    Message msg;
    bool endFlag = false;
    drawHandler(msg);
    if (fadeIn) FadeScreen(0, 4, false);
    ui.input->Flush();
    dialogReturn = -1;
    while (!endFlag) {
        ui.host->PollSound();
        ui.IdlePoll();
        msg = ui.input->GetEvent();
        msg.window = dialog;
        ui.host->MouseMain(msg);
        if (dialog && (msg.id != kMsgMouseMove || ui.sendMouseMoveMessages)) {
            if (dialog->BroadcastMessage(msg) == kForward && msg.id == kMsgWidget && msg.codeX == kEvEndDialog) {
                dialogReturn = msg.codeY;
                endFlag = true;
            }
        }
        msg.window = dialog;
        if (handler(msg) == kForward && msg.id == kMsgWidget) {
            switch (msg.codeX) {
            case kEvEndDialog: endFlag = true; break;
            case kEvRedraw: drawHandler(msg); break;
            }
        }
    }
    if (dialog) RemoveWindow(dialog);
    ui.input->Flush();
    SleepAllWindows(false);
    ui.inDialog = 0;
    if (--ui.dialogNestCount == 0) ui.host->SetNoDialogMenus(1);
    return 0;
}

// heroWindowManager::doQuickView GOG 0x602a40.
// not ported (the host's): CDPlayHeroes::getNetMsgHandler GOG 0x5537a0
void WindowManager::DoQuickView(Window* w) {
    ui.host->HidePointer();
    SleepAllWindows(true);
    if (w) AddWindow(w, -1, true);
    for (;;) {
        ui.host->PollSound();
        ui.IdlePoll();
        const Message msg = ui.input->GetEvent();
        const bool done = msg.id == kMsgRightUp || msg.id == kMsgLeftDown || msg.id == kMsgLeftUp;
        // g_remoteOn && g_dPlay: the session's handler (checkHandleNet(1, 0)); a message that aborts popups ends it.
        if (quickViewNet && quickViewNet()) break;
        if (done) break;
    }
    if (w) RemoveWindow(w);
    SleepAllWindows(false);
    ui.host->ShowPointer(false);
}

void WindowManager::UpdateScreen(int x, int y, int w, int h) {
    if (waitingForFadeIn) return;
    ui.host->PollSound();
    // Only the origin is clamped at 0, the size is not shortened (the original's quirk).
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    if (x + w > kScreenWidth) w = kScreenWidth - x;
    if (y + h > kScreenHeight) h = kScreenHeight - y;
    BlitToScreen(x, y, w, h);
    ui.host->PollSound();
}

void WindowManager::BlitToScreen(int x, int y, int w, int h) {
    if (w > 0 && h > 0) ui.host->Blit(x, y, x + w, y + h);
}

void WindowManager::FadeScreen(int inOut, int speed, bool expectFadeIn) {
    if (inOut == 1) {
        if (expectFadeIn) ui.host->HidePointer();
        FadeToBlack(speed, expectFadeIn);
        if (expectFadeIn) waitingForFadeIn = true;
    } else {
        FadeFromBlack(speed);
        if (waitingForFadeIn) ui.host->ShowPointer(false);
        waitingForFadeIn = false;
    }
}

namespace {
// The fades work on pixel pairs: each mask is doubled into both halves of a dword.
uint32_t Pair(uint32_t m) { return (m << 16) | m; }
}  // namespace

void WindowManager::FadeToBlack(int /*speed*/, bool expectFadeIn) {
    const uint32_t red2 = Pair(Bitmap16::masks.r), green2 = Pair(Bitmap16::masks.g), blue2 = Pair(Bitmap16::masks.b);
    const int period = 50;
    Bitmap16 source(kScreenWidth, kScreenHeight);
    source.Grab(*screen, 0, 0);
    for (int shift = 0; shift < 3; ++shift) {
        const uint32_t next = ui.Time() + period;
        const uint32_t start = ui.Time();
        uint8_t* dst = reinterpret_cast<uint8_t*>(screen->Map(0, 0));
        const uint8_t* src = reinterpret_cast<const uint8_t*>(source.Map(0, 0));
        for (int row = 0; row < kScreenHeight; ++row, dst += screen->Pitch(), src += source.Pitch()) {
            for (int col = 0; col < kScreenWidth / 2; ++col) {
                uint32_t pair;
                std::memcpy(&pair, src + col * 4, 4);
                const uint32_t b = (pair & red2) >> shift, g = (pair & green2) >> shift, r = (pair & blue2) >> shift;
                const uint32_t out = (r & blue2) | (g & green2) | (b & red2);
                std::memcpy(dst + col * 4, &out, 4);
            }
        }
        BlitToScreen(0, 0, kScreenWidth, kScreenHeight);
        if (ui.Time() - start > static_cast<uint32_t>(period)) break;
        ui.DelayTil(next);
    }
    screen->FillRect(0, 0, kScreenWidth, kScreenHeight, 0);
    BlitToScreen(0, 0, kScreenWidth, kScreenHeight);
    if (expectFadeIn) source.Draw(0, 0, kScreenWidth, kScreenHeight, *screen, 0, 0, false);
}

void WindowManager::FadeFromBlack(int /*speed*/) {
    const uint32_t red2 = Pair(Bitmap16::masks.r), green2 = Pair(Bitmap16::masks.g), blue2 = Pair(Bitmap16::masks.b);
    const int period = 50;
    Bitmap16 from(kScreenWidth, kScreenHeight);
    from.Grab(*screen, 0, 0);
    for (int shift = 2; shift > 0; --shift) {
        const uint32_t deadline = ui.Time() + period;
        const uint32_t started = ui.Time();
        uint8_t* dst = reinterpret_cast<uint8_t*>(screen->Map(0, 0));
        const uint8_t* src = reinterpret_cast<const uint8_t*>(from.Map(0, 0));
        for (int row = 0; row < kScreenHeight; ++row, dst += screen->Pitch(), src += from.Pitch()) {
            for (int col = 0; col < kScreenWidth / 2; ++col) {
                uint32_t pair;
                std::memcpy(&pair, src + col * 4, 4);
                const uint32_t b = (pair & red2) >> shift, g = (pair & green2) >> shift, r = (pair & blue2) >> shift;
                const uint32_t out = (r & blue2) | (g & green2) | (b & red2);
                std::memcpy(dst + col * 4, &out, 4);
            }
        }
        BlitToScreen(0, 0, kScreenWidth, kScreenHeight);
        if (ui.Time() - started > static_cast<uint32_t>(period)) break;
        ui.DelayTil(deadline);
    }
    from.Draw(0, 0, kScreenWidth, kScreenHeight, *screen, 0, 0, false);
    BlitToScreen(0, 0, kScreenWidth, kScreenHeight);
}

void WindowManager::SaveFizzleSourceX(int sx, int sy, int w, int h) {
    if (!ui.completeDrawEnabled) return;
    if (sx < 0) {
        w += sx;
        sx = 0;
    }
    if (sy < 0) {
        h += sy;
        sy = 0;
    }
    if (sx + w > kScreenWidth) w = kScreenWidth - sx;
    if (sy + h > kScreenHeight) h = kScreenHeight - sy;
    if (w > 0 && h > 0) {
        fizzleSource = std::make_unique<Bitmap16>(w, h);
        fizzleSource->Grab(*screen, sx, sy);
    }
}

void WindowManager::FizzleForwardX(int sx, int sy, int w, int h, int fadeTime) {
    if (!ui.completeDrawEnabled) return;
    if (sx < 0) {
        w += sx;
        sx = 0;
    }
    if (sy < 0) {
        h += sy;
        sy = 0;
    }
    if (sx + w > kScreenWidth) w = kScreenWidth - sx;
    if (sy + h > kScreenHeight) h = kScreenHeight - sy;
    if (w <= 0 || h <= 0) return;
    const int savedCycling = colorCyclingOn;
    colorCyclingOn = 0;
    if (fadeTime == -1) fadeTime = 33;
    Bitmap16 destination(w, h);
    destination.Grab(*screen, sx, sy);
    const ChannelMasks m = Bitmap16::masks;
    for (int frame = 0; frame < 8; ++frame) {
        const uint32_t deadline = ui.Time() + fadeTime;
        const int alpha = (frame << 16) / 8;
        for (int row = 0; row < h; ++row) {
            uint16_t* d = screen->Map(sx, sy + row);
            const uint16_t* t = destination.Map(0, row);
            const uint16_t* s = fizzleSource->Map(0, row);
            for (int col = 0; col < w; ++col) {
                const int fr = s[col] & m.r, tr = t[col] & m.r;
                const int fg = s[col] & m.g, tg = t[col] & m.g;
                const int fb = s[col] & m.b, tb = t[col] & m.b;
                const int r = ((tr - fr) * alpha >> 16) + fr;
                const int g = ((tg - fg) * alpha >> 16) + fg;
                const int b = ((tb - fb) * alpha >> 16) + fb;
                d[col] = static_cast<uint16_t>((r & m.r) | (g & m.g) | (b & m.b));
            }
        }
        ui.host->PollSound();
        BlitToScreen(sx, sy, w, h);
        ui.DelayTil(deadline);
    }
    destination.Draw(0, 0, w, h, *screen, sx, sy, false);
    BlitToScreen(sx, sy, w, h);
    colorCyclingOn = savedCycling;
    ReleaseFizzleSource();
}

}  // namespace h3::ui
