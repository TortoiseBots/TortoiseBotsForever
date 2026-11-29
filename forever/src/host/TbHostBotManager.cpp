// Host service R6B-1: the legacy bot manager's ownership questions, answered from the ForeverCore host's own bot table
// (TortoiseBots::BotMgr, forever/src/TbBotMgr.h). Built only with TORTOISEBOTS_SLICE1 (CMakeLists.txt).
//
// The legacy engine asks `TortoiseBots::BotManager` (runtime/BotManager.h) who is a module-owned bot and `RandomBotFacade` whether
// it belongs to the random-bot pool; `AltBotService` (whether a bot plays on its own) answers from host/TbHostAltBots.cpp. On
// ForeverCore every bot the engine runs is a host bot: a BotMgr entry that exists from `BotMgr::Login` on, with a master (or
// none); the pool scheduler's own flag (BotMgr::IsPoolBot) is the pool identity. The functions below keep the legacy names and
// signatures and answer from that table; every answer is listed in forever/docs/SLICE1-R6B-NOTES.md (section 3, choice c).
// Nothing here keeps state of its own except the read-only record view FindBot hands to the legacy callers.

#include "host/TbCoreGlue.h"
#include "TbBotMgr.h"
#include "runtime/PoolBotIdentityPolicy.h"

#include "Map.h"
#include "ObjectAccessor.h"
#include "Pet.h"
#include "Player.h"
#include "StringFormat.h"

#include "host/TbUnitHelpers.h"
#include "playerbot/PlayerbotAI.h"
#include "playerbot/RandomBotFacade.h"
#include "PlayerbotAIStorage.h"
#include "runtime/BotManager.h"
#include "runtime/PlayerbotAIAdapter.h"
#include "runtime/policy/pet/PetSpawnPolicy.h"
#include "slice/SliceLog.h"

#include <cmath>

namespace TortoiseBots
{
// BotEntry's destructor is out of line in runtime/BotManager.cpp (it needs the complete adapter type for its unique_ptr). The
// legacy singleton below holds a table of them, so the destructor has to exist; the table stays empty on this host.
BotEntry::~BotEntry() = default;

// ... and BotEntry owns a PlayerbotAIAdapter through a unique_ptr, so the adapter's destructor has to exist too
// (runtime/PlayerbotAIAdapter.cpp). No adapter is ever built on this host: TbEngineBrain.cpp (host/) does its job.
PlayerbotAIAdapter::~PlayerbotAIAdapter() = default;

// The legacy singleton is never filled: its records stay empty because the host's table is the registry (see above). It exists so
// the legacy call sites (`BotManager::Instance().IsBot(...)`) have an object to call.
BotManager& BotManager::Instance()
{
    static BotManager instance;
    return instance;
}

// A host bot: an entry of BotMgr, in the table from Login on, before its Player is in the world (findings items 1 and 10: this is
// what makes `PlayerbotAI::IsOwnedBot` true before `new PlayerbotAI`).
bool BotManager::IsBot(ObjectGuid guid) const
{
    return BotMgr::Instance().IsBot(guid);
}

// A bot the pool scheduler logged in is a random bot; a hire, an owner's alt, a console login and a free bot that is not the
// pool's are not (runtime/PoolBotIdentityPolicy.h).
bool BotManager::IsRandomBot(ObjectGuid guid) const
{
    BotIdentityFlags flags;
    flags.bot = BotMgr::Instance().IsBot(guid);
    flags.pool = BotMgr::Instance().IsPoolBot(guid);
    return EngineAnswersPoolBot(flags);
}

namespace
{
// FindBot's read-only view of BotMgr's entry. The legacy callers read it and drop it inside the same call (PlayerbotAI.cpp
// IsBotOwnerOrGm, the hire re-adoption in DoNextAction), so one record per character is enough. World thread only, like
// every other answer here (TbEngineBrain.h).
std::map<uint32, BotRecord>& RecordViews()
{
    static std::map<uint32, BotRecord> views;
    return views;
}
}

// There is no durable legacy BotRecord on ForeverCore, but a host bot does have an entry (BotMgr): report its game account,
// its master binding and its pool flag, so an ownership check sees the character it runs and a hire keeps its hirer (the
// record the hire re-adoption compares against). Null = "no record" (a character this host does not run).
BotRecord* BotManager::FindBot(ObjectGuid guid)
{
    if (!BotMgr::Instance().IsBot(guid))
    {
        RecordViews().erase(guid.GetCounter());
        return nullptr;
    }
    BotRecord& record = RecordViews()[guid.GetCounter()];
    record = BotRecord{};
    record.characterGuid = guid;
    record.accountId = BotMgr::Instance().AccountOf(guid);
    record.masterGuid = BotMgr::Instance().MasterOf(guid);
    record.random = BotMgr::Instance().IsPoolBot(guid);
    record.enteredWorld = true;
    record.lifecycle = BotLifecycle::InWorld;
    return &record;
}

bool BotManager::GetOwnedCharacter(ObjectGuid /*characterGuid*/, OwnedCharacter& /*result*/)
{
    return false;     // no durable ownership table on this host
}

// A host bot the engine runs: a BotMgr entry (from Login on) with an AI registered by TbEngineBrain. The trace
// reads it to decide whether a party member is a bot worth recording; the legacy adapter's own check needs the
// legacy record, which this host does not keep.
bool BotManager::IsControllableBot(Player* player) const
{
    return player && BotMgr::Instance().IsBot(player->GetGUID()) &&
        PlayerbotAIStorage::Instance().GetAI(player) != nullptr;
}

std::vector<Player*> BotManager::GetBotsForMaster(ObjectGuid masterGuid) const
{
    return BotMgr::Instance().BotsOfMaster(masterGuid);
}

// The master binding of a host bot is BotMgr's master guid plus the engine's own master pointer (what the Turtle manager's
// BindBotMaster does to the BotRecord and to the live PlayerbotAI).
bool BotManager::BindBotMaster(ObjectGuid botGuid, ObjectGuid masterGuid)
{
    if (!BotMgr::Instance().SetMaster(botGuid, masterGuid))
        return false;
    Player* bot = BotMgr::Instance().FindBot(botGuid);
    Player* master = ObjectAccessor::FindPlayer(masterGuid);
    // Review fix 7: a master that is not online (a run gives a bot back to a master who logged out meanwhile) still replaces the engine's pointer, with null as
    // ClearBotMaster does: leaving it alone kept the bot pointed at the player it was just released from.
    if (bot)
        if (PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot))
            ai->SetMaster(master);
    return true;
}

