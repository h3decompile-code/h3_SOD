// Block C2: HD's creature panel of the town screen and the window that recruits every dwelling's creatures
// (HD.UI.Ext.TownMgr, filled by UI.HiRezCore's town screen; re/notes/hd_mod.md "Block C2"). HD_SOD.dll's own functions
// run on the stand-in town manager of hd_town_stand.h, ours over the same random games.
//   HdTown_RecruitMax   0x0100c9c0 (Ctrl / Alt + a click): the result, the army, the resources, the dwelling's rest.
//   HdTown_Panel        the hook of townManager::main (0x0100f670) over the panel: hovers, presses, releases with and
//                       without the keys; the pressed cell's pixels (0x010cd5e0) and the picture put back (0x010cd920).
//   HdTown_BuyAll       0x0100e1c0: the window's widgets, then random scripts through its handler (0x0100dce0), the
//                       sliders' functions and the refresh (0x0100d410), the payment after it closes.
//   HdTown_DigitField   the keys the amounts' field takes (0x010cca10).
#include "difftest/hd_town_stand.h"

#include <memory>

#include "h3/content/text.h"
#include "h3/res/lod.h"
#include "h3/res/overlay.h"
#include "h3/town/hd_buy_all.h"
#include "h3/ui/hd_box.h"
#include "h3/ui/hd_click_rects.h"
#include "h3/ui/screens/hd_buy_all_window.h"
#include "h3/ui/widgets.h"

namespace {
namespace buy = h3::town::hdbuy;
using h3::ui::HdClickRects;

constexpr uint32_t kRecruitMaxRva = 0xc9c0, kBuyAllRva = 0xe1c0, kBuyAllHandlerRva = 0xdce0, kKeyStateRva = 0x4eb0;
constexpr uint32_t kRectsRva = 0x11a1d4, kRectsClearRva = 0xcd300, kRectsAddRva = 0xcd170;
constexpr uint32_t kUnderRva = 0x11a13c, kPressedPictureRva = 0x11a1c4;
constexpr uint32_t kPlayerResources = 0x9c, kCreatureCost = 0x20, kCreatureDef = 0xc, kTownRecruits = 0x16;
constexpr int kKeyControl = 0x11, kKeyAlt = 0x12;

// The panel's places in the town's window (HdLayout_TownWindow compares them with HD's own calls).
const std::vector<HdClickRects::Rect>& PanelRects() {
    static const std::vector<HdClickRects::Rect> r = {
        {0xe, 0x1ca, 0x30, 0x22},  {0x45, 0x1ca, 0x30, 0x22}, {0x7c, 0x1ca, 0x30, 0x22},
        {0xb3, 0x1ca, 0x30, 0x22}, {0xe, 0x1fa, 0x30, 0x22},  {0x45, 0x1fa, 0x30, 0x22},
        {0x7c, 0x1fa, 0x30, 0x22}, {0xb3, 0x1fa, 0x30, 0x22}, {0x7a, 0x19d, 0x26, 0x26}};
    return r;
}

// HD's code page made writable for a trap over one of its functions.
uint32_t HdCode(uint32_t rva) {
    DWORD old = 0;
    VirtualProtect(HdSod() + rva, 16, PAGE_EXECUTE_READWRITE, &old);
    return U(HdSod() + rva);
}

// The creatures' prices and picture names, which ImageCalls leaves out.
void FillCreatures(ImageCalls& image, const std::vector<h3::game::CreatureInfo>& creatures) {
    for (size_t i = 0; i < size_t(h3::game::kCreatureCount) && i < creatures.size(); ++i) {
        const uint32_t def = U(creatures[i].defName.c_str());
        std::memcpy(&image.creatures[i * kCreatureSize + kCreatureDef], &def, 4);
        std::memcpy(&image.creatures[i * kCreatureSize + kCreatureCost], creatures[i].cost, 28);
    }
}
void RandomResources(std::mt19937& r, h3::map::PlayerState& p) {
    const bool rich = r() % 3 == 0;
    for (size_t k = 0; k < p.resources.size(); ++k)
        p.resources[k] = r() % 12 == 0 ? 0 : k == 6 ? int32_t(r() % (rich ? 200000 : 20000)) : int32_t(r() % (rich ? 300 : 30));
}
int32_t* HdResources(ImageCalls& image, int player) {
    return reinterpret_cast<int32_t*>(uintptr_t(image.PlayerAt(player) + kPlayerResources));
}
// The army of the garrison's row, the player's resources and the town's dwellings after a purchase.
std::string OurState(const h3::map::NewMapGame& g, int player, const h3::town::ArmyRef* army) {
    std::string s = "army" + (army ? ArmyText(army->types, army->counts) : std::string(" none")) + " resources";
    for (int32_t v : g.players[size_t(player)].resources) s += " " + std::to_string(v);
    s += " dwellings";
    for (int16_t v : g.towns[0].recruits) s += " " + std::to_string(uint16_t(v));
    return s;
}
std::string HdState(ImageCalls& image, int player) {
    std::string s = "army" + image.image.Army(1) + " resources";
    for (int k = 0; k < 7; ++k) s += " " + std::to_string(HdResources(image, player)[k]);
    s += " dwellings";
    const uint16_t* n = reinterpret_cast<const uint16_t*>(image.image.Town(0) + kTownRecruits);
    for (size_t k = 0; k < std::size(h3::game::TownState().recruits); ++k) s += " " + std::to_string(n[k]);
    return s;
}
// One more creature kind in the garrison's row now and then: an army that takes the bought ones, or has no slot.
void FullArmy(std::mt19937& r, h3::game::TownState& t) {
    if (r() % 4) return;
    for (int k = 0; k < 7; ++k)
        if (t.garrisonTypes[k] == -1) t.garrisonTypes[k] = int32_t(100 + k), t.garrisonCounts[k] = 1;
}

// A town manager of ours over the case, and the image's one built from it.
struct Managers {
    Contexts ctx;
    sc::TownManager m;
    Managers(OursOnly& o, ImageCalls& image, int local, int current) : ctx(o, local, current), m(o.world, ctx.tw) {
        m.Open();
        g_base = &m.Window();
        image.image.Build(o.game, 0, m, nullptr);
        std::memcpy(&image.image.mgr[0x1cc], m.state.currentDwelling.data(), m.state.currentDwelling.size());
        std::memcpy(HdResources(image, local), o.game.players[size_t(local)].resources.data(), 28);
        image.Start(local, local, current);
    }
    ~Managers() {
        m.Close();
        g_base = nullptr;
    }
    buy::Buyer Buyer(OursOnly& o, int local) {
        buy::Buyer b;
        b.town = &o.game.towns[0];
        b.dwelling = m.state.currentDwelling;
        b.creatures = &o.port->db.creatures;
        b.resources = o.game.players[size_t(local)].resources.data();
        if (m.garrisonStrip->group) b.army = *m.garrisonStrip->group;
        return b;
    }
};
void Locals(OursOnly& o, int local, int current) {
    o.world.localPlayer = o.world.watchPlayer = local;
    o.world.currentPlayer = current;
    o.world.netLocalPlayer = local;
    o.world.townToView = 0;
    o.world.refused = o.world.crashed = false;
}
}  // namespace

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

