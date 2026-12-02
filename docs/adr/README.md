---
id: developers-adr-index
title: Architecture Decision Records
category: developers
summary: "Short records of decisions that are hard to reverse and would surprise a reader without context: what was decided and why."
tags: [adr, decisions, architecture]
relates_to:
  - developers-architecture
---

# Architecture Decision Records

One file per decision that is hard to reverse, surprising without context, and the result of a real choice between
alternatives. Name it `NNNN-short-slug.md` (next free number) with the sections Context, Decision, Considered Options and
Consequences, kept short. Never rewrite an old record: write a new one that supersedes it and say so in both.

- [0001 TBF is a ForeverCore-only module](0001-forevercore-only-module.md)
- [0002 The core is read-only; everything lives in the module](0002-core-is-read-only.md)
- [0003 Pinned to ForeverCore releases; the core author's bots stay off](0003-release-pin-and-no-playerbotv2.md)
- [0004 TB is the behaviour reference, ForeverCore is the data source](0004-tb-behaviour-forevercore-data.md)
- [0005 No shaman tanks on Forever](0005-no-shaman-tanks.md)
- [0006 Pool logins at TB's pace, with no database waits on the world thread](0006-pool-login-pace.md)
- [0007 Travel may take a hearthstone, a class teleport and a spellcaster portal](0007-travel-teleports.md)
- [0008 The living auction house ships on; the offline seller keeps the owner's defaults](0008-living-auction-house-defaults.md)
- [0009 A fresh install starts populated](0009-fresh-install-population.md)
