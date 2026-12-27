#include "h3/map/quest_texts.h"

#include <cstring>

#include "h3/map/map_ids.h"

namespace h3::map {

namespace {

constexpr int kCreatureNameLimit = 150;  // the check is "type > 150" (0x96): 150 itself passes
constexpr int kAndLine = 142;            // genrltxt.txt: the word before the last item of joinTextList

// x and y of a packed position (bits 0..9 and 16..25), sign-extended as (short)(w << 6) >> 6.
int32_t Signed10(uint32_t bits) { return int32_t(int16_t(uint16_t(bits << 6))) >> 6; }

// The name of a hero record (char[13] at +0x23) as strlen reads it: past the 13 bytes into the record's next fields
// when there is no terminator; nullopt only when the read reaches unknown memory (game::HeroNameAsRead).
std::optional<std::string> HeroName(const game::HeroState& h) { return game::HeroNameAsRead(h); }

const std::string& GeneralLine(const QuestTexts& t, int line) {
    static const std::string kEmpty;
    return size_t(line) < t.general.size() ? t.general[size_t(line)] : kEmpty;
}

// The creature's name for a requirement or monster text: an empty string (0x691260) outside 0..150. nullopt: 150 or
// past our table (the original reads past the 150 entries).
std::optional<std::string> CreatureName(const QuestTextContext& c, int32_t type, bool singular) {
    if (type < 0 || type > kCreatureNameLimit) return std::string();
    if (size_t(type) >= c.creatures->size()) return std::nullopt;
    const game::CreatureInfo& info = (*c.creatures)[size_t(type)];
    return singular ? info.nameSingular : info.namePlural;
}

// The texts set from formats 5·type + k: index k of `which` (0 proposal, 1 progress, 2 completion) is set only when
// it is empty. args: the format's arguments. false: FormatText failed.
template <typename... A>
bool FillTexts(Quest& q, const game::SeerHutColumn& column, std::initializer_list<int> which, A&&... args) {
    for (int k : which) {
        std::string& text = k == kQuestTextProposal ? q.proposal : k == kQuestTextProgress ? q.progress : q.completion;
        if (!text.empty()) continue;
        const std::optional<std::string> s =
            FormatText(column[size_t(kQuestTextsPerType * q.type + k)], {FormatArg(args)...});
        if (!s) return false;
        text = *s;
    }
    return true;
}

}  // namespace

std::optional<std::string> FormatText(const std::string& format, std::initializer_list<FormatArg> args) {
    std::string out;
    const FormatArg* next = args.begin();
    for (const char* p = format.c_str(); *p; ++p) {
        if (*p != '%') {
            out += *p;
            continue;
        }
        const char conv = *++p;
        if (conv == '%') {
            out += '%';
            continue;
        }
        if (next == args.end()) return std::nullopt;
        const FormatArg& a = *next++;
        if (conv == 's' && a.isText) {
            out += a.text;
        } else if ((conv == 'd' || conv == 'i') && !a.isText) {
            out += std::to_string(a.number);
        } else {
            return std::nullopt;  // also the terminator right after '%'
        }
    }
    return out;
}

// joinTextList: the first item, then ", " (0x66032c) before each further item but the last, line 142 before the last.
std::string JoinTextList(const std::vector<std::string>& items, const std::string& lastSeparator) {
    std::string r;
    for (size_t i = 0; i < items.size(); ++i) {
        if (i > 0) r += i == items.size() - 1 ? lastSeparator : std::string(kTextListSeparator);
        r += items[i];
    }
    return r;
}

// The virtual setDefaultText of the quest's class (type_artifact_quest::setDefaultText GOG 0x5701d0 for type 5).
uint32_t MonsterLocationByIdentifier(const std::vector<MonsterIdentifier>& ids, uint32_t identifier) {
    for (size_t k = ids.size(); k-- > 0;)
        if (ids[k].id == identifier) return uint32_t(ids[k].x) | uint32_t(ids[k].y) << 16 | uint32_t(ids[k].z) << 26;
    return identifier | kPointAllBits;
}

int SetQuestDefaultText(Quest& q, const QuestTextContext& c) {
    const QuestTexts& t = *c.texts;
    // getTextColumn GOG 0x52e6b0 / the inlined copies: the seer columns for a seer hut's quest, the guard columns
    // otherwise (a textVariant outside 0..2 reads the other columns: SeerHutTexts::Column).
    const game::SeerHutColumn* col = t.seerHut->Column(q.seerHut != 0, q.textVariant);
    if (!col || q.type < kQuestExperience || q.type > kQuestBePlayer) return kNotReproduced;
    const game::SeerHutColumn& column = *col;
    const std::string& andWord = GeneralLine(t, kAndLine);
    switch (q.type) {
    case kQuestExperience:  // type_experience_quest: the level
        return FillTexts(q, column, {kQuestTextProposal, kQuestTextProgress, kQuestTextCompletion}, int32_t(q.value))
                   ? 0
                   : kNotReproduced;
    case kQuestPrimarySkills: {  // type_skill_quest: skillRequirementText
        std::vector<std::string> items;
        for (int k = 0; k < game::kPrimarySkillCount; ++k) {
            const int8_t v = int8_t(q.primary[size_t(k)]);
            if (v <= 0) continue;
            const std::optional<std::string> s = FormatText(kTextSkillValue, {t.primarySkills[size_t(k)], int32_t(v)});
            if (!s) return kNotReproduced;
            items.push_back(*s);
        }
        return FillTexts(q, column, {kQuestTextProposal, kQuestTextCompletion}, JoinTextList(items, andWord))
                   ? 0
                   : kNotReproduced;
    }
    case kQuestDefeatHero: {  // type_defeat_hero_quest: the hero with the quest's number, searched from 155 down
        const std::vector<game::HeroState>& heroes = *c.heroes;
        if (heroes.size() != size_t(game::kHeroCount)) return kNotReproduced;
        int32_t i = game::kHeroCount - 1;
        while (heroes[size_t(i)].number != q.value && --i >= 0) {
        }
        q.target = uint32_t(i);
        if (i < 0) return 0;
        const std::optional<std::string> name = HeroName(heroes[size_t(i)]);
        if (!name) return kNotReproduced;
        return FillTexts(q, column, {kQuestTextProposal, kQuestTextProgress, kQuestTextCompletion}, *name)
                   ? 0
                   : kNotReproduced;
    }
    case kQuestDefeatMonster: {  // type_monster_quest
        const uint32_t pos = MonsterLocationByIdentifier(*c.monsterIds, q.value);
        q.target = pos;
        const int32_t x = Signed10(pos), y = Signed10(pos >> 16), z = int32_t(int16_t(uint16_t(pos >> 14))) >> 12;
        if (x < 0) return 0;
        // H3MainSetup::GetMapItem(x, y, z): no check.
        // Inlined here: NewfullMap::zCell GOG 0x408770 (game::getCell's cell index below)
        const MapBody& m = *c.body;
        const int64_t cell = (int64_t(m.size) * z + y) * m.size + x;
        if (cell < 0 || cell >= int64_t(m.cells.size())) return kNotReproduced;
        q.monster = m.cells[size_t(cell)].objectSubtype;
        const std::optional<std::string> name = CreatureName(c, q.monster, false);
        if (!name) return kNotReproduced;
        const int32_t w = c.mapWidth, h = c.mapHeight;
        int dir;
        if (x < w / 3)
            dir = y < h / 3 ? 7 : y > 2 * h / 3 ? 5 : 6;
        else if (x > 2 * w / 3)
            dir = y < h / 3 ? 1 : y > 2 * h / 3 ? 3 : 2;
        else
            dir = y < h / 3 ? 0 : y > 2 * h / 3 ? 4 : 8;
        std::string where = t.directions[size_t(dir)];
        if (pos & kPointZField) where += kTextUnderground;
        return FillTexts(q, column, {kQuestTextProposal, kQuestTextProgress, kQuestTextCompletion}, *name, where)
                   ? 0
                   : kNotReproduced;
    }
    case kQuestArtifacts: {  // type_artifact_quest: getRequirementText (vtable +0x18)
        std::vector<std::string> items;
        for (int32_t a : q.artifacts) {
            if (a < 0 || size_t(a) >= c.artifacts->size()) return kNotReproduced;
            items.push_back((*c.artifacts)[size_t(a)].name);
        }
        return FillTexts(q, column, {kQuestTextProposal, kQuestTextCompletion}, JoinTextList(items, andWord))
                   ? 0
                   : kNotReproduced;
    }
    case kQuestCreatures: {  // type_creature_quest: only an empty completion text, from getRequirementText (vtable +0x18)
        if (!q.completion.empty()) return 0;
        std::vector<std::string> items;
        for (size_t k = 0; k < q.creatureTypes.size(); ++k) {
            const int32_t count = k < q.creatureCounts.size() ? q.creatureCounts[k] : 0;
            const std::optional<std::string> name = CreatureName(c, q.creatureTypes[k], count == 1);
            if (!name || k >= q.creatureCounts.size()) return kNotReproduced;
            const std::optional<std::string> s = FormatText(kTextCountName, {count, *name});
            if (!s) return kNotReproduced;
            items.push_back(*s);
        }
        return FillTexts(q, column, {kQuestTextCompletion}, JoinTextList(items, andWord)) ? 0 : kNotReproduced;
    }
    case kQuestResources: {  // type_resource_quest
        std::vector<std::string> items;
        for (int k = 0; k < game::kResourceCount; ++k) {
            const int32_t v = q.resources[size_t(k)];
            if (v <= 0) continue;
            const std::optional<std::string> s = FormatText(kTextCountName, {v, t.resources[size_t(k)]});
            if (!s) return kNotReproduced;
            items.push_back(*s);
        }
        return FillTexts(q, column, {kQuestTextProposal, kQuestTextCompletion}, JoinTextList(items, andWord))
                   ? 0
                   : kNotReproduced;
    }
    case kQuestBeHero: {  // type_be_hero_quest: hero +0x40 (−1: NULL)
        const int32_t i = int32_t(q.value);
        if (i < 0 || size_t(i) >= c.heroes->size()) return kNotReproduced;
        const std::optional<std::string> name = HeroName((*c.heroes)[size_t(i)]);
        if (!name) return kNotReproduced;
        return FillTexts(q, column, {kQuestTextProposal, kQuestTextProgress, kQuestTextCompletion}, *name)
                   ? 0
                   : kNotReproduced;
    }
    case kQuestBePlayer: {  // type_belong_to_player_quest: the color, tolower of every byte (only A..Z change in "C")
        const int32_t p = int32_t(q.value);
        if (p < 0 || p >= game::kPlayerCount) return kNotReproduced;
        std::string color = t.playerColors[size_t(p)];
        for (char& ch : color)
            if (ch >= 'A' && ch <= 'Z') ch = char(ch + 0x20);
        return FillTexts(q, column, {kQuestTextProposal, kQuestTextProgress, kQuestTextCompletion}, color)
                   ? 0
                   : kNotReproduced;
    }
    }
    return kNotReproduced;
}

int SetQuestDefaultTexts(std::vector<Quest>& quests, const QuestTextContext& c) {
    for (Quest& q : quests)
        if (SetQuestDefaultText(q, c) == kNotReproduced) return kNotReproduced;
    return 0;
}

}  // namespace h3::map
