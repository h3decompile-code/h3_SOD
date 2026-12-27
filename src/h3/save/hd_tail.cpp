#include "h3/save/hd_tail.h"

#include <cstring>
#include <iterator>
#include <optional>

#include "h3/io/le.h"

namespace h3::save {
namespace {

// wzx_HW's chunk: a dword with the number of blocks in its low 24 bits, then that many of these blocks.
constexpr uint32_t kHwBlockSizes[] = {8, 8, 32, 4, 4, 4, 4, 2, 192, 3840, 4};
constexpr uint32_t kHwCountMask = 0xffffff;
// HD+'s tail: the magic, HD's version, the timer's type (0 in a single-player game); with a timer its settings; the
// timer's "wait" option, the local player, the number of marks, the marks.
constexpr char kMagic[4] = {'H', 'D', '3', '\0'};
constexpr uint32_t kOldestVersion = 0x339320;      // an older tail is not read
constexpr uint32_t kFourTimersVersion = 0x3d09dc;  // from here a fourth timer dword
constexpr size_t kTimerDwords = 3, kPlayerClocks = 8 * sizeof(uint32_t);
constexpr uint32_t kOwnVersion = 5600000;  // written in a tail of our own: any version HD reads

struct Place {
    size_t begin = 0;   // the tail
    size_t player = 0;  // its local player, then the number of marks and the marks
    size_t end = 0;     // behind the marks
};

std::optional<size_t> HwChunkSize(const std::vector<uint8_t>& b) {
    if (b.size() < sizeof(uint32_t)) return std::nullopt;
    const uint32_t blocks = io::GetLe<uint32_t>(b.data()) & kHwCountMask;
    if (blocks > std::size(kHwBlockSizes)) return std::nullopt;
    size_t size = sizeof(uint32_t);
    for (uint32_t i = 0; i < blocks; ++i) size += kHwBlockSizes[i];
    return size <= b.size() ? std::optional<size_t>(size) : std::nullopt;
}

std::optional<Place> TailAt(const std::vector<uint8_t>& b, size_t at) {
    Place p;
    p.begin = at;
    const auto has = [&b, &at](size_t n) { return b.size() - at >= n; };
    if (at > b.size() || !has(sizeof kMagic + sizeof(uint32_t) + 1)) return std::nullopt;
    if (_strnicmp(reinterpret_cast<const char*>(b.data() + at), kMagic, sizeof kMagic - 1) != 0) return std::nullopt;
    const uint32_t version = io::GetLe<uint32_t>(b.data() + at + sizeof kMagic);
    if (version < kOldestVersion) return std::nullopt;
    at += sizeof kMagic + sizeof version;
    const uint8_t timer = b[at++];
    if (timer != 0) {
        const size_t settings =
            (kTimerDwords + (version >= kFourTimersVersion ? 1 : 0)) * sizeof(uint32_t) + kPlayerClocks;
        if (!has(settings)) return std::nullopt;
        at += settings;
    }
    if (!has(sizeof(uint32_t) + 1 + sizeof(uint32_t))) return std::nullopt;
    at += sizeof(uint32_t);
    p.player = at++;
    const uint32_t count = io::GetLe<uint32_t>(b.data() + at);
    at += sizeof count;
    if (!has(count)) return std::nullopt;
    p.end = at + count;
    return p;
}

std::optional<Place> FindTail(const std::vector<uint8_t>& foreign) {
    // Behind wzx_HW's chunk; at the start in a save of an HD without it.
    if (const std::optional<size_t> chunk = HwChunkSize(foreign))
        if (const std::optional<Place> p = TailAt(foreign, *chunk)) return p;
    return TailAt(foreign, 0);
}

void PutMarks(std::vector<uint8_t>& out, uint8_t localPlayer, const std::vector<uint8_t>& marks) {
    uint8_t count[sizeof(uint32_t)];
    io::PutLe(count, uint32_t(marks.size()));
    out.push_back(localPlayer);
    out.insert(out.end(), std::begin(count), std::end(count));
    out.insert(out.end(), marks.begin(), marks.end());
}

}  // namespace

std::vector<uint8_t> ReadHdMarks(const std::vector<uint8_t>& foreign) {
    const std::optional<Place> p = FindTail(foreign);
    if (!p) return {};
    return {foreign.begin() + ptrdiff_t(p->player + 1 + sizeof(uint32_t)), foreign.begin() + ptrdiff_t(p->end)};
}

std::vector<uint8_t> WriteHdMarks(const std::vector<uint8_t>& foreign, const std::vector<uint8_t>& marks,
                                  uint8_t localPlayer) {
    std::vector<uint8_t> out;
    if (const std::optional<Place> p = FindTail(foreign)) {
        out.assign(foreign.begin(), foreign.begin() + ptrdiff_t(p->player));
        PutMarks(out, localPlayer, marks);
        out.insert(out.end(), foreign.begin() + ptrdiff_t(p->end), foreign.end());
        return out;
    }
    if (foreign.empty()) {
        out.assign(sizeof(uint32_t), 0);
    } else {
        const std::optional<size_t> chunk = HwChunkSize(foreign);
        if (!chunk || *chunk != foreign.size()) return foreign;
        out = foreign;
    }
    uint8_t version[sizeof(uint32_t)];
    io::PutLe(version, kOwnVersion);
    out.insert(out.end(), std::begin(kMagic), std::end(kMagic));
    out.insert(out.end(), std::begin(version), std::end(version));
    out.insert(out.end(), 1 + sizeof(uint32_t), uint8_t(0));  // no timer, no "wait"
    PutMarks(out, localPlayer, marks);
    return out;
}

}  // namespace h3::save
