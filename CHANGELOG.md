# Changelog

All notable changes to TortoiseBotsForever are documented here.

## Unreleased

- `.bot downtime` sends one of your own alts on a town errand: it walks to its class trainer and learns every rank you can pay for, sells its grey junk to a vendor, repairs its gear and comes back. It runs only where you two stand together, and any accepted order (`use` included), formation change or strategy change ends it at once and runs, without a return the order would never honour. An errand never crosses maps: your leaving its map or entering a dungeon ends it, and an alt that gave up is put back where it started or with you, never left outside your instance. A hand-back waits for you to finish loading into the dungeon and counts only once the bot has really arrived; a teleport that combat blocks is retried for up to five minutes, a dungeon that refuses the bot on arrival sends it home and tells you, and a hand-back that never lands tells you so. Off by default behind `TortoiseBots.World.Downtime`, with `MaxDistance` (300 yd) and `MaxMinutes` (15).

- Bots can call out six group-useful mechanics in party and raid chat (bomb on the bot, charm, crowd control applied or broken, boss killed, wipe), off by default behind `TortoiseBots.RaidChat.Enable`; `.bot raidchat off|on|status` turns them off for one player.
- Players can raise their dead bots with `.bot revive <bot|all> [here]` (full health and mana at once, no resurrection sickness, no corpse) and summon an owned or hired bot that is outside their party, raid or follow binding; revive is on by default behind `TortoiseBots.Player.Revive`, and both verbs keep one short per-bot wait.
- An alt that starts playing on its own outside its level band is moved once to a graveyard of a zone that fits its level, so it starts questing there. Never below level 10, in an instance, while grouped with a player or in combat; the other faction's home zones and guarded hostile towns are skipped. `TortoiseBots.AltBots.LevelZone` (default `1`) turns it off.
