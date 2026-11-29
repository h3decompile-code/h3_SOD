#include "h3/adv/ai_start_turn.h"
#include "h3/map/player_record.h"

#include "h3/adv/economy.h"
#include "h3/adv/terrain_cost.h"

namespace h3::adv {

namespace {

using combat::AiArmy;
using game::HeroState;
using game::TownState;
using map::kNotReproduced;

constexpr int32_t kAngelicAlliance = 0x81;

}  // namespace

std::optional<bool> HasGivenArtifact(const map::NewMapGame& g, int32_t player, int32_t artifact,
                                     const game::HeroTables& t) {
    if (player < 0 || player >= map::kPlayerCount) return std::nullopt;
    const map::PlayerState& p = g.players[size_t(player)];
    for (int k = 0; k < p.heroCount; ++k) {
        // heroes[k] / townIds[k] unchecked: a hacked count reads the record's next fields (player_record.h).
        const std::optional<int32_t> slot = map::PlayerHeroAt(p.heroes, player, k);
        if (!slot) return std::nullopt;
        const int32_t id = *slot;
        if (id < 0 || size_t(id) >= g.heroes.size()) return std::nullopt;
        if (game::WearsArtifact(g.heroes[size_t(id)], artifact, t)) return true;
    }
    const map::PlayerTowns& pt = g.playerTowns[size_t(player)];
    for (int k = 0; k < pt.count; ++k) {
        const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, player, k);
        if (!slot) return std::nullopt;
        const int32_t id = *slot;
        if (id < 0 || size_t(id) >= g.towns.size()) return std::nullopt;
        const int32_t hero = g.towns[size_t(id)].garrisonHero;
        if (hero < 0) continue;
        if (size_t(hero) >= g.heroes.size()) return std::nullopt;
        if (game::WearsArtifact(g.heroes[size_t(hero)], artifact, t)) return true;
    }
    return false;
}

int GarrisonPurchase(map::NewMapGame& g, int32_t player, int32_t town, const game::HeroTables& t,
                     const AiCreatureWorld& w) {
    if (town < 0 || size_t(town) >= g.towns.size()) return kNotReproduced;
    if (player < 0 || player >= map::kPlayerCount) return kNotReproduced;
    TownState& tn = g.towns[size_t(town)];
    AiCreatureSwapper p;
    if (!AiPurchaserForTown(p, player, int8_t(tn.type), tn.recruits, *t.constants)) return kNotReproduced;
    const std::optional<bool> aa = HasGivenArtifact(g, player, kAngelicAlliance, t);
    if (!aa) return kNotReproduced;
    p.subtractCostMode = 0;
    // town::getArmy.
    HeroState* hero = nullptr;
    AiArmy army;
    if (tn.garrisonHero != -1) {
        if (tn.garrisonHero < 0 || size_t(tn.garrisonHero) >= g.heroes.size()) return kNotReproduced;
        hero = &g.heroes[size_t(tn.garrisonHero)];
        for (int i = 0; i < 7; ++i) {
            army.types[size_t(i)] = hero->armyTypes[i];
            army.counts[size_t(i)] = hero->armyCounts[i];
        }
    } else {
        for (int i = 0; i < 7; ++i) {
            army.types[size_t(i)] = tn.garrisonTypes[i];
            army.counts[size_t(i)] = tn.garrisonCounts[i];
        }
    }
    const bool ok = AiDoPurchase(p, army, 3, nullptr, g.players[size_t(player)].resources, true, uint8_t(*aa), w);
    for (int i = 0; i < 7; ++i) {
        int32_t& type = hero ? hero->armyTypes[i] : tn.garrisonTypes[i];
        int32_t& count = hero ? hero->armyCounts[i] : tn.garrisonCounts[i];
        type = army.types[size_t(i)];
        count = army.counts[size_t(i)];
    }
    return ok ? 0 : kNotReproduced;
}

SearchWorld PlaySearchWorld(map::NewMapGame& g, const std::vector<game::ObjectTypeTraits>& types,
                            const game::HeroTables& tables, const game::HeroWorld& heroWorld,
                            const std::array<uint8_t, 8>& keymasters, uint8_t playerBit, int32_t currentPlayer) {
    SearchWorld sw;
    sw.body = &g.map.map.body;
    sw.objects = &g.map.map.objects;
    sw.heroes = &g.heroes;
    sw.towns = &g.towns;
    sw.types = &types;
    sw.tables = &tables;
    sw.heroWorld = &heroWorld;
    sw.mapWidth = g.map.scenario.mapWidth;
    sw.mapHeight = g.map.scenario.mapHeight;
    for (int p = 0; p < map::kPlayerCount; ++p) {
        sw.teams[size_t(p)] = int8_t(g.map.header.U8(0x0d + size_t(p)));
        SearchWorld::Player& sp = sw.players[size_t(p)];
        sp.townCount = g.playerTowns[size_t(p)].count;
        sp.towns = g.playerTowns[size_t(p)].towns;
        sp.isHuman = g.players[size_t(p)].human;
    }
    for (size_t i = 0; i < sw.heroOwner.size(); ++i) sw.heroOwner[i] = int8_t(g.map.scenario.heroOwner[i]);
    sw.keymasters = keymasters;
    sw.visits = &g.visits;
    sw.playerBit = playerBit;
    sw.currentPlayer = currentPlayer;
    sw.oneWayExits = g.lists.monolithsOneWay;
    sw.twoWay = g.lists.monolithsTwoWay;
    sw.whirlpools = g.lists.whirlpools;
    sw.gates = &g.lists.gates;
    return sw;
}

