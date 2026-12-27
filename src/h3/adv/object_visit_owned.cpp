// The visits of the objects a player owns or takes (h3/adv/object_visit.h): mines, creature dwellings, garrisons,
// shipyards, the refugee camp, the sirens, the prison and the robbed pyramid. Their guards' battles are not ported
// yet (refused).
#include <array>
#include <cstdio>

#include "h3/adv/garrison.h"
#include "h3/adv/object_visit_impl.h"
#include "h3/adv/pathfinder.h"
#include "h3/core/crt.h"
#include "h3/game/hero_state.h"
#include "h3/game/player_did.h"
#include "h3/game/victory.h"
#include "h3/map/game_memory.h"
#include "h3/map/h3m_scenario.h"
#include "h3/map/overlaid_player.h"
#include "h3/mod/options.h"
#include "h3/res/exe_image.h"
#include "h3/mod/sodsp_fusion.h"

namespace h3::adv::visit {

namespace {

constexpr int kMaxBoats = 64;  // the game's boat records
constexpr size_t kNamePluralOffset = 0x18;  // akCreatureTypeTraits' plural name pointer
constexpr int64_t kSpellNameOffset = 0x10;   // akSpellTraits' name pointer
constexpr int64_t kSpellLevelOffset = 0x18;  // akSpellTraits' level

// armyGroup::hasCreatures GOG 0x4496a0: any slot's type set (the count is not read: a hacked guard of a type and no
// troops still guards).
bool HasCreatures(const map::Army& a) {
    // Inlined here: armyGroup::hasCreatures GOG 0x4496a0.
    for (int i = 0; i < game::kArmySlotCount; ++i)
        if (a.types[i] != -1) return true;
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
        int armies = 0;  // Inlined here: armyGroup::getNumArmies GOG 0x44acc0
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
            if (human && MapMessage(0x4a379b, Event(85)) != 0) return kNotReproduced;  // the mine cleared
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
        if (MapMessage(0x4a3805, texts[size_t(type)], type, -kProduction[type]) != 0) return kNotReproduced;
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
    int32_t id = -1;  // Inlined here: game::getGeneratorId GOG 0x4bb900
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
                int32_t total = 0;  // Inlined here: armyGroup::getCreatureTotal() GOG 0x44ada0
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
    // Options::Hd::skipMapMessages: HD.TE's LoHook 0x4a17b7 (handler 0x010b1ea0) skips the question of the 1- and
    // 4-creature dwellings (to 0x4a1917, g_text not formatted) unless the first creature is past the creature count
    // (the immediate at 0x5c8047: 150) or below 0, or joins free (level 0) and has a stock.
    constexpr int32_t kHdCreatureLimit = 150;
    if ((kind == o::kDwelling || kind == o::kDwellingMulti) && mod::Current().hd.skipMapMessages) {
        const int32_t first = d.creatures[0];
        bool skip = false;
        if (first >= 0 && first < kHdCreatureLimit) {
            const std::optional<int32_t> level = game::CreatureLevelAt(*w.own->tables, first);
            if (!level) return Refuse("dwelling: a creature past the table");
            skip = !(*level == 0 && d.counts[0] != 0);
        }
        if (skip && HdSkipsQuestion()) {
            if (int8_t(d.owner) == w.localPlayer) {
                bool canRecruit = false;
                if (JoinFreeCreatures(d, true, canRecruit) != 0) return kNotReproduced;
                if (!canRecruit) return 0;
            }
            return GeneratorEvent(id);
        }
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
            // The plural name's pointer (+0x18, GOG 0x4a1d26 into formatString 0x50c600) of a row past the table: the
            // string it points to in the exe's read-only data (ADV-F33); null or any other address refused.
            std::string plural;
            if (creature >= 0 && size_t(creature) < cr.size()) {
                plural = cr[size_t(creature)].namePlural;
            } else {
                const std::optional<int32_t> at = game::CreatureRowI32(*w.own->tables, creature, kNamePluralOffset);
                const res::ExeImage* exe = w.own->tables->exe;
                if (!at || *at == 0 || !exe || !exe->ReadOnlyString(uint32_t(*at), plural))
                    return Refuse("dwelling: the plural name of a creature past the table");
            }
            result += FormatText(line(423), plural.c_str());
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
    // Inlined here: game::getGeneratorId GOG 0x4bb900 (Dwelling's lookup by the point, the same first match: id)
    // host: Recruit — executive::doDialog GOG 0x4b0a10 (recruitUnit's loop: VisitWindows' Recruit, RunRecruit's
    // ExecutiveDialog)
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
        char text[512];  // Inlined here: formatString GOG 0x50c600 (its static buffer is 512 bytes too)
        std::snprintf(text, sizeof text, general(135).c_str(), game::HeroNameText(g.heroes[size_t(p->currentHero)]).c_str());
        return Message(text);
    }
    const map::MapBody& b = g.map.map.body;
    const int64_t i = (int64_t(bz) * b.size + by) * b.size + bx;
    if (i < 0 || i >= int64_t(b.cells.size())) return Refuse("shipyard: a cell past the map");
    const map::MapCell& bc = b.cells[size_t(i)];
    auto cannotBuild = [&] {
        return Dialog(general(52), 1, -1, 0, -1, 0, -1, 0, 0xd0, 0x28) ? 0 : Refuse("a dialog without an answer");
    };
    if (mod::HeroFusionOn()) {
        // SoD_SP's HeroFusion (LoHook 0x49e177 on the boat cell's trigger test, handler 0x1001bfa0; no multiplayer
        // test): the current player's current hero standing on the boat cell (mobilized off it above, so the original
        // would build the boat under it) cannot have one built.
        const map::PlayerState* p = Current();
        if (!p) return Refuse("shipyard: no current player");
        if (p->currentHero != -1) {
            if (p->currentHero < 0 || size_t(p->currentHero) >= g.heroes.size()) return Refuse("shipyard: the current hero");
            const HeroState& ch = g.heroes[size_t(p->currentHero)];
            if ((int64_t(ch.z) * b.size + ch.y) * b.size + ch.x == i) {
                mod::NoteChange("HeroFusion: a boat under the hero");
                return cannotBuild();
            }
        }
    }
    if (bc.flags & cell_flag::kTrigger) {
        int boats = 0;  // Inlined here: game::getBoatsBuilt GOG 0x4ccdd0 (m_allocated +0x18)
        for (const map::Boat& boat : g.map.map.objects.boats) boats += boat.active != 0;
        if (bc.objectType == o::kBoat || bc.objectType == o::kHero || boats >= kMaxBoats) return cannotBuild();
    }
    if (w.localPlayer < 0 || w.localPlayer >= game::kPlayerCount) return Refuse("shipyard: the local player");
    std::array<int32_t, game::kResourceCount>& res = g.players[size_t(w.localPlayer)].resources;
    if (res[kGold] < 1000 || res[kWood] < 10) return Message(general(330));
    // host: answer — doShipyard(0) GOG 0x5d2720 (ENG 0x5d2b20): the window; m_dialogReturn OK (0x7802) buys.
    const std::optional<int32_t> r = DialogArgs("", {kShipyardWindow, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0});
    if (!r) return Refuse("shipyard: a window without an answer");
    if (*r != kDialogOk) return 0;
    int32_t id = -1;
    const game::Doing doing(game::Did::kBuyBoat, hero);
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
    // host: Recruit — executive::doDialog GOG 0x4b0a10 (recruitUnit's loop: VisitWindows' Recruit, RunRecruit's
    // ExecutiveDialog)
    if (human) {
        const std::vector<std::string>& names = w.texts->objectNames;
        if (cell->objectType < 0 || size_t(cell->objectType) >= names.size()) return Refuse("refugee camp: the name");
        const char* name = names[size_t(cell->objectType)].c_str();
        if (cell->setup == 0) {
            gText = FormatText(Event(44).c_str(), name);
            return Message(gText);
        }
        // Options::Hd::skipMapMessages: HD.TE's LoHook 0x4a42e9 (handler 0x010b1fa0) goes on at 0x4a4370 (no question,
        // g_text not formatted).
        if (!HdSkipsQuestion()) {
            gText = FormatText(Event(112).c_str(), name, CreatureName(cell->objectSubtype, true).c_str());
            const std::optional<int32_t> r = Dialog(gText, 2);
            if (!r) return Refuse("refugee camp: a dialog without an answer");
            if (*r != kDialogAccept) return 0;
        }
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
        if (human) return MapMessage(0x4a5635, Event(133));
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
            if (MapMessage(0x4a5696, text) != 0) return kNotReproduced;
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
    // The fizzle's sample and screen (GOG calls fizzleCenter and has an inlined copy):
    // covers: launchSample GOG 0x59a590 via FizzleCenter -> FizzleCenterSound -> LaunchSample
    // covers: heroWindowManager::saveFizzleSourceX GOG 0x602cc0 via FizzleCenter -> fizzleDraw
    // covers: heroWindowManager::fizzleForwardX GOG 0x602dc0 via FizzleCenter -> fizzleDraw
    const uint32_t id = cell->setup;
    std::array<uint8_t, game::kHeroCount>& available = g.map.scenario.heroOwner;
    constexpr uint8_t kHeldInPrison = 0x41;  // m_heroOwner's value for a hero waiting in a prison
    const int kHeroGoneEvent = 104;           // advevent 104: the prisoner is gone
    // ADV-F11a: a held id past 155 joins through &m_heroes[id] over the game's later fields: the record's bytes (156:
    // +0x000..+0x45f over the game's tail, map::GameMemory) in a copy that every write goes back through, in the
    // original's order (the record's owner, then the availability byte - for 156 the record's +0x9c, its third army
    // type's high byte -, the position, the movement, obscureCell's fields). A record over unknown memory (157 and
    // on, 156's +0x460..) refused.
    const bool past = id >= available.size() || id >= g.heroes.size();
    uint8_t* availableByte = nullptr;
    map::GameMemory memory(g);
    game::HeroState pastRecord;
    const int64_t pastAt = map::GameMemory::HeroOffset(int64_t(int32_t(id)));
    constexpr int64_t kPastHeld = 0x460;  // 156's bytes held over the game's tail
    auto pastByteHeld = [](int64_t k) {
        return k < int64_t(game::kHeroBiographyOffset) || k >= int64_t(game::kHeroBiographyOffset + game::kHeroBiographySize);
    };
    auto loadPast = [&] {
        std::array<uint8_t, game::kHeroStateSize> b{};
        for (int64_t k = 0; k < kPastHeld; ++k) b[size_t(k)] = memory.U8(pastAt + k).value_or(0);
        game::HeroFromBytes(b.data(), pastRecord);
    };
    auto storePast = [&] {  // the copy's changed bytes back (the biography's string bytes are not the copy's)
        if (!past) return;
        std::array<uint8_t, game::kHeroStateSize> b{};
        game::HeroToBytes(pastRecord, b.data());
        for (int64_t k = 0; k < kPastHeld; ++k)
            if (pastByteHeld(k) && memory.U8(pastAt + k) != b[size_t(k)]) memory.PutU8(pastAt + k, b[size_t(k)]);
        loadPast();
    };
    if (past) {
        // QR-Q8-4: `cmp byte [eax+ebx+4DF18h],41h` (GOG 0x4a3ec5) unchecked: an id past 155 reads the game's next
        // fields (heroMayBeHiredBy's dwords for 156..779: map::GameTailByte, where the loader wrote the prison's
        // 0x41). Not held: the message and the erase as for any id.
        constexpr int64_t kGameHeroOwner = 0x4df18;  // m_heroOwner[156]
        availableByte = map::GameTailByte(g.map.scenario, map::ScenarioTail{}, kGameHeroOwner + int64_t(int32_t(id)));
        if (!availableByte) return Refuse("prison: a hero id past the game's known fields");
        if (*availableByte != kHeldInPrison) {
            if (human && Message(Event(kHeroGoneEvent)) != 0) return kNotReproduced;
            return EraseAndFizzle();
        }
        bool held = true;
        for (int64_t k = 0; k < kPastHeld && held; ++k) held = !pastByteHeld(k) || memory.Writable(pastAt + k, 1);
        if (!held || id != uint32_t(game::kHeroCount))
            return Refuse("prison: a held hero past the heroes (its record over unknown memory)");
        if (mod::MarkHeroHired()) return Refuse("prison: SoD_SP's hiring bit of a hero past the heroes");
        loadPast();
    } else {
        availableByte = &available[id];
    }
    if (*availableByte != kHeldInPrison) {
        if (human && Message(Event(kHeroGoneEvent)) != 0) return kNotReproduced;
        return EraseAndFizzle();
    }
    map::PlayerState* p = Current();
    if (!p) return Refuse("prison: no current player");
    if (p->heroCount >= 8) {
        if (human) return Message(Event(103));
        return 0;
    }
    // ADV-F10: a hacked negative count: `mov [eax+ecx*4+8],ebx` (GOG 0x4a40b3) writes m_heroes[count] before the
    // list - -1 the current hero (+0x04), -2 the colour, the count and two pad bytes (+0x00), -3 and below the
    // previous records - then re-reads the count byte (+1) and adds one. Through the game object's bytes
    // (map::GameMemory: the records over the registered source and sink); a write past what it holds (the world map
    // before player 0) is refused here, before the first change.
    const int64_t record = map::GameMemory::PlayerOffset(w.currentPlayer);
    const int64_t slot = record + map::kRecordHeroList + int64_t(sizeof(int32_t)) * p->heroCount;
    const bool viaMemory = p->heroCount < 0;
    if (viaMemory && (!memory.Writable(slot, sizeof(int32_t)) || !memory.Writable(record + map::player_field::kHeroCount, 1)))
        return Refuse("prison: a negative hero count writes past the held records");
    if (human && MapMessage(0x4a3c4f, Event(102)) != 0) return kNotReproduced;
    // The map drawn with the colour cycling off and the animation counter paused before the erase (ADV-F44: missing
    // here, the fizzle faded in from the screen as the rescue message left it).
    // host: eraseDraw - advManager::completeDraw GOG 0x40f870 (0) and advManager::updateScreen GOG 0x40f270 (0, 0)
    if (w.context->eraseDraw) w.context->eraseDraw();
    if (EraseObject(*cell, point, true) != 0) return kNotReproduced;
    HeroState& prisoner = past ? pastRecord : g.heroes[id];
    // Inlined here: game::recordShowHero GOG 0x49cb20 (prisoner, owner, point, 0): the show-hero record pushed
    map::ShowHeroRecord r;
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
    storePast();
    *availableByte = uint8_t(h.owner);
    if (past) loadPast();
    if (h.owner < 0 || h.owner >= game::kPlayerCount) return Refuse("prison: an owner past the bitset (the original throws)");
    if (mod::MarkHeroHired()) g.map.scenario.heroMayBeHiredBy[id] |= 1 << h.owner;  // SoD_SP: 0x4a3d14
    if (viaMemory) {
        memory.PutI32(slot, int32_t(id));
        const int64_t count = record + map::player_field::kHeroCount;
        memory.PutU8(count, uint8_t(*memory.U8(count) + 1));
    } else {
        p->heroes[size_t(p->heroCount)] = int32_t(id);
        ++p->heroCount;
    }
    prisoner.x = int16_t(PointX(point));
    prisoner.y = int16_t(PointY(point));
    prisoner.z = int16_t(PointZ(point));
    prisoner.flags = 0;
    prisoner.unk47 = 2;
    storePast();
    const game::HeroWorld hw = map::HeroWorldOf(g, w.own->rus);
    const std::optional<int32_t> mobility = game::CalcMaxMovement(prisoner, *w.own->tables, hw);
    if (!mobility) return Refuse("prison: getMobility");
    prisoner.movement = *mobility;
    prisoner.maxMovement = *mobility;
    storePast();
    cell->flags &= uint16_t(~cell_flag::kTrigger);
    cell->objectType = 0;
    if (ObscureCell(prisoner, *w.context->sw) != 0) return Refuse("prison: obscureCell");
    storePast();
    game::HeroLooks(prisoner);
    // drawing only: the fizzle's mouseManager::hidePointer GOG 0x50d540 and showPointer GOG 0x50d5b0 (the platform
    // draws the pointer over the finished frame)
    if (const int fizzled = FizzleCenter(1); fizzled != 0) return fizzled;
    // L1-10: the CMCRecruitHero map change (sendMapChange GOG 0x482390; its gate is the host's) and
    // updateHeroLocators(-1, 1, 1), for every player.
    if (w.own) SendRecruitHero(int32_t(id), point, *w.own);
    // host: screen - TAdventureMapWindow::updateHeroLocators GOG 0x4032e0 (kHeroLocators)
    Screen(VisitWorld::ScreenCall::kHeroLocators);
    return 0;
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
        // The spell: the cell's signed byte (bits 13..20), -128..127, used unchecked (BT-Q8-3).
        const int32_t spell = int32_t(cell->setup << 11) >> 24;
        // The message: advevent 106 and akSpellTraits[spell]'s name ("%s'%s'."), formatted for both players before
        // setPyramid (GOG 0x4a437b..0x4a4396); with 109 (no spellbook) or 108 (no Wisdom) after it, or the spell's
        // icon (9) for a human. Rows 70..80 are the creature abilities; a row past the table reads the exe's data
        // around it (game::SpellWord): a null name is sprintf's "(null)", a name in the exe's initialized data is
        // shown (the probe of BT-Q8-3 found the run-time strings there equal to the file's: literals the game never
        // writes), any other pointer (the heap, unmapped, .bss) refused.
        const std::vector<game::SpellInfo>& spells = *w.own->tables->spells;
        const bool inTable = spell >= 0 && size_t(spell) < spells.size();
        std::string name;
        if (inTable) {
            name = SpellName(spell);
        } else {
            const std::optional<int32_t> at = game::SpellWord(spells, spell, kSpellNameOffset);
            const res::ExeImage* exe = w.own->tables->exe;
            if (!at) return Refuse("pyramid: the name of a spell past the table");
            if (*at == 0) {
                name = "(null)";
            } else if (!exe || !exe->At(uint32_t(*at), 1)) {
                return Refuse("pyramid: the name of a spell past the table");
            } else {
                name = exe->CString(uint32_t(*at));
            }
        }
        char text[500];
        std::snprintf(text, sizeof text, "%s'%s'.", Event(106).c_str(), name.c_str());
        cell->setup = (cell->setup & 0xffe01ffeu) | uint32_t(spell & 0xff) << 13;  // setPyramid(0, spell)
        if (!game::WearsArtifact(h, kSpellbook, *w.own->tables))
            return human ? Message(std::string(text) + Event(109)) : 0;
        int32_t level = 0;
        if (inTable) {
            level = SpellLevel(spell);
        } else {
            const std::optional<int32_t> l = game::SpellWord(spells, spell, kSpellLevelOffset);
            if (!l) return Refuse("pyramid: the level of a spell past the table");
            level = *l;
        }
        if (level > int32_t(h.secSkill[kWisdom]) + 2) return human ? Message(std::string(text) + Event(108)) : 0;
        if (!AddSpellRaw(g, h, spell)) return Refuse("pyramid: addSpell past the hero records");
        return human ? Message(text, 9, spell) : 0;
    }
    if (human && MapMessage(0x4a3f65, Event(107), 0xd, 0, 0xd, 0) != 0) return kNotReproduced;
    if (!(h.flags & hero_flag::kPyramid)) {
        h.flags |= hero_flag::kPyramid;
        h.luckBonus = int8_t(h.luckBonus - 2);
    }
    return 0;
}

}  // namespace h3::adv::visit
