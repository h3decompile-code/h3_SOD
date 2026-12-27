#pragma once
// The campaign briefing (homm3-decomp campaignbrief.cpp and customcampaign.cpp's start options; GOG addresses):
// TCampaignBrief constructor 0x4590c0 (setupCurrentTerritory, clearSelected, resetMapAndDescription inlined),
// select 0x457990, decreaseCampaignDifficulty 0x457f70 / increaseCampaignDifficulty 0x457fc0, updateAllyEnemyFlags
// 0x458010, addBonusIcons 0x458120, updateBonusIcons 0x458d40, ScenarioStruct::getBonusText 0x458fe0,
// updateDifficultyButtons 0x459010, destructor 0x45afb0, doModal 0x45b1b0, campaignBriefHandler 0x45b1e0 (with
// convertID2HelpID inlined), ScenarioStruct::getRegionDescription 0x45bad0, getCampaignName 0x45bc10.
// The start options' icons and texts (TCampaignStart*Option::getIconResourceName / usesBitmapIcon / getIconIndex /
// getText and the bonuses', each its own function in campaign_brief.cpp) and SCampaign::findLatestCrossoverScenario.
// The window: the campaign's region map with each scenario's region (conquered, available, selected; the available
// ones flash six times as the window opens), the campaign's and the selected scenario's names and descriptions, the
// allies and enemies, the start option's three choices, the difficulty with its arrows, Begin and Cancel. Begin
// starts the scenario: SCampaign's current map, the prologue, resetGame over the scenario's map header,
// applyBriefingChoice, the starting bonuses, the player's name, startScenario (newMap) - the game's part goes through
// CampaignBriefHost.
// Not modelled (refused): the in-game view (viewFromGame: the restart and video buttons, the game header's backup).
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "h3/campaign/campaign_file.h"
#include "h3/campaign/campaign_state.h"
#include "h3/ui/menu/lobby.h"

