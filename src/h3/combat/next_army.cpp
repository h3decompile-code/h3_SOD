#include "h3/combat/next_army.h"
#include "h3/core/refusal.h"

#include <cstring>

#include "h3/combat/attack.h"
#include "h3/combat/cast_spell.h"
#include "h3/combat/human.h"
#include "h3/combat/spell_effects.h"
#include "h3/combat/turn.h"
#include "h3/game/hero_level.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/options.h"

namespace h3::combat {

namespace {

constexpr int32_t kFaerieDragon = Raw(CreatureId::FaerieDragon), kEnchanter = Raw(CreatureId::Enchanter),
                  kFirstAidTent = Raw(CreatureId::FirstAidTent), kAmmoCart = Raw(CreatureId::AmmoCart);
constexpr int kAngelicAlliance = Raw(ArtifactId::AngelicAlliance),
              kArmorOfTheDamned = Raw(ArtifactId::ArmorOfTheDamned);
enum : int32_t {
    kShield = Raw(SpellId::Shield),
    kAirShield = Raw(SpellId::AirShield),
    kFireShield = Raw(SpellId::FireShield),
    kProtectAir = Raw(SpellId::ProtectionFromAir),
    kProtectEarth = Raw(SpellId::ProtectionFromEarth),
    kAntiMagic = Raw(SpellId::AntiMagic),
    kMagicMirror = Raw(SpellId::MagicMirror),
    kCure = Raw(SpellId::Cure),
    kBless = Raw(SpellId::Bless),
    kCurse = Raw(SpellId::Curse),
    kBloodlust = Raw(SpellId::Bloodlust),
    kPrecision = Raw(SpellId::Precision),
    kWeakness = Raw(SpellId::Weakness),
    kStoneSkin = Raw(SpellId::StoneSkin),
    kPrayer = Raw(SpellId::Prayer),
    kMisfortune = Raw(SpellId::Misfortune),
    kHaste = Raw(SpellId::Haste),
    kSlow = Raw(SpellId::Slow),
    kSlayer = Raw(SpellId::Slayer),
};
// GroupHas' kinds: groupHasMelee, groupHasShooters, groupHasDragons.
enum GroupKind : int { kGroupMelee = 0, kGroupShooters = 1, kGroupDragons = 2 };
constexpr uint32_t kCaliphSpellFlag = 0x800;  // SpellInfo::flags: a spell the Caliph (and the enchanters) may cast
constexpr int16_t kWraithManaDrain = 2;       // the spell points a wraith drains from the enemy hero each turn

bool Wears(const game::HeroState* h, int artifact, const CombatContext& c) {
    return h && game::WearsArtifact(*h, artifact, *c.tables);
}

// army::cannotAttack: incapacitated, gone, a first aid tent or an ammo cart.
bool CannotAttack(const BattleStack& s) {
    return Incapacitated(s) || (s.info.flags & kStackGone) || s.type == kFirstAidTent || s.type == kAmmoCart;
}

// groupHasMelee / groupHasShooters / groupHasDragons(side): the side's stacks from the last back.
std::optional<bool> GroupHas(const Battle& b, int32_t side, int kind, const CombatContext& c) {
    if (b.stackCount[size_t(side)] > kStacksPerSide) return H3_REFUSED;
    for (int32_t i = b.stackCount[size_t(side)]; i-- > 0;) {
        const StackRef r{int8_t(side), int8_t(i)};
        const BattleStack& s = b.At(r);
        if (kind == kGroupDragons) {
            if (s.info.flags & kKing1) return true;
            continue;
        }
        if (CannotAttack(s)) continue;
        const std::optional<bool> shoots = CanShoot(b, r, StackRef{}, c);
        if (!shoots) return H3_REFUSED;
        if (*shoots == (kind == kGroupShooters)) return true;
    }
    return false;
}

// enchanterSpellHasTarget(spell): the side the spell aims at has stacks and the first one is a useful target.
std::optional<bool> EnchanterSpellHasTarget(const Battle& b, int32_t spell, const CombatContext& c) {
    int32_t side = b.currentActiveSide;
    if ((*c.spells)[size_t(spell)].target < 0) side = 1 - side;
    if (side < 0 || side > 1) return H3_REFUSED;
    const int32_t count = b.stackCount[size_t(side)];
    if (count <= 0) return false;
    // The original's loop runs count times but never moves past the side's first stack; SoD_SP's EnchantersFix
    // (LoHooks 0x447da5, 0x447e53) steps to the next stack after each miss.
    if (!mod::SodSp(&mod::Options::SodSp::enchantersFix))
        return CreatureSpellUseful(b, spell, StackRef{int8_t(side), 0}, c);
    for (int32_t i = 0; i < count; ++i) {
        if (i >= kStacksPerSide) return H3_REFUSED;  // past the side's stacks
        const std::optional<bool> useful = CreatureSpellUseful(b, spell, StackRef{int8_t(side), int8_t(i)}, c);
        if (!useful || *useful) {
            if (useful && i > 0) mod::NoteChange("EnchantersFix");
            return useful;
        }
    }
    return false;
}

}  // namespace

std::optional<bool> CreatureSpellUseful(const Battle& b, int32_t spell, StackRef target, const CombatContext& c) {
    const BattleStack& t = b.At(target);
    if (t.spellDuration[spell] != 0) return false;
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return H3_REFUSED;
    // Inlined here: combatManager::validSpellTargetArmy GOG 0x5a3c80 (spell, side, target, 1, 1): CastWorkChance
    // above 0. The groups' tests below (the inlined groupHasMelee / groupHasShooters) ask army::canShoot (CanShoot):
    // Inlined here: army::enemyIsAdjacent GOG 0x4429f0, combatManager::enemyIsAdjacent GOG 0x469600 (CanShoot's
    // EnemyAdjacentToHex on the stack's hexes).
    // Inlined here: army::offsetToFront GOG 0x445cd0 (CanShoot's SecondHex).
    const std::optional<double> chance = CastWorkChance(b, spell, side, target, false, true, c, 1);
    if (!chance) return H3_REFUSED;
    if (!(*chance > 0.0)) return false;
    switch (spell) {
    case kProtectAir:
    case Raw(SpellId::ProtectionFromFire):
    case Raw(SpellId::ProtectionFromWater):
    case kProtectEarth:
    case kAntiMagic:
    case kMagicMirror: {
        const game::HeroState* enemy = b.field.heroes[size_t(1 - side)];
        return enemy && Wears(enemy, Raw(ArtifactId::Spellbook), c);  // the spellbook
    }
    case kCure:
        return t.healthLost > 0;
    case kPrayer:
        return !(t.info.flags & kSkipsTurn);
    case kSlayer:
        return GroupHas(b, 1 - side, kGroupDragons, c);
    case kShield:
    case kFireShield:
        return GroupHas(b, 1 - side, kGroupMelee, c);
    case kAirShield:
        return GroupHas(b, 1 - side, kGroupShooters, c);
    case kPrecision:
        return CanShoot(b, target, StackRef{}, c);
    case kBloodlust: {
        const std::optional<bool> shoots = CanShoot(b, target, StackRef{}, c);
        if (!shoots) return H3_REFUSED;
        return !*shoots;
    }
    default:
        return true;
    }
}

std::optional<bool> ValidCaliphSpell(const Battle& b, int32_t spell, StackRef target, const CombatContext& c) {
    if (spell < 0 || size_t(spell) >= c.spells->size()) return H3_REFUSED;  // akSpellTraits[spell] past the table
    if (!((*c.spells)[size_t(spell)].flags & kCaliphSpellFlag)) return false;
    return CreatureSpellUseful(b, spell, target, c);
}

// by design: TCombatWindow::combatMessage GOG 0x472e90 - the readies message is BeginStackTurn's (Shown(b))
void ChooseFaerieDragonSpell(BattleStack& s, Random& rng) {
    static const int32_t kSpells[][2] = {
        {Raw(SpellId::IceBolt), 22},  {Raw(SpellId::LightningBolt), 22},  {Raw(SpellId::Fireball), 21},
        {Raw(SpellId::MagicArrow), 10}, {Raw(SpellId::FrostRing), 10},     {Raw(SpellId::ChainLightning), 5},
        {Raw(SpellId::MeteorShower), 5}, {Raw(SpellId::Inferno), 5}};
    if (s.info.spellCharges == 0) return;
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 and formatString GOG 0x50c600 (the readies message:
    // the caller's kFaerieDragon arm in BeginStackTurn tests Shown(b) and formats it with FormatGameText)
    // HD+'s two code bytes (0x447270, 0x447297: the displacement 4 made 8) read a word too far: an entry's weight is the
    // next entry's spell, the last one's the -1 behind the table - Inferno, whose turn never comes, is not cast.
    const bool shifted = mod::HdPlus();
    if (shifted) mod::NoteChange("HD+: the faerie dragon's spell weights");
    constexpr int32_t kTableEnd = -1;
    const auto weight = [&](size_t i) {
        if (!shifted) return kSpells[i][1];
        return i + 1 < std::size(kSpells) ? kSpells[i + 1][0] : kTableEnd;
    };
    int32_t total = 0;
    for (size_t i = 0; i < std::size(kSpells); ++i) total += weight(i);
    int32_t roll = rng.Next() % total;
    for (size_t i = 0; i < std::size(kSpells); ++i) {
        roll -= weight(i);
        if (roll < 0) {
            s.faerieDragonSpell = kSpells[i][0];
            break;
        }
    }
}

std::optional<bool> CastEnchanterSpell(Battle& b, std::array<game::HeroState*, 2> heroes, const CombatContext& c,
                                       Random& rng) {
    static const int32_t kSpells[][2] = {{kHaste, 15}, {kAirShield, 10}, {kSlow, 10}, {kStoneSkin, 15},
                                         {kBloodlust, 5}, {kBless, 15},   {kCure, 10}, {kWeakness, 4}};
    if (!CanCastSpells(b, b.currentActiveSide, false, c)) return false;
    int32_t total = 0;
    for (const auto& e : kSpells) {
        const std::optional<bool> has = EnchanterSpellHasTarget(b, e[0], c);
        if (!has) return H3_REFUSED;
        if (*has) total += e[1];
    }
    if (total == 0) return false;
    int32_t roll = rng.Next() % total;
    int32_t spell = -1;
    for (const auto& e : kSpells) {
        spell = e[0];
        const std::optional<bool> has = EnchanterSpellHasTarget(b, spell, c);
        if (!has) return H3_REFUSED;
        if (*has) roll -= e[1];
        if (roll < 0) break;
    }
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (Shown(b))
    if (Shown(b)) {
        // The visible part (GOG 0x44816f..): every standing enchanter of the caster's controlling side shows its
        // shooting frames (m_showAttackFrames 1, cs_range_r), the caster's shoot sample, powEffect(none, 1).
        const StackRef self{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)};
        if (self.Null() || self.Bad()) return H3_REFUSED;
        const int32_t side = ControllingSide(b.At(self));
        if (side < 0 || side > 1 || b.stackCount[size_t(side)] > kStacksPerSide) return H3_REFUSED;
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            BattleStack& e = b.stacks[size_t(side)][size_t(i)];
            if (e.type == kEnchanter && !Incapacitated(e) && !(e.info.flags & kStackGone)) {
                e.attackedAlready = 1;  // +0x00 m_showAttackFrames
                e.unk01[1] = uint8_t(kSeqShoot);  // +0x02 m_showAttackFrameType
            }
        }
        b.view->PlaySample(self, kSampleShoot);
        if (!AfterHit(b, c, rng, -1, true)) return H3_REFUSED;
    }
    if (!CastSpell(b, spell, -1, Caster::Creature, -1, 3, 3, heroes, c, rng)) return H3_REFUSED;
    return true;
}

