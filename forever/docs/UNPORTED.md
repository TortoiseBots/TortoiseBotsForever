# Features that do not work on ForeverCore yet

The closed list of bot-brain features that are not ported to ForeverCore. The list itself is the table in
`ai/playerbot/UnportedFeatures.h`: one row per feature. This page lists the same rows. On ForeverCore the helpers
(`forever/src/host/TbUnported.h`) call `tbcompat::Unported(Feature::X)`, which counts the call, logs the first one per
name (`TortoiseBots: not ported yet: <name>`) and returns a failure value: "the action did not happen", never an invented value.
On Turtle (`ai/cmangos-compat-unported.h`) every helper is the original call. A slice that ports a feature deletes its row,
its enum entry and its helpers.

`.tb unported` on a running server prints which features the bots actually reached and how often. The player-facing view
of what is missing is [Known limitations](../../docs/play/known-limitations.md).

Each row says why the legacy path cannot run here (a ForeverCore difference, a host replacement, or a feature that
left the build) or names the ticket that still owes it; a row with nothing left to miss is deleted with its table entry
and its counter.

Text is not an unported service: the engine's reply lines come from `ai_playerbot_texts` behind
`TortoiseBots.BotTexts.Enable`, and the module's own whispers go through `tbtext::Whisper` and
`forever/src/host/TbTextCatalog.h` when `TortoiseBots.Texts.Localize = 1`.

## Still answered "not ported yet" (41)

