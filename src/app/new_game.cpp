// The lobby's hand-over to the game: game::newMap(path, name, heroFaces, version) 0x4c0520 (TGzFile over path\name,
// then the ported newMap, h3/map/newmap.h), game::loadGame and TRandomMapRequest::generate on our code.
#include <cstdio>
#include <ctime>
#include <map>
#include <memory>

#include "app/app.h"
#include "app/win.h"
#include "h3/map/h3m_io.h"
#include "h3/map/h3m_library.h"
#include "h3/res/loader.h"
#include "h3/map/newmap.h"
#include "h3/play/game_calls.h"
#include "h3/play/game_state.h"
#include "h3/res/gzip.h"
#include "h3/res/gzip_writer.h"
#include "h3/save/save_game.h"
#include "h3/ui/menu/lobby.h"
#include "h3/save/save_read.h"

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
    // setSpecialRumour's frame left uninitialized by the original (any value is the original's): zeros.
    ctx.uninitializedStats = [] { return std::optional<std::array<int32_t, 8>>(std::array<int32_t, 8>{}); };
}

bool App::NewMap(const std::string& path, const std::string& name, const std::array<int32_t, 8>& heroFaces,
                 int gameVersion) {
    return NewMapWith(path, name, &heroFaces, gameVersion);
}

// newMap with its playerHeroFaces argument as the original passes it (doNewGame's tutorial arm passes NULL: no faces
// chosen; g_startingHeroOverrides keeps what it holds).
bool App::NewMapWith(const std::string& path, const std::string& name, const std::array<int32_t, 8>* heroFaces,
                     int gameVersion) {
    std::string dir = path;
    const std::string mapsDir = opt.mapsDir.empty() ? opt.gameDir + "\\maps" : opt.mapsDir;
    std::string full = (_stricmp(dir.c_str(), "maps") == 0 ? mapsDir : opt.userDir + "\\" + dir) + "\\" + name;
    h3::map::GzMapFile f;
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
    const int r = h3::map::NewMap(f, heroFaces, gameVersion, g, ctx);
    for (const std::string& m : g_newMapMessages) Log("newMap message: " + m);
    if (r != 0) {
        Log(std::string("newMap not reproduced: ") + (ctx.failedStep ? ctx.failedStep : "?") + " (" + full + ")");
        h3::ui::screens::NormalDialogArgs a;
        a.text = "This map is not supported yet by the reimplementation (newMap: " +
                 std::string(ctx.failedStep ? ctx.failedStep : "?") + ").";
        RunNormalDialog(a);
        gameReady = false;
        return true;  // the file opened: the original's newMap returns 1
    }
    h3::play::ResetObjectExtras(state);
    gameReady = true;
    ++gamesMade;
    Log("newMap: " + full + " (" + std::to_string(g.map.map.objects.objects.size()) + " objects, " +
        std::to_string(g.towns.size()) + " towns)");
    return true;
}

// game::loadGame(filename, 0, 0) 0x4bf330: the saved game (gzip) into the shared state (play::LoadIntoState: game::load
// and the map's templates and sprites). The lobby sets the seats afterwards.
void App::LoadGame(const std::string& filename) {
    gameReady = false;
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
    FILE* f = std::fopen(full.c_str(), "rb");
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
    h3::play::MapResources mr;
    mr.library = &data.early.library;
    mr.sprites = &data.rc;
    int r = h3::play::LoadIntoState(bytes.data(), bytes.size(), state, lc, mr);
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
                r = h3::play::LoadSaveData(plain.data.data(), plain.data.size(), state, lc2, mr);
                if (r == 0) Log("loadGame: an HD Mod / SoD_SP save, read as the plain game's");
                lc = std::move(lc2);
            }
        }
    }
    if (r != 0) {
        Log("loadGame failed (" + std::to_string(r) + "): " + lc.error);
        h3::ui::screens::NormalDialogArgs a;
        a.text = "This saved game cannot be loaded by the reimplementation yet: " + lc.error;
        RunNormalDialog(a);
        return;
    }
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
        a.text = "This saved game cannot be loaded: its current player " + std::to_string(state.currentPlayer) +
                 " is outside 0..7.";
        RunNormalDialog(a);
        return;
    }
    // The draws game::load makes besides the save's bytes, in its order: NewfullMap::loadMapObjects GOG 0x504b70 resizes
    // the objects with a default CObject (its constructor draws random(0, 255) once) and gives each object its animation
    // offset random(0, 255), then the seer huts' and quest guards' type_quest constructors (GOG 0x56cb80) call rand()
    // once each (the value is overwritten by the read).
    state.game.rng.Range(0, 255);
    for (h3::map::MapObject& o : state.game.map.map.objects.objects) o.random = uint8_t(state.game.rng.Range(0, 255));
    for (int32_t q = 0; q < lc.read.questRandCalls; ++q) state.game.rng.Next();
    // game::load's applySavedGameHeader (inlined in game::load GOG 0x4bcda0): g_game->m_playerDisabled, g_netLocalGamePos
    // = the saved current player and g_wasHuman = the saved human flags. The single-player lobby's beginSavedGame seats
    // the human on g_netLocalGamePos after the load (it was left at the previous value: the saving player's side of a save
    // became a computer and its first turn refused).
    lobby.playerDisabled = state.game.isDead;
    lobby.netLocalGamePos = state.currentPlayer;
    for (size_t p = 0; p < 8; ++p) lobby.wasHuman[p] = int32_t(lc.humanFlags[p]);
    if (state.game.campaign) CampaignStateFromRecord();  // the game's SCampaign is h3_game's campaignState
    BuildNewMapContext(state.currentPlayer);
    loadedGame = true;
    gameReady = true;
    ++gamesMade;
    Log("loadGame: " + full + " (version " + std::to_string(lc.version) + ", current player " +
        std::to_string(state.currentPlayer) + ", " + std::to_string(state.game.map.map.objects.objects.size()) +
        " objects, " + std::to_string(lc.read.questRandCalls) + " quests)");
}

