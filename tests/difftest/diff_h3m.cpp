// Diff tests of .h3m map reading (h3/map/*, spec re/notes/h3m.md). The original reads through TAbstractFile; our
// MapFile has the same vtable shape (slot 1 = read), so each side gets its own MemoryMapFile with the same bytes.
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <map>
#include <random>
#include <string>
#include <vector>

#include <filesystem>
#include <fstream>

#include "difftest/h3m_objects_stand.h"
#include "difftest/h3m_stand.h"
#include "difftest/ref_image.h"
#include "difftest/throw_catch.h"
#include "h3/map/h3m_header.h"
#include "h3/map/h3m_map.h"
#include "h3/map/h3m_scenario.h"
#include "h3/map/h3m_io.h"
#include "h3/mod/options.h"
#include "h3/res/gzip.h"
#include "h3/res/loader.h"
#include "test.h"

using namespace h3::map;
using namespace h3mtest;

namespace {

// std::string of VC6: {u8 allocator; char* ptr; u32 length; u32 reserved}; all zeros is a valid empty string.
struct VcString {
    uint8_t alloc = 0;
    uint8_t pad[3] = {};
    char* ptr = nullptr;
    uint32_t len = 0;
    uint32_t res = 0;
    std::string Get() const { return ptr ? std::string(ptr, len) : std::string(); }
};
static_assert(sizeof(VcString) == 16, "VcString");

std::vector<uint8_t> WithLen(uint32_t len, const std::vector<uint8_t>& body) {
    std::vector<uint8_t> v(4);
    std::memcpy(v.data(), &len, 4);
    v.insert(v.end(), body.begin(), body.end());
    return v;
}
}  // namespace

TEST(Diff_H3m_Strings) {
    std::mt19937 rng(91);
    auto bytes = [&](size_t n, bool zeros) {
        std::vector<uint8_t> v(n);
        for (auto& b : v) b = uint8_t(zeros && rng() % 7 == 0 ? 0 : 1 + rng() % 255);
        return v;
    };
    struct Case {
        std::vector<uint8_t> data;
        size_t failAt;
        std::string what;
    };
    std::vector<Case> cases;
    const uint32_t kLens[] = {0, 1, 5, 12, 0x200, 0x201, 0xFFFE, 0xFFFF, 0x10000, 0x7FFFFFFF, 0x80000000u, 0xFFFFFFFFu};
    for (uint32_t len : kLens) {
        const size_t body = len <= 0x10000 ? len : 8;
        cases.push_back({WithLen(len, bytes(body, true)), SIZE_MAX, "len " + std::to_string(len)});
        if (len > 1 && len <= 0x10000) {
            cases.push_back({WithLen(len, bytes(len / 2, false)), SIZE_MAX, "cut, len " + std::to_string(len)});
            cases.push_back({WithLen(len, bytes(len, false)), 4 + len / 2, "error mid-body, len " + std::to_string(len)});
        }
    }
    cases.push_back({{0x05, 0x00}, SIZE_MAX, "cut length"});
    cases.push_back({WithLen(8, bytes(8, false)), 2, "error inside the length"});
    for (int i = 0; i < 200; ++i) {
        const uint32_t len = rng() % 40;
        cases.push_back({WithLen(len, bytes(len, true)), SIZE_MAX, "random " + std::to_string(i)});
    }

    int bad = 0, n = 0;
    for (const Case& c : cases) {
        // readString
        {
            MemoryMapFile theirsFile(c.data, c.failAt), oursFile(c.data, c.failAt);
            std::string s;
            bool undefined = false;
            const int ours = ReadString(oursFile, s, &undefined);
            // Ours first: a length the image cannot allocate with SoD_SP's direct write (malloc fails, memset faults)
            // is undefined and not given to the image.
            if (undefined && h3::mod::SodSpLoaded()) continue;
            VcString vs;
            const int theirs = ref::CallFast<int>(a::kReadString, static_cast<MapFile*>(&theirsFile), static_cast<void*>(&vs));
            ++n;
            if (!undefined && (theirs != ours || vs.Get() != s || theirsFile.Position() != oursFile.Position()) && bad++ < 5)
                test::Fail(__FILE__, __LINE__, "readString, " + c.what + ": " + std::to_string(theirs) + " vs " + std::to_string(ours));
        }
        // readLengthPrefixedString: only whole reads (on a short read the original copies stale stack bytes) and
        // lengths below 0xFFFFFFFF (that one throws std::length_error in the image).
        uint32_t len = 0;
        if (c.data.size() >= 4) std::memcpy(&len, c.data.data(), 4);
        if (c.data.size() >= 4 && len != 0xFFFFFFFFu && size_t(len) + 4 <= c.data.size() && c.failAt == SIZE_MAX) {
            MemoryMapFile theirsFile(c.data, c.failAt), oursFile(c.data, c.failAt);
            VcString vs;
            ref::CallFast<void*>(a::kReadLenString, static_cast<void*>(&vs), static_cast<MapFile*>(&theirsFile));
            std::string s;
            const bool ok = ReadLengthPrefixedString(oursFile, s);
            ++n;
            if ((!ok || vs.Get() != s || theirsFile.Position() != oursFile.Position()) && bad++ < 5)
                test::Fail(__FILE__, __LINE__, "readLengthPrefixedString, " + c.what);
        }
    }
    std::printf("  compared %d string reads\n", n);
    CHECK_EQ(bad, 0);
}



TEST(Diff_H3m_Header) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = MapFiles(game);
    if (maps.empty()) SKIP("no maps");
    MapStand st(game);
    CHECK(st.Ready());
    uint8_t* hdr = st.gameObj.data() + a::kMapInfo;

    // ~NewSMapHeader (GOG 0x45ad00) over the previous case's header before the next is constructed over it, and after
    // the last (as Diff_H3m_HeaderHacked): zeroing it leaked its strings, hero vectors and map nodes.
    constexpr ref::Addr kHeaderDtor = {0x45a9e0, 0};
    bool constructed = false;
    auto destroy = [&] {
        if (constructed) throwcatch::CallGuarded([&] { ref::CallThis<void>(kHeaderDtor, static_cast<void*>(hdr)); });
        constructed = false;
    };
    int bad = 0, read = 0, ok = 0, cuts = 0;
    size_t headerEnd = 0;  // where the image's read of the last whole map stopped
    auto runOne = [&](const std::vector<uint8_t>& bytes, const std::string& what, bool compareFields) {
        destroy();
        std::memset(hdr, 0, kHeaderSize);
        ref::CallThis<void>(a::kHeaderCtor, static_cast<void*>(hdr));
        constructed = true;
        MemoryMapFile theirsFile(bytes), oursFile(bytes);
        const int theirs = ref::CallThis<int>(a::kHeaderRead, static_cast<void*>(hdr), static_cast<MapFile*>(&theirsFile), 0);
        MapHeader h;
        HeaderReadContext c = st.ctx;
        c.filePointer = uint32_t(uintptr_t(&theirsFile));
        const int ours = ReadMapHeader(oursFile, h, c);
        if (compareFields) headerEnd = theirsFile.Position();
        std::string diff;
        if (theirs != ours) diff = "result " + std::to_string(theirs) + " vs " + std::to_string(ours);
        else if (compareFields || theirs == 0) diff = CompareHeader(h, hdr);
        if (!diff.empty() && bad++ < 6) test::Fail(__FILE__, __LINE__, what + ": " + diff);
        return theirs;
    };
    for (size_t m = 0; m < maps.size(); ++m) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[m].string())) continue;
        std::vector<uint8_t> bytes = gz.Data();
        ++read;
        if (runOne(bytes, maps[m].filename().string(), true) == 0) ++ok;
        // Truncations: on every 20th map (every map with H3_FULL) at every byte of the header, so every read's
        // short-read check runs (the victory and loss conditions, the player slots, the strings); else at every 7th
        // byte of the first 1.5 KB of every 60th map. Return values (and fields if both read).
        const bool dense = test::Full() || m % 20 == 0;
        if (dense || m % 60 == 0)
            for (size_t cut = 0; cut < bytes.size() && cut < (dense ? headerEnd + 1 : 1500); cut += dense ? 1 : 7, ++cuts)
                runOne(std::vector<uint8_t>(bytes.begin(), bytes.begin() + ptrdiff_t(cut)), maps[m].filename().string() +
                       " cut " + std::to_string(cut), false);
    }
    destroy();
    std::memset(hdr, 0, kHeaderSize);
    std::printf("  %d maps (%d headers read, the rest rejected), %d truncations\n", read, ok, cuts);
    CHECK_EQ(bad, 0);
}


