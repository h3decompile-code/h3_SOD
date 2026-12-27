// See hd_map_repair.h.
#include "h3/adv/hd_map_repair.h"

#include <algorithm>
#include <vector>

#include "h3/adv/adv_ids.h"
#include "h3/adv/ownership.h"

namespace h3::adv {

namespace {

using game::HeroState;
using game::TownState;
using map::MapCell;
using map::PlayerState;

constexpr int32_t kNone = -1;
constexpr int32_t kHeroObject = 0x22, kTownObject = 0x62;
constexpr int kHeroSlots = 8;
constexpr size_t kTeamsAt = 0x0d;  // the header's byte of player 0's team

class Repair {
public:
    Repair(map::NewMapGame& g, int32_t current, const std::function<int(int32_t, int32_t)>& replaceRecruit)
        : g_(g), body_(g.map.map.body), current_(current), replaceRecruit_(replaceRecruit) {}

    int Run() {
        // (HD's loop ends before the last player: seven of the eight.)
        for (int32_t p = 0; p < map::kPlayerCount - 1; ++p) {
            if (Dead(p))
                Player(p).tavernHeroes = {kNone, kNone};
            else
                FixHeroList(p);
        }
        SharedHeroes();
        for (HeroState& h : g_.heroes) Hero(h);
        for (int32_t t = int32_t(g_.towns.size()) - 1; t >= 0 && !bad_; --t) Town(t);
        Cells();
        if (current_ >= 0 && current_ < map::kPlayerCount) {
            FixHeroList(current_);
            Tavern(current_);
        }
        return bad_ ? map::kNotReproduced : 0;
    }

private:
    bool Dead(int32_t p) const { return g_.isDead[size_t(p)] == 1; }
    PlayerState& Player(int32_t p) { return g_.players[size_t(p)]; }
    static bool Owned(const HeroState& h) { return h.owner >= 0 && h.owner < map::kPlayerCount; }

    HeroState* HeroAt(int64_t id) {
        if (id >= 0 && uint64_t(id) < g_.heroes.size()) return &g_.heroes[size_t(id)];
        bad_ = true;
        return nullptr;
    }

    // getCell 0x4086d0 with HD's limits: a coordinate outside becomes the last one, a level below 0 the first.
    MapCell* CellAt(int32_t x, int32_t y, int32_t z) {
        const uint32_t last = uint32_t(body_.size) - 1;
        const size_t cx = std::min(uint32_t(x), last), cy = std::min(uint32_t(y), last);
        const size_t cz = size_t(std::clamp<int32_t>(z, 0, body_.underground));
        const size_t index = (cz * size_t(body_.size) + cy) * size_t(body_.size) + cx;
        if (index < body_.cells.size()) return &body_.cells[index];
        bad_ = true;
        return nullptr;
    }

    void RestoreCell(HeroState& h) {
        if (!RestoreHeroCell(g_, h)) bad_ = true;
    }

    static bool At(const HeroState& h, int32_t x, int32_t y, int32_t z) { return h.x == x && h.y == y && h.z == z; }
    static bool AtTown(const HeroState& h, const TownState& t) { return At(h, t.x, t.y, t.z); }
    static void MakeTown(MapCell& c, int32_t town) {
        c.objectType = kTownObject;
        c.setup = uint32_t(town);
    }

    // 0x010028e0: a living player's hero list without holes, heroes of no player and second entries; the count again.
    void FixHeroList(int32_t p) {
        if (Dead(p)) return;
        PlayerState& pl = Player(p);
        std::array<int32_t, kHeroSlots> kept;
        kept.fill(kNone);
        pl.heroCount = 0;
        for (int i = 0; i < kHeroSlots; ++i) {
            const int32_t id = pl.heroes[size_t(i)];
            if (id == kNone) continue;
            const HeroState* h = HeroAt(id);
            if (!h || !Owned(*h)) continue;
            kept[size_t(pl.heroCount++)] = id;
            for (int j = i + 1; j < kHeroSlots; ++j)
                if (pl.heroes[size_t(j)] == id) pl.heroes[size_t(j)] = kNone;
        }
        pl.heroes = kept;
    }

    // 0x01002a80: the hero out of its owner's list; a hero not there: the list put right.
    void RemoveFromList(const HeroState& h) {
        if (!Owned(h)) return;
        PlayerState& pl = Player(h.owner);
        const auto at = std::find(pl.heroes.begin(), pl.heroes.end(), h.id);
        if (at == pl.heroes.end()) {
            FixHeroList(h.owner);
            return;
        }
        std::move(at + 1, pl.heroes.end(), at);
        pl.heroes.back() = kNone;
        --pl.heroCount;
    }

