// Block C4 part 3: SoD_SP's panels beside the battle on the HD stand (re/notes/hd_mod.md "Block C4 part 3").
//   HdCombat_SodSpQueue        the order of moves (0x10015e50 .. 0x10015b10) and the cells' texts (0x10015990,
//                              0x10036da0) over random battles;
//   HdCombat_SodSpQuickCast    a digit (0x10009010): the checks, their messages, the slot, and what is cast or handed
//                              to initiateSpell; castSpell and initiateSpell themselves are trapped;
//   HdCombat_SodSpQuickTexts   Shift and a digit (0x10008e40), the list (0x10009890), the slots' hints (0x100094a0) and
//                              the cells they darken (0x100075a0, 0x10007700);
//   HdCombat_SodSpBookKeys     the spell book's two hooks (0x1000a010, 0x10006970);
//   HdCombat_SodSpPanelPlaces  the side panels' shift (0x10009f70) and the shadow's (0x100167b0);
//   HdCombat_SodSpPicker       the window with the hero's spells (0x100081d0): its place, icons and choice;
//   HdCombat_SodSpStackEffects the window of a stack's spells (0x10003360): its place, its list, pixels;
//   HdCombat_SodSpBattleKeys   main's other keys (0x10006b70): Ctrl + Z with the defence it asks for (0x10006170), Q
//                              switched off by the map, Alt and the right button on a stack or a hero (0x100236d0);
//   HdCombat_SodSpLoadFromBattle  Shift + F9 (0x100086a0) with oldmain's kept stack (0x4f0506);
//   HdCombat_SodSpPanels       the panels in the image's battle window, drawn, and after random mouse moves, clicks and
//                              redraws (0x10009a80, 0x10016510, 0x10006b70, 0x100168c0): pixels, updates, slots,
//                              dialogs. A stand copy with <UI.HiRezCore> = 1 and H3_HD_OPTIONS=hires=1,... with the HD options of docs/status.md (without them our panels stay off).
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <memory>

#include "difftest/hd_sodsp_combat.h"
#include "difftest/ui_stand.h"
#include "h3/combat/battle_loop.h"
#include "h3/combat/battle_start.h"
#include "h3/content/ids.h"
#include "h3/res/lod.h"
#include "h3/res/lodset.h"
#include "h3/save/sodsp_save.h"
#include "h3/ui/combat/combat_manager.h"
#include "h3/ui/combat/combat_window.h"
#include "h3/ui/combat/sodsp_panels.h"
#include "h3/ui/layout.h"
#include "test.h"
#include "hd_picture.h"

using namespace combat_stand;
using namespace h3::combat;
using h3::ui::GetQuickSlot;
using h3::ui::QuickSlot;
using h3::ui::SetQuickSlot;

namespace {

// SoD_SP.dll, relative to its base.
constexpr uint32_t kWideEnough = 0x6666c, kArmed = 0x658fc, kSlots = 0x65900, kModifiers = 0x66670, kQuickObject = 0x67620,
                   kQueueObject = 0x67688, kHoverState = 0x677a0, kQueueExists = 0x6777c;
constexpr uint32_t kQueueObjectSize = 4 + 12 * 0x14;
// The image (ENG).
constexpr uint32_t kGoSoloEng = 0x691259, kNormalDialogEng = 0x4f6c00, kManagerEng = 0x699420, kWindowManagerEng = 0x6992d0;
constexpr uint32_t kGeneralTextEng = 0x6a5dc4, kObjectNamesEng = 0x6a7a54;
constexpr int kAccept = 0x7805, kDecline = 0x7806;

const char* const kNoneText = "nothing at all";
std::string General(int32_t line) {
    switch (line) {
    case 207: return "207 cost %d of %d";
    case 537: return "537 %s";
    case 684: return "684 %s wears %s";
    default: return "general " + std::to_string(line);
    }
}
// A text file of the image whose lines are ours: the table of pointers at +0x20.
struct FakeText {
    std::vector<std::string> lines;
    std::vector<const char*> table;
    alignas(4) uint8_t object[0x40] = {};
    std::unique_ptr<uistand::BytePatch> patch;
    FakeText(uint32_t global, size_t n, const std::function<std::string(int32_t)>& line) {
        for (size_t i = 0; i < n; ++i) lines.push_back(line(int32_t(i)));
        for (const std::string& l : lines) table.push_back(l.c_str());
        Put32(object + 0x20, Addr32(table.data()));
        std::vector<uint8_t> at(4);
        Put32(at.data(), Addr32(object));
        patch = std::make_unique<uistand::BytePatch>(global, at);
    }
};

int32_t* TheirSlots() { return &DllAt<int32_t>(kSlots); }
constexpr size_t kSlotBytes = 30 * 4;
bool SameSlots() {
    return std::memcmp(TheirSlots(), h3::mod::SodSpSessionState().quickSpells.data(), kSlotBytes) == 0;
}
std::string Slots() {
    std::string s;
    for (int i = 0; i < 30; ++i)
        if (TheirSlots()[i] != h3::mod::SodSpSessionState().quickSpells[size_t(i)])
            s += " [" + Str(i / 3) + "." + Str(i % 3) + "] " + Str(TheirSlots()[i]) + "/" +
                 Str(h3::mod::SodSpSessionState().quickSpells[size_t(i)]);
    return s;
}

std::vector<uint8_t> WordBytes(uint32_t v) {
    std::vector<uint8_t> b(4);
    Put32(b.data(), v);
    return b;
}
// The panels' state on both sides: the options on, a wide screen, our texts the DLL's, the slots and the globals back
// at the end.
class PanelState {
public:
    OptionState options;
    explicit PanelState(AttackStand& s)
        : general_(kGeneralTextEng, 900, General), names_(kObjectNamesEng, WordBytes(Addr32(kNoneText))),
          ours_(h3::mod::SodSpSessionState().quickSpells), queueTexts_(h3::ui::SodSpQueueText()),
          quickTexts_(h3::ui::SodSpQuickText()), armed_(h3::ui::SodSpArmedSpell()) {
        std::memcpy(slots_, TheirSlots(), kSlotBytes);
        std::memcpy(text_, reinterpret_cast<void*>(uintptr_t(kGText)), kGTextSize);
        std::memcpy(state_, Dll() + kQuickObject, sizeof state_);
        wide_ = DllAt<uint8_t>(kWideEnough), modifiers_ = DllAt<uint32_t>(kModifiers);
        theirArmed_ = DllAt<int32_t>(kArmed);
        goSolo_ = Mem<uint8_t>(kGoSoloEng), manager_ = Mem<uint32_t>(kManagerEng);
        address_ = h3::save::SodSpCombatManagerAddress();
        h3::save::SodSpCombatManagerAddress() = Addr32(s.cm);
        Mem<uint32_t>(kManagerEng) = Addr32(s.cm);
        Mem<uint8_t>(kGoSoloEng) = 0;
        DllAt<uint8_t>(kWideEnough) = 1;
        DllAt<uint32_t>(kModifiers) = 0;
        std::memset(Dll() + kQuickObject, 0, sizeof state_);
        for (int i : {21, 22, 23}) options.Set(i, i != 23);
        options.SetMultiplayer(false);
        h3::ui::SodSpQueueText() = {DllString(0x66b60), DllString(0x66b78), DllString(0x66b90)};
        h3::ui::SodSpQuickText() = {DllString(0x66818), DllString(0x66830), DllString(0x66848), DllString(0x66860),
                                    DllString(0x66878), DllString(0x66890), DllString(0x668d8)};
    }
    ~PanelState() {
        std::memcpy(TheirSlots(), slots_, kSlotBytes);
        std::memcpy(reinterpret_cast<void*>(uintptr_t(kGText)), text_, kGTextSize);
        std::memcpy(Dll() + kQuickObject, state_, sizeof state_);
        DllAt<uint8_t>(kWideEnough) = wide_, DllAt<uint32_t>(kModifiers) = modifiers_;
        DllAt<int32_t>(kArmed) = theirArmed_;
        Mem<uint8_t>(kGoSoloEng) = goSolo_, Mem<uint32_t>(kManagerEng) = manager_;
        h3::save::SodSpCombatManagerAddress() = address_;
        h3::mod::SodSpSessionState().quickSpells = ours_;
        h3::ui::SodSpQueueText() = queueTexts_;
        h3::ui::SodSpQuickText() = quickTexts_;
        h3::ui::SodSpArmedSpell() = armed_;
    }
    // Random slots, the same on both sides.
    void Fill(std::mt19937& r, const Battle& b) {
        for (int i = 0; i < 10; ++i) {
            QuickSlot q;
            q.spell = r() % 8 == 0 ? -1 : r() % 20 == 0 ? int32_t(r() % 10) : int32_t(10 + r() % 60);
            q.hex = r() % 4 == 0 ? -1 : int32_t(r() % kHexCount);
            if (r() % 2) q.stack = PickStack(r, b);
            if (!q.stack.Null() && r() % 2) q.hex = b.At(q.stack).position;
            SetQuickSlot(i, q);
        }
        std::memcpy(TheirSlots(), h3::mod::SodSpSessionState().quickSpells.data(), kSlotBytes);
    }

private:
    FakeText general_;
    uistand::BytePatch names_;  // the names' table is the global itself: its first line
    std::array<int32_t, 30> ours_;
    h3::ui::SodSpQueueTexts queueTexts_;
    h3::ui::SodSpQuickTexts quickTexts_;
    int32_t armed_, theirArmed_ = -1;
    int32_t slots_[30] = {};
    uint8_t text_[kGTextSize] = {}, state_[0x677b0 - kQuickObject] = {};
    uint8_t wide_ = 0, goSolo_ = 0;
    uint32_t modifiers_ = 0, manager_ = 0, address_ = 0;
};

h3::ui::QuickNames Names(const AttackStand& s) {
    h3::ui::QuickNames n;
    n.creature = [&s](int32_t type, int32_t count) -> std::string {
        if (type < 0 || size_t(type) >= s.db.creatures.size()) return "";
        const auto& c = s.db.creatures[size_t(type)];
        return count == 1 ? c.nameSingular : c.namePlural;
    };
    n.general = General;
    n.none = kNoneText;
    return n;
}

// normalDialog(text, type, ...): fastcall, ten more on the stack; `answer` goes where the window manager keeps it.
struct Dialogs {
    std::vector<std::string> shown;
    int answer = kAccept;
    void Add(calltrap::Traps& traps) {
        traps.Add(kNormalDialogEng, 10, Conv::Callee, [this](const Call& c) {
            shown.push_back(Str(c.edx) + ":" + (c.ecx ? reinterpret_cast<const char*>(uintptr_t(c.ecx)) : ""));
            if (const uint32_t wm = Mem<uint32_t>(kWindowManagerEng)) Mem<int32_t>(wm + 0x38) = answer;
            return 0u;
        });
    }
};
std::string Join(const std::vector<std::string>& v) {
    std::string s;
    for (const std::string& x : v) s += "<" + x + ">";
    return s;
}
// The image's window manager, for the places that read a dialog's answer without a stand of windows.
struct FakeWindowManager {
    alignas(4) uint8_t raw[0x80] = {};
    uint32_t saved = Mem<uint32_t>(kWindowManagerEng);
    FakeWindowManager() { Mem<uint32_t>(kWindowManagerEng) = Addr32(raw); }
    ~FakeWindowManager() { Mem<uint32_t>(kWindowManagerEng) = saved; }
};

// A battle whose stacks can act: war machines, towers, a siege, the placement, effects that end.
bool MakeQueueWorld(std::mt19937& r, AttackStand& s, World& w) {
    if (!MakeHintWorld(r, s, w)) return false;
    Battle& b = w.b;
    b.tacticsPhase = uint8_t(r() % 6 == 0);
    b.placementDepth = r() % 3 ? 0 : int32_t(1 + r() % 3);
    b.turnNumber = int32_t(r() % 12);
    b.field.siege = r() % 2 ? int32_t(r() % 4) : 0;
    for (int32_t& v : b.wallLevel) v = int32_t(r() % 3);
    b.playerIds = {int32_t(r() % 9) - 1, int32_t(r() % 9) - 1};
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < kStacksPerSide; ++i) {
            BattleStack& st = b.stacks[size_t(side)][size_t(i)];
            if (r() % 5 == 0) {
                static const int32_t kTowers[] = {0xfb, 0xfe, 0xff};
                st.type = int32_t(0x91 + r() % 5);
                st.info.flags |= kSiegeWeapon;
                if (st.type == kArrowTower) st.position = kTowers[r() % 3];
            }
            for (int spell : {41, 53, 54, 62, 70, 74})
                if (r() % 6 == 0) st.spellDuration[spell] = int32_t(r() % 5);
            st.hasteEffect = int32_t(r() % 6);
            st.prayer = int32_t(r() % 5);
            st.slowEffect = r() % 2 ? 0.5f : 0.75f;
            if (r() % 3 == 0) st.healthLost = 0;
        }
    WriteHintWorld(s, w);
    return true;
}

}  // namespace

