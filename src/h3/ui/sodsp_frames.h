#pragma once
// SoD_SP's frames added to the game's own DEFs at its start (LoHook 0x4eea81 at oldmain's beginning, handler
// 0x1000db40, with AddFrame 0x10039be0): the lobby's icon of a map in SoD_SP's format and the portrait of an arrow
// tower among the small creature portraits.
#include <string>

#include "h3/res/loader.h"

namespace h3::ui {

// The archive with SoD_SP's pictures, in whatever folder of HD Mod's packs it lies ("" none).
std::string FindSodSpArchive(const std::string& gameDir);
// Both DEFs loaded, never released again, and each given its frame. False: the archive or a DEF is not there.
bool AddSodSpFrames(res::ResourceContext& ctx, const std::string& archive);

}  // namespace h3::ui
