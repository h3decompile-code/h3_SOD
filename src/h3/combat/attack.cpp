#include "h3/combat/attack.h"
#include "h3/core/refusal.h"

#include <cstring>
#include <string.h>

#include "h3/combat/damage.h"
#include "h3/combat/human.h"
#include "h3/combat/movement.h"
#include "h3/combat/spell_effects.h"
#include "h3/game/hero_level.h"
#include "h3/mod/options.h"

namespace h3::combat {

namespace {

bool Wears(const game::HeroState& h, ArtifactId artifact, const CombatContext& c) {
    return game::WearsArtifact(h, Raw(artifact), *c.tables);
}

// GENERAL_TEXT lines of the strike's messages.
constexpr int32_t kTextGoodLuck = 46, kTextDeathBlowOne = 366, kTextDeathBlowMany = 367, kTextHateOne = 369,
                  kTextHateMany = 370;
constexpr int32_t kSpellEffectDelay = 100;  // BattleView::SpellEffect's delay of most effects
constexpr int32_t kBoltEffectDelay = 10;    // the lightning bolt's

bool OnGrid(int32_t hex) { return hex >= 0 && hex < kHexCount; }
bool ValidRef(StackRef r) { return r.side >= 0 && r.side <= 1 && r.index >= 0 && r.index < kStacksPerSide; }

// army[2][21] by flat index side * 21 + index (the original's pointer arithmetic).
std::optional<StackRef> FlatRef(int32_t side, int32_t index) {
    const int32_t flat = side * kStacksPerSide + index;
    if (flat < 0 || flat >= kSides * kStacksPerSide) return H3_REFUSED;
    return StackRef{int8_t(flat / kStacksPerSide), int8_t(flat % kStacksPerSide)};
}

int32_t Add(int32_t a, int32_t b) { return int32_t(uint32_t(a) + uint32_t(b)); }
int32_t Sub(int32_t a, int32_t b) { return int32_t(uint32_t(a) - uint32_t(b)); }
int32_t Mul(int32_t a, int32_t b) { return int32_t(uint32_t(a) * uint32_t(b)); }

// The strike chain of every attack: computeBaseDamage(false) -> adjustDamage(target, base, shooting, false,
// hexesTraveled, &fireShield) -> army::damage -> isLucky = 0.
struct Hit {
    int32_t damage = 0, killed = 0, fireShield = 0;
};
std::optional<Hit> HitStack(Battle& b, StackRef self, StackRef target, bool shooting, const CombatContext& c,
                            Random& rng) {
    BattleStack& s = b.At(self);
    BattleStack& t = b.At(target);
    Hit h;
    const std::optional<int32_t> base = BaseDamage(s, false, c, rng);
    if (!base) return H3_REFUSED;
    DamageEvents ev;
    const std::optional<int32_t> d =
        AdjustDamage(s, &t, *base, shooting, false, s.hexesTraveled, &h.fireShield, c, rng, &ev);
    if (!d) return H3_REFUSED;
    if (Shown(b)) {  // computeAttackerBonus' messages: the hatred, the death blow (the ballista's double damage)
        BattleView& v = *b.view;
        if (ev.hateHint)
            v.Message(FormatGameText(v.GeneralText(s.count == 1 ? kTextHateOne : kTextHateMany).c_str(),
                                     v.StackName(self, -1).c_str(), v.StackName(target, -1).c_str()));
        if (ev.deathBlowHint) {
            if (IsCreature(s, CreatureId::Ballista)) {
                v.Message(FormatGameText(v.GeneralText(kTextDeathBlowOne).c_str(), v.StackName(self, -1).c_str()));
            } else {
                v.Message(FormatGameText(v.GeneralText(s.count == 1 ? kTextDeathBlowOne : kTextDeathBlowMany).c_str(),
                                         v.StackName(self, -1).c_str()));
                const int32_t sound = v.PlaySound("Deathblo.wav");
                if (!v.SpellEffect(kEffectDeathBlow, target, kSpellEffectDelay, false)) return H3_REFUSED;
                v.WaitSound(sound);
            }
        }
    }
    h.damage = *d;
    const std::optional<int32_t> k = ApplyPhysicalDamage(t, h.damage);
    if (!k) return H3_REFUSED;
    h.killed = *k;
    s.isLucky = 0;
    return h;
}

}  // namespace

// army::removeBinding 0x43eb30 (0x43f3b0).
bool RemoveBinding(Battle& b, StackRef self) {
    StackLinks& l = b.Links(self);
    for (size_t k = l.binds.size(); k-- > 0;) {
        const StackRef t = l.binds[k];
        if (!ValidRef(t)) return false;
        EraseLink(b.Links(t).boundBy, self);
        if (b.Links(t).boundBy.empty() && !CancelIndividualSpell(b, t, kSpellBinding)) return false;
    }
    l.binds.clear();
    for (size_t k = l.boundBy.size(); k-- > 0;) {
        const StackRef d = l.boundBy[k];
        if (!ValidRef(d)) return false;
        EraseLink(b.Links(d).binds, self);
    }
    l.boundBy.clear();
    return true;
}

// army::processDeath 0x443e40 (0x4446c0).
bool CheatKillSide(Battle& b, int32_t side, bool& cheated, Random& rng) {
    cheated = true;  // Inlined here: markGameAsCheated (game::m_isCheater, the campaign's)
    if (!TurnOffHighlighter(b)) return false;
    if (side < 0 || side > 1 || b.stackCount[size_t(side)] > kStacksPerSide) return false;
    for (int32_t slot = 0; slot < b.stackCount[size_t(side)]; ++slot) {
        const StackRef r{int8_t(side), int8_t(slot)};
        BattleStack& s = b.At(r);
        if (s.type == -1 || s.type == kArrowTower) continue;
        s.count = 0;
        if (!ProcessDeath(b, r, rng)) return false;
    }
    return true;
}

std::string EncodeCheatCode(const char* value) {
    static const char kB[] = "nopqrstuvwxyzabcdefghijklm";  // TCheatCode::s_b
    std::string code;
    const size_t n = std::strlen(value);
    for (size_t i = 0; i < n && i < 199; ++i) {
        const char ch = value[i];
        // isalpha / tolower of the image's CRT in the C locale: the ASCII letters. A byte above 0x7f is a negative
        // char there (the classification table is read before its start); such a line keeps a non-letter in our
        // code and cannot match the letters-only codes (the diff test's lines include such bytes).
        const bool alpha = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
        code += alpha ? kB[(ch | 0x20) - 'a'] : ch;
    }
    return code;
}

// checkCombatCheatCode GOG 0x472010.
std::optional<bool> CheckCombatCheatCode(Battle& b, std::string& chat, const CombatCheatContext& c, bool& cheated,
                                         Random& rng) {
    const std::string code = EncodeCheatCode(chat.c_str());
    const auto is = [&code](const char* encoded) { return _stricmp(code.c_str(), encoded) == 0; };
    const int32_t side = b.currentActiveSide;
    bool recognized = false;
    if (is("ajpoyhrcvyy")) {  // nwcbluepill
        recognized = true;
        bool ignored = false;
        if (!CheatKillSide(b, side, ignored, rng)) return H3_REFUSED;
    } else if (is("ajperqcvyy")) {  // nwcredpill
        recognized = true;
        bool ignored = false;
        if (!CheatKillSide(b, 1 - side, ignored, rng)) return H3_REFUSED;
    } else if (is("ajpgurervfabfcbba") && c.hero) {  // nwcthereisnospoon
        recognized = true;
        game::HeroState& h = *c.hero;
        h.spellPoints = 999;
        if (!game::WearsArtifact(h, Raw(ArtifactId::Spellbook), *c.tables)) {
            game::HeroArtifact book;
            book.id = Raw(ArtifactId::Spellbook);
            // The reduced giveArtifact (DI-Q7-6): the Spell Book is no combination part and no combination
            // (artraits: partOfCombo / comboIndex -1), so hero::giveArtifact's assembly branches never run here.
            const game::GiveArtifactResult r = game::GiveArtifact(h, book, *c.tables, *c.heroWorld);
            if (r == game::GiveArtifactResult::NotModelled) return H3_REFUSED;
            if (r != game::GiveArtifactResult::None && c.checkArtifactWin) {
                const int won = c.checkArtifactWin();
                if (won == 1 && (!c.checkEndGame || c.checkEndGame() != 0)) return H3_REFUSED;  // checkEndGame(0)
                if (won != 0 && won != 1) return H3_REFUSED;
            } else if (r != game::GiveArtifactResult::None && c.artifactWin) {
                return H3_REFUSED;  // checkEndGame(0)
            }
        }
        for (int spell = 0; spell < game::kHeroSpellCount; ++spell) game::AddSpell(h, spell);
    }
    if (recognized) {
        chat = c.cheaterText;
        cheated = true;  // Inlined here: markGameAsCheated (game::m_isCheater, GOG 0x4721a6)
        if (c.campaignCheater) *c.campaignCheater = 1;  // and the campaign's (0x4721bc)
    }
    return recognized;
}

bool ProcessDeath(Battle& b, StackRef self, Random& rng) {
    StackRef cur = self;
    for (;;) {
        BattleStack& s = b.At(cur);
        if (s.info.flags & kStackGone) return true;
        StackLinks& l = b.Links(cur);
        for (size_t k = l.auraSources.size(); k-- > 0;) {
            if (!ValidRef(l.auraSources[k])) return false;
            EraseLink(b.Links(l.auraSources[k]).auraTargets, cur);
        }
        l.auraSources.clear();
        for (size_t k = l.auraTargets.size(); k-- > 0;) {
            if (!ValidRef(l.auraTargets[k])) return false;
            EraseLink(b.Links(l.auraTargets[k]).auraSources, cur);
        }
        l.auraTargets.clear();
        if (!RemoveBinding(b, cur)) return false;
        if (s.spellDuration[kSpellHypnotize] == 0) {
            if (s.side < 0 || s.side > 3) return false;  // the reaction bytes are cm + 0x53dc + side / 0x53df - side
            if (rng.Range(1, kPercentMax) < 60)
                b.heroReaction[size_t(s.side)] = 1;
            else if (rng.Range(1, kPercentMax) < 80)
                b.heroReaction[size_t(3 - s.side)] = 1;
        }
        for (int32_t spell = 0; spell < kSpellSlots; ++spell)
            if (s.spellDuration[spell] > 0 && !CancelIndividualSpell(b, cur, spell)) return false;
        s.isDead = 0;
        s.info.flags |= kStackGone;
        const uint32_t flags = s.info.flags;
        const int32_t pos = s.position;
        if (!OnGrid(pos)) return true;
        const bool wide = (flags & kDoubleWide) != 0;
        const int32_t second = wide ? pos + (s.orientation != 0 ? 1 : -1) : -1;
        if (wide && !OnGrid(second)) return false;
        if (flags & kVanishes) {
            const int32_t v = s.side * kSideStacks + s.sideIndex;
            if (v < 0 || v >= int32_t(b.vanish.size())) return false;
            b.vanish[size_t(v)] = 1;
            b.removeDeadCreatures = 1;
        } else {
            auto& side = b.field.cellSide;
            auto& index = b.field.cellIndex;
            auto& sec = b.field.cellSecondHex;
            DeadList& d1 = b.dead[size_t(pos)];
            if (d1.count < kDeadPerHex && (!wide || b.dead[size_t(second)].count < kDeadPerHex)) {
                if (side[size_t(pos)] >= 0) {
                    if (d1.count < 0) return false;
                    d1.side[d1.count] = side[size_t(pos)];
                    d1.index[d1.count] = index[size_t(pos)];
                    d1.second[d1.count] = sec[size_t(pos)];
                    ++d1.count;
                }
                if (wide && side[size_t(second)] >= 0) {
                    DeadList& d2 = b.dead[size_t(second)];
                    if (d2.count < 0) return false;
                    d2.side[d2.count] = side[size_t(second)];
                    d2.index[d2.count] = index[size_t(second)];
                    d2.second[d2.count] = sec[size_t(second)];
                    ++d2.count;
                }
            }
            b.blueHighlight = 0;
            side[size_t(pos)] = -1;
            index[size_t(pos)] = -1;
            if (wide) {
                side[size_t(second)] = -1;
                index[size_t(second)] = -1;
            }
        }
        if (s.unk24 != -1) {  // a clone: its original (+0x24) forgets it
            const std::optional<StackRef> o = FlatRef(s.side, s.unk24);
            if (!o) return false;
            if (b.At(*o).cloneId == s.sideIndex) b.At(*o).cloneId = -1;
        }
        if (s.cloneId == -1) return true;
        const std::optional<StackRef> next = FlatRef(s.side, s.cloneId);
        if (!next) return false;
        b.At(*next).count = 0;
        cur = *next;
    }
}

// combatManager::makeCreaturesVanish 0x4669e0 (0x466f90), the hidden-battle path.
bool MakeCreaturesVanish(Battle& b) {
    const bool shown = Shown(b);
    if (shown) b.view->VanishStart();  // the vanishing stacks' extent (the screen still shows them)
    for (int side = 0; side < kSides; ++side) {
        if (b.stackCount[size_t(side)] > kStacksPerSide) return false;
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            if (!b.vanish[size_t(side * kSideStacks + i)]) continue;
            const BattleStack& s = b.stacks[size_t(side)][size_t(i)];
            if (!OnGrid(s.position)) return false;
            b.field.cellSide[size_t(s.position)] = -1;
            b.field.cellIndex[size_t(s.position)] = -1;
            if (s.info.flags & kDoubleWide) {
                const int32_t second = s.position + (s.orientation != 0 ? 1 : -1);
                if (!OnGrid(second)) return false;
                b.field.cellSide[size_t(second)] = -1;
                b.field.cellIndex[size_t(second)] = -1;
            }
        }
    }
    if (shown) b.view->VanishEnd();  // the fizzle out of them
    return true;
}

