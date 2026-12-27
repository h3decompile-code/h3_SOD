#include "difftest/hd_picture.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <fstream>
#include <set>
#include <sstream>

#include "app/control/image_file.h"
#include "difftest/hd_mod_files.h"
#include "difftest/hd_options.h"
#include "difftest/hd_stand.h"
#include "difftest/screen_stand.h"
#include "h3/combat/battle_loop.h"
#include "h3/content/text.h"
#include "h3/mod/builtin_options.h"
#include "h3/mod/hdplus.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_state.h"
#include "h3/res/text_color.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/combat/sodsp_queue.h"
#include "h3/ui/screens/spellbook.h"
#include "h3/ui/sodsp_frames.h"
#include "test.h"

namespace hdpicture {
namespace {

// The modules that are not in the comparison: the online parts (HD+ but its windows, wzx_HW but its quest log), other
// games' rules, the Russian pack.
const std::set<std::string>& LeftOut() {
    static const std::set<std::string> modules = {"HD+",    "wzx_HW", "HD.Pack.SuperRus", "HD.MCR",
                                                  "HD.scx2", "HD.Af",  "HD.Suits"};
    return modules;
}

// HD.TE's online parts inside windows that are compared, not ported (hd_mod.md "Whole pictures"). The tavern's "invite
// a hero" is an option that ships off: only in the tests that turn it on. The
// scenario selection's folders, its other parts and the title's font there (0x584457, 0x584463) and in the scenario
// information (0x567b4a, 0x567b57), and the hot seat's names (0x50e1aa, 0x512090) are HD.TE's too, postponed.
bool OnlinePart(const std::string& module, const std::string& row, bool folders, bool scenario, bool invite) {
    if (scenario && module == "HD.TE" &&
        (row.find("HD.UI.Ext.ScenarioMgr") != std::string::npos ? row.find("HD.UI.Ext.ScenarioMgr.Folders") == std::string::npos
                                                                : row.find("HD.Misc.RenameRandMap") != std::string::npos))
        return false;
    // The folders and the hooks they need: the window's constructor, its messages, Begin.
    static const std::set<std::string> kFolders = {"0x00579ce0", "0x00587fd0", "0x0058bfb0"};
    if (folders && module == "HD.TE" &&
        (row.find("HD.UI.Ext.ScenarioMgr.Folders") != std::string::npos || kFolders.count(row.substr(0, 10))))
        return false;
    static const std::set<std::string> kPostponed = {"0x00567b4a", "0x00567b57", "0x00584457", "0x00584463", "0x0050e1aa", "0x00512090", "0x0058bfb0"};
    // HD's own threads instead of the C library's (its plumbing, "not needed" in the ledger): the tests script them.
    if (module == "HD.SoD" && row.compare(0, 10, "0x0061a433") == 0) return true;
    // (<HD+> = 1 rows of the window itself: the heading of the starting options.)
    static const std::set<std::string> kScenario = {"0x0057a4fb", "0x00584d38", "0x00584d72", "0x00586880"};
    if (module == "HD.TE" && kScenario.count(row.substr(0, 10))) return !scenario;
    if (scenario && kPostponed.count(row.substr(0, 10))) return false;
    return module == "HD.TE" && ((!invite && row.find("HD.UI.Tavern.InviteHero") != std::string::npos) ||
                                 row.find("HD.UI.Ext.ScenarioMgr") != std::string::npos ||
                                 row.find("HD.Misc.RenameRandMap") != std::string::npos ||
                                 kPostponed.count(row.substr(0, 10)));
}

// The battle's rows of HD+ and wzx_HW that go with Options::Hd::plus and stand outside PortedHdOptions (their tests call
// the handlers): the round's number in the log, the winner's artifacts, the faerie dragon, removeObstacle, the hidden
// flight, no hero's spell level, main's end after the placement's end from the other machine, Clone's and Teleport's arguments.
constexpr uint32_t kPlusBattleRows[] = {0x475b19, 0x426fa2, 0x426fa3, 0x447270, 0x447297, 0x466710,
                                        0x4b4b84, 0x4e52f0, 0x473e97, 0x5a1f38, 0x5a2021};

// Whether the stand's copy of the game runs HD+ (<HD+> = 1 in its sod.ini: game_plus*, as shipped): one of its patches.
bool HdPlusLoaded() {
    constexpr uint32_t kTownListPlayer = 0x5d4644;
    static const bool loaded = hd::OriginalWith({kTownListPlayer}).Found() == 1;
    return loaded;
}

// Options::Hd::mapRules' links in chains with other modules' (hdopt::InstallHdPlus*Link leaves them alone there; here the
// whole chain runs): advManager::main, splitArmy, newMap, GetSpreadsheet.
constexpr uint32_t kPlusMapRows[] = {0x408710, 0x449b60, 0x4bfb30, 0x55c2b0};

// random's and rand's hooks: HD+ draws the sounds and the idle animations from its own numbers (h3/mod/hdplus.h
// ShownStream, SafeStream). With HD Mod alone ours does so whenever HD+ is on; with SoD_SP it is SoD_SP's option hdPlus,
// which the pictures leave off.
constexpr uint32_t kPlusRandomRows[] = {0x50c7c0, 0x61842c};
bool HdPlusDraws(Mods mods) { return mods != Mods::kHdSodSp && HdPlusLoaded() && hdopt::HdPlusRandState(); }

// The options whose injections are HD+'s and wzx_HW's and that ours has on when HD+ is loaded: the windows and the texts,
// the rules of the adventure map and of the computer players.
bool OfHdPlus(const hdopt::HdOptionInfo& o) {
    using H = h3::mod::Options::Hd;
    return o.field == &H::plus || (HdPlusLoaded() && (o.field == &H::mapRules || o.field == &H::aiRules));
}

// The addresses of a left out module's links that are not part of those options.
std::vector<uint32_t> SharedLinks(const std::string& left, Mods mods) {
    // townManager::main, the overview's constructor and the text field's keys: in chains of several modules (hd_main.cpp).
    std::set<uint32_t> ported = left == "HD+" ? std::set<uint32_t>{0x5d3640} : std::set<uint32_t>{0x51ff00, 0x5bb500};
    for (const hdopt::HdOptionInfo& o : hdopt::PortedHdOptions())
        if (OfHdPlus(o)) ported.insert(o.injections.begin(), o.injections.end());
    ported.insert(std::begin(kPlusBattleRows), std::end(kPlusBattleRows));
    if (left == "HD+" && HdPlusLoaded()) ported.insert(std::begin(kPlusMapRows), std::end(kPlusMapRows));
    if (left == "HD+" && HdPlusDraws(mods)) ported.insert(std::begin(kPlusRandomRows), std::end(kPlusRandomRows));
    std::vector<uint32_t> out;
    std::ifstream f(std::string(H3_REPO_DIR) + "/re/patchmap/hd_injections.csv");
    std::string line;
    while (std::getline(f, line)) {
        std::istringstream row(line);
        std::string field[5];
        for (std::string& c : field) std::getline(row, c, ',');
        const uint32_t at = uint32_t(std::strtoul(field[0].c_str(), nullptr, 16));
        if (field[4] == left && !ported.count(at)) out.push_back(at);
    }
    return out;
}

// All the addresses of a module but the text field's: ours turns the keypad's keys to digits there with Options::Hd::plus,
// also for the widgets behind a hidden field (the lobby's name fields before the description's slider).
std::vector<uint32_t> ModuleLinks(const std::string& left) {
    constexpr uint32_t kTextFieldMain = 0x5bb500;
    std::vector<uint32_t> out;
    std::ifstream f(std::string(H3_REPO_DIR) + "/re/patchmap/hd_injections.csv");
    for (std::string line; std::getline(f, line);) {
        std::istringstream row(line);
        std::string field[5];
        for (std::string& c : field) std::getline(row, c, ',');
        const uint32_t at = uint32_t(std::strtoul(field[0].c_str(), nullptr, 16));
        if (field[4] == left && at != kTextFieldMain) out.push_back(at);
    }
    return out;
}

// SoD_SP's writes that last while it shows another player's hero (0x10022990, its destructors 0x10023a70..0x10023df0):
// no clicks on the artifacts, no combinations; or the tavern without a town (0x100214f0, put back by 0x10021690): no
// rumour, no hiring. The game's own hero screen and tavern run without them.
bool OnlyWhileViewing(uint32_t at) {
    static const std::set<uint32_t> kSites = {0x4ddea6, 0x4ddfec, 0x4de0cd, 0x4de8b0, 0x4de8f0, 0x4e2382,
                                              0x5d8386, 0x5d8613, 0x5d8651};
    return kSites.count(at) != 0;
}

// "0x..,0x..": the addresses H3_HD_DROP leaves out (to find the site behind a difference).
std::vector<uint32_t> Addresses(const char* text) {
    std::vector<uint32_t> out;
    for (const char* p = text; *p;) {
        char* end = nullptr;
        out.push_back(uint32_t(std::strtoul(p, &end, 16)));
        p = *end ? end + 1 : end;
    }
    return out;
}

// The addresses of the injections (re/patchmap/hd_injections.csv) of the modules that take part. H3.TextColor and
// H3.CombatAnimation are files of SoD_SP's pack. online: the addresses of the parts above, also those another module keeps in use.
std::vector<uint32_t> Injections(Mods mods, std::vector<uint32_t>& online, bool folders, bool scenario, bool invite) {
    std::set<uint32_t> keep;
    std::ifstream f(std::string(H3_REPO_DIR) + "/re/patchmap/hd_injections.csv");
    std::string line;
    std::getline(f, line);
    for (const hdopt::HdOptionInfo& o : hdopt::PortedHdOptions())
        if (OfHdPlus(o)) keep.insert(o.injections.begin(), o.injections.end());
    keep.insert(std::begin(kPlusBattleRows), std::end(kPlusBattleRows));
    if (HdPlusLoaded()) keep.insert(std::begin(kPlusMapRows), std::end(kPlusMapRows));
    if (HdPlusDraws(mods)) keep.insert(std::begin(kPlusRandomRows), std::end(kPlusRandomRows));
    while (std::getline(f, line)) {
        std::istringstream row(line);
        std::string field[5];
        for (std::string& c : field) std::getline(row, c, ',');
        const std::string& module = field[4];
        if (LeftOut().count(module) || ((module == "SoD_SP" || module == "H3.TextColor" || module == "H3.CombatAnimation") && mods != Mods::kHdSodSp)) continue;
        const uint32_t at = uint32_t(std::strtoul(field[0].c_str(), nullptr, 16));
        if (OnlinePart(module, line, folders, scenario, invite)) online.push_back(at);
        else keep.insert(at);
    }
    return {keep.begin(), keep.end()};
}

constexpr uint32_t kSoundManager = 0x699414;  // soundManager* (ENG)

int32_t Variable(const char* name) {
    const int32_t* p = hdopt::HdVariable(name);
    return p ? *p : 0;
}

uistand::Surface CopySurface() {
    constexpr uint32_t kBitmapDraw = 0x44df80;  // HD.True32's hook stands here
    uistand::Surface s;
    s.w = Variable("HD.Rez.X"), s.h = Variable("HD.Rez.Y");
    s.battleX = Variable("HD.Center.X"), s.battleY = Variable("HD.Center.Y");
    s.picture = true;
    s.deep = GetModuleHandleA("HD_TC2.dll") && *reinterpret_cast<const uint8_t*>(uintptr_t(kBitmapDraw)) == 0xe9;
    return s;
}

// The options as the mods ship them.
h3::mod::Options Shipped(Mods mods) {
    h3::mod::Options o;
    o.hd.loaded = true;
    o.hd.plus = HdPlusLoaded();
    o.sodsp.loaded = mods == Mods::kHdSodSp;
    for (const h3::mod::BuiltinRow& row : h3::mod::BuiltinRows()) {
        if (row.inDevelopment) continue;
        if (row.hd) o.hd.*row.hd = row.shipped;
        if (row.ours) o.ours.*row.ours = row.shipped;  // of HD's packs: ExchangeHeroesCastle
        if (!o.sodsp.loaded) continue;
        if (row.sodsp) o.sodsp.*row.sodsp = row.shipped;
        if (row.color) o.sodsp.*row.color = row.shippedColor;
    }
    if (!o.hd.plus) o.hd.mapRules = o.hd.aiRules = false;  // HD+'s and wzx_HW's: not loaded in game_pic*
    if (!o.sodsp.loaded) o.hd.textColors = false;  // H3.TextColor is a file of SoD_SP's pack
    return o;
}

// SoD_SP lays its windows' background out of a 256 x 256 picture and asks each time for the whole rest of the row
// (0x1003abca -> 0x44fa80): up to a row is read behind the picture and drawn over by the next tile. In the game more of the
// heap lies there; on the stand the picture can end where the memory ends. Its bytes move to a place with room behind.
void RoomBehindBackground() {
    constexpr uint32_t kGetBitmap816 = 0x55aa10, kHeight = 0x28, kPitch = 0x2c, kBytes = 0x30;
    constexpr size_t kRoom = 0x1000;
    static bool moved = false;
    if (std::exchange(moved, true)) return;
    uint8_t* picture = reinterpret_cast<uint8_t*(__fastcall*)(const char*)>(uintptr_t(kGetBitmap816))("DiBoxBck.pcx");  // (kept)
    if (!picture) return;
    int32_t height, pitch;
    const uint8_t* bytes;
    std::memcpy(&height, picture + kHeight, 4), std::memcpy(&pitch, picture + kPitch, 4), std::memcpy(&bytes, picture + kBytes, 4);
    static std::vector<uint8_t> roomy;
    roomy.assign(bytes, bytes + size_t(height) * size_t(pitch));
    roomy.resize(roomy.size() + kRoom);
    const uint8_t* now = roomy.data();
    std::memcpy(picture + kBytes, &now, 4);
}

// The pictures HD makes once the game's resources can be read (HD_SOD 0x0101ebe0, a hook of the game's start the stand
// does not pass): the radar's frame, the composed pictures of a large screen, the spells on scrolls.
void MakeHdPictures() {
    constexpr uint32_t kRadarFrame = 0x1dba0, kComposed = 0x1dc20, kScrollArt = 0x39830;
    uint8_t* m = reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll"));
    const auto call = [m](uint32_t rva) { reinterpret_cast<void(__cdecl*)()>(m + rva)(); };
    uistand::PrepareImageDecoders();
    call(kRadarFrame);
    if (Variable("HD.UI.HiRezCore")) call(kComposed);
    call(kScrollArt);
    RoomBehindBackground();
}

// H3.TextColor's start (its one-shot hook of the game's start, 0x601bcf -> +0x15f0), which the stand does not pass: the
// names read from its file and its hook on font::DrawCharacter installed by the patcher, below HD.SoD's own - so with
// HD's hooks in force. The colours are in the form of the screen HD made (0x5fa22b: 4 bytes a pixel).
void StartTextColours() {
    constexpr uint32_t kStart = 0x15f0, kNames = 0x16284, kNamesFirst = 0x16280, kList = 0x16240;
    constexpr uint32_t kDrawCharacter = 0x4b4f00;
    static bool started = false;
    static uint8_t coloured[0x80];  // the function's start with its hooks (0x4b4f00, 0x4b4f74): the end of a Stage puts HD's bytes without it back
    uint8_t* dll = reinterpret_cast<uint8_t*>(GetModuleHandleA("H3.TextColor.dll"));
    if (!dll) return;
    uint8_t* site = reinterpret_cast<uint8_t*>(uintptr_t(kDrawCharacter));
    if (started) {
        DWORD old = 0;
        VirtualProtect(site, sizeof coloured, PAGE_EXECUTE_READWRITE, &old);
        std::memcpy(site, coloured, sizeof coloured);
        FlushInstructionCache(GetCurrentProcess(), site, sizeof coloured);
        return;
    }
    started = true;
    struct Hook {  // the one-shot hook, which takes itself away
        static int __stdcall Undo(void*) { return 0; }
    };
    void* table[16] = {};
    table[0x1c / 4] = reinterpret_cast<void*>(&Hook::Undo);
    void* hook[1] = {table};
    uint32_t context[9] = {};
    context[2] = 0x7e0;  // edx: the green mask of a 565 screen
    reinterpret_cast<int(__stdcall*)(void*, void*)>(dll + kStart)(hook, context);
    std::memcpy(coloured, site, sizeof coloured);
    // Its destructors would free with the image's CRT, gone by then: both containers are left to the process.
    std::atexit([] {
        uint8_t* d = reinterpret_cast<uint8_t*>(GetModuleHandleA("H3.TextColor.dll"));
        if (!d) return;
        std::memcpy(d + kNamesFirst, d + kNames, sizeof(void*));
        std::memset(d + kList, 0, sizeof(void*));
    });
}

// The colours and the position an earlier text left are read by a cursor drawn in an empty line, and before a case the two
// sides have drawn different texts: ours takes the DLL's.
void ShareTextColours() {
    constexpr uint32_t kPosition = 0x16238, kFirst = 0x16240, kLast = 0x16244, kEnd = 0x16248;
    const uint8_t* dll = reinterpret_cast<const uint8_t*>(GetModuleHandleA("H3.TextColor.dll"));
    if (!dll) return;
    auto pointer = [&](uint32_t at) { return *reinterpret_cast<const int32_t* const*>(dll + at); };
    const int32_t* first = pointer(kFirst);
    if (!first) return;
    h3::res::HdTextColours().Restore(std::vector<int32_t>(first, pointer(kEnd)), size_t(pointer(kLast) - first),
                                     *reinterpret_cast<const int32_t*>(dll + kPosition));
}

// A picture of the surface in bands of rows; bands that did not change are shared with the picture before.
struct Picture {
    using Band = std::shared_ptr<const std::vector<uint8_t>>;
    static constexpr int kRows = 16;
    std::vector<Band> bands;
    uint64_t sum = 0;  // instead of the bands, once a case holds too many of them (the credits: thousands of pictures)
};

uint64_t SumOf(const std::vector<uint8_t>& bytes) {
    const uint64_t mask = uistand::g_surface.deep ? 0x00ffffff00ffffffull : ~0ull;  // (32 bits: the unused byte)
    uint64_t sum = 14695981039346656037ull;
    size_t at = 0;
    for (; at + 8 <= bytes.size(); at += 8) {
        uint64_t v;
        std::memcpy(&v, bytes.data() + at, 8);
        sum = (sum ^ (v & mask)) * 1099511628211ull;
        sum ^= sum >> 29;
    }
    for (; at < bytes.size() && !uistand::g_surface.deep; ++at) sum = (sum ^ bytes[at]) * 1099511628211ull;
    return sum | 1;
}

// HD and SoD_SP save a setting the moment a window changes it, into the stand copy's own files, which every session
// shares: what their modules open for writing under the copy's folder goes to the null device instead.
bool WritesToCopy(const std::string& path, DWORD access) {
    constexpr DWORD kWriting = GENERIC_WRITE | GENERIC_ALL | FILE_WRITE_DATA | FILE_APPEND_DATA | DELETE;
    if (!(access & kWriting)) return false;
    char full[MAX_PATH * 2] = {};
    if (!GetFullPathNameA(path.c_str(), sizeof full, full, nullptr)) return false;
    const std::string folder = hd::HdDir();
    return _strnicmp(full, folder.c_str(), folder.size()) == 0;
}
std::string Narrow(const wchar_t* path) {
    char a[MAX_PATH * 2] = {};
    WideCharToMultiByte(CP_ACP, 0, path, -1, a, sizeof a - 1, nullptr, nullptr);
    return a;
}
HANDLE WINAPI KeptCreateFileA(const char* path, DWORD access, DWORD share, SECURITY_ATTRIBUTES* security, DWORD how, DWORD flags, HANDLE like) {
    if (path && WritesToCopy(path, access)) return CreateFileA("NUL", access, share, security, OPEN_EXISTING, 0, nullptr);
    return CreateFileA(path, access, share, security, how, flags, like);
}
HANDLE WINAPI KeptCreateFileW(const wchar_t* path, DWORD access, DWORD share, SECURITY_ATTRIBUTES* security, DWORD how, DWORD flags, HANDLE like) {
    if (path && WritesToCopy(Narrow(path), access)) return CreateFileA("NUL", access, share, security, OPEN_EXISTING, 0, nullptr);
    return CreateFileW(path, access, share, security, how, flags, like);
}
BOOL WINAPI KeptDeleteFileA(const char* path) { return path && WritesToCopy(path, DELETE) ? TRUE : DeleteFileA(path); }
BOOL WINAPI KeptDeleteFileW(const wchar_t* path) { return path && WritesToCopy(Narrow(path), DELETE) ? TRUE : DeleteFileW(path); }

// The keys HD's modules find held: what our stand's host says (uistand::g_heldKey), not the keyboard of the computer the
// tests run on, where somebody may be typing.
SHORT WINAPI TestKeyState(int key) { return key && key == uistand::g_heldKey ? SHORT(0x8000) : SHORT(0); }

void KeepStandCopy() {
    static bool done = false;
    if (done) return;
    done = true;
    const std::pair<const char*, void*> kept[] = {{"CreateFileA", reinterpret_cast<void*>(&KeptCreateFileA)},
                                                  {"CreateFileW", reinterpret_cast<void*>(&KeptCreateFileW)},
                                                  {"DeleteFileA", reinterpret_cast<void*>(&KeptDeleteFileA)},
                                                  {"DeleteFileW", reinterpret_cast<void*>(&KeptDeleteFileW)}};
    const std::pair<const char*, void*> keys[] = {{"GetKeyState", reinterpret_cast<void*>(&TestKeyState)},
                                                  {"GetAsyncKeyState", reinterpret_cast<void*>(&TestKeyState)}};
    int slots = 0, keySlots = 0;
    for (const char* name : {"HD_SOD.dll", "HW_SOD.dll", "HD_MCR.dll", "HD_SCX2.dll", "HD_TC2.dll", "_HD3_.dll", "SoD_SP.dll",
                             "H3.TextColor.dll", "H3.CombatAnimation.dll", "H3.LodTable.dll", "patcher_x86.dll"}) {
        uint8_t* base = reinterpret_cast<uint8_t*>(GetModuleHandleA(name));
        if (!base) continue;
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + reinterpret_cast<const IMAGE_DOS_HEADER*>(base)->e_lfanew);
        const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        if (!dir.VirtualAddress) continue;
        for (auto* d = reinterpret_cast<const IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); d->Name; ++d)
            for (auto* slot = reinterpret_cast<void**>(base + d->FirstThunk); *slot; ++slot) {
                const auto replace = [slot](const char* module, const auto& functions) {
                    for (const auto& [function, ours] : functions) {
                        if (*slot != reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA(module), function))) continue;
                        DWORD old = 0;
                        if (!VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old)) return 0;
                        *slot = ours;
                        VirtualProtect(slot, sizeof *slot, old, &old);
                        return 1;
                    }
                    return 0;
                };
                slots += replace("kernel32.dll", kept), keySlots += replace("user32.dll", keys);
            }
    }
    if (!slots) test::Fail(__FILE__, __LINE__, "the stand copy's files are not kept from the mods' writes");
    if (!keySlots) test::Fail(__FILE__, __LINE__, "HD's modules read the computer's keyboard");
}

}  // namespace

