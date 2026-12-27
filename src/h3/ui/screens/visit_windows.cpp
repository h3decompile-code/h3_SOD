#include "h3/ui/screens/visit_windows.h"

#include <optional>

#include "h3/ui/screens/hero_meeting.h"
#include "h3/ui/screens/market_window.h"
#include "h3/ui/screens/recruit_window.h"
#include "h3/ui/screens/tavern.h"
#include "h3/ui/screens/thieves_guild.h"

namespace h3::ui::screens {

template <class F>
int ScreenVisitWindows::Run(F&& f) {
    const bool before = world_.refused;
    world_.refused = false;
    const bool ok = f();
    const bool refused = world_.refused || !ok;
    world_.refused = before || refused;
    return refused ? map::kNotReproduced : 0;
}

int ScreenVisitWindows::Recruit(const adv::RecruitRequest& r) {
    return Run([&] {
        map::NewMapGame& g = *world_.game;
        if (r.hero < 0 || size_t(r.hero) >= g.heroes.size()) return false;
        town::RecruitWorld rw = rw_;
        rw.game = &g;
        rw.localPlayer = world_.localPlayer;
        rw.currentPlayer = world_.currentPlayer;
        rw.watchPlayer = world_.watchPlayer;
        game::HeroState& h = g.heroes[size_t(r.hero)];
        const town::ArmyRef army = r.overHero ? town::ArmyRef{} : town::ArmyRef{h.armyTypes, h.armyCounts};
        std::optional<town::RecruitUnit> u =
            town::ArmyRecruit(rw, army, false, r.overHero ? r.hero : -1, r.types, r.stocks);
        if (!u) return false;
        world_.ui->timers[0] = world_.ui->Time() + 100;
        u->viewOnly = uint8_t(r.viewOnly);
        RunRecruit(world_, *u, rw);
        return true;
    });
}

int ScreenVisitWindows::MapTavern(int32_t& hired) {
    hired = -1;
    return Run([&] {
        int tavernHero = -1;
        if (RunTavern(world_, true, tavernHero)) hired = tavernHero;
        return true;
    });
}

int ScreenVisitWindows::Market(MarketKind kind, int32_t hero, int32_t blackMarket) {
    return Run([&] {
        map::NewMapGame& g = *world_.game;
        town::MarketWorld mw = mw_;
        mw.game = &g;
        mw.localPlayer = world_.localPlayer;
        mw.currentPlayer = world_.currentPlayer;
        switch (kind) {
        case MarketKind::TradingPost: town::OpenTradingPost(market_, mw); break;
        case MarketKind::FreelancersGuild: town::OpenFreelancersGuild(market_, mw, hero); break;
        case MarketKind::BlackMarket:
            if (blackMarket < 0 || size_t(blackMarket) >= g.lists.blackMarkets.size()) return false;
            town::OpenBlackMarket(market_, mw, hero, g.lists.blackMarkets[size_t(blackMarket)].artifacts.data());
            break;
        }
        RunMarket(world_, market_, mw);
        return true;
    });
}

int ScreenVisitWindows::HdMarket() {
    return Run([&] {
        town::MarketWorld mw = mw_;
        mw.game = world_.game;
        mw.localPlayer = world_.localPlayer;
        mw.currentPlayer = world_.currentPlayer;
        HdMarketplace(world_, market_, mw, nullptr);
        return true;
    });
}

int ScreenVisitWindows::HeroSwap(int32_t left, int32_t right) {
    return Run([&] {
        const size_t n = world_.game->heroes.size();
        if (left < 0 || right < 0 || size_t(left) >= n || size_t(right) >= n) return false;
        RunHeroSwap(world_, heroState_, left, right, splitArmyMode_);
        // host: redrawAdvScreen — advManager::redrawAdvScreen GOG 0x417420 (1, 0), heroSwap's end
        if (redrawAdvScreen) redrawAdvScreen();
        return true;
    });
}

int ScreenVisitWindows::Garrison(int32_t hero, int32_t garrison) {
    return Run([&] {
        map::NewMapGame& g = *world_.game;
        std::vector<map::Garrison>& gs = g.map.map.objects.garrisons;
        if (hero < 0 || size_t(hero) >= g.heroes.size() || garrison < 0 || size_t(garrison) >= gs.size()) return false;
        map::Garrison& gar = gs[size_t(garrison)];
        RunGarrison(world_, garrison_, hero, int8_t(gar.owner), gar.removable != 0,
                    town::ArmyRef{gar.army.types, gar.army.counts});
        return true;
    });
}

int ScreenVisitWindows::MonsterJoin(int32_t hero, map::Army& army, bool leaveGuards) {
    return Run([&] {
        if (hero < 0 || size_t(hero) >= world_.game->heroes.size()) return false;
        RunMonsterJoin(world_, garrison_, hero, town::ArmyRef{army.types, army.counts}, leaveGuards);
        return true;
    });
}

int ScreenVisitWindows::MonsterJoinStack(int32_t hero, int32_t type, int32_t amount) {
    return Run([&] {
        if (hero < 0 || size_t(hero) >= world_.game->heroes.size()) return false;
        RunMonsterJoin(world_, garrison_, hero, type, amount);
        return true;
    });
}

int ScreenVisitWindows::HillFort(int32_t hero) {
    return Run([&] {
        if (hero < 0 || size_t(hero) >= world_.game->heroes.size()) return false;
        world_.host->SetPointer(0, 1);  // mouseManager::ADVENTURE_SET
        world_.ui->host->ShowPointer(true);
        RunHillFort(world_, hillFort_, hero);
        return true;
    });
}

int ScreenVisitWindows::University(int32_t hero, int32_t university) {
    return Run([&] {
        map::NewMapGame& g = *world_.game;
        if (hero < 0 || size_t(hero) >= g.heroes.size() || university < 0 ||
            size_t(university) >= g.lists.universities.size())
            return false;
        world_.host->SetPointer(0, 1);  // mouseManager::ADVENTURE_SET
        world_.ui->host->ShowPointer(true);
        RunUniversity(world_, hero, g.lists.universities[size_t(university)].skills, false);
        return true;
    });
}

int ScreenVisitWindows::Puzzle(int32_t puzzle, uint64_t removed, bool obelisks, const std::function<void()>& opened,
                               const std::function<uint32_t()>& board) {
    return Run([&] {
        if (!puzzles_) return false;
        world_.host->SetPointer(0, 1);  // mouseManager::ADVENTURE_SET
        const std::bitset<adv::kPuzzlePieces> pieces(removed);
        // an 800x600 window that draws before it opens; HD's stands on the whole surface
        std::optional<WindowManager::CentredScope> centred;
        std::optional<WindowManager::CanvasScope> whole;
        if (world_.ui->hd)
            whole.emplace(world_.ui->wm, true);
        else
            centred.emplace(*world_.ui->wm);
        PuzzleWindow window(world_, *puzzles_, pieces, puzzle);
        if (opened) opened();  // loadPlaySample("Obelisk.wav")
        window.UpdatePuzzle(true);
        const ScreenLayout& l = Layout();
        if (world_.ui->hd) {
            world_.ui->wm->UpdateScreen(0, 0, l.w, l.h);  // HD: without the gems (0x41a7ec), the surface (0x41a7fa)
        } else {
            if (drawAdventureMapGems) drawAdventureMapGems();
            world_.ui->wm->UpdateScreen(window.x, window.y, window.width, window.height);
        }
        if (obelisks) {
            // The board: the map's terrain at the puzzle's origin under the pieces, colorized and fizzled in.
            constexpr int kW = 592, kH = 544;
            const int fizzleTime = world_.ui->hd ? ScreenLayout::kHdPuzzleFizzle : ScreenLayout::kPuzzleFizzle;
            const int kX = window.x + 8, kY = window.y + 8;
            world_.ui->wm->SaveFizzleSourceX(kX, kY, kW, kH);
            const uint32_t o = board ? board() : 0;  // game::getPuzzleOrigin
            // The point's fields as viewPuzzle unpacks them: x and y 10-bit, z 4-bit, signed.
            auto field = [](uint32_t v, int bits) { return int(int32_t(v << (32 - bits)) >> (32 - bits)); };
            if (puzzleDraw) puzzleDraw(field(o, 10), field(o >> 16, 10), field(o >> 26, 4));
            world_.ui->Screen().Colorize(kX, kY, kW, kH, 0.625f, 0.0f);
            const int onBoard = window.UpdatePuzzle(false);
            if (drawAdventureMapGems) drawAdventureMapGems();
            if (onBoard != adv::kPuzzlePieces)
                world_.ui->wm->FizzleForwardX(kX, kY, kW, kH, fizzleTime);
            else
                world_.ui->wm->ReleaseFizzleSource();
        }
        window.DoModal(false);
        return true;
    });
}

int ScreenVisitWindows::Sacrifice(int32_t hero, int32_t player, const std::function<bool(int32_t amount)>& give) {
    return Run([&] {
        if (hero < 0 || size_t(hero) >= world_.game->heroes.size()) return false;
        world_.host->SetPointer(0, 1);  // mouseManager::ADVENTURE_SET
        world_.ui->host->ShowPointer(true);
        RunSacrifice(world_, hero, player, [&give](int, int amount) { return give(amount); });
        return true;
    });
}

int ScreenVisitWindows::ThievesGuild(int32_t numGuilds) {
    return Run([&] {
        RunThievesGuild(world_, numGuilds);
        // host: redrawAdvScreen — advManager::redrawAdvScreen GOG 0x417420 (1, 0) after the Den of Thieves' window
        if (redrawAdvScreen) redrawAdvScreen();
        return true;
    });
}

}  // namespace h3::ui::screens