std::optional<bool> CanTakeTown(const HeroState& hero, const TownState& town, const map::NewMapGame& g,
                                const combat::CombatContext& c) {
    AiArmy attacking, defending;
    for (int i = 0; i < 7; ++i) {
        attacking.types[size_t(i)] = hero.armyTypes[i];
        attacking.counts[size_t(i)] = hero.armyCounts[i];
    }
    if (town.garrisonHero != -1) {  // town::getArmy
        if (town.garrisonHero < 0 || size_t(town.garrisonHero) >= g.heroes.size()) return std::nullopt;
        const HeroState& gh = g.heroes[size_t(town.garrisonHero)];
        for (int i = 0; i < 7; ++i) {
            defending.types[size_t(i)] = gh.armyTypes[i];
            defending.counts[size_t(i)] = gh.armyCounts[i];
        }
    } else {
        for (int i = 0; i < 7; ++i) {
            defending.types[size_t(i)] = town.garrisonTypes[i];
            defending.counts[size_t(i)] = town.garrisonCounts[i];
        }
    }
    const map::MapBody& body = g.map.map.body;
    const int64_t index = (int64_t(town.z) * body.size + town.y) * body.size + town.x;
    if (index < 0 || uint64_t(index) >= body.cells.size()) return std::nullopt;
    std::vector<HeroUnder> under(g.heroes.size());
    for (size_t i = 0; i < under.size(); ++i)
        under[i] = {g.heroes[i].isVisible, g.heroes[i].objectTypeUnder, g.heroes[i].objectBelowFlag};
    const std::optional<int32_t> special = SpecialTerrain(body.cells[size_t(index)], g.map.map.objects, under);
    if (!special) return std::nullopt;
    combat::AiTown at;
    at.built = town.built;
    at.owner = town.owner;
    at.number = town.number;
    std::optional<combat::AiCombatData> attacker =
        combat::MakeAiCombatData(&hero, &attacking, 1.25, nullptr, &at, special, c);
    if (!attacker) return std::nullopt;
    std::optional<combat::AiCombatData> defender =
        combat::MakeAiCombatData(nullptr, &defending, 0.75, &hero, nullptr, special, c);
    if (!defender) return std::nullopt;
    if (!combat::SimulateAiCombat(*attacker, *defender, c)) return std::nullopt;
    return attacker->total > 0;
}

int CheckTowns(map::NewMapGame& g, int32_t player, TownCheckWorld& w) {
    if (player < 0 || player >= map::kPlayerCount) return kNotReproduced;
    if (w.clearMarks)
        for (TownState& t : g.towns) t.unk03 = 0;
    const map::MapHeader& h = g.map.header;
    for (int32_t enemy = 0; enemy < map::kPlayerCount; ++enemy) {
        if (int8_t(h.U8(0x0d + size_t(enemy))) == int8_t(h.U8(0x0d + size_t(player)))) continue;
        if (g.isDead[size_t(enemy)]) continue;
        // heroes[k] / townIds[i] unchecked (player_record.h); the loops change the heroes and the marks: an unknown
        // slot is refused before the enemy's first hero.
        if (!map::PlayerHeroesReadable(enemy, g.players[size_t(enemy)].heroCount)) return kNotReproduced;
        if (g.players[size_t(enemy)].heroCount > 0 &&
            !map::PlayerTownsReadable(player, g.playerTowns[size_t(player)].count))
            return kNotReproduced;
        for (int k = 0; k < g.players[size_t(enemy)].heroCount; ++k) {
            const std::optional<int32_t> slot = map::PlayerHeroAt(g.players[size_t(enemy)].heroes, enemy, k);
            if (!slot) return kNotReproduced;
            const int32_t id = *slot;
            if (id < 0 || size_t(id) >= g.heroes.size()) return kNotReproduced;
            HeroState& hero = g.heroes[size_t(id)];
            const std::optional<int32_t> mobility = game::CalcMaxMovement(hero, *w.tables, *w.heroWorld);
            if (!mobility) return kNotReproduced;
            const int32_t points = *mobility + 800;
            hero.unk11d = 0;
            SearchFlags flags;
            if (SeedPosition(*w.search, *w.sw, id, MakePoint(hero.x, hero.y, hero.z), MakePoint(-1, -1, -1), points,
                             uint8_t((hero.flags >> 18) & 1), 3, points, 0, flags) != 0)
                return kNotReproduced;
            // markTowns.
            const map::PlayerTowns& pt = g.playerTowns[size_t(player)];
            for (int i = 0; i < pt.count; ++i) {
                const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, player, i);
                if (!slot) return kNotReproduced;
                const int32_t ti = *slot;
                if (ti < 0 || size_t(ti) >= g.towns.size()) return kNotReproduced;
                const TownState& town = g.towns[size_t(ti)];
                if (!w.search->allocated) return kNotReproduced;
                const int64_t cell =
                    (int64_t(2 * int32_t(town.z)) * w.sw->mapHeight + town.y) * w.sw->mapWidth + town.x;
                if (cell < 0 || uint64_t(cell) >= w.search->cells.size()) return kNotReproduced;
                if (!(w.search->cells[size_t(cell)].flags & kCellReached)) continue;
                ++w.reached;
                const std::optional<bool> take = CanTakeTown(hero, town, g, *w.combat);
                if (!take) return kNotReproduced;
                if (!*take) continue;
                hero.unk11d = uint32_t(5000000 / pt.count);
                if (!w.markTown || w.markTown(ti) != 0) return kNotReproduced;
            }
        }
    }
    return 0;
}

