-- The final raid of each era is a real bracket gate. Classic Naxxramas is no
-- longer advisory: crediting naxx40 unlocks bracket 70. Sunwell already ships
-- as the final required bracket-70 raid and unlocks bracket 80 in code.
UPDATE `guild_progression_milestone`
SET `advisoryOnly` = 0
WHERE `bracket` = 60 AND `key` = 'naxx40';

