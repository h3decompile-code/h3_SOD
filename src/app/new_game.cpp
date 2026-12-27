// The lobby's hand-over to the game: game::newMap(path, name, heroFaces, version) 0x4c0520 (TGzFile over path\name,
// then the ported newMap, h3/map/newmap.h), game::loadGame and TRandomMapRequest::generate on our code.
#include "app/recorder.h"

#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <sstream>

#include "app/app.h"
#include "app/data_folder.h"
#include "app/replay/player.h"
#include "app/win.h"
#include "h3/map/h3m_io.h"
#include "h3/map/h3m_library.h"
#include "h3/res/loader.h"
#include "h3/map/newmap.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/options.h"
#include "h3/play/game_calls.h"
#include "h3/play/game_state.h"
#include "h3/res/gzip.h"
#include "h3/res/gzip_writer.h"
#include "h3/save/save_game.h"
#include "h3/ui/menu/hd_folders.h"
#include "h3/ui/menu/lobby.h"
#include "h3/save/save_read.h"
#include "h3/content/text.h"

namespace app {

namespace {
using h3::game::TextFileId;

// What newMap reads besides the game: the texts in the shapes the steps take (newmap_stand.cpp's Stand builds the
// same from the same loaders).
struct NewMapTexts {
    std::vector<std::string> general, canned, objectNames;
    std::vector<const char*> townNames;
    h3::map::QuestTexts quests;
    std::array<std::string, 10> terrains;
    bool ok = false;

