// Standalone check of forever/src/host/run/TbRunPartyPlayersPure.h: which members a bot-led run carries besides its live bots, at the start, second
// by second in the run's tick (the join scan of SystemRunPolicy.h and the policy's own player hold, with the real DungeonRunPolicy.h, as TickRun
// drives them), at `.bot run resume`, and when the binding ends:
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_run_party_players.cpp -o /tmp/test_run_party_players && /tmp/test_run_party_players
#include "forever/src/host/run/TbRunPartyPlayersPure.h"
#include "runtime/DungeonRunPolicy.h"
#include "runtime/RunItemNeedPolicy.h"
#include "runtime/SystemRunPolicy.h"

#include <cstdio>
#include <map>
#include <string>
#include <vector>

namespace pp = TortoiseBots::run::partyplayers;
namespace sr = TortoiseBots::SystemRun;
namespace rin = TortoiseBots::RunItemNeed;
namespace dr = TortoiseBots::DungeonRun;
using dr::State;

static int g_checks = 0, g_fail = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

namespace
{
pp::LeadCommander const kPlayerBound{true, false};      // `.tb master` / `.bot commander bind` by a real player
pp::LeadCommander const kServerOwned{false, false};     // no commander
pp::LeadCommander const kBotCommanded{true, true};      // a bot commands the lead bot

pp::Member Binder(pp::Presence presence = pp::Presence::InWorld) { return {"Celena", true, presence}; }
pp::Member Stranger(pp::Presence presence = pp::Presence::InWorld) { return {"Nox", false, presence}; }
pp::Member OfflineBot() { return {"Grimbot", false, pp::Presence::LoggedOut}; }     // a logged-out bot's slot: BotMgr::IsBot knows only live bots

bool Has(std::string const& text, char const* part) { return text.find(part) != std::string::npos; }

std::string const kOldNotBot = "Grimbot is not in the world (an offline member left by an old group keeps the run from starting: `.tb ungroup Grimbot` it "
                               "once it is online, then form the party again)";

// ---- the run's tick around the verdict (TickRun, TbRun.cpp), on the real policy ----
struct World
{
    bool leadInWorld = true;                // the lead bot can be read: group = lead->GetGroup()
    pp::LeadCommander commander = kPlayerBound;
    std::vector<pp::Member> members;        // the slots that are no live host bot
    bool stillHisBinding = true;            // BindingPlayerOf(lead) is still the player the run started on
    bool binderInParty = true;              // group->IsMember(rec.bindingPlayer)
    bool givenItems = false;                // the run handed its bots an item (giveRun, givenBots non-empty)
};

struct Rec
{
    dr::Run run;
    bool pausedForPlayer = false;
    bool startedOnBinding = true;
    bool bindingPlayerInParty = true;
    bool ended = false;
    std::string endNote;
    std::string pauseCode;                  // the pause event's why=
    std::vector<std::string> events;
    std::vector<std::uint64_t> given;
    int resumes = 0;
};

dr::DungeonPlan const& Plan()
{
    static dr::DungeonPlan plan = [] {
        dr::DungeonPlan p;
        p.map = 389;
        ai::PlanStep pull;
        pull.kind = ai::PlanStepKind::Pull;
        pull.x = 1;
        pull.entries = {1234};
        ai::NormalizePlanStep(pull);
        ai::PlanStep move;
        move.kind = ai::PlanStepKind::Move;
        move.x = 10;
        ai::NormalizePlanStep(move);
        p.steps = {pull, move, pull};
        return p;
    }();
    return plan;
}

Rec NewRun()
{
    Rec rec;
    rec.run = dr::Start(&Plan());
    rec.run.state = State::Running;
    return rec;
}

void Event(Rec& rec, std::string const& e) { rec.events.push_back(e); }

// One second: the binding check, TickGiven, the join scan and the items pause, line for line as TickRun has them.
void Tick(Rec& rec, World const& w)
{
    dr::Run& run = rec.run;
    bool const group = w.leadInWorld;
    if (rec.startedOnBinding)
    {
        if (group)
            rec.bindingPlayerInParty = w.binderInParty;
        if (pp::BindingEnded(true, rec.bindingPlayerInParty, w.stillHisBinding))
        {
            rec.ended = true;
            rec.endNote = pp::BindingEndedNote("Celena");
            Event(rec, "stop");
            return;
        }
    }
    bool const realPlayer = group && !w.members.empty();
    pp::PartyVerdict const party = realPlayer ? pp::JudgeParty(w.commander, w.members) : pp::PartyVerdict();
    bool const pauseForPlayer = pp::Waits(party);
    // TickGiven: DecideGiveTick on the run's ledger (lead in the world only).
    bool itemsTaken = false;
    if (group && w.givenItems && !rec.given.empty())
    {
        rin::GiveTickIn in;
        in.giveRun = true;
        in.realPlayer = realPlayer;
        in.botKeys = false;
        in.running = run.state == State::Running;
        in.givenBots = rec.given;
        in.groupBots = {1, 2, 3};
        rin::GiveTickPlan const plan = rin::DecideGiveTick(in);
        if (plan.takeAll)
            rec.given.clear();
        itemsTaken = plan.takeAll && plan.pauseForPlayer;
    }
    State const before = run.state;
    {
        rec.pausedForPlayer = sr::JoinFlagAfterScan(run.state == State::Running, pauseForPlayer, rec.pausedForPlayer);
        std::string const waitNote = !pauseForPlayer ? std::string()
            : pp::PlayerBound(w.commander) ? pp::WaitNote(w.commander, party) : std::string(sr::kPlayerJoinedNote);
        switch (sr::DecideJoinStep(run.state == State::Running, run.state == State::Paused, rec.pausedForPlayer, pauseForPlayer))
        {
            case sr::JoinStep::Pause:
                dr::PausePlayer(run, waitNote);
                rec.pausedForPlayer = true;
                rec.pauseCode = pp::kJoinPauseCode;
                break;
            case sr::JoinStep::Resume:
                rec.pausedForPlayer = false;
                dr::Resume(run, dr::ResumeKind::Automatic);
                ++rec.resumes;
                break;
            case sr::JoinStep::None:
                if (run.state == State::Paused && rec.pausedForPlayer && pauseForPlayer)
                    run.note = waitNote;
                break;
        }
        if (pp::PausesForTakenItems(itemsTaken, pauseForPlayer, run.state == State::Running))
        {
            dr::Pause(run, pp::TakenItemsNote(party.bindingPlayer, "the run stops at the door of step 2 for Key"));
            rec.pauseCode = "";                     // the event's why= is the note
        }
    }
    if (before != run.state)
        Event(rec, run.state == State::Paused ? "pause why=" + rec.pauseCode : "resume");
}

// `.bot run resume`'s party gate (ResumeRun): "" = the resume goes ahead, else the refusal's code; `detail` its text.
std::string ResumeGate(World const& w, std::string* detail = nullptr)
{
    if (!w.leadInWorld)
        return std::string();                       // `if (group)`: no party read
    pp::PartyVerdict const party = pp::JudgeParty(w.commander, w.members);
    if (!pp::Waits(party))
        return std::string();
    if (detail)
        *detail = pp::WaitNote(w.commander, party);
    return "player-in-group";
}

dr::Facts AwayFacts(pp::Presence presence)
{
    // TbRunFacts.cpp ReadParty: the binding player out of the world is a player off the plan's map.
    dr::Facts f;
    dr::PlayerFact p;
    p.name = "Celena";
    p.alive = true;
    p.onMap = false;
    p.online = presence != pp::Presence::LoggedOut;
    p.yd = 1000.0f;
    f.players.push_back(p);
    return f;
}
}

