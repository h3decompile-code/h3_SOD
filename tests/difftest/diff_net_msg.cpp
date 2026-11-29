// Diff test of the large network messages (h3/net/net_msg.h) against the image (GOG only): random write / read
// sequences on t_memory_file (owning and borrowing; the growth by 100 or to the write's end, reads past the end cut
// short), and t_complex_net_message's two constructors, send, sendToDPID (the bytes on the wire through the trapped
// transmitRemoteData / transmitRemoteDataDPID) and readMessage, with a derived message (a fake vtable in the image)
// writing and reading its payload in chunks through the file's virtual read / write.
#include <windows.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "difftest/ref_image.h"
#include "difftest/ui_stand.h"
#include "h3/net/net_msg.h"
#include "test.h"

using namespace h3::net;

namespace {

constexpr uint32_t kFileVt = 0x640264, kFileRead = 0x512b30, kFileWrite = 0x512b80, kFileDtor = 0x512b00,
                   kNew = 0x616ed2, kCtor0 = 0x512c20, kCtor1 = 0x512c50, kSendToDpid = 0x512c80, kSend = 0x512d40,
                   kReadMessage = 0x512e00, kTransmit = 0x5545f0, kTransmitDpid = 0x554560;

template <class T>
T& At(uint32_t a) {
    return *reinterpret_cast<T*>(uintptr_t(a));
}
std::string N(int64_t v) { return std::to_string(v); }
std::string Bytes(const void* p, uint32_t n) { return std::string(static_cast<const char*>(p), n); }

std::vector<std::string>* g_log = nullptr;
std::vector<std::vector<uint8_t>> g_chunks;  // the derived message's payload writes
std::vector<int> g_reads;                    // its payload reads (sizes)
int g_readResult = 1;

namespace img {
// The derived message's slots: read(file) and write(file) - thiscall, through the file's virtual read / write.
uint8_t __fastcall Read(void* self, void*, uint32_t file) {
    (void)self;
    std::string got;
    for (int n : g_reads) {
        std::vector<char> b(size_t(n) + 1, 0);
        const int r = ref::CallThis<int>(At<uint32_t>(At<uint32_t>(file) + 4), reinterpret_cast<void*>(uintptr_t(file)), b.data(), n);
        got += N(r) + ":" + Bytes(b.data(), uint32_t(r > 0 ? r : 0)) + "|";
    }
    g_log->push_back("read " + got);
    return uint8_t(g_readResult);
}
uint8_t __fastcall Write(void* self, void*, uint32_t file) {
    (void)self;
    for (const auto& c : g_chunks)
        ref::CallThis<int>(At<uint32_t>(At<uint32_t>(file) + 8), reinterpret_cast<void*>(uintptr_t(file)), c.data(), int(c.size()));
    return 1;
}
const void* g_vt[2] = {reinterpret_cast<const void*>(&Read), reinterpret_cast<const void*>(&Write)};
int g_transmitResult = 1;
int __fastcall Transmit(NetMsg* msg, int32_t toWho, uint32_t compress, uint32_t guaranteed) {
    g_log->push_back("transmit " + N(toWho) + " " + N(compress & 0xff) + " " + N(guaranteed & 0xff) + " " + Bytes(msg, msg->size));
    return g_transmitResult;
}
int __fastcall TransmitDpid(NetMsg* msg, uint32_t dpid, uint32_t compress, uint32_t guaranteed) {
    g_log->push_back("transmit_dpid " + N(dpid) + " " + N(compress & 0xff) + " " + N(guaranteed & 0xff) + " " + Bytes(msg, msg->size));
    return g_transmitResult;
}
}  // namespace img

class Derived : public ComplexNetMessage {
public:
    using ComplexNetMessage::ComplexNetMessage;
    uint8_t Read(AbstractFile& in) override {
        std::string got;
        for (int n : g_reads) {
            std::vector<char> b(size_t(n) + 1, 0);
            const int r = in.Read(b.data(), n);
            got += N(r) + ":" + Bytes(b.data(), uint32_t(r > 0 ? r : 0)) + "|";
        }
        g_log->push_back("read " + got);
        return uint8_t(g_readResult);
    }
    uint8_t Write(AbstractFile& out) const override {
        for (const auto& c : g_chunks) out.Write(c.data(), int(c.size()));
        return 1;
    }
};

}  // namespace

