#include "h3/adv/garrison.h"

#include "h3/adv/hero_context.h"
#include "h3/adv/hero_magic.h"
#include "h3/adv/pathfinder.h"

namespace h3::adv {

namespace {

using game::HeroState;
using game::TownState;
using map::kNotReproduced;

constexpr int32_t kBoatObject = 8;

HeroState* HeroAt(map::NewMapGame& g, int32_t id) {
    return id >= 0 && size_t(id) < g.heroes.size() ? &g.heroes[size_t(id)] : nullptr;
}

// game::recordHideHero(hero, newOwner, townGarrison) during play.
void RecordHideHero(map::NewMapGame& g, const HeroState& h, int8_t newOwner, uint8_t garrison,
                    const OwnershipContext& c) {
    map::PlayRecord r;
    r.kind = map::PlayRecord::kHideHero;
    r.player = uint8_t(c.localPlayer);
    r.target = h.id;
    r.owner = uint8_t(newOwner);
    r.oldOwner = h.owner;
    r.garrison = garrison;
    g.playRecords.push_back(r);
}

// The hero out of a player's list (playerData::findHero, the shift, the last entry -1, the count) and the current
// hero -1 when it was this one (the local player's: the advManager latches cleared); the two functions differ in the
// order of the count and the last entry only.
bool RemoveFromList(map::PlayerState& p, int32_t id, int32_t owner, const OwnershipContext& c) {
    // A hacked count outside 1..8: the original writes the record's next fields (the shift past +0x28, the last entry
    // m_heroes[count - 1] past or before the list): not reproduced.
    if (p.heroCount < 1 || p.heroCount > 8) return false;
    int found = -1;
    if (id != -1)
        for (int i = 0; i < p.heroCount; ++i)
            if (p.heroes[size_t(i)] == id) {
                found = i;
                break;
            }
    if (found < 0) return false;  // the shift would start at the current hero (+0x04)
    for (int i = found; i < p.heroCount - 1; ++i) p.heroes[size_t(i)] = p.heroes[size_t(i) + 1];
    p.heroes[size_t(p.heroCount) - 1] = -1;
    if (p.currentHero == id) {
        p.currentHero = -1;
        if (c.adv && c.localPlayer == owner) {  // the advManager's cursor and mobility latches
            c.adv->drawCursor = 0;
            c.adv->curHeroMobile = 0;
        }
    }
    --p.heroCount;
    return true;
}

}  // namespace

bool ArmyMerge(int32_t types[game::kArmySlotCount], int32_t counts[game::kArmySlotCount],
               int32_t sourceTypes[game::kArmySlotCount], int32_t sourceCounts[game::kArmySlotCount]) {
    int32_t t1[game::kArmySlotCount], n1[game::kArmySlotCount], t2[game::kArmySlotCount], n2[game::kArmySlotCount];
    for (int i = 0; i < game::kArmySlotCount; ++i) {
        t1[i] = types[i];
        n1[i] = counts[i];
        t2[i] = sourceTypes[i];
        n2[i] = sourceCounts[i];
    }
    int i = 0;
    while (i < game::kArmySlotCount) {
        if (t2[i] == -1 || n2[i] <= 0) {
            ++i;
            continue;
        }
        int j = 0;
        while (j < game::kArmySlotCount && t2[i] != t1[j]) ++j;
        if (j < game::kArmySlotCount) {
            n1[j] += n2[i];
            n2[i] = 0;
            t2[i] = -1;
            ++i;
            continue;
        }
        j = 0;
        while (j < game::kArmySlotCount && n1[j] != 0) ++j;
        if (j < game::kArmySlotCount) {
            n1[j] = n2[i];
            t1[j] = t2[i];
            n2[i] = 0;
            t2[i] = -1;
            ++i;
            continue;
        }
        bool progress = false;
        for (int a = 0; a < game::kArmySlotCount - 1 && !progress;) {
            int b = a;
            while (++b < game::kArmySlotCount && t1[a] != t1[b]) {
            }
            if (b < game::kArmySlotCount) {
                n1[a] += n1[b];
                n1[b] = 0;
                t1[b] = -1;
                progress = true;
            } else {
                ++a;
            }
        }
        if (!progress) return false;
    }
    for (int k = 0; k < game::kArmySlotCount; ++k) {
        types[k] = t1[k];
        counts[k] = n1[k];
        sourceTypes[k] = t2[k];
        sourceCounts[k] = n2[k];
    }
    return true;
}

int AddGarrisonHero(map::NewMapGame& g, int32_t player, int32_t town, const OwnershipContext& c, uint8_t& result) {
    result = 0;
    if (player < 0 || player >= map::kPlayerCount || town < 0 || size_t(town) >= g.towns.size()) return kNotReproduced;
    TownState& t = g.towns[size_t(town)];
    if (t.visitingHero < 0 || t.garrisonHero >= 0) return 0;
    HeroState* h = HeroAt(g, t.visitingHero);
    if (!h) return kNotReproduced;
    if (!ArmyMerge(h->armyTypes, h->armyCounts, t.garrisonTypes, t.garrisonCounts)) return 0;
    RecordHideHero(g, *h, h->owner, 0, c);
    map::PlayerState& p = g.players[size_t(player)];
    // the original writes the record's next fields (the shift and m_heroes[count - 1] past +0x28 for a hacked count
    // above 8, before +0x04 for a negative one): not reproduced
    if (p.heroCount < 0 || p.heroCount > 8) return kNotReproduced;
    int found = -1;
    if (h->id != -1)
        for (int i = 0; i < p.heroCount; ++i)
            if (p.heroes[size_t(i)] == h->id) {
                found = i;
                break;
            }
    if (!RestoreHeroCell(g, *h)) return kNotReproduced;
    // A hero not in the list (found -1: an ally's visitor, a hacked save) shifts from index -1: the slot before the
    // list is the current hero (+0x04, m_heroes[-1]); with no heroes the last slot written is that one too.
    auto slot = [&p](int i) -> int32_t& { return i < 0 ? p.currentHero : p.heroes[size_t(i)]; };
    for (int i = found; i < p.heroCount - 1; ++i) slot(i) = slot(i + 1);
    slot(p.heroCount - 1) = -1;
    if (p.currentHero == h->id) {
        p.currentHero = -1;
        if (c.adv && c.localPlayer == h->owner) {
            c.adv->drawCursor = 0;
            c.adv->curHeroMobile = 0;
        }
    }
    --p.heroCount;
    t.garrisonHero = h->id;
    t.visitingHero = -1;
    result = 1;
    return 0;
}

int SwapHeroes(map::NewMapGame& g, int32_t town, int32_t currentPlayer, const OwnershipContext& c) {
    if (town < 0 || size_t(town) >= g.towns.size() || currentPlayer < 0 || currentPlayer >= map::kPlayerCount)
        return kNotReproduced;
    TownState& t = g.towns[size_t(town)];
    HeroState* garrison = HeroAt(g, t.garrisonHero);
    HeroState* visitor = HeroAt(g, t.visitingHero);
    if (!garrison || !visitor) return kNotReproduced;
    std::swap(t.garrisonHero, t.visitingHero);
    map::PlayerState& p = g.players[size_t(currentPlayer)];
    bool listed = false;
    // A count outside 1..8 ends in RemoveFromList's refusal (the original writes the record's next fields: not
    // reproduced), so the hacked lists are not read here.
    if (p.heroCount >= 1 && p.heroCount <= 8)
        for (int i = 0; i < p.heroCount; ++i) listed |= p.heroes[size_t(i)] == visitor->id;
    if (!listed) return kNotReproduced;
    RecordHideHero(g, *visitor, visitor->owner, 0, c);
    if (!RestoreHeroCell(g, *visitor)) return kNotReproduced;
    if (!RemoveFromList(p, visitor->id, visitor->owner, c)) return kNotReproduced;
    return PlaceHeroInPlay(g, garrison->id, t.owner, MakePoint(t.x, t.y, t.z), false, c);
}

int RemoveGarrisonHero(map::NewMapGame& g, int32_t town, const OwnershipContext& c) {
    if (town < 0 || size_t(town) >= g.towns.size()) return kNotReproduced;
    TownState& t = g.towns[size_t(town)];
    if (t.garrisonHero < 0) return 0;
    HeroState* h = HeroAt(g, t.garrisonHero);
    if (!h) return kNotReproduced;
    t.visitingHero = t.garrisonHero;
    t.garrisonHero = -1;
    return PlaceHeroInPlay(g, h->id, t.owner, MakePoint(t.x, t.y, t.z), false, c);
}

int CreateBoat(map::NewMapGame& g, int32_t x, int32_t y, int32_t z, int32_t owner, bool isRemoteMove, int8_t type,
               const OwnershipContext& c, int32_t& id) {
    std::vector<map::Boat>& boats = g.map.map.objects.boats;
    const size_t before = boats.size();
    id = NewBoatId(boats);
    if (id == -1) return 0;
    map::Boat& b = boats[size_t(id)];
    if (!isRemoteMove) {
        map::PlayRecord r;
        r.kind = map::PlayRecord::kShowBoat;
        r.player = uint8_t(c.localPlayer);
        r.boat.boat = id;
        r.boat.occupied = 0;
        r.boat.previousOccupied = b.unknown24;
        r.boat.occupyingHero = b.hero;
        r.boat.previousHero = b.hero;
        r.boat.location = MakePoint(x, y, z);
        r.boat.previousLocation = MakePoint(int16_t(b.x), int16_t(b.y), int16_t(b.z));
        r.boat.fresh = boats.size() != before;
        g.playRecords.push_back(r);
    }
    b.x = b.y = b.z = 0xffff;  // type_obscuring_object::initialize
    b.obscuring = 0;
    b.cellObjectType = 0;
    b.cellEntrance = 0;
    b.cellSetup = 0;
    b.y = uint16_t(y);
    b.subtype = uint8_t(type);
    b.x = uint16_t(x);
    b.z = uint16_t(z);
    b.index = uint8_t(id);
    b.active = 1;
    b.unknown1b = 2;
    b.owner = uint8_t(owner);
    b.hero = -1;
    b.unknown24 = 0;
    return map::ObscureCell(b, kBoatObject, uint32_t(id & 0xff), g.map.map.body) ? 0 : kNotReproduced;
}

}  // namespace h3::adv
