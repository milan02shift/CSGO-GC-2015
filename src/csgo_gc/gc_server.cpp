#include "stdafx.h"
#include "gc_server.h"
#include "gc_const.h"
#include "gc_const_csgo.h"
#include "gc_message.h"
#include "graffiti.h"
#include "config.h"
#include "inventory.h"
#include "inventory_messages.h"
#include "item_schema.h"
#include "networking_shared.h"
#include "random.h"
#include "server_inventory.h"

#include "base_gcmessages.pb.h"
#include "cstrike15_gcmessages.pb.h"
#include "econ_gcmessages.pb.h"
#include "gcsdk_gcmessages.pb.h"
#include "gcsystemmsgs.pb.h"

#include <filesystem>

// yuck!! needed for CSteamID (construct full id from account id)
#include "steam/steamclientpublic.h"

constexpr int MaxConnectMessages = 5;
constexpr int ConnectMessageDelayBase = 5;

// FIXME: add to protos? (same as gc_client.cpp)
constexpr int k_EMsgGCRequestInventoryRefreshServer = 1050;

ServerPlayer::ServerPlayer() = default;
ServerPlayer::ServerPlayer(ServerPlayer &&) noexcept = default;
ServerPlayer::~ServerPlayer() = default;

ServerGC::ServerGC()
{
    // also called from ClientGC's constructor
    Graffiti::Initialize();

    StartThread();

    Platform::Print("ServerGC spawned\n");
}

ServerGC::~ServerGC()
{
    StopThread();

    // inventories write their files when destroyed
    m_players.clear();

    Platform::Print("ServerGC destroyed\n");
}

void ServerGC::HandleEvent(GCEvent type, uint64_t id, std::vector<uint8_t> &&buffer)
{
    switch (type)
    {
    case GCEvent::Message:
        HandleMessage(static_cast<uint32_t>(id), buffer.data(), static_cast<uint32_t>(buffer.size()));
        break;

    case GCEvent::NetMessage:
        HandleNetMessage(id, std::move(buffer));
        break;

    case GCEvent::ClientConnected:
        ClientConnected(id, std::move(buffer));
        break;

    case GCEvent::ClientDisconnected:
        ClientDisconnected(id);
        break;

    case GCEvent::SessionRequest:
        HandleSessionRequest(id);
        break;

    case GCEvent::Tick:
        UpdateConnections();
        break;

    default:
        assert(false);
        break;
    }
}

void ServerGC::HandleMessage(uint32_t type, const void *data, uint32_t size)
{
    GCMessageRead messageRead{ type, data, size };
    if (!messageRead.IsValid())
    {
        assert(false);
        return;
    }

    if (messageRead.IsProtobuf())
    {
        switch (messageRead.TypeUnmasked())
        {
        case k_EMsgGCServerHello:
            SendServerWelcome();
            break;

        case k_EMsgGCCStrike15_v2_Server2GCClientValidate:
            // server doesn't want a response so ignore
            break;

        case k_EMsgGC_IncrementKillCountAttribute:
            IncrementKillCountAttribute(messageRead);
            break;

        case k_EMsgGCCStrike15_v2_MatchEndRunRewardDrops:
            MatchEndRunRewardDrops(messageRead);
            break;

        default:
            Platform::Print("ServerGC::HandleMessage: unhandled protobuf message {})\n",
                MessageName(messageRead.TypeUnmasked()));
            break;
        }
    }
}

void ServerGC::ClientConnected(uint64_t steamId, std::vector<uint8_t> &&ticket)
{
    auto [it, inserted] = m_clients.try_emplace(steamId, std::move(ticket));
    if (!inserted)
    {
        Platform::Print("got ClientConnected for {} but they're already on the list! ignoring\n", steamId);
        return;
    }

    SendConnectMessage(steamId, it->second);
}

void ServerGC::ClientDisconnected(uint64_t steamId)
{
    // inventory_mode 1: the file is written on every change, the inventory is unloaded here
    if (m_players.erase(steamId))
    {
        Platform::Print("Server inventory of {} unloaded\n", steamId);
    }

    if (m_clients.erase(steamId))
    {
        PostToHost(HostEvent::CloseChannel, steamId, {});
    }
    else
    {
        Platform::Print("got ClientDisconnected for {} but they're not on the list! ignoring\n", steamId);
    }

    HandleClientSOCacheUnsubscribe(steamId);
}

void ServerGC::HandleSessionRequest(uint64_t steamId)
{
    auto it = m_clients.find(steamId);
    if (it == m_clients.end())
    {
        Platform::Print("{} sent a session request, we don't have a csgo_gc session, ignoring...\n", steamId);
        return;
    }

    Platform::Print("{} sent a session request, we were playing GC with them so accept\n", steamId);

    // request latest socache just in case, this will implicitly accept the request
    SendConnectMessage(steamId, it->second);
}

