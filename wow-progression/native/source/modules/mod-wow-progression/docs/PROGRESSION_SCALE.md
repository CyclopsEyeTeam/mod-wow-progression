# WoW Progression scale and bracket ownership

## Shipped foundation

The managed guild's `bracket` is now an enforced content state rather than a
status label:

- XP is stopped at level 60, 70, or 80 for the owner and bound roster.
- A later-bracket raid rejects entry through AzerothCore's map-entry hook.
- `naxx40` credit advances the guild from 60 to 70.
- `sunwell` credit advances the guild from 70 to 80.
- Advancement updates the guild and every roster member, resets the
  bracket-local gear stage, and immediately reopens XP gain.
- The Cyclops Eye status and gearing actions read this same state.

Onyxia's Lair (map 249) and Naxxramas (map 533) are catalogued as level-60
progression maps for gating. This is only ownership and sequencing; it is not a
claim that the stock 3.3.5a encounters have already been restored exactly.

## Required classic-content pack

The 3.3.5a data tree contains the Wrath versions of Onyxia and Naxxramas.
Changing their displayed level or multiplying health is not an authentic
Classic reset: spells, timers, creature composition, loot, achievements,
instance state, and encounter scripts also differ. The eventual versioned
`patch-Z.MPQ`/server content release therefore needs a matched pack with:

1. authoritative 1.12 creature templates and spawn composition;
2. spell and encounter-script differences audited encounter by encounter;
3. 40-player instance limits with no normal/heroic split;
4. Classic loot tables and quest/attunement compatibility;
5. Naxxramas completion emitted as `naxx40`, not `naxx80`;
6. a clean bracket-80 policy for the later Wrath Naxxramas experience.

Until that data is authored and validated live, the module deliberately does
not rewrite every map-249/533 creature to level 60 and call the result Classic.
The existing bracket-relative health/damage controls remain the measurement
surface for that later content pass.

## Planned content-pack scripts

Keep future restoration migrations under:

- `data/sql/world/updates/` for server creature, spawn, loot, quest, access and
  instance-difficulty changes;
- `client/` for matching DBC/texture files included in `patch-Z.MPQ`;
- `tests/` for catalog order, final-boss credit and bracket-unlock regression
  coverage.

Progression quests remain advisory. Raid completion credit is the authority for
bracket advancement.

## Raid travel reward direction

The addon's current raid dropdown uses administrator teleport commands only as
temporary encounter-testing scaffolding. It must be removed from the final
player-facing release.

The intended replacement is one Cyclops travel item unlocked when a bracket is
completed. Its menu lists only raids for which that managed guild already has a
recorded clear, so it is a convenience for returning to conquered content rather
than a way to skip progression. The server must validate completion, bracket and
combat state; the addon may display choices but must never be the authority. A
teleport should place the player at the raid entrance, not inside a live encounter,
and group movement should use the server's acknowledged prepared-roster path.
