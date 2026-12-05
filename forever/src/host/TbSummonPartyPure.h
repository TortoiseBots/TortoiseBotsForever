#pragma once

// `.bot summon` into an instance (#842): which party change the summon needs and whether the bot may enter the copy, decided before
// anything is changed. Pure: no core types, tested by forever/tools/test_summon_party.cpp. The live facts are read by
// h4::SummonPartyFactsOf (TbH4.cpp), which both callers use: HandleSummon (TbPlayerCmd.cpp) asks this rule first, so a refusal comes
// before the summon service touches the bot (a raise included), and h4::TeleportBotNextTo asks it again at the commit point.
//
// The core lets a character into an instance only through the party that owns the copy (InstanceMap::CannotEnter, the owning-group
// test), and sends a character that is not in that party back out after 60 s (Player::CheckInstanceValidity). So a summon into an
// instance may need two changes:
//   * join:  the bot, in no party, joins the caller's party, the caller its master (BotMgr::GroupWith, what `.bot invite` does; a
//            party is made for a caller who has none, and Group::Create claims the caller's copy for it);
//   * claim: a copy no party owns is claimed for the caller's party once the teleport started.
//
// No party change is ever undone. Every refusal of the summon is decided here, on the state the join would make (the bot a bound member
// of the caller's party, in the caller's copy): the join's own refusals (BotMgr::JoinParty's) and the core's entry rules for that copy
// (Map::PlayerCannotEnter's, read piece by piece for the copy by BotMgr::ReadCopyEntry). The join is then the last change before
// Player::TeleportTo, and only Player::TeleportTo can still refuse after it; when it does, the bot stays in the caller's party as
// `.bot invite` would have left it (a join is never taken back: the core's leave and disband fire the module's hire and alt hooks and the
// 60 s homebind timer of whoever stands in a dungeon).
//
// A bot in another party is never pulled out of it: that summon is refused `in-other-group`. A copy owned by a party the caller is not in
// is refused `not-in-group`. A summon never turns the caller's party into a raid: a full party (or a full raid) is refused `party-full`.

#include <string>
#include <utility>

namespace TortoiseBots
{
namespace h4
{
struct SummonPartyFacts
{
    bool destInstanceable = false;            // the caller (the landing side) stands in a dungeon or raid copy
    bool botIsGameMaster = false;             // a GM may enter any copy: no party change, no entry rule
    bool callerHasGroup = false;
    bool botHasGroup = false;
    bool botInCallersGroup = false;           // both in the same party or raid (implies callerHasGroup and botHasGroup)
    bool instanceOwned = false;               // the copy has an owning party
    bool instanceOwnedByCallersGroup = false; // ... and it is the caller's party (implies callerHasGroup)

    // The join (BotMgr::JoinParty's own refusals, asked only for a bot that is not in the caller's party yet).
    bool callerLeadsGroup = false;            // the caller leads its party (a caller with no party leads the one the join makes)
    bool callerGroupIsRaid = false;
    unsigned callerGroupMembers = 0;
    bool raidsEnabled = false;                // TortoiseBots.Raid.Enable: the module adds bots to a raid at all
    bool invitePending = false;               // the bot or the caller holds a party invite

    // The entry into the caller's copy, read only when the bot changes map (BotMgr::ReadCopyEntry). Empty code = no objection.
    bool changesMap = false;
    std::string accessCode;                   // Player::Satisfy: level, entry condition, item, quest (`level`, `other`, `difficulty`)
    std::string accessText;
    bool mapNeedsRaidGroup = false;           // a current-expansion raid map without Instance.IgnoreRaid: only a raid group enters
    bool copyFull = false;                    // the copy holds its maximum of players
    std::string lockCode;                     // the bot's instance lock refuses this copy (`locked`)
    std::string lockText;
    bool botFree = false;                     // a free bot (no master): the free-bot map cap counts it while it stays free
    bool freeCapReached = false;              // TortoiseBots.Free.MaxPerMap.* is reached on that map
    std::string freeCapText;
};

struct SummonPartyPlan
{
    std::string code;          // empty = go ahead; else the refusal code
    std::string text;
    bool join = false;         // the bot joins the caller's party (and is bound to it) just before the teleport
    bool intoRaid = false;     // the join adds the bot to the caller's existing raid (never converts a party)
    bool claim = false;        // the caller's party claims the copy once the teleport started
    bool Refused() const { return !code.empty(); }
};

namespace detail
{
inline SummonPartyPlan Refuse(char const* code, std::string text)
{
    SummonPartyPlan plan;
    plan.code = code;
    plan.text = std::move(text);
    return plan;
}
} // namespace detail

inline SummonPartyPlan PlanSummonParty(SummonPartyFacts const& f)
{
    SummonPartyPlan plan;
    if (!f.destInstanceable || f.botIsGameMaster)
        return plan;
    if (f.botHasGroup && !f.botInCallersGroup)
        return detail::Refuse("in-other-group", "the bot is in another party: it must leave that party before it can be summoned into your instance");
    if (f.instanceOwned && !f.instanceOwnedByCallersGroup)
        return detail::Refuse("not-in-group", "the instance you stand in belongs to another party: the core would refuse the bot and send it home");

    bool const join = !f.botInCallersGroup;
    if (join)
    {
        if (f.invitePending)
            return detail::Refuse("not-in-group", "the bot cannot join your party: you or the bot hold a party invite (answer it first)");
        if (f.callerHasGroup && !f.callerLeadsGroup)
            return detail::Refuse("not-in-group", "the bot cannot join your party: you do not lead it");
        if (f.callerHasGroup && f.callerGroupIsRaid && !f.raidsEnabled)
            return detail::Refuse("not-in-group", "the bot cannot join your raid: this server adds no bots to a raid (TortoiseBots.Raid.Enable = 0)");
        if (f.callerHasGroup && !f.callerGroupIsRaid && f.callerGroupMembers >= 5)
            return detail::Refuse("party-full", "your party is full (5); a summon never turns it into a raid");
        if (f.callerHasGroup && f.callerGroupIsRaid && f.callerGroupMembers >= 40)
            return detail::Refuse("party-full", "your raid is full (40)");
    }

    if (f.changesMap)
    {
        // The bot as it will be: in the caller's party (a raid only when the caller's party already is one), bound to the caller when
        // it joins (so no longer free), in the caller's own copy.
        bool const wouldBeRaid = f.callerHasGroup && f.callerGroupIsRaid;
        bool const staysFree = f.botFree && !join;
        if (!f.accessCode.empty())
            return detail::Refuse(f.accessCode.c_str(), f.accessText.empty() ? std::string("refused by the instance's entry rules") : f.accessText);
        if (f.mapNeedsRaidGroup && !wouldBeRaid)
            return detail::Refuse("other", "only a raid group enters this raid, and your party is not one");
        if (f.copyFull)
            return detail::Refuse("full", "your instance holds its maximum of players");
        if (!f.lockCode.empty())
            return detail::Refuse(f.lockCode.c_str(), f.lockText.empty() ? std::string("the bot is saved to another copy of this instance") : f.lockText);
        if (staysFree && f.freeCapReached)
            return detail::Refuse("map-cap", f.freeCapText.empty() ? std::string("that map already holds its cap of free bots") : f.freeCapText);
    }

    plan.join = join;
    plan.intoRaid = join && f.callerHasGroup && f.callerGroupIsRaid;
    plan.claim = !f.instanceOwned;
    return plan;
}
} // namespace h4
} // namespace TortoiseBots
