"""Placement lifetime regression checks: host wiring plus executed native pure rules."""
import pathlib
import subprocess
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[2]


def read(path):
    return (ROOT / path).read_text()


class PlacementFollowups(unittest.TestCase):
    def test_guard_failure_retains_hold_and_success_cancels_walks(self):
        tactics = read('forever/src/host/TbTactics.cpp')
        guard = tactics.split('std::string Run(', 1)[1].split('    if (verb == "guard")\n', 1)[1].split('    if (verb == "freemove")', 1)[0]
        self.assertIn('return "fail:guard";', guard)
        self.assertLess(guard.index('return "fail:guard";'), guard.index('place::NoteBotOrdered'))
        place = read('forever/src/host/cmd/TbPlace.cpp')
        body = place.split('void NoteBotOrdered(', 1)[1].split('\nbool IsPlaceText', 1)[0]
        self.assertIn('h3::CancelPlaceWalkBackOrders(bot->GetGUID());', body)
        orders = read('forever/src/host/TbOrders.cpp')
        cancel = orders.split('uint32 CancelPlaceWalkBackOrders(', 1)[1].split('\nOrderStatus LastOrder', 1)[0]
        self.assertIn('CancelPlaceWalkBacks(rec->second.queue', cancel)
        self.assertIn('PushOrderOutcome(bot, order.seq, order.verb, "fail:cancelled")', cancel)
        self.assertIn('rec->second.result = "fail:cancelled"', cancel)

    def test_resume_reads_own_ticket_and_reports_failure(self):
        place = read('forever/src/host/cmd/TbPlace.cpp')
        body = place.split('else if (row.resumeSeq != 0)', 1)[1].split('\n            else\n', 1)[0]
        self.assertIn('h3::OrderOutcome(row.resumeSeq, result)', body)
        self.assertIn('ResumeProgress(row.resumeSeq, row.resumeSeq, result)', body)
        self.assertNotIn('h3::LastOrder', body)
        self.assertIn('result = "fail:evicted"', body)
        self.assertIn('commander->GetSession()', body)
        self.assertIn('handler.SendSysMessage(message.c_str())', body)
        self.assertRegex(body, r'row.resumeSeq = 0;\s+continue;')

    def test_maintenance_does_not_advance_cursor_command_clock(self):
        orders = read('forever/src/host/TbOrders.cpp')
        self.assertRegex(orders, r'if \(!order.placeMaintenance\)\s+rec.commandSeq = order.seq;')
        self.assertIn('order.placeMaintenance = spec.placeMaintenance;', orders)
        self.assertIn('rec->second.commandSeq;', orders)
        place = read('forever/src/host/cmd/TbPlace.cpp')
        self.assertIn('OrderedSincePark(h3::LastCommandSeq(bot->GetGUID()), *parkedSeq', place)
        release = place.split('void ReleaseRow(', 1)[1].split('\nvoid ReleaseDropped', 1)[0]
        self.assertIn('QueueFollow(bot, seq, code, detail, true)', release)
        self.assertIn('PassiveOwner(row), seq, code, detail, true))', place)
        self.assertEqual(place.count('spec.placeMaintenance = maintenance;'), 2)

    def test_native_queue_and_resume_regressions(self):
        source = r'''
#include "forever/src/host/TbOrderQueuePure.h"
#include "forever/src/host/cmd/TbPlacePlan.h"
#include <deque>
#include <string>
#include <vector>
#include <cassert>
struct Order { unsigned seq; std::string verb; bool placeMaintenance; };
int main() {
    using namespace TortoiseBots;
    // Guard has just run; two automatic walk-backs remain behind it.
    std::deque<Order> q{{11,"come",true},{12,"attack",false},{13,"come",true},
                        {14,"come",false},{15,"follow",true}};
    std::vector<unsigned> cancelled;
    assert(h3::CancelPlaceWalkBacks(q,[&](auto const& o){ cancelled.push_back(o.seq); }) == 2);
    assert((cancelled == std::vector<unsigned>{11,13}));
    assert(q.size()==3 && q[0].seq==12 && q[1].seq==14 && q[2].seq==15);
    assert(h3::CancelPlaceWalkBacks(q,[](auto const&){}) == 0);
    using namespace place;
    assert(ResumeProgress(50,51,"queued") == ResumeStep::Wait);
    assert(ResumeProgress(50,51,"ok") == ResumeStep::Wait);
    assert(ResumeProgress(50,50,"fail:busy") == ResumeStep::Failed);
    assert(ResumeProgress(50,50,"queued") == ResumeStep::Wait);
    assert(ResumeProgress(50,50,"ok") == ResumeStep::Done);
}
'''
        with tempfile.TemporaryDirectory() as tmp:
            cpp = pathlib.Path(tmp) / 'check.cpp'
            exe = pathlib.Path(tmp) / 'check'
            cpp.write_text(source)
            subprocess.run(['g++', '-std=c++17', '-I', str(ROOT), str(cpp), '-o', str(exe)], check=True, capture_output=True)
            subprocess.run([str(exe)], check=True, capture_output=True)


if __name__ == '__main__':
    unittest.main()
