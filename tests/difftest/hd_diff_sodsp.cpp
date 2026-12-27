// HD stand diff tests of SoD_SP's options: the image's function with HD Mod and SoD_SP loaded (SoD_SP's own option
// byte set to each state) against ours with the same h3::mod option.
#include <windows.h>

#include <array>
#include <memory>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/hd_options.h"
#include "difftest/hd_stand.h"
#include "difftest/ref_image.h"
#include "h3/content/ids.h"
#include "h3/core/random.h"
#include "h3/game/hero_skills.h"
#include "h3/game/town_data.h"
#include "h3/map/h3m_objects.h"
#include "h3/map/sodsp_records.h"
#include "h3/mod/options.h"
#include "h3/mod/sodsp_blob.h"
#include "h3/mod/sodsp_state.h"
#include "test.h"

namespace {

constexpr ref::Addr kGiveResource = {0x4e3870, 0};  // thiscall hero::giveResource(resource, amount)
constexpr ref::Addr kArmySwap = {0x44aa30, 0};      // thiscall armyGroup::swap(srcIndex, dest*, destIndex)
constexpr uint32_t kGame = 0x699538;                // game* g_game
constexpr uint32_t kCurrentPlayer = 0x69ccfc;       // playerData* g_currentPlayer
constexpr uint32_t kRemoteOn = 0x69959c;            // g_remoteOn (game::isMultiplayer 0x4ce950)
constexpr uint32_t kNetProtocol = 0x698a40;         // g_mpNetProtocol: 3 hot seat
constexpr uint32_t kPlayers = 0x20ad0, kPlayerSize = 0x168, kResources = 0x9c;
constexpr uint32_t kGameSize = 0x4e7c8;             // sizeof(game) (operator new in WinMain), with room to spare
constexpr int kHeroOwner = 0x22;

// SoD_SP 1.19.3.x keeps its [options] as bytes at its image +0x66688 + index (hd_sodsp_options.py).
constexpr uint32_t kSodSpOptions = 0x66688;
constexpr int kFixCreaturesOverflow = 4;
constexpr int kFixResourcesOverflow = 5;

template <class T>
T* At(uint32_t a) { return reinterpret_cast<T*>(uintptr_t(a)); }

uint8_t* SodSpOption(int index) {
    HMODULE m = GetModuleHandleA("SoD_SP.dll");
    return m ? reinterpret_cast<uint8_t*>(m) + kSodSpOptions + index : nullptr;
}

// Restores a dword of the image on scope exit.
struct Saved {
    uint32_t* p;
    uint32_t v;
    explicit Saved(uint32_t a) : p(At<uint32_t>(a)), v(*p) {}
    ~Saved() { *p = v; }
};

}  // namespace

// hero::giveResource with SoD_SP's FixResourcesOverflow off and on, single player and multiplayer (remote, hot seat).
// The option's injections (giveResource's 0x4e38a6 among them) are kept for the test whatever the run's options: an
// option run without FixResourcesOverflow leaves the image's giveResource the original, which the option byte cannot
// reach. The run's code state comes back after the test (ReapplyOptionRun).
TEST(HdSodSp_FixResourcesOverflow_GiveResource) {
    uint8_t* option = SodSpOption(kFixResourcesOverflow);
    if (!option) SKIP("SoD_SP.dll not loaded");
    std::vector<uint32_t> keep = hdopt::LoadedInjections();
    for (const hdopt::SodSpOptionInfo& o : hdopt::PortedSodSpOptions())
        if (o.index == kFixResourcesOverflow) keep.insert(keep.end(), o.injections.begin(), o.injections.end());
    const hd::OriginalWith code(keep);
    const uint8_t savedOption = *option;
    Saved game(kGame), current(kCurrentPlayer), remote(kRemoteOn), protocol(kNetProtocol);
    std::vector<uint8_t> gameMem(kGameSize), heroMem(0x492);
    *At<uint32_t>(kGame) = uint32_t(uintptr_t(gameMem.data()));
    *At<uint32_t>(kCurrentPlayer) = 0;  // no current player: the resource bar is not redrawn
    h3::mod::Current().sodsp.loaded = true;
    std::mt19937 r(0x5D5F);
    const int cases = test::Cases(40000);
    int compared = 0, differ = 0, changedByOption = 0;
    for (int i = 0; i < cases && differ < 5; ++i) {
        const bool on = i % 2 != 0;
        const int mp = int(r() % 4);  // 0, 1: single player; 2: remote; 3: hot seat
        *option = on ? 1 : 0;
        h3::mod::Current().sodsp.fixResourcesOverflow = on;
        *At<uint32_t>(kRemoteOn) = mp == 2 ? 1 : 0;
        *At<uint32_t>(kNetProtocol) = mp == 3 ? 3 : 0;
        const int owner = int(r() % 8);
        heroMem[kHeroOwner] = uint8_t(owner);
        std::array<int32_t, 7> res;
        uint8_t* pr = gameMem.data() + kPlayers + kPlayerSize * owner + kResources;
        for (int k = 0; k < 7; ++k) {
            switch (r() % 4) {
            case 0: res[size_t(k)] = int32_t(r()); break;
            case 1: res[size_t(k)] = int32_t(0x7fffffff - r() % 5000); break;  // near the top: the overflow cases
            default: res[size_t(k)] = int32_t(r() % 100000);
            }
            std::memcpy(pr + 4 * k, &res[size_t(k)], 4);
        }
        const int resource = int(r() % 9) - 1;
        int32_t amount;
        switch (r() % 4) {
        case 0: amount = int32_t(r()); break;
        case 1: amount = int32_t(r() % 10000); break;
        case 2: amount = int32_t(0x7fffffff - r() % 3); break;
        default: amount = int32_t(r() % 20000) - 10000;
        }
        std::array<int32_t, 7> plain = res;
        {
            h3::mod::Current().sodsp.fixResourcesOverflow = false;
            h3::game::GiveResource(plain, resource, amount, mp >= 2);
            h3::mod::Current().sodsp.fixResourcesOverflow = on;
        }
        ref::CallThis<void>(kGiveResource, static_cast<void*>(heroMem.data()), resource, amount);
        h3::game::GiveResource(res, resource, amount, mp >= 2);
        ++compared;
        if (std::memcmp(pr, res.data(), sizeof res) != 0) {
            ++differ;
            int32_t theirs[7];
            std::memcpy(theirs, pr, sizeof theirs);
            std::printf("    case %d: option %d, multiplayer %d, resource %d, amount %d: theirs %d, ours %d\n", i, on,
                        mp, resource, amount, resource >= 0 && resource < 7 ? theirs[resource] : 0,
                        resource >= 0 && resource < 7 ? res[size_t(resource)] : 0);
        }
        if (plain != res) ++changedByOption;
    }
    *option = savedOption;
    h3::mod::Current() = h3::mod::Options{};
    std::printf("    %d cases, %d where the option changed the result\n", compared, changedByOption);
    CHECK(differ == 0);
    CHECK(changedByOption > 0);  // the option's state really reached both sides
}

