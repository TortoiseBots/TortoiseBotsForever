---
id: developers-adr-0008
title: "ADR 0008: The living auction house ships on; the offline seller keeps the owner's defaults"
category: developers
summary: "Free bots use the auction house on a fresh server, including a lift onto the house they are already heading for or a nearby one, while the standalone seller stays on with a few hundred listings per house instead of TortoiseBots' off/3000."
tags: [adr, auction-house, economy, defaults]
relates_to:
  - developers-adr-index
  - developers-adr-0004
  - world-economy
---

# The living auction house ships on; the offline seller keeps the owner's defaults

## Context

TortoiseBots' auction house is part of its living economy: free bot sellers and buyers run by default, and a bot
already heading to or standing near an auctioneer is moved onto it. TBF had the same two sides but shipped the
whole market off (`TortoiseBots.World.Auction = 0`), so a fresh server only saw the standalone seller. That seller
had itself been switched on with a few hundred listings per house, a deliberate change from TortoiseBots' off and
3000, made when it was ported.

Two defaults therefore disagreed with the behaviour reference, and only one of them was an explicit owner choice.

## Decision

- The living market ships on: `TortoiseBots.World.Auction = 1`, with `AiPlayerbot.AhMarketEnabled` and
  `AiPlayerbot.AhMarketBuyer` already shipping on. Each switch still turns its side off.
- The organic seller lift ships with it: a free bot already on an auction-house trip is moved onto the auctioneer
  it is heading for, wherever that house stands on its map; a bot within 300 yards of a same-map faction
  auctioneer is moved onto the nearest one. The lifted bot keeps a trading lease (two seller passes plus a
  minute, clamped to three to ten minutes) until it posts. A bot farther out still walks to a house within 500
  yards, as TBF did before.
- The standalone seller keeps the owner's defaults: on, and about 300 listings per house on ForeverCore. This is
  a recorded deviation from TortoiseBots' off/3000, not an unfinished port.

## Considered Options

- Ship the seller off with 3000 listings, as TortoiseBots does: rejected. The owner chose the on/300 behaviour when
  the seller was ported, and a fresh server should not depend on the organic pool alone for a stocked house.
- Ship only the organic market on and leave the lift out: rejected. The lift is what makes a bot heading to a
  house actually post instead of walking away from its other errand, and the ticket calls for it.
- Lift a bot that is not heading to a house, regardless of distance: rejected. Such a bot would be pulled across
  the map and could not walk back to what it was doing; the same-map and 300-yard bounds keep that lift local.

## Consequences

- A fresh server with the pool on fills the auction houses from the first minutes, from both the bots and the
  seller.
- An operator who wants TortoiseBots' exact defaults sets `TortoiseBots.World.Auction = 0` and/or
  `AiPlayerbot.AhBot.Enabled = 0`, and `AiPlayerbot.AhBot.<Faction>.MinItems/MaxItems = 3000`.
- The lift decision and the lease length are pure policies with standalone tests, so changing a bound is a
  one-line edit with a failing test to update.
