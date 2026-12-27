// Block C4: the windows outside the town and the battle at HD's sizes (re/notes/hd_mod.md "Block C4"). Run on the
// stand copies with <UI.HiRezCore> = 1 (Reference/HD_Stand/game_c1_<size>); the size under test is the stand's own.
//   HdLayout_WindowPlaces   the hook of the windows' constructors (HD_SOD 0x01013b50) with the numbers the image's code
//                           pushes at each call, against our windows; the fields 800 x 600 HD wrote into them.
//   HdLayout_InfoBoxes      the y of the boxes about a hero (28 -> -1), from the image's code, against the boxes our
//                           screens open for every widget clicked.
//   HdLayout_MessageBoxes   normalDialog's layout (0x4f6410 with HD's hooks): the size, the text and the place of random
//                           boxes, the callers' places counted from the surface's corner.
//   HdLayout_Overview       the hooks of the kingdom overview's constructor and window handler (0x01012dd0, 0x01012f40).
//   HdLayout_Puzzle         the puzzle map's place and shadow (0x01013f90) and its pieces (0x010135e0).
//   HdLayout_MapPick        Dimension Door and Scuttle Boat: the hook of both handlers (0x01015b30).
//   HdLayout_Meeting        the hero meeting's type, pictures, whole redraws and the status line's update (0x01030490).
//   HdLayout_Videos         videoOpen's hook (0x010136e0).
#include "difftest/hd_town_stand.h"
#undef DialogBox

#include <fstream>
#include <functional>
#include <iterator>
#include <memory>

#include "h3/res/overlay.h"
#include "h3/ui/hd_pictures.h"
#include "h3/ui/layout.h"
#include "h3/ui/normal_dialog.h"
#include "h3/ui/screens/adventure_options.h"
#include "h3/ui/screens/hero_meeting.h"
#include "h3/ui/screens/hero_screen.h"
#include "h3/ui/screens/level_up.h"
#include "h3/ui/screens/map_pick.h"
#include "h3/ui/screens/overview.h"
#include "h3/ui/screens/puzzle_window.h"
#include "h3/ui/screens/quest_log.h"
#include "h3/ui/screens/quick_views.h"
#include "h3/ui/screens/skeleton_window.h"
#include "h3/ui/screens/spellbook.h"
#include "h3/ui/screens/system_options.h"
#include "h3/ui/screens/view_army.h"
#include "h3/ui/screens/view_world.h"

namespace {
using h3::ui::HdStatusLine;
using h3::ui::ScreenLayout;

constexpr uint32_t kPlaceRva = 0x13b50, kUpdateRva = 0x14060, kOverviewRva = 0x12dd0, kOverviewHandlerRva = 0x12f40,
                   kPuzzleRva = 0x13f90, kPieceRva = 0x135e0, kPickRva = 0x15b30, kRolloverRva = 0x30490, kVideoRva = 0x136e0;
constexpr uint32_t kGetWidget = 0x5ff5b0, kGetBitmap816 = 0x55aa10, kUpdateScreen = 0x603190, kDarken = 0x44e2c0,
                   kPopupHandler = 0x41b120, kSetPointer = 0x50cea0, kAdvManagerPtr = 0x6992b8;
constexpr int kNearTop = 28;  // the original's y of the boxes about a hero

ScreenLayout StandLayout() { return ScreenLayout::Of(*HdVar("HD.Rez.X"), *HdVar("HD.Rez.Y")); }
bool HiRez() { return HdSod() && *HdVar("HD.UI.HiRezCore") != 0; }

bool Same(const std::string& what, long long hd, long long ours) {
    if (hd == ours) return true;
    std::printf("  %s: HD %lld, ours %lld\n", what.c_str(), hd, ours);
    return false;
}
std::string Name(uint32_t p) {
    const char* s = reinterpret_cast<const char*>(uintptr_t(p));
    return p ? std::string(s, strnlen(s, 32)) : "";
}
std::string Hex(uint32_t v) {
    char b[16];
    std::snprintf(b, sizeof b, "0x%x", v);
    return b;
}
int32_t Code32(uint32_t at) {
    int32_t v;
    std::memcpy(&v, reinterpret_cast<const void*>(uintptr_t(at)), 4);
    return v;
}
int CodeU8(uint32_t at) { return *reinterpret_cast<const uint8_t*>(uintptr_t(at)); }
int Code8(uint32_t at) { return int8_t(CodeU8(at)); }
// The number a push instruction gives.
int Pushed(uint32_t at) { return CodeU8(at) == 0x6a ? Code8(at + 1) : Code32(at + 1); }
// HD's hook leaves a call into its own memory: the original calls the image.
bool Hooked(uint32_t at) { return CodeU8(at) == 0xe8 && at + 5 + uint32_t(Code32(at + 1)) > 0x700000; }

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

// Our screens over one random game: at the stand's size with HD's pictures, or (`original`) the original's 800x600.
struct Big {
    ScreenLayout layout = StandLayout();
    OursOnly* o = Ours();
    h3::res::FileOverlay files;
    h3::mod::Options saved = h3::mod::Current();
    std::unique_ptr<h3::ui::HdPictures> pictures;
    std::unique_ptr<Contexts> ctx;
    const h3::res::FileOverlay* savedOverlay = nullptr;
    int w0 = h3::ui::Layout().w, h0 = h3::ui::Layout().h;
    bool ok = false;
    explicit Big(bool original = false) {
        if (original) layout = ScreenLayout();
        h3::ui::SetLayout(layout.w, layout.h);
        h3::mod::Current().hd.commonFiles = true;
        if (!o) return;
        files.AddFolder(hd::HdDir() + "\\_HD3_Data\\Common");
        savedOverlay = o->st.ctx.overlay;
        o->st.ctx.overlay = &files;
        std::mt19937 r(6400);
        do RandomGame(r, *o, 0);
        while (o->game.towns[0].owner != 0);
        o->game.mapKind = 2;
        o->world.localPlayer = o->world.watchPlayer = o->world.currentPlayer = 0;
        o->world.townToView = -1;
        o->world.refused = false;
        ctx = std::make_unique<Contexts>(*o, 0, 0);
        if (!original) {
            pictures = h3::ui::HdPictures::Make(o->st.ctx, layout);
            o->st.ui.hd = pictures.get();
        }
        o->host.dialogs.clear();
        o->host.answers.clear();
        ok = original || pictures != nullptr;
    }
    ~Big() {
        if (o) o->st.ui.hd = nullptr;
        ctx.reset();
        pictures.reset();
        if (o) o->st.ctx.overlay = savedOverlay;
        h3::mod::Current() = saved;
        h3::ui::SetLayout(w0, h0);
    }
    // Two heroes of the local player: one wears a combination, the other all the parts of one.
    std::array<int, 2> TwoHeroes() {
        auto& g = o->game;
        g.players[0].heroes.fill(-1);
        g.players[0].heroCount = 2;
        const h3::game::HeroTables& t = o->port->heroTables;
        for (int id : {0, 1}) {
            h3::game::HeroState& h = g.heroes[size_t(id)];
            h = h3::game::HeroState();
            h.id = h.picture = uint8_t(id);
            h.owner = 0;
            h.level = 5;
            h.x = 5, h.y = 9;
            std::snprintf(h.name, sizeof h.name, "Hero%d", id);
            for (int k = 0; k < 4; ++k) h.armyTypes[k] = 10 + 3 * k + id, h.armyCounts[k] = 5 + k;
            g.players[0].heroes[size_t(id)] = id;
        }
        g.heroes[0].bodyArtifacts[0] = {t.combinations[0].id, -1};
        g.heroes[0].bodyArtifacts[9] = {7, -1};
        g.heroes[0].bodyArtifacts[17] = {0, -1};  // the spell book
        g.heroes[0].backpack[0] = {10, -1}, g.heroes[0].backpackCount = 1;
        int slot = 0;
        for (size_t a = 0; a < t.artifacts->size() && slot < 13; ++a)
            if ((*t.artifacts)[a].partOfCombo == 0) g.heroes[1].bodyArtifacts[slot++] = {int32_t(a), -1};
        return {0, 1};
    }
};

#define HD_WINDOWS_STAND()                                                   \
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");                             \
    if (!HiRez()) SKIP("a stand copy with <UI.HiRezCore> = 1 only");         \
    bool ok = true;                                                          \
    const ScreenLayout l = StandLayout()

Message WidgetEvent(int code, int id, uint32_t qualifier = 0) {
    Message m;
    m.id = h3::ui::kMsgWidget;
    m.codeX = code, m.codeY = id;
    m.qualifier = decltype(m.qualifier)(qualifier);
    return m;
}
}  // namespace

