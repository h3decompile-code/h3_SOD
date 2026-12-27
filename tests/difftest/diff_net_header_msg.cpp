// GF-NET-04: the lobby's serialized headers cut short. CGameHeaderInfoMsg::read GOG 0x577880 (the flag, the number,
// GameSelectionHeadersStruct::read: NewSMapHeader::load GOG 0x4c5630 at 42, the setup, m_wasHuman, the heroes'
// availability, the title, the description, the file time, SavedGameHeader::load GOG 0x4bc750) over a stand-in
// t_memory_file (its read GOG 0x512b30: clamped to the bytes left, the rest of the destination unchanged), then
// CGameHeaderInfoMsg::write GOG 0x577950 of what was read, against ours: ReadGameHeaderInfoMsg, then
// BuildGameHeaderInfoMsg. A row message per map (three of the test maps, a new game's row) cut at every byte of the
// flag, the number and the header's first 40 bytes, at 20 points over the header, at each field's boundary +-1, at
// every byte of the saved header's magic and version and at 20 points over the rest. Compared: the read's result
// (the image's 0 = SavedGameHeader::load failed, ours non-zero) and the serializations' bytes up to the cut (the
// fields read; the bytes the original leaves as its stack had them masked). A cut flag or number is the stack's in
// the image (the row's list and index): ours refuses there and nowhere else.
// CNewMapHeaderInfoMsg::read GOG 0x577a10 (NewSMapHeader::load alone; the lobby drops the header) at the same cuts:
// ours must not refuse (onNewMapHeaderInfoMsg ignores the read).
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <vector>

#include "difftest/h3m_stand.h"
#include "difftest/ref_image.h"
#include "h3/map/h3m_header.h"
#include "h3/map/h3m_io.h"
#include "h3/save/save_read.h"
#include "h3/ui/menu/lobby.h"
#include "h3/ui/menu/lobby_net.h"
#include "test.h"

namespace {

constexpr uint32_t kRowCtor = 0x578e00, kMsgCtor = 0x579060, kMsgRead = 0x577880, kMsgWrite = 0x577950,
                   kMsgDtor = 0x578760;

// TAbstractFile (slot 0 the deleting destructor, 1 read, 2 write) as t_memory_file reads and writes.
class MemFile {
public:
    virtual void* Dtor(int) { return this; }
    virtual int Read(void* p, int n) {
        if (pos + size_t(n) > data.size()) n = int(data.size() - pos);
        std::memcpy(p, data.data() + pos, size_t(n));
        pos += size_t(n);
        return n;
    }
    virtual int Write(const void* p, int n) {
        const uint8_t* b = static_cast<const uint8_t*>(p);
        data.insert(data.end(), b, b + n);
        return n;
    }
    std::vector<uint8_t> data;
    size_t pos = 0;
};

std::string N(int64_t v) { return std::to_string(v); }

}  // namespace