void ServerGC::UpdateConnections()
{
    for (auto &[steamId, state] : m_clients)
    {
        if (state.hasSOCache || state.connectSendCount >= MaxConnectMessages)
        {
            continue;
        }

        auto nextTime = state.lastConnectSend + std::chrono::seconds{ state.connectSendCount * ConnectMessageDelayBase };
        if (std::chrono::steady_clock::now() >= nextTime)
        {
            SendConnectMessage(steamId, state);
        }
    }
}

void ServerGC::SendConnectMessage(uint64_t steamId, GCClientState &state)
{
    // send a message, if the client has csgo_gc installed they will reply with their so cache
    GCMessageWrite messageWrite{ k_EMsgNetworkConnect };
    messageWrite.WriteUint32(static_cast<uint32_t>(state.authTicket.size()));
    messageWrite.WriteData(state.authTicket.data(), static_cast<uint32_t>(state.authTicket.size()));

    state.lastConnectSend = std::chrono::steady_clock::now();
    state.connectSendCount++;
    SendMessageToClient(steamId, std::move(messageWrite).TakeBuffer());

    Platform::Print("Queued connect message {}/{} to {}\n", state.connectSendCount, MaxConnectMessages, steamId);
}

void ServerGC::SendMessageToClient(uint64_t steamId, std::vector<uint8_t> &&buffer)
{
    if (!m_clients.contains(steamId))
    {
        Platform::Print("No csgo_gc session with {}, not sending message!!!\n", steamId);
        return;
    }

    PostToHost(HostEvent::NetMessage, steamId, std::move(buffer));
}

void ServerGC::HandleClientSOCacheUnsubscribe(uint64_t steamId)
{
    Platform::Print("HandleClientSOCacheUnsubscribe: {}\n", steamId);

    CMsgSOCacheUnsubscribed message;
    message.set_owner(steamId); // for old builds
    message.mutable_owner_soid()->set_type(SoIdTypeSteamId);
    message.mutable_owner_soid()->set_id(steamId);

    GCMessageWrite write{ k_ESOMsg_CacheUnsubscribed, message };
    uint32_t typeMasked = write.TypeMasked();
    PostToHost(HostEvent::Message, typeMasked, std::move(write).TakeBuffer());
}

template<typename T>
static bool ValidateOwner(const T &message, uint64_t steamId)
{
    // these should always have owner soids (always written even when
    // running on old builds), but check it for completeness sake
    if (message.has_owner_soid())
    {
        if (message.owner_soid().type() != SoIdTypeSteamId
            || message.owner_soid().id() != steamId)
        {
            Platform::Print("ValidateMessageOwnerSOID {}: steam id mismatch (message has {})\n",
                steamId, message.owner_soid().id());
            return false;
        }
    }
    else if (message.has_owner())
    {
        if (message.owner() != steamId)
        {
            Platform::Print("ValidateMessageOwnerSOID {}: steam id mismatch (message has {})\n",
                steamId, message.owner());
            return false;
        }
    }
    else
    {
        Platform::Print("ValidateMessageOwnerSOID {}: no owner provided in message\n", steamId);
        return false;
    }

    return true;
}

template<typename T>
static bool ValidateMessageOwnerSOID(GCMessageRead &messageRead, uint64_t steamId, std::optional<GCMessageWrite> &)
{
    T message;
    if (!messageRead.ReadProtobuf(message))
    {
        Platform::Print("ValidateMessageOwnerSOID {}: parsing failed\n", steamId);
        return false;
    }

    return ValidateOwner(message, steamId);
}

// FIXME: made up
constexpr int MaxServerSOCacheItems = 64;

static bool RemoveUnequippedItems(CMsgSOCacheSubscribed &message, int &itemCount)
{
    bool modified = false;

    for (auto it = message.mutable_objects()->begin(); it != message.mutable_objects()->end(); it++)
    {
        if (it->type_id() != SOTypeItem)
        {
            continue;
        }

        for (auto obj = it->mutable_object_data()->begin(); obj != it->mutable_object_data()->end();)
        {
            CSOEconItem item;
            if (!item.ParseFromString(*obj) || !item.equipped_state_size())
            {
                obj = it->mutable_object_data()->erase(obj);
                modified = true;
            }
            else
            {
                obj++;
                itemCount++;
            }
        }
    }

    return modified;
}