// hero::destroySiegeWeaponArtifact 0x4d94d0 (0x4d91e0).
bool DestroySiegeWeaponArtifact(game::HeroState* hero, int32_t type, const CombatContext& c) {
    int32_t artifact = type;
    switch (FromRaw<CreatureId>(type)) {
    case CreatureId::Catapult: return true;
    case CreatureId::Ballista: artifact = Raw(ArtifactId::Ballista); break;
    case CreatureId::FirstAidTent: artifact = Raw(ArtifactId::FirstAidTent); break;
    case CreatureId::AmmoCart: artifact = Raw(ArtifactId::AmmoCart); break;
    default: break;
    }
    if (!hero) return false;
    for (int slot = 0; slot < game::kArtifactSlotCount; ++slot)
        if (hero->bodyArtifacts[slot].id == artifact) return game::RemoveArtifact(*hero, slot, *c.tables);
    return true;
}

// combatManager::powEffect [ApplyAnimationToLastHitArmy] 0x468570 (0x468b20), the hidden-battle path.
bool AfterHit(Battle& b, const CombatContext& c, Random& rng, int32_t effect, bool resetLimit) {
    // host: PowFrames — playImmEffect GOG 0x4b69f0
    // covers: army::playSample GOG 0x43d540 via PowFrames -> Sample -> playSample
    const bool shown = Shown(b);
    if (!b.field.hidden && !shown) return false;
    if (shown && !b.view->PowFrames(effect, resetLimit)) return false;
    for (int side = 0; side < kSides; ++side) {
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            if (i >= kStacksPerSide) return false;
            BattleStack& s = b.stacks[size_t(side)][size_t(i)];
            if (s.spellToApply == -1) continue;
            if (s.count > 0 && !CastCreatureSpell(b, s.spellToApply, s.position, 0, 3, c, rng)) return false;
            s.spellToApply = -1;
        }
    }
    if (shown && !b.view->PowSettle(resetLimit)) return false;
    b.vanish.fill(0);
    b.removeDeadCreatures = 0;
    for (int side = 0; side < kSides; ++side) {
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            if (i >= kStacksPerSide) return false;
            BattleStack& s = b.stacks[size_t(side)][size_t(i)];
            if (!s.isDead) continue;
            if (!ProcessDeath(b, StackRef{int8_t(side), int8_t(i)}, rng)) return false;
            if ((s.info.flags & kSiegeWeapon) &&
                !DestroySiegeWeaponArtifact(const_cast<game::HeroState*>(b.field.heroes[size_t(side)]), s.type, c))
                return false;
        }
    }
    if (b.removeDeadCreatures && !MakeCreaturesVanish(b)) return false;
    for (int side = 0; side < kSides; ++side) {
        if (b.stackCount[size_t(side)] > kStacksPerSide) return false;
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            BattleStack& s = b.stacks[size_t(side)][size_t(i)];
            s.fireShieldAnimation = 0;
            s.hasLosses = 0;
            s.state = 4;
            s.attackedAlready = 0;
            s.previousCount = -1;
        }
    }
    if (shown) b.view->DrawFrame(true, false, false, 0, true, false);
    return true;
}

