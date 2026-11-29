#pragma once
// The executive's manager list (homm3-decomp exec.cpp; GOG addresses): the managers the game loop dispatches to, kept
// sorted by priority. The managers are baseManager's (BaseManager); the outside world the executive calls (the input
// manager, shutDown, the sound manager, the main loop and the adventure manager's screen) is ExecutiveHost's.
// Diff_Executive runs both sides over fake managers.
//  - executive::executive GOG 0x4b0900, initSystem 0x4b0910, shutDownSystem 0x4b0990, addManager 0x4b0b20,
//    removeManager 0x4b0bf0, callManager 0x4b0c70 (its exception paths, which undo the switch and rethrow, are not
//    reproduced: nothing in the port throws through it).
// doDialog 0x4b0a10 and mainLoop 0x4b0e40 are the screens' (h3/ui/screens/screen.h ExecutiveDialog).
#include <cstdint>

namespace h3::ui {

// baseManager (0x38 bytes): +0x04 m_nextManager, +0x08 m_prevManager, +0x0c m_id, +0x10 m_priority, +0x14 the name,
// +0x34 m_status; virtual open(priority) (nonzero: failed), close.
class BaseManager {
public:
    enum { kStatusActive = 1, kStatusSuspended = 2 };
    virtual ~BaseManager() = default;
    virtual int Open(int newPriority) = 0;
    virtual void Close() = 0;
    BaseManager* next = nullptr;
    BaseManager* prev = nullptr;
    int32_t id = 0;
    int32_t priority = 0;
    int32_t status = 0;
};

class ExecutiveHost {
public:
    virtual ~ExecutiveHost() = default;
    virtual int InputOpen(int arg) = 0;           // g_inputManager->open(-1): nonzero failed
    virtual void InputClose() = 0;                // g_inputManager->close()
    virtual void ShutDown(int generalTextLine) = 0;  // shutDown with the line of genrltxt.txt (it exits)
    virtual void SoundClose() = 0;                // g_soundManager->close() (shutDownSystem; g_shutDownDone := 1 first)
    virtual void EarlyShutDownSystem() = 0;       // earlyShutDownSystem
    virtual void MainLoop() = 0;                  // executive::mainLoop over the list
    // callManager's adventure manager arms: m_advWindow->sleepAllWidgets(sleep) (and m_heroLogoShowing := 0 when
    // suspended); on the return redrawAdvScreen(1, 0), kbChangeMenu(g_dfltMenu), forceNewHover,
    // overrideBottomView(BOTTOM_VIEW_DEFAULT, -1) and, when the window manager waits for it, fadeScreen(0, 4, 0).
    virtual void AdvSuspended() = 0;
    virtual void AdvRestored() = 0;
};

// genrltxt.txt lines of shutDown's messages.
constexpr int kTextAddManagerError = 1, kTextInputInitError = 131, kTextMouseInitError = 133,
              kTextWindowsInitError = 134;

struct Executive {
    // executive::executive GOG 0x4b0900: no managers, no current one, dialog return 0.
    Executive();
    BaseManager* head = nullptr;     // +0x00 m_headManager
    BaseManager* tail = nullptr;     // +0x04 m_tailManager
    BaseManager* current = nullptr;  // +0x08 m_currentManager
    int32_t dialogReturn = 0;        // +0x0c
    // The globals the executive compares with: g_mouseManager 0x699260, g_windowManager 0x699280, g_advManager
    // 0x699268.
    BaseManager* mouse = nullptr;
    BaseManager* window = nullptr;
    BaseManager* adv = nullptr;

    // executive::addManager GOG 0x4b0b20 (newManager, newPriority): 3 for no manager or a failed open (a manager with
    // a status is not opened again); priority -1: after the tail (the tail's + 1, 0 for an empty list). Inserted
    // after the last manager whose priority is not above it (first when every one is). 0.
    int AddManager(BaseManager* newManager, int newPriority);
    // executive::removeManager GOG 0x4b0bf0 (killManager): closed and unlinked (nothing for none). A manager without a
    // previous one is taken as the head: when the head is the tail the list empties, else the next one becomes the head.
    void RemoveManager(BaseManager* killManager);
    // executive::initSystem GOG 0x4b0910: the input manager opened, the mouse and window managers added (each failure
    // shutDown with its message). 0.
    int InitSystem(ExecutiveHost& host);
    // executive::shutDownSystem GOG 0x4b0990: the sound manager closed, earlyShutDownSystem, every manager but the
    // window and mouse managers removed (in list order), then the window manager and the mouse manager when active,
    // the input manager closed.
    void ShutDownSystem(ExecutiveHost& host);
    // executive::callManager GOG 0x4b0c70 (newManager): the current manager suspended (the adventure manager: status 2,
    // its widgets asleep) or removed; the new one added (shutDown when it fails) and run by the main loop, then
    // removed; the adventure manager restored (status 1, widgets awake, the screen) or the previous one added again.
    // The current manager is the saved one again.
    void CallManager(ExecutiveHost& host, BaseManager* newManager);
};

}  // namespace h3::ui
