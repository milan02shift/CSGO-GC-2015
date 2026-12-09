#include "stdafx.h"
#include "steamgamecoordinatorproxy.h"
#include "gc_client.h"
#include "gc_server.h"
#include "steam_callbacks.h"

struct SteamNetworkingIdentity;

#include <steam/steam_api.h>
#include <steam/steam_gameserver.h>

#include "networking_client.h"
#include "networking_server.h"

// CS:GO 2015 build: steamClient may be a 2015 steamclient (SteamClient017, see steam_hook.cpp).
// When the current interface version is missing, the newest one of 2015 is used. Only methods
// whose vtable slot is the same in both versions are called:
// ISteamUser::GetSteamID (slot 2, same since SteamUser014), ISteamGameServer::BLoggedOn (slot 8,
// same in SteamGameServer012 and the current one, which keeps InitGameServer as a private slot 0).
static ISteamUser *GetSteamUser(ISteamClient &steamClient, HSteamPipe pipe, HSteamUser user)
{
    ISteamUser *interface = steamClient.GetISteamUser(user, pipe, STEAMUSER_INTERFACE_VERSION);
    if (!interface)
    {
        interface = steamClient.GetISteamUser(user, pipe, "SteamUser018");
    }

    if (!interface)
    {
        Platform::Error("Could not get %s or SteamUser018", STEAMUSER_INTERFACE_VERSION);
    }

    return interface;
}

static uint64_t GetUserSteamId(ISteamClient &steamClient, HSteamPipe pipe, HSteamUser user)
{
    CSteamID steamId = GetSteamUser(steamClient, pipe, user)->GetSteamID();
    assert(steamId.IsValid());
    return steamId.ConvertToUint64();
}

static ISteamNetworking *GetSteamNetworking(ISteamClient &steamClient, HSteamPipe pipe, HSteamUser user)
{
    ISteamNetworking *interface = steamClient.GetISteamNetworking(user, pipe, NetInterfaceVersion);
    if (!interface)
    {
        Platform::Error("Could not get %s", NetInterfaceVersion);
    }

    return interface;
}

static ISteamGameServer *GetSteamGameServer(ISteamClient &steamClient, HSteamPipe pipe, HSteamUser user)
{
    ISteamGameServer *interface = steamClient.GetISteamGameServer(user, pipe, STEAMGAMESERVER_INTERFACE_VERSION);
    if (!interface)
    {
        interface = steamClient.GetISteamGameServer(user, pipe, "SteamGameServer012");
    }

    if (!interface)
    {
        Platform::Error("Could not get %s or SteamGameServer012", STEAMGAMESERVER_INTERFACE_VERSION);
    }

    return interface;
}

class SteamGameCoordinatorProxyClient final : public SteamGameCoordinatorProxy
{
public:
    SteamGameCoordinatorProxyClient(ISteamClient &steamClient, HSteamPipe pipe, HSteamUser user, CCallbackMgr &callbackMgr);

    SharedGC &GetGC() override;
    void RunFrame() override;

private:
    ClientGC m_gc;
    NetworkingClient m_networking;
};

class SteamGameCoordinatorProxyServer final : public SteamGameCoordinatorProxy
{
public:
    SteamGameCoordinatorProxyServer(ISteamClient &steamClient, HSteamPipe pipe, HSteamUser user, CCallbackMgr &callbackMgr);

    SharedGC &GetGC() override;
    void RunFrame() override;

private:
    ServerGC m_gc;
    NetworkingServer m_networking;
    ISteamGameServer *const m_steamGameServer;
};

SteamGameCoordinatorProxy::SteamGameCoordinatorProxy(CCallbackMgr &callbackMgr)
    : m_callbackMgr{ callbackMgr }
{
}

SteamGameCoordinatorProxy::~SteamGameCoordinatorProxy()
{
}

PROXY_FUNC(EGCResults, SteamGameCoordinatorProxy::SendMessage, uint32 unMsgType, const void *pubData, uint32 cubData)
{
    GetGC().PostToGC(GCEvent::Message, unMsgType, pubData, cubData);
    return k_EGCResultOK;
}

PROXY_FUNC(bool, SteamGameCoordinatorProxy::IsMessageAvailable, uint32 *pcubMsgSize)
{
    if (m_messages.empty())
    {
        return false;
    }

    Message &message = m_messages.front();
    *pcubMsgSize = static_cast<uint32_t>(message.buffer.size());
    return true;
}

PROXY_FUNC(EGCResults, SteamGameCoordinatorProxy::RetrieveMessage, uint32 *punMsgType, void *pubDest, uint32 cubDest, uint32 *pcubMsgSize)
{
    if (m_messages.empty())
    {
        *pcubMsgSize = 0;
        return k_EGCResultNoMessage;
    }

    Message &message = m_messages.front();
    *punMsgType = message.type;
    *pcubMsgSize = static_cast<uint32_t>(message.buffer.size());

    if (cubDest < message.buffer.size())
    {
        return k_EGCResultBufferTooSmall;
    }

    memcpy(pubDest, message.buffer.data(), message.buffer.size());
    m_messages.pop_front();
    return k_EGCResultOK;
}

