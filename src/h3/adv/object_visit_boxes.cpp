// Pandora's box (h3/adv/object_visit.h): advManager::doEventBlackBox 0x4a0c50 (ENG 0x4a08c0) and giveBlackBoxReward
// 0x49fa90 (ENG 0x49f700) with the inlined addReward and showRewards 0x4a0b00. A human's reward windows
// (extendedDialog 0x4f7690) are recorded as dialogs of type kRewardsWindow whose text is the message followed by
// "\x01" and the rewards as "resource:qualifier;".
#include <cstdarg>
#include <cstdio>

#include "h3/adv/object_visit_impl.h"
#include "h3/core/crt.h"
#include "h3/game/player_did.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_state.h"

namespace h3::adv::visit {

namespace {
// The mana cap of giveBlackBoxReward; g_creatureTypeLast (getArmyName's upper bound, one past the 150 traits rows).
constexpr int32_t kManaCap = 999, kCreatureTypeLast = 0x96;

constexpr int32_t kResExperience = 0x11, kResSecondary = 0x14, kResMana = 0x23, kResBadMorale = 0x10,
                  kResGoodMorale = 0xe, kResBadLuck = 0xd, kResGoodLuck = 0xb, kResArtifact = 8, kResSpell = 9,
                  kResMonster = 0x15;

std::string FormatC(const char* format, ...) {
    // Inlined here: formatString GOG 0x50c600 (vsprintf into its 512-byte static buffer; ours a 2048-byte local).
    char buf[2048];
    va_list a;
    va_start(a, format);
    std::vsnprintf(buf, sizeof buf, format, a);
    va_end(a);
    return buf;
}

// The rewards shown together in one window.
struct Rewards {
    Visit& v;
    std::string msg, alternate;
    std::vector<std::pair<int32_t, int32_t>> list;

