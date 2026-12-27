// h3::play::FormatString (formatString GOG 0x50c600 with its function-static char[512] at 0x6996cc): a text of up to
// 511 characters is formatted; 512 or more would write past the buffer over bss the port does not model, so it is
// refused (L2B-B04: showBuildingRewards / showCreatureRewards with a hacked map's long town name).
#include <optional>
#include <string>

#include "h3/combat/battle_view.h"
#include "h3/play/next_player.h"
#include "test.h"

using h3::play::FormatString;
using h3::play::kFormatStringBuffer;

TEST(FormatString_TownRewardTexts) {
    const std::string format = "%s gains: %s.";  // the shape of genrltxt's event buildings line
    const std::string fixed = " gains: .";
    const std::string list = "Tavern, Blacksmith";
    // The longest name that still fits: the text is 511 characters, its terminator the buffer's last byte.
    const std::string fits(size_t(kFormatStringBuffer - 1) - fixed.size() - list.size(), 'A');
    const auto a = FormatString(format, fits.c_str(), list.c_str());
    CHECK(a.has_value());
    CHECK_EQ(int(a->size()), kFormatStringBuffer - 1);
    CHECK(*a == fits + " gains: " + list + ".");
    // One character more: 512 characters and the terminator past the buffer (refused).
    const std::string over = fits + "A";
    CHECK(!FormatString(format, over.c_str(), list.c_str()).has_value());
    // A 600-character hacked name.
    const std::string hacked(600, 'B');
    CHECK(!FormatString(format, hacked.c_str(), list.c_str()).has_value());
    // The creatures' line: a count, the list, the town.
    const auto c = FormatString(std::string("%d %s to %s."), 12, "Pikemen", "Mytown");
    CHECK(c.has_value());
    CHECK(*c == "12 Pikemen to Mytown.");
    CHECK(!FormatString(std::string("%d %s to %s."), 12, "Pikemen", hacked.c_str()).has_value());
}

// h3::combat::FormatNullRecordField (processNextAction's Shackles of War box, GOG 0x4795a7: sprintf of
// m_heroes[side]->m_name with no hero passes the address 0x23): no conversion or one int-sized numeric conversion runs
// on, a string conversion reads the address (the original faults).
TEST(FormatNullRecordField_ShacklesBox) {
    using h3::combat::FormatNullRecordField;
    CHECK(FormatNullRecordField("", 0x23) == std::optional<std::string>(""));
    CHECK(FormatNullRecordField("No retreat, 100%% sure.", 0x23) == std::optional<std::string>("No retreat, 100% sure."));
    CHECK(FormatNullRecordField("%d", 0x23) == std::optional<std::string>("35"));
    CHECK(FormatNullRecordField("[%04x]", 0x23) == std::optional<std::string>("[0023]"));
    CHECK(!FormatNullRecordField("%s cannot retreat", 0x23).has_value());
    CHECK(!FormatNullRecordField("%-12.5s", 0x23).has_value());
    CHECK(!FormatNullRecordField("%d %d", 0x23).has_value());
    CHECK(!FormatNullRecordField("%n", 0x23).has_value());
    CHECK(!FormatNullRecordField("%lld", 0x23).has_value());
    CHECK(!FormatNullRecordField("%*d", 0x23).has_value());
}
