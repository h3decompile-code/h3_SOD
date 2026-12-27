#pragma once
// Branch coverage of the loaded image (the verification block, docs/status.md "Branch coverage").
//
// H3_COVERAGE=<out.csv> turns it on (GOG build only): every basic block start of the exe's functions
// (H3_COVERAGE_BLOCKS, default build/coverage/gog_block_starts.txt, made by tools/scripts/branch_coverage.py from
// the Ghidra export) gets a one-shot int3. A vectored handler that runs before every other handler puts the original
// byte back, records the block with the running test and resumes at the same instruction, so the image runs exactly
// as without coverage; each block costs one exception, the first time only. At the end of the run (or a crash) the
// file gets one line per reached block: `block,test` (GOG address, the first test that reached it).
//
// Stands that read the image's code as data (a scan for a call, a check of the bytes before a patch, a trampoline
// that copies a prologue) must read the original bytes through ReadCode / Byte, and code copied out of the image
// must be disarmed first (Disarm): the int3 would otherwise be copied with it. Patches that save and restore the
// bytes they overwrite need nothing: the saved int3 comes back with them and still works.
#include <cstddef>
#include <cstdint>
#include <string>

namespace cov {

// Arms the blocks (call after the image is loaded and its CRT set up). False and err on a bad block file.
bool Install(const std::string& blocksPath, std::string& err);
bool Active();
// True for an exception that is one of the coverage int3s: other vectored handlers (registered later, so called
// first) must pass it on.
bool Owns(const struct _EXCEPTION_POINTERS* e);
// The image's code bytes as the exe has them (coverage int3s replaced by the original bytes).
void ReadCode(uint32_t at, void* dst, size_t n);
uint8_t Byte(uint32_t at);
// Removes the int3s in [at, at + n) for good: blocks there that were not reached yet are written as `block,!disarmed`.
void Disarm(uint32_t at, size_t n);
// Marks the block at `at` reached now and takes its int3 out, without an exception. For a stand that fills the stack
// with a pattern right before it calls `at`: the int3 at the entry would fire before the frame is allocated and the
// exception's context, written below ESP, would overwrite the pattern the callee's uninitialized locals read.
void Visit(uint32_t at);
// Puts the int3 back on the armed block starts in [at, at + n) that hold their original byte again: a stand that
// writes the exe's own bytes over its earlier patch (diff_view_army's Restore through BytePatch) would otherwise run
// those blocks unrecorded. A byte that differs from the original (a jump written there) is left alone.
void Rearm(uint32_t at, size_t n);
// Ends a segment of the run (h3::refusal::Clear's hook, and the end of each test): the blocks reached since the last
// segment were compared when `refused` is false (ours noted no refusal there) - final; otherwise they are written as
// reached but not compared, and those not compared before are armed again, so a later segment that compares them
// counts them (the output's `compared` column; its test is then the one that compared it).
void Segment(bool refused);
// Writes the H3_COVERAGE file (safe to call more than once; the last call wins); quiet: no summary line.
void Flush(bool quiet = false);

}  // namespace cov
