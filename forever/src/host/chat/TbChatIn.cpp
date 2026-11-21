// S1-R2: the chat hook, the inboxes and their counters (see host/chat/TbChatIn.h for what this file is for).
//
// The rules of one line are in host/chat/TbChatInPure.h (core-free, tested by forever/tools/test_chat_in.cpp); this file only fills the
// facts from the core and owns the world's inboxes.
#include "host/chat/TbChatIn.h"

// The ForeverCore counterpart of ai/botpch.h, first, as for every file that reads the compat helpers: TbCompat_Unit.h's
// isRealPlayer_Helper is written against the whole core prelude (it is included from the legacy prelude there). Core headers only: this
// file needs no engine header, so it is the same in both builds.
#include "compat/botpch_forever.h"

#include "TbBotMgr.h"
#include "host/TbEngineBrain.h"
#include "host/cmd/TbCmdBinding.h"
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
#include "host/TbH3.h"          // h3::Rec, for the `.tb state` block
#endif

#include "Creature.h"
#include "Group.h"
#include "GroupReference.h"
#include "Map.h"
#include "Object.h"
#include "ObjectAccessor.h"
#include "PhasingHandler.h"
#include "Player.h"
#include "Position.h"
#include "ScriptMgr.h"
#include "SharedDefines.h"
#include "Unit.h"
#include "WorldSession.h"

#include "compat/TbCompat_Unit.h"   // isRealPlayer_Helper: needs the core types above

#include <map>
#include <mutex>

// The core's numbers this decision compares against, so a core that renumbers them fails here instead of dropping chat lines silently.
static_assert(unsigned(CHAT_MSG_PARTY) == TortoiseBots::chatin::KindParty, "CHAT_MSG_PARTY moved in the core");
static_assert(unsigned(CHAT_MSG_PARTY_LEADER) == TortoiseBots::chatin::KindPartyLeader, "CHAT_MSG_PARTY_LEADER moved in the core");
static_assert(unsigned(CHAT_MSG_WHISPER) == TortoiseBots::chatin::KindWhisper, "CHAT_MSG_WHISPER moved in the core");
static_assert(unsigned(LANG_ADDON) == TortoiseBots::chatin::LangAddon, "LANG_ADDON moved in the core");
static_assert(unsigned(LANG_ADDON_LOGGED) == TortoiseBots::chatin::LangAddonLogged, "LANG_ADDON_LOGGED moved in the core");

namespace TortoiseBots
{
namespace chatin
{
namespace
{
// The bot's guid counter is the key, as the engine brain knows it (`Brain::guidLow`, the action log's key): unique per character and stable
// while it is in the world.
using BotKey = std::uint32_t;

BotKey KeyOf(ObjectGuid guid) { return BotKey(guid.GetCounter()); }

struct Box
{
    Inbox inbox;
};

// One lock for every box: a line may be pushed by a script that calls Player::Whisper off the world thread while the world thread drains
// another bot's box or prints `.tb state`.
std::mutex& Lock()
{
    static std::mutex mutex;
    return mutex;
}

std::map<BotKey, Box>& Boxes()
{
    static std::map<BotKey, Box> boxes;
    return boxes;
}

bool Authorized(Player* bot, Player* sender)
{
    // D2: the bot's master, the commander a binding names, or a member of the bot's own group (the legacy rule of
    // PlayerbotAIPackets.cpp:376-384). Not a raid member who is not in the group, not a stranger: neither reaches the engine.
    if (!bot || !sender)
        return false;
    if (BotMgr::Instance().MasterOf(bot->GetGUID()) == sender->GetGUID())
        return true;
    if (cmd::IsCommandedBy(sender, bot))
        return true;
    Group* group = bot->GetGroup();
    return group && group->IsMember(sender->GetGUID());
}

bool HasBrain(ObjectGuid bot)
{
    bool away = false, blocked = false, hasBrain = false;
    uint32 awaySeconds = 0;
    std::string blockedWhy;
    BotMgr::Instance().FollowStatus(bot, away, awaySeconds, blocked, blockedWhy, hasBrain);
    return hasBrain;
}

// Judge one line for one bot; an accepted line joins the bot's inbox. Returns the verdict (the hook ignores it, `.tb hear` prints it).
Verdict Consider(Player* bot, Player* sender, unsigned kind, unsigned lang, std::string const& text, bool injected)
{
    Verdict verdict;
    if (!bot || !sender)
        return verdict;

    ChatInFacts facts;
    facts.kind = kind;
    facts.lang = lang;
    facts.senderIsSelf = sender == bot;
    facts.senderReal = isRealPlayer_Helper(sender);
    facts.authorized = Authorized(bot, sender);
    facts.engine = engine::Built() && HasBrain(bot->GetGUID());
    facts.injected = injected;
    facts.text = text;
    verdict = Judge(facts);

    std::lock_guard<std::mutex> guard(Lock());
    Box& box = Boxes()[KeyOf(bot->GetGUID())];
    box.inbox.Note(verdict.code);
    if (verdict.accepted())
    {
        Envelope line;
        line.senderHigh = sender->GetGUID().GetRawValue(1);
        line.senderLow = sender->GetGUID().GetRawValue(0);
        line.kind = verdict.kind;
        line.lang = lang;
        line.text = text;
        line.injected = injected;
        box.inbox.Push(line);
    }
    return verdict;
}

// The PlayerScript the core's chat handlers call. Neither overload writes the text: the line is copied into the inbox only.
class tortoisebots_chat : public PlayerScript
{
public:
    tortoisebots_chat() : PlayerScript("tortoisebots_chat") { }

