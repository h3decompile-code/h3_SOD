// HD Mod's functions that belong to no larger block, on the HD stand (re/notes/hd_mod.md "The single rows"): each of
// HD_SOD.dll's handlers runs over the stand's game and ours over the same.
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/hd_mod_files.h"
#include "difftest/hd_stand.h"
#include "difftest/quest_stand.h"
#include "difftest/screen_stand.h"
#include "h3/adv/adv_manager.h"
#include "h3/content/text.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_state.h"
#include "h3/res/loader.h"
#include "h3/ui/layout.h"
#include "h3/ui/advmap/adv_window.h"
#include "h3/ui/combat/combat_manager.h"
#include "h3/ui/hd_spell_scroll.h"
#include "h3/ui/screens/hd_quest_log.h"
#include "h3/ui/screens/system_options.h"
#include "h3/ui/screens/view_army.h"
#include "test.h"

namespace {

using calltrap::Call;
using calltrap::Conv;
using h3::ui::Message;
namespace screens = h3::ui::screens;

uint8_t* HdSod() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")); }
template <class T>
T& HdAt(uint32_t rva) {
    return *reinterpret_cast<T*>(HdSod() + rva);
}
uint32_t U(const void* p) { return uint32_t(uintptr_t(p)); }
template <class T>
void Put(uint8_t* p, T v) {
    std::memcpy(p, &v, sizeof v);
}
template <class T>
T Get(const uint8_t* p) {
    T v;
    std::memcpy(&v, p, sizeof v);
    return v;
}

using hd::kLoaderHooks;
using hd::ModFiles;

struct OptionsScope {
    h3::mod::Options saved = h3::mod::Current();
    ~OptionsScope() { h3::mod::Current() = saved; }
};

int32_t* HdVariable(const char* name) {
    constexpr uint32_t kVarGet = 0x4b30, kVarStore = 0x1167c4;
    return reinterpret_cast<int32_t*(__thiscall*)(void*, const char*)>(HdSod() + kVarGet)(HdAt<void*>(kVarStore), name);
}

// The surface of a window HD lays out by its screen's size (HD.Rez, HD.MapView.CX / CY): the stand copy's with hires=1 (whole,
// not the battle's place), else the stand's 800x600, which HD is then told.
struct HdSurface {
    static constexpr uint32_t kWidth = 0x1167e0, kHeight = 0x116ae8, kViewCX = 0x1168c0, kViewCY = 0x116884;
    uistand::Surface saved = uistand::g_surface;
    int32_t* const vars[4] = {&HdAt<int32_t>(kWidth), &HdAt<int32_t>(kHeight), &HdAt<int32_t>(kViewCX), &HdAt<int32_t>(kViewCY)};
    int32_t values[4];
    HdSurface() {
        const h3::ui::ScreenLayout l = h3::ui::ScreenLayout::Of(saved.w, saved.h);
        const int32_t ours[4] = {l.w, l.h, l.viewCX, l.viewCY};
        for (int i = 0; i < 4; ++i) values[i] = *vars[i], *vars[i] = ours[i];
        uistand::g_surface.battleX = uistand::g_surface.battleY = 0;
    }
    ~HdSurface() {
        uistand::g_surface = saved;
        for (int i = 0; i < 4; ++i) *vars[i] = values[i];
    }
    // The hooks kept with it: heroWindow::centerWindow's and updateScreen's edges.
    std::vector<uint32_t> Hooks() const {
        std::vector<uint32_t> hooks = kLoaderHooks;
        if (saved.Large())
            hooks.insert(hooks.end(), {0x5ff82c, 0x5ff842, 0x5ff860, 0x5ff867, 0x5ff875, 0x5ff87c, 0x6031bc, 0x6031c3,
                                       0x6031d2, 0x6031da});
        return hooks;
    }
};

// HD keeps the pictures it colours per player: a player's colours are the same in every case.
void PlayerColours(scrstand::Screens& s, int player) {
    std::mt19937 colours(uint32_t(0xc0105 + player));
    for (int i = 0; i < 256; ++i) s.st.playerPalette[size_t(i)] = uint16_t(colours());
    for (auto& b : s.st.playerPalette24) b = uint8_t(colours());
    std::memcpy(s.st.refPlayerPalette + 0x1c, s.st.playerPalette.data(), 0x200);
    std::memcpy(s.st.refPlayerPalette24 + 0x1c, s.st.playerPalette24.data(), 0x300);
}

// Debugging (H3_PROBE_OUT): both sides' first screens (words, the surface's size).
void DumpShots(scrstand::Screens& s, const std::string& name) {
    const char* out = std::getenv("H3_PROBE_OUT");
    if (!out || s.st.refShots.empty() || s.st.myShots.empty()) return;
    for (int k = 0; k < 2; ++k)
        if (FILE* f = std::fopen((std::string(out) + name + (k ? "_our.raw" : "_hd.raw")).c_str(), "wb")) {
            const std::vector<uint16_t>& shot = (k ? s.st.myShots : s.st.refShots)[0];
            std::fwrite(shot.data(), 2, shot.size(), f);
            std::fclose(f);
        }
}

// The image's map of a test: ours in its own records (NewfullMap at game + 0x1fb70: the templates' vector +0, the
// objects' +0x10, the DEFs' +0x20, the cells +0xd0, the size +0xd4, the second level +0xd8).
struct ImageMap {
    static constexpr uint32_t kMap = 0x1fb70, kMapBytes = 0xdc, kTemplate = 0x44, kObject = 0xc, kCell = 0x26, kDef = 0x80;
    static constexpr uint32_t kSize = 0x6783c8;
    std::vector<uint8_t> templates, objects, defs, cells, defPointers;
    uint8_t saved[kMapBytes];
    uint32_t savedSize[2];
    uint8_t* game = nullptr;

