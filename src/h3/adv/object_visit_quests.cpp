// The seer huts and the quest guards (h3/adv/object_visit.h): TSeerHut::doSeerEvent 0x573670 (ENG 0x573a40) with the
// inlined TSeerHut::getValue and doEmptyDialog, TSeerReward::giveReward 0x573c80, getRewardExtra 0x573f10 and the
// inlined getRewardType, TQuestGuard::doEvent 0x572b60 (ENG 0x572df0), and the quests' virtual methods they call
// (vtables 0x641788 + 0x3c·(type − 1), ENG 0x641798 + …): hasExpired (inlined), isSatisfied (h3/adv/ai_value.h),
// takePayment (types 5, 6, 7: 0x56f860, 0x5707c0, 0x571800; the others do nothing), doProgressDialog and
// doProposalDialog of the nine classes with type_quest::getProgressDialogText 0x56d240, getProposalDialogText 0x56d310
// and getTimeLimitText 0x56d040. The completion texts are the quests' own (setDefaultText filled them in newMap); a
// quest text left empty there is refused. The join window of a human whose army has no room is refused.
#include "h3/adv/ai_value.h"
#include "h3/adv/object_visit_impl.h"
#include "h3/combat/battle_end.h"
#include "h3/core/crt.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_skills.h"
#include "h3/map/quest_texts.h"