// GF-IO-15: readVictoryCondition ends with g_game->validateVictoryLossConditions(0) (GOG 0x4c354d), which rewrites
// the GAME's header (its own victory type, campaign and dead players), not the header being read. Every map's header
// is read into a local header (as the campaign brief and the campaign file's scenarios do) while the game's header
// holds a seeded victory type and flag; the read header and the game's type/flag bytes are compared.
TEST(Diff_GfIo15_VictoryValidationTarget) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = MapFiles(game);
    if (maps.empty()) SKIP("no maps");
    MapStand st(game);
    CHECK(st.Ready());
    constexpr ref::Addr kHeaderDtor = {0x45a9e0, 0};
    constexpr size_t kIsDead = 0x1f636, kBigCampaign = 0x1f45c, kCampaignMap = 0x1f45a;
    uint8_t* gameHdr = st.gameObj.data() + a::kMapInfo;
    std::vector<uint8_t> localBuf(kHeaderSize + 16, 0);
    uint8_t* local = localBuf.data();
    const uint8_t kTypes[] = {0, 4, 10, 5, 2, 3, 0xFF};      // artifact, grail, transport, defeat hero, others
    const uint8_t kFlags[] = {0, 1, 0x55};
    struct Campaign { bool on; int32_t big; int8_t map; };
    const Campaign kCampaigns[] = {{false, 0, 0}, {true, 3, 0}, {true, 7, 3}, {true, 7, 2}, {true, 18, 9}, {true, 1, 0}};
    std::mt19937 rng(1515);
    int bad = 0, read = 0, gameChanged = 0, readKept = 0;
    // Every map, 8 game states each (every map with all 7 types x 3 flags under H3_FULL).
    const size_t reps = test::Full() ? 21 : 8;
    for (size_t step = 0; step < maps.size() * reps; ++step) {
        const size_t m = step / reps;
        h3::res::GzReader gz;
        if (!gz.Open(maps[m].string())) continue;
        const std::vector<uint8_t> bytes = gz.Data();
        // The game's state: a victory type, a flag, the campaign, one or several living players.
        const uint8_t type = kTypes[rng() % std::size(kTypes)];
        const uint8_t flag = kFlags[rng() % std::size(kFlags)];
        const Campaign camp = kCampaigns[rng() % std::size(kCampaigns)];
        std::array<uint8_t, 8> dead{};
        const int alive = int(rng() % 3);  // 0: all alive, 1: one alive, 2: three alive
        for (int i = 0; i < 8; ++i) dead[size_t(i)] = alive == 0 ? 0 : alive == 1 ? uint8_t(i != 5) : uint8_t(i > 2);
        gameHdr[0x30] = type;
        gameHdr[0x31] = flag;
        std::memcpy(st.gameObj.data() + kIsDead, dead.data(), 8);
        std::memcpy(st.gameObj.data() + kBigCampaign, &camp.big, 4);
        st.gameObj[kCampaignMap] = uint8_t(camp.map);
        *At<uint8_t>(a::kCampaignFlag) = camp.on ? 1 : 0;

        std::memset(local, 0, kHeaderSize);
        ref::CallThis<void>(a::kHeaderCtor, static_cast<void*>(local));
        MemoryMapFile theirsFile(bytes), oursFile(bytes);
        const int theirs = ref::CallThis<int>(a::kHeaderRead, static_cast<void*>(local), static_cast<MapFile*>(&theirsFile), 0);

        MapHeader gameOurs;
        gameOurs.raw[0x30] = type;
        gameOurs.raw[0x31] = flag;
        MapHeader h;
        HeaderReadContext c = st.ctx;
        c.filePointer = uint32_t(uintptr_t(&theirsFile));
        c.campaign = camp.on;
        c.bigCampaignIndex = camp.big;
        c.campaignMapIndex = camp.map;
        c.isDead = dead;
        c.readsGameHeader = false;
        c.gameHeader = &gameOurs;
        const int ours = ReadMapHeader(oursFile, h, c);
        ++read;
        std::string diff;
        if (theirs != ours) diff = "result " + std::to_string(theirs) + " vs " + std::to_string(ours);
        else if (theirs == 0) diff = CompareHeader(h, local);
        if (diff.empty() && (gameHdr[0x30] != gameOurs.raw[0x30] || gameHdr[0x31] != gameOurs.raw[0x31]))
            diff = "the game's header: type " + std::to_string(gameHdr[0x30]) + " flag " + std::to_string(gameHdr[0x31]) +
                   " vs " + std::to_string(gameOurs.raw[0x30]) + " " + std::to_string(gameOurs.raw[0x31]);
        if (!diff.empty() && bad++ < 6) test::Fail(__FILE__, __LINE__, maps[m].filename().string() + ": " + diff);
        if (theirs == 0 && gameHdr[0x31] != flag) ++gameChanged;
        // The read header kept a file byte the validation would have changed (the case the fix is about).
        if (theirs == 0) {
            MapHeader v = h;
            HeaderReadContext vc = c;
            ValidateVictoryOnRead(v, vc);
            if (v.raw[0x31] != h.raw[0x31]) ++readKept;
        }
        throwcatch::CallGuarded([&] { ref::CallThis<void>(kHeaderDtor, static_cast<void*>(local)); });
    }
    *At<uint8_t>(a::kCampaignFlag) = 0;
    std::memset(gameHdr, 0, kHeaderSize);
    std::memset(st.gameObj.data() + kIsDead, 0, 8);
    std::memset(st.gameObj.data() + kBigCampaign, 0, 4);
    st.gameObj[kCampaignMap] = 0;
    std::printf("  %d headers read into a local: the game's flag changed %d times, the read header kept its file byte "
                "against the validation %d times\n", read, gameChanged, readKept);
    CHECK(gameChanged > 0);
    CHECK(readKept > 0);
    CHECK_EQ(bad, 0);
}

namespace {
// MemoryMapFile that logs every read (position before it, bytes asked).
class LoggingMapFile : public MemoryMapFile {
public:
    explicit LoggingMapFile(std::vector<uint8_t> data) : MemoryMapFile(std::move(data)) {}
    int Read(void* buf, int n) override {
        log.push_back({Position(), n});
        return MemoryMapFile::Read(buf, n);
    }
    std::vector<std::pair<size_t, int>> log;
};
}  // namespace

