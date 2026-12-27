// Diff test of the hero screen (src/h3/ui/screens/hero_screen.h): THeroScreenWindow built by the image's constructor,
// setWinText and setupHeroView and by ours over the same game (screen_stand.h), drawn and compared pixel for pixel;
// then the same synthetic mouse and key events run both windows (status line, stat and skill boxes, formations, the
// backpack, artifacts dragged between the body and the backpack with combination prompts, army selection, merges and
// swaps, hero locators, dismissal) and the screens, pointers, message boxes, other windows' calls, the heroes and the
// screen's globals are compared; the destructors (which give a dragged artifact back) are compared too.
// Case generators that outlive a call (function-level statics in the helpers below) are test::Stream / test::Tick:
// they restart in every test and every item (map, case) from seed = f(base, test name, item index) (tests/test.h),
// so a test's cases do not depend on the test order or on the suite runner's split, and a case reruns alone.
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <initializer_list>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "difftest/blank_text.h"
#include "difftest/h3m_stand.h"
#include "difftest/hd_picture.h"
#include "difftest/net_stub_host.h"
#include "difftest/hero_stand.h"
#include "difftest/screen_stand.h"
#include "difftest/superrus_rows.h"
#include "difftest/scroll_dress.h"
#include "difftest/town_stand.h"
#include "h3/mod/options.h"
#include "h3/adv/object_visit.h"
#include "h3/game/hero_artifacts.h"
#include "h3/game/hero_level.h"
#include "h3/ui/screens/hd_backpack.h"
#include "h3/ui/screens/hero_meeting.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/market_window.h"
#include "h3/ui/screens/spellbook.h"
#include "h3/ui/screens/visit_windows.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::screens;
using h3::game::HeroArtifact;
using h3::game::HeroState;

