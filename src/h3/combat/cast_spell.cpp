#include "h3/combat/cast_spell.h"
#include "h3/core/refusal.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include "h3/adv/hero_magic.h"
#include "h3/combat/attack.h"
#include "h3/combat/battle_view.h"
#include "h3/combat/human.h"
#include "h3/combat/combat_path.h"
#include "h3/combat/damage.h"
#include "h3/combat/movement.h"
#include "h3/combat/siege.h"
#include "h3/combat/spell_effects.h"
#include "h3/game/hero_level.h"
#include "h3/combat/ai_spellcaster.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/options.h"

namespace h3::combat {

void StopSoundsBefore(Battle& b) {
    if (!mod::HdPlus() || !Shown(b)) return;
    mod::NoteChange("HD.TE: the sounds stop before the spell");
    b.view->StopAllSamples();
}

bool HdPlusOwnCells(const Battle& b, const BattleStack& s, int32_t hex) {
    if (hex == s.position) return true;
    if (!(s.info.flags & kDoubleWide)) return false;
    if (hex == SecondHex(s)) return true;
    const std::optional<int32_t> front = RelativeHex(s, b, s.position, s.orientation == 0 ? 1 : 4);
    return front && *front == hex;
}

namespace {

constexpr int32_t kMagicPlains = kSpecialMagicPlains;  // combatManager +0x53c0
constexpr int kEagleEyeSkill = Raw(SecondarySkill::EagleEye);
constexpr int32_t kFamiliar = Raw(CreatureId::Familiar);
constexpr int32_t kHeroSpellCount = 70;  // hero::NUM_SPELLS: Dispel helpful's range
enum : int32_t {
    kMagicArrow = Raw(SpellId::MagicArrow), kIceBolt = Raw(SpellId::IceBolt),
    kLightningBolt = Raw(SpellId::LightningBolt), kImplosion = Raw(SpellId::Implosion), kDispel = Raw(SpellId::Dispel),
    kResurrection = Raw(SpellId::Resurrection), kAnimateDead = Raw(SpellId::AnimateDead),
    kSacrifice = Raw(SpellId::Sacrifice), kBloodlust = Raw(SpellId::Bloodlust),
    kTitansBolt = Raw(SpellId::TitansLightningBolt), kTeleport = Raw(SpellId::Teleport), kStone = Raw(SpellId::Stone),
    kPoison = Raw(SpellId::Poison), kBind = Raw(SpellId::Bind), kAge = Raw(SpellId::Aging),
    kDispelHelpful = Raw(SpellId::DragonflyDispel), kAcidBreath = Raw(SpellId::AcidBreath),
};

constexpr int32_t kCure = Raw(SpellId::Cure), kHypnotizeSpell = Raw(SpellId::Hypnotize);
enum : int32_t {
    kChainLightning = Raw(SpellId::ChainLightning), kFrostRing = Raw(SpellId::FrostRing),
    kFireball = Raw(SpellId::Fireball), kInferno = Raw(SpellId::Inferno), kMeteorShower = Raw(SpellId::MeteorShower),
    kDeathRipple = Raw(SpellId::DeathRipple), kDestroyUndead = Raw(SpellId::DestroyUndead),
    kArmageddon = Raw(SpellId::Armageddon), kBerserk = Raw(SpellId::Berserk),
    kDisruptingRay = Raw(SpellId::DisruptingRay),
    kRemoveObstacle = Raw(SpellId::RemoveObstacle), kCloneSpell = Raw(SpellId::Clone),
    kSummonFire = Raw(SpellId::FireElemental), kSummonEarth = Raw(SpellId::EarthElemental),
    kSummonWater = Raw(SpellId::WaterElemental), kSummonAir = Raw(SpellId::AirElemental),
    kEarthquake = Raw(SpellId::Earthquake), kQuicksand = Raw(SpellId::QuickSand), kLandMine = Raw(SpellId::LandMine),
    kForceField = Raw(SpellId::ForceField), kFireWall = Raw(SpellId::FireWall),
};

constexpr int32_t kSpellEffectDelay = 100;  // BattleView::SpellEffect / SpellEffectAtHex: the delay of most effects
constexpr int32_t kBoltEffectDelay = 10;    // the lightning bolt's
constexpr int32_t kHalfCellWidth = 22;      // a cell is 44 pixels wide
constexpr int32_t kFirstCombatSpell = Raw(SpellId::QuickSand);  // spells 0..9 are the adventure map's
constexpr int32_t kAdvancedMastery = Raw(SecondarySkillLevel::Advanced);
constexpr int32_t kExpertMastery = Raw(SecondarySkillLevel::Expert);

// TPickANumber(low, high): pick() takes Range(0, left - 1) as the rank among the numbers not taken yet; low - 1 when
// none is left.
struct PickANumber {
    int32_t low, left;
    std::vector<uint8_t> available;
    PickANumber(int32_t lo, int32_t hi) : low(lo), left(hi - lo + 1), available(size_t(hi - lo + 1), 1) {}
    int32_t Pick(Random& rng) {
        if (left <= 0) return low - 1;
        // rng: GOG 0x50c761 (TPickANumber::pick)
        int32_t skip = rng.Range(0, left - 1);
        size_t idx = 0;
        for (;; ++idx) {
            if (available[idx]) {
                if (skip == 0) break;
                --skip;
            }
        }
        --left;
        available[idx] = 0;
        return low + int32_t(idx);
    }
};

// The obstacle shapes the spells place (combatManager::s_quicksandInfo, s_landMineInfo, s_wallObstacleInfo[0, 1, 4]):
// the extra hexes' offsets from the anchor.
const std::vector<int8_t> kSingleHex = {0};
const std::vector<int8_t> kForceField2 = {0, -16}, kForceField3 = {0, -16, -34};
// The cell attributes (BattleField::obstacleBits, hexcell::TAttributes): bit 0 the obstacle's anchor, then these.
constexpr int32_t kCellBlocked = 0x02, kCellQuicksand = 0x04, kCellLandMine = 0x08, kCellFireWall = 0x10,
                  kCellForceField = 0x20;
constexpr int32_t kCellObstacleMask = 0x3f;  // the anchor, blocked and the magic obstacles
constexpr uint8_t kMagicObstacles = kCellQuicksand | kCellLandMine | kCellFireWall | kCellForceField;
// The spell obstacles' shapes in the combined obstacle list (s_obstacleInfo[91], s_quicksandInfo, s_landMineInfo,
// s_wallObstacleInfo[5]).
constexpr int32_t kObstacleShapeQuicksand = 91, kObstacleShapeLandMine = 92, kObstacleShapeForceField2 = 93,
                  kObstacleShapeForceField3 = 94, kObstacleShapeFireWall = 97;

bool Wears(const game::HeroState* h, ArtifactId artifact, const CombatContext& c) {
    return h && game::WearsArtifact(*h, Raw(artifact), *c.tables);
}

bool IsInfluence(int32_t spell) {
    switch (FromRaw<SpellId>(spell)) {
    case SpellId::Shield: case SpellId::AirShield: case SpellId::FireShield: case SpellId::ProtectionFromAir:
    case SpellId::ProtectionFromFire: case SpellId::ProtectionFromWater: case SpellId::ProtectionFromEarth:
    case SpellId::AntiMagic: case SpellId::MagicMirror: case SpellId::Bless: case SpellId::Curse:
    case SpellId::Precision: case SpellId::Weakness: case SpellId::StoneSkin: case SpellId::Prayer: case SpellId::Mirth:
    case SpellId::Sorrow: case SpellId::Fortune: case SpellId::Misfortune: case SpellId::Haste: case SpellId::Slow:
    case SpellId::Slayer: case SpellId::Frenzy: case SpellId::Counterstrike: case SpellId::Hypnotize:
    case SpellId::Forgetfulness: case SpellId::Blind: case SpellId::Disease: case SpellId::Paralyze:
    case SpellId::Bloodlust:
        return true;
    default:
        return false;
    }
}

// hero::isInSpellbook: the byte at +0x3ea + spell (past the 70 learned ones: the available ones).
bool InSpellbook(const game::HeroState& h, int32_t spell) {
    return spell < kHeroSpellCount ? h.learnedSpells[spell] != 0 : h.availableSpells[spell - kHeroSpellCount] != 0;
}

}  // namespace

// hero::getEagleEyeChance GOG 0x4e4420.
std::optional<float> EagleEyeChance(const game::HeroState& h, const CombatContext& c) {
    // g_eagleEyeFactors[skill] unchecked: the exe's window (CombatConstants::eagleEye) for any level.
    const int8_t skill = h.secSkill[kEagleEyeSkill];
    if (!c.constants) return H3_REFUSED;
    float f = c.constants->eagleEye[skill + kSignedByteBias];
    if (skill > 0) {
        if (h.id < 0 || size_t(h.id) >= c.tables->specialties->size()) return H3_REFUSED;
        const game::HeroSpecialty& sp = (*c.tables->specialties)[size_t(h.id)];
        // (level * 0.05f + 1.0f) * factor on the x87 stack (53-bit precision): one rounding to float at the store; only
        // the level is rounded to a float first (FILD, FSTP float).
        if (sp.type == Raw(SpecialtyType::Skill) && sp.bonusId == kEagleEyeSkill)
            f = float((double(float(h.level)) * double(0.05f) + 1.0) * double(f));
        if (Wears(&h, ArtifactId::BirdOfPerception, c)) f = f + 0.05f;
        if (Wears(&h, ArtifactId::StoicWatchman, c)) f = f + 0.1f;
        if (Wears(&h, ArtifactId::EmblemOfCognizance, c)) f = f + 0.15f;
    }
    return f > 1.0f ? 1.0f : f;
}

namespace {

// combatManager::validSpellTargetArmy(spell, side, army, true, 0).
std::optional<bool> ValidTarget(const Battle& b, int32_t spell, int32_t side, StackRef t, const CombatContext& c) {
    return ValidSpellTarget(b, spell, side, t, true, c, 0);
}

// The m_effected mark of stack (side, i): [2][20].
bool Mark(Battle& b, int side, int32_t i) {
    const size_t k = size_t(side) * kSideStacks + size_t(i);
    if (k >= b.massSpellTarget.size()) return false;
    b.massSpellTarget[k] = 1;
    return true;
}

// combatManager::setMassSpellInfluence GOG 0x5a66d0: every stack not hypnotized that the resistance roll lets through
// gets the spell.
bool MassInfluence(Battle& b, const game::HeroState* hero, int32_t spell, int32_t level, int32_t power, int32_t side,
                   const CombatContext& c, Random& rng) {
    ClearEffects(b);
    for (int s = 0; s < kSides; ++s) {
        if (b.stackCount[size_t(s)] > kStacksPerSide) return false;
        for (int32_t i = 0; i < b.stackCount[size_t(s)]; ++i) {
            const StackRef r{int8_t(s), int8_t(i)};
            if (b.At(r).spellDuration[kHypnotizeSpell] != 0) continue;
            const std::optional<double> chance = CastWorkChance(b, spell, side, r, false, true, c);
            if (!chance) return false;
            if (rng.Range(1, kPercentMax) > Ftol(*chance * double(kChanceScale))) continue;
            if (!ApplySpell(b, r, spell, power, level, hero, c) || !Mark(b, s, i)) return false;
        }
    }
    return true;
}

// army::cure GOG 0x446500 (level, power, hero): poison undone (factor 1, hit points recomputed), the harmful spells cancelled, the
// top creature healed by Cure's effect[level] + power * factor (+ the hero's spell bonus).
bool Cure(Battle& b, StackRef r, int32_t level, int32_t power, const game::HeroState* hero, const CombatContext& c) {
    BattleStack& a = b.At(r);
    a.hitPointsFactor = 1.0f;
    AdjustHitPoints(a);
    for (int32_t spell : {Raw(SpellId::Curse), Raw(SpellId::Weakness), Raw(SpellId::Sorrow), Raw(SpellId::Misfortune),
                          Raw(SpellId::Slow), Raw(SpellId::Berserk), Raw(SpellId::Hypnotize),
                          Raw(SpellId::Forgetfulness), Raw(SpellId::Blind), Raw(SpellId::Stone), Raw(SpellId::Poison),
                          Raw(SpellId::Disease), Raw(SpellId::Paralyze), Raw(SpellId::Aging)})
        if (!CancelIndividualSpell(b, r, spell)) return false;
    const game::SpellInfo& sp = (*c.spells)[size_t(kCure)];
    const std::optional<int32_t> effect = MasteryEffect(c, kCure, level);
    if (!effect) return false;
    int32_t healed = *effect + sp.power * power;
    if (hero) {
        const std::optional<int32_t> bonus = HeroSpellBonus(*hero, kCure, b.At(r).info.level, healed, c);
        if (!bonus) return false;
        healed += *bonus;
    }
    BattleStack& u = b.At(r);
    u.healthLost -= healed;
    if (u.healthLost < 0) u.healthLost = 0;
    return true;
}

// The GENERAL_TEXT lines of castSpell's messages.
enum : int32_t {
    kTextArmageddonDamage = 89, kTextDisruptingRay = 92, kTextManaAbsorbedOne = 112, kTextManaAbsorbedMany = 113,
    kTextCreatureSingular = 145, kTextCreaturePlural = 144, kTextDestroyUndeadDamage = 187,
    kTextDeathRippleDamage = 188, kTextMagicResistance = 190, kTextHeroCastsOn = 196, kTextHeroCasts = 197,
    kTextAgeOne = 552, kTextAgeMany = 553, kTextDiseaseOne = 554, kTextDiseaseMany = 555, kTextDispelHelpful = 556,
    kTextBlind = 557, kTextMisfortune = 558, kTextPetrifyOne = 559, kTextPetrifyMany = 560, kTextBind = 561,
    kTextPoisonOne = 562, kTextPoisonMany = 563, kTextParalyzeOne = 564, kTextParalyzeMany = 565,
    kTextCreatureCastsOne = 566, kTextCreatureCastsMany = 567, kTextTargetSuffix = 568, kTextSummonCreatures = 676,
    kTextIncantationFails = 542, kTextMirrorImageFailed = 189,
};
constexpr int32_t kAngelicAlliance = Raw(ArtifactId::AngelicAlliance);
constexpr int32_t kArmorOfTheDamned = Raw(ArtifactId::ArmorOfTheDamned);
constexpr int32_t kSpellDisease = Raw(SpellId::Disease), kSpellBlind = Raw(SpellId::Blind),
                  kSpellCurse = Raw(SpellId::Curse), kSpellParalyze = Raw(SpellId::Paralyze),
                  kSpellPrayer = Raw(SpellId::Prayer), kSpellWeakness = Raw(SpellId::Weakness),
                  kSpellMisfortune = Raw(SpellId::Misfortune), kSpellSlow = Raw(SpellId::Slow),
                  kSpellMagicMirror = Raw(SpellId::MagicMirror);
// TSpellEffectID: the lightning bolts, the sacrifice's slay, the magic resistance, the familiars' channel.
constexpr int32_t kEffectLightningBolt = Raw(MagicAnimation::LightningBolt),
                  kEffectChainLightningBolt = Raw(MagicAnimation::ChainLightningBolt);
constexpr int32_t kEffectSacrificeSlay = Raw(MagicAnimation::SacrificeSlay),
                  kEffectMagicResistance = Raw(MagicAnimation::MagicResistance),
                  kEffectChannelSuck = Raw(MagicAnimation::MagicChannelSuck),
                  kEffectChannelSpew = Raw(MagicAnimation::MagicChannelSpew),
                  kEffectForceField2 = Raw(MagicAnimation::ForceField2),
                  kEffectForceField3 = Raw(MagicAnimation::ForceField3), kEffectBerserk = Raw(MagicAnimation::Berserk);
// The dispel effects the spell obstacles leave.
constexpr int32_t kEffectDispelQuicksand = Raw(MagicAnimation::DispelQuicksand),
                  kEffectDispelLandMine = Raw(MagicAnimation::DispelLandMine),
                  kEffectDispelForceField2 = Raw(MagicAnimation::DispelForceField2),
                  kEffectDispelForceField3 = Raw(MagicAnimation::DispelForceField3),
                  kEffectDispelFireWall = Raw(MagicAnimation::DispelFireWall1);

std::string HeroName(const game::HeroState& h) { return game::HeroNameText(h); }

// combatManager::showSpellMessage(caster, spell, target) GOG 0x5a8950 (visible battles only): a creature's curses name
// the target (Age with the hit points lost, Disease, Dispel helpful, Blind, Curse as misfortune, Stone, Bind, Poison,
// Paralyze), its other spells the caster (the acting stack) and the target when there is one; an artifact's cast names
// the artifact (Prayer: the Angelic Alliance; Curse, Weakness, Misfortune, Slow: the Armor of the Damned; another
// spell reads the artifact table by the spell's number - the original's); a hero's names the hero and the target. The
// log line is kept. false: a read the original does on a null hero or stack.
bool ShowSpellMessage(Battle& b, Caster caster, int32_t spell, StackRef target, const CombatContext& c) {
    // host: StackName — army::getArmyName GOG 0x440100
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (Shown: the hidden field)
    // Inlined here: formatString GOG 0x50c600 (FormatGameText)
    if (!Shown(b)) return true;
    BattleView& v = *b.view;
    const std::string targetName = target.Null() ? std::string() : v.StackName(target, -1);
    const std::string spellName = v.SpellName(spell);
    auto text = [&v](int32_t line) { return v.GeneralText(line); };
    std::string message;
    if (caster == Caster::Creature) {
        const bool one = !target.Null() && b.At(target).count == 1;
        // The curses' lines take the target's name; with no target (a creature's mass cast) it is a null pointer,
        // which the exe's vsprintf prints as "(null)" (Dispel helpful, Blind, Curse, Bind). Age, Disease, Stone,
        // Poison and Paralyze read the target's m_numTroops / hit points first: a null target read.
        const char* name = target.Null() ? "(null)" : targetName.c_str();
        auto targeted = [&](int32_t lineOne, int32_t lineMany) {
            return FormatGameText(text(one ? lineOne : lineMany).c_str(), name);
        };
        const bool readsTarget = spell == kAge || spell == kSpellDisease || spell == kStone || spell == kPoison ||
                                 spell == kSpellParalyze;
        if (readsTarget && target.Null()) return false;  // a null target read
        switch (spell) {
        case kAge: {
            const BattleStack& t = b.At(target);
            const int32_t lost =
                Ftol(double(float(t.baseHitPoints)) * double(t.hitPointsFactor) + double(kHealthRound)) -
                t.info.hitPoints;
            message = FormatGameText(text(one ? kTextAgeOne : kTextAgeMany).c_str(), targetName.c_str(), lost);
            break;
        }
        case kSpellDisease: message = targeted(kTextDiseaseOne, kTextDiseaseMany); break;
        case kDispelHelpful: message = targeted(kTextDispelHelpful, kTextDispelHelpful); break;
        case kSpellBlind: message = targeted(kTextBlind, kTextBlind); break;
        case kSpellCurse: message = targeted(kTextMisfortune, kTextMisfortune); break;
        case kStone: message = targeted(kTextPetrifyOne, kTextPetrifyMany); break;
        case kBind: message = targeted(kTextBind, kTextBind); break;
        case kPoison: message = targeted(kTextPoisonOne, kTextPoisonMany); break;
        case kSpellParalyze: message = targeted(kTextParalyzeOne, kTextParalyzeMany); break;
        default: {
            const int32_t s = b.currentMonSide, i = b.currentMonIndex;  // getCurrentArmy
            if (s < 0 || s > 1 || i < 0 || i >= kStacksPerSide) return false;
            const StackRef cur{int8_t(s), int8_t(i)};
            message = FormatGameText(text(b.At(cur).count == 1 ? kTextCreatureCastsOne : kTextCreatureCastsMany).c_str(),
                                     v.StackName(cur, -1).c_str(), spellName.c_str());
            if (!target.Null()) message += FormatGameText(text(kTextTargetSuffix).c_str(), targetName.c_str());
            break;
        }
        }
    } else if (caster == Caster::Artifact) {
        int32_t artifact = spell;  // the original's default: the artifact table read by the spell
        if (spell == kSpellPrayer) artifact = kAngelicAlliance;
        if (spell == kSpellCurse || spell == kSpellWeakness || spell == kSpellMisfortune || spell == kSpellSlow)
            artifact = kArmorOfTheDamned;
        if (artifact < 0 || size_t(artifact) >= c.tables->artifacts->size()) return false;
        message = FormatGameText(text(kTextHeroCasts).c_str(), v.ArtifactName(artifact).c_str(), spellName.c_str());
    } else {
        const game::HeroState* h = b.field.heroes[size_t(b.currentActiveSide)];
        if (!h) {
            // m_heroes[m_currentSide]->m_name of no hero: formatString gets m_name's offset as the address; a text
            // whose first conversion is not a string runs on (the stand's emptied genrltxt lines), a %s faults
            // (COV-4, Diff_CombatSequence_Action H3_FULL case 264: Death Ripple's line, MassDamage's hero message).
            const std::string format = text(target.Null() ? kTextHeroCasts : kTextHeroCastsOn);
            const std::optional<std::string> m =
                target.Null() ? FormatNullRecordFirst(format.c_str(), game::kHeroNameOffset, spellName.c_str())
                              : FormatNullRecordFirst(format.c_str(), game::kHeroNameOffset, spellName.c_str(),
                                                      targetName.c_str());
            if (!m) {  // the original faults reading the null hero's name
                (void)H3_REFUSED;
                return false;
            }
            v.Message(*m, true, false);
            return true;
        }
        message = target.Null() ? FormatGameText(text(kTextHeroCasts).c_str(), HeroName(*h).c_str(), spellName.c_str())
                                : FormatGameText(text(kTextHeroCastsOn).c_str(), HeroName(*h).c_str(),
                                                 spellName.c_str(), targetName.c_str());
    }
    v.Message(message, true, false);
    return true;
}

// combatManager::showSpellCastFailure (inlined in castSpell): the resistance's sample, the message naming the target
// and "creature"/"creatures", the magic resistance effect over it, the sample waited for.
bool ShowSpellCastFailure(Battle& b, StackRef target) {
    if (!Shown(b)) return true;
    BattleView& v = *b.view;
    if (target.Null()) return false;  // targetArmy->getName() of no target
    const int32_t sound = v.PlaySound("MagicRes.wav");
    v.Message(FormatGameText(v.GeneralText(kTextMagicResistance).c_str(), v.StackName(target, -1).c_str(),
                             v.GeneralText(b.At(target).count == 1 ? kTextCreatureSingular : kTextCreaturePlural).c_str()),
              true, false);
    if (!v.SpellEffect(kEffectMagicResistance, target, kSpellEffectDelay, false)) return false;
    v.WaitSound(sound);
    return true;
}

// computeSpellDamage(.., target, printResult 1): the damage on the target, with modifySpellDamage's message of what
// the hero's and the target's rules changed (visible battles).
std::optional<int32_t> TargetSpellDamage(Battle& b, int32_t spell, int32_t power, int32_t mastery,
                                         const game::HeroState* hero, StackRef target, const CombatContext& c) {
    const game::SpellInfo& sp = (*c.spells)[size_t(spell)];
    const std::optional<int32_t> effect = MasteryEffect(c, spell, mastery);
    if (!effect) return H3_REFUSED;
    const int32_t base = *effect + sp.power * power;
    const std::optional<int32_t> damage = SpellDamageOnTarget(base, spell, hero, &b.At(target), c);
    if (damage && Shown(b)) b.view->SpellDamageMessage(target, base, *damage);
    return damage;
}

// combatManager::showMassSpell(effected, effect, wince) GOG 0x5a67c0: in a visible battle the frames (the effect over
// the marked stacks, wincing or dying when asked: BattleView::MassSpellFrames, loadSpellEffect GOG 0x5a92f0 inside);
// then, in any battle, the dead marks (+0x13438) and the vanish flag cleared; an effected stack with no creatures dies
// (a siege weapon also takes its artifact from the side's hero), a frame when one died; makeCreaturesVanish (when one
// vanishes) and checkRebirth.
bool ShowMassSpell(Battle& b, int32_t effect, bool wince, std::array<game::HeroState*, kSides> heroes,
                   const CombatContext& c, Random& rng) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (Shown: the hidden field)
    // host: MassSpellFrames — playImmEffect GOG 0x4b69f0
    // In the view's frames: isQuickCombat 0x46a4a0 (Shown), ResourceManager::GetSprite 0x55c7b0 (loadSpellEffect),
    // army::playSample 0x43d540 (the winces and deaths, the host's), playImmEffect 0x4b69f0 (the host's).
    const bool shown = Shown(b);
    if (shown && !b.view->MassSpellFrames(effect, wince)) return false;
    b.vanish.fill(0);
    b.removeDeadCreatures = 0;
    bool died = false;
    for (int s = 0; s < kSides; ++s) {
        if (b.stackCount[size_t(s)] > kStacksPerSide) return false;
        for (int32_t i = 0; i < b.stackCount[size_t(s)]; ++i) {
            const size_t k = size_t(s) * kSideStacks + size_t(i);
            if (k >= b.massSpellTarget.size()) return false;
            BattleStack& a = b.stacks[size_t(s)][size_t(i)];
            if (!b.massSpellTarget[k] || a.count != 0) continue;
            if (!ProcessDeath(b, StackRef{int8_t(s), int8_t(i)}, rng)) return false;
            if ((a.info.flags & kSiegeWeapon) && !DestroySiegeWeaponArtifact(heroes[size_t(s)], a.type, c)) return false;
            died = true;
        }
    }
    if (died && shown) b.view->DrawFrame(true, false, false, 0, true, false);
    if (b.removeDeadCreatures && !MakeCreaturesVanish(b)) return false;
    return CheckRebirth(b, rng);
}

// combatManager::spellCastWorks(spell, side, target, redirected, creatureSpell): Range(1, 100) <=
// ftol(spellCastWorkChance(.., redirected, 1, ..) * 100).
std::optional<bool> Works(const Battle& b, int32_t spell, int32_t side, StackRef t, bool redirected,
                          const CombatContext& c, Random& rng) {
    const std::optional<double> chance = CastWorkChance(b, spell, side, t, redirected, true, c);
    if (!chance) return H3_REFUSED;
    return rng.Range(1, kPercentMax) <= Ftol(*chance * double(kChanceScale));
}

// combatManager::hexToPoint / pointToHex / getDistance: the hex grid in skewed coordinates.
struct HexPoint {
    int32_t x, y;
};
HexPoint HexToPoint(int32_t hex) {
    const int32_t col = hex % kHexColumns, row = hex / kHexColumns;
    return {col - (row + 1) / 2, col + row / 2};
}
int32_t PointToHex(HexPoint p) {
    const int32_t col = (p.x + p.y + 1) / 2, row = p.y - p.x;
    if (col > 0 && col < kHexColumns - 1 && row >= 0 && row < kHexCount / kHexColumns) return row * kHexColumns + col;
    return -1;
}
int32_t HexPointDistance(HexPoint start, HexPoint stop) {
    const int32_t dx = stop.x - start.x, dy = stop.y - start.y;
    if ((dx < 0) == (dy < 0)) return std::max(std::abs(dx), std::abs(dy));
    return std::abs(dx) + std::abs(dy);
}

// combatManager::markAreaEffect(spell, hex, mastery, targets), with markBerserkAreaEffect GOG 0x5a4810 (and its helper
// GOG 0x5a4430) for Berserk: the cells within the radius (Inferno 2, else 1; Frost Ring spares the centre; Berserk: 0,
// 0, 1, 2 by mastery, the centre included), then clearEffects and, from the last cell back, every distinct stack on
// them that has not left the field, marked. nullopt: a stack pointer outside the arrays. A mastery past expert reads
// g_berserkRadius on (Chain Lightning's strikes, Earthquake's shake path, ...).
}  // namespace

