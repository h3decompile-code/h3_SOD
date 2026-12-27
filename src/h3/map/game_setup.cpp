#include "h3/map/game_setup.h"

#include <cstring>

#include "h3/map/map_ids.h"
#include "h3/mod/sodsp_map.h"

namespace h3::map {

namespace {
void Put32(uint8_t* p, uint32_t v) { std::memcpy(p, &v, 4); }
}  // namespace

void ResetHeroSetup(ScenarioState& s, int hero) {
    uint8_t* e = s.Setup(hero);
    // SoD_SP's HiHook 0x4b8150: the previous game's artifacts, backpack count, custom skills and spells cleared first.
    if (mod::SodSpLoaded()) mod::SodSpClearHeroSetup(e);
    // The argument slot itself: its low word |= 0x3ff, its high word |= 0x3fff — the position words x and y.
    const uint32_t arg = uint32_t(hero);
    e[0x00] = 0xff;
    Put32(e + 0x04, arg);
    Put32(e + 0x08, 0);
    Put32(e + 0x301, arg | kPointAllBits);
    e[0x305] = 0xff;
    for (const uint32_t off : {0x0cu, 0x1au, 0x20u, 0x22u, 0x38u, 0x66u, 0x67u, 0x306u}) e[off] = 0;
    // biography = std::string() (operator= with an empty temporary: _Grow(0, true)).
    s.biographies[size_t(hero)].clear();
    Put32(e + 0x318, 0xffffffffu);
    e[0x31c] = 0;
    e[0x32c] = 0;
}

void SetupOrigData(ScenarioState& s, std::vector<game::HeroState>& heroes, OrigData& d, const std::string& genrltxtLine12,
                   const game::HeroTables& t, Random& rng) {
    d.gameWon = 0;
    d.grailFinder = -1;
    d.unk1f454 = 1;
    d.monthType = 0;
    d.monthCreature = 0;
    d.weekType = 0;
    d.weekCreature = 0;
    d.isCheater = 0;
    // strncpy(name, line, 0x15f), then the last byte 0.
    const size_t len = strnlen(genrltxtLine12.c_str(), sizeof d.name1f4d5);
    for (size_t k = 0; k < sizeof d.name1f4d5; ++k) d.name1f4d5[k] = k < len ? genrltxtLine12[k] : '\0';
    d.name1f4d5[sizeof d.name1f4d5 - 1] = '\0';
    std::memset(d.isDead, 0, sizeof d.isDead);
    d.lobbyHeroes.fill(-1);
    d.day = d.week = d.month = 1;
    d.grailX = 0xffff;
    d.grailY = 0xffff;
    d.grailZ = 0xff;
    d.grail1f695 = 0x7f;
    d.grailPresent = 0;
    std::memset(d.unk1f644, 0, sizeof d.unk1f644);
    d.obeliskCount = 0;
    d.advManager20c = 0;
    s.heroOwner.fill(kHeroOwnerNone);
    s.heroMayBeHiredBy.fill(0xff);
    for (int i = 0; i < game::kHeroCount; ++i) {
        ResetHeroSetup(s, i);
        game::InitializeHero(heroes[size_t(i)], int16_t(i), t, rng);
    }
    std::memset(d.obeliskVisited, 0, sizeof d.obeliskVisited);
    s.disabledShrines.fill(0);
    s.disabledSpells.fill(0);
    std::memset(d.visitedCartographers, 0, sizeof d.visitedCartographers);
}

bool NewMapHeroes(std::vector<game::HeroState>& heroes, const game::HeroTables& t, const game::HeroWorld& w, Random& rng) {
    for (int i = 0; i < game::kHeroCount; ++i) {
        game::HeroState& h = heroes[size_t(i)];
        h.experience = rng.Range(0, 50) + 40;
        if (!game::SetRandomHeroArmies(h, i, false, t, w, rng)) return false;
        const std::optional<int32_t> points = game::CalcMaxMovement(h, t, w);
        if (!points) return false;
        h.movement = *points;
        h.maxMovement = *points;
        h.levelSeed = uint8_t(rng.Range(1, 255));
        h.unk90 = 0;
        h.unk3f = 0;
    }
    return true;
}

}  // namespace h3::map
