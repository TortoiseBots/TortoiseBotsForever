// #42 host service: see TbHostQuestOffer.h. World thread only, memory only, no database read. The decisions are the
// core-free rules of TbQuestOfferPure.h; this file reads the world for their facts and performs the invite, the bind and
// the release. Slice OFF: not compiled.
#include "host/TbHostQuestOffer.h"
#include "host/TbQuestOfferPure.h"

#include "CharacterCache.h"
#include "Creature.h"
#include "CreatureData.h"
#include "Group.h"
#include "Log.h"
#include "Loot/LootMgr.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "PartyPackets.h"
#include "Player.h"
#include "QuestDef.h"
#include "SocialMgr.h"
#include "TbBotMgr.h"
#include "World.h"
#include "WorldSession.h"
#include "host/hire/TbHireAccounts.h"
#include "host/run/TbRunHooks.h"

#include <cstddef>
#include <ctime>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace tbhost
{
namespace quest_offer
{
namespace
{
using TortoiseBots::BotMgr;

// One real player's offer memory: the player cooldown and standing invite, the 20 s target memory and the target's loot id
// (kept beside the memory so a victim that flickers between scans still answers the quest-loot question).
struct PlayerMemory
{
    OfferRecord offer;
    VictimMemory victim;
    std::uint32_t lootId = 0;
    std::uint32_t offeredEntry = 0;   // the target of the standing offer: the player may stop fighting while it waits
    std::uint32_t offeredLootId = 0;
};

// The bot the player took into his group, and the target the two met on.
struct Buddy
{
    std::uint32_t botGuidLow = 0;
    std::uint32_t entry = 0;
    std::uint32_t lootId = 0;
    std::uint64_t acceptedSec = 0;
    std::uint64_t farSinceSec = 0;
};

std::unordered_map<std::uint64_t, PlayerMemory>& Players()
{
    static std::unordered_map<std::uint64_t, PlayerMemory> players;
    return players;
}

// Keyed by the real player's guid low: one buddy per player.
std::unordered_map<std::uint64_t, Buddy>& Buddies()
{
    static std::unordered_map<std::uint64_t, Buddy> buddies;
    return buddies;
}

// Keyed by the bot's guid low: its own offer cooldown.
std::unordered_map<std::uint32_t, BotOfferRecord>& BotOffers()
{
    static std::unordered_map<std::uint32_t, BotOfferRecord> offers;
    return offers;
}

// Keyed by Battle.net account id: the accounts that typed `.bot offers off`. RAM only, erased by `.bot offers on` alone: a
// logout, `Stop()` and a bot's churn leave it in place, so the opt-out lasts until the server restarts.
std::unordered_set<std::uint32_t>& OptOuts()
{
    static std::unordered_set<std::uint32_t> optedOut;
    return optedOut;
}

std::uint32_t g_elapsedMs = 0;

// One scan examines at most this many same-map pool-bot records across every player (a bounded world pass on a crowded
// server) and starts its offer pass at the player after the last one it reached, so nobody is starved.
inline constexpr std::uint32_t kMaxCandidateChecks = 4096;
std::size_t g_offerCursor = 0;

struct PoolBot
{
    ObjectGuid guid;
    Player* player = nullptr;
};

// The pass's pool bots by map: a player never walks bots of another map.
using BotsByMap = std::unordered_map<std::uint32_t, std::vector<PoolBot>>;

ObjectGuid PlayerGuid(std::uint64_t low)
{
    return ObjectGuid::Create<HighGuid::Player>(low);
}

std::uint64_t NowSec()
{
    return std::uint64_t(std::time(nullptr));
}

QuestOfferConfig CurrentConfig()
{
    return BotMgr::Instance().GetQuestOfferConfig();
}

bool PlayerIgnoresBot(Player* player, Player* bot)
{
    if (!player->GetSocial() || !bot)
        return false;
    WorldSession* session = bot->GetSession();
    return player->GetSocial()->HasIgnore(bot->GetGUID(), session ? session->GetAccountGUID() : ObjectGuid::Empty);
}

// Does this character's open quest log still need the creature: an incomplete MONSTER objective for the entry, or a quest
// drop in its loot? The core's own completion answer decides the objective, as in the pool-share rule (#24).
bool NeedsCreature(Player* who, std::uint32_t entry, std::uint32_t lootId)
{
    if (!who || !entry)
        return false;
    for (std::uint16_t slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        std::uint32_t const questId = who->GetQuestSlotQuestId(slot);
        if (!questId)
            continue;
        Quest const* quest = sObjectMgr->GetQuestTemplate(questId);
        if (!quest)
            continue;
        for (QuestObjective const& objective : quest->GetObjectives())
        {
            if (objective.Type != QUEST_OBJECTIVE_MONSTER || std::uint32_t(objective.ObjectID) != entry || objective.Amount <= 0)
                continue;
            if (!who->IsQuestObjectiveComplete(questId, objective.ID))
                return true;
        }
    }
    return lootId != 0 && LootTemplates_Creature.HaveQuestLootForPlayer(lootId, who);
}

// The player's current victim, remembered for 20 s so a target that flickers between hits still counts; its loot id is
// remembered with it.
void UpdateVictim(Player* player, PlayerMemory& memory, std::uint64_t nowSec)
{
    Creature* victim = nullptr;
    if (Unit* unit = player->GetVictim())
        victim = unit->ToCreature();
    if (victim)
    {
        memory.lootId = victim->GetLootId();
        memory.victim = RememberVictim(memory.victim, victim->GetEntry(), nowSec);
        return;
    }
    if (!VictimMemoryValid(memory.victim, memory.victim.entry, nowSec))
    {
        memory.victim = RememberVictim(memory.victim, 0, nowSec);
        memory.lootId = 0;
    }
}

PlayerFacts MakePlayerFacts(Player* player, std::uint32_t entry, std::uint32_t lootId)
{
    PlayerFacts facts;
    facts.isReal = true;
    facts.optedOut = OptedOut(player->GetSession()->GetBattlenetAccountId());
    facts.alive = player->IsAlive();
    facts.inGroup = player->GetGroup() != nullptr;
    facts.hasPendingInvite = player->GetGroupInvite() != nullptr;
    facts.dnd = player->isDND();
    facts.onTaxi = player->IsInFlight();
    facts.ignoresBot = false;   // read per candidate bot: an ignore hides only that bot
    Map* map = player->GetMap();
    facts.instanceableMap = map && map->Instanceable();
    facts.needsTarget = NeedsCreature(player, entry, lootId);
    facts.gm = player->IsGameMaster();
    facts.faction = player->GetTeam();
    facts.level = player->GetLevel();
    return facts;
}

BotFacts MakeBotFacts(Player* bot, Player* player, std::uint32_t entry, std::uint32_t lootId, std::uint32_t rangeYd)
{
    BotMgr& manager = BotMgr::Instance();
    ObjectGuid const guid = bot->GetGUID();
    BotFacts facts;
    facts.guidLow = std::uint32_t(guid.GetCounter());
    facts.faction = bot->GetTeam();
    facts.level = bot->GetLevel();
    facts.pool = manager.IsPoolBot(guid);
    facts.free = manager.IsFreeBot(guid);
    facts.owned = manager.IsOwnedBot(guid);
#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1
    facts.inRun = TortoiseBots::run::BotInRunningRun(bot);
    facts.hireAccount = TortoiseBots::hire::IsHireAccount(sCharacterCache->GetCharacterAccountIdByGuid(guid));
#else
    facts.inRun = false;
    facts.hireAccount = false;
#endif
    facts.inBattleground = bot->InBattleground();
    facts.hasMaster = !manager.MasterOf(guid).IsEmpty();
    facts.hasBrain = manager.HasBrain(guid);
    facts.alive = bot->IsAlive();
    facts.inGroup = bot->GetGroup() != nullptr;
    facts.hasInvite = bot->GetGroupInvite() != nullptr;
    facts.inCombat = bot->IsInCombat();
    if (Unit* victim = bot->GetVictim())
        if (Creature* creature = victim->ToCreature())
            facts.victimEntry = creature->GetEntry();
    facts.needsTarget = NeedsCreature(bot, entry, lootId);
    facts.distanceYd = bot->GetDistance(player);
    facts.rangeYd = double(rangeYd);
    return facts;
}

// The core's own invite guards that the pure facts do not cover (HandlePartyInviteOpcode): a bot asks a GameMaster only
// when CONFIG_ALLOW_GM_GROUP lets anyone, and asks a stranger only when it is at least CONFIG_PARTY_LEVEL_REQ (a friend is
// always asked). Faction, ignore, groups, maps and instances are the pure rule's, and its same-faction rule is stricter
// than CONFIG_ALLOW_TWO_SIDE_INTERACTION_GROUP on purpose: this offer is the spec's, not a second invite switch.
bool CoreAllowsInvite(Player* player, Player* bot)
{
    if (!sWorld->getBoolConfig(CONFIG_ALLOW_GM_GROUP) && !bot->IsGameMaster() && player->IsGameMaster())
        return false;
    if (bot->GetLevel() < sWorld->getIntConfig(CONFIG_PARTY_LEVEL_REQ) &&
        !(player->GetSocial() && player->GetSocial()->HasFriend(bot->GetGUID())))
        return false;
    return true;
}

// The invite as HandlePartyInviteOpcode makes it, without the bot's packets: a group that is not created or saved until
// the player accepts, the bot as its leader, and the invite packet plus the whisper to the player.
bool SendOffer(Player* player, Player* bot, std::uint32_t entry)
{
    CreatureTemplate const* creature = sObjectMgr->GetCreatureTemplate(entry);
    if (!creature || creature->Name.empty())
        return false;
    if (bot->GetGroup() || bot->GetGroupInvite())
        return false;
    if (!CoreAllowsInvite(player, bot))
        return false;
    Group* group = new Group();
    if (!group->AddLeaderInvite(bot))
    {
        delete group;
        return false;
    }
    if (!group->AddInvite(player))
    {
        group->RemoveAllInvites();
        delete group;
        return false;
    }

    WorldPackets::Party::PartyInvite invite;
    invite.Initialize(bot, 0, true);
    player->SendDirectMessage(invite.Write());
    bot->Whisper(OfferLine(creature->Name), LANG_UNIVERSAL, player);

    TC_LOG_INFO("tortoisebots", "#42: {} offers {} a group for {} ({})", bot->GetName(), player->GetName(), creature->Name, entry);
    return true;
}

// Take down an invite that is still standing (expired, or its player logged out). The core only creates the group on
// accept, so until then the bot's own invite is what holds it: Player::UninviteFromGroup removes both invitees and
// deletes the group, which clears the player's pointer too.
void ClearInvite(PendingInvite const& invite)
{
    ObjectGuid const botGuid = PlayerGuid(invite.botGuidLow);
    if (Player* bot = BotMgr::Instance().FindBot(botGuid))
    {
        if (bot->GetGroupInvite())
            bot->UninviteFromGroup();
    }
}

void ClearInviteFor(Player* player)
{
    if (player && player->GetGroupInvite())
        player->UninviteFromGroup();
}

// The pairing ended: the bot leaves the player's party and goes back to the pool kit. It says its line only when its own
// need ended or MaxMinutes ran out and the player is still there; every other release is silent.
void ReleaseBot(Buddy const& buddy, Player* bot, Player* player, ReleaseReason reason)
{
    ObjectGuid const botGuid = PlayerGuid(buddy.botGuidLow);
    if (!bot)
        bot = BotMgr::Instance().FindBot(botGuid);
    if (!bot)
        return;
    if (bot->GetGroup())
        bot->RemoveFromGroup(GROUP_REMOVEMETHOD_LEAVE);
    if (ReleaseSaysLine(reason) && player && player->IsInWorld())
        bot->Whisper(kReleaseLine, LANG_UNIVERSAL, player);
    BotMgr::Instance().ReturnToFreeKit(botGuid);
}

// One standing invite: the accept turns the bot into the player's quest buddy, the expiry (or a decline) ends it and keeps
// the offer time for the player cooldown.
void SuperviseInvite(Player* player, std::uint64_t playerKey, PlayerMemory& memory, QuestOfferConfig const& config, std::uint64_t nowSec)
{
    PendingInvite& invite = memory.offer.invite;
    ObjectGuid const botGuid = PlayerGuid(invite.botGuidLow);
    Player* bot = BotMgr::Instance().FindBot(botGuid);
    if (!bot)
    {
        memory.offer = EndInvite(memory.offer, nowSec, InviteOutcome::Gone);
        return;
    }

    Group* group = bot->GetGroup();
    if (group && group->IsMember(player->GetGUID()) && group->IsLeader(botGuid))
    {
        group->ChangeLeader(player->GetGUID());
        if (BotMgr::Instance().BindQuestBuddy(botGuid, player->GetGUID()))
        {
            Buddy buddy;
            buddy.botGuidLow = invite.botGuidLow;
            buddy.entry = memory.offeredEntry;
            buddy.lootId = memory.offeredLootId;
            buddy.acceptedSec = nowSec;
            Buddies()[playerKey] = buddy;
            TC_LOG_INFO("tortoisebots", "#42: {} joined {} for creature {} (group of 2, the player leads)",
                bot->GetName(), player->GetName(), buddy.entry);
        }
        else if (bot->GetGroup())
        {
            // The binding could not be made: do not leave a bot in a party it does not play for.
            bot->RemoveFromGroup(GROUP_REMOVEMETHOD_LEAVE);
        }
        memory.offer = EndInvite(memory.offer, nowSec, InviteOutcome::Accepted);
        return;
    }

    if (InviteExpired(invite, nowSec, config.inviteExpireSec))
    {
        ClearInvite(invite);
        // A created group whose accept left the bot alone in it (the core refused the add) would otherwise stay.
        if (bot->GetGroup())
            bot->RemoveFromGroup(GROUP_REMOVEMETHOD_LEAVE);
        memory.offer = EndInvite(memory.offer, nowSec, InviteOutcome::Expired);
        return;
    }

    // Declined: the core deletes the group of an unaccepted invite and clears both pointers.
    if (!bot->GetGroupInvite() && !bot->GetGroup())
        memory.offer = EndInvite(memory.offer, nowSec, InviteOutcome::Declined);
}

// One quest buddy: ShouldRelease on the facts, then the release.
void SuperviseBuddy(Player* player, std::uint64_t playerKey, Buddy& buddy, QuestOfferConfig const& config, std::uint64_t nowSec)
{
    BotMgr& manager = BotMgr::Instance();
    ObjectGuid const botGuid = PlayerGuid(buddy.botGuidLow);
    Player* bot = manager.FindBot(botGuid);
    if (!bot)
    {
        Buddies().erase(playerKey);
        return;
    }

    Group* group = bot->GetGroup();
    ReleaseFacts facts;
    facts.inGroup = group && player->GetGroup() == group && group->IsMember(player->GetGUID());
    facts.sameMap = bot->GetMapId() == player->GetMapId();
    Map* map = player->GetMap();
    facts.playerInInstance = map && map->Instanceable();
    bool const far = facts.sameMap && bot->GetDistance(player) > kFarDistanceYd;
    if (far)
    {
        if (!buddy.farSinceSec)
            buddy.farSinceSec = nowSec;
    }
    else
        buddy.farSinceSec = 0;
    facts.farSec = buddy.farSinceSec && nowSec > buddy.farSinceSec ? nowSec - buddy.farSinceSec : 0;
    facts.botNeedsTarget = NeedsCreature(bot, buddy.entry, buddy.lootId);
    facts.groupedSec = nowSec > buddy.acceptedSec ? nowSec - buddy.acceptedSec : 0;
    facts.maxMinutes = config.maxMinutes;

    ReleaseReason const reason = ShouldRelease(facts);
    if (reason == ReleaseReason::None)
        return;

    ReleaseBot(buddy, bot, player, reason);
    Buddies().erase(playerKey);
    TC_LOG_INFO("tortoisebots", "#42: {} left the group of {} ({}), back to the pool",
        bot->GetName(), player->GetName(), ReleaseReasonName(reason));
}

// The player passes every rule that does not depend on a bot, then the nearest eligible pool bot offers him. `checks` is
// the pass's remaining bot-record budget.
bool TryOffer(Player* player, PlayerMemory& memory, QuestOfferConfig const& config, std::uint64_t nowSec,
    BotsByMap const& bots, std::uint32_t& checks)
{
    std::uint32_t const entry = memory.victim.entry;
    if (!VictimMemoryValid(memory.victim, entry, nowSec))
        return false;
    std::uint32_t const lootId = memory.lootId;
    PlayerFacts const facts = MakePlayerFacts(player, entry, lootId);
    // The faction argument is the player's own: PlayerEligible only compares it with the bot's here.
    if (!PlayerEligible(facts, facts.faction))
        return false;
    if (!MayOffer(memory.offer, nowSec, config.playerCooldownMin))
        return false;

    auto const found = bots.find(player->GetMapId());
    if (found == bots.end())
        return false;

    BotMgr& manager = BotMgr::Instance();
    std::vector<BotFacts> candidates;
    for (PoolBot const& known : found->second)
    {
        if (!checks)
            break;
        --checks;
        Player* bot = known.player;
        if (!bot)
            continue;
        double const distance = bot->GetDistance(player);
        if (distance < 0.0 || distance > double(config.rangeYd))
            continue;
        std::uint32_t const botLow = std::uint32_t(known.guid.GetCounter());
        BotOfferRecord const& record = BotOffers()[botLow];
        if (!CooldownOk(nowSec, record.lastOfferSec, record.hasOffered, config.botCooldownMin))
            continue;
        PlayerFacts botPlayer = facts;
        botPlayer.ignoresBot = PlayerIgnoresBot(player, bot);
        if (!PlayerEligible(botPlayer, botPlayer.faction))
            continue;
        BotFacts botFacts = MakeBotFacts(bot, player, entry, lootId, config.rangeYd);
        if (!BotEligible(botFacts, botPlayer, entry))
            continue;
        candidates.push_back(botFacts);
    }

    std::uint32_t const chosen = PickBot(candidates);
    if (!chosen)
        return false;
    ObjectGuid const botGuid = PlayerGuid(chosen);
    Player* bot = manager.FindBot(botGuid);
    if (!bot || !SendOffer(player, bot, entry))
        return false;

    memory.offeredEntry = entry;
    memory.offeredLootId = lootId;
    memory.offer = RecordOffer(memory.offer, chosen, nowSec);
    BotOffers()[chosen] = RecordBotOffer(BotOffers()[chosen], nowSec);
    return true;
}

void Scan(QuestOfferConfig const& config)
{
    BotMgr& manager = BotMgr::Instance();
    std::uint64_t const nowSec = NowSec();
    std::unordered_set<std::uint64_t> online;
    std::vector<Player*> players;

    // Every real player: its target memory, then the buddy or the standing invite it already has.
    for (auto const& entry : ObjectAccessor::GetPlayers())
    {
        Player* player = entry.second;
        if (!player)
            continue;
        WorldSession* session = player->GetSession();
        SeenPlayer const seen = ClassifySeenPlayer(session != nullptr, session && session->IsBot(),
            manager.IsKnownBot(player->GetGUID()), player->IsInWorld());
        if (seen == SeenPlayer::Skip)
            continue;

        std::uint64_t const playerKey = player->GetGUID().GetCounter();
        // A player between maps is listed here but not in the world: still logged in, so his memory stays and only the
        // work waits for the scan that finds him back in the world.
        online.insert(playerKey);
        if (seen == SeenPlayer::Loading)
            continue;

        players.push_back(player);
        PlayerMemory& memory = Players()[playerKey];
        UpdateVictim(player, memory, nowSec);

        if (auto buddy = Buddies().find(playerKey); buddy != Buddies().end())
            SuperviseBuddy(player, playerKey, buddy->second, config, nowSec);
        else if (memory.offer.invite.active)
            SuperviseInvite(player, playerKey, memory, config, nowSec);
    }

    // The pass's pool bots by map, once: a player never walks another map's bots, and the offer pass examines at most
    // kMaxCandidateChecks records in total. With no real player online there is nothing to offer, so no bot is looked at.
    if (!players.empty())
    {
        BotsByMap bots;
        for (ObjectGuid const& guid : manager.BotGuids())
        {
            if (!manager.IsPoolBot(guid))
                continue;
            if (Player* bot = manager.FindBot(guid))
                bots[bot->GetMapId()].push_back(PoolBot{ guid, bot });
        }

        std::uint32_t checks = kMaxCandidateChecks;
        std::uint32_t offers = 0;
        std::size_t const count = players.size();
        std::size_t attempted = 0;
        for (; attempted < count && offers < kMaxOffersPerScan && checks; ++attempted)
        {
            Player* player = players[(g_offerCursor + attempted) % count];
            std::uint64_t const playerKey = player->GetGUID().GetCounter();
            PlayerMemory& memory = Players()[playerKey];
            if (Buddies().count(playerKey) || memory.offer.invite.active)
                continue;
            if (TryOffer(player, memory, config, nowSec, bots, checks))
                ++offers;
        }
        g_offerCursor = (g_offerCursor + attempted) % count;
    }

    // A buddy whose player left the world: the bot goes back to the pool without a line.
    for (auto it = Buddies().begin(); it != Buddies().end();)
    {
        if (online.count(it->first))
        {
            ++it;
            continue;
        }
        ReleaseBot(it->second, nullptr, nullptr, ReleaseReason::None);
        it = Buddies().erase(it);
    }

    // A player whose object is gone (the accessor no longer lists it) keeps no memory, and an invite still standing in it
    // is taken down first: the inviting bot would otherwise stay out of the pool for good. A logout hook is not needed
    // for this, and a loading player never lands here because the accessor keeps him.
    for (auto it = Players().begin(); it != Players().end();)
    {
        if (online.count(it->first))
        {
            ++it;
            continue;
        }
        if (it->second.offer.invite.active)
            ClearInvite(it->second.offer.invite);
        it = Players().erase(it);
    }
    for (auto it = BotOffers().begin(); it != BotOffers().end();)
    {
        if (!manager.IsBot(PlayerGuid(it->first)))
            it = BotOffers().erase(it);
        else
            ++it;
    }
}

// The switch went off with live state: take every invite down and hand every buddy back to the pool.
void Stop()
{
    for (auto const& [playerKey, memory] : Players())
    {
        if (!memory.offer.invite.active)
            continue;
        ClearInvite(memory.offer.invite);
        if (Player* player = ObjectAccessor::FindPlayer(PlayerGuid(playerKey)))
            ClearInviteFor(player);
    }
    for (auto const& [playerKey, buddy] : Buddies())
    {
        Player* player = ObjectAccessor::FindPlayer(PlayerGuid(playerKey));
        ReleaseBot(buddy, nullptr, player, ReleaseReason::None);
    }
    Players().clear();
    Buddies().clear();
    BotOffers().clear();
    g_elapsedMs = 0;
}
} // namespace

void SetOptOut(std::uint32_t bnetAccount, bool off)
{
    if (!bnetAccount)
        return;
    if (off)
        OptOuts().insert(bnetAccount);
    else
        OptOuts().erase(bnetAccount);
}

bool OptedOut(std::uint32_t bnetAccount)
{
    return bnetAccount != 0 && OptOuts().count(bnetAccount) != 0;
}

void Tick(std::uint32_t diff)
{
    QuestOfferConfig const config = CurrentConfig();
    if (!config.enabled)
    {
        if (!Players().empty() || !Buddies().empty() || !BotOffers().empty())
            Stop();
        g_elapsedMs = 0;
        return;
    }

    g_elapsedMs += diff;
    if (g_elapsedMs < kScanIntervalMs)
        return;
    g_elapsedMs = 0;
    Scan(config);
}

void ForgetPlayer(ObjectGuid guid)
{
    if (guid.IsEmpty() || BotMgr::Instance().IsKnownBot(guid))
        return;
    std::uint64_t const playerKey = guid.GetCounter();
    if (auto it = Players().find(playerKey); it != Players().end())
    {
        if (it->second.offer.invite.active)
        {
            ClearInvite(it->second.offer.invite);
            it->second.offer = EndInvite(it->second.offer, NowSec(), InviteOutcome::Gone);
        }
        Players().erase(it);
    }
    if (auto it = Buddies().find(playerKey); it != Buddies().end())
    {
        ReleaseBot(it->second, nullptr, nullptr, ReleaseReason::None);   // the player is leaving: no line reaches him
        Buddies().erase(it);
    }
}

void ForgetBot(ObjectGuid guid)
{
    if (guid.IsEmpty())
        return;
    std::uint32_t const botKey = std::uint32_t(guid.GetCounter());
    BotOffers().erase(botKey);

    // An invite this bot started: the group goes, and with it the player's invite.
    for (auto& [playerKey, memory] : Players())
    {
        if (!memory.offer.invite.active || memory.offer.invite.botGuidLow != botKey)
            continue;
        ClearInvite(memory.offer.invite);
        if (Player* player = ObjectAccessor::FindPlayer(PlayerGuid(playerKey)))
            ClearInviteFor(player);
        memory.offer = EndInvite(memory.offer, NowSec(), InviteOutcome::Gone);
    }

    for (auto it = Buddies().begin(); it != Buddies().end();)
    {
        if (it->second.botGuidLow == botKey)
            it = Buddies().erase(it);
        else
            ++it;
    }
}

} // namespace quest_offer
} // namespace tbhost
