#!/usr/bin/env python3
"""Wiring pins for the spell-school switch (issue #48): the config order of a reload, the conf wording and the policy's gain
rule (round 1), and the cast the switch drives (round 2).

    python3 forever/tools/test_spell_school_wiring.py
    python3 forever/tools/test_spell_school_wiring.py --mutate   # apply each pin's mutation; exit 0 only when all are caught
"""
import re
import sys
import unittest
from pathlib import Path

FOREVER = Path(__file__).resolve().parent.parent
ROOT = FOREVER.parent

# The five caster classes with rows in school-nukes.csv: their class base strategy gets the switch row and their class
# context registers the trigger and the action.
CASTER_CLASSES = {
    "mage": ("MageStrategy.cpp", "MageAiObjectContext.cpp"),
    "warlock": ("WarlockStrategy.cpp", "WarlockAiObjectContext.cpp"),
    "priest": ("PriestStrategy.cpp", "PriestAiObjectContext.cpp"),
    "druid": ("DruidStrategy.cpp", "DruidAiObjectContext.cpp"),
    "shaman": ("ShamanStrategy.cpp", "ShamanAiObjectContext.cpp"),
}

FOREVER_GUARD = "#if defined(TORTOISEBOTS_CORE_FOREVER) && TORTOISEBOTS_CORE_FOREVER"


def sources():
    out = {
        "scripts": (FOREVER / "src" / "TbScripts.cpp").read_text(),
        "conf": (FOREVER / "conf" / "tortoisebots.conf.dist").read_text(),
        "policy": (ROOT / "ai/playerbot/policy/combat/SpellSchoolChoicePolicy.h").read_text(),
        "host_h": (FOREVER / "src" / "host" / "TbSchool.h").read_text(),
        "host_cpp": (FOREVER / "src" / "host" / "TbSchool.cpp").read_text(),
        "triggers_h": (ROOT / "ai/playerbot/strategy/triggers/GenericTriggers.h").read_text(),
        "triggers_cpp": (ROOT / "ai/playerbot/strategy/triggers/GenericTriggers.cpp").read_text(),
        "spells_h": (ROOT / "ai/playerbot/strategy/actions/GenericSpellActions.h").read_text(),
        "spells_cpp": (ROOT / "ai/playerbot/strategy/actions/GenericSpellActions.cpp").read_text(),
        "seam_h": (ROOT / "ai/playerbot/SchoolSwitchCast.h").read_text(),
        "seam_cpp": (ROOT / "ai/playerbot/PlayerbotAISpells.cpp").read_text(),
        "docs": (FOREVER / "docs" / "TB-COMMANDS.md").read_text(),
    }
    for cls, (strategy, context) in CASTER_CLASSES.items():
        out["strategy:" + cls] = (ROOT / "ai/playerbot/strategy" / cls / strategy).read_text()
        out["context:" + cls] = (ROOT / "ai/playerbot/strategy" / cls / context).read_text()
    return out


def member_body(text, signature):
    start = text.index(signature)
    end = text.index("\n    void ", start + len(signature))
    return text[start:end]


def function_body(text, signature, terminator="\n}"):
    start = text.index(signature)
    end = text.index(terminator, start + len(signature))
    return text[start:end]


def check_config_before_build(s):
    # A reload that turns the switch from 0 to 1 must resolve the spell names with the new value: BuildIndex asks
    # Enabled() and only then fills every school's spell id, so LoadConfig has to run first.
    body = member_body(s["scripts"], "void OnConfigLoad(bool reload) override")
    build_at = body.index("TortoiseBots::school::BuildIndex();")
    assert "TortoiseBots::school::LoadConfig();" in body[:build_at], \
        "a reload builds the index from the new switch value: LoadConfig must run before BuildIndex"
    assert "if (reload)" in body[:build_at], "the spell-school index is built in the reload branch"


def check_conf_says_points(s):
    conf = s["conf"]
    start = conf.index("#    TortoiseBots.SpellSchool.VulnerableMinPct")
    block = conf[start:conf.index("TortoiseBots.SpellSchool.VulnerableMinPct =", start)]
    assert "percentage points above the main school's taken percent" in block, \
        "the conf description must say the gain is added to the main school's percent, not a share of it"
    assert "in percent of the main school" not in block, "the relative wording describes a rule the code does not use"


def check_policy_adds_points(s):
    # The conf text above is only true while the rule adds the gain to the main school's own taken percent.
    assert "taken < mainTaken + minGainPct" in s["policy"], "PickSchool must add the gain as percentage points"


