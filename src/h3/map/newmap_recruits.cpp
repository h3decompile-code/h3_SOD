#include "h3/map/newmap_recruits.h"

#include <array>
#include <cmath>

#include "h3/game/heroes.h"
#include "h3/map/h3m_objects.h"
#include "h3/map/map_ids.h"
#include "h3/mod/sodsp_map.h"

namespace h3::map {

namespace {
bool Hirable(const ScenarioState& sc, size_t i, int32_t player) {
    if (sc.heroOwner[i] != kHeroOwnerNone) return false;
    return player < 0 || ((uint32_t(sc.heroMayBeHiredBy[i]) >> player) & 1);  // (below -1: no free hero, see below)
}
std::optional<int32_t> NewHeroIdOf(int32_t player, int32_t excludeClass, bool preferNative, int32_t forcedClass,
                                    const std::vector<game::HeroState>& heroes, const ScenarioState& sc,
                                    const RecruitWorld& rw, const game::HeroTables& t, const game::HeroWorld& w,
                                    Random& rng) {
    bool anyFree = false;
    for (uint8_t owner : sc.heroOwner) anyFree = anyFree || owner == kHeroOwnerNone;
    // bitset<8>::test (GOG 0x4bb668) runs only for a free hero: a player outside -1..7 throws std::out_of_range there,
    // and with no free hero the function returns -1 without reaching it (the town type read before is a plain read).
    if (player < -1 || player > game::kPlayerCount - 1) {
        if (anyFree) return std::nullopt;
        return -1;
    }
    // RUS has no player == −1 test before the bitset access: the first free hero throws there.
    if (player == -1 && w.rus && anyFree) return std::nullopt;
    const int32_t town = player < 0 ? -1 : rw.townType[size_t(player)];
    const std::vector<game::HeroClassInfo>& classes = *t.classes;
    if (classes.size() < size_t(kHeroClassCount)) return std::nullopt;
    // The frame (asm 0x4bb5e0): counts[18] at EBP-0x9c, then weights[18] at EBP-0x54, the hero total at EBP-0xc, the
    // game pointer at -8 and the town type at -4; the saved EBX / ESI / EDI right below counts. Indices into counts
    // are not checked: slot k of `frame` is counts[k] for k < 18, weights[k - 18] for k < 36 and the total at 36.
    constexpr int kWeights = kHeroClassCount, kTotal = 2 * kHeroClassCount, kFrame = kTotal + 1;
    std::array<int32_t, kFrame> frame{};
    int32_t* const counts = frame.data();
    int32_t* const weights = frame.data() + kWeights;
    // The tavern chances: g_heroClassTraits[c].m_foundInTownType[town], read as a signed byte at any town type.
    for (int c = 0; c < kHeroClassCount; ++c) {
        const std::optional<uint8_t> b = game::HeroClassTableByte(classes, int64_t(c) * 0x40 + 0x34 + town);
        if (!b) return std::nullopt;
        weights[c] = int8_t(*b);
    }
    for (size_t i = 0; i < size_t(game::kHeroCount); ++i) {
        if (!Hirable(sc, i, player)) continue;
        const int32_t cls = heroes[i].heroClass;
        // A hacked class: 18..35 count into the weights, 36 into the total (one increment either way); below 0 the
        // caller's saved registers, past 36 the game pointer, the town type and the caller's frame.
        if (cls < 0 || cls > kTotal) return std::nullopt;
        const int32_t total = frame[kTotal] + 1;
        const int32_t count = frame[size_t(cls)] + 1;
        frame[kTotal] = total;
        frame[size_t(cls)] = count;
    }
    const int32_t total = frame[kTotal];
    if (total == 0) return -1;
    for (int c = 0; c < kHeroClassCount; ++c)
        if (counts[c] == 0) weights[c] = 0;
    // SoD in this resource mode: the Conflux classes only for a Conflux player (or as the forced class).
    constexpr int kConflux = content::Raw(content::TownType::Conflux);
    constexpr int kPlaneswalker = content::Raw(content::HeroClass::Planeswalker);
    constexpr int kElementalist = content::Raw(content::HeroClass::Elementalist);
    if (w.mapKind >= 2 && rw.resourceMode == 2 && town != kConflux &&
        counts[kPlaneswalker] + counts[kElementalist] < total) {
        if (forcedClass != kPlaneswalker) weights[kPlaneswalker] = 0;
        if (forcedClass != kElementalist) weights[kElementalist] = 0;
    }
    // A signed test: a negative excluded class reads the caller's saved registers (counts[-1..-3]).
    if (excludeClass < kHeroClassCount) {
        if (excludeClass < 0) return std::nullopt;
        if (counts[excludeClass] < total) weights[excludeClass] = 0;
    }
    if (preferNative) {
        int32_t native = 0;
        for (int c = 0; c < kHeroClassCount; ++c)
            if (classes[size_t(c)].town == town) native += weights[c];
        if (native > 0)
            for (int c = 0; c < kHeroClassCount; ++c)
                if (classes[size_t(c)].town != town) weights[c] = 0;
    }
    // weights[forced] unchecked: forced -1 reads counts[17]; 18 is "none"; 19 reads the game pointer (never 0); past
    // it the town type and the caller's frame. counts[forced] then: counts[-1] is the caller's saved EBX (refused),
    // counts[19] is weights[1].
    int32_t cls;
    bool forced = false;
    if (forcedClass != kHeroClassCount) {
        if (forcedClass < -1 || forcedClass > kHeroClassCount + 1) return std::nullopt;
        forced = forcedClass == kHeroClassCount + 1 || frame[size_t(kWeights + forcedClass)] != 0;
        if (forced && forcedClass < 0) return std::nullopt;
    }
    if (forced) {
        cls = forcedClass;
    } else {
        int32_t sum = 0;
        for (int c = 0; c < kHeroClassCount; ++c) sum += weights[c];
        int32_t r = rng.Range(1, sum);
        cls = 0;
        for (;;) {
            r -= weights[cls];
            if (r <= 0) break;
            if (++cls >= kHeroClassCount) break;
        }
    }
    int32_t n = rng.Range(1, frame[size_t(cls)]);  // counts[18] is weights[0], counts[19] weights[1]
    for (size_t i = 0; i < size_t(game::kHeroCount); ++i)
        if (Hirable(sc, i, player) && heroes[i].heroClass == cls && --n == 0) return int32_t(i);
    return -1;
}
}  // namespace

// SoD_SP.Development's HiHook on getNewHeroId (handler 0x10010430): with the pack's Development on, rand() once (twice
// when forcedClass is 18), then the original on srand(GetTickCount()) with the CRT state put back after it, so the
// game's stream advances by those one or two draws only.
std::optional<int32_t> GetNewHeroId(int32_t player, int32_t excludeClass, bool preferNative, int32_t forcedClass,
                                    const std::vector<game::HeroState>& heroes, const ScenarioState& sc,
                                    const RecruitWorld& rw, const game::HeroTables& t, const game::HeroWorld& w,
                                    Random& rng) {
    if (!mod::SodSpLoaded() || !mod::Current().sodsp.development)
        return NewHeroIdOf(player, excludeClass, preferNative, forcedClass, heroes, sc, rw, t, w, rng);
    rng.Next();
    if (forcedClass == 0x12) rng.Next();
    const uint32_t kept = rng.State();
    rng.Seed(mod::SodSpDevelopmentHeroSeed());
    const std::optional<int32_t> r =
        NewHeroIdOf(player, excludeClass, preferNative, forcedClass, heroes, sc, rw, t, w, rng);
    rng.Seed(kept);
    return r;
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