// armyGroup::swap with SoD_SP's FixCreaturesOverflow off and on (its stub 0x1000f020 at 0x44aa4f) in single player:
// counts near 32767 and 65535 and random ones, the source and the destination one army or two. The stand's <HD+> = 1
// puts HD.TE's LoHook over SoD_SP's jump at the site (it moves the whole count whatever the option): SoD_SP's own jump
// is written back for the test (hdopt::InstallSodSpStubs). In multiplayer the stub jumps to HD.TE's hook:
// not modelled.
TEST(HdSodSp_FixCreaturesOverflow_Swap) {
    uint8_t* option = SodSpOption(kFixCreaturesOverflow);
    if (!option) SKIP("SoD_SP.dll not loaded");
    std::vector<hdopt::SavedSite> sites;
    const int stubs = hdopt::InstallSodSpStubs(hdopt::CreaturesOverflowStubs(), &sites);
    struct Restore {
        std::vector<hdopt::SavedSite>& s;
        ~Restore() { hdopt::RestoreStubs(s); }
    } restore{sites};
    std::printf("    SoD_SP's stubs written at %d of 4 sites\n", stubs);
    CHECK_EQ(stubs, 4);
    const uint8_t savedOption = *option;
    Saved remote(kRemoteOn), protocol(kNetProtocol);
    *At<uint32_t>(kRemoteOn) = 0;
    *At<uint32_t>(kNetProtocol) = 0;
    h3::mod::Current().sodsp.loaded = true;
    h3::mod::Current().hd.aiRules = false;  // (HD+'s hook over the site: the next test)
    std::mt19937 r(0x44aa4f);
    auto count = [&]() -> int32_t {
        switch (r() % 6) {
        case 0: return int32_t(32760 + r() % 16);
        case 1: return int32_t(65528 + r() % 16);
        case 2: return int32_t(r());
        case 3: return -int32_t(r() % 70000);
        default: return int32_t(r() % 200000);
        }
    };
    const int cases = test::Cases(20000);
    int differ = 0, changedByOption = 0;
    for (int i = 0; i < cases && differ < 5; ++i) {
        const bool on = i % 2 != 0;
        *option = on ? 1 : 0;
        h3::mod::Current().sodsp.fixCreaturesOverflow = on;
        int32_t theirs[2][14], ours[2][14];  // armyGroup: types[7], counts[7]
        for (int a = 0; a < 2; ++a)
            for (int k = 0; k < 7; ++k) {
                theirs[a][k] = int32_t(r() % 5) - 1;
                theirs[a][7 + k] = count();
            }
        std::memcpy(ours, theirs, sizeof ours);
        const bool same = r() % 4 == 0;
        const int src = int(r() % 7), dest = int(r() % 7);
        int32_t* d = same ? theirs[0] : theirs[1];
        ref::CallThis<void>(kArmySwap, static_cast<void*>(theirs[0]), src, static_cast<void*>(d), dest);
        int32_t* od = same ? ours[0] : ours[1];
        int32_t plain[2][14];
        std::memcpy(plain, ours, sizeof plain);
        {
            h3::mod::Current().sodsp.fixCreaturesOverflow = false;
            int32_t* pd = same ? plain[0] : plain[1];
            h3::game::ArmyGroupSwap(plain[0], plain[0] + 7, src, pd, pd + 7, dest);
            h3::mod::Current().sodsp.fixCreaturesOverflow = on;
        }
        h3::game::ArmyGroupSwap(ours[0], ours[0] + 7, src, od, od + 7, dest);
        if (std::memcmp(theirs, ours, sizeof ours) != 0) {
            ++differ;
            std::printf("    case %d: option %d, %d -> %d%s: theirs %d / %d, ours %d / %d\n", i, on, src, dest,
                        same ? " (one army)" : "", theirs[0][7 + src], d[7 + dest], ours[0][7 + src], od[7 + dest]);
        }
        if (std::memcmp(plain, ours, sizeof ours) != 0) ++changedByOption;
    }
    *option = savedOption;
    h3::mod::Current() = h3::mod::Options{};
    std::printf("    %d cases, %d where the option changed the result\n", cases, changedByOption);
    CHECK(differ == 0);
    CHECK(changedByOption > 0);
}

