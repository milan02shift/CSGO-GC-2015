#pragma once

// CS:GO 2015 build: GC traffic between client and gameserver goes over the OLD Steam P2P api
// (ISteamNetworking, "SteamNetworking005"). The 2015 dedicated server must run with its own 2015
// steamclient.so (a current one crashes the 2015 engine), and that one has no ISteamNetworkingMessages.
// SteamNetworking005 exists in the 2015 steamclient AND in current Steam, so client and server match.
// Only the P2P methods (vtable slots 0-7) are used; they are the same in SteamNetworking005 and 006.
#include <steam/isteamnetworking.h>

constexpr const char *NetInterfaceVersion = "SteamNetworking005";
constexpr EP2PSend NetMessageSendType = k_EP2PSendReliable; // reliable messages can be up to 1 MB
constexpr int NetMessageChannel = 7;

// NOTE: these are used as gc message types!
// if they overlap with the game's gc messages, we're doomed
enum ENetworkMsg : uint32_t
{
    k_EMsgNetworkFirst = (1u << 31) - 16,

    // server inventory (inventory_mode 1): a game message carried between the player's csgo_gc and the
    // server's csgo_gc. Data: uint32 inner message type (masked) + the inner gc message as the game sends it.
    // client -> server: the game's inventory requests (equip, open case, delete, name tag, sticker...)
    // server -> client: the answers and shared object cache messages for the player's game
    k_EMsgNetworkGameMessage = (1u << 31) - 3,

    // server -> client: this server keeps the player's inventory (inventory_mode 1). Data: uint32 flags
    // (ServerInventoryFlag*), then the inventory as a k_ESOMsg_CacheSubscribed gc message for the game.
    k_EMsgNetworkServerInventory = (1u << 31) - 2,

    // sent by the server to client when they connect, data is the auth ticket
    k_EMsgNetworkConnect = (1u << 31) - 1,

    k_EMsgNetworkLast = k_EMsgNetworkConnect
};

// k_EMsgNetworkServerInventory flags
constexpr uint32_t ServerInventoryFlagInventoryInGame = 1u << 0; // ESC -> Inventory also while alive / in competitive

inline bool IsNetworkMessage(uint32_t type)
{
    return type >= k_EMsgNetworkFirst && type <= k_EMsgNetworkLast;
}