int AiStartTurn(map::NewMapGame& g, int32_t player, StartTurnWorld& w) {
    if (player < 0 || player >= map::kPlayerCount) return kNotReproduced;
    const map::PlayerState& ps = g.players[size_t(player)];
    const map::PlayerTowns& pt = g.playerTowns[size_t(player)];
    // heroes[k] / townIds[i] unchecked (player_record.h); the loops wake the heroes: an unknown slot is refused first.
    if (!map::PlayerHeroesReadable(player, ps.heroCount) || !map::PlayerTownsReadable(player, pt.count))
        return kNotReproduced;
    for (int k = 0; k < ps.heroCount; ++k) {
        const std::optional<int32_t> slot = map::PlayerHeroAt(ps.heroes, player, k);
        if (!slot) return kNotReproduced;
        const int32_t id = *slot;
        if (id < 0 || size_t(id) >= g.heroes.size()) return kNotReproduced;
        g.heroes[size_t(id)].unk43 = 0;
        g.heroes[size_t(id)].isSleeping = 0;
    }
    for (int i = 0; i < pt.count; ++i) {
        const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, player, i);
        if (!slot) return kNotReproduced;
        const int32_t ti = *slot;
        if (ti < 0 || size_t(ti) >= g.towns.size()) return kNotReproduced;
        const int32_t id = g.towns[size_t(ti)].garrisonHero;
        if (id < 0) continue;
        if (size_t(id) >= g.heroes.size()) return kNotReproduced;
        g.heroes[size_t(id)].unk43 = 0;
        g.heroes[size_t(id)].isSleeping = 0;
    }
    EconomyContext ec;
    ec.players = &g.players;
    ec.playerTowns = &g.playerTowns;
    ec.towns = &g.towns;
    ec.heroes = &g.heroes;
    ec.mines = &g.map.map.objects.mines;
    ec.specialties = w.tables->specialties;
    ec.levels = w.turn->buy && w.turn->buy->level ? w.turn->buy->level->constants : nullptr;
    ec.isDead = g.isDead;
    ec.handicap = g.handicap;
    ec.difficulty = g.difficulty;
    ec.day = g.date.day;
    if (CalculateProduction(ec) != 0) return kNotReproduced;
    AiPlayerState& ai = (*w.turn->ai)[size_t(player)];
    const std::optional<int32_t> magus = FindMagusHutValue(player, g.difficulty > 0 && pt.count > 0, g);
    if (!magus) return kNotReproduced;
    ai.magusHutValue = *magus;
    // type_garrison_purchaser, then type_town_threat_checker.
    w.checks->clearMarks = false;
    w.checks->markTown = [&](int32_t town) { return GarrisonPurchase(g, player, town, *w.tables, *w.creatures); };
    if (CheckTowns(g, player, *w.checks) != 0) return kNotReproduced;
    w.checks->clearMarks = true;
    w.checks->markTown = [&](int32_t town) {
        ++g.towns[size_t(town)].unk03;
        return 0;
    };
    if (CheckTowns(g, player, *w.checks) != 0) return kNotReproduced;
    if (!CalculateReserve(ai, w.turn->world) || !CalculateDemand(ai, w.turn->world)) return kNotReproduced;
    const std::optional<uint32_t> guess = AiAttemptPuzzleGuess(player, g, *w.puzzle, g.rng);
    if (!guess) return kNotReproduced;
    w.puzzleGuess = *guess;
    return 0;
}

}  // namespace h3::adv
