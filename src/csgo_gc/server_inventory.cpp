#include "stdafx.h"
#include "server_inventory.h"
#include "config.h"
#include "item_schema.h"
#include "keyvalue.h"
#include "random.h"

static void ReadWeightedIds(const KeyValue *key, std::vector<WeightedId> &out)
{
    out.clear();
    if (!key)
    {
        return;
    }

    for (const KeyValue &entry : key->Subkeys())
    {
        uint32_t id = 0;
        float weight = FromString<float>(entry.String()); // 1 argument version: libc++ has no float from_chars
        if (!FromString(entry.Name(), id) || !id || weight <= 0)
        {
            Platform::Print("server_inventory: bad entry \"{}\" \"{}\", ignored\n", entry.Name(), entry.String());
            continue;
        }

        out.push_back({ id, weight });
    }
}

bool ServerInventorySettings::Load(const char *path)
{
    KeyValueRead read{ path };
    if (!read.Good())
    {
        Platform::Print("server_inventory: could not read {}, using defaults (no drops)\n", path);
        return false;
    }

    // the file is "server_inventory" { ... } (also read without that outer block)
    const KeyValue *outer = read.Root().GetSubkey("server_inventory");
    const KeyValue &root = outer ? *outer : read.Root();

    playersFolder = root.GetString("players_folder", playersFolder);
    maxItems = root.GetNumber<uint32_t>("max_items", static_cast<uint32_t>(maxItems));
    inventoryInGame = root.GetNumber<int>("inventory_in_game", inventoryInGame ? 1 : 0) != 0;

    permanent.clear();
    if (const KeyValue *permanentKey = root.GetSubkey("permanent"))
    {
        for (const KeyValue &entry : permanentKey->Subkeys())
        {
            uint32_t defIndex = 0;
            if (FromString(entry.Name(), defIndex) && defIndex)
            {
                permanent.insert(defIndex);
            }
        }
    }

    if (const KeyValue *matchEnd = root.GetSubkey("match_end"))
    {
        if (const KeyValue *every = matchEnd->GetSubkey("every_player"))
        {
            everyPlayerCases = every->GetNumber<uint32_t>("cases", everyPlayerCases);
            everyPlayerStickers = every->GetNumber<uint32_t>("stickers", everyPlayerStickers);
        }

        if (const KeyValue *random = matchEnd->GetSubkey("random_players"))
        {
            randomPlayers = random->GetNumber<uint32_t>("players", randomPlayers);
            randomPlayerItems = random->GetNumber<uint32_t>("items", randomPlayerItems);
            souvenirChance = random->GetNumber<float>("souvenir_chance", souvenirChance);
        }
    }

    ReadWeightedIds(root.GetSubkey("cases"), cases);
    ReadWeightedIds(root.GetSubkey("stickers"), stickers);

    maps.clear();
    if (const KeyValue *mapsKey = root.GetSubkey("maps"))
    {
        for (const KeyValue &mapKey : mapsKey->Subkeys())
        {
            ServerInventoryMapDrops drops;
            drops.collection = mapKey.GetString("collection");
            ReadWeightedIds(mapKey.GetSubkey("souvenirs"), drops.souvenirs);
            maps.try_emplace(std::string{ mapKey.Name() }, std::move(drops));
        }
    }

    Platform::Print("server_inventory: {} permanent, {} cases, {} stickers, {} maps, max {} items\n",
        permanent.size(), cases.size(), stickers.size(), maps.size(), maxItems);

    return true;
}

