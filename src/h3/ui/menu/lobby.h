#pragma once
// The scenario selection window (the lobby: new game, load game, the random map's options) — homm3-decomp
// singleselectionwindow.cpp and newgame.cpp; GOG addresses.
//   TSingleSelectionWindow (0x1970): constructor 0x579960 (startMouseThread / stopMouseThread inlined),
//   createRandomMapOptionWidgets 0x57d170, setupNewGameMode 0x57f740, showWidget 0x57fb20, updateMainWindow 0x57fb90,
//   turnOffScenarioOptions 0x5819a0, turnOffAdvancedOptions 0x581b20, hideRandomMapOptions 0x581d80, getHeaders
//   0x582b40, setMapHeaders 0x582e90, getHeader 0x583170, updateGameVars 0x583580 (applyHeaderToGame inlined),
//   makeHeroFilter 0x583890, destructor 0x583b40, getMapName 0x584010, drawBasicMapInfo 0x5840f0 (getVCText /
//   getLCText inlined), update 0x584550, doModal 0x584bf0, setHumanSlot 0x584c40, sortMaps 0x585050 with the
//   TSortMapsBy* predicates (0x5903b0, 0x590e00, 0x591190, 0x591cb0, 0x592030; by size expanded) under VC6's
//   std::sort, updateAllyEnemyFlags 0x585300, setCurrentMap 0x585500, setDifficultyHiLite 0x586060, highlightFile
//   0x58d3e0, the update callback 0x58e2d0, CNetPlayerHandler::addNewPlayer 0x577be0 / getPlayerInPos 0x577bb0,
//   getCommonGameVersion 0x58ea00, setNewPlayerSlot 0x58e700 (its single-player arm), CHotspotWidget 0x575220 /
//   main 0x575290, CSaveScreen (save 0x557350, restore 0x557390).
//   newgame.cpp: getAlignmentCount 0x5132b0, pickAlignment 0x5132d0, game::initNewGame 0x513320 (from a file).
// The game state is the screens' (ScreenWorld::game: the heroes, the scenario state setupOrigData resets, the map
// header, the RNG) plus LobbyGame (the setup options, the session's globals). The map and save files come through
// LobbyHost (the original's _findfirst / chdir / TGzFile / CreateFile over the game folder).
// Not modelled (refused through ScreenWorld::Refuse when met): the network lobby (g_remoteOn: the host, the chat,
// the messages, the header transfer), the save-game mode (advManager's SaveGame), the tutorial's file specs.
// not ported: CDPlayHeroes::setNetMsgHandler GOG 0x553770 — the network lobby's message handler.
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <map>