| Feature | What it is |
|---|---|
| packet handler tables | the legacy opcode-to-handler tables (1.12 opcode names); ForeverCore's bot session neither sends nor receives these packets, so nothing is registered |
| item random properties | the random property / suffix of an item (1.12 ItemRandomProperties.dbc); ForeverCore uses item bonus lists |
| bank and keyring slots | the 1.12 keyring slots and bank item slots; ForeverCore has neither (keys live in bags, the bank is bank bags) |
| loot objects | the loot of a creature or game object as a public member (1.12 Creature::loot); ForeverCore keeps loot per looting player |
| equip slot of an item prototype | Player::FindEquipSlot on a prototype; ForeverCore asks about an Item (W6b gear generation uses GearSetPolicy::InventoryTypeFitsSlot) |
| companions | spells with the summon critter effect (1.12 SPELL_EFFECT_SUMMON_CRITTER); ForeverCore has no such effect |
| incoming: group and party | the legacy group and party packets (invite, uninvite, set leader, party command, summon request, duel request). The player-facing forms work through host seams: a client invite, `.bot invite`, a guild invite and a summon all reach the bot; only these packets are not registered. The ready check is answered (the bot session keeps the core's SMSG_READY_CHECK_STARTED for the `ready check` action) |
| incoming: trade and item errors | trade status, buy errors, item push and inventory change failure packets; the master's item use reaches the mimic row through a PlayerScript item-use hook |
| incoming: battleground status | the battleground status packet |
| incoming: experience and honor | level up, xp gain and honor gain packets |
| incoming: emotes | text emote and emote packets |
| incoming: gossip, game object and area trigger | gossip hello, game object use and area trigger packets |
| world update time average | sWorld.GetAverageDiff(): the average world update time, a host value (R4M request 5); ForeverCore keeps no such average |
| talents | talent points and trees (1.12 TalentTab.dbc, Player::GetFreeTalentPoints, GetBonusTalentCount); ForeverCore has no equivalent accessors in the pre-included set |
| guid from spawn data | the loaded unit or game object of a spawn record, and a game object's spawn guid (1.12 layout); ForeverCore generates a loaded object's low guid per map, so a spawn-record guid is not a live lookup key |
| wire form of a GuidPosition | writing a GuidPosition into a packet buffer (1.12 layout) |
| battleground queue | battleground template id from a queue type id (BattleGroundMgr::BGTemplateId); ForeverCore's queue type id is a struct and the mapping is not ported |
| quest link: waits for D3 | extracting a quest id from a chat link (1.12 ChatHandler helper ExtractKeyFromLink); its link branch waits for D3, the spell and item halves are real since S1-R1 |
| game object use | using a game object by the use packet (lightwell, party portal, ritual objects); ForeverCore uses typed packets and a different interact check |
| item and totem casts | the item cheat's hand-built Spell (a poison on a weapon, a potion the bot does not carry) and the lock check that reads Spell internals; an owned item's on-use spell casts through the core's Player::CastItemUseSpell, and a mimicked consumable the bot does not carry through PlayerbotAI::CastSpell |
| game object use | the 1.12 use-packet form of a game object use; the engine's lightwell and ritual callers, the host's object use and the party-portal follow all send the core's typed packet instead |
| item and totem casts | casting an item spell with no owned Item, the item cheat's hand-built Spell (a poison on a weapon, a potion the bot does not carry) and the lock check that reads Spell internals; an owned item's on-use spell casts through the core's Player::CastItemUseSpell |
| skills | skill lines ForeverCore does not name (thrown) and skill writes (SetSkill with the 1.12 argument list) |
| taxi: player-flight follow and instant arrival | graph flights through flight masters: learning the master's node, quoting the fare and flying the core's own ActivateTaxi path (host/TbHostTaxi.cpp), real since W5. Still absent: the legacy taxi endpoint lookups (TaxiSourceDestinationCompat, TaxiNodePositionCompat: a bot following its player's flight) and the instant-flight test shortcut (TaxiInstantFinishCompat, AiPlayerbot.BotInstantFlight) |
| cinematic and camera | cinematic state (watching_cinematic_entry, CinematicEnd); ForeverCore keeps a cinematic manager object |
| camp, rest bonus, water breathing | the camp kit skill (SKILL_SURVIVAL2), rest bonus (SetRestBonus), the water breathing interval |
| movement heartbeat | Player::SendHeartBeat, the client heartbeat a real-player-controlled bot sends; a headless host bot never needs it. The movement generator interrupt is real: the near-teleport ack calls the core's MotionMaster::InterruptOnTeleport |
| chat channels, addon bridge, chat tags | addon messages (SendAddonMessage, BuildChatPacket with a chat tag) and chat channels (ChannelMgr by team); ForeverCore chat is typed packets |
| guild | guild rank rights and member slots (Guild::GetRanksSize, GetMemberSlot, HasRankRight); ForeverCore has Guild::Member and rank ids |
| spawn id of a creature | the spawn record of a creature or game object found by the guid counter (T GetCreatureDataPair(guid.GetCounter()), GetGODataPair); ForeverCore's guid counter is not a spawn id (findings item 20) |
| creature template level | CreatureInfo::level_max (T); ForeverCore templates scale levels per difficulty |
| pools and game events | the pool and game event of a creature or game object found by its guid counter (PoolMgr::IsPartOfAPool, GameEventMgr::GetGameEventId); ForeverCore keys both by spawn id |
| spell data (icon ids) | the 1.12 spell icon index (paladin heal classification, icon comparison); ForeverCore keeps IconFileDataId, not that index. The item charges are real: ItemSpellChargesCompat maps the legacy slot index to the item's ItemEffectEntry |
| boss and raid tactics | the shared rule layer of the boss-tactics tables runs (interrupt, kill first, frontal and blast position, hold and gate holds, linked death, damage holds, freeze, flee, dispel ranking, tank swap and swap-hold, taunt-after, tank post, use object, seek, spread, burn mana, ranged only, anchor, heal reserve, protection potion, threat caps, stand seats). The per-encounter helpers are the remaining gap: Fankriss and Viscidus wait for the Ahn'Qiraj rows (#538), Patchwerk for Naxxramas (#537), and Solnius is Turtle-only custom content that has no ForeverCore encounter to port; the Son walk-out records and the add-crew rows still answer: no rule applies |
| random item tables | RandomItemMgr food picks, reagent and vendor tables; gear generation is handled by W6b TbGearGen + GearSetPolicy |
| talent spec tables | TalentSpec and ClassSpecs, the premade talent specs and their checks; no spec is read (R6B) |
| pool and hire services | the legacy random-bot caches (RandomBotFacade prices and value rows, RandomBotAccountRegistry, AhBotSellerAccount) and the guild order store methods that are not ported; answers: no cache, no order (R6B). The pool identity itself is the host's BotMgr::IsPoolBot, the pinned gear cap is the remembered gear mode (host/gear/TbGearMode.cpp), and the hire, claim, autonomous-alt and activity-lease services are host code |
| camp spots table | CampMgr, the table of camp spots (ai_playerbot_camp) and the active camp list; empty (R6B) |
| other legacy services | small out-of-slice helpers the slice still links against: mount spell test, emote variants, grind instance filter, meeting stone spot search, fishing session end and fishing spot guard, guild charter petition, and the free-bot trainer table and battlemaster list. The cheat mask words, the db store and the cast-cancel writer are real in the slice; the pet and ammo half of the old bot factory is real in host/TbHostPetFactory.cpp, so its feature row is gone |
| loot tables: shared drop maps | the drop maps built from the loot templates through the shared value context (entry loot list, item drop list, loot chance); the shared context is not built on ForeverCore. The templates themselves (creature, game object, reference, item) are copied from the world database since slice 9 and read by the chest check |
| loot: game objects, pickpocketing and disenchant loot | looting a game object (herb or ore node, goober) through the bot brain's own open path, pickpocketing and disenchant loot, and the loot templates of those types; chests (slice 9), the host herb/ore errand (W7), a fishing bobber (host errand) and skinning a looted corpse are looted |
| item use on a game object, openable items and a cast with no bot session | using an item on a game object, opening a bag item that holds loot (CMSG_OPEN_ITEM), an item whose only effect the core will not cast on use (a LEGACY item), and a use from a session that is not a bot. An owned item used from the bags (potions, healthstones, mana consumables, bandages, scrolls, elixirs, flasks, food buffs, weapon stones, poison on a weapon) casts through the core's own Player::CastItemUseSpell (slice 2, I2; the item families on ForeverCore) |
| battleground release aura | the Waiting to Resurrect aura (spell 2584) a bot casts on itself when it releases inside a battleground (ReleaseSpiritAction); on ForeverCore the core puts it on a player itself when the spirit guide is chosen (Player::SetAreaSpiritHealer), and the host queues a dead bot at the nearest area spirit healer (BG1, forever/src/host/bg/TbBgQueue.cpp), so the helper stays a no-op and nothing is cast by the engine |

## In the table but no longer called (5)

These rows stay in `UnportedFeatures.h`, but no code reaches them on this core: a host seam replaced the legacy call,
the feature was ported, or its code left the build. Each row's wording says what, if anything, is still missing;
delete the row when nothing is.

| Feature | What it was / what remains |
|---|---|
| item display id | ItemPrototype::DisplayInfoID, used to find consumables that look the same; the mirror prototype has no display id |
| transports: legacy boarding and follow | boat, zeppelin and tram rides through the host ride seam (tbhost::ride: board a stopped transport, ride it across the map and leave at the destination dock, real since W5) and the walker's lifts (MesaLiftPolicy.h). Still absent: the legacy move-on/move-off-transport path and following a unit across a transport (FollowOnTransport answers no) |
| travel: remaining destinations and errands | TravelMgr and the travel graph, real since W4: nodes, links and costs load or generate on first boot, the chooser and walker use them, and the area levels, quest travel table and taxi-node zones load. Still absent from the destination set: auction-house, mailbox, boss and gathering-node destinations and the city, guild-meeting, mount-vendor and pet/trade-trainer errands (#302, #583) |
| incoming: legacy taxi packet rows | the legacy incoming activate-taxi and learn/clear-node packet handlers; a bot flight starts through the core's own typed ActivateTaxi handler (host/TbHostTaxi.cpp), so the legacy handler rows are not registered and nothing else in taxi input is missing |
| trace and observability services | WhyTraceService, RunTraceService and ObservabilityEmitter are switched off on ForeverCore, every hook a no-op (R6B); the combat monitor is ported (host/cmd/TbCmdCombat.cpp) |
