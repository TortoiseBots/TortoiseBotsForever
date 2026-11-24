// The resistance-gear swap around the raid pull (issue #20 round 1): see host/TbResistGear.h.
//
// Nothing here creates, sells or destroys an item: `Apply` and `Restore` both move pieces with the core's
// Player::SwapItem (in place: the piece leaving the slot lands in the bag slot the incoming one came from), so the
// bags' free space does not matter and the player's kit survives a hold untouched.
//
// Compiled with and without TORTOISEBOTS_SLICE1: the config, the entry index, the holds and `Holding` answer in both
// builds (the auto-equip gate asks `Holding`), while the tank/pin questions need the engine's role rules and are
// asked only in the engine build.
#include "host/TbResistGear.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
#include "compat/botpch_forever.h"   // the core headers, then the shim: every core include after this one is a no-op
#endif

#include "Bag.h"
#include "Config.h"
#include "Group.h"
#include "Item.h"
#include "Log.h"
#include "Map.h"
#include "ObjectGuid.h"
#include "Player.h"

#include "compat/TbItemPrototype.h"
#include "compat/TbSpellEntry.h"
#include "host/data/TbResistData.gen.h"
#include "TbBotMgr.h"
#include "ai/playerbot/policy/raid/ResistGearPolicy.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
#include "playerbot/PlayerbotAI.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/values/ItemUsageValue.h"
#include "PlayerbotAIStorage.h"
#endif

