#include "app/game_data.h"

#include "app/win.h"
#include <mmsystem.h>

#include <cstdio>

#include "h3/adv/ai_artifact.h"
#include "h3/res/pcx.h"

namespace app {

namespace {
constexpr long kOk = 0, kNotFound = 2;  // ERROR_SUCCESS, ERROR_FILE_NOT_FOUND
constexpr uint32_t kKey = 0x51;        // the one key handle the game opens
}  // namespace

// --- the in-memory registry ---

long StartupHost::RegCreateKey(const char*, uint32_t* key) {
    keyExists_ = true;
    *key = kKey;
    return kOk;
}

long StartupHost::RegOpenKeyEx(const char*, uint32_t, uint32_t, uint32_t* key) {
    if (!keyExists_) return kNotFound;
    *key = kKey;
    return kOk;
}

long StartupHost::RegQueryValueEx(uint32_t, const char* name, uint32_t* type, void* data, uint32_t* size) {
    for (const Value& v : values_) {
        if (_stricmp(v.name.c_str(), name) != 0) continue;
        if (type) *type = v.type;
        if (size) {
            if (data) {
                if (*size < v.data.size()) {
                    *size = uint32_t(v.data.size());
                    return 234;  // ERROR_MORE_DATA
                }
                std::memcpy(data, v.data.data(), v.data.size());
            }
            *size = uint32_t(v.data.size());
        }
        return kOk;
    }
    return kNotFound;
}

long StartupHost::RegSetValueEx(uint32_t, const char* name, uint32_t type, const void* data, uint32_t size) {
    for (Value& v : values_)
        if (_stricmp(v.name.c_str(), name) == 0) {
            v.type = type;
            v.data.assign(static_cast<const uint8_t*>(data), static_cast<const uint8_t*>(data) + size);
            return kOk;
        }
    values_.push_back({name, type, std::vector<uint8_t>(static_cast<const uint8_t*>(data),
                                                        static_cast<const uint8_t*>(data) + size)});
    return kOk;
}

long StartupHost::RegCloseKey(uint32_t) { return kOk; }

void StartupHost::GetCwd(char* buf, int size) {
    if (size <= 0) return;
    std::snprintf(buf, size_t(size), "%s", gameDir_.c_str());
}

uint32_t StartupHost::TimeMs() { return clock ? clock() : timeGetTime(); }

bool StartupHost::DesktopDeviceCaps(int32_t* bitsPerPixel, int32_t* width, int32_t* height) {
    if (fixedDesktop) {
        *bitsPerPixel = desktopBits, *width = desktopWidth, *height = desktopHeight;
        return true;
    }
    HDC dc = GetDC(nullptr);
    if (!dc) return false;
    // getDesktopInfo asks whether the window can show the game's 16-bit screen on this desktop (DirectDraw's windowed
    // primary surface needed the desktop in that mode). Both of our outputs convert the 16-bit screen to any desktop:
    // the answer is the depth the output takes, 16, whatever the desktop's own depth (GetDeviceCaps BITSPIXEL).
    *bitsPerPixel = 16;
    *width = GetDeviceCaps(dc, HORZRES);
    *height = GetDeviceCaps(dc, VERTRES);
    ReleaseDC(nullptr, dc);
    return true;
}

std::string StartupHost::FullPath(const char* path) {
    // _fullpath relative to the game folder (the original's current directory).
    std::string p = path ? path : "";
    if (p.rfind(".\\", 0) == 0) p = p.substr(2);
    return gameDir_ + "\\" + p;
}

// --- the data ---

uint32_t GameData::Address(uint32_t eng) const {
    if (!gog) return eng;
    const std::optional<uint32_t> g = h3::res::GogFromEng(eng);
    return g ? *g : 0;
}

bool GameData::Load(const std::string& dir, const std::string& exeFile, const char* commandLine, StartupHost& host) {
    gameDir = dir;
    exePath = exeFile;
    if (!exe.Open(exePath)) {
        error = "cannot read the game exe " + exePath;
        return false;
    }
    using namespace h3::game;
    rc.cache = &cache;
    rc.onMissing = [this](const char* func, int type, const char* name) {
        // The original's "ResourceManager" message box; the app logs its text.
        std::fprintf(stderr, "%s\n", h3::res::MissingResourceText(func, type, name).c_str());
    };
    SetCommandLine(early.commandLine, commandLine ? commandLine : "");
    EarlySetupContext c;
    c.exe = &exe;
    c.layout = ExeLayout{};
    if (!Layout(c.layout)) {
        error = "the exe layout";
        return false;
    }
    c.artifactEffectsVa = Address(h3::adv::kArtifactEffectDefinitionsEng);
    c.gameDir = gameDir;
    c.mode = 3;
    c.resources = &rc;
    const char* message = nullptr;
    const EarlySetupResult r = EarlySetup(early, host, rng, c, &message);
    if (r != EarlySetupResult::Done) {
        error = std::string("earlySetup: ") + (message ? message : r == EarlySetupResult::NotReproduced ? "not reproduced" : "?");
        return false;
    }
    GameDatabase& db = early.db;
    HeroExeData he;
    HeroLevelExeData hl;
    TownExeData te;
    h3::combat::CombatExeData ce;
    h3::combat::AttackExeData ae;
    h3::adv::PuzzleExeData pe;
    if (!Layout(he) || !Layout(hl) || !Layout(te) || !Layout(ce) || !Layout(ae) || !Layout(pe)) {
        error = "the constant tables' addresses";
        return false;
    }
    if (!LoadHeroConstants(exe, he, heroConstants) || !LoadHeroLevelConstants(exe, hl, levelConstants) ||
        !LoadTownConstants(exe, te, db.buildingCosts, townConstants) ||
        !h3::combat::LoadCombatConstants(exe, ce, combatConstants) ||
        !h3::combat::LoadAttackConstants(exe, ae, attackConstants) ||
        !h3::combat::LoadBuildingMasks(exe, Address(h3::combat::kBuildingMasksEng), buildingMasks) ||
        !h3::adv::LoadPuzzleTables(exe, pe, puzzles)) {
        error = "the constant tables";
        return false;
    }
    // The puzzle pieces (puzzle_stand.h's way: the PCX of each piece).
    for (int p = 0; p < h3::adv::kPuzzleCount; ++p)
        for (int i = 0; i < h3::adv::kPuzzlePieces; ++i) {
            const std::string name = h3::adv::PuzzlePieceName(p, i);
            h3::res::Pcx8Resource* pcx = h3::res::LoadPcx8(rc, name.c_str());
            if (!pcx) continue;
            h3::adv::PuzzlePiece& piece = puzzles.pieces[size_t(p)][size_t(i)];
            piece.width = pcx->pcx.width;
            piece.height = pcx->pcx.height;
            piece.scanline = pcx->pcx.scanline;
            piece.pixels = pcx->pcx.pixels;
            cache.Release(pcx);
        }
    HeroTables& t = heroTables;
    t.heroes = &db.heroes;
    t.classes = &db.heroClasses;
    t.specialties = &db.heroSpecialties;
    t.specialtiesPast = &db.heroSpecialtiesPast;
    t.creatures = &db.creatures;
    t.artifacts = &db.artifacts;
    t.artifactSlots = &db.artifactSlots;
    t.spells = &db.spells;
    t.movement = &db.movement;
    t.constants = &heroConstants;
    // The creature rows past the table (game::CreatureRowAt): the window after it and the exe's constant data.
    {
        CreatureWindowExeData cw;
        if (Layout(cw)) {
            if (LoadCreatureWindow(exe, cw, creatureWindow)) t.creatureWindow = &creatureWindow;
            if (LoadCreatureWindowBelow(exe, cw, creatureWindowBelow)) t.creatureWindowBelow = &creatureWindowBelow;
            t.exe = &exe;
            t.creatureTraits = cw.traits;
            t.deathCreature = cw.deathCreature;
            t.creatureStatic = cw.pointerSprites;  // UI round 21
            t.creatureAdvNames = cw.advNameTables;  // UI round 22: row -596
        }
    }
    // oldmain's palettes.
    if (h3::res::Palette565Resource* p = h3::res::LoadPalette565(rc, "game.pal")) systemPalette = p->colors;
    if (h3::res::Palette565Resource* p = h3::res::LoadPalette565(rc, "Players.pal")) playerPalette = p->colors;
    h3::res::LoadPalette888(rc, "Players.pal", playerPalette24);
    if (const h3::res::TextFileResource* gen = db.texts.File(TextFileId::General).res)
        for (size_t i = 0; i < gen->text.Count(); ++i) general.push_back(gen->text.Line(i));
    return true;
}

}  // namespace app
