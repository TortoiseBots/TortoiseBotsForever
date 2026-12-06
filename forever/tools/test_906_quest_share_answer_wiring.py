#!/usr/bin/env python3
"""Wiring pins for #906: every bot a player commands answers a quest a party member shares.

Only the `quest` strategy carried the `quest share` trigger, and no follower kit has it, so an alt or a hire never
answered a share; the core kept the offer pending and refused every later share to that bot as busy. The fix is the
answer row alone (`answer quest share`), added to the non-combat kit of every bot the share policy names. The pins:

  * the strategy holds exactly one row, `quest share` -> `accept quest share`, and nothing of the quest strategy's
    quest-giver, object or turn-in rows; no combat or dead rows;
  * it is registered in the full build's main strategy context (no siblings, so it never knocks `quest` out or is
    knocked out by it) and the generated slice context copies that creator; the trigger and action keys are there too;
  * the factory adds it through KitAnswersQuestShares before the free-bot branch returns;
  * the share poll still feeds the trigger, and the action still clears a hire's offer before the policy refusal;
  * tools/test_quest_share_policy.cpp is compiled and run as the truth table.

Run: python3 -m unittest forever/tools/test_906_quest_share_answer_wiring.py
"""
import os
import re
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import slice_registry_check as chk  # noqa: E402
import slice_gen_context as gen  # noqa: E402

ROOT = chk.ROOT
STRATEGY_H = "ai/playerbot/strategy/generic/QuestStrategies.h"
STRATEGY_CPP = "ai/playerbot/strategy/generic/QuestStrategies.cpp"
FACTORY = "forever/src/slice/SliceAiFactory.cpp"
POLICY = "ai/playerbot/policy/quest/QuestSharePolicy.h"
ACCEPT = "ai/playerbot/strategy/actions/AcceptQuestAction.cpp"
QUEST_HELPERS = "forever/src/host/TbQuestHelpers.h"
POLL = "forever/src/host/TbLootRollHelpers.h"
POLICY_TEST = os.path.join(ROOT, "tools", "test_quest_share_policy.cpp")
KEY = "answer quest share"


def read(rel):
    with open(os.path.join(ROOT, rel), encoding="utf-8") as f:
        return f.read()


def body(text, signature):
    start = text.index(signature)
    depth = 0
    for k in range(text.index("{", start), len(text)):
        if text[k] == "{":
            depth += 1
        elif text[k] == "}":
            depth -= 1
            if depth == 0:
                return text[start:k + 1]
    raise AssertionError(signature)


def check_strategy(header, source):
    cls = header[header.index("class AnswerQuestShareStrategy"):]
    cls = cls[:cls.index("};")]
    if ": public Strategy" not in cls:
        raise AssertionError("the answer strategy must not inherit the quest strategy's rows")
    if 'return "%s";' % KEY not in cls:
        raise AssertionError("the strategy's name must be its registry key")
    if "InitCombatTriggers" in cls or "InitDeadTriggers" in cls:
        raise AssertionError("the answer row is non-combat only")
    rows = body(source, "void AnswerQuestShareStrategy::InitNonCombatTriggers(")
    nodes = re.findall(r'new TriggerNode\(\s*"([^"]+)"', rows)
    actions = re.findall(r'new NextAction\(\s*"([^"]+)"', rows)
    if nodes != ["quest share"] or actions != ["accept quest share"]:
        raise AssertionError("the strategy must hold exactly quest share -> accept quest share, got %r %r" % (nodes, actions))
    if "QuestStrategy::InitNonCombatTriggers" in rows:
        raise AssertionError("the strategy must not pull in the quest strategy's rows")


def check_factory(factory):
    kit = body(factory, "void AiFactory::AddDefaultNonCombatStrategies(")
    add = 'nonCombatEngine->addStrategy("%s");' % KEY
    if kit.count(add) != 1:
        raise AssertionError("the non-combat kit must add the answer strategy once")
    gate = "ai::KitAnswersQuestShares(sRandomBotFacade.IsFreeBot(player), facade->HasRealPlayerMaster())"
    if gate not in kit:
        raise AssertionError("the kit must ask the share policy which bots answer")
    if not kit.index(gate) < kit.index(add):
        raise AssertionError("the add must sit under the policy gate")
    free_branch = "if (player && sRandomBotFacade.IsFreeBot(player) && !facade->HasRealPlayerMaster())"
    if not kit.index(add) < kit.index(free_branch):
        raise AssertionError("the add must come before the free-bot branch returns, or a hire and an alt never see it")
    if '"quest"' in kit:
        raise AssertionError("the kit must not add the whole quest strategy")
    if '#include "playerbot/policy/quest/QuestSharePolicy.h"' not in factory:
        raise AssertionError("the factory must include the share policy")