def check_host_hands_out_the_rows_spell(s):
    # Round 2 casts the row's own spell name, never a name rebuilt from the school word: a CSV row is the only authority on
    # which spell a school means. A row BuildIndex skipped (unknown name, a school the spell store disagrees with) adds no
    # school bit, so it can never be picked either.
    assert "std::string PickSpellName(Player const* bot, Unit const* target, int talentSpec);" in s["host_h"], \
        "TbSchool.h must declare the cast's pick (the spell name the engine resolves to the bot's best rank)"
    assert "bool IsMainNuke(Player const* bot, char const* spellName, int talentSpec);" in s["host_h"], \
        "TbSchool.h must declare the main-row test the step-aside uses"
    assert "bool MainSchoolImmune(Player const* bot, Unit const* target, int talentSpec);" in s["host_h"], \
        "TbSchool.h must declare the immunity the step-aside is limited to"
    immune = function_body(s["host_cpp"], "bool MainSchoolImmune(Player const* bot, Unit const* target, int talentSpec)")
    assert "CachedPick(bot, target, talentSpec).mainImmune" in immune, \
        "the immunity answer rides the same memoised reading as the pick"
    assert "spec.spellName[row.school] = row.spell;" in s["host_cpp"], \
        "the index must keep the row's spell name for the cast"
    body = function_body(s["host_cpp"], "PickAnswer ComputePick(Player const* bot, Unit const* target, int talentSpec)")
    assert "if (!Enabled() || !bot || !target)" in body, "the pick reads nothing while the switch is off"
    assert "ai::SpecNameOfTalentSpec(bot->GetClass(), talentSpec)" in body, \
        "the spec comes from the engine's cached talent spec value, not from a per-tick talent scan"
    assert "entry.schools.knownMask == 0" in body, "a spec whose rows were all skipped has no pick"
    assert "entry.spellName[pick]" in body, "the answer is the row's spell name for the picked school"

    # One bot, one reading per short interval: the trigger, the step-aside and the cast all ask in a tick.
    assert "return CachedPick(bot, target, talentSpec).spell;" in \
        function_body(s["host_cpp"], "std::string PickSpellName(Player const* bot, Unit const* target, int talentSpec)"), \
        "the public pick is the memoised answer's spell"
    cache = function_body(s["host_cpp"], "PickAnswer CachedPick(Player const* bot, Unit const* target, int talentSpec)")
    ttl = re.search(r"constexpr std::uint32_t kPickCacheMs = (\d+);", s["host_cpp"])
    assert ttl and 0 < int(ttl.group(1)) <= 1000, "the memo's lifetime is a positive, sub-second-scale interval"
    assert "g_picks" in cache and "now - itr->second.atMs < kPickCacheMs" in cache, \
        "the pick is memoised per bot and answered from the memo while it is fresh"
    assert "ComputePick(bot, target, talentSpec)" in cache, "a cache miss asks the one true computation"
    compute = function_body(s["host_cpp"], "PickAnswer ComputePick(Player const* bot, Unit const* target, int talentSpec)")
    assert "mainImmune = (state.immuneMask & (1u << entry.schools.mainSchool)) != 0" in compute, \
        "one reading answers both the picked spell and the main school's immunity"
    assert s["host_cpp"].count("ClearPicks();") >= 2, \
        "a config reload and a new index must drop answers made with the old settings or names"

    main = function_body(s["host_cpp"], "bool IsMainNuke(Player const* bot, char const* spellName, int talentSpec)")
    assert "ai::SameSpellName(" in main, "the main-row test compares the row name case-insensitively with the action's spell"
    assert "mainSchool" in main, "the main row is the table's order-0 row"


def check_engine_seam_is_the_one_guarded_place(s):
    # The Turtle build compiles every caller and has no host: all host access sits in one engine seam (ai/playerbot/
    # SchoolSwitchCast.h, implemented in PlayerbotAISpells.cpp) whose guarded block is the only reach into the host, and both
    # answers are "no switch" without it.
    assert "std::string SchoolSwitchPick(PlayerbotAI* ai, Unit* target);" in s["seam_h"], "the seam declares the pick"
    assert "bool SchoolSwitchReplaces(PlayerbotAI* ai, Unit* target, std::string const& spellName);" in s["seam_h"], \
        "the seam declares the step-aside test"
    body = function_body(s["seam_cpp"], "std::string SchoolSwitchPick(PlayerbotAI* ai, Unit* target)")
    assert FOREVER_GUARD in body and "#else" in body, "the pick's host call is guarded, with an inert answer"
    assert "TortoiseBots::school::PickSpellName(" in body, "the seam asks the host for the picked spell"
    assert 'GetValue<uint32>("spell id", spell)' in body, \
        "an untrained fallback is no switch (the engine's own rank resolution answers)"
    body = function_body(s["seam_cpp"], "bool SchoolSwitchReplaces(PlayerbotAI* ai, Unit* target, std::string const& spellName)")
    assert "TortoiseBots::school::IsMainNuke(" in body and "TortoiseBots::school::MainSchoolImmune(" in body, \
        "the step-aside needs the main row and the target's immunity to it, never a gain-only pick"

    # No caller reaches the host itself: the trigger and the action ask the seam.
    for key in ("triggers_cpp", "spells_cpp"):
        assert "TortoiseBots::school::" not in s[key], "%s must ask the seam, not the host" % key
        assert '#include "host/TbSchool.h"' not in s[key], "%s must not include the host" % key


