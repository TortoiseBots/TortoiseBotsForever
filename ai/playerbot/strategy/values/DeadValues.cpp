
#include "playerbot/playerbot.h"
#include "DeadValues.h"
#include "playerbot/GuildOrderSources.h"
#include "playerbot/TravelMgr.h"
#include "playerbot/LowbieGraveyardPolicy.h"
#include "playerbot/policy/death/SafeRevivePolicy.h"
#include "DB2Stores.h"

using namespace ai;

GuidPosition GraveyardValue::Calculate()
{
    WorldPosition refPosition = bot, botPos(bot);

    if (getQualifier() == "master")
    {
        if (ai->GetGroupMaster() && ai->IsSafe(ai->GetGroupMaster()) && ai->GetGroupMaster()->GetMapId() == bot->GetMapId())
        {
            refPosition = ai->GetGroupMaster();
        }
    }
    else if (getQualifier() == "travel")
    {
        auto travelTarget = AI_VALUE(TravelTarget*, "travel target");

        // A target with no destination is not travelling anywhere: it carries the
        // shared null position, map 0 at (0,0,0), which the terrain resolves to
        // Alterac Mountains. Every spirit-healer revive of a bot whose target had
        // been dropped therefore resolved to the two graveyards linked to Alterac
        // - Tarren Mill and Southshore - 8,000+ yd away in a level-22 zone, which
        // is how level-5 ghosts released in Elwynn and Tirisfal woke up in
        // Hillsbrad. Dropped (unreachable) targets are the common state: the pool
        // drops ~13 per bot per 47 min. No destination, no travel graveyard.
        if (!travelTarget || !travelTarget->GetDestination() ||
            typeid(*travelTarget->GetDestination()) == typeid(NullTravelDestination))
        {
            return GuidPosition();
        }

        if (travelTarget->getPosition() && travelTarget->getPosition()->GetMapId() == bot->GetMapId())
        {
            refPosition = *travelTarget->getPosition();
        }
    }
    else if (getQualifier() == "another closest appropriate")
    {
        //just get ANOTHER nearest appropriate for level (neutral or same team zone)
        if (auto anotherAppropriate = GetAnotherAppropriateClosestGraveyard())
        {
            return GuidPosition(ObjectGuid(), WorldPosition(anotherAppropriate));
        }
    }

    WorldSafeLocsEntry const* ClosestGrave = ClosestGraveyardSafe(bot,
        refPosition.getMapId(), refPosition.getX(), refPosition.getY(), refPosition.getZ(),
        bot->GetTeam()
    );

    if (!ClosestGrave)
    {
        sLog.outDetail(
            "ERROR: Unable to find closest graveyard in GraveyardValue, will return GuidPosition() which is 0,0,0 - bot #%llu %s:%d <%s>",
            (unsigned long long)bot->GetGUID().GetCounter(),
            bot->GetTeam() == ALLIANCE ? "A" : "H",
            bot->GetLevel(),
            bot->GetName().c_str()
        );
        return GuidPosition();
    }

    return GuidPosition(ObjectGuid(), WorldPosition(ClosestGrave));
}

WorldSafeLocsEntry const* GraveyardValue::GetAnotherAppropriateClosestGraveyard() const
{
    // The Penqle core exposes closest-graveyard lookup but not an iterable
    // graveyard registry. The old donor loop also never populated its fallback
    // entry, so fail closed rather than walking private core state.
    return nullptr;
}

GuidPosition BestGraveyardValue::Calculate()
{
    Corpse* corpse = bot->GetCorpse();
    if (!corpse)
    {
        sLog.outDetail(
            "ERROR: Unable to find closest graveyard in BestGraveyardValue, will return GuidPosition() which is 0,0,0 - bot #%llu %s:%d <%s>",
            (unsigned long long)bot->GetGUID().GetCounter(),
            bot->GetTeam() == ALLIANCE ? "A" : "H",
            bot->GetLevel(),
            bot->GetName().c_str()
        );
        return GuidPosition();
    }

    uint32 deathCount = AI_VALUE(uint32, "death count");

    //attempt to revive at other same map graveyards which are not enemy territory
    if (!ai->HasActivePlayerMaster() && deathCount >= DEATH_COUNT_BEFORE_TRYING_ANOTHER_GRAVEYARD)
    {
        GuidPosition anotherGraveyard = AI_VALUE2(GuidPosition, "graveyard", "another closest appropriate");
        if (anotherGraveyard)
        {
            return anotherGraveyard;
        }
        sLog.outDetail(
            "ERROR: Unable to find another closest appropriate graveyard in BestGraveyardValue, resorting to self graveyard - bot #%llu %s:%d <%s>",
            (unsigned long long)bot->GetGUID().GetCounter(),
            bot->GetTeam() == ALLIANCE ? "A" : "H",
            bot->GetLevel(),
            bot->GetName().c_str()
        );
    }

    //Revive near master.
    if ((ai->HasStrategy("follow", BotState::BOT_STATE_NON_COMBAT) ||
        ai->HasStrategy("wander", BotState::BOT_STATE_NON_COMBAT)) &&
        ai->GetGroupMaster() && ai->GetGroupMaster() != bot)
    {
        GuidPosition masterGraveyard = AI_VALUE2(GuidPosition, "graveyard", "master");
        if (masterGraveyard)
        {
            return masterGraveyard;
        }
        sLog.outDetail(
            "ERROR: Unable to find master graveyard in BestGraveyardValue, resorting to self graveyard - bot #%llu %s:%d <%s>",
            (unsigned long long)bot->GetGUID().GetCounter(),
            bot->GetTeam() == ALLIANCE ? "A" : "H",
            bot->GetLevel(),
            bot->GetName().c_str()
        );
    }

    //Revive near travel target if it's far away from last death.
    if (AI_VALUE2(GuidPosition, "graveyard", "travel") && AI_VALUE2(GuidPosition, "graveyard", "travel").fDist(corpse) > sPlayerbotAIConfig.reactDistance)
    {
        GuidPosition travelGraveyard = AI_VALUE2(GuidPosition, "graveyard", "travel");
        if (travelGraveyard)
        {
            return travelGraveyard;
        }
        sLog.outDetail(
            "ERROR: Unable to find travel graveyard in BestGraveyardValue, resorting to self graveyard - bot #%llu %s:%d <%s>",
            (unsigned long long)bot->GetGUID().GetCounter(),
            bot->GetTeam() == ALLIANCE ? "A" : "H",
            bot->GetLevel(),
            bot->GetName().c_str()
        );
    }

    return AI_VALUE2(GuidPosition, "graveyard", "self");
}

