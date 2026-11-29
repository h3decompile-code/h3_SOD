#pragma once
// The pointer's thread while the main thread is busy (homm3-decomp singleselectionwindow.cpp; GOG addresses):
//   processMouse 0x577740 (the thread), startMouseThread 0x577790, stopMouseThread 0x577810; the globals
//   g_mouseThread 0x69fdcc and g_endMouseThreadEvent 0x69fdd0 (MouseThreadState).
// Callers: the scenario selection window (its constructor expands startMouseThread; setupScenarioOptions calls both;
// generateRandomMap expands stopMouseThread), townManager::open / main / doTownGate, CHourGlass, the network lobby.
// The thread calls mouseManager::checkUpdate every 41 ms: the software pointer redrawn at the mouse's place (its
// animation runs only for the spell set, never set while the thread runs). The Windows primitives are the host's.
#include <cstdint>

namespace h3::ui {

class MouseThreadHost {
public:
    virtual ~MouseThreadHost() = default;
    virtual void SetThreadPointer(int frame, int set) = 0;  // mouseManager::setPointer GOG 0x50cca0 (g_mouseManager)
    virtual bool CreateEndEvent() = 0;                       // CreateEvent(0, TRUE, FALSE, 0): false when it fails
    virtual void ServiceSounds() = 0;                        // g_soundManager->serviceSounds
    virtual bool BeginThread() = 0;  // _beginthreadex(0, 0, processMouse, 0, 0, &id): false when it fails
    virtual void SignalEnd() = 0;    // SetEvent(g_endMouseThreadEvent)
    virtual void WaitThread() = 0;   // WaitForSingleObject(g_mouseThread, INFINITE)
    virtual void CloseThread() = 0;  // CloseHandle(g_mouseThread)
    virtual void CloseEndEvent() = 0;  // CloseHandle(g_endMouseThreadEvent)
};

// g_mouseThread / g_endMouseThreadEvent as "the handle is set".
struct MouseThreadState {
    bool thread = false;
    bool endEvent = false;
};

// The pointer sets (mouseManager::ADVENTURE_SET).
constexpr int kMouseThreadPointerSet = 1;

void StartMouseThread(MouseThreadState& s, MouseThreadHost& host);
void StopMouseThread(MouseThreadState& s, MouseThreadHost& host);

// CHourGlass (remote.cpp; the busy pointer around a long operation: saveGame): with a thread the pointer's thread,
// else the hourglass frame of the adventure set and back to the arrow.
struct HourGlass {
    bool thread = false;  // +0 m_thread
};
void StartHourGlass(HourGlass& h, bool thread, MouseThreadState& s, MouseThreadHost& host);
void StopHourGlass(const HourGlass& h, MouseThreadState& s, MouseThreadHost& host);

// processMouse GOG 0x577740: until the end event is set (a wait of 41 ms that does not time out) or g_shutDownDone,
// mouseManager::checkUpdate GOG 0x50d680; then _endthreadex(0).
template <class WaitEnd, class ShutDown, class CheckUpdate>
unsigned ProcessMouse(WaitEnd waitEnd41, ShutDown shutDown, CheckUpdate checkUpdate) {
    while (!waitEnd41() && !shutDown()) checkUpdate();
    return 0;
}

}  // namespace h3::ui
