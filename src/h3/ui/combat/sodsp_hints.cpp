// SoD_SP's combat hint line (sodsp_hints.h).
#include "h3/ui/combat/sodsp_hints.h"

#include <cstdio>
#include <optional>

#include "h3/adv/hero_magic.h"
#include "h3/combat/cast_spell.h"
#include "h3/combat/damage.h"
#include "h3/combat/human.h"
#include "h3/combat/turn.h"
#include "h3/mod/options.h"
#include "h3/ui/combat/sodsp_sort.h"

namespace h3::ui {

bool& SodSpColorTags() {
    static bool drawn = false;
    return drawn;
}

// The colour tags are drawn by H3.TextColor's port (Options::Hd::textColors); without it the game's own highlight.
std::string SodSpColorTag(const std::string& color) {
    return SodSpColorTags() || mod::Current().hd.textColors ? "{~" + color + "}" : "{";
}

namespace {

using combat::Battle;
using combat::BattleStack;
using combat::StackRef;
using content::SpellId;
using S = mod::Options::SodSp;

constexpr int32_t kRowLetter = 'A';          // the cell's row as a letter
constexpr int32_t kLastPlayColumn = 15;      // the columns 1..15 of the field
constexpr int32_t kEndRowLetter = 'M';  // rows below 'M' (0x4d)

enum : int32_t {
    kMagicArrow = Raw(SpellId::MagicArrow), kIceBolt = Raw(SpellId::IceBolt),
    kLightningBolt = Raw(SpellId::LightningBolt), kImplosion = Raw(SpellId::Implosion),
    kTitansBolt = Raw(SpellId::TitansLightningBolt),
    kCure = Raw(SpellId::Cure), kResurrection = Raw(SpellId::Resurrection), kAnimateDead = Raw(SpellId::AnimateDead),
    kBlind = Raw(SpellId::Blind), kStone = Raw(SpellId::Stone),
    kParalyze = Raw(SpellId::Paralyze),
};

std::string Tag(const std::string& color) { return SodSpColorTag(color); }
std::string Num(int32_t v) { return std::to_string(v); }
std::string CellName(int32_t row, int32_t column) { return std::string(1, char(row + kRowLetter)) + Num(column); }

bool PlayCell(int32_t row, int32_t column) {
    return uint32_t(column - 1) < uint32_t(kLastPlayColumn) && row + kRowLetter < kEndRowLetter;
}

// The creatures `damage` kills of a stack whose top one has `top` hit points left.
int32_t Kills(int32_t damage, int32_t top, int32_t hitPoints) {
    int32_t n = 0;
    if (damage >= top) {
        n = 1;
        damage -= top;
    }
    if (damage > 0) n += damage / hitPoints;
    return n;
}

// The hexcell's getArmy 0x4e7230 as the handlers call it; none off the grid.
const BattleStack* StackAt(const Battle& b, int32_t hex) {
    if (hex < 0 || hex >= combat::kHexCount || b.field.cellSide[size_t(hex)] < 0) return nullptr;
    const StackRef r = combat::CellStack(b, hex);
    return r.Null() || r.Bad() ? nullptr : &b.At(r);
}

// One stack in the order of moves (32 bytes in the DLL).
struct MoveEntry {
    int32_t index = 0, speed = 0, side = 0, group = 0;
};
// The entry's group, first to last.
enum : int32_t {
    kActing = 1, kToMove = 2, kLater = 3, /* waited: 4 */ kDone = 5, kCannotMove = 6, kDead = 7,
};

// The comparator 0x1000b320: 10 for different speeds outside the groups 2..5, whichever comes first.
int32_t CompareMoves(const MoveEntry& a, const MoveEntry& b) {
    if (a.group != b.group) return a.group - b.group;
    if (a.speed == b.speed) return a.index - b.index;
    if (a.group == kToMove || a.group == kDone) return b.speed - a.speed;
    if (a.group == kLater || a.group == kLater + 1) return a.speed - b.speed;
    return 10;
}

// " {~HitPoints}<n>hp}" and " [{~MoveSequence}<n>}]" of a stack.
std::string StackParts(const Battle& b, const BattleStack& s, int32_t top) {
    std::string out;
    const S& o = mod::Current().sodsp;
    if (o.showHitPoints) {
        out += " " + Tag(o.colorHitPoints) + Num(top) + SodSpTexts().hitPoints + "}";
        mod::NoteChange("ShowHitPoints");
    }
    if (o.showMoveSequence) {
        const int32_t index = s.side * combat::kStacksPerSide + s.sideIndex;
        const std::array<int32_t, kSodSpMoveEntries> order = SodSpMoveSequence(b);
        // The DLL reads its stack past the 42 entries for an index outside; no stack of a battle has one.
        const int32_t place = index >= 0 && index < kSodSpMoveEntries ? order[size_t(index)] : 0;
        out += " [" + Tag(o.colorMoveSequence) + Num(place) + "}]";
        mod::NoteChange("ShowMoveSequence");
    }
    return out;
}

}  // namespace

SodSpHintTexts& SodSpTexts() {
    static SodSpHintTexts t;
    return t;
}

SodSpDamageRange& SodSpDamage() {
    static SodSpDamageRange r;
    return r;
}

void SodSpCaptureDamage(const Battle& b, const BattleStack& attacker, int32_t& low, int32_t& high) {
    constexpr uint32_t kStrikesTwice = 0x8000;
    if (!mod::SodSpLoaded()) return;
    if (attacker.info.flags & kStrikesTwice) {
        if (b.lastCommand == combat::kCommandShoot || b.lastCommand == combat::kCommandShootPenalty)
            low = int32_t(uint32_t(low) * 2);
        high = int32_t(uint32_t(high) * 2);
        mod::NoteChange("SoD_SP loaded: the damage of two strikes");
    }
    SodSpDamage() = {low, high};
}

std::array<int32_t, kSodSpMoveEntries> SodSpMoveSequence(const Battle& b) {
    constexpr uint32_t kWaited = 0x1000000, kSecondWait = 0x2000000, kActed = 0x4000000;
    std::array<MoveEntry, kSodSpMoveEntries> v{};
    for (int32_t i = 0; i < kSodSpMoveEntries; ++i) {
        const int32_t side = i / combat::kStacksPerSide, slot = i % combat::kStacksPerSide;
        const BattleStack& s = b.stacks[size_t(side)][size_t(slot)];
        MoveEntry& e = v[size_t(i)];
        e.index = i;
        e.speed = combat::StackSpeed(s);
        e.side = s.side;
        const bool held = s.spellDuration[kStone] > 0 || s.spellDuration[kParalyze] > 0 || s.spellDuration[kBlind] > 0;
        e.group = kLater;
        if (s.info.speed > 0 && !held) {
            const uint32_t late = (uint32_t(b.waitPhase) + ((s.info.flags & kSecondWait) ? 1u : 0u)) * 2 + 2 -
                                  ((s.info.flags & kWaited) ? 1u : 0u);
            e.group = late >= uint32_t(kToMove) ? int32_t(late) : int32_t(kToMove);
        }
        if (s.info.flags & kActed) e.group = kDone;
        if (e.speed == 0 || held) e.group = kCannotMove;
        if (s.count == 0) e.group = kDead;
        if (b.activeStack.side == side && b.activeStack.index == slot) e.group = kActing;
    }
    RuntimeSort(v, CompareMoves);
    // Equal speeds: the sides take turns, the lower slot of a side first.
    std::array<int32_t, kSodSpMoveEntries> out{};
    for (int32_t i = 1; i < kSodSpMoveEntries; ++i) {
        int32_t p = i;
        for (int32_t j = i + 1; j < kSodSpMoveEntries; ++j) {
            const MoveEntry& other = v[size_t(j)];
            if (v[size_t(p)].group != other.group) continue;
            if (v[size_t(p)].side == other.side && uint32_t(v[size_t(p)].index) > uint32_t(other.index) &&
                v[size_t(p)].speed == other.speed)
                p = j;
            if (v[size_t(p)].speed == other.speed && v[size_t(p)].side == v[size_t(i - 1)].side &&
                v[size_t(p)].side != other.side)
                p = j;
        }
        std::swap(v[size_t(i)], v[size_t(p)]);
        // SoD_SP reads the index through a pointer to where the chosen entry was, so after a swap the place goes to the
        // entry put there (its own place overwrites it later) and the chosen stack keeps 0.
        out[size_t(v[size_t(p)].index)] = i;
    }
    return out;
}

std::string SodSpCombatHint(const std::string& text, const Battle& b) {
    if (!mod::SodSpLoaded()) return text;
    const S& o = mod::Current().sodsp;
    const SodSpHintTexts& t = SodSpTexts();
    const int32_t hover = b.lastCellIndex;
    const int32_t column = hover % combat::kHexColumns, row = hover / combat::kHexColumns;
    const bool cell = PlayCell(row, column);
    std::string s = text;
    const size_t paren = s.rfind(')');
    if (paren != std::string::npos) s.resize(paren);
    SodSpDamageRange& d = SodSpDamage();
    const BattleStack* target = cell ? StackAt(b, hover) : nullptr;
    if (target) {
        const int32_t top = target->info.hitPoints - target->healthLost;
        if (d.low != 0 || d.high != 0) {
            // A stack of 0 hit points: the division's fault makes SoD_SP show the game's line.
            if (target->info.hitPoints == 0) return text;
            const int32_t min = Kills(d.low, top, target->info.hitPoints);
            const int32_t max = Kills(d.high, top, target->info.hitPoints);
            const int32_t count = target->count;
            const std::string some = Tag(o.colorKillSome), all = Tag(o.colorKillAll);
            if (min >= count)
                s += ", " + all + t.kill + " " + Num(count) + "})";
            else if (min == max)
                s += ", {" + t.kill + "} " + some + Num(min) + "})";
            else
                s += ", {" + t.kill + "} " + some + Num(min) + "}{" + t.killRange + "}" + (max < count ? some : all) +
                     Num(max < count ? max : count) + "})";
            mod::NoteChange("SoD_SP loaded: the kills in the hint line");
        }
        s += StackParts(b, *target, top);
    }
    if (o.combatCoordinates && cell) {
        s += " " + Tag(o.colorBattleCoord) + "(";
        if (b.lastCommand == combat::kCommandAttack) {
            int32_t to = b.lastMoveToIndex;
            if (!b.activeStack.Null() && (b.At(b.activeStack).info.flags & combat::kDoubleWide))
                to += b.currentActiveSide == 0 ? 1 : -1;
            s += CellName(to / combat::kHexColumns, to % combat::kHexColumns) + "\x97";  // the code page's em dash
        }
        s += CellName(row, column) + ")}";
        mod::NoteChange("CombatCoordinates");
    }
    d = {};
    return s;
}

std::string SodSpSpellHint(const std::string& text, const Battle& b, int32_t spell, int32_t hex,
                           const combat::CombatContext& c) {
    if (!mod::SodSpLoaded() || mod::Multiplayer()) return text;
    const S& o = mod::Current().sodsp;
    const SodSpHintTexts& t = SodSpTexts();
    const int32_t side = b.currentActiveSide;
    const BattleStack* target = nullptr;
    if (spell == kResurrection || spell == kAnimateDead) {
        const std::optional<StackRef> r = combat::ResurrectionTarget(b, spell, side, hex, 0, c);
        if (r && !r->Null() && !r->Bad()) target = &b.At(*r);
    } else {
        target = StackAt(b, hex);
    }
    if (!target || side < 0 || side >= combat::kSides) return text;
    // A faerie dragon casts for a side without a hero too: the level is the magic terrain's, the cells are shown.
    const game::HeroState* hero = b.field.heroes[size_t(side)];
    const std::optional<int32_t> level =
        hero ? adv::SpellExpertise(*hero, spell, b.field.specialTerrain, *c.tables)
             : adv::SpellExpertiseWithoutHero(spell, b.field.specialTerrain, *c.tables);
    const std::optional<int32_t> byLevel = level ? combat::MasteryEffect(c, spell, *level) : std::nullopt;
    if (!byLevel) return text;
    const int32_t effect = (*c.spells)[size_t(spell)].power * b.spellPower[size_t(side)] + *byLevel;
    const int32_t hitPoints = target->info.hitPoints, lost = target->healthLost;
    std::string s = text;
    // " (<v> <what>, {<verb>} {~KillSome}<n>})" for a part of the stack, " (<v> <what>, {~KillAll}<verb> <n>})" all.
    auto result = [&](int32_t v, const std::string& what, const std::string& verb, bool all, int32_t n) {
        s += " (" + Num(v) + " " + what + ", ";
        s += all ? Tag(o.colorKillAll) + verb + " " + Num(n) + "})"
                 : "{" + verb + "} " + Tag(o.colorKillSome) + Num(n) + "})";
        mod::NoteChange("SoD_SP loaded: the spell's result in the hint line");
    };
    switch (spell) {
    case kMagicArrow:
    case kIceBolt:
    case kLightningBolt:
    case kImplosion:
    case kTitansBolt: {
        if (!hero) return text;  // getSpellDamageBonus (0x4e59d0) reads the null hero's artifacts
        const std::optional<int32_t> damage = combat::SpellDamageOnTarget(effect, spell, hero, target, c);
        if (!damage || hitPoints == 0) return text;
        const int32_t kills = Kills(*damage, hitPoints - lost, hitPoints);
        result(*damage, t.damage, t.kill, kills >= target->count, kills < target->count ? kills : target->count);
        break;
    }
    case kCure: {
        if (!hero) return text;
        const std::optional<int32_t> bonus = combat::HeroSpellBonus(*hero, spell, target->info.level, effect, c);
        if (!bonus) return text;
        const int32_t healed = effect + *bonus;
        const bool all = healed > lost;
        s += " (" + Tag(all ? o.colorKillAll : o.colorKillSome) + Num(all ? lost : healed) + " " + t.hpRestored + "})";
        mod::NoteChange("SoD_SP loaded: the spell's result in the hint line");
        break;
    }
    case kResurrection:
    case kAnimateDead: {
        if (!hero) return text;
        const std::optional<int32_t> bonus = combat::HeroSpellBonus(*hero, spell, target->info.level, effect, c);
        if (!bonus || hitPoints == 0) return text;
        const int32_t healed = effect + *bonus;
        const int32_t raised = (healed - lost) / hitPoints + 1, missing = target->startCount - target->count;
        result(healed, t.hpRestored, t.raises, raised >= missing, raised < missing ? raised : missing);
        break;
    }
    default:
        break;
    }
    const int32_t column = hex % combat::kHexColumns, row = hex / combat::kHexColumns;
    if (o.combatCoordinates && PlayCell(row, column)) {
        s += " " + Tag(o.colorBattleCoord) + "(" + CellName(row, column) + ")}";
        mod::NoteChange("CombatCoordinates");
    }
    return s;
}

std::string SodSpTeleportHint(const std::string& text, int32_t hex) {
    if (!mod::SodSp(&S::combatCoordinates) || mod::Multiplayer()) return text;
    mod::NoteChange("CombatCoordinates");
    return text + " " + Tag(mod::Current().sodsp.colorBattleCoord) + "(" +
           CellName(hex / combat::kHexColumns, hex % combat::kHexColumns) + ")}";
}

bool SodSpQuickView(const combat::Battle& b, combat::StackRef stack) {
    if (stack.Null() || stack.Bad() || !mod::SodSp(&S::combatRmbTextbox) || mod::Multiplayer()) return true;
    const int32_t side = b.At(stack).side;
    if (side < 0 || side >= combat::kSides || b.localHuman[size_t(side)]) return true;
    mod::NoteChange("CombatRMBTextbox");
    return false;
}

}  // namespace h3::ui