// NewSMapHeader::read on hex-edited headers: the victory type byte set to every type and to out-of-range values (the
// rest of the header then reads misaligned), and the hero placeholder count set to boundary and huge values. A
// huge placeholder count makes the original's vector growth run out of heap: operator new returns NULL and
// vector<HeroId>::insert (GOG 0x54d120) faults at 0x54d195 copying into it. The image runs guarded; where it faults
// ours must refuse (kHeaderRefused); elsewhere the results and the headers compare.
TEST(Diff_H3m_HeaderHacked) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = MapFiles(game);
    if (maps.empty()) SKIP("no maps");
    MapStand st(game);
    CHECK(st.Ready());
    uint8_t* hdr = st.gameObj.data() + a::kMapInfo;
    constexpr ref::Addr kFree = {0x60b0f0, 0x60a190};  // cdecl operator delete
    // ~NewSMapHeader GOG 0x45ad00: the header of the previous case is destroyed before the next one is constructed
    // over it. Zeroing it instead leaked the image's strings, hero vectors and map nodes (a hacked name of a slot hero
    // took 160 MB): with H3_FULL the 32-bit heap ran out and later cases faulted or the image aborted (bad_alloc).
    // After a case the image faulted or threw in, the destructor may fault on what the read left: it runs guarded and
    // whatever it did not free stays.
    constexpr ref::Addr kHeaderDtor = {0x45a9e0, 0};
    bool constructed = false;
    auto destroy = [&] {
        if (constructed) throwcatch::CallGuarded([&] { ref::CallThis<void>(kHeaderDtor, static_cast<void*>(hdr)); });
        constructed = false;
    };

    int bad = 0, cases = 0, faults = 0, refused = 0, failed = 0, read = 0, unsafe = 0;
    std::map<std::string, int> outcomes;
    int notRunHuge = 0;
    std::array<int, 3> slotNames{};  // GF-IO-04a
    std::array<int, 2> slotCounts{};  // GF-IO-04b: compared, refused
    // skipRefused: a case ours refuses (a huge count: the image grows a vector by hundreds of MB before it faults, and
    // the block is not always the one this test gives back) is not run in the image.
    auto runOne = [&](const std::vector<uint8_t>& bytes, const std::string& what, bool skipRefused = false) {
        destroy();
        std::memset(hdr, 0, kHeaderSize);
        if (throwcatch::CallGuarded([&] { ref::CallThis<void>(a::kHeaderCtor, static_cast<void*>(hdr)); }) != 0) {
            if (bad++ < 8) test::Fail(__FILE__, __LINE__, what + ": the image's header constructor faulted (its heap)");
            std::memset(hdr, 0, kHeaderSize);
            return;
        }
        constructed = true;
        MemoryMapFile theirsFile(bytes);
        LoggingMapFile oursFile(bytes);
        MapHeader h;
        HeaderReadContext c = st.ctx;
        c.filePointer = uint32_t(uintptr_t(&theirsFile));
        const int ours = ReadMapHeader(oursFile, h, c);
        ++cases;
        if (ours == kHeaderRefusedUnsafe) {  // the image would fault or overwrite its heap: not run
            ++unsafe;
            return;
        }
        if (skipRefused && ours == kHeaderRefused) {
            ++notRunHuge;
            return;
        }
        int theirs = 0;
        // A throw of the image (its allocator's bad_alloc: a hacked count or name took more than the 32-bit heap
        // has left, which depends on the process - after the other tests of a full run a smaller block fails) would
        // reach terminate and abort the stand: it is caught and counted, the case not compared.
        throwcatch::g_throwFrom = 0;
        uint32_t fault = 0;
        {
            throwcatch::ThrowCatcher tc;
            fault = throwcatch::CallGuarded([&] {
                theirs = ref::CallThis<int>(a::kHeaderRead, static_cast<void*>(hdr), static_cast<MapFile*>(&theirsFile), 0);
            });
        }
        if (throwcatch::g_throwFrom != 0) {
            char b[64];
            std::snprintf(b, sizeof b, "image threw (out of heap) from 0x%x", throwcatch::g_throwFrom);
            ++outcomes[b];
            return;
        }
        std::string diff;
        if (fault != 0) {
            ++faults;
            ++outcomes["image fault at 0x" + [&] { char b[16]; std::snprintf(b, sizeof b, "%x", throwcatch::g_faultAt); return std::string(b); }()];
            if (ours != kHeaderRefused) {
                char b[64];
                std::snprintf(b, sizeof b, "the image faults (0x%x at 0x%x), ours returns ", fault, throwcatch::g_faultAt);
                diff = b + std::to_string(ours);
                LoggingMapFile lf(bytes);
                MapHeader lh;
                ReadMapHeader(lf, lh, c);
                for (size_t k = lf.log.size() > 4 ? lf.log.size() - 4 : 0; k < lf.log.size(); ++k) {
                    uint32_t v = 0;
                    if (lf.log[k].first + 4 <= bytes.size()) std::memcpy(&v, bytes.data() + lf.log[k].first, 4);
                    std::snprintf(b, sizeof b, " [read %d at %zu: %08x]", lf.log[k].second, lf.log[k].first, v);
                    diff += b;
                }
            }
            // The faulting insert leaves the vector on its old buffer (hundreds of MB): give it back (the guarded
            // destructor at the next case frees the rest it can).
            if (void* p = reinterpret_cast<void*>(uintptr_t(U32At(hdr + 0x24)))) ref::CallCdecl<void>(kFree, p);
            std::memset(hdr + 0x20, 0, 0x10);
        } else if (ours == kHeaderRefused) {
            // Whether the image's growth gets its block depends on its heap (the test process's address space and
            // its fragmentation): a count up to 2^28 may run through in the image; past it (a 1 GB block next to the
            // 512 MB one) it always faulted.
            uint32_t n = 0;
            const auto& last = oursFile.log.back();
            if (last.second == 4 && last.first + 4 <= bytes.size()) std::memcpy(&n, bytes.data() + last.first, 4);
            if (n > 0x10000000 || theirs != -1)
                diff = "ours refuses, the image returns " + std::to_string(theirs);
            else
                ++outcomes["placeholder count in the heap-dependent range, the image ran"];
        } else {
            ++(theirs == 0 ? read : failed);
            if (theirs != ours) diff = "result " + std::to_string(theirs) + " vs " + std::to_string(ours);
            else if (theirs == 0) diff = CompareHeader(h, hdr);
        }
        if (ours == kHeaderRefused) ++refused;
        if (!diff.empty() && bad++ < 8) test::Fail(__FILE__, __LINE__, what + ": " + diff);
        // The placeholder vector's block goes back after every case (the next case's memset would leak it: a
        // misaligned count below the refusal limit still takes up to 16 MB, and the hacked bytes make many).
        if (fault == 0) {
            if (void* p = reinterpret_cast<void*>(uintptr_t(U32At(hdr + 0x24)))) ref::CallCdecl<void>(kFree, p);
            std::memset(hdr + 0x20, 0, 0x10);
        }
    };
    std::mt19937 rng(4054);
    const size_t step = test::Full() ? 1 : 9;
    for (size_t m = 0; m < maps.size(); m += step) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[m].string())) continue;
        const std::vector<uint8_t> bytes = gz.Data();
        // Where the victory type and the placeholder count are read: the type is the one byte whose change to 0xFE
        // shows in our header's +0x30; the count is the 4-byte read right after the 20-byte allowed-heroes read.
        LoggingMapFile logged(bytes);
        MapHeader base;
        if (ReadMapHeader(logged, base, st.ctx) != 0) continue;
        size_t victoryAt = SIZE_MAX, countAt = SIZE_MAX;
        for (size_t k = 0; k + 1 < logged.log.size(); ++k)
            if (logged.log[k].second == 20 && logged.log[k + 1].second == 4) countAt = logged.log[k + 1].first;
        for (const auto& [pos, n] : logged.log) {
            if (n != 1 || base.U8(0x30) == 0xFE) continue;
            std::vector<uint8_t> probe = bytes;
            probe[pos] = 0xFE;
            MemoryMapFile pf(probe);
            MapHeader ph;
            ReadMapHeader(pf, ph, st.ctx);
            if (ph.U8(0x30) == 0xFE) { victoryAt = pos; break; }
        }
        const std::string name = maps[m].filename().string();
        if (victoryAt != SIZE_MAX) {
            std::vector<int> types;
            for (int t = 0; t <= 13; ++t) types.push_back(t);
            types.push_back(0x7F);
            types.push_back(0x80);
            types.push_back(0xFE);
            types.push_back(int(rng() % 256));
            for (int t : types) {
                if (t == bytes[victoryAt]) continue;
                std::vector<uint8_t> b = bytes;
                b[victoryAt] = uint8_t(t);
                runOne(b, name + " victory type " + std::to_string(t));
            }
        }
        // Round 7: every byte the reader takes alone before the victory type (the player slots: the flags, the towns,
        // the main hero and the slot's hero list) set to 0x80, 0x81 and 0xff: an RoE map's hero bytes 0x80 / 0x81
        // become the heroes 0x92 / 0x9c, 0xff is "none" (readMapPlayerSlot's arms); the other bytes read as flags
        // and counts.
        if (victoryAt != SIZE_MAX)
            for (const auto& [pos, n] : logged.log) {
                if (n != 1 || pos >= victoryAt) continue;
                for (int v : {0x80, 0x81, 0xFF}) {
                    if (v == bytes[pos]) continue;
                    std::vector<uint8_t> b = bytes;
                    b[pos] = uint8_t(v);
                    runOne(b, name + " byte " + std::to_string(pos) + " = " + std::to_string(v), true);
                }
            }
        if (countAt != SIZE_MAX) {
            // The limit itself runs 2^27 pushes in the image (a few seconds): on the first map only.
            // A faulting count costs the image up to ~2^28 pushes: the huge ones on every fourth map of the sample, with
            // H3_FULL too (each takes up to 1 GB of the image's 32-bit address space; on every map a full run's heap,
            // fragmented by coverage and the other tests, gave out and the image's own allocations faulted).
            std::vector<uint32_t> counts = {0x10000, 0x10001, 0x100000, rng() & 0xFFFFFF};
            if (m % (4 * 9) == 0)
                for (uint32_t v : {kPlaceholderGrowthLimit + 1, 0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu, rng()})
                    counts.push_back(v);
            if (m == 0) counts.push_back(kPlaceholderGrowthLimit);
            if (std::getenv("H3_GROWTH_PROBE") && m == 0) {
                destroy();
                for (uint32_t n = 0x1000000; n != 0 && n <= 0x40000000; n <<= 1) {
                    std::vector<uint8_t> b = bytes;
                    std::memcpy(b.data() + countAt, &n, 4);
                    std::memset(hdr, 0, kHeaderSize);
                    ref::CallThis<void>(a::kHeaderCtor, static_cast<void*>(hdr));
                    MemoryMapFile tf(b);
                    int r = 0;
                    const uint32_t f = throwcatch::CallGuarded([&] {
                        r = ref::CallThis<int>(a::kHeaderRead, static_cast<void*>(hdr), static_cast<MapFile*>(&tf), 0);
                    });
                    std::printf("  probe count 0x%x: result %d fault 0x%x at 0x%x\n", n, r, f, throwcatch::g_faultAt);
                    if (f)
                        if (void* p = reinterpret_cast<void*>(uintptr_t(U32At(hdr + 0x24)))) ref::CallCdecl<void>(kFree, p);
                    std::memset(hdr, 0, kHeaderSize);
                }
            }
            for (uint32_t n : counts) {
                std::vector<uint8_t> b = bytes;
                std::memcpy(b.data() + countAt, &n, 4);
                runOne(b, name + " placeholder count " + std::to_string(n));
            }
        }
        // GF-IO-04a: a slot's main hero name (readMapPlayerSlot's strcpy into +0x24) of 19, 20 and 21 characters in
        // the fresh header: 19 runs over the placeholders, 20 writes only the terminator over the NULL begin pointer
        // of the slot's hero vector (both compared); 21 puts a name byte into it (refused, the image not run). The
        // name's length dword is found by probing: the 4-byte reads whose change to a 3-character name shows in a
        // slot's +0x24.
        bool slotNamed = false;
        for (size_t k = 0; k < logged.log.size() && !slotNamed; ++k) {
            const auto [pos, n] = logged.log[k];
            if (n != 4 || pos + 4 > bytes.size()) continue;
            const uint32_t len = U32At(bytes.data() + pos);
            if (len > 64 || pos + 4 + len > bytes.size()) continue;
            auto withName = [&](uint32_t chars) {
                std::vector<uint8_t> b(bytes.begin(), bytes.begin() + ptrdiff_t(pos));
                for (int q = 0; q < 4; ++q) b.push_back(uint8_t(chars >> (8 * q)));
                for (uint32_t q = 0; q < chars; ++q) b.push_back(uint8_t('a' + q % 26));
                b.insert(b.end(), bytes.begin() + ptrdiff_t(pos + 4 + len), bytes.end());
                return b;
            };
            const std::vector<uint8_t> probe = withName(3);
            MemoryMapFile pf(probe);
            MapHeader ph;
            if (ReadMapHeader(pf, ph, st.ctx) != 0) continue;
            for (size_t i = 0; i < 8 && !slotNamed; ++i) {
                const size_t s = h3::map::kSlotOffset + h3::map::kSlotSize * i;
                if (std::memcmp(&ph.raw[s + 0x24], "abc", 4) != 0 || std::memcmp(&base.raw[s + 0x24], "abc", 4) == 0)
                    continue;
                slotNamed = true;
                for (const uint32_t chars : {19u, 20u, 21u}) {
                    runOne(withName(chars), name + " slot " + std::to_string(i) + " hero name of " +
                                                std::to_string(chars), chars > 20);
                    ++slotNames[chars - 19];
                }
            }
        }
    }
    // GF-IO-04b: a slot's hero count (m_heroes.resize, 0x14-byte elements) in the file cut right after it: every read
    // after it fails quietly, so the image loops the count through and goes on (the header compared); counts past the
    // 64 MB block and the sizes that wrap are refused (not run). The count is found by probing as the names above, on
    // the first map with a slot hero list (not RoE).
    for (size_t m = 0; m < maps.size() && slotCounts[0] == 0; m += 3) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[m].string())) continue;
        const std::vector<uint8_t> bytes = gz.Data();
        LoggingMapFile logged(bytes);
        MapHeader base;
        if (ReadMapHeader(logged, base, st.ctx) != 0 || base.Version() == h3::map::kVersionRoE) continue;
        for (size_t k = 0; k < logged.log.size() && slotCounts[0] == 0; ++k) {
            const auto [pos, n] = logged.log[k];
            if (n != 4 || pos + 4 > bytes.size() || U32At(bytes.data() + pos) != 0) continue;
            auto cutWith = [&](uint32_t count) {
                std::vector<uint8_t> b(bytes.begin(), bytes.begin() + ptrdiff_t(pos));
                for (int q = 0; q < 4; ++q) b.push_back(uint8_t(count >> (8 * q)));
                return b;
            };
            const std::vector<uint8_t> probe = cutWith(5);
            MemoryMapFile pf(probe);
            MapHeader ph;
            ReadMapHeader(pf, ph, st.ctx);  // fails at a later checked read; the slot's vector is resized before that
            for (size_t i = 0; i < 8; ++i) {
                if (ph.slotHeroes[i].size() != 5 || !base.slotHeroes[i].empty()) continue;
                const std::string name = maps[m].filename().string();
                for (const uint32_t count : {0xFFFFu, 0x10000u, 0x10001u, 0x100000u, 0x100001u, 0x333333u, 0x333334u,
                                             0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu}) {
                    const int before = unsafe;
                    runOne(cutWith(count), name + " slot " + std::to_string(i) + " hero count " + std::to_string(count) +
                                               " in a short file");
                    const bool refusedHere = unsafe != before;
                    ++slotCounts[refusedHere ? 1 : 0];
                    if (refusedHere != (count > 0x333333u) && bad++ < 8)
                        test::Fail(__FILE__, __LINE__, name + ": slot hero count " + std::to_string(count) +
                                                           (refusedHere ? " refused" : " not refused"));
                }
                break;
            }
        }
    }
    std::printf("  GF-IO-04b: slot hero counts in a short file: %d compared, %d refused\n", slotCounts[0],
                slotCounts[1]);
    std::printf("  GF-IO-04a: slot hero names of 19 / 20 / 21 characters: %d / %d / %d\n", slotNames[0], slotNames[1],
                slotNames[2]);
    std::printf("  %d cases: %d read, %d failed, %d image faults, %d refused by ours (the image faults), %d refused as "
                "undefined (the image not run)\n", cases, read, failed, faults, refused, unsafe);
    destroy();
    std::memset(hdr, 0, kHeaderSize);
    std::printf("    hacked bytes with a huge count ours refuses, the image not run: %d\n", notRunHuge);
    for (const auto& [k, v] : outcomes) std::printf("    %s: %d\n", k.c_str(), v);
    CHECK_EQ(bad, 0);
}

