#include "h3/adv/ai_hire.h"
#include "h3/map/game_memory.h"
#include "h3/map/player_record.h"

#include <cmath>
#include <cstdlib>
#include <cstring>

#include "h3/adv/ai_ids.h"
#include "h3/adv/ai_start_turn.h"
#include "h3/adv/ai_value.h"
#include "h3/adv/new_day.h"
#include "h3/adv/ownership.h"
#include "h3/core/refusal.h"
#include "h3/game/town_build.h"
#include "h3/map/newmap_heroes.h"
#include "h3/map/newmap_recruits.h"
#include "h3/game/hero_skills.h"
#include "h3/game/player_did.h"
#include "h3/mod/hd_invite.h"

namespace h3::adv {

namespace {

using combat::AiArmy;
using game::HeroState;
using game::TownState;
using map::kNotReproduced;

constexpr int32_t kHeroObject = Raw(content::ObjectType::Hero), kGrail = Raw(content::ArtifactId::Grail),
                  kAngelicAlliance = Raw(content::ArtifactId::AngelicAlliance), kTavern = Raw(content::BuildingId::Tavern);
constexpr int32_t kGold = Raw(content::Resource::Gold);
constexpr int32_t kMaxHeroesPerPlayer = 8;   // playerData's hero list
constexpr int32_t kVictoryBuildGrail = 4, kGrailVictoryValue = 5000000;
constexpr uint16_t kEntrance = 0x1000;
constexpr int32_t kHeroLimits[5] = {2, 3, 4, 5, 6};     // g_heroLimits 0x660518
constexpr int32_t kGlobalLimits[5] = {8, 11, 14, 17, 20};  // g_globalLimits 0x66052c
constexpr uint32_t kHeroLimitsVa = 0x660518, kGlobalLimitsVa = 0x66052c;
constexpr uint32_t kAttackComputerBonusVa = 0x6604f8, kAttackHumanBonusVa = 0x6604fc;
constexpr int32_t kDifficultyCount = 5;

// table[difficulty] as the original reads it (no bound): the table inside 0..4, else the exe word at
// tableVa + 4 * difficulty (HireWorld::limitsData; the attack bonuses live); nullopt where that is not known.
std::optional<int32_t> LimitAt(const int32_t* table, uint32_t tableVa, int32_t difficulty, const HireWorld& w) {
    if (difficulty >= 0 && difficulty < kDifficultyCount) return table[difficulty];
    const uint32_t va = uint32_t(int64_t(tableVa) + int64_t(sizeof(int32_t)) * difficulty);
    int32_t v = 0;
    if (va == kAttackComputerBonusVa && w.attackComputerBonus) {
        std::memcpy(&v, w.attackComputerBonus, sizeof v);
        return v;
    }
    if (va == kAttackHumanBonusVa && w.attackHumanBonus) {
        std::memcpy(&v, w.attackHumanBonus, sizeof v);
        return v;
    }
    const int64_t off = int64_t(va) - int64_t(kHireLimitsWindowVa);
    if (off < 0 || off + int64_t(sizeof v) > int64_t(w.limitsData.size())) return std::nullopt;
    std::memcpy(&v, w.limitsData.data() + off, sizeof v);
    return v;
}

int32_t Ftol(double v) { return int32_t(int64_t(std::trunc(v))); }
int32_t Add(int32_t a, int32_t b) { return int32_t(uint32_t(a) + uint32_t(b)); }
int32_t Sub(int32_t a, int32_t b) { return int32_t(uint32_t(a) - uint32_t(b)); }
int32_t Sx10(uint32_t v) { return int32_t(int16_t(uint16_t(v << 6))) >> 6; }

// The map's cells and the searches' records, refusing what the original reads past its arrays.
struct Cells {
    const DestinationWorld& w;
    int32_t W() const { return w.sw->mapWidth; }
    int32_t H() const { return w.sw->mapHeight; }
    bool Valid(uint32_t p) const {  // type_point::isValid
        const int32_t x = PointX(p), y = PointY(p);
        return x >= 0 && x < W() && y >= 0 && y < H();
    }
    // NewfullMap::cell by the map's size.
    const map::MapCell* MapCell(uint32_t p) const {
        const map::MapBody& b = *w.sw->body;
        const int64_t i = (int64_t(PointZ(p)) * b.size + PointY(p)) * b.size + PointX(p);
        if (i < 0 || i >= int64_t(b.cells.size())) return nullptr;
        return &b.cells[size_t(i)];
    }
    // advManager::getCell: cell 0 for an invalid point.
    const map::MapCell* AdvCell(uint32_t p) const { return MapCell(Valid(p) ? p : 0); }
    // getMapExtra & the current player's bit. nullopt: past the vision array.
    std::optional<bool> Seen(uint32_t p) const {
        const int64_t i = (int64_t(H()) * PointZ(p) + PointY(p)) * W() + PointX(p);
        const std::vector<uint8_t>& v = w.sw->body->tileVision;
        if (i < 0 || 2 * i + 1 >= int64_t(v.size())) return std::nullopt;
        return (v[size_t(2 * i)] & w.sw->playerBit) != 0;
    }
    // A record of layer 0.
    static PathCell* Record(SearchArray& s, const Cells& c, uint32_t p) {
        const int64_t i = (int64_t(2 * PointZ(p)) * c.H() + PointY(p)) * c.W() + PointX(p);
        if (!s.allocated || i < 0 || i >= int64_t(s.cells.size())) return nullptr;
        return &s.cells[size_t(i)];
    }
    // friendlyDistances' index: z · width · height + y · width + x.
    int64_t Flat(uint32_t p) const { return int64_t(PointZ(p)) * W() * H() + int64_t(PointY(p)) * W() + PointX(p); }
};

HeroState* HeroById(map::NewMapGame& g, int32_t id) {
    if (id < 0 || size_t(id) >= g.heroes.size()) return nullptr;
    return &g.heroes[size_t(id)];
}

game::OwnerTowns OwnerTownsOf(const map::NewMapGame& g, int32_t owner) {
    game::OwnerTowns o;
    if (owner < 0 || owner >= map::kPlayerCount) return o;
    o.count = g.playerTowns[size_t(owner)].count;
    o.towns = g.playerTowns[size_t(owner)].towns.data();
    o.player = owner;
    return o;
}

// totalArtifactValue(candidate, player): aiGetValueOfArtifact of the 64 backpack entries and the 19 body slots.
std::optional<int32_t> TotalArtifactValue(const HeroState& h, int32_t player, AiArtifactWorld& aw) {
    // Inlined here: aiGetEquipValue GOG 0x4339e0 (GOG inlines an aiGetValueOfArtifact here; ours calls
    // AiValueOfArtifactForPlayer, which calls AiEquipValue per hero)
    int32_t total = 0;
    for (int k = 0; k < game::kBackpackSize; ++k) {
        const std::optional<int32_t> v = AiValueOfArtifactForPlayer({h.backpack[k].id, -1}, player, aw);
        if (!v) return std::nullopt;
        total = Add(total, *v);
    }
    for (int k = 0; k < game::kArtifactSlotCount; ++k) {
        const std::optional<int32_t> v = AiValueOfArtifactForPlayer({h.bodyArtifacts[k].id, -1}, player, aw);
        if (!v) return std::nullopt;
        total = Add(total, *v);
    }
    return total;
}

// town::getArmy as a copy. nullopt: a garrison hero past the heroes.
std::optional<AiArmy> TownArmy(const map::NewMapGame& g, const TownState& t) {
    AiArmy a;
    // Inlined here: town::getArmy GOG 0x5c1460
    // town::getArmy GOG 0x5c1460: `m_garrisonHeroId < 0` takes the garrison, so a hacked id <= -2 too (AI-F07); an id
    // past the heroes reads past the array (not reproduced).
    if (t.garrisonHero >= 0) {
        if (size_t(t.garrisonHero) >= g.heroes.size()) return std::nullopt;
        const HeroState& h = g.heroes[size_t(t.garrisonHero)];
        for (int i = 0; i < kAiArmySlots; ++i) {
            a.types[size_t(i)] = h.armyTypes[i];
            a.counts[size_t(i)] = h.armyCounts[i];
        }
    } else {
        for (int i = 0; i < kAiArmySlots; ++i) {
            a.types[size_t(i)] = t.garrisonTypes[i];
            a.counts[size_t(i)] = t.garrisonCounts[i];
        }
    }
    return a;
}

}  // namespace

bool IsInPatrolRadius(const HeroState& h, uint32_t point) {
    if (h.patrolRadius < 0 || h.patrolX == 0xff) return true;
    if (PointZ(point) != h.z) return false;
    return std::abs(PointY(point) - int32_t(h.patrolY)) + std::abs(PointX(point) - int32_t(h.patrolX)) <=
           h.patrolRadius;
}

std::optional<int32_t> MarkDestinations(DestinationWorld& w, SearchArray& s, int hero, int32_t maxDistance,
                                        std::vector<uint16_t>& friendlyDistances, int32_t type) {
    // Inlined here: advManager::getCell GOG 0x412bd0 (Cells::AdvCell)
    map::NewMapGame& g = *w.game;
    const Cells c{w};
    HeroState* h = HeroById(g, hero);
    if (!h) return H3_REFUSED;
    const int32_t movement = h->movement;
    const uint32_t start = MakePoint(h->x, h->y, h->z);
    int32_t danger = 0;
    if (s.dangerMap) {
        const int64_t i = (int64_t(PointZ(start)) * c.H() + PointY(start)) * c.W() + PointX(start);
        if (i < 0 || i >= int64_t(s.dangerMap->size())) return H3_REFUSED;
        danger = (*s.dangerMap)[size_t(i)];
    }
    SearchFlags flags;
    // host: animateBottomView - TAdventureMapWindow::animateBottomView GOG 0x402b90 (0) before each seedPosition
    if (w.animateBottomView) w.animateBottomView();
    if (SeedPosition(s, *w.sw, hero, start, MakePoint(-1, -1, -1), maxDistance, uint8_t((h->flags >> kHeroFlagInBoatShift) & 1), type,
                     movement, 0, flags) != 0)
        return H3_REFUSED;
    const int32_t current = w.sw->currentPlayer;
    if (current < 0 || current >= map::kPlayerCount) return H3_REFUSED;
    const map::PlayerState& cp = g.players[size_t(current)];
    SearchArray friendly;
    for (int i = 0; i < cp.heroCount; ++i) {
        // heroes[i] unchecked: a hacked count reads the record's next fields (map::PlayerHeroAt).
        const std::optional<int32_t> slot = map::PlayerHeroAt(cp.heroes, current, i);
        if (!slot) return H3_REFUSED;
        const int32_t id = *slot;
        if (id == hero) continue;
        HeroState* f = HeroById(g, id);
        if (!f) return H3_REFUSED;  // -1: NULL
        const PathCell* fc = Cells::Record(s, c, MakePoint(f->x, f->y, f->z));
        if (!fc) return H3_REFUSED;
        if (!(fc->flags & kCellReached)) continue;
        uint32_t point = MakePoint(f->destX, f->destY, f->destZ);
        uint16_t extra;
        // Inlined here: type_point::isValid GOG 0x4b1330 (Cells::Valid)
        if (!c.Valid(point)) {
            point = MakePoint(f->x, f->y, f->z);
            extra = 0;
        } else {
            extra = uint16_t(f->unk41);
            extra = int32_t(extra) > f->movement ? 0 : uint16_t(extra - uint16_t(f->movement));
        }
        const map::MapCell* target = c.AdvCell(point);
        if (!target) return H3_REFUSED;
        const int32_t points = f->maxMovement;
        if (w.animateBottomView) w.animateBottomView();
        if (SeedPosition(friendly, *w.sw, id, point, MakePoint(-1, -1, -1), points, uint8_t(target->terrain == 8), 2,
                         points, 0, flags) != 0)
            return H3_REFUSED;
        for (size_t j = friendly.fresh.size(); j-- != 0;) {
            const uint32_t index = friendly.fresh[j];
            if (index >= friendly.cells.size()) return H3_REFUSED;
            const PathCell& v = friendly.cells[index];
            if (!IsInPatrolRadius(*f, v.pos)) continue;
            const int64_t k = c.Flat(v.pos);
            if (k < 0 || k >= int64_t(friendlyDistances.size())) return H3_REFUSED;
            const uint16_t cost = uint16_t(v.cost + extra);
            if (cost < friendlyDistances[size_t(k)]) friendlyDistances[size_t(k)] = cost;
        }
    }
    return danger;
}

std::optional<int32_t> FindAllDestinations(DestinationWorld& w, SearchArray& s, int hero,
                                           std::vector<HeroDestination>& destinations, int32_t maxDistance,
                                           bool hiringHero, bool allowSpells, bool exploreMode) {
    // Inlined here: advManager::getCell GOG 0x412bd0 (Cells::AdvCell)
    // Inlined here: getMapExtra GOG 0x4f79b0 (Cells::Seen: the cell's vision bits)
    map::NewMapGame& g = *w.game;
    const Cells c{w};
    const int32_t levels = int32_t(g.map.map.body.underground) + 1;
    std::vector<uint16_t> friendly(size_t(int64_t(levels) * c.W() * c.H()), 0xffff);
    // not ported: checkDoMain GOG 0x5242d0 - the UI pump (window messages, sound polling), no game state
    const std::optional<int32_t> danger = MarkDestinations(w, s, hero, maxDistance, friendly, allowSpells ? 4 : 5);
    if (!danger) return H3_REFUSED;
    HeroState& h = g.heroes[size_t(hero)];
    bool protecting = false;
    const int32_t townId = TownIdAt(g, h.x, h.y, h.z);
    if (townId >= 0 && g.towns[size_t(townId)].unk03 > 0) {
        protecting = true;
        if (g.towns[size_t(townId)].unk03 > 1) return danger;
    }
    const int32_t current = w.sw->currentPlayer;
    const int8_t currentTowns = g.playerTowns[size_t(current)].count;
    const uint32_t here = MakePoint(h.x, h.y, h.z);
    for (size_t j = s.fresh.size(); j-- != 0;) {
        const uint32_t index = s.fresh[j];
        if (index >= s.cells.size()) return H3_REFUSED;
        const PathCell& cell = s.cells[index];
        if (!allowSpells && cell.cost < cell.order) continue;
        const map::MapCell* mc = c.AdvCell(cell.pos);
        if (!mc) return H3_REFUSED;
        if (!(mc->flags & kEntrance)) {
            const std::optional<bool> seen = c.Seen(cell.pos);
            if (!seen) return H3_REFUSED;
            if (*seen || currentTowns == 0) continue;
        }
        if (!IsInPatrolRadius(h, cell.pos)) continue;
        // host: animateBottomView - TAdventureMapWindow::animateBottomView GOG 0x402b90 (0), then checkDoMain
        if (w.animateBottomView) w.animateBottomView();
        HeroDestination d;
        if (protecting) {
            if (mc->objectType != kHeroObject) continue;
            const HeroState* other = HeroById(g, int32_t(mc->setup));
            if (!other) return H3_REFUSED;
            if (other->owner >= 0 && h.owner >= 0) {
                // [owner + game + 0x1f879] for both (GOG 0x42efbd..0x42efdb), unchecked: an owner of 8..127 reads
                // mapInfo's bytes after the 8 teams (DI-Q8-6, BT-Q8-8).
                if (g.map.header.U8(0x0d + size_t(other->owner)) == g.map.header.U8(0x0d + size_t(h.owner))) continue;
            }
            if (int32_t(cell.cost) > h.movement) continue;
            d.isCritical = 1;
        }
        d.point = cell.pos;
        if (SamePoint(d.point, here)) continue;
        if (mc->objectType < 0 || mc->objectType >= kAiObjectTypeCount) return H3_REFUSED;
        if ((*w.oneUseEvents)[size_t(mc->objectType)]) {
            const int64_t k = c.Flat(d.point);
            if (k < 0 || k >= int64_t(friendly.size())) return H3_REFUSED;
            if (int32_t(cell.cost) > int32_t(friendly[size_t(k)])) continue;
        }
        d.moveCost = hiringHero ? 10000 : cell.order;
        const std::optional<bool> seen = c.Seen(d.point);
        if (!seen) return H3_REFUSED;
        if (!*seen && currentTowns > 0) {
            d.value = exploreMode ? 100000 : 100;
        } else {
            const std::optional<int32_t> v = AiValueOfEvent(h, d.point, d.moveCost, *w.events);
            if (!v) return H3_REFUSED;
            d.value = *v;
            if (d.value <= 0 && (d.value != 0 || *danger >= 0)) continue;
        }
        destinations.push_back(d);
    }
    if (protecting) return danger;
    // checkHolyGrail.
    if (h.owner < 0 || h.owner >= map::kPlayerCount) return H3_REFUSED;
    const uint32_t guess = w.events->players[size_t(h.owner)].puzzleGuess;
    if (Sx10(guess) < 0) return danger;
    HeroDestination d;
    d.point = guess & kPointMask;
    const PathCell* gc = Cells::Record(s, c, d.point);
    if (!gc) return H3_REFUSED;
    if (!(gc->flags & kCellReached)) return danger;
    // Inlined here: NewfullMap::zCell GOG 0x408770 (Cells::MapCell)
    const map::MapCell* mc = c.MapCell(d.point);
    if (!mc) return H3_REFUSED;
    if (mc->objectType == kHeroObject && (mc->flags & kEntrance) && int32_t(mc->setup) != h.id) return danger;
    if (!IsInPatrolRadius(h, d.point)) return danger;
    d.moveCost = gc->cost;
    const int64_t k = c.Flat(d.point);
    if (k < 0 || k >= int64_t(friendly.size())) return H3_REFUSED;
    if (d.moveCost > int32_t(friendly[size_t(k)])) return danger;
    if (int8_t(g.map.header.U8(0x30)) == kVictoryBuildGrail) {
        d.value = kGrailVictoryValue;
    } else {
        const std::optional<int32_t> v = AiValueOfArtifactForPlayer({kGrail, -1}, h.owner, *w.artifacts);
        if (!v) return H3_REFUSED;
        d.value = *v;
    }
    const std::optional<int32_t> mobility = game::CalcMaxMovement(h, *w.tables, *w.heroWorld);
    if (!mobility) return H3_REFUSED;
    const int32_t reach = Add(*mobility, h.movement);
    if (d.moveCost < reach) d.moveCost = reach;
    if (d.value > 0) destinations.push_back(d);
    return danger;
}

int ReplaceRecruit(map::NewMapGame& g, int32_t player, int32_t slot, HireWorld& w) {
    if (player < 0 || player >= map::kPlayerCount || slot < 0 || slot > 1) return kNotReproduced;
    const game::HeroTables& t = *w.buy->own->tables;
    std::array<int32_t, model::kTavernHeroSlots>& recruits = g.players[size_t(player)].tavernHeroes;
    int32_t otherClass = map::kHeroClassCount;
    if (recruits[size_t(1 - slot)] != -1) {
        const HeroState* other = HeroById(g, recruits[size_t(1 - slot)]);
        if (!other) return kNotReproduced;
        otherClass = other->heroClass;
    }
    map::RecruitWorld rw;
    rw.townType = g.start.townType;
    for (int p = 0; p < map::kPlayerCount; ++p) rw.recruits[size_t(p)] = g.players[size_t(p)].tavernHeroes;
    rw.resourceMode = w.resourceMode;
    rw.tutorial = g.tutorial;
    rw.day = g.date.week;
    const game::HeroWorld hw = map::HeroWorldOf(g, w.buy->own->rus);
    const auto& own = *w.buy->own;
    const int32_t invited = mod::HdInvitedRecruit(player, own.localGamePos ? own.localGamePos() : own.localPlayer);
    const std::optional<int32_t> id =
        invited != mod::HdInviteState::kNobody
            ? std::optional<int32_t>(invited)
            : map::GetNewHeroId(player, otherClass, false, map::kHeroClassCount, g.heroes, g.map.scenario, rw, t, hw, g.rng);
    if (!id) return kNotReproduced;
    recruits[size_t(slot)] = *id;
    if (*id == -1) return 0;
    if (*id >= game::kHeroCount || size_t(*id) >= g.heroes.size()) return kNotReproduced;
    g.map.scenario.heroOwner[size_t(*id)] = 0x40;
    HeroState& h = g.heroes[size_t(*id)];
    const std::optional<int32_t> mana = MaxSpellPoints(h, t);
    if (!mana) return kNotReproduced;
    h.spellPoints = int16_t(*mana);
    return game::SetRandomHeroArmies(h, *id, true, t, hw, g.rng) ? 0 : kNotReproduced;
}

int TownHire(map::NewMapGame& g, int32_t town, int32_t hero, int32_t player, HireWorld& w) {
    const game::Doing doing(game::Did::kHireHero, hero, town);
    if (town < 0 || size_t(town) >= g.towns.size() || player < 0 || player >= map::kPlayerCount) return kNotReproduced;
    // The record's own id (newHero->m_id, +0x1a) is all town::hire reads of the record. ADV-F11a: a recruit id past the
    // 156 records (a hacked save's tavern slot) reads it over the game's tail (map::HeroRecordI32; 156: the
    // availability bytes); -1 is getHero's NULL.
    const HeroState* h = HeroById(g, hero);
    const std::optional<int32_t> recordId = h ? std::optional<int32_t>(h->id) : map::HeroRecordI32(g, hero, 0x1a);
    if (!recordId) return kNotReproduced;
    map::PlayerState& p = g.players[size_t(player)];
    int32_t slot = 0;
    while (slot < model::kTavernHeroSlots && p.tavernHeroes[size_t(slot)] != *recordId) ++slot;
    p.resources[kGold] = Sub(p.resources[kGold], w.heroGoldCost);
    const TownState& t = g.towns[size_t(town)];
    OwnershipContext& oc = *w.buy->own;
    map::TownWorld tw = PlayTownWorld(g, oc);
    tw.spells = oc.tables->spells;
    map::HeroPlacement hp;
    hp.towns = &tw;
    hp.heroes = &g.heroes;
    hp.players = &g.players;
    hp.scenario = &g.map.scenario;
    std::vector<map::ShowHeroRecord> records;
    hp.records = &records;
    hp.rus = oc.rus;
    // Inlined here: town::placeInMap GOG 0x5c13b0 and hero::placeInMap GOG 0x4d7900 as PlaceHeroInPlay does them (the
    // placement's context is kept for town::giveSpells). The hero placed is the record's own id (newHero->m_id), not
    // the record: a hacked record's -1 is getHero's NULL (the original faults), another id places that hero.
    if (*recordId < 0 || size_t(*recordId) >= g.heroes.size()) return kNotReproduced;
    const int r = map::PlaceHero(*recordId, player, MakePoint(t.x, t.y, t.z), true, hp);
    for (const map::ShowHeroRecord& sr : records) {  // game::recordShowHero during play
        map::PlayRecord pr;
        pr.kind = map::PlayRecord::kShowHero;
        pr.show = sr;
        g.playRecords.push_back(pr);
    }
    if (r != 0) return kNotReproduced;
    game::HeroLooks(g.heroes[size_t(*recordId)]);
    if (map::GiveTownSpells(t, -1, hp) != 0) return kNotReproduced;
    return ReplaceRecruit(g, player, slot, w);
}

int MapHire(map::NewMapGame& g, int32_t hero, int32_t player, uint32_t point, HireWorld& w) {
    const game::Doing doing(game::Did::kHireHero, hero);
    if (player < 0 || player >= map::kPlayerCount) return kNotReproduced;
    HeroState* h = HeroById(g, hero);
    if (!h) return kNotReproduced;
    map::PlayerState& p = g.players[size_t(player)];
    int32_t slot = 0;
    while (slot < model::kTavernHeroSlots && p.tavernHeroes[size_t(slot)] != h->id) ++slot;
    if (slot == 2) return kNotReproduced;  // the original reads on past the slots
    p.resources[kGold] = Sub(p.resources[kGold], w.heroGoldCost);
    if (PlaceHeroInPlay(g, hero, player, point, true, *w.buy->own) != 0) return kNotReproduced;
    return ReplaceRecruit(g, player, slot, w);
}

std::optional<int32_t> ValueOfHiring(map::NewMapGame& g, int32_t town, int32_t candidate, SearchArray& s, HireWorld& w) {
    // Inlined here: advManager::getCell GOG 0x412bd0 (Cells::AdvCell)
    TownState& t = g.towns[size_t(town)];
    const int32_t playerId = t.owner;
    if (playerId < 0 || playerId >= map::kPlayerCount) return std::nullopt;
    map::PlayerState& player = g.players[size_t(playerId)];
    HeroState* cand = HeroById(g, candidate);
    if (!cand) return std::nullopt;
    const game::HeroTables& tables = *w.buy->own->tables;
    std::array<int32_t, kAiArmySlots> heroTypes, heroCounts;
    for (int i = 0; i < kAiArmySlots; ++i) {
        heroTypes[size_t(i)] = cand->armyTypes[i];
        heroCounts[size_t(i)] = cand->armyCounts[i];
    }
    std::optional<AiArmy> townArmy = TownArmy(g, t);
    if (!townArmy) return std::nullopt;
    AiCreatureSwapper purchaser;
    // Inlined here: type_AI_creature_purchaser::set GOG 0x42d1b0 (the town constructor's set, AiPurchaserForTown)
    if (!AiPurchaserForTown(purchaser, playerId, int8_t(t.type), t.recruits, *tables.constants)) return std::nullopt;
    cand->aiExperienceEffectiveness = 0;
    cand->owner = int8_t(playerId);
    const std::array<int32_t, kAiResourceCount> resources = player.resources;
    int16_t population[kAiTownCreatureLevels];
    std::copy(t.recruits, t.recruits + kAiTownCreatureLevels, population);
    player.resources[kGold] = Sub(player.resources[kGold], w.heroGoldCost);
    std::optional<bool> aa = game::WearsArtifact(*cand, kAngelicAlliance, tables);
    if (aa && !*aa) aa = HasGivenArtifact(g, playerId, kAngelicAlliance, tables);
    auto restore = [&] {
        cand->owner = -1;
        for (int i = 0; i < kAiArmySlots; ++i) {
            cand->armyTypes[i] = heroTypes[size_t(i)];
            cand->armyCounts[i] = heroCounts[size_t(i)];
        }
        player.resources = resources;
        std::copy(population, population + 14, t.recruits);
        if (w.playersChanged) w.playersChanged();
    };
    auto fail = [&]() -> std::optional<int32_t> {
        restore();
        return std::nullopt;
    };
    if (!aa) return fail();
    // GOG's valueOfHiring also calls hero::getPrimarySkillTotal GOG 0x4e5960 itself (from the creature swapper's
    // inlined helpers): AiDoSwap does it.
    if (!AiDoSwap(purchaser, *cand, *townArmy, nullptr, uint8_t(*aa), *w.creatures)) return fail();
    const std::optional<int32_t> morale =
        combat::HeroMoraleBonus(*cand, nullptr, false, true, *w.creatures->c, *w.creatures->towns);
    if (!morale) return fail();
    AiArmy army;
    for (int i = 0; i < kAiArmySlots; ++i) {
        army.types[size_t(i)] = cand->armyTypes[i];
        army.counts[size_t(i)] = cand->armyCounts[i];
    }
    const bool bought = AiDoPurchase(purchaser, army, int16_t(*morale), &*townArmy, player.resources, false,
                                     uint8_t(*aa), *w.creatures);
    for (int i = 0; i < kAiArmySlots; ++i) {
        cand->armyTypes[i] = army.types[size_t(i)];
        cand->armyCounts[i] = army.counts[size_t(i)];
    }
    if (!bought) return fail();
    cand->x = t.x;
    cand->y = t.y;
    cand->z = t.z;
    if (w.playersChanged) w.playersChanged();
    std::vector<HeroDestination> destinations;
    ++w.searches;
    if (!FindAllDestinations(*w.dest, s, candidate, destinations, 0x7fff, true, false, false)) return fail();
    w.destinations += int(destinations.size());
    const Cells c{*w.dest};
    std::vector<PathCell*> monsters;
    int32_t total = 0;
    for (const HeroDestination& d : destinations) {
        PathCell* cell = Cells::Record(s, c, d.point);
        const map::MapCell* mc = c.AdvCell(d.point);
        if (!cell || !mc) return fail();
        if (mc->objectType == kHeroObject && (mc->flags & kEntrance)) {
            const HeroState* other = HeroById(g, int32_t(mc->setup));
            if (!other) return fail();
            if (other->owner == playerId) {
                cell->value = d.value;
                continue;
            }
        }
        if (cell->value < 0 && Sx10(cell->guard) < 255) {
            PathCell* monster = Cells::Record(s, c, cell->guard);
            if (!monster) return fail();
            if (monster->flags & kCellReached) {
                monsters.push_back(monster);
                monster->flags &= ~kCellReached;
            }
            monster->value = Add(monster->value, d.value);
        } else {
            total = Add(total, d.value);
        }
    }
    for (const PathCell* m : monsters)
        if (m->value > 0) total = Add(total, m->value);
    int32_t touched = 1, best = 0;
    for (int k = 0; k < player.heroCount; ++k) {
        const std::optional<int32_t> slot = map::PlayerHeroAt(player.heroes, playerId, k);
        if (!slot) return fail();
        const HeroState* other = HeroById(g, *slot);
        if (!other) return fail();
        if (other->z != cand->z) continue;
        const PathCell* cell = Cells::Record(s, c, MakePoint(other->x, other->y, other->z));
        if (!cell) return fail();
        if (!(cell->flags & kCellReached)) continue;
        ++touched;
        int32_t value = cell->value;
        if (Sx10(cell->guard) < 255) {
            const PathCell* monster = Cells::Record(s, c, cell->guard);
            if (!monster) return fail();
            if (monster->value < 0) value = Add(value, monster->value);
        }
        if (value > best) best = value;
    }
    restore();
    return Add(best, total) / touched;
}

int ConsiderHiring(map::NewMapGame& g, int32_t playerId, int32_t candidate, HireWorld& w) {
    if (playerId < 0 || playerId >= map::kPlayerCount) return kNotReproduced;
    map::PlayerState& player = g.players[size_t(playerId)];
    // Inlined here: game::getHero GOG 0x4317d0 (HeroById)
    const HeroState* cand = HeroById(g, candidate);
    if (!cand) return kNotReproduced;
    const game::HeroTables& tables = *w.buy->own->tables;
    const std::optional<int32_t> artifacts = TotalArtifactValue(*cand, playerId, *w.dest->artifacts);
    if (!artifacts) return kNotReproduced;
    int32_t total = *artifacts;
    for (int slot = 0; slot < kAiArmySlots; ++slot) {
        const int32_t type = cand->armyTypes[slot];
        if (type == -1) continue;
        if (type < 0 || size_t(type) >= tables.creatures->size()) return kNotReproduced;
        const game::CreatureInfo& cr = (*tables.creatures)[size_t(type)];
        const double troops = double(cand->armyCounts[slot]);
        for (int r = 0; r < kAiResourceCount; ++r)
            total = Ftol(double(cr.cost[r]) * player.aiResourceValue[size_t(r)] * troops + double(total));
    }
    // Inlined here: searchArray::searchArray GOG 0x4b1370 (SearchArray)
    SearchArray search;
    int32_t bestValue = Ftol(double(player.heroCount) * player.aiResourceValue[kGold] * double(w.heroGoldCost));
    if (bestValue > total && player.resources[kGold] < player.heroCount * w.heroGoldCost) return 0;
    AiPlayer ap;
    ap.resourceValue = player.aiResourceValue;
    const map::PlayerTowns& pt = g.playerTowns[size_t(playerId)];
    int32_t bestTown = -1;
    for (int i = 0; i < pt.count; ++i) {
        const std::optional<int8_t> slot = map::PlayerTownAt(pt.towns, playerId, i);
        if (!slot) return kNotReproduced;
        const int32_t ti = *slot;
        if (ti < 0 || size_t(ti) >= g.towns.size()) return kNotReproduced;
        const TownState& t = g.towns[size_t(ti)];
        if (t.visitingHero >= 0) continue;
        int32_t value = total;
        if (!(t.builtIncluded & game::BuildingBit(kTavern))) {
            const std::optional<bool> can = game::CanBuild(t, kTavern, g.towns, *w.buy->own->townConstants,
                                                           uint8_t(g.tutorial), OwnerTownsOf(g, t.owner));
            if (!can) return kNotReproduced;
            if (!*can) continue;
            const std::optional<bool> buy = CanBuy(t, kTavern, w.buy->own->localPlayer, g, *w.buy);
            if (!buy) return kNotReproduced;
            if (!*buy) continue;
            const std::optional<game::ResourceCost> cost =
                game::BuildCost(t, kTavern, *w.buy->costs, w.buy->own->townConstants);
            if (!cost) return kNotReproduced;
            value = Sub(value, AiResourceCost(ap, cost->r));
        }
        const std::optional<int32_t> v = ValueOfHiring(g, ti, candidate, search, w);
        if (!v) return kNotReproduced;
        value = Add(value, *v);
        if (value > bestValue) {
            bestValue = value;
            bestTown = ti;
        }
    }
    if (bestTown < 0) return 0;
    if (!(g.towns[size_t(bestTown)].builtIncluded & game::BuildingBit(kTavern))) {
        bool bought = false;
        if (BuyBuilding(g, bestTown, kTavern, *w.buy, bought) != 0) return kNotReproduced;
        if (!bought) return 0;
        if (player.resources[kGold] < w.heroGoldCost) return 0;
    }
    if (TownHire(g, bestTown, candidate, playerId, w) != 0) return kNotReproduced;
    return 1;
}

int HireHeroes(map::NewMapGame& g, int32_t team, HireWorld& w) {
    if (team < 0 || team >= map::kPlayerCount) return kNotReproduced;
    if (w.playersChanged) w.playersChanged();
    const map::PlayerState& player = g.players[size_t(team)];
    if (player.heroCount >= kMaxHeroesPerPlayer) return 0;
    if (player.resources[kGold] < w.heroGoldCost) return 0;
    const std::optional<int32_t> heroLimit = LimitAt(kHeroLimits, kHeroLimitsVa, g.difficulty, w);
    if (!heroLimit) return kNotReproduced;
    if (player.heroCount >= *heroLimit) return 0;
    // Inlined here: game::isHuman GOG 0x4ce940 (PlayerState::human)
    // Inlined here: game::getHero GOG 0x4317d0 (aiGetValueOfArtifact's loop over the player's heroes:
    // AiValueOfArtifactForPlayer)
    int32_t globalHeroes = 0;
    for (int p = 0; p < map::kPlayerCount; ++p)
        if (!g.isDead[size_t(p)] && !g.players[size_t(p)].human) globalHeroes += g.players[size_t(p)].heroCount;
    if (player.heroCount > 0) {
        const std::optional<int32_t> globalLimit = LimitAt(kGlobalLimits, kGlobalLimitsVa, g.difficulty, w);
        if (!globalLimit) return kNotReproduced;
        if (globalHeroes >= *globalLimit) return 0;
    }
    const int32_t firstId = player.tavernHeroes[0], secondId = player.tavernHeroes[1];
    const HeroState* first = nullptr;
    const HeroState* second = nullptr;
    int32_t firstValue = 0, secondValue = int32_t(w.playerAddress);
    if (firstId != -1) {
        first = HeroById(g, firstId);
        if (!first) return kNotReproduced;
        const std::optional<int32_t> v = TotalArtifactValue(*first, team, *w.dest->artifacts);
        if (!v) return kNotReproduced;
        firstValue = *v;
    }
    if (secondId != -1) {
        second = HeroById(g, secondId);
        if (!second) return kNotReproduced;
        const std::optional<int32_t> v = TotalArtifactValue(*second, team, *w.dest->artifacts);
        if (!v) return kNotReproduced;
        secondValue = *v;
    }
    if (first && secondValue <= firstValue) {
        if (!second || secondValue < firstValue) return ConsiderHiring(g, team, firstId, w);
        if (game::PrimarySkillTotal(*second) > game::PrimarySkillTotal(*first))
            return ConsiderHiring(g, team, secondId, w);
        return ConsiderHiring(g, team, firstId, w);
    }
    if (!second) return 0;
    return ConsiderHiring(g, team, secondId, w);
}

}  // namespace h3::adv
