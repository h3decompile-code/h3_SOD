#include "app/texts.h"

#include <filesystem>
#include <vector>

#include "app/data_folder.h"
#include "app/win.h"
#include "h3/content/text.h"

namespace app {

namespace {
std::string ExeFolder() {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    return h3::content::Utf8FromPath(std::filesystem::path(path).parent_path());
}

std::string FindLangFolder() {
    std::error_code ec;
    // H3SOD_Data\lang next to the exe (app/data_folder.h), else release-1's loose lang\, else the source tree's.
    const std::filesystem::path exe = h3::content::PathFromUtf8(ExeFolder());
    std::vector<std::string> candidates = {h3::content::Utf8FromPath(exe / kDataFolderName / "lang"),
                                           h3::content::Utf8FromPath(exe / "lang")};
#if defined(H3_SOURCE_LANG_DIR)
    candidates.push_back(H3_SOURCE_LANG_DIR);
#endif
    for (const std::string& c : candidates)
        if (std::filesystem::is_directory(h3::content::PathFromUtf8(c), ec)) return c;
    return "";
}

std::string ReadIniLanguage(const std::string& iniPath) {
    if (iniPath.empty()) return "";
    std::error_code ec;
    const std::filesystem::path full = std::filesystem::absolute(std::filesystem::path(iniPath), ec);
    if (ec || !std::filesystem::exists(full, ec)) return "";
    constexpr size_t kValueChars = 64;  // a language code or "auto"
    wchar_t buf[kValueChars] = {};
    GetPrivateProfileStringW(L"Interface", L"Language", L"", buf, DWORD(std::size(buf)), full.wstring().c_str());
    return h3::content::Utf8FromPath(std::filesystem::path(buf));
}

// The Windows UI language when it is one we ship, else "".
std::string WindowsLanguage() {
    return PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_RUSSIAN ? std::string(h3::content::kRussian) : "";
}
}  // namespace

void InitTexts(const std::string& gameDir, const std::string& iniPath,
               const std::function<void(const std::string&)>& log) {
    using namespace h3::content;
    TextStore& store = Texts();
    store.Clear();
    if (log) store.SetLog(log);
    const std::string folder = FindLangFolder();
    if (folder.empty()) {
        if (log) log("texts: no H3SOD_Data\\lang folder next to h3_game.exe (texts show their ids)");
    } else {
        std::vector<std::string> errors;
        store.LoadFolder(kCoreOwner, folder, &errors);
        std::error_code ec;
        for (const auto& entry : std::filesystem::directory_iterator(h3::content::PathFromUtf8(folder), ec))
            if (entry.is_directory(ec))
                store.LoadFolder(Utf8FromPath(entry.path().filename()), Utf8FromPath(entry.path()), &errors);
        if (log)
            for (const std::string& e : errors) log("texts: " + e);
    }
    const std::string detected = gameDir.empty() ? WindowsLanguage() : DetectGameLanguage(gameDir + "\\Data");
    store.SetGameLanguage(detected.empty() ? std::string(kEnglish) : detected);
    store.SetLanguage(ResolveLanguage(ReadIniLanguage(iniPath), detected));
}

std::wstring Widen(const std::string& utf8) {
    if (utf8.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), int(utf8.size()), w.data(), n);
    return w;
}

}  // namespace app