template<>
bool ValidateMessageOwnerSOID<CMsgSOCacheSubscribed>(GCMessageRead &messageRead, uint64_t steamId, std::optional<GCMessageWrite> &sanitized)
{
    CMsgSOCacheSubscribed message;
    if (!messageRead.ReadProtobuf(message))
    {
        Platform::Print("ValidateMessageOwnerSOID {}: parsing failed\n", steamId);
        return false;
    }

    if (!ValidateOwner(message, steamId))
    {
        return false;
    }

    size_t oldSize = message.ByteSizeLong();

    int itemCount = 0;
    bool modified = RemoveUnequippedItems(message, itemCount);

    if (itemCount > MaxServerSOCacheItems)
    {
        Platform::Print("Client {} socache has {} items (max allowed {}), ignoring\n", steamId, itemCount, MaxServerSOCacheItems);
        return false;
    }

    if (modified)
    {
        Platform::Print("SOCache from {} had to be cleaned up ({} -> {} bytes)\n", steamId, oldSize, message.ByteSizeLong());
        sanitized.emplace(k_ESOMsg_CacheSubscribed, message);
    }

    return true;
}

void ServerGC::HandleNetMessage(uint64_t steamId, std::vector<uint8_t> &&buffer)
{
    auto it = m_clients.find(steamId);
    if (it == m_clients.end())
    {
        Platform::Print("ServerGC: ignored message from {} (no session)\n", steamId);
        return;
    }

    Platform::Print("HandleNetMessage: {}, {} bytes\n", steamId, buffer.size());

    GCMessageRead validate{ 0, buffer.data(), static_cast<uint32_t>(buffer.size()) };
    if (!validate.IsValid())
    {
        assert(false);
        return;
    }

    if (!validate.IsProtobuf() && validate.TypeUnmasked() == k_EMsgNetworkGameMessage)
    {
        if (InventoryMode())
        {
            HandlePlayerRequest(steamId, validate);
        }
        else
        {
            Platform::Print("ServerGC: ignoring inventory request from {} (inventory_mode 0)\n", steamId);
        }

        return;
    }

    if (!validate.IsProtobuf())
    {
        // all the allowed messages are protobuf based
        Platform::Print("ServerGC: ignoring non protobuf message {} from {}\n",
            validate.TypeUnmasked(), steamId);
        return;
    }

    // validate the type and contents
    bool isValid = false;
    std::optional<GCMessageWrite> sanitized;

    switch (validate.TypeUnmasked())
    {
    case k_ESOMsg_Create:
    case k_ESOMsg_Update:
    case k_ESOMsg_Destroy:
        isValid = ValidateMessageOwnerSOID<CMsgSOSingleObject>(validate, steamId, sanitized);
        break;

    case k_ESOMsg_CacheSubscribed:
        isValid = ValidateMessageOwnerSOID<CMsgSOCacheSubscribed>(validate, steamId, sanitized);
        break;

    case k_ESOMsg_UpdateMultiple:
        isValid = ValidateMessageOwnerSOID<CMsgSOMultipleObjects>(validate, steamId, sanitized);
        break;

    case k_EMsgGCItemAcknowledged:
    case k_EMsgGCItemAcknowledged__DEPRECATED:
        isValid = true;
        break;
    }

    if (!isValid)
    {
        Platform::Print("ServerGC: ignoring net message {} from {}\n",
            validate.TypeUnmasked(), steamId);
        return;
    }

    if (!m_sentWelcome)
    {
        // FIXME: ideally we'd sent this on steam logon, instead of on demand...
        Platform::Print("Sending server welcome due to net message\n");
        SendServerWelcome();
    }

    if (InventoryMode())
    {
        // the player's own inventory is not used here: his reply to the connect message
        // only starts the inventory the server keeps for him (his level is taken from it)
        if (validate.TypeUnmasked() == k_ESOMsg_CacheSubscribed)
        {
            GCMessageRead cacheRead{ 0, buffer.data(), static_cast<uint32_t>(buffer.size()) };
            StartPlayerInventory(steamId, cacheRead);
            it->second.hasSOCache = true;
        }

        return;
    }

    if (sanitized.has_value())
    {
        // pass the sanitized message
        uint32_t typeMasked = sanitized->TypeMasked();
        PostToHost(HostEvent::Message, typeMasked, std::move(*sanitized).TakeBuffer());
    }
    else
    {
        // otherwise the old message was fine
        PostToHost(HostEvent::Message, validate.TypeMasked(), std::move(buffer));
    }

    if (validate.TypeUnmasked() == k_ESOMsg_CacheSubscribed && !it->second.hasSOCache)
    {
        Platform::Print("ServerGC: received socache from {}\n", steamId);
        it->second.hasSOCache = true;
    }
}

