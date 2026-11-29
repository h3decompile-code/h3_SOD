// Generated: forces complete debug types for H3API classes that force_types.cpp only references by pointer
// (their PDB records were forward declarations, length 1 in Ghidra). A union member needs the full definition;
// abstract classes cannot be members, for them a member access + sizeof through a pointer is used instead.
// Probe only: opens protected/private members for the member-access trick (does not change layouts).
#define _ALLOW_KEYWORD_MACROS
#define protected public
#define private public
#include "../../../tools/h3api-src/single_header/H3API.hpp"
size_t g_use_0(h3::H3AdventureMgrDlg* p) { return sizeof(*p) + (size_t)&p->zOrder; }
union Complete1 { Complete1() {} ~Complete1() {} h3::H3CmpBonusBuilding v; };
Complete1* g_complete_1 = nullptr; size_t g_size_1 = sizeof(Complete1);
union Complete2 { Complete2() {} ~Complete2() {} h3::H3CmpBonusPrimarySkill v; };
Complete2* g_complete_2 = nullptr; size_t g_size_2 = sizeof(Complete2);
union Complete3 { Complete3() {} ~Complete3() {} h3::H3CmpBonusSpellScroll v; };
Complete3* g_complete_3 = nullptr; size_t g_size_3 = sizeof(Complete3);
union Complete4 { Complete4() {} ~Complete4() {} h3::H3CmpHeader v; };
Complete4* g_complete_4 = nullptr; size_t g_size_4 = sizeof(Complete4);
union Complete5 { Complete5() {} ~Complete5() {} h3::H3CmpPrologue v; };
Complete5* g_complete_5 = nullptr; size_t g_size_5 = sizeof(Complete5);
union Complete6 { Complete6() {} ~Complete6() {} h3::H3CmpScenarioHeader v; };
Complete6* g_complete_6 = nullptr; size_t g_size_6 = sizeof(Complete6);
size_t g_use_7(h3::H3CreatureInfoDlg* p) { return sizeof(*p) + (size_t)&p->zOrder; }
union Complete8 { Complete8() {} ~Complete8() {} h3::H3GZStream v; };
Complete8* g_complete_8 = nullptr; size_t g_size_8 = sizeof(Complete8);
size_t g_use_9(h3::H3OracleDlg* p) { return sizeof(*p) + (size_t)&p->zOrder; }
size_t g_use_10(h3::H3ResourceBarPanel* p) { return sizeof(*p) + (size_t)&p->x; }
union Complete11 { Complete11() {} ~Complete11() {} h3::H3RmgLocalMap v; };
Complete11* g_complete_11 = nullptr; size_t g_size_11 = sizeof(Complete11);
union Complete12 { Complete12() {} ~Complete12() {} h3::H3RmgObjectMonster v; };
Complete12* g_complete_12 = nullptr; size_t g_size_12 = sizeof(Complete12);
union Complete13 { Complete13() {} ~Complete13() {} h3::H3SimulatedHero v; };
Complete13* g_complete_13 = nullptr; size_t g_size_13 = sizeof(Complete13);
union Complete14 { Complete14() {} ~Complete14() {} h3::H3SpellCastInfo v; };
Complete14* g_complete_14 = nullptr; size_t g_size_14 = sizeof(Complete14);
union Complete15 { Complete15() {} ~Complete15() {} h3::H3SpellData v; };
Complete15* g_complete_15 = nullptr; size_t g_size_15 = sizeof(Complete15);
union Complete16 { Complete16() {} ~Complete16() {} h3::H3TownsBitfield v; };
Complete16* g_complete_16 = nullptr; size_t g_size_16 = sizeof(Complete16);
union Complete17 { Complete17() {} ~Complete17() {} h3::H3Vector<h3::H3CmpScenarioHeader*> v; };
Complete17* g_complete_17 = nullptr; size_t g_size_17 = sizeof(Complete17);
