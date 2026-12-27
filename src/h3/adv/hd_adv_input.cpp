#include "h3/adv/hd_adv_input.h"

#include <algorithm>
#include <array>
#include <utility>

#include "h3/game/hd_suits.h"
#include "h3/mod/options.h"
#include "h3/town/hd_qam.h"
#include "h3/ui/layout.h"

namespace h3::adv {

namespace {
constexpr int kPlayerMask = 7;
constexpr int kPanelFirstId = 2000, kPanelLastId = 2023;  // the panel's widgets HD answers
// The bottom view's types (m_bottomViewType): the hero's and the town's panel.
constexpr int kHeroPanel = 3, kTownPanel = 4;
// The seven stacks' places in the panel (the exe's table 0x660bd0).
constexpr std::array<std::pair<int, int>, game::kArmySlotCount> kCells = {
    {{0x24, 0x49}, {0x48, 0x49}, {0x6c, 0x49}, {0x12, 0x79}, {0x36, 0x79}, {0x5a, 0x79}, {0x7e, 0x79}}};
constexpr int kPanelX = 0x266, kPanelY = 400, kLongListsLower = 0x40;
constexpr int kCellLeft = 1, kCellRight = 0x22, kCellAbove = 7, kCellBelow = 0x27;
constexpr int kKeyR = 0x13, kKeyG = 0x22, kKeyB = 0x30, kKeyF5 = 0x3f;

bool OwnTurn(const AdvInputWorld& w) { return w.localPlayer == w.currentPlayer; }
map::PlayerState& Local(const AdvInputWorld& w) { return w.game->players[size_t(w.localPlayer & kPlayerMask)]; }
int PanelTop() { return kPanelY + (ui::Lists().Long() ? kLongListsLower : 0); }

// The army the panel shows.
struct PanelArmy {
    town::ArmyRef army;
    int32_t hero = -1;  // the panel's hero, or the hero in the town's garrison
    int32_t town = -1;
};
std::optional<PanelArmy> ShownArmy(const AdvInputState& s, const AdvInputWorld& w, bool ownTownOnly) {
    map::NewMapGame& g = *w.game;
    PanelArmy p;
    auto ofHero = [&](int32_t id) {
        if (id < 0 || size_t(id) >= g.heroes.size()) return false;
        p.hero = id;
        p.army = {g.heroes[size_t(id)].armyTypes, g.heroes[size_t(id)].armyCounts};
        return true;
    };
    if (s.bottomViewType == kHeroPanel) {
        if (!ofHero(Local(w).currentHero)) return std::nullopt;
        return p;
    }
    if (s.bottomViewType != kTownPanel) return std::nullopt;
    const int32_t id = int8_t(Local(w).currentTown);
    if (id < 0 || size_t(id) >= g.towns.size()) return std::nullopt;
    game::TownState& t = g.towns[size_t(id)];
    if (ownTownOnly && int8_t(t.owner) != w.localPlayer) return std::nullopt;
    p.town = id;
    if (!ofHero(t.garrisonHero)) p.army = {t.garrisonTypes, t.garrisonCounts};  // town::getArmy
    return p;
}

int Stacks(const town::ArmyRef& a) {
    int n = 0;
    for (int i = 0; i < game::kArmySlotCount; ++i) n += a.types[i] != -1 ? 1 : 0;
    return n;
}

// An army that lost or changed a stack: the hero's movement of a new day and the route anew.
void HeroChanged(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, int32_t hero) {
    if (hero == -1) return;
    s.seedingValid = 0;  // reseed(0, 0)
    w.game->heroes[size_t(hero)].maxMovement = host.HdMobility(hero);
    host.ShowRoute(0, 0, 0);
}

void Drop(AdvInputState& s, AdvInputHost& host) {
    s.hdPanelSlot = -1;
    host.UpdBottomView(1, 1, 1);
}

// A left press on a stack of the panel.
void PanelClick(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, const PanelArmy& p, int slot, int qualifier) {
    const town::ArmyRef& a = p.army;
    int& from = s.hdPanelSlot;
    if (from != -1 && (qualifier & ui::kModShift) && from != slot &&
        (a.types[slot] == a.types[from] || a.types[slot] == -1)) {
        host.HdSplitArmy(a, from, slot);
        return Drop(s, host);
    }
    town::hdqam::Context qam = host.HdQuickArmy();
    const int32_t done = town::hdqam::Dispatch(qam, qualifier, a, slot, nullptr, p.hero, -1);
    if (qam.refused) s.refused = "HD's quick army keys: a creature past the table";
    if (done != 0) {
        from = -1;
        if (s.bottomViewType == kHeroPanel && qualifier == town::hdqam::kAltShift) {
            HeroChanged(s, w, host, p.hero);
            host.RedrawAdvScreen(1, 0);
        }
        host.UpdBottomView(1, 1, 1);
        return;
    }
    if (from == -1) {
        if (a.types[slot] == -1) return;
        from = slot;
        host.HdPanelFrame(slot);
        return;
    }
    if (from == slot) {
        std::array<int32_t, game::kArmySlotCount> before;
        std::copy_n(a.types, before.size(), before.begin());
        host.HdViewArmy(a, slot, p.hero, p.hero == -1 || Stacks(a) > 1, false);
        if (!std::equal(before.begin(), before.end(), a.types)) {  // dismissed or upgraded
            HeroChanged(s, w, host, p.hero);
            from = -1;
            host.RedrawAdvScreen(1, 0);
            return;
        }
    } else if (a.types[slot] == a.types[from]) {
        town::hdqam::Merge(a, from, slot);
    } else {
        town::hdqam::Exchange(a, from, a, slot);
    }
    Drop(s, host);
}
}  // namespace

int HdPanelSlot(int mouseX, int mouseY) {
    const int x = mouseX - (ui::Layout().dx + kPanelX), y = mouseY - PanelTop();
    for (size_t i = 0; i < kCells.size(); ++i) {
        const auto [cx, cy] = kCells[i];
        if (x >= cx - kCellLeft && x <= cx + kCellRight && y >= cy - kCellAbove && y <= cy + kCellBelow) return int(i);
    }
    return -1;
}

HdPanelCell HdPanelFrameAt(int slot) {
    constexpr int kFrameOut = 2;
    const auto [cx, cy] = kCells[size_t(slot)];
    return {ui::Layout().dx + kPanelX - kFrameOut + cx, PanelTop() - kFrameOut + cy};
}

bool HdSelect(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg) {
    const int id = msg.codeY;
    if (OwnTurn(w)) {
        if (id >= kPanelFirstId && id <= kPanelLastId) {
            const std::optional<PanelArmy> p = ShownArmy(s, w, true);
            const int slot = p ? HdPanelSlot(msg.mouseX, msg.mouseY) : -1;
            if (slot != -1) {
                PanelClick(s, w, host, *p, slot, msg.qualifier);
                return true;
            }
        }
        s.hdPanelSlot = -1;
        host.HdDrawPanel();  // the frame off
    }
    // The lists' order.
    const ui::AdvLists& lists = ui::Lists();
    map::PlayerState& local = Local(w);
    if (const int slot = std::max(lists.PortraitSlot(id), lists.LocatorSlot(id)); slot >= 0) {
        if (!(msg.qualifier & ui::kModAlt)) return false;
        if (slot >= local.heroCount) return true;  // an empty row
        // HD takes the row, not the hero of a scrolled list.
        std::swap(local.heroes[0], local.heroes[size_t(slot)]);
        host.RedrawAdvScreen(1, 0);
        return true;
    }
    if (const int line = lists.TownSlot(id); line >= 0) {
        map::PlayerTowns& own = w.game->playerTowns[size_t(w.localPlayer & kPlayerMask)];
        const int at = w.topTown + line;
        int with = at;
        if (msg.qualifier & ui::kModShift)
            with = at > 0 ? at - 1 : at;
        else if (msg.qualifier & ui::kModControl)
            with = at + 1;
        else if (msg.qualifier & ui::kModAlt)
            with = 0;
        else
            return false;
        // HD swaps an empty row of the list too: a town leaves the list, and its redraw (updateTownLocator GOG 0x4037a0)
        // takes the picture of towns[-1], the memory before the vector. Ours leaves the list as it is.
        if (at >= own.count || with >= own.count) return true;
        if (with == at && (msg.qualifier & ui::kModShift)) return true;  // Alt on the first town: HD redraws only
        std::swap(own.towns[size_t(at)], own.towns[size_t(with)]);
        host.RedrawAdvScreen(1, 0);
        return true;
    }
    return false;
}

bool HdDeSelect(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg) {
    if (!OwnTurn(w)) return false;
    if (msg.codeY >= kPanelFirstId && msg.codeY <= kPanelLastId && ShownArmy(s, w, false) &&
        HdPanelSlot(msg.mouseX, msg.mouseY) != -1)
        return true;
    s.hdPanelSlot = -1;
    host.HdDrawPanel();
    return false;
}

bool HdRightSelect(AdvInputState& s, const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg) {
    if (!OwnTurn(w) || msg.codeY < kPanelFirstId || msg.codeY > kPanelLastId) return false;
    const std::optional<PanelArmy> p = ShownArmy(s, w, false);
    if (!p) return false;
    const int slot = HdPanelSlot(msg.mouseX, msg.mouseY);
    if (slot == -1) return false;
    if (p->army.types[slot] != -1) host.HdViewArmy(p->army, slot, p->hero, p->hero == -1 || Stacks(p->army) > 1, true);
    return true;
}

bool HdMouse(AdvInputHost& host, const ui::Message& msg) {
    constexpr int kMiddleButtonUp = 0x208;  // WM_MBUTTONUP
    if (msg.id != ui::kMsgHdMouse) return false;
    if (msg.codeX == kMiddleButtonUp) host.HdMenu(msg.mouseX, msg.mouseY);
    return true;
}

bool HdMayDig(const AdvInputWorld& w, AdvInputHost& host) {
    if (!OwnTurn(w)) return true;
    const int32_t id = Local(w).currentHero;
    if (id < 0 || size_t(id) >= w.game->heroes.size()) return false;
    const game::HeroState& h = w.game->heroes[size_t(id)];
    return h.movement != h.maxMovement || host.HdAskDig();
}

void HdKeyPressed(const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg) {
    switch (msg.codeX) {
    case kKeyR:
        mod::HdDimDoorRect() = !mod::HdDimDoorRect();
        break;
    case kKeyG:
        host.SetPointer(0, 0);
        host.HdThievesGuild();
        break;
    case kKeyB:
        if (!OwnTurn(w)) break;
        host.SetPointer(0, 0);
        host.HdMarketplace();
        host.RedrawAdvScreen(1, 0);
        break;
    case kKeyF5:
        host.HdMenu(msg.mouseX, msg.mouseY);
        break;
    default:
        break;
    }
}

void HdSuitKey(const AdvInputWorld& w, AdvInputHost& host, const ui::Message& msg) {
    const int suit = game::HdSuitOfKey(msg.codeX);
    if (suit < 0 || !OwnTurn(w) || w.currentPlayer < 0 || (msg.qualifier & ui::kModControl)) return;
    const int32_t hero = w.game->players[size_t(w.currentPlayer & kPlayerMask)].currentHero;
    if (hero != -1) host.HdWearSuit(hero, suit, (msg.qualifier & ui::kModShift) != 0);
}

}  // namespace h3::adv
