#pragma once
// The game's preferences (configStruct) and their registry round trip at startup. Reference: GOG HEROES3.EXE
// (homm3-decomp src/misc.cpp); ENG HD addresses in parentheses:
//   readPrefs 0x50b750 (0x50b910), readPrefsFromRegistry 0x50b7b0 (0x50b970), writePrefsToRegistry 0x50be10
//   (0x50bfd0), writePrefs 0x50c1b0 (0x50c370, a jump to the writer), setGameDefaults 0x50b4d0 (0x50b690),
//   setDefaultCombatOptions 0x50b700 (0x50b8c0), checkConfigFile 0x50b260 (0x50b420); generateUniqueSystemID is
//   inlined into setGameDefaults and checkConfigFile. getDesktopInfo 0x601460 (0x601a20).
// Globals: g_config 0x698758 (0x6987a8, 212 bytes), g_regAppPath 0x6985c4 (0x698614, 351), g_regCdRomPath 0x698838
// (0x698888, 350), g_showIntro 0x6993c0 (0x699410), g_firstTimeThrough/testDecomp/testRead/testBlit 0x699524..0x699530
// (0x699574..0x699580).
// The registry goes through PrefsHost with Win32 semantics, so the port makes the same calls in the same order as the
// original (diff test: both sides against one fake registry).
#include <cstddef>
#include <cstdint>

#include "h3/core/random.h"

namespace h3::game {

struct WindowConfig {
    int32_t showMenu;    // +0x00 "Main Game Show Menu"
    int32_t x;           // +0x04 "Main Game X"
    int32_t y;           // +0x08 "Main Game Y"
    int32_t fullScreen;  // +0x0c "Main Game Full Screen"
};

// configStruct, the original layout (x86).
struct Config {
    int32_t walkSpeed[2];            // +0x00 [0] "Computer Walk Speed", [1] "Walk Speed"
    int32_t musicVolume;             // +0x08
    int32_t soundVolume;             // +0x0c
    int32_t lastMusicVolume;         // +0x10
    int32_t lastSoundVolume;         // +0x14
    int32_t autosave;                // +0x18
    int32_t showRoute;               // +0x1c
    int32_t moveReminder;            // +0x20
    int32_t quickCombat;             // +0x24
    int32_t videoSubtitles;          // +0x28
    int32_t townOutlines;            // +0x2c
    int32_t animateSpellBook;        // +0x30
    int32_t windowScrollSpeed;       // +0x34
    int32_t blackoutComputer;        // +0x38
    int32_t combatAutoCreatures;     // +0x3c
    int32_t combatAutoSpells;        // +0x40
    int32_t combatCatapult;          // +0x44
    int32_t combatBallista;          // +0x48
    int32_t combatFirstAidTent;      // +0x4c
    int32_t binkVideo;               // +0x50
    WindowConfig window;             // +0x54
    int32_t showCombatGrid;          // +0x64
    int32_t showCombatMouseHex;      // +0x68
    int32_t combatShadeLevel;        // +0x6c
    int32_t combatArmyInfoLevel;     // +0x70
    char dosDigitalDriver[13];       // +0x74
    char dosMidiDriver[13];          // +0x81
    char dontTryRedbook;             // +0x8e
    char firstInstall;               // +0x8f
    char name[4];                    // +0x90 "Unique System ID"
    int32_t combatSpeed;             // +0x94
    char rcFile[13];                 // +0x98 "RMT%sRC.BIN"
    char rdFile[13];                 // +0xa5 "RMT%sRD.BIN"
    char scFile[13];                 // +0xb2 "RMT%sSC.BIN"
    char networkDefaultName[21];     // +0xbf "Network Default Name"
};
static_assert(sizeof(Config) == 212 && offsetof(Config, name) == 0x90 && offsetof(Config, networkDefaultName) == 0xbf,
              "configStruct layout");

// Registry and system calls the preference code makes (advapi32 on HKEY_LOCAL_MACHINE, the CRT's _getcwd, winmm's
// timeGetTime). Return values are Win32 error codes (0 = ERROR_SUCCESS).
class PrefsHost {
public:
    virtual ~PrefsHost() = default;
    virtual long RegCreateKey(const char* subKey, uint32_t* key) = 0;
    virtual long RegOpenKeyEx(const char* subKey, uint32_t options, uint32_t access, uint32_t* key) = 0;
    virtual long RegQueryValueEx(uint32_t key, const char* name, uint32_t* type, void* data, uint32_t* size) = 0;
    virtual long RegSetValueEx(uint32_t key, const char* name, uint32_t type, const void* data, uint32_t size) = 0;
    virtual long RegCloseKey(uint32_t key) = 0;
    // _getcwd(buf, size): the current directory; a failure leaves buf as it is.
    virtual void GetCwd(char* buf, int size) = 0;
    virtual uint32_t TimeMs() = 0;
};

// The preference globals. `config` is followed by `configTail`: the 31-byte "Network Default Name" query writes up to
// ten bytes past the 21-byte field, i.e. into the globals after g_config (0x69882c..0x698835).
struct Prefs {
    Config config{};
    uint8_t configTail[12]{};
    char regAppPath[351]{};
    char regCdRomPath[350]{};
    int32_t showIntro = 0;
    int32_t firstTimeThrough = 0;
    int32_t testDecomp = 0;
    int32_t testRead = 0;
    int32_t testBlit = 0;
    // getDesktopInfo's results (0x68c870..0x68c878; width and height clamp the window position in
    // readPrefsFromRegistry).
    int32_t desktopBitsPerPixel = 0;
    int32_t desktopWidth = 0;
    int32_t desktopHeight = 0;
};

// getDesktopWidth GOG 0x6014c0 and getDesktopHeight GOG 0x6014d0 (wingraph.cpp): g_desktopWidth / g_desktopHeight.
inline int32_t GetDesktopWidth(const Prefs& p) { return p.desktopWidth; }
inline int32_t GetDesktopHeight(const Prefs& p) { return p.desktopHeight; }

constexpr const char* kPrefsRegKey = "SOFTWARE\\New World Computing\\Heroes of Might and Magic\xae III\\1.0";

// readPrefs 0x50b750: zeroes the config, reads the registry, formats the three RMT file names, writes the registry.
void ReadPrefs(Prefs& p, PrefsHost& host, Random& rng);
// readPrefsFromRegistry 0x50b7b0 (the GOG build: the CD path gets only the first four bytes of the app path).
void ReadPrefsFromRegistry(Prefs& p, PrefsHost& host, Random& rng);
// writePrefsToRegistry 0x50be10 (writePrefs 0x50c1b0 is the same).
void WritePrefsToRegistry(const Prefs& p, PrefsHost& host);
// setGameDefaults 0x50b4d0.
void SetGameDefaults(Prefs& p, PrefsHost& host, Random& rng);
// setDefaultCombatOptions 0x50b700.
void SetDefaultCombatOptions(Config& c);
// checkConfigFile 0x50b260.
void CheckConfigFile(Prefs& p, PrefsHost& host, Random& rng);
// getDesktopInfo 0x601460 (GetDC(0), GetDeviceCaps BITSPIXEL/HORZRES/VERTRES): stores the desktop's bit depth and
// size; true when the depth is 16 bits. No DC: false and nothing is stored.
bool GetDesktopInfo(Prefs& p, bool haveDc, int32_t bitsPerPixel, int32_t width, int32_t height);

}  // namespace h3::game
