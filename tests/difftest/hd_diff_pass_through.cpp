// Hooks of HD+, wzx_HW and HD.Af on functions that other modules hook too: the option's test there runs the other
// module's handler, so it says nothing of these. Each acts only while its module's own state is set (the HeroesWorld
// rules, chosen in HD's lobby; the simultaneous turns and the clock of a network game). Here the running modules'
// handlers are called with that state as every process starts with it: the original gets the same call, once, and
// its answer comes back. What they do with the state set is not ported (hd_test_rules.csv: later).
#include "difftest/hd_town_stand.h"

#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>

#include "h3/res/lod.h"

namespace {

constexpr uint32_t kHwBase = 0x10000000, kHdBase = 0x01000000;  // the addresses below: the DLLs' own bases
constexpr uint32_t kMarker = 0x5a17e55;

struct Handler {
    uint32_t site;      // ENG, the hooked function
    const char* owner;  // the module as the patcher names it
    uint32_t at;        // the handler
    int words;          // of the original's: this and the stack arguments; 0: a LoHook
    const char* what;
};
const Handler kHandlers[] = {
    {0x4a2470, "HD+", 0x01084df0, 5, "doEventHero"},
    {0x49d410, "HD+", 0x01085a50, 1, "playRecordedEvents"},
    {0x550d40, "HD+", 0x010808a0, 2, "recruitUnit::main (simultaneous turns)"},
    {0x550d40, "HD+", 0x010758a0, 2, "recruitUnit::main (the turn's end)"},
    {0x401510, "HD.Af", 0x01002100, 1, "TAdventureMapWindow"},
    {0x401510, "wzx_HW", 0x10003240, 1, "TAdventureMapWindow"},
    {0x41d4e0, "wzx_HW", 0x100021b0, 2, "townGate"},
    {0x4ac790, "wzx_HW", 0x100248e0, 2, "doWhirlpool"},
    {0x54b5f0, "wzx_HW", 0x10029950, 1, "selectPrisonHero"},
    {0x5502a0, "wzx_HW", 0x10004240, 2, "recruitUnit::open"},
    {0x550d40, "wzx_HW", 0x10004490, 2, "recruitUnit::main"},
    {0x56a6d0, "wzx_HW", 0x10004fb0, 8, "enterLith (both ways)"},
    {0x56a6d0, "wzx_HW", 0x10024160, 8, "enterLith (mirror template)"},
    {0x54c4db, "wzx_HW", 0x10026770, 0, "generateToFile (mirror template)"},
    {0x54c4db, "wzx_HW", 0x10029c90, 0, "generateToFile (heroes)"},
    {0x586634, "wzx_HW", 0x10026710, 0, "generateRandomMap (mirror template)"},
    {0x586634, "wzx_HW", 0x10029c30, 0, "generateRandomMap (heroes)"},
};

// The state the handlers ask, with the value a game without the HeroesWorld rules and without a network has.
struct State {
    uint32_t at, size, value;
};
const State kStates[] = {
    {0x10048fc0, 1, 0}, {0x10048fc1, 1, 0}, {0x10048fc3, 1, 0},           {0x10048fc4, 4, 0}, {0x100477d6, 1, 0},
    {0x020bb18c, 4, 0}, {0x020bb194, 4, 0}, {0x01114618, 4, 0xffffffffu}, {0x01116b48, 4, 0}, {0x01116b54, 4, 0},
    {0x01118350, 4, 0},
};

uint8_t* Place(uint32_t at) {
    const bool hw = at >= kHwBase;
    HMODULE m = GetModuleHandleA(hw ? "HW_SOD.dll" : "HD_SOD.dll");
    return m ? reinterpret_cast<uint8_t*>(m) + (at - (hw ? kHwBase : kHdBase)) : nullptr;
}

// handler(words...), stdcall.
uint32_t CallStd(const uint8_t* handler, const uint32_t* words, int n) {
    uint32_t result = 0;
    __asm {
        push esi
        mov ecx, n
        mov esi, words
        mov eax, handler
    next:
        dec ecx
        js done
        push dword ptr [esi + ecx * 4]
        jmp next
    done:
        call eax
        mov result, eax
        pop esi
    }
    return result;
}

}  // namespace

