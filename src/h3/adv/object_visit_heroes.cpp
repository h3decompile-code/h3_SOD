// A hero meeting a hero and the towns (h3/adv/object_visit.h): advManager::doEventHero 0x4a2800 (ENG 0x4a2470) — the
// spells taught through Scholar (exchangeSpells, h3/game/hero_meeting.h) and aiFriendlyHeroMeeting
// (h3/adv/hero_meeting.h) between heroes of the local player's team, the town of a hero standing in its gate, else the
// battle (doCombat) — and advManager::townEvent 0x4aafd0 (ENG 0x4aacc0): an own town entered (aiEnterTown), an empty
// one captured, a defended one fought for (the garrison, the garrison hero or the visiting hero with the garrison
// merged into its army: armyGroup::mergeArmies 0x44b820), with heroLoses, claimTown, town::destroyExtraCapitol,
// town::giveSpells and the victory and loss checks. A human's town screen (town::view 0x5be210, ENG 0x5be610) is
// recorded as a window of type kTownScreen, then VisitWindows::TownScreen runs the human's session there. The swap window of a human (heroSwap), a
// battle with a human side (the combat screen) and a hero meeting itself (the original's armies alias) are refused.
#include <cstring>

#include "h3/adv/hero_meeting.h"
#include "h3/adv/object_visit_impl.h"
#include "h3/adv/pathfinder.h"
#include "h3/adv/new_week.h"
#include "h3/game/hero_meeting.h"
#include "h3/map/newmap.h"
#include "h3/map/newmap_heroes.h"
#include "h3/game/victory.h"
#include "h3/mod/sodsp_movement.h"
#include "h3/town/town_rules.h"
#include "h3/mod/sodsp_fusion.h"

namespace h3::adv {

bool TradeRequest(const map::NewMapGame& g, int32_t left, int32_t right, bool remoteOn, bool currentLocalHuman,
                  std::vector<uint8_t>& msg, int32_t& toWho) {
    if (left < 0 || right < 0 || size_t(left) >= g.heroes.size() || size_t(right) >= g.heroes.size()) return false;
    const game::HeroState& l = g.heroes[size_t(left)];
    const game::HeroState& r = g.heroes[size_t(right)];
    if (!remoteOn || !currentLocalHuman || !game::IsHuman(g, r.owner) || r.owner == l.owner) return false;
    constexpr int32_t kRsTradeRequest = 0x428;
    constexpr size_t kLeftAt = 0x14, kRightAt = kLeftAt + game::kHeroStateSize, kSize = kRightAt + game::kHeroStateSize;
    msg.assign(kSize, 0);
    const int32_t header[5] = {-1, 0, kRsTradeRequest, int32_t(kSize), 0};
    std::memcpy(msg.data(), header, sizeof header);
    game::HeroToBytes(l, msg.data() + kLeftAt);
    game::HeroToBytes(r, msg.data() + kRightAt);
    // The biographies' VC6 strings as hero::operator= leaves them: the length (+8) known, the allocator byte, the heap
    // pointer and the capacity the sender's (zero here).
    constexpr size_t kBiographyLengthAt = game::kHeroBiographyOffset + 8;
    for (const auto& [h, at] : {std::pair<const game::HeroState*, size_t>{&l, kLeftAt}, {&r, kRightAt}}) {
        const uint32_t length = uint32_t(h->biography.size());
        std::memcpy(msg.data() + at + kBiographyLengthAt, &length, sizeof length);
    }
    toWho = r.owner;
    return true;
}

}  // namespace h3::adv

