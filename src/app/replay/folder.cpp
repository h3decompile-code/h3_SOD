#include "app/replay/folder.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <sstream>

#include "app/replay/tape.h"
#include "h3/res/gzip.h"
#include "h3/res/gzip_writer.h"

namespace app::replay {

namespace fs = std::filesystem;

namespace {

constexpr const char* kHeader = "h3rec 2";
bool Starts(const std::string& s, const char* with) { return s.rfind(with, 0) == 0; }
std::string After(const std::string& s, const char* with) { return s.substr(std::char_traits<char>::length(with)); }

template <typename... A>
std::string Format(const char* format, A... a) {
    char b[96];
    std::snprintf(b, sizeof b, format, a...);
    return b;
}

Bytes ReadFile(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(f), {}};
}
bool WriteFile(const fs::path& path, const void* p, size_t n) {
    std::ofstream f(path, std::ios::binary);
    f.write(static_cast<const char*>(p), std::streamsize(n));
    return f.good();
}
std::vector<std::string> ReadLines(const fs::path& path) {
    std::ifstream f(path, std::ios::binary);
    std::vector<std::string> lines;
    for (std::string l; std::getline(f, l);) {
        if (!l.empty() && l.back() == '\r') l.pop_back();
        lines.push_back(l);
    }
    return lines;
}

// The settings that hold at a place of the way: a segment's head is written from them.
struct Settings {
    std::string size, heroes, made;
    std::map<int, std::string> config, worths;
    bool worthsSaid = false;  // an older recording does not
    std::map<std::string, std::string> options;

    void Take(const std::string& line) {
        const auto pairs = [&](const std::string& text, auto& to) {
            std::istringstream words(text);
            for (std::string w; words >> w;)
                if (const size_t eq = w.find('='); eq != std::string::npos) to[std::atoi(w.c_str())] = w.substr(eq + 1);
        };
        if (Starts(line, "size ")) size = line;
        else if (Starts(line, "made ")) made = line;
        else if (Starts(line, "heroes ")) heroes = line;
        else if (Starts(line, "worths")) worths.clear(), worthsSaid = true, pairs(After(line, "worths"), worths);
        else if (Starts(line, "set worth ")) pairs(After(line, "set worth "), worths);
        else if (Starts(line, "config ")) pairs(After(line, "config "), config);
        else if (Starts(line, "set config ")) pairs(After(line, "set config "), config);
        else if (Starts(line, "set option ")) Option(After(line, "set option "));
        else if (Starts(line, "set hero ")) Hero(After(line, "set hero "));
    }
    void Option(const std::string& pair) {
        if (const size_t eq = pair.find('='); eq != std::string::npos) options[pair.substr(0, eq)] = pair.substr(eq + 1);
    }
    void Hero(const std::string& pair) {
        constexpr size_t kDigits = 8;
        const size_t eq = pair.find('=');
        const size_t at = std::char_traits<char>::length("heroes ") + size_t(std::atoi(pair.c_str())) * (kDigits + 1);
        if (eq != std::string::npos && at + kDigits <= heroes.size()) heroes.replace(at, kDigits, pair.substr(eq + 1));
    }
    std::string OptionsText() const {
        std::string text;
        for (const auto& [key, value] : options) text += key + "=" + value + "\n";
        return text;
    }
    // What a head says besides the options.
    std::vector<std::string> Lines() const {
        std::vector<std::string> lines{size, ConfigLine(), heroes};
        if (!worthsSaid) return lines;
        lines.push_back("worths");
        for (const auto& [i, value] : worths) lines.back() += " " + std::to_string(i) + "=" + value;
        return lines;
    }
    std::string ConfigLine() const {
        std::string line = "config";
        for (const auto& [i, value] : config) line += " " + std::to_string(i) + "=" + value;
        return line;
    }
};

// The state is one of a turn's beginning: its lines say so.
bool AtTurn(const Store& s, uint32_t snapshot) {
    Snapshot shot;
    return s.ReadSnapshot(snapshot, shot) && std::any_of(shot.lines.begin(), shot.lines.end(), [](const std::string& l) { return Starts(l, "turn "); });
}

}  // namespace