TEST(HdStand_OtherModulesPassThrough) {
    if (!HdSod() || !GetModuleHandleA("HW_SOD.dll")) SKIP("HD+ is off in this copy of the game");
    for (const State& s : kStates) {
        uint32_t value = 0;
        std::memcpy(&value, Place(s.at), s.size);
        if (value != s.value) test::Fail(__FILE__, __LINE__, "state " + std::to_string(s.at) + " is " + std::to_string(value));
    }
    constexpr uint32_t kGetCell = 0x412b30, kLocalPlayer = 0x4ce670, kCurrentPlayer = 0x69ccfc, kGamePtr = 0x699538;
    constexpr uint32_t kArtifacts = 0x660b68, kGrailDescription = 0x20 * 0x82 + 0x10, kHwDescription = 0x100475f0;
    constexpr uint16_t kMonolithIn = 0x2b;
    constexpr size_t kCellType = 0x1e;
    std::vector<uint8_t> game(0x4e7d0), cell(0x40), object(0x1000), artifacts(0x20 * 0x90);
    std::memcpy(&cell[kCellType], &kMonolithIn, sizeof kMonolithIn);
    // The description the module keeps is the game's own one, read when the module starts. On the stand the game's table is
    // still empty then (kept: none); an earlier test may have filled it since.
    const uint32_t kept = *reinterpret_cast<uint32_t*>(Place(kHwDescription));
    const uint32_t own = At<uint32_t>(kArtifacts) ? At<uint32_t>(At<uint32_t>(kArtifacts) + kGrailDescription) : 0;
    CHECK(kept == 0 || kept == own);
    const uint32_t before[] = {At<uint32_t>(kGamePtr), At<uint32_t>(kCurrentPlayer), At<uint32_t>(kArtifacts)};
    At<uint32_t>(kGamePtr) = U(game.data()), At<uint32_t>(kCurrentPlayer) = U(object.data()), At<uint32_t>(kArtifacts) = U(artifacts.data());

    std::mt19937 r(0x5e);
    int calls = 0;
    std::set<std::string> modules;
    {
        calltrap::Traps traps;
        traps.Add(kGetCell, 1, Conv::Callee, [&](const Call&) { return U(cell.data()); });
        traps.Add(kLocalPlayer, 0, Conv::Callee, [&](const Call&) { return U(object.data()); });
        for (const Handler& h : kHandlers) {
            const std::vector<std::string> owners = hd::ChainOwners(h.site);
            if (std::find(owners.begin(), owners.end(), h.owner) == owners.end())
                test::Fail(__FILE__, __LINE__, std::string(h.what) + ": " + h.owner + " has no hook there");
            uint8_t* const handler = Place(h.at);
            std::function<uint32_t(const Call&)> called;
            FakeHook hook(traps, traps.Thunk(std::max(h.words - 1, 0), Conv::Callee, [&](const Call& c) { return called(c); }));
            for (int k = 0; k < 200; ++k) {
                std::string d;
                std::array<uint32_t, 0x40> record;  // what the arguments point to: a message, a cell, a point
                for (uint32_t& v : record) v = r() % 4 ? uint32_t(r() % 0x210) : uint32_t(r());
                if (r() % 2) record[0] = 0x200, record[1] = 0xe, record[2] = 0x7802;  // the click wzx_HW's rules ask
                record[0x20] = 0;
                std::fill(object.begin(), object.end(), uint8_t(r() % 3));
                const auto recordBefore = record;
                const auto objectBefore = object;
                if (h.words == 0) {  // a LoHook: 1 (the original code goes on), the registers as they were
                    std::array<uint32_t, 9> registers;
                    for (uint32_t& v : registers) v = U(record.data());
                    const auto registersBefore = registers;
                    const uint32_t words[] = {U(record.data()), U(registers.data())};
                    if (CallStd(handler, words, 2) != 1) d += " does not go on";
                    if (registers != registersBefore) d += " registers";
                } else {
                    std::vector<uint32_t> words(size_t(h.words) + 1);
                    for (size_t i = 2; i < words.size(); ++i) words[i] = U(record.data());
                    words[1] = U(object.data());
                    int times = 0;
                    called = [&](const Call& c) {
                        ++times;
                        if (c.ecx != words[1]) d += " this";
                        for (int i = 0; i < h.words - 1; ++i)
                            if (c.A(i) != words[size_t(i) + 2]) d += " argument " + std::to_string(i);
                        // (a constructor answers its object, and that is what the module hands on)
                        return h.site == 0x401510 ? c.ecx : kMarker;
                    };
                    words[0] = U(&hook);
                    const uint32_t got = CallStd(handler, words.data(), int(words.size()));
                    if (times != 1) d += " the original ran " + std::to_string(times) + " times";
                    if (got != (h.site == 0x401510 ? words[1] : kMarker)) d += " answer";
                }
                if (record != recordBefore) d += " arguments written";
                if (object != objectBefore) d += " object written";
                uint32_t described = 0;
                std::memcpy(&described, &artifacts[kGrailDescription], 4);
                if (described != (h.at == 0x10003240 ? kept : 0)) d += " artifact text";
                std::fill(artifacts.begin(), artifacts.end(), uint8_t(0));
                ++calls, modules.insert(h.owner);
                if (!d.empty()) {
                    test::Fail(__FILE__, __LINE__, std::string(h.owner) + " " + h.what + ":" + d);
                    break;
                }
            }
        }
        // The other way: with the HeroesWorld rules on a creature of the list is refused with a message instead of the
        // click (so the test can tell the two apart).
        constexpr uint32_t kNormalDialog = 0x4f6c00, kMouseManager = 0x6992d0, kTexts = 0x100477d0, kRules = 0x10048fc0;
        constexpr size_t kCreature = 0x50, kCount = 0x90;
        constexpr uint32_t kListed = 0x3f;  // the first the handler compares
        int refused = 0, passed = 0;
        traps.Add(kNormalDialog, 10, Conv::Callee, [&](const Call&) { return ++refused, 0u; });
        FakeHook hook(traps, traps.Thunk(1, Conv::Callee, [&](const Call&) { return ++passed, kMarker; }));
        std::array<uint32_t, 0x40> texts{}, mouse{}, click{};
        click[0] = 0x200, click[1] = 0xe, click[2] = 0x7802;
        std::fill(object.begin(), object.end(), uint8_t(0));
        std::memcpy(&object[kCreature], &kListed, 4), std::memcpy(&object[kCount], &kListed, 4);
        uint32_t& theirTexts = *reinterpret_cast<uint32_t*>(Place(kTexts));
        const uint32_t textsBefore = theirTexts, mouseBefore = At<uint32_t>(kMouseManager);
        theirTexts = U(texts.data()), At<uint32_t>(kMouseManager) = U(mouse.data());
        const uint32_t words[] = {U(&hook), U(object.data()), U(click.data())};
        *Place(kRules) = 1;
        CallStd(Place(0x10004490), words, 3);
        *Place(kRules) = 0;
        theirTexts = textsBefore, At<uint32_t>(kMouseManager) = mouseBefore;
        CHECK_EQ(refused, 1);
        CHECK_EQ(passed, 0);
    }
    At<uint32_t>(kGamePtr) = before[0], At<uint32_t>(kCurrentPlayer) = before[1], At<uint32_t>(kArtifacts) = before[2];
    std::printf("HdStand_OtherModulesPassThrough: %d calls of %d handlers of %d modules\n", calls, int(std::size(kHandlers)), int(modules.size()));
}

// HD+'s LoHook in GetSprite (0x55ca26, HD_SOD 0x01096920): the tiles of the unseen map (tshrc.def) come from a copy in
// HD's own folder instead of the archive, so that a changed archive shows nothing. The copy is the game's own file.
TEST(HdStand_ShroudTilesCopy) {
    const std::filesystem::path copy = hd::HdDir() + "/_HD3_Data/Common/H3ac1.asi";
    const std::string archive = test::OriginalDir() + "/Data/H3sprite.lod";
    if (!std::filesystem::exists(copy) || !std::filesystem::exists(archive)) SKIP("no HD folder or no game data");
    std::ifstream f(copy, std::ios::binary);
    const std::vector<uint8_t> hd{std::istreambuf_iterator<char>(f), {}};
    h3::res::LodArchive lod;
    CHECK(lod.Open(archive));
    const int index = lod.FindIndex("tshrc.def");
    CHECK(index >= 0);
    std::vector<uint8_t> own;
    if (index < 0 || !lod.Read(index, own)) return test::Fail(__FILE__, __LINE__, "tshrc.def is not read");
    CHECK(!own.empty() && own == hd);
}
