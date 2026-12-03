# AHBOT #304 Notes: the offline auction-house seller

Branch `feat/304-ahbot`. Ports TB's offline auction-house seller (`runtime/AhBotService.*`, `AhBotItemPool`,
`AhBotPricing`, `AhBotSellerAccount`, `runtime/policy/ah/AhBot*Policy.h`) to ForeverCore, keeping the organic bot
market (`TbHostAhMarket.cpp`) running beside it.

Owner change on top of the issue: **the seller is on by default** (`AiPlayerbot.AhBot.Enabled = 1` in the Forever
config; the Turtle build keeps TB's `0`). The switch still turns it off. The organic market's own gate
(`TortoiseBots.World.Auction`) ships on as well, so a fresh server fills its houses from both sides.

## What it does

- A dedicated seller account (`AiPlayerbot.AhBot.AccountName`, default `TBAHBOT`) is created on the first tick
  with a random password that is never stored or logged; `AiPlayerbot.AhBot.SellersPerFaction` characters per
  faction are created on it through `BotMgr::CreateCharacter` and never log in. They own the listings (so the
  client shows a seller and the core has a mailbox) and are repaired about every
  `AiPlayerbot.AhBot.SellerRepairIntervalSeconds`.
- Every `AiPlayerbot.AhBot.MinutesBetweenSellCycle` each house is topped up to
  `AiPlayerbot.AhBot.<Alliance|Horde|Neutral>.MinItems` (max `.MaxItems`), at most `.ItemsPerCycle` and
  `.MaxListingsPerTick`/`.TickBudgetUs` per world tick. The ForeverCore default is **300 per house** (a few hundred
  listings is what an average client browses smoothly; the Turtle build keeps TB's 3000), shipped through the
  Forever config generator. Item choice is TB's weighted pool (`ListProportions`, `ListMultipliedItemIDs`, the
  listing filters); prices are TB's (`PriceMultiplier.*`, `PriceMinimumCenterBase.*`, stack rules).
- Listings are real `AuctionPosting`s in the core's house objects (`AddAuction`) with the item saved like a player
  posting, so the client, the organic bots' market scans and the buyout path all see them. Commodity listings
  store a unit price (`BuyoutOrUnitPrice`), item listings a total plus a minimum bid.
- Unsold seller listings are removed about 60 s before they would expire, as TB does (`ShouldRemoveOwn…`), so the
  seller mailbox only receives sale notices; `PurgeMail` deletes those with their attachments. A listing with a
  bid runs to the core's own expiry and becomes a sale.
- `.tb ahbot status|reload|empty|update`, and the player-facing `.bot ah ...` (alias `.bot ahbot`) with TB's
  GameMaster gate (ForeverCore's command permission instead of TB's security level).
- The observability daemon's AH-bot section reads the same registry table. Its mail-rate query is fixed for
  ForeverCore: the sold/won classes are matched at both subject endings (`:0:2` on 1.12, `:0:2:…` here) and the
  1.12-only `isDeleted` filter is gone (the seller never reads or deletes its mail); a missing registry table
  says so instead of "AH bot is not available".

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

## The offline buyer (TBF #358)

`AiPlayerbot.AhBot.Buyer.Enabled` (default `0`) makes the seller's own characters buy players' listings out at
TB's fair price, or bid on them when `Buyer.BidAgainstPlayers` is on (both off by default; the
`PlayerbotAIConfig` keys and `AiPlayerbot.AhBot.MinutesBetweenBuyCycle` were already read).

- Candidates (`TbHostAhBotBuyerPure.h`): a player's listing with a buyout (or, with `Buyer.BidAgainstPlayers` on,
  only a minimum bid), older than `Buyer.MinListingAgeSeconds`, still running, not owned by a seller character or
  the seller account, and not bid on by one. The current bidder must be offline: a buyout writes the sale's mail
  inside its transaction, and `MailDraft::SendMailTo` hands mail to a connected receiver's mailbox at once, before
  the commit, so a connected party could claim gold from a sale that rolled back. A buyout also waits for the poster
  (his sold mail is written the same way); a bid writes the poster nothing, so an online poster is a bid candidate
  and gets the core's owner-bid notification at once. Ownership is a tri-state (`OwnerKind`, the poster classified
  whether or not he is online so an online pool bot stays pool): `guild::ClassifyPoolOwnership` says Player only
  when the character cache and the login account lookup both name the account; a failed lookup stays Unknown (and is
  not cached), and Unknown is never bought. Pool bots' listings are skipped unless `Buyer.IncludeBotListings = 1`
  (TB parity; the default keeps conjured buyer gold from turning back into pool gold).
