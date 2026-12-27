#include "app/control/battle_look.h"

#include <algorithm>
#include <array>
#include <cstdlib>

#include "h3/combat/human.h"

namespace app::control {

using namespace h3::combat;

namespace {
constexpr int kFieldWidth = 800, kFieldHeight = 556;
constexpr int kHexRowsShown = kHexCount / kHexColumns;

const std::array<std::vector<PixelPoint>, kHexCount>& HexPixels() {
    static const auto* const pixels = [] {
        auto* p = new std::array<std::vector<PixelPoint>, kHexCount>();
        for (int y = 0; y < kFieldHeight; y += 2)
            for (int x = 0; x < kFieldWidth; x += 2) {
                const int32_t hex = GridIndex(x, y);
                if (hex >= 0 && hex < kHexCount) (*p)[size_t(hex)].push_back({x, y});
            }
        return p;
    }();
    return *pixels;
}

bool OnTheField(const BattleStack& s) {
    return s.count > 0 && !(s.info.flags & kStackGone) && s.position >= 0 && s.position < kHexCount;
}

bool Jousts(const BattleStack& s) {
    return s.type == Raw(CreatureId::Cavalier) || s.type == Raw(CreatureId::Champion);
}

Range KillRange(const BattleStack& s, const Range& damage) {
    return {KillsOf(s, damage.low), KillsOf(s, damage.high)};
}

// The answer of a stack that was hit: from what is left of it.
Range Retaliation(const Battle& b, StackRef self, StackRef target, const Range& kills, const CombatContext& c) {
    const BattleStack& me = b.At(self);
    BattleStack left = b.At(target);
    if ((me.info.flags & kNoRetaliation) || left.retaliations <= 0 || Incapacitated(left) ||
        (left.info.flags & kSiegeWeapon))
        return {};
    const int32_t before = left.count;
    Range r;
    left.count = before - kills.high;
    if (left.count > 0)
        if (const auto d = DamageRange(left, me, false, 0, c)) r.low = d->low;
    left.count = before - kills.low;
    if (left.count > 0)
        if (const auto d = DamageRange(left, me, false, 0, c)) r.high = d->high;
    return r;
}
}  // namespace

std::optional<PixelPoint> HexPixel(int hex) {
    if (hex < 0 || hex >= kHexCount) return std::nullopt;
    const std::vector<PixelPoint>& all = HexPixels()[size_t(hex)];
    if (all.empty()) return std::nullopt;
    long sx = 0, sy = 0;
    for (const PixelPoint& p : all) sx += p.first, sy += p.second;
    const int cx = int(sx / long(all.size())), cy = int(sy / long(all.size()));
    return *std::min_element(all.begin(), all.end(), [&](const PixelPoint& a, const PixelPoint& c) {
        return std::abs(a.first - cx) + std::abs(a.second - cy) < std::abs(c.first - cx) + std::abs(c.second - cy);
    });
}

int32_t KillsOf(const BattleStack& s, int32_t damage) {
    if (s.info.flags & kClone) return damage > 0 ? s.count : 0;
    if (s.info.hitPoints <= 0) return 0;
    return std::min(s.count, (damage + s.healthLost) / s.info.hitPoints);
}

std::optional<Range> DamageRange(const BattleStack& s, const BattleStack& target, bool shooting, int32_t steps,
                                 const CombatContext& c) {
    const auto d = DamagePreview(s, &target, shooting, steps, c);
    if (!d) return std::nullopt;
    return Range{d->first, d->second};
}

Battle AsActing(const Battle& b, StackRef stack) {
    Battle copy = b;
    copy.view = nullptr;
    copy.field.hidden = false;
    copy.autoCombat = 0;
    copy.thisNetHasControl = 1;
    copy.currentMonSide = stack.side;
    copy.currentMonIndex = stack.index;
    copy.currentActiveSide = stack.side;
    copy.notAi = {1, 1};
    copy.localHuman = {1, 1};
    copy.options.goSolo = 0;
    return copy;
}

std::optional<int32_t> CommandAt(const Battle& b, int hex, const PathConstants& k, const CombatContext& c) {
    Battle copy = AsActing(b, StackRef{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)});
    copy.tacticsPhase = b.tacticsPhase;
    CombatContext quiet = c;
    quiet.field = &copy.field;
    CombatSearch search;
    return GetCommand(copy, search, hex, k, quiet);
}

