// The DirectPlay wrapper (dplay.h). homm3-decomp dxplay.cpp; GOG addresses.
#include "h3/net/dplay.h"

#include <new>

namespace h3::net {

// The exe's GUID constants (GOG 0x643d58..0x643e28).
const GUID kGuidNull = {0x00000000, 0x0000, 0x0000, {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00}};
const GUID kDpaidComPort = {0xf2f0ce00, 0xe0af, 0x11cf, {0x9c, 0x4e, 0x00, 0xa0, 0xc9, 0x05, 0x42, 0x5e}};
const GUID kDpaidINet = {0xc4a54da0, 0xe0af, 0x11cf, {0x9c, 0x4e, 0x00, 0xa0, 0xc9, 0x05, 0x42, 0x5e}};
const GUID kDpaidModem = {0xf6dcc200, 0xa2fe, 0x11d0, {0x9c, 0x4f, 0x00, 0xa0, 0xc9, 0x05, 0x42, 0x5e}};
const GUID kDpaidPhone = {0x78ec89a0, 0xe0af, 0x11cf, {0x9c, 0x4e, 0x00, 0xa0, 0xc9, 0x05, 0x42, 0x5e}};
const GUID kDpaidServiceProvider = {0x07d916c0, 0xe0af, 0x11cf, {0x9c, 0x4e, 0x00, 0xa0, 0xc9, 0x05, 0x42, 0x5e}};
const GUID kClsidDirectPlayLobby = {0x2fe8f810, 0xb2a5, 0x11d0, {0xa7, 0x87, 0x00, 0x00, 0xf8, 0x03, 0xab, 0xfc}};
const GUID kIidIDirectPlayLobby3A = {0x2db72491, 0x652c, 0x11d1, {0xa7, 0xa8, 0x00, 0x00, 0xf8, 0x03, 0xab, 0xfc}};
const GUID kDpspGuidModem = {0x44eaa760, 0xcb68, 0x11cf, {0x9c, 0x4e, 0x00, 0xa0, 0xc9, 0x05, 0x42, 0x5e}};
const GUID kDpspGuidSerial = {0x0f1d6860, 0x88d9, 0x11cf, {0x9c, 0x4e, 0x00, 0xa0, 0xc9, 0x05, 0x42, 0x5e}};
const GUID kDpspGuidTcpip = {0x36e95ee0, 0x8577, 0x11cf, {0x96, 0x0c, 0x00, 0x80, 0xc7, 0x53, 0x4e, 0x82}};
const GUID kDpspGuidIpx = {0x685bc400, 0x9d2c, 0x11cf, {0xa9, 0xcd, 0x00, 0xaa, 0x00, 0x68, 0x86, 0xe3}};
const GUID kClsidDirectPlay = {0xd1eb6d20, 0x8923, 0x11d0, {0x9d, 0x97, 0x00, 0xa0, 0xc9, 0x0a, 0x43, 0xcb}};
const GUID kIidIDirectPlay4A = {0x0ab1c531, 0x4745, 0x11d1, {0xa7, 0xa1, 0x00, 0x00, 0xf8, 0x03, 0xab, 0xfc}};

DPlaySession::DPlaySession(const DpSessionDesc2* s) {
    if (!s) return;
    flags = s->flags;
    guidInstance = s->guidInstance;
    guidApp = s->guidApplication;
    maxPlayers = s->maxPlayers;
    playerCount = s->currentPlayers;
    user1 = s->user1, user2 = s->user2, user3 = s->user3, user4 = s->user4;
    std::strcpy(sessionName, s->sessionName);
    if (s->password)
        std::strcpy(password, s->password);
    else
        password[0] = 0;
}

DPlayConnection::DPlayConnection(const GUID* guid, uint32_t connSize, const void* conn, const char* connName) {
    guidSp = *guid;
    size = connSize;
    connection = new uint8_t[connSize];
    std::memcpy(connection, conn, size);
    std::strcpy(name, connName);
}

DPlayPlayer::DPlayPlayer(const char* playerName, uint32_t id) {
    std::strcpy(name, playerName);
    dpid = id;
}

DPlayAddressElement::DPlayAddressElement(const GUID* g, const void* d, uint32_t size) {
    guid = *g;
    dataSize = size;
    data = new char[size];
    std::memcpy(data, d, dataSize);
}

namespace {
bool g_coInitialized = false;  // 0x6969d8
uint8_t Ok(HResult r) { return r >= 0 ? 1 : 0; }
}  // namespace

// CDPlay::CDPlay (inlined into its derived constructors): no connection, COM initialized once per process.
DPlay::DPlay(ComHost& com) : com_(com) {
    if (!g_coInitialized) {
        com_.CoInitialize();
        g_coInitialized = true;
    }
}

// CDPlay::~CDPlay GOG 0x496d10.
DPlay::~DPlay() {
    if (dp_) dp_->Release();
}

// CDPlay::init GOG 0x496d30: a new IDirectPlay4A (the old one released).
uint8_t DPlay::Init() {
    if (dp_) {
        dp_->Release();
        dp_ = nullptr;
    }
    void* p = nullptr;
    res_ = com_.CoCreateInstance(kClsidDirectPlay, kIidIDirectPlay4A, &p);
    dp_ = static_cast<IDirectPlay4A*>(p);
    return Ok(res_);
}

// CDPlay::initConnection GOG 0x496d70.
uint8_t DPlay::InitConnection(DPlayConnection* connection) {
    if (!dp_) return 0;
    res_ = dp_->InitializeConnection(connection->connection, 0);
    return Ok(res_);
}

// CDPlay::hostSession GOG 0x496db0: Open(create) with the name, flags, size, password and the application GUID.
uint8_t DPlay::HostSession(char* sessionName, uint32_t flags, uint32_t maxPlayers, char* password) {
    if (!dp_) return 0;
    DpSessionDesc2 desc;
    std::memset(&desc, 0, sizeof desc);
    desc.size = sizeof desc;
    desc.flags = flags;
    desc.maxPlayers = maxPlayers;
    desc.sessionName = sessionName;
    if (password) desc.password = password;
    if (std::memcmp(&guid_, &kGuidNull, sizeof(GUID)) != 0) desc.guidApplication = guid_;
    res_ = dp_->Open(&desc, 2);
    if (res_ < 0) return 0;
    isHost_ = 1;
    GetCaps(reinterpret_cast<DpCaps*>(caps_), 1);
    return 1;
}

// CDPlay::joinSession GOG 0x496e60: Open(join).
uint8_t DPlay::JoinSession(GUID* sessionGuid, char* password) {
    if (!dp_) return 0;
    DpSessionDesc2 desc;
    std::memset(&desc, 0, sizeof desc);
    desc.size = sizeof desc;
    desc.password = password;
    if (sessionGuid) desc.guidInstance = *sessionGuid;
    if (std::memcmp(&guid_, &kGuidNull, sizeof(GUID)) != 0) desc.guidApplication = guid_;
    res_ = dp_->Open(&desc, 1);
    if (res_ < 0) return 0;
    isHost_ = 0;
    GetCaps(reinterpret_cast<DpCaps*>(caps_), 1);
    return 1;
}

// CDPlay::getCurrSession GOG 0x496f20: the size asked, then the description into a new block.
DpSessionDesc2* DPlay::GetCurrSession() {
    if (!dp_) return nullptr;
    uint32_t size = 0;
    res_ = dp_->GetSessionDesc(nullptr, &size);
    if (res_ != kDpErrBufferTooSmall || size == 0) return nullptr;
    auto* buf = static_cast<DpSessionDesc2*>(::operator new(size));
    res_ = dp_->GetSessionDesc(buf, &size);
    if (res_ < 0) {
        ::operator delete(buf);
        buf = nullptr;
    }
    return buf;
}

// CDPlay::updateSessionDesc GOG 0x496f90 (no null check).
uint8_t DPlay::UpdateSessionDesc(DpSessionDesc2* desc) {
    res_ = dp_->SetSessionDesc(desc, 0);
    return Ok(res_);
}

// CDPlay::createPlayer GOG 0x496fc0: the host's player is the server player (0x100); 0 on failure.
uint32_t DPlay::CreatePlayer(char* name, void* data, uint32_t size, void* event) {
    if (!dp_) return 0;
    uint32_t flags = 0;
    DpName dpName;
    uint32_t id = 0;
    dpName.size = sizeof(DpName);
    dpName.shortName = name;
    if (isHost_) flags = 0x100;
    res_ = dp_->CreatePlayer(&id, &dpName, event, data, size, flags);
    return res_ >= 0 ? id : 0;
}

// CDPlay::destroyPlayer GOG 0x497040.
uint8_t DPlay::DestroyPlayer(uint32_t playerId) {
    if (!dp_) return 0;
    res_ = dp_->DestroyPlayer(playerId);
    return Ok(res_);
}

// CDPlay::createGroup GOG 0x497070: a staging area is 0x800.
uint32_t DPlay::CreateGroup(char* name, void* data, uint32_t size, uint8_t stagingArea) {
    if (!dp_) return 0;
    DpName dpName;
    dpName.size = sizeof(DpName);
    dpName.flags = 0;
    dpName.shortName = name;
    dpName.longName = name;
    const uint32_t flags = stagingArea ? 0x800 : 0;
    uint32_t id = 0;
    res_ = dp_->CreateGroup(&id, &dpName, data, size, flags);
    return res_ >= 0 ? id : 0;
}

// CDPlay::createGroupInGroup GOG 0x4970e0 (no null check).
uint32_t DPlay::CreateGroupInGroup(uint32_t parentId, char* name, void* data, uint32_t size, uint8_t stagingArea) {
    DpName dpName;
    dpName.size = sizeof(DpName);
    dpName.flags = 0;
    dpName.shortName = name;
    dpName.longName = name;
    const uint32_t flags = stagingArea ? 0x800 : 0;
    uint32_t id = 0;
    res_ = dp_->CreateGroupInGroup(parentId, &id, &dpName, data, size, flags);
    return res_ >= 0 ? id : 0;
}

// CDPlay::destroyGroup GOG 0x497150.
uint8_t DPlay::DestroyGroup(uint32_t groupId) {
    if (!dp_) return 0;
    res_ = dp_->DestroyGroup(groupId);
    return Ok(res_);
}

// CDPlay::deleteGroupFromGroup GOG 0x497180.
uint8_t DPlay::DeleteGroupFromGroup(uint32_t parentId, uint32_t groupId) {
    res_ = dp_->DeleteGroupFromGroup(parentId, groupId);
    return Ok(res_);
}

// CDPlay::enumConnections GOG 0x4971b0: the array emptied and filled by enumConnectionsCallback (all connections).
uint8_t DPlay::EnumConnections(AutoArray<DPlayConnection>* connections) {
    if (!dp_) return 0;
    connectionArray_ = connections;
    connections->Destroy(1);
    res_ = dp_->EnumConnections(nullptr, EnumConnectionsCallback, this, 1);
    return Ok(res_);
}

// CDPlay::startSession GOG 0x497250.
uint8_t DPlay::StartSession(uint32_t groupId) {
    if (!dp_) return 0;
    res_ = dp_->StartSession(0, groupId);
    return Ok(res_);
}

// CDPlay::closeSession GOG 0x497290.
uint8_t DPlay::CloseSession() {
    if (!dp_) return 0;
    res_ = dp_->Close();
    return Ok(res_);
}

// CDPlay::enumGroups GOG 0x4972c0.
uint8_t DPlay::EnumGroups(AutoArray<DPlayGroup>* groups, GUID* instance, uint32_t flags) {
    groupArray_ = groups;
    groups->Destroy(1);
    res_ = dp_->EnumGroups(instance, EnumGroupsCallback, this, flags);
    return Ok(res_);
}

// CDPlay::enumPlayers GOG 0x497340.
uint8_t DPlay::EnumPlayers(AutoArray<DPlayPlayer>* players, GUID* instance, uint32_t flags) {
    playerArray_ = players;
    players->Destroy(1);
    res_ = dp_->EnumPlayers(instance, EnumPlayersCallback, this, flags);
    return Ok(res_);
}

// CDPlay::enumGroupPlayers GOG 0x4973c0.
uint8_t DPlay::EnumGroupPlayers(AutoArray<DPlayPlayer>* players, uint32_t groupId, GUID* instance, uint32_t flags) {
    playerArray_ = players;
    players->Destroy(1);
    res_ = dp_->EnumGroupPlayers(groupId, instance, EnumPlayersCallback, this, flags);
    return Ok(res_);
}

// CDPlay::enumSessions GOG 0x497440: the sessions of the application GUID.
uint8_t DPlay::EnumSessions(AutoArray<DPlaySession>* sessions, uint32_t timeout, uint32_t flags) {
    if (!dp_) return 0;
    sessionArray_ = sessions;
    sessionArray_->Destroy(1);
    DpSessionDesc2 desc;
    std::memset(&desc, 0, sizeof desc);
    desc.size = sizeof desc;
    desc.guidApplication = guid_;
    res_ = dp_->EnumSessions(&desc, timeout, EnumSessionCallback, this, flags);
    return Ok(res_);
}

// CDPlay::sendChat GOG 0x497500.
uint8_t DPlay::SendChat(char* message, uint32_t fromId, uint32_t toId) {
    if (!dp_) return 0;
    DpChat chat;
    chat.size = sizeof(DpChat);
    chat.flags = 0;
    chat.message = message;
    res_ = dp_->SendChatMessage(fromId, toId, 0, &chat);
    return Ok(res_);
}

// CDPlay::send GOG 0x497560: guaranteed is DPSEND_GUARANTEED (1).
uint8_t DPlay::Send(void* data, uint32_t size, uint32_t fromId, uint32_t toId, uint8_t guaranteed) {
    if (!dp_) return 0;
    res_ = dp_->Send(fromId, toId, guaranteed ? 1 : 0, data, size);
    return Ok(res_);
}

// CDPlay::receive GOG 0x4975b0: the buffer grown while too small; a message from 0 is a system message.
uint8_t DPlay::Receive(uint32_t* fromId, uint32_t* toId, DPlayMsg* msg, uint32_t flags) {
    if (!dp_) return 0;
    uint32_t size = msg->dataSize;
    res_ = dp_->Receive(fromId, toId, flags, msg->data, &size);
    for (;;) {
        if (res_ == kDpErrNoMessages) return 0;
        if (res_ != kDpErrBufferTooSmall) break;
        msg->AllocSize(size);
        res_ = dp_->Receive(fromId, toId, flags, msg->data, &size);
    }
    if (res_ < 0) return 0;
    if (!*fromId) return ReceiveSystemMsg(*toId, msg);
    return ReceiveMsg(*fromId, *toId, msg);
}

// CDPlay::flushReceiveQueue GOG 0x4976b0: every message received and dropped.
uint8_t DPlay::FlushReceiveQueue() {
    DPlayMsg msg;
    uint32_t from = 0, to = 0, size = 0;
    for (;;) {
        res_ = dp_->Receive(&from, &to, 1, msg.data, &size);
        if (res_ == kDpErrNoMessages) return 1;
        if (res_ == kDpErrBufferTooSmall) msg.AllocSize(size);
        if (res_ != kDpErrBufferTooSmall && res_ != 0) break;
    }
    return res_ < 0 ? 0 : 1;
}

// CDPlay::addSessionEnum GOG 0x4977c0: not the time-out call (flag 1): the session added.
uint8_t DPlay::AddSessionEnum(const DpSessionDesc2* desc, uint32_t flags) {
    if (flags & 1) return 0;
    sessionArray_->Add(new DPlaySession(desc));
    return 1;
}

// CDPlay::receiveSystemMsg GOG 0x497910: by the message's type.
uint8_t DPlay::ReceiveSystemMsg(uint32_t toId, DPlayMsg* msg) {
    const uint8_t* m = msg->data;
    switch (msg->GetId()) {
    case kDpSysAddGroupToGroup:
    case kDpSysChat:
    case kDpSysDeleteGroupFromGroup:
    case kDpSysSecureMessage:
    case kDpSysSetSessionDesc:
    case kDpSysStartSession:
    case kDpSysAddPlayerToGroup:
    case kDpSysDeletePlayerFromGroup:
    case kDpSysSetPlayerOrGroupData:
    case kDpSysSetPlayerOrGroupName: return SysMsgOther(msg->GetId(), m, toId);
    case kDpSysCreatePlayerOrGroup: return SysMsgCreatePlayerOrGroup(m, toId);
    case kDpSysDestroyPlayerOrGroup: return SysMsgDestroyPlayerOrGroup(m, toId);
    case kDpSysSessionLost: return SysMsgSessionLost(m, toId);
    case kDpSysHost: return SysMsgHost(m, toId);
    default: return 1;
    }
}

// CDPlay::addGroupEnum GOG 0x497a90.
uint8_t DPlay::AddGroupEnum(uint32_t groupId, const DpName* name, uint32_t) {
    groupArray_->Add(new DPlayGroup(name->shortName, groupId));
    return 1;
}

// CDPlay::addPlayerEnum GOG 0x497b00.
uint8_t DPlay::AddPlayerEnum(uint32_t playerId, const DpName* name, uint32_t) {
    playerArray_->Add(new DPlayPlayer(name->shortName, playerId));
    return 1;
}

// CDPlay::addConnectionEnum GOG 0x497b70.
uint8_t DPlay::AddConnectionEnum(const GUID* sp, void* connection, uint32_t size, const DpName* name, uint32_t) {
    connectionArray_->Add(new DPlayConnection(sp, size, connection, name->shortName));
    return 1;
}

// CDPlay::getErrorDesc GOG 0x497c50: the DPERR_ code's text ("Unknown error?" else).
void DPlay::GetErrorDesc(int32_t error, char* description) {
    static const struct {
        uint32_t code;
        const char* text;
    } kTexts[] = {
#include "h3/net/dplay_errors.inc"
    };
    const char* text = "Unknown error?";
    for (const auto& t : kTexts)
        if (uint32_t(error) == t.code) {
            text = t.text;
            break;
        }
    std::strcpy(description, text);
}

// CDPlay::sysMsgHost GOG 0x4981d0: this machine is the host now.
uint8_t DPlay::SysMsgHost(const uint8_t*, uint32_t) {
    isHost_ = 1;
    return 1;
}

// CDPlay::sysMsgCreatePlayerOrGroup GOG 0x4981e0.
uint8_t DPlay::SysMsgCreatePlayerOrGroup(const uint8_t*, uint32_t) { return 1; }

// CDPlay::addPlayerToGroup GOG 0x4981f0.
uint8_t DPlay::AddPlayerToGroup(uint32_t groupId, uint32_t playerId) {
    res_ = dp_->AddPlayerToGroup(groupId, playerId);
    return Ok(res_);
}

// CDPlay::deletePlayerFromGroup GOG 0x498220.
uint8_t DPlay::DeletePlayerFromGroup(uint32_t groupId, uint32_t playerId) {
    res_ = dp_->DeletePlayerFromGroup(groupId, playerId);
    return Ok(res_);
}

// CDPlay::setPlayerName GOG 0x498250 (no long name: the short one).
uint8_t DPlay::SetPlayerName(uint32_t playerId, char* shortName, char* longName, uint32_t flags) {
    DpName n;
    n.size = sizeof(DpName);
    n.flags = 0;
    n.shortName = shortName;
    n.longName = longName ? longName : shortName;
    res_ = dp_->SetPlayerName(playerId, &n, flags);
    return Ok(res_);
}

namespace {
// getPlayerName / getGroupName: the size, then the DPNAME into a buffer one byte larger, its names copied (strncpy).
template <class Get>
uint8_t ReadName(int32_t& res, Get get, char* shortName, int maxShort, char* longName, int maxLong) {
    DPlayMsg name;
    uint32_t size = 0;
    res = get(nullptr, &size);
    if (res != kDpErrBufferTooSmall) return 0;
    name.AllocSize(size + 1);
    auto* dpName = reinterpret_cast<DpName*>(name.data);
    res = get(dpName, &size);
    if (res < 0) return 0;
    if (shortName) {
        if (dpName->shortName)
            std::strncpy(shortName, dpName->shortName, size_t(maxShort));
        else
            shortName[0] = 0;
    }
    if (longName) {
        if (dpName->longName)
            std::strncpy(longName, dpName->longName, size_t(maxLong));
        else
            longName[0] = 0;
    }
    return 1;
}
}  // namespace

// CDPlay::getPlayerName GOG 0x4982a0.
uint8_t DPlay::GetPlayerName(uint32_t playerId, char* shortName, int maxShort, char* longName, int maxLong) {
    return ReadName(res_, [&](void* d, uint32_t* s) { return dp_->GetPlayerName(playerId, d, s); }, shortName,
                    maxShort, longName, maxLong);
}

// CDPlay::setGroupData GOG 0x4983c0.
uint8_t DPlay::SetGroupData(uint32_t groupId, void* data, uint32_t size, uint32_t flags) {
    res_ = dp_->SetGroupData(groupId, data, size, flags);
    return Ok(res_);
}

namespace {
// getGroupData / getPlayerData: the size (from *size), a buffer when too small; the size back.
template <class Get>
void* ReadData(int32_t& res, Get get, uint32_t* pSize) {
    void* buf = nullptr;
    uint32_t size = pSize ? *pSize : 0;
    res = get(nullptr, &size);
    if (res < 0) {
        if (res != kDpErrBufferTooSmall) return nullptr;
        res = 0;
        if (size == 0) return nullptr;
        buf = ::operator new(size);
        res = get(buf, &size);
        if (res < 0) {
            ::operator delete(buf);
            return nullptr;
        }
    }
    if (pSize) *pSize = size;
    return buf;
}
}  // namespace

// CDPlay::getGroupData GOG 0x4983f0.
void* DPlay::GetGroupData(uint32_t groupId, uint32_t* size, uint32_t flags) {
    return ReadData(res_, [&](void* d, uint32_t* s) { return dp_->GetGroupData(groupId, d, s, flags); }, size);
}

// CDPlay::setGroupName GOG 0x4984b0.
uint8_t DPlay::SetGroupName(uint32_t groupId, char* shortName, char* longName, uint32_t flags) {
    DpName n;
    n.size = sizeof(DpName);
    n.flags = 0;
    n.shortName = shortName;
    n.longName = longName ? longName : shortName;
    res_ = dp_->SetGroupName(groupId, &n, flags);
    return Ok(res_);
}

// CDPlay::getGroupName GOG 0x498500.
uint8_t DPlay::GetGroupName(uint32_t groupId, char* shortName, int maxShort, char* longName, int maxLong) {
    return ReadName(res_, [&](void* d, uint32_t* s) { return dp_->GetGroupName(groupId, d, s); }, shortName,
                    maxShort, longName, maxLong);
}

// CDPlay::setPlayerData GOG 0x498620.
uint8_t DPlay::SetPlayerData(uint32_t playerId, void* data, uint32_t size, uint32_t flags) {
    res_ = dp_->SetPlayerData(playerId, data, size, flags);
    return Ok(res_);
}

// CDPlay::getPlayerData GOG 0x498650.
void* DPlay::GetPlayerData(uint32_t playerId, uint32_t* size, uint32_t flags) {
    return ReadData(res_, [&](void* d, uint32_t* s) { return dp_->GetPlayerData(playerId, d, s, flags); }, size);
}

// CDPlay::getPlayerAddress GOG 0x498710.
uint8_t* DPlay::GetPlayerAddress(uint32_t playerId, uint32_t* sizeOut) {
    uint32_t size = 0;
    if (!dp_) return nullptr;
    res_ = dp_->GetPlayerAddress(playerId, nullptr, &size);
    if (size == 0) return nullptr;
    if (sizeOut) *sizeOut = size;
    auto* buf = static_cast<uint8_t*>(::operator new(size));
    res_ = dp_->GetPlayerAddress(playerId, buf, &size);
    if (res_ < 0) {
        ::operator delete(buf);
        return nullptr;
    }
    return buf;
}

// CDPlay::getCaps GOG 0x4987a0.
uint8_t DPlay::GetCaps(DpCaps* caps, uint8_t guaranteed) {
    std::memset(caps, 0, sizeof(DpCaps));
    caps->size = sizeof(DpCaps);
    res_ = dp_->GetCaps(caps, guaranteed ? 1 : 0);
    return Ok(res_);
}

// CDPlay::getSendQueueSize GOG 0x4987f0 / getReceiveQueueSize GOG 0x498830.
uint8_t DPlay::GetSendQueueSize(uint32_t fromId, uint32_t toId, uint32_t* numMsgs, uint32_t* numBytes) {
    res_ = dp_->GetMessageQueue(fromId, toId, 1, numMsgs, numBytes);
    return Ok(res_);
}
uint8_t DPlay::GetReceiveQueueSize(uint32_t fromId, uint32_t toId, uint32_t* numMsgs, uint32_t* numBytes) {
    res_ = dp_->GetMessageQueue(fromId, toId, 2, numMsgs, numBytes);
    return Ok(res_);
}

// CDPlayLobby::CDPlayLobby GOG 0x498870 (the base's constructor inlined).
DPlayLobby::DPlayLobby(ComHost& com) : DPlay(com) {}

// CDPlayLobby::~CDPlayLobby GOG 0x498930.
DPlayLobby::~DPlayLobby() {
    if (lobby_) lobby_->Release();
}

// CDPlayLobby::registerApp GOG 0x4989a0: the application registered with the current directory as its path.
uint8_t DPlayLobby::RegisterApp(char* appName, char* fileName, char* commandLine, GUID appGuid, char* executable) {
    if (!lobby_) return 0;
    char curDir[0x105];
    DpApplicationDesc desc;
    desc.size = sizeof desc;
    desc.flags = 0;
    desc.applicationName = appName;
    desc.description = nullptr;
    desc.descriptionW = nullptr;
    if (!com_.GetCurrentDirectory(curDir, 0x105)) return 0;
    desc.path = curDir;
    desc.currentDirectory = curDir;
    desc.filename = fileName;
    desc.guidApplication = appGuid;
    desc.commandLine = commandLine;
    desc.executable = executable;
    res_ = lobby_->RegisterApplication(0, &desc);
    return Ok(res_);
}

// CDPlayLobby::init GOG 0x498a60: the IDirectPlay4A, then a new IDirectPlayLobby3A.
uint8_t DPlayLobby::Init() {
    if (!DPlay::Init()) return 0;
    if (lobby_) {
        lobby_->Release();
        lobby_ = nullptr;
    }
    void* p = nullptr;
    res_ = com_.CoCreateInstance(kClsidDirectPlayLobby, kIidIDirectPlayLobby3A, &p);
    lobby_ = static_cast<IDirectPlayLobby3A*>(p);
    return Ok(res_);
}

// CDPlayLobby::getConnectionSettings GOG 0x498ae0.
DpLConnection* DPlayLobby::GetConnectionSettings(uint32_t appId, uint32_t* sizeOut) {
    uint32_t size = 0;
    if (!lobby_) return nullptr;
    res_ = lobby_->GetConnectionSettings(appId, nullptr, &size);
    if (sizeOut) *sizeOut = size;
    if (size == 0) return nullptr;
    auto* buf = static_cast<DpLConnection*>(::operator new(size));
    res_ = lobby_->GetConnectionSettings(appId, buf, &size);
    if (res_ < 0) {
        ::operator delete(buf);
        return nullptr;
    }
    return buf;
}

// CDPlayLobby::testLobbied GOG 0x498b70: launched by a lobby (the settings exist); the block is never freed.
bool DPlayLobby::TestLobbied() {
    uint32_t size = 0;
    res_ = lobby_->GetConnectionSettings(0, nullptr, &size);
    if (res_ != kDpErrBufferTooSmall) return false;
    void* buf = com_.GlobalAllocLock(size);
    if (!buf) return false;
    res_ = lobby_->GetConnectionSettings(0, buf, &size);
    return res_ >= 0;
}

// CDPlayLobby::setConnectionSettings GOG 0x498be0.
uint8_t DPlayLobby::SetConnectionSettings(uint32_t appId, DpLConnection* connection) {
    if (!lobby_) return 0;
    res_ = lobby_->SetConnectionSettings(0, appId, connection);
    return Ok(res_);
}

// CDPlayLobby::setGroupConnectionSettings GOG 0x498c20.
uint8_t DPlayLobby::SetGroupConnectionSettings(uint32_t groupId, DpLConnection* connection) {
    res_ = dp_->SetGroupConnectionSettings(0, groupId, connection);
    return Ok(res_);
}

// CDPlayLobby::getGroupConnectionSettings GOG 0x498c50.
DpLConnection* DPlayLobby::GetGroupConnectionSettings(uint32_t groupId) {
    uint32_t size = 0;
    res_ = dp_->GetGroupConnectionSettings(0, groupId, nullptr, &size);
    if (size == 0) return nullptr;
    auto* buf = static_cast<DpLConnection*>(::operator new(size));
    res_ = dp_->GetGroupConnectionSettings(0, groupId, buf, &size);
    if (res_ < 0) {
        ::operator delete(buf);
        return nullptr;
    }
    return buf;
}

// CDPlayLobby::connect GOG 0x498cd0: the host when the lobby asked to create the session; IDirectPlay4A from
// ConnectEx. A missing settings block is read through null, as the original's.
uint8_t DPlayLobby::Connect() {
    DpLConnection* conn = GetConnectionSettings(0, nullptr);
    isHost_ = conn && (conn->flags & 2) ? 1 : 0;
    ::operator delete(conn);
    if (dp_) {
        dp_->Release();
        dp_ = nullptr;
    }
    void* p = nullptr;
    res_ = lobby_->ConnectEx(0, kIidIDirectPlay4A, &p, nullptr);
    dp_ = static_cast<IDirectPlay4A*>(p);
    return Ok(res_);
}

namespace {
// createXConnection's common tail: the compound address measured, built, wrapped in a CDPlayConnection.
DPlayConnection* MakeConnection(IDirectPlayLobby3A* lobby, int32_t& res, const DpCompoundAddressElement* elements,
                                uint32_t count, const GUID& sp, char* name) {
    uint32_t addressSize = 0;
    res = lobby->CreateCompoundAddress(elements, count, nullptr, &addressSize);
    if (res != kDpErrBufferTooSmall) return nullptr;
    void* address = ::operator new(addressSize);
    res = lobby->CreateCompoundAddress(elements, count, address, &addressSize);
    if (res < 0) {
        ::operator delete(address);
        return nullptr;
    }
    auto* c = new DPlayConnection(&sp, addressSize, address, name);
    ::operator delete(address);
    return c;
}

// The elements of an appended connection (enumAddress); false when it cannot be enumerated.
bool AppendElements(DPlayLobby& l, DPlayConnection* append, AutoArray<DPlayAddressElement>& addresses,
                    DpCompoundAddressElement* elements, uint32_t& count) {
    if (!append) return true;
    if (!l.EnumAddress(append->connection, append->size, &addresses)) return false;
    while (count < addresses.GetCount()) {
        DPlayAddressElement* e = addresses.Get(count);
        elements[count].guidDataType = e->guid;
        elements[count].dataSize = e->dataSize;
        elements[count].data = e->data;
        ++count;
    }
    return true;
}
}  // namespace

// CDPlayLobby::createTCPIPConnection GOG 0x498d80: the appended connection's elements, the TCP/IP provider, the
// address (when given). More than nine appended elements overflow the original's ten-element array (refused: null).
DPlayConnection* DPlayLobby::CreateTcpipConnection(char* ipAddress, char* name, DPlayConnection* append) {
    DpCompoundAddressElement elements[10];
    uint32_t count = 0;
    AutoArray<DPlayAddressElement> addresses;
    if (!AppendElements(*this, append, addresses, elements, count)) return nullptr;
    if (count + (ipAddress ? 2u : 1u) > 10) return nullptr;
    elements[count++] = {kDpaidServiceProvider, sizeof(GUID), &kDpspGuidTcpip};
    if (ipAddress) elements[count++] = {kDpaidINet, uint32_t(std::strlen(ipAddress) + 1), ipAddress};
    return MakeConnection(lobby_, res_, elements, count, kDpspGuidTcpip, name);
}

// CDPlayLobby::createIPXConnection GOG 0x499150.
DPlayConnection* DPlayLobby::CreateIpxConnection(char* name, DPlayConnection* append) {
    DpCompoundAddressElement elements[10];
    uint32_t count = 0;
    AutoArray<DPlayAddressElement> addresses;
    if (!AppendElements(*this, append, addresses, elements, count)) return nullptr;
    if (count + 1 > 10) return nullptr;
    elements[count++] = {kDpaidServiceProvider, sizeof(GUID), &kDpspGuidIpx};
    return MakeConnection(lobby_, res_, elements, count, kDpspGuidIpx, name);
}

// CDPlayLobby::createModemConnection GOG 0x4994b0: the modem provider, the modem's name and the phone number.
DPlayConnection* DPlayLobby::CreateModemConnection(char* name, char* phoneNumber, char* modemString) {
    DpCompoundAddressElement elements[10];
    uint32_t count = 0;
    elements[count++] = {kDpaidServiceProvider, sizeof(GUID), &kDpspGuidModem};
    if (modemString) elements[count++] = {kDpaidModem, uint32_t(std::strlen(modemString) + 1), modemString};
    if (phoneNumber) elements[count++] = {kDpaidPhone, uint32_t(std::strlen(phoneNumber) + 1), phoneNumber};
    return MakeConnection(lobby_, res_, elements, count, kDpspGuidModem, name);
}

// CDPlayLobby::createSerialConnection GOG 0x499700: the serial provider and the port settings (0x14 bytes).
DPlayConnection* DPlayLobby::CreateSerialConnection(char* name, void* comPortInfo) {
    DpCompoundAddressElement elements[10];
    uint32_t count = 0;
    elements[count++] = {kDpaidServiceProvider, sizeof(GUID), &kDpspGuidSerial};
    if (comPortInfo) elements[count++] = {kDpaidComPort, 0x14, comPortInfo};
    return MakeConnection(lobby_, res_, elements, count, kDpspGuidSerial, name);
}

// CDPlayLobby::enumLobbyConnections GOG 0x499900: the connections of the application GUID (flag 2).
uint8_t DPlayLobby::EnumLobbyConnections(AutoArray<DPlayConnection>* connections) {
    if (!dp_) return 0;
    connectionArray_ = connections;
    connections->Destroy(1);
    res_ = dp_->EnumConnections(&guid_, EnumConnectionsCallback, this, 2);
    return Ok(res_);
}

// CDPlayLobby::enumGroupsInGroup GOG 0x4999a0.
uint8_t DPlayLobby::EnumGroupsInGroup(AutoArray<DPlayGroup>* groups, uint32_t parentId, uint32_t flags) {
    groupArray_ = groups;
    groups->Destroy(1);
    res_ = dp_->EnumGroupsInGroup(parentId, nullptr, EnumGroupsCallback, this, flags);
    return Ok(res_);
}

// CDPlayLobby::enumGroupPlayers GOG 0x499a20 (the local session's).
uint8_t DPlayLobby::EnumGroupPlayersLocal(AutoArray<DPlayPlayer>* players, uint32_t groupId, uint32_t flags) {
    playerArray_ = players;
    players->Destroy(1);
    res_ = dp_->EnumGroupPlayers(groupId, nullptr, EnumPlayersCallback, this, flags);
    return Ok(res_);
}

// CDPlayLobby::enumGroupPlayersRemote GOG 0x499aa0 (DPENUMPLAYERS_SESSION 0x80).
uint8_t DPlayLobby::EnumGroupPlayersRemote(AutoArray<DPlayPlayer>* players, uint32_t groupId, GUID* instance,
                                           uint32_t flags) {
    playerArray_ = players;
    players->Destroy(1);
    res_ = dp_->EnumGroupPlayers(groupId, instance, EnumPlayersCallback, this, flags | 0x80);
    return Ok(res_);
}

// CDPlayLobby::enumAddress GOG 0x499b20.
uint8_t DPlayLobby::EnumAddress(void* connection, uint32_t size, AutoArray<DPlayAddressElement>* addresses) {
    addressArray_ = addresses;
    addresses->Destroy(1);
    res_ = lobby_->EnumAddress(EnumAddressCallback, connection, size, this);
    return Ok(res_);
}

// CDPlayLobby::addAddressEnum GOG 0x499bb0.
uint8_t DPlayLobby::AddAddressEnum(const GUID* type, uint32_t size, const void* data) {
    addressArray_->Add(new DPlayAddressElement(type, data, size));
    return 1;
}

// CDPlayLobby::getIPAddress GOG 0x499c60: the player's address's INet element (strcpy).
uint8_t DPlayLobby::GetIpAddress(uint32_t playerId, char* ipAddress) {
    ipAddress[0] = 0;
    uint32_t size = 0;
    uint8_t* buf = GetPlayerAddress(playerId, &size);
    if (!buf) return 0;
    {
        AutoArray<DPlayAddressElement> addresses;
        EnumAddress(buf, size, &addresses);
        for (uint32_t i = 0; i < addresses.GetCount(); ++i) {
            DPlayAddressElement* e = addresses.Get(i);
            if (std::memcmp(&e->guid, &kDpaidINet, sizeof(GUID)) == 0) {
                std::strcpy(ipAddress, e->data);
                break;
            }
        }
    }
    ::operator delete(buf);
    return ipAddress[0] ? 1 : 0;
}

// enumAddressCallback GOG 0x499e20 / enumSession GOG 0x499e50 / enumConnectionsCallback GOG 0x499e70 /
// enumGroupsCallback GOG 0x499ea0 / enumPlayersCallback GOG 0x499ed0.
int __stdcall EnumAddressCallback(const GUID* type, uint32_t size, const void* data, void* context) {
    return static_cast<DPlayLobby*>(context)->AddAddressEnum(type, size, data);
}
int __stdcall EnumSessionCallback(const DpSessionDesc2* desc, uint32_t*, uint32_t flags, void* context) {
    return static_cast<DPlay*>(context)->AddSessionEnum(desc, flags);
}
int __stdcall EnumConnectionsCallback(const GUID* sp, void* connection, uint32_t size, const DpName* name,
                                      uint32_t flags, void* context) {
    return static_cast<DPlay*>(context)->AddConnectionEnum(sp, connection, size, name, flags);
}
int __stdcall EnumGroupsCallback(uint32_t dpid, uint32_t, const DpName* name, uint32_t flags, void* context) {
    return static_cast<DPlay*>(context)->AddGroupEnum(dpid, name, flags);
}
int __stdcall EnumPlayersCallback(uint32_t dpid, uint32_t, const DpName* name, uint32_t flags, void* context) {
    return static_cast<DPlay*>(context)->AddPlayerEnum(dpid, name, flags);
}

}  // namespace h3::net
