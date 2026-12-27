// Diff tests of the adventure AI's artifact values (h3/adv/ai_artifact) on the shared combat stand (combat_stand.h):
// the effect table against the one the image builds, then aiGetValueOfArtifact (both forms), aiGetEquipValue and
// aiGetSpellValue on random players, heroes, towns and a small map.
#include "difftest/ai_artifact_stand.h"
#include "difftest/hd_army_bias.h"
#include "difftest/combat_stand.h"
#include "difftest/h3m_objects_stand.h"
#include "difftest/ui_stand.h"
#include "h3/mod/hdplus.h"
#include "h3/adv/ai_artifact.h"
#include "h3/adv/hero_magic.h"
#include "h3/game/artifacts.h"

using namespace combat_stand;
using h3::adv::AiArtifactWorld;
using h3::adv::ArtifactEffect;
using h3::adv::ArtifactEffects;

namespace {

constexpr ref::Addr kInitEffects = {0x434100, 0x433fd0};     // initializeArtifactEffects()
constexpr ref::Addr kEffectsTable = {0x692e68, 0x691e88};    // vector<type_artifact_effect*>[144], 16 bytes each
constexpr ref::Addr kValueForPlayer = {0x433aa0, 0x433970};  // fastcall (const type_artifact&, long player) -> long
constexpr ref::Addr kValueOf = {0x4336c0, 0x433590};         // fastcall (hero*, u8 equipped, artifact, extra, u8 exact)
constexpr ref::Addr kEquipValue = {0x4339e0, 0x4338b0};      // fastcall (hero*, u8 exact, artifact, extra)
constexpr ref::Addr kSpellValue = {0x527b20, 0x527970};      // fastcall (hero*, spell) -> long
constexpr ref::Addr kAiPlayers = {0x692a00, 0x691a20};       // g_aiPlayers: 0x98 each, the resource values first
constexpr ref::Addr kAdvManager = {0x6992b8, 0x6982e0};
constexpr uint32_t kHeroes = 0x21620, kVictory = 0x1f89c, kTownSize = 0x168;
constexpr int kMapSize = 4, kTownCount = 6, kUsedHeroes = 12;

// The getValue (vtable slot 1) of each effect kind (GOG addresses).
constexpr uistand::GogAddr kGetValue[h3::adv::kEffectKindCount] = {
    0x4325a0, 0x4325e0, 0x432610, 0x432780, 0x4327f0, 0x432510, 0x432640, 0x432560, 0x4326e0, 0x432720, 0x432860,
    0x432890, 0x432c20, 0x432a50, 0x432b20, 0x432ba0, 0x432d20, 0x432d70, 0x432f90, 0x4330b0, 0x433130, 0x4333a0,
    0x433520, 0x433580};
// The kinds whose object has data at +4 / +8.
bool HasA(int32_t kind) {
    using namespace h3::adv;
    return kind != kEffectAntimorale && kind != kEffectAntiluck && kind != kEffectElixirOfLife &&
           kind != kEffectStatueOfLegion;
}
bool HasB(int32_t kind) {
    using namespace h3::adv;
    return kind == kEffectSchool || kind == kEffectTome || kind == kEffectIncome || kind == kEffectCreatureGrowth;
}

constexpr int32_t kGrounds[] = {0x15, 0x2e, 0xe2, 0xe4, 0xe5, 0xe7, 0x10};
constexpr size_t kGroundCount = sizeof kGrounds / sizeof kGrounds[0];

// Artifacts worth picking: the special cases, the effect-bearing ones, combinations.
constexpr int32_t kPicks[] = {-1, 0, 1, 1, 1, 2, 3, 4, 4, 5, 5, 6, 6, 7, 13, 19, 25, 31, 37, 45, 46, 54, 55, 56, 57,
                              63, 69, 70, 74, 75, 78, 81, 83, 86, 87, 88, 89, 90, 91, 92, 93, 94, 95, 97, 98, 99, 100,
                              101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 118, 119, 120, 123, 124, 126, 127, 128,
                              129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140, 141};
constexpr size_t kPickCount = sizeof kPicks / sizeof kPicks[0];

h3::game::HeroArtifact PickArtifact(std::mt19937& r) {
    h3::game::HeroArtifact a;
    a.id = r() % 3 ? kPicks[r() % kPickCount] : int32_t(r() % h3::game::kArtifactCount);
    a.extra = a.id == 1 ? int32_t(r() % 70) : -1;
    return a;
}

// A hero of a player: an army, artifacts (scrolls with spells), spells, the AI's values of power, knowledge and
// duration, a position off the map or on it.
HeroState MakeHero(std::mt19937& r, int32_t id, int8_t owner) {
    HeroState h = RandomHero(r);
    h.id = id;
    h.owner = owner;
    h.x = h.y = h.z = -1;
    for (int i = 0; i < 7; ++i) {
        const bool empty = r() % 3 == 0;
        h.armyTypes[i] = empty ? -1 : int32_t(r() % 145);
        h.armyCounts[i] = empty ? 0 : int32_t(r() % 5 ? 1 + r() % 80 : 1 + r() % 3000);
    }
    hdbias::BiasArmy(h.armyTypes, h.armyCounts, 7, r, true);  // the HD stand's H3_HD_ARMY_BIAS (QCoverflow)
    for (h3::game::HeroArtifact& a : h.bodyArtifacts) {
        if (a.id == 1) a.extra = int32_t(r() % 70);
        if (a.id >= 0 && r() % 5 == 0) a = PickArtifact(r);
    }
    if (r() % 3) h.bodyArtifacts[17] = {0, -1};
    for (int sp = 0; sp < 70; ++sp) {
        h.learnedSpells[sp] = uint8_t(r() % 4 == 0);
        h.availableSpells[sp] = uint8_t(h.learnedSpells[sp] || r() % 5 == 0);
    }
    h.aiSpellPowerEffectiveness = r() % 4 == 0 ? 0 : r() % 2000;
    h.aiKnowledgeEffectiveness = r() % 2000;
    h.aiSpellLengthEffectiveness = r() % 2000;
    h.maxMovement = int32_t(r() % 3000);
    h.spellPoints = int16_t(r() % 200);
    if (r() % 3 == 0) h.secSkill[12] = int8_t(r() % 4);  // Necromancy
    if (r() % 3 == 0) h.secSkill[7] = int8_t(r() % 4);   // Wisdom
    if (r() % 4 == 0) {
        h.x = int16_t(r() % kMapSize);
        h.y = int16_t(r() % kMapSize);
        h.z = 0;
    }
    return h;
}

struct Town {
    h3::combat::TownBuildings b;
    h3::adv::AiTownPlace place;
};

void PutTown(uint8_t* e, const Town& t) {
    std::memset(e, 0, kTownSize);
    e[4] = t.b.type;
    e[5] = t.place.x;
    e[6] = t.place.y;
    e[7] = t.place.z;
    Put32(e + 0xc, uint32_t(t.place.garrisonHero));
    for (int i = 0; i < 7; ++i) {
        Put32(e + 0xe0 + 4 * i, uint32_t(t.place.types[size_t(i)]));
        Put32(e + 0xfc + 4 * i, uint32_t(t.place.counts[size_t(i)]));
    }
    std::memcpy(e + 0x150, t.b.built, 8);
    std::memcpy(e + 0x158, t.b.built2, 8);
}

std::string HeroDiff(const HeroState& ours, const uint8_t* image) {
    std::vector<uint8_t> buf(h3::game::kHeroStateSize, 0);
    PutHero(buf.data(), ours);
    for (size_t k = 0; k < buf.size(); ++k) {
        if (buf[k] == image[k]) continue;
        char t[48];
        std::snprintf(t, sizeof t, "hero %d +0x%x", int(ours.id), unsigned(k));
        return t;
    }
    return {};
}

}  // namespace

