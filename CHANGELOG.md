# Changelog

All notable changes to TortoiseBotsForever are documented here.

## Unreleased

- Bots can call out six group-useful mechanics in party and raid chat (bomb on the bot, charm, crowd control applied or broken, boss killed, wipe), off by default behind `TortoiseBots.RaidChat.Enable`; `.bot raidchat off|on|status` turns them off for one player.
- Players can raise their dead bots with `.bot revive <bot|all> [here]` (full health and mana at once, no resurrection sickness, no corpse) and summon an owned or hired bot that is outside their party, raid or follow binding; revive is on by default behind `TortoiseBots.Player.Revive`, and both verbs keep one short per-bot wait.
