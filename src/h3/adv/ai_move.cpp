#include "h3/adv/ai_move.h"
#include "h3/map/player_record.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <utility>

#include "h3/adv/ai_ids.h"
#include "h3/adv/adv_step.h"
#include "h3/adv/ai_turn.h"
#include "h3/adv/garrison.h"
#include "h3/adv/hero_magic.h"
#include "h3/adv/ownership.h"
#include "h3/combat/auto_combat.h"
#include "h3/game/town_build.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_fusion.h"

namespace h3::adv {

namespace {

using combat::AiArmy;
using game::HeroState;
using map::kNotReproduced;

constexpr int32_t kTownObject = Raw(content::ObjectType::Town), kSanctuary = Raw(content::ObjectType::Sanctuary);
constexpr int32_t kWood = Raw(content::Resource::Wood), kGold = Raw(content::Resource::Gold);
constexpr int32_t kWaterTerrain = Raw(content::Terrain::Water);
constexpr int32_t kFly = Raw(content::SpellId::Fly), kWaterWalk = Raw(content::SpellId::WaterWalk);
constexpr int32_t kMoverStateFields = 7;  // the endless-loop check's hero state: id, x, y, z, movement, mana, sleeping
constexpr uint16_t kEntrance = 0x1000, kMonsterVision = 0x100;
constexpr int32_t kHopeless = -500000000, kDanger = -1000000000, kVictoryValue = 5000000;
constexpr size_t kShortLoop = 0x8000;  // the destination loops count with a short

int32_t Ftol(double v) { return int32_t(int64_t(std::trunc(v))); }
int32_t Add(int32_t a, int32_t b) { return int32_t(uint32_t(a) + uint32_t(b)); }
int32_t Mul(int32_t a, int32_t b) { return int32_t(uint32_t(a) * uint32_t(b)); }
int32_t Sx10(uint32_t v) { return int32_t(int16_t(uint16_t(v << 6))) >> 6; }

// The map's cells, the vision and the searches' records by the global map size, refusing what the original reads past
// its arrays.
struct Map {
    const SearchWorld& sw;
    bool bad = false;
    int32_t W() const { return sw.mapWidth; }
    int32_t H() const { return sw.mapHeight; }
    bool Valid(uint32_t p) const {
        const int32_t x = PointX(p), y = PointY(p);
        return x >= 0 && x < W() && y >= 0 && y < H();
    }
    map::MapCell* Cell(uint32_t p) {  // NewfullMap::cell
        map::MapBody& b = *sw.body;
        const int64_t i = (int64_t(PointZ(p)) * b.size + PointY(p)) * b.size + PointX(p);
        if (i < 0 || i >= int64_t(b.cells.size())) {
            bad = true;
            return nullptr;
        }
        return &b.cells[size_t(i)];
    }
    map::MapCell* AdvCell(uint32_t p) { return Cell(Valid(p) ? p : 0); }
    int64_t Flat(uint32_t p) const { return (int64_t(PointZ(p)) * H() + PointY(p)) * W() + PointX(p); }
    uint16_t Vision(uint32_t p) {  // getMapExtra
        const int64_t i = Flat(p);
        const std::vector<uint8_t>& v = sw.body->tileVision;
        if (i < 0 || 2 * i + 1 >= int64_t(v.size())) {
            bad = true;
            return 0;
        }
        return uint16_t(v[size_t(2 * i)] | v[size_t(2 * i + 1)] << 8);
    }
    PathCell* Record(SearchArray& s, uint32_t p) {  // searchArray::getCell(point, 0)
        const int64_t i = (int64_t(2 * PointZ(p)) * H() + PointY(p)) * W() + PointX(p);
        if (!s.allocated || i < 0 || i >= int64_t(s.cells.size())) {
            bad = true;
            return nullptr;
        }
        return &s.cells[size_t(i)];
    }
    // searchArray::getDangerValue GOG 0x42ed30: 0 without a danger map.
    int32_t Danger(const SearchArray& s, uint32_t p) {
        if (!s.dangerMap) return 0;
        const int64_t i = Flat(p);
        if (i < 0 || i >= int64_t(s.dangerMap->size())) {
            bad = true;
            return 0;
        }
        return (*s.dangerMap)[size_t(i)];
    }
    bool CannotEnter(int32_t type) {
        if (type < 0 || size_t(type) >= sw.types->size()) {
            bad = true;
            return false;
        }
        return mod::BlocksLanding(type, (*sw.types)[size_t(type)].cannotEnter) != 0;
    }
};

// unblockLith(hero, destination, bestDistance): the hero off its cell; on an entrance that is not an own town or a
// sanctuary the closest reached free neighbour (no entrance, no monster in sight, not in danger) becomes the
// destination.
bool UnblockLith(MoveWorld& w, HeroState& h, HeroDestination& best, int32_t& bestDistance) {
    SearchWorld& sw = *w.dest->sw;
    Map m{sw};
    const bool wasOnMap = h.isVisible != 0;
    if (RestoreCell(h, sw) != 0) return false;
    auto done = [&] { return !wasOnMap || ObscureCell(h, sw) == 0; };
    const map::MapCell* cell = m.Cell(MakePoint(h.x, h.y, h.z));
    if (!cell) return false;
    if (!(cell->flags & kEntrance)) return done();
    if (cell->objectType == kTownObject) {
        const std::vector<game::TownState>& towns = w.dest->game->towns;
        if (cell->setup >= towns.size()) return false;
        if (towns[cell->setup].owner == h.owner) return done();
    }
    if (cell->objectType == kSanctuary) return done();
    int32_t closest = 0;
    for (const Direction d : kDirections) {
        const uint32_t pt = MakePoint(h.x + d.dx, h.y + d.dy, h.z);
        if (!m.Valid(pt)) continue;
        const map::MapCell* c = m.Cell(pt);
        if (!c) return false;
        if (c->flags & kEntrance) continue;
        if (m.Vision(pt) & kMonsterVision) continue;
        const PathCell* rec = m.Record(*w.search, pt);
        if (!rec) return false;
        if (!(rec->flags & kCellReached)) continue;
        if (Sx10(best.point) >= 0 && closest <= int32_t(rec->cost)) continue;
        if (m.Danger(*w.search, pt) < 0) continue;
        if (m.bad) return false;
        closest = rec->cost;
        best.point = pt;
        best.isCritical = 0;
        bestDistance = 0;
    }
    return !m.bad && done();
}

constexpr int32_t kBoatObject = 8, kHutOfMagi = 0x25, kMagicSpring = 0x30, kMagicWell = 0x31, kCursedGround = 0x15;
constexpr int32_t kShipyard = 6, kCastleGate = 22;
constexpr uint32_t kInBoat = 0x40000;
constexpr uint16_t kCanBuildShip = 0x800;
constexpr int32_t kTeleportThresholds[6] = {1000, 150, 100, 75, 50, 25};  // g_constThresholds 0x660500
constexpr int16_t kSleepDay = 7;  // philAI::AI_HERO_MOVE_SLEEP_DAY

HeroState* HeroAt(map::NewMapGame& g, int id) {
    if (id < 0 || size_t(id) >= g.heroes.size()) return nullptr;
    return &g.heroes[size_t(id)];
}

game::TownState* TownAt(map::NewMapGame& g, int id) {
    if (id < 0 || size_t(id) >= g.towns.size()) return nullptr;
    return &g.towns[size_t(id)];
}

game::OwnerTowns OwnerTownsOf(const map::NewMapGame& g, int32_t owner) {
    game::OwnerTowns o;
    if (owner < 0 || owner >= map::kPlayerCount) return o;
    o.count = g.playerTowns[size_t(owner)].count;
    o.towns = g.playerTowns[size_t(owner)].towns.data();
    o.player = owner;
    return o;
}

// A refusal named in w.failedStep.
int Refuse(MoveWorld& w, const char* step) {
    if (!w.failedStep) w.failedStep = step;
    return kNotReproduced;
}

std::nullopt_t RefuseValue(MoveWorld& w, const char* step) {
    if (!w.failedStep) w.failedStep = step;
    return std::nullopt;
}

// The host's functions: kNotReproduced when unset.
template <class F, class... A>
int Call(const F& f, A&&... a) {
    if (!f) return kNotReproduced;
    return f(std::forward<A>(a)...);
}

// The town buildings of `includeUpgrades` (+0x158) or only built (+0x150): town::hasBuilding 0x4305a0.
bool HasBuilding(const game::TownState& t, int32_t b, bool includeUpgrades) {
    return ((includeUpgrades ? t.builtIncluded : t.built) & game::BuildingBit(b)) != 0;
}

// armyGroup::getCreatureTotal GOG 0x44ada0: the counts of the slots with a creature (wrapping).
int32_t CreatureTotal(const int32_t* types, const int32_t* counts) {
    int32_t total = 0;
    for (int i = 0; i < kAiArmySlots; ++i)
        if (types[i] != -1) total = Add(total, counts[i]);
    return total;
}

// armyGroup::getAIValue of 7 slots (through a hero copy). nullopt: a creature past the tables.
std::optional<int32_t> ArmyAiValue(const int32_t* types, const int32_t* counts, const combat::CombatContext& c) {
    HeroState army;
    std::memcpy(army.armyTypes, types, sizeof army.armyTypes);
    std::memcpy(army.armyCounts, counts, sizeof army.armyCounts);
    return HeroArmyAiValue(army, c);
}

// The heroes standing in cells, as getSpecialTerrain reads them.
std::vector<HeroUnder> HeroesUnder(const map::NewMapGame& g) {
    std::vector<HeroUnder> under(g.heroes.size());
    for (size_t i = 0; i < under.size(); ++i)
        under[i] = {g.heroes[i].isVisible, g.heroes[i].objectTypeUnder, g.heroes[i].objectBelowFlag};
    return under;
}

// hero::getSpecialSpellTerrain. nullopt: not reproduced.
std::optional<int32_t> MagicTerrain(MoveWorld& w, const HeroState& h) {
    const map::NewMapGame& g = *w.dest->game;
    return SpecialSpellTerrain(h, g.map.map.body, g.map.map.objects, HeroesUnder(g));
}

// hero::isFlying(0) and hero::canWalkOnWater(0): not in a boat, the spell's power set or the artifact worn (angel
// wings 72, boots of levitation 90).
bool IsFlying(const HeroState& h, const game::HeroTables& t) {
    return !(h.flags & kInBoat) && (h.flyPower != -1 || game::WearsArtifact(h, 72, t));
}
bool CanWalkOnWater(const HeroState& h, const game::HeroTables& t) {
    return !(h.flags & kInBoat) && (h.waterwalkPower != -1 || game::WearsArtifact(h, 90, t));
}

// hero::useSpell(cost): the mana less the cost, at least 0.
void UseSpell(HeroState& h, int32_t cost) {
    const int32_t left = int32_t(h.spellPoints) - cost;
    h.spellPoints = int16_t(left > 0 ? left : 0);
}

uint32_t HeroPoint(const HeroState& h) { return MakePoint(h.x, h.y, h.z); }
uint32_t TargetPoint(const HeroState& h) { return MakePoint(h.destX, h.destY, h.destZ); }

// checkGatePurchase(point): the castle gate (22) of a town at point bought when not built.
int CheckGatePurchase(MoveWorld& w, uint32_t point) {
    map::NewMapGame& g = *w.dest->game;
    const int32_t id = TownIdAt(g, PointX(point), PointY(point), PointZ(point));
    if (id < 0) return 0;
    game::TownState* t = TownAt(g, id);
    if (!t || !w.buy) return kNotReproduced;
    if (HasBuilding(*t, kCastleGate, true)) return 0;
    bool bought = false;
    const int r = BuyBuilding(g, id, kCastleGate, *w.buy, bought);
    if (w.playersChanged) w.playersChanged();
    return r;
}

// incrementHourGlass: the counter, faster with fewer heroes of the current player, at most 9.
void IncrementHourGlass(MoveWorld& w, int32_t heroCount) {
    int32_t c = ++w.hourGlass;
    if (heroCount == 1) {
        c += 2;
        w.hourGlass = c;
    } else if (heroCount == 2) {
        if (c != 1) w.hourGlass = ++c;
    } else if (heroCount == 3) {
        if (c == 3 || c == 6) w.hourGlass = ++c;
    }
    if (c > 9) w.hourGlass = 9;
}

map::PlayerState* CurrentPlayer(MoveWorld& w) {
    const int32_t p = w.dest->sw->currentPlayer;
    if (p < 0 || p >= map::kPlayerCount) return nullptr;
    return &w.dest->game->players[size_t(p)];
}

}  // namespace

int AiMarkDangerZones(MoveWorld& w, int hero, std::vector<int32_t>& dangerZones) {
    // not ported: checkDoMain GOG 0x5242d0 - the UI pump of the inlined markDangerZones (window messages, sound
    // polling), no game state
    map::NewMapGame& g = *w.dest->game;
    if (hero < 0 || size_t(hero) >= g.heroes.size()) return kNotReproduced;
    const HeroState& h = g.heroes[size_t(hero)];
    const AiEventWorld& ew = *w.dest->events;
    const combat::CombatContext& c = ew.artifacts->c;
    Map m{*w.dest->sw};
    for (int p = 0; p < map::kPlayerCount; ++p) {
        if (h.owner >= map::kPlayerCount) return kNotReproduced;
        if (h.owner >= 0 && g.map.header.U8(0x0d + size_t(p)) == g.map.header.U8(0x0d + size_t(h.owner))) continue;
        if (g.isDead[size_t(p)]) continue;
        const map::PlayerState& ps = g.players[size_t(p)];
        // heroes[k] unchecked: a hacked count reads the record's next fields (map::PlayerHeroAt); the loop marks
        // danger zones on the way, so an unknown slot is refused before the player's first hero.
        if (!map::PlayerHeroesReadable(p, ps.heroCount)) return kNotReproduced;
        for (int k = 0; k < ps.heroCount; ++k) {
            const std::optional<int32_t> slot = map::PlayerHeroAt(ps.heroes, p, k);
            if (!slot) return kNotReproduced;
            const int32_t id = *slot;
            if (id < 0 || size_t(id) >= g.heroes.size()) return kNotReproduced;
            HeroState& enemy = g.heroes[size_t(id)];
            AiArmy army;
            for (int i = 0; i < kAiArmySlots; ++i) {
                army.types[size_t(i)] = enemy.armyTypes[i];
                army.counts[size_t(i)] = enemy.armyCounts[i];
            }
            const std::optional<int32_t> value =
                combat::AiValueOfCombat(&h, &enemy, army, nullptr, std::nullopt, *ew.combat, c);
            if (!value) return kNotReproduced;
            if (*value >= 0) continue;
            const std::optional<int32_t> mobility = game::CalcMaxMovement(enemy, *w.dest->tables, *w.dest->heroWorld);
            if (!mobility) return kNotReproduced;
            const int32_t points = Add(*mobility, 300);
            SearchFlags flags;
            if (SeedPosition(*w.search, *w.dest->sw, id, MakePoint(enemy.x, enemy.y, enemy.z), MakePoint(-1, -1, -1),
                             points, uint8_t((enemy.flags >> kHeroFlagInBoatShift) & 1), 3, points, 0, flags) != 0)
                return kNotReproduced;
            const SearchArray& s = *w.search;
            for (size_t j = s.fresh.size(); j-- != 0;) {
                if (s.fresh[j] >= s.cells.size()) return kNotReproduced;
                const int64_t i = m.Flat(s.cells[s.fresh[j]].pos);
                if (i < 0 || i >= int64_t(dangerZones.size())) return kNotReproduced;
                int32_t& d = dangerZones[size_t(i)];
                d = *value >= kHopeless ? Add(d, *value) : kDanger;
            }
        }
    }
    return 0;
}

std::optional<int32_t> NetValueOfLocation(MoveWorld& w, const HeroState& h, HeroDestination& destination,
                                          const std::vector<int32_t>& strategicMap, PathCell* pathCell) {
    // Inlined here: advManager::getCell GOG 0x412bd0 (Map::AdvCell)
    // Inlined here: getMapExtra GOG 0x4f79b0 (Map::Vision)
    Map m{*w.dest->sw};
    uint32_t point = destination.point;
    const map::MapCell* cell = m.AdvCell(point);
    if (!cell) return std::nullopt;
    const int32_t type = cell->objectType;
    const bool cannotEnter = m.CannotEnter(type);
    if ((cell->flags & kEntrance) && cannotEnter && (m.Vision(point) & w.dest->sw->playerBit)) {
        point = pathCell->parent;
        destination.moveCost -= pathCell->cost;
        pathCell = m.Record(*w.search, point);
        if (!pathCell) return std::nullopt;
        destination.moveCost += pathCell->cost;
    }
    if (m.bad) return std::nullopt;
    const int64_t i = m.Flat(point);
    if (i < 0 || i >= int64_t(strategicMap.size())) return std::nullopt;
    int32_t value = Add(strategicMap[size_t(i)], pathCell->value);
    if (pathCell->danger <= kHopeless && value >= kVictoryValue) pathCell->danger = -2500000;
    if (value >= kHopeless) value = Add(value, pathCell->danger);
    if (!cannotEnter) {
        uint32_t monster = 0;
        const int found = FindAdjacentMonster(*w.dest->sw, destination.point, monster, destination.point);
        if (found < 0) return std::nullopt;
        if (found && !SamePoint(pathCell->guard, monster) && value >= kHopeless) {
            const std::optional<int32_t> v = AiValueOfEvent(h, monster, destination.moveCost, *w.dest->events);
            if (!v) return RefuseValue(w, "aiValueOfEvent");
            value = Add(value, *v);
        }
    }
    if (Sx10(destination.point) == h.destX && Sx10(destination.point >> 16) == h.destY &&
        PointZ(destination.point) == h.destZ) {
        const double f = double(float(value));
        value = Add(Ftol(value < 0 ? f / 1.5 : f * 1.5), 20);
        if (h.unk43) destination.isCritical = 1;
        return value;
    }
    const int32_t factor = w.dest->game->rng.Range(1, 25) + 75;
    if (value <= 0) return Ftol(100.0 / double(factor) * double(value));
    value = Mul(factor, value) / 100;
    return value < 1 ? 1 : value;
}

std::optional<int32_t> AiChooseDestination(MoveWorld& w, int hero, int32_t maxDistance, HeroDestination& bestPoint,
                                           int32_t& bestRawValue, bool allowSpells, bool exploreMode) {
    // Inlined here: NewfullMap::zCell GOG 0x408770 and game::getCell GOG 0x42ed80 (the map cell, also UnblockLith's)
    // Inlined here: type_obscuring_object::getLocation GOG 0x42ec70 (the record's own point)
    // Inlined here: type_point::type_point GOG 0x4192b0 (MakePoint), type_point::operator== GOG 0x42ec20
    // Inlined here: searchArray::getCell GOG 0x42ecc0 (the search record of a point)
    // Inlined here: game::getTown GOG 0x42ba30 (TownAt), type_point::isValid GOG 0x4b1330
    // Inlined here: advManager::getCell GOG 0x412bd0 (Map::AdvCell)
    // Inlined here: getMapExtra GOG 0x4f79b0 (Map::Vision)
    map::NewMapGame& g = *w.dest->game;
    if (hero < 0 || size_t(hero) >= g.heroes.size()) return std::nullopt;
    HeroState& h = g.heroes[size_t(hero)];
    SearchWorld& sw = *w.dest->sw;
    Map m{sw};
    std::vector<HeroDestination> destinations;
    const std::optional<int32_t> found =
        FindAllDestinations(*w.dest, *w.search, hero, destinations, maxDistance, false, allowSpells, exploreMode);
    if (!found) return RefuseValue(w, "findAllDestinations");
    int32_t rawValue = *found;
    const int64_t levelSize = int64_t(m.H()) * m.W();
    std::vector<int32_t> strategic(size_t((g.map.map.body.underground + 1) * levelSize), 0);
    // markStrategicMap.
    SearchArray local;
    const size_t count = destinations.size() < kShortLoop ? destinations.size() : kShortLoop;
    for (size_t i = 0; i < count; ++i) {
        const HeroDestination& pt = destinations[i];
        map::MapCell* cell = m.AdvCell(pt.point);
        if (!cell) return std::nullopt;
        const int32_t type = cell->objectType;
        if (!(m.Vision(pt.point) & sw.playerBit)) {
            const int64_t k = m.Flat(pt.point);
            if (m.bad || k < 0 || k >= int64_t(strategic.size())) return std::nullopt;
            strategic[size_t(k)] = Add(strategic[size_t(k)], pt.value);
            continue;
        }
        const uint16_t wasTrigger = cell->flags & kEntrance;
        const bool cannotEnter = m.CannotEnter(type);
        if (m.bad) return std::nullopt;
        if (cannotEnter) cell->flags &= uint16_t(~kEntrance);
        const int32_t x = PointX(pt.point), y = PointY(pt.point), z = PointZ(pt.point);
        local.x0 = x - 5 > 0 ? x - 5 : 0;
        local.y0 = y - 5 > 0 ? y - 5 : 0;
        local.x1 = x + 6 < m.W() ? x + 6 : m.W();
        local.y1 = y + 6 < m.H() ? y + 6 : m.H();
        SearchFlags flags;
        // host: animateBottomView - TAdventureMapWindow::animateBottomView GOG 0x402b90 (0) (the inlined markStrategicMap)
        if (w.dest->animateBottomView) w.dest->animateBottomView();
        const int seeded = SeedPosition(local, sw, hero, pt.point, MakePoint(-1, -1, -1), 500,
                                        uint8_t(cell->terrain == kWaterTerrain), 1, 59999, 0, flags);
        if (seeded != 0) {
            if (cannotEnter) cell->flags = uint16_t((cell->flags & ~kEntrance) | wasTrigger);
            return RefuseValue(w, "markStrategicMap");
        }
        int16_t nearby = 0;
        if (cannotEnter) {
            cell->flags = uint16_t((cell->flags & ~kEntrance) | wasTrigger);
            const int32_t topX = x - 1 > 0 ? x - 1 : 0, topY = y - 1 > 0 ? y - 1 : 0;
            const int32_t stopX = x + 2 < m.W() ? x + 2 : m.W(), stopY = y + 2 < m.H() ? y + 2 : m.H();
            for (int32_t px = topX; px < stopX; ++px)
                for (int32_t py = topY; py < stopY; ++py) {
                    const PathCell* near = m.Record(local, MakePoint(px, py, z));
                    if (!near) return std::nullopt;
                    if (int32_t(near->cost) > nearby) nearby = int16_t(near->cost);
                }
        }
        for (size_t j = local.fresh.size(); j-- != 0;) {
            if (local.fresh[j] >= local.cells.size()) return std::nullopt;
            const PathCell& v = local.cells[local.fresh[j]];
            const int32_t value = int32_t(v.cost) <= nearby
                                      ? pt.value
                                      : Mul(pt.value, 300) / (int32_t(v.cost) - nearby + 300);
            const int64_t k = int64_t(PointZ(v.pos)) * levelSize + int64_t(PointY(v.pos)) * m.W() + PointX(v.pos);
            if (k < 0 || k >= int64_t(strategic.size())) return std::nullopt;
            strategic[size_t(k)] = Add(strategic[size_t(k)], value);
        }
    }
    const uint32_t start = MakePoint(h.x, h.y, h.z);
    const int32_t nearbyCost = Mul(h.maxMovement, 21) / 100;
    int32_t bestDistance = 0x7fff;
    const int32_t localPlayer = w.dest->events->localPlayer;
    if (localPlayer < 0 || localPlayer >= map::kPlayerCount) return std::nullopt;
    const bool noTowns = g.playerTowns[size_t(localPlayer)].count == 0;
    bestPoint.isCritical = 0;
    if (Sx10(bestPoint.point) < 0) {
        bestPoint.isNearby = 0;
        if (rawValue < 0) {
            bestPoint.value = 0;
        } else {
            bestPoint.value = 1;
            if (!w.search->limitReached && !UnblockLith(w, h, bestPoint, bestDistance)) return RefuseValue(w, "unblockLith");
        }
    } else {
        bestDistance = bestPoint.moveCost;
        rawValue = bestRawValue;
        if (bestDistance > 100) rawValue = Mul(rawValue, 100) / bestDistance;
        const PathCell* bc = m.Record(*w.search, bestPoint.point);
        if (!bc) return std::nullopt;
        bestPoint.isNearby = uint8_t(SamePoint(bc->parent, start) || int32_t(bc->cost) <= nearbyCost);
        if (bc->order > bc->cost) bestPoint.isNearby = 0;
        if (rawValue < 0 || noTowns) bestPoint.isNearby = 0;
    }
    for (size_t i = 0; i < count; ++i) {
        HeroDestination point = destinations[i];
        if (bestPoint.value > 0 && point.value == 0) continue;
        PathCell* rec = m.Record(*w.search, point.point);
        if (!rec) return std::nullopt;
        uint8_t isNearby = 0;
        if (SamePoint(rec->parent, start)) {
            // The destination's own cell (the record's point, not the parent homm3-decomp's source names).
            const map::MapCell* lc = m.Cell(rec->pos);
            if (!lc) return std::nullopt;
            if (lc->flags & kEntrance) isNearby = 1;
        }
        if (int32_t(rec->cost) <= nearbyCost && point.moveCost <= nearbyCost) isNearby = 1;
        if (rec->order > rec->cost || noTowns) isNearby = 0;
        const std::optional<int32_t> candidateRaw = NetValueOfLocation(w, h, point, strategic, rec);
        if (!candidateRaw) return RefuseValue(w, "netValueOfLocation");
        int32_t value = *candidateRaw;
        if (*candidateRaw > 0) {
            if (point.moveCost > 100) value = Mul(*candidateRaw, 100) / point.moveCost;
            if (value < 1) value = 1;
        } else if (*candidateRaw < 0) {
            isNearby = 0;
        }
        // host: animateBottomView - TAdventureMapWindow::animateBottomView GOG 0x402b90 (0) for each candidate
        if (w.dest->animateBottomView) w.dest->animateBottomView();
        if (point.value == 0 && value <= rawValue) continue;
        if (!point.isCritical && ((bestPoint.value == 0 && point.value == 0) || (bestPoint.value > 0 && point.value > 0))) {
            if (!bestPoint.isNearby) {
                if (!isNearby && value <= rawValue) continue;
            } else {
                if (!isNearby) continue;
                if (bestDistance < int32_t(rec->cost)) continue;
                if (bestDistance == int32_t(rec->cost) && value <= rawValue) continue;
            }
        }
        bestPoint = point;
        bestDistance = rec->cost;
        bestRawValue = *candidateRaw;
        bestPoint.isNearby = isNearby;
        rawValue = value;
        if (bestPoint.isCritical) break;
    }
    bestDistance = bestDistance > h.movement ? bestDistance - h.movement : 0;
    h.destX = Sx10(bestPoint.point);
    h.destY = Sx10(bestPoint.point >> 16);
    h.destZ = int16_t(PointZ(bestPoint.point));
    h.unk43 = bestPoint.isCritical;
    h.unk41 = int16_t(bestDistance);
    return rawValue;
}

namespace {

constexpr int32_t kHeroObject = 34;

// The boat cells of the player's towns and shipyards (clearShipyards with mark false; markShipyards' shipyards).
// A town without a boat cell (0xff) is skipped.
int FlagShipyardCells(MoveWorld& w, int32_t player, bool mark, bool towns) {
    map::NewMapGame& g = *w.dest->game;
    Map m{*w.dest->sw};
    if (towns) {
        const map::PlayerTowns& pt = g.playerTowns[size_t(player)];
        // townIds[i] unchecked (map::PlayerTownAt); the loop changes cells: an unknown slot is refused first.
        if (!map::PlayerTownsReadable(player, pt.count)) return kNotReproduced;
        for (int i = 0; i < pt.count; ++i) {
            const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, player, i);
            if (!slot) return kNotReproduced;
            game::TownState* t = TownAt(g, *slot);
            if (!t) return kNotReproduced;
            if (t->boatX == 0xff || t->boatY == 0xff) continue;
            map::MapCell* c = m.Cell(MakePoint(t->boatX, t->boatY, t->z));
            if (!c) return kNotReproduced;
            c->flags &= uint16_t(~kCanBuildShip);
        }
    }
    for (const uint32_t sp : g.players[size_t(player)].shipyards) {
        const map::MapCell* yard = m.Cell(sp);
        if (!yard) return kNotReproduced;
        if ((yard->setup & 0xff00) == 0xff00) continue;
        map::MapCell* c = m.Cell(MakePoint(int32_t((yard->setup >> 8) & 0xff), int32_t((yard->setup >> 16) & 0xff),
                                           PointZ(sp)));
        if (!c) return kNotReproduced;
        c->flags = uint16_t(mark ? c->flags | kCanBuildShip : c->flags & ~kCanBuildShip);
    }
    return 0;
}

// markShipyards: with 10 wood and 1000 gold, each town's boat cell is buildable when its shipyard is built, or can be
// built with its cost plus the boat's paid; the shipyards' boat cells are.
int MarkShipyards(MoveWorld& w, int32_t player) {
    map::NewMapGame& g = *w.dest->game;
    map::PlayerState& p = g.players[size_t(player)];
    if (p.resources[kWood] < 10 || p.resources[kGold] < 1000) return 0;
    if (!w.buy || !w.buy->own || !w.buy->costs) return kNotReproduced;
    const game::TownConstants& tc = *w.buy->own->townConstants;
    Map m{*w.dest->sw};
    const map::PlayerTowns& pt = g.playerTowns[size_t(player)];
    // townIds[i] unchecked (map::PlayerTownAt); the loop changes cells: an unknown slot is refused first.
    if (!map::PlayerTownsReadable(player, pt.count)) return kNotReproduced;
    for (int i = 0; i < pt.count; ++i) {
        const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, player, i);
        if (!slot) return kNotReproduced;
        game::TownState* t = TownAt(g, *slot);
        if (!t) return kNotReproduced;
        if (t->boatX == 0xff) continue;
        map::MapCell* c = m.Cell(MakePoint(t->boatX, t->boatY, t->z));
        if (!c) return kNotReproduced;
        bool can = false;
        if (HasBuilding(*t, kShipyard, true)) {
            can = true;
        } else {
            const std::optional<bool> cb =
                game::CanBuild(*t, kShipyard, g.towns, tc, uint8_t(g.tutorial), OwnerTownsOf(g, t->owner));
            if (!cb) return kNotReproduced;
            if (*cb) {
                can = true;
                std::optional<game::ResourceCost> cost = game::BuildCost(*t, kShipyard, *w.buy->costs, &tc);
                if (!cost) return kNotReproduced;
                cost->r[kWood] += 10;
                cost->r[kGold] += 1000;
                for (int k = 0; k < kAiResourceCount; ++k)
                    if (p.resources[size_t(k)] < cost->r[k]) can = false;
            }
        }
        c->flags = uint16_t((c->flags & ~kCanBuildShip) | (can ? kCanBuildShip : 0));
    }
    return FlagShipyardCells(w, player, true, false);
}

}  // namespace