    static void Vector(uint8_t* at, const std::vector<uint8_t>& v) {
        Put(at + 4, v.empty() ? 0u : U(v.data()));
        Put(at + 8, v.empty() ? 0u : U(v.data() + v.size()));
        Put(at + 12, v.empty() ? 0u : U(v.data() + v.size()));
    }
    ImageMap(uint8_t* refGame, const h3::map::MapObjects& o, const h3::map::MapBody& b) : game(refGame) {
        templates.assign(kTemplate * o.templates.size(), 0);
        defs.assign(kDef * o.templates.size(), 0);
        defPointers.assign(4 * o.templates.size(), 0);
        for (size_t i = 0; i < o.templates.size(); ++i) {
            const h3::map::ObjectTemplate& t = o.templates[i];
            uint8_t* e = templates.data() + kTemplate * i;
            e[0x10] = t.width, e[0x11] = t.height;
            Put(e + 0x2c, uint32_t(t.entrances)), Put(e + 0x30, uint16_t(t.entrances >> 32));
            Put(e + 0x38, t.type), Put(e + 0x3c, t.subtype);
            std::strncpy(reinterpret_cast<char*>(defs.data() + kDef * i + 4), t.defName.c_str(), 15);
            Put(defPointers.data() + 4 * i, U(defs.data() + kDef * i));
        }
        objects.assign(kObject * o.objects.size(), 0);
        for (size_t i = 0; i < o.objects.size(); ++i) {
            uint8_t* e = objects.data() + kObject * i;
            Put(e, o.objects[i].setup), e[4] = o.objects[i].x, e[5] = o.objects[i].y, e[6] = o.objects[i].z;
            Put(e + 8, o.objects[i].templateIndex);
        }
        cells.assign(kCell * b.cells.size(), 0);
        for (size_t i = 0; i < b.cells.size(); ++i) {
            Put(cells.data() + kCell * i, b.cells[i].setup);
            Put(cells.data() + kCell * i + 0x1e, b.cells[i].objectType);
        }
        std::memcpy(saved, game + kMap, kMapBytes);
        Vector(game + kMap, templates), Vector(game + kMap + 0x10, objects), Vector(game + kMap + 0x20, defPointers);
        Put(game + kMap + 0xd0, U(cells.data())), Put(game + kMap + 0xd4, b.size);
        game[kMap + 0xd8] = b.underground;
        uint8_t* size = reinterpret_cast<uint8_t*>(uintptr_t(kSize));
        std::memcpy(savedSize, size, 8);
        Put(size, b.size), Put(size + 4, b.size);
    }
    // Before the seer huts' lists are put back: the map's own bytes other than theirs.
    ~ImageMap() {
        std::memcpy(game + kMap, saved, kMapBytes);
        std::memcpy(reinterpret_cast<void*>(uintptr_t(kSize)), savedSize, 8);
    }
    ImageMap(const ImageMap&) = delete;
    ImageMap& operator=(const ImageMap&) = delete;
};

}  // namespace