    void Build(const h3::game::GameDatabase& db) {
        if (ok) return;
        const h3::game::GameTexts& t = db.texts;
        const h3::res::TextFileResource* gen = t.File(TextFileId::General).res;
        if (!gen) return;
        for (size_t i = 0; i < gen->text.Count(); ++i) general.push_back(gen->text.Line(i));
        for (const char* l : t.File(TextFileId::RandomTavern).lines) canned.push_back(l ? l : "");
        for (const char* l : t.File(TextFileId::AdvObjNames).lines) objectNames.push_back(l ? l : "");
        townNames = t.Table(h3::game::TextTableId::TownNames).a;
        quests.seerHut = &t.seerHut;
        quests.general = general;
        auto line = [&t](TextFileId id, size_t k) -> std::string {
            const auto& v = t.File(id).lines;
            return k < v.size() && v[k] ? v[k] : "";
        };
        for (size_t k = 0; k < 4; ++k) quests.primarySkills[k] = line(TextFileId::PrimaryStatNames, k);
        for (size_t k = 0; k < 7; ++k) quests.resources[k] = line(TextFileId::ResourceNames, k);
        for (size_t k = 0; k < 8; ++k) quests.playerColors[k] = line(TextFileId::PlayerColors, k);
        size_t at = 0;
        for (int b = 0; b < 11; ++b) at += size_t(h3::game::kArrayTextBlocks[b].count);
        for (size_t k = 0; k < 9; ++k) quests.directions[k] = line(TextFileId::ArrayText, at + k);
        at += 9;
        for (size_t k = 0; k < 10; ++k) terrains[k] = line(TextFileId::ArrayText, at + k);
        ok = true;
    }
};
// The texts of each game's database (two games in one process each have theirs: the texts point into the database).
std::map<const h3::game::GameDatabase*, NewMapTexts>& AllTexts() {
    static std::map<const h3::game::GameDatabase*, NewMapTexts> texts;
    return texts;
}
std::vector<std::string> g_newMapMessages;
}  // namespace

void App::ReleaseNewMapTexts() { AllTexts().erase(&data.early.db); }

// newMap's context: the game's tables, the texts in the steps' shapes, the library from earlySetup. It lives with the
// game (perWeek and the AI read it).
void App::BuildNewMapContext(int32_t currentPlayer) {
    NewMapTexts& g_texts = AllTexts()[&data.early.db];
    g_texts.Build(data.early.db);
    h3::map::NewMapGame& g = state.game;
    const h3::game::GameDatabase& db = data.early.db;
    newMapContext = std::make_unique<h3::map::NewMapContext>();
    h3::map::NewMapContext& ctx = *newMapContext;
    ctx.tables = &data.heroTables;
    ctx.levelConstants = &data.levelConstants;
    ctx.townConstants = &data.townConstants;
    // The Naga Bank of HD+ and SoD_SP, read once at start-up by the original: the table as read with the option in force now.
    if (!banksAsRead.empty()) {
        data.early.db.creatureBanks = banksAsRead;
        h3::game::ApplyNagaBankRules(data.early.db.creatureBanks);
    }
    ctx.banks = &db.creatureBanks;
    ctx.objectTypes = &db.objectTypes;
    ctx.townNames = &g_texts.townNames;
    h3::map::HeaderReadContext& hc = ctx.load.scenario.header;
    hc.contextFeatures = 0xF;
    hc.oldFormatText = g_texts.general.size() > 431 ? g_texts.general[431] : "";
    h3::map::MapObjectsReadContext& mo = ctx.load.map.objects;
    mo.templates.lods = &data.early.lods;
    mo.templates.mode = 3;
    mo.templates.types = &db.objectTypes;
    mo.templates.objectNames = &g_texts.objectNames;
    g_newMapMessages.clear();
    mo.templates.messages = &g_newMapMessages;
    mo.resources = &data.rc;
    // NewfullMap::read's and readMapObjects' incProgressBar(1): six segments of the loading bar.
    ctx.load.map.progress = mo.progress = [this] { ProgressBar(false); };
    mo.objects.resourceMode = 3;
    mo.objects.seerHut = &db.texts.seerHut;
    ctx.load.map.library = &data.early.library;
    ctx.questTexts = &g_texts.quests;
    ctx.cannedRumours = &g_texts.canned;
    ctx.general = &g_texts.general;
    ctx.terrainTexts = g_texts.terrains;
    ctx.humanPlayerName = h3::map::kHumanPlayerNameEng;
    ctx.currentPlayer = currentPlayer;
    ctx.activePlayer = true;
    ctx.messages = &g_newMapMessages;
    ctx.categoryStat = h3::play::CategoryStatCall(g, data.heroTables);
    // setSpecialRumour's frame left uninitialized by the original: pointers and other words that change from run to run
    // (re/notes/integration.md, Part 5), so two equal leaders, and with them another attempt and its draw, do not
    // happen there. Different values, the first player's the largest.
    ctx.uninitializedStats = [] {
        return std::optional<std::array<int32_t, 8>>(std::array<int32_t, 8>{8, 7, 6, 5, 4, 3, 2, 1});
    };
}

bool App::NewMap(const std::string& path, const std::string& name, const std::array<int32_t, 8>& heroFaces,
                 int gameVersion) {
    return NewMapWith(path, name, &heroFaces, gameVersion);
}

// newMap with its playerHeroFaces argument as the original passes it (doNewGame's tutorial arm passes NULL: no faces
// chosen; g_startingHeroOverrides keeps what it holds).
bool App::NewMapWith(const std::string& path, const std::string& name, const std::array<int32_t, 8>* heroFaces,
                     int gameVersion) {
    ModsBeforeGame();
    std::string dir = path;
    std::string full = DiskDir(dir.empty() ? "." : dir) + "\\" + name;  // "maps", a folder of it (HD's), "random_maps"
    h3::map::GzMapFile f;
    // Inlined here: TGzFile::TGzFile GOG 0x4d6c50 (GzMapFile's member initializers; Open opens it)
    // Inlined here: TGzFile::~TGzFile GOG 0x4d6d60 (f's reader at the scope's end)
    if (!f.Open(full)) {
        Log("newMap: cannot open " + full);
        return false;  // TGzFile::TOpenFailure
    }
    h3::map::NewMapGame& g = state.game;
    // The setup options the lobby edited are the game's (game::m_setup): newMap reads them there.
    h3::play::SetSetupOptions(state, lobby.setup);
    // setupOrigData's fields outside the shared model (the lobby's begin ran it just before).
    h3::play::ApplyOrigData(lobby.origData, state);
    // The lobby's globals newMap reads: g_newMapStartingBonus GOG 0x69fbf8 (the bonus each seat chose) and
    // g_startingHeroOverrides 0x69fb24 (the heroes chosen; also newMap's playerHeroFaces argument).
    g.lobbyBonus = lobby.newMapStartingBonus;
    g.start.lobbyHeroes = heroFaces ? *heroFaces : lobby.startingHeroOverrides;
    BuildNewMapContext(lobby.currentPlayer);
    h3::map::NewMapContext& ctx = *newMapContext;
    // SoD_SP's LoHook on game::newMap's entry (0x4bfb30, FUN_1000dee0) clears g_buildAllBuildings (ENG 0x6aaac4) too;
    // the rest of it is in map::NewMap (SodSpResetOnGameStart).
    if (h3::mod::SodSpLoaded()) buildAllBuildings = 0;
    int r = 0;
    {
        // ADV-F10a: the appends past a list (a 49th town, a ninth hero of one colour) over the records the lobby's
        // playerData::init left in state.rest.
        const h3::play::ScopedStateRecords records(state);
        r = h3::map::NewMap(f, heroFaces, gameVersion, g, ctx);
    }
    for (const std::string& m : g_newMapMessages) Log("newMap message: " + m);
    if (r != 0) {
        Log(std::string("newMap not reproduced: ") + (ctx.failedStep ? ctx.failedStep : "?") + " (" + full + ")");
        h3::ui::screens::NormalDialogArgs a;
        a.text = h3::content::CoreGameText("newGame.mapNotSupported",
                                           {{"step", ctx.failedStep ? ctx.failedStep : "?"}});
        RunNormalDialog(a);
        gameReady = false;
        return true;  // the file opened: the original's newMap returns 1
    }
    // GF-IO-26: newMap's records past m_eventRecords' poisoned block (an earlier load's negative record count): the
    // original's heap is corrupt from there on - refused as newMap's undefined step.
    if (h3::play::NewMapRecords(state) != 0) {
        Log("newMap not reproduced: its records pushed past m_eventRecords' poisoned block (" + full + ")");
        h3::ui::screens::NormalDialogArgs a;
        a.text = h3::content::CoreGameText("newGame.mapNotSupported", {{"step", "clearEventRecords' block"}});
        RunNormalDialog(a);
        gameReady = false;
        return true;
    }
    // HD.SoD's LoHook 0x4c02aa (newMap(path) +0xca, handler 0x0103bd00): game::clearEventRecords once more after
    // newMap(stream) - newMap's own records (the shroud, show-hero and placement records) are gone before play.
    if (h3::mod::Current().hd.sodNewMapClearRecords) {
        h3::map::ClearNewMapRecords(g);
        h3::mod::NoteChange("HD.SoD: newMap's records cleared");
    }
    h3::play::ResetObjectExtras(state);
    gameReady = true;
    ++gamesMade;
    RecordNewGame();
    Log("newMap: " + full + " (" + std::to_string(g.map.map.objects.objects.size()) + " objects, " +
        std::to_string(g.towns.size()) + " towns)");
    // what the HD / SoD_SP options changed so far (h3::mod::NoteChange): the log shows the options act
    if (modsDriveOptions)
        for (const auto& [what, count] : h3::mod::Changes()) Log("options changed: " + what + " x" + std::to_string(count));
    return true;
}

// game::loadGame(filename, 0, 0) 0x4bf330: the saved game (gzip) into the shared state (play::LoadIntoState: game::load
// and the map's templates and sprites). The lobby sets the seats afterwards.
void App::LoadGame(const std::string& filename) {
    gameReady = false;
    ModsBeforeGame();
    // SoD_SP's LoHook on game::loadGame's entry (0x4beff0, FUN_1000e020): its locks, features and save version reset.
    // It also clears g_buildAllBuildings (ENG 0x6aaac4; the original clears it in resetGame only).
    if (h3::mod::SodSpLoaded()) {
        h3::mod::SodSpResetOnGameStart(h3::mod::SodSpSessionState());
        buildAllBuildings = 0;
    }
    // game::setupOrigData GOG 0x4bf1a0 first (its hero::initialize draws on rand), then g_gameOver cleared.
    {
        h3::map::OrigData d;
        h3::map::SetupOrigData(state.game.map.scenario, state.game.heroes, d, world.General(12), data.heroTables,
                               state.game.rng);
        h3::play::ApplyOrigData(d, state);
        lobby.origData = d;
    }
    state.gameOver = 0;
    std::string full = filename;
    if (full.find('\\') == std::string::npos && full.find('/') == std::string::npos)
        full = opt.userDir + "\\games\\" + filename;
    FILE* f = std::fopen(HdFile(full).c_str(), "rb");
    if (!f) {
        Log("loadGame: cannot open " + full);
        return;
    }
    std::vector<uint8_t> bytes;
    uint8_t buf[65536];
    for (size_t n; (n = std::fread(buf, 1, sizeof buf, f)) > 0;) bytes.insert(bytes.end(), buf, buf + n);
    std::fclose(f);
    // Cleared once the file opened, before game::load (the lists the save does not hold): loadGame's
    // m_monsterIdentifiers (with the monolith, whirlpool and gate pools ours rebuilds after the load) and
    // NewfullMap::load's m_scenarioTowns (+0x94).
    state.game.map.map.objects.monsterIds.clear();
    state.game.map.map.objects.townSetups.clear();
    h3::save::LoadContext lc;
    for (size_t p = 0; p < 8; ++p) lc.previousHuman[p] = state.game.players[p].human;
    lc.objectTypes = &data.early.db.objectTypes;
    lc.tables = &data.heroTables;
    // NewfullMap::load's and loadMapObjects' incProgressBar(1): seven segments of the loading bar.
    int segments = 0;
    lc.read.progress = [&] {
        ++segments;
        ProgressBar(false);
    };
    h3::play::MapResources mr;
    mr.library = &data.early.library;
    mr.sprites = &data.rc;
    h3::save::SaveGameState partial;  // GF-IO-27: the game object as the plain game's failed read left it
    // wzx_HW's HiHook on game::load 0x4bca60 (HW_SOD.dll 0x10004b50): Quick Combat on before the original reads.
    if (h3::mod::HdPlus()) {
        h3::mod::NoteChange("wzx_HW: Quick Combat on after a load");
        data.early.startup.prefs.config.quickCombat = 1;
    }
    int r = h3::play::LoadIntoState(bytes.data(), bytes.size(), state, lc, mr, &partial);
    // The plain game's read of this file (the dialect fallback below is ours): its draws stand after a failure.
    const int32_t failedDraws = r != 0 && r != h3::save::kNotReproduced ? h3::save::LoadRandCalls(lc.read) : 0;
    const int plainResult = r;
    const h3::save::LoadContext plainContext = lc;
    std::vector<uint8_t> afterGame;  // HD's tail and the mod version's chunk (docs/save-extension.md)
    if (r == 0) {
        h3::res::GzReader gz;
        gz.OpenMemory(bytes.data(), bytes.size());
        const std::vector<uint8_t>& plain = gz.Data();
        if (lc.read.consumed < plain.size()) afterGame.assign(plain.begin() + ptrdiff_t(lc.read.consumed), plain.end());
    }
    if (r != 0) {
        // A save written by the game with HD Mod and SoD_SP (the test saves): their dialect read and written
        // back plain (what the diff tests do with these saves), then game::load. Not the original's: the plain game
        // refuses these files.
        h3::res::GzReader gz;
        gz.OpenMemory(bytes.data(), bytes.size());
        h3::save::SaveGameState hd;
        std::string err;
        if (h3::save::ReadSavedGame(gz.Data().data(), gz.Data().size(), h3::save::SaveDialect::HdSodSp, hd, nullptr,
                                    &err) == 0) {
            hd.sodSpCounts = false;
            // SoD_SP's header version says "dword counts": with byte counts the next save has the original's, else SoD_SP
            // (and ours with it on) could not read that save
            constexpr int32_t kSodHeaderVersion = 0x1c;
            if (hd.mapInfo.Version() == h3::save::kSodSpHeaderVersion) hd.mapInfo.SetI32(0, kSodHeaderVersion);
            afterGame = std::move(hd.hdTail);
            hd.hdTail.clear();
            struct Memory : h3::save::SaveFile {
                std::vector<uint8_t> data;
                int32_t Write(const void* p, int32_t n) override {
                    data.insert(data.end(), static_cast<const uint8_t*>(p), static_cast<const uint8_t*>(p) + n);
                    return n;
                }
            } plain;
            if (h3::save::SaveGame(hd, plain) == 0) {
                h3::save::LoadContext lc2;
                for (size_t p = 0; p < 8; ++p) lc2.previousHuman[p] = lc.previousHuman[p];
                lc2.objectTypes = lc.objectTypes;
                lc2.tables = lc.tables;
                // A second read of the same file (ours): the segments the first one lit are not lit again.
                int skip = segments;
                lc2.read.progress = [this, skip]() mutable {
                    if (skip > 0) --skip;
                    else ProgressBar(false);
                };
                r = h3::play::LoadSaveData(plain.data.data(), plain.data.size(), state, lc2, mr);
                if (r == 0) Log("loadGame: an HD Mod / SoD_SP save, read as the plain game's");
                lc = std::move(lc2);
            }
        }
    }
    // GF-IO-27: game::loadGame ignores game::load's result: after a plain read that failed (-1; the dialect fallback
    // did not take the file either) the game goes on with the partial game object (beginSavedGame, then the
    // adventure map). game::load returned before its tail, so the draws are the read's own (GF-IO-25: the objects'
    // random(0, 255) and the quests' rand() it made) and the shipyards and terrain statistics stay the previous
    // game's (play::GoOnAfterFailedLoad).
    bool partialGame = false;
    if (r != 0 && plainResult == -1) {
        lc = plainContext;
        r = h3::play::GoOnAfterFailedLoad(partial, lc, state, mr);
        partialGame = r == 0;
        if (r != 0) lc.error = "the partial game after a failed load (" + plainContext.error + ")";
    }
    if (r != 0) {
        // GF-IO-25: the draws the original made while it read (the objects' random(0, 255), the quests' rand()) stay
        // made after a load that fails (nothing reseeds before the next game's setup); a load not reproduced is not.
        constexpr int32_t kObjectDrawMax = 255;  // loadMapObjects' random(0, 255)
        for (int32_t k = failedDraws; k > 0; --k) state.game.rng.Range(0, kObjectDrawMax);
        Log("loadGame failed (" + std::to_string(r) + "): " + lc.error);
        h3::ui::screens::NormalDialogArgs a;
        a.text = h3::content::CoreGameText("newGame.saveNotSupported", {{"error", lc.error}});
        RunNormalDialog(a);
        return;
    }
    if (partialGame) Log("loadGame: game::load failed (" + plainContext.error + "); the game goes on with what it read");
    // oor-close-player: a saved current player outside 0..7 (SavedGameHeader::m_currentPlayer, an int game::load puts
    // into g_netLocalGamePos unchecked). The original runs on with g_currentPlayer = &m_players[cur] laid over the game
    // object, but advManager::open (GOG 0x406fd0) draws a player-indexed sprite of eight frames with frame cur before
    // the first turn goes on - drawAdventureMapGems' gems (the single player's g_localGamePos), the bottom view's crest,
    // showComputerScreen's or waitForPlayer's flag (the hot seat): CSprite::Draw reads s[0]->f[cur] past the frames'
    // eight-entry heap array, unknown memory. In a single scenario the original faults there (CSpriteFrame::Draw GOG
    // 0x47c574) or first in updateHeroLocator over an overlaid hero id, for every value tried: ours refuses such a load
    // as that crash. In a hot seat many values survive the read (the frame pointer lands on readable heap) and the
    // game plays on with the overlaid record, through nextPlayer into the overlaid players' AI turns. That logic is
    // modelled in h3/play (h3/map/overlaid_player.h: nextPlayer, doNewTurn, the event checks, getName's turn text,
    // diff-tested by Diff_E2E_OorPlayer, re/notes/oor-player.md), but every such load reads unknown memory first - the
    // hot seat's "player's turn" box draws the record's flag (frame cur), showComputerScreen the crest - so ours
    // refuses the load there, as the out-of-range rule has it for a read of machine-dependent memory.
    if (state.currentPlayer < 0 || state.currentPlayer > 7) {
        Log("loadGame refused: the saved current player " + std::to_string(state.currentPlayer) +
            " is outside 0..7 (the open draws its frame of an eight-frame sprite: unknown memory)");
        h3::ui::screens::NormalDialogArgs a;
        a.text = h3::content::CoreGameText("newGame.savePlayerOutOfRange", {{"player", state.currentPlayer}});
        RunNormalDialog(a);
        return;
    }
    // The draws game::load makes besides the save's bytes, in its order: NewfullMap::loadMapObjects GOG 0x504b70 resizes
    // the objects with a default CObject (its constructor draws random(0, 255) once) and gives each object its animation
    // offset random(0, 255), then the seer huts' and quest guards' type_quest constructors (GOG 0x56cb80) call rand()
    // once each (the value is overwritten by the read).
    if (!partialGame || lc.read.objectRandCalls != 0) {
        // A failed load that got past loadMapObjects made its draws whole (a failure inside it is refused).
        // rng: GOG 0x504f31 (the default CObject's draw)
        state.game.rng.Range(0, 255);
        // rng: GOG 0x504fda
        for (h3::map::MapObject& o : state.game.map.map.objects.objects) o.random = uint8_t(state.game.rng.Range(0, 255));
    }
    // rng: GOG 0x574bb4 (type_quest's constructor in the legacy TSeerHut::load (and 0x56cbc1 for the other quests))
    for (int32_t q = 0; q < lc.read.questRandCalls; ++q) state.game.rng.Next();
    // game::load's applySavedGameHeader (inlined in game::load GOG 0x4bcda0): g_game->m_playerDisabled, g_netLocalGamePos
    // = the saved current player and g_wasHuman = the saved human flags. The single-player lobby's beginSavedGame seats
    // the human on g_netLocalGamePos after the load (it was left at the previous value: the saving player's side of a save
    // became a computer and its first turn refused).
    // A header that failed was not applied: the globals keep their values (GF-IO-27).
    if (lc.headerApplied) {
        lobby.playerDisabled = state.game.isDead;
        lobby.netLocalGamePos = state.currentPlayer;
        for (size_t p = 0; p < 8; ++p) lobby.wasHuman[p] = int32_t(lc.humanFlags[p]);
    }
    if (state.game.campaign) CampaignStateFromRecord();  // the game's SCampaign is h3_game's campaignState
    if (!partialGame) TakeSaveTail(afterGame);
    BuildNewMapContext(state.currentPlayer);
    loadedGame = true;
    gameReady = true;
    ++gamesMade;
    if (startTurnOf >= 0)
        for (size_t p = 0; p < startTurnSelected.size(); ++p) startTurnSelected[p] = {state.game.players[p].currentHero, state.game.players[p].currentTown};
    RecordLoadedGame(full);
    Log("loadGame: " + full + " (version " + std::to_string(lc.version) + ", current player " +
        std::to_string(state.currentPlayer) + ", " + std::to_string(state.game.map.map.objects.objects.size()) +
        " objects, " + std::to_string(lc.read.questRandCalls) + " quests)");
}

// saveGame(campaignWinMode) GOG 0x418160 (advmgr.cpp): the humans counted for the suffix (".GM<n>"; ".CGM" in a
// campaign), the load/save window in its save mode (the name: g_saveGameName), then game::saveGame with the suffix
// added and the "game saved" message. Outside a won campaign scenario the adventure screen's buttons are disabled
// around it and the screen redrawn after the window (advSave: the screen's while it is open).
// not ported: g_saveGameRequested 0x697774 - written only; the network game reads it.
bool App::SaveGame(bool campaignWinMode) {
    h3::map::NewMapGame& g = state.game;
    bool result = false;
    int humanCount = 0;
    if (!campaignWinMode) {
        if (advSave.buttons) advSave.buttons(false);  // advManager::disableButtons GOG 0x41a2e0
        for (size_t i = 0; i < 8; ++i)
            // Inlined here: game::isHuman GOG 0x4ce940 (i is 0..7: no clamp).
            if (!g.isDead[i] && g.players[i].human) ++humanCount;  // !m_playerDisabled[i] && isHuman(i)
    }
    SetPointer(0, 1);  // mouseManager::setPointer(0, ADVENTURE_SET)
    char suffix[32];
    if (lobby.inCampaign)
        std::snprintf(suffix, sizeof suffix, ".CGM");
    else
        std::snprintf(suffix, sizeof suffix, ".GM%d", humanCount);
    lobby.saveGameSuffix = suffix;
    // The save window's constructor reads getCurrentScenario()->m_completed only in a campaign (g_inCampaign).
    lobby.campaignScenarioCompleted = lobby.inCampaign && CampaignMapScored();
    {
        // TSingleSelectionWindow::TSingleSelectionWindow GOG 0x579960 (2: the save mode), doModal, and
        // ~TSingleSelectionWindow GOG 0x583b40: LobbyWindow.
        // The window backs up and edits game::m_setup (LobbyGame::setup in the model): the game's own first.
        lobby.setup = GameSetup();
        lobby.hdSaveDay = h3::ui::menu::HdDayName({g.date.month, g.date.week, g.date.day});
        h3::ui::menu::LobbyWindow w(lobbyWorld, h3::ui::menu::LobbyWindow::kSaveGame);
        // The window's constructor set g_newMapStartingBonus GOG 0x69fbf8 to 3 and g_startingHeroOverrides GOG
        // 0x69fb24 to -1 for every seat: one global each in the original, mirrored in the game's model (a won
        // campaign scenario's save showed the image's ints 3 against the briefing's memset bytes the game held).
        g.lobbyBonus = lobby.newMapStartingBonus;
        g.start.lobbyHeroes = lobby.startingHeroOverrides;
        w.DoModal(false);
    }
    if (!campaignWinMode && advSave.redraw) advSave.redraw();  // advManager::redrawAdvScreen(1, 0)
    if (!lobby.saveGameName.empty()) {
        lobby.saveGameName += lobby.saveGameSuffix;
        // CHourGlass hourGlass(1) GOG 0x557f80 around game::saveGame, hourGlass.stop() GOG 0x557fc0 after it: the
        // mouse thread's busy pointer, then the adventure set's frame 0 (parity P2 finding F6: a closed "saved"
        // message restored the busy frame).
        h3::ui::HourGlass hourGlass;
        h3::ui::StartHourGlass(hourGlass, true, mouseThread, *this);
        if (h3::ui::menu::HdFoldersOn()) saveDir = lobby.folders.Directory("games");
        savingByWindow = true;
        result = WriteSavedGame(lobby.saveGameName, g.tutorial, campaignWinMode, true, false);
        savingByWindow = false;
        saveDir = "games";
        h3::ui::StopHourGlass(hourGlass, mouseThread, *this);
        if (result) {
            // strtok(g_saveGameName, "."): the name up to its first dot after any leading dots.
            std::string& n = lobby.saveGameName;
            const size_t first = n.find_first_not_of('.');
            if (first != std::string::npos && n.find('.', first) != std::string::npos) n.resize(n.find('.', first));
            const std::string format = data.general.size() > 351 ? data.general[351] : "";  // GAME_SAVED_FORMAT
            char text[100 + 512];
            std::snprintf(text, sizeof text, format.c_str(), n.c_str());
            h3::ui::screens::NormalDialogArgs a;
            a.text = text;
            NormalDialog(a);
        }
    }
    if (!campaignWinMode && advSave.buttons) advSave.buttons(true);  // advManager::enableButtons GOG 0x41a3a0
    if (result && recorder) recorder->Saved(lastSaved, true);  // once its message is closed: none of it is play
    return result;
}

// game::saveGame(filename, determineSuffix, campaignWinMode, compressIt, xferFile) GOG 0x4beea0: the hero demobilized
// (outside a won campaign scenario), the name with its suffix when asked (".CGM" in a campaign, ".TGM" in the tutorial,
// ".GM<g_numHumanPlayers>"), the file in games\ (or DATA\ for a transfer) remembered as the game's save name unless it
// is one of the two automatic names (texts 77, 109), then game::save into a gzip stream ("wb6+", or "wb0+").
// not ported: CTimer (the save's timing: the log only).
bool App::WriteSavedGame(const std::string& filename, bool determineSuffix, bool campaignWinMode, bool compressIt,
                         bool xferFile, HeldSave* memory) {
    if (!campaignWinMode && advSave.demobilize) advSave.demobilize();  // advManager::demobilizeCurrHero(0, 1)
    if (lobby.inCampaign) SyncCampaignRecord();  // the save holds the game's SCampaign
    std::string saveName;
    if (determineSuffix) {
        std::string base = filename;
        const size_t first = base.find_first_not_of('.');
        if (first != std::string::npos && base.find('.', first) != std::string::npos) base.resize(base.find('.', first));
        if (lobby.inCampaign)
            saveName = base + ".CGM";
        else if (state.game.tutorial)
            saveName = base + ".TGM";
        else
            saveName = base + ".GM" + std::to_string(lobby.numHumanPlayers);
    } else {
        saveName = filename;
    }
    std::string fullPath;
    if (xferFile) {
        fullPath = opt.userDir + "\\DATA\\" + saveName;
    } else {
        fullPath = DiskDir(saveDir) + "\\" + saveName;
        const std::string autosave = data.general.size() > 77 ? data.general[77] : "";
        const std::string exitSave = data.general.size() > 109 ? data.general[109] : "";
        if (_strnicmp(saveName.c_str(), autosave.c_str(), 8) != 0 && _strnicmp(saveName.c_str(), exitSave.c_str(), 8) != 0)
            state.rest.saveName = filename.substr(0, 350);  // strcpy(m_saveFileName, filename)
    }
    if (memory && viewer.player && viewer.player->SkipsSaves()) {
        memory->path.clear(), memory->bytes.clear();
        return true;
    }
    CreateDirectoryA(opt.userDir.c_str(), nullptr);
    CreateDirectoryA((opt.userDir + (xferFile ? "\\DATA" : "\\games")).c_str(), nullptr);
    h3::res::GzWriter gz;
    // Inlined here: TGzFile::TGzFile GOG 0x4d6c50 (the gz file's member initializers; Open opens it)
    const char* mode = compressIt && !(viewer.player && viewer.player->SkipsSaves()) ? "wb6+" : "wb0+";
    if (memory ? !gz.OpenMemory(mode) : !gz.Open(fullPath, mode)) {
        // TGzFile::TOpenFailure: general text 10 with the name.
        const std::string format = data.general.size() > 10 ? data.general[10] : "";
        h3::ui::screens::NormalDialogArgs a;
        a.text = h3::ui::screens::Format1(format.c_str(), filename.c_str());
        NormalDialog(a);
        return false;
    }
    h3::save::GzSaveFile f(gz);
    // Inlined here: game::save GOG 0x4be3f0 (h3::play::SaveFromState -> h3::save::SaveGame, its full port)
    const int r = h3::play::SaveFromState(state, f);
    if (r == 0) {
        const std::vector<uint8_t> tail = SaveTailToWrite(xferFile);
        if (!tail.empty()) f.Write(tail.data(), int32_t(tail.size()));
    }
    gz.Close();
    if (memory) memory->path = fullPath, memory->bytes = gz.Data();
    if (!memory) lastSaved = fullPath;
    // One held in memory is told now too: written later, it is still the save of this place.
    if (recorder && r == 0 && !xferFile && !savingByWindow) recorder->Saved(fullPath, false, memory ? &memory->bytes : nullptr);
    if (viewer.player && !memory && r == 0 && !xferFile) viewer.player->GameSaved(saveName);
    Log(std::string(memory ? "held the save " : "saved the game to ") + fullPath + " (result " + std::to_string(r) + ")");
    if (r != 0) Log("game::save not reproduced: the file is incomplete");
    return true;
}

bool App::WriteHeldSave(const HeldSave& held) {
    if (held.path.empty()) return true;
    std::ofstream out(held.path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(held.bytes.data()), std::streamsize(held.bytes.size()));
    out.close();
    Log((out ? "wrote the held save " : "could not write the held save ") + held.path);
    return bool(out);
}

// TObjectTypeTable::load("objects.txt"): the records the generator and findObjectType read, parsed once.
const ObjectsTable& App::Objects() {
    if (!objects_.tried) {
        objects_.tried = true;
        h3::res::TextFileResource* text = h3::res::LoadTextFileCached(data.rc, "objects.txt");
        objects_.ok = text && h3::map::ParseObjectTypeTable(text->text, objects_.records, objects_.images, data.early.lods, 3) == 0;
    }
    return objects_;
}

namespace {
constexpr char kLobbySection[] = "Lobby", kScenarioSettings[] = "RandomMapSettings";
std::string TemplatesFolder(const std::string& gameDir) { return gameDir + "\\_HD3_Data\\Templates"; }
bool ReadBytes(const std::string& path, std::vector<uint8_t>& out) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}
void ToLocalDate(std::array<int, 5>& d) {
    SYSTEMTIME utc{};
    utc.wYear = WORD(d[0]), utc.wMonth = WORD(d[1]), utc.wDay = WORD(d[2]), utc.wHour = WORD(d[3]), utc.wMinute = WORD(d[4]);
    FILETIME file, local;
    SYSTEMTIME here;
    if (SystemTimeToFileTime(&utc, &file) && FileTimeToLocalFileTime(&file, &local) && FileTimeToSystemTime(&local, &here))
        d = {here.wYear, here.wMonth, here.wDay, here.wHour, here.wMinute};
}
}  // namespace