TEST(HdTown_RecruitMax) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    OursOnly* op = Ours();
    if (!op) SKIP("no game data");
    OursOnly& o = *op;
    HdFields fields;
    hd::OriginalWith original({});
    ImageCalls image(*o.port);
    FillCreatures(image, o.port->db.creatures);
    const auto hdRecruit =
        reinterpret_cast<int32_t(__stdcall*)(void*, int, int, int, void*, void*)>(HdSod() + kRecruitMaxRva);
    std::mt19937 r(6101);
    std::map<int32_t, int> results;
    int bad = 0, cases = 0;
    const int n = test::Cases(2400);
    for (int c = 0; c < n && bad < 10; ++c) {
        const int local = int(r() % 8);
        RandomGame(r, o, local);
        if (o.game.playerTowns[size_t(local)].count == 0) continue;
        o.game.towns[0].owner = int8_t(local);
        RandomResources(r, o.game.players[size_t(local)]);
        FullArmy(r, o.game.towns[0]);
        Locals(o, local, local);
        Managers both(o, image, local, local);
        const buy::Buyer b = both.Buyer(o, local);
        if (o.world.refused || !b.Valid()) continue;
        ++cases;
        for (int step = 0; step < 4 && bad < 10; ++step) {
            const int level = int(r() % 8);
            const bool upgraded = r() % 2 != 0;
            const int32_t hd = hdRecruit(image.image.mgr.data(), level, upgraded ? 0 : 1, 0, nullptr, nullptr);
            const int32_t ours = buy::RecruitMax(b, level, upgraded);
            ++results[hd > 0 ? 1 : hd];
            const std::string want = HdState(image, local), got = OurState(o.game, local, &b.army);
            if (hd != ours || want != got)
                ++bad, test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " level " + std::to_string(level) + ": HD " +
                                                          std::to_string(hd) + " " + want + " ours " + std::to_string(ours) + " " + got);
        }
    }
    o.world.netLocalPlayer = -1;
    std::printf("HdTown_RecruitMax: %d cases", cases);
    for (const auto& [k, times] : results) std::printf(", %d: %d", k, times);
    std::printf("\n");
    CHECK_EQ(bad, 0);
    for (int32_t k : {1, -2, -3, -4, -5}) CHECK(results[k] > 0);
}

