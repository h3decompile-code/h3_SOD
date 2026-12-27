#pragma once
// earlySetup 0x4ed650 (GOG; ENG HD 0x4edce0): the once-only latch, initLogFile (empty), initMainClasses, getDesktopInfo,
// readPrefs and the full-screen fix, ResourceManager::SetPath(".\\DATA\\") and ResourceManager::Open(1, 1) (the
// prelude, EarlySetupPrelude); then the 57-step data chain with initializeCampaignMapTraitsTable (h3/game/database.h),
// NewfullMap::loadObjectTypeTemplates (h3/map/h3m_library.h), aiInitialize 0x4340e0 (type_AI_player::init(i) — the
// team := i — for the eight AI players and initializeArtifactEffects, h3/adv/ai_artifact.h), interpretCommandLine
// (h3/game/command_line.h), setupCDDrive (GOG: patched to return 7, no CD), loadAnimHeaders and loadSoundHeaders (the
// .vid and .snd directories, h3/res/vid.h, snd.h; nothing is played), the CD video scan (GOG: jumped over),
// button::s_clickSample = GetSample("button.wav") and initVars (inlined: the null sample, the game command, the
// palette, the game's view frame and setup file name "test.h3m", the timers, g_inSetup, the two menus by LoadMenu),
// and the latch. EarlySetup runs all of it. initMainClasses (the twelve managers) belongs to the caller. GOG has no
// resource-mode selection here (ENG HD calls 0x4ed280 instead of initLogFile). Notes: re/notes/startup.md.
#include <array>
#include <cstdint>
#include <string>

#include "h3/adv/ai_artifact.h"
#include "h3/game/command_line.h"
#include "h3/game/database.h"
#include "h3/game/game_ids.h"
#include "h3/game/prefs.h"
#include "h3/map/h3m_library.h"
#include "h3/res/loader.h"
#include "h3/res/lodset.h"
#include "h3/res/snd.h"
#include "h3/res/vid.h"

