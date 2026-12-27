#include "h3/game/hero_meeting.h"

#include <algorithm>
#include <cstring>
#include <utility>

#include "h3/core/vc6_sort.h"
#include "h3/game/hero_level.h"
#include "h3/map/quest_texts.h"

namespace h3::game {
namespace {
constexpr int kWisdom = content::Raw(content::SecondarySkill::Wisdom),
              kScholar = content::Raw(content::SecondarySkill::Scholar);
constexpr int kSpellbook = content::Raw(content::ArtifactId::Spellbook);
constexpr int kIntro = 140, kLearns = 141, kAnd = 142, kFromHero = 143, kTeaches = 148, kToHero = 149;
constexpr int32_t kResSpell = 9, kResSecondarySkill = 20;
constexpr const char* kListSeparator = ", ";  // 0x66032c
constexpr const char* kComma = ",";           // 0x660db4
constexpr const char* kDot = ".";             // 0x6603ec

std::string Name(const HeroState& h) { return HeroNameText(h); }

// spell_level_order::operator() GOG 0x4b0000 (first, second): the higher level first; within a level by the names
// (strcmp).
bool SpellLevelOrder(const std::vector<SpellInfo>& spells, int32_t first, int32_t second) {
    const SpellInfo& p = spells[size_t(first)];
    const SpellInfo& q = spells[size_t(second)];
    if (p.level == q.level) return std::strcmp(p.name.c_str(), q.name.c_str()) < 0;
    return p.level > q.level;
}

}  // namespace

std::optional<ScholarMessage> ExchangeSpells(HeroState& first, HeroState& second, bool localHuman,
                                             const std::vector<SpellInfo>& spells,
                                             const std::vector<std::string>& generalText, const HeroTables& t) {
    const int scholar = std::max<int>(first.secSkill[kScholar], second.secSkill[kScholar]);
    HeroState* a = &first;
    HeroState* b = &second;
    if (a->secSkill[kScholar] < b->secSkill[kScholar]) std::swap(a, b);
    std::vector<int32_t> learned, taught;
    if (scholar > 0 && WearsArtifact(*a, kSpellbook, t) && WearsArtifact(*b, kSpellbook, t)) {
        const int firstLevel = std::min(scholar + 1, a->secSkill[kWisdom] + 2);
        const int secondLevel = std::min(scholar + 1, b->secSkill[kWisdom] + 2);
        for (int spell = 0; spell < kHeroSpellCount; ++spell) {
            if (a->learnedSpells[spell]) {
                if (!b->learnedSpells[spell] && spells[size_t(spell)].level <= secondLevel) {
                    AddSpell(*b, spell);
                    if (localHuman) taught.push_back(spell);
                    // Inlined here: playerData::isLocalHuman GOG 0x4bad80 (g_currentPlayer's: the caller's localHuman)
                }
            } else if (b->learnedSpells[spell]) {
                if (spells[size_t(spell)].level <= firstLevel) {
                    AddSpell(*a, spell);
                    if (localHuman) learned.push_back(spell);
                }
            }
        }
    }
    // ui only: extendedDialog GOG 0x4f7690 - the message is returned; the caller (Visit::Hero) shows it as the rewards
    // window through its answer (DialogArgs).
    ScholarMessage m;
    if (learned.empty() && taught.empty()) return m;
    m.shown = true;
    const auto line = [&](int i) -> const std::string& { return generalText[size_t(i)]; };
    std::optional<std::string> intro = map::FormatText(line(kIntro), {Name(*a)});
    if (!intro) return std::nullopt;
    m.text = *intro;
    m.icons.push_back({kResSecondarySkill, uint32_t(kScholar * 3 + a->secSkill[kScholar] + 2)});
    const auto order = [&](int32_t x, int32_t y) { return SpellLevelOrder(spells, x, y); };
    // The original's VC6 std::sort instantiation (GOG 0x4afd..0x4b02): equal spells (a level and a name shared, a
    // modded sptraits.txt) keep its order.
    Vc6Sort(learned, order);
    Vc6Sort(taught, order);
    const size_t learnedIcons = size_t(std::max(4, 7 - int(taught.size())));
    const size_t taughtIcons = size_t(std::max(3, 7 - int(learned.size())));
    const auto list = [&](const std::vector<int32_t>& v, size_t icons) {
        for (size_t i = 0; i < v.size(); ++i) {
            if (i < icons) m.icons.push_back({kResSpell, uint32_t(v[i])});
            if (i > 0) m.text += i == v.size() - 1 ? line(kAnd) : std::string(kListSeparator);
            m.text += spells[size_t(v[i])].name;
        }
    };
    if (!learned.empty()) {
        m.text += line(kLearns);
        list(learned, learnedIcons);
        const std::optional<std::string> from = map::FormatText(line(kFromHero), {Name(*b)});
        if (!from) return std::nullopt;
        m.text += *from;
    }
    if (!taught.empty()) {
        if (!learned.empty()) {
            m.text += kComma;
            m.text += line(kAnd);
        }
        m.text += line(kTeaches);
        list(taught, taughtIcons);
        const std::optional<std::string> to = map::FormatText(line(kToHero), {Name(*b)});
        if (!to) return std::nullopt;
        m.text += *to;
    }
    m.text += kDot;
    return m;
}

}  // namespace h3::game