namespace {


int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

namespace hv {  // GOG addresses
constexpr uistand::GogAddr kCtor = 0x4de710, kDtor = 0x4e1550, kSetup = 0x4e1a50;
constexpr uistand::GogAddr kNoDismiss = 0x698a90, kHeroId = 0x698a50, kDragged = 0x698a88, kStripLive = 0x698a44;
constexpr uistand::GogAddr kCurrentHero = 0x698b20, kWindow = 0x698a78, kPosition = 0x698a84, kArmySlot = 0x697738;
}  // namespace hv

HeroState ScreenHero(std::mt19937& r, int id, const scrstand::PortData& d, const h3::game::HeroWorld& hw) {
    HeroState h;
    h.id = id;
    const h3::game::HeroInfo& info = d.db.heroes[size_t(id)];
    h.heroClass = r() % 4 == 0 ? int32_t(r() % h3::game::kHeroClassCount) : info.heroClass;
    h.picture = uint8_t(r() % 4 == 0 ? r() % h3::game::kHeroCount : uint32_t(id));
    if (r() % 3) {
        std::strncpy(h.name, info.name.c_str(), sizeof h.name - 1);
    } else {
        const int n = Between(r, 1, 12);
        for (int k = 0; k < n; ++k) h.name[k] = char('A' + r() % 26);
    }
    h.level = int16_t(Between(r, 1, 40));
    h.experience = int32_t(r() % 3000000);
    h.spellPoints = int16_t(r() % 300);
    for (int8_t& p : h.primarySkill) p = int8_t(Between(r, -3, 110));
    const int skills = r() % 6 == 0 ? 8 : Between(r, 0, 8);
    for (int i = 0; i < skills; ++i) {
        int s;
        do s = int(r() % h3::game::kSecondarySkillCount);
        while (h.secSkill[s]);
        h.secSkill[s] = int8_t(Between(r, 1, 3));
        h.secSkillPosition[s] = int8_t(i + 1);
    }
    h.secSkillCount = skills;
    for (int k = 0; k < 7; ++k) {
        h.armyTypes[k] = r() % 3 == 0 ? -1 : scrstand::RealCreature(d, int(r() % h3::game::kCreatureCount));
        h.armyCounts[k] = h.armyTypes[k] == -1 ? 0 : Between(r, 1, r() % 4 ? 50 : 40000);
    }
    if (r() % 4 == 0) {  // a few stacks of one creature
        const int32_t c = scrstand::RealCreature(d, int(r() % h3::game::kCreatureCount));
        for (int k = 0; k < 7; ++k)
            if (r() % 2) h.armyTypes[k] = c, h.armyCounts[k] = Between(r, 1, 30);
    }
    h.unk48 = uint8_t(r() % 4);
    if (r() % 5 == 0) {
        h.isVisible = 1;
        h.objectBelowFlag = uint8_t(r() % 2);
        h.objectTypeUnder = r() % 2 ? 98 : int32_t(r() % 232);
    }
    h.moraleBonus = int8_t(Between(r, -3, 3));
    h.luckBonus = int8_t(Between(r, -3, 3));
    // Bonuses that sum below -3 (uitest10, a stream of its own): map events and visits add their morale and luck to
    // these bytes without a limit, so a hero can carry -4..-12 (the screens' min(-3) arms of the shown values).
    {
        static test::Stream low(0x10b0a);
        if (low() % 5 == 0) h.moraleBonus = int8_t(Between(low, -12, -4));
        if (low() % 5 == 0) h.luckBonus = int8_t(Between(low, -12, -4));
    }
    if (r() % 20 == 0) h.flags |= 0x400000;
    if (r() % 20 == 0) h.flags |= 0x800000;
    if (r() % 3 == 0) {
        h.customBio = 1;
        h.biography = herotest::RandomText(r, 60);
    }
    // Artifacts through the game's own rules: the slots and the combinations' blocked slots stay consistent.
    const int arts = Between(r, 0, 16);
    for (int k = 0; k < arts; ++k) {
        HeroArtifact a;
        static const int32_t kCombos[] = {129, 130, 131, 132, 133, 134, 135, 136, 137, 138, 139, 140};
        a.id = r() % 6 == 0 ? kCombos[r() % 12] : int32_t(r() % 141);
        a.extra = a.id == 1 ? int32_t(r() % 70) : -1;
        if (a.id == 2) continue;  // the Grail
        h3::game::EquipArtifact(h, a, -1, d.heroTables, hw);
    }
    const int pack = r() % 10 == 0 ? 64 : Between(r, 0, 12);
    for (int k = 0; k < pack; ++k) {
        HeroArtifact a;
        a.id = int32_t(7 + r() % 134);
        a.extra = -1;
        if (r() % 10 == 0) a.id = 1, a.extra = int32_t(r() % 70);
        h3::game::AddToBackpack(h, a);
    }
    scrolldress::Dress(h, d.heroTables, hw);
    return h;
}

struct Rect {
    int x, y, w, h;
    bool In(int px, int py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

// The whole-picture runs: HD's windows over a hero's backpack, on a stream of their own. The button (its place given)
// opens the backpack at the box's corner; the pointer over some cells, a right click, then a cell taken, or a click
// beside; then the artifacts that fit a body slot, by the middle button. All places on the centred 800x600.
void PostHdBackpack(scrstand::Screens& s, std::mt19937& r, Rect button, int boxX, int boxY, const std::vector<Rect>& slots) {
    constexpr int kGridX = 0x12, kGridY = 0x32, kStep = 0x2e, kColumns = 8, kRows = 8, kUsedRows = 2, kSlotCellX = 0x14;
    auto post = [&s](int id, int x, int y, int codeX) {
        Message m;
        m.id = id;
        m.codeX = codeX, m.mouseX = x;
        m.codeY = m.mouseY = y;
        s.Post(m);
    };
    auto click = [&](int x, int y, bool right) {
        post(kMsgMouseMove, x, y, x);
        post(right ? kMsgRightDown : kMsgLeftDown, x, y, x);
        post(right ? kMsgRightUp : kMsgLeftUp, x, y, x);
    };
    auto cell = [&](int& x, int& y) {  // mostly the first rows, where the artifacts are
        x = boxX + kGridX + int(r() % kColumns) * kStep + kStep / 2;
        y = boxY + kGridY + int(r() % (r() % 4 ? kUsedRows : kRows)) * kStep + kStep / 2;
    };
    int x, y;
    for (int opened = 0; opened < 2; ++opened) {
        click(button.x + button.w / 2, button.y + button.h / 2, false);
        for (int k = 0; k < 4; ++k) cell(x, y), post(kMsgMouseMove, x, y, x);
        if (r() % 2) cell(x, y), click(x, y, true);
        if (r() % 4) cell(x, y), click(x, y, false);  // taken; the second time put back
        else click(1, 1, false);
    }
    for (int k = 0; k < 3 && !slots.empty(); ++k) {
        const Rect& slot = slots[r() % slots.size()];
        x = slot.x + slot.w / 2, y = slot.y + slot.h / 2;
        post(kMsgMouseMove, x, y, x);
        post(kMsgHdMouse, x, y, kHdMiddleUp);
        x = slot.x + kSlotCellX, y = slot.y + slot.h + kSlotCellX;  // the first artifact of the window under the slot
        post(kMsgMouseMove, x, y, x);
        click(x, y, r() % 2 == 0);
        click(1, 1, false);
    }
}

}  // namespace

namespace townstand {
HeroState MeetingHero(std::mt19937& r, int id, const scrstand::PortData& d, const h3::game::HeroWorld& hw) {
    return ScreenHero(r, id, d, hw);
}
}  // namespace townstand

// The hero screen on random heroes of the local player (every map kind: the SoD screen has the fifth misc slot),
// heroes not in the local list, the castle open or not, the current player local and human or not.
namespace {
// oor-recheck hero-ui: an edited SSTRAITS.TXT (a LOD text) may leave a skill's level description empty: the hero
// screen's right click on the skill then shows a text without a buffer (THeroScreenWindow::windowHandler's c_str arms,
// 0x4ddc9f / 0x4de0d1 / 0x4de125). For one case each of the 28 x 3 descriptions is kept or emptied, alike in the
// image's records (GOG pointer 0x67dcf0: 16 bytes each, the name then the three descriptions), in the loader's static
// secondarySkillLevelNames[28][3] (GOG 0x698b9c: record -1, a hacked hero's skill -1, reads its tail) and ours.
struct EditedSkillTexts {
    static constexpr uistand::GogAddr kSkillsPtr = 0x67dcf0, kLevelNames = 0x698b9c;
    h3::game::GameDatabase& db;
    std::vector<std::string> saved;
    std::vector<uint32_t> savedPtrs, savedNames, written;  // restored only where our pointer is still there
    uint32_t* Record(int sk, int k) const {
        uint8_t* table = reinterpret_cast<uint8_t*>(uintptr_t(uistand::At<uint32_t>(kSkillsPtr)));
        return reinterpret_cast<uint32_t*>(table + size_t(sk) * 0x10 + 4 + 4 * size_t(k));
    }
    static uint32_t* Static(int sk, int k) { return &uistand::At<uint32_t>(kLevelNames + uint32_t(sk * 3 + k) * 4); }
    EditedSkillTexts(h3::game::GameDatabase& d, std::mt19937& r) : db(d) {
        for (int sk = 0; sk < 28; ++sk)
            for (int k = 0; k < 3; ++k) {
                std::string& t = db.secondarySkills[size_t(sk)].description[k];
                saved.push_back(t);
                savedPtrs.push_back(*Record(sk, k));
                savedNames.push_back(*Static(sk, k));
                if (r() % 2) t.clear();
                *Record(sk, k) = *Static(sk, k) = uint32_t(uintptr_t(t.c_str()));
                written.push_back(*Record(sk, k));
            }
    }
    ~EditedSkillTexts() {
        size_t i = 0;
        for (int sk = 0; sk < 28; ++sk)
            for (int k = 0; k < 3; ++k, ++i) {
                db.secondarySkills[size_t(sk)].description[k] = saved[i];
                if (*Record(sk, k) == written[i]) *Record(sk, k) = savedPtrs[i];
                if (*Static(sk, k) == written[i]) *Static(sk, k) = savedNames[i];
            }
    }
    EditedSkillTexts(const EditedSkillTexts&) = delete;
    EditedSkillTexts& operator=(const EditedSkillTexts&) = delete;
};
}  // namespace

// viewOnly: called when the current player of a case is set; the image runs under SoD_SP's changes for its look at a
// hero, ours with HeroScreenState::viewOnly (hd_diff_sodsp_windows.cpp). Empty: the hero screen itself.
void HeroScreenCases(const std::function<void()>& viewOnly) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    uistand::Stand& st = s.st;
    for (uint32_t a : std::initializer_list<uint32_t>{hv::kNoDismiss, hv::kHeroId, hv::kDragged, hv::kDragged + 4, hv::kStripLive, hv::kCurrentHero,
                       hv::kWindow, hv::kPosition, hv::kArmySlot})
        st.SetGlobal(a, uistand::At<uint32_t>(a));
    std::mt19937 r(4242);
    int bad = 0, cases = 0, dialogs = 0, calls = 0, refused = 0, drags = 0, lossHeroes = 0;
    int artifactEditCases = 0, generalEditCases = 0;
    int hackedOwnerCompared = 0;  // the hacked owner's offer compared (not refused)
    std::array<int, 2> thA5Compared{};  // TH-A5: Tactics' position without a level, a placed skill's level 0 / -1 / -3
    std::map<int, int> refusedAt;  // hero_screen.cpp / screen.cpp line -> cases
    // The loss condition's type (+0x7c) and hero (+0x98) of ours and the image's header, put back after the test.
    uint8_t lossSaved[5], lossSavedRef[5];
    lossSaved[0] = s.game.map.header.raw[0x7c];
    std::memcpy(lossSaved + 1, s.game.map.header.raw.data() + 0x98, 4);
    lossSavedRef[0] = s.refGame[h3mtest::a::kMapInfo + 0x7c];
    std::memcpy(lossSavedRef + 1, s.refGame + h3mtest::a::kMapInfo + 0x98, 4);
    const int n = test::Cases(600);
    for (int c = 0; c < n && bad < 8; ++c) {
        static std::mt19937 skillEdits(4245);  // oor-recheck hero-ui: an edited SSTRAITS.TXT on a quarter of the cases
        std::unique_ptr<EditedSkillTexts> editedSkills;  // made after the stand's reset (which loads the texts again)
        // oor-close-hero (streams of their own): an edited ARTRAITS.TXT on a third of the cases (every description
        // emptied): a backpack artifact clicked shows getDescription's empty string (THeroScreenWindow::windowHandler's
        // c_str arms GOG 0x4de0d1 / 0x4de125); genrltxt.txt all empty on one case in three: the backpack's refusal of a
        // dragged artifact shows getBackpackError's empty text (0x4de265).
        static std::mt19937 artEdits(0x4de0d1), generalEdits(0x4de265);
        std::unique_ptr<blanktext::BlankArtifactDescriptions> editedArtifacts;
        std::unique_ptr<blanktext::BlankGeneralText> blankGeneral;
        const bool editArts = artEdits() % 3 == 0, editGeneral = generalEdits() % 3 == 0;
        // The game.
        h3::map::NewMapGame& g = s.game;
        g.mapKind = int32_t(r() % 3);
        const int local = int(r() % 8);
        g.players = {};
        g.playerTowns = {};
        g.towns.clear();
        for (int p = 0; p < 8; ++p) {
            g.players[size_t(p)].human = uint8_t(r() % 2);
            for (auto& v : g.players[size_t(p)].resources) v = int32_t(r() % 100000);
            g.players[size_t(p)].combinations = uint32_t(r() % 4 == 0 ? r() & 0xfff : 0);
        }
        for (int t = int(r() % 4); t > 0; --t) {
            h3::game::TownState town;
            town.type = uint8_t(r() % 9);
            town.owner = int8_t(r() % 8);
            if (r() % 2) town.builtIncluded |= h3::game::BuildingBit(26);
            const size_t ti = g.towns.size();
            g.towns.push_back(town);
            h3::map::PlayerState& o = g.players[size_t(town.owner)];
            g.playerTowns[size_t(town.owner)].towns[size_t(o.townCount)] = int8_t(ti);
            ++o.townCount;
        }
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        const h3::game::HeroWorld hw = h3::map::HeroWorldOf(g, false);
        std::vector<int> ids;
        for (int i = 0; i < h3::game::kHeroCount; ++i) ids.push_back(i);
        std::shuffle(ids.begin(), ids.end(), r);
        const int count = r() % 8 == 0 ? 8 : Between(r, 1, 8);
        h3::map::PlayerState& lp = g.players[size_t(local)];
        lp.heroCount = int8_t(count);
        for (int k = 0; k < 8; ++k) lp.heroes[size_t(k)] = k < count ? ids[size_t(k)] : -1;
        for (int k = 0; k < count + 2; ++k) {
            HeroState h = ScreenHero(r, ids[size_t(k)], s.port, hw);
            h.owner = int8_t(k < count ? local : r() % 9 - 1);
            g.heroes[size_t(h.id)] = h;
        }
        int shown = r() % 6 == 0 ? ids[size_t(count)] : ids[size_t(r() % uint32_t(count))];
        // A crafted save's army slot of type -2 with creatures (uitest6, its own stream): the strip draws frame 0 of
        // TwCrPort and the status line names it through getArmyName's "" arm (nothing reads the creature table first).
        {
            std::mt19937 rh(uint32_t(c) * 2654435761u + 99u);
            if (rh() % 6 == 0) {
                HeroState& h = g.heroes[size_t(shown)];
                for (int k = 0; k < 7; ++k)
                    if (rh() % 3 == 0) h.armyTypes[k] = -2, h.armyCounts[k] = Between(rh, 1, 60);
            }
        }
        // uitest8 (its own stream): an Intelligence specialist shown (heroes 26, 56, 126: the spell points' line
        // with the specialty factor) or hero 27, a single stack (viewArmy without the dismiss button), every part of a
        // combination worn (an artifact click asks to assemble it).
        bool singleStack = false, comboWorn = false;
        {
            std::mt19937 r8(uint32_t(c) * 2246822519u + 8u);
            const int pos = int(std::find(lp.heroes.begin(), lp.heroes.begin() + count, shown) - lp.heroes.begin());
            if (r8() % 5 == 0 && pos < count) {
                static const int kShown[] = {26, 56, 126, 27};  // and hero 27 (its class name in campaign 15)
                const int x = kShown[r8() % 4];
                if (std::find(lp.heroes.begin(), lp.heroes.end(), x) == lp.heroes.end()) {
                    HeroState h = ScreenHero(r8, x, s.port, hw);
                    h.owner = int8_t(local);
                    if (!h.secSkill[24] && h.secSkillCount < 8) {
                        h.secSkill[24] = int8_t(Between(r8, 1, 3));
                        h.secSkillPosition[24] = int8_t(++h.secSkillCount);
                    }
                    g.heroes[size_t(shown)].owner = -1;
                    g.heroes[size_t(x)] = h;
                    lp.heroes[size_t(pos)] = x;
                    shown = x;
                }
            }
            HeroState& h = g.heroes[size_t(shown)];
            if (r8() % 5 == 0) {
                const int keep = int(r8() % 7);
                if (h.armyTypes[keep] == -1)
                    h.armyTypes[keep] = scrstand::RealCreature(s.port, int(r8() % h3::game::kCreatureCount)),
                    h.armyCounts[keep] = Between(r8, 1, 50);
                for (int k = 0; k < 7; ++k)
                    if (k != keep) h.armyTypes[k] = -1, h.armyCounts[k] = 0;
                singleStack = true;
            }
            if (r8() % 4 == 0) {
                const h3::game::CombinationArtifact& combo =
                    s.port.heroTables.combinations[r8() % h3::game::kCombinationArtifactCount];
                for (int k = 0; k < h3::game::kArtifactSlotCount; ++k)
                    if (h.bodyArtifacts[k].id != -1) h3::game::RemoveArtifact(h, k, s.port.heroTables);
                for (int a = 0; a < 160; ++a)
                    if (combo.parts[a / 32] >> (a % 32) & 1) {
                        HeroArtifact part;
                        part.id = a;
                        h3::game::EquipArtifact(h, part, -1, s.port.heroTables, hw);
                    }
                comboWorn = true;
                g.mapKind = 2;  // the assembly is SoD's
            }
        }
        // Wave 5 (hero_screen.cpp's offer, a stream of its own): one case in five the shown hero's owner byte is hacked
        // (8, 9, 40, 127: the playerData hero::offerCombinationArtifactAssembly GOG 0x4dc100 takes as
        // &m_players[(int8)m_owner] with no check lies over the hero records) with a combination's parts worn, or the
        // combination itself (its comboType arm); a worn part, or the combination, is picked and put back: the
        // combination bits at the overlaid record's +0xe8 are tested and set in the hero bytes there.
        int hackedOwnerSlot = -1;
        {
            static std::mt19937 ownerRng(0x4dc100u);
            if (ownerRng() % 5 == 0) {
                static const int8_t kOwners[] = {8, 9, 40, 127};
                HeroState& h = g.heroes[size_t(shown)];
                h.owner = kOwners[ownerRng() % 4];
                const int combo = int(ownerRng() % h3::game::kCombinationArtifactCount);
                const h3::game::CombinationArtifact& parts = s.port.heroTables.combinations[combo];
                for (int k = 0; k < h3::game::kArtifactSlotCount; ++k)
                    if (h.bodyArtifacts[k].id != -1) h3::game::RemoveArtifact(h, k, s.port.heroTables);
                for (int a = 0; a < 160; ++a)
                    if (parts.parts[a / 32] >> (a % 32) & 1) {
                        HeroArtifact part;
                        part.id = a;
                        h3::game::EquipArtifact(h, part, -1, s.port.heroTables, hw);
                    }
                std::vector<int> worn;
                for (int k = 0; k < h3::game::kArtifactSlotCount; ++k)
                    if (h.bodyArtifacts[k].id >= 0 && k != 16 && k != 17) worn.push_back(k);  // not the war machine 4 / spellbook
                if (!worn.empty()) {
                    hackedOwnerSlot = worn[ownerRng() % worn.size()];
                    if (ownerRng() % 3 == 0 &&
                        h3::game::AssembleCombination(h, combo, hackedOwnerSlot, s.port.heroTables, hw).value_or(false))
                        hackedOwnerSlot = -1;  // the combination's slot is found below
                    if (hackedOwnerSlot < 0)
                        for (int k = 0; k < h3::game::kArtifactSlotCount; ++k)
                            if (h.bodyArtifacts[k].id == parts.id) hackedOwnerSlot = k;
                }
                comboWorn = true;
                g.mapKind = 2;  // the assembly is SoD's
            }
        }
        // uitest12 (a stream of its own): a hacked hero whose skill count is one above the skills it places
        // (hero::getNthSS's -1 for the last place: record -1 of the skill traits table, setupHeroView, the status bar
        // 0x4dbc0a and the skill popup 0x4de566), its level the high byte of army slot 6's count: 1 or 2 (0 draws the
        // icon's frame -1 and 3 makes the popup read an unknown dword as a string: the image faults; ours refuses).
        int minus1Place = -1;  // the place getNthSS answers -1 for (aimed at below)
        {
            static std::mt19937 minus1Rng(0x55a1u);
            if (minus1Rng() % 4 == 0) {
                HeroState& h = g.heroes[size_t(shown)];
                if (h.secSkillCount < 8) {
                    minus1Place = h.secSkillCount;
                    ++h.secSkillCount;
                    const uint32_t level = 1 + minus1Rng() % 2;
                    h.armyCounts[6] = int32_t(level << 24 | (minus1Rng() & 0xffff));
                }
            }
        }
        // TH-A5 (a stream of its own): one case in eight the shown hero without Tactics gets Tactics' position byte
        // 0x80..0xff (never a place: the list is unchanged); setupHeroView's formation button tests the position
        // byte, not the level (GOG 0x4e1daa). One in eight a placed skill (not one the stats or mana read) gets level
        // 0, -1 or -3: g_secondarySkillLevels[level - 1] reads Help.txt's Recruit pointers before the array (0x4e1fea,
        // the status bar 0x4dbc2a).
        int thA5 = 0;
        {
            static std::mt19937 thRng(0x4e1daau);
            const uint32_t pick = thRng() % 8;
            HeroState& h = g.heroes[size_t(shown)];
            if (pick == 0 && h.secSkill[19] == 0) {
                h.secSkillPosition[19] = int8_t(0x80 + thRng() % 0x80);
                thA5 = 1;
            } else if (pick == 1) {
                static const int8_t kLevels[] = {0, -1, -3};
                const int8_t level = kLevels[thRng() % 3];
                for (int k = 0; k < h3::game::kSecondarySkillCount; ++k) {
                    const int place = uint8_t(h.secSkillPosition[k]);
                    if (place < 1 || place > h.secSkillCount || k == 2 || k == 6 || k == 9 || k == 19 || k == 24)
                        continue;
                    // Skill 0 below level 0: its popup (0x4de566) reads record -1's unknown last dword (level -1: a
                    // null string, the image faults in the strcpy at 0x4de58c under H3_FULL) or draws frame -1 (level
                    // -3); ours refuses both. Level 0 reads its own name.
                    if (k == 0 && level < 0) continue;
                    h.secSkill[k] = level;
                    thA5 = 2;
                    break;
                }
            }
        }
        // oor-hero-names (a stream of its own): one case in four the shown hero's name has no NUL in its 13 bytes (a
        // hacked map or save): the name line, the rollovers and getBiography's strcmp read on into the class field.
        {
            static std::mt19937 longNameRng(0x13a3eu);
            if (longNameRng() % 4 == 0)
                for (char& ch : g.heroes[size_t(shown)].name) ch = char('A' + longNameRng() % 26);
        }
        // A campaign game now and then (g_inCampaign, game +0x1f45c the campaign): hero::getClassName names hero 27
        // a sorceress in campaign 15, hero::getBiography gives the campaign portrait's (156) biography in any
        // campaign but 20 - read from the current hero.
        // uitest11 (a stream of its own): one case in eight is campaign 15 with hero 27 shown (the class name's
        // override was not drawn in the sampled run).
        static std::mt19937 force27Rng(0x27f15u);
        const bool force27 = force27Rng() % 8 == 0;
        g.campaign = r() % 5 == 0;
        g.bigCampaignIndex = !g.campaign ? 21 : r() % 3 == 0 ? 15 : r() % 2 ? 20 : int32_t(r() % 21);
        if (force27) g.campaign = true, g.bigCampaignIndex = 15;
        if (g.campaign && (r() % 2 || force27)) {
            HeroState& h = g.heroes[size_t(shown)];
            if (r() % 2) h.picture = 156;
            if ((r() % 2 || force27) && h.owner == local) {  // hero 27 shown (its record moved over)
                HeroState moved = h;
                const int old = shown;
                shown = 27;
                if (g.heroes[27].owner != local) {
                    moved.id = 27;
                    g.heroes[size_t(old)] = g.heroes[27];
                    g.heroes[size_t(old)].id = old;
                    g.heroes[size_t(old)].owner = -1;
                    for (auto& id : lp.heroes)
                        if (id == old) id = 27;
                    g.heroes[27] = moved;
                }
            }
        }
        {  // uitest8: hero 27 shown in campaign 15 now and then (its class name on the portrait's hover)
            std::mt19937 rc(uint32_t(c) * 1597334677u + 27u);
            if (shown == 27 && rc() % 2) {
                g.campaign = true;
                g.bigCampaignIndex = 15;
            }
        }
        int current = r() % 3 == 0 ? int(r() % 8) : local;
        if (hackedOwnerSlot >= 0) current = local, g.players[size_t(local)].human = 1;  // a local human picks it
        s.SetPlayers(local, local, current);
        if (viewOnly) viewOnly();
        const int castle = int(r() % 3 == 0);
        s.SetCastleOpen(castle);
        const int noDismiss = int(r() % 4 == 0);
        s.host.magicTerrain = r() % 3 == 0 ? int(r() % 11) : -1;
        uistand::At<uint32_t>(scrstand::g::kInCampaign) = g.campaign ? 1u : 0u;  // (the stand restores it)
        scrstand::Put32(s.refGame + 0x1f45c, uint32_t(g.bigCampaignIndex));
        // uitest14 (a stream of its own): one case in six the map's loss condition is "lose a hero" naming the shown
        // hero (setupHeroView's checkForDefeatedHeroLoss: no dismiss button, 0x4e1a97); else the header's own, on
        // both sides (put back after the test).
        {
            static std::mt19937 lossStream(0x4e1a97);
            const bool loseShown = lossStream() % 6 == 0;
            g.map.header.SetU8(0x7c, loseShown ? uint8_t(1) : lossSaved[0]);
            std::memcpy(g.map.header.raw.data() + 0x98, loseShown ? reinterpret_cast<const uint8_t*>(&shown) : lossSaved + 1, 4);
            std::memcpy(s.refGame + h3mtest::a::kMapInfo + 0x7c, g.map.header.raw.data() + 0x7c, 1);
            std::memcpy(s.refGame + h3mtest::a::kMapInfo + 0x98, g.map.header.raw.data() + 0x98, 4);
            lossHeroes += loseShown;
        }
        // oor-close-hero: the shown hero of an edited-text case gets a spell scroll at the backpack's first place
        // (getDescription's scroll arm, 0x4de0b7) or, with genrltxt.txt empty, a full backpack (the refusal's text).
        if (editArts || editGeneral) {
            HeroState& h = g.heroes[size_t(shown)];
            std::mt19937 re(uint32_t(c) * 2654435761u + 0x4de0u);
            if (editGeneral) {
                while (h.backpackCount < h3::game::kBackpackSize)
                    h3::game::AddToBackpack(h, {int32_t(7 + re() % 134), -1});
            }
            if (editArts) {
                const int last = std::min<int>(h.backpackCount, h3::game::kBackpackSize - 1);
                for (int k = last; k > 0; --k) h.backpack[k] = h.backpack[k - 1];
                h.backpack[0] = {1, int32_t(re() % 70)};
                if (h.backpackCount < h3::game::kBackpackSize) ++h.backpackCount;
            }
        }
        s.SyncGame();
        s.Reset(uint32_t(r()));
        if (skillEdits() % 4 == 0) editedSkills = std::make_unique<EditedSkillTexts>(s.port.db, skillEdits);
        if (editArts) {
            editedArtifacts = std::make_unique<blanktext::BlankArtifactDescriptions>(
                s.port.db.artifacts, true, [](int) { return true; });
            artifactEditCases += editedArtifacts->On();
        }
        if (editGeneral) {
            blankGeneral = std::make_unique<blanktext::BlankGeneralText>(
                const_cast<h3::game::GameDatabase*>(s.world.db)->texts, true);
            generalEditCases += blankGeneral->On();
        }
        s.world.refused = false;

        // The image: heroView's state, the window, setWinText, the hero's position, setupHeroView.
        int position = -1;
        for (int k = 0; k < count; ++k)
            if (lp.heroes[size_t(k)] == shown) position = k;
        uistand::At<int32_t>(hv::kNoDismiss) = noDismiss;
        uistand::At<int32_t>(hv::kHeroId) = shown;
        uistand::At<int32_t>(hv::kDragged) = -1;
        uistand::At<int32_t>(hv::kDragged + 4) = -1;
        uistand::At<int32_t>(hv::kStripLive) = 0;
        uistand::At<int32_t>(hv::kArmySlot) = -1;
        uistand::At<uint32_t>(hv::kCurrentHero) = uint32_t(uintptr_t(s.RefHero(shown)));
        std::vector<uint8_t> rw(0x100, 0);
        ref::CallThis<void*>(hv::kCtor, static_cast<void*>(rw.data()));
        uistand::At<uint32_t>(hv::kWindow) = uint32_t(uintptr_t(rw.data()));
        ref::CallFast<void>(scrstand::g::kSetWinText, static_cast<void*>(rw.data()), 6);
        uistand::At<int32_t>(hv::kPosition) = position;
        ref::CallThis<void>(hv::kSetup, static_cast<void*>(rw.data()));
        ref::CallThis<void>(scrstand::g::kDrawWindow, static_cast<void*>(rw.data()), 1, kAllWidgetsLow, kAllWidgetsHigh);

        // Ours.
        HeroScreenState state;
        state.noDismiss = noDismiss;
        state.heroId = shown;
        state.currentHero = shown;
        state.viewOnly = bool(viewOnly);
        auto mine = std::make_unique<HeroScreenWindow>(s.world, state);
        SetWinText(s.world, *mine, 6);
        state.heroPosition = position;
        mine->SetupHeroView();
        mine->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        std::string d = s.Compare();
        if (d.empty()) d = s.CompareHeroes();

        if (d.empty()) {
            const HeroScreenWindow& w = *mine;
            std::vector<Rect> avoid, targets;
            for (Widget* wd : mine->widgets) {
                const Rect rc{w.x + wd->x, w.y + wd->y, wd->width, wd->height};
                // With the castle open the locators past the player's heroes take clicks too (hero -1: refused).
                if (castle && wd->id >= 0x82 + count && wd->id < 0x8a)
                    avoid.push_back(rc);
                else targets.push_back(rc);
            }
            auto ok = [&](int px, int py) {
                for (const Rect& a : avoid)
                    if (a.In(px, py)) return false;
                return true;
            };
            Message lost;
            lost.id = kMsgMouseMove;
            s.Post(lost);
            {
                // uitest8: aimed gestures on their own stream, before the random ones: a stack picked, the split
                // button, the pointer over an empty slot (the split prompt); the portrait's hover (hero 27's class in
                // campaign 15); a worn part right-clicked (a complete combination asks to assemble it); the spell points
                // clicked; a picked stack clicked again (viewArmy); the pointer over every army slot.
                std::mt19937 ra(uint32_t(c) * 3266489917u + 5u);
                auto at = [&](int id, int& px, int& py) {
                    for (Widget* wd : mine->widgets)
                        if (wd->id == id) {
                            px = mine->x + wd->x + wd->width / 2;
                            py = mine->y + wd->y + wd->height / 2;
                            return ok(px, py);
                        }
                    return false;
                };
                auto post = [&](int id, int msg, int qualifier) {
                    int px = 0, py = 0;
                    if (!at(id, px, py)) return;
                    Message m;
                    m.codeX = m.mouseX = px;
                    m.codeY = m.mouseY = py;
                    m.qualifier = qualifier;
                    m.id = kMsgMouseMove;
                    s.Post(m);
                    if (msg == kMsgMouseMove) return;
                    m.id = msg;
                    s.Post(m);
                    m.id = msg == kMsgLeftDown ? kMsgLeftUp : kMsgRightUp;
                    s.Post(m);
                };
                const HeroState& sh = g.heroes[size_t(shown)];
                const HeroState& shownHero = g.heroes[size_t(shown)];
                const bool pastTable = std::any_of(std::begin(shownHero.armyTypes), std::end(shownHero.armyTypes),
                                                   [](int32_t t) { return t < -1 || t > 150; });
                const int aimed = shown == 27 && g.campaign ? 1
                                  : pastTable && ra() % 2 ? 0
                                  : comboWorn && ra() % 2 ? 2
                                  : singleStack && ra() % 2 ? 4
                                  : ra() % 2 ? int(ra() % 6) : -1;
                auto inCombo = [&](int32_t id) {
                    if (id < 0 || id >= 160) return false;
                    for (int k = 0; k < h3::game::kCombinationArtifactCount; ++k)
                        if (s.port.heroTables.combinations[k].parts[id / 32] >> (id % 32) & 1) return true;
                    return false;
                };
                int full = -1, empty = -1;
                for (int k = 0; k < 7; ++k)
                    if (sh.armyTypes[k] != -1) {
                        if (full < 0 || ra() % 2) full = k;
                    } else if (empty < 0 || ra() % 2) {
                        empty = k;
                    }
                if (aimed == 0 && full >= 0) {
                    for (int k = 0; k < 7; ++k)  // a stack past the creature table first (getArmyName's "" arms)
                        if (sh.armyTypes[k] < -1 || sh.armyTypes[k] > 150) full = k;
                    post(0x44 + full, kMsgLeftDown, 0);
                    if (ra() % 2) post(0x7f, kMsgLeftDown, 0);
                    if (empty >= 0) post(0x44 + empty, kMsgMouseMove, 0);
                    for (int k = 0; k < 7; ++k) post(0x44 + k, kMsgMouseMove, 0);
                } else if (aimed == 1) {
                    post(0x2d, kMsgMouseMove, 0);
                } else if (aimed == 2) {
                    for (int k = 0; k < h3::game::kArtifactSlotCount; ++k)
                        if (inCombo(sh.bodyArtifacts[k].id) && ra() % 2) {
                            post(0x02 + k, kMsgRightDown, 0);  // SoD: the right click asks
                            if (ra() % 4) s.Answer(0x7805);  // the first message box: assemble the combination
                            break;
                        }
                } else if (aimed == 3) {
                    post(0x6d, ra() % 2 ? kMsgLeftDown : kMsgRightDown, 0);
                } else if (aimed == 4 && full >= 0) {
                    post(0x44 + full, kMsgLeftDown, 0);
                    post(0x44 + full, kMsgLeftDown, 0);
                } else if (aimed == 5) {
                    for (int k = 0; k < 7; ++k) post(0x44 + k, kMsgMouseMove, 0);
                }
                if (hackedOwnerSlot >= 0) {  // the hacked owner's offer: picked and put back, the prompt answered
                    post(0x02 + hackedOwnerSlot, kMsgLeftDown, 0);
                    post(0x02 + hackedOwnerSlot, kMsgLeftDown, 0);
                    if (ra() % 4) s.Answer(0x7805);
                }
                // uitest12: the hacked hero's skill place -1 hovered (the status bar) and right-clicked (the popup).
                // oor-close-hero: the edited-text cases' aimed clicks: the backpack's places right-clicked (the
                // descriptions), a worn artifact picked and put on the full backpack (getBackpackError's text).
                if (editArts)
                    for (int k = 0; k < 5; ++k) post(0x28 + k, kMsgRightDown, 0);
                if (editGeneral) {
                    for (int k = 0; k < 13; ++k)
                        if (sh.bodyArtifacts[k].id >= 7) {
                            post(0x02 + k, kMsgLeftDown, 0);
                            post(0x28, kMsgLeftDown, 0);
                            break;
                        }
                }
                if (minus1Place >= 0) {
                    post(0x4f + minus1Place, kMsgMouseMove, 0);
                    post(0x57 + minus1Place, kMsgRightDown, 0);
                    post(0x5f + minus1Place, kMsgMouseMove, 0);
                }
            }
            if (hdpicture::Asked()) {
                std::mt19937 bag(uint32_t(c) * 2654435761u + 11u);
                std::vector<Rect> slots;
                for (int k = 0; k < h3::game::kArtifactSlotCount; ++k)
                    if (const Widget* wd = mine->GetWidget(0x02 + k)) slots.push_back({mine->x + wd->x, mine->y + wd->y, wd->width, wd->height});
                const Widget* b = mine->GetWidget(HeroScreenWindow::kHdOpenBackpack);
                constexpr int kBoxX = 0xf5, kBoxY = 10;
                if (b && bag() % 2) PostHdBackpack(s, bag, {mine->x + b->x, mine->y + b->y, b->width, b->height}, mine->x + kBoxX, mine->y + kBoxY, slots);
            }
            const int gestures = Between(r, 0, 30);
            for (int i = 0; i < gestures; ++i) {
                int px, py;
                do {
                    if (r() % 5) {
                        const Rect& t = targets[r() % targets.size()];
                        px = t.x + Between(r, 0, t.w - 1);
                        py = t.y + Between(r, 0, t.h - 1);
                    } else {
                        px = Between(r, 0, 799);
                        py = Between(r, 0, 599);
                    }
                } while (!ok(px, py));
                Message m;
                m.codeX = m.mouseX = px;
                m.codeY = m.mouseY = py;
                const int kind = int(r() % 6);
                if (kind == 0) {
                    m.id = kMsgMouseMove;
                    s.Post(m);
                } else if (kind <= 3) {
                    m.id = kMsgMouseMove;
                    s.Post(m);
                    m.id = kMsgLeftDown;
                    if (r() % 6 == 0) m.qualifier = kModShift;
                    s.Post(m);
                    m.id = kMsgLeftUp;
                    s.Post(m);
                } else if (kind == 4) {
                    m.id = kMsgRightDown;
                    s.Post(m);
                    m.id = kMsgRightUp;
                    s.Post(m);
                } else {
                    Message k;
                    k.id = kMsgKeyDown;
                    static const int kKeys[] = {0x2a, 0x36, 0x30, 0x26, 0x14, 0x4b, 0x4d, 0x10, 0x20};
                    k.codeX = kKeys[r() % 9];
                    s.Post(k);
                    k.id = kMsgKeyUp;
                    s.Post(k);
                }
            }
            {  // the turn timer expires before the Escape now and then (CAdvPopup's handler: THeroScreenWindow::
               // exitDialog 0x4dd2a0, net-leftovers); its own stream keeps the other cases unchanged
                // (not in a campaign: the stand's ExpireTurn clears the image's g_inCampaign, isExpired's test)
                std::mt19937 rt(uint32_t(c) * 40503u + 7u);
                if (rt() % 4 == 0 && !g.campaign) {
                    s.onHook = [&s](bool image, int32_t) { s.ExpireTurn(image); };
                    s.PostHook(1);
                }
            }
            Message esc;
            esc.id = kMsgKeyDown;
            esc.codeX = kKeyEscape;
            s.Post(esc);
            esc.id = kMsgKeyUp;
            s.Post(esc);
            static const int kAnswers[] = {0x7805, 0x7806, 0x7801, 0x7802};
            for (int k = 0; k < 12; ++k) s.Answer(kAnswers[r() % 4]);
            const uint32_t clock0 = uint32_t(r());
            uistand::g_clock = clock0;
            if (std::getenv("H3_TRACE")) {
                const HeroState& th = g.heroes[size_t(shown)];
                std::fprintf(stderr, "case %d: hero %d skills %d minus1 %d thA5 %d slot6 %d/%08x levels", c, shown,
                             int(th.secSkillCount), minus1Place, thA5, th.armyTypes[6], uint32_t(th.armyCounts[6]));
                for (int k = 0; k < h3::game::kSecondarySkillCount; ++k)
                    if (th.secSkillPosition[k]) std::fprintf(stderr, " %d:%d@%d", k, th.secSkill[k], th.secSkillPosition[k]);
                std::fprintf(stderr, "\n");
            }
            const int refCalls = s.RunRef(rw.data(), 600);
            uistand::g_clock = clock0;
            const int myCalls = s.RunMine(*mine, 600);
            dialogs += int(s.refDialogs.size());
            calls += int(s.refCalls.size());
            drags += uistand::At<int32_t>(hv::kDragged) != -1;
            d = s.Compare();
            if (d.empty() && refCalls != myCalls)
                d = "handler calls " + std::to_string(refCalls) + " vs " + std::to_string(myCalls);
            if (d.empty()) d = s.CompareHeroes();
            if (d.empty()) {
                const HeroArtifact& dr = state.dragged;
                if (uistand::At<int32_t>(hv::kDragged) != dr.id || uistand::At<int32_t>(hv::kDragged + 4) != dr.extra)
                    d = "dragged artifact";
                else if (uistand::At<int32_t>(hv::kArmySlot) != state.armySlot)
                    d = "army slot";
                else if (uistand::At<int32_t>(hv::kStripLive) != state.armyStripLive)
                    d = "army strip";
                else if (uistand::At<int32_t>(hv::kPosition) != state.heroPosition)
                    d = "hero position";
                else if (uistand::At<uint32_t>(hv::kCurrentHero) != uint32_t(uintptr_t(s.RefHero(state.currentHero))))
                    d = "current hero";
            }
        }
        mine.reset();
        ref::CallThis<void>(hv::kDtor, static_cast<void*>(rw.data()));
        if (d.empty()) d = s.CompareHeroes();
        if (d.empty() && st.refPointers != st.host.pointers) d = "pointers after the destructors";
        ++cases;
        if (s.Refused()) {
            ++refused;
            ++refusedAt[s.world.refused ? s.world.refusedAt : 0];
            continue;
        }
        if (thA5) ++thA5Compared[size_t(thA5 - 1)];
        if (hackedOwnerSlot >= 0 && !s.Refused()) ++hackedOwnerCompared;
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    std::printf("  TH-A5: %d with Tactics' position byte and no level, %d with a skill level of 0 / -1 / -3\n",
                thA5Compared[0], thA5Compared[1]);
    CHECK(thA5Compared[0] > 0 && thA5Compared[1] > 0);
    std::printf("  %d windows (%d not reproduced), %d message boxes, %d other windows, %d left dragging\n", cases,
                refused, dialogs, calls, drags);
    std::printf("  %d shown heroes named by the loss condition (uitest14)\n", lossHeroes);
    std::printf("  oor-close-hero: %d cases with artifact descriptions emptied, %d with genrltxt.txt empty\n",
                artifactEditCases, generalEditCases);
    CHECK(artifactEditCases > 0 && generalEditCases > 0);
    std::printf("  wave 5: %d hacked-owner offers compared\n", hackedOwnerCompared);
    CHECK(hackedOwnerCompared > 0 || viewOnly);
    s.game.map.header.raw[0x7c] = lossSaved[0];
    std::memcpy(s.game.map.header.raw.data() + 0x98, lossSaved + 1, 4);
    s.refGame[h3mtest::a::kMapInfo + 0x7c] = lossSavedRef[0];
    std::memcpy(s.refGame + h3mtest::a::kMapInfo + 0x98, lossSavedRef + 1, 4);
    for (const auto& [line, k] : refusedAt) std::printf("  refused at line %d: %d\n", line, k);
    CHECK_EQ(bad, 0);
}
TEST(Diff_HeroScreen) { HeroScreenCases({}); }
// With the Russian MegaPack's numbers (SUPER_RUS.DLL): the specialty's two lines.
TEST(Diff_MegaPackHeroScreen) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    superrus::SuperRusScope pack;
    CHECK(pack.Ok());
    HeroScreenCases({});
}

namespace {
namespace sb {  // GOG addresses
constexpr uistand::GogAddr kCtor = 0x59bdf0, kDtor = 0x59c8f0;
}  // namespace sb

// oor-recheck hero-ui: an edited SPTRAITS.TXT (a LOD text) may give a spell's description no line break or no text at
// all: the rollover (getSpellDescription's first line, 0x59bb6a) and the right click's dialog then take the arms the
// game's texts never reach. For one book the 70 book spells' four descriptions are each kept, stripped of their line
// breaks or emptied, alike in the image's records (+0x78, GOG pointer 0x687f58) and ours; restored after the book.
struct EditedSpellTexts {
    static constexpr uistand::GogAddr kSpellsPtr = 0x687f58;
    h3::game::GameDatabase& db;
    std::vector<std::string> saved;
    std::vector<uint32_t> savedPtrs, written;  // restored only where our pointer is still there
    EditedSpellTexts(h3::game::GameDatabase& d, std::mt19937& r) : db(d) {
        uint8_t* table = reinterpret_cast<uint8_t*>(uintptr_t(uistand::At<uint32_t>(kSpellsPtr)));
        for (int sp = 0; sp < 70; ++sp)
            for (int k = 0; k < 4; ++k) {
                std::string& t = db.spells[size_t(sp)].description[k];
                saved.push_back(t);
                uint32_t* ptr = reinterpret_cast<uint32_t*>(table + size_t(sp) * 0x88 + 0x78 + 4 * size_t(k));
                savedPtrs.push_back(*ptr);
                const uint32_t mode = r() % 3;
                if (mode == 1) {
                    t.erase(std::remove(t.begin(), t.end(), '\n'), t.end());  // no line break at all
                } else if (mode == 2) {
                    t.clear();
                }
                *ptr = uint32_t(uintptr_t(t.c_str()));
                written.push_back(*ptr);
            }
    }
    ~EditedSpellTexts() {
        uint8_t* table = reinterpret_cast<uint8_t*>(uintptr_t(uistand::At<uint32_t>(kSpellsPtr)));
        size_t i = 0;
        for (int sp = 0; sp < 70; ++sp)
            for (int k = 0; k < 4; ++k, ++i) {
                db.spells[size_t(sp)].description[k] = saved[i];
                uint32_t* ptr = reinterpret_cast<uint32_t*>(table + size_t(sp) * 0x88 + 0x78 + 4 * size_t(k));
                if (*ptr == written[i]) *ptr = savedPtrs[i];
            }
    }
    EditedSpellTexts(const EditedSpellTexts&) = delete;
    EditedSpellTexts& operator=(const EditedSpellTexts&) = delete;
};

// SP-F67: an edited HELP.TXT whose spell book rows (block 10, 11 {hint, right click} pairs) have an empty hint: the
// hover over such a button assigns "" to the rollover (the n = 0 assign arm, TSpellbookWindow::windowHandler GOG
// 0x59d8f8 / 0x59d902). Each hint is kept or emptied alike in the image's g_spellbookHelp (GOG 0x6a52d0, 8 bytes a
// pair) and our Help table's a column; put back after the book.
struct EditedSpellbookHelp {
    static constexpr uistand::GogAddr kSpellbookHelp = 0x6a52d0;
    static constexpr int kBlock = 10, kCount = 11;
    std::vector<const char*>& ours;
    size_t first = 0;
    std::vector<const char*> savedOurs;
    std::vector<uint32_t> savedImage;
    EditedSpellbookHelp(h3::game::GameTexts& t, std::mt19937& r) : ours(t.Table(h3::game::TextTableId::Help).a) {
        for (int b = 0; b < kBlock; ++b) first += size_t(h3::game::kHelpBlocks[b].count);
        uint32_t* image = &uistand::At<uint32_t>(kSpellbookHelp);
        for (int k = 0; k < kCount; ++k) {
            savedImage.push_back(image[2 * k]);
            savedOurs.push_back(first + size_t(k) < ours.size() ? ours[first + size_t(k)] : nullptr);
            if (r() % 2 == 0) continue;
            image[2 * k] = uint32_t(uintptr_t(""));
            if (first + size_t(k) < ours.size()) ours[first + size_t(k)] = "";
        }
    }
    ~EditedSpellbookHelp() {
        uint32_t* image = &uistand::At<uint32_t>(kSpellbookHelp);
        for (int k = 0; k < kCount; ++k) {
            image[2 * k] = savedImage[size_t(k)];
            if (first + size_t(k) < ours.size()) ours[first + size_t(k)] = savedOurs[size_t(k)];
        }
    }
    EditedSpellbookHelp(const EditedSpellbookHelp&) = delete;
    EditedSpellbookHelp& operator=(const EditedSpellbookHelp&) = delete;
};
}  // namespace

// The spellbook on random heroes (learned and artifact spells, school skills, the Armageddon's Blade), opened for
// combat, the adventure map or neither, with or without an enemy army (the cost of the creatures 20/21 and 34/35) and
// magic ground; then page turns, school tabs, the context buttons, the keys, hovers, clicks (a cast closes the book)
// and right clicks. The remembered page, school and context carry over between the books of one hero.
TEST(Diff_HeroSpellbook) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    constexpr uistand::GogAddr kConfigAnimateSpellBook = 0x698758 + 0x30;  // g_config.m_animateSpellBook
    constexpr uistand::GogAddr kLevelStringsGuard = 0x6a34dc;  // the static guard of the five level labels (0x6a34f8)
    const int32_t savedAnimate = uistand::At<int32_t>(kConfigAnimateSpellBook);
    std::mt19937 r(9090);
    int bad = 0, cases = 0, dialogs = 0, refused = 0, casts = 0, pastMasteryCases = 0, pastMasteryRefused = 0;
    int helpEditCases = 0;  // SP-F67
    const int n = test::Cases(400);
    int heroId = 0;
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.mapKind = int32_t(r() % 3);
        const int local = int(r() % 8);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        s.SetPlayers(local, local, local);
        const h3::game::HeroWorld hw = h3::map::HeroWorldOf(g, false);
        if (r() % 3 == 0) heroId = int(r() % h3::game::kHeroCount);  // else the last hero again
        HeroState h = ScreenHero(r, heroId, s.port, hw);
        h.owner = int8_t(r() % 9) - 1;
        for (int sp = 0; sp < 70; ++sp) h.availableSpells[sp] = uint8_t(r() % 3 == 0);
        for (int k : {14, 15, 16, 17}) h.secSkill[k] = int8_t(r() % 4);
        // uitest9, a stream of its own (the cases' other draws stay as they were): every spell known on a quarter
        // of the books (a school with more than one page: gotoPage's later pages of one school, the previous page's
        // turn and right click) and the level labels' static initializers reset on a quarter (the first book of a
        // game: getSpellDescription's or gotoPage's own copy builds them). Not the four school levels below 0: a
        // spell of every school then gets getHighestSchool's whole mask and the sprite name table's fifth entry
        // (NULL), which the original's GetSprite faults on (ours refuses there).
        static std::mt19937 extra(4243);
        const bool allSpells = extra() % 4 == 0;
        if (allSpells)
            for (int sp = 0; sp < 70; ++sp) h.availableSpells[sp] = 1;
        if (extra() % 4 == 0) uistand::At<uint8_t>(kLevelStringsGuard) &= uint8_t(~1u);
        static std::mt19937 edits(4244);  // oor-recheck hero-ui: an edited SPTRAITS.TXT on half the books
        std::unique_ptr<EditedSpellTexts> editedTexts;  // made after the stand's reset (which loads the texts again)
        const bool editTexts = edits() % 2 == 0;
        h.spellPoints = int16_t(r() % 60);
        // QR-F-9, a stream of its own: on a fifth of the books every school at a level past expert (the masteries whose
        // description would land on a text field of a later record). The page draws SPLEV?.def's frame of that level
        // (4 frames) first: ours refuses every such book that shows a spell.
        static std::mt19937 pastMastery(0x5b009);
        bool pastMasteryCase = false;
        if (pastMastery() % 5 == 0 && !scrstand::Screens::pictures) {  // (with HD the book of such a level faults on what lies there)
            // (SP-F62: 4 and 127 too - gotoPage's g_abbSecondarySkillLevels[mastery - 1] comes after the frame.)
            static const int8_t kPast[] = {5, 8, 9, 34, 35, 36, 37, 39, 42, 43, 68, 71, 73, 77, 102, 105, 107, 111, 4, 127};
            const int8_t m = kPast[pastMastery() % (sizeof kPast)];
            for (int k : {14, 15, 16, 17}) h.secSkill[k] = m;
            pastMasteryCase = true;
            ++pastMasteryCases;
        }
        g.heroes[size_t(heroId)] = h;
        int32_t enemy[14] = {};
        const bool withEnemy = r() % 2;
        for (int k = 0; k < 7; ++k) {
            static const int32_t kPick[] = {20, 21, 34, 35, 5, -1};
            enemy[k] = kPick[r() % 6];
            enemy[7 + k] = 5;
        }
        const int context = int(r() % 3);
        const int terrain = r() % 3 == 0 ? int(r() % 11) : -1;
        // g_config.m_animateSpellBook (+0x30): the page turns' videos (videoPlay recorded on both sides).
        const bool animate = r() % 2 == 0;
        s.world.animateSpellBook = animate;
        uistand::At<int32_t>(kConfigAnimateSpellBook) = animate ? 1 : 0;
        s.SyncGame();
        s.Reset(uint32_t(r()));
        if (editTexts) editedTexts = std::make_unique<EditedSpellTexts>(s.port.db, edits);
        static std::mt19937 helpEdits(0x59d8f8);  // SP-F67: an edited HELP.TXT on a quarter of the books
        std::unique_ptr<EditedSpellbookHelp> editedHelp;
        if (helpEdits() % 4 == 0) {
            editedHelp = std::make_unique<EditedSpellbookHelp>(s.port.db.texts, helpEdits);
            ++helpEditCases;
        }
        s.world.refused = false;

