#include "h3/adv/ai_event.h"
#include "h3/map/player_record.h"

#include <algorithm>
#include <cmath>

#include "h3/adv/ai_creatures.h"
#include "h3/adv/economy.h"
#include "h3/adv/new_week.h"
#include "h3/adv/pathfinder.h"
#include "h3/adv/terrain_cost.h"
#include "h3/combat/ai_values.h"
#include "h3/combat/battle_end.h"
#include "h3/mod/options.h"
#include "h3/core/crt.h"
#include "h3/game/hero_skills.h"

namespace h3::adv {

namespace {

using combat::AiArmy;
using combat::CombatContext;
using game::HeroState;
using game::TownState;

// Object types (the dispatch's cases).
enum : int32_t {
    kArena = 4, kArtifact = 5, kPandorasBox = 6, kBlackMarket = 7, kBorderTent = 10, kBuoy = 11, kCampfire = 12,
    kCloverField = 14, kCreatureBank = 16, kDwelling = 17, kDwellingMulti = 20, kDeadGuy = 22, kMarlettoTower = 23,
    kDerelictShip = 24, kDragonUtopia = 25, kFaerieRing = 28, kFlotsam = 29, kFountainOfFortune = 30,
    kFountainOfYouth = 31, kGardenOfRevelation = 32, kGarrison = 33, kHero = 34, kHillFort = 35, kHutOfMagi = 37,
    kIdolOfFortune = 38, kLeanTo = 39, kLibrary = 41, kLighthouse = 42, kSchoolOfMagic = 47, kMagicSpring = 48,
    kMagicWell = 49, kMercenaryCamp = 51, kMermaid = 52, kMine = 53, kMonster = 54, kMysticalGarden = 55, kOasis = 56,
    kObelisk = 57, kObservatory = 58, kPillarOfFire = 60, kStarAxis = 61, kPrison = 62, kPyramid = 63,
    kRallyFlag = 64, kRefugeeCamp = 78, kResource = 79, kScholar = 81, kSeaChest = 82, kSeerHut = 83, kCrypt = 84,
    kShipwreck = 85, kShipwreckSurvivor = 86, kShipyard = 87, kShrine1 = 88, kShrine2 = 89, kShrine3 = 90,
    kSirens = 92, kSpellScroll = 93, kStables = 94, kTemple = 96, kTown = 98, kLearningStone = 100,
    kTreasureChest = 101, kTreeOfKnowledge = 102, kUniversity = 104, kWagon = 105, kWarMachineFactory = 106,
    kSchoolOfWar = 107, kWarriorsTomb = 108, kWaterWheel = 109, kWateringHole = 110, kWindmill = 112,
    kWitchHut = 113,
};

constexpr int kWood = 0, kGems = 5, kGold = 6;
constexpr int kLeadership = 6, kWisdom = 7, kDiplomacy = 4;
constexpr uint32_t kUndeadFlag = 0x40000;
constexpr int32_t kHopeless = -500000000;    // aiValueOfCombat's "lost" values are at most this
constexpr int32_t kVictoryBonus = 5000000;
constexpr int kBackpackCapacity = 64;
constexpr int32_t kAngelicAlliance = 0x81;

// The exe's constants these functions read (checked by the diff test against the image).
constexpr double kGardenGold = 500.0, kGardenGems = 5.0, kGardenDivisor = 2.0;  // 0x63ac30, 0x63ac48, 0x63ac40
constexpr double kFlotsamGold = 175.0;                                           // 0x640598 (wood: 0x63ac48)
constexpr double kThousand = 1000.0;                                             // 0x640590
constexpr double kDeadGuyGold = 200.0;                                           // 0x6405a0
constexpr float kFifth = 5.0f;                                                   // 0x6405a8
constexpr double kPrisonGold = 2500.0;                                           // 0x6405b0
constexpr double kSeaChestGold = 1200.0;                                         // 0x6405b8
constexpr float kSeaChestDivisor = 10.0f;                                        // 0x6405c0
constexpr float kTreasureDivisor = 20.0f;                                        // 0x6405c4
constexpr float kTreasureExperience[3] = {160.0f, 320.0f, 465.0f};               // 0x6405f0, 0x6405e0, 0x6405d0
constexpr double kTreasureGold[3] = {320.0, 480.0, 620.0};                       // 0x6405e8, 0x6405d8, 0x6405c8
constexpr double kTreeGold = 2000.0, kTreeGems = 10.0, kTreeDivisor = 3.0;       // 0x6405f8, 0x63b690, 0x63ac28
constexpr float kTrainingExperience = 1000.0f;                                   // 0x63e4f0
constexpr double kStablesUpgrade = 1.2;                                          // 0x63ac20
constexpr float kOne = 1.0f;                                                     // 0x63b6e0
// g_artifactPurchaseEfficency 0x678370 by the number of marketplaces, and getMarketValue 0x5ecd10's word table
// 0x68c482 (wood .. gems).
constexpr std::array<float, 11> kArtifactPurchaseEfficiency = {0.0f,  0.2f, 0.25f, 0.3f, 0.35f, 0.4f,
                                                               0.45f, 0.5f, 0.55f, 0.6f, 0.6f};
constexpr std::array<int32_t, 6> kMarketValue = {250, 500, 250, 500, 500, 500};
// siegeArtifactToCreature 0x550360: the catapult, ballista, ammo cart and first aid tent (artifacts 3..6).
constexpr int32_t kSiegeCreature[4] = {0x91, 0x92, 0x94, 0x93};

uint32_t U(int32_t v) { return uint32_t(v); }
int32_t Mul(int32_t a, int32_t b) { return int32_t(U(a) * U(b)); }
int32_t Add(int32_t a, int32_t b) { return int32_t(U(a) + U(b)); }
int32_t Sub(int32_t a, int32_t b) { return int32_t(U(a) - U(b)); }
int32_t Div(int32_t a, int32_t d) { return int32_t(int64_t(a) / d); }
// x << n with the shift count masked as the CPU does.
uint32_t Bit(int32_t n) { return 1u << (U(n) & 31); }
// A 32-bit int loaded into an x87 register through a float store (FILD, FSTP float, FLD float).
double F(int32_t v) { return double(float(v)); }

// The cell's signed field of `bits` bits at `shift`.
int32_t Field(uint32_t setup, int shift, int bits) { return int32_t(setup << (32 - shift - bits)) >> (32 - bits); }

const AiEventWorld::Player& Current(const AiEventWorld& w) { return w.players[size_t(w.currentPlayer)]; }

struct Eval {
    const HeroState& h;
    const AiEventWorld& w;
    const CombatContext& c;
    uint32_t point;
    const map::MapCell& cell;
    uint32_t setup;

    const combat::CreatureStats* Creature(int32_t type) const {
        if (type < 0 || size_t(type) >= c.creatures->size()) return nullptr;
        return &(*c.creatures)[size_t(type)];
    }
    // armyGroup::getAIValue GOG 0x44ac80 (wrapping).
    std::optional<int32_t> ArmyValue(const int32_t* types, const int32_t* counts) const {
        int32_t v = 0;
        for (int i = 0; i < 7; ++i) {
            if (types[i] == -1) continue;
            const combat::CreatureStats* cr = Creature(types[i]);
            if (!cr) return std::nullopt;
            v = Add(v, Mul(cr->aiValue, counts[i]));
        }
        return v;
    }
    std::optional<int32_t> HeroArmy(const HeroState& x) const { return ArmyValue(x.armyTypes, x.armyCounts); }
    // armyGroup::hasAllUndead GOG 0x44ab20.
    std::optional<bool> AllUndead(const HeroState& x) const {
        for (int i = 0; i < 7; ++i) {
            if (x.armyTypes[i] == -1) continue;
            const combat::CreatureStats* cr = Creature(x.armyTypes[i]);
            if (!cr) return std::nullopt;
            if (!(cr->flags & kUndeadFlag)) return false;
        }
        return true;
    }
    // hero::getPrimarySkillTotal (a short).
    static int16_t PrimaryTotal(const HeroState& x) { return game::PrimarySkillTotal(x); }
    // hero::getExperienceIncrement GOG 0x4da420 (level): getExperience(level + 1) - getExperience(level).
    std::optional<int32_t> Increment(int32_t level) const {
        const std::optional<int32_t> next = game::ExperienceForLevel(level + 1, *w.levels);
        const std::optional<int32_t> now = game::ExperienceForLevel(level, *w.levels);
        if (!next || !now) return std::nullopt;
        return Sub(*next, *now);
    }
    // _ftol((float)getExperienceIncrement(level) * turnExperienceToRvRatio).
    std::optional<int32_t> LevelValue(int32_t multiplier = 1) const {
        const std::optional<int32_t> inc = Increment(h.level);
        if (!inc) return std::nullopt;
        return Ftol(F(Mul(*inc, multiplier)) * double(h.aiExperienceEffectiveness));
    }
    std::optional<int32_t> Luck(const HeroState& x) const {
        return combat::HeroLuckBonus(x, nullptr, false, true, c, *w.artifacts->towns);
    }
    std::optional<int32_t> Morale(const HeroState& x) const {
        return combat::HeroMoraleBonus(x, nullptr, false, true, c, *w.artifacts->towns);
    }
    // ((total + 40) * army value) / 40, as moraleIncreaseValue and luckIncreaseValue weigh a change.
    std::optional<int32_t> Weight(const HeroState& x) const {
        const std::optional<int32_t> army = HeroArmy(x);
        if (!army) return std::nullopt;
        return Div(Mul(int32_t(PrimaryTotal(x)) + 40, *army), 40);
    }
    // hero::moraleIncreaseValue GOG 0x527cf0 (value).
    std::optional<int32_t> MoraleIncrease(int32_t value) const {
        const std::optional<bool> undead = AllUndead(h);
        if (!undead) return std::nullopt;
        if (*undead) return 0;
        const std::optional<int32_t> morale = Morale(h);
        if (!morale) return std::nullopt;
        const double v = combat::AiValueOfMorale(*morale, value);
        const std::optional<int32_t> weight = Weight(h);
        if (!weight) return std::nullopt;
        return Ftol(double(*weight) * v);
    }
    // hero::luckIncreaseValue GOG 0x527d80 (value): past +3 the luck becomes 3 - luck (0 for a value of 0 or less).
    std::optional<int32_t> LuckIncrease(int32_t value) const {
        std::optional<int32_t> luck = Luck(h);
        if (!luck) return std::nullopt;
        int32_t l = *luck;
        if (l + value > 3) {
            l = 3 - l;
            if (value <= 0) return 0;
        }
        const double v = combat::AiValueOfLuck(l, value);
        const std::optional<int32_t> weight = Weight(h);
        if (!weight) return std::nullopt;
        return Ftol(double(*weight) * v);
    }
    // hero::getPlayer GOG 0x4e56b0: NULL for an owner below 0 (the caller then reads through it: not reproduced).
    const AiEventWorld::Player* PlayerOf(const HeroState& x) const {
        if (x.owner < 0 || x.owner > 7) return nullptr;
        return &w.players[size_t(x.owner)];
    }
    const AiEventWorld::Player& Current() const { return w.players[size_t(w.currentPlayer)]; }
    // ExtraInfoUnion::playerKnowsCell GOG 0x529690 (player): a player 0..7 whose bit is in bits 5..12.
    bool Knows(int16_t player) const { return player >= 0 && player < 8 && (((setup >> 5) & Bit(player)) & 0xff) != 0; }
    // game::onSameTeam GOG 0x5296d0.
    bool SameTeam(int32_t a, int32_t b) const {
        if (a < 0 || b < 0) return false;
        if (a > 7 || b > 7) return false;  // teams past the array: callers refuse first
        return w.teams[size_t(a)] == w.teams[size_t(b)];
    }
    // hero::isWieldingArtifact GOG 0x4d91f0 (0): the spellbook slot holds artifact 0.
    static bool Spellbook(const HeroState& x) { return x.bodyArtifacts[17].id == 0; }
    // hero::getNumberInBackpack GOG 0x4d90c0 (true).
    static int32_t Backpack(const HeroState& x) { return int8_t(x.backpackCount); }
    // aiValueOfCombat(hero, defender, army, town, cell) on this cell.
    std::optional<int32_t> Combat(const HeroState* defender, const AiArmy& army, const combat::AiTown* town) const {
        std::vector<HeroUnder> under(w.heroes->size());
        for (size_t i = 0; i < under.size(); ++i) {
            const HeroState& x = (*w.heroes)[i];
            under[i] = {x.isVisible, x.objectTypeUnder, x.objectBelowFlag};
        }
        const std::optional<int32_t> special = SpecialTerrain(cell, *w.objects, under);
        if (!special) return std::nullopt;
        return combat::AiValueOfCombat(&h, defender, army, town, special, *w.combat, c);
    }
    std::optional<int32_t> Combat(const map::Army& a) const {
        AiArmy army;
        for (int i = 0; i < 7; ++i) {
            army.types[size_t(i)] = a.types[i];
            army.counts[size_t(i)] = a.counts[i];
        }
        return Combat(nullptr, army, nullptr);
    }
    // armyGroup(type, count): the count spread over the seven slots (count / (7 - i) each).
    static AiArmy Split(int32_t type, int32_t count) {
        AiArmy a;
        for (int i = 0; i < 7 && count > 0; ++i) {
            const int32_t n = count / (7 - i);
            a.types[size_t(i)] = type;
            a.counts[size_t(i)] = n;
            count -= n;
        }
        return a;
    }
    static bool HasCreatures(const map::Army& a) {
        for (const int32_t t : a.types)
            if (t != -1) return true;
        return false;
    }
    static int32_t NumArmies(const map::Army& a) {
        int32_t n = 0;
        for (const int32_t t : a.types) n += t != -1;
        return n;
    }

