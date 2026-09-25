# Playerbot Raid Leader

`mod-playerbot-raid-leader` is an AzerothCore 3.3.5a module for **mod-playerbots** that adds a human-style raid-coordination layer on top of Playerbots' existing raid encounter AI.

The design rule is simple:

> **Playerbots owns combat intelligence. Raid Leader owns raid intelligence.**

Raid Leader does **not** replace the existing boss strategies. It recognizes supported encounters, tells the human leader what Playerbots already handles, fills documented command/coordination gaps, and restores temporary strategies after the encounter.

## Current project status

**v0.5.11 (Razorgore escort, egg progress, and wipe recovery; awaiting live validation).** The first
Orb controller now advances with the Main Tank, which engages the orb protectors through Playerbots
before the interaction. Successful casts move between untouched eggs instead of repeatedly hitting
one activated egg, and genuine progress refreshes the activation safety timer. A death count of 50%
or more is treated as a wipe: progression holds while the roster is revived at the current route
gate and the original Guild Progression main tank is restored.
Vaelastrasz's friendly pre-fight form is also acquired directly at its authored route gate; the
Main Tank performs the mandatory dialogue with confirmation and bounded retry, then the raid holds
formation through the core-scripted introduction before Playerbots receives combat control.

**v0.5.8 (raid-clear looting countdown).** A successful acknowledged Guild Progression raid clear
announces completion, records progression credit, and leaves 60 seconds for looting. Notices appear
at 30 and 10 seconds and from 5 through 1; Guild Progression then safely releases only the managed
roster bots. Standalone Raid Leader groups are never auto-dismissed.

**v0.5.7 (incidental-aggro diversion).** If the Main Tank is approaching one unengaged target when
a different creature establishes real aggro, Raid Leader cancels the obsolete movement, discards
that target, and assigns the tank once to the live threat. It then yields the fight to Playerbots.
A successful intended pull with linked adds is not misclassified as a diversion.

**v0.5.6 (Geddon accidental-pickup fallback).** If roaming Baron Geddon reaches the raid and starts
combat before the planned pull, the Main Tank takes him and is briefly directed 30 yards back over
recorded safe ground. The bounded fallback ends on arrival or after 12 seconds, then Playerbots
again owns all combat movement. Other bosses do not use this exception unless catalogued for it.

**v0.5.5 (Main Tank starts Ragnaros).** At Molten Core's final boss gate, the Main Tank now speaks
to the defeated friendly Majordomo after the raid forms. Raid Leader holds formation through the
summon dialogue, then Ragnaros's own script starts combat and Playerbots takes full control.

**v0.5.4 (unresolved boss route gates).** Route recovery can no longer jump across the expected
boss when combat carries the Main Tank closer to later breadcrumbs. Boss sub-goals now physically
hold the route until that encounter is completed, fixing the observed Shazzrah-to-Sulfuron skip.

**v0.5.3 (Blackwing Lair scripted starts).** The formed raid now autonomously handles Razorgore's
Orb of Domination and egg phase, then yields Phase 2 to Playerbots. After pre-boss formation, the
Main Tank selects Vaelastrasz's opening dialogue and Raid Leader yields when combat begins. Both
mechanics run through a bounded activation phase; all other combat movement remains Playerbots-owned.

**v0.5.2 (boss staging formation and scripted victory detection).** Boss readiness now waits for the
raid to settle into its Main Tank-relative formation before engagement. Manual/scripted starts form
first and then hold ready; combat still yields movement and fighting to Playerbots immediately.
Instance-script completion is accepted as victory even when the boss remains alive, so Majordomo's
scripted surrender advances the Molten Core flow and the friendly NPC is not reacquired afterward.

**v0.5.1 (safe tank restoration and resilient boss pulls).** When the Guild Progression-assigned
Main Tank returns from death, a temporary replacement keeps ownership until combat is quiet and the
original tank has physically rejoined the raid; durable ownership then returns to the original.
A declined boss-pull command is re-evaluated through the normal readiness window up to three times
instead of pausing the route on the first refusal. Detailed pull-rejection reasons are logged.

**v0.5.0 (simplified raid ownership and progression handoff).** Guild Progression now prepares an
acknowledged, exact 40-player raid against a canonical content key before Raid Leader may start a
managed-guild run. The Main Tank is the physical travel leader; if that tank dies, the old Main Tank
flag is cleared and a living replacement inherits leadership immediately. Travel is divided into
named area/boss sub-goals, while target scanning and pull choice remain travel decisions. Once combat
begins, movement and combat belong to Playerbots. Legacy follower-glide, cohesion, Risk, adaptive
pulling, casualty reintegration, and route-watchdog force-through behavior remain disabled in the
simplified flow. Molten Core (`mc`) is the first fully mapped sub-goal flow; Blackwing Lair (`bwl`)
has its boss sequence ready for route data.

Raid Leader v0.5 has one raid-size contract: `GO` requires an exact 40-player raid for every flow,
including standalone runs. Content keys contain no normal/heroic or 10/25 variant.

**v0.4.10 (traversal) — pauses now hold the raid together in place instead of releasing it to native
follow-the-human.** Same retest as v0.4.9 below, written up before v0.4.9 itself had even been picked
up by a rebuild. After v0.4.9 was documented, the user cut straight to the real, general root cause:
"i think the issue is the playerbot running back to player that just splits group up, if we fix this,
we wont need to fix that" — "that" being the separately-requested "detect a scattered raid and
regroup it" feature noted under v0.4.9 below. Confirmed from source: `ResetTraversalState` is called
on *every* transition into Paused/Watching/Recovery (stop, pause, wipe/recovery, raid-complete alike),
not just the v0.4.9 encounter-mismatch case — it unconditionally restored mod-playerbots' own native
follow-the-master strategy for the Main Tank and every follower, regardless of pause reason or how far
away a spectating leader physically was. Native follow isn't route- or trail-aware the way this
module's own follower-glide is, so releasing dozens of bots to it at once from deep inside an instance
sent each one on its own uncoordinated, individually-timed walk back toward the leader — through
walls, through hazards (lava included), arriving at wildly different times. That's what "splits the
group up," on any pause at all, which is why it kept recurring across multiple different-looking
reports this session. Fix: `ResetTraversalState` now takes a `holdInPlace` flag; `TransitionFlow`
computes it true whenever the leader is spectating and the pause reason isn't the genuine
"session-disabled" case (`.raidleader off` / disconnect). When true, the raid is held in place with
the same real `+stay` strategy `MainTankDownStay` (v0.4.8) already proved works for this, instead of
ever releasing native follow — so the raid never scatters to begin with, and the separately-requested
regroup-detection feature becomes unnecessary rather than needing its own design/build. `Go()`'s own
call site is unchanged (starts fresh movement immediately, so there's no window for the old behavior
to matter). Non-spectating play is completely unchanged. Build-unconfirmed, not yet re-tested live —
needs a rebuild alongside v0.3.9 and v0.4.9, neither of which has been picked up by a rebuild yet
either.

**v0.4.9 (autonomous flow) — `Go()` no longer forgets bosses this instance already killed.**
Live-test finding on the first successful rebuild this session (v0.3.9's guild-progression
compile-error fix): "bugged expected lucifron but we at magmadar." `Server.log` confirmed
`reason=unexpected-encounter detail=expected=Lucifron` firing against a real Magmadar pull,
immediately followed by `state=follow-restored`. Root cause: Lucifron was already dead THIS SAME
instance/lockout (an earlier retest's confirmed kill), but `Go()` unconditionally reset
`expectedEncounterIndex` to 0 on every `.raidleader go`, with no memory of which encounters were
already cleared — so the flow paused in surprise at the raid's real next fight. The follow-restore
every pause reason triggers then sent the whole raid on a straight-line walk back toward the
spectating leader's far-away position — very likely the cause of two more reports from the same
test, "now we run towards player through wall" and "in lava again, not sure coz trash was cleared
already." Fixed at the source: a new per-instance `defeatedEncounterKeys` set (survives `Go()`'s own
full state reset, gated by instance id) records real kills; `Go()` now skips `expectedEncounterIndex`
forward past already-dead encounters for the current instance, and the flow's own mismatch check got
a matching defense-in-depth fallback — only ever fast-forwards past a run of CONFIRMED kills, nothing
else. Build-unconfirmed, not yet re-tested live (the user stopped the test session before a rebuild
could pick this up). Also new from this test: a way to detect a scattered/post-wipe raid and bring it
back together ("not sure if we can detect but we need to be able to regroup") — **resolved by v0.4.10
above, not built as its own feature**; see that entry.

