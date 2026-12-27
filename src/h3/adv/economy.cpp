#include "h3/adv/economy.h"
#include "h3/core/crt.h"
#include "h3/map/game_memory.h"
#include "h3/map/overlaid_player.h"
#include "h3/map/player_record.h"

#include <cmath>
#include <iterator>

#include "h3/game/town_past.h"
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

// _ftol: truncation toward zero to 32 bits (the low dword of the 64-bit result; NaN and values outside int64 give 0 -
// a hacked handicap's factor read past its table can be any double).
int32_t Ftol(double v) { return h3::Ftol(v); }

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
    c.raw = &g;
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

std::optional<std::array<int32_t, 7>> SiloIncomeRow(int32_t type) {
    if (type >= 0 && type < int32_t(kSiloIncome.size())) return kSiloIncome[size_t(type)];
    std::array<int32_t, 7> row{};
    for (int32_t k = 0; k < int32_t(row.size()); ++k) {
        const std::optional<int32_t> v = game::PastSiloIncome(type, k);
        if (!v) return std::nullopt;
        row[size_t(k)] = *v;
    }
    return row;
}

std::optional<int32_t> GoldIncome(model::Town t, bool withSilo) {
    int32_t gold = 500;
    if (t.Built(Building::TownHall)) gold = 1000;
    if (t.Built(Building::CityHall)) gold = 2000;
    if (t.Built(Building::Capitol)) gold = 4000;
    if (withSilo && t.Built(Building::ResourceSilo)) {
        // MOV DX, word [type * 28 + 0x688ecc] over EDX = the movsx type (GOG 0x5bf683): for a type 0..127 the
        // upper half is 0, so the word is added unsigned.
        const std::optional<std::array<int32_t, 7>> row = SiloIncomeRow(int8_t(t.Type()));
        if (!row) return std::nullopt;
        gold += uint16_t((*row)[kGoldIndex]);
    }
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

namespace {
// playerData::numOfGivenArtifact GOG 0x4babd0 on the overlaid record of player (map::GameMemory): the heroes' body
// slots (+0x01 count, +0x08 ids), then the garrison heroes of the towns (+0x3e count, +0x40 ids). nullopt: a byte not
// held, an id -1 (NULL: the original faults) or past the arrays.
std::optional<int32_t> OverlaidNumOfGivenArtifact(int32_t player, int32_t artifact, const EconomyContext& ctx) {
    const model::Game& g = ctx.game;
    const map::GameMemory m(*ctx.raw);
    const int64_t record = map::GameMemory::PlayerOffset(player);
    const std::optional<int8_t> heroes = m.I8(record + map::player_field::kHeroCount);
    if (!heroes) return std::nullopt;
    int32_t n = 0;
    for (int32_t i = 0; i < *heroes; ++i) {
        const std::optional<int32_t> id = m.I32(record + map::player_field::kHeroes + 4 * i);
        if (!id || !g.IsHero(*id)) return std::nullopt;
        n += CountWorn(g.HeroAt(*id), artifact);
    }
    const std::optional<int8_t> towns = map::AnyPlayerTownCount(*ctx.raw, player);
    if (!towns) return std::nullopt;
    for (int32_t i = 0; i < *towns; ++i) {
        const std::optional<int8_t> t = map::AnyPlayerTownAt(*ctx.raw, player, i);
        if (!t || !g.IsTown(*t)) return std::nullopt;
        const int32_t gh = g.TownAt(*t).GarrisonHero();
        if (gh < 0) continue;
        if (!g.IsHero(gh)) return std::nullopt;
        n += CountWorn(g.HeroAt(gh), artifact);
    }
    return n;
}

// game::computeDailyGold GOG 0x4c7930 for a player outside the game's players (m_numPlayers 9 / 10 of a save: players
// 8 and 9, OORR-Q7-5): the mines and towns of that owner, numOfGivenArtifact and the heroes over the overlaid record;
// the inlined isHuman maps an index outside 0..7 to player 0; the handicap is setup byte +0x08 + player.
std::optional<int32_t> OverlaidDailyGold(int32_t player, bool withSilo, const EconomyContext& ctx) {
    const model::Game& g = ctx.game;
    if (!ctx.raw || g.PlayerCount() < 1) return std::nullopt;
    const map::GameMemory m(*ctx.raw);
    int32_t gold = 0;
    for (const model::Mine mine : g.Mines())
        if (mine.Owner() == player && mine.Type() == int32_t(Resource::Gold)) gold += 1000;
    for (const model::Town t : g.Towns()) {
        if (t.Owner() != player) continue;
        const std::optional<int32_t> income = GoldIncome(t, withSilo);
        if (!income) return std::nullopt;
        gold += int16_t(*income);
        if (t.GarrisonHero() >= 0) {
            if (!g.IsHero(t.GarrisonHero())) return std::nullopt;
            const std::optional<int32_t> h = GeneratedGold(g.HeroAt(t.GarrisonHero()), ctx);
            if (!h) return std::nullopt;
            gold += *h;
        }
    }
    const std::optional<int32_t> sack = OverlaidNumOfGivenArtifact(player, kSackOfGold, ctx),
                                 bag = OverlaidNumOfGivenArtifact(player, kBagOfGold, ctx),
                                 purse = OverlaidNumOfGivenArtifact(player, kPurseOfGold, ctx);
    if (!sack || !bag || !purse) return std::nullopt;
    gold += *sack * 1000 + *bag * 750 + *purse * 500;
    const int64_t record = map::GameMemory::PlayerOffset(player);
    const std::optional<int8_t> heroes = m.I8(record + map::player_field::kHeroCount);
    if (!heroes) return std::nullopt;
    for (int32_t i = 0; i < *heroes; ++i) {
        const std::optional<int32_t> id = m.I32(record + map::player_field::kHeroes + 4 * i);
        if (!id || !g.IsHero(*id)) return std::nullopt;  // -1: NULL
        const std::optional<int32_t> h = GeneratedGold(g.HeroAt(*id), ctx);
        if (!h) return std::nullopt;
        gold += *h;
    }
    if (!g.PlayerAt(0).IsHuman()) {
        if (g.Difficulty() == 0) gold = Ftol(double(gold) * kGoldEasy);
        if (g.Difficulty() == 3) gold = Ftol(double(gold) * kGoldHard);
        if (g.Difficulty() == 4) gold = Ftol(double(gold) * kGoldImpossible);
    }
    const std::optional<uint8_t> handicap = m.U8(map::game_offset::kSetup + 8 + player);
    if (!handicap) return std::nullopt;
    if (*handicap == 1) return Ftol(double(gold) * kGoldHandicap1);
    if (*handicap == 2) return Ftol(double(gold) * kGoldHandicap2);
    return gold;
}
}  // namespace

std::optional<int32_t> ComputeDailyGold(int32_t player, bool withSilo, const EconomyContext& ctx) {
    const model::Game& g = ctx.game;
    if (!g.IsPlayer(player)) return OverlaidDailyGold(player, withSilo, ctx);
    const model::Player p = g.PlayerAt(player);
    int32_t gold = 0;
    for (const model::Mine m : g.Mines())
        if (m.Owner() == player && m.Type() == int32_t(Resource::Gold)) gold += 1000;
    for (const model::Town t : g.Towns()) {
        if (t.Owner() != player) continue;
        const std::optional<int32_t> income = GoldIncome(t, withSilo);
        if (!income) return std::nullopt;
        gold += int16_t(*income);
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

namespace {
// playerData +0xf0 m_ai, +0x108 m_ai.m_turnProductionResource[7] (int32).
constexpr int64_t kProductionOffset = 0x108;
// calculateProduction's crystalDragonIncome[8] lives at [ebp-0x1c] (GOG 0x4b8c4d `mov byte ptr [ebp+eax-1Ch], 1`
// with the signed owner). Owners 8..19 write [ebp-0x14..-0x9]: [ebp-0x14] and [ebp-0xc] are never read, [ebp-0x10]
// (the silo loop's counter, and the last loop's) is written before each read - dead bytes. Owners 20..23 hit the town
// loop's index [ebp-8], 24..27 its offset [ebp-4], then the saved ebp and the return address; a negative owner (a
// hero's, -2..-128) the dword [ebp-0x20] and below: not modelled.
constexpr int32_t kDragonFlagDeadFirst = 8, kDragonFlagDeadLast = 19;
bool DragonFlagHarmless(int32_t owner) { return owner >= kDragonFlagDeadFirst && owner <= kDragonFlagDeadLast; }

// m_players[owner].m_ai.m_turnProductionResource[k] += v where owner or k is outside the model's rows (GF-GAME-10): the
// dword at game + 0x20ad0 + 0x168 * owner + 0x108 + 4 * k (the 32-bit address arithmetic: k * 4 wraps), through the
// game object's byte model (map::GameMemory: another player's record, the hero records after the eight players).
// false: that memory is not held (the step is refused).
bool AddOverlaidProduction(const EconomyContext& ctx, int32_t owner, int32_t k, int32_t v) {
    if (!ctx.raw) return false;
    map::GameMemory m(*ctx.raw);
    const int64_t off = map::GameMemory::PlayerOffset(owner) + kProductionOffset + int64_t(int32_t(uint32_t(k) * uint32_t(sizeof(int32_t))));
    const std::optional<int32_t> now = m.I32(off);
    if (!now || !m.Writable(off, sizeof(int32_t))) return false;
    return m.PutI32(off, int32_t(uint32_t(*now) + uint32_t(v)));
}

// production[k] += v of the player `owner`: the model's row for players 0..7 and k 0..6, else the overlaid dword.
bool AddProduction(const EconomyContext& ctx, int32_t owner, int32_t k, int32_t v) {
    const model::Game& g = ctx.game;
    if (g.IsPlayer(owner) && k >= 0 && k <= kLastResourceIndex) {
        g.PlayerAt(owner).AddIncome(Resource(k), v);
        return true;
    }
    return AddOverlaidProduction(ctx, owner, k, v);
}
}  // namespace

int CalculateProduction(EconomyContext& ctx) {
    const model::Game& g = ctx.game;
    for (const model::Player p : g.Players())
        if (!p.IsDead())
            for (int32_t k = 0; k < model::kClassicResourceCount; ++k) p.SetIncome(Resource(k), 0);
    for (const model::Mine m : g.Mines()) {
        const int32_t owner = m.Owner(), type = m.Type();
        if (owner < 0 || type >= kGoldIndex) continue;  // the gold mine (and the abandoned 7) count elsewhere
        // g_mineProduction[type] with the signed type byte: -128..-1 read the .data before the table (GF-GAME-10).
        int32_t amount;
        if (type >= 0) amount = kMineProduction[size_t(type)];
        else if (ctx.levels) amount = ctx.levels->mineProduction[size_t(type + game::kSignedByteWindowZero)];
        else return map::kNotReproduced;
        if (!AddProduction(ctx, owner, type, amount)) return map::kNotReproduced;
    }
    std::vector<uint8_t> dragons(size_t(g.PlayerCount()), 0);
    for (const model::Town t : g.Towns()) {
        const int32_t owner = t.Owner();
        if (owner < 0) continue;
        // An owner 8..127 (a hacked save): m_players[owner] unchecked - the production row and the gold read from the
        // overlaid record (GF-GAME-10).
        const bool overlaid = !g.IsPlayer(owner);
        if (t.Built(Building::ResourceSilo)) {
            // getSiloIncome of the signed type byte: 9..127 the .data after the rows (TH-Q1).
            const std::optional<std::array<int32_t, 7>> row = SiloIncomeRow(int8_t(t.Type()));
            if (!row) return map::kNotReproduced;
            for (int32_t k = 0; k < model::kClassicResourceCount; ++k)
                if (!AddProduction(ctx, owner, k, (*row)[size_t(k)])) return map::kNotReproduced;
        }
        int32_t crystal;
        // Inlined here: town::getArmy GOG 0x5c1460 (the garrison hero's army, else the town's).
        if (t.GarrisonHero() >= 0) {
            if (!g.IsHero(t.GarrisonHero())) return map::kNotReproduced;
            crystal = CreatureTotal(g.HeroAt(t.GarrisonHero()), kCrystalDragon);
        } else {
            crystal = CreatureTotal(t, kCrystalDragon);
        }
        if (crystal > 0) {
            if (!overlaid) dragons[size_t(owner)] = 1;
            else if (!DragonFlagHarmless(owner)) return map::kNotReproduced;
        }
        if (t.Type() == kRampart && g.DayOfWeek() == 1) {
            if (t.BuiltIncluded(Building::Treasury)) {
                int32_t gold;
                if (!overlaid) {
                    gold = g.PlayerAt(owner).Resource(Resource::Gold);
                } else {
                    if (!ctx.raw) return map::kNotReproduced;
                    const std::optional<int32_t> v = map::GameMemory(*ctx.raw).I32(
                        map::GameMemory::PlayerOffset(owner) + map::kRecordResources + int64_t(sizeof(int32_t)) * kGoldIndex);
                    if (!v) return map::kNotReproduced;
                    gold = *v;
                }
                if (!AddProduction(ctx, owner, kGoldIndex, gold / 10)) return map::kNotReproduced;
            }
            // The pond's count byte is tested and added unsigned (GOG 0x4b8cc2 `test al, al; jbe`, `and eax, 0xff`); its
            // resource is the town's int32 +0x38 unchecked: production[type] (GF-GAME-10).
            const uint8_t pond = uint8_t(t.MysticPondCount());
            if (t.BuiltIncluded(Building::MysticPond) && pond != 0 &&
                !AddProduction(ctx, owner, t.MysticPondType(), int32_t(pond)))
                return map::kNotReproduced;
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
        const int32_t owner = h.Owner();
        if (owner == -1) continue;
        if (CreatureTotal(h, kCrystalDragon) > 0) {
            if (g.IsPlayer(owner)) dragons[size_t(owner)] = 1;
            else if (!DragonFlagHarmless(owner)) return map::kNotReproduced;
        }
        if (size_t(i) >= ctx.specialties->size()) return map::kNotReproduced;
        const game::HeroSpecialty& sp = (*ctx.specialties)[size_t(i)];  // by hero slot, not by the hero's id
        if (sp.type == int32_t(model::SpecialtyKind::Resource) && sp.bonusId >= 0 && sp.bonusId <= 5 &&
            !AddProduction(ctx, owner, sp.bonusId, 1))
            return map::kNotReproduced;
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
        // g_productionHandicap[h] unchecked: a handicap outside 0..2 (a hacked save) reads the .data doubles around
        // the table (the exe's window in ctx.levels; refused without it).
        constexpr int32_t kWindowBias = game::kSignedByteWindow / 2;  // [handicap + 128]
        const size_t slot = size_t(h + kWindowBias);
        double loss;
        if (h >= 0 && size_t(h) < kHandicapLoss.size()) loss = kHandicapLoss[size_t(h)];
        else if (ctx.levels && slot < std::size(ctx.levels->productionHandicap)) loss = ctx.levels->productionHandicap[slot];
        else return map::kNotReproduced;
        for (int32_t k = 0; k < 6; ++k) {
            const double v = double(p.Income(Resource(k)));
            p.SetIncome(Resource(k), Ftol(v - v * loss));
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


}  // namespace h3::adv