        std::vector<uint8_t> rw(0x200, 0);
        ref::CallThis<void*>(sb::kCtor, static_cast<void*>(rw.data()), static_cast<void*>(s.RefHero(heroId)),
                             withEnemy ? static_cast<void*>(enemy) : nullptr, context, terrain);
        ref::CallThis<void>(scrstand::g::kDrawWindow, static_cast<void*>(rw.data()), 1, kAllWidgetsLow, kAllWidgetsHigh);
        auto mine = std::make_unique<SpellbookWindow>(s.world, heroId, withEnemy ? enemy : nullptr, context, terrain);
        mine->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        std::string d = s.Compare();
        if (d.empty()) {
            std::vector<Rect> targets;
            for (Widget* wd : mine->widgets) targets.push_back({mine->x + wd->x, mine->y + wd->y, wd->width, wd->height});
            Message lost;
            lost.id = kMsgMouseMove;
            s.Post(lost);
            // The book of every spell (uitest9): the next page turned, then the previous page's corner right-clicked
            // and clicked (shown on the later pages only).
            if (allSpells)
                for (const auto& [id, kind] : {std::pair{235, 0}, std::pair{234, 1}, std::pair{234, 0}})
                    for (Widget* wd : mine->widgets) {
                        if (wd->id != id) continue;
                        Message m;
                        m.codeX = m.mouseX = mine->x + wd->x + wd->width / 2;
                        m.codeY = m.mouseY = mine->y + wd->y + wd->height / 2;
                        m.id = kMsgMouseMove;
                        s.Post(m);
                        m.id = kind ? kMsgRightDown : kMsgLeftDown;
                        s.Post(m);
                        m.id = kind ? kMsgRightUp : kMsgLeftUp;
                        s.Post(m);
                        break;
                    }
            const int gestures = Between(r, 0, 40);
            for (int i = 0; i < gestures; ++i) {
                Message m;
                const Rect& t = targets[r() % targets.size()];
                m.codeX = m.mouseX = t.x + Between(r, 0, t.w - 1);
                m.codeY = m.mouseY = t.y + Between(r, 0, t.h - 1);
                const int kind = int(r() % 5);
                if (kind == 0) {
                    m.id = kMsgMouseMove;
                    s.Post(m);
                } else if (kind <= 2) {
                    m.id = kMsgMouseMove;
                    s.Post(m);
                    m.id = kMsgLeftDown;
                    s.Post(m);
                    m.id = kMsgLeftUp;
                    s.Post(m);
                } else if (kind == 3) {
                    m.id = kMsgRightDown;
                    s.Post(m);
                    m.id = kMsgRightUp;
                    s.Post(m);
                } else {
                    Message k;
                    k.id = kMsgKeyDown;
                    static const int kKeys[] = {kKeyKp4, kKeyKp6, kKeyKp8, kKeyKp2, 0x1e, 0x2e, 0x10};
                    k.codeX = kKeys[r() % 7];
                    s.Post(k);
                    k.id = kMsgKeyUp;
                    s.Post(k);
                }
            }
            Message esc;
            esc.id = kMsgKeyDown;
            esc.codeX = kKeyEscape;
            s.Post(esc);
            for (int k = 0; k < 8; ++k) s.Answer(0x7801);
            const uint32_t clock0 = uint32_t(r());
            uistand::g_clock = clock0;
            const int refCalls = s.RunRef(rw.data(), 400);
            uistand::g_clock = clock0;
            const int myCalls = s.RunMine(*mine, 400);
            dialogs += int(s.refDialogs.size());
            int ret;
            std::memcpy(&ret, s.st.refWm + 0x38, 4);
            casts += ret >= 0 && ret < 70;
            d = s.Compare();
            if (d.empty() && refCalls != myCalls)
                d = "handler calls " + std::to_string(refCalls) + " vs " + std::to_string(myCalls);
        }
        mine.reset();
        ref::CallThis<void>(sb::kDtor, static_cast<void*>(rw.data()));
        ++cases;
        if (s.Refused()) {
            ++refused;
            pastMasteryRefused += pastMasteryCase;
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    uistand::At<int32_t>(kConfigAnimateSpellBook) = savedAnimate;
    s.world.animateSpellBook = false;
    {  // getSpellDescription's rollover cuts at the first line break: the descriptions without one (uitest9)
        int noBreak = 0;
        for (int sp = 0; sp < 70; ++sp)
            for (const std::string& t : s.world.db->spells[size_t(sp)].description) noBreak += t.find('\n') == std::string::npos;
        std::printf("  %d book descriptions without a line break\n", noBreak);
    }
    std::printf("  %d books (%d not reproduced), %d message boxes, %d spells cast\n", cases, refused, dialogs, casts);
    std::printf("  QR-F-9: %d books with school levels past expert (%d refused)\n", pastMasteryCases, pastMasteryRefused);
    std::printf("  SP-F67: %d books with spell book hints emptied (HELP.TXT)\n", helpEditCases);
    CHECK(pastMasteryRefused > 0 || scrstand::Screens::pictures);  // a book without a spell on its pages draws no level icon
    CHECK_EQ(bad, 0);
}

// TH-F2: TSpellbookWindow::reset (game::resetGame: a new game, the next scenario). A hero's book left on the Water
// tab, page 1, adventure context; then the reset (image 0x59ba80, ours ResetSpellbookMemory, what App::ResetGame calls)
// or not (a loaded save keeps the memory); the same hero's book opened again (for the adventure map or neither): the
// statics and the screen equal the image's.
TEST(Diff_SpellbookReset) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    constexpr uistand::GogAddr kReset = 0x59ba80;
    constexpr uistand::GogAddr kLastPage = 0x684b40, kLastContext = 0x684b44, kLastHero = 0x684b48, kLastSchool = 0x6a34f4;
    std::mt19937 r(0x59ba80);
    int bad = 0, cases = 0;
    for (int c = 0; c < 4 && bad < 8; ++c) {
        const bool reset = c % 2 == 0;
        const int context = c < 2 ? 2 : 1;
        h3::map::NewMapGame& g = s.game;
        const int local = 0;
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[0] = 1;
        s.SetPlayers(local, local, local);
        const h3::game::HeroWorld hw = h3::map::HeroWorldOf(g, false);
        const int heroId = int(r() % h3::game::kHeroCount);
        HeroState h = ScreenHero(r, heroId, s.port, hw);
        h.owner = 0;
        for (int sp = 0; sp < 70; ++sp) h.availableSpells[sp] = 1;
        for (int k : {14, 15, 16, 17}) h.secSkill[k] = 1;
        h.spellPoints = 30;
        g.heroes[size_t(heroId)] = h;
        s.SyncGame();
        s.Reset(uint32_t(r()));
        // The book left before: the Water tab (mask 4), page 1, the adventure context, this hero.
        uistand::At<uint32_t>(kLastSchool) = 4;
        uistand::At<int32_t>(kLastPage) = 1;
        uistand::At<int32_t>(kLastContext) = 1;
        uistand::At<int32_t>(kLastHero) = h.id;
        s.world.spellbook.lastSchool = 4;
        s.world.spellbook.lastPage = 1;
        s.world.spellbook.lastContext = 1;
        s.world.spellbook.lastHeroId = h.id;
        if (reset) {
            ref::CallCdecl<void>(kReset);
            ResetSpellbookMemory(s.world.spellbook);
        }
        std::string d;
        if (uistand::At<uint32_t>(kLastSchool) != s.world.spellbook.lastSchool ||
            uistand::At<int32_t>(kLastPage) != s.world.spellbook.lastPage ||
            uistand::At<int32_t>(kLastContext) != s.world.spellbook.lastContext ||
            uistand::At<int32_t>(kLastHero) != s.world.spellbook.lastHeroId)
            d = "the memory after the reset";
        std::vector<uint8_t> rw(0x200, 0);
        std::unique_ptr<SpellbookWindow> mine;
        if (d.empty()) {
            ref::CallThis<void*>(sb::kCtor, static_cast<void*>(rw.data()), static_cast<void*>(s.RefHero(heroId)), nullptr,
                                 context, -1);
            ref::CallThis<void>(scrstand::g::kDrawWindow, static_cast<void*>(rw.data()), 1, kAllWidgetsLow, kAllWidgetsHigh);
            mine = std::make_unique<SpellbookWindow>(s.world, heroId, nullptr, context, -1);
            mine->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
            d = s.Compare();
            if (d.empty() && (uistand::At<uint32_t>(kLastSchool) != s.world.spellbook.lastSchool ||
                              uistand::At<int32_t>(kLastPage) != s.world.spellbook.lastPage ||
                              uistand::At<int32_t>(kLastContext) != s.world.spellbook.lastContext))
                d = "the memory after the book opened";
            const bool expectAll = reset;
            if (d.empty() && (s.world.spellbook.lastSchool == 15) != expectAll) d = "the school shown";
            mine.reset();
            ref::CallThis<void>(sb::kDtor, static_cast<void*>(rw.data()));
        }
        ++cases;
        if (s.Refused()) d = "not reproduced";
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    std::printf("  %d books after a reset or a loaded save\n", cases);
    CHECK_EQ(bad, 0);
}

namespace {
namespace hm {  // GOG addresses
constexpr uistand::GogAddr kCtor = 0x5ae500, kDoDialog = 0x4b0a10;
constexpr uistand::GogAddr kSplitArmyMode = 0x6a3d08, kSwapManager = 0x6a3d30, kDragged = 0x698a88;
// advManager::heroSwap(left, right) (thiscall): new swapManager, the network trade message (g_remoteOn), doDialog on
// g_executive, delete, redrawAdvScreen(1, 0) (recorded).
constexpr uistand::GogAddr kHeroSwap = 0x4aadf0, kRedrawAdvScreen = 0x417420, kExecutive = 0x699500;
int g_redraws = 0;
void __fastcall RecRedrawAdvScreen(void*, void*, int, int) { ++g_redraws; }
// TH-T1: ::sendChat (fastcall text, toWho) recorded; g_chatMan (0x48 bytes) and its calls.
constexpr uistand::GogAddr kSendChat = 0x5547c0, kChatMan = 0x69d7b0, kSetMaxLines = 0x5540d0, kAddChat = 0x553840;
std::vector<std::string>* g_refChat = nullptr;
void __fastcall RecSendChat(const char* text, int toWho) {
    if (g_refChat) g_refChat->push_back("chat " + std::string(text ? text : "") + " " + std::to_string(toWho));
}
// A key of the chat line's: Tab now and then, letters, digits, the editing keys, Enter / Escape / F1..F8.
int ChatKey(std::mt19937& r) {
    switch (r() % 12) {
    case 0:
    case 1: return kKeyTab;
    case 2: return kKeyEnter;
    case 3: return kKeyEscape;
    case 4: return kKeyF1 + int(r() % 8);
    case 5: return kKeyAsciiBackspace;
    case 6: return '0' + int(r() % 10);
    case 7: return " .,!?-"[r() % 6];
    default: return 'a' + int(r() % 26);
    }
}
}  // namespace hm
}  // namespace

// The hero meeting (advManager::heroSwap's dialog): two random heroes of the local player, or the local player's
// with another's, through executive::doDialog on both sides: hovers (the status line), the stat and skill boxes,
// armies selected, moved, merged, swapped and split (the split window recorded), the refresh buttons' split mode,
// artifacts dragged between the heroes' bodies and backpacks with the combination prompts, the backpack arrows, the
// quest log, ending with the OK button; the heroes, the dragged artifact (given back by close) and g_splitArmyMode.
TEST(Diff_HeroMeeting) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    uistand::Stand& st = s.st;
    std::vector<uint8_t> adv(0x1000, 0), exec(0x100, 0);
    st.SetGlobal(uistand::g::kAdvManager, uint32_t(uintptr_t(adv.data())));
    for (uint32_t a : std::initializer_list<uint32_t>{hm::kSplitArmyMode, hm::kSwapManager, hm::kDragged, hm::kDragged + 4})
        st.SetGlobal(a, uistand::At<uint32_t>(a));
    st.SetGlobal(hm::kExecutive, uint32_t(uintptr_t(exec.data())));
    st.Patch(hm::kRedrawAdvScreen, uistand::Jump(hm::kRedrawAdvScreen, reinterpret_cast<const void*>(&hm::RecRedrawAdvScreen)));
    int viaHeroSwap = 0;
    uistand::At<int32_t>(hm::kSplitArmyMode) = 0;
    std::mt19937 r(7171);
    int bad = 0, cases = 0, dialogs = 0, calls = 0, refused = 0;
    int splitMode = 0, hotseats = 0;
    int minus2Cases = 0, minus2Refused = 0;  // BT-Q7-6
    // TH-T1: the trade's chat line - ::sendChat recorded on both sides (ours world.sendChat) - and the chat manager's
    // lines (g_chatMan / world.chat) shown by swapManager::main's refresh.
    std::vector<std::string> refChat, myChat;
    hm::g_refChat = &refChat;
    st.Patch(hm::kSendChat, uistand::Jump(hm::kSendChat, reinterpret_cast<const void*>(&hm::RecSendChat)));
    s.world.sendChat = [&myChat](const char* text, int toWho) {
        myChat.push_back("chat " + std::string(text ? text : "") + " " + std::to_string(toWho));
    };
    h3::ui::advmap::ChatHost chatHost;
    chatHost.time = [] { return uistand::ClockTime(); };
    chatHost.samplePlaying = [](uint32_t) { return false; };
    chatHost.memorySample = [](int) { return 0u; };
    chatHost.turnClose = [](uint32_t) { return false; };
    chatHost.displayBlocked = [] { return false; };
    uint8_t savedChatMan[0x48];
    std::memcpy(savedChatMan, reinterpret_cast<void*>(uintptr_t(hm::kChatMan)), sizeof savedChatMan);
    int chatCases = 0, chatKeys = 0, chatSent = 0, chatLineCases = 0;
    std::map<int, int> refusedAt;  // hero_meeting.cpp / screen.cpp line (0: a text drawing) -> cases
    uint8_t savedCampaign[8];  // the blade cases' campaign fields (game+0x1f458..), restored after the loop
    std::memcpy(savedCampaign, s.refGame + 0x1f458, 8);
    struct {
        bool campaign;
        int32_t bigCampaignIndex;
        int8_t campaignMapIndex;
    } savedOurs{s.game.campaign, s.game.bigCampaignIndex, s.game.campaignMapIndex};
    const int n = test::Cases(400);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.mapKind = int32_t(r() % 3);
        const int local = int(r() % 8);
        g.players = {};
        for (auto& p : g.players) {
            p.human = uint8_t(r() % 2);
            p.combinations = uint32_t(r() % 4 == 0 ? r() & 0xfff : 0);
        }
        g.players[size_t(local)].human = 1;
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        const h3::game::HeroWorld hw = h3::map::HeroWorldOf(g, false);
        const int left = int(r() % h3::game::kHeroCount);
        int right;
        do right = int(r() % h3::game::kHeroCount);
        while (right == left);
        HeroState a = ScreenHero(r, left, s.port, hw), b = ScreenHero(r, right, s.port, hw);
        a.owner = int8_t(r() % 5 == 0 ? r() % 8 : local);
        b.owner = int8_t(r() % 3 == 0 ? r() % 8 : a.owner);
        // uitest12, a stream of its own: on a fifth of the cases a weapon on the left hero and Armageddon's Blade (128)
        // on the right one, both the local player's; the left weapon is taken and dropped on the Blade first. Three
        // times in four inside a campaign (g_inCampaign), mostly campaign 7's scenario 7 (handleArtifactClick's
        // campaign::isCurrentScenario rule: genrltxt 762 unless the hero is 148); the hot-seat cases' teams decide
        // the swap's team check (0x5af8ef).
        static std::mt19937 blade(0xb1ade);
        const bool bladeCase = blade() % 5 == 0;
        const bool campaignCase = bladeCase && blade() % 4 != 0;
        if (bladeCase) {
            a.owner = int8_t(local);
            b.owner = int8_t(blade() % 2 ? local : (local + 1 + int(blade() % 7)) % 8);
            const h3::game::HeroWorld hwb = h3::map::HeroWorldOf(g, false);
            if (b.bodyArtifacts[3].id != -1) h3::game::RemoveArtifact(b, 3, s.port.heroTables);
            if (b.bodyArtifacts[3].id == -1) h3::game::EquipArtifact(b, HeroArtifact{128, -1}, 3, s.port.heroTables, hwb);
            if (a.bodyArtifacts[3].id == -1) h3::game::EquipArtifact(a, HeroArtifact{7, -1}, 3, s.port.heroTables, hwb);
        }
        // uitest12, a stream of its own: on a fifth of the cases the left hero keeps one stack (slot 0) and the right
        // hero's slot 6 is empty; that stack is clicked, then the right slot 6, with Shift half the time (swapMons'
        // last-stack refusal 0x5b0e3c; in the hot-seat cases handleMonster's split arm with the destination's team).
        static std::mt19937 lastStack(0x1a575);
        const bool lastStackCase = lastStack() % 5 == 0;
        const bool lastStackShift = lastStack() % 2 == 0;
        if (lastStackCase) {
            if (a.armyTypes[0] == -1) {
                for (int k = 1; k < 7; ++k)
                    if (a.armyTypes[k] != -1) {
                        a.armyTypes[0] = a.armyTypes[k];
                        a.armyCounts[0] = a.armyCounts[k];
                        break;
                    }
                if (a.armyTypes[0] == -1) a.armyTypes[0] = 0, a.armyCounts[0] = 5;
            }
            for (int k = 1; k < 7; ++k) a.armyTypes[k] = -1, a.armyCounts[k] = 0;
            b.armyTypes[6] = -1;
            b.armyCounts[6] = 0;
            if (lastStack() % 2) b.owner = int8_t((local + 1 + int(lastStack() % 7)) % 8);
        }
        // BT-Q7-6, a stream of its own: on a sixth of the cases a crafted save's army slot of type -2 with creatures on
        // the left hero, hovered first: the portrait frame 0, morale over akCreatureTypeTraits[-2] (the static row
        // before the table) and the rollover's getArmyName "" arm (swapManager::setRolloverText 0x5b0b19).
        static std::mt19937 minus2(0xb7a6);
        const bool minus2Case = minus2() % 6 == 0;
        const int minus2Slot = int(minus2() % 7);
        if (minus2Case) {
            a.armyTypes[minus2Slot] = -2;
            a.armyCounts[minus2Slot] = Between(minus2, 1, 60);
            ++minus2Cases;
        }
        g.campaign = campaignCase || savedOurs.campaign;
        g.bigCampaignIndex = campaignCase ? (blade() % 4 ? 7 : 6) : savedOurs.bigCampaignIndex;
        g.campaignMapIndex = int8_t(campaignCase ? (blade() % 4 ? 7 : 3) : savedOurs.campaignMapIndex);
        g.heroes[size_t(left)] = a;
        g.heroes[size_t(right)] = b;
        s.SetPlayers(local, local, local);
        uistand::At<uint8_t>(scrstand::g::kInCampaign) = uint8_t(campaignCase);
        std::memcpy(s.refGame + 0x1f458, savedCampaign, 8);
        if (campaignCase) {
            scrstand::Put32(s.refGame + 0x1f45c, uint32_t(g.bigCampaignIndex));
            s.refGame[0x1f45a] = uint8_t(g.campaignMapIndex);
        }
        s.SyncGame();
        // A hot-seat game now and then (g_mpNetProtocol 3): canModHero asks game::onSameTeam of each hero's owner
        // and the local seat, over random teams (the map header's, game+0x1f879).
        const bool hotseat = r() % 4 == 0;
        for (int p = 0; p < 8; ++p) {
            const uint8_t team = uint8_t(r() % 3);
            g.map.header.raw[0x0d + size_t(p)] = team;
            s.refGame[0x1f879 + p] = team;
        }
        uistand::At<int32_t>(scrstand::g::kNetProtocol) = hotseat ? 3 : 0;
        s.world.hotseat = hotseat;
        hotseats += hotseat;
        s.Reset(uint32_t(r()));
        uistand::At<int32_t>(hm::kSplitArmyMode) = splitMode;

