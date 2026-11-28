// Standalone test of the core-free rate limits, crowd-control rules and wipe test of the raid chat calls:
// forever/src/host/TbRaidChatPure.h.
//
//   g++ -std=c++17 -O1 -Wall -Wextra -I. -Iforever/src forever/tools/test_raid_chat_pure.cpp -o /tmp/test_raid_chat_pure && /tmp/test_raid_chat_pure

#include "host/TbRaidChatPure.h"

#include <cstdint>
#include <cstdio>
#include <string>

namespace pure = TortoiseBots::raidchat::pure;

static int g_checks = 0;
static int g_fail = 0;

#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_fail; std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond); } } while (0)

// The spec's failing case first: a bot says one line per 8 s, whatever the subject.
static void SecondBombCallInsideBotGapIsDropped()
{
    pure::BotLog bot;
    pure::GroupLog group;
    pure::Limits const l;
    CHECK(pure::Check(bot, group, pure::Event::Bomb, 111, 0, l) == pure::Verdict::Send);
    pure::Record(bot, group, pure::Event::Bomb, 111, 0, l);
    CHECK(pure::Check(bot, group, pure::Event::Bomb, 222, 5000, l) == pure::Verdict::BotGap);
    CHECK(pure::Check(bot, group, pure::Event::Bomb, 222, 9000, l) == pure::Verdict::Send);
}

// A bomb and a charm are time-critical: they skip the group gap, and everything else still applies.
static void BombBypassesGroupGap()
{
    pure::Limits const l;
    pure::BotLog botA;
    pure::BotLog botB;
    pure::BotLog botC;
    pure::GroupLog group;
    CHECK(pure::Check(botA, group, pure::Event::Bomb, 111, 0, l) == pure::Verdict::Send);
    pure::Record(botA, group, pure::Event::Bomb, 111, 0, l);
    CHECK(pure::Check(botB, group, pure::Event::Bomb, 222, 1000, l) == pure::Verdict::Send);
    pure::Record(botB, group, pure::Event::Bomb, 222, 1000, l);
    CHECK(pure::Check(botC, group, pure::Event::CcApplied, 333, 1000, l) == pure::Verdict::GroupGap);
}

// Two bots carrying the same bomb are two warnings: the line names the carrier only through its sender ("on me"),
// so group deduplication keys on the carrier; the same carrier and spell twice inside the window stays one event.
static void TwoBombCarriersAreTwoWarnings()
{
    pure::Limits const l;
    pure::BotLog botA;
    pure::BotLog botB;
    pure::BotLog botC;
    pure::GroupLog group;
    CHECK(pure::Check(botA, group, pure::Event::Bomb, 111, 0, l, 101) == pure::Verdict::Send);
    pure::Record(botA, group, pure::Event::Bomb, 111, 0, l, 101);
    CHECK(pure::Check(botB, group, pure::Event::Bomb, 111, 1000, l, 202) == pure::Verdict::Send);
    pure::Record(botB, group, pure::Event::Bomb, 111, 1000, l, 202);
    // the same carrier and spell again inside the window is still one warning
    CHECK(pure::Check(botC, group, pure::Event::Bomb, 111, 2000, l, 101) == pure::Verdict::Dedup);
}

// A queued event only announces in the group and instance where it happened: a bot that changed party on the same
// map, or changed instance, would otherwise warn players who never saw it. A queued event without a group never
// announces, so a cast made while ungrouped cannot become a party line after a later join.
static void QueuedEventStaysInItsGroupAndInstance()
{
    pure::Origin const cast{7, 33, 12};
    CHECK(pure::SameOrigin(cast, pure::Origin{7, 33, 12}));
    CHECK(!pure::SameOrigin(cast, pure::Origin{8, 33, 12}));
    CHECK(!pure::SameOrigin(cast, pure::Origin{7, 34, 12}));
    CHECK(!pure::SameOrigin(cast, pure::Origin{7, 33, 13}));
    CHECK(!pure::SameOrigin(pure::Origin{0, 33, 12}, pure::Origin{7, 33, 12}));
}

// A line reaches a member of the delivery audience only: in the world, a real player, not opted out, and still in
// this group. A player held in a battleground raid keeps an original party reference but is not in that party's
// broadcast, so it must not enable the calls for the members who opted out.
static void OnlyAnAudienceMemberCanEnableTheCalls()
{
    pure::Audience member;
    member.inWorld = true;
    member.activeGroup = true;
    CHECK(pure::CountsAsAudience(member));

    member.bot = true;
    CHECK(!pure::CountsAsAudience(member));
    member.bot = false;

    member.optedOut = true;
    CHECK(!pure::CountsAsAudience(member));
    member.optedOut = false;

    member.activeGroup = false;
    CHECK(!pure::CountsAsAudience(member));

    member.activeGroup = true;
    member.inWorld = false;
    CHECK(!pure::CountsAsAudience(member));
}

