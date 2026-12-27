#pragma once
// .h3m towns (object types 77 random town, 98 town): NewfullMap::readTownData 0x502040 (0x501d60) with
// TTimedEvent::Read (h3m_town_events.*) and pickAlignment 0x5134e0 (0x513160), checked against the instructions
// (identical in both builds, no HD/SoD_SP patches); spec — re/notes/h3m.md §6.5. The record is assembled on the stack
// and appended to townSetups (game+0x94); its events go to NewfullMap+0x90.
#include <cstdint>

#include "h3/core/random.h"
#include "h3/map/h3m_objects.h"

namespace h3::map {

// The original keeps appending 0x50-byte events for any positive count (after the end of the data with the previous
// event's values). Its vector doubling runs out of the 2 GB address space somewhere below 2^24 events (where depends
// on the heap); game::loadMap catches no bad_alloc (GF-IO-04), so the game ends there. Counts up to this bound (80 MB
// of events) are reproduced, larger ones are not (GF-IO-01).
constexpr int32_t kMaxTownEvents = 0x100000;

// pickAlignment(mask, noRandom): the k-th set bit of mask bits 0..8 (k = Range(1, n) for n set bits, or 1 with
// noRandom or n = 0); 0 when none is set.
int32_t PickAlignment(uint32_t mask, bool noRandom, Random& rng);

// readTownData GOG 0x5019f0: setup := the number of town setups; 0, -1 (a failed checked read; the setup is appended
// only when the final padding failed) or kNotReproduced (a stream error, an event count above kMaxTownEvents, a first
// event left partly unread — its stack fields are uninitialized —, or a random town whose sample player or owner
// outside 0..7/-1 makes the original read game memory the context does not hold: see ObjectReadContext::setup).
int ReadTown(MapFile& f, MapObject& o, MapObjects& s, const ObjectReadContext& ctx);

}  // namespace h3::map
