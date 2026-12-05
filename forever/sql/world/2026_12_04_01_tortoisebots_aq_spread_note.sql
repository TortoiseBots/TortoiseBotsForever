-- Stand owns a seated bot before Spread; this rule serves unseated ranged bots.
UPDATE `ai_boss_tactic`
SET `comment`='Viscidus: unseated ranged keep 10 yd apart; valid 18-yd stand seats take priority'
WHERE `map`=531 AND `boss_entry`=15299 AND `kind`='spread';