TEST(HdLayout_WindowPlaces) {
    HD_WINDOWS_STAND();
    Big big;
    if (!big.o) SKIP("no game data");
    CHECK(big.ok);
    if (!big.ok) return;
    OursOnly& o = *big.o;
    big.TwoHeroes();
    calltrap::Traps traps;
    int got[5] = {};
    FakeHook hook(traps, traps.Thunk(5, Conv::Callee, [&](const Call& c) {
        for (int k = 0; k < 5; ++k) got[k] = c.I(k);
        return c.ecx;
    }));
    alignas(4) uint8_t window[0x80] = {};
    int windows = 0;
    // `pushes`: the instructions that push the type, the height, the width, y and x (0: the caller's number).
    const auto place = [&](const char* name, uint32_t site, const std::array<uint32_t, 5>& pushes, const h3::ui::Window& w,
                           int callerX = 0, int callerY = 0) {
        const std::string n = std::string(name) + ": ";
        ok &= Same(n + "the site is hooked", Hooked(site), 1);
        const int x = pushes[4] ? Pushed(pushes[4]) : callerX, y = pushes[3] ? Pushed(pushes[3]) : callerY;
        RunStd(kPlaceRva, {U(&hook), U(window), uint32_t(x), uint32_t(y),
                           uint32_t(Pushed(pushes[2])), uint32_t(Pushed(pushes[1])), uint32_t(Pushed(pushes[0]))});
        ok &= Same(n + "x", got[0], l.centerX + w.x) & Same(n + "y", got[1], l.centerY + w.y);
        ok &= Same(n + "width", got[2], w.width) & Same(n + "height", got[3], w.height);
        ++windows;
        return got[4];
    };
    const auto popup = [&](const char* name, uint32_t site, const std::array<uint32_t, 5>& pushes, const h3::ui::Window& w,
                           int callerX = 0, int callerY = 0) {
        ok &= Same(std::string(name) + ": type", place(name, site, pushes, w, callerX, callerY), w.type);
    };
    int hover = -1;
    popup("adventure options", 0x405196, {0x40517e, 0x405180, 0x405185, 0x40518c, 0x40518e},
          sc::AdventureOptionsWindow(o.world, true, false, true, hover));
    sc::HeroScreenState hs;
    hs.currentHero = hs.heroId = hs.heroPosition = 0;
    popup("hero", 0x4de9b3, {0x4de99e, 0x4de9a0, 0x4de9a5, 0x4de9ac, 0x4de9ae}, sc::HeroScreenWindow(o.world, hs));
    popup("level up", 0x4f8f46, {0x4f8f2e, 0x4f8f30, 0x4f8f35, 0x4f8f3c, 0x4f8f3e},
          sc::LevelUpWindow(o.world, o.game.heroes[0], 0, 3, 6, 0));
    const h3::map::QuestTextContext quests{};
    const std::vector<std::string> seers;
    popup("quest log", 0x52ddd6, {0x52ddbe, 0x52ddc0, 0x52ddc5, 0x52ddcc, 0x52ddce},
          sc::QuestLogWindow(o.world, sc::QuestLogWorld{&quests, &seers}));
    const h3::town::ArmyRef army{o.game.heroes[0].armyTypes, o.game.heroes[0].armyCounts};
    popup("skeleton transformer", 0x5657a3, {0x56578e, 0x565790, 0x565795, 0x56579c, 0x56579e}, sc::SkeletonWindow(o.world, army));
    popup("spell book", 0x59c123, {0x59c10e, 0x59c110, 0x59c115, 0x59c11c, 0x59c11e},
          sc::SpellbookWindow(o.world, 0, nullptr, sc::kContextAdventure, -1));
    {
        h3::game::Config config{};  // the registry's defaults the window needs in range
        config.musicVolume = config.soundVolume = 5;
        config.walkSpeed[0] = config.walkSpeed[1] = 2;
        config.windowScrollSpeed = 1;
        sc::SystemOptionsWorld options;
        options.config = &config;
        popup("system options", 0x5b1ad6, {0x5b1abe, 0x5b1ac0, 0x5b1ac5, 0x5b1acc, 0x5b1ace}, sc::SystemOptionsWindow(o.world, options));
    }
    std::mt19937 r(6401);
    for (int k = 0; k < 20; ++k) {
        const int x = int(r() % 600), y = int(r() % 400);
        const sc::ViewArmyWindow creature(o.world, 5, x, y, true);
        const sc::ViewArmyWindow stack(o.world, army, 0, &o.game.heroes[0], nullptr, x, y, -1, false, true, false);
        popup("creature", 0x5f45e9, {0x5f45d3, 0x5f45d8, 0x5f45dd, 0, 0}, creature, x, y);
        popup("stack", 0x5f3f2c, {0x5f3f16, 0x5f3f1b, 0x5f3f20, 0, 0}, stack, x, y);
        // The battle's (0x5f3360) has the same numbers and the same hook: our three constructors share them too.
        popup("battle stack", 0x5f3739, {0x5f3723, 0x5f3728, 0x5f372d, 0, 0}, stack, x, y);
    }
    // The meeting: its type is HD's (the border and the shadow), ours has them in hdLook.
    const int heroes[2] = {0, 1};
    {
        const sc::SwapWindow meeting(o.world, heroes);
        ok &= Same("meeting: the site is hooked", Hooked(0x5aadc3), 1);
        RunStd(kPlaceRva, {U(&hook), U(window), 0, 0, uint32_t(Pushed(0x5aadb7)), uint32_t(Pushed(0x5aadb0)), uint32_t(Pushed(0x5aadae))});
        ok &= Same("meeting: x", got[0], l.centerX + meeting.x) & Same("meeting: y", got[1], l.centerY + meeting.y) &
              Same("meeting: width", got[2], meeting.width) & Same("meeting: height", got[3], meeting.height);
        ok &= Same("meeting: type", got[4] & (h3::ui::kHdBorder | h3::ui::kHdShadow), meeting.hdLook);
    }
    // The spells' windows cover the whole screen, as the View World window does.
    int32_t hoverX = 0, hoverY = 0;
    sc::MapPickWorld pick;
    pick.lastHoverX = &hoverX, pick.lastHoverY = &hoverY;
    for (auto [kind, at] : {std::pair{sc::MapPickWindow::kDimensionDoor, 0x491290u}, {sc::MapPickWindow::kSkuttleBoat, 0x491690u}}) {
        const sc::MapPickWindow w(o.world, pick, kind);
        ok &= Same("map pick: height", Pushed(at), w.height) & Same("map pick: width", Pushed(at + 5), w.width);
        ok &= Same("map pick: x, y", 0, w.x | w.y);
    }
    sc::ViewWorldHost host;
    const sc::ViewWorldWindow world(o.world, host, 0);
    for (uint32_t at : {0x5fc24au, 0x5fc324u}) ok &= Same("view world: height", Code32(at), world.height), ok &= Same("view world: width", Code32(at + 5), world.width);
    // The hero screen's look at another hero.
    const auto quick = sc::QuickHeroWindow::ScreenPlace(o.st.ui, false);
    ok &= Same("quick hero: x", Code32(0x4de5a1), l.centerX + quick.x) & Same("quick hero: y", Code32(0x4de5a8), l.centerY + quick.y);
    if (o.world.refused) std::printf("  a screen refused at line %d\n", int(o.world.refusedAt));
    CHECK(!o.world.refused);
    std::printf("HdLayout_WindowPlaces: %dx%d, %d windows\n", l.w, l.h, windows);
    CHECK(ok);
}

