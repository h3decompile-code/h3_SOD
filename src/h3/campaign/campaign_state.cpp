#include "h3/campaign/campaign_state.h"

#include <algorithm>
#include <cstring>

#include "h3/combat/ai_order.h"
#include "h3/map/player_record.h"

namespace h3::campaign {

namespace {

using H = content::HeroId;
constexpr int kPrimarySkillCap = 99;  // hero::getPrimarySkillTotal caps each skill at 99
constexpr int kFirstMagicSkill = content::Raw(content::PrimarySkill::SpellPower);  // power, knowledge: at least 1
constexpr int32_t kLastPlayer = game::kPlayerCount - 1;
constexpr int32_t kLastCampaign = kCampaignMapCount - 1;
// completeCurrentMap's scripted heroes: Xeron in campaign 7's scenario 6; Gem, Yog, Crag Hack and Gelu in campaign 18's
// scenario 7 (taken into the crossover pool when they are not the human's).
constexpr int32_t kXeron = content::Raw(H::Xeron), kGem = content::Raw(H::Gem), kYog = content::Raw(H::Yog),
                  kCragHack = content::Raw(H::CragHack), kGelu = content::Raw(H::Gelu);

int32_t I32(const HeroBytes& h, size_t off) {
    int32_t v;
    std::memcpy(&v, h.data() + off, 4);
    return v;
}
int32_t HeroId(const HeroBytes& h) { return I32(h, 0x1a); }

// heroPower 0x483f50 (__fastcall): hero::getPrimarySkillTotal (+0x476, in 16 bits) plus the 28 secondary skill
// levels (+0xc9).
int32_t HeroPower(const HeroBytes& h) {
    // Inlined here: hero::getPrimarySkillTotal GOG 0x4e5960 on the record's bytes.
    int32_t primary = 0;
    for (int i = 0; i < game::kPrimarySkillCount; ++i) {
        const int8_t v = int8_t(h[0x476 + size_t(i)]);
        primary += v > kPrimarySkillCap ? kPrimarySkillCap : v > 0 ? v : (i >= kFirstMagicSkill ? 1 : 0);
    }
    int32_t skills = 0;
    for (int i = 0; i < game::kSecondarySkillCount; ++i) skills += int8_t(h[0xc9 + size_t(i)]);
    return int32_t(int16_t(primary)) + skills;
}

bool PrerequisitesMet(const Scenario& sc, const CampaignState& s, bool& ok) {
    for (size_t i = 0; i < sc.prerequisites.size(); ++i) {
        if (!sc.prerequisites[i]) continue;
        if (i >= s.results.size()) {
            ok = false;  // m_mapScores read past its end
            return false;
        }
        if (!s.results[i].completed) return false;
    }
    return true;
}

}  // namespace

// TCampaignStartBonusOption::getPlayer GOG 0x485180: the option's one player, whatever the choice.
int32_t BonusOptionPlayer(const StartOption& o) { return o.player; }

// TCampaignStartCrossoverOption::getPlayer GOG 0x485790: choice -1 (an option without choices asked by
// canUseCrossoverPool) reads choice 0. nullopt: m_choices[which] outside the vector.
std::optional<int32_t> CrossoverOptionPlayer(const StartOption& o, int32_t which) {
    if (which < 0) which = 0;
    if (size_t(which) >= o.crossovers.size()) return std::nullopt;
    return o.crossovers[size_t(which)].first;
}

// TCampaignStartHeroOption::getPlayer GOG 0x485b50. nullopt: m_choices[which] outside the vector.
std::optional<int32_t> HeroOptionPlayer(const StartOption& o, int32_t which) {
    if (which < 0 || size_t(which) >= o.heroes.size()) return std::nullopt;
    return o.heroes[size_t(which)].first;
}

// The option's getPlayer(which) (vtable slot): nullopt for no option (a null object) or a choice outside its list.
std::optional<int32_t> OptionPlayer(const StartOption& o, int32_t which) {
    switch (o.type) {
    case kStartOptionBonus: return BonusOptionPlayer(o);
    case kStartOptionCrossover: return CrossoverOptionPlayer(o, which);
    case kStartOptionHero: return HeroOptionPlayer(o, which);
    default: return std::nullopt;
    }
}

// TCampaignStartBonusOption::getCount GOG 0x485160, TCampaignStartCrossoverOption::getCount GOG 0x4854a0 and
// TCampaignStartHeroOption::getCount GOG 0x485a40: the size of the option's own list.
int32_t BonusOptionCount(const StartOption& o) { return int32_t(o.bonuses.size()); }
int32_t CrossoverOptionCount(const StartOption& o) { return int32_t(o.crossovers.size()); }
int32_t HeroOptionCount(const StartOption& o) { return int32_t(o.heroes.size()); }

int32_t OptionCount(const StartOption& o) {
    switch (o.type) {
    case kStartOptionBonus: return BonusOptionCount(o);
    case kStartOptionCrossover: return CrossoverOptionCount(o);
    case kStartOptionHero: return HeroOptionCount(o);
    default: return 0;
    }
}

// TCampaignStartOption::getStartingHeroId GOG 0x485090 (the bonus and crossover options keep the base's): -1.
int32_t BaseOptionStartingHeroId() { return -1; }

// TCampaignStartHeroOption::getStartingHeroId GOG 0x485d60: the choice's hero. nullopt: outside the vector.
std::optional<int32_t> HeroOptionStartingHeroId(const StartOption& o, int32_t which) {
    if (which < 0 || size_t(which) >= o.heroes.size()) return std::nullopt;
    return o.heroes[size_t(which)].second;
}

std::optional<int32_t> OptionStartingHeroId(const StartOption& o, int32_t which) {
    if (o.type == kStartOptionHero) return HeroOptionStartingHeroId(o, which);
    if (o.type == kStartOptionNone) return std::nullopt;  // no option object
    return BaseOptionStartingHeroId();
}

// getCrossoverPoolIndex GOG 0x484f80 (scenario, which).
std::optional<int32_t> CrossoverPoolIndex(const Scenario& sc, int32_t which, const CampaignState& s) {
    const StartOption& o = sc.options;
    if (o.type == kStartOptionCrossover) {  // the crossover option: the pool of the scenario the choice names
        if (which < 0 || size_t(which) >= o.crossovers.size()) return std::nullopt;
        const int32_t scenario = o.crossovers[size_t(which)].second;
        if (scenario < 0 || size_t(scenario) >= s.results.size()) return std::nullopt;
        return s.results[size_t(scenario)].index;
    }
    const std::optional<int32_t> player = OptionPlayer(o, which);
    if (!player) return std::nullopt;
    if (sc.crossoverArtifacts.count() > 0 || !sc.placeholders.empty()) return s.crossoverIndex;
    if (*player < 0 || *player > kLastPlayer) return std::nullopt;  // m_heroesStatus[player]
    return sc.crossoverHeroCount[size_t(*player)] > 0 ? int32_t(s.crossoverIndex) : -1;
}


bool CrossoverHeroStronger(const HeroBytes& a, const HeroBytes& b) {
    // heroPower is inlined in GOG's comparator: its hero::getPrimarySkillTotal GOG 0x4e5960 is done by HeroPower.
    int32_t l = HeroPower(a), r = HeroPower(b);
    if (l != r) return l > r;
    l += I32(a, 0x51);
    r += I32(b, 0x51);
    if (l != r) return l > r;
    return HeroId(a) > HeroId(b);
}

namespace {
// CampaignHeaderStruct::playScenarioText(which, epilogue), expanded into both callers.
bool PlayScenarioText(const Campaign& c, int32_t which, bool epilogue, ScenarioTextHost& host) {
    if (which < 0 || size_t(which) >= c.scenarios.size()) return false;  // m_scenarios[which]
    // not ported: soundManager::stopAllSamples GOG 0x599d90 — sound (the host's StopAllSamples).
    host.StopAllSamples();
    // ScenarioStruct::playText (expanded); not ported: MapTextStruct::play GOG 0x488fb0 — video (the host's
    // PlayMapText).
    const std::optional<MapText>& text = epilogue ? c.scenarios[size_t(which)].epilogue : c.scenarios[size_t(which)].prologue;
    if (text) host.PlayMapText(which, epilogue, *text);
    return true;
}
}  // namespace

// SCampaign::playScenarioPrologue GOG 0x48a270: playScenarioText(m_currentMap, prologue).
bool PlayScenarioPrologue(const CampaignState& s, const Campaign& c, ScenarioTextHost& host) {
    return PlayScenarioText(c, s.currentMap, false, host);
}

// SCampaign::playScenarioEpilogue GOG 0x48a2a0.
bool PlayScenarioEpilogue(const CampaignState& s, const Campaign& c, ScenarioTextHost& host) {
    if (!PlayScenarioText(c, s.currentMap, true, host)) return false;
    constexpr int32_t kCampaign2 = 2;  // g_campaignOrdinal02: the campaign and the scenario whose prologue follows
    if (s.currentCampaign != kCampaign2) return true;
    for (size_t i = 0; i < 3; ++i) {
        if (i >= s.results.size()) return false;  // m_mapScores[i] read past the vector
        const bool want = i < 2;
        if (s.results[i].completed != want) return true;
    }
    return PlayScenarioText(c, kCampaign2, false, host);
}

bool CampaignComplete(const CampaignState& s) {
    for (const ScenarioResult& r : s.results)
        if (!r.completed) return false;
    return true;
}

std::optional<bool> CurrentScenarioCompleted(const CampaignState& s) {
    const int32_t index = s.currentMap;  // movsx: -128..127
    if (index < 0 || size_t(index) >= s.results.size()) return std::nullopt;  // past the vector's elements
    return s.results[size_t(index)].completed;
}

std::optional<bool> UsesCrossoverPool(const Scenario& sc, int32_t pool, const CampaignState& s) {
    if (!sc.HasMap()) return false;
    const StartOption& o = sc.options;
    if (o.type == kStartOptionNone) return std::nullopt;  // no start option: a null object
    if (o.type == kStartOptionCrossover) {
        for (int32_t c = 0; c < int32_t(o.crossovers.size()); ++c) {
            const std::optional<int32_t> p = CrossoverPoolIndex(sc, c, s);
            if (!p) return std::nullopt;
            if (*p == pool) return true;
        }
        return false;
    }
    bool ok = true;
    const bool met = PrerequisitesMet(sc, s, ok);
    if (!ok) return std::nullopt;
    if (!met) return false;
    const int32_t count = OptionCount(o);
    if (count == 0) {
        const std::optional<int32_t> p = CrossoverPoolIndex(sc, -1, s);
        if (!p) return std::nullopt;
        return *p == pool;
    }
    for (int32_t c = 0; c < count; ++c) {
        const std::optional<int32_t> p = CrossoverPoolIndex(sc, c, s);
        if (!p) return std::nullopt;
        if (*p == pool) return true;
    }
    return false;
}

std::optional<int32_t> MaxCrossoverHeroes(const Scenario& sc) {
    if (!sc.HasMap()) return 0;
    const StartOption& o = sc.options;
    if (o.type == kStartOptionNone) return std::nullopt;
    auto heroCount = [&](int32_t which) -> std::optional<int32_t> {
        const std::optional<int32_t> p = OptionPlayer(o, which);
        if (!p || *p < 0 || *p > kLastPlayer) return std::nullopt;
        return sc.crossoverHeroCount[size_t(*p)];
    };
    const int32_t count = OptionCount(o);
    if (count == 0) return heroCount(-1);
    int32_t best = 0;
    for (int32_t option = count; option--;) {
        const std::optional<int32_t> n = heroCount(option);
        if (!n) return std::nullopt;
        best = std::max(best, *n);
    }
    return best;
}

std::optional<std::vector<uint8_t>> AvailableScenarios(const Campaign& c, CampaignState& s) {
    std::vector<uint8_t> available(c.scenarios.size(), 1);
    for (size_t i = 0; i < c.scenarios.size(); ++i) {
        const Scenario& sc = c.scenarios[i];
        if (!sc.HasMap()) {
            available[i] = 0;
            if (i >= s.results.size()) return std::nullopt;
            s.results[i].completed = true;
            continue;
        }
        bool ok = true;
        const bool met = PrerequisitesMet(sc, s, ok);
        if (!ok) return std::nullopt;
        if (!met) available[i] = 0;
    }
    return available;
}

// TCampaignBrief::ScenarioStruct::markCrossoverHeroes GOG 0x487e10: wanted[placeholder] = true for each of the
// scenario's hero placeholders. pruneCrossoverHeroes GOG 0x489e20 holds wanted[156] at [ebp-0xe4]: ids 156..171 land
// on [ebp-0x48..-0x39], the vector-insert temporaries the function writes before every read (no effect, DI-Q8-5);
// 172..175 on the saved `this` [ebp-0x38] and past it the rest of the frame. false: such an id, or a negative one.
bool MarkCrossoverHeroes(const Scenario& sc, std::array<bool, game::kHeroCount>& wanted) {
    constexpr int32_t kLastHarmless = game::kHeroCount + 15;  // 171: the temporaries' 16 bytes
    for (int32_t id : sc.placeholders) {
        if (id >= game::kHeroCount && id <= kLastHarmless) continue;
        if (id < 0 || id >= game::kHeroCount) return false;
        wanted[size_t(id)] = true;
    }
    return true;
}

bool PruneCrossoverHeroes(CampaignState& s, const Campaign& c) {
    // markRequiredCampaignHeroes: the placeholders of the scenarios not completed yet.
    std::array<bool, game::kHeroCount> wanted{};
    for (size_t m = 0; m < c.scenarios.size(); ++m) {
        if (m >= s.results.size()) return false;
        if (s.results[m].completed) continue;
        if (!MarkCrossoverHeroes(c.scenarios[m], wanted)) return false;
    }
    if (s.artifactPools.size() < s.heroPools.size()) return false;
    for (int32_t pool = int32_t(s.heroPools.size()); pool--;) {
        std::vector<HeroBytes>& pooled = s.heroPools[size_t(pool)];
        std::vector<HeroBytes> kept;
        for (size_t which = pooled.size(); which--;) {
            const int32_t id = HeroId(pooled[which]);
            if (id < 0 || id >= game::kHeroCount) return false;
            if (wanted[size_t(id)]) {
                kept.push_back(pooled[which]);
                pooled.erase(pooled.begin() + ptrdiff_t(which));
            }
        }
        int32_t keepCount = 0;
        for (size_t m = 0; m < c.scenarios.size(); ++m) {
            const Scenario& sc = c.scenarios[m];
            if (s.results[m].completed || !sc.HasMap()) continue;
            const std::optional<bool> uses = UsesCrossoverPool(sc, pool, s);
            if (!uses) return false;
            if (!*uses) continue;
            const std::optional<int32_t> n = MaxCrossoverHeroes(sc);
            if (!n) return false;
            keepCount = std::max(keepCount, *n);
        }
        combat::Vc6Sort(pooled, CrossoverHeroStronger);
        for (int32_t taken = 0; taken < keepCount && !pooled.empty(); ++taken) {
            kept.push_back(pooled.front());
            pooled.erase(pooled.begin());
        }
        // collectCrossoverArtifacts: the remaining heroes' worn artifacts (19 slots, +0x12d) and backpack (64, +0x1d4).
        std::vector<game::HeroArtifact>& artifacts = s.artifactPools[size_t(pool)];
        for (size_t rest = pooled.size(); rest--;) {
            const HeroBytes& h = pooled[rest];
            for (size_t slot = 0; slot < game::kArtifactSlotCount + game::kBackpackSize; ++slot) {
                const size_t off = slot < game::kArtifactSlotCount ? 0x12d + slot * 8
                                                                  : 0x1d4 + (slot - game::kArtifactSlotCount) * 8;
                game::HeroArtifact a;
                a.id = I32(h, off);
                a.extra = I32(h, off + 4);
                if (a.id != -1) artifacts.push_back(a);
            }
        }
        combat::Vc6Sort(kept, CrossoverHeroStronger);
        pooled = kept;
    }
    return true;
}

bool CompleteCurrentMap(CampaignState& s, const Campaign& c, const CampaignGame& g, const ScoreConstants& k) {
    if (!g.heroes || g.heroes->size() < game::kHeroCount) return false;
    if (s.currentMap < 0 || size_t(s.currentMap) >= s.results.size()) return false;
    ScenarioResult& r = s.results[size_t(s.currentMap)];
    if (r.completed) return true;
    const std::optional<int16_t> score = MapScore(g.score, k);
    if (!score) return false;
    r.days = CurrentTurn(g.score);
    r.completed = true;
    r.score = *score;
    r.completeOrder = 0;
    if (r.index < 0) {
        r.index = int32_t(s.heroPools.size());
        s.heroPools.emplace_back();
        s.artifactPools.emplace_back();
    }
    s.crossoverIndex = int8_t(r.index);
    for (const ScenarioResult& x : s.results)
        if (x.completed && x.completeOrder > r.completeOrder) r.completeOrder = x.completeOrder;
    ++r.completeOrder;
    for (int32_t heroId : s.assigned) {
        for (int32_t pool = int32_t(s.heroPools.size()); pool--;) {
            std::vector<HeroBytes>& pooled = s.heroPools[size_t(pool)];
            int32_t which = int32_t(pooled.size());
            while (which--)
                if (HeroId(pooled[size_t(which)]) == heroId) break;
            if (which >= 0) {
                pooled.erase(pooled.begin() + which);
                break;
            }
        }
    }
    // getCrossoverHeroes(m_crossoverArrayIndex) is only a reference: an index outside the pools (a saved scenario's
    // index past a pool list that was never made, the artifact pools kept) reads nothing until a hero is pushed onto
    // it - the original goes on when the human has no heroes, no garrisons and no scripted hero to carry (UI round
    // 13: ours refused at once). The push itself writes through unknown memory: refused there.
    std::vector<HeroBytes>* crossover = s.crossoverIndex >= 0 && size_t(s.crossoverIndex) < s.heroPools.size()
                                            ? &s.heroPools[size_t(s.crossoverIndex)]
                                            : nullptr;
    int32_t pos = 0;
    while (pos < game::kPlayerCount && !g.score.human[size_t(pos)]) ++pos;
    // Inlined here: playerData::isHuman GOG 0x4bada0 (the player's +0xe2 byte: score.human)
    if (pos == game::kPlayerCount) return false;  // players[8] read past the array
    const CampaignGame::Player& p = g.players[size_t(pos)];
    auto hero = [&](int32_t id) -> const HeroBytes* {
        return id >= 0 && id < game::kHeroCount ? &(*g.heroes)[size_t(id)] : nullptr;
    };
    // Both lists up to their counts unchecked: a hacked count reads the record's next fields (player_record.h).
    for (int32_t i = 0; i < p.numHeroes; ++i) {
        const std::optional<int32_t> slot = map::PlayerHeroAt(p.heroes, pos, i);
        if (!slot) return false;
        const HeroBytes* h = hero(*slot);
        if (!h || !crossover) return false;
        crossover->push_back(*h);
    }
    for (int32_t i = 0; i < p.numTowns; ++i) {
        const std::optional<int8_t> slot = map::PlayerTownAt(p.towns, pos, i);
        if (!slot) return false;
        const int32_t t = *slot;
        if (t < 0 || size_t(t) >= g.townGarrisons.size()) return false;
        const int32_t garrison = g.townGarrisons[size_t(t)];
        if (garrison < 0) continue;
        const HeroBytes* h = hero(garrison);
        if (!h || !crossover) return false;
        crossover->push_back(*h);
    }
    auto addIfNotOurs = [&](int32_t id) {
        const HeroBytes& h = (*g.heroes)[size_t(id)];
        if (int8_t(h[0x22]) == pos) return true;
        if (!crossover) return false;
        crossover->push_back(h);
        return true;
    };
    if (s.currentCampaign == 7 && s.currentMap == 6 && !addIfNotOurs(kXeron)) return false;
    if (s.currentCampaign == 18 && s.currentMap == 7)
        for (int32_t id : {kGem, kCragHack, kGelu, kYog})
            if (!addIfNotOurs(id)) return false;
    // getCrossoverArtifacts(m_crossoverArrayIndex).clear(): outside the artifact pools it writes unknown memory.
    if (s.crossoverIndex < 0 || size_t(s.crossoverIndex) >= s.artifactPools.size()) return false;
    s.artifactPools[size_t(s.crossoverIndex)].clear();
    if (CampaignComplete(s)) {
        if (s.currentCampaign < 0 || s.currentCampaign > kLastCampaign) return false;
        s.completed[size_t(s.currentCampaign)] = 1;
        if (s.currentCampaign >= 7 && s.currentCampaign < 13 && !s.isCheater && CampaignScore(s.results) >= 350)
            s.secretActive = 1;
    }
    return PruneCrossoverHeroes(s, c);
}

}  // namespace h3::campaign
