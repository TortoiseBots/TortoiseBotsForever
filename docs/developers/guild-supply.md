---
id: developers-guild-supply
title: Guild Supply Chain
category: developers
summary: "How the Forever host runs guild orders: store, step policy, providers, delivery, permissions and the addon transport."
tags: [developer, guild-orders, guild-bank, supply]
relates_to:
  - play-guild-orders
  - developers-architecture
  - developers-host-api
---

# Guild Supply Chain

The Forever build runs guild orders in the host, not in the legacy order actions. This page names the pieces and the rules they enforce.

## Store and contract

- `forever/src/host/TbHostGuildOrders.cpp` owns the order store. Rows live in the characters table `tortoise_bots_guild_order` (`forever/sql/characters/2026_11_20_01_tb_guild_orders.sql`). Every characters read is guarded by `information_schema` first, because the core aborts the world on a missing table or column; a missing table disables orders with one log line naming the migration.
- `runtime/GuildOrderContract.h` is the shared record (`OrderRecord`), the state and reason enums, and the token formatters both the `.tb` verbs and the addon use.
- `LoadOrders` reads the rows once at world start. `GiveOrder` writes a row and feeds the step history (below). `SetOrderWorking` starts and stops the per-bot tick.

## Per-tick step choice

`TickBotOrder` runs on the world thread from the bot manager's per-bot pass. It builds an input from the bot's bags, its profession knowledge, the auctioneer and delivery reach, and calls the pure policy in `runtime/GuildOrderWorkPolicy.h`:

1. Count `delivered + in bags` against the ordered amount.
2. When the amount is reached, deliver to the guild bank, else by mail.
3. Otherwise acquire: a craft order tries craft, then the auction house, then gather (its own farm is the last resort); a missing reagent it cannot source is delegated to another guild bot.

The auction leg on a craft order runs with `GuildOrderBankGold=0` too: the bot then pays from its own purse, inside the order's `gold=` cap.