TEST(HdCombat_SodSpQueue) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PanelState state(s);
    std::mt19937 r(0x15e50);
    Counter order, text, number;
    int machines = 0, later = 0, few = 0;
    using Collect = void(__fastcall*)(void*, void*);
    using Pointers = int(__fastcall*)(void*, void*, void*);  // thiscall
    using Sort = void(__fastcall*)(void*);
    for (int it = 0; it < test::Cases(8000); ++it) {
        World w;
        if (!MakeQueueWorld(r, s, w)) continue;
        alignas(4) uint8_t moves[84 * 0x28 + 0x40] = {}, pointers[340] = {}, object[kQueueObjectSize] = {};
        reinterpret_cast<Collect>(Dll() + 0x15e50)(s.cm, moves);
        reinterpret_cast<Pointers>(Dll() + 0x16c50)(pointers, nullptr, moves);
        reinterpret_cast<Sort>(Dll() + 0x16db0)(pointers);
        h3::ui::QueueCells ours{};
        // A battle with fewer than 84 moves in 84 rounds leaves records of no stack, which the DLL reads (a null read):
        // nobody who can act on either side. Ours keeps the cells.
        bool full = true;
        for (int i = 0; i < 84; ++i) full &= U32At(reinterpret_cast<uint8_t*>(uintptr_t(U32At(pointers + 4 * i)))) != 0;
        if (!full) {
            ++few;
            continue;
        }
        reinterpret_cast<Pointers>(Dll() + 0x15b10)(object, nullptr, pointers);
        h3::ui::SodSpQueue(w.b, ours);
        std::string d;
        for (int i = 0; i < 12; ++i) {
            const uint8_t* cell = object + 4 + i * 0x14;
            const StackRef theirs = s.RefOf(U32At(cell));
            const h3::ui::QueueCell& c = ours[size_t(i)];
            if (theirs.side != c.stack.side || theirs.index != c.stack.index || int32_t(U32At(cell + 4)) != c.round ||
                int32_t(U32At(cell + 8)) != c.player)
                d += " [" + Str(i) + "] " + Str(theirs.side) + "." + Str(theirs.index) + " round " +
                     Str(int32_t(U32At(cell + 4))) + " player " + Str(int32_t(U32At(cell + 8))) + "/" + Str(c.stack.side) +
                     "." + Str(c.stack.index) + " " + Str(c.round) + " " + Str(c.player);
            machines += w.b.At(c.stack).type >= 0x91;
            later += c.round > 0;
        }
        if (!d.empty())
            for (int i = 0; i < 14; ++i) {  // the DLL's records in their order
                const uint8_t* m = reinterpret_cast<uint8_t*>(uintptr_t(U32At(pointers + 4 * i)));
                const StackRef t = s.RefOf(U32At(m));
                d += "\n    " + Str(i) + ": " + Str(t.side) + "." + Str(t.index);
                for (int k = 4; k < 0x28; k += 4) d += " " + Str(int32_t(U32At(m + k)));
                const BattleStack& x = w.b.At(t);
                d += " | type " + Str(x.type) + " speed " + Str(x.info.speed) + " flags " + Str(x.info.flags) + " at " +
                     Str(x.position) + " healthLost " + Str(x.healthLost) + " our speed " + Str(StackSpeed(x)) + " slow " + Str(x.spellDuration[54]);
            }
        order.Check(d.empty(), "it " + Str(it) + d);
        // The texts of all the stacks, with a count of any size.
        const bool cells = r() % 2;
        state.options.Set(23, cells);
        for (int k = 0; k < 8; ++k) {
            const StackRef t{int8_t(r() % 2), int8_t(r() % kStacksPerSide)};
            BattleStack st = w.b.At(t);
            if (r() % 2) st.count = int32_t(r() >> (r() % 32));
            if (!OnGrid(st.position) && st.position != 0xfb && st.position != 0xfe && st.position != 0xff) continue;
            uint8_t* stack = s.Stack(t);
            const uint32_t was = U32At(stack + 0x4c);
            Put32(stack + 0x4c, uint32_t(st.count));
            alignas(4) uint8_t string[0x10] = {};
            reinterpret_cast<int(__fastcall*)(void*, void*)>(Dll() + 0x15990)(string, stack);
            Put32(stack + 0x4c, was);
            const std::string theirs = TakeImageString(string), my = h3::ui::SodSpQueueCellText(st, cells);
            text.Check(theirs == my, "it " + Str(it) + " \"" + theirs + "\" / \"" + my + "\"");
        }
        const int32_t v = int32_t(r()) >> (r() % 32);
        char shown[0x40] = {};
        reinterpret_cast<int(__fastcall*)(int32_t, char*)>(Dll() + 0x36da0)(v, shown);
        number.Check(h3::ui::SodSpShortNumber(v) == shown,
                     Str(v) + " \"" + shown + "\" / \"" + h3::ui::SodSpShortNumber(v) + "\"");
    }
    std::printf("HdCombat_SodSpQueue: %d battles (%d differ; %d machines, %d cells of later rounds; %d with too few "
                "moves), %d texts (%d differ), %d numbers (%d differ)\n",
                order.runs, order.bad, machines, later, few, text.runs, text.bad, number.runs, number.bad);
    CHECK(order.runs > 500 && machines > 100 && later > 100);
    CHECK_EQ(order.bad, 0);
    CHECK_EQ(text.bad, 0);
    CHECK_EQ(number.bad, 0);
}

TEST(HdCombat_SodSpQuickCast) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PanelState state(s);
    FakeWindowManager wm;
    DllAt<uint8_t>(kWideEnough) = 0;  // no redraw of the order: there is no panel here
    calltrap::Traps traps;
    Dialogs dialogs;
    dialogs.Add(traps);
    std::vector<std::string> did;
    traps.Add(0x5a0140, 6, Conv::Callee, [&](const Call& c) {
        did.push_back("cast " + Str(c.I(0)) + " at " + Str(c.I(1)) + " " + Str(c.I(2)) + " " + Str(c.I(3)) + " level " +
                      Str(c.I(4)) + " power " + Str(c.I(5)));
        return 0u;
    });
    traps.Add(0x59ef60, 2, Conv::Callee, [&](const Call& c) {
        did.push_back("initiate " + Str(c.I(0)) + " " + Str(c.I(1) & 0xff));
        return 0u;
    });
    traps.Add(0x464c60, 1, Conv::Callee, [&](const Call& c) {
        did.push_back("next " + Str(c.I(0) & 0xff));
        return 1u;
    });
    std::mt19937 r(0x9010);
    Counter same;
    std::map<std::string, int> kinds;
    const h3::ui::QuickNames names = Names(s);
    for (int it = 0; it < test::Cases(24000); ++it) {
        World w;
        if (!MakeHintWorld(r, s, w)) continue;
        Battle& b = w.b;
        b.tacticsPhase = uint8_t(r() % 20 == 0);
        b.localHuman = {uint8_t(r() % 12 != 0), uint8_t(r() % 12 != 0)};
        b.spellsCast = {int32_t(r() % 12 == 0), int32_t(r() % 12 == 0)};
        b.antiMagicGarrison = uint8_t(r() % 16 == 0);
        b.field.specialTerrain = r() % 10 == 0 ? 2 : int32_t(r() % 2);
        for (int k = 0; k < 2; ++k) {
            HeroState& h = w.heroes[k];
            h.name[sizeof h.name - 1] = 0;
            h.spellPoints = int16_t(r() % 4 ? 200 + r() % 200 : r() % 20);
            for (int i = 0; i < h3::game::kHeroSpellCount; ++i)
                h.learnedSpells[i] = uint8_t(r() % 8 != 0), h.availableSpells[i] = uint8_t(r() % 8 != 0);
            for (auto& a : h.bodyArtifacts)
                if ((a.id == 0x7e && r() % 8) || (a.id == 0x53 && r() % 3)) a.id = -1;
        }
        WriteHintWorld(s, w);
        // The armies the spell's cost looks at (+0x54c4: the types, then the counts), Pegasi among them.
        alignas(4) int32_t armies[2][14] = {};
        for (int k = 0; k < 2; ++k) {
            for (int i = 0; i < 7; ++i) {
                armies[k][i] = r() % 5 == 0 ? int32_t(20 + r() % 2) : r() % 3 ? int32_t(r() % 140) : -1;
                armies[k][7 + i] = armies[k][i] < 0 ? 0 : 1;
                b.armyGroupTypes[size_t(k)][size_t(i)] = armies[k][i];
            }
            Put32(s.cm + 0x54c4 + k * 4, Addr32(armies[k]));
        }
        state.Fill(r, b);
        const int slot = int(r() % 11);  // one past the last: nothing
        const CombatContext c = s.Context(b.field, 2);
        dialogs.shown.clear(), did.clear();
        dialogs.answer = r() % 2 ? kAccept : kDecline;
        const std::optional<h3::ui::QuickResult> q = h3::ui::CheckQuickSpell(b, slot, c);
        if (!q) continue;  // refused: what the original cannot do either
        reinterpret_cast<void(__fastcall*)(uint32_t)>(Dll() + 0x9010)(uint32_t(slot));
        using K = h3::ui::QuickCheck;
        const int32_t side = b.currentActiveSide;
        std::vector<std::string> my, said;
        if (q->check == K::kCast) {
            my.push_back("cast " + Str(q->spell) + " at " + Str(q->hex) + " 0 -1 level " + Str(q->mastery) + " power " +
                         Str(b.spellPower[size_t(side)]));
            // What CombatManager::CastQuickSpell does after the cast.
            if (b.At(b.activeStack).count == 0) {
                my.push_back("next 1");
            } else if ((q->spell == 38 || q->spell == 39) && GetQuickSlot(slot).stack.Null()) {
                said.push_back("2:" + h3::ui::FormatText(h3::ui::SodSpQuickText().newCreature.c_str(),
                                                         h3::ui::QuickDigit(slot)));
                if (dialogs.answer == kAccept) {
                    QuickSlot t = GetQuickSlot(slot);
                    const StackRef at = CellStack(b, q->hex);
                    if (!at.Bad()) t.stack = at;
                    SetQuickSlot(slot, t);
                }
            }
        } else if (q->check == K::kInitiate) {
            my.push_back("initiate " + Str(q->spell) + " 0");
        } else if (q->check != K::kSilent) {
            said.push_back("1:" + h3::ui::QuickRefusal(b, *q, c, names));
        }
        // The Recanter's Cloak: the DLL gives its text one name of the two (sodsp_quick.cpp), only the line is compared.
        if (q->check == K::kRecanter && !dialogs.shown.empty()) dialogs.shown[0].resize(5), said[0].resize(5);
        same.Check(did == my && dialogs.shown == said && SameSlots(),
                   "it " + Str(it) + " slot " + Str(slot) + " spell " + Str(q->spell) + ": " + Join(did) + Join(dialogs.shown) +
                       " / " + Join(my) + Join(said) + Slots());
        ++kinds[Str(int(q->check))];
    }
    std::printf("HdCombat_SodSpQuickCast: %d digits, %d differ; by outcome:", same.runs, same.bad);
    for (const auto& [k, n] : kinds) std::printf(" %s:%d", k.c_str(), n);
    std::printf("\n");
    for (int k = 0; k <= int(h3::ui::QuickCheck::kCast); ++k) CHECK(kinds[Str(k)] > 0);
    CHECK_EQ(same.bad, 0);
}

