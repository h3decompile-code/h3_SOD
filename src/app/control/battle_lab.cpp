#include "app/control/battle_lab.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <tuple>

#include "app/control/battle_look.h"
#include "h3/combat/human.h"
#include "h3/combat/movement.h"
#include "h3/core/refusal.h"
#include "h3/game/game_ids.h"

namespace app::control {

using namespace h3::combat;

namespace {
constexpr int32_t kActWait = 8, kActDefend = 3;
int32_t TailOffset(const BattleStack& s) { return s.orientation != 0 ? 1 : -1; }  // the other half of a wide stack
constexpr int32_t kFidget = 1, kStanding = 2;  // battle_loop.cpp's cs_fidget, cs_standing

// How a play-out chooses an order: each number is compared with one throw of 0..1, in this order.
constexpr double kCastUpTo = 0.3, kFoeUpTo = 0.65, kWaitUpTo = 0.72, kDefendUpTo = 0.8, kOwnUpTo = 0.88, kOwnUpToHolding = 0.95;
constexpr double kStrikeFromHere = 0.7;   // without moving, where it can
constexpr double kEdgeColumn = 0.6;       // a walk to the field's edge column of our side
constexpr double kHoldWaits = 0.9;        // the first round of `hold` 2
constexpr double kTakesPoorBlow = 0.6;    // a blow whose score is at most kPoorScore
constexpr int32_t kPoorScore = 2;
constexpr int kOwnTries = 4, kGuessTries = 6, kNewOrders = 8;
constexpr int kRefusalsWithoutPlay = 2000, kStepsPerPlay = 4000;
// The worth of a play-out's end: 1 is a win without losses.
constexpr double kNotAllShare = 0.2, kPaidLossShare = 0.3;
constexpr double kUntried = 9;            // above every worth: an order not tried yet goes first
constexpr double kThrows = 4294967296.0;  // the dice's values
// A plan's code: act, + kNestFirst for "wait to the round's end, then go to the nest".
constexpr int32_t kNestFirst = 10, kActStay = 2;

struct Key {
    int kind = 0;  // Kind
    int32_t hex = -1, from = -1, spell = -1;
    bool operator<(const Key& o) const { return std::tie(kind, hex, from, spell) < std::tie(o.kind, o.hex, o.from, o.spell); }
};
enum Kind { kClick, kStrike, kWait, kDefend, kCast, kComputer };

// One order in the tree: open loop, the dice of the way here are averaged over.
struct Node {
    std::map<Key, std::unique_ptr<Node>> next;
    int32_t visits = 0, wins = 0, clean = 0, command = 0;
    double sum = 0;
};

// The battle's observers and nothing else of the game are off while the copies run.
struct Quiet {
    ActionObserver told = g_actionObserver;
    h3::RandomObserver* drawn = h3::Random::observer;
    h3::Random* shown = h3::Random::shown;
    Quiet() { g_actionObserver = nullptr, h3::Random::observer = nullptr, h3::Random::shown = nullptr; }
    ~Quiet() { g_actionObserver = told, h3::Random::observer = drawn, h3::Random::shown = shown; }
};

struct Copy {
    Battle b;
    std::array<h3::game::HeroState, kSides> heroes;
    std::array<int32_t, h3::game::kPlayerCount> gold{};
    DialogAnswers answers;
    CombatSearch search;
    LoopInputs in;
    CombatContext c;
    h3::Random rng;

