---
id: developers-adr-0003
title: "ADR 0003: Pinned to ForeverCore releases; the core author's bots stay off"
category: developers
summary: "The module follows ForeverCore release by release (pinned on forever-bots) and refuses to build next to PlayerbotV2."
tags: [adr, forevercore, release, playerbotv2]
relates_to:
  - developers-adr-index
---

# Pinned to ForeverCore releases; the core author's bots stay off

The module is tested against one ForeverCore release at a time and the pin moves per release (0.1.39 today), not per
commit, so a server owner always runs a combination someone has tested. The pin sits on the core author's `forever-bots`
branch at his request, but the module must keep building on plain `forever` too. His own bot module (PlayerbotV2) ships in
the same core and hooks the same player and session events, so the build stops with an error when both are switched on
(`CMakeLists.txt`, `forever/tools/test_playerbot_v2_guard.py`): two `.bot` command sets and two session drivers would fight
over the same characters. Running both side by side is an open design question (#185), not something to switch on.
