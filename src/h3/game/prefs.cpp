#include "h3/game/prefs.h"
#include "h3/mod/options.h"

#include <cstdio>
#include <cstring>

namespace h3::game {

namespace {

constexpr uint32_t kRegSz = 1;
constexpr uint32_t kRegDword = 4;
constexpr uint32_t kKeyAllAccess = 0xf003f;

// The CRT's _strcmpi in the C locale: ASCII letters fold to lower case.
int StrCmpI(const char* a, const char* b) {
    for (;; ++a, ++b) {
        int ca = static_cast<unsigned char>(*a), cb = static_cast<unsigned char>(*b);
        if (ca >= 'A' && ca <= 'Z') ca += 'a' - 'A';
        if (cb >= 'A' && cb <= 'Z') cb += 'a' - 'A';
        if (ca != cb) return ca - cb;
        if (!ca) return 0;
    }
}

// The bytes of g_config and the globals right after it, as one buffer (string operations of the original run past
// the fields).
uint8_t* Raw(Prefs& p) { return reinterpret_cast<uint8_t*>(&p.config); }
constexpr size_t kRawSize = sizeof(Config) + sizeof(Prefs::configTail);
static_assert(offsetof(Prefs, configTail) == sizeof(Config), "configTail follows the config");

// "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789" (0x67fe68) indexed by a signed remainder: a negative sum reads the 35 bytes
// before it, the zero-padded tail of the 64-byte registry key string slot (0x67fe28).
char IdCharacter(int32_t index) {
    static const char kCharacters[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789";
    if (index >= 0) return kCharacters[index];
    char slot[64] = {};
    std::memcpy(slot, kPrefsRegKey, std::strlen(kPrefsRegKey));
    return slot[64 + index];
}

int32_t Roll(PrefsHost& host, Random& rng) {
    const int32_t r = rng.Next() % 999999 + 1;
    return int32_t(host.TimeMs() + uint32_t(r));
    // Inlined here: GameTime::get GOG 0x4f82e0 (host.TimeMs)
}

// generateUniqueSystemID, inlined into setGameDefaults and checkConfigFile.
void GenerateUniqueSystemId(Config& c, PrefsHost& host, Random& rng) {
    std::memset(c.name, 0, sizeof c.name);
    int32_t value = Roll(host, rng);
    c.name[2] = IdCharacter(value % 36);
    value = int32_t(uint32_t(value) + uint32_t(Roll(host, rng)));
    c.name[1] = IdCharacter(value % 36);
    value = int32_t(uint32_t(value) + uint32_t(Roll(host, rng)));
    c.name[0] = char(value % 26 + 'A');
}

void QueryDword(PrefsHost& host, uint32_t key, const char* name, uint32_t* type, int32_t* value, uint32_t* size) {
    host.RegQueryValueEx(key, name, type, value, size);
}

void SetDword(PrefsHost& host, uint32_t key, const char* name, const int32_t* value) {
    host.RegSetValueEx(key, name, kRegDword, value, 4);
}

// sprintf(dst, "RMT%sXX.BIN", g_config.m_name) on the raw bytes.
void FormatRmtName(Prefs& p, size_t dstOffset, const char* suffix) {
    uint8_t* raw = Raw(p);
    char text[kRawSize + 16] = "RMT";
    size_t n = 3;
    for (size_t i = offsetof(Config, name); i < kRawSize && raw[i]; ++i) text[n++] = char(raw[i]);
    std::memcpy(text + n, suffix, std::strlen(suffix) + 1);
    n += std::strlen(suffix) + 1;
    for (size_t i = 0; i < n && dstOffset + i < kRawSize; ++i) raw[dstOffset + i] = uint8_t(text[i]);
}

}  // namespace

void SetDefaultCombatOptions(Config& c) {
    c.animateSpellBook = 1;
    c.showCombatGrid = 0;
    c.showCombatMouseHex = 0;
    c.combatShadeLevel = 0;
    c.combatArmyInfoLevel = 0;
    c.combatSpeed = 0;
    c.combatAutoCreatures = 1;
    c.combatAutoSpells = 1;
    c.combatCatapult = 1;
    c.combatBallista = 1;
    c.combatFirstAidTent = 1;
}

void SetGameDefaults(Prefs& p, PrefsHost& host, Random& rng) {
    Config& c = p.config;
    c.musicVolume = c.lastMusicVolume = 5;
    c.soundVolume = c.lastSoundVolume = 5;
    c.window.x = c.window.y = 10;
    // setDefaultSystemOptions (inlined), then setDefaultCombatOptions (inlined).
    c.animateSpellBook = 1;
    c.showRoute = 1;
    c.moveReminder = 1;
    c.quickCombat = 0;
    c.videoSubtitles = 1;
    c.townOutlines = 1;
    c.windowScrollSpeed = 1;
    c.walkSpeed[0] = 3;
    c.walkSpeed[1] = 2;
    SetDefaultCombatOptions(c);
    c.autosave = 1;
    c.blackoutComputer = 0;
    c.window.showMenu = 1;
    c.window.fullScreen = 1;
    p.firstTimeThrough = 1;
    std::strcpy(c.networkDefaultName, "Player");
    GenerateUniqueSystemId(c, host, rng);
    c.firstInstall = 0;

    host.GetCwd(p.regAppPath, sizeof p.regAppPath);
    std::strcat(p.regAppPath, "\\");
    uint32_t key = 0;
    if (host.RegOpenKeyEx(kPrefsRegKey, 0, kKeyAllAccess, &key) == 0) {
        host.RegSetValueEx(key, "AppPath", kRegSz, p.regAppPath, uint32_t(std::strlen(p.regAppPath)));
        host.RegCloseKey(key);
    }
    if (mod::Current().hd.firstRunDefaults) {  // HD's HiHook over the whole function
        c.window.fullScreen = 0;  // HD's own ini key "Main Game Full Screen", shipped 0
        constexpr int32_t kHdCombatSpeed = 2;  // the fastest
        c.combatSpeed = kHdCombatSpeed;
        c.combatAutoSpells = 0;
        c.showCombatGrid = c.showCombatMouseHex = c.combatShadeLevel = c.combatArmyInfoLevel = 1;
        p.firstTimeThrough = 0;
        mod::NoteChange("HD.Misc.Misc: setGameDefaults");
    }
}

void CheckConfigFile(Prefs& p, PrefsHost& host, Random& rng) {
    Config& c = p.config;
    c.showRoute &= 1;
    c.animateSpellBook &= 1;
    c.moveReminder &= 1;
    c.showCombatGrid &= 1;
    c.showCombatMouseHex &= 1;
    c.quickCombat &= 1;
    c.videoSubtitles &= 1;
    c.townOutlines &= 1;
    c.combatShadeLevel &= 1;
    c.combatAutoCreatures &= 1;
    c.combatAutoSpells &= 1;
    c.combatCatapult &= 1;
    c.autosave &= 1;
    c.blackoutComputer &= 1;
    c.combatBallista &= 1;
    c.combatFirstAidTent &= 1;
    p.firstTimeThrough &= 1;
    c.firstInstall &= 1;
    c.window.showMenu &= 1;
    c.window.fullScreen &= 1;

    if (c.combatArmyInfoLevel < 0 || c.combatArmyInfoLevel > 2) c.combatArmyInfoLevel = 0;
    if (c.combatSpeed < 0 || c.combatSpeed > mod::LastCombatSpeed()) {
        mod::ResetCombatSpeed() = c.combatSpeed;
        c.combatSpeed = 0;
    }
    if (c.windowScrollSpeed < 0 || c.windowScrollSpeed > 2) c.windowScrollSpeed = 1;
    if (c.walkSpeed[0] < 2 || c.walkSpeed[0] > 5) c.walkSpeed[0] = 3;
    if (c.walkSpeed[1] <= 0 || c.walkSpeed[1] > 4) c.walkSpeed[1] = 2;
    if (c.musicVolume < 0 || c.musicVolume > 9) c.musicVolume = 5;
    if (c.soundVolume < 0 || c.soundVolume > 9) c.soundVolume = 5;
    c.lastMusicVolume = c.musicVolume;
    c.lastSoundVolume = c.soundVolume;
    // strlen(m_name) < 3: the name has a zero among its first three bytes.
    if (!c.name[0] || !c.name[1] || !c.name[2]) GenerateUniqueSystemId(c, host, rng);
}

void ReadPrefsFromRegistry(Prefs& p, PrefsHost& host, Random& rng) {
    Config& c = p.config;
    uint32_t key = 0;
    if (host.RegCreateKey(kPrefsRegKey, &key) == 0) {
        int32_t showIntro = 0;  // uninitialized in the original: a value shorter than 4 bytes leaves stack bytes
        uint32_t showIntroSize = 4;
        if (host.RegQueryValueEx(key, "Show Intro", nullptr, &showIntro, &showIntroSize) != 0) {
            showIntro = 1;
            host.RegSetValueEx(key, "Show Intro", kRegDword, &showIntro, 4);
        }
        p.showIntro = showIntro;

        uint32_t type = 0;
        uint32_t size = 4;
        if (host.RegQueryValueEx(key, "Music Volume", &type, &c.musicVolume, &size) != 0) {
            std::memset(&c, 0, sizeof c);
            SetGameDefaults(p, host, rng);
            host.RegCloseKey(key);
            WritePrefsToRegistry(p, host);
            return;
        }
        // One size variable for all the queries: only the three differently-sized values reset it.
        QueryDword(host, key, "Music Volume", &type, &c.musicVolume, &size);
        QueryDword(host, key, "Sound Volume", &type, &c.soundVolume, &size);
        QueryDword(host, key, "Last Music Volume", &type, &c.lastMusicVolume, &size);
        QueryDword(host, key, "Last Sound Volume", &type, &c.lastSoundVolume, &size);
        QueryDword(host, key, "Walk Speed", &type, &c.walkSpeed[1], &size);
        QueryDword(host, key, "Computer Walk Speed", &type, &c.walkSpeed[0], &size);
        QueryDword(host, key, "Show Route", &type, &c.showRoute, &size);
        QueryDword(host, key, "Move Reminder", &type, &c.moveReminder, &size);
        QueryDword(host, key, "Quick Combat", &type, &c.quickCombat, &size);
        QueryDword(host, key, "Video Subtitles", &type, &c.videoSubtitles, &size);
        QueryDword(host, key, "Town Outlines", &type, &c.townOutlines, &size);
        QueryDword(host, key, "Animate SpellBook", &type, &c.animateSpellBook, &size);
        QueryDword(host, key, "Window Scroll Speed", &type, &c.windowScrollSpeed, &size);
        QueryDword(host, key, "Blackout Computer", &type, &c.blackoutComputer, &size);
        QueryDword(host, key, "First Time", &type, &p.firstTimeThrough, &size);
        QueryDword(host, key, "Test Decomp", &type, &p.testDecomp, &size);
        QueryDword(host, key, "Test Read", &type, &p.testRead, &size);
        QueryDword(host, key, "Test Blit", &type, &p.testBlit, &size);
        QueryDword(host, key, "Bink Video", &type, &c.binkVideo, &size);
        size = 4;
        host.RegQueryValueEx(key, "Unique System ID", &type, c.name, &size);
        c.name[3] = 0;
        size = 31;  // the field is 21 bytes: a longer value runs into configTail
        host.RegQueryValueEx(key, "Network Default Name", &type, Raw(p) + offsetof(Config, networkDefaultName), &size);
        size = 4;
        QueryDword(host, key, "Autosave", &type, &c.autosave, &size);
        QueryDword(host, key, "Show Combat Grid", &type, &c.showCombatGrid, &size);
        QueryDword(host, key, "Show Combat Mouse Hex", &type, &c.showCombatMouseHex, &size);
        QueryDword(host, key, "Combat Shade Level", &type, &c.combatShadeLevel, &size);
        QueryDword(host, key, "Combat Army Info Level", &type, &c.combatArmyInfoLevel, &size);
        QueryDword(host, key, "Combat Auto Creatures", &type, &c.combatAutoCreatures, &size);
        QueryDword(host, key, "Combat Auto Spells", &type, &c.combatAutoSpells, &size);
        QueryDword(host, key, "Combat Catapult", &type, &c.combatCatapult, &size);
        QueryDword(host, key, "Combat Ballista", &type, &c.combatBallista, &size);
        QueryDword(host, key, "Combat First Aid Tent", &type, &c.combatFirstAidTent, &size);
        QueryDword(host, key, "Combat Speed", &type, &c.combatSpeed, &size);
        QueryDword(host, key, "Main Game Show Menu", &type, &c.window.showMenu, &size);
        QueryDword(host, key, "Main Game X", &type, &c.window.x, &size);
        QueryDword(host, key, "Main Game Y", &type, &c.window.y, &size);
        QueryDword(host, key, "Main Game Full Screen", &type, &c.window.fullScreen, &size);

        char appPath[260] = {};
        size = 350;
        host.GetCwd(appPath, sizeof appPath);
        std::strcat(appPath, "\\");
        if (host.RegQueryValueEx(key, "AppPath", &type, p.regAppPath, &size) != 0 ||
            StrCmpI(p.regAppPath, appPath) != 0) {
            std::strcpy(p.regAppPath, appPath);
            host.RegSetValueEx(key, "AppPath", kRegSz, p.regAppPath, uint32_t(std::strlen(p.regAppPath)));
        }
        size = 350;
        host.RegQueryValueEx(key, "CDDrive", &type, p.regCdRomPath, &size);
        // GOG: the original strcpy(CDDrive, AppPath) was patched into a four-byte copy.
        std::memcpy(p.regCdRomPath, p.regAppPath, 4);
        host.RegCloseKey(key);

        if (c.window.x > GetDesktopWidth(p) - 800) c.window.x = GetDesktopWidth(p) - 800;
        if (c.window.y > GetDesktopHeight(p) - 600) c.window.y = GetDesktopHeight(p) - 600;
        if (c.window.x < 0) c.window.x = 0;
        if (c.window.y < 0) c.window.y = 0;
    }
    CheckConfigFile(p, host, rng);
}

void WritePrefsToRegistry(const Prefs& p, PrefsHost& host) {
    const Config& c = p.config;
    uint32_t key = 0;
    if (host.RegOpenKeyEx(kPrefsRegKey, 0, kKeyAllAccess, &key) != 0) return;
    SetDword(host, key, "Music Volume", &c.musicVolume);
    SetDword(host, key, "Sound Volume", &c.soundVolume);
    SetDword(host, key, "Last Music Volume", &c.lastMusicVolume);
    SetDword(host, key, "Last Sound Volume", &c.lastSoundVolume);
    SetDword(host, key, "Walk Speed", &c.walkSpeed[1]);
    SetDword(host, key, "Computer Walk Speed", &c.walkSpeed[0]);
    SetDword(host, key, "Show Route", &c.showRoute);
    SetDword(host, key, "Move Reminder", &c.moveReminder);
    SetDword(host, key, "Quick Combat", &c.quickCombat);
    SetDword(host, key, "Video Subtitles", &c.videoSubtitles);
    SetDword(host, key, "Town Outlines", &c.townOutlines);
    SetDword(host, key, "Animate SpellBook", &c.animateSpellBook);
    SetDword(host, key, "Window Scroll Speed", &c.windowScrollSpeed);
    SetDword(host, key, "Bink Video", &c.binkVideo);
    SetDword(host, key, "Blackout Computer", &c.blackoutComputer);
    SetDword(host, key, "First Time", &p.firstTimeThrough);
    SetDword(host, key, "Test Decomp", &p.testDecomp);
    SetDword(host, key, "Test Read", &p.testRead);
    SetDword(host, key, "Test Blit", &p.testBlit);
    host.RegSetValueEx(key, "Unique System ID", kRegSz, c.name, 4);
    host.RegSetValueEx(key, "Network Default Name", kRegSz, c.networkDefaultName, 21);
    SetDword(host, key, "Autosave", &c.autosave);
    SetDword(host, key, "Show Combat Grid", &c.showCombatGrid);
    SetDword(host, key, "Show Combat Mouse Hex", &c.showCombatMouseHex);
    SetDword(host, key, "Combat Shade Level", &c.combatShadeLevel);
    SetDword(host, key, "Combat Army Info Level", &c.combatArmyInfoLevel);
    SetDword(host, key, "Combat Auto Creatures", &c.combatAutoCreatures);
    SetDword(host, key, "Combat Auto Spells", &c.combatAutoSpells);
    SetDword(host, key, "Combat Catapult", &c.combatCatapult);
    SetDword(host, key, "Combat Ballista", &c.combatBallista);
    SetDword(host, key, "Combat First Aid Tent", &c.combatFirstAidTent);
    SetDword(host, key, "Combat Speed", &c.combatSpeed);
    SetDword(host, key, "Main Game Show Menu", &c.window.showMenu);
    SetDword(host, key, "Main Game X", &c.window.x);
    SetDword(host, key, "Main Game Y", &c.window.y);
    SetDword(host, key, "Main Game Full Screen", &c.window.fullScreen);
    host.RegCloseKey(key);
}

void ReadPrefs(Prefs& p, PrefsHost& host, Random& rng) {
    std::memset(&p.config, 0, sizeof p.config);
    ReadPrefsFromRegistry(p, host, rng);
    FormatRmtName(p, offsetof(Config, rcFile), "RC.BIN");
    FormatRmtName(p, offsetof(Config, rdFile), "RD.BIN");
    FormatRmtName(p, offsetof(Config, scFile), "SC.BIN");
    WritePrefsToRegistry(p, host);
}

bool GetDesktopInfo(Prefs& p, bool haveDc, int32_t bitsPerPixel, int32_t width, int32_t height) {
    if (!haveDc) return false;
    p.desktopBitsPerPixel = bitsPerPixel;
    p.desktopWidth = width;
    p.desktopHeight = height;
    return p.desktopBitsPerPixel == 16;
}

}  // namespace h3::game
