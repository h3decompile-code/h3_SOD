#include "h3/ui/combat/spell_hints.h"
#include "h3/core/refusal.h"

#include <cstdarg>
#include <cstdio>

#include "h3/combat/ai_melee.h"
#include "h3/combat/cast_spell.h"
#include "h3/combat/human.h"
#include "h3/combat/spell_effects.h"
#include "h3/ui/combat/sodsp_hints.h"

namespace h3::ui {

namespace {

using combat::Battle;
using combat::BattleStack;
using combat::CombatContext;
using combat::StackRef;
using content::CreatureId;
using content::SpellId;

enum : int32_t {
    kForceField = Raw(SpellId::ForceField), kFireWall = Raw(SpellId::FireWall), kFrostRing = Raw(SpellId::FrostRing),
    kFireball = Raw(SpellId::Fireball), kInferno = Raw(SpellId::Inferno), kMeteorShower = Raw(SpellId::MeteorShower),
    kAntiMagic = Raw(SpellId::AntiMagic), kResurrection = Raw(SpellId::Resurrection),
    kAnimateDead = Raw(SpellId::AnimateDead), kSacrifice = Raw(SpellId::Sacrifice), kTeleport = Raw(SpellId::Teleport),
    kRemoveObstacle = Raw(SpellId::RemoveObstacle),
};
// SpellInfo::flags: the spell targets a stack (always single, mass at advanced, mass at expert: ESpellTargetFlags).
constexpr int32_t kTargetSingle = 0x10, kTargetMassAtAdvanced = 0x20, kTargetMassAtExpert = 0x40;
constexpr int32_t kPlural = 2;  // a count that names a creature in the plural (getArmyName)
enum : int32_t {
    kTextTeleportHere = 26, kTextCastSpell = 27, kTextCastSpellOn = 28, kTextProtects = 171, kTextHostileOnly = 172,
    kTextFriendlyOnly = 178, kTextNoEffect = 180, kTextImmune = 181, kTextNoRoom = 182, kTextResurrectTarget = 549,
    kTextSacrificeTarget = 550, kTextRemoveObstacle = 551,
};

// sprintf into a buffer of `size` bytes (formatString GOG 0x50c600's 512, g_text's 768). nullopt: past the buffer.
std::optional<std::string> Format(size_t size, const char* format, ...) {
    char buffer[4096];
    va_list args;
    va_start(args, format);
    const int n = std::vsnprintf(buffer, sizeof buffer, format, args);
    va_end(args);
    if (n < 0 || size_t(n) >= size) return H3_REFUSED;
    return std::string(buffer, size_t(n));
}
constexpr size_t kFormatString = 512, kGText = 768;

// army::getName(count): getArmyName of the stack's type (count -1: its creatures).
const char* Name(const SpellHintTexts& t, const BattleStack& s, int32_t count = -1) {
    return t.armyName(s.type, count < 0 ? s.count : count);
}

}  // namespace

std::optional<std::string> FailureReason(const Battle& b, int32_t spell, const char* msg, int32_t hex,
                                         const SpellHintTexts& t, const CombatContext& c) {
    if (spell < 0 || size_t(spell) >= c.spells->size()) return H3_REFUSED;  // akSpellTraits unchecked
    const game::SpellInfo& sp = (*c.spells)[size_t(spell)];
    if (!(sp.flags & (kTargetSingle | kTargetMassAtAdvanced | kTargetMassAtExpert))) {
        if (spell == kFireWall || spell == kForceField) return Format(kFormatString, t.general(kTextNoRoom), sp.name.c_str());
        return std::string(msg);
    }
    if (hex < 0 || hex >= combat::kHexCount) return std::string(msg);
    const StackRef r = combat::CellStack(b, hex);
    if (r.Bad()) return H3_REFUSED;
    if (r.Null()) return std::string(msg);
    const BattleStack& target = b.At(r);
    const int32_t side = b.currentActiveSide;
    if (target.spellDuration[kAntiMagic] && sp.level < target.antiMagic)
        return Format(kFormatString, t.general(kTextProtects), (*c.spells)[kAntiMagic].name.c_str(), Name(t, target));
    if (sp.target < 0 && target.side == side) return Format(kFormatString, t.general(kTextHostileOnly), sp.name.c_str());
    if (sp.target > 0 && target.side != side) return Format(kFormatString, t.general(kTextFriendlyOnly), sp.name.c_str());
    if (side < 0 || side > 1) return H3_REFUSED;
    // getSpellWorkChance reads akCreatureTypeTraits[type] unchecked: a type past the table reads the exe's data there
    // (SpellWorkChanceOf; unknown memory refused).
    const std::optional<float> chance = combat::SpellWorkChanceOf(spell, target.type, b.field.heroes[size_t(side)], nullptr, c);
    if (!chance) return H3_REFUSED;
    if (*chance <= 0.0f) {
        if (spell == kResurrection || spell == kAnimateDead || spell == kSacrifice)
            return Format(kFormatString, t.general(kTextNoEffect), sp.name.c_str(), Name(t, target, kPlural));
        return Format(kFormatString, t.general(kTextImmune), Name(t, target, kPlural), sp.name.c_str());
    }
    return std::string(msg);
}

std::optional<std::string> DisplayFailureReason(const Battle& b, int32_t spell, const char* msg, int32_t hex,
                                                const SpellHintTexts& t, const CombatContext& c) {
    // ui only: TCombatWindow::combatMessage GOG 0x472e90 (text, 0, 0) shows it — the caller's window.
    return FailureReason(b, spell, msg, hex, t, c);
}

std::optional<std::string> SpellTargetMessage(const Battle& b, int32_t spell, int32_t hex, bool first,
                                              bool teleportSourcePicked, const SpellHintTexts& t,
                                              const CombatContext& c) {
    // left out here: combatManager::isQuickCombat GOG 0x46a4a0 - the caller tests it first.
    // ui only: TCombatWindow::combatMessage GOG 0x472e90 (text, 0, 0) shows the text - the caller's window
    // (CombatManager::TargetAccepted, the spell's hover in combat_manager.cpp).
    if (spell < 0 || size_t(spell) >= c.spells->size()) return H3_REFUSED;
    if (hex < 0 || hex >= combat::kHexCount) return H3_REFUSED;  // m_cells[hex] past the cells
    const game::SpellInfo& sp = (*c.spells)[size_t(spell)];
    const int32_t side = b.currentActiveSide;
    auto cellStack = [&]() -> std::optional<StackRef> {
        const StackRef r = combat::CellStack(b, hex);
        if (r.Bad()) return H3_REFUSED;
        return r;
    };
    std::optional<StackRef> target;
    switch (spell) {
    case kSacrifice: {
        target = first ? combat::ResurrectionTarget(b, kResurrection, side, hex, 0, c) : cellStack();
        if (!target || target->Null()) return H3_REFUSED;  // target->getName() of a null target
        const std::optional<std::string> line =
            Format(kGText, t.general(first ? kTextResurrectTarget : kTextSacrificeTarget), Name(t, b.At(*target)));
        if (!line) return H3_REFUSED;
        return SodSpSpellHint(*line, b, spell, hex, c);  // both arms end at 0x5a8be1, before SoD_SP's LoHook too
    }
    case kTeleport:
        if (teleportSourcePicked) return SodSpTeleportHint(t.general(kTextTeleportHere), hex);
        target = cellStack();
        break;
    case kRemoveObstacle:
        return std::string(t.general(kTextRemoveObstacle));
    case kResurrection:
        target = combat::ResurrectionTarget(b, kResurrection, side, hex, 0, c);
        break;
    case kAnimateDead:
        target = combat::ResurrectionTarget(b, kAnimateDead, side, hex, 0, c);  // findAnimateDeadTarget
        break;
    case kForceField:
    case kFireWall:
    case kFrostRing:
    case kFireball:
    case kInferno:
    case kMeteorShower:
        target = StackRef{};
        break;
    default:
        target = cellStack();
        break;
    }
    if (!target) return H3_REFUSED;
    const std::optional<std::string> text =
        target->Null() ? Format(kGText, t.general(kTextCastSpell), sp.name.c_str())
                       : Format(kGText, t.general(kTextCastSpellOn), sp.name.c_str(), Name(t, b.At(*target)));
    if (!text) return H3_REFUSED;
    return SodSpSpellHint(*text, b, spell, hex, c);  // SoD_SP's LoHook 0x5a8bf9
}

CreatureSpellErrorResult CreatureSpellError(const Battle& b, StackRef cur, const SpellHintTexts& t,
                                            const CombatContext& c) {
    constexpr int32_t kArchangel = Raw(CreatureId::Archangel), kPitLord = Raw(CreatureId::PitLord),
                      kOgreMage = Raw(CreatureId::OgreMage), kDemon = Raw(CreatureId::Demon);
    constexpr int32_t kBloodlust = Raw(SpellId::Bloodlust);
    constexpr int32_t kOrbOfInhibition = Raw(content::ArtifactId::OrbOfInhibition);
    constexpr int32_t kNoCreatureSpells = combat::kSpecialCursedGround;  // m_magicTerrain: cursed ground
    constexpr uint8_t kBlocked = 0x02;           // hexcell::blocked
    constexpr uint32_t kImmobilized = 0x200000;  // creatureImmobilized
    enum : int32_t {
        kTextOutOfManaOne = 697, kTextOutOfManaMany = 698, kTextCursedGround = 699, kTextAntiMagicGarrison = 700,
        kTextOrbPrevents = 701, kTextLivingCorpsesOnly = 702, kTextCorpseTooSmallOne = 703,
        kTextCorpseTooSmallMany = 704, kTextLivingOnly = 705, kTextTooWeakOne = 706, kTextTooWeakMany = 707,
    };
    CreatureSpellErrorResult out;
    auto shown = [&out](std::optional<std::string> text) {
        if (!text) {
            out.refused = true;
        } else {
            out.shown = true;
            out.text = *text;
        }
        return out;
    };
    auto refused = [&out] {
        out.refused = true;
        return out;
    };
    const int32_t hex = b.lastCellIndex;
    if (hex < 0 || hex >= combat::kHexCount) return out;  // validHex
    const BattleStack& caster = b.At(cur);
    if (caster.type != kArchangel && caster.type != kPitLord && caster.type != kOgreMage) return out;
    StackRef r = combat::CellStack(b, hex);
    if (r.Bad()) return refused();
    const int32_t side = b.currentActiveSide;
    if (r.Null()) {
        if (b.field.obstacleBits[size_t(hex)] & kBlocked) return out;
        const combat::DeadList& dead = b.dead[size_t(hex)];
        // m_bodiesInHex unchecked (CMB-F06): an index past 14 reads the cell's next bytes (DeadRowByte).
        for (int32_t i = dead.count - 1; i >= 0; --i) {
            const std::optional<int8_t> deadSide = combat::DeadRowByte(b, hex, combat::kDeadRowSide, i);
            if (!deadSide) return refused();
            if (*deadSide == side) {
                // The slot byte is read before the compare (GOG 0x492359) but used only here.
                const std::optional<int8_t> slot = combat::DeadRowByte(b, hex, combat::kDeadRowSlot, i);
                if (!slot) return refused();
                // &m_armies[side][slot] unchecked (GOG 0x492370..0x49238d): the flat index side * 21 + slot.
                r = combat::DeadStack(*deadSide, *slot);
                if (r.Bad()) return refused();
                break;
            }
        }
    }
    if (r.Null()) return out;
    const BattleStack& target = b.At(r);
    if (target.side != side) return out;  // army::getOwningSide
    const bool immobilized = (target.info.flags & kImmobilized) != 0;
    const bool alive = (target.info.flags & combat::kAlive) != 0;
    if (immobilized && caster.type == kOgreMage) return out;
    if (!immobilized && caster.type == kPitLord) return out;
    if (caster.info.spellCharges == 0)  // m_monInfo.m_hasSpell
        return shown(
            Format(kGText, t.general(caster.count == 1 ? kTextOutOfManaOne : kTextOutOfManaMany), Name(t, caster)));
    if (b.field.specialTerrain == kNoCreatureSpells) return shown(std::string(t.general(kTextCursedGround)));
    if (b.antiMagicGarrison) return shown(std::string(t.general(kTextAntiMagicGarrison)));
    if (combat::SpellBlockerHero(b, false, c) >= 0) {
        const auto& artifacts = *c.tables->artifacts;
        return shown(Format(kGText, t.general(kTextOrbPrevents), artifacts[size_t(kOrbOfInhibition)].name.c_str()));
    }
    if (caster.type == kOgreMage) {
        // getSpellWorkChance reads akCreatureTypeTraits[type] unchecked: a type past the table reads the exe there.
        // (UI round 22: the exe's row; unknown memory refused.)
        const std::optional<float> chance = combat::SpellWorkChanceOf(kBloodlust, target.type, nullptr, nullptr, c);
        if (!chance) return refused();
        if (*chance > 0.0f) return out;
        return shown(Format(kGText, t.general(kTextImmune), Name(t, target, kPlural),
                            (*c.spells)[kBloodlust].name.c_str()));
    }
    if (caster.type == kPitLord) {
        if (!alive) return shown(Format(kGText, t.general(kTextLivingCorpsesOnly), t.armyName(kDemon, kPlural)));
        const std::optional<int32_t> size = combat::GetResurrectionSize(caster, target, c);
        if (!size) return refused();
        if (*size > 0) return out;
        return shown(Format(kGText, t.general(target.count == 1 ? kTextCorpseTooSmallOne : kTextCorpseTooSmallMany),
                            Name(t, target), t.armyName(kDemon, kPlural)));
    }
    // The archangel.
    if (target.startCount <= target.count) return out;
    if (!alive) return shown(std::string(t.general(kTextLivingOnly)));
    const std::optional<int32_t> size = combat::GetResurrectionSize(caster, target, c);
    if (!size) return refused();
    if (*size > 0) return out;
    return shown(Format(kGText, t.general(caster.count == 1 ? kTextTooWeakOne : kTextTooWeakMany), Name(t, caster),
                        Name(t, target)));
}

}  // namespace h3::ui
