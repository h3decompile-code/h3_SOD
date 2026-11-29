#include "h3/ui/screens/garrison_window.h"

#include <cstdio>

#include "h3/town/strips.h"
#include "h3/ui/screens/hero_screen.h"

namespace h3::ui::screens {

namespace {
// genrltxt.txt lines.
constexpr int kTextMakeRoom = 36, kTextGarrison = 595, kTextLeaveGuards = 710;
constexpr int kStatusLimit = 0x50;  // townManager::m_statusText
constexpr int kAdventureSet = 1;    // mouseManager::ADVENTURE_SET
// The town commands (doCommand).
constexpr int kSelectSlot = 0, kViewArmy = 1, kMerge = 2, kSwap = 3, kViewHero = 4, kSplit = 5, kHeroToGarrison = 7, kHeroFromGarrison = 8, kSwapHeroes = 9;

const char* TownCommand(const ScreenWorld& w, int line) {
    return TextLine(w.db->texts, game::TextFileId::TownCommand, line);
}

std::string Fmt(const char* f, const char* a, const char* b = nullptr) {
    char buf[1024];
    std::snprintf(buf, sizeof buf, f ? f : "", a, b);
    return buf;
}
}  // namespace

GarrisonBaseWindow::GarrisonBaseWindow(ScreenWorld& w, GarrisonManager& mgr, int heroId, int garrisonOwner,
                                       town::ArmyRef group)
    : AdvPopup(w, 125, 102, 549, 392, 0x12), m(mgr), hero(heroId) {
    Ui& u = *w.ui;
    auto icon = [&](int x0, int y0, int id0, const char* def, int frame) {
        Own(std::make_unique<IconWidget>(u, x0, y0, 58, 64, id0, def, frame, 0, false, 0, IconWidget::kPlain));
    };
    Own(std::make_unique<BitmapBorder>(u, 0, 0, width, height, kBackground, "garrison.pcx", 0x800));
    icon(28, 126, 100, "crest58.def", 0);
    Own(std::make_unique<BitmapBorder>(u, 28, 222, 58, 64, 124, nullptr, 0x800));
    for (int row = 0; row < 2; ++row) {
        const int y0 = row == 0 ? 126 : 222, id0 = row == 0 ? 101 : 126;
        for (int k = 0; k < 7; ++k) icon(92 + 62 * k, y0, id0 + k, "twcrport.def", 0);
        for (int k = 0; k < 7; ++k)
            Own(std::make_unique<TextWidget>(u, 92 + 62 * k, y0 + 49, 58, 20, "", "Verd10B.fnt", 4, id0 + 7 + k, 2, 0, 8));
        for (int k = 0; k < 7; ++k) icon(92 + 62 * k, y0, id0 + 14 + k, "twcrport.def", 1);
    }
    Own(std::make_unique<BitmapBorder>(u, 7, 369, 535, 19, kStatusBorder, "TStatBar.pcx", 0x800));
    Own(std::make_unique<TextWidget>(u, 0, 369, 549, 19, "", "smalfont.fnt", 4, kStatusText, 1, 0, 8));
    Own(std::make_unique<Button>(u, 88, 314, 64, 32, kDivide, "iDv6432.def", 0, 1, false, 32, 2));
    Button* ok = Own(std::make_unique<Button>(u, 399, 314, 64, 30, kOk, "iOK6432.def", 0, 1, true, 28, 2));
    ok->SetHotkey(1);
    for (Widget* wd : widgets) AddWidget(wd, -1);
    BroadcastMessage(kMsgWidget, kCmdSetPlayerColors, kBackground, w.localPlayer);
    m.divideStatus = 0;
    BroadcastMessage(kMsgWidget, kCmdSetStatus, kDivide, kStDimmedNoDraw);
    game::HeroState& h = w.game->heroes[size_t(hero)];
    m.garrisonStrip = std::make_unique<Strip>(*this, x + 28, y + 126, 0, 161, garrisonOwner, garrisonOwner, -1, group,
                                              false, w);
    m.heroStrip = std::make_unique<Strip>(*this, x + 28, y + 222, 1, 162, h.picture, h.owner, hero,
                                          town::ArmyRef{h.armyTypes, h.armyCounts}, false, w);
    w.townToView = -1;
    m.destStrip = m.srcStrip = m.currStrip = nullptr;
    m.destIndex = m.srcIndex = m.currIndex = -2;
}

void GarrisonBaseWindow::SetStatus(std::string text) {
    if (text.size() >= size_t(kStatusLimit)) world.Refuse(__LINE__);
    m.statusText = std::move(text);
}

void GarrisonBaseWindow::ShowText() {
    Message t;
    t.id = kMsgWidget;
    t.codeX = kCmdSetText;
    t.codeY = kStatusText;
    t.text = m.statusText.c_str();
    BroadcastMessage(t);
    DrawWindow(false, kStatusBorder, kStatusText);
    ui.wm->UpdateScreen(x + 7, y + 0x171, 0x217, 0x13);
}

void GarrisonBaseWindow::ViewArmy() {
    Strip* s = m.currStrip;
    if (s->group->types[m.currIndex] != -1) world.host->ViewArmyOf(*s->group, m.currIndex, s->hero, -1, 119, 20, false, true);
}

void GarrisonBaseWindow::SelectArmy(Strip* from, int slot, bool isOwnerCell) {
    m.currStrip = from;
    m.currIndex = slot;
    if (!from->group || from->group->types[slot] < 0) {
        SetStatus(TownCommand(world, 11));
        m.command = -2;
        return;
    }
    const char* name = ArmyName(world, from->group->types[slot], from->group->counts[slot]);
    if (isOwnerCell)
        SetStatus(Fmt(TownCommand(world, from->pos ? 34 : 33), name));
    else
        SetStatus(Fmt(TownCommand(world, from->pos ? 32 : 12), name));
    m.command = kSelectSlot;
}

// setArmyCommand(splitEnabled, joinDialog) without a town: the source's only stack is restricted only from the hero
// strip.
void GarrisonBaseWindow::SetArmyCommand(bool splitEnabled) {
    m.command = -1;
    const bool restricted =
        town::NumArmies(*m.srcStrip->group) == 1 && m.srcStrip == m.heroStrip.get() && m.destStrip != m.srcStrip;
    if (m.srcStrip == m.destStrip && m.srcIndex == m.destIndex) {
        SetStatus(Fmt(TownCommand(world, 4), ArmyName(world, m.srcStrip->group->types[m.srcIndex], 2)));
        m.command = kViewArmy;
        return;
    }
    const int selOwner = m.srcStrip->owner;
    if (selOwner != world.localPlayer) {
        SelectArmy(m.destStrip, m.destIndex, isJoinDialog);
        return;
    }
    const int anchor = m.destStrip->group->types[m.destIndex];
    const int sel = m.srcStrip->group->types[m.srcIndex];
    if (anchor == sel && selOwner == m.destStrip->owner) {
        if (splitEnabled) {
            SetStatus(Fmt(TownCommand(world, 0), ArmyName(world, sel, 1)));
            m.command = kSplit;
            return;
        }
        if (restricted) {
            SetStatus(TownCommand(world, 1));
            return;
        }
        SetStatus(Fmt(TownCommand(world, 2), ArmyName(world, sel, 1)));
        m.command = kMerge;
        return;
    }
    if (splitEnabled) {
        if (anchor == -1) {
            SetStatus(Fmt(TownCommand(world, 3), ArmyName(world, sel, 1)));
            m.command = kSplit;
            return;
        }
    } else if (anchor == -1) {
        if (restricted) {
            SetStatus(TownCommand(world, 5));
            return;
        }
        SetStatus(Fmt(TownCommand(world, 6), ArmyName(world, sel, 2)));
        m.command = kSwap;
        return;
    }
    if (m.destStrip->owner != selOwner) {
        SelectArmy(m.destStrip, m.destIndex, isJoinDialog);
        return;
    }
    SetStatus(Fmt(TownCommand(world, 7), ArmyName(world, sel, 2), ArmyName(world, anchor, 2)));
    m.command = kSwap;
}

void GarrisonBaseWindow::ArmyCommand(Strip* which, int i, int shift) {
    if (!which->group) return;
    if (m.srcIndex >= 0 && m.srcStrip->owner == world.localPlayer) {
        m.destStrip = which;
        m.destIndex = i;
        SetArmyCommand(m.divideStatus || shift);
    } else {
        SelectArmy(which, i, isJoinDialog);
    }
}

void GarrisonBaseWindow::SetCommandAndText(Message& msg) {
    m.command = -2;
    const int code = msg.codeY;
    if (code >= kTopSlot0 && code < kTopSlot0 + game::kArmySlotCount) {
        ArmyCommand(m.garrisonStrip.get(), code - kTopSlot0, msg.qualifier & kModShiftKeys);
    } else if (code == kBottomOwner) {
        m.destStrip = m.heroStrip.get();
        m.destIndex = -1;
        m.command = kViewHero;
    } else if (code >= kBottomSlot0 && code < kBottomSlot0 + game::kArmySlotCount) {
        ArmyCommand(m.heroStrip.get(), code - kBottomSlot0, msg.qualifier & kModShiftKeys);
    } else if (code == kDivide) {
        if (m.srcIndex == -2) {
            SetStatus(TownCommand(world, 3));
        } else if (m.srcIndex < 0) {
            world.Refuse(__LINE__);  // m_armies[-1]
        } else {
            SetStatus(Fmt(TownCommand(world, 0), ArmyName(world, m.srcStrip->group->types[m.srcIndex], 2)));
        }
    } else if (code == kCancel) {
        SetStatus(TownCommand(world, 8));
    } else {
        SetStatus("");
    }
    ShowText();
}

void GarrisonBaseWindow::ResetStrips() {
    if (m.srcStrip) m.srcStrip->current = -2;
    if (m.destStrip) m.destStrip->current = -2;
    m.divideStatus = 0;
    m.heroStrip->Draw(-1);
    m.garrisonStrip->Draw(-1);
    m.destStrip = m.srcStrip = nullptr;
    m.destIndex = m.srcIndex = -2;
    ui.wm->BroadcastMessage(kMsgWidget, kCmdSetStatus, kDivide, kStUpdate | kStDimmed);
}

// townManager::doCommand(command, isGarrison = 1, window).
void GarrisonBaseWindow::DoCommand(int inCommand) {
    const bool localHuman = world.LocalHuman(world.currentPlayer);
    switch (inCommand) {
    case kSelectSlot:
        if (!m.currStrip) return;
        m.srcStrip = m.currStrip;
        m.srcIndex = m.currIndex;
        m.garrisonStrip->current = -2;
        m.heroStrip->current = -2;
        m.srcStrip->current = m.srcIndex;
        m.garrisonStrip->Draw(-1);
        m.heroStrip->Draw(-1);
        ui.wm->BroadcastMessage(kMsgWidget,
                                m.srcStrip->owner == world.localPlayer && m.currIndex > -1 ? kCmdClearStatus : kCmdSetStatus,
                                kDivide, kStUpdate | kStDimmed);
        break;
    case kViewArmy:
        if (!m.destStrip) return;
        world.host->ViewArmyOf(*m.destStrip->group, m.destIndex, m.destStrip->hero, -1, 0x77, 0x14,
                             !world.castleOpen &&
                                 (m.destStrip != m.heroStrip.get() || town::NumArmies(*m.destStrip->group) > 1),
                             false);
        world.Unknown();
        ResetStrips();
        break;
    case kMerge:
        if (!m.srcStrip || !m.destStrip) return;
        if (localHuman) {
            town::MergeStacks(*m.srcStrip->group, m.srcIndex, *m.destStrip->group, m.destIndex,
                              m.destStrip == m.srcStrip);
            ResetStrips();
        }
        break;
    case kSwap:
        if (localHuman) {
            town::SwapStacks(*m.srcStrip->group, m.srcIndex, *m.destStrip->group, m.destIndex);
            ResetStrips();
        }
        break;
    case kViewHero:
        world.host->HeroView(m.destStrip->hero, 1, 0, false);
        world.host->RedrawAdvScreen();
        world.Unknown();
        DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
        ui.wm->UpdateScreen();
        ResetStrips();
        break;
    case kSplit:
        if (localHuman) {
            m.divideStatus = 0;
            const auto town = [&](const Strip* s) { return s->hero == -1 ? kWindowArmy : -1; };
            world.host->SplitStacks(m.srcStrip->hero, town(m.srcStrip), m.srcIndex, m.destStrip->hero,
                                    town(m.destStrip), m.destIndex, m.srcStrip != m.garrisonStrip.get(),
                                    m.destStrip != m.garrisonStrip.get());
            world.Unknown();
            ResetStrips();
        }
        break;
    case kHeroToGarrison:
    case kHeroFromGarrison:
    case kSwapHeroes:
        if (localHuman) world.Refuse(__LINE__);  // the town's hero moves through m_townToView NULL
        break;
    }
    m.lastHover = -1;
}

int GarrisonBaseWindow::WindowHandler(Message& msg) {
    const int result = AdvPopup::WindowHandler(msg);
    if (result) return result;
    const int code = msg.codeY;
    const bool top = code >= kTopSlot0 && code < kTopSlot0 + 7, bottom = code >= kBottomSlot0 && code < kBottomSlot0 + 7;
    if (msg.id == kMsgWidget) {
        if (msg.codeX == kEvSelect) {
            if (top || bottom || (code >= kBottomOwner - 1 && code <= kBottomOwner + 1)) {
                DoCommand(m.command);
                SetCommandAndText(msg);
                return 1;
            }
        } else if (msg.codeX == kEvRightSelect) {
            if (top || bottom) {
                m.currStrip = top ? m.garrisonStrip.get() : m.heroStrip.get();
                m.currIndex = code - (top ? kTopSlot0 : kBottomSlot0);
                ViewArmy();
            } else if (code == kBottomOwner) {
                DoCommand(m.command);
                SetCommandAndText(msg);
            }
            return 1;
        } else if (msg.codeX == kEvDeselect && code == kDivide) {
            if (!m.srcStrip || m.srcIndex < 0) {
                world.Refuse(__LINE__);  // m_srcStrip->m_group through NULL
                return 1;
            }
            const int creature = m.srcStrip->group->types[m.srcIndex];
            m.divideStatus = 1;
            m.garrisonStrip->Draw(creature);
            m.heroStrip->Draw(creature);
            return 1;
        }
    } else if (msg.id == kMsgMouseMove) {
        ui.wm->ConvertToHover(msg);
        if (msg.codeY != lastHover || msg.qualifier != lastQualifier) {
            lastHover = msg.codeY;
            lastQualifier = msg.qualifier;
            SetCommandAndText(msg);
        }
        return 1;
    }
    return 1;
}

MonsterJoinWindow::MonsterJoinWindow(ScreenWorld& w, GarrisonManager& mgr, int heroId, town::ArmyRef monsters,
                                     bool leaveGuards)
    : GarrisonBaseWindow(w, mgr, heroId, w.game->heroes[size_t(heroId)].owner, monsters) {
    isJoinDialog = 1;
    std::string title;
    if (leaveGuards) {
        title = w.General(kTextLeaveGuards);
    } else {
        int i = 0;
        while (i < game::kArmySlotCount && monsters.types[i] == -1) ++i;
        if (i == game::kArmySlotCount) {
            w.Refuse(__LINE__);  // m_armies[7] reads the counts
            i = 0;
        }
        title = Fmt(w.General(kTextMakeRoom), ArmyName(w, monsters.types[i], monsters.counts[i]));
    }
    TextWidget* t = Own(std::make_unique<TextWidget>(*w.ui, 0, 20, width, 30, title.c_str(), "medfont.fnt", 7, kTitle,
                                                     1, 0, 8));
    AddWidget(t, -1);
}

GarrisonWindow::GarrisonWindow(ScreenWorld& w, GarrisonManager& mgr, int heroId, int garrisonOwner,
                               town::ArmyRef group)
    : GarrisonBaseWindow(w, mgr, heroId, garrisonOwner, group) {
    TextWidget* t = Own(std::make_unique<TextWidget>(*w.ui, 0, 20, width, 30, w.General(kTextGarrison), "bigfont.fnt", 7,
                                                     kTitle, 1, 0, 8));
    AddWidget(t, -1);
    IconWidget* i = Own(std::make_unique<IconWidget>(*w.ui, 190, 50, 128, 64, kGarrisonIcon, "AVCgar10.def", 0, 0, false,
                                                     0, IconWidget::kPlain));
    AddWidget(i, -1);
}

void RunGarrison(ScreenWorld& world, GarrisonManager& m, int hero, int owner, bool removable, town::ArmyRef army) {
    GarrisonWindow window(world, m, hero, removable ? owner : -1, army);
    window.DoModal(false);
}

void RunMonsterJoin(ScreenWorld& world, GarrisonManager& m, int hero, town::ArmyRef monsters, bool leaveGuards) {
    MonsterJoinWindow window(world, m, hero, monsters, leaveGuards);
    world.host->SetPointer(0, kAdventureSet);
    world.ui->host->ShowPointer(true);
    window.DoModal(false);
}

void RunMonsterJoin(ScreenWorld& world, GarrisonManager& m, int hero, int type, int amount) {
    int32_t types[game::kArmySlotCount] = {-1, -1, -1, -1, -1, -1, -1}, counts[game::kArmySlotCount] = {};
    types[0] = type;
    counts[0] = amount;
    RunMonsterJoin(world, m, hero, town::ArmyRef{types, counts}, false);
}

}  // namespace h3::ui::screens