// initializeArtifactEffects: the effects we build from the exe's definition stream against the objects the image's own
// function creates (each vector's kinds by their vtable's getValue and the words at +4 / +8).
TEST(Diff_AiArtifactEffects) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    if (ref::CurrentBuild() == ref::Build::Rus) SKIP("GOG and ENG only");
    ArtifactEffects ours;
    CHECK(h3::adv::LoadArtifactEffects(s.exe, uint32_t(ref::Addr{h3::adv::kArtifactEffectDefinitionsEng,
                                                                  h3::adv::kArtifactEffectDefinitionsRus}),
                                       ours));
    ref::CallCdecl<void>(kInitEffects);
    const uint8_t* table = At<uint8_t>(kEffectsTable);
    int effects = 0, bad = 0, withEffects = 0;
    std::set<int32_t> kinds;
    for (int a = 0; a < h3::game::kArtifactCount; ++a) {
        const uint8_t* v = table + 16 * a;
        const uint32_t first = U32At(v + 4), last = U32At(v + 8);
        const size_t n = first ? (last - first) / 4 : 0;
        const std::vector<ArtifactEffect>& mine = ours[size_t(a)];
        withEffects += n > 0;
        if (n != mine.size()) {
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, "artifact " + Str(a) + ": " + Str(int64_t(n)) + " effects");
            continue;
        }
        for (size_t k = 0; k < n; ++k) {
            const uint8_t* obj = Ptr(reinterpret_cast<const uint8_t*>(uintptr_t(first)) + 4 * k);
            const uint32_t fn = U32At(Ptr(obj) + 4);
            const ArtifactEffect& e = mine[k];
            ++effects;
            kinds.insert(e.kind);
            bool same = fn == uint32_t(kGetValue[e.kind]);
            if (HasA(e.kind)) same = same && int32_t(U32At(obj + 4)) == e.a;
            if (HasB(e.kind)) same = same && int32_t(U32At(obj + 8)) == e.b;
            if (!same && bad++ < 8)
                test::Fail(__FILE__, __LINE__, "artifact " + Str(a) + " effect " + Str(int64_t(k)) + " kind " + Str(e.kind));
        }
    }
    std::printf("  %d artifacts with %d effects of %d kinds\n", withEffects, effects, int(kinds.size()));
    CHECK_EQ(bad, 0);
    CHECK(effects > 100 && int(kinds.size()) == h3::adv::kEffectKindCount);
}

