#include "h3/ui/screens/castle_window.h"

#include <cstdio>
#include <optional>

#include "h3/adv/new_week.h"
#include "h3/game/town_data.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/recruit_window.h"
#include "h3/ui/sprite.h"

namespace h3::ui::screens {

namespace {
using namespace castle_window_ids;  // the town type and building ids (castle_window.h)
// genrltxt.txt lines.
constexpr int kTextRecruit = 17, kTextAttack = 191, kTextDefense = 192, kTextSpeed = 194, kTextGrowth = 195,
              kTextDamage = 200, kTextAvailable = 218, kTextHealth = 389;
constexpr int kHelpAdventureWindow = 4;
// g_resourceHelpIndices 0x642e70: the adventure window's help line of each resource bar widget.
constexpr int kResourceHelp[8] = {19, 20, 21, 22, 23, 24, 18, 25};
// g_townCastleDefNames 0x68a2f4 (by alignment + 1) and g_townBuildingSpriteNames 0x67f578.
const char* const kCastleBackgrounds[10] = {"TPCasNeu.pcx", "TPCasCas.pcx", "TPCasRam.pcx", "TPCasTow.pcx",
                                            "TPCasInf.pcx", "TPCasNec.pcx", "TPCasDun.pcx", "TPCasStr.pcx",
                                            "TPCasFor.pcx", "TPCasEle.pcx"};
const char* const kBuildingPictures[9] = {"HALLCSTL.def", "HALLRAMP.def", "HALLtowr.def", "HALLINFR.def", "HALLNECR.def",
                                          "HALLDUNG.def", "HALLSTRN.def", "HALLFORT.def", "HALLelem.def"};

// The x of a row's column (k: 0..7, the left and right columns) and the centred seventh row without the portal.
struct Column {
    int left, right, centred;
    int X(int k, bool use8) const { return !use8 && k == 6 ? centred : (k % 2 ? right : left); }
};
int RowY(int k, int y0) { return y0 + 133 * (k / 2); }

const game::CreatureInfo* Creature(const ScreenWorld& w, int type) {
    const auto& c = *w.heroTables->creatures;
    return type >= 0 && size_t(type) < c.size() ? &c[size_t(type)] : nullptr;
}

std::string Fmt(const char* f, const char* a = nullptr, int n = 0) {
    char buf[512];
    if (a)
        std::snprintf(buf, sizeof buf, f, a, n);
    else
        std::snprintf(buf, sizeof buf, f ? f : "", n);
    return buf;
}

// akCreatureTypeTraits[type] read unchecked (game::CreatureInfoAt: the table, or for a type outside it the exe's data
// there - the Dungeon portal's hacked type 555, UI round 21). nullopt: unknown memory.
std::optional<game::CreatureInfo> CreatureAt(const ScreenWorld& w, int type) {
    return game::CreatureInfoAt(*w.heroTables, type);
}

// game::getAlignment: on an RoE map the four base elementals (112..115) have no town; else the row's town (unchecked).
// nullopt: unknown memory.
std::optional<int> Alignment(const ScreenWorld& w, int creature) {
    if (w.game->mapKind == 0 && creature >= 112 && creature <= 115) return -1;
    const std::optional<game::CreatureInfo> c = CreatureAt(w, creature);
    if (!c) return std::nullopt;
    return c->town;
}

adv::GrowthWorld GrowthOf(const ScreenWorld& w) {
    adv::GrowthWorld g;
    g.creatures = w.heroTables->creatures;
    g.townConstants = w.townConstants;
    g.tables = w.heroTables;
    g.game = model::GameOf(*w.game);
    g.body = &w.game->map.map.body;
    return g;
}

void SetText(ScreenWorld& w, Window& win, int id, const std::string& text) {
    w.G(text);
    Message msg;
    msg.id = kMsgWidget;
    msg.codeX = kCmdSetText;
    msg.codeY = id;
    msg.text = text.c_str();
    win.BroadcastMessage(msg);
}
}  // namespace

// TCastleWindow::TCastleWindow GOG 0x5d86f0
CastleWindow::CastleWindow(ScreenWorld& w, TownManagerState& t, const town::RecruitWorld& recruitWorld)
    : AdvPopup(w, 0, 0, 800, 600, 0), town(t), rw(recruitWorld) {
    mouseOutside = true;
    Ui& u = *w.ui;
    game::TownState& tw = w.Town();
    const game::GameTexts& tx = w.db->texts;
    if (tw.type == kDungeon && game::IsBuildingBuilt(tw, kPortal, false) && tw.portalCreature == -1) {
        if (!rw.rng || !adv::SetSummoningGenerator(tw, w.game->map.map.objects.dwellings, *w.heroTables->creatures, *rw.rng))
            w.Refuse(__LINE__);
    }
    use8 = tw.type == kDungeon && game::IsBuildingBuilt(tw, kPortal, false) && tw.portalCreature != -1;
    Own(std::make_unique<BitmapBorder>(u, 0, 0, 800, 600, 0, use8 ? u.HdPicture("TPCastl8.pcx", "hd_tpca8.pcx") : u.HdPicture("TPCastl7.pcx", "hd_tpca7.pcx"), kPictureBorder));
    if (game::IsBuildingBuilt(tw, kFort, false))
        castleType = kFort;
    else if (game::IsBuildingBuilt(tw, kCitadel, false))
        castleType = kCitadel;
    else
        castleType = kCastle;
    Own(std::make_unique<TextWidget>(u, 0, 0, 800, 30, BuildingName(tx, tw.type, castleType), "bigfont.fnt", 1, 0, 1, 0, kTextKind));
    const int rows = use8 ? kPortalRow + 1 : kPortalRow;
    auto bitmaps = [&](Column c, int y0, int wd, int h, const char* first, const char* eighth) {
        for (int k = 0; k < rows; ++k)
            Own(std::make_unique<BitmapBorder>(u, c.X(k, use8), RowY(k, y0), wd, h, -1, k == kPortalRow ? eighth : first, kPictureBorder));
    };
    auto texts = [&](Column c, int y0, int wd, int h, int id0, uint32_t justify, const char* text, const char* eighth) {
        for (int k = 0; k < rows; ++k)
            Own(std::make_unique<TextWidget>(u, c.X(k, use8), RowY(k, y0), wd, h, k == kPortalRow ? eighth : text, "smalfont.fnt",
                                             1, id0 + k, justify, 0, kTextKind));
    };
    bitmaps({271, 665, 467}, 25, 23, 121, "TPCaInfo.pcx", "TPCaInfo.pcx");
    const char* background = kCastleBackgrounds[tw.type + 1];
    const char* portalBackground = "";
    if (use8) {
        // g_townCastleDefNames[getAlignment(type) + 1] unchecked (GOG 0x5d8f41..0x5d8f56): a town past -1..8 reads the
        // pointers after the table (the original faults there for rows 151..181 and -2..-8: uitest18). Not reproduced.
        const std::optional<int> town = Alignment(w, tw.portalCreature);
        if (!town || *town < -1 || *town > kLastTownType)
            w.Refuse(__LINE__);
        else
            portalBackground = kCastleBackgrounds[*town + 1];
    }
    bitmaps({169, 563, 365}, 26, 100, 120, background, portalBackground);
    texts({14, 408, 210}, 115, 150, 20, kName0, 1, nullptr, BuildingName(tx, kDungeon, kPortal));
    texts({14, 408, 210}, 133, 150, 20, kAvailable0, 1, nullptr, nullptr);
    const Column icons{14, 408, 210};
    for (int k = 0; k < rows; ++k)
        Own(std::make_unique<IconWidget>(u, icons.X(k, use8), RowY(k, 43), 150, 70, kIcon0 + k, kBuildingPictures[tw.type],
                                         k == kPortalRow ? kPortal : 0, 0, false, 0, 0x10));
    const Column sprite{169, 563, 365};
    for (int k = 0; k < rows; ++k) {
        const int type = k == kPortalRow ? tw.portalCreature : game::kTownCreatures[tw.type][town.currentDwelling[size_t(k)]];
        // The row's DEF name unchecked (a portal type outside 0..150: the exe's data there, CreatureAt).
        const std::optional<game::CreatureInfo> c = CreatureAt(w, type);
        if (!c || c->defName.empty()) {
            w.Refuse(__LINE__);
            continue;
        }
        sprites[size_t(k)] = new IconWidget(u, sprite.X(k, use8), RowY(k, 26), 99, 119, -1, c->defName.c_str(), 0, 2,
                                            false, 0, IconWidget::kCreature);
        // iconWidget::draw's creature style centres on the DEF's sequence 2 (cs_wait), frame 0, unchecked (GOG
        // 0x4eab9b): the portal's type 555 names crcombat.DEF, a cursor DEF with one sequence, and the original
        // faults drawing the window (after setupWell; Diff_TownCastle's uitest21 probe). Not reproduced.
        if (!sprites[size_t(k)]->sprite || !SpriteFrame(*sprites[size_t(k)]->sprite, 2, 0)) {
            w.Refuse(__LINE__);
            delete sprites[size_t(k)];
            sprites[size_t(k)] = nullptr;
        }
    }
    if (use8 && sprites[kPortalRow]) Own(std::unique_ptr<IconWidget>(sprites[kPortalRow]));
    for (int k = 0; k < game::kDwellingLevelCount; ++k)
        if (sprites[size_t(k)]) Own(std::unique_ptr<IconWidget>(sprites[size_t(k)]));
    texts({14, 408, 210}, 24, 150, 20, kCreatureName0, 1, nullptr, nullptr);
    const Column frames{10, 404, 206};
    for (int k = 0; k < rows; ++k)
        Own(std::make_unique<Border>(u, frames.X(k, use8), RowY(k, 22), 386, 126, kRow0 + k, 1));
    const Column values{300, 694, 496};
    texts(values, 26, 91, 30, kAttack0, 2, nullptr, nullptr);
    texts(values, 46, 91, 30, kDefense0, 2, nullptr, nullptr);
    texts(values, 67, 91, 30, kDamage0, 2, nullptr, nullptr);
    texts(values, 87, 91, 30, kHealth0, 2, nullptr, nullptr);
    texts(values, 108, 91, 30, kSpeed0, 2, nullptr, nullptr);
    texts(values, 128, 91, 30, kGrowth0, 2, nullptr, "0");
    static const int kLabelY[6] = {26, 46, 67, 87, 108, 128};
    static const int kLabelText[6] = {kTextAttack, kTextDefense, kTextDamage, kTextHealth, kTextSpeed, kTextGrowth};
    for (int l = 0; l < 6; ++l) {
        const char* label = w.General(kLabelText[l]);
        // Inlined here: TTextResource::GetText GOG 0x5cc8d0 (General)
        texts(values, kLabelY[l], 91, 30, kLabel0 + 8 * l, 0, label, label);
    }
    // HD's status line under its resource bar (HD_SOD 0x010452e7..0x010453b0).
    const int statusY = u.HdScreens() ? HdStatusLine::kY : 555;
    Own(std::make_unique<BitmapBorder>(u, 3, statusY, 741, 18, kStatusBorder, u.HdPicture("TStatBar.pcx", "hd_tstat.pcx"),
                                       kPictureBorder));
    Own(std::make_unique<TextWidget>(u, 3, statusY, 741, 18, nullptr, "smalfont.fnt", 1, kStatusText, 1, 0, kTextKind));
    Button* exit = Own(std::make_unique<Button>(u, 748, 556, 48, 40, kExit, "TPMage1.def", 0, 1, true, 28, kButtonStyle));
    exit->SetHotkey(1);
    for (Widget* wd : widgets) AddWidget(wd, -1);
}

void CastleWindow::SetRolloverText(const Message& msg) {
    const int code = msg.codeY;
    const game::GameTexts& tx = world.db->texts;
    std::string text;
    if (code > kLabel0 - 1 && code < kDamage0) {
        text = TextLine(tx, game::TextFileId::CastleInfo, (code - kLabel0) / 8);
    } else if (code >= kRow0 && code <= kRow0 + 6) {
        const game::TownState& t = world.Town();
        const int dwelling = town.currentDwelling[size_t(code - kRow0)];
        if (game::IsBuildingBuilt(t, kDwelling0 + dwelling, true))
            text = std::string(world.General(kTextRecruit)) + " " +
                   ArmyName(world, game::kTownCreatures[t.type][dwelling], 2);
    } else if (code <= kResourceBorder0 + 6) {
        if (code >= kResourceBorder0)
            text = HelpText(tx, kHelpAdventureWindow, kResourceHelp[code - kResourceBorder0], false);
        else if (code >= kResourceText0 && code <= kResourceText0 + 7)
            text = HelpText(tx, kHelpAdventureWindow, kResourceHelp[code - kResourceText0], false);
    } else if (code == kExit) {
        text = Fmt(TextLine(tx, game::TextFileId::CastleInfo, 6), BuildingName(tx, world.Town().type, castleType));
    }
    SetText(world, *this, kStatusText, text);
    DrawWindow(false, kStatusBorder, kStatusText);
    ui.wm->UpdateScreen(10, ui.HdScreens() ? HdStatusLine::kY : 0x22c, 0x2d6, 0x13);
}

void CastleWindow::Recruit(int row) {
    // host: RunTownRecruit — executive::doDialog GOG 0x4b0a10 (recruitUnit's loop: RunTownRecruit's ExecutiveDialog)
    const game::TownState& t = world.Town();
    const int dwelling = town.currentDwelling[size_t(row)];
    if (!game::IsBuildingBuilt(t, kDwelling0 + dwelling, true)) return;
    const ScreenWorld::OwnRefusals own(world);
    RunTownRecruit(world, rw, world.townToView, dwelling, 1);
    if (world.refused) return;
    bank->Update(true, true);
    SetText(world, *this, kAvailable0 + row,
            Fmt("%s %d", world.General(kTextAvailable), world.Town().recruits[dwelling]));
}

int CastleWindow::WindowHandler(Message& msg) {
    // host: RunRecruit — executive::doDialog GOG 0x4b0a10 (the portal's recruitUnit loop: RunRecruit's ExecutiveDialog)
    const int result = AdvPopup::WindowHandler(msg);
    if (result) return result;
    if (msg.id == kMsgWidget) {
        if (msg.codeX == kEvSelect || msg.codeX == kEvRightSelect) {
            const int code = msg.codeY;
            int row = -1;
            if (code >= kRow0 && code < kRow0 + 8) row = code - kRow0;
            for (int l = 0; l < 6; ++l)
                if (code >= kLabel0 + 8 * l && code < kLabel0 + 8 * l + 8) row = code - kLabel0 - 8 * l;
            if (row >= 0 && row < game::kDwellingLevelCount) {
                Recruit(row);
            } else if (row == kPortalRow) {
                const ScreenWorld::OwnRefusals own(world);
                bool none = false;
                // Inlined here: recruitUnit::recruitUnit GOG 0x551350 (the portal's unit: PortalRecruit's fields, g_timers[0] below)
                std::optional<town::RecruitUnit> unit = town::PortalRecruit(rw, world.townToView, none);
                if (!unit) {
                    world.Refuse(__LINE__);
                    return 1;
                }
                world.ui->timers[0] = world.ui->Time() + 100;  // the recruitUnit constructor's
                RunRecruit(world, *unit, rw);
                if (world.refused) return 1;
                bank->Update(true, true);
                SetText(world, *this, 0x28,
                        Fmt("%s %d", world.General(kTextAvailable), world.Town().portalCount));
            } else if ((code >= kResourceText0 && code < kResourceText0 + 8) ||
                       (code >= kResourceBorder0 && code < kResourceBorder0 + 7)) {
                const int k = code >= kResourceBorder0 ? code - kResourceBorder0 : code - kResourceText0;
                NormalDialogArgs a;
                a.text = HelpText(world.db->texts, kHelpAdventureWindow, kResourceHelp[k], true);
                a.type = msg.codeX == kEvRightSelect ? 4 : 1;
                world.G(a.text);
                world.host->NormalDialog(a);
            }
        }
    } else if (msg.id == kMsgMouseMove) {
        ui.wm->ConvertToHover(msg);
        if (msg.codeY != town.lastHover || msg.qualifier != town.lastQualifier) {
            town.lastHover = msg.codeY;
            town.lastQualifier = msg.qualifier;
            SetRolloverText(msg);
        }
        return 1;
    }
    const long elapsed = static_cast<long>(ui.Time() - ui.timers[0]);
    if (elapsed >= 0) {
        ui.timers[0] += uint32_t(elapsed > 100 ? elapsed : 100);
        for (int k = 0; k < game::kDwellingLevelCount; ++k)
            if (sprites[size_t(k)]) sprites[size_t(k)]->NextRandomFrame(*ui.rng);
        if (use8 && sprites[kPortalRow]) sprites[kPortalRow]->NextRandomFrame(*ui.rng);
        DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    }
    return 1;
}

void SetupWell(ScreenWorld& world, TownManagerState& town, CastleWindow& w) {
    const game::TownState& t = world.Town();
    const game::GameTexts& tx = world.db->texts;
    world.castleOpen = 1;
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (world.localPlayer, host-supplied).
    w.BroadcastMessage(kMsgWidget, kCmdSetPlayerColors, 0, world.localPlayer);
    for (int i = 0; i < game::kDwellingLevelCount; ++i) {
        town.currentDwelling[size_t(i)] = uint8_t(game::IsBuildingBuilt(t, kDwelling0 + kDwellingUpgradeStep + i, true) ? i + kDwellingUpgradeStep : i);
        w.BroadcastMessage(kMsgWidget, kCmdSetIconFrame, i + 1, kDwelling0 + town.currentDwelling[size_t(i)]);
    }
    auto built = [&](int i) { return (t.builtIncluded & game::BuildingBit(kDwelling0 + town.currentDwelling[size_t(i)])) != 0; };
    auto plural = [&](int type) {
        const game::CreatureInfo* c = Creature(world, type);
        return c ? c->namePlural : std::string();
    };
    for (int i = 0; i < game::kDwellingLevelCount; ++i) {
        const int d = town.currentDwelling[size_t(i)];
        SetText(world, w, CastleWindow::kName0 + i, Fmt(BuildingName(tx, t.type, kDwelling0 + d)));
        if (built(i))
            SetText(world, w, CastleWindow::kAvailable0 + i, Fmt("%s %d", world.General(kTextAvailable), t.recruits[d]));
        SetText(world, w, CastleWindow::kCreatureName0 + i, plural(game::kTownCreatures[t.type][d]));
    }
    if (w.use8) {
        SetText(world, w, 0x28, Fmt("%s %d", world.General(kTextAvailable), t.portalCount));
        SetText(world, w, 0x20, plural(t.portalCreature));
    }
    auto stats = [&](int row, int type) {
        // TCreatureTypeTraits monInfo = akCreatureTypeTraits[type] unchecked (the portal's row: CreatureAt).
        const std::optional<game::CreatureInfo> c = CreatureAt(world, type);
        if (!c) {
            world.Refuse(__LINE__);
            return;
        }
        SetText(world, w, CastleWindow::kAttack0 + row, std::to_string(c->attack));
        SetText(world, w, CastleWindow::kDefense0 + row, std::to_string(c->defence));
        std::string damage = std::to_string(c->damageLow);
        if (c->damageLow != c->damageHigh) damage += "-" + std::to_string(c->damageHigh);
        SetText(world, w, CastleWindow::kDamage0 + row, damage);
        SetText(world, w, CastleWindow::kHealth0 + row, std::to_string(c->hitPoints));
        SetText(world, w, CastleWindow::kSpeed0 + row, std::to_string(c->speed));
    };
    const adv::GrowthWorld gw = GrowthOf(world);
    for (int i = 0; i < game::kDwellingLevelCount; ++i) {
        const int d = town.currentDwelling[size_t(i)];
        stats(i, game::kTownCreatures[t.type][d]);
        if (built(i)) {
            const std::optional<int16_t> growth = adv::GrowthRate(t, d, gw);
            if (!growth) {
                world.Refuse(__LINE__);
                continue;
            }
            SetText(world, w, CastleWindow::kGrowth0 + i, std::to_string(*growth));
        }
    }
    if (w.use8) stats(kPortalRow, t.portalCreature);
}

void RunCastle(ScreenWorld& world, TownManagerState& town, const town::RecruitWorld& rw) {
    const ScreenWorld::OwnRefusals own(world);
    CastleWindow window(world, town, rw);
    SetupWell(world, town, window);
    ResourceDisplay bank(world, &window, true, ResourceDisplay::HdBar::kTown);
    window.bank = &bank;
    bank.Update(true, false);
    window.DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
    world.ui->timers[0] = world.ui->Time() + 100;
    if (world.refused) return;
    window.DoModal(false);
}

Window::Whose CastleWindow::OriginalPlace(int& px, int& py) const {
    return ResourceDisplay::PlacesOf(ui, true, ResourceDisplay::HdBar::kTown).ToOriginal(px, py);
}
void CastleWindow::PlaceHere(int& px, int& py) const { ResourceDisplay::PlacesOf(ui, true, ResourceDisplay::HdBar::kTown).ToHere(px, py); }

}  // namespace h3::ui::screens