struct Stage::State : scrstand::Screens::Pictures {
    bool soundManager = false;
    std::string name;
    Mods mods = Mods::kHd;
    uistand::Surface savedSurface;
    std::string savedFolder;
    h3::mod::Options savedOptions;
    std::unique_ptr<h3::ui::Window> below;
    std::vector<std::string> messages;  // the image's, messages[i] after pictures[0][i]
    std::vector<uint8_t> savedBytes;
    h3::content::TextStore savedTexts = h3::content::Texts();
    bool savedDeep = false;
    std::unique_ptr<hd::WithoutOwner> withoutOnline, withoutSodSp, withoutModule;  // (outlives `image`)
    std::vector<std::unique_ptr<hd::WithoutOwner>> withoutLinks;                   // (too)
    std::unique_ptr<hd::OriginalWith> image;
    std::vector<uint32_t> kept;
    // H3_HD_TRAP=0x..,0x..: int3 at instructions of the image: the test fails if one of them ever runs (the ledger's
    // `asm` rows). Set again after each switch of HD's bytes.
    std::vector<std::unique_ptr<uistand::BytePatch>> traps;
    void SetTraps() {
        traps.clear();
        if (const char* trap = std::getenv("H3_HD_TRAP"))
            for (uint32_t at : Addresses(trap)) traps.push_back(std::make_unique<uistand::BytePatch>(at, std::vector<uint8_t>{0xCC}));
    }
    h3::mod::Options options;
    bool hdDraws = true;

