---
id: developers-adr-0002
title: "ADR 0002: The core is read-only; everything lives in the module"
category: developers
summary: "Zero edits to the core author's ForeverCore: our code lives only in src/modules/TortoiseBots; core needs go to him as requests."
tags: [adr, architecture, core-boundary]
relates_to:
  - developers-adr-index
---

# The core is read-only; everything lives in the module

## Context

ForeverCore belongs to its author (Karrz1/TrinityCore, branch `forever`). Server owners install his release and add our
module next to it.

## Decision

We make no edits to the core. All of our code lives in this repository and is loaded as `src/modules/TortoiseBots`. When
the module needs something the core lacks: solve it inside the module (public core APIs, script hooks, a workaround);
only when that is impossible, ask the core author for a hook or fix (for example the hooks filed for release 0.1.40).

## Considered Options

- Carry our own core patches: rejected, every server owner would need our core build and every core release would become a merge.

## Consequences

- Core behaviour that hurts bots (for example terrain grids unloaded after a minute, or the database settings of a realm) is worked around in the module or reported, never patched here.