TEST(HdTown_Panel) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    OursOnly* op = Ours();
    if (!op) SKIP("no game data");
    OursOnly& o = *op;
    HdFields fields;
    h3::mod::Current().hd.commonFiles = true;
    h3::res::FileOverlay files;  // the pictures of the window for every dwelling
    files.AddFolder(hd::HdDir() + "\\_HD3_Data\\Common");
    const h3::res::FileOverlay* const savedOverlay = o.st.ctx.overlay;
    o.st.ctx.overlay = &files;
    Speech russian;
    const int32_t savedShow = *HdVar("HD.Town.ShowAvailableCreatures");
    hd::OriginalWith original({});
    uistand::PrepareImageDecoders();
    ImageCalls image(*o.port);
    FillCreatures(image, o.port->db.creatures);
    FakeHook hook(image.traps, image.traps.Thunk(1, Conv::Callee, [&](const Call&) { return ++image.originals, 1u; }));
    const auto hdMain = reinterpret_cast<int32_t(__stdcall*)(void*, void*, void*)>(HdSod() + kMainRva);
    calltrap::Traps traps;
    int key = 0;
    traps.Add(HdCode(kKeyStateRva), 1, Conv::Callee, [&](const Call& c) { return uint32_t(c.I(0) == key); });
    const auto note = [&](uint32_t at, int args, const char* name) {
        traps.Add(at, args, Conv::Callee, [&image, name](const Call&) { return image.events.push_back(name), 0u; });
    };
    note(HdCode(kBuyAllRva), 1, "all");
    note(0x551960, 3, "recruit");  // recruitUnit::recruitUnit(town, dwelling, 1)
    traps.Add(0x4b0770, 1, Conv::Callee, [](const Call&) { return 0u; });  // executive::doDialog
    note(0x5d2d50, 0, "portal");
    traps.Add(0x5d5810, 0, Conv::Callee, [](const Call&) { return 0u; });  // redrawTownScreen
    // The image's screen for the pressed cells.
    std::vector<uint16_t> screen(800 * 600);
    uistand::RefBitmap screenBitmap;
    screenBitmap.Set(800, 600, 1600, screen.data());
    std::vector<std::array<int, 4>> updates;
    traps.Add(0x603190, 4, Conv::Callee, [&](const Call& c) { return updates.push_back({c.I(0), c.I(1), c.I(2), c.I(3)}), 0u; });
    // HD's two pictures under a pressed cell are made at the first press, from the screen's size.
    traps.Add(0x617492, 0, Conv::Cdecl, [](const Call& c) { return U(std::calloc(1, c.A(0) + 16)); });
    HdAt(kUnderRva) = HdAt(kPressedPictureRva) = 0;
    // HD's rectangles, through its own functions.
    void* rects = HdSod() + kRectsRva;
    reinterpret_cast<void(__thiscall*)(void*)>(HdSod() + kRectsClearRva)(rects);
    for (const auto& q : PanelRects())
        reinterpret_cast<void(__thiscall*)(void*, int, int, int, int)>(HdSod() + kRectsAddRva)(rects, q.x, q.y, q.w, q.h);
    std::mt19937 r(6102);
    std::map<std::string, int> seen;
    std::string sampleHd, sampleOurs;
    int bad = 0, cases = 0, hovers = 0, presses = 0, bought = 0, away = 0, refused = 0;
    const int n = test::Cases(1200);
    for (int c = 0; c < n && bad < 10; ++c) {
        const int local = int(r() % 8), current = r() % 10 == 0 ? (local + 1) % 8 : local;
        RandomGame(r, o, local);
        if (o.game.playerTowns[size_t(local)].count == 0) continue;
        RandomResources(r, o.game.players[size_t(local)]);
        FullArmy(r, o.game.towns[0]);
        Locals(o, local, current);
        const bool show = r() % 2 != 0;
        *HdVar("HD.Town.ShowAvailableCreatures") = show;
        h3::mod::Current().hd.showAvailable = show;
        Managers both(o, image, local, current);
        sc::TownManager& m = both.m;
        *reinterpret_cast<uint32_t*>(&image.wm[0x40]) = U(screenBitmap.raw);
        m.Window().hdPanel.Clear();
        for (const auto& q : PanelRects()) m.Window().hdPanel.Add(q.x, q.y, q.w, q.h);
        image.image.PutSelection(Get(m));
        if (o.world.refused) continue;
        // The panel's texts and the growth as HD's setBonusDisplay hook leaves them (HdTown_ShowAvailable).
        int32_t* growth = reinterpret_cast<int32_t*>(HdSod() + kGrowthRva);
        for (size_t k = 0; k < 8; ++k) {
            image.widgetText[k] = m.Window().growthBonusText[k]->text;
            growth[k] = show ? int32_t(m.hdGrowth[k]) : 0;  // without the option nothing of HD's fills them
        }
        ++cases;
        for (int step = 0; step < 6 && bad < 10; ++step) {
            std::string d;
            const auto& q = PanelRects()[r() % PanelRects().size()];
            // Inside, on the edges, beside.
            const int edge = int(r() % 6);
            int x = q.x + (edge == 0 ? 0 : edge == 1 ? q.w : edge == 2 ? q.w + 1 : edge == 3 ? -1 : int(r() % uint32_t(q.w)));
            int y = q.y + (edge == 4 ? q.h : int(r() % uint32_t(q.h)));
            Message msg;
            msg.mouseX = x, msg.mouseY = y;
            image.events.clear();
            image.originals = 0;
            o.windows.clear();
            o.host.dialogs.clear();
            o.st.input->head = o.st.input->tail = 0;
            if (r() % 3 == 0) {
                msg.id = 4;
                msg.codeX = x, msg.codeY = y;
                image.hover = m.Window().FindWidget(x, y);
                image.widgetText[8].clear();
                RawMessage raw(msg);
                hdMain(&hook, image.image.mgr.data(), raw.v);
                m.statusText = "none";
                h3::ui::Widget* status = m.Window().GetWidget(sc::TownScreenWindow::kStatusText);
                auto* line = static_cast<h3::ui::TextWidget*>(status);
                line->SetText("");
                m.Main(msg);
                const std::string mine = line->text, hd = image.widgetText[8];
                if (image.originals == 0) {
                    ++hovers;
                    if (mine.empty()) d += " HD told '" + hd + "'";
                    const bool all = q.w == 0x26;
                    if (hd != mine) d += " status '" + mine + "' HD '" + hd + "'";
                    if (!all) sampleHd = hd, sampleOurs = mine;
                } else if (m.statusText.find("{Growth") != std::string::npos || m.statusText.find("{Available") != std::string::npos) {
                    d += " ours told '" + mine + "'";
                }
            } else {
                // A press and its release: at the same place, or away from it.
                key = r() % 3 == 0 ? kKeyControl : r() % 2 ? kKeyAlt : 0;
                msg.id = 0x200;
                msg.codeX = 12;
                msg.codeY = 0x94;
                msg.qualifier = key == kKeyControl ? h3::ui::kModControl : key == kKeyAlt ? h3::ui::kModAlt : 0;
                screen.assign(o.st.myScreen.begin(), o.st.myScreen.begin() + 800 * 600);
                updates.clear();
                const size_t blits = o.st.host.blits.size();
                RawMessage raw(msg);
                const int32_t hdRet = hdMain(&hook, image.image.mgr.data(), raw.v);
                Message work = msg;
                const int ret = m.Main(work);
                const bool pressed = image.originals == 0;
                presses += pressed;
                if (pressed && (ret != hdRet || o.st.host.blits.size() != blits + 1 || updates.size() != 1)) d += " press";
                const auto pixels = [&](const char* when) {
                    int differ = 0;
                    for (size_t k = 0; k < screen.size(); ++k) differ += screen[k] != o.st.myScreen[k];
                    if (differ) d += std::string(" ") + std::to_string(differ) + " pixels " + when;
                };
                if (pressed) pixels("pressed");
                if (r() % 5 == 0) msg.mouseX += int(r() % 90), ++away;
                msg.codeX = 13;
                image.originals = 0;
                updates.clear();
                // The picture is back when the click's work begins: the screens differ after it (HD's redraws are trapped).
                RawMessage up(msg);
                const int32_t hdUp = hdMain(&hook, image.image.mgr.data(), up.v);
                const HdClickRects::Rect under = pressed ? PanelRects()[size_t(m.Window().hdPanel.Find(x, y))] : HdClickRects::Rect{};
                if (pressed && (updates.empty() || updates[0] != std::array<int, 4>{under.x, under.y, under.w, under.h}))
                    d += " not put back";
                work = msg;
                const int mineUp = m.Main(work);
                if (o.world.refused) {
                    ++refused;
                    break;
                }
                if (image.originals == 0) {
                    if (mineUp != hdUp) d += " return " + std::to_string(mineUp);
                    const bool window = !o.windows.empty() || !o.host.dialogs.empty();
                    for (const std::string& e : image.events) ++seen[e];
                    const bool wants = !image.events.empty();
                    // The recruit window of the port and the one for every dwelling open for the town's owner alone; HD's
                    // are trapped at their start.
                    const bool own = o.game.towns[0].owner == local;
                    if (wants != window && !(wants && !own)) d += wants ? " HD opened " + image.events[0] : " window opened";
                    if (wants && window && !o.windows.empty() &&
                        (image.events[0] == "all") != (o.windows[0].find("BuyAll") != std::string::npos))
                        d += " HD " + image.events[0] + " ours " + o.windows[0];
                    if (!wants) {
                        const std::string want = HdState(image, local);
                        const h3::town::ArmyRef* army = m.garrisonStrip->group ? &*m.garrisonStrip->group : nullptr;
                        const std::string got = OurState(o.game, local, army);
                        if (want != got) d += " HD " + want + " ours " + got;
                        ++bought;
                    }
                    for (size_t k = 0; k < 8 && show; ++k)
                        if (m.Window().growthBonusText[k]->text != image.widgetText[k])
                            d += " text " + std::to_string(k) + " '" + m.Window().growthBonusText[k]->text + "' HD '" + image.widgetText[k] + "'";
                    if (Get(m).Text() != image.image.GetSelection().Text()) d += " selection";
                } else if (!o.windows.empty()) {
                    d += " window opened";
                }
            }
            if (!d.empty())
                ++bad, test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + "." + std::to_string(step) + " " + MsgText(msg) + " at " +
                                                          std::to_string(x) + "," + std::to_string(y) + " show " + std::to_string(show) + ":" + d);
        }
    }
    reinterpret_cast<void(__thiscall*)(void*)>(HdSod() + kRectsClearRva)(rects);
    HdAt(kUnderRva) = HdAt(kPressedPictureRva) = 0;  // pictures of this test's screen
    *HdVar("HD.Town.ShowAvailableCreatures") = savedShow;
    o.world.netLocalPlayer = -1;
    o.st.ctx.overlay = savedOverlay;
    std::printf("HdTown_Panel: %d cases, %d hovers (HD '%s', ours '%s'), %d presses, %d away, %d bought at once, %d refused", cases,
                hovers, sampleHd.c_str(), sampleOurs.c_str(), presses, away, bought, refused);
    for (const auto& [k, times] : seen) std::printf(", %s: %d", k.c_str(), times);
    std::printf("\n");
    CHECK_EQ(bad, 0);
    CHECK(hovers > 0 && presses > 0 && bought > 0 && seen["recruit"] > 0 && seen["all"] > 0 && seen["portal"] > 0);
    CHECK(refused < cases / 10);
}