// aiGetValueOfArtifact(artifact, player), aiGetValueOfArtifact(artifact, hero, equipped, exact), aiGetEquipValue and
// aiGetSpellValue, ours against the image's: random players with heroes (armies, artifacts, spells, skills) and towns
// (dwellings, garrisons, armies), the AI's resource values, the victory condition, heroes on a small map with special
// grounds. The values and every hero record (canReplaceArtifactInSlot takes artifacts off and puts them back) match.
TEST(Diff_AiArtifactValue) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    ArtifactEffects effects;
    if (!h3::adv::LoadArtifactEffects(s.exe, uint32_t(ref::Addr{h3::adv::kArtifactEffectDefinitionsEng,
                                                                h3::adv::kArtifactEffectDefinitionsRus}),
                                      effects)) {
        test::Fail(__FILE__, __LINE__, "effects");
        return;
    }
    ref::CallCdecl<void>(kInitEffects);
#ifdef H3_HD_STAND
    // wzx_HW's HiHook 0x4e2c70 (HD+.MapRules) shows the map around a hero that puts on the Speculum or the Spyglass: this
    // test's map is a few cells of its own without visibility, so the image runs the original entry (push ebp; mov
    // ebp, esp; sub esp, 14h). The look itself: Diff_AiEquipArtifacts, HdMapRules_*.
    std::unique_ptr<uistand::BytePatch> noLook;
    if (h3::mod::HdMapRules())
        noLook = std::make_unique<uistand::BytePatch>(0x4e2c70, std::vector<uint8_t>{0x55, 0x8b, 0xec, 0x83, 0xec, 0x14});
