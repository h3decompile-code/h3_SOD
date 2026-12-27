#include "h3/combat/battle_loop.h"
#include "h3/core/refusal.h"
#include "h3/game/town_state.h"

#include <cstring>
#include <iterator>

#include "h3/combat/ai_melee.h"
#include "h3/combat/ai_targets.h"
#include "h3/combat/ai_values.h"
#include "h3/combat/damage.h"
#include "h3/combat/hd_quick_finish.h"
#include "h3/combat/human.h"
#include "h3/combat/attack.h"
#include "h3/combat/cast_spell.h"
#include "h3/combat/movement.h"
#include "h3/combat/next_army.h"
#include "h3/combat/siege.h"
#include "h3/combat/spell_effects.h"
#include "h3/combat/turn.h"
#include "h3/game/hero_level.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/options.h"

namespace h3::combat {

namespace {

constexpr int32_t kArchangel = Raw(CreatureId::Archangel), kMasterGenie = Raw(CreatureId::MasterGenie),
                  kPitLord = Raw(CreatureId::PitLord), kHarpy = Raw(CreatureId::Harpy),
                  kHarpyHag = Raw(CreatureId::HarpyHag);
constexpr int32_t kOgreMage = Raw(CreatureId::OgreMage), kIceElemental = Raw(CreatureId::IceElemental),
                  kMagmaElemental = Raw(CreatureId::MagmaElemental), kStormElemental = Raw(CreatureId::StormElemental);
constexpr int32_t kEnergyElemental = Raw(CreatureId::EnergyElemental), kFaerieDragon = Raw(CreatureId::FaerieDragon);
constexpr int32_t kBallista = Raw(CreatureId::Ballista), kFirstAidTent = Raw(CreatureId::FirstAidTent);
constexpr int kShacklesOfWar = Raw(ArtifactId::ShacklesOfWar), kFirstAidSkill = Raw(SecondarySkill::FirstAid),
              kBallisticsSkill = Raw(SecondarySkill::Ballistics);
constexpr int32_t kStanding = 2;        // cs_standing: the animation resetCyclingCreatures sets
constexpr int32_t kAutoResolveRound = 30;  // checkWin: a quick combat past this round is auto-resolved
constexpr uint8_t kObstacleBlocked = 2;    // obstacleBits: a wall or obstacle
constexpr int32_t kHalfHexPx = 22;         // army::midX: a two-hex stack's middle is half a hex off its position
constexpr uint32_t kCaliphSpellFlag = 0x800;  // SpellInfo::flags: a spell the Master Genie may cast
constexpr int32_t kEffectDelay = 100;      // spellEffect's delay
constexpr int32_t kPlayers = content::IdTraits<content::PlayerColor>::kOriginalCount;  // 8
// The arrow towers' hexes (off the field) and the wall sections that hold them.
constexpr int32_t kLowerTowerHex = 0xfb, kKeepHex = 0xfe, kUpperTowerHex = 0xff;
constexpr int32_t kSectionUpperTower = 5, kSectionLowerTower = 13, kSectionKeep = 14;
constexpr int32_t kTextShacklesRetreat = 341, kTextShacklesSurrender = 342;
constexpr int32_t kTextDefendOne = 121, kTextDefendMany = 122, kTextWaitOne = 137, kTextWaitMany = 138;
// g_creatureTypeLast: army::getName's guard (cmp eax,96h; jg) takes this type, whose name pointers come from the row
// past the 150-row traits table (8 / 0x0a, not strings): formatString faults on them (BT-Q8-2).
constexpr int32_t kCreatureTypeLast = 150;
constexpr int32_t kFidget = 1;      // cs_fidget: the animation (+0x3c) resetCyclingCreatures looks for
constexpr int kMaxRoundResets = 64;  // nextArmy / resetRound rounds before the model gives up (the original would loop)

bool OnField(int32_t hex) { return hex >= 0 && hex < kHexCount; }

bool Wears(const game::HeroState* h, int artifact, const CombatContext& c) {
    return h && game::WearsArtifact(*h, artifact, *c.tables);
}

// The stack's fidget frequency (H3MonsterAnimation +0x44 at army +0x154).
int32_t FidgetFrequency(const BattleStack& s) {
    int32_t v = 0;
    std::memcpy(&v, s.creatureAnimation + 0x44, 4);
    return v;
}

// combatManager::resetCyclingCreatures: the fidgeting stacks (only a visible battle's fidget) are marked; then every
// stack still on the field stands still with its fidget time now (one clock read each), the heroes' fidget times now,
// and the frame is redrawn limited to the marks. A battle can hide while stacks fidget (HD Mod's quick finish, Q): the
// same without the frame, which drawFrame leaves at once then.
bool ResetCyclingCreatures(Battle& b) {
    int cycling = 0;
    for (int side = 0; side < kSides; ++side)
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            const BattleStack& s = b.stacks[size_t(side)][size_t(i)];
            if (!(s.info.flags & kStackGone) && s.animation == kFidget) {
                if (!b.view || !MarkRedraw(b, side, i)) return false;
                ++cycling;
            }
        }
    if (!cycling) return true;
    BattleView& v = *b.view;
    // host: BattleView::Time — GameTime::get GOG 0x4f82e0 (one read per stack, one for both heroes)
    v.ComputeMaxExtent();
    for (int side = 0; side < kSides; ++side)
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            BattleStack& s = b.stacks[size_t(side)][size_t(i)];
            if (s.info.flags & kStackGone) continue;
            s.animation = kStanding;
            s.animationFrame = 0;
            s.lastAnimationTime = v.Time();
        }
    const uint32_t now = v.Time();
    b.heroFidgetTime = {now, now};
    if (Shown(b)) v.DrawFrame(true, true, false, 0, true, false);
    return true;
}

// army::checkObstacleAttacks(_) after the traversed marks are cleared: nothing for an arrow tower.
std::optional<bool> ObstacleAttacksHere(Battle& b, StackRef self, const LoopInputs& in, const CombatContext& c,
                                        Random& rng) {
    b.traversed.fill(0);
    return ArmyCheckObstacleAttacks(b, self, c, *in.path, rng);
}

bool ValidSlot(int32_t side, int32_t index) { return side >= 0 && side <= 1 && index >= 0 && index < kStacksPerSide; }

// The wall a target stands for (s_wallTargets[i].wall) still stands.
bool WallStanding(const Battle& b, int32_t target) {
    return b.wallLevel[size_t(kWallTargets[size_t(target)].wall)] > 0;
}

// checkWin's test: in a quick combat after round 30 the battle is auto-resolved first (autoResolveCombat, again at
// every check), then combatIsOver.
std::optional<bool> CheckWin(Battle& b, LoopInputs& in, const CombatContext& c, Random& rng) {
    // HD.UI.Ext.CombatMgr bit 2 (checkWin's HiHook 0x475c20, handler 0x010b4f20): a quick finish past round 30 stops,
    // the round counter restarts at 1 (the battle goes on on the screen).
    HdQuickFinishCheckWin(HdQuickFinishState(), b);
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (b.field.hidden)
    if (b.field.hidden && b.turnNumber > kAutoResolveRound) {  // isQuickCombat: a visible battle is fought on
        AutoResolveInputs ar;
        ar.heroes = in.heroes;
        ar.cellSpecial = in.cellSpecial;
        ar.town = in.aiTown;
        if (!AutoResolveCombat(b, ar, c, rng)) return H3_REFUSED;
        if (in.trace) ++in.trace->autoResolved;
    }
    // not called here: combatManager::isWinner GOG 0x4658b0 - by design: on Over the caller runs the rest of
    // checkWin (battleOver, winner by isWinner for both sides, the retreat flags, doVictory) in FinishBattle
    // (battle_end.cpp) before any other state changes.

    // The rest of checkWin (the winner by combatManager::isWinner GOG 0x4658b0 for both sides, doVictory) is the
    // caller's: battle_end.cpp.
    // not called here: combatManager::doVictory GOG 0x477470 (the callers' FinishBattle on LoopStep::Over)
    return CombatIsOver(b);
}

}  // namespace

void ResetCycleTimers(Battle& b, uint32_t now, Random& rng) {
    // Inlined here: GameTime::get GOG 0x4f82e0 (the callers' read, passed as now: the view's clock when shown)
    b.heroFidgetTime = {now, now};
    for (int side = 0; side < kSides; ++side)
        for (int32_t i = 0; i < b.stackCount[size_t(side)] && i < kStacksPerSide; ++i) {
            BattleStack& s = b.stacks[size_t(side)][size_t(i)];
            const int32_t f = FidgetFrequency(s);
            // rng: GOG 0x479f7c 0x478b4d 0x4790ab 0x47921f 0x479329 0x4793fb 0x479547 0x4796bb 0x479b76 0x47a613
            // (resetCycleTimers and its inlined copies)
            if (f > 51) s.lastAnimationTime = now + uint32_t(2 * rng.Range(50, f) - f);
        }
}

