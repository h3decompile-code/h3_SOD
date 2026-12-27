// HD's pack ExchangeHeroesCastle (ExchangeHeroesCastle.dll: HiHook 0x5d3640 -> 0x10001000, LoHook 0x4aac1b -> 0x10001110)
// in its place in the chain of townManager::main, against Options::Ours::exchangeHeroes: the E key in a town, the heroes'
// meeting over it, the town after it. Whole pictures, the calls, the sounds and the game are compared (hd_picture.h).
#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/cache_guard.h"
#include "difftest/chat_lines.h"
#include "difftest/h3m_stand.h"
#include "difftest/hd_options.h"
#include "difftest/hd_picture.h"
#include "difftest/hero_stand.h"
#include "difftest/screen_stand.h"
#include "difftest/town_stand.h"
#include "h3/game/town_data.h"
#include "h3/map/game_memory.h"
#include "h3/mod/options.h"
#include "h3/ui/screens/hero_meeting.h"
#include "h3/ui/screens/town_screen.h"
#include "test.h"

using namespace h3::ui;
using namespace h3::ui::screens;

namespace {
namespace gx {  // GOG addresses
constexpr uistand::GogAddr kManagerCtor = 0x5c3310, kDoDialog = 0x4b0a10, kAddManager = 0x4b0b20;
constexpr uistand::GogAddr kSplitArmyMode = 0x6a3d08, kSwapManager = 0x6a3d30, kDragged = 0x698a88, kRedrawAdvScreen = 0x417420;
constexpr uistand::GogAddr kPendingBuild = 0x67832c, kInCampaign = 0x69774c;
constexpr ref::Addr kSrand = {0x61841f, 0}, kStablesBonus = {0x698ae4, 0};
constexpr uint32_t kGameTeams = 0x1f879, kHeaderTeams = 0x0d;
constexpr uint32_t kGameCells = 0x1fc40, kGameMapSize = 0x1fc44;
constexpr int kMapEdge = 36;
}  // namespace gx
constexpr int kKeyE = 0x12, kHotSeat = 3, kSpells = 70, kScholar = 18, kSpellbookSlot = 17;
constexpr int kExpire = 0;  // Screens::PostHook's argument: the turn's time is over; else the clock's step
constexpr uint32_t kClockStep = 1000000;
constexpr int kDone = 0x7800, kPickRight = 0x1f4, kPickLeft = 0x1f5;  // the meeting's buttons (hd_hero_meeting.cpp)

int g_redraws = 0;
void __fastcall CountRedraw(void*, void*, int, int) { ++g_redraws; }

// The adventure manager behind the town, as in the game: suspended (2) while the town is open. The pack puts it after the
// town in the executive's list and the meeting's close (0x5aee90) makes it active (1): from then on the messages the
// town's main does not consume reach it. Recorded.
constexpr uint32_t kManagerStatus = 0x34;
constexpr int kSuspended = 2;
std::vector<std::pair<int, int>> g_adventureGot;
int __fastcall AdventureMain(void*, void*, const uistand::RefMessage* m) {
    g_adventureGot.push_back({m->id, m->codeX});
    return 0;
}
uint32_t g_adventureVtable[3] = {0, 0, uint32_t(uintptr_t(&AdventureMain))};

struct Place {
    int x, y, w, h;
};
int Between(std::mt19937& r, int lo, int hi) { return lo + int(r() % uint32_t(hi - lo + 1)); }

class Script {
public:
    Script(scrstand::Screens& s, std::mt19937& r) : s_(s), r_(r) {}
    void Move(const Place& p) {
        at_ = {};
        at_.codeX = at_.mouseX = p.x + Between(r_, 0, p.w - 1);
        at_.codeY = at_.mouseY = p.y + Between(r_, 0, p.h - 1);
        Send(kMsgMouseMove, 0);
    }
    void Click(const Place& p, int qualifier = 0) {
        Move(p);
        Send(kMsgLeftDown, qualifier), Send(kMsgLeftUp, qualifier);
    }
    void RightClick(const Place& p) {
        Move(p);
        Send(kMsgRightDown, 0), Send(kMsgRightUp, 0);
    }
    void Key(int code, int qualifier = 0, bool down = true) {
        Message m;
        m.codeX = code, m.qualifier = qualifier;
        if (down) m.id = kMsgKeyDown, s_.Post(m);
        m.id = kMsgKeyUp;
        s_.Post(m);
    }

private:
    void Send(int id, int qualifier) {
        at_.id = id, at_.qualifier = qualifier;
        s_.Post(at_);
    }
    scrstand::Screens& s_;
    std::mt19937& r_;
    Message at_;
};

std::string EffectsDiffer(const std::vector<std::string>& hd, const std::vector<std::string>& ours) {
    size_t i = 0;
    while (i < hd.size() && i < ours.size() && hd[i] == ours[i]) ++i;
    return "host effects " + std::to_string(hd.size()) + " vs " + std::to_string(ours.size()) + ", #" + std::to_string(i) + " " +
           (i < hd.size() ? hd[i] : "-") + " / " + (i < ours.size() ? ours[i] : "-") + (i ? " after " + hd[i - 1] : "");
}

// The pack looks at the scan code only: with any layout and Caps Lock the E key gives the same message on both sides.
int KeyMessagesDiffer(uistand::Stand& st) {
    constexpr uistand::GogAddr kKeyboardHandler = 0x4ec0e0, kGetEvent = 0x4ec590;
    constexpr unsigned kKeyDownMessage = 0x100, kKeyUpMessage = 0x101;
    constexpr uint32_t kUpBits = 0xc0000001u, kDownBits = 1, kScanShift = 16;
    // What Windows calls the key: E (the English and the Russian layout), Dvorak's full stop, no name, F.
    static constexpr unsigned kNames[] = {'E', 0xbe, 0, 'F'};
    BYTE was[256] = {};
    GetKeyboardState(was);
    int differ = 0;
    for (const unsigned name : kNames)
        for (const bool caps : {false, true})
            for (const bool up : {false, true}) {
                BYTE keys[256] = {};
                keys[VK_CAPITAL] = caps;
                SetKeyboardState(keys);
                const unsigned message = up ? kKeyUpMessage : kKeyDownMessage;
                const long lp = long((up ? kUpBits : kDownBits) | uint32_t(kKeyE) << kScanShift);
                ref::CallFast<int>(kKeyboardHandler, nullptr, message, name, lp);
                st.input->KeyboardMessage(message, lp, true, false);
                uistand::RefMessage theirs;
                ref::CallThis<void*>(kGetEvent, static_cast<void*>(st.refInput), static_cast<void*>(&theirs));
                const Message mine = st.input->GetEvent();
                const int id = up ? kMsgKeyUp : kMsgKeyDown;
                differ += theirs.id != id || theirs.codeX != kKeyE || mine.id != id || mine.codeX != kKeyE ||
                          theirs.qualifier != mine.qualifier;
            }
    SetKeyboardState(was);
    return differ;
}

enum class Heroes { kBoth, kGarrison, kVisitor, kNone };
enum class Whose { kOwn, kGuest, kOthersTown, kOthersTurn, kHotSeat };
const char* const kWhoseNames[] = {"one's own", "another's visitor", "another's town", "another's turn", "hot seat"};
}  // namespace

