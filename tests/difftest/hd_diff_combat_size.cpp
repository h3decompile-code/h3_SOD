// Block C4: the battle at HD's sizes on the HD stand (re/notes/hd_mod.md "Block C4"). The pixels are compared by the
// ordinary combat tests run with H3_HD_OPTIONS=hires=1 (hd_options.h HiRezCombatInjections); here HD's handlers that
// those runs leave out or that have no picture of their own:
//   HdLayout_CombatPanels  the side panels' constructors (0x46bec0 -> HD_SOD 0x01039510, 0x46ca00 -> 0x01039610)
//                          against the places ours takes.
//   HdLayout_CombatPlaces  viewArmy's clamp (0x468499 -> 0x010393e0) and the Rez-size patches of the battle's updates.
//   HdCombat_Bar           HD.Fix.Cosmetic's and the taller bar's numbers and names in the image's code against
//                          CombatBarLook.
//   HdCombat_LogWindow     the log window's widgets (HD_SOD 0x010211d0) against ours.
#include <windows.h>
#undef DialogBox

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/call_trap.h"
#include "difftest/hd_options.h"
#include "difftest/hd_stand.h"
#include "h3/res/lodset.h"
#include "h3/ui/combat/combat_window.h"
#include "h3/ui/hd_pictures.h"
#include "h3/ui/layout.h"
#include "h3/ui/screens/view_army.h"
#include "test.h"

namespace {

using h3::ui::ScreenLayout;

uint8_t* HdSod() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")); }
int HdVar(const char* name) {
    const int32_t* p = hdopt::HdVariable(name);
    return p ? *p : 0;
}
bool Same(const char* test, const std::string& what, long long hd, long long ours) {
    if (hd == ours) return true;
    std::printf("%s: %s: HD %lld, ours %lld\n", test, what.c_str(), hd, ours);
    return false;
}
int I32(uint32_t at) {
    int32_t v;
    std::memcpy(&v, reinterpret_cast<const void*>(uintptr_t(at)), 4);
    return v;
}
int U8(uint32_t at) { return *reinterpret_cast<const uint8_t*>(uintptr_t(at)); }

// Ours at the stand's size: the surface, HD's files and pictures.
struct Large {
    h3::res::LodSet lods;
    h3::res::ResourceCache cache;
    h3::res::ResourceContext ctx;
    h3::res::FileOverlay files;
    h3::ui::Ui ui;
    h3::res::Palette16 systemPalette{}, playerPalette{};
    h3::res::Palette888 playerPalette24{};
    std::unique_ptr<h3::ui::HdPictures> pictures;
    h3::mod::Options options = h3::mod::Current();
    int w = h3::ui::Layout().w, h = h3::ui::Layout().h;

    Large() {
        h3::ui::SetLayout(HdVar("HD.Rez.X"), HdVar("HD.Rez.Y"));
        h3::mod::Options::Hd& hd = h3::mod::Current().hd;
        hd.commonFiles = hd.bigCombatBar = hd.cosmeticCombatBar = true;
        lods.Open(test::OriginalDir() + "/Data");
        files.AddFolder(hd::HdDir() + "\\_HD3_Data\\Common");
        ctx.cache = &cache, ctx.lods = &lods, ctx.mode = 3, ctx.overlay = &files;
        ui.res = &ctx;
        ui.systemPalette = &systemPalette, ui.playerPalette = &playerPalette, ui.playerPalette24 = &playerPalette24;
        pictures = h3::ui::HdPictures::Make(ctx, h3::ui::Layout());
        ui.hd = pictures.get();
    }
    ~Large() {
        h3::ui::SetLongLists(false);
        h3::ui::SetLayout(w, h);
        h3::mod::Current() = options;
    }
};

bool HiRezStand() { return HdSod() && HdVar("HD.UI.HiRezCore"); }

}  // namespace