bool CombatIsOver(const Battle& b) {
    for (int side = 0; side < kSides; ++side) {
        if (b.f132b2[size_t(side)] || b.f132b0[size_t(side)]) return true;
        bool any = false;
        for (int i = 0; i < kSideStacks && !any; ++i) {
            const BattleStack& s = b.stacks[size_t(side)][size_t(i)];
            any = s.type != -1 && !(s.info.flags & (uint32_t(kStackGone) | kSiegeWeapon));
        }
        if (!any) return true;
    }
    return false;
}

// combatManager::resetRound GOG 0x475ed0 (with finishCreaturePlacement written out).
bool ResetBattleRound(Battle& b, const CombatContext& c, Random& rng, LoopTrace* trace, LoopNet* net) {
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (Shown: the hidden field).
    // host: SpellEffectAtHex - combatManager::spellEffect GOG 0x496a10 (an expired obstacle's dispel effect).
    if (!Runs(b)) return false;
    ++b.turnNumber;
    if (b.tacticsPhase) {
        // GOG 0x475ef6..0x475f3b: a quick combat, or the acting stack (+0x132b8 / +0x132bc) the computer's - a
        // visible battle's computer side ends its placement here; a human side ends it with the bar's button.
        const std::optional<bool> computer = IsComputerAction(b);
        if (!computer) return false;
        if (*computer && (!b.anyActionTaken || b.turnNumber >= 3)) {
            // finishCreaturePlacement (inlined, GOG 0x475f62..0x475f99): the visible battle's window swaps the
            // placement bar for the control bar (TCombatWindow::endPlacementPhase GOG 0x4731f0), then resetRound.
            b.tacticsPhase = 0;
            b.currentMonSide = 1;
            b.currentMonIndex = 0;
            b.turnNumber = 0;
            if (trace) trace->placementEnded = true;
            if (Shown(b)) b.view->PlacementEnded();
            if (!ResetBattleRound(b, c, rng, trace, net)) return false;
            // A network game (GOG 0x475fa2): CEndPlacementPhaseMsg to the other side's machine (the send's result
            // is not read).
            if (net && b.options.network && net->transmit) net->transmit(EndPlacementPhaseMsg(), b.currentActiveSide);
            return true;
        }
    }
    if (trace) ++trace->roundsReset;
    if (!TurnOffHighlighter(b)) return false;
    b.anyActionTaken = 0;
    b.waitPhase = 0;
    b.vanish.fill(0);
    b.removeDeadCreatures = 0;
    b.castleAttackDone = 0;
    for (int side = 0; side < kSides; ++side) {
        b.heroReaction[size_t(side)] = b.heroReaction[size_t(kSides + side)] = 0;
        b.reactionPlayed[size_t(side)] = b.reactionPlayed[size_t(kSides + side)] = 0;
        b.spellsCast[size_t(side)] = 0;
        ++b.turnSinceLastEnchanter[size_t(side)];
        for (int i = 0; i < kSideStacks; ++i) {
            const StackRef r{int8_t(side), int8_t(i)};
            if (b.At(r).type != -1 && !ResetRound(b, r, c, rng)) return false;
        }
    }
    if (b.removeDeadCreatures && !MakeCreaturesVanish(b)) return false;
    for (size_t i = 0; i < b.obstacles.size(); ++i) {
        Battle::Obstacle& o = b.obstacles[i];
        if (o.duration <= 0) continue;
        if (--o.duration == 0) {
            if (!RemoveObstacle(b, int32_t(i))) return false;
            // A visible battle: the obstacle's dispel effect at its hex (spellEffect(effect, hex, 100, 0)).
            if (o.dispelEffect != -1 && Shown(b) &&
                !b.view->SpellEffectAtHex(o.dispelEffect, o.anchor, kEffectDelay, false))
                return false;
        }
    }
    // A visible battle out of the placement: the round's line in the log (GENERAL_TEXT_COMBAT_ROUND, kept).
    constexpr int32_t kTextRound = 413;
    if (!b.tacticsPhase && Shown(b)) {
        const std::string line = b.view->GeneralText(kTextRound);
        if (mod::HdPlus()) mod::NoteChange("wzx_HW: the round's number in the log");
        b.view->Message(mod::HdPlus() ? mod::RoundLine(line, b.turnNumber) : line, true, false);
    }
    b.activeStack = StackRef{};
    return true;
}

std::optional<bool> UpdateArmyLuckAndMorale(Battle& b, const LoopInputs& in, const CombatContext& c) {
    if ((b.hasArmyGroup[0] || b.hasArmyGroup[1]) && !in.luckWorld) return H3_REFUSED;
    for (int side = 0; side < kSides; ++side) {
        if (b.stackCount[size_t(side)] > kStacksPerSide) return H3_REFUSED;
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            BattleStack& s = b.stacks[size_t(side)][size_t(i)];
            const int32_t own = ControllingSide(s);
            if (own < 0 || own > 1) return H3_REFUSED;
            const game::HeroState* hero = b.field.heroes[size_t(own)];
            const game::HeroState* enemy = b.field.heroes[size_t(1 - own)];
            std::optional<int32_t> luck, morale;
            if (b.hasArmyGroup[size_t(own)]) {
                const TownBuildings* town = own ? in.town : nullptr;
                const int32_t* enemyGroup =
                    b.hasArmyGroup[size_t(1 - own)] ? b.armyGroupTypes[size_t(1 - own)].data() : nullptr;
                luck = GroupLuck(hero, town, enemy, enemyGroup, false, false, c, *in.luckWorld);
                morale = GroupMorale(b.armyGroupTypes[size_t(own)].data(), hero, town, enemy, enemyGroup, false,
                                     b.angelicAlliance[size_t(own)] != 0, false, c, *in.luckWorld);
                if (!luck || !morale) return H3_REFUSED;
            }
            SetLuck(s, hero, luck, enemy, b.field.specialTerrain, c);
            SetMorale(s, hero, morale, enemy, b.field.specialTerrain, c);
        }
    }
    return true;
}

std::optional<double> FirstAidFactor(const game::HeroState& h, const CombatContext& c) {
    const int8_t skill = h.secSkill[kFirstAidSkill];
    float f = c.constants->firstAid[size_t(int(skill) + kSignedByteBias)];
    if (skill > 0) {
        if (h.id < 0 || size_t(h.id) >= c.tables->specialties->size()) return H3_REFUSED;
        const game::HeroSpecialty& sp = (*c.tables->specialties)[size_t(h.id)];
        if (sp.type == Raw(SpecialtyType::Skill) && sp.bonusId == kFirstAidSkill)
            f = float((double(float(h.level)) * double(kLevelStep) + kOneD) * double(f));
    }
    return double(f) + kOneD;
}

std::optional<bool> AttackHex(Battle& b, StackRef self, int32_t hex, bool restoreFacing, const CombatContext& c,
                              Random& rng) {
    // Inlined here: army::offsetToFront GOG 0x445cd0 (the second hex: TurnStack's position +-1, SecondHex).
    BattleStack& s = b.At(self);
    s.targetSide = -1;
    s.targetIndex = -1;
    if (!OnField(hex)) return false;
    const StackRef target = CellStack(b, hex);
    if (target.Bad()) return H3_REFUSED;
    if (target.Null() || target == self) return false;
    b.activeStack = StackRef{};
    if (!TurnOffHighlighter(b)) return H3_REFUSED;
    s.targetSide = b.field.cellSide[size_t(hex)];
    s.targetIndex = b.field.cellIndex[size_t(hex)];
    s.destination = hex;
    const std::optional<bool> shoots = CanShoot(b, self, StackRef{}, c);
    if (!shoots) return H3_REFUSED;
    if (*shoots) {
        if (!RangeAttack(b, self, c, rng)) return H3_REFUSED;
    } else {
        const std::optional<int32_t> dir = DirectionToStack(b, s, s.position, target);
        if (!dir) return H3_REFUSED;
        if (*dir >= 0) {
            // army::needToTurn; a visible battle saves the battlefield and turns animated (setupAnimation, turn(1)).
            auto turnShown = [&] { return (!Shown(b) || b.view->SetupAnimation(self)) && TurnShown(b, self, true); };
            const bool turn = *dir < 6 && ((s.orientation == 0) != (*dir > 2));
            if (turn) {
                if (!turnShown()) return H3_REFUSED;
            } else {
                restoreFacing = false;
            }
            if (!MeleeAttack(b, self, *dir, c, rng)) return H3_REFUSED;
            if (!(b.At(self).info.flags & kStackGone) && restoreFacing && !turnShown()) return H3_REFUSED;
        }
    }
    b.activeStack = self;
    if (!CheckRebirth(b, rng)) return H3_REFUSED;
    return true;
}