// army::checkSpecialAttack [ApplyAfterHitSpell] 0x440220 (0x440aa0).
std::optional<bool> CheckSpecialAttack(Battle& b, StackRef self, StackRef target, const CombatContext& c,
                                       Random& rng) {
    BattleStack& s = b.At(self);
    BattleStack& t = b.At(target);
    const int32_t side = ControllingSide(s);
    // A roll of Range(1, 100) <= chance, the target alive, then the resistance check; the spell goes to the target.
    auto roll = [&](int32_t chance, int32_t spell, bool living) -> std::optional<bool> {
        if (living && !(t.info.flags & kAlive)) return false;
        // rng: GOG 0x44053d 0x4405b2 0x440617 0x44070c 0x440780 0x440839 0x4408aa (one roll per arm of the switch)
        if (rng.Range(1, kPercentMax) > chance) return false;
        if (t.count <= 0) return false;
        const std::optional<bool> works = SpellCastWorks(b, spell, side, target, c, rng);
        if (!works) return H3_REFUSED;
        if (*works) t.spellToApply = spell;
        return *works;
    };
    switch (FromRaw<CreatureId>(s.type)) {
    case CreatureId::DendroidGuard:
    case CreatureId::DendroidSoldier: {  // binding
        StackLinks& tl = b.Links(target);
        for (const StackRef& r : tl.boundBy)
            if (r == self) return false;
        tl.boundBy.push_back(self);
        t.spellToApply = kSpellBinding;
        StackLinks& sl = b.Links(self);
        for (const StackRef& r : sl.binds)
            if (r == target) return false;
        sl.binds.push_back(target);
        return false;
    }
    case CreatureId::Unicorn:
    case CreatureId::WarUnicorn:
        return roll(20, kSpellBlind, false);
    case CreatureId::Zombie: {
        const std::optional<bool> r = roll(20, kSpellDisease, true);
        if (!r) return H3_REFUSED;
        return false;
    }
    case CreatureId::BlackKnight:
    case CreatureId::DreadKnight:
    case CreatureId::Mummy: {
        const std::optional<bool> r = roll(25, kSpellCurseAbility, false);
        if (!r) return H3_REFUSED;
        return false;
    }
    case CreatureId::GhostDragon: {
        const std::optional<bool> r = roll(20, kSpellAging, true);
        if (!r) return H3_REFUSED;
        return false;
    }
    case CreatureId::Medusa:
    case CreatureId::MedusaQueen:
    case CreatureId::Basilisk:
    case CreatureId::GreaterBasilisk:
        return roll(20, kSpellStoneGaze, false);
    case CreatureId::Scorpicore:
        return roll(20, kSpellParalyze, false);
    case CreatureId::WyvernMonarch: {
        const std::optional<bool> r = roll(30, kSpellPoison, true);
        if (!r) return H3_REFUSED;
        return false;
    }
    case CreatureId::RustDragon:
        if (t.count > 0 && t.info.defence > 0) t.spellToApply = kSpellAcid;
        return false;
    default:
        return false;
    }
}

