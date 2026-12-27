# x64 build: blockers (first step, 2026-11-28)

The mod version targets x64 (`docs/architecture-plan.md` section 7.1); the x86 build stays for the diff tests and the
frozen-build oracle. This note is the survey of the first x64 build and the list of what stops x64 from being a
working game.

## Configuration

- `tools/build_x64.cmd` (`vcvars64.bat`, Ninja, Release, `build/x64`; `build_x64.cmd keep` keeps going past errors).
- `CMakeLists.txt`: the x86-only FATAL_ERROR became `H3_X86` (ON for 4-byte pointers, OFF for 8); any other pointer
  size still fails.
- `tests/CMakeLists.txt`: `h3_difftest`, `h3_hdstand` and the `oracle/` folder (`h3_replay`, `h3_oracle`) are built
  only with `H3_X86` - they load the 32-bit Heroes3.exe into the process or replay the frozen x86 original.
- x64 builds: `h3core`, `h3control`, `h3app`, `h3_game`, `h3_mcp`, `h3_unit`, `h3_control_smoke`.
- The strict files keep `/WX` on x64 too: after F3 none of them warns on x64.

## Result

After the three fixes below, **the whole x64 configuration compiles and links** (no error).

Run time (x64, with the game data, `H3_AV_MUTE=1`):
- `h3_unit`: **59 of 60 pass**; `Transport_LocalSession` crashes (blocker N1 below).
- `h3_control_smoke` on the x64 `h3_game` / `h3_mcp`: **PASSED** - a hidden game loads a map, the control API reads
  the heroes, cells, objects and towns, takes a PNG, ends the turn, the computers play and day 2 starts, h3_mcp
  answers, the game quits without a crash.
- Not checked: a visible game by hand, video, sound, a network game.

x86 after the fixes: build (with the oracle), h3_unit 60/60, the three audits, the sampled suite 534 passed, 0
failed, 6 skipped.

## Warnings

x64 Release, `/W4`, the whole tree (`build/x64`, first full build):

| Warning | Count | x64-specific | Where |
|---|---|---|---|
| C4312 (int to a larger pointer) | 2 | yes | `app/platform.cpp` WndProc's `long lp` cast to `MINMAXINFO*` / `RECT*` - **fixed** (F3) |
| C4458 (hides a class member) | 68 | no (same on x86) | ui/screens, ui/combat, ui/menu, app/adventure |
| C4456 / C4457 (hides a local / parameter) | 3 | no | adv/object_visit_combat, combat/auto_combat, ui/menu/lobby |
| C4310 / C4127 | 2 | no | tests/unit/test_player_record.cpp |
| C4311 / C4302 / C4244 / C4267 | 0 | - | the code casts sizes and pointers explicitly everywhere |

So the compiler finds almost nothing: the casts are explicit (`uint32_t(uintptr_t(p))`, `int32_t(v.size())`) and
therefore silent. The real x64 blockers are the explicit pointer-to-32-bit casts and the 32-bit DLLs, found by
search and by running (below).

## Fixed in this step (category a, x86 machine code unchanged)

