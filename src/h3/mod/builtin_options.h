#pragma once
// The options registry of our HD Mod / SoD_SP port (task HD-R; docs/settings-ui.md 2 and 10, docs/hd-options-plan.md
// 5): every ported field of h3::mod::Options (options.h) is one row of one of two built-in groups, declared as
// packages of the mods' options store (mod_store.h) so that the store's presets, h3_mod.ini, the game's copy of the
// rules, the Mods window and the control API serve them as they serve a third-party mod:
//   sodsp  SoD_SP: the group's switch is Options::SodSp::loaded (the pack's fixes without an option), each row one of
//          its [options] (and [other] Development);
//   hd     HD Mod: the switch is "HD Mod is loaded" (HD.SoD's always-on hooks are rows of their own, on in HD's
//          preset), each row one of its Fix settings;
//   ours   our own mod (our_mod.h): features that neither has. On from the start, and free to be switched in a running game.
// The first two groups start switched off: the game is the original until the player turns a group on (docs/hd-options-plan.md
// 1, rule 1). A group's start values (and its Defaults) are its shipped preset: SoD_SP's SoD_SP.ini, HD's defaults.
// The three combined presets of settings-ui.md (Original, HD Mod, HD Mod + SoD_SP) set both groups at once.
//
// Every row is a `rule` (it changes the game's logic): changed in the main menu, fixed in a running game unless the
// row is `midGame` (single player). Every SoD_SP row is midGame. A change in a game is the setting too, of both groups
// (ModDecl::keepMidGame), as both mods write their ini (SoD_SP's dialog: re/notes/hd-sodsp-handlers.md "The options
// dialog"). A map's SoD_SP locks (h3/save/sodsp_save.cpp) set Options directly for the session, as SoD_SP does; the rows they lock are shown locked (BuiltinLockedBy).
#include <string>
#include <utility>
#include <vector>

#include "h3/mod/mod_manifest.h"
#include "h3/mod/options.h"

namespace h3::mod {

class ModStore;

// The groups' package ids (reserved ids: no third-party mod can take them).
inline constexpr const char* kSodSpGroupId = "sodsp";
inline constexpr const char* kHdGroupId = "hd";
inline constexpr const char* kOursGroupId = "ours";  // our own mod (our_mod.h)
// The groups' shipped presets.
inline constexpr const char* kSodSpShippedPreset = "sodsp";
inline constexpr const char* kHdShippedPreset = "hd";
inline constexpr const char* kOursShippedPreset = "ours";

// One registry row: the option key in its group, the Options field it drives, its value in the group's shipped preset,
// whether it may change during a single-player game, and its layout group.
struct BuiltinRow {
    const char* group;  // kSodSpGroupId, kHdGroupId or kOursGroupId
    const char* key;
    bool Options::SodSp::*sodsp = nullptr;  // exactly one of the four
    bool Options::Hd::*hd = nullptr;
    bool Options::Ours::*ours = nullptr;
    std::string Options::SodSp::*color = nullptr;  // a text colour (type "color"), its shipped value shippedColor
    const char* shippedColor = "";
    bool shipped = false;
    bool midGame = false;
    bool advanced = false;
    // Listed but not finished: marked in the window, never in force, not changeable (OptionDecl::inDevelopment); the
    // hint says what is missing. Set after the row is made: r.back().inDevelopment = true.
    bool inDevelopment = false;
    // Our mod's rows: every player of a network game must have it, and a saved game names it (ModDecl::selfContained).
    bool everyones = false;
    const char* section = "";  // the layout group ("group.<section>" text)
    const char* labelEn = "";
    const char* hintEn = "";
    const char* labelRu = "";
    const char* hintRu = "";
};
const std::vector<BuiltinRow>& BuiltinRows();
// SoD_SP's option byte (0..39, SodSpOptionField) of a row; -1 when none (Development) or an HD row.
int BuiltinSodSpIndex(const BuiltinRow& row);

// The groups as option packages (valid: a broken one is a build bug, BuiltinPackagesProblems says why).
std::vector<ModPackage> BuiltinPackages();
std::vector<std::string> BuiltinPackagesProblems();

// The values of the store's built-in groups into `out` (Options::SodSp::loaded = the SoD_SP group is active; a group
// that is not active leaves every field of it off). Whole: at start-up and when a group switches; one option: on its
// change event, so the fields a map's locks set stay as they are until the player changes that option.
void ApplyBuiltinOptions(const ModStore& store, Options& out);
void ApplyBuiltinGroup(const ModStore& store, int m, Options& out);  // of one group; any other mod: nothing
void ApplyBuiltinOption(const ModStore& store, int m, int o, Options& out);
// An option changed by the player: into Current(), with what SoD_SP's dialog does besides the option byte
// (HeroFusion: the Border Gate's landing byte; NagaBank's table is made again at every new game, its only reader).
void ChangeBuiltinOption(const ModStore& store, int m, int o);
// The row of the store's option (nullptr: not a built-in one).
const BuiltinRow* BuiltinRowOf(const ModStore& store, int m, int o);
// An option that stands in another group than before: the id ("<group>.<key>") it has now; any other id as it is. For
// settings files, saved games and recordings of before.
std::string OptionIdNow(const std::string& id);
// The options that moved, {before, now}.
const std::vector<std::pair<std::string, std::string>>& MovedOptions();
// The lock reason of a built-in row ("" free): SoD_SP's map lock of the session.
std::string BuiltinLockedBy(const ModStore& store, int m, int o);

}  // namespace h3::mod