// army::doPostAttack [ApplyAfterHitAbility] 0x4408e0 (0x441160).
bool PostAttack(Battle& b, StackRef self, StackRef target, int32_t damage, int32_t killed, int32_t targetHealth,
                const CombatContext& c, Random& rng) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (Shown: the hidden field)
    // Inlined here: formatString GOG 0x50c600 (FormatGameText, the messages' sprintf)
    BattleStack& s = b.At(self);
    BattleStack& t = b.At(target);
    const bool shown = Shown(b);
    BattleView* const v = shown ? b.view : nullptr;
    // g_creatureTypeLast: getName's guard takes it; its name pointers (the row past the traits table) are not strings,
    // and the life drain's and the death stare's lines are formatted before the quick-combat test (GOG 0x440d38 /
    // 0x440d9c, 0x440feb / 0x44109c): a target of type 150 faults in a hidden battle too (BT-Q8-2).
    constexpr int32_t kCreatureTypeLast = 150;
    // GENERAL_TEXT_* of the messages; the effects (TSpellEffectID) of the life drain, the lightning and the acid.
    constexpr int32_t kTextStareOne = 119, kTextStareMany = 120, kTextDrainOne = 362, kTextDrainMany = 363,
                      kTextDrainRaiseOne = 364, kTextDrainRaiseMany = 365, kTextLightningStrike = 368;
    constexpr int32_t kSpellDeathStare = Raw(SpellId::DeathStare), kSpellAcidBreath = Raw(SpellId::AcidBreath);
    constexpr int32_t kEffectDrainLife = Raw(MagicAnimation::DrainLife);
    constexpr int32_t kEffectLightning = Raw(MagicAnimation::LightningBolt);
    constexpr int32_t kEffectDeathStare = Raw(MagicAnimation::DeathStare);
    constexpr int32_t kEffectAcidBreath = Raw(MagicAnimation::AcidBreath);
    switch (FromRaw<CreatureId>(s.type)) {
    case CreatureId::VampireLord: {  // life drain
        if (!(t.info.flags & kAlive)) return true;
        const int32_t x = targetHealth < damage ? targetHealth : damage;
        const int32_t lost = Add(Mul(s.info.hitPoints, Sub(s.startCount, s.count)), s.healthLost);
        const int32_t y = lost < x ? lost : x;
        s.healthLost = Sub(s.healthLost, y);
        int32_t raised = 0;
        if (s.healthLost < 0) {
            const int32_t hp = s.info.hitPoints;
            const int32_t num = Sub(Sub(hp, s.healthLost), 1);
            if (hp == 0 || (hp == -1 && num == INT32_MIN)) return false;
            raised = num / hp;
            s.healthLost = Add(Mul(hp, raised), s.healthLost);
            s.count = Add(s.count, raised);
        }
        if (y > 0 && t.type == kCreatureTypeLast) {
            ::h3::refusal::Note(__FILE__, __LINE__);
            return false;
        }
        if (y > 0 && shown) {
            // The message names the vampires by their count before the raise and the target by its count before
            // the blow; the drained life's effect over the vampires with its sample.
            const int32_t before = s.count - raised;
            const std::string targetName = v->StackName(target, t.count + killed);
            std::string text = FormatGameText(v->GeneralText(before == 1 ? kTextDrainOne : kTextDrainMany).c_str(),
                                              v->StackName(self, before).c_str(), y, targetName.c_str());
            if (raised > 0)
                text += raised == 1 ? v->GeneralText(kTextDrainRaiseOne)
                                    : FormatGameText(v->GeneralText(kTextDrainRaiseMany).c_str(), raised);
            v->Message(text, true, false);
            const int32_t sound = v->PlaySound("DrainLif.wav");
            if (!v->SpellEffect(kEffectDrainLife, self, kSpellEffectDelay, false)) return false;
            v->WaitSound(sound);
        }
        return true;
    }
    case CreatureId::MightyGorgon: {  // death stare
        if (!(t.info.flags & kAlive)) return true;
        int32_t n = 0;
        for (int32_t i = 0; i < s.count; ++i)
            if (rng.Range(1, kPercentMax) <= 10) ++n;
        const int32_t n2 = t.count < n ? t.count : n;
        const int32_t cap = Add(s.count, 9) / 10;
        const int32_t k = cap < n2 ? cap : n2;
        if (k <= 0) return true;
        const int32_t stare = Sub(Mul(t.info.hitPoints, k), t.healthLost);
        if (t.type == kCreatureTypeLast) {
            ::h3::refusal::Note(__FILE__, __LINE__);
            return false;
        }
        int32_t sound = -1;
        if (shown) {
            const std::string targetName = v->StackName(target, k), name = v->StackName(self, -1);
            v->Message(k == 1 ? FormatGameText(v->GeneralText(kTextStareOne).c_str(), targetName.c_str(), name.c_str())
                              : FormatGameText(v->GeneralText(kTextStareMany).c_str(), k, targetName.c_str(),
                                               name.c_str()),
                       true, false);
            sound = v->PlaySound(v->SpellSound(kSpellDeathStare));
            if (!v->SpellEffect(kEffectDeathStare, target, kSpellEffectDelay, false)) return false;
        }
        if (!ApplyPhysicalDamage(t, stare)) return false;
        if (!AfterHit(b, c, rng)) return false;
        if (shown) v->WaitSound(sound);
        return true;
    }
    case CreatureId::Thunderbird: {  // lightning
        if (t.count <= 0) return true;
        if (rng.Range(1, kPercentMax) > 20) return true;
        const std::optional<bool> works = SpellCastWorks(b, kSpellLightningBolt, ControllingSide(s), target, c, rng);
        if (!works) return false;
        if (!*works) return true;
        const std::optional<int32_t> d = SpellDamageOnTarget(Mul(s.count, 10), kSpellLightningBolt, nullptr, &t, c);
        if (!d) return false;
        if (*d <= 0) return true;
        int32_t sound = -1;
        if (shown) {
            v->Message(FormatGameText(v->GeneralText(kTextLightningStrike).c_str(), v->StackName(target, -1).c_str()),
                       true, false);
            sound = v->PlaySound("LightBlt.wav");
            if (!v->SpellEffect(kEffectLightning, target, kBoltEffectDelay, false)) return false;
        }
        const std::optional<int32_t> struck = ApplyPhysicalDamage(t, *d);
        if (!struck) return false;
        if (shown) v->DamageMessage(v->SpellName(kSpellLightningBolt), 1, *d, target, *struck);
        t.fireShieldAnimation = 1;
        if (!AfterHit(b, c, rng, kEffectLightningDust)) return false;
        if (shown) v->WaitSound(sound);
        return true;
    }
    case CreatureId::SerpentFly:
    case CreatureId::DragonFly: {  // dispel beneficial spells, weakness
        if (t.count <= 0) return true;
        std::optional<bool> works = SpellCastWorks(b, kSpellDispelBeneficial, ControllingSide(s), target, c, rng);
        if (!works) return false;
        if (*works && !CastCreatureSpell(b, kSpellDispelBeneficial, t.position, 0, 3, c, rng)) return false;
        if (!IsCreature(s, CreatureId::DragonFly) || t.spellDuration[kSpellWeakness] != 0) return true;
        works = SpellCastWorks(b, kSpellWeakness, ControllingSide(s), target, c, rng);
        if (!works) return false;
        if (*works &&
            !CastCreatureSpell(b, kSpellWeakness, t.position, Raw(SecondarySkillLevel::Advanced), 3, c, rng))
            return false;
        return true;
    }
    case CreatureId::RustDragon: {  // acid breath
        if (t.count <= 0) return true;
        if (rng.Range(1, kPercentMax) > 20) return true;
        const int32_t d = Mul(rng.Range(s.info.damageLow, s.info.damageHigh), s.count) / 2;
        if (d <= 0) return true;
        const int32_t sound = shown ? v->PlaySound(v->SpellSound(kSpellAcidBreath)) : -1;
        const std::optional<int32_t> burned = ApplyPhysicalDamage(t, d);
        if (!burned) return false;
        if (shown) {
            v->DamageMessage(v->SpellName(kSpellAcidBreath), 1, d, target, *burned);
            if (!v->SpellEffect(kEffectAcidBreath, target, kSpellEffectDelay, false)) return false;
            v->WaitSound(sound);
        }
        return AfterHit(b, c, rng);
    }
    default:
        return true;
    }
}

