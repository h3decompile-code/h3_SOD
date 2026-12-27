#pragma once
// Host effects (parity P2, re/notes/parity-p2.md): every sound, music and video request the game makes, written as the
// original's soundManager / smackmgr entry receives it. h3_game's App records its requests here (App::onHostEffect)
// before the playback host (app/av.h) is asked - with or without one, so the headless App of the end-to-end stand
// records what a window with sound would play; the stand traps the image's entries and writes them with the same
// functions, so the two records compare line by line. Names are lowercased (the archives' lookups ignore case).
#include <cstdint>
#include <string>

namespace app::fx {

// soundManager::startMP3(name, loopCount, stopSamples) GOG 0x59acb0.
std::string StartMp3(const char* name, int32_t loopCount, int32_t stopSamples);
// launchSample(name, maxTime, channel) GOG 0x59a590.
std::string LaunchSample(const char* name, int32_t maxTime, int32_t channel);
// loadPlaySample(name) GOG 0x59a470.
std::string LoadPlaySample(const char* name);
// soundManager::memorySample(sample) GOG 0x59a210: the sample's name, channel range (memCindex), volume and loop
// count as the caller set them.
std::string MemorySample(const char* name, int32_t channel, int32_t volume, int32_t looping);
// soundManager::stopAllSamples(stopMusicToo) GOG 0x599d90.
std::string StopAllSamples(int32_t stopMusicToo);
// soundManager::stopMP3() GOG 0x59b010.
std::string StopMp3();
std::string ResumeStream();
// videoPlay(id, x, y, w, h) GOG 0x5972d0 (blocking).
std::string VideoPlay(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h);
// videoOpen(id, x, y, w, h, loop, autoDraw, advance) GOG 0x597570.
std::string VideoOpen(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h, int32_t loop);
// videoRestart() GOG 0x597900: the menu video restarted after a window closes (DI-Q7-9).
std::string VideoRestart();

// combatManager::open's widgetSetStatus(id, status) GOG 0x462ed0..0x462efa (H-4): the wait and placement-done buttons
// dimmed for a placing side that is not a local human. Recorded with the host effects because the computer's
// placement clears them again before the first frame the stand captures.
std::string CombatOpenWidgetStatus(int32_t id, int32_t status);

// The record's kind (its first word): "sample", "music" or "video" ("silent" before a sample requested while
// soundManager::m_playSounds is 0: the recorder adds it).
std::string Kind(const std::string& record);

}  // namespace app::fx