TEST(Diff_H3m_ArtifactSpells) {
    TraitTables t;
    std::mt19937 rng(17);
    int bad = 0, n = 0;
    for (int round = 0; round < 12; ++round) {
        if (round > 0) t.Randomize(rng);
        for (int art = -3; art < h3::game::kArtifactCount + 4; ++art) {
            uint32_t theirs[3] = {0xAAAAAAAA, 0xAAAAAAAA, 0xAAAAAAAA};
            ref::CallFast<void*>(a::kArtifactSpells, static_cast<void*>(theirs), art);
            const h3::game::SpellSet ours = h3::game::ArtifactSpells(art, t.spells);
            uint32_t mine[3] = {};
            for (int s = 0; s < h3::game::kHeroSpellCount; ++s)
                if (ours[size_t(s)]) mine[s >> 5] |= 1u << (s & 31);
            ++n;
            if (std::memcmp(theirs, mine, 12) != 0 && bad++ < 5)
                test::Fail(__FILE__, __LINE__, "round " + std::to_string(round) + ", artifact " + std::to_string(art));
        }
    }
    std::printf("  compared %d artifact spell sets\n", n);
    CHECK_EQ(bad, 0);
}

namespace {
// MemoryMapFile that counts reads returning fewer bytes than asked, and logs where each 4-byte read started.
class ShortReadFile : public MemoryMapFile {
public:
    explicit ShortReadFile(std::vector<uint8_t> data) : MemoryMapFile(std::move(data)) {}
    int Read(void* buf, int n) override {
        if (n == 4) dwordReads.push_back(Position());
        const int r = MemoryMapFile::Read(buf, n);
        if (r < n) ++shortReads;
        return r;
    }
    int shortReads = 0;
    std::vector<size_t> dwordReads;
};

}  // namespace

