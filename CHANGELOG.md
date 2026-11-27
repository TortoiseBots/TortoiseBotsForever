# Changelog

All notable changes to TortoiseBotsForever are documented here.

## Unreleased

- Bots can call out six group-useful mechanics in party and raid chat (bomb on the bot, charm, crowd control applied or broken, boss killed, wipe), off by default behind `TortoiseBots.RaidChat.Enable`; `.bot raidchat off|on|status` turns them off for one player.
- Players can raise their dead bots with `.bot revive <bot|all> [here]` (full health and mana at once, no resurrection sickness, no corpse) and summon an owned or hired bot that is outside their party, raid or follow binding; revive is on by default behind `TortoiseBots.Player.Revive`, and both verbs keep one short per-bot wait.
- An alt that starts playing on its own outside its level band is moved once to a graveyard of a zone that fits its level, so it starts questing there. Never below level 10, in an instance, while grouped with a player or in combat; the other faction's home zones and guarded hostile towns are skipped. `TortoiseBots.AltBots.LevelZone` (default `1`) turns it off.