// NewmapCell::getMapObject and cellIsTrigger: a hero's or boat's cell answers with what it covers. nullopt: a hero or
// boat past the lists.
std::optional<int32_t> CellMapObject(const map::NewMapGame& g, const map::MapCell& c) {
    if (c.objectType == kHeroObject) {
        if (c.setup >= g.heroes.size()) return std::nullopt;
        const HeroState& h = g.heroes[c.setup];
        return h.isVisible ? h.objectTypeUnder : 0;
    }
    if (c.objectType == kBoatObject) {
        const std::vector<map::Boat>& boats = g.map.map.objects.boats;
        if (c.setup >= boats.size()) return std::nullopt;
        return boats[c.setup].obscuring ? boats[c.setup].cellObjectType : 0;
    }
    return c.objectType;
}
std::optional<bool> CellIsTrigger(const map::NewMapGame& g, const map::MapCell& c) {
    if (c.objectType == kHeroObject) {
        if (c.setup >= g.heroes.size()) return std::nullopt;
        const HeroState& h = g.heroes[c.setup];
        return h.isVisible != 0 && h.objectBelowFlag != 0;
    }
    if (c.objectType == kBoatObject) {
        const std::vector<map::Boat>& boats = g.map.map.objects.boats;
        if (c.setup >= boats.size()) return std::nullopt;
        return boats[c.setup].obscuring != 0 && boats[c.setup].cellEntrance != 0;
    }
    return (c.flags & kEntrance) != 0;
}


