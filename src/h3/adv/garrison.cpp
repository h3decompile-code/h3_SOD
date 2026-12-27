#include "h3/adv/garrison.h"

#include <cstring>
#include <vector>

#include "h3/adv/hero_context.h"
#include "h3/adv/hero_magic.h"
#include "h3/adv/pathfinder.h"
#include "h3/map/game_memory.h"
#include "h3/map/overlaid_player.h"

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

namespace {

// playerData::addGarrisonHero's list part (GOG 0x4ba074..0x4ba106) for a count outside 0..8 (ADV-F10): findHero
// (skipped for id -1: found -1), restoreCell, the shift from `found` (HeroListShift: -1 starts at the current hero's
// slot), the current hero (+0x04) read after it and cleared when it is the hero, then the count byte decremented. Each
// access through map::GameMemory in that order.
std::optional<int> HackedListFound(map::NewMapGame& g, int32_t player, const HeroState& h) {
    if (h.id == -1) return -1;
    return FindHeroInRecord(g, player, h.id);
}

bool HackedListRemovePossible(map::NewMapGame& g, int32_t player, const HeroState& h) {
    const std::optional<int> found = HackedListFound(g, player, h);
    if (!found || !HeroListShiftWritable(g, player, *found)) return false;
    const map::GameMemory m(g);
    const int64_t record = map::GameMemory::PlayerOffset(player);
    return m.Writable(record + map::player_field::kCurrentHero, int64_t(sizeof(int32_t))) &&
           m.Writable(record + map::player_field::kHeroCount, 1);
}

bool HackedListRemove(map::NewMapGame& g, int32_t player, HeroState& h, const OwnershipContext& c) {
    const std::optional<int> found = HackedListFound(g, player, h);
    if (!found) return false;
    if (!RestoreHeroCell(g, h)) return false;
    HeroListShift(g, player, *found);
    map::GameMemory m(g);
    const int64_t record = map::GameMemory::PlayerOffset(player);
    const int64_t current = record + map::player_field::kCurrentHero;
    if (*m.I32(current) == h.id) {
        m.PutI32(current, -1);
        if (c.adv && c.localPlayer == h.owner) {
            c.adv->drawCursor = 0;
            c.adv->curHeroMobile = 0;
        }
    }
    const int64_t countAt = record + map::player_field::kHeroCount;
    m.PutU8(countAt, uint8_t(*m.U8(countAt) - 1));
    return true;
}

}  // namespace

int AddGarrisonHero(map::NewMapGame& g, int32_t player, int32_t town, const OwnershipContext& c, uint8_t& result) {
    result = 0;
    if (player < 0 || player >= map::kPlayerCount || town < 0 || size_t(town) >= g.towns.size()) return kNotReproduced;
    TownState& t = g.towns[size_t(town)];
    if (t.visitingHero < 0 || t.garrisonHero >= 0) return 0;
    HeroState* h = HeroAt(g, t.visitingHero);
    if (!h) return kNotReproduced;
    {
        const int8_t n = g.players[size_t(player)].heroCount;
        if ((n < 0 || n > 8) && !HackedListRemovePossible(g, player, *h)) return kNotReproduced;
    }
    // Inlined here: town::getArmy GOG 0x5c1460 (no garrison hero here: the town's garrison).
    if (!ArmyMerge(h->armyTypes, h->armyCounts, t.garrisonTypes, t.garrisonCounts)) return 0;
    RecordHideHero(g, *h, h->owner, 0, c);
    SendHideHero(h->id, c);  // if (g_remoteOn) CMCHideHero (sendMapChange sends only with g_remoteOn anyway)
    map::PlayerState& p = g.players[size_t(player)];
    // ADV-F10: a hacked count above 8 or negative: the shift and m_heroes[count - 1] = -1 write the record's next
    // fields (past +0x28) or the ones before the list (+0x04, +0x00, the previous record): over the game object's
    // bytes (GameMemory), checked whole before the first change above.
    if (p.heroCount < 0 || p.heroCount > 8) {
        if (!HackedListRemove(g, player, *h, c)) return kNotReproduced;
        t.garrisonHero = h->id;
        t.visitingHero = -1;
        result = 1;
        return 0;
    }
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
    // A count outside 0..8: the original writes the record's next fields (the shift past +0x28, the last entry before
    // +0x04): not reproduced (ADV-F10).
    if (p.heroCount < 0 || p.heroCount > 8) return kNotReproduced;
    // Inlined here: playerData::findHero GOG 0x4ba9e0 (-1 for a visitor the current player does not list: an ally's
    // hero, a hacked save; QR-Q8-3).
    int found = -1;
    for (int i = 0; i < p.heroCount; ++i)
        if (p.heroes[size_t(i)] == visitor->id) {
            found = i;
            break;
        }
    RecordHideHero(g, *visitor, visitor->owner, 0, c);
    if (!RestoreHeroCell(g, *visitor)) return kNotReproduced;
    SendHideHero(visitor->id, c);  // town::swapHeroes GOG 0x5be450's CMCHideHero after restoreCell
    // The shift from the found index (0x5be512..0x5be51e): from -1 the slot before the list is the current hero
    // (+0x04, m_heroes[-1]), which takes heroes[0]; then the count down and m_heroes[count] = -1 (count 0: +0x04 again).
    auto slot = [&p](int i) -> int32_t& { return i < 0 ? p.currentHero : p.heroes[size_t(i)]; };
    for (int i = found; i < p.heroCount - 1; ++i) slot(i) = slot(i + 1);
    --p.heroCount;
    slot(p.heroCount) = -1;
    if (p.currentHero == visitor->id) {  // reads +0x04 as the shift left it
        p.currentHero = -1;
        if (c.adv && c.localPlayer == visitor->owner) {
            c.adv->drawCursor = 0;
            c.adv->curHeroMobile = 0;
        }
    }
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
        // CMCBuildBoat (RS_BUILD_BOAT 0x421, 0x1c bytes: the type_point at +0x14 - x 10 bits, y 10 bits at 16, z 4 bits
        // at 26; the bits past them are the constructor's stack, 0 here -, g_netLocalGamePos at +0x18, not the owner)
        // through sendMapChange GOG 0x482390 (GF-NETSTUB-4).
        if (c.sendMapChange) {
            constexpr int32_t kRsBuildBoat = 0x421, kBuildBoatSize = 0x1c;
            constexpr size_t kPointX = 0x14, kPointYZ = 0x16, kPlayerAt = 0x18;
            std::vector<uint8_t> m(kBuildBoatSize, 0);
            const int32_t header[5] = {-1, 0, kRsBuildBoat, kBuildBoatSize, 0};
            std::memcpy(m.data(), header, sizeof header);
            const uint16_t px = uint16_t(x & 0x3ff), pyz = uint16_t((y & 0x3ff) | (z & 0xf) << 10);
            std::memcpy(m.data() + kPointX, &px, sizeof px);
            std::memcpy(m.data() + kPointYZ, &pyz, sizeof pyz);
            const int32_t player = c.localPlayer;
            std::memcpy(m.data() + kPlayerAt, &player, sizeof player);
            c.sendMapChange(m);
        }
        // Inlined here: game::recordShowBoat GOG 0x49c900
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
    // Inlined here: type_obscuring_object::initialize GOG 0x4d74d0 (the next five lines)
    b.x = b.y = b.z = 0xffff;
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
    return map::ObscureCell(b, kBoatObject, uint32_t(id & 0xff), g.map.map.body, &g.towns) ? 0 : kNotReproduced;
}

}  // namespace h3::adv
