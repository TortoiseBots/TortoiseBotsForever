// Standalone proof of the `.bot downtime` town-visit rules (host/TbHostDowntimePure.h):
//   g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_downtime_policy.cpp -o /tmp/test_downtime_policy && /tmp/test_downtime_policy
//
// The rules: who may start, the leg order (class trainer, junk vendor, repair) and that a tried leg is
// never picked again, the window and visit caps, the shared junk predicate, and the texts the player sees.
#include "forever/src/host/TbHostDowntimePure.h"

#include <cassert>
#include <iostream>
#include <vector>

using namespace tbhost::downtime;

int main()
{
    int passed = 0;

    // 1. A tried trainer is skipped: a failed walk never loops, and the next needed leg comes up.
    {
        std::vector<Errand> tried;
        assert(NextErrand(tried, true, true, true) == Errand::Trainer);
        tried.push_back(Errand::Trainer);
        assert(NextErrand(tried, true, true, true) == Errand::Vendor);
        tried.push_back(Errand::Vendor);
        assert(NextErrand(tried, true, true, true) == Errand::Repair);
        tried.push_back(Errand::Repair);
        assert(NextErrand(tried, true, true, true) == Errand::None);
        // Still needed but already tried: not picked again.
        assert(NextErrand(tried, true, false, false) == Errand::None);
        ++passed;
    }

    // 2. Order: trainer before vendor before repair, whatever else is needed.
    {
        std::vector<Errand> fresh;
        assert(NextErrand(fresh, false, true, true) == Errand::Vendor);
        assert(NextErrand(fresh, true, false, true) == Errand::Trainer);
        assert(NextErrand(fresh, false, false, true) == Errand::Repair);
        // Nothing needed: no errand.
        assert(NextErrand(fresh, false, false, false) == Errand::None);
        ++passed;
    }

    // 3. An errand is done when its need is gone.
    {
        assert(ErrandDone(Errand::Trainer, false, true, true));
        assert(!ErrandDone(Errand::Trainer, true, false, false));
        assert(ErrandDone(Errand::Vendor, true, false, true));
        assert(!ErrandDone(Errand::Vendor, true, true, true));
        assert(ErrandDone(Errand::Repair, true, true, false));
        assert(!ErrandDone(Errand::Repair, true, true, true));
        assert(ErrandDone(Errand::None, true, true, true));
        ++passed;
    }

    // 4. Start gate: whose bot it is comes first (a dead non-owned party bot is refused for ownership,
    //    not for its health); only an owned alt gets through, and only while its owner stands with it.
    {
        assert(CheckStart(true, false, false, false, true, true) == StartRefusal::NotOwnedAlt);   // not an owned alt
        assert(CheckStart(false, false, false, false, false, true) == StartRefusal::NotOwnedAlt); // dead and not the caller's
        assert(CheckStart(true, false, true, false, false, true) == StartRefusal::NotOwnedAlt);   // hired
        assert(CheckStart(true, false, false, true, false, true) == StartRefusal::NotOwnedAlt);   // pool
        assert(CheckStart(true, true, false, false, true, true) == StartRefusal::Autonomous);
        assert(CheckStart(false, true, false, false, false, true) == StartRefusal::Dead);         // its own dead alt
        assert(CheckStart(true, true, false, false, false, false) == StartRefusal::NotTogether);
        assert(CheckStart(false, true, false, false, false, false) == StartRefusal::Dead);        // death before place
        assert(CheckStart(true, true, false, false, false, true) == StartRefusal::None);
        ++passed;
    }

    // 4b. Together means the same map and, on an instance map, the same instance.
    {
        assert(SamePlace(0, 0, 0, 0));          // Eastern Kingdoms is a map like any other
        assert(!SamePlace(0, 0, 1, 0));         // another map
        assert(!SamePlace(30, 4, 30, 5));       // another instance of the same map
        assert(!SamePlace(30, 4, 31, 4));       // another map with the same instance number
        ++passed;
    }

    // 4c. The arm belongs to its map; map 0 is not "no map", so an errand armed there is stranded elsewhere.
    {
        assert(!ArmStranded(0, 0));
        assert(ArmStranded(0, 1));
        assert(ArmStranded(1, 0));
        assert(ArmStranded(489, 0));
        ++passed;
    }

    // 4d. The end's recall: with the owner elsewhere it goes to the owner; a give-up goes back to the start
    //     only when the walk is the long way round; a finished errand walks home.
    {
        // Owner in an instance the bot is not in (same map, another instance): the bot must be put with it.
        assert(PlanRecall(false, true, 30, 0, 30, 7, 0.0f, kRecallDistanceYd) == Recall::Owner);
        // Owner on another map (the errand must never end with the bot on the wrong one).
        assert(PlanRecall(false, true, 0, 0, 1, 0, 0.0f, kRecallDistanceYd) == Recall::Owner);
        // No owner known and a give-up far from the start: back to the spot the errand started from.
        assert(PlanRecall(true, false, 0, 0, 0, 0, 250.0f, kRecallDistanceYd) == Recall::Start);
        // Far enough is strictly more than the return distance.
        assert(PlanRecall(true, true, 0, 0, 0, 0, kRecallDistanceYd, kRecallDistanceYd) == Recall::None);
        assert(PlanRecall(true, true, 0, 0, 0, 0, kRecallDistanceYd + 1.0f, kRecallDistanceYd) == Recall::Start);
        // A finished errand with the owner beside it walks home; no teleport.
        assert(PlanRecall(false, true, 0, 0, 0, 0, 250.0f, kRecallDistanceYd) == Recall::None);
        ++passed;
    }

    // 4e. The recall's hand-off: only a passing refusal is retried, and the retry is bounded; a final one
    //     and a passed bound each tell the owner the bot could not get back.
    {
        // Either side in combat, a teleport already running, a taxi or an owner who will revive: the retry
        // can clear these.
        assert(TransientRecallRefusal("in-combat"));
        assert(TransientRecallRefusal("teleporting"));
        assert(TransientRecallRefusal("in-flight"));
        assert(TransientRecallRefusal("dead"));
        // The rest are the core's own verdict: retrying changes nothing.
        assert(!TransientRecallRefusal("not-in-group"));
        assert(!TransientRecallRefusal("already-on-map"));
        assert(!TransientRecallRefusal("teleport-refused"));
        assert(!TransientRecallRefusal(""));
        // The bound: an unset deadline never expires; equality already does.
        time_t const start = 2000;
        time_t const deadline = start + kHandoffSeconds;
        assert(!HandoffExpired(deadline, deadline - 1));
        assert(HandoffExpired(deadline, deadline));
        assert(!HandoffExpired(0, start));
        assert(kHandoffSeconds > kHandoffRetrySeconds);
        assert(HandoffWaitingLine("Alty", kNoteBrokeOff) == "Alty broke off its errands and is trying to get back to you.");
        assert(HandoffFailedLine("Alty", kNoteBrokeOff) ==
            "Alty broke off its errands but could not get back to you: it waits where it stopped.");
        ++passed;
    }

    // 4f. A hand-back's owner: only a logout drops it silently; an owner on a portal's loading screen (out of
    //     the world, or between maps) is waited for, and a battleground is no place for the bot.
    {
        assert(OwnerHandoffState(true, true, false, false) == HandoffOwner::Here);
        assert(OwnerHandoffState(true, false, false, false) == HandoffOwner::Loading);   // between maps
        assert(OwnerHandoffState(true, true, true, false) == HandoffOwner::Loading);     // portal still running
        assert(OwnerHandoffState(true, true, false, true) == HandoffOwner::Battleground);
        assert(OwnerHandoffState(true, false, false, true) == HandoffOwner::Battleground);
        assert(OwnerHandoffState(false, false, false, false) == HandoffOwner::Gone);     // logged out
        assert(OwnerHandoffState(false, true, false, false) == HandoffOwner::Gone);
        ++passed;
    }

    // 4g. A teleport that started is not an arrival: the core's worldport acknowledgement can refuse the
    //     instance and send the bot home, so only the landed map and instance confirm the hand-back. A few
    //     refused landings are retried, then the owner hears it failed.
    {
        assert(HandoffArrival(true, 33, 7, 33, 7) == Arrival::InTransit);
        assert(HandoffArrival(true, 1, 0, 33, 7) == Arrival::InTransit);       // still on the old map
        assert(HandoffArrival(false, 33, 7, 33, 7) == Arrival::Arrived);
        assert(HandoffArrival(false, 1, 0, 33, 7) == Arrival::Lost);           // ported home
        assert(HandoffArrival(false, 33, 8, 33, 7) == Arrival::Lost);          // another instance of the map
        assert(HandoffRetryAllowed(0));
        assert(HandoffRetryAllowed(kHandoffLostTries - 1));
        assert(!HandoffRetryAllowed(kHandoffLostTries));
        assert(kHandoffLostTries >= 2);
        assert(HandoffRefusedLine("Alty") == "Alty could not get in where you are and was sent home.");
        ++passed;
    }

    // 4h. An end an accepted order caused is reported as the order taking the bot, never as a return that the
    //     order dropped; the two hand-back policies are distinct.
    {
        assert(HandBack::ToOwner != HandBack::ToOrder);
        assert(OrderEndLine("Alty", kNoteBrokeOff) == "Alty broke off its errands for your order.");
        assert(OrderEndLine("Alty", kNoteBrokeOff).find("on its way back") == std::string::npos);
        assert(HandoffWaitingLine("Alty", kNoteBrokeOff).find("trying to get back") != std::string::npos);
        ++passed;
    }

    // 5. Window cap: expired at exactly the cap, not a second before.
    {
        time_t const start = 1000;
        assert(!WindowExpired(start, start + 15 * 60 - 1, 15 * 60));
        assert(WindowExpired(start, start + 15 * 60, 15 * 60));
        assert(WindowExpired(start, start + 60 * 60, 15 * 60));
        assert(WindowExpired(start, start, 0));
        ++passed;
    }

    // 6. Visit cap: an unset deadline is not expired; equality is.
    {
        assert(!VisitExpired(0, 5000));
        assert(!VisitExpired(5000, 4999));
        assert(VisitExpired(5000, 5000));
        ++passed;
    }

    // 7. Junk: bag-only grey with a sell price, neither soulbound nor worn.
    {
        assert(IsJunk(kPoorQuality, 12, false, false));
        assert(!IsJunk(kPoorQuality, 12, true, false));     // soulbound grey is kept
        assert(!IsJunk(kPoorQuality, 12, false, true));     // worn grey is kept
        assert(!IsJunk(kPoorQuality, 0, false, false));     // no vendor value
        assert(!IsJunk(1, 12, false, false));               // white is not junk
        ++passed;
    }

    // 8. The replies carry the codes and the plain words the player sees.
    {
        assert(RefusalCode(Refusal::NotOwnedAlt) == "not-own-alt");
        assert(RefusalCode(Refusal::NothingNeeded) == "nothing-needed");
        assert(RefusalCode(Refusal::NothingInRange) == "nothing-in-range");
        assert(RefusalCode(Refusal::AlreadyOut) == "already-out");
        assert(RefusalCode(Refusal::NotTogether) == "not-together");
        assert(RefusalText(Refusal::NothingNeeded, "Alty").find("Alty needs nothing") == 0);
        assert(RefusalText(Refusal::NotTogether, "Alty").find("Alty is not with you") == 0);
        assert(RefusalText(Refusal::Autonomous, "Alty").find("Alty already plays on its own") == 0);
        assert(StartLine("Alty", "train spells, sell junk") ==
            "Alty is off on its errands: train spells, sell junk. It comes back to you afterwards.");
        assert(EndLine("Alty", kNoteFinished) == "Alty finished its errands and is on its way back to you.");
        assert(LegLine(Errand::Trainer, "Alty", 2) == "Alty learned 2 spell ranks at the trainer.");
        assert(LegLine(Errand::Vendor, "Alty", 1) == "Alty sold 1 junk item.");
        assert(LegLine(Errand::Vendor, "Alty", 0) == "Alty had no junk to sell.");
        assert(LegLine(Errand::Repair, "Alty", 1) == "Alty repaired its gear.");
        ++passed;
    }

    // 9. The leg names are the ones the start line lists.
    {
        assert(std::string(ErrandName(Errand::Trainer)) == "train spells");
        assert(std::string(ErrandName(Errand::Vendor)) == "sell junk");
        assert(std::string(ErrandName(Errand::Repair)) == "repair gear");
        ++passed;
    }

    std::cout << "PASS: test_downtime_policy (" << passed << " checks, 0 failed)\n";
    return 0;
}