    Copy(const Battle& from, const LoopInputs& loop, const CombatContext& context, uint32_t seed)
        : b(from), in(loop), c(context) {
        b.view = nullptr;
        b.field.hidden = true;
        b.autoCombat = 0;
        b.autoRetreat = 0;
        b.nextAction = 0;
        for (size_t s = 0; s < kSides; ++s) {
            if (!loop.heroes[s]) continue;
            heroes[s] = *loop.heroes[s];
            in.heroes[s] = &heroes[s];
            b.field.heroes[s] = &heroes[s];
        }
        if (loop.gold) gold = *loop.gold, in.gold = &gold;
        in.search = &search;
        in.answers = &answers;
        in.human = nullptr;
        in.net = nullptr;
        in.trace = nullptr;
        in.afterAction = nullptr;
        in.clock = nullptr;
        c.field = &b.field;
        for (auto& side : b.stacks)  // no stack fidgets where nobody looks
            for (BattleStack& s : side)
                if (s.animation == kFidget) s.animation = kStanding, s.animationFrame = 0;
        rng.Seed(seed);
    }
    // A hidden battle's flier keeps the cells it has left (the original's removeArmyFromGrid is in the visible branch of
    // army::flyTo); in the battle the player sees they are free.
    void FreeLeftCells() {
        for (int32_t h = 0; h < kHexCount; ++h) {
            const int32_t side = b.field.cellSide[size_t(h)], index = b.field.cellIndex[size_t(h)];
            if (side < 0 || side > 1 || index < 0 || index >= kSideStacks) continue;
            const BattleStack& s = b.stacks[size_t(side)][size_t(index)];
            if (s.position == h || ((s.info.flags & kDoubleWide) && s.position + TailOffset(s) == h)) continue;
            b.field.cellSide[size_t(h)] = b.field.cellIndex[size_t(h)] = b.field.cellSecondHex[size_t(h)] = -1;
        }
    }
    StackRef Acting() const { return {int8_t(b.currentMonSide), int8_t(b.currentMonIndex)}; }
};

// The questions a click asks need a battle on the screen (AsActing's).
struct Shown {
    Battle& b;
    int32_t control;
    explicit Shown(Battle& battle) : b(battle), control(battle.thisNetHasControl) {
        b.field.hidden = false;
        b.thisNetHasControl = 1;
    }
    ~Shown() { b.field.hidden = true, b.thisNetHasControl = control; }
};

bool Alive(const BattleStack& s) {
    return s.count > 0 && !(s.info.flags & kStackGone) && !(s.info.flags & kSiegeWeapon) && s.position >= 0 &&
           s.position < kHexCount;
}

class Lab {
public:
    Lab(const Battle& b, const LoopInputs& in, const CombatContext& c, const LabSetup& s)
        : root_(b), in_(in), c_(c), set_(s), dice_(s.seed), us_(b.currentActiveSide) {
        for (int i = 0; i < kSideStacks; ++i) {
            const BattleStack& mine = b.stacks[size_t(us_)][size_t(i)];
            const BattleStack& its = b.stacks[size_t(1 - us_)][size_t(i)];
            count_[size_t(i)] = Alive(mine) ? mine.count : 0;
            if (size_t(i) < s.start.size()) count_[size_t(i)] = s.start[size_t(i)];
            weight_[size_t(i)] = size_t(i) < s.weights.size() ? s.weights[size_t(i)] : double(mine.info.hitPoints);
            total_ += weight_[size_t(i)] * count_[size_t(i)];
            if (Alive(its)) theirs_ += double(its.count) * its.info.hitPoints;
        }
    }

    LabResult Run() {
        const Quiet quiet;
        LabResult out;
        Node root;
        const auto end = std::chrono::steady_clock::now() + std::chrono::milliseconds(set_.ms);
        while (std::chrono::steady_clock::now() < end && (!set_.plays || out.plays < set_.plays)) {
            h3::refusal::Clear();
            if (!Play(root)) {
                if (out.refusal.empty()) out.refusal = h3::refusal::FirstText();
                if (++out.refused > kRefusalsWithoutPlay && !out.plays) break;
                continue;
            }
            ++out.plays;
        }
        out.states = states_;
        out.wins = root.wins, out.clean = root.clean;
        out.value = root.visits ? root.sum / root.visits : 0;
        for (const auto& [k, n] : root.next) {
            if (!n->visits) continue;
            LabOrder o;
            o.hex = k.hex, o.from = k.from, o.spell = k.spell;
            o.visits = n->visits, o.wins = n->wins, o.clean = n->clean, o.value = n->sum / n->visits;
            switch (k.kind) {
            case kWait: o.kind = "wait"; break;
            case kDefend: o.kind = "defend"; break;
            case kCast: o.kind = "cast"; break;
            case kComputer: o.kind = "computer"; break;
            case kStrike: o.kind = "attack"; break;
            default:
                o.kind = n->command == kCommandWalk || n->command == kCommandFly ? "move"
                         : n->command == kCommandCreatureSpell                  ? "creature_spell"
                         : n->command == kCommandFirstAid                       ? "heal"
                                                                                : "shoot";
            }
            out.orders.push_back(o);
        }
        std::sort(out.orders.begin(), out.orders.end(), [](const LabOrder& a, const LabOrder& d) { return a.visits > d.visits; });
        return out;
    }

private:
    int Pick(int n) { return int(dice_() % uint32_t(n)); }
    double Chance() { return double(dice_()) / kThrows; }

