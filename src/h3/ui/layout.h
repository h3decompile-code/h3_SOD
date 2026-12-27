#pragma once
// The screen's layout: the surface's size and everything HD Mod derives from it (docs/hires-layout.md). The original is
// 800x600; every field then has the original's constant, and every formula below gives the original's number.
//
// The formulas are HD's (its _HD3_.dll sets the variables HD.Rez, HD.Stretch, HD.Center and HD.MapView at start-up;
// re/notes/hd-render-system.md). The layout is set before the platform makes its buffers and
// changes only while no window is open (App::RebuildScreen).
#include <cstdint>
#include <initializer_list>

namespace h3::ui {

struct ScreenLayout {
    // The original's screen, and the smallest and largest one HD accepts.
    static constexpr int kBaseW = 800, kBaseH = 600, kMaxSide = 4000;
    static constexpr int kTile = 32;  // a map cell in pixels
    // What the adventure screen keeps for its panels: the view is as wide and high as the rest, in whole or partly
    // visible cells.
    static constexpr int kPanelsW = 208, kPanelsH = 56;
    // From this height on HD's combat bar is 22 pixels taller, and the combat stands half of that higher.
    static constexpr int kTallBarMinH = 0x298, kBattleRaise = 11;
    // HD's wide box for the date leaves the bar's last 50 pixels to a black place in the corner: HD+ has the button of its
    // online lobby there. Ours has no lobby, so the bar goes on to the screen's edge, as HD's does on a narrower screen,
    // and the black place is not drawn (the stand sets this to compare with HD's own).
    inline static bool cornerButton = false;
    constexpr static int kWideDateW = 0x390, kWideDateWithListsW = 0x33e;
    bool WideDate() const { return cornerButton && (w >= kWideDateW || (w >= kWideDateWithListsW && h >= kTallBarMinH)); }
    // HD_SOD 0x0104ad56: on a lower screen HD turns off its long lists, its taller combat bar and its tall meeting window
    // (UI.Ext.AdvMgr bit 2, CombatMgr bit 1, SwapMgr 2 -> 1).
    constexpr bool TallHdWindows() const { return hd && h >= kTallBarMinH; }

    int w = kBaseW, h = kBaseH;    // HD.Rez
    int dx = 0, dy = 0;            // HD.Stretch: how much larger than the original
    int centerX = 0, centerY = 0;  // HD.Center: where an 800x600 window stands
    int battleX = 0, battleY = 0;  // HD.Battle: where the combat screen stands (higher where its taller bar fits)
    int viewW = 19, viewH = 17;    // HD.MapView.Width / Height: the view's cells
    int viewCX = 9, viewCY = 8;    // HD.MapView.CX / CY: the view's centre cell
    bool hd = false;               // HD's pictures are in use (HdPictures::Make): its numbers at 800x600 too

