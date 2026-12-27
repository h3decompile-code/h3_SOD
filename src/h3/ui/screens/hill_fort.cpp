#include "h3/ui/screens/hill_fort.h"

#include <cstdio>

#include "h3/game/hero_level.h"
#include "h3/mod/options.h"
#include "h3/ui/screens/hero_screen.h"

namespace h3::ui::screens {

namespace {
// genrltxt.txt lines.
constexpr int kTextHeroRollover = 16, kTextAlreadyUpgraded = 314, kTextCannotAffordOne = 315, kTextAllUpgraded = 316,
              kTextCannotAffordAll = 317, kTextUpgrade = 319, kTextFree = 345, kTextNotAvailable = 346,
              kTextUpgradeAll = 433;
constexpr int kHillFortObject = content::Raw(content::ObjectType::HillFort);  // g_quickViewText's entry
constexpr int kDefaultSet = 0, kGold = content::Raw(content::Resource::Gold);
// g_aszUpgradeIcons 0x63eb34, g_aszUpgradeAllIcons 0x63eb40 (by state: none, affordable, too expensive).
const char* const kUpgradeIcons[3] = {"aphlf1y.def", "aphlf1g.def", "aphlf1r.def"};
const char* const kUpgradeAllIcons[3] = {"aphlf4y.def", "aphlf4g.def", "aphlf4r.def"};
constexpr size_t kTextBuffer = 10;  // TUpgradeSlot's m_countText and m_goldCost

HillFortWindow* g_window = nullptr;  // g_hillFortWindow
const RegisterWindowGlobal kRegister_g_window(&g_window);

std::string Fmt(const char* f, const char* a, const char* b = nullptr) {
    char buf[1024];
    std::snprintf(buf, sizeof buf, f ? f : "", a, b);
    return buf;
}

void Send(Window& w, int codeX, int codeY, int extra, const char* text = nullptr) {
    Message m;
    m.id = kMsgWidget;
    m.codeX = codeX;
    m.codeY = codeY;
    m.extra = extra;
    m.text = text;
    w.BroadcastMessage(m);
}

int HillFortHandler(Message& msg);
}  // namespace

HillFortWindow::HillFortWindow(ScreenWorld& w, HillFortMemory& mem, int heroId)
    : Window(*w.ui, 0x32, 0x32, 0x28c, 0x15c,
             mod::Current().hd.cosmetic ? kWinSaveBackground | kWinShadowed : kWinSaveBackground),
      world(w), memory(mem), hero(heroId) {
    g_window = this;
    Ui& u = *w.ui;
    const game::HeroState& h = w.game->heroes[size_t(hero)];
    BitmapBorder* back = Own(std::make_unique<BitmapBorder>(u, 0, 0, 0x28c, 0x15c, kBackground, "APhlftBk.pcx", kPictureBorder));
    if (mod::Current().hd.cosmetic) back->SetPlayerColors(w.localPlayer);  // HD_SOD 0x01012d60, with the shadow
    Own(std::make_unique<TextWidget>(u, 0, 0x14, 0x28c, 0x15c,
                                     TextLine(w.db->texts, game::TextFileId::AdvObjNames, kHillFortObject), "bigfont.fnt",
                                     7, kTitle, 1, 0, kTextKind));
    const int picture = h.picture;
    const char* portrait = game::HeroPortraitName(*w.db, picture, true);
    if (!portrait) w.Refuse(__LINE__);
    Own(std::make_unique<BitmapBorder>(u, 0x1e, 0x3c, 0x3a, 0x40, kHeroPortrait, portrait, kPictureBorder));
    rollover = Own(std::make_unique<BitmapBackedTextWidget>(u, 7, 0x142, 0x27d, 0x13, nullptr, "smalfont.fnt", "APhlftrt.pcx",
                                                            1, kRollover, 1, 8));
    Own(std::make_unique<BitmapBorder>(u, 0x125, 0x112, 0x42, 0x20, kBackground, "Box64x30.pcx", kPictureBorder));
    Button* ok = Own(std::make_unique<Button>(u, 0x126, 0x113, 0x40, 0x1e, kOk, "iOkay.def", 0, 1, false, 0, kButtonStyle));
    ok->SetHotkey(1);
    ok->SetHotkey(0x1c);
    res::Font* calli = u.GetFont("Calli10R.fnt");
    const int numY = 0x7c - int(calli->Spec().height);
    u.Dispose(calli);
    auto icon = [&](int x0, int y0, int w0, int h0, int id0, int frame) {
        Own(std::make_unique<IconWidget>(u, x0, y0, w0, h0, id0, frame == -1 ? "twcrport.def" : "smalres.def",
                                         frame == -1 ? 0 : frame, 0, false, 0, IconWidget::kPlain));
    };
    auto text = [&](int x0, int y0, int w0, int h0, int id0, const char* font) {
        Own(std::make_unique<TextWidget>(u, x0, y0, w0, h0, "", font, 1, id0, 2, 0, kTextKind));
    };
    int x0 = 0x68;
    for (int i = 0; i < 7; x0 += 0x4c, ++i) {
        icon(x0 + 3, 0x3c, 0x3a, 0x40, kPortrait0 + i, -1);
        text(x0 + 3, numY, 0x3a, 0x40, kNum0 + i, "Verd10B.fnt");
        icon(x0, 0x80, 0x3e, 0x12, kGoldIcon0 + i, 6);
        text(x0, 0x80, 0x3e, 0x12, kGoldCost0 + i, "smalfont.fnt");
        icon(x0, 0x94, 0x3e, 0x12, kResIcon0 + i, 6);
        text(x0, 0x94, 0x3e, 0x12, kResCost0 + i, "smalfont.fnt");
    }
    x0 = 0x68;
    for (int i = 0; i < 7; x0 += 0x4c, ++i) {
        icon(x0, 0xed, 0x3e, 0x14, kTotalIcon0 + i, i);
        text(x0, 0xed, 0x3e, 0x14, kTotalCost0 + i, "smalfont.fnt");
    }
    x0 = 0x6b;
    for (int i = 0; i < 7; x0 += 0x4c, ++i) {
        Button* b = Own(std::make_unique<Button>(u, x0, 0xab, 0x3a, 0x1d, kUpgrade0 + i, kUpgradeIcons[2], 0, 1, false, 0, kButtonStyle));
        b->SetHotkey(i + 2);
    }
    Button* all = Own(std::make_unique<Button>(u, 0x1e, 0xe8, 0x3a, 0x1d, kUpgradeAll, "aphlf4y.def", 0, 1, false, 0, kButtonStyle));
    all->SetHotkey(0x1e);
    for (Widget* wd : widgets) AddWidget(wd, -1);
    Send(*this, kCmdSetPlayerColors, kBackground, w.localPlayer);
}

void HillFortWindow::Recalculate(bool drawDimmedButtons) {
    map::NewMapGame& g = *world.game;
    const game::HeroState& h = g.heroes[size_t(hero)];
    const map::PlayerState& payer = g.players[size_t(world.currentPlayer)];
    const std::vector<game::CreatureInfo>& creatures = *world.heroTables->creatures;
    if (town::HillFortRecalculate(fort, h, payer, g.mapKind, creatures, world.heroTables) != 0) {
        world.Refuse(__LINE__);
        return;
    }
    for (int i = 0; i < 7; ++i) {
        const town::HillFortSlot& s = fort.slot[size_t(i)];
        countText[size_t(i)] = std::to_string(s.count);
        resourceText[size_t(i)].clear();
        const std::optional<bool> base = town::IsBaseCreature(s.type, g.mapKind, creatures, world.heroTables);
        if (base && *base) {
            if (s.level == 0) {
                // strcpy(goldCost, "free"), then strcpy(resourceCost, ""): a line of ten or more characters ends at
                // the resource's text; one past the resource's buffer runs over the costs.
                const std::string free = world.General(kTextFree);
                if (free.size() >= 0x16) world.Refuse(__LINE__);
                goldText[size_t(i)] = free.substr(0, kTextBuffer);
            } else {
                goldText[size_t(i)] = std::to_string(s.cost[kGold]);
                if (s.resourceIndex != -1) resourceText[size_t(i)] = std::to_string(s.cost[size_t(s.resourceIndex)]);
                if (goldText[size_t(i)].size() >= kTextBuffer)
                    goldText[size_t(i)] = goldText[size_t(i)].substr(0, kTextBuffer) + resourceText[size_t(i)];
            }
        } else {
            // strcpy(goldCost, "not available"): a long line runs on through the resource's text into the costs.
            goldText[size_t(i)] = world.General(kTextNotAvailable);
            if (goldText[size_t(i)].size() >= 0x32) world.Refuse(__LINE__);
        }
        if (s.type != -1 && s.count > 0) {
            Send(*this, kCmdSetIconFrame, kPortrait0 + i, s.type + hero_screen_ids::kCreatureIconFrame0);
            Send(*this, kCmdSetText, kNum0 + i, 0, countText[size_t(i)].c_str());
            Send(*this, kCmdSetText, kGoldCost0 + i, 0, goldText[size_t(i)].c_str());
            if (s.resourceIndex == -1) {
                Send(*this, kCmdClearStatus, kResIcon0 + i, kCmdClearStatus);
            } else {
                Send(*this, kCmdSetIconFrame, kResIcon0 + i, s.resourceIndex);
                Send(*this, kCmdSetText, kResCost0 + i, 0, resourceText[size_t(i)].c_str());
            }
            Send(*this, kCmdSetIconName, kUpgrade0 + i, 0, kUpgradeIcons[s.state]);
        } else {
            Send(*this, kCmdClearStatus, kPortrait0 + i, kCmdClearStatus);
            Send(*this, kCmdClearStatus, kNum0 + i, kCmdClearStatus);
            Send(*this, kCmdClearStatus, kGoldIcon0 + i, kCmdClearStatus);
            Send(*this, kCmdClearStatus, kResIcon0 + i, kCmdClearStatus);
            Send(*this, kCmdSetStatus, kUpgrade0 + i, drawDimmedButtons ? kStDimmed : kStDimmedNoDraw);
        }
    }
    for (int t = 0; t < 7; ++t) {
        const int32_t total = fort.totalCost[size_t(t)];
        if (total > 0) {
            const std::string s = std::to_string(total);
            Send(*this, kCmdSetText, kTotalCost0 + t, 0, s.c_str());
        } else {
            Send(*this, kCmdSetText, kTotalCost0 + t, 0, "");
            Send(*this, kCmdClearStatus, kTotalIcon0 + t, kCmdClearStatus);
        }
    }
    Send(*this, kCmdSetIconName, kUpgradeAll, 0, kUpgradeAllIcons[fort.allState]);
}

void HillFortWindow::UpgradeSlot(int which, bool showMessage) {
    map::NewMapGame& g = *world.game;
    NormalDialogArgs a;
    switch (fort.slot[size_t(which)].state) {
    case 0:
        if (showMessage) {
            a.text = world.General(kTextAlreadyUpgraded);
            world.host->NormalDialog(a);
        }
        break;
    case 1:
        if (town::HillFortUpgradeSlot(fort, which, g.heroes[size_t(hero)], g.players[size_t(world.currentPlayer)], g.mapKind,
                                      *world.heroTables->creatures) != 0)
            world.Refuse(__LINE__);
        break;
    case 2:
        if (showMessage) {
            a.text = world.General(kTextCannotAffordOne);
            world.host->NormalDialog(a);
        }
        break;
    }
}

void HillFortWindow::UpgradeAll() {
    NormalDialogArgs a;
    switch (fort.allState) {
    case 0:
        a.text = world.General(kTextAllUpgraded);
        world.host->NormalDialog(a);
        break;
    case 2:
        a.text = world.General(kTextCannotAffordAll);
        world.host->NormalDialog(a);
        break;
    case 1:
        for (int i = 0; i < game::kArmySlotCount; ++i) UpgradeSlot(i, false);
        break;
    }
}

void HillFortWindow::HandleClick(Message& msg) {
    const bool rightClick = (uint32_t(msg.qualifier) >> 9) & 1;
    const game::HeroState& h = world.game->heroes[size_t(hero)];
    if (msg.codeY == kHeroPortrait) {
        NormalDialogArgs a;
        a.text = Fmt(world.General(kTextHeroRollover), game::HeroNameText(h).c_str(), HeroClassName(world, h).c_str());
        world.G(a.text);
        a.type = rightClick ? 4 : 1;
        world.host->NormalDialog(a);
        return;
    }
    if (msg.codeY >= kNum0 && msg.codeY < kNum0 + game::kArmySlotCount) msg.codeY -= kNum0 - kPortrait0;
    if (msg.codeY >= kPortrait0 && msg.codeY < kPortrait0 + game::kArmySlotCount) {
        const int creature = fort.slot[size_t(msg.codeY - kPortrait0)].type;
        if (creature == -1) return;
        // host: ViewCreatureCentered - TQuickTownWindow::quickWindowWait GOG 0x530d30 (the right click's quick view)
        world.host->ViewCreatureCentered(creature, 0x77, 0x20, !rightClick, rightClick);
        world.Unknown();
    }
}

void HillFortWindow::Update() {
    Recalculate(true);
    DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
}

void HillFortWindow::Run() {
    Recalculate(false);
    ui.wm->DoDialog(this, HillFortHandler, 0);
}

namespace {
int HillFortHandler(Message& msg) {
    HillFortWindow& win = *g_window;
    ScreenWorld& w = win.world;
    w.ui->host->PollSound();
    bool closeWindow = false;
    if (msg.id == kMsgWidget) {
        if (msg.codeX == kEvSelect || msg.codeX == kEvRightSelect) {
            win.HandleClick(msg);
        } else if (msg.codeX == kEvDeselect) {
            if (msg.codeY == HillFortWindow::kOk) {
                closeWindow = true;
            } else if (msg.codeY >= HillFortWindow::kUpgrade0 && msg.codeY < HillFortWindow::kUpgrade0 + game::kArmySlotCount) {
                win.UpgradeSlot(msg.codeY - HillFortWindow::kUpgrade0, true);
                win.Update();
            } else if (msg.codeY == HillFortWindow::kUpgradeAll) {
                win.UpgradeAll();
                win.Update();
            }
        }
    } else if (msg.id == kMsgMouseMove) {
        const int hoverId = win.FindWidget(msg.mouseX, msg.mouseY);
        if (hoverId == win.memory.hoverId) return kConsume;
        win.memory.hoverId = hoverId;
        w.host->SetPointer(1, kDefaultSet);
        const game::HeroState& h = w.game->heroes[size_t(win.hero)];
        const auto plural = [&](int slot) -> const char* {
            const int type = win.fort.slot[size_t(slot)].type;
            const auto& creatures = *w.heroTables->creatures;
            if (type >= 0 && size_t(type) < creatures.size()) return creatures[size_t(type)].namePlural.c_str();
            // akCreatureTypeTraits[type].m_plural_name (+0x18) past the table (QR1-T9): the row the original reads
            // and the exe's bytes its pointer names; unknown memory or a pointer outside the image is refused.
            constexpr size_t kPluralName = 0x18;
            const std::optional<int32_t> p = game::CreatureRowI32(*w.heroTables, type, kPluralName);
            const res::ExeImage* exe = w.heroTables->exe;
            if (!p || !exe || !exe->At(uint32_t(*p), 1)) {
                w.Refuse(__LINE__);
                return "";
            }
            return w.G(exe->CString(uint32_t(*p))).c_str();
        };
        const char* text = "";
        if (hoverId == HillFortWindow::kHeroPortrait) {
            text = w.G(Fmt(w.General(kTextHeroRollover), game::HeroNameText(h).c_str(), HeroClassName(w, h).c_str())).c_str();
        } else if (hoverId == HillFortWindow::kUpgradeAll) {
            text = w.General(kTextUpgradeAll);
        } else if (hoverId >= HillFortWindow::kPortrait0 && hoverId < HillFortWindow::kPortrait0 + game::kArmySlotCount) {
            text = plural(hoverId - HillFortWindow::kPortrait0);
        } else if (hoverId >= HillFortWindow::kUpgrade0 && hoverId < HillFortWindow::kUpgrade0 + game::kArmySlotCount) {
            text = w.G(Fmt(w.General(kTextUpgrade), plural(hoverId - HillFortWindow::kUpgrade0))).c_str();
        } else {
            w.host->SetPointer(0, kDefaultSet);
        }
        msg.text = text;
        msg.id = kMsgWidget;
        msg.codeX = kCmdSetText;
        msg.codeY = HillFortWindow::kRollover;
        win.BroadcastMessage(msg);
        win.DrawWindow(true, HillFortWindow::kRollover, HillFortWindow::kRollover);
        return kConsume;
    }
    if (closeWindow) {
        msg.id = kMsgWidget;
        w.ui->wm->dialogReturn = msg.codeY;
        msg.codeY = kEvEndDialog;
        msg.codeX = kEvEndDialog;
        return kForward;
    }
    return kConsume;
}
}  // namespace

void RunHillFort(ScreenWorld& world, HillFortMemory& memory, int hero) {
    HillFortWindow window(world, memory, hero);
    window.CenterWindow(-1, -1);
    window.Run();
    g_window = nullptr;
}

}  // namespace h3::ui::screens
