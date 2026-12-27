#pragma once
// HD's loose files for ours in an option run with CommonFiles (H3_HD_OPTIONS=set=hd|hdsodsp, modfiles=1): the stands of
// this harness that load resources themselves add the same folders the image's loader hooks look in. Empty outside.
#include <string>

#include "h3/mod/options.h"
#include "h3/res/loader.h"
#include "h3/res/overlay.h"

namespace modfiles {

inline std::string g_root;  // the stand copy's _HD3_Data; hd_main.cpp sets it

// HD's folders in its order.
inline void AddFolders(h3::res::FileOverlay& overlay, const std::string& root) {
    for (const char* folder : {"\\Common", "\\Common\\Fix.Cosmetic", "\\Common\\Rus.Fonts", "\\Compability\\#sod_en",
                               "\\Packs\\ExchangeHeroesCastle", "\\Packs\\SoD_SP"})
        overlay.AddFolder(root + folder);
}

inline void Use(h3::res::FileOverlay& overlay, h3::res::ResourceContext& ctx) {
    if (g_root.empty() || !h3::mod::Current().hd.commonFiles) return;
    AddFolders(overlay, g_root);
    ctx.overlay = &overlay;
    if (ctx.diskPrefix.empty()) ctx.diskPrefix = g_root + "\\none\\";  // no loose files but the overlay's
}

}  // namespace modfiles
