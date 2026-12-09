#pragma once

#include "gc_shared.h"

class GCMessageRead;
class GCMessageWrite;
class Inventory;
class ItemSchema;
struct InventoryChangeMessages;
struct ServerInventorySettings;

struct GCClientState
{
    GCClientState(std::vector<uint8_t> &&ticket)
        : authTicket{ std::move(ticket) }
    {
    }

    std::vector<uint8_t> authTicket;
    bool hasSOCache{};
    int connectSendCount{};
    std::chrono::steady_clock::time_point lastConnectSend;
};

// inventory_mode 1: the inventory the server keeps for a player
struct ServerPlayer
{
    ServerPlayer();
    ServerPlayer(ServerPlayer &&) noexcept;
    ~ServerPlayer();

    std::unique_ptr<Inventory> inventory;
    int level{};
};

class ServerGC final : public SharedGC
{
public:
    ServerGC();
    ~ServerGC();

private:
    void HandleEvent(GCEvent type, uint64_t id, std::vector<uint8_t> &&buffer) override;

    // event handlers
    void HandleMessage(uint32_t type, const void *data, uint32_t size);
    void HandleNetMessage(uint64_t steamId, std::vector<uint8_t> &&buffer);
    void HandleClientSOCacheUnsubscribe(uint64_t steamId);
    void ClientConnected(uint64_t steamId, std::vector<uint8_t> &&ticket);
    void ClientDisconnected(uint64_t steamId);
    void HandleSessionRequest(uint64_t steamId);
    void UpdateConnections();

    void SendConnectMessage(uint64_t steamId, GCClientState &state);
    void SendMessageToClient(uint64_t steamId, std::vector<uint8_t> &&buffer);
    void SendServerWelcome();
    void IncrementKillCountAttribute(GCMessageRead &messageRead);

    // inventory_mode 1
    bool InventoryMode();
    void StartPlayerInventory(uint64_t steamId, GCMessageRead &cacheSubscribed);
    void SendFullInventory(uint64_t steamId, ServerPlayer &player);
    void HandlePlayerRequest(uint64_t steamId, GCMessageRead &wrapper);
    void HandlePlayerProtobuf(uint64_t steamId, ServerPlayer &player, GCMessageRead &messageRead);
    void HandlePlayerStruct(uint64_t steamId, ServerPlayer &player, GCMessageRead &messageRead);
    void SendChanges(uint64_t steamId, const InventoryChangeMessages &messages);
    void SendToPlayerGame(uint64_t steamId, GCMessageWrite &&message);
    void SendToOwnGame(GCMessageWrite &&message);
    void MatchEndRunRewardDrops(GCMessageRead &messageRead);
    ServerPlayer *FindPlayer(uint64_t steamId);

    bool m_sentWelcome{};
    std::unordered_map<uint64_t, GCClientState> m_clients;

    bool m_inventoryModeChecked{};
    std::unique_ptr<ItemSchema> m_itemSchema; // only with inventory_mode 1
    std::unique_ptr<ServerInventorySettings> m_settings;
    std::unordered_map<uint64_t, ServerPlayer> m_players;
};