int32_t HdPlusStackDistance(const BattleStack& a, const BattleStack& b) {
    const bool wideA = (a.info.flags & kDoubleWide) != 0, wideB = (b.info.flags & kDoubleWide) != 0;
    int32_t d = HexDistance(a.position, b.position);
    if (wideB) d = std::min(d, HexDistance(a.position, SecondHex(b)));
    if (wideA) d = std::min(d, HexDistance(SecondHex(a), b.position));
    if (wideA && wideB) d = std::min(d, HexDistance(SecondHex(a), SecondHex(b)));
    return d;
}

std::optional<std::vector<StackRef>> BerserkTargets(Battle& b, CombatSearch& s, StackRef self, const PathConstants& k,
                                                    const CombatContext& c) {
    const std::optional<bool> shoots = CanShoot(b, self, StackRef{}, c);
    if (!shoots) return H3_REFUSED;
    if (!*shoots && !SeedCombatPosition(b, s, self, -1, 0x7f, false, -1, k, c)) return H3_REFUSED;
    std::vector<StackRef> armies;
    int32_t closest = 0;
    for (int side = 0; side < kSides; ++side) {
        if (b.stackCount[size_t(side)] > kStacksPerSide) return H3_REFUSED;
        for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
            const StackRef t{int8_t(side), int8_t(i)};
            const BattleStack& target = b.At(t);
            if (target.info.flags & kStackGone) continue;
            if (t == self || target.type == kArrowTower) continue;
            int32_t value;
            if (*shoots) {
                // HD+'s LoHook 0x445305 (0x01097fc0): the nearest of both stacks' cells.
                value = mod::HdPlusBehind() ? HdPlusStackDistance(b.At(self), target)
                                            : HexDistance(b.At(self).position, target.position);
            } else {
                if (!OnField(target.position)) return H3_REFUSED;
                if (!b.availableLeft[size_t(target.position)]) continue;
                value = s.cells[size_t(target.position)].cost;
            }
            if (!armies.empty() && value > closest) continue;
            if (value < closest) armies.clear();
            armies.push_back(t);
            closest = value;
        }
    }
    return armies;
}

std::optional<bool> GoBerserk(Battle& b, CombatSearch& s, StackRef self, int32_t difficulty, const PathConstants& k,
                              const CombatContext& c, Random& rng) {
    const std::optional<std::vector<StackRef>> targets = BerserkTargets(b, s, self, k, c);
    if (!targets) return H3_REFUSED;
    if (targets->empty()) {
        b.nextAction = Raw(BattleAction::Nothing);
        return true;
    }
    const StackRef t = (*targets)[size_t(rng.Range(0, int32_t(targets->size()) - 1))];
    // Inlined here: army::enemyIsAdjacent GOG 0x4429f0 (CanShoot's EnemyAdjacentToHex on both hexes; canShoot is inlined)
    const std::optional<bool> shoots = CanShoot(b, self, StackRef{}, c);
    if (!shoots) return H3_REFUSED;
    if (*shoots) {
        b.nextAction = Raw(BattleAction::Shoot);
        b.nextActionGridIndex = b.At(t).position;
        if (mod::HdPlusBehind() && (b.At(t).info.flags & kDoubleWide)) {
            // HD+'s LoHook 0x4454fd (0x01098270): the half of a double-wide target nearer to the shooter, equally near
            // ones by Range(0, 1).
            const BattleStack& shooter = b.At(self);
            const int32_t second = SecondHex(b.At(t));
            int32_t toHead = HexDistance(shooter.position, b.At(t).position);
            int32_t toSecond = HexDistance(shooter.position, second);
            if (shooter.info.flags & kDoubleWide) {
                toHead = std::min(toHead, HexDistance(SecondHex(shooter), b.At(t).position));
                toSecond = std::min(toSecond, HexDistance(SecondHex(shooter), second));
            }
            if (toSecond < toHead || (toSecond == toHead && rng.Range(0, 1) == 1)) {
                b.nextActionGridIndex = second;
                mod::NoteChange("HD+: a berserk shooter's cell");
            }
        }
        const int32_t side = b.At(self).side;
        if (b.At(t).side == side) {
            if (side < 0 || side > 3) return H3_REFUSED;
            b.heroReaction[size_t(side)] = 1;
        }
        return true;
    }
    return BerserkAttack(b, s, self, t, difficulty, k, rng);
}

namespace {

constexpr int32_t kDemon = Raw(CreatureId::Demon);

// combatManager::findDemonicResurrectionTarget(side, hex) GOG 0x5a3e40: on a cell without obstacle bit 1 and without
// a stack, the corpses from the last back: the side's living creature whose other half (a double-wide corpse: the cell
// right of the head, or left of the tail) is free and unblocked. Null: none. nullopt: a read outside the cells.
std::optional<StackRef> DemonicTarget(const Battle& b, int32_t side, int32_t hex) {
    if (!OnField(hex)) return StackRef{};
    const BattleField& f = b.field;
    if (f.obstacleBits[size_t(hex)] & kObstacleBlocked) return StackRef{};
    if (f.cellSide[size_t(hex)] >= 0) return StackRef{};
    const DeadList& d = b.dead[size_t(hex)];
    // m_bodiesInHex unchecked (CMB-F06): an index past 14 reads the cell's next bytes (DeadRowByte).
    for (int32_t i = d.count - 1; i >= 0; --i) {
        const std::optional<int8_t> deadSide = DeadRowByte(b, hex, kDeadRowSide, i);
        if (!deadSide) return H3_REFUSED;
        if (*deadSide != side) continue;
        const std::optional<int8_t> slot = DeadRowByte(b, hex, kDeadRowSlot, i);
        if (!slot) return H3_REFUSED;
        // m_armies[side][slot] unchecked (GOG 0x5a3eac..0x5a3ecc): the flat index side * 21 + slot.
        const StackRef r = DeadStack(*deadSide, *slot);
        if (r.Bad()) return H3_REFUSED;
        if (!(b.At(r).info.flags & kAlive)) continue;
        auto blocked = [&](int32_t h) {
            return !OnField(h) || f.cellSide[size_t(h)] >= 0 || (f.obstacleBits[size_t(h)] & kObstacleBlocked);
        };
        const std::optional<int8_t> second = DeadRowByte(b, hex, kDeadRowSecond, i);
        if (!second) return H3_REFUSED;
        if (*second == 0) {
            if (!OnField(hex + 1)) return H3_REFUSED;
            if (blocked(hex + 1)) continue;
        }
        if (*second == 1) {
            if (!OnField(hex - 1)) return H3_REFUSED;
            if (blocked(hex - 1)) continue;
        }
        return r;
    }
    return StackRef{};
}

// combatManager::demonicResurrection(caster, target) GOG 0x5a7390: the corpse leaves its cells; demons of
// min(hit points * starting count, count * 50) / the demon's hit points (at most the starting count) are added on its
// hex for the caster's controlling side (attributes 0), taking its army slot (+0x5c). nullopt: no slot (a null read).
std::optional<bool> DemonicResurrection(Battle& b, StackRef caster, StackRef target, const CombatContext& c) {
    StopSoundsBefore(b);  // HD.TE's HiHook 0x5a76a0 (HD_SOD 0x01099d50)
    // A visible battle: Resurect.wav first.
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (Shown(b))
    const int32_t sample = Shown(b) ? b.view->PlaySound("Resurect.wav") : 0;
    // Inlined here: army::getResurrectionSize GOG 0x447330 (the pit lord's arm).
    const BattleStack& t = b.At(target);
    if (!RemoveCorpse(b, t.position, t.side, t.sideIndex)) return H3_REFUSED;
    if ((t.info.flags & kDoubleWide) && !RemoveCorpse(b, SecondHex(t), t.side, t.sideIndex)) return H3_REFUSED;
    const BattleStack& pit = b.At(caster);
    const int32_t life = t.info.hitPoints * t.startCount;
    int32_t raised = (life < pit.count * 50 ? life : pit.count * 50) / (*c.creatures)[size_t(kDemon)].hitPoints;
    if (raised > t.startCount) raised = t.startCount;
    const int32_t slot = t.slotIndex, hex = t.position;
    const int32_t side = ControllingSide(pit);
    if (side < 0 || side > 1) return H3_REFUSED;
    const std::optional<StackRef> demons =
        AddArmy(b, side, kDemon, raised, hex, 0, b.field.heroes[size_t(side)], c, true);  // fizzled in
    if (!demons || demons->Null()) return H3_REFUSED;
    b.At(*demons).slotIndex = slot;
    ResetLimitCreature(b);
    if (Shown(b)) {
        // The visible end: updateGrid(0, 1), a frame, the log's line (GENERAL_TEXT_UNDEAD_RISE_MANY / ONE_FORMAT 117 /
        // 118: the count and the demons' name for it), the sample waited for.
        constexpr int32_t kTextRiseMany = 117, kTextRiseOne = 118;
        BattleView& v = *b.view;
        if (!v.UpdateGrid(false, true)) return H3_REFUSED;
        v.DrawFrame(true, false, false, 0, true, false);
        v.Message(FormatGameText(v.GeneralText(raised != 1 ? kTextRiseMany : kTextRiseOne).c_str(), raised,
                                 v.StackName(*demons, raised).c_str()),
                  true, false);
        v.WaitSound(sample);
    }
    return true;
}

}  // namespace

