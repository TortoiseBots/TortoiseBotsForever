#include "playerbot/playerbot.h"
#include "ReadyCheckAction.h"
#include "playerbot/PlayerbotAIConfig.h"
#include "playerbot/ReadyRebuffPolicy.h"

#include "ObjectAccessor.h"

#include "host/TbReadyCheck.h"

using namespace ai;

namespace
{
using TortoiseBots::readycheck::Facts;
using TortoiseBots::readycheck::Limits;

// TB's ReportReadiness inputs, read through the engine's own values: health and mana, the item families `item count`
// resolves, and the hunter's pet. `has mana` is the bot's own power type, not the current mana the engine value reads,
// so a mana class at 0 mana fails the check TB's ManaChecker let through. The requester's half comes from the host,
// which knows the check's requester.
Facts ReadFacts(AiObjectContext* context, Player* bot)
{
    Facts facts;
    facts.inWorld = true;
    facts.alive = bot->IsAlive();
    facts.healthPct = context->GetValue<uint8>("health", "self target")->Get();
    facts.hasMana = bot->GetPowerType() == POWER_MANA;
    facts.manaPct = facts.hasMana ? context->GetValue<uint8>("mana", "self target")->Get() : 0;
    facts.hunter = bot->GetClass() == CLASS_HUNTER;
    Pet* const pet = bot->GetPet();
    facts.hasPet = pet != nullptr;
    facts.petUnhappy = pet && pet->GetHappinessState() == Pet::UNHAPPY;
    facts.food = context->GetValue<uint32>("item count", "food")->Get();
    facts.water = context->GetValue<uint32>("item count", "water")->Get();
    facts.healingPotions = context->GetValue<uint32>("item count", "healing potion")->Get();
    facts.manaPotions = context->GetValue<uint32>("item count", "mana potion")->Get();
    return facts;
}

// The operator's own thresholds (the engine config's AlmostFullHealth, MediumHealth and SightDistance).
Limits ReadLimits()
{
    Limits limits;
    limits.almostFullHealthPct = sPlayerbotAIConfig.almostFullHealth;
    limits.mediumHealthPct = sPlayerbotAIConfig.mediumHealth;
    limits.sightYards = sPlayerbotAIConfig.sightDistance;
    return limits;
}

// The force-rebuff window the top-off pass reads (Trigger::BypassIntervalForRebuff, the heal veto, the buff proposal).
// False when the values are not registered, in which case the check is answered at once rather than held with no top-off.
bool OpenTopOffWindow(AiObjectContext* context)
{
    Value<int32>* begin = context->GetValue<int32>("manual int", "force rebuff begin ms");
    Value<bool>* pending = context->GetValue<bool>("manual bool", "force rebuff buff pending");
    Value<bool>* proposed = context->GetValue<bool>("manual bool", "force rebuff buff proposed");
    if (!begin || !pending || !proposed)
        return false;
    begin->Set(int32(WorldTimer::getMSTime()));
    pending->Set(false);
    proposed->Set(false);
    return true;
}

bool SetConfirmAnchor(AiObjectContext* context, time_t when)
{
    Value<time_t>* anchor = context->GetValue<time_t>("manual time", ai::ReadyRebuffAnchorKey());
    if (!anchor)
        return false;
    anchor->Set(when);
    return true;
}
} // namespace

