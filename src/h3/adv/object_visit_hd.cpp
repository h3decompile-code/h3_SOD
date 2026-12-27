// Block B0 part 2: HD.UI.AdvMgr.SkipMapMsgs in the visits (Options::Hd::skipMapMessages; re/notes/hd_mod.md
// "Block B0"). HD.TE installs, whatever the setting (FUN_010ba530), 94 HiHooks on the visits' `CALL normalDialog`
// (ENG 0x4f6c00) with the handler 0x010b2870, and three LoHooks that skip a question; all of them read the variable
// at run time. Every hooked call is a message box (type 1) of a human's visit; the setting off, the original box.
#include <cstdio>

#include "h3/adv/new_day.h"
#include "h3/adv/object_visit_impl.h"
#include "h3/core/crt.h"

namespace h3::adv {

game::EndGameDialog HdStatusRecord(const HdStatusMessage& m) {
    game::EndGameDialog d;
    const HdStatusIcon& a = m.icons[0];
    const HdStatusIcon& b = m.icons[1];
    d.text = m.text + '\x01' + (a.spriteSet ? a.sprite : std::string()) + '\x01' + (a.captionSet ? a.caption : std::string());
    d.args = {kHdStatusRecord, m.type, m.value, a.resource, a.qualifier, b.resource, b.qualifier,
              a.frameSet ? a.frame : kHdNoFrame, 0, 0, 0};
    return d;
}

namespace visit {

namespace {

// FUN_010b1330: the text up to its first line break ('\n' or '\r').
std::string FirstLine(const std::string& text) {
    size_t n = 0;
    while (n < text.size() && text[n] != '\n' && text[n] != '\r' && text[n] != '\0') ++n;
    return text.substr(0, n);
}

// A row of a TTextResource as HD reads it: past the rows the first one (its bound check: count <= row -> rows[0]).
const std::string* Row(const std::vector<std::string>& rows, size_t row) {
    if (rows.empty()) return nullptr;
    return &rows[rows.size() > row ? row : 0];
}

// The objnames.txt rows HD titles its lines with (TTextResource [0x6a6cb0] (GOG 0x6a5cc8), "{%s}").
constexpr size_t kNamePyramid = 0x3f, kNameSpellScroll = 0x5d, kNameWarriorsTomb = 0x6c;
// genrltxt.txt row 0x184 (388): the magic well's and spring's line.
constexpr size_t kGeneralSpellPoints = 0x184;
// akSSkillTraits' row 12 (Necromancy): *([0x67dcf0] + 0xc0), the battle's raised creatures.
constexpr size_t kSkillNecromancy = 12;
// HD's icon types outside the resource ones (TBottomViewResourceMessage's hook, 0x010b20a0).
constexpr int32_t kHdIconPoints = 1000, kHdIconFirstLine = 0x7d9;
// Its two icon types of type_dialog_icon::set it adds: the spell (the shrine) and the expert secondary skill (the
// witch hut).
constexpr int32_t kIconSpell = 9, kIconSecondarySkill = 0x14;

}  // namespace

// The 94 call-site HiHooks' handler 0x010b2870 (RET 0x34) and, for the sites it passes on with the third icon -1 /
// -770, normalDialog's HiHook 0x010b3080 (the generic line of a type-1 box).
int Visit::MapMessage(uint32_t site, const std::string& text, int32_t t1, int32_t s1, int32_t t2, int32_t s2,
                      int32_t extra) {
    if (site == 0 || !mod::Current().hd.skipMapMessages) return Message(text, t1, s1, t2, s2);  // 0: not hooked
    mod::NoteChange("HD.UI.AdvMgr.SkipMapMsgs");
    HdStatusMessage m;
    // FUN_010b1520 on both records, type_dialog_icon::set from the box's two icons, mouseManager::showPointer(1)
    // (the host's, with the line).
    if (t1 != -1) m.icons[0].set = true, m.icons[0].resource = t1, m.icons[0].qualifier = s1;
    if (t2 != -1) m.icons[1].set = true, m.icons[1].resource = t2, m.icons[1].qualifier = s2;
    const VisitTexts& tx = *w.texts;
    auto title = [&](size_t row) -> bool {  // sprintf("{%s}", objnames row)
        const std::string* name = Row(tx.objectNames, row);
        if (!name) return false;
        m.text = "{" + *name + "}";
        m.type = t1;
        m.value = s1;
        return true;
    };
    switch (site) {
    case 0x49f1fa:  // doCustomArtifact, doEventArtifact: an empty line with the box's icon (0x010fcf4d is "")
    case 0x49f536:
    case 0x4ac21d:  // doEventUndeadLair (0x010fcf3f is "")
        m.text.clear();
        m.type = t1;
        m.value = s1;
        break;
    case 0x4a7a00:  // doEventWarriorTomb: the first icon's frame 0, no second icon
        if (!title(kNameWarriorsTomb)) return Refuse("HD status: no object names");
        m.icons[0].frameSet = true;
        m.icons[0].frame = 0;
        m.icons[1].resource = -1;
        break;
    case 0x4a5bee:  // doEventSpellScroll
        if (!title(kNameSpellScroll)) return Refuse("HD status: no object names");
        break;
    case 0x4a3f65:  // doEventPyramid
        if (!title(kNamePyramid)) return Refuse("HD status: no object names");
        break;
    case 0x4ae34c: {  // doCombat's necromancy
        if (kSkillNecromancy >= tx.secondarySkills.size()) return Refuse("HD status: no skill names");
        m.text = "{" + tx.secondarySkills[kSkillNecromancy] + "}";
        m.type = t1;
        m.value = s1;
        break;
    }
    case 0x4a53e8:  // doEventShrine: the spell's icon, the text's first line
    case 0x4a5517:
    case 0x4a7e25: {  // doEventWitchHut: the expert skill's icon
        HdStatusIcon& i = m.icons[0];
        i.set = true;
        i.resource = site == 0x4a7e25 ? kIconSecondarySkill : kIconSpell;
        i.qualifier = site == 0x4a7e25 ? extra * 3 + 3 : extra;
        m.text = FirstLine(text);
        m.type = kHdIconFirstLine;
        m.value = 0;
        break;
    }
    case 0x4a3361:  // doEventMagicSpring, doEventMagicWell: "+N" spell points under PSKILL.def's frame 5
    case 0x4a34a1: {
        HdStatusIcon& i = m.icons[0];
        i.resource = kHdIconPoints;
        i.spriteSet = true;
        i.sprite = "PSKILL.def";
        i.frameSet = true;
        i.frame = 5;
        // g_currentPlayer's current hero (not the visitor): getIntelligencePower (ENG 0x4e4b20) times the raw
        // knowledge byte (+0x479) · 10, _ftol; twice at the spring; minus the hero's spell points (+0x18 word).
        const map::PlayerState* p = Current();
        if (!p || p->currentHero < 0 || size_t(p->currentHero) >= g.heroes.size())
            return Refuse("HD status: no current hero");
        const game::HeroState& cur = g.heroes[size_t(p->currentHero)];
        const std::optional<double> power = game::IntelligencePower(cur, *w.own->tables);
        if (!power) return Refuse("HD status: getIntelligencePower");
        int32_t points = Ftol(*power * double(int32_t(uint8_t(cur.primarySkill[3])) * 10));
        if (site == 0x4a3361) points = int32_t(uint32_t(points) << 1);
        char buf[32];
        std::snprintf(buf, sizeof buf, "+%d", points - int32_t(uint16_t(cur.spellPoints)));
        i.captionSet = true;
        i.caption = buf;
        const std::string* line = Row(tx.general, kGeneralSpellPoints);
        if (!line) return Refuse("HD status: no general texts");
        m.text = *line;
        m.type = kHdIconPoints;
        m.value = 0;
        break;
    }
    default:  // 0x010b3080: the text with no icon, else its first line
        if (t1 == -1) {
            m.text = text;
            m.type = -1;
        } else {
            m.text = FirstLine(text);
            m.type = kHdIconPoints;
        }
        m.value = s1;
        break;
    }
    if (w.dialogs) w.dialogs->push_back(HdStatusRecord(m));
    if (w.hdStatus) w.hdStatus(m);
    return 0;
}

bool Visit::HdSkipsQuestion() const {
    if (!mod::Current().hd.skipMapMessages) return false;
    mod::NoteChange("HD.UI.AdvMgr.SkipMapMsgs");
    return true;
}

}  // namespace visit
}  // namespace h3::adv