void ServerGC::SendServerWelcome()
{
    // we don't care about anything in this message, just reply

    CMsgCStrike15Welcome csWelcome;
    csWelcome.set_gscookieid(GameServerCookieId);

    CMsgClientWelcome welcome;
    welcome.set_version(0);
    welcome.set_game_data(csWelcome.SerializeAsString());
    welcome.set_rtime32_gc_welcome_timestamp(static_cast<uint32_t>(time(nullptr)));

    GCMessageWrite write{ k_EMsgGCServerWelcome, welcome };
    uint32_t typeMasked = write.TypeMasked();
    PostToHost(HostEvent::Message, typeMasked, std::move(write).TakeBuffer());

    m_sentWelcome = true;
}

void ServerGC::IncrementKillCountAttribute(GCMessageRead &messageRead)
{
    CMsgIncrementKillCountAttribute message;
    if (!messageRead.ReadProtobuf(message))
    {
        Platform::Print("Parsing CMsgIncrementKillCountAttribute failed, ignoring\n");
        return;
    }

    CSteamID killerId{ message.killer_account_id(), k_EUniversePublic, k_EAccountTypeIndividual };

    if (InventoryMode())
    {
        // StatTrak counts in the inventory the server keeps
        ServerPlayer *player = FindPlayer(killerId.ConvertToUint64());
        if (!player || !player->inventory->GetItem(message.item_id()))
        {
            Platform::Print("IncrementKillCountAttribute: no item {} of {}, ignored\n", message.item_id(), killerId.ConvertToUint64());
            return;
        }

        SendChanges(killerId.ConvertToUint64(), player->inventory->IncrementKillCountAttribute(message.item_id(), message.amount()));
        return;
    }

    // just forward it to the killer
    GCMessageWrite messageWrite{ k_EMsgGC_IncrementKillCountAttribute, message };
    SendMessageToClient(killerId.ConvertToUint64(), std::move(messageWrite).TakeBuffer());
}

//
// inventory_mode 1
//

bool ServerGC::InventoryMode()
{
    if (!m_inventoryModeChecked)
    {
        m_inventoryModeChecked = true;

        if (GetConfig().m_inventoryMode == 1)
        {
            Platform::Print("ServerGC: inventory_mode 1, loading the item schema\n");
            m_itemSchema = std::make_unique<ItemSchema>();
            m_settings = std::make_unique<ServerInventorySettings>();
            m_settings->Load(ServerInventorySettingsPath);

            std::error_code error;
            std::filesystem::create_directories(m_settings->playersFolder, error);
            if (error)
            {
                Platform::Print("ServerGC: could not create {}: {}\n", m_settings->playersFolder, error.message());
            }
        }
    }

    return m_itemSchema != nullptr;
}

ServerPlayer *ServerGC::FindPlayer(uint64_t steamId)
{
    auto it = m_players.find(steamId);
    return (it != m_players.end()) ? &it->second : nullptr;
}

void ServerGC::StartPlayerInventory(uint64_t steamId, GCMessageRead &cacheSubscribed)
{
    CMsgSOCacheSubscribed clientCache;
    if (!cacheSubscribed.ReadProtobuf(clientCache))
    {
        return;
    }

    ServerPlayer *existing = FindPlayer(steamId);
    ServerPlayer &player = existing ? *existing : m_players[steamId];

    // the player's level (rank icon) from his own csgo_gc
    for (const CMsgSOCacheSubscribed_SubscribedType &object : clientCache.objects())
    {
        if (object.type_id() == SOTypePersonaDataPublic && object.object_data_size())
        {
            CSOPersonaDataPublic persona;
            if (persona.ParseFromString(object.object_data(0)))
            {
                player.level = persona.player_level();
            }
        }
    }

    if (!player.inventory)
    {
        InventoryOptions options;
        options.filePath = std::format("{}/{}.txt", m_settings->playersFolder, steamId);
        options.editor = false;
        options.iconCache = false;
        options.firstLowItemId = ServerInventoryFirstLowItemId;
        options.firstVersion = 1;
        options.destroyUsedItems = true;
        options.permanentDefIndexes = m_settings->permanent;

        player.inventory = std::make_unique<Inventory>(steamId, *m_itemSchema, std::move(options));
        player.inventory->AddMissingPermanentItems();

        Platform::Print("Server inventory of {} loaded: {} items\n", steamId, player.inventory->ItemCount());
    }

    // versions keep going up from what the player's game had
    player.inventory->SetVersionAtLeast(clientCache.version() + 1);

    SendFullInventory(steamId, player);
}

