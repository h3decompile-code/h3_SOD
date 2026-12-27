#pragma once
// Our own mod: features of ours, neither HD Mod's nor SoD_SP's, as the third built-in group (builtin_options.h). It is on by
// default and works with the other two on or off. Its values are Options::Ours (options.h).
// How to add a feature: docs/our-mod.md.
#include <vector>

#include "h3/mod/builtin_group.h"
#include "h3/mod/builtin_options.h"

namespace h3::mod {

// The mod's name, description and sections. The name is written here only.
const GroupTexts& OurModTexts();
// Its options, in the window's order.
std::vector<BuiltinRow> OurModRows();

}  // namespace h3::mod
