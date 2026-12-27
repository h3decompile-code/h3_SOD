#pragma once
// HD+'s pointer to the record of the player shown at this computer (HD_SOD.dll +0x118a04), as its LoHooks (0x01098840 at
// 0x4bd8c4, 0x4c0393, 0x4c73f5, 0x588a3b) keep it after each change of g_curWatchPlayer. A test that writes
// g_curWatchPlayer itself calls this after it; nothing without the HD stand's module.
#include <windows.h>

#include <cstdint>

namespace hdopt {
inline void HdPlusWatch() {
    constexpr uint32_t kPointer = 0x118a04, kGame = 0x699538, kWatch = 0x6977dc, kPlayers = 0x20ad0, kPlayerSize = 0x168;
    uint8_t* m = reinterpret_cast<uint8_t*>(GetModuleHandleA("HD_SOD.dll"));
    if (!m) return;
    const auto word = [](uint32_t at) { return *reinterpret_cast<const uint32_t*>(uintptr_t(at)); };
    *reinterpret_cast<uint32_t*>(m + kPointer) = word(kGame) + kPlayers + word(kWatch) * kPlayerSize;
}
}  // namespace hdopt