void ServerGC::SendFullInventory(uint64_t steamId, ServerPlayer &player)
{
    // to this server's game: what the player has equipped
    {
        CMsgSOCacheSubscribed message;
        player.inventory->BuildCacheSubscription(message, player.level, true);
        SendToOwnGame(GCMessageWrite{ k_ESOMsg_CacheSubscribed, message });
    }

    // to the player's game: the whole inventory
    {
        CMsgSOCacheSubscribed message;
        player.inventory->BuildCacheSubscription(message, player.level, false);
        GCMessageWrite inner{ k_ESOMsg_CacheSubscribed, message };

        GCMessageWrite outer{ k_EMsgNetworkServerInventory };
        outer.WriteUint32(m_settings->inventoryInGame ? ServerInventoryFlagInventoryInGame : 0);
        outer.WriteUint32(inner.TypeMasked());
        outer.WriteData(inner.Data(), inner.Size());
        SendMessageToClient(steamId, std::move(outer).TakeBuffer());
    }
}

void ServerGC::SendToPlayerGame(uint64_t steamId, GCMessageWrite &&message)
{
    GCMessageWrite outer{ k_EMsgNetworkGameMessage };
    outer.WriteUint32(message.TypeMasked());
    outer.WriteData(message.Data(), message.Size());
    SendMessageToClient(steamId, std::move(outer).TakeBuffer());
}

void ServerGC::SendToOwnGame(GCMessageWrite &&message)
{
    uint32_t typeMasked = message.TypeMasked();
    PostToHost(HostEvent::Message, typeMasked, std::move(message).TakeBuffer());
}

static void ForEachSOMessage(const SOCacheMessages &messages, auto &&send)
{
    for (const CMsgSOSingleObject &destroyed : messages.destroyed)
    {
        send(GCMessageWrite{ k_ESOMsg_Destroy, destroyed });
    }

    for (const CMsgSOSingleObject &created : messages.created)
    {
        send(GCMessageWrite{ k_ESOMsg_Create, created });
    }

    if (messages.updated.objects_modified_size())
    {
        send(GCMessageWrite{ k_ESOMsg_UpdateMultiple, messages.updated });
    }
}

void ServerGC::SendChanges(uint64_t steamId, const InventoryChangeMessages &messages)
{
    ForEachSOMessage(messages.client, [&](GCMessageWrite &&message)
        { SendToPlayerGame(steamId, std::move(message)); });

    ForEachSOMessage(messages.gameServer, [&](GCMessageWrite &&message)
        { SendToOwnGame(std::move(message)); });

    if (messages.notification.has_request())
    {
        SendToPlayerGame(steamId, GCMessageWrite{ k_EMsgGCItemCustomizationNotification, messages.notification });
    }
}

void ServerGC::HandlePlayerRequest(uint64_t steamId, GCMessageRead &wrapper)
{
    ServerPlayer *player = FindPlayer(steamId);
    if (!player)
    {
        Platform::Print("ServerGC: inventory request from {} before his inventory was loaded, ignored\n", steamId);
        return;
    }

    uint32_t innerType = wrapper.ReadUint32();
    uint32_t innerSize = wrapper.Remaining();
    const void *innerData = wrapper.ReadData(innerSize);
    if (!wrapper.IsValid() || !innerData)
    {
        Platform::Print("ServerGC: malformed inventory request from {}\n", steamId);
        return;
    }

    GCMessageRead messageRead{ innerType, innerData, innerSize };
    if (!messageRead.IsValid())
    {
        Platform::Print("ServerGC: malformed inventory request from {}\n", steamId);
        return;
    }

    if (messageRead.IsProtobuf())
    {
        HandlePlayerProtobuf(steamId, *player, messageRead);
    }
    else
    {
        HandlePlayerStruct(steamId, *player, messageRead);
    }
}

static AttributeDefIndex StickerSlotAttribute(uint32_t slot)
{
    return ToEnum<AttributeDefIndex>(FromEnum(AttributeDefIndex::StickerId0) + slot * 4);
}

