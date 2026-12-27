// SoD_SP's Advanced Dialogs of a town, 0x1001eb00: the hero of its garrison and the army that defends it, the day's
// income, the creatures to recruit, the mage guild's spells.
#include <algorithm>
#include <array>
#include <climits>
#include <optional>

#include "h3/adv/economy.h"
#include "h3/game/town_data.h"
#include "h3/ui/screens/screen.h"
#include "h3/ui/screens/sodsp_dialogs_impl.h"

namespace h3::ui::screens::sodsp {

namespace {
constexpr int kRow = 0x2d;                         // a row of small pictures with their numbers
constexpr int kUnderPortrait = 0x56;
constexpr int kPlainHeight = 0x6e, kHeroHeight = 0x96;  // with the income alone; and with a hero
constexpr int kLeastWidth = 100, kSpellStep = 0x34, kGuildRow = 0x2a;
constexpr int kSpellsAtFirst = 5;                  // of the guild's first level; one fewer on each next
constexpr uint64_t kLibrary = uint64_t(1) << 0x16;
constexpr uint8_t kTower = 2;
constexpr int kTownTypeTexts = 19;                 // Arraytxt.txt's block

// 0x10039060: the sum of two amounts, which stays the largest one instead of turning over.
int32_t Sum(int32_t a, int32_t b) {
    const int32_t sum = int32_t(uint32_t(a) + uint32_t(b));
    if (a <= 0) return sum;
    if (b < 1) return std::max(sum, 0);
    return sum < 1 ? INT_MAX : sum;
}
}  // namespace

Result Town(const Object& o) {
    if (o.setup == uint32_t(-1)) return Result::kShown;  // no window
    const map::NewMapGame& game = o.Game();
    if (o.setup >= game.towns.size()) return Result::kNotReproduced;
    const game::TownState& t = game.towns[o.setup];
    if (t.type >= game::kTownTypeCount || t.garrisonHero < -1 || t.garrisonHero >= int32_t(game.heroes.size())) return Result::kNotReproduced;
    const game::HeroState* hero = t.garrisonHero == -1 ? nullptr : &game.heroes[size_t(t.garrisonHero)];
    const int32_t* const types = hero ? hero->armyTypes : t.garrisonTypes;
    const int32_t* const counts = hero ? hero->armyCounts : t.garrisonCounts;

    // The day's income. The silo's is counted whether it is built or not, and its gold twice when it is: the mod's.
    const std::optional<int32_t> gold = adv::GoldIncome(t, true);
    const std::optional<std::array<int32_t, kSlots>> silo = adv::SiloIncomeRow(int8_t(t.type));
    if (!gold || !silo) return Result::kNotReproduced;
    int32_t income[kSlots] = {};
    income[kGold] = *gold;
    for (int i = 0; i < kSlots; ++i) income[i] = Sum(income[i], (*silo)[size_t(i)]);

    // The creatures to recruit: the upgraded ones, or the plain ones where there are none.
    int32_t recruits[kSlots] = {}, recruitTypes[kSlots] = {};
    for (int i = 0; i < kSlots; ++i) {
        const int which = t.recruits[i + kSlots] ? i + kSlots : i;
        recruits[i] = t.recruits[which], recruitTypes[i] = game::kTownCreatures[t.type][which];
    }

    // The guild's levels up to the first the town can not have.
    int levels = 0;
    while (levels < game::kGuildLevelCount && (t.guildSpells[levels] || t.buildable >> levels & 1)) ++levels;
    const int perLevel = kSpellsAtFirst + (t.type == kTower && t.buildable & kLibrary ? 1 : 0);

    const bool defended = Filled(counts) != 0, recruiting = Filled(recruits) != 0;
    int width = levels ? perLevel * kSpellStep + kEdges : kLeastWidth;
    width = std::max(width, Filled(income) * kSmallStep);
    if (defended) width = std::max(width, Filled(counts) * kSmallStep + kEdges);
    if (recruiting) width = std::max(width, Filled(recruits) * kSmallStep + kEdges);
    const int height = (hero ? kHeroHeight : kPlainHeight) + (defended ? kRow : 0) + (recruiting ? kRow : 0) + levels * kGuildRow;

    Object named = o;
    const char* type = ArrayText(o.world.quick->screens->db->texts, kTownTypeTexts, game::TownTypeNameIndex(t));
    named.title = t.name + ", " + (type ? type : "");
    SodSpCanvas c = Make(named, width, height);
    int y = kFirstRow;
    if (hero) c.Portrait(kMiddle, t.garrisonHero, false, kFirstRow, true), y = kUnderPortrait;
    if (defended) c.Army(y, types, counts), y += kRow;
    c.Resources(y, income), y += kRow;
    if (recruiting) c.Army(y, recruitTypes, recruits, -1, true), y += kRow;
    for (int level = 0; level < levels; ++level, y += kGuildRow) {
        const int32_t* const first = t.spells[level];
        const int offered = perLevel - level;
        const int there = int(offered - std::count(first, first + offered, -1));
        int x = (c.Width() - there * kSpellStep) >> 1;
        for (int i = 0; i < offered; ++i) {
            if (first[i] == -1) continue;
            c.Spell(x, y, first[i]);
            if (!t.guildSpells[level]) c.Pale(x, y);
            x += kSpellStep;
        }
    }
    return Show(c);
}

}  // namespace h3::ui::screens::sodsp