**v0.4.8 (traversal) — a dead Main Tank now pauses movement and waits for it specifically, instead
of a silent handoff.** Same session as v0.4.7 below, from the same retest that also produced the
raid's first confirmed automated boss kill (Lucifron, via `.raidleader spectatebot`). Live-test
reports: "wipe again looks like MT ran off lookin at mini map," then "they left the main tank dead"
— confirmed still true a full boss pull later. A `Server.log` pull separately showed the same tank
stuck oscillating near a Rally-type route node for 8+ ticks straight, ~80 yards short of it, before
eventually dying there. Root cause: the existing "no live Main Tank" handling only reacts when
NOBODY is flagged Main Tank at all — if a different bot gets flagged the instant the original dies
(mod-playerbots' own tank-role handling, or a backup), traversal silently keeps going with the
replacement, leaving the bot the run was built around dead and never revived. Fixed per the user's
own stated design: the bot traversal is actively using each tick is now tracked by GUID, checked for
death BEFORE `FindMainTankBot`'s own fresh-every-tick resolution can paper over it. The moment it
dies: movement pauses, a real Playerbots `+stay` strategy holds the rest of the raid in place
(`MainTankDownStay`, default on — the same strategy a player's own raid-chat "stay" already toggles,
not a new mechanism), and no revival is forced or scripted — left entirely to mod-playerbots' own
natural corpse-run/self-res/ally-res behavior. Once that same bot is confirmed alive again, a grace
delay (`MainTankDownResumeDelayMs`, default 5000ms) runs before movement actually resumes. A bounded
fallback (`MainTankDownTimeoutMs`, default 300000ms) gives up waiting for that exact bot after a
while rather than blocking forever. New `MainTankDownGate` (default on) turns the whole mechanism
off. Separately investigated, not changed: a report that "return to player" pathing looks like
warping/teleporting — checked `TickTraversalFollowerGlide` and confirmed it's already real
`MotionMaster` pathing, not a teleport, so this likely isn't this module's code; needs more detail on
the next occurrence. Compiled and ran a full live session this session (2026-08-30) alongside
v0.4.9's fix — the Main Tank never actually died during that run, so this mechanism specifically is
still unexercised.

**v0.4.7 (traversal) — a Main Tank identity change mid-run no longer leaves the new tank
unsuppressed.** Found on the very next retest right after v0.4.6 shipped: "main tank has gone
running off in distance" right after a `state=pack-clear` log line. v0.4.6's own new
`[RaidLeaderTrail]` debug logging caught it directly — `followSuppressed=true` for the whole time
Dorcal was the Main Tank, then `followSuppressed=false` for every single point once Satillan took
over (Dorcal presumably died and the Main Tank role moved to another bot). Confirmed from source:
`SetMainTankFollowSuppressed` was only ever called from inside the "no pull target found, nudge
toward the next route node" branch — so a freshly-resolved different tank never got its own follow
suppressed until the next tick that happened to find no pull target, which can be indefinitely if a
target stays locked or in range. An unsuppressed tank fights RaidLeader's own movement with its own
normal follow-the-human Playerbots strategy firing every AI tick — the same bug class v0.4.4 fixed
for the original tank, reachable again through a tank handoff v0.4.4 never accounted for. Fix: the
suppress call now also runs unconditionally at the very top of `TickAutonomousTraversal`, the instant
the current Main Tank is resolved each tick, instead of only lazily inside the no-target nudge
branch. `SetMainTankFollowSuppressed` was already idempotent for the same bot and already migrated
correctly on an identity change (restores the old tank's follow before suppressing the new one), so
this is a minimal, low-risk change — call the existing, already-correct function earlier and
unconditionally, not a new mechanism. **Live-tested this session and confirmed working**: a fresh
`Server.log` pull during a genuine Dorcal→Satillan handoff window showed `followSuppressed=true`
consistently for the current tank throughout, no stuck/pause/re-handoff events.

**v0.4.6 (traversal) — stuck trash targets no longer restore Main Tank follow or pause the flow.**
Same session as v0.4.5 below. The user tested and debugged live with ChatGPT while offline and
handed back a written debug handoff: the Main Tank was still returning all the way to the human
leader mid-run, and a run paused after a locked Lava Annihilator never reached combat —
`state=stuck` → `state=follow-restored` → the flow transitioning to paused with
`reason=traversal-target-stuck`, alongside a follower-glide log whose target coordinates the user
confirmed were the human leader Asde's own position. Confirmed from source before fixing: the
pull-stuck-timeout branch really did restore the Main Tank's normal Playerbots "follow" (whose
master is the human) and pause the whole flow, on nothing more than one trash mob failing to enter
combat in time — exactly backwards for the "zero further human input" architecture, and the likely
mechanism behind the tank walking itself back to the leader. Fix: that branch no longer restores
follow or pauses. It drops the abandoned target, tells the raid it's moving on automatically, and
falls through to the normal retry/rescan path with follow still suppressed throughout. New
`RaidLeader.AutonomousFlow.Traversal.StuckCooldownMs` (30000ms default) puts the abandoned target's
GUID on a cooldown so the very next scan can't immediately re-lock the same unreachable/bugged mob
and time out again in an identical loop. Also added optional `[RaidLeaderTrail]` debug logging
(`RaidLeader.Debug = 1`) reporting each recorded trail point's distance from the leader and whether
follow is suppressed, per the handoff's own instrumentation request. Every other pause condition
(raid-flow-complete, unexpected-encounter, pull-rejected, ready/pull timeouts, recovery-timeout) is
unchanged — only the one recoverable-by-design stuck-target path was fixed. Build-unconfirmed, not
yet re-tested live.

**v0.4.5 (traversal) — gradual/slow-clear pacing between trash pulls, plus the no-Main-Tank chat
spam fix.** Live-testing v0.4.4, the user got much further into MC ("made it far") but the raid then
wiped — screenshots showed four managed bots dead and `[Raid Leader] Traversal waiting: no live
same-instance Main Tank bot.` spammed dozens of times in raid chat. Two separate bugs. First:
nothing in `TickAutonomousTraversal` gated the next pull on the raid's health/mana — only the
~2.5s combat-quiet timer — so a raid still beat up from the last pack could get chain-pulled
straight into another one; the boss-encounter GO flow always had `ReadyMinHealthPct`/
`ReadyMinManaPct` guards, trash traversal never did. Fix: new `RaidLeader.AutonomousFlow.Traversal.
RequireRecovery` (default on) holds the next pull until every alive, same-instance managed bot
clears `RecoveryMinHealthPct`/`RecoveryMinManaPct` (80/50 default), plus a flat `RecoveryExtraMs`
pacing floor (4000ms default) — the actual "how gradual" dial. Dead bots are excluded from the
check rather than treated as a failure, so one bot on a corpse run can't block this forever; this
paces the raid that's still standing, it does not implement full wipe recovery (release/res/reform
is still on the player). Second: the "no live Main Tank" chat notice reused the same field as both
a "told them already" flag and a retry delay, but that field gets reset every ~2s by the exact cycle
it was meant to gate — so it was never actually throttled, it just resembled it in shorter test
runs. Fixed with a dedicated one-shot notify flag, cleared the moment a Main Tank is found again.
Build-unconfirmed, not yet re-tested live.