    std::optional<int32_t> ArtifactForPlayer(int32_t artifact, int32_t player) const {
        return AiValueOfArtifactForPlayer({artifact, -1}, player, *w.artifacts);
    }
    std::optional<int32_t> SpellValue(int32_t spell) const { return AiSpellValue(h, spell, *w.artifacts); }

    // valueOfLearning GOG 0x5298d0 (hero, spell).
    std::optional<int32_t> Learning(int32_t spell) const {
        if (spell < 0 || size_t(spell) >= c.spells->size() || spell >= game::kHeroSpellCount) return std::nullopt;
        if ((*c.spells)[size_t(spell)].level > h.secSkill[kWisdom] + 2) return 0;
        if (h.learnedSpells[spell] != 0) return 0;
        if (!Spellbook(h)) return 0;
        return SpellValue(spell);
    }

    // hero::valueOfSpell GOG 0x527aa0 (spell): the seer's spell reward, valueOfLearning's wrapper.
    std::optional<int32_t> ValueOfSpell(int32_t spell) const {
        // Inlined here in GOG: valueOfLearning GOG 0x5298d0 with its aiGetSpellValue GOG 0x527640 (Learning, SpellValue).
        return Learning(spell);
    }

    // netValueOfArtifact GOG 0x529810 (hero, value, goldCost, resourceCost, resource).
    std::optional<int32_t> NetArtifact(int32_t value, int32_t goldCost, int32_t resourceCost, int32_t resource) const {
        const AiEventWorld::Player* p = PlayerOf(h);
        if (!p) return std::nullopt;
        if (p->resources[kGold] < goldCost) return 0;
        if (resource < 0 || resource > 6) return std::nullopt;
        if (p->resources[size_t(resource)] < resourceCost) return 0;
        return Ftol(double(value) - double(goldCost) * p->resourceValue[kGold] -
                    double(resourceCost) * p->resourceValue[size_t(resource)]);
    }

    // The custom item's value, GOG 0x529890 (hero, cell, itemValue): a customized cell's guards (advManager::getTreasureData)
    // fought for the item when the map set custom guardians (homm3-decomp's valueOfCustomItem).
    std::optional<int32_t> CustomItem(int32_t itemValue) const {
        const map::Treasure* t = TreasureOf();
        if (!t) return std::nullopt;
        if (!t->hasGuards) return itemValue;
        const std::optional<int32_t> fight = Combat(t->guards);
        if (!fight) return std::nullopt;
        return Add(*fight, itemValue);
    }

    // The treasure data of a customized cell: (setup >> 19) & 0xfff.
    const map::Treasure* TreasureOf() const {
        const size_t i = (setup >> 19) & 0xfff;
        if (i >= w.objects->treasures.size()) return nullptr;
        return &w.objects->treasures[i];
    }

    std::optional<int32_t> MapArtifact() const {
        if (Backpack(h) >= kBackpackCapacity) return 0;
        std::optional<int32_t> v = ArtifactForPlayer(cell.objectSubtype, h.owner);
        if (!v) return std::nullopt;
        int32_t value = *v < 10 ? 10 : *v;
        if (int32_t(setup) < 0) return CustomItem(value);  // customized
        const int32_t price = Field(setup, 0, 4);
        if (price == 6) {  // defended
            const std::optional<int32_t> fight = Combat(nullptr, Split(Field(setup, 4, 9), int32_t((setup >> 17) & 0x3fff)), nullptr);
            if (!fight) return std::nullopt;
            return Add(*fight, value);
        }
        switch (price) {
        case 0: return value;
        case 1: return NetArtifact(value, 2000, 0, kWood);
        case 2: return h.secSkill[kWisdom] > 0 ? value : 0;
        case 3: return h.secSkill[kLeadership] > 0 ? value : 0;
        case 4: return NetArtifact(value, 2500, 3, Field(setup, 13, 4));
        case 5: return NetArtifact(value, 3000, 5, Field(setup, 13, 4));
        default: return 0;
        }
    }

    std::optional<int32_t> BlackBox() const {
        const size_t i = setup & 0x3ff;
        if (i >= w.objects->blackBoxes.size()) return std::nullopt;
        const map::BlackBox& b = w.objects->blackBoxes[i];
        int32_t value = 0;
        if (b.treasure.hasGuards) {
            const std::optional<int32_t> fight = Combat(b.treasure.guards);
            if (!fight) return std::nullopt;
            value = *fight;
        }
        if (b.experience > 0) value = Ftol(F(b.experience) * double(h.aiExperienceEffectiveness) + F(value));
        if (h.owner < 0 || h.owner > 7) return std::nullopt;
        AiPlayer ap;
        ap.resourceValue = w.players[size_t(h.owner)].resourceValue;
        value = Add(value, AiResourceCost(ap, b.resources));
        const std::optional<int32_t> inc = Increment(h.level);
        if (!inc) return std::nullopt;
        const int32_t primary = Ftol(F(*inc) * double(h.aiExperienceEffectiveness));
        for (int k = 0; k < 4; ++k)
            if (int8_t(b.primary[k]) > 0) value = Add(value, Mul(int8_t(b.primary[k]), primary));
        for (const auto& s : b.skills) {
            if (s.first < 0 || s.first >= game::kSecondarySkillCount) return std::nullopt;
            const int8_t now = h.secSkill[s.first];
            if (now == 0) {
                if (h.secSkillCount < 8) value = Add(value, Mul(s.second, primary));
            } else if (now > 0 && now < s.second) {
                value = Add(value, Mul(s.second - now, primary));
            }
        }
        value = Ftol(double(float(int64_t(b.artifacts.size()))) * double(Current().turnValueOfAvgArtifact) + F(value));
        if (Spellbook(h))
            for (const int32_t spell : b.spells) {
                const std::optional<int32_t> l = Learning(spell);
                if (!l) return std::nullopt;
                value = Add(value, *l);
            }
        for (int k = 0; k < 7; ++k) {
            const int32_t type = b.creatures.types[k];
            if (type == -1) continue;
            bool join = false;  // armyGroup::canJoin
            for (const int32_t t : h.armyTypes) join = join || t == type || t == -1;
            if (!join) continue;
            const combat::CreatureStats* cr = Creature(type);
            if (!cr) return std::nullopt;
            value = Add(value, Mul(cr->aiValue, b.creatures.counts[k]));
        }
        return value;
    }

    // getArtifactPurchasePrice(artifact, markets, &resource) 0x524550.
    std::optional<int32_t> PurchasePrice(int32_t artifact, int32_t markets, int32_t& resource) const;

    std::optional<int32_t> BlackMarket() const {
        if (Backpack(h) == kBackpackCapacity) return 0;
        if (setup >= w.lists->blackMarkets.size()) return std::nullopt;
        const map::BlackMarket& m = w.lists->blackMarkets[setup];
        int32_t value = 0;
        for (const int32_t a : m.artifacts) {
            if (a == -1) continue;
            int32_t resource = kGold;
            const std::optional<int32_t> price = PurchasePrice(a, 5, resource);
            if (!price) return std::nullopt;
            if (*price > Current().resources[size_t(resource)]) continue;
            const std::optional<int32_t> av = ArtifactForPlayer(a, w.localPlayer);
            if (!av) return std::nullopt;
            const int32_t v = Ftol(double(*av) - double(*price) * Current().resourceValue[size_t(resource)]);
            value = Add(value, v < 0 ? 0 : v);
        }
        return value;
    }

    // valueOfBank GOG 0x529920: the guards' fight, the resources (the hero's player), the creature reward, the
    // artifacts.
    std::optional<int32_t> Bank() const {
        const size_t i = (setup >> 13) & 0xfff;
        if (i >= w.lists->creatureBanks.size()) return std::nullopt;
        const map::CreatureBank& b = w.lists->creatureBanks[i];
        if (setup & 0x2000000) return 0;
        const std::optional<int32_t> fight = Combat(b.guards);
        if (!fight) return std::nullopt;
        if (*fight <= kHopeless) return *fight;
        if (h.owner < 0 || h.owner > 7) return std::nullopt;
        AiPlayer ap;
        ap.resourceValue = w.players[size_t(h.owner)].resourceValue;
        int32_t value = Add(*fight, AiResourceCost(ap, b.resources.data()));
        if (int8_t(b.rewardCount) > 0) {
            const combat::CreatureStats* cr = Creature(b.rewardType);
            if (!cr) return std::nullopt;
            value = Add(value, Mul(cr->aiValue, int8_t(b.rewardCount)));
        }
        return Ftol(double(float(int64_t(b.artifacts.size()))) * double(Current().turnValueOfAvgArtifact) + F(value));
    }