    // The order given to the copy; false: not to be had there.
    bool Give(Copy& p, const Key& k, int32_t* command) {
        Battle& b = p.b;
        if (command) *command = 0;
        switch (k.kind) {
        case kWait:
            if (b.waitPhase) return false;  // those who have waited act now
            b.nextAction = kActWait, b.nextActionExtra = -1;
            return true;
        case kDefend:
            b.nextAction = kActDefend, b.nextActionExtra = -1;
            return true;
        case kComputer:
            return true;  // CombatMain asks the computer when no action is chosen
        case kCast: {
            const h3::game::HeroState* h = b.field.heroes[size_t(us_)];
            if (!h || b.spellsCast[size_t(us_)] || !h->availableSpells[k.spell]) return false;
            const Shown shown(b);
            SpellClicks clicks;
            clicks.hexes = {k.hex};
            if (!InitiateSpell(b, k.spell, false, clicks, &p.answers, p.c, p.rng).value_or(false) || !b.nextAction) {
                b.nextAction = 0;
                return false;
            }
            return true;
        }
        default: break;
        }
        const Shown shown(b);
        const std::optional<int32_t> what = GetCommand(b, p.search, k.hex, *p.in.path, p.c);
        if (!what) return false;
        if (command) *command = *what;
        b.lastCellIndex = k.hex;
        if (k.kind == kStrike) {
            if (*what != kCommandAttack || !SetCombatDirections(b, p.search, k.hex, *p.in.path, p.c)) return false;
            if (std::find(b.combatDirections[1].begin(), b.combatDirections[1].end(), k.from) == b.combatDirections[1].end())
                return false;
            b.lastMoveToIndex = k.from;
        } else if (*what != kCommandWalk && *what != kCommandFly && *what != kCommandShoot && *what != kCommandShootPenalty &&
                   *what != kCommandFirstAid && *what != kCommandCreatureSpell) {
            return false;
        }
        return DoCommand(b, *what).value_or(false) && b.nextAction != 0;
    }