TEST(Diff_H3m_Scenario) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = MapFiles(game);
    if (maps.empty()) SKIP("no maps");
    MapStand st(game);
    CHECK(st.Ready());
    // The image's trait tables from its own loaders (artraits/artslots, sptraits); the artifact loader needs the static
    // constructors of the slot masks and combination artifacts (not run by the stand).
    ref::CallCdecl<void>(a::kArtMasksCtor);
    ref::CallCdecl<void>(a::kArtCombosCtor);
    CHECK_EQ(int(ref::CallFast<uint8_t>(a::kInitArtifacts)), 1);
    CHECK_EQ(int(ref::CallFast<uint8_t>(a::kInitSpells)), 1);
    TraitTables t;

    // loadMap stops before the map body: NewfullMap::read returns 0 at once (XOR EAX,EAX; RET 0x10), and the
    // pathfinder it closes is a zeroed object.
    uint8_t* fullRead = At<uint8_t>(a::kFullMapRead);
    uint8_t savedCode[5];
    std::memcpy(savedCode, fullRead, 5);
    const uint8_t stub[5] = {0x31, 0xC0, 0xC2, 0x10, 0x00};
    std::memcpy(fullRead, stub, 5);
    std::vector<uint8_t> pathfinder(0x100, 0);
    uint32_t savedPathfinder;
    std::memcpy(&savedPathfinder, At<void>(a::kPathfinder), 4);
    const uint32_t pf = uint32_t(uintptr_t(pathfinder.data()));
    std::memcpy(At<void>(a::kPathfinder), &pf, 4);

    int bad = 0, read = 0, ok = 0, unsupported = 0, cuts = 0, randomized = 0, rumors = 0, bannedSpells = 0;
    // One loadMap on both sides. state/g persist between calls; compareState: fields as well as the result.
    // One loadMap on both sides; g and ours carry over between calls. compareState: fields as well as the result.
    // Ours runs first: a short read inside the hero setups (not checked) leaves stale stack values in the original
    // (counts included, so it may write anywhere): such cuts are skipped.
    auto runOne = [&](const std::vector<uint8_t>& bytes, const std::string& what, int mapKind, uint8_t* g,
                      ScenarioState& ours, bool compareState, size_t* endPos) {
        MapStand::Use(g);
        uint8_t* hdr = g + a::kMapInfo;
        std::memset(hdr, 0, kHeaderSize);
        ref::CallThis<void>(a::kHeaderCtor, static_cast<void*>(hdr));
        std::memcpy(g + a::kMapKind, &mapKind, 4);
        ShortReadFile theirsFile(bytes), oursFile(bytes);
        MapHeader h;
        ScenarioReadContext c;
        c.header = st.ctx;
        c.header.filePointer = uint32_t(uintptr_t(&theirsFile));
        c.mapKind = mapKind;
        c.artifacts = &t.arts;
        c.spells = &t.spells;
        const ScenarioResult r = ReadScenario(oursFile, h, ours, c);
        if (endPos) *endPos = oursFile.Position();
        if (r == ScenarioResult::Unsupported && oursFile.shortReads) return -2;  // a hero setup read short (refused)
        if (r == ScenarioResult::Unsupported) {
            ++unsupported;
            return -1;
        }
        if (r == ScenarioResult::Ok && oursFile.shortReads) return -2;
        const bool theirs = ref::CallThis<uint8_t>(a::kLoadMap, static_cast<void*>(g), static_cast<MapFile*>(&theirsFile)) != 0;
        std::string diff;
        if (theirs != (r == ScenarioResult::Ok)) diff = std::string("result ") + (theirs ? "true" : "false");
        else if (compareState && theirs) {
            if (theirsFile.Position() != oursFile.Position()) diff = "position";
            if (diff.empty()) diff = CompareHeader(h, hdr);
            if (diff.empty()) diff = CompareScenario(ours, g);
        }
        if (!diff.empty() && bad++ < 6) test::Fail(__FILE__, __LINE__, what + ": " + diff);
        return theirs ? 1 : 0;
    };

    // The test maps in a row on one game object (state carries over, as in the game), mapKind 2, 1, 0 in turn;
    // truncations of every 20th map inside the data before the map body (results; state when nothing was cut short).
    // The image's game object here is zeroed memory, not game::game's (whose HeroExtra constructor sets the setups'
    // artifacts to -1): ours starts from zeroed setups too.
    auto zeroed = [] {
        ScenarioState z;
        std::fill(z.heroSetups.begin(), z.heroSetups.end(), uint8_t(0));
        return z;
    };
    ScenarioState ours = zeroed();
    std::vector<uint8_t> scratch(a::kGameSize);
    for (size_t m = 0; m < maps.size(); ++m) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[m].string())) continue;
        const std::vector<uint8_t> bytes = gz.Data();
        const std::string name = maps[m].filename().string();
        ++read;
        size_t end = 0;
        const int res = runOne(bytes, name, 2 - int(m % 3), st.gameObj.data(), ours, true, &end);
        if (res == 1) {
            ++ok;
            rumors += int(ours.rumors.size());
            for (uint8_t b : ours.disabledSpells) bannedSpells += b;
        }
        if (res < 0) {  // the states no longer match: start both again
            std::memset(st.gameObj.data(), 0, st.gameObj.size());
            ours = zeroed();
        }
        if (m % 20 == 0 && res == 1) {
            MemoryMapFile hf(bytes);
            MapHeader h;
            HeaderReadContext c = st.ctx;
            ReadMapHeader(hf, h, c);
            const size_t begin = hf.Position() > 0 ? hf.Position() - 1 : 0;
            const size_t step = std::max<size_t>(1, (end - begin) / 120);
            for (size_t cut = begin; cut <= end + 1 && cut <= bytes.size(); cut += step) {
                std::fill(scratch.begin(), scratch.end(), uint8_t(0));
                ScenarioState fresh = zeroed();
                cuts += runOne(std::vector<uint8_t>(bytes.begin(), bytes.begin() + ptrdiff_t(cut)), name + " cut " + std::to_string(cut),
                       2, scratch.data(), fresh, cut >= end, nullptr) >= 0;
            }
        }
    }

    // GF-IO-16: a map without rumours given 0x100001 empty ones (past the old 0x100000 limit; 8 MB of data), whole and
    // cut in the middle of the rumours, each from a zeroed game object: the image resizes m_rumours and reads them
    // (loads), or fails at the string read. The count's place: the last 4-byte read of ours at which inserting the
    // rumours makes ours read them all.
    int rumourCases = 0;
    std::array<int, 2> rumourCounts{};  // GF-IO-04b: compared, refused
    for (size_t m = 0; m < maps.size() && rumourCases < 2; ++m) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[m].string())) continue;
        const std::vector<uint8_t> bytes = gz.Data();
        ShortReadFile probe(bytes);
        MapHeader ph;
        ScenarioReadContext pc;
        pc.header = st.ctx;
        pc.mapKind = 2;
        pc.artifacts = &t.arts;
        pc.spells = &t.spells;
        ScenarioState ps = zeroed();
        if (ReadScenario(probe, ph, ps, pc) != ScenarioResult::Ok || probe.shortReads || !ps.rumors.empty()) continue;
        constexpr uint32_t kRumours = 0x100001;
        for (auto at = probe.dwordReads.rbegin(); at != probe.dwordReads.rend() && rumourCases < 2; ++at) {
            if (*at + 4 > bytes.size() || U32At(bytes.data() + *at) != 0) continue;
            std::vector<uint8_t> b(bytes.begin(), bytes.begin() + ptrdiff_t(*at));
            const uint32_t n = kRumours;
            b.insert(b.end(), reinterpret_cast<const uint8_t*>(&n), reinterpret_cast<const uint8_t*>(&n) + 4);
            b.insert(b.end(), size_t(kRumours) * 8, uint8_t(0));
            b.insert(b.end(), bytes.begin() + ptrdiff_t(*at + 4), bytes.end());
            MemoryMapFile check(b);
            MapHeader ch;
            ScenarioState cs = zeroed();
            if (ReadScenario(check, ch, cs, pc) != ScenarioResult::Ok || cs.rumors.size() != kRumours) continue;
            const std::string name = maps[m].filename().string();
            std::fill(scratch.begin(), scratch.end(), uint8_t(0));
            ScenarioState whole = zeroed();
            const int r1 = runOne(b, name + " with 0x100001 rumours", 2, scratch.data(), whole, true, nullptr);
            std::fill(scratch.begin(), scratch.end(), uint8_t(0));
            ScenarioState cut = zeroed();
            const std::vector<uint8_t> half(b.begin(), b.begin() + ptrdiff_t(*at + 4 + size_t(kRumours) * 4));
            const int r2 = runOne(half, name + " with 0x100001 rumours, cut", 2, scratch.data(), cut, true, nullptr);
            std::printf("  GF-IO-16: %s: 0x100001 rumours %s, cut %s\n", name.c_str(), r1 == 1 ? "loaded" : "not loaded",
                        r2 == 0 ? "failed" : "not failed");
            if ((r1 != 1 || r2 != 0) && bad++ < 6)
                test::Fail(__FILE__, __LINE__, name + ": 0x100001 rumours " + std::to_string(r1) + ", cut " + std::to_string(r2));
            ++rumourCases;
            // GF-IO-04b: rumour counts up to the 64 MB block in the file cut right after the count (the image resizes
            // m_rumours and fails at the first string read: compared); above it, and the sizes that wrap, refused.
            if (rumourCases == 1)
                for (const uint32_t count : {0xFFFFu, 0x10000u, 0x10001u, 0x100000u, 0x100001u, 0x333333u, 0x333334u,
                                             0x7FFFFFFFu, 0x80000000u, 0xFFFFFFFFu}) {
                    std::vector<uint8_t> c(bytes.begin(), bytes.begin() + ptrdiff_t(*at));
                    c.insert(c.end(), reinterpret_cast<const uint8_t*>(&count), reinterpret_cast<const uint8_t*>(&count) + 4);
                    std::fill(scratch.begin(), scratch.end(), uint8_t(0));
                    ScenarioState shortState = zeroed();
                    const int r = runOne(c, name + " rumour count " + std::to_string(count) + " in a short file", 2,
                                         scratch.data(), shortState, false, nullptr);
                    const int want = count <= 0x333333u ? 0 : -1;
                    ++rumourCounts[r == -1 ? 1 : 0];
                    if (r == -1 && want == -1) --unsupported;  // runOne counts the expected refusal as unsupported
                    if (r != want && bad++ < 6)
                        test::Fail(__FILE__, __LINE__, name + ": rumour count " + std::to_string(count) + " gave " +
                                                           std::to_string(r) + ", want " + std::to_string(want));
                }
            break;
        }
    }
    CHECK(rumourCases > 0);
    std::printf("  GF-IO-04b: rumour counts in a short file: %d compared, %d refused\n", rumourCounts[0],
                rumourCounts[1]);

    // DI-Q8-1: custom-hero keys past the 156 setups in an SoD header (the count byte 32 bytes before the header's end,
    // 0 in the chosen map): an entry with no portrait (0xFF), no name and no players (0xFF) writes nothing in the image's
    // loadMap and loads like it (state compared); one with a portrait or a name writes past the setups over the game's
    // fields (not modelled): ours refuses (the image is not run).
    int customLoaded = 0, customRefused = 0;
    for (size_t m = 0; m < maps.size() && customLoaded + customRefused == 0; ++m) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[m].string())) continue;
        const std::vector<uint8_t> bytes = gz.Data();
        MemoryMapFile hf(bytes);
        MapHeader mh;
        HeaderReadContext hc = st.ctx;
        if (ReadMapHeader(hf, mh, hc) != 0 || mh.Version() == 0x0e || mh.Version() == 0x15 || !mh.customHeroes.empty())
            continue;
        const size_t end = hf.Position();
        if (end < 32 || bytes[end - 32] != 0) continue;
        const std::string name = maps[m].filename().string();
        for (const int key : {156, 157, 158, 200, 255})
            for (int kind = 0; kind < 3; ++kind) {  // 0 neither, 1 a portrait, 2 a name
                std::vector<uint8_t> entry = {uint8_t(key), uint8_t(kind == 1 ? 7 : 0xFF)};
                const std::string heroName = kind == 2 ? "Zed" : "";
                const uint32_t len = uint32_t(heroName.size());
                entry.insert(entry.end(), reinterpret_cast<const uint8_t*>(&len), reinterpret_cast<const uint8_t*>(&len) + 4);
                entry.insert(entry.end(), heroName.begin(), heroName.end());
                entry.push_back(0xFF);  // players: applyMapHeaderAvailability writes nothing either
                std::vector<uint8_t> c = bytes;
                c[end - 32] = 1;
                c.insert(c.begin() + ptrdiff_t(end - 31), entry.begin(), entry.end());
                std::fill(scratch.begin(), scratch.end(), uint8_t(0));
                ScenarioState fresh = zeroed();
                const std::string what = name + " custom hero key " + std::to_string(key) + " kind " + std::to_string(kind);
                const int r = runOne(c, what, 2, scratch.data(), fresh, true, nullptr);
                const int want = kind == 0 ? 1 : -1;
                if (r == -1) {
                    --unsupported;  // the expected refusal
                    ++customRefused;
                } else if (r == 1) {
                    ++customLoaded;
                }
                if (r != want && bad++ < 6)
                    test::Fail(__FILE__, __LINE__, what + ": gave " + std::to_string(r) + ", want " + std::to_string(want));
            }
    }
    std::printf("  DI-Q8-1: custom-hero keys past 155: %d loaded alike (no portrait, no name), %d refused (writes)\n",
                customLoaded, customRefused);
    NEED_AT_LEAST("custom_hero_keys_loaded", customLoaded, 5);

    // Random trait tables and mapKind on every 4th map, each from a zeroed game object.
    std::mt19937 rng(23);
    for (size_t m = 1; m < maps.size(); m += 4) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[m].string())) continue;
        t.Randomize(rng);
        std::fill(scratch.begin(), scratch.end(), uint8_t(0));
        ScenarioState fresh = zeroed();
        runOne(gz.Data(), maps[m].filename().string() + " (random tables)", int(rng() % 3), scratch.data(), fresh, true,
               nullptr);
        ++randomized;
    }

    std::memcpy(fullRead, savedCode, 5);
    std::memcpy(At<void>(a::kPathfinder), &savedPathfinder, 4);
    MapStand::Use(st.gameObj.data());
    int setups = 0;
    for (int hero = 0; hero < h3::game::kHeroCount; ++hero) {
        const uint8_t* p = ours.Setup(hero);
        setups += std::any_of(p, p + kHeroSetupSize, [](uint8_t b) { return b != 0; });
    }
    std::printf("  %d maps (%d read up to the map body: %d rumors, %d banned spells, %d hero setups touched), %d truncations,"
                " %d with random tables, %d unsupported\n", read, ok, rumors, bannedSpells, setups, cuts, randomized, unsupported);
    CHECK_EQ(unsupported, 0);
    CHECK_EQ(bad, 0);
}

