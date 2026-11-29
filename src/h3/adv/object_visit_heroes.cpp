// A hero meeting a hero and the towns (h3/adv/object_visit.h): advManager::doEventHero 0x4a2800 (ENG 0x4a2470) — the
// spells taught through Scholar (exchangeSpells, h3/game/hero_meeting.h) and aiFriendlyHeroMeeting
// (h3/adv/hero_meeting.h) between heroes of the local player's team, the town of a hero standing in its gate, else the
// battle (doCombat) — and advManager::townEvent 0x4aafd0 (ENG 0x4aacc0): an own town entered (aiEnterTown), an empty
// one captured, a defended one fought for (the garrison, the garrison hero or the visiting hero with the garrison
// merged into its army: armyGroup::mergeArmies 0x44b820), with heroLoses, claimTown, town::destroyExtraCapitol,
// town::giveSpells and the victory and loss checks. A human's town screen (town::view 0x5be210, ENG 0x5be610) is
// recorded as a window of type kTownScreen, then VisitWindows::TownScreen runs the human's session there. The swap window of a human (heroSwap), a
// battle with a human side (the combat screen) and a hero meeting itself (the original's armies alias) are refused.
#include "h3/adv/hero_meeting.h"
#include "h3/adv/object_visit_impl.h"
#include "h3/adv/pathfinder.h"
#include "h3/adv/new_week.h"
#include "h3/game/hero_meeting.h"
#include "h3/map/newmap_heroes.h"
#include "h3/town/town_rules.h"