namespace h3::adv::visit {

// doEventHero GOG 0x4a2800 (hero, cell, point, human): demobilizeCurrHero(0, 1); the other hero (the cell's data); one
// of the local player's team: the spells exchanged (a local human current player sees the message: recorded as a reward
// window), then a human's swap window (heroSwap) or aiFriendlyHeroMeeting; a hero in a town's gate: townEvent; else
// doCombat(point, hero, its army, the other's owner, no town, the other, its army, −1, finish the heroes).
// SoD_SP's HiHook on doEventHero (0x4a2470, handler 0x10004ae0): the other hero (getHero of the cell's data: -1 none)
// is noted before when it belongs to the visitor's owner; after the original, in a human's visit, its maximum
// movement is getMobility() again (mod::RefreshMaxMovement).
int Visit::Hero() {
    const int32_t id = int32_t(cell->setup);
    const bool same = mod::SodSpLoaded() && id != -1 && size_t(id) < g.heroes.size() && g.heroes[size_t(id)].owner == h.owner;
    if (mod::SodSpLoaded() && id != -1 && (id < 0 || size_t(id) >= g.heroes.size()))
        return Refuse("hero: SoD_SP's getHero past the heroes");
    const int r = HeroMeet();
    if (r != 0 || !human || !same) return r;
    const game::HeroWorld hw = map::HeroWorldOf(g, w.own->rus);
    if (!mod::RefreshMaxMovement(g.heroes[size_t(id)], -1, *w.own->tables, hw)) return Refuse("hero: getMobility");
    return 0;
}

int Visit::HeroMeet() {
    if (DemobilizeCurrHero(*w.context, false, true) != 0) return Refuse("hero: demobilizeCurrHero");
    const int32_t id = int32_t(cell->setup);
    if (id < 0 || size_t(id) >= g.heroes.size()) return Refuse("hero: no hero on the cell");
    // A hero meeting itself (two heroes' records on one cell, or the cell naming the visitor): only the human branch
    // with SoD_SP's HeroFusion is reproduced (its exchangeSpells with itself changes nothing).
    const bool self = id == hero;
    if (self && !mod::HeroFusionSp()) return Refuse("hero: the hero meets itself");
    HeroState& other = g.heroes[size_t(id)];
    if (self && (!human || !game::OnSameTeam(g, other.owner, w.localPlayer))) return Refuse("hero: the hero meets itself");
    // The walk hid the pointer: shown again before the swap window (or the battle).
    // host: Screen - mouseManager::setPointer GOG 0x50cca0 and showPointer GOG 0x50d5b0
    if (human || game::BelongsToHuman(g, other)) Screen(VisitWorld::ScreenCall::kAdventurePointer);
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
            // SoD_SP's HeroFusion (HiHook on the heroSwap call 0x4a251a, handler 0x1001ba90): in single player a hero
            // does not trade with itself.
            if (self) {
                mod::NoteChange("HeroFusion: heroSwap with itself");
                return 0;
            }
            if (!w.windows) return Refuse("heroSwap: no swap window");
            std::vector<uint8_t> trade;
            int32_t toWho = -1;
            if (TradeRequest(g, hero, id, w.netBattle != nullptr, localHuman, trade, toWho) && w.netBattle->sendTradeRequest)
                w.netBattle->sendTradeRequest(trade, toWho);
            // host: HeroSwap — advManager::heroSwap GOG 0x4aadf0 (the swap window; its CTradeRequestMsg is sent above)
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
    // ui only: TAdventureMapWindow::updateTownLocators GOG 0x403420 (the locators redrawn after the town screen)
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
        if (ClaimTown(g, t.number, w.localPlayer, false, true, *w.own) != 0) return Refuse("claimTown");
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
    // Inlined here: town::getArmy GOG 0x5c1460 (the garrison hero's army, else the garrison).
    int32_t* armyTypes = garrisonHero ? g.heroes[size_t(t.garrisonHero)].armyTypes : t.garrisonTypes;
    int32_t* armyCounts = garrisonHero ? g.heroes[size_t(t.garrisonHero)].armyCounts : t.garrisonCounts;
    bool creatures = false;  // Inlined here: armyGroup::hasCreatures GOG 0x4496a0 (a slot with a type)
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
    if (defender < 0) rightPlace = {t.garrisonTypes, t.garrisonCounts};
    const int fought = DoCombat(t.owner, town, defender, army, -1, winner, townArmy);
    rightPlace = {};
    if (fought != 0) return kNotReproduced;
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

