// A <Mercenary Hire> companion on ForeverCore (issue #298): the gates, the fee, a new character on a
// hire account, its deferred level/spec/gear provisioning, the login bound to the hirer and the party
// intro. Contract: forever/src/host/hire/TbHire.h; decisions: TbHireProvisionPure.h.
//
// Creation is asynchronous (BotMgr::CreateCharacter commits the character on a later tick), so Hire()
// only asks for the character and Update() finishes the job: confirm the row, write the ledger, charge,
// log in, provision, group. Every failure on that road undoes the hire and returns the fee.
#include "host/TbCoreGlue.h"
#include "host/hire/TbHire.h"
#include "host/hire/TbHireProvision.h"
#include "host/hire/TbHireProvisionPure.h"
#include "host/hire/TbHireRaidPure.h"

#if defined(TORTOISEBOTS_SLICE1) && TORTOISEBOTS_SLICE1


#include "host/hire/TbHireAccounts.h"   // P1: a hire account with room for one more character
#include "host/TbFieldKit.h"
#include "host/gear/TbGearGen.h"
#include "host/gear/TbGearMode.h"
#include "host/TbTalents.h"

#include "runtime/HireLifecycle.h"
#include "runtime/ReplacedGear.h"
#include "runtime/policy/hire/HirePvpPolicy.h"
#include "runtime/PlayerbotAIStorage.h"
#include "runtime/BotNameService.h"

#include "host/TbAddonChannel.h"
#include "host/TbAddonInfoPure.h"
#include "runtime/policy/hire/HireIntroPolicy.h"

#include "TbBotMgr.h"

#include "CharacterCache.h"
#include "Chat.h"
#include "ChatPackets.h"
#include "DB2Stores.h"
#include "DatabaseEnv.h"
#include "Group.h"
#include "Log.h"
#include "Mail.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SpellMgr.h"
#include "Util.h"
#include "World.h"
#include "WorldSession.h"

#include "host/TbRaidLayout.h"
#include "playerbot/AiFactory.h"
#include "playerbot/ChatHelper.h"
#include "playerbot/PlayerbotAIConfig.h"

#include <algorithm>
#include <cstdint>
#include <ctime>
#include <string>
#include <utility>
#include <vector>