#include <algorithm>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace TortoiseBots
{
namespace resistgear
{
namespace
{
// Logging goes straight to the core's logger: in the engine build the compat shim has already replaced the legacy `sLog`
// with its printf proxy, so the TC_LOG_ macros do not compile there (host/TbEngineBrain.cpp, same reason), and this file
// is compiled with and without the engine.
template <typename... Args>
void LogAt(char const* logger, LogLevel level, fmt::format_string<Args...> message, Args&&... args)
{
    Log::instance()->OutMessage(logger, level, message, std::forward<Args>(args)...);
}

struct Config
{
    bool enabled = false;
    uint32 range = 60;
    uint32 releaseSeconds = 15;
};
Config config;

// One piece this module put on, and the bot's own piece it replaced (an empty guid for a slot that was empty).
struct HeldPiece
{
    uint8 slot;
    ObjectGuid own;
    ObjectGuid resist;
};

// What a bot is holding: the school and the pieces to put back.
struct Hold
{
    int school = 0;
    std::vector<HeldPiece> pieces;
};

std::map<ObjectGuid, Hold> holds;

// The boss entry -> school index (BuildIndex) and whether it was built.
std::unordered_map<uint32, int> schoolByEntry;
bool indexBuilt = false;

int32 SchoolResistance(Item* item, int school)
{
    if (!item)
        return 0;
    ItemPrototype const* proto = tbcompat::ItemProto(item->GetEntry());
    if (!proto)
        return 0;
    switch (school)
    {
        case 1: return proto->HolyRes;
        case 2: return proto->FireRes;
        case 3: return proto->NatureRes;
        case 4: return proto->FrostRes;
        case 5: return proto->ShadowRes;
        case 6: return proto->ArcaneRes;
        default: return 0;
    }
}

// The equipment position of a slot (bag 0 = the equipment the player wears).
uint16 EquipPos(uint8 slot)
{
    return uint16(INVENTORY_SLOT_BAG_0) << 8 | uint16(slot);
}

// The first empty bag position (a backpack row, then the four worn bags): where a resist piece goes back when the slot it
// filled was empty before the swap, so nothing has to be recorded beyond the held tuple the spec names.
bool FindFreeBagPos(Player* bot, uint16& out)
{
    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
        if (!bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot))
        {
            out = uint16(INVENTORY_SLOT_BAG_0) << 8 | uint16(slot);
            return true;
        }
    for (uint8 bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
    {
        Bag* bag = bot->GetBagByPos(bagSlot);
        if (!bag)
            continue;
        for (uint32 slot = 0; slot < bag->GetBagSize(); ++slot)
            if (!bag->GetItemByPos(uint8(slot)))
            {
                out = uint16(bagSlot) << 8 | uint16(slot);
                return true;
            }
    }
    return false;
}

// Every item in the bot's bags: the backpack rows, then the four worn bags. The bank, the keyring, a trade and the
// child-equipment slots are not "in the bags" for a swap (the same set `.tb removeitem` walks).
template<typename Fn>
void ForEachBagItem(Player* bot, Fn&& fn)
{
    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < INVENTORY_SLOT_ITEM_END; ++slot)
        fn(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
    for (uint8 bagSlot = INVENTORY_SLOT_BAG_START; bagSlot < INVENTORY_SLOT_BAG_END; ++bagSlot)
    {
        Bag* bag = bot->GetBagByPos(bagSlot);
        if (!bag)
            continue;
        for (uint32 slot = 0; slot < bag->GetBagSize(); ++slot)
            fn(bag->GetItemByPos(slot));
    }
}

// The bot is in a group that holds a REAL player (a bot-only raid is not the case this feature is for).
bool GroupHasRealPlayer(Player* bot)
{
    Group* group = bot->GetGroup();
    if (!group)
        return false;
    // A member that is not a host bot is a real player (it stays one while offline: the slot's guid is enough).
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
        if (slot.guid != bot->GetGUID() && !BotMgr::Instance().IsBot(slot.guid))
            return true;
    return false;
}

// A worn piece the bot's keep/equip order pins stays: the ForceItemUsage value is the same one ItemUsageValue reads
// for an item (FORCE_USAGE_KEEP = "keep", FORCE_USAGE_EQUIP = "equip"). Without an engine there are no orders.
bool IsPinned(Player* bot, uint32 itemId)
{
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
    PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot);
    if (!ai)
        return false;
    AiObjectContext* context = ai->GetAiObjectContext();
    if (!context || !context->HasValue("force item usage", int32(itemId)))
        return false;
    ai::ForceItemUsage const usage = context->GetValue<ai::ForceItemUsage>("force item usage", int32(itemId))->Get();
    return usage == ai::ForceItemUsage::FORCE_USAGE_KEEP || usage == ai::ForceItemUsage::FORCE_USAGE_EQUIP;
#else
    (void)bot;
    (void)itemId;
    return false;
#endif
}

// The tank question is the engine's (PlayerbotAI::IsTank: the role rules of the role system). Without the engine
// nobody can tell, and the armour slots are the ones with something to lose: answer "tank" so nothing is taken off.
bool IsTank(Player* bot)
{
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
    return PlayerbotAI::IsTank(bot);
#else
    (void)bot;
    return true;
#endif
}
} // namespace

void LoadConfig()
{
    config.enabled = sConfigMgr->GetIntDefault("TortoiseBots.RaidResistGear.Enable", 0) != 0;
    config.range = uint32(std::clamp<int32>(sConfigMgr->GetIntDefault("TortoiseBots.RaidResistGear.Range", 60), 5, 200));
    config.releaseSeconds = uint32(std::clamp<int32>(sConfigMgr->GetIntDefault("TortoiseBots.RaidResistGear.ReleaseSeconds", 15), 0, 600));
    // The index depends only on the data file, never on a config value: a reload does not rebuild it.
}

bool Enabled()
{
    return config.enabled;
}

uint32 Range()
{
    return config.range;
}

uint32 ReleaseSeconds()
{
    return config.releaseSeconds;
}

void BuildIndex()
{
    schoolByEntry.clear();
    indexBuilt = false;
    // The rows are checked against the spell mirror, which answers nothing until its store is ready and builds nothing
    // while the module is off. Leave the index unbuilt then: SchoolFor tries again once the mirror answers (a world that
    // started with TortoiseBots.Enable = 0 must not cache an empty table for good).
    if (tbcompat::MaxSpellId() == 0)
    {
        LogAt("server.loading", LOG_LEVEL_INFO, "TortoiseBots: resist gear index left unbuilt (the spell store is not ready); the first lookup builds it");
        return;
    }
    for (size_t i = 0; i < tbdata::resist::kResistRowCount; ++i)
    {
        tbdata::resist::BossResistRow const& row = tbdata::resist::kBossResist[i];
        SpellEntry const* spell = tbcompat::SpellProto(row.evidenceSpell);
        if (!spell)
        {
            LogAt("server.loading", LOG_LEVEL_WARN, "TortoiseBots: resist gear row {} ({}) dropped: evidence spell {} is not in the spell store", row.entry, row.name, row.evidenceSpell);
            continue;
        }
        if (spell->School != row.school)
        {
            LogAt("server.loading", LOG_LEVEL_WARN, "TortoiseBots: resist gear row {} ({}) dropped: evidence spell {} is school {}, the row says {}", row.entry, row.name, row.evidenceSpell, spell->School, int(row.school));
            continue;
        }
        if (row.school < 1 || row.school > 6)
        {
            LogAt("server.loading", LOG_LEVEL_WARN, "TortoiseBots: resist gear row {} ({}) dropped: school {} is not a spell school", row.entry, row.name, int(row.school));
            continue;
        }
        schoolByEntry[row.entry] = row.school;
    }
    indexBuilt = true;
    LogAt("server.loading", LOG_LEVEL_INFO, "TortoiseBots: resist gear index built ({} bosses of {} rows, range {} yd, release {} s)", schoolByEntry.size(), tbdata::resist::kResistRowCount, config.range, config.releaseSeconds);
}

int SchoolFor(uint32 entry)
{
    if (!indexBuilt)
    {
        // BuildIndex compares every row with the spell mirror, which answers nothing until its store is ready (and nothing
        // is built while the module is off: TortoiseBots.Enable read at boot). A world started with the module off would
        // otherwise cache an empty index for good, so the index waits for the mirror; MaxSpellId is that readiness probe.
        if (tbcompat::MaxSpellId() == 0)
            return 0;
        BuildIndex();
    }
    auto const it = schoolByEntry.find(entry);
    return it == schoolByEntry.end() ? 0 : it->second;
}

char const* SchoolWord(int school)
{
    switch (school)
    {
        case 1: return "holy";
        case 2: return "fire";
        case 3: return "nature";
        case 4: return "frost";
        case 5: return "shadow";
        case 6: return "arcane";
        default: return "";
    }
}

bool Apply(Player* bot, int school)
{
    if (!config.enabled || !bot || school < 1 || school > 6)
        return false;
    if (!bot->IsAlive() || bot->IsInCombat() || Holding(bot))
        return false;
    if (!bot->GetMap() || !bot->GetMap()->IsRaid())
        return false;
    if (!BotMgr::Instance().IsBot(bot->GetGUID()) || !GroupHasRealPlayer(bot))
        return false;

    bool const tank = IsTank(bot);

    // The plans carry a 64-bit identity per piece (the pure policy is core-free and must not see an ObjectGuid); these two
    // maps are that identity, for this call only: a guid is one token however many slots it may fill (a ring is listed for
    // both fingers), so the plan can never use one piece twice.
    std::map<ObjectGuid, uint64> tokenOf;
    std::map<uint64, ObjectGuid> guidOf;
    uint64 nextToken = 0;
    auto token = [&](ObjectGuid const& guid) -> uint64
    {
        auto const it = tokenOf.find(guid);
        if (it != tokenOf.end())
            return it->second;
        uint64 const value = ++nextToken;
        tokenOf.emplace(guid, value);
        guidOf.emplace(value, guid);
        return value;
    };

    std::vector<ai::Piece> worn;
    for (uint8 slot = EQUIPMENT_SLOT_START; slot < EQUIPMENT_SLOT_END; ++slot)
    {
        Item* item = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot);
        if (!item)
            continue;
        ai::Piece piece;
        piece.guid = token(item->GetGUID());
        piece.slot = slot;
        piece.res = SchoolResistance(item, school);
        piece.pinned = IsPinned(bot, item->GetEntry());
        worn.push_back(piece);
    }

    std::vector<ai::Piece> bag;
    ForEachBagItem(bot,
        [&](Item* item)
        {
            if (!item)
                return;
            int32 const res = SchoolResistance(item, school);
            if (res <= 0)
                return;
            // The slots this item may fill: the core's own answer, plus the other finger for a ring (a ring fits
            // either hand and the plan must be able to use two of them).
            std::vector<uint8> slots;
            uint8 const primary = bot->FindEquipSlot(item, NULL_SLOT, true);
            if (primary < EQUIPMENT_SLOT_END)
                slots.push_back(primary);
            if (item->GetTemplate() && item->GetTemplate()->GetInventoryType() == INVTYPE_FINGER)
                for (uint8 finger : { ai::kSlotFinger1, ai::kSlotFinger2 })
                    if (std::find(slots.begin(), slots.end(), finger) == slots.end())
                        slots.push_back(finger);
            for (uint8 slot : slots)
            {
                if (!ai::SlotAllowed(slot, tank))
                    continue;
                // The core's check for THIS bot in THAT slot, with the worn piece still in place (swap = true).
                uint16 dest = 0;
                if (bot->CanEquipItem(slot, dest, item, true) != EQUIP_ERR_OK)
                    continue;
                ai::Piece piece;
                piece.guid = token(item->GetGUID());
                piece.slot = slot;
                piece.res = res;
                bag.push_back(piece);
            }
        });

    std::vector<ai::Swap> const swaps = ai::PlanSwaps(school, tank, worn, bag);
    if (swaps.empty())
        return false;

    Hold hold;
    hold.school = school;
    for (ai::Swap const& swap : swaps)
    {
        auto const resistIt = guidOf.find(swap.resistGuid);
        if (resistIt == guidOf.end())
            continue;
        ObjectGuid const& resistGuid = resistIt->second;
        Item* resist = bot->GetItemByGuid(resistGuid);
        if (!resist)
            continue;
        uint16 const src = resist->GetPos();
        uint16 const dst = EquipPos(swap.slot);
        if (src == dst)
            continue;
        bot->SwapItem(src, dst);
        Item* now = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, swap.slot);
        if (!now || now->GetGUID() != resistGuid)
        {
            LogAt("tortoisebots", LOG_LEVEL_WARN, "TortoiseBots resist gear: {}: the core refused to swap a {} piece into slot {}", bot->GetName(), SchoolWord(school), uint32(swap.slot));
            continue;
        }
        ObjectGuid own;
        if (swap.wornGuid != 0)
        {
            auto const ownIt = guidOf.find(swap.wornGuid);
            if (ownIt != guidOf.end())
                own = ownIt->second;
        }
        hold.pieces.push_back(HeldPiece{ swap.slot, own, resistGuid });
    }
    if (hold.pieces.empty())
        return false;

    uint32 const pieces = uint32(hold.pieces.size());
    LogAt("tortoisebots", LOG_LEVEL_INFO, "TortoiseBots resist gear: {} put on {} {} piece(s)", bot->GetName(), pieces, SchoolWord(school));
    holds.emplace(bot->GetGUID(), Hold{ school, std::move(hold.pieces) });
    return true;
}