        std::vector<Rect> targets, armySlots;
        Rect weaponSlots[2] = {}, stackSlots[2] = {}, leftSlots[7] = {}, bagButtons[2] = {};
        std::vector<Rect> dollSlots[2];
        {
            // The widgets' rectangles from our window (built on the side, not drawn).
            SwapWindow probe(s.world, std::array<int, 2>{left, right}.data());
            for (Widget* wd : probe.widgets) {
                if (wd->id != 0x12c) targets.push_back({wd->x, wd->y, wd->width, wd->height});
                if (wd->id >= 13 && wd->id < 27) armySlots.push_back({wd->x, wd->y, wd->width, wd->height});  // the stacks
                if (wd->id >= 13 && wd->id < 20) leftSlots[wd->id - 13] = {wd->x, wd->y, wd->width, wd->height};
                for (int side = 0; side < 2; ++side) {
                    const int doll0 = side ? 0x2e : 0x1b;  // hd_hero_meeting.cpp's kDollRight0, kDoll0
                    if (wd->id >= doll0 && wd->id < doll0 + h3::game::kArtifactSlotCount)
                        dollSlots[side].push_back({wd->x, wd->y, wd->width, wd->height});
                    if (wd->id == HeroScreenWindow::kHdOpenBackpack + side) bagButtons[side] = {wd->x, wd->y, wd->width, wd->height};
                }
                if (wd->id == 30) weaponSlots[0] = {wd->x, wd->y, wd->width, wd->height};  // the weapon slots
                if (wd->id == 49) weaponSlots[1] = {wd->x, wd->y, wd->width, wd->height};
                if (wd->id == 13) stackSlots[0] = {wd->x, wd->y, wd->width, wd->height};  // left slot 0, right slot 6
                if (wd->id == 26) stackSlots[1] = {wd->x, wd->y, wd->width, wd->height};
            }
        }
        s.Reset(uint32_t(r()));
        uistand::At<int32_t>(hm::kSplitArmyMode) = splitMode;
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        if (minus2Case) {  // BT-Q7-6: the -2 slot hovered (its rollover on the status line)
            const Rect& t = leftSlots[minus2Slot];
            Message m;
            m.codeX = m.mouseX = t.x + Between(minus2, 0, t.w - 1);
            m.codeY = m.mouseY = t.y + Between(minus2, 0, t.h - 1);
            m.id = kMsgMouseMove;
            s.Post(m);
        }
        // uitest9, a stream of its own: in the hot-seat cases, pairs of clicks on the two heroes' stacks first (a
        // stack picked, then another with Shift half the time: handleMonster's split arm and its inlined canModHero
        // with the hot-seat team check of the destination).
        if (lastStackCase)
            for (int k = 0; k < 2; ++k) {
                const Rect& t = stackSlots[k];
                Message m;
                m.codeX = m.mouseX = t.x + Between(lastStack, 0, t.w - 1);
                m.codeY = m.mouseY = t.y + Between(lastStack, 0, t.h - 1);
                m.id = kMsgMouseMove;
                s.Post(m);
                m.id = kMsgLeftDown;
                if (k == 1 && (lastStackShift || hotseat)) m.qualifier = kModShift;
                s.Post(m);
                m.id = kMsgLeftUp;
                s.Post(m);
            }
        if (hdpicture::Asked()) {
            std::mt19937 bag(uint32_t(c) * 2654435761u + 13u);
            constexpr int kBoxX = 8, kBoxStep = 0x17b, kBoxY = kScreenHeight - 0x1d3;
            const int side = int(bag() % 2);
            if (bag() % 2) PostHdBackpack(s, bag, bagButtons[side], kBoxX + side * kBoxStep, kBoxY, dollSlots[side]);
        }
        if (bladeCase)  // the left weapon taken and dropped on the right hero's Blade
            for (const Rect& t : weaponSlots) {
                Message m;
                m.codeX = m.mouseX = t.x + Between(blade, 0, t.w - 1);
                m.codeY = m.mouseY = t.y + Between(blade, 0, t.h - 1);
                m.id = kMsgMouseMove;
                s.Post(m);
                m.id = kMsgLeftDown;
                s.Post(m);
                m.id = kMsgLeftUp;
                s.Post(m);
            }
        // uitest12, the same stream: a right press on a random point of the screen on a quarter of the cases (one on
        // no widget reaches swapManager::main's raw RIGHT_BUTTON_DOWN arm: getCurrQuals never sets 0x200, only the
        // widgets do when they take the press).
        if (blade() % 4 == 0) {
            Message m;
            m.codeX = m.mouseX = int(blade() % 800);
            m.codeY = m.mouseY = int(blade() % 600);
            m.id = kMsgMouseMove;
            s.Post(m);
            m.id = kMsgRightDown;
            s.Post(m);
            m.id = kMsgRightUp;
            s.Post(m);
        }
        static std::mt19937 seat(3313);
        if (hotseat && !armySlots.empty())
            for (int i = Between(seat, 1, 4); i > 0; --i)
                for (int k = 0; k < 2; ++k) {
                    const Rect& t = armySlots[seat() % armySlots.size()];
                    Message m;
                    m.codeX = m.mouseX = t.x + Between(seat, 0, t.w - 1);
                    m.codeY = m.mouseY = t.y + Between(seat, 0, t.h - 1);
                    m.id = kMsgMouseMove;
                    s.Post(m);
                    m.id = kMsgLeftDown;
                    if (k == 1 && seat() % 2) m.qualifier = kModShift;
                    s.Post(m);
                    m.id = kMsgLeftUp;
                    s.Post(m);
                }
        for (int i = Between(r, 0, 30); i > 0; --i) {
            const Rect& t = targets[r() % targets.size()];
            Message m;
            m.codeX = m.mouseX = t.x + Between(r, 0, t.w - 1);
            m.codeY = m.mouseY = t.y + Between(r, 0, t.h - 1);
            const int kind = int(r() % 6);
            m.id = kMsgMouseMove;
            s.Post(m);
            if (kind <= 2) {
                m.id = kMsgLeftDown;
                if (r() % 6 == 0) m.qualifier = kModShift;
                s.Post(m);
                m.id = kMsgLeftUp;
                s.Post(m);
            } else if (kind == 3) {
                m.id = kMsgRightDown;
                s.Post(m);
                m.id = kMsgRightUp;
                s.Post(m);
            }
        }
        // TH-T1, a stream of its own: on a third of the cases keys for the chat line (Tab first), on half of those
        // chat lines in both chat managers before the meeting opens.
        static std::mt19937 chat(0x5ae370u);
        const bool chatCase = chat() % 3 == 0;
        const bool chatLines = chatCase && chat() % 2 == 0;
        std::unique_ptr<h3::ui::advmap::ChatManager> myChatMan;
        refChat.clear();
        myChat.clear();
        if (chatCase) {
            ++chatCases;
            for (int k = 0, n = Between(chat, 3, 24); k < n; ++k) {
                Message m;
                m.id = kMsgKeyDown;
                m.codeX = k == 0 ? kKeyTab : hm::ChatKey(chat);
                if (chat() % 8 == 0) m.qualifier = 1;  // shift
                s.Post(m);
                ++chatKeys;
            }
            // Escape last: an active line with no text keeps every Enter (the stand's closing key) without sending -
            // the meeting would never end, in the original as in ours. (On an inactive line it ends the meeting.)
            Message m;
            m.id = kMsgKeyDown;
            m.codeX = kKeyEscape;
            s.Post(m);
        }
        if (chatLines) {
            ++chatLineCases;
            uint8_t* man = reinterpret_cast<uint8_t*>(uintptr_t(hm::kChatMan));
            std::memset(man, 0, 0x48);
            const int lines = 20, minus1 = -1;
            std::memcpy(man + 0x1c, &lines, 4);
            std::memcpy(man + 0x20, &minus1, 4);
            man[0x14] = 1;
            ref::CallThis<void>(hm::kSetMaxLines, static_cast<void*>(man), lines);
            void* records;
            void* buffer;
            std::memcpy(&records, man, 4);
            std::memcpy(&buffer, man + 0xc, 4);
            std::memset(records, 0, 20 * 0x88);
            std::memset(buffer, 0, 20 * 127);
            myChatMan = std::make_unique<h3::ui::advmap::ChatManager>(lines);
            for (int k = Between(chat, 1, 26); k > 0; --k) {
                std::string t;
                for (int i = Between(chat, 1, 90); i > 0; --i) t += char(chat() % 7 == 0 ? ' ' : 'a' + chat() % 26);
                ref::CallCdecl<void>(hm::kAddChat, static_cast<void*>(man), "%s", t.c_str());
                myChatMan->AddChat(t, chatHost);
            }
            s.world.chat = myChatMan.get();
            s.world.chatHost = &chatHost;
        }
        static const int kAnswers[] = {0x7805, 0x7806};
        for (int k = 0; k < 8; ++k) s.Answer(kAnswers[r() % 2]);
        // (not in the campaign cases: the turn timer does not run in a campaign; the stand clears g_inCampaign)
        if (r() % 4 == 0 && !campaignCase) {  // the turn timer expires before the Escapes (CAdvPopup's handler: exitDialog)
            s.onHook = [&s](bool image, int32_t) { s.ExpireTurn(image); };
            s.PostHook(1);
        }
        s.escapeWhenDone = true;
        s.escapeKey = kKeyEnter;
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        std::memset(exec.data(), 0, exec.size());
        if (c % 2 == 0) {
            // Every other case through advManager::heroSwap itself (the manager on the image's heap).
            hm::g_redraws = 0;
            ref::CallThis<void>(hm::kHeroSwap, static_cast<void*>(adv.data()), static_cast<void*>(s.RefHero(left)),
                                static_cast<void*>(s.RefHero(right)));
            if (hm::g_redraws != 1) test::Fail(__FILE__, __LINE__, "heroSwap: redrawAdvScreen " + std::to_string(hm::g_redraws));
            ++viaHeroSwap;
        } else {
            std::vector<uint8_t> mgr(0x100, 0);
            ref::CallThis<void*>(hm::kCtor, static_cast<void*>(mgr.data()), static_cast<void*>(s.RefHero(left)),
                                 static_cast<void*>(s.RefHero(right)));
            ref::CallThis<int>(hm::kDoDialog, static_cast<void*>(exec.data()), static_cast<void*>(mgr.data()));
        }
        uistand::g_clock = clock0;
        HeroScreenState state;
        if (c % 2 == 0) {
            // Ours through the visit windows' HeroSwap: the meeting, then redrawAdvScreen(1, 0) once (L1-09).
            ScreenVisitWindows windows(s.world, h3::town::RecruitWorld{}, h3::town::MarketWorld{});
            windows.SplitArmyMode() = splitMode;
            int ourRedraws = 0;
            windows.redrawAdvScreen = [&ourRedraws] { ++ourRedraws; };
            windows.HeroSwap(left, right);
            state.dragged = windows.HeroState().dragged;
            splitMode = windows.SplitArmyMode();
            if (ourRedraws != hm::g_redraws)
                test::Fail(__FILE__, __LINE__, "heroSwap: our redrawAdvScreen " + std::to_string(ourRedraws) + ", image " +
                                                   std::to_string(hm::g_redraws));
        } else {
            RunHeroSwap(s.world, state, left, right, splitMode);
        }
        if (std::getenv("H3_TRACE"))
            std::fprintf(stderr, "case %d: blade %d campaign %d ours %d image %d heroSwap %d\n", c, bladeCase, campaignCase,
                         int(g.campaign), int(uistand::At<uint8_t>(scrstand::g::kInCampaign)), c % 2 == 0);
        uistand::At<int32_t>(scrstand::g::kNetProtocol) = 0;
        s.world.hotseat = false;
        dialogs += int(s.refDialogs.size());
        calls += int(s.refCalls.size());
        std::string d = s.Compare();
        if (!d.empty())
            if (const std::string heroes = s.CompareHeroes(); !heroes.empty()) d += "; " + heroes;
        if (d.empty()) d = s.CompareHeroes();
        if (d.empty() && refChat != myChat)
            d = "chat lines sent " + std::to_string(refChat.size()) + " vs " + std::to_string(myChat.size()) +
                (refChat.empty() ? "" : " first " + refChat.front()) + (myChat.empty() ? "" : " / " + myChat.front());
        chatSent += int(refChat.size());
        if (chatLines) {
            std::memcpy(reinterpret_cast<void*>(uintptr_t(hm::kChatMan)), savedChatMan, sizeof savedChatMan);
            s.world.chat = nullptr;
            s.world.chatHost = nullptr;
        }
        if (d.empty() && uistand::At<int32_t>(hm::kDragged) != state.dragged.id) d = "dragged artifact";
        if (d.empty() && uistand::At<int32_t>(hm::kSplitArmyMode) != splitMode) d = "split mode";
        ++cases;
        if (s.Refused()) {
            ++refused;
            minus2Refused += minus2Case;
            ++refusedAt[s.world.refused ? s.world.refusedAt : 0];
            splitMode = uistand::At<int32_t>(hm::kSplitArmyMode);
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
        splitMode = uistand::At<int32_t>(hm::kSplitArmyMode);
    }
    hm::g_refChat = nullptr;
    s.world.sendChat = nullptr;
    std::printf("  TH-T1: %d meetings with chat keys (%d keys, %d lines sent), %d with chat lines shown\n", chatCases,
                chatKeys, chatSent, chatLineCases);
    CHECK(chatSent > 0 && chatLineCases > 0);
    uistand::At<uint8_t>(scrstand::g::kInCampaign) = 0;
    std::memcpy(s.refGame + 0x1f458, savedCampaign, 8);
    s.game.campaign = savedOurs.campaign;
    s.game.bigCampaignIndex = savedOurs.bigCampaignIndex;
    s.game.campaignMapIndex = savedOurs.campaignMapIndex;
    std::printf("  %d meetings (%d not reproduced, %d hot-seat), %d message boxes, %d other windows\n", cases, refused,
                hotseats, dialogs, calls);
    for (const auto& [line, k] : refusedAt) std::printf("  refused at line %d: %d\n", line, k);
    std::printf("  %d meetings with a -2 army slot hovered (%d not reproduced)\n", minus2Cases, minus2Refused);
    CHECK(minus2Cases > 0);
    // With HD Mod's meeting its arrows sort the army by HD's own table of the upgrades, which stands on the heap: the
    // words before it (creature -2) are whatever lies there, and ours refuses the move.
    if (h3::mod::Current().hd.heroMeeting) CHECK(minus2Refused <= 1 + minus2Cases / 8);
    else CHECK_EQ(minus2Refused, 0);
    CHECK_EQ(bad, 0);
}

