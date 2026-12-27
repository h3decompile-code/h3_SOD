// Block C6: HD's extensions of the game's windows (re/notes/hd_mod.md "Block C6"), each against HD_SOD.dll's code.
//   HdWin_Widgets        the hooks of the constructors: the hero screen (0x01033c70), the level-up window (0x01038710),
//                        the artifact merchants (0x010356e0), the battle's options (0x01020870), both meeting windows
//                        (0x01029b90, 0x01023480): every widget of HD's window against ours.
//   HdWin_Popups         the backpack's window (0x01034120) and the artifacts of a slot (0x01010ea0): their widgets.
//   HdWin_HeroScripts    the hero screen's handler (0x01012140) over random heroes, HD's own popups run with it.
//   HdWin_MeetingScripts the meeting's main (0x01030860) with its redraw, its arrows and the last stack (0x01012bd0).
//   HdWin_MeetingMarks   the army's marks (0x0101eda0) and the arrows' owner (0x010302a0).
//   HdWin_Merchant       the merchants' handler (0x01035d50), update (0x01035a20), destructor (0x01036430) and the
//                        backpack closed first (0x010356b0).
//   HdWin_LevelUp        the handler (0x010387c0) with a scripted clock.
//   HdWin_CombatOptions  the options' handler (0x01020d10) and the battle's L (0x01021590).
//   HdWin_Dwellings      the kingdom overview's dwellings (0x01038df0).
//   HdWin_Specialty      the four numbers of the hero screen's specialty lines.
// HD's window is a mirror of our window without the option (the original's constructor stands there); the game
// functions HD calls are answered by our ports of them on the image's heroes; "the original" behind HD's hooks is our
// port of the original handler, run on the image's state.
#include "difftest/hd_options.h"
#include "difftest/hd_town_stand.h"
#undef DialogBox

#include <deque>
#include <functional>
#include <memory>
#include <set>

#include "h3/adv/ai_artifact.h"
#include "h3/content/text.h"
#include "h3/game/hero_level.h"
#include "h3/res/overlay.h"
#include "h3/ui/combat/combat_manager.h"
#include "h3/ui/combat/combat_options.h"
#include "h3/ui/hd_box.h"
#include "h3/ui/hd_pictures.h"
#include "h3/ui/hd_spell_scroll.h"
#include "h3/ui/layout.h"
#include "h3/ui/screens/hd_backpack.h"
#include "h3/ui/screens/hero_meeting.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/level_up.h"
#include "h3/ui/screens/market_window.h"
#include "h3/ui/screens/overview.h"
#include "h3/ui/screens/spellbook.h"

namespace h3::ui::screens {
struct HdWinTestAccess {
    static void BackpackClick(SwapManager& m, int side, int index, bool right) { m.HandleBackpackClick(side, index, right); }
    static bool SwapMons(SwapManager& m) { return m.HdSwapMons(); }
    static int Original(SellArtifactWindow& w, Message& msg) { return w.WindowHandlerOriginal(msg); }
    static void UpdateOriginal(SellArtifactWindow& w, bool update) { w.UpdateOriginal(update); }
    static bool Fifth(const SellArtifactWindow& w) { return w.fifthChosen_; }
    static game::HeroArtifact Kept(const SellArtifactWindow& w) { return w.kept_; }
};
}  // namespace h3::ui::screens

namespace {
using WinAccess = sc::HdWinTestAccess;
using h3::game::HeroArtifact;
using h3::game::HeroState;

constexpr uint32_t kHeroCtorRva = 0x33c70, kHeroHandlerRva = 0x12140, kLevelCtorRva = 0x38710, kLevelHandlerRva = 0x387c0,
                   kMerchantCompactRva = 0x356b0, kMerchantCtorRva = 0x356e0, kMerchantUpdateRva = 0x35a20,
                   kMerchantHandlerRva = 0x35d50, kMerchantWheelRva = 0x35ce0, kMerchantDtorRva = 0x36430, kOptionsCtorRva = 0x20870,
                   kOptionsHandlerRva = 0x20d10, kBattleMainRva = 0x21590, kLowMeetingRva = 0x29b90, kTallMeetingRva = 0x23480,
                   kMeetingMainRva = 0x30860, kMarksRva = 0x1eda0, kArrowsRva = 0x302a0, kLastStackRva = 0x12bd0,
                   kBackpackRva = 0x34120, kSlotRva = 0x10ea0, kSlotShellRva = 0x11ad0, kDwellingRva = 0x38df0;
constexpr uint32_t kHeldRva = 0x4eb0, kHdNewWindowVt = 0x1149e0, kShadowRva = 0x5880, kSpellbookRva = 0x55f0,
                   kHdBoxRva = 0xcbd20, kJumpRva = 0x84c0;
constexpr uint32_t kWidthRva = 0x1167e0, kHeightRva = 0x116ae8, kScrollOnRva = 0x1167d8, kScrollDefRva = 0x116ac0,
                   kArtifactDefRva = 0x1167e4, kQuestPlaceRva = 0x116898, kFifthRva = 0x1168d0, kKeptRva = 0x1168c4, kCentreXRva = 0x116b28, kCentreYRva = 0x1168e0;
constexpr uint32_t kHeroPtr = 0x698b70, kHeroWindow = 0x698ac8, kDragged = 0x698ad8, kArmySlot = 0x697788, kHotseat = 0x698a40,
                   kArtifactsPtr = 0x660b68, kCombosPtr = 0x660b6c, kSpellsPtr = 0x687fa8, kAdvManager = 0x6992b8,
                   kSwapManager = 0x6a3d90, kRemote = 0x69959c, kSplitMode = 0x6a3d68;
constexpr int kShift = 1, kCtrl = 2, kAlt = 4;

uint32_t HdCode(uint32_t rva) {
    DWORD old = 0;
    VirtualProtect(HdSod() + rva, 16, PAGE_EXECUTE_READWRITE, &old);
    return U(HdSod() + rva);
}
std::string Text(uint32_t p) { return p ? std::string(reinterpret_cast<const char*>(uintptr_t(p))) : std::string(); }

// fn(args...) with the callee cleaning its arguments.
uint32_t RunStd(uint32_t rva, const std::vector<uint32_t>& args) {
    const uint32_t fn = U(HdSod() + rva);
    const uint32_t* a = args.data();
    const int n = int(args.size());
    uint32_t result = 0;
    __asm {
        push esi
        mov ecx, n
        mov esi, a
    next:
        dec ecx
        js done
        push dword ptr [esi + ecx * 4]
        jmp next
    done:
        call fn
        mov result, eax
        pop esi
    }
    return result;
}

// Dwords of the image or of HD's DLL put back at the end.
struct Restore {
    std::vector<std::pair<uint32_t*, uint32_t>> all;
    void Keep(uint32_t* p) { all.push_back({p, *p}); }
    ~Restore() {
        for (auto it = all.rbegin(); it != all.rend(); ++it) *it->first = it->second;
    }
};

// A widget of HD's: the object and what its constructor was given.
struct FakeWidget {
    std::array<uint32_t, 0x40> raw{};
    std::string kind, text, font;
    int id = 0, color = 0, justify = 0, frame = 0, key = 0, player = -1;
    int status = 6;
    bool enabled = true;
    int16_t* At() { return reinterpret_cast<int16_t*>(&raw[0x18 / 4]); }
};

// A click of the scripts in one of HD's popups.
struct Pick {
    enum Kind { kLeave, kLeft, kRight } kind = kLeave;
    int index = 0;
    bool operator==(const Pick& o) const { return kind == o.kind && index == o.index; }
};
std::deque<Pick> g_picks;
std::vector<std::string>* g_opened = nullptr;

// The held keys (Shift 1, Ctrl 2, Alt 4) and the mouse of our side.
struct KeysHost : uistand::UiStandHost {
    int keys = 0, x = 0, y = 0;
    bool VirtualKeyHeld(int key) override { return key >= 0x10 && key <= 0x12 && (keys >> (key - 0x10) & 1); }
    void (*idle)() = nullptr;  // a loop waits for its message
    void ProcessWindowsMessage() override {
        uistand::UiStandHost::ProcessWindowsMessage();
        if (idle) idle();
    }
    void MouseCoords(int& mx, int& my) override { mx = x, my = y; }
    uint32_t clock = 0;  // not 0: the time
    uint32_t Time() override { return clock ? clock : uistand::UiStandHost::Time(); }
    std::vector<std::array<int, 4>>* shown = nullptr;  // the rectangles brought to the screen
    void Blit(int left, int top, int right, int bottom) override {
        if (shown) shown->push_back({left, top, right - left, bottom - top});
        else uistand::UiStandHost::Blit(left, top, right, bottom);
    }
};

void PostClick(h3::ui::InputManager& input, int id, int x, int y) {
    Message m;
    m.id = id;
    m.codeX = m.mouseX = x, m.codeY = m.mouseY = y;
    input.Post(m);
}
std::string Rect(const char* name, int x, int y, int w, int h) {
    return std::string(name) + " " + std::to_string(x) + "," + std::to_string(y) + " " + std::to_string(w) + "x" + std::to_string(h);
}
// Our popups get the script's clicks with the mouse; every other window an Escape.
void WindowsPump() {
    OursOnly& o = *g_ours;
    if (o.st.input->head != o.st.input->tail) return;
    h3::ui::Window* tail = o.st.wm->tailWindow;
    if (dynamic_cast<sc::HdUnderSlotArtifacts*>(tail)) return PostClick(*o.st.input, h3::ui::kMsgMouseMove, 0, 0);  // any message
    auto* bag = dynamic_cast<sc::HdBackpackWindow*>(tail);
    auto* slot = dynamic_cast<sc::HdSlotArtifacts*>(tail);
    if (!bag && !slot) return;
    constexpr int kSeen = -77;  // (shadowRight is not used by these windows)
    if (tail->shadowRight != kSeen && g_opened) {
        const h3::ui::Widget* box = tail->widgets[1];
        g_opened->push_back(bag ? Rect("backpack", box->x, box->y, box->width, box->height)
                                : Rect("slot", slot->boxX, slot->boxY, slot->boxW, slot->boxH));
        tail->shadowRight = kSeen;
    }
    Pick p;
    if (!g_picks.empty()) p = g_picks.front(), g_picks.pop_front();
    int x = h3::ui::Layout().w - 1, y = h3::ui::Layout().h - 1;
    if (p.kind != Pick::kLeave) {
        h3::ui::Widget* w = tail->GetWidget(sc::HdBackpackWindow::kIcon0 + p.index);
        if (!w && bag && p.kind == Pick::kLeft) w = tail->GetWidget(sc::HdBackpackWindow::kCell0 + p.index);
        if (!w) p.kind = Pick::kLeave;
        else x = w->x + w->width / 2, y = w->y + w->height / 2;
    }
    PostClick(*o.st.input, p.kind == Pick::kRight ? h3::ui::kMsgRightDown : h3::ui::kMsgLeftDown, x, y);
}

// Our texts of HD's own lines in the language HD's have on the stand.
struct Speech {
    decltype(h3::content::Texts()) texts = h3::content::Texts();
    const std::string language = texts.Language(), gameLanguage = texts.GameLanguage();
    Speech() {
        char exe[MAX_PATH] = {};
        GetModuleFileNameA(nullptr, exe, MAX_PATH);  // <checkout>/build/<configuration>/tests/h3_hdstand.exe
        std::string folder = exe;
        for (int up = 0; up < 4; ++up) folder = folder.substr(0, folder.find_last_of("\\/"));
        texts.LoadFolder(h3::content::kCoreOwner, folder + "\\lang");
        texts.SetGameLanguage("ru"), texts.SetLanguage("ru");
    }
    ~Speech() { texts.SetLanguage(language), texts.SetGameLanguage(gameLanguage); }
};

void OtherWindows() {
    h3::ui::Window* tail = g_ours->st.wm->tailWindow;
    if (!dynamic_cast<sc::HdBackpackWindow*>(tail) && !dynamic_cast<sc::HdSlotArtifacts*>(tail) &&
        !dynamic_cast<sc::HdUnderSlotArtifacts*>(tail))
        EscapePump();
}

// The stand's host with the hero chosen by the meeting's "right hero" button.
struct SelectHost : scrstand::TestHost {
    explicit SelectHost(const scrstand::TestHost& h) : scrstand::TestHost(h) {}
    void SelectHero(int hero) override { calls.push_back("select " + std::to_string(hero)); }
};

// The stand of these tests: HD's windows' options on, our game, the image's tables and heroes, HD's widgets.
struct Stage {
    OursOnly& o;
    Speech russian;
    h3::mod::Options savedOptions = h3::mod::Current();
    h3::res::FileOverlay files;
    const h3::res::FileOverlay* savedOverlay;
    int w0 = h3::ui::Layout().w, h0 = h3::ui::Layout().h;
    hd::OriginalWith original{std::vector<uint32_t>{}};
    Restore restore;
    ImageCalls image;
    calltrap::Traps traps;
    std::vector<uint8_t> artifacts, spells, advManager;
    std::vector<uint32_t> combos;
    std::vector<const char*> general;
    std::map<uint32_t, const void*> pictures;  // the image's stand-in pictures: ours of the same name
    std::map<std::string, uint32_t> byName;
    std::vector<std::unique_ptr<std::array<uint32_t, 0x20>>> pictureObjects;
    std::vector<std::unique_ptr<FakeWidget>> made;
    std::vector<std::unique_ptr<std::vector<uint8_t>>> memory;
    std::map<uint32_t, std::vector<FakeWidget*>> lists;  // a window's widgets, in their order
    std::vector<void*> pictureVt, widgetVt, windowVt;
    alignas(4) std::array<uint32_t, 0x40> window{};  // HD's side of the window under test
    h3::ui::Window* ours = nullptr;                   // the port's window that stands behind it
    std::vector<std::string> events;                  // what HD opened, in order
    std::vector<std::array<int, 4>> shadows;
    std::function<void(uint32_t)> modal;  // instead of the scripts' clicks
    int held = 0, draws = 0, drawnWidgets = 0;
    std::string status;  // the last text HD put in a status line
    std::vector<std::pair<uint32_t*, std::vector<uint32_t>>> savedVt;
    KeysHost keys;
    SelectHost host;
    std::vector<uint8_t> combat = std::vector<uint8_t>(0x14000, uint8_t(0));

