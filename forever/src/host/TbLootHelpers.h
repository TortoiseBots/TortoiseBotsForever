// Loot windows, loot money, the bag floor and group-loot rolls on ForeverCore.
//
// The bot opens a corpse's window through the core's own handler (the call a client's CMSG_LOOT_UNIT ends in), reads the
// items the core would show this player out of the Loot object, takes them through the core's store handler and releases
// the window. A roll the core starts for the bot is announced to the engine and answered through the core's roll handler.
//
// Threading: the engine ticks on the world thread, before the maps update; the loot handlers are PROCESS_THREADUNSAFE, i.e.
// the world thread is where the core itself runs them, and they read the map which no map thread writes while the engine
// runs. The announced-window/roll memo is touched only there.
#pragma once

#include <algorithm>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "Bag.h"
#include "Group.h"
#include "MiscPackets.h"
#include "ObjectAccessor.h"
#include "LootPackets.h"
#include "Loot.h"
#include "Item.h"
#include "ObjectGuid.h"
#include "Player.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include "host/TbLootInspect.h"
#include "host/TbHostMoved.h"
#include "host/TbLootViewCompat.h"
#include "host/TbBackpackSlots.h"
#include "host/TbRollMethodsPure.h"
#include "host/TbRollWon.h"
#include "ai/playerbot/policy/loot/SkinningLootPolicy.h"
#include "host/TbRollVote.h"

