# Sound and video playback in h3_game (2026-11-18, round `av-playback`)

Sound and video are not cloned (decision 2026-10-26): the exe's decisions (which track, sample or video, when,
with which parameters) are the ported and diff-tested `h3/av` code (`sound_manager`, `video`), and the playback is the
installed game's own libraries. This block gives h3_game a playback host over them.

## The host (`src/app/av.*`, `src/app/av_dlls.*`, ours)

- `AvLibraries` loads `MSS32.DLL` (Miles 5.0e), `SMACKW32.DLL` and `BINKW32.DLL` from the game folder at run time
  (`LoadLibraryEx` with the library's own folder first: Miles finds `MP3DEC.ASI` there) and binds the stdcall exports
  the game imports. Nothing is copied; a missing or incomplete library is reported and left out.
- `MssApi` implements `h3::av::MilesApi` over mss32 (plus `SmackSoundUseMSS` and `BinkSetSoundSystem(BinkOpenMiles)`),
  `RadVideoApi` implements `h3::av::VideoApi` over smackw32 / binkw32. Differences from the original's process:
  `AIL_open_stream` gets the MP3's path under the game folder (the original's current directory is the game folder);
  the video archives are our own Win32 handles (the directory and the lookup order are `h3/res/vid`'s), positioned at
  the entry and passed with `SMACKFILEHANDLE` / `BINKFILEHANDLE` (0x08000000 in this binkw32), as openSmackerTrack /
  getBinkFilePtr do, after `serviceSounds`; `BinkDDSurfaceType` answers `BINKSURFACE565` (no DirectDraw surface; the
  screen buffer is RGB565). The `Smack` / `BINK` fields the game reads are read at the offsets the port names.
- `Av` owns the ported `SoundManager` (constructed, `open(-1)` as WinMain does after the fonts, `close` at the end with
  `g_shutDownDone` first) and `VideoPlayer` (pixel format RGB565), implements `SoundHost` / `VideoHost`:
  `_beginthread` runs the entries on threads of their own (the two music entries one at a time), `random` is the
  game's generator, the resource cache is only touched on the main thread (a sample disposed by `waitEndSampleThread`
  is queued and released at the next `process1WindowsMessage`), the screen is the window manager's buffer.
  The prefs' sound and music volumes are read before every call (`g_config`); `open` without a driver sets the
  sound volume to 0 as the original.
- Off (every call a no-op, the video answers "not played", the old stubs log as before): the headless mode (the
  end-to-end tests), a hidden window unless `--sound`, `--nosound`, a game folder without MSS32. The diff tests never
  start it (they do not run `App::Run`'s start-up path with a window).
- `H3_AV_TRACE=1` logs every music / sample / video call and, every 1.7 s, the stream's name, status, position and
  volume, the playing samples and the video's frame (a 5 s period aliased with the 5 s loops of the tavern and
  victory videos and made them look stalled).
- Silent checks: a hidden window is always muted, and so is `--mute` / `H3_AV_MUTE=1`: the Miles driver's master
  volume is set to 0 (`AIL_set_digital_master_volume`, ours, not a call of the game), so every sample, stream and
  video track still plays in the mixer with the game's own volumes but nothing reaches the device.

## What is connected (the stubs replaced)

