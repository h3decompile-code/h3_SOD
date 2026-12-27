#include "app/replay/store.h"

#include <io.h>
#include <share.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <random>
#include <set>
#include <sstream>

#include "h3/res/inflate.h"

namespace app::replay {

namespace fs = std::filesystem;

namespace {

constexpr char kFileMark[] = "H3REPLAY";
constexpr char kBlockMark[] = "H3Bk";
constexpr size_t kFileMarkSize = sizeof kFileMark - 1, kBlockMarkSize = sizeof kBlockMark - 1;
constexpr uint16_t kVersion = 3, kOldestReader = 3;
constexpr size_t kFileHead = kFileMarkSize + 2 + 2 + std::tuple_size_v<GameId>;
constexpr size_t kBlockHead = kBlockMarkSize + 1 + 1 + 2 + 4 * 8;  // the sum is its last word
constexpr size_t kSumSize = 4;
constexpr uint32_t kLargest = 256u << 20;  // no contents are so big: a header that says so is none
constexpr uint8_t kStored = 0, kDeflate = 1;
// A snapshot that comes out bigger than this against the last middle one becomes a middle one itself; a middle one bigger than this part of
// a full one becomes a full one.
constexpr size_t kMiddleAbove = 16 * 1024;
constexpr size_t kFullPart = 4;
constexpr int kDeepest = 8;  // more differences on one another than any writer makes

Bytes Head(const Block& b) {
    Bytes h(kBlockMark, kBlockMark + kBlockMarkSize);
    h.push_back(uint8_t(b.type));
    h.push_back(b.packing);
    PutWord(h, b.flags, 2);
    for (const uint32_t v : {b.id, b.after, b.base, b.steps, b.day, b.packed, b.raw}) PutWord(h, v, 4);
    return h;
}

// A header without its sum; false: none.
bool ParseHead(const uint8_t* p, Block& b, uint32_t& sum) {
    if (std::memcmp(p, kBlockMark, kBlockMarkSize) != 0) return false;
    ByteReader in(p + kBlockMarkSize, kBlockHead - kBlockMarkSize);
    b.type = BlockType(in.Byte());
    b.packing = in.Byte();
    b.flags = uint16_t(in.Word(2));
    for (uint32_t* v : {&b.id, &b.after, &b.base, &b.steps, &b.day, &b.packed, &b.raw}) *v = uint32_t(in.Word(4));
    sum = uint32_t(in.Word(4));
    return b.packed <= kLargest && b.raw <= kLargest && b.id;
}

Bytes Joined(const std::vector<std::string>& lines) {
    Bytes out;
    for (const std::string& l : lines) {
        out.insert(out.end(), l.begin(), l.end());
        out.push_back('\n');
    }
    return out;
}
std::vector<std::string> Split(const uint8_t* p, size_t n) {
    std::vector<std::string> lines;
    std::istringstream in(std::string(p, p + n));
    for (std::string l; std::getline(in, l);) lines.push_back(l);
    return lines;
}

Bytes SnapshotBytes(const Snapshot& s) {
    Bytes raw;
    raw.reserve(s.game.size() + s.game.size() / kFullPart);
    PutWord(raw, s.game.size(), 4);
    raw.insert(raw.end(), s.game.begin(), s.game.end());
    const Bytes lines = Joined(s.lines);
    raw.insert(raw.end(), lines.begin(), lines.end());
    return raw;
}

Bytes FileHead(const GameId& game) {
    Bytes head(kFileMark, kFileMark + kFileMarkSize);
    PutWord(head, kVersion, 2);
    PutWord(head, kOldestReader, 2);
    head.insert(head.end(), game.begin(), game.end());
    return head;
}

}  // namespace

bool Store::Fail(const std::string& why) {
    error_ = why;
    return false;
}

GameId NewGameId() {
    GameId id;
    std::random_device chance;
    for (uint8_t& b : id) b = uint8_t(chance());
    return id;
}

bool Store::Create(const std::string& path, const GameId& game) {
    Close();
    path_ = path;
    std::error_code ec;
    if (fs::exists(fs::path(path), ec)) return Fail("exists");
    file_ = _fsopen(path.c_str(), "w+b", _SH_DENYWR);
    if (!file_) return Fail("cannot be made");
    writing_ = true;
    game_ = game;
    const Bytes head = FileHead(game);
    if (std::fwrite(head.data(), 1, head.size(), file_) != head.size() || std::fflush(file_) != 0) {
        Close();
        return Fail("cannot be written");
    }
    end_ = head.size();
    return true;
}

bool Store::CreateHeld(const std::string& path, const GameId& game) {
    Close();
    path_ = path;
    game_ = game;
    writing_ = holding_ = true;
    held_ = FileHead(game);
    end_ = held_.size();
    return true;
}

void Store::Hold() {
    if (!writing_ || holding_) return;
    holding_ = true;
    heldFrom_ = end_;
}

bool Store::HeldBlock(uint32_t id) const {
    const Block* b = Find(id);
    return holding_ && b && b->at >= heldFrom_;
}

bool Store::Commit() {
    if (!holding_) return true;
    if (!file_) {
        constexpr int kTries = 10;
        const std::string base = path_.substr(0, path_.size() - fs::path(path_).extension().string().size()), end = path_.substr(base.size());
        for (int i = 1; i <= kTries && !file_; ++i) {
            const std::string path = i > 1 ? base + "_" + std::to_string(i) + end : path_;
            std::error_code ec;
            if (fs::exists(fs::path(path), ec)) continue;
            file_ = _fsopen(path.c_str(), "w+b", _SH_DENYWR);
            if (!file_) break;
            path_ = path;
        }
        if (!file_) return Fail("cannot be made");
    }
    if (_fseeki64(file_, int64_t(heldFrom_), SEEK_SET) != 0 || std::fwrite(held_.data(), 1, held_.size(), file_) != held_.size() || std::fflush(file_) != 0) {
        std::clearerr(file_);
        (void)_chsize_s(_fileno(file_), int64_t(heldFrom_));
        if (!heldFrom_) {  // the file was made just now
            std::fclose(file_);
            file_ = nullptr;
            std::error_code ec;
            fs::remove(fs::path(path_), ec);
        }
        return Fail("cannot be written");
    }
    holding_ = false;
    Bytes().swap(held_);
    heldFrom_ = 0;
    return true;
}

bool Store::Open(const std::string& path, bool write) {
    Close();
    path_ = path;
    file_ = _fsopen(path.c_str(), write ? "r+b" : "rb", write ? _SH_DENYWR : _SH_DENYNO);
    if (!file_) return Fail(write ? "in use or not there" : "not there");
    writing_ = write;
    if (!ReadHeaders()) {
        const std::string why = error_;
        Close();
        return Fail(why);
    }
    return true;
}

void Store::Close() {
    if (file_) std::fclose(file_);
    file_ = nullptr;
    writing_ = holding_ = false;
    Bytes().swap(held_);
    heldFrom_ = 0;
    blocks_.clear();
    byId_.clear();
    kept_ = {};
    end_ = damaged_ = lastHash_ = 0;
    full_ = middle_ = last_ = lastAfter_ = 0;
    nextId_ = 1;
    error_.clear();
}

bool Store::ReadAt(uint64_t at, void* p, size_t n) const {
    if (holding_ && at >= heldFrom_) {
        const uint64_t from = at - heldFrom_;
        if (from + n > held_.size()) return false;
        std::copy_n(held_.data() + from, n, static_cast<uint8_t*>(p));
        return true;
    }
    return file_ && _fseeki64(file_, int64_t(at), SEEK_SET) == 0 && std::fread(p, 1, n, file_) == n;
}

// The headers one after another; the contents' sums only where something is wrong, and at the last block (a write that was cut).
bool Store::ReadHeaders() {
    uint8_t head[kFileHead];
    _fseeki64(file_, 0, SEEK_END);
    const uint64_t size = uint64_t(_ftelli64(file_));
    if (!ReadAt(0, head, sizeof head) || std::memcmp(head, kFileMark, kFileMarkSize) != 0) return Fail("no recording");
    ByteReader in(head + kFileMarkSize, sizeof head - kFileMarkSize);
    in.Word(2);
    if (in.Word(2) > kVersion) return Fail("made by a later version");
    std::copy_n(in.Take(game_.size()), game_.size(), game_.begin());

    const auto sound = [&](const Block& b, uint32_t sum) {
        Bytes all = Head(b);
        const size_t at = all.size();
        all.resize(at + b.packed);
        if (b.packed && !ReadAt(b.at, all.data() + at, b.packed)) return false;
        return h3::res::Crc32(all.data(), all.size()) == sum;
    };
    uint64_t at = kFileHead;
    end_ = at;
    bool lost = false;  // looking for the next sound block
    while (at + kBlockHead <= size) {
        uint8_t raw[kBlockHead];
        Block b;
        uint32_t sum = 0;
        const bool read = ReadAt(at, raw, sizeof raw) && ParseHead(raw, b, sum);
        b.at = at + kBlockHead;
        const uint64_t next = b.at + b.packed;
        if (!read || next > size || ((lost || next + kBlockHead > size) && !sound(b, sum))) {
            lost = true;
            // The next mark, by pieces of the file.
            constexpr size_t kPiece = 64 * 1024;
            Bytes piece(kPiece);
            uint64_t found = size;
            for (uint64_t from = at + 1; from + kBlockMarkSize <= size && found == size; from += kPiece - kBlockMarkSize + 1) {
                const size_t n = size_t(std::min<uint64_t>(kPiece, size - from));
                if (!ReadAt(from, piece.data(), n)) break;
                const auto hit = std::search(piece.begin(), piece.begin() + ptrdiff_t(n), kBlockMark, kBlockMark + kBlockMarkSize);
                if (hit != piece.begin() + ptrdiff_t(n)) found = from + uint64_t(hit - piece.begin());
            }
            at = found;
            continue;
        }
        lost = false;
        damaged_ += at - end_;
        byId_[b.id] = blocks_.size();
        blocks_.push_back(b);
        nextId_ = std::max(nextId_, b.id + 1);
        if (b.type == BlockType::kSnapshot) {
            last_ = b.id, lastAfter_ = b.after;
            const Block* base = Find(b.base);
            if (!b.base)
                full_ = b.id, middle_ = 0;
            else if (base && !base->base)
                middle_ = b.id;
        }
        at = end_ = next;
    }
    damaged_ += size - end_;
    if (writing_ && end_ < size && _chsize_s(_fileno(file_), int64_t(end_)) != 0) return Fail("cannot be written");
    return true;
}

const Block* Store::Find(uint32_t id) const {
    const auto it = byId_.find(id);
    return it == byId_.end() ? nullptr : &blocks_[it->second];
}

bool Store::Contents(const Block& b, Bytes& out) const {
    Bytes all = Head(b);
    const size_t at = all.size();
    all.resize(at + b.packed + kSumSize);
    uint8_t sum[kSumSize];
    if (!ReadAt(b.at - kSumSize, sum, kSumSize) || (b.packed && !ReadAt(b.at, all.data() + at, b.packed))) return false;
    ByteReader wanted(sum, kSumSize);
    if (h3::res::Crc32(all.data(), at + b.packed) != uint32_t(wanted.Word(int(kSumSize)))) return false;
    if (b.packing == kDeflate) return Inflated(all.data() + at, b.packed, b.raw, out);
    out.assign(all.begin() + ptrdiff_t(at), all.begin() + ptrdiff_t(at + b.packed));
    return b.packing == kStored;
}

uint32_t Store::Append(Block b, const Bytes& contents) {
    if (!writing_) return 0;
    if (!b.id) b.id = nextId_;
    b.raw = uint32_t(contents.size());
    const Bytes deflated = b.type == BlockType::kSteps ? Bytes() : Deflated(contents);  // the steps are packed already
    const bool smaller = !deflated.empty() && deflated.size() < contents.size();
    b.packing = smaller ? kDeflate : kStored;
    const Bytes& body = smaller ? deflated : contents;
    b.packed = uint32_t(body.size());
    Bytes all = Head(b);
    all.insert(all.end(), body.begin(), body.end());
    const uint32_t sum = h3::res::Crc32(all.data(), all.size());
    Bytes sumBytes;
    PutWord(sumBytes, sum, int(kSumSize));
    all.insert(all.begin() + ptrdiff_t(kBlockHead - kSumSize), sumBytes.begin(), sumBytes.end());
    if (holding_) {
        held_.insert(held_.end(), all.begin(), all.end());
    } else if (_fseeki64(file_, int64_t(end_), SEEK_SET) != 0 || std::fwrite(all.data(), 1, all.size(), file_) != all.size() ||
        std::fflush(file_) != 0) {
        std::clearerr(file_);
        (void)_chsize_s(_fileno(file_), int64_t(end_));
        Fail("cannot be written");
        return 0;
    }
    b.at = end_ + kBlockHead;
    end_ += all.size();
    byId_[b.id] = blocks_.size();
    blocks_.push_back(b);
    nextId_ = std::max(nextId_, b.id + 1);
    return b.id;
}

uint32_t Store::AppendSteps(uint32_t after, const std::vector<std::string>& lines, uint32_t day, uint32_t id) {
    Block b;
    b.type = BlockType::kSteps;
    b.id = id;
    b.after = after;
    b.day = day;
    for (const std::string& l : lines) {
        const auto starts = [&](const char* with) { return l.rfind(with, 0) == 0; };
        b.steps += starts("in ");
        b.flags |= starts("cheat ") ? kHasCheat : starts("battle ") ? kHasBattle : starts("set option ") ? kHasOption : 0;
    }
    return Append(b, PackLines(lines));
}

uint32_t Store::AppendSnapshot(uint32_t after, const Snapshot& s, uint32_t day, uint32_t id) {
    Bytes raw = SnapshotBytes(s);
    const uint64_t hash = Fnv(raw);
    if (last_ && lastAfter_ == after && lastHash_ == hash && !id) return last_;
    Block b;
    b.type = BlockType::kSnapshot;
    b.id = id;
    b.after = after;
    b.day = day;
    Bytes contents;
    const auto against = [&](uint32_t base, size_t most) {
        Bytes from;
        if (!base || !RawSnapshot(base, from, 0)) return false;
        contents = Difference(from, raw);
        b.base = base;
        return contents.size() <= most || Deflated(contents).size() <= most;
    };
    const Block* full = Find(full_);
    const bool small = against(middle_, kMiddleAbove) || (full && against(full_, full->packed / kFullPart));
    if (!small) b.base = 0, contents = raw;
    id = Append(b, contents);
    if (!id) return 0;
    if (!b.base) {
        full_ = id, middle_ = 0;
        kept_[0] = {id, std::move(raw)};
    } else if (b.base == full_) {
        middle_ = id;
        kept_[1] = {id, std::move(raw)};
    }
    last_ = id, lastAfter_ = after, lastHash_ = hash;
    return id;
}

uint32_t Store::AppendSave(const SaveMark& s) {
    Block b;
    b.type = BlockType::kSave;
    b.flags = s.automatic ? kAutomatic : 0;
    b.after = s.after;
    b.day = s.day;
    Bytes c;
    PutWord(c, s.hash, sizeof s.hash);
    PutNumber(c, s.size);
    PutSigned(c, s.time);
    c.insert(c.end(), s.name.begin(), s.name.end());
    return Append(b, c);
}

uint32_t Store::AppendComment(const Comment& c) {
    Block b;
    b.type = BlockType::kComment;
    b.after = c.block;
    Bytes out;
    PutNumber(out, c.step);
    PutNumber(out, c.author.size());
    out.insert(out.end(), c.author.begin(), c.author.end());
    out.insert(out.end(), c.text.begin(), c.text.end());
    return Append(b, out);
}

uint32_t Store::AppendText(BlockType type, uint32_t after, const std::vector<std::string>& lines) {
    Block b;
    b.type = type;
    b.after = after;
    return Append(b, Joined(lines));
}

bool Store::Steps(const Block& b, std::vector<std::string>& lines) const {
    Bytes c;
    return Contents(b, c) && UnpackLines(c, lines);
}

bool Store::Text(const Block& b, std::vector<std::string>& lines) const {
    Bytes c;
    if (!Contents(b, c)) return false;
    lines = Split(c.data(), c.size());
    return true;
}

bool Store::RawSnapshot(uint32_t id, Bytes& out, int depth) const {
    for (const Kept& k : kept_)
        if (k.id == id) {
            out = k.bytes;
            return true;
        }
    const Block* b = Find(id);
    if (!b || b->type != BlockType::kSnapshot || depth > kDeepest) return false;
    if (!b->base) {
        if (!Contents(*b, out)) return false;
        kept_[0] = {id, out};
        return true;
    }
    Bytes base, difference;
    if (!RawSnapshot(b->base, base, depth + 1) || !Contents(*b, difference) || !ApplyDifference(base, difference, out)) return false;
    if (const Block* under = Find(b->base); under && !under->base) kept_[1] = {id, out};
    return true;
}

bool Store::ReadSnapshot(uint32_t id, Snapshot& out) const {
    Bytes raw;
    if (!RawSnapshot(id, raw, 0)) return false;
    ByteReader in(raw);
    const size_t n = size_t(in.Word(4));
    const uint8_t* game = in.Take(n);
    if (!game) return false;
    out.game.assign(game, game + n);
    out.lines = Split(in.p, in.left);
    return true;
}

std::vector<SaveMark> Store::Saves() const {
    std::vector<SaveMark> all;
    for (const Block& b : blocks_) {
        Bytes c;
        if (b.type != BlockType::kSave || !Contents(b, c)) continue;
        ByteReader in(c);
        SaveMark s;
        s.id = b.id, s.after = b.after, s.day = b.day, s.automatic = (b.flags & kAutomatic) != 0;
        s.hash = in.Word(sizeof s.hash);
        s.size = in.Number();
        s.time = in.Signed();
        if (!in.ok) continue;
        s.name.assign(in.p, in.p + in.left);
        all.push_back(std::move(s));
    }
    return all;
}

SaveMark Store::FindSave(uint64_t hash, uint64_t size) const {
    SaveMark found;
    for (SaveMark& s : Saves())
        if (s.hash == hash && s.size == size) found = std::move(s);
    return found;
}

std::vector<Comment> Store::Comments() const {
    std::map<std::pair<uint32_t, uint32_t>, Comment> stand;
    for (const Block& b : blocks_) {
        Bytes c;
        if (b.type != BlockType::kComment || !Contents(b, c)) continue;
        ByteReader in(c);
        Comment one;
        one.block = b.after;
        one.step = uint32_t(in.Number());
        const size_t n = size_t(in.Number());
        const uint8_t* author = in.Take(n);
        if (!author) continue;
        one.author.assign(author, author + n);
        one.text.assign(in.p, in.p + in.left);
        if (one.text.empty())
            stand.erase({one.block, one.step});
        else
            stand[{one.block, one.step}] = one;
    }
    std::vector<Comment> all;
    for (auto& [where, c] : stand) all.push_back(std::move(c));
    return all;
}

bool Store::Way(uint32_t last, std::vector<uint32_t>& ids) const {
    ids.clear();
    // Ids only grow along a way, so a ring cannot keep it here.
    for (uint32_t id = last; id;) {
        const Block* b = Find(id);
        if (!b || b->type != BlockType::kSteps || b->after >= id) return false;
        ids.push_back(id);
        id = b->after;
    }
    std::reverse(ids.begin(), ids.end());
    return true;
}

// --- cleaning ---

std::set<uint32_t> Passed(const Store& s, const std::set<uint32_t>& steps) {
    std::set<uint32_t> places;
    for (const Block& b : s.Blocks())
        if (b.type == BlockType::kSteps && steps.count(b.id)) places.insert(b.after);
    return places;
}

bool CopyWays(const Store& from, const std::vector<uint32_t>& saves, const std::string& to, std::string* error, uint32_t tip) {
    const auto fail = [&](const std::string& why) {
        if (error) *error = why;
        return false;
    };
    const std::set<uint32_t> chosen(saves.begin(), saves.end());
    std::set<uint32_t> steps = {0};  // what stands at the start stays
    for (const uint32_t id : chosen) {
        const Block* save = from.Find(id);
        std::vector<uint32_t> way;
        if (!save || save->type != BlockType::kSave || !from.Way(save->after, way)) return fail("a piece of the way is missing");
        steps.insert(way.begin(), way.end());
    }
    if (std::vector<uint32_t> way; tip) {
        if (!from.Way(tip, way)) return fail("a piece of the way is missing");
        steps.insert(way.begin(), way.end());
    }
    const std::set<uint32_t> passed = Passed(from, steps);
    Store out;
    if (!out.Create(to, from.Game())) return fail(out.Error());
    for (const Block& b : from.Blocks()) {
        const uint32_t place = b.type == BlockType::kSteps ? b.id : b.after;
        if (!steps.count(place) || (b.type == BlockType::kSave && !chosen.count(b.id) && !passed.count(b.after))) continue;
        if (b.type == BlockType::kModState && !out.Find(b.base)) continue;
        uint32_t written = 0;
        // Its base went away: made anew against what is there.
        if (b.type == BlockType::kSnapshot) {
            Snapshot s;
            if (!from.ReadSnapshot(b.id, s)) return fail("a snapshot is broken");
            written = out.AppendSnapshot(b.after, s, b.day, b.id);
        } else {
            Bytes c;
            if (!from.Contents(b, c)) return fail("a block is broken");
            written = out.Append(b, c);
        }
        if (!written) return fail(out.Error());
    }
    return true;
}

bool KeepWays(const std::string& path, const std::vector<uint32_t>& saves, std::string* error, uint32_t tip) {
    const std::string aside = path + ".new";
    std::error_code ec;
    fs::remove(fs::path(aside), ec);  // of a cleaning that was cut
    {
        Store from;
        if (!from.Open(path, true)) {  // for writing: nobody else is at it
            if (error) *error = from.Error();
            return false;
        }
        if (!CopyWays(from, saves, aside, error, tip)) {
            fs::remove(fs::path(aside), ec);
            return false;
        }
    }
    fs::rename(fs::path(aside), fs::path(path), ec);
    if (!ec) return true;
    if (error) *error = ec.message();
    fs::remove(fs::path(aside), ec);
    return false;
}

bool Clean(const std::string& path, std::string* error) {
    std::vector<uint32_t> saves;
    {
        Store s;
        if (!s.Open(path, false)) {
            if (error) *error = s.Error();
            return false;
        }
        for (const SaveMark& m : s.Saves()) saves.push_back(m.id);
        const bool ended = std::any_of(s.Blocks().begin(), s.Blocks().end(), [](const Block& b) { return b.type == BlockType::kEnd; });
        if (ended || saves.empty()) return true;
    }
    return KeepWays(path, saves, error);
}

bool Check(const Store& s, std::string* error) {
    const auto fail = [&](const std::string& what, uint32_t id) {
        if (error) *error = what + (id ? " " + std::to_string(id) : "");
        return false;
    };
    if (s.Damaged()) return fail("damaged bytes: " + std::to_string(s.Damaged()), 0);
    for (const Block& b : s.Blocks()) {
        Bytes c;
        if (!s.Contents(b, c)) return fail("block", b.id);
        std::vector<std::string> lines;
        std::vector<uint32_t> way;
        Snapshot shot;
        if (b.type == BlockType::kSteps && !UnpackLines(c, lines)) return fail("steps", b.id);
        if (b.type == BlockType::kSnapshot && !s.ReadSnapshot(b.id, shot)) return fail("snapshot", b.id);
        if (!s.Way(b.type == BlockType::kSteps ? b.id : b.after, way)) return fail("the way to block", b.id);
    }
    return true;
}

}  // namespace app::replay