TEST(Diff_TownExchange) {
    scrstand::Screens s;
    if (!s.Ok()) SKIP("game data only");
    if (!h3::mod::Current().ours.exchangeHeroes) SKIP("HdPicture_TownExchange_* run it");
    uint8_t* pack = reinterpret_cast<uint8_t*>(GetModuleHandleA("ExchangeHeroesCastle.dll"));
    CHECK(pack != nullptr);
    if (!pack) return;
    uistand::Stand& st = s.st;
    cacheguard::Guard guard(st.cache, {"iam014", "iam015"});
    std::vector<uint8_t> exec(0x100, 0), adv(0x1000, 0);
    townstand::PatchHost(s, exec, adv);
    for (uint32_t a : std::initializer_list<uint32_t>{gx::kSplitArmyMode, gx::kSwapManager, gx::kDragged, gx::kDragged + 4})
        st.SetGlobal(a, uistand::At<uint32_t>(a));
    st.Patch(gx::kRedrawAdvScreen, uistand::Jump(gx::kRedrawAdvScreen, reinterpret_cast<const void*>(&CountRedraw)));
    s.host.effects = st.host.effects = &townstand::MyEffects();
    struct EffectsOff {
        scrstand::Screens& s;
        ~EffectsOff() { s.host.effects = nullptr, s.st.host.effects = nullptr, s.st.ui.rng = nullptr; }
    } effectsOff{s};
    chatstand::Lines chat(s);
    std::vector<uint8_t> cells(size_t(gx::kMapEdge) * gx::kMapEdge * h3::map::kCellSize, 0);
    h3::Random rng;
    st.ui.rng = &rng;
    uistand::At<int32_t>(gx::kSplitArmyMode) = 0;
    CHECK_EQ(KeyMessagesDiffer(st), 0);
    int splitMode = 0, bad = 0, cases = 0, refused = 0, meetings = 0, second = 0, dialogs = 0, armies = 0, artifacts = 0, picked = 0,
        expired = 0, scholars = 0, moved = 0;
    std::map<int, int> byWhose, refusedAt;
    std::map<std::pair<int, int>, int> leaked;
    std::mt19937 r(0x4aac1b);
    const int n = test::Cases(320);
    for (int c = 0; c < n && bad < 8; ++c) {
        static constexpr Heroes kWho[] = {Heroes::kBoth, Heroes::kBoth, Heroes::kBoth, Heroes::kGarrison, Heroes::kVisitor, Heroes::kNone};
        const Heroes who = kWho[r() % 6];
        const Whose whose = Whose(c % 5);
        h3::map::NewMapGame& g = s.game;
        g.mapKind = 2;
        g.players = {}, g.playerTowns = {}, g.isDead = {};
        g.playerCount = 8;
        h3::map::InitMapBody(g.map.map.body, gx::kMapEdge, 0);
        const int local = int(r() % 8), other = (local + 1 + int(r() % 7)) % 8;
        const int current = whose == Whose::kOthersTurn ? other : local;
        for (auto& p : g.players) {
            for (auto& v : p.resources) v = int32_t(r() % 40000);
            p.tavernHeroes = {-1, -1};
            p.heroes.fill(-1);
        }
        for (size_t i = 0; i < g.heroes.size(); ++i) g.heroes[i] = h3::game::HeroState(), g.heroes[i].id = int(i);
        s.world.playerIsLocal = {};
        s.world.playerIsLocal[size_t(local)] = 1;
        g.players[size_t(local)].human = 1;
        g.players[size_t(other)].human = uint8_t(r() % 2);
        for (int p = 0; p < 8; ++p) {  // the teams: the other player an ally most of the time
            const uint8_t team = p == local ? 0 : p == other ? uint8_t(r() % 4 == 0) : uint8_t(1 + r() % 3);
            g.map.header.raw[gx::kHeaderTeams + size_t(p)] = team;
            s.refGame[gx::kGameTeams + size_t(p)] = team;
        }
        const h3::game::HeroWorld hw = h3::map::HeroWorldOf(g, false);
        g.towns.clear();
        const int first = int(r() % 60);
        for (int ti = 0; ti < 3; ++ti) {  // town 0 is the one viewed, 1 the local player's, 2 the other's
            h3::game::TownState t = townstand::MadeTown(r, s.port.townConstants);
            t.number = uint8_t(ti);
            t.owner = int8_t(ti == 2 || (ti == 0 && whose == Whose::kOthersTown) ? other : local);
            t.x = uint8_t(2 + 8 * ti), t.y = 5;
            t.name = ti ? "Arran" : "Erathia";
            for (auto& k : t.recruits) k = int16_t(r() % 60);
            for (int k = 0; k < 7; ++k) {
                t.garrisonTypes[k] = r() % 3 ? -1 : scrstand::RealCreature(s.port, int(r() % 145));
                t.garrisonCounts[k] = t.garrisonTypes[k] == -1 ? 0 : Between(r, 1, 80);
            }
            // The shipyard and the Dungeon's academy have parts of other stands (Diff_TownScreen).
            uint64_t out = h3::game::BuildingBit(6) | h3::game::BuildingBit(20);
            if (t.type == 5) out |= h3::game::BuildingBit(22) | h3::game::BuildingBit(23);
            t.built &= ~out, t.builtIncluded &= ~out;
            const auto place = [&](int id, int owner) {
                h3::game::HeroState h = townstand::MeetingHero(r, id, s.port, hw);
                h.owner = int8_t(owner);
                if (r() % 2) {  // Scholar: the map's meeting teaches spells before it opens; the town's opens alone
                    if (!h.secSkill[kScholar]) h.secSkillPosition[kScholar] = int8_t(++h.secSkillCount);
                    if (h.secSkillCount > 8) h.secSkillPosition[kScholar] = 0, h.secSkillCount = 8;
                    else h.secSkill[kScholar] = 3, ++scholars;
                    h.bodyArtifacts[kSpellbookSlot] = {0, -1};
                }
                for (int k = 0; k < kSpells; ++k)
                    if (r() % 4 == 0) h.learnedSpells[k] = h.availableSpells[k] = 1;
                g.heroes[size_t(id)] = h;
                auto& pl = g.players[size_t(owner)];
                pl.heroes[size_t(pl.heroCount++)] = id;
                return id;
            };
            if (ti == 0) {
                if (who == Heroes::kBoth || who == Heroes::kGarrison) t.garrisonHero = place(first, t.owner);
                if (who == Heroes::kBoth || who == Heroes::kVisitor) {
                    t.visitingHero = place(first + 1 + int(r() % 60), whose == Whose::kGuest ? other : t.owner);
                    h3::game::HeroState& v = g.heroes[size_t(t.visitingHero)];
                    v.x = t.x, v.y = t.y, v.z = 0;
                    v.mixedPosition = uint32_t(t.x) | uint32_t(t.y) << 16;
                    v.isVisible = 1;
                }
            }
            auto& pl = g.players[size_t(t.owner)];
            g.playerTowns[size_t(t.owner)].towns[size_t(pl.townCount++)] = int8_t(ti);
            g.playerTowns[size_t(t.owner)].count = int8_t(pl.townCount);
            g.towns.push_back(t);
        }
        s.SetPlayers(local, local, current);
        ref::CallThis<void>(uistand::ImageAddress(0x49d630), static_cast<void*>(s.refGame));  // game::clearEventRecords
        g.shroudRecords.clear(), g.showHeroRecords.clear(), g.playRecords.clear();
        s.SyncGame();
        std::vector<std::vector<char>> names;
        for (size_t ti = 0; ti < g.towns.size(); ++ti) townstand::PutTownName(s.RefTown(int(ti)), g.towns[ti].name, names);
        std::fill(cells.begin(), cells.end(), uint8_t(0));
        for (size_t k = 0; k + h3::map::kCellSize <= cells.size(); k += h3::map::kCellSize)
            std::memset(cells.data() + k + 0x22, 0xff, 4);  // no subtype, no drawn object (as InitMapBody)
        scrstand::Put32(s.refGame + gx::kGameCells, uint32_t(uintptr_t(cells.data())));
        scrstand::Put32(s.refGame + gx::kGameMapSize, gx::kMapEdge);
        s.world.hotseat = whose == Whose::kHotSeat;
        uistand::At<int32_t>(scrstand::g::kNetProtocol) = s.world.hotseat ? kHotSeat : 0;

        const bool both = who == Heroes::kBoth;
        std::vector<Place> meeting, army[2], buttons;
        Place done{}, right{}, left{};
        s.Reset(uint32_t(r()));
        if (both) {
            const int ids[2] = {g.towns[0].garrisonHero, g.towns[0].visitingHero};
            SwapWindow probe(s.world, ids);
            for (Widget* w : probe.widgets) {
                const Place p{w->x, w->y, w->width, w->height};
                if (p.w <= 0 || p.h <= 0) continue;
                if (w->id == kDone) done = p;
                else if (w->id == kPickRight) right = p;
                else if (w->id == kPickLeft) left = p;
                else if (w->id >= 13 && w->id < 27) army[w->id >= 20].push_back(p);
                else if (w->id >= 0x190 && w->id <= 0x1c4) buttons.push_back(p);  // HD's arrows
                else if (w->id != 0x12c) meeting.push_back(p);
            }
        }
        const uint32_t resetSeed = uint32_t(r());
        s.Reset(resetSeed);
        chat.Fill(r, r() % 3 ? int(r() % 24) : 0);
        s.SetCastleOpen(0);
        std::fill(s.refTownManager.begin(), s.refTownManager.end(), uint8_t(0));
        ref::CallThis<void*>(gx::kManagerCtor, static_cast<void*>(s.refTownManager.data()));
        s.ViewTown(0);
        const uint32_t seed = uint32_t(r());
        ref::CallCdecl<void>(gx::kSrand, seed);
        rng.Seed(seed);
        uistand::At<int32_t>(gx::kPendingBuild) = -1;

        // The script: something in the town first (a stack picked, a hero picked, the split mode on), E, the meeting, the
        // town after it, now and then E again.
        static constexpr Place kStrips[2] = {{305, 387, 430, 64}, {305, 483, 430, 64}};
        static constexpr Place kPortraits[2] = {{241, 387, 58, 64}, {241, 483, 58, 64}};
        static constexpr Place kSplit{744, 382, 48, 30}, kStatus{0, 555, 800, 45}, kPanel{22, 459, 200, 90}, kCorner{2, 2, 4, 4};
        Script script(s, r);
        const auto town = [&](int count) {
            for (int i = 0; i < count; ++i) {
                const Place& strip = kStrips[r() % 2];
                switch (r() % 9) {
                case 0:
                case 1:
                case 2: script.Click(strip, r() % 5 == 0 ? int(kModShift) : 0); break;
                case 3: script.Click(kPortraits[r() % 2]); break;
                case 4: script.Click(kSplit); break;
                case 5: script.Move(kStatus); break;
                case 6: script.Move(kPanel); break;
                case 7: script.RightClick(strip); break;
                default: script.Move(strip);
                }
            }
        };
        int step = 0;
        const auto meet = [&] {
            for (int i = Between(r, 0, 14); i > 0; --i) {
                const int kind = int(r() % 8);
                if (kind < 3) {  // a stack, then a place for it
                    const int side = int(r() % 2);
                    script.Click(army[side][r() % army[side].size()]);
                    script.Click(army[r() % 2 ? 1 - side : side][r() % 7], r() % 4 == 0 ? int(kModShift) : 0);
                } else if (kind == 3 && !buttons.empty()) {
                    script.Click(buttons[r() % buttons.size()]);
                } else if (kind == 4) {
                    script.RightClick(meeting[r() % meeting.size()]);
                } else {  // the artifacts and the war machines, the backpacks, the pictures
                    script.Click(meeting[r() % meeting.size()]);
                    script.Click(meeting[r() % meeting.size()]);
                }
            }
            if (r() % 8 == 0) script.Key(kKeyE);  // E in the meeting itself
            s.PostHook(++step);
            const int end = int(r() % 6);
            if (end == 0) script.Key(kKeyEscape);
            else if (end == 1) script.Key(kKeyEnter);
            else if (end == 2 && right.w) script.Click(right), ++picked;
            else if (end == 3 && left.w) script.Click(left), ++picked;
            else script.Click(done);
        };
        script.Move(kCorner);
        town(Between(r, 0, 4));
        if (r() % 6 == 0) chat.PostKeys(r);
        if (r() % 10 == 0) script.Key(kKeyTab);  // the chat's field has the keys
        static constexpr int kHeld[] = {0, 0, 0, int(kModShift), 4, 0x20, 0x100};  // Shift, Ctrl, Alt, a bit no key sets
        script.Key(kKeyE, kHeld[r() % 7], r() % 4 != 0);
        // HD's meeting reads the clock another number of times than ours, and the town's panorama is animated by it: the
        // same time on both sides around the meeting's start and end.
        const uint32_t clock = uint32_t(r());
        std::vector<uint32_t> times[2];
        s.onHook = [&s, &times, clock](bool image, int32_t arg) {
            if (arg == kExpire) return s.ExpireTurn(image);
            times[image].push_back(uistand::g_clock - clock);
            static const bool keep = std::getenv("H3_KEEP_CLOCK") != nullptr;
            if (std::getenv("H3_CLOCK_CALLERS")) {
                static std::vector<uint32_t> callers;
                if (image && uistand::g_clockCallers) {
                    std::printf("  hook %d callers:", arg);
                    for (uint32_t a : callers) std::printf(" %x", a);
                    std::puts("");
                }
                callers.clear();
                uistand::g_clockCallers = &callers;
            }
            if (!keep) uistand::g_clock = clock + kClockStep * uint32_t(arg);
        };
        const bool expire = both && whose != Whose::kOthersTurn && r() % 10 == 0;
        if (expire) {  // the turn's time runs out over the meeting
            ++expired;
                script.Move(kCorner);
            s.PostHook(kExpire);
        } else {
            script.Move(kCorner);  // (a window's loop drops the first message)
            s.PostHook(++step);
            if (both) meet();
            script.Move(kCorner);
            s.PostHook(++step);
            town(Between(r, 1, 6));
            if (r() % 3 == 0) {
                ++second;
                script.Key(kKeyE);
                script.Move(kCorner);
                if (both) meet();
                script.Move(kCorner);
                s.PostHook(++step);
                town(Between(r, 0, 3));
            }
        }
        for (int k = 0; k < 16; ++k) s.Answer(r() % 2 ? 0x7805 : 0x7806);
        s.escapeWhenDone = true;

        h3::map::OwnedArtifactContext art;
        art.tables = &s.port.heroTables, art.world = &hw, art.players = &g.players, art.header = &g.map.header;
        art.isDead = &g.isDead, art.currentPlayer = current, art.localPlayer = local;
        h3::town::RecruitWorld rw;
        rw.game = &g, rw.creatures = &s.port.db.creatures, rw.tables = &s.port.heroTables;
        rw.localPlayer = local, rw.currentPlayer = current, rw.watchPlayer = s.world.watchPlayer;
        rw.artifacts = &art, rw.rng = &rng;
        h3::adv::OwnershipContext own;
        own.tables = &s.port.heroTables, own.townConstants = &s.port.townConstants;
        own.localPlayer = local, own.activePlayer = true;
        own.checkEndGame = [] { return 0; };
        h3::adv::TownBuyContext buy;
        buy.own = &own, buy.costs = &s.port.db.buildingCosts;
        buy.stablesBonus = uistand::At<int32_t>(gx::kStablesBonus);
        buy.effectMessage = [&s](int32_t owner, int32_t text, int32_t pictureType, int32_t pictureExtra) {
            if (owner < 0 || owner >= 8 || !s.world.LocalHuman(owner)) return;
            NormalDialogArgs a;
            a.text = s.world.General(text), a.res1 = pictureType, a.extra1 = pictureExtra;
            s.world.host->NormalDialog(a);
        };
        h3::town::ServicesWorld sw;
        sw.game = &g, sw.buy = &buy, sw.artifacts = &art;
        sw.currentPlayer = current, sw.currentLocalHuman = s.world.LocalHuman(current), sw.localPlayer = local;
        h3::town::MarketWorld mw;
        mw.game = &g, mw.currentPlayer = current, mw.localPlayer = local, mw.tables = &s.port.heroTables, mw.artifacts = &art;
        h3::town::Market market;
        TownScreenWorld tw;
        tw.recruit = &rw, tw.services = &sw, tw.market = &mw, tw.marketState = &market, tw.artifacts = &art;
        HeroScreenState state;
        int opened = 0;
        tw.heroSwap = [&](int garrisonHero, int visitingHero) {  // as the game's (src/app/adventure.cpp)
            ++opened;
            RunHeroSwap(s.world, state, garrisonHero, visitingHero, splitMode);
        };

        if (std::getenv("H3_TRACE"))
            std::printf("== case %d: heroes %d, %s, turn's end %d\n", c, int(who), kWhoseNames[int(whose)], int(expire)), std::fflush(stdout);
        const std::vector<h3::game::HeroState> heroes0 = g.heroes;
        const auto towns0 = g.towns;
        std::memset(exec.data(), 0, exec.size());
        ref::CallThis<int>(gx::kAddManager, static_cast<void*>(exec.data()), static_cast<void*>(st.refMouse), -1);
        ref::CallThis<int>(gx::kAddManager, static_cast<void*>(exec.data()), static_cast<void*>(st.refWm), -1);
        townstand::RefEffects().clear(), townstand::MyEffects().clear();
        uistand::g_clock = clock;
        {
            TownManager mine(s.world, tw);
            ExecutiveDialog(s.world, mine);
        }
        s.world.townToView = 0;
        if (s.world.crashed) {
            ++refused, ++refusedAt[s.world.refusedAt];
            splitMode = uistand::At<int32_t>(gx::kSplitArmyMode);
            continue;
        }
        uistand::g_clock = clock;
        g_redraws = 0;
        g_adventureGot.clear();
        std::fill(adv.begin(), adv.end(), uint8_t(0));
        scrstand::Put32(adv.data(), uint32_t(uintptr_t(g_adventureVtable)));
        scrstand::Put32(adv.data() + kManagerStatus, kSuspended);
        ref::CallThis<int>(gx::kDoDialog, static_cast<void*>(exec.data()), static_cast<void*>(s.refTownManager.data()));

        for (const auto& [id, code] : g_adventureGot) ++leaked[{id, id == kMsgKeyDown || id == kMsgKeyUp ? code : 0}];
        if (std::getenv("H3_TRACE_CLOCK"))
            for (size_t k = 0; k < times[0].size() && k < times[1].size(); ++k)
                std::printf("  case %d time %d: HD %u, ours %u\n", c, int(k), times[1][k], times[0][k]);
        meetings += opened, byWhose[int(whose)] += opened;
        dialogs += int(s.refDialogs.size());
        for (size_t i = 0; i < heroes0.size(); ++i) {
            const h3::game::HeroState &a = heroes0[i], &b = g.heroes[i];
            armies += std::memcmp(a.armyCounts, b.armyCounts, sizeof a.armyCounts) != 0;
            for (size_t k = 0; k < std::size(a.bodyArtifacts); ++k) artifacts += a.bodyArtifacts[k].id != b.bodyArtifacts[k].id;
            // A hero put on the map: the bits outside x, y, z are the stack's old bytes in the image (Diff_TownScreen).
            const uint32_t theirs = h3mtest::U32At(s.RefHero(int(i)) + 7);
            uint32_t& mine = g.heroes[i].mixedPosition;
            if (((theirs ^ mine) & 0x3c0f03ffu) == 0) mine = theirs;
        }
        moved += towns0[0].garrisonHero != g.towns[0].garrisonHero || towns0[0].visitingHero != g.towns[0].visitingHero;
        std::string d = s.Compare();
        if (d.empty() && chat.refSent != chat.mySent) d = "the chat lines sent";
        // (The sound's polls and the blits counted in the marks: HD's waits and updates are other ones, Diff_TownScreen.)
        for (auto* list : {&townstand::RefEffects(), &townstand::MyEffects()}) {
            list->erase(std::remove(list->begin(), list->end(), "poll"), list->end());
            for (std::string& e : *list)
                for (const char* kind : {"menu ", "dialog "})
                    if (e.rfind(kind, 0) == 0) e = kind;
        }
        if (d.empty() && townstand::RefEffects() != townstand::MyEffects())
            d = EffectsDiffer(townstand::RefEffects(), townstand::MyEffects());
        if (d.empty()) d = s.CompareHeroes();
        if (d.empty()) {
            h3::game::TownState back;
            h3::game::TownFromBytes(s.RefTown(0), back);
            const h3::game::TownState& t = g.towns[0];
            if (std::memcmp(back.garrisonTypes, t.garrisonTypes, sizeof back.garrisonTypes) != 0 ||
                std::memcmp(back.garrisonCounts, t.garrisonCounts, sizeof back.garrisonCounts) != 0)
                d = "the garrison";
            else if (back.garrisonHero != t.garrisonHero || back.visitingHero != t.visitingHero) d = "the town's heroes";
        }
        if (d.empty() && opened && uistand::At<int32_t>(gx::kDragged) != state.dragged.id) d = "the artifact on the pointer";
        if (d.empty() && uistand::At<int32_t>(gx::kSplitArmyMode) != splitMode) d = "the meeting's split mode";
        // The pack's LoHook leaves the adventure map undrawn; ours never draws it from the town.
        if (d.empty() && g_redraws) d = "HD redrew the adventure map " + std::to_string(g_redraws) + " times";
        splitMode = uistand::At<int32_t>(gx::kSplitArmyMode);
        ++cases;
        if (s.Refused()) {
            ++refused, ++refusedAt[s.world.refused ? s.world.refusedAt : 0];
            continue;
        }
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(c) + " (heroes " + std::to_string(int(who)) + ", " +
                                               kWhoseNames[int(whose)] + ", " + std::to_string(opened) + " meetings): " + d);
    }
    uistand::At<int32_t>(scrstand::g::kNetProtocol) = 0;
    s.world.hotseat = false;
    std::printf("  %d towns with E pressed (%d not reproduced), %d meetings (%d towns with E twice), %d message boxes\n", cases, refused,
                meetings, second, dialogs);
    for (const auto& [whose, k] : byWhose) std::printf("    %s: %d meetings\n", kWhoseNames[whose], k);
    for (const auto& [line, k] : refusedAt) std::printf("  refused at line %d: %d\n", line, k);
    std::printf("  %d heroes' armies and %d worn artifacts changed, %d heroes with Scholar, %d ends by HD's buttons, %d by the turn's "
                "time, %d towns whose heroes moved\n", armies, artifacts, scholars, picked, expired, moved);
    for (const auto& [m, k] : leaked) std::printf("  the adventure map's manager got message %x, code %x: %d times\n", m.first, m.second, k);
    // The pack links the map's manager behind the town and returns with only al set: the executive hands E's release on
    // to it, once a meeting. Nothing else gets there, and the map does nothing at a key's release (re/notes/hd_mod.md).
    CHECK(leaked.size() == 1 && leaked.begin()->first == std::make_pair(int(kMsgKeyUp), int(kKeyE)) && leaked.begin()->second == meetings);
    CHECK_EQ(bad, 0);
    CHECK(byWhose.size() == 5 && armies > 0 && artifacts > 0 && picked > 0 && expired > 0 && scholars > 0);
    CHECK(refused * 5 < cases);
}
