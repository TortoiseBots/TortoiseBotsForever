// Raid chat calls: a narrow, opt-in exception to the module's silence in group chat. A bot says one of six
// lines ("Living Bomb on me!", "Polymorph on the {rt4} sheep. Don't break it.") to its party or raid, and only while
// a real player is in that group to read it. The rules (rate limits, the crowd-control set, the wipe test) are in
// TbRaidChatPure.h; this file only translates game state into them.
//
// Two of the three hooks (a bot's cast, a unit's death) run on a map thread. Each reads only the unit in hand and
// the actor's own group reference, and queues plain values including that group's id; the world tick resolves the
// group by that id, checks the audience, runs the rate limits and sends. No member list is read off the world thread.
#include "host/TbHostRaidChat.h"
#include "host/TbRaidChatPure.h"
#include "host/TbText.h"

#include "playerbot/BombRunoutPolicy.h"

#include "ChatPackets.h"
#include "Config.h"
#include "Creature.h"
#include "DB2Stores.h"
#include "Group.h"
#include "GroupMgr.h"
#include "Log.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "ScriptMgr.h"
#include "SharedDefines.h"
#include "Spell.h"
#include "SpellAuras.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "World.h"
#include "WorldSession.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

namespace TortoiseBots
{
namespace raidchat
{
namespace
{
std::int64_t constexpr kTickMs = 1000;
std::int64_t constexpr kCcConfirmMs = 1500;
std::int64_t constexpr kStateIdleMs = 600000;
std::size_t constexpr kMaxCcTracksPerBot = 2;
std::size_t constexpr kMaxPendingCc = 128;
std::size_t constexpr kMaxPendingCalls = 64;
std::uint8_t constexpr kStatePruneTicks = 60;

// The five switches are read on a map thread by the two hooks; LoadConfig writes them on the world thread.
std::atomic<bool> s_enabled{false};
std::atomic<bool> s_bombs{true};
std::atomic<bool> s_charm{true};
std::atomic<bool> s_cc{true};
std::atomic<bool> s_boss{true};

pure::Limits s_limits;
std::vector<std::uint32_t> s_bombIds;   // the ids that exist on this core, bit i of BotState::bombBits
std::unordered_set<std::uint32_t> s_optOut;
std::uint64_t s_sent[pure::kEventCount] = {};
std::uint64_t s_dropped[static_cast<std::size_t>(pure::Verdict::WipeGap) + 1] = {};

struct CcTrack
{
    ObjectGuid target;
    std::uint32_t spellId = 0;
    std::int64_t castMs = 0;
    std::int64_t expiresMs = -1;   // the applied aura's end; -1 while unknown, so nothing can be a break yet
    bool confirmed = false;
    pure::Origin origin;
};

struct BotState
{
    pure::BotLog log;
    std::uint64_t bombBits = 0;
    bool charmed = false;
    std::vector<CcTrack> cc;
    std::int64_t touchedMs = 0;
};

struct GroupState
{
    pure::GroupLog log;
    std::int64_t touchedMs = 0;
};

std::unordered_map<ObjectGuid, BotState> s_bots;
std::unordered_map<ObjectGuid, GroupState> s_groups;

// A cast and a death reach the module on a map thread; the tick takes them here. They name the group the actor was
// in when the event happened and the map instance it happened on, so a party change before the drain cannot
// re-address the line. The world tick resolves that group and every member read from it.
struct PendingCc
{
    ObjectGuid bot;
    ObjectGuid target;
    std::uint32_t spellId = 0;
    std::int64_t castMs = 0;
    pure::Origin origin;
};

struct PendingCall
{
    ObjectGuid group;            // the group the credited or dead player was in at the event
    pure::Event event = pure::Event::BossDown;
    std::uint64_t subject = 0;   // the boss's entry, or the wipe's map id
    std::uint32_t mapId = 0;
    std::int32_t instanceId = 0;
};

std::mutex s_pendingLock;
std::vector<PendingCc> s_pendingCc;
std::vector<PendingCall> s_pendingCalls;

std::int64_t s_tickAccumMs = 0;
std::uint8_t s_tickCount = 0;

std::int64_t NowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
}

bool IsBotPlayer(Player* player)
{
    WorldSession* session = player ? player->GetSession() : nullptr;
    return session != nullptr && session->IsBot();
}

// A real player who is in the world, has not opted out and is still in the group the line goes to: the delivery
// audience, and the only player who may enable the calls for the group.
bool AudienceMember(Group* group, Player* player)
{
    if (!group || !player)
        return false;
    WorldSession* session = player->GetSession();
    if (!session)
        return false;
    pure::Audience member;
    member.inWorld = player->IsInWorld();
    member.bot = session->IsBot();
    member.optedOut = OptedOut(session->GetBattlenetAccountId());
    member.activeGroup = player->GetGroup() == group;
    return pure::CountsAsAudience(member);
}

pure::Origin OriginOf(Group* group, Map* map)
{
    pure::Origin origin;
    origin.group = group ? group->GetGUID().GetCounter() : 0;
    origin.mapId = map ? map->GetId() : 0;
    origin.instanceId = map ? static_cast<std::int32_t>(map->GetInstanceId()) : 0;
    return origin;
}

// The world tick calls this: the group, its members and the audience are all world-thread reads.
bool EligibleGroup(Group* group, Player*& localeReceiver)
{
    localeReceiver = nullptr;
    if (!group)
        return false;
    Player* leader = ObjectAccessor::FindConnectedPlayer(group->GetLeaderGUID());
    if (AudienceMember(group, leader))
        localeReceiver = leader;
    for (GroupReference const& ref : group->GetMembers())
    {
        Player* member = ref.GetSource();
        if (!AudienceMember(group, member))
            continue;
        if (!localeReceiver)
            localeReceiver = member;
    }
    return localeReceiver != nullptr;
}

// The bot that says the line: the first of the group's bots still standing on the instance the event happened on.
// World thread only.
Player* FirstBotOnMap(Group* group, std::uint32_t mapId, std::int32_t instanceId)
{
    for (GroupReference const& ref : group->GetMembers())
    {
        Player* member = ref.GetSource();
        if (!member || !member->IsInWorld() || !IsBotPlayer(member))
            continue;
        Map* map = member->GetMap();
        if (map && map->GetId() == mapId && static_cast<std::int32_t>(map->GetInstanceId()) == instanceId)
            return member;
    }
    return nullptr;
}

// The wipe test counts the group's members on the instance the death happened on, after the core has marked the
// victim dead; a hook-time count would need the dying unit special-cased. A priest in Spirit of Redemption still
// has a living body, but the aura ends the death without another event, so the body counts as lost now.
// World thread only.
bool WipeOnMap(Group* group, std::uint32_t mapId, std::int32_t instanceId)
{
    std::uint32_t onMap = 0;
    std::uint32_t dead = 0;
    for (GroupReference const& ref : group->GetMembers())
    {
        Player* member = ref.GetSource();
        if (!member || !member->IsInWorld())
            continue;
        Map* map = member->GetMap();
        if (!map || map->GetId() != mapId || static_cast<std::int32_t>(map->GetInstanceId()) != instanceId)
            continue;
        ++onMap;
        if (pure::CountsDeadForWipe(member->IsAlive(), member->HasAuraType(SPELL_AURA_SPIRIT_OF_REDEMPTION)))
            ++dead;
    }
    return pure::IsWipe(onMap, dead);
}

std::string SpellName(std::uint32_t spellId, std::uint8_t locale)
{
    SpellInfo const* info = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!info || !info->SpellName)
        return std::to_string(spellId);
    LocaleConstant const wanted = locale < TOTAL_LOCALES ? static_cast<LocaleConstant>(locale) : LOCALE_enUS;
    char const* name = (*info->SpellName)[wanted];
    if (!name || !*name)
        name = (*info->SpellName)[LOCALE_enUS];
    return name ? std::string(name) : std::to_string(spellId);
}

std::string CreatureName(Creature* creature, std::uint8_t locale)
{
    std::string name = tbtext::CreatureName(creature->GetEntry(), locale);
    if (name.empty())
        name = creature->GetName();
    return name;
}

BotState& StateOf(ObjectGuid guid, std::int64_t now)
{
    BotState& state = s_bots[guid];
    state.touchedMs = now;
    return state;
}

GroupState& GroupStateOf(Group* group, std::int64_t now)
{
    GroupState& state = s_groups[group->GetGUID()];
    state.touchedMs = now;
    return state;
}

void ClearState()
{
    s_bots.clear();
    s_groups.clear();
    std::fill_n(s_sent, pure::kEventCount, 0);
    std::fill_n(s_dropped, static_cast<std::size_t>(pure::Verdict::WipeGap) + 1, 0);
    s_tickAccumMs = 0;
    s_tickCount = 0;
    std::lock_guard<std::mutex> lock(s_pendingLock);
    s_pendingCc.clear();
    s_pendingCalls.clear();
}

void Say(Player* bot, Group* group, pure::Event event, std::uint64_t subject, std::vector<std::string> args,
    Player* localeReceiver, std::int64_t now)
{
    if (!bot || !group || !localeReceiver)
        return;
    Map* map = bot->GetMap();
    if (!map || map->IsBattlegroundOrArena())
        return;
    BotState& botState = StateOf(bot->GetGUID(), now);
    GroupState& groupState = GroupStateOf(group, now);
    std::uint64_t const carrier = bot->GetGUID().GetCounter();
    pure::Verdict const verdict = pure::Check(botState.log, groupState.log, event, subject, now, s_limits, carrier);
    if (verdict != pure::Verdict::Send)
    {
        ++s_dropped[static_cast<std::size_t>(verdict)];
        return;
    }
    std::string const text = tbtext::For(localeReceiver, pure::EventKey(event), args);
    if (text.empty())
        return;
    WorldPackets::Chat::Chat packet;
    packet.Initialize(group->isRaidGroup() ? CHAT_MSG_RAID : CHAT_MSG_PARTY, LANG_UNIVERSAL, bot, nullptr, text);
    WorldPacket const* data = packet.Write();
    for (GroupReference const& ref : group->GetMembers())
    {
        Player* member = ref.GetSource();
        if (AudienceMember(group, member))
            member->SendDirectMessage(data);
    }
    pure::Record(botState.log, groupState.log, event, subject, now, s_limits, carrier);
    ++s_sent[static_cast<std::size_t>(event)];
    TC_LOG_DEBUG("tortoisebots", "raid chat {}: {} {}", bot->GetName(), pure::EventKey(event), subject);
}

std::vector<std::string> CcArgs(Group* group, Player* localeReceiver, std::uint32_t spellId, Creature* target)
{
    std::uint8_t const locale = tbtext::LocaleOf(localeReceiver);
    int slot = -1;
    for (std::uint8_t symbol = 0; symbol < TARGET_ICONS_COUNT; ++symbol)
    {
        if (group->GetTargetIcon(symbol) == target->GetGUID())
        {
            slot = symbol;
            break;
        }
    }
    return { SpellName(spellId, locale), pure::IconToken(slot), CreatureName(target, locale) };
}

void WriteCcTracks(Player* bot, BotState& state, Group* group, Player* localeReceiver, std::int64_t now)
{
    Map* map = bot->GetMap();
    pure::Origin const origin = OriginOf(group, map);
    for (std::size_t index = 0; index < state.cc.size();)
    {
        CcTrack& track = state.cc[index];
        if (!map || !pure::SameOrigin(track.origin, origin))
        {
            state.cc.erase(state.cc.begin() + index);
            continue;
        }
        Creature* target = map->GetCreature(track.target);
        if (!target)
        {
            state.cc.erase(state.cc.begin() + index);
            continue;
        }
        Aura* aura = target->GetAura(track.spellId, bot->GetGUID());
        bool const present = aura != nullptr;
        if (!track.confirmed)
        {
            if (present)
            {
                track.confirmed = true;
                track.expiresMs = pure::AuraExpiry(now, aura->GetDuration());
                Say(bot, group, pure::Event::CcApplied, target->GetGUID().GetCounter(),
                    CcArgs(group, localeReceiver, track.spellId, target), localeReceiver, now);
            }
            else if (now - track.castMs > kCcConfirmMs)
            {
                state.cc.erase(state.cc.begin() + index);
                continue;
            }
            if (!track.confirmed)
            {
                ++index;
                continue;
            }
        }
        if (aura)
            track.expiresMs = pure::AuraExpiry(now, aura->GetDuration());
        if (pure::CcBrokeEarly(present, target->IsAlive(), target->IsInCombat(), now, track.expiresMs))
        {
            Say(bot, group, pure::Event::CcBroke, target->GetGUID().GetCounter(),
                CcArgs(group, localeReceiver, track.spellId, target), localeReceiver, now);
            state.cc.erase(state.cc.begin() + index);
            continue;
        }
        if (!present)
        {
            state.cc.erase(state.cc.begin() + index);
            continue;
        }
        ++index;
    }
}

void RunBotTick(Player* bot, Group* group, Player* localeReceiver, std::int64_t now)
{
    BotState& state = StateOf(bot->GetGUID(), now);
    if (!bot->IsAlive())
    {
        state.bombBits = 0;
        state.charmed = false;
        state.cc.clear();
        return;
    }
    if (s_bombs)
    {
        std::uint64_t bits = 0;
        std::uint8_t const locale = tbtext::LocaleOf(localeReceiver);
        for (std::size_t index = 0; index < s_bombIds.size(); ++index)
        {
            std::uint32_t const spellId = s_bombIds[index];
            if (!bot->HasAura(spellId))
                continue;
            bits |= 1ull << index;
            if (state.bombBits & (1ull << index))
                continue;
            Say(bot, group, pure::Event::Bomb, spellId, { SpellName(spellId, locale) }, localeReceiver, now);
        }
        state.bombBits = bits;
    }
    if (s_charm)
    {
        bool const charmed = bot->IsCharmed() && bot->GetCharmerGUID().IsCreatureOrVehicle();
        if (charmed && !state.charmed)
            Say(bot, group, pure::Event::Charmed, 0, {}, localeReceiver, now);
        state.charmed = charmed;
    }
    if (s_cc)
        WriteCcTracks(bot, state, group, localeReceiver, now);
}

void DrainPending(std::int64_t now)
{
    std::vector<PendingCc> casts;
    std::vector<PendingCall> calls;
    {
        std::lock_guard<std::mutex> lock(s_pendingLock);
        casts.swap(s_pendingCc);
        calls.swap(s_pendingCalls);
    }
    if (s_cc)
    {
        for (PendingCc const& cast : casts)
        {
            Player* bot = ObjectAccessor::FindConnectedPlayer(cast.bot);
            if (!bot || !bot->IsInWorld())
                continue;
            Group* group = bot->GetGroup();
            Map* map = bot->GetMap();
            Player* localeReceiver = nullptr;
            if (!group || !map || !EligibleGroup(group, localeReceiver))
                continue;
            pure::Origin const origin = OriginOf(group, map);
            if (!pure::SameOrigin(cast.origin, origin))
                continue;
            BotState& state = StateOf(bot->GetGUID(), now);
            if (state.cc.size() >= kMaxCcTracksPerBot)
                state.cc.erase(state.cc.begin());
            state.cc.push_back({ cast.target, cast.spellId, cast.castMs, -1, false, origin });
        }
    }
    if (!s_boss)
        return;
    for (PendingCall const& call : calls)
    {
        Group* group = sGroupMgr->GetGroupByGUID(call.group);
        Player* localeReceiver = nullptr;
        if (!group || !EligibleGroup(group, localeReceiver))
            continue;
        if (call.event == pure::Event::Wipe && !WipeOnMap(group, call.mapId, call.instanceId))
            continue;
        Player* speaker = FirstBotOnMap(group, call.mapId, call.instanceId);
        if (!speaker)
            continue;
        std::vector<std::string> args;
        if (call.event == pure::Event::BossDown)
            args.push_back(tbtext::CreatureName(static_cast<std::uint32_t>(call.subject), tbtext::LocaleOf(localeReceiver)));
        Say(speaker, group, call.event, call.subject, args, localeReceiver, now);
    }
}

void PruneState(std::int64_t now)
{
    for (auto it = s_bots.begin(); it != s_bots.end();)
    {
        if (now - it->second.touchedMs > kStateIdleMs)
            it = s_bots.erase(it);
        else
            ++it;
    }
    for (auto it = s_groups.begin(); it != s_groups.end();)
    {
        if (now - it->second.touchedMs > kStateIdleMs)
            it = s_groups.erase(it);
        else
            ++it;
    }
}

void Tick(std::int64_t now)
{
    if (++s_tickCount >= kStatePruneTicks)
    {
        s_tickCount = 0;
        PruneState(now);
    }
    DrainPending(now);
    std::unordered_set<ObjectGuid> visitedGroups;
    for (auto const& itr : sWorld->GetAllSessions())
    {
        WorldSession* session = itr.second;
        Player* player = session ? session->GetPlayer() : nullptr;
        if (!player || !player->IsInWorld() || session->IsBot())
            continue;
        Group* group = player->GetGroup();
        if (!group || !visitedGroups.insert(group->GetGUID()).second)
            continue;
        Player* localeReceiver = nullptr;
        if (!EligibleGroup(group, localeReceiver))
            continue;
        for (GroupReference const& ref : group->GetMembers())
        {
            Player* member = ref.GetSource();
            if (!member || !member->IsInWorld() || !IsBotPlayer(member))
                continue;
            RunBotTick(member, group, localeReceiver, now);
        }
    }
}

// The two hooks queue here; the world tick resolves the group and the speaker.
void QueueCall(PendingCall const& call)
{
    std::lock_guard<std::mutex> lock(s_pendingLock);
    if (s_pendingCalls.size() < kMaxPendingCalls)
        s_pendingCalls.push_back(call);
}

class RaidChatWorldScript final : public WorldScript
{
public:
    RaidChatWorldScript() : WorldScript("tortoisebots_raidchat_tick") { }

