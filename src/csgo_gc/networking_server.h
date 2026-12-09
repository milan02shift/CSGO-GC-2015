#pragma once

#include "networking_shared.h"

class SharedGC;

class NetworkingServer
{
public:
    NetworkingServer(ISteamNetworking *networking, SharedGC &gc);

    void Update();

    void SendMessage(uint64_t steamId, const void *data, uint32_t size);
    void CloseChannel(uint64_t steamId);

private:
    ISteamNetworking *const m_networking;
    SharedGC &m_gc;
    std::vector<uint8_t> m_buffer;

    STEAM_GAMESERVER_CALLBACK(NetworkingServer,
        OnSessionRequest,
        P2PSessionRequest_t,
        m_sessionRequest);

    STEAM_GAMESERVER_CALLBACK(NetworkingServer,
        OnSessionFailed,
        P2PSessionConnectFail_t,
        m_sessionFailed);
};
