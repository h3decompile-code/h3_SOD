// The game's windows as whole pictures against HD Mod's (hd_picture.h): each window's ordinary diff test runs on a
// surface of the stand copy's size and depth, with HD's code drawing the image's side; once with HD Mod as shipped and
// once with SoD_SP too.
#include <windows.h>

#include <cstring>
#include <deque>
#include <string>

#include "difftest/hd_options.h"
#include "difftest/hd_picture.h"
#include "difftest/screen_stand.h"
#include "difftest/superrus_rows.h"
#include "difftest/ui_stand.h"
#include "h3/content/text.h"
#include "h3/mod/options.h"
#include "h3/ui/layout.h"
#include "h3/ui/window.h"
#include "test.h"

namespace menuoptions {
extern void (*openInImage)();
extern bool russian;
}  // namespace menuoptions

namespace {
// HD's meeting button "close, select the right hero" (0x01030860's case 500) moves the map to the hero through the
// adventure manager, which has no map here. Those calls do nothing; the selected hero (HD writes the player's record
// itself) is compared by the calls' list and with the game's bytes.
struct MeetingMap {
    static void __fastcall SeedTo(void*, void*, uint32_t) {
        const uint8_t* player = ref::CallThis<uint8_t*>(kLocalPlayer, static_cast<void*>(scrstand::Screens::Current()->refGame));
        int32_t hero;
        std::memcpy(&hero, player + 4, 4);
        scrstand::Screens::Current()->refCalls.push_back("select " + std::to_string(hero));
    }
    static void* __fastcall ThreeArguments(void*, void*, int, int, int) {
        static uint8_t cell[0x40] = {};
        return cell;
    }
    static constexpr uistand::GogAddr kLocalPlayer = 0x4ce9b0;
    static constexpr uint32_t kSeedTo = 0x419400, kDraw = 0x418d30, kCellAt = 0x4086d0;  // ENG
    std::deque<uistand::BytePatch> patches;
    MeetingMap() {
        patches.emplace_back(kSeedTo, uistand::Jump(kSeedTo, reinterpret_cast<const void*>(&SeedTo)));
        for (uint32_t at : {kDraw, kCellAt}) patches.emplace_back(at, uistand::Jump(at, reinterpret_cast<const void*>(&ThreeArguments)));
    }
};

bool CombatScreen(const char* test) {
    return std::strncmp(test, "Diff_CombatScreen", 17) == 0 || std::strcmp(test, "Diff_CombatInput") == 0;
}

// Tests on the plain UI stand (uistand::Session): they compare the whole surface after every call themselves.
bool ComparesItself(const char* test) {
    for (const char* name : {"Diff_LoadingProgressBar", "Diff_Uitest10_RandomMapProgress", "Diff_UiNormalDialog", "Diff_UiExtendedDialog",
                             "Diff_UiDialogFrames", "Diff_UiSubWindow", "Diff_NetDialogs_Animated", "Diff_NetDialogs_Waits",
                             "Diff_NetDialogs_Transfer", "Diff_MouseManager", "Diff_UiFades"})
        if (std::strcmp(test, name) == 0) return true;
    return false;
}

// pictures: the stage compares them (else the test itself does). advMgr: HD.UI.Ext.AdvMgr as shipped (on); off, its
// handlers of the adventure manager's input are out of the image, the original's own patched code runs instead.
void Run(const char* name, hdpicture::Mods mods, const char* test, bool pictures = true, bool advMgr = true) {
    hdpicture::Stage::Setup setup;
    if (!advMgr) {
        for (uint32_t at : {0x408710, 0x408955, 0x409740, 0x4099d0}) setup.leaveOut.push_back(at);
        // The keys R, G, B, F5 go with it; the costumes on the digits (HD.Suits), in the same chain, stay.
        setup.without = "HD.SoD";
        setup.withoutAt = {0x4089dc};
    }
    setup.invite = std::strncmp(name, "TavernInvite", 12) == 0;
    // HD.TE's scenario window: titles, names, the hot seat's second name (the random map's page: hd_diff_random_map.cpp).
    if (std::strncmp(name, "Setup", 5) == 0) setup.scenario = true;
    // The town's test plays the Castle Gate's hero list with a stand-in at the original's dialog; HD's own dialog there
    // (HD.UI.Ext.TownPortalDlg) is compared by its test in hd_diff_adventure.cpp.
    if (std::strcmp(test, "Diff_TownScreen") == 0) setup.leaveOut.push_back(0x5d88a0);
    setup.plain = ComparesItself(test) && std::strncmp(test, "Diff_NetDialogs", 15) != 0;
    // The game's own pointer: HD.scx2 shows the system's cursors instead
    // (HdSprites_Cursors*) and stands in one chain with HD.SoD's hook of the scrolls at 0x50cea0.
    if (std::strcmp(test, "Diff_MouseManager") == 0) setup.leaveOut = {0x50cea0};
    for (const char* wait : {"Diff_MainMenuLostGame", "Diff_MainMenuCredits", "Diff_MouseManager"})
        if (std::strcmp(test, wait) == 0) setup.soundManager = true;
    setup.battle = std::strcmp(test, "Diff_CombatWindow") == 0 || std::strcmp(test, "Diff_CombatChat") == 0 || CombatScreen(test);
    hdpicture::Stage stage(name, mods, setup);
    if (!stage.Problem().empty()) SKIP(stage.Problem());
    // (This test makes the 16-bit surfaces of the pointer's own functions itself.)
    if (std::strcmp(test, "Diff_MouseManager") == 0 && uistand::g_surface.deep) SKIP("the pointer's surfaces of the test have 16 bits");
    if (std::strcmp(test, "Diff_TownScreen") == 0 || std::strcmp(test, "Diff_AdvManagerInput") == 0) h3::mod::Current().hd.townPortalDlg = false;
    if (!advMgr) h3::mod::Current().hd.extAdvMgr = h3::mod::Current().hd.mapRules = false;  // (HD+'s Space is in 0x408710's chain)
    // The lists of the right panel, on both sides alike (HD's adventure window sets them; here none is made).
    if (std::strcmp(test, "Diff_AdvManagerInput") == 0) {
        const h3::ui::AdvLists l =
            advMgr && uistand::g_surface.h >= h3::ui::AdvLists::kMinHeight ? h3::ui::AdvLists::Extended() : h3::ui::AdvLists();
        const std::pair<const char*, int> numbers[] = {
            {"HD.AdvMgr.ID15", l.portrait0}, {"HD.AdvMgr.ID20", l.movement0}, {"HD.AdvMgr.ID25", l.mana0},
            {"HD.AdvMgr.ID32", l.town0},     {"HD.AdvMgr.ID39", l.locator0},  {"HD.AdvMgr.HeroList.L", l.heroes},
            {"HD.AdvMgr.TownList.L", l.towns}};
        for (const auto& [var, value] : numbers)
            if (int32_t* at = hdopt::HdVariable(var)) *at = value;
    }
    if (std::strcmp(test, "Diff_MapSystemOptions") == 0) {
        const char* language = reinterpret_cast<const char*>(uintptr_t(*hdopt::HdVariable("HD.Language")));
        menuoptions::russian = language && _strnicmp(language, "#ru", 3) == 0;
    }
    std::unique_ptr<MeetingMap> meetingMap;
    // (The turn screens' adventure window has no map either.)
    if (std::strcmp(test, "Diff_HeroMeeting") == 0 || std::strcmp(test, "Diff_ComputerScreen") == 0 ||
        std::strcmp(test, "Diff_TownExchange") == 0)
        meetingMap = std::make_unique<MeetingMap>();
    // SoD_SP's jump that keeps a moved count over 32767 whole: it writes its preferred load address in, which it does not get here.
    struct Stubs {
        std::vector<hdopt::SavedSite> sites;
        ~Stubs() { hdopt::RestoreStubs(sites); }
    } stubs;
    if (std::strcmp(test, "Diff_TownExchange") == 0 && h3::mod::Current().sodsp.fixCreaturesOverflow && !h3::mod::Current().hd.aiRules)
        CHECK_EQ(hdopt::InstallSodSpStubs(hdopt::CreaturesOverflowStubs(), &stubs.sites), 4);
    // The Russian game's menus, as HD places them (the pictures are Russian).
    std::unique_ptr<superrus::PackIniScope> packIni;
    if (std::strncmp(test, "Diff_MainMenu", 13) == 0) packIni = std::make_unique<superrus::PackIniScope>();
    bool found = false;
    for (const test::Case& c : test::Registry())
        if (std::strcmp(c.name, test) == 0) found = true, c.fn();
    CHECK(found);
    if (test::Current().skipped) return;
    if (!pictures) return;
    stage.Print();
    // (The combat screen's tests compare the whole surface themselves, after every blit too: ScreenSum. So does the map's
    // drawing of View World.)
    CHECK(stage.Compared() > 0 || CombatScreen(test) || ComparesItself(test) || std::strcmp(test, "Diff_AdvViewWorld") == 0);
}
}  // namespace

