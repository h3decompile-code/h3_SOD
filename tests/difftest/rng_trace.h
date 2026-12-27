#pragma once
// The dynamic RNG trace (re/tasks/rng.md RNG-T1): every draw of the game's generator on both sides, compared where the
// tests compare the generator's state.
//
// Image side: the GOG image's CRT rand 0x617e5c and srand 0x617e4f are replaced by stand functions that keep their
// semantics on the image's holdrand (_getptd()+0x14) and record {site, kind, range, result, state after} for calls
// from inside the image (the tests' own probes are not recorded). A draw made by random 0x50b230 or safeRandom
// 0x50b1d0 is recorded as their caller's site with their range (ECX/EDX, kept in EDI/ESI at the call of rand); a seed
// by sRand 0x50c5f0 as its caller's.
// Our side: h3::Random::observer records each Range / Next / Seed with the generator, the range and the caller.
//
// Compare(ours) walks the draws recorded since the last comparison: the image's from the first one whose state equals
// our first draw's, then both in step; the first index whose state differs, or whose range differs where both drew
// in a range, is reported with the image's site (`rng_sites.py --where`) and our function (h3_difftest.map). Both
// traces are cleared after it (and after every test). H3_RNG_TRACE=0 turns the trace off.
#include <cstdint>
#include <string>

namespace h3 {
class Random;
}

namespace rngtrace {

// Installs the image hooks and our observer (GOG image only; not under H3_COVERAGE, whose breakpoints sit on the
// entries). Returns false when the trace stays off.
bool Install();
bool On();
// The image's holdrand (rand's entry is the hook's jump while the trace is on: its `call _getptd` is read here first).
uint32_t ImageState();
// Drops both traces.
void Reset();
// Compares the draws since the last comparison of the image with those of `ours`; prints the first divergence
// ("[rng] ...") and returns false on one. Clears both traces either way.
bool Compare(const h3::Random& ours, const char* where = nullptr);
// The tests' probe of the generator state: Compare, then one draw on each side (not recorded); true when both agree.
bool SameRng(uint32_t imageRand, h3::Random& ours, const char* where = nullptr);
// The last divergence's text (empty when none since the last Reset).
const std::string& LastReport();

// While alive, nothing is recorded (the stands' own draws on both sides).
struct Pause {
    Pause();
    ~Pause();
    bool was;
};
// f() with the trace paused (a test's own probe draw on our side that the image makes from the stand).
template <class F>
auto Paused(F f) {
    Pause p;
    return f();
}

}  // namespace rngtrace
