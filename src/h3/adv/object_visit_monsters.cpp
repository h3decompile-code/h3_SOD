// The wandering monsters (h3/adv/object_visit.h): advManager::doEventWanderingMonster 0x4a79c0 (ENG 0x4a7630) with
// doWanderingMonsterResult 0x4a7740 (ENG 0x4a73b0), getLikeModifier 0x4a75c0, getForceModifier 0x4a76c0,
// monstersFight 0x4a6c60, monstersFlee 0x4a6df0, monstersJoin 0x4a7000, monstersSellOut 0x4a7250,
// monstersGiveReward 0x4a6b30, aiApproximateStrength 0x427650, aiBribeMonsters 0x527f60, armyGroup::add 0x44ace0,
// the armyGroup(type, amount) constructor 0x44aaa0, upgradedCreatureType 0x47b1a0, downgradedCreatureType 0x47b220
// and NewfullMap::notifyMonsterDefeated 0x505d60 with type_monster_quest::notifyMonsterDefeated 0x56ed40. A human's
// battle (the combat screen) is refused; the window of a human whose army has no room is VisitWindows' (doMonsterJoinDialog).
#include <cstdarg>
#include <cstdio>
#include <cstring>

#include "h3/adv/ai_equip.h"
#include "h3/adv/object_visit_impl.h"
#include "h3/map/game_memory.h"
#include "h3/map/overlaid_player.h"
#include "h3/adv/pathfinder.h"
#include "h3/core/crt.h"
#include "h3/core/refusal.h"
#include "h3/game/hero_skills.h"
#include "h3/game/player_did.h"
#include "h3/mod/options.h"

