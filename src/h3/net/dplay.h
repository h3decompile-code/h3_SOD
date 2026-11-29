#pragma once
// The DirectPlay wrapper (homm3-decomp dxplay.cpp and dxplay.h; GOG addresses): CDPlay over IDirectPlay4A (sessions,
// players, groups, sending, receiving and the system-message dispatch, the enumerations into CAutoArrays), CDPlayLobby
// over IDirectPlayLobby3A (the connection addresses of TCP/IP, IPX, modem and serial, a lobby launch's settings).
// Every DirectPlay call is reproduced 1:1 through the COM interfaces of dplay_com.h; the transport is the system's
// DirectPlay (or any object with that ABI). Diff-tested by Diff_DPlay (the image's and our wrapper over one fake).
#include <cstdint>
#include <cstring>

#include "h3/net/dplay_com.h"

namespace h3::net {

// The process services the wrapper uses (ole32 / kernel32).
class ComHost {
public:
    virtual ~ComHost() = default;
    virtual void CoInitialize() = 0;
    virtual HResult CoCreateInstance(const GUID& clsid, const GUID& iid, void** out) = 0;
    virtual bool GetCurrentDirectory(char* buffer, uint32_t size) = 0;  // GetCurrentDirectoryA (false: 0)
    virtual void* GlobalAllocLock(uint32_t size) = 0;                   // GlobalLock(GlobalAlloc(GHND, size))
};

// CAutoArray<T> (array.h): a growing array of owned pointers (step 25).
template <class T>
class AutoArray {
public:
    AutoArray() = default;
    // CAutoArray::~CAutoArray (GOG 0x499f00 CDPlayAddressElement).
    virtual ~AutoArray() { Destroy(1); }
    AutoArray(const AutoArray&) = delete;
    AutoArray& operator=(const AutoArray&) = delete;
    // CAutoArray::destroy (GOG 0x512570 CDPlaySession, 0x499f60 CDPlayAddressElement).
    void Destroy(uint8_t deleteData = 1) {
        for (uint32_t i = 0; i < size_; ++i) {
            T* e = Get(i);
            if (deleteData) delete e;
        }
        delete[] array_;
        array_ = nullptr;
        size_ = allocSize_ = 0;
    }
    // CAutoArray::add (GOG 0x558410 CDPlayPlayer).
    virtual uint8_t Add(T* e) {
        if (allocSize_ <= size_) {
            allocSize_ += step_;
            T** grown = new T*[allocSize_];
            if (array_) {
                std::memcpy(grown, array_, size_ * sizeof(T*));
                delete[] array_;
            }
            array_ = grown;
        }
        ++size_;
        return Put(size_ - 1, e);
    }
    // CAutoArray::get (GOG 0x499fc0 CDPlayAddressElement).
    virtual T* Get(uint32_t i) { return i >= size_ ? nullptr : array_[i]; }
    // CAutoArray::put (GOG 0x499fe0 CDPlayAddressElement).
    virtual uint8_t Put(uint32_t i, T* e) {
        if (i >= size_) return 0;
        array_[i] = e;
        return 1;
    }
    // CAutoArray::deleteElement (GOG 0x5125d0 CDPlaySession): the pointer dropped, not deleted.
    virtual uint8_t DeleteElement(uint32_t i) {
        if (i >= size_) return 0;
        for (uint32_t k = i; k < size_ - 1; ++k) array_[k] = array_[k + 1];
        --size_;
        return 1;
    }
    // CAutoArray::insert (GOG 0x512610 CDPlaySession).
    virtual uint8_t Insert(uint32_t next, T* e) {
        if (next >= size_) return 0;
        T* last = Get(size_ - 1);
        for (uint32_t k = size_ - 1; k > next; --k) array_[k] = array_[k - 1];
        Put(next, e);
        Add(last);
        return 1;
    }
    // CAutoArray::getCount (GOG 0x49a010 CDPlayAddressElement).
    virtual uint32_t GetCount() { return size_; }

