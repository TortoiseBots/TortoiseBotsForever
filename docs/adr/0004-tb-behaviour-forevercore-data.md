---
id: developers-adr-0004
title: "ADR 0004: TB is the behaviour reference, ForeverCore is the data source"
category: developers
summary: "When unsure how bots should behave, match TortoiseBots; every id (spells, skills, enchants, items) comes from ForeverCore's own data."
tags: [adr, parity, data]
relates_to:
  - developers-adr-index
---

# TB is the behaviour reference, ForeverCore is the data source

## Context

TortoiseBots (TB) is the tested baseline for bot behaviour, and the owner keeps improving it. ForeverCore is Classic
1.60.1: its spell, skill, enchant, item and area ids differ from Turtle 1.18.1.

## Decision

- Behaviour: when TBF's behaviour is unclear or differs, match TB (login pace, level spread, gear, enchants, professions, weapon skills, travel). TB changes are audited for parity and filed as issues.
- Data: every table the module uses comes from ForeverCore's own data (DB2 stores, world DB), never copied from Turtle ids.

## Considered Options

- Import TB's data tables: rejected, many ids do not exist on Forever (158 of TB's 426 Turtle enchant candidates are missing), and the rest would drift.

## Consequences

- Ports rebuild their lookups from ForeverCore data (for example the enchant picker reads ForeverCore's 172 permanent enchants).
- A parity issue names the TB commits and states what TBF does today.
