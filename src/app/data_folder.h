#pragma once
// h3_game's own files' folder, in the spirit of HD Mod's _HD3_Data: what h3_game reads or writes that is ours and not
// the game's lives in H3SOD_Data\ — in the writable folder (the game folder, as the original's; h3_user for the
// build machine's reference copy): the log, the ini files; in the game folder: the mods; next to h3_game.exe: the
// language files. The game's own files stay where the original keeps them (Data\, Maps\, saves in Games\).
// release-1 kept these files loose (lang\, h3_game.ini, h3_mod.ini next to the exe, mods in <game>\Mods): a loose
// one is still read when the folder has none; the player's files are never moved or deleted.
#include <filesystem>
#include <string>
#include <system_error>

#include "h3/content/text.h"

namespace app {

// The app's paths are in the system's code page (the command line, GetModuleFileNameA); h3/mod and h3/content take UTF-8. A path handed over
// as it is throws there on its first letter that is not ASCII: a game in a folder with a Russian name did not start.
inline std::string Utf8Path(const std::string& path) { return h3::content::Utf8FromPath(std::filesystem::path(path)); }

// The folder's name (one place to rename it).
inline constexpr char kDataFolderName[] = "H3SOD_Data";

// <dir>\H3SOD_Data
inline std::string DataFolder(const std::string& dir) {
    return (std::filesystem::path(dir) / kDataFolderName).string();
}
// <dir>\H3SOD_Data\<name>: where our file is written (the folder created when missing).
inline std::string DataFileToWrite(const std::string& dir, const std::string& name) {
    std::error_code ec;
    std::filesystem::create_directories(DataFolder(dir), ec);
    return (std::filesystem::path(DataFolder(dir)) / name).string();
}
// The file or folder to read: <dir>\H3SOD_Data\<name>, else release-1's loose <dir>\<name> when only that one exists.
inline std::string DataFileToRead(const std::string& dir, const std::string& name) {
    std::error_code ec;
    const std::filesystem::path inFolder = std::filesystem::path(DataFolder(dir)) / name;
    const std::filesystem::path loose = std::filesystem::path(dir) / name;
    if (!std::filesystem::exists(inFolder, ec) && std::filesystem::exists(loose, ec)) return loose.string();
    return inFolder.string();
}

// A file we read and write: <dir>\H3SOD_Data\<name>; when only release-1's loose copy exists it is copied in first
// (the loose file stays where it is), so its sections we do not know survive our next write.
inline std::string DataFileToUpdate(const std::string& dir, const std::string& name) {
    const std::string path = DataFileToWrite(dir, name);
    std::error_code ec;
    const std::filesystem::path loose = std::filesystem::path(dir) / name;
    if (!std::filesystem::exists(path, ec) && std::filesystem::exists(loose, ec))
        std::filesystem::copy_file(loose, path, ec);
    return path;
}

}  // namespace app
