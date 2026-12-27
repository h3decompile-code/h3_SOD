#pragma once
// The options that change a network game's rules, agreed between the players. HD Mod itself passes only HD+'s
// "replay a battle" and its tournament settings (message 0x8a2, HD_SOD 0x01095250) and refuses a player without HD+
// (h3/ui/menu/hd_lobby_net.cpp); the rest is ours: the host's values are used by everyone, a mod only one side has or
// another version of it ends the joining. re/notes/net_game.md "The players' options".
#include <cstdint>
#include <string>
#include <vector>

#include "h3/mod/options.h"
#include "h3/save/save_extension.h"

namespace h3::mod {

class ModStore;

struct NetMod {
    std::string id, version;
};
// What one side plays with: the active mods that change the game and their rules' values.
struct NetOptions {
    std::vector<NetMod> mods;
    std::vector<save::SavedRule> rules;
};

// A mod that every player needs is on: HD Mod's group, or another mod whose manifest does not say "client-only".
bool NetOptionsNeeded(const ModStore& store);
// An option of the player's own screen, sound, files or keys: each player keeps their own.
bool IsPersonalOption(const std::string& ruleId);
int PersonalOptionCount();  // for the tests: the names in the list

// The values in force here (the running game's, else the starting ones). HD+ asks about quick combat only where a
// battle cannot be replayed (0x01095250 at a game's begin), whatever the player set.
NetOptions CollectNetOptions(const ModStore& store, const Options& inForce);
std::vector<uint8_t> WriteNetOptions(const NetOptions& options);
bool ReadNetOptions(const uint8_t* data, size_t size, NetOptions& options);

struct NetDifference {
    std::string id;
    save::SavedRule host, own;
};
struct NetComparison {
    std::vector<std::string> wrongMods;  // names: only one side has it, or another version, or it has other options
    std::vector<NetDifference> different;
};
NetComparison CompareNetOptions(const ModStore& store, const NetOptions& host, const NetOptions& own);
// "Label: on (yours: off)" in the game's language (UTF-8).
std::string NetDifferenceText(const ModStore& store, const NetDifference& d);

// The mods that count for a recording, "id version"; the first mod that forbids one (its name, empty: none does).
std::vector<std::string> RecordedMods(const ModStore& store);
std::string RecordingForbiddenBy(const ModStore& store);
// An option as a recording names it, "mod.key" with a value as h3_mod.ini writes it, or a mod's id with on / off: in words
// (UTF-8). false: it does not change the game (IsPersonalOption, a mod only for its owner's screen), or nothing here has it.
struct RuleWords {
    std::string name, value, mod;
    bool isDefault = true;
};
bool DescribeRule(const ModStore& store, const std::string& key, const std::string& value, RuleWords& out);

// The host's values into the running game's copy of the rules; the player's own settings stay. Returns the ids set.
std::vector<std::string> ApplyNetRules(ModStore& store, const std::vector<save::SavedRule>& rules);

}  // namespace h3::mod
