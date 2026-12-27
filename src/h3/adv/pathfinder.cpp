#include "h3/adv/pathfinder.h"
#include "h3/map/player_record.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <type_traits>

#include "h3/adv/adv_ids.h"
#include "h3/adv/hero_magic.h"
#include "h3/game/town_past.h"
#include "h3/game/hero_level.h"
#include "h3/mod/hd_sod.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_adventure.h"
#include "h3/mod/sodsp_fusion.h"
#include "h3/adv/terrain_cost.h"
#include "h3/game/town_build.h"

namespace h3::adv {

const std::array<Direction, kDirectionCount> kDirections = {{{0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}}};
const std::array<int32_t, 10> kTownNativeTerrain = {-1, 2, 2, 3, 7, 0, 6, 5, 4, 2};

namespace {

using content::ArtifactId;
using content::BuildingId;
using content::CreatureId;
using content::ObjectType;
using content::Raw;
using content::Resource;
using content::TownType;

constexpr int32_t kHero = Raw(ObjectType::Hero), kBoat = Raw(ObjectType::Boat), kMonster = Raw(ObjectType::Monster),
                  kTown = Raw(ObjectType::Town), kGarrison = Raw(ObjectType::Garrison);
constexpr uint32_t kCastleGate = Raw(BuildingId::InfernoCastleGate);  // the Inferno's castle gate (mask 0x66ce48 (0x66be68))
constexpr int32_t kSanctuary = Raw(ObjectType::Sanctuary), kShipwreck = Raw(ObjectType::Shipwreck),
                  kAnchorPoint = Raw(ObjectType::AnchorPoint), kBorderGuard = Raw(ObjectType::BorderGuard),
                  kBorderGate = Raw(ObjectType::BorderGate), kQuestGuard = Raw(ObjectType::QuestGuard),
                  kMonolithEntrance = Raw(ObjectType::MonolithOneWayEntrance),
                  kMonolithExit = Raw(ObjectType::MonolithOneWayExit), kMonolithTwoWay = Raw(ObjectType::MonolithTwoWay),
                  kWhirlpool = Raw(ObjectType::Whirlpool), kSubterraneanGate = Raw(ObjectType::SubterraneanGate);
// SpecialTerrain's results that forbid the spells (cursed ground; an anti-magic garrison's cell reads as a garrison).
constexpr int32_t kCursedGround = Raw(ObjectType::CursedGround);
constexpr int32_t kShipyardBuilding = Raw(BuildingId::Shipyard);
constexpr int32_t kInferno = Raw(TownType::Inferno), kConflux = Raw(TownType::Conflux);  // Conflux: the last town type
constexpr int kAngelWings = Raw(ArtifactId::AngelWings), kBootsOfLevitation = Raw(ArtifactId::BootsOfLevitation);
constexpr int kGold = Raw(Resource::Gold), kWood = Raw(Resource::Wood);
constexpr uint16_t kVisionMonsterZone = 0x100;  // the vision word's bit 8: a cell in a monster's zone of control
constexpr int32_t kHeaderTeams = 0x0d;          // mapInfo +0x0d: the team byte of each player (game+0x1f879)
constexpr int64_t kGameKeymasters = 0x4e364;    // game: the keymaster flags (borderTentVisitFlags)
constexpr int kVisionHighByteShift = 8;         // the vision word's second byte
constexpr int32_t kNomad = Raw(CreatureId::Nomad);

int32_t Sx10(uint32_t v) { return int32_t(int16_t(uint16_t(v << 6))) >> 6; }

// One call of seedPosition or buildPath: the state and what the original reads through globals. `bad` is set where
// the original has undefined behaviour (an index past an array, a NULL object); the accessors then return a dummy and
// the caller reports map::kNotReproduced.
struct Search {
    SearchArray& s;
    SearchWorld& w;
    bool bad = false;
    map::MapCell dummyCell;
    PathCell dummyRecord;
    game::HeroState dummyHero;
    game::TownState dummyTown;
    game::ObjectTypeTraits dummyTraits;
    std::vector<HeroUnder> under;  // what calcTerrainCost reads of the heroes

    bool nullFirst = false;  // the first undefined step was a getHero / getTown of -1 (NULL)

    Search(SearchArray& sa, SearchWorld& sw) : s(sa), w(sw) {}
    ~Search() { s.refusedOnNull = bad && nullFirst; }
    Search(const Search&) = delete;
    Search& operator=(const Search&) = delete;

    int32_t W() const { return w.mapWidth; }
    int32_t H() const { return w.mapHeight; }

    // pH3Main->mainSetup.mapitems by the map's size (no checks in the original).
    map::MapCell& MapCell(int32_t x, int32_t y, int32_t z) {
        const int64_t n = w.body->size;
        const int64_t i = (int64_t(z) * n + y) * n + x;
        if (i < 0 || i >= int64_t(w.body->cells.size())) {
            bad = true;
            dummyCell = map::MapCell{};
            return dummyCell;
        }
        return w.body->cells[size_t(i)];
    }
    map::MapCell& MapCellAt(uint32_t p) { return MapCell(PointX(p), PointY(p), PointZ(p)); }
    // type_point::isValid: x and y inside the global map size (z is not checked).
    bool Valid(uint32_t p) const {
        const int32_t x = PointX(p), y = PointY(p);
        return x >= 0 && x < W() && y >= 0 && y < H();
    }
    // H3AdventureManager::GetMapItem: cell 0 for an invalid point.
    map::MapCell& AdvCell(uint32_t p) { return Valid(p) ? MapCellAt(p) : MapCell(0, 0, 0); }
    // getMapExtra: the cell's word of pH3TileVision by the global map size.
    uint16_t Vision(int32_t x, int32_t y, int32_t z) {
        // Inlined here: getMapExtra GOG 0x4f79b0 (the vision word by the global map size)
        const int64_t i = (int64_t(H()) * z + y) * W() + x;
        if (i < 0 || 2 * i + 1 >= int64_t(w.body->tileVision.size())) {
            bad = true;
            return 0;
        }
        return uint16_t(w.body->tileVision[size_t(2 * i)] | w.body->tileVision[size_t(2 * i + 1)] << kVisionHighByteShift);
    }
    uint16_t VisionAt(uint32_t p) { return Vision(PointX(p), PointY(p), PointZ(p)); }
    // A record of the search arrays: ((layer + 2z)·height + y)·width + x by the global map size.
    int64_t RecordIndex(uint32_t layer, int32_t x, int32_t y, int32_t z) const {
        return ((int64_t(layer) + 2 * int64_t(z)) * H() + y) * W() + x;
    }
    PathCell& Record(uint32_t layer, int32_t x, int32_t y, int32_t z) {
        const int64_t i = RecordIndex(layer, x, y, z);
        if (!s.allocated || i < 0 || i >= int64_t(s.cells.size())) {
            bad = true;
            dummyRecord = PathCell{};
            return dummyRecord;
        }
        return s.cells[size_t(i)];
    }
    static uint32_t Layer(uint32_t flags) { return ~(flags >> kCellGoesOnShift) & 1; }
    game::HeroState& Hero(uint32_t index) {
        if (index >= w.heroes->size()) {  // -1: NULL
            if (!bad && index == 0xffffffffu) nullFirst = true;
            bad = true;
            return dummyHero = game::HeroState{};
        }
        return (*w.heroes)[index];
    }
    const map::Boat& BoatAt(uint32_t index) {
        static const map::Boat kNone{};
        if (index >= w.objects->boats.size()) {
            bad = true;
            return kNone;
        }
        return w.objects->boats[index];
    }
    game::TownState& Town(int32_t index) {
        if (!w.towns || index < 0 || size_t(index) >= w.towns->size()) {  // -1: NULL
            if (!bad && index == -1) nullFirst = true;
            bad = true;
            return dummyTown = game::TownState{};
        }
        return (*w.towns)[size_t(index)];
    }
    const game::ObjectTypeTraits& Traits(int32_t type) {
        if (type < 0 || size_t(type) >= w.types->size()) {
            bad = true;
            return dummyTraits;
        }
        return (*w.types)[size_t(type)];
    }
    int8_t Team(int32_t player) {
        if (player >= 0 && player < game::kPlayerCount) return w.teams[size_t(player)];
        // game+0x1f879 + owner unchecked: an owner byte of 8..127 reads mapInfo's following bytes (DI-Q8-3).
        if (player >= game::kPlayerCount && w.header && size_t(kHeaderTeams + player) < w.header->raw.size())
            return int8_t(w.header->U8(size_t(kHeaderTeams + player)));
        bad = true;
        return 0;
    }
    bool SameTeam(int32_t a, int32_t b) { return a >= 0 && b >= 0 && Team(a) == Team(b); }

    // NewmapCell::cellIsTrigger.
    bool CellIsTrigger(const map::MapCell& c) {
        if (c.objectType == kHero) {
            const game::HeroState& h = Hero(c.setup);
            return h.isVisible != 0 && h.objectBelowFlag != 0;
        }
        if (c.objectType == kBoat) {
            const map::Boat& b = BoatAt(c.setup);
            return b.obscuring != 0 && b.cellEntrance != 0;
        }
        return (c.flags >> cell_flag::kTriggerShift) & 1;
    }
    // NewmapCell::getMapObject.
    int32_t MapObject(const map::MapCell& c) {
        // Inlined here: NewmapCell::getMapObject GOG 0x4fcbd0 (a hero's or boat's object under it, else the cell's)
        if (c.objectType == kHero) {
            const game::HeroState& h = Hero(c.setup);
            return h.isVisible ? h.objectTypeUnder : 0;
        }
        if (c.objectType == kBoat) {
            const map::Boat& b = BoatAt(c.setup);
            return b.obscuring ? b.cellObjectType : 0;
        }
        return c.objectType;
    }
    bool ExitTop(const map::MapCell& c) { return Traits(MapObject(c)).exitTop != 0; }

