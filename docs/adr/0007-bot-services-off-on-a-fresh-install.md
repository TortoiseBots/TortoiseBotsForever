---
id: developers-adr-0007
title: "ADR 0007: A fresh install ships with its bot services off"
category: developers
summary: "The module, the pool and the battleground fill ship off; a fresh install is quiet until an admin enables them, and the first GameMaster is told so in game."
tags: [adr, install, configuration, defaults]
relates_to:
  - developers-adr-index
  - server-install
  - server-configuration
---

# A fresh install ships with its bot services off

## Context

TortoiseBots ships with random-bot autologin, pool auto-create, dungeon-fill and battleground fill on, so its fresh install starts a populated world. TortoiseBotsForever keeps the same services behind switches, but ships the module, the pool and the battleground fill off. The project rule is that a big new feature or system ships behind a toggle that is off by default, and the pool creates accounts and characters on its own. The owner had to choose between matching the baseline and keeping the quiet install.

## Decision

The off-by-default install stays (#635). `TortoiseBots.Enable`, `TortoiseBots.Pool.Enable` and `TortoiseBots.Bg.Enable` ship as `0`, and their code fallbacks stay `false`. The dungeon-finder fill (`AiPlayerbot.RandomBotLftEnabled`) stays on like the baseline, but it fills with free bots, so it does nothing until the pool runs. All switches remain so an admin can turn any service off.

A fresh install is documented in one place, [First start](../server/configuration.md#first-start), and a GameMaster who logs in while the module is off gets one system line naming the master switch. `forever/tools/test_shipped_defaults.py` fails when a shipped template and its code fallback disagree for these switches.

## Considered Options

- Match the baseline and ship the module, pool and battleground fill on: rejected, because installing the module would create accounts and characters and log bots into the world without the operator asking, and it contradicts the project's off-by-default rule for big features.
- Keep the defaults and document them only: rejected, because a fresh administrator never reads a wiki before starting the server and sees an empty world with no explanation.
- Ship the module on but the pool off: rejected, because the module without the pool still has no free bots, so it does not produce the baseline's populated world and only moves the confusion.

## Consequences

- A fresh install loads the module but no bot appears until an admin follows [First start](../server/configuration.md#first-start).
- Changing a switch means editing the config; the module keys apply on `.reload config`, while `aiplayerbot.conf` needs a restart.
- The first GameMaster login on a switched-off install carries one extra chat line; once `TortoiseBots.Enable = 1`, it stops.
- The template/fallback gate must be updated whenever one of these defaults changes on purpose, in both places.