bool ShowSpellMessageOf(Battle& b, Caster caster, int32_t spell, StackRef target, const CombatContext& c) {
    return ShowSpellMessage(b, caster, spell, target, c);
}

bool ShowMassSpellOf(Battle& b, int32_t effect, bool wince, std::array<game::HeroState*, kSides> heroes,
                     const CombatContext& c, Random& rng) {
    return ShowMassSpell(b, effect, wince, heroes, c, rng);
}

std::optional<std::vector<StackRef>> MarkSpellArea(Battle& b, int32_t spell, int32_t hex, int32_t mastery,
                                                   const CombatContext& c) {
    int32_t radius = (spell == kInferno) + 1;
    if (spell == kBerserk) {
        const std::optional<int32_t> r = MasteryAt(c.constants->berserkRadius, mastery);
        if (!r) return H3_REFUSED;
        radius = *r;
    }
    const bool includeCenter = spell == kBerserk || spell != kFrostRing;
    // Berserk's markBerserkAreaEffect GOG 0x5a4810 marks the same cells (the centre included): inlined here as
    // MarkAreaTargets.
    return MarkAreaTargets(b, hex, radius, includeCenter);
}

std::optional<std::vector<int32_t>> AreaHexes(int32_t hex, int32_t radius, bool includeCenter) {
    const HexPoint center = HexToPoint(hex);
    // A radius from a table read past its end (a mastery past expert) can be huge: the points off the grid never map
    // to a cell, so the loops are clipped to the grid's points (x -4..15, y 1..20), in the same order. A radius whose
    // loop bounds overflow is undefined in the original: refused.
    if (radius > 0x7fff0000) return H3_REFUSED;
    const int32_t x0 = std::max(center.x - radius, -4), x1 = std::min(center.x + radius, 15);
    const int32_t y0 = std::max(center.y - radius, 1), y1 = std::min(center.y + radius, 20);
    std::vector<int32_t> hexes;
    HexPoint p;
    for (p.x = x0; p.x <= x1; ++p.x)
        for (p.y = y0; p.y <= y1; ++p.y) {
            if (HexPointDistance(p, center) > radius) continue;
            const int32_t marked = PointToHex(p);
            if (marked < 0 || marked >= kHexCount) continue;
            if (!includeCenter && marked == hex) continue;
            hexes.push_back(marked);  // std::vector<long>::insert inlined, with its helpers GOG 0x404140, 0x48d940
        }
    return hexes;
}