#endif
    uint8_t* g = s.Game();
    uint8_t* fm = g + h3mtest::o::kFullMap;
    // Saved and restored: the heroes, players, towns, victory, map kind, full map, the AI players, the map size.
    const std::vector<uint8_t> savedHeroes(g + kHeroes, g + kHeroes + 156 * h3::game::kHeroStateSize);
    const std::vector<uint8_t> savedPlayers(g + ca::kPlayers, g + ca::kPlayers + 8 * ca::kPlayerSize);
    const std::vector<uint8_t> savedVictory(g + kVictory, g + kVictory + 0x10);
    const std::vector<uint8_t> savedTowns(g + ca::kTowns, g + ca::kTowns + 12);
    const std::vector<uint8_t> savedFm(fm, fm + 0x100);
    const uint32_t savedKind = U32At(g + ca::kMapKind);
    uint8_t* ai = At<uint8_t>(kAiPlayers);
    const std::vector<uint8_t> savedAi(ai, ai + 8 * 0x98);
    int32_t* mapSize = At<int32_t>(h3mtest::a::kMapSize);
    const int32_t savedSize[2] = {mapSize[0], mapSize[1]};
    uint32_t* advSlot = At<uint32_t>(kAdvManager);
    const uint32_t savedAdv = *advSlot;
    uint8_t* adv = ImageNew(0x400);
    Put32(adv + 0x5c, uint32_t(uintptr_t(fm)));
    *advSlot = uint32_t(uintptr_t(adv));
    // The templates and objects the map's cells draw.
    h3::map::MapObjects objects;
    for (size_t q = 0; q < kGroundCount; ++q) {
        h3::map::ObjectTemplate t;
        t.type = kGrounds[q];
        objects.templates.push_back(t);
        h3::map::MapObject o;
        o.templateIndex = uint16_t(q);
        objects.objects.push_back(o);
    }
    h3mtest::SetTemplates(fm, objects.templates);
    uint8_t* objs = ImageNew(12 * kGroundCount + 4);
    for (size_t q = 0; q < kGroundCount; ++q) Put16(objs + 12 * q + 8, uint16_t(q));
    Put32(fm + 0x14, uint32_t(uintptr_t(objs)));
    Put32(fm + 0x18, uint32_t(uintptr_t(objs + 12 * kGroundCount)));
    Put32(fm + 0x1c, uint32_t(uintptr_t(objs + 12 * kGroundCount)));
    uint8_t* imageTowns = ImageNew(kTownCount * kTownSize);
    std::vector<int32_t> growing;  // the artifacts with a creature-growth effect
    for (int a = 0; a < h3::game::kArtifactCount; ++a)
        for (const ArtifactEffect& e : effects[size_t(a)])
            if (e.kind == h3::adv::kEffectCreatureGrowth && (growing.empty() || growing.back() != a)) growing.push_back(a);

    std::mt19937 r(5150);
    Counter player, single, equip, spell, heroes;
    int refused = 0, aboveFloor = 0, exactGrowth = 0, victory = 0, scrolls = 0, machines = 0, replaced = 0;
    int negative = 0, onMap = 0, oddTypes = 0, oddRefused = 0, cloakCases = 0, cloakRefused = 0;
    for (int it = 0; it < test::Cases(12000); ++it) {
        const int32_t mapKind = int32_t(r() % 3);
        Put32(g + ca::kMapKind, uint32_t(mapKind));
        // The map.
        h3::map::MapBody m;
        m.size = kMapSize;
        m.cells.resize(size_t(kMapSize * kMapSize));
        for (h3::map::MapCell& c : m.cells)
            if (r() % 2) c.draws.push_back({uint16_t(r() % kGroundCount), 0, 0});
        std::vector<uint8_t> imageCells(m.cells.size() * 0x26 + 4, 0);
        std::vector<std::vector<uint8_t>> draws(m.cells.size());
        for (size_t q = 0; q < m.cells.size(); ++q) {
            const h3::map::MapCell& c = m.cells[q];
            uint8_t* e = imageCells.data() + q * 0x26;
            draws[q].assign(4 * c.draws.size() + 4, 0);
            for (size_t k = 0; k < c.draws.size(); ++k) std::memcpy(draws[q].data() + 4 * k, &c.draws[k].object, 2);
            const uint32_t b = c.draws.empty() ? 0 : uint32_t(uintptr_t(draws[q].data()));
            const uint32_t en = c.draws.empty() ? 0 : uint32_t(uintptr_t(draws[q].data() + 4 * c.draws.size()));
            Put32(e + 0x12, b);
            Put32(e + 0x16, en);
            Put32(e + 0x1a, en);
        }
        Put32(fm + 0xd0, uint32_t(uintptr_t(imageCells.data())));
        Put32(fm + 0xd4, kMapSize);
        mapSize[0] = mapSize[1] = kMapSize;
        // The heroes and players.
        std::vector<HeroState> all(156);
        std::vector<int32_t> used;
        while (used.size() < size_t(kUsedHeroes)) {
            const int32_t id = int32_t(r() % 156);
            if (std::find(used.begin(), used.end(), id) == used.end()) used.push_back(id);
        }
        AiArtifactWorld w;
        h3::combat::LuckMoraleWorld towns;
        towns.masks = &s.masks;
        towns.mapKind = mapKind;
        size_t next = 0;
        for (int p = 0; p < 8; ++p) {
            AiArtifactWorld::Player& wp = w.players[size_t(p)];
            wp.heroCount = int8_t(r() % 4);
            for (int k = 0; k < wp.heroCount; ++k) {
                if (next >= used.size()) {
                    wp.heroCount = int8_t(k);
                    break;
                }
                const int32_t id = used[next++];
                wp.heroes[size_t(k)] = id;
                all[size_t(id)] = MakeHero(r, id, int8_t(p));
            }
            h3::combat::LuckMoraleWorld::Player& tp = towns.players[size_t(p)];
            tp.townsCount = int8_t(r() % 4);
            for (int k = 0; k < tp.townsCount; ++k) tp.towns[k] = int8_t(r() % 60 == 0 ? -1 : r() % kTownCount);
        }
        for (; next < used.size(); ++next) all[size_t(used[next])] = MakeHero(r, used[next], int8_t(r() % 8));
        std::vector<Town> ts(kTownCount);
        for (Town& t : ts) {
            t.b.type = uint8_t(r() % 9);
            for (uint32_t* m2 : {t.b.built, t.b.built2}) {
                m2[0] = r() & r();
                m2[1] = r() & r() & 0xfffu;
            }
            t.place.x = uint8_t(r() % kMapSize);
            t.place.y = uint8_t(r() % kMapSize);
            t.place.z = 0;
            t.place.garrisonHero = r() % 3 ? -1 : used[r() % used.size()];
            for (int i = 0; i < 7; ++i) {
                const bool empty = r() % 3 == 0;
                t.place.types[size_t(i)] = empty ? -1 : int32_t(r() % 145);
                t.place.counts[size_t(i)] = empty ? 0 : int32_t(1 + r() % 100);
            }
            towns.towns.push_back(t.b);
            w.places.push_back(t.place);
        }
        // Some heroes stand in their towns.
        for (int32_t id : used) {
            HeroState& h = all[size_t(id)];
            if (r() % 4) continue;
            const Town& t = ts[r() % ts.size()];
            h.x = t.place.x;
            h.y = t.place.y;
            h.z = t.place.z;
            if (r() % 2) ts[size_t(&t - ts.data())].place.garrisonHero = id;
        }
        for (size_t k = 0; k < ts.size(); ++k) w.places[k] = ts[k].place;
        for (int p = 0; p < 8; ++p)
            for (int k = 0; k < 7; ++k) {
                double v = double(r() % 4000) / double(1 + r() % 7);
                w.resourceValue[size_t(p)][size_t(k)] = v;
                std::memcpy(ai + 0x98 * p + 8 * k, &v, 8);
            }
        static const int8_t kVictories[] = {-1, -1, 0, 10, 5, 3};
        w.victoryType = kVictories[r() % 6];
        w.victoryArtifact = int32_t(r() % 3 ? kPicks[r() % kPickCount] : r() % 144);
        // The image's state.
        for (int32_t id : used) PutHero(g + kHeroes + size_t(id) * h3::game::kHeroStateSize, all[size_t(id)]);
        for (int p = 0; p < 8; ++p) {
            uint8_t* e = g + ca::kPlayers + size_t(p) * ca::kPlayerSize;
            e[1] = uint8_t(w.players[size_t(p)].heroCount);
            for (int k = 0; k < 8; ++k) Put32(e + 8 + 4 * k, uint32_t(w.players[size_t(p)].heroes[size_t(k)]));
            e[0x3e] = uint8_t(towns.players[size_t(p)].townsCount);
            std::memcpy(e + 0x40, towns.players[size_t(p)].towns, 48);
        }
        for (size_t k = 0; k < ts.size(); ++k) PutTown(imageTowns + k * kTownSize, ts[k]);
        Put32(g + ca::kTowns, uint32_t(uintptr_t(imageTowns)));
        Put32(g + ca::kTowns + 4, uint32_t(uintptr_t(imageTowns + kTownCount * kTownSize)));
        Put32(g + ca::kTowns + 8, uint32_t(uintptr_t(imageTowns + kTownCount * kTownSize)));
        g[kVictory] = uint8_t(w.victoryType);
        Put32(g + kVictory + 4, uint32_t(w.victoryArtifact));
        // Our world.
        static const BattleField noField;
        w.c = s.Context(noField, mapKind);
        w.towns = &towns;
        h3::game::HeroWorld hw;
        hw.mapKind = mapKind;
        w.heroWorld = &hw;
        w.heroes = &all;
        w.effects = &effects;
        w.magicTerrain = [&](const HeroState& h) {
            return h3::adv::SpecialSpellTerrain(h, m, objects, std::vector<h3::adv::HeroUnder>{});
        };
        for (int32_t id : used) onMap += all[size_t(id)].z == 0;
        auto compareHeroes = [&](const std::string& where) {
            std::string d;
            for (int32_t id : used) {
                d = HeroDiff(all[size_t(id)], g + kHeroes + size_t(id) * h3::game::kHeroStateSize);
                if (!d.empty()) break;
            }
            heroes.Check(d.empty(), where + ": " + d);
        };
        const std::string where = "it " + Str(it);
        const int op = int(r() % 4);
        h3::game::HeroArtifact art = PickArtifact(r);
        if (r() % 4 == 0) {  // the artifact the map's victory needs
            w.victoryArtifact = art.id;
            Put32(g + kVictory + 4, uint32_t(w.victoryArtifact));
        }
        machines += art.id >= 3 && art.id <= 6;
        scrolls += art.id == 1;
        if (op == 0) {
            const int32_t p = int32_t(r() % 8);
            const std::optional<int32_t> ours = h3::adv::AiValueOfArtifactForPlayer(art, p, w);
            if (!ours) {
                ++refused;
                continue;
            }
            int32_t raw[2] = {art.id, art.extra};
            const int32_t theirs = ref::CallFast<int32_t>(kValueForPlayer, static_cast<void*>(raw), p);
            aboveFloor += *ours > 10;
            player.Check(*ours == theirs, where + " player: " + Str(*ours) + " vs " + Str(theirs));
            compareHeroes(where + " player");
            continue;
        }
        const int32_t id = used[r() % used.size()];
        HeroState& h = all[size_t(id)];
        uint8_t* image = g + kHeroes + size_t(id) * h3::game::kHeroStateSize;
        const bool equipped = r() % 2, exact = r() % 3 == 0;
        if (op == 1 && exact && r() % 2) {  // a growth artifact for a hero garrisoned in a town
            art = {growing[r() % growing.size()], -1};
            const size_t k = r() % ts.size();
            ts[k].place.garrisonHero = id;
            w.places[k] = ts[k].place;
            PutTown(imageTowns + k * kTownSize, ts[k]);
            h.x = ts[k].place.x;
            h.y = ts[k].place.y;
            h.z = ts[k].place.z;
            PutHero(image, h);
        }
        // BT-Q8-7: one army slot of a type past the creature table (the shooter bonus, Angelic Alliance and Elixir of
        // Life read its row unchecked: town, flags, AI_value); ours reads the exe's rows or refuses unknown memory.
        bool odd = false;
        if (op == 1 && r() % 6 == 0) {
            static const int32_t kOddTypes[] = {150, 151, 160, 181, 200, -2, -8, -50, 555, 600};
            static const int kOddKinds[] = {h3::adv::kEffectShooterBonus, h3::adv::kEffectAngelicAlliance,
                                            h3::adv::kEffectElixirOfLife};
            const int kind = kOddKinds[r() % 3];
            for (int a = 0; a < h3::game::kArtifactCount && !odd; ++a)
                for (const ArtifactEffect& e : effects[size_t(a)])
                    if (e.kind == kind) {
                        art = {a, -1};
                        odd = true;
                        break;
                    }
            h.armyTypes[r() % 7] = kOddTypes[r() % (sizeof kOddTypes / sizeof kOddTypes[0])];
            PutHero(image, h);
        }
        if (op == 1) {
            const std::optional<int32_t> ours = h3::adv::AiValueOfArtifact(art, h, equipped, exact, w);
            if (!ours) {
                ++refused;
                oddRefused += odd;
                continue;
            }
            oddTypes += odd;
            const int32_t theirs = ref::CallFast<int32_t>(kValueOf, static_cast<void*>(image), uint32_t(equipped),
                                                          art.id, art.extra, uint32_t(exact));
            negative += *ours < 0;
            victory += art.id > 6 && (w.victoryType == 0 || w.victoryType == 10) && art.id == w.victoryArtifact;
            if (exact && *ours > 1)
                for (const ArtifactEffect& e : effects[size_t(std::max(art.id, 0))])
                    exactGrowth += e.kind == h3::adv::kEffectCreatureGrowth;
            single.Check(*ours == theirs, where + " value " + Str(art.id) + ": " + Str(*ours) + " vs " + Str(theirs));
        } else if (op == 2) {
            // BT-Q8-6 / QR-Q8-2: the Cloak of the Undead King with a Necromancy byte outside 0..3 (the default arm's
            // creature is the caller's equipped dword: 0 where no slot takes the cloak, a pre-SoD ENG map or slot 0x12
            // occupied), sometimes with the cape slot and slot 0x12 filled.
            bool cloakNow = false;
            if (r() % 5 == 0) {
                const std::vector<h3::game::ArtifactInfo>& arts = *s.tables.artifacts;
                int32_t cloak = -1;
                for (int a = 0; a < h3::game::kArtifactCount && cloak < 0; ++a)
                    for (const ArtifactEffect& e : effects[size_t(a)])
                        if (e.kind == h3::adv::kEffectUndeadKingCloak) cloak = a;
                if (cloak >= 0) {
                    art = {cloak, -1};
                    static const int8_t kLevels[] = {4, 5, -1, 127, -128, 0, 3};
                    h.secSkill[12] = kLevels[r() % 7];  // Necromancy
                    if (r() % 2) {
                        auto plain = [&](int32_t a) {
                            return a != cloak && arts[size_t(a)].comboIndex == -1 && arts[size_t(a)].partOfCombo == -1 &&
                                   !arts[size_t(a)].disabled;
                        };
                        const uint32_t capeMask = h3::game::kArtifactSlotMasks[arts[size_t(cloak)].position];
                        for (int slot = 0; slot < h3::game::kArtifactSlotCount; ++slot) {
                            if (!((capeMask >> slot) & 1) && slot != 18) continue;
                            for (int a = 7; a < 128; ++a)
                                if (plain(a) && ((h3::game::kArtifactSlotMasks[arts[size_t(a)].position] >> slot) & 1)) {
                                    h.bodyArtifacts[slot] = {a, -1};
                                    break;
                                }
                        }
                    }
                    PutHero(image, h);
                    cloakNow = true;
                }
            }
            const std::optional<int32_t> raw = h3::adv::AiValueOfArtifact(art, h, false, exact, w);
            const std::optional<int32_t> ours = h3::adv::AiEquipValue(art, h, exact, w);
            if (!ours || !raw) {
                ++refused;
                cloakRefused += cloakNow;
                continue;
            }
            cloakCases += cloakNow;
            replaced += *ours < (*raw < 0 ? 0 : *raw);
            const int32_t theirs = ref::CallFast<int32_t>(kEquipValue, static_cast<void*>(image), uint32_t(exact),
                                                          art.id, art.extra);
            equip.Check(*ours == theirs, where + " equip " + Str(art.id) + ": " + Str(*ours) + " vs " + Str(theirs));
        } else {
            const int32_t sp = int32_t(r() % 70);
            const std::optional<int32_t> ours = h3::adv::AiSpellValue(h, sp, w);
            if (!ours) {
                ++refused;
                continue;
            }
            const int32_t theirs = ref::CallFast<int32_t>(kSpellValue, static_cast<void*>(image), sp);
            spell.Check(*ours == theirs, where + " spell " + Str(sp) + ": " + Str(*ours) + " vs " + Str(theirs));
        }
        compareHeroes(where);
    }
    std::memcpy(g + kHeroes, savedHeroes.data(), savedHeroes.size());
    std::memcpy(g + ca::kPlayers, savedPlayers.data(), savedPlayers.size());
    std::memcpy(g + kVictory, savedVictory.data(), savedVictory.size());
    std::memcpy(g + ca::kTowns, savedTowns.data(), savedTowns.size());
    std::memcpy(fm, savedFm.data(), savedFm.size());
    Put32(g + ca::kMapKind, savedKind);
    std::memcpy(ai, savedAi.data(), savedAi.size());
    mapSize[0] = savedSize[0];
    mapSize[1] = savedSize[1];
    *advSlot = savedAdv;
    std::printf("  player %d (above 10: %d), value %d (negative %d, victory %d, exact growth %d), equip %d (replaced "
                "%d), spell %d; scrolls %d, war machines %d, heroes on the map %d, refused %d\n",
                player.runs, aboveFloor, single.runs, negative, victory, exactGrowth, equip.runs, replaced, spell.runs,
                scrolls, machines, onMap, refused);
    std::printf("  BT-Q8-7: armies with a type past the table %d compared, %d refused; BT-Q8-6 cloak cases %d compared, %d "
                "refused\n",
                oddTypes, oddRefused, cloakCases, cloakRefused);
    for (const Counter* k : {&player, &single, &equip, &spell, &heroes}) CHECK_EQ(k->bad, 0);
    CHECK(aboveFloor > 0 && victory > 0 && exactGrowth > 0 && replaced > 0 && scrolls > 0 && machines > 0 && onMap > 0);
    CHECK(oddTypes > 0);
}