    // An order out of the air, the likely ones more often.
    Key Think(Copy& p) {
        Battle& b = p.b;
        const BattleStack& me = b.At(p.Acting());
        const double r = Chance();
        Key k;
        if (!set_.spells.empty() && !b.spellsCast[size_t(us_)] && r < kCastUpTo) {
            k.kind = kCast;
            k.spell = set_.spells[size_t(Pick(int(set_.spells.size())))];
            static constexpr int kNear[] = {17, 18, 17, 18, 16, 19, 1, 2, 0, -17, 34};
            if (!set_.casts.empty()) k.hex = set_.casts[size_t(Pick(int(set_.casts.size())))];
            else k.hex = me.position + kNear[Pick(int(std::size(kNear)))];
            return k;
        }
        if (r < kFoeUpTo) {  // an enemy: from the first cell offered, or any
            std::array<StackRef, kSideStacks> foes;
            int n = 0;
            for (int i = 0; i < kSideStacks; ++i)
                if (Alive(b.stacks[size_t(1 - us_)][size_t(i)])) foes[size_t(n++)] = {int8_t(1 - us_), int8_t(i)};
            if (n) {
                k.hex = b.At(foes[size_t(Pick(n))]).position;
                const Shown shown(b);
                const std::optional<int32_t> what = GetCommand(b, p.search, k.hex, *p.in.path, p.c);
                if (what && *what == kCommandAttack && SetCombatDirections(b, p.search, k.hex, *p.in.path, p.c)) {
                    k.kind = kStrike;
                    std::vector<int32_t> from;
                    for (int32_t f : b.combatDirections[1])
                        if (f >= 0 && f < kHexCount) from.push_back(f);
                    if (!from.empty()) {
                        const auto stay = std::find(from.begin(), from.end(), me.position);
                        if (stay == from.end() && !set_.moves.empty()) return Key{kDefend};
                        k.from = stay != from.end() && (!set_.moves.empty() || Chance() < kStrikeFromHere) ? me.position : from[size_t(Pick(int(from.size())))];
                        return k;
                    }
                } else if (what && (*what == kCommandShoot || *what == kCommandShootPenalty)) {
                    return k;
                }
            }
        }
        if (r < kWaitUpTo) return Key{kWait};
        if (r < kDefendUpTo) return Key{kDefend};
        if (r < (set_.hold ? kOwnUpToHolding : kOwnUpTo)) {  // one of our own: a creature's spell, first aid
            for (int t = 0; t < kOwnTries; ++t) {
                const BattleStack& s = b.stacks[size_t(us_)][size_t(Pick(kSideStacks))];
                if (!Alive(s)) continue;
                const Shown shown(b);
                const std::optional<int32_t> what = GetCommand(b, p.search, s.position, *p.in.path, p.c);
                if (what && (*what == kCommandCreatureSpell || *what == kCommandFirstAid)) return Key{kClick, s.position};
            }
            return Key{set_.hold || set_.own ? kDefend : kComputer};
        }
        k.kind = kClick;
        if (!set_.moves.empty()) {
            k.hex = set_.moves[size_t(Pick(int(set_.moves.size())))];
            return k;
        }
        const int row = Pick(11);
        k.hex = row * kHexColumns + (Chance() < kEdgeColumn ? (us_ == 0 ? 1 : kHexColumns - 2) : 1 + Pick(kHexColumns - 2));
        return k;
    }

    bool Placed(Copy& p) {
        for (int i = 0; i < kSideStacks && size_t(i) < set_.place.size(); ++i)
            if (set_.place[size_t(i)] >= 0 && Alive(p.b.stacks[size_t(us_)][size_t(i)]) &&
                !RemoveFromGrid(p.b, {int8_t(us_), int8_t(i)}))
                return false;
        for (int i = 0; i < kSideStacks && size_t(i) < set_.place.size(); ++i) {
            const int32_t hex = set_.place[size_t(i)];
            BattleStack& s = p.b.stacks[size_t(us_)][size_t(i)];
            if (hex < 0 || !Alive(s)) continue;
            if (hex >= kHexCount || p.b.field.cellSide[size_t(hex)] >= 0 || !PlaceInGrid(p.b, {int8_t(us_), int8_t(i)}, hex))
                return false;
            s.position = hex;
        }
        return true;
    }

