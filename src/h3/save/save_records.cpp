#include "h3/save/save_records.h"

namespace h3::save::rec {

void EncodeArtifacts(const game::HeroArtifact* a, size_t n, uint8_t* out) {
    for (size_t i = 0; i < n; ++i) {
        ::h3::io::PutLe(out + i * kArtifactSize, a[i].id);
        ::h3::io::PutLe(out + i * kArtifactSize + 4, a[i].extra);
    }
}

void DecodeArtifacts(const uint8_t* in, size_t n, game::HeroArtifact* a) {
    for (size_t i = 0; i < n; ++i) {
        a[i].id = ::h3::io::GetLe<int32_t>(in + i * kArtifactSize);
        a[i].extra = ::h3::io::GetLe<int32_t>(in + i * kArtifactSize + 4);
    }
}

void EncodeShroudEntry(const map::ShroudEntry& e, uint8_t* out) {
    ::h3::io::PutLe(out + 0, e.x);
    ::h3::io::PutLe(out + 2, e.yz);
    ::h3::io::PutLe(out + 4, e.before);
    ::h3::io::PutLe(out + 6, e.after);
}

map::ShroudEntry DecodeShroudEntry(const uint8_t* in) {
    map::ShroudEntry e;
    e.x = ::h3::io::GetLe<uint16_t>(in + 0);
    e.yz = ::h3::io::GetLe<uint16_t>(in + 2);
    e.before = ::h3::io::GetLe<uint16_t>(in + 4);
    e.after = ::h3::io::GetLe<uint16_t>(in + 6);
    return e;
}

void EncodeSeerHutReward(const map::SeerHut& h, uint8_t* out) {
    ::h3::io::PutLe(out + 0, h.rewardType);
    ::h3::io::PutLe(out + 4, h.reward);
    ::h3::io::PutLe(out + 8, h.reward2);
}

void DecodeSeerHutReward(const uint8_t* in, map::SeerHut& h) {
    h.rewardType = ::h3::io::GetLe<int32_t>(in + 0);
    h.reward = ::h3::io::GetLe<int32_t>(in + 4);
    h.reward2 = ::h3::io::GetLe<int32_t>(in + 8);
}

int32_t WriteBlock(SaveFile& f, const std::vector<uint8_t>& bytes) {
    static const uint8_t kEmpty = 0;
    return f.Write(bytes.empty() ? &kEmpty : bytes.data(), int32_t(bytes.size()));
}

int32_t WriteArtifacts(SaveFile& f, const game::HeroArtifact* a, size_t n) {
    std::vector<uint8_t> bytes(n * kArtifactSize);
    EncodeArtifacts(a, n, bytes.data());
    return WriteBlock(f, bytes);
}

}  // namespace h3::save::rec
