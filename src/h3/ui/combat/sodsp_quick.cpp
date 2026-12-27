// The logic of SoD_SP's quick spells (sodsp_quick.h).
#include "h3/ui/combat/sodsp_quick.h"

#include "h3/adv/hero_magic.h"
#include "h3/combat/cast_spell.h"
#include "h3/core/refusal.h"
#include "h3/mod/sodsp_state.h"
#include "h3/save/sodsp_save.h"
#include "h3/ui/combat/combat_view.h"

namespace h3::ui {

namespace {

using combat::Battle;
using combat::BattleStack;
using combat::StackRef;
using content::ArtifactId;
using content::SpellId;

enum : int32_t {
    kQuicksand = Raw(SpellId::QuickSand), kLandMine = Raw(SpellId::LandMine), kForceField = Raw(SpellId::ForceField),
    kFireWall = Raw(SpellId::FireWall), kEarthquake = Raw(SpellId::Earthquake), kFrostRing = Raw(SpellId::FrostRing),
    kFireball = Raw(SpellId::Fireball), kInferno = Raw(SpellId::Inferno), kMeteorShower = Raw(SpellId::MeteorShower),
    kDeathRipple = Raw(SpellId::DeathRipple), kDestroyUndead = Raw(SpellId::DestroyUndead),
    kArmageddon = Raw(SpellId::Armageddon), kDispel = Raw(SpellId::Dispel), kBerserk = Raw(SpellId::Berserk),
    kForgetfulness = Raw(SpellId::Forgetfulness), kSacrifice = Raw(SpellId::Sacrifice),
    kMagicMirror = Raw(SpellId::MagicMirror),
    kFireShield = Raw(SpellId::FireShield), kAntiMagic = Raw(SpellId::AntiMagic),
    kDisruptingRay = Raw(SpellId::DisruptingRay), kShield = Raw(SpellId::Shield), kCure = Raw(SpellId::Cure),
    kBless = Raw(SpellId::Bless), kSlow = Raw(SpellId::Slow), kTeleport = Raw(SpellId::Teleport),
    kFireElemental = Raw(SpellId::FireElemental), kAirElemental = Raw(SpellId::AirElemental),
};
constexpr int32_t kAdvanced = 2, kExpert = 3;
constexpr uint32_t kSpellInCombat = 1, kSpellAtOneStack = 0x10, kSpellMassAtExpert = 0x40, kSpellFriendly = 0x800;
constexpr uint32_t kStackShoots = 4, kStackAlive = 0x10, kStackUndead = 0x40000, kStackImmuneToMagic = 0x4000;
constexpr int32_t kLastColumn = 15;

// The stacks as the DLL keeps them in a slot: army records of the combat manager.
constexpr uint32_t kStacksAt = 0x54cc, kStackSize = 0x548;

char RowLetter(int32_t hex) { return char('A' + hex / combat::kHexColumns); }
int32_t Column(int32_t hex) { return hex % combat::kHexColumns; }
bool OnField(int32_t hex) { return hex >= 0 && hex < combat::kHexCount; }

StackRef StackAt(const Battle& b, int32_t hex) {
    if (!OnField(hex) || b.field.cellSide[size_t(hex)] < 0) return {};
    const StackRef r = combat::CellStack(b, hex);
    return r.Bad() ? StackRef{} : r;
}

// The stack of a slot's cell as the shading reads it. A slot without a cell (-1) reads "cell -1": its side and stack
// (+0x18, +0x19) fall into the grid's shades, so an unshaded grid gives the first stack of the attacker.
StackRef SlotStack(const Battle& b, int32_t hex) {
    if (hex != -1) return StackAt(b, hex);
    constexpr size_t kSideByte = 101, kSlotByte = 102;
    const StackRef r{int8_t(b.gridShade[kSideByte]), int8_t(b.gridShade[kSlotByte])};
    return r.Bad() ? StackRef{} : r;
}

// The spells that take one stack below the expert level and a whole side at it.
bool SideAtExpert(int32_t spell) {
    if (spell >= kShield && spell <= kCure)
        return spell != kFireShield && spell != kAntiMagic && spell != kMagicMirror;
    return spell >= kBless && spell <= kSlow && spell != kDisruptingRay;
}

// The switch 0x10009458: the spells the game's own order takes over, whatever the slot's target.
bool WithoutTarget(int32_t spell, int32_t mastery) {
    switch (spell) {
    case kQuicksand: case kLandMine: case kEarthquake: case kDeathRipple: case kDestroyUndead: case kArmageddon:
    case kSacrifice: case kTeleport:
        return true;
    case kForgetfulness: return mastery >= kAdvanced;
    default: break;
    }
    if (spell >= kFireElemental && spell <= kAirElemental) return true;
    return (SideAtExpert(spell) || spell == kDispel) && mastery == kExpert;
}

bool Wears(const game::HeroState* h, ArtifactId id, const combat::CombatContext& c) {
    return h && game::WearsArtifact(*h, Raw(id), *c.tables);
}

// The two cells of a stack.
void AddStack(std::vector<int32_t>& cells, const BattleStack& s) {
    cells.push_back(s.position);
    if (s.info.flags & combat::kDoubleWide) cells.push_back(combat::SecondHex(s));
}

template <class Fits>
void AddStacks(std::vector<int32_t>& cells, const Battle& b, int32_t side, Fits&& fits) {
    const auto& stacks = b.stacks[size_t(side)];
    for (const BattleStack& s : stacks)
        if (s.sideIndex < b.stackCount[size_t(side)] && s.count != 0 && fits(s)) AddStack(cells, s);
}

std::string SpellName(int32_t spell, const combat::CombatContext& c, const QuickNames& names) {
    if (spell == -1) return names.none;
    return spell >= 0 && size_t(spell) < c.spells->size() ? (*c.spells)[size_t(spell)].name : std::string();
}

std::string StackName(const BattleStack& s, const QuickNames& names) {
    constexpr int32_t kOne = 1, kMany = 2;
    return names.creature ? names.creature(s.type, s.count > 1 ? kMany : kOne) : std::string();
}

// " - {C7}" and " - {name} @ {C7}", with the code page's em dash.
std::string AtCell(int32_t hex) { return FormatText(" \x97 {\"%c%d\"}", RowLetter(hex), Column(hex)); }
std::string AtStack(const BattleStack& s, const QuickNames& names) {
    return FormatText(" \x97 {\"%s\"} @ {\"%c%d\"}", StackName(s, names).c_str(), RowLetter(s.position),
                      Column(s.position));
}

const BattleStack* StackOf(const Battle& b, StackRef r) { return r.Null() || r.Bad() ? nullptr : &b.At(r); }

}  // namespace

SodSpQuickTexts& SodSpQuickText() {
    static SodSpQuickTexts t;
    return t;
}

int32_t& SodSpArmedSpell() {
    static int32_t spell = -1;
    return spell;
}

void SodSpArmSpell(int32_t spell, const std::vector<game::SpellInfo>& spells) {
    const size_t number = size_t(spell) & 0xff;  // the low byte is tested, the whole number kept
    SodSpArmedSpell() = number < spells.size() && (spells[number].flags & kSpellInCombat) ? spell : -1;
}

std::optional<std::string> SodSpBookDigit(int32_t slot, const std::vector<game::SpellInfo>& spells) {
    int32_t& armed = SodSpArmedSpell();
    if (armed == -1 || slot < 0 || slot >= kQuickSlots) return std::nullopt;
    const int32_t spell = armed;
    armed = -1;
    QuickSlot q = GetQuickSlot(slot);
    q.spell = spell;
    SetQuickSlot(slot, q);
    return FormatText(SodSpQuickText().setSpell.c_str(), QuickDigit(slot), spells[size_t(spell)].name.c_str(),
                      QuickDigit(slot));
}

void ForgetQuickTarget(int32_t slot) {
    QuickSlot q = GetQuickSlot(slot);
    q.hex = -1;
    q.stack = {};
    SetQuickSlot(slot, q);
}

namespace {
constexpr int32_t kSlotDwords = mod::SodSpSession::kQuickSlotDwords, kSlotStack = kSlotDwords - 1;
}  // namespace

QuickSlot GetQuickSlot(int32_t slot) {
    const int32_t* q = mod::SodSpSessionState().quickSpells.data() + kSlotDwords * slot;
    QuickSlot s{q[0], q[1], {}};
    if (q[kSlotStack] != 0) {
        const uint32_t at = uint32_t(q[kSlotStack]) - save::SodSpCombatManagerAddress() - kStacksAt;
        const uint32_t index = at / kStackSize;
        // A pointer outside the stacks (a hacked save): the DLL reads whatever is there; ours keeps no stack.
        if (at % kStackSize == 0 && index < uint32_t(combat::kSides * combat::kStacksPerSide))
            s.stack = {int8_t(index / uint32_t(combat::kStacksPerSide)), int8_t(index % uint32_t(combat::kStacksPerSide))};
    }
    return s;
}

void SetQuickSlot(int32_t slot, const QuickSlot& s) {
    int32_t* q = mod::SodSpSessionState().quickSpells.data() + kSlotDwords * slot;
    q[0] = s.spell;
    q[1] = s.hex;
    const uint32_t index = uint32_t(s.stack.side * combat::kStacksPerSide + s.stack.index);
    q[kSlotStack] = s.stack.Null() ? 0 : int32_t(save::SodSpCombatManagerAddress() + kStacksAt + index * kStackSize);
}

bool QuickSpellAllowed(int32_t spell, const combat::CombatContext& c) {
    const uint32_t number = uint32_t(spell) & 0xff;
    return number < c.spells->size() && ((*c.spells)[number].flags & kSpellInCombat) != 0;
}

std::optional<QuickResult> CheckQuickSpell(const Battle& b, int32_t slot, const combat::CombatContext& c) {
    constexpr int32_t kCursedGround = 2, kCursedGroundLevel = 1, kRecanterLevel = 2;
    QuickResult r;
    if (slot < 0 || slot >= kQuickSlots) return r;
    QuickSlot q = GetQuickSlot(slot);
    const int32_t side = b.currentActiveSide;
    if (!QuickSpellAllowed(q.spell, c) || b.tacticsPhase) return r;
    if (side < 0 || side >= combat::kSides) return H3_REFUSED;
    const game::HeroState* hero = b.field.heroes[size_t(side)];
    const game::HeroState* other = b.field.heroes[size_t(1 - side)];
    if (!b.localHuman[size_t(side)] || b.spellsCast[size_t(side)] || !hero) return r;
    r.spell = q.spell;
    r.mana = hero->spellPoints;
    const auto stop = [&r](QuickCheck why) { return r.check = why, r; };
    const auto wearer = [&](ArtifactId id) {
        return Wears(hero, id, c) ? side : Wears(other, id, c) ? 1 - side : -1;
    };
    if (b.antiMagicGarrison) return stop(QuickCheck::kGarrison);
    if ((r.wearer = wearer(ArtifactId::OrbOfInhibition)) >= 0) return stop(QuickCheck::kInhibition);
    if (q.spell < 0 || q.spell >= game::kHeroSpellCount) return H3_REFUSED;
    if (!hero->learnedSpells[q.spell] && !hero->availableSpells[q.spell]) return stop(QuickCheck::kNoSpell);
    const int32_t level = (*c.spells)[size_t(q.spell)].level;
    if (b.field.specialTerrain == kCursedGround && level > kCursedGroundLevel) return stop(QuickCheck::kCursedGround);
    if (level > kRecanterLevel && (r.wearer = wearer(ArtifactId::RecantersCloak)) >= 0)
        return stop(QuickCheck::kRecanter);
    const std::optional<int32_t> mastery = adv::SpellExpertise(*hero, q.spell, b.field.specialTerrain, *c.tables);
    const std::optional<int32_t> cost = adv::SpellCost(*hero, q.spell, b.armyGroupTypes[size_t(1 - side)].data(),
                                                       b.field.specialTerrain, *c.tables);
    if (!mastery || !cost) return H3_REFUSED;
    r.mastery = *mastery;
    r.cost = *cost;
    if (r.cost > r.mana) return stop(QuickCheck::kMana);
    if (WithoutTarget(q.spell, r.mastery)) return stop(QuickCheck::kInitiate);
    const BattleStack* stack = StackOf(b, q.stack);
    if (q.hex <= 0 && !stack) return stop(QuickCheck::kInitiate);
    if (stack && q.spell != kForceField && q.spell != kFireWall) {
        q.hex = stack->position;
        SetQuickSlot(slot, q);
    }
    const std::optional<bool> valid = combat::ValidSpellTarget(b, q.spell, r.mastery, q.hex, side, true, 0, c);
    if (!valid) return H3_REFUSED;
    r.hex = q.hex;
    return stop(*valid ? QuickCheck::kCast : QuickCheck::kInitiate);
}

std::string QuickRefusal(const Battle& b, const QuickResult& r, const combat::CombatContext& c,
                         const QuickNames& names) {
    constexpr int32_t kTextManaCost = 207, kTextRecanter = 537, kTextInhibition = 684, kTextGarrison = 685,
                      kTextCursed = 748;
    const auto artifact = [&c](ArtifactId id) {
        const size_t i = size_t(Raw(id));
        return c.tables->artifacts && i < c.tables->artifacts->size() ? (*c.tables->artifacts)[i].name : std::string();
    };
    const game::HeroState* h = r.wearer >= 0 ? b.field.heroes[size_t(r.wearer)] : nullptr;
    const std::string wearer = h ? game::HeroNameText(*h) : std::string();
    switch (r.check) {
    case QuickCheck::kGarrison: return names.general(kTextGarrison);
    case QuickCheck::kInhibition:
        return FormatText(names.general(kTextInhibition).c_str(), wearer.c_str(),
                          artifact(ArtifactId::OrbOfInhibition).c_str());
    case QuickCheck::kNoSpell:
        return FormatText(SodSpQuickText().noSpell.c_str(), (*c.spells)[size_t(r.spell)].name.c_str());
    case QuickCheck::kCursedGround: return names.general(kTextCursed);
    case QuickCheck::kRecanter:
        // The DLL gives the hero's name alone to a text with two places, and the second reads what lies on the stack;
        // ours fills both as the spell book's message does.
        return FormatText(names.general(kTextRecanter).c_str(), artifact(ArtifactId::RecantersCloak).c_str(),
                          wearer.c_str());
    case QuickCheck::kMana: return FormatText(names.general(kTextManaCost).c_str(), r.cost, r.mana);
    default: return {};
    }
}

std::optional<std::string> SetQuickTarget(const Battle& b, int32_t slot, int32_t hex, const QuickNames& names) {
    constexpr int32_t kRows = 12;  // the DLL's test lets one row below the field's eleven through
    if (hex < 0 || Column(hex) < 1 || Column(hex) > kLastColumn || hex / combat::kHexColumns >= kRows)
        return std::nullopt;
    QuickSlot q = GetQuickSlot(slot);
    q.hex = hex;
    q.stack = StackAt(b, hex);
    SetQuickSlot(slot, q);
    if (const BattleStack* s = StackOf(b, q.stack))
        return FormatText(SodSpQuickText().targetCreature.c_str(), QuickDigit(slot), StackName(*s, names).c_str(),
                          RowLetter(hex), Column(hex));
    return FormatText(SodSpQuickText().targetHex.c_str(), QuickDigit(slot), RowLetter(hex), Column(hex));
}

std::string QuickSlotHint(const Battle& b, int32_t slot, const combat::CombatContext& c, const QuickNames& names) {
    const QuickSlot q = GetQuickSlot(slot);
    std::string text = FormatText("{\"%d\"} %s", QuickDigit(slot), SpellName(q.spell, c, names).c_str());
    if (const BattleStack* s = StackOf(b, q.stack)) {
        if (s->count == 0 && s->startCount == 0) return text;
        return text + (s->sideIndex < b.stackCount[size_t(s->side & 1)] ? AtStack(*s, names) : AtCell(s->position));
    }
    if (q.hex <= 0) return text;
    return text + FormatText(" \x97 {''%c%d''}", RowLetter(q.hex), Column(q.hex));
}

std::string QuickSlotList(const Battle& b, const combat::CombatContext& c, const QuickNames& names) {
    std::string text = "{" + SodSpQuickText().listTitle + "}\n";
    // the DLL compares every stack's index with the acting side's count
    const int32_t count = b.stackCount[size_t(b.currentActiveSide & 1)];
    for (int32_t slot = 0; slot < kQuickSlots; ++slot) {
        const QuickSlot q = GetQuickSlot(slot);
        text += FormatText("\n{\"%d\"}: %s", QuickDigit(slot), SpellName(q.spell, c, names).c_str());
        const BattleStack* s = StackOf(b, q.stack);
        if (s && s->sideIndex < count) text += AtStack(*s, names);
        else if (q.hex != -1) text += AtCell(q.hex);
    }
    return text;
}

std::optional<std::vector<int32_t>> QuickSlotCells(const Battle& b, int32_t slot, const combat::CombatContext& c) {
    const int32_t side = b.currentActiveSide;
    if (side < 0 || side >= combat::kSides) return std::nullopt;
    const game::HeroState* hero = b.field.heroes[size_t(side)];
    if (!hero) return std::nullopt;
    const QuickSlot q = GetQuickSlot(slot);
    const BattleStack* stack = StackOf(b, q.stack);
    std::vector<int32_t> cells;
    if (q.spell == -1) {
        if (stack) AddStack(cells, *stack);
        else if (q.hex != -1) cells.push_back(q.hex);
        return cells;
    }
    if (q.spell < 0 || size_t(q.spell) >= c.spells->size()) return std::nullopt;
    const std::optional<int32_t> level = adv::SpellExpertise(*hero, q.spell, b.field.specialTerrain, *c.tables);
    if (!level) return std::nullopt;
    const int32_t mastery = *level;
    const uint32_t flags = (*c.spells)[size_t(q.spell)].flags;
    const bool mass = ((flags & kSpellMassAtExpert) && mastery >= kExpert) ||
                      (q.spell == kForgetfulness && mastery >= kAdvanced);
    int32_t hex = q.hex;
    if (!stack) {
        if (hex == -1 && (flags & kSpellAtOneStack) && !mass) return std::nullopt;
        stack = StackOf(b, SlotStack(b, hex));
    } else {
        hex = stack->position;
    }
    const bool noTarget = q.hex == -1 && !stack;
    if (flags & kSpellAtOneStack) {
        cells.push_back(hex);
        if (stack && (stack->info.flags & combat::kDoubleWide)) cells.push_back(combat::SecondHex(*stack));
        return cells;
    }
    // One stack, or the cell without one: the slot's cell counts here, not where its stack went.
    const auto oneStack = [&]() -> std::optional<std::vector<int32_t>> {
        if (noTarget) return std::nullopt;
        const BattleStack* s = StackOf(b, SlotStack(b, q.hex));
        if (s && (s->info.flags & combat::kDoubleWide)) AddStack(cells, *s);
        else cells.push_back(q.hex);
        return cells;
    };
    const auto area = [&](int32_t radius, bool center) -> std::optional<std::vector<int32_t>> {
        if (noTarget) return std::nullopt;
        if (center) cells.push_back(hex);
        if (hex < -1 || hex >= combat::kHexCount) return cells;  // a slot without a cell: around "cell -1"
        const std::optional<std::vector<int32_t>> around = combat::AreaHexes(hex, radius, false);
        if (!around) return std::nullopt;
        for (int32_t h : *around)
            if (Column(h) >= 1 && Column(h) <= kLastColumn) cells.push_back(h);
        return cells;
    };
    constexpr int32_t kShortWall = 2, kLongWall = 3;  // cells
    constexpr int32_t kWideArea = 2;                  // rings
    if (q.spell == kForceField || q.spell == kFireWall) {
        if (noTarget) return std::nullopt;
        cells.push_back(hex);
        const std::optional<bool> valid = combat::ValidSpellTarget(b, q.spell, mastery, hex, side, true, 0, c);
        if (valid && *valid)
            for (int32_t row = 1; row < (mastery < kAdvanced ? kShortWall : kLongWall); ++row)
                cells.push_back(combat::SpellWallHexOf(hex, row, q.spell == kFireWall ? side : 0));
        return cells;
    }
    const auto everyStack = [&](auto&& fits) {
        for (int32_t k = 0; k < combat::kSides; ++k) AddStacks(cells, b, k, fits);
        return cells;
    };
    const auto any = [](const BattleStack&) { return true; };
    switch (q.spell) {
    case kFrostRing: return area(1, false);
    case kFireball:
    case kMeteorShower: return area(1, true);
    case kInferno: return area(kWideArea, true);
    case kBerserk:
        if (mastery < kAdvanced) return std::nullopt;
        return area(mastery == kExpert ? kWideArea : 1, true);
    case kDeathRipple: return everyStack([](const BattleStack& s) { return (s.info.flags & kStackAlive) != 0; });
    case kDestroyUndead: return everyStack([](const BattleStack& s) { return (s.info.flags & kStackUndead) != 0; });
    case kArmageddon:
        cells.push_back(hex);
        return everyStack([](const BattleStack& s) { return (s.info.flags & kStackImmuneToMagic) == 0; });
    case kDispel:
        if (mastery < kExpert) return oneStack();
        cells.push_back(hex);
        return everyStack(any);
    case kForgetfulness:
        if (mastery < kAdvanced) return oneStack();
        AddStacks(cells, b, 1 - side, [](const BattleStack& s) { return (s.info.flags & kStackShoots) != 0; });
        return cells;
    default: break;
    }
    if (!SideAtExpert(q.spell)) return std::nullopt;
    if (mastery < kExpert) return oneStack();
    AddStacks(cells, b, flags & kSpellFriendly ? side : 1 - side, any);
    return cells;
}

}  // namespace h3::ui
