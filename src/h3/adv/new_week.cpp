#include "h3/adv/new_week.h"
#include "h3/map/player_record.h"

#include <memory>

#include "h3/adv/adv_ids.h"
#include "h3/adv/pathfinder.h"
#include "h3/game/town_data.h"
#include "h3/game/town_past.h"
#include "h3/map/h3m_place.h"
#include "h3/map/h3m_random.h"
#include "h3/map/h3m_resolve.h"
#include "h3/map/newmap_recruits.h"
#include "h3/map/newmap_tail.h"
#include "h3/mod/options.h"

namespace h3::adv {

const std::array<int32_t, 6> kNeutralTroopLevelWeights = {2, 3, 4, 5, 4, 3};
const std::array<int8_t, 12> kMonthCreatures = {104, 4, 14, 28, 85, 44, 70, 72, 100, 20, 86, 60};

namespace {

using map::kNotReproduced;

using content::BuildingId;
using content::ObjectType;
using content::Raw;
constexpr int kFort = Raw(BuildingId::Fort), kCitadel = Raw(BuildingId::Citadel), kCastle = Raw(BuildingId::Castle),
              kGrail = Raw(BuildingId::Grail), kSummoningPortal = Raw(BuildingId::DungeonPortalOfSummoning),
              kFirstDwelling = Raw(BuildingId::Dwelling1), kFirstUpgradedDwelling = Raw(BuildingId::Dwelling1Upgraded);
constexpr int32_t kInferno = Raw(content::TownType::Inferno), kDungeon = Raw(content::TownType::Dungeon);
constexpr int32_t kConflux = Raw(content::TownType::Conflux);
constexpr int32_t kHeroObject = Raw(ObjectType::Hero), kEvent = Raw(ObjectType::Event),
                  kRandomMonster = Raw(ObjectType::RandomMonster), kMonster = Raw(ObjectType::Monster),
                  kHole = Raw(ObjectType::Hole);
constexpr int32_t kFountainOfFortune = Raw(ObjectType::FountainOfFortune), kMagicSpring = Raw(ObjectType::MagicSpring),
                  kMysticalGarden = Raw(ObjectType::MysticalGarden), kRefugeeCamp = Raw(ObjectType::RefugeeCamp),
                  kWaterWheel = Raw(ObjectType::WaterWheel), kWindmill = Raw(ObjectType::Windmill);
constexpr uint16_t kEntrance = cell_flag::kTrigger, kCanDig = cell_flag::kPassable;
constexpr uint32_t kTavernKeepBit = hero_flag::kInTavern;  // bit 17: the hero stays in the tavern

bool Has(uint64_t mask, int bit) { return (mask >> bit) & 1; }

// A wandering monster's weekly growth as SoD_SP replaces it (LoHook 0x4c8872, handler 0x1000d010; always on with the
// pack). The setup keeps the count in bits 0..11 and the original's carried sixteenths in bits 27..30. SoD_SP ignores
// the carried bits: it replays the growth of the current count for (week + 4·month − 6) weeks to get a fraction (0 once
// a step reaches 64000), then grows the count once by 1.1 with it, capped at 64000 (in sixteenths), and stores only the
// count. A count of 4000 or more does not grow at all.
uint32_t SodSpGrowMonster(uint32_t data, uint16_t week, uint16_t month) {
    const int32_t count = int32_t(data & 0xfff);
    if (count >= 4000) return data;
    const int32_t weeks = int32_t(week) + int32_t(month) * 4 - 6;
    int32_t fraction = 0;
    int32_t n = count;
    for (int32_t i = 0; i < weeks; ++i) {
        n = n * 16 + n * 16 / 10 + fraction;
        if (n >= 64000) {
            fraction = 0;
            break;
        }
        fraction = n & 0xf;
        n >>= 4;
    }
    int32_t grown = count * 16 + count * 16 / 10 + fraction;
    if (grown >= 64000) grown = 64000;
    const uint32_t out = data ^ ((uint32_t(grown / 16) ^ data) & 0xfff);
    // The original: the carried sixteenths in, both parts out.
    int32_t n0 = int32_t(((data >> 27) & 0xf) + ((data & 0xfff) << 4));
    n0 += n0 / 10;
    if (n0 > 64000) n0 = 64000;
    if (out != ((uint32_t(n0 >> 4) & 0xfffu) | (uint32_t(n0) & 0xf) << 27 | (data & 0x87fff000u)))
        mod::NoteChange("SoD_SP loaded: monster growth");
    return out;
}

const game::CreatureInfo* Creature(const std::vector<game::CreatureInfo>& t, int32_t c) {
    return c >= 0 && size_t(c) < t.size() ? &t[size_t(c)] : nullptr;
}

// A town type 0..8 (MOVSX of +0x04): the row of the town creature table.
bool ValidTownType(const game::TownState& t) { return int8_t(t.type) >= 0 && int8_t(t.type) < game::kTownTypeCount; }
bool ValidTownType(model::Town t) { return int8_t(t.Type()) >= 0 && int8_t(t.Type()) < game::kTownTypeCount; }

// A horde entry as getGrowthRate reads the table 0x6887f0 (0x687810): 4 records of 8 bytes per town ({creature, bonus,
// level}), the base and upgraded halves of the two Horde records.
void HordeEntry(const game::TownConstants& c, int type, int k, int16_t& bonus, int16_t& level) {
    const game::Horde& h = c.hordes[type][k >> 1];
    bonus = (k & 1) ? h.upgradedBonus : h.bonus;
    level = (k & 1) ? h.upgradedLevel : h.level;
}

const game::HeroState* HeroAt(const std::vector<game::HeroState>& heroes, int32_t i, bool& bad) {
    if (i < 0 || size_t(i) >= heroes.size()) {
        bad = true;
        return nullptr;
    }
    return &heroes[size_t(i)];
}

// The same on the facade: the game's i-th hero, nullopt (and bad) past the heroes.
std::optional<model::Hero> HeroOf(const model::Game& g, int32_t i, bool& bad) {
    if (!g.IsHero(i)) {
        bad = true;
        return std::nullopt;
    }
    return g.HeroAt(i);
}
bool Wields(model::Hero h, int32_t artifact, const game::HeroTables& t) {
    const model::Span<game::HeroArtifact> body = h.Body();
    return game::WearsArtifact(body.begin(), body.size(), artifact, t);
}

int Stop(WeekContext& ctx, const char* step) {
    ctx.failedStep = step;
    return kNotReproduced;
}

// The RandomObjectsContext of GetRandomArtifactOfLevel and getRandomMonster on the game state.
map::RandomObjectsContext RandomContext(map::NewMapGame& g, const map::NewMapContext& nc) {
    map::RandomObjectsContext rc;
    rc.body = &g.map.map.body;
    rc.mapWidth = g.map.scenario.mapWidth;
    rc.mapHeight = g.map.scenario.mapHeight;
    rc.artifacts = nc.tables->artifacts;
    rc.creatures = nc.tables->creatures;
    rc.artifactBanned = &g.map.scenario.artifactBanned;
    rc.randomArtifacts = &g.randomArtifacts;
    rc.mapKind = g.mapKind;
    rc.campaign = g.campaign;
    rc.bigCampaignIndex = g.bigCampaignIndex;
    rc.rng = &g.rng;
    rc.library = nc.load.map.library;
    rc.resources = nc.load.map.objects.resources;
    rc.towns = &g.towns;
    return rc;
}

GrowthWorld GrowthOf(map::NewMapGame& g, const map::NewMapContext& nc) {
    GrowthWorld w;
    w.creatures = nc.tables->creatures;
    w.townConstants = nc.townConstants;
    w.tables = nc.tables;
    w.game = model::GameOf(g);
    w.body = &g.map.map.body;
    return w;
}

}  // namespace

std::optional<bool> HasGivenArtifact(const model::Game& g, int32_t player, int32_t artifact, const game::HeroTables& t) {
    if (!g.IsPlayer(player)) return std::nullopt;
    const model::Player p = g.PlayerAt(player);
    bool bad = false;
    for (int i = 0; i < p.HeroCount(); ++i) {
        const std::optional<int32_t> id = p.HeroAt(i);  // past the list's slots: playerData's next fields (player_record.h)
        if (!id) return std::nullopt;
        const std::optional<model::Hero> h = HeroOf(g, *id, bad);
        if (bad) return std::nullopt;
        if (Wields(*h, artifact, t)) return true;
    }
    for (int i = 0; i < p.TownCount(); ++i) {
        const std::optional<int32_t> ti = p.TownAt(i);
        if (!ti || !g.IsTown(*ti)) return std::nullopt;
        const int32_t gh = g.TownAt(*ti).GarrisonHero();
        if (gh < 0) continue;
        const std::optional<model::Hero> h = HeroOf(g, gh, bad);
        if (bad) return std::nullopt;
        if (Wields(*h, artifact, t)) return true;
    }
    return false;
}

std::optional<bool> HasGivenArtifact(int32_t player, int32_t artifact, const GrowthWorld& w) {
    return HasGivenArtifact(w.game, player, artifact, *w.tables);
}

std::optional<int32_t> LegionBonus(model::Town t, int32_t level, const GrowthWorld& w) {
    const int32_t piece = level % 7 + 1;  // 1..7: the pieces 2..6 are artifacts 118..122
    bool bad = false;
    std::optional<model::Hero> garrison, visitor;
    if (t.GarrisonHero() >= 0) garrison = HeroOf(w.game, t.GarrisonHero(), bad);
    if (t.VisitingHero() >= 0) {
        visitor = HeroOf(w.game, t.VisitingHero(), bad);
    } else if (const game::TownState* c = t.Classic(); c && w.body) {
        // The hero standing in the entrance cell (the type_point of x, y, z & 0xf).
        const map::MapBody& m = *w.body;
        const int64_t i = (int64_t(c->z & 0xf) * m.size + c->y) * m.size + c->x;
        if (i < 0 || i >= int64_t(m.cells.size())) return std::nullopt;
        const map::MapCell& cell = m.cells[size_t(i)];
        if (cell.objectType == kHeroObject && int32_t(cell.setup) != -1)
            visitor = HeroOf(w.game, int32_t(cell.setup), bad);
    }
    if (piece < 2 || piece > 6) return 0;  // the hero pointers are not dereferenced
    if (bad) return std::nullopt;
    const int32_t art = 118 + piece - 2;
    const int32_t each = 7 - piece;  // 5, 4, 3, 2, 1
    int32_t n = 0;
    if (garrison && Wields(*garrison, art, *w.tables)) n += each;
    if (visitor && Wields(*visitor, art, *w.tables)) n += each;
    return n;
}
std::optional<int32_t> LegionBonus(const game::TownState& t, int32_t level, const GrowthWorld& w) {
    return LegionBonus(model::Town::Of(t), level, w);
}

std::optional<int32_t> CastleGrowthBonus(model::Town t, int32_t creature, const GrowthWorld& w) {
    const bool castle = t.BuiltBit(kCastle);
    if (!castle && !t.BuiltBit(kCitadel)) return 0;
    const game::CreatureInfo* cr = Creature(*w.creatures, creature);
    if (!cr) return std::nullopt;
    return castle ? cr->grow : cr->grow / 2;
}
std::optional<int32_t> CastleGrowthBonus(const game::TownState& t, int32_t creature, const GrowthWorld& w) {
    return CastleGrowthBonus(model::Town::Of(t), creature, w);
}

std::optional<int32_t> AssembledLegionBonus(model::Town t, int32_t dwelling, const GrowthWorld& w) {
    if (t.Owner() < 0) return 0;
    const std::optional<bool> statue = HasGivenArtifact(t.Owner(), kStatueOfLegion, w);
    if (!statue) return std::nullopt;
    if (!*statue) return 0;
    if (!ValidTownType(t) || dwelling < 0 || dwelling >= game::kTownCreatureCount) return std::nullopt;
    const int32_t creature = game::kTownCreatures[t.Type()][dwelling];
    const game::CreatureInfo* cr = Creature(*w.creatures, creature);
    if (!cr) return std::nullopt;
    const std::optional<int32_t> castle = CastleGrowthBonus(t, creature, w);
    if (!castle) return std::nullopt;
    return (*castle + cr->grow) / 2;
}
std::optional<int32_t> AssembledLegionBonus(const game::TownState& t, int32_t dwelling, const GrowthWorld& w) {
    return AssembledLegionBonus(model::Town::Of(t), dwelling, w);
}

std::optional<bool> TownHasGarrison(const game::TownState& t, const std::vector<game::HeroState>& heroes) {
    if (t.visitingHero >= 0) return true;
    const int32_t* types = t.garrisonTypes;  // Inlined here: town::getArmy GOG 0x5c1460
    if (t.garrisonHero >= 0) {
        if (size_t(t.garrisonHero) >= heroes.size()) return std::nullopt;
        types = heroes[size_t(t.garrisonHero)].armyTypes;
    }
    for (int k = 0; k < game::kArmySlotCount; ++k)  // Inlined here: armyGroup::hasCreatures GOG 0x4496a0
        if (types[k] != -1) return true;
    return false;
}

std::optional<int16_t> GrowthRate(model::Town t, int32_t level, const GrowthWorld& w) {
    // Inlined here: town::hasBuilding GOG 0x4305a0 (BuiltBit / BuiltIncludedBit).
    if (level < 0 || level > 14) return std::nullopt;
    if (!t.BuiltIncludedBit(kFirstDwelling + level)) return int16_t(0);
    if (level < 7 && t.BuiltIncludedBit(kFirstUpgradedDwelling + level)) return int16_t(0);
    if (level == 14) return std::nullopt;
    // The type is the signed byte (movsx, GOG 0x5bfbc9): 9..127 read g_dwellingType's and s_constHordeEffects' .data
    // past their rows (QR-F-5, TH-Q1: game::TownCreatureAt, PastHordeEffect); a negative type is refused there.
    const int32_t type = int8_t(t.Type());
    const std::optional<int32_t> creature = game::TownCreatureAt(type, level);
    if (!creature) return std::nullopt;
    int32_t grow;
    if (const game::CreatureInfo* cr = Creature(*w.creatures, *creature)) {
        grow = cr->grow;
    } else {
        // akCreatureTypeTraits[creature].growthRate (+0x44) past the table: the row the original reads.
        constexpr size_t kGrowthRate = 0x44;
        const std::optional<int32_t> g = w.tables ? game::CreatureRowI32(*w.tables, *creature, kGrowthRate) : std::nullopt;
        if (!g) return std::nullopt;
        grow = *g;
    }
    const int32_t extra = t.BuiltBit(kCastle) ? grow : t.BuiltBit(kCitadel) ? grow / 2 : 0;
    uint32_t g = uint32_t(grow) + uint32_t(extra);
    if (t.Owner() >= 0) {
        const std::optional<bool> legion = HasGivenArtifact(t.Owner(), kStatueOfLegion, w);
        if (!legion) return std::nullopt;
        int32_t statue = 0;
        if (*legion) {
            const int32_t e = t.BuiltBit(kCastle) ? grow : t.BuiltBit(kCitadel) ? grow / 2 : 0;
            statue = (e + grow) / 2;
        }
        const std::optional<int32_t> pieces = LegionBonus(t, level, w);
        if (!pieces) return std::nullopt;
        g += uint32_t(*pieces) + uint32_t(statue);
    }
    const game::TownConstants& c = *w.townConstants;
    for (int k = 0; k < 4; ++k) {
        int16_t bonus, hordeLevel;
        if (ValidTownType(t)) {
            HordeEntry(c, type, k, bonus, hordeLevel);
        } else {
            const std::optional<game::HordeEffectWords> e = game::PastHordeEffect(type, k);
            if (!e) return std::nullopt;
            bonus = e->bonus;
            hordeLevel = e->dwelling;
        }
        if (t.BuiltIncludedBit(c.hordeBuildings[k]) && hordeLevel == int16_t(level)) {
            g += uint32_t(uint16_t(bonus));
            break;
        }
    }
    g += uint32_t(uint16_t(uint32_t(t.DwellingBonus()[size_t(level)])));
    if (t.BuiltIncludedBit(kGrail)) g += uint32_t(int32_t(int16_t(uint16_t(g))) / 2);
    return int16_t(uint16_t(g));
}
std::optional<int16_t> GrowthRate(const game::TownState& t, int32_t level, const GrowthWorld& w) {
    return GrowthRate(model::Town::Of(t), level, w);
}

int IncreasePopulation(model::Town t, int32_t creature1, int32_t creature2, int32_t bonus, const GrowthWorld& w) {
    const model::Span<int16_t> recruits = t.Recruits();
    for (int level = 0; level < 14; ++level) {
        const std::optional<int16_t> rate = GrowthRate(t, level, w);
        if (!rate) return kNotReproduced;
        if (*rate <= 0) continue;
        uint32_t g = uint32_t(int32_t(*rate));
        // g_dwellingType[type][level]: GrowthRate read the same word (a wild type's .data past the rows, TH-Q1).
        const std::optional<int32_t> c = game::TownCreatureAt(int8_t(t.Type()), level);
        if (!c) return kNotReproduced;
        if (*c == creature1 || *c == creature2) g += uint32_t(bonus);
        if (t.Owner() == -1) g = uint32_t(int32_t(int16_t(uint16_t(g))) / 2);
        recruits[size_t(level)] = int16_t(uint16_t(uint32_t(uint16_t(recruits[size_t(level)])) + g));
    }
    return 0;
}
int IncreasePopulation(game::TownState& t, int32_t creature1, int32_t creature2, int32_t bonus, const GrowthWorld& w) {
    return IncreasePopulation(model::Town::Of(t), creature1, creature2, bonus, w);
}

bool GrowGenerator(map::Dwelling& d, const std::vector<game::CreatureInfo>& creatures) {
    d.guards = map::Army{};
    for (int k = 0; k < 4; ++k) {
        const int32_t c = d.creatures[k];
        if (c == -1) continue;
        const game::CreatureInfo* cr = Creature(creatures, c);
        if (!cr) return false;
        d.counts[k] = int16_t(uint16_t(uint32_t(cr->grow)));
        if (cr->level >= 4) game::AddStack(d.guards.types, d.guards.counts, c, int32_t(d.counts[k]) * 3, -1);
    }
    return true;
}

bool SetSummoningGenerator(game::TownState& t, const std::vector<map::Dwelling>& dwellings,
                           const std::vector<game::CreatureInfo>& creatures, Random& rng) {
    std::vector<int32_t> owned;
    for (size_t i = 0; i < dwellings.size(); ++i)
        if (int8_t(dwellings[i].owner) == t.owner) owned.push_back(int32_t(i));
    if (owned.empty()) {
        t.portalCreature = -1;
        return true;
    }
    // Inlined here: generator::generator GOG 0x4b8550 (the local copy's defaults, all overwritten: a reference here).
    const map::Dwelling& d = dwellings[size_t(owned[size_t(rng.Range(0, int(owned.size()) - 1))])];
    int count = 0;
    for (int k = 0; k < 4; ++k) count += d.creatures[k] != -1;
    if (count == 0) return true;
    int32_t r = rng.Next() % count;
    int k = 0;
    for (; k < 4; ++k) {
        if (d.creatures[k] == -1) continue;
        if (r-- == 0) break;
    }
    const game::CreatureInfo* cr = Creature(creatures, d.creatures[k]);
    if (!cr) return false;
    t.portalCreature = d.creatures[k];
    t.portalCount = int16_t(uint16_t(uint32_t(cr->grow)));
    return true;
}

int GiveTroopsToNeutralTown(game::TownState& t, const NeutralTroopsWorld& w) {
    const map::GameDate& d = w.date;
    const int16_t days = int16_t(uint16_t((uint32_t(uint16_t(d.month << 2) + d.week) - 5u) * 7u + d.day));
    int32_t weeks = int32_t(days) / 7;
    if (weeks > 8) weeks = 8;
    const int32_t n = weeks + 1;
    int32_t s = w.rng->Range(0, n);
    s += w.rng->Range(0, n);
    s += w.rng->Range(0, n);
    int level = 0;
    for (; level < int(kNeutralTroopLevelWeights.size()); ++level) {
        if (kNeutralTroopLevelWeights[size_t(level)] >= s) break;
        s -= kNeutralTroopLevelWeights[size_t(level)];
    }
    if (!ValidTownType(t)) return kNotReproduced;
    // Inlined here: town::getArmy GOG 0x5c1460 (the garrison hero's army, else the town's).
    int32_t* types = t.garrisonTypes;
    int32_t* counts = t.garrisonCounts;
    if (t.garrisonHero >= 0) {
        if (size_t(t.garrisonHero) >= w.heroes->size()) return kNotReproduced;
        game::HeroState& h = (*w.heroes)[size_t(t.garrisonHero)];
        types = h.armyTypes;
        counts = h.armyCounts;
    }
    const int32_t base = game::kTownCreatures[t.type][level];
    const int32_t upgrade = game::kTownCreatures[t.type][level + 7];
    int32_t total = 0;  // Inlined here: armyGroup::getCreatureTotal GOG 0x44adc0
    for (int k = 0; k < game::kArmySlotCount; ++k)
        if (types[k] == upgrade) total = int32_t(uint32_t(total) + uint32_t(counts[k]));
    const int32_t creature = total != 0 ? upgrade : base;
    const game::CreatureInfo* cr = Creature(*w.creatures, creature);
    if (!cr) return kNotReproduced;
    const int32_t grow = cr->grow;
    bool canJoin = false;  // Inlined here: armyGroup::canJoin GOG 0x44ac50
    for (int k = 0; k < game::kArmySlotCount && !canJoin; ++k) canJoin = types[k] == creature || types[k] == -1;
    if (!canJoin) {
        int32_t weakest = -1;
        int32_t value = int32_t(uint32_t(cr->aiValue) * uint32_t(grow));
        for (int k = 0; k < game::kArmySlotCount; ++k) {
            const game::CreatureInfo* o = Creature(*w.creatures, types[k]);
            if (!o) return kNotReproduced;  // no slot is empty here
            const int32_t v = int32_t(uint32_t(o->aiValue) * uint32_t(counts[k]));
            if (v < value) {
                value = v;
                weakest = k;
            }
        }
        if (weakest < 0) return 0;
        types[weakest] = -1;  // Inlined here: armyGroup::dismiss GOG 0x44ab60
        counts[weakest] = 0;
    }
    // Inlined here: armyGroup::add GOG 0x44ace0 (game::AddStack is its copy)
    game::AddStack(types, counts, creature, grow, -1);
    for (int at : {level, level + 7}) {
        int16_t& r = t.recruits[at];
        r = int32_t(r) < grow ? int16_t(0) : int16_t(uint16_t(uint32_t(uint16_t(r)) - uint32_t(grow)));
    }
    if (creature != upgrade && w.rng->Range(1, 100) <= 5)
        for (int k = 0; k < game::kArmySlotCount; ++k)
            if (types[k] == creature) types[k] = upgrade;
    return 0;
}

int PlaceObjectOnMap(int32_t x, int32_t y, int32_t z, int32_t type, int32_t subtype, uint32_t setup,
                     PlaceOnMapContext& c) {
    if (type == kRandomMonster) type = kMonster;
    map::MapObject o;
    o.setup = setup;
    o.x = uint8_t(x);
    o.y = uint8_t(y);
    o.z = uint8_t(z);
    o.templateIndex = 0;
    o.random = uint8_t(c.rng->Range(0, 0xff));
    int32_t terrain = -1;
    if (type == kHole) {
        const map::MapBody& m = *c.body;
        const int64_t i = (int64_t(m.size) * z + y) * m.size + x;
        if (i < 0 || i >= int64_t(m.cells.size())) return kNotReproduced;
        terrain = int8_t(m.cells[size_t(i)].terrain);
        subtype = 0;
    }
    if (map::SetObjectType(o, type, subtype, terrain, *c.objects, *c.library, *c.resources) != 0) return kNotReproduced;
    c.objects->objects.push_back(o);
    map::PlaceContext pc;
    pc.body = c.body;
    pc.mapWidth = c.mapWidth;
    pc.mapHeight = c.mapHeight;
    // A hero in a cell the object covers is lifted and put back around the cell's recalculation.
    SearchWorld sw;
    sw.body = c.body;
    sw.objects = c.objects;
    sw.heroes = c.heroes;
    sw.towns = c.towns;
    sw.mapWidth = c.mapWidth;
    sw.mapHeight = c.mapHeight;
    pc.heroes = c.heroes;
    pc.heroCell = [&sw](game::HeroState& h, bool obscure) { return obscure ? ObscureCell(h, sw) : RestoreCell(h, sw); };
    return map::PlaceObject(uint32_t(c.objects->objects.size() - 1), 1, *c.objects, pc) != 0 ? kNotReproduced : 0;
}

// not ported: game::getHero GOG 0x4317d0 - the heroes are indexed in the game's table directly.
int PerWeek(map::NewMapGame& g, WeekContext& ctx) {
    ctx.failedStep = nullptr;
    map::NewMapContext& nc = *ctx.game;
    const std::vector<game::CreatureInfo>& creatures = *nc.tables->creatures;
    Random& rng = g.rng;

    // The week's kind.
    int32_t creature1 = -1, creature2 = -1, bonus = 5;
    g.weekType = 0;
    g.weekCreature = rng.Range(0, 14);
    if (g.date.week != 4) {
        const int r = mod::WeekRoll(rng.Range(1, 4));
        if (r == 1) {
            g.weekType = r;
            const bool roe = g.mapKind == 0;
            const int32_t last = roe ? 117 : 144;
            auto skipped = [&](int32_t i) { return roe && i >= 112 && i <= 115; };
            int32_t count = 0;
            for (int32_t i = last; i >= 0; --i) {
                const game::CreatureInfo* cr = Creature(creatures, i);
                if (!cr) return Stop(ctx, "week creature");
                if (!skipped(i) && cr->town != -1 && cr->level >= 0) ++count;
            }
            const int32_t raw = rng.Next();
            if (count == 0) return Stop(ctx, "week creature");  // IDIV by zero
            int32_t k = raw % count;
            int32_t chosen = -1;
            for (int32_t i = last; i >= 0; --i) {
                const game::CreatureInfo& cr = creatures[size_t(i)];
                if (skipped(i) || cr.town == -1 || cr.level < 0) continue;
                if (roe && cr.town == kConflux) continue;
                if (k-- <= 0) {
                    chosen = i;
                    break;
                }
            }
            g.weekCreature = chosen;
            creature1 = chosen;
        }
    }
    for (const game::TownState& t : g.towns)
        if (t.type == kInferno && Has(t.built, kGrail)) {
            g.weekType = 2;
            creature2 = kFamiliar;
            const game::CreatureInfo* imp = Creature(creatures, kImp);
            if (!imp) return Stop(ctx, "week of the imp");
            bonus = imp->grow;
            creature1 = kImp;
            g.weekCreature = kImp;
            break;
        }

    // The towns grow; the mana vortices are back; the week.
    const GrowthWorld gw = GrowthOf(g, nc);
    for (game::TownState& t : g.towns)
        if (IncreasePopulation(t, creature1, creature2, bonus, gw) != 0) return Stop(ctx, "increasePopulation");
    for (game::TownState& t : g.towns) t.manaVortex = 1;
    ++g.date.week;

    // The taverns.
    std::array<uint8_t, game::kHeroCount>& heroOwner = g.map.scenario.heroOwner;
    for (map::PlayerState& p : g.players)
        for (int32_t& hero : p.tavernHeroes) {
            if (hero < 0) continue;
            if (size_t(hero) >= g.heroes.size()) return Stop(ctx, "tavern heroes");
            if (g.heroes[size_t(hero)].flags & kTavernKeepBit) continue;
            heroOwner[size_t(hero)] = 0xff;
            hero = -1;
        }
    {
        const game::HeroWorld hw = map::HeroWorldOf(g, nc.rus);
        map::RecruitWorld rw;
        rw.townType = g.start.townType;
        for (int p = 0; p < map::kPlayerCount; ++p) rw.recruits[size_t(p)] = g.players[size_t(p)].tavernHeroes;
        rw.resourceMode = nc.load.map.objects.objects.resourceMode;
        rw.tutorial = g.tutorial;
        rw.day = g.date.week;
        for (int p = 0; p < map::kPlayerCount; ++p) {
            if (g.isDead[size_t(p)]) continue;
            const int r = map::SetWeeklyRecruits(p, g.heroes, g.map.scenario, rw, *nc.tables, hw, rng);
            for (int q = 0; q < map::kPlayerCount; ++q) g.players[size_t(q)].tavernHeroes = rw.recruits[size_t(q)];
            if (r != 0) return Stop(ctx, "setWeeklyRecruits");
        }
    }

    // The dwellings.
    for (map::Dwelling& d : g.map.map.objects.dwellings)
        if (!GrowGenerator(d, creatures)) return Stop(ctx, "generator::grow");

    // The weekly objects on the map.
    {
        const map::RandomObjectsContext rc = RandomContext(g, nc);
        map::MapBody& m = g.map.map.body;
        SearchWorld sw;
        sw.body = &m;
        sw.objects = &g.map.map.objects;
        sw.heroes = &g.heroes;
        sw.towns = &g.towns;
        sw.mapWidth = g.map.scenario.mapWidth;
        sw.mapHeight = g.map.scenario.mapHeight;
        const int32_t levels = int32_t(m.underground) + 1;
        for (int32_t z = 0; z < levels; ++z)
            for (int32_t y = 0; y < g.map.scenario.mapHeight; ++y)
                for (int32_t x = 0; x < g.map.scenario.mapWidth; ++x) {
                    const int64_t i = (int64_t(m.size) * z + y) * m.size + x;
                    if (i < 0 || i >= int64_t(m.cells.size())) return Stop(ctx, "weekly objects");
                    map::MapCell& c = m.cells[size_t(i)];
                    if (!(c.flags & kEntrance)) continue;
                    game::HeroState* hero = nullptr;
                    if (c.objectType == kHeroObject) {
                        if (int32_t(c.setup) < 0 || c.setup >= g.heroes.size()) return Stop(ctx, "weekly objects");
                        hero = &g.heroes[c.setup];
                        if (RestoreCell(*hero, sw) != 0) return Stop(ctx, "restoreCell");
                    }
                    uint32_t& data = c.setup;
                    switch (c.objectType) {
                    case kFountainOfFortune: {
                        const uint32_t r = uint32_t(rng.Range(0, 3));
                        data = r == 0 ? (data | 0x1e000u) : ((r & 0xf) << 13 | (data & 0xfffe1fffu));
                        break;
                    }
                    case kMagicSpring:
                        data |= 0x40u;
                        break;
                    case kMonster:
                        if (!(data & 0x40000u) && mod::SodSpLoaded()) {
                            data = SodSpGrowMonster(data, g.date.week, g.date.month);
                        } else if (!(data & 0x40000u)) {
                            int32_t n = int32_t(((data >> 27) & 0xf) + ((data & 0xfff) << 4));
                            n += n / 10;
                            if (n > 64000) n = 64000;
                            data = (uint32_t(n >> 4) & 0xfffu) | (uint32_t(n) & 0xf) << 27 | (data & 0x87fff000u);
                        }
                        break;
                    case kMysticalGarden: {
                        const uint32_t r = uint32_t(rng.Range(0, 1));
                        data = ((((r != 0 ? 1u : 0u) + 5u) & 0xf) | 0x10u) << 6 | (data & 0xfffffc3fu);
                        break;
                    }
                    case kRefugeeCamp: {
                        const std::optional<int32_t> mon = map::RandomMonster(0, 6, rc);
                        if (!mon) return Stop(ctx, "getRandomMonster");
                        c.objectSubtype = int16_t(*mon);
                        data = uint32_t(creatures[size_t(*mon)].grow);
                        break;
                    }
                    case kWaterWheel:
                        data = (data & 0xffffffe2u) | 2u;
                        break;
                    case kWindmill: {
                        const uint32_t amount = uint32_t(rng.Range(3, 6));
                        const uint32_t resource = uint32_t(rng.Range(1, 5));
                        data = ((data & 0xfffe1ff0u) ^ (resource & 0xf)) | (amount & 0xf) << 13;
                        break;
                    }
                    default:
                        break;
                    }
                    if (hero && ObscureCell(*hero, sw) != 0) return Stop(ctx, "obscureCell");
                }
    }

    for (game::HeroState& h : g.heroes)
        if (h.flags & hero_flag::kStables) h.flags -= hero_flag::kStables;

    // The rumour.
    {
        map::RumourContext r;
        r.state = &g.rumour;
        r.mapRumours = &g.map.scenario.rumors;
        r.canned = nc.cannedRumours;
        r.rng = &rng;
        r.date = g.date;
        r.grail = g.grail;
        r.mapSize = g.map.header.Size();
        r.mapWidth = g.map.scenario.mapWidth;
        r.mapHeight = g.map.scenario.mapHeight;
        r.body = &g.map.map.body;
        r.players = &g.players;
        r.isDead = g.isDead;
        r.playerCount = int8_t(g.playerCount);
        r.categoryStat = nc.categoryStat;
        r.uninitializedStats = nc.uninitializedStats;
        r.general = nc.general;
        r.humanPlayerName = nc.humanPlayerName;
        if (nc.questTexts) {
            r.directions = nc.questTexts->directions;
            r.playerColors = nc.questTexts->playerColors;
        }
        r.terrains = nc.terrainTexts;
        if (map::SetNewMapRumour(r) != 0) return Stop(ctx, "rumour");
    }

    // The neutral towns' troops.
    {
        NeutralTroopsWorld nw;
        nw.creatures = &creatures;
        nw.heroes = &g.heroes;
        nw.date = g.date;
        nw.rng = &rng;
        for (game::TownState& t : g.towns) {
            if (t.owner >= 0) continue;
            const bool fortified = Has(t.built, kFort) || Has(t.built, kCitadel) || Has(t.built, kCastle);
            // rng: GOG 0x4c8e09 0x4c8e1c (the fortified and the open arm)
            if (rng.Range(0, 100) >= (fortified ? 80 : 40)) continue;
            if (GiveTroopsToNeutralTown(t, nw) != 0) return Stop(ctx, "giveTroopsToNeutralTown");
        }
    }

    // The summoning portals.
    for (int p = 0; p < map::kPlayerCount; ++p) {
        if (g.isDead[size_t(p)]) continue;
        const map::PlayerTowns& pt = g.playerTowns[size_t(p)];
        // The list up to the count unchecked (a hacked count reads the record's next fields, player_record.h); the
        // refusal before the first town changes.
        if (!map::PlayerTownsReadable(p, pt.count)) return Stop(ctx, "summoning portals: the town list");
        for (int k = 0; k < pt.count; ++k) {
            const int32_t ti = *map::PlayerTownAt(pt.towns, p, k);
            if (ti < 0 || size_t(ti) >= g.towns.size()) return Stop(ctx, "summoning portals");
            game::TownState& t = g.towns[size_t(ti)];
            if (t.type != kDungeon || !Has(t.built, kSummoningPortal)) continue;
            if (!SetSummoningGenerator(t, g.map.map.objects.dwellings, creatures, rng))
                return Stop(ctx, "setSummoningGenerator");
        }
    }
    return 0;
}

int PerMonth(map::NewMapGame& g, WeekContext& ctx) {
    ctx.failedStep = nullptr;
    map::NewMapContext& nc = *ctx.game;
    const std::vector<game::CreatureInfo>& creatures = *nc.tables->creatures;
    Random& rng = g.rng;

    ++g.date.month;
    const int r = mod::MonthRoll(rng.Range(1, 10));
    if (g.weekType == 2) {
        g.monthType = 1;
        g.monthCreature = kImp;
    } else if (r <= 5 || g.tutorial) {
        g.monthType = 0;
        g.monthCreature = rng.Range(0, 9);
    } else if (r <= 9) {
        g.monthType = 1;
        g.monthCreature = kMonthCreatures[size_t(rng.Range(0, 11))];
    } else {
        g.monthType = 2;
    }

    // The towns: doubling or the plague.
    const GrowthWorld gw = GrowthOf(g, nc);
    for (game::TownState& t : g.towns)
        for (int level = 0; level <= 14; ++level) {
            const std::optional<int16_t> rate = GrowthRate(t, level, gw);
            if (!rate) return Stop(ctx, "getGrowthRate");
            if (*rate <= 0) continue;  // level 14 (+0x32, past the recruits) always ends here: GrowthRate checks bit 44
            int16_t& n = t.recruits[level];
            if (g.monthType == 1) {
                if (g.weekType == 2 || game::kTownCreatures[t.type][level] != g.monthCreature) continue;
                n = int16_t(uint16_t(uint32_t(uint16_t(n)) << 1));
            }
            if (g.monthType == 2) {
                const std::optional<int16_t> again = GrowthRate(t, level, gw);
                if (!again) return Stop(ctx, "getGrowthRate");
                n = int16_t(uint16_t(uint32_t(uint16_t(n)) - uint32_t(int32_t(*again))));
                if (n < 0) n = 0;
                n = int16_t(n >> 1);
            }
        }

    // A month of a creature: new monsters on the map.
    if (g.monthType == 1) {
        map::MapBody& m = g.map.map.body;
        PlaceOnMapContext pc;
        pc.objects = &g.map.map.objects;
        pc.body = &m;
        pc.mapWidth = g.map.scenario.mapWidth;
        pc.mapHeight = g.map.scenario.mapHeight;
        pc.library = nc.load.map.library;
        pc.resources = nc.load.map.objects.resources;
        pc.rng = &rng;
        pc.heroes = &g.heroes;
        pc.towns = &g.towns;
        const game::CreatureInfo* cr = Creature(creatures, g.monthCreature);
        if (!cr) return Stop(ctx, "month creature");
        const int32_t levels = int32_t(m.underground) + 1;
        for (int32_t z = 0; z < levels; ++z)
            for (int32_t y = 0; y < g.map.scenario.mapWidth; ++y)  // the bounds are swapped in the original
                for (int32_t x = 0; x < g.map.scenario.mapHeight; ++x) {
                    const int64_t i = (int64_t(m.size) * z + y) * m.size + x;
                    if (i < 0 || i >= int64_t(m.cells.size())) return Stop(ctx, "new monsters");
                    {
                        const map::MapCell& c = m.cells[size_t(i)];
                        if ((c.flags & kEntrance) || !(c.flags & kCanDig) || c.terrain == kTerrainWater || c.terrain == kTerrainRock ||
                            c.objectType == kEvent)
                            continue;
                    }
                    if (rng.Range(1, 200) != 1) continue;
                    if (PlaceObjectOnMap(x, y, z, kRandomMonster, g.monthCreature, 0, pc) != 0)
                        return Stop(ctx, "PlaceObjectOnMap");
                    map::MapCell& c = m.cells[size_t(i)];
                    const uint32_t count = uint32_t(rng.Range(cr->advMapLow, cr->advMapHigh));
                    c.setup = ((count * 2) ^ c.setup) & 0xfff ^ c.setup;
                    const uint32_t bits = uint32_t(rng.Range(1, 10));
                    c.setup = (bits & 0x1f) << 12 | (c.setup & 0xfffe0fffu);
                }
        map::AdjacentMonsterContext ac;
        ac.body = &m;
        ac.mapWidth = g.map.scenario.mapWidth;
        ac.mapHeight = g.map.scenario.mapHeight;
        ac.heroes = &g.heroes;
        ac.boats = &g.map.map.objects.boats;
        ac.types = nc.objectTypes;
        if (map::SetupAdjacentMonsters(ac) != 0) return Stop(ctx, "setupAdjacentMons");
    }

    // The artifact merchant.
    {
        const map::RandomObjectsContext rc = RandomContext(g, nc);
        static const int32_t kLevels[7] = {2, 2, 2, 4, 4, 4, 8};
        for (int k = 0; k < 7; ++k) {
            const std::optional<int32_t> art = map::RandomArtifactOfLevel(kLevels[k], rc);
            if (!art) return Stop(ctx, "GetRandomArtifactOfLevel");
            g.merchant[size_t(k)] = *art;
        }
    }
    if (ctx.completeDraw) ctx.completeDraw();
    return 0;
}

map::RandomObjectsContext PlayObjectsContext(map::NewMapGame& g, const map::NewMapContext& nc) {
    map::RandomObjectsContext rc = RandomContext(g, nc);
    // A hero in a recalculated cell is lifted and put back (restoreCell / obscureCell on the game's search world).
    auto sw = std::make_shared<SearchWorld>();
    sw->body = &g.map.map.body;
    sw->objects = &g.map.map.objects;
    sw->heroes = &g.heroes;
    sw->towns = &g.towns;
    sw->mapWidth = g.map.scenario.mapWidth;
    sw->mapHeight = g.map.scenario.mapHeight;
    rc.heroes = &g.heroes;
    rc.heroCell = [sw](game::HeroState& h, bool obscure) { return obscure ? ObscureCell(h, *sw) : RestoreCell(h, *sw); };
    return rc;
}

}  // namespace h3::adv