A farm order never reaches step 3's craft or auction legs: `IGatherCraftProvider::StepFarm` is its whole supply path — a mailed stack, a fishing spot or a node in sight — and `TickBotOrder` does not even ask the auction or recipe seams whether they could help. The `.tb guildorder create` command and the addon's preview refuse a farm order for an item a regular shop sells without a stock limit (`IsUnlimitedShopItem`, one pass over the core's loaded vendor store and creature spawns, no database read) with `nosource`, because such an item has nothing to farm and a farm order never buys. Only a spawned vendor's gold-priced row counts: a template with no spawn sells nothing, and a row that asks for currency or marks (extended cost) or is gated by a player condition is not stock on every shop's shelf.

Mail with cash on delivery is never an order's supply (`MailOffersOrderItem`): taking a COD attachment charges the bot the sender's price, so the order neither walks to that mail nor takes it. A farm order also ignores mail still in transit: `FarmDefersToMail` needs the attachment to have arrived before the bot walks to a mailbox, so a player package on its one-hour trip does not park the order — it gathers instead.

A full-bags farm order first tries `ai::MakeRoomForGuildOrderLoot` (`ai/playerbot/strategy/actions/LootRollAction.cpp`): it destroys grey items first, cheapest stack first, and never touches green or better, quest items, tools, ammo, reagents, keys, the hearthstone or bags. With nothing to destroy the order ends `cant` with reason `bagsfull`.

## Sub-orders

A craft order that runs out of sources for a reagent asks another guild bot to make or farm it. The decision stays pure in `forever/src/host/TbHostCraftOrderPure.h` (`Delegate`, `WaitForSub`; a component already delegated or on the parent's need list is skipped so the parent works the rest of the tree). The bookkeeping is `host/TbHostGuildOrderSubOrderStore.{h,cpp}`, the world half is `host/TbHostGuildOrderSubOrders.cpp`.

- `RequestSubOrder` queues one request per `(parent, item)`, keeping the larger count; a running child row for the item answers `Covered`. The depth limit (`AiPlayerbot.GuildOrderSubOrderDepth`, 1-16, default 3) and the branch item loop guard refuse before anything queues, and the parent then takes the item on its need list.
- `BotMgr::Update` calls `guild_order_sub::Tick()` before the bot pass. It sweeps failed children, then drains due requests: one sorted roster per guild (resumed by guid across slices), at most `kSubOrderPlannerEvalsPerTick` candidate evaluations per tick shared by every request, and the rules, ranking and retry timers of `runtime/GuildOrderSubOrderPolicy.h`. A bot that can farm the item right there outranks one that knows the recipe, which outranks one that can only farm it; a bot with a running or stocked order keeps the request queued, and after `kSubOrderBusyScanLimit` busy-only scans the item goes on the need list.
- The placed child is a normal row with `parent_bot` and `root_giver` set, type Craft when the candidate knows the recipe else Farm. It works, delivers and reports like every order.
- Delivery is the normal provider: guild bank first, otherwise mail to the child's giver, which is its parent bot, so the parent's mailbox reagent leg can take it. A bank delivery is withdrawn by the parent through the core's own handler (`Guild::SwapItemsWithInventory`) at the next guild banker, then the child row is marked handed over.
- Status and addon rows carry the parent bot (`.tb guildorder list/status` and the `TBM:ORDER` parent field), and `ListOrdersForGuild` orders a parent before its children so the addon can indent them.
- `CancelOrder` takes the branch with it: an unfinished child is cancelled (and its own subtree with it), while a child already carrying its quota (`CancelledChildDeposits`) detaches into a top-level `delivering` row.
- A child that ends `cant`/`noskill` is swept once, merging its remainder into the parent's `needItems`. The full need-list workflow (whisper, clear, resume) is still separate work.
- `ReassignOrder` moves any row and re-points its children, so `.tb guildorder reassign <child> <newBot>` needs no separate sub-order path.

## Providers

`TbHostGuildOrders.h` defines three seams; the host installs its implementations and tests can replace them:

- **Gather/craft:** `HostGatherCraftProvider` uses the host profession errands (`host/TbHostProfession.cpp`), fishing (`host/TbHostGuildOrderFish.cpp`) and the bot's own recipe spells. A node must already be within 150 yards; the bot does not plan a trip to a remote farm zone. Skinning is gated by `host/TbHostGuildOrderSkin.cpp`, which indexes `skinning_loot_template` at boot and lets the loot stack take a Working farm order's skin loot.
- **Auction:** `HostAuctionBuyProvider::StepBuyOnAuction` finds the nearest faction auctioneer within 300 yards, walks to it, queries the item's listings once, and buys the first affordable listing through `ai::DecideAhBuy` (`ai/playerbot/policy/ah/AhBuyPolicy.h`). It never re-lists a surplus and has no reach-deadline/camping logic. Before the purchase it funds the visit from the guild bank (see below), and the buy may cost the purse plus what the bank visit could still add, never past the order's `gold=` cap. Both the probe and the buy set `AhBuyInput::maxUnitPrice` from the item's reference (`ai::AhComputeMaxUnitPrice` over `tbhost::ah::UnitValue` and the vendor prices), so an order without `gold=` never pays an absurd listing.
- **Delivery:** `HostDeliveryProvider::Deliver` tries a guild-bank vault within 300 yards first, deposits whole stacks through the core's guild-bank handler, and otherwise mails the items. Mail recipients follow `DecideMailRecipient` (`host/TbHostGuildPure.h`): the giver when a player gave the order, else the guild leader only when that leader is a bot; a real player is never mailed by default. A sub-order's giver is its parent bot, so its bank-refused delivery lands in the parent's mailbox and that order's reagent leg takes it.

## Guild bank and gold

- Orders deposit items. The only withdrawal is a parent collecting a delivered sub-order: it takes exactly the child's delivered amount back through the core's own bank handler (`Guild::SwapItemsWithInventory`, which enforces the rank right). Outside that hand-over no order reads bank stock, so `AiPlayerbot.GuildOrderBankWithdraw` is not read.
- Gold moves both ways through the core's own handlers (`tbhost::guild::DepositMoney` / `WithdrawMoney`, which build the guild-bank packets and call the session handlers: the rank right and the daily limit stay the core's). With `AiPlayerbot.GuildOrderBankGold` on, `HostAuctionBuyProvider` walks to a guild banker within 80 yards of the auctioneer and withdraws what the planned purchase needs that the bot does not already hold, within the order's cap; the rule is `tbhost::guild_order_supply` in `host/TbHostGuildOrderSupplyPure.h`. An order without a `gold=` cap never draws guild gold: the cap is the giver's own bound on the bank's exposure, whatever the giver's daily withdrawal limit. The giver's stored right is re-checked live at each banker visit (demotion or departure stops the draw). The walk lives in `host/TbHostGuildOrderBankerLeg.cpp`, which keeps the leg between ticks and is resumed by the buy step *before* it checks the auctioneer: the auctioneer is out of reach for the whole walk, so checking it first sent the bot back and it never withdrew. The leg is bounded (`kBankerTopUpTrips` trips, each walk no longer than `kBankerTopUpWalkMs`); when it gives up, that listing is refused the bank (`GuildGoldTopUpAllowed`), the order records `bankdenied`, and one log line says so — the bot buys with its own purse or the leg moves down the ladder instead of walking banker -> auctioneer forever. Bank gold funds only an order whose giver held the withdraw-gold right when it was created: the flag is read then, stored as `giver_can_withdraw` (`forever/sql/characters/2026_11_27_02_tb_guild_order_giver_withdraw.sql`), and a row without it counts as not allowed. One top-up per listing: a visit that moves nothing is not repeated for the same auction, and the buy uses the bot's own gold. 80 yards keeps the auctioneer in reach on the way back, so the bot is never stranded at the bank.
- A purchase pays guild gold first and the bot's own gold for the rest; the whole price counts against the `gold=` cap, which is the order's total auction spending. `RecordOrderPurchase` splits the purse delta and `NoteGuildGoldWithdrawn` records the draw. The core commits the transfer and the module writes the debt separately, so a record that cannot be written puts the copper back at the same banker, or parks it in the refund ledger when that deposit also fails (`host/TbHostGuildOrderGold.cpp`); an unrecorded draw is never spent.
- `host/TbHostGuildOrderQueues.cpp` is the refund queue: a row holding `guildGoldHeld` is walked to a guild banker and the money repaid; a repaid stub is deleted. Funds withdrawn for a pending auction purchase stay reserved while the buy is pending (`CanRefundOrderHeldGold`); once released, finished, or cancelled, the refund pass pays them back and reduces `guildGoldWithdrawn` alongside `guildGoldHeld` (`ApplyGuildGoldRefund`) so refunded copper never counts as spent against `gold=`.
- Replacing an active order or cancelled refund stub while `guildGoldHeld > 0` moves the unspent debt atomically into `tortoise_bots_guild_order_refund` (`forever/sql/characters/2026_11_27_01_tb_guild_order_refund.sql`), or rejects the replacement if that table is unavailable, so no guild refund claim is lost. A reassign checks that table before its first write, then calls `MoveOrderRow`: the destination row, the child links that follow it, the refund carry a replaced target row needs and the source's refund stub (or its removal) go in one transaction and are read back. Memory follows the rows only when the read-back confirms them; a row the database cannot answer for is indeterminate, so the store reconciles just the rows that move touched (other orders and their auction reservations stay as they are) and the reassign answers from that second read. Every order-row write of the store is synchronous, so no earlier queued row write can land after a move and undo it. Held gold is therefore never both on the row and in the ledger, and the order never disappears after a restart.
- An unresolved reassign (the rows may have landed but cannot be confirmed) drops every row it touched from memory and re-reads the refund ledger; nothing pays held guild gold from a row the table may no longer hold. The pool reset refuses to delete a character that still holds guild gold or owes a refund, because the deletion takes the purse and the module rows that record the debt.
- The cap is `goldCap - (own gold spent + guild gold spent)` (`guild_order_supply::OrderCapRemaining`): guild gold still held is not spent yet. An order without `gold=` is uncapped for its own gold and never draws guild gold, and `gold=0` lets it spend nothing.

## Permissions and the bot rank

- `host/TbHostGuildOrderAccess.cpp` implements the permission check (`MayGiveOrders`) and the access report. A real player in the bot's guild whose rank may edit officer notes may give orders.
- The switch is `TortoiseBots.World.GuildOrderBotRank` in `tortoisebots.conf`, not `AiPlayerbot.GuildOrderBotRank`.
- A bot joining a guild with a real player is moved to the stored bot rank (always a real rank above the guild master). The server does not open bank tabs on the bots' behalf: `BuildAccessReport` reads the tab minimum ranks from `guild_bank_tabs` and reports which tabs the bot rank reaches, so a permission the master has not granted shows as denied.
- `IsOrderBot` decides which characters the rank rule may touch: pool characters, online or offline, never a player's own character. There is no warmed "management gate": the rank reach is a read-only report, and the guild-management commands are not blocked by the module.
- `AccessLine` (`host/TbAddonOrdersPure.h`) formats the access report into `TBM:ORDER_ACCESS`; no bank row means no tabs.

## Addon transport

`host/TbAddonOrders.cpp` registers the `order` verb on the TBM addon channel. It reshapes the read handlers (`host/TbHostGuildOrderRead.cpp`) into TBM lines so the two transports cannot drift, and mutates through the same store and permission gates as `.tb guildorder`. It advertises `guild-orders`, `guild-order-steps` and `guild-order-nobuy`.

- Farm and craft orders are accepted. A Buy order is refused with `buy-disabled`; an enchant order is refused as not available on this server.
- Search, preview, list, access and steps are read-only. Search returns at most 30 rows, usable rows first, then by name match, then name.
- `.tb guildorder` remains the GM/debug path for the same store.

## Step history

`OrderHistory` (in `TbHostGuildOrderRead.cpp`) keeps up to 16 entries per bot, memory only. `GiveOrder` appends one entry per `(state, reason, supplyStep, supplyItemId)` change; `.tb guildorder steps` and the addon's `order <bot> steps` read it oldest first with an age in seconds. It is not persisted, so a restart, a new order or a reassign starts empty.

## Not in this build

The full need-list workflow (whisper, clear and resume), keep/restock rounds, the order time limit, general guild bank item withdrawals beyond a sub-order hand-over, the relist ledger and the farm-zone planner described in the Turtle order engine are not compiled here; their host files are replaced by the single store, the providers above and the addon refusal paths.