namespace h3::adv::visit {

namespace {

constexpr int kQuestTextEmpty = 50;     // the column's row 1: the empty hut's format, the expired guard's text
constexpr int kQuestTextDeadline = 51;  // the column's row 47: the time limit's format

// game::getCurrentTurn: (int16)((month·4 + week − 5)·7 + day).
int32_t CurrentTurn(const map::NewMapGame& g) {
    return int16_t(uint16_t((uint16_t(g.date.month * 4 + g.date.week) - 5) * 7 + g.date.day));
}

bool Expired(const map::NewMapGame& g, const map::Quest& q) { return q.deadline >= 0 && q.deadline < CurrentTurn(g); }

}  // namespace

// The quest's text column: the seer columns for a seer hut's quest, the guard columns otherwise, by textVariant.
const game::SeerHutColumn* Visit::QuestColumn(const map::Quest& q) {
    if (!w.newMap || !w.newMap->questTexts || !w.newMap->questTexts->seerHut) return nullptr;
    const game::SeerHutTexts& t = *w.newMap->questTexts->seerHut;
    return t.Column(q.seerHut != 0, q.textVariant);
}

// getTimeLimitText GOG 0x56d040: " " and the column's time-limit format with the days left (the deadline less the
// turn).
std::optional<std::string> Visit::TimeLimitText(const map::Quest& q) {
    const game::SeerHutColumn* c = QuestColumn(q);
    if (!c) return std::nullopt;
    const std::optional<std::string> days =
        map::FormatText((*c)[kQuestTextDeadline], {int32_t(uint32_t(q.deadline) - uint32_t(CurrentTurn(g)))});
    if (!days) return std::nullopt;
    return " " + *days;
}

// getProposalDialogText GOG 0x56d310 / getProgressDialogText GOG 0x56d240: the text, with the time limit when there is a deadline.
std::optional<std::string> Visit::QuestDialogText(const map::Quest& q, const std::string& text) {
    if (q.deadline < 0) return text;
    const std::optional<std::string> limit = TimeLimitText(q);
    if (!limit) return std::nullopt;
    return text + *limit;
}

// isSatisfied(hero) of the quest (the owner's resources for type 7). nullopt: QuestIsSatisfied's refusals.
std::optional<bool> Visit::QuestSatisfied(const map::Quest& q) {
    const QuestState s{q.defeatedBy, q.killer};
    const std::array<int32_t, 7>* resources =
        h.owner >= 0 && h.owner < map::kPlayerCount ? &g.players[size_t(h.owner)].resources : nullptr;
    return QuestIsSatisfied(q, s, h, resources);
}

// The extendedDialog GOG 0x4f7690 (text, pictures, −1, −1, 0) of a quest (recorded as a reward window).
int Visit::QuestPictures(const std::string& text, const std::vector<std::pair<int32_t, int32_t>>& pictures) {
    std::string t = text + '\x01';
    for (const auto& p : pictures) t += std::to_string(p.first) + ":" + std::to_string(p.second) + ";";
    return DialogArgs(t, {kRewardsWindow, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0}) ? 0 : Refuse("a quest's window");
}

// The quests' doProposalDialog (proposal) and doProgressDialog: each class's pair below. The pictures go into
// extendedDialog(text, pictures, −1, −1, 0) (QuestPictures) or a message with one picture. A text setDefaultText left
// empty is formatted from the column's (5·type + 0 or 1) with the list of what is shown (joinTextList; "%s %i" of a
// skill and its value, "%d %s" of a count and the creature's name (getArmyName: singular for 1) or the resource's).

// The joined list in a format (joinTextList with genrltxt line 142 before the last item).
std::optional<std::string> Visit::QuestListText(const std::string& format, const std::vector<std::string>& items) {
    const std::vector<std::string>& general = w.texts->general;
    const std::string& last = general.size() > 142 ? general[142] : std::string();
    return map::FormatText(format, {map::JoinTextList(items, last)});
}

// The column's string 5·type + k of the quest (k 0 the proposal, 1 the progress; type_quest::getTextColumn GOG 0x52e6b0
// picks the column); nullptr without texts.
const std::string* Visit::QuestColumnText(const map::Quest& q, int k) {
    const game::SeerHutColumn* column = QuestColumn(q);
    if (!column) return nullptr;
    const int i = 5 * q.type + k;
    return i >= 0 && i < 52 ? &(*column)[size_t(i)] : nullptr;
}

// type_experience_quest::doProgressDialog GOG 0x56d4b0 / doProposalDialog GOG 0x56d550: normalDialog of the text (with
// the time limit) and the level's picture (0x11).
int Visit::ExperienceQuestDialog(const map::Quest& q, bool proposal) {
    const std::optional<std::string> text = QuestDialogText(q, proposal ? q.proposal : q.progress);
    if (!text) return Refuse("quest: the time limit's text");
    return Message(*text, 0x11, int32_t(q.value));
}

// type_skill_quest::doProgressDialog GOG 0x56dad0 / doProposalDialog GOG 0x56dd60: showSkillRequirementsDialog (the
// skills' pictures 0x1f + skill, 0x10000 | value): the proposal all four with their values, the progress those the hero
// still lacks (the others 0). The progress's empty text: the format with the missing skills and the time limit
// appended always (homm3-decomp 74.9%: the asm and the visit tests decide).
int Visit::SkillQuestDialog(const map::Quest& q, bool proposal) {
    // Inlined here: type_skill_quest::skillRequirementText GOG 0x56dfa0 (the items); showSkillRequirementsDialog's
    // extendedDialog GOG 0x4f7690 through QuestPictures.
    if (!w.newMap || !w.newMap->questTexts) return Refuse("quest: no quest texts");
    const std::string& raw = proposal ? q.proposal : q.progress;
    std::vector<std::pair<int32_t, int32_t>> pictures;
    std::vector<std::string> items;
    for (int i = 0; i < 4; ++i) {
        const int8_t need = int8_t(q.primary[size_t(i)]);
        const int8_t shown = proposal || need > int8_t(Primary(i)) ? need : int8_t(0);
        if (shown <= 0) continue;
        pictures.push_back({0x1f + i, int32_t(0x10000u | uint16_t(int16_t(shown)))});
        const std::optional<std::string> item =
            map::FormatText(map::kTextSkillValue, {w.newMap->questTexts->primarySkills[size_t(i)], int32_t(shown)});
        if (!item) return Refuse("quest: the skill's text");
        items.push_back(*item);
    }
    if (!proposal && raw.empty()) {
        const std::string* format = QuestColumnText(q, 1);
        const std::optional<std::string> limit = TimeLimitText(q);
        if (!format || !limit) return Refuse("quest: the progress's default text");
        const std::optional<std::string> text = QuestListText(*format, items);
        if (!text) return Refuse("quest: the progress's default text");
        return QuestPictures(*text + *limit, pictures);
    }
    const std::optional<std::string> dated = QuestDialogText(q, raw);
    if (!dated) return Refuse("quest: the time limit's text");
    return QuestPictures(*dated, pictures);
}

// type_defeat_hero_quest::doProgressDialog GOG 0x56e410 / doProposalDialog GOG 0x56e4b0, also
// type_be_hero_quest::doProgressDialog GOG 0x571f20 / doProposalDialog GOG 0x571fc0 and
// type_belong_to_player_quest::doProgressDialog GOG 0x572510 / doProposalDialog GOG 0x5725b0: normalDialog of the
// text (with the time limit), no picture.
int Visit::PlainQuestDialog(const map::Quest& q, bool proposal) {
    const std::optional<std::string> text = QuestDialogText(q, proposal ? q.proposal : q.progress);
    if (!text) return Refuse("quest: the time limit's text");
    return Message(*text);
}

// type_monster_quest::doProgressDialog GOG 0x56ec00 / doProposalDialog GOG 0x56eca0: normalDialog of the text (with
// the time limit) and the monster's picture (0x15).
int Visit::MonsterQuestDialog(const map::Quest& q, bool proposal) {
    const std::optional<std::string> text = QuestDialogText(q, proposal ? q.proposal : q.progress);
    if (!text) return Refuse("quest: the time limit's text");
    return Message(*text, 0x15, q.monster);
}

// type_artifact_quest::doProgressDialog GOG 0x56f8a0 / doProposalDialog GOG 0x56fbc0: showArtifactRequirementsDialog
// (pictures 8, artifact): the proposal every artifact with the dated text, the progress those the hero does not have,
// with its own text as it is (no time limit) or, empty, the format with their names.
int Visit::ArtifactQuestDialog(const map::Quest& q, bool proposal) {
    // extendedDialog GOG 0x4f7690 through QuestPictures.
    std::vector<std::pair<int32_t, int32_t>> pictures;
    std::vector<std::string> items;
    // The progress: what the hero lacks (SoD_SP's Development: each copy counts, QuestArtifactsMissing). SoD_SP's
    // dialog (handler 0x100107e0) picks the column by the dword at type_quest +0x04, the seer-hut byte and three bytes
    // of heap garbage after it (never saved): taken as zero, the byte's own column (QuestColumnText).
    const std::vector<bool> missing = proposal ? std::vector<bool>() : QuestArtifactsMissing(q, h);
    for (size_t i = 0; i < q.artifacts.size(); ++i)
        if (proposal || missing[i]) {
            const int32_t a = q.artifacts[i];
            pictures.push_back({8, a});
            items.push_back(ArtifactName(a));
        }
    if (!proposal) {
        if (q.progress.empty()) {
            const std::string* format = QuestColumnText(q, 1);
            const std::optional<std::string> text = format ? QuestListText(*format, items) : std::nullopt;
            if (!text) return Refuse("quest: the progress's default text");
            return QuestPictures(*text, pictures);
        }
        return QuestPictures(q.progress, pictures);
    }
    const std::optional<std::string> dated = QuestDialogText(q, q.proposal);
    if (!dated) return Refuse("quest: the time limit's text");
    return QuestPictures(*dated, pictures);
}

// type_creature_quest::doProgressDialog GOG 0x570880 / doProposalDialog GOG 0x570b80: the stacks' pictures (0x15,
// count << 16 | type): the proposal all, the progress those the army lacks (armyGroup::getCreatureTotal below the
// count). Empty texts: the column's format (the proposal's with the time limit after the format when there is a
// deadline) with the list; else the progress's own text, the proposal's dated one.
int Visit::CreatureQuestDialog(const map::Quest& q, bool proposal) {
    // extendedDialog GOG 0x4f7690 through QuestPictures.
    if (q.creatureTypes.size() > q.creatureCounts.size()) return Refuse("quest: more creature types than counts");
    const std::string& raw = proposal ? q.proposal : q.progress;
    std::vector<std::pair<int32_t, int32_t>> pictures;
    std::vector<std::string> items;
    for (size_t i = 0; i < q.creatureTypes.size(); ++i) {
        const int32_t type = q.creatureTypes[i], count = q.creatureCounts[i];
        if (!proposal) {
            int32_t total = 0;  // Inlined here: armyGroup::getCreatureTotal GOG 0x44adc0
            for (int k = 0; k < game::kArmySlotCount; ++k)
                if (h.armyTypes[k] == type) total = int32_t(uint32_t(total) + uint32_t(h.armyCounts[k]));
            if (total >= count) continue;
        }
        pictures.push_back({0x15, int32_t((uint32_t(uint16_t(count)) << 16) | uint16_t(type))});
        const std::optional<std::string> item = map::FormatText(map::kTextCountName, {count, CreatureName(type, count != 1)});
        if (!item) return Refuse("quest: the creatures' text");
        items.push_back(*item);
    }
    if (raw.empty()) {
        const std::string* format = QuestColumnText(q, proposal ? 0 : 1);
        if (!format) return Refuse("quest: no quest texts");
        std::string f = *format;
        if (proposal && q.deadline >= 0) {
            const std::optional<std::string> limit = TimeLimitText(q);
            if (!limit) return Refuse("quest: the time limit's text");
            f += *limit;
        }
        const std::optional<std::string> text = QuestListText(f, items);
        if (!text) return Refuse("quest: the creatures' default text");
        return QuestPictures(*text, pictures);
    }
    if (!proposal) return QuestPictures(raw, pictures);
    const std::optional<std::string> dated = QuestDialogText(q, raw);
    if (!dated) return Refuse("quest: the time limit's text");
    return QuestPictures(*dated, pictures);
}

// type_resource_quest::doProgressDialog GOG 0x571840 / doProposalDialog GOG 0x571ae0: the resources' pictures
// (resource, amount): the proposal those above 0, the progress those the owner lacks; the texts as they are (no time
// limit), the progress's empty one the column's format with the list.
int Visit::ResourceQuestDialog(const map::Quest& q, bool proposal) {
    // extendedDialog GOG 0x4f7690 through QuestPictures.
    if (!proposal && (h.owner < 0 || h.owner >= map::kPlayerCount)) return Refuse("quest: the hero's owner");
    const std::string& raw = proposal ? q.proposal : q.progress;
    std::vector<std::pair<int32_t, int32_t>> pictures;
    std::vector<std::string> items;
    for (int r = 0; r < game::kResourceCount; ++r) {
        const int32_t need = q.resources[size_t(r)];
        if (!(proposal ? need > 0 : g.players[size_t(h.owner)].resources[size_t(r)] < need)) continue;
        pictures.push_back({r, need});
        const std::optional<std::string> item = map::FormatText(map::kTextCountName, {need, w.texts->resources[size_t(r)]});
        if (!item) return Refuse("quest: the resources' text");
        items.push_back(*item);
    }
    if (!proposal && raw.empty()) {
        const std::string* format = QuestColumnText(q, 1);
        const std::optional<std::string> text = format ? QuestListText(*format, items) : std::nullopt;
        if (!text) return Refuse("quest: the progress's default text");
        return QuestPictures(*text, pictures);
    }
    return QuestPictures(raw, pictures);
}

// The quest's doProposalDialog (proposal) or doProgressDialog (vtable +0x14 / +0x10) by its class.
int Visit::QuestDialog(const map::Quest& q, bool proposal) {
    switch (q.type) {
    case kQuestExperience: return ExperienceQuestDialog(q, proposal);
    case kQuestPrimarySkills: return SkillQuestDialog(q, proposal);
    case kQuestDefeatHero: case kQuestBeHero: case kQuestBePlayer: return PlainQuestDialog(q, proposal);
    case kQuestDefeatMonster: return MonsterQuestDialog(q, proposal);
    case kQuestArtifacts: return ArtifactQuestDialog(q, proposal);
    case kQuestCreatures: return CreatureQuestDialog(q, proposal);
    case kQuestResources: return ResourceQuestDialog(q, proposal);
    default: return Refuse("quest: a type past the classes");
    }
}

// takePayment GOG 0x56f860 (hero): 5 every artifact taken (hero::removeArtifact: a backpack entry first, else a body
// slot), 6 each stack's count taken from the army's stacks of the type in slot order (a larger stack loses the count; a
// smaller one is dismissed and the quest's count lowers by it, the loop going on), 7 the resources taken from the
// owner; the others nothing.
int Visit::QuestPayment(map::Quest& q) {
    switch (q.type) {
    case kQuestArtifacts:
        for (const int32_t a : q.artifacts) combat::RemoveArtifactById(h, a, *w.own->tables);
        return 0;
    case kQuestCreatures:
        if (q.creatureTypes.size() > q.creatureCounts.size()) return Refuse("quest: more creature types than counts");
        for (size_t i = 0; i < q.creatureTypes.size(); ++i)
            for (int k = 0; k < game::kArmySlotCount; ++k) {
                if (h.armyTypes[k] != q.creatureTypes[i]) continue;
                if (h.armyCounts[k] > q.creatureCounts[i]) {
                    h.armyCounts[k] -= q.creatureCounts[i];
                    break;
                }
                q.creatureCounts[i] -= h.armyCounts[k];
                h.armyTypes[k] = -1;  // armyGroup::dismiss
                h.armyCounts[k] = 0;
            }
        return 0;
    case kQuestResources:
        if (h.owner < 0 || h.owner >= map::kPlayerCount) return Refuse("quest: the hero's owner");
        for (int r = 0; r < game::kResourceCount; ++r) {
            int32_t& have = g.players[size_t(h.owner)].resources[size_t(r)];
            have = int32_t(uint32_t(have) - uint32_t(q.resources[size_t(r)]));
        }
        return 0;
    default:
        return 0;
    }
}

// TQuestGuard::doEvent GOG 0x572b60 (hero, human, cell, point): no quest: nothing; an expired one tells a human (the
// column's row 1 as it is); a human hears the proposal when the hero's owner has not visited (playerHasInfo), else the
// progress while not satisfied; the local player has visited; satisfied: a human accepts (OK or the first choice), the
// payment, the guard erased (eraseAndFizzle with the pickup's sound), no quest.
int Visit::QuestGuard() {
    std::vector<map::QuestGuard>& guards = g.map.map.objects.questGuards;
    if (cell->setup >= guards.size()) return Refuse("quest guard: a guard past the list");
    map::QuestGuard& guard = guards[cell->setup];
    if (guard.quest < 0) return 0;
    if (size_t(guard.quest) >= g.map.map.objects.quests.size()) return Refuse("quest guard: a quest past the list");
    map::Quest& q = g.map.map.objects.quests[size_t(guard.quest)];
    if (Expired(g, q)) {
        if (!human) return 0;
        const game::SeerHutColumn* c = QuestColumn(q);
        if (!c) return Refuse("quest guard: no quest texts");
        return Message((*c)[kQuestTextEmpty]);
    }
    if (human) {
        if (!(guard.visited & uint8_t(1u << (uint8_t(h.owner) & 31)))) {
            if (QuestDialog(q, true) != 0) return kNotReproduced;
        } else {
            const std::optional<bool> ok = QuestSatisfied(q);
            if (!ok) return Refuse("quest: isSatisfied");
            if (!*ok && QuestDialog(q, false) != 0) return kNotReproduced;
        }
    }
    guard.visited |= uint8_t(1u << (uint8_t(w.localPlayer) & 31));
    const std::optional<bool> ok = QuestSatisfied(q);
    if (!ok) return Refuse("quest: isSatisfied");
    if (!*ok) return 0;
    if (human) {
        // Inlined here: TQuest::getCompletionText, GOG 0x45bad0 (folded with ScenarioStruct::getRegionDescription:
        // a copy of the string at +0x28): q.completion.
        const std::optional<int32_t> r = Dialog(q.completion, 2);
        if (!r) return Refuse("quest guard: a dialog without an answer");
        if (*r != kDialogAccept && *r != kDialogChoice1) return 0;
    }
    if (QuestPayment(q) != 0) return kNotReproduced;
    if (EraseAndFizzle() != 0) return kNotReproduced;
    guard.quest = -1;
    return 0;
}

// getRewardType: the reward's picture (1 experience 0x11, 2 mana 0x23, 3 morale 0xe, 4 luck 0xb, 5 the resource, 6 the
// primary skill's 0x1f + skill (−1 past the four), 7 0x14, 8 8, 9 9, 10 0x15; −1 otherwise) and
// TSeerReward::getRewardExtra GOG 0x573f10: its qualifier (the experience times the hero's experience bonus factor; the
// mana; the signed morale or luck byte; the amount; the signed byte of the skill's bonus; skill·3 + level + 2; the
// artifact or spell; count << 16 | type).
std::optional<std::pair<int32_t, int32_t>> Visit::RewardPicture(const map::SeerHut& hut) {
    const int32_t a = hut.reward, b = hut.reward2;
    switch (hut.rewardType) {
    case kRewardExperience: {
        const std::optional<double> factor = ExperienceBonusFactor();
        if (!factor) return std::nullopt;
        return std::pair<int32_t, int32_t>{0x11, Ftol(*factor * double(float(a)))};
    }
    case kRewardSpellPoints: return std::pair<int32_t, int32_t>{0x23, a};
    case kRewardMorale: return std::pair<int32_t, int32_t>{0xe, int8_t(a)};
    case kRewardLuck: return std::pair<int32_t, int32_t>{0xb, int8_t(a)};
    case kRewardResource: return std::pair<int32_t, int32_t>{a, b};
    case kRewardPrimarySkill: return std::pair<int32_t, int32_t>{uint32_t(a) <= 3 ? 0x1f + a : -1, int8_t(b)};
    case kRewardSecondarySkill: return std::pair<int32_t, int32_t>{0x14, int32_t(uint32_t(a) * 3u + uint32_t(b) + 2u)};
    case kRewardArtifact: return std::pair<int32_t, int32_t>{8, a};
    case kRewardSpell: return std::pair<int32_t, int32_t>{9, a};
    case kRewardCreature: return std::pair<int32_t, int32_t>{0x15, int32_t((uint32_t(uint16_t(b)) << 16) | uint16_t(a))};
    default: return std::pair<int32_t, int32_t>{-1, -1};
    }
}

// The hero record's offsets giveReward indexes unchecked, and akSpellTraits' m_level.
constexpr int64_t kPrimaryOffset = 0x476, kSkillLevelOffset = 0xc9, kSpellsLearnedOffset = 0x3ea,
                  kSpellsAvailableOffset = 0x430, kSpellLevelField = 0x18;

// TSeerReward::giveReward GOG 0x573c80 (hero, human): 1 giveExperience(experience · the bonus factor, check, 1); 2 the
// mana up to 999 (a sum below 0 adds the hero's own mana again: the original's); 3, 4 the morale or luck bonus; 5
// giveResource; 6 the primary skill (byte arithmetic, no range check); 7 a skill the hero lacks with a free slot is
// learned at the level, a known one below it raised to it; 8 the artifact unless the backpack is full (aiEquipArtifacts
// for a computer); 9 the spell with a spellbook, of a level up to Wisdom + 2, when not learned; 10 the creatures join
// (else the join window of a human, refused, or aiJoinDecision).
int Visit::GiveSeerReward(const map::SeerHut& hut) {
    const int32_t a = hut.reward, b = hut.reward2;
    switch (hut.rewardType) {
    case kRewardExperience: {
        const std::optional<double> factor = ExperienceBonusFactor();
        if (!factor) return Refuse("seer hut: getExperienceBonusFactor");
        return GiveExperience(Ftol(*factor * double(float(a))), true);
    }
    case kRewardSpellPoints: {
        const int32_t mana = h.spellPoints;
        const int32_t sum = int32_t(uint32_t(mana) + uint32_t(a));
        const int32_t amount = sum > 999 ? 999 - mana : sum < 0 ? mana : a;
        h.spellPoints = int16_t(uint16_t(h.spellPoints) + uint16_t(amount));
        return 0;
    }
    case kRewardMorale: h.moraleBonus = int8_t(h.moraleBonus + int8_t(a)); return 0;
    case kRewardLuck: h.luckBonus = int8_t(h.luckBonus + int8_t(a)); return 0;
    case kRewardResource:
        if (!GiveResource(g, h, a, b)) return Refuse("seer hut: the hero's owner");
        return 0;
    case kRewardPrimarySkill: {
        if (uint32_t(a) <= 3) {
            AdjustPrimary(a, int8_t(b));
            return 0;
        }
        // ADV-F07: the byte add at hero+0x476+skill unchecked (GOG 0x573d7a..0x573d87): the record's next fields.
        const std::optional<uint8_t> v = game::HeroRecordByte(g.heroes, h, kPrimaryOffset + int64_t(a));
        if (!v || !game::SetHeroRecordByte(g.heroes, h, kPrimaryOffset + int64_t(a), uint8_t(*v + uint8_t(b))))
            return Refuse("seer hut: a primary skill byte outside the hero records");
        return 0;
    }
    case kRewardSecondarySkill: {
        if (a < 0 || a >= game::kSecondarySkillCount) {
            // ADV-F07: getSecondarySkill reads hero+0xc9+skill unchecked (GOG 0x573d9e), then hero::giveSS.
            const std::optional<uint8_t> raw = game::HeroRecordByte(g.heroes, h, kSkillLevelOffset + int64_t(a));
            if (!raw) return Refuse("seer hut: a skill byte outside the hero records");
            const int8_t level = int8_t(*raw);
            bool ok = true;
            if (level == 0 && h.secSkillCount < game::kMaxSecondarySkills) ok = game::GiveSecondarySkillRaw(g.heroes, h, a, b);
            else if (level > 0 && int32_t(level) < b) ok = game::GiveSecondarySkillRaw(g.heroes, h, a, b - level);
            if (!ok) return Refuse("seer hut: a skill byte outside the hero records");
            return 0;
        }
        const int8_t level = h.secSkill[a];
        if (level == 0) {
            if (h.secSkillCount < game::kMaxSecondarySkills) game::LearnSecondarySkill(h, a, b);
            return 0;
        }
        if (level > 0 && int32_t(level) < b) game::LearnSecondarySkill(h, a, b - level);
        return 0;
    }
    case kRewardArtifact:
        if (game::BackpackArtifactCount(h, true) >= game::kBackpackSize) return 0;
        if (GiveArtifact(a) != 0 || AiEquip() != 0) return kNotReproduced;
        return 0;
    case kRewardSpell: {
        if (!game::WearsArtifact(h, kSpellbook, *w.own->tables)) return 0;
        if (a < 0 || a >= game::kHeroSpellCount) {
            // ADV-F07: akSpellTraits[spell].m_level (+0x18) and m_inSpellbook (+0x3ea) read unchecked (GOG
            // 0x573e61, 0x573e67), hero::addSpell writes +0x3ea and +0x430 unchecked.
            const std::vector<game::SpellInfo>& spells = *w.own->tables->spells;
            const std::optional<int32_t> lvl = size_t(a) < spells.size() ? std::optional<int32_t>(spells[size_t(a)].level)
                                                                          : game::SpellWord(spells, a, kSpellLevelField);
            if (!lvl) return Refuse("seer hut: a spell's level outside the exe data");
            if (*lvl > int32_t(h.secSkill[kWisdom]) + 2) return 0;
            const std::optional<uint8_t> learned = game::HeroRecordByte(g.heroes, h, kSpellsLearnedOffset + int64_t(a));
            if (!learned) return Refuse("seer hut: a spell byte outside the hero records");
            if (*learned) return 0;
            if (!game::SetHeroRecordByte(g.heroes, h, kSpellsLearnedOffset + int64_t(a), 1) ||
                !game::SetHeroRecordByte(g.heroes, h, kSpellsAvailableOffset + int64_t(a), 1))
                return Refuse("seer hut: a spell byte outside the hero records");
            return 0;
        }
        if (SpellLevel(a) > int32_t(h.secSkill[kWisdom]) + 2 || h.learnedSpells[a]) return 0;
        game::AddSpell(h, a);
        return 0;
    }
    case kRewardCreature:
        return JoinOverflow(a, int16_t(b));
    default:
        return 0;
    }
}

// TSeerHut::doSeerEvent GOG 0x573670 (hero, human): without a quest or with an expired one the local player has visited
// and a human hears an empty hut (rand() % 3 picks the seer column whose row 1 formats the seer's name). Otherwise a
// human hears the proposal when the local player had not visited, else the progress while not satisfied; the local
// player has visited; satisfied: a human accepts the completion (with the reward's picture; OK or the first choice), a
// computer goes when TSeerHut::getValue is above 0; the payment, the reward, no quest.
int Visit::SeerHut() {
    std::vector<map::SeerHut>& huts = g.map.map.objects.seerHuts;
    if (cell->setup >= huts.size()) return Refuse("seer hut: a hut past the list");
    map::SeerHut& hut = huts[cell->setup];
    const uint8_t local = uint8_t(1u << (uint8_t(w.localPlayer) & 31));
    std::vector<map::Quest>& quests = g.map.map.objects.quests;
    if (hut.quest >= 0 && size_t(hut.quest) >= quests.size()) return Refuse("seer hut: a quest past the list");
    if (hut.quest < 0 || Expired(g, quests[size_t(hut.quest)])) {
        hut.visited |= local;
        if (!human) return 0;
        const int column = g.rng.Next() % 3;
        if (!w.newMap || !w.newMap->questTexts || !w.newMap->questTexts->seerHut) return Refuse("seer hut: no quest texts");
        const game::SeerHutTexts& t = *w.newMap->questTexts->seerHut;
        const int32_t name = int8_t(hut.name);
        if (name < 0 || size_t(name) >= t.names.size()) return Refuse("seer hut: a name past the list");
        const std::optional<std::string> text = map::FormatText(t.seer[size_t(column)][kQuestTextEmpty], {t.names[size_t(name)]});
        if (!text) return Refuse("seer hut: the empty hut's text");
        return MapMessage(0x573dde, *text);
    }
    map::Quest& q = quests[size_t(hut.quest)];
    if (human) {
        if (!(hut.visited & local)) {
            if (QuestDialog(q, true) != 0) return kNotReproduced;
        } else {
            const std::optional<bool> ok = QuestSatisfied(q);
            if (!ok) return Refuse("quest: isSatisfied");
            if (!*ok && QuestDialog(q, false) != 0) return kNotReproduced;
        }
    }
    hut.visited |= local;
    const std::optional<bool> ok = QuestSatisfied(q);
    if (!ok) return Refuse("quest: isSatisfied");
    if (!*ok) return 0;
    if (human) {
        const std::optional<std::pair<int32_t, int32_t>> picture = RewardPicture(hut);
        if (!picture) return Refuse("seer hut: getRewardExtra");
        // Inlined here: TQuest::getCompletionText, GOG 0x45bad0 (folded with ScenarioStruct::getRegionDescription:
        // a copy of the string at +0x28): q.completion.
        const std::optional<int32_t> r = Dialog(q.completion, 2, picture->first, picture->second);
        if (!r) return Refuse("seer hut: a dialog without an answer");
        if (*r != kDialogAccept && *r != kDialogChoice1) return 0;
    } else {
        // host: seerHutValue — TSeerReward::getValue GOG 0x573a70 inside the inlined TSeerHut::getValue (AiSeerHutValue).
        if (!w.seerHutValue) return Refuse("seer hut: getValue");
        const std::optional<int32_t> v = w.seerHutValue(hero, point);
        if (!v) return Refuse("seer hut: getValue");
        if (*v <= 0) return 0;
    }
    if (QuestPayment(q) != 0 || GiveSeerReward(hut) != 0) return kNotReproduced;
    hut.quest = -1;
    return 0;
}

}  // namespace h3::adv::visit
