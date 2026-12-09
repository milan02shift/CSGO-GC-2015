#include "stdafx.h"
#include "networking_server.h"
#include "gc_shared.h"

NetworkingServer::NetworkingServer(ISteamNetworking *networking, SharedGC &gc)
    : m_networking{ networking }
    , m_gc{ gc }
    , m_sessionRequest{ this, &NetworkingServer::OnSessionRequest }
    , m_sessionFailed{ this, &NetworkingServer::OnSessionFailed }
{
}

void NetworkingServer::Update()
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

void NetworkingServer::SendMessage(uint64_t steamId, const void *data, uint32_t size)
{
    CSteamID remote{ steamId };
    if (m_networking->SendP2PPacket(remote, data, size, NetMessageSendType, NetMessageChannel))
    {
        return;
    }

    Platform::Print("SendP2PPacket failed for {}, closing the channel and trying again\n", steamId);
    m_networking->CloseP2PChannelWithUser(remote, NetMessageChannel);

    if (!m_networking->SendP2PPacket(remote, data, size, NetMessageSendType, NetMessageChannel))
    {
        // not much we can do in this situation i guess
        Platform::Print("SendP2PPacket failed for {}\n", steamId);
    }
}

void NetworkingServer::CloseChannel(uint64_t steamId)
{
    m_networking->CloseP2PChannelWithUser(CSteamID{ steamId }, NetMessageChannel);
}

void NetworkingServer::OnSessionRequest(P2PSessionRequest_t *param)
{
    if (!param->m_steamIDRemote.BIndividualAccount())
    {
        return;
    }

    // old p2p: the session must be accepted before its packets can be read. the gc still
    // ignores messages from players it has no csgo_gc session with (ServerGC::HandleNetMessage)
    m_networking->AcceptP2PSessionWithUser(param->m_steamIDRemote);
    m_gc.PostToGC(GCEvent::SessionRequest, param->m_steamIDRemote.ConvertToUint64(), nullptr, 0);
}

void NetworkingServer::OnSessionFailed(P2PSessionConnectFail_t *param)
{
    // don't do anything, rely on the auth session
    Platform::Print("NetworkingServer::OnSessionFailed: {} error {}\n",
        param->m_steamIDRemote.ConvertToUint64(), static_cast<int>(param->m_eP2PSessionError));
}