static void TestJudge()
{
    // (a) the real party member who IS the binding player is carried.
    CHECK(pp::Judge(kPlayerBound, Binder()) == pp::Verdict::Carried);
    CHECK(pp::StartRefusal(kPlayerBound, Binder()).detail.empty() && std::string(pp::StartRefusal(kPlayerBound, Binder()).code).empty());
    // Out of the world he is still his binding's player: Away, never a stranger, and no pause.
    CHECK(pp::Judge(kPlayerBound, Binder(pp::Presence::BetweenMaps)) == pp::Verdict::Away);
    CHECK(pp::Judge(kPlayerBound, Binder(pp::Presence::LoggedOut)) == pp::Verdict::Away);
    CHECK(!pp::Waits(pp::JudgeParty(kPlayerBound, {Binder(pp::Presence::LoggedOut)})));
    // (b) any other real player is a stranger, wherever he is.
    for (pp::Presence presence : {pp::Presence::InWorld, pp::Presence::BetweenMaps, pp::Presence::LoggedOut})
    {
        CHECK(pp::Judge(kPlayerBound, Stranger(presence)) == pp::Verdict::Stranger);
        CHECK(pp::Judge(kServerOwned, Stranger(presence)) == pp::Verdict::Stranger);
        CHECK(pp::Judge(kBotCommanded, Stranger(presence)) == pp::Verdict::Stranger);
    }
    // With no player at the end of the chain nobody is the binding player.
    CHECK(pp::Judge(kServerOwned, Binder()) == pp::Verdict::Stranger);
    CHECK(pp::Judge(kBotCommanded, Binder()) == pp::Verdict::Stranger);

    // The start: codes and words.
    pp::StartVerdict v = pp::StartRefusal(kPlayerBound, Stranger());
    CHECK(std::string(v.code) == "player-in-group" && Has(v.detail, "Nox is not the player whose binding leads this run"));
    v = pp::StartRefusal(kPlayerBound, Binder(pp::Presence::BetweenMaps));
    CHECK(std::string(v.code) == "player-away" && Has(v.detail, "Celena is between maps"));
    v = pp::StartRefusal(kPlayerBound, Binder(pp::Presence::LoggedOut));
    CHECK(std::string(v.code) == "player-away" && Has(v.detail, "Celena is logged out"));
    // A server-owned run keeps its old refusals word for word: a player in the world, and anyone out of it.
    v = pp::StartRefusal(kServerOwned, Stranger());
    CHECK(std::string(v.code) == "player-in-group" && v.detail == "Nox is not a host bot: a run is for bots only");
    v = pp::StartRefusal(kServerOwned, Stranger(pp::Presence::LoggedOut));
    CHECK(std::string(v.code) == "not-bot" && Has(v.detail, "Nox is not in the world (an offline member left by an old group"));
    // A logged-out bot keeps its old `not-bot` words and its `.tb ungroup` way out, on either kind of run.
    for (pp::LeadCommander const& c : {kPlayerBound, kServerOwned, kBotCommanded})
    {
        v = pp::StartRefusal(c, OfflineBot());
        CHECK(std::string(v.code) == "not-bot" && v.detail == kOldNotBot);
    }

    // The party: a pausing slot outranks the binding player, whose name is kept for the items note.
    pp::PartyVerdict p = pp::JudgeParty(kPlayerBound, {Binder(), Stranger()});
    CHECK(p.verdict == pp::Verdict::Stranger && p.member.name == "Nox" && p.bindingPlayer == "Celena");
    p = pp::JudgeParty(kPlayerBound, {Binder(pp::Presence::LoggedOut), Stranger(pp::Presence::LoggedOut)});
    CHECK(p.verdict == pp::Verdict::Stranger && p.member.name == "Nox");
    p = pp::JudgeParty(kPlayerBound, {OfflineBot(), Binder()});
    CHECK(p.verdict == pp::Verdict::Stranger && pp::Waits(p) && Has(pp::WaitNote(kPlayerBound, p), "`.tb ungroup Grimbot`"));
    CHECK(!Has(pp::WaitNote(kPlayerBound, p), "is not the player whose binding"));
    p = pp::JudgeParty(kPlayerBound, {Binder(pp::Presence::BetweenMaps)});
    CHECK(p.verdict == pp::Verdict::Away && p.member.name == "Celena" && !pp::Waits(p));
    CHECK(!pp::Waits(pp::JudgeParty(kPlayerBound, {Binder()})));
    // (c) no slot but live bots: nothing waits, whoever commands.
    CHECK(!pp::Waits(pp::JudgeParty(kPlayerBound, {})));
    CHECK(!pp::Waits(pp::JudgeParty(kServerOwned, {})));
    CHECK(!pp::Waits(pp::JudgeParty(kBotCommanded, {})));
    // The resume's words for a server-owned run are the old ones.
    CHECK(pp::WaitNote(kServerOwned, pp::JudgeParty(kServerOwned, {Stranger()})) == "Nox is in the group: the run waits until the group is bots only again");
}

