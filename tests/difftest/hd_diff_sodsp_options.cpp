// SoD_SP's own option windows on the HD stand: the DLL's functions run with the image's window manager, ours with ours,
// over the same random input. Compared: the pictures, the pointers, the boxes with their texts, the options and colours
// afterwards, the writes of the settings file.
//   HdSodSp_OptionsWindow  F12 (0x10033bc0, the clicks 0x10034e90, the scroll bar 0x10033aa0);
//   HdSodSp_ColoursWindow  Ctrl + F12 (0x10034a80, 0x100350f0) and the window of one colour (0x100346f0, 0x10034630);
//   HdSodSp_OptionKeys     which key opens which window: the handlers of the adventure map, a battle, the hero screen and
//                          the six menu windows, and the message in place of the multiplayer window.
#include <windows.h>
#undef DialogBox

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstring>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/hd_stand.h"
#include "difftest/screen_stand.h"
#include "h3/content/text.h"
#include "h3/mod/builtin_options.h"
#include "h3/mod/mod_store.h"
#include "h3/mod/options.h"
#include "h3/ui/menu/main_menu.h"
#include "h3/ui/normal_dialog.h"
#include "h3/ui/screens/sodsp_options_window.h"
#include "test.h"

namespace hd {  // hd_diff_widgets.cpp
bool LoadTextColours();
const std::vector<uint32_t>& TextColourSites();
std::shared_ptr<void> HookTextColourPixel();
}  // namespace hd

namespace {
using calltrap::Call;
using calltrap::Conv;
namespace ui = h3::ui;
namespace mod = h3::mod;
using ui::screens::SodSpDialogWindow;
using ui::screens::SodSpOptionsWindow;

// SoD_SP.dll 1.19.3.15.
constexpr uint32_t kOptionsRva = 0x33bc0, kColoursRva = 0x34a80, kSaveRva = 0x26430, kQueueRva = 0x15cc0, kMinimapRva = 0xdc00,
                   kBanksRva = 0x16ea0, kSetColourRva = 0x37310;
constexpr uint32_t kValues = 0x66688, kLocks = 0x666b0, kColours = 0x666e8, kColourSize = 0x10, kTextColour = 0x666e4,
                   kQueueVariable = 0x65788, kLabelLetters = 0x66c98;
constexpr uint32_t kTitle = 0x66bd8, kOptionTexts = 0x66c9c, kColourTexts = 0x657d8, kTextSize = 0x18, kColourChanged = 0x65790;
// The image.
constexpr uint32_t kCombatManager = 0x699420, kTownTable = 0x660428, kInBattle = 0x132fc, kFusionAt = 0xd40, kMouse = 0x6992b0;
constexpr uint8_t kFree = 2;
constexpr int kOptions = mod::SodSpDialog::kOptions, kColourCount = mod::SodSpDialog::kColours;

uint8_t* Dll() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("SoD_SP.dll")); }
uint32_t U(const void* p) { return uint32_t(uintptr_t(p)); }
template <class T>
T& Mem(uint32_t a) {
    return *reinterpret_cast<T*>(uintptr_t(a));
}
template <class T>
T& DllAt(uint32_t rva) {
    return *reinterpret_cast<T*>(Dll() + rva);
}
// A std::string of the DLL.
char* StringAt(uint32_t rva) {
    uint8_t* s = Dll() + rva;
    uint32_t capacity;
    std::memcpy(&capacity, s + 20, 4);
    return capacity > 15 ? *reinterpret_cast<char**>(s) : reinterpret_cast<char*>(s);
}

// The DLL's texts name its own settings file, ours the port's: a name of the same length put into the DLL's.
class FileName {
public:
    FileName() {
        for (uint32_t rva = kTitle; rva < kLabelLetters; rva += kTextSize) Take(rva);
    }
    ~FileName() {
        for (char* p : places_) std::memcpy(p, kTheirs, sizeof kTheirs - 1);
    }

private:
    static constexpr char kTheirs[] = "SoD_SP.ini", kOurs[] = "h3_mod.ini";
    static_assert(sizeof kTheirs == sizeof kOurs);
    void Take(uint32_t rva) {
        for (char* p = StringAt(rva); (p = std::strstr(p, kTheirs)) != nullptr;) {
            std::memcpy(p, kOurs, sizeof kOurs - 1);
            places_.push_back(p);
        }
    }
    std::vector<char*> places_;
};