// HD's quest log (HD_SOD 0x0100b070 in the place of doQuestLog ENG 0x52e910): random huts and guards on a small map, met
// or not, past their day or not, with every kind of quest; the window's screens with the pointer over the rows, the
// scroll bar, the clicks on the rows and on the monster's place, and the view's origin that comes of it.
// (Also run as whole pictures, hd_picture_windows.cpp: HD's drawing is then the picture stage's, whole.)
TEST(HdAdv_QuestLogWindow) {
    constexpr uint32_t kWindowRva = 0xb070, kAdvManager = 0x6992b8, kDemobilize = 0x4175e0;
    constexpr uint32_t kViewOrigin = 0xe4, kAdvWindow = 0x44, kMapPointer = 0x5c, kViewLevel = 0x65f234;
    constexpr uint32_t kMouseManager = 0x6992b0, kMouseSet = 0x4c;
    constexpr int kSize = 36, kRowTop = 0x36, kRowStep = 0x5a, kLevelButton = 4;
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    const bool pictures = scrstand::Screens::pictures != nullptr;
    std::optional<HdSurface> surface;
    std::optional<hd::OriginalWith> original;
    if (!pictures) original.emplace(surface.emplace().Hooks());
    scrstand::Screens s;
    if (!s.Ok()) SKIP("no game data");
    std::optional<ModFiles> files;
    if (!pictures) files.emplace(s.st.ctx);
    OptionsScope options;
    h3::mod::Current().hd.questLog = h3::mod::Current().hd.commonFiles = true;
    queststand::Texts texts;
    queststand::MakeTexts(s, texts);
    queststand::ImageSeerNames names;
    names.Install(s);
    // The adventure manager and its window with the level's button only: what the window's end touches.
    std::vector<uint8_t> manager(0x400, 0), window(0x100, 0), button(0x80, 0), sprite(0x80, 0);
    calltrap::Traps traps;
    void* noDispose = traps.Thunk(0, Conv::Callee, nullptr);
    uint32_t spriteTable[4] = {U(noDispose), U(noDispose), U(noDispose), U(noDispose)};
    Put(sprite.data(), U(spriteTable));
    Put(button.data() + 0x10, uint16_t(kLevelButton));
    Put(manager.data() + kAdvWindow, U(window.data()));
    Put(manager.data() + kMapPointer, U(s.refGame + ImageMap::kMap));
    s.st.SetGlobal(kAdvManager, U(manager.data()));
    int demobilized = 0;
    traps.Add(kDemobilize, 2, Conv::Callee, [&](const Call&) { return ++demobilized, 0u; });
    int bad = 0, cases = 0, refused = 0, shown = 0, chosen = 0, scrolled = 0, twoLevels = 0;
    // HD's texts of the window, in the language HD speaks (its "Click to show on map" in Russian or not).
    auto& lang = h3::content::Texts();
    const std::string language = lang.Language(), gameLanguage = lang.GameLanguage();
    lang.SetGameLanguage("ru");
    lang.LoadFolder(h3::content::kCoreOwner, H3_REPO_DIR "/lang");
    CHECK(lang.Find(h3::content::kCoreOwner, "hd.questLog.days") != nullptr);
    lang.SetLanguage("ru");
    std::mt19937 r(0x9e57);
    auto between = [&](int lo, int hi) { return queststand::Between(r, lo, hi); };
    const int n = test::Cases(320);
    for (int c = 0; c < n && bad < 6; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.players = {};
        const int local = int(r() % 8);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        g.date.day = uint16_t(between(1, 7)), g.date.week = uint16_t(between(1, 4)), g.date.month = uint16_t(between(1, 3));
        for (size_t i = 0; i < g.heroes.size(); ++i) {
            g.heroes[i] = h3::game::HeroState();
            g.heroes[i].id = int(i);
            std::snprintf(g.heroes[i].name, sizeof g.heroes[i].name, "Hero %d", int(i) * 7 % 1000);
        }
        h3::map::MapObjects& o = g.map.map.objects;
        h3::map::MapBody& body = g.map.map.body;
        o.quests.clear(), o.seerHuts.clear(), o.questGuards.clear(), o.objects.clear(), o.templates.clear(), o.templateDefs.clear();
        body.size = kSize, body.underground = uint8_t(r() % 2);
        g.map.scenario.mapWidth = g.map.scenario.mapHeight = kSize;
        twoLevels += body.underground;
        body.cells.assign(size_t(body.underground + 1) * kSize * kSize, h3::map::MapCell());
        body.tileVision.assign(body.cells.size() * 2, 0);
        static const char* const kDefs[] = {"AVXseer0.def", "AVXbor10.def", "AVXbor20.def", "AVXseeb0.def"};
        for (int k = 0; k < 4; ++k) {
            h3::map::ObjectTemplate t;
            t.defName = kDefs[k];
            t.width = uint8_t(between(1, 4)), t.height = uint8_t(between(1, 3));
            t.entrances = uint64_t(1) << (0x2f - 8 * between(0, t.height - 1) - between(0, t.width - 1));
            o.templates.push_back(t);
        }
        const int count = r() % 8 == 0 ? 0 : between(1, r() % 2 ? 5 : 24);
        for (int k = 0; k < count; ++k) {
            const bool hut = r() % 2 != 0, other = r() % 10 == 0;
            h3::map::MapObject m;
            m.templateIndex = uint16_t(r() % 4);
            m.x = uint8_t(6 + (k % 6) * 5), m.y = uint8_t(6 + (k / 6) * 5), m.z = uint8_t(r() % (body.underground + 1u));
            int32_t index = -1;
            if (r() % 10 != 0) {
                index = int32_t(o.quests.size());
                h3::map::Quest q = queststand::RandomQuest(r, hut, s);
                if (r() % 6 == 0) {
                    q.type = 4;
                    q.monster = scrstand::RealCreature(s.port, int(r() % 145));
                    q.target = uint32_t(between(0, 143) | between(0, 143) << 16 | (r() % 2) << 26);
                    q.killer = -1;
                }
                if (q.deadline >= 0 && r() % 2) q.deadline = between(0, 100);
                o.quests.push_back(q);
            }
            const uint8_t met = uint8_t(r() % 4 == 0 ? r() : r() % 5 == 0 ? 0 : 1u << local);
            const h3::map::ObjectTemplate& t = o.templates[m.templateIndex];
            h3::map::ObjectReadContext bounds;
            bounds.mapWidth = bounds.mapHeight = kSize;
            int32_t x = 0, y = 0;
            h3::map::FindTrigger(m, t, bounds, x, y);
            h3::map::MapCell& cell = body.cells[(size_t(m.z) * kSize + size_t(y)) * kSize + size_t(x)];
            if (other) {
                cell.objectType = 98, cell.setup = 0;
            } else if (hut) {
                cell.objectType = 83, cell.setup = uint32_t(o.seerHuts.size());
                h3::map::SeerHut h;
                h.quest = index, h.visited = met, h.name = uint8_t(r() % s.port.db.texts.seerHut.names.size());
                o.seerHuts.push_back(h);
            } else {
                cell.objectType = 215, cell.setup = uint32_t(o.questGuards.size());
                h3::map::QuestGuard q;
                q.quest = index, q.visited = met;
                o.questGuards.push_back(q);
            }
            o.objects.push_back(m);
        }
        s.SetPlayers(local, local, local);
        s.SyncGame();
        if (!pictures) PlayerColours(s, local);  // (the pictures' stage has the game's palettes)
        s.Reset(uint32_t(r()));
        if (!pictures) PlayerColours(s, local);
        s.world.refused = false;
        const std::vector<screens::HdQuestEntry> entries = screens::HdQuestEntries(s.world, texts.log);
        int x0, y0, width, rows;
        {
            screens::HdQuestLogWindow probe(s.world, texts.log, entries);
            x0 = probe.x, y0 = probe.y, width = probe.width, rows = probe.rows;
        }
        s.st.wm->dialogReturn = 0;
        Message lost;
        lost.id = h3::ui::kMsgMouseMove;
        s.Post(lost);
        for (int i = between(0, 9); i > 0; --i) {
            Message m;
            const int what = int(r() % 10);
            if (what < 6)
                m.mouseX = x0 + between(0x10, width - 0x30), m.mouseY = y0 + kRowTop + between(0, rows * kRowStep - 1);
            else if (what < 9)
                m.mouseX = x0 + width - between(0x14, 0x34), m.mouseY = y0 + kRowTop + between(0, rows * kRowStep - 1), ++scrolled;
            else
                m.mouseX = between(0, h3::ui::Layout().w - 1), m.mouseY = between(0, h3::ui::Layout().h - 1);
            m.mouseX -= uistand::g_surface.battleX, m.mouseY -= uistand::g_surface.battleY;  // (the stand counts from the canvas)
            m.codeX = m.mouseX, m.codeY = m.mouseY;
            m.id = h3::ui::kMsgMouseMove;
            s.Post(m);
            if (what < 4 && r() % 4) continue;  // the status line alone
            for (int id : {h3::ui::kMsgLeftDown, h3::ui::kMsgLeftUp}) m.id = id, s.Post(m);
        }
        s.escapeWhenDone = true;
        const uint32_t clock0 = uint32_t(r());
        const uint32_t origin0 = 0x12345;
        Put(manager.data() + kViewOrigin, origin0);
        // The pointer of the moment (mouseManager +0x4c the set, +0x50 the frame), put back at the end.
        const int pointerFrame = between(0, 40), pointerSet = between(0, 3);
        uint8_t* mouse = reinterpret_cast<uint8_t*>(uintptr_t(Get<uint32_t>(reinterpret_cast<uint8_t*>(uintptr_t(kMouseManager)))));
        const std::vector<uint8_t> mouse0(mouse + kMouseSet, mouse + kMouseSet + 8);
        Put(mouse + kMouseSet, uint32_t(pointerSet)), Put(mouse + kMouseSet + 4, uint32_t(pointerFrame));
        Put(window.data() + 0x2c, U(button.data())), Put(window.data() + 0x28, U(button.data()));
        Put(button.data() + 0x30, U(sprite.data()));
        demobilized = 0;
        const uint32_t level0 = *reinterpret_cast<uint32_t*>(uintptr_t(kViewLevel));
        int32_t theirs = -1;
        {
            queststand::ImageLists lists;
            ImageMap map(s.refGame, o, body);
            lists.Install(s.refGame, o);
            uistand::g_clock = clock0;
            theirs = reinterpret_cast<int32_t(__stdcall*)(uint32_t)>(HdSod() + kWindowRva)(0);
            lists.Restore();
        }
        std::memcpy(mouse + kMouseSet, mouse0.data(), mouse0.size());
        *reinterpret_cast<uint32_t*>(uintptr_t(kViewLevel)) = level0;
        uistand::g_clock = clock0;
        const std::optional<uint32_t> mine = screens::DoHdQuestLog(s.world, texts.log, pointerFrame, pointerSet);
        if (s.Refused()) {
            ++refused;
            continue;
        }
        ++cases, shown += int(entries.size()), chosen += mine.has_value();
        std::memcpy(s.st.refWm + 0x38, &s.st.wm->dialogReturn, 4);  // HD's end reads its own field
        std::string d = s.Compare();
        const int32_t ours = mine ? int32_t(*mine) + 1 : 0;
        if (d.empty() && theirs != ours) d = "origin " + std::to_string(theirs) + "/" + std::to_string(ours);
        const uint32_t view = Get<uint32_t>(manager.data() + kViewOrigin);
        if (d.empty() && view != mine.value_or(origin0)) d = "the view's origin";
        if (d.empty() && demobilized != int(mine.has_value())) d = "demobilized";
        if (!d.empty()) {
            DumpShots(s, "quest" + std::to_string(c));
            ++bad;
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ", " + std::to_string(entries.size()) + " quests: " + d);
        }
    }
    std::printf("HdAdv_QuestLogWindow: %d x %d, %d windows with %d quests (%d not reproduced, %d of two levels), %d places chosen, %d differ\n",
                h3::ui::Layout().w, h3::ui::Layout().h, cases, shown, refused, twoLevels, chosen, bad);
    CHECK_EQ(bad, 0);
    CHECK(cases > 20 && shown > 0 && chosen > 0 && scrolled > 0);
    lang.SetLanguage(language), lang.SetGameLanguage(gameLanguage);
    // The map maker's switch 8 (SoD_SP 0x10018020) keeps the original's log.
    CHECK(screens::HdQuestLogOn(s.st.ui));
    {
        h3::mod::Current().sodsp.loaded = true;
        uint8_t& plain = h3::mod::SodSpSessionState().features[h3::mod::kFeaturePlainQuestLog];
        const uint8_t saved = plain;
        CHECK(screens::HdQuestLogOn(s.st.ui));
        plain = 1;
        CHECK(!screens::HdQuestLogOn(s.st.ui));
        plain = saved;
    }
    h3::mod::Current().hd.questLog = false;
    CHECK(!screens::HdQuestLogOn(s.st.ui));
}

