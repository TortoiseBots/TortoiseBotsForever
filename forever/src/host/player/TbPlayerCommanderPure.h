// The player commander rule (TBF #300, round R1: `.bot commander bind|unbind|status`): which bots one binding may take,
// in which shape, and which refusal is answered first. Plain data and the standard library only; tested standalone by
// forever/tools/test_player_commander.cpp. The host half that reads the live objects is TbPlayerCommander.cpp.
//
// One bind is judged in a fixed order (the refusals below), so a player gets the reason that matters first: a typed word
// beats a switch, the switch beats the world, and the caller's own binding beats the party it points at.
#pragma once

#include "host/player/TbPlayerAuthPure.h"
#include "runtime/RemoteCommanderPolicy.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace TortoiseBots
{
namespace player
{
namespace cmdr
{
namespace RC = ::TortoiseBots::RemoteCommander;

// A commanded party is a party: five characters; the Remote shape needs the lead and at least one more.
constexpr std::size_t kMaxParty = RC::kMaxGroupSize;
constexpr std::size_t kMinRemoteParty = 2;

// BindRefusal::NotOwned and BindRefusal::Foreign are the two answers whose code and text come from the member that caused
// them; every other value has one fixed word.
enum class BindRefusal : uint8_t
{
    None,
    Usage,
    Unsupported,
    Disabled,
    Battleground,
    AlreadyBound,
    NotFound,
    NotABot,
    NotGrouped,
    Raid,
    InParty,
    NotInParty,
    NotLeader,
    PlayerInParty,
    UnnamedBot,
    NotOwned,
    HireEnding,
    HireOutOfParty,
    Foreign,
};

// One bot the bind would take under command, the lead first. `verdict` is player::Decide's answer for the caller's owner
// tier; `hireOfCaller` says the hire ledger records the caller as this bot's hirer (a hire account is not the caller's
// Battle.net account, so Decide answers not-yours for it; the in-party shape is the only one that takes a hire);
// `pendingDismissal` says that hire's end is already queued (it was removed from its group and has not been deleted yet);
// `foreign` is h3::CheckBotAccess refusing the bot (another commander binds it, or another player leads its party), with
// the code that check answered.
struct Member
{
    std::string name;
    Verdict verdict = Verdict::Allowed;
    bool hireOfCaller = false;
    bool pendingDismissal = false;
    bool foreign = false;
    std::string foreignCode;
};

struct BindFacts
{
    RC::FeatureGates gates;
    bool inPartyWord = false;                  // the trailing `inparty`
    bool raidWord = false;                     // the trailing `raid`
    std::string leadName;
    std::size_t nameCount = 0;                 // the lead plus every named bot
    bool callerInBg = false;
    bool leadFound = false;
    bool leadIsBot = false;
    bool leadInBg = false;
    bool leadGrouped = false;
    bool leadLeadsParty = false;
    bool partyIsRaid = false;
    std::size_t partySize = 0;
    bool callerInLeadParty = false;
    bool callerLeadsParty = false;
    bool otherPlayerInRemoteParty = false;     // a real player other than the caller (a Remote party has no caller in it)
    bool unnamedBotInParty = false;            // InParty: a bot of the party the bind did not name
    std::string namedNotInParty;               // the first named bot that is not in the lead's party
    bool callerAlreadyBound = false;
    std::vector<Member> members;               // the lead first; host bots only
};

struct BindDecision
{
    BindRefusal refusal = BindRefusal::None;
    std::string code;   // "" when bound
    std::string text;   // player words, never an account
    std::string name;   // the bot a member refusal is about, else ""
};

// A member passes the owner row when Decide allows it, or when the caller hired it: the recorded hirer is the caller, so
// the binding takes the companion as it takes an owned character. Only the not-yours row is covered; an in-run or non-bot
// hire keeps Decide's own refusal.
inline bool MemberOwned(Member const& member)
{
    if (member.verdict == Verdict::Allowed)
        return true;
    return member.hireOfCaller && member.verdict == Verdict::NotYours;
}

// The first member the owner rule refuses, the lead included.
inline Member const* FirstNotOwned(BindFacts const& facts)
{
    for (std::size_t i = 0; i < facts.members.size(); ++i)
        if (!MemberOwned(facts.members[i]))
            return &facts.members[i];
    return nullptr;
}

// The first companion the caller hired whose end is already queued: it was removed from its group (kicked, regrouped after a
// removal) and the dismissal drain, which re-reads the hire record rather than the group, deletes it on a later tick whatever
// party it stands in then. A bind taken now would be followed by that deletion, so it is refused in both shapes.
inline Member const* FirstEndingHire(BindFacts const& facts)
{
    for (std::size_t i = 0; i < facts.members.size(); ++i)
        if (facts.members[i].hireOfCaller && facts.members[i].pendingDismissal)
            return &facts.members[i];
    return nullptr;
}

// The first companion the caller hired in a Remote bind. A Remote party is made by leaving the lead's party, and the hire
// lifecycle reads that departure as a dismissal (the companion is logged off and its character deleted), so a hire is taken
// only in the in-party shape, where the caller stays in the party.
inline Member const* FirstHireOutOfParty(BindFacts const& facts)
{
    if (facts.inPartyWord)
        return nullptr;
    for (std::size_t i = 0; i < facts.members.size(); ++i)
        if (facts.members[i].hireOfCaller)
            return &facts.members[i];
    return nullptr;
}

// The first member the ownership guard refuses (another commander's bot, or another player's party).
inline Member const* FirstForeign(BindFacts const& facts)
{
    for (std::size_t i = 0; i < facts.members.size(); ++i)
        if (facts.members[i].foreign)
            return &facts.members[i];
    return nullptr;
}

// Every member, the lead included, passes the owner tier.
inline bool OwnerOfAll(BindFacts const& facts)
{
    return FirstNotOwned(facts) == nullptr;
}

inline std::string MemberRefusalText(Member const& member)
{
    switch (member.verdict)
    {
        case Verdict::Allowed: break;
        case Verdict::NotABot: return member.name + " is not a bot of this server.";
        case Verdict::NotYours: return member.name + " is not one of your characters.";
        case Verdict::InRun:
            return member.name + " is in a running dungeon run (a GameMaster pauses it with .tb run pause).";
    }
    return std::string();
}

// The bind's decision: the FIRST refusal in the order the notes file and the docs list, with its code and text.
inline BindDecision JudgeBind(BindFacts const& facts)
{
    auto fixed = [](BindRefusal refusal, char const* code, std::string text)
    {
        BindDecision decision;
        decision.refusal = refusal;
        decision.code = code;
        decision.text = std::move(text);
        return decision;
    };

    if (facts.nameCount == 0 || facts.nameCount > kMaxParty)
        return fixed(BindRefusal::Usage, "usage", ".bot commander bind <LeadBot> [<Bot> ...] [inparty]");
    if (facts.raidWord)
        return fixed(BindRefusal::Unsupported, "unsupported",
            "raid binds are not ported; a GameMaster uses .tb master and .tb layout");
    RC::BindingKind const kind = facts.inPartyWord ? RC::BindingKind::InParty : RC::BindingKind::Remote;
    if (!RC::BindingKindEnabled(kind, facts.gates))
        return fixed(BindRefusal::Disabled, "disabled", facts.inPartyWord
            ? "In-party bindings are off (AiPlayerbot.RemoteCommander = 0 and AiPlayerbot.DungeonSelfClear = 0)."
            : "The remote commander is off (AiPlayerbot.RemoteCommander = 0).");
    if (facts.callerInBg || facts.leadInBg)
        return fixed(BindRefusal::Battleground, "battleground", "A commander binding is not made in a battleground or arena.");
    if (facts.callerAlreadyBound)
        return fixed(BindRefusal::AlreadyBound, "already-bound",
            "You already command a group. Use .bot commander unbind first.");
    if (!facts.leadFound)
        return fixed(BindRefusal::NotFound, "not-found", facts.leadName + " is not in the world.");
    if (!facts.leadIsBot)
        return fixed(BindRefusal::NotABot, "not-a-bot", facts.leadName + " is not a bot of this server.");
    if (!facts.leadGrouped)
        return fixed(BindRefusal::NotGrouped, "not-grouped", facts.leadName + " is not in a party.");
    if (!facts.inPartyWord && facts.partySize < kMinRemoteParty)
        return fixed(BindRefusal::NotGrouped, "not-grouped",
            facts.leadName + " leads a party of one; invite the bots it commands first.");
    if (facts.partyIsRaid || facts.partySize > kMaxParty)
        return fixed(BindRefusal::Raid, "raid",
            "The lead bot's party is a raid, or holds more than five characters; a commanded party is two to five.");
    if (!facts.inPartyWord && facts.callerInLeadParty)
        return fixed(BindRefusal::InParty, "in-party",
            "You are in the lead bot's party. Add inparty, or leave the party first.");
    if (facts.inPartyWord && !facts.callerInLeadParty)
        return fixed(BindRefusal::NotInParty, "not-in-party",
            "With inparty you and the lead bot must be in the same party: invite it first.");
    if (!facts.namedNotInParty.empty())
        return fixed(BindRefusal::NotInParty, "not-in-party", facts.namedNotInParty + " is not in the lead bot's party.");
    if (facts.inPartyWord ? !facts.callerLeadsParty : !facts.leadLeadsParty)
        return fixed(BindRefusal::NotLeader, "not-leader", facts.inPartyWord
            ? "With inparty you must lead the party."
            : facts.leadName + " does not lead its party.");
    if (!facts.inPartyWord && facts.otherPlayerInRemoteParty)
        return fixed(BindRefusal::PlayerInParty, "player-in-party",
            "The lead bot's party holds another player; a commanded party is bots only (add inparty to command your own).");
    if (facts.inPartyWord && facts.unnamedBotInParty)
        return fixed(BindRefusal::UnnamedBot, "unnamed-bot",
            "Your party holds a bot you did not name. Name every bot of the party.");
    if (Member const* member = FirstNotOwned(facts))
    {
        BindDecision decision;
        decision.refusal = BindRefusal::NotOwned;
        decision.code = CodeOf(member->verdict);
        decision.text = MemberRefusalText(*member);
        decision.name = member->name;
        return decision;
    }
    if (Member const* member = FirstEndingHire(facts))
    {
        BindDecision decision;
        decision.refusal = BindRefusal::HireEnding;
        decision.code = "hire-ending";
        decision.text = member->name + " is a companion you hired that is already ending: it is being dismissed and deleted, so it cannot be bound.";
        decision.name = member->name;
        return decision;
    }
    if (Member const* member = FirstHireOutOfParty(facts))
    {
        BindDecision decision;
        decision.refusal = BindRefusal::HireOutOfParty;
        decision.code = "hire-in-party";
        decision.text = member->name + " is a companion you hired: bind it with inparty, because leaving its party ends the hire.";
        decision.name = member->name;
        return decision;
    }
    if (Member const* member = FirstForeign(facts))
    {
        BindDecision decision;
        decision.refusal = BindRefusal::Foreign;
        decision.code = member->foreignCode.empty() ? "foreign-bot" : member->foreignCode;
        decision.text = member->name + " is already bound to another commander.";
        decision.name = member->name;
        return decision;
    }
    return BindDecision{};
}

inline BindRefusal DecideBind(BindFacts const& facts)
{
    return JudgeBind(facts).refusal;
}

// What the unbind's hold order really did: queued for the lead, refused by its engine (`stayCode`/`stayDetail` are h3::QueueOrder's answer), no lead
// in the world to reach, or a lead that does not answer the caller's command any more (another commander holds it, or its binding entry had lapsed), so
// no stay may be queued under it. The binding is gone either way, so a second unbind answers not-bound and retries nothing: a hold that did not happen
// says so, and names the command that still does (`.bot stay <Lead>`, a player's own single-bot order).
enum class StayOutcome : uint8_t
{
    Queued,
    Refused,
    NoLead,
    Elsewhere,
};

struct UnbindFacts
{
    std::string leadName;
    std::size_t released = 0;   // every bot the release took: the saved record's and h3's, offline or gone from the party included
    StayOutcome stay = StayOutcome::Queued;
    std::string stayCode;
    std::string stayDetail;
    bool rowKept = false;       // the stored row's DELETE did not land: the binding may come back after a restart, so the answer is not a success
};

// The sentence an incomplete release answers with (the human line and the wire ERR read the same words). The delete either failed or could
// not be confirmed by the database: both mean the saved row may still be there, so the answer never claims the binding is gone for good.
inline std::string UnbindKeptText()
{
    return "the release ended the binding, but the saved row's delete is not confirmed (the delete failed or the database did not answer): it is retried, and a restart before it lands could restore the binding";
}

inline std::vector<std::string> UnbindLines(UnbindFacts const& facts)
{
    std::string const lead = facts.leadName.empty() ? std::string("the lead bot") : facts.leadName;
    std::string const release = "TortoiseBots: commander unbind: you no longer command " + lead + "'s group";
    std::vector<std::string> lines;
    switch (facts.stay)
    {
        case StayOutcome::Queued:
            // "ok" is only for a release nothing can undo: a kept row makes the answer incomplete, and its own line says why.
            lines.push_back("TortoiseBots: commander unbind: " + std::string(facts.rowKept ? "" : "ok ") + "you no longer command " + lead +
                "'s group; it holds where it stands");
            break;
        case StayOutcome::Refused:
        {
            std::string text = release + "; the stay order was refused (" +
                (facts.stayCode.empty() ? std::string("refused") : facts.stayCode) +
                (facts.stayDetail.empty() ? std::string() : ": " + facts.stayDetail) + "). Use .bot stay " + lead + " to hold it";
            lines.push_back(std::move(text));
            break;
        }
        case StayOutcome::NoLead:
            lines.push_back(release + "; " + lead + " is not in the world, so the hold order could not be given");
            break;
        case StayOutcome::Elsewhere:
            lines.push_back(release + "; no hold order was given: " + lead +
                " is not under your command any more (another commander holds it, or the engine had already let it go)");
            break;
    }
    if (facts.rowKept)
        lines.push_back("TortoiseBots: commander unbind: incomplete: " + UnbindKeptText());
    return lines;
}
}
}
}