namespace ServerDrops
{

std::string_view PlainMapName(std::string_view map)
{
    size_t slash = map.find_last_of("/\\");
    if (slash != std::string_view::npos)
    {
        map.remove_prefix(slash + 1);
    }

    return map;
}

static const WeightedId *PickWeighted(const std::vector<WeightedId> &list)
{
    float total = 0;
    for (const WeightedId &entry : list)
    {
        total += entry.weight;
    }

    if (list.empty() || total <= 0)
    {
        return nullptr;
    }

    float roll = Random::Float(0.0f, total);
    for (const WeightedId &entry : list)
    {
        if (roll < entry.weight)
        {
            return &entry;
        }

        roll -= entry.weight;
    }

    return &list.back();
}

bool Case(const ItemSchema &schema, const ServerInventorySettings &settings, ItemDesc &desc)
{
    const WeightedId *pick = PickWeighted(settings.cases);
    if (!pick || !schema.HasItem(ToEnum<ItemDefIndex>(pick->id)))
    {
        return false;
    }

    desc = {};
    return schema.GetItemDesc(ToEnum<ItemDefIndex>(pick->id), ItemOriginDropped, UnacknowledgedDropped, desc);
}

bool Sticker(const ItemSchema &schema, const ServerInventorySettings &settings, ItemDesc &desc)
{
    const WeightedId *pick = PickWeighted(settings.stickers);
    if (!pick)
    {
        return false;
    }

    desc = {};
    if (!schema.GetItemDesc(ItemDefIndex::Sticker, ItemOriginDropped, UnacknowledgedDropped, desc))
    {
        return false;
    }

    desc.attributes.emplace_back(AttributeDefIndex::StickerId0, pick->id);

    Rarity rarity;
    if (schema.GetStickerKitRarity(pick->id, rarity))
    {
        desc.rarity = rarity;
    }

    return true;
}

// one skin of the collection, grade odds like a case
static bool CollectionSkin(const ItemSchema &schema, const ItemSet &set, ItemDesc &desc)
{
    if (set.items.empty())
    {
        return false;
    }

    // a grade is picked with the case odds (config rarity_weights), then one item of that grade:
    // each item gets its grade's weight / items of that grade
    std::unordered_map<Rarity, uint32_t> counts;
    for (const LootListItem &item : set.items)
    {
        counts[item.CaseRarity()]++;
    }

    float groupTotal = 0;
    for (const auto &[rarity, count] : counts)
    {
        groupTotal += GetConfig().GetRarityWeight(rarity);
    }

    const LootListItem *selected = &set.items.front();
    if (groupTotal > 0)
    {
        float roll = Random::Float(0.0f, groupTotal);
        for (const LootListItem &item : set.items)
        {
            float share = GetConfig().GetRarityWeight(item.CaseRarity()) / counts[item.CaseRarity()];
            selected = &item;
            if (roll < share)
            {
                break;
            }

            roll -= share;
        }
    }

    desc = {};
    return schema.ItemDescForLootListItem(*selected, false, ItemOriginDropped, UnacknowledgedDropped, desc);
}

bool MapItem(const ItemSchema &schema, const ServerInventorySettings &settings, std::string_view map, ItemDesc &desc)
{
    // a map that is not listed uses the "default" entry (if there is one)
    auto it = settings.maps.find(PlainMapName(map));
    if (it == settings.maps.end())
    {
        it = settings.maps.find(std::string_view{ "default" });
        if (it == settings.maps.end())
        {
            return false;
        }
    }

    const ServerInventoryMapDrops &drops = it->second;
    const ItemSet *set = drops.collection.empty() ? nullptr : schema.ItemSetByName(drops.collection);
    const bool canSouvenir = !drops.souvenirs.empty();

    bool souvenir = canSouvenir;
    if (canSouvenir && set)
    {
        souvenir = Random::Float(0.0f, 100.0f) < settings.souvenirChance;
    }

    bool made = false;
    if (souvenir)
    {
        const WeightedId *pick = PickWeighted(drops.souvenirs);
        desc = {};
        made = pick && schema.HasItem(ToEnum<ItemDefIndex>(pick->id))
            && schema.GetItemDesc(ToEnum<ItemDefIndex>(pick->id), ItemOriginDropped, UnacknowledgedDropped, desc);
    }
    else if (set)
    {
        made = CollectionSkin(schema, *set, desc);
    }

    if (made)
    {
        desc.attributes.emplace_back(AttributeDefIndex::CannotTrade, 1u);
    }

    return made;
}

} // namespace ServerDrops
