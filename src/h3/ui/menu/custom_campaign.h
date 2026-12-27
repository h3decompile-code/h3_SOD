#pragma once
// The custom campaigns' window (homm3-decomp customcampaignwindow.cpp; GOG addresses): TCustomCampaignWindow
// constructor 0x4827b0, destructor 0x482f10, loadCampaignList 0x482fd0 with CampaignHeaderPointerLess 0x483240 under
// VC6's std::sort, updateList 0x483330, onWidgetDeselect 0x4835c0, acceptSelection 0x483670, the begin / back handlers
// 0x483880 / 0x4838c0 and the slider's 0x4838f0. The .h3c files of the Maps folder that have maps, sorted by name; a
// row clicked twice within 400 ms or Begin chooses it (SCampaign::selectCampaign(20, file)).
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "h3/campaign/campaign_state.h"
#include "h3/ui/menu/main_menu.h"

namespace h3::ui::menu {

// TCampaignBrief::CampaignHeaderStruct as the list keeps it.
struct CustomCampaignEntry {
    std::string fileName;
    std::string name, description;
    int numMaps = 0;        // getNumMaps: the scenarios with a map
    int scenarioCount = 0;  // getScenarioCount (selectCampaign's list)
};

class CustomCampaignHost {
public:
    virtual ~CustomCampaignHost() = default;
    // _findfirst("*.h3c") in Maps, in the file system's order.
    virtual std::vector<std::string> CampaignFiles() = 0;
    // CampaignHeaderStruct(file).load(): nullopt when it does not load (or the port does not reproduce it: refused).
    virtual std::optional<CustomCampaignEntry> LoadCampaign(const std::string& file, bool& refused) = 0;
};

struct CustomCampaignWorld {
    MenuWorld* menu = nullptr;
    CustomCampaignHost* host = nullptr;
    campaign::CampaignState* campaign = nullptr;
};

class CustomCampaignWindow : public WindowEx {
public:
    static constexpr int kRows = 18;
    explicit CustomCampaignWindow(CustomCampaignWorld& world);
    ~CustomCampaignWindow() override;
    // The window's place and the widgets HD moves: the original's, or HD's on a large screen (custom_campaign.cpp).
    static constexpr int kButtonY = 535, kCountX = 26, kSliderY = 92, kSliderH = 480;
    struct Place {
        int x = 0, y = 0, w = kScreenWidth, h = kScreenHeight;
        uint32_t type = 0;
        int buttonY = kButtonY, countX = kCountX, sliderY = kSliderY, sliderH = kSliderH;
    };
    CustomCampaignWindow(CustomCampaignWorld& world, const Place& place);
    // HD's (HD_SOD 0x01014020 and its patches of the constructor), in the centred canvas.
    static Place HdPlace();
    void LoadCampaignList();
    void UpdateList();
    bool AcceptSelection();
    static int BeginHandler(Message& msg);
    static int BackHandler(Message& msg);
    static void SliderMoved(int state, Window* window);

    CustomCampaignWorld& world;
    std::vector<CustomCampaignEntry> headers;
    TextWidget* selectedName = nullptr;
    TextScroller* description = nullptr;
    std::array<TextWidget*, kRows> names{}, counts{};
    Slider* campaignSlider = nullptr;
    int firstVisible = 0;
    int selected = 0;
    uint32_t lastClickTime = 0;

protected:
    int OnWidgetDeselect(int id, bool& exitFlag) override;
};

}  // namespace h3::ui::menu
