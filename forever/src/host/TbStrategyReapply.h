#pragma once

// The host facts behind runtime/StrategyReapplyPolicy.h: who is a real player's character in the bot's
// party, and which forced role the bot carries. Two callers gather them the same way: the strategy build
// in forever/src/slice/SliceAiFactory.cpp (the pool lists are skipped when the hold applies) and the pool
// scheduler's timed rotation (forever/src/host/pool/TbPoolScheduler.cpp).
//
// An offline party member has no session to ask, so its character account decides through the character
// cache: an account the module owns (a known bot character or a registered pool/hire account) is not a
// player, every other account is. Online, the bot manager's own table answers.
//
// World thread only.

#include "runtime/StrategyReapplyPolicy.h"
#include "runtime/PlayerbotAIStorage.h"
#include "runtime/RandomBotAccountRegistry.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/ChatHelper.h"
#include "TbBotMgr.h"
#include "CharacterCache.h"
#include "Group.h"
#include "ObjectAccessor.h"
#include "Player.h"

#include <cstdint>

namespace TortoiseBots
{

// The role the engine gives this bot's kit (SliceAiFactory's OrderedRole): the stored player-wide role
// first, then the AI's own forced role. 0 = none.
inline std::uint8_t StrategyReapplyForcedRole(Player* bot, PlayerbotAI* ai)
{
    if (!bot)
        return 0;
    std::uint8_t const stored = PlayerbotAIStorage::Instance().GetPlayerForcedRole(bot->GetGUID());
    if (stored != 0)
        return stored;
    std::uint8_t const own = ai ? ai->GetForcedRole() : 0;
    if (own == 0)
        return 0;
    return own == 1 ? std::uint8_t(ai::BOT_ROLE_TANK)
         : own == 2 ? std::uint8_t(ai::BOT_ROLE_HEALER)
                    : std::uint8_t(ai::BOT_ROLE_DPS);
}

inline bool StrategyReapplyGroupHasRealPlayer(Player* bot)
{
    Group* const group = bot ? bot->GetGroup() : nullptr;
    if (!group)
        return false;
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
    {
        StrategyReapplyMember member;
        member.self = slot.guid == bot->GetGUID();
        if (member.self)
            continue;
        if (ObjectAccessor::FindConnectedPlayer(slot.guid))
        {
            member.online = true;
            member.hasClient = !BotMgr::Instance().IsBot(slot.guid);
        }
        else
        {
            std::uint32_t const account = sCharacterCache->GetCharacterAccountIdByGuid(slot.guid);
            member.hasAccount = account != 0;
            member.botAccount = BotMgr::Instance().IsKnownBot(slot.guid) ||
                RandomBotAccountRegistry::Instance().IsRegistered(account);
        }
        if (StrategyReapplyMemberIsRealPlayer(member))
            return true;
    }
    return false;
}

inline StrategyReapplyInputs StrategyReapplyInputsFor(Player* bot, PlayerbotAI* ai)
{
    StrategyReapplyInputs in;
    if (!bot)
        return in;
    in.forcedRole = StrategyReapplyForcedRole(bot, ai);
    in.inGroup = bot->GetGroup() != nullptr;
    in.groupHasRealPlayer = in.inGroup && StrategyReapplyGroupHasRealPlayer(bot);
    return in;
}

} // namespace TortoiseBots