TEST(HdCombat_SodSpQuickTexts) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PanelState state(s);
    FakeWindowManager wm;
    calltrap::Traps traps;
    Dialogs dialogs;
    dialogs.Add(traps);
    // The pointer's widget: a stand-in with an id, or none; the hint widget 7000 another.
    alignas(4) uint8_t under[0x40] = {}, hint[0x60] = {}, window[0x80] = {};
    void* widgetTable[0x20] = {};
    for (void*& v : widgetTable) v = traps.Thunk(0, Conv::Callee, [](const Call&) { return 0u; });
    Put32(under, Addr32(widgetTable)), Put32(hint, Addr32(widgetTable));
    Put32(under + 4, Addr32(window)), Put32(hint + 4, Addr32(window));
    bool found = false;
    traps.Add(0x50d700, 2, Conv::Callee, [](const Call& c) {
        Mem<int32_t>(c.A(0)) = Mem<int32_t>(c.A(1)) = 5;
        return 0u;
    });
    traps.Add(0x5ff9a0, 2, Conv::Callee, [&](const Call&) { return found ? Addr32(under) : 0u; });
    traps.Add(0x5ff5b0, 1, Conv::Callee, [&](const Call&) { return Addr32(hint); });
    traps.Add(0x603190, 4, Conv::Callee, [](const Call&) { return 0u; });
    std::string shown;
    const uint32_t setHint = Addr32(Dll()) + 0x3b2d0;
    DWORD old = 0;
    CHECK(VirtualProtect(Dll() + 0x3b2d0, 5, PAGE_EXECUTE_READWRITE, &old) != 0);
    traps.Add(setHint, 1, Conv::Callee, [&](const Call& c) {
        shown = reinterpret_cast<const char*>(uintptr_t(c.A(0)));
        return 0u;
    });
    std::vector<int32_t> dark;
    int frames = 0;
    traps.Add(0x493fc0, 6, Conv::Callee, [&](const Call&) { return uint32_t(++frames); });
    traps.Add(0x44fa80, 8, Conv::Callee, [&](const Call& c) {
        // Cell 187 (the second cell of a wide stack at the field's last one, no battle has it) is past the cells: the DLL
        // draws at whatever lies there (0, 0 here), ours leaves it out.
        if (c.I(5) || c.I(6)) dark.push_back(c.I(5) == -c.I(6) ? c.I(5) - 1 : -1);
        return 0u;
    });
    std::mt19937 r(0x8e40);
    Counter target, list, hints, cells;
    int withCells = 0, noFrame = 0;
    const h3::ui::QuickNames names = Names(s);
    for (int it = 0; it < test::Cases(24000); ++it) {
        World w;
        if (!MakeHintWorld(r, s, w)) continue;
        Battle& b = w.b;
        b.tacticsPhase = 0;
        b.field.specialTerrain = r() % 10 == 0 ? 2 : int32_t(r() % 2);
        for (auto& side : b.stacks)
            for (BattleStack& st : side) st.startCount = r() % 3 ? st.count : 0;
        WriteHintWorld(s, w);
        Put32(s.cm + 0x132fc, Addr32(window));
        for (int32_t hex = 0; hex < kHexCount; ++hex) {  // the cells' places tell their numbers
            Put16(s.cm + 0x1c8 + size_t(hex) * 0x70, uint16_t(hex + 1));
            Put16(s.cm + 0x1ca + size_t(hex) * 0x70, uint16_t(-hex - 1));
        }
        // The bytes a slot without a cell reads its stack from ("cell -1").
        // A side past 1 reads past the stacks: left out.
        for (size_t i : {101, 102}) s.cm[0x107 + i] = b.gridShade[i] = uint8_t(r() % 2 ? r() % (i == 101 ? 2 : 4) : 0);
        state.Fill(r, b);
        const int slot = int(r() % 10);
        const CombatContext c = s.Context(b.field, 2);

        // Shift and a digit, over a cell of the order's panel now and then.
        dialogs.shown.clear();
        found = false;
        int32_t hex = r() % 8 ? int32_t(r() % kHexCount) : -1;
        Put32(s.cm + 0x132d4, uint32_t(hex));
        if (r() % 4 == 0) {
            const int cell = int(r() % 12);
            const StackRef t = PickStack(r, b);
            std::memset(Dll() + kQueueObject, 0, kQueueObjectSize);
            DllAt<uint32_t>(kQueueObject + 4 + uint32_t(cell) * 0x14) = t.Null() ? 0u : Addr32(s.Stack(t));
            Put16(under + 0x10, uint16_t(0x2f44 + cell));
            found = true;
            if (!t.Null()) hex = b.At(t).position;
        }
        reinterpret_cast<void(__fastcall*)(int, int)>(Dll() + 0x8e40)(0, slot);
        const std::optional<std::string> mine = h3::ui::SetQuickTarget(b, slot, hex, names);
        const std::string theirs = Join(dialogs.shown);
        target.Check(theirs == (mine ? "<1:" + *mine + ">" : "") && SameSlots(),
                     "it " + Str(it) + " hex " + Str(hex) + " " + theirs + " / " + (mine ? *mine : "") + Slots());
        std::memset(Dll() + kQueueObject, 0, kQueueObjectSize);

        dialogs.shown.clear();
        reinterpret_cast<void(__fastcall*)(void*)>(Dll() + 0x9890)(s.cm);
        const std::string ourList = "<1:" + h3::ui::QuickSlotList(b, c, names) + ">";
        list.Check(Join(dialogs.shown) == ourList, "it " + Str(it) + " " + Join(dialogs.shown) + " / " + ourList);

        // The pointer on a slot. Without a hero the DLL has no level to read.
        const int over = int(r() % 10);
        found = true;
        Put16(under + 0x10, uint16_t(0x2774 + over));
        std::memset(Dll() + kHoverState, 0, 16);
        const bool again = r() % 3 == 0;
        if (again) DllAt<int32_t>(kHoverState + 8) = 2, DllAt<int32_t>(kHoverState + 12) = over;
        h3::ui::Message m;
        m.id = h3::ui::kMsgMouseMove;
        shown = "<none>", frames = 0, dark.clear();
        const uint32_t taken = reinterpret_cast<uint32_t(__fastcall*)(void*, void*)>(Dll() + 0x94a0)(&m, s.cm);
        const std::string ours = h3::ui::QuickSlotHint(b, over, c, names);
        hints.Check(taken == 1 && shown == ours, "it " + Str(it) + " \"" + shown + "\" / \"" + ours + "\"");
        const auto of = h3::ui::QuickSlotCells(b, over, c);
        std::vector<int32_t> field;
        if (of)
            for (int32_t h : *of)
                if (h >= 0 && h < kHexCount) field.push_back(h);
        // Each cell halves the same pixels: the order does not show.
        std::sort(dark.begin(), dark.end());
        std::sort(field.begin(), field.end());
        std::string d;
        if (frames != (again ? 0 : 1) + (of ? 1 : 0)) d = "frames " + Str(frames) + " with " + Str(of.has_value());
        if (dark != field) {
            d += " cells";
            for (int32_t h : dark) d += " " + Str(h);
            d += " /";
            for (int32_t h : field) d += " " + Str(h);
        }
        const QuickSlot q = GetQuickSlot(over);
        cells.Check(d.empty(), "it " + Str(it) + " spell " + Str(q.spell) + " hex " + Str(q.hex) + " stack " + Str(q.stack.side) + "." +
                                    Str(q.stack.index) + " bytes " + Str(b.gridShade[101]) + "," + Str(b.gridShade[102]) + " " + d);
        withCells += !field.empty();
        noFrame += !of;
    }
    std::printf("HdCombat_SodSpQuickTexts: %d targets (%d differ), %d lists (%d differ), %d hints (%d differ), %d "
                "shadings (%d differ; %d with cells, %d without a redraw)\n",
                target.runs, target.bad, list.runs, list.bad, hints.runs, hints.bad, cells.runs, cells.bad, withCells,
                noFrame);
    CHECK(withCells > 500 && noFrame > 50);
    CHECK_EQ(target.bad, 0);
    CHECK_EQ(list.bad, 0);
    CHECK_EQ(hints.bad, 0);
    CHECK_EQ(cells.bad, 0);
}

TEST(HdCombat_SodSpBookKeys) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PanelState state(s);
    FakeWindowManager wm;
    calltrap::Traps traps;
    Dialogs dialogs;
    dialogs.Add(traps);
    int passed = 0;
    FakeHook hook(traps, traps.Thunk(1, Conv::Callee, [&](const Call&) { return uint32_t(++passed); }));
    std::mt19937 r(0x6970);
    Counter arm, key;
    int asked = 0;
    alignas(4) uint8_t book[0x100] = {};
    const auto& spells = s.db.spells;
    World w;
    while (!MakeHintWorld(r, s, w)) {}
    Put32(s.cm + 0x132fc, Addr32(book));
    for (int it = 0; it < test::Cases(8000); ++it) {
        state.Fill(r, w.b);
        const int32_t spell = r() % 8 ? int32_t(r() % 70) : r() % 2 ? -1 : 255;
        HookContext c;
        c.r[7] = uint32_t(spell);
        DllAt<int32_t>(kArmed) = h3::ui::SodSpArmedSpell() = r() % 2 ? 15 : -1;
        CallLo(0xa010, c);
        h3::ui::SodSpArmSpell(spell, spells);
        arm.Check(DllAt<int32_t>(kArmed) == h3::ui::SodSpArmedSpell(),
                  "spell " + Str(spell) + " " + Str(DllAt<int32_t>(kArmed)) + "/" + Str(h3::ui::SodSpArmedSpell()));
        // Two keys: the second finds no spell unless the first was none of the digits.
        dialogs.shown.clear(), passed = 0;
        dialogs.answer = r() % 2 ? kAccept : kDecline;
        std::vector<std::string> mine;
        for (int k = 0; k < 2; ++k) {
            h3::ui::Message m;
            m.id = r() % 6 ? h3::ui::kMsgKeyUp : h3::ui::kMsgKeyDown;
            m.codeX = int32_t(r() % 14);
            uistand::RefMessage rm = uistand::ToRef(m, 0);
            reinterpret_cast<int(__stdcall*)(void*, void*, void*)>(Dll() + 0x6970)(&hook, book, &rm);
            if (m.id != h3::ui::kMsgKeyUp) continue;  // SpellbookWindow::QuickSpellKey
            if (const auto question = h3::ui::SodSpBookDigit(m.codeX - 2, spells)) {
                mine.push_back("2:" + *question);
                if (dialogs.answer != kAccept) h3::ui::ForgetQuickTarget(m.codeX - 2);
            }
        }
        asked += int(mine.size());
        key.Check(dialogs.shown == mine && SameSlots() && passed == 2 &&
                      DllAt<int32_t>(kArmed) == h3::ui::SodSpArmedSpell(),
                  "it " + Str(it) + " " + Join(dialogs.shown) + " / " + Join(mine) + Slots() + " passed " + Str(passed));
    }
    std::printf("HdCombat_SodSpBookKeys: %d spells under the pointer (%d differ), %d pairs of keys (%d differ), %d asked\n",
                arm.runs, arm.bad, key.runs, key.bad, asked);
    CHECK(asked > 100);
    CHECK_EQ(arm.bad, 0);
    CHECK_EQ(key.bad, 0);
}

