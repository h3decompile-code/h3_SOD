#include "h3/ui/menu/map_text_play.h"

#include <cstring>
#include <memory>

#include "h3/av/video.h"
#include "h3/res/font.h"
#include "h3/ui/bitmap16.h"
#include "h3/ui/input.h"
#include "h3/ui/layout.h"
#include "h3/ui/menu/campaign_brief.h"
#include "h3/ui/window.h"
#include "h3/ui/screens/screen.h"

namespace h3::ui::menu {

namespace {

// g_campaignVideoIds GOG 0x63d734: the scenario's video (MapTextStruct::m_video) to the video table's id.
constexpr int32_t kVideoIds[kCampaignVideoCount] = {
    38,  39,  40,  45,  46,  47,  41,  42,  43,  48,  49,  50,  51,  55,  62,  56,  57,  58,  52,  53,  54,
    59,  60,  61,  64,  65,  66,  67,  68,  69,  70,  71,  72,  73,  74,  75,  76,  77,  78,  79,  80,  81,
    82,  83,  84,  85,  86,  87,  88,  89,  90,  91,  92,  93,  94,  95,  96,  102, 103, 104, 105, 106, 107,
    113, 114, 115, 116, 117, 97,  98,  99,  100, 101, 108, 109, 110, 111, 112, 118, 119, 120, 121, 122, 136,
    137, 138, 139, 140, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132, 133, 134, 135};
// g_campaignVideoSounds GOG 0x675be8: the video's speech sample.
const char* const kVideoSounds[kCampaignVideoCount] = {
    "g1a",     "g1b",     "g1c",     "e1a",     "e1b",     "e1c",     "n1a",     "n1b",     "n1c_d",   "g2a",
    "g2b",     "g2c",     "g2d",     "e2a",     "e2Ae",    "e2b",     "e2c",     "e2d",     "g3a",     "g3b",
    "g3c",     "s1a",     "s1b",     "s1c",     "ABvoAB1", "ABvoAB2", "ABvoAB3", "ABvoAB4", "ABvoAB5", "ABvoAB6",
    "ABvoAB7", "ABvoAB8", "ABvoAB9", "ABvoDB1", "ABvoDB2", "ABvoDB3", "ABvoDB4", "ABvoDB5", "ABvoDS1", "ABvoDS2",
    "ABvoDS3", "ABvoDS4", "ABvoDS5", "ABvoFL1", "ABvoFL2", "ABvoFL3", "ABvoFL4", "ABvoFL5", "ABvoFW1", "ABvoFW2",
    "ABvoFW3", "ABvoFW4", "ABvoFW5", "ABvoPF1", "ABvoPF2", "ABvoPF3", "ABvoPF4", "H3x2BBa", "H3x2BBb", "H3x2BBc",
    "H3x2BBd", "H3x2BBe", "H3x2BBf", "H3x2ELa", "H3x2ELb", "H3x2ELc", "H3x2ELd", "H3x2ELe", "H3x2HSa", "H3x2HSb",
    "H3x2HSc", "H3x2HSd", "H3x2HSe", "H3x2NBa", "H3x2NBb", "H3x2NBc", "H3x2NBd", "H3x2NBe", "H3x2RNa", "H3x2RNb",
    "H3x2RNc", "H3x2RNd", "H3x2RNe", "H3x2SPa", "H3x2SPb", "H3x2SPc", "H3x2SPd", "H3x2SPe", "H3x2UAa", "H3x2UAb",
    "H3x2UAc", "H3x2UAd", "H3x2UAe", "H3x2UAf", "H3x2UAg", "H3x2UAh", "H3x2UAi", "H3x2UAj", "H3x2UAk", "H3x2UAl",
    "H3x2UAm"};

// customcampaign.cpp's constants.
constexpr int32_t kVideoLowered = 0x11, kVideoFirstLowered = 0x18, kVideoRaised = 0x45, kVideoLoweredY = 100;
constexpr int32_t kVideoNoFade = 100;
constexpr int kSubtitleWidth = 0x260, kSubtitleHeight = 0x52, kSubtitleX = 0x60, kSubtitleY = 0x1fe;
constexpr int kSubtitleScrollMargin = 0x4d, kSubtitleColor = 0x11f;
constexpr uint32_t kScrollInterval = 0x8e;
constexpr int32_t kLingerMs = 3000, kVideoLingerMs = 5000;
constexpr int32_t kNoSpeechCampaign = 20;      // SCampaign::PRE36_CAMPAIGN_REMAP_TARGET
constexpr int32_t kStreamPlaying = 4;          // AIL_STREAM_PLAYING

// A video byte past the 101 entries (oor-recheck-game): the original's g_campaignVideoIds[m_video] (.rdata) and, unless
// the campaign is 20, g_campaignVideoSounds[m_video] (the .data words after the table: the names' own bytes, never
// written) and the byte it points to. Bytes 101..255 give ids 0, 1 and code / data words, and speech pointers into the
// read-only sections (".rdata" or ".rsrc" bytes, some of them an empty name: no speech, GOG 0x489099) or past the
// image. false: not reproduced - an id outside g_videoDescriptors' 141 entries (videoOpen reads past them), a speech
// pointer outside the read-only sections (outside the image the original reads unknown memory: unmapped, it faults at
// `cmp byte [edi],0` 0x489094; inside a writable section it reads what the running exe holds there).
bool PastTableVideo(const MapTextPlayState& s, int32_t video, int32_t& id, std::string& speech) {
    if (!s.exe) return false;
    const uint8_t* p = s.exe->AtConstant(s.exeData.videoIds + uint32_t(video) * 4, 4);
    if (!p) return false;
    std::memcpy(&id, p, 4);
    if (id < 0 || id >= av::kVideoDescriptors) return false;
    if (s.currentCampaign == kNoSpeechCampaign) return true;
    const uint8_t* q = s.exe->At(s.exeData.videoSounds + uint32_t(video) * 4, 4);
    if (!q) return false;
    uint32_t name = 0;
    std::memcpy(&name, q, 4);
    return s.exe->ReadOnlyString(name, speech);
}

}  // namespace

// An audio byte past the 49 music cues (QR1-T7: the h3c's u8, 49..255; never -1): the original's
// g_campaignMusicTraits[audio].m_name - the .data dwords after the cues (static: g_campaignMusicTraits itself, then
// other initialized data). A 0 plays no music (null, as the original's `music` stays 0); a pointer to read-only or
// initialized data names the MP3 startMP3 gets. false: not reproduced - .bss, memory outside the image, or a name that
// runs into a cue's m_track (CmpMusic.txt's heap text set at the start).
bool PastTableMusic(const MapTextPlayState& s, int32_t audio, std::string& name, bool& null) {
    constexpr uint32_t kCueSize = 8, kNameSize = 4;
    constexpr size_t kCueCount = 49;
    if (!s.exe || s.musicCount != kCueCount) return false;
    const uint8_t* q = s.exe->At(s.exeData.musicCues + uint32_t(audio) * kCueSize, 4);
    if (!q) return false;
    uint32_t p = 0;
    std::memcpy(&p, q, 4);
    null = p == 0;
    if (null) return true;
    const uint32_t begin = s.exeData.musicCues, end = begin + uint32_t(kCueCount) * kCueSize;
    if (p >= begin && p < end) {  // inside the cues: only a name that ends within its own static m_name dword
        const uint32_t inCue = (p - begin) % kCueSize;
        if (inCue >= kNameSize) return false;
        const uint8_t* b = s.exe->At(p, kNameSize - inCue);
        if (!b) return false;
        for (uint32_t k = 0; k < kNameSize - inCue; ++k)
            if (!b[k]) {
                name.assign(reinterpret_cast<const char*>(b), k);
                return true;
            }
        return false;
    }
    if (s.exe->ReadOnlyString(p, name)) return true;
    if (!s.exe->At(p, 1)) return false;
    name = s.exe->CString(p);
    return true;
}

int32_t CampaignVideoId(int32_t video) { return video >= 0 && video < kCampaignVideoCount ? kVideoIds[video] : -1; }
const char* CampaignVideoSound(int32_t video) {
    return video >= 0 && video < kCampaignVideoCount ? kVideoSounds[video] : nullptr;
}

// MapTextStruct::play GOG 0x488fb0 (see the header). The clock (GameTime::get GOG 0x4f82e0) is read where and as often
// as the original reads it.
bool PlayMapText(MenuWorld& w, MapTextPlayHost& host, const MapTextPlayState& s, const campaign::MapText& t) {
    const int32_t video = t.video;
    if (video < 0) return true;
    int32_t videoId = 0;
    std::string pastSpeech;  // the speech name read past the table
    if (video < kCampaignVideoCount) videoId = kVideoIds[video];
    else if (!PastTableVideo(s, video, videoId, pastSpeech)) return false;
    std::string pastMusic;  // the music name read past the cues
    bool pastMusicNull = false;
    const bool musicPast = t.audio != -1 && (!s.music || t.audio < 0 || size_t(t.audio) >= s.musicCount);
    if (musicPast && (t.audio < 0 || !s.music || !PastTableMusic(s, t.audio, pastMusic, pastMusicNull)))
        return false;  // g_campaignMusicTraits[m_audio] read outside what is known
    Ui& ui = *w.screens->ui;
    const WindowManager::CentredScope centred(*ui.wm);  // the briefing below it may stand off the centre
    // HD.UI.HiRezCore: HiHook 0x488af0 (HD_SOD 0x010138b0): HD's frame first, the briefing's shadow again at the end.
    const bool hdFrame = ui.wm->HdFrame(false);
    res::Font* font = ui.GetFont("bigfont.fnt");  // g_bigFont GOG 0x698a10
    if (!font) return false;
    font->SetSignedIndex(ui.signedFontIndex);

    int videoY = 0;
    if (video == kVideoLowered || (video >= kVideoFirstLowered && video != kVideoRaised)) videoY = kVideoLoweredY;
    w.Screens().VideoOpen(videoId, 0, videoY, 0, 0, video != kVideoNoFade, 0, 1);  // videoOpen GOG 0x597570

    bool finished = false, speechStarted = false, mp3Started = false;
    const int32_t savedVolume = *s.musicVolume;
    uint32_t nextScroll = ui.Time() + kScrollInterval;
    const int fontHeight = uint8_t(font->Height());
    bool hung = false;
    int textHeight = font->LineCount(t.subtitles.c_str(), kSubtitleWidth, &hung) * fontHeight;  // font::LineLength
    if (hung) {
        ui.Dispose(font);
        w.Screens().VideoClose();
        return false;
    }
    std::unique_ptr<Bitmap16> strip;
    int scrollY = 0;
    int scrollDelay = fontHeight;
    bool videoDone = false, redraw = true;
    const char* music = nullptr;
    const char* speechName = nullptr;
    if (s.currentCampaign != kNoSpeechCampaign) {
        speechName = video < kCampaignVideoCount ? kVideoSounds[video] : pastSpeech.c_str();
        if (!*speechName) speechName = nullptr;  // GOG 0x489099
    }
    if (t.audio != -1)
        music = !musicPast ? s.music[size_t(t.audio)].c_str() : pastMusicNull ? nullptr : pastMusic.c_str();

    ui.Screen().FillRect(0, 0, 800, 600, 0);  // Bitmap16Bit::FillRect GOG 0x44e4c0
    if (!t.subtitles.empty() && (s.videoSubtitles || !speechName)) {
        if (textHeight < kSubtitleHeight) textHeight = kSubtitleHeight;
        strip = std::make_unique<Bitmap16>(kSubtitleWidth, textHeight + fontHeight);  // Bitmap16Bit GOG 0x44df70
        strip->FillRect(0, 0, strip->Width(), strip->Height(), 0);
        const res::TextSurface surface = strip->Text();
        bool notReproduced = false;
        font->DrawBoundedString(t.subtitles.c_str(), surface, 0, 0, strip->Width(), strip->Height(), kSubtitleColor,
                                res::kAlignCenter, -1, &hung, &notReproduced);  // font::DrawBoundedString GOG 0x4b5490
        if (hung || notReproduced) ++ui.textNotReproduced;
    }
    void* const speech = speechName ? host.GetSample(speechName) : nullptr;
    ui.input->Flush();                    // inputManager::flush GOG 0x4ec570
    ui.wm->UpdateScreen(0, 0, 800, 600);  // heroWindowManager::updateScreen GOG 0x602bd0

    bool textDone;
    uint32_t textEnd = 0;
    if (strip) {
        textDone = false;
    } else {
        textDone = true;
        textEnd = ui.Time();
    }
    bool speechDone;
    uint32_t speechEnd = 0;
    if (!speech) {
        speechDone = true;
    } else {
        speechDone = false;
        speechEnd = ui.Time();
    }
    uint32_t videoEnd = 0;
    if (!host.VideoOpened()) {
        videoDone = true;
        videoEnd = ui.Time();
    }

    Bitmap16& screen = ui.Screen();
    for (;;) {
        host.PollSound();
        ui.host->ProcessWindowsMessage();  // process1WindowsMessage GOG 0x4f7fb0
        if (w.host->VideoNeedsUpdate()) w.host->VideoDrawRects();

        if (int32_t(ui.Time() - nextScroll) >= 0) {  // GameTime::isPast
            if (strip) {
                if (redraw) {
                    if (scrollDelay) --scrollDelay;
                    else if (scrollY < textHeight - kSubtitleScrollMargin) ++scrollY;
                }
                // The original clears the window's rectangle of the strip, not of the screen (see the header).
                strip->FillRect(kSubtitleX, kSubtitleY, kSubtitleWidth, kSubtitleHeight, 0);
                if (scrollDelay) {
                    strip->Draw(0, 0, kSubtitleWidth, kSubtitleHeight - scrollDelay, screen, kSubtitleX,
                                kSubtitleY + scrollDelay, false);
                } else {
                    if (scrollY >= textHeight - kSubtitleHeight) {
                        if (!textDone) textEnd = ui.Time();
                        textDone = true;
                    }
                    strip->Draw(0, scrollY, kSubtitleWidth, kSubtitleHeight, screen, kSubtitleX, kSubtitleY, false);
                }
                if (redraw) {
                    ui.wm->UpdateScreen(kSubtitleX, kSubtitleY, kSubtitleWidth, kSubtitleHeight);
                    redraw = false;
                }
            }
            if (!speechStarted && (mp3Started || t.audio == -1) && speech) {
                host.MemorySample(speech);
                speechStarted = true;
            } else if (mp3Started) {
                if (speech && !speechDone) {
                    speechDone = host.SampleStatus(speech) == 0;  // getSampleInfo(handle, 4: the status)
                    if (speechDone) speechEnd = ui.Time();
                }
            } else if (music && host.StreamStatus() != kStreamPlaying) {
                *s.musicVolume /= 2;
                host.StartMp3(music);
                mp3Started = true;
            }
            if (s.videoSubtitles) redraw = true;
            if (!videoDone && !host.VideoRunning()) {
                videoDone = true;
                videoEnd = ui.Time();
            }
            nextScroll = ui.Time() + kScrollInterval;
            // GameTime::elapsedSince: a signed difference.
            if (speechDone && int32_t(ui.Time() - speechEnd) >= kLingerMs && textDone &&
                int32_t(ui.Time() - textEnd) >= kLingerMs && videoDone && int32_t(ui.Time() - videoEnd) >= kVideoLingerMs)
                finished = true;
        }

        const Message msg = ui.input->GetEvent();  // inputManager::getEvent GOG 0x4ec590
        if (msg.id == kMsgKeyDown && msg.codeX != kKeyF4) break;
        if (msg.id == kMsgLeftDown || msg.id == kMsgRightDown) break;
        if (finished) break;
    }

    if (speech) {
        host.StopSample(speech);
        host.DisposeSample(speech);
    }
    strip.reset();
    *s.musicVolume = savedVolume;
    w.Screens().VideoClose();  // videoClose GOG 0x5975f0
    ui.Dispose(font);
    if (hdFrame) ui.wm->HdShadow(Layout().GuildX(), Layout().GuildY(), CampaignBrief::kHdWidth, CampaignBrief::kHdHeight);
    return true;
}

}  // namespace h3::ui::menu