static void TestTick()
{
    // (c) an all-bot run is unchanged: no pause, no note, nothing to refuse at a resume, for an hour of ticks.
    for (pp::LeadCommander const& commander : {kServerOwned, kBotCommanded, kPlayerBound})
    {
        Rec rec = NewRun();
        rec.startedOnBinding = pp::PlayerBound(commander);
        rec.bindingPlayerInParty = false;
        World w;
        w.commander = commander;
        w.binderInParty = false;
        for (int i = 0; i < 3600; ++i)
            Tick(rec, w);
        CHECK(rec.run.state == State::Running && rec.events.empty() && !rec.pausedForPlayer && !rec.ended);
        CHECK(ResumeGate(w).empty());
    }

    // (a) the binding player in the party: the run goes on.
    {
        Rec rec = NewRun();
        World w;
        w.members = {Binder()};
        for (int i = 0; i < 600; ++i)
            Tick(rec, w);
        CHECK(rec.run.state == State::Running && rec.events.empty());
        CHECK(ResumeGate(w).empty());
    }

    // (b) a stranger invited to a player-bound run's party: paused (player-in-group) with a reason that names him, a resume is refused with it, and
    // the run goes on by itself once he leaves.
    {
        Rec rec = NewRun();
        World w;
        w.members = {Binder()};
        Tick(rec, w);
        w.members = {Binder(), Stranger()};
        Tick(rec, w);
        CHECK(rec.run.state == State::Paused && rec.events.size() == 1 && rec.events[0] == "pause why=player-in-group");
        CHECK(Has(rec.run.note, "Nox is in the group and is not the player whose binding leads this run"));
        std::string detail;
        CHECK(ResumeGate(w, &detail) == "player-in-group" && Has(detail, "Nox"));
        for (int i = 0; i < 60; ++i)
            Tick(rec, w);
        CHECK(rec.run.state == State::Paused && rec.events.size() == 1);
        w.members = {Binder()};
        Tick(rec, w);
        CHECK(rec.run.state == State::Running && rec.resumes == 1 && !rec.pausedForPlayer);
    }
    // ... a stranger between maps or logged out still holds his slot: the same pause.
    for (pp::Presence presence : {pp::Presence::BetweenMaps, pp::Presence::LoggedOut})
    {
        Rec rec = NewRun();
        World w;
        w.members = {Binder(), Stranger(presence)};
        Tick(rec, w);
        CHECK(rec.run.state == State::Paused && rec.pauseCode == "player-in-group" && Has(rec.run.note, "Nox"));
        CHECK(ResumeGate(w) == "player-in-group");
    }
    // ... and a server-owned run keeps its old pause, note word for word.
    {
        Rec rec = NewRun();
        rec.startedOnBinding = false;
        World w;
        w.commander = kServerOwned;
        w.members = {Stranger()};
        Tick(rec, w);
        CHECK(rec.run.state == State::Paused && rec.pauseCode == "player-in-group" && rec.run.note == sr::kPlayerJoinedNote);
        for (int i = 0; i < 60; ++i)
            Tick(rec, w);
        CHECK(rec.run.note == sr::kPlayerJoinedNote);
        w.members = {};
        Tick(rec, w);
        CHECK(rec.run.state == State::Running && rec.resumes == 1);
    }
    // A logged-out bot's slot pauses as it always did (player-in-group); a player-bound run's note names it a bot with its way out.
    {
        Rec rec = NewRun();
        World w;
        w.members = {Binder(), OfflineBot()};
        Tick(rec, w);
        CHECK(rec.run.state == State::Paused && rec.pauseCode == "player-in-group" && Has(rec.run.note, "Grimbot is in the group and not in the world"));
        CHECK(!Has(rec.run.note, "not the player whose binding"));
        w.members = {Binder()};                         // it logged back in (a live bot again) or was taken out of the group
        Tick(rec, w);
        CHECK(rec.run.state == State::Running);
    }

    // Between maps (an instance exit, a spirit release, a hearthstone) and logged out: no pause at all. The policy holds a pull for him as a player
    // off the map, lets a walk go on, and keeps every count the run has (near wipes, deaths, regroups, fruitless fights).
    for (pp::Presence presence : {pp::Presence::BetweenMaps, pp::Presence::LoggedOut})
    {
        Rec rec = NewRun();
        rec.run.nearWipeMarks.push_back({1000, 0});
        rec.run.nearWipeMarks.push_back({5000, 0});
        rec.run.wipeStopDue = true;
        rec.run.stepDeaths["Tankbot"] = 2;
        rec.run.autoRegroups = 1;
        rec.run.fruitlessFights = 2;
        World w;
        w.members = {Binder()};
        Tick(rec, w);
        w.members = {Binder(presence)};
        for (int i = 0; i < 30; ++i)
            Tick(rec, w);
        w.members = {Binder()};
        Tick(rec, w);
        CHECK(rec.run.state == State::Running && rec.events.empty() && rec.resumes == 0);
        CHECK(rec.run.wipeStopDue && rec.run.nearWipeMarks.size() == 2);
        CHECK(rec.run.stepDeaths.count("Tankbot") && rec.run.stepDeaths["Tankbot"] == 2);
        CHECK(rec.run.autoRegroups == 1 && rec.run.fruitlessFights == 2);
        // What the policy does with him meanwhile (PlayerHoldNote on the fact TbRunFacts.cpp builds).
        dr::Facts const f = AwayFacts(presence);
        rec.run.phase = dr::Phase::Begin;
        std::string const pullHold = dr::PlayerHoldNote(rec.run, f, Plan().steps[0]);
        CHECK(Has(pullHold, presence == pp::Presence::LoggedOut ? "holding the pull: Celena is offline" : "holding the pull: Celena is not in the instance"));
        CHECK(dr::PlayerHoldNote(rec.run, f, Plan().steps[1]).empty());     // a plain walk goes on
        CHECK(!f.players.empty() && f.dead == 0);                          // a player, never a dead or absent member
    }
    // The binding player's own `.bot run pause` while he is away works (the run is running: PauseRun's gate), and holds after he is back.
    {
        Rec rec = NewRun();
        World w;
        w.members = {Binder(pp::Presence::BetweenMaps)};
        Tick(rec, w);
        CHECK(rec.run.state == State::Running);
        dr::PausePlayer(rec.run, "paused by .tb run pause");
        w.members = {Binder()};
        for (int i = 0; i < 10; ++i)
            Tick(rec, w);
        CHECK(rec.run.state == State::Paused && rec.resumes == 0);
    }
    // The binding ends while he is in the party (his logout past the grace with an in-party binding, his hires that left with him, a classic binding
    // with him as a member, a release): the run ends with it, it never goes on with him a stranger. While it stands nothing ends.
    for (int kind = 0; kind < 3; ++kind)
    {
        Rec rec = NewRun();
        World w;
        w.members = {Binder(pp::Presence::LoggedOut)};
        for (int i = 0; i < 300; ++i)
            Tick(rec, w);
        CHECK(!rec.ended && rec.run.state == State::Running);
        w.stillHisBinding = false;                  // the binding's release cleared the lead bot's commander
        if (kind == 1)
            w.leadInWorld = false;                  // hires: the lead bot logged out with its owner; the party was last read with him in it
        if (kind == 2)
            w.commander = kServerOwned;             // a classic binding: the bots stay, the chain is empty now
        Tick(rec, w);
        CHECK(rec.ended && Has(rec.endNote, "the binding of Celena ended") && rec.events.back() == "stop");
    }
    // ... but not for a binding whose player was never in the party (a remote binding): that run is unchanged.
    {
        Rec rec = NewRun();
        rec.bindingPlayerInParty = false;
        World w;
        w.binderInParty = false;
        w.stillHisBinding = false;
        Tick(rec, w);
        CHECK(!rec.ended);
    }

    // The binding player joins a run that handed its bots a key: the key is taken back (rule 4) and, with no join pause to cover it, the run pauses
    // naming him and the door, and waits for a resume; it does not give the key again while he is in the party.
    {
        Rec rec = NewRun();
        rec.given = {2};
        World w;
        w.givenItems = true;
        w.binderInParty = false;
        Tick(rec, w);
        CHECK(rec.run.state == State::Running && rec.given.size() == 1);
        w.members = {Binder()};
        w.binderInParty = true;
        Tick(rec, w);
        CHECK(rec.given.empty() && rec.run.state == State::Paused && rec.events.back() == "pause why=");
        CHECK(Has(rec.run.note, "Celena is in the party") && Has(rec.run.note, "DungeonRunBotKeysForPlayers") && Has(rec.run.note, "Key"));
        for (int i = 0; i < 30; ++i)
            Tick(rec, w);
        CHECK(rec.run.state == State::Paused && rec.resumes == 0 && !rec.pausedForPlayer && rec.given.empty());
    }
    // ... a stranger joining takes the items too, under the join pause alone (one pause event, the old behaviour).
    {
        Rec rec = NewRun();
        rec.given = {2};
        World w;
        w.givenItems = true;
        w.members = {Stranger()};
        Tick(rec, w);
        CHECK(rec.given.empty() && rec.events.size() == 1 && rec.events[0] == "pause why=player-in-group");
    }

    // A run paused for something else (a GM pause, a hold) is never resumed by the join scan, whoever is in the party.
    {
        Rec rec = NewRun();
        rec.run.state = State::Paused;
        rec.run.note = "paused by Celena";
        World w;
        w.members = {Binder()};
        Tick(rec, w);
        w.members = {};
        Tick(rec, w);
        CHECK(rec.run.state == State::Paused && rec.resumes == 0 && rec.run.note == "paused by Celena");
    }
}

int main()
{
    TestJudge();
    TestTick();
    std::printf("%s checks=%d failures=%d\n", g_fail ? "RESULT: FAIL" : "RESULT: PASS", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