    explicit Stage(OursOnly& ours_) : o(ours_), savedOverlay(ours_.st.ctx.overlay), image(*ours_.port), host(ours_.host) {
        o.world.host = &host;
        auto& hd = h3::mod::Current().hd;
        hd.commonFiles = hd.heroScreen = hd.heroMeeting = hd.levelUpWindow = hd.artMerchant = hd.fixMerchantBackpack = true;
        hd.extCombatOptions = hd.kingdomDwellings = true;
        files.AddFolder(hd::HdDir() + "\\_HD3_Data\\Common");
        o.st.ctx.overlay = &files;
        o.st.ui.host = &keys, keys.pump = &OtherWindows, keys.idle = &WindowsPump, o.st.host.pump = &OtherWindows;
        g_opened = nullptr;
        for (uint32_t a : {kHeroPtr, kHeroWindow, kDragged, kDragged + 4, kArmySlot, kHotseat, kArtifactsPtr, kCombosPtr, kSpellsPtr,
                           kAdvManager, kSwapManager, kRemote, kSplitMode, kMkHero, 0x6aaaf8u, 0x6aab34u, 0x6aab18u, 0x6aab28u,
                           0x6aaae8u, 0x6aab14u, 0x6aaad8u, 0x6aab30u, 0x694df4u, 0x69779cu, 0x6989e8u, 0x6783c8u, 0x6783ccu, 0x699420u, 0x694fe0u, 0x699684u})
            restore.Keep(&At<uint32_t>(a));
        for (uint32_t rva : {kWidthRva, kHeightRva, kScrollOnRva, kScrollDefRva, kArtifactDefRva, kQuestPlaceRva, kFifthRva, kKeptRva,
                             kKeptRva + 4, 0x10bb2f8u, 0x10cba74u, 0x10cba78u, kCentreXRva, kCentreYRva})
            restore.Keep(&HdAt(rva));
        restore.Keep(reinterpret_cast<uint32_t*>(HdVar("HD.Option.ArmyMngMode")));
        At<uint32_t>(0x694df4) = 0;  // no click sample
        if (HdAt(kTierTableRva) == 0) reinterpret_cast<void(__cdecl*)()>(HdSod() + kBuildTiersRva)();
        Size(800, 600);
        Tables();
        Objects();
        Constructors();
        Heroes();
        Popups();
    }
    ~Stage() {
        for (auto& [vt, words] : savedVt) std::copy(words.begin(), words.end(), vt);
        g_base = nullptr, g_opened = nullptr;
        o.world.host = &o.host, o.st.ui.hd = nullptr, large.reset(), Surface(800, 600);
        o.st.ui.host = &o.st.host, o.st.host.pump = &EscapePump;
        o.st.ctx.overlay = savedOverlay;
        h3::mod::Current() = savedOptions;
        h3::ui::SetLayout(w0, h0);
    }
    // Our window manager's surface at the size (the stand's is 800x600; drawing past it writes past its end).
    std::vector<uint16_t> pixels;
    void Surface(int w, int h) {
        // Nothing may be written past the screen's edges.
        const bool own = w > 800 || h > 600 || h3::ui::Layout().hd;
        if (own) pixels.assign(size_t(w) * size_t(h + 2 * kGuardRows), kGuard);
        surfaceW = own ? w : 0;
        o.st.wm->screen->Reference(w, h, w * 2, own ? pixels.data() + size_t(w) * kGuardRows : o.st.myScreen.data());
    }
    static constexpr int kGuardRows = 40;
    static constexpr uint16_t kGuard = 0x5a5a;
    int surfaceW = 0;
    bool Spilled() const {
        const auto dirty = [](uint16_t p) { return p != kGuard; };
        const std::ptrdiff_t n = std::ptrdiff_t(surfaceW) * kGuardRows;
        return n && (std::any_of(pixels.begin(), pixels.begin() + n, dirty) || std::any_of(pixels.end() - n, pixels.end(), dirty));
    }
    // Our side draws on a larger surface with HD's pictures only.
    std::unique_ptr<h3::ui::HdPictures> large;
    // The heroes' meeting: the tall window with UI.HiRezCore on a screen of 664 lines or more, else the lower one.
    enum Screen { kPlain, kLarge, kHd800, kScreens };
    void Drawn(Screen s) {
        SetScreen(s);
        if (s != kPlain && !large) large = h3::ui::HdPictures::Make(o.st.ctx, h3::ui::Layout());
        h3::ui::SetHdLayout(s != kPlain);
        o.st.ui.hd = s != kPlain ? large.get() : nullptr;
        Surface(s == kLarge ? 1024 : 800, s == kLarge ? 768 : 600);
    }
    void SetScreen(Screen s) {
        Size(s == kLarge ? 1024 : 800, s == kLarge ? 768 : 600);
        h3::ui::SetHdLayout(s != kPlain);
    }
    void Size(int w, int h) {
        HdAt(kWidthRva) = uint32_t(w), HdAt(kHeightRva) = uint32_t(h);
        h3::ui::SetLayout(w, h);
        HdAt(kCentreXRva) = uint32_t((w - 800) / 2), HdAt(kCentreYRva) = uint32_t((h - 600) / 2);
    }
    void Scrolls(bool on) {
        h3::mod::Current().hd.spellScroll = on;
        HdAt(kScrollOnRva) = on;
        HdAt(kArtifactDefRva) = Picture("artifact.def", true);
        HdAt(kScrollDefRva) = Picture("def.SpScrArt", true);
    }
    void Hold(int k) { held = keys.keys = k; }

    void Tables() {
        const auto& arts = *o.port->heroTables.artifacts;
        artifacts.assign((arts.size() + 4) * 0x20, 0);
        for (size_t i = 0; i < arts.size(); ++i) {
            const uint32_t row[8] = {U(arts[i].name.c_str()), uint32_t(arts[i].cost), uint32_t(arts[i].position), uint32_t(arts[i].artClass),
                                     U(arts[i].description.c_str()), uint32_t(arts[i].comboIndex), uint32_t(arts[i].partOfCombo),
                                     uint32_t(arts[i].disabled | arts[i].grantsSpells << 8)};
            std::memcpy(&artifacts[i * 0x20], row, sizeof row);
        }
        At<uint32_t>(kArtifactsPtr) = U(artifacts.data());
        for (int c = 0; c < h3::game::kCombinationArtifactCount; ++c) {
            const auto& combo = o.port->heroTables.combinations[c];
            combos.push_back(uint32_t(combo.id));
            combos.insert(combos.end(), std::begin(combo.parts), std::end(combo.parts));
        }
        At<uint32_t>(kCombosPtr) = U(combos.data());
        const auto& sp = o.port->db.spells;
        spells.assign((sp.size() + 1) * 0x88, 0);
        for (size_t i = 0; i < sp.size(); ++i) {
            const uint32_t name = U(sp[i].name.c_str());
            std::memcpy(&spells[i * 0x88 + 0x10], &name, 4);
            std::memcpy(&spells[i * 0x88 + 0x18], &sp[i].level, 4);
        }
        At<uint32_t>(kSpellsPtr) = U(spells.data());
        for (size_t i = 0; i < size_t(h3::game::kCreatureCount); ++i) {
            const uint32_t single = U(o.port->db.creatures[i].nameSingular.c_str());
            std::memcpy(&image.creatures[i * kCreatureSize + 0x14], &single, 4);
        }
        for (int i = 0; i < 780; ++i) general.push_back(sc::TextLine(o.port->db.texts, h3::game::TextFileId::General, i));
        *reinterpret_cast<uint32_t*>(&image.text[0x20]) = U(general.data());
        *reinterpret_cast<uint32_t*>(&image.text[0x24]) = U(general.data() + general.size());
        advManager.assign(0x400, 0);
        At<uint32_t>(kAdvManager) = U(advManager.data());
    }

    uint32_t Picture(const std::string& name, bool def) {
        std::string k = name;
        for (char& ch : k) ch = char(std::tolower(uint8_t(ch)));
        uint32_t& at = byName[k];
        if (at) return at;
        pictureObjects.push_back(std::make_unique<std::array<uint32_t, 0x20>>());
        auto& p = *pictureObjects.back();
        if (pictureVt.empty()) pictureVt.assign(16, traps.Thunk(0, Conv::Callee, [](const Call&) { return 0u; }));
        p[0] = U(pictureVt.data());
        at = U(p.data());
        if (def) {
            const h3::res::Def* s = k == "def.spscrart" ? h3::ui::HdSpellScrollArt(o.st.ui) : o.st.ui.GetSprite(name.c_str());
            pictures[at] = s;
            if (s) p[0x30 / 4] = s->width, p[0x34 / 4] = s->height;
        } else {
            const h3::res::Pcx8Resource* b = o.st.ui.GetBitmap816(name.c_str());
            pictures[at] = b;
            if (b) p[0x24 / 4] = uint32_t(b->pcx.width), p[0x28 / 4] = uint32_t(b->pcx.height);
        }
        return at;
    }
    FakeWidget& Of(uint32_t p) {
        for (auto it = made.rbegin(); it != made.rend(); ++it)
            if (U((*it)->raw.data()) == p) return **it;
        test::Fail(__FILE__, __LINE__, "a widget HD did not make");
        static FakeWidget none;
        return none;
    }
    FakeWidget& New() {
        made.push_back(std::make_unique<FakeWidget>());
        made.back()->raw[0] = U(widgetVt.data());
        return *made.back();
    }
    std::vector<FakeWidget*>& List() { return lists[U(window.data())]; }
    FakeWidget* Find(uint32_t win, int id) {
        for (FakeWidget* f : lists[win])
            if (f->id == id) return f;
        return nullptr;
    }

    // The window HD's hook is given: the port's widgets as the image's objects.
    void Mirror(h3::ui::Window& w) {
        made.clear(), lists.clear(), memory.clear();
        ours = &w;
        window.fill(0);
        window[0] = U(windowVt.data());
        window[0x10 / 4] = w.type;
        const int place[4] = {w.x, w.y, w.width, w.height};
        std::memcpy(&window[0x18 / 4], place, sizeof place);
        for (const h3::ui::Widget* wd : w.widgets) {
            FakeWidget& f = New();
            Describe(f, wd, nullptr);
            f.raw[1] = U(window.data());
            f.raw[4] = uint32_t(f.id);
            List().push_back(&f);
        }
    }
    // A widget of ours in the terms of HD's constructors. like: the HD's it is compared with (its font's name).
    void Describe(FakeWidget& f, const h3::ui::Widget* w, const FakeWidget* like) {
        namespace ui = h3::ui;
        const int16_t place[4] = {w->x, w->y, w->width, w->height};
        std::memcpy(f.At(), place, sizeof place);
        f.id = w->id;
        f.enabled = (w->status & ui::kStDisabled) == 0;
        f.status = w->status & 6;
        const auto font = [&](const h3::res::Font* x) {
            if (like) return !like->font.empty() && x == o.st.ui.GetFont(like->font.c_str()) ? like->font : std::string("another");
            for (const char* n : {"smalfont.fnt", "bigfont.fnt", "medfont.fnt", "tiny.fnt"})
                if (x == o.st.ui.GetFont(n)) return std::string(n);
            return std::string("another");
        };
        const auto keep = [&](const void* p) {
            for (auto& [at, mine] : pictures)
                if (mine == p) return void(f.raw[0x30 / 4] = at);
            if (!p) return;
            pictureObjects.push_back(std::make_unique<std::array<uint32_t, 0x20>>());
            (*pictureObjects.back())[0] = U(pictureVt.data());
            f.raw[0x30 / 4] = U(pictureObjects.back()->data());
            pictures[f.raw[0x30 / 4]] = p;
        };
        if (auto* e = dynamic_cast<const ui::TextEntry*>(w)) {
            f.kind = "field", f.text = e->text, f.color = e->color, f.justify = int(e->justify), f.font = font(e->font);
        } else if (auto* b = dynamic_cast<const ui::BitmapBackedTextWidget*>(w)) {
            f.kind = "status", f.text = b->text, f.color = b->color, f.justify = int(b->justify), f.font = font(b->font);
            keep(b->image);
        } else if (auto* x = dynamic_cast<const ui::TextWidget*>(w)) {
            f.kind = "text", f.text = x->text, f.color = x->color, f.justify = int(x->justify), f.font = font(x->font);
        } else if (auto* i = dynamic_cast<const ui::IconWidget*>(w)) {
            f.kind = "icon", f.raw[0x34 / 4] = uint32_t(i->frame), keep(i->Shown());
        } else if (auto* u = dynamic_cast<const ui::Button*>(w)) {
            f.kind = "button", f.key = u->hotKeys.empty() ? 0 : u->hotKeys[0], keep(u->icon);
            f.raw[0x34 / 4] = uint32_t(u->normalFrame), f.raw[0x38 / 4] = uint32_t(u->selectedFrame);
        } else if (dynamic_cast<const ui::HdBox*>(w)) {
            f.kind = "box";
        } else if (auto* p = dynamic_cast<const ui::BitmapBorder*>(w)) {
            f.kind = "picture", keep(p->image);
        } else {
            f.kind = "border";
        }
    }
    std::string Line(FakeWidget& f, bool texts) {
        std::string s = f.kind + " " + std::to_string(f.id);
        for (int k = 0; k < 4; ++k) s += " " + std::to_string(f.At()[k]);
        if (f.kind == "text" || f.kind == "field" || f.kind == "status")
            s += (texts ? " '" + f.text + "' " : " ") + f.font + " " + std::to_string(f.color) + " " + std::to_string(f.justify);
        if (f.kind == "button") s += " key " + std::to_string(f.key);
        if (f.kind == "button") s += " frames " + std::to_string(f.raw[0x34 / 4]) + " " + std::to_string(f.raw[0x38 / 4]);
        if (f.kind == "icon") s += " frame " + std::to_string(int32_t(f.raw[0x34 / 4]));
        const void* p = f.raw[0x30 / 4] ? pictures[f.raw[0x30 / 4]] : nullptr;
        if (f.id == 0 && f.kind == "picture") p = nullptr;  // the window's own copy in the player's colours
        char b[32];
        std::snprintf(b, sizeof b, " %p", p);
        return s + (p ? b : "") + (f.enabled ? "" : " disabled") + " status " + std::to_string(f.status);
    }
    // HD's list against our window's; how many widgets differ is in the text.
    std::string Compare(const std::vector<FakeWidget*>& hd, h3::ui::Window& w, bool texts) {
        std::string d;
        if (hd.size() != w.widgets.size()) d += " widgets " + std::to_string(w.widgets.size()) + " HD " + std::to_string(hd.size());
        int shown = 0;
        for (size_t k = 0; k < hd.size() && k < w.widgets.size() && shown < 4; ++k) {
            FakeWidget mine;
            Describe(mine, w.widgets[k], hd[k]);
            const std::string want = Line(*hd[k], texts), got = Line(mine, texts);
            if (want != got) d += "\n    widget " + std::to_string(k) + ": HD " + want + "\n      ours " + got, ++shown;
        }
        return d;
    }

    void Apply(FakeWidget& f, int command, uint32_t extra) {
        if (command == 5) f.status |= int(extra) & 6;
        if (command == 6) f.status &= ~(int(extra) & 6);
        if (command == 4) f.raw[0x34 / 4] = extra;
        if (command == 3) f.text = Text(extra);
    }
    void Broadcast(uint32_t win, int id, int command, int widget, uint32_t extra) {
        if (id != 0x200) return;
        if (command == 3 && win == U(window.data())) {
            status = Text(extra);
            if (ours)
                if (auto* t = dynamic_cast<h3::ui::TextWidget*>(ours->GetWidget(widget))) t->SetText(status.c_str());
        }
        for (FakeWidget* f : lists[win])
            if (f->id == widget) Apply(*f, command, extra);
    }

    void Objects() {
        pictureVt.assign(16, traps.Thunk(0, Conv::Callee, [](const Call&) { return 0u; }));
        widgetVt.assign(32, traps.Thunk(0, Conv::Callee, [](const Call&) { return 0u; }));
        widgetVt[0x10 / 4] = traps.Thunk(0, Conv::Callee, [this](const Call&) { return ++drawnWidgets, 0u; });
        widgetVt[0x24 / 4] = traps.Thunk(1, Conv::Callee, [this](const Call& c) { return Of(c.ecx).enabled = (c.A(0) & 0xff) != 0, 0u; });
        widgetVt[0x34 / 4] = traps.Thunk(1, Conv::Callee, [this](const Call& c) { return Of(c.ecx).text = Text(c.A(0)), 0u; });
        windowVt.assign(32, traps.Thunk(0, Conv::Callee, [](const Call&) { return 0u; }));
        windowVt[0x14 / 4] = traps.Thunk(3, Conv::Callee, [this](const Call&) { return ++draws, 0u; });
        // exitDialog: the port's, on the message.
        windowVt[0x38 / 4] = traps.Thunk(1, Conv::Callee, [this](const Call& c) {
            if (auto* p = dynamic_cast<sc::AdvPopup*>(ours)) return uint32_t(OnMessage(c.A(0), [p](Message& m) { return p->ExitDialog(m); }));
            return 2u;
        });
        // operator new: a widget's sizes, HD's window (0x9c), a string's buffer.
        traps.Add(0x617492, 0, Conv::Cdecl, [this](const Call& c) {
            static const std::set<uint32_t> kWidgetSizes = {0x34, 0x48, 0x50, 0x54, 0x68, 0x70, 0x74};
            if (kWidgetSizes.count(c.A(0))) return U(New().raw.data());
            memory.push_back(std::make_unique<std::vector<uint8_t>>(std::max<size_t>(c.A(0), 0x100) + 16, uint8_t(0)));
            return U(memory.back()->data());
        });
        traps.Add(0x5ff5b0, 1, Conv::Callee, [this](const Call& c) {
            FakeWidget* f = Find(c.ecx, c.I(0));
            return f ? U(f->raw.data()) : 0u;
        });
        traps.Add(0x5ff970, 2, Conv::Callee, [this](const Call& c) {
            return uint32_t(c.ecx == U(window.data()) && ours ? ours->FindWidget(c.I(0), c.I(1)) : -1);
        });
        traps.Add(0x5ff3a0, 1, Conv::Callee, [this](const Call& c) {
            const int32_t* m = reinterpret_cast<const int32_t*>(uintptr_t(c.A(0)));
            return Broadcast(c.ecx, m[0], m[1], m[2], uint32_t(m[6])), 1u;
        });
        traps.Add(0x5ff400, 4, Conv::Callee, [this](const Call& c) { return Broadcast(c.ecx, c.I(0), c.I(1), c.I(2), c.A(3)), 1u; });
        traps.Add(0x5fed80, 2, Conv::Callee, [this](const Call& c) { return Apply(Of(c.ecx), c.I(0), c.A(1)), 0u; });
        traps.Add(0x55aa10, 0, Conv::Callee, [this](const Call& c) { return Picture(Text(c.ecx), false); });
        traps.Add(0x55c9c0, 0, Conv::Callee, [this](const Call& c) { return Picture(Text(c.ecx), true); });
        traps.Add(HdCode(kHeldRva), 1, Conv::Callee, [this](const Call& c) { return uint32_t(held >> (c.I(0) - 0x10) & 1); });
        traps.Add(0x4f6c00, 10, Conv::Callee, [this](const Call& c) {
            sc::NormalDialogArgs a;
            a.text = Text(c.ecx), a.type = int(c.edx);
            a.x = c.I(0), a.y = c.I(1), a.res1 = c.I(2), a.extra1 = c.I(3), a.res2 = c.I(4), a.extra2 = c.I(5);
            a.special = c.I(6), a.timeout = c.I(7), a.res3 = c.I(8), a.extra3 = c.I(9);
            *reinterpret_cast<int32_t*>(&image.wm[0x38]) = host.NormalDialog(a);
            return 0u;
        });
    }

