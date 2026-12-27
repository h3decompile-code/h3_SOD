#include "h3/adv/object_visit.h"

#include "h3/adv/object_visit_impl.h"
#include "h3/av/game_sound.h"

#include <bitset>

#include <cstdarg>
#include <cstdio>
#include <cstdlib>

#include "h3/adv/new_day.h"
#include "h3/adv/pathfinder.h"
#include "h3/core/crt.h"
#include "h3/game/hero_skills.h"
#include "h3/map/town_setup.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_movement.h"
#include "h3/mod/sodsp_fusion.h"
#include "h3/ui/layout.h"

namespace h3::adv {

using visit::Visit;
using game::HeroState;
using map::kNotReproduced;
namespace o = object;

namespace {
using content::CreatureId;
constexpr int32_t kCavalier = content::Raw(CreatureId::Cavalier), kChampion = content::Raw(CreatureId::Champion);
constexpr int32_t kBallista = content::Raw(CreatureId::Ballista), kFirstAidTent = content::Raw(CreatureId::FirstAidTent),
                  kAmmoCart = content::Raw(CreatureId::AmmoCart);
constexpr int32_t kArtBallista = content::Raw(content::ArtifactId::Ballista),
                  kArtAmmoCart = content::Raw(content::ArtifactId::AmmoCart),
                  kArtFirstAidTent = content::Raw(content::ArtifactId::FirstAidTent);
}  // namespace

void SetInfoFlag(map::NewMapGame& g, int32_t kind, int32_t player) {
    // Inlined here: game::getTeam GOG 0x4a5960 (the team byte; the caller checks the player first).
    if (player < 0 || player >= game::kPlayerCount) return;
    constexpr uint32_t kHeaderTeams = 0x0d;  // mapInfo +0x0d: the players' team bytes
    const int8_t team = int8_t(g.map.header.U8(kHeaderTeams + uint32_t(player)));
    for (int i = 0; i < game::kPlayerCount; ++i)
        if (int8_t(g.map.header.U8(kHeaderTeams + uint32_t(i))) == team) g.visits.infoFlags[size_t(kind)] |= uint8_t(1u << i);
}

constexpr uint32_t kTeams = 0x0d;  // the map header's teams
void MarkUniversity(map::NewMapGame& g, uint32_t index, int32_t player) {
    if (player < 0 || player >= game::kPlayerCount) return;
    std::vector<uint8_t>& marks = g.visits.universities;
    if (marks.size() <= index) marks.resize(size_t(index) + 1);
    const int8_t team = int8_t(g.map.header.U8(kTeams + uint32_t(player)));
    for (int i = 0; i < game::kPlayerCount; ++i)
        if (int8_t(g.map.header.U8(kTeams + uint32_t(i))) == team) marks[index] |= uint8_t(1u << i);
}

// game::makeTerrainVisible GOG 0x4ca240 (player, mask): every cell (the globals' size) whose terrain is in the mask is
// seen by the player's team (getTeamMask; none for a player outside 0..7). A cell or vision tile past our arrays is not
// reproduced (the result says which).
MakeTerrainResult MakeTerrainVisible(map::NewMapGame& g, int32_t player, uint16_t visMask) {
    // Inlined here: game::getTeam GOG 0x4a5960 (the team byte; the caller checks the player first).
    uint16_t team = 0;
    if (player >= 0 && player < game::kPlayerCount) {
        const int8_t t = int8_t(g.map.header.U8(kTeams + uint32_t(player)));
        for (int i = 0; i < game::kPlayerCount; ++i)
            if (int8_t(g.map.header.U8(kTeams + uint32_t(i))) == t) team = uint16_t(team | (1u << i));
    }
    const uint32_t mask = visMask;
    map::MapBody& b = g.map.map.body;
    const int32_t width = g.map.scenario.mapWidth, height = g.map.scenario.mapHeight;
    for (int32_t z = 0; z < int32_t(b.underground) + 1; ++z)
        for (int32_t x = 0; x < width; ++x)
            for (int32_t y = 0; y < height; ++y) {
                const int64_t ci = (int64_t(b.size) * z + y) * b.size + x;
                if (ci < 0 || size_t(ci) >= b.cells.size()) return MakeTerrainResult::CellPastMap;
                if (!(mask & (1u << (uint32_t(int8_t(b.cells[size_t(ci)].terrain)) & 31)))) continue;
                // Inlined here: getMapExtraPtr GOG 0x4f79e0 (H3TileVision::GetTile: the globals' size).
                const int64_t vi = (int64_t(height) * z + y) * width + x;
                if (vi < 0 || size_t(vi) * 2 + 2 > b.tileVision.size()) return MakeTerrainResult::TilePastVision;
                b.tileVision[size_t(vi) * 2] |= uint8_t(team);
                b.tileVision[size_t(vi) * 2 + 1] |= uint8_t(team >> 8);
            }
    return MakeTerrainResult::Done;
}

void SetCellVisited(const map::NewMapGame& g, uint32_t& data, int32_t player) {
    // Inlined here: game::getTeam GOG 0x4a5960 (the team byte; the caller checks the player first).
    if (player < 0 || player >= game::kPlayerCount) return;
    const int8_t team = int8_t(g.map.header.U8(kTeams + uint32_t(player)));
    for (int i = 0; i < game::kPlayerCount; ++i)
        if (int8_t(g.map.header.U8(kTeams + uint32_t(i))) == team) data |= 1u << (5 + i);
}

std::optional<bool> AiChooseResourceOrExperience(const map::NewMapGame& g, const HeroState& h, int32_t resource,
                                                 int32_t cost, int32_t experience) {
    // Inlined here: hero::getPlayer GOG 0x4e56b0 (owner < 0: null, a fault in the original: refused).
    if (h.owner < 0 || h.owner >= map::kPlayerCount || resource < 0 || resource > kLastResource) return std::nullopt;
    const int32_t experienceValue = Ftol(double(float(experience)) * double(h.aiExperienceEffectiveness));
    const int32_t resourceValue = Ftol(double(cost) * g.players[size_t(h.owner)].aiResourceValue[size_t(resource)]);
    return resourceValue > experienceValue;
}

RecordedDialog ClassifyRecordedDialog(const std::array<int32_t, 11>& args) {
    switch (args[0]) {
    case visit::kBottomViewMessage: return RecordedDialog::kBottomViewMessage;
    case kHdStatusRecord: return RecordedDialog::kBottomViewMessage;  // HD's status line (VisitWorld::hdStatus)
    case visit::kShipyardWindow: return RecordedDialog::kShipyard;
    case visit::kRewardsWindow: return RecordedDialog::kRewards;
    case visit::kTownScreen: return RecordedDialog::kTownScreen;
    case visit::kScreenSetPointer: case visit::kScreenShowPointer: case visit::kScreenCompleteDraw:
    case visit::kScreenUpdateScreen: case visit::kScreenUpdateRadar: case visit::kScreenDelay:
    case visit::kScreenHeroLocators: case visit::kScreenBottomView: case visit::kScreenHeroLocator:
        return RecordedDialog::kScreen;
    // normalDialog's box types with a button (doNormalDialog's switch: OK, yes/no, OK/cancel, wait, cancel, choose,
    // optional choice) and the right-click popup (closed by the button's release). Any other type builds a box
    // without a button: the original never asks for one.
    case 1: case 2: case 3: case 4: case 5: case 6: case 7: case 10: return RecordedDialog::kNormal;
    default: return RecordedDialog::kUnclosable;
    }
}

bool ParseRewardsRecord(const std::string& text, std::string& message, std::vector<std::pair<int32_t, int32_t>>& rewards) {
    const size_t mark = text.find('\x01');
    if (mark == std::string::npos) return false;
    message = text.substr(0, mark);
    rewards.clear();
    for (size_t at = mark + 1; at < text.size();) {
        const size_t colon = text.find(':', at), end = text.find(';', at);
        if (colon == std::string::npos || end == std::string::npos || colon > end) return false;
        rewards.emplace_back(std::atoi(text.substr(at, colon - at).c_str()),
                             std::atoi(text.substr(colon + 1, end - colon - 1).c_str()));
        at = end + 1;
    }
    return true;
}

bool GiveResource(map::NewMapGame& g, const HeroState& h, int32_t resource, int32_t amount) {
    if (h.owner < 0 || h.owner >= map::kPlayerCount) return false;
    game::GiveResource(g.players[size_t(h.owner)].resources, resource, amount, mod::Multiplayer());
    // not called: game::isHuman(m_owner) GOG 0x4ce940 at the end: its result is discarded (a pure read, no effect).
    // ui only: TAdventureMapWindow::updateResourceDisplay GOG 0x403f00 is the caller's (Visit::GiveResource, the only
    // one: the context's resourceDisplay for the current player); this is the state part.
    return true;
}

// The context's resourceDisplay is set by the host only while the adventure manager runs (m_status active).
bool Visit::GiveResource(map::NewMapGame& game, const HeroState& who, int32_t resource, int32_t amount) {
    if (!adv::GiveResource(game, who, resource, amount)) return false;
    // host: resourceDisplay - TAdventureMapWindow::updateResourceDisplay GOG 0x403f00 (1, 1)
    if (who.owner == w.context->currentPlayer && w.context->resourceDisplay) w.context->resourceDisplay();
    return true;
}

namespace visit {

// The four primary-skill visitors (Marletto Tower, Garden of Revelation, Mercenary Camp, Star Axis): once per hero
// and object (the hero's visit bits by the cell's data), +1 to the skill and the info flag of the local player.
int Visit::PrimarySkillObject(int visitKind, int visitedText, int text, int icon, int skill, int info) {
    const uint32_t bit = 1u << (cell->setup & 31);
    // The four handlers' message calls (HD.TE's hooked sites, MapMessage) by the text row: Marletto Tower 40 / 39,
    // Garden of Revelation 60 / 59, Mercenary Camp 81 / 80, Star Axis 101 / 100.
    auto site = [](int row) -> uint32_t {
        switch (row) {
        case 40: return 0x4a1d0c;
        case 39: return 0x4a1d43;
        case 60: return 0x4a23cc;
        case 59: return 0x4a2403;
        case 81: return 0x4a356c;
        case 80: return 0x4a35a3;
        case 101: return 0x4a3a7c;
        case 100: return 0x4a3ab3;
        default: return 0;
        }
    };
    if (h.visitedObjects[visitKind] & bit) {
        if (human) return MapMessage(site(visitedText), Event(visitedText));
        return 0;
    }
    if (human && MapMessage(site(text), Event(text), icon, 1) != 0) return kNotReproduced;
    AdjustPrimary(skill, 1);
    SetInfoFlag(g, info, w.localPlayer);
    h.visitedObjects[visitKind] |= bit;
    return 0;
}

// advManager::doEventArena 0x49e7d0 (ENG 0x49e440): +2 attack or defence once per hero; the AI takes defence when its
// attack is the higher.
int Visit::Arena() {
    if (game::VisitedArena(h, cell->setup)) {
        if (human) return Message(Event(1));
        return 0;
    }
    int stat = 0;
    if (human) {
        BottomViewDefault();
        const std::optional<int32_t> r = Dialog(Event(0), 10, 0x1f, 2, 0x20, 2);
        if (!r) return Refuse("arena: a dialog without an answer");
        if (*r == kDialogChoice2) {
            stat = 1;
        } else if (*r != kDialogChoice1 && mod::SodSpLoaded()) {
            // SoD_SP's direct write 0x49e4ed (0x47 -> 0x63, always with the pack): an answer that is neither choice
            // returns here, without the +2 and without marking the arena (the original gives attack).
            mod::NoteChange("SoD_SP loaded: arena's other answer");
            return 0;
        }
    } else if (Primary(0) > Primary(1)) {
        stat = 1;
    }
    AdjustPrimary(stat, 2);
    game::SetVisitedArena(h, cell->setup);
    return 0;
}

// advManager::doEventLibrary 0x4a3280 (ENG 0x4a2ef0): level + 2 · Diplomacy at least 10: +2 to every primary skill.
int Visit::Library() {
    const uint32_t bit = 1u << (cell->setup & 31);
    if (h.visitedObjects[kVisitLibrary] & bit) {
        if (human) return MapMessage(0x4a2f3c, Event(67));
        return 0;
    }
    if (int32_t(h.level) + int32_t(h.secSkill[kDiplomacy]) * 2 >= 10) {
        if (human && MapMessage(0x4a2f8d, Event(66)) != 0) return kNotReproduced;
        AdjustPrimary(0, 2);
        AdjustPrimary(1, 2);
        AdjustPrimary(3, 2);
        AdjustPrimary(2, 2);
        SetInfoFlag(g, kInfoLibrary, w.localPlayer);
        h.visitedObjects[kVisitLibrary] |= bit;
        return 0;
    }
    if (human) return MapMessage(0x4a3041, Event(68));
    return 0;
}

// aiChooseMagicSkill GOG 0x527cd0 (hero): knowledge (3) when the value of power (+0x47e) is below knowledge's (+0x486),
// else power (2).
static int AiChooseMagicSkill(const game::HeroState& h) {
    return int32_t(h.aiSpellPowerEffectiveness) < int32_t(h.aiKnowledgeEffectiveness) ? 3 : 2;
}

// advManager::doEventMagicSchool 0x4a33e0 (ENG 0x4a3050): 1000 gold of g_currentPlayer for +1 power or knowledge.
int Visit::SchoolOfMagic() {
    const uint32_t bit = 1u << (cell->setup & 31);
    if (h.visitedObjects[kVisitSchoolOfMagic] & bit) {
        if (human) return Message(Event(72));
        return 0;
    }
    SetInfoFlag(g, kInfoSchoolOfMagic, w.localPlayer);
    map::PlayerState* p = Current();
    if (!p) return Refuse("school of magic: no current player");
    if (p->resources[kGold] < 1000) {
        if (human) return Message(Event(73));
        return 0;
    }
    int skill = 2;
    if (human) {
        BottomViewDefault();
        const std::optional<int32_t> r = Dialog(Event(71), 10, 0x21, 1, 0x22, 1);
        if (!r) return Refuse("school of magic: a dialog without an answer");
        if (*r == kDialogCancel) return 0;
        if (*r == kDialogChoice2) skill = 3;
    } else {
        const std::optional<int32_t> v = AiValue();
        if (!v) return Refuse("school of magic: aiValueOfEvent");
        if (*v <= 0) return 0;
        skill = AiChooseMagicSkill(h);
    }
    AdjustPrimary(skill, 1);
    h.visitedObjects[kVisitSchoolOfMagic] |= bit;
    p->resources[kGold] -= 1000;
    return 0;
}

// advManager::doEventWarSchool 0x4a7a40 (ENG 0x4a76b0): 1000 gold of g_currentPlayer for +1 attack or defence; the AI
// pays when a level's experience is worth more to it than the gold, and trains the lower of the two.
int Visit::SchoolOfWar() {
    const uint32_t bit = 1u << (cell->setup & 31);
    if (h.visitedObjects[kVisitSchoolOfWar] & bit) {
        if (human) return Message(Event(159));
        return 0;
    }
    SetInfoFlag(g, kInfoSchoolOfWar, w.localPlayer);
    map::PlayerState* p = Current();
    if (!p) return Refuse("school of war: no current player");
    if (p->resources[kGold] < 1000) {
        if (human) return Message(Event(160));
        return 0;
    }
    int stat = 0;
    if (human) {
        BottomViewDefault();
        const std::optional<int32_t> r = Dialog(Event(158), 10, 0x1f, 1, 0x20, 1);
        if (!r) return Refuse("school of war: a dialog without an answer");
        if (*r == kDialogCancel) return 0;
        if (*r == kDialogChoice2) stat = 1;
    } else {
        const std::optional<int32_t> inc = ExperienceIncrement();
        if (!inc) return Refuse("school of war: getExperienceIncrement");
        const std::optional<bool> keep = AiChooseResourceOrExperience(g, h, kGold, 1000, *inc);
        if (!keep) return Refuse("school of war: aiChooseResourceOrExperience");
        if (*keep) return 0;
        if (Primary(0) > Primary(1)) stat = 1;
    }
    AdjustPrimary(stat, 1);
    h.visitedObjects[kVisitSchoolOfWar] |= bit;
    p->resources[kGold] -= 1000;
    return 0;
}

// advManager::doEventFountain 0x4a2480 (ENG 0x4a20f0): the luck of the cell's signed bits 13..16 (−1: cursed) once a
// week.
int Visit::FountainOfFortune() {
    SetCellVisited(g, cell->setup, h.owner);
    if ((h.flags & hero_flag::kFountainLuckMinus1) || (h.flags & (hero_flag::kFountainLuck1 | hero_flag::kFountainLuck2 | hero_flag::kFountainLuck3))) {
        if (human) return MapMessage(0x4a223a, Event(56));
        return 0;
    }
    const int32_t luck = int32_t(cell->setup << 15) >> 28;
    if (human && MapMessage(0x4a2162, Event(55), luck > 0 ? 11 : 13) != 0) return kNotReproduced;
    switch (luck) {
    case -1: h.flags |= hero_flag::kFountainLuckMinus1; break;
    case 1: h.flags |= hero_flag::kFountainLuck1; break;
    case 2: h.flags |= hero_flag::kFountainLuck2; break;
    case 3: h.flags |= hero_flag::kFountainLuck3; break;
    default: break;
    }
    SetInfoFlag(g, kInfoFountainOfFortune, w.localPlayer);
    h.luckBonus = int8_t(h.luckBonus + luck);
    return 0;
}

// advManager::doEventIdol 0x4a12f0 (ENG 0x4a0f60): on day 7 luck and morale, on an odd day luck, else morale.
int Visit::Idol() {
    if ((h.flags & hero_flag::kIdolMorale) || (h.flags & hero_flag::kIdolLuck)) {
        if (human) return MapMessage(0x4a1109, Event(63));
        return 0;
    }
    const uint16_t day = g.date.day;
    if (day == 7) {
        if (human && Message(Event(62), 0xb, 0, 0xe, 0) != 0) return kNotReproduced;
        h.luckBonus = int8_t(h.luckBonus + 1);
        h.moraleBonus = int8_t(h.moraleBonus + 1);
        h.flags |= hero_flag::kIdolLuck | hero_flag::kIdolMorale;
    } else if (day & 1) {
        if (human && MapMessage(0x4a1025, Event(62), 0xb, 0) != 0) return kNotReproduced;
        h.luckBonus = int8_t(h.luckBonus + 1);
        h.flags |= hero_flag::kIdolMorale;
    } else {
        if (human && Message(Event(62), 0xe, 0) != 0) return kNotReproduced;
        h.moraleBonus = int8_t(h.moraleBonus + 1);
        h.flags |= hero_flag::kIdolLuck;
    }
    SetInfoFlag(g, kInfoIdolOfFortune, w.localPlayer);
    return 0;
}

// advManager::doEventTemple 0x4a6200 (ENG 0x4a5e70): +1 morale, +2 on day 7.
int Visit::Temple() {
    if (h.flags & (hero_flag::kTempleDay7 | hero_flag::kTemple)) {
        if (human) return MapMessage(0x4a5f92, Event(141));
        return 0;
    }
    SetInfoFlag(g, kInfoTemple, w.localPlayer);
    if (g.date.day == 7) {
        h.flags |= hero_flag::kTempleDay7;
        h.moraleBonus = int8_t(h.moraleBonus + 2);
        if (human) return MapMessage(0x4a5f59, Event(140), 14, 0, 14, 0);
    } else {
        h.flags |= hero_flag::kTemple;
        h.moraleBonus = int8_t(h.moraleBonus + 1);
        if (human) return MapMessage(0x4a5f59, Event(140), 14, 0);
    }
    return 0;
}

// advManager::doEventStables 0x4a60a0 (ENG 0x4a5d10): the week's movement bonus once, the Cavaliers (10) upgraded to
// Champions (11).
int Visit::Stables() {
    int granted = 0;
    if (!(h.flags & hero_flag::kStables)) {
        h.flags |= hero_flag::kStables;
        const game::HeroWorld hw = map::HeroWorldOf(g, w.own->rus);
        const std::optional<bool> toMax = mod::RecordStables(h, w.stablesBonus, *w.own->tables, hw);  // 0x4a5d32
        if (!toMax) return Refuse("stables: getMobility");
        if (*toMax) h.maxMovement = int32_t(uint32_t(h.maxMovement) + uint32_t(w.stablesBonus));
        h.movement = int32_t(uint32_t(h.movement) + uint32_t(w.stablesBonus));
        // host: screen - TAdventureMapWindow::updateHeroLocators GOG 0x4032e0 (kHeroLocators, GOG 0x4a60e7)
        if (human) Screen(VisitWorld::ScreenCall::kHeroLocators);
        granted = 1;
    }
    if (game::CreatureTypeCount(h, kCavalier)) {  // the cavaliers become champions
        game::UpgradeCreatures(h, kCavalier, kChampion);
        granted |= 2;
    }
    if (!human) return 0;
    switch (granted) {
    case 0: return MapMessage(0x4a5dbe, Event(136));
    case 1: return MapMessage(0x4a5df0, Event(137));
    case 2: return Message(Event(138), 0x15, 11);
    default: return MapMessage(0x4a5e54, Event(139), 0x15, 11);
    }
}

// advManager::doEventMagicSpring 0x4a3590 (ENG 0x4a3200): the spell points to twice the maximum while the spring is
// full (bit 6); g_currentPlayer's springs (+0xbc) mark the cell's id. A full spring ends (also with no room) with a
// human's updateHeroLocators(-1, 1, 1) and updBottomView(1, 1, 1) for anyone; an empty one returns before them.
int Visit::MagicSpring() {
    SetInfoFlag(g, kInfoMagicSpring, w.localPlayer);
    VisitState::Player* p = CurrentVisits();
    if (!p) return Refuse("magic spring: no current player");
    p->springs |= 1u << (cell->setup & 0x1f);
    if (!((cell->setup >> 6) & 1)) {
        if (human) return MapMessage(0x4a32aa, Event(75));
        return 0;
    }
    const std::optional<int32_t> max = MaxSpellPoints(h, *w.own->tables);
    if (!max) return Refuse("magic spring: getMaxMana");
    const int32_t cap = int32_t(uint32_t(*max) << 1);
    if (int32_t(h.spellPoints) >= cap) {
        if (human && MapMessage(0x4a332f, Event(76)) != 0) return kNotReproduced;
    } else {
        if (human && MapMessage(0x4a3361, Event(74)) != 0) return kNotReproduced;
        h.spellPoints = int16_t(cap);
        cell->setup &= ~0x40u;
    }
    // host: screen - TAdventureMapWindow::updateHeroLocators GOG 0x4032e0 (kHeroLocators)
    // host: screen - advManager::updBottomView GOG 0x415de0 (kBottomView)
    if (human) Screen(VisitWorld::ScreenCall::kHeroLocators);
    Screen(VisitWorld::ScreenCall::kBottomView);
    return 0;
}

// advManager::doEventMagicWell 0x4a3730 (ENG 0x4a33a0): the spell points to the maximum once a day; the cell's data
// cleared.
int Visit::MagicWell() {
    if (h.flags & hero_flag::kWell) {
        if (human) return MapMessage(0x4a33e6, Event(78));
        return 0;
    }
    cell->setup = 0;
    const std::optional<int32_t> max = MaxSpellPoints(h, *w.own->tables);
    if (!max) return Refuse("magic well: getMaxMana");
    if (int32_t(h.spellPoints) >= *max) {
        if (human && MapMessage(0x4a346f, Event(79)) != 0) return kNotReproduced;
    } else {
        if (human && MapMessage(0x4a34a1, Event(77)) != 0) return kNotReproduced;
        h.spellPoints = int16_t(*max);
        h.flags |= hero_flag::kWell;
    }
    SetInfoFlag(g, kInfoMagicWell, w.localPlayer);
    // host: screen - TAdventureMapWindow::updateHeroLocators GOG 0x4032e0 (kHeroLocators)
    // host: screen - advManager::updBottomView GOG 0x415de0 (kBottomView)
    if (human) Screen(VisitWorld::ScreenCall::kHeroLocators);
    Screen(VisitWorld::ScreenCall::kBottomView);
    return 0;
}

// advManager::doEventLeanTo 0x4a31a0 (ENG 0x4a2e10): the amount (bits 6..9) of the resource (bits 10..13), then the
// cell keeps its id; g_currentPlayer's lean-tos (+0xc4) mark the id (bits 0..4).
int Visit::LeanTo() {
    VisitState::Player* p = CurrentVisits();
    const uint32_t id = cell->setup & 0x1f;
    const int16_t amount = int16_t((cell->setup >> 6) & 0xf);
    if (amount == 0) {
        if (human && MapMessage(0x4a2e5b, Event(65)) != 0) return kNotReproduced;
    } else {
        const int32_t resource = int32_t((cell->setup >> 10) & 0xf);
        if (human && MapMessage(0x4a2ea6, Event(64), resource, amount) != 0) return kNotReproduced;
        if (!GiveResource(g, h, resource, amount)) return Refuse("lean-to: the hero's owner");
        cell->setup = (cell->setup & 0xffffc020u) | id;
    }
    if (!p) return Refuse("lean-to: no current player");
    p->leanTos |= 1u << id;
    return 0;
}

// advManager::doEventMysticalGarden 0x4a3bc0 (ENG 0x4a3830): 500 gold or 5 gems (the resource: signed bits 6..9)
// while full (bit 10); g_currentPlayer's gardens (+0xb8) mark the id.
int Visit::MysticalGarden() {
    VisitState::Player* p = CurrentVisits();
    if (!p) return Refuse("mystical garden: no current player");
    p->gardens |= 1u << (cell->setup & 0x1f);
    const int32_t resource = int32_t(cell->setup << 22) >> 28;
    if (!((cell->setup >> 10) & 1)) {
        if (human) return MapMessage(0x4a389c, Event(93));
        return 0;
    }
    const int16_t amount = resource == kGold ? 500 : 5;
    if (human && MapMessage(0x4a38ec, Event(92), resource, amount) != 0) return kNotReproduced;
    if (!GiveResource(g, h, resource, amount)) return Refuse("mystical garden: the hero's owner");
    cell->setup &= ~0x400u;
    return 0;
}

// advManager::doEventWaterWheel 0x4a7de0 (ENG 0x4a7a50): 500 gold per unit of bits 0..4 (a word).
int Visit::WaterWheel() {
    const int32_t gold = int16_t(uint16_t((cell->setup & 0x1f) * 500));
    SetCellVisited(g, cell->setup, h.owner);
    if (gold == 0) {
        if (human) return MapMessage(0x4a7aaf, Event(165));
        return 0;
    }
    if (human && MapMessage(0x4a7ae5, Event(164), kGold, gold) != 0) return kNotReproduced;
    if (!GiveResource(g, h, kGold, gold)) return Refuse("water wheel: the hero's owner");
    cell->setup &= ~0x1fu;
    return 0;
}

// advManager::doEventWindmill 0x4a7fc0 (ENG 0x4a7c30): the amount (bits 13..16) of the resource (signed bits 0..3).
int Visit::Windmill() {
    const int32_t resource = int32_t(cell->setup << 28) >> 28;
    const int16_t amount = int16_t((cell->setup >> 13) & 0xf);
    SetCellVisited(g, cell->setup, h.owner);
    if (amount == 0) {
        if (human) return MapMessage(0x4a7c8e, Event(169));
        return 0;
    }
    if (human && MapMessage(0x4a7cc6, Event(170), resource, amount) != 0) return kNotReproduced;
    if (!GiveResource(g, h, resource, amount)) return Refuse("windmill: the hero's owner");
    cell->setup = (cell->setup & 0xfffe1ff0u) ^ uint32_t(resource & 0xf);
    return 0;
}

// The Border Guard (inlined): a player whose keymaster of the colour (the subtype) was visited passes (a human
// accepts first) and the guard is erased; else a human is told no.
int Visit::BorderGuard() {
    // borderTentVisitFlags[subtype] unchecked: a colour past 7 (hacked maps) reads the next fields.
    const uint8_t* flags = KeymasterBytePtr(g.visits, cell->objectSubtype);
    if (!flags) return Refuse("border guard: a colour past the keymasters");
    if (*flags & w.curPlayerBit) {
        if (human) {
            const std::optional<int32_t> r = Dialog(Event(17), 2);
            if (!r) return Refuse("border guard: a dialog without an answer");
            if (*r != kDialogAccept) return 0;
        }
        return BorderGuardPass();
    }
    if (human) return MapMessage(0x4a849b, Event(18));
    return 0;
}

// The Keymaster's Tent (inlined): the colour's flags get g_curPlayerBit.
int Visit::Keymaster() {
    // A colour past 7 (hacked maps) reads and writes the next fields (KeymasterBytePtr).
    uint8_t* flags = KeymasterBytePtr(g.visits, cell->objectSubtype);
    if (!flags) return Refuse("keymaster: a colour past the keymasters");
    if (*flags & w.curPlayerBit) {
        if (human) return Message(Event(20));
        return 0;
    }
    if (human && MapMessage(0x4a853a, Event(19)) != 0) return kNotReproduced;
    *flags |= w.curPlayerBit;
    return 0;
}

// The Lighthouse (inlined): a lighthouse (its mine record by the cell's data) not of the local player's team is
// claimed for it (claimMine with the claim record).
int Visit::Lighthouse() {
    std::vector<map::Mine>& mines = g.map.map.objects.mines;
    if (cell->setup >= mines.size()) return Refuse("lighthouse: a mine past the mines");
    if (game::OnSameTeam(g, int8_t(mines[cell->setup].owner), w.localPlayer)) return 0;
    if (human && MapMessage(0x4a9156, Event(69)) != 0) return kNotReproduced;
    if (!w.victory) return Refuse("lighthouse: no victory context");
    const int r = game::ClaimMineInPlay(g, int32_t(cell->setup), w.localPlayer, 1, *w.victory);
    // SoD_SP (LoHook 0x4a9173, handler 0x10004c20): in a human's visit g_currentPlayer's heroes in a boat get the
    // maximum movement at sea again (the new lighthouse counts).
    if (r != 0 || !human || !mod::SodSpLoaded()) return r;
    const map::PlayerState* p = Current();
    if (!p) return Refuse("lighthouse: no current player");
    const game::HeroWorld hw = map::HeroWorldOf(g, w.own->rus);
    if (!mod::RefreshBoatHeroesMax(g.heroes, p->heroes.data(), p->heroes.size(), *w.own->tables, hw))
        return Refuse("lighthouse: SoD_SP's boat heroes");
    return 0;
}

// The Redwood Observatory and the Pillar of Fire (inlined): the local player sees the cells around the object.
int Visit::SetVisibilityAround(int32_t radius) {
    if (human && (cell->objectType == o::kObservatory ? MapMessage(0x4a9630, Event(98)) : MapMessage(0x4a96b0, Event(99))) != 0) return kNotReproduced;
    // g_remoteOn: CSetVisibilityMsg(point, g_netLocalGamePos, 20) to everyone (transmitRemoteData GOG 0x5545f0).
    if (w.netBattle && w.netBattle->sendVisibility) w.netBattle->sendVisibility(point, w.localPlayer, radius);
    map::TownWorld tw = PlayTownWorld(g, *w.own);
    if (!map::SetVisibility(PointX(point), PointY(point), PointZ(point), w.localPlayer, radius, false, tw))
        return Refuse("observatory: setVisibility");
    if (human) Screen(VisitWorld::ScreenCall::kRedraw);  // GOG 0x4a9ad7
    return 0;
}

// The Hut of the Magi (inlined): demobilizeCurrHero(0, 1), then every Eye of the Magi entrance (x outer, y inner, by
// level) is seen by the local player (radius 10). The view's origin moves for a human and comes back.
int Visit::HutOfMagi() {
    if (human && Message(Event(61)) != 0) return kNotReproduced;
    // g_remoteOn with g_dPlay: the message handler out of the popup mode when this machine is the local player's
    // seat (CDPlay::getNetMsgHandler GOG 0x5537a0; game::getLocalPlayerGamePos GOG 0x4cea20).
    if (w.netBattle && w.netBattle->clearPopup && w.victory &&
        w.localPlayer == game::LocalPlayerGamePos(g, *w.victory))
        w.netBattle->clearPopup();
    uint32_t& origin = w.context->adv->radarOrigin;
    const uint32_t savedOrigin = origin;
    if (DemobilizeCurrHero(*w.context, false, true) != 0) return Refuse("hut of magi: demobilizeCurrHero");
    const map::MapBody& b = g.map.map.body;
    const int32_t width = g.map.scenario.mapWidth, height = g.map.scenario.mapHeight;
    for (int32_t z = 0; z < int32_t(b.underground) + 1; ++z)
        for (int32_t x = 0; x < width; ++x)
            for (int32_t y = 0; y < height; ++y) {
                const size_t at = (size_t(b.size) * size_t(z) + size_t(y)) * size_t(b.size) + size_t(x);
                if (at >= b.cells.size()) return Refuse("hut of magi: a cell past the map");
                const map::MapCell& c = b.cells[at];
                if (c.objectType != o::kEyeOfMagi || !(c.flags & cell_flag::kTrigger)) continue;
                map::TownWorld tw = PlayTownWorld(g, *w.own);
                if (!map::SetVisibility(x, y, z, w.localPlayer, 10, false, tw)) return Refuse("hut of magi: setVisibility");
                if (human) {  // the view on the eye (its x, y, z fields of m_radarOrigin; GOG 0x4a9347..0x4a93bd)
                    const int32_t cx = ui::Layout().viewCX, cy = ui::Layout().viewCY;  // the origin: the view's centre - (9, 8)
                    origin = (origin & ~kPointMask) | MakePoint(x - cx, y - cy, z);
                    Screen(VisitWorld::ScreenCall::kEyeView);
                }
            }
    origin = savedOrigin;
    if (human) Screen(VisitWorld::ScreenCall::kRedraw);
    return 0;
}

// ExtraInfoUnion::getUniversity GOG 0x405e10 (cell): the game's university of the cell's data bits 13..24. nullptr past
// the list (the original indexes past the vector).
map::University* Visit::UniversityOf() {
    const uint32_t index = (cell->setup >> 13) & 0xfff;
    return index < g.lists.universities.size() ? &g.lists.universities[index] : nullptr;
}

// The University (inlined): a computer (or a human with g_goSolo) buys skills (aiVisitUniversity) from the
// university of the data's bits 13..24; a human gets the university's window, then the info flag.
int Visit::University() {
    map::University* university = UniversityOf();
    if (!university) return Refuse("university: a university past the list");
    const uint32_t index = uint32_t(university - g.lists.universities.data());
    if (human && !w.goSolo) {
        if (!w.windows) return Refuse("university: no window");
        Screen(VisitWorld::ScreenCall::kAdventurePointer);
        if (w.windows->University(hero, int32_t(index)) != 0) return Refuse("university: the window");
        SetInfoFlag(g, kInfoUniversity, w.localPlayer);
        // HD+ (LoHook 0x4aa22c): the visited university itself is marked for the same players.
        if (mod::HdMapRules()) MarkUniversity(g, index, w.localPlayer);
        return 0;
    }
    if (!w.townVisit) return Refuse("university: no town visit world");
    return AiVisitUniversity(*w.townVisit, hero, university->skills) == 0
               ? 0
               : Refuse("aiVisitUniversity");
}

// The Hill Fort (inlined): aiVisitHillFort 0x527bb0 (ENG 0x528090) for a computer - every stack with an upgrade (in
// RoE not the elementals 112..115) is upgraded when g_currentPlayer can pay getUpgradeCost (the cost differences
// above 0 times the count; the gold times the factor of the creature's level, 0x63eb4c (ENG 0x63eb9c), as floats);
// the info flag for both. A human gets the window over getCurrHero's army.
int Visit::HillFort() {
    map::PlayerState* p = Current();
    if (!p) return Refuse("hill fort: no current player");
    if (human) {
        if (!w.windows) return Refuse("hill fort: no window");
        Screen(VisitWorld::ScreenCall::kAdventurePointer);
        if (w.windows->HillFort(p->currentHero) != 0) return Refuse("hill fort: the window");
        SetInfoFlag(g, kInfoHillFort, w.localPlayer);
        return 0;
    }
    static constexpr float kFactor[7] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 1.0f, 1.0f};
    const std::vector<game::CreatureInfo>& cr = *w.own->tables->creatures;
    for (int k = 0; k < game::kArmySlotCount; ++k) {
        const int32_t type = h.armyTypes[k];
        if (type == -1) continue;
        if (g.mapKind == 0 && type >= kAirElemental && type <= kWaterElemental) continue;
        if (type < 0 || size_t(type) >= cr.size()) return Refuse("hill fort: a creature past the table");
        const int32_t upgrade = game::CreatureUpgrade(type, *w.own->tables);
        if (upgrade == -1) continue;
        if (upgrade < 0 || size_t(upgrade) >= cr.size()) return Refuse("hill fort: an upgrade past the table");
        int32_t cost[game::kResourceCount];
        // Inlined here: getUpgradeCost GOG 0x54e750
        for (int r = 0; r < game::kResourceCount; ++r) {
            const int32_t up = cr[size_t(upgrade)].cost[r], base = cr[size_t(type)].cost[r];
            cost[r] = up > base ? int32_t(uint32_t(up - base) * uint32_t(h.armyCounts[k])) : 0;
        }
        const int32_t level = cr[size_t(type)].level;
        if (level < 0 || level > 6) return Refuse("hill fort: a level past the factors");
        cost[kGold] = Ftol(double(float(cost[kGold])) * double(kFactor[level]));
        int r = 0;
        while (r < game::kResourceCount && cost[r] <= p->resources[size_t(r)]) ++r;
        if (r < game::kResourceCount) continue;
        for (r = 0; r < game::kResourceCount; ++r) p->resources[size_t(r)] -= cost[r];
        h.armyTypes[k] = upgrade;
    }
    SetInfoFlag(g, kInfoHillFort, w.localPlayer);
    return 0;
}

// The War Machine Factory (inlined): aiVisitWarFactory 0x524fc0 (ENG 0x5254a0) for a computer - the ballista, the
// first aid tent and the ammo cart, each bought (g_currentPlayer pays the machine creature's cost) when
// valueOfWarFactory is above 0. A human is asked (advevent.txt 157) and on an accept gets recruitUnit's dialog over
// the hero with the ballista, the first aid tent and the ammo cart, all three on one stock of 4000.
int Visit::WarFactory() {
    if (human) {
        // Options::Hd::skipMapMessages: HD.TE's LoHook 0x4aa2b4 (handler 0x010b1f60) goes on at 0x4aa2f5 (no
        // question).
        if (!HdSkipsQuestion()) {
            const std::optional<int32_t> r = Dialog(Event(157), 2);
            if (!r) return Refuse("war machine factory: a dialog without an answer");
            if (*r != kDialogAccept) return 0;
        }
        if (!w.windows) return Refuse("war machine factory: no recruit window");
        int16_t quantity = 4000;
        RecruitRequest req;
        req.hero = hero;
        req.overHero = true;
        req.types = {kBallista, kFirstAidTent, kAmmoCart, -1};
        req.stocks = {&quantity, &quantity, &quantity, nullptr};
        return w.windows->Recruit(req) == 0 ? 0 : Refuse("war machine factory: the recruit window");
    }
    map::PlayerState* p = Current();
    if (!p) return Refuse("war machine factory: no current player");
    static constexpr int32_t kEngines[3] = {kArtBallista, kArtFirstAidTent, kArtAmmoCart};
    for (const int32_t engine : kEngines) {
        if (!w.aiWarFactoryValue) return Refuse("war machine factory: valueOfWarFactory");
        const std::optional<int32_t> v = w.aiWarFactoryValue(hero, engine);
        if (!v) return Refuse("war machine factory: valueOfWarFactory");
        if (*v <= 0) continue;
        // Inlined here: siegeArtifactToCreature GOG 0x550360 (the engine's creature)
        const int32_t creature = engine == kArtBallista ? kBallista : engine == kArtAmmoCart ? kAmmoCart : kFirstAidTent;
        const std::vector<game::CreatureInfo>& cr = *w.own->tables->creatures;
        if (size_t(creature) >= cr.size()) return Refuse("war machine factory: the creature");
        for (int r = 0; r < game::kResourceCount; ++r) p->resources[size_t(r)] -= cr[size_t(creature)].cost[r];
        if (GiveArtifact(engine) != 0) return kNotReproduced;
    }
    return 0;
}

// The Tavern (inlined): a human whose hero does not stand on the point (hero::getLocation) gets doMapTavern
// 0x5d7e90 (ENG 0x5d8290): g_mapTavern set, doTavern's window, and on a hire hero::hire of the hero shown for the
// local player at the point; then the adventure window's hero locators (updateHeroLocators(-1, 1, 1)). A computer
// passes.
int Visit::Tavern() {
    if (!human) return 0;
    if ((MakePoint(h.x, h.y, h.z) & kPointMask) == (point & kPointMask)) return 0;
    if (!w.windows) return Refuse("tavern: no tavern window");
    Screen(VisitWorld::ScreenCall::kAdventurePointer);
    int32_t hired = -1;
    if (w.windows->MapTavern(hired) != 0) return Refuse("tavern: the window");
    if (hired >= 0) {
        if (!w.hire) return Refuse("tavern: no hire world");
        if (MapHire(g, hired, w.localPlayer, point, *w.hire) != 0) return Refuse("tavern: hero::hire");
    }
    // host: screen - TAdventureMapWindow::updateHeroLocators GOG 0x4032e0 (kHeroLocators, GOG 0x4aa191, after
    // doMapTavern)
    Screen(VisitWorld::ScreenCall::kHeroLocators);
    return 0;
}

// The Den of Thieves (inlined) for a human: the message (advevent.txt 142), then the thieves' guild's window with 99
// guilds (every statistic shown).
int Visit::DenOfThieves() {
    Screen(VisitWorld::ScreenCall::kAdventurePointer);
    if (MapMessage(0x4a9e8d, Event(142)) != 0) return kNotReproduced;
    if (!w.windows) return Refuse("den of thieves: no window");
    return w.windows->ThievesGuild(99) == 0 ? 0 : Refuse("den of thieves: the window");
}

// The markets' window for a human: the Trading Post (doTradingPost), the Freelancer's Guild (doFreelancersGuild with
// the hero) and the Black Market (doBlackMarket with the hero and the market of the data).
int Visit::MarketWindow(VisitWindows::MarketKind kind) {
    if (!w.windows) return Refuse("market: no market window");
    const int32_t market = kind == VisitWindows::MarketKind::BlackMarket ? int32_t(cell->setup) : -1;
    return w.windows->Market(kind, hero, market) == 0 ? 0 : Refuse("market: the window");
}

// The Black Market (inlined): aiVisitBlackMarket for a computer, the market's window for a human.
int Visit::BlackMarket() {
    if (cell->setup >= g.lists.blackMarkets.size()) return Refuse("black market: a market past the list");
    // host: Market — doBlackMarket GOG 0x5ea100 (MarketWindow: the host's OpenBlackMarket and doMarket)
    if (human) return MarketWindow(VisitWindows::MarketKind::BlackMarket);
    if (!w.townVisit) return Refuse("black market: no town visit world");
    return AiVisitBlackMarket(*w.townVisit, hero, g.lists.blackMarkets[cell->setup].artifacts.data()) == 0
               ? 0
               : Refuse("aiVisitBlackMarket");
}

// The Obelisk (inlined): an obelisk (the data) not visited by g_curPlayerBit is marked for the local player's team;
// a computer then guesses the grail again (computeUALoc 0x4baed0: the owner's +0x39 := aiAttemptPuzzleGuess), a human
// gets advevent 96 and viewPuzzle.
int Visit::Obelisk() {
    // m_obeliskFlags[data] (game+0x4e3e9 + the dword, GOG 0x4a9872) read and written unchecked (DI-Q8-7): 48.. is
    // the current rumour's buffer (game+0x4e419: its characters; the NUL and the bytes after it are left from older
    // texts: refused), then the canned rumours' used flags (game+0x4e546); further on, and below 0, refused.
    uint8_t* flags = nullptr;
    const uint32_t index = cell->setup;
    constexpr uint32_t kObelisks = 48;
    if (index < kObelisks) {
        flags = &g.visits.obelisks[index];
    } else if (index - kObelisks < map::kRumourTextSize) {
        std::string& text = g.rumour.text;
        if (index - kObelisks >= text.size()) return Refuse("obelisk: an index on the rumour buffer past its text");
        flags = reinterpret_cast<uint8_t*>(&text[index - kObelisks]);
    } else if (index - kObelisks - map::kRumourTextSize < uint32_t(map::kCannedRumours)) {
        flags = &g.rumour.cannedUsed[index - kObelisks - map::kRumourTextSize];
    } else {
        return Refuse("obelisk: an index past the game's known fields");
    }
    uint8_t& visits = *flags;
    if (visits & w.curPlayerBit) {
        if (human) return MapMessage(0x4a95ea, Event(97));
        return 0;
    }
    // Inlined here: game::getTeam GOG 0x4a5960 (the team byte; the caller checks the player first).
    uint8_t team = 0;
    if (w.localPlayer >= 0 && w.localPlayer < game::kPlayerCount) {
        const int8_t t = int8_t(g.map.header.U8(kTeams + uint32_t(w.localPlayer)));
        for (int i = 0; i < game::kPlayerCount; ++i)
            if (int8_t(g.map.header.U8(kTeams + uint32_t(i))) == t) team |= uint8_t(1u << i);
    }
    visits |= team;
    if (human) {
        if (MapMessage(0x4a957a, Event(96)) != 0) return kNotReproduced;
        return ViewPuzzle();
    }
    if (h.owner < 0 || h.owner >= game::kPlayerCount) return Refuse("obelisk: computeUALoc of no player");
    if (!w.puzzles) return Refuse("obelisk: no puzzle tables");
    PuzzleWorld pw;
    pw.tables = w.puzzles;
    for (int i = 0; i < 48; ++i) pw.obeliskVisits[size_t(i)] = int8_t(g.visits.obelisks[size_t(i)]);
    for (int q = 0; q < 8; ++q) pw.extraPieces[size_t(q)] = g.visits.players[size_t(q)].extraPieces;
    std::bitset<kPuzzlePieces> removed(g.visits.puzzleRemoved);
    pw.removed = &removed;
    pw.lastSeed = &w.level->lastSeed;  // the visit keeps sRand's seed in the level world (DispatchEvent)
    const std::optional<uint32_t> guess = AiAttemptPuzzleGuess(h.owner, g, pw, g.rng);
    if (!guess) return Refuse("obelisk: aiAttemptPuzzleGuess");
    g.visits.puzzleRemoved = removed.to_ullong();
    g.visits.players[size_t(h.owner)].puzzleGuess = *guess;
    return 0;
}

// advManager::viewPuzzle 0x41a7f0 (ENG 0x41a750): demobilizeCurrHero(0, 1), game::setupPuzzlePieces(pos, 0) (sRand,
// the board g_puzzlePiecesRemoved) of pos = game::getLocalPlayerGamePos (g_localGamePos, not g_netLocalGamePos),
// then the puzzle window over pos's alignment (VisitWindows::Puzzle). The rest changes no game state: the mouse pointer, the sample, and with obelisks on the map
// the adventure map's terrain under the board (puzzleDraw: completeDraw at getPuzzleOrigin with the grail's mark),
// Colorize, the fizzle, the gems; after the window redrawAdvScreen, the ambient music and the sounds' origin
// (setEnvironmentOrigin) unless the world view is open.
int Visit::ViewPuzzle() {
    if (DemobilizeCurrHero(*w.context, false, true) != 0) return Refuse("viewPuzzle: demobilizeCurrHero");
    if (!w.victory) return Refuse("viewPuzzle: getLocalPlayerGamePos");
    const int32_t pos = game::LocalPlayerGamePos(g, *w.victory);
    if (pos < 0 || pos >= 8) return Refuse("viewPuzzle: a local player outside the players");
    PuzzleWorld pw;
    pw.tables = w.puzzles;
    for (int i = 0; i < 48; ++i) pw.obeliskVisits[size_t(i)] = int8_t(g.visits.obelisks[size_t(i)]);
    for (int q = 0; q < 8; ++q) pw.extraPieces[size_t(q)] = g.visits.players[size_t(q)].extraPieces;
    std::bitset<kPuzzlePieces> removed(g.visits.puzzleRemoved);
    pw.removed = &removed;
    pw.lastSeed = &w.level->lastSeed;
    if (!SetupPuzzlePieces(pos, false, g, pw, g.rng)) return Refuse("viewPuzzle: setupPuzzlePieces");
    g.visits.puzzleRemoved = removed.to_ullong();
    if (!w.windows) return Refuse("viewPuzzle: no window");
    const int32_t puzzle = g.start.townType[size_t(pos)];
    // After TPuzzleWindow's constructor the sample (across the window, clearMemSample after it); with obelisks on the
    // map, before doModal, the board's terrain drawn at game::getPuzzleOrigin: its sRand and two sRandom.
    int32_t sample = -1;
    const auto opened = [&sample] { sample = av::LoadPlaySample("Obelisk.wav"); };
    const auto board = [this] { return PuzzleOrigin(g, g.rng, &w.level->lastSeed); };
    // ui only: puzzleDraw's advManager::completeDraw GOG 0x40f3f0 (the terrain under the board) and
    // ui only: TPuzzleWindow::~TPuzzleWindow GOG 0x52c5a0 are the window's (VisitWindows::Puzzle's override: its
    // puzzleDraw callback draws the board)
    if (w.windows->Puzzle(puzzle, g.visits.puzzleRemoved, g.lists.obeliskCount > 0, opened, board) != 0)
        return Refuse("viewPuzzle: the window");
    av::ClearMemSample(sample);
    // Outside the world view: redrawAdvScreen(1, 0) (the host's), switchAmbientMusic(g_terrainMusicIds[m_lastTerrain])
    // and setEnvironmentOrigin(getMapCenter(), 1).
    const AdvContext& a = *w.context->adv;
    if (!a.inViewWorld) {
        if (w.context->terrainMusic) w.context->terrainMusic(a.lastTerrain);
        if (w.context->environmentOrigin) w.context->environmentOrigin(MapCenterOf(a), 1);
    }
    return 0;
}

// The Altar of Sacrifice (inlined) for a human (a computer does nothing): type_sacrifice_window over the hero and
// game::getLocalPlayerGamePos run modally (the sacrifice's experience through hero::giveExperience(total, 1, 1)),
// reseed, then the info flag for g_netLocalGamePos.
int Visit::AltarOfSacrifice() {
    if (!human) return 0;
    if (!w.windows) return Refuse("altar: no window");
    if (!w.victory) return Refuse("altar: getLocalPlayerGamePos");
    Screen(VisitWorld::ScreenCall::kAdventurePointer);
    const auto give = [this](int32_t amount) { return GiveExperience(amount, true) == 0; };
    if (w.windows->Sacrifice(hero, game::LocalPlayerGamePos(g, *w.victory), give) != 0)
        return Refuse("altar: the window");
    w.context->adv->seeding.calculated = 0;  // Inlined here: advManager::reseed GOG 0x40ec80
    SetInfoFlag(g, kInfoSacrifice, w.localPlayer);
    return 0;
}

// The Cartographer (inlined) for a human (a computer does nothing): bought already by g_curPlayerBit (a message), less
// than 1000 gold of g_currentPlayer (a message), else the subtype's offer (water, land, underground; another subtype
// is refused: the original reads the previous dialog's answer); accepted: 1000 gold paid, makeTerrainVisible for the
// local player with the subtype's mask, the subtype bought by g_curPlayerBit.
int Visit::Cartographer() {
    if (!human) return 0;
    const int32_t sub = int16_t(cell->objectSubtype);
    // m_cartographerFlags[subtype] (game+0x4e372 + the signed word) unchecked (DI-Q8-7): another subtype reads the
    // game's neighbouring bytes (map::GameTailByte) for the two messages; only the offer is refused (the original
    // shows none and reads the previous dialog's answer).
    constexpr int64_t kGameCartographers = 0x4e372;
    const uint8_t* bought = nullptr;
    if (sub >= 0 && sub <= 2) {
        bought = &g.visits.cartographers[size_t(sub)];
    } else {
        bought = map::GameTailByte(g.map.scenario, map::ScenarioTail{&g.randomArtifacts, &g.visits},
                                   kGameCartographers + sub);
        if (!bought) return Refuse("cartographer: a subtype past the game's known fields");
    }
    if (*bought & w.curPlayerBit) return MapMessage(0x4a86cc, Event(24));
    map::PlayerState* p = Current();
    if (!p) return Refuse("cartographer: no current player");
    if (p->resources[kGold] < 1000) return Message(Event(28));
    if (sub < 0 || sub > 2) return Refuse("cartographer: a subtype past the three (no offer: the last dialog's answer)");
    const std::optional<int32_t> r = Dialog(Event(25 + sub), 2);
    if (!r) return Refuse("cartographer: a dialog without an answer");
    if (*r != kDialogAccept) return 0;
    p->resources[kGold] -= 1000;
    const MakeTerrainResult made = MakeTerrainVisible(g, w.localPlayer, g.visits.cartographerMasks[size_t(sub)]);
    if (made == MakeTerrainResult::CellPastMap) return Refuse("cartographer: a cell past the map");
    if (made == MakeTerrainResult::TilePastVision) return Refuse("cartographer: a tile past the vision");
    g.visits.cartographers[size_t(sub)] |= w.curPlayerBit;
    Screen(VisitWorld::ScreenCall::kRedraw);  // GOG 0x4a87b6
    return 0;
}

int Visit::Dispatch(int32_t type) {
    switch (type) {
    // The primary-skill visitors.
    case o::kArena: return Arena();
    // Inlined here: advManager::doEventDefenseTower GOG 0x4a2050 (PrimarySkillObject with the Marletto Tower's values)
    case o::kMarlettoTower: return PrimarySkillObject(kVisitMarletto, 40, 39, 0x20, 1, kInfoMarlettoTower);
    // Inlined here: advManager::doEventGarden GOG 0x4a2710 (PrimarySkillObject with the Garden's values)
    case o::kGardenOfRevelation: return PrimarySkillObject(kVisitGarden, 60, 59, 0x22, 3, kInfoGardenOfRevelation);
    // Inlined here: advManager::doEventMercenaryCamp GOG 0x4a38b0 (PrimarySkillObject with the Camp's values)
    case o::kMercenaryCamp: return PrimarySkillObject(kVisitMercenaryCamp, 81, 80, 0x1f, 0, kInfoMercenaryCamp);
    // Inlined here: advManager::doEventPowerSchool GOG 0x4a3dc0 (PrimarySkillObject with the Star Axis' values)
    case o::kStarAxis: return PrimarySkillObject(kVisitStarAxis, 101, 100, 0x21, 2, kInfoStarAxis);
    case o::kLibrary: return Library();
    case o::kSchoolOfMagic: return SchoolOfMagic();
    case o::kSchoolOfWar: return SchoolOfWar();

    // The boosts (the inlined ones first).
    case o::kBuoy:
        if (h.flags & hero_flag::kBuoy) return human ? MapMessage(0x4a85a6, Event(22)) : 0;
        h.flags |= hero_flag::kBuoy;
        h.moraleBonus = int8_t(h.moraleBonus + 1);
        SetInfoFlag(g, kInfoBuoy, w.localPlayer);
        return human ? MapMessage(0x4a8645, Event(21), 14, 0) : 0;
    case o::kSwanPond:
        if (h.flags & hero_flag::kSwanPond) return human ? MapMessage(0x4a885d, Event(30)) : 0;
        h.flags |= hero_flag::kSwanPond;
        SetInfoFlag(g, kInfoSwanPond, w.localPlayer);
        h.luckBonus = int8_t(h.luckBonus + 2);
        h.movement = 0;
        return human ? MapMessage(0x4a8904, Event(29), 0xb, 0) : 0;
    case o::kFaerieRing:
        if (h.flags & hero_flag::kFaerieRing) return human ? MapMessage(0x4a8b88, Event(50)) : 0;
        if (human && MapMessage(0x4a8bcb, Event(49), 0xb, 0) != 0) return kNotReproduced;
        h.flags |= hero_flag::kFaerieRing;
        SetInfoFlag(g, kInfoFaerieRing, w.localPlayer);
        h.luckBonus = int8_t(h.luckBonus + 1);
        return 0;
    case o::kMermaid:
        if (h.flags & hero_flag::kMermaid) return human ? MapMessage(0x4a9341, Event(82)) : 0;
        if (human && MapMessage(0x4a9385, Event(83), 11, 0) != 0) return kNotReproduced;
        h.flags |= hero_flag::kMermaid;
        SetInfoFlag(g, kInfoMermaid, w.localPlayer);
        h.luckBonus = int8_t(h.luckBonus + 1);
        return 0;
    case o::kFountainOfYouth:  // Inlined here: advManager::doEventFountainOfYouth GOG 0x4a25f0 (ENG 0x4a2260)
        if (h.flags & hero_flag::kFountainOfYouth) return human ? MapMessage(0x4a22a8, Event(58)) : 0;
        if (human && MapMessage(0x4a22e3, Event(57), 14, 0) != 0) return kNotReproduced;
        SetInfoFlag(g, kInfoFountainOfYouth, w.localPlayer);
        h.flags |= hero_flag::kFountainOfYouth;
        h.moraleBonus = int8_t(h.moraleBonus + 1);
        h.maxMovement += 400;
        h.movement += 400;
        if (human) Screen(VisitWorld::ScreenCall::kHeroLocators);  // L1-02: doEventFountainOfYouth's, human only
        return 0;
    case o::kOasis:  // Inlined here: advManager::doEventOasis GOG 0x4a3ca0 (ENG 0x4a3910)
        if (h.flags & hero_flag::kOasis) return human ? MapMessage(0x4a3956, Event(94)) : 0;
        if (human && MapMessage(0x4a398d, Event(95), 14, 0) != 0) return kNotReproduced;
        h.flags |= hero_flag::kOasis;
        SetInfoFlag(g, kInfoOasis, w.localPlayer);
        h.moraleBonus = int8_t(h.moraleBonus + 1);
        h.maxMovement += 800;
        h.movement += 800;
        if (human) Screen(VisitWorld::ScreenCall::kHeroLocators);  // L1-02: doEventOasis's, human only
        return 0;
    case o::kRallyFlag:  // Inlined here: advManager::doEventRallyFlag 0x4a44c0 (ENG 0x4a4130)
        if (h.flags & hero_flag::kRallyFlag) return human ? MapMessage(0x4a417a, Event(110)) : 0;
        if (human && MapMessage(0x4a41b1, Event(111), 0xe, 0, 0xb, 0) != 0) return kNotReproduced;
        h.flags |= hero_flag::kRallyFlag;
        SetInfoFlag(g, kInfoRallyFlag, w.localPlayer);
        h.moraleBonus = int8_t(h.moraleBonus + 1);
        h.luckBonus = int8_t(h.luckBonus + 1);
        h.maxMovement += 400;
        h.movement += 400;
        // L1-02: updateHeroLocators(-1, 0, 0) for every player, (-1, 1, 1) for a human, then updBottomView(1, 1, 1).
        Screen(VisitWorld::ScreenCall::kHeroLocatorsQuiet);
        if (human) Screen(VisitWorld::ScreenCall::kHeroLocators);
        Screen(VisitWorld::ScreenCall::kBottomView);
        return 0;
    case o::kWateringHole:  // Inlined here: advManager::doEventWateringHole GOG 0x4a7ea0 (ENG 0x4a7b10)
        if (h.flags & hero_flag::kWateringHole) return human ? MapMessage(0x4a7b56, Event(167)) : 0;
        if (human && MapMessage(0x4a7b91, Event(166), 14, 0) != 0) return kNotReproduced;
        SetInfoFlag(g, kInfoWateringHole, w.localPlayer);
        h.flags |= hero_flag::kWateringHole;
        h.moraleBonus = int8_t(h.moraleBonus + 1);
        h.maxMovement += 400;
        h.movement += 400;
        if (human) Screen(VisitWorld::ScreenCall::kHeroLocators);  // GOG 0x4a7fa5
        return 0;
    case o::kFountainOfFortune: return FountainOfFortune();
    case o::kIdolOfFortune: return Idol();
    case o::kTemple: return Temple();
    case o::kStables: return Stables();
    case o::kMagicSpring: return MagicSpring();
    case o::kMagicWell: return MagicWell();

    // The resource sources.
    case o::kLeanTo: return LeanTo();
    case o::kMysticalGarden: return MysticalGarden();
    case o::kWaterWheel: return WaterWheel();
    case o::kWindmill: return Windmill();

    // The keymasters.
    case o::kBorderGuard: return BorderGuard();
    case o::kKeymaster: return Keymaster();
    case o::kBorderGate: {
        const uint8_t* flags = KeymasterBytePtr(g.visits, cell->objectSubtype);
        if (!flags) return Refuse("border gate: a colour past the keymasters");
        if (!(*flags & w.curPlayerBit) && human) return Message(Event(18));
        return 0;
    }

    // What only a human is told.
    case o::kEyeOfMagi: return human ? Message(Event(48)) : 0;
    case o::kSanctuary: return human ? MapMessage(0x4a9a0a, Event(114)) : 0;
    case o::kMonolithExit: return human ? Message(Event(70)) : 0;

    // The windows of a human (the AI does nothing here).
    // The moves (object_visit_moves.cpp).
    case o::kBoat: return Boat();
    case o::kAnchorPoint: return Anchor();
    case o::kMonolithEntrance: return Monolith(false);
    case o::kMonolithTwoWay: return Monolith(true);
    // Inlined here: game::getRandomWhirlpool GOG 0x4cde20 (Whirlpool's RandomLith over the whirlpools)
    case o::kWhirlpool: return Whirlpool();
    case o::kSubterraneanGate: return SubterraneanGate();  // with game::getUndergroundGateExit inlined
    case o::kCoverOfDarkness: return CoverOfDarkness();

    case o::kPandorasBox: return PandorasBox();
    // doEventWanderingMonster (inlined): the attack pose drawn (completeDraw, updateScreen), then the result.
    case o::kMonster: Screen(VisitWorld::ScreenCall::kMonsterRedraw); return WanderingMonster();
    case o::kHero: return Hero();
    // The Town, the Garrison and the Shipyard: setPointer(0, ADVENTURE_SET) and showPointer(1) first, for computers
    // too.
    case o::kTown: Screen(VisitWorld::ScreenCall::kAdventurePointer); return TownEvent();
    case o::kSeerHut: return SeerHut();
    case o::kQuestGuard: return QuestGuard();

    // The creature banks (object_visit_banks.cpp).
    case o::kCreatureBank: return CreatureBank();
    case o::kDragonUtopia: return DragonUtopia();
    case o::kDerelictShip: return UndeadLair(41, 0x800);
    case o::kCrypt: return UndeadLair(119, 0x400);
    case o::kShipwreck: return UndeadLair(122, 0x200);

    // The owned objects (object_visit_owned.cpp).
    case o::kMine: return Mine();
    case o::kDwelling:
    case o::kDwellingMulti: return Dwelling();
    case o::kGarrison: Screen(VisitWorld::ScreenCall::kAdventurePointer); return Garrison();
    case o::kShipyard: Screen(VisitWorld::ScreenCall::kAdventurePointer); return Shipyard();
    case o::kRefugeeCamp: return RefugeeCamp();
    case o::kSirens: return Sirens();
    case o::kPrison:
        // SoD_SP's HeroFusion (HiHook on the doEventPrison call 0x4a992c, handler 0x1001bb10): in single player a
        // visitor standing on the prison (x and y, not z) does not free the prisoner onto its own cell; a human is told.
        if (mod::HeroFusionSp() && uint16_t(h.x) == (point & 0x3ffu) && uint16_t(h.y) == ((point >> 16) & 0x3ffu)) {
            mod::NoteChange("HeroFusion: the prison under the hero");
            return human ? Message(mod::PrisonFusionText()) : 0;
        }
        return Prison();
    case o::kPyramid: return Pyramid();

    // A computer's purchases, the obelisk.
    case o::kUniversity: return University();
    case o::kHillFort: return HillFort();
    case o::kWarMachineFactory: return WarFactory();
    case o::kBlackMarket: return BlackMarket();
    case o::kObelisk: return Obelisk();

    case o::kCartographer: return Cartographer();
    case o::kTavern: return Tavern();
    // host: Market - doTradingPost GOG 0x5ea0c0 (MarketWindow: the host's market window)
    // host: Market - doFreelancersGuild GOG 0x5e9e60 (MarketWindow with the hero)
    case o::kTradingPost: return human ? MarketWindow(VisitWindows::MarketKind::TradingPost) : 0;
    case o::kFreelancersGuild: return human ? MarketWindow(VisitWindows::MarketKind::FreelancersGuild) : 0;
    case o::kDenOfThieves: return human ? DenOfThieves() : 0;
    case o::kAltarOfSacrifice: return AltarOfSacrifice();
    case o::kOceanBottle: return OceanBottle();
    case o::kSign: return Sign();

    // The pickups, treasures and learning objects (object_visit_pickups.cpp).
    case o::kCampfire: return Campfire();
    case o::kResource: return Resource();
    case o::kFlotsam: return Flotsam();
    case o::kSeaChest: return SeaChest();
    case o::kShipwreckSurvivor: return Survivor();
    case o::kScholar: return Scholar();
    case o::kTreasureChest: return TreasureChest();
    case o::kCorpse: return Corpse();
    case o::kWagon: return Wagon();
    case o::kWarriorsTomb: return WarriorsTomb();
    case o::kSpellScroll: return SpellScroll();
    case o::kArtifact: return Artifact();
    case o::kWitchHut: return WitchHut();
    case o::kTreeOfKnowledge: return TreeOfKnowledge();
    case o::kLearningStone: return LearningStone();
    case o::kShrine1: return Shrine(127, kInfoShrine1);
    case o::kShrine2: return Shrine(128, kInfoShrine2);
    case o::kShrine3: return Shrine(129, kInfoShrine3);

    case o::kLighthouse: return Lighthouse();
    case o::kObservatory:
    case o::kPillarOfFire: return SetVisibilityAround(20);
    case o::kHutOfMagi: return HutOfMagi();

    default:
        break;
    }
    // The object types of the jump table not ported yet; the rest do nothing.
    switch (type) {
    case o::kAnchorPoint: case o::kArtifact: case o::kPandorasBox: case o::kBlackMarket: case o::kBoat:
    case o::kCampfire: case o::kCoverOfDarkness: case o::kCreatureBank: case o::kDwelling: case o::kDwellingMulti:
    case o::kCorpse: case o::kDerelictShip: case o::kDragonUtopia: case o::kQuestGuard: case o::kFlotsam:
    case o::kGarrison: case o::kHero: case o::kHillFort: case o::kMonolithEntrance: case o::kMonolithTwoWay:
    case o::kWhirlpool: case o::kMine: case o::kMonster: case o::kObelisk: case o::kPrison: case o::kPyramid:
    case o::kRefugeeCamp: case o::kResource: case o::kScholar: case o::kSeaChest: case o::kSeerHut: case o::kCrypt:
    case o::kShipwreck: case o::kShipwreckSurvivor: case o::kShipyard: case o::kShrine1: case o::kShrine2:
    case o::kShrine3: case o::kSirens: case o::kSpellScroll: case o::kTown: case o::kLearningStone:
    case o::kTreasureChest: case o::kTreeOfKnowledge: case o::kSubterraneanGate: case o::kUniversity: case o::kWagon:
    case o::kWarMachineFactory: case o::kWarriorsTomb: case o::kWitchHut:
        return Refuse("an object type not ported yet");
    default:
        return 0;
    }
}

}  // namespace visit