    std::vector<std::pair<Rect, std::string>> masks;
    std::vector<uint8_t> shown[2];  // 0 the image's, 1 ours: what was put on the screen
    std::vector<Picture> pictures[2];
    static constexpr size_t kMostBytes = 250u << 20;  // of whole pictures a side; only sums after them
    size_t held[2] = {};
    int runs = 0, compared = 0, different = 0, saved = 0, refused = 0;

    static State*& Active() {
        static State* s = nullptr;
        return s;
    }
    static const uistand::Surface& Size() { return uistand::g_surface; }
    static int PixelBytes() { return Size().deep ? 4 : 2; }
    static const uint8_t* Screen(int side) {
        uistand::Stand& st = *uistand::Current();
        return reinterpret_cast<const uint8_t*>((side ? st.myScreen : st.refScreen).data());
    }

    static void OnBlit(bool image, int l, int t, int r, int b) {
        State* s = Active();
        if (!s || !uistand::Current()) return;
        static const int traced = std::getenv("H3_PICTURE_BLITS") ? std::atoi(std::getenv("H3_PICTURE_BLITS")) : 0;
        if (traced && s->runs == traced)
            std::printf("    %s blit after message %d, clock %u: %d %d %d %d\n", image ? "HD" : "our",
                        int(s->pictures[image ? 0 : 1].size()), uistand::g_clock, l, t, r, b);
        std::vector<uint8_t>& to = s->shown[image ? 0 : 1];
        if (to.empty()) return;
        l = std::max(l, 0), t = std::max(t, 0), r = std::min(r, Size().w), b = std::min(b, Size().h);
        if (l >= r) return;
        const uint8_t* from = Screen(image ? 0 : 1);
        for (int y = t; y < b; ++y) {
            const size_t at = size_t(y) * size_t(Size().Pitch()) + size_t(l) * size_t(PixelBytes());
            std::memcpy(to.data() + at, from + at, size_t(r - l) * size_t(PixelBytes()));
        }
    }