namespace {

struct Placed {
    int x = 0, y = 0, w = 0, h = 0, id = 0;
    std::string more;
    bool operator==(const Placed& o) const {
        return x == o.x && y == o.y && w == o.w && h == o.h && id == o.id && more == o.more;
    }
};
std::string Text(const std::vector<Placed>& v) {
    std::string s;
    for (const Placed& p : v)
        s += " {" + Str(p.id) + ": " + Str(p.x) + "," + Str(p.y) + " " + Str(p.w) + "x" + Str(p.h) + " " + p.more + "}";
    return s;
}
int I16At(uint32_t a) { return *reinterpret_cast<const int16_t*>(uintptr_t(a)); }
// The widgets a window of the image holds (+0x34, +0x38), from the `from`th.
std::vector<Placed> ImageWidgets(const uint8_t* window, size_t from = 0) {
    std::vector<Placed> all;
    const uint32_t begin = U32At(window + 0x34), end = U32At(window + 0x38);
    for (uint32_t p = begin + uint32_t(from) * 4; p < end; p += 4) {
        const uint32_t w = Mem<uint32_t>(p);
        all.push_back({I16At(w + 0x18), I16At(w + 0x1a), I16At(w + 0x1c), I16At(w + 0x1e), I16At(w + 0x10), ""});
    }
    return all;
}
std::string HintText(const uint8_t* window) {
    constexpr int kHintId = 7000;
    for (uint32_t p = U32At(window + 0x34); p < U32At(window + 0x38); p += 4)
        if (const uint32_t w = Mem<uint32_t>(p); I16At(w + 0x10) == kHintId)
            if (const uint32_t text = Mem<uint32_t>(w + 0x34)) return reinterpret_cast<const char*>(uintptr_t(text));
    return "";
}
std::vector<Placed> OurWidgets(const h3::ui::Window& window, size_t from = 0) {
    std::vector<Placed> all;
    for (size_t i = from; i < window.widgets.size(); ++i) {
        const h3::ui::Widget& w = *window.widgets[i];
        all.push_back({w.x, w.y, w.width, w.height, w.id, ""});
    }
    return all;
}
bool LargeStand() { return uistand::g_surface.w >= 1076 && uistand::g_surface.h >= 630; }

struct MouseHost : uistand::UiStandHost {
    int x = 0, y = 0;  // on the surface
    void MouseCoords(int& mx, int& my) override { mx = x - inputX, my = y - inputY; }  // on the canvas, as the platform gives it
};

}  // namespace

TEST(HdCombat_SodSpPanelPlaces) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    if (!LargeStand()) SKIP("a stand copy with <UI.HiRezCore> = 1 of 1076 x 630 or more and hires=1 only");
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("no stand");
    PanelState state(s);
    calltrap::Traps traps;
    std::vector<std::array<int, 6>> drawn;
    FakeHook hook(traps, traps.Thunk(4, Conv::Callee, [&](const Call& c) {
        drawn.push_back({int(c.ecx), c.I(0), c.I(1), c.I(2), c.I(3), 0});
        return 0u;
    }));
    std::mt19937 r(1);
    World w;
    while (!MakeHintWorld(r, s, w)) {}
    alignas(4) uint8_t window[0x80] = {};
    Put32(s.cm + 0x132fc, Addr32(window));
    const auto& g = uistand::g_surface;
    Put32(window + 0x18, uint32_t(g.battleX)), Put32(window + 0x1c, uint32_t(g.battleY));
    Put32(window + 0x20, 800), Put32(window + 0x24, 600);
    int bad = 0;
    for (int set = 0; set < 4; ++set) {
        const bool quick = set & 1, queue = set & 2;
        state.options.Set(21, quick), state.options.Set(22, queue);
        const h3::ui::SodSpPanelSet ours = h3::ui::SodSpPanelSet::Of(st.ui, w.b);
        if (ours.quick != quick || ours.queue != queue) ++bad, std::printf("  the set %d: %d %d\n", set, ours.quick, ours.queue);
        for (int x : {-57 - 78, 809, 800, -1, 0}) {  // the side panels' x: left of the field, right of it
            uint32_t frame[8] = {};
            frame[2] = uint32_t(x);
            HookContext c;
            c.r[5] = Addr32(frame);
            CallLo(0x9f70, c);
            const int mine = x + (x < 0 ? (quick ? -h3::ui::SodSpPanels::kQuickRoom : 0)
                                        : (queue ? h3::ui::SodSpPanels::kQueueRoom : 0));
            if (int(frame[2]) != mine) ++bad, std::printf("  set %d x %d: %d / %d\n", set, x, int(frame[2]), mine);
        }
        // The four strips HD darkens beside the window, widened for the panels.
        for (int height : {600, 622}) {
            Put32(window + 0x24, uint32_t(height));
            constexpr int kBorder = 4;  // the shadow is the border's
            const int bx = g.battleX - kBorder, by = g.battleY - kBorder, bw = 800 + 2 * kBorder, bh = height + 2 * kBorder;
            const auto plain = h3::ui::WindowManager::HdShadowParts(bx, by, bw, bh, 0, 0);
            const auto wide = h3::ui::WindowManager::HdShadowParts(bx, by, bw, bh,
                                                                   quick ? h3::ui::SodSpPanels::kQuickShadow : 0,
                                                                   queue ? h3::ui::SodSpPanels::kQueueShadow : 0);
            for (size_t i = 0; i < plain.size(); ++i) {
                drawn.clear();
                const auto& p = plain[i];
                reinterpret_cast<int(__stdcall*)(void*, void*, int, int, int, int)>(Dll() + 0x167b0)(&hook, window, p[0], p[1],
                                                                                                    p[2], p[3]);
                const std::array<int, 4> theirs = drawn.size() == 1
                                                      ? std::array<int, 4>{drawn[0][1], drawn[0][2], drawn[0][3], drawn[0][4]}
                                                      : std::array<int, 4>{};
                if (theirs != wide[i])
                    ++bad, std::printf("  set %d height %d strip %d: %d,%d %dx%d / %d,%d %dx%d\n", set, height, int(i),
                                       theirs[0], theirs[1], theirs[2], theirs[3], wide[i][0], wide[i][1], wide[i][2],
                                       wide[i][3]);
            }
        }
    }
    std::printf("HdCombat_SodSpPanelPlaces: 4 sets of options, 5 places and 8 strips each, %d differ\n", bad);
    CHECK_EQ(bad, 0);
}

TEST(HdCombat_SodSpPicker) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    if (!LargeStand()) SKIP("a stand copy with <UI.HiRezCore> = 1 of 1076 x 630 or more and hires=1 only");
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    uistand::Session session(false);
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("no stand");
    PanelState state(s);
    calltrap::Traps traps;
    Dialogs dialogs;
    dialogs.Add(traps);
    MouseHost host;
    host.inputX = st.host.inputX, host.inputY = st.host.inputY;
    traps.Add(0x50d700, 2, Conv::Callee, [&](const Call& c) {
        Mem<int32_t>(c.A(0)) = host.x, Mem<int32_t>(c.A(1)) = host.y;
        return 0u;
    });
    std::mt19937 r(0x81d0);
    std::vector<Placed> theirs;
    std::array<int, 4> theirWindow{};
    std::vector<h3::ui::Message> messages;
    std::vector<int> theirEnds;
    // The window's modal loop (vtable +0x18) and its first draw (+0x48) are the test's: the widgets read, then the
    // messages given to the window's own handler until it closes.
    uint32_t* table = reinterpret_cast<uint32_t*>(Dll() + 0x5b2f0);
    DWORD old = 0;
    CHECK(VirtualProtect(table, 0x50, PAGE_READWRITE, &old) != 0);
    const uint32_t openWas = table[0x12], modalWas = table[6];
    table[0x12] = Addr32(traps.Thunk(0, Conv::Callee, [](const Call&) { return 1u; }));
    table[6] = Addr32(traps.Thunk(1, Conv::Callee, [&](const Call& c) {
        uint8_t* window = reinterpret_cast<uint8_t*>(uintptr_t(c.ecx));
        theirs = ImageWidgets(window);
        for (size_t i = 0; i < theirs.size(); ++i) {
            if (theirs[i].id < h3::ui::QuickSpellPicker::kIcon0) continue;
            const uint32_t widget = Mem<uint32_t>(U32At(window + 0x34) + uint32_t(i) * 4);
            theirs[i].more = "frame " + Str(Mem<int32_t>(widget + 0x34)) + " " +
                             reinterpret_cast<const char*>(uintptr_t(Mem<uint32_t>(widget + 0x20)));
        }
        for (int i = 0; i < 4; ++i) theirWindow[size_t(i)] = int32_t(U32At(window + 0x18 + i * 4));
        for (const h3::ui::Message& m : messages) {
            uistand::RefMessage rm = uistand::ToRef(m, 0);
            reinterpret_cast<int(__fastcall*)(void*, void*, void*)>(Dll() + 0x8510)(window, nullptr, &rm);
            theirEnds.push_back(int(U32At(window + 0x6c)));
            if (theirEnds.back()) break;
        }
        return 0u;
    }));
    h3::ui::UiHost* hostWas = st.ui.host;
    st.ui.host = &host;
    // The screen's size where the DLL reads it (HD writes it there; the stand's image has the original's).
    const uistand::BytePatch screenW(0x403401, WordBytes(uint32_t(uistand::g_surface.w)));
    const uistand::BytePatch screenH(0x4033fc, WordBytes(uint32_t(uistand::g_surface.h)));
    Counter same;
    int opened = 0, chosen = 0;
    for (int it = 0; it < test::Cases(400); ++it) {
        World w;
        if (!MakeHintWorld(r, s, w)) continue;
        HeroState& h = w.heroes[0];
        if (r() % 8) h.bodyArtifacts[17].id = 0;
        const int dense = int(1 + r() % 12);
        for (int i = 0; i < h3::game::kHeroSpellCount; ++i)
            h.learnedSpells[i] = uint8_t(r() % uint32_t(dense) == 0), h.availableSpells[i] = uint8_t(r() % 40 == 0);
        w.hasHero[0] = true;
        WriteHintWorld(s, w);
        state.Fill(r, w.b);
        host.x = int(r() % uint32_t(uistand::g_surface.w)), host.y = int(r() % uint32_t(uistand::g_surface.h));
        messages.clear();
        for (int k = 0; k < 6; ++k) {
            h3::ui::Message m;
            static const int32_t kIds[] = {h3::ui::kMsgWidget, h3::ui::kMsgWidget, h3::ui::kMsgWidget, h3::ui::kMsgWidget,
                                           h3::ui::kMsgMouseMove, h3::ui::kMsgLeftDown, h3::ui::kMsgRightDown,
                                           h3::ui::kMsgKeyDown};
            m.id = kIds[r() % 8];
            m.codeX = m.id == h3::ui::kMsgWidget ? (r() % 2 ? 13 : 14) : int32_t(r() % 60);
            m.codeY = 200 + int32_t(r() % 12);
            messages.push_back(m);
        }
        const int slot = int(r() % 10);
        theirs.clear(), theirEnds.clear(), dialogs.shown.clear();
        theirWindow = {};
        std::memset(Dll() + kQuickObject, 0, 0x54);
        state.options.Set(21, false);  // the panel is not there to be drawn again
        reinterpret_cast<void(__fastcall*)(uint32_t, void*)>(Dll() + 0x81d0)(uint32_t(slot), s.heroes[0]);
        state.options.Set(21, true);

        const std::vector<int32_t> spells = h3::ui::QuickSpellPicker::SpellsOf(&h, s.db.spells);
        std::vector<Placed> mine;
        std::array<int, 4> window{};
        std::vector<int> ends;
        std::vector<std::string> info;
        if (!spells.empty()) {
            ++opened;
            h3::ui::QuickSpellPicker p(st.ui, spells, s.db.spells, *reinterpret_cast<int32_t*>(uintptr_t(0x69ccf4)));
            p.quickInfo = [&](int32_t, const std::string& text) { info.push_back("4:" + text); };
            mine = OurWidgets(p);
            for (size_t i = 0; i < mine.size(); ++i)
                if (mine[i].id >= h3::ui::QuickSpellPicker::kIcon0)
                    mine[i].more = "frame " + Str(static_cast<h3::ui::IconWidget*>(p.widgets[i])->frame) + " " +
                                   p.widgets[i]->HelpText();
            window = {p.x, p.y, p.width, p.height};
            for (h3::ui::Message m : messages) {
                ends.push_back(p.HandleMessage(m) == h3::ui::kForward ? 1 : 0);
                if (ends.back()) break;
            }
            if (p.chosen != -1) {
                ++chosen;
                QuickSlot q = GetQuickSlot(slot);
                q.spell = p.chosen;
                SetQuickSlot(slot, q);
            }
        }
        same.Check(theirs == mine && theirWindow == window && theirEnds == ends && dialogs.shown == info && SameSlots(),
                   "it " + Str(it) + " window " + Str(theirWindow[0]) + "," + Str(theirWindow[1]) + " " + Str(theirWindow[2]) +
                       "x" + Str(theirWindow[3]) + " / " + Str(window[0]) + "," + Str(window[1]) + " " + Str(window[2]) + "x" +
                       Str(window[3]) + Text(theirs) + " /" + Text(mine) + Slots());
    }
    st.ui.host = hostWas;
    table[0x12] = openWas, table[6] = modalWas;
    std::printf("HdCombat_SodSpPicker: %d heroes, %d windows, %d spells taken, %d differ\n", same.runs, opened, chosen,
                same.bad);
    CHECK(opened > 20 && chosen > 5);
    CHECK_EQ(same.bad, 0);
}