    // Holding the line: nobody leaves its cell.
    bool Hold(Copy& p) {
        Battle& b = p.b;
        const BattleStack& me = b.At(p.Acting());
        const int32_t blow = me.count * (me.info.damageLow + me.info.damageHigh) / 2;
        const bool out = set_.hold == 2 && !(me.info.flags & kShooter);
        const size_t slot = size_t(p.Acting().index);
        const int32_t home = slot < set_.place.size() && set_.place[slot] >= 0 ? set_.place[slot] : root_.stacks[size_t(us_)][slot].position;
        if (set_.hold == 2 && b.turnNumber <= std::max(1, root_.turnNumber) && Chance() < kHoldWaits && Give(p, Key{kWait}, nullptr)) return true;
        b.nextAction = 0;
        const bool roam = out && Chance() < 0.7;
        Key best;
        double score = -1;
        bool shoots = false;
        for (int i = 0; i < kSideStacks; ++i) {
            const BattleStack& it = b.stacks[size_t(1 - us_)][size_t(i)];
            if (!Alive(it)) continue;
            Key k{kClick, it.position};
            bool shot = false;
            {
                const Shown shown(b);
                const std::optional<int32_t> what = GetCommand(b, p.search, k.hex, *p.in.path, p.c);
                if (!what) continue;
                shot = *what == kCommandShoot || *what == kCommandShootPenalty;
                if (!shot) {
                    if (*what != kCommandAttack || !SetCombatDirections(b, p.search, k.hex, *p.in.path, p.c)) continue;
                    k.kind = kStrike, k.from = me.position;
                    if (roam) {
                        std::vector<int32_t> from;
                        for (int32_t f : b.combatDirections[1])
                            if (f >= 0 && f < kHexCount) from.push_back(f);
                        if (from.empty()) continue;
                        k.from = std::find(from.begin(), from.end(), home) != from.end() ? home : from[size_t(Pick(int(from.size())))];
                    } else if (std::find(b.combatDirections[1].begin(), b.combatDirections[1].end(), k.from) == b.combatDirections[1].end())
                        continue;
                }
            }
            // What the blow kills first, then the most hurt.
            const int32_t top = it.info.hitPoints - it.healthLost;
            const double worth = (top <= blow ? 2.0 : 0.0) + double(it.healthLost) / it.info.hitPoints + 0.5 * Chance();
            if (worth > score) score = worth, best = k, shoots = shot;
        }
        if (score >= 0 && (shoots || score > kPoorScore || Chance() < kTakesPoorBlow) && Give(p, best, nullptr)) return true;
        b.nextAction = 0;
        if (out && home != me.position && Give(p, Key{kClick, home}, nullptr)) return true;
        b.nextAction = 0;
        for (int t = 0; t < kGuessTries; ++t) {
            const BattleStack& s = b.stacks[size_t(us_)][size_t(Pick(kSideStacks))];
            if (!Alive(s)) continue;
            const Key k{kClick, s.position};
            std::optional<int32_t> what;
            {
                const Shown shown(b);
                what = GetCommand(b, p.search, s.position, *p.in.path, p.c);
            }
            if (what && *what == kCommandCreatureSpell && Give(p, k, nullptr)) return true;
            b.nextAction = 0;
        }
        return Give(p, Key{kDefend}, nullptr);
    }

    // CombatMain asks the computer when no action is chosen; its hero may not cast below the floor.
    void Computer(Copy& p) {
        if (!Affordable(p, 0)) p.b.spellsCast[size_t(us_)] = 1;
        p.b.nextAction = 0;
    }

    // A quick hand for the rest of the battle.
    bool Rollout(Copy& p) {
        if (set_.hold) return Hold(p);
        if (Chance() < set_.computer && set_.spells.empty()) {
            Computer(p);
            return true;
        }
        for (int t = 0; t < kGuessTries; ++t) {
            const Key k = Think(p);
            if (k.kind == kCast && !Affordable(p, k.spell)) continue;
            if (Give(p, k, nullptr)) return true;
            p.b.nextAction = 0;
        }
        return Give(p, Key{kDefend}, nullptr);
    }

    static int32_t Health(const BattleStack& s) { return s.count * s.info.hitPoints - s.healthLost; }

