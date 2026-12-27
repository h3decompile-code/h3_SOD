#include "h3/ui/screens/recruit_window.h"

#include <cstdio>
#include <cstdlib>

#include "h3/mod/options.h"
#include "h3/town/hd_qam.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/town_screen.h"

namespace h3::ui::screens {

namespace {
// genrltxt.txt lines.
constexpr int kTextTitle = 17, kTextGarrisonFull = 18, kTextCreaturesAvailable = 218, kTextBackpackFull = 327, kTextCostPerTroop = 347,
              kTextProvisionsFormat = 426, kTextAvailable = 466, kTextTotalCost = 467;
constexpr int kHelpBlockRecruit = 13;
constexpr uint32_t kSiegeWeapon = 0x40;
constexpr int kSourceTown = 0x62;
// g_creatureBackgroundNames 0x68290c: by the creature's town + 1 (-1 neutral).
const char* const kCreatureBackgrounds[10] = {"CrBkgNeu.pcx", "CrBkgCas.pcx", "CrBkgRam.pcx", "CrBkgTow.pcx",
                                               "CrBkgInf.pcx", "CrBkgNec.pcx", "CrBkgDun.pcx", "CrBkgStr.pcx",
                                               "CrBkgFor.pcx", "CrBkgEle.pcx"};
using namespace recruit_window_ids;  // the creature and resource ids (recruit_window.h)
// game::getAlignment: on an RoE map the four base elementals (112..115) have no town.
int Alignment(const ScreenWorld& w, int creature) {
    if (w.game->mapKind == kMapKindRoe && creature >= kFirstElemental && creature <= kLastElemental) return -1;
    return (*w.heroTables->creatures)[size_t(creature)].town;
}

// recruitSliderCallback: the slider's state is the number to buy.
void SliderCallback(int state, Window* parent) {
    RecruitWindow* w = static_cast<RecruitWindow*>(parent);
    RecruitManager& m = w->info;
    m.u.numberToBuy = state;
    w->acceptButton->Enable(state != 0);
    m.Update(false, -1);
    w->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

std::string Num(int v) { return std::to_string(v); }
}  // namespace

// TRecruitWindow::TRecruitWindow GOG 0x54e850
RecruitWindow::RecruitWindow(ScreenWorld& w, int x0, int y0, int altResource, RecruitManager& m)
    : Window(*w.ui, x0, y0, 0x1e5, 0x18b, 0x12), info(m) {
    Ui& u = *w.ui;
    const int alt = altResource != -1 ? 0 : 0x18;
    const int frameColor = (*u.systemPalette)[31];
    auto text = [&](int x, int y, int wd, int h, const char* t, const char* font, int color, int id, uint32_t justify) {
        Own(std::make_unique<TextWidget>(u, x, y, wd, h, t, font, color, id, justify, 0, kTextKind));
    };
    auto icon = [&](int x, int y, int id) {
        Own(std::make_unique<IconWidget>(u, x, y, 0x20, 0x20, id, "resource.def", 6, 0, false, 0, 0x10));
    };
    Own(std::make_unique<BitmapBorder>(u, 0, 0, 0x1e5, 0x18b, 0, "TPrcrt.pcx", kPictureBorder));
    Own(std::make_unique<ColoredBorderFrame>(u, 0x40, 0xde, 0x63, 0x4c, 0x227, frameColor, 0x400));
    Own(std::make_unique<ColoredBorderFrame>(u, 0x142, 0xde, 0x63, 0x4c, 0x228, frameColor, 0x400));
    Own(std::make_unique<ColoredBorderFrame>(u, 0xac, 0xde, 0x43, 0x2a, 0x229, frameColor, 0x400));
    Own(std::make_unique<ColoredBorderFrame>(u, 0xf6, 0xde, 0x43, 0x2a, 0x22a, frameColor, 0x400));
    text(0xf, 0x14, 0x1c8, 0x1a, "", "bigfont.fnt", 7, kTitle, 1);
    text(0x42, 0xe0, 0x5f, 0x11, w.General(kTextCostPerTroop), "smalfont.fnt", 1, 0x1f4, 5);
    icon(alt + 0x4a, 0xf3, 0x1f8);
    icon(0x7a, 0xf3, kResourceIcon);
    text(alt + 0x42, 0x117, 0x30, 0x11, "", "smalfont.fnt", 1, kGoldPerTroop, 5);
    text(0x72, 0x117, 0x30, 0x11, "", "smalfont.fnt", 1, kResourcePerTroop, 5);
    text(0xad, 0xdf, 0x41, 0x15, w.General(kTextAvailable), "smalfont.fnt", 1, 0x208, 5);
    text(0xae, 0xf5, 0x3f, 0x11, "", "smalfont.fnt", 1, kAvailable, 5);
    text(0xf7, 0xdf, 0x41, 0x15, w.General(kTextTitle), "smalfont.fnt", 1, 0x20d, 5);
    Own(std::make_unique<TextEntry>(u, 0xf8, 0xf5, 0x3f, 0x11, 0xa, "0", "smalfont.fnt", 4, 5, nullptr, 0, kQuantity, 0,
                                    TextEntry::kReadInset, 0, 0));
    quantitySlider = Own(std::make_unique<Slider>(u, 0xb0, 0x117, 0x87, 0x10, 0x22f, 0xa, &SliderCallback,
                                                  Slider::kBrown, 0, false));
    text(0x144, 0xe0, 0x5f, 0x11, w.General(kTextTotalCost), "smalfont.fnt", 1, 0x20f, 5);
    icon(alt + 0x14c, 0xf3, 0x210);
    icon(0x17c, 0xf3, kTotalResourceIcon);
    text(alt + 0x144, 0x117, 0x30, 0x11, "", "smalfont.fnt", 1, kTotalGold, 5);
    text(0x174, 0x117, 0x30, 0x11, "", "smalfont.fnt", 1, kTotalResource, 5);
    Own(std::make_unique<BitmapBorder>(u, 8, 0x172, 0x1d4, 0x12, kStatusBorder, "StatBar.pcx", kPictureBorder));
    text(8, 0x172, 0x1d4, 0x12, nullptr, "smalfont.fnt", 1, kStatusText, 1);
    Own(std::make_unique<BitmapBorder>(u, 0x85, 0x138, 0x42, 0x22, -1, "Box64x32.pcx", kPictureBorder));
    maximumButton = Own(std::make_unique<Button>(u, 0x86, 0x139, 0x40, 0x20, kMaximum, "ircbtns.def", 0, 1, false, 0x32, kButtonStyle));
    Own(std::make_unique<BitmapBorder>(u, 0xd3, 0x138, 0x42, 0x22, -1, "Box64x32.pcx", kPictureBorder));
    acceptButton = Own(std::make_unique<Button>(u, 0xd4, 0x139, 0x40, 0x20, kAccept, "iBY6432.def", 0, 1, false, 0x1c, kButtonStyle));
    Own(std::make_unique<BitmapBorder>(u, 0x121, 0x138, 0x42, 0x22, -1, "Box64x32.pcx", kPictureBorder));
    Own(std::make_unique<Button>(u, 0x122, 0x139, 0x40, 0x20, kCancel, "iCN6432.def", 0, 1, false, 1, kButtonStyle));
    const auto& types = m.u.monTypes;
    if (types[3] != -1) {
        AddCreatureWidgets(w, 0x1c, 0x41, types[0], 0);
        AddCreatureWidgets(w, 0x8a, 0x41, types[1], 1);
        AddCreatureWidgets(w, 0xf8, 0x41, types[2], 2);
        AddCreatureWidgets(w, 0x166, 0x41, types[3], 3);
    } else if (types[2] != -1) {
        AddCreatureWidgets(w, 0x1e, 0x41, types[0], 0);
        AddCreatureWidgets(w, 0xc1, 0x41, types[1], 1);
        AddCreatureWidgets(w, 0x164, 0x41, types[2], 2);
    } else if (types[1] != -1) {
        AddCreatureWidgets(w, 0x85, 0x41, types[0], 0);
        AddCreatureWidgets(w, 0xfd, 0x41, types[1], 1);
    } else {
        AddCreatureWidgets(w, 0xc1, 0x41, types[0], 0);
    }
    for (Widget* wd : widgets) AddWidget(wd, -1);
    // HD+ (HiHook on this constructor, 0x0109db20): no number typed when it is not the turn of the player here.
    if (mod::Current().hd.plus && w.localPlayer != w.currentPlayer) GetWidget(kQuantity)->Enable(false);
}

void RecruitWindow::AddCreatureWidgets(ScreenWorld& w, int x0, int y0, int creature, int slot) {
    Ui& u = *w.ui;
    Own(std::make_unique<BitmapBorder>(u, x0, y0, 100, 130, slot + 0x21e, kCreatureBackgrounds[Alignment(w, creature) + 1], kPictureBorder));
    creatures[size_t(slot)] = Own(std::make_unique<IconWidget>(u, x0, y0, 100, 130, slot + 0x216,
                                                               (*w.heroTables->creatures)[size_t(creature)].defName.c_str(), 0,
                                                               2, false, 0, IconWidget::kCreature));
    Own(std::make_unique<ColoredBorderFrame>(u, x0 - 1, y0 - 1, 102, 132, slot + kCreature0, (*u.systemPalette)[31], 0x400));
}

void RecruitManager::Update(bool newMonster, int slot) {
    RecruitWindow& w = *window;
    const int before = u.numberToBuy;
    if (town::Update(u, rw, slot) != 0) {
        world.Refuse(__LINE__);
        return;
    }
    auto setText = [&](int id, const std::string& t) {
        Message m;
        m.id = kMsgWidget;
        m.codeX = kCmdSetText;
        m.codeY = id;
        m.text = t.c_str();
        w.BroadcastMessage(m);
    };
    setText(RecruitWindow::kTitle, world.G(std::string(world.General(kTextTitle)) + " " + ArmyName(world, u.monsterType, 2)));
    setText(RecruitWindow::kAvailable, world.G(Num(*u.numAvail - before)));
    // TH-F12 (asm GOG 0x5504f7): another machine's turn in a network game disables the three controls.
    if (world.remoteOn && !world.LocalHuman(world.currentPlayer)) {
        w.acceptButton->Enable(false);
        w.maximumButton->Enable(false);
        w.quantitySlider->Enable(false);
    } else {
        w.acceptButton->Enable(u.numberToBuy != 0 && u.maxAvail > 0 && !u.viewOnly);
        w.maximumButton->Enable(u.maxAvail > 0 && !u.viewOnly);
        w.quantitySlider->Enable(u.maxAvail > 0 && !u.viewOnly);
    }
    if (newMonster) {
        w.quantitySlider->SetResolution(u.maxAvail + 1);
        w.quantitySlider->SetState(u.numberToBuy);
    }
    setText(RecruitWindow::kQuantity, world.G(Num(u.numberToBuy)));
    setText(RecruitWindow::kTotalGold, world.G(Num(u.totalGold)));
    setText(RecruitWindow::kGoldPerTroop, world.G(Num(u.goldPerTroop)));
    setText(RecruitWindow::kTotalResource, world.G(Num(u.totalResources)));
    setText(RecruitWindow::kResourcePerTroop, world.G(Num(u.resourcesPerTroop)));
    for (int k = 0; k < 4; ++k)
        w.BroadcastMessage(kMsgWidget, kCmdSetColor, RecruitWindow::kCreature0 + k, (*world.ui->systemPalette)[31]);
    w.BroadcastMessage(kMsgWidget, kCmdSetColor, u.selected + RecruitWindow::kCreature0, (*world.ui->systemPalette)[36]);
}

int RecruitManager::OpenOriginal() {
    // A creature type past the table (a hacked dwelling, garrison or portal): TRecruitWindow's addCreatureWidgets reads
    // akCreatureTypeTraits[type] unchecked (its town and DEF name: the exe's data around the table; row -2's DEF name
    // pointer is 0x2a, the original faults there). Not reproduced. UI round 21: the one row outside 0..150 whose town
    // and DEF the window can load is 555 (game::kCreatureStaticBefore); the original builds the window and formats the
    // title's "" (getArmyName, GOG 0x54ff8c), then faults in update(1, slot): the row's war-machine bit makes it read
    // m_thisHero->hasArtifact (NULL for the portal and town recruits) and its gold cost 0 is the divisor of
    // maxGold (Diff_Uitest21_PortalTypes' probe). Every such type is refused here, before the window.
    for (int32_t t : u.monTypes)
        if (t != -1 && (t < 0 || size_t(t) >= world.heroTables->creatures->size())) {
            world.Refuse(__LINE__);
            return -1;
        }
    window = std::make_unique<RecruitWindow>(world, 143, 16, u.altResource, *this);
    RecruitWindow& w = *window;
    u.numberToBuy = 0;
    u.totalGold = 0;
    u.totalResources = 0;
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (world.localPlayer, host-supplied).
    w.BroadcastMessage(kMsgWidget, kCmdSetPlayerColors, 0, world.localPlayer);
    auto setText = [&](int id, const std::string& t) {
        Message m;
        m.id = kMsgWidget;
        m.codeX = kCmdSetText;
        m.codeY = id;
        m.text = t.c_str();
        w.BroadcastMessage(m);
    };
    setText(RecruitWindow::kTitle, world.G(std::string(world.General(kTextTitle)) + " " + ArmyName(world, u.monsterType, 2)));
    setText(RecruitWindow::kGoldPerTroop, world.G(Num(u.goldPerTroop)));
    if (u.altResource != -1) {
        setText(RecruitWindow::kResourcePerTroop, world.G(Num(u.resourcesPerTroop)));
        w.BroadcastMessage(kMsgWidget, kCmdSetIconFrame, RecruitWindow::kResourceIcon, u.altResource);
        w.BroadcastMessage(kMsgWidget, kCmdSetIconFrame, RecruitWindow::kTotalResourceIcon, u.altResource);
    } else {
        for (int id : {int(RecruitWindow::kResourceIcon), int(RecruitWindow::kTotalResourceIcon),
                       int(RecruitWindow::kResourcePerTroop), int(RecruitWindow::kTotalResource)})
            w.BroadcastMessage(kMsgWidget, kCmdClearStatus, id, kStActive | kStDrawn);
    }
    world.host->SetPointer(0, 0);
    for (int slot = 3; slot >= 0; --slot)
        if (w.creatures[size_t(slot)]) Update(true, slot);
    world.ui->wm->BroadcastMessage(kMsgWidget, kCmdSetStatus, 0x7800, kStDimmed | kStUpdate);
    world.ui->wm->AddWindow(&w, -1, true);
    w.quantitySlider->SetResolution(u.maxAvail + 1);
    updateNeeded = 0;
    errorExit = 0;
    w.acceptButton->Enable(false);
    const int gold = (*world.heroTables->creatures)[size_t(u.monsterType)].cost[kGold];
    if (*u.numAvail == 0 || world.game->players[size_t(world.currentPlayer)].resources[kGold] < gold) {
        w.acceptButton->Enable(false);
        w.maximumButton->Enable(false);
    }
    // g_recruitSavedMenu := g_currMenu, kbChangeMenu(g_dfltMenu) GOG 0x4f8180 (the window's menu bar): after the window
    // is added and its buttons set (asm GOG 0x550234..0x550244; TH-T6).
    {
        UiHost& host = *world.ui->host;
        const MenuBarState* menus = host.MenuBar();
        savedMenu = menus ? menus->currMenu : 0;
        host.KbChangeMenu(menus ? menus->defaultMenu : 0);
    }
    status = 1;
    // A network game whose current player is not a local human (another machine's turn): the purchase buttons
    // disabled (GOG 0x550282..0x5502b9).
    if (world.remoteOn && !world.LocalHuman(world.currentPlayer)) {
        w.acceptButton->Enable(false);
        w.maximumButton->Enable(false);
    }
    return 0;
}

void RecruitManager::Close() {
    world.ui->wm->RemoveWindow(window.get());
    window.reset();
    world.ui->wm->BroadcastMessage(kMsgWidget, kCmdClearStatus, 0x7800, kStDimmed | kStUpdate);
    // A purchase in a dwelling of the town screen (or its fort): g_townManager's resetStrips and
    // m_resourceDisplay->update(1, 0).
    if (u.source == kSourceTown && updateNeeded && u.inTownMainScreen) {
        if (!world.townManager || !world.townManager->resourceDisplay) {
            world.Refuse(__LINE__);
        } else {
            world.townManager->ResetStrips();  // townManager::resetStrips GOG 0x5d5530
            world.townManager->resourceDisplay->Update(true, false);
        }
    }
    status = 0;
    world.ui->host->KbChangeMenu(savedMenu);  // kbChangeMenu(g_recruitSavedMenu) GOG 0x4f8180
}

void RecruitManager::SetRolloverText(int codeY) {
    std::string text;
    if (codeY == RecruitWindow::kMaximum)
        text = HelpText(world.db->texts, kHelpBlockRecruit, 0, false);
    else if (codeY == RecruitWindow::kCancel)
        text = HelpText(world.db->texts, kHelpBlockRecruit, 2, false);
    else if (codeY == RecruitWindow::kAccept)
        text = HelpText(world.db->texts, kHelpBlockRecruit, 1, false);
    world.G(text);
    Message m;
    m.id = kMsgWidget;
    m.codeX = kCmdSetText;
    m.codeY = RecruitWindow::kStatusText;
    m.text = text.c_str();
    window->BroadcastMessage(m);
    window->DrawWindow(false, RecruitWindow::kStatusBorder, RecruitWindow::kStatusText);
    world.ui->wm->UpdateScreen(window->x + 8, window->y + 0x172, 0x1d4, 0x12);
}

int RecruitManager::Finish(Message& msg) {
    msg.id = kMsgExecutiveId;
    msg.codeX = kExecReturnResult;
    return kForward;
}

int RecruitManager::MainOriginal(Message& msg) {
    RecruitWindow& w = *window;
    Ui& ui = *world.ui;
    // The turn timer, then in a network game the session's messages (TH-F11, asm GOG 0x5509ce..0x5509f0):
    // checkHandleNet(1, &received) on g_dPlay->getNetMsgHandler(); a received message with getAbortPopupMsg() set ends
    // the dialog like the timeout.
    bool abortDialog = world.host->TurnExpired();
    if (!abortDialog && world.remoteOn && world.netPump) {
        uint8_t received = 0;
        world.netPump->CheckHandleNet(1, &received);
        if (received && world.netPump->AbortPopupMsg()) abortDialog = true;
    }
    if (abortDialog) {
        ui.wm->dialogReturn = 0x7800;
        msg.id = kMsgExecutiveId;
        msg.codeX = kExecReturnResult;
        msg.codeY = kEvEndDialog;
        return kForward;
    }
    const long elapsed = static_cast<long>(ui.Time() - ui.timers[0]);
    if (elapsed >= 0) {
        ui.timers[0] += uint32_t(elapsed > 100 ? elapsed : 100);
        for (int slot = 0; slot < 4; ++slot) {
            IconWidget* c = w.creatures[size_t(slot)];
            if (!c) continue;
            const int type = u.monTypes[size_t(slot)];
            // Inlined here: IsSiegeWeapon GOG 0x47b180 (catapult to ammo cart)
            if (type >= kFirstSiegeEngine && type <= kLastSiegeEngine)
                c->NextRandomSiegeEngineFrame(*ui.rng);
            else
                c->NextRandomFrame(*ui.rng);
        }
        w.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    }
    const bool exitFlag = (static_cast<uint32_t>(msg.qualifier) >> 9) & 1;
    switch (msg.id) {
    case kMsgWidget:
        if (msg.codeX == kEvSelect || msg.codeX == kEvRightSelect) {
            const int id = msg.codeY;
            if (id == RecruitWindow::kQuantity) {
                if (!exitFlag) {
                    msg.codeX = kCmdGetText;
                    w.BroadcastMessage(msg);
                    u.numberToBuy = std::atoi(msg.text ? msg.text : "");
                    if (u.numberToBuy < 0) u.numberToBuy = 0;
                    if (u.numberToBuy > u.maxAvail) u.numberToBuy = u.maxAvail;
                    w.quantitySlider->SetState(u.numberToBuy);
                    w.acceptButton->Enable(u.numberToBuy != 0);
                    Update(false, -1);
                }
            } else if (id >= RecruitWindow::kCreature0 && id < RecruitWindow::kCreature0 + 4) {
                const int slot = id - RecruitWindow::kCreature0;
                if (u.selected != slot && !exitFlag) {
                    u.selected = slot;
                    u.monsterType = u.monTypes[size_t(slot)];
                    u.numberToBuy = 0;
                    w.quantitySlider->SetState(0);
                    w.acceptButton->Enable(false);
                    Update(true, slot);
                } else {
                    world.host->ViewCreature(u.monTypes[size_t(slot)], 0x77, 0x20, !exitFlag, exitFlag);
                    world.Unknown();
                }
            }
            w.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        } else if (msg.codeX == kEvDeselect) {
            const int id = msg.codeY;
            if (id == RecruitWindow::kMaximum) {
                if (!exitFlag) {
                    u.numberToBuy = u.maxAvail;
                    w.quantitySlider->SetState(u.numberToBuy);
                    w.acceptButton->Enable(u.numberToBuy != 0);
                    Update(false, -1);
                    w.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
                }
            } else if (id == RecruitWindow::kAccept) {
                if (exitFlag) break;
                if (u.numberToBuy == 0 && u.monTypes[1] == -1) return Finish(msg);
                const game::CreatureInfo& c = (*world.heroTables->creatures)[size_t(u.monsterType)];
                const bool siege = (c.flags & kSiegeWeapon) != 0;
                const bool joins = siege || town::CanJoin(u.army, u.monsterType);
                // Inlined here: hero::getNumberInBackpack GOG 0x4d90c0 (with 1: the signed count byte, int8_t(backpackCount)).
                const bool fullPack = siege && u.hero >= 0 &&
                                      int8_t(world.game->heroes[size_t(u.hero)].backpackCount) + u.numberToBuy > game::kBackpackSize;
                const int bought = u.numberToBuy;
                const std::optional<town::AcceptResult> r = town::Accept(u, rw);
                if (!r) {
                    world.Refuse(__LINE__);
                    break;
                }
                if (*r == town::AcceptResult::Refused) {
                    NormalDialogArgs a;
                    if (fullPack)
                        a.text = world.General(kTextBackpackFull);
                    else if (!joins && u.armyIsTownGarrison)
                        a.text = world.General(kTextGarrisonFull);
                    else
                        // Inlined here: formatString GOG 0x50c600 (Format1's snprintf)
                        a.text = Format1(world.General(kTextProvisionsFormat), ArmyName(world, u.monsterType, bought));
                    world.host->NormalDialog(a);
                    break;
                }
                w.quantitySlider->SetState(0);
                w.acceptButton->Enable(false);
                if (*r == town::AcceptResult::Closed) return Finish(msg);
                Update(true, u.selected);
                // host: AdvBottomView - advManager::updBottomView GOG 0x415de0 (1, 1, 1)
                world.host->AdvBottomView();
                w.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
            } else if (id == RecruitWindow::kCancel) {
                if (exitFlag) break;
                u.numberToBuy = 0;
                w.acceptButton->Enable(false);
                return Finish(msg);
            }
        }
        break;
    case kMsgMouseMove:
        ui.wm->ConvertToHover(msg);
        if (msg.codeY != ui.wm->lastHover) {
            ui.wm->lastHover = msg.codeY;
            SetRolloverText(msg.codeY);
        }
        break;
    }
    return kConsume;
}

int RunRecruit(ScreenWorld& world, town::RecruitUnit& unit, const town::RecruitWorld& rw) {
    RecruitManager manager(world, unit, rw);
    return ExecutiveDialog(world, manager);
}

int RunTownRecruit(ScreenWorld& world, const town::RecruitWorld& rw, int townIndex, int dwelling, int inTownMainScreen) {
    std::optional<town::RecruitUnit> u = town::TownRecruit(rw, townIndex, dwelling, inTownMainScreen);
    if (!u) {
        world.Refuse(__LINE__);
        return -1;
    }
    world.ui->timers[0] = world.ui->Time() + 100;
    // Inlined here: GameTime::get GOG 0x4f82e0 (ui->Time())
    return RunRecruit(world, *u, rw);
}

// quickViewRecruit GOG 0x551780.
void QuickViewRecruit(ScreenWorld& w, int creature, int count) {
    Ui& u = *w.ui;
    // getMonsterCost and the icon read akCreatureTypeTraits[creature] unchecked: a type past the table (a hacked
    // dwelling) reads the exe's data around it (row -2: town 0, the DEF name pointer 0x2a - the original faults in the
    // icon). Not reproduced.
    if (creature < 0 || size_t(creature) >= w.heroTables->creatures->size()) {
        w.Refuse(__LINE__);
        return;
    }
    const game::CreatureInfo& c = (*w.heroTables->creatures)[size_t(creature)];
    int altResource = -1, resourcesPerTroop = 0, resourceX = 24;
    for (int i = 0; i < 6; ++i)
        if (c.cost[size_t(i)] != 0) {
            altResource = i;
            resourcesPerTroop = c.cost[size_t(i)];
            resourceX = 0;
            break;
        }
    // The window is never freed by the original (doQuickView leaves it to the caller, who drops the pointer).
    // HD_SOD's patches 0x551c32 / 0x551c34 put it lower and more to the left, at every size.
    const bool moved = u.hd != nullptr;
    constexpr int kHdX = 336, kHdY = 96;
    Window window(u, moved ? kHdX : 356, moved ? kHdY : 16, 160, 320, 0x12);
    std::vector<std::unique_ptr<Widget>> own;
    auto add = [&](std::unique_ptr<Widget> wd) {
        window.AddWidget(wd.get(), -1);
        own.push_back(std::move(wd));
    };
    add(std::make_unique<BitmapBorder>(u, 0, 0, 161, 324, 0, "crtoinfo.pcx", kPictureBorder));
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (the screen world's localPlayer)
    window.BroadcastMessage(kMsgWidget, kCmdSetPlayerColors, 0, w.localPlayer);
    add(std::make_unique<TextWidget>(u, 0, 20, 161, 20, ArmyName(w, creature, 2), "smalfont.fnt", 1, 0x222, 5, 0, kTextKind));
    add(std::make_unique<BitmapBorder>(u, 30, 44, 100, 130, 0x21e, kCreatureBackgrounds[Alignment(w, creature) + 1], kPictureBorder));
    add(std::make_unique<IconWidget>(u, 30, 44, 100, 130, 0x216, c.defName.c_str(), 0, 2, false, 0, IconWidget::kCreature));
    const std::string available = w.G(std::string(w.General(kTextCreaturesAvailable)) + " " + Num(count));
    add(std::make_unique<TextWidget>(u, 30, 182, 100, 17, available.c_str(), "smalfont.fnt", 1, 0x209, 5, 0, kTextKind));
    add(std::make_unique<TextWidget>(u, 32, 218, 96, 19, w.General(kTextCostPerTroop), "smalfont.fnt", 1, 0x1f4, 5, 0, kTextKind));
    add(std::make_unique<IconWidget>(u, resourceX + 40, 238, 32, 32, 0x1f8, "resource.def", 6, 0, false, 0, 0x10));
    add(std::make_unique<IconWidget>(u, 90, 238, 32, 32, 0x1fc, "resource.def", 6, 0, false, 0, 0x10));
    add(std::make_unique<TextWidget>(u, resourceX + 40, 273, 32, 17, "", "smalfont.fnt", 1, 0x200, 1, 0, kTextKind));
    add(std::make_unique<TextWidget>(u, 90, 273, 32, 17, "", "smalfont.fnt", 1, 0x204, 1, 0, kTextKind));
    auto setText = [&](int id, const std::string& t) {
        Message m;
        m.id = kMsgWidget;
        m.codeX = kCmdSetText;
        m.codeY = id;
        m.text = t.c_str();
        window.BroadcastMessage(m);
    };
    setText(RecruitWindow::kGoldPerTroop, w.G(Num(c.cost[kGold])));
    if (altResource != -1) {
        setText(RecruitWindow::kResourcePerTroop, w.G(Num(resourcesPerTroop)));
        window.BroadcastMessage(kMsgWidget, kCmdSetIconFrame, RecruitWindow::kResourceIcon, altResource);
    } else {
        window.BroadcastMessage(kMsgWidget, kCmdClearStatus, RecruitWindow::kResourceIcon, kStActive | kStDrawn);
        window.BroadcastMessage(kMsgWidget, kCmdClearStatus, RecruitWindow::kResourcePerTroop, kStActive | kStDrawn);
    }
    u.wm->DoQuickView(&window);
}


// --- Block B5: HD's UI.RecruitDlg.AutoSet (HD.SoD's HiHooks 0x5502a0 -> 0x01038d30, 0x550d40 -> 0x01038b20) ---

// FUN_01038a00(manager, n): the amount set to n within 0..maxAvail, the slider and the accept button follow,
// recruitUnit::update(0, -1) and the window drawn.
void RecruitManager::HdSetAmount(int n) {
    RecruitWindow& w = *window;
    u.numberToBuy = town::hdqam::RecruitClamp(n, u.maxAvail);
    w.quantitySlider->SetState(u.numberToBuy);
    w.acceptButton->Enable(u.numberToBuy != 0);
    Update(false, -1);
    w.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

// FUN_01038d30: the original open, then recruitUnit::main with the Max button's release (through HD's main hook:
// the amount ends at 1 when the stock is all the player can buy, else at that), then the amount set to 1 (or, with
// UI.RecruitDlg.AutoSet.Max, to all).
int RecruitManager::Open() {
    const int r = OpenOriginal();
    if (!mod::Current().hd.recruitAutoSet || !window) return r;
    Message m;
    m.id = kMsgWidget;
    m.codeX = kEvDeselect;
    m.codeY = RecruitWindow::kMaximum;
    Main(m);
    HdSetAmount(mod::Current().hd.recruitAutoSetMax ? u.maxAvail : 1);
    return r;
}

// FUN_01038b20: Max toggles between all and one (its right click does nothing); a click on another creature keeps
// the amount (at least 1). When the dialog ends with a town screen open, the town window is redrawn
// with the creature panel's numbers refreshed (0x0100c6d0).
int RecruitManager::Main(Message& msg) {
    if (!mod::Current().hd.recruitAutoSet) return MainOriginal(msg);
    const bool right = (msg.qualifier & kModRight) != 0;
    if (msg.id == kMsgWidget && msg.codeX == kEvDeselect && msg.codeY == RecruitWindow::kMaximum) {
        if (!right) {
            const int keep = town::hdqam::RecruitMaxToggle(u.numberToBuy, u.maxAvail);
            MainOriginal(msg);
            HdSetAmount(keep);
        }
        return kConsume;
    }
    if (msg.id == kMsgWidget && msg.codeX == kEvSelect && msg.codeY >= RecruitWindow::kCreature0 &&
        msg.codeY < RecruitWindow::kCreature0 + 4 && !right && u.selected != msg.codeY - RecruitWindow::kCreature0) {
        const int keep = town::hdqam::RecruitKeepOnSwitch(u.numberToBuy);
        const int r = MainOriginal(msg);
        HdSetAmount(keep);
        return r;
    }
    const int r = MainOriginal(msg);
    if (r == kForward && world.townManager && world.townManager->townWindow) {
        world.townManager->HdRefreshAvailable();
        world.townManager->townWindow->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    }
    return r;
}

}  // namespace h3::ui::screens