// army::doFireShield 0x4406e0 (0x440f60).
bool DoFireShield(Battle& b, StackRef self, int32_t damage, const CombatContext& c, Random& rng) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (Shown: the hidden field)
    BattleStack& s = b.At(self);
    ResetLimitCreature(b);
    if (!MarkRedraw(b, s.side, s.sideIndex)) return false;
    for (int side = 0; side < kSides; ++side) {
        if (b.stackCount[size_t(side)] > kStacksPerSide) return false;
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            BattleStack& t = b.stacks[size_t(side)][size_t(i)];
            if (!t.applyFireShield) continue;
            if (!MarkRedraw(b, side, t.sideIndex)) return false;
            t.fireShieldAnimation = 1;
        }
    }
    for (int side = 0; side < kSides; ++side)
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) b.stacks[size_t(side)][size_t(i)].applyFireShield = 0;
    const std::optional<int32_t> killed = ApplyPhysicalDamage(s, damage);
    if (!killed) return false;
    const bool shown = Shown(b);
    const int32_t sound = shown ? b.view->PlaySound(b.view->SpellSound(kSpellFireShield)) : -1;
    if (!AfterHit(b, c, rng, kEffectFireShield, false)) return false;
    if (shown) {
        b.view->DamageMessage(b.view->SpellName(kSpellFireShield), 1, damage, self, *killed);
        b.view->WaitSound(sound);
    }
    return true;
}

// army::doMultiHeadAttack 0x440030 (0x4408b0).
bool MultiHeadAttack(Battle& b, StackRef self, uint32_t mask, int32_t* damage, int32_t* killed, int32_t* fireShield,
                     const CombatContext& c, Random& rng) {
    StackRef first;
    bool mixed = false;
    for (int32_t d = 0; d < 8; ++d) {
        if (mask & (1u << d)) continue;
        const BattleStack& s = b.At(self);
        const std::optional<int32_t> hex = AdjacentHex(s, b, s.position, d);
        if (!hex) return false;
        if (!OnGrid(*hex)) continue;
        const StackRef t = CellStack(b, *hex);
        if (t.Bad()) return false;
        if (t.Null() || b.At(t).hitThisAttack) continue;
        const std::optional<Hit> h = HitStack(b, self, t, false, c, rng);
        if (!h) return false;
        BattleStack& ts = b.At(t);
        if (h->fireShield > 0) {
            ts.applyFireShield = 1;
            *fireShield = Add(*fireShield, h->fireShield);
        }
        *damage = Add(*damage, h->damage);
        *killed = Add(*killed, h->killed);
        if (!MarkRedraw(b, ts.side, ts.sideIndex)) return false;
        ts.hitThisAttack = 1;
        if (first.Null() || b.At(first).type == ts.type)
            first = t;
        else
            mixed = true;
    }
    if (Shown(b)) {  // the damage message of all the heads (a null defender for mixed types)
        BattleView& v = *b.view;
        v.DamageMessage(v.StackName(self, -1), b.At(self).count, *damage, mixed ? StackRef{} : first, *killed);
    }
    return true;
}