namespace h3::adv {

namespace {
using content::CreatureId;
// The RoE map's town-less upgraded elementals (LikeModifier).
constexpr int32_t kIceElemental = content::Raw(CreatureId::IceElemental),
                  kMagmaElemental = content::Raw(CreatureId::MagmaElemental),
                  kStormElemental = content::Raw(CreatureId::StormElemental),
                  kEnergyElemental = content::Raw(CreatureId::EnergyElemental);
// A wandering monster's data (H3API H3MapMonster): count bits 0..11, then the disposition; bit 17 never flees, bit 31
// a message / reward follows.
constexpr uint32_t kMonsterCountMask = 0xfff, kMonsterNeverFlees = 0x20000;
constexpr size_t kAiValueOffset = 0x40;  // akCreatureTypeTraits' aiValue
}  // namespace

void NotifyMonsterDefeated(map::NewMapGame& g, uint32_t point, int32_t player) {
    for (map::Quest& q : g.map.map.objects.quests)
        if (q.type == visit::kQuestDefeatMonster && q.killer < 0 && SamePoint(q.target, point)) q.killer = player;
}

void NotifyHeroDefeated(map::NewMapGame& g, int32_t heroId, int32_t player) {
    if (player < 0) return;
    for (map::Quest& q : g.map.map.objects.quests)
        if (q.type == visit::kQuestDefeatHero && int32_t(q.target) == heroId) q.defeatedBy |= 1u << (uint32_t(player) & 31);
}

int WanderingMonster(VisitWorld& w, map::MapCell* cell, int32_t hero, uint32_t point, bool human) {
    w.refused = nullptr;
    map::NewMapGame& g = *w.game;
    if (!cell || hero < 0 || size_t(hero) >= g.heroes.size()) {
        w.refused = "a hero past the heroes";
        return map::kNotReproduced;
    }
    visit::Visit v{w, g, g.heroes[size_t(hero)], hero, cell, point, human};
    return v.Finish(v.WanderingMonster());
}

namespace visit {

namespace {

constexpr int32_t kMonsterJoin = 86, kMonstersInsulted = 87, kSellOutOne = 88, kSellOutPrefix = 89,
                  kSellOutMany = 90, kMonstersFlee = 91, kBackpackFull = 2;

bool BaseElemental(int32_t t) { return t >= kAirElemental && t <= kWaterElemental; }

}  // namespace

std::string FormatText(const char* format, ...) {
    // Inlined here: formatString GOG 0x50c600 (vsprintf into its 512-byte static buffer; ours a 2048-byte local).
    char buf[2048];
    va_list a;
    va_start(a, format);
    std::vsnprintf(buf, sizeof buf, format, a);
    va_end(a);
    return buf;
}

// getArmyName(type, 2) GOG 0x440100: the plural name (the singular with 1) of a creature 0..g_creatureTypeLast
// (150), else "". Type 150 is one past the table's 150 rows: the original reads that row's name pointer, which is not a
// string it can format (ADV-F10: the image faults in formatString); the visit is refused (Finish), "" returned.
std::string Visit::CreatureName(int32_t type, bool plural) const {
    constexpr int32_t kCreatureTypeLast = 150;  // g_creatureTypeLast
    const std::vector<game::CreatureInfo>& cr = *w.own->tables->creatures;
    if (type < 0 || type > kCreatureTypeLast) return {};
    if (size_t(type) >= cr.size()) {
        refusal::Note(__FILE__, __LINE__);
        w.refused = "getArmyName: a creature past the traits table (the original reads a row past it)";
        return {};
    }
    return plural ? cr[size_t(type)].namePlural : cr[size_t(type)].nameSingular;
}

std::string Visit::ArmySizeName(int32_t count, int form) const {
    // Inlined here: armyGroup::getArmySizeName GOG 0x44ade0 (g_armySizeNames[9][3]).
    static constexpr int32_t kBounds[8] = {5, 10, 20, 50, 100, 250, 500, 1000};
    int size = 0;
    while (size < 8 && count >= kBounds[size]) ++size;
    const size_t at = size_t(size * 3 + form);
    return at < w.texts->armySizes.size() ? w.texts->armySizes[at] : std::string();
}

std::string Visit::General(int line) const {
    return size_t(line) < w.texts->general.size() ? w.texts->general[size_t(line)] : std::string();
}

// overrideBottomView(BOTTOM_VIEW_DEFAULT, -1) and updBottomView(0, 1, 1) (the screen), then normalDialog(text, 2):
// accepted on kDialogAccept (declineOnly: anything but kDialogDecline).
int Visit::GuardsPrompt(const std::string& text, bool declineOnly) {
    const std::optional<int32_t> r = Dialog(text, 2);
    if (!r) {
        Refuse("the guards' prompt: a dialog without an answer");
        return -1;
    }
    return declineOnly ? *r != kDialogDecline : *r == kDialogAccept;
}

// doCustomArtifact's prompt without a message: the guards gathered into a new army (armyGroup::add: one stack per
// type, in their order), genrltxt.txt 421 with the first stack's size, the list ("A", or "A, size B ... and size Z")
// and the first creature's name or "creatures" (44) for several.
std::string Visit::GuardsListPrompt(const map::Army& guards) {
    map::Army list;
    for (int i = 0; i < game::kArmySlotCount; ++i) {
        if (guards.types[i] == -1) continue;
        // Inlined here: armyGroup::add GOG 0x44ace0 (newIndex -1)
        int slot = -1;
        for (int k = 0; k < game::kArmySlotCount && slot == -1; ++k)
            if (list.types[k] == guards.types[i]) slot = k;
        for (int k = 0; k < game::kArmySlotCount && slot == -1; ++k)
            if (list.types[k] == -1) slot = k;
        if (slot == -1) continue;
        list.types[slot] = guards.types[i];
        if (list.counts[slot] < 0) list.counts[slot] = 0;
        list.counts[slot] = int32_t(uint32_t(list.counts[slot]) + uint32_t(guards.counts[i]));
    }
    int armies = 0;
    for (const int32_t t : list.types) armies += t != -1;
    const std::string firstAmount = ArmySizeName(list.counts[0], 2);
    std::string names = CreatureName(list.types[0], true);
    std::string first = names;
    if (armies > 1) {
        first = General(44);
        for (int i = 1; i < armies; ++i) {
            names += i == armies - 1 ? General(142) : std::string(", ");
            names += ArmySizeName(list.counts[i], 2);
            names += " ";
            names += CreatureName(list.types[i], true);
        }
    }
    return FormatText(General(421).c_str(), firstAmount.c_str(), names.c_str(), first.c_str());
}

// armyGroup::add(type, amount, -1) on the hero's army: the stack of the type, else the first empty slot (a negative
// count becomes 0 first). false: no slot.
bool Visit::ArmyAdd(int32_t type, int32_t amount) {
    // Inlined here: armyGroup::add GOG 0x44ace0 (newIndex -1)
    int slot = -1;
    for (int k = 0; k < game::kArmySlotCount && slot == -1; ++k)
        if (h.armyTypes[k] == type) slot = k;
    for (int k = 0; k < game::kArmySlotCount && slot == -1; ++k)
        if (h.armyTypes[k] == -1) slot = k;
    if (slot == -1) return false;
    h.armyTypes[slot] = type;
    if (h.armyCounts[slot] < 0) h.armyCounts[slot] = 0;
    h.armyCounts[slot] = int32_t(uint32_t(h.armyCounts[slot]) + uint32_t(amount));
    return true;
}

// The creatures that do not fit: doMonsterJoinDialog(hero, type, amount) for a human (the join window), aiJoinDecision
// for a computer.
int Visit::JoinOverflow(int32_t type, int32_t amount) {
    if (ArmyAdd(type, amount)) return 0;
    if (human) {
        if (!w.windows) return Refuse("doMonsterJoinDialog: no join window");
        return w.windows->MonsterJoinStack(hero, type, amount) == 0 ? 0 : Refuse("doMonsterJoinDialog: the window");
    }
    if (!w.townVisit) return Refuse("monsters: no town visit world");
    return AiJoinDecision(*w.townVisit, hero, type, int16_t(amount)) == 0 ? 0 : Refuse("aiJoinDecision");
}

// getLikeModifier(hero, creature): the creature's kin is its upgrade or else its downgrade (none for a creature of no
// town, nor for the elementals before AB); twice the kin's troops against the army's troops (the slots with a positive
// count): 0 without kin, 2 when the kin's double is above the army's, else 1.
int32_t Visit::LikeModifier(int32_t creature) const { return adv::LikeModifier(h, creature, *w.own->tables, g.mapKind); }

}  // namespace visit

// advManager::getForceModifier GOG 0x4a76c0.
int32_t ForceModifier(float ratio) {
    if (ratio >= 7.0) return 11;
    if (ratio >= 1.0) return Ftol(double(ratio) * 2.0 - 2.0);
    if (ratio > 0.5) return -1;
    if (ratio > 0.333) return -2;
    return -3;
}

// getLikeModifier GOG 0x4a75c0 (also advManager::monsterQuickView's): upgradedCreatureType 0x47b1a0 is
// game::CreatureUpgrade, downgradedCreatureType 0x47b220 inlined.
int32_t LikeModifier(const game::HeroState& h, int32_t creature, const game::HeroTables& t, int32_t mapKind) {
    const bool roe = mapKind == 0;
    int32_t like = -1;
    // A type past the table: no kin type. Row -1 (static .data) has town -1; row -2 has town 0, level 0, which matches no
    // g_dwellingType entry; the callers refuse rows in unknown memory.
    const bool inTable = creature >= 0 && size_t(creature) < t.creatures->size();
    if (inTable && !(roe && visit::BaseElemental(creature)) && (*t.creatures)[size_t(creature)].town != -1) {
        like = game::CreatureUpgrade(creature, t);
        if (like == -1 && !(roe && (creature == kIceElemental || creature == kStormElemental || creature == kMagmaElemental ||
                                 creature == kEnergyElemental))) {
            // downgradedCreatureType GOG 0x47b220: the upgraded creature's base (the entry seven before it).
            const game::CreatureInfo& c = (*t.creatures)[size_t(creature)];
            const int32_t* table = t.constants->creatureUpgrades;
            int32_t index = c.level;
            bool found = creature == table[c.town * game::kTownCreatureCount + index];
            if (!found) {
                index = c.level + game::kDwellingLevelCount;
                found = creature == table[c.town * game::kTownCreatureCount + index];
            }
            like = found && index >= game::kDwellingLevelCount
                       ? table[c.town * game::kTownCreatureCount + index - game::kDwellingLevelCount]
                       : -1;
        }
    }
    int32_t kin = 0, army = 0;
    for (int k = 0; k < game::kArmySlotCount; ++k) {
        const int32_t n = h.armyCounts[k];
        if (n <= 0) continue;
        army = int32_t(uint32_t(army) + uint32_t(n));
        if (h.armyTypes[k] == creature || h.armyTypes[k] == like) kin = int32_t(uint32_t(kin) + uint32_t(n) * 2u);
    }
    if (kin == 0) return 0;
    return kin > army ? 2 : 1;
}

namespace visit {

// monstersGiveReward(hero, cell, human): a customised monster's record (bits 19..26) gives its artifact (unless the
// backpack is full: a human is told) and its resources (each nonzero one shown to a human, the dialog's text "").
int Visit::MonstersGiveReward() {
    if (!(cell->setup >> 31)) return 0;
    const std::vector<map::MonsterMessage>& list = g.map.map.objects.monsterMessages;
    const uint32_t index = mod::MonsterRecordIndex(cell->setup, list.size());
    if (index >= list.size()) return Refuse("monsters: a record past the list");
    const map::MonsterMessage& reward = list[index];
    if (reward.artifact != -1) {
        if (game::BackpackArtifactCount(h, true) >= game::kBackpackSize) {
            if (human && Message(Event(kBackpackFull)) != 0) return kNotReproduced;
        } else {
            if (human && Dialog("", 1, 8, reward.artifact) == std::nullopt) return Refuse("a dialog without an answer");
            if (GiveArtifact(reward.artifact) != 0 || AiEquip() != 0) return kNotReproduced;
        }
    }
    for (int r = 0; r < game::kResourceCount; ++r) {
        const int32_t qty = reward.resources[r];
        if (qty == 0) continue;
        if (human && Dialog("", 1, r, qty) == std::nullopt) return Refuse("a dialog without an answer");
        if (!GiveResource(g, h, r, qty)) return Refuse("monsters: the hero's owner");
    }
    return 0;
}

// checkForDefeatedMonsterWin(hero, point), then checkEndGame(0) when it is won.
int Visit::MonsterWin() {
    const int win = game::CheckForDefeatedMonsterWin(g, hero, PointX(point), PointY(point), PointZ(point), *w.victory);
    if (win == kNotReproduced) return Refuse("checkForDefeatedMonsterWin");
    if (win && game::CheckEndGame(g, 0, *w.victory) != 0) return Refuse("checkEndGame");
    return 0;
}

// monstersFight(hero, cell, point, human): combatMonsterEvent with the monster alone; the survivors become the cell's
// quantity; a won battle gives the reward and checks the monster victory; no survivors: the monster is erased (the
// kill fade: no sample number drawn).
int Visit::MonstersFight() {
    const int32_t type = int16_t(cell->objectSubtype);
    int32_t number = int32_t(cell->setup & kMonsterCountMask);
    int winner = 0;
    if (CombatMonsterEvent(type, number, -1, 0, 0, -1, 0, 0, winner) != 0) return kNotReproduced;
    cell->setup = (cell->setup & ~kMonsterCountMask) | (uint32_t(number) & kMonsterCountMask);
    if (winner == 0) {
        if (MonstersGiveReward() != 0 || MonsterWin() != 0) return kNotReproduced;
    }
    if (number == 0) return EraseAndFizzle(int(FizzleSound::kKillFade));
    return 0;
}

// monstersFlee(hero, cell, point, human): a human may fight them anyway (accept), a computer when aiValueOfEvent is
// above 0; else the monster quests learn of it, the monster is erased and the monster victory is checked.
int Visit::MonstersFlee() {
    const int32_t type = int16_t(cell->objectSubtype);
    if (human) {
        gText = FormatText(Event(kMonstersFlee).c_str(), CreatureName(type, true).c_str());
        const std::optional<int32_t> r = Dialog(gText, 2);
        if (!r) return Refuse("monsters: a dialog without an answer");
        if (*r == kDialogAccept) return MonstersFight();
    } else {
        const std::optional<int32_t> v = AiValue();
        if (!v) return Refuse("monsters: aiValueOfEvent");
        if (*v > 0) return MonstersFight();
    }
    NotifyMonsterDefeated(g, point, h.owner);
    if (EraseAndFizzle(int(FizzleSound::kKillFade)) != 0) return kNotReproduced;
    return MonsterWin();
}

// monstersJoin(hero, cell, point, wantToFight, human): a human may decline (and is insulted when they wanted to
// fight); the monster quests learn of it, the creatures join, the reward, the monster erased.
int Visit::MonstersJoin(bool wantToFight, bool& joined) {
    joined = false;
    const int32_t type = int16_t(cell->objectSubtype);
    const int32_t number = int32_t(cell->setup & 0xfff);
    if (human) {
        gText = FormatText(Event(kMonsterJoin).c_str(), CreatureName(type, true).c_str());
        const std::optional<int32_t> r = Dialog(gText, 2);
        if (!r) return Refuse("monsters: a dialog without an answer");
        if (*r == kDialogDecline) {
            if (wantToFight && Message(Event(kMonstersInsulted)) != 0) return kNotReproduced;
            return 0;
        }
    }
    const game::Doing doing(game::Did::kMonstersJoin, hero, -1, type);
    NotifyMonsterDefeated(g, point, h.owner);
    if (JoinOverflow(type, number) != 0 || MonstersGiveReward() != 0) return kNotReproduced;
    // host: screen - advManager::updBottomView GOG 0x415de0 (kBottomView, a human's; ADV-F44)
    if (human) Screen(VisitWorld::ScreenCall::kBottomView);
    if (EraseAndFizzle(int(FizzleSound::kKillFade)) != 0) return kNotReproduced;
    joined = true;
    return 0;
}

// aiBribeMonsters(hero, cell, type, amount, cost): the monsters' army (armyGroup(type, amount): the amount spread over
// the seven slots) is worth its AI value less the gold at the owner's value of gold; the AI pays when that is above
// aiValueOfCombat of fighting it on the cell.
std::optional<bool> Visit::AiBribeMonsters(int32_t type, int32_t amount, int32_t cost) {
    // Inlined here: armyGroup::armyGroup GOG 0x44aaa0 (type, amount: the amount spread over the seven slots)
    combat::AiArmy a;
    int32_t left = int16_t(amount);
    for (int i = 0; i < game::kArmySlotCount && left > 0; ++i) {
        const int32_t n = left / (game::kArmySlotCount - i);
        a.types[size_t(i)] = type;
        a.counts[size_t(i)] = n;
        left -= n;
    }
    // Inlined here: hero::getPlayer GOG 0x4e56b0: NULL for an owner below 0 (refused); an owner past 7 is
    // &m_players[owner] unchecked: its aiResourceValue[gold] (+0x128 + 8 * 6, a double) from the overlaid record.
    if (h.owner < 0) return std::nullopt;
    std::optional<double> goldValue;
    if (h.owner < map::kPlayerCount) {
        goldValue = g.players[size_t(h.owner)].aiResourceValue[kGold];
    } else {
        constexpr int64_t kAiResourceValue = 0x128;
        const map::GameMemory m(g);
        const int64_t at = map::GameMemory::PlayerOffset(h.owner) + kAiResourceValue + int64_t(sizeof(double)) * kGold;
        const std::optional<int32_t> lo = m.I32(at), hi = m.I32(at + 4);
        if (!lo || !hi) return std::nullopt;
        const uint64_t bits = uint64_t(uint32_t(*lo)) | uint64_t(uint32_t(*hi)) << 32;
        double d = 0;
        std::memcpy(&d, &bits, sizeof d);
        goldValue = d;
    }
    // Inlined here: armyGroup::getAIValue GOG 0x44ac80: akCreatureTypeTraits[type].aiValue (+0x40) unchecked; a type past the table
    // reads the exe's row (game::CreatureRowI32; ADV-F33), unknown memory refuses.
    const std::vector<game::CreatureInfo>& cr = *w.own->tables->creatures;
    std::optional<int32_t> unitValue;
    if (type >= 0 && size_t(type) < cr.size()) unitValue = cr[size_t(type)].aiValue;
    else unitValue = game::CreatureRowI32(*w.own->tables, type, kAiValueOffset);
    if (!unitValue) return std::nullopt;
    int32_t value = 0;
    for (int i = 0; i < game::kArmySlotCount; ++i)
        if (a.types[size_t(i)] != -1)
            value = int32_t(uint32_t(value) + uint32_t(*unitValue) * uint32_t(a.counts[size_t(i)]));
    value = mod::QcOverflowArmyValue(value);  // a real call of the exe (SoD_SP's QCoverflow)
    const int32_t bribe = Ftol(double(value) - double(cost) * *goldValue);
    const std::optional<combat::AiCombatWorld> cw = CombatWorld();
    const std::optional<int32_t> special = CellSpecial();
    if (!cw || !special || !w.combat) return std::nullopt;
    const std::optional<int32_t> fight = combat::AiValueOfCombat(&h, nullptr, a, nullptr, *special, *cw, *w.combat);
    if (!fight) return std::nullopt;
    return bribe > *fight;
}

// monstersSellOut(hero, cell, point, wantToFight, human): the monsters join for their gold cost when the owner has
// it: the computer when bribing them is worth it, a human when accepting (insulted as in the join).
int Visit::MonstersSellOut(bool wantToFight, bool& joined) {
    joined = false;
    const int32_t type = int16_t(cell->objectSubtype);
    const int32_t number = int32_t(cell->setup & 0xfff);
    const std::vector<game::CreatureInfo>& cr = *w.own->tables->creatures;
    // akCreatureTypeTraits[type].cost[gold] (+0x38) unchecked: a type past the table reads the exe's data
    // (game::CreatureRowAt; unknown memory refused).
    std::optional<int32_t> unitCost;
    if (type >= 0 && size_t(type) < cr.size()) unitCost = cr[size_t(type)].cost[kGold];
    else unitCost = game::CreatureRowI32(*w.own->tables, type, 0x38);
    if (!unitCost) return Refuse("monsters: a creature past the table");
    const int32_t cost = int32_t(uint32_t(*unitCost) * uint32_t(number));
    // m_players[owner].m_resources[gold] unchecked (GOG 0x4a72a5 `cmp ebx,[edx+eax*8+20B84h]`): an owner outside 0..7
    // reads (and below writes) its overlaid record's bytes (ADV-F12, map::GameMemory).
    const bool overlaid = map::IsOverlaid(h.owner);
    const int64_t goldAt = map::GameMemory::PlayerOffset(h.owner) + map::player_field::kResources + 4 * kGold;
    std::optional<int32_t> goldNow;
    if (!overlaid) goldNow = g.players[size_t(h.owner)].resources[kGold];
    else goldNow = map::GameMemory(g).I32(goldAt);
    if (!goldNow) return Refuse("monsters: the hero's owner's gold (an unknown byte)");
    if (overlaid && !map::GameMemory(g).Writable(goldAt, 4)) return Refuse("monsters: the hero's owner's gold");
    if (cost > *goldNow) return 0;
    if (!human) {
        const std::optional<bool> bribe = AiBribeMonsters(type, number, cost);
        if (!bribe) return Refuse("aiBribeMonsters");
        if (!*bribe) return 0;
    } else {
        if (number == 1)
            gText = FormatText(Event(kSellOutOne).c_str(), CreatureName(type, false).c_str(), cost);
        else
            gText = Event(kSellOutPrefix) + FormatText(Event(kSellOutMany).c_str(), number, CreatureName(type, true).c_str(), cost);
        const std::optional<int32_t> r = Dialog(gText, 2, kGold, cost);
        if (!r) return Refuse("monsters: a dialog without an answer");
        if (*r == kDialogDecline) {
            if (wantToFight && Message(Event(kMonstersInsulted)) != 0) return kNotReproduced;
            return 0;
        }
    }
    const game::Doing doing(game::Did::kMonstersJoin, hero, -1, type);
    NotifyMonsterDefeated(g, point, h.owner);
    if (!overlaid) {
        g.players[size_t(h.owner)].resources[kGold] -= cost;
    } else {
        map::GameMemory m(g);
        m.PutI32(goldAt, int32_t(uint32_t(*m.I32(goldAt)) - uint32_t(cost)));
    }
    if (JoinOverflow(type, number) != 0 || MonstersGiveReward() != 0) return kNotReproduced;
    if (human) {  // ADV-F44: the resource bar and the bottom view after the bribe
        // host: resourceDisplay - TAdventureMapWindow::updateResourceDisplay GOG 0x403f00 (1, 1)
        if (w.context->resourceDisplay) w.context->resourceDisplay();
        // host: screen - advManager::updBottomView GOG 0x415de0 (kBottomView)
        Screen(VisitWorld::ScreenCall::kBottomView);
    }
    if (EraseAndFizzle(int(FizzleSound::kKillFade)) != 0) return kNotReproduced;
    joined = true;
    return 0;
}

// doEventWanderingMonster(cell, hero, point, human) (the moving object's fields and the screen around it) and
// advManager::doWanderingMonsterResult GOG 0x4a7740: a customised monster's message to a human; the force ratio
// (aiApproximateStrength: the army's AI value times the hero's combat value modifier, over the monsters' AI value, as
// floats) gives 11 from 7, 2r − 2 from 1, −1 above 0.5, −2 above 0.333, else −3; Diplomacy (one grade more, at most
// expert, for a human on the easiest difficulty). A disposition above like + force + Diplomacy fights; up to like +
// Diplomacy + 1 the monsters offer to join, up to like + 2·Diplomacy + 1 to join for gold; when they do the monster
// victory is checked; else they fight when the disposition equals the sum or they never flee, and flee otherwise.
int Visit::WanderingMonster() {
    const int32_t type = int16_t(cell->objectSubtype);
    const std::vector<game::CreatureInfo>& cr = *w.own->tables->creatures;
    // akCreatureTypeTraits[type] unchecked: a type past the table reads the exe's data (game::CreatureRowAt): its AI
    // value (+0x40) and, for getLikeModifier, its town (+0); a row of a town other than -1 also indexes g_dwellingType
    // by its town and level (refused), unknown memory too.
    std::optional<int32_t> aiValue;
    if (type >= 0 && size_t(type) < cr.size()) {
        aiValue = cr[size_t(type)].aiValue;
    } else {
        aiValue = game::CreatureRowI32(*w.own->tables, type, 0x40);
        const std::optional<int32_t> town = game::CreatureRowI32(*w.own->tables, type, 0);
        if (!town || *town != -1) return Refuse("monsters: a creature past the table");
    }
    if (!aiValue) return Refuse("monsters: a creature past the table");
    const uint32_t data = cell->setup;
    const int32_t number = int32_t(data & 0xfff);
    const int32_t disposition = int32_t(data << 15) >> 27;
    if ((data >> 31) && human) {
        const std::vector<map::MonsterMessage>& list = g.map.map.objects.monsterMessages;
        const uint32_t index = mod::MonsterRecordIndex(data, list.size());
        if (index >= list.size()) return Refuse("monsters: a record past the list");
        if (!list[index].message.empty() && Message(list[index].message) != 0) return kNotReproduced;
    }
    if (!w.combat) return Refuse("monsters: no combat context");
    // Inlined here: aiApproximateStrength GOG 0x427650 (the army's AI value times the hero's combat value modifier)
    const std::optional<int32_t> armyValue = HeroArmyAiValue(h, *w.combat);
    if (!armyValue) return Refuse("aiApproximateStrength");
    const int32_t strength = Ftol(double(float(*armyValue)) * double(CombatValueModifier(h)));
    const float ratio = float(double(float(strength)) /
                              double(float(int32_t(uint32_t(*aiValue) * uint32_t(number)))));
    const int32_t like = LikeModifier(type);
    int32_t diplomacy = h.secSkill[kDiplomacy];
    const int32_t force = ForceModifier(ratio);
    if (g.difficulty == 0 && human) diplomacy = diplomacy + 1 > 3 ? 3 : diplomacy + 1;
    const int32_t sum = like + force + diplomacy;
    if (disposition > sum) return MonstersFight();
    const bool wantToFight = disposition == sum;
    bool joined = false;
    if (disposition <= like + diplomacy + 1) {
        if (MonstersJoin(wantToFight, joined) != 0) return kNotReproduced;
    } else if (disposition <= like + diplomacy * 2 + 1) {
        if (MonstersSellOut(wantToFight, joined) != 0) return kNotReproduced;
    }
    if (joined) return MonsterWin();
    if (wantToFight || (data & kMonsterNeverFlees)) return MonstersFight();
    return MonstersFlee();
}

}  // namespace visit

}  // namespace h3::adv
