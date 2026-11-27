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

Shaman tanking is a Turtle 1.18.1 feature; WoW Forever has no shaman tank spec. The inherited shaman-tank code stays in
the tree (strategy, gear weights, slot rules) because removing it would be a large diff, but `AiPlayerbot.ShamanTankEnabled`
defaults to 0 and the role check never treats a shaman as a tank while it is off, so hiring, role orders, gear scoring and
loot rules cannot produce one. Revisit only if Forever adds such a spec.
