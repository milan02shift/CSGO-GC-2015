#pragma once

// Server inventory (csgo_gc/config.txt "inventory_mode" "1", dedicated server only):
// the server keeps one inventory per player in csgo_gc/players/<steam id 64>.txt. While the player
// is on the server his game shows that inventory instead of his own csgo_gc one; every inventory
// action of his game (equip, open case, name tag, sticker, delete, trade up) is done by the server.
// Settings: csgo_gc/server_inventory.txt (made by tools/gen_server_inventory2015.py).

#include "item.h"

class ItemSchema;

struct WeightedId
{
    uint32_t id;
    float weight;
};

struct ServerInventoryMapDrops
{
    std::string collection; // item_sets name, e.g. "set_dust_2"
    std::vector<WeightedId> souvenirs; // souvenir package def indexes of this map
};

struct ServerInventorySettings
{
    std::string playersFolder{ "csgo_gc/players" };
    size_t maxItems{ 1000 }; // like real CS:GO 2015 (more items = the game lags on every StatTrak kill)
    bool inventoryInGame{ true }; // ESC -> Inventory also while alive and in competitive

    // every player always has these (all keys, one name tag): never used up, can't be deleted or traded
    std::unordered_set<uint32_t> permanent;

    // end of the match
    uint32_t everyPlayerCases{ 2 };
    uint32_t everyPlayerStickers{ 2 };
    uint32_t randomPlayers{ 1 };
    uint32_t randomPlayerItems{ 1 };
    float souvenirChance{ 50.0f }; // percent: souvenir package instead of a collection skin

    std::vector<WeightedId> cases; // def index, weight
    std::vector<WeightedId> stickers; // sticker kit id, weight
    StringMap<ServerInventoryMapDrops> maps;

    bool Load(const char *path);
};

constexpr const char *ServerInventorySettingsPath = "csgo_gc/server_inventory.txt";

// server inventory item ids start here (the player's own csgo_gc inventory uses low ids from 1 up)
constexpr uint32_t ServerInventoryFirstLowItemId = 0x40000000;

namespace ServerDrops
{

// map name as the server reports it ("de_dust2", "workshop/123/de_dust2") -> "de_dust2"
std::string_view PlainMapName(std::string_view map);

bool Case(const ItemSchema &schema, const ServerInventorySettings &settings, ItemDesc &desc);
bool Sticker(const ItemSchema &schema, const ServerInventorySettings &settings, ItemDesc &desc);

// a collection skin or a souvenir package of the map, "Cannot Be Traded"
bool MapItem(const ItemSchema &schema, const ServerInventorySettings &settings, std::string_view map, ItemDesc &desc);

} // namespace ServerDrops