namespace {
namespace hn {  // GOG addresses
constexpr uistand::GogAddr kRemoteOn = 0x69954c, kDPlay = 0x69d808, kDPlayVtable = 0x640d04;
constexpr uistand::GogAddr kGetRemoteData = 0x553040, kTransmit = 0x5545f0, kReceiveChat = 0x554a20;
constexpr ref::Addr kNew = {0x617492, 0x616532};
}  // namespace hn

// The scripted network messages of a meeting (both sides take them in the same order, one per getRemoteData).
std::deque<std::vector<uint8_t>> g_refQueue, g_myQueue;
std::vector<std::string> g_netRef, g_netMy;
std::vector<std::vector<uint8_t>> g_sentRef, g_sentMy;

std::string NetLine(const h3::net::NetMsg* m, int toWho, int compress, int guaranteed) {
    return "transmit " + std::to_string(m->subType) + " to " + std::to_string(toWho) + " " + std::to_string(compress) +
           std::to_string(guaranteed);
}
uint32_t __fastcall RefGetRemoteData(void*, void*, int, void*) {
    if (g_refQueue.empty()) return 0;
    std::vector<uint8_t> m = std::move(g_refQueue.front());
    g_refQueue.pop_front();
    if (m.empty()) return 0;
    auto* p = static_cast<uint8_t*>(ref::CallCdecl<void*>(hn::kNew, unsigned(m.size())));
    std::memcpy(p, m.data(), m.size());
    return uint32_t(uintptr_t(p));
}
int __fastcall RefTransmitNet(const h3::net::NetMsg* m, int toWho, int compress, int guaranteed) {
    const auto* p = reinterpret_cast<const uint8_t*>(m);
    g_sentRef.emplace_back(p, p + m->size);
    g_netRef.push_back(NetLine(m, toWho, compress & 0xff, guaranteed & 0xff));
    return 1;
}
void __fastcall RefReceiveChat(const char* text, int from) {
    g_netRef.push_back(std::string("chat ") + text + " " + std::to_string(from));
}

class MeetingHost : public nettest::StubNetGameHost {
public:
    bool HasDPlay() override { return true; }
    NetMsg* GetRemoteData() override {
        if (g_myQueue.empty()) return nullptr;
        std::vector<uint8_t> m = std::move(g_myQueue.front());
        g_myQueue.pop_front();
        if (m.empty()) return nullptr;
        char* p = new char[m.size()];
        std::memcpy(p, m.data(), m.size());
        return reinterpret_cast<NetMsg*>(p);
    }
    int32_t Transmit(const NetMsg* m, int32_t toWho, bool compress, bool guaranteed) override {
        const auto* p = reinterpret_cast<const uint8_t*>(m);
        g_sentMy.emplace_back(p, p + m->size);
        g_netMy.push_back(NetLine(m, toWho, compress, guaranteed));
        return 1;
    }
    void ReceiveChat(const char* text, int32_t from) override {
        g_netMy.push_back(std::string("chat ") + text + " " + std::to_string(from));
    }
    void** SessionHandlerSlot() override { return &handler; }
    void* handler = nullptr;
};

// g_dPlay->getNetMsgHandler() for the popups opened in the meeting: its own handler, as the image's.
class MeetingPump : public h3::ui::screens::NetPopupPump {
public:
    MeetingPump(h3::net::NetGameState& s, MeetingHost& h) : state(s), host(h) {}
    uint8_t& InPopup() override { return Handler() ? Handler()->inPopup : none; }
    void CheckHandleNet(uint8_t popup, uint8_t* received) override {
        if (Handler()) Handler()->CheckHandleNet(state, host, popup, received);
    }
    bool AbortPopupMsg() override { return Handler() && Handler()->GetAbortPopupMsg() != nullptr; }
    h3::net::NetMsgHandlerBase* Handler() { return static_cast<h3::net::NetMsgHandlerBase*>(*host.SessionHandlerSlot()); }
    h3::net::NetGameState& state;
    MeetingHost& host;
    uint8_t none = 0;
};

// Two sent messages with the heroes' biography objects masked (the sender's std::string: allocator, _Ptr, _Res).
bool SameSent(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b) {
    if (a.size() != b.size()) return false;
    for (size_t k = 0; k < a.size(); ++k) {
        if (a.size() == 0x938 && k >= 0x14) {
            const size_t off = (k - 0x14) % h3::game::kHeroStateSize;
            if (off >= 0x3da && off < 0x3ea && !(off >= 0x3e2 && off < 0x3e6)) continue;
        }
        if (a[k] != b[k]) return false;
    }
    return true;
}
}  // namespace

