#pragma once
// BINKSUMMARY (bink.h; the fields oldmain's Bink speed test reads): BinkGetSummary's target, g_binkSummary 0x694ce8.
// Shared by both sound and video backends (app/av_dlls.h on x86, app/av_own.h on x64).
#include <cstdint>

namespace app {

struct BinkSummary {
    uint32_t width, height, totalTime, fileFrameRate, fileFrameRateDiv, frameRate, frameRateDiv, totalOpenTime,
        totalFrames, totalPlayedFrames, skippedFrames, soundSkips, totalBlitTime, totalReadTime, totalDecompTime,
        totalBackReadTime, totalReadSpeed, slowestFrameTime, slowest2FrameTime, slowestFrameNum, slowest2FrameNum,
        averageDataRate, averageFrameSize, highestMemAmount, totalIOMemory, highestIOUsed, highest1SecRate,
        highest1SecFrame;
};

}  // namespace app
