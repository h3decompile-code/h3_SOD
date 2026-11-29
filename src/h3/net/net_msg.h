#pragma once
// The large network messages (homm3-decomp netmsg.cpp; GOG addresses): t_memory_file, a growing byte stream over a
// message buffer, and t_complex_net_message, a message whose payload a derived class writes into (and reads from)
// such a stream - the lobby's game header, the network battle's armies. Diff-tested by Diff_NetMsg.
#include <cstdint>
#include <functional>

#include "h3/net/remote.h"

namespace h3::net {

// TAbstractFile's read / write as the derived messages use them.
class AbstractFile {
public:
    virtual ~AbstractFile() = default;
    virtual int Read(void* data, int size) = 0;
    virtual int Write(const void* data, int size) = 0;
};

// t_memory_file (0x14).
class MemoryFile : public AbstractFile {
public:
    // The owning form (expanded into send / sendToDPID): a 100-byte buffer.
    MemoryFile();
    // The borrowing form (expanded into readMessage): over a received message.
    explicit MemoryFile(NetMsg* msg);
    ~MemoryFile() override;  // t_memory_file::~t_memory_file GOG 0x512b00
    int Read(void* data, int size) override;         // t_memory_file::read GOG 0x512b30
    int Write(const void* data, int size) override;  // t_memory_file::write GOG 0x512b80
    MemoryFile(const MemoryFile&) = delete;
    MemoryFile& operator=(const MemoryFile&) = delete;

    uint8_t ownsBuffer = 0;    // +0x04
    char* buffer = nullptr;    // +0x08
    uint32_t capacity = 0;     // +0x0c
    uint32_t position = 0;     // +0x10
};

// The transmissions a complex message uses (remote.cpp's transmitRemoteData / transmitRemoteDataDPID).
struct NetTransport {
    std::function<int(NetMsg* msg, int32_t toWho, bool compress, bool guaranteed)> transmit;
    std::function<int(NetMsg* msg, uint32_t dpid, bool compress, bool guaranteed)> transmitDpid;
};

// t_complex_net_message (0x18: vptr, the header).
class ComplexNetMessage {
public:
    ComplexNetMessage();                         // GOG 0x512c20 (RS_GAME_TRANSMIT_INIT, size 0)
    explicit ComplexNetMessage(int32_t subType);  // GOG 0x512c50
    virtual ~ComplexNetMessage() = default;
    virtual uint8_t Read(AbstractFile& in) = 0;
    virtual uint8_t Write(AbstractFile& out) const = 0;
    uint8_t ReadMessage(NetMsg* msg);                                                       // GOG 0x512e00
    uint8_t Send(const NetTransport& t, int32_t toWho, bool compress, bool guaranteed);    // GOG 0x512d40
    uint8_t SendToDpid(const NetTransport& t, uint32_t dpid, bool compress, bool guaranteed);  // GOG 0x512c80

    NetMsg netmsg;  // +0x04
};

}  // namespace h3::net
