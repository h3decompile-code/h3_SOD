// SoD_SP's save chunk (h3/save/sodsp_save.h): the codec's round trips, the event's decode back into the session and
// the save's decision. The diff tests against SoD_SP.dll are the HD stand's HdStand_SodSpSaveCodec / _SaveBlob.
#include <cstdint>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "h3/mod/options.h"
#include "h3/save/save_game.h"
#include "h3/save/sodsp_save.h"
#include "test.h"

using namespace h3;

TEST(SodSpSave_Base64RoundTrip) {
    std::mt19937 r(7);
    for (int c = 0; c < 300; ++c) {
        std::vector<uint8_t> data(r() % 200);
        for (uint8_t& b : data) b = uint8_t(r());
        const std::string text = save::SodSpBase64Encode(data.data(), data.size());
        // A line feed after every 72 characters of full groups and at the end.
        if (!data.empty()) CHECK(text.back() == '\n');
        std::vector<uint8_t> back;
        if (data.empty()) {
            CHECK(!save::SodSpBase64Decode(reinterpret_cast<const uint8_t*>(text.data()), text.size(), back));
            continue;
        }
        CHECK(save::SodSpBase64Decode(reinterpret_cast<const uint8_t*>(text.data()), text.size(), back));
        CHECK(back == data);
    }
    const uint8_t abc[3] = {'a', 'b', 'c'};
    CHECK(save::SodSpBase64Encode(abc, 3) == "YWJj\n");
    CHECK(save::SodSpBase64Encode(abc, 1) == "YQ==\n");
    // '=' decodes as zero bits; three of them in a group fail.
    std::vector<uint8_t> out;
    const std::string bad = "Y===";
    CHECK(!save::SodSpBase64Decode(reinterpret_cast<const uint8_t*>(bad.data()), bad.size(), out));
}

TEST(SodSpSave_EventRoundTrip) {
    mod::SodSpSession s;
    s.locks.fill(mod::SodSpSession::kNotLocked);
    s.locks[3] = 1;
    s.locks[37] = 1;
    s.features[7] = 1;
    s.findMe = 2;
    for (int j = 0; j < 10; ++j) s.quickSpells[size_t(3 * j)] = j, s.quickSpells[size_t(3 * j + 1)] = 10 + j;
    mod::SodSpRandState() = 12345;
    const auto blob = save::SodSpSaveBlob(s, 0);
    std::vector<map::TimedEvent> events(2);
    events.back() = save::SodSpEvent(save::SodSpBase64x3Encode(blob.data(), blob.size()));
    CHECK_EQ(int(events.back().text.size()), 244);
    CHECK(save::IsSodSpEvent(events));
    const save::SodSpLoadedEvent e = save::SodSpDecodeEvent(events);
    CHECK(e.valid);
    CHECK_EQ(e.version, save::kSodSpSaveVersion);
    CHECK(e.hasQuickSpells);
    CHECK(e.hasFindMe);
    mod::SodSpSession loaded;
    mod::Options::SodSp options;
    save::SodSpApplyLoadedEvent(e, loaded, options, 0);
    CHECK(loaded.locks == s.locks);
    CHECK(loaded.features == s.features);
    CHECK_EQ(loaded.findMe, 2);
    CHECK(loaded.quickSpells == s.quickSpells);
    CHECK(options.fixTurretBug);
    CHECK_EQ(int(loaded.fusionTraits), 1);
    // A new game has no such entry before its first save: without it the two are one state.
    std::vector<map::TimedEvent> without = events;
    save::DropSodSpEvent(without);
    CHECK_EQ(int(without.size()), 1);
    save::DropSodSpEvent(without);  // the map's own event stays
    CHECK_EQ(int(without.size()), 1);
    save::SaveGameState state;
    state.heroes.resize(2);
    for (auto& h : state.heroes) h.mixedPosition = 5, h.objectTypeUnder = 98;
    state.heroes[0].isVisible = 1, state.heroes[1].isVisible = 0;
    save::DropNoState(state);
    CHECK(state.heroes[0].mixedPosition == 5 && state.heroes[0].objectTypeUnder == 98);
    CHECK(state.heroes[1].mixedPosition == 0 && state.heroes[1].objectTypeUnder == 0);
    // A plain event is not SoD_SP's.
    events.back().period = 7;
    CHECK(!save::IsSodSpEvent(events));
}

TEST(SodSpSave_Decision) {
    mod::SodSpSession s;
    s.locks.fill(mod::SodSpSession::kNotLocked);
    save::SaveGameState g;
    g.mapInfo.SetI32(0, 0x1c);
    // Nothing locked, small pools: the plain format with the event appended, the next save replacing it.
    save::SodSpPrepareSave(g, s);
    CHECK(!g.sodSpCounts);
    CHECK_EQ(int(g.map.events.size()), 1);
    CHECK_EQ(g.mapInfo.Version(), 0x1c);
    save::SaveGameState g2;
    save::SodSpPrepareSave(g2, s);
    CHECK_EQ(int(g2.map.events.size()), 1);
    // A lock: extended from now on (header 0x1f, dword counts); the first extended save appends without a drop.
    s.locks[0] = 1;
    save::SaveGameState g3;
    save::SodSpPrepareSave(g3, s);
    CHECK(g3.sodSpCounts);
    CHECK_EQ(g3.mapInfo.Version(), save::kSodSpHeaderVersion);
    CHECK_EQ(int(s.extended), 1);
    CHECK_EQ(s.saveVersion, save::kSodSpSaveVersion);
    CHECK_EQ(int(g3.map.events.size()), 2);
    // Version set: later extended saves replace the last event.
    save::SaveGameState g4;
    save::SodSpPrepareSave(g4, s);
    CHECK_EQ(int(g4.map.events.size()), 2);
    mod::SodSpResetOnGameStart(s);
    save::SaveGameState g5;
    save::SodSpPrepareSave(g5, s);
    CHECK_EQ(int(g5.map.events.size()), 1);
}
