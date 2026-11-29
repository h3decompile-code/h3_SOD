// What h3_replay and h3_oracle share: see common.h.
#include "oracle/common.h"

#include <windows.h>
#include <bcrypt.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "test.h"

namespace fs = std::filesystem;

namespace oracle {

std::string FindData(DataPaths& d) {
    d.gameDir = test::OriginalDir();
    if (d.gameDir.empty() || !fs::exists(fs::path(d.gameDir) / "Data" / "H3bitmap.lod"))
        return "no game data (H3_ORIGINAL_DIR)";
    if (const char* e = std::getenv("H3_GOG_EXE")) d.exePath = e;
#ifdef H3_GOG_EXE
    if (d.exePath.empty()) d.exePath = H3_GOG_EXE;
#endif
    if (d.exePath.empty() || !fs::exists(d.exePath)) return "no reference exe (H3_GOG_EXE)";
    return "";
}

std::vector<std::string> AllMaps(const DataPaths& d) {
    std::vector<std::string> maps;
    std::error_code ec;
    for (fs::recursive_directory_iterator it(d.Maps(), ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        std::string ext = it->path().extension().string();
        for (char& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (ext == ".h3m") maps.push_back(it->path().string());
    }
    std::sort(maps.begin(), maps.end());
    return maps;
}

std::string FindMap(const DataPaths& d, const std::string& name, const std::string& sha) {
    for (const std::string& m : AllMaps(d))
        if (fs::path(m).filename().string() == name && (sha.empty() || Sha256File(m) == sha)) return m;
    return "";
}

std::string Sha256File(const std::string& path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) return "";
    BCRYPT_ALG_HANDLE alg = nullptr;
    BCRYPT_HASH_HANDLE h = nullptr;
    if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return "";
    std::string out;
    if (BCryptCreateHash(alg, &h, nullptr, 0, nullptr, 0, 0) == 0) {
        std::vector<char> buf(1 << 16);
        while (f) {
            f.read(buf.data(), std::streamsize(buf.size()));
            const std::streamsize n = f.gcount();
            if (n > 0) BCryptHashData(h, reinterpret_cast<PUCHAR>(buf.data()), ULONG(n), 0);
        }
        unsigned char digest[32];
        if (BCryptFinishHash(h, digest, sizeof digest, 0) == 0) {
            char hex[3];
            for (unsigned char c : digest) {
                std::snprintf(hex, sizeof hex, "%02x", c);
                out += hex;
            }
        }
        BCryptDestroyHash(h);
    }
    BCryptCloseAlgorithmProvider(alg, 0);
    return out;
}

std::string MakeTempDir(const std::string& base) {
    std::error_code ec;
    const fs::path p = fs::temp_directory_path(ec) / test::TempName(base.c_str());
    fs::remove_all(p, ec);
    fs::create_directories(p, ec);
    return p.string();
}

std::string Hex64(uint64_t v) {
    char b[20];
    std::snprintf(b, sizeof b, "%016llx", static_cast<unsigned long long>(v));
    return b;
}

bool ReadReplay(const std::string& path, Replay& r, std::string* error) {
    std::ifstream f(path);
    if (!f) {
        *error = "cannot read " + path;
        return false;
    }
    std::string line;
    int n = 0;
    bool header = false;
    while (std::getline(f, line)) {
        ++n;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const size_t b = line.find_first_not_of(" \t");
        if (b == std::string::npos) continue;
        line = line.substr(b);
        if (line[0] == '#') {
            r.comments.push_back(line);
            continue;
        }
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        std::string rest;
        std::getline(in, rest);
        if (!rest.empty() && rest[0] == ' ') rest.erase(0, 1);
        auto bad = [&](const std::string& why) {
            *error = path + ":" + std::to_string(n) + ": " + why;
            return false;
        };
        if (kind == "h3replay") {
            if (rest != "1") return bad("version " + rest + " (1 expected)");
            header = true;
        } else if (!header) {
            return bad("no 'h3replay 1' header");
        } else if (kind == "map") {
            const size_t s = rest.rfind(" sha256=");
            if (s != std::string::npos) {
                r.map = rest.substr(0, s);
                r.mapSha = rest.substr(s + 8);
            } else {
                r.map = rest;
            }
        } else if (kind == "exe") {
            if (rest.compare(0, 7, "sha256=") == 0) r.exeSha = rest.substr(7);
        } else if (kind == "newgame") {
            for (const Step& s : NewGameSteps()) r.steps.push_back(s);
        } else if (kind == "auto") {
            if (rest.compare(0, 5, "days=") != 0) return bad("auto days=N expected");
            r.autoDays = std::atoi(rest.c_str() + 5);
        } else if (kind == "in") {
            Step s;
            if (!ParseStep(rest, s)) return bad("not an input step: " + rest);
            r.steps.push_back(s);
        } else if (kind == "hash") {
            const size_t s = rest.rfind(' ');
            if (s == std::string::npos) return bad("hash <label> <hex> expected");
            Checkpoint c;
            c.label = rest.substr(0, s);
            c.hash = std::strtoull(rest.c_str() + s + 1, nullptr, 16);
            r.checkpoints.push_back(c);
        } else if (kind == "end") {
            r.end = rest;
        } else {
            return bad("unknown record " + kind);
        }
    }
    if (!header) {
        *error = path + ": empty";
        return false;
    }
    return true;
}

bool WriteReplay(const std::string& path, const Replay& h, const std::vector<Event>& events, const std::string& end,
                 std::string* error) {
    std::ofstream f(path, std::ios::binary);
    if (!f) {
        *error = "cannot write " + path;
        return false;
    }
    f << "h3replay 1\n";
    for (const std::string& c : h.comments) f << c << "\n";
    f << "map " << h.map;
    if (!h.mapSha.empty()) f << " sha256=" << h.mapSha;
    f << "\n";
    if (!h.exeSha.empty()) f << "exe sha256=" << h.exeSha << "\n";
    for (const Event& e : events) {
        if (e.checkpoint) f << "hash " << e.text << " " << Hex64(e.hash) << "\n";
        else f << "in " << e.text << "\n";
    }
    f << "end " << end << "\n";
    return bool(f);
}

std::vector<Step> NewGameSteps() {
    std::vector<Step> v;
    for (const char* line : {"click 620 70", "click 650 70", "click 495 553"}) {
        Step s;
        ParseStep(line, s);
        v.push_back(s);
    }
    return v;
}

std::string ThisExe() {
    char path[MAX_PATH];
    GetModuleFileNameA(nullptr, path, MAX_PATH);
    return path;
}

std::string Quote(const std::string& s) { return "\"" + s + "\""; }

int RunChild(const std::string& commandLine, int minutes, const std::string& logFile) {
    SECURITY_ATTRIBUTES sa{sizeof sa, nullptr, TRUE};
    HANDLE log = CreateFileA(logFile.c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_ALWAYS,
                             FILE_ATTRIBUTE_NORMAL, nullptr);
    STARTUPINFOA si{};
    si.cb = sizeof si;
    if (log != INVALID_HANDLE_VALUE) {
        si.dwFlags = STARTF_USESTDHANDLES;
        si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
        si.hStdOutput = log;
        si.hStdError = log;
    }
    PROCESS_INFORMATION pi{};
    std::vector<char> cl(commandLine.begin(), commandLine.end());
    cl.push_back(0);
    const BOOL ok = CreateProcessA(nullptr, cl.data(), nullptr, nullptr, log != INVALID_HANDLE_VALUE,
                                   IDLE_PRIORITY_CLASS | CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi);
    if (log != INVALID_HANDLE_VALUE) CloseHandle(log);
    if (!ok) return -2;
    int code = 0;
    if (WaitForSingleObject(pi.hProcess, DWORD(minutes) * 60000u) == WAIT_TIMEOUT) {
        TerminateProcess(pi.hProcess, 1);  // this child only (its handle; never by name)
        WaitForSingleObject(pi.hProcess, 10000);
        code = -1;
    } else {
        DWORD c = 0;
        GetExitCodeProcess(pi.hProcess, &c);
        code = int(c);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return code;
}

}  // namespace oracle