namespace h3::game {

class StartupHost : public PrefsHost {
public:
    // GetDC(0) + GetDeviceCaps(BITSPIXEL, HORZRES, VERTRES): false when there is no DC.
    virtual bool DesktopDeviceCaps(int32_t* bitsPerPixel, int32_t* width, int32_t* height) = 0;
    // The CRT's _fullpath(buf, path, 260).
    virtual std::string FullPath(const char* path) = 0;
};

struct StartupState {
    int32_t earlySetupDone = 0;  // 0x699580
    Prefs prefs;
    std::string resourcePath;    // ResourceManager's g_resourcePath (0x69e4f0)
};

constexpr const char* kFilesMissingMessage = "Files from Heroes III are missing.   Please reinstall Heroes III.";
constexpr const char* kResourcesUnavailableMessage = "Unable to initialize resources - possible disk problem.";

enum class PreludeResult {
    AlreadyDone,  // earlySetup returns 0
    Ready,        // the data chain comes next
    ShutDown,     // shutDown(*message): the archives did not open
};

// `mode` is the current resource mode (the LOD list table row).
void SetResourcePath(StartupState& s, StartupHost& host, const char* path);
PreludeResult EarlySetupPrelude(StartupState& s, StartupHost& host, Random& rng, res::LodSet& lods, int mode,
                                const char** message);

// --- earlySetup end to end ---

class EarlySetupHost : public StartupHost {
public:
    // initMainClasses 0x4edb40: new executive, inputManager, mouseManager, heroWindowManager, soundManager,
    // highScoreManager, game, advManager, combatManager, townManager, searchArray, philAI (the caller's objects).
    // host: InitMainClasses - mouseManager::mouseManager GOG 0x50cb50, heroWindowManager::heroWindowManager GOG 0x602170
    // host: InitMainClasses — soundManager::soundManager GOG 0x599760 (h3_game's Av holds the SoundManager, made with
    // the App before earlySetup)
    virtual void InitMainClasses() = 0;
    // LoadMenuA(g_instance, MAKEINTRESOURCE(id)): the menu handle.
    virtual uint32_t LoadMenu(int id) = 0;
};

constexpr int32_t kNoCdRequired = 7;  // setupCDDrive's result in GOG (CD_DRIVE_NUMBER_NO_CD_REQUIRED)
// setupCDDrive GOG 0x50c1c0: GOG Complete patched it to `mov eax, 7; ret` (no CD check): kNoCdRequired.
inline int32_t SetupCdDrive() { return kNoCdRequired; }
constexpr const char* kInitializationFailedMessage = "Initialization failed!";
constexpr const char* kDefaultScenarioName = "test.h3m";  // 0x67f5c8
constexpr const char* kButtonClickSample = "button.wav";  // 0x67f5d4

// initVars' globals and game fields.
struct InitVarsState {
    std::array<uint32_t, 2> nullSample{};  // g_nullSample2 0x699258, 0x69925c: := 0
    int32_t gameCommand = 0;               // g_gameCommand 0x6976d8: := -1
    uint32_t palette = 0;                  // g_palette 0x6985bc: := 0
    int32_t viewFrame = 0;                 // game +0x4e678: := 0
    std::string setupFileName;             // game +0x1f6d9 (strcpy): := "test.h3m"
    uint8_t setupFileInitialized = 0;      // game +0x1f841: := 0
    std::array<int32_t, 10> timers{};      // g_timers 0x698998: := 0
    int32_t inSetup = 0;                   // g_inSetup 0x698400: := 0
    uint32_t defaultMenu = 0, gameMenu = 0;  // 0x6989e4, 0x6989e8: menus 0x6e/0x70 (0x6f/0x71 with the cheat menus)
};

// What earlySetup builds (besides the managers): the startup state, the archives, the tables and texts, the object
// templates of the new game's map, the AI's teams and artifact effects, the command line's globals, the CD drive,
// the video and sound directories, the click sample and initVars' state.
struct EarlySetupState {
    StartupState startup;
    res::LodSet lods;
    GameDatabase db;
    map::ObjectImageRegistry images;
    map::ObjectLibrary library;            // g_game->worldMap's templates (game +0x1fb70)
    std::array<int16_t, kPlayerCount> aiTeams{};  // g_aiPlayers[i].m_team
    adv::ArtifactEffects artifactEffects;  // g_constArtifactEffects
    CommandLineState commandLine;          // the caller sets the command line (SetCommandLine)
    int32_t cdDrive = 0;                   // g_cdDriveNumber 0x69957c
    res::VideoSet videos;                  // loadAnimHeaders
    res::SoundSet sounds;                  // loadSoundHeaders
    res::SampleResource* clickSample = nullptr;  // button::s_clickSample 0x694da4
    InitVarsState vars;
};

// What earlySetup reads besides the host: the exe's data, the game directory (the .vid/.snd archives are opened
// relative to it), the resource mode, the build and a resource context to load through (its cache, pixel format and
// message callback; EarlySetup sets its archives, mode, disk prefix and sound set).
struct EarlySetupContext {
    const res::ExeImage* exe = nullptr;
    ExeLayout layout;
    uint32_t artifactEffectsVa = 0;  // initializeArtifactEffects' definition stream
    std::string gameDir;
    int mode = 3;
    bool rus = false;
    res::ResourceContext* resources = nullptr;
};

enum class EarlySetupResult {
    AlreadyDone,    // earlySetup returns 0
    Done,           // returns 1
    ShutDown,       // shutDown(*message) (does not return in the original)
    NotReproduced,  // objnames.txt or objects.txt missing (the original throws TRuntimeError) or a template the original
                    // mishandles
};

EarlySetupResult EarlySetup(EarlySetupState& s, EarlySetupHost& host, Random& rng, EarlySetupContext& c,
                            const char** message);

}  // namespace h3::game