    void Take(int side) {
        const std::vector<uint8_t>& now = shown[side];
        const size_t band = size_t(Size().Pitch()) * Picture::kRows;
        const Picture* before = pictures[side].empty() ? nullptr : &pictures[side].back();
        Picture p;
        // Debugging: whole pictures only from this one on.
        static const size_t from = std::getenv("H3_PICTURE_FROM") ? size_t(std::atoi(std::getenv("H3_PICTURE_FROM"))) : 0;
        if (held[side] > kMostBytes || pictures[side].size() < from) {
            p.sum = SumOf(now);
            pictures[side].push_back(std::move(p));
            return;
        }
        for (size_t at = 0, i = 0; at < now.size(); at += band, ++i) {
            const size_t n = std::min(band, now.size() - at);
            if (before && !before->sum && std::memcmp(before->bands[i]->data(), now.data() + at, n) == 0)
                p.bands.push_back(before->bands[i]);
            else
                held[side] += n, p.bands.push_back(std::make_shared<const std::vector<uint8_t>>(now.begin() + ptrdiff_t(at), now.begin() + ptrdiff_t(at + n)));
        }
        pictures[side].push_back(std::move(p));
    }

    // HD+'s own numbers alike on both sides.
    void ShareHdPlusNumbers() const {
        if (HdPlusDraws(mods)) h3::mod::HdPlusStream().Seed(*hdopt::HdPlusRandState());
    }