int AiBuildShip(MoveWorld& w, int hero, int32_t x, int32_t y, int32_t z) {
    // Inlined here: hero::belongsToHuman GOG 0x4d9050 (owner >= 0 and the owner's human flag)
    map::NewMapGame& g = *w.dest->game;
    const HeroState* h = HeroAt(g, hero);
    if (!h || h->owner >= map::kPlayerCount) return kNotReproduced;
    if (h->owner >= 0 && g.players[size_t(h->owner)].human && !w.goSolo) return 0;
    if (h->owner < 0) return kNotReproduced;
    const int32_t owner = h->owner;
    map::PlayerState& p = g.players[size_t(owner)];
    const map::PlayerTowns& pt = g.playerTowns[size_t(owner)];
    int yard = -1;
    for (int i = 0; i < pt.count; ++i) {
        const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, owner, i);
        if (!slot) return kNotReproduced;
        const game::TownState* t = TownAt(g, *slot);
        if (!t) return kNotReproduced;
        if (t->boatX == x && t->boatY == y && t->z == z) {
            yard = *slot;
            break;
        }
    }
    if (yard >= 0) {
        if (!HasBuilding(g.towns[size_t(yard)], kShipyard, true)) {
            if (!w.buy) return kNotReproduced;
            bool bought = false;
            const int r = BuyBuilding(g, yard, kShipyard, *w.buy, bought);
            if (w.playersChanged) w.playersChanged();
            if (r != 0) return kNotReproduced;
            if (!bought) return 0;
        }
    } else {
        Map m{*w.dest->sw};
        bool found = false;
        for (const uint32_t sp : p.shipyards) {
            if (PointZ(sp) != z) continue;
            const map::MapCell* c = m.Cell(sp);
            if (!c) return kNotReproduced;
            if (int32_t((c->setup >> 8) & 0xff) == x && int32_t((c->setup >> 16) & 0xff) == y) {
                found = true;
                break;
            }
        }
        if (!found) return 0;
    }
    if (p.resources[kWood] < 10 || p.resources[kGold] < 1000) return 0;
    int32_t id = -1;
    if (CreateBoat(g, x, y, z, owner, false, 1, *w.buy->own, id) != 0) return kNotReproduced;
    if (id == -1) return 0;
    p.resources[kGold] -= 1000;
    p.resources[kWood] -= 10;
    if (w.playersChanged) w.playersChanged();
    return 0;
}

