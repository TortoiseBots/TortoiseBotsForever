// Standalone test of the bot-formed dungeon-finder crews' decisions (forever/src/host/TbBotLfgPure.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. -I forever/src forever/tools/test_bot_lfg_policy.cpp -o /tmp/test_bot_lfg_policy && /tmp/test_bot_lfg_policy
//
// The cases a live crew depends on: who may be drafted, the four-bot composition that leaves one role for a player, the
// open-role rotation, the per-hundred and maximum group count, the form cadence, the plan pick, the channel post and
// whisper grammar, the hold that fills the open slot with a bot, and every end of a crew.
#include "forever/src/host/TbBotLfgPure.h"

#include <cstdio>
#include <string>
#include <vector>

namespace b = TortoiseBots::botlfg;
using TortoiseBots::lfgfill::RoleDps;
using TortoiseBots::lfgfill::RoleHealer;
using TortoiseBots::lfgfill::RoleName;
using TortoiseBots::lfgfill::RoleTank;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

static std::string Roles(std::vector<b::Pick> const& picks)
{
    std::string out;
    for (b::Pick const& pick : picks)
        out += (out.empty() ? "" : ",") + std::string(RoleName(pick.role));
    return out;
}

static b::Candidate Bot(std::uint8_t roles, std::uint32_t level = 40)
{
    b::Candidate bot;
    bot.roles = roles;
    bot.level = level;
    bot.team = b::kAlliance;
    return bot;
}

