#include "h3/adv/ownership.h"

#include "h3/mod/hd_sod.h"
#include "h3/adv/env_sounds.h"
#include "h3/map/player_record.h"

#include <cstring>

#include <initializer_list>
#include <optional>

#include "h3/adv/adv_ids.h"
#include "h3/adv/hero_context.h"
#include "h3/core/refusal.h"
#include "h3/adv/new_day.h"
#include "h3/game/victory.h"
#include "h3/map/game_memory.h"
#include "h3/map/newmap_heroes.h"
#include "h3/map/overlaid_player.h"
#include "h3/mod/sodsp_movement.h"

namespace h3::adv {

namespace {

using game::HeroState;
using game::TownState;
using map::kNotReproduced;

constexpr uint32_t kBoatFlag = hero_flag::kInBoat, kTavernFlag = hero_flag::kInTavern;
constexpr uint8_t kAvailableNone = 0xff, kTavernPool = 0x40;
constexpr int32_t kTownObject = content::Raw(content::ObjectType::Town);
constexpr int32_t kTower = content::Raw(content::TownType::Tower);
constexpr int kVictoryCaptureTown = 6;

int32_t Signed10(uint32_t v) { return int32_t(v << 22) >> 22; }

// town::deallocate GOG 0x5be2d0: the town out of its owner's list.
bool DeallocateTown(map::NewMapGame& g, TownState& t, OwnershipContext& c) {
    const int32_t owner = t.owner;
    if (owner < 0 || owner >= map::kPlayerCount) return false;
    map::PlayerTowns& pt = g.playerTowns[size_t(owner)];
    map::PlayerState& ps = g.players[size_t(owner)];
    const int count = pt.count;
    int slot = -1;
    // The list up to the count unchecked: a hacked count reads the record's next fields (player_record.h).
    for (int i = 0; i < count; ++i) {
        const std::optional<int8_t> id = map::PlayerTownAt(pt.towns, owner, i);
        if (!id) return false;
        if (uint8_t(*id) == t.number) slot = i;
    }
    if (slot < 0) return false;  // the shift would start at the current-town byte
    // the original writes the record's next fields (the shift and townIds[count - 1] past the 48 slots): not reproduced
    if (count > map::kPlayerTownCapacity) return false;
    for (int j = slot; j < count - 1; ++j) pt.towns[size_t(j)] = pt.towns[size_t(j) + 1];
    pt.towns[size_t(count) - 1] = -1;
    if (uint8_t(ps.currentTown) == t.number) ps.currentTown = -1;
    pt.count = int8_t(count - 1);
    ps.townCount = pt.count;
    ++c.townLostCalls;
    if (c.townLost) c.townLost();  // host: updateTownLocators(0, 1, 1) GOG 0x403420
    g.towns[t.number].owner = -1;
    t.owner = -1;
    return true;
}

// CNetMsg's header of a map change (CMapChange): -1, 0, the subtype, the size, 0.
std::vector<uint8_t> MapChange(int32_t type, uint32_t size) {
    std::vector<uint8_t> m(size, 0);
    const int32_t header[5] = {-1, 0, type, int32_t(size), 0};
    std::memcpy(m.data(), header, sizeof header);
    return m;
}
constexpr int32_t kRsClaimTown = 0x41d;

}  // namespace

// type_obscuring_object::restoreCell for a hero (inlined in hero::deallocate).
bool RestoreHeroCell(map::NewMapGame& g, HeroState& h) {
    if (!h.isVisible) return true;
    map::MapBody& body = g.map.map.body;
    const uint32_t p = h.mixedPosition;
    const int32_t x = Signed10(p), y = Signed10(p >> 16), z = int32_t(p << 2) >> 28;
    if (mod::HdCellOutside(x, y, z, body)) return true;  // HD.SoD's guard 0x4d7950
    const int64_t index = (int64_t(z) * body.size + y) * body.size + x;
    if (index < 0 || uint64_t(index) >= body.cells.size()) return false;
    h.isVisible = 0;
    map::MapCell& c = body.cells[size_t(index)];
    c.objectType = h.objectTypeUnder;
    c.flags = uint16_t((c.flags & uint16_t(~cell_flag::kTrigger)) | (h.objectBelowFlag & 1) << cell_flag::kTriggerShift);
    c.setup = h.objectBelowSetup;
    if (h.objectTypeUnder == kTownObject && h.objectBelowFlag) {
        const int32_t town = int32_t(h.objectBelowSetup);
        if (town < 0 || size_t(town) >= g.towns.size()) return false;  // -1: the original writes through NULL
        g.towns[size_t(town)].visitingHero = -1;
    }
    return true;
}

int32_t TownIdAt(const map::NewMapGame& g, int32_t x, int32_t y, int32_t z) {
    for (size_t i = 0; i < g.towns.size(); ++i) {
        const TownState& t = g.towns[i];
        if (t.x == x && t.y == y && t.z == z) return int32_t(i);
    }
    return -1;
}

bool IsHumanAlly(const map::NewMapGame& g, int32_t player) {
    const int32_t team = player >= 0 ? int8_t(g.map.header.U8(0x0d + size_t(player))) : player;
    return IsHumanTeam(team, g.map.header, g.players);
}

namespace {
constexpr int64_t kListSlot = int64_t(sizeof(int32_t));
int64_t HeroSlotOffset(int32_t player, int64_t k) {
    return map::GameMemory::PlayerOffset(player) + map::kRecordHeroList + kListSlot * k;
}
}  // namespace

std::optional<int> FindHeroInRecord(map::NewMapGame& g, int32_t player, int32_t id) {
    const map::GameMemory m(g);
    const std::optional<int8_t> n = m.I8(map::GameMemory::PlayerOffset(player) + map::player_field::kHeroCount);
    if (!n) return std::nullopt;
    for (int i = 0; i < *n; ++i) {
        const std::optional<int32_t> v = m.I32(HeroSlotOffset(player, i));
        if (!v) return std::nullopt;
        if (*v == id) return i;
    }
    return -1;
}

bool HeroListShiftWritable(map::NewMapGame& g, int32_t player, int pos) {
    const map::GameMemory m(g);
    const std::optional<int8_t> n = m.I8(map::GameMemory::PlayerOffset(player) + map::player_field::kHeroCount);
    if (!n) return false;
    // The writes stay at +0x04 and above, so the count byte the loop re-reads does not change on the way.
    for (int i = pos; i < *n - 1; ++i)
        if (!m.I32(HeroSlotOffset(player, i + 1)) || !m.Writable(HeroSlotOffset(player, i), kListSlot)) return false;
    return m.Writable(HeroSlotOffset(player, *n - 1), kListSlot);
}

void HeroListShift(map::NewMapGame& g, int32_t player, int pos) {
    map::GameMemory m(g);
    const int64_t countAt = map::GameMemory::PlayerOffset(player) + map::player_field::kHeroCount;
    auto count = [&] { return int32_t(*m.I8(countAt)); };
    for (int i = pos; i < count() - 1; ++i) m.PutI32(HeroSlotOffset(player, i), *m.I32(HeroSlotOffset(player, i + 1)));
    m.PutI32(HeroSlotOffset(player, count() - 1), -1);
}

namespace {
// hero::deallocate from the campaign's availability on (no player record read past here).
int DeallocateHeroTail(map::NewMapGame& g, HeroState& h, OwnershipContext& c) {
    std::array<uint8_t, game::kHeroCount>& available = g.map.scenario.heroOwner;
    if (g.campaign) {
        if (g.bigCampaignIndex == 8) {
            if (h.picture == 0x9e) available[size_t(h.id)] = kTavernPool;
        } else if (g.bigCampaignIndex == 12) {
            if (h.id == 0x96) available[0x96] = kTavernPool;
        }
    }
    h.owner = -1;
    h.destY = -1;
    h.destX = -1;
    const game::HeroWorld w = map::HeroWorldOf(g, c.rus);
    if (!(h.flags & kTavernFlag)) {
        const std::optional<int32_t> mana = MaxSpellPoints(h, *c.tables);
        if (!mana) return kNotReproduced;
        h.spellPoints = int16_t(*mana);
        const std::optional<int32_t> movement = game::CalcMaxMovement(h, *c.tables, w);
        if (!movement) return kNotReproduced;
        h.movement = h.maxMovement = *movement;
    }
    // game::setRandomHeroArmies(m_id, 0, 1): the record the id field names (a hacked save's record whose id is not
    // its index arms that other hero; cov21).
    if (!c.combatSurrendered) {
        if (size_t(h.id) >= g.heroes.size()) return kNotReproduced;
        HeroState& armed = g.heroes[size_t(h.id)];
        if (!game::SetRandomHeroArmies(armed, h.id, true, *c.tables, w, g.rng)) return kNotReproduced;
    }
    return 0;
}
}  // namespace

namespace {
// hero::deallocate's m_advWindow->updateHeroLocators(0, 1, 1).
// host: heroDeallocated - TAdventureMapWindow::updateHeroLocators GOG 0x4032e0 (0, 1, 1)
void HeroListRedrawn(OwnershipContext& c) {
    ++c.heroDeallocatedCalls;
    if (c.heroDeallocated) c.heroDeallocated();
}

// hero::deallocate on an owner outside 0..7 whose record overlays bytes the port does not hold (the object library's
// heap pointers and allocator dwords for -1, m_towns' vector for 8, ...): host-dependent, refused. Noted as a refusal
// site so the callers' notes (aiQuickCombat's adjust step, doCombat's heroLoses) point here.
int HeapRecordRefusal(int line) {
    refusal::Note(__FILE__, line);
    return kNotReproduced;
}
}  // namespace

int DeallocateHero(map::NewMapGame& g, int hero, bool gameLoaded, bool remoteMove, OwnershipContext& c) {
    if (hero < 0 || size_t(hero) >= g.heroes.size()) return kNotReproduced;
    HeroState& h = g.heroes[size_t(hero)];
    if (h.id < 0 || h.id >= game::kHeroCount) return kNotReproduced;
    std::array<uint8_t, game::kHeroCount>& available = g.map.scenario.heroOwner;
    const int32_t oldOwner = h.owner;
    // playersInfo[owner] unchecked: an owner outside 0..7 (an unowned hero: -1, ADV-F40; a hacked owner byte, ADV-F12)
    // works on the overlaid record, and a hacked count above 8 (ADV-F10) on the record's bytes past the list: findHero,
    // the shift and m_currHeroId through GameMemory, checked here before the first change. A negative count runs no
    // findHero loop: no slot is found and nothing shifts.
    const bool overlaid = map::IsOverlaid(oldOwner);
    const bool hackedList = overlaid || g.players[size_t(oldOwner)].heroCount > 8;
    const int64_t record = map::GameMemory::PlayerOffset(oldOwner);
    bool currentHero = false;  // m_currHeroId == m_id (overlaid owners)
    if (hackedList) {
        // Owner -1's record starts at NewfullMap+0xDC+16*209+12: its count byte is byte 1 of the class-209 template
        // vector's _End (a heap pointer with the stock objects.txt, which has 12 such templates; NULL only when the
        // library has none) and its slots are the library's pointers and allocator dwords (the vector's address high
        // byte and padding): known only for empty classes, else the step is host-dependent and refused (ADV-F40).
        const std::optional<int> found = FindHeroInRecord(g, oldOwner, h.id);
        if (!found) return HeapRecordRefusal(__LINE__);
        if (*found >= 0 && !HeroListShiftWritable(g, oldOwner, *found)) return HeapRecordRefusal(__LINE__);
    }
    if (overlaid) {
        const map::GameMemory m(g);
        const std::optional<int32_t> current = m.I32(record + map::player_field::kCurrentHero);
        if (current) {
            currentHero = *current == h.id;
            if (currentHero && !m.Writable(record + map::player_field::kCurrentHero, kListSlot)) return HeapRecordRefusal(__LINE__);
        } else if (oldOwner != -1) {
            return HeapRecordRefusal(__LINE__);
        }
        // Owner -1: m_currHeroId is the allocator byte and padding of the library's vector 210 (a heap address byte and
        // bytes the constructor leaves): if it equals the id, -1 lands in bytes no code reads, and the local-player
        // checks below cannot hold for -1, so either way nothing that is read changes.
        // The tavern swap of a retreat / surrender reads and writes m_recruits of the overlaid record (for -1 the
        // library's vector 212 pointers: writing a hero id there breaks that class's list): not reproduced.
        if (c.combatRetreated || c.combatSurrendered) return HeapRecordRefusal(__LINE__);
    }
    uint8_t freedGarrison = 0;
    const int32_t townId = TownIdAt(g, h.x, h.y, h.z);
    if (townId >= 0 && g.towns[size_t(townId)].garrisonHero == h.id) {
        g.towns[size_t(townId)].garrisonHero = -1;
        freedGarrison = 1;
    }
    if (gameLoaded && !remoteMove) {
        // CMCDeadHero (0x1c: the hero at +0x14, its location at +0x18) through sendMapChange.
        if (c.sendMapChange) {
            std::vector<uint8_t> m(0x1c, 0);
            const int32_t header[5] = {-1, 0, 0x423, 0x1c, 0};
            std::memcpy(m.data(), header, sizeof header);
            const int32_t id = h.id;
            std::memcpy(m.data() + 0x14, &id, 4);
            const uint16_t px = uint16_t(h.x & 0x3ff), pyz = uint16_t((h.y & 0x3ff) | (h.z & 0xf) << 10);
            std::memcpy(m.data() + 0x18, &px, 2);
            std::memcpy(m.data() + 0x1a, &pyz, 2);
            c.sendMapChange(m);
        }
        // Inlined here: game::recordHideHero GOG 0x49c720 (new type_record_hide_hero(this, -1, freed) pushed)
        map::PlayRecord r;
        r.kind = map::PlayRecord::kHideHero;
        r.player = uint8_t(c.localPlayer);
        r.target = hero;
        r.owner = 0xff;
        r.oldOwner = h.owner;
        r.garrison = freedGarrison;
        g.playRecords.push_back(r);
    }
    // host: mobilize - advManager::hideRoute GOG 0x419300 (0, 0, 0) after mobilizeCurrHero(0, 0, 1)
    if (gameLoaded && c.mobilize && c.mobilize() != 0) return kNotReproduced;
    if (h.flags & kBoatFlag) {
        if (!mod::DeallocateInBoat(h)) return kNotReproduced;  // SoD_SP: 0x4da26b (a division by zero)
        map::Boat* boat = nullptr;  // Inlined here: game::getHeroBoat(id, 1) GOG 0x4ce900
        for (map::Boat& b : g.map.map.objects.boats)
            if (b.active && b.hero == h.id && b.unknown24 == 1) {
                boat = &b;
                break;
            }
        boat = mod::HeroBoatOrDummy(boat, true);  // HD.SoD: the dummy boat instead of NULL
        if (!boat) return kNotReproduced;  // getHeroBoat returns NULL
        boat->active = 0;
        h.flags &= ~kBoatFlag;
    }
    if (!RestoreHeroCell(g, h)) return kNotReproduced;
    if (!c.combatSurrendered)
        for (int k = 0; k < game::kArmySlotCount; ++k) {  // Inlined here: armyGroup::dismiss GOG 0x44ab60
            h.armyTypes[k] = -1;
            h.armyCounts[k] = 0;
        }
    int pos = -1;
    if (hackedList) {
        pos = *FindHeroInRecord(g, oldOwner, h.id);
        if (pos >= 0) {
            HeroListShift(g, oldOwner, pos);
            map::GameMemory m(g);
            const int64_t countAt = record + map::player_field::kHeroCount;
            m.PutU8(countAt, uint8_t(*m.U8(countAt) - 1));
        }
    }
    if (overlaid) {
        if (currentHero) {
            map::GameMemory(g).PutI32(record + map::player_field::kCurrentHero, -1);
            if (c.adv && c.localPlayer == h.owner) {
                c.adv->drawCursor = 0;
                c.adv->curHeroMobile = 0;
            }
        }
        HeroListRedrawn(c);
        available[size_t(h.id)] = kAvailableNone;
        return DeallocateHeroTail(g, h, c);
    }
    map::PlayerState& p = g.players[size_t(oldOwner)];
    if (!hackedList) {
        // findHero over the model's list (the count is 0..8 here).
        for (int i = 0; i < p.heroCount; ++i)
            if (p.heroes[size_t(i)] == h.id) {
                pos = i;
                break;
            }
    }
    if (pos >= 0 && !hackedList) {
        for (int i = pos; i < p.heroCount - 1; ++i) p.heroes[size_t(i)] = p.heroes[size_t(i) + 1];
        p.heroes[size_t(p.heroCount) - 1] = -1;
        --p.heroCount;
    }
    if (p.currentHero == h.id) {
        p.currentHero = -1;
        if (c.adv && c.localPlayer == h.owner) {
            c.adv->drawCursor = 0;
            c.adv->curHeroMobile = 0;
        }
    }
    HeroListRedrawn(c);
    available[size_t(h.id)] = kAvailableNone;
    if (c.combatRetreated || c.combatSurrendered) {
        int slot = g.rng.Range(0, 1);
        int32_t other = p.tavernHeroes[size_t(slot)];
        if (other != -1) {
            if (other < 0 || size_t(other) >= g.heroes.size()) return kNotReproduced;
            if (g.heroes[size_t(other)].flags & kTavernFlag) {
                slot = 1 - slot;
                other = p.tavernHeroes[size_t(slot)];
            }
            if (other != -1) {
                if (other < 0 || other >= game::kHeroCount) return kNotReproduced;
                if (available[size_t(other)] == kTavernPool) available[size_t(other)] = kAvailableNone;
            }
        }
        p.tavernHeroes[size_t(slot)] = h.id;
        available[size_t(h.id)] = kTavernPool;
        h.flags |= kTavernFlag;
    }
    return DeallocateHeroTail(g, h, c);
}

int HeroLoses(map::NewMapGame& g, int hero, int vanishSound, OwnershipContext& c) {
    if (hero < 0 || size_t(hero) >= g.heroes.size()) return kNotReproduced;
    if (c.heroLosing) c.heroLosing();  // completeDraw(0), updateScreen(0, 0)
    const int8_t owner = g.heroes[size_t(hero)].owner;
    if (DeallocateHero(g, hero, true, false, c) != 0) return kNotReproduced;
    FizzleCenterSound(c.completeDraw, vanishSound, g.rng);  // the inlined fizzleCenter's sample
    // Its screen: a known sound only (the others return before it).
    const bool known = vanishSound == int(FizzleSound::kKillFade) || vanishSound == int(FizzleSound::kPickup);
    // drawing only: mouseManager::hidePointer GOG 0x50d540 and showPointer GOG 0x50d5b0 around the fizzle (the
    // platform draws the pointer over the finished frame: nothing to hide).
    if (c.completeDraw && known && c.fizzleDraw) c.fizzleDraw();
    // advManager::updateRadar GOG 0x413790 (1, 1, 0, 0, 0) and TAdventureMapWindow::updateHeroLocators GOG 0x4032e0
    // (-1, 1, 1): the host's screen.
    if (c.heroLost) c.heroLost();
    if (game::HeroKilled(g, g.heroes[size_t(hero)], *c.tables)) {
        g.map.header.SetU8(0x9f, uint8_t(owner));  // the loser
        ++c.checkEndGameCalls;
        if (!c.checkEndGame || c.checkEndGame() != 0) return kNotReproduced;
    }
    return 0;
}

map::TownWorld PlayTownWorld(map::NewMapGame& g, const OwnershipContext& c) {
    map::TownWorld w;
    w.constants = c.townConstants;
    w.creatures = c.tables->creatures;
    w.mapKind = g.mapKind;
    w.header = &g.map.header;
    w.body = &g.map.map.body;
    w.mapWidth = g.map.scenario.mapWidth;
    w.mapHeight = g.map.scenario.mapHeight;
    w.dwellings = &g.map.map.objects.dwellings;
    w.players = &g.playerTowns;
    w.records = &g.shroudRecords;
    w.currentPlayer = uint8_t(c.localPlayer);
    w.replaying = c.replaying;
    w.newMap = g.newMapFlag;
    w.heroes = &g.heroes;
    w.towns = &g.towns;
    w.playRecords = &g.playRecords;
    return w;
}

namespace {

// game::claimTown's `m_townIds[m_numTowns] = town; m_numTowns++` (decomp game.cpp claimTown): a count outside 0..47 (a
// hacked byte) writes the record's other bytes - -1 the current town (+0x3f), -2 the count itself (then incremented
// from the town's number), below the previous records' bytes; 48..75 the row past the slots and the placement help;
// 76 and on the shipyards' vector (heap pointers): over map::GameMemory, with the count byte re-read for the increment.
bool TownAppendWritable(map::NewMapGame& g, int32_t owner) {
    const int8_t n = g.playerTowns[size_t(owner)].count;
    if (n >= 0 && n < map::kPlayerTownCapacity) return true;
    const map::GameMemory m(g);
    const int64_t record = map::GameMemory::PlayerOffset(owner);
    return m.Writable(record + map::kRecordTownList + n, 1) && m.Writable(record + map::player_field::kTownCount, 1);
}

bool AppendTown(map::NewMapGame& g, int32_t owner, int32_t number) {
    map::PlayerTowns& pt = g.playerTowns[size_t(owner)];
    if (pt.count >= 0 && pt.count < map::kPlayerTownCapacity) {
        pt.towns[size_t(pt.count)] = int8_t(uint8_t(number));
        ++pt.count;
        g.players[size_t(owner)].townCount = pt.count;
        return true;
    }
    map::GameMemory m(g);
    const int64_t record = map::GameMemory::PlayerOffset(owner);
    if (!m.PutU8(record + map::kRecordTownList + pt.count, uint8_t(number))) return false;
    const int64_t countAt = record + map::player_field::kTownCount;
    const std::optional<uint8_t> n = m.U8(countAt);
    return n && m.PutU8(countAt, uint8_t(*n + 1));
}

}  // namespace

int ClaimTown(map::NewMapGame& g, int32_t number, int32_t owner, bool isRemoteMove, bool checkEndGame,
              OwnershipContext& c) {
    if (number < 0 || size_t(number) >= g.towns.size()) return kNotReproduced;
    map::TownWorld w = PlayTownWorld(g, c);
    TownState& t = g.towns[size_t(number)];
    const int32_t oldOwner = t.owner;
    if (oldOwner == owner) return 0;
    if (owner < -1 || owner >= map::kPlayerCount) return kNotReproduced;
    // ADV-F10: a hacked town count (outside 0..47) appends over the record's other bytes (map::GameMemory, below):
    // checked here, before the first change.
    if (owner >= 0 && !isRemoteMove && !TownAppendWritable(g, owner)) return kNotReproduced;
    if (!g.newMapFlag && !isRemoteMove) {  // Inlined here: game::recordClaimTown GOG 0x49c190
        // CMCClaimTown (RS_CLAIM_TOWN 0x41d, 0x1c bytes: the town as a signed char at +0x14 - its next three bytes are
        // the constructor's stack, 0 here -, the new owner at +0x18) through sendMapChange GOG 0x482390.
        if (c.sendMapChange) {
            constexpr uint32_t kClaimTownSize = 0x1c;
            constexpr size_t kTownAt = 0x14, kOwnerAt = 0x18;
            std::vector<uint8_t> m = MapChange(kRsClaimTown, kClaimTownSize);
            m[kTownAt] = uint8_t(number);
            std::memcpy(m.data() + kOwnerAt, &owner, sizeof owner);
            c.sendMapChange(m);
        }
        map::PlayRecord r;
        r.kind = map::PlayRecord::kClaimTown;
        r.player = uint8_t(c.localPlayer);
        r.target = number;
        r.owner = uint8_t(owner);
        r.oldOwner = t.owner;
        g.playRecords.push_back(r);
    }
    t.unk32 = 0;
    if (!isRemoteMove && map::OwnerDwellingBonus(oldOwner, owner, -1, w) != 0) return kNotReproduced;
    if (t.owner != -1) {
        const map::MapHeader& h = g.map.header;
        const int32_t oldTeam = t.owner >= 0 ? int8_t(h.U8(0x0d + size_t(t.owner))) : t.owner;
        const int32_t newTeam = owner >= 0 ? int8_t(h.U8(0x0d + size_t(owner))) : owner;
        if (oldTeam >= 0 && !IsHumanTeam(oldTeam, h, g.players) && IsHumanTeam(newTeam, h, g.players))
            t.builtThisTurn = 0;
        if (!DeallocateTown(g, t, c)) return kNotReproduced;
    }
    t.owner = int8_t(owner);
    if (isRemoteMove) return 0;  // the receiver of CMCClaimTown: no list, army, victory, visibility or bonus
    if (!map::ClearTownArmy(t, w)) return kNotReproduced;
    if (t.owner != -1) {
        if (!AppendTown(g, owner, number)) return kNotReproduced;
        map::MapHeader& h = g.map.header;
        if (checkEndGame && h.U8(0x30) == kVictoryCaptureTown &&
            int8_t(t.number) == TownIdAt(g, h.I32(0x48), h.I32(0x4c), h.I32(0x50))) {
            // Inlined here: VictoryConditionStruct::isTownCaptureTarget GOG 0x5f2260 (the test above)
            // Inlined here: VictoryConditionStruct::checkForTownCaptureWin GOG 0x5f22a0 (the block below)
            const int32_t local = c.localPlayer;
            if (local < 0 || local >= map::kPlayerCount) return kNotReproduced;
            if (c.activePlayer && !g.isDead[size_t(local)] && (IsHumanAlly(g, local) || h.U8(0x32) != 0)) {
                const int32_t target = TownIdAt(g, h.I32(0x48), h.I32(0x4c), h.I32(0x50));
                if (target >= 0) {
                    h.SetU8(0x79, uint8_t(g.towns[size_t(target)].owner));
                    h.SetU8(0x78, 1);
                    ++c.checkEndGameCalls;
                    if (!c.checkEndGame || c.checkEndGame() != 0) return kNotReproduced;
                }
            }
        }
        if (!map::SetVisibility(t.x, t.y, t.z, owner, 5, false, w)) return kNotReproduced;
        if (t.type == kTower) {
            if ((t.built & game::BuildingBit(kLookoutTower)) && !map::SetVisibility(t.x, t.y, t.z, owner, 20, false, w))
                return kNotReproduced;
            if (t.built & game::BuildingBit(kGrailBuilding)) {
                if (!map::SetVisibility(w.mapWidth / 2, w.mapHeight / 2, 0, owner, w.mapWidth, false, w))
                    return kNotReproduced;
                if (g.map.map.body.underground != 0 &&
                    !map::SetVisibility(w.mapWidth / 2, w.mapHeight / 2, 1, owner, w.mapWidth, false, w))
                    return kNotReproduced;
            }
        }
    }
    return map::OwnerDwellingBonus(oldOwner, owner, 1, w);
}

namespace {
constexpr int32_t kRsRecruitHero = 0x424, kRsHideHero = 0x426;
// CMCHideHero / CMCRecruitHero (netmsg.h): their sizes and fields after the CNetMsg header.
constexpr uint32_t kHideHeroSize = 0x18, kRecruitHeroSize = 0x20;
constexpr size_t kChangeHeroAt = 0x14, kChangePointXAt = 0x18, kChangePointYzAt = 0x1a, kChangePlayerAt = 0x1c;
}  // namespace

void SendHideHero(int32_t heroId, const OwnershipContext& c) {
    if (!c.sendMapChange) return;
    std::vector<uint8_t> m = MapChange(kRsHideHero, kHideHeroSize);
    std::memcpy(m.data() + kChangeHeroAt, &heroId, sizeof heroId);
    c.sendMapChange(m);
}

void SendRecruitHero(int32_t heroId, uint32_t point, const OwnershipContext& c) {
    if (!c.sendMapChange) return;
    std::vector<uint8_t> m = MapChange(kRsRecruitHero, kRecruitHeroSize);
    std::memcpy(m.data() + kChangeHeroAt, &heroId, sizeof heroId);
    // type_point: x (10 bits), y (10 bits at 16), z (4 bits at 26); the bits past them are the caller's stack.
    const uint16_t px = uint16_t(PointX(point) & 0x3ff), pyz = uint16_t((PointY(point) & 0x3ff) | (PointZ(point) & 0xf) << 10);
    std::memcpy(m.data() + kChangePointXAt, &px, sizeof px);
    std::memcpy(m.data() + kChangePointYzAt, &pyz, sizeof pyz);
    const int32_t player = c.localPlayer;  // g_netLocalGamePos
    std::memcpy(m.data() + kChangePlayerAt, &player, sizeof player);
    c.sendMapChange(m);
}

std::function<void(const game::HeroState&)> LookInPlay(map::NewMapGame& g, const OwnershipContext& c,
                                                       const game::HeroLevelConstants* levels) {
    return [&g, &c, levels](const game::HeroState& h) {
        if (!levels || !c.tables) return;
        const std::optional<int32_t> radius = game::ScoutingRadius(h, *c.tables, *levels);
        if (!radius) return;
        map::TownWorld w = PlayTownWorld(g, c);
        map::SetVisibility(h.x, h.y, h.z, h.owner, *radius, false, w);
    };
}

int PlaceHeroInPlay(map::NewMapGame& g, int hero, int32_t player, uint32_t point, bool resetFlags,
                    const OwnershipContext& c) {
    // town::placeInMap GOG 0x5c13b0's inlined getHero: -1 (a hacked hero record's own id) is NULL and hero::placeInMap
    // faults on it; an id past the heroes reads unknown memory. Both refused.
    if (hero < 0 || size_t(hero) >= g.heroes.size()) return kNotReproduced;
    map::TownWorld tw = PlayTownWorld(g, c);
    tw.spells = c.tables->spells;
    map::HeroPlacement hp;
    hp.towns = &tw;
    hp.heroes = &g.heroes;
    hp.players = &g.players;
    hp.scenario = &g.map.scenario;
    std::vector<map::ShowHeroRecord> records;
    hp.records = &records;
    hp.rus = c.rus;
    // Inlined here: type_obscuring_object::obscureCell(HERO, id) GOG 0x4d75d0 is map::ObscureHeroCell, the last step of
    // map::PlaceHero.
    const int r = map::PlaceHero(hero, player, point, resetFlags, hp);
    // Inlined here: game::recordShowHero GOG 0x49cb20 (the kShowHero records below)
    for (const map::ShowHeroRecord& sr : records) {  // game::recordShowHero during play
        map::PlayRecord pr;
        pr.kind = map::PlayRecord::kShowHero;
        pr.show = sr;
        g.playRecords.push_back(pr);
    }
    if (r != 0) return kNotReproduced;
    game::HeroLooks(g.heroes[size_t(hero)]);
    SendRecruitHero(g.heroes[size_t(hero)].id, point, c);  // hero::placeInMap's CMCRecruitHero (m_id)
    return 0;
}

}  // namespace h3::adv