    std::optional<int32_t> Campfire() const {
        const AiEventWorld::Player* p = PlayerOf(h);
        if (!p) return std::nullopt;
        const int32_t size = int16_t(setup >> 4);
        const int32_t resource = int32_t(setup & 0xf);
        if (resource > 6) return std::nullopt;
        return Ftol(double(Mul(size, 100)) * p->resourceValue[kGold] + double(size) * p->resourceValue[size_t(resource)]);
    }

    // valueOfMoveSource GOG 0x52a1e0 (hero, flag, increase, moveCost).
    std::optional<int32_t> MoveSource(uint32_t flag, int32_t increase, int32_t& moveCost) const {
        // hero::moraleIncreaseValue is inlined in GOG here, with its hero::getPrimarySkillTotal GOG 0x4e5960:
        // MoraleIncrease.
        if (h.flags & flag) return 0;
        if (moveCost >= increase) {
            moveCost -= increase;
            return MoraleIncrease(1);
        }
        moveCost = 0;
        return 10000;
    }

    // The swapper's and purchaser's view of the game.
    AiCreatureWorld CreatureWorld(std::array<std::array<double, 7>, 8>& values) const {
        for (int p = 0; p < 8; ++p) values[size_t(p)] = w.players[size_t(p)].resourceValue;
        AiCreatureWorld cw;
        cw.c = &c;
        cw.towns = w.artifacts->towns;
        cw.movement = c.tables->movement;
        cw.mapKind = w.mapKind;
        cw.resourceValues = &values;
        return cw;
    }
    // playerData::hasGivenArtifact GOG 0x4bacb0 (artifact): a hero of the player or a garrison hero of one of its towns wears it.
    // nullopt: a player outside 0..7, a hero -1 in the list (a NULL hero), a town -1 or past the towns.
    std::optional<bool> HasGiven(int32_t player, int32_t artifact) const {
        if (player < 0 || player > 7) return std::nullopt;
        const AiEventWorld::Player& p = w.players[size_t(player)];
        for (int k = 0; k < p.heroCount; ++k) {
            // heroes[k] / townIds[k] unchecked: a hacked count reads the record's next fields (map::PlayerHeroAt).
            const std::optional<int32_t> slot = map::PlayerHeroAt(p.heroes, player, k);
            if (!slot) return std::nullopt;
            const int32_t id = *slot;
            if (id < 0 || size_t(id) >= w.heroes->size()) return std::nullopt;
            if (game::WearsArtifact((*w.heroes)[size_t(id)], artifact, *c.tables)) return true;
        }
        for (int k = 0; k < p.townCount; ++k) {
            const std::optional<int8_t> slot = map::PlayerTownAt(p.towns, player, k);
            if (!slot) return std::nullopt;
            const int32_t t = *slot;
            if (t < 0 || size_t(t) >= w.towns->size()) return std::nullopt;
            const int32_t g = (*w.towns)[size_t(t)].garrisonHero;
            if (g < 0) continue;
            if (size_t(g) >= w.heroes->size()) return std::nullopt;
            if (game::WearsArtifact((*w.heroes)[size_t(g)], artifact, *c.tables)) return true;
        }
        return false;
    }
    static AiArmy ArmyOf(const HeroState& x) {
        AiArmy a;
        for (int i = 0; i < 7; ++i) {
            a.types[size_t(i)] = x.armyTypes[i];
            a.counts[size_t(i)] = x.armyCounts[i];
        }
        return a;
    }
    static AiArmy ArmyOf(const map::Army& x) {
        AiArmy a;
        for (int i = 0; i < 7; ++i) {
            a.types[size_t(i)] = x.types[i];
            a.counts[size_t(i)] = x.counts[i];
        }
        return a;
    }
    std::optional<int32_t> SwapValue(const HeroState& who, const AiArmy& source, const HeroState* second,
                                     int32_t* increase = nullptr) const {
        const std::optional<bool> aa = HasGiven(who.owner, kAngelicAlliance);
        if (!aa) return std::nullopt;
        std::array<std::array<double, 7>, 8> values;
        const AiCreatureWorld cw = CreatureWorld(values);
        AiCreatureSwapper sw;
        const std::optional<int32_t> v = AiSwapValue(sw, who, source, second, uint8_t(*aa), cw);
        if (increase) *increase = sw.armyValueIncrease;
        return v;
    }
    // getPurchaseValue(&hero's army, hero's morale, adjacent, the current player's resources, angelic alliance).
    std::optional<int32_t> PurchaseValue(AiCreatureSwapper& p, const AiArmy* adjacent) const {
        const std::optional<bool> aa = HasGiven(h.owner, kAngelicAlliance);
        if (!aa) return std::nullopt;
        const std::optional<int32_t> morale = Morale(h);
        if (!morale) return std::nullopt;
        std::array<std::array<double, 7>, 8> values;
        const AiCreatureWorld cw = CreatureWorld(values);
        return AiPurchaseValue(p, ArmyOf(h), int16_t(*morale), adjacent, Current().resources, uint8_t(*aa), cw);
    }

    std::optional<int32_t> Garrison() const {
        if (setup >= w.objects->garrisons.size()) return std::nullopt;
        const map::Garrison& g = w.objects->garrisons[setup];
        const int32_t owner = int8_t(g.owner);
        if (int8_t(g.owner) == h.owner && g.removable) {
            if (w.inCampaign && w.bigCampaignIndex < 7) return 0;
            return SwapValue(h, ArmyOf(g.army), nullptr);
        }
        if (owner > 7 || h.owner > 7) return std::nullopt;
        if (SameTeam(owner, h.owner)) return 0;
        return Combat(nullptr, ArmyOf(g.army), nullptr);
    }

    std::optional<int32_t> HeroEvent(int32_t moveCost) const {
        const int16_t cost = int16_t(moveCost);
        if (setup >= w.heroes->size()) return std::nullopt;
        const HeroState& second = (*w.heroes)[setup];
        if (second.owner != h.owner) {
            if (second.owner > 7 || h.owner > 7) return std::nullopt;
            if (SameTeam(second.owner, h.owner)) return 0;
            int32_t townId = -1;
            for (size_t t = 0; t < w.towns->size(); ++t) {
                const TownState& town = (*w.towns)[t];
                if (town.x == PointX(point) && town.y == PointY(point) && town.z == PointZ(point)) {
                    townId = int32_t(t);
                    break;
                }
            }
            const std::optional<int32_t> fight = Combat(&second, ArmyOf(second), nullptr);
            if (!fight) return std::nullopt;
            int32_t value = *fight;
            if (cost <= h.movement) {
                const float bonus = combat::AttackBonus(int16_t(second.owner), *w.combat);
                value = Ftol(double(bonus) * F(Add(int32_t(second.unk11d), 10000)) + F(value));
            }
            if (int16_t(townId) < 0) return value;
            if (value <= kHopeless) {
                const AiEventWorld::Player* p = PlayerOf(h);
                if (!p) return std::nullopt;
                if (p->townCount > 0) return value;
                value = -1250000;
            }
            const std::optional<int32_t> town = EnemyTown((*w.towns)[size_t(townId)], cost);
            if (!town) return std::nullopt;
            return Add(*town, value);
        }
        if (w.difficulty == 0) return 0;
        const int16_t mine = PrimaryTotal(h), theirs = PrimaryTotal(second);
        if (theirs < mine) {
            int32_t increase = 0;
            const std::optional<int32_t> v = SwapValue(h, ArmyOf(second), &second, &increase);
            if (!v) return std::nullopt;
            const int32_t half = *v / 2;
            if (cost < h.maxMovement) return half;
            const std::optional<int32_t> army = HeroArmy(h);
            if (!army) return std::nullopt;
            return increase < *army ? 0 : half;
        }
        if (theirs > mine) return SwapValue(second, ArmyOf(h), &h);
        return 0;
    }

    // VictoryConditionStruct::appliesToPlayer(player): the condition applies to computers too, or a human player is on
    // the player's team.
    bool VictoryAppliesTo(int32_t player) const {
        if (w.header->U8(0x32)) return true;
        const int32_t team = player < 0 ? player : (player > 7 ? -1 : w.teams[size_t(player)]);
        if (team < 0) return false;
        for (int i = 0; i < 8; ++i)
            if (w.teams[size_t(i)] == team && w.combat->isHuman[size_t(i)]) return true;
        return false;
    }

    std::optional<int32_t> Generator(int32_t moveCost) const {
        const auto& dwellings = w.objects->dwellings;
        int32_t id = -1;
        for (size_t i = 0; i < dwellings.size(); ++i)
            if (dwellings[i].x == PointX(point) && dwellings[i].y == PointY(point) && dwellings[i].z == PointZ(point)) {
                id = int32_t(i);
                break;
            }
        if (int16_t(id) < 0) return std::nullopt;  // the original reads the generator before the vector
        const map::Dwelling& gen = dwellings[size_t(id)];
        const int32_t owner = int8_t(gen.owner), local = w.localPlayer;
        int32_t value = 0;
        if (owner != local) {
            if (owner > 7 || local > 7) return std::nullopt;
            if (SameTeam(owner, local)) return 0;
            if (HasCreatures(gen.guards)) {
                const std::optional<int32_t> fight = Combat(gen.guards);
                if (!fight) return std::nullopt;
                value = *fight;
                if (value <= kHopeless) return value;
            }
        }
        AiCreatureSwapper p;
        std::array<std::array<double, 7>, 8> values;
        AiPurchaserForDwelling(p, h.owner, gen.creatures, gen.counts, CreatureWorld(values));
        int32_t increase = 0;
        std::optional<int32_t> purchase = PurchaseValue(p, nullptr);
        if (!purchase) return std::nullopt;
        increase = p.armyValueIncrease;
        if (moveCost >= 400 && owner == local) {
            const std::optional<int32_t> army = HeroArmy(h);
            if (!army) return std::nullopt;
            if (increase < *army / 3) purchase = 0;
        }
        value = Add(value, *purchase);
        if (VictoryAppliesTo(local) && w.header->VictoryType() == 8 && !SameTeam(owner, local)) {
            const int32_t first = gen.creatures[0];
            const bool elemental = w.mapKind == 0 && first >= 0x70 && first <= 0x73;
            const combat::CreatureStats* cr = Creature(first);
            if (!elemental) {
                if (!cr) return std::nullopt;
                if (cr->town != -1) {
                    if (dwellings.empty()) return std::nullopt;
                    value = Add(value, int32_t(uint32_t(kVictoryBonus) / uint32_t(dwellings.size())));
                }
            }
        }
        return value;
    }