namespace {

// A HiHook stand-in: GetDefaultFunc (+0x2c) and GetReturnAddress (+0x34) answer the test's values, the first slot (the
// hook under this one) none.
struct FakeHook {
    void** vtable = nullptr;
    std::vector<void*> slots;
    uint32_t returnAddress = 0;
    FakeHook(calltrap::Traps& traps, void* original) : slots(16, nullptr) {
        slots[0] = traps.Thunk(1, Conv::Callee, nullptr);
        slots[0x2c / 4] = traps.Thunk(1, Conv::Callee, [original](const Call&) { return U(original); });
        slots[0x34 / 4] = traps.Thunk(1, Conv::Callee, [this](const Call&) { return returnAddress; });
        vtable = slots.data();
    }
    FakeHook(const FakeHook&) = delete;
    FakeHook& operator=(const FakeHook&) = delete;
};

struct Global {
    uint32_t at, saved;
    Global(uint32_t address, uint32_t value) : at(address), saved(*reinterpret_cast<uint32_t*>(uintptr_t(address))) {
        *reinterpret_cast<uint32_t*>(uintptr_t(address)) = value;
    }
    ~Global() { *reinterpret_cast<uint32_t*>(uintptr_t(at)) = saved; }
    Global(const Global&) = delete;
    Global& operator=(const Global&) = delete;
};

constexpr uint32_t kGameManager = 0x699538, kWindowManager = 0x6992d0, kNormalDialog = 0x4f6c00, kLocalPlayer = 0x4ce6e0;

}  // namespace

