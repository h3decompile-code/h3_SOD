# Coding style and tooling for the mod version

Phase 1 of `docs/architecture-plan.md`. Applies to `master` (the mod version); the frozen original
(`original-freeze`) keeps its code as it is. Names: `docs/glossary.md`.

## Language and build

- C++20 (since phase 1), MSVC 2019 toolset 14.29, x86 (`CMakeLists.txt`). Compile options for everything: `/W4
  /utf-8 /permissive- /Zc:__cplusplus`.
- **Strict files:** a file listed in `H3_STRICT_SOURCES` (`src/CMakeLists.txt`) compiles with `/WX` (warnings as
  errors). Every new file and every file a refactoring step finishes goes into that list; the whole-code switch comes
  when the list covers the code. Warnings left in the ported code (2026-11-27, ~250 distinct sites: C4100 unused
  parameters, C4456 / C4457 / C4458 shadowing, C4244 / C4310 / C4805 conversions, mostly in the tests) are fixed when
  their file is refactored, not in bulk: fixes the full run still lands in the frozen branch are ported by hand, and a
  sweeping rewrite would make that harder.

## Formatting: `.clang-format`

- clang-format 12, the one shipped with VS 2019:
  `C:\Program Files (x86)\Microsoft Visual Studio\2019\Community\VC\Tools\Llvm\bin\clang-format.exe`.
- The config matches the existing code (4 spaces, 120 columns, attached braces, short functions / ifs / loops on one
  line, `T& x`). The ported code is close to it but not uniform (about one line in ten would change), so **existing
  files are never reformatted as a whole**.
- New files: format the whole file. Refactored code: format only the changed lines, so a diff shows the refactoring
  and nothing else: `python -I tools/scripts/format_changed.py [<base commit>]` (`git diff -U0` + `clang-format
  --lines`; new files whole; `--check` only reports). `git clang-format` is not installed here.

## Static analysis: `.clang-tidy`

- clang-tidy 12 from the same folder, on `build\Release\compile_commands.json` (`CMAKE_EXPORT_COMPILE_COMMANDS` is
  on). Run it per file on new and refactored files:
  `clang-tidy.exe -p build\Release src\h3\<module>\<file>.cpp`.
- Checks: bugprone, performance, a few modernize / misc / clang-analyzer ones, the naming rules of
  `docs/glossary.md` (section 4) and `readability-magic-numbers` (0, 1 and 2 allowed). The ported code fails most of
  them by design (it mirrors the original); a refactored file should be clean.

## Literals: `tools/scripts/literal_audit.py`

- Classifies every numeric literal of `src/` (docs/architecture-plan.md, section 4) and keeps a per-module ratchet:
  `python -I tools/scripts/literal_audit.py --check` (also ctest `audit_literals`) fails when a module has more
  unnamed literals or fixed-count limit rows than `re/audit/literals_baseline.csv`.
- After a refactoring step lowered the counts: `--update-baseline` and commit the baseline with the step. A port of
  a fix from the frozen branch that adds literals may raise the baseline, with the reason in the commit message.
- `re/audit/literals.csv` lists each unnamed literal (file, line, class, limit); `literals_summary.md` the counts
  per module. The `limit` column (players8, heroes156, army7, ...) is the work list of the `Limits` step (phase 4/5).