    static bool Built(const TownState& t, int b) { return (t.built >> b) & 1; }
    static bool Included(const TownState& t, int b) { return (t.builtIncluded >> b) & 1; }
    // town::getArmy: the garrison hero's army, else the town's own.
    std::optional<AiArmy> TownArmy(const TownState& t) const {
        if (t.garrisonHero < 0) {
            AiArmy a;
            for (int i = 0; i < 7; ++i) {
                a.types[size_t(i)] = t.garrisonTypes[i];
                a.counts[size_t(i)] = t.garrisonCounts[i];
            }
            return a;
        }
        if (size_t(t.garrisonHero) >= w.heroes->size()) return std::nullopt;
        return ArmyOf((*w.heroes)[size_t(t.garrisonHero)]);
    }
    std::optional<int32_t> TownIdAt(int32_t x, int32_t y, int32_t z) const {
        for (size_t t = 0; t < w.towns->size(); ++t) {
            const TownState& town = (*w.towns)[t];
            if (town.x == x && town.y == y && town.z == z) return int32_t(t);
        }
        return -1;
    }
    bool AtVictoryTown(const TownState& t) const {
        return w.header->I32(0x48) == t.x && w.header->I32(0x4c) == t.y && w.header->I32(0x50) == t.z;
    }
    int32_t PerTown() const {
        return int32_t(uint32_t(kVictoryBonus) / uint32_t(w.towns->size()));
    }

    // valueOfEnemyTown GOG 0x529cb0 (hero, town, moveCost, cell).
    std::optional<int32_t> EnemyTown(const TownState& town, int16_t moveCost) const {
        const AiEventWorld::Player* p = PlayerOf(h);
        const HeroState* defender = nullptr;
        if (town.garrisonHero >= 0) {
            if (size_t(town.garrisonHero) >= w.heroes->size()) return std::nullopt;
            defender = &(*w.heroes)[size_t(town.garrisonHero)];
        }
        const std::optional<AiArmy> army = TownArmy(town);
        if (!army) return std::nullopt;
        combat::AiTown at;
        at.built = town.built;
        at.owner = town.owner;
        const std::optional<int32_t> fight = Combat(defender, *army, &at);
        if (!fight) return std::nullopt;
        int32_t combatValue = *fight;
        if (!p) return std::nullopt;
        if (combatValue <= kHopeless) {
            if (p->townCount > 0) return combatValue;
            combatValue = -2500000;
        }
        if (town.type > 8) return std::nullopt;
        const int16_t gold = int16_t(GoldIncome(town, false));
        int32_t townValue = Ftol(double(gold) * p->resourceValue[kGold] * kTreeDivisor);
        AiPlayer ap;
        ap.resourceValue = p->resourceValue;
        if (Built(town, 15)) {
            const int32_t silo = AiResourceCost(ap, kSiloIncome[town.type].data());
            townValue = Add(Add(silo, townValue), Mul(silo, 2));
        }
        if (h.maxMovement == 0) return std::nullopt;
        const bool includeGrowth = (int32_t(moveCost) - h.movement) / h.maxMovement + int32_t(w.day) >= 7;
        for (int d = 0; d < 14; ++d) {
            int32_t population = town.recruits[d];
            if (includeGrowth) {
                if (!w.growth) return std::nullopt;
                const std::optional<int16_t> g = GrowthRate(town, d, *w.growth);
                if (!g) return std::nullopt;
                population = Add(population, *g);
            }
            if (population <= 0) continue;
            const int32_t creature = c.tables->constants->creatureUpgrades[town.type * 14 + d];
            const combat::CreatureStats* cr = Creature(creature);
            if (!cr) return std::nullopt;
            const int32_t profit = Sub(cr->aiValue, AiResourceCost(ap, cr->cost));
            if (profit > 0) townValue = Add(townValue, Mul(profit, population));
        }
        const float bonus = combat::AttackBonus(int16_t(town.owner), *w.combat);
        townValue = Ftol((double(bonus) + double(kOne)) * F(townValue));
        if (p->townCount == 0) {
            townValue = Add(townValue, kVictoryBonus);
        } else {
            if (w.towns->empty()) return std::nullopt;
            townValue = Add(townValue, PerTown());
        }
        if (w.header->LossType() == 0 && w.header->I32(0x80) == town.x && w.header->I32(0x84) == town.y &&
            w.header->I32(0x88) == town.z)
            townValue = Add(townValue, kVictoryBonus);
        return Add(combatValue, townValue);
    }

    // valueOfReinforcing GOG 0x52b090 (hero, town, moveCost): one purchaser takes from the town's army, then buys its
    // recruits.
    std::optional<int32_t> Reinforcing(const TownState& town, int16_t moveCost) const {
        if (h.owner < 0 || h.owner > 7) return std::nullopt;
        AiCreatureSwapper p;
        if (!AiPurchaserForTown(p, h.owner, town.type, town.recruits, *c.tables->constants)) return std::nullopt;
        const HeroState* garrison = nullptr;
        if (town.garrisonHero >= 0) {
            if (size_t(town.garrisonHero) >= w.heroes->size()) return std::nullopt;
            garrison = &(*w.heroes)[size_t(town.garrisonHero)];
        }
        const std::optional<bool> aa = HasGiven(h.owner, kAngelicAlliance);
        if (!aa) return std::nullopt;
        const std::optional<AiArmy> army = TownArmy(town);
        if (!army) return std::nullopt;
        std::array<std::array<double, 7>, 8> values;
        const AiCreatureWorld cw = CreatureWorld(values);
        const std::optional<int32_t> swap = AiSwapValue(p, h, *army, garrison, uint8_t(*aa), cw);
        if (!swap) return std::nullopt;
        const std::optional<int32_t> morale = Morale(h);
        if (!morale) return std::nullopt;
        const std::optional<int32_t> purchase = AiPurchaseValue(p, ArmyOf(h), int16_t(*morale), &*army,
                                                                w.players[size_t(h.owner)].resources, uint8_t(*aa), cw);
        if (!purchase) return std::nullopt;
        if (moveCost >= 400) {
            const std::optional<int32_t> heroArmy = HeroArmy(h);
            if (!heroArmy) return std::nullopt;
            if (p.armyValueIncrease < *heroArmy / 3) return 0;
        }
        return Add(*swap / 2, *purchase);
    }

    // valueOfUniversity(hero, skills, cost): with cost the current player must have 2000 gold.
    std::optional<int32_t> UniversityValue(const std::array<int32_t, 4>& skills, bool cost) const {
        if (h.secSkillCount >= 8) return 0;
        if (cost && Current().resources[kGold] < 2000) return 0;
        if (!w.level || h.heroClass < 0 || size_t(h.heroClass) >= w.level->tables->classes->size()) return std::nullopt;
        const game::HeroClassInfo& cls = (*w.level->tables->classes)[size_t(h.heroClass)];
        int32_t value = 0;
        for (const int32_t skill : skills) {
            if (skill < 0 || skill >= game::kSecondarySkillCount) return std::nullopt;
            if (cls.secondaryChance[skill] == 0 || h.secSkill[skill] > 0) continue;
            const std::optional<bool> wants = game::WantsSkill(h, skill, *w.level, true);
            if (!wants) return std::nullopt;
            if (!*wants) continue;
            const std::optional<int32_t> v = game::SkillValue(h, skill, *w.level, true);
            if (!v) return std::nullopt;
            value = Add(value, *v);
        }
        return value;
    }

    // valueOfTownVisitBonuses GOG 0x52b1e0 (hero, town).
    std::optional<int32_t> VisitBonuses(const TownState& town) const {
        int32_t value = 0;
        if (town.type == 8 && Included(town, 21)) {
            const std::optional<int32_t> u = UniversityValue({14, 15, 16, 17}, true);
            if (!u) return std::nullopt;
            value = *u;
        }
        if (Included(town, 0)) {
            if (!Spellbook(h)) {
                if (Current().resources[kGold] >= 500) value = Add(value, 1000);
            } else {
                for (int level = 0; level < h.secSkill[kWisdom] + 2; ++level) {
                    if (level > town.mageLevel) break;
                    if (level >= game::kGuildLevelCount) return std::nullopt;
                    for (int slot = 0; slot < int8_t(town.guildSpells[level]); ++slot) {
                        if (slot >= game::kGuildSlotCount) return std::nullopt;
                        const int32_t spell = town.spells[level][slot];
                        if (spell < 0 || spell >= game::kHeroSpellCount) return std::nullopt;
                        if (h.learnedSpells[spell]) continue;
                        const std::optional<int32_t> v = SpellValue(spell);
                        if (!v) return std::nullopt;
                        value = Add(value, *v);
                    }
                }
            }
        }
        const int32_t number = int8_t(town.number);
        if (U(number) >= 48) return std::nullopt;  // bitset<48>::test throws
        if ((h.visitedTowns[number >> 5] >> (number & 31)) & 1) return value;
        switch (town.type) {
        case 2:
            if (Included(town, 23)) value = Add(value, int32_t(h.aiKnowledgeEffectiveness));
            break;
        case 3:
            if (Included(town, 23)) value = Add(value, int32_t(h.aiSpellPowerEffectiveness));
            break;
        case 5:
            if (Included(town, 23))
                value = Ftol(double(h.aiExperienceEffectiveness) * double(kTrainingExperience) + F(value));
            break;
        case 6:
        case 7:
            if (Included(town, town.type == 6 ? 23 : 17)) {
                const std::optional<int32_t> inc = Increment(h.level);
                if (!inc) return std::nullopt;
                value = Ftol(F(*inc) * double(h.aiExperienceEffectiveness) + F(value));
            }
            break;
        default:
            break;
        }
        return value;
    }