// army::checkLuck's visible part: a lucky stack's sample, its message (GENERAL_TEXT_GOOD_LUCK_FORMAT) and the fortune
// effect over it.
bool ShowLuck(Battle& b, StackRef self) {
    if (!Shown(b) || !b.At(self).isLucky) return true;
    BattleView& v = *b.view;
    v.LaunchSound("goodluck.82m");
    v.Message(FormatGameText(v.GeneralText(kTextGoodLuck).c_str(), v.StackName(self, -1).c_str()));
    return v.SpellEffect(kEffectFortune, self, kSpellEffectDelay, false);
}

// army::doAttack(army*, dir) 0x441330 (0x441bb0).
std::optional<bool> Strike(Battle& b, StackRef self, StackRef target, int32_t dir, const CombatContext& c, Random& rng) {
    // host: StackName — army::getArmyName GOG 0x440100
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (Shown: the hidden field)
    if (!Runs(b) || !ValidRef(self) || !ValidRef(target)) return H3_REFUSED;
    BattleStack& s = b.At(self);
    BattleStack& t = b.At(target);
    StackRef second;
    uint32_t mask = 0;
    ResetHitByCreature(b);
    const bool multi = (s.info.flags & kMultiHead) != 0;
    if (!multi) {
        t.hitThisAttack = 1;
        if (s.info.flags & kAttacksTwoHexes) {  // the stack behind the target (any side)
            const std::optional<int32_t> h1 = AdjacentHex(s, b, s.position, dir);
            if (!h1) return H3_REFUSED;
            const std::optional<int32_t> h2 = RelativeHex(s, b, *h1, dir);
            if (!h2) return H3_REFUSED;
            if (OnGrid(*h2)) {
                second = CellStack(b, *h2);
                if (second.Bad()) return H3_REFUSED;
                if (!second.Null()) {
                    if (b.At(second).hitThisAttack == 0)
                        b.At(second).hitThisAttack = 1;
                    else
                        second = StackRef{};
                }
            }
        }
    } else {
        const std::optional<uint32_t> m =
            AttackMask(b, self, s.position, s.spellDuration[kSpellBerserk] != 0 ? 2 : 1, -1);
        if (!m) return H3_REFUSED;
        mask = *m;
        if (s.type == Raw(CreatureId::Cerberus)) {  // only the three heads around dir
            uint32_t keep = ~(1u << (dir & 31)) & 0xffu;
            int32_t left = 0, right = 0;
            if (s.info.flags & kDoubleWide) {
                if (dir < 0 || dir >= 8) return H3_REFUSED;
                const int32_t i = c.attack->circleIndex[dir];
                const int32_t l = (i + 7) % 8, r = (i + 1) % 8;
                if (l < 0 || r < 0) return H3_REFUSED;
                left = c.attack->circleDir[l];
                right = c.attack->circleDir[r];
            } else {
                left = (dir + 5) % 6;
                right = (dir + 1) % 6;
            }
            keep &= ~(1u << (left & 31));
            mask |= ~(1u << (right & 31)) & keep;
        }
    }
    ResetLimitCreature(b);
    if (!MarkRedraw(b, s.side, s.sideIndex)) return H3_REFUSED;
    RollLuck(s, b.field, rng);
    if (!ShowLuck(b, self)) return H3_REFUSED;
    int32_t damage = 0, killed = 0, fireShield = 0, health = 0, nextDamage = 0, nextKilled = 0;
    if (!multi) {
        if (!MarkRedraw(b, t.side, t.sideIndex)) return H3_REFUSED;
        if (!second.Null() && !MarkRedraw(b, b.At(second).side, b.At(second).sideIndex)) return H3_REFUSED;
        health = (t.info.flags & kClone) ? 1 : Sub(Mul(t.info.hitPoints, t.count), t.healthLost);
        const std::optional<Hit> h = HitStack(b, self, target, false, c, rng);
        if (!h) return H3_REFUSED;
        damage = h->damage;
        killed = h->killed;
        fireShield = h->fireShield;
        if (fireShield > 0) t.applyFireShield = 1;
        if (!second.Null()) {
            const std::optional<Hit> h2 = HitStack(b, self, second, false, c, rng);
            if (!h2) return H3_REFUSED;
            nextDamage = h2->damage;
            nextKilled = h2->killed;
        }
    } else if (!MultiHeadAttack(b, self, mask, &damage, &killed, &fireShield, c, rng)) {
        return H3_REFUSED;
    }
    const bool shown = Shown(b);
    if (shown) b.view->ComputeMaxExtent();
    s.attackedAlready = 1;
    // +0x02: the attack sequence. A visible battle picks it by the direction (up: 6, 5, 0; level: 1, 4; down: the
    // rest): the special sequence for an attack through two hexes when the sprite has it, the ballista's shooting
    // ones, else the attack's; hydras and every hidden battle the level attack (12).
    int32_t sequence = kSeqAttack;
    if (shown && s.type != Raw(CreatureId::Hydra) && s.type != Raw(CreatureId::ChaosHydra)) {
        const bool ballista = s.type == Raw(CreatureId::Ballista);
        int32_t up = kSeqAttackUp, special = kSeqSpecialUp, shoot = kSeqShootUp;
        if (dir == 1 || dir == 4) {
            up = kSeqAttack, special = kSeqSpecial, shoot = kSeqShoot;
        } else if (!(dir == 6 || dir == 5 || dir == 0)) {
            up = kSeqAttackDown, special = kSeqSpecialDown, shoot = kSeqShootDown;
        }
        sequence = !second.Null() && b.view->ValidSequence(self, special) ? special : ballista ? shoot : up;
    }
    s.unk01[1] = uint8_t(sequence);
    const std::optional<bool> disabled = CheckSpecialAttack(b, self, target, c, rng);
    if (!disabled) return H3_REFUSED;
    if (!AfterHit(b, c, rng, -1, false)) return H3_REFUSED;
    if (shown && !multi) {  // damageMessage
        BattleView& v = *b.view;
        if (!second.Null() && b.At(second).type != t.type)
            v.DamageMessage(v.StackName(self, -1), s.count, damage + nextDamage, StackRef{}, killed + nextKilled);
        else
            v.DamageMessage(v.StackName(self, -1), s.count, damage, target, killed);
    }
    if (!PostAttack(b, self, target, damage, killed, health, c, rng)) return H3_REFUSED;
    if (fireShield > 0 && !DoFireShield(b, self, fireShield, c, rng)) return H3_REFUSED;
    // FCOMP: an unordered compare also counts as equal.
    if (t.blinded && !(t.blindEffect < 0.0f || t.blindEffect > 0.0f)) return true;
    return *disabled;
}