#define HD_PICTURE(window, test)                                                                         \
    TEST(HdPicture_##window##_Hd) { Run(#window "_Hd", hdpicture::Mods::kHd, test); }                               \
    TEST(HdPicture_##window##_SodSp) { Run(#window "_SodSp", hdpicture::Mods::kHdSodSp, test); }

HD_PICTURE(HeroScreen, "Diff_HeroScreen")
HD_PICTURE(HeroMeeting, "Diff_HeroMeeting")
HD_PICTURE(LevelUp, "Diff_LevelUpWindow")
HD_PICTURE(Creature, "Diff_ViewArmyWindow")
HD_PICTURE(CreatureBattle, "Diff_ViewArmyBattle")
HD_PICTURE(Market, "Diff_TownMarketWindows")
HD_PICTURE(Overview, "Diff_MapKingdomOverview")
HD_PICTURE(Town, "Diff_TownScreen")
HD_PICTURE(TownExchange, "Diff_TownExchange")  // the pack ExchangeHeroesCastle (hd_diff_exchange.cpp)
HD_PICTURE(TownHall, "Diff_TownHall")
HD_PICTURE(TownRecruit, "Diff_TownRecruitWindow")
HD_PICTURE(TownCastle, "Diff_TownCastle")
HD_PICTURE(Tavern, "Diff_TownTavern")
HD_PICTURE(TavernInvite, "Diff_TownTavern")
HD_PICTURE(CombatWindow, "Diff_CombatWindow")
HD_PICTURE(Combat, "Diff_CombatScreen")
HD_PICTURE(CombatInput, "Diff_CombatInput")
HD_PICTURE(QuestLog, "HdAdv_QuestLogWindow")
HD_PICTURE(CombatOptions, "Diff_CombatOptionsWindow")
HD_PICTURE(AdvWindow, "Diff_AdvWindow")

// The results of a battle, and with HD's replay offered: HD+'s HiHook 0x46fe20 (0x010895b0) called on the image's window
// after its constructor, the state 0x01119278 as in a battle's first fight or a later one.
HD_PICTURE(CombatResults, "Diff_CombatResultsWindow")
namespace combatreplay {
extern void (*afterConstructor)(void* window);
extern std::string question;
}  // namespace combatreplay
namespace {
void OfferReplay(void* window) {
    constexpr uint32_t kResultsRva = 0x895b0, kStateRva = 0x119278;
    struct Hook {
        static void __fastcall Constructed(void*, void*, void*, void*, int, int, int, int) {}
        static void* __stdcall Default(void*) { return reinterpret_cast<void*>(&Constructed); }
    };
    void* table[16] = {};
    table[0x2c / 4] = reinterpret_cast<void*>(&Hook::Default);
    void* hook[1] = {table};
    static bool later = false;
    later = !later;
    uint8_t* dll = reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll"));
    int32_t& state = *reinterpret_cast<int32_t*>(dll + kStateRva);
    state = later ? 4 : 1;
    reinterpret_cast<void*(__stdcall*)(void*, void*, void*, void*, int, int, int, int)>(dll + kResultsRva)(
        hook, window, nullptr, nullptr, 0, 0, 0, 0);
    state = 0;
}
void ReplayWindow(const char* name, hdpicture::Mods mods) {
    {  // our text in the language of the stand's files, whatever ran before in the process
        h3::content::TextStore& texts = h3::content::Texts();
        const h3::content::TextStore saved = texts;
        texts.LoadFolder(h3::content::kCoreOwner, std::string(H3_REPO_DIR) + "/lang");
        texts.SetLanguage("ru"), texts.SetGameLanguage("ru");
        combatreplay::question = h3::content::CoreGameText("hd.battle.apply");
        texts = saved;
    }
    combatreplay::afterConstructor = &OfferReplay;
    struct Off {
        ~Off() { combatreplay::afterConstructor = nullptr; }
    } off;
    Run(name, mods, "Diff_CombatResultsWindow");
}
}  // namespace
TEST(HdPicture_CombatReplay_Hd) { ReplayWindow("CombatReplay_Hd", hdpicture::Mods::kHd); }
TEST(HdPicture_CombatReplay_SodSp) { ReplayWindow("CombatReplay_SodSp", hdpicture::Mods::kHdSodSp); }

// The menus, the campaign's screens, the dialogs (2026-12-24).
HD_PICTURE(MainMenu, "Diff_MainMenu")
HD_PICTURE(GameType, "Diff_MainMenuGameType")
HD_PICTURE(HighScores, "Diff_MainMenuHighScores")
HD_PICTURE(AddHighScore, "Diff_MainMenuAddHighScore")
HD_PICTURE(Campaigns, "Diff_MainMenuCampaigns")
HD_PICTURE(CampaignSet, "Diff_MainMenuCampaignSetRussian")
HD_PICTURE(CustomCampaigns, "Diff_MainMenuCustomCampaigns")
HD_PICTURE(CampaignBrief, "Diff_MainMenuCampaignBrief")
HD_PICTURE(Credits, "Diff_MainMenuCredits")
HD_PICTURE(Congrats, "Diff_MainMenuCongratsWait")
HD_PICTURE(LostGame, "Diff_MainMenuLostGame")
HD_PICTURE(FramedVideo, "Diff_MainMenuFramedVideo")
HD_PICTURE(LobbyNewGame, "Diff_LobbyNewGame")
HD_PICTURE(LobbyOptions, "Diff_LobbyStartingOptions")
HD_PICTURE(LobbyRandomMap, "Diff_LobbyRandomMap")
HD_PICTURE(LobbyLoadGame, "Diff_LobbyLoadGame")
HD_PICTURE(LobbySaveGame, "Diff_LobbySaveGame")
HD_PICTURE(LobbyHotSeat, "Diff_LobbyHotSeat")
HD_PICTURE(LobbyPopups, "Diff_Uitest11_LobbyPopups")
HD_PICTURE(ScenarioInfo, "Diff_ScenarioInfoWindow")
HD_PICTURE(SetupScenarioInfo, "Diff_ScenarioInfoWindow")
TEST(HdPicture_SetupMultiPlayer_Hd) { Run("SetupMultiPlayer_Hd", hdpicture::Mods::kHd, "Diff_MultiPlayerWindow"); }
// (SoD_SP writes a return over the window's constructor: nothing of it to compare with.)
TEST(HdPicture_MultiPlayer_Hd) { Run("MultiPlayer_Hd", hdpicture::Mods::kHd, "Diff_MultiPlayerWindow"); }
HD_PICTURE(ComputerScreen, "Diff_ComputerScreen")
HD_PICTURE(ProgressBar, "Diff_LoadingProgressBar")
HD_PICTURE(RandomMapProgress, "Diff_Uitest10_RandomMapProgress")
HD_PICTURE(NormalDialog, "Diff_UiNormalDialog")
HD_PICTURE(ExtendedDialog, "Diff_UiExtendedDialog")
HD_PICTURE(DialogFrames, "Diff_UiDialogFrames")
HD_PICTURE(SubWindow, "Diff_UiSubWindow")
HD_PICTURE(NetAnimated, "Diff_NetDialogs_Animated")
HD_PICTURE(NetWaits, "Diff_NetDialogs_Waits")
HD_PICTURE(NetTransfer, "Diff_NetDialogs_Transfer")
HD_PICTURE(Mouse, "Diff_MouseManager")
HD_PICTURE(Fades, "Diff_UiFades")
HD_PICTURE(CombatBolt, "Diff_CombatScreen_Primitives")
HD_PICTURE(ViewWorldMap, "Diff_AdvViewWorld")
HD_PICTURE(ViewWorld, "Diff_MapViewWorldWindow")

// The windows of the map, the town and the hero that had no picture test (2026-12-25).
HD_PICTURE(AdventureOptions, "Diff_MapAdventureOptions")
HD_PICTURE(SystemOptions, "Diff_MapSystemOptions")
HD_PICTURE(Garrison, "Diff_MapGarrisonWindow")
HD_PICTURE(HillFort, "Diff_MapHillFortWindow")
HD_PICTURE(MapRecruit, "Diff_MapRecruitWindow")
HD_PICTURE(Sacrifice, "Diff_MapSacrificeWindow")
HD_PICTURE(University, "Diff_MapUniversityWindow")
// (Diff_MapPuzzleWindow runs without HD's own puzzle picture, which the game has: HdPicture_MapPuzzle compares the window.)
HD_PICTURE(DimensionDoor, "Diff_MapDimensionDoorWindow")
HD_PICTURE(TownGate, "Diff_MapTownGateWindow")
HD_PICTURE(ViewWorldPanel, "Diff_MapViewWorldPanel")
HD_PICTURE(Skeletons, "Diff_SkeletonTransformerWindow")
HD_PICTURE(Split, "Diff_SplitWindow")
HD_PICTURE(MageGuild, "Diff_TownMageGuild")
HD_PICTURE(Blacksmith, "Diff_TownBlacksmith")
HD_PICTURE(Shipyard, "Diff_TownShipyard")
HD_PICTURE(BuyBuild, "Diff_TownBuyBuild")
HD_PICTURE(ThievesGuild, "Diff_TownThievesGuild")
HD_PICTURE(TownUniversity, "Diff_TownUniversity")
HD_PICTURE(QuickRecruit, "Diff_TownQuickRecruit")
HD_PICTURE(SpellBook, "Diff_HeroSpellbook")
HD_PICTURE(CombatChat, "Diff_CombatChat")
// (Diff_DialogIconCaption and Diff_HeroPortraitsPastTable draw nothing: they compare the captions and names.)
// (Diff_DialogFrameClick shows nothing: it compares what a click answers.)
HD_PICTURE(MeetingNet, "Diff_HeroMeetingNet")
HD_PICTURE(CombatAnimation, "Diff_CombatScreen_Animation")
HD_PICTURE(CombatBallistic, "Diff_CombatScreen_Ballistic")
HD_PICTURE(CombatIdle, "Diff_CombatScreen_Idle")
// The mods' own windows on the adventure screen: HD's menu (F5), its town portal, SoD_SP's search, options and colours.
HD_PICTURE(HdMenu, "HdAdv_Menu")
HD_PICTURE(TownPortal, "HdAdv_TownPortalWindow")
TEST(HdPicture_Find_SodSp) { Run("Find_SodSp", hdpicture::Mods::kHdSodSp, "HdAdv_SodSpFindWindow"); }
TEST(HdPicture_SodSpOptions_SodSp) { Run("SodSpOptions_SodSp", hdpicture::Mods::kHdSodSp, "HdSodSp_OptionsWindow"); }
TEST(HdPicture_SodSpColours_SodSp) { Run("SodSpColours_SodSp", hdpicture::Mods::kHdSodSp, "HdSodSp_ColoursWindow"); }

// The system options over the main menu (HD.UI.MainMenu.ShowSysMenu): HD's handler of the menu's messages (0x01039080)
// given the key F5.
namespace {
void OpenOverMenu() {
    constexpr uint32_t kMenuHandlerRva = 0x39080;
    constexpr int32_t kKeyF5 = 0x3f;
    struct Hook {
        static int __stdcall Original(int32_t*) { return 0; }
        static void* __stdcall Default(void*) { return reinterpret_cast<void*>(&Original); }
    };
    void* table[16] = {};
    table[0x2c / 4] = reinterpret_cast<void*>(&Hook::Default);
    void* hook[1] = {table};
    int32_t message[8] = {h3::ui::kMsgKeyDown, kKeyF5};
    uint8_t* dll = reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll"));
    reinterpret_cast<int(__stdcall*)(void*, int32_t*)>(dll + kMenuHandlerRva)(hook, message);
}
void MenuOptions(const char* name, hdpicture::Mods mods) {
    menuoptions::openInImage = &OpenOverMenu;
    struct Off {
        ~Off() { menuoptions::openInImage = nullptr; }
    } off;
    Run(name, mods, "Diff_MapSystemOptions");
}
}  // namespace
TEST(HdPicture_MenuOptions_Hd) { MenuOptions("MenuOptions_Hd", hdpicture::Mods::kHd); }
TEST(HdPicture_MenuOptions_SodSp) { MenuOptions("MenuOptions_SodSp", hdpicture::Mods::kHdSodSp); }

// The adventure map's own tests (advmap_stand.h): they compare the screens and the calls themselves, on the same
// surfaces. SoD_SP changes nothing of the map's geometry: HD Mod alone.
#define HD_MAP(part, test) \
    TEST(HdPicture_Map##part) { Run("Map" #part, hdpicture::Mods::kHd, test, false); }

HD_MAP(Draw, "Diff_AdvMapDraw")
HD_MAP(Control, "Diff_AdvMapControl")
HD_MAP(Walk, "Diff_AdvMapWalk")
HD_MAP(Hover, "Diff_AdvMapHover")
HD_MAP(Pointer, "Diff_AdvMapPointer")
HD_PICTURE(QuickViews, "Diff_MapQuickViews")
HD_MAP(QuickViewPlaces, "Diff_MapQuickViewLevels")
HD_MAP(Input, "Diff_AdvManagerInput")
TEST(HdPicture_MapOriginalKeys) { Run("MapOriginalKeys", hdpicture::Mods::kHd, "Diff_AdvManagerInput", false, false); }

// The code of heroWindowManager::fadeToBlack 0x6036a0 and fadeFromBlack 0x6038a0 with HD's surface in it (its 22
// patches). HD never runs it on a larger screen (its hooks of fadeScreen 0x603210 and fadeFromBlack: the gate, which
// HdSprites_ compares), only where one side stays small (from 1024 x 600 to 4000 x 607): the hooks are left out and ours fades
// always, so the patched sizes are compared frame by frame at every size. In 32 bits HD.True32 has functions of its own.
TEST(HdPicture_MapFades) {
    hdpicture::Stage::Setup setup;
    constexpr uint32_t kFadeScreen = 0x603210, kFadeFromBlack = 0x6038a0;
    setup.leaveOut = {kFadeScreen, kFadeFromBlack};
    hdpicture::Stage stage("MapFades", hdpicture::Mods::kHd, setup);
    if (!stage.Problem().empty()) SKIP(stage.Problem());
    if (uistand::g_surface.deep) SKIP("16 bits only: HD.True32 replaces both functions");
    uistand::Session session;
    uistand::Stand& st = session.st;
    CHECK(st.Ok());
    if (!st.Ok()) return;
    h3::ui::SetLayout(uistand::g_surface.w, uistand::g_surface.h);
    st.SumBlits(true);
    size_t frames = 0;
    for (int k = 0; k < 6; ++k) {
        st.Reset(uint32_t(7001 + k));
        const bool expect = k % 2 != 0;
        for (int in = 0; in < 2; ++in) {
            const int inOut = in ? 0 : 1;
            uistand::g_clock = 1000;
            ref::CallThis<void>(kFadeScreen, static_cast<void*>(st.refWm), inOut, 4, int(expect && !in));
            uistand::g_clock = 1000;
            st.wm->FadeScreen(inOut, 4, expect && !in, true);
            frames += st.refBlits.size();
            CHECK(!st.refBlits.empty());
            CHECK(st.refBlits == st.host.blits);
            CHECK(st.refScreen == st.myScreen);
            CHECK_EQ(int(st.refWm[0x48]), int(st.wm->waitingForFadeIn));
        }
    }
    st.SumBlits(false);
    std::printf("  %d frames of fades compared\n", int(frames));
}
