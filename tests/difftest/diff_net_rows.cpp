// The net/debug tier's last small test rows (re/notes/crash_proof.md, part 2): the network session helpers our port
// keeps in h3/net/dplay.h run on the image's code over the same object layout and must give the same results and
// the same object afterwards - CAutoArray::put past the end (GOG 0x499fe0), CAutoArray::add's growth over an existing
// array (GOG 0x558410: the copy and the old array's delete), CDPlaySession::isJoinDisabled's flags (GOG 0x5112c0) -
// and game::getTown(-1)'s NULL (GOG 0x42ba30; its callers' faults are the crash probes). GOG only.

#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/ui/menu/lobby_net.h"
#include "h3/net/dplay.h"
#include "test.h"

namespace {

constexpr uint32_t kPut = 0x499fe0;            // thiscall CAutoArray<CDPlayAddressElement>::put(i, T*) -> u8
constexpr uint32_t kAdd = 0x558410;            // thiscall CAutoArray<CDPlayPlayer>::add(T*) -> u8 (put: vtable +0x0c)
constexpr uint32_t kIsJoinDisabled = 0x5112c0; // thiscall CDPlaySession::isJoinDisabled() -> u8
constexpr uint32_t kGetTown = 0x42ba30;        // thiscall game::getTown(int) -> town*

// The image's CAutoArray layout: vtable, step, array, allocSize, size.
struct ImageArray {
    const uint32_t* vtable;
    uint32_t step;
    void** array;
    uint32_t allocSize, size;
};

}  // namespace

TEST(Diff_NetRows_AutoArraySession) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    // A vtable whose put slot (+0x0c) is the image's put (the same code for every pointer element type).
    static const uint32_t vtable[8] = {0, 0, 0, kPut, 0, 0, 0, 0};
    std::mt19937 r(4242);
    int puts = 0, adds = 0, grown = 0, joins = 0, bad = 0;
    int tokens[64] = {};
    for (int it = 0; it < 200 && bad < 5; ++it) {
        // put at an index past the end (or inside): the same result, the same array.
        {
            const uint32_t size = r() % 5;
            std::vector<void*> image(8, nullptr), ours(8, nullptr);
            ImageArray ia{vtable, 25, image.data(), 8, size};
            h3::net::AutoArray<int> oa;
            oa.array_ = reinterpret_cast<int**>(ours.data());
            oa.allocSize_ = 8;
            oa.size_ = size;
            const uint32_t at = r() % 8;
            int* e = &tokens[r() % 64];
            const uint8_t theirs = ref::CallThis<uint8_t>(kPut, static_cast<void*>(&ia), at, static_cast<void*>(e));
            const uint8_t mine = oa.Put(at, e);
            if (theirs != mine || image != ours) {
                ++bad;
                test::Fail(__FILE__, __LINE__, "put " + std::to_string(at) + " of " + std::to_string(size));
            }
            oa.array_ = nullptr;  // the vectors own the storage
            oa.size_ = oa.allocSize_ = 0;
            ++puts;
        }
        // add: a few adds with a small step from an empty array, so that the array grows over existing entries
        // (the image's operator new / delete[] on its side, ours on ours).
        {
            const uint32_t step = 1 + r() % 3;
            ImageArray ia{vtable, step, nullptr, 0, 0};
            h3::net::AutoArray<int> oa;
            oa.step_ = step;
            const int n = 1 + int(r() % 7);
            for (int k = 0; k < n && bad < 5; ++k) {
                int* e = &tokens[r() % 64];
                const uint32_t before = ia.allocSize;
                const uint8_t theirs = ref::CallThis<uint8_t>(kAdd, static_cast<void*>(&ia), static_cast<void*>(e));
                const uint8_t mine = oa.Add(e);
                grown += ia.allocSize != before && before != 0;
                bool same = theirs == mine && ia.size == oa.size_ && ia.allocSize == oa.allocSize_ && ia.step == oa.step_;
                for (uint32_t i = 0; same && i < ia.size; ++i) same = ia.array[i] == static_cast<void*>(oa.array_[i]);
                if (!same) {
                    ++bad;
                    test::Fail(__FILE__, __LINE__, "add " + std::to_string(k) + " step " + std::to_string(step));
                }
                ++adds;
            }
            // The image's array back to its heap (its delete[] is the CRT free at the address add calls).
            if (ia.array) ref::CallCdecl<void>(0x60ab30, static_cast<void*>(ia.array));
            oa.size_ = 0;  // the entries are not owned
        }
        // isJoinDisabled over the flags and the counts.
        {
            std::vector<uint8_t> image(0x10c, 0);
            uint32_t flags = 0;
            for (uint32_t bit : {0x1u, 0x20u, 0x400u, 0x2u, 0x40u})
                if (r() % 3 == 0) flags |= bit;
            const uint32_t maxPlayers = r() % 9, count = r() % 2 ? maxPlayers : r() % 9;
            std::memcpy(image.data(), &flags, 4);
            std::memcpy(image.data() + 0x24, &maxPlayers, 4);
            std::memcpy(image.data() + 0x28, &count, 4);
            h3::net::DpSessionDesc2 desc{};
            desc.size = sizeof desc;
            desc.flags = flags;
            desc.maxPlayers = maxPlayers;
            desc.currentPlayers = count;
            char empty[1] = {0};
            desc.sessionName = empty;
            const h3::net::DPlaySession ours(&desc);
            const uint8_t theirs = ref::CallThis<uint8_t>(kIsJoinDisabled, static_cast<void*>(image.data()));
            if (theirs != ours.IsJoinDisabled()) {
                ++bad;
                test::Fail(__FILE__, __LINE__, "isJoinDisabled flags " + std::to_string(flags));
            }
            ++joins;
        }
    }
    // game::getTown(-1) gives NULL without reading the game (any object will do).
    std::vector<uint8_t> game(0x30000, 0);
    CHECK(ref::CallThis<void*>(kGetTown, static_cast<void*>(game.data()), -1) == nullptr);
    std::printf("  put %d, add %d (%d grown over an array), isJoinDisabled %d\n", puts, adds, grown, joins);
    CHECK(grown > 0);
    CHECK_EQ(bad, 0);
}

