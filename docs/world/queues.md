---
id: world-queues
title: Dungeon & battleground queues
category: world
summary: How pool bots fill a player's dungeon party through the module's own queue, how server-formed bot crews advertise in LookingForGroup, and how bots play Warsong Gulch, Arathi Basin and Alterac Valley.
tags: [world, queues, dungeons, battlegrounds, pvp]
relates_to:
  - world-living-world
  - play-dungeons-and-raids
  - server-settings-queues
---

# Dungeon & battleground queues

This page explains how free pool bots fill a player's dungeon party and how they take part in battlegrounds. Their settings live in `aiplayerbot.conf` and `tortoisebots.conf`; see [Queue settings](../server/settings/queues.md).

<a id="looking-for-turtles-lft-dungeon-autofill"></a>
## Dungeon fill: `.bot lfg`

The client has no dungeon-finder window. The module runs its own queue, and you fill it from chat:

| Command | What it does |
| :--- | :--- |
| `.bot lfg join <dungeon id> <tank\|healer\|dps>` | Puts **you** in the fill queue for that dungeon. You must lead your party (or be alone); a raid and a full party of five are refused. |
| `.bot lfg status` | Shows your entry: dungeon, role, the slots still missing and the bots already with you. |
| `.bot lfg leave` | Leaves the queue and sends every bot it grouped with you back to its free life. |

GameMasters have the same three verbs as `.tb lfg join|status|leave`; `.tb lfg status` shows every waiting player.