bool DispatchEventPorted(int32_t type, bool human) {
    (void)human;  // every ported type is ported for both sides
    switch (type) {
    case o::kArena: case o::kMarlettoTower: case o::kGardenOfRevelation: case o::kMercenaryCamp: case o::kStarAxis:
    case o::kLibrary: case o::kSchoolOfMagic: case o::kSchoolOfWar: case o::kBuoy: case o::kSwanPond:
    case o::kFaerieRing: case o::kMermaid: case o::kFountainOfYouth: case o::kOasis: case o::kRallyFlag:
    case o::kWateringHole: case o::kFountainOfFortune: case o::kIdolOfFortune: case o::kTemple: case o::kStables:
    case o::kMagicSpring: case o::kMagicWell: case o::kLeanTo: case o::kMysticalGarden: case o::kWaterWheel:
    case o::kWindmill: case o::kKeymaster: case o::kBorderGate: case o::kEyeOfMagi: case o::kSanctuary:
    case o::kMonolithExit: case o::kLighthouse: case o::kObservatory: case o::kPillarOfFire: case o::kHutOfMagi:
    case o::kOceanBottle: case o::kSign: case o::kCampfire: case o::kResource: case o::kFlotsam: case o::kSeaChest:
    case o::kShipwreckSurvivor: case o::kScholar: case o::kTreasureChest: case o::kCorpse: case o::kWagon:
    case o::kWarriorsTomb: case o::kSpellScroll: case o::kArtifact: case o::kWitchHut: case o::kTreeOfKnowledge:
    case o::kLearningStone: case o::kShrine1: case o::kShrine2: case o::kShrine3: case o::kBoat:
    case o::kAnchorPoint: case o::kMonolithEntrance: case o::kMonolithTwoWay: case o::kWhirlpool:
    case o::kSubterraneanGate: case o::kCoverOfDarkness: case o::kMine: case o::kShipyard: case o::kSirens:
    case o::kPrison: case o::kPyramid: case o::kPandorasBox: case o::kCreatureBank: case o::kDragonUtopia:
    case o::kDerelictShip: case o::kCrypt: case o::kShipwreck: case o::kMonster: case o::kHero: case o::kTown:
    case o::kSeerHut: case o::kQuestGuard:
        return true;
    case o::kDwelling: case o::kDwellingMulti: case o::kRefugeeCamp:
        return true;
    case o::kGarrison:
        return true;
    case o::kWarMachineFactory:
        return true;
    case o::kHillFort:
        return true;
    case o::kUniversity:
        return true;
    case o::kObelisk:
        return true;
    case o::kBorderGuard:  // the erase of a passed guard is not ported (refused when it happens)
        return true;
    case o::kCartographer:
        return true;
    case o::kTavern: case o::kFreelancersGuild: case o::kTradingPost: case o::kBlackMarket:
        return true;
    case o::kDenOfThieves:
        return true;
    case o::kAltarOfSacrifice:
        return true;
    default:
        return type < o::kAltarOfSacrifice || type > o::kQuestGuard || !(type <= o::kWitchHut || type == o::kBorderGate || type == o::kFreelancersGuild || type == o::kQuestGuard) ||
               (type >= o::kRandomArtifact && type <= o::kRandomTown) || type == o::kCreatureGenerator2 || type == o::kCreatureGenerator3 || type == o::kCursedGround || type == o::kEvent || type == o::kGrail ||
               type == o::kDecorative || type == o::kMagicPlains || type == o::kMarketOfTime;
    }
}

