# Raid Leader v0.4.17 — Claude Handoff

## Current live status
The v0.4.16 live MC run proved:
- route/trail movement ownership works;
- empty-space traversal now advances;
- trash acquisition/pulls work;
- boss sequencing/instance-state reconciliation works;
- rally/readiness works;
- boss pull fallback works;
- replacement Main Tank selection can keep the raid moving after a tank death;
- Lucifron was killed autonomously in the latest run.

The remaining hard stop observed was boss-flow recovery:

```text
[RaidLeaderFlow] old=recovery new=paused reason=recovery-timeout detail=manual recovery required ... phaseElapsedMs=120206
```

Earlier in the same run:

```text
[RaidLeaderTraverse] state=recovering managedBots=39 aliveBots=36 belowHealth=0 belowMana=0
```

At least one dead mage remained as a corpse in lava and had not released. The old boss Recovery implementation required every managed bot to be alive, so casualties could never satisfy the stable recovery window and eventually forced PAUSED.

## v0.4.17 change
`TickFlowRecovery` is now survivor-aware:
- dead managed bots are counted but do not block the stable recovery gate;
- each dead bot can receive Playerbots' own `release` chat command once per recovery window;
- surviving bots still must be in-world, same-instance and out of combat;
- if the normal recovery timeout fires while combat is quiet, `RecoveryContinueWithSurvivors=1` converts the old fatal pause into a degraded advance;
- no forced resurrection, teleport, or mod-playerbots source modification is introduced.

New defaults:

```ini
RaidLeader.AutonomousFlow.RecoveryReleaseDeadBots = 1
RaidLeader.AutonomousFlow.RecoveryContinueWithSurvivors = 1
```

New logs:

```text
[RaidLeaderRecovery] action=release ...
[RaidLeaderRecovery] state=survivor-ready ...
[RaidLeaderRecovery] state=degraded-continue ...
```

## Architecture rule
Autonomous mode must never require the physical human leader to rescue the run after `.raidleader go`.

Raid Leader owns strategic traversal/orchestration. Playerbots owns individual combat and normal corpse/ghost/resurrection behavior. Casualties may reduce raid strength but should not permanently brick progression.

## Important next test
Build v0.4.17 against the user's full AzerothCore/Playerbots tree, then run MC with no human intervention.

Expected after a boss with casualties:

```text
boss-defeated
-> recovery
-> release dead bot(s) once
-> survivor-ready (or degraded-continue at timeout)
-> next-encounter
-> traversal resumes
```

Watch especially whether the `release` command causes dead bots to enter Playerbots' normal ghost/corpse-return behavior without contaminating Raid Leader movement ownership.

## Files changed from v0.4.16
- `src/RaidLeaderEngine.cpp`
- `src/RaidLeaderEngine.h`
- `src/cs_playerbot_raid_leader.cpp`
- `conf/mod_playerbot_raid_leader.conf.dist`
- added `CYCLOPS-v0.4.17-TEST-NOTES.txt`
- added this handoff
