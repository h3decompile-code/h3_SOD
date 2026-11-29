// HumanTurn::CheatCode: the adventure map's cheat codes in the human turn's worlds (h3/play/human_turn.h).
#include "h3/adv/adv_cheat.h"
#include "h3/adv/ownership.h"
#include "h3/game/victory.h"
#include "h3/play/human_turn.h"
#include "h3/play/turn_worlds.h"

namespace h3::play {

// checkAdvCheatCode GOG 0x402450 (adv::CheckAdvCheatCode) for the turn's player.
int HumanTurn::CheatCode(std::string& line, const CheatHooks& hooks) {
    map::NewMapGame& g = st_.game;
    AiTurn::Worlds& w = turn_->worlds();
    turn_->Refresh();
    const int32_t cur = st_.currentPlayer;
    const game::HeroWorld hw = map::HeroWorldOf(g, w.vw.own->rus);
    map::OwnedArtifactContext oc;
    oc.tables = w.vw.own->tables;
    oc.world = &hw;
    oc.players = &g.players;
    oc.header = &g.map.header;
    oc.isDead = &g.isDead;
    oc.activePlayerSet = cur >= 0;
    oc.currentPlayer = cur;
    oc.bigCampaignIndex = g.bigCampaignIndex;
    oc.campaignMapIndex = g.campaignMapIndex;
    oc.localPlayer = LocalPlayer();
    oc.checkArtifactWin = [&g, &w] { return game::CheckForArtifactWin(g, w.vc); };
    map::TownWorld tw = adv::PlayTownWorld(g, *w.vw.own);
    adv::AdvCheatWorld cw;
    cw.game = &g;
    cw.currentPlayer = cur;
    cw.localPlayer = w.vw.localPlayer;  // g_netLocalGamePos
    cw.tables = w.vw.own->tables;
    cw.heroWorld = &hw;
    cw.level = &w.lev;
    cw.levelConstants = w.lev.constants;
    cw.artifacts = &oc;
    cw.towns = &tw;
    cw.general = data_.ai && data_.ai->texts ? &data_.ai->texts->general : nullptr;
    cw.cheater = &st_.rest.cheater;
    // markGameAsCheated's campaign mark: game+0x1f458 when g_inCampaign (g.campaign).
    cw.campaignCheater = g.campaign ? &st_.rest.campaignInfo.cheater : nullptr;
    cw.buildAllBuildings = hooks.buildAllBuildings;
    cw.saturated = hooks.saturated;
    cw.updateBottomView = hooks.updateBottomView;
    cw.redrawAdvScreen = hooks.redrawAdvScreen;
    cw.updateResourceDisplay = hooks.updateResourceDisplay;
    cw.graphics = hooks.graphics;
    cw.limitDialog = hooks.limitDialog;
    cw.reseed = [&w] { w.hc.adv->seeding.calculated = 0; };  // advManager::reseed(0, 0)
    cw.viewPuzzle = [this, &hooks] { return ViewPuzzle(hooks.windows); };
    bool ended = false;
    cw.checkEndGame = [this, &hooks, &ended](int32_t forceWin) {
        if (hooks.checkEndGame) return hooks.checkEndGame(forceWin);
        const int r = CheckEndGame(forceWin);
        if (r == kStop) ended = true;
        return r == kStop ? 0 : r;
    };
    const char* why = nullptr;
    const int r = adv::CheckAdvCheatCode(line, cw, &why);
    g.lastSeed = w.lev.lastSeed;
    turn_->Refresh();
    if (hooks.campaignCheater && g.campaign && st_.rest.campaignInfo.cheater) *hooks.campaignCheater = 1;
    if (r != 0) return Refuse(why ? why : "checkAdvCheatCode");
    return ended ? kStop : 0;
}

// handleAppSpecificMenuCommands GOG 0x4f4350 (adv::HandleAppSpecificMenuCommands) for the turn's player.
int HumanTurn::MenuCommand(int32_t id, adv::MenuCheatWorld outside, int32_t* result) {
    map::NewMapGame& g = st_.game;
    AiTurn::Worlds& w = turn_->worlds();
    turn_->Refresh();
    const int32_t cur = st_.currentPlayer;
    const game::HeroWorld hw = map::HeroWorldOf(g, w.vw.own->rus);
    map::OwnedArtifactContext oc;
    oc.tables = w.vw.own->tables;
    oc.world = &hw;
    oc.players = &g.players;
    oc.header = &g.map.header;
    oc.isDead = &g.isDead;
    oc.activePlayerSet = cur >= 0;
    oc.currentPlayer = cur;
    oc.bigCampaignIndex = g.bigCampaignIndex;
    oc.campaignMapIndex = g.campaignMapIndex;
    oc.localPlayer = LocalPlayer();
    oc.checkArtifactWin = [&g, &w] { return game::CheckForArtifactWin(g, w.vc); };
    map::TownWorld tw = adv::PlayTownWorld(g, *w.vw.own);
    adv::MenuCheatWorld& mw = outside;
    mw.game = &g;
    mw.currentPlayer = cur;
    mw.localPlayer = w.vw.localPlayer;  // g_netLocalGamePos
    mw.tables = w.vw.own->tables;
    mw.artifacts = &oc;
    mw.towns = &tw;
    mw.cheater = &st_.rest.cheater;
    // markGameAsCheated's campaign mark: game+0x1f458 when g_inCampaign (g.campaign).
    uint8_t* const callerCampaign = outside.campaignCheater;
    mw.campaignCheater = g.campaign ? &st_.rest.campaignInfo.cheater : nullptr;
    if (!mw.reseed) mw.reseed = [&w] { w.hc.adv->seeding.calculated = 0; };  // advManager::reseed(0, 0)
    bool ended = false;
    if (!mw.checkEndGame)
        mw.checkEndGame = [this, &ended](int32_t forceWin) {
            const int r = CheckEndGame(forceWin);
            if (r == kStop) ended = true;
            return r == kStop ? 0 : r;
        };
    const char* why = nullptr;
    const int r = adv::HandleAppSpecificMenuCommands(id, mw, result, &why);
    g.lastSeed = w.lev.lastSeed;
    turn_->Refresh();
    if (callerCampaign && g.campaign && st_.rest.campaignInfo.cheater) *callerCampaign = 1;
    if (r != 0) return Refuse(why ? why : "handleAppSpecificMenuCommands");
    return ended ? kStop : 0;
}

}  // namespace h3::play
