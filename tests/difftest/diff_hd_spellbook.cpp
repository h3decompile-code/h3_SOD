// Block D1 / B2: HD Mod's extended spell book as a whole (HD.UI.Ext.SpellBook), every pixel of the 800x600 16-bit
// screen, on the screens' stand (GOG). The stand cannot load HD's DLLs, so HD's machine code comes to it: the option's
// 121 patches of TSpellbookWindow's constructor, gotoPage and windowHandler as HD writes them into the English exe
// (re/patchmap/hd_spellbook_bytes.csv; HdUi_SpellBookBytes checks the file against the running HD Mod) are written at
// the same places of the GOG image, whose three functions are the same code 0x300 lower. Three patches hold addresses
// and are resolved here: the two pictures' names and the call of hero::getManaCost.
// What is not HD's own code here, and where that is compared with HD's: the constructor hook's moves
// (HdUi_SpellBookHook) and the two pictures' decoding (HdResources_Bitmaps); the image gets both ready-made.
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/hero_stand.h"
#include "difftest/screen_stand.h"
#include "h3/mod/options.h"
#include "h3/res/overlay.h"
#include "h3/ui/screens/spellbook.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::screens;
using h3::game::HeroState;

namespace {

constexpr uint32_t kCtor = 0x59bdf0, kDtor = 0x59c8f0;  // GOG
constexpr uint32_t kGetBitmap816 = 0x55a800;
constexpr uint32_t kEngToGog = 0x300;                   // the three functions' distance
constexpr uint32_t kSitePicture = 0x59c21e, kSiteStatusBar = 0x59ca0d, kSiteManaCall = 0x59d73f;
constexpr uint32_t kGetManaCostEng = 0x4e54b0, kGetItemEng = 0x5ff5b0;
constexpr size_t kBitmap816Size = 0x56c;

uint8_t* Mem(uint32_t a) { return reinterpret_cast<uint8_t*>(uintptr_t(a)); }

struct Site {
    uint32_t eng;
    std::vector<uint8_t> original, hd;
};
std::vector<uint8_t> Bytes(const std::string& hex) {
    std::vector<uint8_t> out;
    for (size_t i = 0; i + 1 < hex.size(); i += 2) out.push_back(uint8_t(std::stoi(hex.substr(i, 2), nullptr, 16)));
    return out;
}
std::vector<Site> Sites() {
    std::vector<Site> out;
    std::ifstream f(std::string(H3_REPO_DIR) + "/re/patchmap/hd_spellbook_bytes.csv");
    std::string line;
    std::getline(f, line);
    while (std::getline(f, line)) {
        const size_t a = line.find(','), b = line.find(',', a + 1);
        if (b == std::string::npos) continue;
        while (!line.empty() && line.back() == '\r') line.pop_back();
        out.push_back({uint32_t(std::stoul(line.substr(0, a), nullptr, 16)), Bytes(line.substr(a + 1, b - a - 1)),
                       Bytes(line.substr(b + 1))});
    }
    return out;
}

// HD's bytes in the image for a scope.
class HdBook {
public:
    std::string error;
    int written = 0;
    explicit HdBook(const std::vector<Site>& sites) {
        for (const Site& s : sites) {
            uint8_t* p = Mem(s.eng - kEngToGog);
            std::vector<uint8_t> hd = s.hd;
            const bool address = s.eng == kSitePicture || s.eng == kSiteStatusBar || s.eng == kSiteManaCall;
            // the settings' reads (mov eax, [address]) hold the GOG address: only the opcode is compared
            const size_t same = address ? 0 : s.original[0] == 0xa1 || s.original[0] == 0xe8 ? 1 : s.original.size();
            if (std::memcmp(p, s.original.data(), same) != 0) error = "the GOG code differs at " + std::to_string(s.eng);
            if (s.eng == kSitePicture || s.eng == kSiteStatusBar) {
                const char* name = SpellbookLayoutOf(true).picture;
                if (s.eng == kSiteStatusBar) name = SpellbookLayoutOf(true).statusBar;
                std::memcpy(hd.data(), &name, 4);
            } else if (s.eng == kSiteManaCall) {
                const uint32_t target = ref::Addr{kGetManaCostEng, 0};
                const int32_t rel = int32_t(target - (s.eng - kEngToGog + 5));
                std::memcpy(hd.data() + 1, &rel, 4);
            }
            saved_.push_back({p, std::vector<uint8_t>(p, p + hd.size())});
            std::memcpy(p, hd.data(), hd.size());
            ++written;
        }
    }
    ~HdBook() {
        for (size_t i = saved_.size(); i-- > 0;) std::memcpy(saved_[i].first, saved_[i].second.data(), saved_[i].second.size());
    }
    HdBook(const HdBook&) = delete;
    HdBook& operator=(const HdBook&) = delete;

private:
    std::vector<std::pair<uint8_t*, std::vector<uint8_t>>> saved_;
};

// GetBitmap816 of the image for HD's two pictures: objects made from ours' decoded ones, never released to 0.
struct HdPicture {
    std::string name;
    std::unique_ptr<h3::res::Pcx8Resource> ours;
    alignas(8) uint8_t object[kBitmap816Size];
};
std::vector<std::unique_ptr<HdPicture>> g_pictures;
uint8_t g_entry[5], g_jump[5];
int g_served = 0;
void* __fastcall GetBitmap816Hook(const char* name) {
    for (auto& p : g_pictures)
        if (_stricmp(p->name.c_str(), name) == 0) {
            ++g_served;
            int32_t refs;
            std::memcpy(&refs, p->object + 0x18, 4);
            ++refs;
            std::memcpy(p->object + 0x18, &refs, 4);
            return p->object;
        }
    std::memcpy(Mem(kGetBitmap816), g_entry, 5);
    void* r = ref::CallFast<void*>(kGetBitmap816, name);
    std::memcpy(Mem(kGetBitmap816), g_jump, 5);
    return r;
}

class SpellBookPictures {
public:
    bool ok = true;
    explicit SpellBookPictures(const h3::res::FileOverlay& overlay) {
        // an original picture's object gives the class pointers of the picture and of its palettes
        const uint8_t* model = ref::CallFast<const uint8_t*>(kGetBitmap816, "spelroll.pcx");
        for (const char* n : {SpellbookLayoutOf(true).picture, SpellbookLayoutOf(true).statusBar}) {
            const std::string* path = overlay.Find(h3::res::OverlayPictureName(n).c_str());
            auto p = std::make_unique<HdPicture>();
            p->name = n;
            if (path) p->ours = h3::res::LoadBmp8(*path, n);
            if (!p->ours) {
                ok = false;
                return;
            }
            const h3::res::Pcx8& x = p->ours->pcx;
            std::memcpy(p->object, model, kBitmap816Size);
            const int32_t head[] = {0, 1000, int32_t(x.bufSize), int32_t(x.bufSize), x.width, x.height, x.scanline};
            std::memcpy(p->object + 0x14, head, sizeof head);
            const uint8_t* pixels = x.pixels.data();
            std::memcpy(p->object + 0x30, &pixels, 4);
            std::memcpy(p->object + 0x50, x.pal16.data(), 0x200);
            std::memcpy(p->object + 0x26c, x.pal888.data(), 0x300);
            g_pictures.push_back(std::move(p));
        }
        std::memcpy(g_entry, Mem(kGetBitmap816), 5);
        const int32_t rel = int32_t(uint32_t(uintptr_t(&GetBitmap816Hook)) - (kGetBitmap816 + 5));
        g_jump[0] = 0xe9;
        std::memcpy(g_jump + 1, &rel, 4);
        std::memcpy(Mem(kGetBitmap816), g_jump, 5);
        hooked_ = true;
    }
    ~SpellBookPictures() {
        if (hooked_) std::memcpy(Mem(kGetBitmap816), g_entry, 5);
        g_pictures.clear();
    }

private:
    bool hooked_ = false;
};

// What HD's constructor hook (HD_SOD 0x01013c10) does after the original's body, on the image's window.
void HdConstructorHook(uint8_t* window) {
    const int32_t type = 2, rect[4] = {0, 0, 800, 600};
    std::memcpy(window + 0x10, &type, 4);
    std::memcpy(window + 0x18, rect, 16);
    const ref::Addr getItem{kGetItemEng, 0};
    if (uint8_t* w = ref::CallThis<uint8_t*>(getItem, static_cast<void*>(window), int(SpellbookWindow::kBackground))) {
        const int16_t size[2] = {800, 600};
        std::memcpy(w + 0x1c, size, 4);
    }
    const SpellbookMove* moves = SpellbookHdMoves();
    for (int i = 0; i < kSpellbookHdMoveCount; ++i)
        if (uint8_t* w = ref::CallThis<uint8_t*>(getItem, static_cast<void*>(window), moves[i].id)) {
            const int16_t at[2] = {int16_t(moves[i].x), int16_t(moves[i].y)};
            std::memcpy(w + 0x18, at, 4);
        }
}

struct Rect {
    int x, y, w, h;
};
struct Gestures {
    scrstand::Screens& s;
    std::mt19937& r;
    void At(int x, int y, int down, int up) {
        Message m;
        m.codeX = m.mouseX = x;
        m.codeY = m.mouseY = y;
        m.id = kMsgMouseMove;
        s.Post(m);
        if (!down) return;
        m.id = down;
        s.Post(m);
        m.id = up;
        s.Post(m);
    }
    void Hover(const Rect& t) { At(X(t), Y(t), 0, 0); }
    void Click(const Rect& t) { At(X(t), Y(t), kMsgLeftDown, kMsgLeftUp); }
    void RightClick(const Rect& t) { At(X(t), Y(t), kMsgRightDown, kMsgRightUp); }
    void Key(int code) {
        Message k;
        k.id = kMsgKeyDown;
        k.codeX = code;
        s.Post(k);
        k.id = kMsgKeyUp;
        s.Post(k);
    }
    int X(const Rect& t) { return t.x + int(r() % unsigned(t.w > 0 ? t.w : 1)); }
    int Y(const Rect& t) { return t.y + int(r() % unsigned(t.h > 0 ? t.h : 1)); }
};

// H3_BOOK_SHOT=<folder>: the opened books of the first cases as PPM, HD's code's and ours (to look at).
void SaveShot(const std::vector<uint16_t>& px, const std::string& name) {
    const char* dir = std::getenv("H3_BOOK_SHOT");
    if (!dir || !*dir) return;
    FILE* f = std::fopen((std::string(dir) + "/" + name + ".ppm").c_str(), "wb");
    if (!f) return;
    std::fprintf(f, "P6\n800 600\n255\n");
    for (uint16_t v : px) {
        const uint8_t rgb[3] = {uint8_t((v >> 11) << 3), uint8_t(((v >> 5) & 63) << 2), uint8_t((v & 31) << 3)};
        std::fwrite(rgb, 1, 3, f);
    }
    std::fclose(f);
}

}  // namespace

