// HD's folders in the lists of maps and saves (h3/ui/menu/hd_folders.h): the open folder, the rows' mark, the header the
// folders' rows are read from. The windows with them are compared with HD's own on the HD stand.
#include <cstring>

#include "h3/map/h3m_io.h"
#include "h3/mod/options.h"
#include "h3/ui/menu/hd_folders.h"
#include "h3/ui/menu/lobby.h"
#include "test.h"

using namespace h3::ui::menu;

TEST(HdFolders_Open) {
    HdFolders f;
    f.Open("First one");
    CHECK(f.current == "First one");
    f.Open("\xca\xe0\xf0\xf2\xfb");  // Cyrillic in the ANSI code page, as the file system gives it
    CHECK(f.current == "First one\\\xca\xe0\xf0\xf2\xfb");
    f.Open("..");
    CHECK(f.current == "First one");
    f.Open("..");
    CHECK(f.current.empty());
    f.Open("..");  // (no such row in the root)
    CHECK(f.current.empty());
}

// HD.TE installs the folders inside its ScenarioMgr branch: .Folders alone does nothing.
TEST(HdFolders_NeedTheSetup) {
    const h3::mod::Options saved = h3::mod::Current();
    for (int k = 0; k < 4; ++k) {
        h3::mod::Current().hd.mapFolders = (k & 1) != 0;
        h3::mod::Current().hd.scenarioSetup = (k & 2) != 0;
        CHECK_EQ(HdFoldersOn(), k == 3);
    }
    h3::mod::Current() = saved;
}

TEST(HdFolders_Rows) {
    SelectionHeader row;
    std::strcpy(row.description.data(), "<HD3FMDir>\\A b");
    row.header.SetI32(hdr::kVersion, 0);
    CHECK(FolderName(row) && std::strcmp(FolderName(row), "A b") == 0);
    std::strcpy(row.description.data(), "<hd3fmdir>\\A b");  // HD compares the mark in any case
    CHECK(FolderName(row) && std::strcmp(FolderName(row), "A b") == 0);
    row.header.SetI32(hdr::kVersion, h3::map::kVersionSoD);  // a map whose author wrote the mark
    CHECK(!FolderName(row));
    row.header.SetI32(hdr::kVersion, 0);
    std::strcpy(row.description.data(), "A description");
    CHECK(!FolderName(row));
}

TEST(HdFolders_MapHeader) {
    h3::map::MemoryMapFile file(FolderMapHeader());
    h3::map::MapHeader h;
    CHECK(h3::map::ReadMapHeader(file, h, h3::map::HeaderReadContext()) == 0);
    CHECK(h.Version() == h3::map::kVersionSoD && h.Size() == 6 && h.name.empty() && h.description.empty());
    CHECK(h.U8(hdr::kNumPlayers) == 1 && h.U8(hdr::kMaxHumans) == 1);
    CHECK(h.VictoryType() == 0xff && h.LossType() == 0xff);
}