void ServerGC::HandlePlayerProtobuf(uint64_t steamId, ServerPlayer &player, GCMessageRead &messageRead)
{
    Inventory &inventory = *player.inventory;

    switch (messageRead.TypeUnmasked())
    {
    case k_EMsgGCAdjustItemEquippedState:
    {
        CMsgAdjustItemEquippedState message;
        if (!messageRead.ReadProtobuf(message))
        {
            return;
        }

        // classes: 0 = both teams (music kit, coin...), 2 = T, 3 = CT; slots 0-56, 0xffff = unequip everywhere
        const uint32_t equipClass = message.new_class();
        const uint32_t equipSlot = message.new_slot();
        if (equipSlot != 0xffff && (equipSlot > LoadoutSlotGraffiti || (equipClass != 0 && equipClass != 2 && equipClass != 3)))
        {
            Platform::Print("{}: equip class {} slot {} refused\n", steamId, equipClass, equipSlot);
            return;
        }

        // 0 = clear the slot, default items have the top bits set, anything else must be ours
        const uint64_t itemId = message.item_id();
        if (itemId && (itemId & ItemIdDefaultItemMask) != ItemIdDefaultItemMask && !inventory.GetItem(itemId))
        {
            Platform::Print("{}: equip of item {} he doesn't have, ignored\n", steamId, itemId);
            return;
        }

        SendChanges(steamId, inventory.EquipItem(itemId, equipClass, equipSlot));
        return;
    }

    case k_EMsgGCSetItemPositions:
    {
        CMsgSetItemPositions message;
        if (!messageRead.ReadProtobuf(message))
        {
            return;
        }

        std::vector<CMsgItemAcknowledged> acknowledgements;
        InventoryChangeMessages messages = inventory.SetItemPositions(message, acknowledgements);

        // this server's game prints "<player> has found: <item>" for new items
        for (const CMsgItemAcknowledged &acknowledgement : acknowledgements)
        {
            SendToOwnGame(GCMessageWrite{ k_EMsgGCItemAcknowledged, acknowledgement });

            CMsgItemAcknowledged__DEPRECATED deprecated;
            deprecated.set_account_id(acknowledgement.iteminfo().accountid());
            deprecated.set_inventory(acknowledgement.iteminfo().inventory());
            deprecated.set_def_index(acknowledgement.iteminfo().defindex());
            deprecated.set_quality(acknowledgement.iteminfo().quality());
            deprecated.set_rarity(acknowledgement.iteminfo().rarity());
            deprecated.set_origin(acknowledgement.iteminfo().origin());
            deprecated.set_item_id(acknowledgement.iteminfo().itemid());
            SendToOwnGame(GCMessageWrite{ k_EMsgGCItemAcknowledged__DEPRECATED, deprecated });
        }

        SendChanges(steamId, messages);
        return;
    }

    case k_EMsgGCApplySticker:
    {
        CMsgApplySticker message;
        if (!messageRead.ReadProtobuf(message) || message.sticker_slot() > 5)
        {
            return;
        }

        if (!message.sticker_item_id())
        {
            // scrape: the item must be ours and have a sticker there
            const Item *item = inventory.GetItem(message.item_item_id());
            if (!item || !item->HasAttribute(StickerSlotAttribute(message.sticker_slot())))
            {
                return;
            }

            SendChanges(steamId, inventory.ScrapeSticker(message));
            return;
        }

        // a real sticker / patch onto another item of his (or onto a default weapon of the schema)
        const Item *sticker = inventory.GetItem(message.sticker_item_id());
        const bool baseItem = message.baseitem_defidx() != 0;
        if (!sticker || (sticker->DefIndex() != ItemDefIndex::Sticker && sticker->DefIndex() != ItemDefIndex::Patch)
            || (baseItem && !inventory.Schema().HasItem(ToEnum<ItemDefIndex>(message.baseitem_defidx())))
            || (!baseItem && (!inventory.GetItem(message.item_item_id()) || message.item_item_id() == message.sticker_item_id())))
        {
            Platform::Print("{}: sticker use refused\n", steamId);
            return;
        }

        SendChanges(steamId, inventory.ApplySticker(message));
        return;
    }

    case k_EMsgGCUseItemRequest:
    {
        CMsgUseItem message;
        if (!messageRead.ReadProtobuf(message))
        {
            return;
        }

        const Item *item = inventory.GetItem(message.item_id());
        if (!item || item->DefIndex() != ItemDefIndex::Spray)
        {
            return;
        }

        SendChanges(steamId, inventory.UseItem(message.item_id()));
        return;
    }

    case k_EMsgGCRequestInventoryRefreshServer:
        // the player's game is an old protocol one, send everything again in its format
        inventory.SetOldProtocol(true);
        SendFullInventory(steamId, player);
        return;

    default:
        Platform::Print("{}: inventory request {} not handled by the server inventory\n", steamId, MessageName(messageRead.TypeUnmasked()));
        return;
    }
}