    static constexpr bool Valid(int w, int h) {
        return w >= kBaseW && w <= kMaxSide && h >= kBaseH && h <= kMaxSide;
    }
    // HD_SOD 0x0103b8f0, 0x0103b830 (HiHooks on fadeScreen and fadeFromBlack): a screen this small keeps the original's
    // fades (while UI.DarkTransitions is on), a larger one only those of the adventure manager's opening.
    static constexpr int kFadesBelowW = 0x328, kFadesBelowH = 0x260;
    static constexpr bool Fades(int w, int h) { return w < kFadesBelowW || h < kFadesBelowH; }
    static constexpr ScreenLayout Of(int w, int h) {
        ScreenLayout l;
        l.w = w;
        l.h = h;
        l.dx = w - kBaseW;
        l.dy = h - kBaseH;
        l.centerX = l.dx / 2;
        l.centerY = l.dy / 2;
        l.battleX = l.centerX;
        l.battleY = l.centerY - (h >= kTallBarMinH ? kBattleRaise : 0);
        l.viewW = (w - kPanelsW + kTile - 1) / kTile;
        l.viewH = (h - kPanelsH + kTile - 1) / kTile;
        l.viewCX = Middle(l.viewW);
        l.viewCY = Middle(l.viewH);
        return l;
    }
    constexpr bool Original() const { return dx == 0 && dy == 0; }
    // The original's own screen: its size and none of HD's changes, most of which HD makes at 800x600 as well.
    constexpr bool Plain() const { return Original() && !hd; }
    // Centred on the whole surface, in the 800x600 canvas's coordinates: HD patches the original's 800 and 600 into its
    // screen's size (the network dialogs 0x555073, 0x5550aa, 0x5550c1, 0x557b63), which for an odd size is not always
    // the canvas's middle.
    constexpr int CentredX(int width) const { return (w - width) / 2 - centerX; }
    constexpr int CentredY(int height) const { return (h - height) / 2 - centerY; }
    // What the border's tiles add to a cell off the map before the remainder by 4: 16 in the original; HD's patches
    // of ENG 0x412ad0 (columns) and 0x412ac0 (rows) write the view's centre + 2, enough for the farthest cell of a larger view.
    static constexpr int kBorderBias = 16, kBiasPastCentre = 2;
    constexpr int BorderBiasX() const { return Plain() ? kBorderBias : viewCX + kBiasPastCentre; }
    constexpr int BorderBiasY() const { return Plain() ? kBorderBias : viewCY + kBiasPastCentre; }
    // HD.PuzzDlg: the puzzle map, on the view's cells. HD.CampInfo (Center + TpRank): the thieves' guild and the
    // campaign's text, up and to the left of the centre by a 32nd of the screen, 4 pixels or more inside it.
    static constexpr int kBaseCX = 9, kBaseCY = 8;  // the original view's centre cell
    constexpr int PuzzleX() const { return (viewCX - kBaseCX) * kTile; }
    constexpr int PuzzleY() const { return (viewCY - kBaseCY) * kTile; }
    static constexpr int kPuzzleH = 0x246;  // HD's puzzle window: lower than the original's by the resource bar
    // The board's dissolve takes 220 ms; HD's a third of that (HD_SOD 0x010157c0, the call 0x41a973).
    static constexpr int kPuzzleFizzle = 220, kHdPuzzleFizzle = kPuzzleFizzle / 3;
    // The rectangle advManager::updateScreen and its inlined copies (demobilizeCurrHero, hideRoute) show after the view
    // is drawn: the view with the border's left and right strips, not the strip above it.
    static constexpr int kMapShownY = 8;
    constexpr int MapShownW() const { return 0x260 + dx; }
    constexpr int MapShownH() const { return 0x220 + dy; }
    // The square an object vanishes in (advManager::fizzleCenter and its inlined copies): the middle of the view,
    // (0xc0, 0xa0) at 800x600.
    static constexpr int kFizzleSide = 0xe0;
    constexpr int FizzleX() const { return (viewW * kTile - kFizzleSide) / 2; }
    constexpr int FizzleY() const { return (viewH * kTile - kFizzleSide) / 2; }
    constexpr int GuildX() const { return Aside(centerX, w); }
    constexpr int GuildY() const { return Aside(centerY, h); }

    // HD's combat window with its taller bar (HD.UI.Ext.CombatMgr bit 1).
    static constexpr int kTallCombatH = 0x26e;

private:
    static constexpr int Aside(int center, int size) {
        constexpr int kInside = 4, kPart = 32;
        const int least = center < kInside ? center : kInside, at = center - size / kPart;
        return at < least ? least : at;
    }
    // The middle cell of n; the left one of the two middle ones when n is even.
    static constexpr int Middle(int n) { return n / 2 - (n % 2 == 0 ? 1 : 0); }
};

// The adventure screen's lists: how many heroes and towns they show and the first widget id of each row. The original
// has 5 and 5; HD's (HD.UI.Ext.AdvMgr bit 2: HD.AdvMgr.HeroList.L, TownList.L, ID15..ID39) 8 and 7, from kMinHeight on.
struct AdvLists {
    static constexpr int kMinHeight = 0x298;  // HD clears the bit on a lower screen

