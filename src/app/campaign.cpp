// The campaigns in h3_game (homm3-decomp kb.cpp; GOG addresses): doCampaignWindow 0x4f00a0 with the campaign set
// chooser, doCampaignWindow(newGame, set) (inlined in its callers) with TCampaignWindow and TCampaignBrief, the
// briefing's game side (game::resetGame 0x4cecb0, ScenarioStruct::startScenario: setupFirstPlayer and newMap over the
// scenario's map with the campaign's callbacks), and oldmain's end of a game: completeCurrentMap, the next scenario's
// briefing, the final congratulations with addScoreToHighScore and the high scores; a scenario's win the same with
// its map score. Not ported here (recorded stubs): the congratulations screen itself (congratsWait), the videos
// (prologues, epilogues, the campaigns' ends), lostGame's screen, the save of the won scenario (saveGame(1)).
#include <cstring>

#include "app/app.h"
#include "app/recorder.h"
#include "app/av.h"
#include "app/win.h"
#include "h3/adv/ownership.h"
#include "h3/adv/town_buy.h"
#include "h3/campaign/campaign_place.h"
#include "h3/campaign/campaign_start.h"
#include "h3/campaign/gz_inflate_buf.h"
#include "h3/campaign/score.h"
#include "h3/game/victory.h"
#include "h3/map/game_setup.h"
#include "h3/map/h3m_io.h"
#include "h3/map/h3m_random.h"
#include "h3/play/game_calls.h"
#include "h3/ui/menu/campaign_window.h"
#include "h3/ui/menu/custom_campaign.h"
#include "h3/ui/menu/map_text_play.h"
#include "h3/content/text.h"
#include "h3/ui/screens/spellbook.h"

