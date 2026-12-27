#include "h3/combat/siege.h"
#include "h3/core/refusal.h"
#include "h3/combat/battle_view.h"
#include "h3/combat/spell_effects.h"
#include "h3/mod/options.h"
#include "h3/game/town_state.h"

#include <cstdarg>
#include <cstdio>

#include <cstdlib>

namespace h3::combat {

const std::array<WallTarget, kWallTargetCount> kWallTargets = {{
    {255, -1, 586, 48, 5},
    {29, 1, 564, 128, 6},
    {62, 4, 520, 212, 8},
    {96, 5, 498, 296, 9},
    {130, 7, 520, 380, 10},
    {182, 10, 586, 506, 12},
    {183, -1, 630, 506, 13},
    {254, -1, 762, 212, 14},
}};
const std::array<int32_t, kWallTargetCount> kAllWallTargets = {0, 1, 2, 3, 4, 5, 6, 7};
const std::array<int32_t, 4> kMissWallTargets = {kTargetUpperWall, kTargetMidUpperWall, kTargetLowerWall,
                                                  kTargetMidLowerWall};

namespace {

constexpr int32_t kCatapultType = Raw(CreatureId::Catapult), kCyclops = Raw(CreatureId::Cyclops),
                  kCyclopsKing = Raw(CreatureId::CyclopsKing);
constexpr int kBallisticsSkill = Raw(SecondarySkill::Ballistics);
constexpr uint8_t kHexBlocked = 2;
constexpr uint32_t kImmobilized = 1u << 21;
enum Archer { kArcherKeep = 0, kArcherLower = 1, kArcherUpper = 2 };
// The wall sections (s_wallTraits columns) whose level silences a tower: the towers' covers.
constexpr int kWallMainBuildingCover = 15, kWallLowerTowerCover = 16, kWallUpperTowerCover = 17;

// chooseWallTarget (inlined into attackWall): the nearest standing target other than wall (ties: a Range(1, 100)
// above 50 keeps the earlier one), else wall.
template <size_t N>
std::optional<int32_t> ChooseWallTarget(const Battle& b, int32_t wall, const std::array<int32_t, N>& targets, Random& rng) {
    int32_t chosen = wall, best = 50;
    for (int32_t t : targets) {
        if (t == wall) continue;
        const std::optional<bool> valid = ValidWallTarget(b, t);
        if (!valid) return H3_REFUSED;
        if (!*valid) continue;
        const int32_t distance = std::abs(t - wall);
        if (distance > best) continue;
        if (distance == best && rng.Range(1, kPercentMax) > kPercentMax / 2) continue;
        best = distance;
        chosen = t;
    }
    return chosen;
}

// attackWall(wall, ballistics): one shot.
bool Shot(Battle& b, StackRef self, int32_t wall, const game::BallisticsLevel& level,
          const uint8_t (&columns)[kHexRows], Random& rng) {
    int32_t roll = rng.Range(1, kPercentMax);
    int32_t levels = 0;
    const int8_t chances[2] = {int8_t(level.noDamage), int8_t(level.oneDamage)};
    for (; levels < 2; ++levels) {
        roll -= chances[levels];
        if (roll <= 0) break;
    }
    int32_t chance;
    switch (wall) {
    case kTargetUpperTower:
    case kTargetLowerTower: chance = int8_t(level.tower); break;
    case kTargetKeep: chance = int8_t(level.keep); break;
    case kTargetGate: chance = int8_t(level.gate); break;
    default: chance = int8_t(level.wall); break;
    }
    if (rng.Range(1, kPercentMax) > chance) {
        const std::optional<int32_t> t = ChooseWallTarget(b, wall, kMissWallTargets, rng);
        if (!t) return false;
        wall = *t;
    }
    // army::attackWall(wall, levelsDestroyed) GOG 0x445fd0: a quick combat only damages the wall; a shown battle
    // animates the shot (the view's WallShot: damageWall on the explosion's frame 5 unless the shot missed) and then
    // cancels the shooter's Berserk. Inlined here: army::cancelSpellType(1) 0x4444d0 (cancelIndividualSpell(Berserk)).
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (Shown(b))
    if (!Shown(b)) return DamageWall(b, wall, levels, columns);
    if (wall < 0 || wall >= kWallTargetCount) return false;  // s_wallTargets read out of range
    bool damaged = true;
    if (!b.view->WallShot(self, wall, levels, [&] { damaged = DamageWall(b, wall, levels, columns); })) return false;
    if (!damaged) return false;
    return CancelSpellType(b, self, kCancelBerserk);
}

}  // namespace

int32_t TargetWallIndex(int32_t hex) {
    for (int32_t i = 0; i < kWallTargetCount; ++i)
        if (kWallTargets[size_t(i)].targetHex == hex) return i;
    return -1;
}

std::optional<bool> ValidWallTarget(const Battle& b, int32_t wall) {
    if (wall < 0 || wall >= kWallTargetCount) return H3_REFUSED;
    if ((wall == kTargetUpperTower || wall == kTargetLowerTower) && b.field.siege < kSiegeCastle) return false;
    if (wall == kTargetKeep && b.field.siege < kSiegeCitadel) return false;
    return b.wallLevel[size_t(kWallTargets[size_t(wall)].wall)] > 0;
}

bool DamageWall(Battle& b, int32_t wall, int32_t damage, const uint8_t (&columns)[kHexRows]) {
    if (damage <= 0) return true;
    if (wall < 0 || wall >= kWallTargetCount) return false;
    const WallTarget& t = kWallTargets[size_t(wall)];
    int32_t strength = b.wallLevel[size_t(t.wall)] - damage;
    if (strength < 0) strength = 0;
    if (strength == 0) {
        auto silence = [&](int archer, int section) {
            const int32_t slot = b.towers[size_t(archer)].armySlot;
            b.wallLevel[size_t(section)] = 0;
            b.wallFrame[size_t(section)] = 0;
            if (slot < 0 || slot >= kStacksPerSide) return false;
            BattleStack& tower = b.stacks[1][size_t(slot)];
            if (mod::EarthquakeKeepsStack(tower.sideIndex)) return true;  // SoD_SP: 0x465656
            tower.info.flags |= kImmobilized;
            return true;
        };
        switch (wall) {
        case kTargetUpperWall:
        case kTargetMidUpperWall:
        case kTargetMidLowerWall:
        case kTargetLowerWall: {
            if (t.blockedRow < 0 || t.blockedRow >= kHexRows) return false;
            const int32_t hex = columns[t.blockedRow];
            if (hex >= kHexCount) return false;
            b.field.obstacleBits[size_t(hex)] &= uint8_t(~kHexBlocked);
            break;
        }
        case kTargetGate: b.field.siegeKind = kDrawbridgeGone; break;
        case kTargetUpperTower:
            if (!silence(kArcherUpper, kWallUpperTowerCover)) return false;
            break;
        case kTargetLowerTower:
            if (!silence(kArcherLower, kWallLowerTowerCover)) return false;
            break;
        case kTargetKeep:
            if (!silence(kArcherKeep, kWallMainBuildingCover)) return false;
            break;
        default: break;
        }
    }
    b.wallLevel[size_t(t.wall)] = strength;
    b.wallFrame[size_t(t.wall)] = strength == 0 ? 0 : 1;
    return true;
}

std::optional<bool> AttackWall(Battle& b, StackRef self, int32_t hex, const std::vector<game::BallisticsLevel>& ballistics,
                               const uint8_t (&columns)[kHexRows], Random& rng) {
    if (!Runs(b) || self.Null() || self.Bad()) return H3_REFUSED;
    b.activeStack = StackRef{};
    if (!TurnOffHighlighter(b)) return H3_REFUSED;
    int32_t wall = TargetWallIndex(hex);
    const BattleStack& s = b.At(self);
    int32_t level;
    switch (s.type) {
    case kCatapultType: {
        const game::HeroState* hero = Controller(s, b.field);
        if (!hero) return H3_REFUSED;  // the controlling hero through NULL
        level = hero->secSkill[kBallisticsSkill];
        break;
    }
    case kCyclops: level = 1; break;
    case kCyclopsKing: level = 2; break;
    default:
        // The source leaves the level unset; the exe's code keeps it in the argument's slot, which holds the wall
        // index by then (GOG 0x445d6c, 0x445dba): a creature other than the catapult and the cyclopes (a hacked type
        // whose record has the wall-attack bit) shoots with the ballistics row of the wall's index.
        level = wall;
        break;
    }
    // The ballistics table (GOG 0x698a58 through the pointer 0x679c84, filled from BALLIST.TXT) lies in .bss (the .data
    // file bytes end at 0x692000): a level past its rows (a hacked Ballistics skill, a wall index 4..7) or before it
    // reads run-time memory: refused (OU-3).
    if (level < 0 || size_t(level) >= ballistics.size()) return H3_REFUSED;
    if (wall < 0) return H3_REFUSED;  // the tables are read at -1
    const game::BallisticsLevel& row = ballistics[size_t(level)];
    const int32_t shots = int8_t(row.shots);
    for (int32_t i = 0; i < shots; ++i) {
        if (!Shot(b, self, wall, row, columns, rng)) return H3_REFUSED;
        if (i + 1 < shots) {
            const std::optional<bool> valid = ValidWallTarget(b, wall);
            if (!valid) return H3_REFUSED;
            if (!*valid) {
                const std::optional<int32_t> t = ChooseWallTarget(b, wall, kAllWallTargets, rng);
                if (!t) return H3_REFUSED;
                wall = *t;
                const std::optional<bool> again = ValidWallTarget(b, wall);
                if (!again) return H3_REFUSED;
                if (!*again) break;
            }
        }
    }
    b.activeStack = self;
    return true;
}

namespace {
constexpr int32_t kWallSectionCount = 18, kWallUpperTower = 5, kWallLowerTower = 13, kWallMainBuilding = 14;
constexpr int32_t kTextWallDestroyed = 155, kTextWallStatus = 156;
constexpr int32_t kFortificationCitadel = kSiegeCitadel, kFortificationCastle = kSiegeCastle;

// formatString GOG 0x50c600: vsprintf into a string.
std::string FormatTower(const char* format, ...) {
    va_list args;
    va_start(args, format);
    char buf[4096];
    const int n = std::vsnprintf(buf, sizeof buf, format, args);
    va_end(args);
    return n < 0 ? std::string() : std::string(buf, size_t(n) < sizeof buf ? size_t(n) : sizeof buf - 1);
}
}  // namespace

std::optional<std::string> TowerString(const Battle& b, int32_t wall, int32_t archers, int32_t skill,
                                       const std::vector<game::WallSection>& walls, const GeneralText& general) {
    if (!b.field.hasTown) return H3_REFUSED;  // m_defendingTown->m_type through a null town
    if (wall < 0 || wall >= kWallSectionCount || b.field.townType > Raw(TownType::Conflux)) return H3_REFUSED;
    const size_t at = size_t(b.field.townType) * kWallSectionCount + size_t(wall);
    if (at >= walls.size()) return H3_REFUSED;
    const std::string& name = walls[at].name;
    if (b.wallLevel[size_t(wall)] <= 0)
        return FormatTower((general ? general(kTextWallDestroyed) : std::string()).c_str(), name.c_str());
    return FormatTower((general ? general(kTextWallStatus) : std::string()).c_str(), name.c_str(), skill, archers * 2,
                       archers * 3);
}

std::optional<bool> ViewCastleBallistaText(const Battle& b, const std::vector<game::WallSection>& walls,
                                           const GeneralText& general, std::string& text) {
    if (b.field.siege < kFortificationCitadel) return false;
    if (!b.field.hasTown) return H3_REFUSED;  // calcNumLevelArchers on a null town
    game::TownState town;  // town::calcNumLevelArchers over the battle's town masks
    town.buildable = b.field.townLegal;
    town.built = b.field.townBuilt;
    int32_t archers = 0, skill = 0;
    game::CalcNumLevelArchers(town, archers, skill);
    std::optional<std::string> keep = TowerString(b, kWallMainBuilding, archers, skill, walls, general);
    if (!keep) return H3_REFUSED;
    text = *keep;
    if (b.field.siege >= kFortificationCastle) {
        for (const int32_t wall : {kWallUpperTower, kWallLowerTower}) {
            const std::optional<std::string> tower = TowerString(b, wall, (archers + 1) / 2, skill, walls, general);
            if (!tower) return H3_REFUSED;
            text += *tower;
        }
    }
    // ui only: normalDialog GOG 0x4f6570 - the caller shows it (CombatManager::ViewCastleBallista's world dialog).
    return true;
}

}  // namespace h3::combat