TEST(HdCombat_SodSpPanels) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    if (!LargeStand()) SKIP("a stand copy with <UI.HiRezCore> = 1 of 1076 x 630 or more and hires=1 only");
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    uistand::Session session(false);
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("no stand");
    PanelState state(s);
    const std::string archive = hdpicture::SodSpArchive();
    const bool framesThere = hdpicture::LoadSodSpBattleSprites();
    CHECK(framesThere);

    calltrap::Traps traps;
    Dialogs dialogs;
    dialogs.Add(traps);
    std::vector<std::string> calls;
    traps.Add(0x468440, 2, Conv::Callee, [&](const Call& c) {
        const StackRef t = s.RefOf(c.A(0));
        calls.push_back("army " + Str(t.side) + "." + Str(t.index) + " " + Str(c.I(1) & 0xff));
        return 0u;
    });
    traps.Add(0x46a080, 0, Conv::Callee, [](const Call&) { return 0u; });  // not a quick combat
    traps.Add(0x465410, 0, Conv::Callee, [](const Call&) { return 0u; });
    FakeHook hook(traps, traps.Thunk(1, Conv::Callee, [](const Call&) { return 0u; }));
    FakeHook bare(traps, traps.Thunk(0, Conv::Callee, [](const Call&) { return 0u; }));
    FakeHook after(traps, traps.Thunk(2, Conv::Callee, [](const Call&) { return 0u; }));
    const int32_t heldWas[2] = {Mem<int32_t>(0x688374), Mem<int32_t>(0x688378)};
    std::mt19937 r(0x16510);
    Counter lists, first, steps;
    bool saved = false;
    int hintTexts = 0;
    std::map<std::string, int> kinds;
    PathConstants pk;
    CHECK(LoadPathConstants(s.exe, ref::ExeFor<PathExeData>(), pk));
    const auto differ = [&]() -> std::string {
        const int width = uistand::g_surface.w;
        int n = 0, l = width, t = 1 << 20, right = -1, bottom = -1;
        for (size_t i = 0; i < st.myScreen.size(); ++i)
            if (st.myScreen[i] != st.refScreen[i]) {
                const int x = int(i) % width, y = int(i) / width;
                ++n, l = std::min(l, x), t = std::min(t, y), right = std::max(right, x), bottom = std::max(bottom, y);
            }
        return n ? " " + Str(n) + " pixels in " + Str(l) + "," + Str(t) + ".." + Str(right) + "," + Str(bottom) : "";
    };
    // The two screens into files, to look at the first difference.
    const auto save = [&st](const std::string& difference) {
        const char* dump = std::getenv("H3_PANEL_DUMP");
        if (!dump || difference.empty()) return;
        for (const auto* screen : {&st.refScreen, &st.myScreen})
            std::ofstream(std::string(dump) + (screen == &st.refScreen ? "_ref.raw" : "_my.raw"), std::ios::binary)
                .write(reinterpret_cast<const char*>(screen->data()), std::streamsize(screen->size() * 2));
    };
    // The world, and the stacks' names (+0x88, +0x8c) those of their types: the random types change alone.
    const auto write = [&s](World& world) {
        WriteHintWorld(s, world);
        for (int side = 0; side < kSides; ++side)
            for (int i = 0; i < kStacksPerSide; ++i) {
                const StackRef ref{int8_t(side), int8_t(i)};
                const int32_t type = world.b.At(ref).type;
                if (type < 0 || size_t(type) >= s.db.creatures.size()) continue;
                Put32(s.Stack(ref) + 0x88, Addr32(s.db.creatures[size_t(type)].nameSingular.c_str()));
                Put32(s.Stack(ref) + 0x8c, Addr32(s.db.creatures[size_t(type)].namePlural.c_str()));
            }
    };
    // The field's saved picture (cm +0x53b0) and the cells' places, as combatManager::generateMap sets them.
    constexpr int kFieldW = 800, kFieldH = 600;
    constexpr uint16_t kGround = 0x5a69;
    std::vector<uint16_t> refPixels(size_t(kFieldW) * kFieldH);
    uistand::RefBitmap refField;
    refField.Set(kFieldW, kFieldH, kFieldW * 2, refPixels.data());
    const uint32_t refShade = Addr32(ref::CallFast<void*>(ref::Addr{0x55aa10, 0}, "ccellshd.pcx"));
    const auto cells = std::make_unique<Battle>();
    GenerateMap(*cells);
    int shades = 0, flips = 0;
    for (int it = 0; it < test::Cases(240); ++it) {
        World w;
        if (!MakeQueueWorld(r, s, w)) continue;
        Battle& b = w.b;
        b.tacticsPhase = 0;
        for (auto& side : b.stacks)
            for (BattleStack& t : side)
                if (t.type < 0 || t.type >= 150) t.type = 0;
        b.localHuman = {1, 1};
        b.playerIds = {int32_t(r() % 8), int32_t(r() % 8)};
        write(w);
        state.Fill(r, b);
        const bool quick = r() % 4 != 0, queue = !quick || r() % 4 != 0, texts = r() % 2;
        state.options.Set(21, quick), state.options.Set(22, queue), state.options.Set(23, texts);
        st.Reset(uint32_t(it));
        st.SetGlobal(0x698a54, Addr32(uistand::Stand::RefGetFont("tiny.fnt")));
        st.SetGlobal(0x698a58, Addr32(uistand::Stand::RefGetFont("smalfont.fnt")));
        std::memset(Dll() + kQuickObject, 0, 0x677b0 - kQuickObject);
        DllAt<int32_t>(kHoverState + 12) = -1;

        uint8_t* rw = ImageNew(0x8c);
        uistand::MakeImageBattleWindow(st.refScreen, rw, 0);
        Put32(s.cm + 0x132fc, Addr32(rw));
        const size_t before = ImageWidgets(rw).size();
        HookContext c;
        c.r[6] = Addr32(rw);
        CallLo(0x9a80, c);
        // The DLL never clears a slot's picture: under the icons' few transparent dots lies what the heap held.
        if (quick)
            for (uint32_t k = 0; k < 10; ++k)
                if (const uint32_t widget = DllAt<uint32_t>(kQuickObject + 4 + k * 8)) {
                    const uint32_t pcx = Mem<uint32_t>(widget + 0x30);
                    std::memset(reinterpret_cast<void*>(uintptr_t(Mem<uint32_t>(pcx + 0x30))), 0,
                                Mem<uint32_t>(pcx + 0x28) * Mem<uint32_t>(pcx + 0x2c));
                }
        CallLo(0x16510, c);

        h3::ui::CombatScreen scr;
        scr.combatShowIt = 0;
        h3::ui::CombatWindowWorld cw;
        cw.texts = &s.db.texts;
        cw.panelPlayer = b.playerIds[0];
        cw.localPlayer = Mem<int32_t>(0x69ccf4);
        cw.infoLevel = [] { return 0; };
        cw.panels = h3::ui::SodSpPanelSet::Of(st.ui, b);
        cw.sodSpArchive = archive;
        const std::vector<uint16_t> screenBefore = st.myScreen;
        h3::ui::CombatWindow window(st.ui, cw, false);
        st.myScreen = screenBefore;
        const std::vector<Placed> theirs = ImageWidgets(rw, before), mine = OurWidgets(window, before);
        lists.Check(theirs == mine, "it " + Str(it) + Text(theirs) + " /" + Text(mine));

        // Both draw the panels alone: the window itself is the combat tests'.
        st.myScreen = st.refScreen;
        if (queue) reinterpret_cast<void(__fastcall*)(void*, void*, int)>(Dll() + 0x15cc0)(Dll() + kQueueObject, nullptr, 1);
        if (quick) reinterpret_cast<void(__fastcall*)(void*, void*, int)>(Dll() + 0x8cf0)(Dll() + kQuickObject, nullptr, 1);
        window.panels->RefreshQueue(b);
        window.panels->Redraw(b);
        std::string d = differ();
        if (!saved) save(d);
        saved = saved || !d.empty();
        first.Check(d.empty(), "it " + Str(it) + " quick " + Str(quick) + " queue " + Str(queue) + [&] {
            std::string slots;
            for (int k = 0; k < 10; ++k) slots += " " + Str(GetQuickSlot(k).spell);
            return d.empty() ? "" : " spells" + slots;
        }() + d);
        if (!d.empty()) continue;

        // The field behind the panels: its frames are the combat tests', the shades on it are compared here.
        for (int32_t hex = 0; hex < kHexCount; ++hex) {
            b.squareX[size_t(hex)] = cells->squareX[size_t(hex)], b.squareY[size_t(hex)] = cells->squareY[size_t(hex)];
            b.squareRect[size_t(hex)] = cells->squareRect[size_t(hex)];
        }
        const auto writeCells = [&] {
            for (int32_t hex = 0; hex < kHexCount; ++hex) {
                uint8_t* at = s.cm + 0x1c4 + size_t(hex) * 0x70;
                Put16(at, uint16_t(b.squareX[size_t(hex)])), Put16(at + 2, uint16_t(b.squareY[size_t(hex)]));
                for (size_t k = 0; k < 5; ++k) Put16(at + 4 + k * 2, uint16_t(b.squareRect[size_t(hex)][k]));
            }
            Put32(s.cm + 0x53b0, Addr32(refField.raw));
            Put32(s.cm + 0x13ff8, refShade);
        };
        writeCells();
        scr.postGrid = std::make_unique<h3::ui::Bitmap16>(kFieldW, kFieldH);
        scr.cellShadow = st.ui.GetBitmap816("ccellshd.pcx");
        calltrap::Traps field;
        field.Add(0x493fc0, 6, Conv::Callee, [](const Call&) { return 0u; });
        h3::ui::CombatView view(scr, b, s.db);
        const CombatContext ctx = s.Context(b.field, 2);
        CombatSearch q;
        view.search = &q, view.path = &pk, view.context = &ctx;
        LoopInputs loop;
        h3::Random rng;
        h3::ui::CombatManagerWorld mw;
        mw.loop = &loop, mw.context = &ctx, mw.rng = &rng, mw.db = &s.db;
        std::vector<std::string> myDialogs, myCalls;
        mw.dialog = [&](const std::string& text, int32_t type) {
            myDialogs.push_back(Str(type) + ":" + text);
            return dialogs.answer;
        };
        mw.viewArmy = [&](StackRef t, bool quickView) {
            myCalls.push_back("army " + Str(t.side) + "." + Str(t.index) + " " + Str(quickView));
        };
        std::string refusal;
        mw.refused = [&](const std::string& what) { refusal = what; };
        h3::ui::CombatManager manager(st.ui, scr, view, window, b, mw);
        for (int k = 0; k < 24; ++k) {
            h3::ui::Message m;
            uistand::g_qualifiers = 0;
            std::string kind;
            std::fill(refPixels.begin(), refPixels.end(), kGround);
            scr.postGrid->FillRect(0, 0, kFieldW, kFieldH, kGround);
            const uint32_t pick = r() % 12;
            int32_t hex = -1;
            // F12 in the battle: the widgets stay, the handlers read the options.
            if (r() % 10 == 0) state.options.Set(21, r() % 2), state.options.Set(22, r() % 2), ++flips;
            dialogs.shown.clear(), calls.clear(), myDialogs.clear(), myCalls.clear();
            dialogs.answer = r() % 2 ? kAccept : kDecline;
            if (pick < 5) {
                kind = "move";
                m.id = h3::ui::kMsgMouseMove;
                static const int kLeft[] = {-60, -40, -10}, kRight[] = {806, 815, 840};
                m.mouseX = r() % 3 == 0 ? int(r() % 800) : r() % 2 ? kLeft[r() % 3] : kRight[r() % 3];
                m.mouseY = int(r() % 632) - 4;
            } else if (pick < 7) {
                m.id = h3::ui::kMsgWidget;
                const bool alt = r() % 2;
                uistand::g_qualifiers = alt ? 0x20 : 0;
                const bool cell = !quick || (queue && r() % 2);  // a widget that is there
                m.codeX = cell || !alt ? h3::ui::kEvRightSelect : r() % 2 ? h3::ui::kEvRightSelect : h3::ui::kEvDeselect;
                m.codeY = (cell ? 0x2f44 : 0x2774) + int32_t(r() % 12);
                kind = std::string(cell ? "cell" : "slot") + (alt ? " alt " : " ") + Str(m.codeX);
                Put32(s.cm + 0x132d0, uint32_t(-1));
                b.creatureAtMousePos = -1;
            } else if (pick < 8) {
                kind = "redraw";
            } else if (pick < 9) {
                kind = "action";  // after an action (0x4786b0) or a click (0x474b9d) the order is taken anew
                const StackRef picked = PickStack(r, b);
                BattleStack& t = b.At(picked.Null() ? StackRef{0, 0} : picked);
                t.count = int32_t(1 + r() % 3000);
                t.info.speed = int32_t(1 + r() % 20);
                write(w);
                writeCells();
                Put32(s.cm + 0x132fc, Addr32(rw));
            } else if (pick < 11 || !quick) {  // without the option the DLL still answers the keys, ours does not
                kind = "field";
                hex = r() % 3 == 0 ? int32_t(r() % kHexCount) : -1;
                if (hex < 0) {
                    const StackRef t = PickStack(r, b);
                    hex = t.Null() ? 0 : b.At(t).position;
                }
                if (hex < 0 || hex >= kHexCount || hex % kHexColumns == 0 || hex % kHexColumns == kHexColumns - 1) hex = 20;
            } else {
                kind = "target key";
                m.id = r() % 4 ? h3::ui::kMsgKeyUp : h3::ui::kMsgKeyDown;
                m.qualifier = r() % 4 ? 1 : 0;
                m.codeX = int32_t(r() % 14);
                hex = r() % 6 ? int32_t(r() % kHexCount) : -1;
                const bool wall = r() % 2;
                Put32(s.cm + 0x40, wall ? 12u + r() % 2 : 15u);
                Mem<int32_t>(0x688374) = wall ? 5 : hex, Mem<int32_t>(0x688378) = wall ? hex : 6;
            }
            DllAt<uint32_t>(kModifiers) = uint32_t(uistand::g_qualifiers);
            if (kind == "target key") {
                uistand::RefMessage rm = uistand::ToRef(m, Addr32(rw));
                reinterpret_cast<int(__stdcall*)(void*, void*)>(Dll() + 0x6ae0)(&bare, &rm);
                h3::ui::CombatManager::QuickTargetKey(manager, m, hex);
            } else if (kind == "field") {
                HookContext at;
                at.r[1] = Addr32(s.cm), at.r[7] = uint32_t(hex);
                CallLo(0x16bb0, at);
                manager.FrameField(hex);
            } else if (kind == "action") {
                HookContext none;
                if (r() % 2) CallLo(0x164a0, none);
                else reinterpret_cast<int(__stdcall*)(void*, void*, int, int)>(Dll() + 0x16420)(&after, s.cm, 0, 0);
                window.panels->RefreshQueue(b);
            } else if (m.id) {
                uistand::RefMessage rm = uistand::ToRef(m, Addr32(rw));
                reinterpret_cast<int(__stdcall*)(void*, void*, void*)>(Dll() + 0x6b70)(&hook, s.cm, &rm);
                manager.SodSpMain(m);
            } else {
                HookContext none;
                CallLo(0x168c0, none);
                window.panels->Redraw(b);
            }
            ++kinds[kind];
            // The hint line: its text; its pixels are left out (the trap above takes its background too).
            const std::string ourHint = window.hint->text;
            std::string theirHint = HintText(rw);
            if (const size_t at = theirHint.find(kNoneText); at != std::string::npos)
                theirHint.replace(at, std::strlen(kNoneText), h3::ui::screens::TextLine(s.db.texts, h3::game::TextFileId::AdvObjNames, 0));
            for (int y = 0; y < window.hint->height; ++y) {
                const size_t row = size_t(uistand::g_surface.battleY + window.hint->y + y) * size_t(uistand::g_surface.w) +
                                   size_t(uistand::g_surface.battleX + window.hint->x);
                std::copy_n(st.refScreen.begin() + std::ptrdiff_t(row), window.hint->width,
                            st.myScreen.begin() + std::ptrdiff_t(row));
            }
            d = differ();
            if (theirHint != ourHint) d += " hint " + theirHint + " / " + ourHint;
            hintTexts += !ourHint.empty();
            const bool shaded = std::any_of(refPixels.begin(), refPixels.end(), [](uint16_t p) { return p != kGround; });
            shades += shaded;
            if (std::memcmp(refPixels.data(), scr.postGrid->Map(0, 0), refPixels.size() * 2)) d += " the field's shades";
            if (!saved) save(d);
            saved = saved || !d.empty();
            const bool ok = d.empty() && dialogs.shown == myDialogs && calls == myCalls && SameSlots() && refusal.empty();
            steps.Check(ok, "it " + Str(it) + " step " + Str(k) + " " + kind + " " + Str(m.mouseX) + "," + Str(m.mouseY) + " " +
                                Str(m.codeY) + d + " " + Join(dialogs.shown) + Join(calls) + " / " + Join(myDialogs) +
                                Join(myCalls) + Slots() + refusal);
            if (!ok) break;
        }
        uistand::g_qualifiers = 0;
    }
    std::printf("HdCombat_SodSpPanels: %d widget lists (%d differ), %d first pictures (%d differ), %d steps (%d differ, %d "
                "with a hint, %d with shaded cells):",
                lists.runs, lists.bad, first.runs, first.bad, steps.runs, steps.bad, hintTexts, shades);
    for (const auto& [k, n] : kinds) std::printf(" %s:%d", k.c_str(), n);
    std::printf("\n");
    Mem<int32_t>(0x688374) = heldWas[0], Mem<int32_t>(0x688378) = heldWas[1];
    CHECK(first.runs > 10);
    CHECK(shades > 40);
    CHECK(flips > 40);
    CHECK_EQ(lists.bad, 0);
    CHECK_EQ(first.bad, 0);
    CHECK_EQ(steps.bad, 0);
}