TEST(HdLayout_CombatPanels) {
    if (!HiRezStand()) SKIP("a stand copy with <UI.HiRezCore> = 1 only");
    const char* t = "HdLayout_CombatPanels";
    Large mine;
    bool ok = mine.ui.hd != nullptr;
    h3::ui::Window parent(mine.ui, 0, 0, 800, 600, 1);
    h3::game::GameDatabase db;
    h3::ui::CombatWindowWorld world;
    world.texts = &db.texts;
    struct Panel {
        const char* what;
        uint32_t rva;
        int x, y, w, h;
        bool hero;
    };
    // TCombatWindow's own six (GOG 0x4721d0).
    const Panel panels[] = {{"left hero", 0x39610, 1, 135, 78, 202, true},
                            {"right hero", 0x39610, 721, 135, 78, 202, true},
                            {"left creature, upper", 0x39510, 1, 303, 78, 126, false},
                            {"left creature, lower", 0x39510, 1, 429, 78, 126, false},
                            {"right creature, upper", 0x39510, 721, 303, 78, 126, false},
                            {"right creature, lower", 0x39510, 721, 429, 78, 126, false}};
    for (const Panel& p : panels) {
        int x = 0, y = 0, w = 0, h = 0;
        calltrap::Traps traps;
        const int argCount = p.hero ? 6 : 7;  // this, then the constructor's own
        void* original = traps.Thunk(argCount - 1, calltrap::Conv::Callee, [&](const calltrap::Call& c) {
            x = c.I(0), y = c.I(1), w = c.I(2), h = c.I(3);
            return 0u;
        });
        void* getDefault =
            traps.Thunk(1, calltrap::Conv::Callee, [original](const calltrap::Call&) { return uint32_t(uintptr_t(original)); });
        void* vtable[0x20] = {};
        for (void*& v : vtable) v = getDefault;
        void* hook[4] = {vtable};
        alignas(4) uint8_t window[0x80] = {};
        if (p.hero) {
            // TSubWindow::getNumWidgets 0x54d2b0: no widgets here (the picture's name is compared by the screen runs).
            traps.Add(0x54d2b0, 0, calltrap::Conv::Callee, [](const calltrap::Call&) { return 0u; });
            using Handler = void*(__stdcall*)(void*, void*, int, int, int, int, void*);
            reinterpret_cast<Handler>(HdSod() + p.rva)(hook, window, p.x, p.y, p.w, p.h, nullptr);
        } else {
            using Handler = void*(__stdcall*)(void*, void*, int, int, int, int, void*, int);
            reinterpret_cast<Handler>(HdSod() + p.rva)(hook, window, p.x, p.y, p.w, p.h, nullptr, 0);
        }
        std::unique_ptr<h3::ui::SubWindow> ours;
        if (p.hero) ours = std::make_unique<h3::ui::CombatHeroSubWindow>(mine.ui, world, p.x, p.y, p.w, p.h, &parent);
        else ours = std::make_unique<h3::ui::CombatCreatureSubWindow>(mine.ui, world, p.x, p.y, p.w, p.h, &parent, 1);
        ok &= Same(t, std::string(p.what) + ": x", x, ours->x);
        ok &= Same(t, std::string(p.what) + ": y", y, ours->y);
        ok &= Same(t, std::string(p.what) + ": width", w, ours->width);
        ok &= Same(t, std::string(p.what) + ": height", h, ours->height);
    }
    CHECK(ok);
}