Bytes PackedGame(const Bytes& game, bool quickly) {
    h3::res::GzWriter gz;
    if (!gz.OpenMemory(quickly ? "wb0+" : "wb6+")) return {};
    if (!game.empty()) gz.Write(game.data(), unsigned(game.size()));
    gz.Close();
    return gz.Data();
}

Bytes UnpackedGame(const Bytes& file) {
    h3::res::GzReader gz;
    gz.OpenMemory(file.data(), file.size());
    return gz.Data();
}

bool TextOf(const Store& s, uint32_t after, WayText& out, Cut cut) {
    out = {};
    std::vector<uint32_t> way;
    if (!s.Way(after, way)) return false;
    way.insert(way.begin(), 0);
    // The states and the saves by the place they stand at.
    std::map<uint32_t, std::vector<uint32_t>> states;
    std::map<uint32_t, SaveMark> saves;
    for (const Block& b : s.Blocks())
        if (b.type == BlockType::kSnapshot) states[b.after].push_back(b.id);
    for (SaveMark& m : s.Saves())
        if (!m.automatic || !saves.count(m.after)) saves[m.after] = std::move(m);
    Settings settings;
    std::set<std::string> optionFiles;
    int saveNumber = 0;
    // `lines`: what follows there; after a load the settings that changed with it come first and belong to the head.
    const auto begin = [&](uint32_t snapshot, const std::string& name, bool loaded, std::vector<std::string>& lines) {
        Snapshot shot;
        if (!s.ReadSnapshot(snapshot, shot)) return false;
        settings.made.clear();  // older builds do not say it
        for (const std::string& l : shot.lines) settings.Take(l);
        size_t told = !lines.empty() && lines[0] == "load" ? 1 : 0;
        while (told && told < lines.size() && (Starts(lines[told], "set ") || Starts(lines[told], "made ") || Starts(lines[told], "size ") || Starts(lines[told], "config ") || Starts(lines[told], "heroes ") || Starts(lines[told], "worths")))
            settings.Take(lines[told++]);
        lines.erase(lines.begin(), lines.begin() + ptrdiff_t(told));
        if (!out.segments.empty()) out.segments.back().lines.push_back("end " + name);
        const std::string options = settings.OptionsText();
        const std::string optionFile =
            Format("options_%016llx.txt", static_cast<unsigned long long>(Fnv({options.begin(), options.end()})));
        if (optionFiles.insert(optionFile).second) out.options.push_back({optionFile, options});
        out.states.push_back({name, snapshot});
        WaySegment seg;
        seg.name = Format("seg_%04d.txt", int(out.segments.size()) + 1);
        seg.lines = {kHeader, "save " + name};
        if (loaded) seg.lines.push_back("loaded");
        if (!settings.made.empty()) seg.lines.push_back(settings.made);
        for (const std::string& l : settings.Lines()) seg.lines.push_back(l);
        seg.lines.push_back("options " + optionFile);
        out.segments.push_back(std::move(seg));
        return true;
    };
    for (size_t i = 0; i < way.size(); ++i) {
        const uint32_t place = way[i];
        std::vector<std::string> lines;
        const Block* next = i + 1 < way.size() ? s.Find(way[i + 1]) : nullptr;
        if (next && !s.Steps(*next, lines)) return false;
        const bool load = !lines.empty() && lines[0] == "load";
        const auto here = states.find(place);
        const auto save = saves.find(place);
        // The state of a save is the one written right before it: another can follow at the same place. The turns' ones are told from it
        // by their "turn" line.
        const auto savesOwn = [&] {
            uint32_t own = here->second.back();
            if (save != saves.end())
                for (const uint32_t id : here->second)
                    if (id < save->second.id) own = id;
            return own;
        };
        const bool turn = !lines.empty() && Starts(lines[0], "turn ");
        bool startsHere = false;  // a segment begins at this place
        bool startsTurn = false;  // a new game's first state is its first turn's
        if (!place || load || (save != saves.end() && !save->second.automatic && here != states.end())) {
            if (here == states.end()) return false;
            const std::string name = save != saves.end() ? save->second.name : "start";
            const std::string file = Format("%04d_", ++saveNumber) + name + (fs::path(name).has_extension() ? "" : ".GM1");
            if (!begin(place ? savesOwn() : here->second.front(), file, load || !place, lines)) return false;
            startsHere = true;
            startsTurn = !place && turn && AtTurn(s, here->second.front());
        } else if (save != saves.end() && save->second.automatic) {
            out.segments.back().lines.push_back("saved " + save->second.name);
            out.segments.back().blocks.resize(out.segments.back().lines.size(), 0);
            out.automatic.push_back(here != states.end() ? savesOwn() : 0);
        }
        if (startsTurn) lines[0] += " file " + out.states.back().first;
        const bool humansTurn = turn && lines[0].find(" human ") != std::string::npos;
        if (place && next && !load && here != states.end() && lines[0].rfind("end", 0) != 0 && !startsHere &&
            (humansTurn ? cut != Cut::kSaves : !turn && cut == Cut::kStates)) {
            const std::string file = Format("%04d_", ++saveNumber) + (turn ? "turn" : "state") + Format("_%u.GM1", here->second.back());
            if (!begin(here->second.back(), file, false, lines)) return false;
            if (turn) lines[0] += " file " + file;
            startsHere = true;
        }
        if (startsHere) {
            // the state is the segment's own
        } else if (turn && here != states.end() && place) {
            int day = 0, player = 0;
            if (std::sscanf(lines[0].c_str(), "turn %d %d", &day, &player) == 2) {
                std::string file = Format("turn_%04d_%d.GM1", day, player);
                // A day played again after a load begins more than once.
                if (std::any_of(out.states.begin(), out.states.end(), [&](const auto& known) { return known.first == file; }))
                    file = Format("turn_%04d_%d_%u.GM1", day, player, here->second.back());
                out.states.push_back({file, here->second.back()});
                lines[0] += " file " + file;
            }
        } else if (place && here != states.end() && next && !(save != saves.end())) {
            const std::string file = Format("state_%u.GM1", here->second.back());
            out.states.push_back({file, here->second.back()});
            lines.insert(lines.begin(), "state " + file);
        }
        for (const std::string& l : lines) {
            settings.Take(l);
            if (l == "load" || Starts(l, "made ") || Starts(l, "size ") || Starts(l, "config ") || Starts(l, "heroes ") || Starts(l, "worths")) continue;  // in the head
            WaySegment& seg = out.segments.back();
            seg.lines.push_back(l);
            seg.blocks.resize(seg.lines.size(), 0);
            seg.blocks.back() = next->id;
        }
    }
    for (WaySegment& seg : out.segments) seg.blocks.resize(seg.lines.size(), 0);
    return true;
}

