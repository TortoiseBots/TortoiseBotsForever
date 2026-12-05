// Which real players a bot-led run carries in its party. Plain data in, plain data out: no core type, so
// forever/tools/test_run_party_players.cpp runs it standalone.
//
// A bot-led run is for bots, with one exception: the player whose binding leads the run (the lead bot's own commander is that real player; a chain
// through another bot, a GM's setup, is not followed). He may be in the party and the run never orders him. Nothing else changes that:
//   - the rule reads only the binding (the lead bot's commander) and the party (who each real member is, and where he is), never a name or a level;
//   - any other real player in the party is a stranger: a start refuses him and a running run pauses until he leaves (`player-in-group`), whether
//     he is in the world, between maps or logged out (his slot stays in the party until he leaves it); a slot out of the world keeps the start's
//     old `not-bot` refusal with its `.tb ungroup` way out (a logged-out bot reads the same);
//   - a run with no player commander (a server-owned crew, or a bot as commander) has no binding player: every real player is a stranger, with the
//     words it always had;
//   - the binding player out of the world (a loading screen: an instance exit, a spirit release, a hearthstone; or logged out) is no pause: the run
//     reads him as a player off the plan's map, so the policy holds a pull or a boss for him and lets plain walks go on (PlayerHoldNote), and nothing
//     the run counts (deaths, wipes, regroups, fruitless fights) is reset by it. A start with him out of the world is refused `player-away`;
//   - the run is his binding's: once his binding ends while he was in the party (his logout past the grace, a release, the lead bot gone with him),
//     the run ends with it.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace TortoiseBots
{
namespace run
{
namespace partyplayers
{
// The lead bot's commander (h3::CommanderGuid), as the rule needs it.
struct LeadCommander
{
    bool set = false;   // the lead bot has a commander
    bool bot = false;   // that commander is itself a bot (a bot-commanded crew is server-owned)
};

enum class Presence : uint8_t
{
    InWorld,        // in the world (alive, dead or a ghost: the policy's player rules take him from here)
    BetweenMaps,    // his character is loaded but out of the world: a loading screen
    LoggedOut,      // no character loaded: only his slot in the party is left
};

// One party slot that is no live host bot.
struct Member
{
    std::string name;
    bool isBindingPlayer = false;   // his guid is the lead bot's commander
    Presence presence = Presence::InWorld;
};

// A player-bound run: the lead bot's commander is a real player. Nothing about where he is.
inline bool PlayerBound(LeadCommander const& commander)
{
    return commander.set && !commander.bot;
}

enum class Verdict : uint8_t
{
    Carried,    // the binding player in the world: the run goes on with him
    Away,       // the binding player out of the world: no pause, the policy holds pulls and bosses for him as a player off the map
    Stranger,   // anyone else: refused at the start, the run paused until he leaves (player-in-group)
};

inline Verdict Judge(LeadCommander const& commander, Member const& member)
{
    if (!PlayerBound(commander) || !member.isBindingPlayer)
        return Verdict::Stranger;
    return member.presence == Presence::InWorld ? Verdict::Carried : Verdict::Away;
}

// The party as a whole: the first stranger, else the binding player (Away or Carried), else Carried with nobody named.
struct PartyVerdict
{
    Verdict verdict = Verdict::Carried;
    Member member;              // the slot the verdict names (empty name for a party of live bots)
    std::string bindingPlayer;  // the binding player's name when he is in the party, whatever the verdict
};

inline PartyVerdict JudgeParty(LeadCommander const& commander, std::vector<Member> const& members)
{
    PartyVerdict out;
    bool pausing = false;
    for (Member const& member : members)
    {
        Verdict const v = Judge(commander, member);
        if (v == Verdict::Carried || v == Verdict::Away)
        {
            out.bindingPlayer = member.name;
            if (!pausing)
            {
                out.verdict = v;
                out.member = member;
            }
        }
        else if (!pausing)
        {
            pausing = true;
            out.verdict = v;
            out.member = member;
        }
    }
    return out;
}

// The run pauses for its party (the tick's join scan, SystemRun::DecideJoinStep's realPlayerInGroup). The binding player away is no pause.
inline bool Waits(PartyVerdict const& party)
{
    return party.verdict == Verdict::Stranger;
}

// The join pause's code: one word for every member it waits for, so a change of cause under the pause never needs a new event.
constexpr char const* kJoinPauseCode = "player-in-group";

inline char const* PresenceText(Presence presence)
{
    switch (presence)
    {
        case Presence::InWorld: return "in the world";
        case Presence::BetweenMaps: return "between maps (a loading screen)";
        case Presence::LoggedOut: return "logged out";
    }
    return "";
}

// Why the run waits, for a player-bound run's pause note and a refused `.bot run resume` ("" when it does not wait). A server-owned run keeps its old
// words (the tick's note is SystemRun::kPlayerJoinedNote, the resume refusal this text).
inline std::string WaitNote(LeadCommander const& commander, PartyVerdict const& party)
{
    std::string const& name = party.member.name;
    if (!Waits(party))
        return std::string();
    if (!PlayerBound(commander))
        return name + " is in the group: the run waits until the group is bots only again";
    if (party.member.presence != Presence::InWorld)
        return name + " is in the group and not in the world (a player who is not the binding's, or a bot left offline by an old group: `.tb ungroup " +
            name + "` it once it is online): the run waits until the group holds only its bots and its binding player";
    return name + " is in the group and is not the player whose binding leads this run: the run waits until he leaves the group";
}

// A start's refusal for one slot: its code ("" when the start may go on with it) and its text. Any slot out of the world that is not the binding
// player keeps the old `not-bot` words (the old check order: out of the world first); a server-owned run's player in the world keeps its old
// `player-in-group` words.
struct StartVerdict
{
    char const* code = "";
    std::string detail;
};

inline StartVerdict StartRefusal(LeadCommander const& commander, Member const& member)
{
    Verdict const v = Judge(commander, member);
    std::string const& name = member.name;
    if (v == Verdict::Carried)
        return {};
    if (v == Verdict::Away)
        return {"player-away", name + " is " + PresenceText(member.presence) + ": start the run once he is in the leader's instance"};
    if (member.presence != Presence::InWorld)
        return {"not-bot", name + " is not in the world (an offline member left by an old group keeps the run from starting: `.tb ungroup " + name +
            "` it once it is online, then form the party again)"};
    if (!PlayerBound(commander))
        return {"player-in-group", name + " is not a host bot: a run is for bots only"};
    return {"player-in-group", name + " is not the player whose binding leads this run: only that player may be in a bot-led run's party"};
}

// ---- the tick around the verdict ----

// The run's binding ended under it: the run started on a player's binding, that player was in the party when it was last read, and the lead bot's
// commander is no longer him (his logout past the grace, a release, the lead bot logged out with its owner). The run ends: it was his.
inline bool BindingEnded(bool startedOnBinding, bool bindingPlayerInParty, bool stillHisBinding)
{
    return startedOnBinding && bindingPlayerInParty && !stillHisBinding;
}

inline std::string BindingEndedNote(std::string const& player)
{
    return "the binding of " + player + " ended (a logout past the grace, a release, or the lead bot left with him): the run was his and ends with it";
}

// The binding player in the party and the run's items taken back for him this tick (RunItemNeed::DecideGiveTick rule 4, its pauseForPlayer): with no
// join pause to cover it the run pauses, as a joined player always paused it, and waits for `.bot run resume`.
inline bool PausesForTakenItems(bool itemsTakenForPlayer, bool joinPause, bool running)
{
    return itemsTakenForPlayer && !joinPause && running;
}

inline std::string TakenItemsNote(std::string const& player, std::string const& warn)
{
    return "the run took back the items it gave its bots: " + player + " is in the party and AiPlayerbot.DungeonRunBotKeysForPlayers is 0" +
        (warn.empty() ? std::string() : " (" + warn + ")") + "; .bot run resume goes on without them (his own key or Lockpicking opens the door)";
}
}
}
}