    // valueOfTown GOG 0x52ab80 (hero, x, y, z, moveCost).
    std::optional<int32_t> Town(int16_t moveCost) const {
        const std::optional<int32_t> id = TownIdAt(PointX(point), PointY(point), PointZ(point));
        if (int16_t(*id) < 0) return 0;
        const TownState& town = (*w.towns)[size_t(*id)];
        if (town.owner != h.owner) {
            if (town.owner >= 0) {
                if (town.owner > 7 || w.localPlayer > 7) return std::nullopt;
                if (w.localPlayer >= 0 && w.teams[size_t(town.owner)] == w.teams[size_t(w.localPlayer)])
                    return VisitBonuses(town);
            }
            if (town.visitingHero >= 0) {  // the estimate is made and dropped
                if (size_t(town.visitingHero) >= w.heroes->size()) return std::nullopt;
                const HeroState& visitor = (*w.heroes)[size_t(town.visitingHero)];
                if (!Combat(&visitor, ArmyOf(visitor), nullptr)) return std::nullopt;
            }
            return EnemyTown(town, moveCost);
        }
        const std::optional<int32_t> reinforcing = Reinforcing(town, moveCost);
        if (!reinforcing) return std::nullopt;
        const std::optional<int32_t> bonuses = VisitBonuses(town);
        if (!bonuses) return std::nullopt;
        int32_t value = Add(*reinforcing, *bonuses);
        const int8_t victory = int8_t(w.header->VictoryType());
        if (HasArtifact(h, 2) && game::IsLegalBuilding(town, 26) && !Built(town, 26)) {
            if (victory == 4) {
                if (AtVictoryTown(town)) value = Add(value, kVictoryBonus);
            } else {
                const std::optional<int32_t> grail = ArtifactForPlayer(2, h.owner);
                if (!grail) return std::nullopt;
                value = Add(value, *grail);
            }
        }
        if (victory == 10 && VictoryAppliesTo(w.localPlayer) && AtVictoryTown(town) &&
            HasArtifact(h, w.header->I32(0x34)))
            value = Add(value, kVictoryBonus);
        if (town.unk03 > 0) {
            if (victory == 6 && AtVictoryTown(town)) {
                value = Add(value, kVictoryBonus);
            } else {
                if (w.towns->empty()) return std::nullopt;
                value = Add(value, PerTown());
            }
        }
        HeroState* garrison = nullptr;
        if (town.garrisonHero >= 0) {
            if (size_t(town.garrisonHero) >= w.heroes->size()) return std::nullopt;
            garrison = &(*w.heroes)[size_t(town.garrisonHero)];
        }
        if (garrison)
            for (int32_t art = 118; art <= 122; ++art) {
                if (!HasArtifact(h, art)) continue;
                const std::optional<int32_t> v = AiEquipValue({art, -1}, *garrison, true, *w.artifacts);
                if (!v) return std::nullopt;
                value = Add(value, *v);
            }
        if (Current().heroCount > 1 && w.difficulty > 0 &&
            (!garrison || int32_t(PrimaryTotal(*garrison)) * 5 / 4 < int32_t(PrimaryTotal(h))) && victory == 6) {
            // shouldGarrisonTown: the capture target, and the hero is not the local player's best.
            const std::optional<int32_t> target = TownIdAt(w.header->I32(0x48), w.header->I32(0x4c), w.header->I32(0x50));
            if (*target >= 0 && *target == int8_t(town.number)) {
                if (w.localPlayer < 0 || w.localPlayer > 7) return std::nullopt;
                const AiEventWorld::Player& lp = w.players[size_t(w.localPlayer)];
                const HeroState* best = nullptr;
                int32_t bestSkill = 0;
                for (int k = 0; k < lp.heroCount; ++k) {
                    const std::optional<int32_t> slot = map::PlayerHeroAt(lp.heroes, w.localPlayer, k);
                    if (!slot) return std::nullopt;
                    const int32_t id2 = *slot;
                    if (id2 < 0 || size_t(id2) >= w.heroes->size()) return std::nullopt;
                    const HeroState& c2 = (*w.heroes)[size_t(id2)];
                    const int32_t skill = PrimaryTotal(c2);
                    if (skill >= bestSkill) {
                        bestSkill = skill;
                        best = &c2;
                    }
                }
                if (&h != best) value = Add(value, AtVictoryTown(town) ? kVictoryBonus : PerTown());
            }
        }
        return value < kVictoryBonus ? value : kVictoryBonus;
    }

    // hero::getSeerSkillRewardValue(skill, level) 0x524630.
    std::optional<int32_t> SeerSkill(int32_t skill, int32_t level) const {
        if (skill < 0 || skill >= game::kSecondarySkillCount || !w.level) return std::nullopt;
        if (h.secSkill[skill] >= level) return 0;
        if (h.secSkill[skill] == 0) {
            if (h.secSkillCount >= 8) return 0;
            const std::optional<bool> wants = game::WantsSkill(h, skill, *w.level, true);
            if (!wants) return std::nullopt;
            if (!*wants) return 0;
        }
        return game::SkillValue(h, skill, *w.level, true);
    }
    // type_seer_hut::getRewardValue(hero) 0x573a70.
    std::optional<int32_t> SeerReward(const map::SeerHut& hut) const {
        const int32_t a = hut.reward, b = hut.reward2;
        switch (hut.rewardType) {
        case 1:
            return Ftol(F(a) * double(h.aiExperienceEffectiveness));
        case 2:
            return Mul(int32_t(h.aiKnowledgeEffectiveness), a) / 20;
        case 3:
            return MoraleIncrease(int8_t(a));
        case 4:
            // SoD_SP's MovementBugs (LoHook 0x573ed2, handler 0x1000f960) returns hero::luckIncreaseValue's result.
            if (mod::SeerLuckRewardFixed()) return LuckIncrease(int8_t(a));
            // The original has no break here: hero::luckIncreaseValue GOG 0x527d80 is called and its result dropped
            // (a value function without side effects: not called here), then the resource arm values the reward's
            // fields as a resource: the dword at +0x09 (the luck byte and what the map reader left above it) as the
            // resource, +0x0D (left as the reader had it) as the amount (uitest14, Diff_AiValueOfEvent).
            [[fallthrough]];
        case 5: {
            const AiEventWorld::Player* p = PlayerOf(h);
            if (!p || a < 0 || a > 6) return std::nullopt;
            return Ftol(double(b) * p->resourceValue[size_t(a)]);
        }
        case 6:
            switch (a) {
            case 0:
            case 1: {
                const std::optional<int32_t> inc = Increment(h.level);
                if (!inc) return std::nullopt;
                return Ftol(double(float(int8_t(b))) * double(h.aiExperienceEffectiveness) * F(*inc));
            }
            case 2:
                return Mul(int8_t(b), int32_t(h.aiSpellPowerEffectiveness));
            case 3:
                return Mul(int8_t(b), int32_t(h.aiKnowledgeEffectiveness));
            default:
                return 0;
            }
        case 7:
            return SeerSkill(a, b);
        case 8:
            if (Backpack(h) >= kBackpackCapacity) return 0;
            return ArtifactForPlayer(a, h.owner);
        case 9:
            return ValueOfSpell(a);
        case 10: {
            const combat::CreatureStats* cr = Creature(a);
            if (!cr) return std::nullopt;
            return Mul(cr->aiValue, int16_t(b));
        }
        default:
            return 0;
        }
    }
    // type_seer_hut::getValue(hero) 0x5735a0: the reward (at least 20) for a player that has not visited; after a
    // visit the reward less the quest's price when the quest is satisfied and not expired, else 0.
    std::optional<int32_t> SeerHut() const {
        if (setup >= w.objects->seerHuts.size()) return std::nullopt;
        const map::SeerHut& hut = w.objects->seerHuts[setup];
        const std::optional<int32_t> reward = SeerReward(hut);
        if (!reward) return std::nullopt;
        if (!(hut.visited & Bit(h.owner) & 0xff)) return *reward < 20 ? 20 : *reward;
        if (hut.quest < 0) return 0;
        if (size_t(hut.quest) >= w.objects->quests.size() || !w.questStates ||
            w.questStates->size() != w.objects->quests.size())
            return std::nullopt;
        const map::Quest& q = w.objects->quests[size_t(hut.quest)];
        if (QuestHasExpired(q, w.date)) return 0;
        const std::array<int32_t, 7>* ownerResources =
            h.owner >= 0 && h.owner < 8 ? &w.players[size_t(h.owner)].resources : nullptr;
        const std::optional<bool> ok = QuestIsSatisfied(q, (*w.questStates)[size_t(hut.quest)], h, ownerResources);
        if (!ok) return std::nullopt;
        if (!*ok) return 0;
        AiPlayer ap;
        const AiPlayer* app = nullptr;
        if (h.owner >= 0 && h.owner < 8) {
            ap.resourceValue = w.players[size_t(h.owner)].resourceValue;
            ap.resources = w.players[size_t(h.owner)].resources;
            app = &ap;
        }
        const ArtifactValue artifactValue = [this](int32_t art, int32_t player) {
            return ArtifactForPlayer(art, player);
        };
        std::vector<game::CreatureInfo> none;
        const std::optional<int32_t> price =
            QuestAiPaymentValue(q, h.owner, w.creatureInfos ? *w.creatureInfos : none, app, artifactValue);
        if (!price) return std::nullopt;
        return Sub(*reward, *price);
    }

    // aiValueOfObservatory(point, player, range): the cells within range + 0.5 the player has not seen, plus the
    // visibility value of each entrance among them.
    std::optional<int32_t> Observatory(int32_t player, int32_t range) const {
        return AiValueOfObservatory(point, player, range, *w.body, w.mapWidth, w.mapHeight);
    }
    static const std::array<int32_t, 232> kVisibilityValues;

    // valueOfSirens GOG 0x52a960 (hero): the AI value the hero would sacrifice (30% of each stack above one) against
    // the experience.
    std::optional<int32_t> Sirens() const {
        AiArmy army = ArmyOf(h);
        const std::optional<int32_t> oldValue = HeroArmy(h);
        if (!oldValue) return std::nullopt;
        int32_t total = 0;
        for (int i = 0; i < 7; ++i) {
            const int32_t type = army.types[size_t(i)], count = army.counts[size_t(i)];
            if (type == -1 || count <= 1) continue;
            const combat::CreatureStats* cr = Creature(type);
            if (!cr) return std::nullopt;
            const int32_t kept = int16_t(Ftol(F(count) * kSirensKept));
            army.counts[size_t(i)] = kept;
            total = Add(total, Mul(cr->hitPoints, Sub(count, kept)));
        }
        const std::optional<double> factor = combat::ExperienceBonusFactor(h, c);
        if (!factor) return std::nullopt;
        const int32_t experience = Ftol(*factor * F(total));
        int32_t newValue = 0;
        for (int i = 0; i < 7; ++i)
            if (army.types[size_t(i)] != -1)
                newValue = Add(newValue, Mul(Creature(army.types[size_t(i)])->aiValue, army.counts[size_t(i)]));
        const int32_t lost = Div(Mul(int32_t(PrimaryTotal(h)) + 40, Sub(*oldValue, newValue)), 40);
        if (h.aiExperienceEffectiveness == 0.0f) return -lost;
        const std::optional<int32_t> inc = Increment(h.level);
        if (!inc) return std::nullopt;
        if (Mul(*inc, 40) == 0) return std::nullopt;
        const double perExperience = (F(w.combat->heroGoldCost) + F(newValue)) / F(Mul(*inc, 40));
        return Ftol(perExperience * F(experience) - F(lost));
    }
    static constexpr double kSirensKept = 0.7;  // 0x63e688

    std::optional<int32_t> RefugeeCamp() const {
        AiCreatureSwapper p;
        AiPurchaserForCreature(p, h.owner, cell.objectSubtype, int16_t(setup & 0xffff), false);
        return PurchaseValue(p, nullptr);
    }

    std::optional<int32_t> HillFort(int32_t moveCost) const {
        std::array<int32_t, 7> funds = Current().resources;
        int32_t value = 0;
        for (int k = 0; k < 7; ++k) {
            const int32_t type = h.armyTypes[k];
            if (type == -1) continue;
            const std::optional<int32_t> up = Upgraded(type);
            if (!up) return std::nullopt;
            if (*up == -1) continue;
            const combat::CreatureStats* from = Creature(type);
            const combat::CreatureStats* to = Creature(*up);
            if (!from || !to) return std::nullopt;
            // getUpgradeCost(type, upgrade, count, cost): (upgrade's cost - type's cost) * count each.
            std::array<int32_t, 7> cost{};
            for (int r = 0; r < 7; ++r) cost[size_t(r)] = Mul(Sub(to->cost[r], from->cost[r]), h.armyCounts[k]);
            if (from->level < 0 || from->level >= int32_t(kUpgradeCostFactor.size())) return std::nullopt;
            cost[kGold] = Ftol(F(cost[kGold]) * double(kUpgradeCostFactor[size_t(from->level)]));
            bool afford = true;
            for (int r = 0; r < 7 && afford; ++r) afford = cost[size_t(r)] <= funds[size_t(r)];
            if (!afford) continue;
            value = Add(value, Mul(Sub(to->aiValue, from->aiValue), h.armyCounts[k]));
            for (int r = 0; r < 7; ++r) funds[size_t(r)] = Sub(funds[size_t(r)], cost[size_t(r)]);
        }
        if (moveCost > 500) {
            const std::optional<int32_t> army = HeroArmy(h);
            if (!army) return std::nullopt;
            if (Mul(value, 3) < *army) return 0;
        }
        return value;
    }
    // game::upgradedCreatureType 0x529710.
    std::optional<int32_t> Upgraded(int32_t type) const;
    static const std::array<float, 8> kUpgradeCostFactor;

