# RNG parity (started 2026-11-30, stopped at the weekly budget)

Goal: the game's random number generator behaves like the original's everywhere (one extra or missing draw shifts
everything after it).

## Part 1: static inventory - done

`tools/scripts/rng_sites.py` (`--check`, `--where 0x..`, `--from-ghidra <jsonl>`):
- The original has one generator, the CRT's rand. Its sites in the GOG exe: **324** CALLs - random 0x50b230: 225,
  rand 0x617e5c (called directly): 83, sRand 0x50c5f0: 12, safeRandom 0x50b1d0: 2, srand 0x617e4f: 2. Extracted once
  with `ExportInstructions.java` over the 183 caller functions into `re/audit/rng_sites_gog.csv` (ranges from ECX/EDX,
  `rand() % n` from the following IDIV; registers and memory stay text).
- Our side: Random::Range / Next / Seed, MultiplayerRandom, SafeRandom, the sound host's Random, SRand, std::rand:
  277 calls.
- Matching per original caller (our functions claiming it, helpers through their callers), then explicit
  `// rng: GOG 0x<site> ...` tags for inlined copies (fizzleCenter in 20 visit functions, resetCycleTimers in
  processNextAction, TPickANumber::pick in three ports, ...).
- Result: matched 316, range 2 (both one CALL for two arms: ok), missing 3, unported 3 (answered by our calls the
  audit cannot attribute: castCaliphSpell, TSeerHut::read), extra 6 (4 of them those answers; 2 the AI puzzle guess's
  second copy of getPuzzleOrigin), crt 1. Verdicts in `re/audit/rng_triage.csv`.

## Divergences found (not fixed yet: the budget stopped the block before the build and tests)

1. **h3_game never seeds the generator.** The original's appWndProc WM_CREATE calls `srand(timeGetTime())`
   (0x4f7c40); `src/app/platform.cpp` notes it as not ported. Every h3_game session starts at holdrand 1, so the
   random results repeat from session to session. Also earlySetup draws on `App::data.rng`, apart from
   `state.game.rng` (the original has one generator). Fix: in `App::Run`, for a non-headless run, seed with
   timeGetTime at window creation (a `--seed N` option for fixed runs), run earlySetup on the same generator and hand
   it to `state.game.rng`; headless runs (the E2E stand, the oracle) keep their fixed seed. A freeze fix too.
2. **The choice box's default answer draws std::rand** (`src/app/app.cpp` App::NormalDialogHandler; the original's
   normalDialogHandler 0x4f09e5 / 0x4f0a23 calls the CRT rand, the game's generator). Fix: `state.game.rng.Next() % 2`.
   A freeze fix too; an E2E case with a choice box closed by the default answer shows it (the rand state).

## Left (parts 2-4 of the task)

- Dynamic trace in the stand: hook the image's random 0x50b230 / rand 0x617e5c / srand 0x617e4f (keep the CRT
  semantics on the image's _getptd holdrand, record return address, range, result, the state after) and an observer
  in h3::Random (Range / Next / Seed, caller by CaptureStackBackTrace); compare the sequences at the points where the
  tests compare the rand state, and print the first differing site (image site -> `rng_sites.py --where`).
- Targeted generators: level-ups per class / level / skill sets, the portal, the week and month events, the random
  objects, banks / Pandora / huts / scholars / trees / stones / shrines, scrolls, RMG templates and seeds, quick
  combat, the tavern pool.
- Duplicate ports seen on the way (one behaviour, two copies; candidates for the refactoring): startAITheme
  (`play/next_player.cpp` and `av/sound_manager.cpp`), pickAlignment (`ui/menu/lobby.cpp`, `map/h3m_towns.cpp`),
  TPickANumber (three copies), getPuzzleOrigin (`adv/puzzle.cpp` twice).