    uint32_t step_ = 25;     // +0x04
    T** array_ = nullptr;    // +0x08
    uint32_t allocSize_ = 0; // +0x0c
    uint32_t size_ = 0;      // +0x10
};

struct DPlaySession {  // CDPlaySession (0x10c)
    uint32_t flags = 0;
    GUID guidInstance{}, guidApp{};
    uint32_t maxPlayers = 0, playerCount = 0;
    char sessionName[128] = {};
    char password[80] = {};
    uint32_t user1 = 0, user2 = 0, user3 = 0, user4 = 0;
    explicit DPlaySession(const DpSessionDesc2* s);
    // CDPlaySession::isJoinDisabled GOG 0x5112c0: the session closed to joins (0x20), not joinable (1), or full.
    uint8_t IsJoinDisabled() const { return (flags & 0x20) || (flags & 1) || playerCount == maxPlayers ? 1 : 0; }
    uint8_t IsPasswordProtected() const { return flags & 0x400 ? 1 : 0; }
};

struct DPlayConnection {  // CDPlayConnection (0x98)
    GUID guidSp{};
    uint8_t* connection = nullptr;
    char name[128] = {};
    uint32_t size = 0;
    DPlayConnection(const GUID* guid, uint32_t connSize, const void* conn, const char* connName);
    ~DPlayConnection() { delete[] connection; }
};

struct DPlayMsg {  // CDPlayMsg
    uint8_t* data = nullptr;
    uint32_t dataSize = 0;
    DPlayMsg() = default;
    // CDPlayMsg::~CDPlayMsg GOG 0x497790.
    ~DPlayMsg() { Destroy(); }
    uint8_t AllocSize(uint32_t size) {
        if (size < dataSize) return 1;
        delete[] data;
        data = new uint8_t[size];
        dataSize = size;
        return 1;
    }
    uint8_t Destroy() {
        if (!data) return 0;
        delete[] data;
        data = nullptr;
        dataSize = 0;
        return 1;
    }
    uint32_t GetId() const {
        if (!data) return 0xffffffffu;
        uint32_t v;
        std::memcpy(&v, data, 4);
        return v;
    }
};

struct DPlayPlayer {  // CDPlayPlayer (0x104)
    char name[0x100] = {};
    uint32_t dpid = 0;
    DPlayPlayer(const char* playerName, uint32_t id);
    virtual ~DPlayPlayer() = default;
};
struct DPlayGroup : DPlayPlayer {
    using DPlayPlayer::DPlayPlayer;
};

struct DPlayAddressElement {  // CDPlayAddressElement
    GUID guid{};
    char* data = nullptr;
    uint32_t dataSize = 0;
    DPlayAddressElement(const GUID* g, const void* d, uint32_t size);
    ~DPlayAddressElement() { delete[] data; }
};

// CDPlay (0x58).
class DPlay {
public:
    explicit DPlay(ComHost& com);
    virtual ~DPlay();
    virtual uint8_t Init();
    virtual uint8_t InitConnection(DPlayConnection* connection);
    virtual uint8_t HostSession(char* sessionName, uint32_t flags, uint32_t maxPlayers, char* password);
    virtual uint8_t JoinSession(GUID* sessionGuid, char* password);
    virtual uint8_t StartSession(uint32_t groupId);
    virtual uint8_t CloseSession();
    virtual uint32_t CreatePlayer(char* name, void* data, uint32_t size, void* event);
    virtual uint8_t DestroyPlayer(uint32_t playerId);
    virtual uint32_t CreateGroup(char* name, void* data, uint32_t size, uint8_t stagingArea);
    virtual uint8_t DestroyGroup(uint32_t groupId);
    virtual uint8_t DeleteGroupFromGroup(uint32_t parentId, uint32_t groupId);
    virtual uint8_t SetGroupName(uint32_t groupId, char* shortName, char* longName, uint32_t flags);
    virtual uint8_t SetGroupData(uint32_t groupId, void* data, uint32_t size, uint32_t flags);
    virtual uint8_t SetPlayerName(uint32_t playerId, char* shortName, char* longName, uint32_t flags);
    virtual uint8_t SetPlayerData(uint32_t playerId, void* data, uint32_t size, uint32_t flags);
    virtual void* GetGroupData(uint32_t groupId, uint32_t* size, uint32_t flags);
    virtual uint8_t GetGroupName(uint32_t groupId, char* shortName, int maxShort, char* longName, int maxLong);
    virtual void* GetPlayerData(uint32_t playerId, uint32_t* size, uint32_t flags);
    virtual uint8_t GetPlayerName(uint32_t playerId, char* shortName, int maxShort, char* longName, int maxLong);
    virtual uint32_t CreateGroupInGroup(uint32_t parentId, char* name, void* data, uint32_t size, uint8_t stagingArea);
    virtual uint8_t AddPlayerToGroup(uint32_t groupId, uint32_t playerId);
    virtual uint8_t DeletePlayerFromGroup(uint32_t groupId, uint32_t playerId);
    virtual uint8_t UpdateSessionDesc(DpSessionDesc2* desc);
    virtual DpSessionDesc2* GetCurrSession();  // owned by the caller (operator delete)
    virtual uint8_t EnumConnections(AutoArray<DPlayConnection>* connections);
    virtual uint8_t EnumSessions(AutoArray<DPlaySession>* sessions, uint32_t timeout, uint32_t flags);
    virtual uint8_t EnumGroups(AutoArray<DPlayGroup>* groups, GUID* instance, uint32_t flags);
    virtual uint8_t EnumPlayers(AutoArray<DPlayPlayer>* players, GUID* instance, uint32_t flags);
    virtual uint8_t EnumGroupPlayers(AutoArray<DPlayPlayer>* players, uint32_t groupId, GUID* instance, uint32_t flags);
    // CDPlay::setGuid GOG 0x496c70 / getGuid GOG 0x496ca0.
    virtual void SetGuid(GUID guid) { guid_ = guid; }
    virtual GUID* GetGuid() { return &guid_; }
    virtual uint8_t Send(void* data, uint32_t size, uint32_t fromId, uint32_t toId, uint8_t guaranteed);
    virtual uint8_t SendChat(char* message, uint32_t fromId, uint32_t toId);
    virtual uint8_t Receive(uint32_t* fromId, uint32_t* toId, DPlayMsg* msg, uint32_t flags);
    virtual void GetErrorDesc(int32_t error, char* description);
    // CDPlay::isHost GOG 0x496cb0.
    virtual bool IsHost() { return isHost_ != 0; }
    virtual uint8_t FlushReceiveQueue();
    virtual uint8_t* GetPlayerAddress(uint32_t playerId, uint32_t* size);
    virtual uint8_t GetCaps(DpCaps* caps, uint8_t guaranteed);
    virtual uint8_t GetSendQueueSize(uint32_t fromId, uint32_t toId, uint32_t* numMsgs, uint32_t* numBytes);
    virtual uint8_t GetReceiveQueueSize(uint32_t fromId, uint32_t toId, uint32_t* numMsgs, uint32_t* numBytes);
    int32_t LastError() const { return res_; }

