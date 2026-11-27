---
id: developers-adr-0002
title: "ADR 0002: The core is read-only; everything lives in the module"
category: developers
summary: "Zero edits to the core author's ForeverCore: our code lives only in src/modules/TortoiseBots; core changes go to him as requests."
tags: [adr, architecture, core-boundary]
relates_to:
  - developers-adr-index
  - developers-architecture
---

# The core is read-only; everything lives in the module

ForeverCore belongs to its author (Karrz1/TrinityCore, branch `forever`); we make no edits to it. All of our code lives in
this repository and is loaded as `src/modules/TortoiseBots`, so any server owner can drop the module onto his release.
When the module needs something the core does not offer, first look for a way inside the module (a workaround, a public
core API, a script hook); only when none exists, ask the core author for a hook or fix (for example the script hooks
filed for the 0.1.40 release) instead of patching the core here. A forked core would force every server owner onto
our build and every core release into a merge.
