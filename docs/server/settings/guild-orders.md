---
id: server-settings-guild-orders
title: Guild order settings
category: server
summary: Configuration switches for guild bank access and the bot rank that guild orders use.
tags: [config, guild, orders, guild-bank, rank]
relates_to:
  - play-guild-orders
  - server-settings-economy
---

# Guild Order Settings

Guild orders use the guild bank and one shared bot rank. The rank switch lives in `tortoisebots.conf`; see [How configuration works](../configuration.md). Bank tab permissions still apply.

## Summary

| Setting | Default | What it does |
| :--- | :---: | :--- |
| [`TortoiseBots.World.GuildOrderBotRank`](#tortoisebotsworldguildorderbotrank) | `1` | Gives every bot in a guild with a real player one shared rank. |
| [`AiPlayerbot.CraftToolsAlways`](#aiplayerbotcrafttoolsalways) | `1` | Keeps the tools crafting recipes need in the bot's bags. |
| [`AiPlayerbot.GuildOrderPlayerBuy`](#aiplayerbotguildorderplayerbuy) | `0` | Lets players give Buy orders from the addon. |
| [`AiPlayerbot.GuildOrderBankWithdraw`](#aiplayerbotguildorderbankwithdraw) | `1` | Lets a craft order take a missing reagent out of the guild bank. |
| [`AiPlayerbot.GuildOrderBankGold`](#aiplayerbotguildorderbankgold) | `1` | Lets a capped order spend guild gold on auction purchases before its own gold. On by default. |
| [`AiPlayerbot.GuildOrderSubOrders`](#aiplayerbotguildordersuborders) | `1` | Lets a craft order ask another guild bot for a material it cannot source. |
| [`AiPlayerbot.GuildOrderSubOrderDepth`](#aiplayerguildordersuborderdepth) | `3` | How many order levels a sub-order branch may span. |

## Settings

### `TortoiseBots.World.GuildOrderBotRank`
Whether bots in a guild with a real player share one rank for guild bank access.
**Default:** `1` · **Values:** `0` off, `1` on · **Restart:** no, read on demand (`.reload config` applies it)

When on, a bot joining such a guild takes the guild's bot rank (the lowest by default), so all bots share one rank the master can open bank tabs to. A rank you give a bot by hand stays. Guilds made only of bots keep their own ranks. With the switch off the server applies no ranks and the access report shows no rank.

### `AiPlayerbot.CraftToolsAlways`
Keeps the tools a crafting recipe needs in the bot's bags.
**Default:** `1` · **Values:** `0` off, `1` on · **Restart:** needed

When on, a bot never treats a profession tool as spare loot: the tools a crafting spell needs stay in its bags, so it never sells or auctions one. Off, a tool is treated like any other item the bot does not need. [`TortoiseBots.AutoTools`](../configuration.md#forevercore-module-keys-tortoisebotsconf) grants tools a bot is missing; this key keeps the ones it has.

### `AiPlayerbot.GuildOrderBankWithdraw`
Whether a craft order may take a missing reagent out of the guild bank.

**Default:** `1` · **Values:** `0` off, `1` on · **Restart:** no

On, a craft order checks the guild bank for a missing reagent before it crafts, buys or gathers it. The bot must stand near a guild banker (within 300 yards) and walks to one it can see; the withdrawal uses the bot rank's tab rights and its daily withdrawal allowance, so a tab it cannot open or an allowance already spent refuses the withdraw. A refusal keeps the bank off that order for ten minutes and the order works the other sources in the meantime. The bank count is read from the characters database at most once per guild every 30 seconds, never per bot tick.

Off, the guild bank is not read for reagents: a craft order crafts, buys and gathers only. Bank delivery of finished items is not affected, and neither is `AiPlayerbot.GuildOrderBankGold`, which funds auction purchases.

See [guild orders](../../play/guild-orders.md#where-the-bot-gets-items) and [guild bank access](../../play/guild-orders.md#guild-bank-access).

### `AiPlayerbot.GuildOrderPlayerBuy`
Whether players may give Buy orders from the addon. The GM/debug `.tb guildorder create ... buy` command is not gated by it.
**Default:** `0` · **Values:** `0` off, `1` on · **Restart:** needed

Off by default. On, the addon shows Buy and a player's Buy order goes through the same preview and store as Farm and Craft; off, the addon hides Buy and the server refuses one with `buy-disabled`. The addon reads the switch from the `guild-order-nobuy` capability, which the server advertises only while the switch is off. Farm and craft orders still buy missing materials on the auction house themselves either way. See [order types](../../play/guild-orders.md#order-types).

### `AiPlayerbot.GuildOrderBankGold`
Whether an order may draw guild gold from the guild bank to pay for auction purchases.

**Default:** `1` · **Values:** `0` off, `1` on · **Restart:** no

On by default. Off, every order pays from the bot's own gold only. When the bank cannot pay (empty, the `gold=` cap spent, over the giver's daily limit or the rank right gone), the order pays from the bot's own gold instead of stalling; a refused withdrawal also ends the banker leg and records `bankdenied`.

On, an auction purchase spends guild gold first, up to the order's `gold=<copper>` cap, and the bot's own gold only for the rest (still within that cap). Only an order that carries a `gold=<copper>` cap draws bank gold: without one it pays with the bot's own gold only. The record of the right is not enough on its own, either: the giver's rank right is checked again at every banker visit, so a demoted giver or one who left the guild stops the draw. The bot draws the gold at a guild banker within 80 yards of the auctioneer, one visit per purchase, and pays back whatever it did not spend on its next banker visit. Only an order whose giver held the guild's withdraw-gold rank right when the order was created may draw bank gold: giving an order needs the officer-notes right, which is not the same permission. Orders given before that right was recorded, or from the console, use the bot's own gold. The core's own rules still apply: the bot rank must have the withdraw-gold right and stay inside its daily withdrawal limit; when the bank has nothing, the rank may not withdraw or the banker cannot be reached, the bot gives the bank visit up after three trips (so it never shuttles between banker and auctioneer), the purchase uses the bot's own gold, and the order reports the bank refusal (`bankdenied`) until the leg moves on.

Auction purchases also refuse a listing priced far above the item's reference: three times the auction houses' own unit value for the item, else four times its vendor buy price, else ten times its vendor sell price, else 10 silver. An order without `gold=<copper>` therefore has no spending cap and never draws guild gold, but it still never pays an absurd listing with the bot's own gold.

Without `gold=<copper>` an order has no spending cap; `gold=0` lets an order spend nothing at all. See [guild orders](../../play/guild-orders.md#where-the-bot-gets-items).

### `AiPlayerbot.GuildOrderSubOrders`
Whether a craft order may ask another guild bot for a material it cannot source.
**Default:** `1` · **Values:** `0` off, `1` on · **Restart:** no

On, a craft order that runs out of sources for a reagent delegates it to a guild bot with no running or stocked order of its own: one that can farm the item right there first, then one that knows the recipe. The child works and delivers like a normal order, up to [`GuildOrderSubOrderDepth`](#aiplayerguildordersuborderdepth) levels. Off, a missing reagent goes on the parent's need list instead. See [sub-orders](../../play/guild-orders.md#sub-orders-between-guild-bots).

### `AiPlayerbot.GuildOrderSubOrderDepth`
How deep a sub-order branch may go, counting the player's order as level 1.
**Default:** `3` · **Values:** `1`-`16` (anything outside falls back to `3`) · **Restart:** no

A request that would sit below the limit is not placed; its item goes on the parent's need list and the parent keeps working. The same holds for an item that already appears somewhere up the branch.

## Features not in the Forever build

### `AiPlayerbot.GuildOrderAuctionVisits`
**Not on ForeverCore yet.** The Forever auction step is one search at the nearest faction auctioneer within 300 yards, so there is no counted-visit exit.

### `AiPlayerbot.GuildOrderBotRank`
**Not on ForeverCore yet.** This key has no effect; the switch is `TortoiseBots.World.GuildOrderBotRank` above.