namespace app {

namespace {
using h3::ui::menu::CampaignBrief;
using h3::ui::menu::CampaignSetWindow;
using h3::ui::menu::CampaignWindow;

// The LODs' files by name (the bitmap archive holds the campaigns).
std::vector<uint8_t> LodFile(const h3::res::LodSet& lods, const std::string& name) {
    std::vector<uint8_t> bytes;
    for (int l = 0; l < h3::res::LodSet::kLodCount; ++l) {
        const h3::res::LodArchive& lod = lods.Lod(l);
        if (!lod.IsOpen()) continue;
        for (size_t e = 0; e < lod.Entries().size(); ++e) {
            const std::string entry(lod.Entries()[e].name, strnlen(lod.Entries()[e].name, 16));
            if (_stricmp(entry.c_str(), name.c_str()) == 0 && lod.Read(int(e), bytes)) return bytes;
        }
    }
    return {};
}
}  // namespace

bool App::LoadCampaignTables() {
    if (campaignTablesTried_) return campaignTablesOk_;
    campaignTablesTried_ = true;
    h3::campaign::CampaignExeData ce;
    h3::ui::menu::CampaignBriefExeData be;
    campaignTablesOk_ = data.Layout(ce) && h3::campaign::LoadCampaignConstants(data.exe, ce, campaignConstants) &&
                        data.Layout(be) && h3::ui::menu::LoadCampaignBriefTables(data.exe, be, briefTables);
    if (!campaignTablesOk_) Log("the campaign tables did not load");
    else h3::ui::menu::SetCampaignRegionNames(briefTables, data.early.db.texts.campaign.scenarios);
    briefWorld.lobby = &lobbyWorld;
    briefWorld.host = this;
    briefWorld.campaign = &campaignState;
    briefWorld.constants = &campaignConstants;
    briefWorld.tables = &briefTables;
    return campaignTablesOk_;
}

std::optional<h3::campaign::Campaign> App::LoadCampaignFile(const std::string& name, std::vector<uint8_t>& bytes) {
    bytes = CampaignFile(name);
    if (bytes.empty() || !LoadCampaignTables()) return std::nullopt;
    h3::campaign::LoadContext ctx;
    ctx.constants = &campaignConstants;
    ctx.unnamedText = data.general.size() > 509 ? data.general[509] : "";
    ctx.header.oldFormatText = data.general.size() > 431 ? data.general[431] : "";
    // The map headers are read into a local: the read header keeps the file's byte (GF-IO-15). not ported: the
    // original then validates g_game's header; this path holds no game.
    ctx.header.readsGameHeader = false;
    std::optional<h3::campaign::Campaign> c = h3::campaign::LoadCampaign(bytes, ctx);
    if (c && c->fileError != h3::campaign::kFileOk) return std::nullopt;
    return c;
}

// The original's maps\ (relative to its current directory, the game folder): --maps when given - the lobby's maps and
// the custom campaigns come from the same folder (the E2E stand's own maps folder).
std::string App::MapsFolder() const { return opt.mapsDir.empty() ? opt.gameDir + "\\Maps" : opt.mapsDir; }

// CampaignHeaderStruct::load's source: maps\ of the game folder, else the LODs.
std::vector<uint8_t> App::CampaignFile(const std::string& name) {
    std::vector<uint8_t> out;
    if (FILE* f = std::fopen(HdFile(MapsFolder() + "\\" + name).c_str(), "rb")) {
        std::fseek(f, 0, SEEK_END);
        out.resize(size_t(std::ftell(f)));
        std::fseek(f, 0, SEEK_SET);
        if (std::fread(out.data(), 1, out.size(), f) != out.size()) out.clear();
        std::fclose(f);
        if (!out.empty()) return out;
    }
    std::vector<uint8_t> lod;  // the bitmap archives (h3::res::ReadBitmapResource)
    if (data.rc.lods && h3::res::ReadBitmapResource(data.rc, name.c_str(), lod)) return lod;
    return {};
}

std::optional<int> App::ScenarioCount(const char* file) {
    std::vector<uint8_t> bytes;
    const std::optional<h3::campaign::Campaign> c = LoadCampaignFile(file, bytes);
    if (!c) return 0;  // the file did not load: the list stays empty
    return int(c->scenarios.size());
}

// The campaign window's previews (the playback host's part of h3/ui/menu/campaign_window's handler, openPreview and
// destructor). Without the playback host nothing plays (the original's BinkManager with no Bink open).
bool App::PreviewNeedsUpdate() { return av && av->PreviewNeedsUpdate(); }
void App::PreviewRect(int& x, int& y, int& w, int& h) {
    x = y = w = h = 0;
    if (!av) return;
    const h3::av::VideoState::Bink& b = av->PlayingBink();
    x = b.x, y = b.y, w = b.w, h = b.h;
}
void App::PreviewPlay(int campaign) {
    if (av && campaign >= 0 && size_t(campaign) < campaignPreviews_.size()) av->PreviewPlay(campaignPreviews_[size_t(campaign)]);
}
void App::PreviewPause() {
    if (av) av->PreviewPause();
}
void App::PreviewKeep(int campaign) {
    if (av && campaign >= 0 && size_t(campaign) < campaignPreviews_.size()) av->PreviewKeep(campaignPreviews_[size_t(campaign)]);
}
void App::PreviewsClose() {
    constexpr size_t kClosedRows = 6;  // the destructor's loop bound
    if (av)
        for (size_t row = 0; row < kClosedRows; ++row) av->PreviewClose(campaignPreviews_[row]);
}

std::vector<std::string> App::CampaignFiles() {
    std::vector<std::string> out;
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA((MapsFolder() + "\\*.h3c").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return out;
    do out.push_back(fd.cFileName);
    while (FindNextFileA(h, &fd));
    FindClose(h);
    return out;
}

std::optional<h3::ui::menu::CustomCampaignEntry> App::LoadCampaign(const std::string& file, bool& refused) {
    refused = false;
    std::vector<uint8_t> bytes;
    const std::optional<h3::campaign::Campaign> c = LoadCampaignFile(file, bytes);
    if (!c) return std::nullopt;
    h3::ui::menu::CustomCampaignEntry e;
    e.fileName = file;
    e.name = c->name;
    e.description = c->description;
    e.numMaps = h3::campaign::NumMaps(*c);
    e.scenarioCount = int(c->scenarios.size());
    return e;
}

// CampaignHeaderStruct::startMusic GOG 0x488ee0: startMP3(g_campaignMusicTraits[music].m_name, 0, 1) (CmpMusic.txt; a
// cue past its 49 lines reads the static buffer's neighbours in the original: refused here).
void App::StartCampaignMusic(int music) {
    const auto& names = data.early.db.texts.campaign.music;
    if (music < 0 || size_t(music) >= names.size()) return Log("campaign music " + std::to_string(music) + " past CmpMusic.txt");
    SoundStartMp3(names[size_t(music)].c_str(), 0, true);
}
// CampaignHeaderStruct::playScenarioText(scenario, prologue) for the briefing (its video button and the scenario's
// start): stopAllSamples(1), then MapTextStruct::play of the scenario's prologue when it has one.
void App::PlayPrologue(int scenario) {
    std::vector<uint8_t> bytes;
    const std::optional<h3::campaign::Campaign> c = LoadCampaignFile(campaignState.fileName, bytes);
    if (!c) return Log("playScenarioPrologue: the campaign's file did not load");
    struct Texts : h3::campaign::ScenarioTextHost {
        App& app;
        explicit Texts(App& a) : app(a) {}
        void StopAllSamples() override { app.StopAllSamples(); }
        void PlayMapText(int32_t, bool, const h3::campaign::MapText& t) override { app.PlayCampaignText(t); }
    } texts(*this);
    h3::campaign::CampaignState s = campaignState;
    s.currentMap = int8_t(scenario);
    if (!h3::campaign::PlayScenarioPrologue(s, *c, texts)) Log("playScenarioPrologue not reproduced");
}

// MapTextStruct::play GOG 0x488fb0 (h3::ui::menu::PlayMapText) over the playback host: the speech and the music through
// the sound manager, the video's state from the Smacker player. Without the sound and the video (headless, --nosound)
// the loop still runs its subtitles until a key, a click or its timeouts.
void App::PlayCampaignText(const h3::campaign::MapText& t) {
    struct Host : h3::ui::menu::MapTextPlayHost {
        App& app;
        explicit Host(App& a) : app(a) {}
        void PollSound() override { app.PollSound(); }
        bool VideoOpened() override { return app.av && app.av->SmackOpened(); }
        bool VideoRunning() override { return app.av && app.av->SmackRunning(); }
        // ResourceManager::GetSample GOG 0x55c720 loads the sample whether or not a sound device is open (loadSample
        // falls back to default.wav): without the sound (headless) the speech is still a sample, which the sound
        // manager's memorySample / getSampleInfo (0) / stopSample ignore. So play takes its speech arm (speechEnd set,
        // speechDone once the music started) and never its no-speech arm, whose speechEnd is the stack's garbage.
        void* GetSample(const char* name) override {
            if (app.av) return app.av->GetSample(name);
            // A sample of the name without its data (a host effect's record names it; nothing plays it).
            noDeviceSamples.push_back(std::make_unique<h3::res::SampleResource>(name ? name : ""));
            return noDeviceSamples.back().get();
        }
        void MemorySample(void* s) override { app.SoundMemorySample(static_cast<h3::res::SampleResource*>(s)); }
        std::vector<std::unique_ptr<h3::res::SampleResource>> noDeviceSamples;
        int32_t SampleStatus(void* s) override {
            return app.av ? app.av->SampleInfo(static_cast<h3::res::SampleResource*>(s)->hsample, 4) : 0;
        }
        void StopSample(void* s) override {
            if (app.av) app.av->StopSample(static_cast<h3::res::SampleResource*>(s)->hsample);
        }
        void DisposeSample(void* s) override {
            if (app.av) app.av->DisposeSample(static_cast<h3::res::SampleResource*>(s));
        }
        int32_t StreamStatus() override { return app.av ? app.av->StreamStatus() : 0; }
        void StartMp3(const char* name) override { app.SoundStartMp3(name, 0, true); }
    } host(*this);
    h3::ui::menu::MapTextPlayState st;
    st.musicVolume = &data.early.startup.prefs.config.musicVolume;
    st.videoSubtitles = data.early.startup.prefs.config.videoSubtitles != 0;
    st.currentCampaign = campaignState.currentCampaign;
    st.music = data.early.db.texts.campaign.music.data();
    st.musicCount = data.early.db.texts.campaign.music.size();
    h3::ui::menu::MapTextExeData exeData;  // a video byte past the tables reads the exe's neighbours
    if (data.Layout(exeData)) {
        st.exe = &data.exe;
        st.exeData = exeData;
    }
    if (!h3::ui::menu::PlayMapText(menuWorld, host, st, t)) Log("MapTextStruct::play not reproduced");
}
void App::StopMusic() { SoundStopMp3(); }
// The in-game briefing's music volume (g_config.m_musicVolume halved while it shows) and its end's terrain music
// (soundManager::switchAmbientMusic of g_terrainMusicIds[m_lastTerrain]); stopAllSamples(1) around the prologue.
int App::MusicVolume() { return av ? data.early.startup.prefs.config.musicVolume : 0; }
void App::SetMusicVolume(int volume) {
    if (av) data.early.startup.prefs.config.musicVolume = volume;
}
void App::SwitchAmbientMusic() {
    const int32_t t = advLastTerrain ? advLastTerrain() : 0;
    if (const std::optional<uint8_t> id = h3::av::TerrainMusicAt(t)) SoundSwitchAmbientMusic(*id);
}
void App::StopAllSamples() { SoundStopAllSamples(true); }

// game::resetGame GOG 0x4cecb0: the players reset, a new setup from the scenario's header (setupOrigData,
// initNewGame).
bool App::ResetGame(int difficulty, int scenario, const h3::map::MapHeader& header) {
    return ResetGame(difficulty, scenario, &header);
}

// header null: initNewGame reads the setup's file (resetGame(difficulty, 0, 0)).
bool App::ResetGame(int difficulty, int scenario, const h3::map::MapHeader* header) {
    h3::map::NewMapGame& g = state.game;
    // playerData::init GOG 0x4b9e20 for each player: the whole record (hero and town slots -1, counts, AI fields),
    // not only the name and the human flag (the call-graph audit found the partial reset; re/notes/audit.md).
    for (int i = 0; i < 8; ++i) {
        h3::map::InitPlayerData(g.players[size_t(i)], g.playerTowns[size_t(i)], world.General(469),
                                &g.visits.players[size_t(i)], &state.rest.players[size_t(i)].raw);
        world.playerIsLocal[size_t(i)] = 0;
    }
    lobby.setup[h3::ui::menu::setup::kFileInitialized] = 0;
    state.gameOver = 0;
    buildAllBuildings = 0;  // g_buildAllBuildings
    adventureControl = false;  // g_thisNetGotAdventureControl = 0
    state.normalVictory = 0;  // setupOrigData's g_normalVictory = 0
    h3::map::OrigData d;
    h3::map::SetupOrigData(g.map.scenario, g.heroes, d, world.General(12), data.heroTables, g.rng);
    h3::map::ApplyOrigData(d, g);
    lobby.origData = d;  // the rest of setupOrigData's fields: newMap's host applies them (App::NewMap)
    lobby.startingHeroOverrides.fill(-1);  // setupOrigData's memset(g_startingHeroOverrides GOG 0x69fb24, -1)
    const bool ok = h3::ui::menu::InitNewGame(lobbyWorld, difficulty, scenario, header);
    turnDuration.Clear();  // CTurnDuration::clear GOG 0x557d60
    h3::ui::screens::ResetSpellbookMemory(world.spellbook);  // TSpellbookWindow::reset GOG 0x59ba80
    g.visits.keymasters = {};  // memset(borderTentVisitFlags)
    return ok;
}

// The game's SCampaign (game +0x1f458: play::GameState::rest.campaignInfo, what a save holds) is App::campaignState
// in h3_game: SyncCampaignRecord writes the record from it, CampaignStateFromRecord the other way (a loaded save).
void App::SyncCampaignRecord() {
    const h3::campaign::CampaignState& c = campaignState;
    h3::save::CampaignInfo& r = state.rest.campaignInfo;
    r.cheater = c.isCheater;
    r.avgScoreAbove350 = c.secretActive;
    r.mapIndex = uint8_t(c.currentMap);
    r.bigCampaignIndex = c.currentCampaign;
    r.i08 = c.numMapRegions;
    r.crossoverArrayIndex = uint8_t(c.crossoverIndex);
    r.i10 = c.briefingChoice;
    r.text = c.fileName;
    std::copy(c.completed.begin(), c.completed.end(), r.b24.begin());
    // The record's groups are the hero pools (SCampaign::save writes m_carryOverHeroes.size() groups, each with the
    // artifact pool of its index); artifact pools past them (selectCampaign clears only the hero pools) apart.
    r.crossover.clear();
    r.crossover.resize(c.heroPools.size());
    for (size_t i = 0; i < r.crossover.size(); ++i) {
        for (const h3::campaign::HeroBytes& hb : c.heroPools[i]) {
            h3::game::HeroState h;
            h3::game::HeroFromBytes(hb.data(), h);
            h.biography = hb.biography;
            r.crossover[i].heroes.push_back(h);
        }
        if (i < c.artifactPools.size()) r.crossover[i].artifacts = c.artifactPools[i];
    }
    r.artifactsPastHeroes.clear();
    for (size_t i = c.heroPools.size(); i < c.artifactPools.size(); ++i) r.artifactsPastHeroes.push_back(c.artifactPools[i]);
    r.scenarios.clear();
    for (const h3::campaign::ScenarioResult& res : c.results) {
        h3::save::CampaignScenario sc;
        sc.b00 = uint8_t(res.completed);
        sc.i04 = res.days;
        sc.i08 = res.score;
        sc.b0c = uint8_t(res.index);  // CampaignScenarioInfo +0x0c (read last), +0x10 the completion order
        sc.b10 = uint8_t(res.completeOrder);
        r.scenarios.push_back(sc);
    }
    r.i6c = c.assigned;
    state.game.campaignMapIndex = c.currentMap;
    state.game.bigCampaignIndex = c.currentCampaign;
}

// The briefing changed the game's campaign record or ran setupOrigData: the game state follows (one object in the
// original).
void App::CampaignChanged() {
    h3::play::ApplyOrigData(lobby.origData, state);
    SyncCampaignRecord();
}

// The briefing wrote LobbyGame::setup, which is game::m_setup in the original: the game state holds the same (a won
// scenario's next briefing changed the image's game setup - the next scenario's alignments and difficulty - while ours
// kept the finished game's until the scenario began).
void App::GameSetupChanged() { h3::play::SetSetupOptions(state, lobby.setup); }

void App::CampaignStateFromRecord() {
    const h3::save::CampaignInfo& r = state.rest.campaignInfo;
    h3::campaign::CampaignState& c = campaignState;
    c.isCheater = r.cheater;
    c.secretActive = r.avgScoreAbove350;
    c.currentMap = int8_t(state.game.campaignMapIndex);
    c.currentCampaign = state.game.bigCampaignIndex;
    c.numMapRegions = r.i08;
    c.crossoverIndex = int8_t(r.crossoverArrayIndex);
    c.briefingChoice = r.i10;
    c.fileName = r.text;
    std::copy(r.b24.begin(), r.b24.end(), c.completed.begin());
    c.heroPools.clear();
    c.artifactPools.clear();
    for (const h3::save::CrossoverGroup& grp : r.crossover) {
        std::vector<h3::campaign::HeroBytes> pool;
        for (const h3::game::HeroState& h : grp.heroes) {
            h3::campaign::HeroBytes hb;
            h3::game::HeroToBytes(h, hb.data());
            hb.biography = h.biography;
            pool.push_back(hb);
        }
        c.heroPools.push_back(pool);
        c.artifactPools.push_back(grp.artifacts);
    }
    for (const auto& past : r.artifactsPastHeroes) c.artifactPools.push_back(past);
    c.results.clear();
    for (const h3::save::CampaignScenario& sc : r.scenarios) {
        h3::campaign::ScenarioResult res;
        res.completed = sc.b00 != 0;
        res.days = sc.i04;
        res.score = sc.i08;
        res.index = int8_t(sc.b0c);
        res.completeOrder = int8_t(sc.b10);
        c.results.push_back(res);
    }
    c.assigned = r.i6c;
}

// game::m_setup as the game holds it now: the saved setup with the fields the shared model owns (newMap writes the
// towns, the starting heroes and bonuses it resolved back into it). The lobby edits the same object in the original
// (LobbyGame::setup is its copy while no game runs): oldmain's arms read it after a game.
h3::ui::menu::SetupOptions App::GameSetup() const {
    namespace setup = h3::ui::menu::setup;
    const h3::map::NewMapGame& g = state.game;
    h3::ui::menu::SetupOptions s = state.rest.setupOptions;
    std::memcpy(s.data() + setup::kHandicap, g.handicap.data(), 8);
    std::memcpy(s.data() + setup::kAlignment, g.start.townType.data(), 0x20);
    std::memcpy(s.data() + setup::kCurSelected, &g.start.heroMaybeBefore, 4);
    std::memcpy(s.data() + setup::kStartingHero, g.start.heroMaybe.data(), 0x20);
    std::memcpy(s.data() + setup::kDifficulty, &g.difficulty, 1);
    std::memcpy(s.data() + setup::kStartingBonus, g.bonus.data(), 8);
    return s;
}

// oldmain's RESTART_ID arm (kb.cpp; inlined into oldmain 0x4ee3e0): the players' records and the alignments kept,
// resetGame(difficulty, 0, 0), then each player's alignment (when the map allows it), starting hero and bonus, name,
// local and human flags back, setupFirstPlayer (RunAdventure's) and newMap of the setup's file with the starting
// heroes.
// drawing only: Bitmap16Bit::GetMap GOG 0x4efff0, Bitmap16Bit::Draw GOG 0x4f0010 and CSprite::Draw GOG 0x4f0050 -
// kb.obj's COMDAT copies oldmain draws with (the screens' drawing, h3/ui).
// ui only: oldmain's window arms are App's menu loop, not this one: TCampaignWindow GOG 0x45ea40, ~TCampaignWindow
// ui only: GOG 0x45f210, TCampaignWindow::doModal GOG 0x45f2c0, TSingleSelectionWindow GOG 0x579960,
// ui only: ~TSingleSelectionWindow GOG 0x583b40, TSingleSelectionWindow::doModal GOG 0x584bf0, drawProgressCount GOG 0x4ed230.
bool App::RestartGame() {
    // not needed: playerData::init GOG 0x4b9e20 — oldmain's loop at the program's start, before any game; every way
    // into a game (the lobby's constructor, the campaign brief, App::ResetGame here) inits the records again first.
    namespace setup = h3::ui::menu::setup;
    namespace hdr = h3::ui::menu::hdr;
    h3::map::NewMapGame& g = state.game;
    gameReady = false;
    SetPointer(1, 1);  // mouseManager::setPointer(1, ADVENTURE_SET)
    ProgressBar(true);   // showProgressBar
    ProgressBar(false);  // incProgressBar(1)
    lobby.setup = GameSetup();
    if (lobby.inCampaign) {
        // resetGame(difficulty, m_currentMap, &m_mapHeader): the scenario's header the game holds.
        const h3::map::MapHeader header = g.map.header;
        if (!ResetGame(int8_t(lobby.setup[setup::kDifficulty]), campaignState.currentMap, &header))
            Log("restart: initNewGame not reproduced");
        // CampaignHeaderStruct(getCampaignFileName()).load(), then SCampaign::applyBriefingChoice GOG 0x48b2e0 with the
        // remembered choice: the option's player human and local (g_localGamePos), setupFirstPlayer and
        // CampaignHeaderStruct::startScenario (ScenarioStruct::startScenario: App::StartScenario).
        // Inlined here: TCampaignBrief::CampaignHeaderStruct::startScenario GOG 0x4894e0 (m_scenarios[which]->startScenario)
        // covers: TCampaignBrief::CampaignHeaderStruct::CampaignHeaderStruct GOG 0x4885d0 via LoadCampaignFile -> LoadCampaign -> Campaign::Campaign
        std::vector<uint8_t> bytes;
        const std::optional<h3::campaign::Campaign> c = LoadCampaignFile(campaignState.fileName, bytes);
        const int choice = campaignState.briefingChoice, currentMap = campaignState.currentMap;
        if (!c || currentMap < 0 || size_t(currentMap) >= c->scenarios.size()) {
            Log("restart: the campaign's file did not load");
            return false;
        }
        std::array<int32_t, 8> towns;
        for (size_t k = 0; k < 8; ++k) towns[k] = h3::ui::menu::SetupI32(lobby.setup, setup::kAlignment + 4 * k);
        h3::campaign::ApplyBriefingChoice(campaignState, choice, towns);
        for (size_t k = 0; k < 8; ++k) h3::ui::menu::SetSetupI32(lobby.setup, setup::kAlignment + 4 * k, towns[k]);
        const std::optional<int32_t> pos = h3::campaign::OptionPlayer(c->scenarios[size_t(currentMap)].options, choice);
        if (!pos || *pos < 0 || *pos > 7) {
            Log("restart: no player for the briefing's choice");  // m_players[pos] past the array in the original
            return false;
        }
        g.players[size_t(*pos)].human = 1;
        world.playerIsLocal[size_t(*pos)] = 1;
        state.rest.players[size_t(*pos)].raw[0xe1] = 1;
        lobby.localGamePos = *pos;
        StartScenario(*c, bytes, currentMap, choice);  // setupFirstPlayer is its first step here
        return gameReady;
    }
    const std::array<h3::map::PlayerState, 8> saved = g.players;
    const std::array<uint8_t, 8> savedLocal = world.playerIsLocal;
    std::array<int32_t, 8> alignment{};
    for (int j = 0; j < 8; ++j) alignment[size_t(j)] = h3::ui::menu::SetupI32(lobby.setup, setup::kAlignment + 4 * size_t(j));
    const int difficulty = h3::ui::menu::SetupI8(lobby.setup, setup::kDifficulty);
    if (!ResetGame(difficulty, 0, nullptr)) Log("restart: initNewGame not reproduced");
    // (playerSave: the whole records are copied; the name and the human and local flags come back.)
    for (int j = 0; j < 8; ++j) {
        const uint16_t legal = g.map.header.U16(hdr::kSlots + hdr::kSlotSize * size_t(j) + hdr::kLegalAlignments);
        if ((1 << (alignment[size_t(j)] & 31)) & legal) {
            h3::ui::menu::SetSetupI32(lobby.setup, setup::kAlignment + 4 * size_t(j), alignment[size_t(j)]);
            lobby.startingHeroOverrides[size_t(j)] = h3::ui::menu::SetupI32(lobby.setup, setup::kStartingHero + 4 * size_t(j));
        }
        // strcpy(m_name, playerSave[j].m_name) (GOG 0x4ef618..0x4ef64c, DI-Q8-10): up to and including the NUL; the
        // bytes after it keep what resetGame wrote. A saved name without a NUL in its 21 bytes runs on into the record.
        const auto& from = saved[size_t(j)].name;
        const size_t len = strnlen(from.data(), from.size());
        if (len == from.size()) {
            Log("restart: a player name without a terminator (strcpy past the field)");
            return false;
        }
        std::memcpy(g.players[size_t(j)].name.data(), from.data(), len + 1);
        world.playerIsLocal[size_t(j)] = savedLocal[size_t(j)];
        state.rest.players[size_t(j)].raw[0xe1] = savedLocal[size_t(j)];
        g.players[size_t(j)].human = saved[size_t(j)].human;
        lobby.newMapStartingBonus[size_t(j)] = int8_t(lobby.setup[setup::kStartingBonus + size_t(j)]);  // char[8]
    }
    const char* path = reinterpret_cast<const char*>(lobby.setup.data() + setup::kPath);
    const char* file = reinterpret_cast<const char*>(lobby.setup.data() + setup::kFilename);
    NewMap(std::string(path, strnlen(path, setup::kPathSize)), std::string(file, strnlen(file, setup::kFilenameSize)),
           lobby.startingHeroOverrides, g.mapKind);
    return gameReady;
}

// TCampaignBrief::ScenarioStruct::startScenario GOG 0x4884c0: the option's player human and local, its starting hero,
// setupFirstPlayer, then newMap over the scenario's map with the campaign's callbacks (doPreLoadCustomization,
// placeCrossoverHeroes, giveCrossoverArtifacts).
void App::StartScenario(const h3::campaign::Campaign& c, const std::vector<uint8_t>& file, int scenario, int choice) {
    h3::map::NewMapGame& g = state.game;
    gameReady = false;
    ModsBeforeGame();
    campaignScenario_ = c.scenarios[size_t(scenario)];
    h3::campaign::Scenario& sc = campaignScenario_;
    const std::optional<int32_t> pos = h3::campaign::OptionPlayer(sc.options, choice);
    if (!pos || *pos < 0 || *pos > 7) {
        Log("startScenario: no player for the choice");
        return;
    }
    g.players[size_t(*pos)].human = 1;
    world.playerIsLocal[size_t(*pos)] = 1;
    std::array<int32_t, 8> faces;
    faces.fill(-1);
    if (const std::optional<int32_t> hero = h3::campaign::OptionStartingHeroId(sc.options, choice))
        faces[size_t(*pos)] = *hero;
    // Inlined here: game::setupFirstPlayer GOG 0x4c0630
    int start = 0;
    while (start < 8 && !g.players[size_t(start)].human) ++start;
    lobby.netLocalGamePos = lobby.currentPlayer = lobby.playerTurn = start;
    lobby.curPlayerBit = 1 << start;
    lobby.curWatchPlayer = lobby.localGamePos;
    lobby.mapVisibilityBit = 1 << lobby.localGamePos;

    // The stream sought to the scenario's offset, a TGzInflateBuf there and its TStreamBufFile view.
    if (sc.offset < 0 || size_t(sc.offset) > file.size()) {
        Log("startScenario: the scenario's offset is past the file");
        return;
    }
    h3::campaign::GzInflateBuf f(file.data() + sc.offset, file.size() - size_t(sc.offset));
    // Inlined here: TGzInflateBuf::~TGzInflateBuf GOG 0x4d6820 (f's scope end).
    // The setup options the briefing left are the game's (game::m_setup), with setupOrigData's rest and the lobby's
    // globals newMap reads (as App::NewMap gives them).
    h3::play::SetSetupOptions(state, lobby.setup);
    h3::play::ApplyOrigData(lobby.origData, state);
    g.lobbyBonus = lobby.newMapStartingBonus;
    g.start.lobbyHeroes = faces;
    SyncCampaignRecord();
    BuildNewMapContext(lobby.currentPlayer);
    h3::map::NewMapContext& ctx = *newMapContext;
    g.campaign = true;
    g.bigCampaignIndex = campaignState.currentCampaign;
    g.campaignMapIndex = campaignState.currentMap;
    static h3::adv::OwnershipContext oc;
    oc.tables = &data.heroTables;
    oc.townConstants = &data.townConstants;
    oc.localPlayer = ctx.currentPlayer;
    oc.activePlayer = ctx.activePlayer;
    oc.replaying = false;
    oc.checkEndGame = [] { return 0; };
    static h3::adv::TownBuyContext buy;
    buy.own = &oc;
    buy.costs = &data.early.db.buildingCosts;
    static h3::campaign::BonusContext bc;
    bc.tables = &data.heroTables;
    bc.currentCampaign = campaignState.currentCampaign;
    bc.currentMap = campaignState.currentMap;
    bc.buildBuilding = [this](int32_t town, int32_t b) {
        return h3::adv::BuildBuilding(state.game, town, b, false, false, buy);
    };
    static h3::campaign::StartContext stc;
    stc.tables = &data.heroTables;
    stc.resourceMode = 3;
    h3::campaign::WireNewMapCampaign(ctx, g, sc, campaignState, stc, bc);
    int r = 0;
    {
        // ADV-F10a: the appends past a list (newMap's and the campaign's placement) over the records the briefing's
        // playerData::init left in state.rest.
        const h3::play::ScopedStateRecords records(state);
        r = h3::map::NewMap(f, &faces, -1, g, ctx);
    }
    if (r == 0 && f.Refused()) {
        Log("newMap (campaign): the inflater's TDataError or endless read is not reproduced");
        return;
    }
    if (r != 0) {
        Log(std::string("newMap (campaign) not reproduced: ") + (ctx.failedStep ? ctx.failedStep : "?"));
        h3::ui::screens::NormalDialogArgs a;
        a.text = h3::content::CoreGameText("newGame.campaignNotSupported",
                                           {{"step", ctx.failedStep ? ctx.failedStep : "?"}});
        RunNormalDialog(a);
        return;
    }
    // GF-IO-26: newMap's records past m_eventRecords' poisoned block (see App::NewMapWith).
    if (h3::play::NewMapRecords(state) != 0) {
        Log("newMap (campaign) not reproduced: its records pushed past m_eventRecords' poisoned block");
        h3::ui::screens::NormalDialogArgs a;
        a.text = h3::content::CoreGameText("newGame.campaignNotSupported", {{"step", "clearEventRecords' block"}});
        RunNormalDialog(a);
        return;
    }
    h3::play::ResetObjectExtras(state);
    SyncCampaignRecord();
    loadedGame = false;
    gameReady = true;
    ++gamesMade;
    RecordNewGame();
    Log("newMap: campaign " + campaignState.fileName + " scenario " + std::to_string(scenario) + " (" +
        std::to_string(g.map.map.objects.objects.size()) + " objects)");
}

// game::getPlayerName (ENG 0x4ce820): the "Player" its playerData::getName compares with, a pointer at +0x5f.
constexpr uint32_t kGetPlayerNameEng = 0x4ce820;

// doCampaignWindow(newGame, set): the campaign window, then the briefing; a cancelled briefing goes back to the
// campaigns. 1: a scenario was started.
// ui only: TCustomCampaignWindow::TCustomCampaignWindow GOG 0x4827b0 and ~TCustomCampaignWindow GOG 0x482f10 are
// ui::menu's CampaignWindow below.
int App::DoCampaignWindow(bool newGame, int set) {
    lobby.inCampaign = true;
    state.game.campaign = true;  // g_inCampaign is one global: the game model's flag follows it
    h3::ui::menu::CampaignWorld cw;
    cw.menu = &menuWorld;
    cw.host = this;
    cw.campaign = &campaignState;
    cw.lastHover = campaignHover_;
    for (;;) {
        {
            CampaignWindow w(cw, newGame, set);
            w.DoModal();
        }
        campaignHover_ = cw.lastHover;
        OpenCampaignVideo();
        VideoPause();
        if (wm->dialogReturn == CampaignWindow::kCancel) return 0;
        if (!LoadCampaignTables()) return 0;
        {
            CampaignBrief brief(briefWorld, newGame, false);
            brief.DoModal();
        }
        if (wm->dialogReturn != CampaignBrief::kCancel) return 1;
    }
}

// doCampaignWindow 0x4f00a0: the set chooser until a campaign starts or Exit. Each round ends with the video resumed
// and restarted (videoResume GOG 0x597850, videoRestart GOG 0x597900: asm 0x4f03ff / 0x4f0404) and g_gameSelectBack
// drawn again (the first draw is the caller's: DoNewGame).
int App::DoCampaignWindow(const std::function<void()>& drawGameSelectBack) {
    for (;;) {
        bool exitCampaigns = false;
        {
            CampaignSetWindow w(menuWorld, lobby.videoGameState);
            w.DoModal();
        }
        switch (wm->dialogReturn) {
        case CampaignSetWindow::kSod:
        case CampaignSetWindow::kAb:
        case CampaignSetWindow::kRoe: {
            const int set = wm->dialogReturn == CampaignSetWindow::kSod ? 2 : wm->dialogReturn == CampaignSetWindow::kAb ? 1 : 0;
            VideoPause();
            if (DoCampaignWindow(true, set)) return 1;
            OpenCampaignVideo();
            break;
        }
        case CampaignSetWindow::kCustom: {
            VideoPause();
            h3::ui::menu::CustomCampaignWorld ccw;
            ccw.menu = &menuWorld;
            ccw.host = this;
            ccw.campaign = &campaignState;
            {
                h3::ui::menu::CustomCampaignWindow w(ccw);
                w.DoModal(false);
            }
            if (wm->dialogReturn && LoadCampaignTables()) {
                lobby.inCampaign = true;
                CampaignBrief brief(briefWorld, true, false);
                brief.DoModal();
                if (wm->dialogReturn != CampaignBrief::kCancel) return 1;
                lobby.inCampaign = false;
            }
            break;
        }
        case CampaignSetWindow::kCancel: exitCampaigns = true; break;
        default: break;
        }
        VideoResume();
        VideoRestart();
        // ui only: Bitmap16Bit::Draw GOG 0x44e2b0 (g_gameSelectBack: the caller's drawGameSelectBack)
        drawGameSelectBack();
        if (exitCampaigns) return 0;
    }
}

// showCongrats(hsType) GOG 0x4f3f60: the score, days and rating (a scenario's: getBaseMapScore 0x4f3e30, getMapScore,
// the difficulty factor; a campaign's: its score and total time, rating 100), the rank (getMonType's creature, or
// the cheater's text), the congratulations screen (congratsWait) over its video, then addScoreToHighScore.
void App::ShowCongrats(int hsType) {
    const h3::map::NewMapGame& g = state.game;
    int baseScore = 0, score = 0, days = 0, rating = 100;
    std::string land;
    wm->HdFrame(true);  // HD.UI.HiRezCore: HiHook 0x4f45f0 (HD_SOD 0x01013990): the screen black with HD's frame first
    HidePointer();
    wm->colorCyclingOn = 0;
    if (hsType == 1) {
        h3::campaign::ScoreGame sg;
        sg.day = g.date.day;
        sg.week = g.date.week;
        sg.month = g.date.month;
        sg.difficulty = int8_t(lobby.setup[h3::ui::menu::setup::kDifficulty]);
        for (size_t p = 0; p < 8; ++p) {
            sg.human[p] = g.players[p].human;
            sg.towns[p] = int8_t(g.players[p].townCount);
        }
        sg.localGamePos = lobby.localGamePos;
        sg.netLocalGamePos = lobby.netLocalGamePos;
        sg.normalVictory = state.normalVictory;
        sg.grailOwner = h3::play::GrailOwner(state);  // g_grailOwner GOG 0x69950c (GF-VIC-01)
        const std::optional<int16_t> base = h3::campaign::BaseMapScore(sg);
        const std::optional<int16_t> s = h3::campaign::MapScore(sg, scoreConstants);
        baseScore = base ? *base : 0;
        score = s ? *s : 0;
        days = h3::campaign::CurrentTurn(sg);
        const std::optional<int32_t> r = h3::campaign::DifficultyRating(sg.difficulty, scoreConstants);
        rating = r ? *r : 0;  // nullopt only without the exe data around the table (as MapScore)
        land = g.map.header.name;
    } else {
        score = h3::campaign::CampaignScore(campaignState.results);
        baseScore = score;
        days = h3::campaign::CampaignTotalTime(campaignState.results);
        std::vector<uint8_t> bytes;
        const std::optional<h3::campaign::Campaign> c = LoadCampaignFile(campaignState.fileName, bytes);
        // Inlined here: getCampaignName GOG 0x45bc10: load's result is not checked - a file that does not load
        // gives the header's empty name (Diff_MainMenuCampaignName).
        land = c && c->fileError == h3::campaign::kFileOk ? c->name : std::string();
    }
    // The rank: getArmyName(getMonType(score, hsType), 1), or the cheater's text; its first letter capitalized.
    std::string rank;
    if (state.rest.cheater) {
        rank = data.general.size() > 261 ? data.general[261] : "";  // GENERAL_TEXT_CHEATER
    } else {
        const std::optional<int32_t> mon = h3::campaign::MonType(score, hsType, scoreConstants);
        rank = mon ? ArmyName(*mon, 1) : "";
    }
    rank = rank.substr(0, 29);  // char temp[30]
    if (!rank.empty()) rank[0] = char(std::toupper(static_cast<unsigned char>(rank[0])));
    VideoOpen(0x23, 0, 0, 0, 0, 1, 0, 1);
    StartMusic("Win Scenario");
    CongratsWait(rank, baseScore, score, days);
    VideoClose();
    h3::ui::menu::NewHighScore add;
    add.score = score;
    add.days = days;
    add.difficulty = rating;
    add.scoreType = hsType;
    add.land = land;
    add.gameCheater = state.rest.cheater == 1;  // g_game->m_isCheater == 1
    add.campaignCheater = campaignState.isCheater != 0;
    // The name dialog's default: g_game->getLocalPlayer()->getName() (playerData::getName GOG 0x4badb0: a human still
    // named "Player" takes its colour's name - in the game too). getLocalPlayer: hot seat takes the net seat when
    // human, else the last human (L2B-D02).
    {
        h3::game::VictoryContext vc;
        vc.general = &data.general;
        for (int k = 0; k < 8; ++k) vc.playerColors[size_t(k)] = ColorName(k);
        vc.emptyPlayerName = data.exe.CString(data.exe.U32(data.Address(kGetPlayerNameEng) + 0x5f));
        vc.mpProtocol = lobby.netProtocol;
        vc.localGamePos = lobby.localGamePos;
        h3::adv::OwnershipContext own;
        own.localPlayer = lobby.netLocalGamePos;
        vc.own = &own;
        // Inlined here: game::getLocalPlayer GOG 0x4ce9b0.
        // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (h3::game::LocalPlayerName).
        const std::optional<std::string> name = h3::game::LocalPlayerName(state.game, vc);
        if (name) add.playerName = *name;
        else Log("showCongrats: g_localGamePos outside the players (the original reads past m_players)");
    }
    h3::ui::menu::AddScoreToHighScore(highScoreWorld, add);
    ShowPointer(false);
    wm->colorCyclingOn = 1;
    wm->FadeScreen(1, 4, false);
}

// congratsWait GOG 0x4f3ab0 (h3::ui::menu::CongratsWait): the columns over the video's frame, then the wait while
// the video plays (the video is not played: the wait ends at once).
void App::CongratsWait(const std::string& rank, int base, int score, int days) {
    static const int kLabels[5] = {439, 440, 441, 442, 677};
    const char* labels[5];
    for (int i = 0; i < 5; ++i)
        labels[i] = size_t(kLabels[i]) < data.general.size() ? data.general[size_t(kLabels[i])].c_str() : "";
    const int difficulty = int8_t(lobby.setup[h3::ui::menu::setup::kDifficulty]);
    std::string name;
    if (difficulty < 0 || difficulty > 4) Log("congratsWait: g_difficulty past its five names");
    else name = h3::ui::screens::ArrayText(data.early.db.texts, 10, difficulty);  // g_difficulty
    h3::ui::menu::CongratsWait(menuWorld, labels, name.c_str(), rank.c_str(), base, score, days);
}

// lostGame GOG 0x4ee2b0: the defeat video (34) with "UltimateLose", the wait (h3::ui::menu::LostGameWait: a click or a
// key; the video is not played: at once), the video's close, the fade, then the music's end unless the player ended it.
void App::LostGame() {
    const h3::ui::WindowManager::CentredScope centred(*wm);
    // HD.UI.HiRezCore: HiHook 0x4ee940 (HD_SOD 0x010137f0): the screen black with HD's frame first; the patch 0x4ee984
    // makes the three pauses 0 ms long.
    constexpr DWORD kPause = 500;
    const bool hdFrame = wm->HdFrame(true);
    VideoOpen(34, 0, 0, 0, 0, 0, 1, 1);
    SoundStartMp3("UltimateLose", 1, true);  // soundManager::startMP3 GOG 0x59acb0 (played once)
    if (av) {
        for (int i = 0; i < 3; ++i) {
            Sleep(hdFrame ? 0 : kPause);
            av->ServiceSounds();
        }
    }
    const bool done = h3::ui::menu::LostGameWait(menuWorld, data.early.startup.prefs.firstTimeThrough != 0);
    VideoClose();
    wm->FadeScreen(1, 4, false);
    // Until the track ends unless the player ended the wait (serviceSounds, Sleep(100), AIL_stream_status).
    if (av) av->WaitMusicEnd(done);
}

// SCampaign::getCurrentScenario()->m_completed: the campaign's current scenario was scored (a won scenario's save).
// The original reads m_mapScores[m_currentMap] unchecked (oldmain's runGame, the save window's Back): a current map
// outside the scores (a hacked save) reads past the vector, which is not modelled: logged as a refusal, false.
bool App::CampaignMapScored() {
    const std::optional<bool> completed = h3::campaign::CurrentScenarioCompleted(campaignState);
    if (!completed)
        Log("getCurrentScenario not reproduced: the current map " + std::to_string(int(campaignState.currentMap)) +
            " is outside the " + std::to_string(campaignState.results.size()) + " map scores");
    return completed.value_or(false);
}

// oldmain's end of a game (kb.cpp, inlined into oldmain 0x4ee3e0), after the adventure's loop or for a scenario scored
// already. A defeat: lostGame. A campaign's win: completeCurrentMap, the won scenario's save (saveGame(1)), the
// epilogue; the third and the eighteenth campaigns end with their video and the congratulations; a finished campaign
// shows the congratulations and the next set's campaign window (none after the last, 20); an unfinished one the next
// scenario's briefing. Whatever the last window left in dialogReturn, unless it is CANCEL the game runs again (the
// next scenario; the original's goto runGame). A scenario's win outside a campaign: the congratulations. true: run
// the game again.
bool App::EndOfGame(bool campaignScored) {
    constexpr int kScored = 2;  // g_gameResultCampaignMapScored
    constexpr int kCampaign3 = 3, kCampaign18 = 18, kLastCampaign = 20;  // g_campaignOrdinal03, 18, Last
    if (!campaignScored && !state.gameOver) return false;
    ++gamesEnded;
    RemoteCleanupLocal();  // remoteCleanup GOG 0x5544b0 (its local part)
    lobby.completeDrawEnabled = 1;
    SetPointer(0, 0);
    // not ported: sprintf(g_winText, CAMPAIGN_COMPLETE_FORMAT, getCurrentTurn()) - g_winText is not read on these paths.
    if (!state.defeatedAllPlayers) {
        LostGame();
    } else if (lobby.inCampaign) {
        std::vector<uint8_t> bytes;
        const std::optional<h3::campaign::Campaign> c = LoadCampaignFile(campaignState.fileName, bytes);
        if (!c) {
            Log("the campaign's file did not load after the scenario");
            state.gameOver = 0;
            return false;
        }
        // SCampaign::campaignComplete GOG 0x4897d0: true when no map score is incomplete (also with no scores).
        const auto complete = [&] { return h3::campaign::CampaignComplete(campaignState); };
        if (state.defeatedAllPlayers != kScored) {
            // CampaignHeaderStruct::load, completeCurrentMap over the game the scenario left.
            const h3::map::NewMapGame& g = state.game;
            h3::campaign::CampaignGame cg;
            h3::campaign::ScoreGame& o = cg.score;
            o.day = g.date.day;
            o.week = g.date.week;
            o.month = g.date.month;
            o.difficulty = int8_t(lobby.setup[h3::ui::menu::setup::kDifficulty]);
            o.localGamePos = lobby.localGamePos;
            o.normalVictory = state.normalVictory;
            std::vector<h3::campaign::HeroBytes> heroes(g.heroes.size());
            for (size_t h = 0; h < heroes.size(); ++h) {
                h3::game::HeroToBytes(g.heroes[h], heroes[h].data());
                heroes[h].biography = g.heroes[h].biography;
            }
            cg.heroes = &heroes;
            for (const h3::game::TownState& t : g.towns) cg.townGarrisons.push_back(t.garrisonHero);
            for (int p = 0; p < 8; ++p) {
                const h3::map::PlayerState& ps = g.players[size_t(p)];
                h3::campaign::CampaignGame::Player& pl = cg.players[size_t(p)];
                pl.numHeroes = ps.heroCount;
                for (int h = 0; h < 8; ++h) pl.heroes[size_t(h)] = ps.heroes[size_t(h)];
                pl.numTowns = ps.townCount;
                for (int t = 0; t < 48; ++t) pl.towns[size_t(t)] = g.playerTowns[size_t(p)].towns[size_t(t)];
                o.human[size_t(p)] = ps.human;
                o.towns[size_t(p)] = ps.townCount;
            }
            if (!h3::campaign::CompleteCurrentMap(campaignState, *c, cg, scoreConstants)) {
                Log("completeCurrentMap not reproduced");
                state.gameOver = 0;
                return false;
            }
            SyncCampaignRecord();
            SaveGame(true);  // saveGame(1): the won scenario's save
            {  // SCampaign::playScenarioEpilogue: the texts it plays (MapTextStruct::play).
                struct Texts : h3::campaign::ScenarioTextHost {
                    App& app;
                    explicit Texts(App& a) : app(a) {}
                    void StopAllSamples() override { app.StopAllSamples(); }
                    void PlayMapText(int32_t, bool, const h3::campaign::MapText& t) override { app.PlayCampaignText(t); }
                } texts(*this);
                if (!h3::campaign::PlayScenarioEpilogue(campaignState, *c, texts)) Log("playScenarioEpilogue not reproduced");
            }
            const int cur = campaignState.currentCampaign;
            if ((cur == kCampaign3 && complete()) || (cur == kCampaign18 && complete())) {
                if (cur == kCampaign3) PlayFramedVideo(32, "IntroRim.pcx");
                ShowCongrats(0);
                if (showHighScore) {
                    showHighScore = 0;
                    ViewHighScores();
                }
                state.gameOver = 0;
                lobby.inCampaign = false;  // g_inCampaign = 0 (GOG 0x4ef9e2)
                state.game.campaign = false;
                return false;  // continue: the main menu
            }
        }
        const int cur = campaignState.currentCampaign;
        const int nextCampaign = cur < 7 ? 0 : (cur >= 13) + 1;
        if (complete() && state.defeatedAllPlayers != kScored) {
            ShowCongrats(0);
            if (showHighScore) {
                showHighScore = 0;
                ViewHighScores();
            }
            if (cur != kLastCampaign && DoCampaignWindow(false, nextCampaign)) {
                state.gameOver = 0;
                return true;  // g_runStartEventsOnEntry = 1; goto runGame
            }
            // `cmp [esi+4],0x14; jz 0x4eff2b` and the window's cancel (0x4efacd): straight to the common end - this
            // branch never tests the stale dialogReturn (only the scored and briefing branches do, 0x4efc2e).
            state.gameOver = 0;
            return false;
        } else if (state.defeatedAllPlayers == kScored && complete()) {
            if (cur != kLastCampaign) DoCampaignWindow(false, nextCampaign);
        } else {
            if (!LoadCampaignTables()) {
                state.gameOver = 0;
                return false;
            }
            CampaignBrief brief(briefWorld, false, false);  // TCampaignBrief(0, 0): the next scenario
            brief.DoModal();
        }
        if (wm->dialogReturn != h3::ui::kReturnCancel) {
            state.gameOver = 0;
            return true;  // g_runStartEventsOnEntry = 1; goto runGame
        }
    } else {
        ShowCongrats(1);
        if (!showHighScore)
            wm->colorCyclingOn = 1;
        else
            StartMusic("Win Scenario");
    }
    state.gameOver = 0;
    if (showHighScore) {
        showHighScore = 0;
        ViewHighScores();
    }
    return false;
}

}  // namespace app