int main()
{
    // ---- who may be drafted ----
    {
        b::CandidateFacts facts;
        facts.inWorld = true;
        facts.free = true;
        facts.hasBrain = true;
        facts.alive = true;
        facts.level = 40;
        CHECK(b::CheckCandidate(facts) == b::Skip::None);
        CHECK(std::string(b::SkipCode(b::Skip::None)) == "ok");

        auto refuse = [&](void (*change)(b::CandidateFacts&))
        {
            b::CandidateFacts changed = facts;
            change(changed);
            return b::CheckCandidate(changed);
        };
        CHECK(refuse([](b::CandidateFacts& f) { f.inWorld = false; }) == b::Skip::NotInWorld);
        CHECK(refuse([](b::CandidateFacts& f) { f.free = false; }) == b::Skip::NotFree);
        CHECK(refuse([](b::CandidateFacts& f) { f.hasMaster = true; }) == b::Skip::NotFree);
        CHECK(refuse([](b::CandidateFacts& f) { f.grouped = true; }) == b::Skip::Grouped);
        CHECK(refuse([](b::CandidateFacts& f) { f.hasBrain = false; }) == b::Skip::NoEngine);
        CHECK(refuse([](b::CandidateFacts& f) { f.inBattleground = true; }) == b::Skip::InBattleground);
        CHECK(refuse([](b::CandidateFacts& f) { f.inBattlegroundQueue = true; }) == b::Skip::InBattleground);
        CHECK(refuse([](b::CandidateFacts& f) { f.teleporting = true; }) == b::Skip::Teleporting);
        CHECK(refuse([](b::CandidateFacts& f) { f.flying = true; }) == b::Skip::Flying);
        CHECK(refuse([](b::CandidateFacts& f) { f.inCombat = true; }) == b::Skip::InCombat);
        CHECK(refuse([](b::CandidateFacts& f) { f.alive = false; }) == b::Skip::Dead);
        CHECK(refuse([](b::CandidateFacts& f) { f.onInstanceMap = true; }) == b::Skip::InInstance);
        CHECK(refuse([](b::CandidateFacts& f) { f.level = 9; }) == b::Skip::LowLevel);
    }

    // ---- band, faction and the per-hundred/max limits ----
    CHECK(b::InBand(20, 16, 25));
    CHECK(!b::InBand(15, 16, 25));
    CHECK(!b::InBand(26, 16, 25));
    CHECK(b::TeamAllowed(b::kAlliance | b::kHorde, b::kAlliance));
    CHECK(b::TeamAllowed(b::kHorde, b::kHorde));
    CHECK(!b::TeamAllowed(b::kAlliance, b::kHorde));
    CHECK(!b::TeamAllowed(0, b::kAlliance));

    CHECK(b::TargetGroups(0, 1, 5, 1, true) == 0);
    CHECK(b::TargetGroups(100, 1, 5, 1, true) == 1);
    CHECK(b::TargetGroups(250, 1, 5, 1, true) == 2);
    CHECK(b::TargetGroups(1000, 1, 5, 1, true) == 5);   // capped
    CHECK(b::TargetGroups(1000, 1, 5, 0, true) == 0);   // needs a player online
    CHECK(b::TargetGroups(1000, 1, 5, 0, false) == 5);  // allowed on an empty server
    CHECK(b::TargetGroups(1000, 0, 5, 1, true) == 0);   // per-hundred 0 forms none
    CHECK(b::TargetGroups(1000, 20, 5, 1, true) == 5);  // max wins
    CHECK(b::FormDue(0, 1, b::kFormIntervalMs));
    CHECK(!b::FormDue(1, 1, b::kFormIntervalMs * 2));
    CHECK(!b::FormDue(0, 1, b::kFormIntervalMs - 1));

    // ---- the open-role rotation ----
    CHECK(b::OpenRoleFor(0) == RoleDps);
    CHECK(b::OpenRoleFor(1) == RoleTank);
    CHECK(b::OpenRoleFor(2) == RoleDps);
    CHECK(b::OpenRoleFor(3) == RoleHealer);
    CHECK(b::OpenRoleFor(4) == RoleDps);

    // ---- the four bots and the role left open ----
    {
        std::vector<b::Candidate> pool = {
            Bot(RoleTank, 40), Bot(RoleHealer, 40), Bot(RoleDps, 40), Bot(RoleDps, 40), Bot(RoleDps, 40),
        };
        b::Composition dps = b::ComposeFour(pool, RoleDps);
        CHECK(dps.ok);
        CHECK(dps.picks.size() == 4);
        CHECK(Roles(dps.picks) == "tank,healer,dps,dps");
        CHECK(dps.leader == 0);   // the tank leads
        CHECK(!dps.picks.empty() && dps.picks[0].role == RoleTank);

        b::Composition tank = b::ComposeFour(pool, RoleTank);
        CHECK(tank.ok);
        CHECK(Roles(tank.picks) == "healer,dps,dps,dps");

        b::Composition healer = b::ComposeFour(pool, RoleHealer);
        CHECK(healer.ok);
        CHECK(Roles(healer.picks) == "tank,dps,dps,dps");

        // A specialist beats a hybrid for a pure slot; the hybrid still fills a slot the specialist cannot.
        std::vector<b::Candidate> hybrid = {
            Bot(RoleTank | RoleHealer, 40), Bot(RoleTank, 41), Bot(RoleHealer, 42),
            Bot(RoleDps, 40), Bot(RoleDps, 40), Bot(RoleDps, 40),
        };
        b::Composition mixed = b::ComposeFour(hybrid, RoleDps);
        CHECK(mixed.ok);
        CHECK(mixed.picks[0].role == RoleTank);
        CHECK(mixed.picks[0].index == 1);   // the pure tank, not the hybrid
        CHECK(mixed.picks[1].role == RoleHealer);
        CHECK(mixed.picks[1].index == 2);   // the pure healer

        // No tank: no crew (a player cannot be asked for a role the pool cannot otherwise fill).
        std::vector<b::Candidate> noTank = { Bot(RoleHealer, 40), Bot(RoleDps, 40), Bot(RoleDps, 40), Bot(RoleDps, 40) };
        CHECK(!b::ComposeFour(noTank, RoleDps).ok);

        // No healer: a damage-open crew cannot form, but a healer-open crew can (tank plus three damage bots).
        std::vector<b::Candidate> noHealer = { Bot(RoleTank, 40), Bot(RoleDps, 40), Bot(RoleDps, 40), Bot(RoleDps, 40) };
        CHECK(!b::ComposeFour(noHealer, RoleDps).ok);
        b::Composition healerOpen = b::ComposeFour(noHealer, RoleHealer);
        CHECK(healerOpen.ok);
        CHECK(Roles(healerOpen.picks) == "tank,dps,dps,dps");

        // No open role: the full five, which no crew is.
        CHECK(!b::ComposeFour(pool, TortoiseBots::lfgfill::RoleNone).ok);
    }

    // ---- one pick for a role, used by the fill and the replacement ----
    {
        std::vector<b::Candidate> pool = { Bot(RoleTank | RoleHealer, 40), Bot(RoleTank, 42) };
        std::vector<bool> taken(pool.size(), false);
        CHECK(b::PickForRole(pool, RoleTank, taken) == 1);   // the specialist
        taken[1] = true;
        CHECK(b::PickForRole(pool, RoleTank, taken) == 0);   // the able hybrid
        taken[0] = true;
        CHECK(b::PickForRole(pool, RoleHealer, taken) == -1);
    }

    // ---- the channel post and whisper grammar ----
    CHECK(b::DungeonName("ragefire_chasm") == "Ragefire Chasm");
    CHECK(b::DungeonName("some_new_place") == "Some New Place");
    CHECK(b::BandText(16, 24) == "16-24");
    CHECK(b::PostText(0, "Deadmines", RoleDps, 16, 24).find("LF1M dps Deadmines 16-24") == 0);
    CHECK(b::PostText(1, "Deadmines", RoleTank, 16, 24).find("Deadmines need tank (16-24)") == 0);
    CHECK(b::PostText(2, "Deadmines", RoleHealer, 16, 24).find("LF healer for Deadmines") == 0);
    CHECK(b::PostDue(180000, true, 0, false, 0));          // a group's first post after 3 min
    CHECK(!b::PostDue(170000, true, 0, false, 0));
    CHECK(!b::PostDue(180000, false, 0, true, 170000));    // one faction's channel gap
    CHECK(b::PostDue(30000, false, 0, true, 0));

    CHECK(b::IsInviteRequest("inv"));
    CHECK(b::IsInviteRequest("INV"));
    CHECK(b::IsInviteRequest("invite me"));
    CHECK(b::IsInviteRequest("+"));
    CHECK(b::IsInviteRequest("join"));
    CHECK(!b::IsInviteRequest("hello"));
    CHECK(!b::IsInviteRequest(""));
    CHECK(!b::IsInviteRequest("a b c d e f g inv"));       // more than six words is not a short request

    CHECK(b::PlayerFitsRole(3 /*mage*/, 0, 0, RoleDps));
    CHECK(!b::PlayerFitsRole(3 /*mage*/, 0, 50, RoleTank));
    CHECK(b::PlayerFitsRole(1 /*warrior*/, RoleTank, 0, RoleTank));
    CHECK(b::PlayerFitsRole(1 /*warrior*/, RoleTank, 40, RoleTank));
    CHECK(!b::PlayerFitsRole(1 /*warrior*/, RoleDps, 40, RoleTank));
    CHECK(b::PlayerFitsRole(5 /*priest*/, RoleHealer, 40, RoleHealer));
    CHECK(!b::PlayerFitsRole(1 /*warrior*/, RoleTank, 40, RoleHealer));

    {
        b::WhisperFacts facts;
        facts.sameTeam = true;
        facts.inviteRequest = true;
        facts.waiting = true;
        facts.level = 20;
        facts.minLevel = 16;
        facts.maxLevel = 24;
        facts.fitsRole = true;
        CHECK(b::DecideWhisper(facts) == b::Answer::Invite);
        CHECK(std::string(b::ReplyText(b::Answer::Invite, "Deadmines", RoleDps, 16, 24)) == "inv sent");

        b::WhisperFacts other = facts;
        other.sameTeam = false;
        CHECK(b::DecideWhisper(other) == b::Answer::Ignore);
        b::WhisperFacts chatty = facts;
        chatty.repliedRecently = true;
        CHECK(b::DecideWhisper(chatty) == b::Answer::Ignore);
        b::WhisperFacts hello = facts;
        hello.inviteRequest = false;
        CHECK(b::DecideWhisper(hello) == b::Answer::Hint);
        hello.hintedRecently = true;
        CHECK(b::DecideWhisper(hello) == b::Answer::Ignore);
        b::WhisperFacts full = facts;
        full.waiting = false;
        CHECK(b::DecideWhisper(full) == b::Answer::Full);
        b::WhisperFacts again = facts;
        again.senderInvited = true;
        again.invitePending = true;
        CHECK(b::DecideWhisper(again) == b::Answer::AlreadyInvited);
        b::WhisperFacts busy = facts;
        busy.invitePending = true;
        CHECK(b::DecideWhisper(busy) == b::Answer::Busy);
        b::WhisperFacts refused = facts;
        refused.senderRefusedResend = true;
        CHECK(b::DecideWhisper(refused) == b::Answer::Busy);
        b::WhisperFacts grouped = facts;
        grouped.grouped = true;
        CHECK(b::DecideWhisper(grouped) == b::Answer::InGroup);
        b::WhisperFacts level = facts;
        level.level = 30;
        CHECK(b::DecideWhisper(level) == b::Answer::WrongLevel);
        b::WhisperFacts role = facts;
        role.fitsRole = false;
        CHECK(b::DecideWhisper(role) == b::Answer::WrongRole);
        CHECK(std::string(b::ReplyText(b::Answer::Hint, "Deadmines", RoleTank, 16, 24)) ==
            "need tank for Deadmines (16-24), w me inv to join");
        CHECK(std::string(b::ReplyText(b::Answer::Hint, "Deadmines", RoleDps, 16, 24)) ==
            "need dps for Deadmines (16-24), w me inv to join");
    }

    // ---- the plan pick ----
    {
        b::PlanOption a;
        a.plan = "deadmines"; a.team = b::kAlliance; a.feasible = true;
        b::PlanOption b = a;
        b.plan = "wailing_caverns";
        CHECK(b::PickPlan({ a, b }) == 0);   // stable, by plan name
        b::PlanOption busy = a;
        busy.busy = true;
        CHECK(b::PickPlan({ busy, b }) == 1);
        b::PlanOption player = b;
        player.playerInBand = true;
        CHECK(b::PickPlan({ a, player }) == 1);
        b::PlanOption fresh = a;
        b::PlanOption old = b;
        old.everFormed = true;
        old.sinceFormedMs = 500;
        CHECK(b::PickPlan({ old, fresh }) == 1);
        b::PlanOption older = b;
        older.everFormed = true;
        older.sinceFormedMs = 9000;
        CHECK(b::PickPlan({ old, older }) == 1);
        b::PlanOption infeasible = a;
        infeasible.feasible = false;
        CHECK(b::PickPlan({ infeasible }) == -1);
    }

    // ---- the hold, the invite and the end of a crew ----
    CHECK(b::MissingGraceExpired(1000, 1000 + b::kMissingGraceMs));
    CHECK(!b::MissingGraceExpired(1000, 1000 + b::kMissingGraceMs - 1));
    CHECK(b::InvitePending(true, true, 1000, 1000));
    CHECK(!b::InvitePending(true, true, 1000 + b::kInviteHoldMs, 1000));
    CHECK(!b::InvitePending(false, true, 1000, 1000));
    CHECK(!b::InvitePending(true, false, 1000, 1000));
    CHECK(b::FillDue(b::State::Waiting, 600000, 600000));
    CHECK(!b::FillDue(b::State::Waiting, 599999, 600000));
    CHECK(!b::FillDue(b::State::Ready, 600000, 600000));

    auto facts = [](b::State state)
    {
        b::CrewFacts f;
        f.state = state;
        f.fillAfterMs = 600000;
        return f;
    };
    CHECK(b::DecideStep(facts(b::State::Forming)).step == b::Step::ToWaiting);

    b::CrewFacts forming = facts(b::State::Forming);
    forming.realPlayerInGroup = true;
    b::Decision early = b::DecideStep(forming);
    CHECK(early.step == b::Step::End);
    CHECK(early.reason == b::EndReason::PlayerJoined);   // a player who joins while forming takes the crew over

    b::CrewFacts waiting = facts(b::State::Waiting);
    CHECK(b::DecideStep(waiting).step == b::Step::None);
    waiting.realPlayerInGroup = true;
    b::Decision joined = b::DecideStep(waiting);
    CHECK(joined.step == b::Step::ToReady);

    b::CrewFacts due = facts(b::State::Waiting);
    due.elapsedMs = 600000;
    b::Decision noFill = b::DecideStep(due);
    CHECK(noFill.step == b::Step::End);
    CHECK(noFill.reason == b::EndReason::NoFill);
    due.fillCandidateFound = true;
    CHECK(b::DecideStep(due).step == b::Step::FillWithBot);
    due.invitePending = true;
    CHECK(b::DecideStep(due).step == b::Step::None);   // a player holds the invite

    b::CrewFacts ready = facts(b::State::Ready);
    ready.elapsedMs = b::kReadyHoldMs;
    b::Decision hold = b::DecideStep(ready);
    CHECK(hold.step == b::Step::End);
    CHECK(hold.reason == b::EndReason::ReadyHold);
    ready.hadPlayer = true;
    ready.realPlayerInGroup = true;
    CHECK(b::DecideStep(ready).step == b::Step::None);  // a real player keeps the crew together
    // A member lost while the player is in the group is replaced, not silently dropped.
    ready.lostMembers = 1;
    ready.replacementFound = true;
    CHECK(b::DecideStep(ready).step == b::Step::Replace);
    ready.replacementFound = false;
    CHECK(b::DecideStep(ready).step == b::Step::End);
    ready.lostMembers = 0;
    ready.realPlayerInGroup = false;
    b::Decision left = b::DecideStep(ready);
    CHECK(left.step == b::Step::End);
    CHECK(left.reason == b::EndReason::PlayerLeft);

    b::CrewFacts lost = facts(b::State::Waiting);
    lost.lostMembers = 1;
    b::Decision unreplaced = b::DecideStep(lost);
    CHECK(unreplaced.step == b::Step::End);
    CHECK(unreplaced.reason == b::EndReason::MemberLost);
    lost.replacementFound = true;
    CHECK(b::DecideStep(lost).step == b::Step::Replace);

    b::CrewFacts gone = facts(b::State::Waiting);
    gone.leaderLost = true;
    b::Decision leader = b::DecideStep(gone);
    CHECK(leader.step == b::Step::End);
    CHECK(leader.reason == b::EndReason::LeaderLost);

    b::CrewFacts off = facts(b::State::Waiting);
    off.enabled = false;
    b::Decision disabled = b::DecideStep(off);
    CHECK(disabled.step == b::Step::End);
    CHECK(disabled.reason == b::EndReason::SwitchedOff);

    if (g_fail)
    {
        std::printf("test_bot_lfg_policy: %d checks, %d FAILED\n", g_checks, g_fail);
        return 1;
    }
    std::printf("test_bot_lfg_policy: %d checks OK\n", g_checks);
    return 0;
}