std::optional<StackRef> DemonicResurrectionTarget(const Battle& b, int32_t side, int32_t hex) {
    return DemonicTarget(b, side, hex);
}

namespace {
std::optional<bool> CreatureCastBody(Battle& b, StackRef self, int32_t hex, LoopInputs& in, const CombatContext& c,
                                     Random& rng);
}  // namespace

// army::castSpell GOG 0x448260. A visible battle first saves the battlefield, turns the caster to the target cell and
// plays its cast frames (BattleView::CreatureCastFrames); the angle's inputs are taken before the turn: the cell's
// reference point less the caster's middle (army::midX: a two-hex stack's +-22 by its facing; midY: the reference
// point less half the image height, +0x16c).
std::optional<bool> CreatureCastSpell(Battle& b, StackRef self, int32_t hex, LoopInputs& in, const CombatContext& c,
                                      Random& rng) {
    const int32_t originalFacing = b.At(self).orientation;
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (Shown(b))
    if (Shown(b)) {
        const BattleStack& s = b.At(self);
        if (!OnField(hex) || !OnField(s.position)) return H3_REFUSED;  // m_cells[] read unchecked
        const int32_t targetX = b.squareX[size_t(hex)], targetY = b.squareY[size_t(hex)];
        int32_t myX = b.squareX[size_t(s.position)];
        if (s.info.flags & kDoubleWide) myX += s.orientation != 0 ? kHalfHexPx : -kHalfHexPx;
        const int32_t height = int32_t(s.resources[2]);
        const int32_t myY = b.squareY[size_t(s.position)] - height / 2;
        const bool shouldTurn = targetX > myX && s.orientation == 0;
        BattleView& v = *b.view;
        if (!v.SetupAnimation(self)) return H3_REFUSED;
        if (((targetX < myX && s.orientation == 1) || shouldTurn) && !TurnShown(b, self, true)) return H3_REFUSED;
        if (!v.CreatureCastFrames(self, targetX - myX, targetY - myY)) return H3_REFUSED;
    }
    const std::optional<bool> r = CreatureCastBody(b, self, hex, in, c, rng);
    if (!r || !Shown(b)) return r;
    // The visible end: the shoot sample waited for, the extent reset (s_nullLimits), the caster turned back.
    BattleView& v = *b.view;
    v.WaitSample(self, kSampleShoot);
    v.NullExtent();
    if (b.At(self).orientation != originalFacing && !TurnShown(b, self, true)) return H3_REFUSED;
    return r;
}

namespace {

std::optional<bool> CreatureCastBody(Battle& b, StackRef self, int32_t hex, LoopInputs& in, const CombatContext& c,
                                     Random& rng) {
    BattleStack& s = b.At(self);
    --s.info.spellCharges;
    auto cast = [&](int32_t spell, int32_t power) -> std::optional<bool> {
        if (!CastSpell(b, spell, hex, Caster::Creature, -1, 2, power, in.heroes, c, rng)) return H3_REFUSED;
        return true;
    };
    switch (s.type) {
    case kArchangel: {  // army::castResurrect (inlined)
        const int32_t side = ControllingSide(s);
        if (side < 0 || side > 1) return H3_REFUSED;
        const std::optional<StackRef> t = ResurrectionTarget(b, Raw(SpellId::Resurrection), side, hex, 1, c);
        if (!t) return H3_REFUSED;
        if (t->Null()) return true;
        const int32_t sample = Shown(b) ? b.view->PlaySound("Resurect.wav") : 0;
        if (!ResurrectTarget(b, *t, s.count * 100)) return H3_REFUSED;
        if (Shown(b)) b.view->WaitSound(sample);
        return true;
    }
    case kMasterGenie: {
        // Inlined here: army::castCaliphSpell GOG 0x447ee0
        if (!OnField(hex)) return true;
        const StackRef t = CellStack(b, hex);
        if (t.Bad()) return H3_REFUSED;
        if (t.Null()) return true;
        int count = 0;
        // The combat spells: Quicksand .. the last one before the creature abilities (Stone gaze).
        for (int32_t sp = Raw(SpellId::QuickSand); sp < Raw(SpellId::Stone); ++sp) {
            if (!((*c.spells)[size_t(sp)].flags & kCaliphSpellFlag)) continue;
            const std::optional<bool> useful = CreatureSpellUseful(b, sp, t, c);
            if (!useful) return H3_REFUSED;
            count += *useful;
        }
        if (count == 0) return true;
        int pick = rng.Range(1, count);  // rng: GOG 0x447f6e (army::castCaliphSpell)
        for (int32_t sp = Raw(SpellId::QuickSand); sp < Raw(SpellId::Stone); ++sp) {
            if (!((*c.spells)[size_t(sp)].flags & kCaliphSpellFlag)) continue;
            const std::optional<bool> useful = CreatureSpellUseful(b, sp, t, c);
            if (!useful) return H3_REFUSED;
            if (*useful && --pick == 0) return cast(sp, 6);
        }
        return true;
    }
    case kPitLord: {
        const int32_t side = ControllingSide(s);
        if (side < 0 || side > 1) return H3_REFUSED;
        const std::optional<StackRef> t = DemonicTarget(b, side, hex);
        if (!t) return H3_REFUSED;
        if (t->Null()) return true;
        return DemonicResurrection(b, self, *t, c);
    }
    case kOgreMage: return cast(Raw(SpellId::Bloodlust), 6);
    case kIceElemental: return cast(Raw(SpellId::ProtectionFromWater), 6);
    case kMagmaElemental: return cast(Raw(SpellId::ProtectionFromEarth), 6);
    case kStormElemental: return cast(Raw(SpellId::ProtectionFromAir), 6);
    case kEnergyElemental: return cast(Raw(SpellId::ProtectionFromFire), 6);
    case kFaerieDragon:
        if (!OnField(hex)) return true;
        return cast(s.faerieDragonSpell, s.count * 5);
    default: return true;
    }
}

}  // namespace

std::optional<int32_t> ChooseBallistaTarget(Battle& b, CombatSearch& s, int32_t targetGroup, int32_t averageDamage,
                                            int32_t difficulty, const PathConstants& k, const CombatContext& c) {
    if (targetGroup < 0 || targetGroup > 1 || b.stackCount[size_t(targetGroup)] > kStacksPerSide) return H3_REFUSED;
    const std::optional<AiParams> p = MakeAiParams(b, 1 - targetGroup, difficulty, c);
    if (!p) return H3_REFUSED;
    if (!FindAiTargets(b, s, targetGroup, StackRef{}, false, *p, difficulty, k, c)) return H3_REFUSED;
    int32_t best = 0, result = -1;
    auto scan = [&](bool killsOnly) -> bool {
        for (int32_t i = 0; i < b.stackCount[size_t(targetGroup)]; ++i) {
            const StackRef r{int8_t(targetGroup), int8_t(i)};
            const BattleStack& a = b.At(r);
            if (a.info.flags & kStackGone) continue;
            // As in keepAttack: a product, a quotient in HD's regenerated exe (ENG 0x41e39e / 0x41e4da: FixTurretBug).
            const int32_t damage =
                Ftol(mod::TowerReducedDamage(double(averageDamage), DefenderDamageReduction(a, true, c)));
            const std::optional<int32_t> loss =
                LossCombatValue(b, r, p->lowestAttack, p->lowestDefense, true, damage, killsOnly, c);
            if (!loss) return false;
            int32_t value = *loss;
            const bool cannotAttack =
                Incapacitated(a) || a.type == Raw(CreatureId::FirstAidTent) || a.type == Raw(CreatureId::AmmoCart);
            int32_t time = 6;
            if (!cannotAttack && a.aiTarget) {
                const std::optional<int32_t> t = AiTargetTimeAt(b, r, StackSpeed(a), c);
                if (!t) return false;
                time = *t;
            }
            value /= time > 5 ? 5 : time;
            if (value >= best) {
                result = i;
                best = value;
            }
        }
        return true;
    };
    if (!scan(p->killsOnly != 0)) return H3_REFUSED;
    if (!p->killsOnly || (result >= 0 && best > 0)) return result;
    if (!scan(false)) return H3_REFUSED;
    return result;
}

