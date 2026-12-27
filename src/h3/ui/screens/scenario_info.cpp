#include "h3/ui/screens/scenario_info.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <string>

#include "h3/game/town_data.h"
#include "h3/mod/options.h"
#include "h3/ui/menu/lobby_popups.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/sprite.h"

namespace h3::ui::screens {

namespace {

namespace setup = menu::setup;
namespace hdr = menu::hdr;

// genrltxt.txt lines.
constexpr int kTextRating = 219, kTextAllies = 391, kTextEnemies = 392, kTextPlayerDifficulty = 493,
              kTextMapDifficulty = 495, kTextName = 496, kTextDescription = 497, kTextVictory = 498, kTextLoss = 499,
              kTextNameHandicap = 518, kTextStartingTown = 519, kTextStartingHero = 520, kTextStartingBonus = 521,
              kTextTurnDuration = 522, kTextRandomHero = 523, kTextNoHero = 524, kTextScenarioInformation = 662;
// The popups' lines (as the lobby's).
constexpr int kTextStartingHeroCaption = 78, kTextHeroSpecialtyCaption = 79, kTextAssociatedCreatures = 80,
              kTextTownAlignmentCaption = 81, kTextArtifactBonus = 84, kTextGoldBonus = 85, kTextResourceBonus = 86,
              kTextRandomBonus = 87, kTextStartingGoldRange = 88, kTextResourceBonusDefaultCaption = 90,
              kTextStartingArtifactDescription = 91, kTextStartingGoldDescription = 93,
              kTextResourceBonusDefaultDescription = 94, kTextStartingRandomBonusDescription = 95,
              kTextTeamNumberFormat = 657, kTextTeamAlignmentsCaption = 658;
// Arraytxt.txt blocks (texts.h kArrayTextBlocks).
constexpr int kArrayHumanCpu = 16, kArrayAgr = 18, kArrayTownTypes = 19;
constexpr int kHelpSingleSelection = 2;  // Help.txt's "Single Scenario Selection" (g_singleSelectionHelp, 245 rows)
// g_difficultyRatingPercent.
constexpr int kDifficultyRating[5] = {80, 100, 130, 160, 200};

// g_difficultyRatingPercent[d] as the original reads it (d: the setup's signed difficulty byte, unchecked, QR-F-10).
// Past the five entries lie static .data no code writes, the same in the ENG, RUS and GOG files: d = 6..10 are the
// file-dialog spec pointers (their addresses print as ints), d = 13..127 the string literals after them ("*.tgm" ...
// "scsmbut.def"); read from the exe file there. d = 5 (g_lastDiff), 11 and 12 (the hover ids) and d < 0 (the file
// name buffers) are run-time memory: nullopt.
std::optional<int32_t> DifficultyRatingAt(const ScreenWorld& w, int d) {
    if (d >= 0 && d <= 4) return kDifficultyRating[d];
    constexpr int kSpecsFirst = 6, kSpecsLast = 10, kLiteralsFirst = 13;
    const bool fixed = (d >= kSpecsFirst && d <= kSpecsLast) || d >= kLiteralsFirst;
    const game::HeroTables& t = *w.heroTables;
    if (!fixed || !t.exe || t.difficultyRating == 0) return std::nullopt;
    const uint8_t* p = t.exe->At(t.difficultyRating + 4 * uint32_t(d), 4);
    if (!p) return std::nullopt;
    int32_t v;
    std::memcpy(&v, p, 4);
    return v;
}
// font::TColor and the justifications.
constexpr int kPrimary = 1, kPrimaryHighlight = 2, kWhite = 4, kHeadingHighlight = 8;
constexpr uint32_t kCenter = 1, kRight = 2, kVCenter = 4;

// getResourceBonusCaption GOG 0x576e00 / getResourceBonusDescription GOG 0x576e80 (inlined copies of the lobby's):
// Rampart, Tower, Inferno and Conflux, Dungeon have their own lines.
int ResourceBonusLine(int townType, bool description) {
    switch (townType) {
    case 1: return description ? 689 : 693;
    case 2: return description ? 690 : 694;
    case 3:
    case 8: return description ? 691 : 695;
    case 5: return description ? 692 : 696;
    default: return description ? kTextResourceBonusDefaultDescription : kTextResourceBonusDefaultCaption;
    }
}

void DrawString(Ui& ui, res::Font* f, const char* s, int x, int y, int w, int h, int color, uint32_t align) {
    if (!f) return;
    f->SetSignedIndex(ui.signedFontIndex);
    Bitmap16& screen = ui.Screen();
    const res::TextSurface surface = screen.Text();
    bool hung = false, notReproduced = false;
    f->DrawBoundedString(s ? s : "", surface, x, y, w, h, color, align, -1, &hung, &notReproduced);
    if (hung || notReproduced) ++ui.textNotReproduced;
}
// CSprite::Draw(0, frame, 0, 0, width, height, screen, x, y, 0, 1).
void DrawSprite(Ui& ui, res::Def* d, int frame, int x, int y) {
    if (!d) return;
    SpriteDraw(*d, ui.blend, 0, frame, 0, 0, int(d->width), int(d->height), ui.Screen(), x, y, false, true);
}
// Bitmap816::Draw GOG 0x44fdb0 (0, 0, width, height, screen, x, y, tblit).
void DrawBitmap(Ui& ui, const res::Pcx8Resource* b, int x, int y, bool tblit) {
    if (b) DrawPcx8(b->pcx, 0, 0, b->pcx.width, b->pcx.height, ui.Screen(), x, y, tblit);
}
int32_t SetupI32(const menu::SetupOptions& s, size_t off) { return menu::SetupI32(s, off); }
int8_t SetupI8(const menu::SetupOptions& s, size_t off) { return int8_t(s[off]); }
void Hide(Widget* w) { w->SendMessage(kCmdClearStatus, kStActive | kStDrawn); }
void Show(Widget* w) { w->SendMessage(kCmdSetStatus, kStActive | kStDrawn); }

}  // namespace

// ---- CScenarioPlayerInfoWidget ----

// The constructor (inlined; widget::widget GOG 0x5fe410 leaves the rectangle unset: -1 here).
ScenarioPlayerRow::ScenarioPlayerRow(Ui& u, ScenarioInfoDlg& d, int id0) : Widget(u, -1, -1, -1, -1, id0, -1), dlg(d) {}

// CScenarioPlayerInfoWidget::~CScenarioPlayerInfoWidget GOG 0x569770: the portrait released.
ScenarioPlayerRow::~ScenarioPlayerRow() { ui.Dispose(heroPortrait); }

// CScenarioPlayerInfoWidget::draw GOG 0x5693a0: the panel and flag, the name (g_smallFont) and the player type, the
// handicap in a multiplayer game, the town, the hero's portrait and name ("no hero"), the bonus and its text (the
// random bonus shows "random hero", as the original's).
void ScenarioPlayerRow::Draw() const {
    // Inlined here: game::isMultiplayer GOG 0x4cec90 (dlg.data.multiplayer)
    const int wx = parent->x, wy = parent->y + position * 50;
    const game::GameTexts& tx = dlg.world.db->texts;
    DrawBitmap(ui, dlg.panels[size_t(player)], wx + 54, wy + 122, true);
    DrawBitmap(ui, dlg.flags[size_t(player)], wx + 11, wy + 124, true);
    DrawString(ui, dlg.smallFont, playerName.c_str(), wx + 59, wy + 124, 97, 17, kPrimary, kCenter);
    DrawString(ui, dlg.tinyFont, playerTypeText, wx + 59, wy + 145, 46, 24, kWhite, kCenter | kVCenter);
    if (dlg.data.multiplayer)
        DrawString(ui, dlg.tinyFont, handicapText, wx + 107, wy + 145, 50, 24, kWhite, kCenter | kVCenter);
    if (townType < -1 || townType > 8) dlg.world.Refuse(__LINE__);  // g_townTypeNames and the sprite's frames
    DrawSprite(ui, dlg.townPix, townType * 2 + 2, wx + 173, wy + 124);
    DrawString(ui, dlg.tinyFont, ArrayText(tx, kArrayTownTypes, townType + 1), wx + 161, wy + 156, 71, 16, kWhite,
               kCenter | kVCenter);
    DrawBitmap(ui, heroPortrait, wx + 249, wy + 124, false);
    if (startingHero >= 0)
        DrawString(ui, dlg.tinyFont, game::HeroNameText(dlg.world.game->heroes[size_t(startingHero)]).c_str(), wx + 237, wy + 156, 71, 16, kWhite,
                   kCenter | kVCenter);
    else
        DrawString(ui, dlg.tinyFont, dlg.world.General(kTextNoHero), wx + 237, wy + 156, 71, 16, kWhite,
                   kCenter | kVCenter);
    int frame = 10;
    switch (startingBonus) {
    case 0: frame = 9; break;
    case 1: frame = 8; break;
    case 2: frame = townType == 8 ? 3 : townType; break;
    default: break;
    }
    if (frame < 0) dlg.world.Refuse(__LINE__);  // a resource bonus of a random town: CSprite::Draw past the frames
    DrawSprite(ui, dlg.bonusSprite, frame, wx + 325, wy + 124);
    if (startingBonus == 3) {
        DrawString(ui, dlg.tinyFont, dlg.world.General(kTextRandomHero), wx + 313, wy + 156, 71, 16, kWhite,
                   kCenter | kVCenter);
    } else {
        if (startingBonus < 0 || startingBonus > 2) dlg.world.Refuse(__LINE__);  // g_agrText past its 3 lines
        DrawString(ui, dlg.tinyFont, ArrayText(tx, kArrayAgr, startingBonus), wx + 313, wy + 156, 71, 16, kWhite,
                   kCenter | kVCenter);
    }
}

// ---- CScenarioInfoDlg ----

namespace {
// HD.UI.HiRezCore (HD.SoD's patches ENG 0x567562, 0x567626..0x567639; its hook 0x567576 -> HD_SOD 0x01013b50 leaves
// the place as it is): the type gets the game's shadow (2 -> 0x12) and the right half's GSelPop1.pcx becomes
// hd_gselp.pcx over the whole dialog (763 x 585 at 0, 0; the left part transparent). At every size.
constexpr const char* kHdPicture = "hd_gselp.pcx";
constexpr int kInfoWidth = 763, kInfoHeight = 585, kPictureId = 100;
bool HdLook(Ui& ui) { return ui.HdPictureAnySize("GSelPop1.pcx", kHdPicture) == std::string(kHdPicture); }
}  // namespace

ScenarioInfoDlg::ScenarioInfoDlg(ScreenWorld& w, const ScenarioInfoData& d)
    : AdvPopup(w, (800 - 763) / 2, (600 - 585) / 2, 763, 585, HdLook(*w.ui) ? kWinSaveBackground | kWinShadowed : 2),
      data(d) {
    // The condition texts are the opener's (Game::ScenarioInfo, src/app/adventure.cpp: game::VictoryConditionText and
    // LossConditionText into data.victoryText / lossText; they read only the game, which nothing changes in between):
    // not ported here: game::getVictoryConditionText GOG 0x5139e0 (the opener calls it).
    // not ported here: game::getLossConditionText GOG 0x513800 (the opener calls it).
    Ui& u = ui;
    const map::MapHeader& h = *data.header;
    const menu::SetupOptions& s = *data.setup;
    const game::GameTexts& tx = w.db->texts;
    auto colon = [&](int line) {
        char buffer[4096];
        std::snprintf(buffer, sizeof buffer, "%s:", w.General(line));
        return w.G(buffer);
    };
    if (HdLook(u)) {
        mod::NoteChange("HD.UI.HiRezCore: the scenario information");
        Own(std::make_unique<BitmapBorder>(u, 0, 0, kInfoWidth, kInfoHeight, kPictureId, kHdPicture, kPictureBorder));
    } else {
        Own(std::make_unique<BitmapBorder>(u, 393, 0, 370, 585, 100, "GSelPop1.pcx", kPictureBorder));
    }
    Own(std::make_unique<BitmapBorder>(u, 0, 0, 557, 585, 102, "AdvOptBk.pcx", kPictureBorder));
    Own(std::make_unique<TextWidget>(u, 411, 429, 334, 19, colon(kTextPlayerDifficulty).c_str(), "smalfont.fnt",
                                     kPrimaryHighlight, 132, kCenter | kVCenter, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 662, 429, 84, 19, colon(kTextRating).c_str(), "smalfont.fnt", kPrimaryHighlight,
                                     133, kCenter | kVCenter, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 411, 429, 90, 19, w.General(kTextMapDifficulty), "smalfont.fnt",
                                     kPrimaryHighlight, 134, kCenter | kVCenter, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 419, 21, 278, 18, w.General(kTextName), "smalfont.fnt", kPrimaryHighlight, 100,
                                     kVCenter, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 419, 131, 278, 18, w.General(kTextDescription), "smalfont.fnt",
                                     kPrimaryHighlight, 105, kVCenter, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 419, 282, 278, 18, w.General(kTextVictory), "smalfont.fnt", kPrimaryHighlight,
                                     100, kVCenter, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 419, 338, 278, 18, w.General(kTextLoss), "smalfont.fnt", kPrimaryHighlight, 100,
                                     kVCenter, 0, kTextKind));
    IconWidget* mapSizeIcon =
        Own(std::make_unique<IconWidget>(u, 711, 22, 29, 23, 189, "scnrmpsz.def", 0, 0, false, 0, IconWidget::kPlain));
    Own(std::make_unique<TextWidget>(u, 411, 397, 44, 23, colon(kTextAllies).c_str(), "smalfont.fnt", kWhite, 100,
                                     kVCenter | kRight, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 576, 397, 58, 23, colon(kTextEnemies).c_str(), "smalfont.fnt", kWhite, 386,
                                     kVCenter | kRight, 0, kTextKind));
    const bool medium = mod::Current().hd.scenarioSetup;  // HD.TE's patches 0x567b4a, 0x567b57
    Own(std::make_unique<TextWidget>(u, 419, medium ? 46 : 39, 324, 30, h.name.c_str(), medium ? "medfont.fnt" : "bigfont.fnt", kHeadingHighlight, 100, 0, 0,
                                     kTextKind));
    Own(std::make_unique<TextScroller>(u, h.description.c_str(), 419, 149, 319, 115, "smalfont.fnt", kWhite,
                                       Slider::kBlue));
    const int mapDifficulty = int8_t(h.U8(hdr::kDifficulty));
    // g_difficulty[5] lies right before g_handiText[3] and is read unchecked: past its lines the neighbouring texts.
    constexpr int kDifficultyLines = 5;
    const char* difficultyText = menu::HandicapText(tx, mapDifficulty - kDifficultyLines);
    if (!difficultyText) w.Refuse(__LINE__);  // past the text globals
    Own(std::make_unique<TextWidget>(u, 411, 448, 89, 48, difficultyText ? difficultyText : "", "smalfont.fnt", kWhite, 100,
                                     kCenter | kVCenter, 0, kTextKind));
    const std::optional<int32_t> percent = DifficultyRatingAt(w, SetupI8(s, setup::kDifficulty));
    if (!percent) w.Refuse(__LINE__);  // g_difficultyRatingPercent past its end: run-time memory
    char rating[32];
    std::snprintf(rating, sizeof rating, "%d%%", percent.value_or(0));
    Own(std::make_unique<TextWidget>(u, 663, 448, 83, 48, rating, "smalfont.fnt", kWhite, 100, kCenter | kVCenter, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 453, 299, 288, 32, data.victoryText.c_str(), "smalfont.fnt", kWhite, 100,
                                     kVCenter, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 453, 358, 288, 32, data.lossText.c_str(), "smalfont.fnt", kWhite, 100, kVCenter,
                                     0, kTextKind));
    for (int i = 0; i < 8; ++i) {
        Own(std::make_unique<IconWidget>(u, 457 + i * 15, 399, 15, 20, kAllyFirst + i, "itgflags.def", 0, 0, false, 0,
                                         IconWidget::kPlain));
        Own(std::make_unique<IconWidget>(u, 637 + i * 15, 399, 15, 20, kEnemyFirst + i, "itgflags.def", 0, 0, false, 0,
                                         IconWidget::kPlain));
    }
    Own(std::make_unique<menu::HotspotWidget>(u, 453, 396, 310, 25, kTeam));
    Own(std::make_unique<TextWidget>(u, 55, 84, 104, 36, w.General(kTextNameHandicap), "smalfont.fnt", kPrimaryHighlight,
                                     339, kCenter | kVCenter, 0, kTextKind));
    const int townHeaderId = data.videoGameState == 1 || data.videoGameState == 3 ? 342 : 341;
    Own(std::make_unique<TextWidget>(u, 160, 84, 75, 36, w.General(kTextStartingTown), "smalfont.fnt", kPrimaryHighlight,
                                     townHeaderId, kCenter | kVCenter, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 236, 84, 75, 36, w.General(kTextStartingHero), "smalfont.fnt", kPrimaryHighlight,
                                     343, kCenter | kVCenter, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 312, 84, 75, 36, w.General(kTextStartingBonus), "smalfont.fnt",
                                     kPrimaryHighlight, 344, kCenter | kVCenter, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 55, 528, 334, 20, w.General(kTextTurnDuration), "smalfont.fnt",
                                     kPrimaryHighlight, 340, kCenter | kVCenter, 0, kTextKind));
    Own(std::make_unique<Button>(u, 581, 529, 166, 40, kAccept, "scnrback.def", 0, 1, false, 1, kButtonStyle));
    smallFont = u.GetFont("smalfont.fnt");  // g_smallFont, g_tinyFont (loaded at the game's start)
    tinyFont = u.GetFont("tiny.fnt");
    victoryIcon = u.GetSprite("scnrvict.def");
    lossIcon = u.GetSprite("scnrloss.def");
    townPix = u.GetSprite("itpa.def");
    bonusSprite = u.GetSprite("ScnrStar.def");
    const char colorChars[] = "rbygopts";
    for (int i = 0; i < 8; ++i) {
        char name[32];
        std::snprintf(name, sizeof name, "adop%cpnl.pcx", colorChars[i]);
        panels[size_t(i)] = u.GetBitmap816(name);
        std::snprintf(name, sizeof name, "adopflg%c.pcx", colorChars[i]);
        flags[size_t(i)] = u.GetBitmap816(name);
    }
    const int turnDuration = SetupI8(s, setup::kTurnDuration);
    Slider* durationSlider = Own(std::make_unique<Slider>(u, 55, 551, 194, 16, 338, 11, nullptr, Slider::kBlue, 0, false));
    durationSlider->SetState(turnDuration);
    Own(std::make_unique<TextWidget>(u, 55, 18, 334, 59, w.General(kTextScenarioInformation), "bigfont.fnt",
                                     kHeadingHighlight, -1, kCenter | kVCenter, 0, kTextKind));
    // g_turnDurationText[(signed char) turnDuration] (GOG table 0x69fb44, 11 pointers) read unchecked (TH-F13): a save's
    // byte outside 0..10 reads the globals around the table (unknown memory): refused, as the other reads here.
    constexpr int kTurnDurationTexts = 11;
    if (turnDuration < 0 || turnDuration >= kTurnDurationTexts) w.Refuse(__LINE__);
    Own(std::make_unique<TextWidget>(u, 253, 550, 134, 18, TextLine(tx, game::TextFileId::TurnDuration, turnDuration),
                                     "smalfont.fnt", kWhite, -1, kCenter | kVCenter, 0, kTextKind));
    // The seated players' rows (setPlayerInfo inlined): the display row advances only with a row added.
    int rowPosition = 0;
    for (int i = 0; i < 8; ++i) {
        if (SetupI8(s, setup::kPlayerPos + size_t(i)) < 0) continue;
        const size_t slot = hdr::kSlots + hdr::kSlotSize * size_t(i);
        int playerType;
        if (h.U8(slot + hdr::kCanBeHuman))
            playerType = h.U8(slot + hdr::kCanBeComputer) ? 0 : 1;
        else if (h.U8(slot + hdr::kCanBeComputer))
            playerType = 2;
        else
            continue;
        int heroId = SetupI32(s, setup::kStartingHero + 4 * size_t(i));
        if (heroId != -1 && (heroId < 0 || size_t(heroId) >= w.game->heroes.size())) {
            w.Refuse(__LINE__);  // game::getHero past the heroes
            heroId = -1;
        }
        ScenarioPlayerRow* row = Own(std::make_unique<ScenarioPlayerRow>(u, *this, kRowFirst + i));
        row->player = i;
        row->position = rowPosition;
        row->playerName = std::string(w.game->players[size_t(i)].name.data(),
                                      strnlen(w.game->players[size_t(i)].name.data(), w.game->players[size_t(i)].name.size()));
        const int handicap = SetupI8(s, setup::kHandicap + size_t(i));
        const char* handicapText = menu::HandicapText(tx, handicap);  // g_handiText read unchecked: its neighbours
        if (!handicapText) w.Refuse(__LINE__);                        // past the text globals
        row->handicapText = handicapText ? handicapText : "";
        row->playerTypeText = ArrayText(tx, kArrayHumanCpu, playerType);
        row->townType = SetupI32(s, setup::kAlignment + 4 * size_t(i));
        row->startingBonus = SetupI8(s, setup::kStartingBonus + size_t(i));
        row->startingHero = heroId;
        if (heroId >= 0) {
            const int picture = w.game->heroes[size_t(heroId)].picture;
            const char* portrait = game::HeroPortraitName(*w.db, picture, false);
            if (!portrait) w.Refuse(__LINE__);  // akHeroTraits past the table
            else row->heroPortrait = u.GetBitmap816(portrait);
        } else {
            row->heroPortrait = u.GetBitmap816("hpsrand6.pcx");
        }
        const int y = 124 + rowPosition * 50;
        Own(std::make_unique<menu::HotspotWidget>(u, 173, y, 48, 32, kTownFirst + i));
        Own(std::make_unique<menu::HotspotWidget>(u, 249, y, 48, 32, kHeroFirst + i));
        Own(std::make_unique<menu::HotspotWidget>(u, 325, y, 48, 32, kBonusFirst + i));
        ++rowPosition;
    }
    IconWidget* victory =
        Own(std::make_unique<IconWidget>(u, 417, 302, 32, 24, -1, "scnrvict.def", 0, 0, false, 0, IconWidget::kPlain));
    const int vc = int8_t(h.VictoryType()), lc = int8_t(h.LossType());
    victory->SetIconFrame(vc >= 0 ? vc : 11);
    IconWidget* loss =
        Own(std::make_unique<IconWidget>(u, 417, 359, 32, 24, -1, "scnrloss.def", 0, 0, false, 0, IconWidget::kPlain));
    loss->SetIconFrame(lc >= 0 ? lc : 3);
    for (int k = 0; k < 5; ++k) {
        char name[32];
        std::snprintf(name, sizeof name, "gspbut%d.def", 3 + k);
        Own(std::make_unique<Button>(u, 503 + 32 * k, 450, 30, 46, 107 + k, name, 0, 1, false, 0, kButtonStyle));
    }
    AddWidgetsToMessageStream();
    UpdateAllyEnemyFlags();
    int frame;
    switch (h.Size()) {
    case 36: frame = 0; break;
    case 72: frame = 1; break;
    case 108: frame = 2; break;
    case 144: frame = 3; break;
    default: frame = 4; break;
    }
    mapSizeIcon->SetIconFrame(frame);
    SetDifficultyHiLite();
    // setHelpText(g_singleSelectionHelp + 4, 104, 345, 0): the widgets 104..344 get the rows 4..244.
    for (size_t k = 0; k < help_.size() - 4; ++k)
        help_[k] = ui::HelpText{HelpText(tx, kHelpSingleSelection, int(k) + 4, false), HelpText(tx, kHelpSingleSelection, int(k) + 4, true)};
    SetHelpText(help_.data(), 104, 345, false);
    durationSlider->Enable(false);
    heroSpecificAbility = u.GetSprite("un44.def");
}

// CScenarioInfoDlg::~CScenarioInfoDlg GOG 0x569800 (then CAdvPopup::~CAdvPopup GOG 0x41b120, the base's).
ScenarioInfoDlg::~ScenarioInfoDlg() {
    ui.Dispose(victoryIcon);
    ui.Dispose(lossIcon);
    ui.Dispose(townPix);
    ui.Dispose(bonusSprite);
    ui.Dispose(heroSpecificAbility);
    for (int i = 0; i < 8; ++i) {
        ui.Dispose(panels[size_t(i)]);
        ui.Dispose(flags[size_t(i)]);
    }
    ui.Dispose(smallFont);
    ui.Dispose(tinyFont);
}

// setDifficultyHiLite (inlined): the five difficulty buttons disabled, the game's highlighted.
void ScenarioInfoDlg::SetDifficultyHiLite() {
    for (int i = 107; i <= 111; ++i) GetWidget(i)->Enable(false);
    BroadcastMessage(kMsgWidget, kCmdSetStatus, SetupI8(*data.setup, setup::kDifficulty) + 107, kStHighlighted);
}

// CScenarioInfoDlg::updateAllyEnemyFlags GOG 0x5698c0: the seated players' flags, the local player's team first.
void ScenarioInfoDlg::UpdateAllyEnemyFlags() {
    // Inlined here: game::getLocalPlayerGamePos GOG 0x4cea20 (world.localPlayer, host-supplied).
    const int local = world.localPlayer;
    const map::MapHeader& h = *data.header;
    // game::onSameTeam: no negative player; the header's team bytes compared (whatever the number of teams).
    auto sameTeam = [&](int a, int b) {
        if (a < 0 || b < 0) return false;
        if (a > 7 || b > 7) world.Refuse(__LINE__);
        return h.U8(hdr::kTeams + size_t(a)) == h.U8(hdr::kTeams + size_t(b));
    };
    int nextEnemy = kEnemyFirst, nextAlly = kAllyFirst;
    for (int i = 0; i < 8; ++i) {
        Hide(GetWidget(i + kEnemyFirst));
        Hide(GetWidget(i + kAllyFirst));
        if (SetupI8(*data.setup, setup::kPlayerPos + size_t(i)) < 0) continue;
        const int id = sameTeam(i, local) ? nextAlly++ : nextEnemy++;
        Widget* flag = GetWidget(id);
        Show(flag);
        GetWidget(id)->SendMessage(kCmdSetIconFrame, i);
    }
}

// CScenarioInfoDlg::onWidgetDeselect GOG 0x5698a0, then CHeroWindowEx::onWidgetDeselect GOG 0x559140 (the base's).
int ScenarioInfoDlg::OnWidgetDeselect(int id, bool& exitFlag) {
    if (id == kAccept) exitFlag = true;
    return AdvPopup::OnWidgetDeselect(id, exitFlag);
}

// CScenarioInfoDlg::processRightSelect GOG 0x5699c0: the team, town, hero and bonus popups (the lobby's).
bool ScenarioInfoDlg::ProcessRightSelect(int id) {
    const menu::SetupOptions& s = *data.setup;
    const game::GameTexts& tx = world.db->texts;
    auto general = [&](int line) { return world.General(line); };
    if (id == kTeam) {
        const map::MapHeader& h = *data.header;
        auto sameTeam = [&](int a, int b) { return h.U8(hdr::kTeams + size_t(a)) == h.U8(hdr::kTeams + size_t(b)); };
        menu::TeamAlignmentDlg dlg(ui, false, s.data() + setup::kPlayerPos, sameTeam);
        dlg.CreateWin(general(kTextTeamAlignmentsCaption), general(kTextTeamNumberFormat));
        dlg.DoModal(false);
        return true;
    }
    if (id >= kTownFirst && id < kTownFirst + 8) {
        const int townType = SetupI32(s, setup::kAlignment + 4 * size_t(id - kTownFirst));
        if (townType != -1) {
            if (townType < 0 || townType > 8) {  // the town tables read past their ends
                world.Refuse(__LINE__);
                return true;
            }
            const auto& creatures = *world.heroTables->creatures;
            int32_t ids[7];
            const char* names[7];
            for (int slot = 0; slot < 7; ++slot) {
                ids[slot] = game::kTownCreatures[townType][slot];
                names[slot] = size_t(ids[slot]) < creatures.size() ? creatures[size_t(ids[slot])].nameSingular.c_str() : "";
            }
            menu::TownDlg dlg(ui, false);
            if (!dlg.CreateWin(townPix, townType * 2 + 2, ArrayText(tx, kArrayTownTypes, townType + 1),
                               general(kTextTownAlignmentCaption), general(kTextAssociatedCreatures), ids, names)) {
                world.Refuse(__LINE__);
                return true;
            }
            dlg.DoModal(false);
        }
        return true;
    }
    if (id >= kHeroFirst && id < kHeroFirst + 8) {
        const int pos = id - kHeroFirst;
        const int heroId = SetupI32(s, setup::kStartingHero + 4 * size_t(pos));
        if (heroId != -1) {
            auto* row = static_cast<ScenarioPlayerRow*>(GetWidget(pos + kRowFirst));
            if (!row || heroId < 0 || size_t(heroId) >= world.game->heroes.size() || !row->heroPortrait) {
                world.Refuse(__LINE__);  // a row the window did not add, a hero past the table
                return true;
            }
            const game::HeroState& h = world.game->heroes[size_t(heroId)];
            const char* specialty = SpecialtyShortText(world, h);
            if (!specialty) {
                world.Refuse(__LINE__);
                return true;
            }
            const std::string className = HeroClassName(world, h);
            menu::HeroDlg dlg(ui, false);
            if (!dlg.CreateWin(row->heroPortrait, h.name, heroSpecificAbility, heroId, specialty, className.c_str(),
                               general(kTextStartingHeroCaption), general(kTextHeroSpecialtyCaption))) {
                world.Refuse(__LINE__);
                return true;
            }
            dlg.DoModal(false);
        }
        return true;
    }
    if (id >= kBonusFirst && id < kBonusFirst + 8) {
        const int pos = id - kBonusFirst;
        int frame = 9;
        const char *title = "", *bottom = "", *description = "";
        const int alignment = SetupI32(s, setup::kAlignment + 4 * size_t(pos));
        switch (SetupI8(s, setup::kStartingBonus + size_t(pos))) {
        case 0:
            frame = 9;
            title = general(kTextArtifactBonus);
            description = general(kTextStartingArtifactDescription);
            break;
        case 1:
            frame = 8;
            bottom = general(kTextStartingGoldRange);
            title = general(kTextGoldBonus);
            description = general(kTextStartingGoldDescription);
            break;
        case 2:
            frame = alignment != 8 ? alignment : 3;
            title = general(kTextResourceBonus);
            bottom = general(ResourceBonusLine(alignment, false));
            description = general(ResourceBonusLine(alignment, true));
            break;
        case 3:
            frame = 10;
            title = general(kTextRandomBonus);
            description = general(kTextStartingRandomBonusDescription);
            break;
        default: break;
        }
        menu::BonusDlg dlg(ui, false);
        if (!dlg.CreateWin(title, bonusSprite, frame, bottom, description)) {
            world.Refuse(__LINE__);
            return true;
        }
        dlg.DoModal(false);
        return true;
    }
    return AdvPopup::ProcessRightSelect(id);
}

void ShowScenarioInfo(ScreenWorld& world, const ScenarioInfoData& data) {
    ScenarioInfoDlg dlg(world, data);
    dlg.DoModal(false);
}

// game::showScenInfo GOG 0x513740 (see the header).
int32_t ShowScenInfo(bool inCampaign, int32_t& gameCommand, const std::function<int32_t()>& campaignBrief,
                     const std::function<int32_t()>& scenarioInfo) {
    if (inCampaign) {
        const int32_t ret = campaignBrief();  // TCampaignBrief(0, 1), doModal, the return read before the destructor
        if (ret == kScenInfoBriefExit) gameCommand = kScenInfoQuitCommand;
        return ret;
    }
    return scenarioInfo();  // CScenarioInfoDlg, doModal(0), its destructor
}

}  // namespace h3::ui::screens