**v0.4.4 (traversal) — Main Tank no longer walks back to the leader after every pull (the real
"hard reset" loop fix).** Live-testing v0.4.3 immediately below, the same session, surfaced a
bigger bug: "we run back than back to main tank than back to player its a loop" / "hard reset" /
"getting ahead now so its working just a call back keeps happening" / "we get far than yep hard
reset" / "runnin back now" — and the route-progress log backed it up: the logged distance from the
Main Tank to the next route waypoint climbed tick over tick (`SW ~66yd` → `SW ~89yd`) instead of
shrinking. Root cause: `v0.4.0-phase2-hotfix1` scoped the Main Tank's own follow-restore to
`mainTank->IsInCombat()` — a real fix for the OLD unscoped v0.3.10 bug, but still wrong in a
smaller way. "follow" is a `BOT_STATE_NON_COMBAT` strategy (confirmed from source during v0.3.10's
own research), so un-suppressing it *while* the tank is fighting has no visible effect until the
fight ends — at which point the tank immediately starts walking back toward the leader's live
position, before the next traversal retry cycle (~2s) re-suppresses follow and issues a fresh
forward nudge. Because `v0.4.0-phase1` (earlier the same day) removed the old leader-distance
clamp specifically so the tank could path the FULL unclamped distance to a route node, this
post-combat follow window now drags it the FULL unclamped distance back toward the leader after
every single pull — not the small nearby correction it would have been under the clamped model
this predates. That round trip (forward nudge → pull → combat ends → walk all the way back to the
leader → next retry nudges forward again) is the reported loop. Fix: the Main Tank's own "follow"
is no longer restored in the raid-combat-detected path at all — Phase 2's whole architecture
already has the raid trailing the tank, not the tank returning to the raid, so there's no remaining
reason for it to walk back mid-traversal. Follow is still restored for real on genuine session end
(pause/stop/wipe/complete). Followers get the matching, correctly-scoped fix: the old blanket
`RestoreAllFollowerGlideFollow` call (restoring every suppressed follower's follow the instant ANY
managed bot entered combat — the identical over-broad trigger hotfix1 diagnosed for the tank, just
never patched here) is replaced with `RestoreCombatFollowerGlideFollow`, which only restores a
follower that is ITSELF in combat. Also likely explains a separate "coords are messed" observation
from the same session — the "next waypoint" distance looking wrong is consistent with the tank
having actually been dragged backward by this bug, not with the recorded route data being bad, but
that needs confirming on the next live test rather than assumed. Build-unconfirmed,
scope-depth-checked only, not yet re-tested live.

**v0.4.3 (traversal) — pull-target selection now biases toward the route's forward direction.**
Live-test finding right after re-recording MC with v0.4.1/v0.4.2: "if u see we hit alot of routes
before makin it anywhere" — a burst of "reached RALLY"/"reached TRASH" chat lines with no real
forward progress behind them. Confirmed from source before writing anything: `TickRouteProgress` is
pure narration — it only announces whichever route node the Main Tank's own movement happens to pass
within `arrivalRadius` of, it never steers a pull or any movement. Meanwhile `FindTraversalTarget`
(the function that actually decides what gets pulled next) had zero notion of route order at all —
it always grabbed whichever hostile was simply nearest to the tank's current, possibly-stopped
position. So route-progress chat lines were firing as an incidental side effect of nearest-hostile
pulls wandering near recorded points, not because the raid was actually advancing along the route —
it could zigzag to a side pack or backtrack across the dense, 5-yard-auto-sampled route while still
"reaching" a string of nodes in quick succession. Fix: `FindTraversalTarget` now computes a point
some distance ahead along the authored route (new `ComputeRouteLookaheadAnchor` helper, walks the
route's own point-to-point distances rather than a fixed node count, default 60 yards via
`RaidLeader.AutonomousFlow.Traversal.RouteAnchorLookaheadDistance`) and prefers whichever in-range,
valid-attack-target hostile is closest to that point over whichever is simply closest to the tank —
same scan radius and eligibility gates as before, so this can never pull something the plain
nearest-hostile scan wouldn't also have pulled, it only re-ranks which of those eligible candidates
wins. Falls back to the original plain nearest-hostile scan when there's no authored route for the
map, route awareness/lookahead is off, or nothing route-relevant is in range. Does not change
route-progress narration itself, catalog boss handling, or pull retry/timeout/drag-back behavior —
only which target gets selected in the first place. Build-unconfirmed, scope-depth-checked only, not
yet re-tested live.

**v0.4.2 (route data) — real 608-point Molten Core route replaces the original 32-point one.** User
re-recorded the whole instance with the v0.4.1 auto-sampling recorder (real RALLY/TRASH type
switching along the way, 10 manual `BOSS` marks at each boss room) and asked whether more could be
done with the data than just transcribing points. Verified from the worldserver log: 608 points,
continuous index 0-607, no gaps or duplicates, no distance jump over 25 yards between consecutive
points (rules out teleport/skip artifacts), consistently map 409 / zone 2717 throughout — a clean
recording. Unlike the original v0.3.5 route (32 hand-marked points, all flattened to `Move`), this
one keeps the real recorded node types: 318 `Trash`, 287 `Rally`, 3 `Move`. RaidLeaderEngine doesn't
branch its own behavior on node type yet (still read-only progress tracking / advisory text), but
this closes the data gap — the type-aware traversal work that could address the "going wrong way,
may need to prioritize our traverse system over nearby trash" live-test finding now has real data to
work from instead of nothing. The 10 `BOSS`-marked points (the count matches Molten Core's real
10-boss roster exactly) are promoted to `RaidLeaderRouteNodeType::Boss` and labeled "Boss 1" through
"Boss 10" in walked order — deliberately not matched to real boss names, since guessing which walked
index is which boss from coordinates alone isn't something to do without confirming it; that's left
for editing in place once confirmed in-game. Build-unconfirmed, scope-depth-checked only, not yet
used live.

**v0.4.1 (route recorder dev tool) — auto-sampling for `.raidleader route`.** User question: "any
better way to do the route recording other than manual entry for everything?" Recording a route
previously meant walking to every waypoint and typing `.raidleader route mark [label]` by hand for
each one. Added `.raidleader route auto on [spacingYards]` (default 5) / `.raidleader route auto
off`: while on, a new `TickRouteRecorderAutoSampling` tick (called from
`playerbot_raid_leader_world::OnUpdate`) appends an unlabeled point of the current
`.raidleader route type` whenever the recording player has moved at least `spacingYards` from the
last captured point — the same breadcrumb-trail idea `RaidLeaderEngine`'s own Phase 2
`RecordTraversalTrailPoint` uses for live traversal, applied here to the recorder instead. Manual
`.raidleader route mark [label]` still works any time (for a boss, a rally point, anything worth
labeling precisely) and re-syncs the auto-sampling anchor so the next auto point measures from the
manual mark's real position. Dev-tool-only change — touches only the recorder in
`cs_playerbot_raid_leader.cpp`, no changes to `RaidLeaderEngine.cpp` or any live raid/travel/combat
code, kept deliberately isolated since the user was mid-live-test of the traversal engine this
session; does not bump the `.raidleader version` runtime number below. Build-unconfirmed,
scope-depth-checked only, not yet used live.

**v0.4.0-phase2-hotfix3 — follower glide now respects a manual "stay".** Live-test finding from the
same session as hotfix2: "i attempted stay command in raid chat and it worked but than they all came
back to me." Root cause: `TickTraversalFollowerGlide` issues a raw `MotionMaster::MovePoint` every
tick for every non-arrived, non-combat follower, with no check for whether that bot is under a
manual override -- unlike mod-playerbots' own `FollowAction`, which checks `HasStrategy("stay", ...)`
before ever moving a bot. A raid-chat "stay" toggles that same real, pre-existing strategy and briefly
worked, exactly as reported, but the very next glide tick had no idea and dragged the bot back onto
the trail. Fix: a follower with `HasStrategy("stay", BOT_STATE_NON_COMBAT)` is now skipped entirely by
the glide loop -- no movement issued, and any existing follow-suppression is left as-is rather than
restored (restoring "+follow" would fight the stay through a different mechanism). Scoped to the
follower-glide path the report described ("they all came back to me" -- the raid pack); the Main
Tank's own movement (route nudges, pull drag-back) was not part of this report and is unchanged.
Build-unconfirmed, scope-depth-checked only, not yet re-tested live.

