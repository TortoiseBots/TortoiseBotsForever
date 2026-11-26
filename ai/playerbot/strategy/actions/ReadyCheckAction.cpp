#include "playerbot/playerbot.h"
#include "ReadyCheckAction.h"
#include "playerbot/PlayerbotAIConfig.h"

#include "host/TbReadyCheck.h"

using namespace ai;

bool ReadyCheckAction::Execute(Event& event)
{
    if (!bot || !bot->IsInWorld())
        return false;

    // The initiator of the check (the event's owner) or, for a manual order, the master. An incoming check whose
    // initiator has left the party carries no owner, so its report goes to nobody rather than to the bot's master; a bot
    // asking itself is no requester.
    WorldPacket& packet = event.GetPacket();
    bool const fromCore = !packet.empty() && packet.GetOpcode() == SMSG_READY_CHECK_STARTED;
    Player* requester = event.GetOwner();
    if (!requester && !fromCore)
        requester = GetMaster();
    if (requester == bot)
        requester = nullptr;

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

    // A packet event is the core's own SMSG_READY_CHECK_STARTED, whose first field is the group category the check runs
    // in (PartyPackets.cpp:423-431); a manual order carries no packet and answers the bot's own party.
    int8 partyIndex = -1;
    if (fromCore)
    {
        packet.rpos(0);
        packet >> partyIndex;
    }

    // The operator's own thresholds (the engine config's AlmostFullHealth, MediumHealth and SightDistance).
    TortoiseBots::readycheck::Limits limits;
    limits.almostFullHealthPct = sPlayerbotAIConfig.almostFullHealth;
    limits.mediumHealthPct = sPlayerbotAIConfig.mediumHealth;
    limits.sightYards = sPlayerbotAIConfig.sightDistance;

    TortoiseBots::readycheck::Outcome const outcome = TortoiseBots::readycheck::Answer(bot, requester, facts, limits, partyIndex);
    return outcome.answered || outcome.reported;
}
