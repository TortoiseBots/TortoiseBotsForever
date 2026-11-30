#!/usr/bin/env python3
"""Wiring pin: the three tank kits carry "pull back", and the strategy still adds the return row.

A protection warrior, protection paladin and bear druid open an automatic
dungeon pull from range and then walk the pack back to the party. The return
leg lives in the "pull back" strategy (PullBackStrategy registers "return to
pull position"), so the kits must carry it; a damage kit must not.
"""

import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
FACTORY = "forever/src/slice/SliceAiFactory.cpp"
CONTEXT = "forever/src/slice/SliceAiObjectContext.cpp"
STRATEGY = "ai/playerbot/strategy/generic/PullStrategy.cpp"


def read(rel: str) -> str:
    return (ROOT / rel).read_text(encoding="utf-8")


def braced_block(text: str, start: int) -> str:
    """The braced block whose opening brace is the first one at or after start."""
    brace = text.find("{", start)
    if brace < 0:
        raise AssertionError("missing opening brace")
    depth = 0
    for i in range(brace, len(text)):
        if text[i] == "{":
            depth += 1
        elif text[i] == "}":
            depth -= 1
            if depth == 0:
                return text[brace : i + 1]
    raise AssertionError("unclosed block")


def function(text: str, sig: str) -> str:
    idx = text.find(sig)
    if idx < 0:
        raise AssertionError(f"missing function: {sig}")
    return braced_block(text, idx)


def all_case_blocks(combat: str) -> dict[str, str]:
    matches = list(re.finditer(r"\bcase\s+(CLASS_[A-Z]+)\s*:", combat))
    blocks: dict[str, str] = {}
    for i, match in enumerate(matches):
        end = matches[i + 1].start() if i + 1 < len(matches) else len(combat)
        blocks[match.group(1)] = combat[match.end() : end]
    return blocks


def assert_pull_back(blocks, label: str, pattern: str, failures: list[str]) -> None:
    m = re.search(pattern, blocks, re.S)
    if not m:
        failures.append(f"FAIL: {label}: kit block not found")
        return
    kit = braced_block(blocks, m.start())
    call = re.search(r"combatEngine->addStrategies\s*\(([^;]+)\);", kit)
    if not call:
        failures.append(f"FAIL: {label}: no combat addStrategies call in the tank block")
        return
    args = call.group(1)
    if '"pull"' not in args:
        failures.append(f'FAIL: {label}: tank kit lost "pull"')
    if '"pull back"' not in args:
        failures.append(f'FAIL: {label}: tank kit missing "pull back" (the automatic return leg)')


def check_all(factory_override: str | None = None) -> list[str]:
    failures: list[str] = []
    factory = factory_override if factory_override is not None else read(FACTORY)
    combat = function(factory, "void AiFactory::AddDefaultCombatStrategies(")
    class_blocks = all_case_blocks(combat)
    for cls in ("CLASS_WARRIOR", "CLASS_PALADIN", "CLASS_DRUID"):
        if cls not in class_blocks:
            failures.append(f"FAIL: missing case {cls} in AddDefaultCombatStrategies")
    if failures:
        return failures

    assert_pull_back(class_blocks["CLASS_WARRIOR"], "protection warrior", r"if \(tab == 2\)\s*\{", failures)
    assert_pull_back(class_blocks["CLASS_PALADIN"], "protection paladin", r"if \(tab == 1\)\s*\{", failures)
    assert_pull_back(
        class_blocks["CLASS_DRUID"],
        "bear druid",
        r"if \(EffectiveRole\(player, facade\) == static_cast<uint8>\(BOT_ROLE_TANK\)\)\s*\{",
        failures,
    )

    context = read(CONTEXT)
    if 'creators["pull back"]' not in context:
        failures.append('FAIL: SliceAiObjectContext.cpp does not register strategy "pull back"')
    if 'creators["return to pull position"]' not in context:
        failures.append('FAIL: SliceAiObjectContext.cpp does not register the return action/trigger')

    strategy = read(STRATEGY)
    start = strategy.find("void PullBackStrategy::InitCombatTriggers(")
    if start < 0:
        failures.append("FAIL: PullBackStrategy::InitCombatTriggers is missing")
    else:
        body = strategy[start:]
        body = body[: body.find("\n}") + 2]
        if '"return to pull position"' not in body:
            failures.append('FAIL: PullBackStrategy does not register "return to pull position"')

    headers = read("ai/playerbot/strategy/generic/PullStrategy.h")
    if "void SuppressReturn()" not in headers:
        failures.append("FAIL: PullStrategy has no plain-pull return suppression")

    orders = read("forever/src/host/TbOrders.cpp")
    if "if (!command && pullStrategy)" not in orders or "pullStrategy->SuppressReturn();" not in orders:
        failures.append("FAIL: a plain pull order must suppress the kit's return (TbOrders.cpp)")
    if "pullStrategy->ClearReturnSuppression();" not in orders:
        failures.append("FAIL: a refused plain pull order must clear the return suppression (TbOrders.cpp)")

    return failures


def main() -> None:
    failures = check_all()
    if failures:
        print("\n".join(failures))
        sys.exit(1)
    print("PASS: protection warrior, protection paladin and bear druid kits carry \"pull back\"; the strategy has the return row")


if __name__ == "__main__":
    main()