namespace h3::ui::menu {

// TCampaignMapTraits (g_campaignMapTraits 0x663538, 21 x 0x10: +4 the background, +8 the regions, +0xc the regions'
// TRegionTraits, 0x6c each: +4 x, +8 y, +0xc / +0x2c / +0x4c the enabled / selected / conquered pictures by colour).
// TCampaignMapTraits::TRegionTraits (0x6c bytes): +0x00 the name, +0x04 / +0x08 the offset, +0x0c enabled[8], +0x2c
// selected[8], +0x4c conquered[8] (picture names).
struct CampaignRegionTraits {
    std::optional<std::string> name;  // +0x00 (NULL in the exe: nullopt; camptext.txt's line after startup)
    int32_t x = 0, y = 0;
    std::array<std::string, 8> enabled, selected, conquered;
};
// The picture name at dword `index` of region record `region` (base + colour: the brief reads +0x0c / +0x2c / +0x4c +
// colour * 4 with no check of the colour, CV-F01; past the record the next records' dwords); nullptr where that dword
// is past the campaign map's records or not a string (a record's x and y). A null pointer (a record's name before
// initializeCampaignMapTraitsTable) makes a border without a picture, as bitmapBorder does.
std::optional<const char*> RegionPicture(const std::vector<CampaignRegionTraits>& regions, size_t region, int64_t index);
constexpr int64_t kRegionEnabledDword = 3, kRegionSelectedDword = 11, kRegionConqueredDword = 19;
struct CampaignMapTraits {
    std::string image;
    std::vector<CampaignRegionTraits> regions;
};
struct CampaignBriefExeData {
    uint32_t mapTraits = 0x663538;     // the same address in ENG HD and GOG
    uint32_t buildingIcons = 0x6755b8;  // g_campaignBuildingIconNames[9][44]
    uint32_t heroTraits = 0x679dd0;     // akHeroTraits (163 x 0x5c: +0x34 the large portrait, +0x40 the name)
};
struct CampaignBriefTables {
    std::array<CampaignMapTraits, 21> maps;
    std::array<std::array<std::string, 44>, 9> buildingIcons;
    std::array<std::string, 163> heroLargePortraits, heroNames;
    std::array<bool, 163> heroNameSet{};  // the exe's name pointer is not null
};
bool LoadCampaignBriefTables(const res::ExeImage& exe, const CampaignBriefExeData& d, CampaignBriefTables& out);
// initializeCampaignMapTraitsTable (GOG 0x45dee0, run at startup) points every region record's name at its line of
// camptext.txt (GameTexts::campaign.scenarios): the names a negative colour's picture reads (CV-F01).
constexpr size_t kCampaignMapCount = 21;  // g_campaignMapTraits
void SetCampaignRegionNames(CampaignBriefTables& t, const std::array<std::vector<std::string>, kCampaignMapCount>& names);

// The start option's choice as the briefing shows it.
struct StartChoiceIcon {
    bool bitmap = false;  // a PCX (bitmapBorder) or a DEF frame (iconWidget)
    std::string name;
    int frame = 0;
};

// One bonus's icon and text as the briefing shows them (the bonus classes' usesBitmapIcon / getIconResourceName /
// getIconIndex / getText); the hero option's icon and text of a choice. nullopt: not reproduced (a table read outside
// its entries).
std::optional<StartChoiceIcon> CampaignBonusIcon(const campaign::Bonus& b, const CampaignBriefTables& t);
std::optional<std::string> CampaignBonusText(const campaign::Bonus& b, screens::ScreenWorld& sw);
// SkillLevelNameCell / SkillNameCell (QR1-T2) live in screens/screen.h.
using screens::SkillLevelNameCell;
using screens::SkillNameCell;
std::optional<std::string> CampaignHeroOptionIcon(const campaign::StartOption& o, int which,
                                                  const CampaignBriefTables& t);
std::optional<std::string> CampaignHeroOptionText(const campaign::StartOption& o, int which, screens::ScreenWorld& sw,
                                                  const CampaignBriefTables& t);

// What the briefing takes from outside the window system.
class CampaignBriefHost {
public:
    virtual ~CampaignBriefHost() = default;
    // CampaignHeaderStruct::load's source: the file in maps\, else the bitmap LODs' resource. Empty: not found.
    virtual std::vector<uint8_t> CampaignFile(const std::string& name) = 0;
    // CampaignHeaderStruct::startMusic (the campaign's music) and SCampaign::playScenarioPrologue (the video).
    virtual void StartCampaignMusic(int music) { (void)music; }
    virtual void PlayPrologue(int scenario) { (void)scenario; }
    virtual void StopMusic() {}
    // ResourceManager::del_Spr_from_Cache.
    virtual void FlushSprites() {}
    // game::resetGame(difficulty, scenario, header) with the scenario's map header; false: not reproduced.
    virtual bool ResetGame(int difficulty, int scenario, const map::MapHeader& header) = 0;
    // CampaignHeaderStruct::startScenario GOG 0x4894e0 -> ScenarioStruct::startScenario GOG 0x4884c0 (stream, choice):
    // the player human and local, setupFirstPlayer, newMap over the scenario's map with the starting hero. The
    // campaign's bytes are those CampaignFile gave.
    virtual void StartScenario(const campaign::Campaign& c, const std::vector<uint8_t>& file, int scenario, int choice) = 0;
    // The briefing changed the game's SCampaign (the briefing's choice) or ran setupOrigData (LobbyGame::origData): the
    // game's host applies them to the game it holds (in the original they are the game object's own fields).
    virtual void CampaignChanged() {}
    // The briefing wrote the setup (LobbyGame::setup: select's scenario setup, the difficulty buttons): in the original
    // that is game::m_setup itself, so the game's host mirrors it into the game it holds.
    virtual void GameSetupChanged() {}
    // The in-game view (viewFromGame, game::showScenInfo in a campaign): g_config.m_musicVolume read and set (halved
    // while the briefing shows, restored after), soundManager::switchAmbientMusic GOG 0x59a1e0 with the adventure
    // map's terrain music, advManager::redrawAdvScreen(1, 0) GOG 0x417420 after the window, and the video button's
    // soundManager::stopAllSamples(1) GOG 0x599d90 around SCampaign::playScenarioPrologue.
    virtual int MusicVolume() { return 0; }
    virtual void SetMusicVolume(int volume) { (void)volume; }
    virtual void SwitchAmbientMusic() {}
    virtual void RedrawAdvScreen() {}
    virtual void StopAllSamples() {}
};

// CampaignHeaderStruct::startMusic GOG 0x488ee0 through the host.
void StartCampaignMusic(CampaignBriefHost& host, const campaign::Campaign& c);

struct CampaignBriefWorld {
    LobbyWorld* lobby = nullptr;  // the menus, the game's setup and header (initNewGame), the hero tables
    CampaignBriefHost* host = nullptr;
    campaign::CampaignState* campaign = nullptr;  // game +0x1f458
    const campaign::CampaignConstants* constants = nullptr;
    const CampaignBriefTables* tables = nullptr;
    int playerSlot = 0;                           // g_campaignBriefPlayerSlot 0x694dcc
};

// One scenario's preview (CampaignScenarioPreview): the map header and the setup initNewGame made of it.
struct CampaignScenarioPreview {
    map::MapHeader header;
    SetupOptions setup{};
    bool available = false;
};

class CampaignBrief : public Window {
public:
    enum : int {
        kBackground = 100, kCampaignName, kCampaignDescription, kMapName, kRestart = 111, kVideo, kAllyFlag1 = 113,
        kEnemyFlag1 = 121, kWhichMap = 129, kConquered1 = 130, kEnabled1 = 162, kSelected1 = 194, kChoice1 = 226,
        kChoiceHighlight1 = 229, kChoiceBorder1 = 232, kDifficulty1 = 235, kDecrease = 240, kIncrease = 241,
        kChooseBonus = 242, kBegin = 0x7802, kCancel = 0x7801
    };
    // The window on HD's larger screens (TakeHdPlace): its size, the campaign map's width, the texts' border and the
    // map's three.
    static constexpr int kHdWidth = 0x317, kHdHeight = 600, kHdMapWidth = 0x200;
    struct HdBand {
        const char* name;
        int x, y, w, h;
    };
    static constexpr HdBand kHdSide = {"campbr_r.pcx", 456, 0, 0x14f, 600};
    static constexpr HdBand kHdBands[3] = {
        {"campbr_u.pcx", 0, 0, 0x1d2, 0x12}, {"campbr_l.pcx", 0, 0, 0x12, 600}, {"campbr_d.pcx", 0, 0x246, 0x1d2, 0x12}};
    // The z-buffer's cell under the mouse: 800 cells a row whatever the window's width.
    static constexpr int64_t ZCell(int mouseX, int mouseY, int x, int y) { return int64_t(mouseY - y) * kScreenWidth + (mouseX - x); }
    CampaignBrief(CampaignBriefWorld& world, bool newCampaign, bool viewFromGame);
    ~CampaignBrief() override;
    void DoModal(bool fadeIn = false) override;
    static int BriefHandler(Message& msg);

