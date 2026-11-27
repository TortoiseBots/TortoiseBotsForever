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

TBF started as a fork of TortoiseBots (TB) that built on both cores through a translation layer. In November 2026 the
owner decided TBF is a standalone ForeverCore module and TB stays the separate Turtle 1.18.1 module, so the Turtle build
and the whole compatibility layer were removed (PRs #364, #374, #382, #390) and the code calls ForeverCore directly.
Keeping both cores in one tree doubled every change and its tests for a build nobody ships; TB changes now reach TBF by
porting behaviour (see [0004](0004-tb-behaviour-forevercore-data.md)), not by sharing files. Do not reintroduce a compat
layer or a Turtle build target; the premerge gate is the ForeverCore build with the slice on and off.