// CChatSlider::setResolution (GOG 0x57c9d0) and setState (GOG 0x57ca00) against h3::ui::menu::ChatSlider over random
// states, counts and requests: the arms the lobby's one page of chat never takes (fewer states than the current one,
// a request past the last state, a negative one). The image's fields: +0x38 old state, +0x3c current, +0x40 knob
// position, +0x44 knob range, +0x48 number of states.
TEST(Diff_NetRows_ChatSlider) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    uistand::Session session;
    uistand::Stand& st = session.st;
    if (!st.Ok()) SKIP("GOG with game data only");
    h3::ui::menu::ChatSlider ours(st.ui, 733, 133, 16, 126, 336, 0, nullptr, h3::ui::Slider::kBlue, 0, false);
    std::mt19937 r(5151);
    int bad = 0, cases = 0, shrunk = 0, clamped = 0;
    for (int it = 0; it < 2000 && bad < 5; ++it) {
        int32_t image[0x20] = {};
        const int states = int(r() % 12) - 2, current = int(r() % 14) - 1, range = int(r() % 200);
        image[0x38 / 4] = image[0x3c / 4] = current;
        image[0x44 / 4] = range;
        image[0x48 / 4] = states;
        ours.oldState = ours.currentState = current;
        ours.knobRange = range;
        ours.numStates = states;
        ours.knobPos = image[0x40 / 4] = int(r() % 100);
        const bool resolution = r() % 2;
        const int arg = int(r() % 16) - 3;
        if (resolution) {
            ref::CallThis<void>(0x57c9d0, static_cast<void*>(image), arg);
            ours.SetResolution(arg);
            shrunk += (arg > 0 ? arg : 1) < current;
        } else {
            ref::CallThis<void>(0x57ca00, static_cast<void*>(image), arg);
            ours.SetState(arg);
            clamped += arg >= states;
        }
        ++cases;
        if (image[0x38 / 4] != ours.oldState || image[0x3c / 4] != ours.currentState ||
            image[0x40 / 4] != ours.knobPos || image[0x48 / 4] != ours.numStates) {
            ++bad;
            test::Fail(__FILE__, __LINE__, std::string(resolution ? "setResolution " : "setState ") + std::to_string(arg));
        }
    }
    std::printf("  chat slider: %d cases (%d with fewer states than the current one, %d past the last state)\n", cases,
                shrunk, clamped);
    CHECK(shrunk > 0 && clamped > 0);
    CHECK_EQ(bad, 0);
}
