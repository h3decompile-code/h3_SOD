#include "h3/ui/mouse_thread.h"

namespace h3::ui {

// startMouseThread GOG 0x577790: once (no thread yet) the wait pointer, the end event, a sound service and the thread;
// a failed thread closes the event again (the pointer stays). processMouse is the thread's body.
void StartMouseThread(MouseThreadState& s, MouseThreadHost& host) {
    if (s.thread) return;
    host.SetThreadPointer(1, kMouseThreadPointerSet);  // mouseManager::setPointer 0x50cca0
    s.endEvent = host.CreateEndEvent();
    if (!s.endEvent) return;
    host.ServiceSounds();
    s.thread = host.BeginThread();
    if (!s.thread) {
        host.CloseEndEvent();
        s.endEvent = false;
    }
}

// stopMouseThread GOG 0x577810: with a thread running, the end event set, the thread waited for and closed, the event
// closed, the normal pointer back.
void StopMouseThread(MouseThreadState& s, MouseThreadHost& host) {
    if (!s.thread) return;
    host.SignalEnd();
    host.WaitThread();
    host.CloseThread();
    s.thread = false;
    host.CloseEndEvent();
    s.endEvent = false;
    host.SetThreadPointer(0, kMouseThreadPointerSet);  // mouseManager::setPointer 0x50cca0
}

// CHourGlass::CHourGlass GOG 0x557f80 (with CHourGlass::start inlined): the thread, or the pointer's frame 1 of the
// adventure set.
void StartHourGlass(HourGlass& h, bool thread, MouseThreadState& s, MouseThreadHost& host) {
    h.thread = thread;
    if (thread)
        StartMouseThread(s, host);
    else
        host.SetThreadPointer(1, kMouseThreadPointerSet);  // host: SetThreadPointer - mouseManager::setPointer GOG 0x50cca0
}

// CHourGlass::~CHourGlass GOG 0x557fc0 (CHourGlass::stop inlined): the thread stopped, or the pointer's frame 0.
void StopHourGlass(const HourGlass& h, MouseThreadState& s, MouseThreadHost& host) {
    if (h.thread)
        StopMouseThread(s, host);
    else
        host.SetThreadPointer(0, kMouseThreadPointerSet);  // host: SetThreadPointer - mouseManager::setPointer GOG 0x50cca0
}

}  // namespace h3::ui
