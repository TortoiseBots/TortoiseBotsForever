// The chat filter chain on ForeverCore (TB ai/playerbot/ChatFilter.cpp): a line that opens with `@...` is rewritten
// before the bot reads it, so `@warrior follow` reaches the warriors and an `@...` line the bot does not match answers
// empty ("not for this bot"). The base strip and the range/tier parsers live in host/chat/TbChatFilterPure.h; this
// file reads the bot's own state (class, role, level, gear, group, guild, values) through the slice.
#include "playerbot/playerbot.h"
#include "playerbot/ChatFilter.h"
#include "playerbot/ChatHelper.h"
#include "playerbot/WorldPosition.h"
#include "playerbot/strategy/values/ItemUsageValue.h"
#include "host/chat/TbChatFilterPure.h"

#include "GuildMgr.h"
#include "host/TbHostGuildOrderAccess.h"
#include "Group.h"
#include "Map.h"

#include <algorithm>
#include <cctype>
#include <list>
#include <map>
#include <set>
#include <string>

using namespace ai;
using TortoiseBots::chatfilter::AfterLink;
using TortoiseBots::chatfilter::GearTier;
using TortoiseBots::chatfilter::InRange;
using TortoiseBots::chatfilter::ParseRange;
using TortoiseBots::chatfilter::QuestNumber;
using TortoiseBots::chatfilter::StartsWith;
using TortoiseBots::chatfilter::ValueAfter;

namespace
{
std::string Lowered(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return text;
}

std::string FirstToken(std::string const& message, char separator)
{
    std::size_t const at = message.find(separator);
    std::string const rest = at == std::string::npos ? message : message.substr(at + 1);
    std::size_t const space = rest.find(' ');
    return space == std::string::npos ? rest : rest.substr(0, space);
}

std::string GuildRankName(Player* bot)
{
    // Guild::GetMember and the rank table are private on ForeverCore: read the rank's name from the characters
    // database. Only an explicit "@rank=" line reaches this.
    if (!bot->GetGuildId())
        return std::string();
    return tbhost::guild_order_access::RankName(uint32_t(bot->GetGuildId()), uint32_t(bot->GetGuildRank()));
}

} // namespace

std::string ChatFilter::Filter(std::string message, std::string filter)
{
    return TortoiseBots::chatfilter::Strip(message, filter);
}

namespace
{
class StrategyChatFilter : public ChatFilter
{
public:
    StrategyChatFilter(PlayerbotAI* ai) : ChatFilter(ai) {}

    std::string Filter(std::string message) override
    {
        struct StateFilter
        {
            char const* prefix;
            BotState state;
            bool wanted;
        };
        static StateFilter const filters[] = {
            { "@nc=", BotState::BOT_STATE_NON_COMBAT, true },
            { "@nonc=", BotState::BOT_STATE_NON_COMBAT, false },
            { "@co=", BotState::BOT_STATE_COMBAT, true },
            { "@noco=", BotState::BOT_STATE_COMBAT, false },
            { "@react=", BotState::BOT_STATE_REACTION, true },
            { "@noreact=", BotState::BOT_STATE_REACTION, false },
            { "@dead=", BotState::BOT_STATE_DEAD, true },
            { "@nodead=", BotState::BOT_STATE_DEAD, false },
        };

        for (StateFilter const& filter : filters)
        {
            if (!StartsWith(message, filter.prefix))
                continue;
            std::string const strategy = ValueAfter(message, filter.prefix);
            if (strategy.empty())
                return message;
            if (ai->HasStrategy(strategy, filter.state) == filter.wanted)
                return ChatFilter::Filter(message);
            return message;
        }
        return message;
    }
};

class RoleChatFilter : public ChatFilter
{
public:
    RoleChatFilter(PlayerbotAI* ai) : ChatFilter(ai) {}