// ---- The window for every dwelling ----
namespace {
constexpr uint32_t kWindowVtableRva = 0x1149e0, kSliderFunctionsRva = 0x1145e0, kAddWidgetFront = 0xcb240, kBoxRva = 0xcbd20,
                   kFieldRva = 0xccdc0, kHelpRva = 0x5300, kFieldMainRva = 0xcca10;
constexpr uint32_t kTimer = 0x6989e8, kSmallFont = 0x698a58;

// A widget of HD's window: the constructor's arguments, then what HD's calls make of it.
struct FakeWidget {
    std::array<uint32_t, 0x40> raw{};  // the object
    std::string kind, text, font;
    int x = 0, y = 0, w = 0, h = 0, id = 0, color = 0, justify = 0, style = 0, frame = 0, key = 0, page = 0;
    bool enabled = true;
    int states = 0, state = 0;
};
std::string Line(const FakeWidget& f, const void* picture) {
    std::string s = f.kind;
    for (int v : {f.id, f.x, f.y, f.w, f.h}) s += " " + std::to_string(v);
    if (f.kind == "text" || f.kind == "field" || f.kind == "status")
        s += " '" + f.text + "' " + f.font + " " + std::to_string(f.color) + " " + std::to_string(f.justify);
    if (f.kind == "slider") s += " " + std::to_string(f.states) + " " + std::to_string(f.state) + " page " + std::to_string(f.page);
    if (f.kind == "button") s += " key " + std::to_string(f.key);
    if (f.kind == "icon") s += " frame " + std::to_string(f.frame);
    char b[32];
    std::snprintf(b, sizeof b, " %p", picture);
    return s + (picture ? b : "") + (f.enabled ? "" : " disabled");
}
}  // namespace