// game::viewArmy's HiHook (0x4c6910 -> HD_SOD 0x0103be50): the arguments the original gets.
TEST(HdAdv_ViewArmyArguments) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    constexpr uint32_t kHandler = 0x3be50, kHeroesOffset = 0x41c6b5, kHeroSize = 0x492, kArmy = 0x91, kOwner = 0x22;
    constexpr int kHeroes = 156;
    using Args = std::vector<uint32_t>;
    calltrap::Traps traps;
    Args theirs;
    void* original = traps.Thunk(9, Conv::Callee, [&](const Call& c) { return theirs.assign(c.args, c.args + 9), 0u; });
    FakeHook hook(traps, original);
    int local = 0;
    traps.Add(kLocalPlayer, 0, Conv::Callee, [&](const Call&) { return uint32_t(local); });
    const uint32_t heroes = *reinterpret_cast<const uint32_t*>(uintptr_t(kHeroesOffset));
    std::vector<uint8_t> game(heroes + kHeroes * kHeroSize + 0x100, 0);
    Global manager(kGameManager, U(game.data()));
    std::vector<h3::game::HeroState> mine(kHeroes);
    std::mt19937 r(0x4c6910);
    int bad = 0, taken = 0, changed = 0;
    for (int c = 0; c < 20000 && bad < 8; ++c) {
        local = int(r() % 8);
        const int ids[2] = {int(r() % kHeroes), int(r() % kHeroes)};
        for (int id : ids) {
            uint8_t* h = game.data() + heroes + size_t(id) * kHeroSize;
            mine[size_t(id)].owner = int8_t(r() % 2 ? local : int(r() % 9) - 1);
            h[kOwner] = uint8_t(mine[size_t(id)].owner);
            for (int k = 0; k < 7; ++k) {
                mine[size_t(id)].armyTypes[k] = r() % 3 ? -1 : int(r() % 145);
                Put(h + kArmy + 4 * k, mine[size_t(id)].armyTypes[k]);
            }
        }
        const auto theirHero = [&](int id) { return game.data() + heroes + size_t(id) * kHeroSize; };
        uint8_t town[0x168] = {};
        h3::game::TownState ourTown;
        ourTown.garrisonHero = r() % 3 ? ids[0] : -1, ourTown.visitingHero = r() % 3 ? ids[1] : -1;
        Put(town + 0xc, int32_t(ourTown.garrisonHero)), Put(town + 0x10, int32_t(ourTown.visitingHero));
        const bool withTown = r() % 3 != 0, withHero = r() % 3 == 0, dismiss = r() % 2 != 0, quick = r() % 2 != 0;
        const int of = int(r() % 3);  // whose army: a hero's of the two or none's
        int32_t loose[14] = {};
        h3::town::ArmyRef group{of < 2 ? mine[size_t(ids[of])].armyTypes : loose, of < 2 ? mine[size_t(ids[of])].armyCounts : loose + 7};
        uint8_t* theirGroup = of < 2 ? theirHero(ids[of]) + kArmy : reinterpret_cast<uint8_t*>(loose);
        const int given = ids[r() % 2], slot = int(r() % 7);
        theirs.clear();
        reinterpret_cast<void(__stdcall*)(void*, void*, void*, int, void*, void*, int, int, int, int)>(HdSod() + kHandler)(
            &hook, game.data(), theirGroup, slot, withHero ? theirHero(given) : nullptr, withTown ? town : nullptr, 11, 22, dismiss, quick);
        const h3::game::HeroState* hero = withHero ? &mine[size_t(given)] : nullptr;
        bool ours = dismiss;
        screens::HdViewArmyArguments(mine, group, withTown ? &ourTown : nullptr, local, hero, ours);
        taken += hero && !withHero, changed += ours != dismiss;
        const uint32_t want = hero ? U(theirHero(int(hero - mine.data()))) : 0;
        // the army, the slot, the hero, the town, x, y, the dismissal's button, the quick view
        const Args mineArgs = {U(theirGroup), uint32_t(slot), want, withTown ? U(town) : 0u, 11, 22, ours, quick};
        if (theirs.size() < 8 || !std::equal(mineArgs.begin(), mineArgs.end(), theirs.begin())) {
            ++bad;
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ": dismiss " + (theirs.size() < 8 ? "?" : std::to_string(theirs[6])) +
                       "/" + std::to_string(ours) + (theirs.size() > 2 && theirs[2] != want ? ", the hero" : ""));
        }
    }
    std::printf("HdAdv_ViewArmyArguments: %d heroes found in the town, %d buttons changed, %d differ\n", taken, changed, bad);
    CHECK(taken > 100 && changed > 100);
}