    std::string Filter(std::string message) override
    {
        Player* bot = ai->GetBot();
        bool const inGroup = bot->GetGroup() != nullptr;

        if (StartsWith(message, "@tank"))
            return ai->IsTank(bot, inGroup) ? ChatFilter::Filter(message) : std::string();
        if (StartsWith(message, "@dps"))
            return (!ai->IsTank(bot, inGroup) && !ai->IsHeal(bot, inGroup)) ? ChatFilter::Filter(message) : std::string();
        if (StartsWith(message, "@heal"))
            return ai->IsHeal(bot, inGroup) ? ChatFilter::Filter(message) : std::string();
        if (StartsWith(message, "@notank"))
            return ai->IsTank(bot, inGroup) ? std::string() : ChatFilter::Filter(message);
        if (StartsWith(message, "@nodps"))
            return (!ai->IsTank(bot, inGroup) && !ai->IsHeal(bot, inGroup)) ? std::string() : ChatFilter::Filter(message);
        if (StartsWith(message, "@noheal"))
            return ai->IsHeal(bot, inGroup) ? std::string() : ChatFilter::Filter(message);
        if (StartsWith(message, "@ranged"))
            return ai->IsRanged(bot, inGroup) ? ChatFilter::Filter(message) : std::string();
        if (StartsWith(message, "@melee"))
            return ai->IsRanged(bot, inGroup) ? std::string() : ChatFilter::Filter(message);
        return message;
    }
};

class ClassChatFilter : public ChatFilter
{
public:
    ClassChatFilter(PlayerbotAI* ai) : ChatFilter(ai)
    {
        classNames["@druid"] = CLASS_DRUID;
        classNames["@hunter"] = CLASS_HUNTER;
        classNames["@mage"] = CLASS_MAGE;
        classNames["@paladin"] = CLASS_PALADIN;
        classNames["@priest"] = CLASS_PRIEST;
        classNames["@rogue"] = CLASS_ROGUE;
        classNames["@shaman"] = CLASS_SHAMAN;
        classNames["@warlock"] = CLASS_WARLOCK;
        classNames["@warrior"] = CLASS_WARRIOR;
    }

    std::string Filter(std::string message) override
    {
        Player* bot = ai->GetBot();
        for (auto const& entry : classNames)
        {
            if (!StartsWith(message, entry.first))
                continue;
            if (bot->GetClass() != entry.second)
                return std::string();
            return ChatFilter::Filter(message);
        }
        return message;
    }

private:
    std::map<std::string, uint8> classNames;
};

class RaceChatFilter : public ChatFilter
{
public:
    RaceChatFilter(PlayerbotAI* ai) : ChatFilter(ai) {}

    std::string Filter(std::string message) override
    {
        std::string const race = Lowered(ChatHelper::formatRace(ai->GetBot()->GetRace()));
        if (race.empty())
            return message;
        std::string const filter = "@" + race;
        return StartsWith(message, filter) ? ChatFilter::Filter(message, filter) : message;
    }
};

class RtiChatFilter : public ChatFilter
{
public:
    RtiChatFilter(PlayerbotAI* ai) : ChatFilter(ai) {}

    std::string Filter(std::string message) override
    {
        static char const* const marks[] = { "star", "circle", "diamond", "triangle", "moon", "square", "cross", "skull" };

        Group* group = ai->GetBot()->GetGroup();
        if (!group)
            return message;

        for (uint8 i = 0; i < 8; ++i)
        {
            if (!StartsWith(message, "@" + std::string(marks[i])))
                continue;
            Unit* target = ai->GetAiObjectContext()->GetValue<Unit*>("current target")->Get();
            ObjectGuid const mark = group->GetTargetIcon(i);
            if (!mark || !target || target->GetGUID() != mark)
                return std::string();
            return ChatFilter::Filter(message);
        }
        return message;
    }
};

class CombatTypeChatFilter : public ChatFilter
{
public:
    CombatTypeChatFilter(PlayerbotAI* ai) : ChatFilter(ai) {}

    std::string Filter(std::string message) override
    {
        Player* bot = ai->GetBot();
        bool const melee = StartsWith(message, "@melee");
        bool const ranged = StartsWith(message, "@ranged");
        if (!melee && !ranged)
            return message;

        switch (bot->GetClass())
        {
            case CLASS_WARRIOR:
            case CLASS_PALADIN:
            case CLASS_ROGUE:
            case CLASS_HUNTER:
            case CLASS_PRIEST:
            case CLASS_MAGE:
            case CLASS_WARLOCK:
                if (melee)
                    return std::string();
                break;

            case CLASS_DRUID:
                if (ranged && ai->IsTank(bot, false))
                    return std::string();
                if (melee && !ai->IsTank(bot, false))
                    return std::string();
                break;

            case CLASS_SHAMAN:
                if (melee && ai->IsHeal(bot, false))
                    return std::string();
                if (ranged && !ai->IsHeal(bot, false))
                    return std::string();
                break;

            default:
                break;
        }
        return ChatFilter::Filter(message);
    }
};

class LevelChatFilter : public ChatFilter
{
public:
    LevelChatFilter(PlayerbotAI* ai) : ChatFilter(ai) {}

