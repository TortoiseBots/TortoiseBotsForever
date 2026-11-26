---
id: play-resist-gear
title: Resist Gear for Raid Bosses
category: play
summary: What the resistance-gear swap does for a bot in a raid group, when a bot arms it and how it comes off, the three TortoiseBots.RaidResistGear settings, the read-out keys, and the characters-database store that survives a crash.
tags: [raid, resistance, gear, swap, settings, bank]
relates_to:
  - play-dungeons-and-raids
  - play-features
  - server-configuration
---

# Resist Gear for Raid Bosses

Many raid bosses lean on one spell school (Ragnaros and most of Molten Core on fire, the Shadow bosses on shadow, Sapphiron on frost). A tank or a damage dealer in the wrong resistance set takes far more damage than it needs to, so the module can put the resistance pieces a bot already carries into the slots they fit, then put the bot's own pieces back afterwards.

The swap is **in place**: `Player::SwapItem`, the piece that leaves a slot lands in the bag row the incoming piece came from. Nothing is bought, created, sold or destroyed, and the bot's kit is the same kit afterwards.

## When a bot puts the set on

A bot of a raid group that has a real player in it (hired or commanded alike), standing on a raid map, does this out of combat and while alive:

- Once a listed boss of the table is **alive within the arming distance** (`TortoiseBots.RaidResistGear.Range`, 60 yd by default), the bot puts on the resistance pieces of that boss's school, before the pull. When two listed bosses of different schools are both in reach, the **nearer** one decides the set.
- The bot remembers **which boss** it armed for, and the set belongs to that boss and the bosses of the same school: a raid like Molten Core mixes fire and shadow, and a fire set is not the set for a shadow boss.
- A bot already wearing a set never plans a second one, and a fight is never interrupted for a swap. A swap also waits while the bot is casting or channelling.
- A free bot, a bot with no real player in its group, and any bot outside a raid map never swap.

Arming and releasing are one decision with room in the middle, not two tests that can disagree. The set goes on inside the arming distance and comes off only once its reason is really gone: no boss of the held school has been alive within **20 yd past the arming distance** (80 yd by default) for the release delay, or the bot leaves the raid map or the group. That wider release distance is why a bot standing near the arming edge keeps the set instead of taking it off and putting it back on every second. The same margin settles two bosses that stand close: while a boss of the held school is still inside the wider distance the set stays, and only when the other school's boss is the one in reach does the held set come off.

The rows that do this are a non-combat strategy (`resist gear`). They are given to a bot while the key is on when its kit is built (at login, and on a role or master change), so a server that turns the key on starts arming as its bots log in; turning it off takes effect at once and releases every held set.

## Which pieces go on

A replacement must come from the bot's own bags (never the bank) and carry more of the boss's school than the worn piece:

| Slot group | Slots |
| :--- | :--- |
| Everyone | neck, back, waist, wrists, both fingers |
| Non-tanks only | head, shoulders, chest, legs, feet, hands |
| Never | shirt, trinkets, ranged/relic, weapons, tabard |

- In each slot the bag piece with the most resistance of that school wins, as long as it beats the worn piece by at least 5 and the server would let this bot wear it there.
- A worn piece the bot's keep/equip order pins stays where it is.
- One ring never fills both fingers.
- The boss table (`forever/data/raid/boss-resist.csv`) names the raid bosses whose school is known; the module checks every row against the spell's own school when it builds its index.

## The hold, and getting the set off again

The module remembers every piece it put on. While a set is held:

- The automatic upgrade pass leaves the resist piece alone instead of "improving" it back into the bags.
- A wipe does not take the set off: the boss is still up, so the raid goes back to the same fight in the same set. A bot that dies keeps the set through the ghost and the whole run back from the graveyard, however far it is, for as long as a boss of its own school is alive; coming back within the release distance makes it an ordinary hold again.
- The set comes off when its reason is really gone:
  - the boss is dead or gone, and no other boss of its school is alive on the map; or
  - no boss of its school has been alive within 20 yd past the arming distance for the release delay (`TortoiseBots.RaidResistGear.ReleaseSeconds`, 15 s by default); or
  - the boss at hand asks for **another school** (the nearest listed boss in the arming distance is of a different school and no boss of the held school is inside the wider distance): the raid walked on to a different fight, so the set comes off before the pull and the right one goes on. That is one release and one arm, never a set swapping back and forth.

  A delay of `0` means "as soon as the reason is gone", never "immediately": a boss that is still there keeps the set whatever the delay. The delay is counted from the first moment the reason is gone: the rows only run out of combat, so after a kill the count starts when the fight ends, not from the moment the boss fell.