// TSystemOptionsWindow::windowHandler's HiHook (0x5b3450 -> HD_SOD 0x01038540): the restart of a scenario whose map file
// is gone shows a message and nothing else.
TEST(HdAdv_RestartWithoutMap) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    constexpr uint32_t kHandler = 0x38540, kInCampaign = 0x69779c, kName = 0x1f6d9, kFolder = 0x1f7d4;
    constexpr int kRestartId = 0x6b;
    hd::OriginalWith original({});
    scrstand::Screens s;
    if (!s.Ok()) SKIP("no game data");
    OptionsScope options;
    h3::mod::Current().hd.loaded = h3::mod::Current().hd.restartCheck = true;
    calltrap::Traps traps;
    int passed = 0, dialogs = 0;
    void* through = traps.Thunk(2, Conv::Callee, [&](const Call&) { return ++passed, 0u; });
    FakeHook hook(traps, through);
    traps.Add(kNormalDialog, 10, Conv::Callee, [&](const Call&) { return ++dialogs, 0u; });
    std::vector<uint8_t> game(0x20000, 0);
    Global manager(kGameManager, U(game.data()));
    std::strcpy(reinterpret_cast<char*>(game.data() + kFolder), "_HD3_Data");
    int bad = 0, refusals = 0;
    for (int campaign = 0; campaign < 2; ++campaign)
        for (int there = 0; there < 2; ++there)
            for (int id : {int(h3::ui::kMsgWidget), int(h3::ui::kMsgMouseMove)})
                for (int code : {int(h3::ui::kEvDeselect), int(h3::ui::kEvSelect)})
                    for (int item : {kRestartId, kRestartId + 1}) {
                        Global inCampaign(kInCampaign, uint32_t(campaign));
                        std::strcpy(reinterpret_cast<char*>(game.data() + kName), there ? "HD_Launcher.ini" : "no such map.h3m");
                        int32_t message[8] = {id, code, item, 0, 0, 0, 0, 0};
                        passed = dialogs = 0;
                        reinterpret_cast<int(__stdcall*)(void*, void*, void*)>(HdSod() + kHandler)(&hook, nullptr, message);
                        const bool refused = dialogs == 1 && passed == 0;
                        if (!refused && !(dialogs == 0 && passed == 1)) ++bad;
                        refusals += refused;
                        // Ours: the restart's own case only (the other messages go on to the original's handler).
                        const bool restart = id == h3::ui::kMsgWidget && code == h3::ui::kEvDeselect && item == kRestartId;
                        if (!restart) {
                            if (refused) ++bad, test::Fail(__FILE__, __LINE__, "HD refuses another message");
                            continue;
                        }
                        s.Reset(7);
                        h3::game::Config config{};
                        screens::SystemOptionsWorld o;
                        o.config = &config;
                        o.mapFileGone = [&] { return !campaign && !there; };
                        screens::SystemOptionsWindow w(s.world, o);
                        const size_t before = s.host.dialogs.size();
                        Message m;
                        m.id = id, m.codeX = code, m.codeY = item;
                        w.WindowHandler(m);
                        const bool noMap = s.host.dialogs.size() > before &&
                                           s.host.dialogs.back().text == h3::content::CoreGameText("hd.restart.noMap");
                        if (noMap != refused) ++bad, test::Fail(__FILE__, __LINE__, "campaign " + std::to_string(campaign) + " map " + std::to_string(there));
                    }
    std::printf("HdAdv_RestartWithoutMap: %d refusals, %d differ\n", refusals, bad);
    CHECK_EQ(bad, 0);
    CHECK_EQ(refusals, 1);
}

// combatManager::main's HiHook (HD_SOD 0x01021590), the key L: the question, then the main loop's load command (its
// 0x01020cb0 with 102).
TEST(HdCombat_LoadGameKey) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    constexpr uint32_t kHandler = 0x21590, kLeave = 0x20cb0, kLeaveFlag = 0x116aec, kStart = 0x116b30, kNetwork = 0x69959c;
    constexpr uint32_t kGeneralText = 0x6a5dc4, kCombatManager = 0x699420;
    constexpr int kQuestionLine = 69, kLoadCommand = 0x66, kYes = 0x7805, kNo = 0x7806;
    calltrap::Traps traps;
    void* through = traps.Thunk(2, Conv::Callee, [](const Call&) { return 1u; });
    FakeHook hook(traps, through);
    std::vector<uint8_t> combat(0x14000, 0), wm(0x100, 0), general(0x40, 0);
    combat[0x13d68] = 1;  // no mouse arm
    std::vector<uint32_t> lines(200);
    std::vector<std::string> texts(200);
    for (size_t i = 0; i < lines.size(); ++i) texts[i] = "line " + std::to_string(i), lines[i] = U(texts[i].c_str());
    Put(general.data() + 0x20, U(lines.data())), Put(general.data() + 0x24, U(lines.data() + lines.size()));
    Global cm(kCombatManager, U(combat.data())), window(kWindowManager, U(wm.data())), text(kGeneralText, U(general.data()));
    const uint32_t start = HdAt<uint32_t>(kStart), flag = HdAt<uint32_t>(kLeaveFlag);
    HdAt<uint32_t>(kStart) = 0, HdAt<uint32_t>(kLeaveFlag) = 0;
    std::string asked, mine;
    int type = 0, ourType = 0, left = 0, answer = 0;
    traps.Add(kNormalDialog, 10, Conv::Callee, [&](const Call& c) {
        asked = reinterpret_cast<const char*>(uintptr_t(c.ecx)), type = int(c.edx);
        return 0u;
    });
    DWORD protection = 0;
    VirtualProtect(HdSod() + kLeave, 16, PAGE_EXECUTE_READWRITE, &protection);
    traps.Add(U(HdSod() + kLeave), 1, Conv::Cdecl, [&](const Call& c) { return left = c.I(0), 0u; });
    int bad = 0, cases = 0;
    for (int id : {int(h3::ui::kMsgKeyDown), int(h3::ui::kMsgKeyUp), int(h3::ui::kMsgMouseMove)})
        for (int key : {0x26, 0x25, 0x27})
            for (int network = 0; network < 2; ++network)
                for (int yes = 0; yes < 2; ++yes) {
                    Global net(kNetwork, uint32_t(network));
                    answer = yes ? kYes : kNo;
                    Put(wm.data() + 0x38, answer);
                    asked.clear(), mine.clear(), type = ourType = left = 0;
                    int32_t message[8] = {id, key, 0, 0, 0, 0, 0, 0};
                    reinterpret_cast<int(__stdcall*)(void*, void*, void*)>(HdSod() + kHandler)(&hook, combat.data(), message);
                    Message m;
                    m.id = id, m.codeX = key;
                    const bool leaves = h3::ui::HdLoadGameKey(
                        m, network != 0, [&](const std::string& t, int32_t k) { return mine = t, ourType = k, answer; },
                        texts[kQuestionLine]);
                    ++cases;
                    if (asked != mine || type != ourType || left != (leaves ? kLoadCommand : 0)) {
                        ++bad;
                        test::Fail(__FILE__, __LINE__, "message " + std::to_string(id) + " key " + std::to_string(key) + ": '" + asked +
                                   "' " + std::to_string(type) + " " + std::to_string(left) + " / '" + mine + "' " + std::to_string(ourType));
                    }
                }
    HdAt<uint32_t>(kStart) = start, HdAt<uint32_t>(kLeaveFlag) = flag;
    std::printf("HdCombat_LoadGameKey: %d cases, %d differ\n", cases, bad);
}

