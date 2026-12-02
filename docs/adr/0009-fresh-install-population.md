---
id: developers-adr-0009
title: "ADR 0009: A fresh install starts populated"
category: developers
summary: "The module, the pool, its online target, the dungeon-finder fill and the battleground fill ship on, so a new server has free bots without configuration; every service keeps its switch."
tags: [adr, install, configuration, defaults]
relates_to:
  - developers-adr-index
  - server-install
  - server-configuration
  - server-bot-pool
---

# A fresh install starts populated

## Context

TortoiseBots starts a populated world: random-bot autologin, pool auto-create, dungeon fill and battleground fill are
on, and a player who installs the module finds bots already playing. TBF kept the same services behind switches but
shipped every one of them off, so a fresh install was empty and an admin had to find and flip several keys before the
world looked like the reference. The project rule that a big new feature ships behind an off toggle protects
behaviour on an existing server; on a new one it produced an empty world that did not match the product.

## Decision

A fresh install starts populated (#635). `TortoiseBots.Enable`, `TortoiseBots.Pool.Enable` (with
`TortoiseBots.Pool.TargetOnline = 20`), `TortoiseBots.Bg.Enable` and `AiPlayerbot.RandomBotLftEnabled` ship on, and
their code fallbacks equal the shipped values. The first start creates the pool's characters and logs them in; the
dungeon finder and the battleground round then use those free bots.

Every switch stays, and each turns its service off. The startup reset keys remain off; the pool creates only what the
target needs.

## Considered Options

- Keep the off-by-default install and document the switches: rejected by the owner, because the reference product
  starts populated and a new admin should not have to build the world before seeing it work.
- Ship only the module on and leave the pool off: rejected, because the module alone has no free bots, so the world
  would still be empty and the change would only move the confusion.
- Ship a larger default pool: rejected, because character creation, account rows and login traffic should stay modest
  on a first start; 20 is the documented lightest living world and an admin can raise it or use `.tb pool population high`.

## Consequences

- A fresh install creates its pool accounts and characters on the first start and keeps up to `TargetOnline` bots online.
- An admin who wants a quiet server sets `TortoiseBots.Enable = 0`, or turns the pool and the battleground fill off.
- `AiPlayerbot.RandomBotLftEnabled` and the battleground fill still do nothing without the pool.
- `forever/tools/test_shipped_defaults.py` fails when a shipped template and its code fallback disagree for these switches.