std::optional<std::vector<StackRef>> MarkAreaTargets(Battle& b, int32_t hex, int32_t radius, bool includeCenter) {
    const std::optional<std::vector<int32_t>> cells = AreaHexes(hex, radius, includeCenter);
    if (!cells) return H3_REFUSED;
    const std::vector<int32_t>& hexes = *cells;
    ClearEffects(b);
    std::vector<StackRef> targets;
    for (size_t i = hexes.size(); i-- > 0;) {
        const StackRef r = CellStack(b, hexes[i]);
        if (r.Null()) continue;
        if (r.Bad()) return H3_REFUSED;
        const BattleStack& t = b.At(r);
        if (t.info.flags & kStackGone) continue;
        const size_t k = size_t(t.side) * kSideStacks + size_t(t.sideIndex);
        if (t.side < 0 || t.side > 1 || t.sideIndex < 0 || k >= b.massSpellTarget.size()) return H3_REFUSED;
        if (b.massSpellTarget[k]) continue;
        b.massSpellTarget[k] = 1;
        targets.push_back(r);
    }
    return targets;
}

namespace {

// combatManager::computeSpellDamage GOG 0x5a7890 (spell, power, mastery, hero, _, target, simulated): effect[mastery]
// + power * factor through modifySpellDamage (the hero's and the target's rules).
std::optional<int32_t> SpellDamage(int32_t spell, int32_t power, int32_t mastery, const game::HeroState* hero,
                                   const BattleStack* target, const CombatContext& c) {
    const game::SpellInfo& sp = (*c.spells)[size_t(spell)];
    const std::optional<int32_t> effect = MasteryEffect(c, spell, mastery);
    if (!effect) return H3_REFUSED;
    return SpellDamageOnTarget(*effect + sp.power * power, spell, hero, target, c);
}

// combatManager::areaEffect(hex, spell, mastery, power) GOG 0x5a4970: Frost Ring, Fireball, Inferno, Meteor Shower. The
// effect at the hex (visible); the marked stacks from the last back each roll (a failure unmarks them) and take the
// damage, with the side's hero as the caster whoever casts; when one was hit, the damage message (one victim: its
// damage; several: the spell's damage without a target) with the deaths of all, powEffect and checkRebirth.
bool AreaEffect(Battle& b, int32_t spell, int32_t hex, int32_t mastery, int32_t power, const game::HeroState* hero,
                const CombatContext& c, Random& rng) {
    // Inlined here: spellEffect(effect, hex) 0x496a10 (the view), markAreaEffect 0x5a46f0 / markBerserkAreaEffect
    // 0x5a4810 (MarkSpellArea), modifySpellDamage 0x5a78e0 (SpellDamage), army::damage 0x444090 (ApplyPhysicalDamage),
    // damageMessage 0x469a90 (the view).
    // Inlined here: army::getController GOG 0x442690 (its result is computeSpellDamage's affectedHero, unused there)
    const bool shown = Shown(b);
    if (shown && !b.view->SpellEffectAtHex((*c.spells)[size_t(spell)].animation, hex, kSpellEffectDelay, false))
        return false;
    const std::optional<std::vector<StackRef>> targets = MarkSpellArea(b, spell, hex, mastery, c);
    if (!targets) return false;
    const int32_t side = b.currentActiveSide;
    StackRef victim;
    bool multiple = false;
    int32_t deaths = 0, damage = 0;
    for (size_t i = targets->size(); i-- > 0;) {
        const StackRef r = (*targets)[i];
        const std::optional<bool> works = Works(b, spell, side, r, false, c, rng);
        if (!works) return false;
        BattleStack& t = b.At(r);
        if (!*works) {
            b.massSpellTarget[size_t(t.side) * kSideStacks + size_t(t.sideIndex)] = 0;
            continue;
        }
        const std::optional<int32_t> d = SpellDamage(spell, power, mastery, hero, &t, c);
        if (!d) return false;
        damage = *d;
        const std::optional<int32_t> killed = ApplyPhysicalDamage(t, damage);
        if (!killed) return false;
        deaths += *killed;
        if (victim.Null())
            victim = r;
        else
            multiple = true;
    }
    if (victim.Null()) return true;
    if (shown) {
        if (multiple) {
            const std::optional<int32_t> d = SpellDamage(spell, power, mastery, hero, nullptr, c);
            if (!d) return false;
            damage = *d;
        }
        b.view->DamageMessage(b.view->SpellName(spell), 1, damage, multiple ? StackRef{} : victim, deaths);
    }
    return AfterHit(b, c, rng) && CheckRebirth(b, rng);
}

// combatManager::armageddon(mastery, power) GOG 0x5a4bc0: every stack on the field rolls and takes the damage (the
// side's hero as the caster) and is marked; the frames (visible: BattleView::ArmageddonFrames); the stacks' +0x20
// cleared; the dead marked ones die as in showMassSpell (a frame when one died, makeCreaturesVanish); the message of
// the spell's damage (computed without a hero) when one was hit; checkRebirth.
bool Armageddon(Battle& b, int32_t mastery, int32_t power, std::array<game::HeroState*, kSides> heroes,
                const CombatContext& c, Random& rng) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (Shown: the hidden field)
    // Inlined here: modifySpellDamage 0x5a78e0 (SpellDamage; army::getController 0x442690 its unused target hero),
    // army::damage 0x444090, isQuickCombat 0x46a4a0 (Shown); in the view: ResourceManager::GetSprite 0x55c7b0,
    // army::playSample 0x43d540, TCombatWindow::combatMessage 0x472e90.
    // ui only: CSprite::DrawSpellEffect GOG 0x47c170 (the view's ArmageddonFrames).
    ClearEffects(b);
    const int32_t side = b.currentActiveSide;
    const bool shown = Shown(b);
    bool damageDone = false;
    for (int s = 0; s < kSides; ++s) {
        if (b.stackCount[size_t(s)] > kStacksPerSide) return false;
        for (int32_t i = 0; i < b.stackCount[size_t(s)]; ++i) {
            const StackRef r{int8_t(s), int8_t(i)};
            const std::optional<bool> works = Works(b, kArmageddon, side, r, false, c, rng);
            if (!works) return false;
            if (!*works) continue;
            const std::optional<int32_t> damage =
                SpellDamage(kArmageddon, power, mastery, heroes[size_t(side)], &b.At(r), c);
            if (!damage || !ApplyPhysicalDamage(b.At(r), *damage) || !Mark(b, s, i)) return false;
            damageDone = true;
        }
    }
    if (shown && !b.view->ArmageddonFrames((*c.spells)[size_t(kArmageddon)].animation)) return false;
    for (int s = 0; s < kSides; ++s)
        for (int32_t i = 0; i < b.stackCount[size_t(s)]; ++i) b.stacks[size_t(s)][size_t(i)].fireShieldAnimation = 0;
    b.vanish.fill(0);
    b.removeDeadCreatures = 0;
    bool died = false;
    for (int s = 0; s < kSides; ++s)
        for (int32_t i = 0; i < b.stackCount[size_t(s)]; ++i) {
            BattleStack& a = b.stacks[size_t(s)][size_t(i)];
            if (!b.massSpellTarget[size_t(s) * kSideStacks + size_t(i)] || a.count != 0) continue;
            if (!ProcessDeath(b, StackRef{int8_t(s), int8_t(i)}, rng)) return false;
            if ((a.info.flags & kSiegeWeapon) && !DestroySiegeWeaponArtifact(heroes[size_t(s)], a.type, c)) return false;
            died = true;
        }
    if (died && shown) b.view->DrawFrame(true, false, false, 0, true, false);
    if (b.removeDeadCreatures && !MakeCreaturesVanish(b)) return false;
    if (damageDone && shown) {
        const std::optional<int32_t> total = SpellDamage(kArmageddon, power, mastery, nullptr, nullptr, c);
        if (!total) return false;
        b.view->Message(FormatGameText(b.view->GeneralText(kTextArmageddonDamage).c_str(), *total), true, false);
    }
    return CheckRebirth(b, rng);
}

// Death Ripple and Destroy Undead (castSpell): the spell's message first (as a hero's); clearEffects; every stack the
// roll lets through is marked and damaged (the casting hero, none for a creature); the message of the damage (one
// victim: its damage; else the spell's without a target) - before showMassSpell for Death Ripple, after it for Destroy
// Undead -, showMassSpell with the stacks wincing when one was hit, a frame; checkRebirth.
bool MassDamage(Battle& b, int32_t spell, int32_t mastery, int32_t power, const game::HeroState* hero,
                std::array<game::HeroState*, kSides> heroes, const CombatContext& c, Random& rng) {
    const bool shown = Shown(b);
    if (shown && !ShowSpellMessage(b, Caster::Hero, spell, StackRef{}, c)) return false;
    ClearEffects(b);
    const int32_t side = b.currentActiveSide;
    bool any = false, multiple = false;
    int32_t damage = 0;
    for (int s = 0; s < kSides; ++s) {
        if (b.stackCount[size_t(s)] > kStacksPerSide) return false;
        for (int32_t i = 0; i < b.stackCount[size_t(s)]; ++i) {
            const StackRef r{int8_t(s), int8_t(i)};
            const std::optional<bool> works = Works(b, spell, side, r, false, c, rng);
            if (!works) return false;
            if (!*works) continue;
            if (!Mark(b, s, i)) return false;
            // Inlined here: army::getController GOG 0x442690 (the result: computeSpellDamage's unused affectedHero)
            const std::optional<int32_t> d = SpellDamage(spell, power, mastery, hero, &b.At(r), c);
            if (!d || !ApplyPhysicalDamage(b.At(r), *d)) return false;
            damage = *d;
            if (any) multiple = true;
            any = true;
        }
    }
    auto message = [&]() {
        if (multiple || !any) {
            const std::optional<int32_t> d = SpellDamage(spell, power, mastery, hero, nullptr, c);
            if (!d) return false;
            damage = *d;
        }
        const std::string format =
            b.view->GeneralText(spell == kDeathRipple ? kTextDeathRippleDamage : kTextDestroyUndeadDamage);
        b.view->Message(spell == kDeathRipple
                            ? FormatGameText(format.c_str(), damage)
                            : FormatGameText(format.c_str(), b.view->SpellName(spell).c_str(), damage),
                        true, false);
        return true;
    };
    const int32_t effect = (*c.spells)[size_t(spell)].animation;
    if (spell == kDeathRipple) {
        if (shown && !message()) return false;
        if (any && !ShowMassSpell(b, effect, true, heroes, c, rng)) return false;
        if (shown) b.view->DrawFrame(true, false, false, 0, true, false);
    } else {
        if (any && !ShowMassSpell(b, effect, true, heroes, c, rng)) return false;
        if (shown) {
            if (!message()) return false;
            b.view->DrawFrame(true, false, false, 0, true, false);
        }
    }
    return CheckRebirth(b, rng);
}

