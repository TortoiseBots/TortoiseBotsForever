// The player .bot verbs beside the player entry (TBF #301 part B): the party fight/camp verbs TB fans out over the
// dynamic scope, `.bot action`, and formation, strategy, use, trade and downtime. The reply shape is
// host/player/TbPlayerOpsPure.h; the world work is host/player/TbPlayerUse.cpp (object order) and the addon
// executor (host/TbAddonActions.cpp) for the intents.
#include "host/TbCoreGlue.h"
#include "host/player/TbPlayerOps.h"
#include "host/player/TbPlayerOpsPure.h"
#include "host/player/TbPlayerUse.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1


#include "Group.h"
#include "ObjectAccessor.h"
#include "Player.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "TbBotMgr.h"
#include "host/TbAddonActions.h"
#include "host/TbHostDowntime.h"
#include "host/TbAddonTrade.h"
#include "host/player/TbPlayerAuthPure.h"
#include "host/player/TbPlayerCmd.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/PlayerbotDbStore.h"
#include "playerbot/strategy/AiObjectContext.h"
#include "playerbot/strategy/Event.h"
#include "playerbot/strategy/Strategy.h"
#include "PlayerbotAIStorage.h"

namespace TortoiseBots
{
namespace playerops
{
namespace
{
PlayerbotAI* AiOf(Player* bot)
{
    return bot ? PlayerbotAIStorage::Instance().GetAI(bot) : nullptr;
}

bool MayOrder(Player* requester, Player* bot)
{
    return bot && bot != requester && bot->IsInWorld() &&
        player::CallerVerdict(requester, bot, player::Tier::Tactical) == player::Verdict::Allowed;
}

// TB's party side of the dynamic scope (BotCommandContext.cpp ResolveDynamicScope without the target): the bots of
// the group the caller leads or the bots it masters.
std::vector<Player*> PartyScope(Player* requester, bool& hadCandidates)
{
    std::vector<Player*> scope;
    hadCandidates = false;
    if (!requester)
        return scope;
    if (Group* group = requester->GetGroup())
    {
        for (Group::MemberSlot const& slot : group->GetMemberSlots())
        {
            Player* member = ObjectAccessor::FindPlayer(slot.guid);
            if (!member || member == requester || !member->IsInWorld())
                continue;
            hadCandidates = true;
            if (MayOrder(requester, member))
                scope.push_back(member);
        }
    }
    else
    {
        for (Player* bot : BotMgr::Instance().BotsOfMaster(requester->GetGUID()))
        {
            if (!bot || bot == requester || !bot->IsInWorld())
                continue;
            hadCandidates = true;
            if (MayOrder(requester, bot))
                scope.push_back(bot);
        }
    }
    std::sort(scope.begin(), scope.end(), [](Player* left, Player* right) { return left->GetName() < right->GetName(); });
    return scope;
}

// TB StrategicRoleMatches: the group-role overrides count, and melee/ranged are the engine's own categories.
bool RoleMatches(PlayerbotAI* ai, Player* bot, RoleFilter role)
{
    bool const inGroup = bot->GetGroup() != nullptr;
    switch (role)
    {
        case RoleFilter::Tank:   return PlayerbotAI::IsTank(bot, inGroup);
        case RoleFilter::Heal:   return PlayerbotAI::IsHeal(bot, inGroup);
        case RoleFilter::Dps:    return !PlayerbotAI::IsTank(bot, inGroup) && !PlayerbotAI::IsHeal(bot, inGroup);
        case RoleFilter::Ranged: return ai->IsRanged(bot, inGroup);
        case RoleFilter::Melee:  return !ai->IsRanged(bot, inGroup);
        case RoleFilter::None:   return true;
        case RoleFilter::Invalid: return false;
    }
    return true;
}

bool BotKnows(Player* bot, std::string const& name)
{
    PlayerbotAI* ai = AiOf(bot);
    return ai && ai->GetAiObjectContext() && ai->GetAiObjectContext()->GetStrategy(name) != nullptr;
}

// TB KnownStrategyChange: every change is known to at least one bot of the scope (a role-filtered scope validates
// against the role's bots only) and the whole line changes nothing until it is accepted.
bool KnownChange(std::vector<Player*> const& scope, std::string const& change, std::string& unknown)
{
    ChangeList const parsed = ParseChanges(change);
    if (!parsed.ok)
    {
        unknown = "each change starts with +, - or ~ followed by a strategy name";
        return false;
    }
    for (StrategyChange const& item : parsed.items)
    {
        bool known = false;
        for (Player* bot : scope)
            if (BotKnows(bot, item.name))
            {
                known = true;
                break;
            }
        if (!known)
        {
            unknown = item.name + " is not a strategy this build registers for the scoped bots";
            return false;
        }
    }
    return true;
}

std::string const& StrategyUsage()
{
    static std::string const usage =
        "Usage: .bot strategy <+/-/~>name[,name...] [@tank|@heal|@dps|@melee|@ranged|botName], or .bot strategy reset";
    return usage;
}
} // namespace

std::vector<Player*> OrderScope(Player* requester, bool& hadCandidates)
{
    hadCandidates = false;
    std::vector<Player*> scope;
    if (!requester)
        return scope;
    Unit* selected = requester->GetSelectedUnit();
    Player* selectedBot = selected ? selected->ToPlayer() : nullptr;
    if (selectedBot && selectedBot->IsAlive() && MayOrder(requester, selectedBot))
    {
        scope.push_back(selectedBot);
        return scope;
    }
    return PartyScope(requester, hadCandidates);
}

bool HandleAction(Player* player, std::string_view tail)
{
    std::vector<std::string> lines;
    action::RunForPlayer(player, tail, std::string(), lines);
    bool answered = false;
    for (std::string const& line : lines)
    {
        if (line.empty())
            continue;
        player::Say(player, line);
        answered = true;
    }
    if (!answered)
        player::Refuse(player, "action", "failed", "no answer");
    return true;
}

bool HandleOrder(Player* player, std::string_view verb, std::string_view tail)
{
    std::string const word(verb);
    std::vector<std::string> const words = Words(tail);
    bool const namesBot = word == "guard" || word == "free" || word == "interrupt";
    if (namesBot && words.empty())
    {
        player::Refuse(player, word, "usage", "Usage: .bot " + word + " <bot>");
        return true;
    }
    std::vector<std::string> lines;
    action::RunForPlayer(player, word, namesBot ? words.front() : std::string(), lines);
    bool answered = false;
    for (std::string const& line : lines)
    {
        ActionReply reply;
        if (!ParseActionReply(line, reply))
        {
            player::Say(player, line);
            answered = true;
            continue;
        }
        player::Say(player, PlayerLine(word, reply));
        answered = true;
    }
    if (!answered)
        player::Refuse(player, word, "failed", "no answer");
    return true;
}

bool HandleFormation(Player* player, std::string_view tail)
{
    FormationRequest const request = ParseFormation(tail);
    if (!request.ok)
    {
        player::Refuse(player, "formation", "usage", FormationUsage());
        return true;
    }
    std::vector<Player*> scope;
    bool hadCandidates = false;
    if (request.hasBot)
    {
        Player* bot = nullptr;
        std::string why;
        if (!player::ResolveBot(request.bot, bot, why))
        {
            player::Refuse(player, "formation", "no-bot", "No online owned bot named " + request.bot + ".");
            return true;
        }
        player::Verdict const verdict = player::CallerVerdict(player, bot, player::Tier::Tactical);
        if (verdict != player::Verdict::Allowed)
        {
            player::Refuse(player, "formation", player::CodeOf(verdict),
                verdict == player::Verdict::InRun ? "The bot is in a running dungeon run." : "You may not order that bot.");
            return true;
        }
        scope.push_back(bot);
    }
    else
    {
        scope = OrderScope(player, hadCandidates);
        if (scope.empty())
        {
            player::Refuse(player, "formation", hadCandidates ? "not-allowed" : "no-bots",
                hadCandidates ? "You may not order those bots." : "No live owned party bots are controllable.");
            return true;
        }
    }

    uint32 changed = 0;
    for (Player* bot : scope)
    {
        PlayerbotAI* ai = AiOf(bot);
        if (!ai)
            continue;
        if (ai->DoSpecificAction("formation", ai::Event("formation", request.formation, player), true))
        {
            ++changed;
            tbhost::downtime::End(bot, tbhost::downtime::kNoteBrokeOff, false, tbhost::downtime::HandBack::ToOrder);
        }
    }
    if (!changed)
    {
        player::Refuse(player, "formation", "failed", "No scoped bot accepted the formation.");
        return true;
    }
    if (scope.size() == 1)
        player::Say(player, "TortoiseBots: formation " + scope.front()->GetName() + ": ok " + request.formation);
    else
        player::Say(player, "TortoiseBots: formation: ok " + request.formation + " (" + std::to_string(changed) + " bot(s))");
    return true;
}

bool HandleStrategy(Player* player, std::string_view tail)
{
    std::string const input = Trim(tail);
    if (Lower(input) == "reset")
    {
        bool hadCandidates = false;
        std::vector<Player*> const scope = OrderScope(player, hadCandidates);
        if (scope.empty())
        {
            player::Refuse(player, "strategy", hadCandidates ? "not-allowed" : "no-bots",
                hadCandidates ? "You may not order those bots." : "No live owned party bots are controllable.");
            return true;
        }
        uint32 reset = 0;
        for (Player* bot : scope)
        {
            PlayerbotAI* ai = AiOf(bot);
            if (!ai)
                continue;
            ai->ResetStrategies();
            sPlayerbotDbStore.Save(ai);
            tbhost::downtime::End(bot, tbhost::downtime::kNoteBrokeOff, false, tbhost::downtime::HandBack::ToOrder);
            ++reset;
        }
        if (!reset)
        {
            player::Refuse(player, "strategy", "no-engine", "No scoped bot has a running engine.");
            return true;
        }
        player::Say(player, "TortoiseBots: strategy: ok reset (" + std::to_string(reset) + " bot(s))");
        return true;
    }
    if (!LooksLikeStrategyChange(input))
    {
        player::Refuse(player, "strategy", "usage", StrategyUsage());
        return true;
    }

    bool hadCandidates = false;
    std::vector<Player*> scope = OrderScope(player, hadCandidates);
    std::string change = input;
    RoleFilter role = RoleFilter::None;
    std::size_t const separator = input.find_last_of(" \t");
    if (separator != std::string::npos)
    {
        std::string const suffix = input.substr(separator + 1);
        if (!suffix.empty() && suffix[0] == '@')
        {
            role = ParseRoleFilter(suffix);
            if (role == RoleFilter::Invalid)
            {
                player::Refuse(player, "strategy", "bad-role",
                    "The role is @tank, @heal, @dps, @melee or @ranged.");
                return true;
            }
            change = Trim(input.substr(0, separator));
            // A role addresses the party, even with a bot selected, and is validated against its own bots.
            std::vector<Player*> roleScope;
            bool ignored = false;
            for (Player* bot : PartyScope(player, ignored))
            {
                PlayerbotAI* ai = AiOf(bot);
                if (ai && RoleMatches(ai, bot, role))
                    roleScope.push_back(bot);
            }
            scope = roleScope;
            if (scope.empty())
            {
                player::Refuse(player, "strategy", "no-bots", "No party bot matches role " + suffix + ".");
                return true;
            }
        }
        else
        {
            std::string unknownName;
            if (!KnownChange(scope, input, unknownName))
            {
                // The last word may be a bot name rather than the tail of a strategy name ("+pull back Bob").
                Player* bot = nullptr;
                std::string why;
                if (player::ResolveBot(suffix, bot, why) &&
                    player::CallerVerdict(player, bot, player::Tier::Tactical) == player::Verdict::Allowed)
                {
                    scope.assign(1, bot);
                    change = Trim(input.substr(0, separator));
                }
            }
        }
    }

    if (scope.empty())
    {
        player::Refuse(player, "strategy", hadCandidates ? "not-allowed" : "no-bots",
            hadCandidates ? "You may not order those bots." : "No live owned party bots are controllable.");
        return true;
    }
    std::string unknown;
    if (!KnownChange(scope, change, unknown))
    {
        player::Refuse(player, "strategy", "unknown-strategy", unknown);
        return true;
    }

    uint32 applied = 0;
    for (Player* bot : scope)
    {
        PlayerbotAI* ai = AiOf(bot);
        if (!ai)
            continue;
        if (!RoleMatches(ai, bot, role))
            continue;
        ai->ChangeStrategy(change, BotState::BOT_STATE_ALL);
        sPlayerbotDbStore.Save(ai);
        tbhost::downtime::End(bot, tbhost::downtime::kNoteBrokeOff, false, tbhost::downtime::HandBack::ToOrder);
        ++applied;
    }
    if (!applied)
    {
        player::Refuse(player, "strategy", "no-engine", "No scoped bot has a running engine.");
        return true;
    }
    if (scope.size() == 1)
        player::Say(player, "TortoiseBots: strategy " + scope.front()->GetName() + ": ok " + change);
    else
        player::Say(player, "TortoiseBots: strategy: ok " + change + " (" + std::to_string(applied) + " bot(s))");
    return true;
}

bool HandleUse(Player* player, std::string_view tail)
{
    std::string code, detail, usedBy, objectName;
    if (!useorder::Start(player, tail, code, detail, usedBy, objectName))
    {
        player::Refuse(player, "use", code.empty() ? "failed" : code.c_str(), detail);
        return true;
    }
    player::Say(player, "TortoiseBots: use " + usedBy + ": ok " + objectName);
    return true;
}

bool HandleTrade(Player* player, std::string_view tail)
{
    std::string const text = Trim(tail);
    std::string name, moneyText;
    std::size_t const space = text.find_first_of(" \t");
    if (space == std::string::npos)
        name = text;
    else
    {
        name = text.substr(0, space);
        moneyText = Trim(std::string_view(text).substr(space + 1));
    }

    std::uint32_t copper = 0;
    if (!moneyText.empty())
    {
        copper = ai::ChatHelper::parseMoney(moneyText);
        if (!copper)
        {
            player::Refuse(player, "trade", "invalid", "Name the money as 10g, 4g20s or 75c.");
            return true;
        }
    }

    Player* bot = nullptr;
    if (!name.empty())
    {
        std::string why;
        if (!player::ResolveBot(name, bot, why))
        {
            player::Refuse(player, "trade", "no-bot", "No online owned bot named " + name + ".");
            return true;
        }
    }
    std::string code, detail, openedWith;
    if (!trade::Request(player, bot, code, detail, openedWith, copper))
    {
        player::Refuse(player, "trade", code.empty() ? "failed" : code.c_str(), detail);
        return true;
    }
    player::Say(player, "TortoiseBots: trade " + openedWith + ": ok open" +
        (copper ? ", " + ai::ChatHelper::formatMoney(copper) : std::string()));
    return true;
}

bool HandleDowntime(Player* player, std::string_view tail)
{
    if (!tbhost::downtime::Enabled())
    {
        player::Refuse(player, "downtime", "disabled",
            tbhost::downtime::RefusalText(tbhost::downtime::Refusal::Disabled, std::string()));
        return true;
    }
    std::string const name = Trim(tail);
    std::vector<Player*> scope;
    bool hadCandidates = false;
    if (!name.empty())
    {
        Player* bot = nullptr;
        std::string why;
        if (!player::ResolveBot(name, bot, why))
        {
            player::Refuse(player, "downtime", "no-bot", "No online owned bot named " + name + ".");
            return true;
        }
        player::Verdict const verdict = player::CallerVerdict(player, bot, player::Tier::Tactical);
        if (verdict != player::Verdict::Allowed)
        {
            player::Refuse(player, "downtime", player::CodeOf(verdict),
                verdict == player::Verdict::InRun ? "The bot is in a running dungeon run." : "You may not order that bot.");
            return true;
        }
        scope.push_back(bot);
    }
    else
    {
        scope = OrderScope(player, hadCandidates);
        if (scope.empty())
        {
            player::Refuse(player, "downtime", hadCandidates ? "not-allowed" : "no-bots",
                hadCandidates ? "You may not order those bots." : "No live owned party bots are controllable.");
            return true;
        }
    }

    for (Player* bot : scope)
    {
        bool ok = false;
        tbhost::downtime::Refusal refusal = tbhost::downtime::Refusal::None;
        std::string const text = tbhost::downtime::Start(bot, player, ok, &refusal);
        if (ok)
        {
            player::Say(player, "TortoiseBots: downtime: ok " + text);
            continue;
        }
        player::Refuse(player, "downtime", tbhost::downtime::RefusalCode(refusal).c_str(), text);
    }
    return true;
}
} // namespace playerops
} // namespace TortoiseBots

#else // no engine: the player entry never routes here, so nothing is answered

namespace TortoiseBots
{
namespace playerops
{
std::vector<Player*> OrderScope(Player*, bool& hadCandidates)
{
    hadCandidates = false;
    return {};
}
bool HandleAction(Player*, std::string_view) { return false; }
bool HandleOrder(Player*, std::string_view, std::string_view) { return false; }
bool HandleFormation(Player*, std::string_view) { return false; }
bool HandleStrategy(Player*, std::string_view) { return false; }
bool HandleUse(Player*, std::string_view) { return false; }
bool HandleTrade(Player*, std::string_view) { return false; }
bool HandleDowntime(Player*, std::string_view) { return false; }
} // namespace playerops
} // namespace TortoiseBots

#endif
