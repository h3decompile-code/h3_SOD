#include "h3/ui/executive.h"

namespace h3::ui {

Executive::Executive() : head(nullptr), tail(nullptr), current(nullptr), dialogReturn(0) {}

int Executive::AddManager(BaseManager* newManager, int newPriority) {
    if (!newManager) return 3;
    if (newPriority == -1) newPriority = tail ? tail->priority + 1 : 0;
    if (!newManager->status && newManager->Open(newPriority)) return 3;
    BaseManager* at = tail;
    while (at && at->priority > newPriority) at = at->prev;
    if (!at) {
        newManager->next = head;
        newManager->prev = nullptr;
        if (head) head->prev = newManager;
        head = newManager;
        if (!tail) tail = newManager;
    } else if (!at->next) {
        newManager->prev = tail;
        newManager->next = nullptr;
        tail->next = newManager;
        tail = newManager;
    } else {
        newManager->prev = at;
        newManager->next = at->next;
        at->next->prev = newManager;
        at->next = newManager;
    }
    return 0;
}

void Executive::RemoveManager(BaseManager* killManager) {
    if (!killManager) return;
    killManager->Close();
    BaseManager* before = killManager->prev;
    if (!before) {
        if (head == tail) {
            tail = nullptr;
            head = nullptr;
        } else {
            head = killManager->next;
            head->prev = nullptr;
        }
        killManager->prev = nullptr;
        killManager->next = nullptr;
        return;
    }
    before->next = killManager->next;
    if (!before->next)
        tail = before;
    else
        before->next->prev = before;
    killManager->prev = nullptr;
    killManager->next = nullptr;
}

int Executive::InitSystem(ExecutiveHost& host) {
    // not ported: shutDown GOG 0x4f3690 - the host's (it exits the game); inputManager::open is the host's too.
    if (host.InputOpen(-1)) host.ShutDown(kTextInputInitError);
    if (AddManager(mouse, -1)) host.ShutDown(kTextMouseInitError);
    if (AddManager(window, -1)) host.ShutDown(kTextWindowsInitError);
    return 0;
}

void Executive::ShutDownSystem(ExecutiveHost& host) {
    // not ported: earlyShutDownSystem GOG 0x5bc690 and the sound and input managers' close - the host's (platform).
    host.SoundClose();
    host.EarlyShutDownSystem();
    BaseManager* m = head;
    while (m) {
        BaseManager* following = m->next;
        if (m != window && m != mouse) RemoveManager(m);
        m = following;
    }
    // (The original reads the status through a null window or mouse manager: never null in the game.)
    if (window && window->status == BaseManager::kStatusActive) RemoveManager(window);
    if (mouse && mouse->status == BaseManager::kStatusActive) RemoveManager(mouse);
    host.InputClose();
}

void Executive::CallManager(ExecutiveHost& host, BaseManager* newManager) {
    // The host's: executive::mainLoop GOG 0x4b0e40 (MainLoop) and shutDown GOG 0x4f3690 (it exits). ui only (the
    // host's AdvSuspended / AdvRestored): heroWindow::sleepAllWidgets GOG 0x5ff5b0, advManager::overrideBottomView GOG
    // 0x415d60.
    // ui only, the host's AdvSuspended / AdvRestored: heroWindowManager::fadeScreen GOG 0x602c50
    // host: AdvRestored - advManager::redrawAdvScreen GOG 0x417420 (Game::AdvRestored's Redraw)
    // host: AdvRestored - advManager::forceNewHover GOG 0x419570 (the local human's turn: the hover again)
    // ui only, the host's AdvRestored: kbChangeMenu GOG 0x4f8180 (the adventure Game's host calls App::KbChangeMenu)

    // host: AdvRestored - advManager::overrideBottomView GOG 0x415d60 (the default bottom view, time -1)
    BaseManager* saved = current;
    if (saved == adv) {
        adv->status = BaseManager::kStatusSuspended;
        host.AdvSuspended();
    } else {
        RemoveManager(current);
    }
    if (AddManager(newManager, -1)) host.ShutDown(kTextAddManagerError);
    host.MainLoop();
    RemoveManager(newManager);
    if (saved == adv) {
        adv->status = BaseManager::kStatusActive;
        host.AdvRestored();
    } else {
        if (AddManager(saved, -1)) host.ShutDown(kTextAddManagerError);
    }
    current = saved;
}

}  // namespace h3::ui
