// Diff test of the campaign record of a game that is not a campaign: game::game GOG 0x4cdbe0 constructs SCampaign
// (GOG 0x489500: no map -1, no campaign 21, ...) and nothing else writes it until a campaign starts, so a standard game
// keeps those values (and saves them). Ours: a default play::GameState (NewMapGame's campaign indices and the save's
// campaign record). The whole game object is not compared here: h3_game never plays a game object as game::game leaves
// it (newMap or a load fills it first, and those are compared whole by their own tests); this test compares every region
// of the campaign record (wholecmp's "campaignInfo" layout, its vectors and strings included) — a chosen part, for that
// reason.
#include <cstdio>
#include <string>

#include "difftest/h3m_objects_stand.h"
#include "difftest/whole_compare.h"
#include "h3/play/game_state.h"
#include "test.h"

namespace {

wholecmp::Flat Only(const wholecmp::Flat& f, const std::string& prefix) {
    wholecmp::Flat out;
    for (const wholecmp::Region& r : f.regions)
        if (r.key.find(prefix) != std::string::npos) {
            out.index[r.key] = out.regions.size();
            out.regions.push_back(r);
        }
    return out;
}

}  // namespace

TEST(Diff_FreshGameCampaign) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    uint8_t* g = h3mtest::NewGame();
    h3::play::GameState st;
    std::string why;
    const wholecmp::Flat ours = wholecmp::FlattenOurs(st, {}, &why);
    if (ours.regions.empty()) {
        test::Fail(__FILE__, __LINE__, "our fresh state did not flatten: " + why);
        return;
    }
    const wholecmp::Flat image = wholecmp::FlattenImage(g);
    // The record lies inside the game object's own region (game +0x1f458, 0x7c bytes; SCampaign); its vectors and
    // strings are regions of their own ("...campaignInfo[0].text", ...).
    constexpr size_t kAt = 0x1f458, kSize = 0x7c;
    const auto game = [](const wholecmp::Flat& f) -> const wholecmp::Region* {
        auto it = f.index.find("game");
        return it == f.index.end() ? nullptr : &f.regions[it->second];
    };
    const wholecmp::Region* ig = game(image);
    const wholecmp::Region* og = game(ours);
    if (!ig || !og || ig->bytes.size() < kAt + kSize || og->bytes.size() < kAt + kSize) {
        test::Fail(__FILE__, __LINE__, "no game region in the layout");
        return;
    }
    std::string d;
    for (size_t i = kAt; i < kAt + kSize; ++i) {
        const uint8_t keep = uint8_t(~ig->ignore[i]);
        if (((ig->bytes[i] ^ og->bytes[i]) & keep) == 0) continue;
        char t[80];
        std::snprintf(t, sizeof t, "campaignInfo+0x%zx: image %02x ours %02x; ", i - kAt, ig->bytes[i], og->bytes[i]);
        d += t;
    }
    const std::string sub = wholecmp::Compare(Only(image, "campaignInfo"), Only(ours, "campaignInfo"));
    if (!sub.empty()) d += sub;
    if (!d.empty()) test::Fail(__FILE__, __LINE__, "the fresh game's campaign record: " + d);
    std::printf("  campaign record: %zu bytes and %zu sub-regions compared\n", kSize,
                Only(image, "campaignInfo").regions.size());
}