namespace TortoiseBots
{
namespace hire
{
namespace
{

// Straight to the core logger: the compat shim above replaces the legacy `sLog` the TC_LOG_ macros expand, so they do
// not compile in a file that includes it.
template <typename... Args>
void LogAt(char const* logger, LogLevel level, fmt::format_string<Args...> message, Args&&... args)
{
    Log::instance()->OutMessage(logger, level, message, std::forward<Args>(args)...);
}

// How long a mustering hire may take before it is undone. Creation and login both run on the world
// tick; two minutes covers a slow character commit and a busy login queue without pinning a slot.
constexpr time_t kPendingTimeoutSec = 120;
constexpr uint32_t kUpdateStepMs = 250;
constexpr uint32_t kProvisionPerStep = 2;
// A raid order submits its slots a couple at a time, like the single hires finish, so a 39-companion plan never
// runs 39 character creations inside one tick.
constexpr uint32_t kRaidHiresPerStep = 2;

// The intro prints the pending role through ai::ChatHelper::formatRole, so the
// two role tables must keep the same bits.
static_assert(kHireRoleTank == ai::BOT_ROLE_TANK && kHireRoleHealer == ai::BOT_ROLE_HEALER &&
    kHireRoleDps == ai::BOT_ROLE_DPS, "HireSpecPolicy role bits must match ai::BotRoles");

struct Pending
{
    ObjectGuid master;
    uint32_t ownerAccountId = 0;      // the hirer's game account, the ledger's owner
    uint32_t characterAccountId = 0;  // the hire account P1 made
    std::string name;
    uint8_t classId = 0;
    uint8_t race = 0;
    uint8_t gender = 0;
    uint8_t role = 0;
    int specIndex = -1;
    int specTab = -1;
    uint8_t gearTier = 0;
    uint8_t level = 1;
    uint32_t cost = 0;
    bool allowRaid = false;            // `.bot hire raid`: this login may join or make a raid
    ObjectGuid botGuid;
    bool claimed = false;
    bool charged = false;
    bool provisioned = false;
    time_t started = 0;
};

std::vector<Pending> g_pending;

// One accepted `.bot hire raid`, worked off a couple of slots per update.
struct RaidJob
{
    ObjectGuid master;
    std::vector<HireRaidSlot> roster;
    size_t cursor = 0;
    uint8_t level = 0;
    uint8_t tier = 0;
    bool raidSized = false;        // members + mustering + the plan outgrow a party
    bool hadGroup = false;         // the master has been seen in a group (start or a later step)
    bool convertedToRaid = false;
    bool capped = false;
    uint32_t requested = 0;
    uint32_t planned = 0;
    uint32_t hired = 0;
    uint32_t tanks = 0;
    uint32_t healers = 0;
    uint32_t dps = 0;
    uint64_t fee = 0;              // copper actually charged
    std::string stopMessage;       // empty = the whole roster was submitted
};

std::vector<RaidJob> g_raidJobs;
uint32_t g_elapsedMs = 0;

HireFeeConfig FeeConfig()
{
    HireFeeConfig config;
    config.cost.baseCopper = sPlayerbotAIConfig.hireBaseCostCopper;
    config.cost.mult2 = sPlayerbotAIConfig.hirePartyMult2;
    config.cost.mult3 = sPlayerbotAIConfig.hirePartyMult3;
    config.cost.mult4 = sPlayerbotAIConfig.hirePartyMult4;
    config.cost.raidFlatCopper = sPlayerbotAIConfig.hireRaidFlatCostCopper;
    for (uint8_t tier = 0; tier <= kHireGearTierMax; ++tier)
        config.tierMult[tier] = sPlayerbotAIConfig.hireGearTierCostMult[tier];
    return config;
}

bool IsGm(Player const* player)
{
    return player && player->GetSession() && player->GetSession()->GetSecurity() >= SEC_GAMEMASTER;
}

int SecurityOf(Player const* player)
{
    return player && player->GetSession() ? static_cast<int>(player->GetSession()->GetSecurity()) : 0;
}

// Live hires of this master plus the ones still mustering (they hold a slot before they are in world).
uint32_t ActiveHires(ObjectGuid master)
{
    uint32_t count = 0;
    for (ObjectGuid const& guid : BotMgr::Instance().BotGuids())
        if (BotMgr::Instance().MasterOf(guid) == master && HireLifecycle::Instance().IsHired(guid))
            ++count;
    for (Pending const& pending : g_pending)
        if (pending.master == master && (pending.botGuid.IsEmpty() || !BotMgr::Instance().IsBot(pending.botGuid)))
            ++count;
    return count;
}

// The master's hires that hold no seat of its group yet: they take one when they join. A pending hire already
// standing in the group is counted by the group's member count.
uint32_t MusteringHires(ObjectGuid master, Group* group)
{
    uint32_t count = 0;
    for (Pending const& pending : g_pending)
    {
        if (pending.master != master)
            continue;
        Player* bot = ObjectAccessor::FindPlayer(pending.botGuid);
        if (group && bot && group->IsMember(bot->GetGUID()))
            continue;
        ++count;
    }
    return count;
}

// A battleground raid temporarily replaces GetGroup(); hiring stays with the ordinary group.
Group* HireGroup(Player* player)
{
    if (!player)
        return nullptr;
    Group* group = player->GetGroup();
    return group && group->isBGGroup() ? player->GetOriginalGroup() : group;
}

bool InFivePlayerInstance(Player* who)
{
    return who && who->GetMap() && who->GetMap()->IsDungeon() && !who->GetMap()->IsRaid();
}

// Converting a party inside a five-player instance would silently stop its quests: the core gives a raid group
// no credit for a non-raid quest.
bool PartyInFivePlayerInstance(Group* group)
{
    if (!group)
        return false;
    for (Group::MemberSlot const& slot : group->GetMemberSlots())
        if (InFivePlayerInstance(ObjectAccessor::FindConnectedPlayer(slot.guid)))
            return true;
    return false;
}

Status StatusForVerdict(HireVerdict verdict)
{
    switch (verdict)
    {
        case HireVerdict::Ok: return Status::Ok;
        case HireVerdict::Disabled: return Status::Disabled;
        case HireVerdict::NoPermission: return Status::NoPermission;
        case HireVerdict::RecruiterRequired: return Status::RecruiterRequired;
        case HireVerdict::GroupFull: return Status::GroupFull;
        case HireVerdict::CapReached: return Status::CapReached;
        case HireVerdict::Poor: return Status::Poor;
        case HireVerdict::TierLocked: return Status::TierLocked;
        default: return Status::Failed;
    }
}

// The one-hire body with the raid flag; `.bot hire` calls it with false, a raid slot with true.
Outcome HireOne(Player* hirer, Selection const& selection, Creature* recruiter, bool allowRaid);

std::string MoneyText(uint32_t copper)
{
    uint32_t const gold = copper / 10000;
    uint32_t const silver = (copper % 10000) / 100;
    uint32_t const rest = copper % 100;
    std::string text;
    if (gold)
        text += std::to_string(gold) + "g ";
    if (silver || gold)
        text += std::to_string(silver) + "s ";
    text += std::to_string(rest) + "c";
    return text;
}

bool CrossFactionHireEnabled()
{
    return sPlayerbotAIConfig.hireCrossFactionNeutralInns &&
        sWorld->getBoolConfig(CONFIG_ALLOW_TWO_SIDE_INTERACTION_GROUP);
}

void Notify(ObjectGuid master, std::string const& text)
{
    Player* player = ObjectAccessor::FindPlayer(master);
    if (player && player->GetSession() && player->IsInWorld())
        ChatHandler(player->GetSession()).SendSysMessage(text);
}

// The module's own freshly created character, before any ledger row exists: deleting it is the only
// road back. The account is the one the character was made on, so nothing else can be hit.
void DeleteUnclaimed(ObjectGuid guid, uint32_t accountId)
{
    if (guid.IsEmpty() || !accountId)
        return;
    Player::DeleteFromDB(guid, accountId, true, true);
    gear::ForgetGearMode(uint32(guid.GetCounter()));
    LogAt("tortoisebots", LOG_LEVEL_INFO, "hire: unclaimed companion {} on account {} removed", guid.ToString(), accountId);
}

void Refund(Pending const& pending)
{
    if (!pending.charged || !pending.cost)
        return;
    Player* hirer = ObjectAccessor::FindPlayer(pending.master);
    if (hirer && hirer->IsInWorld() && hirer->GetSession())
    {
        hirer->ModifyMoney(int64_t(pending.cost));
        hirer->SaveToDB();
        return;
    }
    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    MailDraft("Your hire fee", "The hire of " + pending.name + " did not complete. Your fee is returned.")
        .AddMoney(pending.cost)
        .SendMailTo(trans, MailReceiver(pending.master.GetCounter()), MailSender(MAIL_NORMAL, 0, MAIL_STATIONERY_GM));
    CharacterDatabase.CommitTransaction(trans);
}

// Undo a hire that cannot finish: dismiss the ledger-owned hire (its deletion is the lifecycle's, with
// the three guards), or delete the unclaimed character directly; refund once.
void Abort(Pending& pending, std::string const& why)
{
    LogAt("tortoisebots", LOG_LEVEL_INFO, "hire: {} of {} aborted: {}", pending.name,
        pending.master.ToString(), why);
    if (DecideHireRollback(pending.claimed) == HireRollback::RefundAndDismiss)
        HireLifecycle::Instance().DismissForRefund(pending.botGuid, "the hire could not be provisioned");
    else
        DeleteUnclaimed(pending.botGuid, pending.characterAccountId);
    Refund(pending);
    Notify(pending.master, "Your hire of " + pending.name + " could not be completed: " + why + "." +
        (pending.charged ? " Your fee was returned." : " No gold was taken."));
}

void Provision(Player* bot, Pending const& pending)
{
    if (bot->GetLevel() != pending.level)
    {
        if (pending.level > bot->GetLevel())
            bot->GiveLevel(pending.level);
        else
        {
            bot->SetLevel(pending.level);
            bot->InitStatsForLevel(false);
        }
    }
    bot->SetXP(0);
    // The forced tab was stored before the login, so the level's own talent sync already spent the
    // points on it; this pass is the idempotent catch-up.
    talents::Sync(bot, "hire");
    std::string const specArg = GearSpecWord(bot->GetClass(), pending.specTab, pending.role);
    // A just-created character has no player history behind it: the outfit it arrived in and the levelled kit this
    // pass generates are both throwaway, so the tier kit below does not file them in its bags.
    TortoiseBots::ThrowawayGearScope throwawayGear(bot, true);
    gear::VarietyContext const variety{ sPlayerbotAIConfig.variedCompanionGear, 0, false };
    // The pool pass fills only the slots the kit leaves alone: a slot the kit covers belongs to the kit, and filling it
    // first would leave the levelled piece in the bags with the kit's copy equipped over it.
    uint32 const poolSlots = pending.gearTier > 0
        ? TierKitPoolFillMask(bot, pending.gearTier, pending.specIndex, 0)
        : gear::kGearAllSlots;
    if (poolSlots)
        gear::SetGearForTarget(bot, specArg, pending.level, -1, variety, poolSlots);
    if (pending.gearTier > 0 && !EquipTierSet(bot, pending.gearTier, pending.specIndex, variety))
        LogAt("tortoisebots", LOG_LEVEL_INFO, "hire: no tier {} set for {} ({}); the levelled kit stays",
            pending.gearTier, bot->GetName(), specArg.empty() ? "auto" : specArg);
    gear::RememberGearMode(uint32(bot->GetGUID().GetCounter()), GearMode{ pending.gearTier, 0 });
    // Field kit after the kit and the tier set: a bag slot the gear pass filled is not taken by a stack, and the
    // reagent/potion/food/bandage/thrown grants are the ones the hourly sweep re-runs.
    fieldkit::Stock(bot);
    bot->SaveToDB();
}

void SendParty(Group* group, Player* speaker, std::string const& text)
{
    WorldPackets::Chat::Chat packet;
    packet.Initialize(CHAT_MSG_PARTY, LANG_UNIVERSAL, speaker, nullptr, text);
    group->BroadcastPacket(packet.Write(), true);
}

// Highest rank the bot knows in the chain holding `head`. The spellbook keeps
// every learned rank while the client activates the top one, so the intro names
// that; rank ids do not sort by rank, so the depth comes from the core chain.
uint32_t HighestKnownRankInChain(Player* bot, uint32_t head)
{
    uint32_t const first = sSpellMgr->GetFirstSpellInChain(head);
    uint32_t best = 0;
    uint32_t bestDepth = 0;
    for (auto const& known : bot->GetSpellMap())
    {
        if (known.second.state == PLAYERSPELL_REMOVED || known.second.disabled)
            continue;
        if (sSpellMgr->GetFirstSpellInChain(known.first) != first)
            continue;
        uint32_t depth = 0;
        for (uint32_t p = known.first; p; ++depth)
        {
            uint32_t const prev = sSpellMgr->GetPrevSpellInChain(p);
            if (!prev || prev == p)
                break;
            p = prev;
        }
        if (!best || depth > bestDepth)
        {
            best = known.first;
            bestDepth = depth;
        }
    }
    return best;
}

// What the hire is and what it brought: the live spec, its three talent-point
// counts, then the class/role wishlist resolved to the highest known rank. The
// pending entry is dropped as soon as this returns, so the intro posts once.
void SendIntro(Player* bot, Pending const& pending)
{
    Group* group = bot->GetGroup();
    if (!group)
        return;
    uint8_t const role = pending.role ? pending.role : DefaultRoleForClass(bot->GetClass());
    auto const tabs = AiFactory::GetPlayerSpecTabs(bot);
    SendParty(group, bot, ComposeHireSpecLine(ai::ChatHelper::specName(bot),
        ai::ChatHelper::formatClass(bot->GetClass()),
        ai::ChatHelper::formatRole(static_cast<ai::BotRoles>(role)),
        tabs.at(0), tabs.at(1), tabs.at(2)));

    std::vector<std::string> const names = CollectHireKeySpells(bot->GetClass(), role,
        [bot](uint32_t head) -> std::string
        {
            uint32_t const rank = HighestKnownRankInChain(bot, head);
            SpellInfo const* info = rank ? sSpellMgr->GetSpellInfo(rank, DIFFICULTY_NONE) : nullptr;
            if (!info || info->IsPassive())
                return "";
            return ai::ChatHelper::formatSpell(info);
        });
    if (!names.empty())
        SendParty(group, bot, "Key spells: " + FormatHireSpellList(names));
}

// One step of a mustering hire. True when the entry is finished (joined or aborted).
bool StepCreate(Pending& pending)
{
    if (BotMgr::Instance().CreationInFlight(pending.name))
        return false;

    ObjectGuid const guid = sCharacterCache->GetCharacterGuidByName(pending.name);
    if (guid.IsEmpty())
    {
        // The character commit failed: nothing was charged yet.
        LogAt("tortoisebots", LOG_LEVEL_ERROR, "hire: the character {} was never created on account {}",
            pending.name, pending.characterAccountId);
        Notify(pending.master, "Your companion could not be created. No gold was taken.");
        return true;
    }
    uint32_t const accountId = sCharacterCache->GetCharacterAccountIdByGuid(guid);
    if (accountId != pending.characterAccountId)
    {
        LogAt("tortoisebots", LOG_LEVEL_ERROR, "hire: {} exists on account {} instead of the hire account {}; not touched",
            pending.name, accountId, pending.characterAccountId);
        Notify(pending.master, "Your companion could not be created. No gold was taken.");
        return true;
    }
    pending.botGuid = guid;

    Player* hirer = ObjectAccessor::FindPlayer(pending.master);
    if (!hirer || !hirer->IsInWorld())
        return false;   // wait for the hirer (the timeout undoes the hire)
    if (pending.cost && hirer->GetMoney() < pending.cost)
    {
        DeleteUnclaimed(guid, pending.characterAccountId);
        Notify(pending.master, "You cannot afford that companion (" + MoneyText(pending.cost) + ").");
        return true;
    }
    if (!HireLifecycle::Instance().Claim(guid, pending.master, pending.ownerAccountId, pending.characterAccountId))
    {
        DeleteUnclaimed(guid, pending.characterAccountId);
        Notify(pending.master, "Could not record your hire. No gold was taken.");
        return true;
    }
    pending.claimed = true;
    HireLifecycle::Instance().SetGearTier(guid, pending.gearTier);

    // The brain the login builds reads the forced role and spec tab from the store.
    PlayerbotAIStorage::Instance().SetPlayerForcedRole(guid, pending.role);
    if (pending.specTab >= 0)
        PlayerbotAIStorage::Instance().SetPlayerForcedSpecTab(guid, static_cast<int8>(pending.specTab));

    // Charged only now, with the character confirmed and the ledger written.
    if (pending.cost)
    {
        hirer->ModifyMoney(-int64_t(pending.cost));
        hirer->SaveToDB();
        pending.charged = true;
    }
    // A party that became a raid while this hire was mustering: its login joins that raid. A party still
    // keeps the single hire's 5-man rule (only `.bot hire raid` passes allowRaid into a conversion).
    Group* hireGroup = HireGroup(hirer);
    bool const joinRaid = pending.allowRaid || (hireGroup && hireGroup->isRaidGroup());
    std::string const error = BotMgr::Instance().Login(guid, pending.master, false, false, false, true, joinRaid);
    if (!error.empty())
    {
        Abort(pending, error);
        return true;
    }
    return false;
}

bool StepLogin(Pending& pending)
{
    Player* bot = BotMgr::Instance().FindBot(pending.botGuid);
    switch (DecideLoginWait(bot != nullptr, BotMgr::Instance().IsBot(pending.botGuid),
        time(nullptr) - pending.started > kPendingTimeoutSec))
    {
        case LoginWait::Failed:
            Abort(pending, "its login did not start");
            return true;
        case LoginWait::TimedOut:
            Abort(pending, "its login did not finish in time");
            return true;
        case LoginWait::Loading:
            return false;
        case LoginWait::InWorld:
            break;
    }
    if (!pending.provisioned)
    {
        Provision(bot, pending);
        pending.provisioned = true;
    }

    Player* master = ObjectAccessor::FindPlayer(pending.master);
    Group* group = bot->GetGroup();
    bool const grouped = group && master && master->GetGroup() == group;
    if (grouped)
    {
        HireLifecycle::Instance().MarkGrouped(pending.botGuid);
        SendIntro(bot, pending);
        return true;
    }
    if (time(nullptr) - pending.started > kPendingTimeoutSec)
    {
        Abort(pending, "it did not join your party");
        return true;
    }
    return false;
}

bool Step(Pending& pending)
{
    // Creation is not cancellable: the character commit answers on a later tick. A commit that never
    // answers leaves nothing charged; the character, if it lands afterwards, is on a hire account P1
    // reuses and has no ledger row, so it is never a companion.
    if (!pending.claimed && BotMgr::Instance().CreationInFlight(pending.name))
    {
        if (time(nullptr) - pending.started > kPendingTimeoutSec)
        {
            LogAt("tortoisebots", LOG_LEVEL_ERROR, "hire: the character {} did not commit in time; nothing was charged", pending.name);
            return true;
        }
        return false;
    }
    if (time(nullptr) - pending.started > kPendingTimeoutSec)
    {
        Abort(pending, "it did not arrive in time");
        return true;
    }
    return pending.claimed ? StepLogin(pending) : StepCreate(pending);
}

// Closing summary and the structured line the add-on reads.
void ReportRaidJob(Player* master, RaidJob const& job)
{
    bool const complete = job.cursor >= job.roster.size() && job.stopMessage.empty();
    uint32_t const fee = static_cast<uint32_t>(std::min<uint64_t>(job.fee, 0xFFFFFFFFull));
    std::string line = "TortoiseBots: hire raid: hired " + std::to_string(job.hired) + ": " +
        std::to_string(job.tanks) + " tank / " + std::to_string(job.healers) + " healer / " +
        std::to_string(job.dps) + " dps, tier " + std::to_string(static_cast<uint32_t>(job.tier)) + " (" +
        TierName(job.tier) + "), fee " + MoneyText(fee) + ".";
    if (job.capped)
        line += " Capped by AiPlayerbot.HireMaxBotsPerPlayer or the free raid seats.";
    if (job.hired)
        line += " Your companions are mustering.";
    Notify(job.master, line);
    if (!job.stopMessage.empty())
        Notify(job.master, "TortoiseBots: hire raid: stopped after " + std::to_string(job.hired) + " of " +
            std::to_string(job.planned) + ": " + job.stopMessage);
    addon::Send(master, "TBM:HIRE_RAID|" + std::string(complete ? "ok" : "partial") + "|" +
        std::to_string(job.hired) + "|" + std::to_string(job.planned) + "|" + std::to_string(job.tanks) + "|" +
        std::to_string(job.healers) + "|" + std::to_string(job.dps) + "|" +
        std::to_string(static_cast<uint32_t>(job.tier)) + "|" + std::to_string(fee) + "|" + addon::Safe(job.stopMessage));
}

// One step of every queued raid job: at most kRaidHiresPerStep HireOne calls in total, so a 39-companion plan
// spreads its character creations over ticks. A loading master holds its job; one that left the world or the
// group ends it, and nothing more is hired or charged.
void StepRaidJobs()
{
    uint32_t budget = kRaidHiresPerStep;
    for (size_t index = 0; index < g_raidJobs.size();)
    {
        RaidJob& job = g_raidJobs[index];
        Player* master = ObjectAccessor::FindConnectedPlayer(job.master);
        bool const live = master && master->GetSession() != nullptr;
        bool const inWorld = master && master->IsInWorld();
        bool const teleporting = master && master->IsBeingTeleportedFar();
        Group* group = master ? HireGroup(master) : nullptr;
        if (group)
            job.hadGroup = true;

        RaidJobStepDecision const step =
            DecideRaidJobStep(master != nullptr, live, inWorld, teleporting, job.hadGroup, group != nullptr);
        if (step.step == RaidJobStep::Wait)
        {
            ++index;
            continue;
        }
        bool finished = false;
        if (step.step == RaidJobStep::Stop)
        {
            job.stopMessage = step.message;
            finished = true;
        }
        else if (group && !group->IsLeader(master->GetGUID()))
        {
            job.stopMessage = "you are no longer the party leader.";
            finished = true;
        }

        while (!finished && budget > 0 && job.cursor < job.roster.size())
        {
            // A master who started solo has no group until the first companions join: make it a raid before a
            // sixth join would be refused as a full party. A binding or run started meanwhile would end, so the
            // batch stops instead of taking the party over.
            if (job.raidSized && group && !group->isRaidGroup() && !job.convertedToRaid)
            {
                std::string blocked;
                if (h3::RaidConvertBlocked(group, blocked))
                {
                    job.stopMessage = blocked + " Nothing more was hired.";
                    finished = true;
                    break;
                }
                group->ConvertToRaid();
                job.convertedToRaid = true;
                Notify(job.master, "Your party became a raid.");
            }
            --budget;
            HireRaidSlot const& slot = job.roster[job.cursor];
            Selection selection;
            selection.classId = slot.classId;
            selection.role = slot.role;
            selection.gearTier = job.tier;
            selection.level = job.level;
            selection.specIndex = RaidSlotSpecIndex(slot.classId, slot.role);
            if (!PickHireRace(master, slot.classId, selection.race))
            {
                job.stopMessage = "no race of your faction can be a " + ai::ChatHelper::formatClass(slot.classId) + ".";
                finished = true;
                break;
            }
            selection.gender = static_cast<uint8_t>(urand(0, 1));
            Outcome const one = HireOne(master, selection, nullptr, true);
            if (one.status != Status::Ok)
            {
                job.stopMessage = one.message;
                finished = true;
                break;
            }
            ++job.cursor;
            ++job.hired;
            job.fee += one.cost;
            if (slot.role == kHireRoleTank)
                ++job.tanks;
            else if (slot.role == kHireRoleHealer)
                ++job.healers;
            else
                ++job.dps;
        }

        if (job.cursor >= job.roster.size())
            finished = true;
        if (!finished)
        {
            ++index;
            continue;
        }
        LogAt("tortoisebots", LOG_LEVEL_INFO, "hire raid: {} of {} hired (planned {}, tier {}){}", job.hired,
            job.requested, job.planned, static_cast<uint32_t>(job.tier),
            job.stopMessage.empty() ? std::string() : "; stopped: " + job.stopMessage);
        if (live && inWorld && master)
            ReportRaidJob(master, job);
        g_raidJobs.erase(g_raidJobs.begin() + index);
    }
}

} // namespace

bool Enabled()
{
    return BotMgr::Instance().Enabled() && sPlayerbotAIConfig.hireEnabled;
}

bool HireAnywhere()
{
    return sPlayerbotAIConfig.hireAnywhere;
}

uint32_t QuoteFee(Player* hirer, uint8_t level, uint8_t gearTier)
{
    if (!hirer)
        return 0;
    HireLevelResult const resolved = ResolveHireLevel(hirer->GetLevel(), level,
        sPlayerbotAIConfig.hireMaxLevelAboveHirer, IsGm(hirer));
    uint8_t const tier = EffectiveGearTier(sPlayerbotAIConfig.hireGearTiersEnabled, resolved.level, gearTier);
    uint32_t const quoted = QuoteHireFee(FeeConfig(), ActiveHires(hirer->GetGUID()), resolved.level, tier);
    return ChargeableHireFee(quoted, SecurityOf(hirer), sPlayerbotAIConfig.hireFreeMinSecurity);
}

namespace
{

Outcome HireOne(Player* hirer, Selection const& selection, Creature* recruiter, bool allowRaid)
{
    Outcome outcome;
    if (!hirer || !hirer->GetSession() || !hirer->IsInWorld())
    {
        outcome.status = Status::Failed;
        outcome.message = "You must be in-game to hire a companion.";
        return outcome;
    }
    if (BotMgr::Instance().IsBot(hirer->GetGUID()))
    {
        outcome.status = Status::Failed;
        outcome.message = "Only a player can hire a companion.";
        return outcome;
    }

    uint8_t const classId = selection.classId;
    if (!classId || !selection.race || selection.gender > 1)
    {
        outcome.status = Status::InvalidChoice;
        outcome.message = "Choose a class, race, and gender first.";
        return outcome;
    }
    if (!sObjectMgr->GetPlayerInfo(selection.race, classId))
    {
        outcome.status = Status::InvalidChoice;
        outcome.message = "That race cannot be that class.";
        return outcome;
    }
    Team const hireTeam = Player::TeamForRace(selection.race);
    if (hireTeam != hirer->GetTeam() && !(selection.anyFaction && CrossFactionHireEnabled()))
    {
        outcome.status = Status::InvalidChoice;
        outcome.message = "That race fights for the other faction.";
        return outcome;
    }
    uint8_t const role = selection.role ? selection.role : DefaultRoleForClass(classId);
    if (!ClassCanRole(classId, role))
    {
        outcome.status = Status::InvalidChoice;
        outcome.message = "That class cannot fill that role.";
        return outcome;
    }
    if (classId == kHireClassShaman && role == kHireRoleTank)
    {
        if (!sPlayerbotAIConfig.shamanTankEnabled)
        {
            outcome.status = Status::InvalidChoice;
            outcome.message = "The experimental shaman tank is turned off on this server.";
            return outcome;
        }
        if (hirer->GetLevel() < 10)
        {
            outcome.status = Status::InvalidChoice;
            outcome.message = "Enhancement (Tank) needs level 10 (Earthshaker Slam taunt). Level up and hire again.";
            return outcome;
        }
    }
    int const specTab = SpecTabForIndex(classId, selection.specIndex);

    HireLevelResult const levelChoice = ResolveHireLevel(hirer->GetLevel(), selection.level,
        sPlayerbotAIConfig.hireMaxLevelAboveHirer, IsGm(hirer));
    uint32_t const level = levelChoice.level;
    uint8_t const tier = EffectiveGearTier(sPlayerbotAIConfig.hireGearTiersEnabled, level, selection.gearTier);
    uint8_t highest = 0;
    if (tier > 0)
        highest = HighestUnlockedTier(hirer);

    Group* group = hirer->GetGroup();
    HireGateFacts facts;
    facts.realPlayer = true;
    facts.enabled = Enabled();
    facts.accountAllowed = SecurityOf(hirer) >= static_cast<int>(sPlayerbotAIConfig.hireMinAccountSecurity);
    facts.pvpAllowedNow = MayHireForPvpState(sPlayerbotAIConfig.hireAllowPvP,
        hirer->InBattleground(), hirer->InBattlegroundQueue());
    facts.hasRecruiter = recruiter != nullptr;
    facts.hireAnywhere = HireAnywhere();
    facts.tiersEnabled = sPlayerbotAIConfig.hireGearTiersEnabled;
    facts.requestedTier = tier;
    facts.highestUnlockedTier = highest;
    facts.hireLevel = level;
    facts.activeHires = ActiveHires(hirer->GetGUID());
    facts.maxHires = sPlayerbotAIConfig.hireMaxBotsPerPlayer;
    facts.groupMembers = group ? group->GetMembersCount() : 0;
    facts.groupIsRaid = group && group->isRaidGroup();
    facts.raidHire = allowRaid;
    uint32_t const cost = ChargeableHireFee(QuoteHireFee(FeeConfig(), facts.activeHires, level, tier),
        SecurityOf(hirer), sPlayerbotAIConfig.hireFreeMinSecurity);
    facts.canAfford = hirer->GetMoney() >= cost;

    HireGateResult const gate = DecideHireGates(facts);
    if (gate.verdict != HireVerdict::Ok)
    {
        outcome.status = StatusForVerdict(gate.verdict);
        outcome.message = gate.message;
        if (gate.verdict == HireVerdict::Poor)
            outcome.message = "You cannot afford that companion (" + MoneyText(cost) + ").";
        if (gate.verdict == HireVerdict::TierLocked)
            outcome.message = "That equipment is not unlocked yet. Your highest available tier is " +
                TierName(highest) + " (tier " + std::to_string(highest) + ").";
        outcome.cost = cost;
        return outcome;
    }

    std::string accountError;
    uint32_t const characterAccountId = AcquireHireAccount(accountError);
    if (!characterAccountId)
    {
        outcome.status = Status::Failed;
        outcome.message = "No mercenary account is available right now. Try again shortly.";
        LogAt("tortoisebots", LOG_LEVEL_ERROR, "hire: no hire account for {} ({}): {}", hirer->GetName(),
            hirer->GetGUID().ToString(), accountError.empty() ? "no reason given" : accountError);
        return outcome;
    }

    std::string name;
    std::string createError = "no usable character name came up";
    for (int attempt = 0; attempt < 4; ++attempt)
    {
        name = PickBotCharacterName(selection.race, classId, selection.gender);
        if (name.empty())
            continue;
        createError = BotMgr::Instance().CreateCharacter(characterAccountId, name, selection.race, classId, selection.gender);
        if (createError.empty())
            break;
        name.clear();
    }
    if (name.empty())
    {
        outcome.status = Status::Failed;
        outcome.message = "No mercenary of that kind is available right now. Try again shortly.";
        LogAt("tortoisebots", LOG_LEVEL_ERROR, "hire: character creation for {} failed: {}", hirer->GetName(), createError);
        return outcome;
    }

    Pending pending;
    pending.master = hirer->GetGUID();
    pending.ownerAccountId = hirer->GetSession()->GetAccountId();
    pending.characterAccountId = characterAccountId;
    pending.name = name;
    pending.classId = classId;
    pending.race = selection.race;
    pending.gender = selection.gender;
    pending.role = role;
    pending.specIndex = selection.specIndex;
    pending.specTab = specTab;
    pending.gearTier = tier;
    pending.level = static_cast<uint8_t>(level);
    pending.cost = cost;
    pending.allowRaid = allowRaid;
    pending.started = time(nullptr);
    g_pending.push_back(pending);

    outcome.status = Status::Ok;
    outcome.cost = cost;
    outcome.botName = name;
    outcome.message = "Hired " + name + " for " + (cost ? MoneyText(cost) : "free") +
        ". Your companion is mustering.";
    if (selection.level)
    {
        outcome.message += " Level " + std::to_string(level) + ".";
        if (levelChoice.clamped)
            outcome.message += " The level you asked for is above your limit (" +
                std::to_string(levelChoice.maxAllowed) + ").";
    }
    return outcome;
}

} // namespace

Outcome Hire(Player* hirer, Selection const& selection, Creature* recruiter)
{
    return HireOne(hirer, selection, recruiter, false);
}

RaidOutcome HireRaid(Player* hirer, HireRaidRequest const& request)
{
    RaidOutcome out;
    auto refuse = [&out](char const* code, Status status, std::string message) -> RaidOutcome
    {
        out.code = code;
        out.status = status;
        out.message = std::move(message);
        return out;
    };

    if (!hirer || !hirer->GetSession() || !hirer->IsInWorld())
        return refuse("failed", Status::Failed, "You must be in-game to hire a companion.");
    if (BotMgr::Instance().IsBot(hirer->GetGUID()))
        return refuse("failed", Status::Failed, "Only a player can hire a companion.");

    HireLevelResult const levelChoice = ResolveHireLevel(hirer->GetLevel(), request.level,
        sPlayerbotAIConfig.hireMaxLevelAboveHirer, IsGm(hirer));
    uint32_t const level = levelChoice.level;
    uint8_t const tier = EffectiveGearTier(sPlayerbotAIConfig.hireGearTiersEnabled, level, request.tier);
    uint8_t highest = 0;
    if (tier > 0)
        highest = HighestUnlockedTier(hirer);

    Group* group = HireGroup(hirer);
    uint32_t const owned = ActiveHires(hirer->GetGUID());
    uint32_t const mustering = MusteringHires(hirer->GetGUID(), group);

    HireGateFacts facts;
    facts.realPlayer = true;
    facts.enabled = Enabled();
    facts.accountAllowed = SecurityOf(hirer) >= static_cast<int>(sPlayerbotAIConfig.hireMinAccountSecurity);
    facts.pvpAllowedNow = MayHireForPvpState(sPlayerbotAIConfig.hireAllowPvP,
        hirer->InBattleground(), hirer->InBattlegroundQueue());
    facts.hasRecruiter = false;
    facts.hireAnywhere = HireAnywhere();
    facts.tiersEnabled = sPlayerbotAIConfig.hireGearTiersEnabled;
    facts.requestedTier = tier;
    facts.highestUnlockedTier = highest;
    facts.hireLevel = level;
    facts.activeHires = owned;
    facts.maxHires = sPlayerbotAIConfig.hireMaxBotsPerPlayer;
    facts.groupMembers = group ? group->GetMembersCount() : 1;
    facts.groupIsRaid = group && group->isRaidGroup();
    facts.raidHire = true;
    facts.canAfford = true;
    HireGateResult const gate = DecideHireGates(facts);
    if (gate.verdict != HireVerdict::Ok)
    {
        out.status = StatusForVerdict(gate.verdict);
        out.message = gate.message;
        if (gate.verdict == HireVerdict::TierLocked)
            out.message = "That equipment is not unlocked yet. Your highest available tier is " +
                TierName(highest) + " (tier " + std::to_string(highest) + ").";
        return out;
    }

    for (RaidJob const& job : g_raidJobs)
        if (job.master == hirer->GetGUID())
            return refuse("busy", Status::Failed, "A raid hire is already running. Wait for its summary line.");

    RaidSeatFacts seatFacts;
    seatFacts.configMax = sPlayerbotAIConfig.hireMaxBotsPerPlayer;
    seatFacts.owned = owned;
    seatFacts.groupMembers = group ? group->GetMembersCount() : 1;
    seatFacts.mustering = mustering;
    RaidSeatPlan const seat = DecideRaidSeats(seatFacts);
    if (!seat.ok)
        return refuse(seat.code.c_str(), seat.code == "cap" ? Status::CapReached : Status::GroupFull, seat.message);

    if (group && !group->IsLeader(hirer->GetGUID()))
        return refuse("not-leader", Status::GroupFull,
            "Only the party leader can hire into the group. Nothing was hired.");

    uint32_t requestedTotal = 0;
    for (HireRaidEntry const& entry : request.entries)
        requestedTotal += entry.count;
    if (requestedTotal > kHireRaidMaxCompanions)
        return refuse("raid-full", Status::GroupFull, "A raid holds at most " +
            std::to_string(kHireRaidMaxCompanions) + " companions plus you; you asked for " +
            std::to_string(requestedTotal) + ".");

    uint32_t classMask = 0;
    for (uint8_t classId : { kHireClassWarrior, kHireClassPaladin, kHireClassHunter, kHireClassRogue,
        kHireClassPriest, kHireClassShaman, kHireClassMage, kHireClassWarlock, kHireClassDruid })
    {
        for (uint32 race = 1; race <= 11; ++race)
        {
            if (Player::TeamForRace(static_cast<uint8>(race)) == hirer->GetTeam() &&
                sObjectMgr->GetPlayerInfo(race, classId))
            {
                classMask |= 1u << classId;
                break;
            }
        }
    }

    HireRaidSpread spread;
    if (!ParseHireRaidSpread(sPlayerbotAIConfig.hireRaidSpread, spread))
        ParseHireRaidSpread(kHireRaidSpreadDefault, spread);
    HireRaidClassRules rules;
    rules.canRole = &ClassCanRole;
    rules.defaultRole = &DefaultRoleForClass;

    std::vector<HireRaidSlot> roster;
    std::string error;
    uint32_t requested = 0;
    if (!BuildHireRaidRoster(request, spread, classMask, rules, seat.room, roster, requested, error,
            kHireRaidMaxCompanions))
        return refuse("bad-choice", Status::InvalidChoice, error);
    uint32_t const planned = static_cast<uint32_t>(roster.size());
    bool const capped = planned < requested;

    std::string const shamanRefusal =
        RaidShamanTankRefusal(roster, hirer->GetLevel(), sPlayerbotAIConfig.shamanTankEnabled);
    if (!shamanRefusal.empty())
        return refuse("bad-shaman", Status::InvalidChoice, shamanRefusal);

    // One quote for the whole plan: slot i pays the fee at owned + i, as the single hire at that order would.
    HireFeeConfig const fee = FeeConfig();
    RaidHireQuote const quote = QuoteRaidHire(planned, hirer->GetMoney(), [&](uint32_t slot)
    {
        return ChargeableHireFee(QuoteHireFee(fee, owned + slot, level, tier), SecurityOf(hirer),
            sPlayerbotAIConfig.hireFreeMinSecurity);
    });
    if (quote.total > hirer->GetMoney())
        return refuse("poor", Status::Poor, "A raid of " + std::to_string(planned) + " companions costs " +
            MoneyText(static_cast<uint32_t>(std::min<uint64_t>(quote.total, 0xFFFFFFFFull))) + "; you have " +
            MoneyText(static_cast<uint32_t>(std::min<uint64_t>(hirer->GetMoney(), 0xFFFFFFFFull))) +
            " (enough for " + std::to_string(quote.affordable) + "). Nothing was hired.");

    RaidRoleCounts const counts = CountRaidRoles(roster);
    uint32_t const planTanks = counts.tanks;
    uint32_t const planHealers = counts.healers;
    uint32_t const planDps = counts.dps;

    uint32_t const members = group ? group->GetMembersCount() : 1;
    bool const raidSized = members + mustering + planned > 5;
    if (group && group->isRaidGroup() && !BotMgr::Instance().RaidsEnabled())
        return refuse("raids-off", Status::GroupFull,
            "TortoiseBots.Raid.Enable = 0: companions cannot join a raid on this server. Nothing was hired.");
    std::string blockedReason;
    bool const convertBlocked = group && h3::RaidConvertBlocked(group, blockedReason);
    RaidConvertFacts convertFacts;
    convertFacts.raidSized = raidSized;
    convertFacts.hasGroup = group != nullptr;
    convertFacts.isRaid = group && group->isRaidGroup();
    convertFacts.raidsEnabled = BotMgr::Instance().RaidsEnabled();
    convertFacts.isLeader = !group || group->IsLeader(hirer->GetGUID());
    convertFacts.partyInInstance = group ? (PartyInFivePlayerInstance(group) || InFivePlayerInstance(hirer))
                                         : InFivePlayerInstance(hirer);
    convertFacts.convertBlocked = convertBlocked;
    RaidConvertDecision const convert = DecideRaidConversion(convertFacts);
    if (convert.step == RaidConvertStep::Refused)
        return refuse(convert.code.c_str(), Status::GroupFull,
            convert.code == "busy-group" && !blockedReason.empty()
                ? blockedReason + ". Nothing was hired." : convert.message);
    bool convertedToRaid = false;
    if (convert.step == RaidConvertStep::Convert)
    {
        group->ConvertToRaid();
        convertedToRaid = true;
    }

    RaidJob job;
    job.master = hirer->GetGUID();
    job.roster = std::move(roster);
    job.level = static_cast<uint8_t>(level);
    job.tier = tier;
    job.raidSized = raidSized;
    job.hadGroup = group != nullptr;
    job.convertedToRaid = convertedToRaid;
    job.capped = capped;
    job.requested = requested;
    job.planned = planned;
    g_raidJobs.push_back(job);

    out.status = Status::Ok;
    out.started = true;
    out.message = "hiring " + std::to_string(planned) + " companions: " + std::to_string(planTanks) +
        " tank / " + std::to_string(planHealers) + " healer / " + std::to_string(planDps) + " dps, tier " +
        std::to_string(static_cast<uint32_t>(tier)) + " (" + TierName(tier) + "), total fee " +
        MoneyText(static_cast<uint32_t>(std::min<uint64_t>(quote.total, 0xFFFFFFFFull))) +
        ". They arrive over the next few seconds; a summary follows.";
    if (capped)
        out.message += " Capped by AiPlayerbot.HireMaxBotsPerPlayer or the free raid seats.";
    if (convertedToRaid)
        out.message += " Your party became a raid.";
    else if (raidSized && !group)
        out.message += " Your party becomes a raid as the companions join.";
    return out;
}

bool PickHireRace(Player* hirer, uint8 classId, uint8& race)
{
    if (!hirer || !classId)
        return false;
    std::vector<uint8> pool;
    for (uint32 candidate = 1; candidate <= 11; ++candidate)
        if (Player::TeamForRace(static_cast<uint8>(candidate)) == hirer->GetTeam() &&
            sObjectMgr->GetPlayerInfo(candidate, classId))
            pool.push_back(static_cast<uint8>(candidate));
    if (pool.empty())
        return false;
    race = pool[urand(0, static_cast<uint32>(pool.size() - 1))];
    return true;
}

void Update(uint32_t diff)
{
    if (g_pending.empty() && g_raidJobs.empty())
        return;
    g_elapsedMs += diff;
    if (g_elapsedMs < kUpdateStepMs)
        return;
    g_elapsedMs = 0;

    if (!g_raidJobs.empty())
        StepRaidJobs();
    if (g_pending.empty())
        return;

    uint32_t finished = 0;
    for (auto it = g_pending.begin(); it != g_pending.end() && finished < kProvisionPerStep;)
    {
        // The hire ended while mustering (dismissed, collapsed ledger): nothing left to provision.
        if (it->claimed && !HireLifecycle::Instance().IsHired(it->botGuid))
        {
            it = g_pending.erase(it);
            continue;
        }
        if (Step(*it))
        {
            it = g_pending.erase(it);
            ++finished;
        }
        else
            ++it;
    }
}

void AdvertiseAddonCaps()
{
    if (Enabled())
        addon::AdvertiseCap("hiring");
    if (HireAnywhere())
        addon::AdvertiseCap("hire-anywhere");
}

bool ShamanTankEnabled()
{
    return sPlayerbotAIConfig.shamanTankEnabled;
}

std::vector<std::string> FeatureLines()
{
    std::vector<std::string> lines;
    lines.push_back(addoninfo::FeatureLine("hiring", Enabled() ? "on" : "off",
        "Companion hiring"));
    lines.push_back(addoninfo::FeatureLine("hire-max",
        std::to_string(sPlayerbotAIConfig.hireMaxBotsPerPlayer), "Hires per player"));
    lines.push_back(addoninfo::FeatureLine("hire-pvp", sPlayerbotAIConfig.hireAllowPvP ? "on" : "off",
        "Hires in battlegrounds"));
    lines.push_back(addoninfo::FeatureLine("hire-anywhere", sPlayerbotAIConfig.hireAnywhere ? "on" : "off",
        "Hire anywhere"));
    lines.push_back(addoninfo::FeatureLine("hire-tier", sPlayerbotAIConfig.hireGearTiersEnabled ? "on" : "off",
        "Gear tiers"));
    return lines;
}

} // namespace hire
} // namespace TortoiseBots

#else

// Without the engine nothing is hired and the add-on hears no capability. The contract's declarations
// exist only for the slice build; no option-OFF translation unit calls them (CMakeLists.txt keeps this
// file out of that build).

#endif