constexpr const char* kKeys[] = {
    "DisablePlague", "DisableDoubleGrowth", "DisableWeeklyGrowth", "FixTurretBug", "FixCreaturesOverflow", "FixResourcesOverflow",
    "FixPrimaryOverflow", "CombatObstacles", "CreaturesSplit", "OriginalRNG", "BerserkAI", "ResourcesFormat", "CombatRMBTextbox",
    "CombatCoordinates", "ShowHitPoints", "ShowMoveSequence", "TurboAnimation", "AICheats", "SpellDetails", "AdventureCoordinates",
    "RealKills", "QuickSpellPanel", "BattleQueuePanel", "BattleQueueText", "AdmiralBugFix", "MovementBugs", "CloneBug", "Earthquake",
    "EventBug", "AIMinimap", "Vanish", "AnchorBug", "FastBattleBugs", "NagaBank", "Hireable", "QCoverflow", "AINecromancy",
    "HeroFusion", "AIMagicMirror", "EnchantersFix"};
constexpr const char* kColourKeys[] = {"AdventureCoord", "HitPoints", "KillAll", "KillSome", "MoveSequence", "BattleCoord"};
static_assert(std::size(kKeys) == size_t(kOptions) && std::size(kColourKeys) == size_t(kColourCount));

// The port's texts in the language the DLL read, compared with the DLL's one by one.
class Texts {
public:
    Texts() {
        auto& texts = h3::content::Texts();
        texts.LoadFolder(h3::content::kCoreOwner, std::string(H3_REPO_DIR) + "/lang");
        for (const char* language : {"en", "ru"}) {
            texts.SetLanguage(language), texts.SetGameLanguage(language);
            std::string d;
            const auto check = [&](uint32_t rva, const std::string& key) {
                if (h3::content::CoreGameText(key) != StringAt(rva))
                    d += " " + key + " [" + StringAt(rva) + "] / [" + h3::content::CoreGameText(key) + "]";
            };
            constexpr const char* kCommon[] = {"title", "about", "ok", "save", "saveAsk", "saveFailed", "saved", "locked"};
            for (size_t i = 0; i < std::size(kCommon); ++i)
                check(kTitle + kTextSize * uint32_t(i), std::string("sodsp.options.") + kCommon[i]);
            for (uint32_t i = 0; i < uint32_t(kOptions); ++i) {
                check(kOptionTexts + 2 * kTextSize * i, std::string("sodsp.option.") + kKeys[i]);
                check(kOptionTexts + 2 * kTextSize * i + kTextSize, std::string("sodsp.option.") + kKeys[i] + ".about");
            }
            constexpr const char* kColourCommon[] = {"changed", "title", "about"};
            for (uint32_t i = 0; i < 3; ++i) check(kColourChanged + kTextSize * i, std::string("sodsp.colors.") + kColourCommon[i]);
            for (uint32_t i = 0; i < uint32_t(kColourCount); ++i) {
                check(kColourTexts + 2 * kTextSize * i, std::string("sodsp.color.") + kColourKeys[i]);
                check(kColourTexts + 2 * kTextSize * i + kTextSize, std::string("sodsp.color.") + kColourKeys[i] + ".about");
            }
            same = d.empty();
            difference += std::string(language) + ":" + d.substr(0, 600) + "; ";
            if (same) break;
        }
    }
    ~Texts() { h3::content::Texts() = saved_; }
    bool same = false;
    std::string difference;

private:
    h3::content::TextStore saved_ = h3::content::Texts();
};

void __stdcall SetVariable(void*, uint32_t) {}

// What a test of the windows changes, put back at its end.
struct State {
    mod::Options options = mod::Current();
    mod::SodSpSession session = mod::SodSpSessionState();
    std::array<uint8_t, 0x100> bytes;
    uint32_t variable = DllAt<uint32_t>(kQueueVariable), colour = DllAt<uint32_t>(kTextColour);
    uint32_t combat = Mem<uint32_t>(kCombatManager), towns = Mem<uint32_t>(kTownTable);
    static constexpr uint32_t kFrom = 0x66680;
    State() { std::memcpy(bytes.data(), Dll() + kFrom, 0x68); }
    ~State() {
        std::memcpy(Dll() + kFrom, bytes.data(), 0x68);
        DllAt<uint32_t>(kQueueVariable) = variable, DllAt<uint32_t>(kTextColour) = colour;
        Mem<uint32_t>(kCombatManager) = combat, Mem<uint32_t>(kTownTable) = towns;
        mod::Current() = options, mod::SodSpSessionState() = session;
    }
};

