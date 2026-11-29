---
id: developers-adr-0005
title: "ADR 0005: No shaman tanks on Forever"
category: developers
summary: "Shaman tanking is a Turtle-only spec: off by default, and a shaman never resolves to the tank role on Forever."
tags: [adr, classes, shaman, roles]
relates_to:
  - developers-adr-index
---

# No shaman tanks on Forever

## Context

Shaman tanking is a Turtle 1.18.1 feature; WoW Forever has no shaman tank spec. TBF inherited the whole shaman-tank code
from TB (strategy, gear weights, slot rules, hire roles).

## Decision

`AiPlayerbot.ShamanTankEnabled` defaults to 0, and the role check never treats a shaman as a tank while it is off, so
hiring, role orders, gear scoring and loot rules cannot produce one.

## Considered Options

- Delete the shaman-tank code: rejected for now, a large diff for no behaviour change; it stays dormant behind the switch.

## Consequences

- Revisit only if Forever adds such a spec.