def check_trigger_asks_the_seam(s):
    assert "class SchoolSwitchTrigger : public Trigger" in s["triggers_h"], "the trigger class must be declared"
    body = function_body(s["triggers_cpp"], "bool SchoolSwitchTrigger::IsActive()")
    assert "SchoolSwitchPick(ai, target)" in body, "the trigger's whole question is the seam's pick"
    assert "AI_VALUE(Unit*, \"current target\")" in body, "the pick is about the current target"
    read = body.index("SchoolSwitchPick(ai, target)")
    assert body.index("if (!target || target == bot") < read, "a null target answers before the host is asked"


def check_action_keeps_the_base_gates(s):
    # The picked spell keeps every gate of a normal cast: range/reach (the prerequisites are built from the picked name),
    # power, cooldown, the target's school immunity, the CC-splash and skip-spell checks. The action only points the base
    # action at the picked spell first, then runs the base checks.
    assert "class CastSchoolNukeAction : public CastSpellAction" in s["spells_h"], \
        "the switch casts through a CastSpellAction"
    body = function_body(s["spells_cpp"], "bool CastSchoolNukeAction::Refresh()")
    assert "SchoolSwitchPick(ai, target)" in body, "the action asks the seam (the target can change between ticks)"
    assert "if (spell != GetSpellName())" in body and "SetSpellName(spell);" in body, \
        "the picked name goes through the base action's name resolution (best rank), and only when it changed"
    for method, base in (("isUseful", "CastSpellAction::isUseful()"),
                         ("isPossible", "CastSpellAction::isPossible()"),
                         ("Execute", "CastSpellAction::Execute(event)")):
        fn = function_body(s["spells_cpp"], "bool CastSchoolNukeAction::%s(" % method)
        assert "return Refresh() && " + base in fn, \
            "CastSchoolNukeAction::%s must refresh the pick and then run the base %s" % (method, base)

    # The row replaces the main school's nuke instead of taking turns with it: the main action steps aside while a pick holds.
    useful = function_body(s["spells_cpp"], "bool CastSpellAction::isUseful()")
    aside = useful.index("SchoolSwitchReplaces(ai, spellTarget, spellName)")
    immune = useful.index("CreatureSchoolImmuneMaskCompat(creatureInfo)")
    assert aside < immune, "the step-aside runs before the school-immunity gate, with the target in hand"
    assert "return false;" in useful[aside:immune], "a main-school nuke under an active pick is not useful"


SWITCH_ROW = ('    triggers.push_back(new TriggerNode(\n'
              '        "school switch",\n'
              '        NextAction::array(0, new NextAction("school nuke", ACTION_NORMAL + 4), NULL)));')


def check_every_caster_kit_has_the_row(s):
    for cls in CASTER_CLASSES:
        # Above the kits' own filler nukes (ACTION_NORMAL + 1..3): the picked school must win the tick over the main one.
        assert SWITCH_ROW in s["strategy:" + cls], \
            "%s's base kit must add the school switch row at ACTION_NORMAL + 4" % cls
        ctx = s["context:" + cls]
        assert 'creators["school switch"] = [](PlayerbotAI* ai) { return new SchoolSwitchTrigger(ai); };' in ctx, \
            "%s's context must register the trigger" % cls
        assert 'creators["school nuke"] = [](PlayerbotAI* ai) { return new CastSchoolNukeAction(ai); };' in ctx, \
            "%s's context must register the action" % cls


def check_docs_describe_the_cast(s):
    docs = s["docs"]
    block = docs[docs.index("## Spell-school switch read-out (#48)"):]
    assert "It casts the table's spell for the picked" in block, "the docs must describe the cast round 2 adds"
    assert "school-nuke" in block and "school nuke" in block, "the docs must name the action and the table it reads"
    assert "training" in block or "trained" in block, "the docs must say an untrained fallback leaves the rotation alone"