// army::midX GOG 0x446660 / army::midY GOG 0x446630: the cell's reference point (generateMap: x * 44 + (odd row ? 22 : 44) + 14, y * 42 + 128), a
// double-wide stack 22 towards its facing, half the image height up. nullopt: a position outside the field.
std::optional<int32_t> MidX(const Battle& b, const BattleStack& s) {
    if (s.position < 0 || s.position >= kHexCount) return H3_REFUSED;
    int32_t x = b.squareX[size_t(s.position)];
    if (s.info.flags & kDoubleWide) x += s.orientation ? kHalfCellWidth : -kHalfCellWidth;
    return x;
}
// army::midY GOG 0x446630.
std::optional<int32_t> MidY(const Battle& b, const BattleStack& s) {
    if (s.position < 0 || s.position >= kHexCount) return H3_REFUSED;
    return b.squareY[size_t(s.position)] - int32_t(s.resources[2]) / 2;  // +0x16c: the image height
}

}  // namespace

std::optional<int32_t> NextChainLightningTarget(const Battle& b, const BattleStack& last, const CombatContext& c,
                                                Random* rng) {
    int32_t best = 999999, bestHex = -1;
    const std::optional<int32_t> x = MidX(b, last), y = MidY(b, last);
    if (!x || !y) return H3_REFUSED;
    for (int s = 0; s < kSides; ++s) {
        if (b.stackCount[size_t(s)] > kStacksPerSide) return H3_REFUSED;
        for (int32_t i = 0; i < b.stackCount[size_t(s)]; ++i) {
            if (b.massSpellTarget[size_t(s) * kSideStacks + size_t(i)]) continue;
            const StackRef r{int8_t(s), int8_t(i)};
            if (rng) {
                const std::optional<bool> works = Works(b, kChainLightning, 1 - s, r, false, c, *rng);
                if (!works) return H3_REFUSED;
                if (!*works) continue;
            } else {
                const std::optional<double> chance = CastWorkChance(b, kChainLightning, 1 - s, r, false, true, c);
                if (!chance) return H3_REFUSED;
                if (!(*chance > 0.0)) continue;
            }
            const BattleStack& t = b.At(r);
            const std::optional<int32_t> tx = MidX(b, t), ty = MidY(b, t);
            if (!tx || !ty) return H3_REFUSED;
            const int32_t dx = std::abs(*tx - *x), dy = std::abs(*ty - *y);
            const int32_t distance = int32_t(std::sqrt(double(dy * dy + dx * dx)));
            if (distance < best) {
                best = distance;
                bestHex = t.position;
            }
        }
    }
    return bestHex;
}

namespace {

// combatManager::chainLightning GOG 0x5a6360 (hex, mastery, power): 4, 4, 5, 5 strikes (g_chainLightningTargets, read past its end
// for a mastery past expert), halving the damage; each hits the stack on the hex (modifySpellDamage with the side's
// hero), marks it and looks for the next; then every stack's +0x20 is its mark and powEffect.
bool ChainLightning(Battle& b, int32_t hex, int32_t mastery, int32_t power, const game::HeroState* hero,
                    const CombatContext& c, Random& rng) {
    ClearEffects(b);
    // mouseManager::hidePointer 0x50d540 here and showPointer 0x50d5b0 at the end (host: the view's HidePointer /
    // ShowPointer; the original calls them in a quick combat too, where our hidden battle has no host).
    const bool shown = Shown(b);
    if (shown) b.view->HidePointer();
    const game::SpellInfo& sp = (*c.spells)[size_t(kChainLightning)];
    const std::optional<int32_t> effect = MasteryEffect(c, kChainLightning, mastery);
    const std::optional<int32_t> strikes = MasteryAt(c.constants->chainStrikes, mastery);
    if (!effect || !strikes) return false;
    const int32_t base = *effect + sp.power * power;
    int32_t damage = base, killed = 0, curX = 0, curY = 0;
    for (int32_t i = 0; i < *strikes; ++i) {
        if (hex < 0 || hex >= kHexCount) continue;
        const StackRef r = CellStack(b, hex);
        if (r.Null() || r.Bad()) return false;  // a null read
        BattleStack& t = b.At(r);
        if (shown) {
            // The first strike's flash (effect 37) over the stack, then a bolt from stack to stack (doBolt GOG
            // 0x5a5c20: no forks, 9 to 2 pixels thick, segments of a tenth of the way within 8..30), a pause and a
            // frame; the caster's hero says "doh" when one of the first three strikes hits its own side.
            const std::optional<int32_t> x = MidX(b, t), y = MidY(b, t);
            if (!x || !y) return false;
            if (i == 0) {
                if (!b.view->SpellEffect(kEffectChainLightningBolt, r, 0, false)) return false;
                curX = *x;
                curY = *y;
            } else {
                const int32_t dx = *x - curX, dy = *y - curY;
                const int32_t distance = int32_t(std::sqrt(double(dx * dx + dy * dy))) / 10;
                const int32_t segment = distance < 8 ? 8 : distance > 30 ? 30 : distance;
                BoltArgs a;
                a.sourceX = curX;
                a.sourceY = curY;
                a.destX = *x;
                a.destY = *y;
                a.maxSplitLength = 80;
                a.startThickness = 9;
                a.endThickness = 2;
                a.color = kBoltChainLightning;
                a.distortMin = 10;
                a.distortMax = 80;
                a.segmentLength = segment;
                if (!b.view->Bolt(a, rng)) return false;
                curX = *x;
                curY = *y;
                b.view->Delay(Ftol(double(b.view->SpeedMod()) * 100.0));  // GameTime::delay GOG 0x4f83c0
                b.view->DrawFrame(true, false, false, 0, true, false);
            }
            if (i <= 2 && t.side == b.currentActiveSide) b.heroReaction[size_t(b.currentActiveSide)] = 1;
        }
        // Inlined here: army::getController GOG 0x442690 (its result is modifySpellDamage's affectedHero, unused there)
        const std::optional<int32_t> d = SpellDamageOnTarget(damage, kChainLightning, hero, &t, c);
        if (!d) return false;
        const std::optional<int32_t> k = ApplyPhysicalDamage(t, *d);
        if (!k) return false;
        killed += *k;
        if (t.side < 0 || t.side > 1 || !Mark(b, t.side, t.sideIndex)) return false;  // getOwningSide, the bit index
        const std::optional<int32_t> next = NextChainLightningTarget(b, t, c, &rng);
        if (!next) return false;
        hex = *next;
        if (hex == -1) break;
        damage /= 2;
    }
    for (int s = 0; s < kSides; ++s)
        for (int32_t i = 0; i < b.stackCount[size_t(s)]; ++i)
            b.stacks[size_t(s)][size_t(i)].fireShieldAnimation = b.massSpellTarget[size_t(s) * kSideStacks + size_t(i)];
    // The message's damage: modifySpellDamage of the base with the caster's hero and no target.
    const std::optional<int32_t> shownDamage = SpellDamageOnTarget(base, kChainLightning, hero, nullptr, c);
    if (!shownDamage || !AfterHit(b, c, rng, sp.animation)) return false;
    if (shown) {
        b.view->DamageMessage(sp.name, 1, *shownDamage, StackRef{}, killed);
        b.view->DrawFrame(true, false, false, 0, true, false);
        b.view->ShowPointer();
    }
    return true;
}

// army::canFit(hex, 0, null) for a stack that is not in the arrays (summonElemental's prototype: its slot is -1, so
// any stack on the cell is in the way).
std::optional<bool> PrototypeFits(const Battle& b, const BattleStack& s, int32_t hex) {
    auto free = [&](int32_t h) -> std::optional<bool> {
        if (h < 0 || h >= kHexCount || h % kHexColumns == 0 || h % kHexColumns == kHexColumns - 1) return false;
        const std::optional<bool> blocked = HexBlocked(b, h);
        if (!blocked) return H3_REFUSED;
        if (*blocked) return false;
        const int8_t cs = b.field.cellSide[size_t(h)];
        return cs < 0 || (cs == s.side && b.field.cellIndex[size_t(h)] == s.sideIndex);
    };
    const std::optional<bool> head = free(hex);
    if (!head || !*head) return head;
    if (!(s.info.flags & kDoubleWide)) return true;
    const std::optional<int32_t> tail = RelativeHex(s, b, hex, s.orientation != 0 ? 1 : 4);
    if (!tail) return H3_REFUSED;
    return free(*tail);
}

// combatManager::summonElemental GOG 0x5a7080 (spell, type, power, level): from the outer column of the caster's side
// inwards (1 / 15, then 2 / 14, ...), the rows in a random order (TPickANumber(0, 10): Range(0, left - 1) picks among
// the rows left) until one fits a prototype of the creature facing the enemy; the side's summoned type is set, the gate
// is lowered for it, then addArmy of effect[level] * power creatures, summoned (bit 22).
bool SummonElemental(Battle& b, int32_t spell, int32_t type, int32_t power, int32_t level,
                     std::array<game::HeroState*, kSides> heroes, const CombatContext& c, Random& rng) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (Shown: the hidden field)
    // Inlined here: TPickANumber::TPickANumber GOG 0x50c6e0 (PickANumber)
    // Inlined here: TPickANumber::pick GOG 0x50c740 (PickANumber::Pick)
    // Inlined here: army::canFit GOG 0x446c40 (PrototypeFits); formatString GOG 0x50c600 (FormatGameText)
    const int32_t side = b.currentActiveSide;
    if (type < 0 || size_t(type) >= c.creatures->size()) return false;
    BattleStack proto;
    ConstructStack(proto);
    proto.info = (*c.creatures)[size_t(type)];
    if (Shown(b)) b.view->Time();  // the prototype's initClean reads the clock (its fidget time is not used)
    proto.side = side;
    proto.sideIndex = -1;
    proto.orientation = 1 - side;
    int32_t left = 1, right = 15, hex = -1;
    for (;;) {
        const int32_t column = side ? right : left;
        PickANumber picker(0, kHexRows - 1);
        for (;;) {
            const int32_t pick = picker.Pick(rng);
            if (pick >= 0) {
                const std::optional<bool> fits = PrototypeFits(b, proto, pick * kHexColumns + column);
                if (!fits) return false;
                if (*fits) hex = pick * kHexColumns + column;
            }
            if (pick < 0 || hex != -1) break;
        }
        if (hex != -1) break;
        ++left;
        --right;
        if (right <= 0) break;
    }
    b.summonedElemental[size_t(side)] = type;
    const bool shown = Shown(b);
    if (ShouldLowerDoor(b, proto, hex)) {
        if (shown) b.view->DrawFrame(true, false, false, 0, true, false);
        if (!LowerDoor(b)) return false;
    }
    const std::optional<int32_t> effect = MasteryEffect(c, spell, level);
    if (!effect) return false;
    const int32_t count = *effect * power;
    if (shown) {
        const game::HeroState* h = heroes[size_t(side)];
        if (!h) return false;  // m_heroes[m_currentSide]->m_name of no hero
        b.view->Message(FormatGameText(b.view->GeneralText(kTextSummonCreatures).c_str(), HeroName(*h).c_str(), count,
                                       b.view->TypeName(type, count).c_str()),
                        true, false);
    }
    const std::optional<StackRef> added = AddArmy(b, side, type, count, hex, kSummoned, heroes[size_t(side)], c, true);
    return added.has_value();
}

// combatManager::mirrorImage GOG 0x5a6c70 (hex, level), hidden: the nearest cell (distance 1..10; from the head, then a double-wide
// stack's tail; the six directions, mirrored for a stack facing left, skipping the cells next to the stack along its
// row) where the stack fits gets a clone (addArmy, bit 23, then summoned): it lasts the hero's duration bonus + spell
// power rounds, the two stacks point at each other (+0x28 / +0x24); the redraw flags of both are set. No cell: a
// message dialog (the view's NoticeDialog; nullopt in a hidden battle).
std::optional<bool> MirrorImage(Battle& b, int32_t hex, std::array<game::HeroState*, kSides> heroes,
                                const CombatContext& c) {
    StopSoundsBefore(b);  // HD.TE's HiHook 0x5a6f80 (HD_SOD 0x01099db0)
    if (hex < 0 || hex >= kHexCount) return true;
    const StackRef src = CellStack(b, hex);
    if (src.Null() || src.Bad()) return H3_REFUSED;  // a null read
    const int32_t side = b.currentActiveSide;
    for (int32_t distance = 1; distance < 11; ++distance) {
        for (int32_t part = 0; part < 2; ++part) {
            const BattleStack& s = b.At(src);
            int32_t from;
            if (part == 0) {
                from = s.position;
            } else {
                if (!(s.info.flags & kDoubleWide)) continue;
                from = s.position + (s.orientation ? 1 : -1);  // offsetToFront(-1)
            }
            const bool right = s.orientation == 1;
            for (int32_t k = 0; k < kHexDirections; ++k) {
                const int32_t dir = right ? k : kHexDirections - 1 - k;
                if (right && dir == 1 && part == 0 && distance == 1) continue;
                if (right && dir == 4 && part == 0 && distance == 1) continue;
                if (right && dir == 4 && part == 1 && distance <= 2) continue;
                if (s.orientation == 0 && dir == 4 && part == 0 && distance == 1) continue;
                if (s.orientation == 0 && dir == 1 && part == 0 && distance == 1) continue;
                if (s.orientation == 0 && dir == 1 && part == 1 && distance <= 2) continue;
                int32_t h = from;
                for (int32_t step = 0; step < distance; ++step) {
                    const std::optional<int32_t> next = AdjacentHexNoArmy(b, h, dir);
                    if (!next) return H3_REFUSED;
                    h = *next;
                    if (h < 0 || h >= kHexCount || h % kHexColumns == 0 || h % kHexColumns == kHexColumns - 1) continue;
                    if (mod::HdPlusInPlaceOf(&mod::Options::SodSp::cloneBug) && HdPlusOwnCells(b, b.At(src), h)) {
                        mod::NoteChange("HD+: a clone off its source's cells");
                        continue;
                    }
                    const std::optional<bool> fits = CanFit(b, src, h);
                    if (!fits) return H3_REFUSED;
                    if (!*fits) continue;
                    const std::optional<StackRef> added =
                        AddArmy(b, side, b.At(src).type, b.At(src).count, h, kClone, heroes[size_t(side)], c);
                    if (!added) return H3_REFUSED;
                    const StackRef m = CellStack(b, h);
                    if (m.Null() || m.Bad()) return H3_REFUSED;  // a null read
                    BattleStack& mirror = b.At(m);
                    mirror.info.flags |= kSummoned;
                    const game::HeroState* hero = heroes[size_t(side)];
                    if (!hero) return H3_REFUSED;  // a null read
                    mirror.cloneDuration = SpellDurationBonus(*hero, c) + b.spellPower[size_t(side)];
                    b.At(src).cloneId = mirror.sideIndex;
                    mirror.unk24 = b.At(src).sideIndex;  // +0x24: the clone's source
                    const int32_t dx = b.squareX[size_t(b.At(src).position)] - b.squareX[size_t(mirror.position)];
                    const int32_t dy = b.squareY[size_t(b.At(src).position)] - b.squareY[size_t(mirror.position)];
                    ResetLimitCreature(b);
                    if (!MarkRedraw(b, b.field.cellSide[size_t(h)], b.field.cellIndex[size_t(h)]) ||
                        !MarkRedraw(b, b.field.cellSide[size_t(hex)], b.field.cellIndex[size_t(hex)]))
                        return H3_REFUSED;
                    // Visible: the clone slides out of its source in 16 frames of 50 ms.
                    const bool shown = Shown(b);
                    if (shown) {
                        b.view->ComputeMaxExtent();
                        for (int32_t frame = 0; frame < 16; ++frame) {
                            mirror.xOffset = dx * (16 - frame) / 16;
                            mirror.yOffset = dy * (16 - frame) / 16;
                            b.view->DrawFrame(true, true, false, 50, true, true);
                        }
                    }
                    mirror.xOffset = 0;
                    mirror.yOffset = 0;
                    if (shown) {
                        if (!b.view->UpdateGrid(false, true)) return H3_REFUSED;
                        b.view->DrawFrame(true, false, false, 0, true, false);
                    }
                    return true;
                }
            }
        }
    }
    // No cell: normalDialog GOG 0x4f6570 (GENRLTXT 189 "the mirror image failed", an OK box) and the cast goes on
    // (parity P4: a crowded field is an ordinary state; ours had refused). The original shows the box in a quick
    // combat too; a hidden battle here has no host for it (refused).
    if (!b.view) return refusal::Note("h3/combat/cast_spell.cpp mirrorImage: no host for the box", __LINE__), std::nullopt;
    if (!b.view->NoticeDialog(b.view->GeneralText(kTextMirrorImageFailed))) return H3_REFUSED;
    return true;
}

}  // namespace

