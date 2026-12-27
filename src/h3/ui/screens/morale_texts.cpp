#include "h3/ui/screens/morale_texts.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>

#include "h3/map/player_record.h"
#include "h3/mod/options.h"
#include "h3/game/hero_state.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/screen.h"

namespace h3::ui::screens {

namespace {

using combat::CombatContext;
using combat::LuckMoraleWorld;
using combat::TownBuildings;
using game::HeroState;

enum : int32_t {
    kCursedGround = 2, kHolyGround = 3, kEvilFog = 4, kCloverField = 5,  // magic terrains
    kTextCheatMaximum = 438,                                              // GENERAL_TEXT_CHEAT_MAXIMUM
    kTavern = 5, kExtra0 = 21, kExtra1 = 22, kGrail = 26,                 // buildings
    kCastle = 0, kRampart = 1,                                            // towns
    kAngel = 0x0c, kArchangel = 0x0d, kDevil = 0x36, kArchDevil = 0x37, kBoneDragon = 0x44, kGhostDragon = 0x45,
    kMinotaur = 0x4e, kMinotaurKing = 0x4f, kHalfling = 0x8a,
    kSpiritOfOppression = 0x54, kHourglass = 0x55,
};
constexpr uint32_t kNoMorale = 0x20000, kUndead = 1u << 18;  // creature attributes

// formatString GOG 0x50c600: vsprintf into its static 512-byte buffer. nullopt: a text past the buffer (the original
// writes over the data after it).
std::optional<std::string> FormatString(const char* format, ...) {
    char buffer[4096];
    va_list args;
    va_start(args, format);
    const int n = std::vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    if (n < 0 || n >= 512) return std::nullopt;
    return std::string(buffer, size_t(n));
}

bool Wears(const HeroState& h, int artifact, const CombatContext& c) {
    return game::WearsArtifact(h, artifact, *c.tables);
}

// armyGroup::isMember GOG 0x44ab80.
bool IsMember(const int32_t* types, int32_t creature) {
    for (int i = 0; i < 7; ++i)
        if (types[i] == creature) return true;
    return false;
}

// The owner's first town of the type with the Grail (hasBuilding(26, true)). nullopt: an owner whose record is unknown, a
// town entry -1 (a null town) or past the towns, or a slot past the list that is unknown memory (a hacked count reads
// the record's next fields: map::PlayerTownAt).
std::optional<bool> OwnsGrailTown(const HeroState& h, uint8_t type, const LuckMoraleWorld& w) {
    if (h.owner < 0) return false;
    // An owner 8..127 (QR1-T12a): m_players[owner] over the hero records (combat::OwnerTownCount / OwnerTownAt).
    const std::optional<int8_t> count = combat::OwnerTownCount(w, h.owner);
    if (!count) return std::nullopt;
    for (int i = 0; i < *count; ++i) {
        const std::optional<int8_t> slot = combat::OwnerTownAt(w, h.owner, i);
        if (!slot) return std::nullopt;
        const int8_t idx = *slot;
        if (idx < 0 || size_t(idx) >= w.towns.size()) return std::nullopt;
        const TownBuildings& town = w.towns[size_t(idx)];
        if (combat::TownHasBuilding(town, kGrail, true, *w.masks) && town.type == type) return true;
    }
    return false;
}

// The tail of both hero descriptions: the Grail's line and "other modifiers" (the value less what was listed).
bool HeroTail(std::string& result, int32_t listed, int32_t value, uint8_t grailTown, int lessLine, int moreLine,
              const std::function<const char*(int)>& lines, const HeroState& h, const MoraleTexts& t,
              const LuckMoraleWorld& w) {
    const std::optional<bool> grail = OwnsGrailTown(h, grailTown, w);
    if (!grail) return false;
    if (*grail) {
        const std::optional<std::string> s = FormatString("\x0A%s +2", t.buildingName(grailTown, kGrail));
        if (!s) return false;
        result += *s;
        listed += 2;
    }
    const int32_t other = value - listed;
    if (other != 0) {
        const std::optional<std::string> s = FormatString(lines(other < 0 ? lessLine : moreLine), std::abs(other));
        if (!s) return false;
        result += *s;
    }
    return true;
}

// game::getAlignment(creature): -1 for the base elementals on Restoration of Erathia maps, else the creature's town.
int32_t Alignment(int32_t creature, const CombatContext& c) {
    if (c.mapKind == 0 && creature >= 0x70 && creature <= 0x73) return -1;
    return (*c.creatures)[size_t(creature)].town;
}

}  // namespace

MoraleTexts MoraleTextsOf(const ScreenWorld& w) {
    MoraleTexts t;
    const game::GameTexts& texts = w.db->texts;
    t.moraleInfo = [&texts](int line) { return ArrayText(texts, 7, line); };
    t.luckInfo = [&texts](int line) { return ArrayText(texts, 6, line); };
    t.general = [&w](int line) { return w.General(line); };
    t.buildingName = [&texts](int town, int building) { return BuildingName(texts, town, building); };
    t.armyName = [&w](int creature, int count) { return ArmyName(w, creature, count); };
    t.artifactName = [&w](int artifact) {
        const auto& a = *w.heroTables->artifacts;
        return artifact >= 0 && size_t(artifact) < a.size() ? a[size_t(artifact)].name.c_str() : "";
    };
    return t;
}

std::optional<std::string> HeroMoraleDescription(const HeroState& h, const MoraleTexts& t, const CombatContext& c,
                                                 const LuckMoraleWorld& w) {
    int32_t morale = 0;
    std::string result;
    if (h.flags & 0x800000u) {
        result = t.general(kTextCheatMaximum);
        morale += 500;
    }
    struct Item {
        int artifact, line, value;
    };
    static const Item kArtifacts[] = {{108, 26, 3}, {45, 4, 1}, {0x31, 5, 1}, {50, 6, 1}, {51, 7, 1}};
    for (const Item& a : kArtifacts)
        if (Wears(h, a.artifact, c)) {
            result += t.moraleInfo(a.line);
            morale += a.value;
        }
    struct Flag {
        uint32_t bit;
        int line, value;
    };
    static const Flag kFlags[] = {{0x2000000, 8, 1}, {0x4, 9, 1},    {0x80, 10, 1},  {0x100, 11, 1},
                                  {0x4000000, 12, 2}, {0x400, 13, -1}, {0x200, 14, -1}, {0x40, 15, 1},
                                  {0x800, 16, -1},   {0x10000, 17, 1}, {0x4000, 18, 1}, {0x200000, 19, -3}};
    for (const Flag& f : kFlags)
        if (h.flags & f.bit) {
            result += t.moraleInfo(f.line);
            morale += f.value;
        }
    for (int level = 1; level <= 3; ++level)  // Leadership: exactly basic, advanced or expert
        if (h.secSkill[6] == level) {
            result += t.moraleInfo(19 + level);
            morale += level;
        }
    const std::optional<int32_t> value = combat::HeroMoraleBonus(h, nullptr, false, false, c, w);  // getMorale(0, 0, 0)
    if (!value) return std::nullopt;
    if (!HeroTail(result, morale, *value, kCastle, 24, 25, t.moraleInfo, h, t, w)) return std::nullopt;
    return result;
}

std::optional<std::string> HeroLuckDescription(const HeroState& h, const MoraleTexts& t, const CombatContext& c,
                                               const LuckMoraleWorld& w) {
    int32_t luck = 0;
    std::string result;
    if (h.flags & 0x400000u) {
        result = t.general(kTextCheatMaximum);
        luck += 500;
    }
    struct Item {
        int artifact, line, value;
    };
    static const Item kArtifacts[] = {{108, 21, 3}, {45, 4, 1}, {46, 5, 1}, {47, 6, 1}, {48, 7, 1}};
    for (const Item& a : kArtifacts)
        if (Wears(h, a.artifact, c)) {
            result += t.luckInfo(a.line);
            luck += a.value;
        }
    if (h.flags & 0x8) {
        result += t.luckInfo(8);
        luck += 2;
    }
    if (h.flags & 0x10) {
        result += t.luckInfo(9);
        ++luck;
    }
    struct Signed {
        uint32_t bit;
        const char* sign;
        int value;
    };
    static const Signed kSigned[] = {{0x20, "-1", -1}, {0x8000000, "+1", 1}, {0x10000000, "+2", 2}, {0x20000000, "+3", 3}};
    for (const Signed& f : kSigned)
        if (h.flags & f.bit) {
            const std::optional<std::string> s = FormatString(t.luckInfo(10), f.sign);
            if (!s) return std::nullopt;
            result += *s;
            luck += f.value;
        }
    struct Flag {
        uint32_t bit;
        int line, value;
    };
    static const Flag kFlags[] = {{0x1000, 11, -2}, {0x2000, 12, 1}, {0x8000, 13, 1}, {0x10000, 14, 1}};
    for (const Flag& f : kFlags)
        if (h.flags & f.bit) {
            result += t.luckInfo(f.line);
            luck += f.value;
        }
    for (int level = 1; level <= 3; ++level)  // Luck: exactly basic, advanced or expert
        if (h.secSkill[9] == level) {
            result += t.luckInfo(14 + level);
            luck += level;
        }
    const std::optional<int32_t> value = combat::HeroLuckBonus(h, nullptr, false, false, c, w);  // getLuck(0, 0, 0)
    if (!value) return std::nullopt;
    if (!HeroTail(result, luck, *value, kRampart, 19, 20, t.luckInfo, h, t, w)) return std::nullopt;
    return result;
}

std::optional<std::string> GroupMoraleDescription(const int32_t types[7], int32_t creature, int32_t morale,
                                                  const HeroState* ownerHero, const TownBuildings* ownerTown,
                                                  const HeroState* otherHero, const int32_t* otherTypes,
                                                  int32_t magicTerrain, bool groupAlignments, const MoraleTexts& t,
                                                  const CombatContext& c, const LuckMoraleWorld& w) {
    if (magicTerrain == kCursedGround) return std::string(t.moraleInfo(27));
    if (creature < 0 || size_t(creature) >= c.creatures->size()) return std::nullopt;  // akCreatureTypeTraits unchecked
    if ((*c.creatures)[size_t(creature)].flags & kNoMorale) return std::string(t.moraleInfo(28));
    const std::optional<int32_t> current0 =
        combat::GroupMorale(types, ownerHero, ownerTown, otherHero, otherTypes, false, groupAlignments, false, c, w);
    if (!current0) return std::nullopt;
    int32_t current = *current0;
    std::string result;
    if (ownerHero) {
        const std::optional<std::string> d = HeroMoraleDescription(*ownerHero, t, c, w);
        if (!d) return std::nullopt;
        result = *d;
    }
    if (magicTerrain == kHolyGround || magicTerrain == kEvilFog) {
        // The alignment's byte selector (0..2 good, 3..5 evil, 6..8 neutral; outside 0..8 none). The lines are the
        // asm's (GOG 0x44bae0, 0x44baef, 0x44bb49, 0x44bb58): homm3-decomp's source has 38/39 and 40/41 swapped.
        const int32_t a = Alignment(creature, c);
        const bool good = a >= 0 && a <= 2, evil = a >= 3 && a <= 5;
        if (magicTerrain == kHolyGround) {
            if (good) {
                --morale;
                result += t.moraleInfo(38);
            } else if (evil) {
                ++morale;
                result += t.moraleInfo(39);
            }
        } else {
            if (good) {
                ++morale;
                result += t.moraleInfo(41);
            } else if (evil) {
                --morale;
                result += t.moraleInfo(40);
            }
        }
    }
    int8_t towns[10];
    const std::optional<int32_t> n0 = combat::GroupAlignments(types, towns, c, w.mapKind);
    if (!n0) return std::nullopt;
    int32_t n = *n0;
    if (groupAlignments) {
        // getAngelicAllianceAlignments: Castle, Rampart, Tower, Fortress and Stronghold count as one.
        constexpr uint32_t kGrouped = (1u << 0) | (1u << 1) | (1u << 2) | (1u << 6) | (1u << 7);
        int32_t grouped = 0;
        for (int a = 0; a < 9; ++a)
            if (towns[a + 1] > 0 && (kGrouped & (1u << a))) ++grouped;
        if (grouped > 1) n += 1 - grouped;
    }
    if (n >= 3) {
        const std::optional<std::string> s = FormatString(t.moraleInfo(29), n, n >= 5 ? -3 : 2 - n);
        if (!s) return std::nullopt;
        result += *s;
    } else if (n == 1) {
        result += t.moraleInfo(30);
    }
    const std::optional<bool> undead = combat::HasSomeUndead(types, c);
    if (!undead) return std::nullopt;
    if (*undead) result += t.moraleInfo(31);
    auto named = [&](int line, int32_t type) -> bool {
        const std::optional<std::string> s = FormatString(t.moraleInfo(line), t.armyName(type, 2));
        if (!s) return false;
        result += *s;
        return true;
    };
    if (IsMember(types, kAngel) || IsMember(types, kArchangel)) {
        if (!named(32, IsMember(types, kArchangel) ? kArchangel : kAngel)) return std::nullopt;
    }
    if (otherTypes) {
        int32_t dragon = -1;
        if (IsMember(otherTypes, kBoneDragon)) dragon = kBoneDragon;
        if (IsMember(otherTypes, kGhostDragon)) dragon = kGhostDragon;
        if (dragon != -1 && !named(33, dragon)) return std::nullopt;
    }
    if (ownerTown) {
        if (combat::TownHasBuilding(*ownerTown, kTavern, false, *w.masks)) {
            const std::optional<std::string> s = FormatString("\n%s +1", t.buildingName(ownerTown->type, kTavern));
            if (!s) return std::nullopt;
            result += *s;
        }
        if (ownerTown->type == kCastle && combat::TownHasBuilding(*ownerTown, kExtra1, true, *w.masks)) {
            const std::optional<std::string> s = FormatString("\n%s +2", t.buildingName(kCastle, kExtra1));
            if (!s) return std::nullopt;
            result += *s;
        }
    }
    if ((creature == kMinotaur || creature == kMinotaurKing) && current < 1) {
        if (!named(35, creature)) return std::nullopt;
        current = 1;
    }
    if (((ownerHero && Wears(*ownerHero, kSpiritOfOppression, c)) ||
         (otherHero && Wears(*otherHero, kSpiritOfOppression, c))) &&
        current > 0) {
        const std::optional<std::string> s = FormatString(t.moraleInfo(34), t.artifactName(kSpiritOfOppression));
        if (!s) return std::nullopt;
        result = *s;  // replaces every line before it
        current = 0;
    }
    morale -= current;
    if (morale) {
        const std::optional<std::string> s = FormatString(t.moraleInfo(36), morale);
        if (!s) return std::nullopt;
        result += *s;
    }
    return result;
}

std::optional<std::string> GroupLuckDescription(int32_t creature, int32_t luck, const HeroState* ourHero,
                                                const TownBuildings* ourTown, const HeroState* enemyHero,
                                                const int32_t* enemyTypes, int32_t magicTerrain, const MoraleTexts& t,
                                                const CombatContext& c, const LuckMoraleWorld& w) {
    if (magicTerrain == kCursedGround) return std::string(t.luckInfo(22));
    if ((ourHero && Wears(*ourHero, kHourglass, c)) || (enemyHero && Wears(*enemyHero, kHourglass, c)))
        return FormatString(t.luckInfo(23), t.artifactName(kHourglass));
    const std::optional<int32_t> current0 =
        combat::GroupLuck(ourHero, ourTown, enemyHero, enemyTypes, false, false, c, w);
    if (!current0) return std::nullopt;
    int32_t current = *current0;
    std::string result;
    if (ourHero) {
        const std::optional<std::string> d = HeroLuckDescription(*ourHero, t, c, w);
        if (!d) return std::nullopt;
        result = *d;
    }
    if (magicTerrain == kCloverField) {
        if (c.mapKind != 0 || creature < 0x70 || creature > 0x73) {  // RoE's base elementals are neutral: none
            // akCreatureTypeTraits[creature].town unchecked.
            if (creature < 0 || size_t(creature) >= c.creatures->size()) return std::nullopt;
            const int32_t a = (*c.creatures)[size_t(creature)].town;
            if (a >= 6 && a <= 8) {  // Stronghold, Fortress, Conflux
                luck -= 2;
                result += t.luckInfo(24);
            }
        }
    }
    if (enemyTypes) {
        int32_t devil = -1;
        if (IsMember(enemyTypes, kDevil)) devil = kDevil;
        if (IsMember(enemyTypes, kArchDevil)) devil = kArchDevil;
        if (devil != -1) {
            const std::optional<std::string> s = FormatString(t.moraleInfo(33), t.armyName(devil, 2));
            if (!s) return std::nullopt;
            result += *s;
        }
    }
    if (ourTown && ourTown->type == kRampart && combat::TownHasBuilding(*ourTown, kExtra0, true, *w.masks)) {
        const std::optional<std::string> s = FormatString("\n%s +2", t.buildingName(kRampart, kExtra0));
        if (!s) return std::nullopt;
        result += *s;
    }
    if (creature == kHalfling && current < 1) {
        const std::optional<std::string> s = FormatString(mod::ExeTexts().alwaysLucky.c_str(), t.armyName(creature, 2));
        if (!s) return std::nullopt;
        result += *s;
        current = 1;
    }
    luck -= current;
    if (luck) {
        const std::optional<std::string> s = FormatString(t.moraleInfo(36), luck);
        if (!s) return std::nullopt;
        result += *s;
    }
    return result;
}

// game::showMoraleInfo GOG 0x4f32a0.
std::optional<InfoBox> MoraleInfoBox(const HeroState& h, const MoraleTexts& t, const CombatContext& c,
                                     const LuckMoraleWorld& w) {
    // hero::getMorale(0, 0, 1).
    const std::optional<int32_t> morale = combat::HeroMoraleBonus(h, nullptr, false, true, c, w);
    if (!morale) return std::nullopt;
    InfoBox box;
    const int line = *morale > 0 ? 0 : *morale == 0 ? 1 : 2;
    box.icon = 14 + line;
    const std::optional<std::string> head = FormatString(t.moraleInfo(3), t.moraleInfo(line));
    if (!head) return std::nullopt;
    const std::optional<std::string> modifiers = HeroMoraleDescription(h, t, c, w);
    if (!modifiers) return std::nullopt;
    box.text = *head + (modifiers->empty() ? std::string(t.moraleInfo(23)) : *modifiers);
    return box;
}

// game::showLuckInfo GOG 0x4f3540.
std::optional<InfoBox> LuckInfoBox(const HeroState& h, const MoraleTexts& t, const CombatContext& c,
                                   const LuckMoraleWorld& w) {
    // hero::getLuck(0, 0, 1).
    const std::optional<int32_t> luck = combat::HeroLuckBonus(h, nullptr, false, true, c, w);
    if (!luck) return std::nullopt;
    InfoBox box;
    const int line = *luck > 0 ? 0 : *luck == 0 ? 1 : 2;
    box.icon = 11 + line;
    char text[4096];
    const int n = std::snprintf(text, sizeof text, t.luckInfo(3), t.luckInfo(line));  // sprintf into g_text
    if (n < 0 || n >= 768) return std::nullopt;
    const std::optional<std::string> modifiers = HeroLuckDescription(h, t, c, w);
    if (!modifiers) return std::nullopt;
    box.text = std::string(text, size_t(n)) + (modifiers->empty() ? std::string(t.luckInfo(18)) : *modifiers);
    if (box.text.size() >= 768) return std::nullopt;  // strcat past g_text
    return box;
}

}  // namespace h3::ui::screens
