#pragma once

#include "gc_const_csgo.h"
#include "inventory_editor.h"
#include "item.h"
#include "item_schema.h"

class CMsgApplySticker;
class CMsgSetItemPositions;
class CMsgItemAcknowledged;

class CMsgSOCacheSubscribed;
class CMsgSOMultipleObjects;
class CMsgSOSingleObject;

enum EGCItemCustomizationNotification : int;

class InventoryModify;
struct InventoryChangeMessages;
struct SOCacheMessages;

struct SOCacheState
{
    bool subscribed{};
    std::unordered_set<uint64_t> items;
};

// how an inventory behaves: the player's own csgo_gc/inventory.txt (client), or one kept
// by a game server for each player (server inventory_mode 1, csgo_gc/players/<steam id>.txt)
struct InventoryOptions
{
    std::string filePath{ "csgo_gc/inventory.txt" };

    bool editor{ true }; // websocket inventory editor (client only)
    bool iconCache{ true }; // remove the game's cached icon of a reused item id (client only)

    uint32_t firstLowItemId{ 0 }; // new items get low ids from here up (0 = right after the highest one)
    uint64_t firstVersion{ 1 }; // shared object cache version

    bool destroyUsedItems{ true }; // cases, keys, stickers, name tags are used up

    // never used up, can't be deleted (server inventory: keys + name tag every player always has)
    std::unordered_set<uint32_t> permanentDefIndexes;
};

class Inventory
{
public:
    Inventory(uint64_t steamId, ItemSchema &itemSchema, InventoryOptions options);
    ~Inventory();

    // called on client welcome
    void SetOldProtocol(bool oldProtocol) { m_oldProtocol = oldProtocol; }
    bool IsOldProtocol() const { return m_oldProtocol; }

    bool Update(InventoryChangeMessages &changeMessages);

    void BuildCacheSubscription(CMsgSOCacheSubscribed &message, int level, bool server);

    InventoryChangeMessages EquipItem(uint64_t itemId, uint32_t classId, uint32_t slotId);
    InventoryChangeMessages RemoveItem(uint64_t itemId);
    InventoryChangeMessages UseItem(uint64_t itemId);
    InventoryChangeMessages UnlockCrate(uint64_t crateId, uint64_t keyId);
    InventoryChangeMessages ApplySticker(const CMsgApplySticker &message);
    InventoryChangeMessages ScrapeSticker(const CMsgApplySticker &message);
    InventoryChangeMessages IncrementKillCountAttribute(uint64_t itemId, uint32_t amount);
    InventoryChangeMessages NameItem(uint64_t nameTagId, uint64_t itemId, std::string_view name);
    InventoryChangeMessages NameBaseItem(uint64_t nameTagId, uint32_t defIndex, std::string_view name);
    InventoryChangeMessages RemoveItemName(uint64_t itemId);
    InventoryChangeMessages CasketItemAdd(uint64_t casketId, uint64_t itemId);
    InventoryChangeMessages CasketItemExtract(uint64_t casketId, uint64_t itemId);

    // this build: storage unit contents reach the game only when it opens the unit (like the real GC)
    InventoryChangeMessages LoadCasketContents(uint64_t casketId);
    InventoryChangeMessages CraftItem(std::span<const uint64_t> inputItemIds, uint64_t &outputItemId);

    InventoryChangeMessages SetItemPositions(const CMsgSetItemPositions &message, std::vector<CMsgItemAcknowledged> &acknowledgements);
    InventoryChangeMessages PurchaseItems(const std::vector<uint32_t> &defIndexes, std::vector<uint64_t> &itemIds);

    // FIXME: unfuck this!!!
    void ResetGameServerCache()
    {
        m_gameServerCache.subscribed = false;
        m_gameServerCache.items.clear();
    }

    // the game shows another inventory (server inventory mode), stop sending it ours
    void ResetClientCache()
    {
        m_clientCache.subscribed = false;
        m_clientCache.items.clear();
    }

    // server inventory: drops, permanent items
    InventoryChangeMessages AddItems(std::vector<ItemDesc> &&descs, std::vector<uint64_t> &itemIds);
    void AddMissingPermanentItems();
    size_t ItemCount() const { return m_items.size(); }
    const Item *GetItem(uint64_t itemId) const;
    bool IsPermanent(const Item &item) const;
    bool CanDelete(uint64_t itemId) const;
    uint32_t AccountIdPublic() const { return AccountId(); }
    uint64_t SteamId() const { return m_steamId; }
    const ItemSchema &Schema() const { return m_itemSchema; }

    // the game ignores nothing by version, but keep versions going up when another inventory was shown
    uint64_t Version() const { return m_version; }
    void SetVersionAtLeast(uint64_t version);

    // write now (server: before the player's inventory is unloaded)
    void Save() const { WriteToFile(); }

private:
    // true if using the item uses it up (not a permanent item, and items get used up at all)
    bool UsesUp(const Item *item) const;
    uint32_t AccountId() const;

    // increment version, build messages for the game, send changes to editor and write to file
    InventoryChangeMessages FinishChanges(
        InventoryModify &modify,
        std::optional<EGCItemCustomizationNotification> customizationType = std::nullopt,
        std::initializer_list<uint64_t> customizationItemIds = {});

    void BuildSOCacheMessages(
        const InventoryModify &modify,
        SOCacheState &state,
        SOCacheMessages &messages,
        bool server);

    // allocates an unique low item id
    // pass zero as lowItemId if you don't want a specific one
    uint32_t GetLowItemId(uint32_t lowItemId);

    // used to create items from inventory.txt
    void CreateItem(uint32_t lowId, const KeyValue &kv);

    // used to create items at runtime
    Item &CreateItem(InventoryModify &modify, ItemDesc &&desc);

    // find an existing item by id, returns nullptr if not found
    Item *FindItem(uint64_t itemId);

    void ReadFromFile();
    void WriteToFile() const;

    bool EquipItem(InventoryModify &modify, uint64_t itemId, uint32_t classId, uint32_t slotId);
    bool UnequipItem(InventoryModify &modify, uint64_t itemId);
    void UnequipItem(InventoryModify &modify, uint32_t classId, uint32_t slotId);

    bool DestroyItemById(InventoryModify &modify, uint64_t itemId);
    void DestroyItem(InventoryModify &modify, Item *item);

    // helpers for serializing items to CMsgSOMultipleObjects and CMsgSOSingleObject
    void AddToMultipleObjects(CMsgSOMultipleObjects &message, SOTypeId type, const google::protobuf::MessageLite &object);
    void ToSingleObject(CMsgSOSingleObject &message, SOTypeId type, const google::protobuf::MessageLite &object);

    void SendFullInventoryToEditor();
    void SendChangesToEditor(const InventoryModify &modify);

    void RemoveCachedIcon(uint32_t lowId);

    const uint64_t m_steamId;
    ItemSchema &m_itemSchema;
    const InventoryOptions m_options;
    bool m_oldProtocol{ false };
    uint32_t m_lastLowItemId{};
    uint64_t m_version{ 1 };
    std::unordered_map<uint64_t, Item> m_items;
    std::vector<DefaultEquip> m_defaultEquips;

    SOCacheState m_clientCache;
    SOCacheState m_gameServerCache;

    std::unique_ptr<InventoryEditor> m_editor; // null when InventoryOptions::editor is off

    // stupid hack since we don't want to show casketed items in the editor
    std::unordered_set<uint32_t> m_editorVisibleItems;

    int m_iconCacheVersion{ -1 };
};