- The server drops the empty part of a raid map after a few minutes with nobody in it, so a boss the raid left behind is not loaded any more. That boss counts as **alive, not dead**: a raid waiting out a wipe at the entrance does not have its set swapped off and on for it. The recorded respawn of the boss it armed for is the one thing that says the boss really died there; and a bot that leaves the raid map releases the set either way.
- The hold keeps the **map and instance** the set went on for, and a bot that stands on another map, or in another instance of the same raid, releases the set at once: the armed boss is not on that map, so its absence there is not the "unknown, keep it" case above. This survives the bot's own strategy rows being rebuilt (a role or master change): the rebuilt rows ask the hold where the set belongs instead of taking the bot's new position for it. A set read back from the database after a crash or a logout is anchored to the map where the bot recovers it, since that is where its pieces are.
- The bot also puts the set back when it leaves the raid group, its group has no real player left, the bot is no longer on a raid map, or the feature is switched off: the world checks every held set once a second and asks for a release.
- A release that cannot finish keeps the pieces on and tries again: a dead bot, a bot in combat, a full bag, a piece the server refuses. The first passes are 5 seconds apart, then one a minute, for as long as the bot lives. Nothing is ever dropped while a piece is still named.
- The bot's own piece must be in the bags to be swapped back. If it is in the bank, the pass reports it and keeps the hold; put the piece back in the bags and a later pass restores the set.
- Logging out puts back what it can; the rest comes back at the next login.

## Surviving a crash or a restart

Each held piece is one row of the characters table `tortoise_bots_resist_hold`, written **before** any piece moves — if that record cannot be written, no swap happens, because a resist piece on a bot with nothing recording it is a piece nothing puts back. The row also carries the hold's state (whether the set is simply on, or a release was asked for and did not finish) and the boss entry the set went on for. A logout puts back what it can; the rest is restored at the next login, and a crash or a restart is restored the same way.

The table is applied from `forever/sql/characters/2026_11_24_11_tb_resist_hold.sql`, `2026_11_25_00_tb_resist_hold_state.sql` and `2026_11_25_10_tb_resist_hold_boss.sql`; the module also creates it itself when the database user may create tables. Without it the hold is kept in memory only and one log line says so.

## Settings

All three live in `worldserver.conf.d/tortoisebots.conf` (`TortoiseBots.*`), are read at load (`.reload config` re-reads them), and are off/inert until a server admin changes them.

| Key | Default | Meaning |
| :--- | :--- | :--- |
| `TortoiseBots.RaidResistGear.Enable` | `0` | The swap itself. At `0` nothing swaps; turning it off while a set is held releases the set. |
| `TortoiseBots.RaidResistGear.Range` | `60` | Arming distance in yards (5-200) for the automatic boss-range step: the nearest listed boss alive inside it puts that boss's set on, and another school's boss inside it releases a set held for a fight that is over. The release distance is 20 yd wider, so a bot at the edge keeps the set. |
| `TortoiseBots.RaidResistGear.ReleaseSeconds` | `15` | Release delay in seconds (0-600): how long the reason has to be gone (the boss dead or 20 yd past the arming distance) before the bot's own pieces go back, counted from the first moment it is seen gone. `0` releases as soon as that reason is gone. |

## Reading it back

`.tb state <bot>` shows the bot's six worn resistances as `resist=<holy>,<fire>,<nature>,<frost>,<shadow>,<arcane>`, and, when the module is holding a set on that bot, `rgear=<school>:<pieces>`. `.tb gear <bot|party> show` prints the same resist tuple per equipped slot as `res=`. The line format is in [the command reference](../../forever/docs/TB-COMMANDS.md) (section 7 for the keys, the `.tb state` keys for the read-out).

## What this build does not do yet

- Nothing is bought, created or chosen: the swap only moves pieces the bot already carries, and a bot with no resistance piece in its bags stays as it is.
- The boss's school comes from the table in `forever/data/raid/boss-resist.csv`; a boss that is not on it never arms a set.
- A keep/equip order is respected in full (a pinned worn piece stays), but a bot's stat weights and talents are not consulted: this is a swap between sets the bot owns, not a gear choice.
- With the shipped default (`Enable = 0`) nothing changes at all.