// combatManager::placeObstacle GOG 0x4669b0 (obstacle, id, hex, attributes): the shape's cells (an odd anchor row
// shifts the cells of even rows left) get the attributes and the index, the anchor bit 0 and the index. false: a cell
// outside the squares.
bool PlaceObstacle(Battle& b, int32_t id, int32_t hex, uint8_t attributes) {
    const bool oddRow = ((hex / kHexColumns) & 1) != 0;
    for (int8_t off : b.obstacles[size_t(id)].cells) {
        int32_t cell = off + hex;
        if (oddRow && !((cell / kHexColumns) & 1)) --cell;
        if (cell < 0 || cell >= kHexCount) return false;
        b.field.obstacleBits[size_t(cell)] |= attributes;
        b.obstacleIndex[size_t(cell)] = id;
    }
    if (hex < 0 || hex >= kHexCount) return false;
    b.field.obstacleBits[size_t(hex)] |= 1;
    b.obstacleIndex[size_t(hex)] = id;
    return true;
}

// A new spell obstacle at the end of the vector, placed at hex.
bool AddObstacle(Battle& b, const std::vector<int8_t>& shape, uint8_t anchor, int32_t side, uint8_t visible,
                 int32_t damage, int32_t duration, int32_t dispelEffect, int32_t hex, uint8_t attributes,
                 int16_t shapeId) {
    Battle::Obstacle o;
    o.shape = shapeId;
    o.present = true;  // ResourceManager::GetSprite of the shape's DEF
    o.anchor = anchor;
    o.ownerSide = int8_t(side);
    o.triggered = visible;
    o.damage = damage;
    o.duration = duration;
    o.dispelEffect = dispelEffect;
    o.cells = shape;
    b.obstacles.push_back(o);
    if (Shown(b)) b.view->ObstacleAdded(b.obstacles.size() - 1);  // the shape's sprite on the screen
    return PlaceObstacle(b, int32_t(b.obstacles.size()) - 1, hex, attributes);
}

namespace {

// Quicksand and Land Mine: 4, 4, 6, 8 cells by mastery (a table each, read past its end for a mastery past expert),
// drawn by TPickANumber(0, 186) among the cells that are not in the edge columns, have no obstacle bits (0x3f), no
// stack and no corpse; each gets an obstacle of the caster's side, visible to the enemy when the enemy is on its native
// terrain.
bool ScatterObstacles(Battle& b, bool mines, int32_t mastery, int32_t power, const CombatContext& c, Random& rng) {
    const int32_t side = b.currentActiveSide;
    const bool shown = Shown(b);
    const game::SpellInfo& sp = (*c.spells)[size_t(mines ? kLandMine : kQuicksand)];
    const std::optional<int32_t> count =
        MasteryAt(mines ? c.constants->landMineCount : c.constants->quicksandCount, mastery);
    if (!count) return false;
    int32_t damage = 0;
    if (mines) {
        const std::optional<int32_t> effect = MasteryEffect(c, kLandMine, mastery);
        if (!effect) return false;
        damage = *effect + sp.power * power;
    }
    // Visible: the placement's sample resource (GetSample before the picks, disposed after them). HD.Option.AsyncSounds
    // (re/notes/hd_mod.md "Block D2"): GetSample's call a no-op that keeps the name (HiHooks 0x5a067e / 0x5a088c ->
    // 0x010365a0), each placement's memorySample a launchSample(name, -1, 3) (0x5a071a / 0x5a0934 -> 0x010365b0), the
    // wait and the dispose NOPed (0x5a07e1 / 0x5a0a03, 0x5a0814 / 0x5a0a37: the latter also skip the picker's
    // destructor - a leak of its cell buffer, no state).
    const bool async = mod::Current().hd.asyncSounds;
    const std::string sample = mines ? "landmine.wav" : "Quiksand.wav";
    struct SoundResource {
        BattleView* view;
        const std::string& name;
        ~SoundResource() {
            if (view) view->CloseSoundResource(name);
        }
    } resource{shown && !async ? b.view : nullptr, sample};
    if (shown && !async) b.view->OpenSoundResource(sample);
    PickANumber picker(0, kHexCount - 1);
    for (int32_t i = 0; i < *count; ++i) {
        int32_t hex;
        do {
            hex = picker.Pick(rng);
        } while (hex >= 0 && (hex % kHexColumns == 0 || hex % kHexColumns == kHexColumns - 1 ||
                              (b.field.obstacleBits[size_t(hex)] & kCellObstacleMask) ||
                              b.field.cellSide[size_t(hex)] >= 0 || b.dead[size_t(hex)].count > 0));
        if (hex < 0) break;
        // Visible: the placement's sample (memorySample of Quiksand.wav / landmine.wav) and the spell's effect at the
        // cell; after the placement a frame, the sample waited for.
        int32_t sound = -1;
        if (shown && async)
            b.view->LaunchSound(sample);
        else if (shown)
            sound = b.view->PlayResourceSound(sample);
        if (shown && !b.view->SpellEffectAtHex(sp.animation, hex, kSpellEffectDelay, true)) return false;
        if (!AddObstacle(b, kSingleHex, uint8_t(hex), side, b.onNativeTerrain[size_t(1 - side)], damage, 0,
                         mines ? kEffectDispelLandMine : kEffectDispelQuicksand, hex,
                         mines ? kCellLandMine : kCellQuicksand,
                         int16_t(mines ? kObstacleShapeLandMine : kObstacleShapeQuicksand)))
            return false;
        if (shown) {
            b.view->DrawFrame(true, false, false, 0, true, false);
            // host: WaitResourceSound — soundManager::waitSample GOG 0x599ec0 (placeSample, -1)
            if (!async) b.view->WaitResourceSound(sound);
        }
    }
    return true;
}

// combatManager::getSpellWallHex(hex, row, side): row 1 is the row above, shifted towards the enemy on the grid's
// stagger; row 2 two rows above.
int32_t SpellWallHex(int32_t hex, int32_t row, int32_t side) {
    if (row == 1) {
        int32_t h = hex - kHexColumns;
        if ((hex / kHexColumns) & 1) {
            if (side == 1) --h;
        } else if (side == 0) {
            ++h;
        }
        return h;
    }
    if (row == 2) return hex - 2 * kHexColumns;
    return hex;
}

// combatManager::earthquake GOG 0x5a7c80 (mastery), hidden: effect[mastery] hits, each on a wall target still standing
// above the hits it already took — counted by strength > hits, but chosen (Range(1, candidates)) among the targets
// with any strength (the original's mismatch); then damageWall of every target by its hits. The mouse pointer is shown
// again even in a quick combat. The mismatch cannot pick a ninth "target" past the array: every counted target
// (strength > hits >= 0) also has a strength other than 0, so the roll always lands on one of the eight.
bool Earthquake(Battle& b, int32_t mastery, const CombatContext& c, Random& rng) {
    // Visible: the battlefield shaken first (three passes of 15 offsets), then the blasts at the walls hit, which
    // take their damage at the blast's impact frame (EarthquakeShake / EarthquakeBlast).
    const bool shown = Shown(b);
    if (shown && !b.view->EarthquakeShake()) return false;
    std::array<int32_t, kWallTargetCount> counts{};
    int32_t drawn = 0;
    auto strength = [&](int32_t i) { return b.wallLevel[size_t(kWallTargets[size_t(i)].wall)]; };
    const std::optional<int32_t> hits = MasteryEffect(c, kEarthquake, mastery);
    if (!hits) return false;
    int32_t remaining = *hits;
    while (remaining-- > 0) {
        int32_t candidates = 0;
        for (int32_t i = 0; i < kWallTargetCount; ++i)
            if (strength(i) > counts[size_t(i)]) ++candidates;
        if (candidates == 0) break;
        int32_t roll = rng.Range(1, candidates);
        int32_t chosen;
        for (chosen = 0; chosen < kWallTargetCount; ++chosen)
            if (strength(chosen) != 0 && --roll == 0) break;
        if (chosen == kWallTargetCount) return false;  // unreachable (see above): counts[8] would be past the array
        if (counts[size_t(chosen)] == 0) ++drawn;
        ++counts[size_t(chosen)];
    }
    if (drawn != 0 && shown) {
        b.view->LaunchSound("WallHit.82m");  // launchSample GOG 0x59a590
        bool ok = true;
        const std::function<void(int32_t)> damage = [&](int32_t i) {
            if (!DamageWall(b, i, counts[size_t(i)], c.constants->wallColumns)) ok = false;
        };
        if (!b.view->EarthquakeBlast(counts, damage) || !ok) return false;
    } else {
        for (int32_t i = 0; i < kWallTargetCount; ++i)
            if (!DamageWall(b, i, counts[size_t(i)], c.constants->wallColumns)) return false;
    }
    // showPointer(0) also in a quick combat (H-3): a hidden battle with a host view (h3_game's) forwards it.
    if (b.view) b.view->ShowPointer();
    return true;
}

// combatManager::findResurrectionTarget(side, hex, creatureSpell) / findAnimateDeadTarget(side, hex): the stack on the
// hex (the side's, alive / undead, below its starting count, a positive chance), or, on a cell that is not blocked
// (obstacle bit 1), the cell's corpses from the last back: the side's, alive / undead, whose other half's cell (a
// double-wide corpse: second 0 the cell to the right, 1 to the left) is free and not blocked, with a positive chance
// (validSpellTargetArmy with Resurrection / Animate Dead, first target). nullopt: a read outside the arrays.
std::optional<StackRef> FindResurrectionTarget(const Battle& b, bool animate, int32_t side, int32_t hex,
                                               int32_t creatureSpell, const CombatContext& c) {
    if (hex < 0 || hex >= kHexCount) return StackRef{};
    const int32_t spell = animate ? kAnimateDead : kResurrection;
    const uint32_t needed = animate ? kUndead : kAlive;
    auto valid = [&](StackRef r) {  // validSpellTargetArmy(spell, side, r, first, creatureSpell)
        return ValidSpellTarget(b, spell, side, r, true, c, animate ? 0 : creatureSpell);
    };
    if (b.field.cellSide[size_t(hex)] >= 0) {
        const StackRef r = CellStack(b, hex);
        if (r.Bad()) return H3_REFUSED;
        const BattleStack& t = b.At(r);
        if (t.side != side || !(t.info.flags & needed) || t.count >= t.startCount) return StackRef{};
        const std::optional<bool> ok = valid(r);
        if (!ok) return H3_REFUSED;
        return *ok ? r : StackRef{};
    }
    if (b.field.obstacleBits[size_t(hex)] & kCellBlocked) return StackRef{};
    const DeadList& d = b.dead[size_t(hex)];
    // m_bodiesInHex unchecked (CMB-F06): an index past 14 reads the cell's next bytes (DeadRowByte).
    for (int32_t i = d.count - 1; i >= 0; --i) {
        const std::optional<int8_t> deadSide = DeadRowByte(b, hex, kDeadRowSide, i);
        if (!deadSide) return H3_REFUSED;
        if (*deadSide != side) continue;
        const std::optional<int8_t> slot = DeadRowByte(b, hex, kDeadRowSlot, i);
        if (!slot) return H3_REFUSED;
        // &m_armies[0][0] + side * 21 + slot, both bytes signed and unchecked (GOG 0x5a3d7c..0x5a3da8): a side-1
        // corpse with slot -21..-1 is side 0's stack 21 + slot. Outside army[2][21] the read lands in the
        // combatManager's other fields or before it, which we do not hold.
        const int32_t flat = *deadSide * kStacksPerSide + *slot;
        if (flat < 0 || flat >= kSides * kStacksPerSide) return H3_REFUSED;
        const StackRef r{int8_t(flat / kStacksPerSide), int8_t(flat % kStacksPerSide)};
        if (!(b.At(r).info.flags & needed)) continue;
        const std::optional<int8_t> second = DeadRowByte(b, hex, kDeadRowSecond, i);
        if (!second) return H3_REFUSED;
        for (int32_t part = 0; part < 2; ++part) {
            if (*second != part) continue;
            const int32_t other = part == 0 ? hex + 1 : hex - 1;
            if (other < 0 || other >= kHexCount) return H3_REFUSED;
            if (b.field.cellSide[size_t(other)] >= 0 || (b.field.obstacleBits[size_t(other)] & kCellBlocked)) goto next;
        }
        {
            const std::optional<bool> ok = valid(r);
            if (!ok) return H3_REFUSED;
            if (*ok) return r;
        }
    next:;
    }
    return StackRef{};
}

// combatManager::findAnimateDeadTarget GOG 0x5a3f50 (side, hex): findResurrectionTarget's rules with undead for alive
// and Animate Dead's chance (no creature spell).
std::optional<StackRef> FindAnimateDeadTarget(const Battle& b, int32_t side, int32_t hex, const CombatContext& c) {
    return FindResurrectionTarget(b, true, side, hex, 0, c);
}

}  // namespace