// Both windows' surroundings.
struct Windows {
    State state;
    FileName fileName;
    Texts texts;
    std::vector<uint8_t> battle = std::vector<uint8_t>(0x14000, 0), towns = std::vector<uint8_t>(0x1000, 0);
    void* variableTable[4] = {nullptr, reinterpret_cast<void*>(&SetVariable), nullptr, nullptr};
    void* variable[2] = {variableTable, nullptr};
    mod::ModStore store;
    int sodsp = -1;

    Windows() {
        DllAt<uint32_t>(kQueueVariable) = U(variable);
        Mem<uint32_t>(kCombatManager) = U(battle.data()), Mem<uint32_t>(kTownTable) = U(towns.data());
        store.SetPackages(mod::BuiltinPackages(), &h3::content::Texts());
        for (int m = 0; m < store.Count(); ++m) store.SetEnabled(m, true);
        sodsp = store.Find(mod::kSodSpGroupId);
        mod::ApplyBuiltinOptions(store, mod::Current());
        mod::Current().hd.textColors = true;
    }
};

void DropVideo(scrstand::Screens& s) {  // every window of SoD_SP pauses the video: ours in App::SodSpOptions
    s.refCalls.erase(std::remove_if(s.refCalls.begin(), s.refCalls.end(),
                                    [](const std::string& call) { return call == "videoPause" || call == "videoResume"; }),
                     s.refCalls.end());
}

struct Mouse {
    std::mt19937& r;
    scrstand::Screens& s;
    int x, y;  // the window's corner
    int Between(int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }
    void Move(int mx, int my) {
        ui::Message m;
        m.id = ui::kMsgMouseMove, m.mouseX = m.codeX = x + mx, m.mouseY = m.codeY = y + my;
        s.Post(m);
    }
    void Press(int mx, int my, bool right) {
        Move(mx, my);
        ui::Message m;
        m.mouseX = m.codeX = x + mx, m.mouseY = m.codeY = y + my;
        if (right) m.qualifier = ui::kModRight;
        m.id = right ? ui::kMsgRightDown : ui::kMsgLeftDown, s.Post(m);
        m.id = right ? ui::kMsgRightUp : ui::kMsgLeftUp, s.Post(m);
    }
};
}  // namespace

namespace {
// The answer of an option without a port: its name in the text.
std::string Missing(int i) {
    std::string t = h3::content::CoreGameText("sodsp.options.missing");
    return t.replace(t.find("%s"), 2, h3::content::CoreGameText(std::string("sodsp.option.") + kKeys[i]));
}
}  // namespace

