#include "h3/game/startup.h"

#include "h3/game/texts.h"

namespace h3::game {

// ResourceManager::SetPath GOG 0x55a5c0: g_resourcePath = _fullpath(path) (the host's FullPath: GetFullPathName).
void SetResourcePath(StartupState& s, StartupHost& host, const char* path) { s.resourcePath = host.FullPath(path); }

PreludeResult EarlySetupPrelude(StartupState& s, StartupHost& host, Random& rng, res::LodSet& lods, int mode,
                                const char** message) {
    if (s.earlySetupDone) return PreludeResult::AlreadyDone;
    int32_t bpp = 0, width = 0, height = 0;
    const bool haveDc = host.DesktopDeviceCaps(&bpp, &width, &height);
    const bool desktopOk = GetDesktopInfo(s.prefs, haveDc, bpp, width, height);
    ReadPrefs(s.prefs, host, rng);
    if (!s.prefs.config.window.fullScreen && !desktopOk) {
        s.prefs.config.window.fullScreen = 1;
        WritePrefsToRegistry(s.prefs, host);  // writePrefs
    }
    SetResourcePath(s, host, ".\\DATA\\");
    int error = 0;
    if (!lods.OpenArchives(s.resourcePath, mode, true, true, &error)) {
        *message = error == 1 ? kFilesMissingMessage : kResourcesUnavailableMessage;
        return PreludeResult::ShutDown;
    }
    return PreludeResult::Ready;
}

EarlySetupResult EarlySetup(EarlySetupState& s, EarlySetupHost& host, Random& rng, EarlySetupContext& c,
                            const char** message) {
    *message = nullptr;
    if (s.startup.earlySetupDone) return EarlySetupResult::AlreadyDone;
    host.InitMainClasses();  // after initLogFile, which does nothing
    if (EarlySetupPrelude(s.startup, host, rng, s.lods, c.mode, message) == PreludeResult::ShutDown)
        return EarlySetupResult::ShutDown;
    res::ResourceContext& rc = *c.resources;
    rc.lods = &s.lods;
    rc.mode = c.mode;
    rc.diskPrefix = c.rus ? std::string() : s.startup.resourcePath;  // ENG/GOG loaders try g_resourcePath + name first
    // The data chain; shutDown("Initialization failed!") at the first failure.
    // Its text steps are initializeCreatureGeneratorNames GOG 0x405d20, initializeExtraInfoText GOG 0x405d80,
    // initializeAdventureEventText GOG 0x49e0e0, initializeArtifactEventText GOG 0x49e100, initializeRandomSignText GOG
    // 0x49e140 and initializeRandomTavernText GOG 0x4b8410 (EarlySetupStep); initializeCampaignMapTraitsTable GOG
    // 0x45dee0 runs at the end (RunTextInit).
    if (!LoadEarlySetupData(rc, *c.exe, c.layout, s.db, false)) {
        *message = kInitializationFailedMessage;
        return EarlySetupResult::ShutDown;
    }
    // g_game->worldMap.loadObjectTypeTemplates() into the new game's (empty) lists.
    if (map::LoadObjectTypeTemplates(rc, s.images, s.library) != 0) return EarlySetupResult::NotReproduced;
    // aiInitialize.
    for (int16_t i = 0; i < kPlayerCount; ++i) s.aiTeams[size_t(i)] = i;
    if (!adv::LoadArtifactEffects(*c.exe, c.artifactEffectsVa, s.artifactEffects)) return EarlySetupResult::NotReproduced;
    // interpretCommandLine (it always returns 1; the usage text goes to shutDown).
    const res::TextFileResource* general = s.db.texts.File(TextFileId::General).res;
    if (!general) return EarlySetupResult::NotReproduced;
    if (const char* usage = InterpretCommandLine(s.commandLine, s.startup.prefs.showIntro, general->text)) {
        *message = usage;
        return EarlySetupResult::ShutDown;
    }
    s.cdDrive = SetupCdDrive();
    if (!s.videos.Open(c.gameDir, c.mode) || !s.sounds.Open(c.gameDir, c.mode)) {
        *message = kResourcesUnavailableMessage;
        return EarlySetupResult::ShutDown;
    }
    rc.sounds = &s.sounds;
    // The CD video scan runs only for a CD drive other than 0 and 7: never in GOG (it is also jumped over there).
    s.clickSample = res::LoadSample(rc, kButtonClickSample);
    // initVars.
    InitVarsState& v = s.vars;
    v.nullSample = {0, 0};
    v.gameCommand = -1;
    v.palette = 0;
    v.viewFrame = 0;
    v.setupFileName = kDefaultScenarioName;
    v.setupFileInitialized = 0;
    v.timers.fill(0);
    v.inSetup = 0;
    const bool cheats = s.commandLine.cheatMenus != 0;
    v.defaultMenu = host.LoadMenu(cheats ? 0x6f : 0x6e);
    v.gameMenu = host.LoadMenu(cheats ? 0x71 : 0x70);
    RunTextInit(TextInit::CampaignMapTraits, rc, *c.exe, c.layout.texts, s.db.texts);  // the result is not checked
    s.startup.earlySetupDone = 1;
    return EarlySetupResult::Done;
}

}  // namespace h3::game
