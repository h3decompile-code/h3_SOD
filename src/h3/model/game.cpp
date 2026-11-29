#include "h3/model/game.h"

#include "h3/map/newmap.h"

namespace h3::model {

namespace {
constexpr size_t kHeaderTeams = 0x0d;  // mapInfo +0x0d: the eight players' team bytes
}  // namespace

const Limits& Limits::Classic() {
    static const Limits kClassic;
    return kClassic;
}

bool Limits::FitsClassic() const {
    const Limits& c = Classic();
    return players <= c.players && heroes <= c.heroes && townsPerPlayer <= c.townsPerPlayer &&
           heroesPerPlayer <= c.heroesPerPlayer && maxMapSize <= c.maxMapSize && armySlots <= c.armySlots &&
           stacksPerSide <= c.stacksPerSide && creatureTypes <= c.creatureTypes && spells <= c.spells &&
           combatSpells <= c.combatSpells && artifacts <= c.artifacts && secondarySkills <= c.secondarySkills &&
           heroClasses <= c.heroClasses && townTypes <= c.townTypes && buildings <= c.buildings &&
           objectTypes <= c.objectTypes && resources <= c.resources && artifactSlots <= c.artifactSlots &&
           backpack <= c.backpack && keymasterColours <= c.keymasterColours;
}

ClassicStore ClassicOf(map::NewMapGame& g) {
    ClassicStore s;
    s.players = &g.players;
    s.playerTowns = &g.playerTowns;
    s.heroes = &g.heroes;
    s.towns = &g.towns;
    s.mines = &g.map.map.objects.mines;
    s.isDead = &g.isDead;
    s.handicap = &g.handicap;
    s.difficulty = &g.difficulty;
    s.dayOfWeek = &g.date.day;
    s.teams = g.map.header.raw.data() + kHeaderTeams;
    return s;
}

Game GameOf(map::NewMapGame& g) { return Game::Classic(ClassicOf(g)); }
Game GameOf(const map::NewMapGame& g) { return GameOf(const_cast<map::NewMapGame&>(g)); }

namespace ext {

Game Game::Make(const Limits& limits) {
    Game g;
    g.limits = limits;
    g.players.resize(size_t(limits.players));
    g.heroes.assign(size_t(limits.heroes), g.MakeHero());
    return g;
}

Hero Game::MakeHero() const {
    Hero h;
    h.secondary.assign(size_t(limits.secondarySkills), 0);
    h.body.assign(size_t(limits.artifactSlots), game::HeroArtifact{});
    h.armyTypes.assign(size_t(limits.armySlots), -1);
    h.armyCounts.assign(size_t(limits.armySlots), 0);
    return h;
}

Town Game::MakeTown() const {
    Town t;
    // The classic bitset<64> holds bits past the 44 buildings (hacked saves); keep room for them.
    const size_t bits = size_t(limits.buildings > 64 ? limits.buildings : 64);
    t.built.assign(bits, false);
    t.builtIncluded.assign(bits, false);
    t.garrisonTypes.assign(size_t(limits.armySlots), -1);
    t.garrisonCounts.assign(size_t(limits.armySlots), 0);
    t.recruits.assign(size_t(kDwellingGrades * limits.armySlots), 0);
    t.dwellingBonus.assign(size_t(kDwellingGrades * limits.armySlots), 0);
    return t;
}

}  // namespace ext

ext::Game ToExtended(const Game& classic) {
    ext::Game g;
    g.limits = classic.GetLimits();
    g.difficulty = classic.Difficulty();
    g.dayOfWeek = classic.DayOfWeek();
    for (const Player p : classic.Players()) {
        ext::Player e;
        e.dead = p.IsDead();
        e.human = p.IsHuman();
        e.handicap = p.Handicap();
        e.team = classic.ClassicRecords().teams ? p.Team() : 0;
        e.currentHero = p.CurrentHero();
        for (size_t k = 0; k < e.tavernHeroes.size(); ++k) e.tavernHeroes[k] = p.TavernHeroes()[k];
        // A hacked count past the classic slots (the rules refuse it there: Player::HeroAt) keeps only the slots.
        for (int32_t i = 0; i < p.HeroCount(); ++i)
            if (const std::optional<int32_t> id = p.HeroAt(i)) e.heroes.push_back(*id);
        for (int32_t i = 0; i < p.TownCount(); ++i)
            if (const std::optional<int32_t> t = p.TownAt(i)) e.towns.push_back(*t);
        for (int32_t r = 0; r < kClassicResourceCount; ++r) {
            e.resources[size_t(r)] = p.Resource(Resource(r));
            e.income[size_t(r)] = p.Income(Resource(r));
        }
        g.players.push_back(e);
    }
    for (const Hero h : classic.Heroes()) {
        ext::Hero e = g.MakeHero();
        const game::HeroState& c = *h.Classic();
        e.id = c.id;
        e.owner = c.owner;
        e.level = c.level;
        e.flags = c.flags;
        for (size_t k = 0; k < e.secondary.size(); ++k) e.secondary[k] = c.secSkill[k];
        for (size_t k = 0; k < e.body.size(); ++k) e.body[k] = c.bodyArtifacts[k];
        for (size_t k = 0; k < e.armyTypes.size(); ++k) {
            e.armyTypes[k] = c.armyTypes[k];
            e.armyCounts[k] = c.armyCounts[k];
        }
        g.heroes.push_back(e);
    }
    for (const Town t : classic.Towns()) {
        ext::Town e = g.MakeTown();
        const game::TownState& c = *t.Classic();
        e.owner = c.owner;
        e.type = c.type;
        for (size_t b = 0; b < 64; ++b) {
            e.built[b] = ((c.built >> b) & 1) != 0;
            e.builtIncluded[b] = ((c.builtIncluded >> b) & 1) != 0;
        }
        e.garrisonHero = c.garrisonHero;
        for (size_t k = 0; k < e.garrisonTypes.size(); ++k) {
            e.garrisonTypes[k] = c.garrisonTypes[k];
            e.garrisonCounts[k] = c.garrisonCounts[k];
        }
        e.mysticPondType = c.mysticPondType;
        e.mysticPondCount = uint8_t(c.mysticPondCount);
        e.visitingHero = c.visitingHero;
        for (size_t k = 0; k < e.recruits.size(); ++k) {
            e.recruits[k] = c.recruits[k];
            e.dwellingBonus[k] = c.dwellingBonus[k];
        }
        g.towns.push_back(e);
    }
    for (const Mine m : classic.Mines()) g.mines.push_back({m.Owner(), m.Type()});
    return g;
}

}  // namespace h3::model
