#include "h3/ui/menu/lobby.h"
#include "h3/ui/menu/lobby_ids.h"
#include "h3/ui/mods/mods_widgets.h"
#include <cstdio>
#include <cstring>
#include <optional>

#include "h3/combat/ai_order.h"
#include "h3/map/h3m_random.h"
#include "h3/map/h3m_scenario.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_state.h"
#include "h3/save/save_read.h"
#include "h3/game/town_data.h"
#include "h3/ui/menu/lobby_popups.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/hd_backpack.h"
#include "h3/ui/screens/sodsp_options_window.h"
#include "h3/ui/sprite.h"

namespace h3::ui::menu {

namespace {
// genrltxt.txt lines.
constexpr int kTextOverwriteSavePrompt = 494, kTextInsufficientSaveDiskSpace = 709;
constexpr int kTextDefaultPlayerName = 469, kTextScenarioPlayerDifficulty = 493, kTextMapDifficulty = 495,
              kTextScenarioName = 496, kTextScenarioDescription = 497, kTextVictory = 498, kTextLoss = 499,
              kTextHuman = 500, kTextShowScenarios = 501, kTextShowAdvanced = 502, kTextOldMapFormat = 431,
              kTextMapDataInvalid = 505, kTextMapFormatOutdated = 506, kTextMapNotPlayable = 507, kTextEmpty = 508,
              kTextUnnamed = 509, kTextReceivingHeaders = 510, kTextMapSizes = 511, kTextSizeSmall = 512,
              kTextAdvancedOptions = 516, kTextAdvancedHelp = 517, kTextNameHandicap = 518, kTextStartingTown = 519,
              kTextStartingHero = 520, kTextStartingBonus = 521, kTextTurnDuration = 522, kTextRating = 219,
              kTextAllies = 391, kTextEnemies = 392, kTextShowSavedGames = 656, kTextRandomMapName = 741,
              kTextRandomMapSetup = 739, kTextRandomMapHelp = 740, kTextMapSize = 753, kTextHumanOrComputer = 754,
              kTextHumanOrComputerTeams = 755, kTextComputerOnly = 756, kTextComputerOnlyTeams = 757,
              kTextWater = 758, kTextMonsterStrength = 759, kTextRandomMapButton = 760, kTextAutosave = 77,
              kTextLevelUpOr = 5, kTextReadingMapFiles = 503, kTextRandomMapDescription = 742, kTextRandomMapCreated = 749,
              kTextRandomMapCreateError = 750, kTextRandomMapWriteError = 751, kTextRandomMapFailed = 752,
              kTextCreatingMap = 761, kTextNoSavedGames = 686, kTextDeletePrompt = 688;
// Arraytxt.txt blocks (texts.h kArrayTextBlocks): cDifficulty, HandiText, NewLoadSave.
constexpr int kArrayMonthNames = 4, kArrayDifficulty = 10, kArrayHumanCpu = 16, kArrayHandicap = 17, kArrayAgr = 18, kArrayTownTypes = 19,
              kArrayNewLoadSave = 20;
constexpr int kTextNoHero = 524, kTextRandom = 523;
// g_turnDurationMinutes 0x641ae8.
constexpr int kTurnDurationMinutes[10] = {1, 2, 4, 6, 8, 10, 15, 20, 25, 30};
constexpr uint32_t kTurnDurationMinutesVa = 0x641ae8;  // GOG, in .rdata

// updateTurnDuration's g_turnDurationMinutes[index] * 60000 (inlined in beginSavedGame GOG 0x58c290 and beginNewGame
// GOG 0x58c570) with the setup's signed byte unchecked (MC-Q8-4): every index -128..127 reads .rdata within 0x200 bytes
// of the table (constant: read from the exe image; index 10 is the 0 after the table, "no limit"). The product wraps as
// the original's imul. nullopt: no exe image, or an address outside its constant data.
std::optional<uint32_t> TurnDurationMs(const res::ExeImage* exe, int index) {
    if (index >= 0 && index < 10) return uint32_t(kTurnDurationMinutes[index] * 60000);
    if (index == 10) return 0u;
    if (!exe) return std::nullopt;
    const uint8_t* p = exe->AtConstant(kTurnDurationMinutesVa + uint32_t(index) * uint32_t(sizeof(int32_t)), 4);
    if (!p) return std::nullopt;
    uint32_t minutes;
    std::memcpy(&minutes, p, 4);
    return minutes * 60000u;
}
// TColor.
constexpr int kPrimary = 1, kPrimaryHighlight = 2, kWhite = 4, kWhiteHighlight = 5, kHeadingHighlight = 8;
constexpr uint32_t kCenter = 1, kRight = 2, kVCenter = 4, kMiddle = kCenter | kVCenter;

// ---- The window's places (inside the 800 x 600 window) ----
struct Area {
    int x, y, w, h;
};
constexpr int kPanelY = 6, kPanelH = 585, kPlainId = 100;
constexpr int kOptionsPanelId = 102, kRandomPanelId = 103;
constexpr Area kOptionsPanel = {3, kPanelY, 557, kPanelH};
// The right half: the map's information.
constexpr Area kMapName = {422, 45, 324, 30}, kMapNameHd = {422, 52, 324, 30}, kFileTime = {422, 27, 278, 18};
constexpr Area kMapDifficulty = {414, 454, 89, 48}, kRatingValue = {666, 454, 83, 48};
constexpr Area kVictoryText = {456, 305, 288, 32}, kLossText = {456, 364, 288, 32}, kReceivingText = {433, 46, 210, 23};
constexpr int kConditionIconX = 420, kVictoryIconY = 308, kLossIconY = 365;
constexpr int kVictoryNormalIcon = 11, kLossNormalIcon = 3;  // the frames of "the standard conditions"
constexpr int VictoryFrame(int type) { return type >= 0 && type <= kVictoryNormalIcon ? type : kVictoryNormalIcon; }
constexpr int kLastDifficulty = 4;
constexpr Area kPlayerDifficulty = {414, 435, 334, 19};
constexpr int kPlayerDifficultyId = 132, kRusPlayerDifficultyX = 419;
constexpr Area kAllies = {414, 403, 44, 23}, kRusAllies = {420, 403, 60, 23};
constexpr int kAllyFlagX = 460, kRusAllyFlagX = 483, kEnemyFlagX = 640, kFlagY = 405, kFlagW = 15, kFlagH = 20;
constexpr Area kTeams = {456, 402, 290, 25};  // the allies' and enemies' flags
constexpr int kTeamsHotspotW = 310;
// The strip kept under the flags. The Russian exe moved the label and left the strip at 456 (0x585433), which cuts the
// label's end off at every redraw of the flags; ours begins after the label.
constexpr int kRusTeamsX = kRusAllies.x + kRusAllies.w;
int TeamsX() { return mod::Current().russianPlaces ? kRusTeamsX : kTeams.x; }
int TeamsW() { return kTeams.x + kTeams.w - TeamsX(); }
// The list of maps.
constexpr Area kMapSizesText = {25, 52, 132, 32}, kReadingFiles = {123, 122, 184, 25};
constexpr int kRowPlayersX = 26, kRowSizeX = 59, kRowSmallW = 30, kRowVersionX = 91, kRowNameX = 125, kRowNameW = 184,
              kRowVictoryX = 309, kRowLossX = 342, kRowTextH = 25;
// The starting options and the random map's page.
constexpr Area kPageTitle = {58, 24, 334, 25}, kPageHelp = {58, 48, 334, 34}, kDurationText = {256, 556, 134, 18};
constexpr int kSeatRowH = 50, kSeatPanelX = 57, kSeatPanelY = 128, kSeatPictureY = 130;
constexpr int kTownPictureX = 176, kHeroPictureX = 252, kBonusPictureX = 328;
constexpr Area kTownText = {164, 162, 71, 16}, kHeroText = {240, 162, 71, 16}, kBonusText = {316, 162, 71, 16};
constexpr int kSeatFlagX = 14, kSeatFlagW = 42, kSeatFlagAbove = 3;
constexpr int kTownNextX = 225, kHeroNextX = 301, kBonusNextX = 377, kArrowW = 11, kArrowH = 24;
// scnrstar.def: a town's resource has the town's number, but Conflux's; the random one.
constexpr int kConfluxBonus = 3, kRandomBonusFrame = 10;
constexpr int kLastTown = game::kTownTypeCount - 1;
// itpa.def: two frames of a town, after the random town's.
constexpr int kFramesOfTown = 2, kFirstTownFrame = 2;
constexpr int TownFrame(int town) { return town * kFramesOfTown + kFirstTownFrame; }
// The first of the two pictures behind the window: a number of 1..100 up to this one.
constexpr int kPercent = 100, kSecondBackgroundBelow = 51;
constexpr int kNetHotSeat = 3;                      // the lobby's netProtocol
constexpr int kDefaultDifficulty = 3;               // HD's first run
// Help.txt: g_singleSelectionHelp (block 2) from its entry 4 for the widgets 104..344.
constexpr int kHelpSingleSelection = 2;
// The hero table (akHeroTraits 0x679dd0; the exe has 163 entries, the game uses 156) and its portrait name (+0x30).
constexpr uint32_t kHeroTraitsVa = 0x679dd0, kHeroTraitsSize = 0x5c, kHeroPortraitName = 0x30;
// The map formats.
constexpr int32_t kRoE = 14, kAB = 21, kSoD = 28;
constexpr int kSetupPlayerPosComputer = 10;
constexpr int kNumPlayers = 8;
// g_difficultyRatingPercent 0x683440.
constexpr int kDifficultyRating[5] = {80, 100, 130, 160, 200};

LobbyWindow* g_lobby = nullptr;  // g_singleSelectionWindow 0x69fbe8
const RegisterWindowGlobal kRegister_g_lobby(&g_lobby);

void Hide(Widget* w) {
    if (w) w->SendMessage(kCmdClearStatus, kStActive | kStDrawn);
}
void Show(Widget* w) {
    if (w) w->SendMessage(kCmdSetStatus, kStActive | kStDrawn);
}
void DrawString(Ui& ui, res::Font* f, const char* s, int x, int y, int w, int h, int color, uint32_t align) {
    if (!f) return;
    f->SetSignedIndex(ui.signedFontIndex);
    Bitmap16& screen = ui.Screen();
    const res::TextSurface surface = screen.Text();
    bool hung = false, notReproduced = false;
    f->DrawBoundedString(s, surface, x, y, w, h, color, align, -1, &hung, &notReproduced);
    if (hung || notReproduced) ++ui.textNotReproduced;
}
void DrawString(Ui& ui, res::Font* f, const char* s, int x, int y, const Area& at, int color, uint32_t align) {
    DrawString(ui, f, s, x + at.x, y + at.y, at.w, at.h, color, align);
}
void DrawSprite(Ui& ui, res::Def* d, int frame, int x, int y) {
    if (!d) return;
    SpriteDraw(*d, ui.blend, 0, frame, 0, 0, int(d->width), int(d->height), ui.Screen(), x, y, false, true);
}
std::string CStr(const char* s, size_t n) { return std::string(s, strnlen(s, n)); }
// strtok(name, ".") over a global buffer: the text read from the buffer's start afterwards ends at the first dot
// after the first non-dot (a name of dots only is left as it is).
void StrtokDot(std::string& name) {
    const size_t first = name.find_first_not_of('.');
    if (first == std::string::npos) return;
    const size_t dot = name.find('.', first);
    if (dot != std::string::npos) name.resize(dot);
}
void Dialog(screens::ScreenWorld& sw, const char* text) {
    screens::NormalDialogArgs a;
    a.text = text ? text : "";
    a.type = 1;
    sw.host->NormalDialog(a);
}
void SendText(Widget* w, const char* text) {
    Message m;
    m.id = kMsgWidget;
    m.codeX = kCmdSetText;
    m.codeY = w->id;
    m.text = text;
    m.window = w->parent;
    w->Main(m);
}
void DrawBitmap(Ui& ui, res::Pcx8Resource* b, int w, int h, int x, int y, bool key) {
    if (b) DrawPcx8(b->pcx, 0, 0, w, h, ui.Screen(), x, y, key);
}
}  // namespace

namespace {
char& TextByte(SelectionHeader& h, size_t i) {
    return i < kHeaderTitleSize ? h.title[i] : h.description[i - kHeaderTitleSize];
}
}  // namespace

bool StrcpyHeaderText(SelectionHeader& h, size_t at, const char* text) {
    const size_t n = std::strlen(text) + 1;
    if (at > kHeaderTextRunSize || n > kHeaderTextRunSize - at) return false;
    for (size_t i = 0; i < n; ++i) TextByte(h, at + i) = text[i];
    return true;
}

std::string HeaderTitle(const SelectionHeader& h) {
    const size_t n = strnlen(h.title.data(), h.title.size());
    std::string t(h.title.data(), n);
    if (n == h.title.size()) t += CStr(h.description.data(), h.description.size());
    return t;
}

// ---- The setup options ----

SetupOptions DefaultSetup() {
    SetupOptions s{};
    for (int i = 0; i < kNumPlayers; ++i) {
        s[setup::kColor + size_t(i)] = uint8_t(i);
        s[setup::kHandicap + size_t(i)] = 0;
        SetSetupI32(s, setup::kAlignment + 4 * size_t(i), i % 9);
        s[setup::kPlayerPos + size_t(i)] = uint8_t(i);
        s[setup::kCanFlip + size_t(i)] = uint8_t(i);
        SetSetupI32(s, setup::kStartingHero + 4 * size_t(i), -1);
        s[setup::kStartingBonus + size_t(i)] = 3;
    }
    s[setup::kDifficulty] = 0;
    s[setup::kTurnDuration] = 10;
    s[setup::kCurSelected] = 0;
    s[setup::kFileInitialized] = 0;
    s[setup::kInitNumHumans] = 0;
    return s;
}

SetupOptions InitialGameSetup() {
    SetupOptions s{};
    static const char kName[] = "test.h3m";
    std::memcpy(s.data() + setup::kFilename, kName, sizeof kName);
    return s;
}

int32_t SetupI32(const SetupOptions& s, size_t off) {
    int32_t v;
    std::memcpy(&v, s.data() + off, 4);
    return v;
}
void SetSetupI32(SetupOptions& s, size_t off, int32_t v) { std::memcpy(s.data() + off, &v, 4); }

// GameSelectionHeadersStruct::GameSelectionHeadersStruct GOG 0x578e00
SelectionHeader::SelectionHeader() : setup(DefaultSetup()) {
    // Inlined here: LossConditionStruct::LossConditionStruct GOG 0x45bac0 (the header member's MapHeader constructor)
    // Inlined here: SavedGameHeader::SavedGameHeader GOG 0x4bc0e0 (the saved member: empty until a saved game's row)
    setup[setup::kDifficulty] = 1;
}

// ---- newgame.cpp ----

// getAlignmentCount GOG 0x5132b0: the legal town types among the nine.
int AlignmentCount(int legalAlignments) {
    int count = 0;
    for (int i = 0; i < 9; ++i)
        if (legalAlignments & (1 << i)) ++count;
    return count;
}

int PickAlignment(Random& rng, int legalAlignments, bool getFirstAvail) {
    const int count = AlignmentCount(legalAlignments);
    int which = 1;
    // rng: GOG 0x513625 (pickAlignment inlined in initNewGame)
    if (!getFirstAvail && count > 0) which = rng.Range(1, count);
    for (int i = 0; i < 9; ++i)
        if ((legalAlignments & (1 << i)) && --which == 0) return i;
    return 0;
}

// NewSMapHeader::get GOG 0x4c5e00 (path, filename, campaignMap): path\filename opened through TGzFile ("rb") and the
// header read (NewSMapHeader::read); -1 when the file does not open or the read fails, else 0.
int GetMapHeader(LobbyWorld& w, const std::string& path, const std::string& name, int campaignMap, map::MapHeader& h) {
    const LobbyGame& l = *w.lobby;
    map::NewMapGame& g = w.Game();
    // Inlined here: TGzFile::TGzFile GOG 0x4d6c50 (the host's OpenGz; a failure to open returns -1).
    // Inlined here: TGzFile::~TGzFile GOG 0x4d6d60 (the file's unique_ptr).
    std::unique_ptr<map::MapFile> f = path == kFolderRowDir ? std::make_unique<map::MemoryMapFile>(FolderMapHeader())
                                                            : w.host->OpenGz(path, name);
    if (!f) return -1;
    map::HeaderReadContext ctx;
    ctx.campaignMapArg = campaignMap;
    ctx.campaign = g.campaign;
    ctx.bigCampaignIndex = g.bigCampaignIndex;
    ctx.campaignMapIndex = g.campaignMapIndex;
    ctx.isDead = g.isDead;
    ctx.contextFeatures = uint8_t(l.videoGameState == 0 ? 1 : l.videoGameState == 1 ? 3 : l.videoGameState == 2 ? 5 : 15);
    ctx.oldFormatText = w.Screens().General(kTextOldMapFormat);
    ctx.readsGameHeader = &h == &g.map.header;
    ctx.gameHeader = &g.map.header;
    return map::ReadMapHeader(*f, h, ctx) < 0 ? -1 : 0;
}

std::optional<std::string> HeroRecordName(map::NewMapGame& g, int32_t heroId) {
    if (heroId >= 0 && size_t(heroId) < g.heroes.size()) return game::HeroNameText(g.heroes[size_t(heroId)]);
    // m_heroes[heroId].m_name past the array: game+0x21620 + heroId*0x492 + 0x23, read to its NUL. Hero 156's starts
    // at game+0x4df3b (m_heroAvailability[0x23..], then m_heroPoolMap's dwords: a NUL comes soon); the others start on
    // the vectors' heap pointers or before m_heroAvailability (the players, the towns' vector): not held, refused.
    constexpr int64_t kHeroes = 0x21620, kHeroSize = 0x492, kName = 0x23;
    const map::ScenarioTail tail{&g.randomArtifacts, &g.visits};
    std::string name;
    for (int64_t off = kHeroes + int64_t(heroId) * kHeroSize + kName;; ++off) {
        const uint8_t* b = map::GameTailByte(g.map.scenario, tail, off);
        if (!b) return std::nullopt;
        if (!*b) return name;
        name += char(*b);
    }
}

bool InitNewGame(LobbyWorld& w, int difficulty, int version, const map::MapHeader* given) {
    LobbyGame& l = *w.lobby;
    map::NewMapGame& g = w.Game();
    SetupOptions& s = l.setup;
    int humanCount = 0;
    s[setup::kFileInitialized] = 0;
    s[setup::kCurSelected] = 0xff;
    s[setup::kInitNumHumans] = uint8_t(l.numHumanPlayers);
    // NewSMapHeader::get(path, filename, version); the result is not checked.
    // not ported: NewSMapHeader::read GOG 0x4c4390 - the file argument's branch (an open file): no caller of ours
    // passes one (the network's).
    const std::string path = CStr(reinterpret_cast<const char*>(s.data() + setup::kPath), setup::kPathSize);
    const std::string name = CStr(reinterpret_cast<const char*>(s.data() + setup::kFilename), setup::kFilenameSize);
    map::MapHeader& h = g.map.header;
    if (given)
        h = *given;
    else
        GetMapHeader(w, path, name, version, h);
    if (!map::ApplyMapHeaderAvailability(h, g.map.scenario, map::ScenarioTail{&g.randomArtifacts, &g.visits})) {
        w.Screens().Refuse(__LINE__);
        return false;
    }
    const int32_t v = mod::SodSpEditionVersion(h.Version());  // SoD_SP's LoHook 0x51378c
    if (v != kSoD && v != kRoE && v != kAB) return true;
    map::SetMapSize(g, h.Size(), h.Size());
    for (int slot = 0; slot < kNumPlayers; ++slot) s[setup::kColor + size_t(slot)] = uint8_t(slot);
    auto att = [&](int slot, size_t field) { return h.U8(hdr::kSlots + hdr::kSlotSize * size_t(slot) + field); };
    for (int slot = 0; slot < kNumPlayers; ++slot) {
        const size_t i = size_t(slot);
        if (!att(slot, hdr::kCanBeHuman) && !att(slot, hdr::kCanBeComputer)) {
            s[setup::kHandicap + i] = 0xff;
            SetSetupI32(s, setup::kAlignment + 4 * i, -1);
            s[setup::kPlayerPos + i] = 0xff;
            s[setup::kCanFlip + i] = 0xff;
        } else {
            s[setup::kHandicap + i] = 0;
            SetSetupI32(s, setup::kAlignment + 4 * i,
                        PickAlignment(g.rng, h.U16(hdr::kSlots + hdr::kSlotSize * i + hdr::kLegalAlignments), false));
            s[setup::kPlayerPos + i] = 0xff;
            s[setup::kCanFlip + i] = 0xff;
        }
    }
    for (int slot = 0; slot < kNumPlayers; ++slot) {
        const size_t i = size_t(slot);
        const bool human = att(slot, hdr::kCanBeHuman), computer = att(slot, hdr::kCanBeComputer);
        if (human && !computer) {
            s[setup::kCanFlip + i] = 0;
            s[setup::kPlayerPos + i] = uint8_t(humanCount++);
        } else if (!human && computer) {
            s[setup::kPlayerPos + i] = kSetupPlayerPosComputer;
            s[setup::kCanFlip + i] = 0;
        } else if (human && computer) {
            s[setup::kCanFlip + i] = 1;
        }
    }
    for (int slot = 0; slot < kNumPlayers; ++slot) {
        const size_t i = size_t(slot);
        if (int8_t(s[setup::kPlayerPos + i]) != -1) continue;
        if (humanCount < l.numHumanPlayers && att(slot, hdr::kCanBeHuman))
            s[setup::kPlayerPos + i] = uint8_t(humanCount++);
        else if (att(slot, hdr::kCanBeComputer))
            s[setup::kPlayerPos + i] = kSetupPlayerPosComputer;
    }
    s[setup::kFileInitialized] = 1;
    s[setup::kDifficulty] = uint8_t(difficulty);
    return true;
}

// ---- The window ----

namespace {
constexpr size_t kOriginalMaxFiles = 5000;
constexpr const char* kHdPanel = "hd_gselp.pcx";
// HD's place needs its picture; without HD's pictures the original's window stays.
bool HdLook(Ui& ui) { return ui.HdPictureAnySize("GSelPop1.pcx", kHdPanel) == std::string(kHdPanel); }
}  // namespace

// HD.UI.HiRezCore: HD.ScenarioDlg (the centre + 15), the constructor's HiHook 0x579d16 (HD_SOD 0x010200f0) and its
// patches 0x579d04..0x57ac36; everything the window draws itself goes 15 pixels to the right with it.
LobbyWindow::Place LobbyWindow::HdPlace() {
    static constexpr Place kHdPlace = {15, 0, 0x2fe, 0x24f, kWinShadowed, 11, 21, 400, 0x234, 3, 0x2fb, 0x1b9};
    return kHdPlace;
}

// TSingleSelectionWindow::TSingleSelectionWindow GOG 0x579960: the seats' records, the game's backup for the load and
// save modes, the version string, the widgets and the mode's setup.
LobbyWindow::LobbyWindow(LobbyWorld& world, int gameMode)
    : LobbyWindow(world, gameMode, HdLook(*world.Screens().ui) ? HdPlace() : Place()) {}

LobbyWindow::LobbyWindow(LobbyWorld& world, int gameMode, const Place& p)
    : AdvPopup(world.Screens(), p.x, p.y, p.w, p.h, p.type), lw(world), lobby(*world.lobby) {
    // The constructor draws before the window is open: over the adventure map (the save window) the canvas is still the
    // whole screen, and the picture would land in the screen's corner.
    const WindowManager::CanvasScope ownCanvas(ui.wm, OwnCanvas());
    const bool hd = p.w != Place{}.w;
    if (hd) {
        mod::NoteChange("HD.UI.HiRezCore: the scenario selection's window");
        // Around the window HD's picture of the menu before it stays.
        if (!ui.wm->headWindow) hdLook = kHdFrame;
    }
    // The members' constructors (localHeader's GameSelectionHeadersStruct, the seats' records, the net handler):
    // Inlined here: NewSMapHeader::NewSMapHeader GOG 0x45a7a0 (localHeader: SelectionHeader's member initializers)
    // Inlined here: SGameSetupOptions::SGameSetupOptions GOG 0x45ac20 (localHeader.setup = DefaultSetup())
    // Inlined here: SavedGameHeader::SavedGameHeader GOG 0x4bc0e0 (localHeader.saved: no saved row yet)
    // Inlined here: CNetPlayerHandlerPlayer::CNetPlayerHandlerPlayer GOG 0x57c790 (LobbyPlayer's initializers + below)
    // Inlined here: CNetMsgHandler::CNetMsgHandler GOG 0x5577f0 (the window's CSingleSelectionNetMsgHandler member:
    // inPopup and abortPopupMsg 0: LobbyPopupPump's initializers, its AbortPopupMsg always 0)
    LobbyGame& l = lobby;
    map::NewMapGame& g = lw.Game();
    Ui& u = ui;
    if (FoldersOn()) {  // 0x010bda90
        l.folders.current = gameMode == kNewGame ? l.folders.newGame : l.folders.saves;
        // HD.Misc.TournamentSaver: a game is saved beside the saves of its days, not where the last one was loaded from.
        if (gameMode == kSaveGame && mod::Current().hd.dayStampSaves)
            if (const std::string own = lw.host ? lw.host->OwnSaveFolder() : std::string(); !own.empty()) l.folders.current = own;
    }
    lw.host->MouseThread(true);
    // CNetPlayerHandler's constructor (expanded here): each human seat's colour is its index (setNextPlayer's order).
    // CNetPlayerInfo's default constructor (the base of each seat's record) sets the version to the edition.
    for (int i = 0; i < kNumPlayers; ++i) {
        humanPlayers[size_t(i)].color = i;
        humanPlayers[size_t(i)].version = l.videoGameState;
        computerPlayers[size_t(i)].version = l.videoGameState;
        // The computer seats' name: genrltxt's default player name, strcpy'd into the 24-byte field (QR1-T3: a modded
        // line of 24+ characters runs on over the record's fields, the next computer records - each rewritten by its
        // own strcpy after - and from the last one the counters; past them, refused).
        const char* name = world.Screens().General(kTextDefaultPlayerName);
        if (!HandlerStrcpy(computerPlayers[size_t(i)], name ? name : "")) world.Screens().Refuse(__LINE__);
    }
    // g_windowManager->m_dialogReturn as the window is made: 101 (the load game type window's campaign button) lists
    // the campaigns' saves (a field of ours that nothing set kept the campaign load list empty in h3_game).
    l.selectionCampaignMode = ui.wm->dialogReturn == 101 || l.inCampaign;
    g_lobby = this;
    // Inlined here: CLogFile::log GOG 0x404df0 (the IsHost() log line: a bare ret in retail, nothing to do).
    l.visibleRows = 18;
    commonGameVersion = l.videoGameState;
    townHeadingId = l.videoGameState == 1 || l.videoGameState == 3 ? 342 : 341;
    if (gameMode == kLoadGame) {
        loadMode = true;
    } else if (gameMode == kSaveGame) {
        saveMode = true;
        textIndex = -1;
        l.saveGameName.clear();  // memset(g_saveGameName, 0, 351)
        BackupGameHeaders();     // g_saveHeader = new game; backupGameHeaders(g_saveHeader, g_game)
        // Inlined here: game::game GOG 0x4cdf20 (g_saveHeader: GameBackup, holding only what backupGameHeaders copies).
        l.visibleRows = 16;
    }
    // A network game's lobby takes the session's messages (CSingleSelectionNetMsgHandler); getGameVersion.
    if (!loadMode && !saveMode && l.remoteOn && lw.net && lw.net->HasDPlay()) {
        lw.net->SetNetMsgHandler(true);
        popupPump = std::make_unique<LobbyPopupPump>(*this);
        savedPump = world.Screens().netPump;
        world.Screens().netPump = popupPump.get();
        SingleSelPopup::netPump = popupPump.get();
        LobbyPopupPump* pump = popupPump.get();
        ui.wm->quickViewNet = [pump] {
            pump->CheckHandleNet(1, nullptr);
            return pump->AbortPopupMsg();
        };
    }
    // getGameVersion(m_gameVersion): the constructor fills it in every mode (OOR-12: ours only did with a network). Its
    // strcpy is unbounded; the exe's ProductVersion ("4.0" for the GOG exe) fits the 20 bytes. The network host's is
    // the same text (the network stands give theirs).
    std::strncpy(gameVersion, lw.net ? lw.net->GameVersion() : lw.host ? lw.host->GameVersion() : "",
                 sizeof gameVersion - 1);
    l.notifyNoSaved = false;
    durationIndex = SetupI8(l.setup, setup::kTurnDuration);
    flagBack = std::make_unique<SaveScreen>(kTeams.x + kTeamsHotspotW - TeamsX(), kTeams.h);
    clickTime = u.Time();
    // playerData::init for each player (map::InitPlayerData; clearNetInfo's default name, the local flag cleared). The
    // hero and town slots must be -1: the adventure window shows an empty hero button by its -1.
    if (!saveMode)
        for (int i = 0; i < kNumPlayers; ++i) {
            map::InitPlayerData(g.players[size_t(i)], g.playerTowns[size_t(i)],
                                world.Screens().General(kTextDefaultPlayerName), &g.visits.players[size_t(i)],
                                world.playerRecords[size_t(i)]);
            world.Screens().playerIsLocal[size_t(i)] = 0;
        }

    char text[768];
    // rng: GOG 0x579f0d (TSingleSelectionWindow's constructor)
    // The Russian MegaPack (SUPER_RUS.DLL, 0x57a283): always the first picture, and no number is drawn.
    std::snprintf(text, sizeof text, "gamselb%d.pcx", mod::Current().superRus ? 0 : g.rng.Range(1, kPercent) < kSecondBackgroundBelow ? 1 : 0);
    BitmapBorder16* back16 = Own(std::make_unique<BitmapBorder16>(u, p.backX, p.backY, p.backW, p.backH, kPlainId, text, kPictureBorder));
    if (!hd) back16->Draw2();  // HD jumps over it (0x57a301)
    BitmapBorder* back =
        Own(std::make_unique<BitmapBorder>(u, p.panelX, kPanelY, p.panelW, kPanelH, kPlainId, hd ? kHdPanel : "GSelPop1.pcx", kPictureBorder));
    // 0x57a3bb: HD draws it with its transparent colour; the original's picture copies the whole rectangle.
    if (back->image)
        DrawPcx8(back->image->pcx, 0, 0, back->image->pcx.width, back->image->pcx.height, u.Screen(), back->x + x, back->y + y, hd);
    Hide(Own(std::make_unique<BitmapBorder>(u, 3, 6, 575, 585, 101, "SCSelBck.pcx", kPictureBorder)));
    Own(std::make_unique<TextWidget>(u, 25, 23, 367, 23, screens::ArrayText(world.Screens().db->texts, kArrayNewLoadSave, saveMode ? 2 : loadMode ? 1 : 0),
                                     "medfont.fnt", kHeadingHighlight, 361, 5, 0, kTextKind));
    if ((!loadMode && !saveMode) || (loadMode && IsMultiPlayer())) {
        const bool setup = mod::Current().hd.scenarioSetup;  // 0x57a55a
        Hide(Own(std::make_unique<BitmapBorder>(u, kOptionsPanel.x, kOptionsPanel.y, kOptionsPanel.w, kOptionsPanel.h, kOptionsPanelId,
                                                HdPlusStartPage() ? "TM_ADVOP.pcx" : "AdvOptBk.pcx", kPictureBorder)));
        Hide(Own(std::make_unique<BitmapBorder>(u, kOptionsPanel.x, kOptionsPanel.y, kOptionsPanel.w, kOptionsPanel.h, kRandomPanelId,
                                                setup ? "TM_RANMA.pcx" : "RanMapBk.pcx", kPictureBorder)));
    }
    const auto general = [&](int line) { return world.Screens().General(line); };
    const bool rus = mod::Current().russianPlaces;  // RUS 0x57a295, 0x57a6c1, 0x57a7df
    std::snprintf(text, sizeof text, "%s:", general(kTextScenarioPlayerDifficulty));
    Own(std::make_unique<TextWidget>(u, rus ? kRusPlayerDifficultyX : kPlayerDifficulty.x, kPlayerDifficulty.y, kPlayerDifficulty.w,
                                     kPlayerDifficulty.h, text, "smalfont.fnt", kPrimaryHighlight, kPlayerDifficultyId, kMiddle, 0, kTextKind));
    std::snprintf(text, sizeof text, "%s:", general(kTextRating));
    Own(std::make_unique<TextWidget>(u, 665, 435, 84, 19, text, "smalfont.fnt", kPrimaryHighlight, 133, kCenter | kVCenter, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 414, 435, 90, 19, general(kTextMapDifficulty), "smalfont.fnt", kPrimaryHighlight, 134,
                                     kCenter | kVCenter, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 422, 27, 278, 18, general(kTextScenarioName), "smalfont.fnt", kPrimaryHighlight, 100, kVCenter, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 422, 137, 278, 18, general(kTextScenarioDescription), "smalfont.fnt", kPrimaryHighlight, 105,
                                     kVCenter, 0, kTextKind));
    descriptionWidget = Own(std::make_unique<TextScroller>(u, "", 422, 155, 319, 115, "smalfont.fnt", kWhite, Slider::kBlue));
    Own(std::make_unique<TextWidget>(u, 422, 288, 278, 18, general(kTextVictory), "smalfont.fnt", kPrimaryHighlight, 100, kVCenter, 0, kTextKind));
    Own(std::make_unique<TextWidget>(u, 422, 344, 278, 18, general(kTextLoss), "smalfont.fnt", kPrimaryHighlight, 100, kVCenter, 0, kTextKind));
    if (l.remoteOn && !saveMode)  // the chat's toggle (its text set by turnChatOn / turnChatOff)
        chatToggle = Own(std::make_unique<TextButton>(u, 622, 81, 128, 20, int(kLobbyChatToggle), "gspbut2.def", "", "smalfont.fnt", 0, 1, false,
                                                      15, 2, kWhite));
    Own(std::make_unique<IconWidget>(u, 714, 28, 29, 23, 189, "scnrmpsz.def", 0, 0, false, 0, IconWidget::kPlain));
    {
        std::snprintf(text, sizeof text, "%s:", general(kTextAllies));
        const Area& a = rus ? kRusAllies : kAllies;
        Widget* allies = Own(std::make_unique<TextWidget>(u, a.x, a.y, a.w, a.h, text, "smalfont.fnt", kWhite, kPlainId,
                                                          kVCenter | kRight, 0, kTextKind));
        std::snprintf(text, sizeof text, "%s:", general(kTextEnemies));
        Widget* enemies = Own(std::make_unique<TextWidget>(u, 579, 403, 58, 23, text, "smalfont.fnt", kWhite, 386, kVCenter | kRight, 0, kTextKind));
        if (saveMode || (loadMode && !IsMultiPlayer())) {
            Hide(allies);
            Hide(enemies);
        }
    }
    for (int i = 0; i < kNumPlayers; ++i) {
        Hide(Own(std::make_unique<IconWidget>(u, (rus ? kRusAllyFlagX : kAllyFlagX) + i * kFlagW, kFlagY, kFlagW, kFlagH, kLobbyAllyFlagFirst + i, "itgflags.def", 0, 0, false, 0, IconWidget::kPlain)));
        Hide(Own(std::make_unique<IconWidget>(u, kEnemyFlagX + i * kFlagW, kFlagY, kFlagW, kFlagH, kLobbyEnemyFlagFirst + i, "itgflags.def", 0, 0, false, 0, IconWidget::kPlain)));
    }
    if (!saveMode && (!loadMode || IsMultiPlayer())) Own(std::make_unique<HotspotWidget>(u, p.teamsX, kTeams.y, kTeamsHotspotW, kTeams.h, int(kLobbyTeamAlignment)));
    for (int i = 0; i < l.visibleRows; ++i)
        Hide(Own(std::make_unique<TextWidget>(u, 57, 122 + i * 25, 314, 25, nullptr, "smalfont.fnt", kWhite, kLobbyFileRowFirst + i, kCenter, 0, kTextKind)));
    if (saveMode) {
        Own(std::make_unique<BitmapBorder>(u, 3, 520 - y, 399, 65, 388, "gsstrip.pcx", kPictureBorder));
        StrtokDot(l.newGameFileName);  // strtok(g_newGameFileName, ".") cuts the global itself
        saveGameEdit = Own(std::make_unique<SaveGameEdit>(u, *this, l.newGameFileName.c_str()));
    }
    Own(std::make_unique<Button>(u, 161, 52, 44, 33, int(kLobbySizeFilterSmall), "scsmbut.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 208, 52, 44, 33, int(kLobbySizeFilterMedium), "scmdbut.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 255, 52, 44, 33, int(kLobbySizeFilterLarge), "sclgbut.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 302, 52, 44, 33, int(kLobbySizeFilterXLarge), "scxlbut.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 349, 52, 44, 33, int(kLobbySizeFilterAll), "scalbut.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 26, 92, 31, 28, int(kLobbySortPlayers), "scbutt1.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 58, 92, 32, 28, int(kLobbySortSize), "scbutt2.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 91, 92, 32, 28, int(kLobbySortVersion), "ScButCp.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 124, 92, 184, 33, int(kLobbySortName), "scbutt3.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 309, 92, 32, 28, int(kLobbySortVictory), "scbutt4.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 342, 92, 32, 28, int(kLobbySortLoss), "scbutt5.def", 0, 1, false, 0, kButtonStyle));
    fileSlider = Own(std::make_unique<Slider>(u, 375, 92, 16, saveMode ? 428 : 480, 337, 10, &LobbyWindow::FileSliderMoved,
                                              Slider::kBlue, l.visibleRows, false));
    Hide(fileSlider);
    if ((!loadMode && !saveMode) || (loadMode && IsMultiPlayer())) {
        durationSlider = Own(std::make_unique<Slider>(u, 58, 557, 194, 16, 338, 11, &LobbyWindow::DurationSliderMoved,
                                                      Slider::kBlue, 0, false));
        Hide(durationSlider);
        // HD.Fix.Cosmetic (0x57b521, 0x57b5cb, 0x57b675): the right arrows' frames as the left ones' - 0, pressed 1;
        // the original has them the other way round.
        const int right = mod::Current().hd.fixLobbyArrows ? 0 : 1;
        if (right == 0) mod::NoteChange("HD.Fix.Cosmetic: the starting options' arrows");
        const char flagColors[] = "RBYGOPTS";
        const char colorLetters[] = "rbygopts";
        for (int i = 0; i < kNumPlayers; ++i) {
            const int y0 = 133 + i * kSeatRowH;
            char name[256];
            std::snprintf(name, sizeof name, "AOFLGB%c.DEF", flagColors[i]);
            Own(std::make_unique<Button>(u, kSeatFlagX, y0 - y - kSeatFlagAbove, kSeatFlagW, kSeatRowH, kLobbyPlayerPosFirst + i, name, 0, 1,
                                         false, 0, kButtonStyle));
            Own(std::make_unique<TextWidget>(u, 62, y0 + 18, 46, 24, general(kTextHuman), "tiny.fnt", kWhite, kLobbyPlayerTypeFirst + i,
                                             kCenter | kVCenter, 0, kTextKind));
            std::snprintf(name, sizeof name, "adopb2%c.def", colorLetters[i]);
            if (IsMultiPlayer())
                Own(std::make_unique<TextButton>(u, 110, y0 + 18, 50, 24, kLobbyHandicapFirst + i, name,
                                                 screens::ArrayText(lw.Screens().db->texts, kArrayHandicap, 0),  // g_handiText[0]
                                                 "tiny.fnt", 0, 1, false, 0, 2, kWhite));
            else
                Own(std::make_unique<Button>(u, 110, y0 + 18, 50, 24, kLobbyHandicapFirst + i, name, 0, 1, false, 0, kButtonStyle));
            Own(std::make_unique<Button>(u, 164, y0, 11, 24, kLobbyTownPrevFirst + i, "adoplfa.def", 0, 1, false, 0, kButtonStyle));
            Own(std::make_unique<Button>(u, kTownNextX, y0, kArrowW, kArrowH, kLobbyTownNextFirst + i, "adoprta.def", right, 1 - right, false, 0,
                                         kButtonStyle));
            Own(std::make_unique<Button>(u, 240, y0, 11, 24, kLobbyHeroPrevFirst + i, "adoplfa.def", 0, 1, false, 0, kButtonStyle));
            Own(std::make_unique<Button>(u, kHeroNextX, y0, kArrowW, kArrowH, kLobbyHeroNextFirst + i, "adoprta.def", right, 1 - right, false, 0,
                                         kButtonStyle));
            Own(std::make_unique<Button>(u, 316, y0, 11, 24, kLobbyBonusPrevFirst + i, "adoplfa.def", 0, 1, false, 0, kButtonStyle));
            Own(std::make_unique<Button>(u, kBonusNextX, y0, kArrowW, kArrowH, kLobbyBonusNextFirst + i, "adoprta.def", right, 1 - right, false, 0,
                                         kButtonStyle));
            Own(std::make_unique<TextWidget>(u, 62, y0 - 3, 97, 17, general(kTextDefaultPlayerName), "smalfont.fnt", kPrimary,
                                             kLobbyNameFirst + i, kCenter, 0, kTextKind));
            Own(std::make_unique<HotspotWidget>(u, 252, y0 - 3, 48, 32, kLobbyHeroDetailFirst + i));
            Own(std::make_unique<HotspotWidget>(u, 176, y0 - 3, 48, 32, kLobbyTownDetailFirst + i));
            Own(std::make_unique<HotspotWidget>(u, 328, y0 - 3, 48, 32, kLobbyBonusDetailFirst + i));
            if (!IsMultiPlayer()) {
                TextEntry* edit = Own(std::make_unique<EnterNameEdit>(u, *this, 62, y0 - 3, kLobbyNameEditFirst + i));
                Hide(edit);
                edit->SetAutoDraw(true);
            }
        }
        Own(std::make_unique<TextWidget>(u, 58, 90, 104, 36, general(kTextNameHandicap), "smalfont.fnt", kPrimaryHighlight, 339,
                                         kCenter | kVCenter, 0, kTextKind));
        Own(std::make_unique<TextWidget>(u, 163, 90, 75, 36, general(kTextStartingTown), "smalfont.fnt", kPrimaryHighlight,
                                         townHeadingId, kCenter | kVCenter, 0, kTextKind));
        Own(std::make_unique<TextWidget>(u, 239, 90, 75, 36, general(kTextStartingHero), "smalfont.fnt", kPrimaryHighlight, 343,
                                         kCenter | kVCenter, 0, kTextKind));
        Own(std::make_unique<TextWidget>(u, 315, 90, 75, 36, general(kTextStartingBonus), "smalfont.fnt", kPrimaryHighlight, 344,
                                         kCenter | kVCenter, 0, kTextKind));
        Own(std::make_unique<TextWidget>(u, 58, 534, 334, 20, general(kTextTurnDuration), "smalfont.fnt", kPrimaryHighlight, 340,
                                         kCenter | kVCenter, 0, kTextKind));
        if (l.remoteOn && !saveMode) {  // the chat pane (CChatWidget, CChatSlider, CSingleSelectionChatEdit, the names)
            constexpr int kChatColor = 13, kBottom = 8;  // TColor CHAT, BOTTOM_JUSTIFIED
            auto chatText = std::make_unique<ChatWidget>(u, 416, 131, 315, 128, nullptr, "smalfont.fnt", kChatColor, 179,
                                                         kBottom, 0, 8);
            auto slider = std::make_unique<ChatSlider>(u, 733, 133, 16, 126, 336, 0, &LobbyWindow::ChatSliderMoved,
                                                       Slider::kBlue, 0, false);
            slider->SetResolution(0);
            slider->SetState(0);
            if (lw.chat) {
                lw.chat->UpdateWidget(chatText.get(), false, 5, *lw.chatHost);
                lw.chat->SetPosition(-1);
            }
            auto edit = std::make_unique<LobbyChatEdit>(u, *this);
            auto back = std::make_unique<BitmapBorder>(u, 412, 282, 340, 114, 181, "CHATPLUG.pcx", kPictureBorder);
            auto names1 = std::make_unique<TextWidget>(u, 419, 287, 156, 103, nullptr, "smalfont.fnt", kPrimary, 182, 0, 0, kTextKind);
            auto names2 = std::make_unique<TextWidget>(u, 584, 287, 156, 103, nullptr, "smalfont.fnt", kPrimary, 182, 0, 0, kTextKind);
            Own(std::move(back));
            Own(std::make_unique<BitmapBorder>(u, 730, 133, 19, 126, 389, "selslide.pcx", kPictureBorder));
            chatSlider = Own(std::move(slider));
            chatWidget = Own(std::move(chatText));
            chatEdit = Own(std::move(edit));
            nameList1 = Own(std::move(names1));
            nameList2 = Own(std::move(names2));
            chatEdit->SetFocus(true);
        }
    }
    if ((!loadMode && !saveMode) || (loadMode && IsMultiPlayer())) {
        CreateRandomMapOptionWidgets();
        Own(std::make_unique<TextButton>(u, 414, 81, 200, 20, int(kLobbyScenarioOptions), "gspbutt.def",
                                         general(loadMode ? kTextShowSavedGames : kTextShowScenarios), "smalfont.fnt", 0, 1,
                                         false, 31, 2, kWhite));
        Own(std::make_unique<TextButton>(u, 414, 509, 200, 20, int(kLobbyAdvancedOptions), "gspbutt.def", general(kTextShowAdvanced), "smalfont.fnt",
                                         0, 1, false, 30, 2, kWhite));
        if (l.videoGameState == 1 || l.videoGameState == 3)
            Own(std::make_unique<TextButton>(u, 414, 105, 200, 20, int(kLobbyRandomMapOptions), "gspbutt.def", general(kTextRandomMapButton),
                                             "smalfont.fnt", 0, 1, false, 19, 2, kWhite));
    }
    Own(std::make_unique<Button>(u, 506, 456, 30, 46, int(kLobbyDifficultyFirst), "gspbut3.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 538, 456, 30, 46, kLobbyDifficultyFirst + 1, "gspbut4.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 570, 456, 30, 46, kLobbyDifficultyFirst + 2, "gspbut5.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 602, 456, 30, 46, kLobbyDifficultyFirst + 3, "gspbut6.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 634, 456, 30, 46, int(kLobbyDifficultyLast), "gspbut7.def", 0, 1, false, 0, kButtonStyle));
    {
        const char* beginName = loadMode ? "scnrlod.def" : saveMode ? "scnrsav.def" : "scnrbeg.def";
        const int key = loadMode ? 38 : saveMode ? 31 : 48;
        Button* b = Own(std::make_unique<Button>(u, 414, 535, 166, 40, int(kLobbyBegin), beginName, 0, 1, false, key, kButtonStyle));
        if (loadMode) b->SetHotkey(28);
        // A campaign's save after its scenario was won (saveGame(1)) has no Back: getCurrentScenario()->m_completed.
        // Inlined here: SCampaign::getCurrentScenario GOG 0x57c780 (the host's campaignScenarioCompleted).
        if (!l.inCampaign || !l.campaignScenarioCompleted)
            Own(std::make_unique<Button>(u, 584, 535, 166, 40, int(kLobbyBack), "scnrback.def", 0, 1, false, 1, kButtonStyle));
    }
    for (Widget* wd : widgets) AddWidget(wd, -1);

    smallFont = u.GetFont("smalfont.fnt");
    bigFont = u.GetFont("bigfont.fnt");
    mediumFont = u.GetFont("medfont.fnt");
    tinyFont = u.GetFont("tiny.fnt");
    versionIcon = u.GetSprite("ScSelC.def");
    victoryIcon = u.GetSprite("scnrvict.def");
    lossIcon = u.GetSprite("scnrloss.def");
    townPix = u.GetSprite("itpa.def");
    heroSpecificAbility = u.GetSprite("un44.def");
    for (int i = 0; i < 163; ++i) {
        const std::string name =
            lw.exe->CString(lw.exe->U32(kHeroTraitsVa + uint32_t(i) * kHeroTraitsSize + kHeroPortraitName));
        heroPix[size_t(i)] = u.GetBitmap816(name.c_str());
    }
    heroPix[163] = u.GetBitmap816("hpsrand.pcx");
    resource = u.GetSprite("ScnrStar.def");
    const char colorChars[] = "rbygopts";
    for (int i = 0; i < kNumPlayers; ++i) {
        char name[100];
        std::snprintf(name, sizeof name, "adop%cpnl.pcx", colorChars[i]);
        panels[size_t(i)] = u.GetBitmap816(name);
        std::snprintf(name, sizeof name, "adopflg%c.pcx", colorChars[i]);
        flags[size_t(i)] = u.GetBitmap816(name);
    }
    randomTownBmp = u.GetBitmap816("hpsrand0.pcx");
    randomHeroBmp = u.GetBitmap816("hpsrand1.pcx");
    noHeroBmp = u.GetBitmap816("hpsrand6.pcx");
    currentIndex = 0;
    currentMap = 0;
    if (loadMode)
        SetupLoadGameMode();
    else if (!saveMode)
        SetupNewGameMode();
    // host: MouseThread - mouseManager::setPointer GOG 0x50cca0 (stopMouseThread's normal pointer, inlined here).
    lw.host->MouseThread(false);
    if (!selectionHeaders.empty() || saveMode) SetDifficultyHiLite();
    SetHumanSlot();
    if (l.remoteOn && !saveMode) newPlayerUpdateMan = std::make_unique<NewPlayerUpdateMan>(*this);
    if ((loadMode && !l.remoteOn) || saveMode) {
        SetupScenarioOptions(false);
    } else {
        HideRandomMapOptions();
        TurnOffScenarioOptions();
        TurnOffAdvancedOptions();
    }
    UpdateMainWindow();
    if (l.remoteOn && !saveMode) {
        TurnChatOn(false);
        if (!IsHost()) GetWidget(kLobbyBegin)->Enable(false);
    }
    {
        const game::GameTexts& t = world.Screens().db->texts;
        help.clear();
        for (int i = 0; i < 345 - 104; ++i)
            help.push_back({screens::HelpText(t, kHelpSingleSelection, 4 + i, false),
                            screens::HelpText(t, kHelpSingleSelection, 4 + i, true)});
        SetHelpText(help.data(), 104, 345, false);
    }
    for (int i = 0; i < kNumPlayers; ++i) {
        l.newMapStartingBonus[size_t(i)] = 3;
        l.startingHeroOverrides[size_t(i)] = -1;
    }
    if (saveMode) {
        SetFocus(160);
        saveGameEdit->SetAutoDraw(true);
        if (selectionHeaders.empty()) SetCurrentMap(-1, false);
        UpdateAllyEnemyFlags(false);
    }
    if (saveMode || loadMode)
        for (int i = kLobbyDifficultyFirst; i <= kLobbyDifficultyLast; ++i) GetWidget(i)->Enable(false);
    CreateHdSetupWidgets();
    CreateReplayTabs();
    // HD+'s HiHook on the save window's making (0x418167, HW_SOD 0x10005610).
    if (mod::Current().hd.hotSeatNames && HdOffersDay(saveMode ? kSaveGame : kNewGame, lobby.netProtocol == kNetHotSeat, lobby.hdHotSeatSaved)) {
        saveGameEdit->SetText(lobby.hdSaveDay.c_str());
        mod::NoteChange("HD+: the day as a hot seat save's name");
    }
}

// TSingleSelectionWindow::~TSingleSelectionWindow GOG 0x583b40
LobbyWindow::~LobbyWindow() {
    if (!loadMode && !saveMode && lobby.remoteOn && lw.net && lw.net->HasDPlay()) lw.net->SetNetMsgHandler(false);
    if (popupPump) lw.Screens().netPump = savedPump;
    SingleSelPopup::netPump = nullptr;
    if (popupPump) ui.wm->quickViewNet = nullptr;
    flagBack.reset();
    for (int i = 0; i < kNumPlayers; ++i) {
        ui.Dispose(panels[size_t(i)]);
        ui.Dispose(flags[size_t(i)]);
    }
    ui.Dispose(resource);
    for (res::Pcx8Resource* p : heroPix)
        if (p) ui.Dispose(p);
    ui.Dispose(townPix);
    ui.Dispose(lossIcon);
    ui.Dispose(victoryIcon);
    ui.Dispose(versionIcon);
    ui.Dispose(randomTownBmp);
    ui.Dispose(randomHeroBmp);
    ui.Dispose(noHeroBmp);
    ui.Dispose(heroSpecificAbility);
    ui.Dispose(smallFont);
    ui.Dispose(bigFont);
    ui.Dispose(mediumFont);
    ui.Dispose(tinyFont);
    g_lobby = nullptr;
    DeleteWidgets();
    if (saveMode) {
        RestoreGameHeaders();  // backupGameHeaders(g_game, g_saveHeader); delete g_saveHeader
        saveHeader.reset();
    }
}

void LobbyWindow::DoModal(bool) {
    if ((!loadMode && !saveMode) || (loadMode && IsMultiPlayer())) durationSlider->SetState(11);
    ui.wm->DoDialogDraw(this, &Window::Handler, &LobbyWindow::UpdateCallback, 0);
}

// update GOG 0x58e2d0: doModal's callback, a tail jump to TSingleSelectionWindow::update 0x584550.
// The game's host mirrors LobbyGame::setup (game::m_setup in the original) after each round: the window's handlers
// write it in many places (setupScenarioOptions' turn duration, the sliders, the selected header).
int LobbyWindow::UpdateCallback(Message&) {
    const int r = g_lobby->Update();
    g_lobby->lw.host->GameSetupWritten();
    return r;
}

// sliderFileMenu GOG 0x57c990 (onFileMenuSlider inlined): the list's top row, the current map redrawn.
void LobbyWindow::FileSliderMoved(int state, Window*) {
    g_lobby->currentIndex = state;
    g_lobby->SetCurrentMap(g_lobby->currentMap, true);
}
// sliderDuration GOG 0x57c7f0 (onDurationSlider inlined): the turn duration's index into the setup, redrawn.
void LobbyWindow::DurationSliderMoved(int state, Window*) {
    LobbyWindow* w = g_lobby;
    w->durationIndex = state;
    w->lobby.setup[setup::kTurnDuration] = uint8_t(state);
    if (w->lobby.remoteOn && w->IsHost()) w->SendSetupInfo(0);
    w->DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    w->Update();
}

// ---- CHotspotWidget ----

// CHotspotWidget::CHotspotWidget GOG 0x575220
HotspotWidget::HotspotWidget(Ui& u, int x0, int y0, int w0, int h0, int id0) : Widget(u, x0, y0, w0, h0, id0, 0) {}

int HotspotWidget::Main(Message& msg) {
    if (sleepCount > 0) return 0;
    if (!(status & kStActive)) return Widget::Main(msg);
    const bool disabled = (status & kStDisabled) != 0;
    switch (msg.id) {
    case kMsgLeftDown:
        if (disabled) break;
        [[fallthrough]];
    case kMsgRightDown: {
        const int mx = msg.codeX - parent->x, my = msg.codeY - parent->y;
        if (mx < x || my < y || mx >= x + width || my >= y + height) return 0;
        if (msg.id == kMsgRightDown) {
            msg.qualifier = kModRight;
            msg.codeX = kEvRightSelect;
        } else {
            status |= kStSelected;
            msg.codeX = kEvSelect;
        }
        msg.id = kMsgWidget;
        msg.codeY = id;
        return kForward;
    }
    case kMsgLeftUp:
        if (disabled) break;
        [[fallthrough]];
    case kMsgRightUp:
        if (status & kStSelected) {
            status &= ~kStSelected;
            msg.id = kMsgWidget;
            msg.codeX = kEvDeselect;
            msg.codeY = id;
            return kForward;
        }
        return 0;
    default: break;
    }
    return Widget::Main(msg);
}

// TSingleSelectionWindow::exitDialog GOG 0x587bc0: a network game's handler detached and its chat cleared; the message
// becomes the end-dialog command with its id as the return.
// not ported (the host's): CDPlayHeroes::setNetMsgHandler GOG 0x553770
// not ported: CLogFile::log GOG 0x404df0 — the seat map into the network log (an empty body in retail).
int LobbyWindow::ExitDialog(Message& msg) {
    if (!loadMode && !saveMode && lobby.remoteOn && lw.net) {
        lw.net->SetNetMsgHandler(false);
        if (popupPump) lw.Screens().netPump = savedPump;
        SingleSelPopup::netPump = nullptr;
        ui.wm->quickViewNet = nullptr;
    }
    if (lobby.remoteOn && !saveMode && lw.chat) lw.chat->ClearChat();  // CChatManager::clearChat GOG 0x5540b0
    msg.id = kMsgWidget;
    ui.wm->dialogReturn = msg.codeY;
    msg.codeX = msg.codeY = kEvEndDialog;
    return kForward;
}

// ---- The list ----

void LobbyWindow::CreateRandomMapOptionWidgets() {
    Ui& u = ui;
    randomMapOptions = {72, 2, -1, -1, 0, -1, 3, -1};  // medium, two levels, any players, random water and monsters
    if (HdSetupOn()) {  // createRandomMapOptionWidgets' HiHook 0x57d4a0
        LoadHdSetup();
        lobby.hdSetup.teams = kHdOwnTeams;
        TakeHdSettings();
        MakeHdTemplateLines();
    }
    const auto general = [&](int line) { return lw.Screens().General(line); };
    Own(std::make_unique<TextWidget>(u, 58, 82, 99, 31, general(kTextMapSize), "smalfont.fnt", kPrimary, int(kLobbyRmgSizeLabel), kCenter | kVCenter, 0, kTextKind));
    Own(std::make_unique<Button>(u, 161, 81, 44, 33, int(kLobbyRmgSizeSmall), "RanSizS.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 208, 81, 44, 33, int(kLobbyRmgSizeMedium), "RanSizM.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 255, 81, 44, 33, int(kLobbyRmgSizeLarge), "RanSizL.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 302, 81, 44, 33, int(kLobbyRmgSizeXLarge), "RanSizX.def", 0, 1, false, 0, kButtonStyle));
    Own(std::make_unique<Button>(u, 349, 81, 44, 33, int(kLobbyRmgTwoLevels), "RanUndr.def", 0, 1, false, 0, kButtonStyle));
    struct Row {
        int textLine, textId, y;
        Button** buttons;
        int count;
        const int* heights;
        const char* const* names;
    };
    static const char* const kNum18[9] = {"RanNum1.def", "RanNum2.def", "RanNum3.def", "RanNum4.def", "RanNum5.def",
                                          "RanNum6.def", "RanNum7.def", "RanNum8.def", "RanRand.def"};
    static const char* const kNum07[9] = {"RanNum0.def", "RanNum1.def", "RanNum2.def", "RanNum3.def", "RanNum4.def",
                                          "RanNum5.def", "RanNum6.def", "RanNum7.def", "RanRand.def"};
    static const char* const kNum06[8] = {"RanNum0.def", "RanNum1.def", "RanNum2.def", "RanNum3.def", "RanNum4.def",
                                          "RanNum5.def", "RanNum6.def", "RanRand.def"};
    static const int kH32[9] = {32, 32, 32, 32, 32, 32, 32, 32, 32};
    static const int kHB[9] = {32, 24, 24, 32, 32, 32, 32, 32, 32};
    const Row rows[4] = {{kTextHumanOrComputer, kLobbyRmgPlayersLabel, 153, countA.data(), 9, kH32, kNum18},
                         {kTextHumanOrComputerTeams, kLobbyRmgTeamsLabel, 219, countB.data(), 9, kHB, kNum07},
                         {kTextComputerOnly, kLobbyRmgComputersLabel, 285, countC.data(), 9, kH32, kNum07},
                         {kTextComputerOnlyTeams, kLobbyRmgComputerTeamsLabel, 351, countD.data(), 8, kH32, kNum06}};
    for (const Row& r : rows) {
        Own(std::make_unique<TextWidget>(u, 71, r.y - 20, 250, 16, general(r.textLine), "smalfont.fnt", kPrimary, r.textId, 0, 0, kTextKind));
        for (int i = 0; i < r.count; ++i) {
            const bool last = i == r.count - 1;
            // The computer-only teams row has no button for 7 (its "random" sits where the 8 would be).
            const int bx = last ? 326 : 70 + 32 * i;
            r.buttons[i] = new Button(u, bx, r.y, last ? 55 : 30, r.heights[i], r.textId + 1 + i, r.names[i], 0, 1, false, 0, 2);
        }
        for (int i = 0; i < r.count; ++i) {
            r.buttons[i]->highlightedFrame = 2;
            r.buttons[i]->disabledFrame = 1;
            Own(std::unique_ptr<Button>(r.buttons[i]));
        }
    }
    Own(std::make_unique<TextWidget>(u, 71, 398, 105, 16, general(kTextWater), "smalfont.fnt", kPrimary, int(kLobbyRmgWaterLabel), 0, 0, kTextKind));
    static const char* const kWater[4] = {"RanNone.def", "RanNorm.def", "RanIsld.def", "RanRand.def"};
    static const char* const kStrength[4] = {"RanWeak.def", "RanNorm.def", "RanStrg.def", "RanRand.def"};
    static const int kX4[4] = {70, 155, 240, 326};
    for (int i = 0; i < 4; ++i)
        water[size_t(i)] = new Button(u, kX4[i], 419, i == 3 ? 55 : 83, 32, kLobbyRmgWaterFirst + i, kWater[i], 0, 1, false, 0, 2);
    for (Button* b : water) {
        b->highlightedFrame = 2;
        b->disabledFrame = 1;
        Own(std::unique_ptr<Button>(b));
    }
    Own(std::make_unique<TextWidget>(u, 71, 465, 105, 16, general(kTextMonsterStrength), "smalfont.fnt", kPrimary, int(kLobbyRmgMonstersLabel), 0, 0, kTextKind));
    for (int i = 0; i < 4; ++i)
        strength[size_t(i)] = new Button(u, kX4[i], 485, i == 3 ? 55 : 83, 32, kLobbyRmgMonstersFirst + i, kStrength[i], 0, 1, false, 0, 2);
    for (Button* b : strength) {
        b->highlightedFrame = 2;
        b->disabledFrame = 1;
        Own(std::unique_ptr<Button>(b));
    }
    Own(std::make_unique<Button>(u, 57, 535, 337, 40, int(kLobbyRmgShowMaps), "RanShow.def", 0, 1, false, 0, kButtonStyle));
}

void LobbyWindow::SetupNewGameMode() {
    LobbyGame& l = lobby;
    l.setup[setup::kTurnDuration] = 10;
    durationIndex = 10;
    if (l.remoteOn) {
        JoinNetworkLobby();
    } else if (l.netProtocol == 3) {
        SeatHotSeatPlayers();
    } else {
        l.thisDpid = 1;
        std::memset(l.thisName, 0, sizeof l.thisName);
        std::strncpy(l.thisName, l.networkDefaultName.c_str(), sizeof l.thisName - 1);
        l.thisVersion = l.videoGameState;
        SetNewPlayerSlot(l.thisName, l.thisDpid, l.thisVersion);
    }
    if (IsHost()) {
        GetHeaders(headersA);
        scenarioOptionsStarted = true;
        HighlightFile(l.mapFileName);
        SetCurrentMap(currentMap, false);
    }
}

// The network arm of setupNewGameMode GOG 0x57f740 / setupLoadGameMode GOG 0x57f330: the description's label hidden;
// the host seats itself; a client resets the scenario (setupOrigData), tells everyone it came (CNewPlayerMsg with the
// game's version) and seats the session's players that have player data (CNetPlayerInfo(name, id): the edition as
// the version).
// not ported (the host's): CDPlay::enumPlayers GOG 0x4976e0, CDPlay::getPlayerData GOG 0x497300
void LobbyWindow::JoinNetworkLobby() {
    LobbyGame& l = lobby;
    Hide(GetWidget(105));
    if (IsHost()) {
        SetNewPlayerSlot(l.thisName, l.thisDpid, l.thisVersion);
        return;
    }
    SetupOrigDataNow();
    scenarioOptionsStarted = true;
    if (chatShowing) Hide(GetWidget(179));
    // Inlined here: CNetPlayerInfo::CNetPlayerInfo GOG 0x57f720 (CNewPlayerMsg's member, then the player's info
    // copied over it: the three fields below)
    LobbyMsg m(kRsNewPlayer, 0x48);  // CNewPlayerMsg: the player's info at +0x14, the version at +0x34
    m.Put32(0x14, int32_t(l.thisDpid));
    std::memcpy(m.bytes.data() + 0x18, l.thisName, sizeof l.thisName);
    m.Put32(0x30, l.thisVersion);
    m.PutStr(0x34, gameVersion, 20);
    PutNetTags(m);
    Transmit(m, kNetBroadcastDpid, false, true);
    if (!lw.net) return;
    for (const auto& [id, name] : lw.net->PlayersWithData()) SetNewPlayerSlot(name.c_str(), id, l.videoGameState);
}

// game::setupOrigData GOG 0x4bf1a0 over the shared model (map::SetupOrigData / ApplyOrigData), kept for the game.
void LobbyWindow::SetupOrigDataNow() {
    map::NewMapGame& g = lw.Game();
    screens::ScreenWorld& sw = lw.Screens();
    map::OrigData d;
    map::SetupOrigData(g.map.scenario, g.heroes, d, sw.General(12), *lw.heroTables, g.rng);
    map::ApplyOrigData(d, g);
    lobby.origData = d;
    lobby.playerDisabled.fill(0);          // setupOrigData's memset(m_playerDisabled, game +0x1f636)
    lobby.startingHeroOverrides.fill(-1);  // setupOrigData's memset(g_startingHeroOverrides GOG 0x69fb24, -1)
}

// The hot seat's arm of setupNewGameMode GOG 0x57f740 / setupLoadGameMode GOG 0x57f330: the roster's players seated in
// its order (CNetPlayerInfo(name, i + 1) with the edition as the version), this player the first seat's with game
// player 0's name, the roster deleted.
void LobbyWindow::SeatHotSeatPlayers() {
    LobbyGame& l = lobby;
    if (!l.hotSeatMan) {
        lw.Screens().Refuse(__LINE__);  // the original reads through the null g_hotSeatMan
        return;
    }
    for (int i = 0; i < l.hotSeatMan->playerCount; ++i)
        SetNewPlayerSlot(l.hotSeatMan->GetName(i), uint32_t(i + 1), l.videoGameState);
    l.thisDpid = 1;
    std::memset(l.thisName, 0, sizeof l.thisName);
    const std::array<char, 21>& first = lw.Game().players[0].name;
    std::memcpy(l.thisName, first.data(), strnlen(first.data(), first.size()));
    l.thisVersion = l.videoGameState;
    l.hotSeatMan.reset();
}

std::array<uint8_t, LobbyWindow::kHandlerRunSize> LobbyWindow::HandlerBytes() const {
    std::array<uint8_t, kHandlerRunSize> b{};
    size_t at = 0;
    for (const auto* list : {&humanPlayers, &computerPlayers})
        for (const LobbyPlayer& p : *list) std::memcpy(b.data() + at, &p, sizeof p), at += sizeof p;
    for (int32_t v : {int32_t(playersPlayerPos), int32_t(playersCount), int32_t(playersUnused), int32_t(playersAssignedPos)})
        std::memcpy(b.data() + at, &v, sizeof v), at += sizeof v;
    return b;
}

void LobbyWindow::SetHandlerBytes(const std::array<uint8_t, kHandlerRunSize>& b) {
    size_t at = 0;
    for (auto* list : {&humanPlayers, &computerPlayers})
        for (LobbyPlayer& p : *list) std::memcpy(&p, b.data() + at, sizeof p), at += sizeof p;
    for (int* v : {&playersPlayerPos, &playersCount, &playersUnused, &playersAssignedPos})
        std::memcpy(v, b.data() + at, sizeof *v), at += sizeof *v;
}

size_t LobbyWindow::HandlerNameAt(const LobbyPlayer& p) const {
    constexpr size_t kNameAt = 4;
    const LobbyPlayer* first = &humanPlayers[0];
    if (&p >= first && &p < first + kNumPlayers) return size_t(&p - first) * sizeof p + kNameAt;
    return size_t(kNumPlayers + (&p - &computerPlayers[0])) * sizeof p + kNameAt;
}

bool LobbyWindow::HandlerStrcpy(LobbyPlayer& p, const char* text) {
    const size_t n = std::strlen(text) + 1;
    if (n <= sizeof p.name) return std::memcpy(p.name, text, n), true;  // within the field
    const size_t at = HandlerNameAt(p);
    if (n > kHandlerRunSize - at) return false;
    std::array<uint8_t, kHandlerRunSize> b = HandlerBytes();
    std::memcpy(b.data() + at, text, n);
    SetHandlerBytes(b);
    return true;
}

std::string LobbyWindow::HandlerName(const LobbyPlayer& p) const {
    const size_t field = strnlen(p.name, sizeof p.name);
    if (field < sizeof p.name) return std::string(p.name, field);
    const std::array<uint8_t, kHandlerRunSize> b = HandlerBytes();
    const size_t at = HandlerNameAt(p);
    const size_t n = strnlen(reinterpret_cast<const char*>(b.data() + at), kHandlerRunSize - at);
    if (at + n == kHandlerRunSize) lw.Screens().Refuse(__LINE__);  // on into the window's next fields
    return std::string(reinterpret_cast<const char*>(b.data() + at), n);
}

bool LobbyWindow::AddNewPlayer(const char* name, uint32_t dpid, int32_t version) {
    if (playersCount >= kNumPlayers) return false;
    for (const LobbyPlayer& p : humanPlayers)
        if (p.dpid == dpid) return true;
    for (LobbyPlayer& p : humanPlayers)
        if (p.dpid == 0) {
            p.dpid = 0;
            p.playerPos = p.townIndex = p.heroIndex = -1;
            // GF-F02: strcpy(record + 4, netPlayer->m_name) with no bound. Up to 23 characters the name stays whole in
            // the 24-byte field (the bytes after its NUL keep the record's old ones). From 24 the copy runs over the
            // version (rewritten below), then heroIndex, townIndex and the record fields after them, the next records
            // and the counters (m_playersCount: a later addNewPlayer may stop at its test). Past the counters (the
            // window's next fields): refused.
            if (!HandlerStrcpy(p, name)) {
                lw.Screens().Refuse(__LINE__);
                return false;
            }
            p.dpid = dpid;
            p.version = version;
            return true;
        }
    return false;
}

bool LobbyRecordedHero(const LobbyPlayer& p, int32_t& hero) {
    if (p.heroIndex < 0) {
        hero = -1;
        return true;
    }
    constexpr size_t kHeroesAt = 0x2c;
    const size_t at = kHeroesAt + 4 * size_t(p.heroIndex);
    if (at + 4 > sizeof(LobbyPlayer)) return false;
    std::memcpy(&hero, reinterpret_cast<const uint8_t*>(&p) + at, 4);
    return true;
}

int CommonGameVersion(const LobbyPlayer* players, int count, int* refusedLine) {
    static const uint8_t kFeatures[4] = {1, 3, 5, 15};  // g_gameContextFeatures 0x699240
    // A joining player's version (an int32 of its CNewPlayerUpdateMsg, unchecked) below 0 reads the .bss dwords before
    // the table, all set once by static constructors (QR1-T4): -1 the g_videoGameState reference cell (0x69923c, the
    // address 0x67f554), -2..-12 and -13..-22 two copies of kb's ten terrain masks 1 << K (slots K = 7, 9, 0, 3, 5,
    // 4, 6, 8, 2, 1 upwards, the second with an unreferenced dword at -7). Only the low four bits matter (the features
    // are a bitset<4>). GF-F08, past the table: 4 the dword the static initializer GOG 0x4ed110 sets to 0x80, 5
    // g_waitDialogActive (0x699254: 1 only while a wait box runs, which never handles a join), 6 and 7 g_nullSample2
    // (0x699258: two NULL pointers, kb's earlySetup clears them): no feature bit, so the original's bitset::test(-1)
    // throws (the refusal below). -7, below -22 and from 8 (g_mouseManager, a heap pointer, and the run-time globals
    // after it): refused.
    static const int8_t kFeaturesBelow[22] = {4, 2, 4, 0, 0, 0, -1, 0, 8, 1, 0, 0, 2, 4, 0, 0, 0, 0, 8, 1, 0, 0};
    static const uint8_t kFeaturesPast[4] = {0x80 & 0xf, 0, 0, 0};  // versions 4..7
    uint8_t features = 15;
    for (int i = 0; i < count; ++i) {
        const LobbyPlayer& p = players[i];
        if (!p.dpid) continue;
        int8_t f = -1;
        if (p.version >= 0 && p.version <= 3)
            f = int8_t(kFeatures[p.version]);
        else if (p.version < 0 && p.version >= -22)
            f = kFeaturesBelow[-p.version - 1];
        else if (p.version >= 4 && p.version <= 7)
            f = int8_t(kFeaturesPast[p.version - 4]);
        if (f < 0) {
            if (refusedLine && !*refusedLine) *refusedLine = __LINE__;  // past the table: unknown memory
            continue;
        }
        features &= uint8_t(f);
    }
    int level = 3;
    while (level >= 0 && !(features & (1 << level))) --level;
    if (level < 0 && refusedLine && !*refusedLine) *refusedLine = __LINE__;  // bitset::test(-1) throws out_of_range
    return level;
}

int LobbyWindow::GetCommonGameVersion() {
    int refused = 0;
    const int level = CommonGameVersion(humanPlayers.data(), int(humanPlayers.size()), &refused);
    if (refused) lw.Screens().Refuse(refused);
    return level;
}

void LobbyWindow::SetNewPlayerSlot(const char* name, uint32_t dpid, int32_t version) {
    AddNewPlayer(name, dpid, version);
    const int level = GetCommonGameVersion();
    if (level == commonGameVersion) return;
    commonGameVersion = level;
    // A player of another edition joined: the random setup rebuilt, the advanced options closed when the map or save
    // needs an edition not all have, and without Armageddon's Blade the Conflux towns turned neutral.
    static const uint8_t kFeatures[4] = {1, 3, 5, 15};  // g_gameContextFeatures
    if (randomMapSelected) RebuildRandomMapPlayerSetup();
    if (!inAdvancedOptions) return;
    if (loadMode) {
        const SelectionHeader& cur = CurrentHeader();
        const int required = cur.gameVersion == 2 ? 2 : cur.gameVersion == 1 ? 1 : 0;
        if (!((kFeatures[commonGameVersion & 3] >> required) & 1)) TurnOffAdvancedOptions();
        return;
    }
    if (!randomMapSelected) {
        const int32_t v = lw.Game().map.header.Version();
        const int required = v > kAB ? 2 : v > kRoE ? 1 : 0;
        if (!((kFeatures[commonGameVersion & 3] >> required) & 1)) TurnOffAdvancedOptions();
    }
    if (!inAdvancedOptions || commonGameVersion != 0) return;
    for (int pos = 0; pos < kNumPlayers; ++pos)
        if (int8_t(lobby.setup[setup::kPlayerPos + size_t(pos)]) >= 0) {
            LobbyPlayer& player = PlayerOrComputer(pos);
            // covers: getAlignmentCount GOG 0x5132b0 via GetDisplayTown -> HasMultipleTowns -> HasMultipleTowns -> AlignmentCount
            if (GetDisplayTown(pos) == 8) {  // TOWN_CONFLUX
                player.townIndex = -1;
                UpdateTown(pos, player.townIndex, false);
            }
        }
}

// TSingleSelectionWindow::isHost GOG 0x58adf0: !g_remoteOn || g_dPlay->isHost().
// not ported (the host's): CDPlay::isHost GOG 0x496cb0
bool LobbyWindow::IsHost() const {
    if (!lobby.remoteOn) return true;
    return lw.net && lw.net->DPlayIsHost();
}

LobbyPlayer* LobbyWindow::GetPlayerInPos(int pos) {
    for (LobbyPlayer& p : humanPlayers)
        if (p.playerPos == pos) return &p;
    return nullptr;
}

LobbyPlayer* LobbyWindow::GetThisPlayer() {
    if (lobby.netProtocol == kNetHotSeat) return &humanPlayers[0];
    for (LobbyPlayer& p : humanPlayers)
        if (p.dpid == lobby.thisDpid) return &p;
    return nullptr;
}

// TSingleSelectionWindow::hasMultipleTowns GOG 0x58ce70: false for a random alignment, else whether the slot's legal
// towns (the low 16 bits) hold more than one.
bool HasMultipleTowns(const map::MapHeader& h, int gamePos) {
    const size_t slot = hdr::kSlots + hdr::kSlotSize * size_t(gamePos);
    if (h.U8(slot + 0x0a)) return false;
    return AlignmentCount(h.U16(slot + hdr::kLegalAlignments)) > 1;  // getAlignmentCount GOG 0x5132b0
}

bool LobbyWindow::HasMultipleTowns(int gamePos) { return menu::HasMultipleTowns(lw.Game().map.header, gamePos); }

int LobbyWindow::GetDisplayTown(int gamePos) {
    LobbyPlayer* player = GetPlayerInPos(gamePos);
    if (!player) player = &computerPlayers[size_t(gamePos)];
    const map::MapHeader& h = lw.Game().map.header;
    const size_t slot = hdr::kSlots + hdr::kSlotSize * size_t(gamePos);
    const int legal = h.U16(slot + hdr::kLegalAlignments);
    const bool randomAlignment = h.U8(slot + 0x0a) != 0;
    if (randomAlignment || HasMultipleTowns(gamePos)) return player->townIndex;
    return PickAlignment(lw.Game().rng, legal, true);
}

void LobbyWindow::GetHeaders(std::vector<SelectionHeader>& headers) {
    const std::string dir = OpenFolderDir(randomMapMode ? "random_maps" : (loadMode || saveMode) ? "games" : "maps");
    // g_fileSpec[getFileSpecNbr()] (inlined, GOG 0x582bb3): in a tutorial game (g_game->m_isTutorial) the new game's
    // "*.tut" and the load / save windows' "*.tgm" (the save window opened in the tutorial lists its saves; the new
    // game's arm is unreachable: every TSingleSelectionWindow(0) clears the flag first); else the maps or the saves,
    // the campaign mode's list one further. (UI round 11: the tutorial was refused before.)
    static const char* const kFileSpec[5] = {"*.h3m", "*.gm?", "*.cgm", "*.tut", "*.tgm"};
    const int spec = lw.Screens().game->tutorial ? (loadMode || saveMode ? 4 : 3)
                                                 : (loadMode || saveMode ? 1 : 0) + (lobby.selectionCampaignMode ? 1 : 0);
    std::vector<std::string> names = lw.host->FindFiles(dir, kFileSpec[spec]);
    // The original's array of 5000 _finddata_t overflows; HD.Fix.Crit.MapsOver5000 grows it as the files come
    // (0x582e3b, 0x582ee1, 0x582efd, 0x582ff1, 0x583053).
    if (names.size() > kOriginalMaxFiles) {
        if (mod::Current().hd.fixMapsOver5000) mod::NoteChange("HD.Fix.Crit.MapsOver5000");
        else lw.Screens().Refuse(__LINE__);
    }
    headers.clear();
    // GameSelectionHeadersStruct's constructor is temp's members:
    // Inlined here: NewSMapHeader::NewSMapHeader GOG 0x45a7a0 (SelectionHeader's MapHeader)
    // Inlined here: SGameSetupOptions::SGameSetupOptions GOG 0x45ac20 (SelectionHeader's setup: DefaultSetup)
    // Inlined here: SavedGameHeader::SavedGameHeader GOG 0x4bc0e0 (a null saved header stands for the constructor's)
    SelectionHeader temp;
    AddFolderRows(dir, temp, headers);
    for (const std::string& n : names) {
        if (GetHeader(dir, n, temp) == 0)
            if (!IsMultiPlayer() || temp.header.U8(hdr::kMaxHumans) >= 2) headers.push_back(temp);
    }
    SetMapHeaders(headers);
}

void LobbyWindow::SetMapHeaders(const std::vector<SelectionHeader>& list) {
    selectionHeaders = list;
    currentMap = 0;
    if (selectionHeaders.empty() && loadMode) lobby.notifyNoSaved = true;
    sortDirection = 0;
    sortWhich = 1;
    SortMaps(2, false, false);
    if (!selectionHeaders.empty()) {
        fileSlider->SetResolution(int(selectionHeaders.size()) - lobby.visibleRows + 1);
        const bool b = HighlightFile(saveMode || loadMode ? lobby.newGameFileName : lobby.mapFileName);
        if (saveMode && !b) {
            currentMap = -1;
            RestoreGameHeaders();
        } else {
            SetCurrentMap(FoldersOn() ? FolderRow() : currentMap, false);
            lobby.lastDiff = SetupI8(selectionHeaders[size_t(currentMap)].setup, setup::kDifficulty);
            UpdateGameVars();
        }
    }
    receivedMaps = true;
}

int LobbyWindow::GetHeader(const std::string& dir, const std::string& filename, SelectionHeader& h) {
    LobbyGame& l = lobby;
    map::NewMapGame& g = lw.Game();
    screens::ScreenWorld& sw = lw.Screens();
    // strcpy into the setup's path (100) and file name (251): longer names run on into the next fields.
    // (A deep folder of saves under HD: its path is not used again, ours is cut.)
    if ((dir.size() >= setup::kPathSize && !FoldersOn()) || filename.size() >= setup::kFilenameSize) sw.Refuse(__LINE__);
    std::memset(l.setup.data() + setup::kPath, 0, 0);  // the bytes after the terminator stay
    std::memcpy(l.setup.data() + setup::kPath, dir.c_str(), std::min(dir.size() + 1, setup::kPathSize));
    std::memcpy(l.setup.data() + setup::kFilename, filename.c_str(), std::min(filename.size() + 1, setup::kFilenameSize));
    l.setup[setup::kFileInitialized] = 0;
    if (!saveMode) {
        map::OrigData d;
        map::SetupOrigData(g.map.scenario, g.heroes, d, sw.General(12), *lw.heroTables, g.rng);
        map::ApplyOrigData(d, g);
        l.origData = d;
        l.playerDisabled.fill(0);  // setupOrigData's memset(m_playerDisabled)
    }
    if (loadMode || saveMode) {
        // SavedGameHeader::load(0): games\<the setup's file name>.
        // The original's load reads the header only. Ours unpacks the file's beginning, and the whole file when the
        // header asked for more than that holds.
        constexpr size_t kHeaderPart = 0x8000;
        save::SaveGameState saved;
        save::LoadReadContext c;
        const std::shared_ptr<const SavedRowHeader> previous = h.saved;
        int result = 0;
        for (size_t most : {kHeaderPart, size_t(SIZE_MAX)}) {
            std::vector<uint8_t> data;
            size_t errorAt = SIZE_MAX;
            if (dir == kFolderRowDir) data = l.folders.saveFile;  // HD's own saved game that stands for a folder
            else if (!lw.host->ReadGz(dir, filename, data, &errorAt, most)) return 1;
            saved = save::NewSavedGameHeader();
            c = save::LoadReadContext();
            c.forcedBinkLow = l.videoGameState == 2;
            c.streamErrorAt = errorAt;
            // A header tail cut short keeps the previous file's dead and human flags (GF-IO-14; ReadHeaderTailLoaded).
            if (previous) {
                c.previousDead = &previous->isDead;
                c.previousHuman = &previous->human;
            }
            result = save::LoadSavedGameHeader(data.data(), data.size(), saved, c, nullptr);
            if (!c.pastEnd || data.size() < most) break;  // the header is whole, or the file is
        }
        if (result == save::kNotReproduced) sw.Refuse(__LINE__);
        if (result != 0) return 1;
        h.header = saved.mapInfo;
        h.setup = saved.setupOptions;
        // load(0) copies the opened name into the setup's file name.
        std::memcpy(h.setup.data() + setup::kFilename, filename.c_str(), std::min(filename.size() + 1, setup::kFilenameSize));
        h.savedVersion = c.version;
        h.gameVersion = saved.mapKind;
        h.campaignGame = saved.campaign != 0;
        h.campaign = saved.campaignInfo.bigCampaignIndex;
        h.deadPlayer = saved.isDead;
        for (int i = 0; i < kNumPlayers; ++i) h.humanPlayer[size_t(i)] = int32_t(c.humanFlags[size_t(i)]);
        // getHeaders reads every save into one stack row: SavedGameHeader::load runs over the previous file's header.
        // A save without a campaign leaves the row's SCampaign as it was; the legacy record (below version 28)
        // resize(2)s the artifact pools (pools 0 and 1 keep the previous file's artifacts) and does not touch the
        // list at +0x6c. (A network row serializes them; cov13.)
        if (const std::shared_ptr<const SavedRowHeader> prev = h.saved) {
            if (saved.campaign == 0) {
                saved.campaignInfo = prev->campaignInfo;
            } else if (c.version < 28) {
                const save::CampaignInfo& p = prev->campaignInfo;
                for (size_t k = 0; k < saved.campaignInfo.crossover.size() && k < 2; ++k)
                    saved.campaignInfo.crossover[k].artifacts =
                        k < p.crossover.size() ? p.crossover[k].artifacts : std::vector<game::HeroArtifact>{};
                saved.campaignInfo.i6c = p.i6c;
            }
        }
        {  // the whole saved header (a network row serializes it)
            auto sh = std::make_shared<SavedRowHeader>();
            sh->campaign = saved.campaign, sh->mapKind = saved.mapKind, sh->headerStack = saved.headerStack;
            // load(0) copied the opened name into the saved header's own setup; the row's setup is a copy of it.
            sh->mapInfo = saved.mapInfo, sh->setupOptions = h.setup, sh->campaignInfo = saved.campaignInfo;
            sh->saveName = saved.saveName, sh->nameBuffer = saved.nameBuffer, sh->f1f454 = saved.f1f454;
            sh->f1f635 = saved.f1f635, sh->isDead = saved.isDead, sh->human = c.humanFlags;
            sh->currentPlayer = saved.currentPlayer;
            h.saved = sh;
        }
    } else {
        // HD's patch of the argument at 0x5834e8: the difficulty of the last game.
        const bool kept = mod::Current().hd.scenarioSetup;
        if (kept) LoadHdSetup();
        InitNewGame(lw, kept ? lobby.hdSetup.Get(HdScenarioSetup::kDifficulty, kDefaultDifficulty) : 1, 0);
        if (!l.setup[setup::kFileInitialized]) return 1;
        h.header = g.map.header;
        h.setup = l.setup;
    }
    std::copy(g.map.scenario.heroOwner.begin(), g.map.scenario.heroOwner.end(), h.heroAvailability.begin());
    std::strncpy(h.title.data(), h.header.name.c_str(), h.title.size() - 1);
    std::strncpy(h.description.data(), h.header.description.c_str(), h.description.size() - 1);
    if (dir != kFolderRowDir) lw.host->FileTime(dir, filename, h.fileTime);
    if (!loadMode && !saveMode) {
        const int32_t v = mod::SodSpEditionVersion(h.header.Version());  // SoD_SP's LoHook 0x5836da
        if (v == kSoD || v == kRoE || v == kAB) {
            if (h.header.U8(hdr::kIsPlayable)) return 0;
            std::strcpy(h.description.data(), sw.General(kTextMapNotPlayable));
        } else {
            h.header.SetU8(hdr::kLoss, 0xff);
            h.header.SetU8(hdr::kVictory, 0xff);
            h.header.SetU8(hdr::kDifficulty, 0);
            std::strcpy(h.title.data(), sw.General(kTextOldMapFormat));
            std::strcpy(h.description.data(), sw.General(kTextMapFormatOutdated));
        }
        return 0;
    }
    if (h.savedVersion < 25 && (h.savedVersion < 16 || h.savedVersion > 18)) {
        std::strcpy(h.title.data(), sw.General(kTextOldMapFormat));
        std::strcpy(h.description.data(), sw.General(kTextMapDataInvalid));
    }
    const char* autosave = sw.General(kTextAutosave);
    if (_strnicmp(reinterpret_cast<const char*>(h.setup.data() + setup::kFilename), autosave, std::strlen(autosave)) == 0)
        std::strcpy(h.title.data(), autosave);
    return 0;
}

// sortMaps GOG 0x585050's std::sort arms: VC6's _Sort_0 (combat::Vc6Sort) with TSortMapsByName GOG 0x5903b0,
// TSortMapsBySize, TSortMapsByVersion GOG 0x590e00 (the name's comparator on a tie), TSortMapsByPlayers GOG 0x591190,
// TSortMapsByVictory GOG 0x591cb0, TSortMapsByLoss GOG 0x592030.
void SortSelectionHeaders(std::vector<SelectionHeader>& src, int how, bool dir, bool net) {
    auto byName = [dir, net](const SelectionHeader& a, const SelectionHeader& b) {
        const char* sa = a.title.data();
        const char* sb = b.title.data();
        char nameA[256] = " ", nameB[256] = " ";
        if (net) {
            sa = reinterpret_cast<const char*>(a.setup.data() + setup::kFilename);
            sb = reinterpret_cast<const char*>(b.setup.data() + setup::kFilename);
            if (_strnicmp(sa, "AUTOSAVE.", 9) == 0) {
                std::strncat(nameA, sa, 250);
                sa = nameA;
            }
            if (_strnicmp(sb, "AUTOSAVE.", 9) == 0) {
                std::strncat(nameB, sb, 250);
                sb = nameB;
            }
        }
        return dir ? _stricmp(sb, sa) < 0 : _stricmp(sa, sb) < 0;
    };
    auto byInt = [dir](int a, int b) { return dir ? b < a : a < b; };
    switch (how) {
    case 0: combat::Vc6Sort(src, byName); break;
    case 3:
        combat::Vc6Sort(src, [&](const SelectionHeader& a, const SelectionHeader& b) {
            return byInt(a.header.U8(hdr::kNumPlayers) * 10 + a.header.U8(hdr::kMaxHumans),
                         b.header.U8(hdr::kNumPlayers) * 10 + b.header.U8(hdr::kMaxHumans));
        });
        break;
    case 2:
        combat::Vc6Sort(src, [&](const SelectionHeader& a, const SelectionHeader& b) {
            if (a.header.Version() == b.header.Version()) return byName(a, b);
            return byInt(a.header.Version(), b.header.Version());
        });
        break;
    case 1:
        combat::Vc6Sort(src, [&](const SelectionHeader& a, const SelectionHeader& b) {
            return byInt(a.header.Size(), b.header.Size());
        });
        break;
    case 4:
        combat::Vc6Sort(src, [&](const SelectionHeader& a, const SelectionHeader& b) {
            return byInt(int8_t(a.header.U8(hdr::kVictory)), int8_t(b.header.U8(hdr::kVictory)));
        });
        break;
    case 5:
        combat::Vc6Sort(src, [&](const SelectionHeader& a, const SelectionHeader& b) {
            return byInt(int8_t(a.header.U8(hdr::kLoss)), int8_t(b.header.U8(hdr::kLoss)));
        });
        break;
    default: break;
    }
}

void LobbyWindow::SortMaps(int how, bool sendSortMsg, bool update) {
    std::vector<SelectionHeader>& src = randomMapMode ? transferHeaders : headersA;
    currentIndex = 0;
    currentMap = 0;
    SortSelectionHeaders(src, how, sortDirection != 0, saveMode || loadMode);
    selectionHeaders.clear();
    const bool folders = FoldersOn();  // their rows stay whatever size is chosen (HD's LoHooks 0x5854be, 0x586103)
    for (const SelectionHeader& h : src)
        if (mapSizeFilter == 0 || mapSizeFilter == h.header.Size() || (folders && FolderName(h))) selectionHeaders.push_back(h);
    if (lobby.remoteOn && IsHost() && sendSortMsg) {  // CSortMapsMsg to everyone
        LobbyMsg m(kRsSortMaps, 0x1c);
        m.Put32(0x14, how);
        m.Put32(0x18, sortDirection);
        Transmit(m, kNetBroadcastDpid, false, true);
    }
    if (!selectionHeaders.empty()) UpdateGameVars();
    fileSlider->SetState(currentIndex);
    if (update) {
        DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
        Update();
    }
}

bool LobbyWindow::HighlightFile(const std::string& filename) {
    if (FoldersOn()) return HighlightFolderRow();
    const size_t len = filename.size();
    for (size_t i = 0; i < selectionHeaders.size(); ++i) {
        const char* f = reinterpret_cast<const char*>(selectionHeaders[i].setup.data() + setup::kFilename);
        if (_strnicmp(filename.c_str(), f, len) == 0) {
            currentIndex = int(i);
            currentMap = int(i);
            if (i + size_t(lobby.visibleRows) > selectionHeaders.size())
                currentIndex = int(selectionHeaders.size()) - lobby.visibleRows;
            if (currentIndex < 0) currentIndex = 0;
            fileSlider->SetState(currentIndex);
            return true;
        }
    }
    return false;
}

void LobbyWindow::ApplyHeaderToGame(const SelectionHeader& h) {
    map::NewMapGame& g = lw.Game();
    // The random setup's uninitialized bytes outlive it: a header read later over the game's (getHeader of the generated
    // map) keeps the bytes its version does not read.
    if ((&h == &localHeader && localHeaderUndefined) || h.loadedHeader) lobby.headerUndefined = true;
    lobby.setup = h.setup;
    lw.host->GameSetupWritten();
    std::copy(h.heroAvailability.begin(), h.heroAvailability.end(), g.map.scenario.heroOwner.begin());
    // NewSMapHeader::assignData: CMapHeaderData (the first 0x2d0 bytes with its containers) and the row's title and
    // description; the allowed heroes (+0x2f0) stay those of the last header read (getHeaders' last file).
    map::MapHeader& gh = g.map.header;
    std::copy(h.header.raw.begin(), h.header.raw.begin() + 0x2d0, gh.raw.begin());
    gh.placeholders = h.header.placeholders;
    gh.slotHeroes = h.header.slotHeroes;
    gh.customHeroes = h.header.customHeroes;
    g.map.header.name = HeaderTitle(h);
    g.map.header.description = CStr(h.description.data(), h.description.size());
    lobby.setup[setup::kTurnDuration] = uint8_t(durationIndex);
    lobby.setup[setup::kDifficulty] = uint8_t(lobby.lastDiff);
    // HD's setText (0x010b7240): a folder's mark is not shown.
    descriptionWidget->SetText(FoldersOn() && FolderName(h) ? "" : h.description.data());
}

void LobbyWindow::UpdateGameVars() {
    if (selectionHeaders.empty()) return;
    if (randomMapSelected) {
        ApplyHeaderToGame(localHeader);
        return;
    }
    if (currentMap == -1) {
        if (saveMode) {
            RestoreGameHeaders();
            durationIndex = SetupI8(lobby.setup, setup::kTurnDuration);
            lobby.lastDiff = SetupI8(lobby.setup, setup::kDifficulty);
        }
        return;
    }
    if (selectionHeaders.size() < size_t(unsigned(currentMap))) return;
    if (size_t(currentMap) >= selectionHeaders.size()) {
        lw.Screens().Refuse(__LINE__);  // the row one past the end (the original's check lets size() through)
        return;
    }
    ApplyHeaderToGame(selectionHeaders[size_t(currentMap)]);
    if (lobby.selectionCampaignMode) lobby.setup[setup::kTurnDuration] = 10;
    if (loadMode) {
        const SelectionHeader& h = selectionHeaders[size_t(currentMap)];
        lobby.playerDisabled = h.deadPlayer;
        lobby.wasHuman = h.humanPlayer;
    }
}

// CNetPlayerHandler::getUnassignedPlayerPos (inlined): the first human seat record without a seat.
int LobbyWindow::GetUnassignedPlayerPos() const {
    for (int i = 0; i < kNumPlayers; ++i)
        if (humanPlayers[size_t(i)].dpid && humanPlayers[size_t(i)].playerPos == -1) return i;
    return -1;
}

// CNetPlayerHandler::setNextPlayer GOG 0x577ae0: a click on a seat's flag in the hot seat moves the next human (in
// colour order after the seat's current one, else from the first unseated one) onto it; the seat's player is lifted
// off. A second click on the same seat first gives the previous seat back. The original writes through a null player
// there (no seated player): refused.
bool LobbyWindow::SetNextPlayer(int pos) {
    LobbyPlayer* player = GetPlayerInPos(pos);
    int start = GetUnassignedPlayerPos();
    if (start == -1) start = 0;
    if (player) {
        start = player->color + 1;
        player->playerPos = -1;
    }
    if (pos == playersPlayerPos) {
        if (playersAssignedPos != -1) {
            if (!player) {
                lw.Screens().Refuse(__LINE__);
                return true;
            }
            player->playerPos = playersAssignedPos;
            playersAssignedPos = -1;
        }
    } else {
        playersPlayerPos = pos;
        playersUnused = -1;
        playersAssignedPos = -1;
    }
    if (start >= kNumPlayers) {
        if (!player) {
            lw.Screens().Refuse(__LINE__);
            return true;
        }
        player->playerPos = -1;
        return true;
    }
    for (int i = start; i < kNumPlayers; ++i) {
        LobbyPlayer& p = humanPlayers[size_t(i)];
        if (p.dpid) {
            playersAssignedPos = p.playerPos;
            p.playerPos = pos;
            if (HdChoosesSeats()) return true;  // LoHook 0x577f21: the town and the hero stay
            p.heroIndex = -1;
            p.townIndex = -1;
            return true;
        }
    }
    return true;
}

void LobbyWindow::SetHumanSlot() {
    if (saveMode) return;
    UpdateGameVars();
    map::MapHeader& mp = lw.Game().map.header;
    auto slot = [&](int i, size_t field) { return hdr::kSlots + hdr::kSlotSize * size_t(i) + field; };
    for (int i = 0; i < kNumPlayers; ++i) {
        humanPlayers[size_t(i)].playerPos = -1;
        if (loadMode && lobby.playerDisabled[size_t(i)]) mp.SetU8(slot(i, hdr::kCanBeHuman), 0);
    }
    if (IsMultiPlayer()) {
        // Every seat a human may take gets the next unseated player (the load mode first gives the save's human seats).
        if (loadMode) {
            for (int i = 0; i < kNumPlayers; ++i) {
                if (lobby.wasHuman[size_t(i)] && mp.U8(slot(i, hdr::kCanBeHuman))) {
                    const int freePlayer = GetUnassignedPlayerPos();
                    if (freePlayer == -1) break;
                    humanPlayers[size_t(freePlayer)].playerPos = i;
                }
            }
            for (int i = 0; i < kNumPlayers; ++i) {
                if (mp.U8(slot(i, hdr::kCanBeHuman)) && !GetPlayerInPos(i)) {
                    const int freePlayer = GetUnassignedPlayerPos();
                    if (freePlayer == -1) return;
                    humanPlayers[size_t(freePlayer)].playerPos = i;
                }
            }
        } else {
            for (int i = 0; i < kNumPlayers; ++i) {
                if (mp.U8(slot(i, hdr::kCanBeHuman))) {
                    const int freePlayer = GetUnassignedPlayerPos();
                    if (freePlayer == -1) return;
                    humanPlayers[size_t(freePlayer)].playerPos = i;
                }
            }
        }
        return;
    }
    int x;
    for (x = 0; x < kNumPlayers; ++x)
        if (mp.U8(slot(x, hdr::kCanBeHuman)) && !mp.U8(slot(x, hdr::kCanBeComputer))) break;
    if (x < kNumPlayers) {
        for (int q = x; q < kNumPlayers; ++q) {
            mp.SetU8(slot(q, hdr::kCanBeHuman), 0);
            mp.SetU8(slot(q, hdr::kCanBeComputer), 1);
        }
        if (IsHost() && !selectionHeaders.empty())
            if (LobbyPlayer* p = GetThisPlayer()) {
                p->playerPos = x;
                const SelectionHeader& h = randomMapSelected ? localHeader : selectionHeaders[size_t(currentMap)];
                p->townIndex = SetupI32(h.setup, setup::kAlignment + 4 * size_t(x));
            }
        return;
    }
    for (x = 0; x < kNumPlayers; ++x)
        if (mp.U8(slot(x, hdr::kCanBeHuman))) break;
    if (x < kNumPlayers) {
        if (IsHost())
            if (LobbyPlayer* p = GetThisPlayer()) p->playerPos = x;
        return;
    }
    for (x = 0; x < kNumPlayers; ++x)
        if (mp.U8(slot(x, hdr::kCanBeHuman)) || mp.U8(slot(x, hdr::kCanBeComputer))) break;
    if (x < kNumPlayers) {
        mp.SetU8(slot(x, hdr::kCanBeComputer), 0);
        if (IsHost())
            if (LobbyPlayer* p = GetThisPlayer()) p->playerPos = x;
        return;
    }
    if (LobbyPlayer* p = GetThisPlayer()) p->playerPos = -1;
}

void LobbyWindow::MakeHeroFilter() {
    if (saveMode) return;
    map::NewMapGame& g = lw.Game();
    // The classes of each town (TOWN_* -> the might and magic classes).
    static const int kClasses[9][2] = {{0, 1}, {2, 3}, {4, 5}, {6, 7}, {8, 9}, {10, 11}, {12, 13}, {14, 15}, {16, 17}};
    // HD+ goes over the seats once more for the computers' records, seated or not (LoHooks 0x583b90, 0x583bb5, 0x583de6).
    const int seats = mod::Current().hd.computerHeroes ? 2 * kNumPlayers : kNumPlayers;
    for (int n = 0; n < seats; ++n) {
        const int i = n % kNumPlayers;
        const bool computers = n >= kNumPlayers;
        if (!computers && int8_t(lobby.setup[setup::kPlayerPos + size_t(i)]) < 0) continue;
        if (loadMode && lobby.playerDisabled[size_t(i)]) continue;
        LobbyPlayer* player = computers ? &computerPlayers[size_t(i)] : GetPlayerInPos(i);
        if (!player) continue;
        const int town = GetDisplayTown(i);
        if (town == -1) continue;
        const int* classes = town >= 0 && town < 9 ? kClasses[town] : kClasses[0];
        player->availableHeroesCount = 0;
        for (int heroId = 0; heroId < 156; ++heroId) {
            if (int8_t(g.map.scenario.heroOwner[size_t(heroId)]) != -1) continue;
            const int cls = (*lw.heroTables->heroes)[size_t(heroId)].heroClass;
            if (cls != classes[0] && cls != classes[1]) continue;
            auto it = g.map.header.customHeroes.find(heroId);
            if (it != g.map.header.customHeroes.end() && !((it->second.players >> i) & 1)) continue;
            player->availableHeroes[size_t(player->availableHeroesCount++)] = heroId;
            if (player->availableHeroesCount >= 16) break;
        }
    }
}

void LobbyWindow::UpdateAllyEnemyFlags(bool update) {
    if (saveMode || (loadMode && !IsMultiPlayer())) return;
    if (!flagBack->IsSaved()) {
        // Inlined here: CSaveScreen::save GOG 0x557350 (the bitmap's grab at 456, 402)
        flagBack->bitmap.Grab(ui.Screen(), x + TeamsX(), kTeams.y);
        flagBack->x = x + TeamsX();
        flagBack->y = kTeams.y;
        flagBack->saved = true;
    } else if (update) {
        // Inlined here: CSaveScreen::restore GOG 0x557390 (the saved bitmap drawn back)
        flagBack->bitmap.Draw(0, 0, flagBack->bitmap.Width(), flagBack->bitmap.Height(), ui.Screen(), flagBack->x, flagBack->y, false);
    }
    LobbyPlayer* player = GetThisPlayer();
    if (!player) return;
    const int playerPos = player->playerPos;
    PutHdTeams();
    const map::MapHeader& h = lw.Game().map.header;
    // game::onSameTeam(a, b) (game.h): never for a negative seat (an unseated player); else the header's team bytes.
    auto sameTeam = [&](int a, int b) {
        if (a < 0 || b < 0) return false;
        if (a >= 8 || b >= 8) {
            lw.Screens().Refuse(__LINE__);
            return a == b;
        }
        return h.U8(hdr::kTeams + size_t(a)) == h.U8(hdr::kTeams + size_t(b));
    };
    int allies = 0, enemies = 0;
    for (int i = 0; i < kNumPlayers; ++i) {
        GetWidget(i + kLobbyEnemyFlagFirst)->SendMessage(kCmdClearStatus, kCmdClearStatus);
        GetWidget(i + kLobbyAllyFlagFirst)->SendMessage(kCmdClearStatus, kCmdClearStatus);
        if (int8_t(lobby.setup[setup::kPlayerPos + size_t(i)]) < 0) continue;
        if (sameTeam(i, playerPos)) {
            GetWidget(allies + kLobbyAllyFlagFirst)->SendMessage(kCmdSetStatus, kCmdClearStatus);
            GetWidget(allies + kLobbyAllyFlagFirst)->SendMessage(kCmdSetIconFrame, i);
            ++allies;
        } else {
            GetWidget(enemies + kLobbyEnemyFlagFirst)->SendMessage(kCmdSetStatus, kCmdClearStatus);
            GetWidget(enemies + kLobbyEnemyFlagFirst)->SendMessage(kCmdSetIconFrame, i);
            ++enemies;
        }
    }
    if (update) {
        DrawWindow(false, kLobbyAllyFlagFirst, kLobbyEnemyFlagFirst + kNumPlayers - 1);
        DrawWindow(false, 386, 386);
        ui.wm->UpdateScreen(x + TeamsX(), kTeams.y, TeamsW(), kTeams.h);
    }
}

void LobbyWindow::SetCurrentMap(int map, bool update) {
    SetCurrentMapRow(map, update);
    if (FoldersOn()) FolderRowSelected();
    if (!ReplaysShown()) return;
    ReplayRowSelected();
    if (!update) return;
    DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    Update();
}

void LobbyWindow::SetCurrentMapRow(int map, bool update) {
    if (map >= int(selectionHeaders.size())) return;
    Message msg;
    mapChanged = currentMap != map || saveMode;
    currentMap = map;
    const auto sizeFrame = [](int32_t size) { return size == 36 ? 0 : size == 72 ? 1 : size == 108 ? 2 : size == 144 ? 3 : 4; };
    if (map == -1 && !randomMapSelected) {
        if (saveMode) {
            // The game's own header: what the save will hold.
            UpdateGameVars();
            msg.id = kMsgWidget;
            msg.codeY = 189;
            msg.codeX = kCmdSetIconFrame;
            msg.extra = sizeFrame(lw.Game().map.header.Size());
            BroadcastMessage(msg);
            descriptionWidget->SetText(lw.Game().map.header.description.c_str());
        } else {
            descriptionWidget->SetText("");
        }
    } else {
        if (map < 0 && !randomMapSelected) {
            // The list key above the first row with no row selected (an empty filtered list): the original reads
            // m_selectionHeaders[-2] (a crash in the image).
            lw.Screens().Refuse(__LINE__);
            return;
        }
        currentHeaderIndex = map;
        currentHeaderIsLocal = randomMapSelected;
        const SelectionHeader& cur = randomMapSelected ? localHeader : selectionHeaders[size_t(map)];
        if (saveMode) {
            lobby.newGameFileName = CStr(reinterpret_cast<const char*>(cur.setup.data() + setup::kFilename), setup::kFilenameSize);
            StrtokDot(lobby.newGameFileName);
            lobby.lastDiff = SetupI8(cur.setup, setup::kDifficulty);
        } else if (loadMode) {
            lobby.newGameFileName = CStr(reinterpret_cast<const char*>(cur.setup.data() + setup::kFilename), setup::kFilenameSize);
            lobby.lastDiff = SetupI8(cur.setup, setup::kDifficulty);
            durationIndex = SetupI8(cur.setup, setup::kTurnDuration);
            if (durationSlider) durationSlider->SetState(durationIndex);
        } else {
            lobby.mapFileName = CStr(reinterpret_cast<const char*>(cur.setup.data() + setup::kFilename), setup::kFilenameSize);
        }
        UpdateGameVars();
        for (int i = 0; i < kNumPlayers; ++i) {
            humanPlayers[size_t(i)].heroIndex = humanPlayers[size_t(i)].townIndex = -1;
            computerPlayers[size_t(i)].heroIndex = computerPlayers[size_t(i)].townIndex = -1;
        }
        SetHumanSlot();
        MakeHeroFilter();
        if (saveMode) {
            saveGameEdit->SetText(lobby.newGameFileName.c_str());
            saveGameEdit->Draw();
        }
        msg.id = kMsgWidget;
        msg.codeY = 189;
        msg.codeX = kCmdSetIconFrame;
        msg.extra = sizeFrame((randomMapSelected ? localHeader : selectionHeaders[size_t(map)]).header.Size());
        BroadcastMessage(msg);
        if (IsHost()) UpdateAllyEnemyFlags(update);
        if (lobby.remoteOn && !saveMode && IsHost() && !randomMapSelected) {  // CScrollMsg to everyone
            LobbyMsg m(kRsScroll, 0x1c);
            m.Put32(0x14, currentMap);
            m.Put32(0x18, currentIndex);
            Transmit(m, kNetBroadcastDpid, false, true);
        }
    }
    if (IsHost())
        if (Widget* w = GetWidget(kLobbyBegin)) {
            const int32_t v = mod::SodSpEditionVersion(lw.Game().map.header.Version());  // SoD_SP 0x585bd4
            if (!loadMode && !saveMode && v != kSoD && v != kRoE && v != kAB)
                w->Enable(false);
            else if (loadMode && headersA.empty())
                w->Enable(false);
            else
                w->Enable(true);
            w->Draw();
        }
    if (loadMode || saveMode) SetDifficultyHiLite();
    if (update) {
        if (mapChanged) {
            DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
        } else {
            Widget* temp = GetWidget(101);
            if (temp->status & kStActive) {
                temp->Draw();
                GetWidget(361)->Draw();
                DrawWindow(false, kLobbySizeFilterSmall, kLobbySizeFilterAll);
                DrawWindow(false, kLobbySortPlayers, kLobbySortLoss);
                DrawWindow(false, fileSlider->id, fileSlider->id);
            }
        }
        Update();
    }
    if (loadMode)
        for (int i = 0; i < kNumPlayers; ++i) {
            LobbyPlayer& player = PlayerOrComputer(i);
            player.handicap = SetupI8(lobby.setup, setup::kHandicap + size_t(i));
            if (Widget* w = GetWidget(kLobbyHandicapFirst + i)) {
                const char* text = HandicapText(lw.Screens().db->texts, player.handicap);
                if (!text) {
                    lw.Screens().Refuse(__LINE__);  // g_handiText[] read past the text globals around it
                    continue;
                }
                const int16_t saved = w->status;
                w->status |= kStActive;
                SendText(w, text);
                w->status = saved;
            }
        }
    if (lobby.remoteOn && IsHost() && mapChanged) SendPlayerPositions(0);
}

// g_handiText[h] GOG 0x6a7800 read with the saved setup's signed byte unchecked: the neighbouring text globals.
// Before it g_difficulty[5] (0x6a77ec: -5..-1), before that g_highScoreDefaults (-6: an object, not text); after it
// g_buildingInfoSpecial[10][11] (0x6a780c: bldgspec.txt's second cells, 3..112), then g_monthNames[10] (0x6a79c4:
// 113..122). nullptr outside those (refused).
const char* HandicapText(const game::GameTexts& t, int handicap) {
    constexpr int kDifficulties = 5, kSpecialBuildings = 110, kMonths = 10, kHandicaps = 3;
    if (handicap >= -kDifficulties && handicap < 0) return screens::ArrayText(t, kArrayDifficulty, handicap + kDifficulties);
    if (handicap >= 0 && handicap < kHandicaps) return screens::ArrayText(t, kArrayHandicap, handicap);
    int k = handicap - kHandicaps;
    if (k >= 0 && k < kSpecialBuildings) {
        const auto& special = t.Table(game::TextTableId::SpecialBuildings).b;
        return size_t(k) < special.size() ? special[size_t(k)] : nullptr;
    }
    k -= kSpecialBuildings;
    if (k >= 0 && k < kMonths) return screens::ArrayText(t, kArrayMonthNames, k);
    return nullptr;
}

void LobbyWindow::SetDifficultyHiLite() {
    Message select;
    select.id = kMsgWidget;
    select.codeX = kCmdClearStatus;
    select.extra = kStHighlighted;
    for (int i = kLobbyDifficultyFirst; i <= kLobbyDifficultyLast; ++i) {
        select.codeY = i;
        GetWidget(i)->Main(select);
    }
    select.codeX = kCmdSetStatus;
    select.codeY = kLobbyDifficultyFirst + SetupI8(lobby.setup, setup::kDifficulty);
    BroadcastMessage(select);
}

const char* LobbyWindow::GetMapName(int which) {
    screens::ScreenWorld& sw = lw.Screens();
    if (randomMapSelected) return sw.General(kTextRandomMapName);
    if (which == -1) return reinterpret_cast<const char*>(lobby.setup.data() + setup::kFilename);
    if (!loadMode && !saveMode) {
        const char* name = which >= 0 && size_t(which) < selectionHeaders.size() ? selectionHeaders[size_t(which)].title.data()
                                                                                 : sw.General(kTextEmpty);
        if (!*name) name = sw.General(kTextUnnamed);
        return name;
    }
    return reinterpret_cast<const char*>(selectionHeaders[size_t(which)].setup.data() + setup::kFilename);
}

void LobbyWindow::DrawBasicMapInfo() {
    // HD (0x010b5f80): nothing about a folder, nor with no row selected.
    if (FoldersOn() && !randomMapSelected &&
        (currentMap < 0 || size_t(currentMap) >= selectionHeaders.size() || FolderAt(currentMap)))
        return;
    if (selectionHeaders.empty() && !saveMode) return;
    const map::MapHeader& h = lw.Game().map.header;
    screens::ScreenWorld& sw = lw.Screens();
    const char* name = !loadMode && !saveMode ? GetMapName(currentMap) : GetFileName(currentMap);
    const auto& hd = mod::Current().hd;
    // HD.TE's patches 0x584457 and 0x584463: the medium font, lower.
    if (hd.scenarioSetup) DrawString(ui, mediumFont, name, x, 0, kMapNameHd, kHeadingHighlight, 0);
    else DrawString(ui, bigFont, name, x, 0, kMapName, kHeadingHighlight, 0);
    // HD.Fix.Crit.ScenarioMgr.MapTime: LoHook 0x58447f (HD_SOD 0x01037e30) shows the file's time for a new game's
    // maps too, unless a random map is selected or a network game has no list yet; LoHook 0x5844a9 (0x01037df0) takes
    // it from the transfer list in the random map mode.
    const bool mapTime = mod::Current().hd.fixLobbyMapTime;
    const bool showTime = FileTimeShown(mapTime, loadMode, saveMode, randomMapMode, randomMapSelected, lobby.remoteOn != 0,
                                        !selectionHeaders.empty());
    if (currentMap != -1 && showTime) {
        if (mapTime) mod::NoteChange("HD.Fix.Crit.ScenarioMgr.MapTime");
        const std::vector<SelectionHeader>& rows = mapTime && randomMapMode ? transferHeaders : headersA;
        // m_headersA[m_currentMap] unchecked: in the random map mode the rows come from the transfer list and the
        // index may be past m_headersA (the original reads heap memory there): not reproduced.
        if (currentMap < 0 || size_t(currentMap) >= rows.size()) {
            sw.Refuse(__LINE__);
            return;
        }
        int t[5] = {};
        lw.host->LocalTime(rows[size_t(currentMap)].fileTime, t);
        char date[100];
        std::snprintf(date, sizeof date, "%d/%d/%d - %d:%02d", t[0], t[1], t[2], t[3], t[4]);
        DrawString(ui, smallFont, date, x, 0, kFileTime, kWhite, kVCenter | kRight);
    }
    const game::GameTexts& texts = sw.db->texts;
    const int difficulty = h.U8(hdr::kDifficulty);
    // g_difficulty[header difficulty]: a byte past 4 reads the next text pointers.
    if (difficulty > kLastDifficulty) sw.Refuse(__LINE__);
    DrawString(ui, smallFont, screens::ArrayText(texts, kArrayDifficulty, std::min(difficulty, kLastDifficulty)), x, 0,
               kMapDifficulty, kWhite, kMiddle);
    const int rating = SetupI8(lobby.setup, setup::kDifficulty);
    char ratingBuf[256];
    if (rating < 0 || rating > 4) sw.Refuse(__LINE__);
    std::snprintf(ratingBuf, sizeof ratingBuf, "%d%%", rating >= 0 && rating <= 4 ? kDifficultyRating[rating] : 0);
    DrawString(ui, smallFont, ratingBuf, x, 0, kRatingValue, kWhite, kMiddle);
    if (chatShowing) return;
    const int vcType = int8_t(h.U8(hdr::kVictory));
    const int lcType = int8_t(h.U8(hdr::kLoss));
    const char* desc = ConditionText(texts, false, vcType + 1);
    const char* lossDesc = ConditionText(texts, true, lcType + 1);
    if (!desc || !lossDesc) {
        sw.Refuse(__LINE__);  // past the text arrays: unknown memory
        return;
    }
    char vcText[256], lcText[256];
    if (vcType != -1 && h.U8(hdr::kVictoryAllowNormal))
        std::snprintf(vcText, sizeof vcText, "%s %s %s", desc, sw.General(kTextLevelUpOr),
                      screens::TextLine(texts, game::TextFileId::VCDescriptions, 0));
    else
        std::snprintf(vcText, sizeof vcText, "%s", desc);
    std::snprintf(lcText, sizeof lcText, "%s", lossDesc);
    DrawString(ui, smallFont, vcText, x, 0, kVictoryText, kWhite, kVCenter);
    DrawString(ui, smallFont, lcText, x, 0, kLossText, kWhite, kVCenter);
    DrawSprite(ui, victoryIcon, VictoryFrame(vcType), x + kConditionIconX, kVictoryIconY);
    DrawSprite(ui, lossIcon, lcType >= 0 ? lcType : kLossNormalIcon, x + kConditionIconX, kLossIconY);
}

// g_victoryConditionDesc[vcType + 1] (0x69fb70, 14) and g_lossConditionDesc[lcType + 1] (0x69fc18, 4) unchecked: the
// map header's signed type bytes are not validated, so the index reaches the neighbouring .bss arrays the same
// earlySetup fills from the LOD (QR1-T5): g_turnDurationText[11] (0x69fb44) right before the victory texts and the
// victory texts 42 dwords before the loss texts. nullptr: any other index (the gaps hold other pointers or nothing).
const char* ConditionText(const game::GameTexts& texts, bool loss, int index) {
    using F = game::TextFileId;
    constexpr int kVictoryCount = 14, kLossCount = 4, kTurnDurationCount = 11;
    constexpr int kLossFromVictory = 42;  // (0x69fc18 - 0x69fb70) / 4
    const int victoryIndex = loss ? index + kLossFromVictory : index;
    if (victoryIndex >= 0 && victoryIndex < kVictoryCount) return screens::TextLine(texts, F::VCDescriptions, victoryIndex);
    if (victoryIndex >= -kTurnDurationCount && victoryIndex < 0)
        return screens::TextLine(texts, F::TurnDuration, victoryIndex + kTurnDurationCount);
    if (victoryIndex >= kLossFromVictory && victoryIndex < kLossFromVictory + kLossCount)
        return screens::TextLine(texts, F::LCDescriptions, victoryIndex - kLossFromVictory);
    return nullptr;
}

int LobbyWindow::Update() {
    if (!receivedMaps) {
        if (IsHost()) return 1;
        // A network client still waiting for the host's list: "Receiving map headers from host".
        DrawString(ui, smallFont, lw.Screens().General(kTextReceivingHeaders), x, 0, kReceivingText, kWhite, kVCenter);
        ui.wm->UpdateScreen(0, 0, kScreenWidth, kScreenHeight);
        return 1;
    }
    DrawBasicMapInfo();
    screens::ScreenWorld& sw = lw.Screens();
    if (inScenarioOptions) {
        int rows = lobby.visibleRows;
        if (selectionHeaders.size() < size_t(rows)) rows = int(selectionHeaders.size());
        DrawString(ui, smallFont, sw.General(kTextMapSizes), x, 0, kMapSizesText, kPrimaryHighlight, kMiddle);
        if (ReplaysShown()) DrawReplayHeading();
        for (int i = 0; i < rows; ++i) {
            const int y0 = 123 + i * kRowTextH;
            int color = currentMap == currentIndex + i ? kWhiteHighlight : kWhite;
            if (selectionHeaders.size() <= size_t(currentIndex + i)) continue;
            if (color == kWhite && ReplaysShown() && !ReplayOfRow(currentIndex + i).there) color = mods::GreyTextColor(ui);
            const SelectionHeader& h = selectionHeaders[size_t(currentIndex + i)];
            if (FoldersOn() && FolderName(h)) continue;  // DrawFolderRows
            const int32_t v = h.header.Version();
            int frame = v == kRoE ? 0 : v == kAB ? 1 : v == kSoD ? 2 : -1;
            // SoD_SP's LoHook 0x5849ca (handler 0x1001c410) on `neg; sbb; and al,0xfd` of version - 0x1c: 3 becomes 1
            // and the three instructions are skipped, so the `add eax,2` after them makes frame 3.
            if (mod::SodSpLoaded() && v == mod::kSodSpHeaderVersion) frame = 3;
            if ((saveMode || loadMode) && h.campaignGame) {
                // The campaign's set (byte table 0x584bd4: seven RoE, six AB, seven SoD); another index keeps the
                // map's frame.
                if (h.campaign >= 0 && h.campaign <= 6)
                    frame = 0;
                else if (h.campaign >= 7 && h.campaign <= 12)
                    frame = 1;
                else if (h.campaign >= 13 && h.campaign <= 19)
                    frame = 2;
            }
            char text[100];
            std::snprintf(text, sizeof text, "%d/%d", h.header.U8(hdr::kNumPlayers), h.header.U8(hdr::kMaxHumans));
            DrawString(ui, smallFont, text, x + kRowPlayersX, y0 - 1, kRowSmallW, kRowTextH, color, kMiddle);
            const int32_t size = h.header.Size();
            const int sizeLine = size == 36 ? kTextSizeSmall : size == 72 ? kTextSizeSmall + 1 : size == 108 ? kTextSizeSmall + 2
                                                                                                              : kTextSizeSmall + 3;
            DrawString(ui, smallFont, sw.General(sizeLine), x + kRowSizeX, y0 - 1, kRowSmallW, kRowTextH, color, kMiddle);
            if (frame >= 0) DrawSprite(ui, versionIcon, frame, x + kRowVersionX, y0);
            if (ReplaysShown()) {
                DrawReplayRow(currentIndex + i, y0 - 1, color);
            } else {
                DrawString(ui, smallFont, GetMapName(currentIndex + i), x + kRowNameX, y0 - 1, kRowNameW, kRowTextH, color, kMiddle);
            }
            const int vc = int8_t(h.header.U8(hdr::kVictory));
            DrawSprite(ui, victoryIcon, VictoryFrame(vc), x + kRowVictoryX, y0);
            const int lc = int8_t(h.header.U8(hdr::kLoss));
            if (!ReplaysShown()) DrawSprite(ui, lossIcon, lc >= 0 ? lc : kLossNormalIcon, x + kRowLossX, y0);
        }
    }
    if (inAdvancedOptions) {
        UpdateNames();
        // HD+ (0x584d38, 0x584d72): the medium font, no line of help under it; the same for the random map (0x584e2c, 0x584e66),
        // there without HD+ too.
        DrawString(ui, HdPlusStartPage() ? mediumFont : bigFont, sw.General(kTextAdvancedOptions), x, 0,
                   kPageTitle, kHeadingHighlight, 1);
        if (!HdPlusStartPage()) DrawString(ui, smallFont, sw.General(kTextAdvancedHelp), x, 0, kPageHelp, kWhite, 1);
        const int duration = SetupI8(lobby.setup, setup::kTurnDuration);
        if (duration < 0 || duration > 10) sw.Refuse(__LINE__);
        DrawString(ui, smallFont, screens::TextLine(sw.db->texts, game::TextFileId::TurnDuration, duration), x, 0,
                   kDurationText, kWhite, kMiddle);
        int pos = 0;
        for (int i = 0; i < kNumPlayers; ++i)
            if (int8_t(lobby.setup[setup::kPlayerPos + size_t(i)]) >= 0 && (!loadMode || !lobby.playerDisabled[size_t(i)]))
                DrawHeroAdvancedOption(i, false, pos++);
    }
    if (inFilterOptions) {
        DrawString(ui, mod::Current().hd.scenarioSetup ? mediumFont : bigFont, sw.General(kTextRandomMapSetup), x, 0,
                   kPageTitle, kHeadingHighlight, 1);
        if (!mod::Current().hd.scenarioSetup) DrawString(ui, smallFont, sw.General(kTextRandomMapHelp), x, 0, kPageHelp, kWhite, 1);
        UpdateRandomMapOptionWidgets();
    }
    // HD draws the folders' rows after this update and updates again, so for a frame they are empty: ours before it.
    if (FoldersOn()) DrawFolderRows();
    ui.wm->UpdateScreen(0, 0, kScreenWidth, kScreenHeight);
    (void)kTextReceivingHeaders;
    (void)kTextAdvancedOptions, (void)kTextAdvancedHelp, (void)kTextRandomMapSetup, (void)kTextRandomMapHelp;
    return 1;
}

// ---- The advanced options ----

LobbyPlayer& LobbyWindow::PlayerOrComputer(int pos) {
    if (LobbyPlayer* p = GetPlayerInPos(pos)) return *p;
    return computerPlayers[size_t(pos)];
}

void LobbyWindow::SetupAdvancedOptions() {
    if (loadMode && !IsMultiPlayer()) return;
    if (saveMode) return;
    if (inAdvancedOptions) {
        TurnOffAdvancedOptions();
        return;
    }
    // A network lobby: a save or a map of an edition not every player has - the host is told (normalDialog), a
    // client's click does nothing.
    if (lobby.remoteOn) {
        static const uint8_t kFeatures[4] = {1, 3, 5, 15};  // g_gameContextFeatures
        int requirement = -1;  // the text: 744 the saved game's, 745 the map's
        if (loadMode) {
            const SelectionHeader& cur = CurrentHeader();
            const int cls = cur.gameVersion == 2 ? 2 : cur.gameVersion == 1 ? 1 : 0;
            if (commonGameVersion < 0 || commonGameVersion > 3) {
                lw.Screens().Refuse(__LINE__);  // the features table read outside its four entries
                return;
            }
            if (!((kFeatures[commonGameVersion] >> cls) & 1)) requirement = 744;
        } else if (!randomMapSelected) {
            const int32_t v = lw.Game().map.header.Version();
            const int cls = v > 21 ? 2 : v > 14 ? 1 : 0;
            if (commonGameVersion < cls) requirement = 745;
        }
        if (requirement != -1) {
            if (!IsHost()) return;
            const screens::ScreenWorld& sw = lw.Screens();
            // Inlined here: formatString GOG 0x50c600 (Format1's snprintf of the requirement with the edition).
            const std::string text =
                screens::Format1(sw.General(requirement), sw.General(lobby.videoGameState == 1 ? 746 : 747));
            Dialog(lw.Screens(), text.c_str());
            return;
        }
    }
    TurnOffScenarioOptions();
    HideRandomMapOptions();
    Show(durationSlider);
    if (!loadMode) durationSlider->Enable(IsHost());
    for (int id : {102, 339, 340, townHeadingId, 343, 344}) Show(GetWidget(id));
    durationSlider->SetState(durationIndex);
    durationSlider->SetState(durationIndex);
    if (mapChanged) {
        for (int i = 0; i < kNumPlayers; ++i) {
            for (LobbyPlayer* p : {&humanPlayers[size_t(i)], &computerPlayers[size_t(i)]}) p->townIndex = p->playerPos = p->heroIndex = -1;
        }
        SetHumanSlot();
        mapChanged = false;
    }
    UpdateGameVars();
    const map::MapHeader& h = lw.Game().map.header;
    int nextColor = 0;
    for (int i = 0; i < kNumPlayers; ++i) {
        if (int8_t(lobby.setup[setup::kPlayerPos + size_t(i)]) < 0) continue;
        if (loadMode && lobby.playerDisabled[size_t(i)]) continue;
        Widget* playerName = GetWidget(i + kLobbyPlayerTypeFirst);
        Widget* playerType = GetWidget(i + kLobbyHandicapFirst);
        Widget* playerFlag = GetWidget(i + kLobbyNameFirst);
        Widget* townButton = GetWidget(i + kLobbyPlayerPosFirst);
        Widget* townLeft = GetWidget(i + kLobbyHeroDetailFirst);
        Widget* townRight = GetWidget(i + kLobbyTownDetailFirst);
        Widget* heroButton = GetWidget(i + kLobbyBonusDetailFirst);
        TextEntry* nameEdit = IsMultiPlayer() ? nullptr : static_cast<TextEntry*>(GetWidget(i + kLobbyNameEditFirst));
        Widget* bonusLeft = GetWidget(i + kLobbyTownPrevFirst);
        Widget* bonusRight = GetWidget(i + kLobbyTownNextFirst);
        const int16_t y0 = int16_t(nextColor * 50);
        bonusLeft->y = bonusRight->y = int16_t(y0 + 133);
        townButton->y = int16_t(y0 - y + 130);
        for (int base : {kLobbyHeroPrevFirst, kLobbyBonusPrevFirst, kLobbyHeroNextFirst, kLobbyBonusNextFirst}) GetWidget(i + base)->y = int16_t(y0 + 133);
        playerName->y = playerType->y = int16_t(y0 + 151);
        playerFlag->y = heroButton->y = townLeft->y = townRight->y = int16_t(y0 + 130);
        if (nameEdit) {
            nameEdit->y = int16_t(y0 + 130);
            nameEdit->boxY = int16_t(y0 + 130);
        }
        const size_t slot = hdr::kSlots + hdr::kSlotSize * size_t(i);
        if (h.U8(slot + hdr::kCanBeHuman)) {
            Show(townButton);
            townButton->Enable(IsHost());
        }
        for (Widget* w : {playerName, playerType, playerFlag, townRight, townLeft, heroButton}) Show(w);
        if (!IsMultiPlayer()) {
            playerType->SendMessage(kCmdClearStatus, kStActive);
            Hide(nameEdit);
        } else if (!IsHost()) {
            playerType->SendMessage(kCmdClearStatus, kStActive);  // a network client's handicaps are the host's
        }
        if (loadMode) playerType->SendMessage(kCmdClearStatus, kStActive);
        const bool human = h.U8(slot + hdr::kCanBeHuman), computer = h.U8(slot + hdr::kCanBeComputer);
        const int strNbr = human && computer ? 0 : human ? 1 : 2;
        static_cast<TextWidget*>(playerName)->SetText(screens::ArrayText(lw.Screens().db->texts, kArrayHumanCpu, strNbr));
        ++nextColor;
    }
    RestoreHdSeats();  // LoHook 0x581a85
    MakeHeroFilter();
    CheckFaces();
    if (lobby.remoteOn && IsHost()) SendPlayerPositions(0);
    inAdvancedOptions = true;
}

int LobbyWindow::CalcPosition(int playerPos) {
    int nextColor = 0;
    for (int i = 0; i < playerPos; ++i) {
        if (int8_t(lobby.setup[setup::kPlayerPos + size_t(i)]) < 0) continue;
        if (loadMode && lobby.playerDisabled[size_t(i)]) continue;
        ++nextColor;
    }
    return nextColor;
}

int LobbyWindow::GetGamePos(uint32_t dpid) {
    for (const LobbyPlayer& p : humanPlayers)
        if (p.dpid == dpid) return p.playerPos;
    return -1;
}

bool LobbyWindow::IsFaceTaken(int face, int exclude) {
    for (int i = 0; i < kNumPlayers; ++i) {
        if (i == exclude) continue;
        LobbyPlayer* p = GetPlayerInPos(i);
        if (p && p->heroIndex != -1 && p->availableHeroes[size_t(p->heroIndex)] == face) return true;
    }
    return false;
}

void LobbyWindow::CheckFaces() {
    if (mod::Current().hd.computerHeroes) {
        CheckHdFaces();
        return;
    }
    for (int i = 7; i >= 0; --i) {
        LobbyPlayer* p = GetPlayerInPos(i);
        if (p && p->heroIndex != -1 && IsFaceTaken(p->availableHeroes[size_t(p->heroIndex)], i)) GetHeroFace(1, *p);
    }
}

void LobbyWindow::GetHeroFace(int which, LobbyPlayer& player) {
    int face = player.heroIndex;
    if (player.availableHeroesCount == 0) return;
    const int exclude = GetGamePos(player.dpid);
    const bool computers = mod::Current().hd.computerHeroes;
    const auto taken = [&](int index) {
        return computers ? HdFaceTaken(index, player) : IsFaceTaken(player.availableHeroes[size_t(index)], exclude);
    };
    if (which < 0) {
        do {
            if (face > 0)
                --face;
            else if (face == -1)
                face = player.availableHeroesCount - 1;
            else {
                face = -1;
                break;
            }
        } while (taken(face));
    } else {
        do {
            if (face < player.availableHeroesCount - 1 && face >= 0)
                ++face;
            else if (face == -1)
                face = 0;
            else {
                face = -1;
                break;
            }
        } while (taken(face));
    }
    player.heroIndex = face;
}

void LobbyWindow::UpdateTown(int pos, int town, bool inPopup) {
    LobbyPlayer& p = PlayerOrComputer(pos);
    p.townIndex = town;
    p.heroIndex = -1;
    MakeHeroFilter();
    CheckFaces();
    if (!inPopup) DrawHeroAdvancedOption(pos, true, -1);
}

bool LobbyWindow::HasNonRandomHero(int gamePos) {
    return lw.Game().map.header.I32(hdr::kSlots + hdr::kSlotSize * size_t(gamePos) + 0x1c) != -1;
}

bool LobbyWindow::HasRandomHero(int gamePos) {
    const map::MapHeader& h = lw.Game().map.header;
    const size_t slot = hdr::kSlots + hdr::kSlotSize * size_t(gamePos);
    return h.U8(slot + 0x18) || h.U8(slot + 0x0b);
}

bool LobbyWindow::CanChooseTown(int gamePos) {
    if (loadMode) return false;
    const map::MapHeader& h = lw.Game().map.header;
    const size_t slot = hdr::kSlots + hdr::kSlotSize * size_t(gamePos);
    LobbyPlayer& player = PlayerOrComputer(gamePos);
    if (lobby.netProtocol != 3) {
        if (player.dpid && player.dpid != lobby.thisDpid) return false;
        if (!player.dpid && !IsHost()) return false;
    }
    return h.U8(slot + 0x0a) || HasMultipleTowns(gamePos);
}

bool LobbyWindow::CanChooseHero(int gamePos) {
    if (loadMode) return false;
    const map::MapHeader& h = lw.Game().map.header;
    const size_t slot = hdr::kSlots + hdr::kSlotSize * size_t(gamePos);
    LobbyPlayer& player = PlayerOrComputer(gamePos);
    if (lobby.netProtocol != 3 && player.dpid && player.dpid != lobby.thisDpid) return false;
    if (GetDisplayTown(gamePos) == -1) return false;
    if (!player.dpid) return HdChoosesSeats();  // LoHook 0x58d385
    if (h.U8(slot + 0x0b)) return true;
    return h.U8(slot + 0x18) != 0;
}

int LobbyWindow::GetHeroInPos(int gamePos) {
    LobbyPlayer& player = PlayerOrComputer(gamePos);
    const map::MapHeader& h = lw.Game().map.header;
    const size_t slot = hdr::kSlots + hdr::kSlotSize * size_t(gamePos);
    // availableHeroes[-1] is the count before the array.
    auto available = [&](int index) { return index == -1 ? player.availableHeroesCount : player.availableHeroes[size_t(index)]; };
    if (h.U8(slot + 0x0b) || h.U8(slot + 0x18)) return player.heroIndex == -1 ? -1 : available(player.heroIndex);
    if (h.I32(slot + 0x1c) != -1) return h.I32(slot + 0x1c);
    return available(player.heroIndex);
}

res::Pcx8Resource* LobbyWindow::HeroPixAt(int face) const {
    constexpr int kRandomTownFace = 165, kRandomHeroFace = 166, kNoHeroFace = 168;
    if (face >= 0 && face < int(heroPix.size())) return heroPix[size_t(face)];
    if (face >= -int(panels.size()) && face < 0) return panels[size_t(int(panels.size()) + face)];
    if (face >= -int(panels.size() + flags.size()) && face < -int(panels.size()))
        return flags[size_t(int(panels.size() + flags.size()) + face)];
    if (face == kRandomTownFace) return randomTownBmp;
    if (face == kRandomHeroFace) return randomHeroBmp;
    if (face == kNoHeroFace) return noHeroBmp;
    return nullptr;
}

int LobbyWindow::GetDisplayFace(int gamePos) {
    LobbyPlayer& player = PlayerOrComputer(gamePos);
    const map::MapHeader& h = lw.Game().map.header;
    const size_t slot = hdr::kSlots + hdr::kSlotSize * size_t(gamePos);
    const int32_t portrait = h.I32(slot + 0x20);
    int heroId;
    if (loadMode) {
        if (portrait != -1) return portrait;
        heroId = SetupI32(lobby.setup, setup::kStartingHero + 4 * size_t(gamePos));
    } else if (h.U8(slot + 0x0b) || h.U8(slot + 0x18)) {
        if (player.heroIndex == -1) return -1;
        heroId = player.availableHeroes[size_t(player.heroIndex)];
    } else {
        if (portrait != -1) return portrait;
        heroId = portrait;
    }
    auto it = h.customHeroes.find(heroId);
    if (it != h.customHeroes.end() && it->second.portrait != -1) heroId = it->second.portrait;
    return heroId;
}

std::string LobbyWindow::GetHeroName(int gamePos) {
    const map::MapHeader& h = lw.Game().map.header;
    const size_t slot = hdr::kSlots + hdr::kSlotSize * size_t(gamePos);
    const char* customName = reinterpret_cast<const char*>(h.raw.data() + slot + 0x24);
    const int32_t nonRandom = h.I32(slot + 0x1c);
    if (loadMode) {
        // The saved game's starting hero (m_setup.m_startingHero) with the slot's custom name first.
        if (nonRandom != -1 && *customName) return customName;
        const int32_t heroId = SetupI32(lobby.setup, setup::kStartingHero + 4 * size_t(gamePos));
        if (heroId == -1) return lw.Screens().General(kTextNoHero);
        auto it = h.customHeroes.find(heroId);
        if (it != h.customHeroes.end() && !it->second.name.empty()) return it->second.name.c_str();
        const std::optional<std::string> name = HeroRecordName(lw.Game(), heroId);
        if (!name) {
            lw.Screens().Refuse(__LINE__);  // m_heroes[heroId]'s name on bytes the port does not hold
            return "";
        }
        return *name;
    }
    int heroId = GetHeroInPos(gamePos);
    if (heroId == -1) return lw.Screens().General(kTextNoHero);
    if (nonRandom != -1 && *customName) return customName;
    if (nonRandom != -1 && !h.U8(slot + 0x0b) && !h.U8(slot + 0x18)) heroId = nonRandom;
    auto it = h.customHeroes.find(heroId);
    if (it != h.customHeroes.end() && !it->second.name.empty()) return it->second.name.c_str();
    const std::optional<std::string> name = HeroRecordName(lw.Game(), heroId);
    if (!name) {
        lw.Screens().Refuse(__LINE__);  // a hero record's name on bytes the port does not hold
        return "";
    }
    return *name;
}

void LobbyWindow::DrawHeroAdvancedOption(int playerPos, bool update, int position) {
    screens::ScreenWorld& sw = lw.Screens();
    const game::GameTexts& texts = sw.db->texts;
    if (position == -1) position = CalcPosition(playerPos);
    const int y0 = position * kSeatRowH;
    GetWidget(playerPos + kLobbyPlayerPosFirst)->Draw();
    if (panels[size_t(playerPos)] && panels[0])
        DrawPcx8(panels[size_t(playerPos)]->pcx, 0, 0, panels[0]->pcx.width, panels[0]->pcx.height, ui.Screen(), x + kSeatPanelX, y0 + kSeatPanelY, true);
    GetWidget(playerPos + kLobbyPlayerTypeFirst)->Draw();
    GetWidget(playerPos + kLobbyHandicapFirst)->Draw();
    LobbyPlayer& p = PlayerOrComputer(playerPos);
    res::Font* tiny = tinyFont;
    if (loadMode) {
        // The saved game's town, starting hero and bonus (m_setup), no arrows.
        const int town = SetupI32(lobby.setup, setup::kAlignment + 4 * size_t(playerPos));
        if (town < -1 || town > kLastTown || !townPix) {
            sw.Refuse(__LINE__);  // townPix's frame / getTownTypeName past their tables
        } else {
            DrawSprite(ui, townPix, TownFrame(town), x + kTownPictureX, y0 + kSeatPictureY);
            DrawString(ui, tiny, screens::ArrayText(texts, kArrayTownTypes, town + 1), x, y0, kTownText, kWhite, kMiddle);
        }
        const int face = GetDisplayFace(playerPos);
        if (face != -1) {
            if (!HeroPixAt(face)) {
                sw.Refuse(__LINE__);  // m_heroPix[face] past the window's bitmaps
            } else if (heroPix[0]) {
                DrawPcx8(HeroPixAt(face)->pcx, 0, 0, heroPix[0]->pcx.width, heroPix[0]->pcx.height, ui.Screen(), x + kHeroPictureX, y0 + kSeatPictureY, false);
            }
            DrawString(ui, tiny, GetHeroName(playerPos).c_str(), x, y0, kHeroText, kWhite, kMiddle);
        } else {
            if (noHeroBmp) DrawPcx8(noHeroBmp->pcx, 0, 0, noHeroBmp->pcx.width, noHeroBmp->pcx.height, ui.Screen(), x + kHeroPictureX, y0 + kSeatPictureY, false);
            DrawString(ui, tiny, sw.General(kTextNoHero), x, y0, kHeroText, kWhite, kMiddle);
        }
        const int bonus = SetupI8(lobby.setup, setup::kStartingBonus + size_t(playerPos));
        int frame = 0;
        switch (bonus) {
        case 0: frame = 9; break;
        case 1: frame = 8; break;
        case 2: frame = town == content::Raw(content::TownType::Conflux) ? kConfluxBonus : town; break;
        case kRandomBonus: frame = kRandomBonusFrame; break;
        default: sw.Refuse(__LINE__); break;  // the sprite stays as the stack had it, g_agrText read past its lines
        }
        // BT-Q8-5: a resource bonus over a saved alignment below 0 (-1: random) is frame -1 or below: CSprite::Draw
        // (GOG 0x47bd2d..0x47bd36) reads frames[frame], the heap before the frame vector.
        if (frame < 0) sw.Refuse(__LINE__);
        else DrawSprite(ui, resource, frame, x + kBonusPictureX, y0 + kSeatPictureY);
        if (bonus == kRandomBonus)
            DrawString(ui, tiny, sw.General(kTextRandom), x, y0, kBonusText, kWhite, kMiddle);
        else if (bonus >= 0 && bonus <= 2)
            DrawString(ui, tiny, screens::ArrayText(texts, kArrayAgr, bonus), x, y0, kBonusText, kWhite, kMiddle);
    } else {
        const int town = GetDisplayTown(playerPos);
        Widget* left = GetWidget(playerPos + kLobbyTownPrevFirst);
        Widget* rite = GetWidget(playerPos + kLobbyTownNextFirst);
        if (CanChooseTown(playerPos)) {
            left->Enable(true), rite->Enable(true), Show(left), Show(rite), left->Draw(), rite->Draw();
        } else {
            left->Enable(false), rite->Enable(false), Hide(left), Hide(rite);
        }
        if (town == -1) {
            if (randomTownBmp && randomHeroBmp)
                DrawPcx8(randomTownBmp->pcx, 0, 0, randomHeroBmp->pcx.width, randomHeroBmp->pcx.height, ui.Screen(), x + kTownPictureX, y0 + kSeatPictureY, false);
            DrawString(ui, tiny, sw.General(kTextRandom), x, y0, kTownText, kWhite, kMiddle);
        } else {
            if (town < -1 || town > kLastTown) sw.Refuse(__LINE__);
            DrawSprite(ui, townPix, TownFrame(town), x + kTownPictureX, y0 + kSeatPictureY);
            DrawString(ui, tiny, screens::ArrayText(texts, kArrayTownTypes, town + 1), x, y0, kTownText, kWhite, kMiddle);
        }
        const int face = GetDisplayFace(playerPos);
        left = GetWidget(playerPos + kLobbyHeroPrevFirst);
        rite = GetWidget(playerPos + kLobbyHeroNextFirst);
        const bool canChooseHero = CanChooseHero(playerPos);
        if (canChooseHero) {
            left->Enable(true), rite->Enable(true), Show(left), Show(rite), left->Draw(), rite->Draw();
        } else {
            left->Enable(false), rite->Enable(false), Hide(left), Hide(rite);
        }
        if (face == -1) {
            const bool noHero = !HasRandomHero(playerPos) && !HasNonRandomHero(playerPos);
            if (!canChooseHero && (town != -1 || noHero) && !HasRandomHero(playerPos)) {
                if (noHeroBmp) DrawPcx8(noHeroBmp->pcx, 0, 0, noHeroBmp->pcx.width, noHeroBmp->pcx.height, ui.Screen(), x + kHeroPictureX, y0 + kSeatPictureY, false);
                DrawString(ui, tiny, sw.General(kTextNoHero), x, y0, kHeroText, kWhite, kMiddle);
            } else {
                if (randomHeroBmp)
                    DrawPcx8(randomHeroBmp->pcx, 0, 0, randomHeroBmp->pcx.width, randomHeroBmp->pcx.height, ui.Screen(), x + kHeroPictureX, y0 + kSeatPictureY, false);
                DrawString(ui, tiny, sw.General(kTextRandom), x, y0, kHeroText, kWhite, kMiddle);
            }
        } else {
            const std::string name = GetHeroName(playerPos);
            if (!HeroPixAt(face)) {
                sw.Refuse(__LINE__);  // m_heroPix[face] past the window's bitmaps
            } else if (heroPix[0]) {
                DrawPcx8(HeroPixAt(face)->pcx, 0, 0, heroPix[0]->pcx.width, heroPix[0]->pcx.height, ui.Screen(), x + kHeroPictureX, y0 + kSeatPictureY, false);
            }
            DrawString(ui, tiny, name.c_str(), x, y0, kHeroText, kWhite, kMiddle);
        }
        left = GetWidget(playerPos + kLobbyBonusPrevFirst);
        rite = GetWidget(playerPos + kLobbyBonusNextFirst);
        int bonus = p.startBonusIndex;
        int frame = 10;
        switch (bonus) {
        case 0: frame = 9; break;
        case 1: frame = 8; break;
        case 2:
            if (town == content::Raw(content::TownType::Conflux))
                frame = 3;
            else if (town != -1)
                frame = town;
            else {
                p.startBonusIndex = bonus = kRandomBonus;
                frame = 10;
            }
            break;
        case kRandomBonus: frame = kRandomBonusFrame; break;
        default: sw.Refuse(__LINE__); break;  // the frame stays as the stack had it
        }
        if (bonus == kRandomBonus)
            DrawString(ui, tiny, sw.General(kTextRandom), x, y0, kBonusText, kWhite, kMiddle);
        else
            DrawString(ui, tiny, screens::ArrayText(texts, kArrayAgr, bonus), x, y0, kBonusText, kWhite, kMiddle);
        DrawSprite(ui, resource, frame, x + kBonusPictureX, y0 + kSeatPictureY);
        const bool townChosen = town != -1;
        if (GetGamePos(lobby.thisDpid) == playerPos || (IsHost() && !p.dpid && (CanChooseTown(playerPos) || townChosen)) ||
            lobby.netProtocol == kNetHotSeat) {
            left->Enable(true), rite->Enable(true), Show(left), Show(rite), left->Draw(), rite->Draw();
        } else {
            left->Enable(false), rite->Enable(false), Hide(left), Hide(rite);
        }
    }
    Widget* nameText = GetWidget(playerPos + kLobbyNameFirst);
    Show(nameText);
    nameText->Draw();
    if (!IsMultiPlayer()) GetWidget(playerPos + kLobbyNameEditFirst)->Draw();
    if (update) ui.wm->UpdateScreen(13, y0 + 127, 382, 54);
}

void LobbyWindow::OnPlayerPosClick(int pos) {
    if (!IsHost()) return;
    map::MapHeader& h = lw.Game().map.header;
    if (IsMultiPlayer()) {
        if (h.U8(hdr::kSlots + hdr::kSlotSize * size_t(pos) + hdr::kCanBeHuman)) {
            SetNextPlayer(pos);
            MakeHeroFilter();
            if (lobby.remoteOn) {  // the seats and the faces to everyone
                SendPlayerPositions(0);
                CheckFaces();
                SendPlayerFaces();
            }
        }
    } else {
        SetFocus(-1);
        LobbyPlayer* player = GetThisPlayer();
        if (h.U8(hdr::kSlots + hdr::kSlotSize * size_t(pos) + hdr::kCanBeHuman) && player->playerPos != pos) {
            if (player->playerPos != -1) GetWidget(player->playerPos + 263)->SendMessage(kCmdClearStatus, kStHighlighted);
            // setup.playerPos[player's] = setup.playerPos[pos] (index -1: the byte before, the setup's difficulty... no:
            // playerPos[-1] is alignment[7]'s last byte).
            if (player->playerPos < 0 || player->playerPos > 7) lw.Screens().Refuse(__LINE__);
            lobby.setup[setup::kPlayerPos + size_t(player->playerPos)] = lobby.setup[setup::kPlayerPos + size_t(pos)];
            lobby.setup[setup::kPlayerPos + size_t(pos)] = uint8_t(pos);
            player->playerPos = pos;
            player->heroIndex = -1;
            player->townIndex = -1;
            MakeHeroFilter();
        }
    }
    UpdateAllyEnemyFlags(true);
}

void LobbyWindow::UpdateNames() {
    for (int i = 0; i < kNumPlayers; ++i) {
        LobbyPlayer* player = GetPlayerInPos(i);
        static_cast<TextWidget*>(GetWidget(i + kLobbyNameFirst))->SetText(player ? HandlerName(*player).c_str() : lw.Screens().General(kTextDefaultPlayerName));
    }
}

// ---- The random map ----

// TRandomMapProgress::TRandomMapProgress GOG 0x576f00 (totalSteps): the dialog, its caption and the bar drawn.
RandomMapProgress::RandomMapProgress(Ui& u, const char* caption, int totalSteps) : rmg::ProgressBar(totalSteps), ui(u) {
    // Inlined here: type_progress_bar::type_progress_bar GOG 0x530e20 (the rmg::ProgressBar base's initializer).
    barSprite = ui.GetSprite("loadprog.def");
    window = std::make_unique<DialogBox>(ui, 240, 236, 320, 128, 0x12);
    res::Font* medium = ui.GetFont("medfont.fnt");
    const int captionWidth = medium ? medium->StringWidth(caption) : 0;
    if (medium) ui.Dispose(medium);
    const int captionX = (window->width - captionWidth) / 2;
    widgets.push_back(std::make_unique<TextWidget>(ui, captionX, 30, captionWidth, 20, caption, "medfont.fnt", 1, -1, 1, 0, kTextKind));
    for (auto& w : widgets) window->AddWidget(w.get(), -1);
    ui.wm->AddWindow(window.get(), -1, true);
    UpdateProgressBar();
    ui.wm->UpdateSurface();
}

// TRandomMapProgress::~TRandomMapProgress GOG 0x5770c0
RandomMapProgress::~RandomMapProgress() {
    ui.wm->RemoveWindow(window.get());
    window.reset();
    if (barSprite) ui.Dispose(barSprite);
    widgets.clear();
}

void RandomMapProgress::SetTotal(int32_t totalSteps) {
    steps = totalSteps;
    UpdateProgressBar();
}

void RandomMapProgress::Advance(int32_t amount) {
    done = std::min(done + amount, steps);
    UpdateProgressBar();
}

void RandomMapProgress::UpdateProgressBar() {
    if (!barSprite || steps <= 0) return;
    const int position = done * 256 / steps;
    const int fullRow = position / 16;
    if (position == drawnPosition) return;
    drawnPosition = position;
    const int partialRow = position % 16;
    window->DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    for (int i = 0; i < fullRow; ++i)
        SpriteDraw(*barSprite, ui.blend, 0, i, 0, 0, int(barSprite->width), int(barSprite->height), ui.Screen(),
                   window->x + i * 18 + 16, window->y + 0x3c, false, false);
    for (int j = 0; j < partialRow; ++j)
        SpriteDraw(*barSprite, ui.blend, 0, j, 0, 0, int(barSprite->width), int(barSprite->height), ui.Screen(),
                   window->x + j * 18 + 16, window->y + 0x50, false, false);
    ui.wm->UpdateScreen(window->x + 16, window->y + 0x3c, 0x120, 16);
    ui.wm->UpdateScreen(window->x + 16, window->y + 0x50, 0x120, 16);
}

void LobbyWindow::ToggleRandomMapOptions() {
    if (loadMode || saveMode) return;
    if (inFilterOptions) {
        HideRandomMapOptions();
        return;
    }
    TurnOffScenarioOptions();
    TurnOffAdvancedOptions();
    Show(GetWidget(103));
    for (int id = kLobbyRmgSizeLabel; id <= kLobbyRmgShowMaps; ++id) Show(GetWidget(id));
    UpdateGameVars();
    inFilterOptions = true;
    if (!randomMapSelected) {
        randomMapSelected = true;
        RebuildRandomMapPlayerSetup();
    }
    ShowHdSetup(true);
}

void LobbyWindow::UpdateRandomMapOptionWidgets() {
    if (!inFilterOptions) return;
    const auto& o = randomMapOptions;
    for (int i = kLobbyRmgSizeSmall; i <= kLobbyRmgSizeXLarge; ++i) WidgetClearStatus(i, kStHighlighted);
    switch (o[0]) {
    case kLobbyMapSmall: WidgetSetStatus(kLobbyRmgSizeSmall, kStHighlighted); break;
    case kLobbyMapMedium: WidgetSetStatus(kLobbyRmgSizeMedium, kStHighlighted); break;
    case kLobbyMapLarge: WidgetSetStatus(kLobbyRmgSizeLarge, kStHighlighted); break;
    case kLobbyMapXLarge: WidgetSetStatus(kLobbyRmgSizeXLarge, kStHighlighted); break;
    default: break;
    }
    if (o[1] == 1)
        WidgetClearStatus(kLobbyRmgTwoLevels, kStHighlighted);
    else
        WidgetSetStatus(kLobbyRmgTwoLevels, kStHighlighted);
    for (int i = kLobbyRmgPlayersFirst; i <= kLobbyRmgPlayersRandom; ++i) WidgetClearStatus(i, kStHighlighted);
    int lo = o[2], hi = o[2];
    if (o[2] == -1) lo = 1, hi = kNumPlayers;
    WidgetSetStatus(o[2] == -1 ? kLobbyRmgPlayersRandom : o[2] + (kLobbyRmgPlayersFirst - 1), kStHighlighted);
    int i;
    for (i = kLobbyRmgTeamsFirst; i <= kLobbyRmgTeamsRandom; ++i) WidgetClearStatus(i, kStHighlighted);
    for (i = kLobbyRmgTeamsFirst + 1; i < hi + kLobbyRmgTeamsFirst; ++i) WidgetClearStatus(i, kStDimmedNoDraw);
    for (; i <= kLobbyRmgTeamsRandom - 1; ++i) WidgetSetStatus(i, kStDimmedNoDraw);
    if (o[3] == -1)
        WidgetSetStatus(kLobbyRmgTeamsRandom, kStHighlighted);
    else
        WidgetSetStatus(std::min(hi, o[3]) + kLobbyRmgTeamsFirst, kStHighlighted);
    for (i = kLobbyRmgComputersFirst; i <= kLobbyRmgComputersRandom; ++i) WidgetClearStatus(i, kStHighlighted);
    for (i = kLobbyRmgComputersFirst + 1; i <= kLobbyRmgComputersRandom - lo; ++i) WidgetClearStatus(i, kStDimmedNoDraw);
    for (; i <= kLobbyRmgComputersRandom - 1; ++i) WidgetSetStatus(i, kStDimmedNoDraw);
    int n = std::min(kNumPlayers - lo, o[4]);
    if (o[4] == -1) {
        n = kNumPlayers - lo;
        WidgetSetStatus(kLobbyRmgComputersRandom, kStHighlighted);
    } else {
        WidgetSetStatus(n + kLobbyRmgComputersFirst, kStHighlighted);
    }
    for (i = kLobbyRmgComputerTeamsFirst; i <= kLobbyRmgComputerTeamsRandom; ++i) WidgetClearStatus(i, kStHighlighted);
    for (i = kLobbyRmgComputerTeamsFirst + 1; i < n + kLobbyRmgComputerTeamsFirst; ++i) WidgetClearStatus(i, kStDimmedNoDraw);
    for (; i <= kLobbyRmgComputerTeamsRandom - 1; ++i) WidgetSetStatus(i, kStDimmedNoDraw);
    if (o[5] == -1)
        WidgetSetStatus(kLobbyRmgComputerTeamsRandom, kStHighlighted);
    else
        WidgetSetStatus(std::min(n, o[5]) + kLobbyRmgComputerTeamsFirst, kStHighlighted);
    for (i = kLobbyRmgWaterFirst; i <= kLobbyRmgWaterRandom; ++i) WidgetClearStatus(i, kStHighlighted);
    WidgetSetStatus(o[6] == 3 ? kLobbyRmgWaterRandom : o[6] + kLobbyRmgWaterFirst, kStHighlighted);
    for (i = kLobbyRmgMonstersFirst; i <= kLobbyRmgMonstersRandom; ++i) WidgetClearStatus(i, kStHighlighted);
    WidgetSetStatus(o[7] == -1 ? kLobbyRmgMonstersRandom : o[7] + kLobbyRmgMonstersFirst, kStHighlighted);
}

void LobbyWindow::RefreshRandomMapOptionWidgets() {
    UpdateRandomMapOptionWidgets();
    DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    Update();
}

void LobbyWindow::ToggleGeneratedMapList() {
    const bool fromOptions = inFilterOptions;
    SetupScenarioOptions(true);
    if (fromOptions && mod::SodSpLoaded()) {
        // SoD_SP's HiHook 0x587272 (0x1000f9e0): the selected row is selected again, now in the generated maps' list
        // (the game's header stayed the random map's until the next click).
        mod::NoteChange("SoD_SP: the generated maps' list selects its row");
        const int row = currentMap;
        currentMap = -1;
        SetCurrentMap(row, true);
    }
    DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    Update();
}

void LobbyWindow::RebuildRandomMapPlayerSetup() {
    map::NewMapGame& g = lw.Game();
    screens::ScreenWorld& sw = lw.Screens();
    {
        map::OrigData d;
        map::SetupOrigData(g.map.scenario, g.heroes, d, sw.General(12), *lw.heroTables, g.rng);
        map::ApplyOrigData(d, g);
        lobby.playerDisabled.fill(0);  // setupOrigData's memset(m_playerDisabled)
    }
    // A NewSMapHeader on the stack: the constructor leaves some fields as the stack had them (the map's hero level
    // limit, the victory and loss conditions' data, the slots' main towns): 0 here (localHeaderUndefined).
    map::MapHeader header;
    // Inlined here: VictoryConditionStruct::VictoryConditionStruct GOG 0x4bc340 (map::MapHeader's constructor)
    // Inlined here: LossConditionStruct::LossConditionStruct GOG 0x45bac0 (map::MapHeader's constructor)
    const auto& o = randomMapOptions;
    header.SetU8(hdr::kLoss, 0xff);
    header.SetU8(hdr::kVictory, 0xff);
    header.SetU8(0x1c, o[1] > 1);
    header.SetU8(hdr::kDifficulty, 1);
    header.SetU8(hdr::kIsPlayable, 1);
    header.SetI32(hdr::kVersion, commonGameVersion == 2 || commonGameVersion == 3 ? 28 : commonGameVersion == 1 ? 21 : 14);
    header.SetU8(7, 1);
    const int maxHumans = o[2] == -1 ? 8 : uint8_t(o[2]);
    header.SetU8(hdr::kMaxHumans, uint8_t(maxHumans));
    const int numPlayers = o[2] == -1 || o[4] == -1 ? 8 : uint8_t(o[2] + o[4]);
    header.SetU8(hdr::kNumPlayers, uint8_t(numPlayers));
    for (int i = 0; i < kNumPlayers; ++i) {
        const size_t slot = hdr::kSlots + hdr::kSlotSize * size_t(i);
        header.SetU8(hdr::kTeams + size_t(i), uint8_t(i));
        header.SetU16(slot + hdr::kLegalAlignments, 0x1ff);
        header.SetU8(slot + hdr::kCanBeHuman, i < maxHumans);
        header.SetU8(slot + 0x0a, 1);
        header.SetU8(slot + 0x0b, 1);
        header.SetI32(slot + 0x1c, -1);
        header.SetU8(slot + hdr::kCanBeComputer, i < numPlayers);
    }
    header.SetI32(hdr::kSize, o[0]);
    header.SetU8(hdr::kNumTeams, 0);
    localHeader.heroAvailability.fill(0xff);
    // strcpy of the two texts with no limit and no clearing (DI-Q8-8): a modded name of 61+ characters runs into the
    // description, which the second strcpy then writes over (the game's name is the title's 61 bytes and the
    // description); a description of 301+ characters (or a name past both fields) runs into the record's padding
    // and FILETIME: not reproduced.
    if (!StrcpyHeaderText(localHeader, 0, sw.General(kTextRandomMapName)) ||
        !StrcpyHeaderText(localHeader, kHeaderTitleSize, sw.General(kTextRandomMapDescription)))
        return sw.Refuse(__LINE__);
    localHeader.header = header;
    InitNewGame(lw, SetupI8(lobby.setup, setup::kDifficulty), 0, &header);
    localHeader.setup = lobby.setup;
    localHeaderUndefined = true;
    currentHeaderIsLocal = true;  // m_currentHeader = &m_localHeader
    ApplyHeaderToGame(localHeader);
    for (int j = 0; j < kNumPlayers; ++j) {
        humanPlayers[size_t(j)].heroIndex = humanPlayers[size_t(j)].townIndex = -1;
        computerPlayers[size_t(j)].heroIndex = computerPlayers[size_t(j)].townIndex = -1;
    }
    SetHumanSlot();
    MakeHeroFilter();
    if (IsHost()) {
        UpdateAllyEnemyFlags(true);
        Widget* w = GetWidget(kLobbyBegin);
        w->Enable(true);
        w->Draw();
    }
    DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    Update();
    if (lobby.remoteOn && IsHost()) SendPlayerPositions(0);  // the new seats to every player
}

bool LobbyWindow::GenerateRandomMap(const std::string& name) {
    map::NewMapGame& g = lw.Game();
    screens::ScreenWorld& sw = lw.Screens();
    const auto& o = randomMapOptions;
    int humans = o[2], humanTeams = o[3], computers = o[4], computerTeams = o[5];
    if (humans == -1) {
        int seated = 0;
        for (int j = 0; j < kNumPlayers; ++j)
            if (LobbyPlayer* p = GetPlayerInPos(j))
                if (p->dpid) ++seated;
        humans = seated + g.rng.Next() % (9 - seated);
    }
    if (humanTeams == -1) {
        if (humans == 0) sw.Refuse(__LINE__);  // rand() % 0
        humanTeams = humans ? g.rng.Next() % humans + 1 : 0;
    }
    if (humanTeams == 0) humanTeams = humans;
    if (humanTeams > humans) humanTeams = humans;
    if (humans == kNumPlayers) {
        computers = computerTeams = 0;
    } else {
        if (computers == -1) computers = g.rng.Next() % (9 - humans);
        if (computers + humans > kNumPlayers) computers = 8 - humans;
        if (computers == 0) computerTeams = 0;
        if (computerTeams == -1) {
            if (computers == 0) sw.Refuse(__LINE__);
            computerTeams = computers ? g.rng.Next() % computers + 1 : 0;
        }
        if (computerTeams == 0) computerTeams = computers;
        if (computerTeams > computers) computerTeams = humans;
    }
    int strength = o[7] - 1;
    if (strength == -2) strength = g.rng.Next() % 3 - 1;
    const int mapVersion = commonGameVersion == 2 || commonGameVersion == 3 ? 2 : commonGameVersion == 1 ? 1 : 0;
    sw.host->SetPointer(1, 1);
    lw.host->MouseThread(true);
    int result;
    {
        rmg::GeneratorRequest request;
        // Inlined here: TRandomMapRequest::TRandomMapRequest GOG 0x54bf00 (GeneratorRequest's member initializers)
        request.width = request.height = o[0];
        request.levels = o[1];
        RandomMapProgress progress(ui, sw.General(kTextCreatingMap), 1);
        request.humanPlayers = humans;
        request.humanTeams = humanTeams;
        request.computerPlayers = computers;
        request.computerTeams = computerTeams;
        request.waterContent = o[6];
        request.monsterStrength = strength;
        request.mapVersion = mapVersion;
        request.hd.title = hdTitle;
        request.hd.roadType = hdRoads;
        if (HdSetupOn()) {
            request.hd.teams = lobby.hdSetup.teams;
            if (lobby.hdSetup.chosen) request.hd.templateName = lobby.hdSetup.Template();
        }
        for (int i = 0; i < kNumPlayers; ++i) {
            LobbyPlayer& p = PlayerOrComputer(i);
            if (p.dpid) request.humanSeats[size_t(i)] = true;
            if (mod::Current().hd.fixRmgStartingHeroInPrison) {  // HD's LoHook 0x586634 at the townIndex read
                int32_t hero = -1;
                if (!LobbyRecordedHero(p, hero)) sw.Refuse(__LINE__);
                mod::RmgLobbyHeroes()[size_t(i)] = hero;
            }
            request.townChoices[size_t(i)] = p.townIndex;
        }
        try {
            result = lw.host->GenerateRandomMap(request, "random_maps\\" + name, &progress);
        } catch (const h3::rmg::NotReproduced&) {
            // Where the original reads or writes outside memory inside generate: HD.Fix.Crit.RMG.AnyUnknownErrors
            // (HiHook 0x5866f2, SEH around the call) gives its message and -1 (no arm below: the lobby stays); the
            // original faults.
            result = -1;
            if (mod::RmgCatchUnknownErrors())
                Dialog(sw, screens::HdWindowText("hd.rmg.error", mod::kHdRmgUnknownError).c_str());  // normalDialog(HD's text, 1, -1, -1, -1, 0, -1, 0, -1, 0, -1, 0)
            else
                sw.Crash(__LINE__);
        }
        progress.Advance(1);
    }
    lw.host->MouseThread(false);
    sw.host->SetPointer(0, 0);
    switch (result) {
    case 0: return true;
    case 1: Dialog(sw, sw.General(kTextRandomMapCreateError)); break;
    case 2: Dialog(sw, sw.General(kTextRandomMapWriteError)); break;
    case 3: Dialog(sw, sw.General(kTextRandomMapFailed)); break;
    default: break;
    }
    return false;
}

std::string LobbyWindow::GetRandomMapName() { return RandomMapName(lw.host->FindFilesWithTimes("random_maps", "*.h3m")); }

std::string RandomMapName(const std::vector<std::pair<std::string, int32_t>>& files) {
    if (files.empty()) return "random_map_1.h3m";
    char names[15][30];
    int32_t times[15] = {};
    for (int i = 0; i < 15; ++i) std::snprintf(names[i], sizeof names[i], "random_map_%i.h3m", i + 1);
    for (const auto& f : files)
        for (int j = 0; j < 15; ++j)
            if (_stricmp(names[j], f.first.c_str()) == 0) {
                times[j] = f.second;
                break;
            }
    int oldest = times[0], which = 0;
    for (int k = 1; k < 15; ++k)
        if (times[k] < oldest) {
            which = k;
            oldest = times[k];
        }
    return names[which];
}

// ---- Beginning the game ----

bool LobbyWindow::OnBeginGame() {
    if (ReplaysShown()) return WatchRow(), false;
    // HD.UI.Ext.ScenarioMgr (0x010c4440, 0x010ba2b0) first draws the "random" choice of its random map window with the
    // game's generator, whatever game begins.
    const auto& hd = mod::Current().hd;
    KeepHdSeats();
    hdRoads = rmg::HdMapSetup::kOriginalRoads;
    if (hd.scenarioSetup) hdRoads = rmg::DrawRoadType(lobby.hdSetup.roads, lw.Game().rng);
    else if (hd.mapFileNames) (void)lw.Game().rng.Next();  // the same option in HD
    const bool begun = BeginGame();
    if (begun) RememberFolder();
    if (begun && hd.scenarioSetup) KeepHdSettings();
    return begun;
}

bool LobbyWindow::BeginGame() {
    screens::ScreenWorld& sw = lw.Screens();
    const map::MapHeader& h = lw.Game().map.header;
    if (randomMapSelected) {
        std::string name;
        hdTitle.clear();
        if (mod::Current().hd.renameRandomMaps) {
            const HdRandomMapNames names = HdNames();
            name = names.file + ".h3m", hdTitle = names.title;
        } else {
            name = GetRandomMapName();
        }
        if (lobby.remoteOn) {  // RS_GAME_TRANSMIT_PENDING: the others wait while the map is generated
            LobbyMsg m(kRsGameTransmitPending, 0x14);
            Transmit(m, kNetBroadcastDpid, false, true);
        }
        if (!GenerateRandomMap(name)) return false;
        if (GetHeader("random_maps", name, localHeader)) return false;
        localHeaderUndefined = false;
        ApplyHeaderToGame(localHeader);
    }
    const int32_t v = mod::SodSpEditionVersion(h.Version());  // SoD_SP's LoHook 0x58c165
    if (!loadMode && v != kSoD && v != kRoE && v != kAB) return false;
    if (loadMode) {
        const SelectionHeader& cur = CurrentHeader();
        const int gameVersionClass = cur.gameVersion == 2 ? 2 : cur.gameVersion == 1 ? 1 : 0;
        static const uint8_t kFeatures[4] = {1, 3, 5, 15};  // g_gameContextFeatures
        // Inlined here: formatString GOG 0x50c600 (Format1's snprintf of the edition messages below).
        if (!((kFeatures[commonGameVersion & 3] >> gameVersionClass) & 1)) {
            // the edition's message (a save of an edition not every player has)
            Dialog(sw, screens::Format1(sw.General(744), sw.General(lobby.videoGameState == 1 ? 746 : 747)).c_str());
            return false;
        }
    } else {
        const int mapVersionClass = v > kAB ? 2 : v > kRoE ? 1 : 0;
        if (commonGameVersion < mapVersionClass) {
            // the edition's message (a map of an edition not every player has)
            Dialog(sw, screens::Format1(sw.General(745), sw.General(lobby.videoGameState == 1 ? 746 : 747)).c_str());
            return false;
        }
    }
    if (Widget* b = GetWidget(kLobbyBegin))
        if (b->status & kStDisabled) return false;
    if (selectionHeaders.empty() && !randomMapSelected) {
        Dialog(sw, sw.General(530));  // GENERAL_TEXT_NO_MAPS_TO_PLAY
        return false;
    }
    LobbyPlayer* player = GetThisPlayer();
    if (!loadMode && player->playerPos == -1) {
        Dialog(sw, sw.General(531));  // GENERAL_TEXT_MULTIPLAYER_POSITION_REQUIRED
        return false;
    }
    if (IsMultiPlayer()) {
        // CNetPlayerHandler::getPlayerCount(true) (inlined): the seated humans.
        int seated = 0;
        for (const LobbyPlayer& p : humanPlayers)
            if (p.dpid && p.playerPos != -1) ++seated;
        if (seated < 2) {
            Dialog(sw, sw.General(83));  // GENERAL_TEXT_MULTIPLAYER_REQUIRES_TWO_PLAYERS
            return false;
        }
    }
    sw.host->SetPointer(1, 1);
    if (lobby.remoteOn && lw.net) lw.net->CloseSessionToJoins();  // the session's flags |= 0x21
    lw.host->ProgressBar(true);
    if (loadMode) return BeginSavedGame();
    return BeginNewGame();
}

// ---- The load mode ----

void LobbyWindow::SetupLoadGameMode() {
    LobbyGame& l = lobby;
    durationIndex = SetupI8(l.setup, setup::kTurnDuration);
    if (l.remoteOn) {
        JoinNetworkLobby();
    } else if (l.netProtocol == 3) {
        SeatHotSeatPlayers();
    } else {
        l.thisDpid = 1;
        std::memset(l.thisName, 0, sizeof l.thisName);
        std::strncpy(l.thisName, l.networkDefaultName.c_str(), sizeof l.thisName - 1);
        l.thisVersion = l.videoGameState;
        SetNewPlayerSlot(l.thisName, l.thisDpid, l.thisVersion);
    }
    if (IsHost()) {
        GetHeaders(headersA);
        scenarioOptionsStarted = true;
        HighlightFile(l.newGameFileName);
        SetCurrentMap(currentMap, false);
    }
    if (durationSlider) durationSlider->Enable(false);
}

const char* LobbyWindow::GetFileName(int which) {
    screens::ScreenWorld& sw = lw.Screens();
    if (which == -1) return lw.Game().map.header.name.c_str();
    if (!loadMode && !saveMode) return reinterpret_cast<const char*>(selectionHeaders[size_t(which)].setup.data() + setup::kFilename);
    const char* name = !selectionHeaders.empty() && selectionHeaders.size() > size_t(unsigned(which))
                           ? selectionHeaders[size_t(which)].title.data()
                           : sw.General(kTextEmpty);
    if (!*name) name = sw.General(kTextUnnamed);
    return name;
}

bool LobbyWindow::BeginSavedGame() {
    // not ported (the host's): game::transmitSaveGame GOG 0x4cafd0 (LobbyNetHost).
    lw.host->ProgressBar(false);
    // Inlined here: CTurnDuration::setDuration GOG 0x557d70 (updateTurnDuration): m_currDuration is
    // lobby.turnDurationMs; Game::Setup (src/app/adventure.cpp) applies it with the start time cleared.
    // "no limit" (10): the int after the minutes table is 0 (GF-MENU-01); other indices read around it (MC-Q8-4).
    const std::optional<uint32_t> ms = TurnDurationMs(lw.exe, SetupI8(lobby.setup, setup::kTurnDuration));
    if (ms) lobby.turnDurationMs = *ms;
    else lw.Screens().Refuse(__LINE__);  // unknown memory
    if (!IsMultiPlayer()) SetHumanSlot();
    lw.host->ProgressBar(false);
    if (lobby.remoteOn) {  // CLaunchingGameMsg to everyone
        LobbyMsg m(kRsLaunchingGame, 0x14);
        Transmit(m, kNetBroadcastDpid, false, true);
    }
    const std::string file = CStr(reinterpret_cast<const char*>(lobby.setup.data() + setup::kFilename), setup::kFilenameSize);
    if (const std::string dir = FolderDir("games"); dir != "games") lw.host->LoadGameFrom(dir, file);
    else lw.host->LoadGame(file);
    lobby.playerTurn = lobby.netLocalGamePos;
    lw.host->ProgressBar(false);
    if (!IsMultiPlayer()) {
        LobbyPlayer* player = nullptr;
        for (LobbyPlayer& p : humanPlayers)
            if (p.dpid == 1) {
                player = &p;
                break;
            }
        if (player) player->playerPos = lobby.netLocalGamePos;
    }
    UpdatePlayerPositions(false);
    if (lobby.remoteOn && lw.net) {  // the seats, then the game to everyone
        SendNetOptions(kNetBroadcastDpid, true);
        SendPlayerPositions(0);
        lobby.playerTurn = lobby.netLocalGamePos;
        if (!lw.net->TransmitSaveGame(0x7f, 0, false, true)) return false;
    }
    lw.host->ProgressBar(false);
    return true;
}

void LobbyWindow::OnDeleteFile() {
    if (selectionHeaders.empty()) return;
    if (lobby.remoteOn && !saveMode) return;
    if (!loadMode && !saveMode) return;
    screens::ScreenWorld& sw = lw.Screens();
    // The original reads m_selectionHeaders[m_currentMap] unchecked: with no row selected (-1: the save window's typed
    // name, uitest9's Delete key there) that is the image heap before the vector - its sprintf showed garbage. Unknown
    // memory: refused.
    if (currentMap < 0 || size_t(currentMap) >= selectionHeaders.size()) return sw.Refuse(__LINE__);
    const std::string fileName =
        CStr(reinterpret_cast<const char*>(selectionHeaders[size_t(currentMap)].setup.data() + setup::kFilename), setup::kFilenameSize);
    std::string prompt = screens::Format1(sw.General(kTextDeletePrompt), fileName.c_str());
    screens::NormalDialogArgs a;
    a.text = prompt;
    a.type = 2;
    sw.host->NormalDialog(a);
    if (ui.wm->dialogReturn != 0x7805) return;
    lw.host->RemoveFile(FolderDir("games"), fileName);
    size_t i = 0;
    while (i < headersA.size() &&
           std::strcmp(reinterpret_cast<const char*>(headersA[i].setup.data() + setup::kFilename), fileName.c_str()) != 0)
        ++i;
    selectionHeaders.erase(selectionHeaders.begin() + currentMap);
    if (i >= headersA.size()) {
        sw.Refuse(__LINE__);  // erase(end()): the original moves past the end
        return;
    }
    headersA.erase(headersA.begin() + std::ptrdiff_t(i));
    fileSlider->SetResolution(int(selectionHeaders.size()) - lobby.visibleRows + 1);
    if (!selectionHeaders.empty()) {
        SortMaps(2, true, true);
        SetCurrentMap(0, true);
    } else {
        DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
        SetCurrentMap(-1, true);
    }
}

void LobbyWindow::SetupFirstPlayer() {
    map::NewMapGame& g = lw.Game();
    int start = 0;
    while (start < kNumPlayers && !g.players[size_t(start)].human) ++start;
    if (start >= kNumPlayers) lw.Screens().Refuse(__LINE__);  // m_players[8]: past the players
    lobby.netLocalGamePos = start;
    lobby.currentPlayer = start;
    lobby.curPlayerBit = uint8_t(1 << start);
    const int local = lobby.localGamePos;  // getLocalPlayerGamePos: not the hot seat
    lobby.curWatchPlayer = local;
    lobby.mapVisibilityBit = uint8_t(1 << local);
    lobby.playerTurn = start;  // g_playerTurn
}

void LobbyWindow::UpdatePlayerPositions(bool updateCurPlayer) {
    map::NewMapGame& g = lw.Game();
    screens::ScreenWorld& sw = lw.Screens();
    lobby.numHumanPlayers = 0;
    for (int i = 0; i < kNumPlayers; ++i) {
        sw.playerIsLocal[size_t(i)] = 0;
        g.players[size_t(i)].human = 0;
    }
    if (IsMultiPlayer()) {
        // Each seated human gets its name, DirectPlay id and the human flag (playerData::assignNetInfo GOG 0x4ba130; the
        // hot seat's also the local flag); the other seats are cleared (playerData::clearNetInfo GOG 0x4ba170: the
        // default name, no id, neither human nor local). In a network game this machine's seat is the local one.
        for (int i = 0; i < kNumPlayers; ++i) {
            LobbyPlayer* player = GetPlayerInPos(i);
            if (!player) player = &computerPlayers[size_t(i)];
            map::PlayerState& p = g.players[size_t(i)];
            std::array<uint8_t, 0x168>* record = lw.playerRecords[size_t(i)];
            if (player->dpid) {
                // Inlined here: playerData::assignNetInfo GOG 0x4ba130
                std::strncpy(p.name.data(), player->name, 20);  // playerData::setName
                if (record) std::memcpy(record->data() + 0xc8, &player->dpid, 4);
                p.human = 1;
                if (lobby.netProtocol == kNetHotSeat) sw.playerIsLocal[size_t(i)] = 1;
                ++lobby.numHumanPlayers;
            } else {
                // Inlined here: playerData::clearNetInfo GOG 0x4ba170
                const char* def = sw.General(kTextDefaultPlayerName);
                // strcpy(m_name, GENRLTXT 469) is unbounded: a modded line of 21 characters or more runs past
                // m_name[21] into the record's next fields (not modelled as bytes): refused (OOR-12a).
                if (std::strlen(def) + 1 > p.name.size()) sw.Refuse(__LINE__);
                else std::memcpy(p.name.data(), def, std::strlen(def) + 1);
                if (record) std::memset(record->data() + 0xc8, 0, 4);
                p.human = 0;
                sw.playerIsLocal[size_t(i)] = 0;
            }
        }
        if (lobby.netProtocol != 3) {  // getThisPlayerGamePos: this machine's seat
            lobby.localGamePos = GetGamePos(lobby.thisDpid);
            if (lobby.localGamePos != -1) {
                if (lobby.localGamePos < 0 || lobby.localGamePos > 7) sw.Refuse(__LINE__);
                g.players[size_t(lobby.localGamePos & 7)].human = 1;
                sw.playerIsLocal[size_t(lobby.localGamePos & 7)] = 1;
            }
            if (IsHost() && updateCurPlayer) lobby.netLocalGamePos = lobby.localGamePos;
        }
    } else {
        lobby.numHumanPlayers = 0;
        if (LobbyPlayer* player = GetThisPlayer()) {
            lobby.localGamePos = player->playerPos;
            if (player->playerPos < 0 || player->playerPos > 7) sw.Refuse(__LINE__);
            g.players[size_t(player->playerPos & 7)].human = 1;
            sw.playerIsLocal[size_t(player->playerPos & 7)] = 1;
            lobby.numHumanPlayers = 1;
        }
    }
    const SelectionHeader& cur = CurrentHeader();
    for (int i = 0; i < kNumPlayers; ++i) {
        // strcpy: the bytes after the terminator stay.
        std::array<char, 21>& name = g.players[size_t(i)].name;
        // OOR-12a: both strcpy's are unbounded; a text (GENRLTXT 469, a modded line) or handler name of 21
        // characters or more runs past m_name[21] into the record's next fields (not modelled as bytes): refused.
        const char* def = sw.General(kTextDefaultPlayerName);
        if (std::strlen(def) + 1 > name.size()) sw.Refuse(__LINE__);
        else std::memcpy(name.data(), def, std::strlen(def) + 1);
        LobbyPlayer* player = GetPlayerInPos(i);
        if (player) {
            const std::string n = HandlerName(*player);
            if (n.size() + 1 > name.size()) sw.Refuse(__LINE__);
            else std::memcpy(name.data(), n.c_str(), n.size() + 1);
        }
        if (!player) player = &computerPlayers[size_t(i)];
        lobby.newMapStartingBonus[size_t(i)] = player->startBonusIndex;
        if (!loadMode) {
            lobby.setup[setup::kStartingBonus + size_t(i)] = uint8_t(player->startBonusIndex);
            SetSetupI32(lobby.setup, setup::kStartingHero + 4 * size_t(i), -1);
            if (player->townIndex != -1)
                SetSetupI32(lobby.setup, setup::kAlignment + 4 * size_t(i), player->townIndex);
            else if (player->dpid)
                SetSetupI32(lobby.setup, setup::kAlignment + 4 * size_t(i), SetupI32(cur.setup, setup::kAlignment + 4 * size_t(i)));
            else if (int8_t(lobby.setup[setup::kPlayerPos + size_t(i)]) >= 0)
                SetSetupI32(lobby.setup, setup::kAlignment + 4 * size_t(i),
                            PickAlignment(g.rng, g.map.header.U16(hdr::kSlots + hdr::kSlotSize * size_t(i) + hdr::kLegalAlignments), false));
            lobby.setup[setup::kHandicap + size_t(i)] = uint8_t(player->handicap);
        }
    }
    if (updateCurPlayer) SetupFirstPlayer();
    const int watch = lobby.netProtocol == kNetHotSeat ? lobby.netLocalGamePos : lobby.localGamePos;
    lobby.curWatchPlayer = watch;
    lobby.mapVisibilityBit = uint8_t(1 << (watch & 31));
    // Inlined here: game::isLocalHuman GOG 0x4ce970 (g_netLocalGamePos: in 0..7, human and local).
    const int n = lobby.netLocalGamePos;
    lobby.completeDrawEnabled = n >= 0 && n < 8 && g.players[size_t(n)].human && sw.playerIsLocal[size_t(n)] ? 1 : 0;
}

bool LobbyWindow::BeginNewGame() {
    // not ported (the host's): game::transmitSaveGame GOG 0x4cafd0 (LobbyNetHost).
    // Inlined here: CTurnDuration::setDuration GOG 0x557d70 (updateTurnDuration): m_currDuration is
    // lobby.turnDurationMs; Game::Setup (src/app/adventure.cpp) applies it with the start time cleared.
    screens::ScreenWorld& sw = lw.Screens();
    map::NewMapGame& g = lw.Game();
    const int gameVersionClass = commonGameVersion == 2 || commonGameVersion == 3 ? 2 : commonGameVersion == 1 ? 1 : 0;
    map::SetMapSize(g, g.map.header.Size(), g.map.header.Size());
    // As BeginSavedGame's (MC-Q8-4: an index outside 0..10 reads the .rdata around the table).
    const std::optional<uint32_t> ms = TurnDurationMs(lw.exe, SetupI8(lobby.setup, setup::kTurnDuration));
    if (ms) lobby.turnDurationMs = *ms;
    else sw.Refuse(__LINE__);  // unknown memory
    UpdatePlayerPositions(true);
    lw.host->ProgressBar(false);
    if (lobby.remoteOn) {  // CLaunchingGameMsg to everyone
        LobbyMsg m(kRsLaunchingGame, 0x14);
        Transmit(m, kNetBroadcastDpid, false, true);
    }
    {
        map::OrigData d;
        map::SetupOrigData(g.map.scenario, g.heroes, d, sw.General(12), *lw.heroTables, g.rng);
        map::ApplyOrigData(d, g);
        lobby.origData = d;
        lobby.playerDisabled.fill(0);  // setupOrigData's memset(m_playerDisabled)
    }
    lw.host->ProgressBar(false);
    lobby.mapName = CStr(reinterpret_cast<const char*>(lobby.setup.data() + setup::kFilename), setup::kFilenameSize);
    lobby.startingHeroOverrides.fill(-1);
    for (const LobbyPlayer& p : humanPlayers)
        if (p.playerPos != -1 && p.heroIndex != -1) lobby.startingHeroOverrides[size_t(p.playerPos & 7)] = p.availableHeroes[size_t(p.heroIndex)];
    lw.host->NewMap(CStr(reinterpret_cast<const char*>(lobby.setup.data() + setup::kPath), setup::kPathSize), lobby.mapName,
                    lobby.startingHeroOverrides, gameVersionClass);
    constexpr int kHotSeat = 3;
    const mod::Options::Hd& hd = mod::Current().hd;
    if (hd.plus && hd.dayStampSaves && (lobby.remoteOn || lobby.netProtocol == kHotSeat)) lw.host->SaveGameBegin();  // HD+: 0x010bd1cb asks its HD.f.isns (0x0109aa17)
    lw.host->ProgressBar(false);
    if (lobby.remoteOn && lw.net) {  // the map header, the seats, then the game to everyone
        SendNetOptions(kNetBroadcastDpid, true);
        // Inlined here: NewSMapHeader::NewSMapHeader GOG 0x45a7a0 (the message's header, written from g.map.header)
        // Inlined here: CNewMapHeaderInfoMsg's constructor (t_complex_net_message GOG 0x512c50, NewSMapHeader's copy),
        // CNewMapHeaderInfoMsg::write GOG 0x577a30 and t_complex_net_message::send GOG 0x512d40
        // (BuildNewMapHeaderInfoMsg); the send goes to seat 0's player (toWho 0), its result is not used.
        bool refused = false;
        LobbyMsg header = BuildNewMapHeaderInfoMsg(g.map.header, nullptr, &refused);
        if (refused) sw.Refuse(__LINE__);  // a hero name the original's save overruns
        lw.net->TransmitToSeat(header, 0, false, true);
        if (!SendPlayerPositions(0)) return false;
        lobby.playerTurn = lobby.netLocalGamePos;
        if (!lw.net->TransmitSaveGame(0x7f, 0, false, true) && !lw.net->PlayerDrop()) return false;
    }
    lw.host->ProgressBar(false);
    return true;
}

// ---- The panels ----

// setupScenarioOptions GOG 0x580a70. In a network game a client neither reads the folder nor the random maps: it asks
// the host for them (CHeadersRequestMsg) and only resets the scenario (setupOrigData); the host and the save window
// read their folder.
void LobbyWindow::SetupScenarioOptions(bool randomMaps) {
    if (inScenarioOptions) {
        TurnOffScenarioOptions();
        return;
    }
    HideRandomMapOptions();
    TurnOffAdvancedOptions();
    randomMapSelected = false;
    if (randomMapMode != randomMaps) {
        randomMapMode = randomMaps;
        if (randomMaps && transferHeaders.empty()) {
            if (!lobby.remoteOn || IsHost()) {
                GetHeaders(transferHeaders);
            } else {
                LobbyMsg m(kRsHeadersRequest, 0x14);
                Transmit(m, kNetBroadcastDpid, false, true);
            }
        }
        SortMaps(2, false, false);
    }
    Show(GetWidget(101));
    Show(GetWidget(361));
    for (int i = 0; i < lobby.visibleRows; ++i) ShowWidget(i + 142);
    Show(fileSlider);
    fileSlider->SetResolution(int(selectionHeaders.size()) - lobby.visibleRows + 1);
    fileSlider->Enable(IsHost());
    fileSlider->SetState(currentIndex);
    for (int id = kLobbySizeFilterSmall; id <= kLobbySizeFilterAll; ++id) ShowWidget(id);
    for (int id = kLobbySortPlayers; id <= kLobbySortLoss; ++id) ShowWidget(id);
    if (!scenarioOptionsStarted) {
        lw.host->MouseThread(true);
        DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
        if (width == Place{}.w)  // HD jumps over this text (0x581330)
            DrawString(ui, smallFont, lw.Screens().General(kTextReadingMapFiles), x, 0, kReadingFiles, kWhite, kMiddle);
        Update();
        inScenarioOptions = true;
        if (IsHost() || saveMode)
            GetHeaders(headersA);
        else
            SetupOrigDataNow();  // game::setupOrigData GOG 0x4bf1a0
        scenarioOptionsStarted = true;
        lw.host->MouseThread(false);
    }
    inScenarioOptions = true;
    PlaceReplayTabs();
}

void LobbyWindow::OnSortMaps(int how) {
    if (newPlayerUpdateMan && newPlayerUpdateMan->IsSendingHeaders()) return;  // no sorting while a list is sent
    if (sortWhich == how)
        sortDirection ^= 1;
    else {
        sortDirection = 0;
        sortWhich = how;
    }
    SortMaps(how, true, true);
    SetCurrentMap(0, true);
}

void LobbyWindow::SetFilter(int size) {
    std::vector<SelectionHeader>& src = randomMapMode ? transferHeaders : headersA;
    mapSizeFilter = size;
    currentIndex = 0;
    currentMap = 0;
    selectionHeaders.clear();
    const bool folders = FoldersOn();
    for (const SelectionHeader& h : src)
        if (mapSizeFilter == 0 || mapSizeFilter == h.header.Size() || (folders && FolderName(h))) selectionHeaders.push_back(h);
    if (!selectionHeaders.empty()) {
        currentHeaderIndex = 0;
        currentHeaderIsLocal = false;
        UpdateGameVars();
    }
    Message msg;
    msg.id = kMsgWidget;
    msg.codeY = 189;
    msg.codeX = kCmdSetIconFrame;
    msg.extra = size == 36 ? 0 : size == 72 ? 1 : size == 108 ? 2 : size == 144 ? 3 : 4;
    BroadcastMessage(msg);
    fileSlider->SetResolution(int(selectionHeaders.size()) - lobby.visibleRows + 1);
    SetCurrentMap(selectionHeaders.empty() ? -1 : 0, false);
    DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
    Update();
    if (lobby.remoteOn && IsHost()) {  // CSetFilterMsg to everyone
        LobbyMsg m(kRsSetFilter, 0x18);
        m.Put32(0x14, size);
        Transmit(m, kNetBroadcastDpid, false, true);
    }
}

// TSingleSelectionWindow::windowHandler GOG 0x587d00: the sound polled, the "no saved games" notice, the base handler
// (CAdvPopup's in the save mode, CHeroWindowEx's otherwise), the keypad's list keys, Enter in the save mode, the
// deselects, the advanced options' hover highlight (lastIMHoverID 0x69fdb4).
// The network part (CNewPlayerUpdateMan::tick, getRemoteData, handleNetMsg) is NetPump (lobby_net.cpp).
// not ported (the host's): getRemoteData GOG 0x554400
int LobbyWindow::WindowHandler(Message& msg) {
    if ((FoldersOn() || mod::Current().hd.mapFileNames) && BeginWithoutFile(msg)) return 1;
    if (FoldersOn() && FolderMessage(msg)) return 1;
    if (mod::Current().hd.mapFileNames && FileNameMessage(msg)) return 1;
    if (HdSetupMessage(msg)) return 1;
    if (const int done = ReplayMessage(msg)) return done;
    return OwnWindowHandler(msg);
}

int LobbyWindow::OwnWindowHandler(Message& msg) {
    bool redraw = false;
    SodSpOptionsKey(lw.menu->Screens(), msg, kMsgKeyUp);
    ui.host->PollSound();
    if (loadMode && lobby.notifyNoSaved) {
        lobby.notifyNoSaved = false;
        Dialog(lw.Screens(), lw.Screens().General(kTextNoSavedGames));
        GetWidget(kLobbyBegin)->Enable(false);
        DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
        Update();
    }
    if (saveMode) {
        const int ret = AdvPopup::WindowHandler(msg);  // CAdvPopup::windowHandler 0x41b1c0
        if (ret) return ret;
    } else {
        const int ret = WindowEx::WindowHandler(msg);
        if (ret) return ret;
        // CNewPlayerUpdateMan::tick, getRemoteData(1, 0) and handleNetMsg (lobby_net.cpp).
        if (lobby.remoteOn) redraw = NetPump(msg);
    }
    if (!redraw && msg.id != kMsgNone) {
        if (msg.id == kMsgKeyDown) {
            const int rows = lobby.visibleRows;
            const int size = int(selectionHeaders.size());
            switch (msg.codeX) {
            case kKeyKpDecimal:
                OnDeleteFile();
                break;
            case kKeyKp8:
                if (inScenarioOptions && currentMap != 0 && !saveMode) {
                    const int newMap = currentMap - 1;
                    if (newMap < currentIndex) {
                        currentIndex = newMap;
                        fileSlider->SetState(newMap);
                    }
                    DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
                    SetCurrentMap(newMap, true);
                }
                break;
            case kKeyKp2:
                if (inScenarioOptions && unsigned(currentMap) < unsigned(size - 1) && !saveMode) {
                    const int newMap = currentMap + 1;
                    if (newMap > currentIndex + rows - 1) {
                        ++currentIndex;
                        if (unsigned(currentIndex) > unsigned(size - rows)) currentIndex = size - rows;
                        fileSlider->SetState(currentIndex);
                    }
                    DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
                    SetCurrentMap(newMap, true);
                }
                break;
            case kKeyKp9:
                if (inScenarioOptions) {
                    const int offset = currentMap - currentIndex;
                    int newTop = currentIndex - rows + 1;
                    if (newTop < 0) newTop = 0;
                    currentIndex = newTop;
                    fileSlider->SetState(newTop);
                    DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
                    SetCurrentMap(currentIndex + offset, true);
                }
                break;
            case kKeyKp3:
                if (inScenarioOptions) {
                    const int offset = currentMap - currentIndex;
                    int newTop = currentIndex + rows - 1;
                    if (unsigned(size) > unsigned(rows)) {
                        if (unsigned(newTop) > unsigned(size - rows)) newTop = size - rows;
                        currentIndex = newTop;
                        fileSlider->SetState(newTop);
                        DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
                        SetCurrentMap(currentIndex + offset, true);
                    }
                }
                break;
            case kKeyEnter:
                if (saveMode) redraw = SaveValid(saveGameEdit->text);
                break;
            default: break;
            }
        } else if (msg.id == kMsgWidget) {
            if (msg.codeX == kEvDeselect) OnWidgetDeselect(msg, redraw);
        } else if (msg.id == kMsgMouseMove) {
            const int id = FindWidget(msg.mouseX, msg.mouseY);
            // The flag hovered last gone from the window (GOG 0x588278: the original sends to the NULL widget and
            // faults): refused.
            if (id != lobby.lastHover && lobby.lastHover != -1 && !GetWidget(lobby.lastHover)) {
                lw.Screens().Refuse(__LINE__);
                lobby.lastHover = -1;
                msg.id = 0;
                return 1;
            }
            if (id != lobby.lastHover) {
                if (id >= kLobbyPlayerPosFirst && id <= kLobbyPlayerPosLast) {
                    if (lobby.lastHover != -1) {
                        GetWidget(lobby.lastHover)->SendMessage(kCmdClearStatus, kStHighlighted);
                        DrawHeroAdvancedOption(lobby.lastHover - kLobbyPlayerPosFirst, true, -1);
                    }
                    if (IsHost()) {
                        GetWidget(id)->SendMessage(kCmdSetStatus, kStHighlighted);
                        DrawHeroAdvancedOption(id - kLobbyPlayerPosFirst, true, -1);
                    }
                    lobby.lastHover = id;
                } else if (lobby.lastHover != -1) {
                    GetWidget(lobby.lastHover)->SendMessage(kCmdClearStatus, kStHighlighted);
                    DrawHeroAdvancedOption(lobby.lastHover - kLobbyPlayerPosFirst, true, -1);
                    lobby.lastHover = -1;
                }
            }
        }
    }
    if (redraw) return ExitDialog(msg);
    msg.id = 0;
    return 1;
}

void LobbyWindow::OnWidgetDeselect(Message& msg, bool& exitFlag, bool remoteClick) {
    const int id = msg.codeY;
    // The network host's clicks on the shared options go to every player (CClickMsg: the widget's id).
    if (lobby.remoteOn && !saveMode && IsHost()) {
        const bool shared = (id >= kLobbyDifficultyFirst && id <= kLobbyDifficultyLast) || id == kLobbyScenarioOptions || id == kLobbyAdvancedOptions || id == kLobbyRandomMapOptions || (id >= kLobbyHandicapFirst && id <= kLobbyHandicapLast) ||
                            (id >= kLobbyRmgPlayersFirst && id <= kLobbyRmgPlayersRandom) || (id >= kLobbyRmgTeamsFirst && id <= kLobbyRmgTeamsRandom) || (id >= kLobbyRmgComputersLabel && id <= kLobbyRmgComputersRandom) ||
                            (id >= kLobbyRmgComputerTeamsFirst && id <= kLobbyRmgComputerTeamsRandom) || (id >= kLobbyRmgWaterFirst && id <= kLobbyRmgWaterRandom) || (id >= kLobbyRmgMonstersFirst && id <= kLobbyRmgMonstersRandom) ||
                            id == kLobbyRmgShowMaps;
        if (shared) {
            LobbyMsg m(kRsClick, 0x18);
            m.Put32(0x14, id);
            Transmit(m, kNetBroadcastDpid, false, true);
        }
    }
    if (id == kLobbyBack) {
        KeepHdSeats();
        msg.codeY = 0x7801;
        exitFlag = true;
        if (IsMultiPlayer() && !saveMode) {
            // remoteCleanup GOG 0x5544b0 (the hot seat ends; a network game leaves its session).
            lobby.netProtocol = 0;
            if (lobby.remoteOn && lw.net) {  // the session's remoteCleanup (its local part included)
                lw.net->RemoteCleanup();
                lobby.remoteOn = false;
            } else {
                lw.host->RemoteCleanup();
            }
        }
        if (saveMode) lobby.saveGameName.clear();
    } else if (id == kLobbyBegin) {
        if (saveMode) {
            exitFlag = SaveValid(saveGameEdit->text);
            if (exitFlag) lw.Screens().host->SetPointer(1, 1);  // mouseManager::setPointer(1, ADVENTURE_SET)
        } else {
            exitFlag = OnBeginGame();
        }
    } else if (id == kLobbyAdvancedOptions) {
        SetupAdvancedOptions();
        DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
        Update();
    } else if (id >= kLobbyTownPrevFirst && id <= kLobbyTownNextLast) {  // the town's previous / next
        const bool next = id >= kLobbyTownNextFirst;
        const int i = id - (next ? kLobbyTownNextFirst : kLobbyTownPrevFirst);
        LobbyPlayer& p = PlayerOrComputer(i);
        p.heroIndex = -1;
        // covers: getAlignmentCount GOG 0x5132b0 via GetDisplayTown -> HasMultipleTowns -> HasMultipleTowns -> AlignmentCount
        int town = GetDisplayTown(i);
        int legal = lw.Game().map.header.U16(hdr::kSlots + hdr::kSlotSize * size_t(i) + hdr::kLegalAlignments);
        if (!commonGameVersion) legal &= ~0x100;
        if (next) {
            do {
                ++town;
                if (town >= 9) town = -1;
            } while (town != -1 && !(legal & (1 << town)));
        } else {
            do {
                --town;
                if (town < -1)
                    town = 8;
                else if (town == -1)
                    break;
            } while (!(legal & (1 << town)));
        }
        p.townIndex = town;
        LobbyMsg m(kRsTownUpdate, 0x1c);  // CTownUpdateMsg to everyone (sent only with g_remoteOn)
        m.Put32(0x14, i);
        m.Put32(0x18, town);
        Transmit(m, kNetBroadcastDpid, false, true);
        UpdateTown(i, p.townIndex);
    } else if (id >= kLobbyHeroPrevFirst && id <= kLobbyHeroNextLast) {  // the hero's previous / next
        const bool next = id >= kLobbyHeroNextFirst;
        const int clickPos = id - (next ? kLobbyHeroNextFirst : kLobbyHeroPrevFirst);
        if (!IsHost()) {  // a network client asks the host (CRequestHeroFaceMsg)
            LobbyMsg m(kRsRequestHeroFace, 0x18);
            m.Put32(0x14, next ? 1 : -1);
            Transmit(m, kNetBroadcastDpid, false, true);
        } else if (LobbyPlayer* p = mod::Current().hd.computerHeroes ? &PlayerOrComputer(clickPos)  // LoHooks 0x586d81, 0x586e57
                                                                     : GetPlayerInPos(clickPos)) {
            GetHeroFace(next ? 1 : -1, *p);
            LobbyMsg m(kRsRequestHeroFaceReply, 0x1c);  // CRequestHeroFaceReplyMsg to everyone (with g_remoteOn)
            m.Put32(0x14, p->playerPos);
            m.Put32(0x18, p->heroIndex);
            Transmit(m, kNetBroadcastDpid, false, true);
            DrawHeroAdvancedOption(clickPos, true, -1);
        }
    } else if (id >= kLobbyHandicapFirst && id <= kLobbyHandicapLast) {  // the handicap
        if (lobby.remoteOn && !IsHost() && !remoteClick) return;
        const int pos = id - kLobbyHandicapFirst;
        LobbyPlayer& p = PlayerOrComputer(pos);
        p.handicap = int8_t((p.handicap + 1) % 3);
        if (Widget* w = GetWidget(id)) {
            const int16_t saved = w->status;
            w->status |= kStActive;
            SendText(w, screens::ArrayText(lw.Screens().db->texts, kArrayHandicap, p.handicap));
            w->status = saved;
        }
        DrawHeroAdvancedOption(pos, true, -1);
    } else if (id >= kLobbyPlayerPosFirst && id <= kLobbyPlayerPosLast) {
        OnPlayerPosClick(id - kLobbyPlayerPosFirst);
        Update();
    } else if (id >= kLobbyBonusPrevFirst && id <= kLobbyBonusNextLast) {  // the bonus's previous / next
        const bool next = id >= kLobbyBonusNextFirst;
        const int i = id - (next ? kLobbyBonusNextFirst : kLobbyBonusPrevFirst);
        LobbyPlayer& p = PlayerOrComputer(i);
        const bool noHero = p.heroIndex == -1 && !HasRandomHero(i) && !HasNonRandomHero(i);
        if (next) {
            p.startBonusIndex = (p.startBonusIndex + 1) % 4;
            if (p.startBonusIndex == 0 && noHero) p.startBonusIndex = 1;
            if (GetDisplayTown(i) == -1 && p.startBonusIndex == 2) p.startBonusIndex = 3;
        } else {
            --p.startBonusIndex;
            if (p.startBonusIndex < 0 || (p.startBonusIndex == 0 && noHero)) p.startBonusIndex = 3;
            if (GetDisplayTown(i) == -1 && p.startBonusIndex == 2) p.startBonusIndex = 1;
        }
        if (lobby.remoteOn) {  // CSetAGRMsg to everyone
            LobbyMsg m(kRsSetAgr, 0x1c);
            m.Put32(0x14, i);
            m.Put32(0x18, p.startBonusIndex);
            Transmit(m, kNetBroadcastDpid, false, true);
        }
        DrawHeroAdvancedOption(i, true, -1);
    } else if (id >= kLobbyDifficultyFirst && id <= kLobbyDifficultyLast) {
        lobby.setup[setup::kDifficulty] = uint8_t(id - kLobbyDifficultyFirst);
        lobby.lastDiff = id - kLobbyDifficultyFirst;
        SetDifficultyHiLite();
        // Inlined here: SGameSetupOptions::SGameSetupOptions GOG 0x45ac20 (sendSetupInfo's CNewSetupInfoMsg member,
        // overwritten by the setup's copy: SendSetupInfo's message bytes).
        SendSetupInfo(0);  // sent only with g_remoteOn
        DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
        Update();
    } else if (id == kLobbyScenarioOptions) {
        SetupScenarioOptions(false);
        DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
        Update();
    } else if (id >= kLobbySortPlayers && id <= kLobbySortLoss) {
        static const int kHow[6] = {3, 1, 2, 0, 4, 5};  // players, size, version, name, victory, loss
        OnSortMaps(kHow[id - kLobbySortPlayers]);
    } else if (id >= kLobbyFileRowFirst && id <= kLobbyFileRowLast) {
        const unsigned map = unsigned(id - kLobbyFileRowFirst + currentIndex);
        if (saveMode) {
            textIndex = id - kLobbyFileRowFirst;
            SetCurrentMap(textIndex + currentIndex, true);
        } else if (map < selectionHeaders.size()) {
            if (ui.ElapsedSince(clickTime) < 400) {
                exitFlag = OnBeginGame();
            } else {
                clickTime = ui.Time();
                if (selectionHeaders.size() > map && (!lobby.remoteOn || IsHost())) SetCurrentMap(int(map), true);
            }
        }
    } else if (id >= kLobbySizeFilterSmall && id <= kLobbySizeFilterAll) {
        static const int kSizes[5] = {kLobbyMapSmall, kLobbyMapMedium, kLobbyMapLarge, kLobbyMapXLarge, 0};
        SetFilter(kSizes[id - kLobbySizeFilterSmall]);
    } else if (id == kLobbyRandomMapOptions) {
        ToggleRandomMapOptions();
        UpdateRandomMapOptionWidgets();
        DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
        Update();
    } else if (id == kLobbyGenerateRandomMap) {
        if (GenerateRandomMap(GetRandomMapName())) Dialog(lw.Screens(), lw.Screens().General(kTextRandomMapCreated));
    } else if (id >= kLobbyRmgSizeSmall && id <= kLobbyRmgSizeXLarge) {
        static const int kSizes[4] = {kLobbyMapSmall, kLobbyMapMedium, kLobbyMapLarge, kLobbyMapXLarge};
        randomMapOptions[0] = kSizes[id - kLobbyRmgSizeSmall];
        RefreshRandomMapOptionWidgets();
    } else if (id == kLobbyRmgTwoLevels) {
        randomMapOptions[1] = 3 - randomMapOptions[1];
        RefreshRandomMapOptionWidgets();
    } else if (id >= kLobbyRmgPlayersFirst && id <= kLobbyRmgPlayersRandom) {
        randomMapOptions[2] = id == kLobbyRmgPlayersRandom ? -1 : id - kLobbyRmgPlayersFirst + 1;
        RefreshRandomMapOptionWidgets();
        RebuildRandomMapPlayerSetup();
    } else if (id >= kLobbyRmgTeamsFirst && id <= kLobbyRmgTeamsRandom) {
        randomMapOptions[3] = id == kLobbyRmgTeamsRandom ? -1 : id - kLobbyRmgTeamsFirst;
        RefreshRandomMapOptionWidgets();
        if (id != kLobbyRmgTeamsRandom) RebuildRandomMapPlayerSetup();
    } else if (id >= kLobbyRmgComputersLabel && id <= kLobbyRmgComputersRandom) {
        if (id == kLobbyRmgComputersLabel) {
            // The computer-only row's label is in the network's broadcast list only.
        } else {
            randomMapOptions[4] = id == kLobbyRmgComputersRandom ? -1 : id - kLobbyRmgComputersFirst;
            RefreshRandomMapOptionWidgets();
            RebuildRandomMapPlayerSetup();
        }
    } else if (id >= kLobbyRmgComputerTeamsFirst && id <= kLobbyRmgComputerTeamsRandom) {
        randomMapOptions[5] = id == kLobbyRmgComputerTeamsRandom ? -1 : id - kLobbyRmgComputerTeamsFirst;
        RefreshRandomMapOptionWidgets();
    } else if (id >= kLobbyRmgWaterFirst && id <= kLobbyRmgWaterRandom) {
        randomMapOptions[6] = id - kLobbyRmgWaterFirst;
        RefreshRandomMapOptionWidgets();
    } else if (id >= kLobbyRmgMonstersFirst && id <= kLobbyRmgMonstersRandom) {
        randomMapOptions[7] = id == kLobbyRmgMonstersRandom ? -1 : id - kLobbyRmgMonstersFirst;
        RefreshRandomMapOptionWidgets();
    } else if (id == kLobbyRmgShowMaps) {
        ToggleGeneratedMapList();
    } else if (id >= kLobbyNameFirst && id <= kLobbyNameLast) {
        OnNameClick(id - kLobbyNameFirst);
    } else if (id == kLobbyChatToggle) {
        if (lobby.remoteOn && !receivingMaps) {
            if (chatShowing)
                TurnChatOff(true);
            else
                TurnChatOn(true);
        }
    }
}

void LobbyWindow::ShowWidget(int id) {
    Widget* w = GetWidget(id);
    if (!w) return;
    Show(w);
    w->Enable(IsHost() || saveMode);
}

void LobbyWindow::UpdateMainWindow() {
    ShowWidget(kLobbyScenarioOptions);
    ShowWidget(kLobbyAdvancedOptions);
    if (lobby.videoGameState == 1 || lobby.videoGameState == 3) ShowWidget(kLobbyRandomMapOptions);  // g_gameContextFeatures[state].test(1)
    for (int id = kLobbyDifficultyFirst; id <= kLobbyDifficultyLast; ++id) ShowWidget(id);
    ShowWidget(kLobbyBegin);
    if (selectionHeaders.empty() && loadMode) GetWidget(kLobbyBegin)->Enable(false);
}

void LobbyWindow::TurnOffScenarioOptions() {
    Hide(GetWidget(101));
    Hide(GetWidget(361));
    for (int i = 0; i < lobby.visibleRows; ++i) Hide(GetWidget(i + kLobbyFileRowFirst));
    Hide(fileSlider);
    for (int id = kLobbySizeFilterSmall; id <= kLobbySizeFilterAll; ++id) Hide(GetWidget(id));
    for (int id = kLobbySortPlayers; id <= kLobbySortLoss; ++id) Hide(GetWidget(id));
    inScenarioOptions = false;
    PlaceReplayTabs();
}

void LobbyWindow::TurnOffAdvancedOptions() {
    KeepHdSeats();  // HiHook 0x581df0
    if (loadMode && !IsMultiPlayer()) return;
    if (saveMode) return;
    if (!IsMultiPlayer()) SetFocus(-1);
    Hide(GetWidget(102));
    Hide(durationSlider);
    for (int i = 0; i < kNumPlayers; ++i) {
        Hide(GetWidget(i + kLobbyPlayerTypeFirst));
        Hide(GetWidget(i + kLobbyHandicapFirst));
        Hide(GetWidget(i + kLobbyNameFirst));
        Hide(GetWidget(i + kLobbyPlayerPosFirst));
        if (!IsMultiPlayer()) Hide(GetWidget(i + kLobbyNameEditFirst));
        for (int base : {kLobbyTownPrevFirst, kLobbyTownNextFirst, kLobbyHeroPrevFirst, kLobbyHeroNextFirst, kLobbyBonusPrevFirst, kLobbyBonusNextFirst, kLobbyHeroDetailFirst, kLobbyTownDetailFirst, kLobbyBonusDetailFirst}) Hide(GetWidget(i + base));
    }
    Hide(GetWidget(339));
    Hide(GetWidget(340));
    Hide(GetWidget(townHeadingId));
    Hide(GetWidget(343));
    Hide(GetWidget(344));
    playersPlayerPos = -1;
    inAdvancedOptions = false;
}

void LobbyWindow::HideRandomMapOptions() {
    if (saveMode || (loadMode && !IsMultiPlayer())) return;
    ShowHdSetup(false);
    Hide(GetWidget(103));
    for (int id = kLobbyRmgSizeLabel; id <= kLobbyRmgShowMaps; ++id) Hide(GetWidget(id));
    inFilterOptions = false;
}

// ---- The right-click popups (processRightSelect 0x5822d0) ----

namespace {
// GENERAL_TEXT_* of the popups.
constexpr int kTextStartingHeroCaption = 78, kTextHeroSpecialtyCaption = 79, kTextAssociatedCreatures = 80,
              kTextTownAlignmentCaption = 81, kTextArtifactBonus = 84, kTextGoldBonus = 85, kTextResourceBonus = 86,
              kTextRandomBonus = 87, kTextStartingGoldRange = 88, kTextResourceBonusDefaultCaption = 90,
              kTextStartingArtifactDescription = 91, kTextStartingGoldDescription = 93,
              kTextResourceBonusDefaultDescription = 94, kTextStartingRandomBonusDescription = 95,
              kTextRandomHeroCaption = 102, kTextRandomHeroDescription = 103, kTextRandomTownCaption = 104,
              kTextRandomTownDescription = 105, kTextTeamNumberFormat = 657, kTextTeamAlignmentsCaption = 658;
}  // namespace

// getResourceBonusCaption GOG 0x576e00 / getResourceBonusDescription GOG 0x576e80: Rampart, Tower, Inferno and Conflux,
// Dungeon have their own lines.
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

void LobbyWindow::ShowTownPopup(int townType) {
    screens::ScreenWorld& sw = lw.Screens();
    if (townType < 0 || townType > kLastTown || !townPix) {
        sw.Refuse(__LINE__);  // past the town tables
        return;
    }
    const auto& creatures = *lw.heroTables->creatures;
    int32_t ids[game::kDwellingLevelCount];
    const char* names[game::kDwellingLevelCount];
    for (int slot = 0; slot < game::kDwellingLevelCount; ++slot) {
        ids[slot] = game::kTownCreatures[townType][slot];
        names[slot] = size_t(ids[slot]) < creatures.size() ? creatures[size_t(ids[slot])].nameSingular.c_str() : "";
    }
    TownDlg dlg(ui, !saveMode && !loadMode);
    if (!dlg.CreateWin(townPix, TownFrame(townType), screens::ArrayText(sw.db->texts, kArrayTownTypes, townType + 1),
                       sw.General(kTextTownAlignmentCaption), sw.General(kTextAssociatedCreatures), ids, names)) {
        sw.Refuse(__LINE__);
        return;
    }
    dlg.DoModal(false);
    ++popupsShown;
}

bool LobbyWindow::ProcessRightSelect(int id) {
    if (id >= kLobbyFileRowFirst && id <= kLobbyFileRowLast) return true;  // the file rows
    screens::ScreenWorld& sw = lw.Screens();
    const auto general = [&](int line) { return sw.General(line); };
    const bool gameMode = !saveMode && !loadMode;
    const auto after = [&] {
        DisplayChat();  // the network lobby's chat pane redrawn over the popup's place
        DrawWindow(false, kAllWidgetsLow, kAllWidgetsHigh);
        Update();
    };
    if (id >= kLobbyHeroDetailFirst && id <= kLobbyHeroDetailLast) {
        const int pos = id - kLobbyHeroDetailFirst;
        if (loadMode) {
            // The saved game's starting hero: CHeroDlg when it has a portrait.
            const int heroId = SetupI32(lobby.setup, setup::kStartingHero + 4 * size_t(pos));
            const int face = GetDisplayFace(pos);
            const std::string name = GetHeroName(pos);
            if (face != -1) {
                const auto& heroes = lw.Game().heroes;
                if (heroId < 0 || size_t(heroId) >= heroes.size() || !HeroPixAt(face) || !heroSpecificAbility) {
                    sw.Refuse(__LINE__);  // getHeroReference / m_heroPix outside their tables
                    return true;
                }
                const game::HeroState& h = heroes[size_t(heroId)];
                const char* specialty = screens::SpecialtyShortText(sw, h);
                if (!specialty) {
                    sw.Refuse(__LINE__);
                    return true;
                }
                const std::string className = screens::HeroClassName(sw, h);
                HeroDlg dlg(ui, gameMode);
                if (!dlg.CreateWin(HeroPixAt(face), name.c_str(), heroSpecificAbility, heroId, specialty,
                                   className.c_str(), general(kTextStartingHeroCaption), general(kTextHeroSpecialtyCaption))) {
                    sw.Refuse(__LINE__);
                    return true;
                }
                dlg.DoModal(false);
                ++popupsShown;
            }
            after();
            return true;
        }
        LobbyPlayer& player = PlayerOrComputer(pos);
        if (player.heroIndex == -1 && !HasRandomHero(pos) && !HasNonRandomHero(pos)) return true;
        const int face = GetDisplayFace(pos);
        if (player.heroIndex == -1 && face == -1) {
            if (!randomHeroBmp) {
                sw.Refuse(__LINE__);
                return true;
            }
            BonusDlg dlg(ui, gameMode);
            dlg.CreateWin(general(kTextRandomHeroCaption), randomHeroBmp, general(kTextRandom), general(kTextRandomHeroDescription));
            dlg.DoModal(false);
            ++popupsShown;
        } else {
            const int heroId = GetHeroInPos(pos);
            if (heroId != -1 && HdSetupOn() && randomMapSelected) {  // 0x58285c
                ShowHdHeroPopup(heroId);
                ++popupsShown;
            } else if (heroId != -1) {
                const std::string name = GetHeroName(pos);
                const auto& heroes = lw.Game().heroes;
                // m_heroPix[displayFace] unchecked: a seat whose player holds a face index but whose map hero is fixed
                // and none (a network seat: the host's record, a client's face request) has the face -1 - the
                // pointer before the array, m_panels[7] (+0xc4), drawn as the portrait (UI round 15); a map's
                // portrait byte reaches the bitmaps after it (HeroPixAt).
                res::Pcx8Resource* const picture = HeroPixAt(face);
                if (heroId < 0 || size_t(heroId) >= heroes.size() || !picture || !heroSpecificAbility) {
                    sw.Refuse(__LINE__);
                    return true;
                }
                const game::HeroState& h = heroes[size_t(heroId)];
                const char* specialty = screens::SpecialtyShortText(sw, h);
                if (!specialty) {
                    sw.Refuse(__LINE__);
                    return true;
                }
                const std::string className = screens::HeroClassName(sw, h);
                HeroDlg dlg(ui, gameMode);
                if (!dlg.CreateWin(picture, name.c_str(), heroSpecificAbility, heroId,
                                   specialty, className.c_str(),
                                   general(kTextStartingHeroCaption), general(kTextHeroSpecialtyCaption))) {
                    sw.Refuse(__LINE__);
                    return true;
                }
                dlg.DoModal(false);
            ++popupsShown;
            }
        }
        after();
        return true;
    }
    if (id >= kLobbyTownDetailFirst && id <= kLobbyTownDetailLast) {
        const int pos = id - kLobbyTownDetailFirst;
        // covers: getAlignmentCount GOG 0x5132b0 via GetDisplayTown -> HasMultipleTowns -> HasMultipleTowns -> AlignmentCount
        const int townType = loadMode ? SetupI32(lobby.setup, setup::kAlignment + 4 * size_t(pos)) : GetDisplayTown(pos);
        if (townType == -1) {
            if (!randomTownBmp) {
                sw.Refuse(__LINE__);
                return true;
            }
            BonusDlg dlg(ui, gameMode);
            dlg.CreateWin(general(kTextRandomTownCaption), randomTownBmp, general(kTextRandom), general(kTextRandomTownDescription));
            dlg.DoModal(false);
            ++popupsShown;
        } else {
            ShowTownPopup(townType);
        }
        after();
        return true;
    }
    if (id >= kLobbyBonusDetailFirst && id <= kLobbyBonusDetailLast) {
        const int pos = id - kLobbyBonusDetailFirst;
        int sprite = 9;
        const char* header = "";
        const char* bonusEx = "";
        const char* desc = "";
        int bonus = 3, townType = 0;
        if (loadMode) {
            bonus = SetupI8(lobby.setup, setup::kStartingBonus + size_t(pos));
            townType = SetupI32(lobby.setup, setup::kAlignment + 4 * size_t(pos));
        } else {
            bonus = PlayerOrComputer(pos).startBonusIndex;
            townType = GetDisplayTown(pos);
        }
        switch (bonus) {
        case 0:
            header = general(kTextArtifactBonus);
            desc = general(kTextStartingArtifactDescription);
            break;
        case 1:
            header = general(kTextGoldBonus);
            sprite = 8;
            bonusEx = general(kTextStartingGoldRange);
            desc = general(kTextStartingGoldDescription);
            break;
        case 2:
            header = general(kTextResourceBonus);
            sprite = townType == 8 ? 3 : townType;
            bonusEx = general(ResourceBonusLine(townType, false));
            desc = general(ResourceBonusLine(townType, true));
            break;
        case 3:
            header = general(kTextRandomBonus);
            sprite = 10;
            desc = general(kTextStartingRandomBonusDescription);
            break;
        default: break;
        }
        if (sprite == -1) sprite = 0;
        if (!resource || sprite < 0) {
            sw.Refuse(__LINE__);
            return true;
        }
        BonusDlg dlg(ui, gameMode);
        if (!dlg.CreateWin(header, resource, sprite, bonusEx, desc)) {
            sw.Refuse(__LINE__);
            return true;
        }
        dlg.DoModal(false);
            ++popupsShown;
        after();
        return true;
    }
    if (id == kLobbyTeamAlignment) {
        const map::MapHeader& h = lw.Game().map.header;
        // game::onSameTeam GOG 0x5296d0: the team bytes alone (the header's readers write each seat's own team when
        // the map has none; a header that no reader wrote - all zero - is one team).
        auto sameTeam = [&](int a, int b) { return h.U8(hdr::kTeams + size_t(a)) == h.U8(hdr::kTeams + size_t(b)); };
        TeamAlignmentDlg dlg(ui, gameMode, lobby.setup.data() + setup::kPlayerPos, sameTeam);
        dlg.CreateWin(general(kTextTeamAlignmentsCaption), general(kTextTeamNumberFormat));
        dlg.DoModal(false);
            ++popupsShown;
        after();
        return true;
    }
    if (WindowEx::ProcessRightSelect(id)) after();
    return true;
}

// ---- The save mode ----

// savedGameExists (inlined in saveValid): games\<name><g_saveGameSuffix> opens.
bool LobbyWindow::SavedGameExists(const std::string& name) {
    uint64_t time = 0;
    return lw.host->FileTime(FolderDir("games"), name + lobby.saveGameSuffix, time);
}

// saveValid 0x577360: enough disk space, a name (up to its first dot), the overwrite question for an existing save;
// the name then goes to g_saveGameName and, with the suffix, to g_newGameFileName.
// saveValid's char name[100] and savedGameExists' char tempText[100] (the original's stack locals).
constexpr size_t kSaveNameLocalSize = 100;

bool LobbyWindow::SaveValid(const std::string& filename) {
    screens::ScreenWorld& sw = lw.Screens();
    // host: AvailableDiskSpace - getAvailableDiskSpace GOG 0x50c7a0 (the free bytes of the game's drive)
    if (lw.menu->host->AvailableDiskSpace() < 0x100000) {  // getAvailableDiskSpace GOG 0x50c7a0 (the host's)
        Dialog(sw, sw.General(kTextInsufficientSaveDiskSpace));
        return false;
    }
    // strcpy into char name[100]: a name of 100 characters or more runs past the local (the original's stack - a
    // return address overwritten): refused.
    if (filename.size() >= kSaveNameLocalSize) return sw.Refuse(__LINE__), false;
    std::string name = filename;
    StrtokDot(name);
    if (name.empty()) return false;
    ui.wm->dialogReturn = 0x7805;  // DIALOG_RETURN_ACCEPT
    // savedGameExists (inlined): sprintf(char tempText[100], "%s%s", name, g_saveGameSuffix) - past the local the same.
    if (name.size() + std::strlen(lobby.saveGameSuffix.c_str()) >= kSaveNameLocalSize) return sw.Refuse(__LINE__), false;
    if (SavedGameExists(name)) {
        screens::NormalDialogArgs a;
        a.text = screens::Format1(sw.General(kTextOverwriteSavePrompt), name.c_str());
        a.type = 2;
        sw.host->NormalDialog(a);
    }
    if (ui.wm->dialogReturn != 0x7805) return false;
    lobby.saveGameName = name;
    lobby.newGameFileName = name + lobby.saveGameSuffix;
    if (HdNamedByPlayer(filename)) lobby.hdHotSeatSaved = true;  // HD+'s HiHook 0x5776e0 (HW_SOD 0x10005690)
    return true;
}

// Inlined here: CMapHeaderData::operator= GOG 0x457cb0 (the header's copy, with its string and vector copies
// FUN_005093c0 GOG 0x5093c0 and FUN_00404140 GOG 0x404140) and playerData::operator= GOG 0x58f750 (the players'
// records), as the model's copies.
// backupGameHeaders GOG 0x577530
void LobbyWindow::BackupGameHeaders() {
    const map::NewMapGame& g = lw.Game();
    saveHeader = std::make_unique<SaveHeaderBackup>();
    SaveHeaderBackup& b = *saveHeader;
    b.header = g.map.header;
    b.setup = lobby.setup;
    b.players = g.players;
    b.heroOwner.assign(g.map.scenario.heroOwner.begin(), g.map.scenario.heroOwner.end());
    b.playerDisabled = lobby.playerDisabled;
    b.netLocalGamePos = lobby.netLocalGamePos;  // g_saveCurPlayer = g_netLocalGamePos
}

// backupGameHeaders GOG 0x577530 the other way: (g_game, g_saveHeader)
void LobbyWindow::RestoreGameHeaders() {
    if (!saveHeader) return;
    map::NewMapGame& g = lw.Game();
    const SaveHeaderBackup& b = *saveHeader;
    g.map.header = b.header;
    lobby.setup = b.setup;
    lw.host->GameSetupWritten();
    g.players = b.players;
    std::copy(b.heroOwner.begin(), b.heroOwner.end(), g.map.scenario.heroOwner.begin());
    lobby.playerDisabled = b.playerDisabled;
    lobby.netLocalGamePos = b.netLocalGamePos;  // g_netLocalGamePos = g_saveCurPlayer
}

SaveGameEdit::SaveGameEdit(Ui& u, LobbyWindow& l, const char* t)
    : TextEntry(u, 35, 542, 342, 21, 61, t, "smalfont.fnt", kWhite, kVCenter, nullptr, 0, 160, 0x100, 0, 7, 5), lobby(l) {}

// ignoreKey 0x57cfe0: the keys a file name cannot hold (with the Shift and Ctrl states of the moment).
bool SaveGameEdit::IgnoreKey(const Message& msg) const {
    const int q = ui.host ? ui.host->CurrentQualifiers() : 0;
    const bool shift = (q & 1) != 0, ctrl = (q & 4) != 0;
    switch (msg.codeX) {
    case kKeyKpDecimal: return ctrl;
    case 0x34: return true;  // KEYCODE_PERIOD (with Shift too)
    case 0x03: case 0x06: case 0x09: case 0x27: case 0x28: case 0x33:  // 2 5 8 ; ' ,
        return shift;
    case 0x29:  // ` (~); HD's H3.TextColor lets '~' through (0x57d394, the key's row of the exe's switch)
        return shift && !mod::Current().hd.textColors;
    case kKeyEscape: case kKeyTab: case kKeyEnter: case 0x2b: case 0x35:  // \ /
    case kKeyKp8: case kKeyKp9: case kKeyKp2: case kKeyKp3:
        return true;
    default: return false;
    }
}

// onKeyPress 0x57d0b0: a name other than the selected file's (case-insensitive) deselects the row.
int SaveGameEdit::OnKeyPress(Message& msg) {
    const int ret = TextEntry::OnKeyPress(msg);
    if (_stricmp(text.c_str(), lobby.lobby.newGameFileName.c_str()) != 0 && lobby.currentMap != -1)
        lobby.SetCurrentMap(-1, true);
    return ret;
}

// ---- The names' edits ----

EnterNameEdit::EnterNameEdit(Ui& u, LobbyWindow& l, int x0, int y0, int id0)
    : TextEntry(u, x0, y0, 97, 17, 21, "", "smalfont.fnt", kPrimary, 0, nullptr, 0, id0, 0x100, 0, 7, 5), lobby(l) {}

int EnterNameEdit::OnEnter() {
    Hide(this);
    lobby.OnNameChange(id - kLobbyNameEditFirst, text.c_str());
    return 1;
}

int EnterNameEdit::OnKeyPress(Message& msg) {
    if (CharPressed(msg) == kKeyEnter) return OnEnter();
    return TextEntry::OnKeyPress(msg);
}

void EnterNameEdit::OnKillFocus() {
    OnEnter();
    TextEntry::OnKillFocus();
}

void LobbyWindow::OnNameClick(int pos) {
    if (IsMultiPlayer()) return;
    SetFocus(-1);
    LobbyPlayer* player = GetThisPlayer();
    if (!player || player->playerPos != pos) return;
    auto* edit = static_cast<TextWidget*>(GetWidget(pos + kLobbyNameEditFirst));
    const int colorPos = CalcPosition(pos);
    if (!edit) return;
    if (panels[size_t(pos)])
        DrawPcx8(panels[size_t(pos)]->pcx, edit->x - kSeatPanelX, edit->y - kSeatPanelY - colorPos * kSeatRowH, edit->width, edit->height, ui.Screen(),
                 x + kSeatPanelX, kSeatPanelY + colorPos * kSeatRowH, true);
    edit->SetText(HandlerName(*player).c_str());
    Show(edit);
    auto* name = static_cast<TextWidget*>(GetWidget(pos + kLobbyNameFirst));
    Hide(name);
    name->SetText(HandlerName(*player).c_str());
    SetFocus(pos + 353);
}

void LobbyWindow::OnNameChange(int pos, const char* name) {
    LobbyPlayer* player = GetPlayerInPos(pos);
    SetFocus(-1);
    if (!player) {
        lw.Screens().Refuse(__LINE__);  // the name widget gets the null seat's name
        return;
    }
    if (!HandlerStrcpy(*player, name)) lw.Screens().Refuse(__LINE__);  // strcpy
    lobby.networkDefaultName = name;
    lw.host->WritePrefs();
    static_cast<TextWidget*>(GetWidget(pos + kLobbyNameFirst))->SetText(HandlerName(*player).c_str());
    DrawHeroAdvancedOption(pos, true, -1);
}

}  // namespace h3::ui::menu
