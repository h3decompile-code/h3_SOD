#pragma once
// The image's allocator (GOG only): malloc / operator new, calloc, realloc and free entered through trampolines.
//  - Stand blocks: a block a stand takes from the image's heap for its stand-in objects (combat_stand::ImageNew) is
//    tracked; when the image frees it itself it is forgotten, the rest is freed after the test (FreeTracked). Before,
//    every hidden-battle case left its combat manager, heroes, armies' vectors and searchArray stand-ins in the image's
//    heap, and the one-process full run ran out of address space.
//  - H3_LEAK_TRACE: the blocks each test allocated and left alive, summed by the image's call site (Report).

#include <cstdint>

namespace leaktrace {

void Install(bool traceAll);    // the trampolines; traceAll: every block (H3_LEAK_TRACE), else the stand blocks only
void Track(void* p);            // a stand block (freed after the test unless the image frees it first)
// A stand object of the image's heap with its destructor (thiscall, GOG address): destroyed under a fault guard
// and freed after the test, before the plain blocks (its destructor may free some of them).
void TrackObject(void* p, uint32_t gogDtor);
constexpr uint32_t kGameDtor = 0x4ce5b0;  // game::~game
void FreeTracked();             // after a test: the stand blocks still alive given back
void Report(const char* test);  // H3_LEAK_TRACE: what the test left, by call site

// Runs the image's destructor (thiscall, GOG address) over an object a stand built in its own memory, under a fault
// guard (a state a faulted case left may not destroy cleanly: then it stays as it is). On scope exit with OnExit.
void DestroyImageObject(uint32_t gogDtor, void* obj);
struct OnExit {
    uint32_t dtor;
    void* obj;
    ~OnExit() { DestroyImageObject(dtor, obj); }
};

}  // namespace leaktrace