**v0.4.0-phase2-hotfix2 — pull drag-back no longer fights spectate-mode travel.** Hotfix1 (below)
shipped and the user rebuilt, restarted, and retested -- but reported the same-looking symptom again:
"tank seems to pull and run back... yep still happening reset to player." Different root cause, not a
sign hotfix1 failed: `DragMainTankTowardLeader` (v0.3.7) tugs the Main Tank 12 yards toward the
leader's current position, unconditionally, right after every accepted trash pull. Built and tuned
back when the (now-removed) `RouteNudgeMaxLeaderDistance` clamp kept the tank within 30 yards of the
leader, so 12 yards was a small correction -- Phase 1 removed that clamp, but this call was never
revisited, so on a spectate run with the leader stationary far behind, every single pull tugs the tank
back toward the human again, repeated on every pack. Fix: skip the drag-back entirely while
`RaidLeaderState::spectating` is true; normal non-spectate play is unchanged. Build-unconfirmed,
scope-depth-checked only, not yet re-tested live. Whether hotfix1's own fix actually resolved its
target bug is still unconfirmed too, since this drag-back bug was still live during that retest and
produces a similar-looking symptom -- both fixes need a real run together before either is called
confirmed.

**v0.4.0-phase2-hotfix1 — Main Tank no longer snaps back to the leader for someone else's fight.**
Live-tested 2026-08-30, same session Phase 2 shipped: the first real Molten Core run under v0.4.0-phase2
got the Main Tank into genuine trash combat (screenshot-confirmed, loot passing through Master Looter)
but the tank kept snapping back toward the leader mid-travel ("lot of loopin but we mooving"). Root
cause: the per-tick combat gate treated *any* managed bot's combat state as a reason to restore the
tank's own "follow" strategy -- a follower brushing a stray mob while gliding the trail was enough to
yank the tank's leash back on even though the tank itself wasn't fighting. Fixed by scoping that
restore to the tank's own combat state specifically; the existing pause-while-any-combat behavior is
unchanged. Also observed on the same run, not yet root-caused: the spectated Main Tank briefly
rendered outside normal terrain then self-corrected on its own a few seconds later -- most likely an
imprecise recorded route waypoint, worth revisiting once the real Entry → Lucifron path is properly
walked (Phase 3).