// The same count with the sites as the mods leave them: HD.TE's LoHook (<HD+> = 1, our row aiRules) lies over SoD_SP's
// jump, so FixCreaturesOverflow changes nothing there, on or off, in a single player's game or not.
TEST(HdSodSp_FixCreaturesOverflow_BehindHdPlus) {
    uint8_t* option = SodSpOption(kFixCreaturesOverflow);
    if (!option) SKIP("SoD_SP.dll not loaded");
    constexpr uint32_t kSite = 0x44aa4f;
    constexpr uint8_t kJump = 0xe9;
    const auto* site = reinterpret_cast<const uint8_t*>(uintptr_t(kSite));
    if (std::getenv("H3_HD_OPTIONS") || *site != kJump) SKIP("an option run: HD.TE's hook is not in the image");
    const uint8_t savedOption = *option;
    const h3::mod::Options savedOptions = h3::mod::Current();
    hdopt::OwnMode mode;
    Saved remote(kRemoteOn), protocol(kNetProtocol);
    *At<uint32_t>(kNetProtocol) = 0;
    h3::mod::Current().sodsp.loaded = true;
    h3::mod::Current().hd.aiRules = true;
    const bool savedMp = h3::mod::Multiplayer();
    int differ = 0;
    for (int state = 0; state < 4; ++state) {
        const bool on = (state & 1) != 0, network = (state & 2) != 0;
        *option = on ? 1 : 0;
        h3::mod::Current().sodsp.fixCreaturesOverflow = on;
        *At<uint32_t>(kRemoteOn) = network ? 1 : 0;
        h3::mod::Multiplayer() = network;
        for (const int32_t count : {1, 32767, 32768, 65535, 65536, 70000, 0x7fffffff}) {
            int32_t theirs[2][14] = {}, ours[2][14];  // armyGroup: types[7], counts[7]
            for (auto& army : theirs) std::fill(army, army + 7, -1);
            theirs[0][0] = 3, theirs[0][7] = count;
            theirs[1][2] = 5, theirs[1][9] = 40000;
            std::memcpy(ours, theirs, sizeof ours);
            ref::CallThis<void>(kArmySwap, static_cast<void*>(theirs[0]), 0, static_cast<void*>(theirs[1]), 2);
            h3::game::ArmyGroupSwap(ours[0], ours[0] + 7, 0, ours[1], ours[1] + 7, 2);
            if (std::memcmp(theirs, ours, sizeof ours) == 0 && theirs[1][9] == count) continue;
            ++differ;
            std::printf("    option %d, network %d, %d: theirs %d, ours %d\n", on, network, count, theirs[1][9], ours[1][9]);
        }
    }
    h3::mod::Multiplayer() = savedMp;
    *option = savedOption;
    h3::mod::Current() = savedOptions;
    CHECK(differ == 0);
}

