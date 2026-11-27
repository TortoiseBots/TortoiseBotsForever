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

TortoiseBots (TB) is the tested baseline for how bots behave: login pace, level spread, gear, enchants, professions,
weapon skills, travel. When TBF's behaviour is unclear or differs, the default is to match TB, and TB changes are
audited for parity and filed as issues. The data is not shared: spell, skill, enchant, item and area ids differ on
ForeverCore (Classic 1.60.1), so every table the module uses comes from ForeverCore's own data (DB2 stores, world DB),
never copied from Turtle ids. For example the enchant picker reads ForeverCore's enchant list (172 permanent enchants)
because 158 of TB's 426 Turtle enchant candidates do not exist on Forever.