namespace tbhost
{
namespace loot
{

// ---- what the engine was already told about (per bot; world thread only) ---------------------------------------------
// A window and a roll are announced to the engine ONCE: the core keeps a roll in the player's list until it is decided and
// a window until it is released, so without this memo every poll would announce them again.
struct BotLootMemo
{
    std::set<ObjectGuid> windows;                          // loot owners (game objects, skinned creatures) whose window was announced
    std::set<std::pair<ObjectGuid, uint32>> rolls;         // (loot owner, loot list id) of the rolls announced
    bool bagInit = false;
    std::set<ObjectGuid> bagItems;                         // item guids already seen in bags (item push result poll)
};

inline std::map<ObjectGuid, BotLootMemo>& Memo()
{
    static std::map<ObjectGuid, BotLootMemo> memo;
    return memo;
}

// Forgets what the bot's session no longer holds, so the memo stays as small as the bot's open windows and rolls.
inline void Prune(Player* bot, BotLootMemo& memo)
{
    for (auto it = memo.windows.begin(); it != memo.windows.end();)
    {
        if (!bot->GetLootByWorldObjectGUID(*it))
            it = memo.windows.erase(it);
        else
            ++it;
    }
    for (auto it = memo.rolls.begin(); it != memo.rolls.end();)
    {
        bool live = false;
        for (::LootRoll const* roll : bot->GetLootRolls())
            if (roll && roll->GetLoot() && roll->GetItem() && roll->GetLoot()->GetOwnerGUID() == it->first && roll->GetItem()->LootListId == it->second)
            {
                live = true;
                break;
            }
        if (!live)
            it = memo.rolls.erase(it);
        else
            ++it;
    }
}

inline void MarkWindowAnnounced(Player const* bot, ObjectGuid const& owner)
{
    Memo()[bot->GetGUID()].windows.insert(owner);
}

// A piece the host itself moved into the bags (`.tb unequip`, or the displaced piece of a `.tb equip`) is not a pickup: the
// next poll finds it already in the memo and announces nothing, so the bot's AI does not run equip upgrades for it. Only a bot
// the poll has seeded (bagInit) has a memo to add to; before that the first poll takes the whole bag as its baseline anyway.
// The same call enters the instance in the host-moved set (host/TbHostMoved.h), which the periodic equipment audit reads: a caller
// moving the loadout by hand is not the automation's to undo, and the audit scans the whole bag, not only the instance a pickup named.
inline void NoteBagItem(Player* bot, ObjectGuid const& item)
{
    if (!bot || item.IsEmpty())
        return;
    auto it = Memo().find(bot->GetGUID());
    if (it == Memo().end() || !it->second.bagInit)
        return;
    it->second.bagItems.insert(item);
    tbhost::hostmoved::Note(bot->GetGUID(), item);
}

// Announces the items a bot has just gained (the "item push result" event: weapons, armour, bags and quivers only), one
// event per poll: the next pickup comes with the next check.
template <class TriggerType>
inline void PollItemPush(Player* bot, BotLootMemo& memo, TriggerType& trigger)
{
    std::set<ObjectGuid> live;
    std::vector<Item*> added;
    auto visit = [&](Item* item)
    {
        if (!item)
            return;
        ObjectGuid const guid = item->GetGUID();
        live.insert(guid);
        if (memo.bagInit && !memo.bagItems.count(guid))
            added.push_back(item);
    };
    for (uint8 slot = INVENTORY_SLOT_ITEM_START; slot < TortoiseBots::BackpackSlotEnd(bot); ++slot)
        visit(bot->GetItemByPos(INVENTORY_SLOT_BAG_0, slot));
    for (uint8 bag = INVENTORY_SLOT_BAG_START; bag < INVENTORY_SLOT_BAG_END; ++bag)
    {
        if (Bag* pBag = bot->GetBagByPos(bag))
            for (uint32 slot = 0; slot < pBag->GetBagSize(); ++slot)
                visit(pBag->GetItemByPos(slot));
    }
    if (!memo.bagInit)
    {
        memo.bagItems = std::move(live);
        memo.bagInit = true;
        return;
    }
    for (auto it = memo.bagItems.begin(); it != memo.bagItems.end();)
        it = live.count(*it) ? std::next(it) : memo.bagItems.erase(it);
    tbhost::hostmoved::Prune(bot->GetGUID(), live);
    for (Item* item : added)
    {
        memo.bagItems.insert(item->GetGUID());
        ItemTemplate const* tpl = item->GetTemplate();
        if (!tpl)
            continue;
        uint32 const itemClass = tpl->GetClass();
        if (itemClass != ITEM_CLASS_WEAPON && itemClass != ITEM_CLASS_ARMOR && itemClass != ITEM_CLASS_CONTAINER && itemClass != ITEM_CLASS_QUIVER)
            continue;
        WorldPacket event;
        event << bot->GetGUID();
        event << uint32(0);                                // received
        event << uint32(0);                                // created
        event << uint32(0);                                // isShowChatMessage
        event << uint8(item->GetBagSlot());
        event << uint32(item->GetSlot());
        event << uint32(item->GetEntry());
        event << uint32(0);                                // suffixFactor
        event << uint32(0);                                // itemRandomPropertyId
        event << uint32(item->GetCount());
        trigger.ExternalEvent(event, nullptr);
        return;
    }
}

inline bool RollsInGroupLoot(Player const* bot, Loot const* loot);

// The packet events the core never sends to a socketless session, read from its own state instead: the rolls waiting for
// this bot's answer ("loot start roll", one per poll), the windows this engine did not open itself ("loot response": a
// game object's or a skin's), and the bags' new items ("item push result"). "loot roll won" is raised by the roll host.
template <class TriggerType>
inline void PollPacketEvent(Player* bot, std::string const& name, TriggerType& trigger)
{
    if (!bot || !bot->IsInWorld())
        return;
    if (name == "item push result")
    {
        tbhost::loot::PollItemPush(bot, Memo()[bot->GetGUID()], trigger);
        return;
    }
    if (name == "loot roll won")
    {
        ::TortoiseBots::rollwon::PollRollWon(bot, [&](WorldPacket& event) { trigger.ExternalEvent(event, nullptr); });
        return;
    }
    if (name != "loot start roll" && name != "loot response")
        return;

    // The cheap exit of every tick: the bot has no roll and no window, so there is nothing to announce and nothing to remember.
    if (bot->GetLootRolls().empty() && bot->GetAELootView().empty())
    {
        auto it = Memo().find(bot->GetGUID());
        if (it != Memo().end())
        {
            it->second.windows.clear();
            it->second.rolls.clear();
            if (!it->second.bagInit)
                Memo().erase(it);
        }
        return;
    }

    BotLootMemo& memo = Memo()[bot->GetGUID()];
    Prune(bot, memo);

    if (name == "loot start roll")
    {
        for (::LootRoll const* roll : bot->GetLootRolls())
        {
            if (!roll || !roll->IsStarted() || !roll->GetLoot() || !roll->GetItem() || !RollsInGroupLoot(bot, roll->GetLoot()))
                continue;
            ObjectGuid const owner = roll->GetLoot()->GetOwnerGUID();
            uint32 const slot = roll->GetItem()->LootListId;
            if (memo.rolls.count({ owner, slot }))
                continue;

            WorldPacket event;
            event << owner;
            event << uint32(slot);
            event << uint32(roll->GetItem()->itemid);
            event << uint32(0);                              // random suffix: ForeverCore has item bonus lists instead
            event << int32(0);                               // random property id, same
            event << uint32(60000);                          // LOOT_ROLL_TIMEOUT
            memo.rolls.insert({ owner, slot });
            trigger.ExternalEvent(event, nullptr);
            return;
        }
        return;
    }

    lootview::PruneDeadViews(bot);
    for (std::pair<ObjectGuid const, Loot*> const& view : bot->GetAELootView())
    {
        Loot const* loot = view.second;
        if (!loot)
            continue;
        ObjectGuid const owner = loot->GetOwnerGUID();
        bool const announce = owner.IsGameObject() ||
            (owner.IsCreature() && loot->loot_type == LOOT_SKINNING);   // a skin window has no OpenWindow of its own
        if (!announce || memo.windows.count(owner))
            continue;
        WorldPacket event;
        event << owner;
        memo.windows.insert(owner);
        trigger.ExternalEvent(event, nullptr);
        return;
    }
}

// ---- rolls -----------------------------------------------------------------------------------------------------------

// The method gate: the bot rolls where a roll window exists (group loot and need-before-greed): in free-for-all and round
// robin there is no window, and under master loot the human master distributes. Both the bot's group and the roll's own
// loot must take rolls, so a method changed in flight leaves the roll to the core's timeout.
inline bool RollsInGroupLoot(Player const* bot, Loot const* loot)
{
    Group const* group = bot ? bot->GetGroup() : nullptr;
    return group && TortoiseBots::rollmethods::MethodTakesRolls(int(group->GetLootMethod())) &&
        (!loot || TortoiseBots::rollmethods::MethodTakesRolls(int(loot->GetLootMethod())));
}

// The bag floor: a bot does not take an item that needs a NEW bag slot when it has two or fewer free (stacking into an
// existing stack is always allowed), and it casts no vote on a roll whose win would need one (the core's timeout decides).
inline bool BagFloor(Player* bot, uint32 itemId, uint32 count)
{
    ItemPosCountVec dest;
    uint32 noSpaceForCount = 0;
    if (bot->CanStoreNewItem(NULL_BAG, NULL_SLOT, dest, itemId, count, &noSpaceForCount) != EQUIP_ERR_OK)
        return true;                                        // does not fit at all: the core would refuse it as well
    bool needsNewSlot = false;
    for (ItemPosCount const& position : dest)
        if (!bot->GetItemByPos(position.pos))
            needsNewSlot = true;
    return needsNewSlot && bot->GetFreeInventorySlotCount() <= 2;
}

// The vote. The core's HandleLootRoll (the call CMSG_LOOT_ROLL ends in) finds the roll in the player's own list and calls
// LootRoll::PlayerVote, which refuses a vote the roll's mask does not offer (NEED on a greed-only item dies there), so a
// refused vote falls back NEED -> GREED -> PASS. `ownerGuid` is the owner (corpse or chest) the engine keys its rolls by;
// the packet wants the Loot's own guid. False when the bot holds no roll on that slot (any more).
inline bool CastRollVote(Player* bot, ObjectGuid const& ownerGuid, uint32 slot, RollType vote)
{
    if (!bot || !bot->GetSession() || !bot->IsInWorld() || slot > 255)
        return false;
    Loot* loot = nullptr;
    lootview::PruneDeadViews(bot);
    for (std::pair<ObjectGuid const, Loot*> const& view : bot->GetAELootView())
        if (view.second && view.second->GetOwnerGUID() == ownerGuid)
            loot = view.second;
    ::LootRoll* roll = nullptr;
    if (!loot)
    {
        // The bot holds a roll on a corpse it never opened: the roll knows its loot.
        for (::LootRoll* candidate : bot->GetLootRolls())
            if (candidate && candidate->GetLoot() && candidate->GetItem() && candidate->GetLoot()->GetOwnerGUID() == ownerGuid &&
                candidate->GetItem()->LootListId == slot)
            {
                roll = candidate;
                break;
            }
    }
    ObjectGuid const lootGuid = loot ? loot->GetGUID() : (roll ? roll->GetLoot()->GetGUID() : ObjectGuid::Empty);
    if (lootGuid.IsEmpty())
        return false;
    ::LootRoll* live = bot->GetLootRoll(lootGuid, uint8(slot));
    if (!live || !live->GetLoot() || !live->GetItem())
        return false;
    if (!RollsInGroupLoot(bot, live->GetLoot()))
        return false;
    if (BagFloor(bot, live->GetItem()->itemid, live->GetItem()->count))
        return false;
    vote = RollType(TbRollVoteMaskFallback(int(vote), live->GetVoteMask()));
    WorldPackets::Loot::LootRoll packet{ WorldPacket(CMSG_LOOT_ROLL) };
    packet.LootObj = lootGuid;
    packet.LootListID = uint8(slot);
    packet.RollType = uint8(vote);
    bot->GetSession()->HandleLootRoll(packet);
    return true;
}

// The "emote" roll of the roll command (MSG_RANDOM_ROLL).
inline void RandomRoll(Player* bot, int32 minimum, int32 maximum)
{
    WorldPackets::Misc::RandomRollClient packet{ WorldPacket(CMSG_RANDOM_ROLL) };
    packet.Min = minimum;
    packet.Max = maximum;
    bot->GetSession()->HandleRandomRollOpcode(packet);
}

// ---- the window ------------------------------------------------------------------------------------------------------

// Open the loot window of a corpse through WorldSession::HandleLootOpcode: it checks the corpse, the distance and the
// player's right, interrupts a running cast and puts the loot into the player's view. A refusal sends nothing, so the
// answer is read back from the loot view. The engine's "loot response" event is raised here, into the bot's own trigger;
// nothing is opened while the previous window's event is still unconsumed (one event per trigger).
template <class AiType>
inline bool OpenWindow(AiType* ai, Player* bot, ObjectGuid const& guid)
{
    auto* trigger = ai->GetAiObjectContext()->GetTrigger("loot response");
    if (!trigger)
        return false;                                   // the strategy that owns the event is not active: nothing would store the window
    auto pending = trigger->Check();
    if (!pending.getSource().empty())
        return false;                                   // the last window has not been stored yet

    WorldSession* session = bot->GetSession();
    if (!session)
        return false;

    WorldPackets::Loot::LootUnit packet{ WorldPacket(CMSG_LOOT_UNIT) };
    packet.Unit = guid;
    session->HandleLootOpcode(packet);

    if (!bot->GetLootByWorldObjectGUID(guid))
        return false;

    WorldPacket event;
    event << guid;
    MarkWindowAnnounced(bot, guid);
    trigger->ExternalEvent(event, nullptr);
    return true;
}

// Release a window: HandleLootReleaseOpcode finds the loot by the owner guid in the player's view and clears the looter,
// the view entry and UNIT_FLAG_LOOTING. A guid with no window does nothing.
inline void ReleaseWindow(Player* bot, ObjectGuid const& guid)
{
    WorldPackets::Loot::LootRelease packet{ WorldPacket(CMSG_LOOT_RELEASE) };
    packet.Unit = guid;
    bot->GetSession()->HandleLootReleaseOpcode(packet);
}

// Release EVERY window of the bot's loot view: with area loot on, opening one corpse also opened neighbouring corpses into
// the view, so after the money take every window is closed through the same handler (the owner guids are copied first, as
// the release erases from the view). `guid` (the named corpse) is released first.
inline void ReleaseAllWindows(Player* bot, ObjectGuid const& guid)
{
    std::vector<ObjectGuid> owners;
    lootview::PruneDeadViews(bot);
    for (std::pair<ObjectGuid const, Loot*> const& view : bot->GetAELootView())
        if (view.second && view.second->GetOwnerGUID() != guid)
            owners.push_back(view.second->GetOwnerGUID());
    ReleaseWindow(bot, guid);
    for (ObjectGuid const& owner : owners)
        ReleaseWindow(bot, owner);
}

// Take the money of the open windows through HandleLootMoneyOpcode: it walks the player's whole loot view and, for a
// corpse window of a grouped player, splits the money between the group members that are allowed looters and within the
//  group reward distance. The split divides by the number of such members, so a window with none is not taken here (false)
// instead of reaching the division.
inline bool TakeMoney(Player* bot)
{
    Group* group = bot->GetGroup();
    lootview::PruneDeadViews(bot);
    for (std::pair<ObjectGuid const, Loot*> const& view : bot->GetAELootView())
    {
        Loot const* loot = view.second;
        if (!loot || !group || loot->loot_type != LOOT_CORPSE)
            continue;

        bool anyoneNear = false;
        for (GroupReference const& itr : group->GetMembers())
        {
            Player* member = itr.GetSource();
            if (member && loot->HasAllowedLooter(member->GetGUID()) && bot->IsAtGroupRewardDistance(member))
            {
                anyoneNear = true;
                break;
            }
        }

        if (!anyoneNear)
            return false;
    }

    WorldPackets::Loot::LootMoney packet{ WorldPacket(CMSG_LOOT_MONEY) };
    bot->GetSession()->HandleLootMoneyOpcode(packet);
    return true;
}

// The event of a window (on Turtle the head of SMSG_LOOT_RESPONSE). The event packet is the owner guid; the money is read
// from the core's Loot object and the ITEM ROWS are rebuilt into `p` in the layout StoreLootAction's loop reads:
// [slot u8][item id u32][count u32][display id u32][random suffix u32][random property id u32][slot type u8], one row per
// item the core would show this player; the slot type is 0 when the bot may take it (ALLOW_LOOT / OWNER), anything else is
// skipped by the loop (1 a roll is running, 2 locked, 3 master loot). The slot number is the loot list id the take handler
// takes. Display id, suffix and random property are 0 (ForeverCore has item bonus lists). False when the player has no
// window of that guid.
inline bool ReadWindow(Player* bot, WorldPacket& p, ObjectGuid& guid, uint8& lootType, uint32& gold, uint8& items, uint8& lootError)
{
    lootError = 0;
    if (p.size() == 0)
        return false;

    p.rpos(0);
    p >> guid;

    Loot const* loot = bot->GetLootByWorldObjectGUID(guid);
    if (!loot)
        return false;

    lootType = uint8(loot->loot_type);
    gold = loot->gold;
    items = 0;

    ByteBuffer rows;
    for (LootItem const& item : loot->items)
    {
        if (items == 255 || item.type != LootItemType::Item)
            continue;
        Optional<LootSlotType> const uiType = item.GetUiTypeForPlayer(bot, *loot);
        if (!uiType)
            continue;
        uint8 const slotType = (*uiType == LOOT_SLOT_TYPE_ALLOW_LOOT || *uiType == LOOT_SLOT_TYPE_OWNER) ? uint8(LOOT_SLOT_TYPE_ALLOW_LOOT) : uint8(*uiType);
        rows << uint8(item.LootListId) << uint32(item.itemid) << uint32(item.count) << uint32(0) << uint32(0) << uint32(0) << slotType;
        ++items;
    }

    p.clear();
    p << guid;
    size_t const head = p.wpos();
    p.append(rows);
    p.rpos(head);
    return true;
}

inline Loot* WindowOf(Player* bot, ObjectGuid const& guid)
{
    return bot->GetLootByWorldObjectGUID(guid);
}

// The facts of one slot behind the take decision: what the core's own loot view says about the slot for this bot.
// `itemindex` is the core's loot list id; false when the slot holds no item this bot sees. ALLOW_LOOT / OWNER = the bot may
// take it, ROLL_ONGOING = a roll runs, LOCKED / MASTER never reaches here (the window rows skip them).
inline bool SlotFacts(Player* bot, Loot* loot, uint8 itemindex, bool& allowedForPlayer, bool& isQuest, bool& isFfa,
    bool& isBlocked, bool& sharedAllowed)
{
    LootItem const* item = loot ? loot->GetItemInSlot(itemindex) : nullptr;
    if (!item)
        return false;
    Optional<LootSlotType> const uiType = item->GetUiTypeForPlayer(bot, *loot);
    if (!uiType)
        return false;

    allowedForPlayer = true;
    isQuest = item->needs_quest && !item->follow_loot_rules;
    isFfa = item->freeforall;
    isBlocked = *uiType == LOOT_SLOT_TYPE_ROLL_ONGOING;
    sharedAllowed = *uiType == LOOT_SLOT_TYPE_ALLOW_LOOT || *uiType == LOOT_SLOT_TYPE_OWNER;
    return true;
}

// The item a resolved group roll left on its source for this winner: the core keeps the slot for the roll's winner
// (LootItem::rollWinnerGUID, Player::StoreLootItem refuses anyone else) when the winner's bags could not hold it, and
// GetUiTypeForPlayer then reports it as the winner's own. nullptr when the loot is gone, the slot is taken or the win
// was somebody else's.
inline LootItem const* WonLootSlot(Loot const* loot, Player* bot, uint32_t slot)
{
    if (!loot || !bot)
        return nullptr;
    LootItem const* item = loot->GetItemInSlot(slot);
    if (!item || item->is_looted || item->is_blocked || item->rollWinnerGUID.IsEmpty() ||
        item->rollWinnerGUID != bot->GetGUID())
        return nullptr;
    return item;
}

// The same test on the loot a corpse or chest carries on the map, so it works with no window open (a winner whose
// bags were full has none, and the corpse may never have been opened at all).
inline LootItem const* WonLootOnSource(Player* bot, ObjectGuid const& owner, uint32_t slot)
{
    if (!bot)
        return nullptr;
    return WonLootSlot(::TortoiseBots::loot::LootOfGuid(bot, owner), bot, slot);
}

// Take one item of the window through HandleAutostoreLootItemOpcode: the request names the Loot's own guid (the key of the
// player's loot view) and the loot list id, and the core repeats every check of the take.
inline void Autostore(Player* bot, Loot* loot, uint8 itemindex)
{
    if (!bot->GetSession() || !loot)
        return;
    WorldPackets::Loot::LootItem packet{ WorldPacket(CMSG_LOOT_ITEM) };
    WorldPackets::Loot::LootRequest request;
    request.Object = loot->GetGUID();
    request.LootListID = itemindex;
    packet.Loot.push_back(request);
    bot->GetSession()->HandleAutostoreLootItemOpcode(packet);
}

// The item of a slot and the item at an index of the loot's list (readers: the core's LootItemInSlot marks the loot changed).
inline LootItem* ItemOfSlot(Loot* loot, uint32 slot)
{
    if (!loot || slot >= loot->items.size())
        return nullptr;
    return &loot->items[slot];
}

inline LootItem* ItemAtIndex(Loot* loot, uint32 slot)
{
    return (loot && slot < loot->items.size()) ? &loot->items[slot] : nullptr;
}

inline bool ItemAllowedFor(LootItem const* item, Player const* member, Loot const* loot)
{
    return item && member && loot && item->AllowedForPlayer(member, loot);
}

// The group reward distance (same map, 74 yd).
inline bool MemberInLootRange(Player* member, Creature* target)
{
    return target && member->IsAtGroupRewardDistance(target);
}

// Gathering, skinning and opening game objects: a creature's skinning cast and a chest's opening cast are ported (their
// windows are read like a corpse's); everything else that needs a cast (a herb or ore node, a lock the bot picks) is not.
// True means the caller stops there and answers "the open failed".
inline bool GatherUnported(WorldObject* object)
{
    if (object)
    {
        if (object->ToCreature())
            return false;
        if (GameObject* chest = object->ToGameObject())
            if (chest->GetGoType() == GAMEOBJECT_TYPE_CHEST)
                return false;
    }
    return true;
}

inline uint32 RequiredLootSkill(CreatureTemplate const* tpl)
{
    CreatureDifficulty const* difficulty = tpl ? tpl->GetDifficulty(DIFFICULTY_NONE) : nullptr;
    return difficulty ? uint32(difficulty->GetRequiredLootSkill()) : uint32(SKILL_NONE);
}

// A skinnable corpse whose body loot this bot has already taken: the skin window comes after the body loot.
inline bool SkinnableBy(Player* bot, Creature* creature)
{
    if (!bot || !creature)
        return false;
    Loot* loot = creature->GetLootForPlayer(bot);
    return ai::CorpseReadyForSkinning(creature->HasUnitFlag(UNIT_FLAG_SKINNABLE), creature->IsSkinnedBy(bot),
        loot != nullptr, loot && loot->isLooted());
}

}
}
