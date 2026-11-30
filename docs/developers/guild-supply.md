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
3. Otherwise acquire: a craft order takes a missing reagent from the guild bank first, then crafts, then the auction house, then gathers (its own farm is the last resort); a buy order only uses the auction house. A craft reagent no local leg can source is delegated to another guild bot (below); only a refused delegation puts it on the need list.
4. With nothing to try for the order item itself, the order ends `cant` with reason `no source` (or a fishing-specific verdict). A craft recipe material with no leg is delegated, or goes on the need list when the delegation is refused (below).

The auction leg on a craft order follows `GuildOrderBankGold`: on (the shipped default) it funds from the guild bank first; off, the bot pays from its own purse, inside the order's `gold=` cap.

A farm order never reaches step 3's craft or auction legs: `IGatherCraftProvider::StepFarm` is its whole supply path — a mailed stack, a fishing spot or a node in sight — and `TickBotOrder` does not even ask the auction or recipe seams whether they could help. The `.tb guildorder create` command and the addon's preview refuse a farm order for an item a regular shop sells without a stock limit (`IsUnlimitedShopItem`, one pass over the core's loaded vendor store and creature spawns, no database read) with `nosource`, because such an item has nothing to farm and a farm order never buys. Only a spawned vendor's gold-priced row counts: a template with no spawn sells nothing, and a row that asks for currency or marks (extended cost) or is gated by a player condition is not stock on every shop's shelf.

Mail with cash on delivery is never an order's supply (`MailOffersOrderItem`): taking a COD attachment charges the bot the sender's price, so the order neither walks to that mail nor takes it. A farm order also ignores mail still in transit: `FarmDefersToMail` needs the attachment to have arrived before the bot walks to a mailbox, so a player package on its one-hour trip does not park the order — it gathers instead.

A full-bags farm order first tries `ai::MakeRoomForGuildOrderLoot` (`ai/playerbot/strategy/actions/LootRollAction.cpp`): it destroys grey items first, cheapest stack first, and never touches green or better, quest items, tools, ammo, reagents, keys, the hearthstone or bags. With nothing to destroy the order ends `cant` with reason `bagsfull`.

## Need list

`StepGatherOrCraft` reports each craft tick's recipe view in a `CraftSupplyReport`: the materials no leg could source (`blocked`, with the count still missing for the whole order) and whether another missing material still has a leg (`sourceableLeft`). `DecideCraftReagentStep` works the next sourceable material, and one no local leg can source is delegated to another guild bot; a refused delegation leaves it in the report as a blocked material.

`TickBotOrder` folds the report through `UpdateNeedList` (`runtime/GuildOrderNeedPolicy.h`): an entry the report no longer names leaves the list (the player delivered it, or the bot sourced it another way), a new one merges, and the row parks in `waiting`/`needitems` only when no other leg is left. A working row keeps the list and returns to `working` as soon as something is sourceable again. The list lives in `need_items`; `need_whispered` and `last_need_whisper` are the whisper cadence.

The whisper (`tb_order_need_items`) goes to the giver once per new or larger item/count while the giver is online; an offline giver is retried on a later tick. A shrink is silent. The addon row's `need` field carries the current list and the step history records the `needitems` transition.

Materials arrive from the bot's bags or its mailbox (the provider already collects order mail), from the guild bank through the craft order's bank leg, or from a sub-order's delivery. A sub-order's mail goes to its parent bot, whose mailbox reagent leg takes it; a bank delivery is withdrawn by the parent.

## Time limit, keep watch and bring

`TickGuildOrderWatches` runs once per world pass from `WorldScript::OnBeforeMapsUpdate`, before the bot pass (`forever/src/TbScripts.cpp`), and walks the store rows:

- **Worked time.** With a `working` row whose bot is online and alive, the pass folds the elapsed milliseconds into `workedTotalSec` (`AddWorkedSeconds`, saturating). The row is written at most once a minute and on every state change, so a restart loses at most that minute. Only rows in `working` count; a parked, delivering or stocked row does not.
- **Timeout.** `IsOrderTimeout` (`runtime/GuildOrderGiveUpPolicy.h`) ends the round when the chosen hours are spent. Anything the bot holds still goes to the guild: `TimeoutHoldsDelivery` keeps the row `delivering` with reason `timeout`, and `TickBotOrder` hands the stock to the bank or mail without restarting the source ladder. With nothing held the row ends `cant` / `timeout` at once. A round that ends cant drops the keep.
- **Resume.** The same pass arms every open non-enchant row whose bot is online. The working set is memory only, so this is also what resumes a row after a restart or a relog.
- **Keep watch.** A `stocked` row is checked once every ten minutes (`KeepCheckDue`). `GuildBankItemCount` sums the item over `guild_bank_item` joined to `item_instance`, because the core keeps the bank tabs private; the schema is probed once and an unreadable table reads as no stock. `KeepRearms` starts a round for `KeepMissing` and leaves the watch on, while stock at or above the target just refreshes the check time.
- **Bring resume.** A `waiting` / `needitems` craft row turns back to `working` when the bags and mailbox cover its ticked materials, and its need list follows the live shortfall until then.

A keep round that lands in the bank turns `stocked` (`StartKeepWatch`) instead of `done`; a mailed round drops the keep with the row, and so does a cant/noskill. `stockTarget` holds the ordered amount and `amount` is the current round's quota.

`bringItems` feeds `ReagentRequirement::ticked` in the craft leg. That reagent gets no sourcing leg, and the policy reports `NeedTicked` when only the giver's materials are short; the tick parks the row `waiting` / `needitems` with the shortfall. The gate matches the recipe's own reagents: the craft leg only ever sources those (a sub-craft runs from reagents already in the bags), so a ticked material deeper in a chain is not reached. The list counts the bags and the mailbox. Guild bank stock is not counted for the giver's share: the bank leg serves the recipe's own missing reagents, not the player's promise to bring one.

## Sub-orders

A craft order that runs out of sources for a reagent asks another guild bot to make or farm it. The decision stays pure in `forever/src/host/TbHostCraftOrderPure.h` (`Delegate`, `WaitForSub`; a component already delegated or on the parent's need list is skipped so the parent works the rest of the tree). The bookkeeping is `host/TbHostGuildOrderSubOrderStore.{h,cpp}`, the world half is `host/TbHostGuildOrderSubOrders.cpp`.

- `RequestSubOrder` queues one request per `(parent, item)`, keeping the larger count; a running child row for the item answers `Covered`. The depth limit (`AiPlayerbot.GuildOrderSubOrderDepth`, 1-16, default 3) and the branch item loop guard refuse before anything queues, and the parent takes the item on its need list when the delegation is refused.
- `BotMgr::Update` calls `guild_order_sub::Tick()` before the bot pass. It sweeps failed children, then drains due requests: one sorted roster per guild (resumed by guid across slices), at most `kSubOrderPlannerEvalsPerTick` candidate evaluations per tick shared by every request, and the rules, ranking and retry timers of `runtime/GuildOrderSubOrderPolicy.h`. A bot that can farm the item right there outranks one that knows the recipe, which outranks one that can only farm it; a bot with a running or stocked order keeps the request queued, and after `kSubOrderBusyScanLimit` busy-only scans the item goes on the need list.
- The placed child is a normal row with `parent_bot` and `root_giver` set, type Craft when the candidate knows the recipe else Farm. It works, delivers and reports like every order.
- Delivery is the normal provider: guild bank first, otherwise mail to the child's giver, which is its parent bot, so the parent's mailbox reagent leg can take it. A bank delivery is withdrawn by the parent through the core's own handler (`Guild::SwapItemsWithInventory`) at the next guild banker, then the child row is marked handed over.
- Status and addon rows carry the parent bot (`.tb guildorder list/status` and the `TBM:ORDER` parent field), and `ListOrdersForGuild` orders a parent before its children so the addon can indent them.
- `CancelOrder` takes the branch with it: an unfinished child is cancelled (and its own subtree with it), while a child already carrying its quota (`CancelledChildDeposits`) detaches into a top-level `delivering` row.
- A child that ends `cant`/`noskill` is swept once, merging its remainder into the parent's `needItems`; that entry is what parks the parent when nothing else is sourceable.
- `ReassignOrder` moves any row and re-points its children, so `.tb guildorder reassign <child> <newBot>` needs no separate sub-order path.

## Providers

`TbHostGuildOrders.h` defines three seams; the host installs its implementations and tests can replace them:

- **Gather/craft:** `HostGatherCraftProvider` uses the host profession errands (`host/TbHostProfession.cpp`), fishing (`host/TbHostGuildOrderFish.cpp`) and the bot's own recipe spells. A missing reagent comes from the guild bank first when `AiPlayerbot.GuildOrderBankWithdraw` is on, the order's bank lane is not denied, and a guild banker is within 300 yards; the bot walks to one it can see. The withdraw goes through the core's `HandleSplitGuildBankItemToInventory`, so the bot rank's tab right and its daily slot budget decide, and a refused tab sets the row's `needBankDenied` for ten minutes while the normal legs (sub-craft, auction, gather) run in the same tick. `tbhost::guild::BankItemCount` caches one `guild_bank_item` read per guild for 30 seconds, so the tick never queries per reagent. A node must already be within 150 yards; the bot does not plan a trip to a remote farm zone. Skinning is gated by `host/TbHostGuildOrderSkin.cpp`, which indexes `skinning_loot_template` at boot and lets the loot stack take a Working farm order's skin loot.
- **Auction:** `HostAuctionBuyProvider` is the order's counter leg; the rules are the pure policy in `runtime/GuildOrderAuctionPolicy.h`. A visit opens with a 20-minute travel cap, and the 120-second reach clock starts once a counter is within 100 yards. A leg still walking after either clock hands off with reason `noauctioneer` instead of following the bot around; a counter in interact range clears both clocks. The order tick closes a visit it did not use, which is what makes the next entry a new visit. One visit searches the listings once and buys what the miss and the budget allow, cheapest per unit and the smallest covering stack first (`PickAuctionListing`); a commodity is bought for exactly the miss, while a plain item stack larger than the miss is bought whole and its surplus goes back to the counter (see the relist paragraph below). A reagent's leg is entered at most twice a round: the first entry counts a visit, the second needs the first leg to have ended, and a third is refused. The banker leg funds the whole visit once (`PlannedAuctionVisitCost`), so several listings never mean several trips, and the buy pays the purse plus what the bank visit could still add, never past the order's `gold=` cap. Listings are filtered by `AiPlayerbot`'s reference ceiling (`ai::AhComputeMaxUnitPrice` over `tbhost::ah::UnitValue` and the vendor prices), so an order without `gold=` never pays an absurd listing.
- **Relist and its ledger:** an oversized purchase leaves a surplus, remembered per bot until the bought stack is in its bags; `TickBotOrder` then posts it at the counter before the order's next source step (`StepRelistOnAuction`). The price per unit is the larger of the bought unit price and the current lowest listing, rounded up, for the normal 8 hours, posted as a commodity because ForeverCore refuses stackable items in a plain item auction. The posting writes a row to `tortoise_bots_guild_relist` (`forever/sql/characters/2026_11_30_01_tb_guild_relist.sql`; the store creates the table itself when the migration is missing). A sale or an expiry returns gold or the stack by mail; `TickRelistLedger` (`host/TbHostGuildOrderQueues.cpp`) runs the relist mail read for every bot with a row and, once the bot has no working order, walks it to a guild banker to pay the gold and a whole returned stack into the guild bank. The mail match uses the commodity body's unit price and units sold, so a partial sale settles the row's gold and the rest of that listing is left to normal mail handling. A relist that cannot be posted (no counter, no money for the deposit, the handler refusing) leaves the surplus in the bot's bags: the host has no craft-leftover deposit pass yet.

- **Delivery:** `HostDeliveryProvider::Deliver` tries a guild-bank vault within 300 yards first, deposits whole stacks through the core's guild-bank handler, and otherwise mails the items. Mail recipients follow `DecideMailRecipient` (`host/TbHostGuildPure.h`): the giver when a player gave the order, else the guild leader only when that leader is a bot; a real player is never mailed by default. A sub-order's giver is its parent bot, so its bank-refused delivery lands in the parent's mailbox and that order's reagent leg takes it.

## Guild bank and gold

- Item withdrawals are the craft order's bank leg: `AiPlayerbot.GuildOrderBankWithdraw` (default `1`) turns it off, and a missing reagent is taken from the guild bank through the core's bank handler, all tabs, only the missing amount. The count is read once per guild from `guild_bank_item` joined to `item_instance` and cached for 30 seconds; the stacks themselves are read when the bot stands at a banker. A tab the bot rank may not open, or a daily slot budget already spent, answers "refused": the row keeps `needBankDenied` and a ten-minute stamp, and the normal legs run instead. A successful withdraw clears the denial. A parent also withdraws exactly a delivered sub-order's amount through the same handler (`Guild::SwapItemsWithInventory`) before the child row is marked handed over. Deposits still move whole stacks, and a bank that refuses a delivery makes the order mail the stock with reason `bankdenied`.
- Gold moves both ways through the core's own handlers (`tbhost::guild::DepositMoney` / `WithdrawMoney`, which build the guild-bank packets and call the session handlers: the rank right and the daily limit stay the core's). With `AiPlayerbot.GuildOrderBankGold` on (the shipped default), `HostAuctionBuyProvider` walks to a guild banker within 80 yards of the auctioneer and withdraws what the planned purchase needs that the bot does not already hold, within the order's cap; the rule is `tbhost::guild_order_supply` in `host/TbHostGuildOrderSupplyPure.h`. An order without a `gold=` cap never draws guild gold: the cap is the giver's own bound on the bank's exposure, whatever the giver's daily withdrawal limit. The giver's stored withdraw-gold right is re-checked live at each banker visit (demotion or leaving the guild stops the draw).
- A purchase pays guild gold first and the bot's own gold for the rest; the whole price counts against the `gold=` cap, which is the order's total auction spending. `RecordOrderPurchase` splits the purse delta and `NoteGuildGoldWithdrawn` records the draw. The core commits the transfer and the module writes the debt separately, so a record that cannot be written puts the copper back at the same banker, or parks it in the refund ledger when that deposit also fails (`host/TbHostGuildOrderGold.cpp`); an unrecorded draw is never spent.
- `host/TbHostGuildOrderQueues.cpp` is the refund queue: a row holding `guildGoldHeld` is walked to a guild banker and the money repaid; a repaid stub is deleted. Funds withdrawn for a pending auction purchase stay reserved while the buy is pending (`CanRefundOrderHeldGold`); once released, finished, or cancelled, the refund pass pays them back and reduces `guildGoldWithdrawn` alongside `guildGoldHeld` (`ApplyGuildGoldRefund`) so refunded copper never counts as spent against `gold=`.
- The same file owns `TickRelistLedger`, the relist ledger's idle pass. It settles the auction sale or expiry mail into the bot's hands wherever it stands, then — only while the bot has no working order — walks it to a guild banker and deposits the row's gold and a whole returned stack. The reserve is written before the bank is asked, so a crash between the two loses value rather than paying it twice; whatever the bank refuses goes back on the row, and a bot that left the row's guild drops it.
- Replacing an active order or cancelled refund stub while `guildGoldHeld > 0` moves the unspent debt atomically into `tortoise_bots_guild_order_refund` (`forever/sql/characters/2026_11_27_01_tb_guild_order_refund.sql`), or rejects the replacement if that table is unavailable, so no guild refund claim is lost. A reassign checks that table before its first write, then calls `MoveOrderRow`: the destination row, the child links that follow it, the refund carry a replaced target row needs and the source's refund stub (or its removal) go in one transaction and are read back. Memory follows the rows only when the read-back confirms them; a row the database cannot answer for is indeterminate, so the store reconciles just the rows that move touched (other orders and their auction reservations stay as they are) and the reassign answers from that second read. Every order-row write of the store is synchronous, so no earlier queued row write can land after a move and undo it. Held gold is therefore never both on the row and in the ledger, and the order never disappears after a restart.
- An unresolved reassign (the rows may have landed but cannot be confirmed) drops every row it touched from memory and re-reads the refund ledger; nothing pays held guild gold from a row the table may no longer hold. The pool reset refuses to delete a character that still holds guild gold or owes a refund, because the deletion takes the purse and the module rows that record the debt.
- The cap is `goldCap - (own gold spent + guild gold spent)` (`guild_order_supply::OrderCapRemaining`): guild gold still held is not spent yet. An order without `gold=` is uncapped for its own gold and never draws guild gold, and `gold=0` lets it spend nothing.

## Enchant orders

`host/TbHostGuildOrderEnchant.cpp` owns the enchant lifecycle; the row is one cast (`amount = 1`, `itemId` = the enchant spell) and `TickEnchantOrder` runs it from the bot manager pass. `TickBotOrder` returns before the item-order ladder for these rows.

- The reagent gate reads the bot's bags only. The build has no enchant farm or auction leg: a cast the bot cannot complete sits `waiting`/`needitems` until the giver trades the missing reagents or mails them. While the row runs, `IsItemNeededByGuildOrder` reserves the cast's reagents.
- `.tb guildorder create <bot> enchant <spell> [hours|inf] [gold=<copper>] [bring=<item>,<item>]` and the addon's enchant give both call `HandleEnchantCreate`; it checks catalogue membership, the bot's spell and Enchanting skill, and the `busy` rule, then stores the row with `state = Working`.
- `HandleEnchantMeet` checks the giver, the capital, the bot's availability and the Meet cooldown; a request the bot cannot take yet is remembered in memory. `TickEnchantOrder` then teleports the bot to the capital inn, walks it to the giver and runs the materials trade followed by the enchant trade through `ai::CheckMaterialsTrade` / `ai::CheckEnchantTrade`. The spell is recorded on the window with `TradeData::SetSpell`; after the accept and the close the giver's item is checked for the enchant id before the row ends `done`.
- Meet requests and trade sessions are memory only, so a restart drops them and the row waits again. `hours`, `gold=` and `bring=` are stored on the enchant row for transport parity, but an enchant order never buys or farms, so they do not change its path in this build.

## Permissions and the bot rank

- `host/TbHostGuildOrderAccess.cpp` implements the permission check (`MayGiveOrders`) and the access report. A real player in the bot's guild whose rank may edit officer notes may give orders.
- The switch is `TortoiseBots.World.GuildOrderBotRank` in `tortoisebots.conf`, not `AiPlayerbot.GuildOrderBotRank`.
- A bot joining a guild with a real player is moved to the stored bot rank (always a real rank above the guild master). At each world start `OpenBotBankTabForNextStart` grants the bot rank tab 1 in `guild_bank_right`: the deposit mask and the largest daily slot budget the field holds, never lowering an existing right or a positive limit the master set. The core loads tab rights once at startup, so the grant shows from the next start; `BuildAccessReport` reads the same rows and reports which tabs the bot rank reaches. Other tabs stay the master's call.
- `IsOrderBot` decides which characters the rank rule may touch: pool characters, online or offline, never a player's own character.
- **Management gate:** `BotRankBlocksManagement` is a cache read only (`host/TbHostGuildOrderAccess.cpp`), so no bot tick touches the roster or the database. It is true exactly when the guild has a real player member and the bots hold the bot rank. The world thread keeps it warm: the `GuildScript` add, remove and disband hooks, the `.tb guildorder rank` command and a startup sweep over the loaded guilds (it moves no member). The owner's `guild invite`, `guild promote`, `guild demote` and `guild remove` words are refused while it is set, and the bot answers with its own line; `guild join`, `guild leave` and `guild leader` are not roster changes and still run. An all-bot guild has no real player member, so the gate stays clear and its bots manage themselves.
- `AccessLine` (`host/TbAddonOrdersPure.h`) formats the access report into `TBM:ORDER_ACCESS`; no bank row means no tabs.

## Addon transport

`host/TbAddonOrders.cpp` registers the `order` verb on the TBM addon channel. It reshapes the read handlers (`host/TbHostGuildOrderRead.cpp`) into TBM lines so the two transports cannot drift, and mutates through the same store and permission gates as `.tb guildorder`. It advertises `guild-orders` and `guild-order-steps`, plus `guild-order-nobuy` only while `AiPlayerbot.GuildOrderPlayerBuy` is off.

- Farm and craft orders are accepted. A player Buy order is accepted while the switch is on and refused with `buy-disabled` while it is off; the same gate covers the give, the preview and the search, so the three cannot disagree.
- An enchant give and Meet are replayed through the `.tb guildorder` handlers over a capturing `ChatHandler` that names the requester's session, so permissions, the `busy` rule, the reagent gate and the trade handshake are one implementation. The addon answers are `TBM:ACTION_ACK|order|bot:<Bot>|1|enchant` and `...|meet coming|later|gathering`, or the host refusal code as `TBM:ACTION_ERR`.
- Per-bot enchant search maps the read handler's `orderitem` spell rows to `TBM:ORDER_ENCHANT`; a guild-wide enchant search maps `orderwho` rows. `host/TbAddonOrdersPure.h` owns those shapes.
- Search, preview, list, access and steps are read-only. Search returns at most 30 rows, usable rows first, then by name match, then name.
- `.tb guildorder` remains the GM/debug path for the same store and takes the same enchant options (`hours`, `gold=`, `bring=`), which are stored on the row.

## Step history

`OrderHistory` (in `TbHostGuildOrderRead.cpp`) keeps up to 16 entries per bot, memory only. `GiveOrder` appends one entry per `(state, reason, supplyStep, supplyItemId)` change; `.tb guildorder steps` and the addon's `order <bot> steps` read it oldest first with an age in seconds. It is not persisted, so a restart, a new order or a reassign starts empty.

## Not in this build

The farm-zone planner described in the Turtle order engine is not compiled here; its host file is replaced by the single store, the providers above and the addon refusal paths. The host also has no craft-leftover deposit pass: a bought reagent the craft did not consume, or a surplus whose relist was refused, stays in the bot's bags.

The nearby-management errand (`guild manage nearby`) is not registered here either: the legacy action is outside the slice, so no bot promotes, demotes or invites members on its own. The owner's whispered roster words above are the only path, and the management gate refuses those in a mixed guild.