    void OnUpdate(std::uint32_t diff) override
    {
        if (!s_enabled)
            return;
        s_tickAccumMs += static_cast<std::int64_t>(diff);
        if (s_tickAccumMs < kTickMs)
            return;
        s_tickAccumMs %= kTickMs;
        Tick(NowMs());
    }
};

class RaidChatPlayerScript final : public PlayerScript
{
public:
    RaidChatPlayerScript() : PlayerScript("tortoisebots_raidchat_player") { }

    void OnSpellCast(Player* player, Spell* spell, bool /*skipCheck*/) override
    {
        if (!s_enabled)
            return;
        if (!s_cc || !player || !spell || spell->IsTriggered() || !IsBotPlayer(player))
            return;
        SpellInfo const* info = spell->GetSpellInfo();
        if (!info || !pure::IsCalledOutCc(info->GetAllEffectsMechanicMask(), info->Mechanic))
            return;
        Unit* target = spell->m_targets.GetUnitTarget();
        Creature* creature = target ? target->ToCreature() : nullptr;
        if (!creature || !player->IsHostileTo(creature))
            return;
        Group* group = player->GetGroup();
        Map* map = player->GetMap();
        if (!group || !map)
            return;
        PendingCc cast{ player->GetGUID(), creature->GetGUID(), info->Id, NowMs(), OriginOf(group, map) };
        std::lock_guard<std::mutex> lock(s_pendingLock);
        if (s_pendingCc.size() < kMaxPendingCc)
            s_pendingCc.push_back(cast);
    }
};

class RaidChatUnitScript final : public UnitScript
{
public:
    RaidChatUnitScript() : UnitScript("tortoisebots_raidchat_unit") { }