bool ReadyCheckAction::Execute(Event& event)
{
    if (!bot || !bot->IsInWorld())
        return false;

    // The initiator of the check (named by the core's packet) or, for a manual order, the player who gave it (the
    // engine event's owner: a group leader may order a party member's bot, whose AI master is someone else). The
    // master is only the fallback for an order that names no player. An incoming check whose initiator has left
    // carries no requester, so its report goes to nobody rather than to the bot's master; a bot asking itself is no
    // requester.
    WorldPacket& packet = event.GetPacket();
    bool const fromCore = !packet.empty() && packet.GetOpcode() == SMSG_READY_CHECK_STARTED;

    // The event can wait behind another action before it runs, so the check is named by what the core sent, not by the
    // state the poll saw: its group, its initiator and the session start it came from. The starter is resolved again
    // here, and the party and start are checked again in Answer.
    TortoiseBots::readycheck::Check check;
    if (fromCore)
    {
        int64_t durationMs = 0;
        packet.rpos(0);
        packet >> check.partyIndex >> check.party >> check.initiator >> durationMs >> check.serial;
    }
    Player* initiator = fromCore && !check.initiator.IsEmpty()
        ? ObjectAccessor::FindConnectedPlayer(check.initiator)
        : nullptr;
    Player* requester = TortoiseBots::readycheck::RequesterOf(fromCore, initiator, event.GetOwner(), GetMaster(), bot);

    Facts facts = ReadFacts(context, bot);
    TortoiseBots::readycheck::FillRequester(facts, bot, requester);
    Limits const limits = ReadLimits();

    // TB's deferred confirm: an incoming check is reported now and answered after the top-off, while a manual "ready"
    // order is an explicit answer and never waits. The session keeps the check (Defer marks it taken) so the reply can
    // name the exact run it answers; a start answered or replaced in the meantime refuses the hold and the check is
    // answered here, as it would have been with the switch off.
    if (ai::ReadyRebuffShouldHold(sPlayerbotAIConfig.forceRebuffOnReadyCheck, bot->IsInCombat(), fromCore) &&
        TortoiseBots::readycheck::Defer(bot, check))
    {
        // The anchor and the window are what the top-off pass reads. Without them the check is answered now, as it
        // would have been with the switch off, rather than held until the cap with nothing running.
        if (SetConfirmAnchor(context, time(0)) && OpenTopOffWindow(context))
        {
            TortoiseBots::readycheck::Report(bot, requester, facts);
            return true;
        }
    }

    TortoiseBots::readycheck::Outcome const outcome =
        TortoiseBots::readycheck::Answer(bot, requester, facts, limits, check, true);

    // Every answer settles the check a confirm could be held for: a manual order, or an answer with the switch off,
    // must not leave an earlier hold to vote a second time (TB clears the anchor in its ReadyCheck too).
    SetConfirmAnchor(context, time_t(0));
    return outcome.answered || outcome.reported;
}

bool ReadyReplyAction::isUseful()
{
    if (!sPlayerbotAIConfig.forceRebuffOnReadyCheck || bot->IsInCombat())
        return false;

    Value<time_t>* anchorValue = context->GetValue<time_t>("manual time", ai::ReadyRebuffAnchorKey());
    if (!anchorValue)
        return false;
    time_t const anchor = anchorValue->Get();
    if (anchor == time_t(0))
        return false;

    // A buff cast landed this cycle, one is mid-cast, or a buff trigger fired this tick: the top-off is still working.
    // Past the hard cap the reply goes out regardless, so a chained cast sequence cannot wedge the check.
    Value<bool>* pending = context->GetValue<bool>("manual bool", "force rebuff buff pending");
    Value<bool>* proposed = context->GetValue<bool>("manual bool", "force rebuff buff proposed");
    bool const buffWorking = pending && pending->Get();
    bool const buffProposed = proposed && proposed->Get();
    bool const isCasting = bot->GetCurrentSpell(CURRENT_GENERIC_SPELL) != nullptr ||
        bot->GetCurrentSpell(CURRENT_CHANNELED_SPELL) != nullptr;
    if ((buffWorking || buffProposed || isCasting) && !ai::ReadyRebuffPastCap(anchor, time(0)))
        return false;
    return ai::ReadyRebuffDue(anchor, time(0), isCasting);
}

bool ReadyReplyAction::Execute(Event& /*event*/)
{
    if (!bot || !bot->IsInWorld())
        return false;

    Facts facts = ReadFacts(context, bot);
    TortoiseBots::readycheck::Reply(bot, facts, ReadLimits());

    // The confirm is spent (or its check ended): the trigger goes quiet until the next incoming check holds one.
    SetConfirmAnchor(context, time_t(0));
    return true;
}