    // The plan's order for this turn; `asked`: the last round whose wall was thought of.
    void Planned(Copy& p, int32_t& asked) {
        Battle& b = p.b;
        const BattleStack& me = b.At(p.Acting());
        const size_t at = size_t(b.turnNumber - root_.turnNumber) * 3;
        const bool in = at + 2 < set_.plan.size();
        if (!in && set_.planThenComputer) return Computer(p);
        const int32_t wall = in ? set_.plan[at] : 0, code = in ? set_.plan[at + 2] : 0, act = code % kNestFirst;
        if (code >= kNestFirst && !b.waitPhase) {  // the round's end first: the wall and the flight then
            if (Give(p, Key{kWait}, nullptr)) return;
            b.nextAction = 0;
        }
        const int32_t nest = in && set_.plan[at + 1] ? set_.plan[at + 1] : me.position;
        if (asked != b.turnNumber) {
            asked = b.turnNumber;
            if (wall && !set_.spells.empty() && Affordable(p, 0) &&
                Give(p, Key{kCast, nest + kHexColumns + wall - 1, -1, set_.spells[0]}, nullptr))
                return;
            b.nextAction = 0;
        }
        if (nest != me.position && (code >= kNestFirst || !b.waitPhase)) {
            if (Give(p, Key{kClick, nest}, nullptr)) return;
            b.nextAction = 0;
        }
        if (act == 1 && Give(p, Key{kWait}, nullptr)) return;
        if (act != kActStay) {
            const int32_t blow = me.count * me.info.damageLow;
            Key best;
            int32_t score = 0;
            for (int i = 0; i < kSideStacks; ++i) {
                const BattleStack& it = b.stacks[size_t(1 - us_)][size_t(i)];
                if (!Alive(it)) continue;
                const int32_t health = Health(it), worth = health <= blow * 3 / 2 ? 100000 + health : act == 3 ? 100000 - health : 0;
                if (worth <= score) continue;
                const Key k{kStrike, it.position, me.position};
                const Shown shown(b);
                const std::optional<int32_t> what = GetCommand(b, p.search, k.hex, *p.in.path, p.c);
                if (!what || *what != kCommandAttack || !SetCombatDirections(b, p.search, k.hex, *p.in.path, p.c)) continue;
                if (std::find(b.combatDirections[1].begin(), b.combatDirections[1].end(), k.from) == b.combatDirections[1].end())
                    continue;
                best = k, score = worth;
            }
            if (score && Give(p, best, nullptr)) return;
            b.nextAction = 0;
        }
        Give(p, Key{kDefend}, nullptr);
    }

    // The floor is checked after the cast (the cost depends on the enemy): a play below it does not count as a win.
    bool Affordable(const Copy& p, int32_t) const {
        const h3::game::HeroState* h = p.b.field.heroes[size_t(us_)];
        return h && h->spellPoints > set_.manaFloor;
    }

    double Judge(const Copy& p, bool over, bool* won, bool* clean) const {
        double left = 0, foes = 0;
        bool all = true, any = false;
        for (int i = 0; i < kSideStacks; ++i) {
            const BattleStack& mine = p.b.stacks[size_t(us_)][size_t(i)];
            const int32_t n = Alive(mine) ? std::min(mine.count, count_[size_t(i)]) : 0;
            left += weight_[size_t(i)] * n;
            all = all && n >= count_[size_t(i)];
            any = any || n > 0;
            const BattleStack& its = p.b.stacks[size_t(1 - us_)][size_t(i)];
            if (Alive(its)) foes += double(its.count) * its.info.hitPoints - its.healthLost;
        }
        const h3::game::HeroState* h = p.b.field.heroes[size_t(us_)];
        const bool paid = !h || h->spellPoints >= set_.manaFloor;
        *won = over && any && foes <= 0 && paid;
        *clean = *won && all;
        if (*won) return 1.0 - set_.loss * (total_ > 0 ? 1.0 - left / total_ : 0.0) - (all ? 0.0 : kNotAllShare * set_.loss);
        return paid ? kPaidLossShare * (1.0 - foes / std::max(1.0, theirs_)) : 0.0;
    }