bool BotManager::ClearBotMaster(ObjectGuid botGuid)
{
    if (!BotMgr::Instance().SetMaster(botGuid, ObjectGuid::Empty))
        return false;
    if (Player* bot = BotMgr::Instance().FindBot(botGuid))
        if (PlayerbotAI* ai = PlayerbotAIStorage::Instance().GetAI(bot))
            ai->SetMaster(nullptr);
    return true;
}

// The legacy call (PlayerbotAI.cpp, idle logout while the master rests) asks for a save and a removal: the host logs the bot out
// (its session saves the character the way a client logout does).
bool BotManager::RemoveBot(ObjectGuid guid, bool /*save*/)
{
    return BotMgr::Instance().Logout(guid, "engine asked for a logout");
}

void BotManager::CheckNewPetSpawn(Player* bot, PlayerbotAI* ai)
{
    if (!bot || !ai || !bot->IsInWorld() || bot->IsBeingTeleported() || bot->GetTransport())
        return;
    ObjectGuid const petGuid = bot->GetPetGUID();
    uint64 const petKey = GuidKeyCompat(petGuid);
    if (!IsUncheckedPet(petKey, ai->lastSpawnCheckedPetGuid))
        return;
    // Map lookup, not Player::GetPet: that one clears the owner's pet guid
    // when the pet is not on the map yet.
    Map* map = bot->GetMap();
    Pet* pet = map ? map->GetPet(petGuid) : nullptr;
    if (!pet || !pet->IsInWorld() || pet->GetMap() != map)
        return; // not placed yet: checked on a later turn
    ai->lastSpawnCheckedPetGuid = petKey;

    PetSpawnCheckInputs inputs;
    inputs.dx = pet->GetPositionX() - bot->GetPositionX();
    inputs.dy = pet->GetPositionY() - bot->GetPositionY();
    inputs.dz = pet->GetPositionZ() - bot->GetPositionZ();
    inputs.ownerSeesPet = bot->IsWithinLOSInMap(pet);
    if (!ShouldPullNewPetToOwner(inputs))
        return;

    float const distance = std::sqrt(inputs.dx * inputs.dx + inputs.dy * inputs.dy + inputs.dz * inputs.dz);
    ai::slice::LogInfo(Trinity::StringFormat(
        "pet of {} appeared {:.1f} yd off (dz {:.1f}, los {}); moved to its owner",
        bot->GetName(), distance, inputs.dz, inputs.ownerSeesPet ? 1 : 0));
    pet->NearTeleportTo(bot->GetPositionX(), bot->GetPositionY(), bot->GetPositionZ(), bot->GetOrientation());
}
}

// RandomBotFacade (ai/playerbot/RandomBotFacade.h): the pool questions. The pool identity on this host is the scheduler's
// flag (BotMgr::IsPoolBot); a hire, an owned alt and a console login answer no.
bool RandomBotFacade::IsRandomBot(Player* bot)
{
    return bot && IsRandomBot(bot->GetGUID().GetCounter());
}

bool RandomBotFacade::IsRandomBot(uint32 guid)
{
    return TortoiseBots::BotMgr::Instance().IsPoolBot(ObjectGuid::Create<HighGuid::Player>(guid));
}

bool RandomBotFacade::IsFreeBot(Player* bot)
{
    return bot && IsFreeBot(bot->GetGUID().GetCounter());
}

bool RandomBotFacade::IsFreeBot(uint32 guid)
{
    return TortoiseBots::BotMgr::Instance().IsFreeBot(ObjectGuid::Create<HighGuid::Player>(guid));
}

// RandomBotFacade::GetValue reads a per-bot value row of the random-bot tables (for example "always online"): there are none.
uint32 RandomBotFacade::GetValue(uint32 /*guid*/, std::string /*type*/)
{
    return 0;
}

uint32 RandomBotFacade::GetValue(Player* /*bot*/, std::string /*type*/)
{
    return 0;
}
