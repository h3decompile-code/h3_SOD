// Diff tests of the hero's skill, backpack and view helpers (h3/game/hero_skills.*) and of the combination artifacts
// (h3/game/hero_artifacts.*): the image's functions run on random game heroes written into its game object, ours on
// the same records; the whole 0x492-byte record and the results are compared. Ours runs first: a case it refuses is
// counted and not given to the image (the original reads outside the hero there).
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/hero_stand.h"
#include "h3/game/hero_artifacts.h"
#include "h3/game/hero_level.h"
#include "h3/game/hero_meeting.h"
#include "h3/game/hero_skills.h"
#include "h3/mod/options.h"
#include "test.h"

using namespace h3::game;
using namespace herotest;

namespace {
namespace sk {
constexpr ref::Addr kSetSS = {0x4e2480, 0};            // thiscall hero::setSS(skill, level)
constexpr ref::Addr kTakeSS = {0x4e24c0, 0};           // thiscall hero::takeSS(skill, levels) -> int
constexpr ref::Addr kNthSS = {0x4e2610, 0};            // thiscall hero::getNthSS(n) -> int
constexpr ref::Addr kEquipped = {0x4d92e0, 0};         // thiscall hero::getEquippedArtifacts(bool) -> int
constexpr ref::Addr kInBackpack = {0x4d9330, 0};       // thiscall hero::getNumberInBackpack(bool) -> int
constexpr ref::Addr kLastBackpack = {0x4dc000, 0};     // thiscall hero::getLastBackpackIndex() -> int
constexpr ref::Addr kRotateLeft = {0x4dc020, 0};       // thiscall hero::rotateBackpackLeft()
constexpr ref::Addr kRotateRight = {0x4dc080, 0};      // thiscall hero::rotateBackpackRight()
constexpr ref::Addr kHighestSchool = {0x4e5430, 0};    // thiscall hero::getHighestSchool(mask) -> int
constexpr ref::Addr kMobilityFrame = {0x4e55a0, 0};    // thiscall hero::getMobilityFrame() -> int
constexpr ref::Addr kManaFrame = {0x4e55f0, 0};        // thiscall hero::getManaFrame() -> int
constexpr ref::Addr kVisitedArena = {0x4e5630, 0};     // thiscall hero::visitedArena(cell*) -> bool
constexpr ref::Addr kSetVisitedArena = {0x4e5650, 0};  // thiscall hero::setVisitedArena(cell*)
constexpr ref::Addr kIdentifyLevel = {0x4e6050, 0};    // thiscall hero::getIdentifyLevel() -> int
constexpr ref::Addr kIdentifyRange = {0x4e6080, 0};    // thiscall hero::isInIdentifyRange(point*) -> bool
constexpr ref::Addr kGiveResource = {0x4e3870, 0};    // thiscall hero::giveResource(resource, amount)
constexpr ref::Addr kPrimaryTotal = {0x4e5bd0, 0};     // thiscall hero::getPrimarySkillTotal() -> short
constexpr ref::Addr kHasParts = {0x4dc0f0, 0};         // thiscall hero::hasCombinationArtifactComponents(combo) -> u8
constexpr ref::Addr kAssemble = {0x4dc1a0, 0};         // thiscall hero::assembleCombinationArtifact(combo, slot) -> u8
constexpr ref::Addr kDisassemble = {0x4dc2e0, 0};      // thiscall hero::disassembleCombinationArtifact(slot)
constexpr ref::Addr kOffer = {0x4dc370, 0};            // thiscall hero::offerCombinationArtifactAssembly(slot)
constexpr ref::Addr kNormalDialog = {0x4f6c00, 0};     // fastcall normalDialog(text, type, 10 more)
constexpr ref::Addr kWindowManager = {0x6992d0, 0};    // windowManager*: +0x38 the dialog's return
constexpr ref::Addr kGeneralText = {0x6a5dc4, 0};      // genrltxt.txt resource: line pointers at +0x20
constexpr ref::Addr kExchangeSpells = {0x4a25b0, 0};   // fastcall exchangeSpells(first, second)
constexpr ref::Addr kExtendedDialog = {0x4f7d20, 0};   // fastcall extendedDialog(text, vector<resource>*, x, y, timeout)
constexpr ref::Addr kCurrentPlayer = {0x69ccfc, 0};    // playerData*: isLocalHuman reads +0xe2 and +0xe1
constexpr uint32_t kCombinationBits = 0xe8;            // playerData: bitset<12>
}  // namespace sk

// A jump to a thunk over the entry of an image function, undone on destruction.
class EntryPatch {
public:
    EntryPatch(ref::Addr func, const void* thunk) : at_(At<uint8_t>(func)) {
        std::memcpy(saved_, at_, 5);
        const int32_t rel = int32_t(reinterpret_cast<uintptr_t>(thunk) - (uintptr_t(at_) + 5));
        at_[0] = 0xE9;
        std::memcpy(at_ + 1, &rel, 4);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    ~EntryPatch() {
        std::memcpy(at_, saved_, 5);
        FlushInstructionCache(GetCurrentProcess(), nullptr, 0);
    }
    EntryPatch(const EntryPatch&) = delete;
    EntryPatch& operator=(const EntryPatch&) = delete;

private:
    uint8_t* at_;
    uint8_t saved_[5] = {};
};

// The image's question: recorded (type and the artifact shown), answered with g_answer through the window manager.
uint8_t g_windowManager[0x100];
bool g_answer = false;
std::vector<int32_t> g_asked;
void __fastcall ImageDialog(const char*, int type, int, int, int resType, int artifact, int, int, int, int, int, int) {
    g_asked.push_back(type == 2 && resType == 8 ? artifact : -1000);
    Put32(g_windowManager + 0x38, g_answer ? 0x7805 : 0x7806);
}

// genrltxt.txt for the image, replaced for the test: line i is "<i:%s>" (the same lines go to our side).
struct FakeGeneralText {
    uint32_t* slot;
    uint32_t saved;
    uint8_t res[0x40] = {};
    std::vector<std::string> text;
    std::vector<const char*> lines;
    FakeGeneralText() : slot(At<uint32_t>(sk::kGeneralText)), saved(*slot) {
        for (int i = 0; i < 1000; ++i) text.push_back("<" + std::to_string(i) + ":%s>");
        for (const std::string& l : text) lines.push_back(l.c_str());
        Put32(res + 0x20, uint32_t(uintptr_t(lines.data())));
        *slot = uint32_t(uintptr_t(res));
    }
    ~FakeGeneralText() { *slot = saved; }
};

std::string Show(const std::optional<int32_t>& v) { return v ? std::to_string(*v) : std::string("none"); }

// A game hero with some skills known in order, and sometimes the parts of a combination worn (equipped on our side).
HeroState SkillHero(std::mt19937& r, const HeroTables& t, const HeroWorld& w, bool parts = false) {
    HeroState h = GameHero(r, false);
    if (r() % 2) {
        std::memset(h.secSkill, 0, sizeof h.secSkill);
        std::memset(h.secSkillPosition, 0, sizeof h.secSkillPosition);
        h.secSkillCount = 0;
        for (int n = int(r() % 9); n > 0; --n) LearnSecondarySkill(h, int(r() % kSecondarySkillCount), int(1 + r() % 3));
    }
    if (parts ? r() % 4 != 0 : r() % 3 == 0) {
        for (HeroArtifact& a : h.bodyArtifacts) a = r() % 3 ? HeroArtifact{} : a;
        std::memset(h.blockedSlots, 0, sizeof h.blockedSlots);
        const CombinationArtifact& c = t.combinations[r() % kCombinationArtifactCount];
        for (int part = 0; part < kArtifactCount; ++part)
            if (((c.parts[part >> 5] >> (part & 31)) & 1) && r() % 8) EquipArtifact(h, HeroArtifact{part, -1}, -1, t, w);
    }
    return h;
}
}  // namespace

// setSS, takeSS, getNthSS, the artifact counts, the backpack rotations, getHighestSchool, the mobility and mana
// frames, the arena flags, getIdentifyLevel and isInIdentifyRange on random game heroes.
TEST(Diff_HeroSkills) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    const HeroTables t = s.Tables();
    std::mt19937 r(2024);
    int bad = 0, refused = 0, runs = 0;
    for (int it = 0; it < 60000; ++it) {
        HeroWorld w = RandomWorld(r);
        w.mines.clear();
        w.towns.clear();
        HeroState h = SkillHero(r, t, w);
        if (r() % 4 == 0) h.movement = int32_t(r() % 3200) - 100;
        if (r() % 4 == 0) h.spellPoints = int16_t(int(r() % 260) - 30);
        if (r() % 3 == 0) h.visionPower = int32_t(r() % 5) - (r() % 8 == 0 ? 2 : 0);
        if (r() % 10 == 0) {  // a hacked vision power: Visions' effect read unchecked past the record's four
            static const int32_t kHacked[] = {5, 7, 8, 21, 26, 60, 127, 200, -1, -5, -40};
            h.visionPower = kHacked[r() % std::size(kHacked)];
        }
        if (r() % 4 == 0) h.armyTypes[r() % 7] = 143;
        if (r() % 2) {  // a position on the map, the hero's 10-bit coordinates
            h.x = int16_t(r() % 256);
            h.y = int16_t(r() % 256);
            h.z = int16_t(r() % 2);
        }
        uint8_t* e = HeroAt(s.g, int(r() % kHeroCount));
        WriteHero(e, h);
        std::string what;
        bool same = true;
        const int op = it % 14;
        switch (op) {
        case 0: {
            const int skill = int(r() % kSecondarySkillCount), level = r() % 4 == 0 ? int(int8_t(r())) : int(r() % 5);
            ref::CallThis<void>(sk::kSetSS, static_cast<void*>(e), skill, level);
            SetSecondarySkill(h, skill, level);
            what = "setSS " + std::to_string(skill) + " " + std::to_string(level);
            break;
        }
        case 1: {
            const int skill = int(r() % kSecondarySkillCount), levels = r() % 4 == 0 ? int(int8_t(r())) : int(r() % 5);
            const int theirs = ref::CallThis<int>(sk::kTakeSS, static_cast<void*>(e), skill, levels);
            same = theirs == TakeSecondarySkill(h, skill, levels);
            what = "takeSS " + std::to_string(skill) + " " + std::to_string(levels);
            break;
        }
        case 2: {
            const int n = int(r() % 12) - 2;
            same = ref::CallThis<int>(sk::kNthSS, static_cast<void*>(e), n) == NthSecondarySkill(h, n);
            what = "getNthSS " + std::to_string(n);
            break;
        }
        case 3: {
            const bool wm = r() % 2;
            same = ref::CallThis<int>(sk::kEquipped, static_cast<void*>(e), int(wm)) == EquippedArtifactCount(h, wm) &&
                   ref::CallThis<int>(sk::kInBackpack, static_cast<void*>(e), int(wm)) == BackpackArtifactCount(h, wm) &&
                   ref::CallThis<int>(sk::kLastBackpack, static_cast<void*>(e)) == LastBackpackIndex(h);
            what = "artifact counts";
            break;
        }
        case 4:
            ref::CallThis<void>(sk::kRotateLeft, static_cast<void*>(e));
            RotateBackpackLeft(h);
            what = "rotateBackpackLeft";
            break;
        case 5:
            ref::CallThis<void>(sk::kRotateRight, static_cast<void*>(e));
            RotateBackpackRight(h);
            what = "rotateBackpackRight";
            break;
        case 6: {
            const uint32_t mask = uint32_t(r() % 16);
            const std::optional<uint32_t> ours = HighestSchool(h, mask);
            if (!ours) {
                ++refused;
                continue;
            }
            same = ref::CallThis<uint32_t>(sk::kHighestSchool, static_cast<void*>(e), mask) == *ours;
            what = "getHighestSchool " + std::to_string(mask);
            break;
        }
        case 7:
            same = ref::CallThis<int>(sk::kMobilityFrame, static_cast<void*>(e)) == MobilityFrame(h) &&
                   ref::CallThis<int>(sk::kManaFrame, static_cast<void*>(e)) == ManaFrame(h);
            what = "frames " + std::to_string(h.movement) + " " + std::to_string(h.spellPoints);
            break;
        case 8: {
            uint32_t cell = r() % 4 == 0 ? uint32_t(r()) : uint32_t(r() % 32);
            const uint8_t theirs = ref::CallThis<uint8_t>(sk::kVisitedArena, static_cast<void*>(e), static_cast<void*>(&cell));
            same = (theirs != 0) == VisitedArena(h, cell);
            ref::CallThis<void>(sk::kSetVisitedArena, static_cast<void*>(e), static_cast<void*>(&cell));
            SetVisitedArena(h, cell);
            what = "arena " + std::to_string(cell);
            break;
        }
        case 11: {
            same = ref::CallThis<int16_t>(sk::kPrimaryTotal, static_cast<void*>(e)) == PrimarySkillTotal(h);
            what = "getPrimarySkillTotal";
            break;
        }
        case 12: {
            h.owner = int8_t(r() % 8);
            WriteHero(e, h);
            int32_t res[7];
            uint8_t* pr = s.g + hs::kPlayers + 0x168 * size_t(h.owner) + 0x9c;
            for (int k = 0; k < 7; ++k) {
                res[k] = r() % 4 == 0 ? int32_t(r()) : int32_t(r() % 1000);
                Put32(pr + 4 * k, uint32_t(res[k]));
            }
            const int resource = int(r() % 9) - 1;
            const int32_t amount = r() % 4 == 0 ? int32_t(r()) : int32_t(r() % 2000) - 1000;
            uint32_t* current = At<uint32_t>(sk::kCurrentPlayer);
            const uint32_t saved = *current;
            *current = 0;
            ref::CallThis<void>(sk::kGiveResource, static_cast<void*>(e), resource, amount);
            *current = saved;
            GiveResource(res, resource, amount, h3::mod::Multiplayer());
            same = std::memcmp(pr, res, sizeof res) == 0;
            what = "giveResource " + std::to_string(resource) + " " + std::to_string(amount);
            break;
        }
        case 9:
            same = ref::CallThis<int>(sk::kIdentifyLevel, static_cast<void*>(e)) == IdentifyLevel(h);
            what = "getIdentifyLevel";
            break;
        default: {
            uint32_t point;
            if (r() % 4 == 0) {
                point = uint32_t(r());
            } else {
                const uint32_t x = uint32_t(uint16_t(h.x) + r() % 40 - 20) & 0x3ff, y = uint32_t(uint16_t(h.y) + r() % 40 - 20) & 0x3ff;
                const uint32_t z = r() % 4 ? uint32_t(h.z) & 0xf : uint32_t(r() % 16);
                point = x | (y << 16) | (z << 26);
            }
            const std::optional<bool> ours = InIdentifyRange(h, point, *t.spells);
            if (!ours) {
                ++refused;
                continue;
            }
            same = (ref::CallThis<uint8_t>(sk::kIdentifyRange, static_cast<void*>(e), static_cast<void*>(&point)) != 0) == *ours;
            what = "isInIdentifyRange " + std::to_string(point);
            break;
        }
        }
        ++runs;
        const std::string d = DiffHero(e, h);
        if ((!same || !d.empty()) && bad++ < 8) test::Fail(__FILE__, __LINE__, what + (same ? "" : ": result") + " " + d);
    }
    std::printf("  %d runs, %d refused\n", runs, refused);
    CHECK_EQ(bad, 0);
}

