## v0.5.11 - Razorgore Escort, Egg Progress, and Wipe Recovery

- Fixed the live Razorgore escort selecting a Corrupted Red Whelp through the generic boss-trash
  scan. The initiation escort now targets Grethok the Controller (entry 12557) explicitly, walks
  the Main Tank into line-of-sight engagement range, and only then asks Playerbots to attack.
- Live v0.5.10 evidence confirmed the bot used the Orb of Domination and acquired Razorgore, but
  the controller entered alone while the Main Tank remained at the gate. The initial controller is
  now paired with the Main Tank; the tank engages an orb protector through Playerbots before orb use
  and the controller is held whenever it gets ahead.
- Fixed successful egg casts repeatedly targeting the same activated egg for its full despawn delay.
  Egg selection now considers only spawned `GO_READY` eggs, so each successful cast advances to a
  fresh egg.
- Successful control acquisition and successful egg destruction now reset the scripted inactivity
  timer. Active Phase 1 progress can no longer hit the five-minute activation timeout merely because
  the entire room takes longer than five minutes.
- Added mass-casualty recovery. With at least 50% of managed bots dead, survivor-only progression is
  blocked; after ten combat-free seconds the dead roster is revived and reassembled at the current
  authored route gate. Existing Guild Progression main-tank restoration then returns ownership to
  the original tank.
- Added `WipeRecoveryEnabled`, `WipeRecoveryDeadPct`, and `WipeRecoveryDelayMs`, plus regression
  coverage for the mass-casualty threshold.
- Made Vaelastrasz's mandatory dialogue gate self-discovering. Raid Leader now finds the friendly
  dragon without relying on a combat target, moves the Main Tank into gossip range, issues the core
  script's exact `21334/0` selection, confirms that gossip was consumed, retries with repositioning,
  and blocks progression on bounded failure instead of silently advancing.

## v0.5.10 - Mandatory Razorgore Orb Start

- Fixed the BWL entry deadlock where normal encounter detection could not see Razorgore until the
  Orb of Domination had already started combat. The authored Razorgore interaction gate now detects
  both the orb and boss and explicitly transfers the objective into encounter activation.
- Orb use now selects and logs an eligible non-tank Playerbot, moves it into interaction range,
  issues the real game-object use opcode, and confirms success from Razorgore's actual charmer GUID.
- Failed interactions are repositioned and retried. After eight attempts by default, progression
  pauses with a clear mandatory-objective reason instead of advancing deeper into BWL.
- Added distinct logs for orb detection, controller selection, movement, interaction attempts,
  confirmed success/failure, retry count, encounter start, and progression blocking.
- Centralized the generic route-skip predicate and classified Razorgore as mandatory. Interact,
  Boss, Risk, Checkpoint, and Complete nodes remain ineligible for generic watchdog skipping.
- Added policy/catalog regression coverage and a live validation script. The first rebuilt raid
  subsequently confirmed real orb use and control acquisition in Server.log.

## v0.5.9 - Recorded Blackwing Lair Route

- Imported all 263 contiguous map-469 points from the in-game BWL recording without coordinate
  interpolation or guessed shortcuts.
- Replaced the placeholder zero-length BWL boss goals with eight ordered route gates: Razorgore,
  Vaelastrasz, Broodlord, Firemaw, Ebonroc, Flamegor, Chromaggus, and Nefarian.
- Reconciled the sparse manual boss marks against the core's real boss spawn/object positions.
  Firemaw and Ebonroc gates reuse recorded WAIT positions; Razorgore and Nefarian use recorded
  interaction/staging positions.
- The Main Tank now starts the final event through Victor Nefarius gossip menu 21332. The add phase
  and subsequent Nefarian combat remain under Playerbots control.

## v0.5.8 - Raid-Clear Looting Countdown

- Successful acknowledged Guild Progression raid clears now print a clear completion message and
  start a 60-second looting window.
- Countdown notices appear at 30 and 10 seconds, then from 5 through 1. At zero, Raid Leader calls
  Guild Progression's managed-roster-only dismissal queue; standalone raids are never affected.
- Added `GuildProgressionAutoDismissEnabled` and `GuildProgressionAutoDismissDelayMs` (default
  60000). The timer is terminal and cannot restart route, formation, recovery, or combat control.

## v0.5.7 - Incidental-Aggro Diversion

- Fixed the Main Tank continuing toward an unengaged traversal target after a different creature
  established real aggro. The existing combat interlock cleared only Raid Leader's target GUID;
  it did not cancel the already-running Playerbots attack/approach order, while strict v0.5 combat
  yield disabled the older continuous aggro-redirect system.
- On the combat handoff edge, Raid Leader now checks the managed raid's real attacker sets. If the
  intended target itself is still out of combat, its approach is cancelled and the Main Tank gets
  one explicit assignment to the active threat that intercepted the raid.
- Threats attacking the Main Tank are preferred, then healer attackers, then other raid attackers;
  distance breaks ties. The intended target and all approach bookkeeping are discarded before Raid
  Leader yields. If the intended target successfully entered combat, linked adds do not trigger a
  false diversion.
- Added `Traversal.DivertOnIncidentalAggroEnabled`, enabled by default.

## v0.5.6 - Baron Geddon Accidental-Pickup Fallback

- The live log confirmed Geddon was entering the encounter already in combat (`external-pull`),
  bypassing the existing pre-combat moving-boss retreat exactly when his patrol reached the raid.
- Geddon's catalog step now opts into a bounded external-pickup fallback. Raid Leader captures a
  safe point 30 yards back on the Main Tank's recorded trail, assigns the tank to Geddon, and
  reissues movement toward that point briefly through fear or combat-AI interruptions.
- Only the Main Tank is directly moved, only on an unplanned encounter start, and only for up to
  12 seconds. Arrival or timeout permanently ends the exception for that encounter and restores
  full movement/combat ownership to Playerbots.
- Added configuration for enabling, trail distance, arrival tolerance, maximum duration, and
  movement reissue cadence. Other bosses remain unchanged unless explicitly opted in by catalog.

## v0.5.5 - Main Tank Starts Ragnaros

- Ragnaros is now a scripted, observe-only encounter start rather than an ordinary attack pull.
- At the final Molten Core boss gate, the Main Tank walks to the defeated friendly Majordomo,
  settles the raid into its Main-Tank-relative formation, and selects the core's real gossip menu
  (`4108`) to begin the Ragnaros summon sequence.
- Raid Leader holds formation through the non-attackable introduction. Ragnaros's own core script
  starts combat with `DoZoneInCombat`; at that point Raid Leader yields movement and combat to
  Playerbots as usual. A bounded activation timeout prevents an absent/broken Majordomo from
  leaving the run silently stuck forever.

## v0.5.4 - Unresolved Boss Route Gates

- Fixed the live Molten Core skip from Shazzrah sub-goal 11/20 to Sulfuron's approach at 13/20.
  The log showed combat movement pulling the Main Tank off-route, after which nearest-node
  reconciliation jumped from node 252 to 273 across Shazzrah's boss node 260.
- Route reconciliation is now capped at the currently expected boss sub-goal. A cursor already
  beyond that gate repairs itself back to the boss node.
- Reaching an unresolved boss breadcrumb stages the raid but no longer advances the physical route.
  Only completing/reconciling that encounter permits travel toward the next sub-goal.
- Added policy regression coverage for the exact `252 -> 273` / boss-node-260 failure.

## v0.5.3 - Blackwing Lair Scripted Starts

- Added a bounded `Activating` flow phase for encounter mechanics that happen after formation but
  before normal boss combat ownership.
- Razorgore now assigns an eligible non-tank orb controller, uses the Orb of Domination, moves the
  controlled boss between eggs and destroys them. Raid Leader yields as soon as the instance marks
  the egg event complete; Playerbots retains its existing Phase 2 positioning and combat behavior.
- Vaelastrasz now has the Main Tank select the scripted opening dialogue after the raid formation is
  settled. Raid Leader yields when the speech completes and combat starts.
- Scripted activation is catalog data, separately timed and deliberately limited to these two
  source-backed BWL starts. Observe-only encounters without a safe activation remain manual.

## v0.5.2 - Boss Staging Formation and Scripted Victory Detection

- Boss readiness now actively settles the managed raid into its Main Tank-relative formation before
  engagement. Automatic pulls wait for the formation readiness gate, while scripted/manual-start
  encounters form first and then pause with a clear "formation ready" instruction.
- Formation movement remains strictly pre-combat. If the boss or any managed raid member enters
  combat, Raid Leader stops issuing formation movement and Playerbots owns the fight.
- Instance-script `DONE` state is now an authoritative victory signal alongside boss death. This
  fixes Majordomo Executus, who becomes friendly and evades rather than dying after his adds fall.
- Living scripted-defeat NPCs whose encounter is already `DONE` are excluded from boss discovery,
  preventing Majordomo from being reacquired after recovery instead of advancing to Ragnaros.

## v0.5.1 - Main Tank Restoration and Boss Pull Retry

- A naturally resurrected Guild Progression Main Tank now regains durable raid leadership once it
  has rejoined the replacement within the normal readiness radius and both are out of combat.
  Emergency replacement ownership is preserved while combat is active or the original tank is
  still separated from the raid.
- A single rejected boss pull command no longer permanently pauses the route. Raid Leader reruns
  the readiness window and retries up to three times, matching the existing bounded trash-pull
  behavior. Pull validation and Playerbots action refusals now include explicit diagnostic reasons.

## v0.4.44 - Spectate-Off Stay-Hold Release Fix (this session) — regroup silently blocked after a spectate cycle

- Live-test report right after a `.raidleader spectate` on/off cycle: "regroup dosent seem to do much even though group is split".
- Pulled a fresh Server.log before writing anything, per standing discipline. Found `[RaidLeaderRegroup] state=auto tank=... moved=0 skippedCombat=0 skippedStay=38 near=27 required=34` repeating identically, tick after tick, with zero change — every non-tank managed bot blocked by `skippedStay`, meaning the real Playerbots "stay" NonCombatStrategy was active on essentially the whole raid.
- **Root cause**: `ResetTraversalState`'s `holdInPlace` branch applies a raid-wide `+stay` hold (`SetRaidStayForMainTankDown`) whenever a pause/wipe/stop transition lands while `state.spectating` is true — confirmed by grep this is now the ONLY real caller of that `apply=true` path left in this file (the mechanism's original purpose, a genuinely-downed Main Tank, is itself commented as superseded). `SetSpectate` — the function `.raidleader spectate off` actually calls — never released that hold itself; it only ever got lifted by `ResetTraversalState`'s own `holdInPlace=false` branch, which only runs on the NEXT unrelated pause/resume transition, not on the spectate toggle. So `.raidleader spectate off` correctly restored the leader's own attackability and reported "Normal participation rules restored" — but left the entire raid glued in place by `+stay` until some other transition happened to fire. That's exactly what "regroup doesn't do much" looks like: nothing was lost, it was deliberately held past the point the hold was meant to end.
- **Fix**: `SetSpectate`'s turn-off branch now also releases the hold directly — `if (state.traversalMainTankDownStayApplied) SetRaidStayForMainTankDown(leader, state, false);` — unconditional on that one flag, the exact same no-extra-condition release `ResetTraversalState`'s own `holdInPlace=false` branch already uses, so no new risk beyond what that existing branch already accepts.
- No new config — a correctness fix to existing default-on behavior, not a new toggle.
- Build-unconfirmed as of this write-up, balance-checked (brace/paren/quote counts clean), config-key drift-checked (102 keys, unchanged), header pointer-type audit re-run (no new pointer types).

## v0.4.43 - CountNearbyHostiles Self-Count Fix (this session) — boss-safety gate could never pass

- User report while genuinely stuck: "same sesh not rebuilt yet but stuck on 2nd boss again". Log showed the raid fully ready (39/39 alive, healthy, in position, zero in combat) but permanently blocked with `reason=ready-timeout detail="hostile mobs are still near the boss"` on Magmadar.
- First proposed this as a design trade-off (force-through / actively clear trash / leave manual) and asked the user directly. Their answer — "the boss is the only mob in the room" — was the decisive clue: not a real trash problem, a detection bug.
- **Root cause**: `CountNearbyHostiles` (added v0.4.33) never excluded its own anchor from the "nearby hostile" search run around that anchor. `NearestHostileUnitToAnchorCheck` only checks distance/exclude-list/`IsValidAttackTarget` — and a boss is trivially a valid attack target for the Main Tank, so the search finds the anchor itself at distance 0 and counts it as its own nearby hostile. For v0.4.38's boss-surrounding-mobs gate (`CountNearbyHostiles(...) > 0`), this meant the gate could NEVER pass, for any boss, in any room, even a genuinely empty one — a hard, permanent deadlock, confirmed exactly as the user described it.
- The two older call sites (v0.4.27's auto-pull crowding check, v0.4.33's own large-pack gate) had the identical off-by-one inflation the whole time, just masked by thresholds requiring 3+, where counting the target once alongside real neighbors rarely tipped the gate alone.
- **Fix**: `CountNearbyHostiles` now seeds its exclude set with the anchor's own guid before searching — one shared root fix for all three call sites.
- Every `nearbyCount=N` value logged earlier this session (v0.4.38-v0.4.42's own write-ups included) was one higher than the number of other creatures actually present — doesn't change the correctness of anything already shipped, worth knowing when reading historical logs.
- Build-unconfirmed, and this build hasn't been rebuilt since v0.4.42 either — both waiting on the same next rebuild. Balance-checked (a real unbalanced-paren typo in this version's own chat-version text was caught and fixed by the balance check itself, not a compiler), config-key drift-checked (102 keys, unchanged — pure bug fix, no new config), header pointer-type audit re-run (no new pointer types).

## v0.4.42 - Aggro-Redirect Behind-Tank Gate (this session) — the real "tank runs back" fix

