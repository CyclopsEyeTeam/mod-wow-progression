# WoW Progression

`mod-wow-progression` is the single installable CyclopsEyeTeam AzerothCore module. It contains two
separate internal subsystems:

- `src/guild_progression`: persistent roster, progression, rewards, Cyclops Eye and NPC ownership.
- `src/raid_leader`: raid routing, main-tank travel leadership, formation and encounter activation.

Raid Leader may call Guild Progression through its public manager interface, but Guild Progression
does not depend on Raid Leader. Playerbots continues to own combat behavior.

## Compatibility

The existing `.guildprog` and `.raidleader` commands, `GuildProgression.*` and `RaidLeader.*`
configuration keys, and `guild_progression_*` database tables are intentionally retained. The new
umbrella commands are `.wowprog status`, `.wowprog raid ...` and `.wowprog guild ...`. Installation now uses one config file:
`mod_wow_progression.conf`.

## Native launcher status

The module is authoritative for progression semantics. Every five seconds it
materializes one presentation-ready row per managed guild in
`acore_characters.wow_progression_launcher_status`. The native launcher joins
that projection to AzerothCore's ordinary `characters`, `guild_member`, and
`guild` tables using the installer's localhost-only `cyclops_launcher` account.
That account has SELECT access only; the launcher never uses the server account
and never computes milestone, unlock, gearing, or raid-flow rules itself.

The status schema is versioned by `statusVersion`. Consumers should treat
unknown newer versions as forward-compatible display data and must not write to
the projection.

See [MIGRATION.md](MIGRATION.md) for the native installer's compatibility and rollback behavior.

Combined module version: `0.2.5`. Subsystem versions: Guild Progression `0.7.4` and Raid Leader
`0.5.18`.

## Client release contract

Published releases are read from the `CyclopsEyeTeam` GitHub organization. A compatible client
release must use the same version as `VERSION` and provide:

- `patch-Z.MPQ`
- `CyclopsRaidLeader.zip`
- `SHA256SUMS`, containing SHA-256 records for both assets

The addon archive must contain `CyclopsRaidLeader/CyclopsRaidLeader.toc`; its `## Interface` must be
`30300`, and its `## X-WoW-Progression-Version` (preferred) or `## Version` must match the release.

Profession skill ranks are account-wide when
`GuildProgression.AccountBoundProfessionLevels` is enabled. The highest value
earned on any character is reconciled to the others at login; recipes remain
character-specific. A managed guild owner can use **Enchant My Equipped Gear**
through the Cyclops Eye (or `.guildprog enchant`) to ask the strongest available
Active-roster enchanter to apply the best compatible permanent enchants that bot
actually knows. The action is idempotent and will not replace a stronger enchant.
