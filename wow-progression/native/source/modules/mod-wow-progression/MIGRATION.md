# Migrating to mod-wow-progression

`mod-wow-progression` replaces the separately installed `mod-playerbot-guild-progression` and
`mod-playerbot-raid-leader` directories. It preserves their behavior as the independent
`guild_progression` and `raid_leader` source subsystems.

The native installer performs the migration automatically:

1. It installs or updates `CyclopsEyeTeam/mod-wow-progression` and archives the two old module
   directories under `.installer/legacy-source-modules`.
2. It creates `server/etc/modules/mod_wow_progression.conf`, copying every existing
   `GuildProgression.*` and `RaidLeader.*` value from the old active configs.
3. It archives the old active and distribution configs under
   `.installer/legacy-module-configs`.
4. It keeps the existing `guild_progression_*` table names and SQL update filenames. AzerothCore's
   update history therefore recognizes migrations already applied by either legacy module.

The compatibility commands `.guildprog` and `.raidleader` remain valid. The combined entry points
are `.wowprog guild`, `.wowprog raid`, `.wowprog status`, and `.wowprog version`.

Client files use the same version as the module's `VERSION` file. By default the installer reads
release assets from `CyclopsEyeTeam/mod-wow-progression`; a future dedicated release repository can
be selected with `WOW_PROGRESSION_RELEASE_REPO` without changing the organization owner.

Rollback material is retained rather than deleted. Do not restore both legacy module source trees
alongside `mod-wow-progression`, because that would register the same scripts and commands twice.
