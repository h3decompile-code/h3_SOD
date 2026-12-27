#include "h3/map/newmap.h"

#include <cstring>

#include "h3/game/victory.h"
#include "h3/map/newmap_recruits.h"
#include "h3/map/newmap_victory.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_map.h"
#include "h3/map/sodsp_records.h"
#include "h3/mod/sodsp_blob.h"
#include "h3/mod/sodsp_state.h"

namespace h3::map {

namespace {

constexpr size_t kSlotGenerateHero = 0x0b;  // mapInfo player slot +0x0b (game+0x1f917 + 0x44·p)

// The step failed to reproduce the original: its name for the caller.
int Stop(NewMapContext& ctx, const char* step) {
    ctx.failedStep = step;
    return kNotReproduced;
}

int RunCallback(const std::function<int()>& f) { return f ? f() : kNotReproduced; }

}  // namespace

// game::game GOG 0x4cdf20: the members' initializers hold the constructor's values (no difficulty rating, an empty
// setup, the date 0, every hero available to every player, no artifacts used or banned, no obelisks, the grail at
// (-1, -1, -1) with radius 0x7f and not present, game version 0, not a cheater, no current rumour and no rumour used,
// no info flags, no keymaster or cartographer visits, the cartographers' masks 0x100, 0xbf and 0x40, not a tutorial),
// SCampaign's constructor (bigCampaignIndex, campaignMapIndex) and the members' own constructors.
NewMapGame::NewMapGame() : heroes(size_t(game::kHeroCount)) {
    // Inlined here: SCampaign::SCampaign GOG 0x489500, NewfullMap::NewfullMap GOG 0x4fd060 and
    // CMapHeaderData::CMapHeaderData GOG 0x45a990 (the members' initializers).
    // not ported here: initializeGameData GOG 0x4eb730 — the static town tables, built once by TownConstants
    // (h3/game/town_state), not per game object.
    // m_heroAvailability: every hero -1 (applyMapHeaderAvailability rewrites it per map).
    map.scenario.heroOwner.fill(0xFF);
    map.scenario.heroMayBeHiredBy.fill(0xff);  // m_heroPoolMap: every hero for every player (bitset<8>)
    for (game::NameIndex& v : townNamePools) v = game::MakeNameIndex(0, 15);
}

// game::~game GOG 0x4ce5b0: clearEventRecords, then the members' destructors (NewfullMap::~NewfullMap GOG 0x4fd1e0,
// NewSMapHeader::~NewSMapHeader GOG 0x45ad00, SCampaign::~SCampaign GOG 0x45f110 and the vectors' FUN_00404140 GOG
// 0x404140 / FUN_0046a650 GOG 0x46a650: the members' own).
NewMapGame::~NewMapGame() {
    ClearEventRecords(shroudRecords);  // game::clearEventRecords GOG 0x49d630 (the three lists are its one vector)
    showHeroRecords.clear();
    playRecords.clear();
}

void ApplyOrigData(const OrigData& d, NewMapGame& g) {
    g.start.lobbyHeroes = d.lobbyHeroes;
    std::memcpy(g.isDead.data(), d.isDead, sizeof d.isDead);
    g.date = GameDate{d.day, d.week, d.month};
    g.grail.x = int16_t(d.grailX);
    g.grail.y = int16_t(d.grailY);
    g.grail.z = d.grailZ;
    g.grail.radius = d.grail1f695;
    g.grail.present = d.grailPresent;
    g.lists.obeliskCount = int8_t(d.obeliskCount);
    std::memcpy(g.visits.obelisks.data(), d.obeliskVisited, sizeof d.obeliskVisited);
    std::memcpy(g.visits.cartographers.data(), d.visitedCartographers, sizeof d.visitedCartographers);
    // HD+ (HiHook 0x4bee60 on setupOrigData, handler 0x01098600): the flags of the last game's visited object kinds and
    // keymasters, which the original leaves.
    if (mod::HdMapRules()) {
        constexpr size_t kClearedKinds = 29;
        std::fill_n(g.visits.infoFlags.begin(), kClearedKinds, uint8_t(0));
        g.visits.keymasters.fill(0);
    }
    g.weekType = d.weekType;
    g.weekCreature = d.weekCreature;
    g.monthType = d.monthType;
    g.monthCreature = d.monthCreature;
}

game::HeroWorld HeroWorldOf(const NewMapGame& g, bool rus) {
    game::HeroWorld w;
    w.mapKind = g.mapKind;
    w.rus = rus;
    w.difficulty = g.difficulty;
    for (int p = 0; p < kPlayerCount; ++p) {
        w.players[size_t(p)].isHuman = g.players[size_t(p)].human;
        w.players[size_t(p)].aiType = g.players[size_t(p)].aiType;
    }
    for (const Mine& m : g.map.map.objects.mines) w.mines.push_back({int8_t(m.owner), int8_t(m.type)});
    for (const game::TownState& t : g.towns) {
        game::HeroWorld::Town wt;
        wt.owner = t.owner;
        wt.type = t.type;
        std::memcpy(wt.built, &t.built, sizeof wt.built);
        w.towns.push_back(wt);
    }
    w.campaign = g.campaign;
    w.bigCampaignIndex = g.bigCampaignIndex;
    w.campaignMapIndex = g.campaignMapIndex;
    return w;
}

void ClearNewMapRecords(NewMapGame& g) {
    if (!g.shroudRecords.empty() || !g.showHeroRecords.empty() || !g.playRecords.empty())
        mod::NoteChange("HD.SoD: newMap's records cleared");
    ClearEventRecords(g.shroudRecords);
    g.showHeroRecords.clear();
    g.playRecords.clear();
    g.playRecords.before = 0;
}

int NewMap(MapFile& f, const std::array<int32_t, kPlayerCount>* chosen, int32_t mapKindArg, NewMapGame& g,
           NewMapContext& ctx) {
    g.visits.universities.clear();  // HD+ (HiHook 0x4bfb30, handler 0x01099150): its marks of the last game
    ctx.failedStep = nullptr;
    ctx.loadResult = 0;
    // SoD_SP's LoHook on game::newMap's entry (0x4bfb30, FUN_1000dee0): its locks, features and save version reset.
    if (mod::SodSpLoaded()) mod::SodSpResetOnGameStart(mod::SodSpSessionState());
    const game::HeroTables& t = *ctx.tables;
    LoadedMap& m = g.map;
    MapObjects& s = m.map.objects;
    MapBody& body = m.map.body;
    g.newMapFlag = true;

    // The hero loop: the map kind is still the previous one.
    {
        const game::HeroWorld w = HeroWorldOf(g, ctx.rus);
        if (!NewMapHeroes(g.heroes, t, w, g.rng)) return Stop(ctx, "hero loop");
    }
    g.playerCount = kPlayerCount;
    g.unk1f635 = 0;
    if (mapKindArg == -1 || g.campaign) {
        g.mapKind = 2;
        if (g.campaign) {
            if (g.bigCampaignIndex < 7)
                g.mapKind = 0;
            else if (g.bigCampaignIndex < 13)
                g.mapKind = 1;
        }
    } else {
        g.mapKind = mapKindArg;
    }
    // The chosen heroes, with mapInfo as the lobby left it.
    if (chosen)
        for (int p = 0; p < kPlayerCount; ++p) {
            const int32_t hero = (*chosen)[size_t(p)];
            if (!g.players[size_t(p)].human || !m.header.U8(kSlotOffset + kSlotSize * size_t(p) + kSlotGenerateHero) ||
                hero == -1)
                continue;
            if (hero < 0 || hero >= game::kHeroCount) return Stop(ctx, "chosen heroes");
            m.scenario.heroOwner[size_t(hero)] = uint8_t(p);
            if (g.start.heroMaybe[size_t(p)] == -1) g.start.heroMaybe[size_t(p)] = hero;
        }

    // loadMap.
    {
        // SoD_SP's HiHook 0x4c2145 (loadMap +0x35, before NewSMapHeader::read), SoD_SP.Development: the version still
        // in mapInfo (the lobby's header) picks an RoE / AB game.
        if (mod::SodSpLoaded()) g.mapKind = mod::SodSpDevelopmentMapKind(g.mapKind, m.header.Version());
        HeaderReadContext& hc = ctx.load.scenario.header;
        hc.campaign = g.campaign;
        hc.bigCampaignIndex = g.bigCampaignIndex;
        hc.campaignMapIndex = g.campaignMapIndex;
        hc.isDead = g.isDead;
        ctx.load.scenario.mapKind = g.mapKind;
        ctx.load.scenario.tail = ScenarioTail{&g.randomArtifacts, &g.visits};
        ctx.load.scenario.artifacts = t.artifacts;
        ctx.load.scenario.spells = t.spells;
        ObjectReadContext& oc = ctx.load.map.objects.objects;
        oc.spells = t.spells;
        oc.rng = &g.rng;
        oc.creatures = t.creatures;
        oc.tables = &t;
        for (int p = 0; p < kPlayerCount; ++p) oc.playerTownCounts[size_t(p)] = uint8_t(g.players[size_t(p)].townCount);
        oc.townTypes = g.start.townType;
        oc.setup = g.setupRecord ? &*g.setupRecord : nullptr;
        oc.mapKind = g.mapKind;
        oc.artifacts = t.artifacts;
        oc.start = &g.start;
        g.start.campaign = g.campaign;
        g.start.rus = ctx.rus;
        for (int i = 0; i < game::kHeroCount; ++i) g.start.heroClasses[size_t(i)] = g.heroes[size_t(i)].heroClass;
        // A hero object's id 167+ writes its setup into these records as setupOrigData and the hero loop left them
        // (GF-IO-03c). The game fields before the setups (id 156, ObjectReadContext::beforeSetup) are kept by other
        // models here: not reproduced.
        oc.heroes = &g.heroes;
        // A grail object writes straight into the grail fields (`grail`); MapObjects::grail keeps what this map's
        // reading wrote, so it starts unset.
        s.grail = Grail{};
        ctx.loadResult = LoadMap(f, m, ctx.load);
        if (ctx.loadResult != 0) return Stop(ctx, "loadMap");
    }
    // The game's lists loadMap empties (§3.6: monoliths, whirlpools, gates) and NewfullMap::read empties (§4.2: the
    // towns, black markets, universities, banks); FullMap holds none of them.
    g.towns.clear();
    {
        const int8_t obelisks = g.lists.obeliskCount;
        g.lists = ObjectLists{};
        g.lists.obeliskCount = obelisks;
    }
    // The grail object over the grail fields.
    if (s.grail.set) {
        g.grail.x = int16_t(s.grail.x);
        g.grail.y = int16_t(s.grail.y);
        g.grail.z = s.grail.z;
        g.grail.radius = s.grail.radius;
    }

    // The players loop, clearEventRecords, initRandomArtifacts, processRandomObjects.
    ResetPlayers(g.players);
    ClearEventRecords(g.shroudRecords);
    g.showHeroRecords.clear();
    g.playRecords.clear();
    RandomObjectsContext rc;
    rc.body = &body;
    rc.mapWidth = m.scenario.mapWidth;
    rc.mapHeight = m.scenario.mapHeight;
    rc.artifacts = t.artifacts;
    rc.creatures = t.creatures;
    rc.artifactBanned = &m.scenario.artifactBanned;
    rc.randomArtifacts = &g.randomArtifacts;
    rc.scenario = &m.scenario;
    rc.tail = ScenarioTail{&g.randomArtifacts, &g.visits};
    rc.mapKind = g.mapKind;
    rc.campaign = g.campaign;
    rc.bigCampaignIndex = g.bigCampaignIndex;
    rc.rng = &g.rng;
    rc.library = ctx.load.map.library;
    rc.resources = ctx.load.map.objects.resources;
    rc.towns = &g.towns;
    if (!InitRandomArtifacts(rc)) return Stop(ctx, "initRandomArtifacts");
    if (ProcessRandomObjects(s, rc) != 0) return Stop(ctx, "processRandomObjects");

    // randomizeEvents.
    {
        RandomizeContext zc;
        zc.objects = rc;
        zc.spells = t.spells;
        zc.banks = ctx.banks;
        zc.header = &m.header;
        zc.townConstants = ctx.townConstants;
        zc.isDead = g.isDead;
        zc.currentPlayer = ctx.currentPlayer;
        zc.activePlayer = ctx.activePlayer;
        zc.replaying = ctx.replaying;
        zc.tutorial = g.tutorial;
        zc.messages = ctx.messages;
        zc.heroTables = &t;
        RandomizeState zs;
        zs.lists = &g.lists;
        zs.players = &g.players;
        zs.records = &g.shroudRecords;
        zs.scenario = &m.scenario;
        if (RandomizeEvents(s, zs, zc) != 0) return Stop(ctx, "randomizeEvents");
    }
    // SoD_SP's HiHook on the randomizeEvents call (0x4bfcbe, handler 0x1001acd0), with a map maker's blob held: before
    // the call NagaBank's bank table is set again from its option (ours reads the option where a bank is set up) and,
    // with feature 7, wzx_HW's rules start (not modelled); after it the blob's object records (sodsp_records.h) and
    // its hero level seeds; then the blob is freed.
    if (mod::SodSpLoaded() && mod::SodSpBlobHeld()) {
        std::vector<SodSpRecord> records;
        if (!mod::SodSpMapBlobRecords(records)) return Stop(ctx, "SoD_SP's map maker's blob records");
        if (!records.empty()) {
            RandomizeContext zc;
            zc.objects = rc;
            zc.spells = t.spells;
            zc.banks = ctx.banks;
            RandomizeState zs;
            zs.lists = &g.lists;
            zs.scenario = &m.scenario;
            if (ApplySodSpRecords(records, s, zs, zc) != 0) return Stop(ctx, "SoD_SP's map maker's blob records");
        }
        std::vector<uint8_t> seeds;
        if (!mod::SodSpMapBlobHeroSeeds(seeds, game::kHeroCount)) return Stop(ctx, "SoD_SP's map maker's blob heroes");
        for (size_t h = 0; h < seeds.size() && h < g.heroes.size(); ++h)
            if (seeds[h] != 0) g.heroes[h].levelSeed = seeds[h];
        mod::SodSpDropMapBlob();
    }

    // matchUndergroundGates, randomizeHolyGrail.
    if (MatchUndergroundGates(g.lists.gates) != 0) return Stop(ctx, "matchUndergroundGates");
    {
        GrailContext gc;
        gc.body = &body;
        gc.mapWidth = m.scenario.mapWidth;
        gc.mapHeight = m.scenario.mapHeight;
        gc.obeliskCount = g.lists.obeliskCount;
        gc.dig.objects = &s;
        gc.dig.heroes = &g.heroes;
        if (RandomizeHolyGrail(g.grail, gc, g.rng) != 0) return Stop(ctx, "randomizeHolyGrail");
    }

    // processOnMapTowns (RefreshMapItemAppearance of the town cells).
    TownWorld tw;
    tw.constants = ctx.townConstants;
    tw.creatures = t.creatures;
    tw.spells = t.spells;
    tw.disabledSpells = m.scenario.disabledSpells.data();
    tw.mapKind = g.mapKind;
    tw.header = &m.header;
    tw.body = &body;
    tw.mapWidth = m.scenario.mapWidth;
    tw.mapHeight = m.scenario.mapHeight;
    tw.dwellings = &s.dwellings;
    tw.players = &g.playerTowns;
    tw.records = &g.shroudRecords;
    tw.currentPlayer = uint8_t(ctx.currentPlayer);
    tw.replaying = ctx.replaying;
    tw.newMap = g.newMapFlag;
    tw.heroes = &g.heroes;
    tw.towns = &g.towns;
    {
        for (int p = 0; p < kPlayerCount; ++p) g.playerTowns[size_t(p)].count = g.players[size_t(p)].townCount;
        OnMapTowns oc;
        oc.world = tw;
        oc.setups = &s.townSetups;
        oc.names = &g.townNamePools;
        oc.townNames = ctx.townNames;
        oc.rng = &g.rng;
        bool refreshFailed = false;
        oc.refresh = [&](size_t cell) {
            if (refreshFailed) return;
            if (cell >= body.cells.size() || RefreshMapItemAppearance(body.cells[cell], s, rc) != 0) refreshFailed = true;
        };
        oc.prototypeMemory = ctx.townPrototype;
        const int r = ProcessOnMapTowns(oc);
        for (int p = 0; p < kPlayerCount; ++p) g.players[size_t(p)].townCount = g.playerTowns[size_t(p)].count;
        if (r != 0) return Stop(ctx, "processOnMapTowns");
        if (refreshFailed) return Stop(ctx, "RefreshMapItemAppearance (towns)");
    }

    // aiExamineMap.
    {
        std::vector<adv::HeroUnder> under(g.heroes.size());
        for (size_t i = 0; i < g.heroes.size(); ++i)
            under[i] = {g.heroes[i].isVisible, g.heroes[i].objectTypeUnder, g.heroes[i].objectBelowFlag};
        const std::optional<adv::AiTerrainStats> stats =
            adv::AiExamineMap(body, m.scenario.mapWidth, m.scenario.mapHeight, s, under);
        if (!stats) return Stop(ctx, "aiExamineMap");
        g.terrain = *stats;
    }
    if (ctx.campaignScenario && RunCallback(ctx.doPreLoadCustomization) != 0) return Stop(ctx, "doPreLoadCustomization");

    // processOnMapHeroes, (campaign) placeCrossoverHeroes, createTownHeroes.
    {
        game::HeroWorld hw = HeroWorldOf(g, ctx.rus);
        HeroPlacement hp;
        hp.level.tables = &t;
        hp.level.constants = ctx.levelConstants;
        hp.level.world = &hw;
        hp.level.bannedSkills = m.scenario.bannedSkills.data();
        hp.level.maxHeroLevel = m.header.U8(0x0b);
        const double terrain[4] = {g.terrain.rough[0], g.terrain.rough[1], g.terrain.rough[2], g.terrain.water};
        std::memcpy(hp.level.terrain, terrain, sizeof terrain);
        hp.level.rng = &g.rng;
        hp.level.lastSeed = g.lastSeed;
        hp.world = &hw;
        hp.liveWorld = &hw;
        hp.towns = &tw;
        hp.scenario = &m.scenario;
        hp.start = &g.start;
        hp.header = &m.header;
        hp.heroes = &g.heroes;
        hp.players = &g.players;
        hp.chosenHeroes = chosen;
        hp.records = &g.showHeroRecords;
        hp.playRecords = &g.playRecords;
        hp.rus = ctx.rus;
        int r = 0;
        {
            const mod::ProcessingMapHeroesScope sodsp;  // SoD_SP's HiHook on the call (0x4bfcf7)
            r = ProcessOnMapHeroes(hp);
        }
        g.lastSeed = hp.level.lastSeed;
        if (r != 0) return Stop(ctx, "processOnMapHeroes");
        if (ctx.campaignScenario && (!ctx.placeCrossoverHeroes || ctx.placeCrossoverHeroes(hp) != 0))
            return Stop(ctx, "placeCrossoverHeroes");
        const int r2 = CreateTownHeroes(hp);
        g.lastSeed = hp.level.lastSeed;
        if (r2 != 0) return Stop(ctx, "createTownHeroes");
    }

    // (the starting bonuses and the crossover artifacts can put a Spyglass on a hero already on the map)
    const game::HeroLook look(NewMapLook(&t, ctx.levelConstants, tw, &g.playRecords));

    // The quests' setDefaultText.
    {
        QuestTextContext qc;
        qc.texts = ctx.questTexts;
        qc.heroes = &g.heroes;
        qc.artifacts = t.artifacts;
        qc.creatures = t.creatures;
        qc.monsterIds = &s.monsterIds;
        qc.body = &body;
        qc.mapWidth = m.scenario.mapWidth;
        qc.mapHeight = m.scenario.mapHeight;
        if (SetQuestDefaultTexts(s.quests, qc) != 0) return Stop(ctx, "quest texts");
    }

    // The dead players, the week, the tavern heroes; setWeeklyRecruits for the living players.
    if (ReleaseTavernHeroes(g.players, g.isDead, g.date, m.scenario.heroOwner, g.heroes) != 0)
        return Stop(ctx, "tavern heroes");
    {
        const game::HeroWorld hw = HeroWorldOf(g, ctx.rus);
        RecruitWorld rw;
        rw.townType = g.start.townType;
        for (int p = 0; p < kPlayerCount; ++p) rw.recruits[size_t(p)] = g.players[size_t(p)].tavernHeroes;
        rw.resourceMode = ctx.load.map.objects.objects.resourceMode;
        rw.tutorial = g.tutorial;
        rw.day = g.date.week;  // the word at game+0x1f640
        for (int p = 0; p < kPlayerCount; ++p) {
            if (g.isDead[size_t(p)]) continue;
            const int r = SetWeeklyRecruits(p, g.heroes, m.scenario, rw, t, hw, g.rng);
            for (int q = 0; q < kPlayerCount; ++q) g.players[size_t(q)].tavernHeroes = rw.recruits[size_t(q)];
            if (r != 0) return Stop(ctx, "setWeeklyRecruits");
        }
    }

    // validateVictoryLossConditions(true).
    {
        std::vector<VictoryTown> towns;
        for (const game::TownState& tn : g.towns) towns.push_back({tn.owner, tn.x, tn.y, tn.z});
        VictoryLossContext vc;
        vc.isDead = g.isDead;
        vc.campaign = g.campaign;
        vc.bigCampaignIndex = g.bigCampaignIndex;
        vc.campaignMapIndex = g.campaignMapIndex;
        for (int p = 0; p < kPlayerCount; ++p) vc.human[size_t(p)] = g.players[size_t(p)].human;
        vc.heroes = &g.heroes;
        vc.towns = &towns;
        vc.body = &body;
        if (ValidateVictoryLossConditions(m.header, true, vc) != 0) return Stop(ctx, "validateVictoryLossConditions");
    }

    // Campaign 14's hero 45 and the starting bonuses.
    const game::HeroWorld hw = HeroWorldOf(g, ctx.rus);
    OwnedArtifactContext give;
    give.tables = &t;
    give.world = &hw;
    give.players = &g.players;
    give.header = &m.header;
    give.isDead = &g.isDead;
    give.activePlayerSet = ctx.activePlayer;
    give.currentPlayer = ctx.currentPlayer;
    give.bigCampaignIndex = g.bigCampaignIndex;
    give.campaignMapIndex = g.campaignMapIndex;
    // checkForArtifactWin: g_currentPlayer is the active player's record ([0x69ccfc]), g_netLocalGamePos the current
    // player. A met condition calls checkEndGame(0) inside newMap (GiveArtifactToHero refuses it).
    adv::OwnershipContext winOwner;
    winOwner.tables = &t;
    winOwner.localPlayer = ctx.currentPlayer;
    winOwner.activePlayer = ctx.activePlayer;
    game::VictoryContext win;
    win.own = &winOwner;
    give.checkArtifactWin = [&g, &win] { return game::CheckForArtifactWin(g, win); };
    if (Campaign14Artifacts(g.campaign, g.bigCampaignIndex, g.campaignMapIndex, g.heroes, give) != 0)
        return Stop(ctx, "campaign 14 artifacts");
    {
        StartingBonusContext bc;
        bc.players = &g.players;
        bc.isDead = &g.isDead;
        bc.heroes = &g.heroes;
        bc.difficulty = g.difficulty;
        bc.tutorial = g.tutorial;
        bc.campaign = g.campaign;
        bc.lobbyBonus = g.lobbyBonus;
        bc.startingHero = g.start.heroMaybe;
        bc.townType = g.start.townType;
        bc.handicap = g.handicap;
        bc.bonus = &g.bonus;
        bc.random = &rc;
        bc.give = give;
        bc.rng = &g.rng;
        if (GiveStartingBonuses(bc) != 0) return Stop(ctx, "starting bonuses");
    }

    // (campaign) giveCrossoverArtifacts, setupAdjacentMons, the rumour, the merchant.
    {
        NewMapEndContext ec;
        ec.campaign = ctx.campaignScenario;
        ec.giveCrossoverArtifacts = [&ctx]() { return RunCallback(ctx.giveCrossoverArtifacts); };
        ec.adjacent.body = &body;
        ec.adjacent.mapWidth = m.scenario.mapWidth;
        ec.adjacent.mapHeight = m.scenario.mapHeight;
        ec.adjacent.heroes = &g.heroes;
        ec.adjacent.boats = &s.boats;
        ec.adjacent.types = ctx.objectTypes;
        RumourContext& r = ec.rumour;
        r.state = &g.rumour;
        r.mapRumours = &m.scenario.rumors;
        r.canned = ctx.cannedRumours;
        r.rng = &g.rng;
        r.date = g.date;
        r.grail = g.grail;
        r.mapSize = m.header.Size();
        r.mapWidth = m.scenario.mapWidth;
        r.mapHeight = m.scenario.mapHeight;
        r.body = &body;
        r.players = &g.players;
        r.isDead = g.isDead;
        r.playerCount = int8_t(g.playerCount);
        r.categoryStat = ctx.categoryStat;
        r.uninitializedStats = ctx.uninitializedStats;
        r.general = ctx.general;
        r.humanPlayerName = ctx.humanPlayerName;
        if (ctx.questTexts) {
            r.directions = ctx.questTexts->directions;
            r.playerColors = ctx.questTexts->playerColors;
        }
        r.terrains = ctx.terrainTexts;
        ec.random = &rc;
        ec.merchant = &g.merchant;
        if (NewMapEnd(ec) != 0) return Stop(ctx, "newMap end");
    }
    g.newMapFlag = false;
    return 0;
}

void SetMapSize(NewMapGame& g, int32_t width, int32_t height) {
    g.map.scenario.mapWidth = width;
    g.map.scenario.mapHeight = height;
}

}  // namespace h3::map