    // Player::Whisper (Player.cpp): a whisper to one player. The receiver is a bot only when BotMgr logged it in with a headless session.
    void OnChat(Player* player, uint32 type, uint32 lang, std::string& text, Player* receiver) override
    {
        if (!engine::Built() || !player || !receiver || !BotMgr::Instance().IsBot(receiver->GetGUID()))
            return;
        Consider(receiver, player, type, lang, text, false);
    }

    // Handlers/ChatHandler.cpp: a party line (a leader's line arrives as CHAT_MSG_PARTY_LEADER). Every bot in the group is a receiver: a
    // bot party's own members talk through their headless sessions, and those senders are refused as not real.
    void OnChat(Player* player, uint32 type, uint32 lang, std::string& text, Group* group) override
    {
        if (!engine::Built() || !player || !group)
            return;
        for (GroupReference const& reference : group->GetMembers())
        {
            Player* member = reference.GetSource();
            if (!member || !BotMgr::Instance().IsBot(member->GetGUID()))
                continue;
            Consider(member, player, type, lang, text, false);
        }
    }
};
}

void AddScripts()
{
    new tortoisebots_chat();
}

bool Pop(std::uint32_t botKey, Envelope& out)
{
    std::lock_guard<std::mutex> guard(Lock());
    auto itr = Boxes().find(botKey);
    return itr != Boxes().end() && itr->second.inbox.Pop(out);
}

void Forget(ObjectGuid bot)
{
    std::lock_guard<std::mutex> guard(Lock());
    Boxes().erase(KeyOf(bot));
}

Verdict Hear(Player* bot, Player* sender, unsigned kind, std::string const& text)
{
    return Consider(bot, sender, kind, LANG_UNIVERSAL, text, true);
}

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
void AppendState(h3::Rec& rec, ObjectGuid bot)
{
    std::uint64_t accepted = 0, refused = 0, dropped = 0;
    bool hasLast = false;
    Code last = Code::Kind;
    {
        std::lock_guard<std::mutex> guard(Lock());
        auto itr = Boxes().find(KeyOf(bot));
        if (itr != Boxes().end())
        {
            accepted = itr->second.inbox.Accepted();
            refused = itr->second.inbox.Refused();
            dropped = itr->second.inbox.Dropped();
            hasLast = itr->second.inbox.HasLast();
            last = itr->second.inbox.Last();
        }
    }
    rec.P("chatin", { std::to_string(accepted), std::to_string(refused), std::to_string(dropped) });
    rec.S("chatlast", hasLast ? CodeName(last) : "");
}
#endif
}
}