    FakeWidget& Base(const Call& c, const char* kind, int idAt) {
        FakeWidget& f = Of(c.ecx);
        f.kind = kind;
        f.id = int16_t(c.I(idAt));
        f.raw[4] = uint32_t(f.id);
        for (int k = 0; k < 4; ++k) f.At()[k] = int16_t(c.I(k));
        return f;
    }
    void Constructors() {
        traps.Add(0x41afa0, 5, Conv::Callee, [this](const Call& c) {
            uint32_t* w = reinterpret_cast<uint32_t*>(uintptr_t(c.ecx));
            for (int k = 0; k < 4; ++k) w[0x18 / 4 + k] = c.A(k);
            w[0x10 / 4] = c.A(4);
            return c.ecx;
        });
        traps.Add(0x5fefb0, 5, Conv::Callee, [this](const Call& c) {
            uint32_t* w = reinterpret_cast<uint32_t*>(uintptr_t(c.ecx));
            for (int k = 0; k < 4; ++k) w[0x18 / 4 + k] = c.A(k);
            w[0x10 / 4] = c.A(4);
            w[0] = U(windowVt.data());
            return c.ecx;
        });
        traps.Add(0x5bc6a0, 11, Conv::Callee, [this](const Call& c) {
            FakeWidget& f = Base(c, "text", 7);
            f.text = Text(c.A(4)), f.font = Text(c.A(5)), f.color = c.I(6), f.justify = c.I(8);
            return c.ecx;
        });
        traps.Add(0x5bcb70, 11, Conv::Callee, [this](const Call& c) {
            FakeWidget& f = Base(c, "status", 8);
            f.text = Text(c.A(4)), f.font = Text(c.A(5)), f.color = c.I(7), f.justify = c.I(9);
            f.raw[0x30 / 4] = Picture(Text(c.A(6)), false);
            return c.ecx;
        });
        traps.Add(0x5bacd0, 17, Conv::Callee, [this](const Call& c) {
            FakeWidget& f = Base(c, "field", 11);
            f.text = Text(c.A(5)), f.font = Text(c.A(6)), f.color = c.I(7), f.justify = c.I(8);
            return c.ecx;
        });
        traps.Add(0x44ffa0, 7, Conv::Callee, [this](const Call& c) {
            FakeWidget& f = Base(c, "picture", 4);
            f.raw[0x30 / 4] = c.A(5) ? Picture(Text(c.A(5)), false) : 0;
            return c.ecx;
        });
        traps.Add(0x44fbe0, 6, Conv::Callee, [this](const Call& c) { return Base(c, "border", 4), c.ecx; });
        traps.Add(0x4ea800, 11, Conv::Callee, [this](const Call& c) {
            FakeWidget& f = Base(c, "icon", 4);
            f.raw[0x34 / 4] = c.A(6);
            f.raw[0x30 / 4] = Picture(Text(c.A(5)), true);
            return c.ecx;
        });
        traps.Add(0x455bd0, 11, Conv::Callee, [this](const Call& c) {
            FakeWidget& f = Base(c, "button", 4);
            f.key = c.I(9);
            f.raw[0x30 / 4] = Picture(Text(c.A(5)), true);
            f.raw[0x34 / 4] = c.A(6), f.raw[0x38 / 4] = c.A(7);
            return c.ecx;
        });
        traps.Add(HdCode(kHdBoxRva), 7, Conv::Callee, [this](const Call& c) {
            FakeWidget& f = New();
            f.kind = "box", f.player = c.I(6);
            for (int k = 0; k < 4; ++k) f.At()[k] = int16_t(c.I(k));
            return U(f.raw.data());
        });
        traps.Add(0x5fe2d0, 3, Conv::Callee, [](const Call&) { return 0u; });
        traps.Add(0x5ff270, 2, Conv::Callee, [this](const Call& c) {
            FakeWidget& f = Of(c.A(0));
            f.raw[1] = c.ecx;
            return lists[c.ecx].push_back(&f), 0u;
        });
        traps.Add(0x4501d0, 1, Conv::Callee, [this](const Call& c) { return Of(c.ecx).player = c.I(0), 0u; });
    }

    // The hero functions HD calls, by our ports of them on the image's records.
    template <class F>
    uint32_t OnHero(uint32_t at, F f) {
        uint8_t* e = reinterpret_cast<uint8_t*>(uintptr_t(at));
        HeroState h = herotest::ReadHero(e);
        const uint32_t r = uint32_t(f(h));
        herotest::WriteHero(e, h);
        return r;
    }
    static HeroArtifact ArtifactAt(uint32_t p) {
        const int32_t* v = reinterpret_cast<const int32_t*>(uintptr_t(p));
        return {v[0], v[1]};
    }
    void Heroes() {
        const h3::game::HeroTables& t = o.port->heroTables;
        traps.Add(0x4e27c0, 2, Conv::Callee, [this, &t](const Call& c) {
            return OnHero(c.ecx, [&](HeroState& h) { return h3::game::CanPlaceArtifact(h, c.I(0), c.I(1), t, o.world.HeroWorld()); });
        });
        traps.Add(0x4e2c70, 2, Conv::Callee, [this, &t](const Call& c) {
            const HeroArtifact a = ArtifactAt(c.A(0));
            return OnHero(c.ecx, [&](HeroState& h) { return h3::game::EquipArtifact(h, a, c.I(1), t, o.world.HeroWorld()); });
        });
        traps.Add(0x4e2fc0, 1, Conv::Callee, [this](const Call& c) {
            return OnHero(c.ecx, [&](HeroState& h) { return h3::game::RemoveBackpackArtifact(h, int16_t(c.I(0))), 0; });
        });
        traps.Add(0x4e3200, 2, Conv::Callee, [this](const Call& c) {
            const HeroArtifact a = ArtifactAt(c.A(0));
            return OnHero(c.ecx, [&](HeroState& h) { return sc::PutInBackpack(h, a, c.I(1)); });
        });
        traps.Add(0x4e2e40, 1, Conv::Callee, [this, &t](const Call& c) {
            return OnHero(c.ecx, [&](HeroState& h) { return h3::game::RemoveArtifact(h, c.I(0), t); });
        });
        traps.Add(0x4e2ab0, 2, Conv::Callee, [this, &t](const Call& c) {
            return OnHero(c.ecx, [&](HeroState& h) {
                return h3::adv::CanReplaceArtifactInSlot(h, c.I(0), c.I(1), t, o.world.HeroWorld()).value_or(false);
            });
        });
        for (uint32_t redraw : {0x4db440u, 0x4db460u, 0x4e1940u, 0x4d9a60u, 0x5aff80u, 0x5b1200u})
            traps.Add(redraw, 0, Conv::Callee, [](const Call&) { return 0u; });
        for (uint32_t redraw : {0x4db200u, 0x5af4e0u}) traps.Add(redraw, 1, Conv::Callee, [](const Call&) { return 0u; });
        traps.Add(0x50cea0, 2, Conv::Callee, [this](const Call& c) { return pointer = {c.I(0), c.I(1)}, 0u; });
        traps.Add(0x41b120, 1, Conv::Callee, [](const Call&) { return 0u; });
        traps.Add(0x50d700, 2, Conv::Callee, [this](const Call& c) {
            *reinterpret_cast<int32_t*>(uintptr_t(c.A(0))) = keys.x, *reinterpret_cast<int32_t*>(uintptr_t(c.A(1))) = keys.y;
            return 0u;
        });
        for (uint32_t redraw : {0x4eccd0u, 0x5ae900u}) traps.Add(redraw, 0, Conv::Callee, [](const Call&) { return 0u; });
        for (uint32_t scroll : {0x4086d0u, 0x418d30u}) traps.Add(scroll, 3, Conv::Callee, [this](const Call&) { return U(advManager.data() + 0x3f0); });
        traps.Add(0x419400, 1, Conv::Callee, [](const Call&) { return 0u; });
        traps.Add(0x4d7840, 2, Conv::Callee, [](const Call&) { return 0u; });
        traps.Add(0x44a990, 0, Conv::Callee, [](const Call& c) {
            const int32_t* types = reinterpret_cast<const int32_t*>(uintptr_t(c.ecx));
            return uint32_t(std::count_if(types, types + 7, [](int32_t t) { return t != -1; }));
        });
        // heroView; the spellbook of HD's own function: the port's of the hero.
        traps.Add(0x4e1a70, 2, Conv::Callee, [this](const Call& c) { return uint32_t(host.HeroView(int(c.ecx), int(c.edx), c.I(0), (c.A(1) & 0xff) != 0)); });
        traps.Add(HdCode(kSpellbookRva), 3, Conv::Callee, [this](const Call& c) {
            const HeroState h = herotest::ReadHero(reinterpret_cast<uint8_t*>(uintptr_t(c.ecx)));
            o.game.heroes[size_t(h.id)] = h;
            sc::RunSpellbook(o.world, h.id, c.I(2));
            return 0u;
        });
        traps.Add(0x4e5210, 0, Conv::Callee, [this](const Call&) { return uint32_t(host.magicTerrain); });
    }
    std::pair<int, int> pointer;

    // HD's popups run with their own handlers and the script's clicks.
    void Popups() {
        uint32_t* vt = reinterpret_cast<uint32_t*>(HdSod() + kHdNewWindowVt);
        DWORD old = 0;
        VirtualProtect(vt, 0x40, PAGE_READWRITE, &old);
        savedVt.push_back({vt, std::vector<uint32_t>(vt, vt + 0x10)});
        vt[0] = U(traps.Thunk(1, Conv::Callee, [](const Call&) { return 0u; }));
        vt[0x14 / 4] = U(traps.Thunk(3, Conv::Callee, [this](const Call&) { return ++draws, 0u; }));
        vt[0x18 / 4] = U(traps.Thunk(1, Conv::Callee, [this](const Call& c) { return Modal(c.ecx), 0u; }));
        vt[0x38 / 4] = U(traps.Thunk(1, Conv::Callee, [](const Call& c) {
            int32_t* m = reinterpret_cast<int32_t*>(uintptr_t(c.A(0)));
            return m[0] = 0x200, m[1] = m[2] = 10, 2u;
        }));
        traps.Add(HdCode(kShadowRva), 4, Conv::Callee, [this](const Call& c) {
            return shadows.push_back({c.I(0), c.I(1), c.I(2), c.I(3)}), 0u;
        });
    }
    void Modal(uint32_t at) {
        const uint32_t* w = reinterpret_cast<const uint32_t*>(uintptr_t(at));
        const uint32_t handler = w[0x1c];
        const auto run = reinterpret_cast<int32_t(__stdcall*)(uint32_t, int32_t*)>(uintptr_t(handler));
        if (handler == U(HdSod() + kSlotShellRva)) {  // the window under the slot's: it opens that one
            int32_t msg[8] = {4, 0, 0, 0, 0, 0, 0, 0};
            run(at, msg);
            return;
        }
        if (modal) return modal(at);
        const std::vector<FakeWidget*>& list = lists[at];
        int16_t* box = list.size() > 1 ? list[1]->At() : nullptr;
        const bool bag = Find(at, sc::HdBackpackWindow::kCell0) != nullptr;
        if (box) events.push_back(Rect(bag ? "backpack" : "slot", box[0], box[1], box[2], box[3]));
        for (int turn = 0; turn < 40; ++turn) {
            Pick p;
            if (!g_picks.empty()) p = g_picks.front(), g_picks.pop_front();
            int32_t msg[8] = {0x200, 12, 0, 0, 0, 0, 0, 0};
            const bool icon = Find(at, sc::HdBackpackWindow::kIcon0 + p.index) != nullptr;
            if (p.kind == Pick::kLeft && (icon || bag)) msg[2] = (icon ? 2000 : 1000) + p.index;
            if (p.kind == Pick::kRight && icon) msg[1] = 14, msg[2] = 2000 + p.index, msg[3] = 0x200;
            run(at, msg);
            if (msg[1] == 10) return;
        }
        test::Fail(__FILE__, __LINE__, "HD's popup does not close");
    }

