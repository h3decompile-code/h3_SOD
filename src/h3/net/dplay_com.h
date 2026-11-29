#pragma once
// DirectPlay's COM interfaces and records as the game uses them (IDirectPlay4A, IDirectPlayLobby3A; the DirectX 6
// SDK's layouts and method order, x86 stdcall). The network layer (h3/net/dplay) calls the system's DirectPlay
// through these - the same ABI as the original's calls - or any object with the same layout (the diff tests' fakes,
// or our own transport). GOG addresses of the exe's GUID constants are in the comments.
#include <cstddef>
#include <cstdint>

#include <guiddef.h>

namespace h3::net {

using HResult = int32_t;
constexpr HResult DpErr(uint32_t code) { return HResult(0x88770000u + code); }
constexpr HResult kDpOk = 0;
constexpr HResult kDpErrBufferTooSmall = DpErr(30), kDpErrNoMessages = DpErr(190);

struct DpName {  // DPNAME
    uint32_t size = 0, flags = 0;
    char* shortName = nullptr;
    char* longName = nullptr;
};
static_assert(sizeof(DpName) == 0x10 || sizeof(void*) != 4, "DPNAME");

struct DpSessionDesc2 {  // DPSESSIONDESC2
    uint32_t size, flags;
    GUID guidInstance, guidApplication;
    uint32_t maxPlayers, currentPlayers;
    char* sessionName;
    char* password;
    uint32_t reserved1, reserved2, user1, user2, user3, user4;
};

struct DpLConnection {  // DPLCONNECTION
    uint32_t size, flags;
    DpSessionDesc2* sessionDesc;
    DpName* playerName;
    GUID guidSp;
    void* address;
    uint32_t addressSize;
};

struct DpChat {  // DPCHAT
    uint32_t size, flags;
    char* message;
};

// The system messages DirectPlay hands out (dplay.h's DPMSG_* structures). Their pointer fields follow the pointer
// size, so the offsets differ on x64; the x86 layouts (asserted below) are the original's.
struct DpMsgChat {  // DPMSG_CHAT
    uint32_t type, flags, fromPlayer, toPlayer;
    DpChat* chat;
};
struct DpMsgCreatePlayerOrGroup {  // DPMSG_CREATEPLAYERORGROUP
    uint32_t type, playerType, dpid, currentPlayers;
    void* data;
    uint32_t dataSize;
    DpName name;
    uint32_t parent, flags;
};
struct DpMsgDestroyPlayerOrGroup {  // DPMSG_DESTROYPLAYERORGROUP
    uint32_t type, playerType, dpid;
    void* localData;
    uint32_t localDataSize;
    void* remoteData;
    uint32_t remoteDataSize;
    DpName name;
    uint32_t parent, flags;
};
static_assert(sizeof(void*) != 4 || (sizeof(DpChat) == 12 && sizeof(DpMsgChat) == 20), "DPMSG_CHAT");
static_assert(sizeof(void*) != 4 ||
                  (sizeof(DpMsgCreatePlayerOrGroup) == 0x30 && offsetof(DpMsgCreatePlayerOrGroup, name) == 24),
              "DPMSG_CREATEPLAYERORGROUP");
static_assert(sizeof(void*) != 4 ||
                  (sizeof(DpMsgDestroyPlayerOrGroup) == 0x34 && offsetof(DpMsgDestroyPlayerOrGroup, name) == 28),
              "DPMSG_DESTROYPLAYERORGROUP");

struct DpCaps {  // DPCAPS (0x28 bytes)
    uint32_t size, flags, maxBufferSize, maxQueueSize, maxPlayers, hundredBaud, latency, maxLocalPlayers,
        headerLength, timeout;
};

struct DpApplicationDesc {  // DPAPPLICATIONDESC
    uint32_t size, flags;
    char* applicationName;
    GUID guidApplication;
    char* filename;
    char* commandLine;
    char* path;
    char* currentDirectory;
    char* description;
    uint16_t* descriptionW;
    char* executable;
};

struct DpCompoundAddressElement {  // DPCOMPOUNDADDRESSELEMENT
    GUID guidDataType;
    uint32_t dataSize;
    const void* data;
};

// DPSYS_* system message types.
enum : uint32_t {
    kDpSysCreatePlayerOrGroup = 0x03, kDpSysDestroyPlayerOrGroup = 0x05, kDpSysAddPlayerToGroup = 0x07,
    kDpSysDeletePlayerFromGroup = 0x21, kDpSysSessionLost = 0x31, kDpSysHost = 0x101,
    kDpSysSetPlayerOrGroupData = 0x102, kDpSysSetPlayerOrGroupName = 0x103, kDpSysSetSessionDesc = 0x104,
    kDpSysAddGroupToGroup = 0x105, kDpSysDeleteGroupFromGroup = 0x106, kDpSysSecureMessage = 0x107,
    kDpSysStartSession = 0x108, kDpSysChat = 0x109
};

using DpEnumPlayersCb2 = int(__stdcall*)(uint32_t, uint32_t, const DpName*, uint32_t, void*);
using DpEnumSessionsCb2 = int(__stdcall*)(const DpSessionDesc2*, uint32_t*, uint32_t, void*);
using DpEnumConnectionsCb = int(__stdcall*)(const GUID*, void*, uint32_t, const DpName*, uint32_t, void*);
using DpEnumAddressCb = int(__stdcall*)(const GUID*, uint32_t, const void*, void*);

struct IDirectPlay4A {
    virtual HResult __stdcall QueryInterface(const GUID& riid, void** ppv) = 0;
    virtual uint32_t __stdcall AddRef() = 0;
    virtual uint32_t __stdcall Release() = 0;
    virtual HResult __stdcall AddPlayerToGroup(uint32_t idGroup, uint32_t idPlayer) = 0;
    virtual HResult __stdcall Close() = 0;
    virtual HResult __stdcall CreateGroup(uint32_t* idGroup, DpName* name, void* data, uint32_t size, uint32_t flags) = 0;
    virtual HResult __stdcall CreatePlayer(uint32_t* idPlayer, DpName* name, void* event, void* data, uint32_t size,
                                           uint32_t flags) = 0;
    virtual HResult __stdcall DeletePlayerFromGroup(uint32_t idGroup, uint32_t idPlayer) = 0;
    virtual HResult __stdcall DestroyGroup(uint32_t idGroup) = 0;
    virtual HResult __stdcall DestroyPlayer(uint32_t idPlayer) = 0;
    virtual HResult __stdcall EnumGroupPlayers(uint32_t idGroup, GUID* instance, DpEnumPlayersCb2 cb, void* context,
                                               uint32_t flags) = 0;
    virtual HResult __stdcall EnumGroups(GUID* instance, DpEnumPlayersCb2 cb, void* context, uint32_t flags) = 0;
    virtual HResult __stdcall EnumPlayers(GUID* instance, DpEnumPlayersCb2 cb, void* context, uint32_t flags) = 0;
    virtual HResult __stdcall EnumSessions(DpSessionDesc2* desc, uint32_t timeout, DpEnumSessionsCb2 cb, void* context,
                                           uint32_t flags) = 0;
    virtual HResult __stdcall GetCaps(DpCaps* caps, uint32_t flags) = 0;
    virtual HResult __stdcall GetGroupData(uint32_t idGroup, void* data, uint32_t* size, uint32_t flags) = 0;
    virtual HResult __stdcall GetGroupName(uint32_t idGroup, void* data, uint32_t* size) = 0;
    virtual HResult __stdcall GetMessageCount(uint32_t idPlayer, uint32_t* count) = 0;
    virtual HResult __stdcall GetPlayerAddress(uint32_t idPlayer, void* data, uint32_t* size) = 0;
    virtual HResult __stdcall GetPlayerCaps(uint32_t idPlayer, DpCaps* caps, uint32_t flags) = 0;
    virtual HResult __stdcall GetPlayerData(uint32_t idPlayer, void* data, uint32_t* size, uint32_t flags) = 0;
    virtual HResult __stdcall GetPlayerName(uint32_t idPlayer, void* data, uint32_t* size) = 0;
    virtual HResult __stdcall GetSessionDesc(void* data, uint32_t* size) = 0;
    virtual HResult __stdcall Initialize(GUID* guid) = 0;
    virtual HResult __stdcall Open(DpSessionDesc2* desc, uint32_t flags) = 0;
    virtual HResult __stdcall Receive(uint32_t* idFrom, uint32_t* idTo, uint32_t flags, void* data, uint32_t* size) = 0;
    virtual HResult __stdcall Send(uint32_t idFrom, uint32_t idTo, uint32_t flags, void* data, uint32_t size) = 0;
    virtual HResult __stdcall SetGroupData(uint32_t idGroup, void* data, uint32_t size, uint32_t flags) = 0;
    virtual HResult __stdcall SetGroupName(uint32_t idGroup, DpName* name, uint32_t flags) = 0;
    virtual HResult __stdcall SetPlayerData(uint32_t idPlayer, void* data, uint32_t size, uint32_t flags) = 0;
    virtual HResult __stdcall SetPlayerName(uint32_t idPlayer, DpName* name, uint32_t flags) = 0;
    virtual HResult __stdcall SetSessionDesc(DpSessionDesc2* desc, uint32_t flags) = 0;
    virtual HResult __stdcall AddGroupToGroup(uint32_t idParent, uint32_t idGroup) = 0;
    virtual HResult __stdcall CreateGroupInGroup(uint32_t idParent, uint32_t* idGroup, DpName* name, void* data,
                                                 uint32_t size, uint32_t flags) = 0;
    virtual HResult __stdcall DeleteGroupFromGroup(uint32_t idParent, uint32_t idGroup) = 0;
    virtual HResult __stdcall EnumConnections(const GUID* app, DpEnumConnectionsCb cb, void* context, uint32_t flags) = 0;
    virtual HResult __stdcall EnumGroupsInGroup(uint32_t idGroup, GUID* instance, DpEnumPlayersCb2 cb, void* context,
                                                uint32_t flags) = 0;
    virtual HResult __stdcall GetGroupConnectionSettings(uint32_t flags, uint32_t idGroup, void* data, uint32_t* size) = 0;
    virtual HResult __stdcall InitializeConnection(void* connection, uint32_t flags) = 0;
    virtual HResult __stdcall SecureOpen(const DpSessionDesc2* desc, uint32_t flags, const void* security,
                                         const void* credentials) = 0;
    virtual HResult __stdcall SendChatMessage(uint32_t idFrom, uint32_t idTo, uint32_t flags, void* chat) = 0;
    virtual HResult __stdcall SetGroupConnectionSettings(uint32_t flags, uint32_t idGroup, void* connection) = 0;
    virtual HResult __stdcall StartSession(uint32_t flags, uint32_t idGroup) = 0;
    virtual HResult __stdcall GetGroupFlags(uint32_t idGroup, uint32_t* flags) = 0;
    virtual HResult __stdcall GetGroupParent(uint32_t idGroup, uint32_t* idParent) = 0;
    virtual HResult __stdcall GetPlayerAccount(uint32_t idPlayer, uint32_t flags, void* data, uint32_t* size) = 0;
    virtual HResult __stdcall GetPlayerFlags(uint32_t idPlayer, uint32_t* flags) = 0;
    virtual HResult __stdcall GetGroupOwner(uint32_t idGroup, uint32_t* idOwner) = 0;
    virtual HResult __stdcall SetGroupOwner(uint32_t idGroup, uint32_t idOwner) = 0;
    virtual HResult __stdcall SendEx(uint32_t idFrom, uint32_t idTo, uint32_t flags, void* data, uint32_t size,
                                     uint32_t priority, uint32_t timeout, void* context, uint32_t* msgId) = 0;
    virtual HResult __stdcall GetMessageQueue(uint32_t idFrom, uint32_t idTo, uint32_t flags, uint32_t* numMsgs,
                                              uint32_t* numBytes) = 0;
};

struct IDirectPlayLobby3A {
    virtual HResult __stdcall QueryInterface(const GUID& riid, void** ppv) = 0;
    virtual uint32_t __stdcall AddRef() = 0;
    virtual uint32_t __stdcall Release() = 0;
    virtual HResult __stdcall Connect(uint32_t flags, void** dp, void* unk) = 0;
    virtual HResult __stdcall CreateAddress(const GUID& sp, const GUID& dataType, const void* data, uint32_t dataSize,
                                            void* address, uint32_t* addressSize) = 0;
    virtual HResult __stdcall EnumAddress(DpEnumAddressCb cb, const void* address, uint32_t size, void* context) = 0;
    virtual HResult __stdcall EnumAddressTypes(void* cb, const GUID& sp, void* context, uint32_t flags) = 0;
    virtual HResult __stdcall EnumLocalApplications(void* cb, void* context, uint32_t flags) = 0;
    virtual HResult __stdcall GetConnectionSettings(uint32_t appId, void* data, uint32_t* size) = 0;
    virtual HResult __stdcall ReceiveLobbyMessage(uint32_t flags, uint32_t appId, uint32_t* msgFlags, void* data,
                                                  uint32_t* size) = 0;
    virtual HResult __stdcall RunApplication(uint32_t flags, uint32_t* appId, void* conn, void* event) = 0;
    virtual HResult __stdcall SendLobbyMessage(uint32_t flags, uint32_t appId, void* data, uint32_t size) = 0;
    virtual HResult __stdcall SetConnectionSettings(uint32_t flags, uint32_t appId, void* conn) = 0;
    virtual HResult __stdcall SetLobbyMessageEvent(uint32_t flags, uint32_t appId, void* event) = 0;
    virtual HResult __stdcall CreateCompoundAddress(const void* elements, uint32_t count, void* address,
                                                    uint32_t* size) = 0;
    virtual HResult __stdcall ConnectEx(uint32_t flags, const GUID& riid, void** dp, void* unk) = 0;
    virtual HResult __stdcall RegisterApplication(uint32_t flags, void* desc) = 0;
    virtual HResult __stdcall UnregisterApplication(uint32_t flags, const GUID& app) = 0;
    virtual HResult __stdcall WaitForConnectionSettings(uint32_t flags) = 0;
};

// The DirectPlay GUIDs the game uses (the exe's copies at GOG 0x643d58..0x643e28, in this order).
extern const GUID kGuidNull, kDpaidComPort, kDpaidINet, kDpaidModem, kDpaidPhone, kDpaidServiceProvider,
    kClsidDirectPlayLobby, kIidIDirectPlayLobby3A, kDpspGuidModem, kDpspGuidSerial, kDpspGuidTcpip, kDpspGuidIpx,
    kClsidDirectPlay, kIidIDirectPlay4A;

}  // namespace h3::net