TEST(HdLayout_CombatPlaces) {
    if (!HiRezStand()) SKIP("a stand copy with <UI.HiRezCore> = 1 only");
    const char* t = "HdLayout_CombatPlaces";
    Large mine;
    const ScreenLayout& l = h3::ui::Layout();
    bool ok = true;
    // viewArmy's LoHook: the window's x and y (esi, edi) before its clamp; HD jumps over the original's.
    using LoHandler = int(__stdcall*)(void*, void*);
    int cases = 0;
    for (int x = -l.centerX - 300; x < l.w + 300; x += 37)
        for (int y = -l.centerY - 300; y < l.h + 300; y += 41) {
            int32_t context[16] = {};
            context[6] = x - 149, context[7] = y - 140;
            reinterpret_cast<LoHandler>(HdSod() + 0x393e0)(nullptr, context);
            const auto place = h3::ui::screens::BattleArmyPlace(x, y);
            ok &= Same(t, "army x at " + std::to_string(x), context[6], place.first);
            ok &= Same(t, "army y at " + std::to_string(y), context[7], place.second);
            ++cases;
            if (!ok) break;
        }
    // The end of the battle darkens and updates the whole surface; the placement phase's end updates it.
    ok &= Same(t, "doVictory: the darkening's height", I32(0x47714e), l.h);
    ok &= Same(t, "doVictory: the darkening's width", I32(0x477153), l.w);
    ok &= Same(t, "doVictory: the update's height", I32(0x477168), l.h);
    ok &= Same(t, "doVictory: the update's width", I32(0x47716d), l.w);
    ok &= Same(t, "endPlacementPhase: the update's height", I32(0x472da8), l.h);
    ok &= Same(t, "endPlacementPhase: the update's width", I32(0x472dad), l.w);
    ok &= Same(t, "open: the update's height", I32(0x462bca), l.h);
    ok &= Same(t, "open: the update's width", I32(0x462bcf), l.w);
    ok &= Same(t, "the results: the update's height", I32(0x47167a), l.h);
    ok &= Same(t, "the results: the update's width", I32(0x47167f), l.w);
    ok &= Same(t, "a help text's middle: the height", I32(0x4725e4), l.h);
    ok &= Same(t, "a help text's middle: the width", I32(0x472604), l.w);
    std::printf("%s: %d places\n", t, cases);
    CHECK(ok);
}

TEST(HdCombat_Bar) {
    if (!HiRezStand()) SKIP("a stand copy with <UI.HiRezCore> = 1 only");
    const char* t = "HdCombat_Bar";
    Large mine;
    const h3::ui::CombatBarLook l = h3::ui::CombatBarLook::Of(mine.ui);
    auto name = [](uint32_t at) {
        const char* p = reinterpret_cast<const char*>(uintptr_t(uint32_t(I32(at))));
        return std::string(p, strnlen(p, 32));
    };
    // HD's own numbers after its look at the screen's height (HD_SOD 0x0104ad56).
    bool ok = Same(t, "the taller bar", HdVar("HD.UI.Ext.CombatMgr") & 1, l.tall);
    ok &= Same(t, "the tall meeting", HdVar("HD.UI.Ext.SwapMgr") == 2, h3::ui::Layout().TallHdWindows());
    struct Place {
        const char* what;
        uint32_t y, x;
        int ourX, ourY;
        bool wideX;
    };
    const Place places[] = {{"surrender", 0x46b2ce, 0x46b2d0, l.surrenderX, l.buttonY, false},
                            {"retreat", 0x46b353, 0x46b355, l.retreatX, l.buttonY, false},
                            {"options", 0x46b3d8, 0x46b3da, l.optionsX, l.buttonY, false},
                            {"auto", 0x46b45d, 0x46b45f, l.autoX, l.buttonY, true},
                            {"spell", 0x46b4e5, 0x46b4e7, l.spellX, l.buttonY, true},
                            {"wait", 0x46b56d, 0x46b56f, l.waitX, l.buttonY, true},
                            {"defend", 0x46b5f5, 0x46b5f7, l.defendX, l.buttonY, true},
                            {"log", 0x46b806, 0x46b808, l.logX, l.logY, true},
                            {"log up", 0x46b87d, 0x46b87f, l.scrollX, l.scrollUpY, true},
                            {"log down", 0x46b916, 0x46b918, l.scrollX, l.scrollDownY, true}};
    for (const Place& p : places) {
        ok &= Same(t, std::string(p.what) + ": y", U8(p.y), p.ourY);
        ok &= Same(t, std::string(p.what) + ": x", p.wideX ? I32(p.x) : U8(p.x), p.ourX);
    }
    ok &= Same(t, "the bar's picture " + name(0x46b7a4), name(0x46b7a4) == l.control, 1);
    ok &= Same(t, "the placement bar's picture " + name(0x46bbc4), name(0x46bbc4) == l.placement, 1);
    CHECK(ok);
}

