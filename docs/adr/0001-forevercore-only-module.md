---
id: developers-adr-0001
title: "ADR 0001: TBF is a ForeverCore-only module"
category: developers
summary: "The port builds only against ForeverCore and calls its APIs directly; the Turtle build and the translation layer were removed."
tags: [adr, architecture, forevercore]
relates_to:
  - developers-adr-index
---

# TBF is a ForeverCore-only module

## Context

TBF began as a fork of TortoiseBots (TB) that built on both the Turtle core and ForeverCore through a translation layer
(`forever/src/compat`). Every change and every test had to work on two cores, although only the ForeverCore build is shipped.

## Decision

TBF is a standalone ForeverCore module and TB stays the separate Turtle 1.18.1 module (owner, November 2026). The Turtle
build and the whole compatibility layer were removed (#364, #374, #382, #390); the code calls ForeverCore directly. The
premerge gate is the ForeverCore build with the slice on and off.

## Considered Options

- Keep one tree for both cores: rejected, it doubled the work for a build nobody ships.
- Share files with TB through a common library: rejected, the two cores' APIs differ too much; behaviour is ported instead (ADR 0004).

## Consequences

- TB changes reach TBF by porting behaviour, audited for parity, never by merging TB history.
- Turtle-era leftovers (`ai/cmangos-compat-*`, Turtle guard branches) are dead code to delete, not a build to keep green.
