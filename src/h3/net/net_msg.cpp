// The large network messages (net_msg.h). homm3-decomp netmsg.cpp; GOG addresses.
#include "h3/net/net_msg.h"

#include <cstring>

namespace h3::net {

MemoryFile::MemoryFile() {
    ownsBuffer = 1;
    buffer = new char[100];
    capacity = 100;
    position = 0;
}

MemoryFile::MemoryFile(NetMsg* msg) {
    ownsBuffer = 0;
    buffer = reinterpret_cast<char*>(msg);
    capacity = msg->size;
    position = 0;
}

// t_memory_file::~t_memory_file GOG 0x512b00.
MemoryFile::~MemoryFile() {
    if (ownsBuffer) delete[] buffer;
}

// t_memory_file::read GOG 0x512b30: at most what is left (unsigned arithmetic, as the original's).
int MemoryFile::Read(void* data, int size) {
    if (position + uint32_t(size) > capacity) size = int(capacity - position);
    std::memcpy(data, buffer + position, size_t(uint32_t(size)));
    position += uint32_t(size);
    return size;
}

// t_memory_file::write GOG 0x512b80: the buffer grown (by 100, or to the end of the write) into a new owned block.
int MemoryFile::Write(const void* data, int size) {
    if (position + uint32_t(size) > capacity) {
        uint32_t grown = capacity + 100;
        if (position + uint32_t(size) > grown) grown = position + uint32_t(size);
        char* b = new char[grown];
        std::memcpy(b, buffer, position);
        if (ownsBuffer) delete[] buffer;
        buffer = b;
        ownsBuffer = 1;
        capacity = grown;
    }
    std::memcpy(buffer + position, data, size_t(uint32_t(size)));
    position += uint32_t(size);
    return size;
}

// t_complex_net_message::t_complex_net_message GOG 0x512c20 / GOG 0x512c50.
ComplexNetMessage::ComplexNetMessage() : netmsg(kRsGameTransmitInit, 0) {}
ComplexNetMessage::ComplexNetMessage(int32_t subType) : netmsg(subType, 0) {}

// t_complex_net_message::sendToDPID GOG 0x512c80: the header and the payload into a memory file, its size stamped,
// sent to the id (transmitRemoteDataDPID GOG 0x554560: the transport's).
uint8_t ComplexNetMessage::SendToDpid(const NetTransport& t, uint32_t dpid, bool compress, bool guaranteed) {
    MemoryFile out;
    out.Write(&netmsg, sizeof(NetMsg));
    Write(out);
    auto* wire = reinterpret_cast<NetMsg*>(out.buffer);
    wire->size = out.position;
    return t.transmitDpid(wire, dpid, compress, guaranteed) != 0 ? 1 : 0;
}

// t_complex_net_message::send GOG 0x512d40: as sendToDPID, to a player or all (transmitRemoteData GOG 0x5545f0).
uint8_t ComplexNetMessage::Send(const NetTransport& t, int32_t toWho, bool compress, bool guaranteed) {
    MemoryFile out;
    out.Write(&netmsg, sizeof(NetMsg));
    Write(out);
    auto* wire = reinterpret_cast<NetMsg*>(out.buffer);
    wire->size = out.position;
    return t.transmit(wire, toWho, compress, guaranteed) != 0 ? 1 : 0;
}

// t_complex_net_message::readMessage GOG 0x512e00: the header, then the payload (read by the derived class).
uint8_t ComplexNetMessage::ReadMessage(NetMsg* msg) {
    MemoryFile in(msg);
    in.Read(&netmsg, sizeof(NetMsg));
    return Read(in) ? 1 : 0;
}

}  // namespace h3::net
