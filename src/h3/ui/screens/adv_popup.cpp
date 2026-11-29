#include "h3/ui/screens/adv_popup.h"

#include <cstdio>

namespace h3::ui::screens {

namespace {
constexpr int kResourceDisplayOrder[7] = {0, 1, 2, 3, 4, 5, 6};  // 0x641008: wood, mercury, ore, sulfur, crystal, gems, gold
constexpr int kTextMonth = 63, kTextWeek = 64, kTextDay = 65;
}  // namespace

// ---- CAdvPopup ----

int AdvPopup::ExitDialog(Message& msg) {
    ui.wm->dialogReturn = exitCommand;
    msg.id = exitId;
    msg.codeX = exitCodeX;
    msg.codeY = 10;
    return kForward;
}

// CAdvPopup::windowHandler GOG 0x41b1c0: the turn timer, then in a network game the session's messages (checkHandleNet
// in a popup; a message that aborts popups closes it). A null handler with a message received is a null read in the
// original (it cannot happen: the flag is set only by a handler).
int AdvPopup::WindowHandler(Message& msg) {
    const int ret = WindowEx::WindowHandler(msg);
    if (ret) return ret;
    if (world.host->TurnExpired()) return ExitDialog(msg);
    if (world.remoteOn) {
        uint8_t msgReceived = 0;
        if (world.netPump) world.netPump->CheckHandleNet(1, &msgReceived);
        if (msgReceived && world.netPump->AbortPopupMsg()) return ExitDialog(msg);
    }
    return 0;
}

// ---- TResourceDisplay ----

ResourceDisplay::ResourceDisplay(ScreenWorld& w, Window* p, bool small) : world(w), isSmall(small) {
    if (isSmall)
        Initialize(7, 0x23f, 0x2e2, 0x16, p);
    else
        Initialize(3, 0x23f, 0x31a, 0x16, p);
    Ui& ui = *world.ui;
    background = std::make_unique<BitmapBorder>(ui, 0, 0, isSmall ? 0x2e2 : 0x31a, 0x16, 1000,
                                                 isSmall ? "kresbar.pcx" : "aresbar.pcx", 0x800);
    background->SetPlayerColors(world.localPlayer);
    AddWidget(background.get(), -1);
    int textX = isSmall ? 0x1d : 0x25;
    const int spacing = isSmall ? 0x4c : 0x54;
    const int borderWidth = isSmall ? 0x1a : 0x1e;
    for (int i = 0; i < 7; ++i) {
        resources[size_t(i)] = std::make_unique<TextWidget>(ui, textX, 3, 0x32, 0x12, nullptr, "smalfont.fnt", 4,
                                                            kTextId + i, 0, 0, 8);
        AddWidget(resources[size_t(i)].get(), -1);
        icons[size_t(i)] = std::make_unique<Border>(ui, textX - borderWidth, 3, borderWidth, 0x12, kBorderId + i, 1);
        AddWidget(icons[size_t(i)].get(), -1);
        textX += spacing;
    }
    if (isSmall)
        day = std::make_unique<TextWidget>(ui, 0x22b, 3, 0xb2, 0x12, nullptr, "smalfont.fnt", 4, kDayId, 1, 0, 8);
    else
        day = std::make_unique<TextWidget>(ui, 0x25f, 3, 0xb4, 0x12, nullptr, "smalfont.fnt", 4, kDayId, 1, 0, 8);
    AddWidget(day.get(), -1);
}

std::string ResourceDisplay::DateText() const {
    const map::GameDate& d = world.game->date;
    char buf[768];
    std::snprintf(buf, sizeof buf, "%s: %d, %s: %d, %s: %d", world.General(kTextMonth), int(d.month),
                  world.General(kTextWeek), int(d.week), world.General(kTextDay), int(d.day));
    return buf;
}

void ResourceDisplay::Update(bool drawRequested, bool update) {
    const int p = world.watchPlayer;
    background->SetPlayerColors(p);
    for (int i = 0; i < 7; ++i)
        resources[size_t(i)]->SetText(
            std::to_string(world.game->players[size_t(p)].resources[size_t(kResourceDisplayOrder[i])]).c_str());
    for (int i = 0; i < 7; ++i)
        world.G(std::to_string(world.game->players[size_t(p)].resources[size_t(kResourceDisplayOrder[i])]));
    day->SetText(world.G(DateText()).c_str());
    if (drawRequested) Draw(update, kAllWidgetsLow, kAllWidgetsHigh);
}

void ResourceDisplay::Clear() {
    background->SetPlayerColors(world.watchPlayer);
    for (auto& r : resources) r->SetText("");
    day->SetText(world.G(DateText()).c_str());
    Draw(true, kAllWidgetsLow, kAllWidgetsHigh);
}

}  // namespace h3::ui::screens