// saveGame(campaignWinMode) GOG 0x418160 (advmgr.cpp): the humans counted for the suffix (".GM<n>"; ".CGM" in a
// campaign), the load/save window in its save mode (the name: g_saveGameName), then game::saveGame with the suffix
// added and the "game saved" message. Outside a won campaign scenario the adventure screen's buttons are disabled
// around it and the screen redrawn after the window (advSave: the screen's while it is open).
// not ported: g_saveGameRequested 0x697774 - written only; the network game reads it.
// not ported: CHourGlass::CHourGlass GOG 0x557f80 - the hourglass pointer while the file is written (UI only).
// not ported: CHourGlass::~CHourGlass GOG 0x557fc0 - the same (UI only).
bool App::SaveGame(bool campaignWinMode) {
    h3::map::NewMapGame& g = state.game;
    bool result = false;
    int humanCount = 0;
    if (!campaignWinMode) {
        if (advSave.buttons) advSave.buttons(false);  // advManager::disableButtons GOG 0x41a2e0
        for (size_t i = 0; i < 8; ++i)
            if (!g.isDead[i] && g.players[i].human) ++humanCount;  // !m_playerDisabled[i] && isHuman(i)
    }
    SetPointer(0, 1);  // mouseManager::setPointer(0, ADVENTURE_SET)
    char suffix[32];
    if (lobby.inCampaign)
        std::snprintf(suffix, sizeof suffix, ".CGM");
    else
        std::snprintf(suffix, sizeof suffix, ".GM%d", humanCount);
    lobby.saveGameSuffix = suffix;
    lobby.campaignScenarioCompleted = campaignState.currentMap >= 0 &&
                                      size_t(campaignState.currentMap) < campaignState.results.size() &&
                                      campaignState.results[size_t(campaignState.currentMap)].completed;
    {
        // TSingleSelectionWindow::TSingleSelectionWindow GOG 0x579960 (2: the save mode), doModal, and
        // ~TSingleSelectionWindow GOG 0x583b40: LobbyWindow.
        // The window backs up and edits game::m_setup (LobbyGame::setup in the model): the game's own first.
        lobby.setup = GameSetup();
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
        result = WriteSavedGame(lobby.saveGameName, g.tutorial, campaignWinMode, true, false);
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
    return result;
}

// game::saveGame(filename, determineSuffix, campaignWinMode, compressIt, xferFile) GOG 0x4beea0: the hero demobilized
// (outside a won campaign scenario), the name with its suffix when asked (".CGM" in a campaign, ".TGM" in the tutorial,
// ".GM<g_numHumanPlayers>"), the file in games\ (or DATA\ for a transfer) remembered as the game's save name unless it
// is one of the two automatic names (texts 77, 109), then game::save into a gzip stream ("wb6+", or "wb0+").
// not ported: CTimer (the save's timing: the log only).
bool App::WriteSavedGame(const std::string& filename, bool determineSuffix, bool campaignWinMode, bool compressIt,
                         bool xferFile) {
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
        fullPath = opt.userDir + "\\games\\" + saveName;
        const std::string autosave = data.general.size() > 77 ? data.general[77] : "";
        const std::string exitSave = data.general.size() > 109 ? data.general[109] : "";
        if (_strnicmp(saveName.c_str(), autosave.c_str(), 8) != 0 && _strnicmp(saveName.c_str(), exitSave.c_str(), 8) != 0)
            state.rest.saveName = filename.substr(0, 350);  // strcpy(m_saveFileName, filename)
    }
    CreateDirectoryA(opt.userDir.c_str(), nullptr);
    CreateDirectoryA((opt.userDir + (xferFile ? "\\DATA" : "\\games")).c_str(), nullptr);
    h3::res::GzWriter gz;
    if (!gz.Open(fullPath, compressIt ? "wb6+" : "wb0+")) {
        // TGzFile::TOpenFailure: general text 10 with the name.
        const std::string format = data.general.size() > 10 ? data.general[10] : "";
        h3::ui::screens::NormalDialogArgs a;
        a.text = h3::ui::screens::Format1(format.c_str(), filename.c_str());
        NormalDialog(a);
        return false;
    }
    h3::save::GzSaveFile f(gz);
    const int r = h3::play::SaveFromState(state, f);
    gz.Close();
    Log("saved the game to " + fullPath + " (result " + std::to_string(r) + ")");
    if (r != 0) Log("game::save not reproduced: the file is incomplete");
    return true;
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

// TRandomMapRequest::generate 0x54c090 over h3/rmg: the map written into <user>\random_maps (the lobby's path is
// relative to the game folder; generated maps are ours). The seed is time() as in the original's constructor; the
// generator draws from the game's RNG (the CRT rand the lobby also uses).
int App::GenerateRandomMap(h3::rmg::GeneratorRequest& request, const std::string& path) {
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
    const int32_t seed = timeSeconds ? timeSeconds() : int32_t(time(nullptr));
    const h3::rmg::GenerateResult r = h3::rmg::GenerateRandomMap(request, rd.data, seed, state.game.rng, full);
    Log("TRandomMapRequest::generate " + full + " (seed " + std::to_string(seed) + "): " + std::to_string(int(r)));
    return int(r);
}

}  // namespace app