int32_t SpellWallHexOf(int32_t hex, int32_t row, int32_t side) { return SpellWallHex(hex, row, side); }

std::optional<StackRef> FindSpellTarget(const Battle& b, int32_t spell, int32_t side, int32_t hex, bool first,
                                        int32_t creatureSpell, const CombatContext& c) {
    if (hex < 0 || hex >= kHexCount) return StackRef{};
    if ((spell == kSacrifice && first) || spell == kResurrection)
        return FindResurrectionTarget(b, false, side, hex, creatureSpell, c);
    if (spell == kAnimateDead) return FindAnimateDeadTarget(b, side, hex, c);
    const StackRef t = CellStack(b, hex);
    if (t.Bad()) return H3_REFUSED;
    return t;
}


std::optional<StackRef> ResurrectionTarget(const Battle& b, int32_t spell, int32_t side, int32_t hex,
                                           int32_t creatureSpell, const CombatContext& c) {
    if (spell == kAnimateDead) return FindAnimateDeadTarget(b, side, hex, c);
    return FindResurrectionTarget(b, false, side, hex, creatureSpell, c);
}

std::optional<bool> ValidSpellTarget(const Battle& b, int32_t spell, int32_t mastery, int32_t hex, int32_t side,
                                     bool first, int32_t creatureSpell, const CombatContext& c) {
    if (hex < 0 || hex >= kHexCount) return false;
    // A spell past the 81 rows (a hacked spellbook / creature spell) reads akSpellTraits' row there unchecked: the
    // .data after the table (from 0x687f58, the table's own pointer cell, then run-time globals) is memory the file
    // does not hold: refused, not answered false (DI-Q8-9).
    if (spell < 0 || spell >= kSpellSlots) return H3_REFUSED;
    const game::SpellInfo& sp = (*c.spells)[size_t(spell)];
    auto freeCell = [&](int32_t h) {
        return h >= 0 && h < kHexCount && h % kHexColumns != 0 && h % kHexColumns != kHexColumns - 1 &&
               !(b.field.obstacleBits[size_t(h)] & kCellObstacleMask) && b.field.cellSide[size_t(h)] < 0;
    };
    if (sp.flags & (kSpellTraitSingleTarget | kSpellTraitSingleBelowAdvanced | kSpellTraitSingleBelowExpert |
                    kSpellTraitMassDamage)) {
        const std::optional<StackRef> t = FindSpellTarget(b, spell, side, hex, first, creatureSpell, c);
        if (!t) return H3_REFUSED;
        if (t->Null()) return false;
        return ValidSpellTarget(b, spell, side, *t, first, c, creatureSpell);  // validSpellTargetArmy
    }
    if (sp.flags & kSpellTraitRemoveObstacle) {
        if (b.obstacleIndex[size_t(hex)] < 0) return false;
        const uint8_t bits = b.field.obstacleBits[size_t(hex)];
        switch (FromRaw<SecondarySkillLevel>(mastery)) {
        case SecondarySkillLevel::None:
        case SecondarySkillLevel::Basic:
            return !(bits & kMagicObstacles);
        case SecondarySkillLevel::Advanced:
            return !(bits & kMagicObstacles) || (bits & kCellFireWall);
        case SecondarySkillLevel::Expert:
            return true;
        default:
            return false;
        }
    }
    if (spell == kFireWall) {
        const int32_t n = mastery < kAdvancedMastery ? 2 : 3;
        for (int32_t i = 0; i < n; ++i)
            if (!freeCell(SpellWallHex(hex, i, b.currentActiveSide))) return false;
    } else if (spell == kForceField) {
        const bool oddRow = ((hex / kHexColumns) & 1) != 0;
        for (int8_t off : mastery >= kAdvancedMastery ? kForceField3 : kForceField2) {
            int32_t h = hex + off;
            if (oddRow && !((h / kHexColumns) & 1)) --h;
            if (!freeCell(h)) return false;
        }
    }
    return true;
}

std::optional<bool> HasValidSpellTarget(const Battle& b, int32_t spell, int32_t mastery, int32_t side, bool first,
                                        int32_t creatureSpell, const CombatContext& c) {
    for (int32_t hex = 0; hex < kHexCount; ++hex) {
        if (hex % kHexColumns == 0 || hex % kHexColumns == kHexColumns - 1) continue;
        if (spell == kChainLightning && b.field.cellSide[size_t(hex)] >= 0) {
            const StackRef r = CellStack(b, hex);
            if (r.Bad()) return H3_REFUSED;
            if (b.At(r).side == side) continue;
        }
        const std::optional<bool> valid = ValidSpellTarget(b, spell, mastery, hex, side, first, creatureSpell, c);
        if (!valid) return H3_REFUSED;
        if (*valid) return true;
    }
    return false;
}

int32_t ElementalType(int32_t spell) {
    switch (spell) {
    case kSummonFire: return Raw(CreatureId::FireElemental);
    case kSummonEarth: return Raw(CreatureId::EarthElemental);
    case kSummonWater: return Raw(CreatureId::WaterElemental);
    case kSummonAir: return Raw(CreatureId::AirElemental);
    default: return -1;              // CREATURE_NONE
    }
}

bool CanCastSpells(const Battle& b, int32_t side, bool heroSpell, const CombatContext& c) {
    if (!heroSpell && b.field.specialTerrain == kSpecialCursedGround) return false;  // no creature spells
    if (b.antiMagicGarrison) return false;
    if (heroSpell) {
        const game::HeroState* h = b.field.heroes[size_t(side)];
        if (!h || !Wears(h, ArtifactId::Spellbook, c)) return false;
    }
    if (Wears(b.field.heroes[0], ArtifactId::OrbOfInhibition, c) ||
        Wears(b.field.heroes[1], ArtifactId::OrbOfInhibition, c))
        return false;
    return true;
}

int32_t SpellDurationBonus(const game::HeroState& h, const CombatContext& c) {
    int32_t bonus = 0;
    if (Wears(&h, ArtifactId::CollarOfConjuring, c)) bonus += 1;
    if (Wears(&h, ArtifactId::RingOfConjuring, c)) bonus += 2;
    if (Wears(&h, ArtifactId::CapeOfConjuring, c)) bonus += 3;
    if (Wears(&h, ArtifactId::RingOfTheMagi, c)) bonus += 50;
    return bonus;
}

std::optional<StackRef> AddArmy(Battle& b, int32_t side, int32_t type, int32_t count, int32_t hex, uint32_t attributes,
                                const game::HeroState* hero, const CombatContext& c, bool fizzle) {
    if (side < 0 || side > 1) return H3_REFUSED;
    bool replaced = false;
    int32_t slot = -1;
    for (int32_t k = 0; k < kStacksPerSide - 1; ++k) {
        const BattleStack& s = b.stacks[size_t(side)][size_t(k)];
        if (s.type == -1) {
            slot = k;
            break;
        }
        if (s.count == 0 && (s.info.flags & kStackGone) && (s.info.flags & kSummoned)) {
            slot = k;
            replaced = true;
            break;
        }
    }
    if (slot == -1) return StackRef{};
    if (hex < 0 || hex >= kHexCount) return H3_REFUSED;  // a cell outside the squares
    if (b.field.cellSide[size_t(hex)] >= 0) return StackRef{};
    const StackRef r{int8_t(side), int8_t(slot)};
    StackLinks& links = b.Links(r);
    links.auraSources.clear();  // army::initClean
    links.auraTargets.clear();
    // army::initClean's GameTime::get: the battle's time in a hidden battle, the clock in a visible one.
    const uint32_t now = Shown(b) ? b.view->Time() : c.now;
    if (!InitStack(b.At(r), type, count, hero, side, slot, hex, -1, now, b.field, c)) return H3_REFUSED;
    if (!AddAura(b, r)) return H3_REFUSED;
    // army::loadResources (visible: the sprites and the frame traits) and, fizzled in, the stack's appearance.
    // host: StackAdded — ResourceManager::GetSample GOG 0x55c720 (army::loadResources' sounds, inlined by GOG:
    // ui::LoadStackResources)
    if (Shown(b) && !b.view->StackAdded(r, false)) return H3_REFUSED;
    b.At(r).info.flags |= attributes;
    if (!replaced) ++b.stackCount[size_t(side)];
    if (fizzle && Shown(b) && !b.view->StackAdded(r, true)) return H3_REFUSED;
    return r;
}

namespace {

// SoD_SP's AIMagicMirror, the castSpell HiHook's link of SoD_SP (on castSpell's entry, handler 0x1000b0c0; HD's links in the same
// chain are not ported: the original). In single player, while the action is a hero's spell (+0x3c = 1) of a side
// that is not a local human, a single-target spell (H3Spell::SingleTarget(spell, the level argument)) other than
// Dispel and Sacrifice aimed at a stack of the other side with a Magic Mirror chance is turned, by SoD_SP's own roll,
// onto a stack of the caster's side: TPickANumber(0, count - 1) by the game's generator until a stack not gone nor
// an arrow tower (none: the second hex stays). The second hex is castSpell's mirror target, as the human's command
// sets it (human.cpp). A quick spell (SodSpQuickCasting) skips the first tests. A mass spell has the hex -1 (the level
// argument is 0, so SingleTarget says yes to it): the handler reads the cell before the first. Turning such a spell
// makes the visible cast read a null stack (the mod's game ends there): ours leaves it as it is. false: refused (a
// target hex past the squares).
bool AiMagicMirror(const Battle& b, int32_t spell, int32_t hex, int32_t& secondHex, int32_t level,
                   const CombatContext& c, Random& rng) {
    // Inlined here: TPickANumber::TPickANumber GOG 0x50c6e0 (PickANumber)
    // Inlined here: TPickANumber::pick GOG 0x50c740 (PickANumber::Pick)
    constexpr int32_t kHeroCastAction = 1;
    // "Cell -1" is combatManager +0x154: its army side and slot (+0x18, +0x19) are bytes of m_curDrawGridShade (+0x107).
    constexpr int32_t kNoCell = -1;
    constexpr size_t kNoCellSide = 0x154 + 0x18 - 0x107, kNoCellSlot = kNoCellSide + 1;
    const int32_t side = b.currentActiveSide;
    const bool ai = mod::SodSp(&mod::Options::SodSp::aiMagicMirror) && !mod::Multiplayer() &&
                    b.nextAction == kHeroCastAction && !b.localHuman[size_t(side)] &&
                    SingleTarget((*c.spells)[size_t(spell)], level) && spell != kDispel && spell != kSacrifice;
    if (!ai && !SodSpQuickCasting()) return true;
    if (hex < kNoCell || hex >= kHexCount) return false;
    const StackRef t = hex == kNoCell ? StackOf(int8_t(b.gridShade[kNoCellSide]), int8_t(b.gridShade[kNoCellSlot]))
                                      : CellStack(b, hex);
    if (t.Null()) return true;
    if (t.Bad()) return false;
    const BattleStack& target = b.At(t);
    if (target.side == side) return true;
    const int32_t chance = MagicMirrorChance(target, c);
    if (chance <= 0) return true;
    if (mod::SodSpRandFollowsGame()) mod::SodSpRandState() = rng.State();
    if (!mod::AiMagicMirrorRoll(chance)) return true;
    if (hex == kNoCell && Shown(b)) return true;
    PickANumber picker(0, b.stackCount[size_t(side)] - 1);
    for (;;) {
        const int32_t i = picker.Pick(rng);
        if (i < 0) return true;
        const BattleStack& s = b.stacks[size_t(side)][size_t(i)];
        if ((s.info.flags & kStackGone) || s.type == kArrowTower) continue;
        secondHex = s.position;
        mod::NoteChange("AIMagicMirror");
        return true;
    }
}

}  // namespace

bool& SodSpQuickCasting() {
    static bool casting = false;
    return casting;
}