// Every update of the screen is compared by its pixels' sum (Screens::Compare's blits), so each page, tab and status
// text on the way counts, not only the last picture.
TEST(Diff_HdSpellbook) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    // HD's own pictures, for this test only, from the installed game.
    h3::res::FileOverlay overlay;
    overlay.AddFolder(test::OriginalDir() + "\\_HD3_Data\\Common");
    SpellBookPictures pictures(overlay);
    if (!pictures.ok) SKIP("no HD pictures (_HD3_Data\\Common)");
    const std::vector<Site> sites = Sites();
    CHECK_EQ(sites.size(), size_t(121));
    HdBook book(sites);
    if (!book.error.empty()) {
        test::Fail(__FILE__, __LINE__, book.error);
        return;
    }
    const h3::mod::Options savedOptions = h3::mod::Current();
    h3::mod::Current().hd.commonFiles = h3::mod::Current().hd.spellBook = true;
    s.st.ctx.overlay = &overlay;
    constexpr uint32_t kConfigAnimateSpellBook = 0x698788;
    const int32_t savedAnimate = uistand::At<int32_t>(kConfigAnimateSpellBook);

    std::mt19937 r(0xd1b2);
    static const int kCounts[] = {0, 12, 13, 24, 25, 70, 1, 22, 23, 48};
    int bad = 0, cases = 0, refused = 0, dialogs = 0, casts = 0, handlerCalls = 0;
    int steps = 0, pageSteps[8] = {}, tabSteps[5] = {}, statusTexts = 0, controls = 0, controlsSeen = 0;
    const int n = test::Cases(480);
    for (int c = 0; c < n && bad < 6; ++c) {
        h3::map::NewMapGame& g = s.game;
        g.mapKind = int32_t(r() % 3);
        const int local = int(r() % 8), heroId = c % 3 == 2 ? int(r() % h3::game::kHeroCount) : 1 + c % 7;
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        s.SetPlayers(local, local, local);
        HeroState h;
        h.id = heroId;
        h.owner = int8_t(r() % 9) - 1;
        h.heroClass = s.port.db.heroes[size_t(heroId)].heroClass;
        std::strncpy(h.name, s.port.db.heroes[size_t(heroId)].name.c_str(), sizeof h.name - 1);
        for (int8_t& p : h.primarySkill) p = int8_t(1 + r() % 20);
        for (int k : {14, 15, 16, 17}) h.secSkill[k] = int8_t(r() % 4);
        h.spellPoints = int16_t(r() % 60);
        // the wanted number of spells the book's context shows (or all there are)
        const int context = int(r() % 3), want = kCounts[c % 10];
        const uint32_t mask = context == kContextAdventure ? 2u : 1u;
        std::vector<int> order;
        for (int sp = 0; sp < 70; ++sp)
            if (want == 70 || (s.port.db.spells[size_t(sp)].flags & mask)) order.push_back(sp);
        std::shuffle(order.begin(), order.end(), r);
        for (int k = 0; k < want && k < int(order.size()); ++k) h.availableSpells[order[size_t(k)]] = 1;
        g.heroes[size_t(heroId)] = h;
        int32_t enemy[14] = {};
        static const int32_t kEnemies[] = {20, 21, 34, 35, 5, -1};
        for (int k = 0; k < 7; ++k) enemy[k] = kEnemies[r() % 6], enemy[7 + k] = 5;
        const bool withEnemy = r() % 2;
        const int terrain = r() % 3 == 0 ? int(r() % 11) : -1;
        const bool animate = r() % 2;  // HD never plays the page turns' videos
        s.world.animateSpellBook = animate;
        uistand::At<int32_t>(kConfigAnimateSpellBook) = animate;
        s.SyncGame();
        s.Reset(uint32_t(r()));
        s.world.refused = false;

        std::vector<uint8_t> rw(0x200, 0);
        ref::CallThis<void*>(kCtor, static_cast<void*>(rw.data()), static_cast<void*>(s.RefHero(heroId)),
                             withEnemy ? static_cast<void*>(enemy) : nullptr, context, terrain);
        HdConstructorHook(rw.data());
        ref::CallThis<void>(scrstand::g::kDrawWindow, static_cast<void*>(rw.data()), 1, kAllWidgetsLow, kAllWidgetsHigh);
        auto mine = std::make_unique<SpellbookWindow>(s.world, heroId, withEnemy ? enemy : nullptr, context, terrain);
        CHECK(mine->hdBook);
        mine->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        std::string d = s.Compare();
        if (!d.empty()) d = "opened: " + d;
        // The comparison's own check, on books that then close at once: one pixel's shift of the cancel's neighbour, the
        // spell points, on the image's side must be a difference.
        if (d.empty() && c % 16 == 15) {
            const ref::Addr getItem{kGetItemEng, 0};
            uint8_t* w = ref::CallThis<uint8_t*>(getItem, static_cast<void*>(rw.data()), int(SpellbookWindow::kSpellPoints));
            if (w) {
                ++*reinterpret_cast<int16_t*>(w + 0x18);
                ref::CallThis<void>(scrstand::g::kDrawWindow, static_cast<void*>(rw.data()), 1, kAllWidgetsLow, kAllWidgetsHigh);
                mine->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
                ++controls;
                controlsSeen += !s.Compare().empty();
            }
            mine.reset();
            ref::CallThis<void>(kDtor, static_cast<void*>(rw.data()));
            ++cases;
            continue;
        }
        if (c < 10) {
            SaveShot(s.st.refScreen, "book" + std::to_string(want) + "_hd");
            SaveShot(s.st.myScreen, "book" + std::to_string(want) + "_our");
        }
        if (d.empty()) {
            auto rect = [&](int id) {
                for (Widget* w : mine->widgets)
                    if (w->id == id) return Rect{mine->x + w->x, mine->y + w->y, w->width, w->height};
                return Rect{0, 0, 1, 1};
            };
            std::vector<int> ids;
            for (Widget* w : mine->widgets) ids.push_back(w->id);
            Gestures at{s, r};
            SpellbookWindow* shown = mine.get();
            s.onHook = [&, shown](bool image, int32_t) {
                if (image) return;
                ++steps;
                if (shown->page >= 0 && shown->page < 8) ++pageSteps[shown->page];
                for (int k = 0; k < 4; ++k) tabSteps[k] += shown->school == 1u << k;
                tabSteps[4] += shown->school == 15;
                statusTexts += !static_cast<TextWidget*>(shown->GetWidget(SpellbookWindow::kRollover))->text.empty();
            };
            Message lost;
            lost.id = kMsgMouseMove;
            s.Post(lost);
            if (c / 10 % 2 == 0) {  // the tour: every tab, its pages, hovers and right clicks on slots of both pages
                for (int tab = 0; tab < 5; ++tab) {
                    at.Click(rect(SpellbookWindow::kAirSchool + tab));
                    for (int p = 0; p < 3; ++p) {
                        for (int k = 0; k < 4; ++k) {
                            const Rect slot = rect(SpellbookWindow::kHdSpell0 + int(r() % 24));
                            at.Hover(slot);
                            s.PostHook(0);
                            at.RightClick(slot);
                        }
                        at.Click(rect(SpellbookWindow::kNextPage));
                    }
                    at.Click(rect(SpellbookWindow::kPreviousPage));
                }
            }
            for (int i = int(r() % 40); i > 0; --i) {
                const Rect t = rect(ids[r() % ids.size()]);
                static const int kKeys[] = {kKeyKp4, kKeyKp6, kKeyKp8, kKeyKp2, 0x1e, 0x2e, 0x10};
                switch (r() % 5) {
                case 0: at.Hover(t); break;
                case 1:
                case 2: at.Click(t); break;
                case 3: at.RightClick(t); break;
                default: at.Key(kKeys[r() % 7]); break;
                }
                s.PostHook(0);
            }
            at.Key(kKeyEscape);
            for (int k = 0; k < 80; ++k) s.Answer(0x7801);
            const uint32_t clock0 = uint32_t(r());
            uistand::g_clock = clock0;
            const int refCalls = s.RunRef(rw.data(), 900);
            uistand::g_clock = clock0;
            const int myCalls = s.RunMine(*mine, 900);
            handlerCalls += myCalls;
            dialogs += int(s.refDialogs.size());
            int ret;
            std::memcpy(&ret, s.st.refWm + 0x38, 4);
            casts += ret >= 0 && ret < 70;
            d = s.Compare();
            if (d.empty() && refCalls != myCalls)
                d = "handler calls " + std::to_string(refCalls) + " vs " + std::to_string(myCalls);
        }
        s.onHook = nullptr;
        mine.reset();
        ref::CallThis<void>(kDtor, static_cast<void*>(rw.data()));
        ++cases;
        if (s.Refused()) {
            ++refused;
            continue;
        }
        if (!d.empty() && bad++ < 6)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " (" + std::to_string(want) + " spells, context " +
                                               std::to_string(context) + "): " + d);
    }
    uistand::At<int32_t>(kConfigAnimateSpellBook) = savedAnimate;
    s.world.animateSpellBook = false;
    s.st.ctx.overlay = nullptr;
    h3::mod::Current() = savedOptions;
    std::printf("  %d books (%d patches of HD), %d handler calls, %d dialogs, %d casts, %d not compared, HD's "
                "pictures served %d times, %d differ\n",
                cases, book.written, handlerCalls, dialogs, casts, refused, g_served, bad);
    std::printf("  %d steps: pages 1..4 %d/%d/%d/%d, schools %d/%d/%d/%d/%d, a status text on %d; %d of %d control differences seen\n",
                steps, pageSteps[0], pageSteps[1], pageSteps[2], pageSteps[3], tabSteps[0], tabSteps[1], tabSteps[2],
                tabSteps[3], tabSteps[4], statusTexts, controlsSeen, controls);
    CHECK_EQ(bad, 0);
    CHECK_EQ(refused, 0);
    CHECK(g_served >= 2 * cases);
    CHECK(pageSteps[1] > 0 && pageSteps[2] > 0 && statusTexts > 0 && controls > 0);
    CHECK_EQ(controlsSeen, controls);
    for (int t : tabSteps) CHECK(t > 0);
}