    std::string Filter(std::string message) override
    {
        if (message.empty() || message[0] != '@')
            return message;
        std::string const value = FirstToken(message, '@');
        return InRange(ai->GetBot()->GetLevel(), ParseRange(value)) ? ChatFilter::Filter(message) : message;
    }
};

class GearChatFilter : public ChatFilter
{
public:
    GearChatFilter(PlayerbotAI* ai) : ChatFilter(ai) {}

    std::string Filter(std::string message) override
    {
        if (!StartsWith(message, "@tier"))
            return message;
        std::string const value = ValueAfter(message, "@tier");
        auto const range = ParseRange(value);
        if (!range.ok)
            return message;
        uint32 const tier = GearTier(ai->GetEquipGearScore(ai->GetBot(), false, false));
        return InRange(tier, range) ? ChatFilter::Filter(message) : message;
    }
};

class GroupChatFilter : public ChatFilter
{
public:
    GroupChatFilter(PlayerbotAI* ai) : ChatFilter(ai) {}

    std::string Filter(std::string message) override
    {
        Player* bot = ai->GetBot();
        Group* group = bot->GetGroup();

        if (StartsWith(message, "@nogroup"))
            return group ? message : ChatFilter::Filter(message);
        if (StartsWith(message, "@noraid"))
            return (group && group->isRaidGroup()) ? message : ChatFilter::Filter(message);
        if (StartsWith(message, "@rleader"))
            return (group && group->isRaidGroup() && group->IsLeader(bot->GetGUID()))
                ? ChatFilter::Filter(message) : message;
        if (StartsWith(message, "@leader"))
            return (group && group->IsLeader(bot->GetGUID())) ? ChatFilter::Filter(message) : message;
        if (StartsWith(message, "@raid"))
            return (group && group->isRaidGroup()) ? ChatFilter::Filter(message) : message;

        if (StartsWith(message, "@group"))
        {
            if (!group)
                return message;
            std::string const value = ValueAfter(message, "@group");
            if (value.empty())
                return ChatFilter::Filter(message);
            auto const range = ParseRange(value);
            if (!range.ok)
                return message;
            if (InRange(uint32(bot->GetSubGroup()) + 1, range))
                return ChatFilter::Filter(message);
        }
        return message;
    }
};

class GuildChatFilter : public ChatFilter
{
public:
    GuildChatFilter(PlayerbotAI* ai) : ChatFilter(ai) {}

    std::string Filter(std::string message) override
    {
        Player* bot = ai->GetBot();
        Guild* guild = bot->GetGuildId() ? sGuildMgr->GetGuildById(bot->GetGuildId()) : nullptr;

        if (StartsWith(message, "@noguild"))
            return guild ? message : ChatFilter::Filter(message);
        if (StartsWith(message, "@gleader"))
            return (guild && guild->GetLeaderGUID() == bot->GetGUID()) ? ChatFilter::Filter(message) : message;
        if (StartsWith(message, "@guild="))
        {
            if (!guild)
                return message;
            std::string const value = message.substr(7);
            std::string const name = guild->GetName();
            if (Lowered(value).rfind(Lowered(name), 0) != 0)
                return message;
            if (value.size() > name.size() && value[name.size()] != ' ')
                return message;
            return ChatFilter::Filter(message, "@guild=" + value.substr(0, name.size()));
        }
        if (StartsWith(message, "@guild"))
            return guild ? ChatFilter::Filter(message) : message;
        if (StartsWith(message, "@rank="))
        {
            if (!guild)
                return message;
            std::string const value = message.substr(6);
            std::string const rank = GuildRankName(bot);
            if (rank.empty() || Lowered(value).rfind(Lowered(rank), 0) != 0)
                return message;
            if (value.size() > rank.size() && value[rank.size()] != ' ')
                return message;
            return ChatFilter::Filter(message, "@rank=" + value.substr(0, rank.size()));
        }
        return message;
    }
};

class StateChatFilter : public ChatFilter
{
public:
    StateChatFilter(PlayerbotAI* ai) : ChatFilter(ai) {}