    void Reset(scrstand::Screens&) override {
        ++runs;
        ShareHdPlusNumbers();
        if (h3::mod::Current().hd.textColors) ShareTextColours();
        for (int side = 0; side < 2; ++side) {
            const uint8_t* screen = Screen(side);
            shown[side].assign(screen, screen + size_t(Size().Pitch()) * size_t(Size().h));
            pictures[side].clear();
            held[side] = 0;
        }
        messages.clear();
        // The fonts the game's start loads into globals: HD's own drawing (the town's numbers) reads them.
        static constexpr std::pair<uint32_t, const char*> kFonts[] = {
            {0x698a54, "tiny.fnt"}, {0x698a58, "smalfont.fnt"}, {0x698a5c, "medfont.fnt"}};
        for (const auto& [at, font] : kFonts)
            if (!uistand::At<uint32_t>(at))
                uistand::At<uint32_t>(at) = uint32_t(reinterpret_cast<uintptr_t>(uistand::Stand::RefGetFont(font)));
        // In the game a screen always lies below (the adventure map, the town): ours keeps and restores the surface
        // around a closed window only then, HD always.
        h3::ui::WindowManager& wm = *uistand::Current()->wm;
        if (!wm.headWindow) {  // (the stand's Reset forgets the open windows)
            below = std::make_unique<h3::ui::Window>(uistand::Current()->ui, 0, 0, 0, 0, 0);
            wm.AddWindow(below.get(), 0, false);
        }
    }
    void TakeAwayBelow() {
        if (below && uistand::Current() && uistand::Current()->wm->headWindow == below.get()) uistand::Current()->wm->RemoveWindow(below.get());
        below.reset();
    }
    // No spell scrolls: their pictures are compared by the scrolls' own tests (block B2 part 2).
    void Prepare(h3::map::NewMapGame& game) override {
        constexpr int32_t kScroll = 1, kNone = -1, kFirstOrdinary = 7;
        for (h3::game::HeroState& h : game.heroes) {
            for (auto& a : h.bodyArtifacts)
                if (a.id == kScroll) a.id = kNone, a.extra = kNone;
            for (auto& a : h.backpack)
                if (a.id == kScroll) a.id = kFirstOrdinary, a.extra = kNone;
        }
    }
    void NextMessage(scrstand::Screens& s, bool image) override {
        Take(image ? 0 : 1);
        if (image) messages.push_back(s.refScript.empty() ? std::string("a closing key") : Text(s.refScript.front()));
    }
    static std::string Text(const h3::ui::Message& m) {
        char t[100];
        std::snprintf(t, sizeof t, "message %x at %d, %d with %x", unsigned(m.id), m.codeX, m.codeY, unsigned(m.qualifier));
        return t;
    }

    static uint32_t Rgb(const uint8_t* row, int x) {
        if (Size().deep) {
            uint32_t v;
            std::memcpy(&v, row + size_t(x) * 4, 4);
            return v & 0xffffff;
        }
        uint16_t v;
        std::memcpy(&v, row + size_t(x) * 2, 2);
        return uint32_t(v >> 11) << 19 | uint32_t(v >> 5 & 63) << 10 | uint32_t(v & 31) << 3;
    }
    bool Masked(int x, int y) const {
        for (const auto& [m, why] : masks)
            if (x >= m.l && x < m.r && y >= m.t && y < m.b) return true;
        return false;
    }

    // "" or where two pictures differ.
    std::string Difference(const Picture& hd, const Picture& ours) const {
        int x0 = Size().w, y0 = Size().h, x1 = -1, y1 = -1, count = 0, fx = 0, fy = 0;
        uint32_t a0 = 0, b0 = 0;
        if (hd.sum || ours.sum) {
            auto sum = [](const Picture& p) {
                if (p.sum) return p.sum;
                std::vector<uint8_t> all;
                for (const Picture::Band& b : p.bands) all.insert(all.end(), b->begin(), b->end());
                return SumOf(all);
            };
            return sum(hd) == sum(ours) ? "" : "the pictures' sums (past the ones kept)";
        }
        for (size_t i = 0; i < hd.bands.size(); ++i) {
            const std::vector<uint8_t>&a = *hd.bands[i], &b = *ours.bands[i];
            if (a == b) continue;
            const size_t pitch = size_t(Size().Pitch());
            for (size_t row = 0; row * pitch < a.size(); ++row) {
                const uint8_t *pa = a.data() + row * pitch, *pb = b.data() + row * pitch;
                if (std::memcmp(pa, pb, pitch) == 0) continue;
                const int y = int(i) * Picture::kRows + int(row);
                for (int x = 0; x < Size().w; ++x) {
                    const uint32_t ca = Rgb(pa, x), cb = Rgb(pb, x);
                    if (ca == cb || Masked(x, y)) continue;
                    if (!count++) fx = x, fy = y, a0 = ca, b0 = cb;
                    x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x), y1 = std::max(y1, y);
                }
            }
        }
        if (!count) return "";
        char t[200];
        std::snprintf(t, sizeof t, "%d pixels in (%d, %d)-(%d, %d), the first at (%d, %d): HD %06x, ours %06x", count, x0,
                      y0, x1, y1, fx, fy, a0, b0);
        return t;
    }

    static unsigned long long Sum(const Picture& p) {
        unsigned long long sum = 14695981039346656037ull;
        for (const Picture::Band& band : p.bands)
            for (uint8_t b : *band) sum = (sum ^ b) * 1099511628211ull;
        return sum;
    }

    static void Write(const std::string& path, const Picture& p) {
        std::vector<uint8_t> rgb;
        rgb.reserve(size_t(Size().w) * size_t(Size().h) * 3);
        for (const Picture::Band& band : p.bands)
            for (size_t at = 0; at < band->size(); at += size_t(Size().Pitch()))
                for (int x = 0; x < Size().w; ++x) {
                    const uint32_t c = Rgb(band->data() + at, x);
                    rgb.push_back(uint8_t(c >> 16)), rgb.push_back(uint8_t(c >> 8)), rgb.push_back(uint8_t(c));
                }
        const std::vector<uint8_t> png = app::control::EncodePng(rgb, Size().w, Size().h);
        std::ofstream f(path, std::ios::binary);
        f.write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
    }
    // Both pictures into H3_PICTURE_DIR or build\pictures (git-ignored: they are made from the game's files).
    std::string Save(size_t at) {
        if (pictures[0][at].sum || pictures[1][at].sum) return "";
        constexpr int kMost = 12;
        if (saved++ >= kMost) return "";
        const char* set = std::getenv("H3_PICTURE_DIR");
        const std::string dir = set ? set : std::string(H3_REPO_DIR) + "/build/pictures";
        CreateDirectoryA(dir.c_str(), nullptr);
        const std::string base = dir + "/" + name + "_" + StandName() + "_" + std::to_string(runs) + "_" + std::to_string(at);
        Write(base + "_hd.png", pictures[0][at]);
        Write(base + "_our.png", pictures[1][at]);
        return " [" + base + "_*.png]";
    }

    std::string Compare(scrstand::Screens& s) override {
        // Debugging (which injection changes a value of the state, not the picture): the pictures are not compared.
        static const bool stateOnly = std::getenv("H3_PICTURE_NONE") != nullptr;
        if (s.Refused() || stateOnly) {  // the test's "not reproduced": ours stopped in the middle, the image went on; the test drops the case
            ++refused;
            for (std::vector<Picture>& p : pictures) p.clear();
        held[0] = held[1] = 0;
            return "";
        }
        if (h3::mod::Current().hd.textColors) ShareTextColours();  // for the next operation
        Take(0), Take(1);  // what is on the screen now
        const size_t n = std::min(pictures[0].size(), pictures[1].size());
        static const bool all = std::getenv("H3_PICTURE_ALL") != nullptr;  // the pictures of a run without a difference too
        std::string found;
        for (size_t i = 0; i < n && found.empty(); ++i) {
            ++compared;
            const std::string d = Difference(pictures[0][i], pictures[1][i]);
            if (d.empty()) continue;
            // every picture of the n-th case that differs (1 the first)
            static const int wanted = std::getenv("H3_PICTURE_STEPS") ? std::atoi(std::getenv("H3_PICTURE_STEPS")) : 0;
            const bool steps = wanted == different + 1;
            if (steps)
                for (size_t k = i > 8 ? i - 8 : 0; k < n && k < i + 4; ++k) Save(k);
            if (steps)
                for (size_t k = 0; k < n; ++k)
                    std::printf("    step %d hd %016llx ours %016llx %s; %s\n", int(k), Sum(pictures[0][k]), Sum(pictures[1][k]),
                                Difference(pictures[0][k], pictures[1][k]).c_str(), k < messages.size() ? messages[k].c_str() : "");
            ++different;
            found = "picture " + std::to_string(i) + " of " + std::to_string(n) + ": " + d + Save(i);
            for (size_t k = i > 3 ? i - 3 : 0; k < i && k < messages.size(); ++k) found += "; " + messages[k];
            // The same picture on the other side a message earlier or later: the two sides are out of step.
            if (i + 1 < n && Difference(pictures[0][i], pictures[1][i + 1]).empty()) found += " (ours a message later)";
            if (i + 1 < n && Difference(pictures[0][i + 1], pictures[1][i]).empty()) found += " (HD a message later)";
        }
        if (found.empty() && pictures[0].size() != pictures[1].size())
            found = "messages taken: HD " + std::to_string(pictures[0].size() - 1) + ", ours " + std::to_string(pictures[1].size() - 1);
        if (all && found.empty()) Save(n - 1);
        // The next Compare of the same run goes on from here.
        for (std::vector<Picture>& p : pictures) p.clear();
        held[0] = held[1] = 0;
        return found;
    }
};