int BuildAiPath(MoveWorld& w, int hero, std::vector<PathCell>& path, HeroDestination& destination) {
    HeroState* h = HeroAt(*w.dest->game, hero);
    if (!h) return kNotReproduced;
    path.clear();
    SearchArray& s = *w.search;
    if (BuildPath(s, *w.dest->sw, *h, 99999) == kNotReproduced) return kNotReproduced;
    if (s.path.empty()) {
        h->movement = 0;
        return 0;
    }
    for (size_t i = s.path.size(); i-- != 0;) {
        if (s.path[i] >= s.cells.size()) return kNotReproduced;
        const PathCell& c = s.cells[s.path[i]];
        if ((c.flags & kCellFly) &&
            (std::abs(PointX(c.pos) - PointX(c.parent)) > 1 || std::abs(PointY(c.pos) - PointY(c.parent)) > 1 ||
             ((c.pos ^ c.parent) >> 16 & 0x3c00) != 0)) {
            destination.point = (destination.point & ~kPointMask) | (c.parent & kPointMask);
            h->destX = PointX(c.parent);
            h->destY = PointY(c.parent);
            h->destZ = int16_t(PointZ(c.parent));
            return 0;
        }
        path.push_back(c);
    }
    return 0;
}

int CheckMoveSpell(MoveWorld& w, int hero, const std::vector<PathCell>& path, int32_t step, int32_t spell,
                   bool alreadyActive, bool& ok) {
    ok = false;
    HeroState* h = HeroAt(*w.dest->game, hero);
    if (!h || step < 0) return kNotReproduced;
    size_t i = size_t(step);
    while (i < path.size() && !(path[i].flags & kCellGoesOn)) ++i;
    if (i == path.size()) {
        if (step == 0) h->movement = 0;
        return 0;
    }
    int32_t cost = path[i].cost;
    if (step > 0) cost -= path[size_t(step) - 1].cost;
    if (h->movement < cost) {
        if (step == 0) h->movement = 0;
        return 0;
    }
    if (!alreadyActive) {
        if (Call(w.host->stopCursor, true) != 0) return kNotReproduced;
        if (Call(w.host->castSpell, spell) != 0) return kNotReproduced;
    }
    ok = true;
    return 0;
}