TEST(HdSodSp_OptionsWindow) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    if (!hd::LoadTextColours()) SKIP("H3.TextColor.dll not loaded");
    const bool pictures = scrstand::Screens::pictures != nullptr;  // (whole pictures: the stage has the mods' code and files)
    std::optional<hd::OriginalWith> original;
    std::shared_ptr<void> pixel;
    if (!pictures) original.emplace(hd::TextColourSites()), pixel = hd::HookTextColourPixel();
    scrstand::Screens s;
    if (!s.Ok()) SKIP("no game data");
    Windows w;
    if (!w.texts.same) test::Fail(__FILE__, __LINE__, w.texts.difference);
    calltrap::Traps traps;
    int theirQueue = 0, ourQueue = 0, theirSaves = 0, ourSaves = 0, minimap = 0, banks = 0;
    bool written = false;
    DWORD old = 0;
    for (uint32_t rva : {kSaveRva, kQueueRva, kMinimapRva, kBanksRva}) VirtualProtect(Dll() + rva, 16, PAGE_EXECUTE_READWRITE, &old);
    traps.Add(U(Dll() + kSaveRva), 0, Conv::Callee, [&](const Call&) { return ++theirSaves, uint32_t(written); });
    traps.Add(U(Dll() + kQueueRva), 1, Conv::Callee, [&](const Call&) { return ++theirQueue, 0u; });
    traps.Add(U(Dll() + kMinimapRva), 1, Conv::Callee, [&](const Call&) { return ++minimap, 0u; });
    traps.Add(U(Dll() + kBanksRva), 0, Conv::Callee, [&](const Call&) { return ++banks, 0u; });
    mod::SodSpDialog dialog(w.store);
    // The window's columns, from its labels.
    size_t letters = 0;
    for (const char* key : kKeys) letters = std::max(letters, h3::content::CoreGameText(std::string("sodsp.option.") + key).size());
    CHECK_EQ(int(letters), DllAt<int32_t>(kLabelLetters));
    const int column = int(letters) * 3 + 0x7c, width = 2 * column + 0x55, height = 0x1b3;
    std::mt19937 r(0x33bc0);
    Mouse mouse{r, s, (800 - width) >> 1, (600 - height) >> 1};
    int bad = 0, cases = 0, refused = 0, flips = 0, boxes = 0, battles = 0, missed = 0;
    const int n = 480;  // 12 s; a quarter of them never presses the minimap or the bank option
    for (int c = 0; c < n && bad < 6; ++c) {
        const int local = int(r() % 8);
        s.world.playerIsLocal = {}, s.world.playerIsLocal[size_t(local)] = 1;
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        // The options, the locks; one the port has not yet is locked on both sides.
        auto& locks = mod::SodSpSessionState().locks;
        std::array<uint8_t, size_t(kOptions)> before;
        for (int i = 0; i < kOptions; ++i) {
            const size_t k = size_t(i);
            locks[k] = kFree;
            const bool missing = dialog.StateOf(i) == mod::SodSpDialog::State::kMissing;
            uint8_t on = uint8_t(r() % 2);
            if (missing) on = 0;
            else if (dialog.Value(i) != (on != 0)) CHECK(dialog.Flip(i));
            if (missing) locks[k] = 0;
            else if (r() % 8 == 0) locks[k] = on;
            Dll()[kValues + k] = before[k] = on, Dll()[kLocks + k] = locks[k];
        }
        const bool battle = r() % 3 == 0;
        battles += battle;
        // The battle's window: the shadow's hook of SoD_SP (0x100167b0) reads its place, here far from every window.
        static constexpr std::array<int32_t, 10> kFarWindow = {0, 0, 0, 0, 0, 0, -10000, -10000, 0, 0};
        const uint32_t field = battle ? U(kFarWindow.data()) : 0;
        std::memcpy(&w.battle[kInBattle], &field, 4);
        ui::Message lost;
        lost.id = ui::kMsgMouseMove;
        s.Post(lost);
        for (int i = int(r() % 3); i > 0; --i)  // the last rows are far down
            mouse.Press(mouse.Between(0x13, 0x22), mouse.Between(0x15c, 0x176), false);
        for (int i = mouse.Between(2, 12); i > 0; --i) {
            const int what = int(r() % 12);
            if (what < 7) {
                const int option = int(r() % 20);
                const int x = (option & 1) * column + mouse.Between(0x2d, 0x4c), y = 0x50 + option / 2 * 0x1e + mouse.Between(0, 0x18);
                mouse.Press(x, y, what == 0);
            } else if (what < 10) {
                mouse.Press(mouse.Between(0x13, 0x22), mouse.Between(0x51, 0x176), false);
            } else if (what == 10) {
                mouse.Press(column + mouse.Between(0x54, 0x90), mouse.Between(0x17f, 0x198), r() % 4 == 0);
            } else {
                mouse.Press(mouse.Between(0, width), mouse.Between(0, height), r() % 3 == 0);
            }
        }
        for (int i = 0; i < 12; ++i) s.Answer(r() % 3 ? ui::kReturnAccept : ui::kReturnDecline);
        written = r() % 2;
        s.escapeWhenDone = true;
        s.escapeKey = 0x1c;  // the OK button's key
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        theirQueue = ourQueue = theirSaves = ourSaves = 0;
        const int pointerFrame = Mem<int32_t>(Mem<uint32_t>(kMouse) + 0x50), pointerSet = Mem<int32_t>(Mem<uint32_t>(kMouse) + 0x4c);
        reinterpret_cast<void(__cdecl*)()>(Dll() + kOptionsRva)();
        uistand::g_clock = clock0;
        s.world.refused = false;
        ui::screens::SodSpOptionsWorld options;
        options.dialog = &dialog, options.inBattle = battle;
        options.pointerFrame = pointerFrame, options.pointerSet = pointerSet;
        options.save = [&] { return ++ourSaves, written; };
        options.changed = [&](int option) { ourQueue += option == 23 && battle; };
        ui::screens::RunSodSpOptions(s.world, options, false);
        if (s.Refused()) {
            ++refused;
            continue;
        }
        ++cases;
        boxes += int(s.host.dialogs.size());
        DropVideo(s);
        // An option the port has not yet answers with a text of its own; the DLL's is locked for the case.
        for (auto& box : s.host.dialogs)
            for (int i = 0; i < kOptions; ++i)
                if (dialog.StateOf(i) == mod::SodSpDialog::State::kMissing && box.text == Missing(i))
                    box.text = h3::content::CoreGameText("sodsp.options.locked"), ++missed;
        std::string d = s.Compare();
        for (int i = 0; i < kOptions; ++i) {
            const bool missing = dialog.StateOf(i) == mod::SodSpDialog::State::kMissing;
            const bool theirs = Dll()[kValues + size_t(i)] != 0;
            if (!missing) flips += theirs != (before[size_t(i)] != 0);
            if (d.empty() && !missing && theirs != dialog.Value(i))
                d = std::string("option ") + kKeys[i] + " " + std::to_string(theirs) + "/" + std::to_string(dialog.Value(i));
        }
        if (d.empty() && theirSaves != ourSaves) d = "saves " + std::to_string(theirSaves) + "/" + std::to_string(ourSaves);
        if (d.empty() && theirQueue != ourQueue) d = "the queue " + std::to_string(theirQueue) + "/" + std::to_string(ourQueue);
        if (!d.empty() && ++bad) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + (battle ? " battle: " : ": ") + d);
    }
    std::printf("HdSodSp_OptionsWindow: %d windows (%d in a battle, %d not reproduced), %d options changed, %d boxes (%d for an option not"
                " ported yet), %d differ\n", cases,
                battles, refused, flips, boxes, missed, bad);
    CHECK_EQ(bad, 0);
    CHECK(cases > n / 2 && flips > n / 2 && boxes > n / 4 && minimap > 0 && banks > 0);
}