namespace h3::adv::visit {

// doEventHero GOG 0x4a2800 (hero, cell, point, human): demobilizeCurrHero(0, 1); the other hero (the cell's data); one
// of the local player's team: the spells exchanged (a local human current player sees the message: recorded as a reward
// window), then a human's swap window (heroSwap) or aiFriendlyHeroMeeting; a hero in a town's gate: townEvent; else
// doCombat(point, hero, its army, the other's owner, no town, the other, its army, −1, finish the heroes).
int Visit::Hero() {
    if (DemobilizeCurrHero(*w.context, false, true) != 0) return Refuse("hero: demobilizeCurrHero");
    const int32_t id = int32_t(cell->setup);
    if (id < 0 || size_t(id) >= g.heroes.size()) return Refuse("hero: no hero on the cell");
    if (id == hero) return Refuse("hero: the hero meets itself");
    HeroState& other = g.heroes[size_t(id)];
    if (game::OnSameTeam(g, other.owner, w.localPlayer)) {
        const bool localHuman = game::IsLocalHuman(g, w.currentPlayer, *w.victory);
        const std::optional<game::ScholarMessage> m =
            game::ExchangeSpells(h, other, localHuman, *w.own->tables->spells, w.texts->general, *w.own->tables);
        if (!m) return Refuse("exchangeSpells");
        if (m->shown) {
            std::string text = m->text + '\x01';
            for (const auto& r : m->icons) text += std::to_string(r.first) + ":" + std::to_string(r.second) + ";";
            if (!DialogArgs(text, {kRewardsWindow, -1, -1, 0, 0, 0, 0, 0, 0, 0, 0})) return Refuse("exchangeSpells' window");
        }
        if (human) {
            if (!w.windows) return Refuse("heroSwap: no swap window");
            return w.windows->HeroSwap(hero, id) == 0 ? 0 : Refuse("heroSwap: the window");
        }
        if (!w.townVisit || !w.townVisit->creatures) return Refuse("hero: no town visit world");
        return AiFriendlyHeroMeeting(g, h, other, *w.townVisit->creatures, w.townVisit->equip, *w.own->tables) == 0
                   ? 0
                   : Refuse("aiFriendlyHeroMeeting");
    }
    if (TownIdAt(g, PointX(point), PointY(point), PointZ(point)) >= 0) return TownEvent();
    combat::AiArmy army;
    for (int k = 0; k < game::kArmySlotCount; ++k) {
        army.types[size_t(k)] = other.armyTypes[k];
        army.counts[size_t(k)] = other.armyCounts[k];
    }
    int winner = 0;
    return DoCombat(other.owner, -1, id, army, -1, winner);
}

// townEvent(cell, point, human): the town at the point and the current player's current hero (getCurrHero: the left
// side of what follows, not the visiting hero).
int Visit::TownEvent() {
    // not ported: advManager::updateRadar GOG 0x413790 — the minimap redraw (UI).
    const int32_t town = TownIdAt(g, PointX(point), PointY(point), PointZ(point));
    if (town < 0 || size_t(town) >= g.towns.size()) return Refuse("town: no town at the point");
    map::PlayerState* p = Current();
    if (!p) return Refuse("town: no current player");
    const int32_t current = p->currentHero;
    if (current < 0 || size_t(current) >= g.heroes.size()) return Refuse("town: no current hero");
    if (current == hero) return TownEventOf(town);
    Visit v{w, g, g.heroes[size_t(current)], current, cell, point, human};
    return v.TownEventOf(town);
}

// The town's visit by this (the current) hero: demobilizeCurrHero(0, 1). A town of the local player's team: for the
// local player's own the artifact-transport victory first (checkEndGame and done when won); a human's town screen
// (refused) or aiEnterTown. A town without creatures (town::getArmy: the garrison hero's army, else the garrison) whose
// visiting hero is none or this one: the garrison hero lost (heroLoses(hero, −1)), the town claimed for the local
// player, destroyExtraCapitol, the town-loss condition, checkEndGame (the game over: done), the artifact transport, the
// town entered. Else the battle: against a visiting hero (with a garrison hero too: that hero's battle alone, then
// checkLevel and checkEndGame, done; else the garrison merged into its army) or the garrison (hero); won: the garrison
// hero −1, the claim, destroyExtraCapitol, the town-loss condition (checkEndGame), the game over (done). Then the
// tail.
int Visit::TownEventOf(int32_t town) {
    game::TownState& t = g.towns[size_t(town)];
    const int32_t oldOwner = t.owner;
    if (DemobilizeCurrHero(*w.context, false, true) != 0) return Refuse("town: demobilizeCurrHero");
    const int32_t px = PointX(point), py = PointY(point), pz = PointZ(point);
    auto transport = [&]() -> std::optional<bool> {
        const int r = game::CheckForArtifactTransportWin(g, hero, px, py, pz, *w.victory);
        if (r == kNotReproduced) return std::nullopt;
        return r != 0;
    };
    auto enter = [&]() -> int {
        if (human) {
            game::EndGameDialog d;
            d.args = {kTownScreen, town, 0, 0, 0, 0, 0, 0, 0, 0, 0};
            if (w.dialogs) w.dialogs->push_back(d);
            if (w.windows && w.windows->TownScreen(town) != 0) return Refuse("the town screen");
            return TownTail(town);
        }
        if (w.enterTown) {
            if (w.enterTown(hero, town) != 0) return Refuse("aiEnterTown");
        } else {
            if (!w.townVisit) return Refuse("town: no town visit world");
            if (AiEnterTown(*w.townVisit, hero, town) != 0) return Refuse("aiEnterTown");
        }
        return TownTail(town);
    };
    auto endGame = [&]() { return game::CheckEndGame(g, 0, *w.victory) == 0 ? 0 : Refuse("checkEndGame"); };
    auto claim = [&]() -> int {
        if (ClaimTown(g, t.number, w.localPlayer, true, *w.own) != 0) return Refuse("claimTown");
        if (!w.newMap) return Refuse("town: no newMap context");
        const map::RandomObjectsContext objects = PlayObjectsContext(g, *w.newMap);
        if (town::DestroyExtraCapitol(g, town, &objects) != 0) return Refuse("destroyExtraCapitol");
        return 0;
    };
    if (game::OnSameTeam(g, t.owner, w.localPlayer)) {
        if (t.owner == w.localPlayer) {
            const std::optional<bool> won = transport();
            if (!won) return Refuse("checkForArtifactTransportWin");
            if (*won) return endGame();
        }
        return enter();
    }
    // town::getArmy: the garrison hero's army, else the garrison.
    const bool garrisonHero = t.garrisonHero >= 0;
    if (garrisonHero && size_t(t.garrisonHero) >= g.heroes.size()) return Refuse("town: a garrison hero past the heroes");
    int32_t* armyTypes = garrisonHero ? g.heroes[size_t(t.garrisonHero)].armyTypes : t.garrisonTypes;
    int32_t* armyCounts = garrisonHero ? g.heroes[size_t(t.garrisonHero)].armyCounts : t.garrisonCounts;
    bool creatures = false;  // armyGroup::hasCreatures: a slot with a type
    for (int k = 0; k < game::kArmySlotCount; ++k) creatures |= armyTypes[k] != -1;
    if (!creatures && (t.visitingHero < 0 || t.visitingHero == h.id)) {
        if (t.garrisonHero > -1) {
            if (HeroLosesInPlay(t.garrisonHero, -1) != 0) return Refuse("heroLoses");
            t.garrisonHero = -1;
        }
        if (claim() != 0) return kNotReproduced;
        game::CheckForDefeatedTownLoss(g, oldOwner, t);
        if (endGame() != 0) return kNotReproduced;
        if (w.victory->state->gameOver) return 0;
        const std::optional<bool> won = transport();
        if (!won) return Refuse("checkForArtifactTransportWin");
        if (*won) return endGame();
        return enter();
    }
    int32_t defender = -1;
    combat::AiArmy army;
    bool townArmy = true;
    if (t.visitingHero >= 0) {
        if (size_t(t.visitingHero) >= g.heroes.size()) return Refuse("town: a visiting hero past the heroes");
        defender = t.visitingHero;
        if (defender == hero) return Refuse("town: the hero defends against itself");
        HeroState& d = g.heroes[size_t(defender)];
        if (t.garrisonHero >= 0) {
            for (int k = 0; k < game::kArmySlotCount; ++k) {
                army.types[size_t(k)] = d.armyTypes[k];
                army.counts[size_t(k)] = d.armyCounts[k];
            }
            int winner = 0;
            if (DoCombat(d.owner, -1, defender, army, -1, winner) != 0) return kNotReproduced;
            if (CheckLevel() != 0) return kNotReproduced;
            return endGame();
        }
        if (!w.combat || !MergeArmies(d.armyTypes, d.armyCounts, armyTypes, armyCounts, *w.combat))
            return Refuse("town: mergeArmies");
        armyTypes = d.armyTypes;
        armyCounts = d.armyCounts;
        townArmy = false;
    } else if (t.garrisonHero >= 0) {
        defender = t.garrisonHero;
        if (defender == hero) return Refuse("town: the hero defends against itself");
    }
    for (int k = 0; k < game::kArmySlotCount; ++k) {
        army.types[size_t(k)] = armyTypes[k];
        army.counts[size_t(k)] = armyCounts[k];
    }
    int winner = 0;
    if (DoCombat(t.owner, town, defender, army, -1, winner, townArmy) != 0) return kNotReproduced;
    if (defender < 0) {  // our copy of the garrison back into the town
        for (int k = 0; k < game::kArmySlotCount; ++k) {
            t.garrisonTypes[k] = army.types[size_t(k)];
            t.garrisonCounts[k] = army.counts[size_t(k)];
        }
    }
    if (winner == 0) {
        t.garrisonHero = -1;
        if (claim() != 0) return kNotReproduced;
        if (game::CheckForDefeatedTownLoss(g, oldOwner, t) && endGame() != 0) return kNotReproduced;
        if (w.victory->state->gameOver) return 0;
    }
    return TownTail(town);
}

// The tail of townEvent: town::giveSpells(0) (the visiting, else the garrison hero), the current hero's checkLevel,
// the total-creatures and total-resources victories, checkEndGame.
int Visit::TownTail(int32_t town) {
    const game::TownState& t = g.towns[size_t(town)];
    map::TownWorld tw = PlayTownWorld(g, *w.own);
    tw.spells = w.own->tables->spells;
    map::HeroPlacement hp;
    hp.towns = &tw;
    hp.heroes = &g.heroes;
    hp.players = &g.players;
    hp.scenario = &g.map.scenario;
    hp.rus = w.own->rus;
    if (map::GiveTownSpells(t, -1, hp) != 0) return Refuse("town::giveSpells");
    if (CheckLevel() != 0) return kNotReproduced;
    if (game::CheckForTotalCreatures(g, *w.victory) == kNotReproduced) return Refuse("checkForTotalCreatures");
    if (game::CheckForTotalResources(g, *w.victory) == kNotReproduced) return Refuse("checkForTotalResources");
    return game::CheckEndGame(g, 0, *w.victory) == 0 ? 0 : Refuse("checkEndGame");
}

}  // namespace h3::adv::visit