    void OnUnitDeath(Unit* victimUnit, Unit* /*killer*/) override
    {
        if (!s_enabled)
            return;
        if (!s_boss || !victimUnit)
            return;
        Map* map = victimUnit->GetMap();
        if (!map)
            return;
        std::uint32_t const mapId = map->GetId();
        std::int32_t const instanceId = static_cast<std::int32_t>(map->GetInstanceId());
        if (Creature* victim = victimUnit->ToCreature())
        {
            if (!victim->IsDungeonBoss() && !victim->isWorldBoss())
                return;
            // Kill credit belongs to every group on the tap list, not to the one that landed the last hit.
            for (ObjectGuid const& tapperGuid : victim->GetTapList())
            {
                Player* tapper = ObjectAccessor::GetPlayer(*victim, tapperGuid);
                if (!tapper || !tapper->IsInWorld())
                    continue;
                Group* group = tapper->GetGroup();
                if (!group)
                    continue;
                QueueCall({ group->GetGUID(), pure::Event::BossDown, victim->GetEntry(), mapId, instanceId });
            }
            return;
        }
        Player* victim = victimUnit->ToPlayer();
        if (!victim || !map->Instanceable())
            return;
        Group* group = victim->GetGroup();
        if (!group)
            return;
        QueueCall({ group->GetGUID(), pure::Event::Wipe, mapId, mapId, instanceId });
    }
};

void AppendIds(std::string& out, std::vector<std::uint32_t> const& ids)
{
    if (ids.empty())
    {
        out += "none";
        return;
    }
    for (std::size_t index = 0; index < ids.size(); ++index)
    {
        if (index)
            out += " ";
        out += std::to_string(ids[index]);
    }
}
} // namespace