// aiShutDown (AiShutDown in h3/adv/ai_artifact): the image's effect table freed (every type_artifact_effect deleted
// through its virtual destructor, every vector cleared) against ours, then rebuilt (initializeArtifactEffects) so the
// later tests read a full table again.
TEST(Diff_AiShutDown) {
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    aitest::ArtifactValueStand av(s.exe, s.tables);
    CHECK(av.ok);
    const ref::Addr kShutDown = {0x434590, 0x434590};  // cdecl aiShutDown()
    const uint8_t* table = At<uint8_t>(kEffectsTable);
    auto imageCount = [&](int a) {
        const uint32_t first = U32At(table + a * 16 + 4), last = U32At(table + a * 16 + 8);
        return int((last - first) / 4);
    };
    int before = 0, ours = 0;
    for (int a = 0; a < h3::game::kArtifactCount; ++a) {
        before += imageCount(a);
        ours += int(av.effects[size_t(a)].size());
    }
    ArtifactEffects effects = av.effects;
    h3::adv::AiShutDown(effects);
    ref::CallCdecl<void>(kShutDown);
    Counter runs;
    for (int a = 0; a < h3::game::kArtifactCount; ++a)
        runs.Check(imageCount(a) == int(effects[size_t(a)].size()),
                   "artifact " + Str(a) + ": " + Str(imageCount(a)) + "/" + Str(int(effects[size_t(a)].size())));
    ref::CallCdecl<void>(kInitEffects);  // the table back for the later tests
    int after = 0;
    for (int a = 0; a < h3::game::kArtifactCount; ++a) after += imageCount(a);
    std::printf("  aiShutDown: %d effects freed (ours %d), %d rebuilt\n", before, ours, after);
    CHECK_EQ(runs.bad, 0);
    CHECK(before > 0 && after > 0);
}