// The pointer with a spell scroll in hand (mouseManager::setPointer's HiHook 0x50cea0 -> HD_SOD 0x01039f30).
TEST(HdAdv_SpellScrollPointer) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    constexpr uint32_t kHandler = 0x39f30, kScrollArt = 0x116ac0, kTempArtifact = 0x698ad8, kTempSpell = 0x698adc;
    constexpr uint32_t kAltarVtable = 0x641630, kAltarHeld = 0x64, kElsewhere = 0x401000;
    constexpr uint32_t kAltarSites[] = {0x563705, 0x563aa7, 0x563e40, 0x5638b2};
    calltrap::Traps traps;
    int frame = -1, set = -1;
    void* through = traps.Thunk(2, Conv::Callee, [&](const Call& c) { return frame = c.I(0), set = c.I(1), 0u; });
    FakeHook hook(traps, through);
    // def.SpScrArt with a vtable that does nothing and a group of 71 frames.
    void* nothing = traps.Thunk(0, Conv::Callee, nullptr);
    uint32_t table[4] = {U(nothing), U(nothing), U(nothing), U(nothing)};
    uint32_t group[4] = {71, 71, 0, 0}, groups[1] = {U(group)};
    std::vector<uint8_t> art(0x40, 0), manager(0x100, 0), wm(0x100, 0), window(0x200, 0);
    Put(art.data(), U(table)), Put(art.data() + 0x1c, U(groups));
    Put(wm.data() + 0x54, U(window.data()));
    const uint32_t savedArt = HdAt<uint32_t>(kScrollArt);
    HdAt<uint32_t>(kScrollArt) = U(art.data());
    Global w(kWindowManager, U(wm.data()));
    InitializeCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(manager.data() + 0x78));
    std::mt19937 r(0x50cea0);
    int bad = 0, scrolls = 0;
    for (int c = 0; c < 4000 && bad < 8; ++c) {
        const bool altar = r() % 2 != 0;
        const int held = r() % 3 ? 1 : int(r() % 141), spell = int(r() % 70);
        // The windows ask for the held artifact's own frame; the other sets and the plain pointer come too.
        const int askedSet = r() % 4 ? 4 : int(r() % 4), asked = askedSet == 4 ? held : int(r() % 20);
        Put(window.data(), altar ? kAltarVtable : 0x640000u);
        Put(window.data() + kAltarHeld, held), Put(window.data() + kAltarHeld + 4, spell);
        Global a(kTempArtifact, uint32_t(altar ? -1 : held)), b(kTempSpell, uint32_t(altar ? -1 : spell));
        hook.returnAddress = altar ? kAltarSites[r() % 4] : kElsewhere;
        Put(manager.data() + 0x4c, 0), Put(manager.data() + 0x54, 0);
        frame = set = -1;
        reinterpret_cast<void(__stdcall*)(void*, void*, int, int)>(HdSod() + kHandler)(&hook, manager.data(), asked, askedSet);
        const bool shown = Get<uint32_t>(manager.data() + 0x54) == U(art.data());
        const int mine = h3::ui::HdPointerScroll(askedSet, asked, held, spell);
        scrolls += shown;
        if (shown != (mine >= 0) || frame != (mine >= 0 ? mine : asked)) {
            ++bad;
            test::Fail(__FILE__, __LINE__, "set " + std::to_string(askedSet) + " frame " + std::to_string(asked) + ": HD " +
                       std::to_string(frame) + (shown ? " scroll" : "") + ", ours " + std::to_string(mine));
        }
    }
    DeleteCriticalSection(reinterpret_cast<CRITICAL_SECTION*>(manager.data() + 0x78));
    HdAt<uint32_t>(kScrollArt) = savedArt;
    std::printf("HdAdv_SpellScrollPointer: %d scrolls shown, %d differ\n", scrolls, bad);
    CHECK(scrolls > 100);
}

// TAdventureMapWindow's chat text (ENG 0x401f64: push offset "medfont.fnt"): HD_SOD 0x0101ebe0 writes "cham.fnt" there, the name it has
// given in the cache to the font it loaded a moment before: medfont.fnt (its first argument), not its own file cham.fnt;
// _HD3_.dll jumps over the cheat arm 0x402947 (ours: adv_cheat.cpp returns there).
TEST(HdAdv_ChatFontAndCheat) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    constexpr uint32_t kFontOperand = 0x401f65, kFontCode = 0x1ebe0, kCheatArm = 0x402947;
    // The operand as HD's start-up leaves it, or the string its handler pushes with that address.
    const uint8_t* code = HdSod() + kFontCode;
    std::string theirs, loaded;
    constexpr uint32_t kLoadFont = 0x55bae0;  // mov eax, it / mov ecx, the name / call eax
    for (int i = 0; i < 0x120; ++i)
        if (code[i] == 0xb8 && Get<uint32_t>(code + i + 1) == kLoadFont && code[i + 5] == 0xb9)
            loaded = reinterpret_cast<const char*>(uintptr_t(Get<uint32_t>(code + i + 6)));
    for (int i = 0; i < 0x120; ++i)
        if (code[i] == 0x68 && Get<uint32_t>(code + i + 1) > U(HdSod()) && Get<uint32_t>(code + i + 6) == kFontOperand && code[i + 5] == 0x68)
            theirs = reinterpret_cast<const char*>(uintptr_t(Get<uint32_t>(code + i + 1)));
    CHECK(theirs == "cham.fnt" && loaded == "medfont.fnt");
    std::vector<uint8_t> arm(6, 0);  // before the image is the original's again
    std::memcpy(arm.data(), reinterpret_cast<const void*>(uintptr_t(kCheatArm)), arm.size());
    CHECK_EQ(int(arm[0]), 0xe9);  // a jump over it
    hd::OriginalWith original(kLoaderHooks);
    scrstand::Screens s;
    if (!s.Ok()) SKIP("no game data");
    ModFiles files(s.st.ctx);
    OptionsScope options;
    h3::ui::advmap::AdvWindowWorld world;
    world.sw = &s.world;
    for (const bool on : {true, false}) {
        h3::mod::Current().hd.commonFiles = on;
        h3::ui::advmap::AdvWindow window(world);
        h3::res::Font* want = s.st.ui.GetFont(on ? loaded.c_str() : "medfont.fnt");
        CHECK(window.chatTextWidget->font == want);
        s.st.ui.Dispose(want);
    }
    std::printf("HdAdv_ChatFontAndCheat: the arm 0x402947 holds %02x %02x %02x %02x %02x %02x\n", arm[0], arm[1], arm[2], arm[3], arm[4], arm[5]);
}