void SteamGameCoordinatorProxy::AddMessage(uint32_t type, std::vector<uint8_t> &&buffer)
{
    Message &dest = m_messages.emplace_back();
    dest.type = type;
    dest.buffer = std::move(buffer);

    GCMessageAvailable_t param{};
    param.m_nMessageSize = static_cast<uint32_t>(m_messages.front().buffer.size());
    m_callbackMgr.QueueCallback(param);
}

SteamGameCoordinatorProxyClient::SteamGameCoordinatorProxyClient(ISteamClient &steamClient, HSteamPipe pipe, HSteamUser user, CCallbackMgr &callbackMgr)
    : SteamGameCoordinatorProxy{ callbackMgr }
    , m_gc{ GetUserSteamId(steamClient, pipe, user) }
    , m_networking{ GetSteamNetworking(steamClient, pipe, user), m_gc }
{
}

SharedGC &SteamGameCoordinatorProxyClient::GetGC()
{
    return m_gc;
}

void SteamGameCoordinatorProxyClient::RunFrame()
{
    // poll events
    std::vector<EventData> events;
    m_gc.GetHostEvents(events);

    for (EventData &event : events)
    {
        switch (static_cast<HostEvent>(event.type))
        {
        case HostEvent::Message:
            AddMessage(static_cast<uint32_t>(event.id), std::move(event.buffer));
            break;

        case HostEvent::NetMessage:
            m_networking.SendMessage(event.id, event.buffer.data(), static_cast<uint32_t>(event.buffer.size()));
            break;

        case HostEvent::CloseChannel:
            m_networking.CloseChannel(event.id);
            break;

        case HostEvent::InventoryInGame:
            if (!Platform::SetInventoryAlwaysAllowed(event.id != 0))
            {
                Platform::Print("Could not change the in-game inventory rule (unknown client.dll)\n");
            }
            break;

        case HostEvent::MicroTransactionResponse:
        {
            Platform::Print("Spoofing MicroTxnAuthorizationResponse_t\n");

            MicroTxnAuthorizationResponse_t response{};
            response.m_bAuthorized = 1;
            m_callbackMgr.QueueCallback(response);
            break;
        }

        default:
            assert(false);
            break;
        }
    }

    // stupid hack to test the inventory editor
    m_gc.PostToGC(GCEvent::Tick, 0, nullptr, 0);

    // poll networking
    m_networking.Update();
}

SteamGameCoordinatorProxyServer::SteamGameCoordinatorProxyServer(ISteamClient &steamClient, HSteamPipe pipe, HSteamUser user, CCallbackMgr &callbackMgr)
    : SteamGameCoordinatorProxy{ callbackMgr }
    , m_networking{ GetSteamNetworking(steamClient, pipe, user), m_gc }
    , m_steamGameServer{ GetSteamGameServer(steamClient, pipe, user) }
{
}

SharedGC &SteamGameCoordinatorProxyServer::GetGC()
{
    return m_gc;
}

void SteamGameCoordinatorProxyServer::RunFrame()
{
    // only run server gc when logged on as an attempt to more accurately mimic real gc behaviour
    // FIXME: does csgo handle CMsgConnectionStatus?
    if (!m_steamGameServer->BLoggedOn())
    {
        return;
    }

    // poll events
    std::vector<EventData> events;
    m_gc.GetHostEvents(events);

    for (EventData &event : events)
    {
        switch (static_cast<HostEvent>(event.type))
        {
        case HostEvent::Message:
            AddMessage(static_cast<uint32_t>(event.id), std::move(event.buffer));
            break;

        case HostEvent::NetMessage:
            m_networking.SendMessage(event.id, event.buffer.data(), static_cast<uint32_t>(event.buffer.size()));
            break;

        case HostEvent::CloseChannel:
            m_networking.CloseChannel(event.id);
            break;

        default:
            assert(false);
            break;
        }
    }

    // FIXME: remove this later
    m_gc.PostToGC(GCEvent::Tick, 0, nullptr, 0);

    m_networking.Update();
}

std::unique_ptr<SteamGameCoordinatorProxy> CreateSteamGameCoordinatorProxyClient(ISteamClient &steamClient, HSteamPipe pipe, HSteamUser user, CCallbackMgr &callbackMgr)
{
    return std::make_unique<SteamGameCoordinatorProxyClient>(steamClient, pipe, user, callbackMgr);
}

std::unique_ptr<SteamGameCoordinatorProxy> CreateSteamGameCoordinatorProxyServer(ISteamClient &steamClient, HSteamPipe pipe, HSteamUser user, CCallbackMgr &callbackMgr)
{
    return std::make_unique<SteamGameCoordinatorProxyServer>(steamClient, pipe, user, callbackMgr);
}
