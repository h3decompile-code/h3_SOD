#include "h3/combat/turn.h"
#include "h3/core/refusal.h"

#include "h3/combat/attack.h"
#include "h3/combat/cast_spell.h"
#include "h3/combat/spell_effects.h"
#include "h3/game/hero_level.h"
#include "h3/mod/options.h"

namespace h3::combat {

namespace {

bool ValidSlot(int32_t side, int32_t index) {
    return side >= 0 && side <= 1 && index >= 0 && index < kStacksPerSide;
}

constexpr int32_t kMoraleLuckLimit = 3;  // h3::Clamp: morale in -3..3
constexpr int32_t kGoodMoraleDie = 24;   // good morale: morale in 24
constexpr int32_t kBadMoraleDie = 12;    // bad morale: -morale in 12
constexpr int32_t kAiMoraleReprieve = 4;  // a computer side's stack shrugs off bad morale 1 time in 4
constexpr int32_t kFearDie = 10;          // azure dragon fear: 1 in 10
constexpr int32_t kRegeneration = 50;     // the hit points a regenerating stack's top creature gets back
constexpr int32_t kEffectDelay = 100;     // BattleView::SpellEffect's delay
constexpr int32_t kTextGoodMorale = 34, kTextBadMorale = 35;  // GENERAL_TEXT_GOOD / BAD_MORALE_FORMAT

int32_t ClampMorale(int32_t m) {
    return m < -kMoraleLuckLimit ? -kMoraleLuckLimit : m > kMoraleLuckLimit ? kMoraleLuckLimit : m;
}

// isWinner's "alive" test of one stack.
bool Present(const BattleStack& s, bool summonedCount) {
    if (s.type == -1) return false;
    if (summonedCount && (s.info.flags & kSummoned)) return false;
    return !(s.info.flags & kSiegeWeapon) && !(s.info.flags & kStackGone);
}

}  // namespace

int32_t StackSpeed(const BattleStack& s) {
    const int32_t speed = s.info.speed;
    if (s.spellDuration[kSpellSlow] == 0) return speed;
    if (s.info.flags & kSiegeWeapon) return 0;
    const int32_t v = Ftol(double(float(speed)) * double(s.slowEffect));
    return v > 0 ? v : 1;
}

bool ActsBefore(const Battle& b, const BattleStack& a, const BattleStack& c) {
    if ((a.info.flags ^ c.info.flags) & kGoodMorale) return (a.info.flags & kGoodMorale) != 0;
    const bool towerA = a.type == kArrowTower, towerC = c.type == kArrowTower;
    if (towerA != towerC) return towerA;
    const bool catA = a.type == kCatapult, catC = c.type == kCatapult;
    if (catA != catC) return catA;
    const int32_t sa = StackSpeed(a), sc = StackSpeed(c);
    if (sa != sc) return b.waitPhase ? sa < sc : sa > sc;
    if (a.side != c.side) return a.side != b.currentMonSide;
    return a.sideIndex < c.sideIndex;
}

std::optional<bool> IsWinner(const Battle& b, int32_t side) {
    if (side < 0 || side > 1) return H3_REFUSED;
    bool any = false;
    for (int32_t i = 0; i < kSideStacks && !any; ++i) any = Present(b.stacks[size_t(side)][size_t(i)], true);
    if (!any) return false;
    const size_t enemy = size_t(1 - side);
    if (b.f132b2[enemy] || b.f132b0[enemy]) return true;
    for (int32_t i = 0; i < kSideStacks; ++i)
        if (Present(b.stacks[enemy][size_t(i)], false)) return false;
    return true;
}

bool CheckGoodMorale(Battle& b, int32_t side, int32_t index, Random& rng) {
    if (side < 0 || index < 0) return true;
    if (!Runs(b) || !ValidSlot(side, index)) return false;
    BattleStack& s = b.stacks[size_t(side)][size_t(index)];
    if (b.tacticsPhase) return true;
    if (s.info.flags & (kDefending | kGoodMorale)) return true;
    if (s.count == 0) return true;
    if (rng.Range(1, kGoodMoraleDie) > ClampMorale(s.morale)) return true;
    s.info.flags = (s.info.flags & ~kSkipsTurn) | kGoodMorale;
    if (Shown(b)) {
        // The visible part: GoodMrle.wav, the good morale effect (20) over the stack, the log's line
        // (GENERAL_TEXT_GOOD_MORALE_FORMAT 34), the sample waited for; then updateGrid(0, 1) and drawFrame.
        BattleView& v = *b.view;
        const StackRef r{int8_t(side), int8_t(index)};
        const int32_t sample = v.PlaySound("GoodMrle.wav");
        if (!v.SpellEffect(kEffectGoodMorale, r, kEffectDelay, false)) return false;
        v.Message(FormatGameText(v.GeneralText(kTextGoodMorale).c_str(), v.StackName(r, -1).c_str()), true, false);
        v.WaitSound(sample);
        if (!v.UpdateGrid(false, true)) return false;
        v.DrawFrame(true, false, false, 0, true, false);
    }
    return true;  // updateGrid and drawFrame: nothing in a hidden battle
}

std::optional<bool> CheckBadMorale(Battle& b, int32_t side, int32_t index, Random& rng) {
    if (side < 0 || index < 0) return false;
    if (!Runs(b) || !ValidSlot(side, index)) return H3_REFUSED;
    BattleStack& s = b.stacks[size_t(side)][size_t(index)];
    if (rng.Range(1, kBadMoraleDie) > -ClampMorale(s.morale)) return false;
    if (!b.notAi[size_t(side)] && rng.Range(1, kAiMoraleReprieve) == 1) return false;
    s.info.flags |= kSkipsTurn;
    if (Shown(b)) {
        // BadMrle.wav, the log's line (GENERAL_TEXT_BAD_MORALE_FORMAT 35), the bad morale effect (30, the stack
        // wincing), the sample waited for.
        BattleView& v = *b.view;
        const StackRef r{int8_t(side), int8_t(index)};
        const int32_t sample = v.PlaySound("BadMrle.wav");
        v.Message(FormatGameText(v.GeneralText(kTextBadMorale).c_str(), v.StackName(r, -1).c_str()), true, false);
        if (!v.SpellEffect(kEffectBadMorale, r, kEffectDelay, true)) return H3_REFUSED;
        v.WaitSound(sample);
    }
    return true;
}

std::optional<bool> AzureDragonFear(Battle& b, StackRef self, Random& rng) {
    if (!Runs(b) || self.Null() || self.Bad()) return H3_REFUSED;
    BattleStack& s = b.At(self);
    if (s.info.flags & kNoMorale) return false;
    if (s.type == kAzureDragon) return false;
    const int32_t enemy = 1 - ControllingSide(s);
    if (enemy < 0 || enemy > 1) return H3_REFUSED;
    const int32_t n = b.stackCount[size_t(enemy)];
    int32_t dragons = 0;
    for (int32_t i = 0; i < n; ++i) {
        if (i >= kStacksPerSide) return H3_REFUSED;  // the loop runs on past army[2][21]
        const BattleStack& e = b.stacks[size_t(enemy)][size_t(i)];
        if (e.type == kAzureDragon) dragons += e.count;
    }
    if (dragons == 0) return false;
    if (rng.Next() % kFearDie > 0) return false;
    s.info.flags |= kSkipsTurn;
    if (Shown(b)) {
        // The visible part (GOG 0x464e9d..): Fear.wav, the log's line (GENERAL_TEXT_COMBAT_FEAR_FORMAT 729 with
        // getArmyName(azure dragon, their count) and the stack's name), the fear effect (15) over the stack wincing,
        // the sample waited for.
        constexpr int32_t kTextFear = 729, kEffectFear = Raw(MagicAnimation::Fear);
        BattleView& v = *b.view;
        const int32_t sample = v.PlaySound("Fear.wav");
        v.Message(FormatGameText(v.GeneralText(kTextFear).c_str(), v.TypeName(kAzureDragon, dragons).c_str(),
                                 v.StackName(self, -1).c_str()),
                  true, false);
        if (!v.SpellEffect(kEffectFear, self, kEffectDelay, true)) return H3_REFUSED;
        v.WaitSound(sample);
    }
    return true;
}

bool NewTurn(Battle& b, StackRef self, const CombatContext& c) {
    if (!Runs(b) || self.Null() || self.Bad()) return false;
    BattleStack& s = b.At(self);
    if (s.isDone) return true;
    s.isDone = 1;
    if (s.info.flags & kDefending) {
        s.info.defence -= int32_t(s.unk4dc);
        s.info.flags &= ~kDefending;
    }
    if (b.tacticsPhase) return true;
    // SoD_SP loaded: no regeneration in the wait phase (LoHook 0x446bcd, mod::WaitPhaseNewTurn).
    if (s.healthLost > 0 && !(b.waitPhase && mod::WaitPhaseNewTurn())) {
        bool regenerates = s.type == kWight || s.type == kWraith || s.type == kTroll;
        if (!regenerates) {
            const std::optional<CreatureStats> row = CreatureStatsAt(c, s.type);  // the exe's row past the table (UI round 22)
            if (!row) return false;
            if (row->flags & kAlive) {
                if (s.side < 0 || s.side > 1) return false;
                const game::HeroState* hero = b.field.heroes[size_t(s.side)];
                regenerates = hero && game::WearsArtifact(*hero, kElixirOfLife, *c.tables);
            }
        }
        if (regenerates) {
            s.healthLost -= s.healthLost > kRegeneration ? kRegeneration : s.healthLost;
            // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (Shown(b)); formatString GOG 0x50c600
            // (FormatGameText)
            // A visible battle: Regener.wav, the log line (GENERAL_TEXT_REGENERATION_ONE / MANY_FORMAT with the
            // stack's name), the regeneration effect over the stack (spellEffect(79, this, 100, 0)), the sample
            // waited for.
            if (Shown(b)) {
                constexpr int32_t kTextRegenerationOne = 371, kTextRegenerationMany = 372,
                                  kEffectRegeneration = Raw(MagicAnimation::Regenerate);
                const int32_t sample = b.view->PlaySound("Regener.wav");
                const std::string text = b.view->GeneralText(s.count == 1 ? kTextRegenerationOne : kTextRegenerationMany);
                b.view->Message(FormatGameText(text.c_str(), b.view->StackName(self, -1).c_str()), true, false);
                if (!b.view->SpellEffect(kEffectRegeneration, self, kEffectDelay, false)) return false;
                b.view->WaitSound(sample);
            }
        }
    }
    const int32_t frenzy = s.spellDuration[kSpellFrenzy];
    if (frenzy == 0) return true;
    if (frenzy > 1) {
        s.spellDuration[kSpellFrenzy] = frenzy - 1;
        return true;
    }
    return CancelIndividualSpell(b, self, kSpellFrenzy);
}

bool ResetRound(Battle& b, StackRef self, const CombatContext& c, Random& rng) {
    if (!Runs(b) || self.Null() || self.Bad()) return false;
    BattleStack& s = b.At(self);
    if (s.count <= 0) return true;
    s.info.flags &= ~(kGoodMorale | kWaiting | kSkipsTurn);
    s.isDone = 0;
    s.retaliations = 1;
    if (s.type == kGriffin) s.retaliations = kGriffinRetaliations;
    if (s.type == kRoyalGriffin) s.retaliations = kRoyalGriffinRetaliations;
    if (s.spellDuration[kSpellCounterstrike] != 0) s.retaliations += s.counterstrike;
    if (s.info.flags & kSiegeWeapon) s.retaliations = 0;
    if (b.tacticsPhase) return true;
    for (int32_t spell = 0; spell < kSpellSlots; ++spell) {
        const int32_t d = s.spellDuration[spell];
        if (d <= 0 || spell == kSpellFrenzy) continue;
        if (d == 1) {
            if (!CancelIndividualSpell(b, self, spell)) return false;
        } else {
            s.spellDuration[spell] = d - 1;
        }
    }
    if (s.cloneDuration > 0) --s.cloneDuration;
    if (s.spellDuration[kSpellPoison] > 0) {
        const int32_t before = s.info.hitPoints;
        PoisonStep(s);
        if (before - s.info.hitPoints > 0) {
            s.fireShieldAnimation = 1;  // +0x20
            s.hasLosses = 1;            // +0xe9
            // A visible battle: Poison.wav and showSpellMessage(1, SPELL_POISON, this) before powEffect, the sample
            // waited for after it.
            int32_t sample = 0;
            // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (Shown(b))
            if (Shown(b)) {
                sample = b.view->PlaySound("Poison.wav");
                if (!ShowSpellMessageOf(b, Caster::Creature, kSpellPoison, self, c)) return false;
            }
            constexpr int32_t kEffectPoison = Raw(MagicAnimation::Poison);  // eSpellEffectPoison
            if (!AfterHit(b, c, rng, kEffectPoison, true)) return false;  // powEffect(eSpellEffectPoison, 1)
            if (Shown(b)) b.view->WaitSound(sample);
        }
    }
    if (s.cloneDuration == 0) return ProcessDeath(b, self, rng);
    return true;
}

}  // namespace h3::combat