void ServerGC::HandlePlayerStruct(uint64_t steamId, ServerPlayer &player, GCMessageRead &messageRead)
{
    Inventory &inventory = *player.inventory;

    switch (messageRead.TypeUnmasked())
    {
    case k_EMsgGCDelete:
    {
        uint64_t itemId = messageRead.ReadUint64();
        if (!messageRead.IsValid())
        {
            return;
        }

        // keys and the name tag stay forever
        if (!inventory.CanDelete(itemId))
        {
            Platform::Print("{}: delete of item {} refused (permanent or not his)\n", steamId, itemId);
            return;
        }

        SendChanges(steamId, inventory.RemoveItem(itemId));
        return;
    }

    case k_EMsgGCUnlockCrate:
    {
        uint64_t keyId = messageRead.ReadUint64();
        uint64_t crateId = messageRead.ReadUint64();
        if (!messageRead.IsValid())
        {
            return;
        }

        const Item *crate = inventory.GetItem(crateId);
        if (!crate || !inventory.Schema().GetCrateLootList(crate->DefIndex()))
        {
            Platform::Print("{}: open of crate {} refused (not his or not a crate)\n", steamId, crateId);
            return;
        }

        // the game sends a key only for crates that need one (souvenir packages, capsules: 0);
        // every key is in his inventory for good, so a key that is sent only has to be his
        if (keyId && (keyId == crateId || !inventory.GetItem(keyId)))
        {
            Platform::Print("{}: open of crate {} refused (key {} is not his)\n", steamId, crateId, keyId);
            return;
        }

        Platform::Print("{}: CASE OPENING {} with {}\n", steamId, crateId, keyId);
        SendChanges(steamId, inventory.UnlockCrate(crateId, keyId));

        CMsgRequestInventoryRefresh response;
        SendToPlayerGame(steamId, GCMessageWrite{ k_EMsgGCUnlockCrateResponse, response });
        return;
    }

    case k_EMsgGCNameItem:
    case k_EMsgGCNameBaseItem:
    {
        const bool baseItem = messageRead.TypeUnmasked() == k_EMsgGCNameBaseItem;
        uint64_t nameTagId = messageRead.ReadUint64();
        uint64_t itemId = baseItem ? 0 : messageRead.ReadUint64();
        uint32_t defIndex = baseItem ? messageRead.ReadUint32() : 0;
        messageRead.ReadData(1); // skip the sentinel
        std::string_view name = messageRead.ReadString();
        if (!messageRead.IsValid())
        {
            return;
        }

        // the game allows 20 characters, UTF-8 = up to 4 bytes each; no control characters
        bool nameOk = !name.empty() && name.size() <= 80;
        for (char c : name)
        {
            nameOk &= static_cast<unsigned char>(c) >= 0x20 && c != 0x7f;
        }

        constexpr uint32_t NameTagDefIndex = 1200;
        const Item *nameTag = inventory.GetItem(nameTagId);
        if (!nameOk || !nameTag || FromEnum(nameTag->DefIndex()) != NameTagDefIndex
            || (!baseItem && (itemId == nameTagId || !inventory.GetItem(itemId)))
            || (baseItem && !inventory.Schema().HasItem(ToEnum<ItemDefIndex>(defIndex))))
        {
            Platform::Print("{}: name tag use refused\n", steamId);
            return;
        }

        SendChanges(steamId, baseItem
                ? inventory.NameBaseItem(nameTagId, defIndex, name)
                : inventory.NameItem(nameTagId, itemId, name));
        return;
    }

    case k_EMsgGCRemoveItemName:
    {
        uint64_t itemId = messageRead.ReadUint64();
        if (!messageRead.IsValid() || !inventory.GetItem(itemId))
        {
            return;
        }

        SendChanges(steamId, inventory.RemoveItemName(itemId));
        return;
    }

    case k_EMsgGCCraft:
    {
        /*uint16_t recipe =*/messageRead.ReadUint16();
        uint16_t count = messageRead.ReadUint16();
        const void *idsData = messageRead.ReadData(count * sizeof(uint64_t));
        if (!messageRead.IsValid() || count != 10 || !idsData)
        {
            return;
        }

        uint64_t ids[10];
        memcpy(ids, idsData, sizeof(ids));

        // ten different own items, none of them permanent
        std::unordered_set<uint64_t> unique(std::begin(ids), std::end(ids));
        if (unique.size() != 10)
        {
            return;
        }

        // like the game: 10 weapons of one grade (Consumer..Classified) from collections,
        // all StatTrak or none, no souvenirs, no keys / name tag
        const Item *first = inventory.GetItem(ids[0]);
        for (uint64_t id : ids)
        {
            const Item *item = inventory.GetItem(id);
            const bool ok = item && first && inventory.CanDelete(id)
                && item->GetRarity() == first->GetRarity()
                && item->GetRarity() >= Rarity::Common && item->GetRarity() <= Rarity::Legendary
                && item->GetDesc().quality != Quality::Tournament
                && item->HasAttribute(AttributeDefIndex::KillEater) == first->HasAttribute(AttributeDefIndex::KillEater)
                && item->HasAttribute(AttributeDefIndex::TexturePrefab);
            if (!ok)
            {
                Platform::Print("{}: trade up refused (item {})\n", steamId, id);
                return;
            }
        }

        uint64_t outputItemId = 0;
        SendChanges(steamId, inventory.CraftItem(ids, outputItemId));

        GCMessageWrite response{ k_EMsgGCCraftResponse };
        response.WriteUint32(0);
        response.WriteUint16(0);
        response.WriteUint16(1);
        response.WriteUint64(outputItemId);
        SendToPlayerGame(steamId, std::move(response));
        return;
    }

    default:
        Platform::Print("{}: inventory request {} not handled by the server inventory\n", steamId, MessageName(messageRead.TypeUnmasked()));
        return;
    }
}

