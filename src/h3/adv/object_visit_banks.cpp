// The creature banks (h3/adv/object_visit.h): advManager::doEventCreatureBank 0x4a15a0 (ENG 0x4a1210), doEventDragonCity
// 0x4a2140 (ENG 0x4a1db0), doEventUndeadLair 0x4ac490 (ENG 0x4ac180) for the derelict ship, the crypt and the
// shipwreck, and creatureBankEvent 0x4abdc0 (ENG 0x4abab0): the guards' battle and the rewards. A human's battle is
// the host's (VisitWorld::humanCombat, the combat screen); its reward window is recorded as a kRewardsWindow dialog.
#include "h3/adv/ai_town_visit.h"
#include "h3/adv/object_visit_impl.h"
#include "h3/adv/pathfinder.h"
#include "h3/core/crt.h"
#include "h3/mod/hdplus.h"

#include <cstdio>
#include <cstdlib>

namespace h3::adv::visit {

namespace {

constexpr size_t kAiValueOffset = 0x40;     // akCreatureTypeTraits' aiValue
constexpr uint32_t kBankEmpty = 0x2000000;  // ExtraInfoUnion's creature bank: m_empty

// formatString GOG 0x404ae0 with two arguments of the given kinds.
std::string FormatCountName(const std::string& format, int32_t count, const std::string& name) {
    // Inlined here: formatString GOG 0x50c600 (vsprintf into its 512-byte static buffer; ours a 2048-byte local).
    char buf[2048];
    std::snprintf(buf, sizeof buf, format.c_str(), count, name.c_str());
    return buf;
}
std::string FormatTwo(const std::string& format, const std::string& a, const std::string& b) {
    // Inlined here: formatString GOG 0x50c600 (vsprintf into its 512-byte static buffer; ours a 2048-byte local).
    char buf[2048];
    std::snprintf(buf, sizeof buf, format.c_str(), a.c_str(), b.c_str());
    return buf;
}

std::string FormatName(const std::string& format, const std::string& name) {
    // Inlined here: formatString GOG 0x50c600 (vsprintf into its 512-byte static buffer; ours a 2048-byte local).
    char buf[2048];
    std::snprintf(buf, sizeof buf, format.c_str(), name.c_str());
    return buf;
}

}  // namespace

// ExtraInfoUnion::getCreatureBank GOG 0x405df0 (cell): the game's creature bank of the cell's data bits 13..24. nullptr
// past the list (the original indexes past the vector).
map::CreatureBank* Visit::CreatureBankOf() {
    const uint32_t index = (cell->setup >> 13) & 0xfff;
    return index < g.lists.creatureBanks.size() ? &g.lists.creatureBanks[index] : nullptr;
}

// creatureBankEvent(hero, cell, "", point, human): the bank of the cell ((data >> 13) & 0xfff); demobilizeCurrHero(0,
// 1); sRand(y · 0x36814 + z · 0x3d0b5 + x · 0x29875 + 0x14075); doCombat(point, hero, -1, ..., guards, seed, 1, 1);
// mobilizeCurrHero(0, 0, 1); a lost battle ends it. The reward creatures join the army (else aiJoinDecision), the
// artifacts are given, the resources (all seven, zeros too) given, the bank is empty, checkLevel.
int Visit::CreatureBankEvent(bool humanPlayer) {
    map::CreatureBank* found = CreatureBankOf();
    if (!found) return Refuse("creature bank: a bank past the list");
    map::CreatureBank& bank = *found;
    // A human's message names the guards' leader: the guard type of the highest AI value (above 0; none: -1, whose
    // name is "") with the guards' total before the battle (armyGroup::getCreatureTotal: the counts of the used slots).
    int32_t leader = -1, guardTotal = 0;
    const std::vector<game::CreatureInfo>& creatures = *w.own->tables->creatures;
    // Inlined here: armyGroup::getCreatureTotal() GOG 0x44ada0.
    for (int i = 0; i < game::kArmySlotCount; ++i)
        if (bank.guards.types[i] != -1) guardTotal = int32_t(uint32_t(guardTotal) + uint32_t(bank.guards.counts[i]));
    if (humanPlayer) {
        int32_t best = 0;
        for (int i = 0; i < game::kArmySlotCount; ++i) {
            const int32_t type = bank.guards.types[i];
            if (type == -1) continue;
            // akCreatureTypeTraits[type].aiValue (+0x40) without a range check (GOG 0x4abe2a, a signed compare): a type
            // past the table reads the exe's data there (game::CreatureRowI32; ADV-F33), unknown memory refuses.
            int32_t aiValue;
            if (type >= 0 && size_t(type) < creatures.size()) {
                aiValue = creatures[size_t(type)].aiValue;
            } else {
                const std::optional<int32_t> v = game::CreatureRowI32(*w.own->tables, type, kAiValueOffset);
                if (!v) return Refuse("creature bank: a guard's row is unknown memory");
                aiValue = *v;
            }
            if (aiValue > best) {
                best = aiValue;
                leader = type;
            }
        }
    }
    if (DemobilizeCurrHero(*w.context, false, true) != 0) return Refuse("creatureBankEvent: demobilizeCurrHero");
    const int32_t px = PointX(point), py = PointY(point), pz = PointZ(point);
    const int32_t seed = int32_t(uint32_t(py) * 0x36814u + uint32_t(pz) * 0x3d0b5u + uint32_t(px) * 0x29875u + 0x14075u);
    const uint32_t bankSeed =
        mod::PlaceSeed(uint32_t(seed), &mod::Options::SodSp::originalRng, g.map.header.name, g.map.header.Size());
    g.rng.Seed(bankSeed);  // Inlined here: sRand GOG 0x50c5f0
    w.level->lastSeed = bankSeed;  // the visit keeps sRand's seed in the level world (DispatchEvent)
    combat::AiArmy a;
    for (int i = 0; i < game::kArmySlotCount; ++i) {
        a.types[size_t(i)] = bank.guards.types[i];
        a.counts[size_t(i)] = bank.guards.counts[i];
    }
    int winner = 0;
    rightPlace = {bank.guards.types, bank.guards.counts};
    const int fought = DoCombat(-1, -1, -1, a, seed, winner, false, true);
    rightPlace = {};
    if (fought != 0) return kNotReproduced;
    for (int i = 0; i < game::kArmySlotCount; ++i) {
        bank.guards.types[i] = a.types[size_t(i)];
        bank.guards.counts[i] = a.counts[size_t(i)];
    }
    if (MobilizeCurrHero(*w.context, 0, false, true) != 0) return Refuse("creatureBankEvent: mobilizeCurrHero");
    if (winner != 0) return 0;
    // The reward count byte (+0x58) is tested signed (MOV AL,[EBX+0x58]; TEST AL,AL; JLE at 0x4abf50 and 0x4ac3ca):
    // a hacked save's 0x80..0xff gives no creatures (ADV-F11). Where it is above 0 it equals the unsigned byte.
    const bool rewardCreatures = int8_t(bank.rewardCount) > 0;
    if (humanPlayer) {
        // The reward window: the creatures (0x15), the artifacts (8), the resources above 0 (gold as 0x24 when there
        // are artifacts), each named ("%d %s", advevent 45), joined with ", " and genrltxt 142 before the last, in
        // advevent 34 with the leader's name; extendedDialog(text, list, -1, -1, 0).
        std::vector<std::pair<int32_t, int32_t>> list;
        std::vector<std::string> names;
        if (rewardCreatures) {
            list.emplace_back(0x15, bank.rewardType);
            names.push_back(FormatCountName("%d %s", bank.rewardCount, CreatureName(bank.rewardType, bank.rewardCount != 1)));
        }
        for (const int32_t art : bank.artifacts) {
            if (art < 0 || size_t(art) >= w.own->tables->artifacts->size())
                return Refuse("creature bank: an artifact past the table");
            list.emplace_back(8, art);
            names.push_back(FormatName(Event(45), ArtifactName(art)));
        }
        for (int j = 0; j <= kLastResource; ++j) {
            if (bank.resources[size_t(j)] <= 0) continue;
            list.emplace_back(j == kGold && !bank.artifacts.empty() ? 0x24 : j, bank.resources[size_t(j)]);
            names.push_back(FormatCountName("%d %s", bank.resources[size_t(j)], w.texts->resources[size_t(j)]));
        }
        // rewardStrings[0] of an empty vector: the original reads through its NULL begin.
        if (names.empty()) return Refuse("creature bank: a human's reward list is empty (the original reads NULL)");
        std::string result = names[0];
        for (size_t i = 1; i < names.size(); ++i) {
            result += i == names.size() - 1 ? General(142) : std::string(", ");
            result += names[i];
        }
        std::string text = FormatTwo(Event(34), CreatureName(leader, guardTotal != 1), result) + '';
        for (const auto& r : list) text += std::to_string(r.first) + ":" + std::to_string(r.second) + ";";
        // host: answer — extendedDialog GOG 0x4f7690 (the recorded reward window: App::ShowRecordedDialog)
        if (!DialogArgs(text, {kRewardsWindow, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0}))
            return Refuse("creature bank: the reward window");
    }
    if (rewardCreatures && humanPlayer) {
        // armyGroup::add, else doMonsterJoinDialog(hero, type, count) (the join window).
        if (!ArmyAdd(bank.rewardType, bank.rewardCount)) {
            if (!w.windows) return Refuse("doMonsterJoinDialog: no join window");
            if (w.windows->MonsterJoinStack(hero, bank.rewardType, bank.rewardCount) != 0)
                return Refuse("doMonsterJoinDialog: the window");
        }
    } else if (rewardCreatures) {
        const int32_t type = bank.rewardType;
        // armyGroup::add(type, count, -1): the stack of the type, else the first empty slot.
        int slot = -1;
        for (int k = 0; k < game::kArmySlotCount && slot == -1; ++k)
            if (h.armyTypes[k] == type) slot = k;
        for (int k = 0; k < game::kArmySlotCount && slot == -1; ++k)
            if (h.armyTypes[k] == -1) slot = k;
        if (slot != -1) {
            h.armyTypes[slot] = type;
            if (h.armyCounts[slot] < 0) h.armyCounts[slot] = 0;
            h.armyCounts[slot] = int32_t(uint32_t(h.armyCounts[slot]) + bank.rewardCount);
        } else {
            if (!w.townVisit) return Refuse("creature bank: no town visit world");
            if (AiJoinDecision(*w.townVisit, hero, type, int16_t(bank.rewardCount)) != 0)
                return Refuse("aiJoinDecision");
        }
    }
    for (const int32_t art : bank.artifacts)
        if (GiveArtifact(art) != 0) return kNotReproduced;
    for (int m = 0; m <= 6; ++m)
        if (!GiveResource(g, h, m, bank.resources[size_t(m)])) return Refuse("creature bank: the hero's owner");
    // SoD_SP (LoHook 0x4ac157, handler 0x100044a0): when the cell is a hero's (type 0x22, its 16 bits),
    // mobilizeCurrHero(0, 0, 0) again before the bank is marked empty.
    if (mod::SodSpLoaded() && uint16_t(cell->objectType) == 0x22) {
        mod::NoteChange("SoD_SP: creature bank's mobilizeCurrHero");
        if (MobilizeCurrHero(*w.context, 0, false, false) != 0) return Refuse("creatureBankEvent: mobilizeCurrHero");
    }
    cell->setup |= kBankEmpty;
    return CheckLevel();
}

// doEventCreatureBank GOG 0x4a15a0 (hero, cell, point, human): the cell is visited; an empty bank tells a human so; a
// human accepts the prompt (bank's name), a computer goes when the bank is worth it.
int Visit::CreatureBank() {
    const int32_t subtype = cell->objectSubtype;
    const std::vector<std::string>& names = w.texts->creatureBanks;
    const std::string name = subtype >= 0 && size_t(subtype) < names.size() ? names[size_t(subtype)] : std::string();
    SetCellVisited(g, cell->setup, h.owner);
    if (cell->setup & kBankEmpty) return human ? MapMessage(0x4a131b, FormatName(Event(33), name)) : 0;
    if (human) {
        BottomViewDefault();
        const std::optional<int32_t> a = Dialog(FormatName(Event(32), name), 2);
        if (!a) return Refuse("creature bank: a dialog without an answer");
        if (*a != kDialogAccept) return 0;
    } else {
        const std::optional<int32_t> v = AiValue();
        if (!v) return Refuse("creature bank: aiValueOfEvent");
        if (*v <= 0) return 0;
    }
    return CreatureBankEvent(human);
}

// doEventDragonCity GOG 0x4a2140 (hero, cell, point, human): the cell is visited; an empty utopia tells a human so
// (genrltxt 425); a human declines or goes on; a computer — even at an empty utopia — goes when it is worth it.
int Visit::DragonUtopia() {
    SetCellVisited(g, cell->setup, h.owner);
    if (cell->setup & kBankEmpty) {
        if (human) {
            const std::vector<std::string>& gt = w.texts->general;
            return MapMessage(0x4a1e06, gt.size() > 425 ? gt[425] : std::string());
        }
    } else if (human) {
        BottomViewDefault();
        const std::optional<int32_t> a = Dialog(Event(47), 2);
        if (!a) return Refuse("dragon utopia: a dialog without an answer");
        if (*a == kDialogDecline) return 0;
    }
    if (!human) {
        const std::optional<int32_t> v = AiValue();
        if (!v) return Refuse("dragon utopia: aiValueOfEvent");
        if (*v <= 0) return 0;
    }
    return CreatureBankEvent(human);
}

// doEventUndeadLair GOG 0x4ac490 (hero, cell, question, empty, reward, visitedFlag, point): a human (belongsToHuman)
// accepts the question (not the dispatch's humanPlayer), a computer goes when it is worth it; the cell is visited; an
// empty lair tells a human so (the morale icon) and costs the hero one morale once (the hero's flag); else
// creatureBankEvent.
int Visit::UndeadLair(int question, uint32_t visitedFlag) {
    const bool lairHuman = game::BelongsToHuman(g, h);
    if (lairHuman) {
        const std::optional<int32_t> a = Dialog(Event(question), 2);
        if (!a) return Refuse("undead lair: a dialog without an answer");
        if (*a == kDialogDecline) return 0;
    } else {
        const std::optional<int32_t> v = AiValue();
        if (!v) return Refuse("undead lair: aiValueOfEvent");
        if (*v <= 0) return 0;
    }
    SetCellVisited(g, cell->setup, h.owner);
    if (cell->setup & kBankEmpty) {
        if (lairHuman && MapMessage(0x4ac21d, Event(question + 1), 0x10, 0) != 0) return kNotReproduced;
        if (h.flags & visitedFlag) return 0;
        h.flags |= visitedFlag;
        h.moraleBonus = int8_t(h.moraleBonus - 1);
        return 0;
    }
    return CreatureBankEvent(lairHuman);
}

}  // namespace h3::adv::visit
