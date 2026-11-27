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

    // 4. Start gate: a dead bot is refused before anything else; only an owned alt gets through.
    {
        assert(CheckStart(false, false, true, true, true) == StartRefusal::Dead);
        assert(CheckStart(true, false, false, false, true) == StartRefusal::NotOwnedAlt);   // not an owned alt
        assert(CheckStart(true, false, true, false, false) == StartRefusal::NotOwnedAlt);   // hired
        assert(CheckStart(true, false, false, true, false) == StartRefusal::NotOwnedAlt);   // pool
        assert(CheckStart(true, true, false, false, true) == StartRefusal::Autonomous);
        assert(CheckStart(true, true, false, false, false) == StartRefusal::None);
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
        assert(RefusalText(Refusal::NothingNeeded, "Alty").find("Alty needs nothing") == 0);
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