std::optional<bool> CheckGetAiMove(Battle& b, LoopInputs& in, const CombatContext& c, Random& rng, LoopTrace* trace) {
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side > 1) return H3_REFUSED;
    // Inlined here: game::isHuman GOG 0x4ce940 (the side's player id and its not-AI flag).
    const bool human = b.playerIds[size_t(side)] >= 0 && b.notAi[size_t(side)];
    // The two questions are the recorded answers (in.answers) or the host's dialog (DialogAnswers::ask):
    // host: DialogAnswers::Ask — formatString GOG 0x50c600 (the general text with the hero's name, the cost)
    // host: DialogAnswers::Ask — normalDialog GOG 0x4f6570 (type 2; the gold icon for the surrender offer)
    if (!b.tacticsPhase) {
        if (trace) ++trace->retreatChecks;
        const std::optional<bool> retreat = AiCheckRetreat(b, *in.search, *in.retreat, *in.path, c, rng);
        if (!retreat) return H3_REFUSED;
        bool proceed = *retreat;
        if (proceed && human) {
            // The human's hero is overwhelmed: retreat only with auto retreat on and the human's consent (a refusal
            // turns auto retreat off).
            if (b.autoRetreat) {
                if (!in.answers) return H3_REFUSED;
                const std::optional<bool> yes = in.answers->Ask(kTextRetreatOverwhelmed, side);
                if (!yes) return H3_REFUSED;
                if (!*yes) {
                    proceed = false;
                    b.autoRetreat = 0;
                }
            } else {
                proceed = false;
            }
        }
        if (proceed) {
            if (b.field.heroes[size_t(1 - side)] && b.field.heroes[size_t(side)]) {
                int32_t combatValue = 0;
                for (int32_t slot = 0; slot < kSideStacks; ++slot) {
                    const BattleStack& s = b.stacks[size_t(side)][size_t(slot)];
                    if (s.type < 0 || s.count <= 0) continue;
                    const std::optional<CreatureStats> row = CreatureStatsAt(c, s.type);  // the exe's row past the table (UI round 22)
                    if (!row) return H3_REFUSED;
                    combatValue += row->cost[Raw(content::Resource::Gold)] * s.count;
                }
                const std::optional<int32_t> cost = SurrenderCost(b, c);
                if (!cost) return H3_REFUSED;
                in.surrenderCost = *cost;
                // The offer to buy the army free: only the human is asked (the computer never surrenders).
                if (human && (!b.field.hasTown || side == 0)) {
                    const int32_t player = b.playerIds[size_t(side)];
                    if (!in.gold || player > kPlayers - 1) return H3_REFUSED;
                    if ((*in.gold)[size_t(player)] >= *cost + 2500 && combatValue > *cost + 2500) {
                        if (!in.answers) return H3_REFUSED;
                        const std::optional<bool> yes = in.answers->Ask(kTextSaveArmyPrompt, side, *cost);
                        if (!yes) return H3_REFUSED;
                        if (*yes) {
                            b.nextAction = Raw(BattleAction::Surrender);
                            b.nextActionExtra = *cost;
                            return true;
                        }
                    }
                }
            }
            b.nextAction = Raw(BattleAction::Retreat);
            return true;
        }
    }
    return DoCompAi(b, *in.search, in.retreat->difficulty, *in.path, c, rng);
}

namespace {

// combatManager::processFirstAid(tent): on a hex of the field the stack there has its top creature healed by up to
// Range(1, ftol(firstAidFactor * 25)); the tent is done.
std::optional<bool> ProcessFirstAid(Battle& b, StackRef tent, const CombatContext& c, Random& rng) {
    const int32_t hex = b.nextActionGridIndex;
    if (!OnField(hex)) return true;
    const StackRef t = CellStack(b, hex);
    if (t.Null() || t.Bad()) return H3_REFUSED;  // a null army read
    const game::HeroState* hero = Controller(b.At(tent), b.field);
    if (!hero) return H3_REFUSED;
    const std::optional<double> factor = FirstAidFactor(*hero, c);
    if (!factor) return H3_REFUSED;
    const int32_t most = rng.Range(1, Ftol(*factor * double(25.0f)));
    BattleStack& target = b.At(t);
    const int32_t healed = most < target.healthLost ? most : target.healthLost;
    target.healthLost -= healed;
    b.At(tent).info.flags |= kSkipsTurn;
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (Shown(b)); formatString GOG 0x50c600 (FormatGameText)
    if (Shown(b)) {
        // The visible part (GOG 0x478c5c..): Regener.wav, the log's line (GENERAL_TEXT_FIRST_AID_HEAL_FORMAT 415: the
        // tent's name, the target's, the hit points healed), the regeneration effect (79) over the target, the sample
        // waited for.
        constexpr int32_t kTextFirstAid = 415, kEffectRegeneration = Raw(MagicAnimation::Regenerate);
        BattleView& v = *b.view;
        const int32_t sample = v.PlaySound("Regener.wav");
        v.Message(FormatGameText(v.GeneralText(kTextFirstAid).c_str(), v.StackName(tent, -1).c_str(),
                                 v.StackName(t, -1).c_str(), healed),
                  true, false);
        if (!v.SpellEffect(kEffectRegeneration, t, kEffectDelay, false)) return H3_REFUSED;
        v.WaitSound(sample);
    }
    return true;
}

// combatManager::processMoveThenAttack: move to +0x40 (unless -1 or where it stands) and attack the hex +0x44; a
// harpy flies back; a stack that changed its facing turns back. Over: the battle ended on the way.
// ui only: the inlined resetMouse's inputManager::forceMouseMove GOG 0x4ecc00, mouseManager::setPointer GOG 0x50cca0
// ui only: and TCombatWindow::clearCombatMessages GOG 0x472bf0 - ResetMouse's BattleView::MouseReset (app/combat.cpp).
std::optional<LoopStep> ProcessMoveThenAttack(Battle& b, StackRef self, LoopInputs& in, const CombatContext& c,
                                              Random& rng) {
    BattleStack& s = b.At(self);
    const int32_t oldOrientation = s.orientation, oldHex = s.position;
    // Inlined here: game::isHuman GOG 0x4ce940 (resetMouse on the checkWin exit: the caller's ResetMouse, which
    // ProcessNextAction runs on every exit, reads the side's not-AI flag)
    if (!ResetCyclingCreatures(b)) return H3_REFUSED;
    s.hexesTraveled = 0;
    const int32_t dest = b.nextActionExtra;
    const bool moves = dest != -1 && oldHex != dest;
    if (!moves) {
        if (!(s.info.flags & kStackGone) && !AttackHex(b, self, b.nextActionGridIndex, false, c, rng))
            return H3_REFUSED;
        if (!ObstacleAttacksHere(b, self, in, c, rng)) return H3_REFUSED;
    } else {
        // Inlined here: army::moveTo GOG 0x445d10 (a thunk to simpleMove: SimpleMove).
        const std::optional<bool> moved = SimpleMove(b, *in.search, self, dest, false, c, *in.path, rng);
        if (!moved) return H3_REFUSED;
        if (*moved && !(b.At(self).info.flags & kStackGone) &&
            !AttackHex(b, self, b.nextActionGridIndex, false, c, rng))
            return H3_REFUSED;
    }
    BattleStack& a = b.At(self);
    a.hexesTraveled = 0;
    a.info.flags |= kSkipsTurn;
    if (moves && (a.type == kHarpy || a.type == kHarpyHag) && !(a.info.flags & kStackGone) && !Incapacitated(a) &&
        !SimpleMove(b, *in.search, self, oldHex, false, c, *in.path, rng))
        return H3_REFUSED;
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (the !Shown(b) test before setupAnimation)
    if (oldOrientation != b.At(self).orientation && !(b.At(self).info.flags & kStackGone) &&
        !((!Shown(b) || b.view->SetupAnimation(self)) && TurnShown(b, self, true)))  // setupAnimation, turn(1)
        return H3_REFUSED;
    const std::optional<bool> over = CheckWin(b, in, c, rng);
    if (!over) return H3_REFUSED;
    if (*over) return LoopStep::Over;
    CheckGoodMorale(b, b.currentMonSide, b.currentMonIndex, rng);
    ResetCycleTimers(b, Shown(b) ? b.view->Time() : (in.clock ? in.clock() : in.now),
                     mod::ShownStream(rng));  // timeGetTime: the screen's clock when shown
    return LoopStep::Continue;
}

}  // namespace

namespace {
std::optional<LoopStep> NextActionBody(Battle& b, bool automaticTurn, LoopInputs& in, const CombatContext& c,
                                       Random& rng, LoopTrace* trace);
}  // namespace

ActionObserver g_actionObserver = nullptr;