namespace {

// Compares our cells and visibility array with the image's NewfullMap fm and pH3TileVision.
std::string CompareCells(const MapBody& m, const uint8_t* fm) {
    if (int32_t(U32At(fm + 0xD4)) != m.size || fm[0xD8] != m.underground) return "size/underground";
    const uint8_t* cells = Ptr(fm + 0xD0);
    const size_t n = cells ? U32At(cells - 4) : 0;
    if (n != m.cells.size()) return "cell count " + std::to_string(n) + " vs " + std::to_string(m.cells.size());
    for (size_t i = 0; i < n; ++i) {
        const uint8_t* c = cells + i * kCellSize;
        const MapCell& o = m.cells[i];
        int16_t subtype;
        std::memcpy(&subtype, c + 0x22, 2);
        const bool same = U32At(c) == o.setup && c[4] == o.terrain && c[5] == o.terrainSprite && c[6] == o.river &&
                          c[7] == o.riverSprite && c[8] == o.road && c[9] == o.roadSprite &&
                          uint16_t(c[0xC] | c[0xD] << 8) == o.flags && U32At(c + 0x12) == 0 && U32At(c + 0x16) == 0 &&
                          U32At(c + 0x1A) == 0 && int32_t(U32At(c + 0x1E)) == o.objectType && subtype == o.objectSubtype &&
                          uint16_t(c[0x24] | c[0x25] << 8) == o.drawnObject;
        if (!same) return "cell " + std::to_string(i);
    }
    const uint8_t* vision = Ptr(At<const uint8_t>(a::kTileVision));
    if (!vision) return "no visibility array";
    for (size_t i = 0; i < m.tileVision.size(); ++i)
        if (vision[i] != m.tileVision[i]) return "visibility " + std::to_string(i);
    return {};
}
}  // namespace