static void GroupCapHoldsSixLinesAMinute()
{
    pure::Limits const l;
    pure::GroupLog group;
    pure::BotLog bots[6];
    for (int i = 0; i < 6; ++i)
    {
        std::int64_t const now = i * 10000;
        CHECK(pure::Check(bots[i], group, pure::Event::Bomb, static_cast<std::uint64_t>(100 + i), now, l) == pure::Verdict::Send);
        pure::Record(bots[i], group, pure::Event::Bomb, static_cast<std::uint64_t>(100 + i), now, l);
    }
    pure::BotLog seventh;
    CHECK(pure::Check(seventh, group, pure::Event::CcApplied, 999, 55000, l) == pure::Verdict::GroupCap);
    CHECK(pure::Check(seventh, group, pure::Event::CcApplied, 999, 61000, l) == pure::Verdict::Send);
}

static void SameEventAndSubjectFromAnotherBotIsDeduped()
{
    pure::Limits const l;
    pure::BotLog botA;
    pure::BotLog botB;
    pure::GroupLog group;
    CHECK(pure::Check(botA, group, pure::Event::BossDown, 1234, 0, l) == pure::Verdict::Send);
    pure::Record(botA, group, pure::Event::BossDown, 1234, 0, l);
    CHECK(pure::Check(botB, group, pure::Event::BossDown, 1234, 4000, l) == pure::Verdict::Dedup);
}

static void SameBotSameTargetRepeatsOnlyAfterThirtySeconds()
{
    pure::Limits const l;
    pure::BotLog bot;
    pure::GroupLog group;
    CHECK(pure::Check(bot, group, pure::Event::CcApplied, 777, 0, l) == pure::Verdict::Send);
    pure::Record(bot, group, pure::Event::CcApplied, 777, 0, l);
    CHECK(pure::Check(bot, group, pure::Event::CcApplied, 777, 20000, l) == pure::Verdict::Repeat);
    CHECK(pure::Check(bot, group, pure::Event::CcApplied, 777, 31000, l) == pure::Verdict::Send);
}

static void WipeHasItsOwnTwoMinuteGapCheckedFirst()
{
    pure::Limits const l;
    pure::BotLog bot;
    pure::GroupLog group;
    CHECK(pure::Check(bot, group, pure::Event::Wipe, 33, 0, l) == pure::Verdict::Send);
    pure::Record(bot, group, pure::Event::Wipe, 33, 0, l);
    CHECK(pure::Check(bot, group, pure::Event::Wipe, 33, 5000, l) == pure::Verdict::WipeGap);
    CHECK(pure::Check(bot, group, pure::Event::Wipe, 33, 90000, l) == pure::Verdict::WipeGap);
    CHECK(pure::Check(bot, group, pure::Event::Wipe, 33, 121000, l) == pure::Verdict::Send);
}

static void EventKeysAndGroupGapBypass()
{
    CHECK(std::string(pure::EventKey(pure::Event::Bomb)) == "tb_rc_bomb");
    CHECK(std::string(pure::EventKey(pure::Event::Charmed)) == "tb_rc_charmed");
    CHECK(std::string(pure::EventKey(pure::Event::CcApplied)) == "tb_rc_cc");
    CHECK(std::string(pure::EventKey(pure::Event::CcBroke)) == "tb_rc_cc_broke");
    CHECK(std::string(pure::EventKey(pure::Event::BossDown)) == "tb_rc_boss_down");
    CHECK(std::string(pure::EventKey(pure::Event::Wipe)) == "tb_rc_wipe");
    CHECK(pure::BypassesGroupGap(pure::Event::Bomb));
    CHECK(pure::BypassesGroupGap(pure::Event::Charmed));
    CHECK(!pure::BypassesGroupGap(pure::Event::CcApplied));
    CHECK(!pure::BypassesGroupGap(pure::Event::CcBroke));
    CHECK(!pure::BypassesGroupGap(pure::Event::BossDown));
    CHECK(!pure::BypassesGroupGap(pure::Event::Wipe));
}

