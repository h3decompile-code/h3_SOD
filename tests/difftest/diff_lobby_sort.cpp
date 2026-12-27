// GF-MENU-06: the lobby's sorts and their ties. sortMaps GOG 0x585050 sorts the source list with VC6's std::sort
// (_Sort_0 per comparator: GOG 0x590070 by name, 0x590ad0 by players, 0x590e50 by version, 0x591310 by size,
// 0x591970 by victory, 0x591cf0 by loss; register arguments first and last, then the comparator by value and the
// value-type pointer); the sort is unstable, so a list with few distinct keys ends in the order its algorithm (the
// insertion sort below 16 elements, the median-of-three partitions above) leaves. Here the image's _Sort_0 runs over
// rows the image's GameSelectionHeadersStruct constructor GOG 0x578e00 made (0xca4 bytes each; the keys poked in:
// the title +0x58c, the setup's file name +0x304+0x39, the header's version +0, players +6, humans +8, size +0x18,
// victory +0x30, loss +0x7c; the file time +0x6f8 tags each row) next to ours (SortSelectionHeaders) over the same
// rows. Lists of 1, 2, 3, 15, 16, 17, 32, 33, 100 and 500 rows, each sort both directions, the name and version sorts
// with the file names (the load / save windows: the autosave prefix) and without, the list as made, reversed and
// shuffled. Compared: the rows' order. (The size filter after the sort is a plain copy of the rows of one size.)
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "h3/ui/menu/lobby.h"
#include "test.h"

namespace {

constexpr uint32_t kRowCtor = 0x578e00, kRowSize = 0xca4;
constexpr uint32_t kSort0[6] = {0x590070, 0x591310, 0x590e50, 0x590ad0, 0x591970, 0x591cf0};  // by SortMaps' how
constexpr size_t kTitle = 0x58c, kFileName = 0x304 + 0x39, kFileTime = 0x6f8;

struct Keys {
    std::string title, file;
    int32_t version, size, victory, loss;
    uint8_t players, humans;
};

void PutKeys(uint8_t* raw, const Keys& k) {
    std::memcpy(raw + 0x00, &k.version, 4);
    raw[0x06] = k.players;
    raw[0x08] = k.humans;
    std::memcpy(raw + 0x18, &k.size, 4);
    std::memcpy(raw + 0x30, &k.victory, 4);
    std::memcpy(raw + 0x7c, &k.loss, 4);
}

}  // namespace

TEST(Diff_LobbySortTies) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    using h3::ui::menu::SelectionHeader;
    static const char* kTitles[] = {"Alpha", "alpha", "Beta", "", "beta "};
    static const char* kFiles[] = {"a.gm1", "A.GM1", "AUTOSAVE.gm1", "autosave.GM2", "b.gm1", "AUTOSAVE"};
    std::mt19937 rng(606);
    auto r = [&](int n) { return int(rng() % uint32_t(n)); };
    int bad = 0, cases = 0;
    for (const int n : {1, 2, 3, 15, 16, 17, 32, 33, 100, 500}) {
        for (int how = 0; how < 6 && bad < 10; ++how)
            for (int dir = 0; dir < 2; ++dir)
                for (int net = 0; net < 2; ++net)
                    for (int order = 0; order < 3 && bad < 10; ++order) {
                        if (!test::Full() && n >= 100 && (how + dir + net + order) % 4 != 0) continue;
                        ++cases;
                        std::vector<Keys> keys(static_cast<size_t>(n));
                        for (Keys& k : keys) {
                            k.title = kTitles[r(5)];
                            k.file = kFiles[r(6)];
                            k.version = 14 + 7 * r(3);
                            k.size = 36 * (1 + r(2));
                            k.players = uint8_t(2 + r(2));
                            k.humans = uint8_t(1 + r(2));
                            k.victory = r(3) - 1;
                            k.loss = r(2) - 1;
                        }
                        std::vector<int> idx(static_cast<size_t>(n));
                        for (int i = 0; i < n; ++i) idx[size_t(i)] = order == 1 ? n - 1 - i : i;
                        if (order == 2) std::shuffle(idx.begin(), idx.end(), rng);
                        // The image's rows.
                        std::vector<uint8_t> rows(static_cast<size_t>(n) * kRowSize + 16);
                        uint8_t* base = rows.data();
                        std::vector<SelectionHeader> ours(static_cast<size_t>(n));
                        for (int i = 0; i < n; ++i) {
                            const Keys& k = keys[size_t(idx[size_t(i)])];
                            const uint64_t tag = uint64_t(idx[size_t(i)]);
                            uint8_t* row = base + size_t(i) * kRowSize;
                            ref::CallThis<void*>(kRowCtor, static_cast<void*>(row));
                            PutKeys(row, k);
                            std::strncpy(reinterpret_cast<char*>(row + kTitle), k.title.c_str(), 0x3c);
                            std::strncpy(reinterpret_cast<char*>(row + kFileName), k.file.c_str(), 0xfa);
                            std::memcpy(row + kFileTime, &tag, 8);
                            SelectionHeader& h = ours[size_t(i)];
                            PutKeys(h.header.raw.data(), k);
                            std::strncpy(h.title.data(), k.title.c_str(), 0x3c);
                            std::strncpy(reinterpret_cast<char*>(h.setup.data() + h3::ui::menu::setup::kFilename),
                                         k.file.c_str(), 0xfa);
                            h.fileTime = tag;
                        }
                        using Sort0 = void(__fastcall*)(void*, void*, uint32_t, void*);
                        const Sort0 sort = reinterpret_cast<Sort0>(uintptr_t(kSort0[how]));
                        sort(base, base + size_t(n) * kRowSize, uint32_t(dir) | uint32_t(net) << 8, nullptr);
                        h3::ui::menu::SortSelectionHeaders(ours, how, dir != 0, net != 0);
                        for (int i = 0; i < n; ++i) {
                            uint64_t tag;
                            std::memcpy(&tag, base + size_t(i) * kRowSize + kFileTime, 8);
                            if (tag != ours[size_t(i)].fileTime) {
                                if (bad++ < 10)
                                    test::Fail(__FILE__, __LINE__,
                                               "n " + std::to_string(n) + " how " + std::to_string(how) + " dir " +
                                                   std::to_string(dir) + " net " + std::to_string(net) + " order " +
                                                   std::to_string(order) + ": row " + std::to_string(i) + " is " +
                                                   std::to_string(tag) + " in the image, " +
                                                   std::to_string(ours[size_t(i)].fileTime) + " in ours");
                                break;
                            }
                        }
                    }
    }
    std::printf("    Diff_LobbySortTies: %d sorts compared\n", cases);
    CHECK(cases > 100);
    CHECK_EQ(bad, 0);
}