    static constexpr int kRows = 5, kLongHeroes = 8, kLongTowns = 7;
    static constexpr int kPortrait0 = 15, kMovement0 = 20, kMana0 = 25, kTown0 = 32, kLocator0 = 39;  // the original's
    static constexpr int kLongTown0 = 23, kLongMovement0 = 47, kLongMana0 = 55;                       // HD's
    int heroes = kRows, towns = kRows;
    int portrait0 = kPortrait0, movement0 = kMovement0, mana0 = kMana0, town0 = kTown0, locator0 = kLocator0;

    static constexpr AdvLists Extended() {
        AdvLists l;
        l.heroes = kLongHeroes, l.towns = kLongTowns;
        l.town0 = kLongTown0, l.movement0 = kLongMovement0, l.mana0 = kLongMana0;
        return l;
    }
    constexpr bool Long() const { return heroes > kRows; }
    static constexpr int Slot(int id, int first, int count) { return id >= first && id < first + count ? id - first : -1; }
    constexpr int PortraitSlot(int id) const { return Slot(id, portrait0, heroes); }
    constexpr int LocatorSlot(int id) const { return Slot(id, locator0, heroes); }
    constexpr int TownSlot(int id) const { return Slot(id, town0, towns); }
    // The hero of any of the four rows (the portrait, the locator, the movement and the mana bars).
    constexpr int HeroSlot(int id) const {
        for (int first : {portrait0, movement0, mana0, locator0})
            if (const int slot = Slot(id, first, heroes); slot >= 0) return slot;
        return -1;
    }
};

// The status line under HD's 800x600 pictures (hd_tstat.pcx): lower and wider than the original's, by the screen.
struct HdStatusLine {
    static constexpr int kX = 4, kY = 0x242, kH = 0x12;
    static constexpr int kTownW = 0x318, kMeetingW = 0x2d4, kOverviewW = 0x2e4, kOverviewH = 0x13;
};

namespace detail {
inline AdvLists& ListsStore() {
    static AdvLists lists;
    return lists;
}
inline ScreenLayout& LayoutStore() {
    static ScreenLayout layout;
    return layout;
}
inline ScreenLayout*& PlayedStore() {
    static ScreenLayout* played = nullptr;
    return played;
}
}  // namespace detail

// The layout in force.
inline const ScreenLayout& Layout() { return detail::LayoutStore(); }
// The layout the rules go by. HD writes its view's centre into the computers' guess of the grail (h3/adv/puzzle.cpp), so
// what they do depends on the screen's size: a recording is repeated by the size it was played at, whatever is shown.
inline const ScreenLayout& RulesLayout() { return detail::PlayedStore() ? *detail::PlayedStore() : Layout(); }
inline void SetRulesLayout(ScreenLayout* played) { detail::PlayedStore() = played; }  // null: the one in force
// Sets it, with the original's lists (false: a size outside the limits, nothing changed).
inline bool SetLayout(int w, int h) {
    if (!ScreenLayout::Valid(w, h)) return false;
    detail::LayoutStore() = ScreenLayout::Of(w, h);
    detail::ListsStore() = AdvLists();
    return true;
}
// HD's pictures came into use or went (SetLayout: not in use).
inline void SetHdLayout(bool on) { detail::LayoutStore().hd = on; }
// The adventure screen's lists in force, and HD's long ones (a screen of their height only, and only with the frame
// drawn for them: h3/ui/hd_pictures.h).
inline const AdvLists& Lists() { return detail::ListsStore(); }
inline void SetLongLists(bool on) {
    detail::ListsStore() = on && !Layout().Original() && Layout().h >= AdvLists::kMinHeight ? AdvLists::Extended() : AdvLists();
}

}  // namespace h3::ui