namespace {
// Both sides read HD's loose files (stripe3d.bmp): the image through HD's loader, with no folder of the game before it.
class HdFiles {
public:
    explicit HdFiles(scrstand::Screens& s) : ctx_(s.st.ctx), saved_(ctx_) {
        const std::string root = hd::HdDir() + "\\_HD3_Data", noFolder = root + "\\Common\\no such folder\\";
        overlay_.AddFolder(root + "\\Common");
        std::memcpy(path_, &Mem<uint8_t>(kPathString), sizeof path_);
        std::memset(&Mem<uint8_t>(kPathString + 4), 0, 12);
        ref::CallFast<void>(kSetPath, noFolder.c_str());
        ref::SetRefMode(kFilesFirst);
        ctx_.mode = kFilesFirst, ctx_.diskPrefix = noFolder, ctx_.overlay = &overlay_;
    }
    ~HdFiles() {
        ref::SetRefMode(saved_.mode);
        std::memcpy(&Mem<uint8_t>(kPathString), path_, sizeof path_);
        ctx_ = saved_;
    }
    HdFiles(const HdFiles&) = delete;

private:
    static constexpr uint32_t kSetPath = 0x55a800, kPathString = 0x69e528;
    static constexpr int kFilesFirst = 3;
    h3::res::FileOverlay overlay_;
    h3::res::ResourceContext& ctx_;
    h3::res::ResourceContext saved_;
    uint8_t path_[16];
};
}  // namespace