int AttemptTeleport(MoveWorld& w, int hero, const std::vector<PathCell>& path, int32_t step, bool& done) {
    done = false;
    map::NewMapGame& g = *w.dest->game;
    HeroState* hp = HeroAt(g, hero);
    if (!hp || step < 0 || size_t(step) >= path.size()) return kNotReproduced;
    HeroState& h = *hp;
    const game::HeroTables& tables = *w.dest->tables;
    Map m{*w.dest->sw};
    if (!(path[size_t(step)].flags & kCellParentStops)) return 0;
    if (!h.availableSpells[kSpellDimensionDoor]) return 0;
    const std::optional<int32_t> special =
        SpecialTerrainObjectType(h, g.map.map.body, g.map.map.objects, HeroesUnder(g));
    if (!special) return kNotReproduced;
    if (*special == kCursedGround) return 0;
    std::optional<int32_t> terrain = MagicTerrain(w, h);
    if (!terrain) return kNotReproduced;
    const std::optional<int32_t> manaCost = SpellCost(h, kSpellDimensionDoor, nullptr, *terrain, tables);
    if (!manaCost) return kNotReproduced;
    if (*manaCost + 20 > h.spellPoints) return 0;
    terrain = MagicTerrain(w, h);
    if (!terrain) return kNotReproduced;
    const std::optional<int32_t> mastery = SpellExpertise(h, kSpellDimensionDoor, *terrain, tables);
    if (!mastery || !tables.spells || tables.spells->size() <= size_t(kSpellDimensionDoor)) return kNotReproduced;
    // effect[mastery] unchecked: a mastery past expert reads the record on (game::SpellEffectAt).
    const std::optional<int32_t> perDay = game::SpellEffectAt(*tables.spells, kSpellDimensionDoor, *mastery);
    if (!perDay) return kNotReproduced;
    if (h.dimDoorCastCount >= *perDay) {
        if (path[size_t(step)].flags & kCellDoor) {
            if (step == 0) h.movement = 0;
            done = true;
        }
        return 0;
    }
    int32_t casts = (int32_t(h.spellPoints) - 20) / *manaCost;
    const map::MapCell* targetCell = m.Cell(TargetPoint(h));
    if (!targetCell) return kNotReproduced;
    const bool atManaSource = targetCell->objectType == kMagicWell || targetCell->objectType == kMagicSpring;
    if (casts > 6) casts = 6;
    if (casts < 1) return kNotReproduced;
    int32_t threshold = Mul(kTeleportThresholds[casts - 1], h.maxMovement) / 100;
    if (atManaSource && casts > 1) threshold = 200;
    const uint32_t inBoat = (h.flags >> 18) & 1;
    int32_t pathIndex = step - 1, destination = -1, bestSavings = 0;
    uint32_t start = HeroPoint(h);
    for (;;) {
        bool willTeleport = false;
        const int32_t startCost = pathIndex < 0 ? 200 : int32_t(path[size_t(pathIndex)].cost) + 200;
        int32_t savings = 0, candidate = -1;
        for (size_t i = size_t(pathIndex + 1); i < path.size(); ++i) {
            const PathCell& c = path[i];
            if (c.flags & kCellDoor) willTeleport = true;
            if (!(c.flags & kCellGoesOn)) continue;
            if (std::abs(PointX(c.pos) - PointX(start)) > 9) continue;
            if (std::abs(PointY(c.pos) - PointY(start)) > 8) continue;
            if (((c.pos ^ start) >> 16 & 0x3c00) != 0) continue;
            const map::MapCell* cell = m.Cell(c.pos);
            if (!cell) return kNotReproduced;
            if (cell->flags & kEntrance) continue;
            if (((c.flags >> 2) & 1) != inBoat) continue;
            savings = int32_t(c.cost) - startCost;
            if (atManaSource && savings > 0 && i + 2 == path.size())
                willTeleport = true;
            else if (!willTeleport && savings < threshold)
                continue;
            candidate = int32_t(i);
        }
        if (pathIndex < step && candidate < 0) return 0;
        if (destination < 0 || savings > bestSavings) {
            if (pathIndex >= step) return 0;
            bestSavings = savings;
            destination = candidate;
        }
        bool again = false;
        for (++pathIndex; pathIndex < destination; ++pathIndex) {
            const PathCell& c = path[size_t(pathIndex)];
            if (!(c.flags & kCellGoesOn) || (c.flags & kCellDoor)) break;
            if (((c.pos ^ start) >> 16 & 0x3c00) == 0 && ((c.flags >> 2) & 1) == inBoat) {
                start = c.pos;
                again = true;
                break;
            }
        }
        if (!again) break;
    }
    if (Call(w.host->teleportTo, hero, path[size_t(destination)].pos, 0, 0, 1, 0) != 0) return kNotReproduced;
    UseSpell(h, *manaCost);
    ++h.dimDoorCastCount;
    done = true;
    return 0;
}