    std::optional<int32_t> Library() const {
        if (h.visitedObjects[6] & Bit(int32_t(setup))) return 0;
        if (h.level + 2 * h.secSkill[kDiplomacy] < 10) return 0;
        const std::optional<int32_t> army = HeroArmy(h);
        if (!army) return std::nullopt;
        return Add(Div(Mul(*army, 4), 40),
                   Mul(Add(int32_t(h.aiKnowledgeEffectiveness), int32_t(h.aiSpellPowerEffectiveness)), 2));
    }

    std::optional<int32_t> MagicSchool() const {
        if (h.visitedObjects[8] & Bit(int32_t(setup))) return 0;
        const AiEventWorld::Player* p = PlayerOf(h);
        if (!p) return std::nullopt;
        if (p->resources[kGold] < 1000) return 0;
        const int32_t power = int32_t(h.aiSpellPowerEffectiveness), knowledge = int32_t(h.aiKnowledgeEffectiveness);
        const int32_t best = power >= knowledge ? power : knowledge;
        return Ftol(double(best) - p->resourceValue[kGold] * kThousand);
    }

    // getValueOfWell GOG 0x52a510 / getValueOfSpring: the hero's target is checked when the way is long.
    std::optional<bool> TargetElsewhere(uint16_t moveCost) const {
        const int32_t x = Field(uint32_t(h.destX), 0, 10), y = Field(uint32_t(h.destY), 0, 10);
        const int32_t z = Field(uint32_t(uint16_t(h.destZ)), 0, 4);
        if (x < 0 || x >= w.mapWidth || y < 0 || y >= w.mapHeight || moveCost <= 300) return false;
        const int32_t size = w.body->size;
        const int64_t index = (int64_t(z) * size + y) * size + x;
        if (index < 0 || size_t(index) >= w.body->cells.size()) return std::nullopt;
        const int32_t type = w.body->cells[size_t(index)].objectType;
        return type != kMagicWell && type != kMagicSpring;
    }

    std::optional<int32_t> Mine() const {
        if (setup >= w.objects->mines.size()) return std::nullopt;
        const map::Mine& m = w.objects->mines[setup];
        const int32_t owner = int8_t(m.owner), type = int8_t(m.type);
        if (owner >= 0) {
            if (owner > 7 || w.localPlayer > 7) return std::nullopt;
            if (w.localPlayer >= 0 && w.teams[size_t(owner)] == w.teams[size_t(w.localPlayer)]) return 0;
        }
        int32_t value = 0;
        if (HasCreatures(m.guards)) {
            const std::optional<int32_t> fight = Combat(m.guards);
            if (!fight) return std::nullopt;
            value = *fight;
            if (value <= kHopeless) return value;
        }
        const AiEventWorld::Player* p = PlayerOf(h);
        if (!p || type < 0 || type > 6) return std::nullopt;
        const int32_t income = Ftol(double(kMineProduction[size_t(type)]) * p->resourceValue[size_t(type)] * 2.0);
        const float bonus = combat::AttackBonus(int16_t(owner), *w.combat);
        value = Add(value, Ftol((double(bonus) + double(kOne)) * F(income)));
        if (w.header->VictoryType() == 9) {
            const size_t mines = w.objects->mines.size();
            if (mines == 0) return std::nullopt;
            value = Add(value, int32_t(uint32_t(kVictoryBonus) / uint32_t(mines)));
        }
        return value;
    }
    static constexpr std::array<int32_t, 7> kMineProduction = {2, 1, 2, 1, 1, 1, 1000};  // g_mineCharacteristics 0x678288

    std::optional<int32_t> Monsters() const {
        const std::optional<int32_t> fight = Combat(nullptr, Split(cell.objectSubtype, int32_t(setup & 0xfff)), nullptr);
        if (!fight) return std::nullopt;
        int32_t value = *fight;
        if (value > kHopeless && w.header->VictoryType() == 7 && w.header->I32(0x68) == PointX(point) &&
            w.header->I32(0x6c) == PointY(point) && w.header->I32(0x70) == PointZ(point))
            value = Add(value, kVictoryBonus);
        return value;
    }

    std::optional<int32_t> Obelisk() const {
        const int32_t player = h.owner;
        if (setup >= w.obeliskVisits.size()) return std::nullopt;
        if (Bit(player) & U(int32_t(w.obeliskVisits[setup]))) return 0;
        if (!w.grailPresent) return 0;
        if (player < 0 || player > 7) return std::nullopt;
        const uint32_t guess = w.players[size_t(player)].puzzleGuess;
        if (int16_t(PointX(guess)) == w.grailX && int16_t(PointY(guess)) == w.grailY &&
            int16_t(PointZ(guess)) == int16_t(w.grailZ))
            return 0;
        const std::optional<int32_t> v = ArtifactForPlayer(2, player);
        if (!v) return std::nullopt;
        if (w.obeliskCount == 0) return std::nullopt;
        return int32_t(int64_t(*v) / w.obeliskCount);
    }

    std::optional<int32_t> Prison() const {
        if (Current().heroCount >= 8) return 0;
        if (setup >= w.heroes->size()) return std::nullopt;
        const std::optional<int32_t> army = HeroArmy((*w.heroes)[setup]);
        if (!army) return std::nullopt;
        const AiEventWorld::Player* p = PlayerOf(h);
        if (!p) return std::nullopt;
        return Ftol(p->resourceValue[kGold] * kPrisonGold + double(*army));
    }

    std::optional<int32_t> Pyramid() const {
        if (h.owner >= 0 && h.owner < 8 && Knows(h.owner) && !(setup & 1)) return 0;
        AiArmy guards;
        guards.types[0] = 0x74;
        guards.counts[0] = 0x28;
        guards.types[1] = 0x75;
        guards.counts[1] = 0x14;
        int32_t value = 0;
        if (h.secSkill[kWisdom] > 2) {
            int32_t count = 0;
            for (int s = 0; s < 70; ++s) {
                if ((*c.spells)[size_t(s)].level != 5) continue;
                if (h.availableSpells[s] == 0) {
                    int32_t v = 0;
                    if (h.learnedSpells[s] == 0 && Spellbook(h)) {
                        const std::optional<int32_t> sv = SpellValue(s);
                        if (!sv) return std::nullopt;
                        v = *sv;
                    }
                    value = Add(value, v);
                }
                ++count;
            }
            if (count == 0) return std::nullopt;
            value = Div(value, count);
        }
        const std::optional<int32_t> fight = Combat(nullptr, guards, nullptr);
        if (!fight) return std::nullopt;
        return Add(*fight, value);
    }

    std::optional<int32_t> RallyFlag(int32_t& moveCost) const {
        if (h.flags & 0x10000) return 0;
        int32_t part;
        if (moveCost >= 200) {
            moveCost -= 200;
            const std::optional<bool> undead = AllUndead(h);
            if (!undead) return std::nullopt;
            if (*undead) {
                part = 0;
            } else {
                const std::optional<int32_t> morale = Morale(h);
                const std::optional<int32_t> weight = Weight(h);
                if (!morale || !weight) return std::nullopt;
                part = Ftol(double(*weight) * combat::AiValueOfMorale(*morale, 1));
            }
        } else {
            moveCost = 0;
            part = 10000;
        }
        const std::optional<int32_t> morale = Morale(h), luck = Luck(h);
        if (!morale || !luck) return std::nullopt;
        const double m = combat::AiValueOfMorale(*morale, 1);
        return Ftol(combat::AiValueOfLuck(*luck, 1) + m + double(part));
    }

    std::optional<int32_t> Resource() const {
        int32_t amount, fight = 0;
        const int32_t type = cell.objectSubtype;
        if (int32_t(setup) >= 0) {
            amount = int32_t(setup);
        } else {
            const map::Treasure* t = TreasureOf();
            if (!t) return std::nullopt;
            amount = int32_t(setup & 0x7ffff);
            if (t->hasGuards && NumArmies(t->guards) != 0) {
                const std::optional<int32_t> f = Combat(t->guards);
                if (!f) return std::nullopt;
                fight = *f;
            }
        }
        if (type == kGold) amount = Mul(amount, 100);
        const AiEventWorld::Player* p = PlayerOf(h);
        if (!p || type < 0 || type > 6) return std::nullopt;
        return Ftol(double(amount) * p->resourceValue[size_t(type)] + double(fight));
    }

    std::optional<int32_t> SeaChest() const {
        const AiEventWorld::Player* p = PlayerOf(h);
        if (!p) return std::nullopt;
        if (Backpack(h) < kBackpackCapacity)
            return Ftol(double(p->turnValueOfAvgArtifact) / double(kSeaChestDivisor) +
                        p->resourceValue[kGold] * kSeaChestGold);
        return Ftol(p->resourceValue[kGold] * kSeaChestGold);
    }

    std::optional<int32_t> Scroll() const {
        if (Backpack(h) >= kBackpackCapacity) return 0;
        int32_t value = 10;
        uint32_t spell = setup;
        if (int32_t(setup) < 0) {
            const map::Treasure* t = TreasureOf();
            if (!t) return std::nullopt;
            spell = setup & 0xff;
            if (t->hasGuards && NumArmies(t->guards) != 0) {
                const std::optional<int32_t> f = Combat(t->guards);
                if (!f) return std::nullopt;
                value = Add(*f, 10);
            }
        }
        if (spell >= uint32_t(game::kHeroSpellCount)) return std::nullopt;
        if (h.availableSpells[spell] == 0) {
            const std::optional<int32_t> v = AiValueOfArtifact({1, int32_t(spell)}, h, false, false, *w.artifacts);
            if (!v) return std::nullopt;
            value = Add(value, *v);
        }
        return value;
    }

    std::optional<int32_t> Stables(int32_t& moveCost) const {
        int32_t value = 0;
        if (!(h.flags & 2)) {
            const int16_t movement = int16_t(Div(Mul(8 - int32_t(w.day), w.stablesBonus), 2));
            if (moveCost >= movement) {
                moveCost -= movement;
                value = 50;
            } else {
                moveCost = 0;
                value = 10000;
            }
        }
        const int32_t slots = game::CreatureTypeCount(h, 10);  // the cavaliers' slots
        if (slots == 0) return value;
        const combat::CreatureStats* cavalier = Creature(10);
        const combat::CreatureStats* champion = Creature(11);
        if (!cavalier || !champion) return std::nullopt;
        int32_t up = Mul(Sub(champion->aiValue, cavalier->aiValue), slots);
        if (game::CreatureTypeCount(h, 11) != 0) up = Ftol(double(up) * kStablesUpgrade);
        return Add(up, value);
    }

