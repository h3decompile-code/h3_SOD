// SoD_SP's map maker's blob (h3/mod/sodsp_blob.h): the decoder's base64, a valid blob's locks, features and option
// bytes, an invalid one dropped, the hero level seeds. The diff test against SoD_SP.dll is the HD stand's
// HdSodSp_MapBlobDecoder.
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#include "h3/map/sodsp_records.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_blob.h"
#include "h3/mod/sodsp_state.h"
#include "h3/save/sodsp_save.h"
#include "test.h"

using namespace h3;

namespace {
std::string Encode3(const std::vector<uint8_t>& blob) {
    std::string t = save::SodSpBase64Encode(blob.data(), blob.size());
    for (int k = 0; k < 2; ++k) t = save::SodSpBase64Encode(reinterpret_cast<const uint8_t*>(t.data()), t.size());
    return t;
}
// A blob with 40 locks, 11 features, the hero block and no records.
std::vector<uint8_t> Blob(uint8_t lockValue, uint8_t seed0) {
    const uint32_t o1 = 0x60, o2 = o1 + 44, o3 = o2 + 15, o4 = o3 + 0x13c;
    std::vector<uint8_t> b(o4 + 4 + 0x140, 0);
    auto put = [&](uint32_t at, uint32_t v) { std::memcpy(b.data() + at, &v, 4); };
    put(0x0b, o1); put(0x10, o2); put(0x15, o3); put(0x1a, o4);
    put(o1, 40); put(o2, 11);
    for (uint32_t i = 0; i < 40; ++i) b[o1 + 4 + i] = 2;
    b[o1 + 4 + 5] = lockValue;  // FixResourcesOverflow
    b[o2 + 4 + 7] = 3;          // feature 7 (& 1)
    b[o3 + 1] = seed0;          // hero 0's level seed
    return b;
}
}  // namespace

TEST(SodSpBlob_Base64Padding) {
    std::vector<uint8_t> out;
    int32_t size = 0;
    const std::string t = "QUJD\nRA==";
    CHECK(mod::SodSpBase64Decode(reinterpret_cast<const uint8_t*>(t.data()), t.size(), out, size));
    CHECK_EQ(size, 4);
    CHECK_EQ(int(out.size()), 6);  // the allocation: 8 letters / 4 * 3
    const std::string bad = "QUJ";  // not a multiple of 4
    CHECK(!mod::SodSpBase64Decode(reinterpret_cast<const uint8_t*>(bad.data()), bad.size(), out, size));
    const std::string three = "Q===";
    CHECK(!mod::SodSpBase64Decode(reinterpret_cast<const uint8_t*>(three.data()), three.size(), out, size));
}

TEST(SodSpBlob_TakeAndSeeds) {
    const mod::Options saved = mod::Current();
    mod::Current().sodsp.loaded = true;
    mod::Current().sodsp.fixResourcesOverflow = false;
    mod::SodSpSession& s = mod::SodSpSessionState();
    mod::SodSpDropMapBlob();
    s.locks.fill(mod::SodSpSession::kNotLocked);
    s.features.fill(0);
    std::string msg = Encode3(Blob(4, 9));  // 4 % 3 = 1: the option forced on
    CHECK(mod::SodSpTakeMapBlob(msg) == mod::SodSpBlobTake::Taken);
    CHECK(msg.empty());
    CHECK(mod::SodSpBlobHeld());
    CHECK_EQ(int(s.locks[5]), 1);
    CHECK_EQ(int(s.features[7]), 1);
    CHECK(mod::Current().sodsp.fixResourcesOverflow);
    // A second marker while one is held is an ordinary resource.
    std::string again = Encode3(Blob(0, 0));
    CHECK(mod::SodSpTakeMapBlob(again) == mod::SodSpBlobTake::NotMarker);
    std::vector<uint8_t> seeds;
    CHECK(mod::SodSpMapBlobHeroSeeds(seeds, 156));
    CHECK_EQ(int(seeds[0]), 9);
    mod::SodSpDropMapBlob();
    // Too short: dropped, the message still emptied.
    std::vector<uint8_t> shortBlob(0x40, 1);
    std::string m2 = Encode3(shortBlob);
    CHECK(mod::SodSpTakeMapBlob(m2) == mod::SodSpBlobTake::Taken);
    CHECK(m2.empty());
    CHECK(!mod::SodSpBlobHeld());
    s.locks.fill(mod::SodSpSession::kNotLocked);
    s.features.fill(0);
    mod::Current() = saved;
}

// The object records: copied out of the blob, then the record loop over a small map: a record at a trigger cell
// applied (a flotsam's contents), one at a cell without an object skipped (no trigger cell), one outside the cell
// array refused. The diff test of the check and apply against SoD_SP.dll is the HD stand's HdSodSp_MapBlobRecords.
TEST(SodSpBlob_Records) {
    const mod::Options saved = mod::Current();
    mod::Current().sodsp.loaded = true;
    mod::SodSpDropMapBlob();
    std::vector<uint8_t> b = Blob(2, 0);
    uint32_t o4 = 0;
    std::memcpy(&o4, b.data() + 0x1a, 4);
    const uint32_t count = 3;
    std::memcpy(b.data() + o4, &count, 4);
    const uint8_t recs[3][16] = {
        {29, 0, 0, 0, 0, 0, /*x y z*/ 1, 2, 0, 0, 0, 0, /*contents*/ 2, 0, 0, 0},
        {29, 0, 0, 0, 0, 0, 3, 3, 0, 0, 0, 0, 1, 0, 0, 0},
        {29, 0, 0, 0, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0},
    };
    std::memcpy(b.data() + o4 + 4, recs, sizeof recs);
    std::string msg = Encode3(b);
    CHECK(mod::SodSpTakeMapBlob(msg) == mod::SodSpBlobTake::Taken);
    std::vector<map::SodSpRecord> records;
    CHECK(mod::SodSpMapBlobRecords(records));
    CHECK_EQ(int(records.size()), 3);
    mod::SodSpDropMapBlob();
    if (records.size() != 3) return;
    CHECK(records[0][6] == 1 && records[0][7] == 2 && records[0][12] == 2);

    map::MapBody body;
    CHECK(map::InitMapBody(body, 4, 0));
    map::MapCell& flotsam = body.cells[2 * 4 + 1];
    flotsam.objectType = 29;
    flotsam.objectSubtype = 0;
    flotsam.flags = 0x1000;
    flotsam.setup = 0;
    map::MapObjects objects;
    map::ArtifactFlags used{};
    map::ScenarioState scenario;
    std::vector<game::ArtifactInfo> arts(game::kArtifactCount);
    map::RandomizeContext ctx;
    ctx.objects.body = &body;
    ctx.objects.mapWidth = ctx.objects.mapHeight = 4;
    ctx.objects.artifacts = &arts;
    ctx.objects.randomArtifacts = &used;
    ctx.objects.artifactBanned = &scenario.artifactBanned;
    map::ObjectLists lists;
    map::RandomizeState st;
    st.lists = &lists;
    st.scenario = &scenario;
    std::vector<map::SodSpRecord> two(records.begin(), records.begin() + 2);
    CHECK_EQ(map::ApplySodSpRecords(two, objects, st, ctx), 0);
    CHECK_EQ(int(flotsam.setup), 2);
    std::vector<map::SodSpRecord> outside(records.begin() + 2, records.end());
    CHECK_EQ(map::ApplySodSpRecords(outside, objects, st, ctx), map::kNotReproduced);
    mod::Current() = saved;
}