std::optional<bool> BeginStackTurn(Battle& b, int32_t side, int32_t index, std::array<game::HeroState*, 2> heroes,
                                   const CombatContext& c, Random& rng) {
    if (!Runs(b) || side < 0 || side > 1 || index < 0 || index >= kStacksPerSide) return H3_REFUSED;
    const StackRef self{int8_t(side), int8_t(index)};
    b.currentMonSide = side;
    b.currentMonIndex = index;
    b.currentActiveSide = ControllingSide(b.At(self));
    const int32_t current = b.currentActiveSide;
    if (current < 0 || current > 1) return H3_REFUSED;
    if (!b.tacticsPhase) {
        if (b.artifactCast[size_t(current)]) {
            const game::HeroState* hero = heroes[size_t(current)];
            auto cast = [&](int32_t spell, int32_t power) -> bool {
                const std::optional<bool> valid = HasValidSpellTarget(b, spell, 3, current, true, 2, c);
                if (!valid) return false;
                if (*valid && !CastSpell(b, spell, -1, Caster::Artifact, -1, 3, power, heroes, c, rng)) return false;
                return true;
            };
            if (hero) {
                if (Wears(hero, kAngelicAlliance, c) && !cast(kPrayer, 10)) return H3_REFUSED;
                if (Wears(hero, kArmorOfTheDamned, c)) {
                    for (int32_t spell : {kSlow, kCurse, kWeakness, kMisfortune})
                        if (!cast(spell, 50)) return H3_REFUSED;
                }
            }
            b.artifactCast[size_t(current)] = 0;
        }
        BattleStack& s = b.At(self);
        switch (s.type) {
        case kWraith: {  // 0x3d
            if (b.waitPhase) break;
            game::HeroState* drained = heroes[size_t(1 - ControllingSide(s))];
            if (!drained || drained->spellPoints <= 0) break;
            drained->spellPoints = int16_t(drained->spellPoints - kWraithManaDrain);
            if (drained->spellPoints < 0) drained->spellPoints = 0;
            if (Shown(b)) {
                // The visible part (GOG 0x465626..): ManaDrai.wav, the log's line (GENERAL_TEXT_COMBAT_MANA_DRAIN_ONE /
                // MANY_FORMAT 374 / 375 with the stack's name and the drained hero's), the drain effect (77) over the
                // wraiths, the sample waited for.
                constexpr int32_t kTextDrainOne = 374, kTextDrainMany = 375;
                constexpr int32_t kEffectManaDrain = Raw(MagicAnimation::MagicDrain);
                constexpr int32_t kEffectDelay = 100;  // spellEffect's delay
                BattleView& v = *b.view;
                const int32_t sample = v.PlaySound("ManaDrai.wav");
                const std::optional<std::string> name = game::HeroNameAsRead(*drained);  // "%s": strlen to the NUL
                if (!name) return H3_REFUSED;
                v.Message(FormatGameText(v.GeneralText(s.count == 1 ? kTextDrainOne : kTextDrainMany).c_str(),
                                         v.StackName(self, -1).c_str(), name->c_str()),
                          true, false);
                if (!v.SpellEffect(kEffectManaDrain, self, kEffectDelay, false)) return H3_REFUSED;
                v.WaitSound(sample);
            }
            break;
        }
        case kFaerieDragon:
            ChooseFaerieDragonSpell(s, rng);
            // A visible battle, a human side's dragon with a spell: the log's line (the exe's formats, GOG
            // 0x660ad0 "The %s readies %s (press F to cast)" for one, 0x660aac "The %s ready %s ..." for more).
            if (s.info.spellCharges != 0 && Shown(b) && current >= 0 && current <= 1 && b.notAi[size_t(current)]) {
                const std::string& format = s.count == 1 ? mod::ExeTexts().faerieReady : mod::ExeTexts().faeriesReady;
                b.view->Message(FormatGameText(format.c_str(), b.view->StackName(self, -1).c_str(),
                                               b.view->SpellName(s.faerieDragonSpell).c_str()),
                                true, false);
            }
            break;
        case kEnchanter:
            if (b.turnSinceLastEnchanter[size_t(current)] > 2) {
                const std::optional<bool> cast = CastEnchanterSpell(b, heroes, c, rng);
                if (!cast) return H3_REFUSED;
                if (*cast) b.turnSinceLastEnchanter[size_t(current)] = 0;
            }
            break;
        default:
            break;
        }
    }
    b.activeStack = StackRef{};
    // getControl in a quick combat (no input to flush with auto combat, no window, the net control ours).
    b.lastCellIndex = -1;
    b.lastCommand = -99;
    b.thisNetHasControl = 1;
    b.nextAction = 0;
    return true;
}

