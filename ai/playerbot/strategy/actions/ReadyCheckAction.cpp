#include "playerbot/playerbot.h"
#include "ReadyCheckAction.h"
#include "playerbot/PlayerbotAIConfig.h"

#include "ObjectAccessor.h"

#include "host/TbReadyCheck.h"

using namespace ai;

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

    // TB's ReadyCheckAction facts (ReportReadiness): the engine's own health and mana values, the requester's distance,
    // the hunter's pet, and the item families the engine resolves for `item count`. `has mana` is the bot's own power
    // type here, not the current mana the engine value reads, so a mana class at 0 mana fails the check TB's
    // ManaChecker let through.
    TortoiseBots::readycheck::Facts facts;
    facts.inWorld = true;
    facts.alive = bot->IsAlive();
    facts.healthPct = AI_VALUE2(uint8, "health", "self target");
    facts.hasMana = bot->GetPowerType() == POWER_MANA;
    facts.manaPct = facts.hasMana ? AI_VALUE2(uint8, "mana", "self target") : 0;
    facts.requesterKnown = requester && requester->IsInWorld();
    facts.requesterSameMap = facts.requesterKnown && bot->IsInMap(requester);
    facts.requesterYards = facts.requesterKnown ? bot->GetDistance2d(requester) : 0.0f;
    facts.hunter = bot->GetClass() == CLASS_HUNTER;
    Pet* const pet = bot->GetPet();
    facts.hasPet = pet != nullptr;
    facts.petUnhappy = pet && pet->GetHappinessState() == Pet::UNHAPPY;
    facts.food = AI_VALUE2(uint32, "item count", "food");
    facts.water = AI_VALUE2(uint32, "item count", "water");
    facts.healingPotions = AI_VALUE2(uint32, "item count", "healing potion");
    facts.manaPotions = AI_VALUE2(uint32, "item count", "mana potion");

    // The operator's own thresholds (the engine config's AlmostFullHealth, MediumHealth and SightDistance).
    TortoiseBots::readycheck::Limits limits;
    limits.almostFullHealthPct = sPlayerbotAIConfig.almostFullHealth;
    limits.mediumHealthPct = sPlayerbotAIConfig.mediumHealth;
    limits.sightYards = sPlayerbotAIConfig.sightDistance;

    TortoiseBots::readycheck::Outcome const outcome = TortoiseBots::readycheck::Answer(bot, requester, facts, limits, check);
    return outcome.answered || outcome.reported;
}