- The scan (`EnqueueBuyCycle`) is a bounded step of the tick slice: a house's listing ids are read into an index
  once per sweep, the tick budget is checked before every unit of work (an index chunk, one listing), and a
  step that runs out of budget resumes on the next tick: the cursor at the same id, and a partial index build at
  the map node it stopped on (a chunk per tick, never a walk from the beginning). Each cycle examines at most
  `kBuyerScanCap` entries per house and stops on the first listing it did not examine once its candidate queue is
  full, so a later affordable listing is reached by the next cycle instead of being skipped for a whole sweep.
  A sweep starts at a rotated position and wraps once, so every id is examined and the ids after the start are
  reached first. Owner verdicts are memoised per account for the cycle (`kOwnerLookupsPerTick` new lookups a
  tick, `kOwnerLookupRetryMs` backoff after a failed one), so a degraded login database sees a few lookups a tick
  instead of one per listing. There is no ordered seek into the core's house map, so a resumed rebuild keeps
  the iterator of the node it stopped on and reads it only after that node is found in the house again (an
  erased node invalidates it, so that build starts over); each tick copies one `kBuyerIndexChunk` of ids, and
  the whole rebuild is one linear walk per sweep, no database work.
- Price: `Pricing::BuyerFairValuePerUnit` = TB's `CalculateBuyerFairValuePerUnit` with
  `Buyer.AcceptablePriceModifier`; a commodity's whole price is unit price x items. The vendor overpay guard
  reads the pool's existing `npc_vendor` set (`ItemPool::IsVendorItem`, no second query) and never pays above
  what a vendor pays for the whole stack (`VendorStackValue`: the per-item sell price times the item count);
  trade goods are exempt.
