---
id: world-living-world
title: Living world & autonomous bots
category: world
summary: How free pool bots roam the world on their own, level up, travel, quest, fish, rest and buy their gear.
tags: [world, living-world, leveling, bots]
relates_to:
  - world-social
  - world-queues
  - world-economy
  - server-settings-world-population
  - server-bot-pool
---

# Living world & autonomous bots

This page explains how free pool bots live in the world: how they travel, grind, quest, gather, rest and gear up. The pool itself (characters, accounts, sessions) is described in [The bot pool](../server/bot-pool.md); its settings and the immersion settings are in [World population & immersion settings](../server/settings/world-population.md).

## Before anything moves

Three switches decide whether a bot lives on its own:

1. `TortoiseBots.Enable = 1` — the module runs at all (it is `0` in the template).
2. `TortoiseBots.Pool.Enable = 1` and `.tb pool start` — the pool creates characters and keeps them in the world. The schedule never starts by itself, and the online target is `0` until it is set (`.tb pool population low|high|<n>`).
3. The real bot engine on the bot: `TortoiseBots.Slice.EngineByDefault = 1`, or `.tb engine <bot> on` for one bot. Without it a logged-in bot only follows and assists.

A bot is "free" when it has no master and no group: that is the pool bot this page is about. Your alts follow you instead.

## The free bot's day

