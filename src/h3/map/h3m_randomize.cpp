#include "h3/map/h3m_randomize.h"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <cstdio>

#include "h3/game/hero_level.h"
#include "h3/game/town_data.h"
#include "h3/map/map_ids.h"
#include "h3/mod/sodsp_map.h"

namespace h3::map {

namespace {

using O = content::ObjectType;
using content::Raw;

constexpr uint16_t kEntrance = 0x1000;
constexpr int32_t kHero = Raw(O::Hero);
constexpr int32_t kFirstElemental = Raw(content::CreatureId::AirElemental);   // 112..115: the four elementals,
constexpr int32_t kLastElemental = Raw(content::CreatureId::WaterElemental);  // the creatures RoE does not have
constexpr int32_t kTroglodyte = Raw(content::CreatureId::Troglodyte);
constexpr int32_t kGenerator2 = Raw(O::CreatureGenerator2);
constexpr int32_t kMagicSpring = Raw(O::MagicSpring);
constexpr int32_t kMonolithOneWayExit = Raw(O::MonolithOneWayExit);
constexpr int32_t kFirstShrine = Raw(O::ShrineOfMagicIncantation);  // 88..90: spell levels 1..3
constexpr int32_t kWood = Raw(content::Resource::Wood);
constexpr int32_t kOre = Raw(content::Resource::Ore);
constexpr int32_t kGems = Raw(content::Resource::Gems);
constexpr int32_t kGold = Raw(content::Resource::Gold);
constexpr int kBlackMarketSlots = 7;  // BlackMarket::artifacts
constexpr int kUniversitySkills = 4;  // University::skills
// The cell setup's list index field (bits 13..24) of the objects that own a record in a game list.
constexpr int kSetupIndexMask = 0xFFF;
constexpr int kSetupIndexShift = 13;
constexpr int kShipyardOwnerMask = 0xFF;  // a shipyard's setup: the owner in the low byte (0xFF none)
// Fields of the cell setups randomizeEvents writes: the object's number among those of its type (bits 0..4, for the
// visit bits), a 10-bit artifact id, a 10-bit spell id, a 4-bit resource.
constexpr int kSetupNumberMask = 0x1F;
constexpr int kSetupArtifactMask = 0x3FF;
constexpr int kSetupSpellMask = 0x3FF;
constexpr int kSetupResourceMask = 0xF;

int32_t Sext(uint32_t v, int bits) { return int32_t(v << (32 - bits)) >> (32 - bits); }

MapCell* CellAt(MapBody& m, int64_t index) {
    return index >= 0 && index < int64_t(m.cells.size()) ? &m.cells[size_t(index)] : nullptr;
}

int64_t CellIndex(const MapBody& m, int32_t x, int32_t y, int32_t z) {
    return (int64_t(z) * m.size + y) * m.size + x;
}

// The monolith cases index the game's teleport pools with the cell's subtype (a signed short, `colour << 4`) without a
// range check. The pools are one run of 4-byte vectors from game+0x4e67c: slots 0..7 the two-way monoliths, 8..15 the
// one-way exits, 16 the whirlpools, 17 the subterranean gates and 18 their pairs (the point goes in as the pair's
// long). The vector before them is no vector (+0x4e678 m_viewFrame) and slot 19 holds the event record pointers.
// push_back of the point; nullopt for a slot outside 0..18.
std::optional<uint32_t> PushTeleport(ObjectLists& l, int32_t slot, uint32_t point) {
    std::vector<uint32_t>* v = nullptr;
    if (slot >= 0 && slot < 8) v = &l.monolithsTwoWay[size_t(slot)];
    else if (slot >= 8 && slot < 16) v = &l.monolithsOneWay[size_t(slot - 8)];
    else if (slot == 16) v = &l.whirlpools;
    else if (slot == 17) v = &l.gates.positions;
    if (v) {
        v->push_back(point);
        return uint32_t(v->size() - 1);
    }
    if (slot != 18) return std::nullopt;
    l.gates.exits.push_back(int32_t(point));
    return uint32_t(l.gates.exits.size() - 1);
}

bool Elemental(int32_t creature) { return creature >= kFirstElemental && creature <= kLastElemental; }

// The entry of the exe's town creature table (0x6747b4 (0x6737d4), 9 towns × {7 creatures, 7 upgrades}) the original
// reads at a flat index; nullopt past the table (the original reads the following data).
std::optional<int32_t> TownCreature(int64_t index) {
    if (index < 0 || index >= int64_t(game::kTownTypeCount) * game::kTownCreatureCount) return std::nullopt;
    return (&game::kTownCreatures[0][0])[index];
}

// H3CreatureBank::UpgradeStack_0047AA50 GOG 0x47b120 (ENG 0x47aa50, RUS 0x47b0d0) [H3Creature::HasUpgrade]: the
// creature is the entry of its town and level (or, at level + 7, an upgraded one with level + 7 still below 7). Its
// level is the one found. nullopt: a creature outside the table or an entry past the town table.
std::optional<bool> HasUpgrade(int32_t creature, const std::vector<game::CreatureInfo>& creatures, int32_t* found) {
    if (creature < 0 || size_t(creature) >= creatures.size()) return std::nullopt;
    const game::CreatureInfo& c = creatures[size_t(creature)];
    if (c.town == -1) return false;
    int32_t level = c.level;
    std::optional<int32_t> e = TownCreature(int64_t(c.town) * game::kTownCreatureCount + level);
    if (!e) return std::nullopt;
    if (creature != *e) {
        level += game::kDwellingLevelCount;
        e = TownCreature(int64_t(c.town) * game::kTownCreatureCount + level);
        if (!e) return std::nullopt;
        if (creature != *e) return false;
    }
    if (found) *found = level;
    return level >= 0 && level < game::kDwellingLevelCount;
}

// upgradedCreatureType GOG 0x47b1a0 (ENG 0x47aad0, RUS 0x47b150) [H3Creature::GetUpgrade]: the entry 7 after the
// creature's when HasUpgrade holds, else −1.
std::optional<int32_t> GetUpgrade(int32_t creature, const std::vector<game::CreatureInfo>& creatures) {
    int32_t level = 0;
    const std::optional<bool> has = HasUpgrade(creature, creatures, &level);
    if (!has) return std::nullopt;
    if (!*has) return -1;
    return TownCreature(int64_t(creatures[size_t(creature)].town) * game::kTownCreatureCount + level +
                        game::kDwellingLevelCount);
}

// Whether the dwelling's bonus would change in an owner's towns (generator::updateBonus 0x4b84a0 (0x4b85b0), and the
// old owner's part of claimGenerator): the towns are not modelled, so an owner with towns of the creature's faction is
// not reproduced. nullopt also for an owner past the players or a creature past the table. Refuses (kNotReproduced at
// the callers) town::changeGeneratorBonus GOG 0x5bfe50: the towns' dwelling bonus is not part of this model.
std::optional<bool> TouchesTowns(const Dwelling& d, int32_t owner, const RandomizeState& st,
                                 const RandomizeContext& ctx) {
    if (owner < 0) return false;
    if (owner >= kPlayerCount) return std::nullopt;
    const int32_t creature = d.creatures[0];
    if (ctx.objects.mapKind == 0 && Elemental(creature)) return false;
    const std::vector<game::CreatureInfo>& creatures = *ctx.objects.creatures;
    if (creature < 0 || size_t(creature) >= creatures.size()) return std::nullopt;
    if (creatures[size_t(creature)].town == -1) return false;
    return (*st.players)[size_t(owner)].townCount > 0;
}

// VictoryConditionStruct::checkForFlaggedGeneratorWin 0x5f29a0 (0x5f2dc0): the "flag all dwellings" victory (type 8)
// of the active player, when a human of its team plays or the condition applies to computers too (+2), and every
// dwelling's owner is of its team. Won: the original writes the winner and calls checkEndGame — not reproduced
// (nullopt), as is an active player outside 0..7 (isDead is read past the array).
std::optional<bool> FlaggedGeneratorWin(const MapObjects& s, const RandomizeState& st, const RandomizeContext& ctx) {
    const MapHeader& h = *ctx.header;
    if (h.U8(0x30) != kVictoryFlagDwellings || !ctx.activePlayer) return false;
    const int32_t cur = ctx.currentPlayer;
    if (cur < 0 || cur >= kPlayerCount) return std::nullopt;
    if (ctx.isDead[size_t(cur)]) return false;
    auto team = [&](int32_t p) { return int8_t(h.U8(0x0D + size_t(p))); };
    bool human = false;
    if (team(cur) >= 0)
        for (int32_t i = 0; i < kPlayerCount && !human; ++i)
            human = team(i) == team(cur) && (*st.players)[size_t(i)].human != 0;  // H3Main::IsHuman 0x4ce600: +0xE2
    if (!human && h.U8(0x32) == 0) return false;
    for (const Dwelling& d : s.dwellings) {
        const int32_t owner = int8_t(d.owner);
        if (owner < 0 || h.U8(0x0D + size_t(owner)) != h.U8(0x0D + size_t(cur))) return false;
    }
    return std::nullopt;  // won
}

// The packed point of a cell in a list: x and y as signed 10-bit fields, z as a signed 4-bit field.
void UnpackPoint(uint32_t p, int32_t& x, int32_t& y, int32_t& z) {
    x = Sext(p & kPointCoordMask, kPointCoordBits);
    y = Sext((p >> kPointYShift) & kPointCoordMask, kPointCoordBits);
    z = Sext((p >> kPointZShift) & kPointZMask, kPointZBits);
}

// game::setVisibility(x, y, z, player, 3, 0) as the claim functions call it (SetVisibility of town_setup.h).
bool Reveal(int32_t x, int32_t y, int32_t z, int32_t player, const RandomizeState& st, const RandomizeContext& ctx) {
    TownWorld w;
    w.constants = ctx.townConstants;
    w.header = ctx.header;
    w.body = ctx.objects.body;
    w.mapWidth = ctx.objects.mapWidth;
    w.mapHeight = ctx.objects.mapHeight;
    w.records = st.records;
    w.currentPlayer = uint8_t(ctx.currentPlayer);
    w.replaying = ctx.replaying;
    return SetVisibility(x, y, z, player, 3, false, w);
}

}  // namespace

uint32_t PackPoint(int32_t x, int32_t y, int32_t z) {
    return uint32_t(x & kPointCoordMask) | uint32_t(y & kPointCoordMask) << kPointYShift |
           uint32_t(z & kPointZMask) << kPointZShift;
}

std::optional<int32_t> RandomSpell(uint32_t levels, ScenarioState& scenario, const RandomizeContext& ctx) {
    const std::vector<game::SpellInfo>& spells = *ctx.spells;
    constexpr int kSpells = game::kHeroSpellCount;
    if (spells.size() < size_t(kSpells)) return std::nullopt;
    for (int i = 0; i < kSpells; ++i)  // every pass tests level − 1 in bitset<5> (0x4d2630 throws past it)
        if (uint32_t(spells[size_t(i)].level - 1) >= 5) return std::nullopt;
    auto ofLevel = [&](int i) { return ((levels >> uint32_t(spells[size_t(i)].level - 1)) & 1) != 0; };
    for (;;) {
        int32_t count = 0;
        for (int i = 0; i < kSpells; ++i)
            if (ofLevel(i) && spells[size_t(i)].school != 0 && !scenario.disabledShrines[size_t(i)]) ++count;
        if (count != 0) {
            const int32_t pick = ctx.objects.rng->Range(0, count - 1);
            int32_t seen = 0;
            int i = 0;
            for (; i < kSpells; ++i) {
                if (!ofLevel(i) || spells[size_t(i)].school == 0 || scenario.disabledShrines[size_t(i)]) continue;
                if (seen == pick) break;
                ++seen;
            }
            scenario.disabledShrines[size_t(i)] = 1;  // i < 70: pick < count
            return i;
        }
        // All of them used: the ones not disabled become available again (the original recurses).
        int32_t freed = 0;
        for (int i = 0; i < kSpells; ++i)
            if (ofLevel(i) && spells[size_t(i)].school != 0 && !scenario.disabledSpells[size_t(i)]) {
                scenario.disabledShrines[size_t(i)] = 0;
                ++freed;
            }
        if (freed <= 0) return -1;
    }
}

int RandomizeUniversity(MapCell& c, const RandomizeState& st, const RandomizeContext& ctx) {
    const ScenarioState& sc = *st.scenario;
    uint32_t skills = 0;  // bitset<28> of the skills not banned
    for (size_t i = 0; i < size_t(game::kSecondarySkillCount); ++i)
        if (!sc.bannedSkills[i]) skills |= 1u << i;
    int32_t high = int32_t(std::bitset<32>(skills).count()) - 1;  // the nibble table 0x67729c counts the bits
    University u;
    for (int k = 0; k < kUniversitySkills; ++k, --high) {
        int32_t pick = ctx.objects.rng->Range(0, high);
        uint32_t i = 0;
        for (;; ++i) {
            if (i >= uint32_t(game::kSecondarySkillCount)) return kNotReproduced;  // bitset<28>::test throws
            if (!((skills >> i) & 1)) continue;
            if (pick == 0) break;
            --pick;
        }
        u.skills[size_t(k)] = int32_t(i);
        skills &= ~(1u << i);
    }
    std::vector<University>& list = st.lists->universities;
    c.setup = (c.setup & 0xFE00001Fu) | (uint32_t(list.size()) & kSetupIndexMask) << kSetupIndexShift;
    list.push_back(u);
    return 0;
}

// Wrapper: HasUpgrade without the level found.
std::optional<bool> CreatureHasUpgrade(int32_t creature, const std::vector<game::CreatureInfo>& creatures) {
    return HasUpgrade(creature, creatures, nullptr);
}

// Wrapper: GetUpgrade.
std::optional<int32_t> CreatureUpgrade(int32_t creature, const std::vector<game::CreatureInfo>& creatures) {
    return GetUpgrade(creature, creatures);
}

int InitializeCreatureBank(CreatureBank& b, int32_t type, const RandomizeContext& ctx) {
    const std::vector<game::CreatureBankSetup>& banks = *ctx.banks;
    if (type < 0 || size_t(type) >= banks.size()) return kNotReproduced;
    Random& rng = *ctx.objects.rng;
    int32_t roll = rng.Range(1, 100);
    int level = 0;
    for (; level < 3; ++level) {
        roll -= int8_t(banks[size_t(type)].states[level].chance);
        if (roll <= 0) break;
    }
    const game::CreatureBankState& s = banks[size_t(type)].states[level];
    for (int k = 0; k < game::kArmySlotCount; ++k) {  // also the 7 resources
        b.guards.types[k] = s.guardType[k];
        b.guards.counts[k] = s.guardCount[k];
        b.resources[size_t(k)] = s.resources[k];
    }
    b.rewardType = s.rewardType;
    b.rewardCount = s.rewardCount;
    // Relics, major, minor, then treasure artifacts (+0x5e, +0x5d, +0x5c, +0x5b).
    static constexpr int kSlots[4] = {3, 2, 1, 0};
    static constexpr int32_t kLevels[4] = {kArtClassRelic, kArtClassMajor, kArtClassMinor, kArtClassTreasure};
    for (int a = 0; a < game::kBankArtifactSlots; ++a)
        for (int i = 0; i < int8_t(s.artifacts[kSlots[a]]); ++i) {
            const std::optional<int32_t> art = RandomArtifactOfLevel(kLevels[a], ctx.objects);
            if (!art) return kNotReproduced;
            b.artifacts.push_back(*art);
        }
    // H3Army::GetStackCount 0x44a990 (0x44b220); the split stacks go into the free slots from `slot` on
    // Inlined here: armyGroup::getNumArmies GOG 0x44acc0 (the stack count below)
    // (H3Army::AddStack 0x44a9b0 (0x44b240) with a slot: type, count := max(count, 0) + amount).
    Army& g = b.guards;
    // Inlined here: armyGroup::getNumArmies GOG 0x44acc0 (the stacks with a type).
    int stacks = 0;
    for (int k = 0; k < game::kArmySlotCount; ++k)
        if (g.types[k] != -1) ++stacks;
    auto split = [&](int from, int stack, int divisor) {
        int slot = from;
        for (int div = divisor; div > 1; --div) {
            while (slot < game::kArmySlotCount && g.types[slot] != -1) ++slot;
            if (slot == game::kArmySlotCount) break;
            // Inlined here: armyGroup::add GOG 0x44ace0 (with a slot: type, count := max(count, 0) + part).
            const int32_t part = g.counts[stack] / div;
            g.counts[stack] -= part;
            g.types[slot] = g.types[stack];
            if (g.counts[slot] < 0) g.counts[slot] = 0;
            g.counts[slot] += part;
        }
    };
    int upgraded = 0;
    switch (stacks) {
    case 1:
        split(0, 0, 5);
        upgraded = 2;
        break;
    case 2:
        split(1, 1, 2);
        split(0, 0, 3);
        upgraded = 3;
        break;
    case 3:
        split(1, 1, 2);
        split(0, 0, 2);
        upgraded = 0;
        break;
    default:
        break;
    }
    if (rng.Range(1, 100) > int8_t(s.upgradeChance)) return 0;
    const int32_t creature = g.types[upgraded];
    if (ctx.objects.mapKind == 0 && Elemental(creature)) return 0;
    const std::optional<bool> has = HasUpgrade(creature, *ctx.objects.creatures, nullptr);
    if (!has) return kNotReproduced;
    if (!*has) return 0;
    // The RoE elemental test again (never true here: it was made above), then the upgrade.
    if (ctx.objects.mapKind == 0 && Elemental(creature)) {
        g.types[upgraded] = -1;
        return 0;
    }
    const std::optional<int32_t> up = GetUpgrade(creature, *ctx.objects.creatures);
    if (!up) return kNotReproduced;
    g.types[upgraded] = *up;
    return 0;
}

int ClaimMine(int32_t index, int32_t owner, MapObjects& s, const RandomizeState& st, const RandomizeContext& ctx) {
    if (index < 0 || size_t(index) >= s.mines.size()) return kNotReproduced;
    Mine& m = s.mines[size_t(index)];
    m.owner = uint8_t(owner);
    if (owner != -1 && !Reveal(m.x, m.y, Sext(m.z & 0xF, 4), owner, st, ctx))
        return kNotReproduced;
    return 0;
}

int ClaimGenerator(int32_t index, int32_t owner, MapObjects& s, const RandomizeState& st, const RandomizeContext& ctx) {
    if (index < 0 || size_t(index) >= s.dwellings.size()) return kNotReproduced;
    Dwelling& d = s.dwellings[size_t(index)];
    if (owner != int8_t(d.owner)) {
        const std::optional<bool> before = TouchesTowns(d, int8_t(d.owner), st, ctx);
        // Refuses town::changeGeneratorBonus GOG 0x5bfe50 (creature, −1) on the old owner's towns (not modelled).
        if (!before || *before) return kNotReproduced;
        d.owner = uint8_t(owner);
        const std::optional<bool> after = TouchesTowns(d, int8_t(d.owner), st, ctx);
        if (!after || *after) return kNotReproduced;    // generator::updateBonus: changeGeneratorBonus(creature, 1)
    }
    if (owner != -1 && !Reveal(d.x, d.y, Sext(d.z & 0xF, 4), owner, st, ctx))
        return kNotReproduced;
    const std::optional<bool> won = FlaggedGeneratorWin(s, st, ctx);
    if (!won) return kNotReproduced;
    return 0;
}

int ClaimShipyard(uint32_t point, int32_t owner, MapObjects& s, const RandomizeState& st, const RandomizeContext& ctx) {
    (void)s;
    int32_t x, y, z;
    UnpackPoint(point, x, y, z);
    MapBody& m = *ctx.objects.body;
    MapCell* c = CellAt(m, CellIndex(m, x, y, z));
    if (!c) return kNotReproduced;
    if (c->objectType == kHero) return kNotReproduced;  // the hero's restoreCell/obscureCell
    const int32_t old = int8_t(c->setup & kShipyardOwnerMask);
    if (old == owner) return 0;
    std::array<PlayerState, kPlayerCount>& players = *st.players;
    if (old >= 0) {
        if (old >= kPlayerCount) return kNotReproduced;
        std::vector<uint32_t>& list = players[size_t(old)].shipyards;
        auto it = std::find_if(list.begin(), list.end(), [&](uint32_t p) { return ((p ^ point) & kPointMask) == 0; });
        if (it != list.end()) list.erase(it);
    }
    if (owner >= 0) {
        if (owner >= kPlayerCount) return kNotReproduced;  // setVisibility skips it, the list is past the players
        if (!Reveal(x, y, z, owner, st, ctx)) return kNotReproduced;
        players[size_t(owner)].shipyards.push_back(point);
    }
    c->setup = (c->setup & ~uint32_t(kShipyardOwnerMask)) | (uint32_t(owner) & kShipyardOwnerMask);
    return 0;
}

int RandomizeEvents(MapObjects& s, const RandomizeState& st, const RandomizeContext& ctx) {
    const RandomObjectsContext& oc = ctx.objects;
    MapBody& m = *oc.body;
    Random& rng = *oc.rng;
    ObjectLists& lists = *st.lists;
    ScenarioState& sc = *st.scenario;
    const std::vector<game::CreatureInfo>& creatures = *oc.creatures;
    // The per-type counters (locals of the original, all 0 at the start).
    uint32_t arena = 0, corpse = 0, marletto = 0, garden = 0, leanTo = 0, library = 0, school = 0, spring = 0,
             mercenary = 0, mystical = 0, starAxis = 0, learningStone = 0, tree = 0, schoolOfWar = 0, whirlpool = 0;
    auto art = [&](int32_t level) { return RandomArtifactOfLevel(level, oc); };
    auto bank = [&](MapCell& c, int32_t type) {
        c.setup &= 0xFFFFE01Fu;
        c.setup = (uint32_t(lists.creatureBanks.size()) & kSetupIndexMask) << kSetupIndexShift | (c.setup & 0xFC001FFFu);
        CreatureBank b;
        if (InitializeCreatureBank(b, type, ctx) != 0) return false;
        lists.creatureBanks.push_back(std::move(b));
        return true;
    };
    // The mine (or lighthouse) whose entrance is this cell; −1 if none.
    auto mineAt = [&](int32_t x, int32_t y, int32_t z) {
        for (size_t i = 0; i < s.mines.size(); ++i)
            if (s.mines[i].x == x && s.mines[i].y == y && s.mines[i].z == z) return int32_t(i);
        return -1;
    };
    auto stop = [&](int32_t x, int32_t y, int32_t z) {
        if (st.stoppedAt) *st.stoppedAt = CellIndex(m, x, y, z);
        return kNotReproduced;
    };
    for (int32_t z = 0; z < int32_t(m.underground) + 1; ++z)
        for (int32_t y = 0; y < oc.mapHeight; ++y)
            for (int32_t x = 0; x < oc.mapWidth; ++x) {
                MapCell* cp = CellAt(m, CellIndex(m, x, y, z));
                if (!cp) return stop(x, y, z);
                MapCell& c = *cp;
                if (!(c.flags & kEntrance)) continue;
                uint32_t& d = c.setup;
                switch (c.objectType) {
                case Raw(O::Arena):
                    d = arena++;
                    break;
                case Raw(O::Artifact):
                    if (int32_t(d) >= 0) {
                        rng.Range(0, 99);  // drawn and dropped
                        d &= 0xFFFFFFF0u;
                    }
                    break;
                case Raw(O::PandorasBox): {  // Pandora's box with a negative low word: a random artifact
                    const int16_t v = int16_t(d & 0xFFFF);
                    if (v >= 0) break;
                    const uint32_t which = uint32_t(-1 - int32_t(v));
                    if (which > 4) break;
                    static constexpr int32_t kBoxLevels[5] = {kArtClassAnyButRelic, kArtClassTreasure, kArtClassMinor,
                                                              kArtClassMajor, kArtClassRelic};
                    const std::optional<int32_t> a = art(kBoxLevels[which]);
                    if (!a) return stop(x, y, z);
                    d = uint32_t(*a);
                    break;
                }
                case Raw(O::BlackMarket): {
                    static constexpr int32_t kMarket[kBlackMarketSlots] = {
                        kArtClassTreasure, kArtClassTreasure, kArtClassTreasure, kArtClassMinor,
                        kArtClassMinor,    kArtClassMinor,    kArtClassMajor};
                    BlackMarket bm;
                    for (int k = 0; k < kBlackMarketSlots; ++k) {
                        const std::optional<int32_t> a = art(kMarket[k]);
                        if (!a) return stop(x, y, z);
                        bm.artifacts[size_t(k)] = *a;
                    }
                    lists.blackMarkets.push_back(bm);
                    d = uint32_t(lists.blackMarkets.size() - 1);
                    break;
                }
                case Raw(O::Campfire):
                    d = uint32_t(rng.Range(4, 6)) << 4;
                    d |= uint32_t(rng.Range(0, 5));
                    break;
                case Raw(O::CreatureBank):  // the bank of the subtype
                    if (!bank(c, c.objectSubtype)) return stop(x, y, z);
                    break;
                case Raw(O::CreatureGenerator1):
                case Raw(O::CreatureGenerator4): {  // creature dwellings: the dwelling whose entrance is this cell claims its owner again
                    int32_t index = -1;
                    for (size_t i = 0; i < s.dwellings.size(); ++i)
                        if (s.dwellings[i].x == x && s.dwellings[i].y == y && s.dwellings[i].z == z) {
                            index = int32_t(i);
                            break;
                        }
                    if (index < 0) return stop(x, y, z);  // reads the owner of entry −1
                    if (ClaimGenerator(index, int8_t(s.dwellings[size_t(index)].owner), s, st, ctx) != 0)
                        return stop(x, y, z);
                    break;
                }
                case Raw(O::CreatureGenerator2):
                case Raw(O::CreatureGenerator3):
                    if (ctx.messages) {
                        char text[256];
                        std::snprintf(text, sizeof text,
                                      "CREATURE_GENERATOR_%d found at X:%03d - Y: %03d - Z: %03d\nPlease replace it "
                                      "with the appropriate single generator.",
                                      c.objectType == kGenerator2 ? 2 : 3, x, y, z);
                        ctx.messages->push_back(std::string("Invalid Generator|") + text);
                    }
                    break;
                case Raw(O::Corpse):
                    if (rng.Range(0, 99) < 20) {
                        const std::optional<int32_t> a = art(kArtClassTreasure | kArtClassMinor);
                        if (!a) return stop(x, y, z);
                        d = ((d & 0xFFFF0020u) ^ (corpse & kSetupNumberMask)) | ((uint32_t(*a) & kSetupArtifactMask) | 0x400) << 6;
                    } else {
                        d = ((d & 0xFFFEFFE0u) ^ (corpse & kSetupNumberMask)) | 0xFFC0;
                    }
                    ++corpse;
                    break;
                case Raw(O::MarlettoTower):
                    d = marletto++;
                    break;
                case Raw(O::DerelictShip):
                    if (!bank(c, kBankDerelictShip)) return stop(x, y, z);
                    break;
                case Raw(O::DragonUtopia):
                    if (!bank(c, kBankDragonUtopia)) return stop(x, y, z);
                    break;
                case Raw(O::Flotsam):  // one of the four outcomes (the old comment said faerie ring, type 28)
                    d = uint32_t(rng.Range(0, 3));
                    break;
                case Raw(O::FountainOfFortune): {  // bits 13..16 a luck of −1 (0) or 1..3
                    const int32_t r = rng.Range(0, 3);
                    if (r == 0) d = (d | 0x1E000) & 0xFFFFE01Fu;
                    else d = ((uint32_t(r) & 0xF) << 13 | (d & 0xFFFE1FFFu)) & 0xFFFFE01Fu;
                    break;
                }
                case Raw(O::GardenOfRevelation):
                    d = garden++;
                    break;
                case Raw(O::Garrison): {  // claimed by its owner again (CMCClaimGarrison + sendMapChange)
                    // Inlined here: CMCClaimGarrison::CMCClaimGarrison GOG 0x4c23e0 (only the local message for
                    // sendMapChange: no state).
                    // by design: sendMapChange GOG 0x482390 sends nothing here - game::resetGame GOG 0x4cecb0 cleared
                    // g_thisNetGotAdventureControl before newMap, and it sends only with that flag (and g_remoteOn).
                    if (d >= s.garrisons.size()) return stop(x, y, z);
                    Garrison& gar = s.garrisons[d];
                    const int32_t owner = int8_t(gar.owner);
                    gar.owner = uint8_t(owner);
                    if (owner != -1 && !Reveal(gar.x, gar.y, Sext(gar.z & 0xF, 4), owner, st, ctx))
                        return stop(x, y, z);
                    break;
                }
                case Raw(O::LeanTo): {  // a resource and its amount
                    const uint32_t res = uint32_t(rng.Range(0, 5)), amount = uint32_t(rng.Range(1, 5));
                    d = ((amount & 0xF) | (res & kSetupResourceMask) << 4) << 6 | (leanTo & kSetupNumberMask) | (d & 0xFFFFC020u);
                    ++leanTo;
                    break;
                }
                case Raw(O::LibraryOfEnlightenment):
                    d = library++;
                    break;
                case Raw(O::Lighthouse):  // the index of its mine record
                    d = uint32_t(mineAt(x, y, z));
                    break;
                case Raw(O::MonolithOneWayEntrance):  // wzx_HW (0x4c1f8b): an entrance joins its group's exits too
                    if (!mod::HdMapRules()) break;
                    [[fallthrough]];
                case Raw(O::MonolithOneWayExit):
                case Raw(O::MonolithTwoWay): {  // one-way exits, two-way (a subtype past 7 is another pool, PushTeleport)
                    // SoD_SP's LoHooks 0x4c1313 / 0x4c140c: single player, a WoG subtype (8+) joins no pool and keeps its
                    // setup word (the loop goes on at 0x4c1e2f).
                    if (mod::SodSpLoaded() && mod::SodSpSkipWogMonolith(int16_t(c.objectSubtype), mod::Multiplayer()))
                        break;
                    const int32_t slot = (c.objectType == Raw(O::MonolithTwoWay) ? 0 : 8) + c.objectSubtype;
                    const std::optional<uint32_t> at = PushTeleport(lists, slot, PackPoint(x, y, z));
                    if (!at) return stop(x, y, z);  // a field of the game object that is no 4-byte vector
                    d = *at;
                    break;
                }
                case Raw(O::SchoolOfMagic):
                    d = school++;
                    break;
                case Raw(O::MagicSpring): {  // the right cell of a pair takes the left one's data
                    const MapCell* left = x > 0 ? CellAt(m, CellIndex(m, x - 1, y, z)) : nullptr;
                    if (x > 0 && !left) return stop(x, y, z);
                    if (left && left->objectType == kMagicSpring && (left->flags & kEntrance)) {
                        d = left->setup;
                    } else {
                        d = (d & 0xFFFFFFE0u) | (spring & kSetupNumberMask) | 0x40;
                        ++spring;
                    }
                    break;
                }
                case Raw(O::MercenaryCamp):
                    d = mercenary++;
                    break;
                case Raw(O::Mine): {  // abandoned ones get 100..200 troglodytes; claimed by its owner again
                    const int32_t index = mineAt(x, y, z);
                    if (index < 0) return stop(x, y, z);  // entry −1
                    Mine& mine = s.mines[size_t(index)];
                    if (mine.abandoned) {
                        mine.guards.types[0] = kTroglodyte;
                        mine.guards.counts[0] = rng.Range(100, 200);
                    }
                    if (ClaimMine(index, int8_t(mine.owner), s, st, ctx) != 0) return stop(x, y, z);
                    break;
                }
                case Raw(O::Monster): {  // without a count: Range(advMapLow, advMapHigh)
                    if (d & 0xFFF) break;
                    // MOVSX [cell+0x22], then advMapLow (+0x6c) / advMapHigh (+0x70) of [0x6747b0] + sub * 0x74 with no
                    // bound (GOG 0x4c1923..0x4c195e, DI-Q8-2): a subtype past the table (or below it) reads the exe's
                    // data around it as game::CreatureRowAt gives it; unknown memory is refused.
                    const int32_t sub = c.objectSubtype;
                    int32_t low, high;
                    if (sub >= 0 && size_t(sub) < creatures.size()) {
                        low = creatures[size_t(sub)].advMapLow;
                        high = creatures[size_t(sub)].advMapHigh;
                    } else {
                        constexpr size_t kAdvMapLow = 0x6c, kAdvMapHigh = 0x70;
                        if (!ctx.heroTables) return stop(x, y, z);
                        const std::optional<int32_t> l = game::CreatureRowI32(*ctx.heroTables, sub, kAdvMapLow);
                        const std::optional<int32_t> h = game::CreatureRowI32(*ctx.heroTables, sub, kAdvMapHigh);
                        if (!l || !h) return stop(x, y, z);
                        low = *l;
                        high = *h;
                    }
                    const uint32_t n = uint32_t(rng.Range(low, high));
                    d = ((n ^ d) & 0xFFF) ^ d;
                    break;
                }
                case Raw(O::MysticalGarden): {  // gems or gold
                    const uint32_t res = rng.Range(0, 1) != 0 ? kGold : kGems;
                    d = (mystical & kSetupNumberMask) | 0x400 | (res & kSetupResourceMask) << 6 | (d & 0xFFFFFC20u);
                    ++mystical;
                    break;
                }
                case Raw(O::Obelisk):
                    if (lists.obeliskCount < 48) d = uint32_t(int32_t(lists.obeliskCount++));
                    break;
                case Raw(O::StarAxis):  // (the old comment said redwood observatory, type 58)
                    d = starAxis++;
                    break;
                case Raw(O::Pyramid): {  // a level 5 spell with a school, not disabled
                    const std::vector<game::SpellInfo>& spells = *ctx.spells;
                    if (spells.size() < size_t(game::kHeroSpellCount)) return stop(x, y, z);
                    std::vector<int32_t> pool;
                    for (int32_t i = 0; i < game::kHeroSpellCount; ++i)
                        if (spells[size_t(i)].school != 0 && spells[size_t(i)].level == 5 &&
                            !sc.disabledSpells[size_t(i)])
                            pool.push_back(i);
                    const int32_t pick = rng.Range(0, int32_t(pool.size()) - 1);
                    if (pool.empty()) return stop(x, y, z);  // reads an empty vector
                    // Inlined here: ExtraInfoUnion::setPyramid GOG 0x4c2330 (true, spell), then bits 5..12 cleared.
                    d = 1 | (uint32_t(pool[size_t(pick)]) & 0xFF) << 13 | (d & 0xFFE01FFEu);
                    d &= 0xFFFFE01Fu;
                    break;
                }
                case Raw(O::RefugeeCamp): {  // a random creature and its growth
                    const std::optional<int32_t> cr = RandomMonster(0, 6, oc);
                    if (!cr) return stop(x, y, z);
                    c.objectSubtype = int16_t(*cr);
                    d = uint32_t(creatures[size_t(*cr)].grow);
                    break;
                }
                case Raw(O::Resource): {  // without an amount: wood, ore, gold 5..10, the others 3..6
                    if (d & 0x7FFFF) break;
                    const int32_t sub = c.objectSubtype;
                    const bool common = sub == kWood || sub == kOre || sub == kGold;
                    // rng: GOG 0x4c1afa (one CALL for both arms)
                    const uint32_t n = uint32_t(common ? rng.Range(5, 10) : rng.Range(3, 6));
                    d = ((n ^ d) & 0x7FFFF) ^ d;
                    break;
                }
                case Raw(O::Scholar):  // with a reward: bits 3..5 := Range(0, 3)
                    if (d & 7) {
                        const uint32_t r = uint32_t(rng.Range(0, 3));
                        d = (d & ~0x38u) | (r & 7) << 3;
                    }
                    break;
                case Raw(O::SeaChest): {  // nothing, gold, or gold and a treasure artifact
                    const int32_t r = rng.Range(0, 99);
                    if (r < 20) {
                        d &= 0xFFFFFFF8u;
                    } else if (r < 90) {
                        d = (d & 0xFFFFFFF9u) | 1;
                    } else {
                        d = (d & 0xFFFFFFFAu) | 2;
                        const std::optional<int32_t> a = art(kArtClassTreasure);
                        if (!a) return stop(x, y, z);
                        d = (uint32_t(*a) & kSetupArtifactMask) << 3 | (d & 0xFFFFE007u);
                    }
                    break;
                }
                case Raw(O::Crypt):
                    if (!bank(c, kBankCrypt)) return stop(x, y, z);
                    break;
                case Raw(O::Shipwreck):
                    if (!bank(c, kBankShipwreck)) return stop(x, y, z);
                    break;
                case Raw(O::ShipwreckSurvivor): {  // an artifact
                    const int32_t r = rng.Range(0, 99);
                    const std::optional<int32_t> a = art(r < 55   ? kArtClassTreasure
                                                         : r < 75 ? kArtClassMinor
                                                         : r < 95 ? kArtClassMajor
                                                                  : kArtClassRelic);
                    if (!a) return stop(x, y, z);
                    d = uint32_t(*a);
                    break;
                }
                case Raw(O::Shipyard):  // with an owner: claimed again (the low byte first set to "none")
                    if ((d & kShipyardOwnerMask) != 0xFF) {
                        const int32_t owner = int8_t(d & kShipyardOwnerMask);
                        d |= kShipyardOwnerMask;
                        if (ClaimShipyard(PackPoint(x, y, z), owner, s, st, ctx) != 0) return stop(x, y, z);
                    }
                    break;
                case Raw(O::ShrineOfMagicIncantation):
                case Raw(O::ShrineOfMagicGesture):
                case Raw(O::ShrineOfMagicThought):  // shrines of magic incantation, gesture, thought: a random spell of level 1, 2, 3
                    if ((d & 0x7FE000) == 0x7FE000) {
                        const std::optional<int32_t> spell =
                            RandomSpell(1u << (c.objectType - kFirstShrine), sc, ctx);
                        if (!spell) return stop(x, y, z);
                        d = (uint32_t(*spell) & kSetupSpellMask) << 13 | (d & 0xFF801FFFu);
                    }
                    d &= 0xFFFFE01Fu;
                    break;
                case Raw(O::LearningStone):  // (the old comment said stables, type 94)
                    d = learningStone++;
                    break;
                case Raw(O::TreasureChest): {  // bits 11..14 = 2, 3, 4 (×500 gold), or a treasure artifact (bit 10)
                    int32_t r = rng.Range(0, 99);
                    if (ctx.tutorial) r = 60;
                    d &= 0xFFFFFBFFu;
                    if (r < 32) {
                        d = (d & 0xFFFF97FFu) | 0x1000;
                    } else if (r < 64) {
                        d = (d & 0xFFFF9FFFu) | 0x1800;
                    } else if (r < 95) {
                        d = (d & 0xFFFFA7FFu) | 0x2000;
                    } else {
                        const std::optional<int32_t> a = art(kArtClassTreasure);
                        if (!a) return stop(x, y, z);
                        d = (((uint32_t(*a) ^ d) & kSetupArtifactMask) ^ d) | 0x400;
                    }
                    break;
                }
                case Raw(O::TreeOfKnowledge): {
                    d = (tree & kSetupNumberMask) | (d & 0xFFFFE000u);
                    ++tree;
                    const uint32_t r = uint32_t(rng.Range(0, 2));
                    d = (r & 7) << 13 | (d & 0xFFFF1FFFu);
                    break;
                }
                case Raw(O::SubterraneanGate):
                    d = uint32_t(lists.gates.positions.size());
                    lists.gates.positions.push_back(PackPoint(x, y, z));
                    lists.gates.exits.push_back(-1);
                    break;
                case Raw(O::University):
                    if (RandomizeUniversity(c, st, ctx) != 0) return stop(x, y, z);
                    break;
                case Raw(O::Wagon): {  // a resource and an amount, then nothing (< 10) or an artifact (< 50)
                    const int32_t r = rng.Range(0, 99);
                    const uint32_t amount = uint32_t(rng.Range(2, 5)), res = uint32_t(rng.Range(0, 5));
                    // Inlined here: ExtraInfoUnion::setWagon GOG 0x4c2360 (resource, amount)
                    d = (amount & 0x1F) | 0x2000 | (res & kSetupResourceMask) << 25 | (d & 0xE1FFA000u);
                    if (r < 10) {
                        d &= ~0x2000u;
                    } else if (r < 50) {
                        const std::optional<int32_t> a = art(kArtClassTreasure | kArtClassMinor);
                        if (!a) return stop(x, y, z);
                        // Inlined here: ExtraInfoUnion::setWagon GOG 0x4c2390 (artifact)
                        d = (uint32_t(*a) & kSetupArtifactMask) << 15 | (d & 0xFE00601Fu) | 0x6000;
                    }
                    break;
                }
                case Raw(O::SchoolOfWar):  // (the old comment said war machine factory, type 106)
                    d = schoolOfWar++;
                    break;
                case Raw(O::WarriorsTomb): {  // an artifact of class 2 (30%), 4 (50%), 8 (15%), 16 (5%)
                    const int32_t r = rng.Range(0, 99);
                    const std::optional<int32_t> a = art(r < 30   ? kArtClassTreasure
                                                         : r < 80 ? kArtClassMinor
                                                         : r >= 95 ? kArtClassRelic
                                                                   : kArtClassMajor);
                    if (!a) return stop(x, y, z);
                    d = (uint32_t(*a) & kSetupArtifactMask) << 13 | (d & 0xFF80001Fu) | 1;
                    break;
                }
                case Raw(O::WaterWheel):
                    d = (d & 0xFFFFE001u) | 1;
                    break;
                case Raw(O::Whirlpool): {  // the template's cell (2, 1) gets a number, the others its data
                    if (c.draws.empty()) return stop(x, y, z);  // reads the first drawing record
                    const uint8_t tile = c.draws[0].tile;
                    if ((tile & 0xF) == 2 && (tile & 0xF0) == 0x10) {
                        d = whirlpool++;
                    } else {
                        const int32_t dy = int8_t(tile) >> 4, dx = int8_t(uint8_t(tile << 4)) >> 4;
                        const int64_t index = (int64_t(m.size) * z + y + dy - 1) * m.size + x + dx - 2;
                        const MapCell* from = CellAt(m, index);
                        if (!from) return stop(x, y, z);
                        d = from->setup;
                    }
                    lists.whirlpools.push_back(PackPoint(x, y, z));
                    break;
                }
                case Raw(O::Windmill): {  // a resource 3..6 and an amount 1..5
                    const uint32_t res = uint32_t(rng.Range(3, 6)), amount = uint32_t(rng.Range(1, 5));
                    d = ((((amount ^ d) & 0xF) ^ d) & 0xFFFE001Fu) | (res & kSetupResourceMask) << 13;
                    break;
                }
                case Raw(O::WitchHut): {  // one of the skills of its mask (all if none) that is not banned
                    uint32_t skills = d & 0x0FFFFFFF;  // bitset<28>(data)
                    d = 0;
                    if (skills == 0) skills = 0x0FFFFFFF;
                    for (size_t i = 0; i < size_t(game::kSecondarySkillCount); ++i)
                        if (sc.bannedSkills[i]) skills &= ~(1u << i);
                    const int32_t n = int32_t(std::bitset<32>(skills).count());
                    int32_t skill = -1;
                    if (n >= 1) {
                        int32_t pick = rng.Range(1, n);
                        int32_t i = 0;
                        for (; i < game::kSecondarySkillCount; ++i)
                            if (((skills >> i) & 1) && --pick < 1) break;
                        skill = i;
                    }
                    // Inlined here: ExtraInfoUnion::setWitchSkill GOG 0x4c23c0 (the skill, visited bits 5..12 cleared)
                    d = (uint32_t(skill) & 0x7F) << 13 | (d & 0xFFF0001Fu);
                    break;
                }
                default:
                    break;
                }
            }
    return 0;
}

}  // namespace h3::map