std::string SodSpArchive() { return hd::HdDir() + "\\_HD3_Data\\Packs\\SoD_SP\\SoD_SP.lod"; }

bool LoadSodSpBattleSprites() {
    // The archive stands in for the image's first sprite archive of the mode while the DEFs load.
    constexpr uint32_t kGetSprite = 0x55c9c0, kLodSets = 0x559396, kAddFrame = 0x39be0;
    constexpr int kMode = 1, kTowerFrame = 0x97, kVersionFrame = 3;  // Armageddon's Blade and Shadow of Death
    uint8_t* dll = reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll"));
    if (!dll) return false;
    const auto sprite = [](const char* name) {
        return reinterpret_cast<void*(__fastcall*)(const char*)>(uintptr_t(kGetSprite))(name);
    };
    const int modeWas = ref::RefMode();
    const uint32_t array = *reinterpret_cast<const uint32_t*>(uintptr_t(kLodSets));  // SoD_SP moved the objects
    uint8_t* lod = reinterpret_cast<uint8_t*>(
        uintptr_t(array + ref::addr::kLodStride * h3::res::LodSet::ListItem(kMode, h3::res::LodList::Sprites, 0)));
    uint8_t was[ref::addr::kLodStride];
    std::memcpy(was, lod, sizeof was);
    ref::CallThis<void*>(ref::addr::kLodCreate, lod, "SoD_SP.lod");
    ref::CallThis<int>(ref::addr::kLodLoad, lod + 4, SodSpArchive().c_str(), 0);
    ref::SetRefMode(kMode);
    const bool there = sprite("BQframes.def") && sprite("BQturret.def");
    // At the game's start (0x1000db40) the DLL puts the tower's portrait into cprsmall.def and the sign of its saved games
    // into ScSelC.def.
    const auto add = reinterpret_cast<void(__fastcall*)(void*, int, const char*, int)>(dll + kAddFrame);
    if (void* small = sprite("cprsmall.def")) add(small, 0, "BQturret.def", kTowerFrame);
    if (void* versions = sprite("ScSelC.def")) add(versions, 0, "SoDSP+.def", kVersionFrame);
    ref::SetRefMode(modeWas);
    std::memcpy(lod, was, sizeof was);
    return there;
}

void RoomBehindFrames(const char* def, size_t count) {
    constexpr uint32_t kGetSprite = 0x55c9c0, kGroups = 0x1c, kGroupFrames = 8;
    const uint8_t* sprite = reinterpret_cast<uint8_t*(__fastcall*)(const char*)>(uintptr_t(kGetSprite))(def);  // (kept)
    if (!sprite) return;
    const auto at = [](const uint8_t* p) { return *reinterpret_cast<uint32_t* const*>(p); };
    uint32_t* group = reinterpret_cast<uint32_t*>(uintptr_t(at(sprite + kGroups)[0]));
    static std::deque<std::vector<uint32_t>> roomy;
    std::vector<uint32_t>& frames = roomy.emplace_back(count, 0u);
    const uint32_t* was = reinterpret_cast<const uint32_t*>(uintptr_t(group[kGroupFrames / 4]));
    std::copy(was, was + std::min(size_t(group[0]), count), frames.begin());
    group[kGroupFrames / 4] = uint32_t(uintptr_t(frames.data()));
}