    bool Play(Node& root) {
        Copy p(root_, in_, c_, dice_());
        if (!Placed(p)) return false;
        std::vector<Node*> path{&root};
        Node* at = &root;
        bool over = false;
        int32_t asked = -1;
        int turns = 0;
        int32_t cast = 0, b0 = -1;
        for (int step = 0; step < kStepsPerPlay && p.b.turnNumber < root_.turnNumber + set_.rounds; ++step) {
            const StackRef cur = p.Acting();
            if (p.b.currentActiveSide == us_ && !cur.Null() && !cur.Bad() && !p.b.nextAction &&
                !(p.b.At(cur).info.flags & kSiegeWeapon)) {
                // The turn goes on after the hero's spell.
                const int32_t spells = b0 == p.b.turnNumber ? int32_t(p.b.spellsCast[size_t(us_)]) : 0;
                if (set_.next == 1 && turns && (spells == cast || b0 != p.b.turnNumber)) break;
                ++turns, cast = p.b.spellsCast[size_t(us_)], b0 = p.b.turnNumber;
                if (!set_.plan.empty()) {
                    Planned(p, asked);
                } else if (at) {
                    at = Descend(p, *at);
                    if (at) {
                        path.push_back(at);
                        if (!at->visits) at = nullptr;  // a new order: from here on by a quick hand
                    }
                } else {
                    Rollout(p);
                }
            }
            const std::optional<LoopStep> o = CombatMain(p.b, p.in, p.c, p.rng);
            if (!o) return false;
            p.FreeLeftCells();
            if (*o == LoopStep::Continue) continue;
            over = true;
            break;
        }
        bool won = false, clean = false;
        if (set_.next) ++states_[Told(p.b)];
        const double v = Judge(p, over, &won, &clean);
        for (Node* n : path) ++n->visits, n->sum += v, n->wins += won, n->clean += clean;
        return true;
    }

    static std::string Told(const Battle& b) {
        std::string t = "r" + std::to_string(b.turnNumber);
        for (int side = 0; side < kSides; ++side)
            for (int i = 0; i < kSideStacks; ++i) {
                const BattleStack& s = b.stacks[size_t(side)][size_t(i)];
                if (!Alive(s)) continue;
                t += " " + std::string(1, char((side ? 'a' : 'A') + i)) + std::to_string(s.count) + "-" + std::to_string(s.healthLost) + "@" + std::to_string(s.position);
            }
        return t;
    }

    Node* Descend(Copy& p, Node& n) {
        // A few orders at first, more as the node is visited.
        const size_t wide = size_t(4 + (set_.hold ? 0.9 : 2.0) * std::sqrt(double(n.visits)));
        if (n.next.size() < wide)
            for (int t = 0; t < kNewOrders; ++t) {
                const Key k = Think(p);
                if (n.next.count(k) || (k.kind == kCast && !Affordable(p, k.spell))) continue;
                int32_t command = 0;
                if (!Give(p, k, &command)) {
                    p.b.nextAction = 0;
                    continue;
                }
                auto& made = n.next[k];
                made = std::make_unique<Node>();
                made->command = command;
                return made.get();
            }
        std::vector<std::pair<double, std::pair<const Key*, Node*>>> best;
        for (const auto& [k, m] : n.next)
            best.push_back({m->visits ? m->sum / m->visits + set_.explore * std::sqrt(std::log(double(n.visits) + 1) / m->visits)
                                      : kUntried,
                            {&k, m.get()}});
        std::sort(best.begin(), best.end(), [](const auto& a, const auto& b) { return a.first > b.first; });
        for (const auto& e : best) {
            if (e.second.first->kind == kCast && !Affordable(p, e.second.first->spell)) continue;
            if (Give(p, *e.second.first, nullptr)) return e.second.second;
            p.b.nextAction = 0;
        }
        Give(p, Key{kDefend}, nullptr);
        return nullptr;
    }

    std::map<std::string, int32_t> states_;
    const Battle& root_;
    const LoopInputs& in_;
    const CombatContext& c_;
    const LabSetup& set_;
    std::mt19937 dice_;
    int32_t us_;
    std::array<int32_t, kSideStacks> count_{};
    std::array<double, kSideStacks> weight_{};
    double total_ = 0, theirs_ = 0;
};
}  // namespace

LabResult SearchBattle(const Battle& b, const LoopInputs& in, const CombatContext& c, const LabSetup& setup) {
    if (b.currentActiveSide < 0 || b.currentActiveSide > 1 || b.tacticsPhase) return {};
    return Lab(b, in, c, setup).Run();
}

}  // namespace app::control
