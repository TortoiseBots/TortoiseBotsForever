#pragma once

#include <cstdint>
#include <ctime>
#include <string>
#include <unordered_map>
#include "ObjectGuid.h"
#include "SummonConditionPolicy.h"
#include "SummonRestorePolicy.h"

class Player;
class Unit;

namespace TortoiseBots {

// The one summon service: where a bot lands beside its master, the donor condition dials, the pet hand-over, and the
// follow restore on arrival. `.bot summon`, the accept-on-group-invite hook, the engine's own catch-up summons and the
// meeting-stone route all ask this class, so the rules exist once.
//
// This module owns only the behaviour state: BotMgr remains the sole owner of bot records, lifecycle and the durable
// master binding.
//
// A successful request means the teleport was started. The arrival (follow restore or hold) is asynchronous; it fails
// closed when the bot, target or requester changes state before the arrival finishes.
class PlayerConvenience
{
public:
    static PlayerConvenience& Instance();

    // Why a request was refused, in the player commands' own words: `code` is a refusal code (`.bot summon`'s list) and
    // `text` the sentence the shared teleport or a gate used. Both are empty when the summon started.
    struct SummonOutcome
    {
        bool started = false;
        std::string code;
        std::string text;
        explicit operator bool() const { return started; }
    };

    // requester is the bot's master (the durable master binding must match) unless requireMaster is false; `.bot summon`
    // keeps its own ownership rule and passes false.
    // anchor, when given, is where the bot is summoned to instead of the master: the remote commander (issue #884)
    // summons a bot to the lead bot of its group while the commander itself is elsewhere. The anchor then also carries
    // the map/alive/teleport checks the master carries otherwise; the master check and the follow restore on arrival
    // stay the master's.
    SummonOutcome RequestSummon(Player* requester, Player* bot, Player* anchor = nullptr, bool requireMaster = true);
    // The conditional entry (the donor summon-on-group-accept): the six dials gate the summon and may raise and repair
    // the bot before and after it. `joinDestParty` (`.bot summon` only, #842): into an instance the bot joins the requester's party at
    // the teleport, after every check (h4::TeleportBotNextTo, host/TbSummonPartyPure.h).
    SummonOutcome RequestGroupSummon(Player* requester, Player* bot, SummonConditions const& conditions,
        bool requireMaster = true, bool joinDestParty = false);
    bool IsBusy(ObjectGuid botGuid) const;
    // How many of this bot's summons failed before or during the teleport (a refusal, or a change of state while the
    // teleport was in the air) since the server started. A dungeon run reads a rise of this count as a failed summon
    // (DungeonRun::UpdateSummonOutcomes).
    uint32 SummonCancels(ObjectGuid botGuid) const;
    // An explicit stationary order (`stay`, `guard`, `hold`, `comestay`) for this bot: if a summon is pending, the follow
    // restore on arrival is cancelled (latest explicit order wins). Returns true when a pending summon was affected.
    bool NoteHoldOrder(ObjectGuid botGuid);
    // An explicit `come` order: the latest order again means "come, then follow", so it clears a hold noted earlier
    // while the summon was pending.
    bool NoteComeOrder(ObjectGuid botGuid);
    // BotMgr::Update, world thread: the arrivals of the summons started since the last pass.
    void Update(uint32 diff);

private:
    PlayerConvenience() = default;

    struct SummonState
    {
        ObjectGuid botGuid;
        // The follow restored on arrival: the bot's own master (the requester for the engine paths), or the requester when the bot
        // had none. Empty when neither is known.
        ObjectGuid masterGuid;
        // The summon point the bot lands beside: the master, the anchor, or the caller of `.bot summon`.
        ObjectGuid originGuid;
        float destX = 0.0f;
        float destY = 0.0f;
        float destZ = 0.0f;
        uint32 destMap = 0;
        uint32 elapsedMs = 0;
        SummonRestorePolicy restore;
        // The arrival needs the bot's binding to still name `masterGuid` (the engine paths). `.bot summon` keeps its own ownership
        // rule and works without a binding, so its arrival does not care whose master the bot is.
        bool requireMaster = true;
    };

    void UpdateSummons(uint32 diff);
    SummonOutcome Request(Player* requester, Player* bot, Player* anchor, bool requireMaster, bool allowCombat,
        bool allowDeadDestination, bool joinDestParty = false);
    static SummonOutcome Refuse(SummonOutcome& outcome, char const* code, char const* text);

    std::unordered_map<uint64, SummonState> m_summons;
    // Last successful conditional summon per bot (character counter -> time). Bounds uninvite/invite macro abuse;
    // entries are tiny and only created for bots that actually group-summoned.
    std::unordered_map<uint64, time_t> m_groupSummonAt;
    // Summons dropped before arrival, per bot (character counter -> count): see SummonCancels.
    std::unordered_map<uint64, uint32> m_summonCancels;
};

} // namespace TortoiseBots
