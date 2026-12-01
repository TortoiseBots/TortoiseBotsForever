---
id: developers-adr-0007
title: "ADR 0007: Travel may take a hearthstone, a class teleport and a spellcaster portal"
category: developers
summary: "A bot's travel plan may include the shortcut it can actually take; area-trigger legs are checked while planning, not after the walk."
tags: [adr, travel, parity]
relates_to:
  - developers-adr-index
  - world-living-world
---

# Travel may take a hearthstone, a class teleport and a spellcaster portal

## Context

The travel graph's first ForeverCore port cut every teleport edge so the only travel teleport was the host's logged
rescue of a stuck bot. That left mage and druid bots walking where the baseline teleports, stopped a bot planning a trip
home by hearthstone, and refused spellcaster portals outright. Area-trigger legs were accepted without checking the
trigger's conditions, so the bot walked to a trigger it could not use and the trip dropped there.

## Decision

- The A* treats every known link type as a route candidate. The hearthstone edge and the class-teleport edges are added
  per search for the bot that can take them, at the baseline costs (one minute for a class teleport, ten minutes minus
  the bot's deaths for the hearthstone).
- A teleport-spell link costs -1 unless the bot is alive, out of combat, knows the spell, has it ready, has its reagents
  and the spell has a target position in the core's data.
- An area-trigger leg is refused while planning unless the trigger has a teleport record, is on the bot's map, the core's
  area-trigger conditions pass for the bot, a refusal the server already gave is not latched, and the Deeprun Tram rule
  holds for a masterless bot.
- A spellcaster portal leg is walked to and clicked through the core's typed game-object use; the core's own interaction
  and use checks decide the click.

## Considered Options

- Keep the cut: rejected. It is a parity gap against the baseline and leaves bots walking distances a player would not.
- Add the edges only to the A* but keep reachability refusing them: rejected. The destination query and the map transfers
  would then disagree with the route the bot can actually take.

## Consequences

- A bot can plan a hearthstone trip home and a mage or druid can port instead of walking a long leg.
- Reachability and map transfers count teleport and portal edges even when a particular bot cannot cast the spell; the
  A* still refuses that bot's edge, so the plan falls back to walking or another target.
- The class-teleport spell list is data: ForeverCore's ids for the six mage city teleports and the druid's Moonglade.
