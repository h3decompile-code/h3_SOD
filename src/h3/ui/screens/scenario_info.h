#pragma once
// The in-game scenario information window (CScenarioInfoDlg, homm3-decomp scenarioinfo.cpp; GOG addresses): the
// constructor 0x567290 (non-exact in homm3-decomp, 99.5: two vector::size calls; setDifficultyHiLite and the player
// row's setPlayerInfo inlined), the player row widget CScenarioPlayerInfoWidget (draw 0x5693a0, destructor 0x569770),
// the destructor 0x569800, onWidgetDeselect 0x5698a0, updateAllyEnemyFlags 0x5698c0, processRightSelect 0x5699c0 (the
// lobby's popups: h3/ui/menu/lobby_popups.h). game::showScenInfo 0x513740 runs it (ShowScenarioInfo).
// The victory and loss texts are game::getVictoryConditionText 0x5139e0 / getLossConditionText 0x513800 (h3/game's,
// the caller's); the window draws them.
#include <array>
#include <cstdint>
#include <functional>
#include <string>

#include "h3/map/h3m_header.h"
#include "h3/ui/menu/lobby.h"
#include "h3/ui/screens/adv_popup.h"

namespace h3::ui::screens {

struct ScenarioInfoData {
    const map::MapHeader* header = nullptr;      // game +0x1f86c
    const menu::SetupOptions* setup = nullptr;   // game +0x1f6a0 (SGameSetupOptions)
    std::string victoryText, lossText;           // game::getVictoryConditionText / getLossConditionText
    int videoGameState = 0;                      // g_videoGameState: 1 and 3 give the town header its other id
    bool multiplayer = false;                    // game::isMultiplayer 0x4cec90: the handicap is drawn
};

class ScenarioInfoDlg;

// CScenarioPlayerInfoWidget (0x60): one seated player's row, drawn by hand. The widget's default constructor leaves
// its rectangle unset (the heap's old bytes); the port takes -1 (never hit), as the stand fills new blocks.
class ScenarioPlayerRow : public Widget {
public:
    ScenarioPlayerRow(Ui& ui, ScenarioInfoDlg& dlg, int id);
    ~ScenarioPlayerRow() override;
    void Draw() const override;
    ScenarioInfoDlg& dlg;
    int player = 0;          // the player's index (its panel and flag)
    int townType = 0;        // +0x3c
    std::string playerName;  // +0x40
    const char* handicapText = "";    // +0x44
    const char* playerTypeText = "";  // +0x48
    int position = 0;        // +0x4c: the row
    int startingBonus = 4;   // +0x50
    res::Pcx8Resource* heroPortrait = nullptr;  // +0x58 (owned)
    int startingHero = -1;   // +0x5c: the hero's index, -1 none
};

class ScenarioInfoDlg : public AdvPopup {
public:
    enum : int { kAllyFirst = 112, kEnemyFirst = 120, kAccept = 188, kHeroFirst = 362, kTownFirst = 370, kBonusFirst = 378,
                 kTeam = 387, kRowFirst = 390 };
    // CScenarioInfoDlg::CScenarioInfoDlg GOG 0x567290.
    ScenarioInfoDlg(ScreenWorld& world, const ScenarioInfoData& data);
    ~ScenarioInfoDlg() override;
    bool ProcessRightSelect(int id) override;

    ScenarioInfoData data;
    res::Def* victoryIcon = nullptr;   // +0x60
    res::Def* lossIcon = nullptr;      // +0x64
    res::Def* townPix = nullptr;       // +0x68
    res::Def* bonusSprite = nullptr;   // +0x6c
    std::array<res::Pcx8Resource*, 8> panels{};  // +0x70
    std::array<res::Pcx8Resource*, 8> flags{};   // +0x90
    res::Def* heroSpecificAbility = nullptr;     // +0xb0
    res::Font* smallFont = nullptr;    // g_smallFont, g_tinyFont (the row's)
    res::Font* tinyFont = nullptr;

protected:
    int OnWidgetDeselect(int id, bool& exitFlag) override;

private:
    void UpdateAllyEnemyFlags();
    void SetDifficultyHiLite();
    std::array<ui::HelpText, 245> help_{};
};

// game::showScenInfo GOG 0x513740: the window modally.
void ShowScenarioInfo(ScreenWorld& world, const ScenarioInfoData& data);

// game::showScenInfo GOG 0x513740: in a campaign (g_inCampaign) the briefing viewed from the game (TCampaignBrief(0, 1)
// and its doModal: campaignBrief returns g_windowManager->m_dialogReturn as the briefing left it, read before its
// destructor); NEWGAME_CAMPAIGN_BRIEF_EXIT 111 (the restart) sets g_gameCommand NEWGAME_COMMAND_QUIT 107. Otherwise the
// scenario information window (CScenarioInfoDlg's doModal(0), ShowScenarioInfo; scenarioInfo returns m_dialogReturn).
// Returns the dialog return the caller reads.
constexpr int32_t kScenInfoBriefExit = 111, kScenInfoQuitCommand = 107;
int32_t ShowScenInfo(bool inCampaign, int32_t& gameCommand, const std::function<int32_t()>& campaignBrief,
                     const std::function<int32_t()>& scenarioInfo);

}  // namespace h3::ui::screens
