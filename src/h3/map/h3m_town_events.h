#pragma once
// .h3m town events: the TTimedEvent part of a TTownEvent, read by TTimedEvent::Read 0x4fc830 (0x4fc550), checked
// against the instructions (identical in both builds); spec — re/notes/h3m.md §7.2. The global event list
// (NewfullMap::readTimedEventList 0x4fc690, §7.1) reads the same records with the same function; this self-contained
// copy serves the town reader (h3m_towns.*) until the two ports are unified.
#include <cstdint>
#include <string>

#include "h3/map/h3m_io.h"
#include "h3/map/h3m_map.h"

namespace h3::map {

struct TownTimedEvent {         // TTimedEvent (0x34)
    std::string text;           // +0x00 (the event's name is read and discarded)
    int32_t resources[7] = {};  // +0x10: read directly, so a short read fills the leading bytes only
    uint8_t players = 0;        // +0x2C: bitset<8>
    uint8_t humans = 0;         // +0x2D: SoD — the file byte != 0; RoE and AB — 1
    uint8_t computers = 0;      // +0x2E: the raw byte
    uint16_t firstDay = 0;      // +0x30: the file value + 1 (not incremented after a short read)
    uint16_t period = 0;        // +0x32
};

// TTimedEvent::Read GOG 0x4fc1a0: name (discarded), text (readString results are not checked), 28 bytes of resources,
// players, for humans (SoD only, not checked), for computers, first day, period, 16 padding bytes; every other read is
// checked unsigned. 0, or -1 at the first failed check: the fields from there on keep their previous values. complete:
// every field was written in full (also when only the padding failed). kNotReproduced: a stream error (-1) from a
// checked read. A failed SoD "for humans" read (not checked) leaves the flag from the high byte of filePointer, the
// file argument's stack slot.
int ReadTownTimedEvent(MapFile& f, TownTimedEvent& e, int32_t version, bool* complete = nullptr,
                       uint32_t filePointer = 0);

}  // namespace h3::map