// Every exit of processNextAction but a failure ends with resetMouse (a human side's forced mouse move).
// ui only: resetMouse's inputManager::forceMouseMove GOG 0x4ecc00 - ResetMouse's BattleView::MouseReset (the host's).
std::optional<LoopStep> ProcessNextAction(Battle& b, bool automaticTurn, LoopInputs& in, const CombatContext& c,
                                          Random& rng, LoopTrace* trace) {
    // HD.UI.Ext.CombatMgr bit 2: processNextAction's HiHook 0x4786b0 (HD_SOD 0x010b3c20) keeps the screen's reach
    // display off while the action runs (combat/hd_quick_finish.h HdActionGuard).
    const HdActionGuard hdGuard(b);
    const bool told = g_actionObserver && b.nextAction != 0;
    if (told) g_actionObserver(b, false);
    const std::optional<LoopStep> r = NextActionBody(b, automaticTurn, in, c, rng, trace);
    if (told && g_actionObserver) g_actionObserver(b, true);
    if (r && *r != LoopStep::ShutDown) ResetMouse(b);  // shutDown(0) does not return
    if (r && *r == LoopStep::Continue && in.afterAction) in.afterAction();
    return r;
}

namespace {
std::optional<LoopStep> NextActionBody(Battle& b, bool automaticTurn, LoopInputs& in, const CombatContext& c,
                                       Random& rng, LoopTrace* trace) {
    (void)automaticTurn;  // only the UI reads it
    if (!Runs(b) || !ValidSlot(b.currentMonSide, b.currentMonIndex)) return H3_REFUSED;
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (Shown(b))
    if (Shown(b) && !b.view->ActionStart(b.nextAction != 0)) return H3_REFUSED;
    // A network battle of two human players: the machine in control seeds the action (sRand(GameTime::get())) and
    // sends it with the seed to the other side's machine (CCombatMainMsg); a failed send shuts the game down (the
    // host's). not ported: CLogFile::log 0x404df0 (empty in retail).
    if (in.net && b.thisNetHasControl && b.options.network && b.playerIds[0] >= 0 && b.playerIds[1] >= 0 && b.notAi[1] &&
        b.notAi[0]) {
        // Inlined here: game::isHuman GOG 0x4ce940 (b.notAi of both sides); sRand GOG 0x50c5f0 (rng.Seed)
        const int32_t seed = int32_t(in.net->time ? in.net->time() : 0);
        rng.Seed(uint32_t(seed));
        if (in.net->transmit &&
            !in.net->transmit(CombatMainMsg(b.nextAction, b.nextActionExtra, b.nextActionGridIndex, b.nextActionGridIndex2, seed),
                              b.currentActiveSide)) {
            // host: LoopNet::shutDown — shutDown GOG 0x4f3690 (the original exits: L2A-G2-1)
            if (in.net->shutDown) in.net->shutDown();
            return LoopStep::ShutDown;
        }
    }
    const StackRef cur{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)};
    std::optional<bool> over = CheckWin(b, in, c, rng);
    if (!over) return H3_REFUSED;
    if (*over) return LoopStep::Over;
    if (trace) trace->action = b.nextAction;
    bool next = false;
    auto morale = [&]() { CheckGoodMorale(b, b.currentMonSide, b.currentMonIndex, rng); };
    Random& shownRng = mod::ShownStream(rng);
    auto timers = [&](Random& draws) {
        ResetCycleTimers(b, Shown(b) ? b.view->Time() : (in.clock ? in.clock() : in.now), draws);
        if (trace) ++trace->cycleTimers;
    };
    switch (FromRaw<BattleAction>(b.nextAction)) {
    case BattleAction::CastSpell:
        b.anyActionTaken = 1;
        if (!ResetCyclingCreatures(b)) return H3_REFUSED;
        if (!CastSpell(b, b.nextActionExtra, b.nextActionGridIndex, Caster::Hero, b.nextActionGridIndex2, 0, 3,
                       in.heroes, c, rng))
            return H3_REFUSED;
        if (b.At(cur).count < 1) next = true;
        timers(shownRng);
        break;
    case BattleAction::Walk: {
        b.anyActionTaken = 1;
        if (!ResetCyclingCreatures(b)) return H3_REFUSED;
        // Inlined here: army::moveTo GOG 0x445d10 (a thunk to simpleMove: SimpleMove).
        if (!SimpleMove(b, *in.search, cur, b.nextActionGridIndex, true, c, *in.path, rng)) return H3_REFUSED;
        b.At(cur).hexesTraveled = 0;
        b.At(cur).info.flags |= kSkipsTurn;
        over = CheckWin(b, in, c, rng);
        if (!over) return H3_REFUSED;
        if (*over) return LoopStep::Over;
        morale();
        next = true;
        timers(shownRng);
        break;
    }
    case BattleAction::Defend: {
        BattleStack& s = b.At(cur);
        if (!(s.info.flags & (kSkipsTurn | kDefending))) {
            s.info.flags |= kSkipsTurn;
            if (!b.tacticsPhase && !(s.info.flags & kSiegeWeapon)) {
                s.info.flags |= kDefending;
                const int32_t bonus = s.info.defence * 20 / kPercentMax;
                s.unk4dc = uint32_t(bonus > 0 ? bonus : 1);
                // The line is formatted before combatMessage's quick-combat test (GOG 0x4797c6 / 0x479831): a hidden
                // battle formats it too, and type 150's name faults there (BT-Q8-2).
                if (s.type == kCreatureTypeLast) return H3_REFUSED;
                if (Shown(b)) {  // the log: "<the stack> defend(s) (+N defense)"
                    // Inlined here: formatString GOG 0x50c600 (FormatGameText; the wait line below too)
                    BattleView& v = *b.view;
                    v.Message(FormatGameText(v.GeneralText(s.count == 1 ? kTextDefendOne : kTextDefendMany).c_str(),
                                             v.StackName(cur, -1).c_str(), int32_t(s.unk4dc)),
                              true, false);
                }
            } else {
                s.unk4dc = 0;
            }
            s.info.defence += int32_t(s.unk4dc);
        }
        if (!ObstacleAttacksHere(b, cur, in, c, rng)) return H3_REFUSED;
        next = true;
        break;
    }
    case BattleAction::Retreat:
    case BattleAction::Surrender:
        if (Wears(b.field.heroes[0], kShacklesOfWar, c) || Wears(b.field.heroes[1], kShacklesOfWar, c)) {
            // The Shackles of War forbid it: a message naming the side's hero (GENERAL_TEXT 341 retreat, 342
            // surrender); no action is taken and the stack acts again.
            const game::HeroState* hero = b.field.heroes[size_t(b.currentActiveSide)];
            const int32_t text =
                b.nextAction == Raw(BattleAction::Retreat) ? kTextShacklesRetreat : kTextShacklesSurrender;
            if (Shown(b)) {
                // A visible battle shows the box here, inside the action switch (sprintf + normalDialog, GOG
                // 0x4795b6), before checkChangeSelector, updateArmyLuckAndMorale and resetMouse (BT2-A1).
                // The acting side without a hero (the shackles on the other's): sprintf gets m_name's offset as the
                // address (GOG 0x4795a7 add edx,23h): a text without %s runs on, a %s faults (AI-12 / COV-3 sweep).
                BattleView& v = *b.view;
                const std::string format = v.GeneralText(text);
                const std::optional<std::string> message =
                    hero ? std::optional<std::string>(FormatGameText(format.c_str(), game::HeroNameText(*hero).c_str()))
                         : FormatNullRecordField(format.c_str(), game::kHeroNameOffset);
                if (!message) return H3_REFUSED;  // the original faults reading the null hero's name
                if (!v.NoticeDialog(*message)) return H3_REFUSED;
                if (in.answers) in.answers->shown.push_back(text);
                break;
            }
            if (!hero) return H3_REFUSED;  // m_name of no hero (the hidden battle's host formats the text later)
            if (!in.answers) return H3_REFUSED;
            in.answers->Tell(text);  // a quick combat: the host shows it after the step (nothing is drawn)
            break;
        }
        b.anyActionTaken = 1;
        if (b.nextAction == Raw(BattleAction::Surrender)) {
            // Surrender: the gold changes hands between the sides' players (game +0x20ad0, 0x168 each).
            const int32_t side = b.currentActiveSide;
            const int32_t from = b.playerIds[size_t(side)], to = b.playerIds[size_t(1 - side)];
            if (!in.gold || from < 0 || from > kPlayers - 1 || to < 0 || to > kPlayers - 1)
                return H3_REFUSED;  // a player outside the array
            (*in.gold)[size_t(from)] -= b.nextActionExtra;
            (*in.gold)[size_t(to)] += b.nextActionExtra;
            b.f132b2[size_t(side)] = 1;
        } else {
            b.f132b0[size_t(b.currentActiveSide)] = 1;
        }
        timers(Random::ForShow(rng));  // HD+ leaves these two draws (0x478e79, 0x478fed) to the game's stream
        break;
    case BattleAction::WalkAttack: {
        b.anyActionTaken = 1;
        const std::optional<LoopStep> r = ProcessMoveThenAttack(b, cur, in, c, rng);
        if (!r) return H3_REFUSED;
        if (*r == LoopStep::Over) return LoopStep::Over;
        if (trace) ++trace->cycleTimers;
        next = true;
        break;
    }
    case BattleAction::Shoot: {
        b.anyActionTaken = 1;
        if (!ResetCyclingCreatures(b)) return H3_REFUSED;
        if (!AttackHex(b, cur, b.nextActionGridIndex, true, c, rng)) return H3_REFUSED;
        b.At(cur).info.flags |= kSkipsTurn;
        over = CheckWin(b, in, c, rng);
        if (!over) return H3_REFUSED;
        if (*over) return LoopStep::Over;
        if (b.At(cur).type != kArrowTower) {
            morale();
            if (!ObstacleAttacksHere(b, cur, in, c, rng)) return H3_REFUSED;
        }
        next = true;
        timers(shownRng);
        break;
    }
    case BattleAction::Wait:
        b.At(cur).info.flags |= kWaiting;
        // Formatted in a hidden battle too (GOG 0x47996e / 0x479a0a): type 150's name faults (BT-Q8-2).
        if (!b.tacticsPhase && b.At(cur).type == kCreatureTypeLast) return H3_REFUSED;
        if (!b.tacticsPhase && Shown(b)) {  // the log: "<the stack> wait(s)"
            BattleView& v = *b.view;
            v.Message(FormatGameText(v.GeneralText(b.At(cur).count == 1 ? kTextWaitOne : kTextWaitMany).c_str(),
                                     v.StackName(cur, -1).c_str()),
                      true, false);
        }
        if (!ObstacleAttacksHere(b, cur, in, c, rng)) return H3_REFUSED;
        next = true;
        break;
    case BattleAction::Catapult:
        if (!ResetCyclingCreatures(b)) return H3_REFUSED;
        b.anyActionTaken = 1;
        if (!AttackWall(b, cur, b.nextActionGridIndex, *in.ballistics, c.constants->wallColumns, rng))
            return H3_REFUSED;
        b.At(cur).info.flags |= kSkipsTurn;
        morale();
        next = true;
        timers(shownRng);
        break;
    case BattleAction::MonsterSpell:
        b.anyActionTaken = 1;
        if (!ResetCyclingCreatures(b)) return H3_REFUSED;
        if (!CreatureCastSpell(b, cur, b.nextActionGridIndex, in, c, rng)) return H3_REFUSED;
        b.At(cur).info.flags |= kSkipsTurn;
        morale();
        next = true;
        timers(shownRng);
        break;
    case BattleAction::FirstAidTent:
        if (!ProcessFirstAid(b, cur, c, rng)) return H3_REFUSED;
        next = true;
        break;
    case BattleAction::Nothing:
        b.At(cur).info.flags |= kSkipsTurn;
        next = true;
        break;
    default: break;
    }
    b.nextAction = 0;
    over = CheckWin(b, in, c, rng);
    if (!over) return H3_REFUSED;
    if (*over) return LoopStep::Over;
    TestRaiseDoor(b);
    if (next) {
        for (int round = 0;; ++round) {
            if (round == kMaxRoundResets) return H3_REFUSED;
            const std::optional<bool> found =
                NextArmy(b, true, in.heroes, *in.search, *in.retreat, *in.path, c, rng);
            if (!found) return H3_REFUSED;
            if (*found) break;
            if (!ResetBattleRound(b, c, rng, trace, in.net)) return H3_REFUSED;
        }
    }
    if (!CheckChangeSelector(b)) return H3_REFUSED;
    if (!UpdateArmyLuckAndMorale(b, in, c)) return H3_REFUSED;
    return LoopStep::Continue;
}
}  // namespace