VisitObserver g_visitObserver = nullptr;

namespace {
std::string SeenName(const VisitWorld& w, const map::MapCell& cell) {
    if (!w.texts) return "";
    const std::vector<std::string>* names = &w.texts->objectNames;
    int32_t at = cell.objectType;
    if (at == o::kCreatureBank)
        names = &w.texts->creatureBanks, at = cell.objectSubtype;
    else if (at == o::kDwelling)
        names = &w.texts->dwellingNames, at = cell.objectSubtype;
    return at >= 0 && size_t(at) < names->size() ? (*names)[size_t(at)] : "";
}
}  // namespace

int DispatchEvent(VisitWorld& w, int32_t hero, map::MapCell* cell, uint32_t point, bool human) {
    // not ported: advManager::updateRadar GOG 0x413790 — the minimap redraw (UI).
    // ui only: CAdvPopup::~CAdvPopup GOG 0x41b120 (the University's window on dispatchEvent's stack) and
    // ui only: THillFortWindow::~THillFortWindow GOG 0x4e7e10: the windows are VisitWindows' overrides' own.
    // ui only: the arms' windows (Visit::Dispatch -> VisitWindows): THillFortWindow GOG 0x4e75f0, doModal GOG 0x4e7e90,
    // ui only: type_university_window GOG 0x5ef500, doModal GOG 0x5f0a20, TThievesGuildWindow GOG 0x5c8190,
    // ui only: heroWindow::centerWindow GOG 0x5ff240 (the windows centred by the overrides).
    // ui only: the arms' screen work (the visit's ScreenCall): updateHeroLocators GOG 0x4032e0 (after doMapTavern),
    // ui only: GameTime::delayTil GOG 0x4f82f0 (the 2 s look at a revealed cell), the inlined fizzleCenter's
    // ui only: mouseManager::hidePointer GOG 0x50d540, saveFizzleSourceX GOG 0x602cc0 and fizzleForwardX GOG 0x602dc0.
    // ui only: executive::doDialog GOG 0x4b0a10 - the war machine factory's recruitUnit loop: Visit::WarFactory's
    // Recruit (VisitWindows' Recruit override, RunRecruit's ExecutiveDialog)
    // The ocean bottle's eraseAndFizzle (inlined in GOG's dispatchEvent):
    // covers: launchSample GOG 0x59a590 via Dispatch -> OceanBottle -> EraseAndFizzle -> FizzleCenter -> FizzleCenterSound -> LaunchSample
    w.refused = nullptr;
    map::NewMapGame& g = *w.game;
    std::optional<game::HeroLook> look;
    if (w.own && w.level) look.emplace(LookInPlay(g, *w.own, w.level->constants));
    if (cell && hero == -1) {
        // advManager::doEvent GOG 0x4aaaa0 with getCurrHero NULL (0x4aaace): moveHero returns the trigger cell it
        // computed before endMoveHero and handleMapEvent, so a walk onto a map event whose guards killed the hero
        // (hero::deallocate: the player's current hero -1) still visits that cell. The switch has no case for the
        // event object (type 26): only mobilizeCurrHero(1, 0, 0) runs - the next hero's or town's context.
        const int32_t type = cell->objectType;
        if (type != o::kEvent) {
            w.refused = "a visit with no current hero (the original reads the NULL hero)";
            return kNotReproduced;
        }
        if (MobilizeCurrHero(*w.context, 1, false, false) != 0) {
            w.refused = "mobilizeCurrHero";
            return kNotReproduced;
        }
        return 0;
    }
    if (!cell || hero < 0 || size_t(hero) >= g.heroes.size()) {
        w.refused = "a hero past the heroes";
        return kNotReproduced;
    }
    if (g_visitObserver) g_visitObserver({hero, cell->objectType, cell->objectSubtype, point, SeenName(w, *cell)});
    // The type is read before mobilizeCurrHero: it takes the current hero off the map, and a visit of the current hero's
    // own cell (another hero meeting it) leaves the cell empty there; the original's switch runs on the type read first.
    const int32_t type = cell->objectType;
    if (MobilizeCurrHero(*w.context, 1, false, false) != 0) {
        w.refused = "mobilizeCurrHero";
        return kNotReproduced;
    }
    // covers: advManager::viewPuzzle GOG 0x41a7f0 via Obelisk -> ViewPuzzle
    // covers: recruitUnit::recruitUnit GOG 0x551460 via WarFactory -> Recruit -> ArmyRecruit
    Visit v{w, g, g.heroes[size_t(hero)], hero, cell, point, human};
    return v.Finish(v.Dispatch(type));
}

