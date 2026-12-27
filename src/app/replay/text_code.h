#pragma once
// The game's fonts have an 8-bit code page, the files beside a recording are UTF-8.
#include <string>

namespace app::replay {

std::string ToUtf8(const std::string& game);
std::string FromUtf8(const std::string& utf8);

}  // namespace app::replay
