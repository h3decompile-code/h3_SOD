#pragma once
// SoD_SP's map maker's blob, the object records (re/notes/hd-logic-specs.md, "SoD_SP map maker's blob", item 3):
// game::newMap's HiHook on the randomizeEvents call (0x4bfcbe, handler FUN_1001acd0) walks the blob's 16-byte records
// after randomizeEvents. Each names a cell (bytes 6, 7, 8: x, y, z) and the object it expects there (byte 0 type,
// byte 1 subtype); FUN_100196f0 checks the record against the game (and clears its invalid parts to 0xff) and
// FUN_10019f00 writes it into the cell's data and the game's object lists: the editor's chosen rewards, guards'
// levels, black market artifacts, university skills. Loaded only (the caller tests it). The blob itself is
// h3/mod/sodsp_blob.h.
#include <array>
#include <cstdint>
#include <vector>

#include "h3/map/h3m_randomize.h"

namespace h3::map {

// One record as the blob holds it (the check changes its bytes, the apply reads them back).
using SodSpRecord = std::array<uint8_t, 16>;

// FUN_100196f0 (thiscall record, cell): false without a cell, for a cell of another type (movsx of the word +0x1e)
// or subtype (the word +0x22), for a type without a record, or when the record holds nothing valid. The artifacts,
// spells and skills it names are tested against the game (artifacts 7..140 not banned and of the class the object
// gives; spells of level 5 not disabled, not 57; skills not banned) and the invalid ones become 0xff.
bool SodSpRecordCheck(SodSpRecord& r, const MapCell* cell, const RandomizeState& st, const RandomizeContext& ctx);

// FUN_10019f00 (thiscall record, cell): the record into the cell's data and the object lists, per object type; the
// unset parts (0xff) keep what randomizeEvents chose, or are drawn: artifacts with the game's generator
// (getRandomArtifactOfLevel 0x4c9190 after the used flags are cleared), university skills and wagon resources with
// SoD_SP's own rand. 0, or kNotReproduced: a black market or university index past its list (the DLL writes past the
// vector), a bank level or bank type outside the table (it reads past it), a Dragon Utopia with fewer than four
// reward artifacts, an upgrade test of a creature past the tables or an endless artifact search.
int SodSpRecordApply(SodSpRecord& r, MapCell& cell, const RandomizeState& st, const RandomizeContext& ctx);

// The handler's record loop: per record, H3MainSetup::GetMapItem 0x4086d0 of (x, y, z) (no bounds check), its trigger
// cell when it is not one itself (H3MapItem::GetEntrance 0x4fd0f0; none for an object without one), then the check
// and, when it passes, the apply. 0, or kNotReproduced (a cell outside the cell array, or SodSpRecordApply's cases).
int ApplySodSpRecords(std::vector<SodSpRecord>& records, const MapObjects& s, const RandomizeState& st,
                      const RandomizeContext& ctx);

}  // namespace h3::map