    std::string Filter(std::string message) override
    {
        AiObjectContext* context = ai->GetAiObjectContext();
        Player* bot = ai->GetBot();

        if (StartsWith(message, "@needrepair"))
            return AI_VALUE(uint8, "durability") <= 20 ? ChatFilter::Filter(message) : message;
        if (StartsWith(message, "@outside"))
            return WorldPosition(bot).isOverworld() ? ChatFilter::Filter(message) : message;
        if (StartsWith(message, "@inside"))
            return WorldPosition(bot).isOverworld() ? message : ChatFilter::Filter(message);
        if (StartsWith(message, "@bagfull"))
            return AI_VALUE(uint8, "bag space") > 99 ? ChatFilter::Filter(message) : message;
        if (StartsWith(message, "@bagalmostfull"))
            return AI_VALUE(uint8, "bag space") > 80 ? ChatFilter::Filter(message) : message;
        return message;
    }
};

class UsageChatFilter : public ChatFilter
{
public:
    UsageChatFilter(PlayerbotAI* ai) : ChatFilter(ai) {}

    std::string Filter(std::string message) override
    {
        if (StartsWith(message, "@use="))
            return Answer(message, UsageFor(message.substr(5), UsageKind::Use));
        if (StartsWith(message, "@sell="))
            return Answer(message, UsageFor(message.substr(6), UsageKind::Sell));
        if (StartsWith(message, "@need="))
            return Answer(message, UsageFor(message.substr(6), UsageKind::Need));
        if (StartsWith(message, "@greed="))
            return Answer(message, UsageFor(message.substr(7), UsageKind::Greed));
        return message;
    }

private:
    enum class UsageKind
    {
        Use,
        Sell,
        Need,
        Greed
    };

    // 0 = the value names no item, 1 = the bot does not take the item, 2 = it does.
    int UsageFor(std::string const& value, UsageKind kind)
    {
        std::set<std::string> const qualifiers = ChatHelper::parseItemQualifiers(value);
        if (qualifiers.empty())
            return 0;

        AiObjectContext* context = ai->GetAiObjectContext();
        ItemUsage const usage = AI_VALUE2(ItemUsage, "item usage", ItemQualifier(*qualifiers.begin()).GetQualifier());

        switch (kind)
        {
            case UsageKind::Use:
                return usage != ItemUsage::ITEM_USAGE_NONE && usage != ItemUsage::ITEM_USAGE_AH &&
                        usage != ItemUsage::ITEM_USAGE_BROKEN_AH && usage != ItemUsage::ITEM_USAGE_VENDOR
                    ? 2 : 1;
            case UsageKind::Sell:
                return usage == ItemUsage::ITEM_USAGE_AH || usage == ItemUsage::ITEM_USAGE_BROKEN_AH ||
                        usage == ItemUsage::ITEM_USAGE_VENDOR ? 2 : 1;
            case UsageKind::Need:
                return usage == ItemUsage::ITEM_USAGE_EQUIP || usage == ItemUsage::ITEM_USAGE_GUILD_TASK ||
                        usage == ItemUsage::ITEM_USAGE_BAD_EQUIP || usage == ItemUsage::ITEM_USAGE_FORCE_NEED
                    ? 2 : 1;
            case UsageKind::Greed:
                return usage == ItemUsage::ITEM_USAGE_SKILL || usage == ItemUsage::ITEM_USAGE_USE ||
                        usage == ItemUsage::ITEM_USAGE_DISENCHANT || usage == ItemUsage::ITEM_USAGE_BROKEN_AH ||
                        usage == ItemUsage::ITEM_USAGE_AH || usage == ItemUsage::ITEM_USAGE_VENDOR ||
                        usage == ItemUsage::ITEM_USAGE_FORCE_GREED
                    ? 2 : 1;
        }
        return 0;
    }

    std::string Answer(std::string const& message, int verdict)
    {
        if (verdict == 0)
            return message;
        if (verdict == 1)
            return std::string();
        std::string rest;
        if (AfterLink(message, rest))
            return rest;
        return ChatFilter::Filter(message);
    }
};

class TalentSpecChatFilter : public ChatFilter
{
public:
    TalentSpecChatFilter(PlayerbotAI* ai) : ChatFilter(ai) {}

    std::string Filter(std::string message) override
    {
        std::string const spec = ChatHelper::specName(ai->GetBot());
        if (spec.empty())
            return message;
        std::string const filter = "@" + spec;
        return StartsWith(message, filter) ? ChatFilter::Filter(message, filter) : message;
    }
};

class LocationChatFilter : public ChatFilter
{
public:
    LocationChatFilter(PlayerbotAI* ai) : ChatFilter(ai) {}

