#include "h3/map/h3m_town_events.h"

#include "h3/game/game_ids.h"
#include "h3/map/h3m_header.h"

namespace h3::map {

int ReadTownTimedEvent(MapFile& f, TownTimedEvent& e, int32_t version, bool* complete, uint32_t filePointer) {
    if (complete) *complete = false;
    std::string name;
    bool undefined = false;
    ReadString(f, name, &undefined);  // the name is discarded
    if (undefined) return kNotReproduced;
    ReadString(f, e.text, &undefined);
    if (undefined) return kNotReproduced;
    int r = f.Read(e.resources, game::kResourceCount * int(sizeof(int32_t)));
    if (r < 0) return kNotReproduced;
    if (r < game::kResourceCount * int(sizeof(int32_t))) return -1;
    r = f.Read(&e.players, 1);
    if (r < 0) return kNotReproduced;
    if (r < 1) return -1;
    if (version >= kVersionSoD) {
        // TTimedEvent::Read GOG 0x4fc25f..0x4fc27d: readValue into [EBP+0xb], the top byte of the file argument, not
        // checked; a short read leaves that byte (the next checked read then fails).
        constexpr int kTopByteShift = 24;
        uint8_t b = uint8_t(filePointer >> kTopByteShift);
        f.Read(&b, 1);
        e.humans = b != 0;
    } else {
        e.humans = 1;
    }
    r = f.Read(&e.computers, 1);
    if (r < 0) return kNotReproduced;
    if (r < 1) return -1;
    r = f.Read(&e.firstDay, 2);
    if (r < 0) return kNotReproduced;
    if (r < 2) return -1;
    ++e.firstDay;
    r = f.Read(&e.period, 2);
    if (r < 0) return kNotReproduced;
    if (r < 2) return -1;
    if (complete) *complete = true;
    uint8_t pad[16];
    r = f.Read(pad, 16);
    if (r < 0) return kNotReproduced;
    return r < 16 ? -1 : 0;
}

}  // namespace h3::map
