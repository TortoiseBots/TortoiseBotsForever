// The pool's per-bot value store (RandomBotFacade: runtime/PlayerbotRuntimeFacade.cpp). In memory only, keyed by
// character guid and a name, with an integer, a short data string and an optional expiry. World and map threads both
// read it (travel, item usage, trade), so one mutex guards it.
//
// The lifetime rule is the legacy one: SetValue's validIn is seconds (0 or negative = no expiry), an expired row answers
// its null value, and the store resets with the world process. Consumers that must survive a restart derive their own
// persisted fact (the gear gate uses characters.totaltime, for example).
//
// Built only with TORTOISEBOTS_SLICE1 (CMakeLists.txt): the legacy consumers exist only in that build.

#include "host/TbCoreGlue.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1

#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/RandomBotFacade.h"

#include <ctime>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>

namespace
{
struct StoredValue
{
    uint32 value = 0;
    std::string data;
    int32 validIn = -1;
    std::time_t expiresAt = 0;
};

std::mutex& ValuesMutex()
{
    static std::mutex mutex;
    return mutex;
}

std::unordered_map<std::string, StoredValue>& Values()
{
    static std::unordered_map<std::string, StoredValue> values;
    return values;
}

// The trade discount is per (bot, player) pair, and both are characters: their 32-bit guids pack into one key.
std::unordered_map<uint64, uint32>& TradeDiscounts()
{
    static std::unordered_map<uint64, uint32> discounts;
    return discounts;
}

std::string ValueKey(uint32 guid, std::string const& name)
{
    return std::to_string(guid) + "\n" + name;
}

uint64 TradeKey(Player* bot, Player* master)
{
    return (uint64(bot->GetGUID().GetCounter()) << 32) | master->GetGUID().GetCounter();
}

bool Expired(StoredValue const& value, std::time_t now)
{
    return value.expiresAt && now >= value.expiresAt;
}
} // namespace

bool RandomBotFacade::IsPinnedBot(uint32 guidLow)
{
    std::string name;
    if (!sCharacterCache->GetCharacterNameByGuid(ObjectGuid::Create<HighGuid::Player>(guidLow), name))
        return false;

    for (std::string pinned : sPlayerbotAIConfig.pinnedBotNames)
    {
        if (!normalizePlayerName(pinned) || !normalizePlayerName(name))
            continue;
        if (pinned == name)
            return true;
    }
    return false;
}

uint32 RandomBotFacade::GetValue(uint32 guid, std::string type)
{
    std::lock_guard<std::mutex> lock(ValuesMutex());
    auto it = Values().find(ValueKey(guid, type));
    if (it == Values().end())
        return 0;
    if (Expired(it->second, std::time(nullptr)))
    {
        Values().erase(it);
        return 0;
    }
    return it->second.value;
}

uint32 RandomBotFacade::GetValue(Player* bot, std::string type)
{
    return bot ? GetValue(bot->GetGUID().GetCounter(), std::move(type)) : 0;
}

int32 RandomBotFacade::GetValueValidTime(uint32 guid, std::string event)
{
    std::lock_guard<std::mutex> lock(ValuesMutex());
    auto it = Values().find(ValueKey(guid, event));
    if (it == Values().end())
        return 0;
    if (!it->second.expiresAt)
        return it->second.validIn;
    std::time_t const remaining = it->second.expiresAt - std::time(nullptr);
    if (remaining <= 0)
    {
        Values().erase(it);
        return 0;
    }
    return static_cast<int32>(remaining);
}

std::string RandomBotFacade::GetData(uint32 guid, std::string type)
{
    std::lock_guard<std::mutex> lock(ValuesMutex());
    auto it = Values().find(ValueKey(guid, type));
    if (it == Values().end())
        return {};
    if (Expired(it->second, std::time(nullptr)))
    {
        Values().erase(it);
        return {};
    }
    return it->second.data;
}

void RandomBotFacade::SetValue(uint32 guid, std::string type, uint32 value, std::string data, int32 validIn)
{
    std::lock_guard<std::mutex> lock(ValuesMutex());
    std::time_t const expiresAt = validIn > 0 ? std::time(nullptr) + validIn : 0;
    Values()[ValueKey(guid, type)] = StoredValue{ value, std::move(data), validIn, expiresAt };
}

void RandomBotFacade::SetValue(Player* bot, std::string type, uint32 value, std::string data, int32 validIn)
{
    if (bot)
        SetValue(bot->GetGUID().GetCounter(), std::move(type), value, std::move(data), validIn);
}

double RandomBotFacade::GetBuyMultiplier(Player* bot)
{
    if (!bot)
        return 1.0;

    uint32 value = GetValue(bot, "buymultiplier");
    if (!value)
    {
        value = urand(50, 120);
        SetValue(bot, "buymultiplier", value, {},
            static_cast<int32>(sPlayerbotAIConfig.maxRandomBotsPriceChangeInterval));
    }
    return static_cast<double>(value) / 100.0;
}

double RandomBotFacade::GetSellMultiplier(Player* bot)
{
    if (!bot)
        return 1.0;

    uint32 value = GetValue(bot, "sellmultiplier");
    if (!value)
    {
        value = urand(80, 250);
        SetValue(bot, "sellmultiplier", value, {},
            static_cast<int32>(sPlayerbotAIConfig.maxRandomBotsPriceChangeInterval));
    }
    return static_cast<double>(value) / 100.0;
}

uint32 RandomBotFacade::GetTradeDiscount(Player* bot, Player* master)
{
    if (!bot || !master)
        return 0;

    std::lock_guard<std::mutex> lock(ValuesMutex());
    auto it = TradeDiscounts().find(TradeKey(bot, master));
    return it == TradeDiscounts().end() ? 0 : it->second;
}

void RandomBotFacade::SetTradeDiscount(Player* bot, Player* master, uint32 value)
{
    if (!bot || !master)
        return;

    std::lock_guard<std::mutex> lock(ValuesMutex());
    TradeDiscounts()[TradeKey(bot, master)] = value;
}

void RandomBotFacade::AddTradeDiscount(Player* bot, Player* master, int32 value)
{
    uint32 const current = GetTradeDiscount(bot, master);
    SetTradeDiscount(bot, master, value < 0 && current < static_cast<uint32>(-value)
        ? 0
        : static_cast<uint32>(static_cast<int64>(current) + value));
}

#endif