// HD's CreateFileA (HD_SOD 0x010141a0): the disc's archives fall back on "CD Data", and a pack's file is opened only to
// be left (the game's own file is opened after it and is what the caller gets): a pack's .snd and .vid are never read.
TEST(HdSound_ArchiveFiles) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    constexpr uint32_t kHandler = 0x141a0, kPackLookup = 0x1167c8, kDiscSounds = 0x598547, kDiscVideos = 0x598987, kElsewhere = 0x5988c0;
    constexpr uint32_t kOwnHandle = 0x111, kFailed = 0xffffffff;
    calltrap::Traps traps;
    std::vector<std::string> opened;
    bool fails = false;
    void* through = traps.Thunk(7, Conv::Callee, [&](const Call& c) {
        opened.push_back(reinterpret_cast<const char*>(uintptr_t(c.A(0))));
        return fails && opened.size() == 1 ? kFailed : kOwnHandle + uint32_t(opened.size());
    });
    FakeHook hook(traps, through);
    const char* const pack = "C:\\pack\\Heroes3.snd";
    void* lookup = traps.Thunk(1, Conv::Callee, [&](const Call&) { return U(pack); });
    void* lookupTable[2] = {lookup, lookup};
    void* store[1] = {lookupTable};
    const uint32_t savedLookup = HdAt<uint32_t>(kPackLookup);
    HdAt<uint32_t>(kPackLookup) = U(store);
    auto open = [&](const char* name, uint32_t from, bool failing) {
        opened.clear(), fails = failing, hook.returnAddress = from;
        return reinterpret_cast<uint32_t(__stdcall*)(void*, const char*, uint32_t, uint32_t, void*, uint32_t, uint32_t, void*)>(
            HdSod() + kHandler)(&hook, name, 0x80000000u, 1, nullptr, 3, 0x80, nullptr);
    };
    const std::string own = "Data\\Heroes3.snd";
    uint32_t got = open(own.c_str(), kElsewhere, false);
    CHECK_EQ(opened.size(), size_t(2));
    CHECK(opened.size() == 2 && opened[0] == pack && opened[1] == own);
    CHECK_EQ(got, kOwnHandle + 2);  // the game's own, not the pack's
    HdAt<uint32_t>(kPackLookup) = savedLookup;
    const std::string folder = std::string(reinterpret_cast<const char*>(uintptr_t(uint32_t(*HdVariable("HD.Dir")))));
    for (const auto& [name, from] : {std::pair<const char*, uint32_t>{"E:\\heroes3\\data\\heroes3.snd", kDiscSounds}, {"E:\\heroes3\\data\\heroes3.vid", kDiscVideos}}) {
        open(name, from, false);
        CHECK_EQ(opened.size(), size_t(1));
        open(name, from, true);
        const std::string file = std::string(name).substr(std::string(name).rfind('\\') + 1);
        CHECK(opened.size() == 2 && opened[1] == folder + "\\CD Data\\" + file);
        std::printf("HdSound_ArchiveFiles: %s -> %s\n", name, opened.size() == 2 ? opened[1].c_str() : "?");
    }
}

// The radar's click (LoHook 0x40a077 -> HD_SOD 0x01016290): the scale it leaves in the image's local, for every height
// a map's byte or a hacked one gives. The rest of the click is the original's own (Diff_AdvManagerInput).
TEST(HdAdv_RadarScale) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    constexpr uint32_t kHandler = 0x16290, kMapHeight = 0x6783cc, kAfter = 0x40a0ad;
    constexpr int kEbp = 5, kNext = 8, kScaleAt = -8, kFrame = 0x40;
    OptionsScope options;
    h3::mod::Current().hd.loaded = true;
    int bad = 0;
    for (int32_t height = 1; height <= 1024; ++height) {
        Global size(kMapHeight, uint32_t(height));
        uint8_t frame[2 * kFrame] = {};
        uint32_t context[12] = {};
        context[kEbp] = U(frame + kFrame);
        reinterpret_cast<int(__stdcall*)(void*, void*)>(HdSod() + kHandler)(nullptr, context);
        const float ours = h3::adv::RadarScale(height);
        bad += context[kNext] != kAfter || std::memcmp(frame + kFrame + kScaleAt, &ours, sizeof ours) != 0;
    }
    std::printf("HdAdv_RadarScale: 1024 map heights, %d differ\n", bad);
    CHECK_EQ(bad, 0);
    h3::mod::Current().hd.loaded = false;  // without HD: the original's four scales
    CHECK(h3::adv::RadarScale(36) == 4.0f && h3::adv::RadarScale(108) == 1.3333f && h3::adv::RadarScale(252) == 1.0f);
}