**v0.4.0-phase2 — the raid now trails the Main Tank's own path.** Built on user go-ahead 2026-08-30
("build a real 'raid trails the tank's path' mechanism like dungeon-clear's ... we want this working
full auto, so a test run is just spectating"). Two parts, both landing together: **(1) trail
recording** — `RecordTraversalTrailPoint` appends the Main Tank's position to a new breadcrumb trail
every `TrailSpacing` yards (4yd default) of real movement, capped at `TrailMaxPoints` (400 default);
**(2) follower glide** — every managed non-tank raid member now glides toward a point
`FollowerGlideLagDistance` yards (15yd default) behind the tank along that trail
(`TickTraversalFollowerGlide` / `GetTrailPointAtLag`), via the same `MotionMaster::MovePoint` +
follow-strategy-suppression idiom the Main Tank's own route nudges already use, restored the moment
combat starts or the follower is within `FollowerGlideArrivalRadius` (6yd default). Real players are
never moved this way. Modeled directly on `jrad7/mod-dungeon-clear`'s
`GetLeaderScoutTrailPoint`/`GetLeaderScoutTrail` breadcrumb pattern (see the Phase 1 research below).
**Not yet live-tested** — build-unconfirmed, scope-depth-checked only. This is the mechanism meant
to close the gap Phase 1 shipped with (below), but until a real run confirms the raid genuinely
keeps pace, treat that gap as still open rather than closed by code alone. Set
`FollowerGlideEnabled = 0` to fall back to normal human-following without reverting the Phase 1
clamp removal.

**v0.4.0-phase1 — Main Tank travel no longer leashed to the human leader.** v0.3.12's fix (below) was confirmed live 2026-08-30 — the same
Molten Giant pull went clean, no bounce, no re-pull — but traversal then stalled hard at the very
next route node: 16 identical retries, the Main Tank nudged to the exact same point every time, a
node ~109 yards away never getting closer. Root cause: the v0.3.7 `RouteNudgeMaxLeaderDistance`
clamp (30yd default) caps the nudge target against the human leader's *live* position — but nothing
in this module has ever advanced that reference point once combat quiets down (`AdvanceLeaderToMainTank`
has been a documented no-op since v0.3.3, after a raw teleport there dropped the human leader through
the floor in an earlier live test). So the clamp's center never moved, and any route leg longer than
30 yards from wherever the leader last stood was a permanent deadlock, not a slow retry. Confirmed
architecturally against `jrad7/mod-dungeon-clear` (a mature sibling `mod-playerbots` module for
autonomous 5-man dungeon clears): that module never leashes travel to a human at all, it elects a
bot tank as the driver and has the party trail the tank's own walked path. The user independently
proposed the same correction ("make the Main Tank the star of the show... raid logic instead of
direct GPS coords") — see `WOWRAIDLEADERDESIGN.md` section 9a in the project docs for the full
writeup. **Phase 1 (this version):** the leader-distance clamp is removed from
`NudgeMainTankTowardRouteNode` entirely; the Main Tank now paths the full, unclamped distance to
each route node. Pull acceptance never depended on this value, so this adds no new risk to how a
pull itself is decided. **Known gap — addressed by Phase 2 above, not yet confirmed:** this alone
does not address how the *rest of the raid* keeps up with an unleashed tank; Phase 2's
breadcrumb-trail follower glide (above) is the intended fix, but since it hasn't been live-tested
yet, treat the "unleashed tank can find and pull trash with nobody nearby" risk as still open until
a real run proves otherwise.

**v0.3.12 — real fix for repeated re-pulling on a locked target.** v0.3.11 (below) genuinely
helped — confirmed live, found and pulled a target in 3 retries instead of stalling past 29 — but
the very next test looked "the same as before": the same Molten Giant got accepted and dragged back
six times in eleven seconds, distance bouncing (51→38→48→60→66→46 yards) instead of closing. Root
cause, from reading mod-playerbots' own pull code: `IssueMainTankPull` was being re-issued on every
retry even while a target was already locked, and mod-playerbots' `PullRequestAction::Execute`
resets the bot's pull-position anchor and pull-attempt clock on every call — re-pulling every 2s
kept re-anchoring a pull already in progress, right as the drag-back tugged it 12 yards backward
immediately after. Worse, the accepted-branch reset `traversalElapsedMs` to 0 on every retry too,
which silently defeated the v0.3.9 stuck-timeout's math the entire time — the safety net that was
supposed to catch exactly this could never actually fire. Fix: the whole pull-issuing block now
only runs on a genuinely new target lock; a retry of an existing lock just waits for combat or the
now-correctly-working stuck-timeout, instead of re-pulling. See "Route awareness" below.

**v0.3.11 — real fix for route-nudge movement thrash.** Confirmed live that v0.3.10 (below)
genuinely fixed the follow-leash fight, then hit a second, unrelated stall right after: traversal
still froze indefinitely with follow correctly suppressed the whole time. Root cause, from reading
AzerothCore's own engine source: `MotionMaster::MovePoint` always restarts the current path from
scratch, even to unchanged coordinates — there's no "already heading there" check in the engine
itself. The route nudge was calling it every single retry (2s default) regardless of whether the
target had changed, so the Main Tank's path kept getting reset before it could ever complete a walk
longer than ~2 seconds. Playerbots' own `MovementAction::MoveTo` guards this exact call with a
duplicate-move check for this same reason; the fix mirrors that idiom instead of inventing a new
one — only recommand movement when the target genuinely changed or the tank stopped without
arriving. See "Route awareness" below.

**v0.3.10 — the real fix for the Main Tank/leader follow-leash.** v0.3.7's tether-clamp reduced
the fight between route nudges and Playerbots' own follow-the-master behavior but didn't end it.
Reading the actual mod-playerbots source explained why: "follow" is a standing strategy
(`FollowMasterStrategy`) re-checked every AI tick, not a one-time command — a manual `co +move
from group` whisper test didn't stop it either, since that syntax only reaches combat-state
strategies here. The real fix uses `PlayerbotAI::ChangeStrategy("-follow"/"+follow",
BOT_STATE_NON_COMBAT)` directly — a public API, not a whisper — to suppress the Main Tank's follow
strategy for the duration of a nudge and restore it the moment combat starts or traversal stops.
See "Route awareness" below.

**v0.3.9 — live-test fix: traversal near-wipe (target-lock).** The very next live test after
v0.3.7/v0.3.8 turned up a real one: the Main Tank got stuck (`.gps` showed the AzerothCore
"no valid map height" sentinel), and while it sat there unable to reach combat, traversal kept
re-scanning every retry and pulled several *separate* MC packs at once with nothing actually
tanking any of them — "main tank not waiting he gone off pulling most of the raid dead," raid
nearly wiped. Root cause: `traversalTargetGuid` was tracked but never consulted anywhere. Fixed:
traversal now locks onto one target and only retries that one; if it hasn't reached real combat
within `RaidLeader.AutonomousFlow.Traversal.PullStuckTimeoutMs` (default 12s), the lock is dropped
and traversal pauses with a chat message instead of retrying forever or grabbing something new.
What actually got the tank stuck in the first place is still an open question — see TODO.md.

**v0.3.8 — `.raidleader spectatebot` works for any raid member, not just your own alts.** Uses the
same group-membership check already relied on elsewhere in this module; being in the leader's raid
group is its own trust boundary.

**v0.3.7 — live-test fix: Main Tank/leader leash fight, plus pull drag-back.** Live-testing v0.3.6
the same day turned up two things: the route nudge was fighting Playerbots' own follow-the-master
leash (the Main Tank visibly "ran off then ran back, looping," and once got far enough ahead to
pull trash alone and nearly died solo) — fixed by tethering the nudge target to the leader's live
position (`RaidLeader.AutonomousFlow.Traversal.RouteNudgeMaxLeaderDistance`); and, by request, the
Main Tank now drags a trash pull partway back toward the leader right after it lands
(`RaidLeader.AutonomousFlow.Traversal.PullDragBackDistance`), not just wherever the pull was found.
See "Route awareness" below for both.

**v0.3.6 — the Main Tank now walks the recorded route, and you can watch through your own alt.**
Two follow-ups from live testing the same day: (1) the Main Tank now actually moves toward each
route waypoint on a no-target stall, via real navmesh-aware `MotionMaster` pathing — never a
teleport, and never the human leader, only the bot — see "Route awareness" below; (2)
`.raidleader spectatebot <name>` lets the leader watch a run through one of their own alts instead
of standing immune and idle — see "Spectate through your own alt" below.

**v0.3.5 — first authored route loaded from a real MC recording.** The user walked Molten Core
with the v0.3.3 route recorder and dumped 32 real waypoints (route key `mc`); traversal tracks
progress against them and gives the leader an actual direction/distance hint when a no-target scan
stalls, instead of just "retrying." See "Route awareness" below.

**v0.3.4 — added `.raidleader spectate` observe-only mode.** Lets a leader watch an autonomous
run without being expected to actively tank/heal/DPS or keep the boss targeted: damage-immune and
untargetable, with the flow's readiness/pull checks relaxed to match. Deliberately **zero movement
or teleport component**, on purpose — see the v0.3.3 incident directly below for why. Still needs
a real `docker compose build` + in-game re-test, same as the rest of today's changes.

**v0.3.3 — HOTFIX, same day as v0.3.2.** v0.3.2 tried to fix the MT-yo-yo and no-target-stall
problems from a live MC test using `NearTeleportTo` (see `RAIDLEADERTESTFINDINGS.md`), but a
follow-up live test from the raid entrance found that teleport had no ground-height validation
and put the human leader through the floor, with the Main Tank appearing to warp around. v0.3.3
removes both teleport mechanisms entirely (not just re-gates them) — **the MT yo-yo is UNFIXED
again** as a direct consequence and needs a real, non-teleport fix before either mechanism comes
back (see TODO). The no-target *logging* from v0.3.2 is unaffected and still works; only the
movement/nudge behavior was pulled. v0.3.3 also added the route recorder (`.raidleader route ...`)
for capturing real MC waypoints in-game. v0.3.1's Docker compile fix (`Creature`-only API called
on a `Player`) remains in place.

Implemented:

- Standard AzerothCore module layout and config deployment.
- Current AzerothCore auto-loader function (`Addmod_playerbot_raid_leaderScripts`).
- Hard build dependency on `mod-playerbots` headers.
- Periodic raid-leader coordinator using `WorldScript::OnUpdate`.
- Boss detection from the human leader's target/victim and raid members' targets/victims.
- Encounter catalog covering the bosses documented in the current Playerbot Raid Strategy Guide (Vanilla/TBC plus the Wrath encounters for which that guide currently gives detail).
- Native/observe vs manual-gap profiles so the overlay does not fight existing Playerbot raid AI.
- Direct Playerbot command dispatch through `PlayerbotAI::HandleCommand(CHAT_MSG_WHISPER, ...)`.
- Role-aware selectors using Playerbots' own `IsRanged`, `IsMainTank`, etc.
- Source-backed automated overlays currently include:
  - Magmadar: Shaman `co +tremor`.
  - Nefarian: Shaman `co +tremor`; optional config-disabled-by-default Phase-3 tank-assist HP heuristic.
  - Curator: `co -boost` pre-fight; mana-based Evocation heuristic for `co +boost` and post-Evocation disable.
  - Lurker Below: optional `equip upgrade` to recover from fishing poles.
  - Thaladred: `follow` cleanup after encounter/target death.
  - Kael'thas: Shaman `co +tremor`.
  - Anub'Rekhan: ranged `disperse set 20`.
  - Koralon: ranged `disperse set 6`.
- Advice-only profiles for cases where the Playerbots guide still expects RTSC positioning, phase staging, beam backup, stuck recovery, etc.
- Per-bot combat-strategy snapshots: temporary `co +/-...` changes are restored to each bot's pre-encounter state.
- Multi-creature encounter aliases for Opera, Kael'thas advisors, Reliquary of Souls and Illidari Council.
- Transition-only server logs with old/new state, reason, leader/group, map/instance, raid/profile and boss identity.
- Opt-in MC/BWL engagement flow: ready guards, one main-tank pull or catalogued activation, combat
  observation, recovery and next-encounter staging. Razorgore and Vaelastrasz have bounded scripted starts.
- No SQL and no Playerbots source edits.

## Why this architecture

The current Playerbots project already implements a lot of raid intelligence: boss detection, role assignments, movement, target priorities, avoidance, tank swaps, special encounter actions, and more. Its raid guide also documents the cases where the human player still needs to intervene.

Raid Leader uses that boundary rather than duplicating it. A boss with strong native support is mostly **observe-only**. A boss with a documented manual gap gets a small overlay action or a leader advisory.

This approach should be much less brittle than a giant timed raid script.

## Requirements

- AzerothCore WotLK 3.3.5a **Playerbots-compatible core branch** (the core branch required by your `mod-playerbots` build)
- `mod-playerbots`
- C++17 toolchain supported by your AzerothCore build

Optional companions that fit the overall workflow:

- `mod-optimal-bot-raid` — forms/optimizes the raid.
- `mod-dungeon-clear` — useful reference/companion for autonomous traversal logic.
- `mod-rndbot-sync` — keeps random bots near real-player progression.

## Install

Copy or clone this folder into the same AzerothCore source tree as Playerbots:

```bash
cd /path/to/azerothcore-wotlk/modules
# place mod-playerbot-raid-leader here
```

Expected layout:

```text
modules/
  mod-playerbots/
  mod-playerbot-raid-leader/
```

Then rebuild the worldserver. In the Dad's MMO Lab manager this can be installed as a custom module once the project is in a Git repository, or copied into `modules/` directly for development.

No database import is required.

After the build, copy/rename the distributed configuration in your normal AzerothCore module-config location if your install process has not already generated the active file:

```text
mod_playerbot_raid_leader.conf.dist
    -> mod_playerbot_raid_leader.conf
```

## Commands

```text
.raidleader on
.raidleader go
.raidleader off
.raidleader spectate [on|off]
.raidleader spectatebot <character name>
.raidleader status
.raidleader guide
.raidleader apply
.raidleader route start <key>
.raidleader route auto on [spacingYards]   (v0.4.1: auto-capture a point every spacingYards walked)
.raidleader route auto off
.raidleader route type <NODETYPE>
.raidleader route mark [label]
.raidleader route undo
.raidleader route list
.raidleader route dump
.raidleader route cancel
.raidleader reload     (GM)
.raidleader version
```

### Spectate mode (v0.3.4)

Observe-only mode for the calling leader, requires `.raidleader on` first:

```text
.raidleader spectate on
.raidleader spectate off
.raidleader spectate       (no argument toggles the current state)
```

While spectating: the leader becomes damage-immune and untargetable
(`UNIT_FLAG_NON_ATTACKABLE`/`UNIT_FLAG_IMMUNE_TO_PC`/`UNIT_FLAG_IMMUNE_TO_NPC`), and the autonomous
flow's readiness/pull checks no longer require the leader to be alive/out-of-combat, to have the
boss selected, to pass an attackability check, or to meet the health threshold. Boss liveness and
managed-bot readiness are checked exactly as before. `.raidleader status` shows the current
`spectate=` state, and `.raidleader off` (or a disconnect) always clears the flags as a safety net.

**Deliberately has no movement or teleport component at all.** The v0.3.3 hotfix (below) exists
because a raw `NearTeleportTo` with no ground-height validation put the human leader through the
floor — spectate was designed from the start to never move anyone, only to toggle
immunity/targetability flags.

### Route awareness (v0.3.5) + Main Tank auto-walk (v0.3.6, tethered in v0.3.7)

When an authored route exists for the current map (loaded in `RaidLeaderRouteCatalog.cpp`, e.g.
the `mc` route captured from a real MC walkthrough), traversal tracks progress against it every
tick — purely by checking the Main Tank's distance to each node's recorded position. As the Main
Tank passes within a node's arrival radius, Raid Leader logs `[RaidLeaderRouteProgress]` and, for
anything but a plain `MOVE` point, tells the leader in chat.

If a scan for nearby hostiles comes up empty, two things now happen (v0.3.6): the leader gets an
8-way compass bearing and distance to the next recorded waypoint in chat, **and** the Main Tank is
actually nudged toward that waypoint via `MotionMaster::MovePoint` — real navmesh/ground-aware
pathing, the same kind of primitive every creature script in the game uses, not the raw
`NearTeleportTo` removed in the v0.3.3 HOTFIX. Only the Main Tank ever moves this way; the human
leader's own character is never touched, matching the standing rule from that incident. The nudge
only fires on this same rare "nothing to fight nearby" trigger, not continuously, so it doesn't
compete with Playerbots' own AI for control of the bot.

**v0.4.3 fix — pull-target selection is now route-direction-aware, not just the no-target fallback
above.** Everything described so far only kicks in when a scan for nearby hostiles comes up
*empty* — the common case, "there's something to fight nearby," still just grabbed whichever
hostile was nearest to the Main Tank's current position, with zero regard for the route at all.
Live-tested on a fresh MC run with the v0.4.2 608-point route: "if u see we hit alot of routes
before makin it anywhere" — route-progress chat lines kept firing (an incidental side effect of
wherever nearest-hostile pulls happened to wander near recorded points) without the raid actually
advancing along the recorded line, since nothing was steering pulls toward it. `FindTraversalTarget`
now computes a point some distance ahead along the route (`ComputeRouteLookaheadAnchor`, default 60
yards via `RaidLeader.AutonomousFlow.Traversal.RouteAnchorLookaheadDistance`, walking the route's
own recorded point-to-point distance rather than a fixed node count) and prefers whichever in-range,
legally-attackable hostile sits closest to THAT over whichever is simply closest to the tank — same
scan radius and `IsValidAttackTarget` gate as always, so this only re-ranks eligible candidates, it
never widens what the tank is willing to pull. Falls back to the plain nearest-hostile behavior
described above when there's no route for the map, route awareness/lookahead is off, or nothing
route-relevant is in scan range. Set `RouteAnchorLookaheadDistance` to `0` to disable the bias and
restore the original nearest-hostile-only pull selection.

