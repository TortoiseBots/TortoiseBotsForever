// The free-bot guild driver: accept/stay/found on the host tick and the owner's guild management
// whispers. The decisions are in host/TbHostGuildJoinPure.h (core-free, tested); this file fills the facts from
// the core and calls the guild host seams (host/TbHostGuild.h).
#include "host/TbHostGuildJoin.h"
#include "host/TbHostGuild.h"
#include "host/TbHostAltGuild.h"
#include "host/TbHostGuildOrderAccess.h"
#include "host/claim/TbClaim.h"
#include "host/TbHostGuildJoinPure.h"
#include "host/TbHostGuildRequestPure.h"
#include "host/TbText.h"
#include "runtime/HireLifecycle.h"
#include "TbBotMgr.h"
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
#include "playerbot/PlayerbotAIConfig.h"
#endif

#include "CharacterCache.h"
#include "CellImpl.h"
#include "Creature.h"
#include "GameTime.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "Guild.h"
#include "GuildMgr.h"
#include "Group.h"
#include "Log.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "PetitionMgr.h"
#include "Player.h"
#include "SharedDefines.h"
#include "World.h"
#include "WorldSession.h"

#include <list>
#include <string>
#include <unordered_map>
#include <vector>

namespace tbhost
{
namespace guildjoin
{

namespace
{

// How close a petitioner NPC must stand for the buy and turn-in legs, and a signer for a charter signature. The
// core checks no distance for a signature, so this is the "nearby" the bot keeps.
constexpr float kPetitionerRangeYd = 30.0f;
constexpr float kSignerRangeYd = 30.0f;

// A refused accept stays refused for a while (the invite is not cleared by the core on every refusal), a refused
// charter is not retried every few seconds (a taken name or a full bag would otherwise log forever), and the
// founding legs scan the grid, so neither runs more than once a few seconds per bot.
constexpr uint32_t kAcceptRetryMs = 30000;
constexpr uint32_t kFoundingIntervalMs = 5000;
constexpr uint32_t kCharterRefusedRetryMs = 600000;

// The refusal reason of a roster word in a guild whose bots share one rank; the
// handler answers it with its own whisper line.
char const* const kMixedGuildReason = "mixed-guild";

struct BotTimers
{
    uint32_t acceptRetryMs = 0;
    uint32_t nextFoundingMs = 0;
};

std::unordered_map<uint32_t, BotTimers>& Timers()
{
    static std::unordered_map<uint32_t, BotTimers> timers;
    return timers;
}

BotTimers& TimersOf(Player* bot)
{
    return Timers()[bot->GetGUID().GetCounter()];
}

// InviteAcceptable for this bot and that guild, read from the core: the guild exists, the side (or two-side guilds)
// and the member line. Every accept path asks it.
bool AcceptableFor(Player* bot, uint32_t guildId)
{
    Guild const* guild = guildId ? sGuildMgr->GetGuildById(guildId) : nullptr;
    if (!guild)
        return false;
    Team const leaderTeam = sCharacterCache->GetCharacterTeamByGuid(guild->GetLeaderGUID());
    bool const sameTeam = static_cast<uint32_t>(leaderTeam) == bot->GetTeam();
    bool const twoSideGuilds = sWorld->getBoolConfig(CONFIG_ALLOW_TWO_SIDE_INTERACTION_GUILD);
    return InviteAcceptable(bot->GetGuildId() != 0, true, sameTeam, twoSideGuilds, guild->GetMembersCount());
}

// The player a party bot acts for: a hire's recorded hirer (the hire ledger, never the current master), else its
// master. Empty when it has none.
ObjectGuid OwnerOf(Player* bot, bool& isHire)
{
    isHire = TortoiseBots::HireLifecycle::Instance().IsHired(bot->GetGUID());
    return isHire ? TortoiseBots::HireLifecycle::Instance().GetMaster(bot->GetGUID())
                  : TortoiseBots::BotMgr::Instance().MasterOf(bot->GetGUID());
}

Creature* FindNearestPetitioner(Player* bot)
{
    if (!bot || !bot->IsInWorld() || !bot->FindMap())
        return nullptr;
    std::list<Creature*> creatures;
    Trinity::AnyUnitInObjectRangeCheck check(bot, kPetitionerRangeYd);
    Trinity::CreatureListSearcher<Trinity::AnyUnitInObjectRangeCheck> searcher(bot, creatures, check);
    Cell::VisitGridObjects(bot, searcher, kPetitionerRangeYd);

    Creature* best = nullptr;
    float bestDist = kPetitionerRangeYd + 1.0f;
    for (Creature* creature : creatures)
    {
        if (!creature || !creature->IsAlive() || !creature->HasNpcFlag(UNIT_NPC_FLAG_PETITIONER))
            continue;
        if (!creature->InSamePhase(bot) || bot->IsHostileTo(creature))
            continue;
        float const dist = bot->GetDistance(creature);
        if (dist <= kPetitionerRangeYd && dist < bestDist)
        {
            bestDist = dist;
            best = creature;
        }
    }
    return best;
}

bool MemberGuidByName(uint64_t guildId, std::string rawName, ObjectGuid& out)
{
    if (!guildId || !normalizePlayerName(rawName))
        return false;
    Guild const* guild = sGuildMgr->GetGuildById(guildId);
    if (!guild)
        return false;
    for (auto const& [guid, member] : guild->GetMembers())
    {
        if (member.GetName() == rawName)
        {
            out = guid;
            return true;
        }
    }
    return false;
}

namespace tbtext = TortoiseBots::tbtext;

// The invite leg: accept what the policy allows, decline the rest so an unwanted invite does not sit on the bot
// and get re-read every tick.
void AcceptOrDecline(Player* bot)
{
    if (bot->GetGuildId() != 0)
        return;
    uint32_t const invited = static_cast<uint32_t>(bot->GetGuildIdInvited());
    if (!invited)
        return;

    BotTimers& timers = TimersOf(bot);
    uint32_t const nowMs = GameTime::GetGameTimeMS();
    if (timers.acceptRetryMs && nowMs < timers.acceptRetryMs)
        return;

    Guild const* guild = sGuildMgr->GetGuildById(invited);
    if (!guild)
    {
        std::string why;
        tbhost::guild::DeclineInvite(bot, &why);
        return;
    }

    Team const leaderTeam = sCharacterCache->GetCharacterTeamByGuid(guild->GetLeaderGUID());
    bool const sameTeam = static_cast<uint32_t>(leaderTeam) == bot->GetTeam();
    bool const twoSideGuilds = sWorld->getBoolConfig(CONFIG_ALLOW_TWO_SIDE_INTERACTION_GUILD);

    if (!InviteAcceptable(false, true, sameTeam, twoSideGuilds, guild->GetMembersCount()))
    {
        std::string why;
        tbhost::guild::DeclineInvite(bot, &why);
        TC_LOG_INFO("tortoisebots", "[W9] guild-decline bot={} guild={} name={} members={} two-side={}",
            bot->GetName(), invited, guild->GetName(), guild->GetMembersCount(), uint32_t(twoSideGuilds));
        return;
    }

    std::string why;
    if (!tbhost::guild::AcceptInvite(bot, invited, &why))
    {
        timers.acceptRetryMs = nowMs + kAcceptRetryMs;
        TC_LOG_INFO("tortoisebots", "[W9] guild-accept-refused bot={} guild={} reason={}", bot->GetName(), invited, why);
        return;
    }
    timers.acceptRetryMs = 0;
    TC_LOG_INFO("tortoisebots", "[W9] guild-accept bot={} guild={} name={}", bot->GetName(), invited, guild->GetName());
    TortoiseBots::claim::NoteGuildJoined(bot, invited);
}

// The stay leg: a free bot does not outlive the member limit in a guild, so the rank never takes the seats a
// player could use.
void LeaveOversizedGuild(Player* bot)
{
    uint64_t const guildId = bot->GetGuildId();
    if (!guildId)
        return;
    Guild const* guild = sGuildMgr->GetGuildById(guildId);
    uint32_t memberLimit = GuildMemberLimit;
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
    memberLimit = sPlayerbotAIConfig.guildMaxBotLimit;
#endif
    if (!guild || !ShouldLeaveOversized(guild->GetMembersCount(), memberLimit))
        return;

    std::string why;
    if (!tbhost::guild::LeaveGuild(bot, &why))
    {
        TC_LOG_INFO("tortoisebots", "[W9] guild-leave-refused bot={} guild={} reason={}", bot->GetName(), guildId, why);
        return;
    }
    TC_LOG_INFO("tortoisebots", "[W9] guild-leave-full bot={} guild={} members={}", bot->GetName(), guildId, guild->GetMembersCount());
}

// The founding legs: buy a charter at a petitioner, nearby free bots sign it, turn it
// in at a petitioner. The bot pays the core's charter price itself; nothing is granted.
void FoundGuild(Player* bot)
{
    uint32_t const nowMs = GameTime::GetGameTimeMS();
    BotTimers& timers = TimersOf(bot);
    if (timers.nextFoundingMs && nowMs < timers.nextFoundingMs)
        return;
    timers.nextFoundingMs = nowMs + kFoundingIntervalMs;

    if (bot->GetGuildId() != 0 || bot->GetGuildIdInvited() != 0)
        return;

    uint32_t const required = tbhost::guild::RequiredPetitionSigns();
    Petition* petition = sPetitionMgr->GetPetitionByOwner(bot->GetGUID());
    if (petition)
    {
        if (CharterComplete(petition->Signatures.size(), required))
        {
            Creature* petitioner = FindNearestPetitioner(bot);
            if (!petitioner)
                return;
            std::string why;
            if (!tbhost::guild::TurnInPetition(bot, petition->PetitionGuid, &why))
            {
                TC_LOG_INFO("tortoisebots", "[W9] guild-found-refused bot={} petitioner={} reason={}",
                    bot->GetName(), petitioner->GetName(), why);
                return;
            }
            TC_LOG_INFO("tortoisebots", "[W9] guild-founded bot={} guild={} name={} signs={}",
                bot->GetName(), bot->GetGuildId(), bot->GetGuild() ? bot->GetGuild()->GetName() : std::string(), uint32_t(required));
            return;
        }

        for (ObjectGuid const& guid : TortoiseBots::BotMgr::Instance().BotGuids())
        {
            if (guid == bot->GetGUID())
                continue;
            if (!TortoiseBots::BotMgr::Instance().IsFreePoolBot(guid))
                continue;
            Player* signer = TortoiseBots::BotMgr::Instance().FindBot(guid);
            if (!signer || !signer->IsInWorld() || signer->GetGuildId() != 0 || signer->GetGuildIdInvited() != 0)
                continue;
            if (signer->GetTeam() != bot->GetTeam() || bot->GetDistance(signer) > kSignerRangeYd)
                continue;

            std::string why;
            if (tbhost::guild::SignPetition(signer, petition->PetitionGuid, &why))
                TC_LOG_INFO("tortoisebots", "[W9] guild-sign bot={} signer={} signs={}",
                    bot->GetName(), signer->GetName(), uint32_t(petition->Signatures.size()));
            if (CharterComplete(petition->Signatures.size(), required))
                break;
        }
        return;
    }

    if (!FoundingEligible(false, false, false, bot->GetLevel(), bot->GetMoney(), tbhost::guild::CharterCost()))
        return;

    Creature* petitioner = FindNearestPetitioner(bot);
    if (!petitioner)
        return;

    std::string const guildName = bot->GetName() + " Guild";
    std::string why;
    if (!tbhost::guild::BuyPetition(bot, petitioner->GetGUID(), guildName, &why))
    {
        timers.nextFoundingMs = nowMs + kCharterRefusedRetryMs;
        TC_LOG_INFO("tortoisebots", "[W9] guild-charter-refused bot={} petitioner={} name={} cost={} why={}",
            bot->GetName(), petitioner->GetName(), guildName, tbhost::guild::CharterCost(), why);
        return;
    }
    TC_LOG_INFO("tortoisebots", "[W9] guild-charter bot={} petitioner={} name={} cost={}",
        bot->GetName(), petitioner->GetName(), guildName, tbhost::guild::CharterCost());
}

void WhisperDone(Player* bot, Player* sender, Command command, std::string const& name)
{
    switch (command)
    {
        case Command::Invite: tbtext::Whisper(bot, sender, "tb_guild_done_invite", { name }); break;
        case Command::Join: tbtext::Whisper(bot, sender, "tb_guild_done_join"); break;
        case Command::Leave: tbtext::Whisper(bot, sender, "tb_guild_done_leave"); break;
        case Command::Promote: tbtext::Whisper(bot, sender, "tb_guild_done_promote", { name }); break;
        case Command::Demote: tbtext::Whisper(bot, sender, "tb_guild_done_demote", { name }); break;
        case Command::Remove: tbtext::Whisper(bot, sender, "tb_guild_done_remove", { name }); break;
        case Command::Leader: tbtext::Whisper(bot, sender, "tb_guild_done_leader", { name }); break;
        case Command::None: break;
    }
}

bool RunWhisperCommand(Player* bot, Whisper const& whisper, std::string& reason, std::string& targetName)
{
    targetName = whisper.argument;
    if (RefuseManagementWord(
            tbhost::guild_order_access::BotRankBlocksManagement(static_cast<uint32_t>(bot->GetGuildId())),
            whisper.command))
    {
        reason = kMixedGuildReason;
        return false;
    }
    switch (whisper.command)
    {
        case Command::Invite:
        {
            if (targetName.empty())
            {
                reason = "missing-name";
                return false;
            }
            if (!bot->GetGuildId())
            {
                reason = "not-in-guild";
                return false;
            }
            if (!tbhost::guild::HasAnyRankRight(bot->GetGuildId(), bot->GetGUID(), GR_RIGHT_INVITE))
            {
                reason = "no-rank-right";
                return false;
            }
            if (!normalizePlayerName(targetName))
            {
                reason = "missing-name";
                return false;
            }
            if (!ObjectAccessor::FindPlayerByName(targetName))
            {
                reason = "no-such-player";
                return false;
            }
            return tbhost::guild::InviteSucceeded(tbhost::guild::InviteByName(bot, targetName, &reason));
        }
        case Command::Join:
        {
            // A standing invite the core would take (a bound pool bot or a hire never has one: the party leg answers
            // every invite on its next visit).
            uint32_t const invited = static_cast<uint32_t>(bot->GetGuildIdInvited());
            switch (DecideJoin(invited != 0, invited != 0 && AcceptableFor(bot, invited)))
            {
                case JoinVerdict::NoInvite:
                    reason = "no-invite";
                    return false;
                case JoinVerdict::Unacceptable:
                    reason = "unacceptable";
                    return false;
                case JoinVerdict::Accept:
                    break;
            }
            return tbhost::guild::AcceptInvite(bot, invited, &reason);
        }
        case Command::Leave:
            return tbhost::guild::LeaveGuild(bot, &reason);
        case Command::Promote:
        case Command::Demote:
        case Command::Remove:
        {
            if (targetName.empty())
            {
                reason = "missing-name";
                return false;
            }
            uint64_t const guildId = bot->GetGuildId();
            if (!guildId)
            {
                reason = "not-in-guild";
                return false;
            }
            ObjectGuid target;
            if (!MemberGuidByName(guildId, targetName, target))
            {
                reason = "not-a-member";
                return false;
            }
            if (whisper.command == Command::Promote)
                return tbhost::guild::PromoteMember(bot, target, &reason);
            if (whisper.command == Command::Demote)
                return tbhost::guild::DemoteMember(bot, target, &reason);
            return tbhost::guild::RemoveMember(bot, target, &reason);
        }
        case Command::Leader:
        {
            if (targetName.empty())
            {
                reason = "missing-name";
                return false;
            }
            return tbhost::guild::SetLeader(bot, targetName, &reason);
        }
        case Command::None:
            break;
    }
    reason = "unknown-command";
    return false;
}

char const* CommandName(Command command)
{
    switch (command)
    {
        case Command::Invite: return "invite";
        case Command::Join: return "join";
        case Command::Leave: return "leave";
        case Command::Promote: return "promote";
        case Command::Demote: return "demote";
        case Command::Remove: return "remove";
        case Command::Leader: return "leader";
        case Command::None: break;
    }
    return "none";
}

// ---- TBF #30: the join-by-whisper request; the rules are in host/TbHostGuildRequestPure.h ----

// The askers that made a handled request and when: world thread only, like the guild timers.
RequestCooldowns& RequestTimes()
{
    static RequestCooldowns times;
    return times;
}

InviteLedger& Ledger()
{
    static InviteLedger ledger;
    return ledger;
}

// The guild's side as the asker has to match it: a bot in the guild is of the guild's faction.
char const* GuildSideWord(Player* bot)
{
    return bot->GetTeam() == TEAM_ALLIANCE ? "Alliance" : "Horde";
}

// The inviter: the whispered bot when its own rank may invite; else the online pool bot member with that right and
// the lowest rank (the guild master's is the lowest). A player's owned alt is never an inviter even when it has the
// right: it is not a pool bot, so only the fleet's own bots speak for the guild.
Player* PickInviter(Player* bot, uint64_t guildId, Guild* guild)
{
    auto const& mgr = TortoiseBots::BotMgr::Instance();
    std::vector<InviterCandidate> candidates;
    std::vector<Player*> players;
    for (auto const& entry : guild->GetMembers())
    {
        ObjectGuid const& guid = entry.first;
        InviterCandidate candidate;
        candidate.preferred = guid == bot->GetGUID();
        candidate.bot = mgr.IsFreePoolBot(guid);
        std::uint8_t rank = 0;
        candidate.canInvite = tbhost::guild::GetMemberRankId(guildId, guid, rank)
            && tbhost::guild::HasAnyRankRight(guildId, guid, GR_RIGHT_INVITE);
        candidate.rank = rank;
        Player* member = candidate.bot ? mgr.FindBot(guid) : nullptr;
        candidate.online = member && member->IsInWorld() && tbhost::guild::IsMemberOnline(guildId, guid);
        candidates.push_back(candidate);
        players.push_back(member);
    }
    int const picked = PickInviterIndex(candidates);
    return picked < 0 ? nullptr : players[std::size_t(picked)];
}

// The one whisper a request is answered with; nothing for the silent and not-handled verdicts.
void WhisperRequestAnswer(Player* bot, Player* asker, RequestVerdict verdict, std::string const& guildName,
    char const* side, Player* inviter, std::uint32_t minLevel)
{
    switch (verdict)
    {
        case RequestVerdict::NotInGuild: tbtext::Whisper(bot, asker, "tb_guild_req_not_in_guild"); break;
        case RequestVerdict::NotBotRun: tbtext::Whisper(bot, asker, "tb_guild_req_not_bot_run"); break;
        case RequestVerdict::AlreadyInGuild: tbtext::Whisper(bot, asker, "tb_guild_req_already_in_guild"); break;
        case RequestVerdict::WrongFaction: tbtext::Whisper(bot, asker, "tb_guild_req_wrong_faction", { side }); break;
        case RequestVerdict::TooLow: tbtext::Whisper(bot, asker, "tb_guild_req_too_low", { std::to_string(minLevel) }); break;
        case RequestVerdict::DeclinedRecently: tbtext::Whisper(bot, asker, "tb_guild_req_declined_recently"); break;
        case RequestVerdict::Full: tbtext::Whisper(bot, asker, "tb_guild_req_full"); break;
        case RequestVerdict::GuildBusy: tbtext::Whisper(bot, asker, "tb_guild_req_guild_busy"); break;
        case RequestVerdict::NoOfficer: tbtext::Whisper(bot, asker, "tb_guild_req_no_officer", { guildName }); break;
        case RequestVerdict::Invite:
            if (!inviter || inviter == bot)
                tbtext::Whisper(bot, asker, "tb_guild_req_invited_self", { guildName });
            else
                tbtext::Whisper(bot, asker, "tb_guild_req_invited_other", { inviter->GetName(), guildName });
            break;
        case RequestVerdict::NotHandled:
        case RequestVerdict::Silent:
            break;
    }
}

void WhisperInviteRefusal(Player* bot, Player* asker, tbhost::guild::InviteOutcome outcome,
    std::string const& guildName, char const* side, std::string const& inviterName)
{
    using tbhost::guild::InviteOutcome;
    switch (outcome)
    {
        case InviteOutcome::Ok:
            return;
        case InviteOutcome::TargetIgnoring:
            tbtext::Whisper(bot, asker, "tb_guild_inv_ignoring", { inviterName });
            return;
        case InviteOutcome::TargetAlreadyInvited:
            tbtext::Whisper(bot, asker, "tb_guild_inv_already_invited");
            return;
        case InviteOutcome::TargetInGuild:
            tbtext::Whisper(bot, asker, "tb_guild_inv_in_guild");
            return;
        case InviteOutcome::WrongFaction:
            tbtext::Whisper(bot, asker, "tb_guild_inv_wrong_faction", { side });
            return;
        case InviteOutcome::NoInviteRight:
            tbtext::Whisper(bot, asker, "tb_guild_inv_no_right", { guildName });
            return;
        case InviteOutcome::TargetNotFound:
            tbtext::Whisper(bot, asker, "tb_guild_inv_not_found");
            return;
        case InviteOutcome::NotInWorld:
        case InviteOutcome::NotInGuild:
        case InviteOutcome::EmptyTarget:
        case InviteOutcome::CoreRefused:
            break;
    }
    tbtext::Whisper(bot, asker, "tb_guild_inv_failed");
}

} // namespace

void TickFreeBotGuild(Player* bot, bool formingEnabled)
{
    if (!bot || !bot->IsInWorld() || bot->IsBeingTeleported())
        return;
    if (bot->GetGuildId() == 0)
        AcceptOrDecline(bot);
    // The free leg answers by the guild alone, never by the sender. The captured sender stays only while its invite
    // still stands (a teleport, the accept retry), so the party leg can still judge it if the bot is bound meanwhile;
    // it can only ever pair with that same guild's invite. Once nothing stands it is dropped.
    if (bot->GetGuildId() != 0 || bot->GetGuildIdInvited() == 0)
        tbhost::altguild::ForgetGuildInvite(bot->GetGUID());
    if (bot->GetGuildId() != 0)
    {
        LeaveOversizedGuild(bot);
        return;
    }
    if (formingEnabled)
        FoundGuild(bot);
}

// The party a bot or a player really belongs to: in a battleground GetGroup() is the battleground raid and the party
// waits in the original group (the hire lifecycle's HireParty and the addon roster read it the same way).
static Group const* RealParty(Player const* player)
{
    if (!player)
        return nullptr;
    Group const* group = player->GetGroup();
    return PickRealParty<Group const>(group, group && group->isBGGroup(), player->GetOriginalGroup());
}

void TickPartyBotGuild(Player* bot)
{
    if (!bot || !bot->IsInWorld() || bot->IsBeingTeleported())
        return;
    // Every invite is answered on this visit (accepted, or declined silently with a log line), so none is ever left
    // standing on the bot: the core keeps one standing invite and refuses every other, the owner's own included. The
    // capture is consumed first; it
    // is read only for the guild it named (CaptureMatchesInvite). While the bot is out of the world or teleporting the
    // capture waits for the invite it came with: the next invite the bot receives replaces it.
    std::string inviterName;
    std::uint64_t capturedGuild = 0;
    bool const captured = tbhost::altguild::TakeGuildInvite(bot->GetGUID(), inviterName, &capturedGuild);
    uint32_t const invited = bot->GetGuildId() != 0 ? 0 : static_cast<uint32_t>(bot->GetGuildIdInvited());
    if (!invited)
        return;

    bool const captureMatches = CaptureMatchesInvite(captured, capturedGuild, invited);
    Player* inviter = captureMatches ? ObjectAccessor::FindConnectedPlayerByName(inviterName) : nullptr;
    Guild const* guild = sGuildMgr->GetGuildById(invited);
    Group const* party = RealParty(bot);
    auto& mgr = TortoiseBots::BotMgr::Instance();
    bool isHire = false;
    ObjectGuid const ownerGuid = OwnerOf(bot, isHire);

    PartyInviteFacts facts;
    facts.captured = captured;
    facts.captureMatches = captureMatches;
    facts.inviterOnline = inviter != nullptr;
    facts.inviterIsBot = inviter && mgr.IsBot(inviter->GetGUID());
    facts.botInGroup = party != nullptr;
    facts.sameGroup = inviter && party && RealParty(inviter) == party;
    facts.botIsHire = isHire;
    facts.inviterIsHirer = isHire && inviter && !ownerGuid.IsEmpty() && ownerGuid == inviter->GetGUID();
    facts.inviterIsMaster = !isHire && inviter && !ownerGuid.IsEmpty() && ownerGuid == inviter->GetGUID();
    facts.hirersGuild = isHire && !ownerGuid.IsEmpty() &&
        HireMayJoinGuild(invited, sCharacterCache->GetCharacterGuildIdByGuid(ownerGuid));
    facts.inviterInGuild = inviter && inviter->GetGuildId() == invited;
    facts.acceptable = AcceptableFor(bot, invited);

    PartyInviteVerdict const verdict = DecidePartyBotInvite(facts);
    std::string why;
    if (verdict == PartyInviteVerdict::Accept)
    {
        if (tbhost::guild::AcceptInvite(bot, invited, &why))
        {
            TC_LOG_INFO("tortoisebots", "[W9] party-guild-accept bot={} from={} guild={} name={}", bot->GetName(),
                inviter->GetName(), invited, guild ? guild->GetName() : std::string());
            TortoiseBots::claim::NoteGuildJoined(bot, invited);
            return;
        }
        // The core refused after the checks: declined below, not retried, so nothing stands; the owner invites again.
    }
    std::string declineWhy;
    bool const declined = tbhost::guild::DeclineInvite(bot, &declineWhy);
    TC_LOG_INFO("tortoisebots", "[W9] party-guild-decline bot={} from={} guild={} reason={}{}", bot->GetName(),
        captureMatches ? inviterName : std::string("-"), invited,
        verdict == PartyInviteVerdict::Accept ? (why.empty() ? "core-refused" : why.c_str()) : PartyInviteCode(verdict),
        declined ? std::string() : " decline-failed:" + declineWhy);
}

void ForgetBot(ObjectGuid const& botGuid)
{
    Timers().erase(botGuid.GetCounter());
}

bool HandleWhisper(Player* bot, Player* sender, std::string const& text)
{
    if (!bot || !sender || bot == sender)
        return false;
    if (!TortoiseBots::BotMgr::Instance().GuildsEnabled())
        return false;
    Whisper const whisper = ParseGuildWhisper(text);
    if (whisper.command == Command::None)
        return false;

    ObjectGuid const master = TortoiseBots::BotMgr::Instance().MasterOf(bot->GetGUID());
    bool const owner = !master.IsEmpty() && master == sender->GetGUID();
    WorldSession* const senderSession = sender->GetSession();
    bool const gm = senderSession && senderSession->GetSecurity() >= SEC_GAMEMASTER;
    if (!WhisperAuthorized(owner, gm))
    {
        TC_LOG_INFO("tortoisebots", "[W9] guild-whisper bot={} from={} cmd={} result=denied",
            bot->GetName(), sender->GetName(), CommandName(whisper.command));
        tbtext::Whisper(bot, sender, "tb_guild_owner_only");
        return true;
    }

    std::string reason;
    std::string targetName;
    bool const ok = RunWhisperCommand(bot, whisper, reason, targetName);
    TC_LOG_INFO("tortoisebots", "[W9] guild-whisper bot={} from={} cmd={} target={} result={}",
        bot->GetName(), sender->GetName(), CommandName(whisper.command), targetName,
        ok ? std::string("ok") : ("fail:" + reason));
    if (ok)
        WhisperDone(bot, sender, whisper.command, targetName);
    else if (reason == kMixedGuildReason)
        tbtext::Whisper(bot, sender, "tb_guild_mixed_guild");
    else
        tbtext::Whisper(bot, sender, "tb_guild_cannot_do", { reason });
    return true;
}

bool HandleJoinRequest(Player* bot, Player* asker, std::string const& text)
{
    if (!bot || !asker || bot == asker)
        return false;

    auto const& mgr = TortoiseBots::BotMgr::Instance();
    RequestFacts facts;
    facts.featureOn = mgr.GuildAcceptPlayersEnabled() && mgr.GuildsEnabled();
    facts.isRequest = IsJoinRequest(text);
    if (!facts.featureOn || !facts.isRequest)
        return false;

    // One handled request per asker per cooldown, keyed by the asker's guid counter; a repeat inside it is handled
    // silently without logging, and either way the line never joins the inbox (also for an owner).
    uint32_t const askerKey = asker->GetGUID().GetCounter();
    uint32_t const nowMs = GameTime::GetGameTimeMS();
    facts.rateLimited = !RequestTimes().Admit(askerKey, nowMs);
    if (facts.rateLimited)
    {
        return true;
    }

    Ledger().Resolve(askerKey, asker->GetGuildId(), asker->GetGuildIdInvited(), nowMs);

    uint64_t const guildId = bot->GetGuildId();
    Guild* guild = guildId ? sGuildMgr->GetGuildById(guildId) : nullptr;
    facts.botInGuild = guild != nullptr;
    facts.askerInGuild = asker->GetGuildId() != 0;
    facts.askerLevel = asker->GetLevel();
    facts.minLevel = mgr.GuildAcceptPlayersMinLevel();
    if (guild)
    {
        facts.guildBotRun = tbhost::guild::IsPoolCharacter(guild->GetLeaderGUID());
        facts.sameTeam = static_cast<uint32_t>(bot->GetTeam()) == asker->GetTeam();
        facts.twoSideGuilds = sWorld->getBoolConfig(CONFIG_ALLOW_TWO_SIDE_INTERACTION_GUILD);
        facts.declinedRecently = Ledger().DeclinedRecently(askerKey, guildId, nowMs);
        facts.memberCount = guild->GetMembersCount();
        facts.guildBusy = Ledger().GuildBusy(guildId, nowMs);
    }

    // The inviter is looked for only once every other check passed; the pure policy keeps its NoOfficer verdict for
    // a caller that has no inviter at all.
    facts.inviterFound = true;
    RequestVerdict verdict = DecideRequest(facts);
    Player* inviter = nullptr;
    if (verdict == RequestVerdict::Invite)
    {
        inviter = PickInviter(bot, guildId, guild);
        if (!inviter)
            verdict = RequestVerdict::NoOfficer;
    }

    std::string const guildName = guild ? guild->GetName() : std::string();
    char const* const side = GuildSideWord(bot);

    if (verdict == RequestVerdict::Invite)
    {
        std::string why;
        tbhost::guild::InviteOutcome const outcome = tbhost::guild::InviteByName(inviter, asker->GetName(), &why);
        if (!tbhost::guild::InviteSucceeded(outcome))
        {
            TC_LOG_INFO("tortoisebots", "[W9] guild-request bot={} from={} guild={} inviter={} result=invite-refused reason={}",
                bot->GetName(), asker->GetName(), guildId, inviter->GetName(), tbhost::guild::InviteOutcomeCode(outcome));
            WhisperInviteRefusal(bot, asker, outcome, guildName, side, inviter->GetName());
            return true;
        }
        Ledger().RecordInvite(askerKey, guildId, nowMs);
        WhisperRequestAnswer(bot, asker, RequestVerdict::Invite, guildName, side, inviter, facts.minLevel);
        TC_LOG_INFO("tortoisebots", "[W9] guild-request bot={} from={} guild={} inviter={} result=invited",
            bot->GetName(), asker->GetName(), guildId, inviter->GetName());
        return true;
    }

    WhisperRequestAnswer(bot, asker, verdict, guildName, side, nullptr, facts.minLevel);
    TC_LOG_INFO("tortoisebots", "[W9] guild-request bot={} from={} guild={} inviter=- result={}",
        bot->GetName(), asker->GetName(), guildId, RequestCode(verdict));
    return true;
}

} // namespace guildjoin
} // namespace tbhost