bool ShouldSpiritHealerValue::Calculate()
{
    uint32 deathCount = AI_VALUE(uint32, "death count");
    uint8 durability = AI_VALUE(uint8, "durability");

    // A grouped ghost still corpse-runs: with an active player master the wait-for-
    // master gate in find corpse holds the ghost briefly for a res, then (90 s timeout)
    // runs to the body. Sending it to the spirit healer instead strands it: the res
    // sickness + durability loss buy nothing, and the grouped report (ghost idle at
    // the GY with its leader standing nearby) is exactly this branch firing.
    if (ai->HasActivePlayerMaster())
        return false;

    // A bot under a live guild order runs to its body. The spirit healer's
    // resurrection sickness is what kept the order out of the field for ten
    // minutes at half strength, and a bot that died while sick (it fought in
    // the camp that killed it) came back to the healer at another sickness:
    // the corpse is the shorter road back to the work. A corpse that cannot
    // be reached, or lies in the pack that killed the bot, still takes the
    // healer through the safe-revive wait below; the long dead-time gates
    // still bound a run that never arrives.
    bool const orderBot = ai::GuildOrderKeepsBotActive(bot);

    //Nothing to lose
    if (!orderBot && (ai->HasAura(SPELL_ID_PASSIVE_RESURRECTION_SICKNESS, bot) || durability < 10))
        return true;

    //Died again after every corpse revive: three failed corpse runs in a row
    //(the count only clears on a kill) send the next revive to the spirit
    //healer. Until then the bot runs to its body like a player would; reviving
    //at the healer on every death piled the pool up at graveyard gates.
    //A sub-10 pool bot never goes to the spirit
    //healer just for the count: its valley graveyard sits in the next town,
    //so the revive strands it above its level (LowbieGraveyardPolicy.h).
    //The corpse run stays the default; a stalled run is hopped toward the body by
    //find corpse (GhostStallPolicy.h), and only the long dead-time gates below
    //hand a genuinely stuck ghost to the healer.
    if (!orderBot && deathCount > DEATH_COUNT_BEFORE_REVIVING_AT_SPIRIT_HEALER &&
        !ShouldSkipDeathCountSpiritHeal(bot->GetLevel(), sRandomBotFacade.IsFreeBot(bot) && !ai->HasRealPlayerMaster()))
        return true;

    Corpse* corpse = bot->GetCorpse();
    if (!corpse)
    {
        //if no corpse (?) then definitely should revive at spirit healer
        return true;
    }

    // Never revive at spirit healer when corpse is in an instance (dungeon/raid)
    MapEntry const* corpseMapEntry = sMapStore.LookupEntry(corpse->GetMapId());
    if (corpseMapEntry && corpseMapEntry->IsDungeon())
        return false;

    // The body has stayed among hostile mobs too long: revive at the healer
    // instead of dying again on the corpse.
    if (ai->safeReviveCorpseGhostTime_ == corpse->GetGhostTime() &&
        (ai->safeReviveNoSafePoint_ ||
         TortoiseBots::SafeReviveWaitExpired(ai->safeReviveUnsafeSinceMs_, WorldTimer::getMSTime())))
        return true;

    uint32 deadTime = time(nullptr) - corpse->GetGhostTime();

    //Dead for a long time
    if (deadTime > 10 * MINUTE && deathCount > 1)
        return true;

    //Dead for a long time
    if (deadTime > 20 * MINUTE)
        return true;

    //Stick to corpse.
    return false;
}