TEST(HdSodSp_ColoursWindow) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    if (!hd::LoadTextColours()) SKIP("H3.TextColor.dll not loaded");
    using Interface = void*(__cdecl*)();
    const auto interfaceOf = reinterpret_cast<Interface>(
        reinterpret_cast<void*>(GetProcAddress(GetModuleHandleA("H3.TextColor.dll"), "GetTextColor_")));
    CHECK(interfaceOf != nullptr);
    // The picker's frame is a file of HD's Common folder: HD's hook of the 8-bit pictures' loader stays. Not the fonts'
    // one: a test before this one leaves the archives' fonts in the image's cache.
    constexpr uint32_t kBitmapLoader = 0x55aa10;
    std::vector<uint32_t> keep = hd::TextColourSites();
    keep.push_back(kBitmapLoader);
    const bool pictures = scrstand::Screens::pictures != nullptr;
    std::optional<hd::OriginalWith> original;
    std::shared_ptr<void> pixel;
    if (!pictures) original.emplace(keep), pixel = hd::HookTextColourPixel();
    scrstand::Screens s;
    if (!s.Ok()) SKIP("no game data");
    std::optional<HdFiles> files;
    if (!pictures) files.emplace(s);
    Windows w;
    if (!w.texts.same) test::Fail(__FILE__, __LINE__, w.texts.difference);
    void* colours = interfaceOf();
    DllAt<uint32_t>(kTextColour) = U(colours);
    // The list the window offers: its names and their order.
    void** const table = *static_cast<void***>(colours);
    const int count = reinterpret_cast<int(__thiscall*)(void*)>(table[0])(colours);
    // Built anew at each call: a window lets the list go when it closes.
    const auto listNow = [&] {
        const uint8_t* const list = static_cast<const uint8_t*>(reinterpret_cast<void*(__thiscall*)(void*)>(table[1])(colours));
        uint8_t* first;
        std::memcpy(&first, list + 4, 4);
        return first;
    };
    const uint8_t* const entries = listNow();
    const std::vector<std::string>& names = mod::SodSpColourNames();
    CHECK_EQ(count, int(names.size()));
    const auto nameAt = [](const uint8_t* entry) {
        const char* p;
        std::memcpy(&p, entry + 4, 4);
        return std::string(p ? p : "");
    };
    for (int i = 0; i < std::min(count, int(names.size())); ++i)
        if (nameAt(entries + kColourSize * size_t(i)) != names[size_t(i)]) {
            test::Fail(__FILE__, __LINE__, "colour " + std::to_string(i) + ": " + nameAt(entries + kColourSize * size_t(i)) + " / " + names[size_t(i)]);
            break;
        }
    calltrap::Traps traps;
    int theirSaves = 0, ourSaves = 0;
    bool written = false;
    DWORD old = 0;
    VirtualProtect(Dll() + kSaveRva, 16, PAGE_EXECUTE_READWRITE, &old);
    traps.Add(U(Dll() + kSaveRva), 0, Conv::Callee, [&](const Call&) { return ++theirSaves, uint32_t(written); });
    mod::SodSpDialog dialog(w.store);
    constexpr int kW = 0x17c, kH = 0x140, kPickerW = 300, kPickerH = 0xe0;
    std::mt19937 r(0x34a80);
    Mouse mouse{r, s, (800 - kW) >> 1, (600 - kH) >> 1}, picker{r, s, (800 - kPickerW) >> 1, (600 - kPickerH) >> 1};
    int bad = 0, cases = 0, refused = 0, changed = 0, saves = 0;
    const int n = test::Cases(240);
    for (int c = 0; c < n && bad < 6; ++c) {
        const int local = int(r() % 8);
        s.world.playerIsLocal = {}, s.world.playerIsLocal[size_t(local)] = 1;
        s.SetPlayers(local, local, local);
        s.SyncGame();
        s.Reset(uint32_t(r()));
        uint8_t* const offered = listNow();
        std::array<std::string, size_t(kColourCount)> before;
        for (int i = 0; i < kColourCount; ++i) {
            const size_t pick = r() % names.size();
            reinterpret_cast<void(__thiscall*)(void*, void*)>(Dll() + kSetColourRva)(Dll() + kColours + kColourSize * size_t(i),
                                                                                      offered + kColourSize * pick);
            if (dialog.Colour(i) != names[pick]) CHECK(dialog.SetColour(i, names[pick]));
            before[size_t(i)] = names[pick];
        }
        ui::Message lost;
        lost.id = ui::kMsgMouseMove;
        s.Post(lost);
        for (int i = mouse.Between(1, 4); i > 0; --i) {
            const int what = int(r() % 10);
            if (what < 7) {
                mouse.Press(mouse.Between(0x2d, 0x4c), 0x50 + int(r() % 6) * 0x1e + mouse.Between(0, 0x18), what == 0);
                if (what == 0) continue;
                s.Post(lost);  // the first message of a new window is lost
                for (int k = mouse.Between(0, 4); k > 0; --k)
                    picker.Press(mouse.Between(0x1e, 0x10d), mouse.Between(0x92, 0xa1), r() % 8 == 0);
                const bool ok = r() % 3 != 0;
                picker.Press((ok ? 0x19 : kPickerW - 0x59) + mouse.Between(2, 0x3c), kPickerH - 0x32 + mouse.Between(2, 0x1a), false);
            } else if (what < 9) {
                mouse.Press(0x10f + mouse.Between(2, 0x3c), 0x10c + mouse.Between(2, 0x1c), r() % 4 == 0);
            } else {
                mouse.Press(mouse.Between(0, kW), mouse.Between(0, kH), r() % 3 == 0);
            }
        }
        for (int i = 0; i < 12; ++i) s.Answer(r() % 3 ? ui::kReturnAccept : ui::kReturnDecline);
        written = r() % 2;
        s.escapeWhenDone = true;
        s.escapeKey = 0x1c;
        const uint32_t clock0 = uint32_t(r());
        uistand::g_clock = clock0;
        theirSaves = ourSaves = 0;
        const int pointerFrame = Mem<int32_t>(Mem<uint32_t>(kMouse) + 0x50), pointerSet = Mem<int32_t>(Mem<uint32_t>(kMouse) + 0x4c);
        reinterpret_cast<void(__cdecl*)()>(Dll() + kColoursRva)();
        uistand::g_clock = clock0;
        s.world.refused = false;
        ui::screens::SodSpOptionsWorld options;
        options.dialog = &dialog, options.pointerFrame = pointerFrame, options.pointerSet = pointerSet;
        options.save = [&] { return ++ourSaves, written; };
        ui::screens::RunSodSpOptions(s.world, options, true);
        if (s.Refused()) {
            ++refused;
            continue;
        }
        ++cases, saves += ourSaves;
        DropVideo(s);
        std::string d = s.Compare();
        for (int i = 0; i < kColourCount; ++i) {
            const std::string theirs = nameAt(Dll() + kColours + kColourSize * size_t(i));
            changed += theirs != before[size_t(i)];
            if (d.empty() && theirs != dialog.Colour(i)) d = std::string("colour ") + kColourKeys[i] + " " + theirs + "/" + dialog.Colour(i);
        }
        if (d.empty() && theirSaves != ourSaves) d = "saves " + std::to_string(theirSaves) + "/" + std::to_string(ourSaves);
        if (!d.empty() && ++bad) test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": " + d);
    }
    std::printf("HdSodSp_ColoursWindow: %d colours in the list, %d windows (%d not reproduced), %d colours changed, %d saves, %d differ\n",
                count, cases, refused, changed, saves, bad);
    CHECK_EQ(bad, 0);
    CHECK(cases > n / 2 && changed > n / 3 && saves > n / 20);
}