StackOrders OrdersOf(const Battle& b, StackRef stack, const PathConstants& k, const CombatContext& c) {
    StackOrders out;
    if (stack.Null() || stack.Bad() || stack.index < 0 || stack.index >= kStacksPerSide || !OnTheField(b.At(stack)))
        return out;
    Battle copy = AsActing(b, stack);
    CombatContext quiet = c;
    quiet.field = &copy.field;
    CombatSearch search;
    out.ok = true;
    std::vector<StackRef> seen;
    for (int hex = 0; hex < kHexCount; ++hex) {
        const std::optional<int32_t> command = GetCommand(copy, search, hex, k, quiet);
        if (!command) {
            out.ok = false;
            continue;
        }
        if (*command == kCommandWalk || *command == kCommandFly) {
            out.moves.push_back(hex);
            continue;
        }
        const bool shot = *command == kCommandShoot || *command == kCommandShootPenalty;
        if (!shot && *command != kCommandAttack && *command != kCommandFirstAid && *command != kCommandCreatureSpell)
            continue;
        const StackRef target = CellStack(copy, hex);
        TargetOrder order;
        order.hex = hex;
        order.command = *command;
        if (!target.Null() && !target.Bad()) {
            if (std::find(seen.begin(), seen.end(), target) != seen.end() && *command != kCommandAttack) continue;
            seen.push_back(target);
            order.target = target;
            const BattleStack& me = copy.At(stack);
            const BattleStack& it = copy.At(target);
            if (shot) {
                if (const auto d = DamageRange(me, it, true, 0, quiet)) order.damage = *d;
                order.kills = KillRange(it, order.damage);
            } else if (*command == kCommandAttack) {
                if (!SetCombatDirections(copy, search, hex, k, quiet).value_or(false)) {
                    // (The answer only says whether the pointer changed.)
                }
                for (const int32_t from : copy.combatDirections[1]) {
                    if (from < 0 || from >= kHexCount) continue;
                    if (std::any_of(order.from.begin(), order.from.end(),
                                    [&](const AttackFrom& f) { return f.hex == from; }))
                        continue;
                    AttackFrom f;
                    f.hex = from;
                    f.steps = HexDistance(me.position, from);
                    if (const auto d = DamageRange(me, it, false, Jousts(me) ? f.steps : 0, quiet)) f.damage = *d;
                    f.kills = KillRange(it, f.damage);
                    order.from.push_back(f);
                }
                if (order.from.empty()) continue;
                order.damage = order.from[0].damage;
                order.kills = order.from[0].kills;
                order.retaliation = Retaliation(copy, stack, target, order.kills, quiet);
            }
        }
        out.targets.push_back(std::move(order));
    }
    return out;
}

std::optional<PixelPoint> AttackPixel(const Battle& b, int hex, int from, const PathConstants& k,
                                      const CombatContext& c) {
    if (hex < 0 || hex >= kHexCount) return std::nullopt;
    Battle copy = AsActing(b, StackRef{int8_t(b.currentMonSide), int8_t(b.currentMonIndex)});
    CombatContext quiet = c;
    quiet.field = &copy.field;
    CombatSearch search;
    const std::optional<int32_t> command = GetCommand(copy, search, hex, k, quiet);
    if (!command || *command != kCommandAttack) return std::nullopt;
    if (!SetCombatDirections(copy, search, hex, k, quiet)) return std::nullopt;
    // The middle of the pixels that give the cell: away from the angles beside it.
    std::vector<PixelPoint> good;
    for (const PixelPoint& p : HexPixels()[size_t(hex)]) {
        if (!CheckSetMouseDirection(copy, p.first, p.second, hex)) return std::nullopt;
        if (copy.lastMoveToIndex == from) good.push_back(p);
    }
    if (good.empty()) return std::nullopt;
    long sx = 0, sy = 0;
    for (const PixelPoint& p : good) sx += p.first, sy += p.second;
    const int cx = int(sx / long(good.size())), cy = int(sy / long(good.size()));
    return *std::min_element(good.begin(), good.end(), [&](const PixelPoint& a, const PixelPoint& d) {
        return std::abs(a.first - cx) + std::abs(a.second - cy) < std::abs(d.first - cx) + std::abs(d.second - cy);
    });
}

std::vector<std::string> FieldMap(const Battle& b) {
    std::vector<std::string> rows;
    for (int y = 0; y < kHexRowsShown; ++y) {
        std::string row;
        for (int x = 0; x < kHexColumns; ++x) {
            const int hex = y * kHexColumns + x;
            const StackRef r = CellStack(b, hex);
            if (!r.Null() && !r.Bad() && r.index >= 0)
                row += StackLetter(r);
            else
                row += HexBlocked(b, hex).value_or(true) ? '#' : '.';
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

}  // namespace app::control