void LoadConfig()
{
    s_bombs = sConfigMgr->GetBoolDefault("TortoiseBots.RaidChat.Bombs", true);
    s_charm = sConfigMgr->GetBoolDefault("TortoiseBots.RaidChat.Charm", true);
    s_cc = sConfigMgr->GetBoolDefault("TortoiseBots.RaidChat.CrowdControl", true);
    s_boss = sConfigMgr->GetBoolDefault("TortoiseBots.RaidChat.Boss", true);
    s_limits.botGapMs = std::clamp<std::int32_t>(sConfigMgr->GetIntDefault("TortoiseBots.RaidChat.BotCooldownSeconds", 8), 2, 120) * 1000;
    s_limits.groupGapMs = std::clamp<std::int32_t>(sConfigMgr->GetIntDefault("TortoiseBots.RaidChat.GroupGapSeconds", 3), 1, 30) * 1000;
    s_limits.groupPerMinute = static_cast<std::uint32_t>(std::clamp<std::int32_t>(sConfigMgr->GetIntDefault("TortoiseBots.RaidChat.GroupPerMinute", 6), 1, 30));

    // The list carries a Turtle id; on a core without it the id is simply not watched.
    s_bombIds.clear();
    std::vector<std::uint32_t> missing;
    for (std::uint32_t const spellId : ai::kRaidBombSpellIds)
    {
        if (sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE))
            s_bombIds.push_back(spellId);
        else
            missing.push_back(spellId);
    }

    bool const enabled = sConfigMgr->GetBoolDefault("TortoiseBots.RaidChat.Enable", false);
    s_enabled = enabled;
    if (!enabled)
        ClearState();

    std::string known;
    AppendIds(known, s_bombIds);
    std::string unknown;
    AppendIds(unknown, missing);
    TC_LOG_INFO("tortoisebots", "TortoiseBots: raid chat {}; bomb ids known here: {}; missing: {}",
        enabled ? "on" : "off", known, unknown);
}

