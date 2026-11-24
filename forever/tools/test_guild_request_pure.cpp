// Pure tests for the join-by-whisper request rules (TbHostGuildRequestPure.h, TBF #30).
// Build & run:
//   g++ -std=c++17 -I. -Iforever/src forever/tools/test_guild_request_pure.cpp -o /tmp/test_guild_request_pure && /tmp/test_guild_request_pure
#include "host/TbHostGuildJoinPure.h"
#include "host/TbHostGuildRequestPure.h"

#include <cassert>
#include <cstring>
#include <string>

using namespace tbhost::guildjoin;

namespace
{
// Every check passed: a request from a guildless same-side player to a bot-run guild that has room and an inviter.
RequestFacts Ready()
{
    RequestFacts facts;
    facts.featureOn = true;
    facts.isRequest = true;
    facts.botInGuild = true;
    facts.guildBotRun = true;
    facts.sameTeam = true;
    facts.memberCount = 10;
    facts.inviterFound = true;
    return facts;
}

void RejectsOrdinaryChat()
{
    for (char const* line : { "", " ", "hello", "guild invite", "guild invite Bob", "can i join your raid",
                              "can i join your guild now", "invite me to your guild tomorrow", "ginv b", "inv",
                              "invite", "guild", "can i join you?", "invite me to the raid" })
        assert(!IsJoinRequest(line));

    // The owner's management verbs are never requests (the owner path stays the only answer to them).
    for (char const* line : { "guild invite", "guild invite Bob", "guild join", "guild leave", "guild promote Bob",
                              "guild demote Bob", "guild remove Bob", "guild leader Bob" })
    {
        assert(ParseGuildWhisper(line).command != Command::None);
        assert(!IsJoinRequest(line));
    }

    // A whole line only: a request with words around it is chatter.
    assert(!IsJoinRequest("please ginv"));
    assert(!IsJoinRequest("can i join your guild please now"));
}

void RecognisesPhrases()
{
    // The ten phrases, whole line.
    for (char const* line : { "ginv", "ginvite", "guild inv", "can i join", "can i join your guild",
                              "can i join the guild", "invite me", "invite me to your guild",
                              "invite me to the guild", "inv me to guild" })
        assert(IsJoinRequest(line));

    // Case, spacing, trailing marks and a trailing please/pls.
    assert(IsJoinRequest("GINV"));
    assert(IsJoinRequest("  Ginv?  "));
    assert(IsJoinRequest("Ginvite!"));
    assert(IsJoinRequest("Guild   Inv"));
    assert(IsJoinRequest("Can I Join Your Guild?"));
    assert(IsJoinRequest("invite me."));
    assert(IsJoinRequest("Invite Me To The Guild?!"));
    assert(IsJoinRequest("invite me please"));
    assert(IsJoinRequest("invite me pls"));
    assert(IsJoinRequest("invite me to your guild please?"));
    assert(IsJoinRequest("invite me to your guild pls!"));
    assert(IsJoinRequest("can I join the guild PLEASE."));
    assert(IsJoinRequest("inv me to guild pls"));
}

void VerdictOrder()
{
    assert(DecideRequest(Ready()) == RequestVerdict::Invite);

    // Off, or not a phrase: not ours, the line goes on to the inbox.
    {
        RequestFacts facts = Ready();
        facts.featureOn = false;
        assert(DecideRequest(facts) == RequestVerdict::NotHandled);
    }
    {
        RequestFacts facts = Ready();
        facts.isRequest = false;
        assert(DecideRequest(facts) == RequestVerdict::NotHandled);
    }

    // Rate limited: handled, silent, whatever else the facts say.
    {
        RequestFacts facts = Ready();
        facts.rateLimited = true;
        facts.botInGuild = false;
        assert(DecideRequest(facts) == RequestVerdict::Silent);
    }

    // The bot itself.
    {
        RequestFacts facts = Ready();
        facts.botInGuild = false;
        facts.guildBotRun = false;
        facts.askerInGuild = true;
        facts.memberCount = GuildMemberLimit;
        facts.inviterFound = false;
        assert(DecideRequest(facts) == RequestVerdict::NotInGuild);
    }

    // A guild led by a player: refused, and that beats every later check.
    {
        RequestFacts facts = Ready();
        facts.guildBotRun = false;
        facts.askerInGuild = true;
        facts.sameTeam = false;
        facts.memberCount = GuildMemberLimit;
        facts.inviterFound = false;
        assert(DecideRequest(facts) == RequestVerdict::NotBotRun);
    }
}

void AlreadyInGuildBeatsEverythingButBotRun()
{
    RequestFacts facts = Ready();
    facts.askerInGuild = true;
    facts.sameTeam = false;
    facts.memberCount = GuildMemberLimit;
    facts.inviterFound = false;
    assert(DecideRequest(facts) == RequestVerdict::AlreadyInGuild);

    // Only the bot-run test sits above it.
    facts.guildBotRun = false;
    assert(DecideRequest(facts) == RequestVerdict::NotBotRun);
}

void NonBotRunGuildRefused()
{
    RequestFacts facts = Ready();
    facts.guildBotRun = false;
    assert(DecideRequest(facts) == RequestVerdict::NotBotRun);
}

void WrongFactionUnlessTwoSide()
{
    {
        RequestFacts facts = Ready();
        facts.sameTeam = false;
        assert(DecideRequest(facts) == RequestVerdict::WrongFaction);
    }
    {
        RequestFacts facts = Ready();
        facts.sameTeam = false;
        facts.twoSideGuilds = true;
        assert(DecideRequest(facts) == RequestVerdict::Invite);
    }
    // Facetion sits below already-in-guild and above the member limit.
    {
        RequestFacts facts = Ready();
        facts.sameTeam = false;
        facts.memberCount = GuildMemberLimit;
        assert(DecideRequest(facts) == RequestVerdict::WrongFaction);
    }
}

void FullAtLimit()
{
    {
        RequestFacts facts = Ready();
        facts.memberCount = GuildMemberLimit - 1;
        assert(DecideRequest(facts) == RequestVerdict::Invite);
    }
    {
        RequestFacts facts = Ready();
        facts.memberCount = GuildMemberLimit;
        assert(DecideRequest(facts) == RequestVerdict::Full);
    }
    {
        RequestFacts facts = Ready();
        facts.memberCount = GuildMemberLimit + 1;
        assert(DecideRequest(facts) == RequestVerdict::Full);
    }
}

void NoOfficer()
{
    RequestFacts facts = Ready();
    facts.inviterFound = false;
    assert(DecideRequest(facts) == RequestVerdict::NoOfficer);

    // A full guild is answered as full, not as an officer problem.
    facts.memberCount = GuildMemberLimit;
    assert(DecideRequest(facts) == RequestVerdict::Full);
}

void CooldownSilent()
{
    // Never asked: passes.
    assert(RequestCooldownPassed(0, 0));
    assert(RequestCooldownPassed(0, 12345));

    // 20 s, not 19 999 ms.
    assert(!RequestCooldownPassed(1000, 1000 + 19999));
    assert(RequestCooldownPassed(1000, 1000 + 20000));
    assert(RequestCooldownPassed(1000, 1000 + 20001));

    // The counter wraps: 20 000 ms after 0xFFFFF000 is 0x00003E20.
    assert(!RequestCooldownPassed(0xFFFFF000u, 0x00003E1Fu));
    assert(RequestCooldownPassed(0xFFFFF000u, 0x00003E20u));
    // A stamp from the far future of a wrapped counter is old, not new.
    assert(RequestCooldownPassed(0xFFFFF000u, 0x00000000u) == false);
}

void Codes()
{
    assert(std::strcmp(RequestCode(RequestVerdict::Invite), "invited") == 0);
    assert(std::strcmp(RequestCode(RequestVerdict::NotInGuild), "not-in-guild") == 0);
    assert(std::strcmp(RequestCode(RequestVerdict::NotBotRun), "not-bot-run") == 0);
    assert(std::strcmp(RequestCode(RequestVerdict::AlreadyInGuild), "already-in-guild") == 0);
    assert(std::strcmp(RequestCode(RequestVerdict::WrongFaction), "wrong-faction") == 0);
    assert(std::strcmp(RequestCode(RequestVerdict::Full), "full") == 0);
    assert(std::strcmp(RequestCode(RequestVerdict::NoOfficer), "no-officer") == 0);
    assert(std::strcmp(RequestCode(RequestVerdict::Silent), "silent") == 0);
    assert(std::strcmp(RequestCode(RequestVerdict::NotHandled), "not-handled") == 0);
    for (RequestVerdict verdict : { RequestVerdict::NotHandled, RequestVerdict::Silent, RequestVerdict::NotInGuild,
                                    RequestVerdict::NotBotRun, RequestVerdict::AlreadyInGuild,
                                    RequestVerdict::WrongFaction, RequestVerdict::Full, RequestVerdict::NoOfficer,
                                    RequestVerdict::Invite })
        assert(RequestCode(verdict) && RequestCode(verdict)[0] != '\0');
}
} // namespace

int main()
{
    RejectsOrdinaryChat();
    RecognisesPhrases();
    VerdictOrder();
    AlreadyInGuildBeatsEverythingButBotRun();
    NonBotRunGuildRefused();
    WrongFactionUnlessTwoSide();
    FullAtLimit();
    NoOfficer();
    CooldownSilent();
    Codes();
    return 0;
}