    std::optional<int32_t> TerrainCost(const map::MapCell& c, uint32_t dir, int32_t limit, int32_t level, int32_t roads,
                                       int32_t fly, int32_t water, int32_t native, uint8_t sand) {
        // A level past the tables reads the exe windows (refused without them).
        const std::optional<int32_t> v = CalcTerrainCost(c, dir, limit, level, roads, fly, water, native, sand, *w.objects,
                                                         under, w.tables ? w.tables->constants : nullptr);
        if (!v) bad = true;
        return v;
    }

    // type_obscuring_object::restoreCell: a visible hero leaves its cell (what was under it comes back).
    void RestoreCell(game::HeroState& h) {
        if (!h.isVisible) return;
        if (mod::HdCellOutside(PointX(h.mixedPosition), PointY(h.mixedPosition), PointZ(h.mixedPosition), *w.body))
            return;  // HD.SoD's guard 0x4d7950
        h.isVisible = 0;
        map::MapCell& c = MapCellAt(h.mixedPosition);
        c.objectType = h.objectTypeUnder;
        c.flags = uint16_t((c.flags & uint16_t(~cell_flag::kTrigger)) | (h.objectBelowFlag & 1) << cell_flag::kTriggerShift);
        c.setup = h.objectBelowSetup;
        if (h.objectTypeUnder == kTown && h.objectBelowFlag) Town(int32_t(h.objectBelowSetup)).visitingHero = -1;
    }
    // type_obscuring_object::obscureCell(HERO, id): an invisible hero covers its cell again.
    void ObscureCell(game::HeroState& h) {
        if (h.isVisible) return;
        if (mod::HdCellOutside(h.x, h.y, h.z, *w.body)) return;  // HD.SoD's guard 0x4d7840
        const uint32_t pos = MakePoint(h.x, h.y, h.z & 0xf);
        h.mixedPosition = pos;
        h.isVisible = 1;
        map::MapCell& c = MapCellAt(pos);
        h.objectTypeUnder = c.objectType;
        h.objectBelowFlag = uint8_t((c.flags >> cell_flag::kTriggerShift) & 1);
        h.objectBelowSetup = c.setup;
        c.flags |= cell_flag::kTrigger;
        c.objectType = kHero;
        c.setup = uint32_t(h.id);
        if (h.objectTypeUnder == kTown && h.objectBelowFlag) Town(int32_t(h.objectBelowSetup)).visitingHero = h.id;
    }
    // hero::CanFlyOnTile: the hero's cell is of its kind (water in a boat, land otherwise), "can dig", and not the
    // entrance of an object one cannot enter. hooked: seedPosition's isFlying(1) call SoD_SP's HiHook replaces
    // (0x56bb5c, handler 0x1001c090): with HeroFusion (no multiplayer test) a hero whose cell is a Border Gate can land.
    bool CanFlyOnTile(const game::HeroState& h, bool hooked = false) {
        const map::MapCell& c = MapCell(Sx10(uint32_t(h.x)), Sx10(uint32_t(h.y)), int32_t(int8_t(uint8_t(h.z) << 4)) >> 4);
        bool land = true;
        if (uint32_t(c.terrain == kTerrainWater) == (~(h.flags >> hero_flag::kInBoatShift) & 1)) land = false;
        else if (!(c.flags & cell_flag::kPassable)) land = false;
        else if ((c.flags & cell_flag::kTrigger) && mod::BlocksLanding(c.objectType, Traits(c.objectType).cannotEnter))
            land = false;
        if (hooked && !land && mod::HeroFusionOn() && c.objectType == mod::kFusionBorderGate) {
            mod::NoteChange("HeroFusion: canLand on a Border Gate");
            land = true;
        }
        return land;
    }
    // borderTentVisitFlags[colour] (game+0x4e364) unchecked: a colour past 7 (hacked maps) reads the next fields, a
    // negative one the game's bytes before the flags (DI-Q8-3). nullopt: not reproduced (bad set).
    std::optional<uint8_t> KeymasterVisits(int32_t sub);
    // SoD_SP's HeroFusion in testPossibleDirections (single player). 0x4b25b2 (handler 0x1001bed0), a destination
    // whose type is HERO: the current player's current hero (not the searching one) in a boat and the cell water with a
    // hero out of a boat on it skips the direction.
    bool FusionSkipHeroCell(const map::MapCell& toCell);
    std::optional<int32_t> Mobility(const game::HeroState& h, bool boat) {
        game::HeroState copy = h;
        copy.flags = boat ? (h.flags | hero_flag::kInBoat) : (h.flags & ~hero_flag::kInBoat);
        const std::optional<int32_t> v = game::CalcMaxMovement(copy, *w.tables, *w.heroWorld);
        if (!v) bad = true;
        return v;
    }
    bool Wears(const game::HeroState& h, int artifact) { return game::WearsArtifact(h, artifact, *w.tables); }

    // aiValueOfEvent(hero, pos) through the input (types 4 and above).
    int32_t Value(const game::HeroState& h, uint32_t pos) {
        if (!w.ai || !w.ai->valueOfEvent) {
            bad = true;
            return 0;
        }
        const std::optional<int32_t> v = w.ai->valueOfEvent(h, pos);
        if (!v) bad = true;
        return v ? *v : 0;
    }
    int32_t SpellTerrain(const game::HeroState& h) {
        const std::optional<int32_t> t = SpecialSpellTerrain(h, *w.body, *w.objects, under);
        if (!t) bad = true;
        return t ? *t : -1;
    }
    int32_t Expertise(const game::HeroState& h, int32_t spell) {
        const std::optional<int32_t> e = SpellExpertise(h, spell, SpellTerrain(h), *w.tables);
        if (!e) bad = true;
        return e ? *e : 0;
    }
    // The mana a spell needs before the AI considers it: its cost plus 20.
    bool AffordsSpell(const game::HeroState& h, int32_t spell) {
        const std::optional<int32_t> c = SpellCost(h, spell, nullptr, SpellTerrain(h), *w.tables);
        if (!c) {
            bad = true;
            return false;
        }
        return *c + 20 <= h.spellPoints;
    }
    // The movement points of a Dimension Door or a Town Portal: 200 at expert level, else 300.
    int32_t SpellStep(const game::HeroState& h, int32_t spell) { return Expertise(h, spell) != 3 ? 300 : 200; }
    // The AI player of the hero's owner (0..7).
    const AiPlayer* OwnerAi(const game::HeroState& h) {
        if (!w.ai || h.owner < 0 || h.owner > kLastPlayer) {
            bad = true;
            return nullptr;
        }
        return &w.ai->players[size_t(h.owner)];
    }

