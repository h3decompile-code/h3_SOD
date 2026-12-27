// DI-Q8-8: TSingleSelectionWindow::rebuildRandomMapPlayerSetup GOG 0x580430 strcpy's genrltxt's random-map name into
// m_localHeader.m_title (61 bytes, +0x58c) and its description into m_description (301 bytes, +0x5c9) with no limit
// and no clearing (0x58067d..0x5806e9); NewSMapHeader::assignData then reads the title as a C string (strlen at
// 0x5807d0). A name of 61+ characters has no NUL in its field: the description's strcpy writes over the rest, and the
// game's name becomes the name's first 61 characters followed by the description.
#include <cstring>
#include <string>

#include "h3/ui/menu/lobby.h"
#include "test.h"

using h3::ui::menu::HeaderTitle;
using h3::ui::menu::kHeaderTitleSize;
using h3::ui::menu::kHeaderTextRunSize;
using h3::ui::menu::SelectionHeader;
using h3::ui::menu::StrcpyHeaderText;

TEST(LobbyHeader_RandomMapTextsRunOn) {
    SelectionHeader h;
    // A short name: as before (the old bytes past the NUL stay: not read).
    std::memset(h.title.data(), 'x', h.title.size());
    CHECK(StrcpyHeaderText(h, 0, "Random map"));
    CHECK(StrcpyHeaderText(h, kHeaderTitleSize, "A description"));
    CHECK(HeaderTitle(h) == "Random map");
    CHECK_EQ(int(h.title[11]), int('x'));
    // 60 characters: the NUL is the field's last byte.
    const std::string sixty(60, 'a');
    CHECK(StrcpyHeaderText(h, 0, sixty.c_str()));
    CHECK(StrcpyHeaderText(h, kHeaderTitleSize, "D"));
    CHECK(HeaderTitle(h) == sixty);
    // 61 and 80 characters: the title runs on into the description.
    for (size_t n : {size_t(61), size_t(80)}) {
        const std::string name(n, 'n');
        CHECK(StrcpyHeaderText(h, 0, name.c_str()));
        CHECK(StrcpyHeaderText(h, kHeaderTitleSize, "Desc"));
        CHECK(HeaderTitle(h) == std::string(61, 'n') + "Desc");
        CHECK(std::string(h.description.data()) == "Desc");
    }
    // The description up to 300 characters fits; 301 (its NUL in the padding) and a name past both fields do not.
    CHECK(StrcpyHeaderText(h, kHeaderTitleSize, std::string(300, 'd').c_str()));
    CHECK(!StrcpyHeaderText(h, kHeaderTitleSize, std::string(301, 'd').c_str()));
    CHECK(StrcpyHeaderText(h, 0, std::string(kHeaderTextRunSize - 1, 'n').c_str()));
    CHECK(!StrcpyHeaderText(h, 0, std::string(kHeaderTextRunSize, 'n').c_str()));
}
