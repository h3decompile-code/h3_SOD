// The visits of the objects a player owns or takes (h3/adv/object_visit.h): mines, creature dwellings, garrisons,
// shipyards, the refugee camp, the sirens, the prison and the robbed pyramid. Their guards' battles are not ported
// yet (refused).
#include <cstdio>

#include "h3/adv/garrison.h"
#include "h3/adv/object_visit_impl.h"
#include "h3/adv/pathfinder.h"
#include "h3/core/crt.h"
#include "h3/game/victory.h"
#include "h3/mod/options.h"

namespace h3::adv::visit {

namespace {

constexpr int kMaxBoats = 64;  // the game's boat records

bool HasCreatures(const map::Army& a) {
    for (int i = 0; i < game::kArmySlotCount; ++i)
        if (a.types[i] != -1 && a.counts[i] > 0) return true;
    return false;
}

}  // namespace

// advManager::doEventMine 0x4a39a0 (ENG 0x4a3610): a mine of the local player's team: nothing (its owner's human
// gets the guards' window: not ported); else guards are fought (not ported) and the mine is claimed for the local
// player (claimMine with the record), a human told its production (minevnt.txt and g_mineCharacteristics).
int Visit::Mine() {
    std::vector<map::Mine>& mines = g.map.map.objects.mines;
    if (cell->setup >= mines.size()) return Refuse("mine: a mine past the list");
    map::Mine& m = mines[cell->setup];
    if (game::OnSameTeam(g, int8_t(m.owner), w.localPlayer)) {
        if (int8_t(m.owner) == w.localPlayer && human) {
            // doMonsterJoinDialog(hero, &guards, 1): the guards' window ("leave guards").
            if (!w.windows) return Refuse("mine: no guards' window");
            return w.windows->MonsterJoin(hero, m.guards, true) == 0 ? 0 : Refuse("mine: the guards' window");
        }
        return 0;
    }
    if (HasCreatures(m.guards)) {
        if (human) {
            // advevent.txt 84 (guarded, no owner) or 187 (defended).
            BottomViewDefault();
            const int r = GuardsPrompt(Event(int8_t(m.owner) < 0 ? 84 : 187), false);
            if (r <= 0) return r < 0 ? kNotReproduced : 0;
        } else {
            const std::optional<int32_t> v = AiValue();
            if (!v) return Refuse("mine: aiValueOfEvent");
            if (*v <= 0) return 0;
        }
        int armies = 0;
        for (int i = 0; i < game::kArmySlotCount; ++i) armies += m.guards.types[i] != -1;
        int winner = 0;
        if (int8_t(m.owner) < 0 && armies == 1) {
            int32_t count = m.guards.counts[0];
            if (CombatMonsterEvent(m.guards.types[0], count, -1, 0, 0, -1, 0, 0, winner) != 0) return kNotReproduced;
            if (winner != 0) {
                m.guards.counts[0] = count;
                return 0;
            }
            m.guards = map::Army{};  // armyGroup::initialize
            if (human && Message(Event(85)) != 0) return kNotReproduced;  // the mine cleared
        } else {
            if (FightArmy(int8_t(m.owner), m.guards, winner) != 0) return kNotReproduced;
            if (winner != 0) return 0;
        }
        if (RestoreHeroCell(g, h) == false) return Refuse("mine: restoreCell");
    }
    if (human) {
        static constexpr int32_t kProduction[8] = {2, 1, 2, 1, 1, 1, 1000, 33752069};  // 0x678288
        const int32_t type = int8_t(m.type);
        const std::vector<std::string>& texts = w.texts->mineEvents;
        if (type < 0 || type > 7 || size_t(type) >= texts.size()) return Refuse("mine: a type past the texts");
        if (Message(texts[size_t(type)], type, -kProduction[type]) != 0) return kNotReproduced;
    }
    if (!w.victory) return Refuse("mine: no victory context");
    return game::ClaimMineInPlay(g, int32_t(cell->setup), w.localPlayer, 1, *w.victory) == 0 ? 0 : Refuse("claimMine");
}

// advManager::doEventCreatureGenerator 0x4a18b0 (ENG 0x4a1520): a dwelling (getGeneratorId: the first whose
// entrance bytes are the point's) not of the local player's team has its guards fought (a computer asks
// aiValueOfEvent; a human is asked, its battle is refused) and is claimed (claimGenerator). Then a computer buys
// in a dwelling of the local player or of nobody (aiPurchaseCreatures); a human is asked (advevent.txt 35 with the
// dwelling's name (crgen1.txt / crgen4.txt by the subtype) and the creature, 36 with the four creatures) and, on
// anything but a decline, the free creatures join an owner's army (JoinFreeCreatures, with the "join" lines), then
// generatorEvent.
int Visit::Dwelling() {
    std::vector<map::Dwelling>& ds = g.map.map.objects.dwellings;
    int32_t id = -1;
    for (size_t i = 0; i < ds.size(); ++i)
        if (ds[i].x == uint32_t(PointX(point)) && ds[i].y == uint32_t(PointY(point)) && ds[i].z == uint32_t(PointZ(point))) {
            id = int32_t(i);
            break;
        }
    if (id < 0) return Refuse("dwelling: no generator at the point (the original indexes -1)");
    map::Dwelling& d = ds[size_t(id)];
    const int32_t kind = cell->objectType;
    const std::vector<std::string>& names = kind == o::kDwelling ? w.texts->dwellingNames : w.texts->dwellingNames4;
    if (human && (cell->objectSubtype < 0 || size_t(cell->objectSubtype) >= names.size()))
        return Refuse("dwelling: a subtype past the names");
    if (!game::OnSameTeam(g, int8_t(d.owner), w.localPlayer)) {
        if (HasCreatures(d.guards)) {
            if (human) {
                // genrltxt.txt 422: the dwelling's name, the guards' total size and the first guard (a decline
                // ends it).
                int first = 0;
                while (first < game::kArmySlotCount && d.guards.types[first] == -1) ++first;
                int32_t total = 0;
                for (int k = 0; k < game::kArmySlotCount; ++k)
                    if (d.guards.types[k] != -1) total = int32_t(uint32_t(total) + uint32_t(d.guards.counts[k]));
                const std::string text =
                    FormatText(General(422).c_str(), names[size_t(cell->objectSubtype)].c_str(),
                               ArmySizeName(total, 2).c_str(), CreatureName(d.guards.types[first], true).c_str());
                BottomViewDefault();
                const int r = GuardsPrompt(text, true);
                if (r <= 0) return r < 0 ? kNotReproduced : 0;
            } else {
                const std::optional<int32_t> v = AiValue();
                if (!v) return Refuse("dwelling: aiValueOfEvent");
                if (*v <= 0) return 0;
            }
            int winner = 0;
            if (FightArmy(-1, d.guards, winner) != 0) return kNotReproduced;
            if (winner != 0) return 0;
        }
        if (!game::OnSameTeam(g, int8_t(d.owner), w.localPlayer)) {
            if (!w.victory) return Refuse("dwelling: no victory context");
            if (game::ClaimGeneratorInPlay(g, id, w.localPlayer, *w.victory) != 0) return Refuse("claimGenerator");
        }
    }
    if (!human) {
        if (int8_t(d.owner) == w.localPlayer || int8_t(d.owner) < 0) {
            if (!w.townVisit) return Refuse("dwelling: no town visit world");
            if (AiPurchaseCreatures(*w.townVisit, hero, d) != 0) return Refuse("aiPurchaseCreatures");
        }
        return 0;
    }
    const std::string& name = names[size_t(cell->objectSubtype)];
    if (kind == o::kDwelling)
        gText = FormatText(Event(35).c_str(), name.c_str(), CreatureName(d.creatures[0], true).c_str());
    else if (kind == o::kDwellingMulti)
        gText = FormatText(Event(36).c_str(), name.c_str(), CreatureName(d.creatures[0], true).c_str(),
                       CreatureName(d.creatures[1], true).c_str(), CreatureName(d.creatures[2], true).c_str(),
                       CreatureName(d.creatures[3], true).c_str());
    const std::optional<int32_t> r = Dialog(gText, 2);
    if (!r) return Refuse("dwelling: a dialog without an answer");
    if (*r == kDialogDecline) return 0;
    if (int8_t(d.owner) == w.localPlayer) {
        bool canRecruit = false;
        if (JoinFreeCreatures(d, true, canRecruit) != 0) return kNotReproduced;
        if (!canRecruit) return 0;
    }
    return GeneratorEvent(id);
}

// The free creatures of a dwelling (the loop doEventCreatureGenerator inlines and generatorEvent repeats): every
// creature of level 0 (akCreatureTypeTraits +4) joins the hero's army whole (armyGroup::add) and its stock becomes 0;
// none left: genrltxt 423 ("no creatures", the plural name); no room: 426 (getArmyName of the stock); joined (only
// with joinText): 424 (the stock and getArmyName). The lines are shown together (a message) when there are any.
// canRecruit: a creature of another level is offered.
int Visit::JoinFreeCreatures(map::Dwelling& d, bool joinText, bool& canRecruit) {
    const std::vector<game::CreatureInfo>& cr = *w.own->tables->creatures;
    const std::vector<std::string>& general = w.texts->general;
    auto line = [&](size_t i) { return i < general.size() ? general[i].c_str() : ""; };
    std::string result;
    canRecruit = false;
    for (int i = 0; i < 4; ++i) {
        const int32_t creature = d.creatures[i];
        if (creature == -1) continue;
        // akCreatureTypeTraits[creature].level unchecked: a type past the table reads the exe's data after it (the
        // window; refused past that, and below 0).
        const std::optional<int32_t> level = game::CreatureLevelAt(*w.own->tables, creature);
        if (!level) return Refuse("dwelling: a creature past the table");
        if (*level != 0) {
            canRecruit = true;
            continue;
        }
        const int16_t n = d.counts[i];
        if (n == 0) {
            // The plural name's pointer (+0x18) of a row past the table is exe data, not a string: refused.
            if (size_t(creature) >= cr.size()) return Refuse("dwelling: the plural name of a creature past the table");
            result += FormatText(line(423), cr[size_t(creature)].namePlural.c_str());
        } else if (!ArmyAdd(creature, n)) {
            result += FormatText(line(426), CreatureName(creature, n != 1).c_str());
        } else {
            if (joinText) result += FormatText(line(424), int32_t(n), CreatureName(creature, n != 1).c_str());
            d.counts[i] = 0;
        }
    }
    if (!result.empty() && Message(result) != 0) return kNotReproduced;
    return 0;
}

// advManager::generatorEvent 0x4aba50 (ENG 0x4ab740): a dwelling of the local player has its free creatures join
// again (no "join" lines; with nothing else offered it ends); then recruitUnit's dialog over the hero's army with the
// four creatures and stocks, view only when another player owns the dwelling.
int Visit::GeneratorEvent(int32_t id) {
    map::Dwelling& d = g.map.map.objects.dwellings[size_t(id)];
    if (int8_t(d.owner) == w.localPlayer) {
        bool canRecruit = false;
        if (JoinFreeCreatures(d, false, canRecruit) != 0) return kNotReproduced;
        if (!canRecruit) return 0;
    }
    if (!w.windows) return Refuse("dwelling: no recruit window");
    RecruitRequest req;
    req.hero = hero;
    for (int i = 0; i < 4; ++i) {
        req.types[size_t(i)] = d.creatures[i];
        req.stocks[size_t(i)] = &d.counts[i];
    }
    req.viewOnly = int8_t(d.owner) != w.localPlayer && int8_t(d.owner) >= 0;
    return w.windows->Recruit(req) == 0 ? 0 : Refuse("dwelling: the recruit window");
}

// The Garrison (inlined): one not of the local player's team has its army fought (not ported) and is claimed
// (claimGarrison, then checkLevel); then a computer's hero swaps creatures with its owner's garrison
// (aiEnterGarrison); a human's hero gets the garrison's window (doEventGarrison). A human's battle is refused.
int Visit::Garrison() {
    std::vector<map::Garrison>& gs = g.map.map.objects.garrisons;
    if (cell->setup >= gs.size()) return Refuse("garrison: a garrison past the list");
    map::Garrison& gar = gs[cell->setup];
    if (!game::OnSameTeam(g, int8_t(gar.owner), w.localPlayer)) {
        if (HasCreatures(gar.army)) {
            int winner = 0;
            if (FightArmy(int8_t(gar.owner), gar.army, winner) != 0) return kNotReproduced;
            if (winner != 0) return 0;
        }
        if (!w.victory) return Refuse("garrison: no victory context");
        if (game::ClaimGarrisonInPlay(g, int32_t(cell->setup), w.localPlayer, *w.victory) != 0)
            return Refuse("claimGarrison");
        if (CheckLevel() != 0) return kNotReproduced;
    }
    if (human) {
        if (!w.windows) return Refuse("garrison: no window");
        return w.windows->Garrison(hero, int32_t(cell->setup)) == 0 ? 0 : Refuse("garrison: the window");
    }
    if (!w.townVisit) return Refuse("garrison: no town visit world");
    const bool before7 = g.campaign && g.bigCampaignIndex < 7;
    return AiEnterGarrison(*w.townVisit, hero, gar, before7) == 0 ? 0 : Refuse("aiEnterGarrison");
}

// advManager::doEventShipyard 0x49e2e0 (ENG 0x49df50): mobilizeCurrHero(0, 0, 1); a shipyard not of the local
// player's team is claimed for it (claimShipyard); a human then may build a boat on the boat cell (the data's bytes
// 1 and 2): none (0xff) — a message; a hero or boat there (or 64 boats) — a message; the local player without 1000
// gold and 10 wood — a message; else the shipyard's window (a recorded choice: OK builds) and createBoat, paid.
int Visit::Shipyard() {
    if (MobilizeCurrHero(*w.context, 0, false, true) != 0) return Refuse("shipyard: mobilizeCurrHero");
    if (!game::OnSameTeam(g, int8_t(uint8_t(cell->setup)), w.localPlayer)) {
        if (!w.victory) return Refuse("shipyard: no victory context");
        if (game::ClaimShipyardInPlay(g, PointX(point), PointY(point), PointZ(point), w.localPlayer, *w.victory) != 0)
            return Refuse("claimShipyard");
    }
    if (!human) return 0;
    const int32_t bx = int32_t((cell->setup >> 8) & 0xff), by = int32_t((cell->setup >> 16) & 0xff);
    const int32_t bz = PointZ(point);
    const std::vector<std::string>& gen = w.texts->general;
    auto general = [&gen](size_t i) { return i < gen.size() ? gen[i] : std::string(); };
    if (bx == 0xff) {
        map::PlayerState* p = Current();
        if (!p) return Refuse("shipyard: no current player");
        if (p->currentHero == -1) return Message(Event(189));
        if (p->currentHero < 0 || size_t(p->currentHero) >= g.heroes.size()) return Refuse("shipyard: the current hero");
        char text[512];
        std::snprintf(text, sizeof text, general(135).c_str(), game::HeroNameText(g.heroes[size_t(p->currentHero)]).c_str());
        return Message(text);
    }
    const map::MapBody& b = g.map.map.body;
    const int64_t i = (int64_t(bz) * b.size + by) * b.size + bx;
    if (i < 0 || i >= int64_t(b.cells.size())) return Refuse("shipyard: a cell past the map");
    const map::MapCell& bc = b.cells[size_t(i)];
    if (bc.flags & cell_flag::kTrigger) {
        int boats = 0;
        for (const map::Boat& boat : g.map.map.objects.boats) boats += boat.active != 0;
        if (bc.objectType == o::kBoat || bc.objectType == o::kHero || boats >= kMaxBoats)
            return Dialog(general(52), 1, -1, 0, -1, 0, -1, 0, 0xd0, 0x28) ? 0 : Refuse("a dialog without an answer");
    }
    if (w.localPlayer < 0 || w.localPlayer >= game::kPlayerCount) return Refuse("shipyard: the local player");
    std::array<int32_t, game::kResourceCount>& res = g.players[size_t(w.localPlayer)].resources;
    if (res[kGold] < 1000 || res[kWood] < 10) return Message(general(330));
    // doShipyard(0) 0x5d2720 (ENG 0x5d2b20): the window; m_dialogReturn OK (0x7802) buys.
    const std::optional<int32_t> r = DialogArgs("", {kShipyardWindow, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    if (!r) return Refuse("shipyard: a window without an answer");
    if (*r != kDialogOk) return 0;
    int32_t id = -1;
    if (CreateBoat(g, bx, by, bz, w.localPlayer, false, 1, *w.own, id) != 0) return Refuse("shipyard: createBoat");
    if (id == -1) return 0;
    res[kGold] -= 1000;
    res[kWood] -= 10;
    return 0;
}

// advManager::doEventRefugeeCamp 0x4a4600 (ENG 0x4a4270): the creatures left (the data) of the subtype's type. A
// human is told an empty camp (advevent.txt 44 with the object's name, g_quickViewText) or asked (112 with the
// creature) and goes on only on an accept; a computer passes an empty camp. Then recruitEvent (inlined): a hero of a
// human player gets recruitUnit's dialog over its army (one creature, the stock a short of the data), any other
// aiRecruitRefugees; the number left becomes the data.
int Visit::RefugeeCamp() {
    if (human) {
        const std::vector<std::string>& names = w.texts->objectNames;
        if (cell->objectType < 0 || size_t(cell->objectType) >= names.size()) return Refuse("refugee camp: the name");
        const char* name = names[size_t(cell->objectType)].c_str();
        if (cell->setup == 0) {
            gText = FormatText(Event(44).c_str(), name);
            return Message(gText);
        }
        gText = FormatText(Event(112).c_str(), name, CreatureName(cell->objectSubtype, true).c_str());
        const std::optional<int32_t> r = Dialog(gText, 2);
        if (!r) return Refuse("refugee camp: a dialog without an answer");
        if (*r != kDialogAccept) return 0;
    } else if (cell->setup == 0) {
        return 0;
    }
    int16_t number = int16_t(cell->setup);
    if (game::BelongsToHuman(g, h)) {
        if (!w.windows) return Refuse("refugee camp: no recruit window");
        RecruitRequest req;
        req.hero = hero;
        req.types[0] = cell->objectSubtype;
        req.stocks[0] = &number;
        if (w.windows->Recruit(req) != 0) return Refuse("refugee camp: the recruit window");
    } else {
        if (int8_t(h.owner) < 0) return Refuse("refugee camp: a hero of no owner (aiRecruitRefugees reads player -1)");
        if (!w.townVisit) return Refuse("refugee camp: no town visit world");
        if (AiRecruitRefugees(*w.townVisit, hero, cell->objectSubtype, number) != 0) return Refuse("aiRecruitRefugees");
    }
    cell->setup = uint32_t(int32_t(number));
    return 0;
}

// advManager::doEventSiren 0x4a5980 (ENG 0x4a55f0) with aiVisitSirens 0x527ec0: once a week every stack above one
// creature keeps (short)_ftol((float)count · 0.7); the hit points lost times the experience bonus factor (as floats)
// is the experience given.
int Visit::Sirens() {
    if (h.flags & hero_flag::kSirens) {
        if (human) return Message(Event(133));
        return 0;
    }
    const std::vector<game::CreatureInfo>& cr = *w.own->tables->creatures;
    int32_t total = 0;
    for (int k = 0; k < game::kArmySlotCount; ++k) {
        if (h.armyTypes[k] == -1 || h.armyCounts[k] <= 1) continue;
        if (h.armyTypes[k] < 0 || size_t(h.armyTypes[k]) >= cr.size()) return Refuse("sirens: a creature past the table");
        const int32_t troops = h.armyCounts[k];
        const int32_t kept = int16_t(Ftol(double(float(troops)) * 0.7));
        h.armyCounts[k] = kept;
        total = int32_t(uint32_t(total) +
                        uint32_t(cr[size_t(h.armyTypes[k])].hitPoints) * uint32_t(troops - kept));
    }
    const std::optional<double> factor = ExperienceBonusFactor();
    if (!factor) return Refuse("sirens: getExperienceBonusFactor");
    const int32_t experience = Ftol(*factor * double(float(total)));
    if (experience) {
        if (human) {
            char text[512];
            std::snprintf(text, sizeof text, Event(132).c_str(), experience);
            if (Message(text) != 0) return kNotReproduced;
        }
        if (GiveExperience(experience, true) != 0) return kNotReproduced;
    } else if (human && Message(Event(134)) != 0) {
        return kNotReproduced;
    }
    h.flags |= hero_flag::kSirens;
    return 0;
}

// advManager::doEventPrison 0x4a3eb0 (ENG 0x4a3b20): a hero (the data) no longer in the prison (availability 0x41):
// the prison is erased; g_currentPlayer with 8 heroes: a message; else the prison is erased, the hero joins the
// visitor's owner (a show-hero record; availability, the hiring bits, g_currentPlayer's list), stands at the point
// facing 2 with no flags and full movement (getMobility), the cell no entrance and type 0 before the hero obscures it.
int Visit::Prison() {
    const uint32_t id = cell->setup;
    std::array<uint8_t, game::kHeroCount>& available = g.map.scenario.heroOwner;
    if (id >= available.size() || id >= g.heroes.size()) return Refuse("prison: a hero past the heroes");
    if (available[id] != 0x41) {
        if (human && Message(Event(104)) != 0) return kNotReproduced;
        return EraseAndFizzle();
    }
    map::PlayerState* p = Current();
    if (!p) return Refuse("prison: no current player");
    if (p->heroCount >= 8) {
        if (human) return Message(Event(103));
        return 0;
    }
    // A hacked negative count: the original writes m_heroes[count] before the list (+0x04 the current hero, +0x00 the
    // owner and the count, the previous record): the record's other fields, not reproduced.
    if (p->heroCount < 0) return Refuse("prison: a negative hero count (the append writes before the list)");
    if (human && Message(Event(102)) != 0) return kNotReproduced;
    if (EraseObject(*cell, point, true) != 0) return kNotReproduced;
    HeroState& prisoner = g.heroes[id];
    map::ShowHeroRecord r;  // game::recordShowHero(prisoner, owner, point, 0)
    r.currentPlayer = uint8_t(w.localPlayer);
    r.hero = int32_t(id);
    r.player = uint8_t(h.owner);
    r.oldOwner = prisoner.owner;
    r.position = point;
    r.oldPosition = MakePoint(prisoner.x, prisoner.y, prisoner.z);
    r.unk18 = 0;
    r.inBoat = uint8_t((prisoner.flags >> hero_flag::kInBoatShift) & 1);
    map::PlayRecord pr;
    pr.kind = map::PlayRecord::kShowHero;
    pr.show = r;
    g.playRecords.push_back(pr);
    prisoner.owner = h.owner;
    available[id] = uint8_t(h.owner);
    if (h.owner < 0 || h.owner >= game::kPlayerCount) return Refuse("prison: an owner past the bitset (the original throws)");
    if (mod::MarkHeroHired()) g.map.scenario.heroMayBeHiredBy[id] |= 1 << h.owner;  // SoD_SP: 0x4a3d14
    p->heroes[size_t(p->heroCount)] = int32_t(id);
    ++p->heroCount;
    prisoner.x = int16_t(PointX(point));
    prisoner.y = int16_t(PointY(point));
    prisoner.z = int16_t(PointZ(point));
    prisoner.flags = 0;
    prisoner.unk47 = 2;
    const game::HeroWorld hw = map::HeroWorldOf(g, w.own->rus);
    const std::optional<int32_t> mobility = game::CalcMaxMovement(prisoner, *w.own->tables, hw);
    if (!mobility) return Refuse("prison: getMobility");
    prisoner.movement = *mobility;
    prisoner.maxMovement = *mobility;
    cell->flags &= uint16_t(~cell_flag::kTrigger);
    cell->objectType = 0;
    if (ObscureCell(prisoner, *w.context->sw) != 0) return Refuse("prison: obscureCell");
    return FizzleCenter(1);
}

// advManager::doEventPyramid 0x4a4230 (ENG 0x4a3ea0): a human accepts (a decline leaves), a computer goes when the
// pyramid is worth it; the cell is visited; a robbed pyramid (bit 0 clear) costs 2 luck once; a guarded one's battle
// (combatMonsterEvent: 40 gold and 20 diamond golems), checkLevel, the spell learnt (a human told so).
int Visit::Pyramid() {
    if (human) {
        BottomViewDefault();
        const std::optional<int32_t> r = Dialog(Event(105), 2);
        if (!r) return Refuse("pyramid: a dialog without an answer");
        if (*r == kDialogDecline) return 0;
    } else {
        const std::optional<int32_t> v = AiValue();
        if (!v) return Refuse("pyramid: aiValueOfEvent");
        if (*v <= 0) return 0;
    }
    SetCellVisited(g, cell->setup, h.owner);
    if (cell->setup & 1) {
        int32_t golems = 40;
        int winner = 0;
        if (CombatMonsterEvent(0x74, golems, 0x75, 20, 2, -1, 0, 0, winner) != 0) return kNotReproduced;
        if (winner != 0) return 0;
        if (CheckLevel() != 0) return kNotReproduced;
        const int32_t spell = int32_t(cell->setup << 11) >> 24;
        // A human's message: advevent 106 and the spell's name ("%s'%s'."), with 109 (no spellbook) or 108 (no
        // Wisdom) after it, or the spell's icon (9). akSpellTraits[spell] is read before setPyramid.
        if (human && (spell < 0 || spell >= game::kHeroSpellCount)) return Refuse("pyramid: a spell past the spells");
        char text[500];
        if (human) std::snprintf(text, sizeof text, "%s'%s'.", Event(106).c_str(), SpellName(spell).c_str());
        cell->setup = (cell->setup & 0xffe01ffeu) | uint32_t(spell & 0xff) << 13;  // setPyramid(0, spell)
        if (spell < 0 || spell >= game::kHeroSpellCount) return Refuse("pyramid: a spell past the spells");
        if (!game::WearsArtifact(h, kSpellbook, *w.own->tables))
            return human ? Message(std::string(text) + Event(109)) : 0;
        if (SpellLevel(spell) > int32_t(h.secSkill[kWisdom]) + 2) return human ? Message(std::string(text) + Event(108)) : 0;
        game::AddSpell(h, spell);
        return human ? Message(text, 9, spell) : 0;
    }
    if (human && Message(Event(107), 0xd, 0, 0xd, 0) != 0) return kNotReproduced;
    if (!(h.flags & hero_flag::kPyramid)) {
        h.flags |= hero_flag::kPyramid;
        h.luckBonus = int8_t(h.luckBonus - 2);
    }
    return 0;
}

}  // namespace h3::adv::visit