TEST(Diff_NetHeaderMsgTruncated) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    using h3::ui::menu::LobbyMsg;
    using h3::ui::menu::SelectionHeader;
    const auto maps = h3mtest::MapFiles(test::OriginalDir());
    alignas(16) static uint8_t obj[0x4000];
    int bad = 0, cases = 0, rows = 0, refusedFlag = 0, refusedUnchecked = 0, partial = 0, headerCases = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 12) test::Fail(__FILE__, __LINE__, what);
    };
    for (size_t mi = 0; mi < maps.size() && rows < 3 && bad < 12; mi += 7) {
        SelectionHeader row;
        {
            h3::map::GzMapFile f;
            if (!f.Open(maps[mi].string())) continue;
            h3::map::HeaderReadContext ctx;
            if (h3::map::ReadMapHeader(f, row.header, ctx) != 0) continue;
        }
        const std::string file = maps[mi].filename().string();
        std::strncpy(reinterpret_cast<char*>(row.setup.data() + h3::ui::menu::setup::kFilename), file.c_str(), 0x3b);
        row.setup[h3::ui::menu::setup::kFileInitialized] = 1;
        std::strncpy(row.title.data(), row.header.name.c_str(), row.title.size() - 1);
        std::strncpy(row.description.data(), row.header.description.c_str(), row.description.size() - 1);
        row.fileTime = 0x01d2c3b4a5968778ull + mi;
        for (size_t i = 0; i < row.heroAvailability.size(); ++i) row.heroAvailability[i] = uint8_t(i * 7);
        for (size_t i = 0; i < 8; ++i) row.wasHuman[i] = int32_t(i % 3);
        bool refused = false;
        const LobbyMsg full = h3::ui::menu::BuildGameHeaderInfoMsg(1, int32_t(5 + mi), row, nullptr, &refused);
        if (refused) continue;
        ++rows;
        // The field boundaries (from ours on the whole message).
        size_t hdrEnd = 0x19;
        h3::map::MapHeader tmp;
        if (h3::save::LoadMapHeaderAt(full.bytes.data(), full.bytes.size(), hdrEnd, tmp, 42) != 0) {
            fail("the whole message's header");
            continue;
        }
        const size_t size = full.bytes.size();
        std::vector<size_t> cuts;
        for (size_t c = 0x14; c <= 0x19 + 40; ++c) cuts.push_back(c);
        for (int j = 1; j <= 20; ++j) cuts.push_back(0x19 + (hdrEnd - 0x19) * size_t(j) / 21);
        size_t at = hdrEnd;
        for (const size_t n : {size_t(0), row.setup.size(), size_t(0x20), row.heroAvailability.size(), row.title.size(),
                               row.description.size(), size_t(8)}) {
            at += n;
            for (const size_t c : {at - 1, at, at + 1}) cuts.push_back(c);
        }
        const size_t savedAt = at;
        for (size_t c = savedAt; c <= savedAt + 12; ++c) cuts.push_back(c);
        for (int j = 1; j <= 20; ++j) cuts.push_back(savedAt + (size - savedAt) * size_t(j) / 21);
        cuts.push_back(size);
        for (const size_t cut : cuts) {
            if (cut < 0x14 || cut > size || bad >= 12) continue;
            ++cases;
            LobbyMsg m;
            m.bytes.assign(full.bytes.begin(), full.bytes.begin() + ptrdiff_t(cut));
            const uint32_t s32 = uint32_t(cut);
            std::memcpy(m.bytes.data() + 0xc, &s32, 4);
            std::memcpy(m.bytes.data() + 0x10, &s32, 4);
            const std::string where = file + " cut " + N(int64_t(cut)) + " of " + N(int64_t(size)) + " (header " +
                                      N(int64_t(hdrEnd)) + ", saved " + N(int64_t(savedAt)) + ")";
            // Ours.
            uint8_t flag = 0;
            int32_t number = 0;
            SelectionHeader ours;
            const int r = h3::ui::menu::ReadGameHeaderInfoMsg(m, flag, number, ours);
            if (cut < 0x19) {
                if (r != h3::save::kNotReproduced) fail(where + ": ours did not refuse the cut flag / number");
                ++refusedFlag;
                continue;
            }
            if (r == h3::save::kNotReproduced) {
                // Inside the map header: a cut in one of NewSMapHeader::load's unchecked reads (readValue: the hero
                // level cap, a slot's alignments) leaves the stack's bytes in the row; inside the saved header
                // (SavedGameHeader::load GOG 0x4bc750) every read but the magic, the map header's and the setup's last
                // is unchecked. The row's own fields between them are plain copies: a refusal there is a failure.
                if (cut >= hdrEnd && cut <= savedAt) fail(where + ": ours refused");
                ++refusedUnchecked;
                continue;
            }
            if (cut > savedAt && cut < size) ++partial;
            std::vector<std::pair<uint32_t, uint32_t>> undefined;
            const LobbyMsg again = h3::ui::menu::BuildGameHeaderInfoMsg(flag, number, ours, &undefined, nullptr);
            // The image.
            std::memset(obj, 0, sizeof obj);  // (the stack's bytes: zero here, masked or past the cut)
            // CGameHeaderInfoMsg(flag, number, header) GOG 0x579060 over a row of the row's constructor GOG 0x578e00
            // (onGameHeaderInfoMsg's local is the default one, inlined: the same members).
            alignas(16) static uint8_t emptyRow[0xca4 + 16];
            std::memset(emptyRow, 0, sizeof emptyRow);
            ref::CallThis<void*>(kRowCtor, static_cast<void*>(emptyRow));
            ref::CallThis<void*>(kMsgCtor, static_cast<void*>(obj), 0, 0, static_cast<void*>(emptyRow));
            MemFile in;
            in.data = m.bytes;
            in.pos = 0x14;
            const uint8_t ir = ref::CallThis<uint8_t>(kMsgRead, static_cast<void*>(obj), static_cast<void*>(&in));
            MemFile out;
            ref::CallThis<uint8_t>(kMsgWrite, static_cast<void*>(obj), static_cast<void*>(&out));
            ref::CallThis<void>(kMsgDtor, static_cast<void*>(obj));
            std::string d;
            if (in.pos != cut) d += " image read to " + N(int64_t(in.pos));
            if ((ir == 0) != (r != 0)) d += " result " + N(ir) + "/" + N(r);  // the image: 1 = the saved header loaded
            std::vector<uint8_t> a(again.bytes.begin() + 0x14, again.bytes.end()), b = out.data;
            for (const auto& u : undefined)
                for (uint32_t i = 0; i < u.second; ++i) {
                    const size_t k = size_t(u.first + i) - 0x14;
                    if (u.first + i >= 0x14 && k < a.size()) a[k] = 0;
                    if (u.first + i >= 0x14 && k < b.size()) b[k] = 0;
                }
            const size_t n = cut - 0x14;
            if (a.size() < n || b.size() < n) {
                d += " serialized " + N(int64_t(b.size())) + "/" + N(int64_t(a.size()));
            } else {
                for (size_t i = 0; i < n; ++i)
                    if (a[i] != b[i]) {
                        d += " byte " + N(int64_t(i + 0x14)) + ": " + N(b[i]) + "/" + N(a[i]);
                        break;
                    }
            }
            if (!d.empty()) fail(where + ":" + d);
        }
        // CNewMapHeaderInfoMsg: the map header alone at the same cuts (relative to its start).
        const LobbyMsg nh = h3::ui::menu::BuildNewMapHeaderInfoMsg(row.header, nullptr, nullptr);
        for (size_t c = 0x14; c <= nh.bytes.size(); ++c) {
            if (c > 0x14 + 60 && c + 60 < nh.bytes.size() && (c % 17) != 0) continue;
            ++headerCases;
            h3::map::MapHeader h;
            size_t pos = 0x14;
            const int r = h3::save::LoadMapHeaderAt(nh.bytes.data(), c, pos, h, 42, false);
            if (r == h3::save::kNotReproduced) fail(file + " new map header cut " + N(int64_t(c)) + ": ours refused");
        }
    }
    std::printf("    Diff_NetHeaderMsgTruncated: %d rows, %d cuts (%d in the saved header, %d of the flag / number, %d "
                "in an unchecked read), %d new-map-header cuts\n", rows, cases, partial, refusedFlag, refusedUnchecked,
                headerCases);
    CHECK(rows >= 2);
    CHECK_EQ(bad, 0);
}