MUTATIONS = {
    # An early BuildIndex, before the config load, is the bug this pin is about.
    "config_before_build": ("scripts", "        BotMgr::Instance().LoadConfig();\n",
                            "        BotMgr::Instance().LoadConfig();\n        TortoiseBots::school::BuildIndex();\n"),
    "conf_says_points": ("conf", "percentage points above the main school's taken percent",
                         "in percent of the main school's own taken percent"),
    "policy_adds_points": ("policy", "mainTaken + minGainPct", "mainTaken * (100 + minGainPct) / 100"),
    # The row is present in every caster class, so a trigger that reads the target with the key off is a per-tick read the
    # module was told never to do.
    "seam_known_spell": ("seam_cpp", 'if (spell.empty() || !ai->GetAiObjectContext()->GetValue<uint32>("spell id", spell)->Get())',
                         "if (spell.empty())"),
    "step_aside_immunity_only": ("seam_cpp", "return TortoiseBots::school::MainSchoolImmune(ai->GetBot(), target, int(ai->GetTalentSpec()));",
                                 "return !SchoolSwitchPick(ai, target).empty();"),
    "host_row_name": ("host_cpp", "spec.spellName[row.school] = row.spell;", 'spec.spellName[row.school] = "";'),
    "pick_memo": ("host_cpp", "kPickCacheMs = 250", "kPickCacheMs = 0"),
    "step_aside": ("spells_cpp", "if (SchoolSwitchReplaces(ai, spellTarget, spellName))\n        return false;\n", ""),
    "action_guard": ("spells_cpp", "return Refresh() && CastSpellAction::isUseful();",
                     "return CastSpellAction::isUseful();"),
    "kit_row": ("strategy:mage", '"school nuke", ACTION_NORMAL + 4', '"school nuke", ACTION_NORMAL - 4'),
    "context_row": ("context:mage",
                    '                creators["school switch"] = [](PlayerbotAI* ai) { return new SchoolSwitchTrigger(ai); };\n',
                    ""),
    "docs_nuke": ("docs", "It casts the table's spell for the picked", "It casts nothing"),
}

CHECKS = {
    "config_before_build": check_config_before_build,
    "conf_says_points": check_conf_says_points,
    "policy_adds_points": check_policy_adds_points,
    "host_row_name": check_host_hands_out_the_rows_spell,
    "pick_memo": check_host_hands_out_the_rows_spell,
    "seam_known_spell": check_engine_seam_is_the_one_guarded_place,
    "step_aside": check_action_keeps_the_base_gates,
    "step_aside_immunity_only": check_engine_seam_is_the_one_guarded_place,
    "action_guard": check_action_keeps_the_base_gates,
    "kit_row": check_every_caster_kit_has_the_row,
    "context_row": check_every_caster_kit_has_the_row,
    "docs_nuke": check_docs_describe_the_cast,
}


class SpellSchoolWiring(unittest.TestCase):
    def test_config_before_build(self):
        check_config_before_build(sources())

    def test_conf_says_points(self):
        check_conf_says_points(sources())

    def test_policy_adds_points(self):
        check_policy_adds_points(sources())

    def test_host_row_name(self):
        check_host_hands_out_the_rows_spell(sources())

    def test_engine_seam(self):
        check_engine_seam_is_the_one_guarded_place(sources())

    def test_trigger(self):
        check_trigger_asks_the_seam(sources())

    def test_action_guard(self):
        check_action_keeps_the_base_gates(sources())

    def test_kit_and_context_rows(self):
        check_every_caster_kit_has_the_row(sources())

    def test_docs_nuke(self):
        check_docs_describe_the_cast(sources())


def mutate():
    caught = 0
    for name, (key, old, new) in MUTATIONS.items():
        mutated = sources()
        if old not in mutated[key]:
            print("mutation %s: no longer applies" % name, file=sys.stderr)
            return 1
        mutated[key] = mutated[key].replace(old, new, 1)
        try:
            CHECKS[name](mutated)
        except (AssertionError, ValueError):
            caught += 1
            print("mutation %s: caught" % name)
        else:
            print("mutation %s: SURVIVED" % name, file=sys.stderr)
    print("%d/%d mutations caught" % (caught, len(MUTATIONS)))
    return 0 if caught == len(MUTATIONS) else 1


if __name__ == "__main__":
    if "-h" in sys.argv or "--help" in sys.argv:
        print("usage: test_spell_school_wiring.py [--mutate] [unittest options]\n"
              "  --mutate  apply each source mutation and require its check to fail (exit 0 when all are caught)\n")
    if "--mutate" in sys.argv:
        sys.exit(mutate())
    unittest.main()