    std::string Filter(std::string message) override
    {
        if (message.empty() || message[0] != '@')
            return message;

        Player* bot = ai->GetBot();
        if (Map* map = bot->GetMap())
        {
            if (char const* name = map->GetMapName())
            {
                std::string const lowered = Lowered(name);
                if (!lowered.empty())
                {
                    std::string const filter = "@" + lowered;
                    if (StartsWith(message, filter))
                        return ChatFilter::Filter(message, filter);
                }
            }
        }

        std::string const loweredArea = Lowered(WorldPosition(bot).GetAreaName(true, true));
        if (loweredArea.empty())
            return message;
        std::string const area = "@" + loweredArea;
        return StartsWith(message, area) ? ChatFilter::Filter(message, area) : message;
    }
};

class RandomChatFilter : public ChatFilter
{
public:
    RandomChatFilter(PlayerbotAI* ai) : ChatFilter(ai) {}

    std::string Filter(std::string message) override
    {
        if (StartsWith(message, "@fixedrandom="))
            return Below(message, true, ValueAfter(message, "@fixedrandom="));
        if (StartsWith(message, "@fixedrandom"))
            return Below(message, true, "50");
        if (StartsWith(message, "@random="))
            return Below(message, false, ValueAfter(message, "@random="));
        if (StartsWith(message, "@random"))
            return Below(message, false, "50");
        return message;
    }

private:
    std::string Below(std::string const& message, bool fixed, std::string const& value)
    {
        uint32 number = 0;
        if (!ai::chatlink::ParseUnsigned(value, number))
            return message;
        uint32 const roll = fixed ? ai->GetFixedBotNumber(BotTypeNumber::CHATFILTER_NUMBER) : urand(0, 100);
        return roll < number ? ChatFilter::Filter(message) : message;
    }
};

class QuestChatFilter : public ChatFilter
{
public:
    QuestChatFilter(PlayerbotAI* ai) : ChatFilter(ai) {}

    std::string Filter(std::string message) override
    {
        if (!StartsWith(message, "@quest="))
            return message;

        std::string const value = message.substr(7);
        std::set<uint32> questIds = ChatHelper::ExtractAllQuestIds(value);
        if (questIds.empty())
        {
            uint32 id = 0;
            if (!QuestNumber(value, id))
                return message;
            questIds.insert(id);
        }

        std::set<uint32> const botQuests = ai->GetAllCurrentQuestIds();
        bool hasQuest = false;
        for (uint32 id : questIds)
            hasQuest = hasQuest || botQuests.count(id) != 0;
        if (!hasQuest)
            return message;

        std::string rest;
        if (AfterLink(message, rest))
            return rest;
        return ChatFilter::Filter(message);
    }
};

} // namespace

CompositeChatFilter::CompositeChatFilter(PlayerbotAI* ai) : ChatFilter(ai)
{
    filters.push_back(new StrategyChatFilter(ai));
    filters.push_back(new RoleChatFilter(ai));
    filters.push_back(new ClassChatFilter(ai));
    filters.push_back(new RaceChatFilter(ai));
    filters.push_back(new RtiChatFilter(ai));
    filters.push_back(new CombatTypeChatFilter(ai));
    filters.push_back(new LevelChatFilter(ai));
    filters.push_back(new GroupChatFilter(ai));
    filters.push_back(new GuildChatFilter(ai));
    filters.push_back(new StateChatFilter(ai));
    filters.push_back(new UsageChatFilter(ai));
    filters.push_back(new TalentSpecChatFilter(ai));
    filters.push_back(new LocationChatFilter(ai));
    filters.push_back(new RandomChatFilter(ai));
    filters.push_back(new GearChatFilter(ai));
    filters.push_back(new QuestChatFilter(ai));
}

CompositeChatFilter::~CompositeChatFilter()
{
    for (ChatFilter* filter : filters)
        delete filter;
}

std::string CompositeChatFilter::Filter(std::string message)
{
    // One pass applies every filter; a repeated pass lets a filter see a prefix another filter left behind
    // (`@level 10 @warrior follow`: the level filter runs after the class filter). A pass that changed nothing
    // cannot start changing the line later.
    for (std::size_t pass = 0; pass < filters.size() && !message.empty(); ++pass)
    {
        std::string const before = message;
        for (ChatFilter* filter : filters)
        {
            message = filter->Filter(message);
            if (message.empty())
                break;
        }
        if (message == before)
            break;
    }
    return message;
}