TEST(Diff_H3m_MapLayers) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = MapFiles(game);
    if (maps.empty()) SKIP("no maps");
    std::vector<uint8_t> fm(a::kFullMapSize, 0);  // one NewfullMap for all runs: init destroys the previous cells
    int bad = 0, read = 0, cuts = 0, errors = 0;
    size_t cells = 0, coast = 0, rock = 0, animated = 0;
    // init + readMapLayer for level 0 and, with underground, level 1 (as NewfullMap::read does).
    auto runOne = [&](const std::vector<uint8_t>& bytes, size_t failAt, int32_t size, uint8_t under, const std::string& what) {
        MemoryMapFile theirsFile(bytes, failAt), oursFile(bytes, failAt);
        ref::CallThis<void>(a::kMapInit, static_cast<void*>(fm.data()), size, uint32_t(under));
        int theirs = ref::CallThis<int>(a::kReadMapLayer, static_cast<void*>(fm.data()), static_cast<MapFile*>(&theirsFile), size, 0);
        if (theirs >= 0 && under)
            theirs = ref::CallThis<int>(a::kReadMapLayer, static_cast<void*>(fm.data()), static_cast<MapFile*>(&theirsFile), size, 1);
        MapBody m;
        std::string diff;
        if (!InitMapBody(m, size, under)) diff = "unsupported size";
        int ours = ReadMapLayer(oursFile, m, 0);
        if (ours >= 0 && under) ours = ReadMapLayer(oursFile, m, 1);
        if (diff.empty() && theirs != ours) diff = "result " + std::to_string(theirs) + " vs " + std::to_string(ours);
        if (diff.empty() && theirsFile.Position() != oursFile.Position()) diff = "position";
        if (diff.empty()) diff = CompareCells(m, fm.data());
        if (!diff.empty() && bad++ < 6) test::Fail(__FILE__, __LINE__, what + ": " + diff);
        return m;
    };
    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::vector<uint8_t> bytes = gz.Data();
        MapHeader h;
        size_t body = 0;
        if (!BodyOffset(bytes, h, body)) continue;
        ++read;
        const std::vector<uint8_t> rest(bytes.begin() + ptrdiff_t(body), bytes.end());
        const std::string name = maps[mi].filename().string();
        const uint8_t under = h.U8(0x1C);
        const MapBody m = runOne(rest, SIZE_MAX, h.Size(), under, name);
        for (const MapCell& c : m.cells) {
            ++cells;
            coast += c.objectType == 3;
            rock += (c.flags & 0x100) != 0;
            animated += (c.flags & 0x80) != 0;
        }
        if (mi % 25 == 0) {  // cuts (a read of 0 bytes fails) and stream errors (-1 passes with a stale byte)
            const size_t len = std::min(rest.size(), size_t(7) * m.cells.size());
            for (int k = 0; k <= 40; ++k, ++cuts) {
                const size_t cut = len * size_t(k) / 40;
                runOne(std::vector<uint8_t>(rest.begin(), rest.begin() + ptrdiff_t(cut)), SIZE_MAX, h.Size(), under,
                       name + " cut " + std::to_string(cut));
            }
            for (int k = 0; k < 10; ++k, ++errors) {
                const size_t at = len * size_t(k) / 10 + size_t(k);
                runOne(rest, at, h.Size(), under, name + " error at " + std::to_string(at));
            }
        }
    }
    // GF-IO-16: sizes past 1024. The image allocates levels * size * size cells of 0x26 bytes unchecked; ours runs
    // them while that block stays within 64 MB (the block the image's heap always gave, kHostBlockLimit) and refuses
    // past it (the image is then not run: its allocation is the host's). A short stream ends the layer with -1, a
    // full one-level layer of 1025 is read whole; the image's heap is probed for the block first (no block: counted).
    const std::vector<uint8_t> some(64, 0x21);
    int bigRun = 0, bigRefused = 0, bigNoMemory = 0;
    {
        constexpr ref::Addr kNew = {0x617492, 0x616532}, kDelete = {0x60b0f0, 0x60a190};  // cdecl operator new / delete
        struct Big { int32_t size; uint8_t under; bool full; };
        const std::vector<Big> bigs = {{1024, 1, false}, {1025, 0, false}, {1025, 0, true}, {1025, 1, false},
                                       {939, 1, false}, {940, 1, false}, {1328, 0, false}, {1329, 0, false},
                                       {2048, 0, false}, {-1025, 0, false}, {-1329, 0, false}, {46341, 0, false}};
        for (const Big& b : bigs) {
            const uint64_t block = uint64_t(b.under ? 2 : 1) * uint64_t(int64_t(b.size) * b.size) * 0x26;
            const std::string what = "size " + std::to_string(b.size) + (b.under ? " two levels" : "") +
                                      (b.full ? " full layer" : "");
            MapBody probe;
            const bool ours = InitMapBody(probe, b.size, b.under);
            const bool expect = (b.size >= -1024 && b.size <= 1024) || block <= 0x4000000;
            if (ours != expect && bad++ < 6) test::Fail(__FILE__, __LINE__, what + ": ours " + (ours ? "runs" : "refuses"));
            if (!ours) {
                ++bigRefused;
                continue;
            }
            MapBody().cells.swap(probe.cells);
            if (void* p = ref::CallCdecl<void*>(kNew, unsigned(block + 4)))
                ref::CallCdecl<void>(kDelete, p);
            else {
                ++bigNoMemory;
                continue;
            }
            std::vector<uint8_t> data = some;
            if (b.full) {  // grass, the sprite, no river or road, flags 0 for every cell; then 8 bytes past the layer
                data.assign(size_t(7) * size_t(b.size) * size_t(b.size) + 8, 0);
                for (size_t i = 0; i < data.size(); i += 7) data[i] = 2, data[i + 1] = uint8_t(i / 7 % 20);
            }
            runOne(data, SIZE_MAX, b.size, b.under, what);
            ++bigRun;
        }
    }
    // Sizes the header can carry but no map uses: zero and negative (the original allocates size^2 cells and reads none).

    for (int32_t size : {0, -1, -3, 1, 2})
        for (uint8_t under : {uint8_t(0), uint8_t(1), uint8_t(7)}) runOne(some, SIZE_MAX, size, under, "size " + std::to_string(size));
    std::printf("  %d maps, %zu cells (coast %zu, rock %zu, animated %zu), %d cuts, %d stream errors\n", read, cells, coast,
                rock, animated, cuts, errors);
    std::printf("  GF-IO-16: %d sizes past 1024 run on both sides, %d refused (past 64 MB), %d without the image's block\n",
                bigRun, bigRefused, bigNoMemory);
    NEED_AT_LEAST("big_sizes_run", bigRun, 4);
    CHECK_EQ(bad, 0);
}

