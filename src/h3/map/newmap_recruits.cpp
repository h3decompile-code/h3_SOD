#include "h3/map/newmap_recruits.h"

#include <cmath>

#include "h3/map/h3m_objects.h"
#include "h3/map/map_ids.h"

namespace h3::map {

namespace {
// A byte of a 0x40-byte hero class record at 0x18..0x3C (secondary skill chances, then the tavern chances).
std::optional<int8_t> ClassByte(const game::HeroClassInfo& c, int32_t offset) {
    if (offset >= 0x18 && offset < 0x34) return int8_t(c.secondaryChance[offset - 0x18]);
    if (offset >= 0x34 && offset < 0x3D) return int8_t(c.tavernChance[offset - 0x34]);
    return std::nullopt;
}

bool Hirable(const ScenarioState& sc, size_t i, int32_t player) {
    if (sc.heroOwner[i] != kHeroOwnerNone) return false;
    return player == -1 || ((uint32_t(sc.heroMayBeHiredBy[i]) >> player) & 1);
}
}  // namespace

std::optional<int32_t> GetNewHeroId(int32_t player, int32_t excludeClass, bool preferNative, int32_t forcedClass,
                                    const std::vector<game::HeroState>& heroes, const ScenarioState& sc,
                                    const RecruitWorld& rw, const game::HeroTables& t, const game::HeroWorld& w,
                                    Random& rng) {
    if (player < -1 || player > game::kPlayerCount - 1) return std::nullopt;
    // RUS has no player == −1 test before the bitset access: the first free hero throws there.
    if (player == -1 && w.rus)
        for (uint8_t owner : sc.heroOwner)
            if (owner == kHeroOwnerNone) return std::nullopt;
    const int32_t town = player < 0 ? -1 : rw.townType[size_t(player)];
    if (town < -1 || town > game::kTownTypeCount - 1) return std::nullopt;
    const std::vector<game::HeroClassInfo>& classes = *t.classes;
    if (classes.size() < size_t(kHeroClassCount)) return std::nullopt;
    // counts[18] lies right before weights[0] on the stack: a draw that runs off the classes reads weights[0].
    std::array<int32_t, kHeroClassCount + 1> counts{};
    std::array<int32_t, kHeroClassCount> weights{};
    for (int c = 0; c < kHeroClassCount; ++c) weights[size_t(c)] = *ClassByte(classes[size_t(c)], 0x34 + town);
    int32_t total = 0;
    for (size_t i = 0; i < size_t(game::kHeroCount); ++i) {
        if (!Hirable(sc, i, player)) continue;
        const int32_t cls = heroes[i].heroClass;
        if (cls < 0 || cls >= kHeroClassCount) return std::nullopt;
        ++total;
        ++counts[size_t(cls)];
    }
    if (total == 0) return -1;
    for (int c = 0; c < kHeroClassCount; ++c)
        if (counts[size_t(c)] == 0) weights[size_t(c)] = 0;
    // SoD in this resource mode: the Conflux classes only for a Conflux player (or as the forced class).
    constexpr int kConflux = content::Raw(content::TownType::Conflux);
    constexpr int kPlaneswalker = content::Raw(content::HeroClass::Planeswalker);
    constexpr int kElementalist = content::Raw(content::HeroClass::Elementalist);
    if (w.mapKind >= 2 && rw.resourceMode == 2 && town != kConflux &&
        counts[kPlaneswalker] + counts[kElementalist] < total) {
        if (forcedClass != kPlaneswalker) weights[kPlaneswalker] = 0;
        if (forcedClass != kElementalist) weights[kElementalist] = 0;
    }
    if (excludeClass < kHeroClassCount) {
        if (excludeClass < 0) return std::nullopt;
        if (counts[size_t(excludeClass)] < total) weights[size_t(excludeClass)] = 0;
    }
    if (preferNative) {
        int32_t native = 0;
        for (int c = 0; c < kHeroClassCount; ++c)
            if (classes[size_t(c)].town == town) native += weights[size_t(c)];
        if (native > 0)
            for (int c = 0; c < kHeroClassCount; ++c)
                if (classes[size_t(c)].town != town) weights[size_t(c)] = 0;
    }
    if (forcedClass < 0 || forcedClass > kHeroClassCount) return std::nullopt;
    int32_t cls;
    if (forcedClass == kHeroClassCount || weights[size_t(forcedClass)] == 0) {
        int32_t sum = 0;
        for (int32_t v : weights) sum += v;
        int32_t r = rng.Range(1, sum);
        cls = 0;
        for (;;) {
            r -= weights[size_t(cls)];
            if (r <= 0) break;
            if (++cls >= kHeroClassCount) break;
        }
    } else {
        cls = forcedClass;
    }
    counts[kHeroClassCount] = weights[0];
    int32_t n = rng.Range(1, counts[size_t(cls)]);
    for (size_t i = 0; i < size_t(game::kHeroCount); ++i)
        if (Hirable(sc, i, player) && heroes[i].heroClass == cls && --n == 0) return int32_t(i);
    return -1;
}

int SetWeeklyRecruits(int32_t player, std::vector<game::HeroState>& heroes, ScenarioState& sc, RecruitWorld& rw,
                      const game::HeroTables& t, const game::HeroWorld& w, Random& rng) {
    if (player < 0 || player > game::kPlayerCount - 1) return kNotReproduced;
    std::array<int32_t, 2>& slots = rw.recruits[size_t(player)];
    for (int k = 0; k < 2; ++k) {
        if (slots[size_t(k)] >= 0) continue;
        const int32_t other = slots[size_t(1 - k)];
        int32_t otherClass = kHeroClassCount;
        if (other >= 0) {
            if (other >= game::kHeroCount) return kNotReproduced;
            otherClass = heroes[size_t(other)].heroClass;
        }
        int32_t id;
        if (rw.tutorial && rw.day <= 2) {
            const int32_t want = rw.day == 1 ? 1 : (k == 0 ? 6 : 7);
            id = 0;
            while (id < game::kHeroCount && !(heroes[size_t(id)].heroClass == want && sc.heroOwner[size_t(id)] == kHeroOwnerNone)) ++id;
            // No free hero of the class: getNewHero gives 156, and "hero 156" is the game object's fields after the
            // heroes (game+0x4df18: heroAvailability, the hero pool masks, the artifact flags, ..., the sign, mine and
            // generator vectors). Its knowledge (+0x479) is a byte of the mine vector's end pointer (game+0x4e391), a
            // heap address, and the mana it gives goes to heroAvailability[24..25]: not reproducible.
            if (id == game::kHeroCount) return kNotReproduced;
        } else {
            const std::optional<int32_t> r = GetNewHeroId(player, otherClass, k == 0, kHeroClassCount, heroes, sc, rw, t, w, rng);
            if (!r) return kNotReproduced;
            id = *r;
        }
        slots[size_t(k)] = id;
        if (id == -1) continue;
        sc.heroOwner[size_t(id)] = kHeroOwnerUnavailable;
        game::HeroState& h = heroes[size_t(id)];
        for (int b = game::kBackpackSize - 1; b >= 0; --b) {
            const game::HeroArtifact art = h.backpack[b];
            if (art.id != -1 && game::EquipArtifact(h, art, -1, t, w)) game::RemoveBackpackArtifact(h, int16_t(b));
        }
        const int8_t kn = h.primarySkill[3];
        const int32_t knowledge = kn > 99 ? 99 : (kn <= 0 ? 1 : kn);
        const std::optional<double> power = game::IntelligencePower(h, t);
        if (!power) return kNotReproduced;
        h.spellPoints = int16_t(int64_t(std::trunc(*power * double(float(knowledge * 10)))));  // _ftol, low word
        if (!game::SetRandomHeroArmies(h, id, false, t, w, rng)) return kNotReproduced;
    }
    return 0;
}

}  // namespace h3::map
