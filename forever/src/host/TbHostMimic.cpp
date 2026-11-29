// The host half of the mimic consumable action (host/TbHostMimic.h): the item-use hook, the per-master record, and
// the world-thread poll the engine's "master use item" row calls.
#include "host/TbHostMimic.h"

#include "TbBotMgr.h"
#include "runtime/policy/provision/MimicConsumablePolicy.h"

#include "Item.h"
#include "ScriptMgr.h"

#include <chrono>
#include <map>
#include <mutex>

namespace tbhost
{
namespace mimic
{
namespace
{
using Key = uint32;

// A use older than this is not mimicked: the bot was out of range, on another map or out of combat
// when the master used it, and a later arrival must not replay it.
constexpr std::chrono::seconds UseFreshness(5);

Key KeyOf(ObjectGuid guid) { return Key(guid.GetCounter()); }

struct Record
{
    uint32 itemEntry = 0;
    uint64 serial = 0;
    std::chrono::steady_clock::time_point at;
};

std::mutex& Lock()
{
    static std::mutex mutex;
    return mutex;
}

// The latest use of each master; the serial tells the bots which use they already took.
std::map<Key, Record>& Uses()
{
    static std::map<Key, Record> uses;
    return uses;
}

// The last serial each bot took.
std::map<Key, uint64>& Taken()
{
    static std::map<Key, uint64> taken;
    return taken;
}

uint64& NextSerial()
{
    static uint64 serial = 0;
    return serial;
}

class MasterUseScript : public PlayerScript
{
public:
    MasterUseScript() : PlayerScript("tortoisebots_master_use") {}

    // The hook runs before the item's own spell, so the item still exists here. Taking the entry, not the
    // item, is what survives the item's consumption before the bot's next tick.
    bool OnItemUse(Player* player, Item* item, SpellCastTargets const& /*targets*/, ObjectGuid /*castId*/) override
    {
        NoteMasterItemUse(player, item);
        return false;   // never claim the use: the master's item and its spell run as normal
    }
};
}

void NoteMasterItemUse(Player* master, Item* item)
{
    if (!master || !item)
        return;

    uint32 const itemEntry = item->GetEntry();
    if (TortoiseBots::PurposeForMasterItem(itemEntry) == TortoiseBots::MimicPurpose::NONE)
        return;

    std::lock_guard<std::mutex> guard(Lock());
    Record& record = Uses()[KeyOf(master->GetGUID())];
    record.itemEntry = itemEntry;
    record.serial = ++NextSerial();
    record.at = std::chrono::steady_clock::now();
}

ObjectGuid MasterOf(ObjectGuid bot)
{
    return TortoiseBots::BotMgr::Instance().MasterOf(bot);
}

bool TakeMasterUse(ObjectGuid bot, uint32& itemEntry)
{
    ObjectGuid const master = MasterOf(bot);
    if (master.IsEmpty())
        return false;

    std::lock_guard<std::mutex> guard(Lock());
    auto use = Uses().find(KeyOf(master));
    if (use == Uses().end())
        return false;
    if (std::chrono::steady_clock::now() - use->second.at > UseFreshness)
        return false;

    uint64& seen = Taken()[KeyOf(bot)];
    if (use->second.serial <= seen)
        return false;

    seen = use->second.serial;
    itemEntry = use->second.itemEntry;
    return true;
}

void RegisterScripts()
{
    new MasterUseScript();
}
}
}