void AddScripts()
{
    new RaidChatWorldScript();
    new RaidChatPlayerScript();
    new RaidChatUnitScript();
}

bool Enabled()
{
    return s_enabled;
}

void SetOptOut(std::uint32_t bnet, bool optOut)
{
    if (!bnet)
        return;
    if (optOut)
        s_optOut.insert(bnet);
    else
        s_optOut.erase(bnet);
}

bool OptedOut(std::uint32_t bnet)
{
    return bnet != 0 && s_optOut.count(bnet) != 0;
}

std::string StatusLine()
{
    std::string line = "raidchat: enabled=" + std::to_string(s_enabled ? 1 : 0);
    line += " bombs=" + std::to_string(s_bombs ? 1 : 0);
    line += " charm=" + std::to_string(s_charm ? 1 : 0);
    line += " cc=" + std::to_string(s_cc ? 1 : 0);
    line += " boss=" + std::to_string(s_boss ? 1 : 0);
    line += " bomb_ids=";
    AppendIds(line, s_bombIds);
    line += " sent=";
    for (std::size_t event = 0; event < pure::kEventCount; ++event)
    {
        if (event)
            line += ",";
        line += pure::EventKey(static_cast<pure::Event>(event));
        line += ":" + std::to_string(s_sent[event]);
    }
    line += " dropped=";
    for (std::size_t verdict = static_cast<std::size_t>(pure::Verdict::BotGap);
        verdict <= static_cast<std::size_t>(pure::Verdict::WipeGap); ++verdict)
    {
        if (verdict != static_cast<std::size_t>(pure::Verdict::BotGap))
            line += ",";
        line += pure::VerdictKey(static_cast<pure::Verdict>(verdict));
        line += ":" + std::to_string(s_dropped[verdict]);
    }
    line += " groups=" + std::to_string(s_groups.size());
    return line;
}

} // namespace raidchat
} // namespace TortoiseBots
