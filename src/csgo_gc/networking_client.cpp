#include "stdafx.h"
#include "networking_client.h"
#include "gc_shared.h"

NetworkingClient::NetworkingClient(ISteamNetworking *networking, SharedGC &gc)
    : m_networking{ networking }
    , m_gc{ gc }
    , m_sessionRequest{ this, &NetworkingClient::OnSessionRequest }
    , m_sessionFailed{ this, &NetworkingClient::OnSessionFailed }
{
}

void NetworkingClient::Update()
{
    uint32 size = 0;
    while (m_networking->IsP2PPacketAvailable(&size, NetMessageChannel))
    {
        m_buffer.resize(size ? size : 1);

        uint32 read = 0;
        CSteamID remote;
        if (!m_networking->ReadP2PPacket(m_buffer.data(), size, &read, &remote, NetMessageChannel))
        {
            break;
        }

        m_gc.PostToGC(GCEvent::NetMessage, remote.ConvertToUint64(), m_buffer.data(), read);
    }
}

void NetworkingClient::SendMessage(uint64_t steamId, const void *data, uint32_t size)
{
    if (!m_networking->SendP2PPacket(CSteamID{ steamId }, data, size, NetMessageSendType, NetMessageChannel))
    {
        Platform::Print("NetworkingClient: SendP2PPacket to {} failed ({} bytes)\n", steamId, size);
    }
}

void NetworkingClient::CloseChannel(uint64_t steamId)
{
    m_networking->CloseP2PChannelWithUser(CSteamID{ steamId }, NetMessageChannel);
}

void NetworkingClient::OnSessionRequest(P2PSessionRequest_t *param)
{
    if (!param->m_steamIDRemote.BGameServerAccount())
    {
        // csgo_gc related connections come from gameservers
        return;
    }

    // accept the connection, we should receive the k_EMsgNetworkConnect message
    m_networking->AcceptP2PSessionWithUser(param->m_steamIDRemote);
}

void NetworkingClient::OnSessionFailed(P2PSessionConnectFail_t *param)
{
    Platform::Print("NetworkingClient::OnSessionFailed: {} error {}\n",
        param->m_steamIDRemote.ConvertToUint64(), static_cast<int>(param->m_eP2PSessionError));
}
