-- zulfarrak: arm Zum'rah's area trigger on the plan's walk in.
--
-- The shipped plan's move at leg 11 seq 101 (1903 1014 11.8, inside trigger 962's
-- 10 yd sphere at 1909.27 1015.11 11.52) was written with entry 0, so a run never
-- armed 962 and an all-bot party with the default empty AiPlayerbot.BotAreaTriggers
-- never started at_zumrah: Witch Doctor Zum'rah stayed friendly and the run stalled.
-- Name the trigger in `entry` (the run arms it from here until it fired once) and
-- replace the comment that still asked for the allowlist.
--
-- Idempotent: one UPDATE of the plan's own row.
-- Never edit this file once applied; add a newer migration.

UPDATE `ai_dungeon_step` SET `entry` = 962,
`comment` = 'area trigger 962: the bot walks into the zone; the step names it in entry, so the run arms it from here until it fired once (no AiPlayerbot.BotAreaTriggers needed); expect unit 7271 hostile'
WHERE `plan` = 'zulfarrak' AND `leg` = 11 AND `seq` = 101 AND `kind` = 'move';