    // The image's message in our form for the port behind HD, and back.
    template <class F>
    int OnMessage(uint32_t at, F f) {
        int32_t* v = reinterpret_cast<int32_t*>(uintptr_t(at));
        Message m;
        m.id = v[0], m.codeX = v[1], m.codeY = v[2], m.qualifier = v[3], m.mouseX = v[4], m.mouseY = v[5], m.extra = v[6];
        m.window = ours;
        const int r = f(m);
        v[0] = m.id, v[1] = m.codeX, v[2] = m.codeY, v[3] = m.qualifier, v[4] = m.mouseX, v[5] = m.mouseY;
        return r;
    }
};

void Locals(OursOnly& o, int local, int current) {
    o.world.localPlayer = o.world.watchPlayer = o.world.netLocalPlayer = local;
    o.world.currentPlayer = current;
    o.world.refused = o.world.crashed = false;
}

std::string HeroText(const HeroState& h) {
    std::string s = "worn";
    for (const HeroArtifact& a : h.bodyArtifacts) s += " " + std::to_string(a.id);
    s += " backpack " + std::to_string(int(h.backpackCount)) + ":";
    for (int i = 0; i < h3::game::kBackpackSize; ++i)
        if (h.backpack[i].id != -1) s += " " + std::to_string(i) + "=" + std::to_string(h.backpack[i].id);
    return s + " army" + ArmyText(h.armyTypes, h.armyCounts);
}
std::string DialogText(const sc::NormalDialogArgs& a) {
    return "[" + std::to_string(a.type) + " " + std::to_string(a.x) + "," + std::to_string(a.y) + " " + std::to_string(a.res1) + ":" +
           std::to_string(a.extra1) + " " + a.text.substr(0, 160) + "]";
}

bool SameHeroes(Stage& stage, std::string& d, std::initializer_list<int> ids) {
    const std::string before = d;
    for (int id : ids) {
        const uint8_t* e = stage.image.image.Hero(id);
        const std::string diff = herotest::DiffHero(e, stage.o.game.heroes[size_t(id)]);
        if (!diff.empty())
            d += " hero " + std::to_string(id) + " " + diff + "\n    HD   " + HeroText(herotest::ReadHero(const_cast<uint8_t*>(e))) + "\n    ours " +
                 HeroText(stage.o.game.heroes[size_t(id)]);
    }
    return before == d;
}
// What a side opened and asked.
struct Outside {
    std::vector<std::string> opened, calls, windows;
    std::vector<sc::NormalDialogArgs> dialogs;
    std::string Diff(const Outside& hd) const {
        std::string d;
        const auto list = [&](const char* what, const std::vector<std::string>& a, const std::vector<std::string>& b) {
            if (a == b) return;
            d += std::string(" ") + what;
            for (const auto& x : a) d += " [" + x + "]";
            d += " HD";
            for (const auto& x : b) d += " [" + x + "]";
        };
        list("windows", opened, hd.opened), list("calls", calls, hd.calls), list("other windows", windows, hd.windows);
        if (dialogs != hd.dialogs) {
            d += " dialogs";
            for (const auto& x : dialogs) d += " " + DialogText(x);
            d += " HD";
            for (const auto& x : hd.dialogs) d += " " + DialogText(x);
        }
        return d;
    }
};
void BeginSide(Stage& stage, const std::deque<Pick>& picks, const std::deque<int>& answers) {
    g_picks = picks, stage.host.answers = answers;
    stage.host.dialogs.clear(), stage.host.calls.clear(), stage.o.windows.clear(), stage.events.clear(), stage.shadows.clear();
}
Outside EndSide(Stage& stage) { return {stage.events, stage.host.calls, stage.o.windows, stage.host.dialogs}; }

bool InRange3(int id) { return (id >= 0x1ae && id < 0x1b5) || (id >= 0x1b8 && id < 0x1bf); }

// A hero with artifacts put on where they fit, a backpack (at times nearly full, with gaps or with a combination's
// parts) and an army of a few kinds.
void DressHero(std::mt19937& r, OursOnly& o, int id, int owner, int kinds, bool allowGaps) {
    const h3::game::HeroTables& t = o.port->heroTables;
    HeroState& h = o.game.heroes[size_t(id)];
    h = HeroState();
    h.id = h.picture = uint8_t(id);
    h.owner = int8_t(owner);
    h.level = 5;
    h.x = 5, h.y = 9;
    std::snprintf(h.name, sizeof h.name, "Hero%d", id);
    RandomArmy(r, h.armyTypes, h.armyCounts, kinds);
    const h3::game::HeroWorld hw = o.world.HeroWorld();
    const auto artifact = [&]() -> HeroArtifact {
        if (r() % 7 == 0) return {1, int32_t(r() % 70)};
        if (r() % 6 == 0) return {t.combinations[r() % h3::game::kCombinationArtifactCount].id, -1};
        return {int32_t(7 + r() % (h3::game::kArtifactCount - 7)), -1};
    };
    if (r() % 3) h.bodyArtifacts[17] = {0, -1};
    for (int slot = 13; slot < 17; ++slot)
        if (r() % 3 == 0) h.bodyArtifacts[slot] = {slot == 13 ? 4 : slot == 14 ? 5 : slot == 15 ? 6 : 3, -1};
    const int wear = int(r() % 60);
    for (int k = 0; k < wear; ++k) {
        const HeroArtifact a = artifact();
        const int slot = int(r() % 19);
        if (slot >= 13 && slot <= 17) continue;
        if (h.bodyArtifacts[slot].id == -1 && h3::game::CanPlaceArtifact(h, a.id, slot, t, hw)) h3::game::EquipArtifact(h, a, slot, t, hw);
    }
    int count = r() % 6 == 0 ? 58 + int(r() % 7) : int(r() % 16);
    std::vector<HeroArtifact> bag;
    if (r() % 3 == 0) {
        const auto& combo = t.combinations[r() % h3::game::kCombinationArtifactCount];
        for (int a = 0; a < h3::game::kArtifactCount; ++a)
            if (combo.parts[a / 32] >> (a % 32) & 1)
                if (r() % 12) bag.push_back({a, -1});
    }
    while (int(bag.size()) < count) bag.push_back(artifact());
    if (bag.size() > 64) bag.resize(64);
    std::shuffle(bag.begin(), bag.end(), r);
    int at = 0;
    for (const HeroArtifact& a : bag) {
        if (allowGaps && r() % 5 == 0 && at + int(bag.end() - bag.begin()) < 60) ++at;
        if (at < h3::game::kBackpackSize) h.backpack[at++] = a, ++h.backpackCount;
    }
}
std::string PicksText(const std::deque<Pick>& picks) {
    std::string s = " picks";
    for (const Pick& p : picks) s += (p.kind == Pick::kLeft ? " left " : p.kind == Pick::kRight ? " right " : " leave ") + std::to_string(p.index);
    return s;
}
// The questions' answers and the popups' clicks of a case.
void RandomPicks(std::mt19937& r, std::deque<Pick>& picks, std::deque<int>& answers) {
    picks.clear(), answers.clear();
    for (int k = int(r() % 5); k > 0; --k) {
        Pick p;
        p.kind = r() % 3 == 0 ? Pick::kRight : r() % 8 == 0 ? Pick::kLeave : Pick::kLeft;
        p.index = r() % 5 == 0 ? int(r() % 64) : int(r() % 14);
        picks.push_back(p);
    }
    for (int k = 0; k < 12; ++k) answers.push_back(r() % 3 ? kYes : 0x7806);
}
}  // namespace

#define WINDOWS_STAGE()                                    \
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");           \
    OursOnly* op = Ours();                                 \
    if (!op) SKIP("no game data");                         \
    OursOnly& o = *op;                                     \
    Stage stage(o);                                        \
    std::mt19937 r

TEST(HdWin_Specialty) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    // The numbers of the original's constructor as HD leaves them: the caption's y, then the line's height, y and width.
    const auto dword = [](uint32_t a) { return *reinterpret_cast<const int32_t*>(uintptr_t(a)); };
    const auto byte = [](uint32_t a) { return int(*reinterpret_cast<const uint8_t*>(uintptr_t(a))); };
    const sc::hero_screen_ids::SpecialtyLines& lines = sc::hero_screen_ids::kSpecialtyLines[1];
    CHECK_EQ(dword(0x4ded18), lines.captionY);
    CHECK_EQ(byte(0x4e11f2), lines.h);
    CHECK_EQ(byte(0x4e11f4), lines.w);
    CHECK_EQ(dword(0x4e11f6), lines.y);
    hd::OriginalWith original({});
    const sc::hero_screen_ids::SpecialtyLines& own = sc::hero_screen_ids::kSpecialtyLines[0];
    CHECK_EQ(dword(0x4ded18), own.captionY);
    CHECK_EQ(byte(0x4e11f2), own.h);
    CHECK_EQ(byte(0x4e11f4), own.w);
    CHECK_EQ(dword(0x4e11f6), own.y);
}

TEST(HdWin_Widgets) {
    WINDOWS_STAGE()(7101);
    auto& hd = h3::mod::Current().hd;
    int bad = 0, windows = 0;
    const auto report = [&](const std::string& what, const std::string& d) {
        ++windows;
        if (!d.empty() && ++bad <= 8) test::Fail(__FILE__, __LINE__, what + ":" + d);
    };
    FakeHook hook(stage.traps, stage.traps.Thunk(0, Conv::Callee, [](const Call& c) { return c.ecx; }));
    FakeHook hook2(stage.traps, stage.traps.Thunk(2, Conv::Callee, [](const Call& c) { return c.ecx; }));
    FakeHook hook4(stage.traps, stage.traps.Thunk(4, Conv::Callee, [](const Call& c) { return c.ecx; }));
    const int n = test::Cases(60);
    for (int c = 0; c < n; ++c) {
        const std::string name = "case " + std::to_string(c) + " ";
        RandomGame(r, o, 0);
        const int owners[2] = {r() % 5 ? 0 : 1, r() % 3 ? 0 : 2};
        for (int id : {0, 1}) DressHero(r, o, id, owners[id], 2, false);
        o.game.mapKind = r() % 2 ? 2 : 1;
        o.world.localPlayer = o.world.watchPlayer = o.world.currentPlayer = 0;
        stage.image.Start(0, 0, 0);
        Contexts ctx(o, 0, 0);
        const bool scrolls = r() % 2 != 0;
        stage.Scrolls(scrolls);
        herotest::WriteHero(stage.image.image.Hero(0), o.game.heroes[0]);
        herotest::WriteHero(stage.image.image.Hero(1), o.game.heroes[1]);
        {
            sc::HeroScreenState s0, s1;
            s0.currentHero = s0.heroId = s0.heroPosition = 0, s1 = s0;
            hd.heroScreen = false;
            sc::HeroScreenWindow base(o.world, s0);
            hd.heroScreen = true;
            sc::HeroScreenWindow w(o.world, s1);
            stage.Mirror(base);
            // The four numbers HD writes into the constructor (HdWin_Specialty).
            stage.Find(U(stage.window.data()), 0x6b)->At()[1] = int16_t(sc::hero_screen_ids::kSpecialtyLines[1].captionY);
            int16_t* line = stage.Find(U(stage.window.data()), 0x8b)->At();
            line[1] = int16_t(sc::hero_screen_ids::kSpecialtyLines[1].y), line[2] = int16_t(sc::hero_screen_ids::kSpecialtyLines[1].w), line[3] = int16_t(sc::hero_screen_ids::kSpecialtyLines[1].h);
            RunStd(kHeroCtorRva, {U(&hook), U(stage.window.data())});
            report(name + "hero", stage.Compare(stage.List(), w, true));
        }
        {
            hd.levelUpWindow = false;
            sc::LevelUpWindow base(o.world, o.game.heroes[0], int(r() % 4), 3, 6, 0);
            stage.Mirror(base);
            RunStd(kLevelCtorRva, {U(&hook4), U(stage.window.data()), U(stage.image.image.Hero(1)), 0, 3, 6});
            // The hero's id of HD's widget: ours keeps it in the window.
            const bool one = stage.List().size() == base.widgets.size() + 1;
            const FakeWidget* f = one ? stage.List().back() : nullptr;
            report(name + "level up", one && f->id == 7000 && f->kind == "border" && const_cast<FakeWidget*>(f)->At()[2] == 1 ? "" : " HD's widget");
            hd.levelUpWindow = true;
        }
        {
            h3::town::Market m0 = ctx.market;
            m0.hero = 0;
            At<uint32_t>(kMkHero) = U(stage.image.image.Hero(0));
            h3::town::Market m1 = m0;
            hd.artMerchant = false;
            sc::SellArtifactWindow base(o.world, m0, ctx.mw);
            hd.artMerchant = true;
            sc::SellArtifactWindow w(o.world, m1, ctx.mw);
            stage.Mirror(base);
            RunStd(kMerchantCtorRva, {U(&hook2), U(stage.window.data()), 0, 0});
            report(name + "merchant", stage.Compare(stage.List(), w, true));
        }
        {
            h3::game::Config config{};
            config.musicVolume = config.soundVolume = 5;
            config.walkSpeed[0] = config.walkSpeed[1] = 2;
            h3::ui::CombatOptionsInputs in;
            in.config = &config;
            in.texts = &o.port->db.texts;
            in.localPlayer = 0;
            in.network = r() % 3 == 0;
            in.canRestart = r() % 2 != 0;
            hd.extCombatOptions = false;
            h3::ui::CombatOptionsWindow base(o.st.ui, in);
            hd.extCombatOptions = true;
            h3::ui::CombatOptionsWindow w(o.st.ui, in);
            stage.Mirror(base);
            At<uint32_t>(kRemote) = in.network;
            // A campaign can always be restarted; elsewhere the map's file has to be there (none is in the stand's).
            At<uint32_t>(0x69779c) = in.canRestart;
            std::strcpy(reinterpret_cast<char*>(&stage.image.image.game[0x1f6d9]), "none.h3m");
            RunStd(kOptionsCtorRva, {U(&hook), U(stage.window.data())});
            At<uint32_t>(kRemote) = 0;
            std::string d = stage.Compare(stage.List(), w, true);
            const int32_t* place = reinterpret_cast<const int32_t*>(&stage.window[0x18 / 4]);
            if (place[1] != w.y || place[3] != w.height) d += " place";
            FakeWidget* back = stage.Find(U(stage.window.data()), 200);
            if (!back || back->player != 0) d += " colours";
            report(name + "battle options", d);
        }
        for (const auto screen : {Stage::kPlain, Stage::kLarge, Stage::kHd800}) {
            const bool tall = screen == Stage::kLarge;
            stage.SetScreen(screen);
            const int heroes[2] = {0, 1};
            sc::SwapWindow w(o.world, heroes);
            stage.made.clear(), stage.lists.clear();
            stage.window.fill(0);
            stage.window[0] = U(stage.windowVt.data());
            uint32_t pair[2] = {U(stage.image.image.Hero(0)), U(stage.image.image.Hero(1))};
            At<uint32_t>(kRemote) = 0;
            *reinterpret_cast<int32_t*>(&stage.image.image.game[0x1f698]) = o.game.mapKind;
            RunStd(tall ? kTallMeetingRva : kLowMeetingRva, {U(&hook), U(stage.window.data()), U(pair)});
            std::string d = stage.Compare(stage.List(), w, true);
            const int32_t* place = reinterpret_cast<const int32_t*>(&stage.window[0x18 / 4]);
            if (place[0] != w.x || place[1] != w.y || place[2] != w.width || place[3] != w.height)
                d += " place " + Rect("HD", place[0], place[1], place[2], place[3]) + Rect(" ours", w.x, w.y, w.width, w.height);
            report(name + (tall ? "tall meeting" : "low meeting") + (o.game.mapKind == 2 ? " SoD" : ""), d);
            stage.Size(800, 600);
        }
    }
    std::printf("HdWin_Widgets: %d windows\n", windows);
    CHECK_EQ(bad, 0);
    CHECK(windows > 0);
}

TEST(HdWin_Popups) {
    WINDOWS_STAGE()(7102);
    int bad = 0, bags = 0, slots = 0, empty = 0, hovers = 0;
    const int n = test::Cases(400);
    for (int c = 0; c < n && bad < 6; ++c) {
        RandomGame(r, o, 0);
        DressHero(r, o, 0, 0, 2, true);
        o.world.localPlayer = o.world.watchPlayer = o.world.currentPlayer = 0;
        stage.image.Start(0, 0, 0);
        stage.Scrolls(r() % 2 != 0);
        const bool large = r() % 2 != 0;
        stage.Size(large ? 1024 : 800, large ? 768 : 600);
        HeroState& h = o.game.heroes[0];
        uint8_t* image = stage.image.image.Hero(0);
        herotest::WriteHero(image, h);
        std::string d;
        stage.made.clear(), stage.lists.clear(), stage.memory.clear(), stage.shadows.clear();
        const auto compare = [&](uint32_t at, h3::ui::Window& w, const std::array<int, 4>& box) {
            d += stage.Compare(stage.lists[at], w, true);
            const int32_t* place = reinterpret_cast<const int32_t*>(uintptr_t(at + 0x18));
            if (place[0] != w.x || place[1] != w.y || place[2] != w.width || place[3] != w.height) d += " place";
            if (stage.shadows != std::vector<std::array<int, 4>>{box}) d += " shadow";
        };
        if (c % 2) {
            ++bags;
            const int x = int(r() % 400), y = int(r() % 140);
            stage.modal = [&](uint32_t at) {
                sc::HdBackpackWindow w(o.world, h, x, y);
                compare(at, w, {x, y, w.kBoxW, w.kBoxH});
                // The status line: the artifacts under the mouse.
                const auto run = reinterpret_cast<int32_t(__stdcall*)(uint32_t, int32_t*)>(uintptr_t(*reinterpret_cast<uint32_t*>(uintptr_t(at + 0x70))));
                stage.ours = &w;
                stage.window.fill(0);
                for (int k = 0; k < 12 && d.empty(); ++k) {
                    const h3::ui::Widget* icon = w.widgets[r() % w.widgets.size()];
                    const int mx = icon->x + int(r() % uint32_t(std::max<int>(1, icon->width))), my = icon->y + int(r() % uint32_t(std::max<int>(1, icon->height)));
                    int32_t msg[8] = {4, 0, 0, 0, mx, my, 0, 0};
                    calltrap::Traps find;
                    find.Add(0x5ff970, 2, Conv::Callee, [&](const Call& f) { return uint32_t(w.FindWidget(f.I(0), f.I(1))); });
                    const int32_t want = run(at, msg);
                    Message m;
                    m.id = 4, m.mouseX = mx, m.mouseY = my;
                    const int got = w.WindowHandler(m);
                    const FakeWidget* line = stage.Find(at, sc::HdBackpackWindow::kStatus);
                    const auto* mine = static_cast<const h3::ui::TextWidget*>(w.GetWidget(sc::HdBackpackWindow::kStatus));
                    if (want != got) d += " hover returns " + std::to_string(got) + " HD " + std::to_string(want);
                    if (line->text != mine->text) d += " hover '" + mine->text + "' HD '" + line->text + "'";
                    hovers += !line->text.empty();
                }
                stage.ours = nullptr;
            };
            RunStd(kBackpackRva, {uint32_t(x), uint32_t(y), U(image), 1, 1});
        } else {
            const int slot = int(r() % 19), x = int(r() % uint32_t(h3::ui::Layout().w + 40)) - 20, y = int(r() % uint32_t(h3::ui::Layout().h + 40)) - 20;
            std::vector<int8_t> cells = sc::HdSlotArtifacts::Fitting(o.world, h, slot);
            bool opened = false;
            stage.modal = [&](uint32_t at) {
                opened = true;
                if (cells.empty()) return;
                sc::HdSlotArtifacts w(o.world, h, slot, cells, x, y);
                compare(at, w, {w.boxX, w.boxY, w.boxW, w.boxH});
            };
            RunStd(kSlotRva, {uint32_t(x), uint32_t(y), U(image), uint32_t(slot)});
            if (opened == cells.empty()) d += " opened " + std::to_string(opened);
            ++(opened ? slots : empty);
        }
        stage.modal = nullptr;
        if (stage.Spilled()) d += " ours draws off the screen";
        if (o.world.refused) d += " refused at " + std::to_string(o.world.refusedAt), o.world.refused = false;
        if (!d.empty()) ++bad, test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ":" + d);
    }
    std::printf("HdWin_Popups: %d backpacks (%d hovers over an artifact), %d slots, %d with nothing that fits\n", bags, hovers, slots, empty);
    CHECK_EQ(bad, 0);
    CHECK(bags > 0 && slots > 0 && empty > 0 && hovers > 0);
}