static void OnlyPlacementCrowdControlIsCalledOut()
{
    CHECK(pure::IsCalledOutCc(1ull << 17, 0));   // polymorph
    CHECK(pure::IsCalledOutCc(1ull << 18, 0));   // banish
    CHECK(pure::IsCalledOutCc(1ull << 20, 0));   // shackle undead
    CHECK(pure::IsCalledOutCc(1ull << 30, 0));   // sapped
    CHECK(pure::IsCalledOutCc(1ull << 10, 0));   // sleep (hibernate)
    CHECK(!pure::IsCalledOutCc(1ull << 5, 0));   // fear
    CHECK(!pure::IsCalledOutCc(1ull << 12, 0));  // stun
    CHECK(!pure::IsCalledOutCc(1ull << 7, 0));   // root
    CHECK(pure::IsCalledOutCc(0, 30));           // the spell's own mechanic
    CHECK(!pure::IsCalledOutCc(0, 12));
    CHECK(!pure::IsCalledOutCc(0, 0));
}

static void CrowdControlBrokeOnlyWhenItEndedEarly()
{
    CHECK(pure::AuraExpiry(1000, 20000) == 21000);
    CHECK(pure::AuraExpiry(1000, -1) == -1);
    // A 20 s aura due at 20000, gone at 3000 with the target alive and in combat, was broken by damage.
    CHECK(pure::CcBrokeEarly(false, true, true, 3000, 20000));
    CHECK(!pure::CcBrokeEarly(false, true, true, 19000, 20000));
    // Diminishing returns shortened this application to 5 s: the natural end at 5200 is not a break, even though
    // the spell's maximum is 20 s.
    CHECK(!pure::CcBrokeEarly(false, true, true, 5200, 5000));
    CHECK(pure::CcBrokeEarly(false, true, true, 2000, 5000));
    // A refreshed aura moves its expiry out; its natural end is still not a break.
    CHECK(!pure::CcBrokeEarly(false, true, true, 11200, pure::AuraExpiry(6000, 5000)));
    CHECK(!pure::CcBrokeEarly(false, false, true, 3000, 20000));
    CHECK(!pure::CcBrokeEarly(false, true, false, 3000, 20000));
    CHECK(!pure::CcBrokeEarly(false, true, true, 3000, -1));
    CHECK(!pure::CcBrokeEarly(true, true, true, 3000, 20000));
}

static void IconToken()
{
    CHECK(pure::IconToken(-1) == "");
    CHECK(pure::IconToken(0) == "{rt1} ");
    CHECK(pure::IconToken(7) == "{rt8} ");
    CHECK(pure::IconToken(8) == "");
}

static void IsWipe()
{
    CHECK(!pure::IsWipe(0, 0));
    CHECK(!pure::IsWipe(5, 4));
    CHECK(pure::IsWipe(5, 5));
    // The last survivor is a priest in Spirit of Redemption: the body lives, the encounter counts the member lost.
    CHECK(pure::CountsDeadForWipe(false, false));
    CHECK(pure::CountsDeadForWipe(true, true));
    CHECK(!pure::CountsDeadForWipe(true, false));
    std::uint32_t dead = 0;
    ++dead;   // the member died
    if (pure::CountsDeadForWipe(true, true))
        ++dead;   // the last survivor is the priest in Spirit of Redemption
    CHECK(pure::IsWipe(2, dead));
}

static void RecordPrunesItsWindows()
{
    pure::Limits const l;
    pure::BotLog bot;
    pure::GroupLog group;
    std::int64_t now = 0;
    for (int i = 0; i < 200; ++i)
    {
        now = static_cast<std::int64_t>(i) * 3000;
        pure::Record(bot, group, pure::Event::CcApplied, 1, now, l);
    }
    CHECK(group.sent.size() <= 21);
    CHECK(group.sent.size() >= 20);
    for (std::int64_t const t : group.sent)
        CHECK(now - t < pure::kGroupWindowMs);
    CHECK(bot.recent.size() <= 11);
    CHECK(group.recent.size() <= 4);
}

int main()
{
    SecondBombCallInsideBotGapIsDropped();
    BombBypassesGroupGap();
    TwoBombCarriersAreTwoWarnings();
    QueuedEventStaysInItsGroupAndInstance();
    OnlyAnAudienceMemberCanEnableTheCalls();
    GroupCapHoldsSixLinesAMinute();
    SameEventAndSubjectFromAnotherBotIsDeduped();
    SameBotSameTargetRepeatsOnlyAfterThirtySeconds();
    WipeHasItsOwnTwoMinuteGapCheckedFirst();
    EventKeysAndGroupGapBypass();
    OnlyPlacementCrowdControlIsCalledOut();
    CrowdControlBrokeOnlyWhenItEndedEarly();
    IconToken();
    IsWipe();
    RecordPrunesItsWindows();
    if (g_fail)
    {
        std::printf("test_raid_chat_pure: %d checks, %d failed\n", g_checks, g_fail);
        return 1;
    }
    std::printf("test_raid_chat_pure: %d checks passed\n", g_checks);
    return 0;
}