// The hero meeting of a network game (the trade between two human players): the image's swapManager and ours with
// g_remoteOn, a session (the image's g_dPlay with CDPlayHeroes' vtable; the meeting installs its own
// CSwapMgrNetMsgHandler) and scripted messages from the other player - the trade's end, "give me stuff", chat lines and
// hero updates (the two heroes changed) - between the same input as Diff_HeroMeeting's; the arrows and the receive
// button, the hero updates sent after each change, the trade's end message. Compared: the screens, the heroes, the
// messages sent (the biography objects masked), the chat lines received.
TEST(Diff_HeroMeetingNet) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    uistand::Stand& st = s.st;
    std::vector<uint8_t> adv(0x1000, 0), exec(0x100, 0);
    st.SetGlobal(uistand::g::kAdvManager, uint32_t(uintptr_t(adv.data())));
    for (uint32_t a : std::initializer_list<uint32_t>{hm::kSplitArmyMode, hm::kSwapManager, hm::kDragged, hm::kDragged + 4})
        st.SetGlobal(a, uistand::At<uint32_t>(a));
    uistand::At<int32_t>(hm::kSplitArmyMode) = 0;
    st.Patch(hn::kGetRemoteData, uistand::Jump(hn::kGetRemoteData, reinterpret_cast<const void*>(&RefGetRemoteData)));
    st.Patch(hn::kTransmit, uistand::Jump(hn::kTransmit, reinterpret_cast<const void*>(&RefTransmitNet)));
    st.Patch(hn::kReceiveChat, uistand::Jump(hn::kReceiveChat, reinterpret_cast<const void*>(&RefReceiveChat)));
    alignas(4) static uint8_t refDPlay[0x200];
    std::memset(refDPlay, 0, sizeof refDPlay);
    scrstand::Put32(refDPlay, hn::kDPlayVtable);
    st.SetGlobal(hn::kDPlay, uint32_t(uintptr_t(refDPlay)));
    st.SetGlobal(hn::kRemoteOn, 1);
    h3::net::NetGameState net;
    MeetingHost host;
    MeetingPump pump(net, host);
    s.world.remoteOn = true;
    s.world.net = &net;
    s.world.netHost = &host;
    s.world.netPump = &pump;
    std::mt19937 r(0x5aeb00);
    int bad = 0, cases = 0, trades = 0, sent = 0, updates = 0, refused = 0, aimedSplits = 0;
    int otherSeats = 0;  // TH-T2
    for (int c = 0; c < test::Cases(240) && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.mapKind = int32_t(r() % 3);
        const int local = int(r() % 8);
        g.players = {};
        for (auto& p : g.players) p.human = uint8_t(r() % 3 != 0);
        g.players[size_t(local)].human = 1;
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        const h3::game::HeroWorld hw = h3::map::HeroWorldOf(g, false);
        const int left = int(r() % h3::game::kHeroCount);
        int right;
        do right = int(r() % h3::game::kHeroCount);
        while (right == left);
        HeroState a = ScreenHero(r, left, s.port, hw), b = ScreenHero(r, right, s.port, hw);
        a.biography.clear();
        b.biography.clear();
        const bool ourLeft = r() % 2 != 0;
        a.owner = int8_t(ourLeft ? local : (local + 1 + int(r() % 7)) % 8);
        b.owner = int8_t(ourLeft ? (local + 1 + int(r() % 7)) % 8 : local);
        if (r() % 6 == 0) b.owner = a.owner;
        g.heroes[size_t(left)] = a;
        g.heroes[size_t(right)] = b;
        s.SetPlayers(local, local, local);
        // TH-T2 (a stream of its own): on a third of the trades g_netLocalGamePos is another seat than the local
        // game position (the machine that does not act): swapManager's owner compares (GOG 0x5af3c0, 0x5af470) and
        // doQuestLog read g_netLocalGamePos, not getLocalPlayerGamePos.
        static std::mt19937 netSeat(0x5af3c0);
        const bool otherSeat = netSeat() % 3 == 0;
        const int netLocal = otherSeat ? int(netSeat() % 2 ? a.owner : b.owner) : local;
        s.world.netLocalPlayer = otherSeat ? netLocal : -1;
        uistand::At<int32_t>(scrstand::g::kNetLocalGamePos) = netLocal;
        otherSeats += otherSeat && netLocal != local;
        s.SyncGame();
        for (int p = 0; p < 8; ++p)
            std::memcpy(net.Player(p), s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * p,
                        h3::net::kPlayerRecordSize);
        net.remoteOn = 1;
        net.localGamePos = local;
        s.Reset(uint32_t(r()));
        uistand::At<int32_t>(hm::kSplitArmyMode) = 0;
        scrstand::Put32(refDPlay + 0xf0, 0);
        // The other player's messages, one per main round (most rounds nothing).
        g_refQueue.clear(), g_myQueue.clear(), g_netRef.clear(), g_netMy.clear(), g_sentRef.clear(), g_sentMy.clear();
        for (int k = 0; k < 120; ++k) {
            std::vector<uint8_t> m;
            const int kind = int(r() % 40);
            auto header = [&](int32_t type, uint32_t size) {
                m.assign(size, 0);
                const h3::net::NetMsg h(type, size);
                std::memcpy(m.data(), &h, sizeof h);
                scrstand::Put32(m.data(), uint32_t(r() % 8));  // m_from
            };
            if (kind == 0) {
                header(h3::net::kRsTradeRequestDone, 0x14);
            } else if (kind == 1) {
                header(h3::net::kRsGiveMeStuff, 0x14);
            } else if (kind == 2) {
                header(h3::net::kRsChat, 0x14 + 32);
                std::snprintf(reinterpret_cast<char*>(m.data() + 0x14), 32, "line %u", unsigned(r() % 1000));
            } else if (kind == 3) {
                header(h3::net::kRsHeroUpdate, 0x938);
                for (int side = 0; side < 2; ++side) {
                    HeroState h = g.heroes[size_t(side ? right : left)];
                    h.armyCounts[r() % 7] = int32_t(r() % 50);
                    h.spellPoints = int16_t(r() % 100);
                    uint8_t* e = m.data() + 0x14 + side * h3::game::kHeroStateSize;
                    h3::game::HeroToBytes(h, e);
                    std::memset(e + 0x3da, 0, 16);
                }
            }
            g_refQueue.push_back(m);
            g_myQueue.push_back(m);
        }
        std::vector<Rect> targets;
        {
            SwapWindow probe(s.world, std::array<int, 2>{left, right}.data());
            for (Widget* wd : probe.widgets)
                if (wd->id != 0x12c) targets.push_back({wd->x, wd->y, wd->width, wd->height});
        }
        targets.push_back({0x15f, 0xbd, 0x62, 0x30});  // the receive button
        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        // uitest12, a stream of its own: on half the cases two clicks on the stacks first, the second with Shift
        // (handleMonster's split arm with the inlined canModHero of a trade between two humans: m_giveToAlly).
        {
            static std::mt19937 split(0x5b117);
            std::vector<Rect> stacks;
            SwapWindow probe(s.world, std::array<int, 2>{left, right}.data());
            for (Widget* wd : probe.widgets)
                if (wd->id >= 13 && wd->id < 27) stacks.push_back({wd->x, wd->y, wd->width, wd->height});
            // uitest14 (a stream of its own): in a trade where this machine gives (owns the left hero), a left stack
            // and then, with Shift, an empty right slot or one of the same creature (handleMonster's inlined
            // canModHero of the destination in a trade: m_giveToAlly read, 0x5af530).
            static std::mt19937 aimed(0x5af530);
            const bool trade = a.owner != b.owner && g.players[size_t(a.owner)].human && g.players[size_t(b.owner)].human;
            if (trade && a.owner == local && aimed() % 2) {
                int from = -1, to = -1;
                for (int k = 0, o = int(aimed() % 7); k < 7 && from < 0; ++k)
                    if (a.armyTypes[(k + o) % 7] != -1) from = (k + o) % 7;
                for (int k = 0, o = int(aimed() % 7); k < 7 && from >= 0 && to < 0; ++k) {
                    const int t = b.armyTypes[(k + o) % 7];
                    if (t == -1 || t == a.armyTypes[from]) to = (k + o) % 7;
                }
                if (from >= 0 && to >= 0) {
                    ++aimedSplits;
                    for (const int id : {13 + from, 20 + to})
                        for (Widget* wd : probe.widgets)
                            if (wd->id == id) {
                                Message m;
                                m.codeX = m.mouseX = wd->x + wd->width / 2;
                                m.codeY = m.mouseY = wd->y + wd->height / 2;
                                m.id = kMsgMouseMove;
                                s.Post(m);
                                m.id = kMsgLeftDown;
                                if (id >= 20) m.qualifier = kModShift;
                                s.Post(m);
                                m.id = kMsgLeftUp;
                                s.Post(m);
                                break;
                            }
                }
            }
            if (split() % 2 && !stacks.empty())
                for (int k = 0; k < 2; ++k) {
                    const Rect& t = stacks[split() % stacks.size()];
                    Message m;
                    m.codeX = m.mouseX = t.x + Between(split, 0, t.w - 1);
                    m.codeY = m.mouseY = t.y + Between(split, 0, t.h - 1);
                    m.id = kMsgMouseMove;
                    s.Post(m);
                    m.id = kMsgLeftDown;
                    if (k == 1) m.qualifier = kModShift;
                    s.Post(m);
                    m.id = kMsgLeftUp;
                    s.Post(m);
                }
        }
        for (int i = Between(r, 0, 30); i > 0; --i) {
            const Rect& t = targets[r() % targets.size()];
            Message m;
            m.codeX = m.mouseX = t.x + Between(r, 0, t.w - 1);
            m.codeY = m.mouseY = t.y + Between(r, 0, t.h - 1);
            m.id = kMsgMouseMove;
            s.Post(m);
            if (r() % 2) {
                m.id = kMsgLeftDown;
                s.Post(m);
                m.id = kMsgLeftUp;
                s.Post(m);
            }
        }
        for (int k = 0; k < 8; ++k) s.Answer(0x7805);
        if (r() % 4 == 0) {  // the turn timer expires before the Escapes (CAdvPopup's handler: exitDialog)
            s.onHook = [&s](bool image, int32_t) { s.ExpireTurn(image); };
            s.PostHook(1);
        }
        s.escapeWhenDone = true;
        s.escapeKey = kKeyEnter;
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        std::vector<uint8_t> mgr(0x100, 0);
        ref::CallThis<void*>(hm::kCtor, static_cast<void*>(mgr.data()), static_cast<void*>(s.RefHero(left)),
                             static_cast<void*>(s.RefHero(right)));
        std::memset(exec.data(), 0, exec.size());
        ref::CallThis<int>(hm::kDoDialog, static_cast<void*>(exec.data()), static_cast<void*>(mgr.data()));
        uistand::g_clock = clock0;
        HeroScreenState state;
        int splitMode = 0;
        RunHeroSwap(s.world, state, left, right, splitMode);
        std::string d = s.Compare();
        if (d.empty()) d = s.CompareHeroes();
        if (d.empty() && g_netRef != g_netMy) {
            d = "network:";
            for (const auto& l : g_netRef) d += " [" + l + "]";
            d += " vs";
            for (const auto& l : g_netMy) d += " [" + l + "]";
        }
        if (d.empty() && g_sentRef.size() == g_sentMy.size())
            for (size_t k = 0; k < g_sentRef.size(); ++k)
                if (!SameSent(g_sentRef[k], g_sentMy[k])) d = "message " + std::to_string(k) + " bytes";
        if (d.empty() && g_refQueue.size() != g_myQueue.size()) d = "messages taken";
        ++cases;
        trades += a.owner != b.owner;
        sent += int(g_sentRef.size());
        for (const auto& m : g_sentRef) updates += m.size() == 0x938;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    s.world.remoteOn = false;
    s.world.net = nullptr;
    s.world.netHost = nullptr;
    s.world.netPump = nullptr;
    s.world.netLocalPlayer = -1;
    std::printf("  %d meetings (%d trades, %d not reproduced), %d messages sent (%d hero updates)\n", cases, trades,
                refused, sent, updates);
    std::printf("  %d aimed split clicks of a trade (uitest14)\n", aimedSplits);
    std::printf("  TH-T2: %d trades with g_netLocalGamePos another seat\n", otherSeats);
    CHECK(otherSeats > 3);
    CHECK(updates > 0);
    CHECK_EQ(bad, 0);
}