// calculateNormalDialogSize as the running HD has it, on records built as normalDialog builds them, against ours.
TEST(HdLayout_MessageBoxes) {
    HD_WINDOWS_STAND();
    uistand::Session session(false);
    uistand::Stand& st = session.st;
    CHECK(st.Ok());
    if (!st.Ok()) return;
    constexpr uistand::GogAddr kIconCtor = 0x4f6490, kIconDtor = 0x4f64c0, kIconSet = 0x4f4eb0, kCalculate = 0x4f5d80,
                               kMediumFont = 0x698a0c, kSmallFont = 0x698a08;
    // TNormalDialogInfo: the text (a string at +0), the place and size from +0x10, eight icons, the type.
    constexpr size_t kInfoBytes = 0x2a0, kPlaceAt = 0x10, kExpansionAt = 0x30, kIconsAt = 0x34, kIconBytes = 0x4c, kTypeAt = 0x294;
    struct Restore {
        h3::mod::Options options = h3::mod::Current();
        int w = h3::ui::Layout().w, h = h3::ui::Layout().h;
        ~Restore() {
            h3::mod::Current() = options;
            h3::ui::SetLayout(w, h);
        }
    } restore;
    h3::mod::Current().sodsp.loaded = GetModuleHandleA("SoD_SP.dll") != nullptr;
    h3::ui::SetLayout(l.w, l.h);
    h3::ui::SetHdLayout(true);
    void* const refMedium = uistand::Stand::RefGetFont("medfont.fnt");
    void* const refSmall = uistand::Stand::RefGetFont("smalfont.fnt");
    // The image reads its fonts from HD's folder for the Russian language on this exe; ours the same files.
    const auto font = [](const char* name) {
        std::ifstream file(hd::HdDir() + "\\_HD3_Data\\Common\\Rus.Fonts\\" + name, std::ios::binary);
        const std::vector<char> bytes{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
        return h3::res::Font::Parse(name, reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
    };
    const std::unique_ptr<h3::res::Font> medium = font("medfont.fnt"), small = font("smalfont.fnt");
    CHECK(refMedium && refSmall && medium && small);
    if (!refMedium || !refSmall || !medium || !small) return;
    static const char* const kWords[] = {"You", "find", "a", "small", "chest", "of", "gold", "and", "1500", "experience", "the"};
    static const int kTypes[] = {h3::ui::kMbOk, h3::ui::kMbYesNo, h3::ui::kMbPopup};
    // extendedDialog's hook sets the longest text for every box after it; the image's own extendedDialog is not run.
    constexpr uint32_t kExtendedRva = 0x3bd90;
    calltrap::Traps traps;
    FakeHook extended(traps, traps.Thunk(3, Conv::Callee, [](const Call&) { return 0u; }));
    const std::vector<std::pair<int32_t, int32_t>> noRewards, oneReward = {{6, 100}};
    std::mt19937 r(6402);
    int boxes = 0, placed = 0, tall = 0, extendeds = 0;
    const int cases = test::Cases(1200);
    for (int k = 0; k < cases && ok; ++k) {
        st.Reset(r());
        st.SetGlobal(kMediumFont, U(refMedium));
        st.SetGlobal(kSmallFont, U(refSmall));
        if (k == 0 || r() % 8 == 0) {
            const int kind = int(r() % 3);  // no list, an empty one, one reward
            uint32_t list[4] = {0, U(&oneReward), U(&oneReward) + (kind == 2 ? 8u : 0u), 0};
            RunStd(kExtendedRva, {U(&extended), U(""), kind == 0 ? 0u : U(list), uint32_t(-1), uint32_t(-1), 0});
            size_t from = 0;
            h3::ui::ExtendedDialogPage(st.ui, "", kind == 2 ? oneReward : noRewards, from, -1, -1, 0, *small, *medium, nullptr);
            ++extendeds;
        }
        std::string text;
        for (int words = r() % 6 == 0 ? 100 + int(r() % 400) : 1 + int(r() % 40); words > 0; --words)
            text += std::string(kWords[r() % std::size(kWords)]) + (r() % 12 == 0 ? "\n" : " ");
        const int type = kTypes[r() % std::size(kTypes)];
        const int x = r() % 3 == 0 ? -1 : int(r() % uint32_t(l.w)), y = r() % 3 == 0 ? -1 : int(r() % uint32_t(l.h));
        int resource[3], amount[3];
        for (int i = 0; i < 3; ++i) {
            resource[i] = r() % 3 == 0 ? int(r() % 7) : h3::ui::kResNone;
            amount[i] = resource[i] == h3::ui::kResNone ? 0 : 1 + int(r() % 9000);
        }
        std::vector<uint8_t> info(kInfoBytes, 0);
        std::vector<char> held(text.size() + 2, 0);  // the string's count byte before its text
        std::memcpy(held.data() + 1, text.data(), text.size());
        const char* const chars = held.data() + 1;
        const uint32_t length = uint32_t(text.size());
        std::memcpy(info.data() + 4, &chars, 4);
        std::memcpy(info.data() + 8, &length, 4);
        std::memcpy(info.data() + 12, &length, 4);
        const int32_t start[8] = {x, y, 256, 128, 20, 30, 0, 0};
        std::memcpy(info.data() + kPlaceAt, start, sizeof start);
        std::memcpy(info.data() + kTypeAt, &type, 4);
        for (int i = 0; i < 8; ++i) {
            void* const icon = info.data() + kIconsAt + kIconBytes * i;
            ref::CallThis<void*>(kIconCtor, icon);
            ref::CallThis<void>(kIconSet, icon, i < 3 ? resource[i] : -1, i < 3 ? amount[i] : -1);
        }
        h3::ui::NormalDialogInfo mine = h3::ui::MakeNormalDialogInfo(st.ui, text.c_str(), type, x, y, resource[0], amount[0], resource[1],
                                                                     amount[1], -1, 0, resource[2], amount[2], *small, nullptr);
        ref::CallFast<void>(kCalculate, static_cast<void*>(info.data()));
        h3::ui::CalculateNormalDialogSize(mine, *medium);
        int32_t hd[8];
        std::memcpy(hd, info.data() + kPlaceAt, sizeof hd);
        const std::string n = "box " + std::to_string(k) + " (type " + std::to_string(type) + ", asked at " + std::to_string(x) + ", " +
                              std::to_string(y) + "): ";
        const int left = mine.wholeScreen ? 0 : l.centerX, top = mine.wholeScreen ? 0 : l.centerY;
        ok &= Same(n + "x", hd[0], left + mine.x) & Same(n + "y", hd[1], top + mine.y);
        ok &= Same(n + "width", hd[2], mine.width) & Same(n + "height", hd[3], mine.height);
        ok &= Same(n + "text x", hd[4], mine.textX) & Same(n + "text y", hd[5], mine.textY);
        ok &= Same(n + "text width", hd[6], mine.textWidth) & Same(n + "text height", hd[7], mine.textHeight);
        for (int i = 0; i < 3; ++i) {
            if (resource[i] == h3::ui::kResNone) continue;
            int32_t icon[9];  // the frame, then the picture's and the caption's place and size (x, y, height, width)
            std::memcpy(icon, info.data() + kIconsAt + kIconBytes * i + 0x28, sizeof icon);
            const h3::ui::DialogIcon& o = mine.icons[i];
            const int ours[9] = {o.frame, o.spriteX, o.spriteY, o.spriteHeight, o.spriteWidth, o.textX, o.textY, o.textHeight, o.textWidth};
            for (int k9 = 0; k9 < 9; ++k9) ok &= Same(n + "icon " + std::to_string(i) + ", number " + std::to_string(k9), icon[k9], ours[k9]);
        }
        ok &= Same(n + "a scroll bar", info[kExpansionAt], mine.textExpansion);
        for (int i = 0; i < 8; ++i) ref::CallThis<void>(kIconDtor, static_cast<void*>(info.data() + kIconsAt + kIconBytes * i));
        ++boxes;
        placed += hd[0] == x || hd[1] == y;
        tall += mine.textExpansion;
    }
    std::printf("HdLayout_MessageBoxes: %dx%d, %d boxes, %d at the caller's place, %d with a scroll bar; the longest text set %d times\n", l.w,
                l.h, boxes, placed, tall, extendeds);
    CHECK(placed > 0 && tall > 0);
    CHECK(ok);
}

TEST(HdLayout_InfoBoxes) {
    HD_WINDOWS_STAND();
    if (!Ours()) SKIP("no game data");
    // hero::viewStat, viewArtifact (two), the combination's questions, the hero screen's four, the meeting's, the morale
    // and luck boxes, the overview's artifact.
    static const uint32_t kSites[] = {0x4d9c57, 0x4d9ccf, 0x4d9d49, 0x4d9ece, 0x4da0d2, 0x4dd8c1, 0x4ddf21, 0x4de35f, 0x4de3b0,
                                      0x5af97c, 0x4f3b55, 0x4f3cca, 0x51f602, 0x51f746};
    for (uint32_t at : kSites) ok &= Same(Hex(at) + ": a push", CodeU8(at - 1), 0x6a) & Same(Hex(at) + ": the middle", Code8(at), -1);
    // Every widget of the hero screen, the meeting and the overview clicked with both buttons: each box our screens
    // open, with its y.
    struct Box {
        std::string what;
        int y;
    };
    const auto boxes = [&](bool original) {
        std::vector<Box> all;
        Big big(original);
        if (!big.ok) return all;
        OursOnly& o = *big.o;
        big.TwoHeroes();
        const GameCase game = Save(o.game);
        const auto take = [&](const std::string& what) {
            for (const auto& d : o.host.dialogs) all.push_back({what, d.y});
            o.host.dialogs.clear();
        };
        const auto clicks = [&](const std::string& name, int from, int to, const std::function<void(Message&)>& run) {
            for (int id = from; id < to; ++id)
                for (bool right : {false, true}) {
                    Load(o.game, game);
                    Message m = WidgetEvent(right ? h3::ui::kEvRightSelect : h3::ui::kEvSelect, id, right ? uint32_t(h3::ui::kModRight) : 0);
                    run(m);
                    take(name + std::to_string(id) + (right ? " right" : " left"));
                }
        };
        for (int hero : {0, 1}) {
            clicks("hero " + std::to_string(hero) + " ", 0, 0x90, [&](Message& m) {
                sc::HeroScreenState hs;
                hs.currentHero = hs.heroId = hs.heroPosition = hero;
                sc::HeroScreenWindow w(o.world, hs);
                w.SetupHeroView();
                g_base = &w;
                w.WindowHandler(m);
            });
        }
        clicks("meeting ", 0, 0x90, [&](Message& m) {
            sc::HeroScreenState hs;
            sc::SwapManager swap(o.world, hs, 0, 1);
            swap.Open();
            g_base = swap.parent.get();
            swap.Main(m);
            swap.Close();
        });
        clicks("overview ", 200, 400, [&](Message& m) {
            sc::OverviewState s;
            s.itemCounts = {2, 1};
            s.itemCount = 2;
            s.heroIds = {0, 1};
            sc::OverviewWorld ow;
            ow.screens = &o.world, ow.recruit = &big.ctx->rw, ow.state = &s;
            sc::Overview v(ow);
            v.window = std::make_unique<sc::OverviewWindow>(v);
            g_base = v.window.get();
            v.SetupNewOverviewType(0, false);
            v.window->WindowHandler(m);
            v.SetupNewOverviewType(1, false);
        });
        g_base = nullptr;
        Load(o.game, game);
        h3::ui::screens::NormalDialogArgs a;
        if (o.world.MoraleInfoDialog(o.game.heroes[0], a)) all.push_back({"morale", a.y});
        if (o.world.LuckInfoDialog(o.game.heroes[0], a)) all.push_back({"luck", a.y});
        return all;
    };
    const std::vector<Box> at600 = boxes(true), here = boxes(false);
    ok &= Same("as many boxes", long(at600.size()), long(here.size()));
    std::map<std::string, int> moved;
    for (size_t i = 0; i < at600.size() && i < here.size(); ++i) {
        const bool nearTop = at600[i].y == kNearTop;
        const int want = nearTop ? Code8(0x4d9c57) : at600[i].y;
        ok &= at600[i].what == here[i].what && Same(here[i].what, want, here[i].y);
        if (nearTop) ++moved[at600[i].what.substr(0, at600[i].what.find(' '))];
    }
    for (const char* screen : {"hero", "meeting", "overview", "morale", "luck"}) {
        std::printf("  %s: %d boxes\n", screen, moved[screen]);
        ok &= moved[screen] > 0;
    }
    std::printf("HdLayout_InfoBoxes: %dx%d, %d boxes\n", l.w, l.h, int(here.size()));
    CHECK(ok);
}

TEST(HdLayout_Overview) {
    HD_WINDOWS_STAND();
    Big big;
    if (!big.o) SKIP("no game data");
    CHECK(big.ok);
    if (!big.ok) return;
    OursOnly& o = *big.o;
    big.TwoHeroes();
    sc::OverviewState s;
    s.heroIds = {0, 1}, s.itemCounts = {2, 1};
    sc::OverviewWorld ow;
    ow.screens = &o.world, ow.recruit = &big.ctx->rw, ow.state = &s;
    // The original's widgets: what the hook is given.
    struct Fake {
        std::array<uint32_t, 0x20> q{};
        int16_t* At() { return reinterpret_cast<int16_t*>(&q[0x18 / 4]); }
    };
    std::map<int, Fake> fakes;
    {
        const h3::ui::HdPictures* hd = o.st.ui.hd;
        h3::ui::SetLayout(800, 600);
        o.st.ui.hd = nullptr;
        sc::Overview v(ow);
        sc::OverviewWindow w(v);
        for (const h3::ui::Widget* wd : w.widgets) {
            if (wd->id < 0) continue;
            const int16_t at[4] = {int16_t(wd->x), int16_t(wd->y), int16_t(wd->width), int16_t(wd->height)};
            std::memcpy(fakes[wd->id].At(), at, 8);
        }
        o.st.ui.hd = hd;
        h3::ui::SetLayout(l.w, l.h);
        h3::ui::SetHdLayout(true);
    }
    sc::Overview v(ow);
    v.window = std::make_unique<sc::OverviewWindow>(v);
    sc::OverviewWindow& ours = *v.window;
    int compared = 0;
    {
        calltrap::Traps traps;
        std::vector<void*> vt(16, traps.Thunk(0, Conv::Callee, [](const Call&) { return 0u; }));
        std::array<uint32_t, 4> oldPicture{U(vt.data())};
        std::map<uint32_t, std::string> names;
        std::vector<std::unique_ptr<uint32_t>> made;
        for (auto& f : fakes) f.second.q[0x30 / 4] = U(oldPicture.data());
        traps.Add(kGetWidget, 1, Conv::Callee, [&](const Call& c) { return fakes.count(c.I(0)) ? U(fakes[c.I(0)].q.data()) : 0u; });
        traps.Add(kGetBitmap816, 0, Conv::Callee, [&](const Call& c) {
            made.push_back(std::make_unique<uint32_t>());
            names[U(made.back().get())] = Name(c.ecx);
            return U(made.back().get());
        });
        alignas(4) int32_t window[0x40] = {};
        window[0x28 / 4] = int32_t(U(fakes[0].q.data()));
        FakeHook hook(traps, traps.Thunk(0, Conv::Callee, [](const Call& c) { return c.ecx; }));
        RunStd(kOverviewRva, {U(&hook), U(window)});
        ok &= Same("x", window[0x18 / 4], l.centerX + ours.x) & Same("y", window[0x1c / 4], l.centerY + ours.y);
        const bool large = h3::ui::HdPictures::RoomForBorders(l);
        ok &= Same("type", window[0x10 / 4], large ? 0x9e : 0x24);
        ok &= Same("look", large ? 0x9e & (h3::ui::kHdBorder | h3::ui::kHdShadow | h3::ui::kHdQuietClose) : 0, large ? ours.hdLook & 0xff : 0);
        for (auto& [id, f] : fakes) {
            const h3::ui::Widget* w = ours.GetWidget(id);
            const std::string n = "widget " + std::to_string(id);
            ok &= Same(n, 1, w != nullptr);
            if (!w) continue;
            const int16_t* at = f.At();
            ok &= Same(n + " x", at[0], w->x) & Same(n + " y", at[1], w->y) & Same(n + " width", at[2], w->width) & Same(n + " height", at[3], w->height);
            ++compared;
        }
        if (large)
            for (int id : {0, int(sc::OverviewWindow::kStatusBar)}) {
                const std::string n = names[fakes[id].q[0x30 / 4]];
                const bool same = static_cast<h3::ui::BitmapBorder*>(ours.GetWidget(id))->image == o.st.ui.GetBitmap816(n.c_str());
                ok &= Same("the picture " + n, same && !n.empty(), 1);
            }
    }
    // The three redraws: the place on the canvas plus the centre.
    for (uint32_t at : {0x51ed75u, 0x521f0cu, 0x521f6fu}) ok &= Same(Hex(at) + ": hooked", Hooked(at), 1);
    std::mt19937 r(6402);
    {
        calltrap::Traps traps;
        int got[4] = {};
        FakeHook hook(traps, traps.Thunk(4, Conv::Callee, [&](const Call& c) {
            for (int k = 0; k < 4; ++k) got[k] = c.I(k);
            return 0u;
        }));
        const int flags[4] = {Pushed(0x51ed70), Pushed(0x51ed6e), Pushed(0x51ed6c), Pushed(0x51ed67)};
        const h3::ui::Widget* strip = ours.GetWidget(sc::OverviewWindow::kFlagBack);
        ok &= Same("the strip's x", flags[0], strip->x) & Same("the strip's y", flags[1], strip->y) &
              Same("the strip's width", flags[2], strip->width) & Same("the strip's height", flags[3], strip->height);
        RunStd(kUpdateRva, {U(&hook), 0, uint32_t(flags[0]), uint32_t(flags[1]), uint32_t(flags[2]), uint32_t(flags[3])});
        ok &= Same("the strip on the screen, x", got[0], l.centerX + strip->x) & Same("y", got[1], l.centerY + strip->y) &
              Same("width", got[2], strip->width) & Same("height", got[3], strip->height);
    }
    // The mouse: a move beside the window runs the popup's handler alone.
    int outside = 0, moves = 0;
    {
        calltrap::Traps traps;
        int originals = 0, popups = 0;
        FakeHook hook(traps, traps.Thunk(1, Conv::Callee, [&](const Call&) { return ++originals, 2u; }));
        traps.Add(kPopupHandler, 1, Conv::Callee, [&](const Call&) { return ++popups, 0u; });
        alignas(4) int32_t window[0x40] = {};
        window[0x18 / 4] = l.centerX, window[0x1c / 4] = l.centerY, window[0x20 / 4] = 800, window[0x24 / 4] = 600;
        auto* status = static_cast<h3::ui::TextWidget*>(ours.GetWidget(sc::OverviewWindow::kStatusText));
        std::vector<int> xs = {0, l.centerX - 1, l.centerX, l.centerX + 1, l.centerX + 799, l.centerX + 800, l.w - 1};
        std::vector<int> ys = {0, l.centerY - 1, l.centerY, l.centerY + 1, l.centerY + 599, l.centerY + 600, l.h - 1};
        for (int k = 0; k < 20; ++k) xs.push_back(int(r() % uint32_t(l.w))), ys.push_back(int(r() % uint32_t(l.h)));
        for (int x : xs)
            for (int y : ys) {
                if (x < 0 || y < 0 || x >= l.w || y >= l.h) continue;
                int32_t msg[8] = {4, 0, 0, 0, x, y, 0, 0};
                originals = popups = 0;
                RunStd(kOverviewHandlerRva, {U(&hook), U(window), U(msg)});
                ok &= Same("one handler", originals + popups, 1);
                Message m;
                m.id = h3::ui::kMsgMouseMove;
                m.codeX = m.mouseX = x - l.centerX, m.codeY = m.mouseY = y - l.centerY;
                static const char kUntouched[] = "untouched";
                status->SetText(kUntouched);
                // The popup's part gives 0, the overview's own takes the message.
                const bool ran = ours.WindowHandler(m) != 0;
                ok &= ran || Same("the status line keeps its text", 1, std::string(status->text) == kUntouched);
                ok &= Same("at " + std::to_string(x) + ", " + std::to_string(y), originals, ran);
                outside += !originals, ++moves;
            }
        ok &= Same("the mouse is let out", 1, ours.mouseOutside);
        for (int id : {0x200, 1, 0x40}) {
            int32_t msg[8] = {id, 0, 0, 0, 0, 0, 0, 0};
            originals = popups = 0;
            RunStd(kOverviewHandlerRva, {U(&hook), U(window), U(msg)});
            ok &= Same("other messages run the original", originals, 1);
        }
    }
    ok &= l.Original() || outside > 0;
    std::printf("HdLayout_Overview: %dx%d, %d widgets, %d moves, %d beside the window\n", l.w, l.h, compared, moves, outside);
    CHECK(ok);
}

TEST(HdLayout_Puzzle) {
    HD_WINDOWS_STAND();
    Big big;
    if (!big.o) SKIP("no game data");
    CHECK(big.ok);
    if (!big.ok) return;
    OursOnly& o = *big.o;
    // updatePuzzle's tables in the image: the order, x and y by puzzle and piece.
    h3::adv::PuzzleTables tables;
    const auto word = [](uint32_t at, size_t i) { return reinterpret_cast<const int16_t*>(uintptr_t(at))[i]; };
    for (size_t p = 0; p < h3::adv::kPuzzleCount; ++p)
        for (size_t i = 0; i < h3::adv::kPuzzlePieces; ++i) {
            tables.order[p][i] = word(0x681fb4, 48 * p + i);
            tables.x[p][i] = word(0x6818f4, 96 * p + i);
            tables.y[p][i] = word(0x681954, 96 * p + i);
        }
    calltrap::Traps traps;
    std::vector<std::array<int, 4>> shades;
    traps.Add(kDarken, 4, Conv::Callee, [&](const Call& c) { return shades.push_back({c.I(0), c.I(1), c.I(2), c.I(3)}), 0u; });
    int got[5] = {};
    FakeHook hook(traps, traps.Thunk(5, Conv::Callee, [&](const Call& c) {
        for (int k = 0; k < 5; ++k) got[k] = c.I(k);
        return c.ecx;
    }));
    alignas(4) uint8_t window[0x80] = {};
    ok &= Same("the constructor's call is hooked", Hooked(0x52c6f2), 1) & Same("the pieces' call is hooked", Hooked(0x52cc28), 1);
    // The constructor writes 0, 0, 800, 600 over the place after the call: HD jumps over it.
    ok &= Same("the place is kept", CodeU8(0x52c703), 0xeb) & Same("by a jump of", Code8(0x52c704), 0x12);
    // The shadow goes to the window manager's screen (+0x40).
    alignas(4) uint8_t wm[0x80] = {}, screen[0x80] = {};
    const uint32_t screenAt = U(screen), savedWm = At<uint32_t>(kWindowManager);
    std::memcpy(wm + 0x40, &screenAt, 4);
    At<uint32_t>(kWindowManager) = U(wm);
    RunStd(kPuzzleRva, {U(&hook), U(window), 0, 0, 800, 600, 0});
    At<uint32_t>(kWindowManager) = savedWm;
    int pieces = 0, cut = 0, blit[8] = {};
    FakeHook draw(traps, traps.Thunk(8, Conv::Callee, [&](const Call& c) {
        for (int k = 0; k < 8; ++k) blit[k] = c.I(k);
        return 0u;
    }));
    std::bitset<h3::adv::kPuzzlePieces> removed;
    for (int puzzle = 0; puzzle < h3::adv::kPuzzleCount; ++puzzle) {
        sc::PuzzleWindow ours(o.world, tables, removed, puzzle);
        if (puzzle == 0) {
            ok &= Same("whole-screen place", 1, ours.fullScreen);
            ok &= Same("x", got[0], ours.x) & Same("y", got[1], ours.y) & Same("width", got[2], ours.width) & Same("height", got[3], ours.height);
            ok &= Same("only a shadow", h3::ui::kHdShadow, ours.hdLook);
            // The shadow HD_SOD 0x01005880 draws, by our formula of it (WindowManager::HdShadow, HdMenu_Screens).
            const std::array<int, 4> want[4] = {{ours.x + ours.width, ours.y + 9, 7, ours.height - 9},
                                                {ours.x + ours.width, ours.y + 8, 8, ours.height - 8},
                                                {ours.x + 9, ours.y + ours.height, ours.width - 2, 7},
                                                {ours.x + 8, ours.y + ours.height, ours.width, 8}};
            ok &= Same("the shadow's parts", long(shades.size()), 4);
            for (size_t k = 0; k < shades.size() && k < 4; ++k)
                for (size_t j = 0; j < 4; ++j) ok &= Same("shadow " + std::to_string(k), shades[k][j], want[k][j]);
            const std::string picture = Name(uint32_t(Code32(0x52c7bf)));
            const auto* board = static_cast<h3::ui::BitmapBorder*>(ours.GetWidget(sc::PuzzleWindow::kBackground));
            ok &= Same("the board " + picture, board->image == o.st.ui.GetBitmap816(picture.c_str()), 1);
            ok &= Same("the board's height", Code32(0x52c7c9), board->height);
        }
        for (int piece = 0; piece < h3::adv::kPuzzlePieces; ++piece) {
            const h3::res::Pcx8Resource* p = ours.pieces[size_t(piece)];
            if (!p) continue;
            const int px = tables.x[size_t(puzzle)][size_t(piece)], py = tables.y[size_t(puzzle)][size_t(piece)];
            RunStd(kPieceRva, {U(&draw), 0, 0, 0, uint32_t(p->pcx.width), uint32_t(p->pcx.height), 0x1234, uint32_t(px), uint32_t(py), 1});
            const sc::PuzzleWindow::PieceBlit b = sc::PuzzleWindow::HdPiece(px, py, p->pcx.width, p->pcx.height);
            const std::string n = "piece " + std::to_string(puzzle) + "." + std::to_string(piece);
            ok &= Same(n + " from", 0, blit[0] | blit[1]) & Same(n + " x", blit[5], ours.x + b.x) & Same(n + " y", blit[6], ours.y + b.y) &
                  Same(n + " width", blit[2], b.w) & Same(n + " height", blit[3], b.h);
            ++pieces, cut += b.w != p->pcx.width || b.h != p->pcx.height;
        }
    }
    // Places at the board's edges the game's own pieces do not have.
    std::mt19937 r(6403);
    for (int k = 0; k < 500; ++k) {
        const int px = int(r() % 700) - 40, py = int(r() % 650) - 40, w = int(r() % 200), h = int(r() % 200);
        RunStd(kPieceRva, {U(&draw), 0, 0, 0, uint32_t(w), uint32_t(h), 0x1234, uint32_t(px), uint32_t(py), 1});
        const sc::PuzzleWindow::PieceBlit b = sc::PuzzleWindow::HdPiece(px, py, w, h);
        ok &= Same("random x", blit[5], l.PuzzleX() + b.x) & Same("random y", blit[6], l.PuzzleY() + b.y) & Same("random width", blit[2], b.w) &
              Same("random height", blit[3], b.h);
    }
    // The computer's guess of the grail: HD writes its view's centre cell there; ours reads the layout's
    // (Guess::Match; the guess itself with these constants: Diff_AiPuzzleGuess).
    ok &= Same("the guess's centre x in HD", Code8(0x52d882), l.viewCX) & Same("the guess's centre y in HD", Code8(0x52d89f), l.viewCY) &
          Same("the board's origin x in HD", Code8(0x4ce744), -l.viewCX) & Same("the board's origin y in HD", Code8(0x4ce762), -l.viewCY);
    std::printf("HdLayout_Puzzle: %dx%d, %d pieces, %d cut at the board's edge, 500 random\n", l.w, l.h, pieces, cut);
    CHECK(ok && pieces > 400);
}

TEST(HdLayout_MapPick) {
    HD_WINDOWS_STAND();
    Big big;
    if (!big.o) SKIP("no game data");
    CHECK(big.ok);
    if (!big.ok) return;
    OursOnly& o = *big.o;
    calltrap::Traps traps;
    std::vector<int> pointers;
    int originals = 0;
    FakeHook hook(traps, traps.Thunk(1, Conv::Callee, [&](const Call&) { return ++originals, 1u; }));
    traps.Add(kSetPointer, 2, Conv::Callee, [&](const Call& c) { return pointers.push_back(c.I(0) | c.I(1) << 16), 0u; });
    std::vector<uint8_t> adv(0x400, 0);
    const uint32_t savedAdv = At<uint32_t>(kAdvManagerPtr);
    At<uint32_t>(kAdvManagerPtr) = U(adv.data());
    int32_t& hdX = *reinterpret_cast<int32_t*>(&adv[0xec]);
    int32_t& hdY = *reinterpret_cast<int32_t*>(&adv[0xf0]);
    int32_t hoverX = 0, hoverY = 0;
    uint32_t timer = 0;
    int runs = 0;
    sc::MapPickWorld pick;
    pick.mapX = pick.mapY = 8;
    pick.mapWidth = 592 + l.dx, pick.mapHeight = 544 + l.dy;
    pick.lastHoverX = &hoverX, pick.lastHoverY = &hoverY;
    pick.cellsWide = pick.cellsHigh = kEdge;
    pick.body = &o.game.map.map.body;
    pick.animationTimer = &timer;  // always past: the original's part redraws the map each time it runs
    pick.completeDraw = [&] { ++runs; };
    std::mt19937 r(6404);
    int inside = 0, left = 0, messages = 0;
    for (auto [kind, at] : {std::pair{sc::MapPickWindow::kDimensionDoor, 0x491480u}, {sc::MapPickWindow::kSkuttleBoat, 0x491880u}}) {
        ok &= Same(Hex(at) + ": hooked", CodeU8(at), 0xe9);
        // The spell in the image, its window a stand-in: HD shows the reach while the window is there.
        {
            const bool door = kind == sc::MapPickWindow::kDimensionDoor;
            // The tournament module stands at Dimension Door's entry and refuses the spell by its own rules: out of scope.
            const uistand::BytePatch noTournament(0x41d210, {0x55, 0x8b, 0xec, 0x6a, 0xff});  // the original's bytes
            int32_t* rect = HdVar("HD.DimDoor.ShowRect");
            *rect = 0;
            int inside = -1, windows = 0;
            std::vector<uint8_t> game(0x60000, 0), player(0x168, 0), wm(0x100, 0), text(0x4000, 0), spells(0x3000, 0);
            const uint32_t table[9] = {0, 0, 0, 0, 0, 0, 0, 0, U(text.data())};
            const int32_t movement = 1500;
            std::memcpy(&game[0x21620 + 0x4d], &movement, 4);  // hero 0, the player's current one
            calltrap::Traps spell;
            for (uint32_t f : {door ? 0x491270u : 0x491670u, door ? 0x491410u : 0x491810u})
                spell.Add(f, 0, Conv::Callee, [&](const Call& c) { return ++windows, c.ecx; });
            spell.Add(0x5ffa20, 1, Conv::Callee, [&](const Call&) { return inside = *rect, 0u; });
            spell.Add(0x4f6c00, 10, Conv::Callee, [](const Call&) { return 0u; });  // normalDialog: nothing was chosen
            spell.Add(0x4e5210, 0, Conv::Callee, [](const Call&) { return 0u; });   // the ground's special terrain
            spell.Add(0x4e52f0, 2, Conv::Callee, [](const Call&) { return 3u; });   // the spell's level
            spell.Add(0x4136f0, 5, Conv::Callee, [](const Call&) { return 0u; });   // the radar
            std::vector<std::pair<uint32_t, uint32_t>> saved;
            for (auto [p, v] : {std::pair{0x699538u, U(game.data())}, {0x69ccfcu, U(player.data())}, {uint32_t(kWindowManager), U(wm.data())},
                                {0x6a5dc4u, U(table)}, {0x687fa8u, U(spells.data())}})
                saved.push_back({p, At<uint32_t>(p)}), At<uint32_t>(p) = v;
            // The casts of the day (hero +0x10d) below the spell's fourth effect number.
            const int32_t casts = 4;
            std::memcpy(&spells[0x440 + 0x34 + 4 * 3], &casts, 4);
            ref::CallThis<void>(door ? 0x41d210u : 0x41cf70u, static_cast<void*>(adv.data()), 3);
            for (auto [p, v] : saved) At<uint32_t>(p) = v;
            h3::mod::HdDimDoorRect() = false;
            ok &= Same("the spell's window made and gone", windows, 2);
            {
                sc::MapPickWindow window(o.world, pick, kind);
                ok &= Same("the reach shown in the window", inside, h3::mod::HdDimDoorRect());
            }
            ok &= Same("the reach shown after it", *rect, h3::mod::HdDimDoorRect());
        }
        sc::MapPickWindow w(o.world, pick, kind);
        for (int k = 0; k < 6000 && ok; ++k) {
            // The first move is inside: both sides remember it.
            const int shape = int(r() % 10);
            Message m;
            m.id = k == 0 || shape < 6 ? int(h3::ui::kMsgMouseMove) : shape < 9 ? int(h3::ui::kMsgWidget) : int(h3::ui::kMsgKeyUp);
            if (m.id == h3::ui::kMsgWidget) m.codeX = r() % 3 ? int(h3::ui::kEvSelect) : int(h3::ui::kEvDeselect), m.codeY = 0;
            // Half of the places around the rectangle's edges.
            const int32_t *x0 = HdVar("HD.DimDoor.CX0"), *x1 = HdVar("HD.DimDoor.CX1"), *y0 = HdVar("HD.DimDoor.CY0"), *y1 = HdVar("HD.DimDoor.CY1");
            m.mouseX = r() % 2 ? int(r() % uint32_t(l.w)) : (r() % 2 ? *x0 : *x1) * 32 + int(r() % 96) - 32;
            m.mouseY = r() % 2 ? int(r() % uint32_t(l.h)) : (r() % 2 ? *y0 : *y1) * 32 + int(r() % 96) - 32;
            if (k == 0) m.mouseX = l.w / 2, m.mouseY = l.h / 2;
            int32_t msg[8] = {m.id, m.codeX, m.codeY, 0, m.mouseX, m.mouseY, 0, 0};
            const int sentinel = 5 + k % 3;
            hdX = hdY = hoverX = hoverY = sentinel;
            pointers.clear(), originals = 0;
            const int32_t hdReturn = int32_t(RunStd(kPickRva, {U(&hook), U(adv.data()), U(msg)}));
            o.st.host.pointers.clear(), runs = 0;
            o.st.wm->dialogReturn = -7;
            const int ours = w.WindowHandler(m);
            const std::string n = "message " + std::to_string(k) + " at " + std::to_string(msg[4]) + ", " + std::to_string(msg[5]);
            ok &= Same(n + ": the original runs", originals, runs);
            if (originals) {
                ++inside;
            } else {
                ok &= Same(n + ": returned", hdReturn, ours) & Same(n + ": hover x", hdX, hoverX) & Same(n + ": hover y", hdY, hoverY);
                ok &= Same(n + ": the dialog's return kept", -7, o.st.wm->dialogReturn);
                ok &= Same(n + ": pointers", long(pointers.size()), long(o.st.host.pointers.size()));
                if (pointers.size() == 1 && o.st.host.pointers.size() == 1) ok &= Same(n + ": pointer", pointers[0], o.st.host.pointers[0]), ++left;
            }
            ++messages;
        }
    }
    At<uint32_t>(kAdvManagerPtr) = savedAdv;
    std::printf("HdLayout_MapPick: %dx%d, %d messages, %d inside, the rectangle left %d times\n", l.w, l.h, messages, inside, left);
    CHECK(ok && inside > 100 && left > 100);
}

TEST(HdLayout_Meeting) {
    HD_WINDOWS_STAND();
    Big big;
    if (!big.o) SKIP("no game data");
    CHECK(big.ok);
    if (!big.ok) return;
    OursOnly& o = *big.o;
    big.TwoHeroes();
    sc::HeroScreenState hs;
    sc::SwapManager swap(o.world, hs, 0, 1);
    swap.Open();
    // The room's picture and the status line's; the whole redraws (ours redraws its canvas, the border stays).
    static const uint32_t kRedraws[] = {0x5aed73, 0x5afa3b, 0x5b040b, 0x5b093c, 0x5b0987, 0x5b0a21, 0x5b14e9, 0x5b1535, 0x5b157c};
    for (uint32_t at : kRedraws) ok &= Same(Hex(at) + ": height", Code32(at), l.h) & Same(Hex(at + 5) + ": width", Code32(at + 5), l.w);
    ok &= Same("the status line's picture, 0x5aaf39", Name(uint32_t(Code32(0x5aaf39))) == "hd_tstat.pcx", 1);
    ok &= Same("the status line's picture, 0x5ae531", Name(uint32_t(Code32(0x5ae531))) == "hd_tstat.pcx", 1);
    auto* text = swap.parent->GetWidget(0x7a);
    ok &= Same("the status line", 1, text != nullptr);
    CHECK(text != nullptr);
    if (!text) return;
    {
        int withPicture = 0;
        for (const h3::ui::Widget* wd : swap.parent->widgets)
            if (const auto* b = dynamic_cast<const h3::ui::BitmapBorder*>(wd))
                withPicture += b->y == HdStatusLine::kY && b->image == o.st.ui.GetBitmap816("hd_tstat.pcx");
        ok &= Same("our status line's picture", 1, withPicture > 0);
    }
    // setRolloverText: the original, then the status line's rectangle on the screen.
    calltrap::Traps traps;
    int originals = 0, update[4] = {};
    FakeHook hook(traps, traps.Thunk(1, Conv::Callee, [&](const Call& c) { return ++originals, uint32_t(c.I(0)); }));
    alignas(4) int32_t window[0x20] = {};
    window[0x18 / 4] = l.centerX, window[0x1c / 4] = l.centerY;
    std::array<uint32_t, 0x20> fake{};
    fake[1] = U(window);
    const int16_t place[4] = {int16_t(text->x), int16_t(text->y), int16_t(text->width), int16_t(text->height)};
    std::memcpy(&fake[0x18 / 4], place, 8);
    int asked = 0;
    traps.Add(kGetWidget, 1, Conv::Callee, [&](const Call& c) { return asked = c.I(0), U(fake.data()); });
    traps.Add(kUpdateScreen, 4, Conv::Callee, [&](const Call& c) {
        for (int k = 0; k < 4; ++k) update[k] = c.I(k);
        return 0u;
    });
    alignas(4) uint8_t manager[0x100] = {};
    const uint32_t parent = U(window);
    std::memcpy(manager + 0x38, &parent, 4);
    RunStd(kRolloverRva, {U(&hook), U(manager), 45});
    ok &= Same("the original's rollover", originals, 1) & Same("the widget", asked, 0x7a);
    o.st.host.blits.clear();
    swap.SetRolloverText(45);
    ok &= Same("one update", 1, long(o.st.host.blits.size()));
    if (!o.st.host.blits.empty()) {
        const auto& b = o.st.host.blits.back();
        ok &= Same("the update's x", update[0], l.centerX + b.l) & Same("the update's y", update[1], l.centerY + b.t) &
              Same("the update's width", update[2], b.r - b.l) & Same("the update's height", update[3], b.b - b.t);
    }
    swap.Close();
    std::printf("HdLayout_Meeting: %dx%d, %d redraws\n", l.w, l.h, int(std::size(kRedraws)));
    CHECK(ok);
}

TEST(HdLayout_Videos) {
    HD_WINDOWS_STAND();
    calltrap::Traps traps;
    int got[8] = {}, opened = 0;
    FakeHook hook(traps, traps.Thunk(6, Conv::Callee, [&](const Call& c) {
        got[0] = int(c.ecx), got[1] = int(c.edx), ++opened;
        for (int k = 0; k < 6; ++k) got[k + 2] = c.I(k);
        return 1u;
    }));
    std::mt19937 r(6405);
    // Ours: videoOpen draws into the 800x600 canvas, whose corner is the layout's centre.
    for (int k = 0; k < 200; ++k) {
        int in[8];
        for (int& v : in) v = int(r() % 800);
        in[0] = int(r() % 40);
        std::vector<uint32_t> args = {U(&hook)};
        for (int v : in) args.push_back(uint32_t(v));
        RunStd(kVideoRva, args);
        for (int j = 0; j < 8; ++j)
            ok &= Same("video " + std::to_string(in[0]) + " argument " + std::to_string(j), got[j], in[j] + (j == 1 ? l.centerX : j == 2 ? l.centerY : 0));
    }
    ok &= Same("every video is opened", opened, 200);
    // HD never takes the Bink versions: `xor eax, eax` where the original reads whether Bink is there.
    for (uint32_t at : {0x5975f5u, 0x597888u}) ok &= Same(Hex(at) + ": xor eax, eax", CodeU8(at) | CodeU8(at + 1) << 8, 0xc033);
    std::printf("HdLayout_Videos: %dx%d, 200 calls\n", l.w, l.h);
    CHECK(ok);
}