    // extendedDialog GOG 0x4f7690 (msg, list, -1, -1, 0).
    int Show() {
        std::string text = msg + '\x01';
        for (const auto& r : list) text += std::to_string(r.first) + ":" + std::to_string(r.second) + ";";
        return v.DialogArgs(text, {kRewardsWindow, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0}) ? 0
                                                                                      : v.Refuse("a reward window");
    }
    // showRewards GOG 0x4a0b00 (msg, list, threshold): at threshold rewards the window, then an empty message and list.
    int Flush(size_t threshold) {
        if (list.size() < threshold) return 0;
        if (Show() != 0) return kNotReproduced;
        msg.clear();
        list.clear();
        return 0;
    }
    // addReward(msg, alternate, list, resource, qualifier): the reward; an empty message takes the alternate; a
    // window at eight.
    int Add(const std::string& alt, int32_t resource, int32_t qualifier) {
        list.emplace_back(resource, qualifier);
        if (msg.empty()) msg = alt;
        return Flush(8);
    }
};

}  // namespace

// giveBlackBoxReward(text, hero, cell, point, human, box): experience (_ftol(bonus factor · (float)amount), given at
// the end), primary skills, secondary skills (a new one while fewer than 8, a known one raised to the level), mana
// (at most 999, at least 0), morale, luck; the resources; the artifacts while the backpack has room; the spells the
// hero's spellbook and Wisdom take; the creatures (into the army, else a human's join window (doMonsterJoinDialog
// over the rest) or the
// AI's aiJoinDecision). given: something was given.
int Visit::GiveBlackBoxReward(const std::string& text, const map::BlackBox& box, bool& given) {
    given = false;
    Rewards r{*this, text, FormatC(Event(175).c_str(), game::HeroNameText(h).c_str()), {}};
    int32_t experience = 0;
    if (box.experience > 0) {
        const std::optional<double> factor = ExperienceBonusFactor();
        if (!factor) return Refuse("black box: getExperienceBonusFactor");
        experience = Ftol(*factor * double(float(box.experience)));
        if (human && r.Add(r.alternate, kResExperience, experience) != 0) return kNotReproduced;
        given = true;
    }
    for (int i = 0; i < 4; ++i) {
        const int8_t bonus = int8_t(box.primary[i]);
        if (bonus <= 0) continue;
        if (human && r.Add(r.alternate, 0x1f + i, bonus) != 0) return kNotReproduced;
        given = true;
        h.primarySkill[i] = mod::AddPrimaryBlackBox(h.primarySkill[i], bonus);  // SoD_SP: 0x49f8a2
    }
    for (const std::pair<int32_t, int32_t>& sk : box.skills) {
        const int32_t skill = sk.first, level = sk.second;
        // getSecondarySkill / giveSS index the record unchecked (a skill past 0..27: the record's bytes; ADV-G06).
        const std::optional<int8_t> current = SecondarySkillRaw(g, h, skill);
        if (!current) return Refuse("black box: a skill past the hero records");
        if (*current == 0 && h.secSkillCount < 8) {
            if (!GiveSecondarySkillAny(g, h, skill, level)) return Refuse("black box: giveSS past the hero records");
        } else if (*current > 0 && *current < level) {
            if (!GiveSecondarySkillAny(g, h, skill, level - *current)) return Refuse("black box: giveSS past the hero records");
        } else {
            continue;
        }
        if (human && r.Add(r.alternate, kResSecondary, skill * 3 + level + 2) != 0) return kNotReproduced;
        given = true;
    }
    int32_t amount = box.mana;
    if (amount != 0) {
        const int32_t mana = h.spellPoints;
        // The sum wraps in 32 bits as the original's add does (a hacked map's amount near INT_MAX; ADV-G06).
        const int32_t sum = int32_t(uint32_t(mana) + uint32_t(amount));
        if (sum > kManaCap) {
            amount = kManaCap - mana;
        } else if (sum < 0) {
            amount = -mana;
            r.alternate = FormatC(Event(176).c_str(), game::HeroNameText(h).c_str());
        } else {
            r.alternate = FormatC(Event(177).c_str(), game::HeroNameText(h).c_str());
        }
        if (human && amount != 0 && r.Add(r.alternate, kResMana, amount) != 0) return kNotReproduced;
        h.spellPoints = int16_t(h.spellPoints + amount);
        given = true;
    }
    if (box.morale != 0) {
        if (human) {
            const bool lose = box.morale < 0;
            if (r.Add(FormatC(Event(lose ? 178 : 179).c_str(), game::HeroNameText(h).c_str()), lose ? kResBadMorale : kResGoodMorale,
                      box.morale) != 0)
                return kNotReproduced;
        }
        given = true;
        h.moraleBonus = int8_t(h.moraleBonus + box.morale);
    }
    if (box.luck != 0) {
        if (human) {
            const bool lose = box.luck < 0;
            if (r.Add(FormatC(Event(lose ? 180 : 181).c_str(), game::HeroNameText(h).c_str()), lose ? kResBadLuck : kResGoodLuck, box.luck) != 0)
                return kNotReproduced;
        }
        given = true;
        h.luckBonus = int8_t(h.luckBonus + box.luck);
    }
    if (r.Flush(1) != 0) return kNotReproduced;
    for (int k = 0; k < game::kResourceCount; ++k) {
        const int32_t q = box.resources[k];
        if (q == 0) continue;
        if (human) {
            const bool gain = q > 0;
            if (r.Add(FormatC(Event(gain ? 183 : 182).c_str(), game::HeroNameText(h).c_str()), k, gain ? q : q - 100000) != 0)
                return kNotReproduced;
        }
        if (!GiveResource(g, h, k, q)) return Refuse("black box: the hero's owner");
        given = true;
    }
    if (r.Flush(1) != 0) return kNotReproduced;
    for (const int32_t art : box.artifacts) {
        // Inlined here: hero::getNumberInBackpack(1) GOG 0x4d90c0 (the signed count byte +0x3d4).
        if (int8_t(h.backpackCount) >= 64) continue;
        if (human && r.Add(FormatC(Event(183).c_str(), game::HeroNameText(h).c_str()), kResArtifact, art) != 0) return kNotReproduced;
        if (GiveArtifact(art) != 0 || AiEquip() != 0) return kNotReproduced;
        given = true;
    }
    if (r.Flush(1) != 0) return kNotReproduced;
    if (game::WearsArtifact(h, kSpellbook, *w.own->tables)) {
        for (const int32_t spell : box.spells) {
            // akSpellTraits[spell] (81 rows) first, then isInSpellbook unchecked (ADV-G06).
            if (spell < 0 || size_t(spell) >= w.own->tables->spells->size())
                return Refuse("black box: a spell level past the spell traits");
            if (SpellLevel(spell) > int32_t(h.secSkill[kWisdom]) + 2) continue;
            const std::optional<uint8_t> known = InSpellbookRaw(g, h, spell);
            if (!known) return Refuse("black box: isInSpellbook past the hero records");
            if (*known) continue;
            if (human) {
                if (!r.list.empty()) r.msg = FormatC(Event(188).c_str(), game::HeroNameText(h).c_str());
                if (r.Add(FormatC(Event(184).c_str(), game::HeroNameText(h).c_str()), kResSpell, spell) != 0) return kNotReproduced;
            }
            if (!AddSpellRaw(g, h, spell)) return Refuse("black box: addSpell past the hero records");
            given = true;
        }
    }
    if (r.Flush(1) != 0) return kNotReproduced;
    map::Army creatures = box.creatures;
    bool joinWindow = false;
    const std::vector<game::CreatureInfo>& cr = *w.own->tables->creatures;
    for (int p = 0; p < game::kArmySlotCount; ++p) {
        const int32_t type = creatures.types[p];
        const int32_t count = creatures.counts[p];
        if (type == -1) continue;
        if (human) {
            // getArmyName(type, n): the singular for one, else the plural ("" past g_creatureTypeLast = 150; type 150
            // itself reads the traits row past the table: the image's pointer there is not a name; ADV-G06).
            if (type >= 0 && type <= kCreatureTypeLast && size_t(type) >= cr.size()) return Refuse("black box: getArmyName past the creature traits");
            const std::string name = type >= 0 && size_t(type) < cr.size() && type <= 0x96
                                         ? (count == 1 ? cr[size_t(type)].nameSingular : cr[size_t(type)].namePlural)
                                         : std::string();
            r.alternate = FormatC(Event(count == 1 ? 185 : 186).c_str(), name.c_str(), game::HeroNameText(h).c_str());
            if (r.Add(r.alternate, kResMonster, int32_t(uint32_t(count & 0xffff) << 16 | uint32_t(type & 0xffff))) != 0)
                return kNotReproduced;
        }
        // armyGroup::add(type, count, -1): the stack of the type, else the first empty slot.
        int slot = -1;
        for (int k = 0; k < game::kArmySlotCount && slot == -1; ++k)
            if (h.armyTypes[k] == type) slot = k;
        for (int k = 0; k < game::kArmySlotCount && slot == -1; ++k)
            if (h.armyTypes[k] == -1) slot = k;
        if (slot != -1) {
            h.armyTypes[slot] = type;
            if (h.armyCounts[slot] < 0) h.armyCounts[slot] = 0;
            h.armyCounts[slot] = int32_t(uint32_t(h.armyCounts[slot]) + uint32_t(count));
            creatures.types[p] = -1;  // Inlined here: armyGroup::dismiss GOG 0x44ab60
            creatures.counts[p] = 0;
        } else if (human) {
            joinWindow = true;
        } else {
            if (!w.townVisit) return Refuse("black box: no town visit world");
            if (AiJoinDecision(*w.townVisit, hero, type, int16_t(count)) != 0) return Refuse("aiJoinDecision");
        }
        given = true;
    }
    if (human && !r.msg.empty() && r.Show() != 0) return kNotReproduced;
    if (joinWindow) {
        if (!w.windows) return Refuse("black box: no join window");
        if (w.windows->MonsterJoin(hero, creatures, false) != 0) return Refuse("black box: the join window");
    }
    if (experience > 0 && GiveExperience(experience, true) != 0) return kNotReproduced;
    // host: screen - TAdventureMapWindow::updateHeroLocators GOG 0x4032e0 (kHeroLocators, a human's)
    // host: screen - advManager::updBottomView GOG 0x415de0 (kBottomView, anyone's; ADV-F44)
    if (human) Screen(VisitWorld::ScreenCall::kHeroLocators);
    Screen(VisitWorld::ScreenCall::kBottomView);
    return 0;
}

// ExtraInfoUnion::getBlackBox GOG 0x405de0 (the cell's wrapper) over advManager::getBlackBox GOG 0x4a0c20 (cell): the record of the cell's data bits 0..9 in the black box list. nullptr
// past the list (the original reads past the vector).
map::BlackBox* Visit::BlackBoxOf() {
    const uint32_t index = cell->setup & 0x3ff;
    std::vector<map::BlackBox>& boxes = g.map.map.objects.blackBoxes;
    return index < boxes.size() ? &boxes[index] : nullptr;
}

// advManager::doEventBlackBox 0x4a0c50: a human reads the box's message and accepts (else nothing), a computer goes
// when the box is worth it; guards are fought; the reward (or a human's "nothing" message); the box is
// erased.
int Visit::PandorasBox() {
    map::BlackBox* found = BlackBoxOf();
    if (!found) return Refuse("black box: a box past the list");
    map::BlackBox& box = *found;
    if (human) {
        if (!box.treasure.message.empty() && Message(box.treasure.message) != 0) return kNotReproduced;
        const std::optional<int32_t> a = Dialog(Event(14), 2);
        if (!a) return Refuse("black box: a dialog without an answer");
        if (*a != kDialogAccept) return 0;
    } else {
        const std::optional<int32_t> v = AiValue();
        if (!v) return Refuse("black box: aiValueOfEvent");
        if (*v <= 0) return 0;
    }
    if (box.treasure.hasGuards) {
        bool guards = false;  // Inlined here: armyGroup::getNumArmies GOG 0x44acc0 (above 0)
        for (const int32_t t : box.treasure.guards.types) guards |= t != -1;
        if (guards) {
            if (human && Message(Event(16)) != 0) return kNotReproduced;  // "guarded"
            int winner = 0;
            if (FightArmy(-1, box.treasure.guards, winner) != 0) return kNotReproduced;
            if (winner != 0) return 0;
            if (CheckLevel() != 0) return kNotReproduced;
        }
    }
    bool given = false;
    if (GiveBlackBoxReward("", box, given) != 0) return kNotReproduced;
    if (!given && human && Message(Event(15)) != 0) return kNotReproduced;
    return EraseAndFizzle();
}

// advManager::handleMapEvent 0x4a0ed0 (ENG 0x4a0b40): the event's record is the black box of the cell's index (the
// same list as Pandora's boxes). Guards: a human reads the event's message - which is then not shown again with the
// rewards - or "guarded" (advevent.txt 16), the battle (doCombat; lost: nothing more), checkLevel. Then
// giveBlackBoxReward(text, ...); a one-time event (bit 19 of the cell's data) is erased: the entrance flag 0x1000
// cleared, the data 0, the type NOTHING. Then the "accumulate creatures" and "accumulate resources" victories with
// checkEndGame.
int Visit::MapEvent() {
    map::BlackBox* found = BlackBoxOf();
    if (!found) return Refuse("map event: a record past the list");
    map::BlackBox& box = *found;
    std::string text = box.treasure.message;
    const game::Doing doing(game::Did::kMapEvent, h.id, -1, -1, text.c_str());
    // Inlined here: armyGroup::getNumArmies GOG 0x44acc0 (a guard stack present). The messages: normalDialog GOG
    // 0x4f6570 through Message (the visits' dialogs).
    bool guards = false;
    if (box.treasure.hasGuards)
        for (const int32_t t : box.treasure.guards.types) guards |= t != -1;
    if (guards) {
        if (human) {
            if (text.empty()) {
                if (Message(Event(16)) != 0) return kNotReproduced;
            } else {
                if (Message(text) != 0) return kNotReproduced;
                text.clear();
            }
        }
        int winner = 0;
        if (FightArmy(-1, box.treasure.guards, winner) != 0) return kNotReproduced;
        if (winner != 0) return 0;
        if (CheckLevel() != 0) return kNotReproduced;
    }
    bool given = false;
    // SoD_SP's HiHook 0x4a0c1a: without EventBug the hero of the open box, for the hero screen opened from it.
    int32_t& eventHero = mod::SodSpSessionState().eventBugHero;
    if (mod::SodSpLoaded() && !mod::Current().sodsp.eventBug) eventHero = h.id;
    const int gave = GiveBlackBoxReward(text, box, given);
    if (mod::SodSpLoaded()) eventHero = -1;
    if (gave != 0) return kNotReproduced;
    // SoD_SP's EventBug (LoHook 0x4a0c22): the hero's record of a one-time event under it is forgotten.
    mod::EventBugClearUnder(h.isVisible, h.objectTypeUnder, h.objectBelowSetup);
    if (cell->setup & 0x80000) {
        cell->flags = uint16_t(cell->flags & uint16_t(~cell_flag::kTrigger));
        cell->setup = 0;
        cell->objectType = 0;  // NOTHING
    }
    for (int k = 0; k < 2; ++k) {
        const int met = k == 0 ? game::CheckForTotalCreatures(g, *w.victory) : game::CheckForTotalResources(g, *w.victory);
        if (met == kNotReproduced) return Refuse("map event: the victory checks");
        if (met && game::CheckEndGame(g, 0, *w.victory) != 0) return Refuse("checkEndGame");
    }
    return 0;
}

}  // namespace h3::adv::visit

namespace h3::adv {

int MapEvent(VisitWorld& w, int32_t hero, map::MapCell* cell, uint32_t point, bool human) {
    w.refused = nullptr;
    map::NewMapGame& g = *w.game;
    if (!cell || hero < 0 || size_t(hero) >= g.heroes.size()) {
        w.refused = "a hero past the heroes";
        return map::kNotReproduced;
    }
    std::optional<game::HeroLook> look;
    if (w.own && w.level) look.emplace(LookInPlay(g, *w.own, w.level->constants));
    visit::Visit v{w, g, g.heroes[size_t(hero)], hero, cell, point, human};
    return v.Finish(v.MapEvent());
}

}  // namespace h3::adv