namespace {
namespace ht {  // GOG: advManager::heroSwap's call sites of transmitRemoteData and executive::doDialog
constexpr uistand::GogAddr kTransmitCall = 0x4aaf13, kDoDialogCall = 0x4aaf9d;
uint32_t Get32(const uint8_t* p) {
    uint32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
std::vector<std::string> g_ref;
std::vector<std::vector<uint8_t>> g_refSent;
int __fastcall RefTransmit(const uint8_t* m, int toWho, int compress, int guaranteed) {
    const uint32_t size = Get32(m + 0xc);
    g_refSent.emplace_back(m, m + size);
    g_ref.push_back("transmit " + std::to_string(Get32(m + 8)) + " size " + std::to_string(size) + " to " +
                    std::to_string(toWho) + " " + std::to_string(compress & 0xff) + std::to_string(guaranteed & 0xff));
    return 1;
}
int __fastcall RefNoDoDialog(void*, void*, void*) {
    g_ref.push_back("dialog");
    return 0;
}
std::vector<uint8_t> Call(uint32_t at, const void* to) {
    const uint32_t rel = uint32_t(uintptr_t(to)) - (at + 5);
    std::vector<uint8_t> b(5, 0xe8);
    std::memcpy(b.data() + 1, &rel, 4);
    return b;
}
}  // namespace ht
}  // namespace

// ADV-F02: advManager::heroSwap's CTradeRequestMsg (g_remoteOn, g_currentPlayer->isLocalHuman(), game::isHuman of the
// right hero's owner, the owners different) through the image's real heroSwap, its swap window skipped (doDialog's
// call recorded) and its transmitRemoteData recorded; ours: adv::TradeRequest. Five kinds of case in turn: all four
// conditions met, then each one failing alone (g_remoteOn 0; the current player not the local human; the right owner
// a computer, or outside 0..7 - game::isHuman reads player 0 -; the same owner). Compared: the record (subtype, size,
// target, compress, guaranteed) and the bytes with the heroes' biography objects masked.
TEST(Diff_HeroSwapTrade) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    uistand::Stand& st = s.st;
    std::vector<uint8_t> adv(0x1000, 0), exec(0x100, 0);
    st.SetGlobal(uistand::g::kAdvManager, uint32_t(uintptr_t(adv.data())));
    for (uint32_t a : std::initializer_list<uint32_t>{hm::kSplitArmyMode, hm::kSwapManager, hm::kDragged, hm::kDragged + 4})
        st.SetGlobal(a, uistand::At<uint32_t>(a));
    st.SetGlobal(hm::kExecutive, uint32_t(uintptr_t(exec.data())));
    st.SetGlobal(hn::kRemoteOn, 0);
    st.Patch(hm::kRedrawAdvScreen, uistand::Jump(hm::kRedrawAdvScreen, reinterpret_cast<const void*>(&hm::RecRedrawAdvScreen)));
    st.Patch(ht::kTransmitCall, ht::Call(ht::kTransmitCall, reinterpret_cast<const void*>(&ht::RefTransmit)));
    st.Patch(ht::kDoDialogCall, ht::Call(ht::kDoDialogCall, reinterpret_cast<const void*>(&ht::RefNoDoDialog)));
    std::mt19937 r(0x4aadf0);
    int bad = 0, cases = 0, sent = 0;
    int kinds[5] = {};
    const int n = test::Cases(125);
    for (int c = 0; c < n && bad < 8; ++c) {
        const int kind = c % 5;
        h3::map::NewMapGame& g = s.game;
        const int local = int(r() % 8);
        g.players = {};
        for (auto& p : g.players) p.human = uint8_t(r() % 2);
        g.players[size_t(local)].human = 1;
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        const h3::game::HeroWorld hw = h3::map::HeroWorldOf(g, false);
        const int left = int(r() % h3::game::kHeroCount);
        int right;
        do right = int(r() % h3::game::kHeroCount);
        while (right == left);
        HeroState a = ScreenHero(r, left, s.port, hw), b = ScreenHero(r, right, s.port, hw);
        a.owner = int8_t(local);
        b.owner = int8_t((local + 1 + int(r() % 7)) % 8);
        g.players[size_t(b.owner)].human = 1;
        bool remoteOn = true;
        int current = local;
        if (kind == 1) remoteOn = false;
        if (kind == 2) {  // the current player another seat, or the local one not human / not local
            current = (local + 1 + int(r() % 7)) % 8;
            if (r() % 2) g.players[size_t(current)].human = 0;
        }
        if (kind == 3) {
            if (r() % 3 == 0) {  // an owner outside 0..7: player 0's flag decides
                b.owner = int8_t(r() % 2 ? -1 : 8 + int(r() % 100));
                g.players[0].human = uint8_t(r() % 2);
            } else {
                g.players[size_t(b.owner)].human = 0;
            }
        }
        if (kind == 4) b.owner = a.owner;
        g.heroes[size_t(left)] = a;
        g.heroes[size_t(right)] = b;
        s.SetPlayers(local, local, current);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        uistand::At<int32_t>(hn::kRemoteOn) = remoteOn ? 1 : 0;
        std::memset(exec.data(), 0, exec.size());
        ht::g_ref.clear();
        ht::g_refSent.clear();
        hm::g_redraws = 0;
        ref::CallThis<void>(hm::kHeroSwap, static_cast<void*>(adv.data()), static_cast<void*>(s.RefHero(left)),
                            static_cast<void*>(s.RefHero(right)));
        uistand::At<int32_t>(hn::kRemoteOn) = 0;
        // Ours.
        std::vector<std::string> my;
        std::vector<uint8_t> msg;
        int32_t toWho = -1;
        const bool currentLocalHuman = g.players[size_t(current)].human && s.world.playerIsLocal[size_t(current)];
        if (h3::adv::TradeRequest(g, left, right, remoteOn, currentLocalHuman, msg, toWho))
            my.push_back("transmit " + std::to_string(ht::Get32(msg.data() + 8)) + " size " +
                         std::to_string(msg.size()) + " to " + std::to_string(toWho) + " 11");
        my.push_back("dialog");
        std::string d;
        if (ht::g_ref != my) {
            d = "records:";
            for (const auto& l : ht::g_ref) d += " [" + l + "]";
            d += " vs";
            for (const auto& l : my) d += " [" + l + "]";
        }
        if (d.empty() && !ht::g_refSent.empty() && !SameSent(ht::g_refSent[0], msg)) {
            d = "the message's bytes";
            const std::vector<uint8_t>& im = ht::g_refSent[0];
            for (size_t k = 0; k < im.size() && k < msg.size(); ++k)
                if (im[k] != msg[k]) {
                    const size_t off = k >= 0x14 ? (k - 0x14) % h3::game::kHeroStateSize : 0;
                    if (k >= 0x14 && off >= 0x3da && off < 0x3ea && !(off >= 0x3e2 && off < 0x3e6)) continue;
                    d += " at " + std::to_string(k) + " (hero offset " + std::to_string(off) + ") " +
                         std::to_string(im[k]) + " vs " + std::to_string(msg[k]);
                    break;
                }
        }
        if (d.empty() && hm::g_redraws != 1) d = "redrawAdvScreen " + std::to_string(hm::g_redraws);
        ++cases;
        ++kinds[kind];
        sent += int(ht::g_refSent.size());
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " kind " + std::to_string(kind) + ": " + d);
    }
    std::printf("  %d heroSwap calls (%d %d %d %d %d by kind), %d trade requests sent\n", cases, kinds[0], kinds[1],
                kinds[2], kinds[3], kinds[4], sent);
    CHECK_EQ(bad, 0);
    CHECK(sent > 0);
}

namespace {
namespace mk {  // GOG addresses
constexpr uistand::GogAddr kDoMarket = 0x5ea130, kWindow = 0x6aaaa4, kSource = 0x6aaac4, kCount = 0x6aaa98, kHero = 0x6aaa78,
                   kArtifacts = 0x6aaa74, kBackpackStart = 0x6aaa70, kSelected = 0x6aaa90, kLeft = 0x6aaacc,
                   kLeftDenominated = 0x6aaaac, kRatioInverted = 0x6aaa80, kGiveQuantity = 0x6aaac0,
                   kMaxTradeUnits = 0x6aaa94, kRightAmount = 0x6aaab0;
constexpr uint32_t kGameMerchant = 0x1f664, kGameIsDead = 0x1f636;
}  // namespace mk
}  // namespace