// HD's main handler of UI.Battle.ShowAlwaysHeroInfo (0x01048ec0) over random messages, mana and panel states, the image's
// hero panel functions and the original main trapped; against HdHeroInfo and the rule of CombatManager::Main.
TEST(HdCombat_HeroInfo) {
    if (!HiRezStand()) SKIP("a stand copy with <UI.HiRezCore> = 1 only");
    const char* t = "HdCombat_HeroInfo";
    Large mine;
    if (h3::ui::Layout().w <= h3::ui::HdHeroInfo::kWiderThan) SKIP("a screen wider than 955 only");
    int32_t& flag = *reinterpret_cast<int32_t*>(HdSod() + 0x10cba64);
    uint32_t& chain = *reinterpret_cast<uint32_t*>(HdSod() + 0x10cba60);
    uint32_t* manaWas = reinterpret_cast<uint32_t*>(HdSod() + 0x10cbba4);
    int32_t& level = *reinterpret_cast<int32_t*>(uintptr_t(0x698818));
    int32_t& quick = *reinterpret_cast<int32_t*>(uintptr_t(0x6987cc));
    const int32_t flagKept = flag, levelKept = level, quickKept = quick;
    const uint32_t chainKept = chain;
    int shownCalls = 0, unshown = 0, mismatches = 0;
    {
        calltrap::Traps traps;
        std::string hd;
        traps.Add(0x46c760, 3, calltrap::Conv::Callee, [&](const calltrap::Call&) { hd += "U"; return 0u; });
        std::vector<uint8_t> panels[2] = {std::vector<uint8_t>(0x100), std::vector<uint8_t>(0x100)};
        auto side = [&](uint32_t at) { return at == uint32_t(uintptr_t(panels[1].data())) ? 1 : 0; };
        traps.Add(0x46c940, 0, calltrap::Conv::Callee, [&](const calltrap::Call& c) {
            hd += "S" + std::to_string(side(c.ecx));
            *reinterpret_cast<uint8_t*>(uintptr_t(c.ecx + 0x58)) = 1;
            return 0u;
        });
        traps.Add(0x46c9c0, 0, calltrap::Conv::Callee, [&](const calltrap::Call& c) {
            hd += "H" + std::to_string(side(c.ecx));
            *reinterpret_cast<uint8_t*>(uintptr_t(c.ecx + 0x58)) = 0;
            return 0u;
        });
        void* table[0x10] = {};
        const auto original = traps.Thunk(2, calltrap::Conv::Callee, [&](const calltrap::Call&) { hd += "M"; return 1u; });
        table[0x2c / 4] = traps.Thunk(2, calltrap::Conv::Callee, [&](const calltrap::Call&) {
            return uint32_t(uintptr_t(original));
        });
        const uint32_t hook = uint32_t(uintptr_t(table));
        chain = uint32_t(uintptr_t(&hook));
        std::vector<uint8_t> manager(0x14000), window(0x100), heroes[2] = {std::vector<uint8_t>(0x500), std::vector<uint8_t>(0x500)};
        auto put = [](uint8_t* at, const void* p) {
            const uint32_t v = uint32_t(uintptr_t(p));
            std::memcpy(at, &v, 4);
        };
        put(&manager[0x132fc], window.data());
        put(&window[0x74], panels[0].data()), put(&window[0x78], panels[1].data());
        h3::ui::HdHeroInfo ours;
        bool shown[2] = {};
        manaWas[0] = manaWas[1] = 0;
        std::mt19937 r(20261223);
        for (int i = 0; i < 4000; ++i) {
            // The settings do not change between the messages here: the key I writes HD's ini file, not called.
            if (i % 200 == 0) {
                flag = r() % 4 != 0, level = int32_t(r() % 3), quick = r() % 5 == 0;
                for (int s = 0; s < 2; ++s) shown[s] = false, panels[s][0x58] = 0;
            }
            const bool stays = flag && level;
            for (int s = 0; s < 2; ++s) {
                put(&manager[size_t(0x53cc + 4 * s)], r() % 6 ? heroes[s].data() : nullptr);
                if (r() % 5 == 0) heroes[s][0x18] = uint8_t(r() % 3), heroes[s][0x19] = uint8_t(r() % 2);
            }
            int32_t msg[8] = {r() % 4 ? 4 : 1, 0x1e};
            hd.clear();
            reinterpret_cast<int(__stdcall*)(void*, void*, void*)>(HdSod() + 0x48ec0)(nullptr, manager.data(), msg);
            std::string my;
            if (msg[0] == 1) {
                my = "M";
                if (!stays) my += "H0H1", shown[0] = shown[1] = false;
            } else {
                for (int s = 0; s < 2 && !quick; ++s) {
                    uint32_t hero;
                    std::memcpy(&hero, &manager[size_t(0x53cc + 4 * s)], 4);
                    if (!hero) continue;
                    if (ours.Refresh(s, uint16_t(heroes[s][0x18] | heroes[s][0x19] << 8), shown[s], stays))
                        my += "US" + std::to_string(s), shown[s] = true, ++shownCalls;
                }
                my += "M";
            }
            unshown += my.find('H') != std::string::npos;
            const bool same = my == hd && shown[0] == (panels[0][0x58] != 0) && shown[1] == (panels[1][0x58] != 0);
            if (!same && mismatches++ < 5) std::printf("    %s: message %d: HD %s, ours %s\n", t, i, hd.c_str(), my.c_str());
        }
    }
    chain = chainKept, flag = flagKept, level = levelKept, quick = quickKept;
    std::printf("%s: 4000 messages, %d panels shown, %d taken away\n", t, shownCalls, unshown);
    CHECK(mismatches == 0 && shownCalls > 50 && unshown > 50);
}