Filling is demand-driven: with nobody waiting in the queue, no bot is grouped. The service is on by default ([`AiPlayerbot.RandomBotLftEnabled`](../server/settings/queues.md#aiplayerbotrandombotlftenabled)) and evaluates the queue every 15 s by default, taking at most one bot per pass.

### What the fill builds
- A party is one tank, one healer and three damage dealers. Your own chosen role takes its slot, so a solo damage dealer gets a tank, a healer and two other damage bots.
- Bots come from the free pool of **your faction**: masterless, ungrouped, alive, level 10 or more, standing in the world, not in a battleground or its queue, not teleporting, not on a flight and not in combat.
- A bot fills a role its own spec covers: a tanking spec for the tank slot, a healing spec for the healer slot, anything for damage. With [`AiPlayerbot.RandomBotLftAllowRoleBorrow`](../server/settings/queues.md#aiplayerbotrandombotlftallowroleborrow) on, any class that has the kit may be pulled into a missing role instead.
- The bot joins through the core's own invite and accept, wears the group's role bit, and is rebuilt into the role's kit (the same rebuild `.tb role` runs). When the party breaks up or you leave the queue, its role and group are cleared again.

The fill never teleports anyone: the party walks to the instance portal. To bring a straggler, use [`.bot summon`](../play/commands/roster-and-hiring.md#bot-summon).

<a id="bot-formed-lfg-crews"></a>
## Bot-formed crews: LookingForGroup

With [`AiPlayerbot.BotLfgGroups`](../server/settings/queues.md#aiplayerbotbotlfggroups) on (default `0`) and `AiPlayerbot.DungeonSelfClear = 1`, the server also forms its own crews out of the free pool. A player does not have to queue first:

- A crew is four free bots of **one faction** in a proven plan's level band (`ai_bot_lfg_plan`). The bots are chosen from the plan's band, grouped under the one the plan's tank (else healer, else damage) role makes leader, and given the role kits they play.
- The fifth slot is left open for a player: one tank, one healer and two damage bots, or a healer and three damage bots, or a tank and three damage bots, rotating as crews form.
- While waiting, the leader posts in that faction's **LookingForGroup** channel every three minutes (at most one post per faction per 30 seconds) and answers whispers. Whisper the leader `inv`, `invite` or `join` to take the open slot. The leader invites immediately; a standing invite lasts 60 seconds, and only one player is invited at a time.
- The reply checks the faction, the level band and the open role: damage fits every class; a tank or healer slot needs a class with that kit and, once you have spent ten talent points, talents leaned that way. Refusals say which rule stopped it (grouped, full, wrong level, wrong role).
- If no player takes the slot within [`AiPlayerbot.BotLfgFillAfterMinutes`](../server/settings/queues.md#aiplayerbotbotlfgfillafterminutes) (default `10`), a free bot of the open role fills it. That bot-only group is released after two minutes: the module holds the crew for a player, it does not walk it to the dungeon.
- A crew with a real player stays together. It lets the bots go when the player leaves the group, a member is lost and no free bot can replace it, the leader leaves, the switch is turned off, or the server shuts down. The bots then return to the free pool.
- How many crews exist scales with the bots online ([`AiPlayerbot.BotLfgGroupsPer100Bots`](../server/settings/queues.md#aiplayerbotbotlfggroupsper100bots), default `1` per hundred) and is capped by [`AiPlayerbot.BotLfgMaxGroups`](../server/settings/queues.md#aiplayerbotbotlfgmaxgroups) (default `5`). With [`AiPlayerbot.BotLfgOnlyWithPlayersOnline`](../server/settings/queues.md#aiplayerbotbotlfggroupsonlywithplayersonline) on (default), no new crew forms while no real player is online. With [`AiPlayerbot.BotLfgChat`](../server/settings/queues.md#aiplayerbotbotlfgchat) off, a crew still forms but never posts or answers a whisper.
- `.bot lfg join` remains the way to ask for your **own** group to be filled. The client has no dungeon-finder window, so there is no queue a player can enter from the game UI; the chat post and the command are the two entry points.

<a id="battleground-auto-queue-human-demand"></a>
## Battlegrounds: Warsong Gulch, Arathi Basin and Alterac Valley

Bot battlegrounds are a separate round, **off by default** ([`TortoiseBots.Bg.Enable`](../server/settings/queues.md#tortoisebotsbgenable)). With it on:

- **Three maps, AV opt-in:** Warsong Gulch, Arathi Basin and Alterac Valley ([`TortoiseBots.Bg.Maps`](../server/settings/queues.md#tortoisebotsbgmaps)). AV is off until an operator adds `av`: it needs ten players a side. The arenas and the random queue are not filled.
- **Human demand first:** while a real player waits in one of those queues, pool bots of that bracket and faction queue on **both** sides until each side holds the module minimum plus one (five plus one by default; ten plus one for AV, never below the map's own minimum). At most five bots per side enter the queue per five-second check.
- **Bot-only matches (opt-in):** with [`TortoiseBots.Bg.Autonomous`](../server/settings/queues.md#tortoisebotsbgautonomous) on and no real player waiting, the module seeds one match per map on its own. It picks one bracket (the one already holding the module's bots, otherwise the most populated one that can field the map's minimum on both teams) and queues free, ungrouped pool bots on both teams up to the same target, five a side per check. A running match is topped up when a bot leaves; the seeder stops at the instance and bot caps. A bot it queued accepts its invitation without waiting for a human. Off by default: one WSG match costs twelve bots, AB another twelve, AV twenty-two.
- **No half match:** while a real player waits, the core is not allowed to start an instance before both sides reach that target, so a fill does not open a 1v1 and leave the rest waiting. A side that stays short for three minutes gets one system line to the waiting players, naming the side and its count.
- **Short pool or a small bot cap:** if the pool cannot bring a map to the players it needs per side on **both** sides, or both sides' shortfall does not fit under [`TortoiseBots.Bg.MaxBots`](../server/settings/queues.md#tortoisebotsbgmaxbots), the fill queues none of them and returns the ones it had waiting. AV needs ten a side, so a smaller pool — or a cap too small for one AV — stays free for a WSG or AB queue in the same level range instead of waiting behind an AV that cannot start. Lowering the cap while bots already wait hands back what the smaller cap cannot pay for, starting with the extra bots above each side's minimum.
- **Removing a map:** taking a map out of [`TortoiseBots.Bg.Maps`](../server/settings/queues.md#tortoisebotsbgmaps) and reloading the config empties that map's bot queues (a waiting bot leaves; an invited one declines), also for a bot queued for several maps at once: its other queues stay. That includes a bot waiting for one map while playing another match: the waiting entry goes, the match it is playing finishes.
- **Invitations:** a queued bot accepts after a short delay. A bot whose human leaves the queue or the world leaves with them, and a queue entry nobody wants is dropped. A bot the bot-only seeder queued is its own demand: it accepts into its match and is not dropped as an orphan.
- **Caps:** at most two instances hold bots, and at most fifty bots are held for battlegrounds server-wide, counting queued, invited and inside.
- **Leaving:** bots leave a finished match instead of waiting for the instance to shut down, and a bot still inside after 45 minutes leaves without the Deserter debuff.
- **After a death:** the bot releases at once and walks to an area spirit healer of its **own side** (the core's wave never revives a ghost of the other team), waits in that healer's queue, and is brought back at worst one wave (30 seconds) after it joined: if the core's wave does not land for it — its guide was replaced or despawned, its old queue names another healer, or its graveyard has no usable guide — the module performs that wave itself at the graveyard, with the same full-health revival a player gets. `.tb bg events` shows the step as `kind=healer why=queue`, `why=revive`, or `why=no-healer`.
- **Alterac Valley:** the module loads the map's fifteen banner nodes and both generals at boot from the core's own spawn data, and turns the map off with one error line if one is missing. The fill itself is the same as for the other maps. With [`TortoiseBots.Bg.Av.Tactics`](../server/settings/queues.md#tortoisebotsbgavtactics) on (the default; set it to `0` for plain fights), the bots also play the map: one in five defends its side's assaulted nodes and towers, the rest take the graveyards and towers of their side's order and use each banner when they reach it, an attacker with an even guid counter takes Snowfall first, and a side that has taken every enemy tower it needs goes for the enemy general. A bot that assaulted a node waits beside it until it flips or the core's five-minute capture window passes. The steps show up as `bg node`, `bg objective` and `bg general` in [`.tb bg events`](../server/admin-commands.md).

- **Warsong Gulch:** a bot's role comes from its team's roster: about four bots in ten carry, three in ten defend, the rest play midfield, and a team of one still has a carrier. A carrier takes the enemy flag and runs it to its own stand, where the core captures it while its own flag is home. A carrier that owns a pair of Goblin Rocket Boots uses them on the run home (worn or in its bags, off the item's cooldown, and only with no speed buff already up). A defender returns its own flag when it lies on the ground, hunts the enemy carrying it, and otherwise holds the flag room. A midfielder escorts its own carrier, chases the enemy carrier, and fights in the middle otherwise. The battleground battle standard (TortoiseBots' `bg banner` row) is not ported.
- **Arathi Basin:** one bot in five defends; the rest attack in their side's order (the Alliance takes Stables, Blacksmith, Lumber Mill, Gold Mine and Farm; the Horde takes Farm, Blacksmith, Gold Mine, Stables and Lumber Mill). An attacker walks to the first node its side does not hold, uses the banner, and stays beside it until it flips or the core's one-minute capture window passes. A defender answers the nearest node of its side an enemy has assaulted, then garrisons the nearest node it still holds, and takes its home node back when it holds none.
- **Status:** `.tb bg status` names each WSG/AB bot's role (`carrier`, `defender`, `midfielder`, `attacker`) and its current objective (`enemy-flag`, `carry-home`, `return-flag`, `assault`, `defend`, and so on).

If the server also runs Karrz's Playerbot module, leave this fill off (`TortoiseBots.Bg.Enable = 0`) and let that module run its own Alterac Valley fill: two fills queue the same pool bots against each other.

<a id="battlegrounds-with-your-own-party-bots"></a>
## Joining a battleground with your own bots

Your own bots (alts) queue the normal way through the battlemaster's **Join as Group**: the core queues every member of your party. In a match they follow you and fight alongside you, and they leave with you. The fill never queues these bots itself, but a party bot inside a match counts toward `TortoiseBots.Bg.MaxBots`.

## Not on ForeverCore yet

- The Looking for Turtles dungeon tool; the module's `.bot lfg` queue replaces it.
- Alterac Valley's mines, captains, wing commanders and the map's quest turn-ins; the towers, graveyards, Snowfall and the generals are played.
- Sunnyglade Valley and the Blood Ring arena fills.