    // 0x01002b50: the hero into its owner's list if it is missing there and a slot is free.
    void AddToList(const HeroState& h) {
        if (!Owned(h)) return;
        FixHeroList(h.owner);
        PlayerState& pl = Player(h.owner);
        for (int32_t& slot : pl.heroes) {
            if (slot == h.id) return;
            if (slot != kNone) continue;
            slot = h.id;
            ++pl.heroCount;
            return;
        }
    }

    // 0x01002380: a hero in two players' lists stays with its owner; the hero of a third player goes to the player
    // whose turn it is or, without one, to the human.
    void SharedHeroes() {
        for (int32_t a = 0; a < map::kPlayerCount; ++a) {
            if (Dead(a)) continue;
            for (int32_t b = a + 1; b < map::kPlayerCount; ++b) {
                if (Dead(b)) continue;
                for (int i = 0; i < kHeroSlots; ++i)
                    for (int j = 0; j < kHeroSlots; ++j) {
                        // (Read again each time: a hero taken out of the first list moves the next one here.)
                        const int32_t id = Player(a).heroes[size_t(i)];
                        if (id == kNone) break;
                        HeroState* h = HeroAt(id);
                        if (!h || h->owner == kNone) break;
                        const int32_t other = Player(b).heroes[size_t(j)];
                        if (other == kNone) continue;
                        const HeroState* o = HeroAt(other);
                        if (!o || o->owner == kNone || other != id) continue;
                        ShareOut(*h, a, i, b, j);
                    }
            }
        }
    }

    void ShareOut(HeroState& h, int32_t a, int i, int32_t b, int j) {
        bool toFirst;
        if (h.owner == a && h.owner != b) {
            toFirst = true;
        } else if (h.owner != a && h.owner == b) {
            toFirst = false;
        } else {
            const bool humanA = Player(a).human != 0, humanB = Player(b).human != 0;
            toFirst = (a == current_ && humanA) || !humanB || (humanA && b != current_);
            h.owner = Player(toFirst ? a : b).owner;
        }
        const int32_t loser = toFirst ? b : a;
        Player(loser).heroes[size_t(toFirst ? j : i)] = kNone;
        FixHeroList(loser);
    }

    void Hero(HeroState& h) {
        if (bad_) return;
        if (h.isVisible) Extend(h.z);
        EmptySlots(h.armyTypes, h.armyCounts);
        SkillOrder(h);
        if (!Owned(h) || !h.isVisible) return;
        const int32_t t = TownIdAt(g_, h.x, h.y, h.z);
        if (t != kNone) {
            TownState& town = g_.towns[size_t(t)];
            if (town.garrisonHero != h.id && town.visitingHero == kNone) town.visitingHero = h.id;
        }
        if (g_.isDead[size_t(h.owner)] != 0) RestoreCell(h);
    }

    static void EmptySlots(const int32_t (&types)[game::kArmySlotCount], int32_t (&counts)[game::kArmySlotCount]) {
        for (int i = 0; i < game::kArmySlotCount; ++i)
            if (types[i] == kNone) counts[i] = 0;
    }

    // The secondary skills' places on the screen: a skill without one gets the last, of two on one place the higher
    // level stays.
    static void SkillOrder(HeroState& h) {
        for (int k = 0; k < game::kSecondarySkillCount; ++k)
            if (h.secSkill[k] != 0 && h.secSkillPosition[k] == 0) h.secSkillPosition[k] = int8_t(h.secSkillCount);
        constexpr uint32_t kLastPlace = 0xff;  // a byte holds no higher one
        for (uint32_t place = 1; place <= std::min(uint32_t(h.secSkillCount), kLastPlace); ++place) {
            std::vector<int> there;
            for (int k = 0; k < game::kSecondarySkillCount; ++k)
                if (uint8_t(h.secSkillPosition[k]) == place) there.push_back(k);
            if (there.size() <= 1) continue;
            uint8_t best = uint8_t(h.secSkill[there[0]]);
            for (size_t i = 1; i < there.size(); ++i) {
                // (HD clears the neighbour before a better one, not the best so far.)
                const bool better = uint8_t(h.secSkill[there[i]]) > best;
                if (better) best = uint8_t(h.secSkill[there[i]]);
                const int out = there[better ? i - 1 : i];
                h.secSkillPosition[out] = 0;
                h.secSkill[out] = 0;
            }
        }
    }