// HD's builder with the image's constructors trapped: the window, each widget's rectangle, the text, what it does with
// the slider.
TEST(HdCombat_LogWindow) {
    if (!HiRezStand()) SKIP("a stand copy with <UI.HiRezCore> = 1 only");
    const char* t = "HdCombat_LogWindow";
    Large mine;
    struct Made {
        int id, x, y, w, h;
        std::string what;
    };
    constexpr uint32_t kCombatManager = 0x699420;
    constexpr int kSliderStates = 23;  // what the trapped scroller's slider says
    for (int lineCount : {1, 9, 60}) {
        std::vector<std::string> lines;
        for (int i = 0; i < lineCount; ++i) lines.push_back("The {Pikemen} do " + std::to_string(i * 7) + " damage.");
        std::vector<Made> hd;
        Made window{};
        int sliderState = -1, sliderOn = -1, boxPlayer = -1, boxBar = -1, modal = 0, deleted = 0;
        {
            calltrap::Traps traps;
            std::vector<std::unique_ptr<uint8_t[]>> memory;
            auto fresh = [&](uint32_t size) {
                memory.push_back(std::make_unique<uint8_t[]>(size + 0x100));
                std::memset(memory.back().get(), 0, size + 0x100);
                return uint32_t(uintptr_t(memory.back().get()));
            };
            traps.Add(0x617492, 1, calltrap::Conv::Cdecl, [&](const calltrap::Call& c) { return fresh(c.A(0)); });
            traps.Add(0x41afa0, 5, calltrap::Conv::Callee, [&](const calltrap::Call& c) {
                window = {c.I(4), c.I(0), c.I(1), c.I(2), c.I(3), ""};
                std::memcpy(reinterpret_cast<uint8_t*>(uintptr_t(c.ecx)) + 0x18, c.args, 16);
                return c.ecx;
            });
            traps.Add(0x4ce6e0, 0, calltrap::Conv::Callee, [](const calltrap::Call&) { return 5u; });  // the local player
            const uint32_t base = uint32_t(uintptr_t(HdSod()));
            DWORD oldProtect = 0;  // the DLL's code is read-only; the traps write their jumps into it
            for (uint32_t at : {0xcbd20u, 0x5460u})
                CHECK(VirtualProtect(HdSod() + at, 5, PAGE_EXECUTE_READWRITE, &oldProtect) != 0);
            traps.Add(base + 0xcbd20, 7, calltrap::Conv::Cdecl, [&](const calltrap::Call& c) {
                hd.push_back({c.I(4), c.I(0), c.I(1), c.I(2), c.I(3), "box"});
                boxBar = c.I(5), boxPlayer = c.I(6);
                return fresh(0x40);
            });
            traps.Add(base + 0x5460, 1, calltrap::Conv::Callee, [](const calltrap::Call& c) { return c.A(0); });
            void* sliderTable[0x20] = {};
            sliderTable[0x38 / 4] = traps.Thunk(1, calltrap::Conv::Callee, [&](const calltrap::Call& c) {
                sliderState = c.I(0);
                return 0u;
            });
            sliderTable[0x24 / 4] = traps.Thunk(1, calltrap::Conv::Callee, [&](const calltrap::Call& c) {
                sliderOn = c.I(0) & 0xff;
                return 0u;
            });
            int32_t slider[0x20] = {};
            slider[0] = int32_t(uintptr_t(sliderTable)), slider[0x48 / 4] = kSliderStates;
            traps.Add(0x5ba360, 8, calltrap::Conv::Callee, [&](const calltrap::Call& c) {
                hd.push_back({0, c.I(1), c.I(2), c.I(3), c.I(4),
                              std::string(reinterpret_cast<const char*>(uintptr_t(c.A(0)))) + "|" +
                                  reinterpret_cast<const char*>(uintptr_t(c.A(5))) + "|" + std::to_string(c.I(6)) + "|" +
                                  std::to_string(c.I(7))});
                const uint32_t s = uint32_t(uintptr_t(slider));
                std::memcpy(reinterpret_cast<uint8_t*>(uintptr_t(c.ecx)) + 0x54, &s, 4);
                return c.ecx;
            });
            traps.Add(0x455bd0, 11, calltrap::Conv::Callee, [&](const calltrap::Call& c) {
                hd.push_back({c.I(4), c.I(0), c.I(1), c.I(2), c.I(3),
                              std::string(reinterpret_cast<const char*>(uintptr_t(c.A(5)))) + "|" + std::to_string(c.I(9))});
                return c.ecx;
            });
            // The window's own DoModal and deleting destructor.
            uint32_t* table = reinterpret_cast<uint32_t*>(HdSod() + 0x1149e0);
            const uint32_t doModal = table[6], destroy = table[0];
            traps.Add(doModal, 1, calltrap::Conv::Callee, [&](const calltrap::Call&) { return uint32_t(++modal); });
            traps.Add(destroy, 1, calltrap::Conv::Callee, [&](const calltrap::Call&) { return uint32_t(++deleted); });

            struct Text {
                uint32_t allocator, text, length, room;
            };
            std::vector<Text> texts;
            std::vector<uint32_t> pointers;
            for (const std::string& line : lines)
                texts.push_back({0, uint32_t(uintptr_t(line.c_str())), uint32_t(line.size()), uint32_t(line.size())});
            for (const Text& x : texts) pointers.push_back(uint32_t(uintptr_t(&x)));
            std::vector<uint8_t> manager(0x14000), combatWindow(0x100);
            const uint32_t w = uint32_t(uintptr_t(combatWindow.data())), first = uint32_t(uintptr_t(pointers.data())),
                           last = first + uint32_t(4 * pointers.size());
            std::memcpy(&combatWindow[0x58], &first, 4);
            std::memcpy(&combatWindow[0x5c], &last, 4);
            std::memcpy(&manager[0x132fc], &w, 4);
            uint32_t& global = *reinterpret_cast<uint32_t*>(uintptr_t(kCombatManager));
            const uint32_t was = global;
            global = uint32_t(uintptr_t(manager.data()));
            // Centred on the window manager's screen.
            uint32_t& wm = *reinterpret_cast<uint32_t*>(uintptr_t(0x6992d0));
            const uint32_t wmWas = wm;
            uint8_t fakeWm[0x80] = {}, bitmap[0x40] = {};
            const int size[2] = {h3::ui::Layout().w, h3::ui::Layout().h};
            std::memcpy(bitmap + 0x24, size, 8);
            const uint32_t bitmapAt = uint32_t(uintptr_t(bitmap));
            std::memcpy(fakeWm + 0x40, &bitmapAt, 4);
            wm = uint32_t(uintptr_t(fakeWm));
            reinterpret_cast<void(__cdecl*)()>(HdSod() + 0x211d0)();
            wm = wmWas;
            global = was;
        }
        h3::ui::CombatLogWindow ours(mine.ui, lines, 5);
        const ScreenLayout& l = h3::ui::Layout();
        bool ok = Same(t, "x", window.x, ours.x + l.centerX);
        ok &= Same(t, "y", window.y, ours.y + l.centerY);
        ok &= Same(t, "width", window.w, ours.width);
        ok &= Same(t, "height", window.h, ours.height);
        ok &= Same(t, "type", window.id, int(ours.type));
        ok &= Same(t, "widgets", (long long)hd.size(), (long long)ours.widgets.size());
        ok &= Same(t, "shown and deleted once", modal * 10 + deleted, 11);
        for (size_t i = 0; i < hd.size() && i < ours.widgets.size(); ++i) {
            const h3::ui::Widget& w = *ours.widgets[i];
            const std::string at = "widget " + std::to_string(i) + ": ";
            if (i != 1) ok &= Same(t, at + "id", hd[i].id, w.id);
            ok &= Same(t, at + "x", hd[i].x, w.x);
            ok &= Same(t, at + "y", hd[i].y, w.y);
            ok &= Same(t, at + "width", hd[i].w, w.width);
            ok &= Same(t, at + "height", hd[i].h, w.height);
        }
        ok &= Same(t, "the box's status line", boxBar, 0);
        ok &= Same(t, "the box's player", boxPlayer, 5);
        std::string all;
        for (const std::string& line : lines) all += line + "\n";
        if (hd.size() == 3) {
            ok &= Same(t, "the text", hd[1].what == all + "|medfont.fnt|1|0", 1);
            if (hd[1].what != all + "|medfont.fnt|1|0") std::printf("  HD: %s\n", hd[1].what.c_str());
            ok &= Same(t, "the button " + hd[2].what, hd[2].what == "iCancel.def|28", 1);
        }
        ok &= Same(t, "the slider's place", sliderState, kSliderStates - 1);
        ok &= Same(t, "the slider on", sliderOn, 1);
        if (ours.text->slider) {
            ok &= Same(t, "ours: the slider's place", ours.text->slider->numStates - 1, ours.text->slider->currentState);
        }
        // The window's own handler (0x01021480) over messages: what it answers and leaves in the message.
        {
            calltrap::Traps traps;
            int shown = 0, value = 0;
            traps.Add(0x5fed80, 2, calltrap::Conv::Callee, [&](const calltrap::Call& c) { return uint32_t(shown = c.I(0) * 16 + c.I(1)); });
            traps.Add(0x41b120, 1, calltrap::Conv::Callee, [](const calltrap::Call&) { return 0u; });  // the network's pump
            void* sliderTable[0x20] = {};
            sliderTable[0x40 / 4] = traps.Thunk(0, calltrap::Conv::Callee, [&](const calltrap::Call&) { return uint32_t(++value); });
            void* fakeSlider[0x20] = {sliderTable};
            void* fakeText[0x20] = {};
            fakeText[0x54 / 4] = fakeSlider;
            void* fakeWindow[0x28] = {HdSod() + 0x1149e0};
            fakeWindow[0x1e] = fakeText;
            uint32_t& wm = *reinterpret_cast<uint32_t*>(uintptr_t(0x6992d0));
            const uint32_t wmWas = wm;
            uint8_t fakeWm[0x80] = {};
            wm = uint32_t(uintptr_t(fakeWm));
            int closed = 0;
            for (int id : {1, 2, 4, 0x200})
                for (int x : {0, 1, 0xa, 0xc, 0xd, 0x1c, 0x23})
                    for (int y : {0, 1, 0x1c, 0x7801, 0x7802}) {
                        int32_t raw[8] = {id, x, y};
                        const int theirs = reinterpret_cast<int(__stdcall*)(void*, void*)>(HdSod() + 0x21480)(fakeWindow, raw);
                        h3::ui::Message m{};
                        m.id = decltype(m.id)(id), m.codeX = x, m.codeY = y;
                        const int my = h3::ui::CombatLogWindow::Closes(m) ? h3::ui::kForward : 0;
                        const std::string at = "message " + std::to_string(id) + " " + std::to_string(x) + " " + std::to_string(y) + ": ";
                        ok &= Same(t, at + "the answer", theirs, my);
                        ok &= Same(t, at + "id", raw[0], int(m.id));
                        ok &= Same(t, at + "code", raw[1], m.codeX);
                        ok &= Same(t, at + "code 2", raw[2], m.codeY);
                        closed += my == 2;
                    }
            wm = wmWas;
            ok &= Same(t, "the slider shown and the text moved once", shown * 10 + value, 0x56 * 10 + 1);
            ok &= Same(t, "messages that close", closed, 11);
        }
        CHECK(ok);
    }
}
