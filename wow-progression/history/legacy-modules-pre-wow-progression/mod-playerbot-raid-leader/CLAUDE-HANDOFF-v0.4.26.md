# Raid Leader v0.4.26 handoff

Baseline supplied by user: latest module ZIP, reporting v0.4.25.

## Live finding
MC run fell to 33/39 living bots. Dead bots had released and remained ghosts at the graveyard. This matches the v0.4.24 source investigation already in CHANGELOG: grouped Playerbots do not have a dependable autonomous corpse-reclaim path.

## v0.4.26 changes
- `TickCasualtyReintegration` runs alongside autonomous phases.
- Dead managed bots get one `release`, then a 30s default grace period.
- If still dead, rescue waits for the whole managed raid to be out of combat, calls `ResurrectPlayer(1.0f, false)` + `SpawnCorpseBones()`, then `TeleportTo()` a recorded safe-trail point 30yd behind MT (MT fallback).
- Natural revival is detected and clears casualty bookkeeping.
- Boss READY `RequireAllManagedBotsReady` now compares `readyBots` to `aliveBots`, not `managedBots`, so dead casualties cannot wedge a 33/39 survivor raid.
- New config keys documented in `.conf.dist`.

## Safety invariant
No forced rescue during combat. Casualty recovery is asynchronous and never intentionally pauses living survivors.

## Build status
Not compiled here. Run normal Cyclops B -> S rebuild/start and watch `[RaidLeaderCasualty]` logs.
