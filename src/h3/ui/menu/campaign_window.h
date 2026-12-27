#pragma once
// The campaign selection window (homm3-decomp campaignwindow.cpp; GOG addresses): TCampaignWindow constructor
// 0x45ea40 with openPreview 0x45e7c0 and hideText (inlined), destructor 0x45f210, doModal 0x45f2c0,
// campaignWindowHandler 0x45f2f0; SCampaign::selectCampaign 0x489590 for the campaign chosen. One screen per set
// (Restoration of Erathia, Armageddon's Blade, Shadow of Death): the campaigns the completed ones unlock, each a
// 200 x 116 picture over its preview video, the hovered one's name, a check on the completed ones.
// The previews play through the game's video: videoOpen per campaign, then the Bink state (BinkManager::g_playingBink)
// each row keeps, BinkPause and restartBink on hover - the playback host's (CampaignHost's Preview* calls).
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>

#include "h3/campaign/campaign_state.h"
#include "h3/ui/menu/main_menu.h"

namespace h3::ui::menu {

class CampaignHost {
public:
    virtual ~CampaignHost() = default;
    // TCampaignBrief::CampaignHeaderStruct(file).load(): the campaign's scenario count (nullopt: not reproduced).
    virtual std::optional<int> ScenarioCount(const char* file) = 0;
    // BinkManager::g_needsUpdate: the hovered preview has a new frame.
    virtual bool PreviewNeedsUpdate() { return false; }
    virtual void PreviewRect(int& x, int& y, int& w, int& h) { x = y = w = h = 0; }
    // The hovered preview plays (its saved Bink state restored, unpaused, restarted) or every preview pauses.
    virtual void PreviewPlay(int campaign) { (void)campaign; }
    virtual void PreviewPause() {}
    // openPreview after its videoOpen: the playing Bink unpaused (m_paused 0, BinkPause(0)), its state
    // copied into the row (g_campaignPreviews[campaign].m_binkState) and the playing one's m_bink cleared, so the next
    // row's videoOpen does not close it.
    virtual void PreviewKeep(int campaign) { (void)campaign; }
    // The window's destructor: rows 0..5 only (the original's loop bound): each live saved state made the
    // playing one, closeBink, and the cleared state written back. The other rows' videos stay open (as in the original).
    virtual void PreviewsClose() {}
};

struct CampaignWorld {
    MenuWorld* menu = nullptr;
    CampaignHost* host = nullptr;
    campaign::CampaignState* campaign = nullptr;  // game +0x1f458 (SCampaign)
    int lastHover = -1;                           // g_lastCampaignHoverId 0x66cad8
};

// SCampaign::selectCampaign(index, file): the scores' list sized to the campaign's scenarios, the first map, no
// crossover pool, the file name; the carried heroes dropped.
void SelectCampaign(campaign::CampaignState& c, int index, const char* file, int scenarioCount);

class CampaignWindow : public Window {
public:
    enum : int { kBackground = 100, kPreviewFirst = 101, kPreviewLast = 107, kCampaignFirst = 108, kCampaignLast = 127,
                 kCheckFirst = 128, kCancel = 0x7801 };
    enum Set : int { kRoE = 0, kAB = 1, kSoD = 2 };
    CampaignWindow(CampaignWorld& world, bool newGame, int set);
    ~CampaignWindow() override;
    void DoModal(bool fadeIn = false) override;
    static int CampaignHandler(Message& msg);
    void HideText();

    CampaignWorld& world;
    int firstCampaign = 0;
    std::array<uint8_t, 20> available{};
};

// TCampaignSetWindow (campaign.cpp; constructor 0x456ec0, destructor 0x457230, the plates' callbacks 0x457280..0x457440,
// doModal 0x4574a0, handleMessage 0x4574d0): the five plates doCampaignWindow opens first - Shadow of Death,
// Armageddon's Blade (only in the SoD edition, g_videoGameState 3), Restoration of Erathia, the custom campaigns, Exit.
// The result (dialogReturn) is the set, 3 the custom campaigns, 0x7801 cancel.
class CampaignSetWindow : public Window {
public:
    enum : int { kSod = 0, kAb = 1, kRoe = 2, kCustom = 3, kCancel = 0x7801, kSodPlate = 100 };
    CampaignSetWindow(MenuWorld& world, int videoGameState);
    ~CampaignSetWindow() override;
    void DoModal(bool fadeIn = false) override;
    int HandleMessage(Message& msg) override;
    static int SetHandler(Message& msg);

    MenuWorld& world;
    bool hasAb = true;
};

}  // namespace h3::ui::menu