// The marketplace's windows (doMarket): random sources (the marketplace with each of the five windows, the trading
// post, the black market, the Freelancer's Guild on the map), market counts, the current player's resources, the other
// players alive or not (the give window's recipients), the merchant's and a black market's artifacts, a hero with
// random artifacts, backpack and army; then hovers, selections on both columns, the slider, the maximum, deals, the
// tabs to the other windows, the backpack arrows and right clicks. Compared: the screens, the message boxes and the
// creature windows, the heroes, every player's resources, the artifacts for sale and the market's globals.
TEST(Diff_TownMarketWindows) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    uistand::Stand& st = s.st;
    for (uint32_t a : {mk::kWindow, mk::kSource, mk::kCount, mk::kHero, mk::kArtifacts, mk::kBackpackStart,
                       mk::kSelected, mk::kLeft, mk::kLeftDenominated, mk::kRatioInverted, mk::kGiveQuantity,
                       mk::kMaxTradeUnits, mk::kRightAmount})
        st.SetGlobal(a, uistand::At<uint32_t>(a));
    s.FillNewFrom(mk::kDoMarket, mk::kDoMarket + 0x49c);  // the windows' last hovered widget
    std::mt19937 r(9191);
    int bad = 0, cases = 0, dialogs = 0, calls = 0, refused = 0, deals = 0, hackedStacks = 0, arrowsAlone = 0,
        foreignTowns = 0, cellsTurned = 0;
    std::map<int, int> refusedAt;
    std::map<int, int> windows;
    // The widgets' rectangles of the five windows (the window is at (100, 3)).
    std::vector<Rect> targets;
    std::map<int, Rect> byId[5];
    {
        h3::town::Market probe;
        h3::town::MarketWorld pw;
        pw.game = &s.game;
        TradeResourceWindow a(s.world, probe, pw);
        GiveResourceWindow b(s.world, probe, pw);
        BuyArtifactWindow c(s.world, probe, pw);
        SellArtifactWindow d(s.world, probe, pw);
        SellCreatureWindow e(s.world, probe, pw);
        int k = 0;
        for (Window* w : std::initializer_list<Window*>{&a, &b, &c, &d, &e}) {
            for (Widget* wd : w->widgets)
                if (wd->id != 0) {
                    targets.push_back({100 + wd->x, 3 + wd->y, wd->width, wd->height});
                    byId[k][wd->id] = targets.back();
                }
            ++k;
        }
    }
    // A deal: the left column, the right column, the maximum, the deal button.
    static const int kLeft0[5] = {0x1c, 0x1c, 0x1c, 0x6b, 0x8b}, kRight0[5] = {0x3f, 0x46, 0x3f, 0x3f, 0x3f};
    const int n = test::Cases(400);
    for (int c = 0; c < n && bad < 8; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.mapKind = int32_t(r() % 3);
        const int local = int(r() % 8);
        g.players = {};
        g.playerTowns = {};
        for (auto& p : g.players) {
            p.human = uint8_t(r() % 2);
            for (auto& v : p.resources) v = int32_t(r() % 4 == 0 ? r() % 30 : r() % 50000);
        }
        g.players[size_t(local)].human = 1;
        for (auto& d : g.isDead) d = uint8_t(r() % 3 == 0);
        g.isDead[size_t(local)] = 0;
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        const h3::game::HeroWorld hw = h3::map::HeroWorldOf(g, false);
        const int heroId = int(r() % h3::game::kHeroCount);
        HeroState hero = ScreenHero(r, heroId, s.port, hw);
        hero.owner = int8_t(local);
        if (r() % 4 == 0)  // a single stack (it keeps one creature)
            for (int k = 0; k < 7; ++k)
                if (k != 3) hero.armyTypes[k] = -1, hero.armyCounts[k] = 0;
        // The artifact slot -1 the backpack arrows read without a selection; SoD_SP does not read it (an artifact that
        // would give another rate).
        hero.visitedTowns[1] = h3::mod::SodSpLoaded() ? 7 : 0;
        // A creature without a gold cost makes the sale's rate infinite and the original divides by its rounding (0).
        for (int k = 0; k < 7; ++k)
            if (hero.armyTypes[k] != -1 && s.port.db.creatures[size_t(hero.armyTypes[k])].cost[6] == 0)
                hero.armyTypes[k] = 0;
        g.heroes[size_t(heroId)] = hero;
        h3::game::TownState town;
        town.type = uint8_t(r() % 9);
        for (int k = 0; k < 44; ++k)
            if (r() % 3 == 0) town.built |= h3::game::BuildingBit(k);
        if (r() % 2) town.built |= h3::game::BuildingBit(17) | h3::game::BuildingBit(21);
        town.builtIncluded = town.built;
        town.owner = int8_t(local);
        town.visitingHero = heroId;
        g.towns.assign(1, town);
        // Artifacts for sale: a price that rounds to 0 units of a resource is a division by zero in the original.
        auto forSale = [&] {
            if (r() % 4 == 0) return -1;
            int32_t a;
            do a = int32_t(7 + r() % 134);
            while ((*s.port.heroTables.artifacts)[size_t(a)].cost > 0 && (*s.port.heroTables.artifacts)[size_t(a)].cost < 100);
            return a;
        };
        for (auto& a : g.merchant) a = forSale();
        std::array<int32_t, 7> blackRef{}, blackMine{};
        for (auto& a : blackRef) a = forSale();
        blackMine = blackRef;

        h3::town::Market m;
        m.count = Between(r, 1, 10);
        m.hero = heroId;
        m.artifacts = g.merchant.data();
        switch (r() % 8) {
        case 0:
            m.source = h3::town::kTradingPost;
            m.window = h3::town::kTradeWindow;
            if (r() % 2) m.hero = -1;
            break;
        case 1:
            m.source = h3::town::kBlackMarket;
            m.window = h3::town::kBuyWindow;
            m.artifacts = blackMine.data();
            break;
        case 2:
            m.source = h3::town::kFreelancerOnMap;
            m.window = h3::town::kSellCreatureWindow;
            {
                // uitest12, a stream of its own: the Freelancer's Guild's window tabbed to the trade or give window
                // on a third of these (their update's freelancer texts: the source 3 arms).
                static std::mt19937 tab(0xf2ee1a);
                const uint32_t k = tab() % 6;
                if (k < 2) m.window = k == 0 ? h3::town::kTradeWindow : h3::town::kGiveWindow;
            }
            break;
        default:
            m.source = h3::town::kMarketplace;
            m.window = int32_t(r() % 5);
            break;
        }
        // uitest14 (a stream of its own): one sell-creature window in three is a hacked save's hero with a stack of type
        // -2 (its portrait frame 0), hovered only (TSellCreatureWindow::setRolloverText's getArmyName "" arm 0x5eecb9;
        // a selection would read the traits row of -2 for the price), with no other input.
        static std::mt19937 minusTwo(0x5eecb9);
        int hackedSlot = -1;
        if (m.window == h3::town::kSellCreatureWindow && minusTwo() % 3 == 0) {
            HeroState& h = g.heroes[size_t(heroId)];
            hackedSlot = int(minusTwo() % 7);
            h.armyTypes[size_t(hackedSlot)] = -2;
            h.armyCounts[size_t(hackedSlot)] = 1 + int32_t(minusTwo() % 30);
            ++hackedStacks;
        }
        ++windows[m.window];
        const std::string what = " (window " + std::to_string(m.window) + ", source " + std::to_string(m.source) + ")";
        // HD+ (Options::Hd::plus; only in its runs): the market of another player's town hides two of its tabs.
        if (h3::mod::Current().hd.plus && c % 2 == 0) {
            g.towns[0].owner = int8_t((local + 1 + c / 2 % 7) % 8);
            ++foreignTowns;
        }
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.ViewTown(0);
        std::memcpy(s.refGame + mk::kGameMerchant, g.merchant.data(), 28);
        std::memcpy(s.refGame + mk::kGameIsDead, g.isDead.data(), 8);
        s.Reset(uint32_t(r()));

        Message lost;
        lost.id = kMsgMouseMove;
        s.Post(lost);
        if (hackedSlot >= 0) {
            const auto it = byId[h3::town::kSellCreatureWindow].find(0x8b + hackedSlot);
            if (it != byId[h3::town::kSellCreatureWindow].end()) {
                Message m3;
                m3.id = kMsgMouseMove;
                m3.codeX = m3.mouseX = it->second.x + it->second.w / 2;
                m3.codeY = m3.mouseY = it->second.y + it->second.h / 2;
                s.Post(m3);
            }
        }
        for (int i = hackedSlot >= 0 ? 0 : Between(r, 0, 40); i > 0; --i) {
            const Rect& t = targets[r() % targets.size()];
            Message m2;
            m2.codeX = m2.mouseX = t.x + Between(r, 0, t.w - 1);
            m2.codeY = m2.mouseY = t.y + Between(r, 0, t.h - 1);
            m2.id = kMsgMouseMove;
            s.Post(m2);
            const int kind = int(r() % 5);
            if (kind <= 2) {
                m2.id = kMsgLeftDown;
                s.Post(m2);
                if (r() % 4 == 0) {
                    Message drag = m2;
                    drag.id = kMsgMouseMove;
                    drag.codeX = drag.mouseX = m2.codeX + Between(r, -60, 60);
                    s.Post(drag);
                }
                m2.id = kMsgLeftUp;
                s.Post(m2);
            } else if (kind == 3) {
                m2.id = kMsgRightDown;
                s.Post(m2);
                m2.id = kMsgRightUp;
                s.Post(m2);
            }
        }
        if (r() % 2 && hackedSlot < 0) {
            auto click = [&](int id) {
                const auto it = byId[m.window].find(id);
                if (it == byId[m.window].end()) return;
                Message m3;
                m3.codeX = m3.mouseX = it->second.x + it->second.w / 2;
                m3.codeY = m3.mouseY = it->second.y + it->second.h / 2;
                for (int e : {kMsgMouseMove, kMsgLeftDown, kMsgLeftUp}) {
                    m3.id = e;
                    s.Post(m3);
                }
            };
            int left = kLeft0[m.window] + int(r() % 7);
            if (m.window == h3::town::kSellArtifactWindow) {
                left = kLeft0[m.window] + int(r() % 18);
                if (left >= 0x6b + 13) left += 5;
            }
            click(left);
            click(kRight0[m.window] + int(r() % 7));
            if (r() % 2) click(7);
            click(5);
        }
        // SoD_SP's LoHooks 0x5ee601 / 0x5ee73e (the stand's option runs): the backpack's arrows alone, with no artifact
        // chosen, leave the rate 1 (the original's, read from the slot -1, is not compared: no such case without it).
        if (h3::mod::SodSpLoaded() && m.window == h3::town::kSellArtifactWindow && c % 3 != 0) {
            constexpr int kBackpackArrow = 0x82;  // market_window.cpp's kLeftArrow; the right one is the next
            s.st.input->head = s.st.input->tail = 0;
            for (int i = 1 + c % 3; i > 0; --i) {
                const auto it = byId[m.window].find(kBackpackArrow + (c / 3 + i) % 2);
                if (it == byId[m.window].end()) continue;
                Message m3;
                m3.codeX = m3.mouseX = it->second.x + it->second.w / 2;
                m3.codeY = m3.mouseY = it->second.y + it->second.h / 2;
                for (int e : {kMsgMouseMove, kMsgLeftDown, kMsgLeftUp}) {
                    m3.id = e;
                    s.Post(m3);
                }
                ++arrowsAlone;
            }
        }
        // HD+: an artifact of the backpack chosen, then the arrows: the rates follow the artifact its cell shows.
        if (h3::mod::Current().hd.plus && m.window == h3::town::kSellArtifactWindow && c % 3 == 0) {
            constexpr int kBackpackArrow = 0x82, kBackpackCell = 0x82 - 5, kTurns[] = {0, 1, 1, 0, 1, 0, 0};
            s.st.input->head = s.st.input->tail = 0;
            const auto click = [&](int id) {
                const auto it = byId[m.window].find(id);
                if (it == byId[m.window].end()) return;
                Message m3;
                m3.codeX = m3.mouseX = it->second.x + it->second.w / 2;
                m3.codeY = m3.mouseY = it->second.y + it->second.h / 2;
                for (int e : {kMsgMouseMove, kMsgLeftDown, kMsgLeftUp}) {
                    m3.id = e;
                    s.Post(m3);
                }
            };
            click(kBackpackArrow + 1);
            click(kBackpackCell + c / 3 % 5);
            for (int turn : kTurns) {
                click(kBackpackArrow + turn);
                click(kRight0[m.window] + turn);
            }
            ++cellsTurned;
        }
        for (int k = 0; k < 6; ++k) s.Answer(0x7801);
        s.escapeWhenDone = true;

        for (uint32_t a : {mk::kSelected, mk::kLeft, mk::kLeftDenominated, mk::kRatioInverted, mk::kGiveQuantity,
                           mk::kMaxTradeUnits, mk::kRightAmount})
            uistand::At<int32_t>(a) = 0;
        uistand::At<int32_t>(mk::kWindow) = m.window;
        uistand::At<int32_t>(mk::kSource) = m.source;
        uistand::At<int32_t>(mk::kCount) = m.count;
        uistand::At<uint32_t>(mk::kHero) = m.hero == -1 ? 0 : uint32_t(uintptr_t(s.RefHero(m.hero)));
        uistand::At<uint32_t>(mk::kArtifacts) = m.artifacts == blackMine.data()
                                                    ? uint32_t(uintptr_t(blackRef.data()))
                                                    : uint32_t(uintptr_t(s.refGame + mk::kGameMerchant));
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        ref::CallCdecl<void>(mk::kDoMarket);
        uistand::g_clock = clock0;

        h3::map::OwnedArtifactContext art;
        art.tables = &s.port.heroTables;
        art.world = &hw;
        art.players = &g.players;
        art.header = &g.map.header;
        art.isDead = &g.isDead;
        art.currentPlayer = local;
        art.localPlayer = local;
        h3::town::MarketWorld mw;
        mw.game = &g;
        mw.currentPlayer = local;
        mw.localPlayer = local;
        mw.tables = &s.port.heroTables;
        mw.artifacts = &art;
        s.AfterRefusal([&] { RunMarket(s.world, m, mw); });

        dialogs += int(s.refDialogs.size());
        calls += int(s.refCalls.size());
        std::string d = s.Compare();
        if (d.empty()) d = s.CompareHeroes();
        for (int p = 0; p < 8 && d.empty(); ++p) {
            const uint8_t* pl = s.refGame + scrstand::g::kGamePlayers + scrstand::g::kPlayerSize * p;
            for (int k = 0; k < 7; ++k)
                if (h3mtest::U32At(pl + 0x9c + 4 * k) != uint32_t(g.players[size_t(p)].resources[size_t(k)]))
                    d = "resources of player " + std::to_string(p);
        }
        if (d.empty() && std::memcmp(s.refGame + mk::kGameMerchant, g.merchant.data(), 28) != 0) d = "the merchant";
        if (d.empty() && blackRef != blackMine) d = "the black market";
        if (d.empty()) {
            const std::pair<uint32_t, int32_t> globals[] = {
                {mk::kSelected, m.selected},         {mk::kLeft, m.left},
                {mk::kLeftDenominated, m.leftDenominated}, {mk::kRatioInverted, m.ratioInverted},
                {mk::kGiveQuantity, m.giveQuantity}, {mk::kMaxTradeUnits, m.maxTradeUnits},
                {mk::kRightAmount, m.rightAmount},   {mk::kWindow, m.window}};
            for (const auto& [a, v] : globals)
                if (uistand::At<int32_t>(a) != v) {
                    char b[96];
                    std::snprintf(b, sizeof b, "global 0x%x: %d vs %d", a, uistand::At<int32_t>(a), v);
                    d = b;
                    break;
                }
            if (d.empty() && uistand::At<uint8_t>(mk::kBackpackStart) != m.backpackStart) d = "backpack start";
        }
        if (m.leftDenominated) ++deals;
        ++cases;
        if (s.Refused()) {
            ++refused;
            ++refusedAt[s.world.refused ? s.world.refusedAt : 0];
            continue;
        }
        if (!d.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d + what);
    }
    for (const auto& [line, k] : refusedAt) std::printf("  refused at line %d: %d\n", line, k);
    std::printf("  %d markets (%d not reproduced; first windows", cases, refused);
    for (const auto& [w, k] : windows) std::printf(" %d:%d", w, k);
    std::printf("), %d ended with a deal, %d message boxes, %d other windows\n", deals, dialogs, calls);
    std::printf("  %d sell windows with a stack of type -2 hovered (uitest14)\n", hackedStacks);
    if (h3::mod::Current().hd.plus) std::printf("  %d markets of another's town, %d artifacts turned away (HD+)\n", foreignTowns, cellsTurned);
    if (h3::mod::SodSpLoaded()) std::printf("  %d backpack arrows with nothing chosen (SoD_SP)\n", arrowsAlone);
    CHECK_EQ(bad, 0);
}