// HD_SOD 0x010bc190 of the map's title: the name of its folder of saves, or the beginning of the saves' names.
std::string App::DaySavePlace(bool folders) const {
    const std::string title = h3::ui::menu::HdFileName(state.game.map.header.name);
    return h3::ui::menu::HdTitleInPath(title, folders, lobby.networkDefaultName, ToLocalDate);
}

// HD_SOD 0x010bda90's part for the save window.
std::string App::OwnSaveFolder() {
    const std::string& title = state.game.map.header.name;
    if (title.empty()) return {};
    const std::string folder = h3::ui::menu::HdTitleInPath(title, true, lobby.networkDefaultName, ToLocalDate);
    std::error_code ec;
    std::filesystem::create_directories(opt.userDir + "\\games\\" + folder, ec);
    h3::mod::NoteChange("HD.Misc.TournamentSaver");
    return folder;
}

// HD_SOD 0x010bd1a0("GAME_BEGIN", 0).
void App::SaveGameBegin() {
    if (h3::ui::menu::HdFoldersOn()) {
        saveDir = "games\\" + DaySavePlace(true);
        std::error_code ec;
        std::filesystem::create_directories(opt.userDir + "\\" + saveDir, ec);
    }
    if (WriteSavedGame("GAME_BEGIN", true, true, true, false)) h3::mod::NoteChange("HD.Misc.TournamentSaver");
    saveDir = "games";
}