int AttemptStep(MoveWorld& w, int hero, const PathCell& pc, bool standEnd, bool firstStep, bool& goOn) {
    goOn = false;
    map::NewMapGame& g = *w.dest->game;
    HeroState* hp = HeroAt(g, hero);
    if (!hp) return kNotReproduced;
    HeroState& h = *hp;
    // considerHidingMouse (inlined, GOG 0x42fc5f..0x42fcaa): a visible pointer is hidden, under a complete draw, when
    // the step is shown (getMoveShowIt with the cell's direction).
    if (w.pointerVisible && w.pointerVisible()) {
        if (!w.context) return kNotReproduced;
        const std::optional<bool> shown = GetMoveShowIt(*w.context, h, int32_t((pc.flags >> 12) & 0xf));
        if (!shown) return kNotReproduced;
        if (*shown) {
            int32_t& draw = w.context->adv->completeDrawEnabled;
            const int32_t saved = draw;
            draw = 1;
            if (w.hidePointer) w.hidePointer();
            draw = saved;
        }
    }
    Map m{*w.dest->sw};
    uint32_t trigger = pc.pos;
    map::MapCell* cell = m.Cell(trigger);
    if (!cell) return kNotReproduced;
    if ((pc.flags & kCellBoat) && !(h.flags & kInBoat) && !(cell->objectType == kBoatObject && (cell->flags & kEntrance))) {
        if (Call(w.host->stopCursor, true) != 0) return kNotReproduced;
        const std::optional<bool> summon = CanSummonBoat(h, g.map.map.body, g.map.map.objects, HeroesUnder(g),
                                                         *w.dest->tables, w.dest->events->localPlayer);
        if (!summon) return Refuse(w, "canSummonBoat");
        if (*summon) {
            if (firstStep && Call(w.host->castSpell, kSpellSummonBoat) != 0) return kNotReproduced;
            return 0;
        }
        if ((cell->flags & kCanBuildShip) && AiBuildShip(w, hero, PointX(trigger), PointY(trigger), PointZ(trigger)) != 0)
            return kNotReproduced;
    }
    const int32_t savedX = h.destX, savedY = h.destY;
    const int16_t savedZ = h.destZ;
    const bool retargeted = (pc.flags & kCellFly) && (pc.flags & kCellGoesOn) && (cell->flags & kEntrance);
    if (retargeted) {
        h.destX = PointX(trigger);
        h.destY = PointY(trigger);
        h.destZ = int16_t(PointZ(trigger));
    }
    int32_t noMove = 0, foughtBattle = 0;
    map::MapCell* eventCell = nullptr;
    if (Call(w.host->moveHero, int32_t((pc.flags >> 12) & 0xf), standEnd, trigger, noMove, true, foughtBattle,
             eventCell) != 0)
        return kNotReproduced;
    if (retargeted) {
        h.destX = savedX;
        h.destY = savedY;
        h.destZ = savedZ;
    }
    if (h.owner != w.dest->events->localPlayer) return 0;
    if (!eventCell) {
        if (noMove)
            h.movement = 0;
        else
            goOn = foughtBattle == 0;
        return 0;
    }
    if (Call(w.host->doAiEvent, eventCell, hero, trigger) != 0) return kNotReproduced;
    const map::PlayerState* cur = CurrentPlayer(w);
    if (!cur) return kNotReproduced;
    if (cur->currentHero == -1) return 0;
    const std::optional<int32_t> object = CellMapObject(g, *eventCell);
    if (!object) return kNotReproduced;
    if (*object == kHutOfMagi) {
        const std::optional<bool> trig = CellIsTrigger(g, *eventCell);
        if (!trig) return kNotReproduced;
        if (*trig) {
            if (h.owner < 0 || h.owner >= map::kPlayerCount || !w.ai) return kNotReproduced;
            (*w.ai)[size_t(h.owner)].magusHutValue = 0;
            if (w.playersChanged) w.playersChanged();
        }
    }
    const std::optional<int32_t> terrain = MagicTerrain(w, h);
    if (!terrain) return kNotReproduced;
    if (!AiSetHeroBonuses(h, *terrain, *w.dest->events->combat, w.dest->events->artifacts->c))
        return Refuse(w, "aiSetHeroBonuses");
    return 0;
}

int AiAttemptMove(MoveWorld& w, int hero, HeroDestination& bestPoint, int32_t& bestRawValue, bool exploreMode) {
    // Inlined here: NewfullMap::zCell GOG 0x408770 (the start-at-trigger cell)
    // Inlined here: type_point::type_point GOG 0x4192b0 (HeroPoint / MakePoint)
    // Inlined here: game::getTown GOG 0x42ba30 (CheckGatePurchase's TownAt)
    map::NewMapGame& g = *w.dest->game;
    HeroState* hp = HeroAt(g, hero);
    const int32_t current = w.dest->sw->currentPlayer;
    if (!hp || current < 0 || current >= map::kPlayerCount) return kNotReproduced;
    HeroState& h = *hp;
    const uint32_t guess = w.dest->events->players[size_t(current)].puzzleGuess;
    if (SamePoint(guess, HeroPoint(h)) && SamePoint(HeroPoint(h), TargetPoint(h))) {
        if (h.movement == h.maxMovement) return Call(w.host->processSearch, int32_t(h.x), int32_t(h.y), int32_t(h.z));
        h.movement = 0;
        return 0;
    }
    std::vector<PathCell> path;
    if (BuildAiPath(w, hero, path, bestPoint) != 0) return Refuse(w, "buildPath");
    if (path.empty()) {
        h.movement = 0;
        return 0;
    }
    if (path[0].flags & kCellSeedTrigger) {
        if (Call(w.host->mobilize, 0, false, true) != 0) return kNotReproduced;
        Map m{*w.dest->sw};
        map::MapCell* cell = m.Cell(HeroPoint(h));
        if (!cell) return kNotReproduced;
        return Call(w.host->doAiEvent, cell, hero, HeroPoint(h));
    }
    const size_t last = path.size() - 1 < 7 ? path.size() - 1 : 7;
    int32_t maxDistance = h.movement < int32_t(path[last].cost) ? h.movement : int32_t(path[last].cost);
    if (maxDistance < 350) maxDistance = 350;
    bool firstStep = true, standEnd = false;
    int32_t totalCost = 0;
    for (int32_t step = 0; size_t(step) < path.size(); ++step) {
        const uint32_t flags = path[size_t(step)].flags;
        if (flags & kCellTownGate) {
            if (CheckGatePurchase(w, HeroPoint(h)) != 0 || CheckGatePurchase(w, path[size_t(step)].pos) != 0)
                return kNotReproduced;
            h.movement = h.movement - 100 > 0 ? h.movement - 100 : 0;
            return Call(w.host->teleportTo, hero, path[size_t(step)].pos, 0, 0, 1, 0);
        }
        if ((flags & kCellTownPortal) && step == 0) {
            if (Call(w.host->teleportTo, hero, path[0].pos, 0, 0, 1, 0) != 0) return kNotReproduced;
            std::optional<int32_t> terrain = MagicTerrain(w, h);
            if (!terrain) return kNotReproduced;
            const std::optional<int32_t> cost = SpellCost(h, kSpellTownPortal, nullptr, *terrain, *w.dest->tables);
            if (!cost) return kNotReproduced;
            UseSpell(h, *cost);
            terrain = MagicTerrain(w, h);
            if (!terrain) return kNotReproduced;
            const std::optional<int32_t> level = SpellExpertise(h, kSpellTownPortal, *terrain, *w.dest->tables);
            if (!level) return kNotReproduced;
            h.movement -= *level == 3 ? 200 : 300;
            if (h.movement < 0) h.movement = 0;
            return 0;
        }
        bool done = false;
        if (AttemptTeleport(w, hero, path, step, done) != 0) return kNotReproduced;
        if (done) return 0;
        bool ok = true;
        // SoD_SP's AICheats (LoHook 0x43020e): a fly step of a hero without Fly but with Water Walk is checked as a
        // water walk (Water Walk not cast yet) or ends the move (already cast).
        const int flyStep = (flags & kCellFly) ? mod::AiCheatsFlyStep(IsFlying(h, *w.dest->tables), h.learnedSpells[kFly],
                                                                      h.availableSpells[kFly], h.learnedSpells[kWaterWalk],
                                                                      h.availableSpells[kWaterWalk], h.waterwalkPower)
                                               : 0;
        if (flyStep == 2) return 0;
        if ((flags & kCellFly) && flyStep == 0 &&
            CheckMoveSpell(w, hero, path, step, kSpellFly, IsFlying(h, *w.dest->tables), ok) != 0)
            return kNotReproduced;
        if (!ok) return 0;
        if (((flags & kCellWaterWalk) || flyStep == 1) &&
            CheckMoveSpell(w, hero, path, step, kSpellWaterWalk,
                           IsFlying(h, *w.dest->tables) || CanWalkOnWater(h, *w.dest->tables), ok) != 0)
            return kNotReproduced;
        if (!ok) return 0;
        if (size_t(step) + 1 >= path.size() || int32_t(path[size_t(step) + 1].cost) - totalCost > h.movement)
            standEnd = true;
        bool goOn = false;
        if (AttemptStep(w, hero, path[size_t(step)], standEnd, firstStep, goOn) != 0) return kNotReproduced;
        if (!goOn || standEnd) return 0;
        firstStep = false;
        bestPoint.moveCost -= int32_t(path[size_t(step)].cost) - totalCost;
        if (bestPoint.moveCost < 0) bestPoint.moveCost = 0;
        totalCost = path[size_t(step)].cost;
        if ((path[size_t(step)].flags & kCellGoesOn) && h.movement >= 100 && !bestPoint.isCritical) {
            const uint32_t before = bestPoint.point;
            if (!AiChooseDestination(w, hero, maxDistance, bestPoint, bestRawValue, false, exploreMode))
                return Refuse(w, "aiChooseDestination");
            if (!SamePoint(before, bestPoint.point)) {
                if (BuildAiPath(w, hero, path, bestPoint) != 0) return Refuse(w, "buildPath");
                totalCost = 0;
                firstStep = true;
                step = -1;
            }
        }
    }
    return 0;
}

