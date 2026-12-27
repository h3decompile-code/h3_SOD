// HD Mod's invitation in the tavern (HD.UI.Tavern.InviteHero of HD.TE, mod::Options::Hd::inviteHero; HD_SOD.dll with the
// DLL at 0x01000000): a portrait with two arrows under the two heroes the tavern offers. The hero chosen there is the one
// who takes the hired hero's place in the tavern (adv::ReplaceRecruit). It costs nothing and the computer players have no
// part in it; single player only. 0x010bf2d0 after TTavernWindow's constructor, 0x010bf540 its windowHandler, 0x010bf1b0
// the list, 0x010bf170 the hover line. SoD_SP's gates over both (0x100180e0, 0x100181b0): the map maker's feature 3 keeps
// the original window.
#include <algorithm>
#include <cstdio>

#include "h3/map/game_memory.h"
#include "h3/mod/hd_invite.h"
#include "h3/mod/options.h"
#include "h3/ui/screens/hd_backpack.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/tavern.h"

namespace h3::ui::screens {

namespace {
constexpr const char* kNoHero = "HPSRAND4.PCX";  // the small portrait of the random hero
constexpr int kInviteX = 214, kInviteY = 427, kPortraitWidth = 48, kPortraitHeight = 32;
constexpr int kLeftX = 201, kRightX = 264, kArrowY = 431, kArrowWidth = 11, kArrowHeight = 24;
constexpr int kLabelX = 121, kLabelWidth = 74, kLabelJustify = 5;
constexpr int kPicture = 0x800;
constexpr int kTextNameAndClass = 16;  // genrltxt: "%s the %s"
constexpr uint32_t kHeroClassOffset = 0x30;  // hero::m_class
}  // namespace

void TavernWindow::HdBuildList(int slot) {
    mod::HdInviteState& s = mod::HdInvite();
    s.heroes.clear();
    s.index = mod::HdInviteState::kNobody;
    const map::PlayerState& local = world.game->players[size_t(world.localPlayer)];
    const int32_t other = local.tavernHeroes[size_t(1 - slot)];
    // HD takes the other hero's record without a look at -1 (an empty slot): the game's bytes in front of the first hero.
    const std::optional<int32_t> otherClass =
        map::GameMemory(*world.game).I32(map::GameMemory::HeroOffset(other) + int64_t(kHeroClassOffset));
    const map::ScenarioState& sc = world.game->map.scenario;
    for (int32_t id = 0; id < game::kHeroCount && size_t(id) < world.game->heroes.size(); ++id) {
        if (int8_t(sc.heroOwner[size_t(id)]) != -1) continue;
        if (!((uint32_t(sc.heroMayBeHiredBy[size_t(id)]) >> world.localPlayer) & 1)) continue;
        if (otherClass && world.game->heroes[size_t(id)].heroClass == *otherClass) continue;
        s.heroes.push_back(id);
    }
}

void TavernWindow::HdMakeWidgets() {
    hdInvite_ = mod::HdInviteOn();
    hdHandler_ = mod::HdInviteHandler();
    if (!hdInvite_) return;
    HdBuildList(0);
    const size_t added = widgets.size();
    const std::string label = HdWindowText("hd.tavern.invite", "Invite a Hero");
    Own(std::make_unique<BitmapBorder>(ui, kInviteX, kInviteY, kPortraitWidth, kPortraitHeight, kInvited, kNoHero, kPicture));
    Own(std::make_unique<Button>(ui, kLeftX, kArrowY, kArrowWidth, kArrowHeight, kInviteLeft, "ADOPLFA.DEF", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(ui, kRightX, kArrowY, kArrowWidth, kArrowHeight, kInviteRight, "ADOPRTA.DEF", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<TextWidget>(ui, kLabelX, kInviteY, kLabelWidth, kPortraitHeight, label.c_str(), "smalfont.fnt", 1,
                                     0, kLabelJustify, 0, kTextKind));
    for (size_t i = added; i < widgets.size(); ++i) AddWidget(widgets[i], -1);
}

void TavernWindow::HdSetHover(const char* text) {
    rolloverText->SetText(text);
    DrawWindow(false, 13, 14);
}

const game::HeroState* TavernWindow::HdInvitedHero() const {
    const int32_t id = mod::HdInvite().Chosen();
    return id >= 0 && size_t(id) < world.game->heroes.size() ? &world.game->heroes[size_t(id)] : nullptr;
}

void TavernWindow::HdHoverHero(const game::HeroState& h) {
    char buf[768];
    std::snprintf(buf, sizeof buf, world.General(kTextNameAndClass), game::HeroNameText(h).c_str(),
                  HeroClassName(world, h).c_str());
    HdSetHover(buf);
}

// The invited hero's screen shows an army of one creature: the slot of the lowest creature level, a count of 1 (the
// hero's own army is put back after it).
void TavernWindow::HdViewInvited() {
    const int32_t id = mod::HdInvite().Chosen();
    if (!HdInvitedHero()) return;
    game::HeroState& h = world.game->heroes[size_t(id)];
    game::HeroState kept = h;
    auto level = [&](int slot) {
        return game::CreatureLevelAt(*world.heroTables, h.armyTypes[slot]).value_or(0);
    };
    int lowest = 0;
    for (int k = 0; k < game::kArmySlotCount; ++k)
        if (h.armyTypes[k] != -1 && level(k) < level(lowest)) lowest = k;
    for (int k = 0; k < game::kArmySlotCount; ++k) {
        if (k != lowest) h.armyTypes[k] = -1;
        h.armyCounts[k] = k == lowest ? 1 : 0;
    }
    world.host->VideoPause();
    world.host->HeroView(id, 1, 0, true);
    world.host->VideoResume();
    std::copy(std::begin(kept.armyTypes), std::end(kept.armyTypes), std::begin(h.armyTypes));
    std::copy(std::begin(kept.armyCounts), std::end(kept.armyCounts), std::begin(h.armyCounts));
}

// HD hands updateScreen the window's right and bottom edges where it takes a width and a height: more of the screen is
// shown again than the window covers.
void TavernWindow::HdUpdate() { ui.wm->UpdateScreen(x, y, x + width, y + height); }

int TavernWindow::WindowHandler(Message& msg) {
    if (!hdHandler_) return HandleOriginal(msg);
    if (msg.id == kMsgMouseMove) {
        const int result = HandleOriginal(msg);  // (it turns the message into the widget under the pointer)
        if (hdInvite_ && msg.codeY >= kInvited && msg.codeY <= kInviteRight)
            if (const game::HeroState* h = HdInvitedHero()) HdHoverHero(*h);
        HdUpdate();
        return result;
    }
    if (!hdInvite_) return HandleOriginal(msg);
    if (msg.id == kMsgHdWheel) {
        msg.codeY = msg.codeX < 0 ? kInviteLeft : kInviteRight;
        msg.id = kMsgWidget;
        msg.codeX = kEvDeselect;
    }
    if (msg.id != kMsgWidget) return HandleOriginal(msg);
    auto* portrait = static_cast<BitmapBorder*>(GetWidget(kInvited));
    if (msg.codeX == kEvRightSelect && msg.codeY == kInvited) {
        HdViewInvited();
        return 1;
    }
    if ((msg.codeX == kEvSelect || msg.codeX == kEvRightSelect || msg.codeX == kEvDeselect) && msg.codeY >= kRecruit0 &&
        msg.codeY <= kRecruit1) {
        HdBuildList(msg.codeY - kRecruit0);
        portrait->SetImage(kNoHero);
        HdSetHover(" ");
    }
    if (msg.codeX == kEvDeselect && (msg.codeY == kInviteLeft || msg.codeY == kInviteRight)) {
        mod::HdInvite().Turn(msg.codeY == kInviteLeft ? -1 : 1);
        if (const game::HeroState* h = HdInvitedHero()) {
            portrait->SetImage(world.Portrait(mod::HdInvite().Chosen(), false));
            HdHoverHero(*h);
        } else {
            portrait->SetImage(kNoHero);
            HdSetHover(" ");
        }
        portrait->Draw();
        HdUpdate();
        return 1;
    }
    return HandleOriginal(msg);
}

}  // namespace h3::ui::screens