    std::optional<int32_t> Treasure() const {
        const AiEventWorld::Player* p = PlayerOf(h);
        if (!p) return std::nullopt;
        int32_t value = 0;
        for (int k = 0; k < 3; ++k) {
            const int32_t e = Ftol(double(h.aiExperienceEffectiveness) * double(kTreasureExperience[k]));
            const int32_t g = Ftol(p->resourceValue[kGold] * kTreasureGold[k]);
            value = Add(value, e > g ? e : g);
        }
        return Ftol(double(p->turnValueOfAvgArtifact) / double(kTreasureDivisor) + F(value));
    }

    std::optional<int32_t> Tree() const {
        if (h.visitedObjects[5] & Bit(int32_t(setup & 0x1f))) return 0;
        const std::optional<int32_t> lv = LevelValue();
        if (!lv) return std::nullopt;
        const AiEventWorld::Player* p = PlayerOf(h);
        if (h.owner >= 0 && h.owner < 8 && Knows(h.owner)) {
            switch (Field(setup, 13, 3)) {
            case 1:
                if (Current().resources[kGold] < 2000) return 0;
                return Ftol(double(*lv) - p->resourceValue[kGold] * kTreeGold);
            case 2:
                if (Current().resources[kGems] < 10) return 0;
                return Ftol(double(*lv) - p->resourceValue[kGems] * kTreeGems);
            default:
                return *lv;
            }
        }
        if (!p) return std::nullopt;
        int32_t expected = Ftol((p->resourceValue[kGold] * kTreeGold + p->resourceValue[kGems] * kTreeGems) / kTreeDivisor);
        const int32_t cap = Div(Mul(*lv, 2), 3);
        if (expected > cap) expected = cap;
        return Sub(*lv, expected);
    }

    std::optional<int32_t> Wagon() const {
        const int16_t player = h.owner;
        if (player >= 0 && player < 8 && Knows(player)) return 0;
        if (player < 0 || player > 7) return std::nullopt;
        const int32_t part = Div(Mul(w.players[size_t(player)].averageResourceValue, 7), 4);
        return Ftol(double(Current().turnValueOfAvgArtifact) * 2.0 / double(kFifth) + F(part));
    }

    std::optional<int32_t> WarSchool() const {
        if (h.visitedObjects[9] & Bit(int32_t(setup))) return 0;
        const AiEventWorld::Player* p = PlayerOf(h);
        if (!p) return std::nullopt;
        if (p->resources[kGold] < 1000) return 0;
        const std::optional<int32_t> inc = Increment(h.level);
        if (!inc) return std::nullopt;
        return Ftol(F(*inc) * double(h.aiExperienceEffectiveness) - p->resourceValue[kGold] * kThousand);
    }

    std::optional<int32_t> WitchHut() const {
        if (h.owner >= 0 && h.owner < 8 && Knows(h.owner)) {
            if (h.secSkillCount >= 8) return 0;
            const int32_t skill = Field(setup, 13, 7);
            if (skill == -1) return 0;
            if (skill < 0 || skill >= game::kSecondarySkillCount) return std::nullopt;
            if (h.secSkill[skill] != 0) return 0;
            if (!w.level) return std::nullopt;
            const std::optional<bool> wants = game::WantsSkill(h, skill, *w.level, true);
            if (!wants) return std::nullopt;
            if (!*wants) return 0;
            return game::SkillValue(h, skill, *w.level, true);
        }
        return LevelValue();
    }

    // valueOfWarFactory(hero, engine, moveCost) 0x525120: nothing if the hero has one (or on the easiest
    // difficulty); else the engine's value less its price (only counted on a way above 500 points), 0 when the
    // current player cannot pay or the price is higher.
    std::optional<int32_t> WarFactoryEngine(int32_t engine, int32_t moveCost) const {
        if (HasArtifact(h, engine)) return 0;
        if (w.difficulty == 0) return 0;
        const std::optional<int32_t> value = AiValueOfArtifact({engine, -1}, h, false, true, *w.artifacts);
        if (!value) return std::nullopt;
        const combat::CreatureStats* cr = Creature(kSiegeCreature[engine - 3]);
        if (!cr) return std::nullopt;
        const AiEventWorld::Player& p = Current();
        int32_t price = 0;
        for (int r = 0; r < 7; ++r) {
            if (p.resources[size_t(r)] < cr->cost[r]) return 0;
            price = Ftol(double(cr->cost[r]) * p.resourceValue[size_t(r)] + double(price));
        }
        if (moveCost <= 500) price = 0;
        if (price > *value) return 0;
        return Sub(*value, price);
    }
    std::optional<int32_t> WarFactory(int32_t moveCost) const {
        int32_t value = 0;
        for (const int32_t engine : {6, 5, 4}) {
            const std::optional<int32_t> v = WarFactoryEngine(engine, moveCost);
            if (!v) return std::nullopt;
            value = Add(value, *v);
        }
        return value;
    }

    std::optional<int32_t> University() const {
        if (h.secSkillCount >= 8) return 0;
        if (Current().resources[kGold] < 2000) return 0;
        const size_t i = (setup >> 13) & 0xfff;
        if (i >= w.lists->universities.size()) return std::nullopt;
        if (!w.level || h.heroClass < 0 || size_t(h.heroClass) >= w.level->tables->classes->size()) return std::nullopt;
        const game::HeroClassInfo& cls = (*w.level->tables->classes)[size_t(h.heroClass)];
        int32_t value = 0;
        for (const int32_t skill : w.lists->universities[i].skills) {
            if (skill < 0 || skill >= game::kSecondarySkillCount) return std::nullopt;
            if (cls.secondaryChance[skill] == 0 || h.secSkill[skill] > 0) continue;
            const std::optional<bool> wants = game::WantsSkill(h, skill, *w.level, true);
            if (!wants) return std::nullopt;
            if (!*wants) continue;
            const std::optional<int32_t> v = game::SkillValue(h, skill, *w.level, true);
            if (!v) return std::nullopt;
            value = Add(value, *v);
        }
        return value;
    }
};

// g_aiEventVisibilityValues 0x6925ac: by object type, from the startup pairs at 0x6605d8 (type, value).
const std::array<int32_t, 232> Eval::kVisibilityValues = {
    0, 0, 1, 0, 100, 200, 400, 0, 100, 0, 500, 1, 10, 1000, 1, 1, 10, 10, 0, 0, 10, 0, 1, 100,
    10, 10, 0, 0, 1, 5, 1, 1, 100, 0, 0, 1, 1000, 200, 1, 1, 0, 400, 10, 50, 0, 100, 0, 50,
    10, 10, 0, 100, 1, 20, 0, 10, 1, 10, 100, 0, 100, 100, 200, 10, 1, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 10, 10, 0, 20, 10, 10, 10, 10, 10, 0, 10, 10, 10, 0, 0, 10, 10, 0,
    1, 0, 200, 0, 50, 20, 100, 0, 50, 1, 1, 50, 10, 10, 1, 50, 10, 50, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
};

}  // namespace

std::optional<int32_t> AiValueOfObservatory(uint32_t point, int32_t player, int32_t range, const map::MapBody& body,
                                        int32_t mapWidth, int32_t mapHeight) {
    const uint32_t bit = Bit(player) & 0xffff;
    const double distance = double(range) + 0.5;
    const int32_t ox = PointX(point), oy = PointY(point), z = PointZ(point);
    const int32_t left = std::max(ox - range, 0), right = std::min(ox + range + 1, mapWidth);
    const int32_t top = std::max(oy - range, 0), bottom = std::min(oy + range + 1, mapHeight);
    int32_t value = 0;
    for (int32_t y = top; y < bottom; ++y)
        for (int32_t x = left; x < right; ++x) {
            const int32_t dx = x - ox, dy = y - oy;
            if (std::sqrt(double(dx * dx + dy * dy)) > distance) continue;
            const int64_t vi = (int64_t(z) * mapHeight + y) * mapWidth + x;
            if (vi < 0 || size_t(vi) * 2 + 1 >= body.tileVision.size()) return std::nullopt;
            const uint16_t vision = uint16_t(body.tileVision[size_t(vi) * 2] | body.tileVision[size_t(vi) * 2 + 1] << 8);
            if (vision & bit) continue;
            ++value;
            const int64_t ci = (int64_t(z) * body.size + y) * body.size + x;
            if (ci < 0 || size_t(ci) >= body.cells.size()) return std::nullopt;
            const map::MapCell& c2 = body.cells[size_t(ci)];
            if (c2.flags & 0x1000) {
                if (c2.objectType < 0 || c2.objectType >= int32_t(Eval::kVisibilityValues.size())) return std::nullopt;
                value = Add(value, Eval::kVisibilityValues[size_t(c2.objectType)]);
            }
        }
    return value;
}

namespace {

// g_afUpgradeCostFactor 0x63eb4c: by the creature's level (the exe has 7 entries).
const std::array<float, 8> Eval::kUpgradeCostFactor = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 1.0f, 1.0f, 0.0f};

std::optional<int32_t> Eval::Upgraded(int32_t type) const {
    if (w.mapKind == 0 && type >= 0x70 && type <= 0x73) return -1;
    if (type < 0 || type >= 150) return std::nullopt;
    return game::CreatureUpgrade(type, *c.tables);
}

std::optional<int32_t> Eval::PurchasePrice(int32_t artifact, int32_t markets, int32_t& resource) const {
    const auto& arts = *c.tables->artifacts;
    if (artifact < 0 || size_t(artifact) >= arts.size() || markets < 0 || markets >= int32_t(kArtifactPurchaseEfficiency.size()))
        return std::nullopt;
    resource = kGold;
    const AiEventWorld::Player& p = Current();
    const int32_t price = Ftol(F(arts[size_t(artifact)].cost) / double(kArtifactPurchaseEfficiency[size_t(markets)]));
    int32_t bestPrice = price;
    int32_t bestValue = Ftol(double(price) * p.resourceValue[kGold]);
    for (int r = 0; r < kGold; ++r) {
        const int32_t amount = Div(Mul(price, 2), kMarketValue[size_t(r)]);
        if (amount > p.resources[size_t(r)]) continue;
        const int32_t v = Ftol(double(amount) * p.resourceValue[size_t(r)]);
        if (v > bestValue) continue;
        bestValue = v;
        bestPrice = amount;
        resource = r;
    }
    return bestPrice;
}

}  // namespace

std::optional<int32_t> AiSeerHutValue(const HeroState& hero, uint32_t point, const AiEventWorld& w) {
    if (!w.body || !w.objects || !w.artifacts) return std::nullopt;
    const int32_t x = PointX(point), y = PointY(point), z = PointZ(point);
    if (x < 0 || x >= w.mapWidth || y < 0 || y >= w.mapHeight) return std::nullopt;
    const int64_t i = (int64_t(z) * w.body->size + y) * w.body->size + x;
    if (i < 0 || size_t(i) >= w.body->cells.size()) return std::nullopt;
    const map::MapCell& cell = w.body->cells[size_t(i)];
    if (!(cell.flags & 0x1000) || cell.objectType != kSeerHut) return std::nullopt;
    const Eval e{hero, w, w.artifacts->c, point, cell, cell.setup};
    return e.SeerHut();
}

