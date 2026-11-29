#include "difftest/ai_artifact_stand.h"

#include <cstring>

#include "difftest/h3m_stand.h"
#include "difftest/ref_image.h"
#include "h3/game/creatures.h"
#include "h3/game/heroes.h"

namespace aitest {

namespace {

constexpr ref::Addr kInitEffects = {0x434100, 0x433fd0};  // initializeArtifactEffects()
constexpr ref::Addr kAiPlayers = {0x692a00, 0x691a20};    // g_aiPlayers: 0x98 each, the resource values first
constexpr ref::Addr kCreaturesPtr = {0x6747b0, 0x6737d0};
constexpr uint32_t kMapKind = 0x1f698, kVictory = 0x1f89c, kPlayers = 0x20ad0, kPlayerSize = 0x168, kTowns = 0x21614,
                   kHeroes = 0x21620, kTownSize = 0x168;

int32_t I32(const uint8_t* p) {
    int32_t v;
    std::memcpy(&v, p, 4);
    return v;
}

}  // namespace

ArtifactValueStand::ArtifactValueStand(const h3::res::ExeImage& exe, const h3::game::HeroTables& t) : tables(t) {
    if (!h3::adv::LoadArtifactEffects(exe, uint32_t(ref::Addr{h3::adv::kArtifactEffectDefinitionsEng,
                                                              h3::adv::kArtifactEffectDefinitionsRus}),
                                      effects))
        return;
    if (!LoadCombatConstants(exe, ref::ExeFor<h3::combat::CombatExeData>(), constants)) return;
    if (!LoadAttackConstants(exe, ref::ExeFor<h3::combat::AttackExeData>(), attack)) return;
    if (!LoadBuildingMasks(exe, uint32_t(ref::Addr{h3::combat::kBuildingMasksEng, h3::combat::kBuildingMasksRus}),
                           masks))
        return;
    const uint8_t* ct = h3mtest::Ptr(h3mtest::At<uint8_t>(kCreaturesPtr));
    if (!ct) return;
    stats.resize(h3::game::kCreatureCount);
    for (int i = 0; i < h3::game::kCreatureCount; ++i)
        h3::combat::StatsFromBytes(ct + size_t(i) * h3::combat::kCreatureStatsSize, stats[size_t(i)]);
    ref::CallCdecl<void>(kInitEffects);
    heroes.resize(h3::game::kHeroCount);
    w.c.field = &field;
    w.c.tables = &tables;
    w.c.creatures = &stats;
    w.c.spells = tables.spells;
    w.c.constants = &constants;
    w.c.attack = &attack;
    w.towns = &towns;
    w.heroWorld = &heroWorld;
    w.heroes = &heroes;
    w.effects = &effects;
    towns.masks = &masks;
    ok = true;
}

void ArtifactValueStand::Read(const uint8_t* g) {
    const int32_t mapKind = I32(g + kMapKind);
    w.c.mapKind = mapKind;
    towns.mapKind = mapKind;
    heroWorld.mapKind = mapKind;
    auto readHero = [&](int32_t id) {
        if (id >= 0 && id < h3::game::kHeroCount)
            h3::game::HeroFromBytes(g + kHeroes + size_t(id) * h3::game::kHeroStateSize, heroes[size_t(id)]);
    };
    for (int p = 0; p < 8; ++p) {
        const uint8_t* e = g + kPlayers + size_t(p) * kPlayerSize;
        h3::adv::AiArtifactWorld::Player& wp = w.players[size_t(p)];
        wp.heroCount = int8_t(e[1]);
        for (int k = 0; k < 8; ++k) {
            wp.heroes[size_t(k)] = I32(e + 8 + 4 * k);
            if (k < wp.heroCount) readHero(wp.heroes[size_t(k)]);
        }
        h3::combat::LuckMoraleWorld::Player& tp = towns.players[size_t(p)];
        tp.townsCount = int8_t(e[0x3e]);
        std::memcpy(tp.towns, e + 0x40, sizeof tp.towns);
    }
    towns.towns.clear();
    w.places.clear();
    const uint32_t first = uint32_t(I32(g + kTowns)), last = uint32_t(I32(g + kTowns + 4));
    if (first && last > first) {
        for (uint32_t a = first; a + kTownSize <= last; a += kTownSize) {
            const uint8_t* e = reinterpret_cast<const uint8_t*>(uintptr_t(a));
            h3::combat::TownBuildings t;
            t.type = e[4];
            std::memcpy(t.built, e + 0x150, 8);
            std::memcpy(t.built2, e + 0x158, 8);
            towns.towns.push_back(t);
            h3::adv::AiTownPlace q;
            q.x = e[5];
            q.y = e[6];
            q.z = e[7];
            q.garrisonHero = I32(e + 0xc);
            for (int i = 0; i < 7; ++i) {
                q.types[size_t(i)] = I32(e + 0xe0 + 4 * i);
                q.counts[size_t(i)] = I32(e + 0xfc + 4 * i);
            }
            readHero(q.garrisonHero);
            w.places.push_back(q);
        }
    }
    const uint8_t* ai = h3mtest::At<uint8_t>(kAiPlayers);
    for (int p = 0; p < 8; ++p) std::memcpy(w.resourceValue[size_t(p)].data(), ai + 0x98 * p, 7 * 8);
    w.victoryType = int8_t(g[kVictory]);
    w.victoryArtifact = I32(g + kVictory + 4);
}

std::optional<int32_t> ArtifactValueStand::Value(const h3::game::HeroArtifact& a, int32_t player) {
    if (!ok) return std::nullopt;
    return h3::adv::AiValueOfArtifactForPlayer(a, player, w);
}

}  // namespace aitest