class AnswerStrategy(unittest.TestCase):
    def test_only_the_answer_row(self):
        check_strategy(read(STRATEGY_H), read(STRATEGY_CPP))

    def test_policy_names_every_commanded_bot(self):
        policy = read(POLICY)
        self.assertIn("inline bool KitAnswersQuestShares(bool isFreeBot, bool hasRealPlayerMaster)", policy)
        self.assertIn("return !isFreeBot || hasRealPlayerMaster;", policy)


class Registered(unittest.TestCase):
    def test_full_build_registers_it_without_siblings(self):
        full = chk.full_registry()["strategy"][KEY]
        self.assertEqual(full["cls"], "StrategyContext")
        self.assertEqual(full["flags"], ("false", "false"))
        self.assertEqual(full["expr"], "[](PlayerbotAI* ai) { return new AnswerQuestShareStrategy(ai); }")

    def test_slice_copies_the_full_creator(self):
        self.assertIn(KEY, gen.KEYS["strategy"])
        sliced = chk.slice_registry()
        self.assertEqual(sliced["strategy"][KEY]["expr"], chk.full_registry()["strategy"][KEY]["expr"])
        self.assertIn("quest share", sliced["trigger"])
        self.assertIn("accept quest share", sliced["action"])


class Kit(unittest.TestCase):
    def test_factory_adds_it_to_commanded_bots(self):
        check_factory(read(FACTORY))


class AnswerPath(unittest.TestCase):
    def test_poll_feeds_the_trigger(self):
        poll = body(read(POLL), "inline void PollPacketEventCompat(")
        self.assertIn('if (name == "quest share")', poll)
        self.assertIn("PollQuestShareCompat(bot, trigger);", poll)

    def test_hire_refusal_clears_the_offer(self):
        accept = body(read(ACCEPT), "bool AcceptQuestShareAction::Execute(")
        self.assertIn("TortoiseBots::HireMayDoQuests(TortoiseBots::HireLifecycle::Instance().IsHired(bot->GetGUID()))", accept)
        self.assertIn("tbhost::quest::AcceptShareDirect(bot, requester, quest, qInfo, policyAllows,", accept)
        share = body(read(QUEST_HELPERS), "inline ShareConfirm AcceptShareDirect(")
        self.assertLess(share.index("bot->ClearQuestSharingInfo();"), share.index("return ShareConfirm::PolicyRefused;"))
        confirm = body(read(QUEST_HELPERS), "inline ShareConfirm ConfirmPartyAccept(")
        self.assertLess(confirm.index("bot->ClearQuestSharingInfo();"), confirm.index("return ShareConfirm::PolicyRefused;"))


class TruthTable(unittest.TestCase):
    def test_builds_and_passes(self):
        with tempfile.TemporaryDirectory() as tmp:
            exe = os.path.join(tmp, "test_quest_share_policy")
            built = subprocess.run(["g++", "-std=c++17", "-O1", "-Wall", "-Wextra", POLICY_TEST, "-o", exe],
                                   capture_output=True, text=True)
            self.assertEqual(built.returncode, 0, built.stderr)
            ran = subprocess.run([exe], capture_output=True, text=True)
            self.assertEqual(ran.returncode, 0, ran.stdout + ran.stderr)
            self.assertIn("All quest share answer kit tests passed.", ran.stdout)


class Mutations(unittest.TestCase):
    def test_strategy_mutations_fail(self):
        header, source = read(STRATEGY_H), read(STRATEGY_CPP)
        with self.assertRaises(AssertionError):
            check_strategy(header.replace("class AnswerQuestShareStrategy : public Strategy",
                                          "class AnswerQuestShareStrategy : public QuestStrategy"), source)
        extra = source.replace('new NextAction("accept quest share", ACTION_PASSTROUGH), NULL)));\n}',
                               'new NextAction("accept quest share", ACTION_PASSTROUGH), NULL)));\n'
                               '    triggers.push_back(new TriggerNode("complete quest", NextAction::array(0, '
                               'new NextAction("talk to quest giver", ACTION_PASSTROUGH), NULL)));\n}')
        self.assertNotEqual(extra, source)
        with self.assertRaises(AssertionError):
            check_strategy(header, extra)

    def test_factory_mutations_fail(self):
        factory = read(FACTORY)
        add = '        nonCombatEngine->addStrategy("%s");\n' % KEY
        with self.assertRaises(AssertionError):
            check_factory(factory.replace(add, ""))
        moved = factory.replace(add, "").replace(
            '    nonCombatEngine->addStrategy("emote");\n',
            '    nonCombatEngine->addStrategy("emote");\n' + add)
        with self.assertRaises(AssertionError):
            check_factory(moved)
        with self.assertRaises(AssertionError):
            check_factory(factory.replace('nonCombatEngine->addStrategy("%s");' % KEY,
                                          'nonCombatEngine->addStrategy("quest");'))


if __name__ == "__main__":
    unittest.main()
