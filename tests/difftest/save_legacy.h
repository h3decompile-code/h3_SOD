#pragma once
// Saved games of the older versions game::load takes (16..18, 25..41; 42 is the current one), written from a
// SaveGameState field by field per the original's reader (SavedGameHeader::load, game::load and the loaders it calls,
// GOG addresses in h3/save/save_read.cpp), for the diff tests of the version branches: the image's game::load and
// ours read the same bytes. The fields an older version does not have are left out; the narrower ones get the low
// bytes of the state's values (the conversions on the way in are what the tests check), the cells' data dwords as
// they are (below 25 the loader reads them as the older bit fields).
#include <cstdint>
#include <vector>

#include "h3/save/save_game.h"

namespace savetest {

// The plain data (no gzip) of s as a version-`version` save. A campaign below version 28 gets the fixed legacy record
// made from its campaign block (LegacyCampaignRecord in save_legacy.cpp).
std::vector<uint8_t> WriteLegacySave(const h3::save::SaveGameState& s, int32_t version);

}  // namespace savetest
