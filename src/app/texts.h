#pragma once
// The mod version's texts in h3_game (h3/content/text.h): which language, where the language files are.
//
// The language: [Interface] Language= of H3SOD_Data\h3_game.ini (auto, en, ru, ...; docs/settings-ui.md `interface.language`),
// else the installed game's (its LOD texts), else - with no game folder yet - the Windows UI language, else English.
// The files: H3SOD_Data\lang\ next to h3_game.exe (the build copies the repository's lang\ there; release-1's loose
// lang\ is still read), else the source tree's
// (not in a portable build). lang\<code>.json are our own texts (owner "core"); each subfolder lang\<group>\ is a
// built-in option group's (owner = the folder's name).
#include <functional>
#include <string>

namespace app {

// (Re)loads the language files and sets the language. gameDir: the game folder ("" when not found yet); iniPath:
// h3_game.ini ("" when the writable folder is not known yet). Problems (no lang folder, a bad file) go to `log`.
void InitTexts(const std::string& gameDir, const std::string& iniPath,
               const std::function<void(const std::string&)>& log = {});

// UTF-8 -> UTF-16 for the Windows API's W functions.
std::wstring Widen(const std::string& utf8);

}  // namespace app
