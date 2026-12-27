#pragma once
// The SoD_SP / HD Mod options in a saved game (docs/save-extension.md: which are recorded, which a load restores and
// why). The format is h3/save/save_extension.h's entry "rules".
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "h3/mod/options.h"
#include "h3/save/save_extension.h"

namespace h3::mod {

class ModStore;

// Per option id ("<group>.<key>"): the day of its last change in the running game.
using RuleChangeDays = std::map<std::string, uint32_t>;

// A built-in group is on that a saved game has to name (not ModDecl::selfContained: SoD_SP, HD Mod): only then a save gets anything
// after the game's data. The groups that are on beside it are named too.
bool BuiltinGroupOn(const ModStore& store);
std::string RuleId(const ModStore& store, int m, int o);

// The options of the groups that are on, as `inForce` has them (a map's locks included), then those of `loaded` (the
// save the game came from) this version does not know or whose group is off.
std::vector<save::SavedRule> CollectRules(const ModStore& store, const Options& inForce, const RuleChangeDays& days,
                                          const std::vector<save::SavedRule>& loaded);

// The values that belong to the game into the store's copy of the rules (the store's events pass them on). Returns the
// ids whose value changed.
std::vector<std::string> RestoreRules(ModStore& store, const std::vector<save::SavedRule>& rules);

}  // namespace h3::mod
