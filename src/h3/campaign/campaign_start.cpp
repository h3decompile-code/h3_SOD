#include "h3/campaign/campaign_start.h"
#include "h3/map/player_record.h"

#include <cstring>

#include "h3/map/newmap_recruits.h"
#include "h3/map/newmap_tail.h"

namespace h3::campaign {

namespace {

constexpr size_t kSetupOwner = 0x00, kSetupId = 0x04, kSetupPortrait = 0x21, kSetupLocation = 0x301;
constexpr uint16_t kPointXMask = 0x3FF;  // type_point's x: the low 10 bits (all set: -1)
constexpr int32_t kTanPlayer = content::Raw(content::PlayerColor::Tan);
constexpr int32_t kInferno = content::Raw(content::TownType::Inferno);
constexpr int32_t kDungeon = content::Raw(content::TownType::Dungeon);

int32_t HeroIdOf(const HeroBytes& h) {
    int32_t v;
    std::memcpy(&v, h.data() + 0x1a, 4);
    return v;
}

// The setup's type_point m_location (+0x301): x is the signed low 10 bits of the first short.
int32_t SetupX(const uint8_t* setup) {
    const uint16_t v = uint16_t(setup[kSetupLocation] | setup[kSetupLocation + 1] << 8);
    return int32_t(int16_t(uint16_t(v << 6))) >> 6;
}
void SetSetupXMinusOne(uint8_t* setup) {
    const uint16_t v = uint16_t(setup[kSetupLocation] | setup[kSetupLocation + 1] << 8) | kPointXMask;
    setup[kSetupLocation] = uint8_t(v);
    setup[kSetupLocation + 1] = uint8_t(v >> 8);
}

}  // namespace

int RehomeHeroSetup(map::NewMapGame& g, int32_t hero, const StartContext& c) {
    if (!c.tables || hero < 0 || hero >= game::kHeroCount) return kNotReproduced;
    map::ScenarioState& sc = g.map.scenario;
    uint8_t* setup = sc.Setup(hero);
    if (SetupX(setup) < 0) return 0;
    if (size_t(hero) >= c.tables->heroes->size()) return kNotReproduced;
    const int32_t heroClass = (*c.tables->heroes)[size_t(hero)].heroClass;
    const int32_t owner = int8_t(setup[kSetupOwner]);
    map::RecruitWorld rw;
    rw.townType = g.start.townType;
    for (int p = 0; p < map::kPlayerCount; ++p) rw.recruits[size_t(p)] = g.players[size_t(p)].tavernHeroes;
    rw.resourceMode = c.resourceMode;
    rw.tutorial = g.tutorial;
    rw.day = g.date.week;  // the word at game+0x1f640
    const game::HeroWorld hw = map::HeroWorldOf(g, c.rus);
    const std::optional<int32_t> newHero =
        map::GetNewHeroId(owner, map::kHeroClassCount, true, heroClass, g.heroes, sc, rw, *c.tables, hw, g.rng);
    if (!newHero) return kNotReproduced;
    if (*newHero == -1) {
        SetSetupXMinusOne(setup);
        return 0;
    }
    if (*newHero < 0 || *newHero >= game::kHeroCount) return kNotReproduced;
    // HeroExtra's implicit assignment copies member by member: the padding bytes keep the target's values; the
    // biography string (+0x308) is kept apart in the model.
    static const std::pair<size_t, size_t> kPadding[] = {{0x01, 0x04}, {0x1b, 0x1c}, {0x23, 0x24}, {0x39, 0x3c},
                                                          {0x307, 0x308}, {0x31d, 0x320}, {0x331, 0x334}};
    uint8_t* next = sc.Setup(*newHero);
    for (size_t k = 0; k < map::kHeroSetupSize; ++k) {
        bool padding = k >= 0x308 && k < 0x318;  // the string object
        for (const auto& [from, to] : kPadding) padding = padding || (k >= from && k < to);
        if (!padding) next[k] = setup[k];
    }
    sc.biographies[size_t(*newHero)] = sc.biographies[size_t(hero)];
    const int32_t id = *newHero;
    std::memcpy(next + kSetupId, &id, 4);
    SetSetupXMinusOne(setup);
    sc.heroOwner[size_t(*newHero)] = uint8_t(owner);
    sc.heroOwner[size_t(hero)] = kTavernPool;
    if (next[kSetupPortrait] == uint8_t(hero)) next[kSetupPortrait] = uint8_t(*newHero);
    return 0;
}

int DoPreLoadCustomization(map::NewMapGame& g, const CampaignState& s, const StartContext& c) {
    for (size_t pool = s.heroPools.size(); pool--;)
        for (size_t i = s.heroPools[pool].size(); i--;) {
            const int32_t id = HeroIdOf(s.heroPools[pool][i]);
            if (id < 0 || id >= game::kHeroCount) return kNotReproduced;  // m_heroAvailability written outside
            g.map.scenario.heroOwner[size_t(id)] = kTavernPool;
        }
    for (size_t pool = s.heroPools.size(); pool--;)
        for (size_t i = s.heroPools[pool].size(); i--;)
            if (RehomeHeroSetup(g, HeroIdOf(s.heroPools[pool][i]), c) != 0) return kNotReproduced;
    return 0;
}

int GiveCrossoverArtifacts(map::NewMapGame& g, const Scenario& sc, const CampaignState& s, const BonusContext& bc) {
    if (sc.options.type == kStartOptionNone || !bc.tables) return kNotReproduced;  // no start option: a null object
    const std::optional<int32_t> player = OptionPlayer(sc.options, s.briefingChoice);
    const std::optional<int32_t> slot = CrossoverPoolIndex(sc, s.briefingChoice, s);
    if (!player || !slot) return kNotReproduced;
    if (*slot >= 0) {
        if (size_t(*slot) >= s.heroPools.size() || size_t(*slot) >= s.artifactPools.size()) return kNotReproduced;
        std::vector<game::HeroArtifact> artifacts = s.artifactPools[size_t(*slot)];
        for (const HeroBytes& h : s.heroPools[size_t(*slot)]) {
            const int32_t id = HeroIdOf(h);
            if (id < 0 || id >= game::kHeroCount) return kNotReproduced;
            if (g.map.scenario.heroOwner[size_t(id)] != kTavernPool) continue;
            for (size_t k = 0; k < game::kArtifactSlotCount + game::kBackpackSize; ++k) {
                const size_t off =
                    k < game::kArtifactSlotCount ? 0x12d + k * 8 : 0x1d4 + (k - game::kArtifactSlotCount) * 8;
                game::HeroArtifact a;
                std::memcpy(&a.id, h.data() + off, 4);
                std::memcpy(&a.extra, h.data() + off + 4, 4);
                if (a.id != -1) artifacts.push_back(a);
            }
        }
        for (const game::HeroArtifact& a : artifacts) {
            if (a.id == -1) continue;
            if (a.id < 0 || a.id >= kCrossoverArtifacts) return kNotReproduced;  // the bitset's range check throws
            if (!sc.crossoverArtifacts[size_t(a.id)]) continue;
            // offerArtifactToPlayerHeroes: the player's heroes in turn until one takes it.
            if (*player < 0 || *player >= map::kPlayerCount) return kNotReproduced;
            const map::PlayerState& p = g.players[size_t(*player)];
            const game::HeroWorld hw = map::HeroWorldOf(g, bc.rus);
            for (int i = 0; i < p.heroCount; ++i) {
                // The list up to the count unchecked: a hacked count reads the record's next fields (player_record.h).
                const std::optional<int32_t> heroSlot = map::PlayerHeroAt(p.heroes, *player, i);
                if (!heroSlot) return kNotReproduced;
                const int32_t id = *heroSlot;
                if (id < 0 || size_t(id) >= g.heroes.size()) return kNotReproduced;
                // hero::giveArtifact(art, 0, 0): for the player's hero a combination part that completes the set (and
                // a combination artifact) only sets the player's combination bit (QR-Q8-6).
                map::OwnedArtifactContext oc;
                oc.tables = bc.tables;
                oc.world = &hw;
                oc.players = &g.players;
                bool placed = false;
                if (map::GiveArtifactToHero(g.heroes[size_t(id)], a, false, false, oc, &placed) != 0)
                    return kNotReproduced;
                if (placed) break;
            }
        }
    }
    return ApplyStartOption(g, sc.options, s.briefingChoice, bc);
}

void ApplyBriefingChoice(CampaignState& s, int32_t option, std::array<int32_t, game::kPlayerCount>& townTypes) {
    s.briefingChoice = option;
    s.assigned.clear();
    if (s.currentCampaign == 0 && s.currentMap == 2) townTypes[kTanPlayer] = kInferno;
    if (s.currentCampaign == 4 && s.currentMap == 2) {
        if (option == 0) townTypes[kTanPlayer] = kInferno;
        if (option == 1) townTypes[kTanPlayer] = kDungeon;
    }
}

}  // namespace h3::campaign