**v0.4.4 fix — the Main Tank no longer walks back to the leader after every pull.** Testing v0.4.3
immediately surfaced a much more visible bug: "we run back than back to main tank than back to
player its a loop." `v0.4.0-phase2-hotfix1` (below) had already scoped the tank's own follow-restore
to `mainTank->IsInCombat()`, but since "follow" only takes effect out of combat, restoring it while
the tank fights doesn't show up until the fight ends — at which point the tank immediately starts
walking back toward the leader's live position (the FULL unclamped distance, since Phase 1 removed
the old clamp) before the next retry cycle re-suppresses follow and nudges it forward again. The
Main Tank's own follow is no longer restored anywhere in this traversal loop — only on a genuine
session end. See the "Current project status" section above for the full writeup.

**v0.3.7 fix — the nudge is now tethered to the leader.** Live testing found the "not
continuously" plan above wasn't enough on its own: Playerbots keeps every idle bot on its own
leash around the human "master," reasserted on its own AI tick, and it kept overriding the nudge
before it could finish — visible in `Server.log` as dozens of repeated `state=nudge` lines at the
same waypoint while the Main Tank visibly ran out and got pulled back toward the leader, looping.
Worse, on the rare retry where it actually got far enough ahead, the tank ended up
scanning/pulling trash alone, cut off from the rest of the raid. `NudgeMainTankTowardRouteNode`
now caps the nudge target at `RaidLeader.AutonomousFlow.Traversal.RouteNudgeMaxLeaderDistance`
(default 30) yards from the leader's *current* position — recomputed every retry — instead of the
raw, possibly far-off node coordinates. Inside that radius nothing changes; beyond it the tank
creeps up to the tether and waits, and the existing bearing/distance chat line is what tells the
leader which way to physically walk so the tether (and the tank) can advance further next retry.
This is the intended shape of the feature: the tank leads within a safe radius, the leader still
has to keep pace, same as a normal raid. Set to `0` to restore the old unbounded nudge.

**v0.3.10 fix — the leash itself is now suppressed, not just tethered.** The tether above treats
the symptom; this treats the cause. Reading the actual mod-playerbots source
(`FollowMasterStrategy.cpp`, `FollowActions.cpp`) confirmed "follow" is a standing
`NonCombatStrategy` re-checked every AI tick against `formation->GetMaxDistance()` from the
master — not a one-time command, which is exactly why the tether only reduced the fight. A manual
in-game test (`co +move from group`, targeting a real Playerbots override strategy
`FollowAction::isUseful()` itself checks) confirmed a whisper doesn't reach it either — this
module's own `co +/-` parsing is scoped to `BOT_STATE_COMBAT`. The actual fix, found in
`PlayerbotAI.cpp` (where a bot first adopts its master): `ChangeStrategy("+follow",
BOT_STATE_NON_COMBAT)` is how "follow" gets turned on in the first place, and `ChangeStrategy` is
a **public** `PlayerbotAI` method — the same kind of direct call this module already makes for
`DoSpecificAction("pull my target", ...)`, not a whisper. `RaidLeader.AutonomousFlow.Traversal.
SuppressFollowOnNudge` (default on) now calls `ChangeStrategy("-follow", BOT_STATE_NON_COMBAT)` on
the Main Tank right before a nudge, and restores it (`"+follow"`) the instant real combat starts,
the stuck-timeout fires, traversal resets for any reason, or the session ends — so the tank is
never permanently stranded without its normal follow behavior. The distance tether stays on
underneath as a fallback if this is ever disabled. **Live-retested 2026-08-29: confirmed working**
— the first GO of the retest session produced the full designed log sequence
(`follow-suppressed` → `trash-pull accepted` → `pull-dragback` → `follow-restored`) exactly as
intended.