| # | File | Problem | Fix |
|---|---|---|---|
| F1 | `src/app/main.cpp` | the crash filter's backtrace reads `CONTEXT::Esp` (no such field on x64): **compile error** | `Rsp` under `_M_X64`; the stack words are `uintptr_t` (= `uint32_t`'s type on x86) |
| F2 | `src/h3/ui/combat/combat_bolts.cpp` | x87 `fsin` / `fcos` / `fpatan` in `__asm` blocks: **no inline asm on x64** | the asm under `_M_IX86`; x64 uses `std::sin` / `cos` / `atan2` (low bits may differ from the x87's: bolt shapes are not bit-exact on x64, the x86 build stays the 1:1 one) |
| F3 | `src/app/platform.h/.cpp` | `WndProc(void*, unsigned, unsigned wp, long lp)` registered as a `WNDPROC`: on x64 WPARAM/LPARAM are 64 bits, `lp` is cut - WM_GETMINMAXINFO / WM_DPICHANGED would dereference a cut pointer | `WndProc` / `Handle` take `uintptr_t wp, intptr_t lp` and return `intptr_t` (the same 32-bit types on x86); `Feed` and the command queue take `long(lp)` / `unsigned(wp)` as before |

## Blockers left

Categories: (a) mechanical fix; (b) a record or interface holding a pointer, needs a handle (the model facade's
job, phase 4); (c) save/map I/O copying structs, needs field-by-field writing; (d) test/stand-only; (e) platform:
32-bit binaries that cannot be loaded into an x64 process (a design decision, not a code fix).

| # | Cat | Module | Where | What breaks on x64 |
|---|---|---|---|---|
| N1 | a (several lines) | net | `h3/net/transport.cpp` `Layout` (`Ptr`, lines ~874-1440) | the DirectPlay system messages (DPMSG_CHAT, DPMSG_CREATEPLAYERORGROUP / DESTROY..., their DPNAME) are laid out with 4-byte pointer fields (`PutU32(.., Ptr(..))`), while the readers use the native `DpName` / `DpChat` structs (`h3/net/dplay_com.h`, 8-byte pointers). The layout must follow the pointer size (offsets 0x30/0x34 and the DPNAME at +24/+28 move). Crashes `Transport_LocalSession` (h3_unit) and any network game. |
| N2 | d | tests | `tests/unit/test_transport.cpp:128` | reads the player's name pointer as `U32(g.data, 32)`; follows N1 |
| N3 | b | net / app | `h3/net/net_game.h:256-261` `Create*Connection` -> `uint32_t`, `DPlayInitConnection(uint32_t)`, `DeleteConnection(uint32_t)`; `app/net.cpp:211, 220, 222` | a heap `DPlayConnection*` carried as `uint32_t`: cut above 4 GB on x64 (network games) |
| N4 | b | net / app | `h3/ui/menu/multiplayer_window.h` / `app/oldmain.cpp:73` `comportInfo` as `uint32_t`; `CreateSerialConnection(.., uint32_t comPortInfo)` | a pointer carried as `uint32_t` (serial / modem connections) |
| N5 | b | av | `h3/av/video.h:115, 184` `VideoGame::screenData` (`uint32_t`), `ScreenMap`; `app/av.cpp:91` | the screen's pixel pointer kept as a 32-bit integer, the video's destination computed in 32 bits: video playback writes through a cut pointer on x64 |
| N6 | b | av / app | `h3/av/sound_manager.h:25` `MilesHandle = uint32_t`; `app/app.h:214` `playedSamples` (`uint32_t` resource pointer), `app/app.cpp:778, 786` | sample resources (`SampleResource*`) and Miles handles kept as 32-bit integers |
| N7 | e | av / app | `app/av_dlls.cpp/.h` (Mss32.dll, Smackw32.dll, binkw32.dll through `LoadLibrary`; their `__stdcall` tables with `uint32_t` handles; `av_dlls.cpp:224-354` reads their structures at fixed 32-bit offsets) | **a 64-bit process cannot load the game's 32-bit DLLs**: no sound, no music, no video on x64. The policy (`sound-video-policy`) allows our own playback code; decided 2026-11-30: our own code on x64 (own Smacker / Bink 1 decoders and own sound output; no 32-bit helper process). x86 keeps the game's DLLs. Without the DLLs the game runs silent (the smoke test passes). |
| N8 | a (benign) | app | `app/app.cpp:98` (`LoadMenuA` HMENU), `app/platform.cpp:392` (`GetSubMenu`) | USER handles carried as `uint32_t`; Windows keeps USER handles within 32 significant bits, so this works, but the types should become `uintptr_t` / an opaque handle when the menu bar is touched |
| N9 | d | tests | `tests/CMakeLists.txt` | `h3_difftest`, `h3_hdstand`, `h3_replay`, `h3_oracle` are x86-only by design (they load the 32-bit exe or compare with the frozen x86 build) - not a blocker, a permanent split |

Counted, not blockers:
- `static_assert(sizeof...)` (13 in `h3/res`, `h3/net`, `h3/ui`, `h3/game`, `app`): all on fixed-width POD records
  without pointers (DEF, LOD, SND, VID headers, the font, NetMsg, the hot seat, CChatStr, the prefs' Config); they
  hold on x64 and compile there. `DpName`'s is already guarded by `sizeof(void*) != 4`.
- `__stdcall` (154 in `h3/net`, 55 in `app/av_dlls.h`, a few in `app`): ignored on x64, harmless. `__fastcall` /
  `__thiscall`: only in comments.
- The original's addresses carried as integers (`HireWorld::playerAddress`, `ai_turn.h` `gameAddress`, the exe's
  table addresses such as `kDwellingTypeRowsAddress`, `combat::OorRead`, `ExtendSpecialtiesPastTable`'s heap-pointer
  dwords): they model the 32-bit image's address space, not host pointers - portable as they are. The facade keeps
  them as opaque 32-bit values (architecture plan 3.x "heap addresses written into saves stay as opaque values").
- (c) save/map I/O: **none found.** `h3/save/save_game.cpp` and `save_read.cpp` already write and read field by field
  (names, skills, artifacts, spells, bitfields with explicit sizes); `h3/net/net_combat.cpp` `Put` / `Get` copy
  fixed-width integers; `NetMsg` (0x14) is a POD of 32-bit fields; `app/platform.cpp` `SaveBmp` writes the packed
  Windows BMP headers. The records the model facade will reshape (phase 4) must keep this rule.
- `app/app.cpp:95` loads the 32-bit exe with `LOAD_LIBRARY_AS_DATAFILE` (menus, icons): works from x64.

Counts per module (blockers left, N1-N8):

| Module | a | b | c | d | e |
|---|---|---|---|---|---|
| h3/net (+ app/net) | 1 | 2 | 0 | 0 | 0 |
| h3/av (+ app/av, app/av_dlls) | 0 | 2 | 0 | 0 | 1 |
| app (platform, menus) | 1 (benign) | 0 | 0 | 0 | 0 |
| tests | 0 | 0 | 0 | 2 | 0 |
| h3/adv, h3/game, h3/combat, h3/map, h3/save, h3/rmg, h3/town, h3/ui | 0 | 0 | 0 | 0 | 0 |

The game logic, the maps and the saves have no x64 blocker found by the compiler, by search or by the smoke run.
The model facade's handles (phase 4) are still needed for the extended storage, not for x64 as such.

## Proposed order of blocks

1. **x64 networking** (N1, N2, N3, N4): `transport::Layout` by pointer size, the connection handles as
   `DPlayConnection*` / an opaque `uintptr_t` through `NetHost`; h3_unit 60/60 on x64; x86 diff tests unchanged
   (net_* and the network E2E). Small, self-contained.
2. **x64 video and sound** (N5, N6, N7): N7 decided 2026-11-30: our own decoders and sound output on x64 (the
   sound-video policy), then `screenData` as a pointer and the sample handles as opaque handles. The largest
   block.
3. **x64 in the routine checks**: build both configurations after every block (like the plan's CI) and run h3_unit
   and h3_control_smoke on x64; the strict files' `/WX` already applies to both.
4. Cleanups when touched: N8, the explicit `uint32_t(uintptr_t(...))` casts in `app/` (grep `uintptr_t` in `src/app`).

## Blocks 1 and 3 done (2026-11-28, second step)

- **N1, N2 fixed.** `h3/net/dplay_com.h` declares the system messages as structures (`DpMsgChat`,
  `DpMsgCreatePlayerOrGroup`, `DpMsgDestroyPlayerOrGroup`, with `DpChat` / `DpName` inside); static asserts pin the
  x86 layouts (0x14 / 0x30 / 0x34, DPNAME at +24 / +28). `transport.cpp`'s `Layout` writes every field at its
  `offsetof` and the pointers pointer-sized (`PutPtr`): on x86 the bytes are the same as before (the same offsets, the
  same values), on x64 the native layout (DPNAME at +32 / +48, the chat's DPCHAT at +24). `test_transport.cpp` reads
  the name pointer at `offsetof(DpMsgCreatePlayerOrGroup, name) + offsetof(DpName, shortName)`.
- **N3, N4 fixed.** `h3::net::NetConnection = uintptr_t` (net_game.h): the host's connection handle (a
  `DPlayConnection*`) through `NetGameHost`'s `Create*Connection` / `DPlayInitConnection` / `DeleteConnection`,
  `app/net.cpp` and the stand fakes; `comPortInfo` is a `uintptr_t` through `InitConnection` and `oldmain`.
- Also: `h3/content/text.cpp` (the localization layer, merged after the first step) had a C4267 under /WX on x64
  (`std::size` into `unsigned`); explicit casts.
- **Block 3:** `tools/build_both.cmd` builds `build/Release` (x86) and `build/x64`; `tools/scripts/run_x64_checks.ps1`
  runs h3_unit and h3_control_smoke on x64 under a watchdog. Documented in `docs/handoff.md` and CLAUDE.md.
- Result: x64 h3_unit **76/76** (Transport_LocalSession, HostMigration, TcpWrapper pass), h3_control_smoke passes.
  x86: h3_unit 76/76, the three audits pass, sampled suite: see `docs/status.md`.
- Left: N5-N7 (video / sound, N7 decided 2026-11-30: our own code on x64), N8 (benign), N9 (permanent).
  N5-N7: done in block 2 below.

## Block 2 done (2026-11-30): x64 sound and video on our own code (N5, N6, N7)

- **N5 fixed.** `h3::av::VideoHandle` and the new `h3::av::ScreenAddress` are `uintptr_t` (`h3/av/video.h`):
  `VideoGame::screenData`, `VideoState::bink.screen`, `ScreenMap` (the offset is computed in 32 bits as the original
  does, then added to the pointer-sized address), `SmackToBuffer` / `BinkCopyToBuffer`'s buffer;
  `VideoGame::soundDriver`. `app/av.cpp` stores the screen's pixel pointer without a cast to 32 bits.
- **N6 fixed.** `h3::av::MilesHandle` is `uintptr_t` (`h3/av/sound_manager.h`); `MilesApi::DriverBuffer` /
  `SetBufferVolume` take a `uintptr_t`; `App::playedSamples` holds `h3::av::Sample2` (the resource pointer and its
  handle), not two dwords; `res::SampleResource::hsample` (memHSample) is a `uintptr_t`. On x86 all of these are
  the same 32-bit type as before: the diff tests (`Diff_SoundManager`, `Diff_VideoPlayer`) compile and compare
  unchanged.
- **N7 fixed: our own playback on x64** (`app/av_own.h/.cpp`), chosen at build time (`H3_OWN_AV`: always on x64, a
  CMake option on x86, default off; x86 keeps `app/av_dlls` over the game's DLLs). `app/av.h` picks the backend's
  three types (`AvLibs`, `AvMiles`, `AvVideo`); the ported sound manager and video player and every call they make
  are the same on both builds.
  - The mixer: one waveOut stream in the format the sound manager asks AIL_waveOutOpen for (44100 Hz, 16-bit,
    stereo), mixed every 20 ms on its own thread (4 buffers queued) from the playing samples, the music stream and
    the videos' audio, linear resampling, Miles' 0..127 volumes, the H3_AV_MUTE master volume. Why waveOut: the
    simplest output that works everywhere - no COM, no device enumeration, one call to open; winmm is already
    linked (timeGetTime). XAudio2 / WASAPI would add COM and a device model for no gain at this latency.
  - The samples: `app/media/wav` (RIFF WAVE: IMA ADPCM mono / stereo - 1013 of the 1057 sounds of Heroes3.snd -
    and 8 / 16-bit PCM), sample for sample equal to Windows' own ACM codec (`Media_WavVsAcm`). AIL semantics kept:
    status DONE / PLAYING / STOPPED, loop count (0: for ever), volume, stop / resume / end.
  - The music: Media Foundation's source reader (part of Windows: the ID3 tags, VBR, seeking) decodes the MP3 on a
    decoder thread to about a second ahead; loop counts restart the file seamlessly; AIL_stream_position /
    set_stream_position count milliseconds (the sound manager only keeps a position and gives it back). A missing
    file is no stream, as AIL_open_stream answers.
  - The videos: `app/media/smacker` (SMK2: the four Huffman big trees with their recent-value caches, the block
    kinds, the palette deltas, the ring frame, the DPCM audio tracks) and `app/media/bink` (revision 'b', the only one
    in the game's archives, all without audio: the per-row bundles, the nine block kinds, the coefficient coding, the
    integer inverse DCT, binkw32's YUV to RGB tables). Written from the public format descriptions; the Bink format's
    constant tables (16 pattern scans, the coefficient scan, the quantizer seeds and factors) read off the game's
    binkw32.dll. The Smacker audio track goes to a mixer voice; SmackWait / BinkWait pace by the header's rate.
- **Checked against the DLLs on x86** (`tests/unit/test_media.cpp`, h3_unit): every frame of 7 Smacker videos
  (with the ring frame back into frame 0) bit-exact in RGB565, as smackw32 draws them (only the decoded blocks: a
  new palette does not repaint the skipped ones); the YUV planes of 8 Bink videos bit-exact with binkw32's YV12
  output except defendall.bik (binkw32's 'b' decoder uses a floating-point inverse DCT; the format's integer one
  rounds a few pixels of detailed blocks the other way, at most 2 levels, under 2% of the pixels), and our RGB565
  of them bit-exact with binkw32's. `Media_SmackerChecksums` / `Media_BinkChecksums` hold checksums of the first 8
  frames of 4 + 4 videos recorded from that comparison: the x64 build decodes the same pictures.
- **An x86 bug found on the way**: `RadVideoApi::BinkDDSurfaceType` returned 4, but this binkw32 numbers RGB565 as
  3 (4 is a 6-5-5 layout): the x86 h3_game drew the Bink videos in wrong colours. Now 3 (measured, see the test).
- Not done: Bink audio (none in the game's data), the Smacker / Bink "only the changed area" copy for Bink (we copy
  the whole frame: binkw32 leaves rare stale pixels where it skips a block), AIL's exact byte positions for MP3s.
- By hand: `toolsuild_x64.cmd`, then run `buildd\src\h3_game.exe --game <the game folder> --exe <GOG
  HEROES3.EXE>` (the first run adds `--first-run`: the intro cannot be skipped). The intro video (3DOLogo.smk, with
  its sound), the main menu's music (MP3\MainMenu.mp3) and its animation (Credits.smk) play. `H3_AV_TRACE=1` logs
  every music, sample and video call and every 1.7 s the stream's status and position (`--log <file>`).
- Checks of this block: x86 and x64 build; h3_unit 101/101 on x86, 99/99 on x64 (the new `Media_*` tests: 7 on x86, 5 on x64 - the
  two DLL comparisons are x86-only); `run_x64_checks.ps1` passed; the three audits pass (the new decoders name their
  constants: `app/media` is a new module with no unnamed literal); the sampled diff suite on x86: see the commit.
- Platform split (the architecture rule of 2026-11-30, `docs/architecture-plan.md` 3.11): the sound output and the
  music decoding sit behind `app/platform/audio.h` (`AudioOutput`: a 16-bit PCM stream fed by a callback;
  `MusicDecoder`: a music file to 16-bit PCM with seeking; `MusicThread`: a decoder thread's set-up). The Windows
  implementation is `app/platform/audio_win.cpp` (waveOut, Media Foundation). `app/av_own.cpp` (the mixer, the Miles
  and video semantics) and `app/media` (the decoders: explicit little-endian reads) use no platform type; `src/h3`
  gained no Windows use. A port implements `audio.h` only.
