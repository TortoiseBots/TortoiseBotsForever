// Standalone test of the `.bot goto` decision rule (forever/src/host/player/TbPlayerGotoPure.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I forever/src forever/tools/test_player_goto.cpp -o /tmp/test_player_goto && /tmp/test_player_goto
#include "host/player/TbPlayerGotoPure.h"

#include <cstdio>
#include <string>
#include <string_view>

namespace p = TortoiseBots::player;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

namespace
{
// The caller's own bot, on a server that offers `.bot goto`, with the caller free to travel.
p::GotoFacts Yours()
{
    p::GotoFacts facts;
    facts.ownership = p::Verdict::Allowed;
    facts.enabled = true;
    return facts;
}

// A started trip to `mapId`/`instanceId`.
p::GotoTrip Trip(std::uint32_t mapId, std::uint32_t instanceId)
{
    p::GotoTrip trip;
    trip.pending = true;
    trip.mapId = mapId;
    trip.instanceId = instanceId;
    return trip;
}
}

int main()
{
    // The caller's own bot on an enabled server: the only allowed case.
    // case: own_bot_allowed
    {
        CHECK(p::DecideGoto(Yours()) == p::GotoRefusal::None);
        CHECK(std::string_view(p::CodeOf(p::GotoRefusal::None)).empty());
        // The verb is an owner verb (TierOf's default, fail closed).
        CHECK(p::TierOf("goto") == p::Tier::Owner);
    }

    // A GameMaster's ownership verdict is Allowed even on a stranger's bot (Decide), which the goto rule then accepts.
    // case: gm_owner_verdict_allows
    {
        p::Caller const gm{true, 43, 300};
        p::BotFacts other;
        other.isBot = true;
        other.account = 99;
        p::GotoFacts facts = Yours();
        facts.ownership = p::Decide(gm, other, p::Tier::Owner);
        CHECK(facts.ownership == p::Verdict::Allowed);
        CHECK(p::DecideGoto(facts) == p::GotoRefusal::None);
    }

    // A stranger's bot is refused before the server's switch is considered.
    // case: stranger_refused_not_yours
    {
        p::GotoFacts facts = Yours();
        facts.ownership = p::Verdict::NotYours;
        facts.enabled = false;
        CHECK(p::DecideGoto(facts) == p::GotoRefusal::NotYours);
        CHECK(std::string_view(p::CodeOf(p::GotoRefusal::NotYours)) == "not-yours");
        CHECK(p::TextOf(p::GotoRefusal::NotYours, facts) == "you can only go to your own bots");
    }

    // A character that is not a module bot is refused with its own code.
    // case: not_a_bot_refused
    {
        p::GotoFacts facts = Yours();
        facts.ownership = p::Verdict::NotABot;
        CHECK(p::DecideGoto(facts) == p::GotoRefusal::NotABot);
        CHECK(std::string_view(p::CodeOf(p::GotoRefusal::NotABot)) == "not-a-bot");
    }

    // A bot in a running dungeon run refuses every caller, GMs included (Decide's InRun).
    // case: in_run_refused
    {
        p::GotoFacts facts = Yours();
        facts.ownership = p::Verdict::InRun;
        CHECK(p::DecideGoto(facts) == p::GotoRefusal::InRun);
        CHECK(std::string_view(p::CodeOf(p::GotoRefusal::InRun)) == "in-run");
    }

    // The switch is off by default: the caller's own bot is still refused, with the key named.
    // case: disabled_refuses_own_bot
    {
        p::GotoFacts facts = Yours();
        facts.enabled = false;
        CHECK(p::DecideGoto(facts) == p::GotoRefusal::Disabled);
        CHECK(std::string_view(p::CodeOf(p::GotoRefusal::Disabled)) == "disabled");
        CHECK(p::TextOf(p::GotoRefusal::Disabled, facts).find("AiPlayerbot.PlayerGotoOwnBot") != std::string::npos);
    }

    // The caller's own state, in the order the player is told: combat, dead, taxi, already teleporting.
    // case: refusal_order_combat_dead_flight
    {
        p::GotoFacts facts = Yours();
        facts.inCombat = true;
        facts.dead = true;
        facts.inFlight = true;
        facts.teleporting = true;
        facts.playerInBattleground = true;
        CHECK(p::DecideGoto(facts) == p::GotoRefusal::InCombat);

        facts.inCombat = false;
        CHECK(p::DecideGoto(facts) == p::GotoRefusal::Dead);

        facts.dead = false;
        CHECK(p::DecideGoto(facts) == p::GotoRefusal::InFlight);

        facts.inFlight = false;
        CHECK(p::DecideGoto(facts) == p::GotoRefusal::Teleporting);
    }

    // Never into or out of a battleground: either side standing in one is the same refusal, before the wait and the fee.
    // case: battleground_either_side_refused
    {
        p::GotoFacts facts = Yours();
        facts.playerInBattleground = true;
        facts.cooldownLeftS = 30;
        facts.costCopper = 1000;
        facts.money = 0;
        CHECK(p::DecideGoto(facts) == p::GotoRefusal::Battleground);
        facts.playerInBattleground = false;
        facts.botInBattleground = true;
        CHECK(p::DecideGoto(facts) == p::GotoRefusal::Battleground);
        CHECK(std::string_view(p::CodeOf(p::GotoRefusal::Battleground)) == "battleground");
    }

    // The wait is reported with the seconds left, and it comes before the fee.
    // case: cooldown_before_cost
    {
        p::GotoFacts facts = Yours();
        facts.cooldownLeftS = 42;
        facts.costCopper = 1000;
        facts.money = 0;
        CHECK(p::DecideGoto(facts) == p::GotoRefusal::OnCooldown);
        CHECK(p::TextOf(p::GotoRefusal::OnCooldown, facts).find("42 s") != std::string::npos);
        CHECK(std::string_view(p::CodeOf(p::GotoRefusal::OnCooldown)) == "on-cooldown");
    }

    // The fee: free when the key is 0, allowed with exact money, refused when short (in copper: 1 gold = 10000).
    // case: cost_free_exact_and_short
    {
        p::GotoFacts facts = Yours();
        facts.costCopper = 0;
        facts.money = 0;
        CHECK(p::DecideGoto(facts) == p::GotoRefusal::None);

        facts.costCopper = 10000;
        facts.money = 10000;
        CHECK(p::DecideGoto(facts) == p::GotoRefusal::None);

        facts.money = 9999;
        CHECK(p::DecideGoto(facts) == p::GotoRefusal::Poor);
        CHECK(std::string_view(p::CodeOf(p::GotoRefusal::Poor)) == "poor");
        CHECK(p::TextOf(p::GotoRefusal::Poor, facts).find("1g 0s 0c") != std::string::npos);
    }

    // A hire lives on a module hire account: its recorded master may go to it even though the account test said NotYours.
    // case: hired_by_master_allowed
    {
        p::GotoFacts facts = Yours();
        facts.ownership = p::Verdict::NotYours;
        facts.hiredByCaller = true;
        CHECK(p::DecideGoto(facts) == p::GotoRefusal::None);
    }

    // A hire that is not the caller's master is still refused, and a hire in a running run is refused like any bot.
    // case: hire_stranger_and_run_refused
    {
        p::GotoFacts facts = Yours();
        facts.ownership = p::Verdict::NotYours;
        facts.hiredByCaller = false;
        CHECK(p::DecideGoto(facts) == p::GotoRefusal::NotYours);

        facts.hiredByCaller = true;
        facts.ownership = p::Verdict::InRun;
        CHECK(p::DecideGoto(facts) == p::GotoRefusal::InRun);
    }

    // Every refusal the enum can produce has a code and a sentence (no empty player message).
    // case: every_refusal_has_a_message
    {
        p::GotoFacts facts = Yours();
        facts.cooldownLeftS = 7;
        facts.costCopper = 250;
        for (p::GotoRefusal refusal : { p::GotoRefusal::NotABot, p::GotoRefusal::NotYours, p::GotoRefusal::InRun,
                                        p::GotoRefusal::Disabled, p::GotoRefusal::InCombat, p::GotoRefusal::Dead,
                                        p::GotoRefusal::InFlight, p::GotoRefusal::Teleporting, p::GotoRefusal::TripPending,
                                        p::GotoRefusal::Battleground, p::GotoRefusal::OnCooldown, p::GotoRefusal::Poor })
        {
            CHECK(!std::string_view(p::CodeOf(refusal)).empty());
            CHECK(!p::TextOf(refusal, facts).empty());
        }
        CHECK(std::string_view(p::CodeOf(p::GotoRefusal::None)).empty());
        CHECK(p::TextOf(p::GotoRefusal::None, facts).empty());
    }

    // A second request while a start is still on its way is refused, whatever the wait and the fee would say.
    // case: trip_pending_refuses_duplicate
    {
        p::GotoFacts facts = Yours();
        facts.tripPending = true;
        facts.playerInBattleground = true;
        facts.cooldownLeftS = 5;
        facts.costCopper = 100;
        facts.money = 0;
        CHECK(p::DecideGoto(facts) == p::GotoRefusal::TripPending);
        CHECK(std::string_view(p::CodeOf(p::GotoRefusal::TripPending)) == "trip-pending");
        CHECK(p::TextOf(p::GotoRefusal::TripPending, facts).find("landed") != std::string::npos);
        CHECK(p::TripRefundCopper(p::TripOutcome::Waiting, 100) == 0);
    }

    // The wait and the fee both belong to a confirmed landing: the record settles once, keeps the fee taken at the start, and the
    // same record answers None on the next tick, so nothing is stamped or returned twice.
    // case: settle_arrival_settles_once
    {
        p::GotoTrip trip = Trip(33, 7);
        CHECK(p::SettleGotoTrip(trip, false, true, 0, 0) == p::TripOutcome::Waiting);     // still on its way
        CHECK(p::SettleGotoTrip(trip, false, false, 33, 7) == p::TripOutcome::Arrived);   // landed on the destination
        CHECK(p::TripRefundCopper(p::TripOutcome::Arrived, 250) == 0);             // the fee taken at the start is kept
        CHECK(p::TripRefundCopper(p::TripOutcome::Arrived, 0) == 0);               // a free trip stays free
        trip.pending = false;                                                      // the host clears it on arrival
        CHECK(p::SettleGotoTrip(trip, false, false, 33, 7) == p::TripOutcome::None);
        CHECK(p::TripRefundCopper(p::TripOutcome::None, 250) == 0);
    }

    // A trip the destination refuses lands elsewhere: the core sends the caller to its bind, and exactly the fee taken at the start
    // comes back. Another copy of the same map is not the destination either.
    // case: settle_refusal_returns_the_exact_fee
    {
        p::GotoTrip trip = Trip(33, 7);
        CHECK(p::SettleGotoTrip(trip, false, false, 0, 0) == p::TripOutcome::Refused);
        CHECK(p::TripRefundCopper(p::TripOutcome::Refused, 250) == 250);
        CHECK(p::SettleGotoTrip(trip, false, false, 33, 8) == p::TripOutcome::Refused);
        CHECK(p::TripRefundCopper(p::TripOutcome::Refused, 0) == 0);               // a free trip returns nothing
    }

    // A trip the core still reports in the air is never written off on elapsed time: the fee was taken at the start, and a slow
    // client must not become a refund followed by a landing the destination then admits for free.
    // case: settle_never_writes_off_a_travelling_trip
    {
        p::GotoTrip trip = Trip(33, 7);
        CHECK(p::SettleGotoTrip(trip, false, true, 0, 0) == p::TripOutcome::Waiting);
        CHECK(p::SettleGotoTrip(trip, false, true, 33, 7) == p::TripOutcome::Waiting);    // even standing on the destination map id
        CHECK(p::SettleGotoTrip(trip, false, true, 0, 0) == p::TripOutcome::Waiting);
        CHECK(p::SettleGotoTrip(trip, false, false, 33, 7) == p::TripOutcome::Arrived);   // and settles the moment the core reports it
    }

    // A trip inside one map never changes the map: standing on the destination still counts as the arrival.
    // case: near_trip_arrives_without_a_map_change
    {
        p::GotoTrip trip = Trip(1, 0);
        CHECK(p::SettleGotoTrip(trip, false, false, 1, 0) == p::TripOutcome::Arrived);
        CHECK(p::SettleGotoTrip(trip, false, true, 1, 0) == p::TripOutcome::Waiting);
    }

    // The destination admitted the caller: the map entry recorded it, and a later move of the same session (a logging-out caller
    // repop'd by a raid's pending bind) is not a refusal. The same map without that record still refuses.
    // case: admitted_arrival_wins_over_a_later_map
    {
        p::GotoTrip trip = Trip(33, 7);
        CHECK(p::SettleGotoTrip(trip, true, false, 0, 0) == p::TripOutcome::Arrived);      // the save reads the bind map
        CHECK(p::SettleGotoTrip(trip, true, true, 0, 0) == p::TripOutcome::Arrived);       // still mid-transfer as well
        CHECK(p::SettleGotoTrip(trip, true, false, 33, 8) == p::TripOutcome::Arrived);     // the record outranks the map read
        CHECK(p::TripRefundCopper(p::TripOutcome::Arrived, 250) == 0);                     // an admission keeps the fee
        CHECK(p::SettleGotoTrip(trip, false, false, 33, 8) == p::TripOutcome::Refused);    // no record: a refusal
    }

    // A refused trip never loses its fee: the credit is either paid into the purse or mailed when the purse cannot take it (the
    // core refuses a credit past the money cap and changes nothing), and the player is told only what was done.
    // case: refused_fee_is_paid_or_mailed_never_dropped
    {
        CHECK(p::RefundRoute(p::TripOutcome::Refused, 250, true) == p::TripRefund::Paid);
        CHECK(p::RefundRoute(p::TripOutcome::Refused, 250, false) == p::TripRefund::Mailed);
        CHECK(p::RefundRoute(p::TripOutcome::Refused, 0, true) == p::TripRefund::Nothing);
        CHECK(p::RefundRoute(p::TripOutcome::Refused, 0, false) == p::TripRefund::Nothing);  // a free trip never mails
        CHECK(p::RefundRoute(p::TripOutcome::Arrived, 250, true) == p::TripRefund::Nothing);
        CHECK(p::RefundRoute(p::TripOutcome::Waiting, 250, true) == p::TripRefund::Nothing);
        CHECK(std::string(p::TripRefundText(p::TripRefund::Paid)).find("returned") != std::string::npos);
        CHECK(std::string(p::TripRefundText(p::TripRefund::Mailed)).find("mail") != std::string::npos);
        CHECK(std::string(p::TripRefundText(p::TripRefund::Nothing)).find("not charged") != std::string::npos);
    }

    std::printf("%d checks, %d failed\n", g_checks, g_fail);
    return g_fail == 0 ? 0 : 1;
}