// spellint.def has 79 frames: for the last three slots the DLL reads past them (its error box, or what lies there); ours
// leaves the place empty.
void KeepIcons(BattleStack& t) {
    for (size_t i = 78; i < std::size(t.spellDuration); ++i) t.spellDuration[i] = 0;
}

// The window of a stack's spells: the DLL's object goes to the quick view, where both windows are drawn.
TEST(HdCombat_SodSpStackEffects) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    if (!LargeStand()) SKIP("a stand copy with <UI.HiRezCore> = 1 of 1076 x 630 or more and hires=1 only");
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    uistand::Session session(false);
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("no stand");
    PanelState state(s);
    const h3::ui::SodSpEffectTexts textsWas = h3::ui::SodSpEffectText();
    h3::ui::SodSpEffectText() = {DllString(kTexts + 6 * 0x18),  DllString(kTexts + 7 * 0x18),  DllString(kTexts + 8 * 0x18),
                                 DllString(kTexts + 9 * 0x18),  DllString(kTexts + 10 * 0x18), DllString(kTexts + 11 * 0x18),
                                 DllString(kTexts + 12 * 0x18)};
    const uistand::BytePatch screenW(0x403401, WordBytes(uint32_t(uistand::g_surface.w)));
    const uistand::BytePatch screenH(0x4033fc, WordBytes(uint32_t(uistand::g_surface.h)));
    calltrap::Traps traps;
    std::array<int, 4> place{};
    int shown = 0;
    traps.Add(0x603000, 1, Conv::Callee, [&](const Call& c) {
        uint8_t* window = reinterpret_cast<uint8_t*>(uintptr_t(c.A(0)));
        for (int i = 0; i < 4; ++i) place[size_t(i)] = int32_t(U32At(window + 0x18 + i * 4));
        constexpr uistand::GogAddr kDrawWindow = 0x5ff020;  // heroWindow::drawWindow(update, low, high)
        ref::CallThis<void>(kDrawWindow, static_cast<void*>(window), 1, h3::ui::kAllWidgetsLow, h3::ui::kAllWidgetsHigh);
        ++shown;
        return 0u;
    });
    std::mt19937 r(0x3360);
    Counter same;
    std::map<int, int> sizes;
    int none = 0;
    for (int it = 0; it < test::Cases(400); ++it) {
        World w;
        if (!MakeHintWorld(r, s, w)) continue;
        const StackRef at{int8_t(r() % 2), int8_t(r() % kStacksPerSide)};
        BattleStack& t = w.b.At(at);
        const uint32_t dense = 1 + r() % 40;
        for (int32_t& v : t.spellDuration) v = r() % 40 < dense ? 0 : int32_t(r() % (r() % 6 ? 9 : 100000)) - (r() % 9 == 0 ? 4 : 0);
        if (r() % 5 == 0) for (int32_t& v : t.spellDuration) v = 0;
        KeepIcons(t);
        t.info.flags = (t.info.flags & ~0xe000000u) | (r() & 0xe000000u);
        t.retaliations = int32_t(r() % 5000), t.info.spellCharges = int32_t(r() % 12) - 1;
        WriteHintWorld(s, w);
        const int32_t hex = int32_t(r() % kHexCount);
        uint8_t* cell = s.cm + 0x1c4 + size_t(hex) * 0x70;
        const bool empty = r() % 8 == 0;
        cell[0x18] = empty ? 0xff : uint8_t(at.side), cell[0x19] = uint8_t(at.index);
        st.Reset(uint32_t(it));
        st.SetGlobal(0x698a54, Addr32(uistand::Stand::RefGetFont("tiny.fnt")));
        st.SetGlobal(0x698a58, Addr32(uistand::Stand::RefGetFont("smalfont.fnt")));
        std::fill(st.refScreen.begin(), st.refScreen.end(), uint16_t(0x5a69));
        st.myScreen = st.refScreen;
        shown = 0, place = {};
        reinterpret_cast<void(__fastcall*)(int32_t, void*)>(Dll() + 0x3360)(hex, nullptr);
        cell[0x18] = 0xff;
        if (empty) {
            ++none;
            same.Check(shown == 0, "it " + Str(it) + " a window for no stack");
            continue;
        }
        h3::ui::StackEffectsWindow mine(st.ui, t, Mem<int32_t>(0x69ccf4));
        const std::array<int, 4> ours{mine.x, mine.y, mine.width, mine.height};
        mine.DrawWindow(true, h3::ui::kAllWidgetsLow, h3::ui::kAllWidgetsHigh);
        ++sizes[mine.height];
        int pixels = 0;
        for (size_t i = 0; i < st.myScreen.size(); ++i) pixels += st.myScreen[i] != st.refScreen[i];
        if (const char* dump = std::getenv("H3_PANEL_DUMP"); dump && pixels && !same.bad)
            for (const auto* screen : {&st.refScreen, &st.myScreen})
                std::ofstream(std::string(dump) + (screen == &st.refScreen ? "_ref.raw" : "_my.raw"), std::ios::binary)
                    .write(reinterpret_cast<const char*>(screen->data()), std::streamsize(screen->size() * 2));
        same.Check(shown == 1 && place == ours && !pixels, "it " + Str(it) + " place " + Str(place[0]) + "," + Str(place[1]) + " " +
                                                    Str(place[2]) + "x" + Str(place[3]) + " / " + Str(ours[0]) + "," +
                                                    Str(ours[1]) + " " + Str(ours[2]) + "x" + Str(ours[3]) + ", " +
                                                    Str(pixels) + " pixels, " + h3::ui::StackEffectsWindow::StatusOf(t));
    }
    h3::ui::SodSpEffectText() = textsWas;
    std::printf("HdCombat_SodSpStackEffects: %d windows (%d differ), %d cells without a stack, heights:", same.runs, same.bad, none);
    for (const auto& [h, n] : sizes) std::printf(" %d:%d", h, n);
    std::printf("\n");
    CHECK(sizes.size() > 3);
    CHECK_EQ(same.bad, 0);
}