std::optional<int32_t> AiWarFactoryValue(const HeroState& hero, int32_t engine, int32_t moveCost, const AiEventWorld& w) {
    if (engine < 3 || engine > 6 || !w.artifacts || w.currentPlayer < 0 || w.currentPlayer > 7) return std::nullopt;
    static const map::MapCell kNoCell{};  // the engine's value does not read the cell
    const Eval e{hero, w, w.artifacts->c, 0, kNoCell, 0};
    return e.WarFactoryEngine(engine, moveCost);
}

std::optional<int32_t> AiValueOfEvent(const HeroState& hero, uint32_t point, int32_t& moveCost, const AiEventWorld& w) {
    if (!w.body || !w.objects || !w.lists || !w.header || !w.heroes || !w.towns || !w.artifacts || !w.combat ||
        !w.levels)
        return std::nullopt;
    if (w.currentPlayer < 0 || w.currentPlayer > 7) return std::nullopt;
    // advManager::getCell: cell 0 for a point outside the map.
    size_t index = 0;
    const int32_t x = PointX(point), y = PointY(point), z = PointZ(point);
    if (x >= 0 && x < w.mapWidth && y >= 0 && y < w.mapHeight) {
        const int64_t i = (int64_t(z) * w.body->size + y) * w.body->size + x;
        if (i < 0 || size_t(i) >= w.body->cells.size()) return std::nullopt;
        index = size_t(i);
    }
    if (w.body->cells.empty()) return std::nullopt;
    const map::MapCell& cell = w.body->cells[index];
    if (!(cell.flags & 0x1000)) return 0;
    const Eval e{hero, w, w.artifacts->c, point, cell, cell.setup};
    const HeroState& h = hero;
    const uint32_t setup = cell.setup;
    switch (cell.objectType) {
    case kArena:
        if (h.visitedObjects[7] & Bit(int32_t(setup))) return 0;
        return e.LevelValue(2);
    case kArtifact:
        return e.MapArtifact();
    case kPandorasBox:
        return e.BlackBox();
    case kBlackMarket:
        return e.BlackMarket();
    case kBorderTent: {
        const size_t colour = size_t(uint16_t(cell.objectSubtype));
        // game->borderTentVisitFlags[subtype] unchecked: a colour past 7 (hacked maps) reads the next fields.
        std::optional<uint8_t> visited;
        if (colour < w.keymasters.size()) visited = w.keymasters[colour];
        else if (w.visits) visited = KeymasterByte(*w.visits, int32_t(colour));
        if (!visited) return std::nullopt;
        return (*visited & w.playerBit) ? 0 : 5000;
    }
    case kBuoy:
        if ((h.flags & 4) || moveCost > h.movement) return 0;
        return e.MoraleIncrease(1);
    case kCampfire:
        return e.Campfire();
    case kCloverField: {
        if ((h.flags & 8) || moveCost > h.movement || moveCost + 200 < h.movement) return 0;
        moveCost = std::max(moveCost, h.movement);
        return e.LuckIncrease(2);
    }
    case kCreatureBank:
    case kDerelictShip:
    case kDragonUtopia:
    case kCrypt:
    case kShipwreck:
        return e.Bank();
    case kDwelling:
    case kDwellingMulti:
        return e.Generator(moveCost);
    case kDeadGuy: {
        if (Current(w).deadGuyFlags & Bit(int32_t(setup & 0x1f))) return 0;
        const AiEventWorld::Player* p = e.PlayerOf(h);
        if (!p) return std::nullopt;
        if (Eval::Backpack(h) < kBackpackCapacity) return Ftol(double(p->turnValueOfAvgArtifact) / double(kFifth));
        return Ftol(p->resourceValue[kGold] * kDeadGuyGold);
    }
    case kMarlettoTower:
        if (h.visitedObjects[1] & Bit(int32_t(setup))) return 0;
        return e.LevelValue();
    case kFaerieRing:
        if ((h.flags & 0x2000) || moveCost > h.movement) return 0;
        return e.LuckIncrease(1);
    case kFlotsam: {
        const AiEventWorld::Player* p = e.PlayerOf(h);
        if (!p) return std::nullopt;
        return Ftol(p->resourceValue[kGold] * kFlotsamGold + p->resourceValue[kWood] * kGardenGems);
    }
    case kFountainOfFortune: {
        if (h.flags & (0x20 | 0x8000000 | 0x10000000 | 0x20000000)) return 0;
        if (moveCost > h.movement) return 0;
        const std::optional<int32_t> luck = e.Luck(h);
        if (!luck) return std::nullopt;
        const int32_t change = h.owner >= 0 && h.owner < 8 && e.Knows(h.owner) ? Field(setup, 13, 4) : 1;
        return Ftol(combat::AiValueOfLuck(*luck, change));
    }
    case kFountainOfYouth:
        return e.MoveSource(0x4000, 200, moveCost);
    case kGardenOfRevelation:
        if (h.visitedObjects[2] & Bit(int32_t(setup))) return 0;
        return int32_t(h.aiKnowledgeEffectiveness);
    case kGarrison:
        return e.Garrison();
    case kHero:
        return e.HeroEvent(moveCost);
    case kHillFort:
        return e.HillFort(moveCost);
    case kHutOfMagi:
        if (h.owner < 0 || h.owner > 7) return std::nullopt;
        return w.magusHutValue[size_t(h.owner)];
    case kIdolOfFortune: {
        if ((h.flags & 0x10) || (h.flags & 0x2000000) || moveCost > h.movement) return 0;
        const std::optional<int32_t> morale = e.Morale(h), luck = e.Luck(h);
        if (!morale || !luck) return std::nullopt;
        if (w.day == 7) return Ftol(combat::AiValueOfMorale(*morale, 1) + combat::AiValueOfLuck(*luck, 1));
        if (w.day & 1) return Ftol(combat::AiValueOfLuck(*luck, 1));
        return Ftol(combat::AiValueOfMorale(*morale, 1));
    }
    case kLeanTo: {
        const AiEventWorld::Player* p = e.PlayerOf(h);
        if (!p) return std::nullopt;
        if (p->leanToFlags & Bit(int32_t(setup & 0x1f))) return 0;
        return Mul(p->averageResourceValue, 3);
    }
    case kLibrary:
        return e.Library();
    case kLighthouse: {
        if (setup >= w.objects->mines.size()) return std::nullopt;
        const int32_t owner = int8_t(w.objects->mines[setup].owner);
        if (owner > 7 || w.localPlayer > 7) return std::nullopt;
        return e.SameTeam(owner, w.localPlayer) ? 0 : 1000;
    }
    case kSchoolOfMagic:
        return e.MagicSchool();
    case kMagicSpring: {
        if (!(setup & 0x40)) return 0;
        const std::optional<bool> elsewhere = e.TargetElsewhere(uint16_t(moveCost));
        if (!elsewhere) return std::nullopt;
        return *elsewhere ? 0 : int32_t(h.aiDoubleSpellPointsEffectiveness);
    }
    case kMagicWell: {
        if (h.flags & 1) return 0;
        const std::optional<bool> elsewhere = e.TargetElsewhere(uint16_t(moveCost));
        if (!elsewhere) return std::nullopt;
        return *elsewhere ? 0 : int32_t(h.aiExtraSpellPointsEffectiveness);
    }
    case kMercenaryCamp:
        if (h.visitedObjects[3] & Bit(int32_t(setup))) return 0;
        return e.LevelValue();
    case kMermaid:
        if ((h.flags & 0x8000) || moveCost > h.movement) return 0;
        return e.LuckIncrease(1);
    case kMine:
        return e.Mine();
    case kMonster:
        return e.Monsters();
    case kMysticalGarden: {
        if (!((setup >> 10) & 1)) return 0;
        const AiEventWorld::Player* p = e.PlayerOf(h);
        if (!p) return std::nullopt;
        return Ftol((p->resourceValue[kGold] * kGardenGold + p->resourceValue[kGems] * kGardenGems) / kGardenDivisor);
    }
    case kOasis:
        return e.MoveSource(0x80, 400, moveCost);
    case kObelisk:
        return e.Obelisk();
    case kObservatory:
    case kPillarOfFire:
        return e.Observatory(h.owner, 20);
    case kStarAxis:
        if (h.visitedObjects[4] & Bit(int32_t(setup))) return 0;
        return int32_t(h.aiSpellPowerEffectiveness);
    case kPrison:
        return e.Prison();
    case kPyramid:
        return e.Pyramid();
    case kRallyFlag:
        if (moveCost > h.movement) return 0;
        return e.RallyFlag(moveCost);
    case kRefugeeCamp:
        return e.RefugeeCamp();
    case kResource:
        return e.Resource();
    case kScholar:
        return e.LevelValue();
    case kSeaChest:
        return e.SeaChest();
    case kSeerHut:
        return e.SeerHut();
    case kShipyard:
        if (w.localPlayer > 7) return std::nullopt;
        return e.SameTeam(int8_t(setup & 0xff), w.localPlayer) ? 0 : 1000;
    case kShrine1:
    case kShrine2:
    case kShrine3:
        return e.Learning(Field(setup, 13, 10));
    case kSirens:
        return e.Sirens();
    case kSpellScroll:
        return e.Scroll();
    case kStables:
        return e.Stables(moveCost);
    case kTemple:
        if ((h.flags & 0x100) || (h.flags & 0x4000000) || moveCost > h.movement) return 0;
        return e.MoraleIncrease(2);
    case kTown:
        return e.Town(int16_t(moveCost));
    case kLearningStone:
        if (h.visitedObjects[0] & Bit(int32_t(setup & 0x1f))) return 0;
        return Ftol(double(h.aiExperienceEffectiveness) * double(kTrainingExperience));
    case kTreasureChest:
        return e.Treasure();
    case kTreeOfKnowledge:
        return e.Tree();
    case kUniversity:
        return e.University();
    case kWagon:
        return e.Wagon();
    case kWarMachineFactory:
        return e.WarFactory(moveCost);
    case kSchoolOfWar:
        return e.WarSchool();
    case kWarriorsTomb:
        if (e.Knows(int16_t(w.localPlayer))) return 0;
        [[fallthrough]];
    case kShipwreckSurvivor:
        if (Eval::Backpack(h) >= kBackpackCapacity) return 0;
        return Ftol(double(Current(w).turnValueOfAvgArtifact));
    case kWaterWheel: {
        const AiEventWorld::Player* p = e.PlayerOf(h);
        if (!p) return std::nullopt;
        if (e.Knows(int16_t(w.localPlayer)))
            return Ftol(double(int16_t(Mul(int32_t(setup & 0x1f), 500))) * p->resourceValue[kGold]);
        return Ftol(p->resourceValue[kGold] * kThousand);
    }
    case kWateringHole:
        return e.MoveSource(0x40, 200, moveCost);
    case kWindmill:
        if (e.Knows(int16_t(w.localPlayer)) && ((setup >> 13) & 0xf) == 0) return 0;
        return Div(Mul(Current(w).averageResourceValue, 9), 2);
    case kWitchHut:
        return e.WitchHut();
    default:
        return 0;
    }
}

}  // namespace h3::adv