// army::doAttack(dir) 0x4419d0 (0x442250).
bool MeleeAttack(Battle& b, StackRef self, int32_t dir, const CombatContext& c, Random& rng) {
    if (!Runs(b) || !ValidRef(self)) return false;
    BattleStack& s = b.At(self);
    s.state = 6;
    const std::optional<int32_t> hex = AdjacentHex(s, b, s.position, dir);
    if (!hex) return false;
    if (!OnGrid(*hex)) return true;
    const StackRef target = CellStack(b, *hex);
    if (target.Bad()) return false;
    if (target.Null()) return true;
    BattleStack& t = b.At(target);
    const int32_t orientation = t.orientation;
    const std::optional<int32_t> back = DirectionToStack(b, t, t.position, self);
    if (!back) return false;
    // The target turns to face the blow (visible: animated, as the acting stack).
    auto turnTarget = [&]() {
        if (!Shown(b)) return TurnStack(b, target);
        const int32_t side = b.currentMonSide, index = b.currentMonIndex;
        b.currentMonSide = b.At(target).side;
        b.currentMonIndex = b.At(target).sideIndex;
        const bool ok = b.view->SetupAnimation(target) && TurnShown(b, target, true);
        b.currentMonSide = side;
        b.currentMonIndex = index;
        return ok;
    };
    if (*back < kHexDirections && (t.orientation == 0) != (*back >= 3) && !turnTarget()) return false;
    if (t.spellDuration[kSpellBlind] != 0) t.blinded = 1;
    if (t.spellDuration[kSpellParalyze] != 0) t.paralyzed = 1;
    const std::optional<bool> disabled = Strike(b, self, target, dir, c, rng);
    if (!disabled) return false;
    s.hexesTraveled = 0;
    if (t.count > 0 && !(s.info.flags & kNoRetaliation) && t.spellDuration[kSpellStoneGaze] == 0 && t.retaliations > 0 &&
        !*disabled) {
        // GameTime::delay(speedMod * 150) before the retaliation and before a second strike runs in a quick combat
        // too (army::attack has no isQuickCombat test; C34: the E2E stand's clock moved 150 ms in the image's step):
        // a hidden battle with a host view (h3_game's) waits as well.
        if (b.view) b.view->Delay(Ftol(double(b.view->SpeedMod()) * 150.0));
        b.currentActiveSide = 1 - b.currentActiveSide;
        if (!Strike(b, target, self, *back, c, rng)) return false;
        b.currentActiveSide = 1 - b.currentActiveSide;
        --t.retaliations;
    }
    t.blinded = 0;
    t.paralyzed = 0;
    if ((s.info.flags & kDoubleAttack) && t.count > 0 && !(s.info.flags & kShooter) && !Incapacitated(s) && s.count > 0) {
        if (b.view) b.view->Delay(Ftol(double(b.view->SpeedMod()) * 150.0));
        if (!Strike(b, self, target, dir, c, rng)) return false;
    }
    if (!(t.info.flags & kStackGone) && orientation != t.orientation && !turnTarget()) return false;
    if (!CancelIndividualSpell(b, self, kSpellBerserk)) return false;
    s.targetSide = -1;
    return true;
}

constexpr int32_t kSpellFireball = Raw(SpellId::Fireball), kSpellDeathCloud = Raw(SpellId::DeathCloud);

// army::rangeAttack(army*) 0x43f620 (0x43fea0).
bool Shoot(Battle& b, StackRef self, StackRef target, const CombatContext& c, Random& rng) {
    // host: StackName — army::getArmyName GOG 0x440100
    if (!Runs(b) || !ValidRef(self)) return false;
    BattleStack& s = b.At(self);
    RollLuck(s, b.field, rng);
    if (!ShowLuck(b, self)) return false;
    if (Shown(b) && !b.view->AnimateMissile(self, target, rng)) return false;
    const game::HeroState* own = Owner(s, b.field);
    if (!own || !Wears(*own, ArtifactId::AmmoCart, c)) --s.info.shots;
    if (IsCreature(s, CreatureId::Magog) || IsCreature(s, CreatureId::Lich) ||
        IsCreature(s, CreatureId::PowerLich)) {  // the Magog's fireball, the Lich's cloud
        const bool cloud = !IsCreature(s, CreatureId::Magog);
        // Visible: the spell's sample and its effect (Fireball's, Death Cloud's) played over the target's middle,
        // 50 ms (the fireball) or 100 ms (the cloud) a frame, then a frame without it.
        const int32_t spell = cloud ? kSpellDeathCloud : kSpellFireball;
        const int32_t effect = (*c.spells)[size_t(spell)].animation;
        if (effect != -1 && Shown(b)) {
            if (!ValidRef(target)) return false;
            b.view->LaunchSound(b.view->SpellSound(spell));
            if (!b.view->CloudFrames(effect, target, cloud ? 100 : 50)) return false;
        }
        ClearEffects(b);
        int32_t total = 0, killed = 0;
        StackRef first;
        bool multiple = false;
        for (int32_t d = 0; d < kHexDirections + 1; ++d) {  // the six neighbours, then the cell itself
            int32_t hex = s.destination;
            if (d != kHexDirections) {
                const std::optional<int32_t> n = AdjacentHexNoArmy(b, s.destination, d);
                if (!n) return false;
                hex = *n;
            }
            if (!OnGrid(hex) || b.field.cellSide[size_t(hex)] < 0) continue;
            const StackRef t = CellStack(b, hex);
            if (t.Bad()) return false;
            // The cloud only hurts the living.
            if (cloud && d != kHexDirections && !(b.At(t).info.flags & kAlive)) continue;
            const int32_t mark = b.field.cellSide[size_t(hex)] * kSideStacks + b.field.cellIndex[size_t(hex)];
            if (mark < 0 || mark >= int32_t(b.massSpellTarget.size())) return false;
            if (b.massSpellTarget[size_t(mark)]) continue;
            b.massSpellTarget[size_t(mark)] = 1;
            const std::optional<Hit> h = HitStack(b, self, t, true, c, rng);
            if (!h) return false;
            total = Add(total, h->damage);
            killed += h->killed;
            if (first.Null())
                first = t;
            else if (b.At(first).type != b.At(t).type)
                multiple = true;
        }
        if (total > 0) {
            if (Shown(b)) {
                BattleView& v = *b.view;
                v.DamageMessage(v.StackName(self, -1), s.count, total, multiple ? StackRef{} : first, killed);
            }
            return AfterHit(b, c, rng, cloud ? -1 : effect);
        }
        return true;
    }
    if (!ValidRef(target)) return false;
    const std::optional<Hit> h = HitStack(b, self, target, true, c, rng);
    if (!h) return false;
    if (!AfterHit(b, c, rng, -1, false)) return false;
    if (Shown(b)) {
        BattleView& v = *b.view;
        v.DamageMessage(v.StackName(self, -1), s.count, h->damage, target, h->killed);
        v.WaitSample(self, kSampleShoot);
    }
    return true;
}

