#include "h3/ui/window.h"

#include "h3/mod/options.h"
#include "h3/ui/hd_pictures.h"
#include "h3/ui/sprite.h"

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
    delaying = true;
    while (!IsPast(t)) {
        host->ProcessWindowsMessage();
        host->PollSound();
    }
    delaying = false;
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

bool Ui::HdScreens() const { return hd && HdPictures::RoomForBorders(Layout()); }
const char* Ui::HdPicture(const char* own, const char* hdName) const {
    return HdScreens() && res::HasPcx8(*res, hdName) ? hdName : own;
}
const char* Ui::HdPictureAnySize(const char* own, const char* hdName) const {
    return hd && res::HasPcx8(*res, hdName) ? hdName : own;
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

// widget::widget GOG 0x5fe340
Widget::Widget(Ui& u, int x0, int y0, int w, int h, int id0, int style0)
    : ui(u), id(static_cast<int16_t>(id0)), style(static_cast<int16_t>(style0)), x(static_cast<int16_t>(x0)),
      y(static_cast<int16_t>(y0)), width(static_cast<int16_t>(w)), height(static_cast<int16_t>(h)) {}

// widget::~widget GOG 0x5fe430
Widget::~Widget() {
    if (ui.lastHoverWidget == this) ui.lastHoverWidget = nullptr;
}

// widget::initialize GOG 0x5fe480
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

// widget::open GOG 0x5fe4d0
int Widget::Open(int newPriority, Window* p) {
    priority = static_cast<int16_t>(newPriority);
    parent = p;
    return 0;
}

int Widget::ScreenX() const { return x + parent->x; }
int Widget::ScreenY() const { return y + parent->y; }

// widget::main GOG 0x5fe4f0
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

namespace {
// Where a window's shadow and saved background lie: the surface with its canvas's place on it, for on a larger screen
// they reach past the 800x600 canvas (HD.SoD's windows have the whole screen's coordinates).
struct Around {
    Bitmap16& surface;
    int x, y;
    explicit Around(const Window& w) : surface(w.ui.wm->Full() ? *w.ui.wm->Full() : w.ui.Screen()), x(w.x), y(w.y) {
        if (!w.ui.wm->Full()) return;
        const WindowManager::Rect canvas = w.ui.wm->CanvasRect(w.OwnCanvas());
        x += canvas.x, y += canvas.y;
    }
};
}  // namespace

void Window::PlacePlayed(int& px, int& py) const {
    const int down = py - played->y;
    px += x - played->x;
    py = y + down + (down >= played->bottomFrom ? height - played->height : 0);
}

// heroWindow::open GOG 0x5feae0
int Window::Open(int newPriority, bool update) {
    if (status & 1) return 3;
    const WindowManager::CanvasScope canvas(ui.wm, OwnCanvas());
    if (type & kWinSaveBackground) {
        if (SaveBackground()) return 3;
    }
    priority = newPriority;
    if (type & kWinShadowed) DarkenShadow();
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

// heroWindow::close GOG 0x5fec60
void Window::Close(bool update) {
    const WindowManager::CanvasScope canvas(ui.wm, OwnCanvas());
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

// HD's own pair (HD_SOD 0x010cb4b0, 0x010cb240 / 0x5ff270): the lists are built again, the priorities from 0.
void Window::HdMoveWidget(Widget* w, bool first) {
    if (!w) return;
    std::vector<Widget*> order;
    for (Widget* p = headWidget; p; p = p->next)
        if (p != w) order.push_back(p);
    order.insert(first ? order.begin() : order.end(), w);
    headWidget = tailWidget = nullptr;
    for (Widget* p : order) AddWidget(p, -1);
    widgets.erase(std::remove(widgets.begin(), widgets.end(), w), widgets.end());
    widgets.insert(first ? widgets.begin() : widgets.end(), w);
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
    const WindowManager::CanvasScope canvas(ui.wm, OwnCanvas());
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
    if (ui.wm && ui.wm->beforeDrawWindow) ui.wm->beforeDrawWindow(*this);
    const WindowManager::CanvasScope canvas(ui.wm, OwnCanvas());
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
        if (ui.hd && ui.wm->UpdateLook(*this)) return;
        if (type & kWinShadowed)
            ui.wm->UpdateScreen(x, y, width + 8, height + 8);
        else
            ui.wm->UpdateScreen(x, y, width, height);
    }
}

void Window::DarkenShadow() {
    const Around at(*this);
    at.surface.Darken(at.x + width, at.y + 9, 7, height - 9);
    at.surface.Darken(at.x + width, at.y + 8, 8, height - 8);
    at.surface.Darken(at.x + 9, at.y + height, width - 2, 7);
    at.surface.Darken(at.x + 8, at.y + height, width, 8);
}

int Window::SaveBackground() {
    if (type & kWinShadowed)
        background = std::make_unique<Bitmap16>(width + 8, height + 8);
    else
        background = std::make_unique<Bitmap16>(width, height);
    const Around at(*this);
    background->Grab(at.surface, at.x, at.y);
    return 0;
}

void Window::RestoreBackground(bool update) {
    if (!background) return;
    const Around at(*this);
    background->Draw(0, 0, background->Width(), background->Height(), at.surface, at.x, at.y, false);
    if (update) ui.wm->UpdateScreen(x, y, background->Width(), background->Height());
    background.reset();
}

void Window::PlaceFrom(const ScreenLayout& was, int& px, int& py) const {
    if (!fullScreen) return;
    px += ((Layout().w - width) >> 1) - ((was.w - width) >> 1);
    py += ((Layout().h - height) >> 1) - ((was.h - height) >> 1);
}

bool Window::StaysAtNewSize() const { return !fullScreen || width < Layout().w; }

void Window::CenterWindow(int cx, int cy) {
    const WindowManager::CanvasScope canvas(ui.wm, OwnCanvas());
    int startX = x, startY = y, startW = width, startH = height;
    const int screenW = fullScreen ? Layout().w : kScreenWidth, screenH = fullScreen ? Layout().h : kScreenHeight;
    // With HD on the middle and the edges are the whole surface's (HD.UI.HiRezCore: patches 1433..1438), so the odd
    // pixel of a surface like 1707x1067 falls as there; the place itself stays the canvas's.
    WindowManager::Rect canvasAt{0, 0, 0, 0};
    const bool whole = !fullScreen && ui.wm && ui.wm->Full() && !Layout().Original();
    if (whole) canvasAt = ui.wm->CanvasRect(OwnCanvas());
    const int areaW = whole ? Layout().w : screenW, areaH = whole ? Layout().h : screenH;
    if (cx == -1) cx = (areaW - width) / 2 - canvasAt.x;
    if (cy == -1) cy = (areaH - height) / 2 - canvasAt.y;
    cx = std::min(std::max(cx, -canvasAt.x), areaW - canvasAt.x - width);
    cy = std::min(std::max(cy, -canvasAt.y), areaH - canvasAt.y - height);
    if (!background) {
        x = cx;
        y = cy;
        return;
    }
    const Around before(*this);
    background->Draw(0, 0, background->Width(), background->Height(), before.surface, before.x, before.y, false);
    x = cx;
    y = cy;
    const Around after(*this);
    background->Grab(after.surface, after.x, after.y);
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

// heroWindow::doModal GOG 0x5ff460.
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

// heroWindow::deleteWidgets GOG 0x5ff510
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

// heroWindow::addWidgetsToMessageStream GOG 0x5ff570.
void Window::AddWidgetsToMessageStream() {
    // A null entry is a widget whose new failed: memError in the original (the game ends). Our widgets are never null
    // (a failed allocation throws), so the arm is dead; the port skips such an entry.
    // not ported: memError GOG 0x4f42c0 (a failed new: unreachable here).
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

void Window::Awaken() {
    while (sleepCount > 0) SleepAllWidgets(false);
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
    // host: HelpPopup — normalDialog GOG 0x4f6570 (the widget's right-click text)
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

// The canvas the subwindow draws on. Beside the parent's canvas: the whole surface, with the parent's origin moved to its
// place there.
class SubWindow::Place {
public:
    explicit Place(const SubWindow& s)
        : canvas_(s.parent->ui.wm, s.beside ? Canvas::kWhole : s.parent->OwnCanvas()), parent_(*s.parent),
          whole_(parent_.fullScreen) {
        if (s.beside && !whole_) {
            const WindowManager::Rect at = parent_.ui.wm->CanvasRect(parent_.OwnCanvas());
            dx_ = at.x, dy_ = at.y;
        }
        parent_.x += dx_, parent_.y += dy_;
        if (s.beside) parent_.fullScreen = true;  // its own drawing takes the canvas by it
    }
    ~Place() {
        parent_.x -= dx_, parent_.y -= dy_;
        parent_.fullScreen = whole_;
    }
    Place(const Place&) = delete;
    Place& operator=(const Place&) = delete;

private:
    WindowManager::CanvasScope canvas_;
    Window& parent_;
    bool whole_;
    int dx_ = 0, dy_ = 0;
};

void SubWindow::UpdateScreen(int w, int h) {
    const Place place(*this);
    parent->ui.wm->UpdateScreen(x + parent->x, y + parent->y, w, h);
}

void SubWindow::Draw(bool update, int lowIdArg, int highIdArg) {
    const Place place(*this);
    if (lowIdArg == kAllWidgetsLow) lowIdArg = lowId;
    if (highIdArg == kAllWidgetsHigh) highIdArg = highId;
    parent->DrawWindow(false, lowIdArg, highIdArg);
    if (update) parent->ui.wm->UpdateScreen(x + parent->x, y + parent->y, width, height);
}

void SubWindow::SaveBackground() {
    const Place place(*this);
    Ui& ui = parent->ui;
    background = std::make_unique<Bitmap16>(width, height);
    ui.host->PollSound();
    background->Grab(ui.Screen(), x + parent->x, y + parent->y);
    ui.host->PollSound();
}

void SubWindow::RestoreBackground() {
    if (!background) return;
    const Place place(*this);
    Ui& ui = parent->ui;
    const int dx = x + parent->x, dy = y + parent->y;
    background->Draw(0, 0, background->Width(), background->Height(), ui.Screen(), dx, dy, false);
    ui.wm->UpdateScreen(dx, dy, width + 1, height);
    background.reset();
}

// ---- WindowManager ----

// heroWindowManager::heroWindowManager GOG 0x602170
WindowManager::WindowManager(Ui& u) : ui(u) {}

WindowManager::~WindowManager() = default;

void WindowManager::KeepOnly(const std::vector<Window*>& live) {
    headWindow = tailWindow = lastActive = nullptr;
    for (Window* w : live) {
        w->prevWindow = tailWindow, w->nextWindow = nullptr;
        (tailWindow ? tailWindow->nextWindow : headWindow) = w;
        tailWindow = w;
    }
    activeWindow = tailWindow;
    lastHover = dialogReturn = -1;
    waitingForFadeIn = false;
    placeNext.reset();
    fizzleSource.reset();
    if (surroundOwner_ && std::find(live.begin(), live.end(), surroundOwner_) == live.end())
        surroundOwner_ = nullptr, surroundKept_ = false, underSurround_.reset();
    ui.inDialog = 0;
    if (std::exchange(ui.dialogNestCount, 0)) ui.host->SetNoDialogMenus(1);
    ui.host->QuickViewPointer(false);  // left from under a quick view
    ui.sendMouseMoveMessages = 0;
    ui.idlePoll = ui.delaying = false;
    ui.lastHoverWidget = nullptr;
    ui.input->head = ui.input->tail;
    for (Window* w : live) w->Awaken();
    SelectTopCanvas();
}

// heroWindowManager::open GOG 0x6021b0
int WindowManager::Open(int newPriority, int w, int h, int pitch, uint16_t* pixels) {
    Bitmap16 surface;
    surface.Reference(w, h, pitch, pixels);
    return Open(newPriority, surface);
}

int WindowManager::Open(int newPriority, Bitmap16& surface) {
    const int w = surface.Width(), h = surface.Height();
    // not ported: memError GOG 0x4f42c0 - only when new of the screen Bitmap16 fails (an allocation failure).
    screen = std::make_unique<Bitmap16>(0, 0);
    full_ = std::make_unique<Bitmap16>(0, 0);
    full_->ReferencePart(surface, 0, 0, w, h);
    canvas_ = Canvas::kWhole;  // (so that the next line sets everything)
    SelectCanvas(Canvas::kCentred);
    inputCanvas_ = Canvas::kCentred;
    inputBeyond_ = false;
    ui.host->CanvasChanged(canvasX_, canvasY_, canvasW_, canvasH_, false);
    full_->FillRect(0, 0, w, h, 0);
    BlitWhole();
    // host: SetPointer - mouseManager::setPointer GOG 0x50cca0
    ui.host->SetPointer(0);
    // host: ShowPointer - mouseManager::showPointer GOG 0x50d5b0
    ui.host->ShowPointer(true);
    priority = newPriority;
    id = 32;
    status = 1;
    return 0;
}

// --- the canvases (not the original's; docs/hires-layout.md) ---

WindowManager::Rect WindowManager::CanvasRect(Canvas canvas) const {
    // A surface smaller than the original's screen (the tests' ones) is its own canvas.
    const int fw = full_->Width(), fh = full_->Height();
    if (canvas == Canvas::kWhole || fw < kScreenWidth || fh < kScreenHeight) return {0, 0, fw, fh};
    const int cx = (fw - kScreenWidth) / 2, cy = (fh - kScreenHeight) / 2;
    if (canvas == Canvas::kCentred) return {cx, cy, kScreenWidth, kScreenHeight};
    const int y = cy - (fh >= ScreenLayout::kTallBarMinH ? ScreenLayout::kBattleRaise : 0);
    return {cx, y, kScreenWidth, std::min(battleH_, fh - y)};
}

void WindowManager::SelectCanvas(Canvas canvas) {
    if (!full_ || canvas == canvas_) return;
    canvas_ = canvas;
    const Rect at = CanvasRect(canvas);
    canvasX_ = at.x, canvasY_ = at.y;
    const bool small = full_->Width() < kScreenWidth || full_->Height() < kScreenHeight;
    canvasW_ = small && canvas != Canvas::kWhole ? kScreenWidth : at.w;
    canvasH_ = small && canvas != Canvas::kWhole ? kScreenHeight : at.h;
    screen->ReferencePart(*full_, at.x, at.y, at.w, at.h);
}

void WindowManager::SelectTopCanvas() {
    if (!full_) return;
    const Canvas canvas = TopCanvas();
    SelectCanvas(canvas);
    // Beside the battle and beside the town's windows HD gives the mouse its real place.
    const bool beyond = canvas == Canvas::kBattle || (tailWindow && tailWindow->mouseOutside);
    if (canvas == inputCanvas_ && beyond == inputBeyond_) return;
    const Rect from = CanvasRect(inputCanvas_), to = CanvasRect(canvas);
    inputCanvas_ = canvas;
    inputBeyond_ = beyond;
    if (full_->Width() <= kScreenWidth && full_->Height() <= kScreenHeight) return;
    const int mx = from.x - to.x, my = from.y - to.y;
    // The mouse positions already waiting move to the new canvas.
    if (InputManager* in = ui.input) {
        for (int i = in->head; i != in->tail; i = (i + 1) % InputManager::kQueue) {
            Message& m = in->buffer[i];
            const bool mouse = m.id == kMsgMouseMove || (m.id >= kMsgLeftDown && m.id <= kMsgRightUp);
            if (!mouse) continue;
            m.mouseX += mx;
            m.mouseY += my;
            m.codeX += mx;
            m.codeY += my;
        }
    }
    ui.host->CanvasChanged(canvasX_, canvasY_, canvasW_, canvasH_, beyond);
}

void WindowManager::MouseOnSurface(int& x, int& y) const {
    ui.host->MouseCoords(x, y);
    FromInputCanvas(x, y);
}

void WindowManager::FromInputCanvas(int& x, int& y) const {
    if (!full_) return;
    const Rect input = CanvasRect(inputCanvas_);
    x += input.x, y += input.y;
}

WindowManager::CanvasScope::CanvasScope(WindowManager* wm, Canvas canvas) : wm_(wm && wm->full_ ? wm : nullptr) {
    if (!wm_) return;
    saved_ = wm_->canvas_;
    ++wm_->canvasDepth_;
    wm_->SelectCanvas(canvas);
}

WindowManager::CanvasScope::~CanvasScope() {
    if (!wm_) return;
    // The outermost scope leaves the topmost window's canvas: windows may have opened or closed inside it.
    if (--wm_->canvasDepth_ == 0)
        wm_->SelectCanvas(wm_->TopCanvas());
    else
        wm_->SelectCanvas(saved_);
}

WindowManager::CentredScope::CentredScope(WindowManager& wm) : wm_(wm) {
    ++wm_.centred_;
    wm_.SelectTopCanvas();
}

WindowManager::CentredScope::~CentredScope() {
    --wm_.centred_;
    wm_.SelectTopCanvas();
}

WindowManager::BattleScope::BattleScope(WindowManager& wm) : wm_(wm), savedBelow_(wm.belowBattle_), saved_(wm.battle_) {
    wm_.battle_ = true;
    wm_.belowBattle_ = wm_.tailWindow;
    wm_.SelectTopCanvas();
}

WindowManager::BattleScope::~BattleScope() {
    wm_.battle_ = saved_;
    wm_.belowBattle_ = savedBelow_;
    wm_.SelectTopCanvas();
}

Canvas WindowManager::TopCanvas() const {
    if (battle_ && tailWindow == belowBattle_) return Canvas::kBattle;
    if (!tailWindow || (centred_ > 0 && !battle_)) return Canvas::kCentred;
    return tailWindow->OwnCanvas();
}

void WindowManager::SetBattleHeight(int h) {
    battleH_ = h;
    if (canvas_ != Canvas::kBattle) return;
    canvas_ = Canvas::kCentred;  // (so that the next line sets everything)
    SelectCanvas(Canvas::kBattle);
}

void WindowManager::UpdateFull(int x, int y, int w, int h) {
    const CanvasScope canvas(this, true);
    UpdateScreen(x, y, w, h);
}

void WindowManager::UpdateSurface() {
    if (ui.HdScreens())
        UpdateFull(0, 0, Whole().Width(), Whole().Height());
    else
        UpdateScreen();
}

void WindowManager::BlitWhole() {
    const Bitmap16& target = Whole();
    ui.host->Blit(0, 0, target.Width(), target.Height());
}

// Without HD's pictures (OpenLook draws those): the game's dialog background tiled and darkened, with an edge line
// around the canvas.
void WindowManager::PaintSurround(const Window* owner) {
    if (underSurround_ && surroundKept_) {  // the picture is there from a window closed before
        surroundKept_ = false;
        surroundOwner_ = owner;
    }
    if (!full_ || underSurround_) return;
    const int w = full_->Width(), h = full_->Height();
    const auto [cx, cy, cw, ch] = CanvasRect(owner->OwnCanvas());
    if (cx < 0 || cy < 0 || (cx == 0 && cy == 0) || !ui.res) return;
    res::Pcx8Resource* tile = ui.GetBitmap816("diboxbck.pcx");
    if (!tile) return;
    underSurround_ = std::make_unique<Bitmap16>(w, h);
    underSurround_->Grab(*full_, 0, 0);
    surroundOwner_ = owner;
    const res::Pcx8& p = tile->pcx;
    for (int y = 0; y < h; y += p.height)
        for (int x = 0; x < w; x += p.width) DrawPcx8(p, 0, 0, p.width, p.height, *full_, x, y, false);
    full_->Darken(0, 0, w, h);
    ui.Dispose(tile);
    constexpr uint16_t kEdgeLight = 0xa4a5, kEdgeDark = 0x20e0;  // the dialog frame's gold and its shadow
    if (cx > 1 && cy > 1) {
        full_->FrameRect(cx - 1, cy - 1, cw + 2, ch + 2, kEdgeDark);
        full_->FrameRect(cx - 2, cy - 2, cw + 4, ch + 4, kEdgeLight);
    }
    surroundRect_ = {cx, cy, cw, ch};
    underSurround_->Draw(cx, cy, cw, ch, *full_, cx, cy, false);  // the canvas keeps its picture
    UpdateFull(0, 0, w, h);
}

void WindowManager::RestoreSurround(const Window* owner) {
    if (!underSurround_ || surroundKept_ || owner != surroundOwner_) return;
    bool fullBelow = false;
    for (const Window* win = headWindow; win; win = win->nextWindow) fullBelow = fullBelow || win->fullScreen;
    if (!fullBelow) {  // nothing to show under it (one menu window follows another): it stays for the next window
        surroundKept_ = true;
        surroundOwner_ = nullptr;
        return;
    }
    const int w = full_->Width(), h = full_->Height();
    const auto [cx, cy, cw, ch] = surroundRect_;
    const int right = cx + cw, bottom = cy + ch;
    const Bitmap16& under = *underSurround_;
    under.Draw(0, 0, w, cy, *full_, 0, 0, false);
    under.Draw(0, bottom, w, h - bottom, *full_, 0, bottom, false);
    under.Draw(0, cy, cx, ch, *full_, 0, cy, false);
    under.Draw(right, cy, w - right, ch, *full_, right, cy, false);
    underSurround_.reset();
    surroundOwner_ = nullptr;
    UpdateFull(0, 0, w, h);
}

// HD_SOD 0x0101f4a0 (heroWindow::open) and 0x0101fa50 (drawWindow): the picture around the window goes on the surface
// before the window's own. The surface under it is kept while another screen lies there: the adventure map, the town.
void WindowManager::ShowLookFirst(Window& w) {
    if (ui.hd) OpenLook(w);
}

void WindowManager::OpenLook(Window& w) {
    if (!full_ || w.lookOpen_) return;
    w.lookOpen_ = true;
    const bool coversCanvas = !w.fullScreen && w.x <= 0 && w.y <= 0 && w.width >= kScreenWidth && w.height >= kScreenHeight;
    uint32_t look = w.hdLook;
    if (HdPictures::TooSmallBothWays(Layout())) {
        // HD leaves the opening to the original, which knows the shadow only. The town, the battle and the overview
        // have the type of a menu there.
        look = look & kHdTightFrame || !(look & kHdShadow) ? 0 : look & (kHdShadow | kHdNoSave);
    } else {
        // HD tests the size with && here: a screen with room one way only gets the popups' border and shadow too.
        if (!HdPictures::RoomForBorders(Layout()))
            look = look & (kHdTightFrame | kHdFrame) ? kHdFrame | (look & kHdNoSave) : look & kHdPopup;
        // HD leaves what the menu before it drew; ours may have shown something else there.
        if (!look && !headWindow && coversCanvas) look = kHdFrame;
    }
    if (!look) return;
    const int fw = full_->Width(), fh = full_->Height();
    if (headWindow && !(look & kHdNoSave)) {
        w.underLook_ = std::make_unique<Bitmap16>(fw, fh);
        w.underLook_->Grab(*full_, 0, 0);
    }
    if (look & kHdFrame) DrawPcx8(ui.hd->Frame(), 0, 0, fw, fh, *full_, 0, 0, true);
    if (look & kHdDim) full_->Darken(0, 0, fw, fh);
    const Rect canvas = CanvasRect(w.OwnCanvas());
    int x = canvas.x + w.x, y = canvas.y + w.y;
    int width = w.width, height = w.height;
    if (look & kHdBorder) {
        ui.hd->DrawBorder(*full_, x, y, width, height);
        x -= HdPictures::kBorder, y -= HdPictures::kBorder;
        width += HdPictures::kBorder + HdPictures::kBorder, height += HdPictures::kBorder + HdPictures::kBorder;
    }
    if (look & kHdShadow) {  // HD_SOD 0x01005880
        HdShadow(x, y, width, height, w.shadowLeft, w.shadowRight);
    }
    lookDrawn_ = true;
}

bool WindowManager::LookOverAnother() const {
    for (const Window* w = headWindow ? headWindow->nextWindow : nullptr; w; w = w->nextWindow)
        if (w->lookOpen_ && w->hdLook) return true;
    return false;
}

void WindowManager::LookAgain(Window& w) {
    if (!w.lookOpen_) return;
    const bool owed = lookDrawn_;
    w.lookOpen_ = false;
    w.underLook_.reset();
    OpenLook(w);
    lookDrawn_ = owed;  // shown by who draws
}

void WindowManager::HdShadow(int x, int y, int width, int height, int left, int right) {
    if (!full_) return;
    for (const auto& [sx, sy, sw, sh] : HdShadowParts(x, y, width, height, left, right)) full_->Darken(sx, sy, sw, sh);
}

std::array<std::array<int, 4>, 4> WindowManager::HdShadowParts(int x, int y, int width, int height, int left, int right) {
    // twice, the second time a pixel wider, so that the edge is lighter
    constexpr int kOuter = 8, kInner = kOuter - 1, kInnerAt = kOuter + 1, kShorter = 2;
    const int side = x + width + right, below = x - left, wider = width + left + right;
    return {{{side, y + kInnerAt, kInner, height - kInnerAt},
             {side, y + kOuter, kOuter, height - kOuter},
             {below + kInnerAt, y + height, wider - kShorter, kInner},
             {below + kOuter, y + height, wider, kOuter}}};
}

bool WindowManager::HdFrame(bool black) {
    if (!ui.hd || !full_) return false;
    const int fw = full_->Width(), fh = full_->Height();
    if (black) full_->FillRect(0, 0, fw, fh, 0);
    DrawPcx8(ui.hd->Frame(), 0, 0, fw, fh, *full_, 0, 0, true);
    UpdateFull(0, 0, fw, fh);
    return true;
}

void WindowManager::ClearAtStart() {
    if (HdFrame(true)) return;
    screen->FillRect(0, 0, kScreenWidth, kScreenHeight, 0);
    UpdateScreen(0, 0, kScreenWidth, kScreenHeight);
}

// HD_SOD 0x0101fa50 (drawWindow): what a window HD draws around shows when it is drawn again: with its border and shadow,
// or the whole screen with the menus' frame or a darkened background.
bool WindowManager::UpdateLook(const Window& w) {
    constexpr uint32_t kDrawn = kHdBorder | kHdShadow | kHdFrame | kHdDim;
    constexpr int kShadowSize = 8;
    if (!full_ || !(w.hdLook & kDrawn) || !HdPictures::RoomForBorders(Layout())) return false;
    if (w.hdLook & (kHdFrame | kHdDim)) {
        UpdateFull(0, 0, full_->Width(), full_->Height());
        return true;
    }
    const Rect canvas = CanvasRect(w.OwnCanvas());
    const int border = w.hdLook & kHdBorder ? HdPictures::kBorder : 0;
    const int grown = 2 * border + (w.hdLook & kHdShadow ? kShadowSize : 0);
    UpdateFull(canvas.x + w.x - border, canvas.y + w.y - border, w.width + grown, w.height + grown);
    return true;
}

// The open window's look on the screen, with the window (`all`) or, for a window that shows itself later, without the
// canvas.
void WindowManager::ShowLook(const Window& w, bool all) {
    if (!lookDrawn_) return;
    lookDrawn_ = false;
    const int fw = full_->Width(), fh = full_->Height();
    if (all) {
        UpdateFull(0, 0, fw, fh);
        return;
    }
    const auto [cx, cy, cw, ch] = CanvasRect(w.OwnCanvas() == Canvas::kBattle ? Canvas::kBattle : Canvas::kCentred);
    const int right = cx + cw, bottom = cy + ch;
    UpdateFull(0, 0, fw, cy);
    UpdateFull(0, bottom, fw, fh - bottom);
    UpdateFull(0, cy, cx, ch);
    UpdateFull(right, cy, fw - right, ch);
}

void WindowManager::CloseLook(Window& w) {
    w.lookOpen_ = false;
    if (!w.underLook_) return;
    if (headWindow && (w.hdLook & (kHdBorder | kHdTightFrame)) == kHdBorder && !HdPictures::RoomForBorders(Layout())) {
        // HD opened it with a border (OpenLook), but leaves the closing to the original: what was saved from the
        // border's corner goes back at the window's own, 4 pixels off, and the border's left and top edges stay.
        const Rect canvas = CanvasRect(w.OwnCanvas());
        constexpr int kGrown = 2 * HdPictures::kBorder + 8;
        const int x = canvas.x + w.x, y = canvas.y + w.y;
        const int fromX = std::max(x - HdPictures::kBorder, 0), fromY = std::max(y - HdPictures::kBorder, 0);
        w.underLook_->Draw(fromX, fromY, w.width + kGrown, w.height + kGrown, *full_, x, y, false);
        UpdateFull(x, y, w.width + kGrown, w.height + kGrown);
    } else if (headWindow) {  // (nothing below: the next screen draws over it)
        w.underLook_->Draw(0, 0, full_->Width(), full_->Height(), *full_, 0, 0, false);
        if (!(w.hdLook & kHdQuietClose) || !HdPictures::RoomForBorders(Layout())) UpdateFull(0, 0, full_->Width(), full_->Height());
    }
    w.underLook_.reset();
}

// heroWindowManager::close GOG 0x6022d0
void WindowManager::Close() {
    if (status != 1) return;
    Window* w = tailWindow;
    while (w) {
        Window* p = w->prevWindow;
        RemoveWindow(w);
        w = p;
    }
    screen.reset();
    full_.reset();
    underSurround_.reset();
    surroundOwner_ = nullptr;
    surroundKept_ = lookDrawn_ = false;
    fizzleSource.reset();
    status = 0;
}

void WindowManager::Resize(Bitmap16& surface, int wasW, int wasH) {
    const int w = surface.Width(), h = surface.Height();
    full_->ReferencePart(surface, 0, 0, w, h);
    const Canvas canvas = canvas_;
    canvas_ = canvas == Canvas::kWhole ? Canvas::kCentred : Canvas::kWhole;  // (so that the next line sets everything)
    SelectCanvas(canvas);
    for (Window* win = headWindow; win; win = win->nextWindow)
        if (win->fullScreen) {
            win->x += ((w - win->width) >> 1) - ((wasW - win->width) >> 1);
            win->y += ((h - win->height) >> 1) - ((wasH - win->height) >> 1);
        }
    underSurround_.reset(), surroundOwner_ = nullptr, surroundKept_ = false;
    fizzleSource.reset();
    const Rect at = CanvasRect(inputCanvas_);
    ui.host->CanvasChanged(at.x, at.y, at.w, at.h, inputBeyond_);
}

std::vector<WindowManager::Picture> WindowManager::Pictures() const {
    std::vector<Picture> all;
    Bitmap16 whole(full_->Width(), full_->Height());
    whole.Grab(*full_, 0, 0);
    for (const Window* w = tailWindow; w && w != headWindow; w = w->prevWindow) {
        const Rect at = CanvasRect(w->OwnCanvas());
        Picture picture;
        const auto take = [&](int x, int y, int width, int height) {
            picture.push_back(std::make_unique<Bitmap16>(width, height));
            picture.back()->Grab(whole, at.x + w->x + x, at.y + w->y + y);
        };
        take(0, 0, w->width, w->height);
        for (const auto& [x, y, width, height] : w->PartsBeside()) take(x, y, width, height);
        all.insert(all.begin(), std::move(picture));
        if (w->background) w->background->Draw(0, 0, w->background->Width(), w->background->Height(), whole, at.x + w->x, at.y + w->y, false);
        if (w->underLook_) w->underLook_->Draw(0, 0, w->underLook_->Width(), w->underLook_->Height(), whole, 0, 0, false);
    }
    return all;
}

void WindowManager::PutPicture(const Window& w, const Picture& picture) {
    const Rect at = CanvasRect(w.OwnCanvas());
    const auto put = [&](const Bitmap16& b, int x, int y) { b.Draw(0, 0, b.Width(), b.Height(), *full_, at.x + w.x + x, at.y + w.y + y, false); };
    put(*picture.front(), 0, 0);
    const auto parts = w.PartsBeside();
    for (size_t i = 0; i < parts.size() && parts.size() + 1 == picture.size(); ++i) put(*picture[i + 1], parts[i].x, parts[i].y);
}

void WindowManager::OpenAgain(Window& w) {
    if (ui.hd)
        LookAgain(w);
    else if (!w.fullScreen && w.x <= 0 && w.width >= kScreenWidth)
        PaintSurround(&w);
    const CanvasScope canvas(this, w.OwnCanvas());
    if (w.type & kWinSaveBackground) w.SaveBackground();
    if (w.type & kWinShadowed) w.DarkenShadow();
}

void WindowManager::Replaced(const Window* was, Window* now, Window* active, Window* last) {
    if (now != headWindow) {  // a whole screen has the lowest priority too, and is not to come under it
        now->prevWindow->nextWindow = now->nextWindow;
        (now->nextWindow ? now->nextWindow->prevWindow : tailWindow) = now->prevWindow;
        now->prevWindow = nullptr, now->nextWindow = headWindow;
        headWindow = now;
    }
    if (now->nextWindow) now->nextWindow->prevWindow = now;  // AddWindow leaves the old head's as it was
    if (belowBattle_ == was) belowBattle_ = now;
    activeWindow = active == was ? now : active;
    lastActive = last == was ? now : last;
    SelectTopCanvas();
}

// heroWindowManager::main GOG 0x602320
int WindowManager::Main(Message& msg) {
    int result = 0;
    for (Window* w = tailWindow; w; w = w->prevWindow) {
        if (w->sleepCount > 0) continue;
        result = w->BroadcastMessage(msg);
        if (result > 0 && result <= kForward) break;
    }
    return result;
}

int WindowManager::ConvertToHover(Message& msg) {
    const int result = Main(msg);
    if (ui.hd && (result <= 0 || result > kForward)) msg.codeX += canvasX_, msg.codeY += canvasY_;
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
    if (ui.mapOff.owed && beforeAddWindow) beforeAddWindow();
    if (placeNext) {
        nw->x = placeNext->first, nw->y = placeNext->second;
        nw->fullScreen = true;
        placeNext.reset();
    }
    Window* at = tailWindow;
    if (nw->type & kWinFixedLayer) {
        newPriority = 0;
    } else {
        if (newPriority == -1) newPriority = tailWindow ? tailWindow->priority + 1 : 0;
        if (newPriority != 0 && !headWindow) return;
    }
    // A window as wide as its 800x600 canvas (a whole screen, the combat bar) on a larger surface: the picture around
    // the canvas first.
    if (ui.hd)
        OpenLook(*nw);
    else if (!nw->fullScreen && nw->x <= 0 && nw->width >= kScreenWidth)
        PaintSurround(nw);
    if (nw->fullScreen && surroundKept_) {
        underSurround_.reset();
        surroundKept_ = false;
    }
    if (ui.hd && (nw->hdLook & kHdQuietOpen)) {
        if (nw->Open(newPriority, false)) return;
        lookDrawn_ = false;
    } else {
        // (the look is shown with the window, in one piece)
        if (nw->Open(newPriority, update && !lookDrawn_)) return;
        if (ui.hd) ShowLook(*nw, update);
    }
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
    SelectTopCanvas();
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
    if (ui.hd)
        CloseLook(*kw);
    else
        RestoreSurround(kw);
    SelectTopCanvas();
}

void WindowManager::SleepAllWindows(bool sleep) {
    if (sleep) {
        for (Window* w = tailWindow; w; w = w->prevWindow) w->SleepAllWidgets(true);
    } else {
        for (Window* w = headWindow; w; w = w->nextWindow) w->SleepAllWidgets(false);
    }
}

bool WindowManager::TakeWheelMessage(Message& msg) {
    const int notches = ui.host->TakeWheel();
    if (!notches || !mod::Current().hd.loaded) return false;
    msg.id = kMsgHdWheel;
    msg.codeX = notches;
    int mx = 0, my = 0;
    ui.host->MouseCoords(mx, my);
    msg.mouseX = mx, msg.mouseY = my;
    return true;
}

// HD's window procedure (HD_SOD 0x0101b090) queues the wheel whatever loop runs: the widgets and then the window's
// handler (the hero screen, the tavern, the artifact merchants) get it as any other message.
void WindowManager::PostWheel(const Window& dialog) {
    if (!dialog.OwnWheel()) PostWheel();
}

void WindowManager::PostWheel() {
    Message msg;
    if (TakeWheelMessage(msg)) ui.input->Post(msg);
}

int WindowManager::DoDialog(Window* dialog, DialogHandler handler, int fadeIn) {
    if (ui.dialogNestCount++ == 0) ui.host->SetNoDialogMenus(0);
    ui.inDialog = 1;
    SleepAllWindows(true);
    lastHover = -1;
    if (dialog) AddWindow(dialog, -1, true);
    // fadeScreen GOG 0x602c50 is inlined in GOG's doDialog:
    // host: ShowPointer - mouseManager::showPointer GOG 0x50d5b0 (FadeScreen's end of a fade-in)
    if (fadeIn) FadeScreen(0, 4, false);
    ui.input->Flush();
    Message msg;
    dialogReturn = -1;
    bool endFlag = false;
    while (!endFlag) {
        ui.host->PollSound();
        ui.IdlePoll();
        if (dialog) PostWheel(*dialog);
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
    // fadeScreen GOG 0x602c50 is inlined in GOG's doDialogDraw:
    // host: ShowPointer - mouseManager::showPointer GOG 0x50d5b0 (FadeScreen's end of a fade-in)
    if (fadeIn) FadeScreen(0, 4, false);
    ui.input->Flush();
    dialogReturn = -1;
    while (!endFlag) {
        ui.host->PollSound();
        ui.IdlePoll();
        if (dialog) PostWheel(*dialog);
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
// TQuickTownWindow::quickWindowWait GOG 0x530d30 is the same code (the linker folded the two): every quick view's wait.
// not ported (the host's): CDPlayHeroes::getNetMsgHandler GOG 0x5537a0
void WindowManager::DoQuickView(Window* w) {
    // host: HidePointer - mouseManager::hidePointer GOG 0x50d540
    ui.host->HidePointer();
    ui.host->QuickViewPointer(true);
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
    // host: ShowPointer - mouseManager::showPointer GOG 0x50d5b0
    ui.host->QuickViewPointer(false);
    ui.host->ShowPointer(false);
}

void WindowManager::UpdateScreen(int x, int y, int w, int h) {
    if (waitingForFadeIn) return;
    ui.host->PollSound();
    // Only the origin is clamped at 0, the size is not shortened (the original's quirk).
    // The edges are the surface's (HD_SOD's patches 0x6031bc..0x6031da), the callers' places the canvas's.
    x += canvasX_, y += canvasY_;
    if (x < 0) x = 0;
    if (y < 0) y = 0;
    const int right = full_ ? std::max(full_->Width(), canvasW_) : canvasW_;
    const int bottom = full_ ? std::max(full_->Height(), canvasH_) : canvasH_;
    if (x + w > right) w = right - x;
    if (y + h > bottom) h = bottom - y;
    BlitToScreen(x - canvasX_, y - canvasY_, w, h);
    ui.host->PollSound();
}

void WindowManager::BlitToScreen(int x, int y, int w, int h) {
    if (w > 0 && h > 0) ui.host->Blit(canvasX_ + x, canvasY_ + y, canvasX_ + x + w, canvasY_ + y + h);
}

void WindowManager::FadeScreen(int inOut, int speed, bool expectFadeIn, bool always) {
    const bool pending = inOut == 0 && waitingForFadeIn;  // (an `always` fade out waits for this one)
    if ((!ui.darkTransitions || !ScreenLayout::Fades(Layout().w, Layout().h)) && !always && !pending) return;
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

// One step of a fade: target = source with every channel shifted right.
void FadeStep16(Bitmap16& target, const Bitmap16& source, int shift) {
    const uint32_t red2 = Pair(Bitmap16::masks.r), green2 = Pair(Bitmap16::masks.g), blue2 = Pair(Bitmap16::masks.b);
    for (int row = 0; row < target.Height(); ++row) {
        uint8_t* const dst = target.Bytes(0, row);
        const uint8_t* const src = source.Bytes(0, row);
        for (int col = 0; col < target.Width() / 2; ++col) {
            uint32_t pair;
            std::memcpy(&pair, src + col * 4, 4);
            const uint32_t r = (pair & red2) >> shift, g = (pair & green2) >> shift, b = (pair & blue2) >> shift;
            const uint32_t out = (r & red2) | (g & green2) | (b & blue2);
            std::memcpy(dst + col * 4, &out, 4);
        }
    }
}

// HD.True32's step: every channel times level / 4.
constexpr int kDeepFadeLevels = 4;
void FadeStep32(Bitmap16& target, const Bitmap16& source, int level) {
    for (int row = 0; row < target.Height(); ++row) {
        uint8_t* const dst = target.Bytes(0, row);
        const uint8_t* const src = source.Bytes(0, row);
        for (int i = 0; i < target.Width() * target.PixelBytes(); ++i) dst[i] = uint8_t(src[i] * level / kDeepFadeLevels);
    }
}

// One pixel of a dissolve's frame 0..8 between two pictures.
constexpr int kDissolveSteps = 8;
uint16_t Dissolve(uint16_t from, uint16_t to, int frame) {
    const ChannelMasks m = Bitmap16::masks;
    const int alpha = (frame << 16) / kDissolveSteps;
    // 32-bit products that wrap for a large red difference, as the original's.
    auto mix = [&](uint32_t mask) {
        const int a = int(from & mask), b = int(to & mask);
        return uint32_t((int32_t(uint32_t(b - a) * uint32_t(alpha)) >> 16) + a) & mask;
    };
    return uint16_t(mix(m.r) | mix(m.g) | mix(m.b));
}
uint32_t Dissolve(uint32_t from, uint32_t to, int frame) {  // HD.True32's
    uint32_t out = res::kOpaque;
    for (int shift : {0, 8, 16}) {
        const int a = from >> shift & 0xff, b = to >> shift & 0xff;
        out |= uint32_t((a * (kDissolveSteps - frame) + b * frame) / kDissolveSteps) << shift;
    }
    return out;
}
}  // namespace

// HD.True32's fades (HD_TC2.dll 0x02005140 out, 0x02005370 in): the picture at 4/4 .. 0/4 or back, one millisecond a
// frame (the deadline is the clock + 1), a frame never leaves the loop for having taken too long.
void WindowManager::FadeDeep(const Bitmap16& source, bool out) {
    Bitmap16& target = Whole();
    for (int step = 0; step <= kDeepFadeLevels; ++step) {
        const uint32_t next = ui.Time() + 1;
        FadeStep32(target, source, out ? kDeepFadeLevels - step : step);
        ui.host->PollSound();
        BlitWhole();
        ui.DelayTil(next);
    }
}

void WindowManager::FadeToBlack(int /*speed*/, bool expectFadeIn) {
    Bitmap16& target = Whole();  // the whole surface, whatever the canvas is
    // host: Time - GameTime::get GOG 0x4f82e0 (the frame deadlines read the clock through ui.Time)
    const int period = 50;
    const int steps = 3;
    Bitmap16 source(target.Width(), target.Height());
    source.Grab(target, 0, 0);
    if (target.Deep()) FadeDeep(source, true);
    for (int step = 0; step < steps && !target.Deep(); ++step) {
        const uint32_t next = ui.Time() + period;
        const uint32_t start = ui.Time();
        FadeStep16(target, source, step);
        BlitWhole();
        if (ui.Time() - start > static_cast<uint32_t>(period)) break;
        ui.DelayTil(next);
    }
    target.FillRect(0, 0, target.Width(), target.Height(), 0);
    BlitWhole();
    if (expectFadeIn) source.Draw(0, 0, target.Width(), target.Height(), target, 0, 0, false);
}

void WindowManager::FadeFromBlack(int /*speed*/) {
    Bitmap16& target = Whole();
    // host: Time - GameTime::get GOG 0x4f82e0 (the frame deadlines read the clock through ui.Time)
    const int period = 50;
    const int steps = 2;
    Bitmap16 from(target.Width(), target.Height());
    from.Grab(target, 0, 0);
    if (target.Deep()) {  // its last frame is the whole picture: no update after it
        FadeDeep(from, false);
        from.Draw(0, 0, target.Width(), target.Height(), target, 0, 0, false);
        return;
    }
    for (int step = 0; step < steps; ++step) {
        const uint32_t deadline = ui.Time() + period;
        const uint32_t started = ui.Time();
        FadeStep16(target, from, steps - step);
        BlitWhole();
        if (ui.Time() - started > static_cast<uint32_t>(period)) break;
        ui.DelayTil(deadline);
    }
    from.Draw(0, 0, target.Width(), target.Height(), target, 0, 0, false);
    BlitWhole();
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
    if (sx + w > canvasW_) w = canvasW_ - sx;
    if (sy + h > canvasH_) h = canvasH_ - sy;
    if (w > 0 && h > 0) {
        fizzleSource = std::make_unique<Bitmap16>(w, h);
        fizzleSource->Grab(*screen, sx, sy);
    }
}

void WindowManager::FizzleForwardX(int sx, int sy, int w, int h, int fadeTime) {
    // host: Time - GameTime::get GOG 0x4f82e0 (the frame deadlines read the clock through ui.Time)
    if (!ui.completeDrawEnabled) return;
    if (sx < 0) {
        w += sx;
        sx = 0;
    }
    if (sy < 0) {
        h += sy;
        sy = 0;
    }
    if (sx + w > canvasW_) w = canvasW_ - sx;
    if (sy + h > canvasH_) h = canvasH_ - sy;
    if (w <= 0 || h <= 0) return;
    const int savedCycling = colorCyclingOn;
    colorCyclingOn = 0;
    if (fadeTime == -1) fadeTime = 33;
    Bitmap16 destination(w, h);
    destination.Grab(*screen, sx, sy);
    // HD's dissolve in 32 bits starts at 1/8: its first frame is not the old picture once more.
    for (int frame = screen->Deep() ? 1 : 0; frame < kDissolveSteps; ++frame) {
        const uint32_t deadline = ui.Time() + fadeTime;
        screen->WithPixels([&](auto type) {
            using P = decltype(type);
            for (int row = 0; row < h; ++row) {
                P* d = screen->Row<P>(sx, sy + row);
                const P* t = destination.Row<P>(0, row);
                const P* s = fizzleSource->Row<P>(0, row);
                for (int col = 0; col < w; ++col) d[col] = Dissolve(s[col], t[col], frame);
            }
        });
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
