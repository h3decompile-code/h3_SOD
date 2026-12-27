#include "app/host_effects.h"

#include <cctype>

namespace app::fx {

namespace {

std::string Name(const char* name) {
    if (!name) return "(null)";
    std::string s = name;
    for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string N(int32_t v) { return std::to_string(v); }

}  // namespace

std::string StartMp3(const char* name, int32_t loopCount, int32_t stopSamples) {
    return "music startMP3 " + Name(name) + " loop " + N(loopCount) + " stop " + N(stopSamples != 0);
}
std::string LaunchSample(const char* name, int32_t maxTime, int32_t channel) {
    return "sample launchSample " + Name(name) + " time " + N(maxTime) + " channel " + N(channel);
}
std::string LoadPlaySample(const char* name) { return "sample loadPlaySample " + Name(name); }
std::string MemorySample(const char* name, int32_t channel, int32_t volume, int32_t looping) {
    // The sample resource's name as resource::Name keeps it (char[13]: 12 characters - "LoopShrin.wav" is
    // "loopshrin.wa" in the original's record).
    constexpr size_t kResourceNameLength = 12;
    return "sample memorySample " + Name(name).substr(0, kResourceNameLength) + " channel " + N(channel) + " volume " + N(volume) + " loop " +
           N(looping);
}
std::string StopAllSamples(int32_t stopMusicToo) { return "sample stopAllSamples " + N(stopMusicToo != 0); }
std::string StopMp3() { return "music stopMP3"; }
std::string ResumeStream() { return "music resumeStream"; }
std::string VideoPlay(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h) {
    return "video videoPlay " + N(id) + " at " + N(x) + "," + N(y) + " size " + N(w) + "," + N(h);
}
std::string VideoOpen(int32_t id, int32_t x, int32_t y, int32_t w, int32_t h, int32_t loop) {
    return "video videoOpen " + N(id) + " at " + N(x) + "," + N(y) + " size " + N(w) + "," + N(h) + " loop " + N(loop);
}
std::string VideoRestart() { return "video videoRestart"; }
std::string CombatOpenWidgetStatus(int32_t id, int32_t status) {
    return "widget combatOpen " + N(id) + " status " + N(status);
}
std::string Kind(const std::string& record) { return record.substr(0, record.find(' ')); }

}  // namespace app::fx