void ServerGC::MatchEndRunRewardDrops(GCMessageRead &messageRead)
{
    CMsgGCCStrike15_v2_MatchEndRunRewardDrops message;
    if (!messageRead.ReadProtobuf(message))
    {
        Platform::Print("Parsing MatchEndRunRewardDrops failed\n");
        return;
    }

    const auto &info = message.serverinfo();
    Platform::Print("Match end: map \"{}\", {} reward players, {} idle players\n",
        info.map(), info.reward_player_accounts_size(), info.idle_player_accounts_size());

    if (!InventoryMode())
    {
        return;
    }

    // who gets drops: the game's reward list when it has one, else everybody with a server inventory
    std::vector<uint64_t> players;
    for (const auto &pair : m_players)
    {
        const uint64_t steamId = pair.first;
        const uint32_t accountId = static_cast<uint32_t>(steamId);
        bool listed = info.reward_player_accounts_size() == 0;
        for (uint32_t rewarded : info.reward_player_accounts())
        {
            listed |= (rewarded == accountId);
        }

        if (listed)
        {
            players.push_back(steamId);
        }
    }

    std::unordered_map<uint64_t, std::vector<ItemDesc>> drops;

    for (uint64_t steamId : players)
    {
        std::vector<ItemDesc> &list = drops[steamId];
        for (uint32_t i = 0; i < m_settings->everyPlayerCases; i++)
        {
            ItemDesc desc;
            if (ServerDrops::Case(*m_itemSchema, *m_settings, desc))
            {
                list.push_back(std::move(desc));
            }
        }

        for (uint32_t i = 0; i < m_settings->everyPlayerStickers; i++)
        {
            ItemDesc desc;
            if (ServerDrops::Sticker(*m_itemSchema, *m_settings, desc))
            {
                list.push_back(std::move(desc));
            }
        }
    }

    // random players: collection skins / souvenir packages of this map
    std::vector<uint64_t> lucky = players;
    for (size_t i = lucky.size(); i > 1; i--)
    {
        std::swap(lucky[i - 1], lucky[Random::Uint32(0, static_cast<uint32_t>(i - 1))]);
    }

    lucky.resize(std::min<size_t>(lucky.size(), m_settings->randomPlayers));
    for (uint64_t steamId : lucky)
    {
        for (uint32_t i = 0; i < m_settings->randomPlayerItems; i++)
        {
            ItemDesc desc;
            if (ServerDrops::MapItem(*m_itemSchema, *m_settings, info.map(), desc))
            {
                drops[steamId].push_back(std::move(desc));
            }
        }
    }

    for (auto &[steamId, list] : drops)
    {
        ServerPlayer *player = FindPlayer(steamId);
        if (!player || list.empty())
        {
            continue;
        }

        // inventory full = no drops (like real CS:GO)
        const size_t room = (player->inventory->ItemCount() < m_settings->maxItems)
            ? m_settings->maxItems - player->inventory->ItemCount()
            : 0;

        if (list.size() > room)
        {
            Platform::Print("{}: inventory full ({} items), {} drops lost\n", steamId, player->inventory->ItemCount(), list.size() - room);
            list.resize(room);
        }

        if (list.empty())
        {
            continue;
        }

        std::vector<uint64_t> itemIds;
        SendChanges(steamId, player->inventory->AddItems(std::move(list), itemIds));

        // this server's game announces drops
        for (uint64_t itemId : itemIds)
        {
            const Item *item = player->inventory->GetItem(itemId);
            if (!item)
            {
                continue;
            }

            CMsgGCCStrike15_v2_MatchEndRewardDropsNotification notification;
            item->ToEconItemPreviewDataBlock(*notification.mutable_iteminfo(), static_cast<uint32_t>(steamId));
            SendToOwnGame(GCMessageWrite{ k_EMsgGCCStrike15_v2_MatchEndRewardDropsNotification, notification });

            Platform::Print("Drop for {}: {} ({})\n", steamId, itemId, m_itemSchema->ItemName(item->DefIndex()));
        }
    }
}
