#pragma once
// gameUnsaved GOG 0x4f4310 (kb.cpp): appWndProc's WM_CLOSE asks "quit?" (genrltxt GENERAL_TEXT_QUIT) only while a game
// screen runs. The original reads g_advManager (0x699268), g_combatManager (0x6993d0) and g_townManager (0x6994fc) and
// compares each manager's m_status (baseManager +0x34) with STATUS_ACTIVE (1); a suspended adventure manager (2, under
// a battle or a town screen) does not count by itself. Here each manager is its status, or null when the manager does
// not exist.
#include <cstdint>

namespace h3::game {

constexpr int32_t kManagerStatusActive = 1;  // baseManager::STATUS_ACTIVE

// gameUnsaved GOG 0x4f4310: 1 when one of the three managers exists and is active (in that order), else 0.
inline int32_t GameUnsaved(const int32_t* advStatus, const int32_t* combatStatus, const int32_t* townStatus) {
    if (advStatus && *advStatus == kManagerStatusActive) return 1;
    if (combatStatus && *combatStatus == kManagerStatusActive) return 1;
    if (townStatus && *townStatus == kManagerStatusActive) return 1;
    return 0;
}

}  // namespace h3::game
