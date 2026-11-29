#pragma once
// Two heroes of one side meeting on the map: the spells they teach each other through Scholar. Reference is the
// original English GOG exe (GOG addresses; the ENG HD ones in parentheses); ported from homm3-decomp's source
// (src/events.cpp) and checked against the instructions and the diff test Diff_HeroExchangeSpells
// (tests/difftest/diff_hero_skills.cpp):
//  - exchangeSpells 0x4a2940 (0x4a25b0) (fastcall, the two heroes; advManager::doEventHero 0x4a2800 calls it before
//    the swap window or aiFriendlyHeroMeeting), with spell_level_order and extendedDialog 0x4f7690.
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "h3/game/hero_state.h"

namespace h3::game {

// The message exchangeSpells shows (extendedDialog(text, icons, -1, -1, 0)).
struct ScholarMessage {
    bool shown = false;
    std::string text;
    std::vector<std::pair<int32_t, uint32_t>> icons;  // type_dialog_resource: 20 a secondary skill, 9 a spell
};

// exchangeSpells(first, second): the hero of the higher Scholar (18) goes first (the first on a tie). With Scholar
// above 0 and both wearing the spellbook (isWieldingArtifact(0)), for spells 0..69: a spell only the first knows
// (learnedSpells) goes to the second when its level is at most min(Scholar + 1, the second's Wisdom (7) + 2), and the
// other way round (hero::addSpell). When the current player is a local human the spells taught are listed: the
// message (genrltxt 140 with the first hero's name, 141 + the spells learned + 143 with the second's name, 148 + the
// spells taught + 149, joined with ", " and line 142; each list sorted by level, highest first, then by name; at most
// max(4, 7 − taught) and max(3, 7 − learned) spell icons after the Scholar icon). nullopt (not reproduced): a
// format conversion other than %s / %d / %i / %%.
std::optional<ScholarMessage> ExchangeSpells(HeroState& first, HeroState& second, bool localHuman,
                                             const std::vector<SpellInfo>& spells,
                                             const std::vector<std::string>& generalText, const HeroTables& t);

}  // namespace h3::game
