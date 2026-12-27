// HD stand diff tests of SoD_SP's save chunk (task A2, h3/save/sodsp_save.h): its base64 codec (one round and three),
// the 96-byte blob with its rand noise and the recognition of its timed event, SoD_SP.dll's functions called directly
// against ours. The save and load themselves run through the general save / load tests in an option run (the save's
// HiHook link and the format hooks kept: hd_main.cpp).
#include <windows.h>

#include <array>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <vector>

#include "difftest/hd_options.h"
#include "h3/mod/options.h"
#include "h3/save/sodsp_save.h"
#include "test.h"

namespace {

using G = hdopt::SodSpGameState;
// SoD_SP 1.19.3.x RVAs.
constexpr uint32_t kEncode = 0x17be0, kDecode = 0x17d40, kEncode3 = 0x17ec0, kDecode3 = 0x17f70, kBlob = 0x1b420,
                   kIsEvent = 0x1a6e0;
constexpr uint32_t kFree = 0x60b0f0;           // the exe's free (SoD_SP frees its buffers with it)
constexpr uint32_t kCombatManager = 0x699420;  // combatManager* (the quick-spell targets)
// The codec's functions take ecx, edx and one stack argument that the caller removes (a plain RET: LTCG's own
// convention, not __fastcall's RET 4): data in ecx, its size in edx (the x3 encoder: the 96-byte blob in ecx, edx
// unused), the result's size through the stack argument.
uint8_t* CallCoder(const uint8_t* fn, const void* data, uint32_t count, int* outSize) {
    uint8_t* result;
    __asm {
        push outSize
        mov ecx, data
        mov edx, count
        call fn
        add esp, 4
        mov result, eax
    }
    return result;
}
using BlobFn = void(__fastcall*)(uint8_t* blob);
using IsEventFn = uint32_t(__fastcall*)(const uint8_t* game);

void FreeImage(void* p) {
    if (p) reinterpret_cast<void(__cdecl*)(void*)>(uintptr_t(kFree))(p);
}

// The image's result as a byte vector (null: failed). The size by reference: read after the call in the argument.
bool Run(uint8_t* p, const int& size, std::vector<uint8_t>& out) {
    if (!p) return false;
    if (size < 0 || size > 0x10000) {
        std::printf("  the image's result size %d\n", size);
        std::fflush(stdout);
        out.clear();
        return true;
    }
    out.assign(p, p + size);
    FreeImage(p);
    return true;
}

// Text near what the decoder meets: the alphabet, '=', line feeds and now and then another byte.
std::string NoisyText(std::mt19937& r) {
    static const char kChars[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string s;
    const int n = int(r() % 200);
    for (int i = 0; i < n; ++i) {
        const uint32_t k = r() % 100;
        s += k < 80 ? kChars[r() % 64] : k < 88 ? '=' : k < 95 ? '\n' : char(r() % 256);
    }
    return s;
}

}  // namespace

TEST(HdStand_SodSpSaveCodec) {
    uint8_t* base = G::At(0);
    if (!base || !G::Module()) SKIP("SoD_SP.dll not loaded");
    std::string why;
    if (!G::Check(&why)) SKIP(why.c_str());
    auto encode = [&](const void* data, uint32_t size, int* out) { return CallCoder(base + kEncode, data, size, out); };
    auto decode = [&](const void* data, uint32_t size, int* out) { return CallCoder(base + kDecode, data, size, out); };
    auto encode3 = [&](const void* blob, int* out) { return CallCoder(base + kEncode3, blob, 0, out); };
    auto decode3 = [&](const void* data, uint32_t size, int* out) { return CallCoder(base + kDecode3, data, size, out); };
    std::mt19937 r(0xa2);
    int bad = 0;
    auto fail = [&](int line, const std::string& what) {
        if (bad++ < 8) test::Fail(__FILE__, line, what);
    };
    const int cases = test::Cases(3000);
    int decodedOk = 0;
    for (int c = 0; c < cases; ++c) {
        // One round: random bytes of every length up to a few lines.
        std::vector<uint8_t> data(r() % 260);
        for (uint8_t& b : data) b = uint8_t(r());
        int size = 0;
        std::vector<uint8_t> theirs;
        if (!Run(encode(data.data(), uint32_t(data.size()), &size), size, theirs)) {
            if (!data.empty()) fail(__LINE__, "the image's encoder failed");
        } else {
            const std::string ours = h3::save::SodSpBase64Encode(data.data(), data.size());
            if (std::string(theirs.begin(), theirs.end()) != ours)
                fail(__LINE__, "encode of " + std::to_string(data.size()) + " bytes differs");
        }
        // The decoder on its own encoding, on noisy text and on an encoding with a byte changed.
        for (int k = 0; k < 3; ++k) {
            std::string text = k == 1 ? NoisyText(r) : h3::save::SodSpBase64Encode(data.data(), data.size());
            if (k == 2 && !text.empty()) text[r() % text.size()] = "A=\n+/z#"[r() % 7];
            std::vector<uint8_t> ours;
            const bool okOurs =
                h3::save::SodSpBase64Decode(reinterpret_cast<const uint8_t*>(text.data()), text.size(), ours);
            size = 0;
            const bool okTheirs = Run(decode(text.data(), uint32_t(text.size()), &size), size, theirs);
            if (okOurs != okTheirs)
                fail(__LINE__, "decode result " + std::to_string(okTheirs) + "/" + std::to_string(okOurs) + " (" +
                                   std::to_string(text.size()) + " chars)");
            else if (okOurs && ours != theirs)
                fail(__LINE__, "decode of " + std::to_string(text.size()) + " chars differs");
            decodedOk += okOurs;
        }
        // Three rounds: the 96-byte blob and back (its text, then that text with a byte changed).
        std::array<uint8_t, h3::save::kSodSpBlobSize> blob;
        for (uint8_t& b : blob) b = uint8_t(r());
        size = 0;
        if (!Run(encode3(blob.data(), &size), size, theirs)) {
            fail(__LINE__, "the image's encoder x3 failed");
            continue;
        }
        std::string text = h3::save::SodSpBase64x3Encode(blob.data(), blob.size());
        if (std::string(theirs.begin(), theirs.end()) != text) fail(__LINE__, "encode x3 differs");
        if (c % 2) text[r() % text.size()] = "A=\n+/z#"[r() % 7];
        std::vector<uint8_t> ours;
        const bool okOurs = h3::save::SodSpBase64x3Decode(reinterpret_cast<const uint8_t*>(text.data()), text.size(), ours);
        size = 0;
        const bool okTheirs = Run(decode3(text.data(), uint32_t(text.size()), &size), size, theirs);
        if (okOurs != okTheirs || (okOurs && ours != theirs)) fail(__LINE__, "decode x3 differs");
    }
    std::printf("  %d cases: encode / decode (%d decoded) / x3 alike, %d differences\n", cases, decodedOk, bad);
    CHECK_EQ(bad, 0);
}

TEST(HdStand_SodSpSaveBlob) {
    uint8_t* base = G::At(0);
    if (!base || !G::Module()) SKIP("SoD_SP.dll not loaded");
    std::string why;
    if (!G::Check(&why)) SKIP(why.c_str());
    auto blobFn = reinterpret_cast<BlobFn>(base + kBlob);
    auto isEvent = reinterpret_cast<IsEventFn>(base + kIsEvent);
    const G saved = G::Capture();
    const h3::mod::SodSpSession oursSaved = h3::mod::SodSpSessionState();
    const uint32_t oursRand = h3::mod::SodSpRandState();
    uint32_t& cmSlot = *reinterpret_cast<uint32_t*>(uintptr_t(kCombatManager));
    const uint32_t cmSaved = cmSlot;
    std::mt19937 r(0xb10b);
    int bad = 0;
    auto fail = [&](int line, const std::string& what) {
        if (bad++ < 8) test::Fail(__FILE__, line, what);
    };
    const int cases = test::Cases(2000);
    for (int c = 0; c < cases; ++c) {
        G game = saved;
        h3::mod::SodSpSession& s = game.session;
        for (auto& l : s.locks) l = uint8_t(r() % 4 == 0 ? r() : r() % 3);
        for (auto& f : s.features) f = uint8_t(r() % 4 == 0 ? r() : r() % 2);
        s.findMe = int32_t(r() % 5) - 1;
        const uint32_t cm = r() % 2 ? 0x1000000u + (r() & 0xfffff0u) : 0;
        for (int j = 0; j < 10; ++j) {
            s.quickSpells[size_t(3 * j)] = int32_t(r() % 80) - 1;
            s.quickSpells[size_t(3 * j + 1)] = int32_t(r() % 200) - 1;
            const uint32_t k = r() % 4;
            s.quickSpells[size_t(3 * j + 2)] =
                k == 0 ? 0 : k == 1 ? int32_t(r()) : int32_t(cm + 0x54cc + (int32_t(r() % 60) - 10) * 0x548);
        }
        game.randState = r();
        game.Apply();
        game.SetOurs(false);
        cmSlot = cm;
        std::array<uint8_t, h3::save::kSodSpBlobSize> theirs{};
        const uint32_t version = uint32_t(h3::save::kSodSpSaveVersion);
        std::memcpy(theirs.data() + 1, &version, 4);  // FUN_1001a760's prefill
        blobFn(theirs.data());
        const auto ours = h3::save::SodSpSaveBlob(h3::mod::SodSpSessionState(), cm);
        for (size_t i = 0; i < ours.size(); ++i)
            if (ours[i] != theirs[i]) {
                fail(__LINE__, "case " + std::to_string(c) + ": blob byte " + std::to_string(i));
                break;
            }
        if (G::Capture().randState != h3::mod::SodSpRandState()) fail(__LINE__, "rand state after the blob");
        // The event built from it and changed at random against FUN_1001a6e0 on a stand-in game's event list.
        std::vector<h3::map::TimedEvent> events(1 + r() % 2);
        events.back() = h3::save::SodSpEvent(h3::save::SodSpBase64x3Encode(ours.data(), ours.size()));
        h3::map::TimedEvent& e = events.back();
        switch (r() % 10) {
        case 0: e.players = uint8_t(r()); break;
        case 1: e.humans = uint8_t(r() % 2); break;
        case 2: e.computers = uint8_t(r() % 2); break;
        case 3: e.firstDay = uint16_t(r() % 3); break;
        case 4: e.period = uint16_t(r() % 3 ? 0 : 0x492 + r() % 3); break;
        case 5: reinterpret_cast<uint8_t*>(e.resources)[r() % 28] ^= uint8_t(r() % 3 ? 0x20 : 1 + r() % 255); break;
        case 6: e.text.clear(); break;
        case 7: events.clear(); break;
        default: break;
        }
        // The stand-in: the list's begin / end at game +0x1fbf4 / +0x1fbf8, each event 0x34 bytes (text: VC6 string
        // {allocator, ptr, length, capacity}; resources +0x10; players +0x2c, humans +0x2d, computers +0x2e,
        // firstDay +0x30, period +0x32).
        std::vector<uint8_t> list(events.size() * 0x34 + 4);
        for (size_t i = 0; i < events.size(); ++i) {
            uint8_t* p = list.data() + i * 0x34;
            const h3::map::TimedEvent& t = events[i];
            const uint32_t text = t.text.empty() ? 0 : uint32_t(uintptr_t(t.text.c_str()));
            const uint32_t len = uint32_t(t.text.size());
            std::memcpy(p + 4, &text, 4);
            std::memcpy(p + 8, &len, 4);
            std::memcpy(p + 12, &len, 4);
            std::memcpy(p + 0x10, t.resources, 28);
            p[0x2c] = t.players;
            p[0x2d] = t.humans;
            p[0x2e] = t.computers;
            std::memcpy(p + 0x30, &t.firstDay, 2);
            std::memcpy(p + 0x32, &t.period, 2);
        }
        static std::vector<uint8_t> gameObject(0x1fc00);
        const uint32_t begin = uint32_t(uintptr_t(list.data())), end = begin + uint32_t(events.size() * 0x34);
        std::memcpy(gameObject.data() + 0x1fbf4, &begin, 4);
        std::memcpy(gameObject.data() + 0x1fbf8, &end, 4);
        const bool theirsIs = isEvent(gameObject.data()) != 0;
        if (theirsIs != h3::save::IsSodSpEvent(events))
            fail(__LINE__, "case " + std::to_string(c) + ": recognition " + std::to_string(theirsIs));
    }
    // Our option table against the stand's (the locks a map or a save sets go to these fields).
    for (const hdopt::SodSpOptionInfo& o : hdopt::PortedSodSpOptions())
        if (o.index >= 0 && o.index < hdopt::kSodSpOptionCount && h3::mod::SodSpOptionField(o.index) != o.field)
            fail(__LINE__, std::string("SodSpOptionField differs for ") + o.name);
    std::printf("  %d cases: the blob, its rand and the event's recognition alike, %d differences\n", cases, bad);
    cmSlot = cmSaved;
    saved.Apply();
    h3::mod::SodSpSessionState() = oursSaved;
    h3::mod::SodSpRandState() = oursRand;
    CHECK_EQ(bad, 0);
}
