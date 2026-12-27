#include "h3/play/ai_turn.h"

#include "h3/map/overlaid_player.h"

#include "h3/play/turn_worlds.h"
#include "h3/av/game_sound.h"

#include <cstdio>
#include <cstring>

#include "h3/adv/hd_map_repair.h"
#include "h3/adv/hero_magic.h"
#include "h3/adv/puzzle.h"
#include "h3/game/victory.h"
#include "h3/map/newmap_gates_grail.h"
#include "h3/map/newmap_tail.h"
#include "h3/map/newmap.h"
#include "h3/mod/sodsp_movement.h"
#include "h3/adv/new_week.h"
#include "h3/adv/ownership.h"
#include "h3/combat/ai_spell_value.h"

namespace h3::play {

using map::MapCell;
using map::NewMapGame;

namespace {

// g_oneUseEvents (0x693718, ENG 0x693768) as the startup leaves it: the type_AI_initializer marks the indices 0..36
// (one per entry of its list of one-use object types), not the types.
std::array<uint8_t, 232> OneUseEvents() {
    std::array<uint8_t, 232> a{};
    for (int i = 0; i < 37; ++i) a[size_t(i)] = 1;
    return a;
}

// playerData +0xe1: the player plays on this machine (the save's record; the model does not own it).
uint8_t IsLocal(const GameState& st, int32_t p) { return st.rest.players[size_t(p)].raw[0xe1]; }

// mapInfo (game+0x1f86c) offsets of the victory and loss conditions and the teams.
constexpr size_t kTeams = 0x0d, kVictoryType = 0x30, kVictoryForComputer = 0x32, kVictoryArtifact = 0x34,
                 kVictoryHero = 0x64, kLossType = 0x7c, kLossHero = 0x98;

}  // namespace

AiSession::AiSession()
    : attackComputerBonus(combat::kAttackComputerBonus), attackHumanBonus(combat::kAttackHumanBonus),
      oneUse(OneUseEvents()) {
    for (int k = 0; k < 8; ++k) ai[size_t(k)].team = int16_t(k);
    adv.cursorType = 8;
    adv.radarOrigin = adv::MakePoint(0, 0, 0);
}


namespace {

int32_t CellIndex(const NewMapGame& g, const MapCell* c) {
    return c ? int32_t(c - g.map.map.body.cells.data()) : -1;
}

}  // namespace

AiTurn::AiTurn(GameState& st, const AiData& d, AiSession& session, AiTurnHooks& hooks, int32_t p)
    : st_(st), data_(d), session_(session), hooks_(hooks), player_(p), w_(std::make_unique<Worlds>()) {
    NewMapGame& game = st.game;
    Worlds& w = *w_;
    st.currentPlayer = p;
    game.newMapFlag = false;

    // aiGetValueOfArtifact's world.
    w.av.c.field = &session.field;
    w.av.c.tables = d.tables;
    w.av.c.creatures = d.stats;
    w.av.c.spells = d.tables->spells;
    w.av.c.constants = d.constants;
    w.av.c.attack = d.attack;
    w.av.c.mapKind = game.mapKind;
    w.av.towns = &w.towns;
    w.av.effects = d.effects;
    w.av.heroes = &game.heroes;
    w.artifactHeroWorld = map::HeroWorldOf(game, false);
    w.av.heroWorld = &w.artifactHeroWorld;
    w.towns.masks = d.masks;
    w.towns.mapKind = game.mapKind;
    for (const game::TownState& t : game.towns) {
        combat::TownBuildings b;
        b.type = t.type;
        std::memcpy(b.built, &t.built, 8);
        std::memcpy(b.built2, &t.builtIncluded, 8);
        w.towns.towns.push_back(b);
        adv::AiTownPlace q;
        q.x = uint8_t(t.x);
        q.y = uint8_t(t.y);
        q.z = uint8_t(t.z);
        q.garrisonHero = t.garrisonHero;
        for (int k = 0; k < 7; ++k) {
            q.types[size_t(k)] = t.garrisonTypes[k];
            q.counts[size_t(k)] = t.garrisonCounts[k];
        }
        w.av.places.push_back(q);
    }
    w.av.victoryType = int8_t(game.map.header.U8(kVictoryType));
    w.av.victoryArtifact = game.map.header.I32(kVictoryArtifact);

    // The turn's worlds.
    w.gw.creatures = d.creatures;
    w.gw.townConstants = d.townConstants;
    w.gw.tables = d.tables;
    w.gw.game = model::GameOf(game);
    w.gw.body = &game.map.map.body;
    w.tc.ai = &session.ai;
    w.tc.world.game = &game;
    w.tc.world.townConstants = d.townConstants;
    w.tc.world.costs = d.costs;
    w.tc.world.creatures = d.creatures;
    w.tc.world.growth = &w.gw;
    w.tc.localPlayer = p;
    w.tc.turnTimerOn = [&hooks] { return hooks.turnTimerOn && hooks.turnTimerOn(); };
    w.tc.giftDialog = [&st, &hooks, &d](int32_t to, int32_t team, const std::vector<std::pair<int32_t, int32_t>>& list,
                                        bool request, int32_t timeout) {
        // For a human recipient who plays here: GENERAL_TEXT_AI_GIFT_RECEIVED_FORMAT (359) with g_colors[team], or the
        // request: 360 with the colour and the one resource's name, 361 with the colour for several.
        if (!st.game.players[size_t(to)].human || !IsLocal(st, to) || !hooks.extendedDialog) return;
        const size_t line = !request ? 359 : list.size() == 1 ? 360 : 361;
        const std::string& f = d.general && d.general->size() > line ? (*d.general)[line] : std::string();
        const char* colour = team >= 0 && team < 8 ? d.colors[size_t(team)].c_str() : "";
        const char* resource = list.empty() ? "" : d.resourceNames[size_t(list[0].first)].c_str();
        char buf[2048];
        std::snprintf(buf, sizeof buf, f.c_str(), colour, resource);
        hooks.extendedDialog(buf, list, timeout);
    };
    // makeGift to a remote human (AI-F05): the session's transmitRemoteData, as the victory checks' messages.
    w.tc.remoteOn = d.remoteOn;
    w.tc.transmit = d.victoryNet.transmit;
    w.tc.isLocalHuman = [&st](int32_t q) { return IsLocal(st, q) != 0; };
    w.tc.resourceWarning = [&hooks, &d](const std::vector<std::pair<int32_t, int32_t>>& negative) {
        // endTurn's warning: the exe's format (GOG 0x660838) per resource below 0, shown with normalDialog (OK).
        game::EndGameDialog e;
        for (const auto& [resource, amount] : negative) {
            char line[256];
            std::snprintf(line, sizeof line, "Warning!  AI player has %i %s.\n", int(amount),
                          d.resourceNames[size_t(resource)].c_str());
            e.text += line;
        }
        e.args = {1, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0};
        if (hooks.dialogs) hooks.dialogs->push_back(e);
        if (hooks.answer) hooks.answer(e);
    };
    const combat::CombatContext& cc = w.av.c;
    // The level world (Dungeon's academy gives experience; the school values of the spells).
    w.levelHeroWorld = map::HeroWorldOf(game, false);
    game::HeroLevelWorld& lev = w.lev;
    lev.tables = d.tables;
    lev.constants = d.levels;
    lev.world = &w.levelHeroWorld;
    lev.bannedSkills = game.map.scenario.bannedSkills.data();
    lev.maxHeroLevel = game.map.header.U8(0x0b);
    lev.terrain[0] = game.terrain.rough[0];
    lev.terrain[1] = game.terrain.rough[1];
    lev.terrain[2] = game.terrain.rough[2];
    lev.terrain[3] = game.terrain.water;
    lev.rng = &game.rng;
    lev.lastSeed = game.lastSeed;
    lev.inSetup = 0;
    if (hooks.levelUp) lev.levelUpWindow = hooks.levelUp;
    if (hooks.experienceLimit) lev.limitWindow = hooks.experienceLimit;
    for (int q = 0; q < 8; ++q) {
        lev.localHuman[size_t(q)] = uint8_t(game.players[size_t(q)].human && IsLocal(st, q));
        lev.goldValue[size_t(q)] = session.ai[size_t(q)].resourceValue[6];
    }
    w.under.resize(game.heroes.size());
    for (size_t i = 0; i < w.under.size(); ++i)
        w.under[i] = {game.heroes[i].isVisible, game.heroes[i].objectTypeUnder, game.heroes[i].objectBelowFlag};
    lev.schoolValue = [&w, &game, &cc](const game::HeroState& hh, int skill) -> std::optional<int32_t> {
        const std::optional<int32_t> t = adv::SpecialSpellTerrain(hh, game.map.map.body, game.map.map.objects, w.under);
        if (!t) return std::nullopt;
        return combat::SchoolValue(hh, skill, *t, cc);
    };
    w.oc.tables = d.tables;
    w.oc.townConstants = d.townConstants;
    w.look = std::make_unique<game::HeroLook>(adv::LookInPlay(game, w.oc, d.levels));
    w.oc.localPlayer = p;
    // getLocalPlayerGamePos from the victory context's g_mpNetProtocol and g_localGamePos (the caller sets them): during
    // a computer's turn the local player is not the current one, so the assembly question is not asked of the computer.
    w.oc.localGamePos = [&game, &w] { return game::LocalPlayerGamePos(game, w.vc); };
    w.oc.activePlayer = true;
    w.oc.checkEndGame = [&hooks] { return hooks.checkEndGame ? hooks.checkEndGame() : 0; };
    w.buy.own = &w.oc;
    w.buy.costs = d.costs;
    w.buy.combat = &cc;
    w.buy.level = &lev;
    w.buy.stablesBonus = d.tables->movement->bonus[4];
    w.buy.tradeResources = [&w](int32_t owner, const int32_t cost[7]) {
        return adv::TradeResources(w.tc, owner, cost, 1);
    };
    w.tc.buy = &w.buy;
    w.cw.c = &cc;
    w.cw.towns = &w.towns;
    w.cw.movement = cc.tables->movement;
    w.cw.mapKind = game.mapKind;
    w.cw.resourceValues = &w.values;
    w.cw.tradeResources = [&w](int32_t owner, const int32_t cost[7], int32_t number) {
        return adv::TradeResources(w.tc, owner, cost, number);
    };
    for (int k = 0; k < 8; ++k) w.values[size_t(k)] = game.players[size_t(k)].aiResourceValue;

    // aiValueOfEvent's world and the search's valuations.
    map::MapBody& body = game.map.map.body;
    map::MapObjects& objects = game.map.map.objects;
    w.av.magicTerrain = [&body, &objects, &game](const game::HeroState& hh) {
        std::vector<adv::HeroUnder> under(game.heroes.size());
        for (size_t i = 0; i < under.size(); ++i)
            under[i] = {game.heroes[i].isVisible, game.heroes[i].objectTypeUnder, game.heroes[i].objectBelowFlag};
        return adv::SpecialSpellTerrain(hh, body, objects, under);
    };
    // OORR-Q7-10: an ownerless hero's playerData over the game object (aiGetValueOfArtifact's unchecked record).
    w.av.overlaidPlayerByte = [&game](int32_t p, uint32_t off) { return map::OverlaidPlayer(game, p).U8(off); };
    adv::AiEventWorld& ew = w.ew;
    ew.visits = &game.visits;
    ew.body = &body;
    ew.objects = &objects;
    ew.lists = &game.lists;
    ew.header = &game.map.header;
    ew.mapWidth = game.map.scenario.mapWidth;
    ew.mapHeight = game.map.scenario.mapHeight;
    ew.heroes = &game.heroes;
    ew.towns = &game.towns;
    for (int q = 0; q < 8; ++q) {
        ew.players[size_t(q)].turnValueOfAvgArtifact = game.players[size_t(q)].aiTurnValueOfAvgArtifact;
        ew.teams[size_t(q)] = int8_t(game.map.header.U8(kTeams + size_t(q)));
    }
    ew.grailPresent = game.grail.present;
    ew.grailX = game.grail.x;
    ew.grailY = game.grail.y;
    ew.grailZ = game.grail.z;
    ew.day = game.date.day;
    ew.date = {game.date.day, game.date.week, game.date.month};
    ew.questStates = &w.questStates;
    ew.creatureInfos = d.creatures;
    ew.stablesBonus = d.tables->movement->bonus[4];
    ew.difficulty = game.difficulty;
    ew.mapKind = game.mapKind;
    ew.inCampaign = uint8_t(game.campaign);
    ew.bigCampaignIndex = game.bigCampaignIndex;
    ew.localPlayer = p;
    ew.currentPlayer = p;
    ew.playerBit = map::PlayerBit(p);
    ew.artifacts = &w.av;
    combat::AiCombatWorld& ecw = w.ecw;
    ecw.victoryType = int8_t(game.map.header.U8(kVictoryType));
    ecw.victoryForComputer = int8_t(game.map.header.U8(kVictoryForComputer));
    ecw.victoryHeroId = game.map.header.I32(kVictoryHero);
    ecw.lossType = int8_t(game.map.header.U8(kLossType));
    ecw.lossHeroId = game.map.header.I32(kLossHero);
    for (int q = 0; q < 8; ++q) {
        ecw.teams[size_t(q)] = int8_t(game.map.header.U8(kTeams + size_t(q)));
        ecw.isHuman[size_t(q)] = game.players[size_t(q)].human;
    }
    ecw.localPlayer = p;
    ecw.difficulty = game.difficulty;
    ecw.heroGoldCost = d.heroGoldCost;
    ecw.levels = d.levels;
    ecw.towns = &w.towns;
    ecw.attackComputerBonus = session.attackComputerBonus;
    ecw.attackHumanBonus = session.attackHumanBonus;
    ew.combat = &ecw;
    ew.levels = d.levels;
    ew.level = &lev;
    w.egw = w.gw;
    ew.growth = &w.egw;
    w.searchAi.valueOfEvent = [&w](const game::HeroState& hh, uint32_t pos) -> std::optional<int32_t> {
        int32_t cost = 0;
        return adv::AiValueOfEvent(hh, pos, cost, w.ew);
    };
    w.searchAi.valueOfArtifact = [&w](int32_t art, int32_t player) {
        return adv::AiValueOfArtifactForPlayer({art, -1}, player, w.av);
    };
    w.searchAi.playerId = p;
    w.searchAi.date = ew.date;
    w.searchAi.questGuards = &objects.questGuards;
    w.searchAi.quests = &objects.quests;
    w.searchAi.questStates = &w.questStates;
    w.searchAi.costs = d.costs;
    w.searchAi.townConstants = d.townConstants;
    w.searchAi.inTutorial = uint8_t(game.tutorial);

    // The destinations' search world.
    w.hw = map::HeroWorldOf(game, false);
    w.sw = adv::PlaySearchWorld(game, *d.newMap->objectTypes, *d.tables, w.hw, game.visits.keymasters,
                                map::PlayerBit(p), p);
    w.sw.ai = &w.searchAi;
    w.dw.game = &game;
    w.dw.sw = &w.sw;
    w.dw.events = &w.ew;
    w.dw.artifacts = &w.av;
    w.dw.tables = d.tables;
    w.dw.heroWorld = &w.hw;
    w.dw.oneUseEvents = &session.oneUse;
    if (!session.search.allocated) adv::InitSearch(session.search, w.sw);

    // startTurn's and endTurn's checks.
    w.checkHeroWorld = map::HeroWorldOf(game, false);
    w.keymasters = game.visits.keymasters;
    w.csw = adv::PlaySearchWorld(game, *d.newMap->objectTypes, *d.tables, w.checkHeroWorld, w.keymasters,
                                 map::PlayerBit(p), p);
    // The checks' searches (type 3: the enemy heroes) price a shipyard's boat with aiGetShipCost GOG 0x431160 too, which
    // reads g_aiPlayers (the shipyards) and the building costs (a test save refused here without them).
    w.csw.ai = &w.searchAi;
    adv::InitSearch(w.checkSearch, w.csw);
    w.townChecks.search = &w.checkSearch;
    w.townChecks.sw = &w.csw;
    w.townChecks.tables = d.tables;
    w.townChecks.heroWorld = &w.checkHeroWorld;
    w.townChecks.combat = &cc;
    w.pw.tables = d.puzzles;
    w.removed = std::bitset<48>(game.visits.puzzleRemoved);
    w.pw.removed = &w.removed;
    w.pw.lastSeed = &lev.lastSeed;
    for (size_t k = 0; k < 48; ++k) w.pw.obeliskVisits[k] = int8_t(game.visits.obelisks[k]);
    for (size_t q = 0; q < 8; ++q) w.pw.extraPieces[q] = game.visits.players[q].extraPieces;
    w.stw.turn = &w.tc;
    w.stw.creatures = &w.cw;
    w.stw.checks = &w.townChecks;
    w.stw.tables = d.tables;
    w.stw.puzzle = &w.pw;
    w.objects = adv::PlayObjectsContext(game, *d.newMap);
    w.buy.objects = &w.objects;
    w.hire.dest = &w.dw;
    w.hire.creatures = &w.cw;
    w.hire.buy = &w.buy;
    w.hire.heroGoldCost = d.heroGoldCost;
    if (d.hireLimits) w.hire.limitsData = *d.hireLimits;
    w.hire.attackComputerBonus = &session.attackComputerBonus;
    w.hire.attackHumanBonus = &session.attackHumanBonus;
    w.hire.resourceMode = d.newMap->load.map.objects.objects.resourceMode;
    w.hire.playerAddress = d.gameAddress + 0x20ad0 + 0x168 * uint32_t(p);
    w.hire.playersChanged = [this] { Refresh(); };
    w.etw.turn = &w.tc;
    w.etw.creatures = &w.cw;
    w.etw.checks = &w.townChecks;
    w.etw.tables = d.tables;
    w.etw.hire = &w.hire;
    w.vars.artifacts = &w.av;
    w.vars.combat = &w.ecw;
    w.vars.heroes = &game.heroes;

    // The adventure manager's side of the moves (the hero context, the step, doAIEvent, teleportTo, castSpell).
    adv::HeroContextWorld& hc = w.hc;
    hc.game = &game;
    hc.sw = &w.sw;
    hc.search = &session.search;
    hc.adv = &session.adv;
    w.sw.advFlags = &session.adv.seeding;  // searchArray::seedPosition writes the advManager's flags
    hc.currentPlayer = p;
    hc.localPlayer = p;
    hc.visibilityBit = session.visibilityBit;
    hc.remoteOn = d.remoteOn ? 1 : 0;
    w.step.remoteOn = d.remoteOn;  // moveHero's network arms (a remote move: the remote-turn world's)  // setHeroContext's network arm (g_followPlayerMode and g_goSolo are 0 here)
    for (int q = 0; q < 8; ++q) hc.isLocal[size_t(q)] = IsLocal(st, q);
    hc.maxMovementAgain = [&w, tables = d.tables](map::NewMapGame& g, int32_t hero) {
        const game::HeroWorld hw = map::HeroWorldOf(g, w.vw.own ? w.vw.own->rus : false);
        return mod::RefreshMaxMovement(g.heroes[size_t(hero)], -1, *tables, hw);
    };
    w.host.demobilize = [&hc](bool waiting, bool draw) { return adv::DemobilizeCurrHero(hc, waiting, draw); };
    w.host.setHeroContext = [&hc](int id, int inMove, bool waiting, bool draw) {
        return adv::SetHeroContext(hc, id, inMove, waiting, draw);
    };
    w.host.mobilize = [&hc](int inMove, bool waiting, bool draw) {
        return adv::MobilizeCurrHero(hc, inMove, waiting, draw);
    };
    // The computer's dig: the stands' hook, else the port (AiTurn::ProcessSearch).
    w.host.processSearch = [this, &hooks](int32_t x, int32_t y, int32_t z) {
        if (hooks.processSearch) return hooks.processSearch(x, y, z);
        SearchHooks sh;
        sh.localPlayer = w_->vc.mpProtocol == 3 ? st_.currentPlayer : w_->vc.localGamePos;
        const int v = ProcessSearch(x, y, z, sh);
        if (v != 0 && !failed_) failed_ = sh.failed ? sh.failed : "processSearch";
        return v;
    };
    w.events.game = &game;
    w.events.currentPlayer = p;
    w.host.doAiEvent = [&w](MapCell* cell, int hero, uint32_t point) { return adv::DoAiEvent(w.events, cell, hero, point); };
    w.spells.context = &hc;
    w.host.teleportTo = [&w](int hero, uint32_t point, int, int remote, int draw, int replay) {
        return adv::TeleportTo(w.spells, hero, point, remote != 0, draw != 0, replay != 0);
    };
    w.host.castSpell = [&w](int32_t spell) { return adv::CastSpell(w.spells, spell); };
    w.host.stopCursor = [&hc](bool standEnd) {
        adv::StopCursor(hc, standEnd);
        return 0;
    };
    w.step.context = &hc;
    w.step.computerStepped = [&hooks](int32_t hero) {
        if (hooks.onHeroStep) hooks.onHeroStep(hero);
    };
    if (hooks.animateMove)
        w.step.animateMove = [&hooks](int32_t direction, int32_t dx, int32_t dy) { hooks.animateMove(direction, dx, dy); };
    if (hooks.completeDraw) hc.completeDraw = [&hooks] { hooks.completeDraw(); };
    if (hooks.elevationImage)
        hc.elevationImage = [&hooks](int32_t level, bool redraw) { hooks.elevationImage(level, redraw); };
    if (hooks.terrainMusic) hc.terrainMusic = [&hooks](int32_t terrain) { hooks.terrainMusic(terrain); };
    if (hooks.forceMouseMove) hc.forceMouseMove = [&hooks] { hooks.forceMouseMove(); };
    if (hooks.teleportShown) hc.teleportShown = [&hooks] { hooks.teleportShown(); };
    if (hooks.teleportStart) hc.teleportStart = [&hooks] { hooks.teleportStart(); };
    if (hooks.animateBottomView) w.dw.animateBottomView = [&hooks] { hooks.animateBottomView(); };
    if (hooks.fizzleDraw) hc.fizzleDraw = [&hooks] { hooks.fizzleDraw(); };
    if (hooks.areaFizzle) hc.areaFizzle = [&hooks](const adv::HeroContextWorld::FizzleArea& f) { hooks.areaFizzle(f); };
    // host: radarUpdated — advManager::updateRadar GOG 0x413790 (endMoveHero's and a remote move's; L1-05)
    if (hooks.radarUpdated) w.step.radarUpdated = [&hooks] { hooks.radarUpdated(); };
    if (hooks.noDialogMenus) w.step.noDialogMenus = [&hooks](int32_t on) { hooks.noDialogMenus(on); };
    if (hooks.heroContextShown)
        hc.heroContextShown = [&hooks](int32_t hero, bool routeShown) { hooks.heroContextShown(hero, routeShown); };
    if (hooks.contextScreen)
        hc.contextScreen = [&hooks](int32_t hero, const adv::HeroContextWorld::ContextScreen& s) {
            hooks.contextScreen(hero, s);
        };
    if (hooks.walkSampleStart)
        hc.walkSampleStart = [&hooks](int32_t set, bool stopOld) { hooks.walkSampleStart(set, stopOld); };
    if (hooks.walkSampleStop) hc.walkSampleStop = [&hooks] { hooks.walkSampleStop(); };
    if (hooks.environmentOrigin) {
        hc.environmentOrigin = [&hooks](uint32_t center, int32_t reset) { hooks.environmentOrigin(center, reset); };
        // moveHero's setEnvironmentOrigin(getMapCenter(), 0) after each step (nothing without m_playSounds: a
        // computer's turn is silent, except the first turn of a hot-seat save loaded on it - ADV-F43).
        w.step.environmentOrigin = [&hooks](uint32_t center, int32_t reset) { hooks.environmentOrigin(center, reset); };
    }
    if (hooks.townContextShown)
        hc.townContextShown = [&hooks](int32_t slot, bool update) { hooks.townContextShown(slot, update); };
    w.step.eventBoat = [&w](int32_t hero, MapCell* cell) { return adv::DoEventBoat(w.vw, hero, cell); };
    w.step.mapEvent = [&hooks, &w](int32_t hero, MapCell* cell, uint32_t point, bool human) {
        if (!hooks.mapEvent && hooks.portedMapEvent) return adv::MapEvent(w.vw, hero, cell, point, human);
        return hooks.mapEvent ? hooks.mapEvent(hero, cell, point, human) : map::kNotReproduced;
    };
    w.host.moveHero = [&w](int32_t dir, bool standEnd, uint32_t& trigger, int32_t& noMove, bool computer,
                           int32_t& fought, MapCell*& eventCell) {
        return adv::AdvMoveHero(w.step, dir, standEnd, trigger, noMove, computer, fought, false, eventCell);
    };
    adv::MoveWorld& mw = w.mw;
    mw.dest = &w.dw;
    mw.search = &session.search;
    mw.host = &w.host;
    mw.ai = &session.ai;
    mw.buy = &w.buy;
    // aiEnterTown's world (the visit's demobilizeCurrHero(0, 0)).
    w.townVisit.game = &game;
    w.townVisit.buy = &w.buy;
    w.townVisit.equip.game = &game;
    w.townVisit.equip.artifacts = &w.av;
    w.townVisit.equip.heroWorld = &w.hw;
    w.townVisit.creatures = &w.cw;
    w.townVisit.ai = &session.ai;
    w.townVisit.level = &lev;
    w.townVisit.currentPlayer = p;
    w.townVisit.demobilize = [&w] { return w.host.demobilize(false, false); };
    w.townVisit.playersChanged = [this] { Refresh(); };
    w.townVisit.checkArtifactWin = [&game, &w] { return game::CheckForArtifactWin(game, w.vc); };
    w.townVisit.askAssembly = [&hooks, &d](int32_t combination) {
        // hero::giveArtifact's normalDialog(genrltxt 733 with the combination's name, 2, -1, -1, 8, artifact, ...).
        game::EndGameDialog e;
        const std::string& f = d.texts && d.texts->general.size() > 733 ? d.texts->general[733] : std::string();
        const std::vector<game::ArtifactInfo>& arts = *d.tables->artifacts;
        const std::string name = combination >= 0 && size_t(combination) < arts.size() ? arts[size_t(combination)].name : "";
        char buf[2048];
        std::snprintf(buf, sizeof buf, f.c_str(), name.c_str());
        e.text = buf;
        e.args = {2, -1, -1, 8, combination, -1, 0, -1, 0, -1, 0};
        if (hooks.dialogs) hooks.dialogs->push_back(e);
        return hooks.answer && hooks.answer(e) == adv::kDialogAccept;
    };
    mw.visit = &w.townVisit;
    hc.aiHeroMoveActive = &mw.aiHeroMoveActive;
    w.spells.own = &w.oc;
    w.spells.levels = d.levels;
    w.events.own = &w.oc;
    w.events.level = &lev;
    mw.context = &hc;
    mw.endedByCheck = &w.es.gameOver;  // moveAllHeroes and moveHero (GOG 0x525e80, 0x5261f0) read g_gameOver
    mw.pointerVisible = hooks.pointerVisible;
    mw.hidePointer = hooks.hidePointer;
    mw.showPointer = hooks.showPointer;
    mw.turnEndPointer = hooks.turnEndPointer;
    w.step.own = &w.oc;
    w.oc.adv = &session.adv;
    // hero::deallocate's mobilizeCurrHero(0, 0, 1) and hideRoute(0, 0, 0) with gameLoaded: every turn's (doNewTurn's
    // checkEndGame -> playerDead of a human with heroes left, OORR-Q7-6a; HumanTurn sets the same for its own world).
    w.oc.mobilize = [&hc] {
        if (adv::MobilizeCurrHero(hc, 0, false, true) != 0) return int(map::kNotReproduced);
        return adv::HideRoute(hc, false, false, false);
    };
    w.oc.heroLost = [&hooks] {
        if (hooks.heroLostShown) hooks.heroLostShown();
    };
    w.oc.heroLosing = [&hooks] {
        if (hooks.heroLosingShown) hooks.heroLosingShown();
    };
    w.oc.fizzleDraw = [&hooks] {
        if (hooks.fizzleDraw) hooks.fizzleDraw();
    };
    w.oc.townLost = [&hooks] {
        if (hooks.townLostShown) hooks.townLostShown();
    };
    w.oc.heroDeallocated = [&hooks] {
        if (hooks.heroDeallocatedShown) hooks.heroDeallocatedShown();
    };
    w.step.levels = d.levels;
    w.csw.advFlags = &session.adv.seeding;
    mw.playersChanged = [this] { Refresh(); };
    mw.goSolo = 0;
    w.step.goSolo = 0;
    mw.hourGlass = session.hourGlass;
    mw.aiHeroMoveActive = session.moveActive;

    // The visits' world.
    for (int q = 0; q < 8; ++q) {
        w.es.deathCountDown[size_t(q)] = int8_t(st.rest.players[size_t(q)].raw[0x3d]);
        w.es.isLocal[size_t(q)] = IsLocal(st, q);
    }
    w.es.soloPos = 0;
    w.acw.heroGoldCost = d.heroGoldCost;
    w.acw.levels = d.levels;
    w.acw.towns = &w.towns;
    w.vc.own = &w.oc;
    w.vc.state = &w.es;
    w.vc.general = d.general;
    // getPlayerName's defaults (g_colors and the exe's "Player"): the turn's own checkEndGame messages and the replay's
    // player-death dialog name the players; next_player.cpp and human_turn.cpp set the same from their data.
    w.vc.playerColors = d.colors;
    w.vc.emptyPlayerName = "Player";
    w.vc.adventureControl = d.adventureControl;
    w.vc.remoteOn = d.remoteOn;
    w.vc.net = d.victoryNet;
    // The checks of a computer's turn and of nextPlayer / doNewTurn show their messages too (a hero of the loss condition
    // lost to a computer, a player vanquished, the last day): displayLCWinLoss GOG 0x4f2960 and the others call normalDialog
    // whatever turn it is.
    w.vc.dialogs = hooks.dialogs;
    w.vc.resourceNames = d.resourceNames;
    if (hooks.messageRecorded)
        w.vc.show = [&st, &w, &hooks](const game::EndGameDialog& e) {
            KeepDeathCountdowns(st, w.es);
            hooks.messageRecorded(e);
        };
    w.oc.sendMapChange = d.sendMapChange;
    adv::VisitWorld& vw = w.vw;
    vw.game = &game;
    vw.playerRecord = [&st](int32_t q) { return st.rest.players[size_t(q)].raw.data(); };
    vw.context = &hc;
    vw.own = &w.oc;
    vw.victory = &w.vc;
    vw.level = &lev;
    vw.texts = d.texts;
    vw.localPlayer = p;
    vw.currentPlayer = p;
    vw.curPlayerBit = map::PlayerBit(p);
    vw.stablesBonus = d.tables->movement->bonus[4];
    vw.dialogs = hooks.dialogs;
    vw.answer = [&hooks](const game::EndGameDialog& e) { return hooks.answer ? hooks.answer(e) : 0; };
    vw.bottomViewMessage = hooks.bottomViewMessage;
    vw.bottomViewDefault = hooks.bottomViewDefault;
    vw.hdStatus = hooks.hdStatus;  // block B0 part 3
    if (hooks.humanQuickCombat) vw.humanQuickCombat = hooks.humanQuickCombat;
    if (hooks.humanCombat) vw.humanCombat = hooks.humanCombat;
    vw.combatPointer = hooks.combatPointer;
    vw.combatAdventurePointer = hooks.combatAdventurePointer;
    vw.combatEnd = hooks.combatEnd;
    vw.combatShowPointer = hooks.combatShowPointer;
    vw.turnPause = hooks.turnPause;
    vw.turnResume = hooks.turnResume;
    vw.screen = hooks.screen;
    vw.netBattle = hooks.netBattle;
    vw.blackoutPlayer = hooks.blackoutPlayer;
    vw.numHumanPlayers = hooks.numHumanPlayers;
    vw.waitForPlayer = hooks.waitForPlayer;
    vw.artifacts = &w.av;
    vw.aiValue = [this, &game, &w](int32_t id, uint32_t point) -> std::optional<int32_t> {
        SyncQuests();
        int32_t moveCost = 0;
        return adv::AiValueOfEvent(game.heroes[size_t(id)], point, moveCost, w.ew);
    };
    vw.seerHutValue = [this, &game, &w](int32_t id, uint32_t point) {
        SyncQuests();
        return adv::AiSeerHutValue(game.heroes[size_t(id)], point, w.ew);
    };
    vw.aiWarFactoryValue = [this, &game, &w](int32_t id, int32_t engine) {
        Refresh();  // the engine bought before was paid
        return adv::AiWarFactoryValue(game.heroes[size_t(id)], engine, 0, w.ew);
    };
    vw.aiEquip = [&game, &w](int32_t id) { return adv::AiEquipArtifacts(game.heroes[size_t(id)], w.townVisit.equip); };
    vw.objectTypes = d.newMap->objectTypes;
    vw.combat = &cc;
    vw.spells = &w.spells;
    vw.townVisit = &w.townVisit;
    vw.puzzles = d.puzzles;
    vw.newMap = d.newMap;
    vw.goSolo = 0;
    vw.aiCombat = &w.acw;
    vw.wanderingMonster = [this, &w, &vw](MapCell* c, int32_t id, uint32_t at, bool interactive) {
        if (hooks_.onMonster) hooks_.onMonster(id, c, at, interactive);
        const int v = adv::WanderingMonster(vw, c, id, at, interactive);
        if (v != 0) w.refused = vw.refused ? vw.refused : "a monster";
        Refresh();  // the fight changed armies, heroes, resources
        return v;
    };
    w.step.wanderingMonster = vw.wanderingMonster;
    w.events.dispatchEvent = [this, &w, &vw](int32_t id, MapCell* cell, uint32_t point) {
        const bool ported = cell && (hooks_.visitPorted ? hooks_.visitPorted(cell->objectType)
                                                        : adv::DispatchEventPorted(cell->objectType, false));
        if (!ported) {
            if (!hooks_.modelVisit) {
                w.refused = "a visit not ported";
                return map::kNotReproduced;
            }
            return hooks_.modelVisit(id, cell, point);
        }
        if (hooks_.onVisit) hooks_.onVisit(id, cell, point);
        const int v = adv::DispatchEvent(vw, id, cell, point, false);
        if (v != 0) w.refused = vw.refused ? vw.refused : "a visit";
        Refresh();  // the visit changed what the valuations copied
        return v;
    };
    Refresh();
}

AiTurn::~AiTurn() {
    // Every turn (the computer's, the human's commands, nextPlayer's checks) runs its victory checks in these worlds.
    if (w_ && w_->es.gameOver) {
        st_.gameOver = w_->es.gameOver;
        st_.defeatedAllPlayers = w_->es.defeatedAllPlayers;
        st_.normalVictory = w_->es.normalVictory;
    }
}

int AiTurn::battles() const { return w_->vw.battles; }
int AiTurn::checkEndGameCalls() const { return w_->oc.checkEndGameCalls; }
void AiTurn::ResetCheckEndGameCalls() { w_->oc.checkEndGameCalls = 0; }

void AiTurn::SyncQuests() {
    const std::vector<map::Quest>& quests = st_.game.map.map.objects.quests;
    w_->questStates.resize(quests.size());
    for (size_t i = 0; i < quests.size(); ++i) w_->questStates[i] = {quests[i].defeatedBy, quests[i].killer};
    w_->ew.questStates = &w_->questStates;
}

int AiTurn::PlayRecordedEvents(adv::ReplayWorld& rw) {
    Worlds& w = *w_;
    rw.step = &w.step;
    rw.spells = &w.spells;
    rw.victory = &w.vc;
    rw.objectTypes = w.vw.objectTypes;
    const int r = adv::PlayRecordedEvents(rw);
    st_.currentPlayer = w.hc.currentPlayer;  // g_currentPlayer: setPlayer(the local player) at the end
    return r;
}

int AiTurn::HdRepairMap() {
    const int r = adv::HdRepairMap(st_.game, st_.currentPlayer, [this](int32_t player, int32_t slot) {
        return adv::ReplaceRecruit(st_.game, player, slot, w_->hire);
    });
    Refresh();
    return r;
}

int HdRepairMapBetweenTurns(GameState& st, const AiData& data, AiSession& session, AiTurnHooks& hooks) {
    return adv::HdRepairMap(st.game, st.currentPlayer, [&](int32_t player, int32_t slot) {
        AiTurn turn(st, data, session, hooks, st.currentPlayer);
        return adv::ReplaceRecruit(st.game, player, slot, turn.w_->hire);
    });
}

void AiTurn::Refresh() {
    NewMapGame& game = st_.game;
    Worlds& w = *w_;
    // The players' fields of aiValueOfEvent, the search and aiGetValueOfArtifact.
    for (int p = 0; p < 8; ++p) {
        const map::PlayerState& ps = game.players[size_t(p)];
        const adv::VisitState::Player& v = game.visits.players[size_t(p)];
        adv::AiEventWorld::Player& wp = w.ew.players[size_t(p)];
        wp.heroCount = ps.heroCount;
        wp.heroes = ps.heroes;
        wp.townCount = game.playerTowns[size_t(p)].count;
        for (int k = 0; k < 48; ++k) wp.towns[size_t(k)] = game.playerTowns[size_t(p)].towns[size_t(k)];
        wp.resources = ps.resources;
        wp.resourceValue = ps.aiResourceValue;
        wp.averageResourceValue = ps.aiAverageResourceValue;
        wp.puzzleGuess = v.puzzleGuess;
        wp.gardenFlags = v.gardens;
        wp.springFlags = v.springs;
        wp.deadGuyFlags = v.corpses;
        wp.leanToFlags = v.leanTos;
        adv::AiPlayer& ap = w.searchAi.players[size_t(p)];
        ap.resources = ps.resources;
        ap.resourceValue = ps.aiResourceValue;
        ap.shipyards = ps.shipyards;
        w.av.players[size_t(p)].heroCount = ps.heroCount;
        w.av.players[size_t(p)].heroes = ps.heroes;
    }
    w.ew.keymasters = game.visits.keymasters;
    w.sw.keymasters = game.visits.keymasters;
    w.csw.keymasters = game.visits.keymasters;
    for (size_t k = 0; k < 48; ++k) w.pw.obeliskVisits[k] = int8_t(game.visits.obelisks[k]);
    for (size_t q = 0; q < 8; ++q) w.pw.extraPieces[q] = game.visits.players[q].extraPieces;
    for (size_t k = 0; k < 48; ++k) w.ew.obeliskVisits[k] = int8_t(game.visits.obelisks[k]);
    w.ew.obeliskCount = game.lists.obeliskCount;
    SyncQuests();
    // The towns' types, buildings and garrisons (aiGetValueOfArtifact's world, the luck and morale world).
    for (size_t i = 0; i < game.towns.size() && i < w.towns.towns.size(); ++i) {
        const game::TownState& t = game.towns[i];
        combat::TownBuildings& b = w.towns.towns[i];
        b.type = t.type;
        std::memcpy(b.built, &t.built, 8);
        std::memcpy(b.built2, &t.builtIncluded, 8);
        if (i < w.av.places.size()) {
            adv::AiTownPlace& q = w.av.places[i];
            q.garrisonHero = t.garrisonHero;
            for (int k = 0; k < 7; ++k) {
                q.types[size_t(k)] = t.garrisonTypes[k];
                q.counts[size_t(k)] = t.garrisonCounts[k];
            }
        }
    }
    // g_aiPlayers' resource and magus hut values.
    for (int p = 0; p < 8; ++p) {
        w.towns.players[size_t(p)].townsCount = game.playerTowns[size_t(p)].count;
        for (int k = 0; k < 48; ++k) w.towns.players[size_t(p)].towns[k] = game.playerTowns[size_t(p)].towns[size_t(k)];
        w.av.resourceValue[size_t(p)] = session_.ai[size_t(p)].resourceValue;
        w.ew.magusHutValue[size_t(p)] = session_.ai[size_t(p)].magusHutValue;
        w.values[size_t(p)] = game.players[size_t(p)].aiResourceValue;
        w.lev.goldValue[size_t(p)] = session_.ai[size_t(p)].resourceValue[6];
    }
    // The search world's and the hero world's copies (the lighthouse changes the mobility at sea; hiring).
    // The checks' copies too: endTurn's town checks search after the turn's captures (enterTown's castle gates read
    // the hero's player's towns as they are then, the original's playerData).
    w.hw = map::HeroWorldOf(game, false);
    w.checkHeroWorld = map::HeroWorldOf(game, false);
    for (adv::SearchWorld* sw : {&w.sw, &w.csw}) {
        for (int p = 0; p < map::kPlayerCount; ++p) {
            adv::SearchWorld::Player& sp = sw->players[size_t(p)];
            sp.townCount = game.playerTowns[size_t(p)].count;
            sp.towns = game.playerTowns[size_t(p)].towns;
            sp.isHuman = game.players[size_t(p)].human;
        }
        for (size_t i = 0; i < sw->heroOwner.size(); ++i) sw->heroOwner[i] = int8_t(game.map.scenario.heroOwner[i]);
    }
}

int AiTurn::Run() {
    NewMapGame& game = st_.game;
    Worlds& w = *w_;
    const int32_t p = player_;
    map::PlayerState& ps = game.players[size_t(p)];
    auto after = [this](const char* step) {
        if (hooks_.afterStep) hooks_.afterStep(step);
    };
    w.steps.startTurn = [&] {
        if (adv::AiStartTurn(game, p, w.stw) != 0) {
            failed_ = "startTurn";
            return map::kNotReproduced;
        }
        game.lastSeed = w.lev.lastSeed;
        w.ew.players[size_t(p)].puzzleGuess = w.stw.puzzleGuess;
        game.visits.players[size_t(p)].puzzleGuess = w.stw.puzzleGuess;
        game.visits.puzzleRemoved = w.removed.to_ullong();  // the puzzle's copy (PuzzleWorld::removed)
        Refresh();
        after("startTurn");
        return 0;
    };
    w.steps.turnVars = [&] {
        w.vars.heroCount = ps.heroCount;
        w.vars.heroIds = ps.heroes;
        w.vars.currentPlayer = p;
        w.vars.difficulty = game.difficulty;
        if (!adv::GetTurnAIVars(p, w.vars)) {
            failed_ = "getTurnAIVars";
            return map::kNotReproduced;
        }
        ps.aiTurnValueOfAvgArtifact = w.vars.turnValueOfAvgArtifact;
        w.ew.players[size_t(p)].turnValueOfAvgArtifact = w.vars.turnValueOfAvgArtifact;
        w.ecw.attackComputerBonus = w.vars.attackComputerBonus;
        w.ecw.attackHumanBonus = w.vars.attackHumanBonus;
        session_.attackComputerBonus = w.vars.attackComputerBonus;
        session_.attackHumanBonus = w.vars.attackHumanBonus;
        after("getTurnAIVars");
        return 0;
    };
    w.steps.endTurn = [&] {
        game.lastSeed = w.lev.lastSeed;
        if (hooks_.beforeEndTurn) hooks_.beforeEndTurn();
        if (adv::AiEndTurn(game, p, w.etw) != 0) {
            failed_ = w.tc.failedStep ? w.tc.failedStep : "endTurn";
            return map::kNotReproduced;
        }
        game.lastSeed = w.lev.lastSeed;
        Refresh();
        after("endTurn");
        return 0;
    };
    w.steps.pollSound = hooks_.pollSound;
    w.steps.bottomView = hooks_.updateBottomView;
    const int r = adv::DoAi(w.mw, p, w.steps);
    game.lastSeed = w.lev.lastSeed;
    session_.visibilityBit = w.hc.visibilityBit;
    session_.hourGlass = w.mw.hourGlass;
    session_.moveActive = w.mw.aiHeroMoveActive;
    if (r != 0 && !failed_)
        failed_ = w.refused             ? w.refused
                  : w.mw.failedStep     ? w.mw.failedStep
                  : w.townVisit.failedStep ? w.townVisit.failedStep
                                         : "the moves";
    return r;
}

// advManager::processSearch GOG 0x40ec90 (ENG 0x40ebf0). A human's checks show genrltxt's texts; a computer's set
// its grail guess (playerData +0x39) to the invalid point instead: the z argument's slot with x and y ORed to all ones
// (`or word [ebp+10h],3ffh; or word [ebp+12h],3fffh`, GOG 0x40ed65 / 0x40ee7a), i.e. z | 0x3fff03ff. A computer's
// cell that cannot be dug ends there, before the water message.
int AiTurn::ProcessSearch(int32_t x, int32_t y, int32_t z, SearchHooks& sh) {
    constexpr size_t kNeedsFullMove = 57, kBackpackFullFound = 58, kFoundPrefix = 59, kNothingFound = 60,
                     kWaterText = 61, kNotDiggable = 98, kBackpackFull = 248;
    constexpr int32_t kCapacity = 64, kHole = 124, kGrail = 2, kWater = 8;
    map::NewMapGame& g = st_.game;
    Worlds& w = *w_;
    adv::HeroContextWorld& hc = w.hc;
    auto fail = [&sh](const char* why) {
        sh.failed = why;
        return map::kNotReproduced;
    };
    if (st_.currentPlayer < 0 || st_.currentPlayer >= map::kPlayerCount) return fail("dig: the current player");
    map::PlayerState& ps = g.players[size_t(st_.currentPlayer)];
    const int32_t id = ps.currentHero;  // g_game->getCurrHero (NULL: the original reads through it)
    if (id < 0 || size_t(id) >= g.heroes.size()) return fail("dig: the current hero");
    game::HeroState& h = g.heroes[size_t(id)];
    const bool human = ps.human != 0;  // Inlined here: playerData::isHuman GOG 0x4bada0 (ps.human)
    const std::vector<std::string>* general = data_.texts ? &data_.texts->general : nullptr;
    auto message = [&sh, general](size_t row) {
        if (sh.message) sh.message(general && row < general->size() ? (*general)[row] : std::string());
    };
    uint32_t& guess = g.visits.players[size_t(st_.currentPlayer)].puzzleGuess;
    if (h.movement != h.maxMovement) {
        if (!human) {
            guess = uint32_t(z) | 0x3fff03ffu;
            return 0;
        }
        message(kNeedsFullMove);
        return 0;
    }
    // Inlined here: hero::getNumberInBackpack GOG 0x4d90c0
    // hero::getNumberInBackpack(true) GOG 0x4d90c0: the count byte, signed (movsx): a hacked count of 128 or more is
    // below 64.
    if (int8_t(h.backpackCount) == kCapacity) {
        if (!human) {
            guess = uint32_t(z) | 0x3fff03ffu;
            return 0;
        }
        message(kBackpackFull);
        return 0;
    }
    if (adv::MobilizeCurrHero(hc, 0, false, false) != 0) return fail("mobilizeCurrHero");
    if (x == -1) {
        x = h.x;
        y = h.y;
        z = h.z;
    }
    map::MapBody& body = g.map.map.body;
    // Inlined here: NewfullMap::zCell GOG 0x408770 (getCell's cell lookup: AdvCellIndex)
    // getCell(type_point(x, y, z)) GOG 0x412bd0: cell (0, 0, 0) for a point outside the map (a hacked save's hero
    // position: x and y as the point's 10-bit fields, z not tested); a level past the cells is unknown memory.
    const int64_t at = adv::AdvCellIndex(adv::MakePoint(x, y, z), g.map.scenario.mapWidth, g.map.scenario.mapHeight,
                                         body.size);
    if (at < 0 || at >= int64_t(body.cells.size())) return fail("dig: the cell");
    const MapCell& cell = body.cells[size_t(at)];
    map::DigContext dc;
    dc.objects = &g.map.map.objects;
    dc.heroes = &g.heroes;
    const int diggable = map::IsDiggable(cell, dc);  // NewmapCell::isDiggable GOG 0x4fccf0
    if (diggable == map::kNotReproduced) return fail("isDiggable");
    if (!human && !diggable) {
        guess = uint32_t(z) | 0x3fff03ffu;
        return 0;
    }
    if (cell.terrain == kWater) {
        message(kWaterText);
        return 0;
    }
    if (!diggable) {
        message(kNotDiggable);
        return 0;
    }
    ++sh.digs;
    // A human's dig sample (loadPlaySample, waited for after the find); game::insertObject(x, y, z, TERRAIN_HOLE,
    // -1, -1).
    const int32_t digSample = human ? av::LoadPlaySample("DIGSOUND.82M") : -1;
    if (!data_.newMap) return fail("dig: the new-map context");
    const map::NewMapContext& nc = *data_.newMap;
    adv::PlaceOnMapContext pc;
    pc.objects = &g.map.map.objects;
    pc.body = &body;
    pc.mapWidth = g.map.scenario.mapWidth;
    pc.mapHeight = g.map.scenario.mapHeight;
    pc.library = nc.load.map.library;
    pc.resources = nc.load.map.objects.resources;
    pc.rng = &g.rng;
    pc.heroes = &g.heroes;
    pc.towns = &g.towns;
    if (adv::PlaceObjectOnMap(x, y, z, kHole, -1, 0xffffffffu, pc) != 0) return fail("insertObject");
    const map::GrailState& grail = g.grail;
    if (grail.x == x && grail.y == y && grail.z == z && grail.present) {
        if (int8_t(h.backpackCount) >= kCapacity) {
            if (human) message(kBackpackFullFound);
        } else {
            const auto& arts = *w.vw.own->tables->artifacts;
            if (human) {
                st_.g69955c = uint8_t(st_.currentPlayer);  // g_grailOwner = g_netLocalGamePos
                if (size_t(kGrail) >= arts.size()) return fail("dig: the grail's traits");
                // The sample, then "%s%s" of genrltxt 59 and the Grail's name, then its description; the music.
                av::LaunchSample("UltimateArtifact.wav", av::kNoTimeLimit, av::kSampleChannel);
                if (sh.message) {
                    sh.message((general && kFoundPrefix < general->size() ? (*general)[kFoundPrefix] : std::string()) +
                               arts[size_t(kGrail)].name);
                    // Inlined here: type_artifact::getDescription GOG 0x4db3e0 (the Grail is no scroll: its text)
                    sh.message(arts[size_t(kGrail)].description);  // type_artifact(grail).getDescription()
                }
                if (sh.ambientMusic) sh.ambientMusic();
            }
            const game::HeroWorld hw = map::HeroWorldOf(g, w.vw.own->rus);
            map::OwnedArtifactContext c;
            c.tables = w.vw.own->tables;
            c.world = &hw;
            c.players = &g.players;
            c.header = &g.map.header;
            c.isDead = &g.isDead;
            c.activePlayerSet = st_.currentPlayer >= 0;
            c.currentPlayer = st_.currentPlayer;
            c.bigCampaignIndex = g.bigCampaignIndex;
            c.campaignMapIndex = g.campaignMapIndex;
            c.localPlayer = sh.localPlayer;
            c.checkArtifactWin = [&g, &w] { return game::CheckForArtifactWin(g, w.vc); };
            if (map::GiveArtifactToHero(h, {kGrail, -1}, true, true, c) != 0) return fail("dig: giveArtifact");
            g.grail.present = 0;
        }
    } else if (human) {
        message(kNothingFound);
    }
    if (human) av::WaitEndSample(digSample, av::kNoTimeLimit);
    // computeUALoc of every living player: playerData::guessGrailLocation (aiAttemptPuzzleGuess).
    // Inlined here: computeUALoc GOG 0x4baed0 (m_puzzleGuess := aiAttemptPuzzleGuess(player), the loop below)
    adv::PuzzleWorld pw;
    pw.tables = data_.puzzles;
    if (!pw.tables) return fail("dig: the puzzle tables");
    for (int i = 0; i < 48; ++i) pw.obeliskVisits[size_t(i)] = int8_t(g.visits.obelisks[size_t(i)]);
    for (int q = 0; q < 8; ++q) pw.extraPieces[size_t(q)] = g.visits.players[size_t(q)].extraPieces;
    std::bitset<adv::kPuzzlePieces> removed(g.visits.puzzleRemoved);
    pw.removed = &removed;
    pw.lastSeed = &w.lev.lastSeed;
    for (int q = 0; q < map::kPlayerCount; ++q) {
        if (g.isDead[size_t(q)]) continue;
        const std::optional<uint32_t> next = adv::AiAttemptPuzzleGuess(q, g, pw, g.rng);
        if (!next) return fail("aiAttemptPuzzleGuess");
        g.visits.players[size_t(q)].puzzleGuess = *next;
    }
    g.visits.puzzleRemoved = removed.to_ullong();
    g.lastSeed = w.lev.lastSeed;
    h.movement = 0;
    Refresh();
    // updBottomView(1, 1, 1): the screen (the host's; the map is not redrawn). advManager::checkDimHero GOG 0x417c80:
    // the current hero's route when it cannot move.
    if (sh.bottomView) sh.bottomView();
    // Inlined here: playerData::isLocalHuman GOG 0x4bad80 (its first test, m_isHuman && m_isLocal: human && IsLocal)
    const int32_t cur = ps.currentHero;
    if (human && IsLocal(st_, st_.currentPlayer) && cur != -1) {
        if (cur < 0 || size_t(cur) >= g.heroes.size()) return fail("checkDimHero: the current hero");
        const std::optional<bool> mobile = adv::HeroIsMobile(g.heroes[size_t(cur)], hc);
        if (!mobile) return fail("isMobile");
        if (!*mobile && adv::ShowRoute(hc) != 0) return fail("showRoute");
        // advManager::checkDimNextHeroBut GOG 0x419450 is inline here, with updateHeroLocators(-1, 1, 1):
        // host: heroDimmed - playerData::hasMobileHero GOG 0x4bab90 and the next-hero button.
        // host: heroDimmed - heroWindow::widgetSetStatus GOG 0x5feed0 / widgetClearStatus GOG 0x5fef60 (the inlined
        // host: heroDimmed - checkDimNextHeroBut's next-hero button)
        // host: heroDimmed - TAdventureMapWindow::updateHeroLocators GOG 0x4032e0 (-1, 1, 1)
        if (!*mobile && sh.heroDimmed) sh.heroDimmed(hc);
    }
    hc.adv->seeding.calculated = 0;  // reseed
    return 0;
}

void AiTurn::SetLocalGamePos(int32_t mpProtocol, int32_t localGamePos) {
    w_->vc.mpProtocol = mpProtocol;
    w_->vc.localGamePos = localGamePos;
    w_->hc.localGamePos = game::LocalPlayerGamePos(st_.game, w_->vc);
}

void AiTurn::SetZeroUninitializedDanger(bool on) { w_->mw.zeroUninitializedDanger = on; }
void AiTurn::SetUninitializedDanger(std::function<bool(std::vector<int32_t>&)> fill) {
    w_->mw.uninitializedDanger = std::move(fill);
}

std::function<int(int32_t, int32_t)> AiTurns(GameState& st, const AiData& data, AiSession& session, AiTurnHooks& hooks) {
    return [&st, &data, &session, &hooks](int32_t p, int32_t) {
        AiTurn turn(st, data, session, hooks, p);
        return turn.Run();
    };
}

}  // namespace h3::play