TEST(HdTown_BuyAll) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    OursOnly* op = Ours();
    if (!op) SKIP("no game data");
    OursOnly& o = *op;
    HdFields fields;
    h3::mod::Current().hd.commonFiles = true;
    h3::res::FileOverlay files;
    files.AddFolder(hd::HdDir() + "\\_HD3_Data\\Common");
    const h3::res::FileOverlay* const savedOverlay = o.st.ctx.overlay;
    o.st.ctx.overlay = &files;
    hd::OriginalWith original({});
    ImageCalls image(*o.port);
    FillCreatures(image, o.port->db.creatures);
    const h3::game::GameTexts& texts = o.port->db.texts;
    std::vector<const char*> general;
    for (int i = 0; i < 600; ++i) general.push_back(sc::TextLine(texts, h3::game::TextFileId::General, i));
    *reinterpret_cast<uint32_t*>(&image.text[0x20]) = U(general.data());
    *reinterpret_cast<uint32_t*>(&image.text[0x24]) = U(general.data() + general.size());
    // Help.txt's own lines: HD asks for them by their number in the file.
    std::vector<std::string> help;
    {
        h3::res::LodArchive lod;
        std::vector<uint8_t> bytes;
        if (lod.Open(test::OriginalDir() + "/Data/H3bitmap.lod"))
            for (int i = 0; i < int(lod.Entries().size()) && bytes.empty(); ++i)
                if (_stricmp(lod.Entries()[size_t(i)].name, "help.txt") == 0) lod.Read(i, bytes);
        std::string line;
        bool quoted = false;
        for (uint8_t b : bytes) {
            if (b == '"') quoted = !quoted;
            if (b == '\n' && !quoted) {
                help.push_back(line.substr(0, line.find_first_of("\t\r")));
                line.clear();
            } else {
                line += char(b);
            }
        }
        for (std::string& s : help)
            if (s.size() > 1 && s[0] == '"') s = s.substr(1, s.size() - 2);
    }
    CHECK(help.size() > 0x22b);
    if (help.size() <= 0x22b) return;
    const uint32_t savedTimer = At<uint32_t>(kTimer), savedFont = At<uint32_t>(kSmallFont);
    std::vector<uint8_t> font(0x40, 0);
    font[0x21] = uint8_t(o.st.ui.GetFont("smalfont.fnt")->Height());
    At<uint32_t>(kSmallFont) = U(font.data());
    uistand::RefBitmap screenBitmap;
    screenBitmap.Set(800, 600, 1600, nullptr);
    *reinterpret_cast<uint32_t*>(&image.wm[0x40]) = U(screenBitmap.raw);
    h3::Random rng;
    h3::Random* const savedRng = o.st.ui.rng;
    o.st.ui.rng = &rng;

    calltrap::Traps traps;
    std::vector<std::unique_ptr<FakeWidget>> made;
    std::vector<FakeWidget*> order;  // the window's widgets
    std::map<uint32_t, const void*> pictures;  // the image's stand-in pictures: ours of the same name
    std::vector<std::unique_ptr<std::array<uint32_t, 0x20>>> pictureObjects;
    std::vector<std::unique_ptr<std::vector<uint8_t>>> memory;
    std::vector<void*> pictureVt(16, traps.Thunk(0, Conv::Callee, [](const Call&) { return 0u; }));
    std::map<std::string, uint32_t> byName;
    const auto picture = [&](const char* name, bool def) {
        std::string k = name;
        for (char& ch : k) ch = char(std::tolower(uint8_t(ch)));
        uint32_t& at = byName[k];
        if (at) return at;
        pictureObjects.push_back(std::make_unique<std::array<uint32_t, 0x20>>());
        auto& p = *pictureObjects.back();
        p[0] = U(pictureVt.data());
        at = U(p.data());
        if (def) {
            const h3::res::Def* s = o.st.ui.GetSprite(name);
            pictures[at] = s;
            if (s) p[0x30 / 4] = s->width, p[0x34 / 4] = s->height;
        } else {
            const h3::res::Pcx8Resource* b = o.st.ui.GetBitmap816(name);
            pictures[at] = b;
            if (b) p[0x24 / 4] = uint32_t(b->pcx.width), p[0x28 / 4] = uint32_t(b->pcx.height);
        }
        return at;
    };
    const auto text = [](uint32_t p) { return p ? std::string(reinterpret_cast<const char*>(uintptr_t(p))) : std::string(); };
    const auto of = [&](uint32_t p) -> FakeWidget& {
        for (auto& f : made)
            if (U(f->raw.data()) == p) return *f;
        test::Fail(__FILE__, __LINE__, "a widget HD did not make");
        static FakeWidget none;
        return none;
    };
    int drawn = 0, windowDraws = 0, frames = 0;
    std::vector<void*> widgetVt(32, traps.Thunk(0, Conv::Callee, [](const Call&) { return 0u; }));
    widgetVt[0x10 / 4] = traps.Thunk(0, Conv::Callee, [&](const Call&) { return ++drawn, 0u; });
    widgetVt[0x24 / 4] = traps.Thunk(1, Conv::Callee, [&](const Call& c) { return of(c.ecx).enabled = (c.A(0) & 0xff) != 0, 0u; });
    widgetVt[0x34 / 4] = traps.Thunk(1, Conv::Callee, [&](const Call& c) {
        FakeWidget& f = of(c.ecx);
        if (f.kind == "slider")
            f.states = c.I(0) > 0 ? c.I(0) : 1, f.state = 0;
        else
            f.text = text(c.A(0));
        return 0u;
    });
    widgetVt[0x38 / 4] = traps.Thunk(1, Conv::Callee, [&](const Call& c) {
        FakeWidget& f = of(c.ecx);
        f.state = c.I(0) < 0 ? 0 : c.I(0) >= f.states ? f.states - 1 : c.I(0);
        return 0u;
    });
    // operator new gives a widget's own memory; the constructors name what it is.
    traps.Add(0x617492, 0, Conv::Cdecl, [&](const Call& c) {
        if (c.A(0) == 0x9c) {
            memory.push_back(std::make_unique<std::vector<uint8_t>>(0x100, uint8_t(0)));
            return U(memory.back()->data());
        }
        made.push_back(std::make_unique<FakeWidget>());
        return U(made.back()->raw.data());
    });
    uint8_t* window = nullptr;
    traps.Add(0x41afa0, 5, Conv::Callee, [&](const Call& c) {
        window = reinterpret_cast<uint8_t*>(uintptr_t(c.ecx));
        for (int k = 0; k < 4; ++k) std::memcpy(window + 0x18 + 4 * k, &c.args[k], 4);
        std::memcpy(window + 0x10, &c.args[4], 4);
        return c.ecx;
    });
    const auto base = [&](const Call& c, const char* kind, int idAt) -> FakeWidget& {
        FakeWidget& f = of(c.ecx);
        f.kind = kind;
        f.x = c.I(0), f.y = c.I(1), f.w = c.I(2), f.h = c.I(3), f.id = c.I(idAt);
        f.raw[0] = U(widgetVt.data());
        f.raw[1] = U(window);
        f.raw[4] = uint32_t(f.id);
        const int16_t place[4] = {int16_t(f.x), int16_t(f.y), int16_t(f.w), int16_t(f.h)};
        std::memcpy(&f.raw[0x18 / 4], place, 8);  // HD sizes its pictures and buttons there after they are made
        return f;
    };
    traps.Add(0x5bc6a0, 11, Conv::Callee, [&](const Call& c) {
        FakeWidget& f = base(c, "text", 7);
        f.text = text(c.A(4)), f.font = text(c.A(5)), f.color = c.I(6), f.justify = c.I(8);
        return c.ecx;
    });
    traps.Add(0x5bcb70, 11, Conv::Callee, [&](const Call& c) {
        FakeWidget& f = base(c, "status", 8);
        f.text = text(c.A(4)), f.font = text(c.A(5)), f.color = c.I(7), f.justify = c.I(9);
        f.raw[0x50 / 4] = picture(text(c.A(6)).c_str(), false);
        return c.ecx;
    });
    traps.Add(0x44ffa0, 7, Conv::Callee, [&](const Call& c) {
        FakeWidget& f = base(c, "picture", 4);
        f.style = c.I(6);
        if (c.A(5)) f.raw[0x30 / 4] = picture(text(c.A(5)).c_str(), false);
        return c.ecx;
    });
    traps.Add(0x4ea800, 11, Conv::Callee, [&](const Call& c) {
        FakeWidget& f = base(c, "icon", 4);
        f.frame = c.I(6), f.style = c.I(10);
        f.raw[0x30 / 4] = picture(text(c.A(5)).c_str(), true);
        return c.ecx;
    });
    traps.Add(0x455bd0, 11, Conv::Callee, [&](const Call& c) {
        FakeWidget& f = base(c, "button", 4);
        f.key = c.I(9), f.style = c.I(10);
        f.raw[0x30 / 4] = picture(text(c.A(5)).c_str(), true);
        return c.ecx;
    });
    traps.Add(0x5963c0, 10, Conv::Callee, [&](const Call& c) {
        FakeWidget& f = base(c, "slider", 4);
        f.states = c.I(5), f.page = c.I(8);
        return c.ecx;
    });
    traps.Add(HdCode(kFieldRva), 14, Conv::Callee, [&](const Call& c) {
        made.push_back(std::make_unique<FakeWidget>());
        FakeWidget& f = *made.back();
        Call d = c;
        d.ecx = U(f.raw.data());
        base(d, "field", 10);
        f.text = text(c.A(5)), f.font = text(c.A(6)), f.color = c.I(7), f.justify = c.I(8), f.page = c.I(4);
        return d.ecx;
    });
    traps.Add(HdCode(kBoxRva), 7, Conv::Callee, [&](const Call& c) {
        made.push_back(std::make_unique<FakeWidget>());
        FakeWidget& f = *made.back();
        f.kind = "box", f.x = c.I(0), f.y = c.I(1), f.w = c.I(2), f.h = c.I(3), f.style = c.I(5), f.frame = c.I(6);
        f.raw[0] = U(widgetVt.data());
        return U(f.raw.data());
    });
    traps.Add(HdCode(kAddWidgetFront), 2, Conv::Callee, [&](const Call& c) {
        return order.insert(order.begin(), &of(c.A(0))), 0u;
    });
    traps.Add(0x5fe2d0, 3, Conv::Callee, [](const Call&) { return 0u; });  // the window's vector: `order` stands for it
    traps.Add(0x5ff270, 2, Conv::Callee, [&](const Call& c) { return order.push_back(&of(c.A(0))), 0u; });
    traps.Add(0x55aa10, 0, Conv::Callee, [&](const Call& c) { return picture(text(c.ecx).c_str(), false); });
    traps.Add(0x55c9c0, 0, Conv::Callee, [&](const Call& c) { return picture(text(c.ecx).c_str(), true); });
    traps.Add(0x5ff5b0, 1, Conv::Callee, [&](const Call& c) {
        for (FakeWidget* f : order)
            if (f->id == c.I(0)) return U(f->raw.data());
        return 0u;
    });
    int hovered = -1;
    traps.Add(0x5ff9a0, 2, Conv::Callee, [&](const Call&) { return hovered < 0 ? 0u : U(order[size_t(hovered)]->raw.data()); });
    traps.Add(0x41b120, 1, Conv::Callee, [](const Call&) { return 0u; });
    traps.Add(0x4eb140, 0, Conv::Callee, [&](const Call&) { return ++frames, 0u; });
    uint32_t clock = 0;
    traps.Add(0x4f8970, 0, Conv::Callee, [&](const Call&) { return clock += 7; });
    static const char* helpText = nullptr;
    std::string helpLine;
    traps.Add(HdCode(kHelpRva), 2, Conv::Callee, [&](const Call& c) {
        helpLine = help[size_t(c.I(0))];
        helpText = helpLine.c_str();
        return U(&helpText);
    });

    // HD's window class: its table's destructor, draw, doModal and exitDialog.
    uint32_t* vt = reinterpret_cast<uint32_t*>(HdSod() + kWindowVtableRva);
    DWORD old = 0;
    VirtualProtect(vt, 0x40, PAGE_READWRITE, &old);
    const std::vector<uint32_t> savedVt(vt, vt + 0x10);
    bool exited = false;
    std::function<void()> modal;
    vt[0] = U(traps.Thunk(1, Conv::Callee, [](const Call&) { return 0u; }));
    vt[0x14 / 4] = U(traps.Thunk(3, Conv::Callee, [&](const Call&) { return ++windowDraws, 0u; }));
    vt[0x18 / 4] = U(traps.Thunk(1, Conv::Callee, [&](const Call&) { return modal(), 0u; }));
    vt[0x38 / 4] = U(traps.Thunk(1, Conv::Callee, [&](const Call&) { return exited = true, 2u; }));
    const auto hdHandler = reinterpret_cast<int32_t(__stdcall*)(void*, void*)>(HdSod() + kBuyAllHandlerRva);
    const uint32_t* hdSliders = reinterpret_cast<const uint32_t*>(HdSod() + kSliderFunctionsRva);

    std::mt19937 r(6103);
    int bad = 0, cases = 0, steps = 0, paid = 0, animated = 0, hovers = 0, missing = 0, toggles = 0;
    std::map<int, int> columns;
    const int n = test::Cases(1200);
    for (int c = 0; c < n && bad < 6; ++c) {
        const int local = int(r() % 8), current = r() % 8 == 0 ? (local + 1) % 8 : local;
        RandomGame(r, o, local);
        if (o.game.playerTowns[size_t(local)].count == 0) continue;
        h3::game::TownState& t = o.game.towns[0];
        t.owner = int8_t(local);
        if (r() % 2)
            for (int b = 30; b < 44; ++b)
                if (r() % 4) t.built |= h3::game::BuildingBit(b), t.builtIncluded |= h3::game::BuildingBit(b);
        RandomResources(r, o.game.players[size_t(local)]);
        FullArmy(r, t);
        Locals(o, local, current);
        Managers both(o, image, local, current);
        const buy::Buyer buyer = both.Buyer(o, local);
        if (o.world.refused || !buyer.Valid()) continue;
        std::vector<int> list;
        if (!buy::BuyAllOrder(buyer).Resources(list)) {  // HD reads the text pointers as costs there
            ++missing;
            continue;
        }
        made.clear(), order.clear(), memory.clear();
        exited = false;
        ++cases;
        modal = [&] {
            sc::HdBuyAllWindow w(o.world, buyer);
            std::string d;
            const int32_t* hdPlace = reinterpret_cast<const int32_t*>(window + 0x18);
            if (hdPlace[0] != w.x || hdPlace[1] != w.y || hdPlace[2] != w.width || hdPlace[3] != w.height ||
                *reinterpret_cast<const uint32_t*>(window + 0x10) != 0x12)
                d += " place " + std::to_string(w.x) + "," + std::to_string(w.y) + " HD " + std::to_string(hdPlace[0]) + "," +
                     std::to_string(hdPlace[1]);
            ++columns[(w.width - 0x24) / 0x6c];
            const auto compare = [&](const std::string& when) {
                if (order.size() != w.widgets.size())
                    d += " " + when + ": widgets " + std::to_string(w.widgets.size()) + " HD " + std::to_string(order.size());
                for (size_t k = 0; k < order.size() && k < w.widgets.size() && d.empty(); ++k) {
                    FakeWidget& f = *order[k];
                    const h3::ui::Widget* ours = w.widgets[k];
                    FakeWidget g;
                    g.x = ours->x, g.y = ours->y, g.w = ours->width, g.h = ours->height, g.id = ours->id;
                    const void* mine = nullptr;
                    if (auto* e = dynamic_cast<const h3::ui::TextEntry*>(ours)) {
                        g.kind = "field", g.text = e->text, g.color = e->color, g.justify = int(e->justify);
                        g.font = e->font == o.st.ui.GetFont(f.font.c_str()) ? f.font : "another";
                        if (!e->autoDraw || e->maxLength != f.page) g.kind = "field of another size";
                    } else if (auto* b = dynamic_cast<const h3::ui::BitmapBackedTextWidget*>(ours)) {
                        g.kind = "status", g.text = b->text, g.color = b->color, g.justify = int(b->justify), mine = b->image;
                        g.font = b->font == o.st.ui.GetFont(f.font.c_str()) ? f.font : "another";
                    } else if (auto* x = dynamic_cast<const h3::ui::TextWidget*>(ours)) {
                        g.kind = "text", g.text = x->text, g.color = x->color, g.justify = int(x->justify);
                        g.font = x->font == o.st.ui.GetFont(f.font.c_str()) ? f.font : "another";
                    } else if (auto* i = dynamic_cast<const h3::ui::IconWidget*>(ours)) {
                        g.kind = "icon", mine = i->sprite, g.frame = f.id < 100 ? 0 : i->frame;
                    } else if (auto* u = dynamic_cast<const h3::ui::Button*>(ours)) {
                        g.kind = "button", mine = u->icon, g.key = u->hotKeys.empty() ? 0 : u->hotKeys[0];
                    } else if (auto* s = dynamic_cast<const h3::ui::Slider*>(ours)) {
                        g.kind = "slider", g.states = s->numStates, g.state = s->currentState, g.page = s->pageSize;
                    } else if (auto* p = dynamic_cast<const h3::ui::BitmapBorder*>(ours)) {
                        g.kind = "picture", mine = p->image;
                    } else if (dynamic_cast<const h3::ui::HdBox*>(ours)) {
                        g.kind = "box";
                    }
                    if (f.kind == "slider") f.page = 0x12;
                    if (f.raw[1]) {
                        int16_t place[4];
                        std::memcpy(place, &f.raw[0x18 / 4], 8);
                        f.x = place[0], f.y = place[1], f.w = place[2], f.h = place[3];
                    }
                    g.enabled = (ours->status & h3::ui::kStDisabled) == 0;
                    const uint32_t hdPicture = f.kind == "status" ? f.raw[0x50 / 4] : f.kind == "slider" ? 0 : f.raw[0x30 / 4];
                    const std::string want = Line(f, hdPicture ? pictures[hdPicture] : nullptr), got = Line(g, mine);
                    if (want != got) d += " " + when + " widget " + std::to_string(k) + ": HD " + want + " ours " + got;
                }
            };
            compare("at the start");
            const int length = int(r() % 14);
            for (int step = 0; step < length && d.empty() && !exited; ++step, ++steps) {
                const int level = int(r() % 7), what = int(r() % 9);
                Message msg;
                std::string when = "step " + std::to_string(step) + " (" + std::to_string(what) + " level " + std::to_string(level) + ")";
                const bool has = w.order.has[size_t(level)];
                if (what < 2) {  // the level's slider
                    if (!has) continue;
                    const int state = int(r() % 60);
                    reinterpret_cast<void(__fastcall*)(int, void*)>(uintptr_t(hdSliders[level]))(state, window);
                    for (h3::ui::Widget* wd : w.widgets)
                        if (auto* s = dynamic_cast<h3::ui::Slider*>(wd); s && s->id == 0x28 + level) s->function(state, &w);
                } else {
                    static const int kIds[] = {0x14, 0x32, 0x3c};
                    if (what == 2) {
                        msg.id = 4;
                        const size_t k = r() % w.widgets.size();
                        msg.mouseX = w.widgets[k]->x + int(r() % uint32_t(std::max<int>(1, w.widgets[k]->width)));
                        msg.mouseY = w.widgets[k]->y + int(r() % uint32_t(std::max<int>(1, w.widgets[k]->height)));
                        const h3::ui::Widget* at = w.FindWidgetPtr(msg.mouseX, msg.mouseY);
                        hovered = -1;
                        for (size_t j = 0; j < w.widgets.size(); ++j)
                            if (w.widgets[j] == at) hovered = int(j);
                        ++hovers;
                    } else {
                        msg.id = 0x200;
                        msg.codeX = 13;
                        msg.codeY = what == 3 ? 3 : what == 8 ? (r() % 3 ? 1 : 2) : kIds[r() % 3] + level;
                        if (msg.codeY >= 0x14 && msg.codeY < 0x1b) ++toggles;
                        if (what == 8 && r() % 3) continue;  // not too soon
                        when += " id " + std::to_string(msg.codeY);
                    }
                    // The clock: before the next frame, at it, long after it.
                    const uint32_t now = o.st.ui.Time();
                    clock = now;
                    const uint32_t due = r() % 2 ? now + 5000 : now - uint32_t(r() % 300);
                    At<uint32_t>(kTimer) = due;
                    o.st.ui.timers[0] = due;
                    frames = 0;
                    RawMessage raw(msg);
                    const int32_t hdRet = hdHandler(window, raw.v);
                    Message work = msg;
                    const int ret = w.WindowHandler(work);
                    if (exited || what == 2) {
                        if (hdRet != ret) d += " return " + std::to_string(ret) + " HD " + std::to_string(hdRet);
                    }
                    if (At<uint32_t>(kTimer) != uint32_t(o.st.ui.timers[0]))
                        d += " timer " + std::to_string(int32_t(o.st.ui.timers[0] - due)) + " HD " + std::to_string(int32_t(At<uint32_t>(kTimer) - due));
                    if (frames) {
                        ++animated;
                        if (frames != int(std::count(w.order.has.begin(), w.order.has.end(), true))) d += " frames";
                    }
                }
                if (o.world.refused) d += " refused at " + std::to_string(o.world.refusedAt);
                compare(when);
            }
            const uint32_t hdBought = *reinterpret_cast<const uint32_t*>(window + 0x78);
            if ((hdBought != 0) != w.bought) d += " bought";
            if (w.bought && local == current) w.order.Pay(buyer), ++paid;
            if (!d.empty()) ++bad, test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + ":" + d);
        };
        reinterpret_cast<void(__stdcall*)(void*)>(HdSod() + kBuyAllRva)(image.image.mgr.data());
        const std::string want = HdState(image, local), got = OurState(o.game, local, &buyer.army);
        if (want != got) ++bad, test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " paid: HD " + want + " ours " + got);
    }
    for (size_t k = 0; k < savedVt.size(); ++k) vt[k] = savedVt[k];
    At<uint32_t>(kTimer) = savedTimer;
    At<uint32_t>(kSmallFont) = savedFont;
    o.st.ui.rng = savedRng;
    o.st.ctx.overlay = savedOverlay;
    o.world.netLocalPlayer = -1;
    std::printf("HdTown_BuyAll: %d windows (columns", cases);
    for (const auto& [k, times] : columns) std::printf(" %d: %d", k, times);
    std::printf("), %d steps, %d hovers, %d creature clicks, %d animated, %d paid, %d with a resource of HD's loop past the first\n", steps,
                hovers, toggles, animated, paid, missing);
    CHECK_EQ(bad, 0);
    CHECK(cases > 0 && steps > cases && hovers > 0 && toggles > 0 && animated > 0 && paid > 0 && columns.size() >= 5);
}

