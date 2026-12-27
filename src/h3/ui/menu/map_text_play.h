#pragma once
// TCampaignBrief::MapTextStruct::play GOG 0x488fb0 (customcampaign.cpp): a campaign scenario's prologue or epilogue.
// The Smacker video (g_campaignVideoIds[video]; lowered by 100 px for some), its speech sample, the CmpMusic track at
// half the music volume and the subtitles, drawn into a 608-pixel strip in bigfont and scrolled one pixel per
// 142 ms tick in the 608 x 82 window at (96, 510). It ends on a key other than F4, a button press, or 3 s after the
// speech and the text and 5 s after the video ended.
//
// The original's quirk kept: every tick it clears (96, 510, 608, 82) of the strip itself (not of the screen), so the
// subtitles of a long text lose the part of the strip below row 510 from the second tick on.
//
// The decisions are the port's; the sound and the video are the host's (the original's soundManager, smackmgr and
// Miles calls): MapTextPlayHost. The fake clock, the video's state and the samples are the diff test's
// (tests/difftest/diff_map_text_play.cpp).
#include <cstdint>
#include <string>

#include "h3/campaign/campaign_file.h"
#include "h3/res/exe_image.h"
#include "h3/ui/menu/main_menu.h"

namespace h3::ui::menu {

// The original's calls the loop makes besides the window system's (ScreenHost's VideoOpen / VideoClose, MenuHost's
// VideoNeedsUpdate / VideoDrawRects, the UI host's clock and messages).
class MapTextPlayHost {
public:
    virtual ~MapTextPlayHost() = default;
    virtual void PollSound() = 0;  // pollSound GOG 0x4ed490
    // SmackManager::g_playingSmack: m_smack2 (+4, GOG 0x69fdfc: the video was opened) and m_smack (GOG 0x69fdf8: it
    // still plays).
    virtual bool VideoOpened() = 0;
    virtual bool VideoRunning() = 0;
    // ResourceManager::GetSample GOG 0x55c720 (null: none), soundManager::memorySample GOG 0x59a210,
    // getSampleInfo(handle, 4) GOG 0x59a030 (0: the sample ended), stopSample GOG 0x599e80, the resource's dispose
    // (vtable slot 1).
    virtual void* GetSample(const char* name) = 0;
    virtual void MemorySample(void* sample) = 0;
    virtual int32_t SampleStatus(void* sample) = 0;
    virtual void StopSample(void* sample) = 0;
    virtual void DisposeSample(void* sample) = 0;
    // AIL_stream_status(g_mp3Stream) (4: AIL_STREAM_PLAYING) and soundManager::startMP3(name, 0, 1) GOG 0x59acb0.
    virtual int32_t StreamStatus() = 0;
    virtual void StartMp3(const char* name) = 0;
};

// The exe's tables play indexes by the file's video and audio bytes without a check (ENG addresses; GOG translated,
// RUS by Rus()): g_campaignVideoIds (i32[101], .rdata), g_campaignVideoSounds (const char*[101], .data; the names
// follow it) and g_campaignMusicCues (the 49 eight-byte {m_name, m_track} rows g_campaignMusicTraits points to, .data).
struct MapTextExeData {
    uint32_t videoIds = 0x63d734;
    uint32_t videoSounds = 0x675be8;
    uint32_t musicCues = 0x66c090;
    static MapTextExeData Rus() { return {0x63c714, 0x674c08, 0x66b0b0}; }
};

struct MapTextPlayState {
    int32_t* musicVolume = nullptr;  // g_config.m_musicVolume 0x698760 (halved while the track plays, restored)
    bool videoSubtitles = false;     // g_config.m_videoSubtitles 0x698780
    int32_t currentCampaign = 0;     // game +0x1f45c m_campaign.m_currentCampaign (20: no speech)
    const std::string* music = nullptr;  // g_campaignMusicTraits' names (CmpMusic.txt)
    size_t musicCount = 0;
    // The exe for a video byte past the 101 entries (a hacked campaign file: 0..255): the original reads the
    // tables' neighbours. Without it such a video is refused.
    const res::ExeImage* exe = nullptr;
    MapTextExeData exeData;
};

// The music name an audio byte past the 49 cues reads (QR1-T7; map_text_play.cpp): true with `name`, or `null` for a
// 0 dword (no music); false: not reproduced.
bool PastTableMusic(const MapTextPlayState& s, int32_t audio, std::string& name, bool& null);

// MapTextStruct::play GOG 0x488fb0. false: not reproduced (a music index past the cues whose name is unknown, a
// subtitle the font cannot draw: the original reads the heap or hangs; a video byte past the tables whose read the
// original faults on or takes from memory the running exe writes - see PastTableVideo); nothing was played then unless
// `started`.
bool PlayMapText(MenuWorld& w, MapTextPlayHost& host, const MapTextPlayState& s, const campaign::MapText& t);

// The tables of the exe the loop reads (customcampaign.cpp): g_campaignVideoIds GOG 0x63d734 and
// g_campaignVideoSounds GOG 0x675be8, 101 entries each.
constexpr int kCampaignVideoCount = 101;
int32_t CampaignVideoId(int32_t video);
const char* CampaignVideoSound(int32_t video);

}  // namespace h3::ui::menu
