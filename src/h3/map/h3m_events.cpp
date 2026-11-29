#include "h3/map/h3m_events.h"

#include "h3/game/game_ids.h"
#include "h3/map/h3m_header.h"

namespace h3::map {

namespace {
bool Short(int r, uint32_t n) { return uint32_t(r) < n; }  // CMP EAX,n; JC/JNC: unsigned, -1 passes
}  // namespace

int ReadTimedEvent(MapFile& f, TimedEvent& e, int32_t version, uint32_t filePointer) {
    bool undefined = false;
    std::string name;  // a local string, destroyed on every exit
    ReadString(f, name, &undefined);    // not checked
    if (undefined) return kNotReproduced;
    ReadString(f, e.text, &undefined);  // not checked
    if (undefined) return kNotReproduced;
    // The fields are read in place: a short read leaves the bytes it got.
    int r = f.Read(e.resources, game::kResourceCount * int(sizeof(int32_t)));
    if (Short(r, game::kResourceCount * int(sizeof(int32_t)))) return -1;
    if (r < 0) return kNotReproduced;
    r = f.Read(&e.players, 1);
    if (Short(r, 1)) return -1;
    if (r < 0) return kNotReproduced;
    if (version >= kVersionSoD) {  // CMP [EBP+0xc],0x1c; JL: signed
        uint8_t b = uint8_t(filePointer >> 24);  // [EBP+0xb]: the top byte of the file argument
        f.Read(&b, 1);                            // not checked
        e.humans = b != 0;
    } else {
        e.humans = 1;
    }
    r = f.Read(&e.computers, 1);
    if (Short(r, 1)) return -1;
    if (r < 0) return kNotReproduced;
    r = f.Read(&e.firstDay, 2);
    if (Short(r, 2)) return -1;
    if (r < 0) return kNotReproduced;  // INC word [EBX] on whatever was there
    ++e.firstDay;
    r = f.Read(&e.period, 2);
    if (Short(r, 2)) return -1;
    if (r < 0) return kNotReproduced;
    uint8_t pad[16];
    return Short(f.Read(pad, 16), 16) ? -1 : 0;  // -1 passes: every field is written by now
}

int ReadTimedEvents(MapFile& f, std::vector<TimedEvent>& events, int32_t version, uint32_t filePointer) {
    uint32_t count = 0;  // [EBP-0x10]: not initialized in the original
    const int r = f.Read(&count, 4);
    if (Short(r, 4)) return -1;
    if (r < 0) return kNotReproduced;
    if (count > 0x100000) return kNotReproduced;
    events.resize(count);  // insert(end, n − size, prototype) or erase(begin + n, end)
    for (TimedEvent& e : events) {  // the size is re-read on every iteration; Read does not change it
        const int res = ReadTimedEvent(f, e, version, filePointer);
        if (res == kNotReproduced) return res;
        if (res < 0) return -1;  // TEST EAX,EAX; JL
    }
    return 0;
}

}  // namespace h3::map