// advManager::doEventShipyard 0x49e2e0 called by itself (doAdvCommand's ADV_COMMAND_SHIPYARD arm: no hero visits;
// the function reads the current player's hero only for its message).
int DoEventShipyard(VisitWorld& w, map::MapCell* cell, uint32_t point, bool human) {
    w.refused = nullptr;
    map::NewMapGame& g = *w.game;
    if (!cell) {
        w.refused = "shipyard: no cell";
        return kNotReproduced;
    }
    HeroState none{};
    Visit v{w, g, none, -1, cell, point, human};
    return v.Finish(v.Shipyard());
}

// advManager::combatMonsterEvent 0x4ac580 called by itself (ADV-G12's generator).
int CombatMonsterEventDirect(VisitWorld& w, int32_t hero, map::MapCell* cell, uint32_t point, bool human, int32_t type,
                             int32_t& number, int32_t type2, int32_t number2, int32_t groups2, int32_t type3,
                             int32_t number3, int32_t groups3, int& winner) {
    w.refused = nullptr;
    map::NewMapGame& g = *w.game;
    if (!cell || hero < 0 || size_t(hero) >= g.heroes.size()) {
        w.refused = "combatMonsterEvent: no cell or a hero past the heroes";
        return kNotReproduced;
    }
    Visit v{w, g, g.heroes[size_t(hero)], hero, cell, point, human};
    const int r = v.CombatMonsterEvent(type, number, type2, number2, groups2, type3, number3, groups3, winner);
    return w.refused ? kNotReproduced : r;  // CreatureName's refusal (raised creatures of type 150), as in Finish
}

// advManager::doEventBoat 0x4a1010 called by moveHero's network early exit (the boarding remote move).
int DoEventBoat(VisitWorld& w, int32_t hero, map::MapCell* cell) {
    w.refused = nullptr;
    map::NewMapGame& g = *w.game;
    if (!cell || hero < 0 || size_t(hero) >= g.heroes.size()) {
        w.refused = "boat: no cell or a hero past the heroes";
        return kNotReproduced;
    }
    Visit v{w, g, g.heroes[size_t(hero)], hero, cell, 0, false};
    return v.Boat();
}

}  // namespace h3::adv
