// The run's binding rule for a member it bound, and the start's rule for a bot another live run still holds, with no game type (pure functions:
// forever/tools/test_run_binding.cpp). TbRun.cpp's SyncBinding asks the first once a second, so the run's commander holds through a pause and a
// regroup; StartRun asks the second before it changes anything.
#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace TortoiseBots
{
namespace run
{
enum class BindingSync
{
    Keep,       // nothing to do: the binding is the run's, or the member is not the run's to bind
    Reassert    // the run bound this member and the binding table no longer agrees with the run's lead: put the host master and the entry back
};

// What the table holds for the member (h3::StoredCommander), read as the run's rule needs it. The table is read WITHOUT h3::CommanderGuid's "the host
// master still names it" check: an entry that lapsed because the host master moved is exactly the state the rule has to see.
enum class BindingEntry
{
    Missing,    // no entry: the engine adopted the run's lead as the host master and wrote no commander entry (the live pause symptom)
    Lead,       // the run's own entry (BindMember writes it at start and for a joiner)
    Other       // `.tb master` named another commander: somebody's newer decision, not the run's to undo
};

// The run bound a member to its lead (the run's commander, decision D1). One sync is enough: a Reassert is repaired by the two writes RepairBinding
// makes (the host master back to the lead and the entry with it), and the next sync sees BindingEntry::Lead with the lead as master, which is Keep.
//  * entry Lead, master not the lead: the engine's own master logic moved the host master under the run's entry (it adopts the group's leader, drops
//    a master outside the party): the run puts both back. A master somebody set is not this case, `.tb master` writes the entry too.
//  * entry Missing, master the lead: the engine took the lead as master without a commander entry (commanded-group behaviour stays off and the party
//    reads `commander=mixed` until the entry is back): the entry is written.
//  * entry Other: somebody else's commander stays, whatever the host master is doing (`.tb master`, a release that restored an older one).
//  * a member whose master is away waits out its grace (BotMgr's detach): a bind would clear that wait, so it is left alone until it is back.
//  * a member the run did not bind is never bound here (start binds, and a new joiner is bound only when it is commanded already).
inline BindingSync SyncBindingAction(bool boundByRun, bool masterAway, bool masterIsLead, BindingEntry entry)
{
    if (!boundByRun || masterAway)
        return BindingSync::Keep;
    switch (entry)
    {
        case BindingEntry::Other:
            return BindingSync::Keep;
        case BindingEntry::Lead:
            return masterIsLead ? BindingSync::Keep : BindingSync::Reassert;
        case BindingEntry::Missing:
            return masterIsLead ? BindingSync::Reassert : BindingSync::Keep;
    }
    return BindingSync::Keep;
}

// Whether SyncBinding may take a bot that joined the party mid-run into the run's binding: only a commanded bot no other live run holds
// (a member the run already bound is the sync's own case, handled before this). A held bot keeps that run's orders and the role it set,
// and binding it here would let two runs order it and put different roles back over each other (a bot transferred into the party is not a
// roster the run may take).
inline bool BindJoiner(bool commanded, bool heldByLiveRun)
{
    return commanded && !heldByLiveRun;
}

// The two writes a Reassert makes, in the order that keeps a refused host bind from touching the commander table: `bind` is the host bind
// (BotManager::BindBotMaster: the host master and the engine's pointer) and `setCommander` the entry (h3::SetCommander). False = the bind was refused:
// nothing was written and the next sync asks again. True = both writes happened, so the next sync is Keep.
template <class Bind, class SetCommander>
inline bool RepairBinding(Bind bind, SetCommander setCommander)
{
    if (!bind())
        return false;
    setCommander();
    return true;
}

// ---- who may lead a bot-led run's party ----
// The lead bot's commander as the run's party-leader rule reads it, from the binding table alone.
struct RunPartyCommander
{
    bool set = false;               // the lead bot has a commander
    bool bot = false;               // that commander is itself a bot
    bool inPartyLead = false;       // the commander's binding is an in-party one and names this lead bot as its lead
};

// Whether the commander may lead the party in the lead bot's place. Nothing here asks whether the player is in the world: a loading screen
// (a spirit release, a hearthstone, an instance exit) leaves him the party's leader and his binding standing, so it must not end the run.
inline bool PlayerMayLeadRunParty(RunPartyCommander const& commander)
{
    return commander.set && !commander.bot && commander.inPartyLead;
}

// The party of a bot-led run has the leader it needs: the lead bot, or the player PlayerMayLeadRunParty allows.
inline bool LeadsRunPartyRule(bool grouped, bool leadBotLeads, bool commanderLeads, RunPartyCommander const& commander)
{
    return grouped && (leadBotLeads || (commanderLeads && PlayerMayLeadRunParty(commander)));
}

// ---- one live run per party ----
// What one live run holds: its leader, every bot it bound, and every bot whose temporary role its end still has to put back. A start takes no bot
// another live run holds: two runs over one bot would give it two sets of orders, and the run that changed its role could put it back under the other
// one (the second run records the forced role as the one to restore, and no end then brings the bot's own role back).
struct LiveRunHold
{
    std::uint64_t leader = 0;               // the run's leader, keyed as the host keys a guid (GuidKeyCompat)
    std::vector<std::uint64_t> bots;        // the bots it bound and the bots whose change is still to be restored
};

// The first run of `live` that holds a bot of `party` (the new run's leader included), `live.size()` when none does: the caller reads the refusal's
// name from the same index. The first conflict decides, so the refusal names one run whatever the table's order.
inline std::size_t PartyConflict(std::vector<LiveRunHold> const& live, std::vector<std::uint64_t> const& party)
{
    for (std::size_t i = 0; i < live.size(); ++i)
    {
        if (std::find(party.begin(), party.end(), live[i].leader) != party.end())
            return i;
        for (std::uint64_t bot : live[i].bots)
            if (std::find(party.begin(), party.end(), bot) != party.end())
                return i;
    }
    return live.size();
}
}
}