- User request: "1st pull i stopped if you wann have a look, pulls mob, runs back with it" -- deliberately stopped mid-pull on the FIRST rebuild of this session's work (v0.4.38-v0.4.41) so this could be looked at directly.
- **The real mechanism behind the whole session's repeated "tank runs back" reports.** Earlier this session, three suspected mechanisms (post-pull retreat, drag-back, Cohesion force-recall) were all checked against multiple logs and found firing zero times each -- correctly ruled out. `TickAggroRedirect` (v0.4.29/32/34) was never on that list, because it doesn't log any of those three tags or issue a `MovePoint` directly -- it moves the tank indirectly, by switching its attack target and letting Playerbots' own native melee-approach AI walk it there.
- **Root cause, confirmed from this pull's own `[RaidLeaderTrail]` position data:** the pull had `nearbyCount=2` (two Molten Giants). The first was pulled normally (`retreat=0.0 trailRetreat=false`, matching every earlier log). The second then started hitting raid members -- three `[RaidLeaderAggro] state=redirect` events fired, all `emergency=false`: one `tier=0` (the tank himself, legitimate) then two `tier=2` (raid members, both well above emergency health). `AggroRedirectMaxDistance` only ever checked HOW FAR a candidate was from the tank, never which DIRECTION -- so the tank walked backward to reach it. The trail proves it: the tank advanced to `(1106.4,-522.9)`, then three consecutive points walked it BACKWARD through `(1103.6,-519.2)` -> `(1101.0,-515.7)` -> `(1097.5,-511.0)` -- the last an exact match for a position already passed several ticks earlier -- before resuming forward again.
- **Fix**: new `AggroRedirectBehindGateEnabled` (default on). Computes a forward-direction vector from the last two recorded `traversalTrail` points (same trail data `GetTrailPointAtLag` already reads). Any candidate that is NOT `tier 0` and NOT at/below `AggroRedirectEmergencyHealthPct`, sitting more than `AggroRedirectBehindToleranceDistance` yards (default 8) behind that direction, is skipped instead of redirected onto. Doesn't leave anyone undefended -- a healthy raid member still fights back on their own regardless, and a genuine emergency still overrides this exactly as before, direction or no. A no-op with fewer than two trail points recorded (route just started), so it can never newly block a redirect the old code would have allowed when direction genuinely isn't known yet.
- New config: `Traversal.AggroRedirectBehindGateEnabled` (default on), `Traversal.AggroRedirectBehindToleranceDistance` (default 8yd).
- Build-unconfirmed as of this write-up -- the first version this session diagnosed against a log from a build that actually includes v0.4.38-v0.4.41 (Server.log rotated fresh at rebuild). Balance-checked (a real unbalanced-paren typo in this version's own chat-version-text was caught and fixed by the balance check itself, not a compiler), config-key drift-checked (102 keys, zero missing either direction), header pointer-type audit re-run (no new pointer types).

## v0.4.41 - Regroup Stale-Combat Fix + Diagnostics (this session)

- Direct user request: "can you fix regroup it not doing anything for the wondering bots, they always spread out, maybe regroup can generate a position behind tank and all wonder bots run to it".
- Pulled a fresh Server.log first, per standing discipline. `[RaidLeaderCohesion] state=hold` showed `near=33 required=34` held IDENTICAL across 29+ consecutive hold/force-through cycles, after one earlier recovery from `near=3` to `near=35` -- the signature of one structurally-stuck bot, not a raid-wide combat pile-up.
- **Root cause**: the Cohesion hold's own near/required scan counts every alive, in-world, same-instance managed bot with no combat exclusion at all, but `RegroupStragglers` -- the mechanism meant to close that gap -- skipped ANY member with `IsInCombat()` true, including a bot carrying a stale/leftover-aggro combat flag with nothing actually left to fight. That bot counts against `required` forever while being permanently unreachable by the one thing meant to bring it home -- a stall that cannot self-resolve, matching the log exactly.
- **Fix**: `RegroupStragglers` now only skips a member for combat when it has a real live target -- `member->IsInCombat() && member->GetVictim()` (`GetVictim()` reused from this file's own existing `EvaluateFlowReadiness` usage, not guessed). A bot actively fighting alongside the raid is still left alone exactly as before; a stale-flagged straggler with no victim is now reachable and gets the same `MovePoint` to the Main Tank's live position the function already issues -- the destination logic the user described was already there since v0.4.37, the missing piece was this one exclusion.
- **Diagnostics**: the automatic per-tick call site was completely silent before this -- fixed with a new `[RaidLeaderRegroup] state=auto tank=... moved=... skippedCombat=... skippedStay=... near=... required=...` log line every hold tick, plus optional `outSkippedCombat`/`outSkippedStay` out-params on `RegroupStragglers` itself (default nullptr, existing `.raidleader regroup` 3-arg call untouched).
- No new config -- a correctness fix to existing default-on behavior, same discipline as v0.4.38's hard-lock fix and v0.4.40's stuck-timeout fix.
- Still unresolved, not touched by this change: the separate "tank runs back after every pull" report -- all three known backward-movement mechanisms checked against the same log, all firing zero times; still needs a precise repro.
- Build-unconfirmed as of this write-up (all of v0.4.38/39/40/41 are still waiting on the same rebuild) -- balance-checked (brace/paren/quote counts clean across `.h`/`.cpp`/`cs_playerbot_raid_leader.cpp`), config-key drift-checked (100 keys, zero missing either direction, unchanged from v0.4.40), header pointer-type audit re-run (no new pointer types).

## v0.4.40 - Route-Order Targeting + Two Live-Diagnosed Stall Fixes (this session)

- Live-diagnosed directly from a shared Server.log and screenshots mid-run in Molten Core (still the pre-v0.4.38 build): "is there a feed of information coming into it, it needs to interline to our travel path and hold relativity... raidleader mobdetection is constantly scanning for mobs and selecting relative to travel path but with a allowed clear distance, so it should in theory clear atleast the fire lord guy before annihilator".
- **Route-order-aware pack targeting**: v0.4.38's pack scoring ranked purely by distance to one fixed lookahead point 60yd ahead on the route, which could reach past a genuinely earlier pack in favor of one merely close to that point. New `ProjectPointOntoRoute` projects a candidate onto the route's own polyline, returning both path progress (how far along) and lateral distance (how far off the line). `FindTraversalTargetPackAware` now prefers the earliest-along-path pack among those within `Traversal.RouteClearDistance` (default 30yd -- the user's own "allowed clear distance") of the path; falls back to the existing anchor-distance scoring when nothing qualifies, so this can never newly stall a tank. New config: `Traversal.RouteOrderAwareEnabled` (default on), `Traversal.RouteClearDistance` (default 30).
- **Stuck-timeout clock desync, root-caused from the log**: a single accepted pull (Lava Annihilator) was re-logged as "selected" every retry cycle for 45+ seconds with `PullStuckTimeoutMs` never firing. `traversalTargetLockedAtMs` is stamped from `traversalElapsedMs` before accept/reject is known, but `traversalElapsedMs` itself resets to 0 on every accepted pull in the same tick -- left unsynced, the stuck-timeout's `pendingMs` calculation clamps to 0 until the reset clock climbs back past whatever had already accumulated, silently defeating the timeout for potentially tens of seconds. Fixed by resetting `traversalTargetLockedAtMs` alongside `traversalElapsedMs` in the same accept branch. Pre-existing bug, not introduced by v0.4.38 -- this log just happened to surface it.
- **Front-guard escape valve**: the v0.4.35 front-guard hold never checked the v0.4.36 stall-force-through flag the way Cohesion and Safe cautious-approach both do, so a raid member front-guard flags as "ahead" (but follower-glide's own unrelated straggler logic never moves) could hold indefinitely. Wired into the same escape valve -- forces through after 15s like everything else. New `[RaidLeaderPull] state=front-guard-force-through` diagnostic.
- Build-unconfirmed as of this write-up -- balance-checked (brace/paren/quote counts clean across `.h`/`.cpp`/`cs_playerbot_raid_leader.cpp`), config-key drift-checked (100 keys, zero missing either direction), header pointer-type audit re-run (no new pointer types).

## v0.4.39 - Guild Progression Completion Hook (this session, worked unattended)

- Implements `WOWRAIDLEADERDESIGN.md` section 19's long-documented, never-built "expose completion to Guild Progression" hook -- the other half of `GuildProgressionMgr::RecordBossKill`, which was built months ago (Progression Spine work) specifically to wait for this. Closes a gap that has sat on this project's own pending list for many sessions.
- Read the real design docs first (section 19, plus `PROGRESSIONSPINEDESIGN.md` sections 5/10/12) rather than guessing the mechanism -- section 19 only says "expose completion," it doesn't mandate how. The actual technique was chosen to satisfy section 2's own requirement that Raid Leader "operate primarily on ordinary AzerothCore raid/group/player state so it can also be tested without Guild Progression."
- **Compile-time-optional dependency**: `__has_include` (standard C++17 -- confirmed safe against this toolchain since this file's own `LoadConfig()` already uses `std::clamp`, a C++17 STL function) checks whether `GuildProgressionMgr.h` is even resolvable before including it. When Guild Progression isn't installed, the whole block compiles to nothing and the hook silently no-ops. No new CMake coupling in either module -- relative quoted `#include` paths resolve against the including file's own directory.
- **Hook site**: `TickFlowRecovery`'s final-encounter branch (`state.flow.raidComplete = true`), reachable only when `state.flow.defeated` is true (a real kill, never a wipe-retry) and gated to fire at most once per raid sequence (a second encounter-select after `raidComplete` is blocked elsewhere with `reason=raid-flow-complete`).
- Looks up the leader's managed guild via the same `GetGuildByOwner(leader->GetGUID().GetCounter())` idiom already used throughout `GuildProgressionMgr.cpp`, then calls `RecordBossKill(guild->id, guild->bracket, mapId, bossEntry, profile->key, raidSessionId=0, progressionCredit=true)`. `raidSessionId` is honestly passed as 0 (grepped first -- Raid Leader tracks no session identifier of its own yet) rather than invented, matching this project's "report not-yet-tracked honestly" discipline.
- New config: `RaidLeader.GuildProgressionCompletionHookEnabled` (default on) for an instant rollback without a rebuild.
- New `[RaidLeaderFlow] state=guild-progression-notified/guild-progression-skip` diagnostics.
- Build-unconfirmed as of this write-up (no compiler available; the module system's own top-level CMake glue also isn't staged in this environment, the one piece this genuinely could not verify against real source) -- balance-checked (brace/paren/quote counts clean across `.h`/`.cpp`), config-key drift-checked (98 keys, zero missing either direction).

## v0.4.38 - Dynamic Pack-Aware Targeting + Boss Safety (this session)

- Direct user request: "We need to remove the hard locks when selecting targets in raid leader. It needs to caculate targets on the fly and generate a responsive response to the numbers. Im thinking distance, line of sight, moving targets and detecting multiple packs, example if we have 2 mobs at 20 yards only direct attack, if its 2 mobs at 20 yards and another 2 at 35 (just as example) it will pull the 2 mobs from 20 yard back. The problem i noticed was a tank selects a target and hard locks onto it" -- plus a same-turn follow-up: "Also boss logic can be added in, if boss found make sure no surrounding mobs before boss pull, if boss moving always safe pull etc, and anything else you can think of".
- **Hard-lock root cause, fixed**: `state.traversalTargetGuid` was set unconditionally right after `IssueMainTankPull` returned, regardless of `accepted`. Since the existing `if (lockedTarget) { ...; return false; }` short-circuit (v0.3.9) fires on any locked guid, a REJECTED pull was locking the target for up to the full `PullStuckTimeoutMs` (12s default) before anything could retry -- the literal mechanism behind "a tank selects a target and hard locks onto it." Fixed by moving the assignment inside the `accepted` branch only. Deliberately left the already-accepted, in-progress-pull path untouched -- see v0.3.12's own entry for why re-issuing an accepted pull on every retry made distance bounce and never settle.
- **Dynamic pack-aware targeting**: `FindTraversalTarget` always returned a single nearest-converging hostile with no concept of "packs." New `HostileUnitsInRangeCheck` + `Acore::UnitListSearcher` (verified against this project's own staged AzerothCore core source, not guessed) gathers every eligible hostile in `ScanRadius`; new `FindTraversalTargetPackAware` clusters them into packs by mutual proximity (`Traversal.PackClusterRadius`, default 12yd), scores each pack by its closest member's distance to the same route-aware anchor the existing route-lookahead bias already computes, and pulls from the nearest-scoring pack -- the direct implementation of the 20yd-vs-35yd example. `Traversal.PackAwareEnabled` (default on) toggles it; off restores the exact pre-v0.4.38 single-nearest scan, and the new path itself falls back to the legacy scan on an empty result so this can never newly stall a tank.
- LOS and "moving targets" were confirmed already handled downstream of selection (the existing v0.4.27 auto-pull policy gates approach on LOS/distance; Playerbots' own combat AI reacts to a moving engaged target) -- nothing duplicated there.
- **Boss safety gates**, answering the follow-up: two new `EvaluateFlowReadiness` checks, both the last check before a boss pull commits (later than and independent of the existing v0.4.21 BOSS-AREA SANITATION gate, which only blocks entering `BeginEncounter`). `BossSurroundingMobsGateEnabled` (default on) blocks the pull while any hostile is within `BossSurroundingMobsRadius` (20yd) of the boss, reusing the existing v0.4.33 `CountNearbyHostiles` scan. `BossMovingSafePullEnabled` (default on) requires real line of sight and distance under the existing `Traversal.AutoPull.SafeDistance` whenever the boss `isMoving()` at commit time -- a stationary boss is unaffected.
- New config: `Traversal.PackAwareEnabled` (default on), `Traversal.PackClusterRadius` (default 12), `BossSurroundingMobsGateEnabled` (default on), `BossSurroundingMobsRadius` (default 20), `BossSurroundingMobsMaxCount` (default 5), `BossMovingSafePullEnabled` (default on).
- `PackClusterRadius` and `BossSurroundingMobsRadius`/`MaxCount` are this session's own reasoned defaults, not user-specified values -- worth tuning from live results.
- Build-unconfirmed, brace/paren/quote-balance checked (both `.h` and `.cpp`), config-key drift-checked (`comm` diff between `LoadConfig()` and `.conf.dist` shows zero keys missing in either direction), header pointer-type audit re-run (no new pointer types introduced).

## v0.4.37 - Active Regroup + `.raidleader regroup` (this session)

- Live-test report immediately after v0.4.36 shipped: "smoother progress, stopped again however" plus a screenshot of the raid genuinely scattered around the room, then "bots all spread too, we need a regroup option i suppose".
- **Diagnosis**: v0.4.36's Cohesion force-through is working exactly as designed (fired 6 times in a row in the fresh log), but Cohesion itself was never actually resolving on its own -- `near=30-31` of `39` for many consecutive cycles, never reaching the required 34. The only steady-state regroup mechanism, `TickTraversalFollowerGlide`, sends followers toward a single point along the Main Tank's recorded trail, which stops growing once the tank stops advancing and skips anyone still in combat elsewhere entirely -- nothing then pulls them back in once they're clear. Force-through correctly kept the flow moving but kept committing while stragglers hadn't caught up, which is what "bots all spread too" describes.
- **`RegroupStragglers`**: a more assertive alternative -- direct `MotionMaster::MovePoint` straight at the Main Tank's current position (not a trail point) for every out-of-combat, non-tank managed member beyond `CohesionRadius`; respects a manual "stay" the same way follower-glide does.
- Wired automatically into every Cohesion hold tick (`Traversal.CohesionActiveRegroupEnabled`, default on) -- runs independently of and well before the existing force-recall (which walks the tank to the raid instead) -- and exposed directly as a new `.raidleader regroup` command for an immediate manual call-in.
- New config: `Traversal.CohesionActiveRegroupEnabled` (default on). New `[RaidLeaderRegroup] state=manual` diagnostic, new `traversalRegroupMovedTotal` counter on `.raidleader status`.
- Build-unconfirmed, brace/paren/quote-balance checked (a real unbalanced-paren typo in this version's own header comment was caught by the balance check before pushing), header pointer-type audit re-run (no new pointer types in the header).

## v0.4.36 - Stall Force-Through + Target Volatility Guard (this session)

- Live-test report with two screenshots after v0.4.35 shipped: "flame imp room main tank died, maybe the safety logic for a wandering mob is wait for pull, we got unlucky we lava surgers dashin around everywhere - recovered 1st boss down - aw we stopped not sure why can u pull logs", followed by "dont limit the flow with wait for pull though put a hard cap of 15 seconds or so in certain areas only" / "wonder if we can detect moving mob cords, than its all auto no manual correction needed" / "yea need tolerance though core hound move a little, but lava surgers for example charge around so if cord change by big amount wait for pull 10 seconds ? what you think".
- **Root cause (from real Server.log evidence)**: the v0.4.18/v0.4.25 Cohesion Leash and the v0.4.19 Safe-policy cautious-approach were fighting each other -- `distance=63.4/63.3/63.0/64.1...` barely moving across many minutes while cohesion cycled hold/force-recall/resume. Each Safe-approach forward nudge widened the tank-to-stragglers gap just enough to re-trip Cohesion's hold. The pre-existing v0.4.22 progress-stall watchdog never touched Cohesion or Safe-approach state (it only nudged `routeNodeIndex` for narration), so it could not break the deadlock.
- **Stall force-through**: the v0.4.22 watchdog's hardcoded 15000ms is now `Traversal.ProgressStalledThresholdMs` (`Traversal.StallForceThroughEnabled` toggles the mechanism). On trip, arms a one-shot flag (`traversalStallForceThrough`) unconditionally; the Cohesion hold branch and the Safe cautious-approach branch each check and consume it, falling through to the real pull-commit path instead of holding/nudging-and-retrying. Consumed after one use -- a last-resort escape valve, not a standing override. Does not touch LargePack/FrontGuard/Ready/Recovery gates.
- **Target volatility guard**: new pre-commit gate (`AutoPull.VolatilityGuardEnabled`, default on) using a sliding-window check on the pull target's own position -- compares against the PREVIOUS check, not a fixed origin, so slow patrol drift (a wandering Core Hound) never trips it, only a genuinely large jump between checks (a charging Lava Surger). Movement beyond `AutoPull.VolatilityToleranceDistance` (default 15yd, this module's own reasoned default) holds up to `AutoPull.VolatilityMaxHoldMs` (10000ms, the user's explicit "10 seconds"), then force-commits regardless. Applies to any `autoPullPolicy`, never to catalog boss pulls.
- New config: `Traversal.StallForceThroughEnabled` (default on), `Traversal.ProgressStalledThresholdMs` (default 15000), `AutoPull.VolatilityGuardEnabled` (default on), `AutoPull.VolatilityToleranceDistance` (default 15), `AutoPull.VolatilityMaxHoldMs` (default 10000).
- New `[RaidLeaderCohesion] state=force-through`, `[RaidLeaderPull] state=force-through/volatility-hold/volatility-force-through`, `[RaidLeaderRouteProgress] state=force-through-armed` diagnostics; new `traversalTargetVolatilityHoldCount` counter on `.raidleader status`.
- Build-unconfirmed, brace/paren/quote-balance checked, header pointer-type audit re-run (no new pointer types introduced).

## v0.4.35 - Front Guard + Trail Discontinuity Fix (this session)

- User idea, live-tested in the same MC session as v0.4.34's build fix: "detection safe logic - main tank to be in front of raid with the mob so group should be behind main tank - loop the logic to the last cord rather than a further one away so the positioning wont get mixed up."
- **Front guard**: new pre-pull gate. `FindRaidMemberAheadOfMainTank` checks whether any managed raid member is genuinely closer to the pull target than the Main Tank (by more than `AutoPull.FrontGuardTolerance`, default 5yd); if so, holds the pull (same arm-a-retry pattern as the large-pack gate) instead of letting the raid take the mob's opening hit ahead of the tank. Does not force-move anyone -- lets the already-running follower-glide system naturally correct positioning, then re-checks.
- **Trail discontinuity fix**: `GetTrailPointAtLag` (used by follower-glide to find its target point behind the tank) is confirmed from source to walk straight through a Main Tank handoff without noticing -- `traversalTrail` is never cleared when the active tank changes, so the trail can contain one oversized single-step jump from the new tank's position back to the OLD, dead tank's last recorded spot. Previously this could satisfy the lag distance in one step and hand back a stale point from a dead bot's path. Fixed: the backward walk now stops at the last continuous point (step <= 3x `TrailSpacing` or 15yd, whichever is larger) instead of continuing into what's likely a different tank's trail segment.
- New config: `AutoPull.FrontGuardEnabled` (default on), `AutoPull.FrontGuardTolerance` (default 5).
- New `[RaidLeaderPull] state=front-guard-hold` diagnostic, new `traversalFrontGuardHoldCount` counter on `.raidleader status`.
- Build-unconfirmed, brace/paren-balance checked, every header pointer type re-audited against its forward declarations (after v0.4.34's real `Unit` miss), no drift from the parallel track.

## Config docs - `mod_playerbot_raid_leader.conf.dist` synced through v0.4.34 (this session, deferred item from v0.4.32)

- Was stale since v0.4.28ish -- missing every config key added v0.4.29 through v0.4.34: the aggro-redirect block (Enabled/IntervalMs/MaxDistance/EmergencyHealthPct), target re-evaluation block (Enabled/IntervalMs/DistanceMargin/GraceMs), cohesion force-recall (Enabled/Ms), and the large-pack readiness gate (Size/ReadinessGate/MinHealthPct/ManaPct).
- All defaults verified directly against `RaidLeaderEngine.cpp`'s own `LoadConfig()` (grepped every `sConfigMgr->GetOption` call and cross-checked against the `.dist`), not guessed -- `comm` diff between the two key sets now shows zero keys missing in either direction.
- Every added block carries the same version/reason commentary style as the code that introduced it, not just a bare key/value line.
- Reminder for the user: this `.dist` is documentation/a template, not the live `.conf` -- copying new lines into the actual running config (if one already exists) is still a manual step; the code's own defaults apply regardless either way.

## v0.4.34 - Priority Aggro Redirect + Emergency Peel + Observability (this session)

- User direction after v0.4.33 shipped: "yea lets do it bro, any other ideas put them in also" -- approving both follow-up ideas proposed alongside the pack-size-awareness work (multi-target peel/priority redirect; a learned/adaptive threshold) and inviting further ones.
- **Priority-tiered redirect**: `TickAggroRedirect` previously acted on whichever off-target it found first (Main Tank checked first, then raid members in group order). Replaced with a whole-raid scan that scores every candidate: tier 0 = hitting the Main Tank himself, tier 1 = hitting a healer (`PlayerbotAI::IsHeal`, confirmed real/public/static in `PlayerbotAI.h` before use), tier 2 = hitting anyone else, tied-broken by that victim's lowest health%. The single best-scored candidate across the whole raid is redirected.
- **Emergency peel**: the existing `AggroRedirectIntervalMs` throttle (3s default) still applies normally, but if any candidate's victim is at or below the new `AggroRedirectEmergencyHealthPct` (default 25%) the throttle is bypassed for that tick so a healer or near-dead member isn't left waiting out the rest of a normal cadence. The scan itself now always runs, even while throttled, specifically so an emergency can be detected in time.
- **Observability, not auto-tuning**: three new session-lifetime counters -- `traversalAggroRedirectCount`, `traversalLargePackHoldCount`, `traversalLargestPackSeen` -- surfaced via `.raidleader status`. Deliberately read-only telemetry rather than self-adjusting any threshold (e.g. the v0.4.33 large-pack size); with no compiler available this session to validate self-tuning logic, that would be undebuggable from logs alone. The "learned/adaptive threshold" idea the user approved is intentionally left as data collection here, for a deliberate, reviewable change later rather than silent drift.
- New config: `RaidLeader.AutonomousFlow.Traversal.AggroRedirectEmergencyHealthPct` (default 25).
- New log fields on `[RaidLeaderAggro]`: `tier=`, `victimHealthPct=`, `emergency=`.
- Build-unconfirmed (no compiler available where this was written), brace/paren-balance checked only, no drift from the parallel track (confirmed via fresh `device_list_dir` immediately before push).
- **Same-batch follow-up, real build error caught on the user's first actual compile attempt**: `RaidLeaderEngine.h` forward-declared `Creature` and `Player` but never `Unit`, even though `CountNearbyHostiles(Player*, Unit*, ...)` (added in v0.4.33) takes a `Unit*` parameter -- `fatal error: unknown type name 'Unit'` in both `cs_playerbot_raid_leader.cpp.o` and `RaidLeaderEngine.cpp.o`. This bug predates v0.4.34 (it shipped with v0.4.33) but was only caught now because this was the first time this version range was actually run through a compiler rather than balance-checked by hand. Fixed with a one-line `class Unit;` forward declaration alongside the existing `Creature`/`Player` ones. Re-checked the whole header for any other pointer type used without a matching forward declaration -- confirmed `Creature`, `Player`, `RaidLeaderState`, `Unit` are the only pointer types referenced, all now declared.

## v0.4.33 - Pack-Size-Aware Auto-Pull Safety (this session)

- User direction after the Flame Imp manual-route detour: "i just marked where to take care, i thought you had a route built and i was going to mark the imps for some feature of safety on a auto run, but if we forget the imps and build our auto safety tests around the imps, itll be good footing we wont have many further issues, so from this carrying on working on raid leader in ways you see best for the automation mission goal." Confirms the v0.4.32 MCCARE recording was a reference/comparison marker, not route-replacement data (left un-spliced, as planned) -- and asks for general automation improvement, generalized from the imp-room lesson rather than more room-specific hardcoding.
- **Real headcount instead of a boolean**: `autoPullCrowded` previously only answered "is there at least one other hostile near the pull target" -- a two-mob pull and a genuinely linked six-mob pack (the Flame Imp room's whole design -- see v0.4.29's own comment on why no client-side pull heuristic can prevent its chain-aggro) were treated identically. New `CountNearbyHostiles` gets a real count, built from the same proven `NearestHostileUnitToAnchorCheck` + `Acore::UnitLastSearcher` + `Cell::VisitObjects` idiom already used throughout this file (repeated find-and-exclude, capped) rather than a new counting visitor class this session has no compiler to verify.
- **Large-pack readiness gate**: a pull flagged as a large pack (`nearbyCount >= AutoPull.LargePackSize`, default 3) now requires the raid to be closer to full health/mana (`AutoPull.LargePackMinHealthPct`/`ManaPct`, default 90/60) than the general between-pack `RecoveryMinHealthPct`/`ManaPct` floor (80/50) before committing to the pull. `ComputeTraversalRecovery` is now parameterized (was hardcoded to the general floor) so both gates share one implementation.
- Only holds the single pull decision -- same "arm a retry, return false" pattern as the existing Safe cautious-approach branch -- never pauses the whole flow, and never applies to catalog boss pulls (the gate sits after the boss-acquired branch already returned).
- New config: `RaidLeader.AutonomousFlow.Traversal.AutoPull.LargePackSize` (default 3), `LargePackReadinessGate` (default on), `LargePackMinHealthPct` (default 90), `LargePackMinManaPct` (default 60).
- New `[RaidLeaderPull] state=large-pack-hold` diagnostic and one-shot leader notification.
- Deliberately general -- protects against any dense pack anywhere, not a Flame-Imp-specific rule.
- Build-unconfirmed (no compiler available where this was written), brace/paren-balance checked only, no drift from the parallel track (confirmed via fresh `device_list_dir` immediately before push).

## v0.4.32 - Target Re-Evaluation, Retreat-vs-Chase Fix, Real Aggro-Redirect Gate, Flame Imp Hardcoded Safety Removed (this session)

- Live-test findings: "allow main tank to select new target relative to distance, its locking out on one target all time"; "still not much logic in tank either, always wants to pull back it seems"; a log-confirmed example (Lava Surger selected with other mobs nearby, "went weird with pathing"); "famous flame imp room the one time it does not want to pull back was in there ha ha"; user request "ill record the gps of flame imp... remove all previous safety check for flame imp."
- **Correction first**: while investigating the above, direct source inspection found the v0.4.31 entry below was wrong -- it claimed an aggro-redirect distance gate had been shipped, but the gate was never actually present in `TickAggroRedirect`. That entry is superseded by this one, which ships the real fix. The "main tank just wondered off" regression stayed live between v0.4.29 and this version despite being reported fixed.
- **Aggro-redirect distance gate (for real)**: `TickAggroRedirect` candidates are now gated to within `RaidLeader.AutonomousFlow.Traversal.AggroRedirectMaxDistance` (default 40yd, `Unit::IsWithinDistInMap`) of the Main Tank, so incidental aggro far off-route no longer sends the tank walking cross-map.
- **Target re-evaluation**: the v0.3.9 target lock previously never reconsidered its choice until the full `PullStuckTimeoutMs` (12s default) elapsed, even pre-combat with nothing yet obstructing a switch. Now, while locked and still out of combat, it periodically (`TargetReevaluateIntervalMs`, default 2500ms, after a `TargetReevaluateGraceMs` grace period, default 2000ms) re-scans for the nearest hostile and switches the lock only if a different target is at least `TargetReevaluateDistanceMargin` yards closer (default 8yd). Deliberately slow-cadence and margin-gated so it can't reintroduce the v0.3.12 pull-retry bouncing bug -- this only ever changes WHICH target is locked, never re-issues a pull on the same one. Abandoned targets go on the existing stuck-cooldown so they aren't immediately re-picked.
- **Retreat-vs-chase fix (Safe policy)**: traced "always wants to pull back" to `AutoPullPolicy::Safe`'s own post-accept retreat (`traversalAutoPullSafeRetreatDistance`), which fires from `IssueMainTankPull`'s accepted branch -- i.e. after Playerbots was already told to pull/chase -- so retreating at that moment fights that movement directly, the same bug class v0.4.29 fixed for PullBack but never applied to Safe. Safe is reached for four reasons (Risk node, no LOS, over SafeDistance, or genuinely crowded) and used to retreat for all four regardless. Now it only retreats when the pull was ALSO flagged crowded (a real second hostile detected near the target), and the default distance drops **18.0f -> 0.0f** to match the PullBack precedent.
- **Flame Imp hardcoded safety removed**: the two Risk-tagged route nodes (59, 62) that forced the controlled-approach/Safe-policy override for that room are retyped to plain Trash in `RaidLeaderRouteCatalog.cpp`, per the user's request -- they're re-recording that leg themselves via the `.raidleader route` recorder with manual marks. General auto-detection (crowding, LOS/distance, target re-evaluation, aggro redirect) still applies there like any other pack.
- New config: `RaidLeader.AutonomousFlow.Traversal.AggroRedirectMaxDistance` (default 40.0), `TargetReevaluateEnabled` (default on), `TargetReevaluateIntervalMs` (default 2500), `TargetReevaluateDistanceMargin` (default 8.0), `TargetReevaluateGraceMs` (default 2000).
- New `[RaidLeaderTraverse] state=retarget-closer` and `[RaidLeaderPull] ... crowded=...` diagnostics.
- **Same-batch follow-up, before any build/test** (user report while this version was being written: "wandering boss lucifron its on patrol"): confirmed the Molten Core route's "Boss 1 (walked order -- name TBD, confirm in-game)" catalog entry is Lucifron, and that he patrols rather than standing still. The target re-evaluation above added this same session would otherwise be exactly wrong for a patrolling boss -- switching off a locked Lucifron onto a closer trash mob just because he wandered further away. Added a guard: target re-evaluation now checks `FindRaidLeaderProfile(lockedTarget->GetName())` (the same lookup the boss-acquired branch uses) and skips entirely whenever the locked target is a recognized catalog boss. A locked boss can still be abandoned by the pre-existing `PullStuckTimeoutMs` if it truly can't be reached, but never by the new distance re-evaluation.
- Build-unconfirmed (no compiler available where this was written), brace/paren-balance checked only.

## v0.4.31 - Aggro Redirect Distance Gate (WRITE-UP ERROR -- superseded by v0.4.32 above, fix was never actually applied)

- Live-test regression on v0.4.29, same session: "raid leader broke main tank just wondered off."
- Root cause confirmed: v0.4.29's `TickAggroRedirect` had no distance check -- a managed raid member picking up incidental aggro ANYWHERE on the map/instance (a straggling follower, a stray patrol far off-route) was treated as urgently as aggro right next to the Main Tank, and `"attack my target"` sent the tank walking the full distance to it.
- Fix: redirect candidates now gated to within `RaidLeader.AutonomousFlow.Traversal.AggroRedirectMaxDistance` (default 40yd, `Unit::IsWithinDistInMap`, same API this file already uses for the v0.4.18 cohesion check) of the Main Tank's own current position.
- The redirect mechanism itself (v0.4.29's fix for "gains aggro but still wants its old target" / "group pulled aggro, MT doesn't recognize it") is unchanged and still fires for genuinely nearby aggro.
- Build-unconfirmed, brace/paren-balance checked only -- retest the exact scenario that produced the wander-off.

## v0.4.30 - Spectate Proxy Death Detach (this session)

- Live-test finding, same session as v0.4.29 below: "still the bug in raid leader. if a bot dies while spectating you cannot move character until relog."
- Confirmed from source: `OnPlayerLogout` (v0.3.6) was the only existing "something happened to the spectate-proxy target" hook, justified by `Player::SetViewpoint`'s own "must immediately set seer back otherwise may crash" comment. Death was never covered, even though the leader's camera/control stays tied to the proxy's Player object (not destroyed on death, just dead/ghost) exactly the same way it does right before a logout.
- New `RaidLeaderEngine::OnPlayerDied`, wired to the real, existing `PLAYERHOOK_ON_PLAYER_JUST_DIED` / `OnPlayerJustDied(Player*)` hook (confirmed against this server's own `PlayerScript.h`) -- same shape as `OnPlayerLogout`: detaches the leader's viewpoint immediately if the player who just died is currently their spectate-proxy target, and tells them. `.raidleader spectatebot <name>` again once the proxy revives to keep watching.
- Best-supported diagnosis from source, not a confirmed root cause -- build-unconfirmed, watch `[RaidLeaderSpectateProxy] proxy=... state=died` in the log and confirm movement stays free on the next live run where a spectated bot dies.

## v0.4.29 - Aggro Redirect / PullBack Retreat Tuning (this session)

- Live MC findings, same run as v0.4.28 above: "main tank gains aggro but still wants the mob it has selected"; "the group pulled aggro and main tank cannot recognise"; "still always a leeroy on the flame imps"; "lots of pulling and running back with no need to".
- Confirmed via grep that this module had no add/aggro-awareness mechanism at all (Taunt/Redirect/Peel/OffTank: zero matches) before this version -- once combat started, Raid Leader fully handed off to Playerbots and never looked at combat again until it went quiet.
- New `TickAggroRedirect`: every real tick while in combat, scans the whole managed raid (Main Tank included) via the real `Unit::getAttackers()` accessor (confirmed against this server's own `Unit.h`) for a hostile creature actually attacking someone that the Main Tank isn't currently fighting, and redirects the tank onto it via the same public `DoSpecificAction("attack my target", ...)` call already used for the v0.4.14 pull-timeout fallback. Throttled by `AggroRedirectIntervalMs` (default 3000ms). Scoped to autonomous trash traversal only, same as everything else in this family -- never during a catalog boss encounter.
- `traversalAutoPullBackRetreatDistance` default changed **10.0f -> 0.0f**. PullBack policy is chosen exactly when no risk signal fired (not Risk-flagged, has LOS, not crowded, under SafeDistance) -- retreating after it never actually isolated the tank from a detected danger. Safe policy's own retreat (real Risk/crowd/no-LOS/long-pull signal) is unchanged. Still fully configurable via `RaidLeader.AutonomousFlow.Traversal.AutoPull.PullBackRetreatDistance`.
- New config: `RaidLeader.AutonomousFlow.Traversal.AggroRedirectEnabled` (default on), `RaidLeader.AutonomousFlow.Traversal.AggroRedirectIntervalMs` (default 3000).
- Does **not** stop a genuinely linked-pack room (a real "leeroy" room like the Flame Imp room, where pulling any one imp aggros several) from chain-aggroing in the first place -- that's the room's own design, not something a client-side pull heuristic can prevent. Aggro redirect is what helps once it happens, by keeping the Main Tank actually fighting back instead of still trying to reach its original single pull target.
- New `[RaidLeaderAggro] state=redirect` diagnostics.
- Build-unconfirmed (no compiler available where this was written), brace/paren-balance checked only.

## v0.4.28 - Hard Combat Interlock / No Leeroy Chain Pulls

- Live MC finding: incidental/group aggro could begin after traversal's top-of-tick combat check, while the same tick continued into adaptive pull selection.
- Added combat interlocks after target acquisition and immediately before `IssueMainTankPull`.
- If the managed raid, MT, or selected target is already in combat, Raid Leader discards the pending target and yields to Playerbots.
- After combat quiet + recovery, traversal performs a fresh scan rather than resuming a stale pull.
- New `[RaidLeaderPull] state=interrupted` diagnostics. Adaptive Direct/PullBack/Safe remains intact.
- Build-unconfirmed; requires B -> S live test.

## v0.4.27a - Compile hotfix

- Fixed `RetreatMainTankAlongTrail` calling AzerothCore `MotionMaster::MovePoint` with a legacy boolean fifth argument. Current AzerothCore expects `ForcedMovement` there; the call now uses the default overload arguments while retaining path generation.

## v0.4.27 - Adaptive Auto Pull (Direct / PullBack / Safe)
- Replaced the one-size-fits-all trash-pull opening with an automatic policy decision.
- `Direct`: close, clear-LOS, uncrowded trash is pulled without a forced Raid Leader retreat.
- `PullBack`: ordinary medium-distance pulls use Playerbots' normal pull, then the MT retreats toward its own recorded traversal trail rather than toward the human leader.
- `Safe`: selected for Risk nodes, blocked LOS, a nearby second hostile, or long-range targets. Before committing to a long/blocked pull, Raid Leader advances only a short navmesh-aware step along the authored route and re-evaluates. Once accepted, Safe uses a larger trail retreat.
- Live inputs used by AUTO: MT-target distance, `IsWithinLOSInMap`, nearby-hostile presence around the target, and current route-node Risk metadata.
- Added `[RaidLeaderPull] policy=...` logs exposing policy, distance, LOS, crowding, Risk, nearby hostile, approach step, and retreat result.
- Added config group: `AutoPull.Enabled`, `DirectMaxDistance`, `NearbyHostileRadius`, `SafeDistance`, `PullBackRetreatDistance`, `SafeRetreatDistance`, `SafeAdvanceStepDistance`.
- Existing v0.4.19 Risk controlled-approach remains intact and continues to take precedence on long Risk-node pulls.
- Build-unconfirmed; requires B -> S live test.

## v0.4.26 - Casualty Reintegration + Survivor-Ready Boss Gates
- Live MC finding: the raid reached 33/39 living bots while dead grouped Playerbots remained ghosts at the graveyard.
- Added asynchronous casualty tracking during autonomous flow. Dead bots receive one `release`, then a bounded grace period (default 30s).
- After the grace period, and only while the managed raid is out of combat, Raid Leader force-resurrects the casualty and returns it to a safe recorded traversal-trail point behind the active Main Tank. This is deliberately not a battle resurrection.
- Casualty recovery never pauses the surviving raid. Natural revival before the timeout is detected and reintegrated without intervention.
- Boss READY is now survivor-aware: `RequireAllManagedBotsReady` requires every living managed bot to satisfy ready guards, not dead graveyard casualties. This removes the 33/39 deadlock while rescue is pending.
- Added `CasualtyReintegrationEnabled`, `CasualtyReintegrationTimeoutMs`, and `CasualtyReintegrationTrailLagDistance` config options.
- Build-unconfirmed; requires B -> S live test.

## v0.4.25 - Main Tank Cohesion Force-Recall (this session)
- User-requested: "main tank group detection? if main tank is away from main group, force a pull
  back from the main tank" -- the existing v0.4.18 Cyclops Cohesion Leash already paused the MT's
  own strategic movement while the raid was split, but only ever idled and waited; if follower-glide
  itself was what got stuck (blocked path, a follower still finishing combat elsewhere), the hold
  could wait indefinitely with no recovery.
- New: while a cohesion hold is active, `RaidLeaderState.traversalCohesionHoldMs` now accumulates
  real elapsed time. Once it reaches `CohesionForceRecallMs` (default 15000ms, config-gated by
  `CohesionForceRecallEnabled`, default true), the Main Tank is walked (`MotionMaster::MovePoint`,
  not a teleport) to the centroid of the raid's other living, managed, same-map/instance members
  instead of continuing to idle in place.
- The plain `MoveIdle()` hold is deliberately skipped for the tick(s) a force-recall `MovePoint` is
  in flight (`traversalCohesionForceRecalling`), so the just-issued movement isn't cancelled the very
  next tick. Recall clears itself once the tank stops moving (arrived, or path failed), falling back
  to a plain idle-hold; both hold-duration and recall-in-flight state reset whenever cohesion
  actually resolves.
- Two new config options, both defaulted (not yet added to the .conf.dist sample, consistent with
  the existing Cohesion* options which are also default-only):
  `RaidLeader.AutonomousFlow.Traversal.CohesionForceRecallEnabled` (bool, default true) and
  `RaidLeader.AutonomousFlow.Traversal.CohesionForceRecallMs` (uint32, default 15000, floored 3000).
- Data/logic-only change inside `TickAutonomousTraversal`'s existing cohesion block; route data and
  every other flow untouched.
- Build-unconfirmed (no compiler available here), brace/paren-balance checked only. Not yet
  re-tested live.

## v0.4.24 - Imp Corridor Risk Extended Earlier (this session)
- Live finding: raid wiped on the imp pull, "no recover" -- the existing Risk node (62, Flame Imp
  room entrance) let the Main Tank commit down the whole ~20yd corridor before controlled-approach
  ever throttled it.
- MC route node 59 ("Imp corridor entrance") retyped Trash -> Risk, reusing v0.4.19's
  controlled-approach mechanic exactly as-is (RaidLeaderEngine.cpp keys purely off
  `nodes[routeNodeIndex].type == Risk`, so no new engine logic needed).
- Data-only change: RaidLeaderRouteCatalog.cpp node 59's type/label, real recorded coordinates
  unchanged. RaidLeaderEngine.cpp/cs_playerbot_raid_leader.cpp untouched except the version text.
- Separately investigated per the same report ("not sure if playerbots can death run or not?"):
  confirmed from mod-playerbots source that a dead bot only follows a target that is ALSO
  dead/ghost (`FollowAction::CanDeadFollow`), and the real release-spirit/reclaim-corpse path
  (`CMSG_REPOP_REQUEST`/`CMSG_RECLAIM_CORPSE`) only fires by mirroring the human master's OWN
  client actions -- neither applies to a spectating leader who isn't the one dying. The only actual
  self-revive path for a raid-grouped bot is `RandomPlayerbotMgr::ProcessBot`'s own randomized
  revive-timer, and Guild Progression's idle-roster sweep explicitly skips any bot that's currently
  grouped (so it doesn't fight Raid Leader) -- meaning a bot that dies while raid-grouped has NO
  revive path running for it at all until it's ungrouped again. A full raid wipe is still,
  correctly, out of scope for this fix (this module's own v0.4.5 already documented pack-to-pack
  recovery pacing as explicitly NOT a full wipe-recovery system) -- noted as a real gap, not
  addressed here.
- Build-unconfirmed, scope-depth-checked only (naive brace/paren counter flags a pre-existing
  comment-only imbalance unrelated to this edit). Not yet re-tested live.

## v0.4.23 - Main Tank Continuity + Deferred Recovery
- Replaced exact-corpse Main Tank death wait with immediate living-tank handoff.
- MT casualty uses existing one-shot Playerbots release path while survivors continue.
- MT death no longer directly applies raid-wide hold.
- Preserves no-main-tank blocking only when no viable replacement exists.

# Changelog

## v0.4.10 (traversal) — pauses now hold the raid together in place instead of releasing it to native follow

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/string/comment-aware
scope-depth check only. Not yet re-tested live (written up before v0.4.9 above had even been picked
up by a rebuild).**

Live-test finding on the v0.3.9+v0.4.8 rebuild, same retest that produced the v0.4.9 bug above. After
v0.4.9 was written up, the user's own diagnosis cut straight to the real, general root cause:

> "i think the issue is the playerbot running back to player that just splits group up, if we fix
> this, we wont need to fix that"

("that" being the separately-requested "detect a scattered raid and regroup it" feature from the same
test session.)

**Root cause, confirmed from source.** `ResetTraversalState` is the one chokepoint `TransitionFlow`
calls on *every* transition into `Paused`/`Watching`/`Recovery` -- covering stop (`.raidleader off` /
disconnect), any pause, wipe/recovery, and raid-complete alike, not just the specific v0.4.9
encounter-index bug. It unconditionally restored mod-playerbots' own native follow-the-master strategy
for the Main Tank and every follower, regardless of pause reason or how far away a spectating leader
physically was. Native follow isn't route- or trail-aware the way this module's own follower-glide is,
so releasing dozens of bots to it at once from deep inside an instance sent each one on its own
uncoordinated, individually-timed straight-line walk back toward the leader -- through walls, through
hazards (lava included), arriving at wildly different times. That *is* "splits the group up" -- and it
happens on any pause at all, which is why it kept recurring across multiple different-looking bug
reports this session ("in lava again," "run towards player through wall," both before and
independently of the v0.4.9 encounter-mismatch bug).

**Fix, at the actual root, not the symptom.** `ResetTraversalState(Player*, RaidLeaderState&, bool
holdInPlace = false)` now branches:

- `holdInPlace == true`: native follow is never restored. Instead the whole raid (Main Tank included)
  is held in place with the same real Playerbots `+stay` strategy `MainTankDownStay` (v0.4.8) already
  proved works for exactly this purpose (`SetRaidStayForMainTankDown(..., true)`), applied only if not
  already applied.
- `holdInPlace == false` (the default): exact old behavior -- `RestoreAllFollowerGlideFollow`,
  `SetMainTankFollowSuppressed(..., false)`, and the `+stay` hold lifted if it was on. A leader who is
  physically present has no need to be walked to, so this path is unchanged.

`TransitionFlow`'s own call site computes the flag: `holdInPlace = leader && state.spectating &&
(!reason || reason != "session-disabled")` -- true whenever the leader is spectating and this isn't a
genuine session-disable (`.raidleader off` / disconnect is the one reason that still means "really give
full control back," even while spectating). `Go()`'s own separate call to `ResetTraversalState` is
unchanged (2-arg, `holdInPlace` defaults `false`) -- `Go()` immediately starts fresh traversal
movement, so there is no window in which native follow could drag anyone anywhere.

Root-causing this the way the user suggested makes the separately-requested "detect a scattered raid
and regroup it" feature (noted as a new open item under v0.4.9 below) unnecessary: the raid never
scatters to begin with, because it's never released to uncoordinated native follow in the first place.
That open item is resolved by this fix rather than built separately.

Non-spectating play (leader physically present, leading from the front) is completely unchanged --
follow still restores for real exactly as before, since `holdInPlace` can only be true while
`state.spectating` is set.

`.raidleader version` -> v0.4.10.

## v0.4.9 (autonomous flow) — Go() no longer forgets bosses this instance already killed

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/string/comment-aware
scope-depth check only. Not yet re-tested live (the user stopped the test session before a rebuild
could pick this up).**

Live-test finding on the v0.3.9+v0.4.8 rebuild -- the first successful build after this session's
`GuildProgressionMgr.cpp` compile-error fix. Report: "bugged expected lucifron but we at magmadar."
`Server.log` confirmed it directly:

```
[RaidLeaderTraverse] state=boss-acquired target=Magmadar entry=11982 profile=mc-magmadar tank=Huvinso
[RaidLeader] transition old=watching new=encounter-active reason=encounter-detected ... encounter=Magmadar
[RaidLeaderFlow] old=watching new=paused reason=unexpected-encounter detail=expected=Lucifron ...
    encounterIndex=0 expectedIndex=0
[RaidLeaderTraverse] state=follow-restored tank=Huvinso
```

**Root cause.** Lucifron had already been killed earlier THIS SAME instance/lockout (this project's
own first confirmed automated boss kill, from an earlier retest this session) -- but `Go()`
unconditionally resets `expectedEncounterIndex` back to `0` every time `.raidleader go` runs, with no
memory of which of this raid's encounters were already cleared. So the flow was still waiting on a
boss that was already dead, and paused in genuine (if misplaced) surprise the moment the raid's
actual next real fight -- Magmadar -- started for real. Every pause reason restores follow
(unchanged since v0.4.4/v0.4.8, by design, for every OTHER pause reason), which here meant the whole
raid immediately walked in a straight line back toward the leader's own position -- and the leader
was spectating far away, deep in the instance from the raid. That explains two more reports from the
same test: "now we run towards player through wall" and "in lava again, not sure coz trash was
cleared already" -- mod-playerbots' own follow-the-master strategy isn't route-aware or trail-aware
the way this module's own follower-glide is, so a raid-wide restore-and-walk-to-the-human this deep
into Molten Core can cut straight through geometry and hazards on the way back.

**Fix, at the actual source, not the symptom.** A new per-instance `defeatedEncounterKeys` set lives
on `RaidLeaderState` (survives `Go()`'s own full `state.flow` reset, unlike anything stored on
`RaidLeaderFlowRuntime`), gated by `defeatedEncountersInstanceId` so a genuinely fresh lockout (a
different instance id) never trusts a stale kill list from an earlier one. It's populated the moment
`EnterFlowRecovery` records a real kill (`defeated=true`). Two consumers:

- `Go()` now skips `expectedEncounterIndex` forward past any encounter already in that set for the
  CURRENT instance, instead of blindly assuming index 0 -- so re-issuing `.raidleader go` mid-lockout
  after some bosses are already down starts from the right place.
- `BeginAutonomousFlow`'s own `unexpected-encounter` check got the same logic as a defense-in-depth
  fallback, in case a mismatch ever surfaces without a fresh `Go()` in between -- it only fast-forwards
  past a run of CONFIRMED kills, never anything else, so a genuinely wrong or out-of-order encounter
  still pauses exactly as it did before this fix.

Not a route or pathing fix -- `TickTraversalFollowerGlide` and the Main Tank's own route nudging are
untouched; this only stops the flow from mis-diagnosing "we're at the next real boss because the
previous one is already dead" as something to pause and unwind for.

## v0.4.8 (traversal) — a dead Main Tank now pauses movement and waits for it specifically, instead of a silent handoff

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/string/comment-aware
scope-depth check only. Not yet re-tested live.**

Same session as v0.4.7 above, from the same retest that also produced the raid's first confirmed
automated boss kill (Lucifron, via `.raidleader spectatebot`). Live-test reports: "wipe again looks
like MT ran off lookin at mini map," then "they left the main tank dead" -- confirmed still true a
full boss pull later ("main tank still dead so ill conclude test"). A separate `Server.log` pull
showed the same tank stuck oscillating in a small box near a Rally-type route node for 8+ ticks
straight, ~80 yards short of it, before eventually dying there.

**Root cause.** The existing "no live Main Tank" handling only ever reacts when `FindMainTankBot`
finds NOBODY flagged Main Tank at all. If a different bot gets flagged the instant the original
dies (mod-playerbots' own tank-role handling, or a backup), traversal picks the replacement up
seamlessly and keeps going -- with the bot the run was actually built around left dead behind it and
never revived.

**Fixed, per the user's own stated design** (main tank dies -> pause movement -> optionally hold the
raid with "stay" -> wait for that specific bot's own natural revival -> a grace delay -> resume):
the bot traversal is actively using each tick is now tracked by GUID (`traversalActiveMainTankGuid`),
checked for death BEFORE `FindMainTankBot`'s own fresh-every-tick resolution can silently swap in a
replacement. The moment it dies: movement pauses (the tick is skipped, same effect as the existing
no-Main-Tank case), a real Playerbots `+stay` strategy is applied to the rest of the raid
(`RaidLeader.AutonomousFlow.Traversal.MainTankDownStay`, default on -- the same standing strategy a
player's own raid-chat "stay" command already toggles, not a new mechanism), and no revival is
forced or scripted -- left entirely to mod-playerbots' own natural corpse-run/self-res/ally-res
behavior, the same "self-heals on its own" philosophy already used elsewhere in this project for
dead-pending-revive bots. Once that SAME bot is confirmed alive again, a grace delay
(`RaidLeader.AutonomousFlow.Traversal.MainTankDownResumeDelayMs`, default 5000ms) runs before
traversal actually resumes and the `+stay` hold is lifted. A bounded fallback
(`RaidLeader.AutonomousFlow.Traversal.MainTankDownTimeoutMs`, default 300000ms/5min) gives up
waiting for that exact bot and falls back to whichever Main Tank is available if it takes too long,
rather than blocking forever. New `RaidLeader.AutonomousFlow.Traversal.MainTankDownGate` (default on)
turns the whole mechanism off, reverting to pre-v0.4.8 behavior.

**Separately investigated, not changed:** a live-test report that "when they want to return to
player the pathing is warping and teleportin with no real route" -- checked
`TickTraversalFollowerGlide` (the only "move back toward the raid" logic this module owns) and
confirmed it already uses real `MotionMaster::MovePoint` navmesh pathing, not a teleport, so this
almost certainly isn't this module's code. Needs a bot name and rough timestamp on the next
occurrence to dig further; likely mod-playerbots' own core AI, out of scope to modify under the
standing rule.

Files touched: `RaidLeaderEngine.h`/`.cpp` (new state/config fields, the down-tank detection block in
`TickAutonomousTraversal`, `SetRaidStayForMainTankDown`, `ResetTraversalState` signature change to
accept `leader` so it can lift an orphaned `+stay` hold), `cs_playerbot_raid_leader.cpp`
(`.raidleader version` bump). New config keys, all under `RaidLeader.AutonomousFlow.Traversal.`:
`MainTankDownGate`, `MainTankDownStay`, `MainTankDownResumeDelayMs`, `MainTankDownTimeoutMs`.

## v0.4.7 (traversal) — a Main Tank identity change mid-run no longer leaves the new tank unsuppressed

**Live-tested and confirmed working this session:** a fresh `Server.log` pull during a genuine
Dorcal->Satillan handoff window showed `followSuppressed=true` consistently for the current tank
throughout, with no stuck/pause/re-handoff events.

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/string/comment-aware
scope-depth check only. Not yet re-tested live.**

Same session as v0.4.6 above, found on the very next retest immediately after it shipped: "main tank
has gone running off in distance" right after `state=pack-clear` in the log. This is exactly what
v0.4.6's new `[RaidLeaderTrail]` debug logging was added to catch, and it did: `followSuppressed=true`
for every trail point while Dorcal was the Main Tank, then `followSuppressed=false` for every single
point once Satillan took over as tank (Dorcal presumably died and the `MEMBER_FLAG_MAINTANK` role
moved to another bot).

**Root cause, confirmed from source.** `SetMainTankFollowSuppressed(mainTank, state, true)` was only
ever called from deep inside the "no pull target found, nudge toward the next route node" branch of
`TickAutonomousTraversal`. That's fine for a tank that never changes -- suppression, once applied,
stays applied for the rest of the session. But `FindMainTankBot` re-resolves the current Main Tank
fresh every tick, and a freshly-resolved *different* tank never gets its own follow suppressed until
the next tick that happens to find no pull target -- which can be indefinitely, since a locked or
in-range pull target skips that branch entirely. An unsuppressed tank has its own normal
follow-the-human Playerbots strategy re-firing every AI tick in addition to whatever movement
RaidLeader itself is issuing -- the same "MT fighting two masters" bug class v0.4.4 fixed for the
*original* tank, reachable again through a tank handoff v0.4.4 never accounted for.

**Fix.** The suppress call now also runs unconditionally at the very top of `TickAutonomousTraversal`,
the instant the current Main Tank is resolved each tick, rather than only lazily inside the no-target
nudge branch. `SetMainTankFollowSuppressed` was already idempotent for the same bot (an early-return
no-op once already suppressed) and already migrated correctly on an identity change (restores the
old tank's follow before suppressing the new one) -- so this is a minimal, safe change: call the
existing, already-correct function earlier and unconditionally, not a new mechanism. The original
call site is left in place as a now-usually-no-op belt-and-suspenders duplicate for the one code path
that already had the right idea.

Files touched: `RaidLeaderEngine.cpp` (`TickAutonomousTraversal`'s top-of-function suppress call,
comment update at the original call site), `cs_playerbot_raid_leader.cpp` (`.raidleader version`
bump). No config or `.conf.dist` changes.

## v0.4.6 (traversal) — stuck trash targets no longer restore Main Tank follow or pause the flow

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/string/comment-aware
scope-depth check only. Not yet re-tested live.**

Same session as v0.4.5 above. The user tested and debugged live with ChatGPT while offline and handed
back `RAIDLEADERDEBUGHANDOFF20260830.txt`, reporting the Main Tank still returning all the way to the
human leader mid-run, plus a pause after a locked Lava Annihilator never reached combat. Key log lines
from that run:

```
[RaidLeaderTraverse] state=stuck target=Lava Annihilator entry=11665 tank=Dorcal pendingMs=12447
[RaidLeaderTraverse] state=follow-restored tank=Dorcal
[RaidLeaderFlow] old=watching new=paused reason=traversal-target-stuck ...
[RaidLeaderTraverse] follower-glide: 33 bot(s) gliding, target=(1158.3,-705.4,-132.7)
```

The user confirmed the follower-glide target coordinates were the human leader Asde's own position.

**Root cause, confirmed from source before touching anything.** The pull-stuck-timeout branch in
`TickAutonomousTraversal` called `SetMainTankFollowSuppressed(mainTank, state, false)` — restoring the
Main Tank's normal Playerbots "follow" strategy, whose master is the human leader — and then
`TransitionFlow(..., Paused, "traversal-target-stuck", ...)` in the same breath. One trash mob failing
to enter combat within `PullStuckTimeoutMs` was enough to hand the whole raid back to the human,
exactly backwards for the "zero further human input" architecture the design docs call for, and the
likely mechanism behind the tank walking itself back toward the leader. The handoff's own follow-up
theory — that the restored-follow detour then contaminated the recorded Main Tank trail, which
follower-glide keeps consuming even after the pause — is probably overstated in the long run, since
traversal ticking (trail recording and follower-glide alike) stops entirely once the flow reaches
`RaidLeaderFlowPhase::Paused`; but the underlying restore-follow-and-pause behavior was real and is
exactly what this fixes.

**Fix.** The stuck-timeout branch no longer restores follow or pauses. It logs
`state=stuck-recovery`, tells the raid it's abandoning that target and moving on automatically, drops
the target, and falls through to the normal retry/rescan path — Main Tank follow stays suppressed the
entire time, unchanged. New `RaidLeader.AutonomousFlow.Traversal.StuckCooldownMs` (default 30000ms)
puts the abandoned target's GUID on a cooldown (`RaidLeaderState::traversalStuckCooldowns`) so the very
next scan can't immediately re-lock the same unreachable/bugged mob and time out again in an identical
loop — both nearest-hostile target-selection functors now take an optional exclude-map and check it
first. Also added optional `[RaidLeaderTrail]` logging to `RecordTraversalTrailPoint` (gated on
`RaidLeader.Debug = 1`), reporting each recorded trail point's distance from the leader and whether
follow is currently suppressed, per the handoff's own instrumentation request — meant to make it
visible in real time if a human-area coordinate ever enters the trail again.

Every other pause condition is unchanged — raid-flow-complete, unexpected-encounter, pull-rejected,
ready/pull timeouts, and recovery-timeout (v0.4.5) all still pause exactly as before. Only the one
stuck-target path was recoverable-by-design and got fixed.

Files touched: `RaidLeaderEngine.h` (`traversalStuckCooldowns` state map, `traversalStuckCooldownMs`
config field, `RecordTraversalTrailPoint` signature), `RaidLeaderEngine.cpp` (cooldown-aging loop in
`TickAutonomousTraversal`, both nearest-hostile functors' exclude-map param, the stuck-timeout branch
rewrite, `ResetTraversalState`, `RecordTraversalTrailPoint` implementation + debug log),
`mod_playerbot_raid_leader.conf.dist` (new option), `cs_playerbot_raid_leader.cpp` (`.raidleader
version` bump).

## v0.4.5 (traversal) — gradual/slow-clear pacing between trash pulls, plus the no-Main-Tank chat spam fix

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/string/comment-aware
scope-depth check only. Not yet re-tested live.**

Live-test report 2026-08-30, on the v0.4.4 build: "made it far" -- real, confirmed forward progress
this time -- but the raid then wiped. Screenshots showed four managed bots dead in the party frame
and the raid stuck with `[Raid Leader] Traversal waiting: no live same-instance Main Tank bot.`
repeated dozens of times in raid chat. Two separate bugs, both confirmed from source before fixing.

**Bug 1 -- no pacing between pulls.** `TickAutonomousTraversal`'s only gate on the next pull was the
post-combat quiet timer (`traversalCombatQuietMs`, ~2.5s default) -- nothing between that check and
the pack-clear reset ever looked at a single health or mana value. The boss-encounter GO flow has
always required `flowReadyMinHealthPct`/`flowReadyMinManaPct` before entering combat with a catalog
boss; trash traversal never had an equivalent. A raid still low on health/mana from the last pack
could get chain-pulled straight into the next one. Fix: new `RaidLeader.AutonomousFlow.Traversal.
RequireRecovery` (default on) holds the next pull until every alive, same-instance managed bot is
above `RecoveryMinHealthPct`/`RecoveryMinManaPct` (default 80/50), plus a flat `RecoveryExtraMs`
pacing floor (default 4000ms) counted from the moment combat goes quiet. `RecoveryExtraMs` is the
actual "how gradual" dial -- raise it for a slower crawl, 0 for the old instant-chain behavior. Dead
bots are excluded from the health/mana check rather than counted as a failure (`ComputeTraversal
Recovery`), so one bot still on a corpse run can't wedge this open forever by itself. This paces the
raid that's still up -- it is explicitly NOT a full wipe-recovery system; release/res/reform is still
on the player.

**Bug 2 -- chat spam.** The "no live Main Tank" notice reused `traversalRetryMs` both as a "have we
already told them" flag and as a retry delay, but that same field gets reset to 0 by the exact retry
cycle it was supposed to gate every ~2s -- so it was never actually throttled, it just happened to
look like it in earlier (shorter) test runs. On a real extended outage it fires every single retry
forever, exactly what the screenshots show. Fix: a dedicated `traversalNoMainTankNotified` flag sends
the notice exactly once per outage, cleared the instant `FindMainTankBot` finds one again so a
genuinely new outage still gets its own notice.

Files touched: `RaidLeaderEngine.h` (new config fields, `RaidLeaderTraversalRecovery` struct,
`ComputeTraversalRecovery` declaration, new state fields), `RaidLeaderEngine.cpp` (`LoadConfig`,
`ComputeTraversalRecovery` implementation, `TickAutonomousTraversal`'s no-main-tank and quiet-timer
blocks, `ResetTraversalState`), `mod_playerbot_raid_leader.conf.dist` (new option block),
`cs_playerbot_raid_leader.cpp` (`.raidleader version` bump).

## Deployment fix (2026-08-30) — live server config was stuck on a stale template

Not a code/version bump — `Server.log` was grepped while chasing the "hard reset" symptom and
showed `Config: Missing property X in config file ...` warnings for nearly every `RaidLeader.*`
option, including ones as old as v0.3.3. The deployed `env/dist/etc/modules/
mod_playerbot_raid_leader.conf` and `.conf.dist` had never been refreshed since a very early build
and stopped right after `AdvanceLeaderToMainTank` — every Phase 2/3/v0.4.x option
(`RouteAwareness`, `RouteAnchorLookaheadDistance`, `SuppressFollowOnNudge`, the whole trail/
follower-glide block, etc.) had been running purely on hardcoded C++ defaults, never the documented
`.conf.dist` values. Defaults happened to match intent, so this wasn't provably the traversal-loop
root cause — but it did mean `RaidLeader.Debug` could never be turned on to see what the engine was
actually doing, since there's no in-game runtime toggle for it. Fixed by writing the full current
template into both deployed files via the device bridge and setting `RaidLeader.Debug = 1` for the
next restart. See TODO.md Roadmap for the still-open question of why the normal build process isn't
re-syncing these.

## v0.4.4 (traversal) — Main Tank no longer walks back to the leader after every pull (the real "hard reset" loop fix)

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/string/comment-aware
scope-depth check only. Not yet re-tested live. Found the SAME live-test session as v0.4.3 below,
immediately after testing it.**

Live-test reports, in order: "we run back than back to main tank than back to player its a loop",
"hard reset is what i mean look we run back than back to main tank than back to player", "getting
ahead now so its working just a call back keeps happening", "we get far than yep hard reset",
"runnin back now". The route-progress log confirmed it wasn't just a feeling: the logged distance
from the Main Tank to the next route waypoint climbed tick over tick (`SW ~66yd` -> `SW ~89yd`)
instead of shrinking -- the tank was moving AWAY from the route, not along it.

Root cause: v0.4.0-phase2-hotfix1 (2026-08-30, earlier the same day) scoped the Main Tank's own
follow-restore to `mainTank->IsInCombat()`, fixing the old unscoped v0.3.10 behavior (which restored
follow the instant ANY managed bot was fighting). That was a real improvement, but still wrong in a
smaller way: "follow" is a `BOT_STATE_NON_COMBAT` strategy (confirmed from source during v0.3.10's
own research, `FollowMasterStrategy.cpp`), so un-suppressing it *while* `mainTank->IsInCombat()` is
true has no visible effect during the fight -- it only takes hold the INSTANT combat ends, at which
point the tank immediately starts walking toward the leader's live position, before the next
traversal retry cycle (`traversalRetryMs`, ~2s default) gets a chance to re-suppress follow and
issue a fresh forward nudge. v0.4.0-phase1 (also earlier the same day) removed the old
leader-distance clamp specifically so the tank could path the FULL unclamped distance to a route
node -- which also means this post-combat follow window now drags it the FULL unclamped distance
back toward the leader after every single pull, not the small nearby correction it would have been
under the clamped model this behavior predates. Nudge forward -> pull -> combat ends -> walk all the
way back to the leader -> next retry re-suppresses and nudges forward again -> repeat. That round
trip IS the reported loop/"hard reset".

Fix: the raid-combat-detected block in `TickAutonomousTraversal` no longer restores the Main Tank's
own "follow" at all. Phase 2's whole architecture already has the RAID trailing the TANK (breadcrumb
trail + follower glide), not the tank returning to the raid, so there is no remaining reason for the
tank to walk back to the leader mid-traversal. Follow is still restored for real on every genuine
session end (`ResetTraversalState` -- pause/stop/wipe/complete/session end), which is the correct
place for "go back to normal behavior."

Followers get the analogous, correctly-scoped fix. The old blanket `RestoreAllFollowerGlideFollow`
call in that same block restored EVERY currently-suppressed follower's native "follow" the instant
`IsManagedRaidInCombat()` flipped true -- true the moment even one bystander bot's combat flag
flickered, the exact same over-broad trigger hotfix1 already diagnosed and fixed for the tank, just
never patched for followers. New `RestoreCombatFollowerGlideFollow` only restores (and un-suppresses)
a follower whose OWN `Player::IsInCombat()` is true; everyone else stays suppressed -- still gliding
toward the Main Tank's trail -- so combat happening elsewhere in the raid can no longer reset their
progress. `RestoreAllFollowerGlideFollow` itself is unchanged and still used for genuine full resets.

Also likely explains the separate "coords are messed" / "old gps coords" observation from the same
session: the logged "next waypoint" distance looking wrong or inconsistent is consistent with the
Main Tank actually having been dragged backward by this bug, not with the recorded route coordinates
themselves being bad -- worth confirming on the next live test rather than assuming either way.

Files touched: `RaidLeaderEngine.h` (new `RestoreCombatFollowerGlideFollow` declaration, updated
comment on `RestoreAllFollowerGlideFollow`), `RaidLeaderEngine.cpp` (new
`RestoreCombatFollowerGlideFollow` implementation, `TickAutonomousTraversal`'s raid-combat block
rewritten), `cs_playerbot_raid_leader.cpp` (`.raidleader version` bump).

## v0.4.3 (traversal) — pull-target selection now biases toward the route's forward direction

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/string/comment-aware
scope-depth check only. Not yet re-tested live.**

Live-test finding on a fresh MC run using v0.4.2's 608-point route: "if u see we hit alot of routes
before makin it anywhere" -- a burst of "reached RALLY"/"reached TRASH" chat announcements with no
real forward progress behind them.

Confirmed from source before writing any code (per project discipline: read the actual engine
behavior first, don't guess): `TickRouteProgress` is pure narration. It only announces whichever
route node the Main Tank's own movement happens to pass within `arrivalRadius` of; it never steers a
pull or any movement itself. Meanwhile `FindTraversalTarget` -- the function that actually decides
what the Main Tank pulls next -- had zero notion of route order at all. It always picked whichever
hostile was nearest to the tank's current, possibly-stopped position (`NearestHostileUnitToAnchorCheck`
anchored on the tank). Put together: route-progress chat lines fired as an incidental side effect of
nearest-hostile pulls wandering near recorded points, with no actual relationship to the raid making
real forward progress -- the raid could zigzag to a side pack or backtrack across the dense,
5-yard-auto-sampled route while still "reaching" a string of nodes in quick succession.

Fix: `FindTraversalTarget` now computes a point some distance ahead along the authored route
(`ComputeRouteLookaheadAnchor`, new helper -- walks the route's own `nextIndex` chain summing real
point-to-point distance until `RaidLeader.AutonomousFlow.Traversal.RouteAnchorLookaheadDistance`
yards are covered or the route ends, default 60yd) and prefers whichever in-range hostile is closest
to THAT point over whichever is simply closest to the tank. A new check functor,
`NearestHostileTowardPointCheck`, mirrors the exact same "shrink toward the best candidate so far"
convergence idiom the existing `NearestHostileUnitToAnchorCheck`/`Acore::UnitLastSearcher` combo
already uses successfully in this file -- same feasibility gates (`ScanRadius`, `IsValidAttackTarget`)
as before, so this can never pull something the plain nearest-hostile scan wouldn't also have been
willing to pull; it only re-ranks which of those already-eligible candidates wins. Falls back to the
original plain nearest-hostile scan when there's no authored route for the current map,
`RouteAwareness` is off, `RouteAnchorLookaheadDistance` is 0, or the route-aware scan finds nothing in
range (e.g. the raid has drifted off the recorded line entirely).

Does not touch route-progress narration itself (still read-only, unchanged), catalog boss pull
handling (unchanged -- a matched `RaidLeaderProfile` still takes priority the same way it always did),
or any of the v0.4.0-phase2 hotfixes.

New config: `RaidLeader.AutonomousFlow.Traversal.RouteAnchorLookaheadDistance` (default 60, yards,
clamped 0-300; 0 disables the bias).

Files touched: `RaidLeaderEngine.h` (new config field, new `ComputeRouteLookaheadAnchor` declaration,
`FindTraversalTarget` signature gains a `RaidLeaderState const&` parameter), `RaidLeaderEngine.cpp`
(new `NearestHostileTowardPointCheck` functor, `ComputeRouteLookaheadAnchor` implementation,
`FindTraversalTarget` rewrite, one call-site update in `TickAutonomousTraversal`, `LoadConfig`),
`mod_playerbot_raid_leader.conf.dist` (new option + comment), `cs_playerbot_raid_leader.cpp`
(`.raidleader version` bump).

## v0.4.2 (route data) — real 608-point Molten Core route replaces the original 32-point one

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/string/comment-aware
scope-depth check only. Not yet used live. Data-only change: replaces the contents of
`RaidLeaderRouteCatalog.cpp`'s "mc" route entry, no code changes to any handler, engine, or command.**

User re-recorded the whole Molten Core route using the new v0.4.1 auto-sampling recorder
(`.raidleader route start mcNEWNEW` -> `route auto on` -> walked the entire instance, switching
`.raidleader route type` between RALLY/TRASH along the way, manually marking each boss room with
`route mark BOSS`) and asked whether more could be done with it than just transcribing the points.

**What changed vs. the original v0.3.5 route:** the original was 32 hand-marked, undifferentiated
`Move` points (user's own words at the time: "i labeled them poorly, i just went with numbers"). The
new recording is 608 points pulled from the worldserver log (`Server.log`,
`module.playerbot.raidleader` logger) -- verified continuous index 0-607 with no gaps or duplicates,
no distance jump between consecutive points over 25 yards (no teleport/skip artifacts), all on map
409 / zone 2717 throughout. Real recorded node types are preserved instead of being flattened to
`Move`: 318 `Trash`, 287 `Rally`, 3 `Move`. RaidLeaderEngine does not yet branch its own behavior on
node type (`TickRouteProgress` is still read-only progress tracking / advisory text) -- this just
stops discarding the type information at the data layer, so that engine work has real per-node data
to consume when it's built. This is also directly relevant to the user's own live-test hypothesis
from the previous session ("we may need to pirotise our traverse system over nearby trash") --
Phase 3 traversal-priority work now has real TRASH-vs-RALLY-vs-plain-MOVE data to work from instead
of guessing.

**Boss points:** the 10 points the recorder marked `BOSS` (matching Molten Core's real 10-boss
roster exactly -- confirmed by count) were promoted from whatever `Trash`/`Rally` type was ambient
at that moment to `RaidLeaderRouteNodeType::Boss`, since the manual "BOSS" mark is a clearer signal
of intent than the walking type. They're labeled "Boss 1" through "Boss 10" in walked order at
indices 77, 90, 174, 207, 244, 260, 320, 375, 427, and 604. **Deliberately not matched to real boss
names** (Lucifron, Magmadar, Gehennas, Garr, Baron Geddon, Shazzrah, Sulfuron Harbinger, Golemagg
the Incinerator, Majordomo Executus, Ragnaros -- see `GetRaidLeaderProfiles()` in
`RaidLeaderCatalog.cpp` for the canonical roster) -- guessing which walked index is which named boss
from coordinates alone isn't something to do without confirming it against something real, so that's
left for the user (who was actually in the room) to fill in by editing each "Boss N" label in place;
`.raidleader route list` with the index numbers above makes each one easy to find again in-game.

## v0.4.1 (route recorder dev tool) — auto-sampling for `.raidleader route`

**Status: build-unconfirmed (no compiler available here) -- verified via a brace/string/comment-aware
scope-depth check only. Not yet tested live. Dev-tool-only change: touches only the route recorder in
`cs_playerbot_raid_leader.cpp`, zero changes to `RaidLeaderEngine.cpp` or any runtime raid behavior,
so this does not bump the `.raidleader version` runtime number above.**

User question: "any better way to do the route recording other than manual entry for everything?" --
recording a route previously meant walking to every single waypoint and typing
`.raidleader route mark [label]` by hand, which is tedious for a long plain-traversal leg between
points that actually matter (a rally point, a boss, a labeled trash pack).

**Change:** the route recorder now supports `.raidleader route auto on [spacingYards]` (default 5
yards) / `.raidleader route auto off`. While auto-sampling is on, `TickRouteRecorderAutoSampling`
(called every world tick from `playerbot_raid_leader_world::OnUpdate`) appends an unlabeled point of
the current `.raidleader route type` whenever the recording player has moved at least `spacingYards`
from the last captured point -- the same breadcrumb-trail pattern `RaidLeaderEngine`'s own Phase 2
`RecordTraversalTrailPoint` already uses for live traversal, just applied to the recorder instead.
Manual `.raidleader route mark [label]` still works at any time (e.g. to label a boss or rally point
precisely) and re-syncs the auto-sampling anchor, so the next auto point measures spacing from the
manual mark's real position rather than wherever auto-sampling last happened to fire.

**Why this is safe mid-live-test:** the route recorder has been "deliberately NOT part of
RaidLeaderEngine" since v0.3.3 specifically so it carries zero risk to the traversal engine the user
was actively live-testing this session. This change keeps that property -- it only reads player
position and appends to the recorder's own in-memory per-player state (`s_routeRecordings`); nothing
in `RaidLeaderEngine.cpp`, `RaidLeaderCatalog.cpp`, or any live raid/combat/travel code path changed.

**New workflow:**
```
.raidleader route start mc
.raidleader route auto on 5
.raidleader route type TRASH        (change any time; applies to auto points from here on)
.raidleader route mark Big Bad      (manual mark still works for anything worth labeling precisely)
.raidleader route auto off
.raidleader route dump
```

## v0.4.0-phase2-hotfix3 — follower glide now respects a manual "stay"

**Status: live-test finding, fix build-unconfirmed (no compiler available here) -- verified via a
brace/string/comment-aware scope-depth check only. Not yet re-tested live.**

User report: "i attempted stay command in raid chat and it worked but than they all came back to
me, might have to be edited playerbot, or keep working and thinking." This did **not** require
touching `mod-playerbots` itself -- the module already exposes exactly the public API this needed.

**Root cause:** `TickTraversalFollowerGlide` (Phase 2's follower system) issues a raw
`MotionMaster::MovePoint` every out-of-combat tick for every follower that hasn't yet arrived at its
trail point, with no check for whether that bot is currently under a manual movement override.
mod-playerbots' own `FollowAction` is more careful -- it checks `HasStrategy("stay", ...)` before
ever moving a bot (`StayStrategy.cpp` / `PlayerbotAI.cpp`). A player-issued "stay" in raid chat
toggles that same real, pre-existing "stay" strategy and briefly worked, exactly as reported -- but
the very next glide tick had no idea "stay" was active and dragged the bot right back onto the
trail, which read as "it worked but then they all came back to me."

**Fix:** in `TickTraversalFollowerGlide`'s per-member loop, a follower with
`ai->HasStrategy("stay", BOT_STATE_NON_COMBAT)` is now skipped entirely -- no `MovePoint`, no
nudge-target bookkeeping. It's still marked "gliding" for that tick's suppression cleanup, so if
glide had already suppressed its "follow" strategy before the stay command was issued, that
suppression is left in place rather than restored -- restoring "+follow" would immediately fight
the stay through a different mechanism, the same failure mode just moved one step over.

**Scope:** this only covers the follower-glide path the report described ("they all came back to
me" -- plural, the raid pack). The Main Tank's own movement (route nudges, pull drag-back) was not
part of this report and was not touched here; if a manual "stay" on the Main Tank specifically turns
out to have the same problem, that's a separate, not-yet-reported gap in a different code path
(`NudgeMainTankTowardRouteNode`/`DragMainTankTowardLeader`).

## v0.4.0-phase2-hotfix2 — pull drag-back no longer fights spectate-mode travel

**Status: live-test finding, fix build-unconfirmed (no compiler available here) -- verified via a
brace/string/comment-aware scope-depth check only. Not yet re-tested live.**

Hotfix1 (below) shipped and the user rebuilt, restarted, and retested -- but reported the same-looking
symptom again: "tank seems to pull and run back... yep still happening reset to player." This is a
**different** root cause from hotfix1's, not a sign hotfix1 failed; the two just look similar from the
chat/screen.

**Root cause:** `DragMainTankTowardLeader` (v0.3.7) tugs the Main Tank 12 yards toward the leader's
*current* position via a one-shot `MotionMaster::MovePoint`, unconditionally, immediately after every
accepted trash pull (`IssueMainTankPull`'s accepted branch). This was built and tuned back when
`RouteNudgeMaxLeaderDistance` (section 9, v0.3.7) kept the Main Tank clamped within 30 yards of the
leader, so a 12-yard tug was a small, sensible "keep the fight tight to the raid" correction. v0.4.0-
phase1 removed that clamp -- the tank can now be hundreds of yards from a stationary, spectating
leader -- but nobody revisited this drag-back call, so it kept firing unconditionally on every single
accepted pull, always tugging 12 yards toward wherever the leader currently is. On a spectate run with
the leader sitting still far behind, that produces a repeated, real "pull → step back toward the
human" on every single trash pack -- directly fighting the entire point of the v0.4 redesign
(unclamped, tank-led travel with the raid trailing the tank, not the human).

**Fix:** skip the drag-back entirely while the leader is spectating (`RaidLeaderState::spectating`).
Spectate mode means the leader has explicitly opted out of being a positional anchor for the raid, so
the drag-back's whole premise -- "keep the fight near the human" -- doesn't hold there. Normal
(non-spectate) play is completely unchanged; there the human genuinely is expected to be near the
group, so tugging a pull toward them still makes sense.

**Note:** hotfix1's own fix (the follow-restore scoping) has not been cleanly confirmed or ruled out
by this retest, since the drag-back bug above was still live and produces a similar-looking symptom.
Both fixes need a real run together before either is called confirmed.

## v0.4.0-phase2-hotfix1 — Main Tank no longer snaps back to the leader for someone else's fight

**Status: live-tested finding, fix build-unconfirmed (no compiler available here) -- verified via a
brace/string/comment-aware scope-depth check only. Not yet re-tested live.**

First real Molten Core run under v0.4.0-phase2 (2026-08-30, same session Phase 2 shipped in) got the
Main Tank all the way into live trash combat -- screenshot-confirmed, loot passing through Master
Looter on Ancient Core Hound / Lava Annihilator -- genuine proof the unclamped-travel-plus-trail-glide
design works. But the user reported "main tank keep runnin back to me" and "lot of loopin but we
mooving": real forward progress, with a repeating snap-back-then-resume pattern layered on top.

**Root cause:** `TickAutonomousTraversal`'s per-tick combat gate checked `IsManagedRaidInCombat(leader)
|| mainTank->IsInCombat()` -- and `IsManagedRaidInCombat` returns true if *any* managed bot in the
group is in combat, tank or not. A single follower brushing a stray mob while gliding along the trail
(plausible: the glide moves bots via `MotionMaster::MovePoint` with no aggro-avoidance) flipped this
raid-wide, which unconditionally restored the Main Tank's own "follow" strategy and skipped its
travel nudge for that tick -- yanking the tank back toward the leader even though the tank itself had
nothing to do with that fight. Once the bystander's fight cleared, the flag dropped, suppression
re-applied, and the tank got nudged forward again -- the loop-but-progress pattern reported live.

**Fix:** the Main Tank's own follow only restores when `mainTank->IsInCombat()` specifically, not on
any managed bot's combat state. The existing "pause nudging/target-scan while any raid combat is
ongoing" behavior is untouched -- that pause is legitimate caution (don't scan for a new pull target
mid-chaos), not the bug; only the unconditional follow-restore-and-return was scoped down to the tank
itself. Follower-glide's own restore (`RestoreAllFollowerGlideFollow`, Phase 2 Part 2) is unaffected --
it already only touches followers this tick's glide actually suppressed, never bystanders.

**Also observed live, not yet root-caused:** the spectated Main Tank briefly rendered outside normal
terrain (a black void, screenshot-confirmed) mid-route, then self-corrected back onto the map a few
seconds later without intervention. Did not block the run. Most likely explanation, unconfirmed: a
recorded route waypoint with imprecise coordinates (the user independently flagged this same worry --
"my points suck for sure if we are using them still") sitting inside or behind geometry, with
Playerbots' own stuck-recovery correcting it. Worth revisiting once the route data (Phase 3's
authored Entry -> Lucifron path) gets properly walked and re-recorded rather than patching around it
now.

## v0.4.0-phase2 — the raid now trails the Main Tank's own path

**Status: Phase 2 of the v0.4 "Main Tank as driver" redesign (`WOWRAIDLEADERDESIGN.md` section 9a),
built on user go-ahead 2026-08-30 ("build a real 'raid trails the tank's path' mechanism like
dungeon-clear's"). Build-unconfirmed; scope-depth-checked only. Not yet live-tested. This is the
mechanism intended to close the known gap Phase 1 shipped with — see below — but that closure itself
is unverified until a real run.**

This phase has two parts, both landing together:

**Part 1 — trail recording.** `RecordTraversalTrailPoint` runs every autonomous-traversal tick
(combat or not) and appends the Main Tank's current position to a new `traversalTrail` deque
whenever it has moved at least `TrailSpacing` yards (4yd default) past the last recorded point.
Capped at `TrailMaxPoints` (400 default = 1600 yards of trail at default spacing — comfortably more
than one MC crawl leg), oldest point dropped first once full. Purely additive: recording the trail
has no effect on its own without Part 2 consuming it.

**Part 2 — follower glide.** Modeled directly on `jrad7/mod-dungeon-clear`'s `GetLeaderScoutTrailPoint`
pattern (see the Phase 1 research citation below). `GetTrailPointAtLag` walks the recorded trail
backward from the Main Tank's current position to find the point `FollowerGlideLagDistance` yards
behind it (15yd default), measured along the trail rather than a straight line. `TickTraversalFollowerGlide`
then nudges every managed non-tank raid member toward that same point via
`MotionMaster::MovePoint`, suppressing each follower's own "follow" strategy the same way route
nudges already suppress the Main Tank's (`PlayerbotAI::ChangeStrategy("-follow", ...)`) so
Playerbots' own follow-the-human behavior doesn't fight the glide, and restoring "follow" the moment
combat starts, the follower is within `FollowerGlideArrivalRadius` (6yd default), or traversal
resets. Real players are never moved this way — only managed bots. `RestoreAllFollowerGlideFollow`
guarantees every suppressed follower gets "follow" back the instant combat is detected, mirroring
the existing Main-Tank-nudge restore path. Set `FollowerGlideEnabled = 0` to fall back to the raid
simply following the human as normal (section 9a's "Option A") without reverting the Phase 1 clamp
removal.

## v0.4.0-phase1 — Main Tank travel no longer leashed to the human leader

**Status: Phase 1 of the v0.4 "Main Tank as driver" redesign (`WOWRAIDLEADERDESIGN.md` section 9a).
Build-unconfirmed; scope-depth-checked only. Not yet live-tested. Superseded by Phase 2 above, which
is the mechanism meant to close the gap this phase left open — see the warning below.**

Immediately after v0.3.12 shipped, live-testing hit a third, structurally different stall: fresh
`Server.log` showed the Main Tank getting nudged to the *exact same point* — `commandedTarget=
(1090.55,-508.10,-114.92)` — sixteen retries in a row, never advancing past route index 2, even
though the authored route node it was trying to reach was ~109 yards away.

Root cause: the v0.3.7 `RouteNudgeMaxLeaderDistance` clamp (`NudgeMainTankTowardRouteNode`) caps
the nudge target at, by default, 30 yards from the human leader's *current live position* —
recomputed fresh every call. That's fine as long as something eventually moves the leader forward.
Nothing does. `AdvanceLeaderToMainTank` — the function meant to advance that reference point once a
pack clears — has been a documented no-op since v0.3.2/v0.3.3 (a raw, ground-unvalidated
`NearTeleportTo` there live-tested to drop the human leader through the floor). So once a pack
cleared near the entrance, the clamp's center never moved again, and any route node farther than 30
yards from that spot was permanently unreachable — not a slow retry, a hard deadlock.

Confirmed via architectural research (reading `jrad7/mod-dungeon-clear`, a mature sibling
`mod-playerbots` module that autonomously clears 5-man dungeons) that this is a real design
mismatch, not a tuning problem: that module never leashes travel to a human at all — it elects a
bot tank as the actual driver and has the rest of the party trail that tank's own walked path,
rather than capping the tank's travel against a static point. Scoped down to this project's
existing architecture (no core edits, no adopting that module's whole Strategy/Action/Trigger
engine) as `WOWRAIDLEADERDESIGN.md` section 9a; user-proposed the same correction independently
("make the Main Tank the star of the show... raid logic instead of direct GPS coords") before this
research was shared back.

**Phase 1 fix (this version):** `NudgeMainTankTowardRouteNode` no longer applies the leader-distance
clamp. The Main Tank now paths the full, unclamped distance to each authored route node.
`RouteNudgeMaxLeaderDistance` stays in config/state (unused by travel now) in case a later
follow-mechanism needs a leader-distance figure for something else. Pull acceptance
(`IssueMainTankPull`) never depended on this value — it has no leader-distance check of its own —
so removing it from travel adds no *new* risk to how a pull itself is decided.

**⚠ Known gap this phase does NOT close:** removing the clamp only answers "how far can the Main
Tank travel." It does not answer "how does the rest of the raid keep up." Phase 2 above (trail
recording + follower glide) is the intended fix, but it is itself unverified until a real run — do
not treat the gap as closed just because Phase 2 has shipped code; treat it as closed once Phase 5
(live-test) confirms the raid genuinely keeps pace and nobody solo-pulls.

## v0.3.12 — real fix for repeated re-pulling on a locked target

Live-tested 2026-08-29, same session, immediately after v0.3.11 (below) — and v0.3.11 genuinely
helped: the first GO of the retest found and pulled a target in 3 retries instead of stalling past
29. But the user reported "same as before fresh build" right after, and the log explained why: a
different bug, in the pull path rather than the nudge path, doing the same kind of damage.

`Server.log` showed the same Molten Giant (`targetGuid Low: 218`) getting `state=trash-pull
accepted=true` six times in eleven seconds, each immediately followed by `state=pull-dragback` --
and the logged distance to it bounced instead of closing: 51 -> 38 -> 48 -> 60 -> 66 -> 46 yards.
That's not "still approaching," that's tug-of-war.

Root cause: `TickAutonomousTraversal`'s trash-pull block was reached and fully re-executed on
*every* retry (`RetryMs`, 2s default) as long as a target was locked but hadn't yet produced real
combat -- not just once when the target was first acquired. Two compounding effects, both only
visible by reading the actual call chain:

- `IssueMainTankPull` -> `ai->DoSpecificAction("pull my target", ...)` maps to mod-playerbots' own
  `PullRequestAction::Execute` (`Ai/Base/Actions/PullActions.cpp`). That function does two things
  on every call: it overwrites the bot's `"pull"` position anchor (`PositionMap`) with wherever the
  bot currently stands, and it calls `PullStrategy::RequestPull(target, resetTime=true)`
  (`Ai/Base/Strategy/PullStrategy.cpp`), which resets `pullStartTime` -- the pull-attempt clock
  Playerbots' own pull logic uses internally (`PullStrategy::GetMaxPullTime()` is 15s). Re-issuing
  this every 2s kept re-anchoring and re-timing a pull that was already in progress, right as
  `DragMainTankTowardLeader` (v0.3.7) tugged the tank 12y back toward the leader immediately after
  -- chase forward, get yanked back, re-anchor from the new spot, repeat. That's the bounce.
- Separately, and worse: the `if (accepted)` branch resets `state.traversalElapsedMs = 0` on every
  accepted pull, not just the first one. The v0.3.9 stuck-timeout computes `pendingMs` as
  `traversalElapsedMs - traversalTargetLockedAtMs`. Resetting `traversalElapsedMs` to 0 every ~2s
  meant `pendingMs` could never exceed roughly one retry cycle, no matter how many retries actually
  happened -- the stuck-timeout that was supposed to catch exactly this situation could
  mathematically never fire while pulls kept getting "accepted." The most consequential v0.3.9
  safety net was silently inert the entire time, which is the real reason this looked identical to
  the pre-v0.3.9 "stuck forever" experience even though the target-lock itself (the near-wipe fix)
  was still correctly preventing other packs from being pulled at the same time.

Fix: the whole pull-issuing block (the call to `IssueMainTankPull`, the drag-back, the
`accepted`/failure bookkeeping) now only runs when `!lockedTarget` -- a genuinely new acquisition.
A retry of an already-locked target does nothing but wait: no re-pull, no re-drag, no
`traversalElapsedMs` reset. Playerbots' own pull/combat AI is left alone to actually work the
target, and the v0.3.9 stuck-timeout -- now able to accumulate correctly -- is the sole, working
authority on giving up if it genuinely never resolves. This also restores `DragMainTankTowardLeader`
to its originally-intended one-shot behavior ("right after the pull lands," per its v0.3.7
changelog entry) instead of firing on every retry.

No Playerbots source touched -- read-only research into `PullActions.cpp`/`PullStrategy.cpp` to
confirm the real mechanism rather than guessing from symptoms alone. Still build-unconfirmed;
scope-depth-checked only.

## v0.3.11 — real fix for route-nudge movement thrash

Live-tested 2026-08-29, same session as v0.3.10 (below), immediately after confirming v0.3.10 was
genuinely working. That confirmation came from the very first GO of the session: `Server.log` showed
the full expected `state=follow-suppressed` -> `state=trash-pull accepted=true` ->
`state=pull-dragback` -> `state=follow-restored` sequence, exactly as designed. So the leash-fight
was real and is genuinely fixed. But a second GO attempt right after stalled anyway --
`state=no-target` climbing past a streak of 29 (roughly a minute) with zero progress, follow still
correctly suppressed the whole time. Different bug, hiding underneath the one v0.3.10 fixed.

Root cause, confirmed by reading AzerothCore's own engine source rather than assuming Playerbots
was still somehow involved:

- `MotionMaster::MovePoint` -> `MotionMaster::Mutate` (`src/server/game/Movement/MotionMaster.cpp`)
  unconditionally destroys whatever movement generator is currently running in that slot and starts
  a brand new one from scratch (`DirectDelete(curr)` then `m->Initialize(_owner)`) -- there is no
  "already heading to this exact point, leave it alone" check anywhere in the engine call itself.
- `NudgeMainTankTowardRouteNode` called this raw engine method every single retry
  (`RaidLeader.AutonomousFlow.Traversal.RetryMs`, 2s default) for as long as no target was found,
  regardless of whether the target coordinates had changed since the last call. Any walk that takes
  longer than ~2s to complete -- near-guaranteed in Molten Core's cave geometry at normal run speed
  -- was therefore being reset mid-path before the Main Tank could ever arrive. Forever, in
  principle: a target that never changes (e.g. because the v0.3.7 leader-distance clamp keeps
  resolving to the same point while the leader stands still) produces an infinite loop of
  interrupted, restarted paths that never completes.
- Confirmed this is a known footgun in this exact engine call, not a novel theory: Playerbots' own
  `MovementAction::MoveTo` (`Ai/Base/Actions/MovementActions.cpp`) wraps the identical
  `DoMovePoint`/`MotionMaster::MovePoint` call with `IsDuplicateMove()`/`IsWaitingForLastMove()`
  guards for exactly this reason -- skip recommanding an in-flight move to an unchanged
  destination. `TravelAction`/`ChooseTravelTargetAction` (the mod's quest/grind travel system) were
  also inspected as a possible cleaner point-to-point primitive to adopt instead of driving
  `MotionMaster` directly -- ruled out: it's a heavyweight subsystem built around `TravelMgr`
  quest/rpg/grind/boss destinations, its own `TravelAction::isUseful()` is hardcoded `false` in this
  build, and adopting it would mean fighting an entirely separate subsystem not designed for
  raid-coordinator travel. `MoveTo`'s own implementation bottoms out in the same `DoMovePoint` ->
  `MotionMaster::MovePoint` call this module already uses directly, confirming there's no more
  "native" surface being missed here -- the fix is the missing duplicate-move guard, not a
  different movement API.

Fix: `RaidLeaderState` gained `traversalLastNudgeValid`/`X`/`Y`/`Z`, tracking the last nudge target
actually commanded to `MotionMaster`. `NudgeMainTankTowardRouteNode` now checks this before calling
`MovePoint`: if the newly computed (clamped) target is within 1.5 yards of the last one AND the Main
Tank is still `isMoving()`, it skips the call entirely and lets the in-flight path continue; it only
recommands movement when the target has genuinely moved (the leader walked, unlocking a new clamp
point) or the tank has stopped without arriving (blocked on geometry, or actually arrived). Mirrors
Playerbots' own idiom instead of inventing a new one. `ResetTraversalState` clears the tracked target
on every pause/wipe/stop/restart so a fresh session never treats a stale target as still in flight.
The function's return value changed from `void` to `bool` (did it actually issue a new move?) purely
so the `[RaidLeaderRouteProgress]` log line can say `nudge` vs `nudge-in-flight` and show the real
commanded (clamped) target instead of the raw, always-static route-node coordinates it logged before
-- worth having for the next live retest regardless of how this fix performs.

No Playerbots source touched, no AzerothCore core source touched -- both were read-only research to
confirm the root cause and rule out a cleaner existing primitive. Still build-unconfirmed;
scope-depth-checked only.

## v0.3.10 — the real fix for the Main Tank/leader follow-leash fight

Direct follow-up to v0.3.7's tether-clamp, same live session. The user asked a sharp diagnostic
question: bots whisper "I will follow you"/"Hello, I follow you!" on grouping, and whispers are
this module's own control channel (`co +boost`, `pull my target`, etc.) -- was that the actual
mechanism fighting the route nudge? Answer: yes, exactly, confirmed by reading the real
mod-playerbots source rather than guessing:

- `FollowMasterStrategy.cpp` -- the default non-combat strategy every grouped bot runs -- is one
  line: its only action is `NextAction("follow", 1.0f)`.
- `FollowActions.cpp`'s `FollowAction::isUseful()` re-evaluates **every AI tick** (far more often
  than this module's 2-second nudge retry) whether the bot is farther than
  `formation->GetMaxDistance()` from its master, and if so fires a `MoveTo` order that competes
  directly for the same `MotionMaster` slot as `NudgeMainTankTowardRouteNode`'s
  `MotionMaster::MovePoint`. This is a standing condition, not a one-time command -- which is why
  v0.3.7's leader-distance tether only reduced the fight (kept the nudge target inside the leash's
  natural pull range) instead of ending it.
- The user tried a manual whisper fix first (`co +move from group`, targeting a real strategy
  `FollowAction::isUseful()` itself checks as an override) and confirmed it did NOT stop the leash
  -- this module's own `ParseCombatStrategyCommand` shows the `co +/-` syntax is scoped to
  `BOT_STATE_COMBAT` here, and evidently doesn't reach the non-combat check that matters.
- Real fix, found in `PlayerbotAI.cpp` itself: a bot's `follow` strategy is turned on with
  `ChangeStrategy("+follow", BOT_STATE_NON_COMBAT)` the moment it adopts a master. `ChangeStrategy`
  is a **public** `PlayerbotAI` method -- the exact same kind of direct API call this module
  already uses for `DoSpecificAction("pull my target", ...)`, not a whisper simulation.

New `RaidLeaderEngine::SetMainTankFollowSuppressed`: calls `ChangeStrategy("-follow",
BOT_STATE_NON_COMBAT)` on the Main Tank right before a route nudge (gated by new
`RaidLeader.AutonomousFlow.Traversal.SuppressFollowOnNudge`, default on), and `ChangeStrategy(
"+follow", BOT_STATE_NON_COMBAT)` to restore it the moment real combat starts, the v0.3.9
stuck-timeout fires, `ResetTraversalState` runs (covers every pause/wipe/stop/restart transition
in one place), or `.raidleader off`/disconnect happens (`Disable()` safety net) -- so a bot is
never left permanently unable to return to its leader. Tracks the exact bot it was suppressed on
(not just "the current Main Tank") so a Main Tank change mid-session restores the right character.
The v0.3.7 leader-distance tether stays in place underneath this as a belt-and-suspenders fallback.

No Playerbots source touched -- `ChangeStrategy` is public API, same as `DoSpecificAction`
already in use.

**Live-retested 2026-08-29, confirmed working**: the first GO of the retest session produced the
exact designed sequence in `Server.log` -- `state=follow-suppressed` -> `state=trash-pull
accepted=true` -> `state=pull-dragback` -> `state=follow-restored` the instant combat ended. The
leash-fight fix and the near-wipe fix (v0.3.9, below) are both genuinely working live, not just
build-verified. See v0.3.11 (above) for the separate, unrelated stall this uncovered underneath it.

## v0.3.9 — live-test fix: traversal target-lock (near-wipe)

Live-tested immediately after v0.3.7/v0.3.8, same MC session. The user reported the Main Tank
getting stuck (`.gps` showed `GroundZ: -100000`, the AzerothCore "no valid map height found"
sentinel -- consistent with it being wedged somewhere `MotionMaster` couldn't resolve cleanly),
then: "main tank not waiting he gone off pulling most of the raid dead, we need protection here"
and "raid nearly wiped." `Server.log` explained why: `state.traversalTargetGuid` was being *set*
on every accepted pull but never actually *read* anywhere else in `TickAutonomousTraversal`. Every
`traversalRetryMs` (2s) the loop re-ran `FindTraversalTarget` from scratch regardless of whether
the previous pull had resolved into real combat yet -- and while the Main Tank was stuck on one
pack, unable to ever enter combat, the scan kept finding and pulling *other, separate* MC packs
(Flame Imp, Lava Surger, Flamewaker Protector, Core Hound all show `state=trash-pull accepted=true`
within the same short window in the log, no `pack-clear` between most of them). With no tank
actually holding any of it, the raid took the full brunt -- and traversal even ended up pulling a
boss shortly after, riding the same runaway scanning.

Immediate in-session mitigation (told to the user directly, not a code fix -- nothing here can
reach an already-running server): `.raidleader off` to stop further automated pulls, `.summon
<tank>` to un-stick and recover the tank, let the raid rez/regroup, then re-enable.

Real fix, `RaidLeaderEngine.cpp`:

- `TickAutonomousTraversal` now resolves `state.traversalTargetGuid` into a live creature *first*.
  While that locked target is still alive, `FindTraversalTarget` is never called again -- only the
  same target is retried. A scan for something new only happens once the lock is empty (the target
  died/despawned, or the lock timed out).
- New `RaidLeader.AutonomousFlow.Traversal.PullStuckTimeoutMs` (default 12000): if a locked target
  hasn't turned into real combat (`mainTank->IsInCombat()`) within this many ms, the lock is
  dropped, traversal transitions to `Paused` with a chat message naming the target and how long it
  waited, and the leader has to `.raidleader go` again once they've checked on the tank. Measured
  against `state.traversalElapsedMs` (already ticks every real call) via a new
  `traversalTargetLockedAtMs` snapshot, so it's accurate regardless of the retry-throttle cadence.
- Side effect: the existing "3 consecutive pull rejections -> pause" safety net
  (`traversalPullFailures`) now actually means 3 rejections *of the same target* -- previously it
  could have been diluted across whatever different creature the buggy re-scan happened to find
  each retry.
- No Playerbots source touched; entirely inside `RaidLeaderEngine`.
- Still build-unconfirmed (no compiler here) -- scope-depth-checked only. Needs a real
  `docker compose build` + in-game retest, ideally including a deliberate stuck scenario to confirm
  the timeout/pause actually fires and reads clearly in chat.

## v0.3.8 — `.raidleader spectatebot` works for any raid member

User request right after v0.3.7 shipped ("good stuff, also make it work for any character in the
raid"): `SetSpectateProxy` was previously restricted to the caller's own same-account characters.
Now it also accepts anyone currently in the leader's own raid/party group, any account -- checked
with the same `GroupReference` walk `FindMainTankBot`/`IsManagedRaidInCombat` already use
elsewhere in this file, not a new API. Being in the leader's group is its own trust boundary: the
leader can already see, whisper-command, and stand next to that character, so redirecting the
camera to them adds nothing they couldn't already do by walking over and looking. The same-account
offline-alt path (bring online via `.playerbot add`) is unchanged and still the only way to
spectate through a character that isn't already online -- a fellow raid member is always already
online by definition, so that branch never applies to them. No source changes to mod-playerbots;
still just `Player::SetViewpoint` plus a group-membership check inside this module.

## v0.3.7 — live-test fix: Main Tank/leader leash fight; pull drag-back

Live-tested 2026-08-29 right after v0.3.6 shipped. Two real problems surfaced immediately from
`Server.log` and the user's own play-by-play:

- **The route nudge was fighting Playerbots' own follow-the-master pull.** `Server.log` showed
  dozens of repeated `[RaidLeaderRouteProgress] ... state=nudge` lines at the *same* node index,
  minutes apart, while the user watched the Main Tank "run off then run back to me, looping back
  and forth." Root cause: Playerbots keeps every idle bot on its own leash around the human
  "master," reasserted on its own AI tick, and it kept overriding the v0.3.6 nudge's
  `MotionMaster::MovePoint` order before it could complete. It did eventually work by attrition
  (the user confirmed "does eventually make it though, which is interesting"), but on the rare
  retry where the tank actually got far enough ahead, it started scanning/pulling trash alone,
  separated from the rest of the raid (who were still anchored near the stationary leader) --
  "the main tank nearly died on his own," and the user had to manually walk the group up to catch
  it back up.
  - **Fix:** `NudgeMainTankTowardRouteNode` now tethers its target to at most
    `RaidLeader.AutonomousFlow.Traversal.RouteNudgeMaxLeaderDistance` (default 30) yards from the
    **leader's own live position**, recomputed fresh every retry. Inside that radius, nothing
    changes. Beyond it, the target is pulled back along the same line to the tether distance
    instead, so the tank creeps up to the edge of the leash and waits there -- the existing "no
    nearby target" chat advisory is what tells the leader which way to walk so the tether (and the
    tank) can advance again next retry. This keeps the nudge inside Playerbots' own natural pull
    range instead of fighting it, and physically caps how far the tank can get separated from the
    raid. 0 disables the clamp and restores the old unbounded behavior.
- **User request, same test session:** "maybe add function for main tank to bring back to
  player" → refined to "not all the way though, just after grab target move back a little." Added
  `DragMainTankTowardLeader`, called once right after a trash pull is accepted (never for catalog
  boss pulls, which keep their authored positioning): a single `MotionMaster::MovePoint` retreat
  toward the leader's current position, capped at
  `RaidLeader.AutonomousFlow.Traversal.PullDragBackDistance` (default 12) yards, so the fight
  starts a bit closer to the raid instead of exactly wherever the pull happened to be found. This
  is one-shot, not continuous -- Playerbots' own combat AI takes back over as soon as it starts
  actually fighting, same "don't fight the AI for the whole encounter" principle as the route
  nudge.
- No new files, no Playerbots source touched -- both changes are entirely inside
  `RaidLeaderEngine`, using only the same public `MotionMaster`/`Player` APIs already in use since
  v0.3.6.
- Still build-unconfirmed (no compiler in this environment) -- verified only with the project's
  brace/string/comment-aware scope-depth checker. Needs a real `docker compose build` +
  in-game retest.

## v0.3.6 (continued) — `.raidleader spectatebot`, watch through your own alt

Follow-up to the v0.3.4 spectate mode, going back to the user's original ask ("playerbot would
control your character and you have free camera movement"). Checked the actual framework first:
`PlayerbotHolder::AddPlayerBot` in mod-playerbots refuses outright if the target character is
already connected and in world (`if (bot && bot->IsInWorld()) return;`), and the bot it logs in
gets its own separate synthetic `WorldSession` -- so there is no supported way for Playerbots' AI
to take over an already-live human session. That specific ask isn't possible without changing
mod-playerbots itself, which this project deliberately never does (see "no Playerbots source
edits" -- a patched fork would need re-patching every time mod-playerbots updates, and for a
repack meant to be handed off as finished, that's not a maintenance burden worth taking on).

The alternative that gets nearly the same result without touching Playerbots: bring in one of the
leader's own OFFLINE alts as a bot the normal way, let it actually play, and watch through its
eyes.

- `.raidleader spectatebot <character name>` -- if the named character (must be one of the
  caller's own, same-account only) isn't already online, brings it in via the exact same real
  `.playerbot add` path (`PlayerbotMgr::HandlePlayerbotMgrCommand`) `GuildProgressionMgr` already
  reuses, so ownership/security checks are the framework's own, not reinvented here. Login is
  asynchronous -- if it wasn't already online, the command replies asking the leader to run it
  again in a few seconds. Once the character is online and on the same map/instance, the leader's
  camera is redirected to it with `Player::SetViewpoint` -- the real WoW far-sight mechanic (the
  same one `Bind Sight`-type spells use internally, confirmed by reading
  `AuraEffect::HandleBindSight` in the actual core source). `SetSpectate(true)` is applied
  alongside it, reusing the existing immunity/no-participation-required logic.
- The leader's own live character is never moved and never puppeted -- it just stands still,
  immune, wherever it already was. Only the proxy bot's position/actions are real.
- **Crash-prevention, not just cleanup:** `Player::SetViewpoint`'s own source comment warns "must
  immediately set seer back otherwise may crash" if the viewed unit goes away while still being
  watched. New `playerbot_raid_leader_player : PlayerScript` hook (`PLAYERHOOK_ON_LOGOUT`) calls
  `RaidLeaderEngine::OnPlayerLogout` on every logout; if the player logging out is currently
  someone's spectate-proxy target, that leader's viewpoint is detached right there, before the
  `Player` object is destroyed (confirmed from `WorldSession::LogoutPlayer`'s own source: the
  `OnPlayerLogout` script hook fires "before deletion"). Also handled defensively in `Disable()`
  and whenever `.raidleader spectate off` runs.
- `.raidleader status` now shows the currently-watched proxy's name, if any.
- No config added -- this is a per-session command, not a server default. No SQL, no
  mod-playerbots source changes.
- Verified against the actual AzerothCore core source (`PlayerbotMgr.cpp`, `Player.h/.cpp`,
  `SpellAuraEffects.cpp`, `WorldSession.cpp`, `PlayerScript.h`) read directly from the user's own
  checkout -- not guessed -- plus the usual brace/scope check. Still not build-confirmed.

## v0.3.6 — the Main Tank now actually walks the recorded route

Direct follow-up to the user hitting this live: "oh i thought raidleader go the main tank will
follow those positions, its not happening right now" -- v0.3.5 was read-only on purpose (progress
tracking and advisory text only). This version adds real movement, safely:

- Checked `MovementAction::MoveTo` (Playerbots' own pathing primitive) first -- it's `protected`,
  internal to their Action framework, not callable from an external module, and there's no
  whisperable "move to a coordinate" command to reuse the way `.raidleader` already reuses "pull
  my target". So this uses the core engine's own `MotionMaster::MovePoint` directly instead
  (confirmed public via `Unit::GetMotionMaster()`/`MotionMaster.h` read from the user's actual core
  checkout) -- real navmesh/ground-aware pathing, not the raw `NearTeleportTo` removed in the
  v0.3.3 HOTFIX. It cannot put anyone through the floor the way that did, because it routes around
  terrain instead of ignoring it.
- **Only ever moves the Main Tank -- never the human leader.** A live player's movement is
  client-authoritative; forcing it server-side is a different (and separately risky) problem this
  project isn't opening. Bots have no real client, so server-driven movement is exactly how
  Playerbots already moves them for everything else.
- Fires only from the same no-target-stall trigger the old (removed) `AdvanceMainTankForward`
  used -- i.e. only when the Main Tank is otherwise idle with nothing nearby to fight -- rather
  than continuously, specifically so it doesn't fight Playerbots' own AI reasserting movement on
  the same motion slot. Re-issued every retry while still stalled (same destination each time, so
  harmless) so it self-heals if something else overrides it in between.
- Works together with `TickRouteProgress` from v0.3.5: as the Main Tank is nudged toward each
  waypoint and arrives (existing distance check), progress advances to the next node, so repeated
  stalls walk the whole recorded route node by node.
- New config: `RaidLeader.AutonomousFlow.Traversal.RouteNudgeEnabled` (default on; requires
  `RouteAwareness` above also on). Set to 0 to keep v0.3.5's read-only-only behavior.
- `.raidleader version` bumped to report v0.3.6.
- Verified against the actual `MotionMaster.h`/`Unit.h` read from the user's own core checkout
  (not guessed), plus the usual brace/scope check. Still not build-confirmed.

## v0.3.5 — authored route nodes loaded from the user's first real MC recording

RAIDLEADERTESTFINDINGS.md problem 3's real fix, first pass. The user ran the route recorder
(v0.3.3) in Molten Core and dumped it; since `.raidleader route dump` only prints to chat, the
data was pulled from the worldserver log instead (`Server.log`, logger
`module.playerbot.raidleader` -- every `.raidleader route mark` also logs there, unlike `dump`
itself). Result: 32 real walked waypoints from the MC entrance, route key `mc`, map 409. All
points came back as plain `MOVE` nodes with numeric labels ("i labeled them poorly, i just went
with numbers but next time i will label the feature too") -- fine for geometry, no authored
`RALLY`/`BOSS`/`TRASH` markers yet, so this version only does read-only progress tracking and
advisory text with it, not full route-driven pulls.

- New `RaidLeaderRouteNode`/`RaidLeaderRoute` types in `RaidLeaderCatalog.h` (index, type, label,
  x/y/z/o, arrival radius, next-node index) matching the RALLY/MOVE/TRASH/BOSS/INTERACT/WAIT/
  REGROUP/CHECKPOINT/COMPLETE model.
- New `RaidLeaderRouteCatalog.cpp` -- deliberately isolated from both the encounter catalog and
  the traversal/flow engine (same reasoning as the route recorder itself). Contains the captured
  `mc` route data and `GetRaidLeaderRoutes()`/`FindRaidLeaderRouteForMap()`/
  `FindRaidLeaderRouteByKey()`/`RaidLeaderRouteNodeTypeName()`.
- `RaidLeaderEngine::TickRouteProgress()` -- runs every traversal tick (in or out of combat) when
  a route exists for the current map. Tracks which authored node the Main Tank is walking toward
  (`state.routeNodeIndex`) purely via distance checks (`Player::GetDistance(x,y,z)` against each
  node's `arrivalRadius`) and logs `[RaidLeaderRouteProgress]` lines as it advances. Meaningful
  node types (anything but `MOVE`) also get an in-chat call-out; plain `MOVE` breadcrumbs stay
  log-only so a 30+ point route doesn't spam chat. **Read-only -- never moves anyone or anything.**
- The old dead-end "no nearby target, retrying" log line now also tells the leader (once per
  stall, not every retry) which direction the recorded route goes next -- an 8-way compass bearing
  and distance from the Main Tank to the upcoming route node. This is advisory text only, the same
  pattern this project already uses for unsupported positioning (see README "Safety choices");
  it's the first time route data actually changes what Raid Leader tells the user.
- New config: `RaidLeader.AutonomousFlow.Traversal.RouteAwareness` (default on; 0 disables all of
  the above and falls back to pre-v0.3.5 behavior).
- Route progress resets to node 0 on `.raidleader go` (an explicit restart, same spirit as
  resetting the encounter index) but deliberately does NOT reset on pause/wipe/stop
  (`ResetTraversalState`) -- the party's physical position doesn't change on a wipe, so jumping the
  advisory text back to the entrance would just be wrong.
- **What this is not yet:** traversal still finds trash via the existing nearest-hostile scan
  around the Main Tank, not by walking the route node-by-node, and nothing here drives any bot or
  player movement -- that's still explicitly deferred pending a ground-validated or
  `MotionMaster`-based approach (see the v0.3.3 HOTFIX entry). A second in-game recording with real
  `RALLY`/`BOSS`/`TRASH` marks (not just numbered `MOVE` points) is the natural next step once the
  user is ready to re-walk MC.
- Verified via a brace/string/comment-aware scope-depth check (no compiler available here) — not
  yet build-confirmed.

## v0.3.4 — `.raidleader spectate` observe-only mode

Requested right after the route recorder, while the user was rebuilding/retesting the v0.3.3
teleport hotfix: a way to watch an autonomous run without being expected to actively tank/heal/DPS
or keep the boss targeted, without reintroducing any position-changing mechanism — the v0.3.3
fall-through-floor incident (see below) is the standing reason any future Raid Leader movement code
needs ground-height validation or `MotionMaster`, so spectate was designed with **zero movement or
teleport component** from the start.

- `.raidleader spectate [on|off]` — toggles observe-only mode for the calling leader (no argument
  flips current state). Requires `.raidleader on` first (spectate lives in the per-leader runtime
  state).
- While spectating, the leader is set damage-immune and untargetable
  (`UNIT_FLAG_NON_ATTACKABLE`/`UNIT_FLAG_IMMUNE_TO_PC`/`UNIT_FLAG_IMMUNE_TO_NPC`) and the autonomous
  flow's readiness/pull checks stop requiring the leader to be alive/out-of-combat, to have the
  boss selected, to pass `IsValidAttackTarget`, or to meet the health threshold. The boss-liveness
  check and all managed-bot readiness checks are unchanged — only the leader's own participation is
  relaxed.
- `.raidleader off` (and disconnect) now clears the spectate flags as a safety net, so a leader can
  never get stuck damage-immune/untargetable outside of an active Raid Leader session.
- `.raidleader status` now reports `spectate=ON|off`.
- `.raidleader version` bumped to report v0.3.4.
- No config added — this is a per-session command toggle, not a server default.
- Verified via a brace/string/comment-aware scope-depth check (no compiler available here) — not
  yet build-confirmed.

## v0.3.3 (continued) — route recorder for capturing real MC waypoints

Directly unblocks RAIDLEADERTESTFINDINGS.md problem 3's real fix (authored per-raid route
nodes), asked for right after the teleport hotfix above: `.raidleader route <sub>` lets a GM walk
a raid's actual path in-game and capture GPS-style waypoints as they go, instead of guessing
coordinates. Deliberately a standalone dev/authoring tool, NOT part of `RaidLeaderEngine` (the
runtime engine this same version just hotfixed) — zero shared code, zero risk to the traversal
logic.

- `.raidleader route start <key>` — begins a new in-memory recording tagged with a route key
  (e.g. `mc`).
- `.raidleader route type <NODETYPE>` — sets the type used by marks that follow (default `MOVE`).
  Recommended values match the planned node model from the findings doc: `RALLY`, `MOVE`,
  `TRASH`, `BOSS`, `INTERACT`, `WAIT`, `REGROUP`, `CHECKPOINT`, `COMPLETE`.
- `.raidleader route mark [label]` — captures the player's exact current position/orientation/
  map/zone as the next point, printed immediately to chat as a `[RaidLeaderRoute] key=... index=...
  type=... label=... x=... y=... z=... o=... map=... zone=...` line (and mirrored to the
  worldserver log under `module.playerbot.raidleader`) so it's copyable right away.
- `.raidleader route undo` — removes the last mark (misclick recovery).
- `.raidleader route list` — prints every captured point so far.
- `.raidleader route dump` — reprints the whole recording as ready-to-paste `[RaidLeaderRoute]`
  lines in one block.
- `.raidleader route cancel` — discards the current recording.
- Output is intentionally just structured chat/log lines, not a file this module writes anywhere
  — turning captured points into real `RaidLeaderCatalog` route-node data is a separate step once
  a route has been walked and dumped.

## v0.3.3 — HOTFIX: removed the teleport-based MT/leader anchor entirely

Same-day follow-up to v0.3.2, from live-testing `.raidleader go` from the raid entrance (not
mid-instance like the MC bridge test that produced v0.3.2). Result: the human leader fell through
the floor, and the Main Tank appeared to "warp around."

- **Root cause:** both `AdvanceLeaderToMainTank` (existed since v0.3.0, made to fire far more
  often by v0.3.2's own fix for the MT yo-yo) and `AdvanceMainTankForward` (new in v0.3.2, the
  no-target stop-gap) used a raw `Player::NearTeleportTo` with **no ground-height or collision
  validation of the destination point** — the code offsets X/Y a few yards from an anchor but
  reuses that anchor's own Z verbatim. That is simply wrong wherever the terrain isn't flat
  (ramps, stairs, uneven ground — exactly what a raid entrance usually is), and v0.3.2 made the
  leader-anchor teleport fire on essentially every tick instead of once per pack, which is almost
  certainly what turned an occasional bad teleport into a constant, visible problem.
- **Fix: both functions are now hard no-ops**, regardless of their config values. This is not a
  re-tuning or a re-gating — the actual `NearTeleportTo` calls have been removed from the code
  entirely. `RaidLeader.AutonomousFlow.Traversal.AdvanceLeaderToMainTank`,
  `...LeaderAnchorDistance`, `...NoTargetAdvanceAfter`, and `...AdvanceStepDistance` currently do
  nothing; conf.dist defaults changed to off/0 to match, though the safety here comes from the
  code no-op, not the config — an existing `.conf` that still has these set to their old v0.3.2
  values is equally safe.
- **Consequence: the MT yo-yo (problem 1) is UNFIXED again.** v0.3.2's fix for it was exactly the
  mechanism just removed. It needs a real, non-teleport approach before being reintroduced — at
  minimum a ground-height check (e.g. against `Map::GetHeight()`) before moving anyone, and
  ideally a `MotionMaster`-driven walk instead of a teleport at all. The no-target-advance
  stop-gap (problem 2/3) is similarly gone; `state=no-target` logging (also from v0.3.2) is
  unaffected and still works.
- `.raidleader version` bumped to report v0.3.3.
- Verified via a brace/string/comment-aware scope-depth check (no compiler available here) — not
  yet build-confirmed.

## v0.3.2 — live MC test fixes (from RAIDLEADERTESTFINDINGS.md)

Written from a real `.raidleader go` test run in Molten Core, diagnosed and written up by the
user (with outside help) as three concrete problems. Fixes problems 1 and 2 in full; problem 3
gets a bounded stop-gap, not the real fix (that needs authored per-raid route nodes — see TODO).

- **Problem 1 — Main Tank yo-yos back to the player after every pack.** `AdvanceLeaderToMainTank`
  used to only fire once, after the full `Traversal.CombatQuietMs` grace window had already
  elapsed. In that gap, Playerbots' own idle follow-the-leader behavior already started pulling
  the tank back toward wherever the leader was left standing (often the previous pack, well
  behind) — so by the time the leader was finally advanced, the tank had already walked backward,
  reading as a yo-yo every single pack. Now the leader is anchored to the Main Tank on every
  out-of-combat traversal tick, not just once after combat goes quiet, so the bot's own follow
  behavior never has anywhere meaningful to pull it back to.
- **"Restored on pause/stop/wipe/complete"**: all traversal latch state (`traversalCombatSeen`,
  the no-target streak, retry timers, pull-failure counters) is now explicitly reset via a single
  `ResetTraversalState()` helper on every transition into `Paused`, `Watching`, or `Recovery` —
  covering `.raidleader off`/disconnect (stop), any pause, `EnterFlowRecovery` (wipe), and
  raid-flow-complete (which routes through Paused) alike. Previously only `.raidleader go` reset
  this state, so a stale mid-quiet-window latch could leak into the next cycle.
- **Problem 2 — traversal silently stops (the MC bridge case).** `FindTraversalTarget` returning
  nothing used to only log at `RaidLeader.Debug = 1`, and otherwise just quietly armed a retry
  timer — which is exactly why the original test run looked like a hang instead of a diagnosable
  state. It now always logs an explicit `state=no-target` line (scan radius, retry delay, and a
  consecutive-streak counter) regardless of the debug flag.
- **Problem 3 (partial, stop-gap only) — no-target → advance.** After
  `RaidLeader.AutonomousFlow.Traversal.NoTargetAdvanceAfter` (default 3) consecutive empty scans,
  the Main Tank is nudged `Traversal.AdvanceStepDistance` yards (default 15) along its current
  facing and the leader is re-anchored to it, then the next tick rescans from the new spot. This
  is deliberately not real pathing — no line-of-sight or ledge/hazard awareness — so it's bounded
  and can be disabled (`NoTargetAdvanceAfter = 0`) to fall back to logging-only retries. The
  user's own framing of the real fix stands: "the route tells Raid Leader where to go, the
  crawler tells it what to fight along the way, Playerbots tells each character how to fight it."
  Authored per-raid route nodes (problem 3's actual fix, and the same node model
  `UNDERBELLYOFNORTHRENDDESIGN.md` already assumes) are still open — see TODO.
- New config: `RaidLeader.AutonomousFlow.Traversal.NoTargetAdvanceAfter`,
  `RaidLeader.AutonomousFlow.Traversal.AdvanceStepDistance`.
- `.raidleader version` bumped to report v0.3.2.
- Verified via a brace/string/comment-aware scope-depth check (no compiler available here) — not
  yet build-confirmed against a real `docker compose build`.

## v0.3.1

- Fixed the v0.3.0 Docker compile failure in `RaidLeaderEngine::FindTraversalTarget`.
  `Creature::SelectNearestTarget()` only exists on `Creature` in AzerothCore, but the traversal
  scan anchor (`mainTank`) is a `Player*`, so it does not have that member function.
  Replaced it with a module-local `NearestHostileUnitToAnchorCheck` functor (mirroring
  `Acore::NearestHostileUnitCheck`, but parameterized on a `Unit*` anchor instead of being
  hard-typed to `Creature const*`) driven through `Acore::UnitLastSearcher` + `Cell::VisitObjects`,
  the same primitives `Creature::SelectNearestTarget()` itself uses internally.
- No behavior change intended: nearest-hostile selection, range, and attack-validity semantics
  are the same as the v0.3.0 design, just implemented against APIs that actually exist on `Player`.
- Verified against the upstream `mod-playerbots` and `azerothcore-wotlk` headers (not guessed);
  still needs a real `docker compose build ac-worldserver` run to confirm no further errors follow
  in the same translation unit.

## v0.2.0

- Added `.raidleader go`.
- `.raidleader on` is now the safe coordinator/watch boundary.
- Added per-session autonomous-run authorization.
- Autonomous flow defaults ON, but requires GO.
- GO validates raid leadership and supported raid map.
- GO resets the route sequence to encounter index 0.
- Status reports `run=GO|idle`.
- Docs now distinguish encounter automation from the remaining traversal layer.


## v0.3.0

- Added experimental autonomous trash traversal after `.raidleader go`.
- Main Tank is used as the moving hostile-scan anchor.
- Generic trash is selected as the human leader target and pulled via the existing `pull my target` action.
- Catalog bosses are handed back to the existing encounter engine.
- After combat goes quiet, the leader can optionally be advanced to the Main Tank to keep the raid anchor moving.
- Added traversal scan radius, quiet window, retry, and leader-anchor configuration.
- Added explicit traversal logging under `[RaidLeaderTraverse]`.

## v0.4.20 Cyclops test

- Added a bounded stale-route-node escape watchdog for dense authored traversal breadcrumbs.
- After 20 no-target scans without meaningful distance improvement, ordinary Move/Trash/Rally/Regroup/Wait nodes may advance to their authored next node. Semantic Boss/Risk/Interact/Checkpoint/Complete nodes are never auto-skipped.
- Added an internal boss movement-ownership guard so autonomous traversal cannot issue strategic movement while an encounter profile is active; Playerbots remains authoritative for tactical boss positioning.
- Preserves v0.4.19 Risk controlled approach, v0.4.18 cohesion, and casualty continuity.

## v0.4.19 Cyclops test
- Restored additive `RaidLeaderRouteNodeType::Risk`.
- Marked MC route node 62 as `Risk` for the live-tested Flame Imp room approach.
- Added functional Risk traversal policy: targets beyond 30 yd are not pulled; MT advances in 8 yd navmesh-aware steps toward the authored Risk node and rescans.
- Existing v0.4.18 cohesion gate runs before Risk movement; v0.4.17 casualty continuity remains intact.
## v0.5.0 - Simplified tank-led controller

- Safe isolated trash now uses direct engagement instead of Playerbots' pull strategy, avoiding
  its intentional return-to-saved-pull-position movement. Crowded/no-LOS targets retain isolation pulls.
- Guild Progression's persistent MainTank is preferred; a live tank is explicitly promoted when it dies.
- Travel and hostile scanning are anchored to the Main Tank and authored route direction.
- Follower glide is replaced by stable tank/melee/healer/ranged formation bands in the simplified path.
- Legacy cohesion, Risk, adaptive retreat, forced casualty teleport and route force-through loops are bypassed.
- Once combat begins, Raid Leader issues no movement or combat commands; Playerbots owns the fight.
