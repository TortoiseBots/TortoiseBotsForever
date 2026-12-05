// Standalone test of the `.bot summon` instance party and entry rule (forever/src/host/TbSummonPartyPure.h, #842):
//   g++ -std=c++17 -O1 -Wall -Wextra -I forever/src forever/tools/test_summon_party.cpp -o /tmp/test_summon_party && /tmp/test_summon_party
// Run by forever/tools/test_summon_party_wiring.py (also against mutants of the header).
#include "host/TbSummonPartyPure.h"

#include <cstdio>
#include <string>

namespace h4 = TortoiseBots::h4;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

namespace
{
// The caller leads a party of two in a dungeon copy its party owns; the bot is in no party and stands outside.
h4::SummonPartyFacts InOwnedCopy()
{
    h4::SummonPartyFacts f;
    f.destInstanceable = true;
    f.callerHasGroup = true;
    f.callerLeadsGroup = true;
    f.callerGroupMembers = 2;
    f.instanceOwned = true;
    f.instanceOwnedByCallersGroup = true;
    f.changesMap = true;
    return f;
}

// The caller entered the copy alone; the bot is in no party and stands outside.
h4::SummonPartyFacts SoloInUnownedCopy()
{
    h4::SummonPartyFacts f;
    f.destInstanceable = true;
    f.changesMap = true;
    return f;
}

bool Is(h4::SummonPartyPlan const& plan, char const* code) { return plan.code == code; }
bool Changes(h4::SummonPartyPlan const& plan) { return plan.join || plan.claim || plan.intoRaid; }
} // namespace