- Music: `ScreenHost::StartMusic` (main menu, campaign set, town screens: `startMP3(name, 0, 1)`), the campaign
  music (`CmpMusic.txt` cue), the adventure manager's `switchAmbientMusic` (screen open, the initial origin), the
  combat music (`combat%02d` with the logic's draw, after `waitEndSample(battle sample, 10000)`), the combat result
  music (`startMP3(g_combatResultMusic[result], 1, 1)`), congratulations / `UltimateLose` (loop 1, with lostGame's
  three 500 ms services and the wait for the stream's end), `stopMP3`, the computer's turn (`AITheme<n>` with the
  logic's draw; `m_playSounds` 0 during the turn, 1 after: a hook `h3/av/game_sound.h` called from
  `h3/play/next_player.cpp`, which keeps its random draw unchanged).
- Samples: the button click (`button::s_clickSample`, volume 0x40, channel 3, `m_playSounds` forced on), the new day,
  the level-up (`nwherolv.82m`), the environment loops (`advManager` +0x224: the ported `env_sounds` decisions, the
  sample per sound id cached, `memSample` volume / looping / channel as insertSound sets them), the battle opening
  (`battle%02d.wav`), every stack's samples (army::loadResources' names `<prefix>move/attk/wnce/kill/dfnd/shot/ext1/
  ext2.82M`, volume 64, channel 3, only the walk looping; played, stopped and waited as army::playSample /
  stopSample / waitSample), `loadPlaySample` + `waitEndSample(-1)` (missiles' hits, the drawbridge), `launchSample`
  (spells, the wall hit, the victory pages' `pickup%02d.82M`), `stopAllSamples(1)` at the battle's start and close
  (freeArmies), the system and combat options' `adjustMusicVolumes` / `adjustSoundVolumes`.
- Video: `videoOpen / videoPlay / videoClose / videoPause / videoResume / videoRestart / videoNeedsUpdate /
  videoDrawRects / videoDrawCurrentFrame / videoPlaying` (the menus' background 33, the campaign previews, the
  tavern 6, the spellbook's page turns, the combat result videos, congratulations 0x23, the defeat 34, the credits'
  frames), `videoNextFrame` at the end of `process1WindowsMessage`; oldmain's intro (`videoPlay` 28, 29, then
  `playFramedVideo` 30 with introrim.pcx, GOG 0x4ee1b0, also the last campaign's 32) and the first run's Bink speed
  test (27).
- The trigger the ported steps leave to the screen: `setEnvironmentOrigin` of the view's centre (setHeroContext /
  setTownContext reset 1, moveHero's steps reset 0) and the terrain music switch when `m_lastTerrain` changes are
  made from the adventure screen's 60 ms poll when the change is seen there (`Game::FollowTerrainMusic`).

## h3_game's start (no registry)

h3_game keeps the registry in memory, so every start would be the original's first run ("First Time" 1: the Bink
speed test, an intro that cannot be skipped, writePrefs). A start is a later one unless `--first-run`: "First Time"
0 and the Bink choice the first run's test makes with these archives (`Testing.bik` is not in them: the empty
summary passes the original's comparisons, `binkVideo` 1). The intro plays with "Show Intro" (the in-memory
registry's default 1; `-- /I0` turns it off).

## Checked by hand (`h3_game --hidden --sound --script`, H3_AV_TRACE, the installed Russian SoD data)

The first runs were audible on the machine (silence was asked for); from then on every run was muted as
above, and playback was checked from the log (Miles' stream / sample status 4 = playing, the stream position
growing, the volumes, the video frame numbers) and the screenshots, never by ear.

The installed `Data\VIDEO.VID` is the Russian (Buka) edition's: 33 entries, no NWCLogo / H3Intro / Testing, the tavern
only as `TAVERN.BIK`; `h3ab_ahd.vid` / `.snd` are empty. With the sound on (12 handles, 44100 Hz):
- Intro: 3DOLogo.smk (Smacker, 81 frames) played to its end; NWCLogo is missing, so the intro stops there (as the
  original's `videoPlay(28) && videoPlay(29)`).
- Main menu: MainMenu.mp3 (stream status 4, position growing ~16 KB/s, volume 76 = 127 * 6 / 10 at the volume
  setting 5) and the animated background Credits.smk (id 33, 12 frames, looping); the button clicks.
- New game (A Hard Journey, a random map, MissionImpossible, Aurora Project): the menu track fades out (9 steps) and
  the terrain track starts (Underground, Grass, Dirt); the environment loops start near objects (LoopLear, LoopMill,
  loopocea, LoopShrine, LoopFall: volumes 28 / 20 / 10 by ring); the town screens' music (Rampart, CstleTown,
  dungeon).
- Tavern (a random map's Dungeon town): `Tavern.bik` (Bink, 75 frames) plays in the window at (0x110, 0x68), about
  15 frames a second, looping (frames 1, 21, 47, 72, 23, 48, 74, ... at 1.7 s steps).
- A battle (a random map): battle05.wav, the terrain track fading, combat01; with auto combat the stacks' samples
  (trogmove looping, trogattk, itrgwnce, itrgkill, ballshot, ballwnce) on channel 3; the victory: the results
  window's `Win3.bik` and "Win Battle" played once (loop 1, status 2 at its end), then the map. The terrain track's
  return after the walk's event is connected since (doAdvCommand's walk arm) but was not rechecked by a battle.

## Not connected (follow-ups)

- The visits' and spells' own sounds where the ported logic marks `not ported: launchSample` (pickups, view world,
  the puzzle, the skeleton transformer, the chat sample): no hook carries them out of the logic yet.
- The campaign prologues / epilogues (`TCampaignBrief::MapTextStruct::play` 0x488fb0: video, speech, subtitles): the
  UI is not ported (`App::PlayPrologue` stays a stub).
- The window's activation (`WM_ACTIVATEAPP`: pauseSamples / resumeStream / resumeSamples / videoPause / videoResume)
  is in the platform's window procedure (`platform.*`, the GPU-output worker's files): not hooked.
- The hero's walk sample and the cursor sample set (getCursorSampleSet), `soundManager::musicPlaying` checks
  (view world).

## Fixes after a hand play test (2026-11-19)

- **The main menu's video in the wrong place.** openCampaignVideo is `videoOpen(33, 0, 0, 800, 600, 1, 0, 1)` in GOG
  Complete (the reference: 7 sites, e.g. GOG 0x4ee882), whose Credits.smk fills the screen. SoD 3.2 - the English exe
  HD Mod runs (`_HD3_Data\Heroes3.exe`, ENG 0x4eef02, ...) and the Russian `Heroes3.exe` - pushes y 0x172 (370) at
  the same seven sites: its Credits.smk is a 556 x 100 strip, the walking dead of the menu picture's lower left (an
  image match of the strip against the background puts it at (0, 370) exactly). The installed data are SoD's, so the strip
  was drawn over the top of the picture. Now `Av::CampaignVideoY` reads the Credits track's height in the archives: a
  track lower than the screen is SoD's and opens at y 370, else (Complete's) at 0 (`App::OpenCampaignVideo`, the three
  call sites). Also oldmain's loop now runs videoNextFrame / videoDrawCurrentFrame before GamSelBk.pcx, as the
  original's does.