// The handlers of the windows' keys (stdcall, the hook first), the image's own handler behind them a stand-in.
TEST(HdSodSp_OptionKeys) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    constexpr uint32_t kQuickLoad = 0x67abc, kDialog = 0x4f6c00;
    constexpr int kKeyF12 = 0x58, kOriginal = 7;
    struct Handler {
        const char* name;
        uint32_t rva;
        int arguments;  // besides the hook: the window (for a thiscall) and the message
    };
    constexpr Handler kHandlers[] = {{"hero screen", 0x67f0, 2},
                                     {"main menu, high scores, campaigns", 0x6f70, 1},
                                     {"campaign sets, scenario selection", 0x7000, 2},
                                     {"game type", 0x68c0, 1}};
    hd::OriginalWith original({});
    const State state;
    calltrap::Traps traps;
    int theirs[2] = {}, message = 0;
    DWORD old = 0;
    for (uint32_t rva : {kOptionsRva, kColoursRva}) {
        VirtualProtect(Dll() + rva, 16, PAGE_EXECUTE_READWRITE, &old);
        traps.Add(U(Dll() + rva), 0, Conv::Callee, [&theirs, rva](const Call&) { return ++theirs[rva == kColoursRva], 0u; });
    }
    std::string text;
    traps.Add(kDialog, 10, Conv::Callee, [&](const Call& c) {
        text = reinterpret_cast<const char*>(uintptr_t(c.ecx));
        return ++message, 0u;
    });
    void* pass[3];
    for (int k = 1; k < 3; ++k) pass[k] = traps.Thunk(k - 1, Conv::Callee, [](const Call&) { return uint32_t(kOriginal); });
    void* const quiet = traps.Thunk(0, Conv::Callee, [](const Call&) { return uint32_t(kOriginal); });
    int arguments = 1;
    void* getDefault = traps.Thunk(1, Conv::Callee, [&](const Call&) { return U(arguments == 1 ? quiet : pass[2]); });
    void* vtable[16] = {};
    vtable[0x2c / 4] = getDefault;
    void* hook[16] = {vtable};
    struct Host : scrstand::TestHost {
        int opened[2] = {};
        void SodSpOptions(bool colours) override { ++opened[colours]; }
    };
    mod::Current().sodsp.loaded = true;
    std::vector<uint8_t> hero(0x500, 0xff);
    const uint32_t heroWas = Mem<uint32_t>(0x698b70);
    Mem<uint32_t>(0x698b70) = U(hero.data());
    const int32_t quickLoadWas = DllAt<int32_t>(kQuickLoad);
    DllAt<int32_t>(kQuickLoad) = 0;
    std::mt19937 r(0x58);
    int bad = 0, opened = 0;
    const int n = test::Cases(3000);
    for (int c = 0; c < n && bad < 6; ++c) {
        const Handler& h = kHandlers[r() % std::size(kHandlers)];
        ui::Message m;
        m.id = r() % 3 ? ui::kMsgKeyUp : int32_t(r() % 5);
        m.codeX = r() % 4 ? kKeyF12 : int(0x50 + r() % 12);
        constexpr int kQualifiers[] = {0, 4, 1, 0x20, 5, 0x24, 8, 0x200};
        m.qualifier = kQualifiers[r() % 3 ? r() % 2 : r() % std::size(kQualifiers)];
        const ui::Message sent = m;
        theirs[0] = theirs[1] = 0;
        arguments = h.arguments;
        const int result = h.arguments == 1 ? reinterpret_cast<int(__stdcall*)(void*, void*)>(Dll() + h.rva)(hook, &m)
                                            : reinterpret_cast<int(__stdcall*)(void*, void*, void*)>(Dll() + h.rva)(hook, hero.data(), &m);
        Host host;
        ui::screens::SodSpOptionsKey(host, sent, ui::kMsgKeyUp);
        opened += host.opened[0] + host.opened[1];
        if ((theirs[0] != host.opened[0] || theirs[1] != host.opened[1] || result != kOriginal) && ++bad)
            test::Fail(__FILE__, __LINE__, std::string(h.name) + " message " + std::to_string(sent.id) + " key " +
                                               std::to_string(sent.codeX) + " qualifier " + std::to_string(sent.qualifier) + ": options " +
                                               std::to_string(theirs[0]) + "/" + std::to_string(host.opened[0]) + ", colours " +
                                               std::to_string(theirs[1]) + "/" + std::to_string(host.opened[1]));
    }
    // The game type window's button of the multiplayer game.
    constexpr uint32_t kMultiplayerRva = 0x15180;
    const Texts texts;
    arguments = 1;
    for (int id = 0x60; id < 0x70; ++id)
        for (int code : {ui::kEvSelect, ui::kEvDeselect}) {
            ui::Message m;
            m.id = ui::kMsgWidget, m.codeX = code, m.codeY = id;
            message = 0;
            const int result = reinterpret_cast<int(__stdcall*)(void*, void*)>(Dll() + kMultiplayerRva)(hook, &m);
            const bool ours = code == ui::kEvDeselect && id == ui::menu::GameTypeWindow::kMultiplayer;
            CHECK_EQ(message, int(ours));
            CHECK_EQ(result, ours ? int(ui::kConsume) : kOriginal);
            if (message) CHECK(text == h3::content::CoreGameText("sodsp.multiplayerOff"));
        }
    Mem<uint32_t>(0x698b70) = heroWas, DllAt<int32_t>(kQuickLoad) = quickLoadWas;
    std::printf("HdSodSp_OptionKeys: %d messages, %d windows opened, %d differ\n", n, opened, bad);
    CHECK_EQ(bad, 0);
    CHECK(opened > n / 5);
}
