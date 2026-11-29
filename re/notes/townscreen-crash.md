# The intermittent Diff_TownScreen 0xC0000005 (2026-11-28)

The one-process sampled suite sometimes ended at Diff_TownScreen with 0xC0000005 and an empty `.err` (last seen on
`original-freeze`, `build/sample5.txt`, without `H3_TS_TRACE`, so the case is unknown). This session tried to
reproduce it and to name its cause; it was **not reproduced**, and what was found and changed is below.

## Runs (all at Idle priority, next to five other sessions)

- Diff_TownScreen alone 10 times in one process (`H3_REPEAT=10`): 10 passed.
- From Diff_UiWidgets (test 400, through Diff_MouseManager and the town windows) to the end: 3 runs, all passed.
- The whole sampled suite in one process: 4 runs reached and passed Diff_TownScreen (one with `H3_STACK_FILL=r7`).
- Diff_TownScreen alone with every image `operator new` block filled with 0xcc, with 0x00, and with blocks of 1024
  bytes and more placed right before a page without access (`H3_NEW_GUARD=+1024`, below): all passed.

## Ruled out

- Threads: no test leaves a thread of the image or ours running (the new thread check, all runs). The image's only
  thread primitive is CreateThread (via the CRT's `_beginthread[ex]`: the mouse thread and the MP3/sample threads);
  Diff_TownScreen stubs startMouseThread / startMP3 / loadPlaySample.
- Image code left patched by an earlier test (the new code check): one leak found and fixed (below); nothing else in
  tests 1..450.
- Uninitialized image heap: 0xcc / 0x00 fills of every `operator new` block change nothing.
- Reads past image heap blocks: TOFDck1.pcx / TZFDck1.pcx are 284x80 under the 286x80 sprite TBFrboat.def (the last
  row would read 2 bytes past the 22720-byte buffer, which is a multiple of 8: no padding). With those blocks guarded
  (`H3_NEW_GUARD=22720`, 12 allocations in 100 cases) nothing faults: the outline is off in those cases and the hotspot
  draw does not run over them. All blocks of 1024 bytes and more guarded: nothing faults. (Guarding every size makes 3
  cases differ in their blits: an artefact - the image's realloc / _msize on a block that is not in its heap.)
- The type probe (town type 9..255, one case in twelve, guarded): its five faults are at the same addresses
  (0x61da42, 0x5c2f1d) in a fresh process and after 50 tests (`[ts] probe` lines with `H3_TS_TRACE`).

## Fixed

- **Diff_Font_Load and Diff_Loaders_* left the image's reportMissingTypedResource (GOG 0x559510, `kResError`) patched**
  with a jump to their recorder for the rest of the run: every later "not found" report of a text, bitmap or font went
  to `RecordFontMissing` / `RecordResError` instead of the original. Both now restore the five bytes when the test ends.
  This is not the town screen's crash (the recorders are ABI-compatible; sprites report through 0x5599e0), but it is
  leaked state between tests.
- **`H3_LOG_EXCEPTIONS` killed the run itself**: `LogException` called IsBadReadPtr, whose own probing fault came back
  to the same vectored handler, which probed again - an endless recursion until the stack ran out, a silent death
  (seen in Diff_AdvMapHover, whose port refusals throw). The handler now passes nested exceptions on. The handoff's
  advice "rerun with H3_LOG_EXCEPTIONS=1" could have produced crashes of its own before this.

## New diagnostics (tests/difftest)

- Always on, `main.cpp`:
  - `[image fault]`: the last vectored handler reports a fault whose EIP is in the image, or whose first SEH frame of
    the image's or ours is the image's (our code called back from the image), and that no earlier handler took
    (throwcatch's is first). That is exactly the fault that ends the process past CrashFilter; the line names the code,
    EIP, test and the image's return addresses. The next occurrence of the town screen crash will print it.
  - `[thread]`: a thread of the image or ours started by a test and left running, named after that test.
  - `[code]`: image code bytes that differ from the copy taken before the first test (a patch a test left in place),
    named after that test (off under `H3_COVERAGE`, whose breakpoints live there). Zz_E2EMenuCase reports ~150
    bytes: it runs alone in a child process of Diff_E2EMenu (the game's own start-up patches), harmless there.
- `H3_NEW_FILL=<byte>` (screen stand): every image `operator new` block filled with that byte.
- `H3_NEW_GUARD=<size>` / `+<min>` (screen stand): blocks of that size (or at least that size) end right before a page
  without access; the image's free() is patched while the stand lives.
- `[ts] probe case N type T: fault C at A` with `H3_TS_TRACE`.

## If it comes back

Look for `[image fault]` in the `.err` file (and the last `[ts] case N` when `H3_TS_TRACE` was set). Resolve the EIP
with homm3-decomp's `VA(...)`; if it is ours, `build/Release/tests/h3_difftest.map`.
