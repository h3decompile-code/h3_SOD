# Refactoring phase 1: foundations (2026-11-27)

Phase 1 of `docs/architecture-plan.md` on the mod version (`master` after the freeze at `c724ca13`), with no behaviour
change.

## What was done

1. **C++20.** `CMAKE_CXX_STANDARD 20` (MSVC 2019, toolset 14.29, x86). What broke:
   - `tests/difftest/diff_main_menu.cpp` `LobbyRoot`: MSVC 14.29 in C++20 loses a block-scope namespace alias
     (`namespace fs = std::filesystem;`) declared inside the lambda of a static initializer when the range-for uses it
     (C2653). The alias moved to the enclosing function.
   - C5054 (new in C++20: `|` between different unnamed enums) at six sites of `h3/combat` (stack flags of
     `battle.h`, `battle_stack.h`, `turn.h` combined): the first operand cast to `uint32_t`, same value.
   - Also fixed because they were cheap and in headers every file includes: C4458 in `ui/dialog.h` (`CalcDims`'
     parameters `x`, `y` renamed), C4100 in `combat/battle_view.h`, C4005 `NOMINMAX` in `net/transport.cpp`, C4189
     (unused locals kept as `[[maybe_unused]]`: no call removed) in `campaign/campaign_bonus.cpp`,
     `ui/advmap/adv_window.cpp`; the C4456 shadowing in `tests/difftest/diff_e2e_menu.cpp`.
   - `/W4` was already on everywhere. Warnings as errors: per file through `H3_STRICT_SOURCES` (`src/CMakeLists.txt`,
     `/WX` on the listed files); see "Warnings" below for what it holds.
2. **`.clang-format` / `.clang-tidy`** at the root, for clang-format / clang-tidy 12 from VS 2019 (`VC\Tools\Llvm\bin`).
   The format matches the existing code (on a sample of 1/15 of `src/`, about one line in ten would change: the code
   is not uniform, e.g. short case labels both ways), so existing files are not reformatted; new files are formatted
   whole, refactored code by changed lines (`git clang-format`). `CMAKE_EXPORT_COMPILE_COMMANDS` is on for clang-tidy.
   How to use both: `docs/coding-style.md`.
3. **`tools/scripts/literal_audit.py`**: classes of section 4 of the plan by heuristics (value range, the operator
   next to it, array bounds, the words of the line, the module), `named` for literals already in their destination
   (constexpr / const tables / enums / static_assert / #define), `limit` for the fixed counts (players8, heroes156,
   towns48, map144, army7, worn19, backpack64, bitset8, player_mask - also `uint8_t players` / `visited` declarations
   without a literal). Outputs `re/audit/literals.csv` (unnamed literals and every limit row), `literals_summary.md`;
   `--check` against `re/audit/literals_baseline.csv` (per module: unnamed and limits may only go down; the per-class
   counts are reported, not enforced, because the heuristics can move a literal between classes when its line
   changes); ctest `audit_literals`.
4. **`docs/glossary.md`**: layers and namespaces, ~50 classes and ~20 functions from homm3-decomp / the port to the
   domain names, and ten naming rules (typed ids, `Limits`, records vs facade, `// orig:` lines).
5. **Design of the frozen-build oracle and the replay recorder**: `docs/oracle-replay-design.md` (referenced from the
   plan's section 5). Not implemented: it needs the freeze tag first (the H3_FULL run is still in
   progress), and its first step (the adapters over the headless loop and the save writer) is a block of its own.

## Literal counts at the baseline

`re/audit/literals_summary.md` has the table per module. Totals at the baseline: 24942 unnamed literals (0 and 1
not counted) - exe_address 233, layout_offset 608, identifier 5796, bit_flag 1583, balance 2407, engine_limit 1508,
ui_geometry 6995, quirk 17, unclassified 5795 - and 13890 named ones. Fixed-count limit rows 514: army7 205,
players8 149, heroes156 60, worn19 28, towns48 28, backpack64 19, map144 14, player_mask 11 (bitset8 0: `bitset<8>`
appears only in comments; the masks are `uint8_t players` fields). The largest modules by unnamed literals:
`h3/ui/screens` 5896 (4023 UI geometry), `h3/adv` 2971, `h3/ui/menu` 2771, `h3/combat` 2488.

## Warnings

- `src/`: after the fixes 252 of the 283 files of h3core / h3app compile without a warning; they are the seed of
  `H3_STRICT_SOURCES` (`src/strict_sources.cmake`, compiled with `/WX`, verified by a full build). The other 31
  (mostly `h3/ui/screens` and `h3/ui/combat`: C4456 / C4457 shadowing, C4244 / C4805 conversions) join the list
  when their module is refactored.
- `tests/`: ~120 distinct warnings left (mostly C4456 shadowing in the long E2E / stand functions, a few C4310 /
  C4244), not fixed in bulk (they would collide with fixes ported from the frozen branch); C4733 in
  `throw_catch.h` is the deliberate FS:0 handler of the stand.
- `tools/scripts/format_changed.py` formats only the changed lines (`git clang-format` is not installed); the lines
  of this phase went through it (one line of `ai_values.cpp` was split, whitespace only).

## Verification

- Full Release build (C++20, `/WX` on the 252 strict files) without an error; h3_unit 30/30.
- The sampled diff suite in one process (`build/p1_suite.ps1` -> `tools/scripts/run_suite.ps1`: Idle priority,
  `H3_AV_MUTE=1`, the stand's MessageBoxA hooks, watchdog 110 min killing only its own PID and that exe's children):
  **530 passed, 0 failed, 6 skipped** (as master before the phase), exit 0, ~82 min of test time next to other work.
  It ran on the build before `format_changed.py` split one line of `ai_values.cpp` (whitespace only); the rebuild
  after it passed h3_unit and the audits again.
- `callgraph_audit.py --check`, `branch_coverage.py --check` (12905 gaps, unchanged), `literal_audit.py --check` pass.
- Not done: the oracle and the replay recorder (design only; no `original-freeze` tag existed yet when this ran);
  clang-tidy was tried on one file (`h3/core/random.cpp`: the config loads, the magic-number check fires on the
  LCG constants as expected).

## Heuristics: known limits of the literal classes

- `balance` and `identifier` come from the words of the line (`cost`, `gold`, `level`, `count` ... / `id`, `type`,
  `creature`, `spell` ...), so a line naming both gets the first that matches (balance is tried first); an index
  `a[13]` is `identifier` (a table indexed by an id, e.g. `secSkill[13]` = Estates).
- `ui_geometry` only in `h3/ui*` and `app`; coordinates computed in logic modules (the adventure map's cells) are
  not geometry.
- `players8` needs a player word in the 60 characters before the literal and a comparison / index / template
  context, so `heroCount >= 8` (heroes per player, also a limit) is flagged as players8 when the line names a player.
- Literals in comments (the ~exe addresses of the port's traceability comments) are not counted: they become one
  `// orig:` line per function in phase 5 and are checked by the call-graph audit.