TEST(HdWin_HeroScripts) {
    WINDOWS_STAGE()(7103);
    std::map<std::string, int> seen;
    int bad = 0, cases = 0, changed = 0;
    sc::HeroScreenState* hdState = nullptr;
    sc::HeroScreenWindow* hdWindow = nullptr;
    int originals = 0;
    uint8_t* const e = stage.image.image.Hero(0);
    const auto original = [&](uint32_t msg) {
        ++originals;
        h3::game::HeroState& h = o.game.heroes[0];
        h = herotest::ReadHero(e);
        hdState->dragged = {At<int32_t>(kDragged), At<int32_t>(kDragged + 4)};
        hdState->armySlot = At<int32_t>(kArmySlot);
        const int ret = stage.OnMessage(msg, [&](Message& m) { return hdWindow->WindowHandlerOriginal(m); });
        herotest::WriteHero(e, h);
        At<int32_t>(kDragged) = hdState->dragged.id, At<int32_t>(kDragged + 4) = hdState->dragged.extra;
        At<int32_t>(kArmySlot) = hdState->armySlot;
        return uint32_t(ret);
    };
    FakeHook hook(stage.traps, stage.traps.Thunk(1, Conv::Callee, [&](const Call& c) { return original(c.A(0)); }));
    const int n = test::Cases(3000);
    for (int c = 0; c < n && bad < 6; ++c) {
        RandomGame(r, o, 0);
        const int owner = r() % 12 == 0 ? 3 : 0, current = r() % 10 == 0 ? 1 : 0;
        const int kinds = 1 + int(r() % 3);
        DressHero(r, o, 0, owner, kinds, r() % 2 != 0);
        o.game.players[0].heroes[0] = 0, o.game.players[0].heroCount = 1;
        Locals(o, 0, current);
        o.world.hdQuestLogPlace = int(r() % 2);
        HdAt(kQuestPlaceRva) = uint32_t(o.world.hdQuestLogPlace);
        stage.Scrolls(r() % 2 != 0);
        stage.image.Start(0, 0, current);
        const bool mode = r() % 2 != 0;
        h3::mod::Current().hd.quickArmyMode = mode;
        *HdVar("HD.Option.ArmyMngMode") = mode;
        const int keys = r() % 2 ? 0 : 1 << (r() % 3);
        stage.Hold(keys);
        sc::HeroScreenState start;
        start.currentHero = start.heroId = 0, start.heroPosition = 0;
        if (r() % 5 == 0) start.dragged = {int32_t(7 + r() % 120), -1};
        const HeroState& h0 = o.game.heroes[0];
        if (const int s = int(r() % 7); r() % 2 && h0.armyTypes[s] != -1) start.armySlot = s;

        // The message.
        Message msg;
        std::string what;
        const uint32_t k = r() % 20;
        if (k == 0) {
            what = "wheel", msg.id = 0x20a, msg.codeX = r() % 2 ? 1 : -1;
        } else if (k < 3) {
            what = "hover", msg.id = 4, msg.mouseX = int(r() % 800), msg.mouseY = int(r() % 600);
            if (r() % 2) msg.mouseX = 64 + 0x1ab + int(r() % 60), msg.mouseY = 8 + 0x1ae + int(r() % 40);
        } else if (k == 3) {
            what = "middle", msg.id = 0x309, msg.codeX = r() % 4 ? 0x208 : 0x202;
        } else {
            static const int kQualifiers[] = {0, 0, 1, 4, 5, 0x20, 0x21, 0x24, 0x25, 0x200};
            msg.id = 0x200;
            msg.codeX = k < 14 ? 12 : k < 17 ? 13 : 14;
            msg.qualifier = msg.codeX == 14 ? 0x200 : kQualifiers[r() % 10];
            if (msg.codeX == 13)
                msg.codeY = r() % 3 ? 8000 : r() % 2 ? 0x80 : int(0x4d + r() % 2);
            else
                msg.codeY = r() % 3 == 0 ? 2 + int(r() % 19) : r() % 2 ? 0x28 + int(r() % 5) : 0x44 + int(r() % 7);
            what = (msg.codeX == 13 ? "release " : msg.codeX == 12 ? "click " : "right ") +
                   std::string(msg.codeY == 8000 ? "backpack" : msg.codeY < 0x15 ? "slot" : msg.codeY < 0x2d ? "cell" : msg.codeY < 0x4b ? "army" : "other");
        }
        std::deque<Pick> picks;
        std::deque<int> answers;
        RandomPicks(r, picks, answers);

        const GameCase game = Save(o.game);
        herotest::WriteHero(e, o.game.heroes[0]);
        std::string d;
        ++cases, ++seen[what + (keys == 1 ? " Shift" : keys == 2 ? " Ctrl" : keys == 4 ? " Alt" : "")];

        // HD's side.
        sc::HeroScreenState sHd = start;
        std::vector<std::string> hdOpened, opened;
        std::vector<sc::NormalDialogArgs> hdDialogs;
        std::vector<std::string> hdCalls, hdWindows;
        std::string hdStatus;
        RawMessage raw(msg);
        int32_t hdRet = 0;
        std::array<int32_t, 3> hdEnd{};
        {
            sc::HeroScreenWindow w(o.world, sHd);
            w.SetupHeroView();
            if (what == "middle") {
                const h3::ui::Widget* at = w.GetWidget(2 + int(r() % 19));
                if (at) raw.v[4] = msg.mouseX = w.x + at->x + 3, raw.v[5] = msg.mouseY = w.y + at->y + 3;
            }
            g_base = &w, hdState = &sHd, hdWindow = &w;
            stage.Mirror(w);
            stage.status.clear();
            stage.events.clear(), stage.shadows.clear();
            g_picks = picks, stage.host.answers = answers, stage.host.dialogs.clear(), stage.host.calls.clear(), o.windows.clear();
            At<uint32_t>(kHeroPtr) = U(e);
            At<uint32_t>(kHeroWindow) = U(stage.window.data());
            At<int32_t>(kDragged) = start.dragged.id, At<int32_t>(kDragged + 4) = start.dragged.extra;
            At<int32_t>(kArmySlot) = start.armySlot;
            originals = 0;
            hdRet = int32_t(RunStd(kHeroHandlerRva, {U(&hook), U(stage.window.data()), U(raw.v)}));
            hdEnd = {At<int32_t>(kDragged), At<int32_t>(kDragged + 4), At<int32_t>(kArmySlot)};
            hdStatus = static_cast<h3::ui::TextWidget*>(w.GetWidget(0x73))->text;
            hdDialogs = stage.host.dialogs, hdCalls = stage.host.calls, hdWindows = o.windows;
            hdOpened = stage.events;
            // The shadow: the backpack's first window of a click, every slot's.
            size_t expected = 0;
            for (size_t i = 0; i < hdOpened.size(); ++i) expected += i == 0 || hdOpened[i][0] == 's';
            if (stage.shadows.size() != expected) d += " HD's shadows " + std::to_string(stage.shadows.size());
            sHd.dragged = HeroArtifact();
        }
        stage.ours = nullptr;
        // Ours.
        Load(o.game, game);
        sc::HeroScreenState s = start;
        {
            sc::HeroScreenWindow w(o.world, s);
            w.SetupHeroView();
            g_base = &w, g_opened = &opened;
            g_picks = picks, stage.host.answers = answers, stage.host.dialogs.clear(), stage.host.calls.clear(), o.windows.clear();
            Message m = msg;
            m.window = &w;
            const int ret = w.WindowHandler(m);
            g_opened = nullptr;
            if (ret != hdRet) d += " returns " + std::to_string(ret) + " HD " + std::to_string(hdRet);
            const Message want = raw.Back(msg);
            if (MsgText(m) != MsgText(want)) d += " message " + MsgText(m) + " HD " + MsgText(want);
            const std::string diff = herotest::DiffHero(e, o.game.heroes[0]);
            if (!diff.empty()) d += " hero " + diff + "\n    HD   " + HeroText(herotest::ReadHero(e)) + "\n    ours " + HeroText(o.game.heroes[0]);
            changed += !(HeroText(game.heroes[0]) == HeroText(o.game.heroes[0]));
            if (s.dragged.id != hdEnd[0] || (s.dragged.id != -1 && s.dragged.extra != hdEnd[1]))
                d += " dragged " + std::to_string(s.dragged.id) + " HD " + std::to_string(hdEnd[0]);
            if (s.armySlot != hdEnd[2]) d += " army slot " + std::to_string(s.armySlot) + " HD " + std::to_string(hdEnd[2]);
            const std::string text = static_cast<h3::ui::TextWidget*>(w.GetWidget(0x73))->text;
            if (text != hdStatus) d += " status '" + text + "' HD '" + hdStatus + "'";
            if (opened != hdOpened) {
                d += " windows";
                for (const auto& x : opened) d += " " + x;
                d += " HD";
                for (const auto& x : hdOpened) d += " " + x;
            }
            if (stage.host.dialogs != hdDialogs) {
                d += " dialogs";
                for (const auto& x : stage.host.dialogs) d += " " + DialogText(x);
                d += " HD";
                for (const auto& x : hdDialogs) d += " " + DialogText(x);
            }
            if (stage.host.calls != hdCalls) d += " calls " + std::to_string(stage.host.calls.size()) + " HD " + std::to_string(hdCalls.size());
            if (o.windows != hdWindows) {
                d += " other windows";
                for (const auto& x : o.windows) d += " " + x;
                d += " HD";
                for (const auto& x : hdWindows) d += " " + x;
            }
            for (const auto& x : opened) ++seen[x.substr(0, x.find(' ')) + " window"];
            s.dragged = HeroArtifact();
        }
        g_base = nullptr;
        if (o.world.refused) d += " refused at " + std::to_string(o.world.refusedAt), o.world.refused = false;
        if (!d.empty())
            ++bad, test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " " + what + " id " + std::to_string(msg.codeY) + " keys " +
                                                      std::to_string(keys) + " qualifier " + std::to_string(msg.qualifier) + PicksText(picks) + ":" + d);
    }
    std::printf("HdWin_HeroScripts: %d messages, the hero changed by %d;", cases, changed);
    for (const auto& [name, times] : seen) std::printf(" %s %d,", name.c_str(), times);
    std::printf("\n");
    CHECK_EQ(bad, 0);
    CHECK(changed > 0 && seen["backpack window"] > 0 && seen["slot window"] > 0);
}