// HD_SOD 0x010bc9d0 after nextPlayer's autosave (0x4c6dce): a copy of it for every day, named by the map.
void App::CopyDaySave(const std::string& autosave) {
    const std::string suffix = lobby.inCampaign ? ".CGM" : state.game.tutorial ? ".TGM" : ".GM" + std::to_string(lobby.numHumanPlayers);
    const std::string games = opt.userDir + "\\games\\";
    constexpr int kHotSeat = 3;
    const auto& calendar = state.game.date;
    const std::string copy = games + h3::ui::menu::HdDayCopyPath(
        state.game.map.header.name, h3::mod::Current().hd.mapFolders /* without scenarioSetup too, as HD */,
        lobby.netProtocol == kHotSeat, lobby.networkDefaultName, {calendar.month, calendar.week, calendar.day}, suffix, ToLocalDate);
    std::error_code ec;
    std::filesystem::create_directories(copy.substr(0, copy.rfind('\\')), ec);
    if (CopyFileA((games + autosave + suffix).c_str(), copy.c_str(), FALSE)) h3::mod::NoteChange("HD.Misc.TournamentSaver");
    else Log("the day's save: cannot copy to " + copy);
}

// HD_SOD 0x010c0660's search: the folders with an rmg.txt.
std::vector<std::string> App::HdTemplates() {
    std::vector<std::string> names;
    const std::string folder = TemplatesFolder(opt.gameDir);
    WIN32_FIND_DATAA found;
    HANDLE h = FindFirstFileA((folder + "\\*").c_str(), &found);
    if (h == INVALID_HANDLE_VALUE) return names;
    do {
        const std::string name = found.cFileName;
        if (!(found.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || name[0] == '.') continue;
        if (GetFileAttributesA((folder + "\\" + name + "\\rmg.txt").c_str()) != INVALID_FILE_ATTRIBUTES) names.push_back(name);
    } while (FindNextFileA(h, &found));
    FindClose(h);
    return names;
}

void App::ReadRmgTable(const std::string& templateName, h3::res::TextTable& table) {
    std::vector<uint8_t> file;
    if (!templateName.empty()) {
        if (ReadBytes(TemplatesFolder(opt.gameDir) + "\\" + templateName + "\\rmg.txt", file)) table.Parse(file.data(), file.size());
        else Log("the template " + templateName + " has no rmg.txt");
    } else if (const h3::res::TextTableResource* own = h3::res::LoadTextTable(data.rc, "rmg.txt")) {
        table = own->table;
    }
}

std::vector<int32_t> App::LoadScenarioSettings() {
    char text[256];
    GetPrivateProfileStringA(kLobbySection, kScenarioSettings, "", text, sizeof text,
                             DataFileToRead(opt.userDir, "h3_game.ini").c_str());
    std::vector<int32_t> values;
    std::istringstream in(text);
    for (int32_t v; in >> v;) values.push_back(v);
    return values;
}

void App::SaveScenarioSettings(const std::vector<int32_t>& settings) {
    std::string text;
    for (int32_t v : settings) text += (text.empty() ? "" : " ") + std::to_string(v);
    const std::string path = DataFileToUpdate(opt.userDir, "h3_game.ini");
    std::vector<uint8_t> old;
    ReadBytes(path, old);
    const std::string changed = SetIniValues(std::string(old.begin(), old.end()), kLobbySection, {{kScenarioSettings, text}});
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << changed;
    if (!f) Log("the scenario window's settings: cannot write " + path);
}

std::tm App::UtcNow() {
    const time_t now = timeSeconds ? time_t(timeSeconds()) : time(nullptr);
    std::tm utc{};
    gmtime_s(&utc, &now);
    return utc;
}

// TRandomMapRequest::generate 0x54c090 over h3/rmg: the map written into <user>\random_maps (the lobby's path is
// relative to the game folder; generated maps are ours). The seed is time() as in the original's constructor; the
// generator draws from the game's RNG (the CRT rand the lobby also uses).
int App::GenerateRandomMap(h3::rmg::GeneratorRequest& request, const std::string& path, h3::rmg::ProgressBar* progress) {
    static struct RmgData {
        h3::res::TextTableResource* rmg = nullptr;
        h3::res::TextTableResource* randTrn = nullptr;
        h3::rmg::GeneratorData data;
        bool tried = false, ok = false;
    } rd;
    if (!rd.tried) {
        rd.tried = true;
        rd.rmg = h3::res::LoadTextTable(data.rc, "rmg.txt");
        rd.randTrn = h3::res::LoadTextTable(data.rc, "rand_trn.txt");
        const ObjectsTable& objects = Objects();
        const h3::game::GameDatabase& db = data.early.db;
        if (rd.rmg && rd.randTrn && objects.ok) {
            rd.data.rmgTxt = &rd.rmg->table;
            rd.data.randTrnTxt = &rd.randTrn->table;
            rd.data.objectsTxt = &objects.records;
            rd.data.images = &objects.images;
            rd.data.objectTypes = &db.objectTypes;
            rd.data.creatures = &db.creatures;
            rd.data.spells = &db.spells;
            rd.data.heroes = &db.heroes;
            rd.data.artifacts = &db.artifacts;
            rd.ok = true;
        }
    }
    if (!rd.ok) {
        Log("the random map generator's data (rmg.txt, rand_trn.txt, objects.txt) did not load");
        return 3;
    }
    std::string rel = path;
    const std::string prefix = "random_maps\\";
    if (rel.compare(0, prefix.size(), prefix) == 0) rel = rel.substr(prefix.size());
    CreateDirectoryA(opt.userDir.c_str(), nullptr);
    CreateDirectoryA((opt.userDir + "\\random_maps").c_str(), nullptr);
    const std::string full = opt.userDir + "\\random_maps\\" + rel;
    int32_t seed = timeSeconds ? timeSeconds() : int32_t(time(nullptr));
    if (h3::mod::Current().hd.randomMapRules) {  // HD+'s own seed
        static h3::Random own;
        seed = h3::rmg::HdPlusMapSeed(UtcNow(), GetTickCount(), own);
        h3::mod::NoteChange("HD+: the seed of a random map");
    }
    // HD.File.RMG: the chosen template's rmg.txt for this map.
    h3::res::TextTable chosen;
    rd.data.rmgTxt = &rd.rmg->table;
    if (!request.hd.templateName.empty()) {
        ReadRmgTable(request.hd.templateName, chosen);
        rd.data.rmgTxt = &chosen;
    }
    const h3::rmg::GenerateResult r = h3::rmg::GenerateRandomMap(request, rd.data, seed, state.game.rng, full, nullptr, progress);
    Log("TRandomMapRequest::generate " + full + " (seed " + std::to_string(seed) + "): " + std::to_string(int(r)));
    return int(r);
}

}  // namespace app