// hasCombinationArtifactComponents, assembleCombinationArtifact, disassembleCombinationArtifact and
// offerCombinationArtifactAssembly (the question answered either way) on heroes wearing parts of combinations, with
// the installed artifact tables and synthetic ones.
TEST(Diff_HeroCombinations) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    FakeGeneralText text;
    uint32_t* wmSlot = At<uint32_t>(sk::kWindowManager);
    const uint32_t wmSaved = *wmSlot;
    *wmSlot = uint32_t(uintptr_t(g_windowManager));
    EntryPatch dialog(sk::kNormalDialog, reinterpret_cast<const void*>(&ImageDialog));
    std::mt19937 r(77);
    int bad = 0, runs = 0, assembled = 0, asked = 0;
    int refused[4] = {};
    auto run = [&](const HeroTables& t, int count) {
        for (int it = 0; it < count; ++it) {
            HeroWorld w = RandomWorld(r);
            w.mines.clear();
            w.towns.clear();
            WorldBuffers wb;
            PutWorld(s.g, w, wb);
            HeroState h = SkillHero(r, t, w, true);
            for (HeroArtifact& a : h.bodyArtifacts)
                if (a.id != -1 && uint32_t(a.id) >= uint32_t(kArtifactCount) && r() % 16) a.id = -1;
            h.owner = int8_t(r() % 8);
            uint8_t* e = HeroAt(s.g, int(r() % kHeroCount));
            WriteHero(e, h);
            uint8_t* bits = s.g + hs::kPlayers + 0x168 * size_t(h.owner) + sk::kCombinationBits;
            uint32_t ourBits = r() % 2 ? 0 : uint32_t(r()) & 0xfff;
            Put32(bits, ourBits);
            int combo = int(r() % kCombinationArtifactCount);
            for (int k = 0; k < kCombinationArtifactCount && r() % 8; ++k) {  // mostly one whose parts are worn
                const int c = (combo + k) % kCombinationArtifactCount;
                const std::optional<bool> all = HasCombinationParts(h, c, t);
                if (all && *all) {
                    combo = c;
                    break;
                }
            }
            int slot = int(r() % kArtifactSlotCount);
            std::string what;
            bool same = true;
            HeroState ours = h;
            switch (it % 4) {
            case 0: {
                const std::optional<bool> v = HasCombinationParts(ours, combo, t);
                if (!v) {
                    ++refused[it % 4];
                    continue;
                }
                same = (ref::CallThis<uint8_t>(sk::kHasParts, static_cast<void*>(e), combo) != 0) == *v;
                what = "hasCombinationArtifactComponents " + std::to_string(combo);
                break;
            }
            case 1: {
                if (r() % 3 == 0) slot = -1;
                const std::optional<bool> v = AssembleCombination(ours, combo, slot, t, w);
                if (!v) {
                    ++refused[it % 4];
                    continue;
                }
                assembled += *v;
                same = (ref::CallThis<uint8_t>(sk::kAssemble, static_cast<void*>(e), combo, slot) != 0) == *v;
                what = "assembleCombinationArtifact " + std::to_string(combo) + " " + std::to_string(slot);
                break;
            }
            case 2: {
                if (r() % 2) {  // a combination put on first (both sides)
                    for (int k = 0; k < kArtifactSlotCount; ++k)
                        if (r() % 2) RemoveArtifact(ours, k, t);
                    EquipArtifact(ours, HeroArtifact{t.combinations[combo].id, -1}, -1, t, w);
                    WriteHero(e, ours);
                }
                for (int k = 0; k < kArtifactSlotCount && r() % 8; ++k) {  // a combination worn somewhere
                    const int32_t id = ours.bodyArtifacts[k].id;
                    if (uint32_t(id) < uint32_t(kArtifactCount) && (*t.artifacts)[size_t(id)].comboIndex != -1) slot = k;
                }
                if (!DisassembleCombination(ours, slot, t, w)) {
                    ++refused[it % 4];
                    continue;
                }
                ref::CallThis<void>(sk::kDisassemble, static_cast<void*>(e), slot);
                what = "disassembleCombinationArtifact " + std::to_string(slot);
                break;
            }
            default: {
                g_answer = r() % 2;
                std::vector<int32_t> ourAsked;
                const int v = OfferCombinationAssembly(
                    ours, slot, ourBits,
                    [&](int32_t art) {
                        ourAsked.push_back(art);
                        return g_answer;
                    },
                    t, w);
                if (v == kOfferNotReproduced) {
                    ++refused[it % 4];
                    continue;
                }
                g_asked.clear();
                ref::CallThis<void>(sk::kOffer, static_cast<void*>(e), slot);
                asked += int(ourAsked.size());
                same = g_asked == ourAsked && U32At(bits) == ourBits;
                what = "offerCombinationArtifactAssembly " + std::to_string(slot);
                break;
            }
            }
            ++runs;
            const std::string d = DiffHero(e, ours);
            if ((!same || !d.empty()) && bad++ < 8) test::Fail(__FILE__, __LINE__, what + (same ? "" : ": result") + " " + d);
        }
        ClearWorld(s.g);
    };
    run(s.Tables(), 20000);
    for (int round = 0; round < 6; ++round) {
        SyntheticArtifacts sa(r, s);
        TablePointer p1(hs::kArtifactsPtr, sa.arts.data()), p2(hs::kArtSlotsPtr, sa.slots.data()),
            p3(hs::kCombosPtr, sa.combos.data());
        run(sa.Tables(s.Tables()), 4000);
    }
    *wmSlot = wmSaved;
    std::printf("  %d runs, refused %d/%d/%d/%d, %d assembled, %d questions\n", runs, refused[0], refused[1], refused[2],
                refused[3], assembled, asked);
    CHECK_EQ(bad, 0);
}