TEST(HdWin_MeetingScripts) {
    WINDOWS_STAGE()(7104);
    std::map<std::string, int> seen;
    int bad = 0, cases = 0, changed = 0;
    std::vector<uint32_t> manager(0x40, 0);
    sc::SwapManager* hdManager = nullptr;
    sc::HeroScreenState* hdState = nullptr;
    const auto toImage = [&](const sc::SwapManager& m) {
        manager[0x48 / 4] = uint32_t(m.sourceHero), manager[0x4c / 4] = uint32_t(m.destinationHero);
        manager[0x50 / 4] = uint32_t(m.sourceSlot), manager[0x54 / 4] = uint32_t(m.destinationSlot);
        manager[0x58 / 4] = uint32_t(m.selectionPending);
        manager[0x5c / 4] = uint32_t(m.humanPlayerTrade) | uint32_t(m.givingToAlly) << 8;
        At<int32_t>(kSplitMode) = m.splitArmyMode;
        At<int32_t>(kDragged) = m.state.dragged.id, At<int32_t>(kDragged + 4) = m.state.dragged.extra;
        for (int id : {0, 1}) herotest::WriteHero(stage.image.image.Hero(id), o.game.heroes[size_t(id)]);
    };
    const auto fromImage = [&](sc::SwapManager& m) {
        m.sourceHero = int(manager[0x48 / 4]), m.destinationHero = int(manager[0x4c / 4]);
        m.sourceSlot = int(manager[0x50 / 4]), m.destinationSlot = int(manager[0x54 / 4]);
        m.selectionPending = int(manager[0x58 / 4]);
        m.splitArmyMode = At<int32_t>(kSplitMode);
        m.state.dragged = {At<int32_t>(kDragged), At<int32_t>(kDragged + 4)};
        for (int id : {0, 1}) o.game.heroes[size_t(id)] = herotest::ReadHero(stage.image.image.Hero(id));
    };
    stage.traps.Add(0x5ae900, 0, Conv::Callee, [&](const Call&) { return fromImage(*hdManager), hdManager->Reset(), toImage(*hdManager), 0u; });
    stage.traps.Add(0x5afd20, 3, Conv::Callee, [&](const Call& c) {
        fromImage(*hdManager);
        WinAccess::BackpackClick(*hdManager, c.I(0), c.I(1), (c.A(2) & 0xff) != 0);
        toImage(*hdManager);
        return 0u;
    });
    FakeHook hook(stage.traps, stage.traps.Thunk(1, Conv::Callee, [&](const Call& c) {
        fromImage(*hdManager);
        const int ret = stage.OnMessage(c.A(0), [&](Message& m) { return hdManager->MainOriginal(m); });
        toImage(*hdManager);
        return uint32_t(ret);
    }));
    const int n = test::Cases(3000);
    for (int c = 0; c < n && bad < 6; ++c) {
        RandomGame(r, o, 0);
        const auto screen = Stage::Screen(c % Stage::kScreens);
        const bool tall = screen == Stage::kLarge;
        stage.Drawn(screen);
        const int right = r() % 4 == 0 ? 2 : 0, left = r() % 15 == 0 ? 2 : 0;
        const int kinds = 1 + int(r() % 3);
        const bool gaps = r() % 3 == 0;
        DressHero(r, o, 0, left, kinds, gaps), DressHero(r, o, 1, right, kinds, gaps);
        if (r() % 5 == 0) {  // one stack: the last one of a hero
            HeroState& h = o.game.heroes[r() % 2];
            const int keep = int(r() % 7);
            for (int s = 0; s < 7; ++s) h.armyTypes[s] = s == keep ? 20 : -1, h.armyCounts[s] = s == keep ? 1 + int(r() % 9) : 0;
        }
        // A hero always has an army: HD itself reads past the end of an empty one.
        for (int id : {0, 1}) {
            HeroState& h = o.game.heroes[size_t(id)];
            if (std::all_of(h.armyTypes, h.armyTypes + 7, [](int32_t t) { return t == -1; })) h.armyTypes[3] = 30, h.armyCounts[3] = 9;
        }
        o.game.mapKind = r() % 2 ? 2 : 1;
        if (o.game.mapKind == 1)  // no fifth misc slot
            for (int id : {0, 1}) h3::game::RemoveArtifact(o.game.heroes[size_t(id)], 18, o.port->heroTables);
        Locals(o, 0, 0);
        stage.Scrolls(r() % 2 != 0);
        stage.image.Start(0, 0, 0);
        *reinterpret_cast<int32_t*>(&stage.image.image.game[0x1f698]) = o.game.mapKind;
        o.world.hotseat = r() % 6 == 0;
        At<int32_t>(kHotseat) = o.world.hotseat ? 3 : 0;
        for (int p = 0; p < 8; ++p) {
            const uint8_t team = o.world.hotseat && p == 2 && r() % 2 ? 0 : uint8_t(p);
            o.game.map.header.raw[0x0d + size_t(p)] = team, stage.image.image.game[0x1f879 + size_t(p)] = team;
        }
        const bool mode = r() % 2 != 0;
        h3::mod::Current().hd.quickArmyMode = mode;
        *HdVar("HD.Option.ArmyMngMode") = mode;
        const int held = r() % 2 ? 0 : r() % 5 == 0 ? int(r() % 8) : 1 << (r() % 3);
        stage.Hold(held);
        sc::HeroScreenState start;
        if (r() % 7 == 0) start.dragged = {int32_t(7 + r() % 120), -1};
        int source[2] = {-1, -1};
        const bool split = r() % 6 == 0;
        if (r() % 3 == 0) {
            const int side = int(r() % 2), slot = int(r() % 7);
            if (o.game.heroes[size_t(side)].armyTypes[slot] != -1) source[0] = side, source[1] = slot;
        }

        Message msg;
        std::string what;
        const auto place = [&](sc::SwapManager& m, int id) {
            const h3::ui::Widget* w = m.parent->GetWidget(id);
            if (w) msg.mouseX = m.parent->x + w->x + 2, msg.mouseY = m.parent->y + w->y + 2;
        };
        static const int kHovers[] = {8000, 8001, 0x190, 0x191, 0x192, 0x1c2, 0x1c3, 0x1c4, 0x1f4, 0x1f5, 0x7800, 0x73, 0x1b};
        int over = r() % 3 ? kHovers[r() % 13] : r() % 2 ? 0x1ae + int(r() % 7) : 0x1b8 + int(r() % 7);
        const uint32_t k = r() % 24;
        if (k == 0) {
            what = "wheel", msg.id = 0x20a, msg.codeX = r() % 2 ? 1 : -1, msg.mouseX = int(r() % 1024), msg.mouseY = int(r() % 768);
        } else if (k < 4) {
            what = "hover", msg.id = 4;
        } else if (k < 6) {
            what = k == 4 ? "key down" : "key up", msg.id = k == 4 ? 1 : 2, msg.codeX = 0x2a;
        } else if (k == 6) {
            what = "middle", msg.id = 0x309, msg.codeX = r() % 5 ? 0x208 : 0x202, over = 0x1b + int(r() % 38);
        } else if (k < 15) {
            msg.id = 0x200, msg.codeX = 13;
            static const int kButtons[] = {8000, 8001, 0x190, 0x191, 0x192, 0x1c2, 0x1c3, 0x1c4, 0x1c2, 0x1c3, 0x1c4, 0x1f4, 0x1f5, 0x1f6, 8000, 8001};
            const uint32_t b = r() % 24;
            msg.codeY = b < 16 ? kButtons[b] : b < 19 ? 0x1ae + int(r() % 7) : b < 22 ? 0x1b8 + int(r() % 7) : 0x63 + int(r() % 4);
            if (r() % 8 == 0) msg.qualifier = 0x200;
            what = "release " + (InRange3(msg.codeY) ? std::string("stack") : std::to_string(msg.codeY));
        } else {
            static const int kQualifiers[] = {0, 0, 1, 4, 5, 0x20, 0x21, 0x24, 0x25};
            msg.id = 0x200;
            const bool rightClick = r() % 5 == 0;
            msg.codeX = rightClick ? 14 : 12;
            msg.qualifier = rightClick ? 0x200 : kQualifiers[r() % 9];
            const uint32_t t = r() % 4;
            msg.codeY = t == 0 ? 0x59 + int(r() % 10) : t == 1 ? 0x1b + int(r() % 38) : t == 2 ? 0xd + int(r() % 14) : 0x41 + int(r() % 14);
            what = std::string(rightClick ? "right " : "click ") + (t == 0 ? "cell" : t == 1 ? "slot" : t == 2 ? "army" : "count");
        }
        std::deque<Pick> picks;
        std::deque<int> answers;
        RandomPicks(r, picks, answers);
        const GameCase game = Save(o.game);
        std::string d;
        ++cases;
        for (int bit = 0; bit < 3; ++bit)
            if (held == 1 << bit) ++seen[bit == 0 ? "Shift" : bit == 1 ? "Ctrl" : "Alt"];
        ++seen[what];

        const auto begin = [&](sc::SwapManager& m) {
            m.sourceHero = source[0], m.sourceSlot = source[1];
            if (source[0] >= 0) m.selectionPending = 1;
            m.splitArmyMode = split && source[0] >= 0;
            m.state.dragged = start.dragged;
            if (what == "hover" || what == "middle") place(m, over);
            else if (msg.id == 1 || msg.id == 2) place(m, over), stage.keys.x = msg.mouseX, stage.keys.y = msg.mouseY;
        };
        sc::HeroScreenState sHd, s;
        Outside hdOut;
        std::string hdStatus;
        int32_t hdRet = 0;
        RawMessage raw(msg);
        std::array<int, 7> hdEnd{};
        std::vector<std::array<int, 4>> buttons;
        int selected = -1;
        const auto state = [&](const sc::SwapManager& m) {
            return std::array<int, 7>{m.sourceHero, m.sourceSlot, m.selectionPending, m.splitArmyMode, m.state.dragged.id,
                                      m.state.dragged.id == -1 ? 0 : m.state.dragged.extra, m.destinationHero};
        };
        const auto text = [](sc::SwapManager& m) { return static_cast<h3::ui::TextWidget*>(m.parent->GetWidget(0x7b))->text; };
        {
            sc::SwapManager m(o.world, sHd, 0, 1);
            m.Open();
            begin(m);
            raw = RawMessage(msg);
            hdManager = &m, hdState = &sHd, g_base = m.parent.get();
            stage.Mirror(*m.parent);
            manager[0x38 / 4] = U(stage.window.data());
            manager[0x3c / 4] = stage.Picture("hd_none.pcx", false);
            manager[0x40 / 4] = U(stage.image.image.Hero(0)), manager[0x44 / 4] = U(stage.image.image.Hero(1));
            At<uint32_t>(kSwapManager) = U(manager.data());
            toImage(m);
            const uint32_t player = stage.image.PlayerAt(0);
            constexpr uint32_t kNobody = 0x55;
            At<uint32_t>(player + 4) = kNobody;
            o.st.wm->lastHover = -1;
            BeginSide(stage, picks, answers);
            hdRet = int32_t(RunStd(kMeetingMainRva, {U(&hook), U(manager.data()), U(raw.v)}));
            fromImage(m);
            hdOut = EndSide(stage);
            // HD.UI.HiRezCore's -1 over the image's 28 (HdLayout_*'s), not in this stand's image.
            if (screen != Stage::kPlain)
                for (auto& x : hdOut.dialogs)
                    if (x.y == 28) x.y = -1;
            if (At<uint32_t>(player + 4) != kNobody) selected = int(At<uint32_t>(player + 4)), ++seen["hero selected"];
            hdEnd = state(m), hdStatus = text(m);
            for (int id : {0x1c2, 0x1c4}) buttons.push_back({id, int(stage.Find(U(stage.window.data()), id)->raw[0x34 / 4]), int(stage.Find(U(stage.window.data()), id)->raw[0x38 / 4]), 0});
            for (int i = 0; i < 14; ++i) {
                const int id = (i < 7 ? 0x1ae : 0x1b8) + i % 7;
                buttons.push_back({id, int(stage.Find(U(stage.window.data()), id)->raw[0x34 / 4]), int(stage.Find(U(stage.window.data()), id)->raw[0x38 / 4]), 0});
            }
            m.state.dragged = HeroArtifact();
            m.Close();
        }
        stage.ours = nullptr, hdManager = nullptr;
        Load(o.game, game);
        {
            sc::SwapManager m(o.world, s, 0, 1);
            m.Open();
            begin(m);
            g_base = m.parent.get();
            o.st.wm->lastHover = -1;
            BeginSide(stage, picks, answers);
            g_opened = &stage.events;
            Message mine = msg;
            mine.window = m.parent.get();
            const int ret = m.Main(mine);
            g_opened = nullptr;
            Outside out = EndSide(stage);
            if (!out.calls.empty() && out.calls[0].rfind("select ", 0) == 0) {
                if (out.calls[0] != "select " + std::to_string(selected)) d += " selects " + out.calls[0] + " HD " + std::to_string(selected);
                out.calls.erase(out.calls.begin());
            } else if (selected != -1) {
                d += " HD selects " + std::to_string(selected);
            }
            d += out.Diff(hdOut);
            if (ret != hdRet) d += " returns " + std::to_string(ret) + " HD " + std::to_string(hdRet);
            const Message want = raw.Back(msg);
            if (MsgText(mine) != MsgText(want)) d += " message " + MsgText(mine) + " HD " + MsgText(want);
            SameHeroes(stage, d, {0, 1});
            const auto end = state(m);
            if (end != hdEnd) {
                d += " state";
                for (int v : end) d += " " + std::to_string(v);
                d += " HD";
                for (int v : hdEnd) d += " " + std::to_string(v);
            }
            if (text(m) != hdStatus) d += " status '" + text(m) + "' HD '" + hdStatus + "'";
            for (const auto& b : buttons) {
                const auto* mb = static_cast<const h3::ui::Button*>(m.parent->GetWidget(b[0]));
                if (mb->normalFrame != b[1] || mb->selectedFrame != b[2])
                    d += " button " + std::to_string(b[0]) + " frames " + std::to_string(mb->normalFrame) + " HD " + std::to_string(b[1]);
            }
            for (const auto& x : out.opened) ++seen[x.substr(0, x.find(' ')) + " window"];
            seen["spellbook"] += !out.windows.empty();
            changed += HeroText(game.heroes[0]) != HeroText(o.game.heroes[0]) || HeroText(game.heroes[1]) != HeroText(o.game.heroes[1]);
            m.state.dragged = HeroArtifact();
            m.Close();
        }
        g_base = nullptr;
        if (o.world.refused) d += " refused at " + std::to_string(o.world.refusedAt), o.world.refused = false;
        if (!d.empty())
            ++bad, test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " " + what + " id " + std::to_string(msg.codeY) + " keys " +
                                                      std::to_string(held) + " qualifier " + std::to_string(msg.qualifier) + " source " +
                                                      std::to_string(source[0]) + "." + std::to_string(source[1]) + PicksText(picks) + " dragged " + std::to_string(start.dragged.id) + ":" + d + "\n    was  " + HeroText(game.heroes[0]) + "\n    was  " + HeroText(game.heroes[1]));
    }
    o.world.hotseat = false;
    std::printf("HdWin_MeetingScripts: %d messages, the heroes changed by %d;", cases, changed);
    for (const auto& [name, times] : seen) std::printf(" %s %d,", name.c_str(), times);
    std::printf("\n");
    CHECK_EQ(bad, 0);
    CHECK(changed > 0 && seen["backpack window"] > 0 && seen["slot window"] > 0 && seen["hero selected"] > 0 && seen["spellbook"] > 0);
}

// Our own rule, without the mod: a recording has the places of the window of 800x600 (SwapWindow::OriginalPlace). Every widget of
// the taller window lies where HdTallShift says, and every point of it comes back to a point of the same widget.
TEST(HdWin_MeetingTallPlaces) {
    WINDOWS_STAGE()(7106);
    RandomGame(r, o, 0);
    DressHero(r, o, 0, 0, 2, false), DressHero(r, o, 1, 0, 2, false);
    Locals(o, 0, 0);
    const int heroes[2] = {0, 1};
    stage.Drawn(Stage::kLarge);
    const sc::SwapWindow tall(o.world, heroes);
    stage.Drawn(Stage::kPlain);
    const sc::SwapWindow low(o.world, heroes);
    CHECK(tall.height > 600 && low.height == 600);
    CHECK_EQ(tall.widgets.size(), low.widgets.size());
    int bad = 0, points = 0, inside = 0;
    for (size_t i = 0; i < tall.widgets.size() && i < low.widgets.size(); ++i) {
        const h3::ui::Widget &a = *tall.widgets[i], &b = *low.widgets[i];
        if (a.id <= 0) continue;
        int dx = 0, dy = 0;
        sc::SwapWindow::HdTallShift(a.id, dx, dy);
        if ((a.id != b.id || a.x - b.x != dx || a.y - b.y != dy) && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "widget " + std::to_string(a.id) + ": moved by " + std::to_string(a.x - b.x) + ", " +
                                               std::to_string(a.y - b.y) + ", told " + std::to_string(dx) + ", " + std::to_string(dy));
    }
    const auto at = [](const sc::SwapWindow& w, int x, int y) -> int {  // the widget that gets a click
        for (auto it = w.widgets.rbegin(); it != w.widgets.rend(); ++it) {
            const h3::ui::Widget& d = **it;
            if (d.id > 0 && (d.status & h3::ui::kStActive) && x >= w.x + d.x && y >= w.y + d.y && x < w.x + d.x + d.width && y < w.y + d.y + d.height) return d.id;
        }
        return 0;
    };
    for (int y = 0; y < tall.height; ++y)
        for (int x = 0; x < tall.width; ++x) {
            const int clicked = at(tall, tall.x + x, tall.y + y);
            int px = tall.x + x, py = tall.y + y;
            CHECK(tall.OriginalPlace(px, py) == h3::ui::Window::Whose::kMoved);
            const int there = at(low, px, py);
            tall.PlaceHere(px, py);
            const int back = at(tall, px, py);
            ++points, inside += clicked != 0;
            if (clicked && (there != clicked || back != clicked) && bad++ < 8)
                test::Fail(__FILE__, __LINE__, std::to_string(x) + ", " + std::to_string(y) + ": widget " + std::to_string(clicked) +
                                                   ", in the lower window " + std::to_string(there) + ", back " + std::to_string(back));
        }
    std::printf("  %d widgets, %d points, %d on a widget, %d wrong\n", int(tall.widgets.size()), points, inside, bad);
    CHECK_EQ(bad, 0);
    CHECK(inside > 0);
}

