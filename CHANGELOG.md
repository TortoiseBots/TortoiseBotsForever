# Changelog

All notable changes to TortoiseBotsForever are documented here.

## Unreleased

- `.bot downtime` sends one of your own alts on a town errand: it walks to its class trainer and learns every rank you can pay for, sells its grey junk to a vendor, repairs its gear and comes back. It runs only where you two stand together, and any accepted order (`use` included), formation change or strategy change ends it at once and runs. An errand never crosses maps: your leaving its map or entering a dungeon ends it, and an alt that gave up is put back where it started or with you, never left outside your instance; a teleport into your dungeon that combat blocks is retried for up to five minutes and a hand-back that never lands tells you so. Off by default behind `TortoiseBots.World.Downtime`, with `MaxDistance` (300 yd) and `MaxMinutes` (15).

- Bots can call out six group-useful mechanics in party and raid chat (bomb on the bot, charm, crowd control applied or broken, boss killed, wipe), off by default behind `TortoiseBots.RaidChat.Enable`; `.bot raidchat off|on|status` turns them off for one player.
- Players can raise their dead bots with `.bot revive <bot|all> [here]` (full health and mana at once, no resurrection sickness, no corpse) and summon an owned or hired bot that is outside their party, raid or follow binding; revive is on by default behind `TortoiseBots.Player.Revive`, and both verbs keep one short per-bot wait.