bool Restore(Player* bot, char const* why)
{
    if (!bot)
        return false;
    auto const it = holds.find(bot->GetGUID());
    if (it == holds.end())
        return false;
    Hold hold = std::move(it->second);
    holds.erase(it);

    uint32 const pieces = uint32(hold.pieces.size());
    if (!bot->IsAlive())
    {
        LogAt("tortoisebots", LOG_LEVEL_WARN, "TortoiseBots resist gear: {} could not put its own pieces back ({}): it is dead, {} piece(s) stay on", bot->GetName(), why ? why : "restore", pieces);
        return false;
    }

    uint32 restored = 0;
    for (HeldPiece const& piece : hold.pieces)
    {
        Item* worn = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, piece.slot);
        if (!worn || worn->GetGUID() != piece.resist)
        {
            LogAt("tortoisebots", LOG_LEVEL_WARN, "TortoiseBots resist gear: {} slot {} no longer holds the resist piece ({}); that piece stays as it is", bot->GetName(), uint32(piece.slot), why ? why : "restore");
            continue;
        }
        if (piece.own.IsEmpty())
        {
            // The slot was empty when the set went on: the resist piece comes off into the first free bag position (the
            // bag slot it came from was freed by the swap and is normally still free).
            uint16 freePos = 0;
            if (!FindFreeBagPos(bot, freePos))
            {
                LogAt("tortoisebots", LOG_LEVEL_WARN, "TortoiseBots resist gear: {} has no free bag slot to take the resist piece off slot {} ({}); it stays on", bot->GetName(), uint32(piece.slot), why ? why : "restore");
                continue;
            }
            bot->SwapItem(EquipPos(piece.slot), freePos);
            if (!bot->GetItemByPos(INVENTORY_SLOT_BAG_0, piece.slot))
                ++restored;
            else
                LogAt("tortoisebots", LOG_LEVEL_WARN, "TortoiseBots resist gear: {}: the core refused to take the resist piece off slot {} ({})", bot->GetName(), uint32(piece.slot), why ? why : "restore");
            continue;
        }
        Item* own = bot->GetItemByGuid(piece.own);
        if (!own)
        {
            LogAt("tortoisebots", LOG_LEVEL_WARN, "TortoiseBots resist gear: {}'s own piece of slot {} is no longer in the bags ({}); the resist piece stays", bot->GetName(), uint32(piece.slot), why ? why : "restore");
            continue;
        }
        uint16 dest = 0;
        if (bot->CanEquipItem(piece.slot, dest, own, true) != EQUIP_ERR_OK)
        {
            LogAt("tortoisebots", LOG_LEVEL_WARN, "TortoiseBots resist gear: {} cannot wear its own piece of slot {} again ({}); the resist piece stays", bot->GetName(), uint32(piece.slot), why ? why : "restore");
            continue;
        }
        bot->SwapItem(own->GetPos(), EquipPos(piece.slot));
        Item* now = bot->GetItemByPos(INVENTORY_SLOT_BAG_0, piece.slot);
        if (now && now->GetGUID() == piece.own)
            ++restored;
    }
    if (restored != pieces)
        LogAt("tortoisebots", LOG_LEVEL_WARN, "TortoiseBots resist gear: {} put back {}/{} piece(s) ({})", bot->GetName(), restored, pieces, why ? why : "restore");
    else
        LogAt("tortoisebots", LOG_LEVEL_INFO, "TortoiseBots resist gear: {} put back {} piece(s) ({})", bot->GetName(), restored, why ? why : "restore");
    return restored > 0;
}

bool Holding(Player* bot)
{
    return bot && holds.find(bot->GetGUID()) != holds.end();
}

int HeldSchool(Player* bot)
{
    if (!bot)
        return 0;
    auto const it = holds.find(bot->GetGUID());
    return it == holds.end() ? 0 : it->second.school;
}

uint32 HeldCount(Player* bot)
{
    if (!bot)
        return 0;
    auto const it = holds.find(bot->GetGUID());
    return it == holds.end() ? 0 : uint32(it->second.pieces.size());
}
}
}