// A font of the image's cache for one test: given back after it, so that the next tests load their own (HD's or the LOD's).
struct HeldFont {
    void* item;
    explicit HeldFont(const char* name) : item(uistand::Stand::RefGetFont(name)) {}
    HeldFont(const HeldFont&) = delete;
    HeldFont& operator=(const HeldFont&) = delete;
    ~HeldFont() { ref::CallThis<void>((*reinterpret_cast<uint32_t* const*>(item))[1], item); }  // resource::dispose
};

// combatManager::main's keys that need no panel, the defence Ctrl + Z asks for and the look at a hero. The original is
// a stand-in that notes the call.
TEST(HdCombat_SodSpBattleKeys) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    uistand::Session session(false);
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("no stand");
    // GetBitmap816 stays HD's: the DLL's window asks for HD_TStat.pcx, and a placeholder would stay in the image's cache
    // for the tests after this one.
    hd::OriginalWith original({0x55aa10});
    const HeldFont tiny("tiny.fnt"), small("smalfont.fnt");
    PanelState state(s);
    constexpr uint32_t kArmedAt = 0x67798, kArmedRound = 0x6779c, kFeatures = 0x666d8;
    std::array<uint8_t, h3::mod::SodSpSession::kFeatureCount> featuresWas{};
    std::memcpy(featuresWas.data(), Dll() + kFeatures, featuresWas.size());
    const auto oursWas = h3::mod::SodSpSessionState().features;
    calltrap::Traps traps;
    Dialogs dialogs;
    dialogs.Add(traps);
    bool hidden = false;
    int originals = 0, windows = 0;
    std::vector<int> heroViews;
    traps.Add(0x46a080, 0, Conv::Callee, [&](const Call&) { return uint32_t(hidden); });
    traps.Add(0x603000, 1, Conv::Callee, [&](const Call&) { return ++windows, 0u; });
    traps.Add(0x50cea0, 2, Conv::Callee, [](const Call&) { return 0u; });  // setPointer
    traps.Add(0x4e1a70, 2, Conv::Callee, [&](const Call& c) {
        heroViews = {int(c.ecx), int(c.edx), c.I(0), c.I(1)};
        return 0u;
    });
    // F12 and Ctrl + F12: SoD_SP's option window and its colours.
    int options[2] = {}, opened = 0;
    DWORD oldProtection = 0;
    for (uint32_t rva : {0x33bc0u, 0x34a80u}) {
        VirtualProtect(Dll() + rva, 16, PAGE_EXECUTE_READWRITE, &oldProtection);
        traps.Add(uint32_t(uintptr_t(Dll() + rva)), 0, Conv::Callee, [&, rva](const Call&) { return ++options[rva == 0x34a80], 0u; });
    }
    FakeHook hook(traps, traps.Thunk(1, Conv::Callee, [&](const Call&) { return ++originals, 5u; }));
    std::mt19937 r(0x6b70);
    Counter keys, defends, looks;
    int taken = 0, asked = 0, told = 0, seen = 0;
    h3::combat::SodSpDefend& ours = h3::combat::SodSpDefendAll();
    for (int it = 0; it < test::Cases(400); ++it) {
        World w;
        if (!MakeHintWorld(r, s, w)) continue;
        Battle& b = w.b;
        for (int side = 0; side < 2; ++side) w.hasHero[size_t(side)] = r() % 3 != 0;
        for (auto& side : b.stacks)
            for (BattleStack& t : side) KeepIcons(t);
        WriteHintWorld(s, w);
        for (int side = 0; side < 2; ++side) {
            b.field.heroes[size_t(side)] = w.hasHero[size_t(side)] ? &w.heroes[size_t(side)] : nullptr;
            Put32(s.cm + 0x53cc + uint32_t(side) * 4, w.hasHero[size_t(side)] ? Addr32(s.heroes[size_t(side)]) : 0);
        }
        state.Fill(r, b);
        st.Reset(uint32_t(it));
        st.SetGlobal(0x698a54, Addr32(tiny.item));
        st.SetGlobal(0x698a58, Addr32(small.item));
        h3::ui::CombatScreen scr;
        scr.combatShowIt = 0;
        h3::ui::CombatWindowWorld cw;
        cw.texts = &s.db.texts;
        cw.infoLevel = [] { return 0; };
        h3::ui::CombatWindow window(st.ui, cw, false);
        h3::ui::CombatView view(scr, b, s.db);
        const CombatContext ctx = s.Context(b.field, 2);
        h3::Random rng;
        LoopInputs loop;
        h3::ui::CombatManagerWorld mw;
        mw.loop = &loop, mw.context = &ctx, mw.rng = &rng, mw.db = &s.db;
        mw.dialog = [](const std::string&, int32_t) { return 0; };
        int myWindows = 0, myOptions[2] = {};
        mw.stackEffects = [&](StackRef) { ++myWindows; };
        mw.sodspOptions = [&](bool colours) { ++myOptions[colours]; };
        h3::ui::CombatManager manager(st.ui, scr, view, window, b, mw);
        std::memset(Dll() + kArmedAt, 0, 8);
        ours = {}, ours.round = 0;
        for (int k = 0; k < 24; ++k) {
            const bool multiplayer = r() % 6 == 0;
            state.options.SetMultiplayer(multiplayer);
            hidden = b.field.hidden = r() % 6 == 0;
            b.options.goSolo = Mem<uint8_t>(kGoSoloEng) = r() % 6 == 0;
            for (size_t f : {size_t(4), size_t(10)})
                DllAt<uint8_t>(kFeatures + uint32_t(f)) = h3::mod::SodSpSessionState().features[f] = uint8_t(r() % 2);
            const int32_t cell = r() % 3 ? int32_t(r() % kHexCount) : -1;
            // The highlighted stack's cell and the cell under the pointer are two fields: over a hero -1 and 0xfc / 0xfd.
            b.creatureAtMousePos = cell;
            b.lastCellIndex = r() % 2 ? cell : r() % 2 ? 0xfc + int32_t(r() % 2) : int32_t(r() % kHexCount);
            Put32(s.cm + 0x132d0, uint32_t(cell)), Put32(s.cm + 0x132d4, uint32_t(b.lastCellIndex));
            if (r() % 3 == 0) {
                b.turnNumber = int32_t(r() % 3);
                Put32(s.cm + 0x13d6c, uint32_t(b.turnNumber));
            }
            uistand::g_qualifiers = r() % 2 ? 0x20 : int(r() % 64);
            DllAt<uint32_t>(kModifiers) = uint32_t(uistand::g_qualifiers) & 0x27;
            h3::ui::Message m;
            if (r() % 3) {
                m.id = r() % 6 ? h3::ui::kMsgKeyDown : h3::ui::kMsgKeyUp;
                static const int kKeys[] = {0x2c, 0x2c, 0x2c, 0x10, 0x10, 0x15, 0x21, 0x58, 0x58};
                m.codeX = kKeys[r() % 9];
                static const int kHeld[] = {0, 4, 4, 1, 5, 0x20};
                m.qualifier = kHeld[r() % 6];
            } else {
                m.id = h3::ui::kMsgWidget;
                m.codeX = r() % 5 ? h3::ui::kEvRightSelect : h3::ui::kEvDeselect;
                m.codeY = r() % 2 ? 0x7d0 + int(r() % 16) : 0;
            }
            originals = windows = myWindows = 0;
            options[0] = options[1] = myOptions[0] = myOptions[1] = 0;
            uistand::RefMessage rm = uistand::ToRef(m, 0);
            const int theirs = reinterpret_cast<int(__stdcall*)(void*, void*, void*)>(Dll() + 0x6b70)(&hook, s.cm, &rm);
            h3::ui::Message mine = m;
            const std::optional<int> my = manager.SodSpMain(mine);
            // With the option off ours answers no key of the quick spells: the list on the spell button.
            const bool same = (originals == 0) == my.has_value() && (!my || *my == theirs) && windows == myWindows && options[0] == myOptions[0] &&
                              options[1] == myOptions[1] &&
                              DllAt<int32_t>(kArmedAt) == int(ours.armed) && DllAt<int32_t>(kArmedRound) == ours.round;
            taken += my.has_value(), seen += windows, opened += options[0] + options[1];
            keys.Check(same, "it " + Str(it) + "." + Str(k) + " message " + Str(m.id) + " " + Str(m.codeX) + " " + Str(m.codeY) +
                                 " keys " + Str(m.qualifier) + "/" + Str(uistand::g_qualifiers) + " cell " + Str(cell) + ": " +
                                 Str(theirs) + " originals " + Str(originals) + " windows " + Str(windows) + "/" + Str(myWindows) +
                                 " armed " + Str(DllAt<int32_t>(kArmedAt)) + "/" + Str(ours.armed) + (my ? " taken" : ""));
            // Before main reads the order.
            b.nextAction = r() % 3 ? 0 : int32_t(r() % 12);
            b.currentActiveSide = int32_t(r() % 2);
            b.localHuman = {uint8_t(r() % 2), uint8_t(r() % 2)};
            Put32(s.cm + 0x3c, uint32_t(b.nextAction)), Put32(s.cm + 0x132c0, uint32_t(b.currentActiveSide));
            s.cm[0x54a6] = b.localHuman[0], s.cm[0x54a7] = b.localHuman[1];
            const int32_t before = b.nextAction;
            HookContext at;
            at.r[3] = Addr32(s.cm);
            const int go = CallLo(0x6170, at);
            ours.Apply(b);
            asked += b.nextAction != before;
            defends.Check(go == 1 && int32_t(U32At(s.cm + 0x3c)) == b.nextAction && DllAt<int32_t>(kArmedAt) == int(ours.armed) &&
                              DllAt<int32_t>(kArmedRound) == ours.round,
                          "it " + Str(it) + "." + Str(k) + " order " + Str(int32_t(U32At(s.cm + 0x3c))) + "/" + Str(b.nextAction) +
                              " round " + Str(DllAt<int32_t>(kArmedRound)) + "/" + Str(ours.round));
            // The right button on a hero.
            const int32_t index = r() % 4 ? 0xfc + int32_t(r() % 2) : int32_t(r() % 0x100);
            originals = 0, heroViews.clear();
            reinterpret_cast<int(__stdcall*)(void*, void*, int)>(Dll() + 0x236d0)(&hook, s.cm, index);
            const bool look = manager.SodSpLooksAtHero(index);
            told += look;
            std::vector<int> expected;
            if (look) {
                int32_t id = 0;
                std::memcpy(&id, s.heroes[size_t(index - 0xfc)] + 0x1a, 4);
                expected = {id, 0, 0, 0};
            }
            looks.Check((originals == 0) == look && heroViews == expected,
                        "it " + Str(it) + "." + Str(k) + " index " + Str(index) + " originals " + Str(originals) + " look " + Str(look));
        }
        uistand::g_qualifiers = 0;
    }
    ours = {};
    state.options.SetMultiplayer(false);
    std::memset(Dll() + kArmedAt, 0, 8);
    std::memcpy(Dll() + kFeatures, featuresWas.data(), featuresWas.size());
    h3::mod::SodSpSessionState().features = oursWas;
    std::printf("HdCombat_SodSpBattleKeys: %d messages (%d differ; %d taken, %d windows of a stack), %d orders (%d differ; %d "
                "defences), %d right clicks (%d differ; %d heroes)\n",
                keys.runs, keys.bad, taken, seen, defends.runs, defends.bad, asked, looks.runs, looks.bad, told);
    CHECK(taken > 100 && asked > 20 && told > 50 && seen > 3 && opened > 20);
    CHECK_EQ(keys.bad, 0);
    CHECK_EQ(defends.bad, 0);
    CHECK_EQ(looks.bad, 0);
}