int AiMoveHeroToDestination(MoveWorld& w, int hero, bool isLastHero, bool& exploreMode) {
    // Inlined here: getMapExtra GOG 0x4f79b0 (the vision bits of a cell)
    map::NewMapGame& g = *w.dest->game;
    HeroState* hp = HeroAt(g, hero);
    map::PlayerState* cur = CurrentPlayer(w);
    if (!hp || !cur) return kNotReproduced;
    HeroState& h = *hp;
    Map m{*w.dest->sw};
    int32_t maximumDistance = 32000;
    if (h.destX < 0) h.unk43 = 0;
    HeroDestination destination;
    // `OR word [EBP-0x28]` with the x field (x -1): y and z are the previous inner moveHero's (MoveWorld::lastDestinationPoint).
    destination.point = w.lastDestinationPoint | kPointXMask;
    struct KeepSlot {  // the slot as this call leaves it, on every return
        uint32_t& to;
        const HeroDestination& d;
        ~KeepSlot() { to = d.point; }
    } keepSlot{w.lastDestinationPoint, destination};
    destination.isNearby = 0;
    int32_t rawValue = 0;
    int32_t maxDistance = 1000;
    if (h.destX >= 0) {
        const int32_t d = Add(Add(int32_t(uint16_t(h.unk41)), h.movement), 200);
        maxDistance = d < 1000 ? 1000 : d;
    }
    if (isLastHero) maxDistance = 32000;
    if (h.patrolX != 0xff) {
        maximumDistance = 200 * (std::abs(int32_t(h.y) - int32_t(h.patrolY)) +
                                 std::abs(int32_t(h.x) - int32_t(h.patrolX)) + h.patrolRadius);
        if (maximumDistance < maxDistance) maxDistance = maximumDistance;
    }
    int32_t rv = 0;
    for (int attempt = 0; attempt < 5; ++attempt) {
        const std::optional<int32_t> r =
            AiChooseDestination(w, hero, maxDistance, destination, rawValue, true, exploreMode);
        if (!r) return Refuse(w, "aiChooseDestination");
        rv = *r;
        if (!((PointX(destination.point) < 0 || (rv < 0 && !destination.isCritical)) && w.search->limitReached &&
              maxDistance < maximumDistance))
            break;
        maxDistance = maxDistance * 2 < maximumDistance ? maxDistance * 2 : maximumDistance;
    }
    if (h.maxMovement == h.movement) IncrementHourGlass(w, cur->heroCount);
    if (PointX(destination.point) < 0) {
        h.isSleeping = 1;
        h.destX = -1;
        h.destY = -1;
        return 0;
    }
    const uint32_t original = destination.point;
    const uint8_t bit = w.dest->sw->playerBit;
    const bool unvisited = !(m.Vision(original) & bit);
    if (m.bad) return kNotReproduced;
    if (TownIdAt(g, h.x, h.y, h.z) != -1 && rv < 75 && g.date.day == kSleepDay) {
        h.isSleeping = 1;
        return 0;
    }
    w.aiHeroMoveActive = 1;
    if (AiAttemptMove(w, hero, destination, rawValue, exploreMode) != 0) return kNotReproduced;
    if (unvisited && exploreMode && (m.Vision(original) & bit)) {
        // Inlined here: type_AI_player::resetMagusHutValue GOG 0x429ab0 (g_aiPlayers[g_netLocalGamePos])
        const int32_t local = w.dest->events->localPlayer;
        if (m.bad || !w.ai || local < 0 || local >= map::kPlayerCount) return kNotReproduced;
        AiPlayerState& ai = (*w.ai)[size_t(local)];
        const std::optional<int32_t> v = FindMagusHutValue(ai.team, false, g);
        if (!v) return kNotReproduced;
        ai.magusHutValue = *v;
        if (w.playersChanged) w.playersChanged();
        exploreMode = false;
        // heroes[k] unchecked (map::PlayerHeroAt); the loop wakes the heroes: an unknown slot is refused first.
        const int32_t curIndex = w.dest->sw->currentPlayer;
        if (!map::PlayerHeroesReadable(curIndex, cur->heroCount)) return kNotReproduced;
        for (int k = 0; k < cur->heroCount; ++k) {
            const std::optional<int32_t> slot = map::PlayerHeroAt(cur->heroes, curIndex, k);
            HeroState* o = slot ? HeroAt(g, *slot) : nullptr;
            if (!o) return kNotReproduced;
            o->isSleeping = 0;
        }
    }
    return 0;
}

int AiMoveHero(MoveWorld& w, int hero, std::vector<int32_t>& dangerZones, bool isLastHero, bool& exploreMode) {
    // Inlined here: NewfullMap::zCell GOG 0x408770 and game::getCell GOG 0x42ed80 (markShipyards / clearShipyards:
    // MarkShipyards, FlagShipyardCells)
    // Inlined here: armyGroup::getAIValue GOG 0x44ac80 (ArmyAiValue)
    // Inlined here: town::getArmy GOG 0x5c1460 (the garrison hero's army)
    map::NewMapGame& g = *w.dest->game;
    HeroState* hp = HeroAt(g, hero);
    if (!hp) return kNotReproduced;
    HeroState& h = *hp;
    const bool pointerWasVisible = w.pointerVisible && w.pointerVisible();  // mouseManager::isVis, first
    const int32_t owner = h.owner;  // the player's record is taken here
    {
        const int32_t town = TownIdAt(g, h.x, h.y, h.z);
        if (town >= 0 && (!w.visit || AiEnterTown(*w.visit, hero, town) != 0)) return kNotReproduced;
    }
    if (h.patrolX != 0xff && h.patrolRadius == 0) {
        h.movement = 0;
        return 0;
    }
    if (w.GameOver()) return 0;
    w.aiHeroMoveActive = 0;
    // host: animateBottomView - TAdventureMapWindow::animateBottomView GOG 0x402b90 (0)
    if (w.dest->animateBottomView) w.dest->animateBottomView();
    if (h.movement > 0) {
        if (w.context) {  // g_completeDrawEnabled: no blackout (and no network play) and the hero seen by the local team
            int32_t draw = 0;
            if (!w.context->adv->blackoutComputer) {
                const std::optional<bool> seen = SeenAround(*w.context, h.x, h.y, h.z);
                if (!seen) return kNotReproduced;
                draw = *seen ? ShownAt(*w.context, h.x, h.y, h.z) : 0;
            }
            w.context->adv->completeDrawEnabled = draw;
        }
        map::PlayerState* cur = CurrentPlayer(w);
        if (!cur || owner < 0 || owner >= map::kPlayerCount) return kNotReproduced;
        if (cur->currentHero != -1 && cur->currentHero == hero) {
            isLastHero = false;
            if (w.dangerUninitialized && !w.zeroUninitializedDanger) return Refuse(w, "the danger map");  // the searches would read new[]'s memory
        } else {
            if (Call(w.host->demobilize, false, true) != 0) return kNotReproduced;
            if (Call(w.host->setHeroContext, h.id, 1, false, true) != 0) return kNotReproduced;
            const SearchWorld& sw = *w.dest->sw;
            if (dangerZones.size() != size_t(g.map.map.body.underground + 1) * size_t(sw.mapWidth) * size_t(sw.mapHeight))
                return kNotReproduced;
            std::fill(dangerZones.begin(), dangerZones.end(), 0);
            w.dangerUninitialized = false;
            if ((g.difficulty > 0 || IsHumanAlly(g, w.dest->events->localPlayer)) &&
                AiMarkDangerZones(w, hero, dangerZones) != 0)
                return Refuse(w, "aiMarkDangerZones");
        }
        if (MarkShipyards(w, owner) != 0) return kNotReproduced;
        w.search->dangerMap = &dangerZones;
        const int r = AiMoveHeroToDestination(w, hero, isLastHero, exploreMode);
        w.search->dangerMap = nullptr;
        if (r != 0) return kNotReproduced;
        if (FlagShipyardCells(w, owner, false, true) != 0) return kNotReproduced;
    }
    if (h.owner >= 0 && (h.movement <= 0 || h.isSleeping)) {
        const int32_t town = TownIdAt(g, h.x, h.y, h.z);
        if (town >= 0) {
            game::TownState* t = TownAt(g, town);
            if (!t) return kNotReproduced;
            if (Call(w.host->demobilize, false, true) != 0) return kNotReproduced;
            if (t->owner == h.owner) {
                if (t->garrisonHero < 0) {
                    if (owner < 0 || owner >= map::kPlayerCount) return kNotReproduced;
                    uint8_t added = 0;
                    if (AddGarrisonHero(g, owner, town, *w.buy->own, added) != 0) return kNotReproduced;
                    if (w.playersChanged) w.playersChanged();  // the hero left the list
                } else {
                    const HeroState* gh = HeroAt(g, t->garrisonHero);
                    if (!gh) return kNotReproduced;
                    bool swap = gh->movement > 0 && !gh->isSleeping;
                    if (!swap && CreatureTotal(gh->armyTypes, gh->armyCounts) > 0) {
                        const combat::CombatContext& c = w.dest->events->artifacts->c;
                        const std::optional<int32_t> guard = ArmyAiValue(gh->armyTypes, gh->armyCounts, c);
                        const std::optional<int32_t> own = ArmyAiValue(h.armyTypes, h.armyCounts, c);
                        if (!guard || !own) return kNotReproduced;
                        swap = *guard < *own;
                    }
                    if (swap && SwapHeroes(g, town, w.dest->sw->currentPlayer, *w.buy->own) != 0) return kNotReproduced;
                    if (swap && w.playersChanged) w.playersChanged();
                }
            }
        }
    }
    // restoreMouse (inlined, GOG 0x526770..0x5267a1): a pointer visible at the start and hidden now is shown again
    // under a complete draw (the patrol's and the game over's early returns skip it, as in the original).
    if (pointerWasVisible && !w.pointerVisible()) {
        int32_t* draw = w.context ? &w.context->adv->completeDrawEnabled : nullptr;
        const int32_t saved = draw ? *draw : 0;
        if (draw) *draw = 1;
        if (w.showPointer) w.showPointer();
        if (draw) *draw = saved;
    }
    return 0;
}