void OpenSodSpBattlePanels() {
    constexpr uint32_t kOpenHandler = 0x16510, kDrawQuick = 0x8cf0, kQuickPanel = 0x67620, kQuickSlots = 0x67624, kSlotStride = 8, kWidgetPcx = 0x30;
    constexpr uint32_t kPcxHeight = 0x28, kPcxPitch = 0x2c, kPcxMap = 0x30, kSlots = 10;
    uint8_t* dll = reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll"));
    if (!dll) return;
    const auto at = [](uint32_t a) { return *reinterpret_cast<const uint32_t*>(uintptr_t(a)); };
    // The DLL never clears a slot's picture: under the icons' few transparent dots lies what the heap held.
    for (uint32_t k = 0; k < kSlots; ++k)
        if (const uint32_t widget = *reinterpret_cast<const uint32_t*>(dll + kQuickSlots + k * kSlotStride)) {
            const uint32_t pcx = at(widget + kWidgetPcx);
            if (pcx) std::memset(reinterpret_cast<void*>(uintptr_t(at(pcx + kPcxMap))), 0, at(pcx + kPcxHeight) * at(pcx + kPcxPitch));
        }
    reinterpret_cast<void(__fastcall*)(void*, void*, int)>(dll + kDrawQuick)(dll + kQuickPanel, nullptr, 0);  // the pictures anew
    uint8_t hook[64] = {};
    uint32_t context[9] = {};
    // The towers' names, from the DLL's language file; the game reads ours from CoreGame's.
    const auto text = [dll](uint32_t rva) {  // a std::string
        const char* p = *reinterpret_cast<const uint32_t*>(dll + rva + 0x14) >= 16 ? *reinterpret_cast<const char**>(dll + rva)
                                                                                  : reinterpret_cast<const char*>(dll + rva);
        return std::string(p, *reinterpret_cast<const uint32_t*>(dll + rva + 0x10));
    };
    h3::ui::SodSpQueueText() = {text(0x66b60), text(0x66b78), text(0x66b90)};
    reinterpret_cast<int(__stdcall*)(void*, void*)>(dll + kOpenHandler)(hook, context);
}

void ForgetSodSpBattlePanels() {
    constexpr uint32_t kPanels = 0x67620, kPanelsEnd = 0x677b0;  // the quick spells, the queue, the cell under the pointer
    constexpr uint32_t kHoverCell = 0x677ac, kDefendAll = 0x67798, kDefendRound = 0x6779c;
    if (uint8_t* dll = reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll"))) {
        std::memset(dll + kPanels, 0, kPanelsEnd - kPanels);
        std::memset(dll + kHoverCell, 0xff, sizeof(int32_t));  // none
        // The order "defend" to all the stacks (0x1000dde0 forgets it when a battle starts).
        std::memset(dll + kDefendAll, 0, sizeof(int32_t));
        std::memset(dll + kDefendRound, 0xff, sizeof(int32_t));
    }
    h3::combat::SodSpDefendAll() = {};
}

bool SodSpQueueDefined(void* imageCombatManager) {
    constexpr uint32_t kCollect = 0x15e50, kMoves = 84, kMoveSize = 0x28;
    uint8_t* dll = reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll"));
    if (!dll) return true;
    alignas(4) uint8_t moves[(kMoves + 1) * kMoveSize] = {};
    reinterpret_cast<void(__fastcall*)(void*, void*)>(dll + kCollect)(imageCombatManager, moves);
    return *reinterpret_cast<const uint32_t*>(moves + (kMoves - 1) * kMoveSize) != 0;  // the last one's stack
}

void HdDraws(bool on) {
    Stage::State* s = Stage::State::Active();
    if (!s || s->hdDraws == on) return;
    s->hdDraws = on;
    s->traps.clear();
    s->image.reset();
    if (on) {
        s->image = std::make_unique<hd::OriginalWith>(s->kept);
        s->SetTraps();
        h3::mod::Current() = s->options;
        return;
    }
    static const std::vector<uint32_t> colours = [] {
        std::vector<uint32_t> list;
        std::ifstream f(std::string(H3_REPO_DIR) + "/re/patchmap/hd_injections.csv");
        for (std::string line; std::getline(f, line);)
            if (line.find(",HD.True32,text,") != std::string::npos) list.push_back(uint32_t(std::strtoul(line.c_str(), nullptr, 16)));
        return list;
    }();
    s->image = std::make_unique<hd::OriginalWith>(uistand::g_surface.deep ? colours : std::vector<uint32_t>());
    s->options = h3::mod::Current();
    h3::mod::Current() = h3::mod::Options();
}

void MakeStartPictures() { MakeHdPictures(); }

std::string StandName() {
    const uistand::Surface s = CopySurface();
    return std::to_string(s.w) + "x" + std::to_string(s.h) + (s.deep ? "x32" : "x16");
}

