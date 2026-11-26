# AHBOT #304 Notes: the offline auction-house seller

Branch `feat/304-ahbot`. Ports TB's offline auction-house seller (`runtime/AhBotService.*`, `AhBotItemPool`,
`AhBotPricing`, `AhBotSellerAccount`, `runtime/policy/ah/AhBot*Policy.h`) to ForeverCore, keeping the organic bot
market (`TbHostAhMarket.cpp`) running beside it.

Owner change on top of the issue: **the seller is on by default** (`AiPlayerbot.AhBot.Enabled = 1` in the Forever
config; the Turtle build keeps TB's `0`). The switch still turns it off. The organic market's own gate
(`TortoiseBots.World.Auction`) is unchanged.

## What it does

- A dedicated seller account (`AiPlayerbot.AhBot.AccountName`, default `TBAHBOT`) is created on the first tick
  with a random password that is never stored or logged; `AiPlayerbot.AhBot.SellersPerFaction` characters per
  faction are created on it through `BotMgr::CreateCharacter` and never log in. They own the listings (so the
  client shows a seller and the core has a mailbox) and are repaired about every
  `AiPlayerbot.AhBot.SellerRepairIntervalSeconds`.
- Every `AiPlayerbot.AhBot.MinutesBetweenSellCycle` each house is topped up to
  `AiPlayerbot.AhBot.<Alliance|Horde|Neutral>.MinItems` (max `.MaxItems`), at most `.ItemsPerCycle` and
  `.MaxListingsPerTick`/`.TickBudgetUs` per world tick. Item choice is TB's weighted pool
  (`ListProportions`, `ListMultipliedItemIDs`, the listing filters); prices are TB's
  (`PriceMultiplier.*`, `PriceMinimumCenterBase.*`, stack rules).
- Listings are real `AuctionPosting`s in the core's house objects (`AddAuction`) with the item saved like a player
  posting, so the client, the organic bots' market scans and the buyout path all see them. Commodity listings
  store a unit price (`BuyoutOrUnitPrice`), item listings a total plus a minimum bid.
- Unsold seller listings are removed about 60 s before they would expire, as TB does (`ShouldRemoveOwn…`), so the
  seller mailbox only receives sale notices; `PurgeMail` deletes those with their attachments. A listing with a
  bid runs to the core's own expiry and becomes a sale.
- `.tb ahbot status|reload|empty|update`.

## Houses

ForeverCore's `AuctionHouseMgr` ids are 1 neutral, 2 alliance, 6 horde, 7 goblin (not TB's 1.12 ids). The seller
fills 1, 2 and 6, the same houses the core's own AHBot fills; with `AllowTwoSide.Interaction.Auction = 1` only the
neutral house is stocked. House 7 (goblin) is left to nobody, as before.

## Coexistence with the organic market (`TbHostAhBotPure.h`)

- At most 3 seller listings of one item per house, and at most 1 beside a player's/bot's listing of that item.
- The unit price is capped at 5× the cheapest foreign unit price of the item and never below the item's vendor
  sell price (the TB price applies under the cap). A TB price already below the bots' price is kept.
- A cycle whose random picks keep failing the rule stops instead of re-picking to the tick budget.

## Core AuctionHouseBot guard

While `AuctionHouseBot.Seller.Enabled` or `AuctionHouseBot.Buyer.Enabled` is set, the module seller logs one error
and does nothing, so the two never stock the same houses. `TortoiseBots` does not touch that config.

## Not ported

- TB's offline **buyer** (`AiPlayerbot.AhBot.Buyer.*`): still off/unbuilt; `.tb ahbot status` and
  [economy settings](../../docs/server/settings/economy.md) say so.
- TB's legacy owner-0 listing cleanup (no such listings exist on ForeverCore).
- TB's per-faction password rotation (the account password is random, used once, never stored).

## Files

| File | What |
| :--- | :--- |
| `forever/src/host/TbHostAhBot.h/.cpp` | the service: sell/expiry cycles, house ids and targets, core-AHBot guard, `.tb ahbot` |
| `forever/src/host/TbHostAhBotPure.h` | pure houses/coexistence/commodity/guard rules; test `tools/test_ahbot_seller_policy.cpp` |
| `forever/src/host/TbHostAhBotPool.h/.cpp` | TB item pool fed from ForeverCore `ItemTemplate` + loot/vendor/quest/craft data |
| `forever/src/host/TbHostAhBotPricing.h/.cpp` | TB pricing config from the `AiPlayerbot.AhBot.*` price keys |
| `forever/src/host/TbHostAhBotSeller.h/.cpp` | seller account, characters, registry, mail purge |
| `forever/src/TbScripts.cpp` | the world tick (slice build) and `.tb ahbot` |
| `ai/playerbot/PlayerbotAIConfig.cpp` | Forever-guarded default `kAhBotEnabledDefault = true` |
| `forever/tools/gen_aiplayerbot_conf.py` | `FOREVER_DEFAULTS["AiPlayerbot.AhBot.Enabled"] = 1`; regenerated conf + config-keys.md |
| `forever/sql/characters/2026_11_26_00_tb_ahbot_seller.sql` | `tortoise_bots_ahbot_seller` (the module also creates it) |
| `forever/tools/test_ahbot_seller_wiring.py` | wiring/guard/default test (`--mutate` must fail) |

## Verification

- `g++ -std=c++17 -Wall -Wextra -I. tools/test_ahbot_seller_policy.cpp` → PASS, 43 checks.
- `python3 -m unittest forever/tools/test_ahbot_seller_wiring.py` → OK; `--mutate` exits 1.
- `python3 forever/tools/gen_aiplayerbot_conf.py --check` → matches (707 keys, 528 wired).
- `python3 forever/tools/test_sql_delivery.py` (run in the batch).
- **Not run here:** the module/core build and any live server (the lead builds and live-tests).

## Live test plan

1. With `AiPlayerbot.AhBot.Enabled = 1` (default), on a world with no seller account: the log shows the account and
   then `seller characters: alliance 4, horde 4`; `.tb ahbot status` shows `ready` and growing house counts.
2. Browse the alliance (or neutral) house as a player: the seller's listings appear at TB prices; commodities show
   as commodities.
3. `.tb ahbot empty` removes them; after a cycle they come back.
4. Wait past `AiPlayerbot.AhBot.ListingExpireTimeInSecondsMin` (15 min default) without buying: the seller's
   listings disappear (`expired` counter), the seller mailbox stays small.
5. `AiPlayerbot.AhBot.Enabled = 0` + `.tb ahbot reload`: no new listings; existing ones stay and expire.
6. Enable `AuctionHouseBot.Seller.Enabled = 1` + restart: one error line and no seller listings.
7. With `TortoiseBots.World.Auction = 1` and bots online: both list; no item has more than 3 seller copies (or more
   than 1 beside a bot copy).