bool RecordingOf(const WayText& text, Recording& out, std::string* error) {
    out = {};
    for (const WaySegment& seg : text.segments) {
        std::string all;
        for (const std::string& l : seg.lines) all += l + "\n";
        Segment s;
        if (!ParseSegment(all, seg.name, s, error)) return false;
        uint32_t block = 0, inBlock = 0;
        for (Step& step : s.steps) {
            const uint32_t its = seg.blocks[size_t(step.line) - 1];
            inBlock = its == block ? inBlock + 1 : 0;
            step.block = block = its;
            step.inBlock = inBlock;
        }
        out.segments.push_back(std::move(s));
    }
    return true;
}

bool UnpackFolder(const Store& s, uint32_t after, const std::string& folder, std::string* error, Cut cut) {
    const auto fail = [&](const std::string& why) {
        if (error) *error = why;
        return false;
    };
    WayText text;
    if (!TextOf(s, after, text, cut)) return fail("the way is not whole");
    std::error_code ec;
    fs::create_directories(fs::path(folder), ec);
    std::string index = std::string(kHeader) + "\n";
    for (const WaySegment& seg : text.segments) {
        index += seg.name + "\n";
        std::string all;
        for (const std::string& l : seg.lines) all += l + "\n";
        if (!WriteFile(fs::path(folder) / seg.name, all.data(), all.size())) return fail(seg.name);
    }
    for (const auto& [name, options] : text.options) WriteFile(fs::path(folder) / name, options.data(), options.size());
    for (const auto& [name, id] : text.states) {
        Snapshot shot;
        if (!s.ReadSnapshot(id, shot)) return fail(name);
        const Bytes file = PackedGame(shot.game);
        if (!WriteFile(fs::path(folder) / name, file.data(), file.size())) return fail(name);
    }
    return WriteFile(fs::path(folder) / "line.txt", index.data(), index.size()) || fail("line.txt");
}