TEST(HdTown_DigitField) {
    if (!HdSod()) SKIP("HD_SOD.dll not loaded");
    OursOnly* op = Ours();
    if (!op) SKIP("no game data");
    OursOnly& o = *op;
    HdFields fields;
    std::mt19937 r(6104);
    int bad = 0, taken = 0, keys = 0;
    calltrap::Traps traps;
    bool reached = false;
    traps.Add(0x5bb500, 1, Conv::Callee, [&](const Call&) { return reached = true, 0u; });  // textEntryWidget::main
    std::array<uint32_t, 0x20> field{};
    field[0x74 / 4] = 2;  // the digits' flag
    const auto hdMain = reinterpret_cast<int32_t(__thiscall*)(void*, void*)>(HdSod() + kFieldMainRva);
    RandomGame(r, o, 0);
    h3::game::TownState& t = o.game.towns[0];
    t.owner = 0;
    for (int b = 30; b < 44; ++b) t.built |= h3::game::BuildingBit(b), t.builtIncluded |= h3::game::BuildingBit(b);
    Locals(o, 0, 0);
    buy::Buyer b;
    b.town = &t;
    for (size_t k = 0; k < b.dwelling.size(); ++k) b.dwelling[k] = uint8_t(k);
    b.creatures = &o.port->db.creatures;
    b.resources = o.game.players[0].resources.data();
    b.army = {t.garrisonTypes, t.garrisonCounts};
    sc::HdBuyAllWindow w(o.world, b);
    h3::ui::TextEntry* entry = nullptr;
    for (h3::ui::Widget* wd : w.widgets)
        if (auto* e = dynamic_cast<h3::ui::TextEntry*>(wd)) entry = e;
    CHECK(entry != nullptr);
    if (!entry) return;
    for (int id : {h3::ui::kMsgKeyDown, h3::ui::kMsgKeyUp})
        for (int code = 0; code < 256; ++code, ++keys) {
            Message msg;
            msg.id = id;
            msg.codeX = code;
            reached = false;
            RawMessage raw(msg);
            hdMain(field.data(), raw.v);
            // A field without the focus lets the key through to the next widget; HD's filter takes it.
            Message work = msg;
            const bool through = entry->Main(work) != h3::ui::kConsume;
            taken += reached;
            if (through != reached) ++bad, std::printf("HdTown_DigitField: message %d key %#x: HD %d ours %d\n", id, code, reached, through);
        }
    std::printf("HdTown_DigitField: %d keys, %d of them the field's\n", keys, taken);
    CHECK_EQ(bad, 0);
    CHECK_EQ(taken, 2 * 18);
}