    // game::isHuman 0x4ce600 as HD tests it: the whole eax, where the function sets only al. The rest is the player's
    // number times 45, so the players 6 and 7 always count as human.
    bool HumanAsHdTests(int32_t p) {
        if (p < 0 || p >= map::kPlayerCount) p = 0;
        constexpr int32_t kEaxPerPlayer = 45, kLowByte = 0xff;
        return ((p * kEaxPerPlayer) & ~kLowByte) != 0 || Player(p).human != 0;
    }

    void Town(int32_t index) {
        TownState& t = g_.towns[size_t(index)];
        MapCell* c = CellAt(t.x, t.y, t.z);
        if (!c) return;
        if (c->objectType != kTownObject && c->objectType != kHeroObject) MakeTown(*c, index);
        if (t.visitingHero == kNone) c->flags |= cell_flag::kTrigger;
        // town::getArmy 0x5c1860: the garrison hero's or the town's own
        if (t.garrisonHero >= 0) {
            HeroState* h = HeroAt(t.garrisonHero);
            if (!h) return;
            EmptySlots(h->armyTypes, h->armyCounts);
        } else {
            EmptySlots(t.garrisonTypes, t.garrisonCounts);
        }
        if (t.garrisonHero != kNone && t.garrisonHero != t.visitingHero) {
            HeroState* h = HeroAt(t.garrisonHero);
            if (!h) return;
            if (Owned(*h)) {
                FixHeroList(h->owner);
                if (!AtTown(*h, t)) {
                    if (Player(h->owner).heroCount < kHeroSlots) {
                        t.garrisonHero = kNone;
                    } else if (h->isVisible) {
                        c = CellAt(h->x, h->y, h->z);
                        if (!c) return;
                        if (c->objectType == kHeroObject && int32_t(c->setup) == h->id) {
                            RestoreCell(*h);
                            RemoveFromList(*h);
                            h->x = t.x, h->y = t.y, h->z = t.z;
                        }
                    }
                }
            }
        }
        if (t.garrisonHero != kNone) {
            HeroState* h = HeroAt(t.garrisonHero);
            if (!h) return;
            h->objectTypeUnder = kTownObject;
            h->objectBelowSetup = uint32_t(int32_t(int8_t(t.number)));
            h->isVisible = 0;
        }
        if (t.visitingHero != kNone && t.garrisonHero != t.visitingHero) {
            const HeroState* h = HeroAt(t.visitingHero);
            if (!h) return;
            // (c: the garrison hero's cell when it was looked at above.)
            const auto creatures = [&] {
                uint32_t n = 0;
                for (int i = 0; i < game::kArmySlotCount; ++i)
                    if (h->armyTypes[i] != kNone) n += uint32_t(h->armyCounts[i]);
                return n;
            };
            if (!AtTown(*h, t) || (c->objectType == kTownObject && !h->isVisible && h->owner == kNone && creatures() == 1 &&
                                   !HumanAsHdTests(t.owner)))
                t.visitingHero = kNone;
        }
        if (t.garrisonHero != kNone && t.garrisonHero == t.visitingHero) {
            HeroState* h = HeroAt(t.visitingHero);
            c = CellAt(t.x, t.y, t.z);
            if (!h || !c) return;
            if (c->objectType == kHeroObject) {
                if (int32_t(c->setup) == t.visitingHero) {
                    MakeTown(*c, index);
                } else if (int32_t(c->setup) == h->id && h->objectTypeUnder == kHeroObject &&
                           int32_t(h->objectBelowSetup) == t.visitingHero) {
                    h->objectTypeUnder = kTownObject;
                    h->objectBelowSetup = uint32_t(index);
                }
            }
            RemoveFromList(*h);
            t.visitingHero = kNone;
        }
        Extend(t.z);
    }

    // The levels with heroes or towns. (HD keeps their columns and rows too and then walks the whole level.)
    void Extend(int32_t z) {
        firstLevel_ = std::min(firstLevel_, z);
        lastLevel_ = std::max(lastLevel_, z);
    }