// army::rangeAttack() 0x43fe80 (0x440700).
bool RangeAttack(Battle& b, StackRef self, const CombatContext& c, Random& rng) {
    if (!Runs(b) || !ValidRef(self)) return false;
    BattleStack& s = b.At(self);
    s.unk10c = 0;
    if (s.targetSide < 0 || s.targetIndex < 0) return true;
    const std::optional<StackRef> target = FlatRef(s.targetSide, s.targetIndex);
    if (!target) return false;
    if (s.type == kArrowTower) return TowerShot(b, s.targetIndex, c, rng);
    const BattleStack& t = b.At(*target);
    const int32_t own = (s.info.flags & kDoubleWide) ? s.position + (s.orientation != 0 ? 1 : -1) : s.position;
    if (!OnGrid(t.position) || !OnGrid(own)) return false;
    const int32_t tx = b.squareX[size_t(t.position)], sx = b.squareX[size_t(own)];
    const int32_t orientation = s.orientation;
    auto turn = [&]() { return (!Shown(b) || b.view->SetupAnimation(self)) && TurnShown(b, self, true); };
    if (tx > sx && orientation != 1 && !turn()) return false;
    if (tx < sx && s.orientation != 0 && !turn()) return false;
    if (!Shoot(b, self, *target, c, rng)) return false;
    if ((s.info.flags & kDoubleAttack) && t.count > 0 && !Shoot(b, self, *target, c, rng)) return false;
    if (IsCreature(s, CreatureId::Ballista) && t.count > 0) {  // a third shot with advanced Artillery
        const game::HeroState* h = Controller(s, b.field);
        if (h && h->secSkill[Raw(SecondarySkill::Artillery)] > Raw(SecondarySkillLevel::Basic) &&
            !Shoot(b, self, *target, c, rng))
            return false;
    }
    if (s.orientation != orientation && !turn()) return false;
    return CancelIndividualSpell(b, self, kSpellBerserk);
}

// combatManager::keepAttack 0x4656b0 (0x465c60); a visible battle adds the archer's frames, the arrow and the damage
// message (BattleView::TowerShotStart / TowerShotEnd).
bool TowerShot(Battle& b, int32_t targetIndex, const CombatContext& c, Random& rng) {
    // host: TowerShotStart — army::midX GOG 0x446660
    // host: TowerShotStart — army::midY GOG 0x446630
    if (!Runs(b)) return false;
    const std::optional<StackRef> towerRef = FlatRef(b.currentMonSide, b.currentMonIndex);
    const std::optional<StackRef> target = FlatRef(0, targetIndex);
    if (!towerRef || !target) return false;
    const BattleStack& tower = b.At(*towerRef);
    int32_t k = 0;
    switch (tower.position) {
    case kHexLowerTower: k = 1; break;
    case kHexKeep: k = 0; break;
    case kHexUpperTower: k = 2; break;
    default: return false;  // an uninitialized tower index
    }
    int32_t sample = 0;
    if (Shown(b) && !b.view->TowerShotStart(k, *target, sample)) return false;
    int32_t sum = 0;
    for (int32_t n = tower.count; n > 0; --n) sum = Add(sum, rng.Range(2, 4));
    BattleStack& t = b.At(*target);
    // The original multiplies by the reduction; with HD on it divides (the exe HD Mod regenerates: one of its 9 changed
    // functions, ENG 0x4656b0) unless SoD_SP's FixTurretBug restores the product (0x46593e).
    int32_t damage = Ftol(mod::TowerReducedDamage(double(sum), DefenderDamageReduction(t, true, c)));
    if (damage < 1) damage = 1;
    const std::optional<int32_t> killed = ApplyPhysicalDamage(t, damage);
    if (!killed) return false;
    if (Shown(b)) {  // damageMessage(GENERAL_TEXT_COMBAT_ARROW_TOWER_ATTACKER 376, 1, damage, target, killed)
        constexpr int32_t kTextArrowTower = 376;
        b.view->DamageMessage(b.view->GeneralText(kTextArrowTower), 1, damage, *target, *killed);
    }
    if (!CancelSpellType(b, *target, kCancelDisabling)) return false;
    if (!AfterHit(b, c, rng)) return false;
    if (Shown(b) && !b.view->TowerShotEnd(k)) return false;
    TowerState& ts = b.towers[size_t(k)];  // its army slot (+0x20) stays
    ts.orientation = 0;
    ts.defGroup = 2;
    ts.frame = 0;
    if (Shown(b)) {
        b.view->DrawFrame(true, false, false, 0, true, false);
        b.view->WaitSound(sample);
    }
    return true;
}

}  // namespace h3::combat
