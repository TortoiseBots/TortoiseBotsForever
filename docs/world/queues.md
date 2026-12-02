---
id: world-queues
title: Dungeon & battleground queues
category: world
summary: How pool bots take part in the Classic Group Finder, fill a player's dungeon party, form crews in LookingForGroup, and play Warsong Gulch, Arathi Basin and Alterac Valley.
tags: [world, queues, dungeons, battlegrounds, pvp]
relates_to:
  - world-living-world
  - play-dungeons-and-raids
  - server-settings-queues
---

# Dungeon & battleground queues

This page explains how free pool bots take part in the Classic Group Finder, fill a player's dungeon party, form their own crews in LookingForGroup, and take part in battlegrounds. Their settings live in `aiplayerbot.conf` and `tortoisebots.conf`; see [Queue settings](../server/settings/queues.md).

<a id="group-finder-and-dungeon-fill"></a>
## Group Finder and the dungeon fill

ForeverCore's Classic **Group Finder** is the listing board: post a group for an activity, other players search it and
apply, and joining is a normal group invite. There is no queue, role check or teleport. The module takes part in it.

### Post a listing and wait
- Post a listing for a dungeon activity. The module starts a fill timer for your group
  ([`AiPlayerbot.RandomBotLftUpdateInterval`](../server/settings/queues.md#aiplayerbotrandombotlftupdateinterval), 15 s by
  default). **Real players first:** anyone who applies and joins before the timer runs out takes the place, and the bots
  only fill what is still missing afterwards.
- When the timer runs out, the missing tank, healer and damage places are filled from the free pool of your faction. The
  bots come from the same pool, with the same eligibility and role rules as the manual fill below. Your own bots already
  in the party count toward the composition; a free bot of yours that is not grouped is used before a pool bot.
- Delist and the timer stops. Bots already grouped stay with you until you leave the party or the world.
- Only five-player dungeons are filled. A raid listing is shown on the board but gets no bots.

### Bot-led groups in a search
- When you search the Group Finder, the module tops up your faction's bot-led listings up to
  [`AiPlayerbot.GroupFinderMaxBotListings`](../server/settings/queues.md#aiplayerbotgroupfindermaxbotlistings) (2 by
  default). A listing holds four free bots of your faction in the activity's level band, one tank, one healer and two
  damage bots, with the fifth seat for you.
- Search a dungeon activity of your level and the matching bot group appears. Apply to it, or invite one of its members,
  and you join it: you become the leader and the bots follow and fight for you into the instance.
- A bot-led listing disappears when the group fills, the group enters the instance, a member is lost, the group breaks
  up, or the fill is switched off. The number listed per faction never exceeds the bound above.

### Manual shortcut: `.bot lfg`
The chat command starts the same fill without posting a board listing. Use it when you know the group you want and do
not need other players to find it.

| Command | What it does |
| :--- | :--- |
| `.bot lfg join <dungeon id> <tank\|healer\|dps>` | Starts the fill for that dungeon on **your** character. You must lead your party (or be alone); a raid and a full party of five are refused. |
| `.bot lfg status` | Shows your entry: dungeon, role, the slots still missing and the bots already with you. |
| `.bot lfg leave` | Leaves the fill and sends every bot it grouped with you back to its free life. |

GameMasters have the same three verbs as `.tb lfg join|status|leave`; `.tb lfg status` shows every waiting player.

Filling is demand-driven: with no listing and nobody waiting, no bot is grouped. The service is on by default
([`AiPlayerbot.RandomBotLftEnabled`](../server/settings/queues.md#aiplayerbotrandombotlftenabled)) and takes at most one
bot per pass ([`AiPlayerbot.RandomBotLftMaxFillsPerInterval`](../server/settings/queues.md#aiplayerbotrandombotlftmaxfillsperinterval)).

### What the fill builds
- A party is one tank, one healer and three damage dealers. Your own role takes its slot, so a solo damage dealer gets a tank, a healer and two other damage bots.
- Bots come from the free pool of **your faction**: masterless, ungrouped, alive, level 10 or more, standing in the world, not in a battleground or its queue, not teleporting, not on a flight and not in combat. A bot of yours needs none of the masterless rules.
- A bot fills a role its own spec covers: a tanking spec for the tank slot, a healing spec for the healer slot, anything for damage. With [`AiPlayerbot.RandomBotLftAllowRoleBorrow`](../server/settings/queues.md#aiplayerbotrandombotlftallowroleborrow) on, any class that has the kit may be pulled into a missing role instead.
- The bot joins through the core's own invite and accept, wears the group's role bit, and is rebuilt into the role's kit (the same rebuild `.tb role` runs). When the party breaks up or you leave, its role and group are cleared again. Your own bots keep their master and are not sent back to the pool.

The fill never teleports anyone: the party walks to the instance portal. To bring a straggler, use [`.bot summon`](../play/commands/roster-and-hiring.md#bot-summon).

<a id="bot-formed-lfg-crews"></a>
## Bot-formed crews in LookingForGroup

With [`AiPlayerbot.BotLfgGroups`](../server/settings/queues.md#aiplayerbotbotlfggroups) on (default `0`) and
`AiPlayerbot.DungeonSelfClear = 1`, the server also forms its own crews out of the free pool. A player does not have to
post a listing or run a command first:

- A crew is four free bots of **one faction** in a proven plan's level band (`ai_bot_lfg_plan`), with one role left open
  for a player. The role rotates between damage, tank, damage and healer as crews form, and the pool must be able to
  staff the other four slots.
- The leader posts in that faction's **LookingForGroup** channel every three minutes (at most one post per faction per
  30 seconds) and answers whispers. Whisper the leader `inv`, `invite` or `join` to take the open slot. The invite is
  immediate, lasts 60 seconds, and only one player is invited at a time.
- The reply checks the faction, the level band and the open role: damage fits every class; a tank or healer slot needs a
  class with that kit and, once you have spent ten talent points, talents leaned that way. Refusals say which rule stopped
  it (`in-group`, `wrong-level`, `wrong-role`, `busy`).
- If no player takes the slot within [`AiPlayerbot.BotLfgFillAfterMinutes`](../server/settings/queues.md#aiplayerbotbotlfgfillafterminutes)
  (default `10`), a free bot of the open role fills it. That bot-only group is released after two minutes: the module
  holds the crew for a player, it does not walk it to the dungeon.
- A crew a player joined stays together: the bots follow and fight for him, and the group's finder role bits and the
  kits they play are set. The crew lets the bots go when the player leaves, a member is lost and no free bot can replace
  it, the leader leaves, the switch is turned off, or the server shuts down. The bots then return to the free pool.
- How many crews exist scales with the bots online
  ([`AiPlayerbot.BotLfgGroupsPer100Bots`](../server/settings/queues.md#aiplayerbotbotlfggroupsper100bots), default `1`
  per hundred) and is capped by [`AiPlayerbot.BotLfgMaxGroups`](../server/settings/queues.md#aiplayerbotbotlfgmaxgroups)
  (default `5`). A new crew forms at most once a minute. With
  [`AiPlayerbot.BotLfgOnlyWithPlayersOnline`](../server/settings/queues.md#aiplayerbotbotlfggroupsonlywithplayersonline)
  on (default), no new crew forms while no real player is online. With
  [`AiPlayerbot.BotLfgChat`](../server/settings/queues.md#aiplayerbotbotlfgchat) off, a crew still forms but never posts
  or answers a whisper.

The chat crews are a separate entry point from the **Group Finder** board above. A player who posts a listing still gets
the automatic listing fill, and a search still shows bot-led groups; a player who would rather not post can instead meet
a crew in LookingForGroup and whisper it. Both take free pool bots, so they never use the same bot at once, but they are
otherwise independent. `.bot lfg join` remains the way to ask for your own group to be filled.

<a id="battleground-auto-queue-human-demand"></a>
## Battlegrounds: Warsong Gulch, Arathi Basin and Alterac Valley

Bot battlegrounds are a separate round, **on by default** like the pool ([`TortoiseBots.Bg.Enable`](../server/settings/queues.md#tortoisebotsbgenable)). With it on:

- **Three maps, AV opt-in:** Warsong Gulch, Arathi Basin and Alterac Valley ([`TortoiseBots.Bg.Maps`](../server/settings/queues.md#tortoisebotsbgmaps)). AV is off until an operator adds `av`: it needs ten players a side. The arenas and the random queue are not filled.
- **Human demand first:** while a real player waits in one of those queues, pool bots of that bracket and faction queue on **both** sides until each side holds the module minimum plus one (five plus one by default; ten plus one for AV, never below the map's own minimum). At most five bots per side enter the queue per five-second check.
- **No half match:** the core is not allowed to start an instance before both sides reach that target, so a fill does not open a 1v1 and leave the rest waiting. A side that stays short for three minutes gets one system line to the waiting players, naming the side and its count.
- **Short pool or a small bot cap:** if the pool cannot bring a map to the players it needs per side on **both** sides, or both sides' shortfall does not fit under [`TortoiseBots.Bg.MaxBots`](../server/settings/queues.md#tortoisebotsbgmaxbots), the fill queues none of them and returns the ones it had waiting. AV needs ten a side, so a smaller pool — or a cap too small for one AV — stays free for a WSG or AB queue in the same level range instead of waiting behind an AV that cannot start. Lowering the cap while bots already wait hands back what the smaller cap cannot pay for, starting with the extra bots above each side's minimum.
- **Removing a map:** taking a map out of [`TortoiseBots.Bg.Maps`](../server/settings/queues.md#tortoisebotsbgmaps) and reloading the config empties that map's bot queues (a waiting bot leaves; an invited one declines), also for a bot queued for several maps at once: its other queues stay. That includes a bot waiting for one map while playing another match: the waiting entry goes, the match it is playing finishes.
- **Invitations:** a queued bot accepts after a short delay. A bot whose human leaves the queue or the world leaves with them, and a queue entry nobody wants is dropped.
- **Caps:** at most two instances hold bots, and at most fifty bots are held for battlegrounds server-wide, counting queued, invited and inside.
- **Leaving:** bots leave a finished match instead of waiting for the instance to shut down, and a bot still inside after 45 minutes leaves without the Deserter debuff.
- **After a death:** the bot releases at once and walks to an area spirit healer of its **own side** (the core's wave never revives a ghost of the other team), waits in that healer's queue, and is brought back at worst one wave (30 seconds) after it joined: if the core's wave does not land for it — its guide was replaced or despawned, its old queue names another healer, or its graveyard has no usable guide — the module performs that wave itself at the graveyard, with the same full-health revival a player gets. `.tb bg events` shows the step as `kind=healer why=queue`, `why=revive`, or `why=no-healer`.
- **Alterac Valley:** the module loads the map's fifteen banner nodes and both generals at boot from the core's own spawn data, and turns the map off with one error line if one is missing. The fill itself is the same as for the other maps. With [`TortoiseBots.Bg.Av.Tactics`](../server/settings/queues.md#tortoisebotsbgavtactics) on, the bots also play the map: one in five defends its side's assaulted nodes and towers, the rest take the graveyards and towers of their side's order and use each banner when they reach it, an attacker with an even guid counter takes Snowfall first, and a side that has taken every enemy tower it needs goes for the enemy general. A bot that assaulted a node waits beside it until it flips or the core's five-minute capture window passes. The steps show up as `bg node`, `bg objective` and `bg general` in [`.tb bg events`](../server/admin-commands.md).

Warsong Gulch and Arathi Basin objective play is not there yet: a bot on those maps fights the players who attack it, but it does not run flags, capture nodes, defend objectives or follow a leader.

If the server also runs Karrz's Playerbot module, leave this fill off (`TortoiseBots.Bg.Enable = 0`) and let that module run its own Alterac Valley fill: two fills queue the same pool bots against each other.

<a id="battlegrounds-with-your-own-party-bots"></a>
## Joining a battleground with your own bots

Your own bots (alts) queue the normal way through the battlemaster's **Join as Group**: the core queues every member of your party. In a match they follow you and fight alongside you, and they leave with you. The fill never queues these bots itself, but a party bot inside a match counts toward `TortoiseBots.Bg.MaxBots`.

<a id="autonomous-bot-only-matches"></a>
## Not on ForeverCore yet

- Bot-only battleground matches with no real player in the queue.
- Warsong Gulch flag roles and Arathi Basin node strategies.
- Alterac Valley's mines, captains, wing commanders and the map's quest turn-ins; the towers, graveyards, Snowfall and the generals are played.
- Sunnyglade Valley and the Blood Ring arena fills.
