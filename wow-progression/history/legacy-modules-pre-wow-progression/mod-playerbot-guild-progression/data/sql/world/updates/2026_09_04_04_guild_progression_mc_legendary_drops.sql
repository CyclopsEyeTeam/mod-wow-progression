-- Molten Core's three defining legendary drops use a progression-friendly
-- one-in-two chance. Keep the creature predicate explicit so similarly named
-- or custom loot rows elsewhere are not changed.
UPDATE `creature_loot_template`
SET `Chance` = 50
WHERE (`Entry` = 11502 AND `Item` = 17204) -- Ragnaros: Eye of Sulfuras
   OR (`Entry` = 12056 AND `Item` = 18563) -- Baron Geddon: left binding
   OR (`Entry` = 12057 AND `Item` = 18564); -- Garr: right binding