Stage::Stage(const char* name, Mods mods, const Setup& setup) {
    if (!GetModuleHandleA("HD_SOD.dll")) {
        problem_ = "HD_SOD.dll not loaded";
        return;
    }
    if (!Asked()) {
        problem_ = "only when the filter names it (h3_hdstand HdPicture_<window>_<mods>)";
        return;
    }
    if (mods == Mods::kHdSodSp && !hdopt::SodSpOption(0)) {
        problem_ = "SoD_SP.dll not loaded";
        return;
    }
    uistand::Surface surface = CopySurface();
    if (setup.battle) surface.battle = true, surface.battleX = Variable("HD.Battle.X"), surface.battleY = Variable("HD.Battle.Y");
    if (uistand::Built() && !(uistand::g_surface.picture && uistand::g_surface.w == surface.w)) {
        problem_ = "the process's stand has another surface: run the HdPicture_ tests by themselves";
        return;
    }
    KeepStandCopy();
    state_ = std::make_unique<State>();
    State& s = *state_;
    s.name = name, s.mods = mods;
    s.savedSurface = uistand::g_surface, s.savedFolder = uistand::hdFolder, s.savedOptions = h3::mod::Current();
    s.savedDeep = h3::ui::Bitmap16::deep;
    surface.hd = true;  // at 800x600 too
    uistand::g_surface = surface;
    uistand::hdFolder = hd::HdDir() + "\\_HD3_Data\\Common";
    h3::ui::Bitmap16::deep = surface.deep;
    h3::mod::Current() = Shipped(mods);
    if (!setup.folders) h3::mod::Current().hd.mapFolders = h3::mod::Current().hd.mapFileNames = false;
    // HD+'s rules and starting heroes are of modules that are left out.
    h3::mod::Options::Hd& options = h3::mod::Current().hd;
    options.scenarioSetup = options.renameRandomMaps = options.hotSeatNames = setup.scenario;
    if (setup.scenario) options.mapFileNames = true;
    options.randomMapRules = options.computerHeroes = options.dayStampSaves = false;
    h3::mod::Current().hd.inviteHero = setup.invite;
    if (uint8_t* bytes = hdopt::SodSpOption(0)) {
        s.savedBytes.assign(bytes, bytes + hdopt::kSodSpOptionCount);
        std::fill(bytes, bytes + hdopt::kSodSpOptionCount, uint8_t(0));
        for (const h3::mod::BuiltinRow& row : h3::mod::BuiltinRows())
            if (const int i = h3::mod::BuiltinSodSpIndex(row); i >= 0 && mods == Mods::kHdSodSp) bytes[i] = row.shipped;
    }
    *reinterpret_cast<uint32_t*>(uintptr_t(hdopt::kRemoteOn)) = 0;
    *reinterpret_cast<uint32_t*>(uintptr_t(hdopt::kNetProtocol)) = 0;
    // Ours asks for a multiplayer game what the image does (every fourth battle is a network one).
    h3::mod::MultiplayerProbe() = &hdopt::ImageIsMultiplayer;
    // At an address both mods hook (the meeting's clicks 0x5b0100, the hero screen's 0x4dd540) HD's hook is kept with
    // the whole chain: SoD_SP's part out of it.
    if (mods != Mods::kHdSodSp) s.withoutSodSp = std::make_unique<hd::WithoutOwner>("SoD_SP");
    std::vector<uint32_t> online;
    std::vector<uint32_t> keep = Injections(mods, online, setup.folders, setup.scenario, setup.invite);
    // SoD_SP writes some of the image itself, without an injection (sodsp_direct_writes.csv).
    if (mods == Mods::kHdSodSp)
        for (uint32_t at : hd::DirectWritesOf("SoD_SP.loaded"))
            if (!OnlyWhileViewing(at)) keep.push_back(at);
    if (const char* drop = std::getenv("H3_HD_DROP"))
        for (uint32_t at : Addresses(drop)) keep.erase(std::remove(keep.begin(), keep.end(), at), keep.end());
    keep.insert(keep.end(), setup.also.begin(), setup.also.end());
    for (uint32_t at : setup.leaveOut) keep.erase(std::remove(keep.begin(), keep.end(), at), keep.end());
    s.withoutOnline = std::make_unique<hd::WithoutOwner>("HD.TE", online);
    // The links of the modules left out in the chains they share with others, but those of the windows' and the texts'
    // parts (Options::Hd::plus): the rest of HD+ and wzx_HW needs what their start and their windows set.
    // A test that names the addresses to leave a module out at (Setup::withoutAt) runs the rest of that module.
    for (const char* module : {"HD+", "wzx_HW"})
        if (!setup.without || setup.withoutAt.empty() || std::strcmp(module, setup.without) != 0)
            s.withoutLinks.push_back(std::make_unique<hd::WithoutOwner>(module, SharedLinks(module, mods)));
    // H3_HD_WITHOUT=module@0x..: that module's link out of the chain at one address (bisecting).
    if (const char* link = std::getenv("H3_HD_WITHOUT"))
        if (const char* at = std::strchr(link, '@'))
            s.withoutLinks.push_back(std::make_unique<hd::WithoutOwner>(std::string(link, at).c_str(), Addresses(at + 1)));
    if (setup.without)
        s.withoutModule = std::make_unique<hd::WithoutOwner>(setup.without, setup.withoutAt.empty() ? ModuleLinks(setup.without) : setup.withoutAt);
    s.image = std::make_unique<hd::OriginalWith>(keep);
    s.kept = keep;
    s.ShareHdPlusNumbers();
    s.SetTraps();
    if (mods == Mods::kHdSodSp) hdopt::InstallSodSpCombatSpeeds(), hdopt::ShareSodSpHintTexts(), StartTextColours();
    if (uint32_t& slot = *reinterpret_cast<uint32_t*>(uintptr_t(kSoundManager)); setup.soundManager && !slot) {
        static uint8_t manager[0x200];
        static const bool ready = (InitializeCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(manager + 0x90)), true);
        (void)ready;
        slot = uint32_t(uintptr_t(manager)), s.soundManager = true;
    }
    auto& made = setup.plain ? uistand::Session::made : scrstand::Screens::made;
    made = [](h3::res::ResourceContext& ctx) {
        auto files = std::make_shared<hd::ModFiles>(ctx);
        MakeHdPictures();
        if (h3::mod::SodSpLoaded()) {
            static const bool there = LoadSodSpBattleSprites();
            if (there) h3::ui::AddSodSpFrames(ctx, SodSpArchive());
        }
        return files;
    };
    // The stand copies speak Russian (their <Language>).
    h3::content::TextStore& texts = h3::content::Texts();
    texts.SetGameLanguage("ru");
    texts.LoadFolder(h3::content::kCoreOwner, std::string(H3_REPO_DIR) + "/lang");
    texts.SetLanguage("ru");
    {  // SoD_SP's lines of the spell descriptions, as the game sets them at its start (app.cpp)
        h3::ui::screens::SodSpSpellTexts& t = h3::ui::screens::SodSpSpellText();
        const std::pair<std::string*, const char*> kLines[] = {
            {&t.elementals, "elementals"}, {&t.cure, "cure"}, {&t.hypnotize, "hypnotize"}, {&t.resurrection, "resurrection"},
            {&t.visions, "visions"}, {&t.flyWaterWalk, "flyWaterWalk"}, {&t.increase, "increase"}, {&t.reduce, "reduce"},
            {&t.reduceByPercentage, "reduceByPercentage"}, {&t.dimensionDoorTownPortal, "dimensionDoorTownPortal"},
            {&t.sacrifice, "sacrifice"}, {&t.fireShield, "fireShield"}};
        for (const auto& [line, key] : kLines) *line = h3::content::CoreGameText(std::string("spellbook.sodsp.") + key);
    }
    scrstand::Screens::pictures = &s;
    uistand::g_onBlit = &State::OnBlit;
    State::Active() = &s;
}

Stage::~Stage() {
    if (!state_) return;
    State& s = *state_;
    State::Active() = nullptr;
    uistand::g_onBlit = nullptr;
    scrstand::Screens::pictures = nullptr;
    scrstand::Screens::made = nullptr;
    uistand::Session::made = nullptr;
    if (s.mods == Mods::kHdSodSp) hdopt::InstallSodSpCombatSpeeds(false);
    if (s.soundManager) *reinterpret_cast<uint32_t*>(uintptr_t(kSoundManager)) = 0;
    s.traps.clear();
    s.image.reset();
    // The links back in the opposite order they were taken out: each keeps its number in the chain as it was then.
    s.withoutModule.reset();
    while (!s.withoutLinks.empty()) s.withoutLinks.pop_back();
    s.withoutOnline.reset();
    s.withoutSodSp.reset();
    if (uint8_t* bytes = hdopt::SodSpOption(0)) std::copy(s.savedBytes.begin(), s.savedBytes.end(), bytes);
    s.TakeAwayBelow();
    h3::mod::Current() = s.savedOptions;
    h3::mod::MultiplayerProbe() = nullptr;
    h3::mod::Multiplayer() = false;
    h3::content::Texts() = s.savedTexts;
    h3::ui::screens::SodSpSpellText() = {};
    // The stand keeps its surface for the process: a next Stage finds it.
    if (!uistand::Built()) uistand::g_surface = s.savedSurface, h3::ui::Bitmap16::deep = s.savedDeep;
    uistand::hdFolder = s.savedFolder;
}

void Stage::Mask(Rect surface, const char* reason) {
    if (state_) state_->masks.push_back({surface, reason});
}
int Stage::Compared() const { return state_ ? state_->compared : 0; }
int Stage::Different() const { return state_ ? state_->different : 0; }
void Stage::Print() const {
    if (!state_) return;
    std::printf("  %s %s: %d pictures compared, %d differ; %d cases ours refuses left out\n", state_->name.c_str(),
                StandName().c_str(), Compared(), Different(), state_ ? state_->refused : 0);
    for (const auto& [m, why] : state_->masks) std::printf("  not compared: (%d, %d)-(%d, %d): %s\n", m.l, m.t, m.r, m.b, why.c_str());
}

}  // namespace hdpicture
