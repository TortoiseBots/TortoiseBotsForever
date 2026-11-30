---
id: play-guild-orders
title: Guild Orders
category: play
summary: How to send guild bots to farm, buy or craft items for the guild bank, or enchant your item, and what each order state means.
tags: [guild, orders, farm, buy, craft, enchant, guild-bank]
relates_to:
  - play-commands-roster-and-hiring
  - play-commands-addon
  - play-getting-started
  - server-settings-guild-orders
---

# Guild Orders

In your own guild you can send a bot to fetch items for real: it crafts, gathers or buys them and brings them to the guild bank. An enchanter bot can also put a permanent enchant on your own item after you meet it in its capital. No cheats: the bot gathers, crafts and shops the same way a player would. Orders are given and followed in the **TortoiseBotsForeverManager** addon (the Guild tab), not from chat.

## Quick start

Before you start:

- A bot of yours in the guild. Invite a pool bot like any player (`/ginvite <name>`); it accepts when it may (see [Guild bots](getting-started.md#guild-bots)).
- Your guild rank must be allowed to edit officer notes.
- For bank delivery, an unlocked guild bank with a tab open to the bots' rank (see [Guild bank access](#guild-bank-access)). Without it, finished items go by mail.

Example: 20 Copper Ore from a bot:

1. Open the addon (`/tbfm`, or `/tb`), go to the **Guild** tab and press **Order** next to the bot. Search for "copper ore", pick the Farm order and set the amount to 20.
2. Press Send. The bot checks its own bags, then works the order.
3. When the 20 are together, it walks to a guild banker and deposits them. If the bank refuses, it mails them to you.
4. The order list shows the delivered count while it runs, and the row ends `done` or `mailed`.

## Order types

| Order | What the bot does |
| :--- | :--- |
| Farm | Only farms: it takes the item from its bags or mailbox, then gathers a herb or ore node it can see, or fishes. For a skinning item, the mobs it fights while the order runs can fill it. It never crafts, never buys at a shop or the auction house and never asks another bot. Works in the area it is already in; it does not plan a trip to a distant zone. An item every shop sells without a stock limit is refused up front with `nosource`. |
| Buy | Buys the missing amount on the auction house: it takes what it already has from its bags or mailbox, then buys at an auctioneer within reach; it never crafts or farms. Bought items arrive by mail and the bot takes them from its own mailbox. Needs [`AiPlayerbot.GuildOrderPlayerBuy`](../server/settings/guild-orders.md#aiplayerbotguildorderplayerbuy) = `1` (off by default): with it off the addon hides Buy and the server refuses one. Guild gold pays first within the order's `gold=` cap, then the bot's own gold. |
| Craft | Crafts the item if it knows the recipe. It collects missing reagents from its bags and mailbox, crafts a missing intermediate, buys a missing reagent on the auction house, and only then gathers a reagent node in reach. With no recipe, it buys the item, then gathers or fishes for it. |
| Enchant | Puts one permanent enchant the bot knows on an item you hand over after a Meet. The bot reserves the cast's reagents in its bags; missing ones wait on your list until you trade them to it, because an enchant order never buys or farms. See [Enchant orders](#enchant-orders) and [Meet](#meet). |

The addon preview checks an item order before it is created: an item the bot cannot source, a craft it cannot make, or a Buy the server switch refuses is refused there. An enchant order is checked against the bot's known enchants and skill when you pick it.

**Not on ForeverCore yet:** sub-orders to other guild bots, guild bank item withdrawals, the order time limit, keep/restock orders and the materials-you-bring option. The last three are stored but do not change what the bot does. An enchant order never buys anything, so its `gold=` cap never spends copper.

## States

The order row shows a state and, for a refusal, a reason.

- The count is what reached the guild bank (or the giver by mail), not what the bot still carries. While an order runs, the carried figure shows items in the bot's bags and mailbox not delivered yet; once handed off (`done` or `mailed`) it drops to `0`, while a `cant` row keeps the last scanned figure.
- A finished order stays visible until you cancel it or give a new one.

| State | Meaning |
| :--- | :--- |
| `working` | The bot is crafting, gathering, fishing or buying. An enchant order in this state is checking its reagents. |
| `waiting` | An item order is grouped with a real player, or an enchant order needs materials from you (`needitems`). |
| `delivering` | Amount reached (or bags full): on the way to a guild banker or a mailbox. |
| `done` | Deposited in the guild bank, or the enchanted item is back in your bags. |
| `mailed` | The bank refused or could not be reached; items mailed to the giver. |
| `noskill` | The item needs a profession the bot lacks, or its skill is too low for the enchant. |
| `cant` | No source the bot can use, no reachable banker or mailbox, or no room in the bags (`bagsfull`). |
| `ready` | An enchant order has one cast's materials reserved; press Meet. |
| `coming` | After Meet, the bot is walking to you in its capital. |
| `enchanting` | The trade window with you is open for the enchant or its materials. |

## Where the bot gets items

For the ordered item, the bot checks its own bags and mailbox first. A farm order then gathers a node in sight or fishes, and nothing else. A craft order crafts what it can, buys a missing item or reagent on the auction house, and only gathers a node when buying is not possible. A Buy order only uses the auction house. When nothing is left to try, the order ends `cant`. An enchant order sources nothing: it uses the reagents in its bags or waits for you to bring the rest.

Auction purchases spend guild gold first, up to the order's `gold=` cap, then the bot's own gold (also within that cap). The bot draws the guild gold at a guild banker near the auction house, in one visit per purchase; whatever it does not spend is paid back into the bank on its next banker visit. Bank gold is used only for an order that carries a `gold=` cap, that you gave while your guild rank could withdraw gold, and whose giver still holds that right: the officer-notes right that lets you give orders is not the same permission, and a demotion or leaving the guild stops the draw at the next banker visit. With [`AiPlayerbot.GuildOrderBankGold`](../server/settings/guild-orders.md#aiplayerbotguildorderbankgold) off, without a `gold=` cap, without that right, or when the bot rank may not withdraw guild gold, it uses its own gold only. Purchases also walk away from listings far above the item's usual price, so an order without a `gold=` cap cannot overpay.

When its bags are full and it has none of the ordered item, a farm order throws out grey or white junk to make room: grey before white, cheapest stack first, and never green or better items, quest items, tools, ammo, reagents a spell it knows uses, its hearthstone, keys or bags. With nothing it may throw out, the order stops at once as `cant` with reason `bagsfull` instead of idling at nodes it cannot loot. When it already carries some of the ordered item, a blocked node or skinnable corpse sends it to deliver what it has instead of waiting for the amount. With no banker or mailbox in reach it waits as `delivering` with reason `bagsfull` for one, rather than ending `cant`. If that room-making destroys an item on one of your own alts playing on its own, the alt tells you by whisper.

## Delivery

When the amount is reached, the bot walks to a guild banker within reach and deposits into the guild bank. The bank must be unlocked and have a tab the bots' rank may deposit into; otherwise, or when no banker is within reach, the bot mails the items to you from the nearest mailbox.

- The bank may get a few more than ordered: deposits move whole stacks.
- If neither a banker nor a mailbox can be reached, the order ends `cant`.

## Enchant orders

An enchanter bot puts one permanent enchant on your own item, from real materials, meeting you in its capital (Stormwind for the Alliance, Orgrimmar for the Horde).

- **Pick the enchant:** in the addon's order window choose Enchant and search; the list only shows permanent enchants that bot knows and is skilled enough for, with the materials one cast needs. The give sends the spell alone.
- **The bot brings its own stock first:** while the order runs, the cast's reagents are protected: the bot never sells, auctions, disenchants, mails away or uses them.
- **Materials you bring:** an enchant order never buys or farms. Reagents the bot does not carry appear on its need list (`waiting`, reason `needitems`); hand them over in the materials trade at the Meet, or mail them to the bot. When one cast is together the row turns `ready`.
- **States:** `working` (checking the reagents), `waiting` with reason `needitems`, `ready` (materials reserved, waiting for Meet), `coming` and `enchanting` during the handshake, then `done` once your item carries the enchant.
- **One at a time:** an unfinished enchant order from another giver blocks a new order on that bot with `busy` ("<Bot> is busy with an enchant order for <Giver>."). The giver may always replace their own order, and the guild master (or a rank that may remove members) may replace anyone's. Other order types keep the usual rule: a new order replaces the old one.
- **Cancelling** ends the order; reagents the bot already holds stay with the bot.

## Meet

Press Meet (the addon button) once your enchant order is `ready` and you stand in the bot's capital.
- Outside the capital the bot answers "Meet me in Stormwind." (or Orgrimmar) and stays where it is.
- While the bot is in a dungeon, raid or battleground, or grouped with a real player, it answers "I'll come when I'm out." The request is kept: the bot comes once it is free.
- While it still needs materials, it answers "Still gathering" and the request is kept: bring the missing materials to the capital.
- Otherwise it answers "On my way." and walks to you from the capital inn.
- The request itself is not stored across a server restart: press Meet again after a restart.

When the bot reaches you it opens the trade (or joins the one you opened). If materials are still missing it takes them first in a materials trade: only the missing reagents, nothing else and no gold. Then it opens the enchant trade: put the item in the **Will not be traded** slot; the bot casts the enchant on it and you accept to finish. A trade left alone for about two minutes is retried, up to three tries, then the bot waits for Meet again. The order ends `done` once the item in your bags carries the enchant.

## Guild bank access

Every bot that joins a guild with at least one real player is moved to the guild's **bot rank** (the lowest by default), so all bots share one rank.

- **Your promotions stay:** promote or demote a bot in the normal guild window and it keeps that rank, also after a restart. A later rank change made in the addon moves every bot.
- **Open the tabs yourself:** the server does not open any bank tab for the bots. Open the tab(s) they should use to the bot rank in the guild bank window; bots then deposit into them. If every reaching tab refuses, the bot mails the items instead.
- **Same rules as players:** a tab open to the lowest rank is open to every guild member.
- **Guild gold:** orders with a `gold=` cap draw gold from the guild bank when [`AiPlayerbot.GuildOrderBankGold`](../server/settings/guild-orders.md#aiplayerbotguildorderbankgold) is on, the bot rank has the withdraw-gold right, and the order's giver had that right when giving it and still holds it. Auction purchases spend it before the bot's own gold; unspent gold is repaid at the next banker visit.

The addon shows the bot rank and the tabs it can reach in the order window's header. The header turns red when a bank tab is closed to the bots; open it (or pick a higher rank) before giving orders that need the bank. Guilds without an unlocked bank show no tabs.

The switch is [`TortoiseBots.World.GuildOrderBotRank`](../server/settings/guild-orders.md#tortoisebotsworldguildorderbotrank); with it off, every rank is left alone.

## Who may give orders

You must be a real player in the bot's guild, and your guild rank must be allowed to edit officer notes (set in the normal guild rank settings). Anyone else gets an error. Notes are only the permission check: orders are given in the addon, and anything written in officer notes is ignored.

## Known limitations

- A farm order works only nodes or water the bot can already see; move the bot near the herbs, ore or fishing spot first.
- A bot standing somewhere with no route to a banker or mailbox gives up that step; move it somewhere it can travel from.
- A shop or auction trip can still take the bot on a long walk.
- If a bot reports `bankdenied` even though the tab looks open, check the bot rank shown in the order header and open the tab to that rank again (or let the bot mail the items instead).
- An enchant order cannot replace a permanent enchant already on the item: the bot asks whether to replace it, then ends that Meet; bring an item without one, or remove the old enchant first.
- The order time limit, keep/restock and the materials-you-bring option are recorded but the Forever build does not act on them; an enchant order also ignores its `gold=` cap because it never buys.