    // The system messages (CDPlayHeroes overrides some).
    // CDPlay::receiveMsg GOG 0x496cc0.
    virtual uint8_t ReceiveMsg(uint32_t from, uint32_t to, DPlayMsg* msg) { return (void)from, (void)to, (void)msg, 1; }
    virtual uint8_t ReceiveSystemMsg(uint32_t toId, DPlayMsg* msg);
    // CDPlay::sysMsgAddGroupToGroup GOG 0x496cd0 (and the other empty handlers, folded into it).
    virtual uint8_t SysMsgOther(uint32_t type, const uint8_t* msg, uint32_t toId) { return (void)type, (void)msg, (void)toId, 1; }
    virtual uint8_t SysMsgSessionLost(const uint8_t* msg, uint32_t toId) { return (void)msg, (void)toId, 1; }
    virtual uint8_t SysMsgHost(const uint8_t* msg, uint32_t toId);
    virtual uint8_t SysMsgCreatePlayerOrGroup(const uint8_t* msg, uint32_t toId);
    virtual uint8_t SysMsgDestroyPlayerOrGroup(const uint8_t* msg, uint32_t toId) { return (void)msg, (void)toId, 1; }

    // The enumeration callbacks' targets.
    virtual uint8_t AddGroupEnum(uint32_t groupId, const DpName* name, uint32_t flags);
    virtual uint8_t AddPlayerEnum(uint32_t playerId, const DpName* name, uint32_t flags);
    virtual uint8_t AddSessionEnum(const DpSessionDesc2* desc, uint32_t flags);
    virtual uint8_t AddConnectionEnum(const GUID* sp, void* connection, uint32_t size, const DpName* name,
                                      uint32_t flags);

