#pragma once
// HD Mod's packs (block HD-D1 part 2; re/notes/hd_mod.md "Block D1"): the folders of <game>\_HD3_Data\Packs. In HD the
// player picks them in the launcher (sod.ini's <Packs>); here each folder is an entry of its own in the Mods window,
// with a switch (off until the player turns it on, a restart) and its place in the loading order.
//
// What a pack gives our game: its loose files (over Common's and the archives', from the start) and its *.lod / *.pac
// archives (over the game's archives, for what is loaded after the game's tables: res::LodSet::AddPackFolder). Its DLLs
// are HD plugins of the original exe: never loaded. One of them, the Russian MegaPack's SUPER_RUS.DLL, is reproduced:
// see HdPackUse. The packs belong to HD Mod: with the HD group off none is used.
#include <string>
#include <vector>

#include "h3/mod/mod_manifest.h"

namespace h3::mod {

class ModStore;

// The entries for the pack folders of `packsFolder` (UTF-8; missing: none), by folder name. Not listed: a folder with
// nothing for our game (only DLLs) and, as HD does with an English exe, one whose name begins with "SuperFix_Common"; nor the
// "Balance and gameplay" pack, which the player does not want in the game, nor the copies
// of SoD_SP, which is built in.
std::vector<ModPackage> HdPackPackages(const std::string& packsFolder);

// The folders of the packs in use, in loading order: by the player's place number, equal ones by name. A later pack's
// files and archives win. Empty while the HD group is off.
std::vector<std::string> ActiveHdPacks(const ModStore& store);

// How the packs in use are read, with what SUPER_RUS.DLL (HD.Pack.SuperRus) does when HD loads it at the start.
struct HdPackUse {
    std::vector<std::string> files;     // the folders whose loose files are indexed, in the loading order
    std::vector<std::string> archives;  // the folders whose *.lod / *.pac are opened, in the same order
    // The module is in force (mod::Options::superRus): some pack brings it. HD loads every *.dll of a pack's own folder
    // (_HD3_.dll 0x10075000), but none of a pack with "HW_rules" in its path; an empty file (the MegaPack's
    // GRAPHICS\alternative copy) does not load.
    bool superRus = false;
};
// The module renames the packs called "eng+rus fonts..." in HD's list to "?": their archives are opened after it, so
// never; the loose files only of those before the module's pack in the order, HD having indexed them already.
HdPackUse UseHdPacks(const std::vector<std::string>& activePacks);

// The option key of the place in the order, and its range.
inline constexpr const char* kHdPackOrderKey = "order";
inline constexpr int kHdPackFirst = 1, kHdPackLast = 9, kHdPackPlace = 5;

}  // namespace h3::mod