// SoD_SP's map maker's blob decoder (readResourceData's LoHook 0x4ffbdd, handler +0x1a990) called directly with a
// LoHook context over a crafted frame (the object at [ebp+0xc], the TreasureData message at [ebp-0x60]) against ours
// (map::SodSpBlobMarker, mod::SodSpTakeMapBlob): the marker test, the base64 x3 decode, the checks, the locks,
// features and option bytes, the blob kept (size, hero block, records) and the emptied message. Blobs built by an
// encoder here (no user map carries one), valid and broken.
TEST(HdSodSp_MapBlobDecoder) {
    HMODULE m = GetModuleHandleA("SoD_SP.dll");
    if (!m || !h3::mod::SodSpLoaded()) SKIP("SoD_SP not loaded");
    uint8_t* const dll = reinterpret_cast<uint8_t*>(m);
    using Handler = int(__stdcall*)(void* hook, uint32_t* context);
    const Handler handler = reinterpret_cast<Handler>(dll + 0x1a990);
    uint8_t* const locks = dll + 0x666b0;
    uint8_t* const features = dll + 0x666d8;
    uint8_t* const options = dll + kSodSpOptions;
    uint8_t** const blobPtr = reinterpret_cast<uint8_t**>(dll + 0x69a54);
    int32_t* const blobSize = reinterpret_cast<int32_t*>(dll + 0x69a50);
    uint8_t** const heroesPtr = reinterpret_cast<uint8_t**>(dll + 0x69a74);
    int32_t* const records = reinterpret_cast<int32_t*>(dll + 0x69a78);
    auto dropImage = [&] {  // FUN_1001a6b0 on the blob record, then the handler's memset of the pointers
        if (*blobPtr) reinterpret_cast<void(__fastcall*)(void*)>(dll + 0x1a6b0)(dll + 0x69a50);
        std::memset(dll + 0x69a58, 0, 0x28);
        *blobPtr = nullptr;
    };
    std::vector<uint8_t> gameBuf;
    const Saved savedGame(kGame), savedWidth(0x6783c8);
    if (!*At<uint32_t>(kGame)) {
        gameBuf.assign(kGameSize, 0);
        *At<uint32_t>(kGame) = uint32_t(uintptr_t(gameBuf.data()));
    }
    uint8_t* const game = reinterpret_cast<uint8_t*>(uintptr_t(*At<uint32_t>(kGame)));
    const Saved savedTemplates(uint32_t(uintptr_t(game + 0x1fb74)));
    // Image templates (0x44 bytes: the name's VC6 string at +4 / +8, width / height +0x10 / +0x11, passability +0x1c,
    // type +0x38, subtype +0x3c) and ours.
    static const char* const kNames[] = {"AVWdwrx0.def", "avwdwrx0.DEF", "AVWdwrx1.def", "AVWdwrx0.de"};
    std::vector<std::string> names(std::begin(kNames), std::end(kNames));
    std::vector<uint8_t> templ(0x44 * 8, 0);
    std::vector<h3::map::ObjectTemplate> ours(8);
    std::mt19937 r(0xb10b);
    auto setTemplate = [&](int i, bool exact) {
        uint8_t* t = templ.data() + 0x44 * size_t(i);
        h3::map::ObjectTemplate& o = ours[size_t(i)];
        const std::string& name = names[exact ? 0 : r() % names.size()];
        o.defName = name;
        o.width = exact || r() % 4 ? 2 : 3;
        o.height = exact || r() % 4 ? 2 : 1;
        o.passability = exact || r() % 4 ? 0x00007f3fffffffffull : 0x00007f3effffffffull;
        o.type = exact || r() % 4 ? 0x4c : 0x4b;
        o.subtype = exact || r() % 4 ? 13 : 0;
        const uint32_t ptr = uint32_t(uintptr_t(names[exact ? 0 : size_t(&name - names.data())].c_str()));
        const uint32_t len = uint32_t(name.size());
        std::memcpy(t + 4, &ptr, 4);
        std::memcpy(t + 8, &len, 4);
        t[0x10] = o.width;
        t[0x11] = o.height;
        std::memcpy(t + 0x1c, &o.passability, 8);
        std::memcpy(t + 0x38, &o.type, 4);
        std::memcpy(t + 0x3c, &o.subtype, 4);
    };
    *reinterpret_cast<uint32_t*>(game + 0x1fb74) = uint32_t(uintptr_t(templ.data()));
    auto b64 = [](const std::vector<uint8_t>& in, std::mt19937& g, bool noise) {
        static const char k[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string out;
        for (size_t i = 0; i < in.size(); i += 3) {
            const uint32_t v = uint32_t(in[i]) << 16 | (i + 1 < in.size() ? uint32_t(in[i + 1]) << 8 : 0) |
                               (i + 2 < in.size() ? in[i + 2] : 0);
            out += k[v >> 18 & 63];
            out += k[v >> 12 & 63];
            out += i + 1 < in.size() ? k[v >> 6 & 63] : '=';
            out += i + 2 < in.size() ? k[v & 63] : '=';
            if (noise && g() % 16 == 0) out += "\r\n -"[g() % 4];
        }
        return out;
    };
    const h3::mod::Options savedOptions = h3::mod::Current();
    uint8_t savedBytes[40], savedLocks[40], savedFeatures[11];
    std::memcpy(savedBytes, options, 40);
    std::memcpy(savedLocks, locks, 40);
    std::memcpy(savedFeatures, features, 11);
    int bad = 0, taken = 0, kept = 0, notMarker = 0, undefinedCases = 0, cases = 0;
    for (int it = 0; it < 4000 && bad < 8; ++it) {
        // The state both start from: no blob, the locks open, random option bytes and features.
        dropImage();
        h3::mod::SodSpDropMapBlob();
        h3::mod::SodSpSession& s = h3::mod::SodSpSessionState();
        h3::mod::Current() = savedOptions;
        for (int i = 0; i < 40; ++i) {
            locks[i] = s.locks[size_t(i)] = h3::mod::SodSpSession::kNotLocked;
            options[i] = uint8_t(r() % 2);
            if (bool h3::mod::Options::SodSp::*f = h3::mod::SodSpOptionField(i)) h3::mod::Current().sodsp.*f = options[i] != 0;
        }
        for (int i = 0; i < 11; ++i) features[i] = s.features[size_t(i)] = uint8_t(r() % 2);
        // The blob: header offsets o1..o4 at +0x0b/+0x10/+0x15/+0x1a, lock block n1 + bytes, feature block n2 + bytes,
        // the hero block (0x13c bytes), the record count and records; then broken now and then.
        const uint32_t n1 = r() % 6 ? 40 : r() % 60, n2 = r() % 6 ? 11 : r() % 20;
        const uint32_t nrec = r() % 3 ? 0 : r() % 4;
        const uint32_t o1 = 0x60, o2 = o1 + 4 + n1, o3 = o2 + 4 + n2, o4 = o3 + 0x13c;
        std::vector<uint8_t> blob(o4 + 4 + nrec * 16 + 0x13c + r() % 64, 0);
        for (auto& b : blob) b = uint8_t(r());
        auto put = [&](uint32_t at, uint32_t v) { std::memcpy(blob.data() + at, &v, 4); };
        put(0x0b, o1); put(0x10, o2); put(0x15, o3); put(0x1a, o4);
        put(o1, n1); put(o2, n2); put(o4, nrec);
        const int breakKind = r() % 4 ? 0 : 1 + int(r() % 8);
        if (breakKind == 1) blob.resize(r() % 0x70);
        if (breakKind == 2) put(0x0b, uint32_t(r() % 2 ? r() : blob.size()));
        if (breakKind == 3) put(0x10, uint32_t(r()));
        if (breakKind == 4) put(0x15, uint32_t(r() % 2 ? 0x7ffffff0u : blob.size()));
        if (breakKind == 5) put(0x1a, uint32_t(r() % 2 ? uint32_t(blob.size()) - 2 : r()));
        if (breakKind == 6 && blob.size() > o4 + 4) put(o4, uint32_t(r()));
        if (breakKind == 7) put(o1, uint32_t(r()));
        std::string msg = b64(blob, r, r() % 3 == 0);
        msg = b64(std::vector<uint8_t>(msg.begin(), msg.end()), r, r() % 3 == 0);
        msg = b64(std::vector<uint8_t>(msg.begin(), msg.end()), r, r() % 3 == 0);
        if (breakKind == 8 && !msg.empty()) msg.resize(msg.size() - 1 - r() % 3);
        // The object and its template; the map width.
        const int ti = int(r() % 8);
        setTemplate(ti, r() % 4 != 0);
        h3::map::MapObject obj;
        const int32_t width = 36 + int32_t(r() % 3) * 36;
        obj.x = uint8_t(r() % 5 ? width : width - 1);
        obj.y = uint8_t(r() % 8 ? 0 : 1);
        obj.z = uint8_t(r() % 8 ? 0 : 1);
        obj.templateIndex = uint16_t(ti);
        *At<int32_t>(0x6783c8) = width;
        const bool marker = h3::map::SodSpBlobMarker(obj, ours[size_t(ti)], width);
        std::string oursMsg = msg;
        h3::mod::SodSpBlobTake take = h3::mod::SodSpBlobTake::NotMarker;
        if (marker) take = h3::mod::SodSpTakeMapBlob(oursMsg);
        if (take == h3::mod::SodSpBlobTake::Undefined) {
            ++undefinedCases;
            continue;
        }
        // The image: the frame with [ebp+0xc] the object and the message's VC6 string at [ebp-0x60].
        uint8_t cobj[12] = {};
        cobj[4] = obj.x;
        cobj[5] = obj.y;
        cobj[6] = obj.z;
        std::memcpy(cobj + 8, &obj.templateIndex, 2);
        std::vector<uint8_t> text(msg.begin(), msg.end());
        text.push_back(0);
        std::vector<uint32_t> frame(0x100, 0);
        uint8_t* const ebp = reinterpret_cast<uint8_t*>(frame.data() + 0x80);
        const uint32_t cobjAt = uint32_t(uintptr_t(cobj)), textAt = uint32_t(uintptr_t(text.data()));
        const uint32_t textLen = uint32_t(msg.size());
        std::memcpy(ebp + 0xc, &cobjAt, 4);
        std::memcpy(ebp - 0x60, &textAt, 4);
        std::memcpy(ebp - 0x5c, &textLen, 4);
        uint32_t context[10] = {};
        context[5] = uint32_t(uintptr_t(ebp));
        context[9] = uint32_t(r()) & 0x8d5;
        uint32_t hook[4] = {};
        const int theirs = handler(hook, context);
        ++cases;
        std::string d;
        const bool theirsTaken = theirs == 0;
        if (theirsTaken != (take == h3::mod::SodSpBlobTake::Taken)) d = "taken " + std::to_string(theirs);
        uint32_t lenAfter = 0;
        std::memcpy(&lenAfter, ebp - 0x5c, 4);
        if (d.empty() && theirsTaken) {
            if (lenAfter != 0 || !oursMsg.empty()) d = "message length";
            for (size_t i = 0; d.empty() && i < msg.size(); ++i)
                if (text[i]) d = "message bytes";
            const uint32_t of = (context[9] >> 11) & 1, sf = (context[9] >> 7) & 1;
            if (d.empty() && of != sf) d = "flags";
        }
        if (d.empty() && (*blobPtr != nullptr) != h3::mod::SodSpBlobHeld()) d = "blob held";
        if (d.empty() && *blobPtr) {
            if (*blobSize != s.blobSize) d = "blob size";
            else if (*records != s.blobRecords) d = "records";
            else if (*heroesPtr - *blobPtr != s.blobHeroesAt) d = "hero block";
            else if (std::memcmp(*blobPtr, s.blob.data(), size_t(s.blobSize)) != 0) d = "blob bytes";
        }
        if (d.empty() && std::memcmp(locks, s.locks.data(), 40) != 0) d = "locks";
        if (d.empty() && std::memcmp(features, s.features.data(), 11) != 0) d = "features";
        for (int i = 0; d.empty() && i < 40; ++i)
            if (bool h3::mod::Options::SodSp::*f = h3::mod::SodSpOptionField(i))
                if ((options[i] != 0) != h3::mod::Current().sodsp.*f) d = "option " + std::to_string(i);
        taken += theirsTaken;
        kept += *blobPtr != nullptr;
        notMarker += !theirsTaken;
        if (!d.empty() && bad++ < 8)
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + " (break " + std::to_string(breakKind) +
                                               "): " + d);
    }
    dropImage();
    h3::mod::SodSpDropMapBlob();
    h3::mod::Current() = savedOptions;
    std::memcpy(options, savedBytes, 40);
    std::memcpy(locks, savedLocks, 40);
    std::memcpy(features, savedFeatures, 11);
    std::memcpy(h3::mod::SodSpSessionState().locks.data(), savedLocks, 40);
    std::memcpy(h3::mod::SodSpSessionState().features.data(), savedFeatures, 11);
    std::printf("  %d cases: %d markers taken (%d blobs kept), %d read as resources; %d undefined (not compared)\n",
                cases, taken, kept, notMarker, undefinedCases);
    CHECK_EQ(bad, 0);
}