    void Cells() {
        for (int32_t z = std::max(firstLevel_, 0); z <= std::min(lastLevel_, 1); ++z)
            for (int32_t y = 0; y < body_.size; ++y)
                for (int32_t x = 0; x < body_.size && !bad_; ++x) {
                    MapCell& c = *CellAt(x, y, z);
                    if (c.objectType == kHeroObject && !HeroCell(c, x, y, z)) continue;
                    if (c.objectType != kTownObject) continue;
                    const int32_t t = TownIdAt(g_, x, y, z);
                    if (t != kNone) c.setup = uint32_t(t);
                }
    }

    // A cell with a hero on it. false: nothing more to do with the cell.
    bool HeroCell(MapCell& c, int32_t x, int32_t y, int32_t z) {
        HeroState* h = HeroAt(int32_t(c.setup));
        if (!h) return false;
        if (At(*h, x, y, z)) {
            if (h->owner == kNone && h->objectTypeUnder != kHeroObject) RestoreCell(*h);
        } else {
            const MapCell* own = CellAt(h->x, h->y, h->z);
            if (!own) return false;
            if (own->objectType == kHeroObject) {  // the hero stands elsewhere: what lay under it comes back here
                c.objectType = h->objectTypeUnder;
                c.setup = h->objectBelowSetup;
                c.flags = uint16_t((c.flags & uint16_t(~cell_flag::kTrigger)) |
                                   (h->objectBelowFlag & 1) << cell_flag::kTriggerShift);
            }
        }
        const int32_t index = TownIdAt(g_, x, y, z);
        if (index == kNone) {
            AddToList(*h);
            return true;
        }
        const TownState& t = g_.towns[size_t(index)];
        if (h->objectTypeUnder != kTownObject) {
            if (h->objectTypeUnder == kHeroObject && h->objectBelowSetup == c.setup) {
                h->objectTypeUnder = kTownObject;
                h->objectBelowSetup = uint32_t(index);
            }
            if (t.garrisonHero == int32_t(c.setup)) {
                c.objectType = h->objectTypeUnder;
                c.setup = h->objectBelowSetup;
            }
            if (c.objectType == kHeroObject) {
                h = HeroAt(int32_t(c.setup));
                if (!h) return false;
                if (At(*h, x, y, z)) {
                    h->objectTypeUnder = kTownObject;
                    h->objectBelowSetup = uint32_t(index);
                } else {
                    MakeTown(c, index);
                }
            }
        }
        if (int32_t(c.setup) == t.garrisonHero) {
            MakeTown(c, index);
            return false;
        }
        if (h->objectTypeUnder == kTownObject && h->objectBelowSetup != uint32_t(index)) {
            MakeTown(c, index);
            RemoveFromList(*h);
        }
        if (t.garrisonHero != h->id) AddToList(*h);
        return true;
    }

    uint8_t Team(int32_t p) const { return uint8_t(g_.map.header.U8(kTeamsAt + size_t(p))); }

    // 0x01002800: the tavern's heroes that are on the map with the player or another team are replaced.
    void Tavern(int32_t p) {
        TavernAgainst(p, p);
        for (int32_t k = 1; k < map::kPlayerCount; ++k) {
            const int32_t other = (p + k) % map::kPlayerCount;
            if (!Dead(other) && Team(other) != Team(p)) TavernAgainst(p, other);
        }
    }

    void TavernAgainst(int32_t p, int32_t other) {  // 0x010026a0
        if (Dead(p) || Dead(other)) return;
        for (int i = 0; i < kHeroSlots && !bad_; ++i) {
            const int32_t id = Player(other).heroes[size_t(i)];
            if (id == kNone) continue;
            const HeroState* h = HeroAt(id);
            if (!h || h->owner == kNone) continue;
            for (int32_t slot = 0; slot < int32_t(std::size(Player(p).tavernHeroes)); ++slot) {
                if (Player(p).tavernHeroes[size_t(slot)] != id) continue;
                Player(p).tavernHeroes[size_t(slot)] = kNone;
                if (!replaceRecruit_ || replaceRecruit_(p, slot) != 0) bad_ = true;
            }
        }
    }

    map::NewMapGame& g_;
    map::MapBody& body_;
    const int32_t current_;
    const std::function<int(int32_t, int32_t)>& replaceRecruit_;
    int32_t firstLevel_ = 1, lastLevel_ = 0;
    bool bad_ = false;
};

}  // namespace

int HdRepairMap(map::NewMapGame& g, int32_t current, const std::function<int(int32_t, int32_t)>& replaceRecruit) {
    return Repair(g, current, replaceRecruit).Run();
}

}  // namespace h3::adv