// Shift + F9 in a battle: main (0x10006b70) with oldmain's registers kept by the LoHook 0x4f0506 does not come back; it
// goes on in oldmain after the executive's loop (0x4f051b) with the command "load". A thread of its own takes the call.
TEST(HdCombat_SodSpLoadFromBattle) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PanelState state(s);
    constexpr uint32_t kGameCommand = 0x697728, kInCampaign = 0x69779c, kAdvManager = 0x6992b8, kQuickLoad = 0x67abc,
                       kKeptHandlerSite = 0x4f0506, kAfterLoop = 0x4f051b;
    struct Run {
        void* hook = nullptr;
        void* cm = nullptr;
        uistand::RefMessage message;
        bool cameBack = false;
    };
    calltrap::Traps traps;
    int removed = 0, landed = 0;
    uint32_t removedWhat = 0;
    std::vector<uint8_t> adv(0x400, 0), window(0x100, 0), messages(0x10, 0);
    traps.Add(0x4b0950, 1, Conv::Callee, [&](const Call& c) { return ++removed, removedWhat = c.A(0), 0u; });
    traps.Add(0x46a080, 0, Conv::Callee, [](const Call&) { return 0u; });
    traps.Add(kAfterLoop, 0, Conv::Callee, [&](const Call&) -> uint32_t {
        ++landed;
        ExitThread(0);
    });
    FakeHook hook(traps, traps.Thunk(1, Conv::Callee, [](const Call&) { return 0u; }));
    // The places the DLL finds through the code: the battle's messages (0x493ea2) and its window (0x4ad195).
    const uint32_t messagesAt = Mem<uint32_t>(0x493ea2), windowAt = Mem<uint32_t>(0x4ad195);
    std::printf("HdCombat_SodSpLoadFromBattle: messages %08x, window %08x\n", messagesAt, windowAt);
    const uint32_t advWas = Mem<uint32_t>(kAdvManager), commandWas = Mem<uint32_t>(kGameCommand);
    const uint32_t campaignWas = Mem<uint32_t>(kInCampaign);
    uint32_t listWas[4], fieldWas = Mem<uint32_t>(windowAt + 0x10);
    std::memcpy(listWas, reinterpret_cast<void*>(uintptr_t(messagesAt)), sizeof listWas);
    const int32_t kindWas = DllAt<int32_t>(kQuickLoad);
    (void)kKeptHandlerSite;
    for (int campaign = 0; campaign < 2; ++campaign) {
        std::memset(reinterpret_cast<void*>(uintptr_t(messagesAt + 4)), 0, 12);
        Mem<uint32_t>(kAdvManager) = Addr32(adv.data());
        Mem<uint8_t>(kInCampaign) = uint8_t(campaign);
        Mem<uint32_t>(kGameCommand) = 0, Mem<uint32_t>(windowAt + 0x10) = 7;
        Put32(adv.data() + 0x218, 5), Put32(adv.data() + 0x21c, 6);
        removed = landed = 0;
        Run run;
        run.hook = &hook, run.cm = s.cm;
        h3::ui::Message m;
        m.id = h3::ui::kMsgKeyDown, m.codeX = 0x43, m.qualifier = 1;
        run.message = uistand::ToRef(m, 0);
        HANDLE thread = CreateThread(nullptr, 0, [](void* p) -> DWORD {
            Run& a = *static_cast<Run*>(p);
            alignas(16) uint8_t stack[0x1000];
            HookContext at;  // oldmain's registers: a place below this frame
            at.r[4] = Addr32(stack + 0x800), at.r[5] = Addr32(stack + 0xc00);
            CallLo(0x8740, at);
            reinterpret_cast<int(__stdcall*)(void*, void*, void*)>(Dll() + 0x6b70)(a.hook, a.cm, &a.message);
            a.cameBack = true;
            return 0;
        }, &run, 0, nullptr);
        CHECK(thread != nullptr);
        CHECK_EQ(int(WaitForSingleObject(thread, 20000)), int(WAIT_OBJECT_0));
        CloseHandle(thread);
        CHECK(!run.cameBack);
        CHECK_EQ(landed, 1);
        CHECK_EQ(removed, 1);
        CHECK_EQ(removedWhat, Addr32(s.cm));
        CHECK_EQ(int(Mem<uint32_t>(kGameCommand)), 102);  // ours: LeaveBattle(102, quick)
        CHECK_EQ(DllAt<int32_t>(kQuickLoad), campaign + 1);
        CHECK_EQ(int(U32At(adv.data() + 0x218)), -1);
        CHECK_EQ(int(U32At(adv.data() + 0x21c)), -1);
        CHECK_EQ(int(Mem<uint32_t>(windowAt + 0x10)), 0);
    }
    DllAt<int32_t>(kQuickLoad) = kindWas;
    Mem<uint32_t>(kAdvManager) = advWas, Mem<uint32_t>(kGameCommand) = commandWas, Mem<uint32_t>(kInCampaign) = campaignWas;
    Mem<uint32_t>(windowAt + 0x10) = fieldWas;
    std::memcpy(reinterpret_cast<void*>(uintptr_t(messagesAt)), listWas, sizeof listWas);

    // Ours: the same key, the command and the kind of the load handed to the host, the manager's end at once.
    uistand::Session session(false);
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("no stand");
    std::mt19937 r(0x86a0);
    World w;
    while (!MakeHintWorld(r, s, w)) {}
    st.Reset(1);
    h3::ui::CombatScreen scr;
    h3::ui::CombatWindowWorld cw;
    cw.texts = &s.db.texts;
    cw.infoLevel = [] { return 0; };
    h3::ui::CombatWindow window2(st.ui, cw, false);
    h3::ui::CombatView view(scr, w.b, s.db);
    const CombatContext ctx = s.Context(w.b.field, 2);
    h3::Random rng;
    LoopInputs loop;
    h3::ui::CombatManagerWorld mw;
    mw.loop = &loop, mw.context = &ctx, mw.rng = &rng, mw.db = &s.db;
    std::vector<int32_t> commands;
    mw.leaveGame = [&](int32_t command, bool quick) { commands = {command, quick}; };
    for (int multiplayer = 1; multiplayer >= 0; --multiplayer) {
        state.options.SetMultiplayer(multiplayer);
        h3::ui::CombatManager manager(st.ui, scr, view, window2, w.b, mw);
        h3::ui::Message m;
        m.id = h3::ui::kMsgKeyDown, m.codeX = 0x43, m.qualifier = 1;
        manager.SodSpMain(m);
        CHECK_EQ(manager.leave, multiplayer ? -1 : 102);
        CHECK_EQ(int(commands.size()), multiplayer ? 0 : 2);
        if (multiplayer) continue;
        CHECK_EQ(commands[0], 102);
        CHECK_EQ(commands[1], 1);
        m = {}, m.id = h3::ui::kMsgMouseMove;
        CHECK_EQ(manager.Main(m), h3::ui::kForward);
        CHECK_EQ(m.id, h3::ui::kMsgExecutive);
    }
}

// doCombat's two links 0x1000a2b0 and 0x1000dde0, one inside the other as in the game (HD+'s links between them are not
// there): the arguments reach the battle as they were, the wall spell's held cell does not.
TEST(HdCombat_SodSpBattleStart) {
    if (!Dll()) SKIP("SoD_SP.dll not loaded");
    AttackStand s;
    if (!s.ok) SKIP("no game data");
    PanelState state(s);
    using Link = int(__stdcall*)(void*, void*, int, int, int, int, int, int, int, int, int, int);
    calltrap::Traps traps;
    std::array<int, 10> got{};
    FakeHook inner(traps, traps.Thunk(10, Conv::Callee, [&](const Call& c) {
        for (int i = 0; i < 10; ++i) got[size_t(i)] = c.I(i);
        return 0u;
    }));
    FakeHook outer(traps, traps.Thunk(10, Conv::Callee, [&](const Call& c) {
        reinterpret_cast<Link>(Dll() + 0xdde0)(&inner, reinterpret_cast<void*>(uintptr_t(c.ecx)), c.I(0), c.I(1), c.I(2),
                                               c.I(3), c.I(4), c.I(5), c.I(6), c.I(7), c.I(8), c.I(9));
        return 0u;
    }));
    const int32_t was = Mem<int32_t>(0x688378);
    std::mt19937 r(0x4ad160);
    int bad = 0;
    for (int it = 0; it < 64; ++it) {
        state.options.Set(9, it % 2);  // OriginalRNG
        std::array<int, 10> a{};
        for (int& v : a) v = int(r());
        if (it % 4 < 2) a[7] = -1;  // the seed
        h3::combat::SodSpDefendAll() = {true, int(r() % 9)};
        DllAt<int32_t>(0x67798) = 1, DllAt<int32_t>(0x6779c) = h3::combat::SodSpDefendAll().round;
        Mem<int32_t>(0x688378) = h3::ui::CombatManager::targetStatics_.castWallIndex = int(r() % kHexCount);
        reinterpret_cast<Link>(Dll() + 0xa2b0)(&outer, s.cm, a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9]);
        h3::ui::CombatManager::ForgetWallTarget();
        h3::combat::SodSpDefendAll() = {};
        bad += DllAt<int32_t>(0x67798) != 0 || DllAt<int32_t>(0x6779c) != h3::combat::SodSpDefendAll().round;
        bad += got != a || Mem<int32_t>(0x688378) != h3::ui::CombatManager::targetStatics_.castWallIndex;
    }
    Mem<int32_t>(0x688378) = was;
    std::printf("HdCombat_SodSpBattleStart: 64 battles, %d differ\n", bad);
    CHECK_EQ(bad, 0);
}
