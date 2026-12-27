#include "h3/campaign/campaign_bonus.h"
#include "h3/map/player_record.h"

#include "h3/adv/ownership.h"
#include "h3/map/newmap_tail.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_skills.h"
#include "h3/game/spells.h"

namespace h3::campaign {

namespace {

// The hero bonuses' selector (Bonus::hero) besides a hero id.
constexpr int32_t kSelectStrongest = -3, kSelectFirst = -2, kSelectNone = -1;
constexpr int32_t kSpellScroll = content::Raw(content::ArtifactId::SpellScroll);
constexpr int32_t kFirstElemental = content::Raw(content::CreatureId::AirElemental);   // 112
constexpr int32_t kLastElemental = content::Raw(content::CreatureId::WaterElemental);  // 115
constexpr int32_t kRoeMap = 0;  // mapKind: Restoration of Erathia
constexpr int32_t kFirstUpgradedDwelling = content::Raw(content::BuildingId::Dwelling1Upgraded);  // 37
constexpr int32_t kDwellingUpgradeStep = kFirstUpgradedDwelling - content::Raw(content::BuildingId::Dwelling1);  // 7
constexpr int kPrimarySkillCap = 99;  // hero::getPrimarySkill caps each skill at 99
constexpr int kFirstMagicSkill = content::Raw(content::PrimarySkill::SpellPower);  // power, knowledge: at least 1
using R = content::Resource;
constexpr int32_t kWood = content::Raw(R::Wood), kMercury = content::Raw(R::Mercury), kOre = content::Raw(R::Ore),
                  kSulfur = content::Raw(R::Sulfur), kCrystal = content::Raw(R::Crystal), kGems = content::Raw(R::Gems),
                  kGold = content::Raw(R::Gold), kWoodAndOre = content::Raw(R::WoodAndOre),
                  kRareResources = content::Raw(R::AllSpecial);

// heroPower 0x483f50 on the model: getPrimarySkillTotal (each skill capped at 99; below 1: 0 for attack and defence,
// 1 for power and knowledge; the total in 16 bits) plus the secondary skill levels.
int32_t HeroPower(const game::HeroState& h) {
    int32_t skills = 0;
    for (int8_t s : h.secSkill) skills += s;
    return int32_t(game::PrimarySkillTotal(h)) + skills;
}

// armyGroup::add(type, count, -1): false when there is no slot.
bool ArmyAdd(int32_t* types, int32_t* counts, int32_t type, int32_t count) {
    return game::ArmyGroupAdd(types, counts, type, count);
}

// Inlined here: town::getArmy GOG 0x5c1460 (the garrison's arrays).
bool TownArmyAdd(game::TownState& t, int32_t type, int32_t count) {
    return ArmyAdd(t.garrisonTypes, t.garrisonCounts, type, count);
}

// hero::giveArtifact(art, 0, 0) (map::GiveArtifactToHero: for a player's hero a completed combination's part, or a
// combination artifact, sets the owner's combination bit; QR-Q8-6): kNotReproduced for the branches the model leaves
// out.
int Give(map::NewMapGame& g, game::HeroState& h, const game::HeroArtifact& art, const BonusContext& c) {
    const game::HeroWorld w = map::HeroWorldOf(g, c.rus);
    map::OwnedArtifactContext oc;
    oc.tables = c.tables;
    oc.world = &w;
    oc.players = &g.players;
    return map::GiveArtifactToHero(h, art, false, false, oc) != 0 ? kNotReproduced : 0;
}

}  // namespace

bool HeroArmyAdd(game::HeroState& h, int32_t type, int32_t count) {
    return ArmyAdd(h.armyTypes, h.armyCounts, type, count);
}

game::HeroState* CampaignBonusHero(map::NewMapGame& g, int32_t selector, int32_t player, bool& ok) {
    ok = true;
    if (player < 0 || player >= map::kPlayerCount) {
        ok = false;  // m_players[player] outside the array
        return nullptr;
    }
    const map::PlayerState& p = g.players[size_t(player)];
    auto hero = [&](int32_t id) -> game::HeroState* {
        if (id < 0 || size_t(id) >= g.heroes.size()) {
            ok = false;
            return nullptr;
        }
        return &g.heroes[size_t(id)];
    };
    switch (selector) {
    case kSelectStrongest: {
        game::HeroState* best = nullptr;
        for (int i = 0; i < p.heroCount; ++i) {
            // The list up to the count unchecked: a hacked count reads the record's next fields (player_record.h).
            const std::optional<int32_t> slot = map::PlayerHeroAt(p.heroes, player, i);
            if (!slot) {
                ok = false;
                return nullptr;
            }
            // The inlined getHero gives NULL for -1 only (another negative id indexes before the heroes: refused).
            const int32_t id = *slot;
            game::HeroState* candidate = id == -1 ? nullptr : hero(id);
            if (id != -1 && !candidate) return nullptr;
            // No best yet: the candidate becomes it without a comparison, NULL too (a -1 before any hero is passed
            // over: the next hero replaces it). With a best, heroPower (inlined in GOG, with its
            // hero::getPrimarySkillTotal GOG 0x4e5960) of a NULL candidate faults: refused.
            if (!best) {
                best = candidate;
                continue;
            }
            if (!candidate) {
                ok = false;
                return nullptr;
            }
            if (HeroPower(*best) < HeroPower(*candidate)) best = candidate;
        }
        return best;
    }
    case kSelectFirst:
        if (p.heroCount == 0 || p.heroes[0] == -1) return nullptr;
        return hero(p.heroes[0]);
    case kSelectNone:
        return nullptr;
    default: {
        game::HeroState* chosen = hero(selector);
        if (!chosen) return nullptr;
        return chosen->owner == player ? chosen : nullptr;
    }
    }
}

namespace {

// GF-CAMP-04: a spell or secondary skill byte outside the hero's arrays reaches the record's other fields and the
// neighbouring records (game::HeroRecordByte).
std::optional<uint8_t> ReadHeroByte(const map::NewMapGame& g, const game::HeroState& h, int64_t off) {
    return game::HeroRecordByte(g.heroes, h, off);
}
bool WriteHeroByte(map::NewMapGame& g, const game::HeroState& h, int64_t off, uint8_t v) {
    return game::SetHeroRecordByte(g.heroes, h, off, v);
}
constexpr int64_t kSkillLevels = 0xc9, kSkillOrder = 0xe5, kSkillCount = 0x101, kSpellsLearned = 0x3ea,
                  kSpellsAvailable = 0x430;
constexpr int kCountBytes = int(sizeof(int32_t)), kByteBits = 8;
constexpr int8_t kTopSkillLevel = 3;  // expert

// TCampaignSecondarySkillBonus::apply with the skill outside 0..27 on the record's bytes: getSecondarySkill, then
// hero::giveSS (m_skillLevel[w], m_skillOrder[w] = m_skillCount + 1, m_skillCount++, the level capped at
// 3) or the level written, each read and write in the original's order (the arrays may overlap the count).
int ApplyOddSecondarySkill(map::NewMapGame& g, game::HeroState& h, int32_t skill, int32_t level) {
    const std::optional<uint8_t> cur = ReadHeroByte(g, h, kSkillLevels + skill);
    if (!cur) return kNotReproduced;
    if (int8_t(*cur) > level) return 0;
    if (int8_t(*cur) != 0) return WriteHeroByte(g, h, kSkillLevels + skill, uint8_t(level)) ? 0 : kNotReproduced;
    const auto count = [&]() -> std::optional<int32_t> {
        uint32_t v = 0;
        for (int k = 0; k < kCountBytes; ++k) {
            const std::optional<uint8_t> b = ReadHeroByte(g, h, kSkillCount + k);
            if (!b) return std::nullopt;
            v |= uint32_t(*b) << (kByteBits * k);
        }
        return int32_t(v);
    };
    const std::optional<int32_t> n = count();
    if (!n) return kNotReproduced;
    if (*n < game::kMaxSecondarySkills) {
        if (!WriteHeroByte(g, h, kSkillLevels + skill, uint8_t(level))) return kNotReproduced;
        const std::optional<int32_t> n1 = count();
        if (!n1 || !WriteHeroByte(g, h, kSkillOrder + skill, uint8_t(*n1 + 1))) return kNotReproduced;
        const std::optional<int32_t> n2 = count();
        if (!n2) return kNotReproduced;
        for (int k = 0; k < kCountBytes; ++k)
            if (!WriteHeroByte(g, h, kSkillCount + k, uint8_t(uint32_t(*n2 + 1) >> (kByteBits * k)))) return kNotReproduced;
    }
    const std::optional<uint8_t> now = ReadHeroByte(g, h, kSkillLevels + skill);
    if (!now) return kNotReproduced;
    if (int8_t(*now) > kTopSkillLevel && !WriteHeroByte(g, h, kSkillLevels + skill, kTopSkillLevel)) return kNotReproduced;
    return 0;
}

// TCampaignSpellBonus::apply GOG 0x4840a0: the chosen hero learns the spell (hero::addSpell).
int ApplySpellBonus(map::NewMapGame& g, const Bonus& b, int32_t player, const BonusContext& c) {
    if (!c.tables || player < 0 || player >= map::kPlayerCount) return kNotReproduced;
    bool ok = true;
    game::HeroState* h = CampaignBonusHero(g, b.hero, player, ok);
    if (!ok) return kNotReproduced;
    if (!h) return 0;
    if (b.value < 0 || b.value >= game::kHeroSpellCount)  // hero::addSpell writes both arrays unchecked (GF-CAMP-04)
        return WriteHeroByte(g, *h, kSpellsLearned + b.value, 1) && WriteHeroByte(g, *h, kSpellsAvailable + b.value, 1)
                   ? 0
                   : kNotReproduced;
    game::AddSpell(*h, b.value);
    return 0;
}

// TCampaignSpellScrollBonus::apply GOG 0x4842d0: a scroll of the spell given to the chosen hero (giveArtifact).
int ApplySpellScrollBonus(map::NewMapGame& g, const Bonus& b, int32_t player, const BonusContext& c) {
    if (!c.tables || player < 0 || player >= map::kPlayerCount) return kNotReproduced;
    bool ok = true;
    game::HeroState* h = CampaignBonusHero(g, b.hero, player, ok);
    if (!ok) return kNotReproduced;
    if (!h) return 0;
    game::HeroArtifact scroll;
    scroll.id = kSpellScroll;
    scroll.extra = b.value;
    return Give(g, *h, scroll, c);
}

// TCampaignCreatureBonus::apply GOG 0x484310: in the two town scenarios the first town of the creature's
// faction gets them; else the chosen hero, then any hero of the player, then any town (the first with a slot).
int ApplyCreatureBonus(map::NewMapGame& g, const Bonus& b, int32_t player, const BonusContext& c) {
    if (!c.tables || player < 0 || player >= map::kPlayerCount) return kNotReproduced;
    map::PlayerState& p = g.players[size_t(player)];
    const map::PlayerTowns& towns = g.playerTowns[size_t(player)];
    // The town list up to the count unchecked: a hacked count reads the record's next fields (player_record.h);
    // unknown memory gives nullptr (refused like a bad id).
    auto town = [&](int i) -> game::TownState* {
        const std::optional<int8_t> slot = map::PlayerTownAt(towns.towns, player, i);
        if (!slot) return nullptr;
        const int8_t id = *slot;
        if (id < 0 || size_t(id) >= g.towns.size()) return nullptr;
        return &g.towns[size_t(id)];
    };
    bool ok = true;
    const bool townScenario =
        (c.currentCampaign == 1 && c.currentMap == 0) || (c.currentCampaign == 3 && c.currentMap == 1);
    if (townScenario) {
        // game::getAlignment: RoE has no base elementals' town; else the creature's town, akCreatureTypeTraits[type]
        // read unchecked (the bonus's creature is a signed short): past the table the exe's row (game::CreatureRowI32;
        // unknown memory refused).
        int32_t faction = -1;
        if (!(g.mapKind == kRoeMap && b.value >= kFirstElemental && b.value <= kLastElemental)) {
            if (b.value >= 0 && size_t(b.value) < c.tables->creatures->size()) {
                faction = (*c.tables->creatures)[size_t(b.value)].town;
            } else {
                const std::optional<int32_t> rowTown = game::CreatureRowI32(*c.tables, b.value, 0);
                if (!rowTown) return kNotReproduced;
                faction = *rowTown;
            }
        }
        for (int i = 0; i < towns.count; ++i) {
            game::TownState* t = town(i);
            if (!t) return kNotReproduced;
            if (t->type == faction) {
                TownArmyAdd(*t, b.value, b.amount);
                return 0;
            }
        }
    }
    game::HeroState* h = CampaignBonusHero(g, b.hero, player, ok);
    if (!ok) return kNotReproduced;
    if (!h) return 0;
    if (HeroArmyAdd(*h, b.value, b.amount)) return 0;
    for (int i = 0; i < p.heroCount; ++i) {
        const std::optional<int32_t> slot = map::PlayerHeroAt(p.heroes, player, i);  // unchecked: player_record.h
        if (!slot) return kNotReproduced;
        const int32_t id = *slot;
        if (id < 0 || size_t(id) >= g.heroes.size()) return kNotReproduced;
        if (HeroArmyAdd(g.heroes[size_t(id)], b.value, b.amount)) return 0;
    }
    for (int i = 0; i < towns.count; ++i) {
        game::TownState* t = town(i);
        if (!t) return kNotReproduced;
        if (TownArmyAdd(*t, b.value, b.amount)) return 0;
    }
    return 0;
}

// TCampaignBuildingBonus::apply GOG 0x484650: every town (the every-town scenario's building 0), else the slot's
// main town or the first town; an upgrade builds its base building first.
int ApplyBuildingBonus(map::NewMapGame& g, const Bonus& b, int32_t player, const BonusContext& c) {
    if (!c.tables || player < 0 || player >= map::kPlayerCount) return kNotReproduced;
    [[maybe_unused]] map::PlayerState& p = g.players[size_t(player)];
    const map::PlayerTowns& towns = g.playerTowns[size_t(player)];
    if (towns.count == 0) return 0;
    if (!c.buildBuilding) return kNotReproduced;
    if (c.currentCampaign == 1 && c.currentMap == 3 && b.value == 0) {
        // The list up to the count unchecked (player_record.h); the refusal before the first building.
        if (!map::PlayerTownsReadable(player, towns.count)) return kNotReproduced;
        for (int i = 0; i < towns.count; ++i) {
            const int8_t id = *map::PlayerTownAt(towns.towns, player, i);
            if (id < 0 || size_t(id) >= g.towns.size()) return kNotReproduced;
            if (c.buildBuilding(id, b.value) != 0) return kNotReproduced;
        }
        return 0;
    }
    // The slot's main town (map header slot +0x0c, its castle a type_point at +0x14: signed bit fields x 10 bits of
    // the first short, y the low 10 and z the next 4 bits of the second), else the first town.
    int32_t target = -1;
    const size_t slot = map::kSlotOffset + map::kSlotSize * size_t(player);
    const map::MapHeader& header = g.map.header;
    if (header.U8(slot + 0x0c)) {
        const uint16_t a = header.U16(slot + 0x14), b16 = header.U16(slot + 0x16);
        const int32_t x = int32_t(int16_t(uint16_t(a << 6))) >> 6;
        const int32_t y = int32_t(int16_t(uint16_t(b16 << 6))) >> 6;
        const int32_t z = int32_t(int16_t(uint16_t(b16 << 2))) >> 12;
        const int32_t id = adv::TownIdAt(g, x, y, z);
        if (id >= 0) target = id;
    }
    if (target < 0) target = towns.towns[0];
    if (target < 0 || size_t(target) >= g.towns.size()) return kNotReproduced;
    if (b.value >= kFirstUpgradedDwelling && c.buildBuilding(target, b.value - kDwellingUpgradeStep) != 0)
        return kNotReproduced;
    return c.buildBuilding(target, b.value) != 0 ? kNotReproduced : 0;
}

// TCampaignArtifactBonus::apply GOG 0x484860: the artifact given to the chosen hero (giveArtifact).
int ApplyArtifactBonus(map::NewMapGame& g, const Bonus& b, int32_t player, const BonusContext& c) {
    if (!c.tables || player < 0 || player >= map::kPlayerCount) return kNotReproduced;
    bool ok = true;
    game::HeroState* h = CampaignBonusHero(g, b.hero, player, ok);
    if (!ok) return kNotReproduced;
    if (!h) return 0;
    // giveArtifact over an id outside the artifact table (the bonus's short: -1, 144..32767, negative) reads
    // g_artifactTraits and the combination tables past their ends: not modelled (game::GiveArtifact indexes the
    // table).
    if (b.value < 0 || size_t(b.value) >= c.tables->artifacts->size()) return kNotReproduced;
    game::HeroArtifact art;
    art.id = b.value;
    art.extra = -1;
    return Give(g, *h, art, c);
}

// TCampaignPrimarySkillBonus::apply GOG 0x484b90: each delta added to the clamped current skill.
int ApplyPrimarySkillBonus(map::NewMapGame& g, const Bonus& b, int32_t player, const BonusContext& c) {
    if (!c.tables || player < 0 || player >= map::kPlayerCount) return kNotReproduced;
    bool ok = true;
    game::HeroState* h = CampaignBonusHero(g, b.hero, player, ok);
    if (!ok) return kNotReproduced;
    if (!h) return 0;
    for (int i = 0; i < game::kPrimarySkillCount; ++i) {
        const int8_t v = h->primarySkill[i];
        const int32_t current =
            v > kPrimarySkillCap ? kPrimarySkillCap : v > 0 ? v : (i >= kFirstMagicSkill ? 1 : 0);  // hero::getPrimarySkill
        h->primarySkill[i] = int8_t(current + b.skills[size_t(i)]);
    }
    return 0;
}

// TCampaignSecondarySkillBonus::apply GOG 0x484ca0: learned (giveSS) or raised to the level unless the
// hero knows it better.
int ApplySecondarySkillBonus(map::NewMapGame& g, const Bonus& b, int32_t player, const BonusContext& c) {
    if (!c.tables || player < 0 || player >= map::kPlayerCount) return kNotReproduced;
    bool ok = true;
    game::HeroState* h = CampaignBonusHero(g, b.hero, player, ok);
    if (!ok) return kNotReproduced;
    if (!h) return 0;
    if (b.value < 0 || b.value >= game::kSecondarySkillCount) return ApplyOddSecondarySkill(g, *h, b.value, b.amount);
    if (h->secSkill[b.value] > b.amount) return 0;
    if (h->secSkill[b.value] == 0)
        game::LearnSecondarySkill(*h, b.value, b.amount);
    else
        h->secSkill[b.value] = int8_t(b.amount);
    return 0;
}

// TCampaignResourceBonus::apply GOG 0x484e20: the amount to one resource, to wood and ore (-3) or to the four rare ones
// (-2); -1 and the other values nothing.
int ApplyResourceBonus(map::NewMapGame& g, const Bonus& b, int32_t player, const BonusContext& c) {
    if (!c.tables || player < 0 || player >= map::kPlayerCount) return kNotReproduced;
    map::PlayerState& p = g.players[size_t(player)];
    switch (b.value) {
    case kWood: case kMercury: case kOre: case kSulfur: case kCrystal: case kGems: case kGold:
        p.resources[size_t(b.value)] += b.amount;
        break;
    case kWoodAndOre:
        p.resources[kWood] += b.amount;
        p.resources[kOre] += b.amount;
        break;
    case kRareResources:
        for (int r : {kMercury, kSulfur, kCrystal, kGems}) p.resources[size_t(r)] += b.amount;
        break;
    default:
        break;
    }
    return 0;
}

}  // namespace

// The chosen bonus's apply (a virtual call of TCampaignStartBonusOption::apply).
int ApplyBonus(map::NewMapGame& g, const Bonus& b, int32_t player, const BonusContext& c) {
    switch (b.type) {
    case kBonusSpell: return ApplySpellBonus(g, b, player, c);
    case kBonusSpellScroll: return ApplySpellScrollBonus(g, b, player, c);
    case kBonusCreature: return ApplyCreatureBonus(g, b, player, c);
    case kBonusBuilding: return ApplyBuildingBonus(g, b, player, c);
    case kBonusArtifact: return ApplyArtifactBonus(g, b, player, c);
    case kBonusPrimarySkill: return ApplyPrimarySkillBonus(g, b, player, c);
    case kBonusSecondarySkill: return ApplySecondarySkillBonus(g, b, player, c);
    case kBonusResource: return ApplyResourceBonus(g, b, player, c);
    default: return kNotReproduced;
    }
}

int ApplyStartOption(map::NewMapGame& g, const StartOption& o, int32_t briefingChoice, const BonusContext& c) {
    if (o.type != 1) return 0;  // the crossover and hero options' apply does nothing
    const uint32_t chosen = uint32_t(briefingChoice);
    if (chosen >= o.bonuses.size()) return 0;
    return ApplyBonus(g, o.bonuses[chosen], o.player, c);
}

}  // namespace h3::campaign