int DetermineHeroToMove(MoveWorld& w, int32_t player, uint8_t& isLastHero, int& hero) {
    hero = -1;
    map::NewMapGame& g = *w.dest->game;
    if (player < 0 || player >= map::kPlayerCount) return kNotReproduced;
    map::PlayerState& p = g.players[size_t(player)];
    isLastHero = 1;
    int selected = -1;
    int16_t lowest = 0;
    for (int16_t k = 0; k < p.heroCount; ++k) {
        // heroes[k] unchecked: a hacked count reads the record's next fields (map::PlayerHeroAt).
        const std::optional<int32_t> slot = map::PlayerHeroAt(p.heroes, player, k);
        if (!slot) return kNotReproduced;
        const int16_t id = int16_t(*slot);
        const HeroState* c = HeroAt(g, id);
        if (!c) return kNotReproduced;
        if (c->movement <= 0 || c->isSleeping) continue;
        if (selected >= 0) isLastHero = 0;
        int32_t sum = 0;
        for (int s = 0; s < 4; ++s) {
            const int8_t v = c->primarySkill[s];
            sum += v > 99 ? 99 : v > 0 ? v : (s >= 2 ? 1 : 0);
        }
        if (selected >= 0) {
            const HeroState& sel = g.heroes[size_t(selected)];
            if (c->patrolX != 0xff && sel.patrolX == 0xff) continue;
            if (!(c->patrolX == 0xff && sel.patrolX != 0xff) && int16_t(sum) >= lowest) continue;
        }
        selected = id;
        lowest = int16_t(sum);
    }
    if (selected >= 0) {
        hero = selected;
        return 0;
    }
    isLastHero = 0;
    if (Call(w.host->demobilize, false, true) != 0) return kNotReproduced;
    p.currentHero = -1;
    if (p.heroCount >= 8) return 0;
    const map::PlayerTowns& pt = g.playerTowns[size_t(player)];
    for (int16_t k = 0; k < pt.count; ++k) {
        const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, player, k);
        if (!slot) return kNotReproduced;
        const game::TownState* t = TownAt(g, *slot);
        if (!t) return kNotReproduced;
        const int16_t garrison = int16_t(t->garrisonHero);
        if (garrison < 0 || t->visitingHero >= 0) continue;
        const HeroState* c = HeroAt(g, garrison);
        if (!c) return kNotReproduced;
        if (!CreatureTotal(c->armyTypes, c->armyCounts)) continue;
        if (!c->movement || c->isSleeping) continue;
        if (RemoveGarrisonHero(g, int(*slot), *w.buy->own) != 0) return kNotReproduced;
        if (w.playersChanged) w.playersChanged();
        hero = garrison;
        break;
    }
    return 0;
}

namespace {

// moveAllHeroes(player, dangerZones), inlined twice in doAI: exploring above difficulty 0 when the current player
// has towns; determineHeroToMove and moveHero until none is left or the game is over; demobilize.
int MoveAllHeroes(MoveWorld& w, int32_t player, std::vector<int32_t>& dangerZones, int* moves) {
    map::NewMapGame& g = *w.dest->game;
    const int32_t current = w.dest->sw->currentPlayer;
    if (current < 0 || current >= map::kPlayerCount) return kNotReproduced;
    bool exploreMode = g.difficulty != 0 && g.playerTowns[size_t(current)].count != 0;
    // The original loops while a hero keeps its movement: e.g. canSummonBoat answers yes (mana and a boat) but
    // summonBoat finds no free water beside the hero and spends nothing, so the same step is chosen again and again.
    // The same hero in the same state many times running is refused as that endless loop.
    std::array<int32_t, kMoverStateFields> last{};
    int repeats = 0;
    for (;;) {
        uint8_t isLastHero = 0;
        int hero = -1;
        if (DetermineHeroToMove(w, player, isLastHero, hero) != 0) return kNotReproduced;
        if (hero < 0) break;
        const HeroState& mover = g.heroes[size_t(hero)];
        const std::array<int32_t, kMoverStateFields> state{hero, mover.x, mover.y, mover.z, mover.movement, mover.spellPoints,
                                           mover.isSleeping};
        repeats = state == last ? repeats + 1 : 0;
        last = state;
        if (repeats >= 1000) return Refuse(w, "a hero that never moves (the original loops)");
        if (AiMoveHero(w, hero, dangerZones, isLastHero != 0, exploreMode) != 0) return kNotReproduced;
        if (moves) ++*moves;
        if (w.GameOver()) break;
    }
    return Call(w.host->demobilize, false, true);
}

}  // namespace

namespace {
int DoAiTurn(MoveWorld& w, int32_t player, AiTurnSteps& steps, int* moves);
}  // namespace

int DoAi(MoveWorld& w, int32_t player, AiTurnSteps& steps, int* moves) {
    // covers: armyGroup::getCreatureTotal GOG 0x44ada0 via DoAiTurn -> MoveAllHeroes -> AiMoveHero -> CreatureTotal
    const int r = DoAiTurn(w, player, steps, moves);
    if (r == kNotReproduced) return r;
    // Inlined here: game::checkHeroConsistency (a debug check with no effect in the retail build)
    // host: turnEndPointer - mouseManager::showPointer GOG 0x50d5b0 (1) at doAI's end (ADV-F44)
    if (w.turnEndPointer) w.turnEndPointer();
    return r;
}

namespace {
int DoAiTurn(MoveWorld& w, int32_t player, AiTurnSteps& steps, int* moves) {
    // steps.startTurn / turnVars / endTurn are the host's (play/ai_turn.cpp binds them to AiStartTurn, getTurnAIVars,
    // AiEndTurn):
    // host: steps.startTurn — type_AI_player::startTurn GOG 0x4297c0
    // host: steps.turnVars — philAI::getTurnAIVars GOG 0x527960
    // host: steps.endTurn — type_AI_player::endTurn GOG 0x428dd0
    // GOG's doAI also calls

    // host: steps.bottomView - advManager::updBottomView GOG 0x415de0
    // host: steps.turnVars - philAI::getTurnAIVars GOG 0x527960
    // Inlined here: game::getTown GOG 0x42ba30 and game::getHero GOG 0x4317d0 (DetermineHeroToMove's TownAt / HeroAt)
    // steps.startTurn / turnVars / endTurn are the host's type_AI_player::startTurn GOG 0x4297c0, getTurnAIVars and
    // type_AI_player::endTurn GOG 0x428dd0 (play/ai_turn.cpp binds them). GOG's doAI also calls
    // town::removeGarrisonHero GOG 0x5be390 itself (determineHeroToMove's garrison arm, inlined there): MoveAllHeroes'
    // DetermineHeroToMove does it.
    // pollSound (the host's), then updBottomView(0, 1, 1) whatever follows (parity P2 finding F16).
    if (steps.pollSound) steps.pollSound();
    if (steps.bottomView) steps.bottomView();
    if (w.GameOver() || (w.limitPlayer && player != w.limitPlayer)) return 0;
    map::NewMapGame& g = *w.dest->game;
    const SearchWorld& sw = *w.dest->sw;
    std::vector<int32_t> dangerZones(size_t(g.map.map.body.underground + 1) * size_t(sw.mapWidth) *
                                     size_t(sw.mapHeight));
    w.dangerUninitialized = true;  // new long[]: not cleared until a hero other than the current one moves
    if (w.uninitializedDanger) {   // ADV-F43: the block's old bytes from the host
        if (!w.uninitializedDanger(dangerZones)) return Refuse(w, "the danger map");
        w.dangerUninitialized = false;
    }
    if (Call(steps.startTurn) != 0 || Call(steps.turnVars) != 0) return kNotReproduced;
    w.hourGlass = 0;  // getTurnAIVars clears g_curHourGlassPhase (and g_sandAnim, not modelled)
    const map::PlayerState* cur = CurrentPlayer(w);
    if (!cur) return kNotReproduced;
    IncrementHourGlass(w, cur->heroCount);
    if (MoveAllHeroes(w, player, dangerZones, moves) != 0) return kNotReproduced;
    if (Call(steps.endTurn) != 0) return kNotReproduced;
    return MoveAllHeroes(w, player, dangerZones, moves);
}
}  // namespace

}  // namespace h3::adv
