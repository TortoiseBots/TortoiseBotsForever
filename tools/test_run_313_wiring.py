"""The run engine's rework of issue #313, pinned where the glue lives (the policy halves are in tools/test_dungeon_run_policy.cpp,
tools/test_abandoned_instance_policy.cpp and forever/tools/test_run_tank_role.cpp: a host file with a Player cannot be a standalone
test, so the calls that carry the behaviour are pinned here).

Real story (observer run 2026-11-25, runA1): one pull at leg 8 step 76; the healer on `follow` walked in behind the tank (11.6 -> 5.2 yd),
was killed at the pack, revived at the entrance, and died five more times walking back ALONE on the navmesh's shortest path through packs
the party never cleared. The tank's pause `lead-off-map` was correct; the tank left the instance alive and died on map 1.

(a) A member revived at the entrance walks the plan's own cleared points back, one `walk` per point, never a `follow`.
(b) The run's own `pull` / `pullback` keeps each healer where it stands, under the pull window's own release, and lets it go when the tank
    leaves the pull healer's reach or its sight.
(c) A live run's member holds the Dungeon lease the abandoned-instance sweep exempts, and a member seen alive off the plan's map writes an
    `off-map` event (the datum the next live run needs).
(d) A dead lead bot is off the map only away from the plan's map.
(e) The named tank's role at the run start is the maintainer's own work on dev (TbRun.cpp PrepareRunTank / RestoreRunTank): this change does not touch it.
"""
import pathlib
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
ORDERS = (ROOT / "forever/src/host/TbOrders.cpp").read_text()
ORDERS_API = (ROOT / "forever/src/host/TbOrdersApi.h").read_text()
ORDERS_PURE = (ROOT / "forever/src/host/run/TbRunOrdersPure.h").read_text()
RUN = (ROOT / "forever/src/host/run/TbRun.cpp").read_text()
RUN_HEADER = (ROOT / "forever/src/host/run/TbRun.h").read_text()
RUN_ORDERS = (ROOT / "forever/src/host/run/TbRunOrders.cpp").read_text()
POLICY = (ROOT / "runtime/DungeonRunPolicy.h").read_text()
FACTS = (ROOT / "forever/src/host/run/TbRunFacts.cpp").read_text()
FACTS_PURE = (ROOT / "forever/src/host/run/TbRunFactsPure.h").read_text()
PLAYER_LED = (ROOT / "runtime/PlayerLedPolicy.h").read_text()
COMMANDS_FILE = ROOT / "commands/Commander.cpp"
OWNERSHIP = (ROOT / "forever/src/host/TbHostOwnership.cpp").read_text()
CONFIG = (ROOT / "ai/playerbot/PlayerbotAIConfig.cpp").read_text()
PULL_ACTIONS = (ROOT / "ai/playerbot/strategy/actions/PullActions.cpp").read_text()
PULL_HEADER = (ROOT / "ai/playerbot/strategy/actions/PullActions.h").read_text()


def body(text, start, end):
    i = text.index(start)
    return text[i:text.index(end, i + len(start))]