    IDirectPlay4A* Dp() const { return dp_; }
    void SetDp(IDirectPlay4A* dp) { dp_ = dp; }

    uint8_t caps_[0x28] = {};    // +0x04
    IDirectPlay4A* dp_ = nullptr;  // +0x2c
    GUID guid_{};                // +0x30
    int32_t res_ = 0;            // +0x40
    AutoArray<DPlaySession>* sessionArray_ = nullptr;        // +0x44
    AutoArray<DPlayConnection>* connectionArray_ = nullptr;  // +0x48
    AutoArray<DPlayGroup>* groupArray_ = nullptr;            // +0x4c
    AutoArray<DPlayPlayer>* playerArray_ = nullptr;          // +0x50
    uint8_t connected_ = 0, inSession_ = 0, isHost_ = 0;     // +0x54..+0x56

protected:
    ComHost& com_;
};

// CDPlayLobby (0x60).
class DPlayLobby : public DPlay {
public:
    explicit DPlayLobby(ComHost& com);
    ~DPlayLobby() override;
    uint8_t Init() override;
    virtual uint8_t RegisterApp(char* appName, char* fileName, char* commandLine, GUID appGuid, char* executable);
    DPlayConnection* CreateTcpipConnection(char* ipAddress, char* name, DPlayConnection* append);
    DPlayConnection* CreateIpxConnection(char* name, DPlayConnection* append);
    DPlayConnection* CreateModemConnection(char* name, char* phoneNumber, char* modemString);
    DPlayConnection* CreateSerialConnection(char* name, void* comPortInfo);
    DpLConnection* GetConnectionSettings(uint32_t appId, uint32_t* size);
    uint8_t SetConnectionSettings(uint32_t appId, DpLConnection* connection);
    uint8_t Connect();
    bool TestLobbied();
    virtual uint8_t EnumLobbyConnections(AutoArray<DPlayConnection>* connections);
    virtual uint8_t SetGroupConnectionSettings(uint32_t groupId, DpLConnection* connection);
    virtual DpLConnection* GetGroupConnectionSettings(uint32_t groupId);
    virtual uint8_t EnumGroupsInGroup(AutoArray<DPlayGroup>* groups, uint32_t parentId, uint32_t flags);
    virtual uint8_t EnumGroupPlayersLocal(AutoArray<DPlayPlayer>* players, uint32_t groupId, uint32_t flags);
    virtual uint8_t EnumGroupPlayersRemote(AutoArray<DPlayPlayer>* players, uint32_t groupId, GUID* instance,
                                           uint32_t flags);
    virtual uint8_t EnumAddress(void* connection, uint32_t size, AutoArray<DPlayAddressElement>* addresses);
    virtual uint8_t GetIpAddress(uint32_t playerId, char* ipAddress);
    virtual uint8_t AddAddressEnum(const GUID* type, uint32_t size, const void* data);

    IDirectPlayLobby3A* lobby_ = nullptr;                    // +0x58
    AutoArray<DPlayAddressElement>* addressArray_ = nullptr;  // +0x5c
};

// The enumeration callbacks DirectPlay calls (context: the wrapper).
int __stdcall EnumAddressCallback(const GUID* type, uint32_t size, const void* data, void* context);
int __stdcall EnumSessionCallback(const DpSessionDesc2* desc, uint32_t* timeout, uint32_t flags, void* context);
int __stdcall EnumConnectionsCallback(const GUID* sp, void* connection, uint32_t size, const DpName* name,
                                      uint32_t flags, void* context);
int __stdcall EnumGroupsCallback(uint32_t dpid, uint32_t type, const DpName* name, uint32_t flags, void* context);
int __stdcall EnumPlayersCallback(uint32_t dpid, uint32_t type, const DpName* name, uint32_t flags, void* context);

}  // namespace h3::net