    void Select(int which);
    void UpdateAllyEnemyFlags();
    void AddBonusIcons();
    void UpdateBonusIcons();
    void UpdateDifficultyButtons();
    int ScenarioCount() const { return campaign ? int(campaign->scenarios.size()) : 0; }

    CampaignBriefWorld& world;
    std::optional<campaign::Campaign> campaign;  // m_campaign (null: the file did not load)
    std::vector<uint8_t> file;
    std::vector<CampaignScenarioPreview> scenarios;
    int selectedScenario = 0;
    std::vector<uint16_t> zBuffer;
    void TakeHdPlace();
    BitmapBorder* border = nullptr;  // campbrf.pcx
    std::array<ColoredBorderFrame*, 3> bonusBorders{};
    std::array<BitmapBorder*, 3> bonusBitmaps{};
    std::array<IconWidget*, 3> bonusSprites{};
    std::array<Button*, 5> difficultyButtons{};
    FuncButton* decrease = nullptr;
    FuncButton* increase = nullptr;
    TextScroller* scroller = nullptr;
    bool viewFromGame = false;
    int oldVolume = 0;  // m_oldVolume: the music's volume before the in-game view halved it
    // The in-game view's g_saveHeader (backupGameHeaders GOG 0x577530 both ways): the game's header, setup and players
    // kept around the window.
    struct GameBackup {
        map::MapHeader header;
        SetupOptions setup{};
        std::array<map::PlayerState, 8> players{};
        std::array<uint8_t, 8> playerDisabled{};
        int32_t netLocalGamePos = 0;
    };
    std::unique_ptr<GameBackup> gameBackup;
    bool ready = false;        // g_campaignBriefReady 0x694de0
    bool built = false;        // the constructor ran to its end (no refusal on the way)
    int flashLeft = 0;         // g_campaignBriefFlashLeft 0x694dec
    uint32_t flashTime = 0;    // g_campaignBriefFlashTime 0x694db0
    std::vector<std::string> bonusTexts;  // the choices' right-click texts (setHelpText with a copy)

private:
    std::optional<StartChoiceIcon> ChoiceIcon(int which) const;
    std::optional<std::string> ChoiceText(int which) const;
    std::optional<std::string> CrossoverOptionText(int which) const;
    bool ReadScenarioHeader(int which, map::MapHeader& h) const;
};

// getCampaignName GOG 0x45bc10: the campaign file's name (genrltxt 509 when it has none). nullopt: the file does not
// load.
std::optional<std::string> CampaignName(CampaignBriefHost& host, const campaign::CampaignConstants& constants,
                                        const std::string& file, const char* unnamedText, const char* oldFormatText);

}  // namespace h3::ui::menu
