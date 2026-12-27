#pragma once
// The daily income of the players: game::calculateProduction 0x4b87f0 (0x4b8900) with game::computeDailyGold 0x4c75f0
// (0x4c76f0), H3Town::GoldIncome 0x5bfa00 (0x5bfde0), H3Hero::GetGeneratedGold 0x4e4600 (0x4e42e0) and
// playerData::numOfGivenArtifact 0x4ba890 (0x4ba9a0), checked against the instructions (identical in both builds);
// the tables are the exe's (equal in both builds, checked by a diff test). game::perDay calls calculateProduction and
// then adds each living player's income to its resources.
#include <array>
#include <cstdint>
#include <optional>
#include <vector>

#include "h3/content/ids.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_state.h"
#include "h3/game/town_state.h"
#include "h3/map/h3m_objects.h"
#include "h3/map/h3m_random.h"
#include "h3/map/town_setup.h"
#include "h3/model/game.h"

namespace h3::adv {

// What a mine of type 0..6 produces per day (0x677978 (0x676998)): wood 2, mercury 1, ore 2, sulfur, crystal, gems 1,
// gold 1000 (the gold mine is counted by computeDailyGold, the others by calculateProduction).
extern const std::array<int32_t, 7> kMineProduction;
// The resource silo's daily income by town type (0x688f04 (0x687f24), 9 × 7 resources).
extern const std::array<std::array<int32_t, 7>, 9> kSiloIncome;
// Estates' gold by skill level 0..3 (0x63ea18 (0x63d9f8)).
extern const std::array<int32_t, 4> kEstatesGold;
// The handicap's share of the resources lost: none, 15%, 30% (doubles 0x677998 (0x6769b8)).
extern const std::array<double, 3> kHandicapLoss;
// computeDailyGold's factors: AI players at difficulty 0, 3, 4 (0x63ba08, 0x63e698, 0x63b8d8) and handicap 1, 2
// (0x63e690, 0x63e688).
constexpr double kGoldEasy = 0.75, kGoldHard = 1.25, kGoldImpossible = 1.5, kGoldHandicap1 = 0.85, kGoldHandicap2 = 0.7;
// The town buildings these functions test (bit numbers of the bitset<64> masks at 0x66cdf0.. (0x66be10..)).
constexpr int kTownHall = content::Raw(content::BuildingId::TownHall), kCityHall = content::Raw(content::BuildingId::CityHall),
              kCapitol = content::Raw(content::BuildingId::Capitol),
              kResourceSilo = content::Raw(content::BuildingId::ResourceSilo),
              kMysticPond = content::Raw(content::BuildingId::RampartMysticPond),
              kTreasury = content::Raw(content::BuildingId::RampartDwarvenTreasury),
              kGrailBuilding = content::Raw(content::BuildingId::Grail);
constexpr int32_t kCrystalDragon = content::Raw(content::CreatureId::CrystalDragon);  // a stack anywhere of the player's gives 3 crystal on day 1 of the week
constexpr int32_t kGrailGold = 5000;

// The economy's game: the model facade (h3/model/game.h; model pilot, re/notes/model-facade-pilot.md) over the classic
// records (the players, their hero and town lists, the towns, the 156 heroes, the mines, isDead, the handicaps, the
// difficulty, the day of the week) or an extended game with other limits (e.g. 12 players). The tables stay apart.
struct EconomyContext {
    model::Game game;
    const std::vector<game::HeroSpecialty>* specialties = nullptr;  // [0x679c80] (0x678ca0)
    const game::HeroLevelConstants* levels = nullptr;  // the Estates window (a level past 0..3; null: refused)
    // The classic game's bytes for a player index outside the game's players (m_players[p] unchecked: the overlaid
    // record, map::GameMemory; OORR-Q7-5). Null: such a player is refused.
    map::NewMapGame* raw = nullptr;
};
// The context over a game's classic records.
EconomyContext EconomyOf(map::NewMapGame& g, const std::vector<game::HeroSpecialty>* specialties,
                         const game::HeroLevelConstants* levels = nullptr);

// playerData::numOfGivenArtifact(art): how many of the body slots of the player's heroes, then of the garrison heroes
// of the player's towns, hold the artifact. nullopt: a player outside the game's players, a hero or town index of −1
// or past the lists (the original dereferences NULL or reads past the vector), a list count past its slots.
std::optional<int32_t> NumOfGivenArtifact(int32_t player, int32_t artifact, const EconomyContext& ctx);

// town::getGoldIncome GOG 0x5bf600 (withSilo): 500, 1000 (town hall), 2000 (city hall), 4000 (capitol); with withSilo
// and a resource silo the silo's gold word (unsigned 16 bits; the signed type byte reads g_siloIncome past its rows
// for 9..127: SiloIncomeRow); with the grail (built or included) +5000. The callers take the result as a short.
// nullopt: a silo of a negative type, or past the exe's data.
std::optional<int32_t> GoldIncome(model::Town t, bool withSilo);
inline std::optional<int32_t> GoldIncome(const game::TownState& t, bool withSilo) {
    return GoldIncome(model::Town::Of(t), withSilo);
}

// town::getSiloIncome GOG 0x5c1280 for the signed type byte: the table's row for 0..8, the .data after the 9 rows for
// 9..127 (game::PastSiloIncome; QR-F-5, TH-Q1). nullopt: a negative type (run-time globals before the table), or no
// exe registered.
std::optional<std::array<int32_t, 7>> SiloIncomeRow(int32_t type);

// hero::getEstatesBonus GOG 0x4e4390 [H3Hero::GetGeneratedGold]: Estates' gold by skill level (the signed level
// indexes the exe's table unchecked: a level outside 0..3 reads ctx.levels->estates), with the Estates specialty
// × (1 + 0.05·level) (floats, truncated), plus 350 with the gold specialty. nullopt: a hero id past the specialties, or
// a level outside 0..3 without ctx.levels.
std::optional<int32_t> GeneratedGold(model::Hero h, const EconomyContext& ctx);

// game::computeDailyGold(player, withSilo): 1000 per gold mine, each town's GoldIncome (as a short) plus its garrison
// hero's gold, the gold artifacts (1000, 750, 500 per endless sack/bag/purse), the player's heroes' gold; AI players
// × 0.75 / 1.25 / 1.5 at difficulty 0 / 3 / 4 and handicap × 0.85 / 0.7 (each _ftol). nullopt: what
// NumOfGivenArtifact or GeneratedGold do not reproduce, or a hero index of −1 in the player's list.
std::optional<int32_t> ComputeDailyGold(int32_t player, bool withSilo, const EconomyContext& ctx);

// game::calculateProduction: every living player's income (+0x108; every player of the game: Limits::players) — mines (owner ≥ 0, type < 6), each owned town's
// resource silo, on day 1 Rampart's treasury (+10% of the gold) and mystic pond, the resource artifacts, the daily
// gold, the heroes' resource specialties (by hero slot), 3 crystal on day 1 for a player with crystal dragons (in a
// town's garrison or a hero's army), the AI's bonus at difficulty 3 and 4 (spread over the week with /7 remainders),
// then the handicap. 0 or kNotReproduced (a mine owner or type, a town or hero owner, a pond resource or a handicap
// outside the tables, or what ComputeDailyGold does not reproduce; the incomes are then partly computed).
int CalculateProduction(EconomyContext& ctx);

// game::perDay's step after calculateProduction: each living player's income added to its resources (32-bit wrapping;
// SoD_SP's FixResourcesOverflow, LoHook 0x4c7ead: mod::AddIncome).
void AddIncomeToResources(const model::Game& g);

}  // namespace h3::adv
