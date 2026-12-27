#pragma once
// HD+'s marks of the visited universities (HD_SOD.dll: an array at +0x10bb0ec, its length at +0x10bb0f0) and its
// handlers of game::load and game::save run on their own (0x0108bbc0, 0x0108c4b0), the game's functions left out.
#include <windows.h>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

#include "difftest/call_trap.h"
#include "h3/mod/options.h"

namespace hdmarks {

inline uint8_t* Hd() { return reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll")); }

inline std::vector<uint8_t> Marks() {
    uint32_t v[2];
    std::memcpy(v, Hd() + 0x10bb0ec, sizeof v);
    const uint8_t* at = reinterpret_cast<const uint8_t*>(uintptr_t(v[0]));
    return at && int32_t(v[1]) > 0 ? std::vector<uint8_t>(at, at + v[1]) : std::vector<uint8_t>();
}

// The file's interface as the handlers use it: read (+4) and write (+8), thiscall (buffer, size).
struct File {
    void** vtable = nullptr;
    std::vector<uint8_t> data;
    size_t at = 0;
};

// One handler (stdcall (hook, game, file)) over `f`.
inline void Run(uint32_t rva, File& f) {
    calltrap::Traps traps;
    using calltrap::Call;
    using calltrap::Conv;
    void* nothing = traps.Thunk(1, Conv::Callee, [](const Call&) { return 0u; });
    void* slots[16] = {};
    slots[0x2c / 4] = traps.Thunk(1, Conv::Callee, [nothing](const Call&) { return uint32_t(uintptr_t(nothing)); });
    void** hook = slots;
    void* file[4] = {};
    file[1] = traps.Thunk(2, Conv::Callee, [&f](const Call& c) {
        const size_t n = std::min(size_t(c.A(1)), f.data.size() - f.at);
        std::memcpy(reinterpret_cast<void*>(uintptr_t(c.A(0))), f.data.data() + f.at, n);
        f.at += n;
        return uint32_t(n);
    });
    file[2] = traps.Thunk(2, Conv::Callee, [&f](const Call& c) {
        const uint8_t* from = reinterpret_cast<const uint8_t*>(uintptr_t(c.A(0)));
        f.data.insert(f.data.end(), from, from + c.A(1));
        return c.A(1);
    });
    f.vtable = file;
    reinterpret_cast<void(__stdcall*)(void*, void*, void*)>(Hd() + rva)(&hook, nullptr, &f);
}
inline size_t Load(const std::vector<uint8_t>& tail) {  // the bytes read
    File f;
    f.data = tail;
    Run(0x8bbc0, f);
    return f.at;
}
inline std::vector<uint8_t> Save() {
    File f;
    Run(0x8c4b0, f);
    return std::move(f.data);
}

inline void Set(const std::vector<uint8_t>& marks) {
    std::vector<uint8_t> tail = {'H', 'D', '3', 0, 0, 0, 0x50, 0, 0, 0, 0, 0, 0, 0};
    const uint32_t n = uint32_t(marks.size());
    const uint8_t* p = reinterpret_cast<const uint8_t*>(&n);
    tail.insert(tail.end(), p, p + sizeof n);
    tail.insert(tail.end(), marks.begin(), marks.end());
    Load(tail);
}

// For the whole diff tests in a run with HD+.MapRules: the marks given to HD, and "" when they are ours (either array may
// keep zeros behind its marks).
inline bool InForce() { return h3::mod::HdMapRules() && Hd(); }
inline void Give(const std::vector<uint8_t>& marks) {
    if (InForce() && Marks() != marks) Set(marks);
}
inline std::string Compare(std::vector<uint8_t> ours) {
    if (!InForce()) return {};
    std::vector<uint8_t> theirs = Marks();
    const size_t n = std::max(ours.size(), theirs.size());
    ours.resize(n);
    theirs.resize(n);
    for (size_t i = 0; i < n; ++i)
        if (ours[i] != theirs[i])
            return "HD+'s mark of university " + std::to_string(i) + ": " + std::to_string(theirs[i]) + "/" + std::to_string(ours[i]);
    return {};
}

}  // namespace hdmarks