namespace {
ScholarMessage g_imageMessage;
void __fastcall ImageExtendedDialog(const char* text, const uint8_t* icons, int, int, int) {
    g_imageMessage.shown = true;
    g_imageMessage.text = text ? text : "";
    const uint8_t* b = Ptr(icons + 4);
    const uint8_t* e = Ptr(icons + 8);
    for (const uint8_t* p = b; p && p < e; p += 8) g_imageMessage.icons.push_back({int32_t(U32At(p)), U32At(p + 4)});
}
}  // namespace

// exchangeSpells on pairs of heroes with Scholar, Wisdom, spellbooks and spells at random, the current player a local
// human or not (the message: its text with numbered genrltxt lines, and its icons).
TEST(Diff_HeroExchangeSpells) {
    HeroStand s;
    if (!s.ok) SKIP("no game data");
    const HeroTables t = s.Tables();
    FakeGeneralText text;
    EntryPatch dialog(sk::kExtendedDialog, reinterpret_cast<const void*>(&ImageExtendedDialog));
    uint8_t player[0x168] = {};
    uint32_t* current = At<uint32_t>(sk::kCurrentPlayer);
    const uint32_t savedCurrent = *current;
    *current = uint32_t(uintptr_t(player));
    std::mt19937 r(4242);
    // cov23: now and then (a stream of its own) the spells of one level share one name - a modded sptraits.txt - so
    // spell_level_order (GOG 0x4b0000) sees equal spells (0x4b0059) and the order of equal ones is the VC6 sort's.
    // Both sides: our copy of the table and the image's name pointers (akSpellTraits +0x10).
    std::mt19937 rn(0x4b0059);
    std::vector<h3::game::SpellInfo> spells = *t.spells;
    uint8_t* const imageSpells = reinterpret_cast<uint8_t*>(uintptr_t(U32At(reinterpret_cast<const uint8_t*>(uintptr_t(0x687f58)))));
    static const char kSharedName[] = "Shared";
    int sharedCases = 0;
    int bad = 0, runs = 0, messages = 0, refused = 0, taught = 0;
    for (int it = 0; it < 20000; ++it) {
        std::vector<std::pair<int, uint32_t>> renamed;  // the image's name pointers to put back
        if (rn() % 6 == 0 && ref::CurrentBuild() == ref::Build::Gog) {  // akSpellTraits' pointer: GOG 0x687f58
            const int32_t level = int32_t(1 + rn() % 5);
            for (int sp = 0; sp < 70; ++sp) {
                if (spells[size_t(sp)].level != level) continue;
                uint8_t* name = imageSpells + size_t(sp) * 0x88 + 0x10;
                renamed.emplace_back(sp, U32At(name));
                Put32(name, uint32_t(uintptr_t(kSharedName)));
                spells[size_t(sp)].name = kSharedName;
            }
            ++sharedCases;
        }
        HeroState h[2];
        for (HeroState& x : h) {
            x = GameHero(r, false);
            std::memset(x.name, 0, sizeof x.name);
            const std::string n = RandomText(r, 12);
            std::memcpy(x.name, n.data(), n.size());
            x.secSkill[18] = int8_t(r() % 5 == 0 ? 0 : r() % 4);
            x.secSkill[7] = int8_t(r() % 6 == 0 ? int(int8_t(r())) : int(r() % 4));
            if (r() % 4) x.bodyArtifacts[17] = HeroArtifact{0, -1};
            for (uint8_t& sp : x.learnedSpells) sp = uint8_t(r() % 3 == 0);
        }
        player[0xe2] = uint8_t(r() % 3 != 0);
        player[0xe1] = uint8_t(r() % 3 != 0);
        const bool localHuman = player[0xe2] && player[0xe1];
        const int i = int(r() % kHeroCount), j = (i + 1 + int(r() % (kHeroCount - 1))) % kHeroCount;
        uint8_t* e0 = HeroAt(s.g, i);
        uint8_t* e1 = HeroAt(s.g, j);
        WriteHero(e0, h[0]);
        WriteHero(e1, h[1]);
        const std::optional<ScholarMessage> ours = ExchangeSpells(h[0], h[1], localHuman, spells, text.text, t);
        const auto putBack = [&] {
            for (const auto& [sp, ptr] : renamed) {
                Put32(imageSpells + size_t(sp) * 0x88 + 0x10, ptr);
                spells[size_t(sp)].name = (*t.spells)[size_t(sp)].name;
            }
        };
        if (!ours) {
            putBack();
            ++refused;
            continue;
        }
        g_imageMessage = ScholarMessage{};
        ref::CallFast<void>(sk::kExchangeSpells, static_cast<void*>(e0), static_cast<void*>(e1));
        putBack();
        ++runs;
        messages += ours->shown;
        taught += int(ours->icons.size());
        const std::string d = DiffHero(e0, h[0]) + DiffHero(e1, h[1]);
        const bool same = g_imageMessage.shown == ours->shown && g_imageMessage.text == ours->text &&
                          g_imageMessage.icons == ours->icons;
        if ((!same || !d.empty()) && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "exchangeSpells " + std::to_string(it) + (same ? "" : ": message [" + g_imageMessage.text + "] / [" + ours->text + "]") + " " + d);
    }
    *current = savedCurrent;
    std::printf("  %d runs, %d refused, %d messages, %d icons, %d with a level's spells under one name\n", runs, refused,
                messages, taught, sharedCases);
    CHECK_EQ(bad, 0);
}