**v0.3.11 fix — stop re-issuing an in-flight move.** Confirming v0.3.10 above immediately exposed a
second, separate bug: traversal could still stall indefinitely even with follow correctly
suppressed the entire time. Reading AzerothCore's own `MotionMaster::Mutate`
(`src/server/game/Movement/MotionMaster.cpp`) confirmed why: `MovePoint` always tears down whatever
path is currently running and starts a brand new one, even to unchanged coordinates — there's no
"already heading there" check at the engine level. The nudge was calling it every retry (2s
default) regardless of whether the target had changed, so any walk taking longer than ~2s (nearly
guaranteed in MC's cave geometry) never got the chance to finish — it kept getting reset mid-path,
forever, even toward an otherwise perfectly reachable point. Playerbots' own `MovementAction::MoveTo`
guards this identical call with `IsDuplicateMove`/`IsWaitingForLastMove` for exactly this reason;
the fix mirrors that idiom rather than inventing a new one. `RaidLeaderState` now remembers the last
nudge target actually commanded; a retry only recommands `MovePoint` when the target has genuinely
moved or the tank has stopped without arriving — not on every tick just because the timer fired.
(The mod's own quest/grind travel system — `TravelAction`/`ChooseTravelTargetAction` — was
considered as a cleaner alternative and ruled out: it's a heavyweight `TravelMgr`-backed subsystem
for solo bot questing, its `TravelAction::isUseful()` is hardcoded `false` in this build, and its
own movement ultimately bottoms out in the same `MotionMaster::MovePoint` call this module already
uses directly — there's no more-native surface being missed, just the missing duplicate-move
guard.)

**v0.3.7 — pull drag-back.** Right after a trash pull is accepted, the Main Tank now retreats a
single, one-shot step toward the leader's current position —
`RaidLeader.AutonomousFlow.Traversal.PullDragBackDistance` (default 12) yards, never the full way
back — so the fight starts a bit closer to the raid instead of exactly where the pull was found.
This does not hold or steer the tank through the fight; Playerbots' own combat AI takes back over
as soon as it actually starts fighting. Catalog boss pulls are unaffected — they keep their
authored positioning. Set to `0` to disable.

**v0.3.12 fix — the pull (and the drag-back) now fire exactly once per target.** Originally this
ran every retry cycle for as long as a target was locked but hadn't yet reached combat, which
turned into a genuine tug-of-war: mod-playerbots' own `PullRequestAction::Execute` resets the bot's
pull-position anchor and pull-attempt clock on every call, and immediately after, the drag-back
tugged it 12 yards back toward the leader — live-tested, this produced a bouncing distance
(51→38→48→60→66→46 yards over six retries) instead of ever closing. It also silently broke the
v0.3.9 stuck-timeout, since the accepted-branch reset the same elapsed-time counter the timeout
depends on every single retry. Both the pull and the drag-back are now gated to a target's first
acquisition only; a retry of an already-locked target does nothing but wait for real combat or the
(now genuinely working) stuck-timeout.

**v0.4.0-phase1 fix — the leader tether above is removed.** Live-retesting v0.3.12 confirmed it
clean (one accepted pull, no bounce), then hit a deadlock at the very next route node: the same
`commandedTarget` sixteen retries in a row, ~109 yards from the actual node, never closing. The
v0.3.7 tether above clamps the nudge target to `RouteNudgeMaxLeaderDistance` yards from the
leader's *live* position — but nothing ever advances that position once a pack clears.
`AdvanceLeaderToMainTank`, described a few paragraphs up as the mechanism meant to do exactly that,
has been a no-op since the v0.3.3 floor-drop incident. So the tether's center never moves, and any
route leg longer than the tether radius is a permanent deadlock, not a slow retry — the "leader
still has to keep pace" design described for v0.3.7 above never had a real forward-advance
mechanism behind it. `NudgeMainTankTowardRouteNode` no longer applies this clamp; the Main Tank
paths the full distance to each route node regardless of where the leader is standing.
`RouteNudgeMaxLeaderDistance` stays in config, unused by travel now, in case a later mechanism
needs a leader-distance figure.

**v0.4.0-phase2 — the raid now trails the Main Tank's own path, not the human.** Implemented on
user go-ahead 2026-08-30, mirroring `jrad7/mod-dungeon-clear`'s
`GetLeaderScoutTrailPoint`/`GetLeaderScoutTrail` breadcrumb pattern instead of leaving the "how does
the raid keep up" question open. Every traversal tick, `RecordTraversalTrailPoint` appends the Main
Tank's position to a breadcrumb trail once it's moved `TrailSpacing` yards (4yd default) past the
last recorded point, capped at `TrailMaxPoints` (400 default, oldest dropped first). Separately,
`TickTraversalFollowerGlide` walks that trail backward via `GetTrailPointAtLag` to find the point
`FollowerGlideLagDistance` yards (15yd default) behind the tank, and nudges every managed non-tank
raid member toward it with `MotionMaster::MovePoint`, out of combat only — real players are never
moved. Each follower's own "follow" strategy is suppressed the same way the Main Tank's nudges
already suppress its follow strategy, and restored the instant the follower is within
`FollowerGlideArrivalRadius` (6yd default), combat starts, or traversal resets
(`RestoreAllFollowerGlideFollow`). **This is the mechanism meant to close the "how does the raid
keep up" gap Phase 1 left open — but it has not been live-tested yet, so treat that gap as still
open until a real run confirms the raid genuinely keeps pace with an unleashed tank.** Set
`RaidLeader.AutonomousFlow.Traversal.FollowerGlideEnabled = 0` to disable and fall back to normal
human-following without reverting the Phase 1 clamp removal.

Trash *selection* still goes through the existing nearest-hostile scan around the Main Tank — the
route only steps in when there's nothing nearby to pull, to keep the raid moving forward instead of
standing still. Disable movement only with `RaidLeader.AutonomousFlow.Traversal.RouteNudgeEnabled
= 0` (keeps the read-only tracking/advisory text), or disable both with `...RouteAwareness = 0`.

### Spectate through your own alt (v0.3.6)

`.raidleader spectatebot <character name>` — watch a run through one of your own other characters
instead of standing immune and idle. If that character isn't already online, this brings it in the
normal way (same path `.playerbot add` uses) and asks you to run the command again once it's in
the world; once it's online and on your map, your camera redirects to it via the same far-sight
mechanic real spells like Bind Sight use. Your own live character never moves and is never
puppeted — it just stays where it is, immune (this reuses `.raidleader spectate`'s immunity, so
the flow's readiness/pull checks stop expecting anything from your own character too). Only
characters on your own account can be used. `.raidleader spectate off` returns your view.

This exists because the original ask — Playerbots actually piloting your own live, connected
character while you get a free camera — turned out not to be something `mod-playerbots` supports:
its bot-login path (`AddPlayerBot`) explicitly refuses a character that's already connected and in
world. Building that would mean patching Playerbots itself, which this project avoids (a patched
fork needs re-patching every time you update the module, which is exactly the kind of thing you
don't want hanging over a repack meant to be finished and handed off). Watching through an alt gets
most of the same result without that cost.

### Route recorder (v0.3.3, auto-sampling added in v0.4.1)

A standalone dev/authoring tool, separate from the traversal engine, for capturing the real
waypoints a route-node system needs (RAIDLEADERTESTFINDINGS.md problem 3). Walk the raid in-game
and mark each point as you go:

```text
.raidleader route start mc
.raidleader route type RALLY
.raidleader route mark Entrance
.raidleader route type MOVE
.raidleader route mark            (repeat at each turn/waypoint while walking)
.raidleader route type BOSS
.raidleader route mark Lucifron
.raidleader route dump
```

Or, since v0.4.1, skip the repeated manual marks for plain traversal legs — turn on auto-sampling
and just walk, dropping to manual `mark` only for points worth labeling precisely:

```text
.raidleader route start mc
.raidleader route auto on 5        (auto-captures a point every 5yd walked, default spacing)
.raidleader route type TRASH       (changes the type auto points get labeled from here on)
.raidleader route mark Big Bad     (manual mark still works, e.g. for a boss or rally point)
.raidleader route auto off
.raidleader route dump
```

`dump` reprints the whole recording as `[RaidLeaderRoute] key=... index=... type=... label=...
x=... y=... z=... o=... map=... zone=...` lines — copy them out of chat (or the worldserver log
under `module.playerbot.raidleader`, since `mark` and auto-sampled points both log there) and hand
them off to turn into real catalog data. Recording is in-memory only and per-recording-player; it
does not survive a worldserver restart.

### Typical flow

```text
enter raid
.raidleader on
.raidleader go
```

`.raidleader on` enables the coordinator/encounter overlay but does not authorize automatic pulls.

`.raidleader go` explicitly resets and arms the supported raid flow from encounter index 0.

Defaults:

```text
RaidLeader.AutonomousFlow.Enable = 1
RaidLeader.AutonomousFlow.RequireGoCommand = 1
```

The current engine owns ordered encounter enforcement, readiness, Main Tank pull ownership, combat observation,
recovery and next-encounter state.

### v0.3 experimental traversal

When no supported boss is active, GO now uses the Main Tank as a moving scan anchor:

```text
nearest hostile around MT
-> select as leader target
-> MT "pull my target"
-> Playerbots fight normally
-> combat quiet
-> optionally advance human leader to MT
-> scan next pack
```

The fallback crawler remains useful where authored route data is absent. Molten Core has its full recorded route;
Blackwing Lair still needs route recording between its boss sub-goals. Razorgore's orb/eggs and Vaelastrasz's
dialogue no longer require a manual interaction node. `Traversal.AdvanceLeaderToMainTank = 0` disables the
automatic leader reposition.

**v0.3.2 tried, v0.3.3 reverted (teleport removed):** v0.3.2 made the leader-to-Main-Tank anchor
run on every out-of-combat traversal tick instead of once after combat goes quiet, to stop the
tank from visibly walking back toward the leader between packs, and added a nudge that moved the
tank forward after several consecutive empty scans. Both used a raw `NearTeleportTo` with no
ground-height validation, and live testing from the raid entrance found this put the human leader
through the floor. **v0.3.3 removed both entirely** — `Traversal.AdvanceLeaderToMainTank` and
`Traversal.NoTargetAdvanceAfter`/`AdvanceStepDistance` currently do nothing regardless of their
config values. The Main Tank yo-yo this was meant to fix is back until a real, non-teleport
implementation replaces it. When the Main Tank's scan finds nothing at all
(`Traversal.ScanRadius`), Raid Leader still always logs a `state=no-target` line — only the
movement response to that was removed, not the visibility into it.

`guide` is deliberately useful during development:

```text
.raidleader guide
```

Target a boss and it prints:

- raid / boss
- native Playerbots coverage summary
- remaining leader advisory
- overlay commands the module knows about

`apply` re-sends the current encounter's on-engage overlay commands:

```text
.raidleader apply
```

This is handy for Lurker's `equip upgrade`, or while testing command behavior.

## Design: no duplicate boss AI

Example: **Baron Geddon** already has native Playerbot behavior for Living Bomb and Inferno. Raid Leader should not tell each bot how to run Living Bomb; it simply recognizes that the encounter is native/observe and stays out of the way.

Example: **Nefarian** has explicit manual-player advice in the guide. Raid Leader can enable Tremor on Shamans and advise the leader about tank positioning. The guide also recommends removing tank assist in Phase 3; the module includes an optional HP heuristic for that, disabled by default until it is tested against your Playerbots build.

Example: **Curator** already saves Bloodlust/Heroism for Evocation, while the guide recommends disabling other boost cooldowns before the fight and enabling them during Evocation. Raid Leader automates that overlay without rewriting Curator's native encounter strategy.

## Safety choices in v0.1.0

- Only the current group/raid leader can enable the coordinator.
- Only bots in the same group and map are commanded.
- A group member counts as a bot only when `PlayerbotsMgr::GetPlayerbotAI()` returns a valid AI.
- Encounter actions are event/state based rather than fixed sleep timers.
- Unsupported positioning is advisory rather than made-up coordinates.
- Native Playerbot boss logic is treated as authoritative.
- Nefarian Phase-3 health detection is optional and **off by default** because the guide states the phase action but does not specify a health threshold.
- Curator's mana threshold is explicitly a Raid Leader heuristic based on the guide's Evocation instruction and can be disabled by setting it to `0`.
- Autonomous pulling is opt-in, requires the leader's exact boss target by default, and pauses on readiness,
  pull or recovery timeout instead of retrying blindly.

## Source basis

The encounter catalog was built from the current Playerbots wiki pages:

- Playerbot Raid Strategy Guide
  - https://github.com/mod-playerbots/mod-playerbots/wiki/Playerbot-Raid-Strategy-Guide
- Playerbot Raid Completion Status
  - https://github.com/mod-playerbots/mod-playerbots/wiki/Playerbot-Raid-Completion-Status

See `docs/STRATEGY_COVERAGE.md` for the source-derived boundary used by this first version.

## Next development stage

The project is intentionally structured so exact raid guidance can grow without turning the coordinator into one giant file. The strongest next step is an **encounter event layer** that detects spell/aura/phase IDs and converts the remaining documented manual gaps into deterministic rules, followed by raid traversal/waypoint profiles similar in spirit to Dungeon Clear.

That would add things such as:

1. exact Nefarian Phase-3 event detection instead of an HP heuristic;
2. Shade of Aran Flame Wreath persistence detection after death;
3. Nightbane landing/takeoff staging events;
4. Kael'thas advisor/weapon phase event tracking and automatic `equip weapon` recovery;
5. Prince Infernal path-block detection and controlled flee recovery;
6. Vashj core-pass failure/stuck recovery;
7. Hyjal trash-wave routing;
8. full Wrath encounter overlays where the current detailed wiki guide is presently sparse.

## License

GPL-2.0-or-later. The project is intended to remain license-compatible with AzerothCore and mod-playerbots. If code is later adapted from another module, preserve that code's notices and compatible license requirements.

## Cyclops autonomous casualty recovery (v0.4.26)

During autonomous raid flow, dead grouped Playerbots are no longer allowed to remain stranded at a graveyard indefinitely. Raid Leader releases each casualty once, gives normal bot handling a short grace period, then—only when the managed raid is out of combat—revives and returns the bot to a safe point behind the active Main Tank on the recorded traversal trail. Boss readiness is survivor-aware while this recovery is pending, so casualties do not freeze an otherwise viable raid.

Defaults: 30-second rescue timeout and a 30-yard trail lag. See `CasualtyReintegration*` in the module config.


## Cyclops adaptive auto-pull (v0.4.27)

Autonomous trash traversal no longer opens every pack with the same pull shape. With
`RaidLeader.AutonomousFlow.Traversal.AutoPull.Enabled = 1`, Raid Leader classifies a fresh trash target as:

- **Direct** — close, clear line of sight, no nearby second hostile. Playerbots pulls normally; Raid Leader adds no retreat.
- **PullBack** — ordinary medium-distance target. Playerbots pulls, then the Main Tank makes a one-shot retreat toward its own recorded traversal trail.
- **Safe** — Risk route node, blocked LOS, nearby hostile around the target, or long distance. Raid Leader approaches only in short navmesh-aware route steps until the pull is geometrically reasonable, then pulls and uses a larger trail retreat.

The trail is deliberately the retreat reference, not the human leader: spectate mode must never turn the stationary human into a positional anchor. Existing authored `Risk` nodes remain useful as a strong safety signal rather than becoming a requirement for every pack. Logs beginning `[RaidLeaderPull] policy=` expose the decision inputs for live tuning.


## Cyclops hard combat interlock (v0.4.28)
Adaptive pulling is strategic only while the managed raid is out of combat. Incidental aggro cancels the pending pull and yields combat movement to Playerbots; after recovery Raid Leader rescans instead of resuming a stale target.