std::optional<bool> SetNextArmy(Battle& b, int32_t side, int32_t index, std::array<game::HeroState*, 2> heroes,
                                CombatSearch& s, const RetreatWorld& w, const PathConstants& k, const CombatContext& c,
                                Random& rng) {
    // Inlined here: formatString GOG 0x50c600 (BeginStackTurn's FormatGameText: the mana drain and readies lines)
    if (!BeginStackTurn(b, side, index, heroes, c, rng)) return H3_REFUSED;
    if (Shown(b)) return GetControl(b, s, w, k, c, rng);  // getControl's visible branches
    return DoSpellAi(b, s, w, k, c, rng);
}

std::optional<bool> NextArmy(Battle& b, bool checkBadMorale, std::array<game::HeroState*, 2> heroes, CombatSearch& s,
                             const RetreatWorld& w, const PathConstants& k, const CombatContext& c, Random& rng,
                             NextArmyTrace* trace) {
    if (!Runs(b)) return H3_REFUSED;
    for (int side = 0; side < kSides; ++side)
        if (b.stackCount[size_t(side)] < 0 || b.stackCount[size_t(side)] > kStacksPerSide) return H3_REFUSED;
    // A catapult that has just acted hands the turn to the defender's first slot (only the slot is read: side 0).
    if (b.currentMonIndex >= 0 && b.currentMonSide == 0) {
        if (b.currentMonIndex >= kStacksPerSide) return H3_REFUSED;
        if (b.stacks[0][size_t(b.currentMonIndex)].type == kCatapult) {
            b.currentMonSide = 1;
            b.currentMonIndex = 0;
        }
    }
    for (int pass = b.waitPhase ? 2 : 1; pass <= 2; ++pass) {
        for (;;) {
            BattleStack* best = nullptr;
            for (int side = 0; side < kSides; ++side) {
                for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
                    BattleStack& st = b.stacks[size_t(side)][size_t(i)];
                    if (st.info.flags & (uint32_t(kSkipsTurn) | kStackGone | kWaiting)) continue;
                    if (st.isDone && Incapacitated(st)) continue;
                    if (b.tacticsPhase) {
                        if (st.info.speed == 0) continue;
                        if (b.placementDepth > 0 && side != 0) continue;
                        if (b.placementDepth < 0 && side != 1) continue;
                    }
                    if (st.type == kAmmoCart) continue;
                    if (b.tacticsPhase && (st.info.flags & kSiegeWeapon)) continue;
                    if (best && ActsBefore(b, *best, st)) continue;
                    best = &st;
                }
            }
            if (!best) break;
            const StackRef ref{int8_t(best->side), int8_t(best->sideIndex)};
            if (ref.Bad() || &b.At(ref) != best) return H3_REFUSED;  // +0xf4 / +0xf8 do not name the slot
            // The wait phase skips newTurn; SoD_SP loaded calls it always (patch 0x464df1, mod::WaitPhaseNewTurn).
            if (b.waitPhase && mod::WaitPhaseNewTurn() && !best->isDone) mod::NoteChange("SoD_SP loaded: wait newTurn");
            if ((!b.waitPhase || mod::WaitPhaseNewTurn()) && !NewTurn(b, ref, c)) return H3_REFUSED;
            if (Incapacitated(*best)) {
                // With newTurn the stack is marked and skipped next time; without it the original loops forever.
                if (b.waitPhase && !best->isDone) return H3_REFUSED;
                if (trace) ++trace->incapacitated;
                continue;
            }
            if (checkBadMorale && !b.tacticsPhase && !b.waitPhase) {
                const std::optional<bool> bad = CheckBadMorale(b, best->side, best->sideIndex, rng);
                if (!bad) return H3_REFUSED;
                if (*bad) {
                    if (trace) ++trace->badMorale;
                    continue;
                }
                const std::optional<bool> fear = AzureDragonFear(b, ref, rng);
                if (!fear) return H3_REFUSED;
                if (*fear) {
                    if (trace) ++trace->fear;
                    continue;
                }
            }
            const std::optional<bool> cast = SetNextArmy(b, best->side, best->sideIndex, heroes, s, w, k, c, rng);
            if (!cast) return H3_REFUSED;
            if (trace) trace->aiCast = *cast;
            return true;
        }
        if (pass == 1) {
            b.waitPhase = 1;
            checkBadMorale = false;
            if (trace) ++trace->secondPhase;
            for (int side = 0; side < kSides; ++side)
                for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i)
                    b.stacks[size_t(side)][size_t(i)].info.flags &= ~kWaiting;
        }
    }
    return false;
}

}  // namespace h3::combat