class Run313WiringTest(unittest.TestCase):
    def test_run_pulls_hold_their_healers_where_they_stand(self):
        # Both run pull branches (the plain `pull` and `pullback`) hand the party to the hold.
        self.assertEqual(ORDERS.count("HoldRunPullHealers(bot);"), 2)
        hold = body(ORDERS, "void HoldRunPullHealers(Player* tank)", "\n}\n")
        self.assertIn("sPlayerbotAIConfig.dungeonRunPullHoldHealer", hold)
        self.assertIn("DungeonRun::PullHoldHealer(", hold)
        self.assertIn("healer->GetPositionX(), healer->GetPositionY(), healer->GetPositionZ());", hold)
        self.assertIn("positions[\"stay\"] = stay;", hold)
        self.assertIn("positions[\"pull hold\"] = hold;", hold)
        self.assertIn("RunPullHolds()[healer->GetGUID()] = tank->GetGUID();", hold)
        # ... released the moment the tank leaves the reach or the sight, every engine tick of the healer.
        supervise = body(ORDERS, "void SuperviseRunPullHealer(Player* bot, PlayerbotAI* ai)", "\n}\n")
        self.assertIn("DungeonRun::PullHoldHealerStillHeld(yd, sight)", supervise)
        self.assertIn('ai->EndPullWindow("healer-out-of-reach");', supervise)
        self.assertIn("SuperviseRunPullHealer(bot, ai);", ORDERS)
        # The old 319 stand (9 yd behind the tank's spot at order time) is gone. The chat path's stand is one shared
        # function (its caller, commands/Commander.cpp, is not in this module any more; see the pin below):
        # declared once and asking the policy for the point instead of deriving it itself.
        self.assertNotIn("HoldPullHealersBehindTheTank", PULL_ACTIONS + PULL_HEADER + ORDERS)
        self.assertEqual(PULL_HEADER.count("bool FindPullHealerStand(Player* lead, Unit* target, Player* healer, float& x, float& y, float& z);"), 1)
        self.assertEqual(PULL_ACTIONS.count("bool ai::FindPullHealerStand("), 1)
        stand = body(PULL_ACTIONS, "bool ai::FindPullHealerStand(", "\n}\n")
        self.assertIn("TortoiseBots::DungeonRun::HealerBackPoint(leadX, leadY, target->GetPositionX(), target->GetPositionY(), back, px, py)", stand)
        self.assertIn("{TortoiseBots::DungeonRun::kHealerBackYd, TortoiseBots::DungeonRun::kHealerBackYd * 0.5f}", stand)
        # The pure rules and the knob.
        self.assertIn("inline PullHoldSpot PullHoldHealer(", POLICY)
        self.assertIn("inline bool PullHoldHealerStillHeld(float ydToTank, bool sightToTank)", POLICY)
        self.assertIn('config.GetBoolDefault("AiPlayerbot.DungeonRunPullHoldHealer", true)', CONFIG)

    @unittest.skipUnless(COMMANDS_FILE.is_file(),
        "the chat command layer (commands/Commander.cpp) left the module with PR #364 (commit d2abbb87b); "
        "the shared stand has no in-repo caller until it returns")
    def test_the_chat_pull_asks_the_shared_stand(self):
        chat = body(COMMANDS_FILE.read_text(), "bool HealerPullStand(", "\n}\n")
        self.assertIn("return ai::FindPullHealerStand(lead, target, healer, ox, oy, oz);", chat)
        self.assertNotIn("HealerBackPoint(", chat)

    def test_a_dead_lead_is_off_the_map_only_away_from_the_plan_map(self):
        counts = body(POLICY, "inline bool LeadCountsOffMap(", "\n}\n")
        self.assertIn("if (!alive)", counts)
        self.assertIn("return leadMap != planMap;", counts)
        running = body(RUN, "    // ---- running ----", "std::string who, verb;")
        self.assertIn("DungeonRun::LeadCountsOffMap(", running)
        self.assertIn("PauseLeadOffMap(run, plan->map);", running)
        # The silent wait for an unreadable dead lead only while it is on the plan's map; away from it the pause goes out.
        self.assertIn("bool const leadDeadOnPlan = lead && !lead->IsAlive() && lead->GetMapId() == plan->map;", running)
        facts = body(RUN, "    DungeonRun::Facts facts;\n    if (!ReadFacts(", "DungeonRun::ApplyPlayerFacts(facts);")
        self.assertIn("if (leadDeadOnPlan)", facts)
        self.assertLess(facts.index("if (leadDeadOnPlan)"), facts.index("PauseLeadOffMap(run, plan->map);"))
        paused = body(RUN, "        if (run.leadOffMapPaused)", "        else if (run.ceilingPaused")
        self.assertIn("!DungeonRun::LeadCountsOffMap(", paused)

    def test_a_revived_member_walks_the_cleared_route_back(self):
        # No `follow` for a revived member while the key is on.
        revive = body(RUN_ORDERS, "OrderAnswer DoReviveParty(", "\n}\n")
        self.assertIn("bool const routeReturn = sPlayerbotAIConfig.dungeonRunReviveRouteReturn && ctx.commander.IsEmpty();", revive)
        self.assertIn("if (!routeReturn &&", revive)
        self.assertIn('batch.Add(bot, "follow", false, false);', revive)
        # The policy drives it: started from the run's fallen wait, one `walk` per cleared point, before the fight and regroup rules.
        self.assertIn("std::map<std::string, RouteReturn> routeReturn;", POLICY)
        tick = body(POLICY, "inline bool RouteReturnTick(", "\n}\n")
        self.assertIn("if (!f.reviveRouteReturn || r.state != State::Running || !r.plan)", tick)
        self.assertIn("r.waitFor", tick)
        self.assertIn("WalkOrder(it->first, point.x, point.y, point.z)", tick)
        self.assertIn("route return: ", tick)
        self.assertIn('order = "stay " + who;', tick)
        self.assertIn("f.routeReturnStallMs", tick)
        tick_at = POLICY.index("inline std::string TickBody(Run& r, const Facts& f, std::uint32_t dt, const RestLines& lines)\n{")
        body_of_tick = POLICY[tick_at:]
        self.assertIn("if (RouteReturnTick(r, f, dt, order))", body_of_tick)
        self.assertLess(body_of_tick.index("if (RouteReturnTick(r, f, dt, order))"), body_of_tick.index("if (r.regroup && !runBackWait && !f.anyInCombat)"))
        # ... and the regroup holds instead of gathering the walker in.
        regroup = body(POLICY, "    if (r.regroup && !runBackWait && !f.anyInCombat)\n    {\n        r.regroupMs += dt;", "r.fightMs = 0;")
        self.assertIn("if (!r.routeReturn.empty())", regroup)
        # The single-member stop the stall and the fight rule send.
        self.assertIn('if (verb == "stay")', ORDERS_PURE)
        self.assertIn("out.bot = args[0];", body(ORDERS_PURE, 'if (verb == "stay")', "if (verb == \"rest\""))
        self.assertIn("DoPartyWide(ctx, party, order, nowMs, [](Player*) { return std::string(\"stay\"); }, p.bot);", RUN_ORDERS)
        # The facts carry the key's values, read from the config.
        self.assertIn("bool reviveRouteReturn = false;", POLICY)  # the do-less default for a bare Facts
        self.assertIn('config.GetBoolDefault("AiPlayerbot.DungeonRunReviveRouteReturn", true)', CONFIG)
        self.assertIn('config.GetIntDefault("AiPlayerbot.DungeonRunRouteReturnStallSec", 30)', CONFIG)
        self.assertIn('config.GetFloatDefault("AiPlayerbot.DungeonRunRouteReturnFarYd", 60.0f)', CONFIG)
        self.assertIn("c.routeReturnFarYd = sPlayerbotAIConfig.dungeonRunRouteReturnFarYd;", FACTS)
        self.assertIn("f.routeReturnFarYd = c.routeReturnFarYd;", FACTS_PURE)
        # Start only far from the party or at the entrance, at the nearest cleared point; the stall clock stays still while the walk is held for a fight.
        self.assertIn("m->yd >= f.routeReturnFarYd", tick)
        self.assertIn("NearestRoutePoint(r, m->x, m->y, m->z)", tick)
        self.assertIn("if (f.anyInCombat)\n            it->second.ms = r.runMs;", tick)
        # The player-led driver switches the route return off (one place): its walk would be dropped and its stall clock would pause the run.
        self.assertIn("f.reviveRouteReturn = false;", body(PLAYER_LED, "    DungeonRun::Facts f = in;", "    if (a.read)"))

    def test_a_run_member_is_never_evicted_and_off_map_is_seen(self):
        # The lease answer: a live run's member or leader is a Dungeon crew, which the abandoned sweep exempts.
        self.assertIn("bool LiveRunMember(ObjectGuid bot);", RUN_HEADER)
        self.assertIn("bool LiveRunMember(ObjectGuid bot)", RUN_HEADER)
        live = body(RUN, "bool LiveRunMember(ObjectGuid bot)", "\n}\n")
        self.assertIn("rec->leader == bot || rec->bound.count(bot)", live)
        self.assertIn("if (TortoiseBots::h3::CommanderGuid(guid).IsEmpty() && !TortoiseBots::run::LiveRunMember(guid))", OWNERSHIP)
        # The sighting the next live run needs: one event per member per time it is seen alive off the plan's map.
        self.assertIn('Note(rec, nowMs, "off-map", current, why);', RUN)
        self.assertIn("std::set<std::string> offPlanSeen;", RUN_HEADER)
        self.assertIn("off-map", RUN_HEADER)
        # A paused run reads no facts, and still writes the sighting (from the party itself).
        observe = body(RUN, "void Observe(RunRec& rec", "\n}\n")
        self.assertIn("run.state == State::Paused && plan", observe)
        self.assertIn("NoteOffMap(rec, nowMs, current, std::move(offNow));", observe)
        self.assertLess(observe.index("run.state == State::Paused && plan"), observe.index("if (run.phase == Phase::Rest"))

    def test_dead_lead_comments_say_where_the_lead_stands(self):
        # Nothing in the glue says a dead lead counts as back or off the map "wherever it stands" (the rule is the plan's map).
        self.assertNotIn("a dead lead bot counts as back", RUN)
        self.assertNotIn("A DEAD lead bot is not off the map wherever it stands", RUN)


if __name__ == "__main__":
    unittest.main()