namespace {




std::string CompareTemplate(const ObjectTemplate& o, const uint8_t* e) {
    if (VcStr(e) != o.defName) return "name";
    if (e[0x10] != o.width || e[0x11] != o.height) return "size";
    if (U64At(e + 0x14) != o.colors || U64At(e + 0x1C) != o.passability || U64At(e + 0x24) != o.shadow ||
        U64At(e + 0x2C) != o.entrances)
        return "masks";
    if (U32At(e + 0x34) != o.terrains || int32_t(U32At(e + 0x38)) != o.type || int32_t(U32At(e + 0x3C)) != o.subtype ||
        e[0x40] != o.flat || uint16_t(e[0x42] | e[0x43] << 8) != o.index)
        return "type/subtype/flat";
    return {};
}

std::vector<uint8_t> U32Bytes(uint32_t v) {
    std::vector<uint8_t> b(4);
    std::memcpy(b.data(), &v, 4);
    return b;
}
}  // namespace

TEST(Diff_H3m_Templates) {
    const std::string game = test::OriginalDir();
    const std::vector<std::filesystem::path> maps = MapFiles(game);
    if (maps.empty()) SKIP("no maps");
    MapStand st(game);
    CHECK(st.Ready());
    ref::CallFast<void>(t::kInitObjTypes);
    CHECK_EQ(int(ref::CallFast<uint8_t>(t::kInitAdvObjNames)), 1);
    CHECK(ref::HookImport("USER32.dll", "MessageBoxA", reinterpret_cast<const void*>(&RecordMessageBox)));
    // Our inputs: the image's objectID table and object names (the same data as the original reads).
    std::vector<h3::game::ObjectTypeTraits> types(h3::game::kObjectTypeCount);
    std::vector<std::string> names(h3::game::kObjectTypeCount);
    const uint8_t* settings = Ptr(At<const uint8_t>(t::kObjSettings));
    for (int i = 0; i < h3::game::kObjectTypeCount; ++i) {
        types[size_t(i)].id = int32_t(U32At(settings + 0x10 * i + 8));
        const char* n = reinterpret_cast<const char*>(Ptr(At<const uint8_t>(t::kObjNames) + 4 * i));
        names[size_t(i)] = n ? n : "";
    }
    std::vector<std::string> ourMessages;
    TemplateContext ctx;
    ctx.lods = &st.set;
    ctx.mode = 3;
    ctx.types = &types;
    ctx.objectNames = &names;
    ctx.messages = &ourMessages;
    std::vector<uint8_t> fm(a::kFullMapSize, 0);

    int bad = 0, maps_ = 0, templates = 0, noMask = 0, cuts = 0, synthetic = 0, skipped = 0;
    std::vector<std::string> skippedMaps;  // whole maps whose templates hit a case that is not reproduced
    // Reads count templates from bytes on both sides, one by one; compares results, fields, positions and messages.
    auto runTemplates = [&](const std::vector<uint8_t>& bytes, size_t failAt, uint32_t count, const std::string& what) {
        MemoryMapFile theirsFile(bytes, failAt), oursFile(bytes, failAt);
        for (uint32_t i = 0; i < count; ++i) {
            const size_t pos = oursFile.Position();
            ObjectTemplate o;
            g_messages.clear();
            ourMessages.clear();
            const int ours = ReadObjectTemplate(oursFile, o, ctx);
            if (ours == kNotReproduced) {
                ++skipped;
                return;
            }
            std::vector<uint8_t> e(0x44, 0);  // a template with zero masks (as the prototype of readMapObjects)
            const int theirs = ref::CallThis<int>(t::kReadObjectType, static_cast<void*>(fm.data()),
                                                  static_cast<MapFile*>(&theirsFile), static_cast<void*>(e.data()));
            ++templates;
            noMask += ours == kTemplateNoMask;
            std::string diff;
            if (theirs != ours) diff = "result " + std::to_string(theirs) + " vs " + std::to_string(ours);
            else if (theirsFile.Position() != oursFile.Position()) diff = "position";
            else if (ours >= 0) diff = CompareTemplate(o, e.data());
            if (diff.empty()) {
                std::vector<std::string> mine;
                for (const std::string& m : ourMessages) mine.push_back("Error!|" + m);
                if (mine != g_messages) diff = "messages";
            }
            if (!diff.empty()) {
                if (bad++ < 6) test::Fail(__FILE__, __LINE__, what + " template " + std::to_string(i) + " at " +
                                                                  std::to_string(pos) + ": " + diff);
                return;
            }
            if (ours < 0) return;
        }
    };

    for (size_t mi = 0; mi < maps.size(); ++mi) {
        h3::res::GzReader gz;
        if (!gz.Open(maps[mi].string())) continue;
        const std::vector<uint8_t> bytes = gz.Data();
        MapHeader h;
        size_t body = 0;
        if (!BodyOffset(bytes, h, body)) continue;
        const size_t levels = h.U8(0x1C) ? 2 : 1;
        const size_t at = body + 7 * levels * size_t(h.Size()) * size_t(h.Size());
        if (at + 4 > bytes.size()) continue;
        ++maps_;
        const uint32_t count = U32At(bytes.data() + at);
        const std::vector<uint8_t> rest(bytes.begin() + ptrdiff_t(at + 4), bytes.end());
        const std::string name = maps[mi].filename().string();
        const int before = skipped;
        runTemplates(rest, SIZE_MAX, count, name);
        if (skipped != before) skippedMaps.push_back(name);
        if (mi % 40 == 0)  // cuts and stream errors inside the first templates
            for (size_t cut = 0; cut < 600 && cut < rest.size(); cut += 13, ++cuts) {
                runTemplates(std::vector<uint8_t>(rest.begin(), rest.begin() + ptrdiff_t(cut)), SIZE_MAX, count,
                             name + " cut " + std::to_string(cut));
                runTemplates(rest, cut, count, name + " error at " + std::to_string(cut));
            }
    }

    // Synthetic templates: short names (the mask name takes the bytes after the '\0'), a name without a .msk (default.msk
    // and the message), every object type, odd lengths.
    auto templ = [&](const std::vector<uint8_t>& nameBytes, uint32_t type) {
        std::vector<uint8_t> b = U32Bytes(uint32_t(nameBytes.size()));
        b.insert(b.end(), nameBytes.begin(), nameBytes.end());
        for (int k = 0; k < 12; ++k) b.push_back(uint8_t(0x11 * (k + 1)));  // passability, entrances
        b.insert(b.end(), {0xFF, 0x01, 0x02, 0x00});                        // terrains, group
        const std::vector<uint8_t> ty = U32Bytes(type), sub = U32Bytes(7);
        b.insert(b.end(), ty.begin(), ty.end());
        b.insert(b.end(), sub.begin(), sub.end());
        b.insert(b.end(), {0x03, 0x05});  // group, flat
        b.insert(b.end(), 16, 0xAB);
        return b;
    };
    auto str = [](const char* s, size_t n) { return std::vector<uint8_t>(s, s + n); };
    const std::vector<std::vector<uint8_t>> namesToTry = {
        str("AVWmon01.def", 12), str("avwmon01.DEF", 12), str("nosuchobj.def", 13), str("", 0), str("a", 1), str("ab", 2),
        str("x\0avwmon01.def", 14), str("\0ksm", 4), str("ab\0bcdefault.msx", 17), str("AVWmon01", 8),
        std::vector<uint8_t>(99, 'q')};
    for (const auto& n : namesToTry)
        for (uint32_t type : {0u, 5u, 54u, 165u, 189u, 219u, 231u}) {
            runTemplates(templ(n, type), SIZE_MAX, 1, "synthetic type " + std::to_string(type));
            ++synthetic;
        }
    for (uint32_t len : {100u, 0xFFFFFFFFu}) {  // overruns in the original: not reproduced, not run
        std::vector<uint8_t> b = U32Bytes(len);
        b.resize(200, 'z');
        runTemplates(b, SIZE_MAX, 1, "length " + std::to_string(len));
    }
    runTemplates(templ(str("AVWmon01.def", 12), 232), SIZE_MAX, 1, "type 232");

    PurgeRefCache("objnames.txt");
    std::printf("  %d maps, %d templates compared (%d without a .msk), %d cut/error runs, %d synthetic, %d not reproduced\n",
                maps_, templates, noMask, cuts, synthetic, skipped);
    for (const std::string& m : skippedMaps) std::printf("  not reproduced in %s\n", m.c_str());
    CHECK_EQ(bad, 0);
}
