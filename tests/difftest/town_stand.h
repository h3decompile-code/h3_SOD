#pragma once
// Parts of the town screen's and the hero screens' diff tests another test uses (hd_diff_exchange.cpp).
#include <cstdint>
#include <random>
#include <string>
#include <vector>

#include "difftest/screen_stand.h"
#include "h3/game/hero_state.h"
#include "h3/game/town_data.h"

namespace townstand {
// The image's globals and stand-ins a town screen needs (diff_town_screen.cpp): the executive, the adventure manager,
// the sounds, the windows of other blocks.
void PatchHost(scrstand::Screens& s, std::vector<uint8_t>& exec, std::vector<uint8_t>& adv);
// The host's effects in order (sounds, the turn timer) once s.host.effects / s.st.host.effects point at MyEffects().
std::vector<std::string>& RefEffects();
std::vector<std::string>& MyEffects();
h3::game::TownState MadeTown(std::mt19937& r, const h3::game::TownConstants& tc);
// The image's town with this name; `keep` holds the text.
void PutTownName(uint8_t* town, const std::string& name, std::vector<std::vector<char>>& keep);
// A hero as the hero screens' tests make them: skills, army, artifacts by the game's own rules (diff_hero_screen.cpp).
h3::game::HeroState MeetingHero(std::mt19937& r, int id, const scrstand::PortData& d, const h3::game::HeroWorld& hw);
}  // namespace townstand