<a id="autonomous-bot-lifecycle"></a>
A free bot runs a small kit: grind, travel, food, loot, roll, its class kit, buffs and emotes. Questing, town errands and exploration are added on top unless [`AiPlayerbot.AutoDoQuests`](../server/settings/world-population.md#aiplayerbotautodoquests) is turned off.

```mermaid
flowchart TD
    Login["Login where it logged out"] --> Pick["Pick a leisure task:<br/>quest, grind, inn stay, explore"]
    Pick --> Travel["Walk to the destination"]
    Travel --> Work["Fight, loot, complete quest objectives"]
    Work --> Rest["Eat and drink to the stop line"]
    Rest --> Town{"Bags full, gear broken,<br/>quest to hand in?"}
    Town -->|Yes| Services["Nearby vendor, trainer, quest giver"]
    Town -->|No| Pick
    Services --> Pick
```

A pool bot's session ends after 30 to 90 minutes (rolled), it stays away for 5 to 20 minutes and comes back. A bot that gets a master leaves the pool's online count and is not logged out by the pool.

With `AiPlayerbot.WorldDayRhythm = 1` the population follows the clock: fewer bots at night, a full world in the evening, the online target sliding toward the hour's goal a few bots a minute. A bot leaving at its session's end, or because the day's target dropped, walks away instead of vanishing: into the nearest inn when you are looking, or to a spot well away and out of your sight when no inn is near, and it comes back at that same spot only when nobody is standing there. Grouped bots, traders and bots in an instance, a battleground or an errand are left alone, and a server shutdown winds the pool down a few bots a second rather than in one burst. Off by default; see [The scheduler](../server/bot-pool.md#day-rhythm).

## Open-world activities

| Activity | How it works |
| :--- | :--- |
| **Zone travel** | Free bots walk (and swim) to their destination, fly a flight path from a flight master, board a boat, a zeppelin or the Deeprun Tram, ride the lifts, and use the shortcuts they have: a mage's or druid's class teleport, a hearthstone trip home, a spellcaster portal, or a dungeon area trigger whose conditions the bot meets. A destination area may be at most five levels above the bot; a trip whose walk crosses a hostile-faction town or a far-higher area is refused before it starts. |
| **Grinding** | Bots pick level-appropriate creatures within sight distance and fight them with their class rotation. |
| **Grind-spot ladder** | A grind destination's creatures sit between two levels below and one level above the bot (two above from level 10), so a bot moves on as it outgrows an area. |
| **Questing** | Bots accept level-appropriate quests, do the objectives and turn them in. See the rules below. |
| **Leisure mixer** | A free bot picks its next journey from a weighted roll: questing 60, grinding 15, a stay at an inn hub 10 (level 5 and up), exploration 5. It re-rolls at once when the winner stops being possible. |
| **Exploration** | An exploration trip walks a free bot to a creature spawn in a zone it has not explored yet, so the zone opens on the map as the bot goes. |
| **Travel errands** | A free bot also walks to the auction house (stock worth listing, or the hourly shopping trip), an unread mailbox, a boss or a herb/ore node it can harvest, the class/mount/trade/pet trainer it can learn from and pay, its own mount vendor, and a guild meeting announced in the guild message of the day (`Meeting: <location> <start> <end>`). The walk is ordinary travel; the errand itself is done on arrival. |
| **Town services** | Within 50 yards a bot uses the quest giver, trainer or vendor next to it; from 85% bag fill it sells at the next vendor whatever the batching says. |
| **Town role-play** | While idling at an rpg target a free bot may cast a random buff on it (or on itself), craft a recipe it can pay for — at the forge, alchemy bench or other profession object it stands at when the recipe needs one — or open a gossip NPC's menu. Never in combat; the gossip step picks no menu option, so it starts no quest and no service the bot did not walk there for. Rides `AiPlayerbot.AutoDoQuests` with the other rpg steps. |
| **Gathering** | On by default (`TortoiseBots.World.Professions`): a free bot, and a commanded bot walking with its player, harvests the herb and ore nodes it passes with its own gathering skill and tool. Only nodes within reach, and never through a hostile pack. Off, no bot picks a node up on its own (an ordered gather still works). |
| **Fishing** | On by default (`TortoiseBots.World.Fishing`): a free bot with a pole now and then fishes a hole or open water near where it already stands — one session an hour, at most five casts in five minutes, never in a dungeon or raid and never in combat. |
| **Capital errands** | On by default (`TortoiseBots.World.CapitalErrands`): in a capital a bot runs mailbox, trainer and bank errands, duels other bots at the gates, and (with the mount grant off) buys riding and its mount from its own gold at 40 and 60. Auction-house errands need `TortoiseBots.World.Auction`. While the bot has an active travel target, the capital errands stand down: the travel chooser owns that trip, so the same service is never started twice. |
| **Living auction house** | On by default (`TortoiseBots.World.Auction`): free bots post their own loot at a nearby auctioneer and buy upgrades with their own gold; a bot heading to or standing near an auctioneer is lifted onto it. See [Bot economy](economy.md#living-auction-house). |
| **Quest parties** | Free bots with the same group quest form a party nearby; see [Grouping](social.md#grouping). |
| **Pickpocket & lockboxes** | Rogues pick pockets and open lockboxes they carry; a rogue also picks a locked box a player parks in an open trade window's Do Not Trade slot; a lockbox the bot cannot open is mailed to a rogue in its own guild. On by default (`TortoiseBots.World.Pickpocket`, `TortoiseBots.World.Lockboxes`, `TortoiseBots.World.LockboxMail`). |
| **Profession upkeep** | Enchanters disenchant junk and enchant their own gear; both on by default (`TortoiseBots.World.Disenchant`, `TortoiseBots.World.EnchantGear`). At level 60 a bot's gear enchant follows the common Forever choice for its spec and slot, and slots players leave empty stay empty. |
| **Passing buffs** | A pool bot passing a real player buffs them and keeps walking; see [Passing buffs](social.md#passing-buffs). |

<details>
<summary>Travel & getting unstuck in detail</summary>

Bots choose a destination, then walk it. Three rescues cover the cases walking cannot:

- A bot that fails three times at the same spot within 20 minutes is rescued by its unstuck escape: a hearthstone back to its bind point, or a repop.
- A trip that makes no progress until the retry limit is given up on with a teleport instead: with [`AiPlayerbot.StuckTravelTeleport`](../server/settings/world-population.md#aiplayerbotstucktravelteleport) on (it is), a masterless bot with no real player within 150 yards of either end is placed next to its destination, at most once every ten minutes.
- A bot trapped off the walking graph (an island or a floor pocket) is moved to the nearest route node instead, under the same "nobody watching" rule.

Travel out of the box is on foot (and by swimming), by flight path from a flight master, by boat or zeppelin, on the Deeprun Tram, and by the lifts; the travel graph chooses among them.

The first-boot travel network also places one hub node at the mean centre of every explored zone, so a route through a zone with few other nodes stays connected.

The planner also knows the magical shortcuts, all costed in travel time so a short walk still wins: a class teleport the bot knows (the six mage city teleports and the druid's Moonglade) costs a minute, a hearthstone trip home costs ten minutes minus the bot's deaths (never less than the two-second floor), and a spellcaster portal adds a small fixed cost to the walk to it. Area-trigger legs are planned only when the trigger has a teleport record, is on the bot's map, its conditions pass for the bot, and (for the Deeprun Tram) the bot has a real player master; a leg that fails is skipped while planning, not after the walk.
Teleports are never routine movement. Flight and taxi travel are real: on a long trip a free bot walks to the nearest flight master, learns it there, and flies to the taxi node nearest its destination, paying the fare from its own gold. A bot without the fare, or whose destination node it does not know, walks instead.

What a destination is for is read from the world database at boot: a trainer with trainer data, an auctioneer, a mailbox, a boss-classified creature (a plain elite only where it spawns once), an ore or herb node from its lock's skill line, a spell focus, a vendor with stock, and the quest givers and enders of classic quests. Of the travel reasons, one owner is enough: while a trip is active the capital errand scheduler does not start its own walk to the same service.

A guild meeting needs the guild's message of the day to carry `Meeting: <location> <start> <end>`, with the clocks in `20:00` or `8:15PM` form. The trip opens half an hour before the start and ends at the end; an end before the start runs past midnight.

</details>

<details>
<summary>Grinding rules in detail</summary>

- Targets are within sight distance ([`AiPlayerbot.SightDistance`](../server/settings/combat.md#aiplayerbotsightdistance)); melee bots close in, ranged bots hold spell distance.
- A free bot never starts a fight with a real player, anything a player controls, a service NPC (quest giver, vendor, trainer, flight master, innkeeper), a guard, a civilian, a kill that would lower a faction standing, or a creature another player has tapped. If something attacks the bot, it defends itself.
- A grey (no-experience) creature is never worth starting a fight over.
- A grind order caps at one level above the bot below level 10 and four above from level 10. Above the cap only a quest's own objective is allowed, and below level 10 even that is capped.
- Creatures the core reports as unreachable or evading are skipped.
- Rare creatures of the bot's level within sight distance are preferred when [`AiPlayerbot.HuntRares`](../server/settings/world-population.md#aiplayerbothuntrares) is on.

</details>

<details>
<summary>Questing & quest-log upkeep in detail</summary>

- A masterless pool bot below level 10 only takes a quest rated at most one level above its own; the giver offers it again when the bot catches up.
- A solo bot refuses the quests it could not finish alone: more than three levels above it, elite, dungeon or raid quests, and quests that suggest a group. A bot with a party strong enough to fight a boss keeps them.
- War-effort material turn-ins and a small banned list are refused at accept, so they cannot fill the log.
- With [`AiPlayerbot.BotQuestLogUpkeep`](../server/settings/world-population.md#aiplayerbotbotquestlogupkeep) on, a pool bot's log is triaged: failed quests, quests more than three levels over, non-solo quests, group quests and quests belonging to another zone are dropped when slots run low; a finished quest is never dropped, it is turned in, and one finished quest is enough to walk them in. An owned alt, a hire and a bot with a player master keep the normal rules.
- Grey quests that can no longer progress are abandoned; a finished grey quest is still handed in.
- Quest rewards are picked by [`AiPlayerbot.AutoPickReward`](../server/settings/world-population.md#aiplayerbotautopickreward).

</details>

<a id="level-seeding--starter-progression"></a>
<a id="level-seed--distribution"></a>
<a id="class-spells"></a>
<a id="initial-skills--professions"></a>
## Progression

Pool characters are created at level 1. On a fresh bot's first login the module rolls its start level between `AiPlayerbot.RandomBotStartLevelMin` and `AiPlayerbot.RandomBotStartLevelMax` (defaults `5` and `60`), and from then on it levels by playing. The level ladder (`AiPlayerbot.LevelLadder`, on) only decides which level bands are online at a time; it never changes a bot's level. See [the bot pool](../server/bot-pool.md#spawning-a-bot-start-level-and-gear).

| What bots get | Setting |
| :--- | :--- |
| **Class spells** on login and on every level-up, free | `TortoiseBots.AutoLearnOnLevel` (on) |
| **Talent points** spent on login and level-up following a premade build (never a reset); the builds are the level-60 picks of Forever players for each spec | `TortoiseBots.AutoTalentsOnLevel` (on) |
| **Class-quest spells** (stances, forms, totems, pets, racials) when a quest of the running world teaches them, class-masked or implied by the spell | `TortoiseBots.ClassQuestSpells` (off; the class-line autotrain already teaches these, so turning it on adds a family-0 row such as the paladin's *Sense Undead*) |
| **At level 5, a class-sensible pair of primary professions plus First Aid and Cooking** | `TortoiseBots.AutoProfessions` (on) |
| **Profession tools** (pick, knife, hammer, spanner, rod, pole) in a free bag slot | `TortoiseBots.AutoTools` (on) |
| **Four bag slots** (16-slot plain bags, a hunter's matching quiver or ammo pouch, upgraded at levels 40 and 60) on login, level-up and the equipment audit | always on |
| **Food and water** fitting the bot's level, on login and level-up | `TortoiseBots.AutoFood` (on) |
| **The named combat items** its kits fire, in small counts topped up hourly: Thistle Tea (a level-60 rogue), a Goblin Sapper Charge (an engineer at Engineering 205), a Greater Stoneshield Potion (a tank spec at 60) and a Free Action Potion (from level 20) | always on (field kit) |
| **A starter hunter pet** at level 10, with its pet spells | `TortoiseBots.AutoHunterPet` (on) |
| **Pet skills** on every level-up for pool bots and your own bots | [`AiPlayerbot.PetAutoTrain`](../server/settings/world-population.md#aiplayerbotpetautotrain) (on) |

<a id="field-kits--equipment-upkeep"></a>
<a id="gear-evaluation--upgrades"></a>
## Gear

Bots keep what they find and equip what is better:

- **Loot upgrades:** with [`AiPlayerbot.AutoEquipUpgradeLoot`](../server/settings/world-population.md#aiplayerbotautoequipupgradeloot) on (it is), a bot equips a drop that beats the item in the slot. [`AiPlayerbot.EquipUpgradeThreshold`](../server/settings/world-population.md#aiplayerbotequipupgradethreshold) (1.1) is the margin an item must clear.
- **Pool gear top-up:** [`AiPlayerbot.PoolGearTopUpOnLevel`](../server/settings/world-population.md#aiplayerbotpoolgeartopuponlevel) is off; when on, a pool bot fills empty slots and replaces clearly outdated grey and white gear once per level, never green or better.
- **Replaced gear is kept:** a piece a gear pass takes off an owned, hired, claimed or player-grouped bot goes to its bags, or to its own mailbox (kept 30 days) when the bags are full; only a masterless pool bot's replaced piece is cleared. Gear the operation itself generated (the starting outfit of a new hire, the levelled kit a tier set replaces) is cleared.
- **Autogear for your own bots:** `.bot autogear <bot>` re-gears one of your own bots; pool bots are refused and keep progressing on their own. The command is off until [`AiPlayerbot.OwnedBotAutogearEnabled`](../server/settings/world-population.md#aiplayerbotownedbotautogearnabled) is turned on, and it stays within the quality and item-level caps. The player-facing `.autogear` builds a level-appropriate outfit within [`AiPlayerbot.RandomGearMaxLevel`](../server/settings/world-population.md#aiplayerbotrandomgearmaxlevel) and [`AiPlayerbot.RandomGearMaxItemLevelAboveLevel`](../server/settings/world-population.md#aiplayerbotrandomgearmaxitemlevelabovelevel), skipping the item ids in [`AiPlayerbot.RandomGearBlacklist`](../server/settings/world-population.md#aiplayerbotrandomgearblacklist).
- **Four bag slots:** a pool bot and a hired companion keep all four filled, sixteen slots per plain bag from the start, upgrading to 18 slots at level 40 and 20 at 60. A hunter's one ammo slot holds a quiver with a bow or crossbow and an ammo pouch with a gun, upgraded with its level; the other three slots stay plain bags. The bags are filled on login, on level-up and by the out-of-combat equipment audit. A real player's bags and an owned alt's bags are never touched.
- **Spawn kit:** a fresh pool bot rolls its start level on its first login, receives a one-time level-scaled starting purse (1-300 gold, seeded only while its purse is empty) and, at level 5 or above, one level- and spec-fitting gear kit ([`TortoiseBots.Pool.GearOnCreate`](../server/configuration.md#forevercore-module-keys-tortoisebotsconf), on by default). The Turtle build's thrown-weapon seeding is still not part of this build; ammo, tools and food come from the module's own upkeep.

<a id="mount-rules"></a>
## Mounts

A free pool bot is given riding and a mount at the level gates. At level 40 it is set to riding 75 and learns one of its own race's normal mounts; at level 60 it is set to riding 150 and learns one of its race's epic mounts. The same pass runs when a bot already at 40 or above logs in and when a bot reaches 40 or 60; [`AiPlayerbot.LevelUpMounts`](../server/settings/world-population.md#aiplayerbotlevelupmounts) (on by default) switches the grant off. It is idempotent per tier, so a repeated level-up or a relog never adds a second mount of the same tier. Hires and your own alts are not granted.

With the grant off (or for what it does not cover), the purchase path remains: a free bot of 40 or above with gold pays its race's riding trainer and mount vendor from its own purse during a capital errand. The capital mount errand always buys the bot's own race's vendor mounts; [`AiPlayerbot.RandomBotShopMounts`](../server/settings/world-population.md#aiplayerbotrandombotshopmounts) (off by default) lets the AI's mount list use shop and other-race mounts, which are not granted.

## Sustenance & resting

Bots keep themselves going between fights:

- **Eating and drinking at once:** out of combat a resting bot eats and drinks in one sitting.
- **Stop lines:** a resting bot eats and drinks until 50% health and 85% mana, the lines the engine uses when it has no item cheat (a pool bot with the item cheat, on by default, eats and drinks to full). A rest order tops it to 100%.
- **Interruption:** a resting bot stands up and fights when something attacks it; entering combat also ends a rest order.
- **Food supply:** pool bots receive level-fitting food and water on login and on level-up (`TortoiseBots.AutoFood`); your own alts buy theirs.
- **Mage conjuration:** a mage bot in a group conjures food and water and trades it to members who have none, when its own mana allows.

## Camping

A free bot with nothing else to do may stop at one of the world's scenic camp spots. The spots live in `ai_playerbot_camp_spot` (the shipped list is `forever/sql/world/2026_11_30_00_tortoisebots_camp_spots.sql`); the engine reads them once at startup, checks each row's shape, zone and spacing, and a bot checks the ground and its own route before it starts a camp.

- **The camp step:** within 40 yd of a spot, a free bot of the minimum level rolls the camp chance (higher at night). On a hit it walks to the spot, lights the generic campfire (spell 818), sits beside it for the configured time and works through its camping emotes. A tent, a camp kit item or any Turtle item is not needed.
- **Joining:** another free bot near a bot that is already camping rolls the join chance and sits on the other side of the fire for a shorter time.
- **Rested experience:** the sitting earns rest experience. `AiPlayerbot.CampKeepRestedXp = 0` (the default) throws that camp rest away when the bot leaves and restores the rest bonus it had before; `1` keeps what the camp earned.
- **A player comes by:** the camper waves or bows and, with `AiPlayerbot.CampGreetChancePct`, says a short line. One greeting per player per `AiPlayerbot.CampGreetCooldownSec`.
- **GameMasters:** `.bot camp add [name]`, `.bot camp show [all]` and `.bot camp remove` curate the list (see [Admin commands](../server/admin-commands.md#camp-spots)).

## Not on ForeverCore yet


- The Turtle starting kit's thrown-weapon seeding. (A fresh pool bot does get the module's own one-time spawn kit and its four bag slots, above.)