// SoD_SP's map maker's blob records (newMap's HiHook 0x4bfcbe, handler FUN_1001acd0): the record check FUN_100196f0
// and apply FUN_10019f00 called directly (thiscall record, cell) against ours (map::SodSpRecordCheck,
// map::SodSpRecordApply) on crafted cells and game state: every record type (black market, campfire, creature bank,
// corpse, Derelict Ship, Dragon Utopia, flotsam, lean-to, pyramid, sea chest, crypt, shipwreck, survivor, treasure
// chest, tree, university, wagon, tomb) and others, random record bytes, random artifact classes, bans, used flags,
// disabled spells, banned skills, black markets, universities, banks (the bank table, guards, reward artifacts in the
// exe's heap) and creature towns; compared: the check's result and the record, the cell data, the lists, the
// artifact flags and both generators' states (the game's rand, SoD_SP's own).
TEST(HdSodSp_MapBlobRecords) {
    HMODULE m = GetModuleHandleA("SoD_SP.dll");
    if (!m || !h3::mod::SodSpLoaded()) SKIP("SoD_SP not loaded");
    uint8_t* const dll = reinterpret_cast<uint8_t*>(m);
    // thiscall (record, cell) as fastcall with a dummy edx (both clean the stack argument).
    using RecordFn = uint32_t(__fastcall*)(void* record, void* edx, void* cell);
    const RecordFn check = reinterpret_cast<RecordFn>(dll + 0x196f0);
    const RecordFn apply = reinterpret_cast<RecordFn>(dll + 0x19f00);
    using NewFn = void*(__cdecl*)(uint32_t);
    using DeleteFn = void(__cdecl*)(void*);
    const NewFn exeNew = reinterpret_cast<NewFn>(uintptr_t(0x617492));       // operator new (SoD_SP grows with it)
    const DeleteFn exeDelete = reinterpret_cast<DeleteFn>(uintptr_t(0x60b0f0));  // operator delete
    constexpr ref::Addr kSrandExe = {0x61841f, 0};
    constexpr uint32_t kArtTablePtr = 0x660b68, kSpellTablePtr = 0x687fa8, kCreatureTablePtr = 0x6747b0;
    constexpr uint32_t kBankTableAt = 0x47a3c2;  // initializeCreatureBank's immediate: the bank table
    constexpr uint32_t kRandomArts = 0x4e224, kBanned = 0x4e2b4, kDisabledSpells = 0x4a, kBannedSkills = 0x4e658;
    constexpr uint32_t kMarkets = 0x1f680, kUniversities = 0x4e3c8, kBanks = 0x4e3d8;
    constexpr int kArts = h3::game::kArtifactCount, kSpells = 70, kCreatures = h3::game::kCreatureCount;
    constexpr int kBankTypes = 11, kSkills = 28;

    const Saved savedGame(kGame), savedArts(kArtTablePtr), savedSpells(kSpellTablePtr), savedCreatures(kCreatureTablePtr);
    std::vector<uint8_t> gameMem(kGameSize, 0), artMem(size_t(kArts) * 0x20, 0), spellMem(size_t(kSpells) * 0x88, 0),
        crMem(size_t(kCreatures) * 0x74, 0);
    uint8_t* const g = gameMem.data();
    *At<uint32_t>(kGame) = uint32_t(uintptr_t(g));
    *At<uint32_t>(kArtTablePtr) = uint32_t(uintptr_t(artMem.data()));
    *At<uint32_t>(kSpellTablePtr) = uint32_t(uintptr_t(spellMem.data()));
    *At<uint32_t>(kCreatureTablePtr) = uint32_t(uintptr_t(crMem.data()));
    uint8_t* const bankTable = reinterpret_cast<uint8_t*>(uintptr_t(*At<uint32_t>(kBankTableAt)));
    const std::vector<uint8_t> bankTableSaved(bankTable, bankTable + kBankTypes * 400);
    const uint32_t sodSpRandSaved = h3::mod::SodSpRandState();
    uint8_t* const sodSpPtd = hdopt::SodSpGameState::SodSpPtd();
    const uint32_t sodSpImageRandSaved = sodSpPtd ? *reinterpret_cast<uint32_t*>(sodSpPtd + 0x18) : 0;

    std::mt19937 r(0x1acd0);
    auto i32 = [](uint8_t* p, int32_t v) { std::memcpy(p, &v, 4); };
    auto get32 = [](const uint8_t* p) {
        int32_t v;
        std::memcpy(&v, p, 4);
        return v;
    };
    // A VC6 vector {allocator, begin, end, capacity} at p over [begin, begin + n) of `size`-byte elements.
    auto setVector = [&](uint8_t* p, uint8_t* begin, size_t n, size_t cap, size_t size) {
        i32(p + 4, int32_t(uintptr_t(begin)));
        i32(p + 8, int32_t(uintptr_t(begin ? begin + n * size : nullptr)));
        i32(p + 12, int32_t(uintptr_t(begin ? begin + cap * size : nullptr)));
    };
    using h3::content::ObjectType;
    static const ObjectType kTypes[] = {
        ObjectType::BlackMarket, ObjectType::Campfire,      ObjectType::CreatureBank,      ObjectType::Corpse,
        ObjectType::DerelictShip, ObjectType::DragonUtopia, ObjectType::Flotsam,           ObjectType::LeanTo,
        ObjectType::Pyramid,     ObjectType::SeaChest,      ObjectType::Crypt,             ObjectType::Shipwreck,
        ObjectType::ShipwreckSurvivor, ObjectType::TreasureChest, ObjectType::TreeOfKnowledge, ObjectType::University,
        ObjectType::Wagon,       ObjectType::WarriorsTomb};
    constexpr int kTypeCount = int(sizeof kTypes / sizeof kTypes[0]);
    std::vector<int> passed(kTypeCount + 1, 0), applied(kTypeCount + 1, 0);
    int bad = 0, cases = 0, refused = 0, sodSpRolls = 0, gameRolls = 0;
    const auto scenarioMem = std::make_unique<h3::map::ScenarioState>();
    const int total = test::Cases(60000);
    for (int it = 0; it < total && bad < 8; ++it) {
        // Tables: artifact classes (now and then a class missing), spell levels, creature towns and levels.
        std::vector<h3::game::ArtifactInfo> arts(static_cast<size_t>(kArts));
        const uint32_t missing = r() % 6 == 0 ? 1u << (1 + r() % 4) : 0;
        for (int i = 0; i < kArts; ++i) {
            int32_t cls = r() % 12 == 0 ? int32_t(r() % 32) : int32_t(1u << (r() % 5));
            if (uint32_t(cls) & missing) cls &= ~int32_t(missing);
            const uint8_t disabled = uint8_t(r() % 20 == 0);
            i32(artMem.data() + 0x20 * i + 0x0c, cls);
            artMem[size_t(0x20 * i + 0x1c)] = disabled;
            arts[size_t(i)].artClass = cls;
            arts[size_t(i)].disabled = disabled;
        }
        std::vector<h3::game::SpellInfo> spells(static_cast<size_t>(kSpells));
        for (int i = 0; i < kSpells; ++i) {
            const int32_t level = r() % 10 == 0 ? int32_t(r() % 8) : 1 + int32_t(r() % 5);
            i32(spellMem.data() + 0x88 * i + 0x18, level);
            spells[size_t(i)].level = level;
        }
        std::vector<h3::game::CreatureInfo> creatures(static_cast<size_t>(kCreatures));
        for (int i = 0; i < kCreatures; ++i) {
            creatures[size_t(i)].town = int32_t(r() % 10) - 1;
            creatures[size_t(i)].level = int32_t(r() % 7);
        }
        for (int t = 0; t < h3::game::kTownTypeCount; ++t)
            for (int k = 0; k < h3::game::kTownCreatureCount; ++k) {
                const int32_t c = h3::game::kTownCreatures[t][k];
                if (c < 0 || c >= kCreatures || r() % 10 == 0) continue;
                creatures[size_t(c)].town = t;
                creatures[size_t(c)].level = k % 7;
            }
        for (int i = 0; i < kCreatures; ++i) {
            i32(crMem.data() + 0x74 * i, creatures[size_t(i)].town);
            i32(crMem.data() + 0x74 * i + 4, creatures[size_t(i)].level);
        }
        // The bank table (the states; the names are not read).
        std::vector<h3::game::CreatureBankSetup> banks(static_cast<size_t>(kBankTypes));
        for (int b = 0; b < kBankTypes; ++b)
            for (int l = 0; l < h3::game::kBankLevelCount; ++l) {
                h3::game::CreatureBankState& s = banks[size_t(b)].states[l];
                const int stacks = int(r() % 6);
                for (int k = 0; k < 7; ++k) {
                    const bool used = k < stacks ? r() % 6 != 0 : r() % 10 == 0;
                    s.guardType[k] = used ? int32_t(r() % (kCreatures + 2)) - 1 : -1;
                    s.guardCount[k] = r() % 8 == 0 ? int32_t(r()) : int32_t(r() % 300);
                    s.resources[k] = int32_t(r() % 5000);
                }
                s.rewardType = int32_t(r() % 150) - 1;
                s.rewardCount = uint8_t(r());
                uint8_t* p = bankTable + b * 400 + 0x10 + l * 0x60;
                std::memcpy(p, s.guardType, 28);
                std::memcpy(p + 0x1c, s.guardCount, 28);
                std::memcpy(p + 0x38, s.resources, 28);
                i32(p + 0x54, s.rewardType);
                p[0x58] = s.rewardCount;
            }
        // The game's flags.
        h3::map::ScenarioState& scenario = *scenarioMem;
        h3::map::ArtifactFlags used{};
        const uint32_t banP = r() % 3 == 0 ? 30 : 3;
        for (int i = 0; i < kArts; ++i) {
            scenario.artifactBanned[size_t(i)] = uint8_t(uint32_t(r() % 100) < banP);
            used[size_t(i)] = uint8_t(r() % 3 == 0);
        }
        for (int i = 0; i < kSpells; ++i) scenario.disabledSpells[size_t(i)] = uint8_t(r() % 8 == 0);
        for (int i = 0; i < kSkills; ++i) scenario.bannedSkills[size_t(i)] = uint8_t(r() % (r() % 4 ? 8 : 2) == 0);
        std::memcpy(g + kBanned, scenario.artifactBanned.data(), kArts);
        std::memcpy(g + kRandomArts, used.data(), kArts);
        std::memcpy(g + kDisabledSpells, scenario.disabledSpells.data(), kSpells);
        std::memcpy(g + kBannedSkills, scenario.bannedSkills.data(), kSkills);
        // The lists.
        h3::map::ObjectLists lists;
        const size_t nMarkets = 1 + r() % 3, nUnis = 1 + r() % 3, nBanks = 1 + r() % 3;
        lists.blackMarkets.resize(nMarkets);
        lists.universities.resize(nUnis);
        lists.creatureBanks.resize(nBanks);
        std::vector<uint8_t> marketMem(nMarkets * 0x1c), uniMem(nUnis * 16), bankMem(nBanks * 0x6c, 0);
        for (size_t i = 0; i < nMarkets; ++i)
            for (int k = 0; k < 7; ++k) {
                lists.blackMarkets[i].artifacts[size_t(k)] = int32_t(r() % kArts);
                i32(marketMem.data() + i * 0x1c + 4 * k, lists.blackMarkets[i].artifacts[size_t(k)]);
            }
        for (size_t i = 0; i < nUnis; ++i)
            for (int k = 0; k < 4; ++k) {
                lists.universities[i].skills[size_t(k)] = r() % 3 ? int32_t(r() % kSkills) : int32_t(k);
                i32(uniMem.data() + i * 16 + 4 * k, lists.universities[i].skills[size_t(k)]);
            }
        for (size_t i = 0; i < nBanks; ++i) {
            h3::map::CreatureBank& b = lists.creatureBanks[i];
            uint8_t* p = bankMem.data() + i * 0x6c;
            for (int k = 0; k < 7; ++k) {
                b.guards.types[k] = r() % 3 ? int32_t(r() % (kCreatures + 1)) - 1 : -1;
                b.guards.counts[k] = int32_t(r() % 200);
                b.resources[size_t(k)] = int32_t(r() % 3000);
                i32(p + 4 * k, b.guards.types[k]);
                i32(p + 0x1c + 4 * k, b.guards.counts[k]);
                i32(p + 0x38 + 4 * k, b.resources[size_t(k)]);
            }
            if (r() % 2) {  // the third stack the first one (not upgraded) or another
                b.guards.types[2] = b.guards.types[0];
                i32(p + 8, b.guards.types[2]);
            }
            b.rewardType = int32_t(r() % 150);
            b.rewardCount = uint8_t(r());
            i32(p + 0x54, b.rewardType);
            p[0x58] = b.rewardCount;
            const size_t n = r() % 3 ? r() % 6 : 4, cap = n + r() % 3;
            uint8_t* buf = cap ? static_cast<uint8_t*>(exeNew(uint32_t(cap * 4))) : nullptr;
            for (size_t k = 0; k < n; ++k) {
                b.artifacts.push_back(int32_t(r() % kArts));
                i32(buf + 4 * k, b.artifacts.back());
            }
            setVector(p + 0x5c, buf, n, cap, 4);
        }
        setVector(g + kMarkets, marketMem.data(), nMarkets, nMarkets, 0x1c);
        setVector(g + kUniversities, uniMem.data(), nUnis, nUnis, 16);
        setVector(g + kBanks, bankMem.data(), nBanks, nBanks, 0x6c);
        // The cell and the record.
        const int ti = int(r() % (kTypeCount + 1));  // kTypeCount: some other type
        const int32_t type = ti < kTypeCount ? h3::content::Raw(kTypes[ti]) : int32_t(r() % 240);
        int16_t subtype = int16_t(r() % 4 ? 0 : r() % 12);
        if (type == h3::content::Raw(ObjectType::CreatureBank)) subtype = int16_t(r() % 8 ? r() % 11 : r() % 300);
        uint32_t data;
        switch (r() % 8) {
        case 0: data = 0xffffffffu; break;
        case 1: data = uint32_t(r()); break;
        case 2: data = uint32_t(r() % 4); break;  // a black market's index
        default: {
            const uint32_t list = r() % 6 == 0 ? r() % 8 : r() % 3;  // a bank's / university's index
            data = (uint32_t(r()) & ~(0xfffu << 13)) | list << 13;
        }
        }
        h3::map::SodSpRecord rec;
        for (auto& b : rec) {
            switch (r() % 6) {
            case 0: b = 0xff; break;
            case 1: b = uint8_t(r() % 8); break;
            case 2: b = uint8_t(r() % 150); break;
            case 3: b = uint8_t(r() % 30); break;
            case 4: b = uint8_t(r() % 3); break;
            default: b = uint8_t(r());
            }
        }
        rec[0] = r() % 16 ? uint8_t(type) : uint8_t(r());
        rec[1] = r() % 16 ? uint8_t(subtype) : uint8_t(r());
        uint8_t cellMem[0x26] = {};
        i32(cellMem, int32_t(data));
        i32(cellMem + 0x1e, type);
        std::memcpy(cellMem + 0x22, &subtype, 2);
        h3::map::MapCell cell;
        cell.setup = data;
        cell.objectType = type;
        cell.objectSubtype = subtype;
        // Both generators.
        const uint32_t seed = r(), seed2 = r();
        h3::Random rng;
        rng.Seed(seed);
        ref::CallCdecl<void>(kSrandExe, seed);
        h3::mod::SodSpRandState() = seed2;
        hdopt::SodSpGameState::SodSpSrand(seed2);

        h3::map::RandomizeContext ctx;
        ctx.objects.artifacts = &arts;
        ctx.objects.creatures = &creatures;
        ctx.objects.artifactBanned = &scenario.artifactBanned;
        ctx.objects.randomArtifacts = &used;
        ctx.objects.rng = &rng;
        ctx.spells = &spells;
        ctx.banks = &banks;
        h3::map::RandomizeState st;
        st.lists = &lists;
        st.scenario = &scenario;

        h3::map::SodSpRecord theirsRec = rec, oursRec = rec;
        const bool oursPass = h3::map::SodSpRecordCheck(oursRec, &cell, st, ctx);
        const bool theirsPass = check(theirsRec.data(), nullptr, cellMem) != 0;
        ++cases;
        std::string d;
        if (oursPass != theirsPass) d = "check " + std::to_string(theirsPass);
        else if (oursRec != theirsRec) d = "checked record";
        int ours = 0;
        if (d.empty() && oursPass) {
            passed[size_t(ti)]++;
            ours = h3::map::SodSpRecordApply(oursRec, cell, st, ctx);
            if (ours != 0) {
                ++refused;
            } else {
                apply(theirsRec.data(), nullptr, cellMem);
                applied[size_t(ti)]++;
                if (uint32_t(get32(cellMem)) != cell.setup) d = "cell data";
                for (size_t i = 0; d.empty() && i < nMarkets; ++i)
                    for (int k = 0; d.empty() && k < 7; ++k)
                        if (get32(marketMem.data() + i * 0x1c + 4 * k) != lists.blackMarkets[i].artifacts[size_t(k)])
                            d = "black market " + std::to_string(i) + " slot " + std::to_string(k);
                for (size_t i = 0; d.empty() && i < nUnis; ++i)
                    for (int k = 0; d.empty() && k < 4; ++k)
                        if (get32(uniMem.data() + i * 16 + 4 * k) != lists.universities[i].skills[size_t(k)])
                            d = "university " + std::to_string(i) + " slot " + std::to_string(k) + ": " +
                                std::to_string(get32(uniMem.data() + i * 16 + 4 * k)) + " vs " +
                                std::to_string(lists.universities[i].skills[size_t(k)]);
                for (size_t i = 0; d.empty() && i < nBanks; ++i) {
                    const h3::map::CreatureBank& b = lists.creatureBanks[i];
                    const uint8_t* p = bankMem.data() + i * 0x6c;
                    for (int k = 0; d.empty() && k < 7; ++k)
                        if (get32(p + 4 * k) != b.guards.types[k] || get32(p + 0x1c + 4 * k) != b.guards.counts[k] ||
                            get32(p + 0x38 + 4 * k) != b.resources[size_t(k)])
                            d = "bank " + std::to_string(i) + " slot " + std::to_string(k);
                    if (d.empty() && (get32(p + 0x54) != b.rewardType || p[0x58] != b.rewardCount))
                        d = "bank " + std::to_string(i) + " reward";
                    const uint8_t* begin = reinterpret_cast<const uint8_t*>(uintptr_t(uint32_t(get32(p + 0x60))));
                    const uint8_t* end = reinterpret_cast<const uint8_t*>(uintptr_t(uint32_t(get32(p + 0x64))));
                    const size_t n = begin ? size_t(end - begin) / 4 : 0;
                    if (d.empty() && n != b.artifacts.size()) d = "bank " + std::to_string(i) + " artifact count";
                    for (size_t k = 0; d.empty() && k < n; ++k)
                        if (get32(begin + 4 * k) != b.artifacts[k]) d = "bank " + std::to_string(i) + " artifacts";
                }
                if (d.empty() && std::memcmp(g + kBanned, scenario.artifactBanned.data(), kArts) != 0) d = "banned";
                if (d.empty() && std::memcmp(g + kRandomArts, used.data(), kArts) != 0) d = "used artifacts";
                if (d.empty() && hdopt::ImageRandState() != rng.State()) d = "game rand";
                if (d.empty() && sodSpPtd && *reinterpret_cast<uint32_t*>(sodSpPtd + 0x18) != h3::mod::SodSpRandState())
                    d = "SoD_SP rand";
                gameRolls += rng.State() != seed;
                sodSpRolls += h3::mod::SodSpRandState() != seed2;
            }
        }
        // The bank artifact buffers (the image's: the DLL may have grown or freed them).
        for (size_t i = 0; i < nBanks; ++i) {
            uint8_t* p = bankMem.data() + i * 0x6c;
            if (void* buf = reinterpret_cast<void*>(uintptr_t(uint32_t(get32(p + 0x60))))) exeDelete(buf);
        }
        if (!d.empty() && bad++ < 8) {
            char bytes[64];
            std::snprintf(bytes, sizeof bytes, "%02x %02x | %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x",
                          rec[0], rec[1], rec[4], rec[5], rec[6], rec[7], rec[8], rec[9], rec[10], rec[11], rec[12],
                          rec[13], rec[14], rec[15]);
            test::Fail(__FILE__, __LINE__, "case " + std::to_string(it) + " (type " + std::to_string(type) + "/" +
                                               std::to_string(subtype) + ", data " + std::to_string(int32_t(data)) +
                                               ", record " + bytes + "): " + d);
        }
    }
    std::memset(g + kMarkets, 0, 16);
    std::memset(g + kUniversities, 0, 16);
    std::memset(g + kBanks, 0, 16);
    std::memcpy(bankTable, bankTableSaved.data(), bankTableSaved.size());
    h3::mod::SodSpRandState() = sodSpRandSaved;
    if (sodSpPtd) *reinterpret_cast<uint32_t*>(sodSpPtd + 0x18) = sodSpImageRandSaved;
    std::string per;
    for (int i = 0; i <= kTypeCount; ++i)
        per += " " + std::to_string(i < kTypeCount ? h3::content::Raw(kTypes[i]) : -1) + ":" +
               std::to_string(passed[size_t(i)]) + "/" + std::to_string(applied[size_t(i)]);
    std::printf("  %d cases, %d refused by ours (not compared), %d with game rolls, %d with SoD_SP rolls\n", cases,
                refused, gameRolls, sodSpRolls);
    std::printf("  passed/applied per type:%s\n", per.c_str());
    CHECK_EQ(bad, 0);
    for (int i = 0; i < kTypeCount; ++i) CHECK(applied[size_t(i)] > 0);
}
