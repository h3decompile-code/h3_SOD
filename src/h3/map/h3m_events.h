#pragma once
// .h3m global timed events: NewfullMap::readTimedEventList 0x4fc690 (0x4fc3b0) and TTimedEvent::Read 0x4fc830
// (0x4fc550), both checked against the instructions; spec — re/notes/h3m.md §7. The events are the last block the
// original reads: NewfullMap::read, game::loadMap and game::newMap read nothing after them (the bytes that follow in
// the file are never looked at).
//
// TTimedEvent::Read is also the first part of a town event (readTownData); the town fields follow it there.
#include <cstdint>
#include <string>
#include <vector>

#include "h3/map/h3m_io.h"
#include "h3/map/h3m_map.h"

namespace h3::map {

struct TimedEvent {             // TTimedEvent (0x34), NewfullMap+0x80 (H3API H3GlobalEvent)
    std::string text;           // +00 (the event's name is read before it and dropped)
    int32_t resources[7] = {};  // +10
    uint8_t players = 0;        // +2C: bitset<8>
    uint8_t humans = 0;         // +2D: SoD — the byte read (0/1), RoE/AB — 1
    uint8_t computers = 0;      // +2E: the raw byte
                                // +2F: padding
    uint16_t firstDay = 0;      // +30: the file's value + 1
    uint16_t period = 0;        // +32: repeat every n days (0 — once)
};

// TTimedEvent::Read GOG 0x4fc1a0 (file, version): name (readString, dropped), text (readString; neither result is
// checked), resources (28 bytes), players, humans (SoD only, not checked; RoE/AB: 1), computers, first day, period, 16
// padding bytes. 0, -1 (a failed checked read: a short read; the event is then partly written) or kNotReproduced (a
// read result of -1 before the padding: it passes the unsigned checks and leaves the field as it was — stack garbage of
// the list prototype for a new event — or the string length is stack garbage). filePointer: the original reads the
// "humans" byte into the top byte of its file argument's stack slot, so a failed read leaves the top byte of the
// TAbstractFile pointer there (game::newMap keeps its TGzFile on the stack: 0x00..).
int ReadTimedEvent(MapFile& f, TimedEvent& e, int32_t version, uint32_t filePointer);

// readTimedEventList GOG 0x4fc000 (file, version): u32 count (unsigned check), the list is resized to it (VC6 resize:
// existing events stay and are read again, new ones are copies of a prototype with an empty text), then every event is
// read. 0, -1 or kNotReproduced (the count read returned -1 — the count is then stack garbage —, a count above 0x100000
// — n·0x34 bytes are allocated up front —, or an event that is not reproduced).
int ReadTimedEvents(MapFile& f, std::vector<TimedEvent>& events, int32_t version, uint32_t filePointer);

}  // namespace h3::map