namespace {

// combatManager::automateFirstAidTent: the first aid tent heals the most hurt stack of its side (the later one on a
// tie) or defends; a hurt stack and a human's turn (isComputerAction GOG 0x474bf0 false) with a controller who has
// First Aid: the human heals with it himself (not automated). nullopt: a null controller's skill read.
std::optional<bool> AutomateFirstAidTent(Battle& b, StackRef cur, const CombatContext& c) {
    const BattleStack& tent = b.At(cur);
    if (tent.type != kFirstAidTent) return false;
    const int32_t side = ControllingSide(tent);
    int32_t best = -1, bestDamage = 0;
    for (int32_t i = 0; i < b.stackCount[size_t(side)]; ++i) {
        const BattleStack& t = b.stacks[size_t(side)][size_t(i)];
        if (t.info.flags & (uint32_t(kSiegeWeapon) | kStackGone)) continue;
        if (t.healthLost == 0 || t.healthLost < bestDamage) continue;
        best = i;
        bestDamage = t.healthLost;
    }
    if (best < 0) {
        b.nextAction = Raw(BattleAction::Defend);
        return true;
    }
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 and game::isHuman GOG 0x4ce940 (IsComputerAction,
    // human.cpp: the hidden field first, the controlling side's not-AI flag last)
    const std::optional<bool> computer = IsComputerAction(b);
    if (!computer) return H3_REFUSED;
    if (!*computer) {
        const game::HeroState* hero = Controller(tent, b.field);
        if (!hero) return H3_REFUSED;  // a null controller's skill read
        if (hero->secSkill[kFirstAidSkill] > 0) return false;
    }
    (void)c;
    b.nextAction = Raw(BattleAction::FirstAidTent);
    b.nextActionGridIndex = b.stacks[size_t(side)][size_t(best)].position;
    b.nextActionExtra = -1;
    return true;
}

// combatManager::chooseArrowTowerAction: the town's archers (calcNumLevelArchers: 4 + the legal and built buildings;
// halved, rounded up, for the two small towers), chooseBallistaTarget(0, 10, archers * 6 / 2); a target is shot (7 at
// its hex), none: 12.
std::optional<bool> ChooseArrowTowerAction(Battle& b, StackRef cur, LoopInputs& in, const CombatContext& c) {
    if (!b.field.hasTown) return H3_REFUSED;  // calcNumLevelArchers on a null town
    game::TownState town;  // town::calcNumLevelArchers over the battle's town masks
    town.buildable = b.field.townLegal;
    town.built = b.field.townBuilt;
    int32_t archers = 0, archerLevel = 0;
    game::CalcNumLevelArchers(town, archers, archerLevel);
    if (b.At(cur).position != kKeepHex) archers = (archers + 1) / 2;
    const std::optional<int32_t> target =
        ChooseBallistaTarget(b, *in.search, 0, archers * 6 / 2, in.retreat->difficulty, *in.path, c);
    if (!target) return H3_REFUSED;
    if (*target < 0) {
        b.nextAction = Raw(BattleAction::Nothing);
        return true;
    }
    b.nextAction = Raw(BattleAction::Shoot);
    b.nextActionGridIndex = b.stacks[0][size_t(*target)].position;
    return true;
}

// The arrow tower's turn (automateTower, inlined in main): a fallen tower is gone (12); a human's tower in a visible
// battle is the player's (false); otherwise it chooses its target (chooseArrowTowerAction). nullopt: not reproduced.
std::optional<bool> AutomateTower(Battle& b, StackRef cur, LoopInputs& in, const CombatContext& c) {
    if (b.field.siege < kSiegeCitadel) return false;
    BattleStack& s = b.At(cur);
    if (s.type != kArrowTower) return false;
    int32_t wall;
    switch (s.position) {
    case kLowerTowerHex: wall = kSectionLowerTower; break;
    case kKeepHex: wall = kSectionKeep; break;
    case kUpperTowerHex: wall = kSectionUpperTower; break;
    default: return H3_REFUSED;  // the wall index is left uninitialised
    }
    if (b.wallLevel[size_t(wall)] == 0) {
        s.info.flags |= kStackGone;
        b.nextAction = Raw(BattleAction::Nothing);
        return true;
    }
    // isComputerAction GOG 0x474bf0 (true in a hidden battle): in a visible battle a human's tower (its hero has
    // Artillery, no auto combat) is aimed by the player - no automatic turn (uitest8: ours shot it automatically).
    const std::optional<bool> computer = IsComputerAction(b, cur);
    if (!computer) return H3_REFUSED;
    if (!*computer) return false;
    if (!ChooseArrowTowerAction(b, cur, in, c)) return H3_REFUSED;
    ResetMouse(b);  // combatManager::resetMouse GOG 0x478890 (nothing in a hidden battle)
    return true;
}

// combatManager::automateCatapult: nothing (12) without a castle or a standing target; with Ballistics the keep's
// drawbridge (3) when it stands; else, when walls 1, 2, 4, 5 stand and the hero has no Ballistics or all four stand,
// one of the weakest by Range(1, count); else the first standing tower of 3, 7, 0, 6, or the first standing target.
std::optional<bool> AutomateCatapult(Battle& b, StackRef cur, Random& rng) {
    const BattleStack& s = b.At(cur);
    if (s.type != kCatapult) return false;
    auto issue = [&](int32_t target) {
        b.nextAction = Raw(BattleAction::Catapult);
        b.nextActionGridIndex = kWallTargets[size_t(target)].targetHex;
        b.nextActionExtra = -1;
        return true;
    };
    if (b.field.siege == kSiegeNone) {
        b.nextAction = Raw(BattleAction::Nothing);
        return true;
    }
    int32_t target = 0;
    for (; target < kWallTargetCount; ++target)
        if (*ValidWallTarget(b, target)) break;
    if (target == kWallTargetCount) {
        b.nextAction = Raw(BattleAction::Nothing);
        return true;
    }
    const game::HeroState* hero = Controller(s, b.field);
    if (!hero) return H3_REFUSED;  // a null hero's skill read
    const int8_t skill = hero->secSkill[kBallisticsSkill];
    // A human's turn (isComputerAction GOG 0x474bf0 false) with Ballistics: the human aims the catapult himself.
    // Inlined here: combatManager::isQuickCombat GOG 0x46a4a0 (IsComputerAction's hidden-field test)
    const std::optional<bool> computer = IsComputerAction(b);
    if (!computer) return H3_REFUSED;
    if (!*computer && skill > 0) return false;
    if (skill > 0 && *ValidWallTarget(b, kTargetGate)) return issue(kTargetGate);
    static const int32_t kWalls[4] = {kTargetUpperWall, kTargetMidUpperWall, kTargetMidLowerWall, kTargetLowerWall};
    int32_t count = 0;
    for (int32_t w : kWalls) count += WallStanding(b, w);
    if (count > 0 && (skill == 0 || count == 4)) {
        int32_t weakest = 100;
        count = 0;
        for (int32_t w : kWalls) {
            const int32_t strength = b.wallLevel[size_t(kWallTargets[size_t(w)].wall)];
            if (strength <= 0 || strength > weakest) continue;
            if (strength < weakest) count = 0;
            ++count;
            weakest = strength;
        }
        int32_t choice = rng.Range(1, count);
        int index = 0;
        for (; index < 4; ++index)
            if (b.wallLevel[size_t(kWallTargets[size_t(kWalls[index])].wall)] == weakest && --choice == 0) break;
        // Every standing wall above 100 hit points (an edited WALLS.TXT): weakest stays 100, sRandom(1, 0) is drawn and
        // the loop ends at 4; walls[4] reads the .rdata word after the table (GOG 0x63d55c: 0), the target issued
        // (OU-3).
        constexpr int32_t kWordAfterWalls = 0;
        return issue(size_t(index) == std::size(kWalls) ? kWordAfterWalls : kWalls[index]);
    }
    static const int32_t kTowers[4] = {kTargetGate, kTargetKeep, kTargetUpperTower, kTargetLowerTower};
    for (int32_t t : kTowers)
        if (*ValidWallTarget(b, t)) return issue(t);
    for (target = 0; target < kWallTargetCount; ++target)
        if (*ValidWallTarget(b, target)) break;
    return issue(target);
}

}  // namespace

// CCombatMainMsg's constructor (inlined into processNextAction) and CEndPlacementPhaseMsg's: the header's sender is
// -1 until the session stamps it.
std::vector<uint8_t> CombatMainMsg(int32_t action, int32_t extra, int32_t grid, int32_t grid2, int32_t seed) {
    std::vector<uint8_t> m(0x28, 0);
    const int32_t header[5] = {-1, 0, LoopNet::kRsCombatMain, 0x28, 0};
    const int32_t body[5] = {action, extra, grid, grid2, seed};
    std::memcpy(m.data(), header, sizeof header);
    std::memcpy(m.data() + 0x14, body, sizeof body);
    return m;
}
std::vector<uint8_t> EndPlacementPhaseMsg() {
    std::vector<uint8_t> m(0x14, 0);
    const int32_t header[5] = {-1, 0, LoopNet::kRsCombatEndPlacement, 0x14, 0};
    std::memcpy(m.data(), header, sizeof header);
    return m;
}

SodSpDefend& SodSpDefendAll() {
    static SodSpDefend d;
    return d;
}

void SodSpDefend::Apply(Battle& b) {
    if (!armed || !mod::SodSpLoaded() || mod::Multiplayer()) return;
    if (b.turnNumber != round) {
        *this = {};
        return;
    }
    constexpr int32_t kDefend = 3;
    if (b.nextAction == 0 && b.localHuman[size_t(b.currentActiveSide & 1)]) b.nextAction = kDefend;
}

std::optional<LoopStep> CombatMain(Battle& b, LoopInputs& in, const CombatContext& c, Random& rng, LoopTrace* trace) {
    if (!Runs(b) || !ValidSlot(b.currentMonSide, b.currentMonIndex)) return H3_REFUSED;
    const StackRef cur{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)};
    bool automatic = false;
    if (!b.tacticsPhase && b.nextAction == 0 && b.thisNetHasControl) {
        const std::optional<bool> tent = AutomateFirstAidTent(b, cur, c);
        if (!tent) return H3_REFUSED;
        automatic = *tent;
        const std::optional<bool> tower = AutomateTower(b, cur, in, c);
        if (!tower) return H3_REFUSED;
        const std::optional<bool> catapult = AutomateCatapult(b, cur, rng);
        if (!catapult) return H3_REFUSED;
        automatic = automatic || *tower || *catapult;
        if (trace && automatic) ++trace->automated;
    }
    const std::optional<bool> over = CheckWin(b, in, c, rng);
    if (!over) return H3_REFUSED;
    if (*over) return LoopStep::Over;
    // The network's part of main (a shown battle without an automatic turn): one message of the session - the other
    // machine's action (taken with its seed: straight to process_action), a chat line, the end of the placement, a
    // dropped player; then, without control, only the window's messages (processCombatMsg).
    // not ported: CLogFile::log 0x404df0 (empty in retail).
    bool received = false;
    if (in.net && !b.field.hidden && !automatic) {
        const std::vector<uint8_t> m = in.net->getRemoteData ? in.net->getRemoteData() : std::vector<uint8_t>();
        if (m.size() >= 0x14) {
            auto i32 = [&m](size_t at) {
                int32_t v = 0;
                if (at + 4 <= m.size()) std::memcpy(&v, m.data() + at, 4);
                return v;
            };
            switch (i32(8)) {
            case LoopNet::kRsCombatMain:
                b.nextAction = i32(0x14);
                b.nextActionExtra = i32(0x18);
                b.nextActionGridIndex = i32(0x1c);
                b.nextActionGridIndex2 = i32(0x20);
                rng.Seed(uint32_t(i32(0x24)));  // sRand(combatMsg->m_seed)
                received = true;
                break;
            case LoopNet::kRsChat:
                if (in.net->receiveChat && m.size() > 0x14 && m.back() == 0)
                    in.net->receiveChat(reinterpret_cast<const char*>(m.data()) + 0x14, i32(0));
                break;
            case LoopNet::kRsCombatEndPlacement:
                if (!in.net->endPlacement || !in.net->endPlacement()) return H3_REFUSED;
                if (mod::HdPlus()) {  // HD+'s LoHook 0x473e97 (HD_SOD 0x01099aa0): main returns 1 here
                    mod::NoteChange("HD+: main ends after the end of the placement");
                    return LoopStep::Continue;
                }
                break;
            case LoopNet::kRsPlayerDropped:
                if (in.net->playerDrop && in.net->playerDrop(uint32_t(i32(0x14)))) return LoopStep::Exit;
                break;
            default:
                break;
            }
        }
        if (!received && !b.thisNetHasControl) {
            if (!in.human || !in.human()) return H3_REFUSED;  // return processCombatMsg(msg)
            return LoopStep::Continue;
        }
    }
    // getCurrentArmy() again: RS_COMBAT_END_PLACEMENT's nextArmy may have moved to another stack (uitest8: ours tested
    // the stack of main's start).
    if (!ValidSlot(b.currentMonSide, b.currentMonIndex)) return H3_REFUSED;
    const StackRef acting{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)};
    if (!received && b.thisNetHasControl && b.At(acting).spellDuration[kSpellBerserk] != 0) {
        if (trace) ++trace->berserk;
        if (!GoBerserk(b, *in.search, acting, in.retreat->difficulty, *in.path, c, rng)) return H3_REFUSED;
        const std::optional<bool> done = CheckWin(b, in, c, rng);
        if (!done) return H3_REFUSED;
        if (*done) return LoopStep::Over;
    }
    if (b.nextAction == 0) {
        // isComputerAction(): always in a hidden battle; a visible one asks the human otherwise.
        const std::optional<bool> computer = b.field.hidden ? std::optional<bool>(true) : IsComputerAction(b);
        if (!computer) return H3_REFUSED;
        if (*computer) {
            if (!CheckGetAiMove(b, in, c, rng, trace)) return H3_REFUSED;
        } else {
            if (!in.human || !in.human()) return H3_REFUSED;
        }
        SodSpDefendAll().Apply(b);
        if (b.nextAction == 0) return LoopStep::Continue;
    }
    if (in.trace) ++in.trace->nextActions;
    return ProcessNextAction(b, automatic, in, c, rng, trace);
}

}  // namespace h3::combat