TEST(Diff_NetMsg) {
    if (ref::CurrentBuild() != ref::Build::Gog) SKIP("GOG only");
    int bad = 0;
    auto fail = [&](const std::string& what) {
        if (bad++ < 10) test::Fail(__FILE__, __LINE__, what);
    };
    std::mt19937 rng(5128);
    auto r = [&](int n) { return int(rng() % uint32_t(n)); };
    // t_memory_file.
    int files = 0;
    for (int run = 0; run < 300 && bad < 10; ++run, ++files) {
        const bool borrow = r(3) == 0;
        std::vector<uint8_t> src(size_t(20 + r(200)), uint8_t(0));
        for (auto& b : src) b = uint8_t(r(256));
        const uint32_t sz = uint32_t(src.size());
        std::memcpy(src.data() + 12, &sz, 4);
        std::vector<uint8_t> srcB = src;
        alignas(4) uint8_t f[0x14] = {};
        const uint32_t vt = kFileVt;
        std::memcpy(f, &vt, 4);
        if (borrow) {
            f[4] = 0;
            const uint32_t p = uint32_t(uintptr_t(src.data()));
            std::memcpy(f + 8, &p, 4);
            std::memcpy(f + 0xc, &sz, 4);
        } else {
            f[4] = 1;
            const uint32_t p = ref::CallCdecl<uint32_t>(kNew, 100u);
            std::memcpy(f + 8, &p, 4);
            const uint32_t cap = 100;
            std::memcpy(f + 0xc, &cap, 4);
        }
        std::unique_ptr<MemoryFile> mine = borrow ? std::make_unique<MemoryFile>(reinterpret_cast<NetMsg*>(srcB.data()))
                                                  : std::make_unique<MemoryFile>();
        // The bytes past the last write are uninitialized in both (new char[]): compare reads up to the written end.
        // (Made deterministic: a new buffer's bytes past the write are zeroed on both sides.)
        uint32_t written = 0;
        auto zeroTail = [&]() {
            const uint32_t fp = uint32_t(uintptr_t(f));
            if (!At<uint8_t>(fp + 4)) return;
            const uint32_t cap = At<uint32_t>(fp + 0xc), pos = At<uint32_t>(fp + 0x10);
            if (pos < cap) std::memset(reinterpret_cast<void*>(uintptr_t(At<uint32_t>(fp + 8) + pos)), 0, cap - pos);
            if (mine->ownsBuffer && mine->position < mine->capacity) std::memset(mine->buffer + mine->position, 0, mine->capacity - mine->position);
        };
        if (!borrow) zeroTail();
        written = At<uint32_t>(uint32_t(uintptr_t(f)) + 0xc);
        for (int step = 0; step < 20; ++step) {
            const bool write = r(2);
            const int n = r(4) == 0 ? r(300) : r(40);
            if (write) {
        std::vector<uint8_t> d(size_t(n), uint8_t(0));
                for (auto& b : d) b = uint8_t(r(256));
                const int a = ref::CallThis<int>(kFileWrite, static_cast<void*>(f), d.data(), n);
                const int b = mine->Write(d.data(), n);
                if (a != b) fail("write result");
                if (mine->capacity != written) zeroTail(), written = mine->capacity;
            } else {
                if (n > int(At<uint32_t>(uint32_t(uintptr_t(f)) + 0xc) - At<uint32_t>(uint32_t(uintptr_t(f)) + 0x10)) && r(2)) continue;
                std::vector<char> da(512, 0), db(512, 0);
                const uint32_t before = mine->position;
                const int a = ref::CallThis<int>(kFileRead, static_cast<void*>(f), da.data(), n);
                const int b = mine->Read(db.data(), n);
                const uint32_t valid = written > before ? std::min<uint32_t>(uint32_t(b), written - before) : 0;
                if (a != b || std::memcmp(da.data(), db.data(), valid) != 0) fail("read " + N(n));
            }
            const uint32_t cap = At<uint32_t>(uint32_t(uintptr_t(f)) + 0xc), pos = At<uint32_t>(uint32_t(uintptr_t(f)) + 0x10);
            if (f[4] != mine->ownsBuffer || cap != mine->capacity || pos != mine->position ||
                std::memcmp(reinterpret_cast<void*>(uintptr_t(At<uint32_t>(uint32_t(uintptr_t(f)) + 8))), mine->buffer, cap) != 0) {
                fail("run " + N(run) + " step " + N(step) + ": file state");
                break;
            }
        }
        ref::CallThis<void>(kFileDtor, static_cast<void*>(f));
    }

    // t_complex_net_message.
    std::vector<std::unique_ptr<uistand::BytePatch>> patches;
    patches.push_back(std::make_unique<uistand::BytePatch>(kTransmit, uistand::Jump(kTransmit, reinterpret_cast<const void*>(&img::Transmit))));
    patches.push_back(std::make_unique<uistand::BytePatch>(kTransmitDpid, uistand::Jump(kTransmitDpid, reinterpret_cast<const void*>(&img::TransmitDpid))));
    std::vector<std::string> logA, logB;
    int messages = 0;
    for (int run = 0; run < 300 && bad < 10; ++run, ++messages) {
        g_chunks.clear();
        const int nChunks = r(6);
        for (int i = 0; i < nChunks; ++i) {
            std::vector<uint8_t> c(size_t(r(4) == 0 ? r(250) : r(30)), uint8_t(0));
            for (auto& b : c) b = uint8_t(r(256));
            g_chunks.push_back(c);
        }
        g_reads.clear();
        for (int i = 0; i < r(5); ++i) g_reads.push_back(r(60));
        g_readResult = r(3) ? 1 : 0;
        img::g_transmitResult = r(4) ? 1 : 0;
        const bool typed = r(2);
        const int32_t type = 1000 + r(80);
        alignas(4) uint8_t obj[0x18] = {};
        if (typed)
            ref::CallThis<void*>(kCtor1, static_cast<void*>(obj), type);
        else
            ref::CallThis<void*>(kCtor0, static_cast<void*>(obj));
        if (At<uint32_t>(uint32_t(uintptr_t(obj))) != 0x640270) fail("complex message vtable");
        Derived mine = typed ? Derived(type) : Derived();
        if (std::memcmp(obj + 4, &mine.netmsg, sizeof(NetMsg)) != 0) fail("complex message header");
        const uint32_t vt = uint32_t(uintptr_t(img::g_vt));
        std::memcpy(obj, &vt, 4);
        NetTransport t;
        t.transmit = [](NetMsg* m, int32_t toWho, bool c, bool gu) { return img::Transmit(m, toWho, c, gu); };
        t.transmitDpid = [](NetMsg* m, uint32_t d, bool c, bool gu) { return img::TransmitDpid(m, d, c, gu); };
        const int op = r(3);
        const int32_t toWho = r(3) == 0 ? 0x7f : r(8);
        const uint32_t dpid = uint32_t(r(1000)), compress = uint32_t(r(2)), guaranteed = uint32_t(r(2));
        logA.clear(), logB.clear();
        int a = 0, b = 0;
        std::vector<uint8_t> wire;
        if (op == 2) {
            NetMsg h(1050, 0);
            wire.assign(reinterpret_cast<uint8_t*>(&h), reinterpret_cast<uint8_t*>(&h) + sizeof h);
            for (int i = 0; i < r(120); ++i) wire.push_back(uint8_t(r(256)));
            const uint32_t sz = uint32_t(wire.size());
            std::memcpy(wire.data() + 12, &sz, 4);
        }
        std::vector<uint8_t> wireB = wire;
        g_log = &logA;
        if (op == 0) a = ref::CallThis<uint8_t>(kSend, static_cast<void*>(obj), toWho, compress, guaranteed);
        if (op == 1) a = ref::CallThis<uint8_t>(kSendToDpid, static_cast<void*>(obj), dpid, compress, guaranteed);
        if (op == 2) a = ref::CallThis<uint8_t>(kReadMessage, static_cast<void*>(obj), wire.data());
        g_log = &logB;
        if (op == 0) b = mine.Send(t, toWho, compress != 0, guaranteed != 0);
        if (op == 1) b = mine.SendToDpid(t, dpid, compress != 0, guaranteed != 0);
        if (op == 2) b = mine.ReadMessage(reinterpret_cast<NetMsg*>(wireB.data()));
        g_log = nullptr;
        if (a != b || logA != logB || std::memcmp(obj + 4, &mine.netmsg, sizeof(NetMsg)) != 0) fail("run " + N(run) + " op " + N(op));
    }
    std::printf("    Diff_NetMsg: %d memory files, %d complex messages\n", files, messages);
}