- **The freeze when a building is built.** townManager::buildObj (homm3-decomp townmgr.cpp) plays `buildtwn.82M`
  with loadPlaySample, fizzles the building in and cycles its outline while the sample plays, and only then
  `waitEndSample(sample, -1)` and pollSound; the tavern's hire likewise (the wait after the fizzle). The port's screen
  host had one call `PlaySampleAndWait` before the fizzle: with sound, the whole sample (~2.4 s) passed on a still
  screen before the animation (silent before this branch: the wait was empty). `ScreenHost` now has
  `LoadPlaySample` / `WaitEndSample`, placed as the original's; the stand's host records the same "sample" call. Muted
  trace: the sample at t, the fizzle and outline 1.24 s, the wait for the rest 1.19 s.
- **playFramedVideo GOG 0x4ee1b0** moved into `h3::ui::menu::PlayFramedVideo` (the app calls it) and diff-tested by
  `Diff_MainMenuFramedVideo` (the image's function with the video calls trapped: random rounds of play, update
  patterns, keys, buttons, F4, the first run's flag; the screens, the video calls with videoOpen's arguments, the asks
  and the script's use compared). Its 23 open rows of `branch_gaps.csv` are all reached (a coverage pass of the test
  with H3_FULL: 23 of 23 blocks).