std::optional<bool> CastSpell(Battle& b, int32_t spell, int32_t hex, Caster caster, int32_t secondHex, int32_t level,
                              int32_t power, std::array<game::HeroState*, kSides> heroes, const CombatContext& c,
                              Random& rng) {
    // Inlined here: hero::useSpell GOG 0x4d92d0 (the spell points less the cost, not below 0)
    // ui only: combatManager::spellEffect GOG 0x496a10 and ResourceManager::GetSprite GOG 0x55c7b0 (the visible
    // ui only: effect's frames and sprite: the view's spell frames)
    // Inlined here: game::isHuman GOG 0x4ce940 (b.notAi: setupCombat's copy of the side's player flag)
    if (!Runs(b) || spell < 0 || spell >= kSpellSlots) return H3_REFUSED;
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return H3_REFUSED;
    // HD.TE's HiHook 0x5a0140 (HD_SOD 0x01099e10): the four elementals only.
    if (spell == kSummonFire || spell == kSummonEarth || spell == kSummonWater || spell == kSummonAir) StopSoundsBefore(b);
    if (!AiMagicMirror(b, spell, hex, secondHex, level, c, rng)) return H3_REFUSED;
    const int32_t other = 1 - side;
    game::HeroState* casting = caster == Caster::Creature ? nullptr : heroes[size_t(side)];
    game::HeroState* otherHero = heroes[size_t(other)];
    const game::SpellInfo& sp = (*c.spells)[size_t(spell)];
    const bool shown = Shown(b);
    BattleView* const v = shown ? b.view : nullptr;

    int32_t mastery;
    if (caster == Caster::Hero) {
        if (!casting) return H3_REFUSED;
        const std::optional<int32_t> e = adv::SpellExpertise(*casting, spell, b.field.specialTerrain, *c.tables);
        if (!e) return H3_REFUSED;
        mastery = *e;
    } else {
        mastery = b.field.specialTerrain == kMagicPlains ? kExpertMastery : level;
    }

    int32_t manaCost = 0;
    if (caster == Caster::Hero) {
        if (!CanCastSpells(b, side, true, c)) {
            // GOG 0x59fef8..0x59ff3f: "%s's incantation has no effect" (GENERAL_TEXT 542) with the casting hero's
            // name in g_text, an OK box, and the cast ends there. Without a host for the box: refused.
            if (!b.view) return H3_REFUSED;
            char text[768];
            const std::string format = b.view->GeneralText(kTextIncantationFails);
            const int n = std::snprintf(text, sizeof text, format.c_str(), HeroName(*casting).c_str());
            if (n < 0 || size_t(n) >= sizeof text) return H3_REFUSED;  // past g_text
            if (!b.view->NoticeDialog(text)) return H3_REFUSED;
            return false;
        }
        if (otherHero && otherHero->secSkill[kEagleEyeSkill] > 0 && !InSpellbook(*otherHero, spell) &&
            otherHero->secSkill[kEagleEyeSkill] + 1 >= sp.level) {
            const std::optional<float> chance = EagleEyeChance(*otherHero, c);
            if (!chance) return H3_REFUSED;
            if (rng.Range(1, kPercentMax) <= Ftol(double(*chance) * 100.0)) b.eagleEye[size_t(other)].insert(spell);
        }
        const std::optional<int32_t> cost =
            adv::SpellCost(*casting, spell, b.hasArmyGroup[size_t(other)] ? b.armyGroupTypes[size_t(other)].data() : nullptr,
                           b.field.specialTerrain, *c.tables);
        if (!cost) return H3_REFUSED;
        manaCost = *cost;
        const int32_t left = int32_t(casting->spellPoints) - manaCost;
        casting->spellPoints = int16_t(left > 0 ? left : 0);
        b.spellsCast[size_t(side)] = 1;
        // The spell button dimmed for a human side's player (game::isHuman: the sides' human flags +0x54a4 are set
        // from it at the battle's start) unless the debug flag: widgetSetStatus(0x7d8, 0x4008), the window's.
        // host: SpellButtonDimmed - heroWindow::widgetSetStatus GOG 0x5feed0 (0x7d8, 0x4008)
        if (b.notAi[size_t(side)] && !b.debugFlags[0] && Shown(b)) b.view->SpellButtonDimmed();
    }
    if (!TurnOffSelector(b) || !TurnOffHighlighter(b)) return H3_REFUSED;

    StackRef target;
    if (hex >= 0 && hex < kHexCount && SingleTarget(sp, mastery)) {
        // covers: combatManager::findAnimateDeadTarget GOG 0x5a3f50 via FindSpellTarget -> FindAnimateDeadTarget
        const std::optional<StackRef> t = FindSpellTarget(b, spell, side, hex, true, int32_t(caster), c);
        if (!t) return H3_REFUSED;
        target = *t;
    }
    if (caster == Caster::Hero) {
        power = b.spellPower[size_t(side)];
        if (sp.flags & kSpellTraitTimeScale) power += SpellDurationBonus(*casting, c);
    }
    // The cast animation reads the hero's class and sex tables (castX/castY, even in a quick combat).
    if (caster != Caster::Creature &&
        (!casting || casting->heroClass < 0 || casting->heroClass >= content::IdTraits<HeroClass>::kOriginalCount ||
         casting->id < 0 || casting->id >= content::IdTraits<content::HeroId>::kOriginalCount))
        return H3_REFUSED;
    // The cast point: the hero's hand after its cast frames, or the casting stack's middle.
    int32_t castX = 0, castY = 0;
    if (caster != Caster::Creature) {
        if (shown && !v->HeroCastStart(side, castX, castY)) return H3_REFUSED;
    } else if (shown) {
        const int32_t s = b.currentMonSide, i = b.currentMonIndex;  // getCurrentArmy
        if (s < 0 || s > 1 || i < 0 || i >= kStacksPerSide) return H3_REFUSED;
        const std::optional<int32_t> x = MidX(b, b.stacks[size_t(s)][size_t(i)]), y = MidY(b, b.stacks[size_t(s)][size_t(i)]);
        if (!x || !y) return H3_REFUSED;
        castX = *x;
        castY = *y;
    }

    bool redirected = false;
    if (secondHex != -1 && spell != kTeleport && spell != kSacrifice) {
        // Magic Mirror's effect over the first target (none: the original reads a null stack).
        if (shown && (target.Null() || !v->SpellEffect((*c.spells)[size_t(kSpellMagicMirror)].animation, target,
                                                       kSpellEffectDelay, false)))
            return H3_REFUSED;
        const std::optional<StackRef> t = FindSpellTarget(b, spell, other, secondHex, false, int32_t(caster), c);
        if (!t) return H3_REFUSED;
        target = *t;
        redirected = true;
    }
    bool works = true;
    if (caster != Caster::Creature && !target.Null()) {
        const std::optional<double> chance = CastWorkChance(b, spell, side, target, redirected, true, c, int32_t(caster));
        if (!chance) return H3_REFUSED;
        works = rng.Range(1, kPercentMax) <= Ftol(*chance * double(kChanceScale));
    }
    // From here the mastery indexes effect[] and the spells' own tables unchecked: a mastery past expert (a hacked
    // school level up to 127) reads on (MasteryEffect, MasteryAt).
    auto message = [&](StackRef t) { return ShowSpellMessage(b, caster, spell, t, c); };
    auto effectOn = [&](StackRef t, bool wince) {
        return !shown || v->SpellEffect(sp.animation, t, kSpellEffectDelay, wince);
    };
    if (works) {
        if (shown) v->LaunchSound(sp.soundNameVa ? sp.soundName : BattleView::NullSoundName());  // launchSample(traits->m_sample, -1, 3)
        auto needTarget = [&]() { return !target.Null(); };
        switch (spell) {
        case kMagicArrow:
        case kIceBolt:
        case kLightningBolt:
        case kTitansBolt:
        case kImplosion: {
            if (!needTarget()) return H3_REFUSED;
            if (shown) {
                if (spell == kMagicArrow && !v->SpellMissile(kMissileMagicArrow, castX, castY, target))
                    return H3_REFUSED;
                if (spell == kIceBolt && !v->SpellMissile(kMissileIceBolt, castX, castY, target)) return H3_REFUSED;
                if ((spell == kLightningBolt || spell == kTitansBolt) &&
                    !v->SpellEffect(kEffectLightningBolt, target, kBoltEffectDelay, false))
                    return H3_REFUSED;
            }
            BattleStack& t = b.At(target);
            const std::optional<int32_t> damage = TargetSpellDamage(b, spell, power, mastery, casting, target, c);
            if (!damage) return H3_REFUSED;
            const std::optional<int32_t> deaths = ApplyPhysicalDamage(t, *damage);
            if (!deaths) return H3_REFUSED;
            int32_t sound = -1;
            if (spell == kIceBolt && shown) sound = v->PlaySound("IceRayEx.wav");
            if (spell != kIceBolt || shown) t.fireShieldAnimation = 1;  // Ice Bolt sets it only when visible
            if (!AfterHit(b, c, rng, sp.animation)) return H3_REFUSED;
            if (shown) {
                v->DamageMessage(sp.name, 1, *damage, target, *deaths);
                if (spell == kIceBolt) v->WaitSound(sound);
            }
            if (!CheckRebirth(b, rng)) return H3_REFUSED;
            break;
        }
        case kStone:
            if (!needTarget()) return H3_REFUSED;  // a null read
            if (!ApplySpell(b, target, spell, power, mastery, casting, c) || !message(target)) return H3_REFUSED;
            if (shown && !v->TintFrames({target}, false)) return H3_REFUSED;
            break;
        case kPoison:
        case kBind:
        case kAge:
            if (!needTarget()) return H3_REFUSED;  // a null read
            if (!ApplySpell(b, target, spell, power, mastery, nullptr, c) || !message(target) ||
                !effectOn(target, spell == kPoison))
                return H3_REFUSED;
            break;
        case kDispel:
            if (needTarget()) {
                if (!effectOn(target, false)) return H3_REFUSED;
                for (int32_t i = 0; i < kSpellSlots; ++i)
                    if (i != kPoison && !CancelIndividualSpell(b, target, i)) return H3_REFUSED;
                if (!message(target)) return H3_REFUSED;
                break;
            }
            ClearEffects(b);
            for (int s = 0; s < kSides; ++s) {
                if (b.stackCount[size_t(s)] > kStacksPerSide) return H3_REFUSED;
                for (int32_t i = 0; i < b.stackCount[size_t(s)]; ++i) {
                    const StackRef r{int8_t(s), int8_t(i)};
                    const std::optional<bool> valid = ValidTarget(b, spell, side, r, c);
                    if (!valid) return H3_REFUSED;
                    if (!*valid) continue;
                    for (int32_t k = 0; k < kSpellSlots; ++k)
                        if (k != kPoison && !CancelIndividualSpell(b, r, k)) return H3_REFUSED;
                    if (!Mark(b, s, i)) return H3_REFUSED;
                }
            }
            if (!message(StackRef{}) || !ShowMassSpell(b, sp.animation, false, heroes, c, rng)) return H3_REFUSED;
            // The magic obstacles (quicksand, land mines, fire walls, force fields) go, each with its dispel effect.
            for (size_t o = 0; o < b.obstacles.size(); ++o) {
                const Battle::Obstacle& ob = b.obstacles[o];
                if (!ob.present || ob.anchor >= kHexCount) continue;
                if (b.field.obstacleBits[ob.anchor] & kMagicObstacles) {
                    const int32_t anchor = ob.anchor, dispel = ob.dispelEffect;
                    if (!RemoveObstacle(b, int32_t(o))) return H3_REFUSED;
                    if (shown && dispel != -1 && !v->SpellEffectAtHex(dispel, anchor, kSpellEffectDelay, false))
                        return H3_REFUSED;
                }
            }
            break;
        case kCure:
            if (needTarget()) {
                if (!Cure(b, target, mastery, power, casting, c) || !effectOn(target, false) || !message(target))
                    return H3_REFUSED;
                break;
            }
            ClearEffects(b);
            if (b.stackCount[size_t(side)] > kStacksPerSide) return H3_REFUSED;
            for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
                const StackRef r{int8_t(side), int8_t(i)};
                if (b.At(r).spellDuration[kHypnotizeSpell] != 0) continue;
                const std::optional<bool> valid = ValidTarget(b, spell, side, r, c);
                if (!valid) return H3_REFUSED;
                if (!*valid) continue;
                if (!Cure(b, r, mastery, power, casting, c) || !Mark(b, side, i)) return H3_REFUSED;
            }
            if (!message(StackRef{}) || !ShowMassSpell(b, sp.animation, false, heroes, c, rng)) return H3_REFUSED;
            break;
        case kDispelHelpful:
            if (!needTarget()) return H3_REFUSED;
            for (int32_t i = kFirstCombatSpell; i < kHeroSpellCount; ++i)
                if (b.At(target).spellDuration[i] != 0 && (*c.spells)[size_t(i)].target > 0)
                    if (!CancelIndividualSpell(b, target, i)) return H3_REFUSED;
            if (!message(target) || !effectOn(target, false)) return H3_REFUSED;
            break;
        case kAcidBreath: {
            if (!needTarget()) return H3_REFUSED;
            BattleStack& t = b.At(target);
            const int32_t previous = t.info.defence;
            t.info.defence -= 3;
            if (t.info.defence < 0) t.info.defence = 0;
            if (!effectOn(target, false)) return H3_REFUSED;
            if (shown)  // the text is in the exe (0x688450); g_text's sprintf before it is dead
                v->Message(FormatGameText(mod::ExeTexts().acidBreath.c_str(),
                                          v->StackName(target, -1).c_str(), previous - t.info.defence),
                           true, false);
            break;
        }
        case kChainLightning:
            if (!needTarget()) return H3_REFUSED;  // a null read
            if (!ChainLightning(b, b.At(target).position, mastery, power, heroes[size_t(side)], c, rng) ||
                !CheckRebirth(b, rng))
                return H3_REFUSED;
            break;
        case kFrostRing:
        case kFireball:
        case kInferno:
        case kMeteorShower:
            if (hex < 0 || hex >= kHexCount) return H3_REFUSED;
            if (!AreaEffect(b, spell, hex, mastery, power, heroes[size_t(side)], c, rng)) return H3_REFUSED;
            break;
        case kDeathRipple:
        case kDestroyUndead:
            if (!MassDamage(b, spell, mastery, power, casting, heroes, c, rng)) return H3_REFUSED;
            break;
        case kArmageddon:
            if (!Armageddon(b, mastery, power, heroes, c, rng)) return H3_REFUSED;
            break;
        case kBerserk: {
            if (hex < 0 || hex >= kHexCount) return H3_REFUSED;
            const std::optional<std::vector<StackRef>> targets = MarkSpellArea(b, spell, hex, mastery, c);
            if (!targets) return H3_REFUSED;
            for (const StackRef r : *targets) {
                const std::optional<bool> ok = Works(b, spell, side, r, false, c, rng);
                if (!ok) return H3_REFUSED;
                if (!*ok) {
                    const BattleStack& t = b.At(r);
                    b.massSpellTarget[size_t(t.side) * kSideStacks + size_t(t.sideIndex)] = 0;
                } else if (!ApplySpell(b, r, spell, power, mastery, casting, c)) {
                    return H3_REFUSED;
                }
            }
            if (!ShowMassSpell(b, kEffectBerserk, false, heroes, c, rng)) return H3_REFUSED;
            break;
        }
        case kDisruptingRay: {
            if (!needTarget()) return H3_REFUSED;
            if (shown && !v->SpellMissile(kMissileDisruptingRay, castX, castY, target)) return H3_REFUSED;
            BattleStack& t = b.At(target);
            const int32_t previous = t.info.defence;
            const std::optional<int32_t> effect = MasteryEffect(c, kDisruptingRay, mastery);
            if (!effect) return H3_REFUSED;
            t.info.defence -= *effect;
            if (casting) {
                const std::optional<int32_t> bonus = HeroSpellBonus(*casting, kDisruptingRay, t.info.level, *effect, c);
                if (!bonus) return H3_REFUSED;
                t.info.defence -= *bonus;
            }
            if (t.info.defence < 0) t.info.defence = 0;
            if (!effectOn(target, false) || !ApplySpell(b, target, spell, power, mastery, casting, c))
                return H3_REFUSED;
            if (shown)
                v->Message(FormatGameText(v->GeneralText(kTextDisruptingRay).c_str(), previous - b.At(target).info.defence),
                           true, false);
            break;
        }
        case kTeleport: {
            if (!needTarget()) return H3_REFUSED;
            int32_t dest = secondHex;
            if (shown) {
                v->DrawFrame(true, false, false, 0, true, false);
                v->SaveFizzle(0, 0, 800, 556);
            }
            if (!RemoveAura(b, target) || !RemoveBinding(b, target) || !CancelIndividualSpell(b, target, kBind) ||
                !RemoveFromGrid(b, target))
                return H3_REFUSED;
            if (b.At(target).info.flags & kDoubleWide) {
                int32_t shifted = dest;
                // Inlined here: army::canFit GOG 0x446c40 (CanFitShifting: canFit(hex, 1, &newHex))
                if (!CanFitShifting(b, target, dest, shifted)) return H3_REFUSED;
                dest = shifted;
            }
            if (!PlaceInGrid(b, target, dest)) return H3_REFUSED;
            b.At(target).position = dest;
            if (!AddAura(b, target)) return H3_REFUSED;
            if (shown) {
                v->DrawFrame(false, false, false, 0, true, false);
                v->FizzleForward(0, 0, 800, 556, -1);
            }
            break;
        }
        case kRemoveObstacle: {
            if (hex < 0 || hex >= kHexCount) return H3_REFUSED;
            const int32_t index = b.obstacleIndex[size_t(hex)];
            if (index < 0 || size_t(index) >= b.obstacles.size()) return H3_REFUSED;  // a read past the vector
            const int32_t replacement = b.obstacles[size_t(index)].dispelEffect;
            // HD+'s hooks 0x5a1f38 and 0x5a2021 (HD_SOD 0x01098780, 0x010987b0): the replacement plays at the obstacle's
            // own cell, as when it expires; the original's at the clicked one.
            const int32_t effectHex = mod::HdPlus() ? int32_t(uint8_t(b.obstacles[size_t(index)].anchor)) : hex;
            if (effectHex != hex) mod::NoteChange("HD+: the removed obstacle's effect at its cell");
            if (shown && !v->SpellEffectAtHex(sp.animation, hex, kSpellEffectDelay, false)) return H3_REFUSED;
            // -1: the obstacle fizzles out (its drawing extent, from the sprite, saved first); else it goes and its
            // replacement effect plays. Either way the obstacle is removed.
            if (replacement == -1) {
                if (shown) v->ObstacleFizzleStart(hex);
                if (!RemoveObstacle(b, index)) return H3_REFUSED;
                if (shown) v->ObstacleFizzleEnd(replacement);
            } else {
                if (!RemoveObstacle(b, index)) return H3_REFUSED;
                if (shown && !v->SpellEffectAtHex(replacement, effectHex, kSpellEffectDelay, false)) return H3_REFUSED;
            }
            break;
        }
        case kResurrection:
        case kAnimateDead: {
            if (!needTarget()) return H3_REFUSED;  // a null read
            const std::optional<StackRef> t =
                FindResurrectionTarget(b, spell == kAnimateDead, side, b.At(target).position, 0, c);
            if (!t) return H3_REFUSED;
            if (t->Null()) break;
            const std::optional<int32_t> effect = MasteryEffect(c, spell, mastery);
            if (!effect) return H3_REFUSED;
            int32_t hitPoints = *effect + sp.power * power;
            if (!casting) return H3_REFUSED;  // getHeroSpellBonus on a null hero
            const std::optional<int32_t> bonus = HeroSpellBonus(*casting, spell, b.At(*t).info.level, hitPoints, c);
            if (!bonus) return H3_REFUSED;
            hitPoints += *bonus;
            if (!ResurrectTarget(b, *t, hitPoints, spell == kResurrection && mastery < kAdvancedMastery))
                return H3_REFUSED;
            break;
        }
        case kSacrifice: {
            if (secondHex < 0 || secondHex >= kHexCount) break;
            const StackRef vic = CellStack(b, secondHex);
            if (vic.Null() || vic.Bad() || !needTarget()) return H3_REFUSED;  // a null read
            BattleStack& victim = b.At(vic);
            const std::optional<CreatureStats> row = CreatureStatsAt(c, victim.type);  // the exe's row past the table (UI round 22)
            if (!row) return H3_REFUSED;
            const std::optional<int32_t> effect = MasteryEffect(c, kSacrifice, mastery);
            if (!effect) return H3_REFUSED;
            const int32_t hitPoints = (row->hitPoints + *effect + power) * victim.count;
            if (!ApplyPhysicalDamage(victim, victim.info.hitPoints * victim.count)) return H3_REFUSED;
            victim.fireShieldAnimation = 1;
            victim.info.flags |= kSacrificed;
            if (!message(vic) || !AfterHit(b, c, rng, kEffectSacrificeSlay) || !ResurrectTarget(b, target, hitPoints, false))
                return H3_REFUSED;
            break;
        }
        case kQuicksand:
        case kLandMine:
            if (!ScatterObstacles(b, spell == kLandMine, mastery, power, c, rng) || !message(StackRef{}))
                return H3_REFUSED;
            break;
        case kForceField: {
            const bool wide = mastery >= kAdvancedMastery;
            if (shown &&
                !v->SpellEffectAtHex(wide ? kEffectForceField3 : kEffectForceField2, hex, kSpellEffectDelay, true))
                return H3_REFUSED;
            if (!AddObstacle(b, wide ? kForceField3 : kForceField2, uint8_t(hex), side, 1, 0, 2,
                             wide ? kEffectDispelForceField3 : kEffectDispelForceField2, hex,
                             kCellForceField | kCellBlocked,
                             int16_t(wide ? kObstacleShapeForceField3 : kObstacleShapeForceField2)))
                return H3_REFUSED;
            if (!message(StackRef{})) return H3_REFUSED;
            break;
        }
        case kFireWall: {
            const std::optional<int32_t> effect = MasteryEffect(c, kFireWall, mastery);
            if (!effect) return H3_REFUSED;
            const int32_t damage = *effect + sp.power * power;
            const int32_t n = (mastery >= kAdvancedMastery) + 2;
            for (int32_t i = 0; i < n; ++i) {
                if (shown && !v->SpellEffectAtHex(sp.animation, hex, kSpellEffectDelay, true)) return H3_REFUSED;
                const uint8_t anchor = uint8_t(SpellWallHex(hex, i, side));  // a byte: placed where it wraps to
                if (!AddObstacle(b, kSingleHex, anchor, side, 1, damage, 2, kEffectDispelFireWall, anchor,
                                 kCellFireWall, kObstacleShapeFireWall))
                    return H3_REFUSED;
                if (shown) v->DrawFrame(true, false, false, 0, true, false);
            }
            if (!message(StackRef{})) return H3_REFUSED;
            break;
        }
        case kEarthquake:
            if (!Earthquake(b, mastery, c, rng)) return H3_REFUSED;
            break;
        case kCloneSpell: {
            if (!needTarget()) return H3_REFUSED;
            const std::optional<bool> ok = MirrorImage(b, b.At(target).position, heroes, c);
            if (!ok) return H3_REFUSED;
            break;
        }
        case kSummonFire:
        case kSummonEarth:
        case kSummonWater:
        case kSummonAir: {
            if (!SummonElemental(b, spell, ElementalType(spell), power, mastery, heroes, c, rng))
                return H3_REFUSED;
            break;
        }
        case kBloodlust:
            if (needTarget()) {
                if (!ApplySpell(b, target, spell, power, mastery, casting, c) || !message(target)) return H3_REFUSED;
                if (shown && !v->TintFrames({target}, true)) return H3_REFUSED;
            } else {
                if (!MassInfluence(b, casting, spell, mastery, power, side, c, rng) || !message(StackRef{}))
                    return H3_REFUSED;
                if (shown) {
                    std::vector<StackRef> marked;
                    for (int s = 0; s < kSides; ++s)
                        for (int32_t i = 0; i < b.stackCount[size_t(s)]; ++i)
                            if (b.massSpellTarget[size_t(s) * kSideStacks + size_t(i)])
                                marked.push_back({int8_t(s), int8_t(i)});
                    if (!v->TintFrames(marked, true)) return H3_REFUSED;
                }
            }
            break;
        default:
            // Outside the switch (JA past spell 80 / the jump table's default arm GOG 0x5a2058): the adventure spells
            // and Death Cloud, Thunderbolt, Death Stare (a hacked spellbook or creature spell) do nothing here; the
            // cost paid above, the stacks' reset and the Familiars below still run (DI-Q8-9).
            if (spell <= Raw(SpellId::TownPortal) || spell == Raw(SpellId::DeathCloud) ||
                spell == Raw(SpellId::Thunderbolt) || spell == Raw(SpellId::DeathStare))
                break;
            if (!IsInfluence(spell)) return H3_REFUSED;  // not ported yet
            if (needTarget()) {
                if (!ApplySpell(b, target, spell, power, mastery, casting, c) || !message(target) ||
                    !effectOn(target, false))
                    return H3_REFUSED;
            } else if (!MassInfluence(b, casting, spell, mastery, power, side, c, rng) || !message(StackRef{}) ||
                       !ShowMassSpell(b, sp.animation, false, heroes, c, rng)) {
                return H3_REFUSED;
            }
            break;
        }
    } else if (!ShowSpellCastFailure(b, target)) {
        return H3_REFUSED;
    }

    for (int s = 0; s < kSides; ++s) {
        if (b.stackCount[size_t(s)] > kStacksPerSide) return H3_REFUSED;
        for (int32_t i = 0; i < b.stackCount[size_t(s)]; ++i) {
            BattleStack& a = b.stacks[size_t(s)][size_t(i)];
            a.hasLosses = 0;
            a.state = 4;
            a.attackedAlready = 0;
            a.previousCount = -1;
        }
    }
    if (caster != Caster::Creature) {
        if (shown && !v->HeroCastEnd(side)) return H3_REFUSED;
        b.heroFrameType[size_t(side)] = 0;
        b.heroFrameIndex[size_t(side)] = 0;
    }
    // checkChangeSelector GOG 0x478830: the selector over the acting stack (visible battles).
    if (shown && !CheckChangeSelector(b)) return H3_REFUSED;
    if (otherHero && caster == Caster::Hero && manaCost >= 5) {
        const int32_t recovered = manaCost / 5;
        int32_t familiars = 0;
        const int32_t n = b.stackCount[size_t(other)];
        if (n > kStacksPerSide) return H3_REFUSED;
        for (int s = 0; s < kSides; ++s)  // the original counts both sides with the other side's stack count
            for (int32_t i = 0; i < n; ++i) {
                const BattleStack& a = b.stacks[size_t(s)][size_t(i)];
                if (a.type == kFamiliar && ControllingSide(a) != side) familiars += a.count;
            }
        if (familiars > 0) {
            otherHero->spellPoints = int16_t(otherHero->spellPoints + recovered);
            if (shown) {
                const bool one = familiars == 1;
                v->Message(FormatGameText(v->GeneralText(one ? kTextManaAbsorbedOne : kTextManaAbsorbedMany).c_str(),
                                          v->TypeName(kFamiliar, one ? 1 : 2).c_str(), recovered),
                           true, false);
                const int32_t drain = v->PlaySound("MagChDrn.wav");
                if (!v->SpellEffectAtHex(kEffectChannelSpew, side ? kHexColumns - 1 : 0, kSpellEffectDelay, false))
                    return H3_REFUSED;
                const int32_t fill = v->PlaySound("MagChFil.wav");
                if (!v->SpellEffectAtHex(kEffectChannelSuck, side ? 0 : kHexColumns - 1, kSpellEffectDelay, false))
                    return H3_REFUSED;
                v->WaitSound(drain);
                v->WaitSound(fill);
            }
        }
    }
    return true;
}

}  // namespace h3::combat