#include "h3/game/game_ids.h"
#include "h3/game/texts.h"
#include "h3/map/game_setup.h"
#include "h3/map/h3m_header.h"
#include "h3/map/h3m_io.h"
#include "h3/map/h3m_random.h"
#include "h3/res/exe_image.h"
#include "h3/rmg/generator.h"
#include "h3/save/save_game.h"
#include "h3/ui/dialog.h"
#include "h3/ui/menu/hd_folders.h"
#include "h3/ui/menu/hd_random_map.h"
#include "h3/ui/menu/hot_seat.h"
#include "h3/ui/menu/lobby_net.h"
#include "h3/ui/menu/main_menu.h"
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::menu {

// SGameSetupOptions (0x1cc; game +0x1f6a0) as its bytes.
constexpr size_t kSetupSize = 0x1cc;
using SetupOptions = std::array<uint8_t, kSetupSize>;
namespace setup {
constexpr size_t kColor = 0x00, kHandicap = 0x08, kAlignment = 0x10, kPlayerPos = 0x30, kDifficulty = 0x38,
                 kFilename = 0x39, kFilenameSize = 251, kPath = 0x134, kPathSize = 100, kCanFlip = 0x198,
                 kCurSelected = 0x1a0, kFileInitialized = 0x1a1, kInitNumHumans = 0x1a2, kTurnDuration = 0x1a3,
                 kStartingHero = 0x1a4, kStartingBonus = 0x1c4;
}  // namespace setup
// hasMultipleTowns over the game's map header (a seat whose town the player picks).
bool HasMultipleTowns(const map::MapHeader& h, int gamePos);
// The SGameSetupOptions constructor 0x45ac20.
SetupOptions DefaultSetup();
// game::m_setup before any lobby wrote it: the game object's zeros and earlySetup's initVars strcpy of "test.h3m"
// (0x67f5c8) into the file name (a campaign started from the menu keeps it: no lobby runs).
SetupOptions InitialGameSetup();
int32_t SetupI32(const SetupOptions& s, size_t off);
void SetSetupI32(SetupOptions& s, size_t off, int32_t v);
inline int8_t SetupI8(const SetupOptions& s, size_t off) { return int8_t(s[off]); }

// The map header's fields the lobby reads (CMapHeaderData; re/notes/h3m.md §2).
namespace hdr {
constexpr size_t kVersion = 0x00, kIsPlayable = 0x04, kDifficulty = 0x05, kNumPlayers = 0x06, kMaxHumans = 0x08,
                 kNumTeams = 0x0c, kTeams = 0x0d, kSize = 0x18, kVictory = 0x30, kVictoryAllowNormal = 0x31,
                 kLoss = 0x7c, kSlots = 0xa0, kSlotSize = 0x44, kCanBeHuman = 0, kCanBeComputer = 1,
                 kLegalAlignments = 8;
}  // namespace hdr

// One row of the file list (GameSelectionHeadersStruct, 0xca4; constructor 0x578e00): the map header, the setup the
// header gave, the heroes' availability, the title and description, the file's time; the saved-game header in the
// load mode.
struct SavedRowHeader {
    uint8_t campaign = 0;
    int32_t mapKind = 2;
    std::array<uint8_t, 0x20> headerStack{};
    map::MapHeader mapInfo;
    std::array<uint8_t, 0x1cc> setupOptions{};
    save::CampaignInfo campaignInfo;
    std::string saveName;
    std::array<uint8_t, 0x15f> nameBuffer{};
    int16_t f1f454 = 0;
    int8_t f1f635 = 0;
    std::array<uint8_t, game::kPlayerCount> isDead{};
    std::array<uint32_t, game::kPlayerCount> human{};
    int32_t currentPlayer = 0;
};
struct SelectionHeader {
    SelectionHeader();
    // The rows' copies (sortMaps' moves, getHeaders' push_back, onDeleteFile's erase) copy the record whole; our
    // record keeps only the saved-game header's fields the lobby reads, so the compiler-generated members cover:
    //   GameSelectionHeadersStruct::operator= GOG 0x578440 (the memberwise copy; inlined here: the slots'
    //   CMapHeaderData::TPlayerSlotAttributes::operator= GOG 0x45cf70 with its heroes' vector of
    //   type_map_hero_identity::operator= GOG 0x45d8e0 / its scalar deleting destructor GOG 0x45da40 (the name's
    //   string: Sign::~Sign GOG 0x4b9230), and the saved
    //   header's SCampaign::operator= GOG 0x4bdc70),
    //   std::vector<CampaignScenarioInfo>::vector GOG 0x594290 (in SavedGameHeader's copy constructor) and
    //   std::vector<hero>::vector GOG 0x58fef0 (in SCampaign's copy constructor: the campaign's heroes).
    SelectionHeader(const SelectionHeader&) = default;
    // GameSelectionHeadersStruct::operator= GOG 0x578440.
    SelectionHeader& operator=(const SelectionHeader&) = default;
    map::MapHeader header;                      // +0x000
    SetupOptions setup;                         // +0x304
    std::array<uint8_t, 156> heroAvailability{};  // +0x4f0
    std::array<char, 0x3d> title{};             // +0x58c
    std::array<char, 0x12d> description{};      // +0x5c9
    uint64_t fileTime = 0;                      // +0x6f8 (FILETIME)
    // SavedGameHeader (+0x700) as far as the lobby reads it.
    int32_t savedVersion = 0;                   // +0x708
    int32_t gameVersion = 0;                    // +0x70c
    bool campaignGame = false;                  // +0xbe0
    int32_t campaign = 0;                       // +0xbe8: the campaign's index
    std::array<uint8_t, game::kPlayerCount> deadPlayer{};        // m_deadPlayer
    std::array<int32_t, game::kPlayerCount> humanPlayer{};       // m_humanPlayer
    // +0x4d0 m_wasHuman: the constructor never writes it (the stack's in the image); a network row carries it.
    std::array<int32_t, game::kPlayerCount> wasHuman{};
    // The whole SavedGameHeader (+0x700) of a saved game's row, as the network row serializes it (the load mode's
    // rows and the rows received); null: the constructor's (SavedGameHeader::SavedGameHeader GOG 0x4bc0e0).
    std::shared_ptr<const SavedRowHeader> saved;
    // The map header came through NewSMapHeader::load (a network row): the bytes the load does not write are the
    // receiving message's stack in the original.
    bool loadedHeader = false;
};

// A selection header's title (61 bytes, +0x58c) and description (301 bytes, +0x5c9) are one run of bytes in the
// original's record (DI-Q8-8). StrcpyHeaderText: strcpy(record + at, text) within that run - a title of 61+
// characters goes on into the description; false (not reproduced): the text runs past the description into the
// record's padding and FILETIME. HeaderTitle: the title read as a C string (std::string::assign(m_title) in
// NewSMapHeader::assignData): a title with no NUL in its field goes on into the description.
constexpr size_t kHeaderTitleSize = 0x3d, kHeaderTextRunSize = 0x3d + 0x12d;
bool StrcpyHeaderText(SelectionHeader& h, size_t at, const char* text);
std::string HeaderTitle(const SelectionHeader& h);

// What the lobby takes from outside the window system.
// The recording that leads to a saved game: what the window tells of it, or why there is none.
struct SaveReplay {
    bool there = false;
    std::string about;
    int day = 0;  // of the save; 0: not known
};

class LobbyHost {
public:
    virtual ~LobbyHost() = default;
    // _findfirst / _findnext over `spec` in the directory (relative to the game folder), in the order the file system
    // gives them.
    virtual std::vector<std::string> FindFiles(const std::string& dir, const char* spec) = 0;
    // The same with each file's _finddata_t::time_write (the local last-write time in seconds).
    virtual std::vector<std::pair<std::string, int32_t>> FindFilesWithTimes(const std::string& dir, const char* spec) = 0;
    // TGzFile over dir\name ("" when the directory is the game folder); null when it does not open.
    virtual std::unique_ptr<map::MapFile> OpenGz(const std::string& dir, const std::string& name) = 0;
    // CreateFileA + GetFileTime (the last write time); false when the file does not open.
    virtual bool FileTime(const std::string& dir, const std::string& name, uint64_t& time) = 0;
    // FileTimeToLocalFileTime + FileTimeToSystemTime: month, day, year, hour, minute.
    virtual void LocalTime(uint64_t time, int out[5]) = 0;
    // startMouseThread / stopMouseThread (a thread that keeps the pointer moving while the headers load).
    virtual void MouseThread(bool on) = 0;
    // not ported here (the host's): remoteCleanup GOG 0x5544b0 (h3/game/remote_local: the game mode and the protocol
    // back to single, the chat cleared); the lobby clears its netProtocol itself.
    virtual void RemoteCleanup() {}
    // showProgressBar 0x4ed350 (show) and incProgressBar(1) 0x4ed2a0.
    virtual void ProgressBar(bool show) = 0;
    // unloadProgressBar GOG 0x4ed450: the loading screen's bar taken down (the received game's failed transfer).
    virtual void UnloadProgressBar() {}
    // game::newMap(path, name, playerHeroFaces, gameVersion) 0x4c0520: the new game is made from the setup (the map's
    // load belongs to h3/map; the lobby's part ends with this call). false: the file did not open.
    virtual bool NewMap(const std::string& path, const std::string& name, const std::array<int32_t, game::kPlayerCount>& heroFaces,
                        int gameVersion) = 0;
    // HD's 0x010ba4e0 right after newMap in a hot seat or a network game: the game saved as "GAME_BEGIN" in the map's folder.
    virtual void SaveGameBegin() {}
    // HD.Misc.TournamentSaver: the folder below games of the running game's days, made if it is not there; empty: the map
    // has no title.
    virtual std::string OwnSaveFolder() { return {}; }
    // The decompressed bytes of a saved game (TGzFile over games\name); false when it does not open. *errorAt: where
    // gzread fails (SIZE_MAX: the data simply ends).
    virtual bool ReadGz(const std::string& dir, const std::string& name, std::vector<uint8_t>& data, size_t* errorAt,
                        size_t most = SIZE_MAX) = 0;
    // DeleteFileA(dir\name) (the load window's Delete key).
    virtual void RemoveFile(const std::string& dir, const std::string& name) = 0;
    // game::loadGame(filename, 0, 0) 0x4bf330: the saved game is loaded (h3/save; the lobby's part ends with the call).
    virtual void LoadGame(const std::string& filename) = 0;
    // Ours, for HD's folders: the sub-folders of a directory ("maps\\a"), in the order the file system gives them;
    // whether one is there; loadGame of a file in a sub-folder of games.
    virtual std::vector<std::string> FindFolders(const std::string&) { return {}; }
    virtual bool FolderExists(const std::string&) { return false; }
    virtual void LoadGameFrom(const std::string& dir, const std::string& name) { LoadGame(dir + "\\" + name); }
    // HD's templates: the folders of _HD3_Data\\Templates with an rmg.txt; one's rmg.txt ("" the game's own).
    virtual std::vector<std::string> HdTemplates() { return {}; }
    virtual void ReadRmgTable(const std::string& templateName, res::TextTable& table) { (void)templateName, (void)table; }
    // HD.UI.Ext.ScenarioMgr.Settings, kept between the runs of the program.
    virtual std::vector<int32_t> LoadScenarioSettings() { return {}; }
    virtual void SaveScenarioSettings(const std::vector<int32_t>&) {}
    virtual std::tm UtcNow() { return {}; }  // GetSystemTime
    // TRandomMapRequest::generate(path, progress) 0x54c090 (h3/rmg GenerateRandomMap): the generator writes the map
    // file; the progress window (the lobby's TRandomMapProgress) gets the generator's setTotal / advance calls at its
    // points (BT2-B3). Returns ERandomMapResult (0 ok, 1 open, 2 write, 3 failed).
    virtual int GenerateRandomMap(rmg::GeneratorRequest& request, const std::string& path, rmg::ProgressBar* progress) = 0;
    // writePrefs 0x50c1b0 (the preferences into the registry): the player's name changed.
    virtual void WritePrefs() {}
    // getGameVersion (inlined into TSingleSelectionWindow's constructor GOG 0x579960, in every mode, with or without a
    // network): the ProductVersion of the exe (TFileVersionInfo), "" when it has none.
    virtual const char* GameVersion() { return ""; }
    // The window wrote LobbyGame::setup over a game (the save / load window's selected header, its restore at the end):
    // in the original that is game::m_setup itself, so the game's host mirrors it into the game it holds.
    virtual void GameSetupWritten() {}
    // Ours, for the load window's tab "Replays": the recordings are looked through anew (false: there is no such tab);
    // the one of a saved game; it is played up to that save, the call comes back when its window closes.
    virtual bool ReplaysListed() { return false; }
    virtual SaveReplay ReplayOf(const std::string& dir, const std::string& name) { return (void)dir, (void)name, SaveReplay{}; }
    enum class Watched { kNot, kClosed, kToLoad };  // kNot: it could not be shown; kToLoad: left to load another game
    virtual Watched WatchReplay(const std::string& dir, const std::string& name) { return (void)dir, (void)name, Watched::kNot; }
};

// CNetPlayerHandlerPlayer (0x7c) as far as a single-player lobby uses it.
struct LobbyPlayer {
    uint32_t dpid = 0;        // +0x00
    char name[24] = {};       // +0x04: CNetPlayerInfo's 24 bytes up to the version (GF-F02)
    int32_t version = 0;      // +0x1c
    int heroIndex = -1;       // +0x20
    int townIndex = -1;       // +0x24
    int availableHeroesCount = 0;  // +0x28
    std::array<int, 16> availableHeroes{};  // +0x2c
    int startBonusIndex = 3;  // +0x6c
    int playerPos = -1;       // +0x70
    int color = -1;           // +0x74
    int8_t handicap = 0;      // +0x78
    static constexpr size_t kTailSize = 3;
    uint8_t padding[kTailSize] = {};  // +0x79: the record's tail (a name run over it keeps its bytes)
};
static_assert(sizeof(LobbyPlayer) == 0x7c, "CNetPlayerHandler's record");

// HD.Fix.RMG.StartingHeroInPrison's lobby record of one seat (LoHook 0x586634 in generateRandomMap's seat loop,
// HD_SOD 0x01034870): -1 when the seat's heroIndex is negative, else availableHeroes[heroIndex] read unchecked (an
// index past 15 reads the record's later fields, as the handler does). false: an index past the record (the handler
// reads the next record or beyond; not reproduced).
bool LobbyRecordedHero(const LobbyPlayer& p, int32_t& hero);

// TSingleSelectionWindow::getCommonGameVersion GOG 0x58ea00: the highest edition (0..3) every joined human player's
// features have. *refusedLine (when given) gets the line of the first refusal: a version whose table entry is unknown
// memory, or no common edition (the original's bitset throws).
int CommonGameVersion(const LobbyPlayer* players, int count, int* refusedLine);

// TSingleSelectionWindow::drawBasicMapInfo's condition texts with the original's unchecked index (lobby.cpp).
const char* ConditionText(const game::GameTexts& texts, bool loss, int index);

// The lobby's part of the game and of the session's globals.
struct LobbyGame {
    SetupOptions setup = InitialGameSetup();  // game +0x1f6a0
    std::array<uint8_t, game::kPlayerCount> playerDisabled{};  // game +0x1f636 (the save's dead players)
    int lastDiff = 1;                         // g_lastDiff 0x683454
    std::string mapFileName = "Arrogance.h3m";   // g_mapFileName 0x683238 (260)
    std::string newGameFileName = "NEWGAME.gm1";  // g_newGameFileName 0x68333c (260)
    // The save mode's globals: g_saveGameName 0x69fc2c (351; saveValid's name without the extension, empty when the
    // window was left) and g_saveGameSuffix (saveGame's ".GM<humans>" or ".CGM").
    std::string saveGameName;
    std::string saveGameSuffix = ".GM1";
    bool campaignScenarioCompleted = false;  // the campaign's current scenario is won (the save window has no Back)
    bool selectionCampaignMode = false;       // 0x69fd90
    int visibleRows = 18;                     // g_scenarioListVisibleRows 0x69fdc8
    bool notifyNoSaved = false;               // 0x69fda0
    int numHumanPlayers = 1;                  // g_numHumanPlayers 0x699274
    bool inCampaign = false;                  // g_inCampaign 0x69774c
    bool remoteOn = false;                    // g_remoteOn 0x69954c (refused)
    int netProtocol = 0;                      // g_mpNetProtocol 0x6989f0 (3: hot seat)
    // g_hotSeatMan 0x69ca50: the hot seat's roster (multiplayer_window.h); setupNewGameMode / setupLoadGameMode seat
    // its players and delete it.
    std::unique_ptr<HotSeatMan> hotSeatMan;
    int videoGameState = 3;                   // g_videoGameState: the game's edition (3: SoD)
    std::string networkDefaultName;           // g_config.m_networkDefaultName (the player's name)
    std::array<int32_t, game::kPlayerCount> newMapStartingBonus{};    // 0x69fbf8
    std::array<int32_t, game::kPlayerCount> startingHeroOverrides{};  // 0x69fb24
    int otherHover = -1, lastHover = -1;      // 0x68346c, 0x683470
    // What beginNewGame leaves for the game: the players' seats and the first player.
    int localGamePos = 0;          // g_localGamePos 0x699554
    int netLocalGamePos = 0;       // g_netLocalGamePos 0x69cca8
    int curWatchPlayer = 0;        // g_curWatchPlayer 0x69778c
    int mapVisibilityBit = 0;      // g_mapVisibilityBit (byte)
    int curPlayerBit = 0;          // g_curPlayerBit 0x69ccc4 (byte)
    int currentPlayer = 0;         // g_currentPlayer 0x69ccb0 (as an index)
    int completeDrawEnabled = 1;   // g_completeDrawEnabled 0x6989c0
    uint32_t turnDurationMs = 0;   // g_turnDuration.m_currDuration (setDuration: the start time cleared)
    std::string mapName;           // g_mapName 0x6993e0 (256)
    // The game's map header may hold the random setup's uninitialized bytes (set once the random setup was applied).
    bool headerUndefined = false;
    std::array<int32_t, game::kPlayerCount> wasHuman{};  // g_wasHuman 0x69fda4: the loaded save's human players
    // What the last setupOrigData left (map::ApplyOrigData wrote the shared model's part; the game's host applies the
    // rest when the game begins: play::ApplyOrigData).
    map::OrigData origData;
    int playerTurn = 0;                 // g_playerTurn 0x69d810
    // g_thisNetPlayerInfo 0x69d608 (name, dpid, version).
    char thisName[21] = {};
    uint32_t thisDpid = 0;
    int32_t thisVersion = 0;
    HdFolders folders;  // HD.UI.Ext.ScenarioMgr.Folders
    HdScenarioSetup hdSetup;  // HD.UI.Ext.ScenarioMgr
    HdSeatChoices hdSeats;    // HD+'s starting heroes (Options::Hd::computerHeroes)
    // The hot seat's save window (Options::Hd::hotSeatNames) offers the day as a name until the game was once saved
    // under a name of the player's: HD+'s flag (HW_SOD 0x100477d7, cleared with every new adventure window) and the day.
    bool hdHotSeatSaved = false;
    std::string hdSaveDay;
    bool replaysTab = false;  // the load window's tab in front, as it was left
};

struct LobbyWorld {
    MenuWorld* menu = nullptr;
    const res::ExeImage* exe = nullptr;  // the hero table's 163 portraits (akHeroTraits past its 156 heroes)  // the UI, the texts, the screens' host (dialogs, music, video), the menu host
    LobbyHost* host = nullptr;
    LobbyGame* lobby = nullptr;
    const game::HeroTables* heroTables = nullptr;  // setupOrigData's hero::initialize
    // playerData's bytes the shared model does not hold (play::GameState::rest.players' records): playerData::init
    // sets the death countdown and the flags there. Null: not kept.
    std::array<std::array<uint8_t, 0x168>*, game::kPlayerCount> playerRecords{};
    // The network lobby (g_remoteOn): the session and the chat (g_chatMan with its host). Null outside a network game.
    LobbyNetHost* net = nullptr;
    advmap::ChatManager* chat = nullptr;
    const advmap::ChatHost* chatHost = nullptr;
    screens::ScreenWorld& Screens() const { return *menu->screens; }
    map::NewMapGame& Game() const { return *menu->screens->game; }
};

// newgame.cpp's getAlignmentCount and pickAlignment(legalAlignments, getFirstAvail) on the game's RNG.
int AlignmentCount(int legalAlignments);
int PickAlignment(Random& rng, int legalAlignments, bool getFirstAvail);
// getResourceBonusCaption GOG 0x576e00 / getResourceBonusDescription GOG 0x576e80: the genrltxt line of a town type's
// resource bonus caption or description (Rampart, Tower, Inferno and Conflux, Dungeon have their own; the default).
int ResourceBonusLine(int townType, bool description);
// game::initNewGame(difficulty, version, 0, 0) for the setup's file: NewSMapHeader::get, applyMapHeaderAvailability,
// then the seats. false: what the port does not reproduce (the header's refusals).
// header: the header given (initNewGame's mapHeader argument), else read from the setup's file.
bool InitNewGame(LobbyWorld& w, int difficulty, int version, const map::MapHeader* header = nullptr);
// NewSMapHeader::get GOG 0x4c5e00: the header of path\name into h; -1 when it cannot be read.
int GetMapHeader(LobbyWorld& w, const std::string& path, const std::string& name, int campaignMap, map::MapHeader& h);

// TSingleSelectionWindow::getHeroName's last step (GOG 0x58d1f0): m_heroes[heroId].m_name, unchecked. Past the array
// the bytes of the game's next fields (map::GameTailByte); nullopt where they are not held (heap pointers, the
// players and the towns' vector before m_heroAvailability), refused by the caller.
std::optional<std::string> HeroRecordName(map::NewMapGame& g, int32_t heroId);

// TRandomMapProgress (0x28; constructor 0x576f00, destructor 0x5770c0, updateProgressBar 0x577180, setTotal 0x577300,
// advance 0x577320): a 320 x 128 dialog with "Creating map" and a two-row bar of loadprog.def frames, shown while the
// generator runs. A type_progress_bar (rmg::ProgressBar: steps +4, done +8): the generator calls SetTotal / Advance.
class RandomMapProgress : public rmg::ProgressBar {
public:
    RandomMapProgress(Ui& ui, const char* caption, int totalSteps);
    ~RandomMapProgress() override;
    void SetTotal(int32_t totalSteps) override;
    void Advance(int32_t amount) override;
    void UpdateProgressBar();
    Ui& ui;
    std::unique_ptr<DialogBox> window;
    std::vector<std::unique_ptr<Widget>> widgets;
    res::Def* barSprite = nullptr;
    int drawnPosition = 0;
};

// CHotspotWidget (0x30; constructor 0x575220 over widget's default constructor, main 0x575290): an invisible
// rectangle that sends select / deselect (left button) or a right select. The default constructor leaves the style
// as the heap had it; here 0.
class HotspotWidget : public Widget {
public:
    HotspotWidget(Ui& ui, int x, int y, int w, int h, int id);
    int Main(Message& msg) override;
};

// CSaveScreen (0x44): a saved rectangle of the screen.
struct SaveScreen {
    // CSaveScreen::CSaveScreen GOG 0x5572e0: the bitmap (Bitmap16Bit::Bitmap16Bit GOG 0x44df70, the member), nothing
    // saved at 0, 0.
    SaveScreen(int w, int h) : bitmap(w, h) {}
    // CSaveScreen::isSaved GOG 0x557400.
    bool IsSaved() const { return saved; }
    Bitmap16 bitmap;
    bool saved = false;
    int x = 0, y = 0;
};

// sortMaps GOG 0x585050's sort of the source list: how 0 the name, 1 the size, 2 the version, 3 the players, 4 the
// victory, 5 the loss (SortMaps' `how`); dir the window's m_sortDirection, net its m_saveMode || m_loadMode (the name
// sort on the file names with the autosaves' prefix). VC6's unstable std::sort: ties end as its algorithm leaves them.
void SortSelectionHeaders(std::vector<SelectionHeader>& src, int how, bool dir, bool net);

class LobbyWindow;

// setCurrentMap's g_handiText[handicap] GOG 0x6a7800 for a saved handicap byte (unchecked: the text globals around the
// table, see lobby.cpp); nullptr where it reads no text.
const char* HandicapText(const game::GameTexts& t, int handicap);

// CEnterNameEdit (onKeyPress 0x57cdc0, onKillFocus 0x57cee0, onEnter inlined): a seat's name edit; Enter or losing the
// focus hides it and hands the name to onNameChange.
class EnterNameEdit : public TextEntry {
public:
    EnterNameEdit(Ui& ui, LobbyWindow& lobby, int x, int y, int id);
    int OnKeyPress(Message& msg) override;
    void OnKillFocus() override;
    int OnEnter();
    LobbyWindow& lobby;
};

// CSaveGameEdit (vtable 0x641c60: onKeyPress 0x57d0b0, ignoreKey 0x57cfe0): the save window's file name; a name
// other than the highlighted file's deselects the row.
class SaveGameEdit : public TextEntry {
public:
    SaveGameEdit(Ui& ui, LobbyWindow& lobby, const char* text);
    int OnKeyPress(Message& msg) override;
    bool IgnoreKey(const Message& msg) const override;
    LobbyWindow& lobby;
};

// g_saveHeader 0x69fdb8 (a whole game in the original): backupGameHeaders 0x577530 keeps what the save window's list
// overwrites in the game - the map header, the setup, the players, the heroes' availability, the dead players and the
// local seat (g_saveCurPlayer 0x69fb0c) - and puts it back when the window closes or no row is selected.
struct SaveHeaderBackup {
    map::MapHeader header;
    SetupOptions setup{};
    std::array<map::PlayerState, game::kPlayerCount> players{};
    std::vector<uint8_t> heroOwner;
    std::array<uint8_t, game::kPlayerCount> playerDisabled{};
    int netLocalGamePos = 0;
};

class LobbyWindow : public screens::AdvPopup {
public:
    enum : int { kNewGame = 0, kLoadGame = 1, kSaveGame = 2 };
    // Where the window stands and its two backgrounds: the original's, or HD's (HdPlace).
    static constexpr int kPanelX = 396, kPanelW = 370, kTeamsX = 456;
    struct Place {
        int x = 0, y = 0, w = kScreenWidth, h = kScreenHeight;
        uint32_t type = 0;
        int backX = 0, backY = 0, backW = kScreenWidth, backH = kScreenHeight;  // gamselb%d.pcx
        int panelX = kPanelX, panelW = kPanelW;  // GSelPop1.pcx / hd_gselp.pcx, at y 6
        int teamsX = kTeamsX;                    // the team alignment's hotspot
    };
    static Place HdPlace();
    // The file's time in drawBasicMapInfo (0x584476..0x584498): the original's rule, or with `fix`
    // HD.Fix.Crit.ScenarioMgr.MapTime's.
    static bool FileTimeShown(bool fix, bool load, bool save, bool randomMaps, bool randomMapSelected, bool remote,
                              bool anyRows) {
        return fix ? !randomMapSelected && (!remote || anyRows) : load || save || randomMaps;
    }
    LobbyWindow(LobbyWorld& world, int gameMode);
    LobbyWindow(LobbyWorld& world, int gameMode, const Place& place);
    ~LobbyWindow() override;
    void DoModal(bool fadeIn) override;
    int WindowHandler(Message& msg) override;
    int ExitDialog(Message& msg) override;
    // processRightSelect 0x5822d0: the file rows take the click, the advanced options' hero, town and bonus
    // hotspots and the team alignment open their popups (lobby_popups.h), the rest is CHeroWindowEx's help.
    bool ProcessRightSelect(int id) override;
    int popupsShown = 0;  // the popups this window opened (the tests count them)
    // The update callback of doDialogDraw (-> update).
    static int UpdateCallback(Message& msg);
    // sliderFileMenu (onFileMenuSlider) and sliderDuration (onDurationSlider).
    static void FileSliderMoved(int state, Window* parent);
    static void DurationSliderMoved(int state, Window* parent);
    // sliderChatWindow GOG 0x57c7d0 (onChatWindowSlider inlined): the chat's position, the pane redrawn.
    static void ChatSliderMoved(int state, Window* parent);
    int Update();

    // The list.
    void GetHeaders(std::vector<SelectionHeader>& headers);
    void SetMapHeaders(const std::vector<SelectionHeader>& list);
    int GetHeader(const std::string& dir, const std::string& filename, SelectionHeader& h);
    void SortMaps(int how, bool sendSortMsg, bool update);
    bool HighlightFile(const std::string& filename);
    void SetCurrentMap(int map, bool update);
    void UpdateGameVars();
    void ApplyHeaderToGame(const SelectionHeader& h);
    void SetHumanSlot();
    void MakeHeroFilter();
    void UpdateAllyEnemyFlags(bool update);
    void SetDifficultyHiLite();
    const char* GetMapName(int which);
    void DrawBasicMapInfo();

    // The panels.
    void CreateRandomMapOptionWidgets();
    void SetupNewGameMode();
    void ShowWidget(int id);
    void UpdateMainWindow();
    void TurnOffScenarioOptions();
    void TurnOffAdvancedOptions();
    void HideRandomMapOptions();
    void SetupScenarioOptions(bool randomMaps);  // 0x580a70
    void OnSortMaps(int how);                    // inlined in onWidgetDeselect
    void SetFilter(int size);                    // 0x585d90
    void OnWidgetDeselect(Message& msg, bool& exitFlag, bool remoteClick = false);  // 0x5865b0

    // The seats.
    LobbyPlayer* GetPlayerInPos(int pos);
    LobbyPlayer* GetThisPlayer();
    bool AddNewPlayer(const char* name, uint32_t dpid, int32_t version);
    // CNetPlayerHandler's records and counters (+0x1064..+0x1834: 8 human and 8 computer records of 0x7c bytes, then
    // m_playerPos, m_playersCount, m_unused, m_assignedPos) as the one run of bytes they are in the original: a name
    // strcpy'd into a record without a limit runs on over the record's fields, the next records and the counters
    // (GF-F02, QR1-T3); a name is read as a C string through them.
    static constexpr size_t kHandlerRunSize = 0x7d0;
    std::array<uint8_t, kHandlerRunSize> HandlerBytes() const;
    void SetHandlerBytes(const std::array<uint8_t, kHandlerRunSize>& b);
    size_t HandlerNameAt(const LobbyPlayer& p) const;  // the record's m_name in the run
    // strcpy(p.m_name, text); false (not reproduced): the text runs past the counters into the window's next fields.
    bool HandlerStrcpy(LobbyPlayer& p, const char* text);
    // p.m_name read as a C string (to the first NUL of the run; one past the counters is refused and cut there).
    std::string HandlerName(const LobbyPlayer& p) const;
    void SetNewPlayerSlot(const char* name, uint32_t dpid, int32_t version);
    void SeatHotSeatPlayers();
    void JoinNetworkLobby();
    void SetupOrigDataNow();
    int GetUnassignedPlayerPos() const;
    bool SetNextPlayer(int pos);
    int GetCommonGameVersion();
    bool HasMultipleTowns(int gamePos);
    int GetDisplayTown(int gamePos);
    // The advanced options (setupAdvancedOptions 0x581100, drawHeroAdvancedOption 0x58d510 with calcPosition,
    // checkFaces 0x58bbc0, getHeroFace 0x58af20, updateTown 0x58cd50, canChooseTown 0x58ceb0, canChooseHero 0x58cfb0,
    // getDisplayFace 0x58d0e0, getHeroName 0x58d1f0, getHeroInPos, onPlayerPosClick 0x58b790,
    // CNetPlayerHandler::isFaceTaken 0x577d10, pickPrevAlignment / pickNextAlignment).
    void SetupAdvancedOptions();
    void DrawHeroAdvancedOption(int playerPos, bool update, int position);
    int CalcPosition(int playerPos);
    void CheckFaces();
    void GetHeroFace(int which, LobbyPlayer& player);
    bool IsFaceTaken(int face, int exclude);
    int GetGamePos(uint32_t dpid);
    void UpdateTown(int pos, int town, bool inPopup = false);
    bool CanChooseTown(int gamePos);
    bool CanChooseHero(int gamePos);
    int GetDisplayFace(int gamePos);
    std::string GetHeroName(int gamePos);
    int GetHeroInPos(int gamePos);
    bool HasRandomHero(int gamePos);
    // The random map (toggleRandomMapOptions 0x57feb0, updateRandomMapOptionWidgets 0x57ef70 with
    // refreshRandomMapOptionWidgets, rebuildRandomMapPlayerSetup 0x580430, generateRandomMap 0x5860e0,
    // getRandomMapName 0x5879a0, toggleGeneratedMapList).
    void ToggleRandomMapOptions();
    void UpdateRandomMapOptionWidgets();
    void RefreshRandomMapOptionWidgets();
    void RebuildRandomMapPlayerSetup();
    bool GenerateRandomMap(const std::string& name);
    std::string GetRandomMapName();
    void ToggleGeneratedMapList();
    bool localHeaderUndefined = false;  // the local header holds rebuildRandomMapPlayerSetup's uninitialized bytes
    bool HasNonRandomHero(int gamePos);
    void OnPlayerPosClick(int pos);
    // onNameClick 0x58b620 (the local player's name: its edit shown with the focus) and onNameChange (the name into the
    // seat, the network name and writePrefs; the row redrawn).
    void OnNameClick(int pos);
    void OnNameChange(int pos, const char* name);
    void UpdateNames();
    // Beginning the game (onBeginGame 0x58bce0, beginNewGame 0x58c570, updatePlayerPositions 0x588330 with
    // game::setupFirstPlayer 0x4c0630).
    bool OnBeginGame();
    bool BeginNewGame();
    // The load mode (setupLoadGameMode 0x57f330, getFileName 0x583f20, beginSavedGame 0x58c290, onDeleteFile 0x58dfb0).
    void SetupLoadGameMode();
    const char* GetFileName(int which);
    bool BeginSavedGame();
    void OnDeleteFile();
    // The save mode (saveValid 0x577360 with savedGameExists inlined, backupGameHeaders 0x577530).
    bool SaveValid(const std::string& filename);
    bool SavedGameExists(const std::string& name);
    void BackupGameHeaders();   // backupGameHeaders(g_saveHeader, g_game)
    void RestoreGameHeaders();  // backupGameHeaders(g_game, g_saveHeader)
    std::unique_ptr<SaveHeaderBackup> saveHeader;
    SaveGameEdit* saveGameEdit = nullptr;  // +0x1868
    void UpdatePlayerPositions(bool updateCurPlayer);
    void SetupFirstPlayer();
    LobbyPlayer& PlayerOrComputer(int pos);
    bool IsMultiPlayer() const { return lobby.remoteOn || lobby.netProtocol == 3; }
    bool IsHost() const;
    // HD's folders and the names of files (hd_folders.cpp).
    bool FoldersOn() const;
    const char* FolderAt(int row) const;  // the folder of a row of the list, null for a file's
    std::string FolderDir(const char* root) const;
    std::string OpenFolderDir(const char* root);
    void AddFolderRows(const std::string& dir, SelectionHeader& temp, std::vector<SelectionHeader>& headers);
    void MakeFolderSaveRow();
    std::string FolderKey() const;
    int FolderRow() const;
    void KeepFolderRow(int row);
    bool HighlightFolderRow();
    void FolderRowSelected();
    void DrawFolderRows();
    void OpenFolder(const std::string& name);
    bool BeginWithoutFile(const Message& msg);
    bool FolderMessage(const Message& msg);
    bool FileNameMessage(const Message& msg);
    void RememberFolder();
    // The tabs "Saves" and "Replays" of the load window (lobby_replays.cpp).
    bool HasReplayTabs() const;
    bool ReplaysShown() const;  // the second one is in front
    void CreateReplayTabs();
    void PlaceReplayTabs();
    Widget* AddOwned(std::unique_ptr<Widget> w);
    const SaveReplay& ReplayOfRow(int row);
    std::string CStrOf(int row) const;  // the row's file
    void DrawReplayRow(int row, int y, int color);  // its name, whole, and the save's day
    void DrawReplayHeading();
    void ReplayRowSelected();
    bool WatchRow();  // true: watched, this window goes too
    void ReadSavesAgain();
    int ReplayMessage(Message& msg);  // the handler's answer; 0: not its message
    std::map<std::string, SaveReplay> replays;  // of the rows seen, by their file
    // HD's messages of a network game and the players' options (hd_lobby_net.cpp).
    enum class HdNet { kPass, kTaken, kLeave };  // the original goes on; the message is done with; the window ends
    HdNet HandleHdNetMsg(const LobbyMsg& msg);
    HdNet CheckNetTags(const LobbyMsg& msg);
    void PutNetTags(LobbyMsg& m) const;
    void SendRefusal(const std::string& text, uint32_t dpid);
    void LeaveNetGame();
    void Say(const std::string& text);
    void TimedDialog(const std::string& text);
    void SendNetOptions(uint32_t dpid, bool begins);
    HdNet OnNetOptions(const LobbyMsg& msg);
    std::string netOptionsTold;  // the differences this guest was told of
    bool TellsHdSetup() const;
    void SendHdTemplate();
    void SendHdTeams();
    void SendHdRoads();
    void SendHdNewList();
    void OnHdSetupMsg(const LobbyMsg& msg);
    void AfterHdPlayerDropped();
    void ShowHdHostTemplate(const std::string& line);
    void ShowHdRoads();
    // HD's random map page and its other windows (hd_random_map.cpp).
    bool HdSetupOn() const;
    // The starting options' page as HD+ draws it (0x57a4fb, 0x584d38, 0x584d72): with `<HD+> = 1` only.
    static bool HdPlusStartPage();
    void LoadHdSetup();
    void MakeHdTemplateLines();
    void ReadHdTemplateInfo();
    void TakeHdSettings();
    void KeepHdSettings();
    void CreateHdSetupWidgets();
    void ShowHdSetup(bool on);
    void HdClick(int id);
    void FitHdOptions(bool otherTemplate);
    void RedrawHdSetup();
    void PutHdTeams();
    void ShowHdTemplateName();
    bool RunHdSeatChoice(int seat, int mouseY);
    bool HdSetupMessage(Message& msg);
    void ShowHdHeroPopup(int heroId);
    HdRandomMapNames HdNames();
    // HD+'s starting heroes of the computers (hd_random_map.cpp).
    bool HdChoosesSeats();  // the host on the random map of a new game
    bool HdFaceTaken(int index, const LobbyPlayer& player);
    void CheckHdFaces();
    void KeepHdSeats();
    void RestoreHdSeats();
    void ShowTownPopup(int townType);  // CTownDlg of processRightSelect
    int OwnWindowHandler(Message& msg);  // windowHandler itself
    int32_t hdRoads = rmg::HdMapSetup::kOriginalRoads;  // this Begin's draw
    std::string hdTitle;                                // the random map's title, empty: the original's
    void SetCurrentMapRow(int map, bool update);  // setCurrentMap itself, without HD's addition
    bool BeginGame();                             // onBeginGame itself

    LobbyWorld& lw;
    LobbyGame& lobby;
    uint32_t clickTime = 0;          // +0x60
    bool loadMode = false;           // +0x64
    bool saveMode = false;           // +0x65
    bool randomMapMode = false;      // +0x66
    int textIndex = -1;              // +0x68
    res::Def* versionIcon = nullptr;  // +0x6c
    res::Def* victoryIcon = nullptr;  // +0x70
    res::Def* lossIcon = nullptr;     // +0x74
    res::Def* townPix = nullptr;      // +0x78
    res::Def* resource = nullptr;     // +0x7c
    res::Def* heroSpecificAbility = nullptr;  // +0x80
    std::array<res::Pcx8Resource*, game::kPlayerCount> flags{};   // +0x88
    std::array<res::Pcx8Resource*, game::kPlayerCount> panels{};  // +0xa8
    std::array<res::Pcx8Resource*, 164> heroPix{};  // +0xc8
    // m_heroPix[face] as the original reads it unchecked (QR1-T6): -16..-9 m_flags, -8..-1 m_panels, 0..163 the
    // portraits, 165 m_randomTownBmp, 166 m_randomHeroBmp, 168 m_noHeroBmp. nullptr: any other face (164 is padding,
    // 167 m_noDice is never loaded, past 168 the window's other fields).
    res::Pcx8Resource* HeroPixAt(int face) const;
    res::Pcx8Resource* randomTownBmp = nullptr;  // +0x35c
    res::Pcx8Resource* randomHeroBmp = nullptr;  // +0x360
    res::Pcx8Resource* noHeroBmp = nullptr;      // +0x368
    uint8_t sortDirection = 0;       // +0x36c
    int currentIndex = 0;            // +0x370
    int currentMap = 0;              // +0x374
    int durationIndex = 0;           // +0x378
    bool inAdvancedOptions = false;  // +0x37c
    bool inScenarioOptions = false;  // +0x37d
    bool inFilterOptions = false;    // +0x37e
    bool randomMapSelected = false;  // +0x37f
    SelectionHeader localHeader;     // +0x38c
    std::vector<SelectionHeader> headersA;          // +0x1030
    std::vector<SelectionHeader> transferHeaders;   // +0x1040
    std::vector<SelectionHeader> selectionHeaders;  // +0x1050
    const SelectionHeader* currentHeader = nullptr;  // +0x1060 (an index is kept: the vectors move)
    int currentHeaderIndex = -1;
    // m_currentHeader is &m_localHeader (set by rebuildRandomMapPlayerSetup, or setCurrentMap with the random map
    // selected) until setCurrentMap / setMapHeaders points it at a row - also after m_randomMapSelected is cleared
    // (setupScenarioOptions): UI round 9.
    bool currentHeaderIsLocal = false;
    const SelectionHeader& CurrentHeader() const {
        if (currentHeaderIsLocal || currentHeaderIndex < 0 || size_t(currentHeaderIndex) >= selectionHeaders.size())
            return localHeader;
        return selectionHeaders[size_t(currentHeaderIndex)];
    }
    std::array<LobbyPlayer, game::kPlayerCount> humanPlayers{};     // +0x1064
    std::array<LobbyPlayer, game::kPlayerCount> computerPlayers{};  // +0x1444
    int playersPlayerPos = -1;      // +0x1824
    int playersCount = 0;           // +0x1828
    int playersUnused = -1;         // +0x182c CNetPlayerHandler::m_unused
    int playersAssignedPos = -1;    // +0x1830 CNetPlayerHandler::m_assignedPos
    bool receivedMaps = false;      // +0x1834
    Slider* fileSlider = nullptr;   // +0x183c
    Slider* durationSlider = nullptr;  // +0x1840
    bool mapChanged = true;         // +0x1854
    int sortWhich = 0;              // +0x185c
    int mapSizeFilter = 0;          // +0x1860
    bool scenarioOptionsStarted = false;  // +0x1864
    bool chatShowing = false;       // +0x1865
    std::unique_ptr<SaveScreen> flagBack;  // +0x1870
    int commonGameVersion = 3;      // +0x1898
    int townHeadingId = 341;        // +0x189c
    std::array<int, 8> randomMapOptions{};  // +0x18a0
    std::array<Button*, 9> countA{}, countB{}, countC{};  // +0x18c0, +0x18e4, +0x1908
    std::array<Button*, 8> countD{};  // +0x192c
    std::array<Button*, 4> water{}, strength{};  // +0x194c, +0x195c
    TextScroller* descriptionWidget = nullptr;  // +0x196c

    // The network lobby (lobby_net.cpp; g_remoteOn).
    int Transmit(LobbyMsg& m, uint32_t dpid, bool compress, bool guaranteed);
    LobbyPlayer* GetPlayer(uint32_t dpid);  // CNetPlayerHandler::getPlayer GOG 0x577ce0
    bool HandleNetMsg(LobbyMsg& msg, bool& cancel);  // GOG 0x5887a0
    bool NetPump(Message& msg);                      // the window handler's network part
    void CheckHandleNetInPopup();                    // CSingleSelectionNetMsgHandler GOG 0x58e310 / 0x58e340
    void OnPingResponseMsg(const LobbyMsg& msg, bool inPopup);
    bool CheckMissingHeaders(uint32_t dpidHost);
    void OnMapFileNameMsg(const LobbyMsg& msg);
    void OnPlayerDroppedMsg(const LobbyMsg& msg);
    bool SendPlayerPositions(uint32_t dpidTo);
    bool SendSetupInfo(uint32_t dpid);
    void OnGameHeaderInfoEndMsg();
    bool OnGameTransmitInitMsg(const LobbyMsg& msg);
    void UpdateTurnDurationFromSetup();
    void OnNewSetupInfoMsg(const LobbyMsg& msg);
    bool IsVersionCompatible(const char* other);
    void OnNewPlayerMsg(const LobbyMsg& msg);
    bool OnGameHeaderInfoInitMsg(const LobbyMsg& msg);
    bool OnGameHeaderInfoMsg(const LobbyMsg& msg);   // GOG 0x58aa40
    void OnNewMapHeaderInfo(const LobbyMsg& msg);    // (expanded into handleNetMsg)
    void SendChat(uint32_t dpid, const char* chat);
    void ReceiveChat(uint32_t dpid, const char* chat, bool inPopup);
    void DisplayChat();
    void OnRequestHeroFaceMsg(const LobbyMsg& msg, bool inPopup);
    void OnRequestHeroFaceReplyMsg(int pos, int face, bool inPopup);
    void OnSetAgrMsg(int gamePos, int agr, bool inPopup);
    void OnSetAsHostMsg();
    void OnNewHostMsg(uint32_t dpidNewHost);
    void OnUpdatePlayerPosMsg(const LobbyMsg& msg);
    void SendPlayerFaces();
    void UpdateNameLists();
    void TurnChatOn(bool update);
    void TurnChatOff(bool update);
    void OnBadVersionMsg(const LobbyMsg& msg);
    TextButton* chatToggle = nullptr;    // +0x1838 m_chatToggle
    ChatWidget* chatWidget = nullptr;    // +0x1844
    ChatSlider* chatSlider = nullptr;    // +0x1848
    LobbyChatEdit* chatEdit = nullptr;   // +0x184c
    TextWidget* nameList1 = nullptr;     // +0x1850
    TextWidget* nameList2 = nullptr;
    bool receivingMaps = false;          // +0x1835
    std::unique_ptr<NewPlayerUpdateMan> newPlayerUpdateMan;  // +0x1858
    char gameVersion[20] = {};           // m_gameVersion (getGameVersion)
    uint8_t netWasCompressed = 0;        // CSingleSelectionNetMsgHandler::m_wasCompressed
    std::unique_ptr<LobbyPopupPump> popupPump;     // m_netMsgHandler, the session's handler while the window lives
    screens::NetPopupPump* savedPump = nullptr;
    std::vector<HelpText> help;  // g_singleSelectionHelp + 4
    res::Font* smallFont = nullptr;  // g_smallFont, g_bigFont (initMainClasses' fonts)
    res::Font* bigFont = nullptr;
    res::Font* mediumFont = nullptr;  // HD's headings
    res::Font* tinyFont = nullptr;  // g_tinyFont
};

// isVersionCompatible GOG 0x589d30: a peer's game version against this lobby's (LobbyWindow::IsVersionCompatible).
bool VersionCompatible(const char* mine, const char* other);

// getRandomMapName GOG 0x5879a0 over random_maps\*.h3m's listing (name, time_write): random_map_1.h3m for an empty
// listing, otherwise the first of the fifteen random_map_N.h3m names (case-insensitive) with the smallest time - a
// free name has time 0 (Diff_Uitest7_RandomMapName). The original's chdir("random_maps") / chdir("..") pair is the
// host's listing of that folder.
std::string RandomMapName(const std::vector<std::pair<std::string, int32_t>>& files);

}  // namespace h3::ui::menu