- **Bids.** `EvaluateAhBotBuyerCandidate` answering `Bid` is acted on when
  `Buyer.BidAgainstPlayers` is on (default off): the outbid bidder is mailed his money back, the seller character
  becomes the bidder at the rule's amount (the minimum bid or next increment, or the whole fair value with
  `Buyer.AlwaysBidMaxCalculatedPrice`), and an online poster gets the core's owner-bid notification at once. A listing with only a minimum bid is a candidate under the same
  switch and is counted `SkippedBid=` only while it is off; a bid verdict on a buyout listing that the price
  refuses is counted `SkippedPrice=`, so `SkippedBid=` counts configuration exclusions only. The core has no
  public offline `PlaceBid`, so the module writes the auctionhouse row and the bidder-history row itself (the
  columns the core's own `CHAR_UPD_AUCTION_BID` writes, plus `INSERT IGNORE` into `auction_bidders`). `_playerBidderAuctions` is left without the
  seller character on purpose: its only reader is a connected player's own bid list, and the buyer's characters
  never log in; a restart rebuilds the in-memory set from `auction_bidders`, and removing an auction erases an
  absent id as a no-op. The bid is journaled and evidence-checked like a buyout (see below), and a listing an
  offline seller character already bids on is never bid on again (`bidderIsSeller`).
- The buyout is the core's own buyout sequence (`AuctionBotBuyer::BuyEntry`, `HandleAuctionPlaceBid`) in ONE
  transaction through the core's own calls: previous non-seller bidder refunded (`SendAuctionOutbid`), a copy of
  the posting with `Bidder`/`BidAmount` set for `SendAuctionSold`, and the listing removed (`RemoveAuction`) as
  the transaction's LAST statement. The bought items are deleted through the item lifecycle
  (`FSetState(ITEM_REMOVED)`/`SaveToDB`) only once that transaction is confirmed: `SaveToDB` destroys the Item
  object, so it cannot run while a rejected settlement might still put the listing back. A cleanup that fails
  leaves item rows no auction names (the auction row is already gone), never a second payout.
- Why the delete is last: the pinned core's `MySQLConnection::Execute` reconnects on a lost connection and
  retries the statement on a new autocommit connection, so a transaction can split into a rolled-back head and a
  committed tail. With the delete last, every committed tail contains it, so an auction row still in the
  database proves nothing of the buyout was paid, and putting the listing back cannot pay twice. The opposite
  split - the delete committing with the refund and the sold mail rolled back - is repaired from the journal
  (see below); the residual core risk is the retried statement itself, listed under the known limit.
- Neither the commit answer nor the delete is proof of a sale: `MySQLConnection::ExecuteTransaction` ignores the
  result of its `COMMIT`, so a connection lost at that point still answers true, and a split can commit the
  delete while the payouts roll back. Every settlement is journaled first (`tortoise_bots_ahbot_buyout`, created
  by the module, its `kind` column saying buyout or bid); after the transaction one read says whether it landed.
  A buyout reads the auction row and both payout mails (`TbCharStore::BuyoutEvidenceFor`); the sale is counted
  (`Bought=`, `Spent=`) only when the row is gone and both mails exist, a row still there means nothing landed
  and the extracted node goes back with its journal row dropped, and a missing mail is rebuilt from the journal
  row (the core's own subject/body builders) and sent as a single directly committed statement, then checked on
  the next tick. A bid reads the auctionhouse row's bidder and amount and the refund mail
  (`TbCharStore::BidEvidenceFor`): the bid is counted (`Bids=`) only when the row names the seller character and
  the refund is there; a row still on the previous bidder with no refund mail is put back untouched, and once
  the refund landed the row is written to match it (`PersistBid`) instead of refunding the same bidder again. A
  restart calls `RecoverBuyouts` before any buy: a buyout row whose auction row is still there is dropped, a row
  whose row is gone gets its missing mail and its items removed by the stored guids; a bid row is finished the
  same way, with the bid written where its refund already went out. Recovery runs only while the buyer is
  enabled: with it off nothing reads or writes the journal, so the table is not probed at all (a characters
  database that is down is not asked on every world tick) and rows a previous run left behind are finished the
  next time the buyer is on. A read that does not
  answer keeps the settlement (and its listing) held, stops new listings (logged on the first failure and every
  20th) and is retried every 30 s for as long as it takes: it is never given up, because that would leave the
  auction in the database but out of the live house, where its seller cannot cancel it. Every held auction is
  resolved on its own: one whose transaction has not answered, or one inside its 30 s retry delay, is skipped in
  place and the entries behind it are still checked, restored or counted on the same tick. At most four
  settlements are read a tick, so a burst of resolved commits cannot hold the world thread.
- Known limit (core limitation, tracked as Karrz1/ForeverCore#424): the pinned core splits a transaction at a
  lost connection and retries the remaining statements one by one on an autocommit connection, and
  `ExecuteTransaction` discards a failed `COMMIT`. The journal and the mail read-back make every split outcome
  recoverable (the missing payout is sent again and the sale is not counted before it is durable), with one
  residual: a statement the core retries after its reply was lost can have committed, so a repaired payout mail
  can in principle be written twice; the evidence check before each send is what keeps that to the retry window
  itself. When the journal row cannot be read, a restore can still happen with part of the tail committed and the
  row present, which the next start repairs the same way. The core's own buyer and player buyouts share the path
  and end half-applied the same way. The fix belongs in the core: fail a transaction whose connection was lost
  instead of retrying one statement, publish mail only after a confirmed `COMMIT` (a mailbox loaded at login has
  no reload, so a player who logs in between a mail write and the commit sees the payout only after relogging),
  and report the `COMMIT` result. Gold to the poster is conjured as TB and the core AHBot do.
- The scan gives each house at most one pass per buy cycle (`NextBuyScanAction`): a house whose sweep
  completed is finished and the scan moves to the next house before the index is read again; the next cycle
  (the next configured interval) re-reads it from a new rotation.

## Not ported

- TB's legacy owner-0 listing cleanup (no such listings exist on ForeverCore).
- TB's per-faction password rotation (the account password is random, used once, never stored).

## Files

| File | What |
| :--- | :--- |
| `forever/src/host/TbHostAhBot.h/.cpp` | the service: sell/expiry cycles, house ids and targets, core-AHBot guard, `.tb ahbot` |
| `forever/src/host/TbHostAhBotPure.h` | pure houses/coexistence/commodity/guard rules; test `tools/test_ahbot_seller_policy.cpp` |
| `forever/src/host/TbHostAhBotBuyerPure.h` | pure buyer candidate/price/verdict rules; test `forever/tools/test_ahbot_buyer_policy.cpp` |
| `forever/src/host/TbHostAhBotPool.h/.cpp` | TB item pool fed from ForeverCore `ItemTemplate` + loot/vendor/quest/craft data |
| `forever/src/host/TbHostAhBotPricing.h/.cpp` | TB pricing config from the `AiPlayerbot.AhBot.*` price keys |
| `forever/src/host/TbHostAhBotSeller.h/.cpp` | seller account, characters, registry, mail purge |
| `forever/src/TbScripts.cpp` | the world tick (slice build) and `.tb ahbot` |
| `forever/src/host/player/TbPlayerCmd.cpp` | the player-facing `.bot ah` / `.bot ahbot`, GameMaster-gated |
| `ai/playerbot/PlayerbotAIConfig.cpp` | Forever-guarded defaults: `kAhBotEnabledDefault = true`, `kAhBotHouseMin/MaxItemsDefault = 300` |
| `forever/tools/gen_aiplayerbot_conf.py` | `FOREVER_DEFAULTS`: seller on, house targets 300; regenerated conf + config-keys.md |
| `forever/sql/characters/2026_11_26_00_tb_ahbot_seller.sql` | `tortoise_bots_ahbot_seller` (the module also creates it) |
| `forever/sql/characters/2026_11_27_00_tb_ahbot_buyout.sql` | `tortoise_bots_ahbot_buyout`, the buyer's settlement journal (the module also creates it) |
| `tools/observability/internal/armory/auctions.go` | the daemon's AH-bot mail-rate query and the missing-registry note |
| `forever/tools/test_ahbot_seller_wiring.py` | wiring/guard/default/alias test (`--mutate` must fail) |
| `forever/tools/test_ahbot_buyer_wiring.py` | buyer write order/no-DB/budget/default test (`--mutate` must fail) |

## Verification

- `g++ -std=c++17 -Wall -Wextra -I. tools/test_ahbot_seller_policy.cpp` → PASS, 43 checks.
- `g++ -std=c++17 -O1 -Wall -Wextra -I. forever/tools/test_ahbot_buyer_policy.cpp` → PASS, 52 checks.
- `python3 -m unittest forever/tools/test_ahbot_seller_wiring.py` → OK; `--mutate` exits 1.
- `python3 -m unittest forever/tools/test_ahbot_buyer_wiring.py` → OK; `--mutate` exits 1.
- `python3 forever/tools/gen_aiplayerbot_conf.py --check` → matches (707 keys, 528 wired; house targets 300).
- `python3 tools/verify_config_defaults.py` and `tools/verify_command_docs.py` → OK (`.bot ah`/`ahbot` documented).
- `cd tools/observability && go test ./internal/armory/` → ok.
- `python3 forever/tools/test_sql_delivery.py` (run in the batch).
- **Not run here:** the module/core build and any live server (the lead builds and live-tests).

## Live test plan

1. With `AiPlayerbot.AhBot.Enabled = 1` (default), on a world with no seller account: the log shows the account and
   then `seller characters: alliance 4, horde 4`; `.tb ahbot status` shows `ready` and growing house counts
   (target 300 per house).
2. Browse the alliance (or neutral) house as a player: the seller's listings appear at TB prices; commodities show
   as commodities. A GM's `.bot ah status` prints the same line as `.tb ahbot status`; a non-GM gets
   `refused not-admin`.
3. `.tb ahbot empty` (or `.bot ah empty`) removes them; after a cycle they come back.
4. Wait past `AiPlayerbot.AhBot.ListingExpireTimeInSecondsMin` (15 min default) without buying: the seller's
   listings disappear (`expired` counter), the seller mailbox stays small.
5. `AiPlayerbot.AhBot.Enabled = 0` + `.tb ahbot reload`: no new listings; existing ones stay and expire.
6. Enable `AuctionHouseBot.Seller.Enabled = 1` + restart: one error line and no seller listings.
7. With `TortoiseBots.World.Auction = 1` and bots online: both list; no item has more than 3 seller copies (or more
   than 1 beside a bot copy).
8. The daemon's `GET /api/v1/auctions` `ahbot` section lists the sellers (registry present); with the table absent
   it says the registry is missing instead of claiming the AH bot does not exist, and the page still answers.

## Live test plan, buyer (`AiPlayerbot.AhBot.Buyer.Enabled = 1`)

1. A player posts an item at ~0.8x fair price with a buyout: within a few cycles it sells, the poster gets the
   sold mail with gold minus the cut, `.tb ahbot status` shows `Bought=` +1 and `Spent=` up.
2. The same item at 5x fair price: never bought.
3. A bid-only listing (no buyout) with `BidAgainstPlayers = 0`: untouched, `SkippedBid=` grows. With it `= 1`,
   the listing gets a bid from a seller character, `.tb ahbot status` shows `Bids=` +1, a previous bidder receives
   a refund mail, and an online owner gets the owner-bid message (a logged-off owner sees the bid on the listing).
4. With `BidAgainstPlayers = 1` and `AlwaysBidMaxCalculatedPrice = 1`, the bid equals the fair value rather than
   the listing's minimum bid.
5. A commodity stack (e.g. Linen Cloth): the whole posting is bought, `Spent=` equals unit x count; a player
   holding a quote on it gets the core's normal refusal on confirm.
6. A pool bot's listing is untouched with the default; `Buyer.IncludeBotListings = 1` buys it.
7. The seller mailbox stays small (`PurgeMail` runs each seller cycle); `Buyer.Enabled = 0` + `.tb ahbot reload`
   buys nothing.
8. `.tb ahbot status` `max-slice-us` stays under `AiPlayerbot.AhBot.TickBudgetUs`.