// The option on without HD's pictures (no _HD3_Data): the original's book, on every hero, never HD's layout with the
// "not found" placeholder. The image is the original's own here.
TEST(Diff_HdSpellbookNoPictures) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("GOG with game data only");
    const h3::mod::Options savedOptions = h3::mod::Current();
    h3::mod::Current().hd.commonFiles = h3::mod::Current().hd.spellBook = true;
    std::mt19937 r(0xd1b3);
    int bad = 0;
    for (int c = 0; c < 12; ++c) {
        const int heroId = c;
        s.SetPlayers(0, 0, 0);
        HeroState h;
        h.id = heroId;
        h.owner = 0;
        h.spellPoints = 30;
        for (int sp = 0; sp < 70; ++sp) h.availableSpells[sp] = uint8_t(r() % 2);
        s.game.heroes[size_t(heroId)] = h;
        s.SyncGame();
        s.Reset(uint32_t(r()));
        std::vector<uint8_t> rw(0x200, 0);
        ref::CallThis<void*>(kCtor, static_cast<void*>(rw.data()), static_cast<void*>(s.RefHero(heroId)),
                             static_cast<void*>(nullptr), c % 3, -1);
        ref::CallThis<void>(scrstand::g::kDrawWindow, static_cast<void*>(rw.data()), 1, kAllWidgetsLow, kAllWidgetsHigh);
        auto mine = std::make_unique<SpellbookWindow>(s.world, heroId, nullptr, c % 3, -1);
        CHECK(!mine->hdBook);
        mine->DrawWindow(true, kAllWidgetsLow, kAllWidgetsHigh);
        const std::string d = s.Compare();
        if (!d.empty() && bad++ < 3) test::Fail(__FILE__, __LINE__, d);
        mine.reset();
        ref::CallThis<void>(kDtor, static_cast<void*>(rw.data()));
    }
    h3::mod::Current() = savedOptions;
    CHECK_EQ(bad, 0);
}
