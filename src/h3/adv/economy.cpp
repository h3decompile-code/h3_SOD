#include "h3/adv/economy.h"
#include "h3/map/player_record.h"

#include <cmath>

#include "h3/mod/options.h"

namespace h3::adv {

const std::array<int32_t, 7> kMineProduction = {2, 1, 2, 1, 1, 1, 1000};
const std::array<std::array<int32_t, 7>, 9> kSiloIncome = {{
                                                            {1, 0, 1, 0, 0, 0, 0},
                                                            {0, 0, 0, 0, 1, 0, 0},
                                                            {0, 0, 0, 0, 0, 1, 0},
                                                            {0, 1, 0, 0, 0, 0, 0},
                                                            {1, 0, 1, 0, 0, 0, 0},
                                                            {0, 0, 0, 1, 0, 0, 0},
                                                            {1, 0, 1, 0, 0, 0, 0},
                                                            {1, 0, 1, 0, 0, 0, 0},
                                                            {0, 1, 0, 0, 0, 0, 0}}};
const std::array<int32_t, 4> kEstatesGold = {0, 125, 250, 500};
const std::array<double, 3> kHandicapLoss = {0.0, 0.15, 0.3};

namespace {
constexpr float kLevelFactor = 0.05f;  // 0x63eae4 (0x63dac4)
using model::Building;
using model::Resource;
using content::ArtifactId;
using content::Raw;
constexpr int32_t kGoldIndex = Raw(content::Resource::Gold);
constexpr int32_t kRampart = Raw(content::TownType::Rampart), kConflux = Raw(content::TownType::Conflux);
constexpr int32_t kLastResourceIndex = Raw(content::Resource::Gold);
constexpr int32_t kCornucopia = Raw(ArtifactId::Cornucopia), kRingOfSulfur = Raw(ArtifactId::EversmokingRingOfSulfur),
                  kVialOfMercury = Raw(ArtifactId::EverpouringVialOfMercury),
                  kRingOfGems = Raw(ArtifactId::RingOfInfiniteGems), kCartOfLumber = Raw(ArtifactId::InexhaustibleCartOfLumber),
                  kCartOfOre = Raw(ArtifactId::InexhaustibleCartOfOre),
                  kCrystalCloak = Raw(ArtifactId::EverflowingCrystalCloak);
constexpr int32_t kSackOfGold = Raw(ArtifactId::EndlessSackOfGold), kBagOfGold = Raw(ArtifactId::EndlessBagOfGold),
                  kPurseOfGold = Raw(ArtifactId::EndlessPurseOfGold);

// _ftol: truncation toward zero to 32 bits (the low dword of the 64-bit result).
int32_t Ftol(double v) { return int32_t(int64_t(std::trunc(v))); }

// The body slots of a hero holding the artifact.
int32_t CountWorn(model::Hero h, int32_t artifact) {
    int32_t n = 0;
    for (const game::HeroArtifact& a : h.Body()) n += a.id == artifact;
    return n;
}

// The creatures of a type in an army (armyGroup::getCreatureTotal 0x44aa90 (0x44b320)): a hero's or a town's garrison.
template <class Army>
int32_t CreatureTotal(const Army& army, int32_t creature) {
    const model::Span<int32_t> types = army.ArmyTypes(), counts = army.ArmyCounts();
    int32_t n = 0;
    for (size_t k = 0; k < types.size(); ++k)
        if (types[k] == creature) n += counts[k];
    return n;
}
}  // namespace

EconomyContext EconomyOf(map::NewMapGame& g, const std::vector<game::HeroSpecialty>* specialties,
                         const game::HeroLevelConstants* levels) {
    EconomyContext c;
    c.game = model::Game::Classic(model::ClassicOf(g));
    c.specialties = specialties;
    c.levels = levels;
    return c;
}

std::optional<int32_t> NumOfGivenArtifact(int32_t player, int32_t artifact, const EconomyContext& ctx) {
    const model::Game& g = ctx.game;
    if (!g.IsPlayer(player)) return std::nullopt;
    const model::Player p = g.PlayerAt(player);
    int32_t n = 0;
    for (int32_t i = 0; i < p.HeroCount(); ++i) {
        const std::optional<int32_t> id = p.HeroAt(i);
        if (!id || !g.IsHero(*id)) return std::nullopt;
        n += CountWorn(g.HeroAt(*id), artifact);
    }
    for (int32_t i = 0; i < p.TownCount(); ++i) {
        const std::optional<int32_t> t = p.TownAt(i);
        if (!t || !g.IsTown(*t)) return std::nullopt;
        const int32_t gh = g.TownAt(*t).GarrisonHero();
        if (gh < 0) continue;
        if (!g.IsHero(gh)) return std::nullopt;
        n += CountWorn(g.HeroAt(gh), artifact);
    }
    return n;
}

int32_t GoldIncome(model::Town t, bool withSilo) {
    int32_t gold = 500;
    if (t.Built(Building::TownHall)) gold = 1000;
    if (t.Built(Building::CityHall)) gold = 2000;
    if (t.Built(Building::Capitol)) gold = 4000;
    if (withSilo && t.Built(Building::ResourceSilo)) gold += uint16_t(kSiloIncome[size_t(t.Type())][kGoldIndex]);
    if (t.BuiltIncluded(Building::Grail)) gold += kGrailGold;
    return gold;
}

std::optional<int32_t> GeneratedGold(model::Hero h, const EconomyContext& ctx) {
    const int8_t level = h.SkillLevel(model::SecondarySkill::Estates);
    // g_estatesGold[level] unchecked: a hacked level reads the exe's data around the table (the window).
    int32_t gold = 0;
    if (level >= 0 && level <= 3)
        gold = kEstatesGold[size_t(level)];
    else if (ctx.levels)
        gold = ctx.levels->estates[level + 128];
    else
        return std::nullopt;
    if (h.Id() < 0 || size_t(h.Id()) >= ctx.specialties->size()) return std::nullopt;
    const game::HeroSpecialty& sp = (*ctx.specialties)[size_t(h.Id())];
    if (level > 0 && sp.type == int32_t(model::SpecialtyKind::SecondarySkill) &&
        sp.bonusId == int32_t(model::SecondarySkill::Estates))
        gold = Ftol((double(float(h.Level())) * double(kLevelFactor) + 1.0) * double(float(gold)));
    if (sp.type == int32_t(model::SpecialtyKind::Resource) && sp.bonusId == int32_t(Resource::Gold)) gold += 350;
    return gold;
}

std::optional<int32_t> ComputeDailyGold(int32_t player, bool withSilo, const EconomyContext& ctx) {
    const model::Game& g = ctx.game;
    if (!g.IsPlayer(player)) return std::nullopt;
    const model::Player p = g.PlayerAt(player);
    int32_t gold = 0;
    for (const model::Mine m : g.Mines())
        if (m.Owner() == player && m.Type() == int32_t(Resource::Gold)) gold += 1000;
    for (const model::Town t : g.Towns()) {
        if (t.Owner() != player) continue;
        gold += int16_t(GoldIncome(t, withSilo));
        if (t.GarrisonHero() >= 0) {
            if (!g.IsHero(t.GarrisonHero())) return std::nullopt;
            const std::optional<int32_t> h = GeneratedGold(g.HeroAt(t.GarrisonHero()), ctx);
            if (!h) return std::nullopt;
            gold += *h;
        }
    }
    const std::optional<int32_t> sack = NumOfGivenArtifact(player, kSackOfGold, ctx), bag = NumOfGivenArtifact(player, kBagOfGold, ctx),
                                 purse = NumOfGivenArtifact(player, kPurseOfGold, ctx);
    if (!sack || !bag || !purse) return std::nullopt;
    gold += *sack * 1000 + *bag * 750 + *purse * 500;
    for (int32_t i = 0; i < p.HeroCount(); ++i) {
        const std::optional<int32_t> id = p.HeroAt(i);
        if (!id || !g.IsHero(*id)) return std::nullopt;  // −1: NULL
        const std::optional<int32_t> h = GeneratedGold(g.HeroAt(*id), ctx);
        if (!h) return std::nullopt;
        gold += *h;
    }
    if (!p.IsHuman()) {
        if (g.Difficulty() == 0) gold = Ftol(double(gold) * kGoldEasy);
        if (g.Difficulty() == 3) gold = Ftol(double(gold) * kGoldHard);
        if (g.Difficulty() == 4) gold = Ftol(double(gold) * kGoldImpossible);
    }
    if (p.Handicap() == 1) return Ftol(double(gold) * kGoldHandicap1);
    if (p.Handicap() == 2) return Ftol(double(gold) * kGoldHandicap2);
    return gold;
}

int CalculateProduction(EconomyContext& ctx) {
    const model::Game& g = ctx.game;
    for (const model::Player p : g.Players())
        if (!p.IsDead())
            for (int32_t k = 0; k < model::kClassicResourceCount; ++k) p.SetIncome(Resource(k), 0);
    for (const model::Mine m : g.Mines()) {
        const int32_t owner = m.Owner(), type = m.Type();
        if (owner < 0 || type >= kGoldIndex) continue;  // the gold mine (and the abandoned 7) count elsewhere
        if (!g.IsPlayer(owner) || type < 0) return map::kNotReproduced;
        g.PlayerAt(owner).AddIncome(Resource(type), kMineProduction[size_t(type)]);
    }
    std::vector<uint8_t> dragons(size_t(g.PlayerCount()), 0);
    for (const model::Town t : g.Towns()) {
        if (t.Owner() < 0) continue;
        if (!g.IsPlayer(t.Owner()) || t.Type() > kConflux) return map::kNotReproduced;
        const model::Player p = g.PlayerAt(t.Owner());
        if (t.Built(Building::ResourceSilo))
            for (int32_t k = 0; k < model::kClassicResourceCount; ++k)
                p.AddIncome(Resource(k), kSiloIncome[size_t(t.Type())][size_t(k)]);
        int32_t crystal;
        if (t.GarrisonHero() >= 0) {  // town::getArmy: the garrison hero's army
            if (!g.IsHero(t.GarrisonHero())) return map::kNotReproduced;
            crystal = CreatureTotal(g.HeroAt(t.GarrisonHero()), kCrystalDragon);
        } else {
            crystal = CreatureTotal(t, kCrystalDragon);
        }
        if (crystal > 0) dragons[size_t(t.Owner())] = 1;
        if (t.Type() == kRampart && g.DayOfWeek() == 1) {
            if (t.BuiltIncluded(Building::Treasury)) p.AddIncome(Resource::Gold, p.Resource(Resource::Gold) / 10);
            if (t.BuiltIncluded(Building::MysticPond) && t.MysticPondCount() > 0) {
                if (t.MysticPondType() < 0 || t.MysticPondType() > kLastResourceIndex) return map::kNotReproduced;
                p.AddIncome(Resource(t.MysticPondType()), t.MysticPondCount());
            }
        }
    }
    for (const model::Player p : g.Players()) {
        if (p.IsDead()) continue;
        std::optional<int32_t> n[8];
        const int32_t arts[7] = {kCornucopia,   kRingOfSulfur, kVialOfMercury, kRingOfGems,
                                 kCartOfLumber, kCartOfOre,    kCrystalCloak};
        for (int k = 0; k < 7; ++k) {
            n[k] = NumOfGivenArtifact(p.Index(), arts[k], ctx);
            if (!n[k]) return map::kNotReproduced;
        }
        const int32_t all = *n[0] * 5;  // the Cornucopia counts five times for the rare resources
        p.AddIncome(Resource::Sulfur, *n[1] + all);
        p.AddIncome(Resource::Mercury, *n[2] + all);
        p.AddIncome(Resource::Gems, *n[3] + all);
        p.AddIncome(Resource::Wood, *n[4]);
        p.AddIncome(Resource::Ore, *n[5]);
        p.AddIncome(Resource::Crystal, *n[6] + all);
        const std::optional<int32_t> gold = ComputeDailyGold(p.Index(), false, ctx);
        if (!gold) return map::kNotReproduced;
        p.AddIncome(Resource::Gold, *gold);
    }
    for (int32_t i = 0; i < g.HeroCount(); ++i) {
        const model::Hero h = g.HeroAt(i);
        if (h.Owner() == -1) continue;
        if (!g.IsPlayer(h.Owner())) return map::kNotReproduced;
        if (CreatureTotal(h, kCrystalDragon) > 0) dragons[size_t(h.Owner())] = 1;
        if (size_t(i) >= ctx.specialties->size()) return map::kNotReproduced;
        const game::HeroSpecialty& sp = (*ctx.specialties)[size_t(i)];  // by hero slot, not by the hero's id
        if (sp.type == int32_t(model::SpecialtyKind::Resource) && sp.bonusId >= 0 && sp.bonusId <= 5)
            g.PlayerAt(h.Owner()).AddIncome(Resource(sp.bonusId), 1);
    }
    for (const model::Player p : g.Players())
        if (g.DayOfWeek() == 1 && dragons[size_t(p.Index())]) p.AddIncome(Resource::Crystal, 3);
    if (g.Difficulty() > 2) {
        // income·7/4 spread over the week: v/7 per day plus one more on the days below the remainder.
        auto share = [&](int32_t t, int offset) {
            int32_t q = t / 7;
            if ((g.DayOfWeek() + offset) % 7 < t % 7) ++q;
            return q;
        };
        auto sevenQuarters = [](int32_t v) {
            const int32_t s = int32_t(uint32_t(v) * 7u);
            return (s + (s < 0 ? 3 : 0)) >> 2;
        };
        for (const model::Player p : g.Players()) {
            if (p.IsHuman() || p.IsDead()) continue;
            p.AddIncome(Resource::Wood, share(sevenQuarters(p.Income(Resource::Wood)), 6));
            p.AddIncome(Resource::Ore, share(sevenQuarters(p.Income(Resource::Ore)), 4));
            for (int32_t k = 0; k < 6; ++k) {
                const int32_t t = int32_t(uint32_t(g.Difficulty() - 2) * uint32_t(p.Income(Resource(k))));
                p.AddIncome(Resource(k), share(t, 6 - k));
            }
        }
    }
    for (const model::Player p : g.Players()) {
        const int32_t h = p.Handicap();
        if (h == 0 || p.IsDead()) continue;
        if (h < 0 || h > 2) return map::kNotReproduced;
        for (int32_t k = 0; k < 6; ++k) {
            const double v = double(p.Income(Resource(k)));
            p.SetIncome(Resource(k), Ftol(v - v * kHandicapLoss[size_t(h)]));
        }
    }
    return 0;
}

void AddIncomeToResources(const model::Game& g) {
    for (const model::Player p : g.Players())
        if (!p.IsDead())
            for (int32_t k = 0; k < model::kClassicResourceCount; ++k)
                p.SetResource(Resource(k), mod::AddIncome(p.Resource(Resource(k)), p.Income(Resource(k))));
}

const std::array<int32_t, 7>* TownSiloIncome(const game::TownState& t) {
    return t.type < kSiloIncome.size() ? &kSiloIncome[t.type] : nullptr;
}

}  // namespace h3::adv
