#pragma once
// The windows a human player's visits on the adventure map open (h3/adv/object_visit.h VisitWindows), run for real
// over the screens (src/h3/ui/screens) and the window manager: the recruit dialog of the dwellings, the refugee camp
// and the war machine factory (recruitUnit through executive::doDialog, recruit_window.h), the map's tavern
// (doTavern, tavern.h), the markets (doMarket, market_window.h), the heroes' meeting (heroSwap, hero_meeting.h), the
// Den of Thieves (TThievesGuildWindow, thieves_guild.h), the garrison and the join windows (garrison_window.h), the
// Hill Fort, the university, the obelisks' puzzle (puzzle_window.h) and the Altar of Sacrifice (sacrifice_window.h).
//
// One object lives through the game: the markets' globals (g_marketHero, ...) outlive the windows, and the Trading
// Post keeps the hero of the market opened before it.
#include "h3/adv/object_visit.h"
#include "h3/town/market.h"
#include "h3/town/recruit.h"
#include "h3/ui/screens/garrison_window.h"
#include "h3/ui/screens/hill_fort.h"
#include "h3/ui/screens/puzzle_window.h"
#include "h3/ui/screens/sacrifice_window.h"
#include "h3/ui/screens/university_window.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/screen.h"

namespace h3::ui::screens {

class ScreenVisitWindows : public adv::VisitWindows {
public:
    // rw: what the recruit dialog reads besides the screens' world (the creatures, the war machines' artifacts, the
    // portal's rng); mw: the markets' tables and artifact context. Their game and players are the world's.
    ScreenVisitWindows(ScreenWorld& world, const town::RecruitWorld& rw, const town::MarketWorld& mw)
        : world_(world), rw_(rw), mw_(mw) {}
    // recruitUnit(&hero->army, 0, ...) 0x551350 or recruitUnit(hero, ...) 0x551460 (g_timers[0] set to
    // GameTime::get() + 100), the view-only flag, then executive::doDialog. kNotReproduced: the dialog refused.
    int Recruit(const adv::RecruitRequest& r) override;
    // doTavern with g_mapTavern set (RunTavern).
    int MapTavern(int32_t& hired) override;
    // The entry point's settings, then doMarket (RunMarket).
    int Market(MarketKind kind, int32_t hero, int32_t blackMarket) override;
    town::Market& MarketState() { return market_; }
    // RunHeroSwap with the hero screens' state and g_splitArmyMode kept here.
    int HeroSwap(int32_t left, int32_t right) override;
    HeroScreenState& HeroState() { return heroState_; }
    int ThievesGuild(int32_t numGuilds) override;
    // doEventGarrison and doMonsterJoinDialog's two forms over townManager's fields kept here.
    int Garrison(int32_t hero, int32_t garrison) override;
    int MonsterJoin(int32_t hero, map::Army& army, bool leaveGuards) override;
    int MonsterJoinStack(int32_t hero, int32_t type, int32_t amount) override;
    GarrisonManager& GarrisonState() { return garrison_; }
    int HillFort(int32_t hero) override;
    int University(int32_t hero, int32_t university) override;
    // TPuzzleWindow with updatePuzzle(1), updatePuzzle(0) with obelisks (the board under it is not drawn), doModal.
    // The pieces' tables are set by SetPuzzleTables (unset: refused).
    int Puzzle(int32_t puzzle, uint64_t removed, bool obelisks) override;
    void SetPuzzleTables(const adv::PuzzleTables* tables) { puzzles_ = tables; }
    // The mouse set to the adventure pointers, then RunSacrifice.
    int Sacrifice(int32_t hero, int32_t player, const std::function<bool(int32_t amount)>& giveExperience) override;

private:
    // Runs a window; kNotReproduced when it set the world's refusal.
    template <class F>
    int Run(F&& f);
    ScreenWorld& world_;
    town::RecruitWorld rw_;
    town::MarketWorld mw_;
    town::Market market_;  // g_marketWindow, g_marketHero, ... (globals of the original)
    HeroScreenState heroState_;
    int splitArmyMode_ = 0;  // g_splitArmyMode 0x6a3d08
    GarrisonManager garrison_;  // g_townManager's fields the garrison windows use
    HillFortMemory hillFort_;   // g_hillFortHoverId
    const adv::PuzzleTables* puzzles_ = nullptr;
};

}  // namespace h3::ui::screens