    int FindMonster(uint32_t pos, uint32_t& out, uint32_t exclude);
    void Clear(int32_t maxLayer, int32_t levels);
    void Push(const PathCell& from, PathCell& to, uint32_t dir, int32_t step, int32_t limit, int32_t value, uint32_t guard,
              uint32_t entrance);
    void Directions(const game::HeroState& h, const PathCell& from, int32_t avail, int32_t limit, uint8_t zoc,
                    uint32_t monster, int32_t level, int32_t type, int32_t native);
    bool AdjacentMonster(const game::HeroState& h, PathCell& c, int32_t type);
    bool HostileTrigger(const game::HeroState& h, PathCell& c);
    bool EnterTrigger(const game::HeroState& h, PathCell& c, int32_t limit, int32_t type);
    void EnterLith(const game::HeroState& h, const std::vector<uint32_t>& exits, int32_t exitType, uint32_t exclude,
                   PathCell& c, int32_t limit, int32_t type);
    void EnterGate(const PathCell& c, const map::MapCell& gate, int32_t limit);
    void EnterTown(const game::HeroState& h, int32_t town, const PathCell& c, int32_t limit, int32_t type);
    void CheckTownPortal(const game::HeroState& h, const PathCell& c, int32_t limit);
    std::optional<bool> GateBuildable(const game::TownState& t, bool needed);
    int32_t ShipCost(const game::HeroState& h, uint32_t pos);
};

int Search::FindMonster(uint32_t pos, uint32_t& out, uint32_t exclude) {
    // Inlined here: advManager::findAdjacentMonster GOG 0x41a460 (its body; FindAdjacentMonster wraps it)
    const int32_t x = PointX(pos), y = PointY(pos), z = PointZ(pos);
    const int32_t xs = x - 1 > 0 ? x - 1 : 0, xe = x + 2 < W() ? x + 2 : W();
    int32_t ys = y - 1 > 0 ? y - 1 : 0;
    const int32_t ye = y + 2 < H() ? y + 2 : H();
    const map::MapCell& center = MapCell(x, y, z);
    const bool water = center.terrain == kTerrainWater;
    if (CellIsTrigger(center) && !ExitTop(center)) ys = y;
    for (int32_t cx = xs; cx < xe; ++cx)
        for (int32_t cy = ys; cy < ye; ++cy) {
            const map::MapCell& c = MapCell(cx, cy, z);
            if (bad) return map::kNotReproduced;
            if (c.objectType != kMonster || !(c.flags & cell_flag::kTrigger) || (c.terrain == kTerrainWater) != water) continue;
            if (cx == PointX(exclude) && cy == PointY(exclude) && !(((exclude ^ pos) >> kPointYShift) & kPointLevelOfHigh)) continue;
            out = (out & ~kPointMask) | uint32_t(cx & kPointCoordBits) | uint32_t(cy & kPointCoordBits) << kPointYShift | (pos & kPointZMask);
            return 1;
        }
    return bad ? map::kNotReproduced : 0;
}

// searchArray::clear(maxLayer, 0, levels): the lists emptied, then for every level z < levels and layer 0..maxLayer the
// rows y0..y1 − 1 of the rectangle zeroed (x0..x1 − 1 of each, as one block from the row's x0).
void Search::Clear(int32_t maxLayer, int32_t levels) {
    s.open.clear();
    s.path.clear();
    s.fresh.clear();
    const int32_t width = s.x1 - s.x0;
    if (width <= 0) return;
    for (int32_t z = 0; z < levels; ++z)
        for (int32_t layer = 0; layer <= maxLayer; ++layer)
            for (int32_t y = Sx10(uint32_t(s.y0)); y < s.y1; ++y) {
                if (y >= 512) {  // the 10-bit row counter wraps: the original never ends
                    bad = true;
                    return;
                }
                const int64_t first = RecordIndex(layer != 0, Sx10(uint32_t(s.x0)), y, z);
                if (!s.allocated || first < 0 || first + width > int64_t(s.cells.size())) {
                    bad = true;
                    return;
                }
                // A zeroed record (PathCell{}) for the whole row at once: one memset of the row, not a loop of
                // record stores (a tenth of an AI test's time); the padding bytes are zeroed too.
                static_assert(std::is_trivially_copyable_v<PathCell>);
                std::memset(&s.cells[size_t(first)], 0, sizeof(PathCell) * size_t(width));
            }
}

// searchArray::pushPoint GOG 0x4b1a70 (from, to, dir, step, limit, value, guard, entrance): `to` (the caller's record)
// becomes the record of its cell when it is better than what the cell holds, and enters the open list.
void Search::Push(const PathCell& from, PathCell& to, uint32_t dir, int32_t step, int32_t limit, int32_t value,
                  uint32_t guard, uint32_t entrance) {
    const int32_t total = int32_t(from.cost) + step;
    const int32_t order = int32_t(to.order) - int32_t(to.cost) + total;
    const int32_t x = PointX(to.pos), y = PointY(to.pos);
    if (x < 0 || x >= W() || y < 0 || y >= H()) return;
    if (x < s.x0 || x >= s.x1 || y < s.y0 || y >= s.y1) return;
    to.parent = from.pos;
    to.flags = ((from.flags & kCellGoesOn) << 1) | (to.flags & ~kCellParentStops);
    if (to.flags & kCellDoor) {  // Dimension Door
        if ((to.flags & kCellGoesOn) && entrance) return;
        if (!(from.flags & kCellGoesOn)) {
            to.parent = from.parent;
            to.flags |= kCellParentStops;
        }
        const int32_t dx = x - PointX(to.parent), dy = y - PointY(to.parent);
        if (std::abs(dx) > 9 || std::abs(dy) > 8) return;
        to.flags = (to.flags & ~kCellDoorOffset) | (uint32_t((dy & 0x1f) << 5 | (dx & 0x1f)) << kCellDoorOffsetShift);
    } else {
        to.flags &= ~kCellDoorOffset;
    }
    int32_t danger = 0;
    if (s.dangerMap) {
        const int64_t i = (int64_t(PointZ(to.pos)) * H() + y) * W() + x;
        if (i < 0 || i >= int64_t(s.dangerMap->size())) {
            bad = true;
            return;
        }
        danger = (*s.dangerMap)[size_t(i)];
        if (total > s.movement) {
            const int32_t had = from.danger;
            danger = danger < had ? danger : had;
            if (danger <= -500000000) return;
        }
    }
    const uint32_t layer = Layer(to.flags);
    PathCell& cell = Record(layer, x, y, PointZ(to.pos));
    if (bad) return;
    const int32_t newValue = total > s.movement ? danger + value : value;
    bool forced = false;
    const bool reached = (cell.flags & kCellReached) != 0;
    if (reached) {
        int32_t had = cell.value;
        if (int32_t(cell.cost) > s.movement) had += cell.danger;
        if (had > newValue) return;
        if (had < newValue)
            forced = true;
        else if (order >= int32_t(cell.order))
            return;
    }
    if (total > limit && limit > 0 && !forced) {
        s.limitReached = 1;
        return;
    }
    if (reached) {
        to.flags = ((cell.flags ^ to.flags) & kCellNoMagic) ^ to.flags;
    } else {
        to.flags &= ~kCellNoMagic;
        if (s.dimensionDoor || s.summonBoat || s.canFly || s.canWaterWalk) {
            const std::optional<int32_t> special = SpecialTerrain(MapCellAt(to.pos), *w.objects, under);
            if (!special) {
                bad = true;
                return;
            }
            if (*special == kCursedGround || *special == kGarrison) to.flags |= kCellNoMagic;
        }
    }
    if (s.open.size() >= 500) s.open.pop_back();
    const int32_t n = int32_t(s.open.size());
    int32_t lo = 0, hi = n, mid = n >> 1;
    if (n > 0) {
        do {
            const PathCell& e = s.open[size_t(mid)];
            int32_t ev = e.value;
            if (int32_t(e.cost) > s.movement) ev += e.danger;
            if (ev < newValue || (ev == newValue && order < int32_t(e.order)))
                lo = mid + 1;
            else
                hi = mid;
            mid = (lo + hi) >> 1;
        } while (hi > lo);
    }
    to.flags = (to.flags & ~kCellDirection) | (dir & 0xf) << kCellDirectionShift;
    to.cost = uint16_t(total);
    to.order = uint16_t(order);
    to.value = value;
    to.danger = danger;
    to.flags = (to.flags & ~kCellEntrance) | (entrance & 1) << 1;
    to.flags |= kCellReached;
    to.guard = guard;
    s.open.insert(s.open.begin() + mid, to);
    if (!(cell.flags & kCellReached) && (to.flags & kCellGoesOn)) s.fresh.push_back(uint32_t(&cell - s.cells.data()));
    cell = to;
}

// Search::KeymasterVisits and FusionSkipHeroCell: see their declarations.
std::optional<uint8_t> Search::KeymasterVisits(int32_t sub) {
    std::optional<uint8_t> visited;
    if (sub >= 0 && sub < game::kPlayerCount) {
        visited = w.keymasters[size_t(sub)];
    } else if (sub >= game::kPlayerCount && w.visits) {
        visited = KeymasterByte(*w.visits, sub);
    } else if (sub < 0 && w.scenario && w.visits) {
        // MOVSX of the subtype word: a negative colour reads the game's bytes before the flags (DI-Q8-3).
        const map::ScenarioTail tail{w.randomArtifacts, const_cast<VisitState*>(w.visits)};
        if (const uint8_t* b = map::GameTailByte(*w.scenario, tail, kGameKeymasters + sub)) visited = *b;
    }
    if (!visited) bad = true;
    return visited;
}

bool Search::FusionSkipHeroCell(const map::MapCell& toCell) {
    const int32_t current = w.currentHero ? *w.currentHero : -1;
    if (current == -1) return false;  // game::getHero(-1): NULL
    const game::HeroState& ch = Hero(uint32_t(current));
    if (bad) return false;
    if (!(ch.flags & hero_flag::kInBoat) || int8_t(toCell.terrain) != kTerrainWater) return false;
    if (int32_t(toCell.setup) == -1) return false;
    const game::HeroState& occ = Hero(toCell.setup);
    if (bad) return false;
    if (occ.flags & hero_flag::kInBoat) return false;
    mod::NoteChange("HeroFusion: a boat onto a hero's water cell");
    return true;
}

// searchArray::testPossibleDirections GOG 0x4b2300 (hero, from, avail, limit, zoc, monster, level, type, native) for
// types 0..3 (the spell flags 0x14..0x17 are 0 and the type-4 branches are not taken).
void Search::Directions(const game::HeroState& h, const PathCell& from, int32_t avail, int32_t limit, uint8_t zoc,
                        uint32_t monster, int32_t level, int32_t type, int32_t native) {
    // Inlined here: advManager::getCell GOG 0x412bd0 (AdvCell: cell 0 for an invalid point)
    const map::MapCell& fromCell = AdvCell(from.pos);
    const int32_t fromTerrain = int8_t(fromCell.terrain);
    int32_t nomads = 0;  // Inlined here: armyGroup::getCreatureTotal GOG 0x44adc0 (Nomads)
    for (int k = 0; k < game::kArmySlotCount; ++k)
        if (h.armyTypes[k] == kNomad) nomads = int32_t(uint32_t(nomads) + uint32_t(h.armyCounts[k]));
    const uint8_t sand = nomads > 0;
    for (uint32_t d = 0; d < 8; ++d) {
        if (bad) return;
        const Direction dir = kDirections[d];
        PathCell to = from;
        to.pos = (to.pos & ~kPointXMask) | uint32_t((PointX(from.pos) + dir.dx) & kPointCoordBits);
        to.pos = (to.pos & ~kPointYMask) | uint32_t((PointY(from.pos) + dir.dy) & kPointCoordBits) << kPointYShift;
        if (!Valid(to.pos)) continue;
        if (zoc && !SamePoint(to.pos, monster)) continue;
        map::MapCell& toCell = AdvCell(to.pos);
        to.flags |= kCellGoesOn;
        uint8_t stop = 0, blocked = 0, needBoat = 0;
        if ((from.flags & kCellDoor) && (from.flags & kCellGoesOn)) to.flags &= ~kCellDoor;
        const int32_t toTerrain = int8_t(toCell.terrain);
        int32_t cost = 0;
        if (toTerrain == kTerrainRock) {
            to.flags &= ~kCellGoesOn;
            to.order = uint16_t(to.order + 100);
            stop = 1;
        } else if (to.flags & kCellDoor) {
            to.order = uint16_t(to.order + 100);
        } else {
            std::optional<int32_t> c;
            if (from.flags & kCellBoat)
                c = TerrainCost(fromCell, d, avail, level, 0, -1, -1, -1, sand);
            else
                c = TerrainCost(fromCell, d, avail, level, int8_t(toCell.road), (to.flags & kCellFly) ? s.flyLevel : -1,
                                (to.flags & kCellWaterWalk) ? s.waterWalkLevel : -1, native, sand);
            if (!c) return;
            cost = *c;
        }
        if (cost <= int32_t(from.left)) {
            to.left = uint16_t(from.left - cost);
        } else {
            if (!(from.flags & kCellGoesOn)) continue;
            to.left = uint16_t((from.flags & kCellBoat) ? s.maxWater : s.maxLand);  // a new day
            if (to.flags & (kCellFly | kCellWaterWalk)) {
                const std::optional<int32_t> c =
                    TerrainCost(fromCell, d, avail, level, int8_t(toCell.road), -1, -1, native, sand);
                if (!c) return;
                cost = *c;
            }
            to.flags &= ~(kCellFly | kCellWaterWalk);
        }
        if (toCell.flags & cell_flag::kBlocked) {
            blocked = 1;
            to.flags &= ~kCellGoesOn;
        }
        if (!(VisionAt(to.pos) & w.playerBit) && type != kSearchAiEnemy) {  // unexplored
            const SearchWorld::Player& p = w.players[size_t(w.currentPlayer & 7)];
            // Inlined here: playerData::isHuman GOG 0x4bada0 (g_currentPlayer's).
            if (p.isHuman || (!(VisionAt(from.pos) & w.playerBit) && p.townCount > 0)) {
                blocked = 1;
                to.flags &= ~kCellGoesOn;
            }
        }
        if (toCell.objectType == kSanctuary && (toCell.flags & cell_flag::kTrigger) && type == kSearchAiEnemy) {
            blocked = 1;
            to.flags &= ~kCellGoesOn;
        }
        const uint32_t bit = 1u << d;
        if ((bit & kUpDirections) && CellIsTrigger(fromCell) && !ExitTop(fromCell)) blocked = 1;  // up out of an object
        if ((bit & kDownDirections) && CellIsTrigger(toCell) && !ExitTop(toCell)) continue;      // down into an object
        if (bad) return;
        if (toTerrain == kTerrainWater) {
            if (from.flags & kCellBoat) {
                if (toCell.objectType == kBoat && (toCell.flags & cell_flag::kTrigger)) {
                    stop = 1;
                    to.flags &= ~kCellGoesOn;
                }
                if (fromTerrain == kTerrainWater && dir.dx != 0 && dir.dy != 0) {  // no diagonal past a coast
                    const int32_t fx = PointX(from.pos), fy = PointY(from.pos), fz = PointZ(from.pos);
                    const int32_t nx = Sx10(uint32_t((fx + dir.dx) & kPointCoordBits)), ny = Sx10(uint32_t((fy + dir.dy) & kPointCoordBits));
                    if (MapCell(nx, fy, fz).terrain != kTerrainWater || MapCell(fx, ny, fz).terrain != kTerrainWater) stop = 1;
                }
            } else {
                const uint16_t entrance = toCell.flags & cell_flag::kTrigger;
                const int32_t t = toCell.objectType;
                if (!(entrance && (t == kHero || t == kBoat || t == kShipwreck))) {
                    if (entrance)
                        blocked = 1;
                    else
                        needBoat = 1;
                    to.flags &= ~kCellGoesOn;
                }
                if (from.flags & kCellDoor) {
                    stop = 1;
                    to.flags &= ~kCellGoesOn;
                }
            }
        } else if (from.flags & kCellBoat) {  // landing
            if (from.flags & kCellDoor) {
                stop = 1;
                to.flags &= ~kCellGoesOn;
            }
            if (toCell.objectType != kAnchorPoint) {
                stop = 1;
                to.flags &= ~kCellGoesOn;
            } else if ((to.flags & kCellGoesOn) && type >= kSearchAi) {  // the AI lands with what is left today (or a new day's)
                cost = int32_t(from.left) < cost ? s.maxWater + int32_t(from.left) : int32_t(from.left);
                to.flags &= ~(kCellBoat | kCellFly | kCellWaterWalk);
                to.left = uint16_t(s.maxLand);
            }
        }
        if (toCell.objectType == kHero && mod::HeroFusionSp()) {  // LoHook 0x4b25b2
            const bool skip = FusionSkipHeroCell(toCell);
            if (bad) return;
            if (skip) continue;
        }
        if (toCell.objectType == kHero && (toCell.flags & cell_flag::kTrigger)) {
            const game::HeroState& o = Hero(toCell.setup);
            if (bad) return;
            if (o.objectBelowFlag && o.objectTypeUnder == kSanctuary && o.owner != h.owner) {  // a hero in a sanctuary
                blocked = 1;
                to.flags &= ~kCellGoesOn;
            }
        }
        // The AI's searches: a hostile hero, garrison or monster it would not fight blocks; a monster next to the way
        // stops it (both may lower the value). Then the spells where the way stops or is blocked, and boats where the
        // way needs one.
        enum { kTryDoor, kTryFly, kBoatCheck } step = kBoatCheck;
        if ((toCell.flags & cell_flag::kTrigger) && type >= kSearchAi &&
            (toCell.objectType == kHero || toCell.objectType == kGarrison || toCell.objectType == kMonster)) {
            if (!HostileTrigger(h, to)) {
                blocked = 1;
                to.flags &= ~kCellGoesOn;
            }
            if (bad) return;
        }
        if (blocked) {
            step = stop ? kTryDoor : kTryFly;
        } else if (stop) {
            step = kTryDoor;
        } else if (type >= kSearchAi) {
            const bool monsterNear = AdjacentMonster(h, to, type);
            if (bad) return;
            if (monsterNear) {
                to.flags &= ~kCellGoesOn;
                step = kTryFly;
            }
        }
        if (step == kTryDoor) {
            if (!(to.flags & kCellDoor)) {
                if (!s.dimensionDoor || !(from.flags & kCellGoesOn) || (from.flags & kCellNoMagic)) continue;
                to.order = uint16_t(to.order + 500);
                to.flags |= kCellDoor;
                cost = SpellStep(h, kSpellDimensionDoor);
            }
            if (blocked) step = kTryFly;
        }
        if (step == kTryFly && !(to.flags & (kCellFly | kCellDoor))) {
            if (!(from.flags & kCellGoesOn) || (from.flags & kCellNoMagic)) continue;
            if (!s.canFly && !s.dimensionDoor) continue;
            to.order = uint16_t(to.order + 500);
            if (s.dimensionDoor) {
                to.flags |= kCellDoor;
                cost = SpellStep(h, kSpellDimensionDoor);
            } else {
                if (from.flags & kCellBoat) continue;
                to.flags |= kCellFly;
                const std::optional<int32_t> c = TerrainCost(fromCell, d, avail, level, int8_t(toCell.road), s.flyLevel,
                                                             (to.flags & kCellWaterWalk) ? s.waterWalkLevel : -1, native, sand);
                if (!c) return;
                cost = *c;
                to.left = uint16_t(s.maxLand - cost);
            }
        }
        if (bad) return;
        if (needBoat && !(to.flags & (kCellFly | kCellWaterWalk | kCellDoor))) {
            if (!(from.flags & kCellGoesOn)) continue;
            if (!(toCell.flags & cell_flag::kTrigger) &&
                ((s.summonBoat && !(from.flags & kCellNoMagic) && !mod::NoBoatSummonOnEvent(toCell.objectType)) ||  // 0x4b2855
                 (toCell.flags & cell_flag::kCanBuildShip))) {
                // A boat: summoned (Summon Boat) or bought (cell flag kCanBuildShip: a shipyard's boat cell).
                PathCell boat = to;
                boat.flags |= kCellGoesOn | kCellBoat;
                const std::optional<int32_t> c = TerrainCost(fromCell, d, avail, level, 0, -1, -1, -1, sand);
                if (!c) return;
                int32_t boatCost = *c;
                boat.order = uint16_t(boat.order + 500);
                if (!s.summonBoat || (from.flags & kCellNoMagic)) boat.value += ShipCost(h, boat.pos);
                if (bad) return;
                if (s.aiSearch) {  // boarding takes what is left today (or a new day's)
                    boatCost = int32_t(from.left) < boatCost ? s.maxLand + int32_t(from.left) : int32_t(from.left);
                    boat.flags &= ~(kCellFly | kCellWaterWalk);
                    boat.left = uint16_t(s.maxWater);
                }
                Push(from, boat, d, boatCost, limit, boat.value, boat.guard, 0);
                if (bad) return;
            }
            if (from.flags & kCellNoMagic) continue;
            if (s.dimensionDoor) {
                to.order = uint16_t(to.order + 500);
                to.flags |= kCellDoor;
                cost = SpellStep(h, kSpellDimensionDoor);
            } else {
                if (from.flags & kCellBoat) continue;
                if (!s.canFly && !s.canWaterWalk) continue;
                std::optional<int32_t> c;
                // SoD_SP's AICheats (LoHook 0x4b2991): the one spell the hero has, whatever the levels.
                const int choice = mod::AiCheatsSpellOfTwo(s.canFly, s.canWaterWalk);
                if (choice == 2 || (choice == 0 && s.flyLevel <= s.waterWalkLevel)) {  // the better of the two levels
                    if (!Wears(h, kBootsOfLevitation)) to.order = uint16_t(to.order + 500);  // Boots of Levitation
                    to.flags |= kCellWaterWalk;
                    c = TerrainCost(fromCell, d, avail, level, int8_t(toCell.road), (to.flags & kCellFly) ? s.flyLevel : -1,
                                    s.waterWalkLevel, native, sand);
                } else {
                    if (!Wears(h, kAngelWings)) to.order = uint16_t(to.order + 500);  // Angel Wings
                    to.flags |= kCellFly;
                    c = TerrainCost(fromCell, d, avail, level, int8_t(toCell.road), s.flyLevel,
                                    (to.flags & kCellWaterWalk) ? s.waterWalkLevel : -1, native, sand);
                }
                if (!c) return;
                cost = *c;
                to.left = uint16_t(s.maxLand - cost);
            }
            if (bad) return;
        }
        bool stopsHere = true;  // the cell's object may be stood on (or passed through) by this record
        if (!(from.flags & kCellGoesOn) && (toCell.flags & cell_flag::kTrigger)) {
            bool keyVisited = false;
            if (toCell.objectType == mod::kFusionBorderGate && mod::HeroFusionSp()) {
                // SoD_SP's LoHook 0x4b2a5c (handler 0x1001bc80): a gate whose keymaster the current player visited
                // skips the blocksLanding test. Else the handler skips the direction (no record at all) when
                // advManager::getCell of the source record's *address* taken as a point (a SoD_SP bug) is a hero's
                // cell. Such an address (bits 26-29 the level) is a valid point only by chance: getCell's invalid
                // point gives cell (0, 0, 0), which is what is read here.
                const std::optional<uint8_t> v = KeymasterVisits(toCell.objectSubtype);
                if (!v) return;
                keyVisited = (*v & w.playerBit) != 0;
                if (keyVisited) {
                    mod::NoteChange("HeroFusion: a visited Border Gate");
                } else if (MapCell(0, 0, 0).objectType == kHero) {
                    mod::NoteChange("HeroFusion: a Border Gate with a hero at (0, 0, 0)");
                    continue;
                }
            }
            if (!keyVisited && mod::BlocksLanding(toCell.objectType, Traits(toCell.objectType).cannotEnter)) stopsHere = false;
            if (toCell.objectType == kTown) stopsHere = false;
        }
        if (!stopsHere) {
            // no record
        } else {
            Push(from, to, d, cost, limit, to.value, to.guard, (toCell.flags >> cell_flag::kTriggerShift) & 1);
        }
        if ((to.flags & (kCellFly | kCellDoor)) && (toCell.flags & cell_flag::kTrigger) && (to.flags & kCellGoesOn)) {
            to.flags &= ~kCellGoesOn;
            Push(from, to, d, cost, limit, to.value, to.guard, 0);
        }
    }
}

// check_adjacent_monster GOG 0x56a360 (hero, record, type): in a monster's zone (vision bit 0x100) with a monster next
// to the cell (findAdjacentMonster; out starts as the hero pointer, so its unused bits are garbage). Type 3: blocked.
// Above 3: the monster's value (aiValueOfEvent) — blocked at −500000000 or below, a negative value is added to the
// record's and the monster becomes its guard.
bool Search::AdjacentMonster(const game::HeroState& h, PathCell& c, int32_t type) {
    if (!(VisionAt(c.pos) & kVisionMonsterZone)) return false;
    uint32_t out = 0;
    const int r = FindMonster(c.pos, out, c.guard);
    if (r == map::kNotReproduced) bad = true;
    if (r != 1) return false;
    if (type == kSearchAiEnemy) return true;
    const int32_t v = Value(h, out);
    if (bad) return false;
    if (v <= -500000000) return true;
    if (v < 0) {
        c.guard = out;
        c.value += v;
    }
    return false;
}

// searchArray::enterHostileTrigger GOG 0x56aad0 (hero, record): the record's cell is a hostile hero, garrison or
// monster (types above 3). Unless it is the record's guard already, its value (aiValueOfEvent): false at −500000000 or
// below, a negative value is added and the cell becomes the guard.
bool Search::HostileTrigger(const game::HeroState& h, PathCell& c) {
    if (SamePoint(c.guard, c.pos)) return true;
    const int32_t v = Value(h, c.pos);
    if (bad) return true;
    if (v <= -500000000) return false;
    if (v < 0) {
        c.guard = c.pos;
        c.value += v;
    }
    return true;
}

// aiGetShipCost GOG 0x431160 (hero, pos).
int32_t Search::ShipCost(const game::HeroState& h, uint32_t pos) {
    if (h.owner < 0 || h.owner > kLastPlayer || !w.ai || !w.ai->costs) {
        bad = true;  // players[owner] past the players
        return 0;
    }
    const SearchWorld::Player& player = w.players[size_t(h.owner)];
    const AiPlayer& ai = w.ai->players[size_t(h.owner)];
    int32_t cost[game::kResourceCount] = {};
    bool priced = false;
    for (int32_t i = 0; i < player.townCount; ++i) {
        // townIds[i] unchecked: a hacked count reads the record's next fields (map::PlayerTownAt).
        const std::optional<int8_t> slot = map::PlayerTownAt(player.towns, h.owner, i);
        if (!slot) {
            bad = true;
            return 0;
        }
        const game::TownState& t = Town(*slot);
        if (bad) return 0;
        if (int32_t(t.boatX) == PointX(pos) && int32_t(t.boatY) == PointY(pos) && int32_t(t.z) == PointZ(pos)) {
            if (!(t.builtIncluded & game::BuildingBit(kShipyardBuilding))) {  // the shipyard is not built: its cost too
                const std::optional<game::ResourceCost> c = game::BuildCost(t, kShipyardBuilding, *w.ai->costs);
                if (!c) {
                    bad = true;
                    return 0;
                }
                for (int k = 0; k < game::kResourceCount; ++k) cost[k] = c->r[k];
            }
            priced = true;
            break;
        }
    }
    if (!priced) {
        for (const uint32_t p : ai.shipyards) {
            if (((p >> kPointYShift) ^ (pos >> kPointYShift)) & kPointLevelOfHigh) continue;  // another level
            const map::MapCell& cell = MapCellAt(p);
            if (bad) return 0;
            if (int32_t((cell.setup >> 8) & 0xff) == PointX(pos) && int32_t((cell.setup >> 16) & 0xff) == PointY(pos)) {
                priced = true;
                break;
            }
        }
        if (!priced) return -200000;
    }
    cost[kGold] += 1000;
    cost[kWood] += 10;
    return -AiResourceCost(ai, cost);
}

// searchArray::enter_trigger(hero, record, limit, type): whether the way goes on from an entrance record.
bool Search::EnterTrigger(const game::HeroState& h, PathCell& c, int32_t limit, int32_t type) {
    // Inlined here: advManager::getCell GOG 0x412bd0 (AdvCell: cell 0 for an invalid point)
    const map::MapCell& cell = AdvCell(c.pos);
    const int32_t t = cell.objectType;
    if (type == 0 && t != kGarrison && t != kBorderGate) return false;
    switch (t) {
    case kBoat: {  // the AI boards a boat (with what is left today) and goes on at sea
        if (c.flags & kCellBoat) return false;
        if (type < kSearchAi) return false;
        if (s.aiSearch) {
            c.cost = uint16_t(c.cost + c.left);
            c.left = uint16_t(s.maxWater);
            c.flags &= ~(kCellFly | kCellWaterWalk);
        }
        c.flags |= kCellBoat;
        Record(Layer(c.flags), PointX(c.pos), PointY(c.pos), PointZ(c.pos)).flags |= kCellBoat;
        return !bad;
    }
    case kBorderGuard:
        if (type < kSearchAi) return false;
        [[fallthrough]];
    case kBorderGate: {  // the keymaster's tent visited by the current player
        const std::optional<uint8_t> visited = KeymasterVisits(cell.objectSubtype);
        if (!visited) return false;
        return (*visited & w.playerBit) != 0;
    }
    case kGarrison: {
        if (cell.setup >= w.objects->garrisons.size()) {
            bad = true;
            return false;
        }
        if (SameTeam(int8_t(w.objects->garrisons[cell.setup].owner), h.owner)) return true;
        return type >= kSearchAi;
    }
    case kHero: {
        if (cell.setup >= w.heroOwner.size()) {
            bad = true;
            return false;
        }
        if (SameTeam(w.heroOwner[cell.setup], h.owner)) return false;
        if (type == kSearchAiEnemy) return true;
        return type >= kSearchAi;
    }
    case kMonolithExit:  // wzx_HW (0x56b270): an exit is searched as an entrance
        if (!mod::HdAiRules()) return !mod::BlocksLanding(t, Traits(t).cannotEnter);
        [[fallthrough]];
    case kMonolithEntrance:
    case kMonolithTwoWay:
    case kWhirlpool: {
        if (type < kSearchAiEnemy) return false;
        const std::vector<uint32_t>* exits = &w.whirlpools;
        std::vector<uint32_t> gatePairs;
        // SoD_SP's HiHook on searchArray::enterLith (0x56a6d0, handler 0x10014ec0): in single player a monolith of a
        // WoG subtype (8+) under the record leads to the map's entrances of that subtype, none excluded
        // (mod::WogLithExits; not for whirlpools). The pool is then not read.
        std::vector<uint32_t> wogExits;
        const bool oneWay = t == kMonolithEntrance || t == kMonolithExit;
        const int32_t exitType = oneWay ? kMonolithExit : t;
        const int wog =
            mod::WogLithExits(*w.body, w.heroes, mod::WogLithCellOfPoint(*w.body, c.pos), exitType, false, wogExits);
        if (wog == mod::kWogLithBad) {
            bad = true;
            return false;
        }
        if (wog == 1) {
            EnterLith(h, wogExits, exitType, 0xfffffffeu, c, limit, type);
            return false;
        }
        if (t != kWhirlpool) {
            // The teleport pools indexed with the signed subtype unchecked (as randomizeEvents' PushTeleport): one
            // run of 4-byte vectors, slots 0..7 two-way, 8..15 one-way exits, 16 whirlpools, 17 the gates' positions,
            // 18 their pairs (read as points). Further out (the event records' pointers) or below: refused.
            const int32_t slot = (oneWay ? 8 : 0) + cell.objectSubtype;
            if (slot >= 0 && slot < 8) exits = &w.twoWay[size_t(slot)];
            else if (slot >= 8 && slot < 16) exits = &w.oneWayExits[size_t(slot - 8)];
            else if (slot == 16) exits = &w.whirlpools;
            else if (slot == 17 && w.gates) exits = &w.gates->positions;
            else if (slot == 18 && w.gates) {
                gatePairs.assign(w.gates->exits.begin(), w.gates->exits.end());
                exits = &gatePairs;
            } else {
                bad = true;
                return false;
            }
        }
        EnterLith(h, *exits, exitType, oneWay ? 0xffffffffu : cell.setup, c, limit, type);
        return false;
    }
    case kMonster:
        return type >= kSearchAi;
    case kTown:
        if (type < kSearchAiEnemy) return false;
        if (AdjacentMonster(h, c, type)) return false;
        if (bad) return false;
        EnterTown(h, int32_t(cell.setup), c, limit, type);
        return true;
    case kSubterraneanGate:
        if (type < kSearchAiEnemy) return false;
        if (c.cost != 0 && AdjacentMonster(h, c, type)) return false;
        if (bad) return false;
        EnterGate(c, cell, limit);
        return false;
    case kQuestGuard: {  // the AI passes one it has not visited, or one whose quest the hero fulfils (paying)
        if (type < kSearchAi) return false;
        const SearchAi* ai = w.ai;
        if (!ai || !ai->questGuards || cell.setup >= ai->questGuards->size()) {
            bad = true;
            return false;
        }
        const map::QuestGuard& guard = (*ai->questGuards)[cell.setup];
        if (guard.quest == -1) return false;  // no quest
        if (!ai->quests || !ai->questStates || guard.quest < 0 || size_t(guard.quest) >= ai->quests->size() ||
            size_t(guard.quest) >= ai->questStates->size()) {
            bad = true;
            return false;
        }
        const map::Quest& quest = (*ai->quests)[size_t(guard.quest)];
        if (QuestHasExpired(quest, ai->date)) return false;
        const uint8_t bit = uint8_t(1u << (uint8_t(h.owner) & 31));
        if (!(bit & guard.visited)) return true;
        const bool owned = h.owner >= 0 && h.owner <= 7;
        const std::optional<bool> done =
            QuestIsSatisfied(quest, (*ai->questStates)[size_t(guard.quest)], h,
                             owned ? &ai->players[size_t(h.owner)].resources : nullptr);
        if (!done) {
            bad = true;
            return false;
        }
        if (!*done) return false;
        const std::optional<int32_t> pay = QuestAiPaymentValue(quest, h.owner, *w.tables->creatures,
                                                               owned ? &ai->players[size_t(h.owner)] : nullptr,
                                                               ai->valueOfArtifact);
        if (!pay) {
            bad = true;
            return false;
        }
        c.value -= *pay;
        return true;
    }
    default:
        return !mod::BlocksLanding(t, Traits(t).cannotEnter);
    }
}

// searchArray::enterLith(hero, exits, exitType, exclude, record, limit, type): a record at every exit (an entrance of
// exitType other than `exclude`, or a hero not of the team standing on one). Above type 3 (not for two-way monoliths)
// the lowest value of the monsters next to the exits is added to every exit's value (one at −500000000 or below: no
// records) and each exit's own adjacent monster becomes its guard.
void Search::EnterLith(const game::HeroState& h, const std::vector<uint32_t>& exits, int32_t exitType, uint32_t exclude,
                       PathCell& c, int32_t limit, int32_t type) {
    if (c.cost > 0 && AdjacentMonster(h, c, type)) return;
    if (bad) return;
    const int32_t n = int32_t(exits.size());
    const bool valued = type >= kSearchAi && exitType != kMonolithTwoWay;
    int32_t adjust = 0;
    if (valued)
        for (int32_t i = 0; i < n; ++i) {
            const uint32_t p = exits[size_t(i)];
            const map::MapCell& cell = MapCellAt(p);
            if (bad) return;
            if (cell.objectType != exitType || cell.setup == exclude || !(cell.flags & cell_flag::kTrigger)) continue;
            uint32_t monster = 0;
            const int r = FindMonster(p, monster, c.guard);
            if (r == map::kNotReproduced) {
                bad = true;
                return;
            }
            if (r != 1) continue;
            const int32_t v = Value(h, monster);
            if (bad) return;
            if (v <= -500000000) return;
            if (v < adjust) adjust = v;
        }
    PathCell to = c;
    for (int32_t i = 0; i < n; ++i) {
        if (bad) return;
        const uint32_t p = exits[size_t(i)];
        const map::MapCell& cell = MapCellAt(p);
        if (cell.objectType == kHero) {
            const game::HeroState& o = Hero(cell.setup);
            if (bad) return;
            if (SameTeam(o.owner, h.owner)) continue;
        } else if (cell.objectType != exitType || cell.setup == exclude || !(cell.flags & cell_flag::kTrigger)) {
            continue;
        }
        uint32_t guard = c.guard;
        if (valued && FindMonster(p, guard, c.guard) == map::kNotReproduced) {
            bad = true;
            return;
        }
        to.pos = (to.pos & ~kPointMask) | (p & kPointMask);
        if (exitType == kWhirlpool) {
            adjust -= 500;
            to.order = uint16_t(((n + 0xfff) << 4) + c.order);
        } else {
            to.order = uint16_t(n * 100 + c.order - 100);
        }
        Push(c, to, (c.flags >> kCellDirectionShift) & 0xf, 0, limit, c.value + adjust, guard, cell.objectType == kHero);
    }
}

// searchArray::enterGate(record, gate, limit): a record at the paired gate (game::getUndergroundGateExit).
void Search::EnterGate(const PathCell& c, const map::MapCell& gate, int32_t limit) {
    // Inlined here: game::getUndergroundGateExit GOG 0x4cde40 (the paired gate: a hero on it or a gate, else none)
    uint32_t exit = 0x3cff00ffu;  // none
    if (!w.gates || gate.setup >= w.gates->exits.size()) {
        bad = true;
        return;
    }
    const int32_t e = w.gates->exits[gate.setup];
    if (e >= 0) {
        if (size_t(e) >= w.gates->positions.size()) {
            bad = true;
            return;
        }
        const uint32_t p = w.gates->positions[size_t(e)];
        const map::MapCell& target = MapCellAt(p);
        if ((target.objectType == kHero && (target.flags & cell_flag::kTrigger)) || target.objectType == kSubterraneanGate) exit = p;
    }
    if (bad || (exit & kPointXMask) == kSearchNoPointX) return;
    PathCell to = c;
    to.pos = (to.pos & ~kPointMask) | (exit & kPointMask);
    const map::MapCell& target = MapCellAt(exit);
    if (bad) return;
    Push(c, to, (c.flags >> kCellDirectionShift) & 0xf, 0, limit, c.value, c.guard, target.objectType == kHero);
}

// town::canBuild(castle gate) of a town whose gate is not built. Its result matters only with a budget (type 4); without
// one (`needed` false) only what it reads is checked (pH3Main->towns at the town's number), so types 3 and 5 need no
// SearchAi.
std::optional<bool> Search::GateBuildable(const game::TownState& t, bool needed) {
    if (!needed || !w.ai || !w.ai->townConstants) {
        if (needed || int8_t(t.number) < 0 || size_t(int8_t(t.number)) >= w.towns->size()) return std::nullopt;
        return false;
    }
    return game::CanBuild(t, kCastleGate, *w.towns, *w.ai->townConstants, w.ai->inTutorial, game::OwnerTowns{});
}

// searchArray::enterTown(hero, town, record, limit, type): from a team's Inferno to the player's other Infernos with no
// visiting hero, through their castle gates. A gate not built yet needs canBuild and a budget: type 4 counts how many
// gates the player's resources pay for (at most 2), each unbuilt gate on the way costing aiResourceCost of its price
// (BuildCost(22)); other types have no budget.
void Search::EnterTown(const game::HeroState& h, int32_t town, const PathCell& c, int32_t limit, int32_t type) {
    const game::TownState& t = Town(town);
    if (bad) return;
    if (!SameTeam(t.owner, h.owner) || t.type != kInferno) return;
    if (h.owner > kLastPlayer) {
        bad = true;  // Inlined here: hero::getPlayer GOG 0x4e56b0 (past the players: refused)
        return;
    }
    const SearchWorld::Player& player = w.players[size_t(h.owner)];
    std::array<int32_t, game::kResourceCount> price{};  // town::getBuildCostArray(22) of the Inferno
    int32_t count = 0;
    if (type == kSearchAi) {
        if (!w.ai || !w.ai->costs) {
            bad = true;
            return;
        }
        const std::optional<game::ResourceCost> p = game::BuildCost(t, kCastleGate, *w.ai->costs);
        if (!p) {
            bad = true;
            return;
        }
        for (int k = 0; k < game::kResourceCount; ++k) price[size_t(k)] = p->r[k];
        const AiPlayer& ai = w.ai->players[size_t(h.owner)];
        count = 2;
        for (int k = 0; k < game::kResourceCount; ++k) {
            if (price[size_t(k)] <= 0) continue;
            const int32_t q = ai.resources[size_t(k)] / price[size_t(k)];
            if (q < count) count = q;
            if (count == 0) break;
        }
    }
    int32_t gateValue = 0;
    if (!((t.builtIncluded >> kCastleGate) & 1)) {
        const std::optional<bool> can = GateBuildable(t, count != 0);
        if (!can) {
            bad = true;
            return;
        }
        if (!*can || count == 0) return;
        gateValue = -AiResourceCost(w.ai->players[size_t(h.owner)], price.data());
        --count;
    }
    for (int32_t i = 0; i < player.townCount; ++i) {
        // the original reads past the player's town list: the record's next fields (map::PlayerTownAt)
        const std::optional<int8_t> slot = map::PlayerTownAt(player.towns, h.owner, i);
        if (!slot) {
            bad = true;
            return;
        }
        const int32_t id = *slot;
        if (id == town) continue;
        const game::TownState& other = Town(id);
        if (bad) return;
        if (other.type != kInferno || other.visitingHero >= 0) continue;
        PathCell to = c;
        if (!((other.builtIncluded >> kCastleGate) & 1)) {
            const std::optional<bool> can = GateBuildable(other, count != 0);
            if (!can) {
                bad = true;
                return;
            }
            if (!*can || count == 0) continue;
            to.value -= AiResourceCost(w.ai->players[size_t(h.owner)], price.data());
        }
        to.pos = (to.pos & ~kPointMask) | MakePoint(other.x, other.y, other.z & kPointLevelBits);
        to.flags |= kCellTownGate;
        Push(c, to, 0, 0, limit, to.value + gateValue, to.guard, 0);
    }
}

// searchArray::checkTownPortal(hero, start, limit), type 4: with Town Portal available, mana for its cost plus 20 and
// not in a boat, records (flag 0x40, value 0) at the player's towns without a visiting hero (advanced or expert level:
// all of them; else the nearest town on the start's level — by squared distance, the first of equal ones — if it has
// no visitor). Step 200 at expert level, else 300; order += (|dz|·(width + height) / 2 + |dx| + |dy| + 4)·50.
void Search::CheckTownPortal(const game::HeroState& h, const PathCell& c, int32_t limit) {
    // SoD_SP's AICheats (LoHook 0x56b344, handler 0x100038f0): no portal from cursed ground
    // (hero::getSpecialTerrainObjectType 21).
    if (mod::AiCheatsTownPortalChecked()) {
        int32_t ground = -1;
        if (h.x != -1 || h.y != -1 || h.z != -1) {
            const std::optional<int32_t> special = SpecialTerrain(MapCell(h.x, h.y, h.z), *w.objects, under);
            if (!special || bad) {
                bad = true;
                return;
            }
            ground = *special;
        }
        if (ground == 0x15) {
            mod::NoteChange("AICheats: town portal on cursed ground");
            return;
        }
    }
    if (!h.availableSpells[kSpellTownPortal]) return;
    if (!AffordsSpell(h, kSpellTownPortal) || bad) return;
    if (c.flags & kCellBoat) return;
    if (h.owner < 0 || h.owner > kLastPlayer) {
        bad = true;  // Inlined here: hero::getPlayer GOG 0x4e56b0 (NULL or past the players: refused)
        return;
    }
    const SearchWorld::Player& player = w.players[size_t(h.owner)];
    std::vector<uint32_t> targets;
    const int32_t expertise = Expertise(h, kSpellTownPortal);
    if (bad) return;
    if (expertise >= 2) {
        for (int32_t i = 0; i < player.townCount; ++i) {
            const std::optional<int8_t> slot = map::PlayerTownAt(player.towns, h.owner, i);
            if (!slot) {
                bad = true;
                return;
            }
            const game::TownState& t = Town(*slot);
            if (bad) return;
            if (t.visitingHero < 0) targets.push_back(MakePoint(t.x, t.y, t.z & kPointLevelBits));
        }
    } else {
        const game::TownState* best = nullptr;
        int32_t bestDistance = 0;
        const int32_t z = PointZ(c.pos);
        for (int32_t i = 0; i < player.townCount; ++i) {
            const std::optional<int8_t> slot = map::PlayerTownAt(player.towns, h.owner, i);
            if (!slot) {
                bad = true;
                return;
            }
            const game::TownState& t = Town(*slot);
            if (bad) return;
            if (int32_t(t.z) != z) continue;
            const int32_t dx = int32_t(t.x) - PointX(c.pos), dy = int32_t(t.y) - PointY(c.pos);
            const int32_t d = dx * dx + dy * dy;
            if (!best || d < bestDistance) {
                best = &t;
                bestDistance = d;
            }
        }
        if (!best || best->visitingHero >= 0) return;
        targets.push_back(MakePoint(best->x, best->y, best->z & kPointLevelBits));
    }
    const int32_t step = SpellStep(h, kSpellTownPortal);
    if (bad) return;
    for (const uint32_t p : targets) {
        PathCell to = c;
        to.pos = (to.pos & ~kPointMask) | (p & kPointMask);
        to.flags |= kCellTownPortal;
        const int32_t dz = std::abs(PointZ(to.pos) - PointZ(c.pos));
        const int32_t distance = dz * (W() + H()) / 2 + std::abs(PointX(to.pos) - PointX(c.pos));
        to.order = uint16_t(to.order + (distance + std::abs(PointY(to.pos) - PointY(c.pos)) + 4) * 50);
        Push(c, to, 0, step, limit, 0, c.guard, 0);
        if (bad) return;
    }
}

}  // namespace

void InitSearch(SearchArray& s, const SearchWorld& w) {
    const int64_t n = int64_t(w.body->underground + 1) * w.mapHeight * w.mapWidth * 2;
    s.cells.assign(n > 0 ? size_t(n) : 0, PathCell{});
    s.allocated = true;
    s.x0 = 0;
    s.y0 = 0;
    s.x1 = w.mapWidth;
    s.y1 = w.mapHeight;
}

void CloseSearch(SearchArray& s) {
    s.cells.clear();
    s.cells.shrink_to_fit();
    s.allocated = false;
}

int NativeTerrain(const game::HeroState& h, const SearchWorld& w, int32_t& out) {
    int32_t native = -1;
    for (int k = 0; k < game::kArmySlotCount; ++k) {
        const int32_t type = h.armyTypes[k];
        if (type == -1) continue;
        int32_t town;
        if (w.heroWorld->mapKind == 0 && type >= kAirElemental && type <= kWaterElemental) {
            town = -1;  // elementals on RoE maps
        } else {
            if (type >= 0 && size_t(type) < w.tables->creatures->size()) {
                town = (*w.tables->creatures)[size_t(type)].town;
            } else {
                // game::getAlignment's akCreatureTypeTraits[type].townType unchecked (oor-battle): the exe's row (row
                // 555's town 0 counts; -596's is a pointer); an unknown row is refused.
                const std::optional<int32_t> row = game::CreatureRowI32(*w.tables, type, 0);
                if (!row) return map::kNotReproduced;
                town = *row;
            }
        }
        // townManager::getNativeTerrain's g_townNativeTerrain[town + 1]: a town outside -1..8 reads the exe's constant
        // data around the table (ADV-F33, game::NativeTerrainAt); outside it (for -596's pointer far past the image:
        // the original faults, GOG 0x44c5de) refused.
        int32_t v;
        if (town >= -1 && town <= kConflux) {
            v = kTownNativeTerrain[size_t(town + 1)];
        } else {
            const std::optional<int32_t> past = game::NativeTerrainAt(town);
            if (!past) return map::kNotReproduced;
            v = *past;
        }
        if (native != -1) {
            if (v != native) {
                out = -1;
                return 0;
            }
        } else {
            native = v;
        }
    }
    out = native;
    return 0;
}

int ObscureCell(game::HeroState& h, SearchWorld& w) {
    SearchArray unused;
    Search q(unused, w);
    q.ObscureCell(h);
    return q.bad ? map::kNotReproduced : 0;
}

int RestoreCell(game::HeroState& h, SearchWorld& w) {
    SearchArray unused;
    Search q(unused, w);
    q.RestoreCell(h);
    return q.bad ? map::kNotReproduced : 0;
}

std::optional<int32_t> AiShipCost(const SearchWorld& w, const game::HeroState& h, uint32_t pos) {
    SearchArray unused;
    Search q(unused, const_cast<SearchWorld&>(w));
    const int32_t v = q.ShipCost(h, pos);
    if (q.bad) return std::nullopt;
    return v;
}

int FindAdjacentMonster(const SearchWorld& w, uint32_t pos, uint32_t& out, uint32_t exclude) {
    SearchArray unused;
    Search q(unused, const_cast<SearchWorld&>(w));
    return q.FindMonster(pos, out, exclude);
}

int SeedPosition(SearchArray& s, SearchWorld& w, int hero, uint32_t start, uint32_t dest, int32_t limit, uint8_t inBoat,
                 int32_t type, int32_t movement, uint8_t resume, SearchFlags& callerFlags) {
    if (hero < 0 || size_t(hero) >= w.heroes->size() || (type >= kSearchAi && !w.ai)) return map::kNotReproduced;
    SearchFlags& flags = w.advFlags ? *w.advFlags : callerFlags;
    Search q(s, w);
    game::HeroState& h = (*w.heroes)[size_t(hero)];
    const int32_t level = h.secSkill[0];  // Pathfinding
    s.movement = movement;
    const uint8_t wasVisible = h.isVisible;
    q.RestoreCell(h);
    if (q.bad) return map::kNotReproduced;
    q.under.resize(w.heroes->size());
    for (size_t i = 0; i < w.heroes->size(); ++i) {
        const game::HeroState& o = (*w.heroes)[i];
        q.under[i] = {o.isVisible, o.objectTypeUnder, o.objectBelowFlag};
    }
    s.limitReached = 0;
    s.aiSearch = 0;
    s.summonBoat = s.dimensionDoor = s.canFly = s.canWaterWalk = 0;
    const std::optional<int32_t> land = q.Mobility(h, false), sea = q.Mobility(h, true);
    if (!land || !sea) return map::kNotReproduced;
    s.maxLand = *land;
    s.maxWater = *sea;
    s.flyLevel = h.flyPower;
    s.waterWalkLevel = h.waterwalkPower;
    if (q.Wears(h, kAngelWings)) s.flyLevel = 3;         // Angel Wings
    if (q.Wears(h, kBootsOfLevitation)) s.waterWalkLevel = 3;   // Boots of Levitation
    const uint8_t flyOk = s.flyLevel > -1 && !inBoat;
    const uint8_t walkOk = s.waterWalkLevel > -1 && !inBoat;
    if (type > kSearchAiEnemy) {
        s.aiSearch = 1;
        if (type == kSearchAi) {  // the adventure spells the hero has mana for (cost + 20)
            if (h.availableSpells[kSpellDimensionDoor] && q.AffordsSpell(h, kSpellDimensionDoor)) s.dimensionDoor = 1;
            if (q.bad) return map::kNotReproduced;
            const std::optional<bool> boat = CanSummonBoat(h, *w.body, *w.objects, q.under, *w.tables, w.ai->playerId);
            if (!boat) return map::kNotReproduced;
            uint8_t summon = 0;
            if (*boat) {  // no use when a boat is next to the hero already
                summon = 1;
                for (const Direction d : kDirections) {
                    // Inlined here: type_point::type_point GOG 0x4192b0 (MakePoint)
                    // Inlined here: type_point::isValid GOG 0x4b1330 (Search::Valid)
                    // Inlined here: game::getCell GOG 0x42ed80 (Search::MapCellAt)
                    // Inlined here: NewfullMap::zCell GOG 0x408770 (getCell's index, Search::MapCell)
                    const uint32_t p = MakePoint(h.x + d.dx, h.y + d.dy, h.z);
                    if (!q.Valid(p)) continue;
                    const map::MapCell& cell = q.MapCellAt(p);
                    if (q.bad) return map::kNotReproduced;
                    if (cell.objectType == kBoat && (cell.flags & cell_flag::kTrigger)) {
                        summon = 0;
                        break;
                    }
                }
            }
            s.summonBoat = summon;
            if (q.Wears(h, 0x48)) {  // Angel Wings
                s.canFly = 1;
            } else {
                s.canFly = h.availableSpells[kSpellFly] && q.AffordsSpell(h, kSpellFly);
                s.flyLevel = q.Expertise(h, kSpellFly);
            }
            if (q.Wears(h, 0x5a)) {  // Boots of Levitation
                s.canWaterWalk = 1;
            } else {
                s.canWaterWalk = h.availableSpells[kSpellWaterWalk] && q.AffordsSpell(h, kSpellWaterWalk);
                s.waterWalkLevel = q.Expertise(h, kSpellWaterWalk);
            }
            if (q.bad) return map::kNotReproduced;
            if (h.flyPower > -1 && s.flyLevel > h.flyPower) s.flyLevel = h.flyPower;
            if (h.waterwalkPower > -1 && s.waterWalkLevel > h.waterwalkPower) s.waterWalkLevel = h.waterwalkPower;
        }
    }
    if (!s.allocated) InitSearch(s, w);
    if (!resume) {
        flags.complete = 0;
        bool layers = s.waterWalkLevel > -1 || s.flyLevel > -1;
        if (type != 0) layers = layers || s.dimensionDoor || s.canFly || s.canWaterWalk;
        q.Clear(layers ? 1 : 0, w.body->underground + 1);
        if (q.bad) return map::kNotReproduced;
    }
    flags.calculated = 1;
    uint32_t monster = kSearchNoPoint;  // x 0xff, y 0xff, z 0xf
    PathCell c;
    if (!resume) {
        c.pos = start & kPointMask;
        c.flags = uint32_t(inBoat & 1) << 2 | uint32_t(walkOk & 1) << 5 | uint32_t(flyOk & 1) << 4 | kCellGoesOn;
        c.cost = 0;
        c.danger = 0;
        c.left = uint16_t(movement);
        c.parent = kPointMask;
        if (!(h.flags & hero_flag::kInBoat) && (((h.flyPower != -1 || q.Wears(h, kAngelWings)) && !q.CanFlyOnTile(h, true)) ||
                                     ((h.waterwalkPower != -1 || q.Wears(h, kBootsOfLevitation)) && !q.CanFlyOnTile(h))))
            c.flags &= ~kCellGoesOn;
        c.order = 0;
        q.Push(c, c, 2, 0, limit, 0, monster, 0);
        // A start the record was not taken for keeps the original's stack garbage in its value and guard.
        if (type >= kSearchAiEnemy && !(c.flags & kCellReached)) return map::kNotReproduced;
        if (type >= kSearchAiEnemy) {
            int32_t town = -1;  // Inlined here: game::getTownId GOG 0x4bb870
            if (w.towns)
                for (size_t i = 0; i < w.towns->size(); ++i) {
                    const game::TownState& t = (*w.towns)[i];
                    if (t.x == PointX(c.pos) && t.y == PointY(c.pos) && t.z == PointZ(c.pos)) {
                        town = int32_t(i);
                        break;
                    }
                }
            if (town >= 0) {
                q.EnterTown(h, town, c, limit, type);
            } else {
                const map::MapCell& cell = q.MapCellAt(c.pos);
                if ((cell.flags & cell_flag::kTrigger) && (cell.objectType == kMonolithEntrance || cell.objectType == kMonolithTwoWay || cell.objectType == kSubterraneanGate)) {
                    PathCell t = c;
                    t.flags |= kCellSeedTrigger;
                    t.order = uint16_t(t.order + 50);
                    q.EnterTrigger(h, t, limit, type);
                }
            }
        }
        if (q.bad) return map::kNotReproduced;
        if (type == kSearchAi) q.CheckTownPortal(h, c, limit);
        if (q.bad) return map::kNotReproduced;
    }
    int32_t native = -1;
    if (NativeTerrain(h, w, native) == map::kNotReproduced) return map::kNotReproduced;
    // Costs past the tables (a hacked Pathfinding level, Fly or Water Walk mastery) can be huge; the records keep them
    // in 16 bits, so a wrapped cost makes a way round a loop look cheaper again and again and the original's search
    // does not end. A sound search takes each record off the list a few times: past 64 pops per record it is refused.
    const uint64_t popLimit = 64 * uint64_t(s.cells.size()) + 100000;
    uint64_t pops = 0;
    for (;;) {
        if (q.bad) return map::kNotReproduced;
        if (++pops > popLimit) return map::kNotReproduced;  // the original's search does not end
        if (s.open.empty()) {
            flags.complete = 1;
            break;
        }
        c = s.open.back();
        s.open.pop_back();
        c = q.Record(Search::Layer(c.flags), PointX(c.pos), PointY(c.pos), PointZ(c.pos));
        if (q.bad) return map::kNotReproduced;
        if (!s.open.empty()) {
            const PathCell& top = s.open.back();
            if (SamePoint(top.pos, c.pos) && !((top.flags ^ c.flags) & kCellGoesOn)) continue;  // a later record of it follows
        }
        c.flags &= ~(kCellTownPortal | kCellTownGate | kCellSeedTrigger);
        const int32_t avail = movement - int32_t(c.cost);
        if ((c.flags & kCellEntrance) && !q.EnterTrigger(h, c, limit, type)) continue;
        uint8_t zoc = 0;
        // Inlined here: advManager::getCell GOG 0x412bd0 (AdvCell: cell 0 for an invalid point)
        if ((c.flags & kCellBoat) && q.AdvCell(c.pos).terrain != kTerrainWater) continue;  // a boat record on land
        if (!(c.flags & (kCellFly | kCellDoor)) && type < kSearchAi && (q.VisionAt(c.pos) & kVisionMonsterZone) && !SamePoint(c.pos, start)) {
            const int r = q.FindMonster(c.pos, monster, c.guard);
            if (r == map::kNotReproduced) return map::kNotReproduced;
            zoc = r == 1;
        }
        q.Directions(h, c, avail, limit, zoc, monster, level, type, native);
        if (q.bad) return map::kNotReproduced;
        if (q.Valid(dest) && (q.Record(0, PointX(dest), PointY(dest), PointZ(dest)).flags & kCellReached)) break;
    }
    if (q.bad) return map::kNotReproduced;
    if (wasVisible) q.ObscureCell(h);
    return q.bad ? map::kNotReproduced : 0;
}

int BuildPath(SearchArray& s, const SearchWorld& w, const game::HeroState& h, int32_t maxCost) {
    Search q(s, const_cast<SearchWorld&>(w));
    const uint32_t start = MakePoint(h.x, h.y, h.z & kPointLevelBits);
    uint32_t cur = MakePoint(h.destX, h.destY, h.destZ & kPointLevelBits);
    uint32_t layer = 0;
    s.path.clear();
    int32_t previous = 3200000;
    // The walk's state is the record and the previous order, which never grows: a record met again before the order
    // fell means the parents form a cycle of equal orders (costs past the tables wrap the records' 16-bit fields), and
    // the original walks it for ever (pushing until memory runs out when the costs are under the limit).
    std::vector<uint32_t> seen;
    for (;;) {
        if (SamePoint(cur, start)) return int(s.path.size());
        if (!q.Valid(cur)) break;  // Inlined here: type_point::isValid GOG 0x4b1330
        const PathCell& c = q.Record(layer, PointX(cur), PointY(cur), PointZ(cur));
        if (q.bad) return map::kNotReproduced;
        if (int32_t(c.order) > previous) break;
        if (int32_t(c.order) < previous) seen.clear();
        const uint32_t at = uint32_t(&c - s.cells.data());
        if (std::find(seen.begin(), seen.end(), at) != seen.end()) return map::kNotReproduced;
        seen.push_back(at);
        previous = c.order;
        if (!SamePoint(c.pos, cur) || !(c.flags & kCellReached)) break;
        if (int32_t(c.cost) <= maxCost) s.path.push_back(uint32_t(&c - s.cells.data()));
        if (SamePoint(c.parent, cur)) break;
        cur = c.parent;
        layer = ~(c.flags >> kCellParentStopsShift) & 1;
    }
    s.path.clear();
    return 0;
}

std::optional<int32_t> TownNativeTerrain(const game::TownState& t) {
    const int32_t i = int8_t(t.type) + 1;
    if (i < 0 || size_t(i) >= kTownNativeTerrain.size()) return game::NativeTerrainAt(int8_t(t.type));  // ADV-F33
    return kTownNativeTerrain[size_t(i)];
}

}  // namespace h3::adv