TEST(HdWin_MeetingMarks) {
    WINDOWS_STAGE()(7105);
    int bad = 0, marks = 0, kept = 0, moved = 0;
    std::vector<uint32_t> manager(0x40, 0);
    bool original = false;
    FakeHook hook(stage.traps, stage.traps.Thunk(0, Conv::Callee, [&](const Call&) { return original = true, 0u; }));
    std::vector<std::array<int, 4>> drawn, shown, mine;
    stage.traps.Add(0x44fa80, 8, Conv::Callee, [&](const Call& c) { return drawn.push_back({c.I(5), c.I(6), c.I(2), c.I(3)}), 0u; });
    stage.traps.Add(0x603190, 4, Conv::Callee, [&](const Call& c) { return shown.push_back({c.I(0), c.I(1), c.I(2), c.I(3)}), 0u; });
    const int n = test::Cases(1200);
    for (int c = 0; c < n && bad < 6; ++c) {
        RandomGame(r, o, 0);
        const auto screen = Stage::Screen(c % Stage::kScreens);
        const bool tall = screen == Stage::kLarge;
        stage.Drawn(screen);
        DressHero(r, o, 0, r() % 4 ? 0 : 2, 2, false), DressHero(r, o, 1, 0, 2, false);
        for (int id : {0, 1})
            if (r() % 3 == 0) {
                HeroState& h = o.game.heroes[size_t(id)];
                const int keep = int(r() % 7);
                for (int s = 0; s < 7; ++s) h.armyTypes[s] = s == keep ? 20 : -1, h.armyCounts[s] = s == keep ? 1 + int(r() % 5) : 0;
            }
        Locals(o, 0, 0);
        stage.image.Start(0, 0, 0);
        sc::HeroScreenState s;
        sc::SwapManager m(o.world, s, 0, 1);
        m.Open();
        m.parent->x = int(r() % 5), m.parent->y = int(r() % 5);  // the stand's surface is 800x600: all of the armies on it
        m.sourceHero = r() % 9 == 0 ? -1 : int(r() % 2), m.sourceSlot = r() % 9 == 0 ? -1 : int(r() % 7);
        m.destinationHero = int(r() % 2), m.destinationSlot = r() % 9 == 0 ? -1 : int(r() % 7);
        m.splitArmyMode = r() % 2;
        for (int id : {0, 1}) {  // half of the time the last stack itself is chosen
            const HeroState& h = o.game.heroes[size_t(id)];
            const auto stack = [](int32_t t) { return t != -1; };
            if (r() % 2 && std::count_if(h.armyTypes, h.armyTypes + 7, stack) == 1)
                m.sourceHero = id, m.sourceSlot = int(std::find_if(h.armyTypes, h.armyTypes + 7, stack) - h.armyTypes);
        }
        stage.Mirror(*m.parent);
        for (int id : {0, 1}) herotest::WriteHero(stage.image.image.Hero(id), o.game.heroes[size_t(id)]);
        std::array<uint32_t, 0x20> border{};
        border[0x24 / 4] = uint32_t(m.border->pcx.width), border[0x28 / 4] = uint32_t(m.border->pcx.height);
        manager[0x38 / 4] = U(stage.window.data()), manager[0x3c / 4] = U(border.data());
        manager[0x40 / 4] = U(stage.image.image.Hero(0)), manager[0x44 / 4] = U(stage.image.image.Hero(1));
        manager[0x48 / 4] = uint32_t(m.sourceHero), manager[0x4c / 4] = uint32_t(m.destinationHero);
        manager[0x50 / 4] = uint32_t(m.sourceSlot), manager[0x54 / 4] = uint32_t(m.destinationSlot);
        At<int32_t>(kSplitMode) = m.splitArmyMode;
        At<uint32_t>(kSwapManager) = U(manager.data());
        std::string d;
        // The marks of the army.
        drawn.clear(), shown.clear(), mine.clear();
        RunStd(kMarksRva, {U(&hook), U(manager.data())});
        {
            const h3::ui::WindowManager::CanvasScope canvas(o.st.wm.get(), m.parent->OwnCanvas());  // as in its dialog
            stage.keys.shown = &mine;
            m.DrawSelector();
            stage.keys.shown = nullptr;
        }
        if (drawn != shown) d += " HD draws elsewhere";
        if (mine != shown) d += " marks " + std::to_string(mine.size()) + " HD " + std::to_string(shown.size());
        for (size_t i = 0; i < mine.size() && i < shown.size() && mine != shown; ++i)
            d += Rect(" ours", mine[i][0], mine[i][1], mine[i][2], mine[i][3]) + Rect(" HD", shown[i][0], shown[i][1], shown[i][2], shown[i][3]);
        marks += int(mine.size());
        // The arrows' owner: who may give.
        for (int i = 0; i < 7; ++i)
            for (int id : {0x1ae + i, 0x1b8 + i}) m.parent->GetWidget(id)->Enable(true);
        RunStd(kArrowsRva, {U(&hook), U(stage.window.data())});
        m.parent->HdEnableGiving(0, m.IsLeftHero()), m.parent->HdEnableGiving(1, !m.IsLeftHero());  // UpdateArrows' last line
        std::vector<int> ids = {0x190, 0x192, 0x1c2, 0x1c4};
        for (int i = 0; i < 7; ++i) ids.push_back(0x1ae + i), ids.push_back(0x1b8 + i);
        for (int id : ids)
            if (stage.Find(U(stage.window.data()), id)->enabled != !(m.parent->GetWidget(id)->status & h3::ui::kStDisabled))
                d += " button " + std::to_string(id);
        // The last stack moved: all but one of it.
        if (m.sourceHero >= 0) {
            original = false;
            RunStd(kLastStackRva, {U(&hook), U(manager.data())});
            const bool done = WinAccess::SwapMons(m);
            if (done == original) d += " the last stack " + std::to_string(done);
            SameHeroes(stage, d, {0, 1});
            ++(done ? moved : kept);
        }
        m.Close();
        if (o.world.refused) d += " refused at " + std::to_string(o.world.refusedAt), o.world.refused = false;
        if (!d.empty()) ++bad, test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ":" + d);
    }
    std::printf("HdWin_MeetingMarks: %d marks, the last stack %d times, %d left to the original\n", marks, moved, kept);
    CHECK_EQ(bad, 0);
    CHECK(marks > 0 && moved > 0 && kept > 0);
}

namespace {
// The window behind HD's hooks: its update goes through HD's, as in the image.
struct MerchantBehind : sc::SellArtifactWindow {
    using sc::SellArtifactWindow::SellArtifactWindow;
    std::function<void(bool)> update;
    void Update(bool u) override {
        if (update) update(u);
        else WinAccess::UpdateOriginal(*this, u);
    }
};
}  // namespace

TEST(HdWin_Merchant) {
    WINDOWS_STAGE()(7106);
    auto& hd = h3::mod::Current().hd;
    std::map<std::string, int> seen;
    int bad = 0, cases = 0, sales = 0, fifths = 0;
    MerchantBehind* behind = nullptr;
    // Held for the test: both sides' windows show the same loaded pictures.
    for (const char* name : {"StatBar.pcx", "TPMrkAsS.pcx", "TPMrkB.def", "TPMrkBu1.def", "TPMrkBu2.def", "TPMrkBu5.def", "TPMrkSe1.pcx", "TPMrkSe3.pcx", "artifact.def", "hsbtns3.def", "hsbtns5.def", "iOk6432.def", "resource.def", "artslot.pcx", "TPMrkSe3.pcx"}) stage.Picture(name, std::strstr(name, ".pcx") == nullptr);
    uint8_t* const e = stage.image.image.Hero(0);
    const uint32_t kGlobals[] = {0x6aaaf8, 0x6aab34, 0x6aab18, 0x6aab28, 0x6aaae8, 0x6aab14, 0x6aaad8};
    const auto fields = [](h3::town::Market& m) { return std::array<int32_t*, 6>{&m.selected, &m.left, &m.rightAmount, &m.giveQuantity, &m.ratioInverted, &m.leftDenominated}; };
    const auto toImage = [&] {
        h3::town::Market& m = behind->m;
        const auto f = fields(m);
        for (size_t i = 0; i < f.size(); ++i) At<int32_t>(kGlobals[i]) = *f[i];
        At<int32_t>(kGlobals[6]) = m.backpackStart;
        herotest::WriteHero(e, o.game.heroes[0]);
        for (int k = 0; k < 7; ++k) At<int32_t>(stage.image.PlayerAt(0) + 0x9c + uint32_t(k) * 4) = o.game.players[0].resources[size_t(k)];
    };
    const auto fromImage = [&] {
        h3::town::Market& m = behind->m;
        const auto f = fields(m);
        for (size_t i = 0; i < f.size(); ++i) *f[i] = At<int32_t>(kGlobals[i]);
        m.backpackStart = uint8_t(At<int32_t>(kGlobals[6]));
        o.game.heroes[0] = herotest::ReadHero(e);
        for (int k = 0; k < 7; ++k) o.game.players[0].resources[size_t(k)] = At<int32_t>(stage.image.PlayerAt(0) + 0x9c + uint32_t(k) * 4);
    };
    // The image's widgets as the port behind HD has them; those HD added stay.
    const auto widgets = [&] {
        auto& list = stage.List();
        for (size_t i = 0; i < behind->widgets.size(); ++i) {
            const uint32_t vt = list[i]->raw[0];
            stage.Describe(*list[i], behind->widgets[i], nullptr);
            list[i]->raw[0] = vt;
        }
    };
    FakeHook updateHook(stage.traps, stage.traps.Thunk(1, Conv::Callee, [&](const Call& c) {
        fromImage();
        WinAccess::UpdateOriginal(*behind, (c.A(0) & 0xff) != 0);
        toImage(), widgets();
        return 0u;
    }));
    const auto update = [&](bool u) { RunStd(kMerchantUpdateRva, {U(&updateHook), U(stage.window.data()), uint32_t(u)}); };
    FakeHook hook(stage.traps, stage.traps.Thunk(1, Conv::Callee, [&](const Call& c) {
        fromImage();
        const int ret = stage.OnMessage(c.A(0), [&](Message& m) { return WinAccess::Original(*behind, m); });
        toImage();
        return uint32_t(ret);
    }));
    // The whole chain of windowHandler 0x5ee360 as HD's process has it: SoD_SP's FixResourcesOverflow outside, HD.SoD's
    // wheel (bit 1) and its sale (bit 2) inside.
    constexpr uint32_t kMerchantMain = 0x5ee360, kSodSpHandlerRva = 0xe3d0;
    constexpr int kOverflowOption = 5;
    const std::vector<std::string> owners = hd::ChainOwners(kMerchantMain);
    CHECK(owners == (std::vector<std::string>{"SoD_SP", "HD.SoD", "HD.SoD"}));
    HMODULE const sodSp = GetModuleHandleA("SoD_SP.dll");
    uint8_t* const overflow = hdopt::SodSpOption(kOverflowOption);
    CHECK(sodSp && overflow);
    if (!sodSp || !overflow) return;
    const uint8_t overflowBefore = *overflow;
    const bool loadedBefore = h3::mod::Current().sodsp.loaded, fixBefore = h3::mod::Current().sodsp.fixResourcesOverflow;
    const auto chained = [&](uint32_t handler, FakeHook& next) {
        return stage.traps.Thunk(1, Conv::Callee, [handler, &next](const Call& c) { return RunStd(handler, {U(&next), c.ecx, c.A(0)}); });
    };
    FakeHook wheelHook(stage.traps, chained(kMerchantHandlerRva, hook));
    FakeHook sodSpHook(stage.traps, chained(kMerchantWheelRva, wheelHook));
    int wheels = 0, stopped = 0;
    std::mt19937 extra(0x5ee360);  // (its own stream)
    FakeHook ctorHook(stage.traps, stage.traps.Thunk(2, Conv::Callee, [&](const Call& c) { return c.ecx; }));
    FakeHook dtorHook(stage.traps, stage.traps.Thunk(1, Conv::Callee, [&](const Call&) { return 0u; }));
    stage.traps.Add(0x5ec280, 1, Conv::Callee, [&](const Call& c) { return update((c.A(0) & 0xff) != 0), 0u; });
    stage.traps.Add(0x5eeac0, 1, Conv::Callee, [&](const Call& c) { return behind->SetRolloverText(c.I(0)), 0u; });
    stage.traps.Add(0x602920, 1, Conv::Callee, [&](const Call& c) {
        return uint32_t(stage.OnMessage(c.A(0), [&](Message& m) { return o.st.wm->ConvertToHover(m); }));
    });
    const int n = test::Cases(1000);
    for (int c = 0; c < n && bad < 6; ++c) {
        RandomGame(r, o, 0);
        DressHero(r, o, 0, 0, 2, r() % 2 != 0);
        HeroState& h = o.game.heroes[0];
        if (r() % 4) h.bodyArtifacts[18] = {int32_t(r() % 5 ? 60 + r() % 40 : 1), int32_t(r() % 60)};
        if (r() % 4) h.bodyArtifacts[9] = {int32_t(r() % 5 ? 60 + r() % 40 : 1), int32_t(r() % 60)};
        for (int k = 0; k < 7; ++k) o.game.players[0].resources[size_t(k)] = int32_t(r() % 900);
        const bool fixed = extra() % 2 != 0;
        if (extra() % 3 == 0)  // a sale may pass 2^31 - 1
            for (int32_t& n : o.game.players[0].resources) n = 0x7fffffff - int32_t(extra() % 3);
        *overflow = fixed;
        h3::mod::Current().sodsp.loaded = true, h3::mod::Current().sodsp.fixResourcesOverflow = fixed;
        Locals(o, 0, 0);
        stage.Scrolls(r() % 2 != 0);
        stage.image.Start(0, 0, 0);
        Contexts ctx(o, 0, 0);
        h3::town::Market start = ctx.market;
        start.window = h3::town::kSellArtifactWindow, start.source = h3::town::kMarketplace;
        start.hero = 0, start.count = 1 + int32_t(r() % 10), start.leftDenominated = 1;
        std::string d;
        std::vector<Message> script;
        for (int k = 2 + int(r() % 7); k > 0; --k) {
            Message m;
            const uint32_t t = r() % 14;
            m.id = 0x200;
            if (t < 2) m.codeX = 12, m.codeY = 0x467;
            else if (t < 5) m.codeX = 12, m.codeY = 0x6b + int(r() % 23);
            else if (t == 5) m.codeX = 12, m.codeY = 0x74;
            else if (t < 8) m.codeX = 12, m.codeY = 0x3f + int(r() % 7);
            else if (t < 10) m.codeX = 13, m.codeY = 5;
            else if (t == 10) m.codeX = 13, m.codeY = 0x82 + int(r() % 2);
            else if (t == 11) m.codeX = 14, m.qualifier = 0x200, m.codeY = r() % 2 ? 0x467 : 0x6b + int(r() % 18);
            else {
                m.id = 4;
                m.mouseX = r() % 2 ? 0x64 + 0x11 + int(r() % 0x30) : int(r() % 800), m.mouseY = r() % 2 ? 3 + 0x152 + int(r() % 0x30) : int(r() % 600);
            }
            script.push_back(m);
        }
        if (r() % 2) {  // a sale: a resource, an artifact, the deal
            const int first = int(r() % (script.size() + 1));
            const int artifact = r() % 3 == 0 ? 0x467 : r() % 2 ? 0x74 : 0x6b + 18 + int(r() % 5);
            int at = first;
            for (const auto& [code, id] : {std::pair<int, int>{12, 0x3f + int(r() % 7)}, {12, artifact}, {13, 5}}) {
                Message m;
                m.id = 0x200, m.codeX = code, m.codeY = id;
                script.insert(script.begin() + at++, m);
            }
        }
        for (int k = int(extra() % 4); k > 0; --k) {
            Message m;
            m.id = h3::ui::kMsgHdWheel, m.codeX = extra() % 2 ? 1 + int(extra() % 3) : -1 - int(extra() % 3);
            m.codeY = int(extra() % 200), m.qualifier = int(extra() % 8), m.mouseX = int(extra() % 800), m.mouseY = int(extra() % 600);
            script.insert(script.begin() + ptrdiff_t(extra() % (script.size() + 1)), m);
        }
        const GameCase game = Save(o.game);
        ++cases;
        h3::town::Market mHd = start, m = start;
        std::vector<std::string> hdLog, log;
        const auto line = [&](const h3::town::Market& mk, h3::ui::Window& w) {
            return "selected " + std::to_string(mk.selected) + " left " + std::to_string(mk.left) + " amount " + std::to_string(mk.rightAmount) + " start " +
                   std::to_string(mk.backpackStart) + " " + HeroText(o.game.heroes[0]) + " status " +
                   static_cast<h3::ui::TextWidget*>(w.GetWidget(147))->text;
        };
        std::vector<Outside> hdOut;
        std::vector<std::vector<std::string>> hdLists;
        std::vector<bool> hdFifth;
        std::vector<int32_t> hdMoney;
        {
            // 0x010356b0: the backpack first.
            herotest::WriteHero(e, o.game.heroes[0]);
            At<uint32_t>(kMkHero) = U(e);
            RunStd(kMerchantCompactRva, {U(&ctorHook), U(stage.window.data()), 0, 0});
            o.game.heroes[0] = herotest::ReadHero(e);
            hd.artMerchant = false;
            MerchantBehind w(o.world, mHd, ctx.mw);
            hd.artMerchant = true;
            behind = &w, g_base = &w;
            o.st.wm->AddWindow(&w, -1, false);
            stage.Mirror(w);
            At<uint32_t>(0x6aab30) = U(stage.window.data());
            stage.window[0x60 / 4] = uint32_t(-1);
            HdAt(kFifthRva) = 0;
            toImage();
            RunStd(kMerchantCtorRva, {U(&ctorHook), U(stage.window.data()), 0, 0});
            w.update = [&](bool u) { toImage(), update(u), fromImage(); };
            update(false);
            for (size_t i = 0; i < script.size();) {
                const Message msg = script[i];
                // What a player can click: a widget that takes messages.
                const FakeWidget* target = msg.id != 0x200 ? nullptr : stage.Find(U(stage.window.data()), msg.codeY);
                if (msg.id == 0x200 && (!target || !(target->status & 2) || !target->enabled ||
                                    (w.GetWidget(msg.codeY) && w.GetWidget(msg.codeY)->status & h3::ui::kStDimmed))) {
                    script.erase(script.begin() + ptrdiff_t(i));
                    continue;
                }
                ++i;
                BeginSide(stage, {}, {});
                RawMessage raw(msg);
                RunStd(U(sodSp) + kSodSpHandlerRva - U(HdSod()), {U(&sodSpHook), U(stage.window.data()), U(raw.v)});
                fromImage();
                hdOut.push_back(EndSide(stage));
                hdLog.push_back(line(mHd, w));
                hdFifth.push_back(HdAt(kFifthRva) != 0);
                // (the status line's text: the port's behind HD)
                stage.Find(U(stage.window.data()), 147)->text = static_cast<h3::ui::TextWidget*>(w.GetWidget(147))->text;
                std::vector<std::string> list;
                for (FakeWidget* f : stage.List()) list.push_back(stage.Line(*f, true));
                hdLists.push_back(std::move(list));
            }
            RunStd(kMerchantDtorRva, {U(&dtorHook), U(stage.window.data()), 0});
            fromImage();
            hdMoney.assign(o.game.players[0].resources.begin(), o.game.players[0].resources.end());
            w.update = nullptr;
            o.st.wm->RemoveWindow(&w);
        }
        stage.ours = nullptr, behind = nullptr;
        Load(o.game, game);
        {
            sc::SellArtifactWindow::HdCompact(m, o.world);
            auto w = std::make_unique<sc::SellArtifactWindow>(o.world, m, ctx.mw);
            g_base = w.get();
            o.st.wm->AddWindow(w.get(), -1, false);
            w->Update(false);
            for (size_t i = 0; i < script.size() && d.empty(); ++i) {
                BeginSide(stage, {}, {});
                Message msg = script[i];
                const int32_t gold = o.game.players[0].resources[0] + o.game.players[0].resources[6];
                const auto money = o.game.players[0].resources;
                w->WindowHandler(msg);
                sales += script[i].codeX == 13 && script[i].codeY == 5 && gold != o.game.players[0].resources[0] + o.game.players[0].resources[6];
                if (fixed && script[i].codeX == 13 && script[i].codeY == 5)
                    for (size_t k = 0; k < money.size(); ++k) stopped += money[k] != o.game.players[0].resources[k] && o.game.players[0].resources[k] == 0x7fffffff;
                const Outside out = EndSide(stage);
                const std::string at = " step " + std::to_string(i) + " id " + std::to_string(script[i].codeY) + " code " + std::to_string(script[i].codeX);
                if (const std::string x = out.Diff(hdOut[i]); !x.empty()) d += at + x;
                if (const std::string x = line(m, *w); x != hdLog[i]) d += at + "\n    ours " + x + "\n    HD   " + hdLog[i];
                if (WinAccess::Fifth(*w) != hdFifth[i]) d += at + " fifth";
                fifths += WinAccess::Fifth(*w);
                if (hdLists[i].size() != w->widgets.size()) d += at + " widgets";
                for (size_t k = 0; k < hdLists[i].size() && k < w->widgets.size() && d.empty(); ++k) {
                    FakeWidget mine;
                    stage.Describe(mine, w->widgets[k], nullptr);
                    const std::string got = stage.Line(mine, true);
                    if (got != hdLists[i][k]) d += at + "\n    HD " + hdLists[i][k] + "\n    ours " + got;
                }
                wheels += script[i].id == h3::ui::kMsgHdWheel;
                ++seen[script[i].id == h3::ui::kMsgHdWheel ? "wheel" : script[i].id == 4 ? "hover" : script[i].codeX == 14 ? "right" : script[i].codeX == 13 ? "release" : "click"];
            }
            o.st.wm->RemoveWindow(w.get());
            w.reset();
            if (d.empty()) {
                SameHeroes(stage, d, {0});
                if (!std::equal(hdMoney.begin(), hdMoney.end(), o.game.players[0].resources.begin())) d += " resources";
            }
        }
        g_base = nullptr;
        if (o.world.refused) d += " refused at " + std::to_string(o.world.refusedAt), o.world.refused = false;
        if (!d.empty()) {
            d += "\n    steps";
            for (size_t i = 0; i < script.size() && i < hdLog.size(); ++i)
                d += " " + std::to_string(script[i].codeX) + "/" + std::to_string(script[i].codeY) + " (" + hdLog[i].substr(0, hdLog[i].find(" worn")) + ")";
            ++bad, test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ":" + d);
        }
    }
    *overflow = overflowBefore;
    h3::mod::Current().sodsp.loaded = loadedBefore, h3::mod::Current().sodsp.fixResourcesOverflow = fixBefore;
    std::printf("HdWin_Merchant: %d visits, %d sales, %d stopped at 2^31 - 1, the fifth artifact chosen after %d steps;", cases, sales, stopped, fifths);
    for (const auto& [name, times] : seen) std::printf(" %s %d,", name.c_str(), times);
    std::printf("\n");
    CHECK_EQ(bad, 0);
    CHECK(sales > 0 && fifths > 0 && wheels > 0 && stopped > 0);
}