bool PackFolder(const std::string& folder, const std::string& file, std::string* error) {
    const auto fail = [&](const std::string& why) {
        if (error) *error = why;
        return false;
    };
    const fs::path root(folder);
    const std::vector<std::string> index = ReadLines(root / "line.txt");
    if (index.empty() || index[0] != kHeader) return fail("line.txt");
    Tape tape;
    Settings settings;
    bool started = false;
    const auto state = [&](const std::string& name, Snapshot& out) {
        out.game = UnpackedGame(ReadFile(root / name));
        out.lines = settings.Lines();
        if (!settings.made.empty()) out.lines.push_back(settings.made);
        for (const auto& [key, value] : settings.options) out.lines.push_back("set option " + key + "=" + value);
        return !out.game.empty();
    };
    const auto mark = [&](const std::string& name, bool automatic) {
        const Bytes bytes = ReadFile(root / name);
        SaveMark m;
        m.hash = Fnv(bytes), m.size = bytes.size(), m.automatic = automatic;
        m.name = name.size() > 5 && name[4] == '_' ? name.substr(5) : name;  // NNNN_
        return m;
    };
    for (size_t i = 1; i < index.size(); ++i) {
        if (index[i].empty()) continue;
        const std::vector<std::string> lines = ReadLines(root / index[i]);
        std::string save;
        bool loaded = false, head = true;
        for (const std::string& l : lines) {
            if (l == kHeader) continue;
            if (Starts(l, "save ")) save = After(l, "save ");
            else if (l == "loaded") loaded = true;
            else if (Starts(l, "options ")) {
                const Settings before = settings;
                settings.options.clear();
                for (const std::string& o : ReadLines(root / After(l, "options "))) settings.Option(o);
                head = false;
                Snapshot shot;
                if (!state(save, shot)) return fail(save);
                if (!started) {
                    if (!tape.Start(file, {"kind single", "from save"}, shot, 1)) return fail(file + ": " + tape.File().Error());
                    started = true;
                } else {
                    tape.State(shot);
                }
                tape.Saved(mark(save, false));
                if (loaded && i > 1) {
                    tape.Line("load");
                    if (settings.made != before.made) tape.Line(settings.made);
                    if (settings.size != before.size) tape.Line(settings.size);
                    if (settings.config != before.config) tape.Line(settings.ConfigLine());
                    if (settings.heroes != before.heroes) tape.Line(settings.heroes);
                    if (settings.worthsSaid && settings.worths != before.worths) tape.Line(settings.Lines().back());
                    for (const auto& [key, value] : settings.options)
                        if (const auto old = before.options.find(key); old == before.options.end() || old->second != value)
                            tape.Line("set option " + key + "=" + value);
                }
            } else if (head) {
                settings.Take(l);
            } else if (Starts(l, "saved ")) {
                Snapshot shot;
                const std::string name = After(l, "saved ");
                if (state(name, shot)) tape.Saved(mark(name, true));
            } else if (Starts(l, "end ")) {
                continue;  // the next segment begins with it
            } else if (Starts(l, "turn ")) {
                tape.SetDay(uint32_t(std::atoi(After(l, "turn ").c_str())));
                const size_t at = l.find(" file ");
                Snapshot shot;
                if (at != std::string::npos && state(l.substr(at + 6), shot)) {
                    shot.lines.push_back(l.substr(0, at));
                    tape.State(shot);
                }
                tape.Line(l.substr(0, at));
            } else {
                settings.Take(l);
                tape.Line(l);
            }
        }
    }
    if (!started) return fail("nothing in it");
    // Where the recording stops, without a save: its last steps would be on no way.
    SaveMark last;
    last.name = "end", last.automatic = true;
    tape.Saved(last);
    if (tape.Failed()) return fail(file);
    tape.Close();
    return true;
}

}  // namespace app::replay