int main()
{
    // case: open_world_no_party_change
    // Outside an instance nothing about the party matters: an owned bot in another party is summoned as it is, never moved.
    {
        h4::SummonPartyFacts f;
        f.botHasGroup = true;
        f.accessCode = "level";                 // entry facts are never read outside an instance
        h4::SummonPartyPlan const plan = h4::PlanSummonParty(f);
        CHECK(!plan.Refused());
        CHECK(!Changes(plan));
    }

    // case: gm_bot_enters_any_copy
    {
        h4::SummonPartyFacts f = InOwnedCopy();
        f.botIsGameMaster = true;
        f.botHasGroup = true;                 // even in another party
        f.instanceOwnedByCallersGroup = false;
        f.copyFull = true;
        h4::SummonPartyPlan const plan = h4::PlanSummonParty(f);
        CHECK(!plan.Refused());
        CHECK(!Changes(plan));
    }

    // case: party_bot_in_owned_copy_needs_nothing
    {
        h4::SummonPartyFacts f = InOwnedCopy();
        f.botHasGroup = true;
        f.botInCallersGroup = true;
        f.callerLeadsGroup = false;           // leading is asked only for a join
        f.callerGroupMembers = 5;             // so is the party's size
        h4::SummonPartyPlan const plan = h4::PlanSummonParty(f);
        CHECK(!plan.Refused());
        CHECK(!Changes(plan));
    }

    // case: party_bot_in_unowned_copy_claims_only
    {
        h4::SummonPartyFacts f = InOwnedCopy();
        f.botHasGroup = true;
        f.botInCallersGroup = true;
        f.instanceOwned = false;
        f.instanceOwnedByCallersGroup = false;
        h4::SummonPartyPlan const plan = h4::PlanSummonParty(f);
        CHECK(!plan.Refused());
        CHECK(!plan.join);
        CHECK(plan.claim);
    }

    // case: ungrouped_bot_joins_the_owning_party
    {
        h4::SummonPartyPlan const plan = h4::PlanSummonParty(InOwnedCopy());
        CHECK(!plan.Refused());
        CHECK(plan.join);
        CHECK(!plan.intoRaid);
        CHECK(!plan.claim);
    }

    // case: solo_caller_and_ungrouped_bot_join_and_claim
    // The caller entered the copy alone: a party is made at the join (Group::Create claims the copy for it) and the claim is asked once
    // the teleport started.
    {
        h4::SummonPartyPlan const plan = h4::PlanSummonParty(SoloInUnownedCopy());
        CHECK(!plan.Refused());
        CHECK(plan.join);
        CHECK(plan.claim);
    }

    // case: bot_in_another_party_is_refused_not_pulled_out
    {
        h4::SummonPartyFacts f = InOwnedCopy();
        f.botHasGroup = true;
        f.botInCallersGroup = false;
        h4::SummonPartyPlan const plan = h4::PlanSummonParty(f);
        CHECK(Is(plan, "in-other-group"));
        CHECK(!Changes(plan));
        f.callerHasGroup = false;             // a solo caller too
        f.instanceOwned = false;
        f.instanceOwnedByCallersGroup = false;
        CHECK(Is(h4::PlanSummonParty(f), "in-other-group"));
    }

    // case: copy_owned_by_another_party_is_refused
    {
        h4::SummonPartyFacts f = InOwnedCopy();
        f.instanceOwnedByCallersGroup = false;   // the caller's party is not the owner
        h4::SummonPartyPlan plan = h4::PlanSummonParty(f);
        CHECK(Is(plan, "not-in-group"));
        CHECK(!Changes(plan));
        f.callerHasGroup = false;                // a caller who left the owning party inside the copy
        plan = h4::PlanSummonParty(f);
        CHECK(Is(plan, "not-in-group"));
        CHECK(!Changes(plan));
    }

    // case: join_refusals_are_decided_before_the_join (review point: BotMgr::JoinParty's refusals no longer come after a raise)
    {
        h4::SummonPartyFacts f = InOwnedCopy();
        f.invitePending = true;
        CHECK(Is(h4::PlanSummonParty(f), "not-in-group"));
        f = InOwnedCopy();
        f.callerLeadsGroup = false;
        CHECK(Is(h4::PlanSummonParty(f), "not-in-group"));
        f = SoloInUnownedCopy();
        f.callerLeadsGroup = false;             // a caller with no party leads the one the join makes
        CHECK(!h4::PlanSummonParty(f).Refused());
        f = InOwnedCopy();
        f.callerGroupIsRaid = true;
        f.callerGroupMembers = 10;
        CHECK(Is(h4::PlanSummonParty(f), "not-in-group"));
    }

    // case: summon_never_converts_a_party_to_a_raid (review point 9)
    {
        h4::SummonPartyFacts f = InOwnedCopy();
        f.raidsEnabled = true;                  // even where the module may make raids
        f.callerGroupMembers = 5;
        h4::SummonPartyPlan plan = h4::PlanSummonParty(f);
        CHECK(Is(plan, "party-full"));
        CHECK(!Changes(plan));
        f.callerGroupMembers = 4;
        plan = h4::PlanSummonParty(f);
        CHECK(plan.join && !plan.intoRaid);
        // A caller who already leads a raid: the bot is added to it, never past 40.
        f.callerGroupIsRaid = true;
        f.callerGroupMembers = 12;
        plan = h4::PlanSummonParty(f);
        CHECK(plan.join && plan.intoRaid);
        f.callerGroupMembers = 40;
        CHECK(Is(h4::PlanSummonParty(f), "party-full"));
    }

    // case: entry_refusals_on_the_would_be_state (review points 4-6: no party change unless the summon goes ahead)
    {
        h4::SummonPartyFacts f = SoloInUnownedCopy();
        f.accessCode = "level";
        f.accessText = "level too low for this instance (needs 10)";
        h4::SummonPartyPlan plan = h4::PlanSummonParty(f);
        CHECK(Is(plan, "level"));
        CHECK(plan.text == f.accessText);
        CHECK(!Changes(plan));                  // refused before the join: the caller's homebind, the hire and the alt are untouched

        f = SoloInUnownedCopy();
        f.copyFull = true;
        CHECK(Is(h4::PlanSummonParty(f), "full"));
        f = SoloInUnownedCopy();
        f.lockCode = "locked";
        CHECK(Is(h4::PlanSummonParty(f), "locked"));
        f = SoloInUnownedCopy();
        f.accessCode = "difficulty";
        CHECK(Is(h4::PlanSummonParty(f), "difficulty"));
        CHECK(!h4::PlanSummonParty(f).text.empty());

        // A current-expansion raid map: only a raid group enters. The join never makes one, so a solo caller or a party is refused;
        // a caller who leads a raid is not.
        f = SoloInUnownedCopy();
        f.mapNeedsRaidGroup = true;
        CHECK(Is(h4::PlanSummonParty(f), "other"));
        f = InOwnedCopy();
        f.mapNeedsRaidGroup = true;
        f.raidsEnabled = true;
        f.callerGroupIsRaid = true;
        f.callerGroupMembers = 10;
        CHECK(!h4::PlanSummonParty(f).Refused());

        // A bot already in the copy's map (same instance): no entry rule is asked.
        f = InOwnedCopy();
        f.changesMap = false;
        f.copyFull = true;
        f.accessCode = "level";
        CHECK(!h4::PlanSummonParty(f).Refused());
    }

    // case: free_bot_cap_counts_only_a_bot_that_stays_free (review point 6)
    {
        // A free bot (an alt playing on its own) the summon joins and binds: it enters as the caller's bound member, not under the cap.
        h4::SummonPartyFacts f = SoloInUnownedCopy();
        f.botFree = true;
        f.freeCapReached = true;
        h4::SummonPartyPlan plan = h4::PlanSummonParty(f);
        CHECK(!plan.Refused());
        CHECK(plan.join);
        // A free bot already in the caller's party (no join, so no binding): it is still a free bot, and the cap holds.
        f = InOwnedCopy();
        f.botHasGroup = true;
        f.botInCallersGroup = true;
        f.botFree = true;
        f.freeCapReached = true;
        plan = h4::PlanSummonParty(f);
        CHECK(Is(plan, "map-cap"));
        CHECK(!plan.text.empty());
        f.freeCapReached = false;
        CHECK(!h4::PlanSummonParty(f).Refused());
    }

    // case: every_consistent_fact_set (the class: a refusal never changes anything; a bot in a party is never moved; a plan that goes
    // ahead leaves the bot in the party that owns or claims the copy, with no entry refusal left for the core to find)
    {
        int combos = 0;
        for (unsigned bits = 0; bits < (1u << 18); ++bits)
        {
            h4::SummonPartyFacts f;
            f.destInstanceable = bits & 1;
            f.botIsGameMaster = bits & 2;
            f.callerHasGroup = bits & 4;
            f.botHasGroup = bits & 8;
            f.botInCallersGroup = bits & 16;
            f.instanceOwned = bits & 32;
            f.instanceOwnedByCallersGroup = bits & 64;
            f.callerLeadsGroup = bits & 128;
            f.callerGroupIsRaid = bits & 256;
            f.callerGroupMembers = (bits & 512) ? (f.callerGroupIsRaid ? 40 : 5) : (f.callerHasGroup ? 2 : 0);
            f.raidsEnabled = bits & 1024;
            f.invitePending = bits & 2048;
            f.changesMap = bits & 4096;
            if (bits & 8192)
                f.accessCode = "level";
            f.mapNeedsRaidGroup = bits & 16384;
            f.copyFull = bits & 32768;
            f.botFree = bits & 65536;
            f.freeCapReached = bits & 131072;
            if (f.botInCallersGroup && !(f.callerHasGroup && f.botHasGroup))
                continue;
            if (f.instanceOwnedByCallersGroup && !(f.instanceOwned && f.callerHasGroup))
                continue;
            if (!f.callerHasGroup && (f.callerGroupIsRaid || f.callerLeadsGroup || (bits & 512)))
                continue;
            ++combos;
            h4::SummonPartyPlan const plan = h4::PlanSummonParty(f);
            if (plan.Refused())
            {
                CHECK(!Changes(plan));
                CHECK(!plan.text.empty());
            }
            if (f.botHasGroup)
                CHECK(!plan.join);                                   // never Ungroup + join: the bot's own party is kept
            if (plan.join)
            {
                CHECK(f.destInstanceable && !f.botIsGameMaster && !f.botHasGroup && !f.invitePending);
                CHECK(!f.callerHasGroup || f.callerLeadsGroup);
                CHECK(plan.intoRaid == (f.callerHasGroup && f.callerGroupIsRaid));   // never converts a party
                if (f.callerHasGroup)
                    CHECK(f.callerGroupMembers < (f.callerGroupIsRaid ? 40u : 5u));
                if (plan.intoRaid)
                    CHECK(f.raidsEnabled);
            }
            if (plan.claim)
                CHECK(f.destInstanceable && !f.instanceOwned);       // never takes a copy from its owner
            if (!f.destInstanceable || f.botIsGameMaster)
                CHECK(!plan.Refused() && !Changes(plan));
            if (f.destInstanceable && !f.botIsGameMaster && !plan.Refused())
            {
                bool const botInParty = f.botInCallersGroup || plan.join;
                bool const partyOwns = f.instanceOwnedByCallersGroup || plan.claim;
                CHECK(botInParty && partyOwns);
                if (f.changesMap)
                {
                    CHECK(f.accessCode.empty() && !f.copyFull);
                    CHECK(!f.mapNeedsRaidGroup || (f.callerHasGroup && f.callerGroupIsRaid));
                    CHECK(!(f.botFree && !plan.join && f.freeCapReached));
                }
            }
        }
        CHECK(combos > 0);
    }

    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