TEST(HdWin_LevelUp) {
    WINDOWS_STAGE()(7107);
    RandomGame(r, o, 0);
    DressHero(r, o, 0, 0, 2, false);
    Locals(o, 0, 0);
    stage.image.Start(0, 0, 0);
    stage.traps.Add(0x4f8970, 0, Conv::Callee, [&](const Call&) { return stage.keys.clock; });
    stage.traps.Add(HdCode(0xca1e0), 2, Conv::Callee, [](const Call&) { return 0u; });
    sc::LevelUpWindow* behind = nullptr;
    FakeHook hook(stage.traps, stage.traps.Thunk(1, Conv::Callee, [&](const Call& c) {
        return uint32_t(stage.OnMessage(c.A(0), [&](Message& m) { return behind->WindowHandlerOriginal(m); }));
    }));
    FakeHook ctorHook(stage.traps, stage.traps.Thunk(4, Conv::Callee, [](const Call& c) { return c.ecx; }));
    int bad = 0, doubles = 0, portraits = 0;
    const int n = test::Cases(800);
    stage.keys.clock = 100000;
    At<uint32_t>(0x699684) = U(stage.window.data());  // the window
    for (int c = -1; c < n && bad < 6; ++c) {
        sc::LevelUpWindow w0(o.world, o.game.heroes[0], 0, 3, 6, 0), w1(o.world, o.game.heroes[0], 0, 3, 6, 0);
        behind = &w0;
        stage.Mirror(w0);
        RunStd(kLevelCtorRva, {U(&ctorHook), U(stage.window.data()), U(stage.image.image.Hero(0)), 0, 3, 6});
        for (int k = 0; k < 8; ++k) {
            // Two clicks far apart first (c == -1): both sides' last click is this one then, whatever was before.
            stage.keys.clock += c < 0 ? 1000 : r() % 2 ? 1 + r() % 299 : r() % 3 == 0 ? 300 : 290 + r() % 400;
            Message msg;
            msg.id = r() % 12 || c < 0 ? 0x200 : 1;
            msg.codeX = c < 0 || r() % 3 ? 12 : r() % 2 ? 14 : 13;
            msg.codeY = c < 0 || r() % 3 ? 0x7da + int(r() % 4) : r() % 2 ? 0x7d1 : 0x7d0 + int(r() % 20);
            if (msg.codeX == 14) msg.qualifier = 0x200;
            BeginSide(stage, {}, {});
            stage.ours = &w0;
            RawMessage raw(msg);
            const int32_t want = int32_t(RunStd(kLevelHandlerRva, {U(&hook), U(stage.window.data()), U(raw.v)}));
            const Outside hdOut = EndSide(stage);
            BeginSide(stage, {}, {});
            Message mine = msg;
            const int got = w1.WindowHandler(mine);
            const Outside out = EndSide(stage);
            if (c < 0) continue;
            std::string d = out.Diff(hdOut);
            const Message back = raw.Back(msg);
            if (got != want) d += " returns " + std::to_string(got) + " HD " + std::to_string(want);
            if (MsgText(back) != MsgText(mine)) d += " " + MsgText(mine) + " HD " + MsgText(back);
            if (w0.selected != w1.selected) d += " chosen";
            portraits += !out.calls.empty();
            const bool taken = msg.codeX == 12 && msg.codeY >= 0x7da && msg.codeY <= 0x7dd && got == 2;
            doubles += taken;
            if (!d.empty()) ++bad, test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " id " + std::to_string(msg.codeY) + ":" + d);
        }
    }
    stage.ours = nullptr;
    std::printf("HdWin_LevelUp: %d double clicks, %d clicks on the portrait\n", doubles, portraits);
    CHECK_EQ(bad, 0);
    CHECK(doubles > 0 && portraits > 0);
}

TEST(HdWin_CombatOptions) {
    WINDOWS_STAGE()(7108);
    std::vector<uint32_t> commands;
    int quits = 0, bad = 0, asked = 0, loads = 0;
    stage.traps.Add(HdCode(0x20cb0), 1, Conv::Callee, [&](const Call& c) { return commands.push_back(c.A(0)), 0u; });
    stage.traps.Add(HdCode(0x20c70), 2, Conv::Callee, [](const Call&) { return 0u; });
    stage.traps.Add(0x602a60, 1, Conv::Callee, [](const Call&) { return 0u; });
    stage.traps.Add(0x4f3d20, 0, Conv::Callee, [&](const Call&) { return ++quits, 0u; });
    bool original = false;
    FakeHook hook(stage.traps, stage.traps.Thunk(0, Conv::Callee, [&](const Call&) { return original = true, 0u; }));
    FakeHook mainHook(stage.traps, stage.traps.Thunk(1, Conv::Callee, [&](const Call&) { return original = true, 0u; }));
    // Help.txt's block of the system options as the image keeps it: the text, the right click's.
    constexpr uint32_t kSystemHelp = 0x6a75e8;
    constexpr int kSystemHelpRows = 5, kBlock = 5;
    for (int k = 0; k < kSystemHelpRows; ++k)
        for (int part = 0; part < 2; ++part) {
            uint32_t& at = At<uint32_t>(kSystemHelp + uint32_t(k * 8 + part * 4));
            stage.restore.Keep(&at);
            at = U(sc::HelpText(o.port->db.texts, kBlock, k, part != 0));
        }
    stage.image.Start(0, 0, 0);
    h3::game::Config config{};
    config.musicVolume = config.soundVolume = 5;
    config.walkSpeed[0] = config.walkSpeed[1] = 2;
    std::vector<std::string> dialogs;
    int answer = 0;
    h3::ui::CombatOptionsInputs in;
    in.config = &config, in.texts = &o.port->db.texts;
    in.question = [&](const char* text) { return dialogs.push_back(std::string("2 ") + text), answer == kYes; };
    for (int code : {12, 13, 14})
        for (int id : {500, 501, 502, 503, 201, 0x7802})
            for (int a : {int(kYes), 0x7806}) {
                answer = a;
                Message msg;
                msg.id = 0x200, msg.codeX = code, msg.codeY = id;
                BeginSide(stage, {}, {a});
                commands.clear(), dialogs.clear(), quits = 0, original = false;
                RawMessage raw(msg);
                RunStd(kOptionsHandlerRva, {U(&hook), U(raw.v)});
                h3::ui::CombatOptionsWindow w(o.st.ui, in);
                stage.keys.help.clear();
                msg.window = &w;
                h3::ui::CombatOptionsWindow::OptionsHandler(msg);
                std::vector<std::string> hdDialogs, mine = dialogs;
                for (const auto& x : stage.host.dialogs) hdDialogs.push_back(std::to_string(x.type) + " " + x.text);
                for (const auto& x : stage.keys.help) mine.push_back("4 " + x);
                std::string d;
                if (mine != hdDialogs) d += " dialogs " + std::to_string(mine.size()) + (mine.empty() ? "" : mine[0]) + " HD " + std::to_string(hdDialogs.size()) + (hdDialogs.empty() ? "" : hdDialogs[0]);
                const int want = commands.empty() ? -1 : int(commands[0]);
                if (w.leave != want) d += " leaves " + std::to_string(w.leave) + " HD " + std::to_string(want);
                if (w.quit != (quits != 0)) d += " quits";
                asked += !mine.empty();
                if (!d.empty()) ++bad, test::Fail(__FILE__, __LINE__, "code " + std::to_string(code) + " id " + std::to_string(id) + ":" + d);
            }

    // L in the battle itself.
    stage.Drawn(Stage::kLarge);
    At<uint32_t>(0x699420) = U(stage.combat.data());
    stage.combat[0x13d68] = 1;
    for (uint32_t rva : {0x116aecu, 0x116b30u}) stage.restore.Keep(&HdAt(rva)), HdAt(rva) = 0;
    h3::ui::CombatScreen scr;
    scr.combatShowIt = 0;
    h3::ui::CombatWindowWorld cw;
    cw.texts = &o.port->db.texts;
    h3::ui::CombatWindow window(o.st.ui, cw, false);
    h3::combat::Battle b;
    h3::ui::CombatView view(scr, b, o.port->db);
    h3::ui::CombatManagerWorld mw;
    mw.db = &o.port->db;
    mw.dialog = [&](const std::string& text, int32_t type) { return dialogs.push_back(std::to_string(type) + " " + text), answer; };
    h3::ui::CombatManager manager(o.st.ui, scr, view, window, b, mw);
    for (int id : {1, 2})
        for (int key : {0x26, 0x25, 0x27})
            for (int network : {0, 1})
                for (int a : {int(kYes), 0x7806}) {
                    answer = a;
                    Message msg;
                    msg.id = id, msg.codeX = key;
                    BeginSide(stage, {}, {a});
                    commands.clear(), dialogs.clear();
                    At<int32_t>(kRemote) = network, scr.remoteOn = network != 0;
                    RawMessage raw(msg);
                    RunStd(kBattleMainRva, {U(&mainHook), U(stage.combat.data()), U(raw.v)});
                    manager.leave = -1;
                    manager.HdLoadKey(msg);
                    std::vector<std::string> hdDialogs;
                    for (const auto& x : stage.host.dialogs) hdDialogs.push_back(std::to_string(x.type) + " " + x.text);
                    const int want = commands.empty() ? -1 : int(commands[0]);
                    loads += want != -1;
                    if (dialogs != hdDialogs || manager.leave != want)
                        ++bad, test::Fail(__FILE__, __LINE__, "key " + std::to_string(key) + " leaves " + std::to_string(manager.leave) + " HD " + std::to_string(want));
                }
    std::printf("HdWin_CombatOptions: %d questions and help texts, %d loads by the key\n", asked, loads);
    CHECK_EQ(bad, 0);
    CHECK(asked > 0 && loads > 0);
}

TEST(HdWin_Dwellings) {
    WINDOWS_STAGE()(7109);
    // The class is no longer overwritten; HD's hook then picks the picture by it.
    const uint8_t* at = reinterpret_cast<const uint8_t*>(uintptr_t(0x520da0));
    {
        const uint8_t own[3] = {0xc6, 0x00, 0x11};
        CHECK(std::memcmp(at, own, 3) == 0);  // the original's, the stand's patches are off
    }
    hd::UseHd();
    const uint8_t nops[3] = {0x90, 0x90, 0x90};
    CHECK(std::memcmp(at, nops, 3) == 0);
    hd::UseOriginal({});
    int bad = 0, multi = 0;
    const int n = test::Cases(400);
    for (int c = 0; c < n && bad < 6; ++c) {
        RandomGame(r, o, 0);
        Locals(o, 0, 0);
        auto& objects = o.game.map.map.objects;
        const auto saved = objects.dwellings;
        objects.dwellings.clear();
        std::vector<std::pair<int, int>> want;
        for (int k = 1 + int(r() % 6); k > 0; --k) {
            h3::map::Dwelling dw;
            dw.owner = r() % 6 ? 0 : 1;
            dw.type = decltype(dw.type)(r() % 2 ? 17 : 20);
            dw.subtype = decltype(dw.subtype)(dw.type == 20 ? r() % 2 : r() % 80);
            objects.dwellings.push_back(dw);
            if (dw.owner != 0) continue;
            uint8_t record[2] = {uint8_t(dw.type), uint8_t(dw.subtype)};
            uint32_t context[8] = {0, U(record), uint32_t(dw.subtype), 0, 0, 0, 0, 0};
            RunStd(kDwellingRva, {0, U(context)});
            const int picture = int(context[2]);
            multi += dw.type == 20;
            auto it = std::find_if(want.begin(), want.end(), [&](const auto& x) { return x.first == picture; });
            if (it == want.end()) want.push_back({picture, 1});
            else ++it->second;
        }
        sc::OverviewState s;
        Contexts ctx(o, 0, 0);
        sc::OverviewWorld ow;
        ow.screens = &o.world, ow.recruit = &ctx.rw, ow.state = &s;
        sc::Overview v(ow);
        sc::OverviewWindow w(v);
        std::vector<std::pair<int, int>> got;
        for (const auto& item : w.items)
            if (item.type < 'R') got.push_back({item.type, item.count});
        objects.dwellings = saved;
        if (got != want) {
            std::string d = "case " + std::to_string(c) + ": ours";
            for (const auto& x : got) d += " " + std::to_string(x.first) + "x" + std::to_string(x.second);
            d += " HD";
            for (const auto& x : want) d += " " + std::to_string(x.first) + "x" + std::to_string(x.second);
            ++bad, test::Fail(__FILE__, __LINE__, d);
        }
    }
    std::printf("HdWin_Dwellings: %d dwellings of several creatures\n", multi);
    CHECK_EQ(bad, 0);
    CHECK(multi > 0);
}
