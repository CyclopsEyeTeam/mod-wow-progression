# v0.2 GO workflow

- [x] `.raidleader on` enables coordinator/watch state only.
- [x] `.raidleader go` explicitly starts the autonomous raid sequence.
- [x] Autonomous feature enabled by default for WoW Progression.
- [x] Config requires GO before automated pulls.
- [x] GO starts at encounter index 0.
- [x] Add experimental nearest-hostile trash crawl for hands-off testing.
- [ ] Replace/augment generic crawl with authored traversal/interaction route nodes.
- [ ] Add automatic next-encounter acquisition after recovery.
- [ ] Add scripted interaction policies for observe-only encounter starts.

- [x] **v0.3.11: real fix for route-nudge movement thrash.** Live-tested 2026-08-29 immediately
      after v0.3.10 was confirmed live and working (see below) -- traversal still stalled
      indefinitely (`state=no-target` streak climbing past 29 with zero progress) even with follow
      correctly suppressed the whole time. Root cause was a second, unrelated bug: confirmed from
      actual AzerothCore engine source (`MotionMaster::Mutate`, `src/server/game/Movement/
      MotionMaster.cpp`) that `MovePoint` unconditionally destroys whatever path is currently in
      progress and starts a fresh one -- there's no "already heading there" check at the engine
      level. `NudgeMainTankTowardRouteNode` was calling it every single retry (`RetryMs`, 2s
      default) regardless of whether the target had changed, so the Main Tank's path was being
      reset before it could ever complete a walk longer than ~2s -- it could look permanently stuck
      even a few reachable yards from the target. Confirmed this is a known footgun in this exact
      engine call: Playerbots' own `MovementAction::MoveTo` wraps the identical call with
      `IsDuplicateMove`/`IsWaitingForLastMove` guards for this exact reason. Fix mirrors that same
      idiom instead of inventing a new one: `RaidLeaderState` now tracks the last-commanded nudge
      target, and `NudgeMainTankTowardRouteNode` only recommands `MovePoint` when the target has
      genuinely changed or the tank has stopped moving without arriving.
  - [x] Live-retested 2026-08-29: worked -- found and pulled a target in 3 retries instead of
        stalling past 29 with zero progress. Real improvement, confirmed via `commandedTarget=` log
        line matching what actually got issued. But immediately exposed the v0.3.12 bug below,
        which the user correctly flagged as "same as before" even though this part had genuinely
        improved -- the two bugs happened to produce a similarly-stuck-looking symptom.
- [x] **v0.3.12: real fix for repeated re-pulling on a locked target.** Live-tested 2026-08-29
      immediately after v0.3.11 above. The same Molten Giant got `state=trash-pull accepted=true`
      + `state=pull-dragback` six times in eleven seconds, logged distance bouncing (51 -> 38 -> 48
      -> 60 -> 66 -> 46y) instead of closing. Root cause, confirmed by reading mod-playerbots'
      `PullActions.cpp`/`PullStrategy.cpp`: `IssueMainTankPull` was being re-called every retry even
      while a target was already locked, and mod-playerbots' own `PullRequestAction::Execute` resets
      the bot's pull position anchor and pull-attempt clock (`RequestPull(target, resetTime=true)`)
      on every single call -- re-issuing it every 2s kept re-anchoring a pull that was already in
      progress, right as the v0.3.7 drag-back tugged the tank 12y backward immediately after. Worse:
      the accepted-branch reset `state.traversalElapsedMs = 0` on every accepted retry too, which
      silently defeated the v0.3.9 stuck-timeout math (`pendingMs` could never exceed one retry
      cycle) -- the exact safety net meant to catch "never resolves" was mathematically inert the
      whole time. Fix: the entire pull-issuing block (pull, drag-back, elapsedMs reset) now only
      runs on `!lockedTarget` (a genuinely new acquisition); a retry of an existing lock just waits
      for combat or the now-actually-working stuck-timeout.
  - [x] Live-retested 2026-08-30 (fresh rebuild): confirmed working. Route index 1's trash pull
        (`Molten Giant`) went clean -- one `state=trash-pull accepted=true`, no re-pull, no bounce,
        `state=pack-clear` right after. v0.3.11's dedup guard also held for the same segment.
- [x] **v0.4.0-phase1: Main Tank travel no longer leashed to the human leader.** Live-tested
      2026-08-30, immediately after the v0.3.12 retest above confirmed clean: traversal advanced
      past index 1 fine but then stalled hard at index 2 -- 16 identical retries,
      `commandedTarget=(1090.55,-508.10,-114.92)` every single time, route node ~109yd away never
      getting closer. Root cause: the v0.3.7 `RouteNudgeMaxLeaderDistance` clamp (30yd default) caps
      the nudge target against the human LEADER's live position, recomputed fresh every call --
      but `AdvanceLeaderToMainTank` (meant to advance that reference point after a pack clears) has
      been a documented no-op since v0.3.3 (floor-drop teleport bug). So the clamp's center never
      moved, and any route leg longer than 30yd from wherever the leader last stood was permanently
      unreachable. See `WOWRAIDLEADERDESIGN.md` section 9a for the full architectural writeup
      (independently proposed by the user, cross-checked against `jrad7/mod-dungeon-clear`'s
      "elected tank drives, party trails the tank" design). Fix: removed the clamp from
      `NudgeMainTankTowardRouteNode` entirely -- the Main Tank now paths the full unclamped
      distance to each route node. Pull acceptance never depended on this value, so this adds no
      new risk to how a pull is decided.
  - [ ] **Known gap, partially addressed by Phase 2 below:** this phase alone does not address how
        the REST of the raid keeps up with an unleashed Main Tank. Phase 2's follower-glide is the
        intended fix but is itself not yet live-tested -- treat the gap as open until a real run
        confirms it.
  - [ ] Needs a live retest to confirm the Main Tank now reaches route index 2 (and beyond) instead
        of stalling at the old 30yd clamp radius. (Best tested together with Phase 2 now that
        follower-glide has shipped, per the design doc's Phase 5.)
- [x] **v0.4 Phase 2: raid-follows-Main-Tank breadcrumb trail.** User decision 2026-08-30: build a
      real trail-follow mechanism (mirrors `mod-dungeon-clear`'s
      `DcLeaderSignal::GetLeaderScoutTrailPoint`/`GetLeaderScoutTrail` breadcrumb design) rather than
      relying on the human leader to manually walk forward -- explicit goal is full-auto runs the
      human only spectates (`.raidleader spectate` already exists), including multi-client test
      runs.
  - [x] **(1) Main Tank breadcrumb recording.** `RecordTraversalTrailPoint` appends the Main Tank's
        position to `RaidLeaderState::traversalTrail` (a `std::deque`) every traversal tick once it
        has moved `RaidLeader.AutonomousFlow.Traversal.TrailSpacing` yards (default 4) since the
        last recorded point; capped at `TrailMaxPoints` (default 400, oldest dropped first). Cleared
        in `ResetTraversalState` alongside the rest of traversal state. Purely additive -- nothing
        reads the trail yet, so this has no observable in-game behavior change on its own.
        Scope-depth-checked, build-unconfirmed, not live-tested (nothing to observe yet).
  - [x] **(2) Follower-side trail-glide.** Implemented on user go-ahead ("sure go ahead") after the
        design writeup was proposed. `GetTrailPointAtLag` walks the recorded trail backward
        `FollowerGlideLagDistance` yards (default 15) from the Main Tank's current position;
        `TickTraversalFollowerGlide` nudges every managed non-tank raid member toward that same
        point via `MotionMaster::MovePoint`, out of combat only, real players never touched. Each
        follower's own "follow" strategy is suppressed the same way route nudges suppress the Main
        Tank's, restored the instant it's within `FollowerGlideArrivalRadius` (default 6) or combat
        starts. Set `FollowerGlideEnabled = 0` to disable and fall back to normal human-following.
        Scope-depth-checked, build-unconfirmed, not yet live-tested.
  - [x] **(3) Restore normal follow-the-human** the instant traversal pauses, combat starts, or a
        boss is engaged. `RestoreAllFollowerGlideFollow` runs from the same combat-detected branch
        that already calls `SetMainTankFollowSuppressed(..., false)`, and again from
        `ResetTraversalState` -- same discipline the Main Tank nudge path already uses, applied to
        every follower that was gliding.
  - [ ] **(4) Decide** whether/how the human leader's own real client is expected to move at all in
        full-auto+spectate mode, or whether spectate alone covers it. Still open -- not needed for a
        bot-only spectate test, but worth deciding before the user tries a run with their own client
        in the raid instead of purely spectating.
- [x] **v0.4.0-phase2-hotfix1: Main Tank no longer snaps back to the leader for someone else's fight.**
      Live-tested 2026-08-30, same session Phase 2 shipped: first real MC run got the tank into live
      trash combat (screenshot-confirmed, loot passing) but reported "main tank keep runnin back to
      me" / "lot of loopin but we mooving." Root cause: `TickAutonomousTraversal`'s combat gate used
      `IsManagedRaidInCombat(leader)` -- ANY managed bot in combat, not just the tank -- so a bystander
      follower's stray fight flipped it raid-wide and unconditionally restored the tank's own "follow"
      strategy, yanking it back toward the leader mid-travel. Fix: the tank's follow now only restores
      when `mainTank->IsInCombat()` specifically; the existing pause-while-any-combat behavior is
      untouched. Scope-depth-checked, build-unconfirmed. **Retested live after a rebuild -- user
      still reported "tank seems to pull and run back... yep still happening reset to player."
      Turned out to be a SEPARATE bug (hotfix2 below), not a sign this fix failed -- but this fix's
      own effect has not been cleanly confirmed or ruled out yet, since hotfix2's bug produces a
      similar-looking symptom and was still live during the retest.**
  - [ ] **Also observed, not root-caused:** the spectated Main Tank briefly rendered in a black void
        outside normal terrain mid-route, then self-corrected a few seconds later without
        intervention -- did not block the run. Likely an imprecise recorded route waypoint (matches
        the user's own "my points suck for sure" concern) rather than a code bug; revisit once Phase
        3's Entry -> Lucifron path gets properly walked and re-recorded.
- [x] **v0.4.0-phase2-hotfix2: pull drag-back no longer fights spectate-mode travel.** Live-tested
      2026-08-30 immediately after hotfix1's retest, same symptom reported again after a rebuild:
      "tank seems to pull and run back." Different root cause: `DragMainTankTowardLeader` (v0.3.7)
      tugs the Main Tank 12yd toward the leader's current position, unconditionally, right after
      every accepted trash pull -- built for the old clamped-travel world (v0.3.7, when
      `RouteNudgeMaxLeaderDistance` kept the tank within 30yd of the leader) and never revisited
      after Phase 1 removed that clamp. With the leader spectating far behind, every pull tugs the
      tank back toward the human again -- repeated on every pack. Fix: skip the drag-back entirely
      while `RaidLeaderState::spectating` is true; normal non-spectate play unchanged.
      Scope-depth-checked, build-unconfirmed, not yet re-tested live.
- [x] **v0.4.0-phase2-hotfix3: follower glide now respects a manual "stay".** Live-test finding,
      user report: "i attempted stay command in raid chat and it worked but than they all came back
      to me." Root cause: `TickTraversalFollowerGlide` issued a raw `MotionMaster::MovePoint` every
      tick for every non-arrived, non-combat follower with no check for a manual override, unlike
      mod-playerbots' own `FollowAction` (checks `HasStrategy("stay", ...)` first). A raid-chat
      "stay" toggles that same real strategy; the very next glide tick had no idea and dragged the
      bot back. Fix: a follower with `HasStrategy("stay", BOT_STATE_NON_COMBAT)` is now skipped
      entirely by the glide loop (no movement issued, existing follow-suppression left as-is rather
      than restored, so nothing fights the stay through a different mechanism). Scoped to the
      follower-glide path the report described; the Main Tank's own movement was not touched.
      Scope-depth-checked, build-unconfirmed, not yet re-tested live.
  - [ ] **Not yet addressed:** the same session's other report, "something keeps hard reseting
        playerbot ai," is too vague to act on as stated -- no reproduction steps, no indication of
        what "hard reset" looks like beyond the stay-command symptom above (which this hotfix
        targets). Needs more detail from the user (what exactly resets -- position, target,
        strategies, gear? does it correlate with combat, zoning, a specific bot?) before it can be
        diagnosed as anything more than this same follower-glide gap.
- [x] **v0.4.1 (route recorder dev tool): auto-sampling for `.raidleader route`.** User question:
      "any better way to do the route recording other than manual entry for everything?" Added
      `.raidleader route auto on [spacingYards]` / `auto off` -- while on, `TickRouteRecorderAutoSampling`
      (called from `playerbot_raid_leader_world::OnUpdate`) appends an unlabeled point of the current
      `.raidleader route type` whenever the recording player has moved at least `spacingYards`
      (default 5) from the last captured point, mirroring `RaidLeaderEngine`'s own Phase 2
      `RecordTraversalTrailPoint` breadcrumb pattern. Manual `.raidleader route mark [label]` still
      works and re-syncs the auto anchor. Dev-tool-only: touches only the recorder in
      `cs_playerbot_raid_leader.cpp`, zero changes to `RaidLeaderEngine.cpp` or any live raid
      behavior -- kept isolated deliberately since the user was mid-live-test of the traversal engine
      this session. Scope-depth-checked, build-unconfirmed, not yet used live.
  - [x] Tried end-to-end 2026-08-30: user re-recorded the whole Molten Core route with auto-sampling
        (608 points, real RALLY/TRASH type switching, 10 manual BOSS marks). Density and labeling
        came out usable -- see the v0.4.2 entry below.
- [x] **v0.4.2 (route data): real 608-point Molten Core route replaces the original 32-point one.**
      User re-recorded MC end-to-end with the new auto-sampling recorder and asked whether more
      could be done with it than transcribing raw points. Verified from the worldserver log: 608
      points, continuous index 0-607, no gaps/duplicates, no distance jump over 25yd between
      consecutive points (no teleport/skip artifacts), consistently map 409 / zone 2717. Real node
      types preserved this time instead of flattened to `Move`: 318 Trash, 287 Rally, 3 Move -- data
      Phase 3 traversal-priority work (the "prioritize our traverse system over nearby trash"
      hypothesis from the previous live-test session) will actually need. The 10 points marked
      `BOSS` (matches Molten Core's real 10-boss roster count exactly) were promoted to
      `RaidLeaderRouteNodeType::Boss` and labeled "Boss 1".."Boss 10" in walked order (indices 77,
      90, 174, 207, 244, 260, 320, 375, 427, 604) -- deliberately NOT matched to real boss names
      (Lucifron/Magmadar/Gehennas/Garr/Geddon/Shazzrah/Sulfuron/Golemagg/Majordomo/Ragnaros) since
      guessing which walked index is which boss from coordinates alone isn't something to do without
      confirming it, so that's left for the user to fill in in-game. Scope-depth-checked,
      build-unconfirmed, not yet used live.
  - [ ] Not yet done: user needs to rename each "Boss N" label to the real boss name once confirmed
        in-game (use `.raidleader route list` with the index numbers above to find each one).
  - [x] **Partially addressed by v0.4.3 below**: pull-target selection is now route-direction-aware
        (biases toward whichever eligible hostile is closest to a point ahead on the route). Still
        NOT done: RaidLeaderEngine still doesn't branch actual BEHAVIOR on node type (Trash vs Rally
        vs Boss vs plain Move don't do anything differently from each other yet -- Rally doesn't
        pause for regroup, Wait/Interact/Checkpoint/Complete aren't consumed for anything at all).
        v0.4.3 only changes WHICH nearby hostile gets pulled next, not what happens at each node
        type. That richer type-aware behavior is still the next real design pass, once there's time
        to do it properly rather than guess-fix live.
- [x] **v0.4.7 (traversal): a Main Tank identity change mid-run no longer leaves the new tank
      unsuppressed.** Found on the very next retest right after v0.4.6 shipped: "main tank has gone
      running off in distance" right after `state=pack-clear`. v0.4.6's own new `[RaidLeaderTrail]`
      debug log caught it directly -- `followSuppressed=true` the whole time Dorcal was tank, then
      `followSuppressed=false` for every point once Satillan took over (Dorcal presumably died and
      the Main Tank role moved). Root cause, confirmed from source: `SetMainTankFollowSuppressed`
      was only ever called from inside the "no pull target, nudge toward route node" branch, so a
      freshly-resolved different tank never got ITS OWN follow suppressed until the next no-target
      tick -- which can be indefinitely with a target locked/in range. An unsuppressed tank fights
      RaidLeader's own movement with its own normal follow-the-human strategy every AI tick -- same
      bug class v0.4.4 fixed for the original tank, reachable again through a handoff v0.4.4 never
      accounted for. Fix: the suppress call now also runs unconditionally at the top of
      `TickAutonomousTraversal` the instant the current Main Tank is resolved, every tick -- not
      lazily. `SetMainTankFollowSuppressed` was already idempotent and already migrated correctly on
      an identity change, so this is a minimal change (call it earlier/unconditionally), not a new
      mechanism. Scope-depth-checked, build-unconfirmed, not yet re-tested live.
  - [x] Live-retested this session and confirmed working: a fresh `Server.log` pull during a real
        Dorcal->Satillan handoff window showed `followSuppressed=true` consistently for the current
        tank throughout, no stuck/pause/re-handoff events.
  - [ ] Still open, not investigated: WHY the Main Tank role moved from Dorcal to Satillan in the
        first place -- whether that's Guild Progression's own backup-tank reassignment logic, a
        raid-leader-side re-election, or normal AzerothCore/Playerbots behavior when a flagged tank
        dies. Worth understanding eventually even though v0.4.7/v0.4.8 make the handoff itself safe
        either way.
- [x] **v0.4.9 (autonomous flow): `Go()` no longer forgets bosses this instance already killed.**
      Live-test finding on the first successful rebuild this session (v0.3.9's compile-error fix):
      "bugged expected lucifron but we at magmadar." `Server.log` confirmed `reason=unexpected-
      encounter detail=expected=Lucifron` firing against a real Magmadar pull, immediately followed
      by `state=follow-restored`. Root cause: Lucifron was already dead THIS SAME instance/lockout
      (an earlier retest's confirmed kill), but `Go()` unconditionally resets `expectedEncounterIndex`
      to 0 every `.raidleader go`, with no memory of which encounters were already cleared -- so the
      flow paused in surprise at the raid's real next fight. The resulting follow-restore (every pause
      reason does this, by design) sent the whole raid on a straight-line walk back toward the
      spectating leader's far-away position -- almost certainly the cause of two more reports from the
      same test, "now we run towards player through wall" and "in lava again, not sure coz trash was
      cleared already." Fixed at the source: a new per-instance `defeatedEncounterKeys` set (survives
      `Go()`'s own full state.flow reset, gated by instance id) records real kills from
      `EnterFlowRecovery`; `Go()` now skips `expectedEncounterIndex` forward past already-dead
      encounters for the current instance, and `BeginAutonomousFlow`'s own mismatch check got the
      same fallback for a mismatch surfacing without a fresh `Go()` in between -- only ever
      fast-forwards past a run of CONFIRMED kills, never anything else. `.raidleader version` ->
      v0.4.9. Scope-depth-checked, build-unconfirmed, not yet re-tested live (the user stopped the
      test session before a rebuild could pick this up).
  - [ ] Needs a live retest: re-issue `.raidleader go` mid-lockout after a boss is already dead and
        confirm the flow picks up at the right next encounter instead of pausing.
  - [ ] The "run towards player through wall" / "in lava again" reports are very likely fully
        explained by this fix (a false pause plus a raid-wide follow-restore across a huge distance),
        but that's an inference from the log, not a directly confirmed cause-and-effect -- worth
        watching for on the next test to make sure nothing else is also contributing.
  - [x] New from this same test: "not sure if we can detect but we need to be able to regroup" -- a
        way to detect a scattered/post-wipe raid and bring it back together. **Resolved by v0.4.10
        below, not built as its own feature** -- the user's own diagnosis was that a "detect and
        regroup" feature would just be treating the symptom; the real fix is that the raid should
        never scatter in the first place. See v0.4.10.
- [x] **v0.4.10 (traversal): pauses now hold the raid together in place instead of releasing it to
      native follow-the-human.** Same retest as v0.4.9 above, written up before v0.4.9 itself had even
      been picked up by a rebuild. User's own diagnosis: "i think the issue is the playerbot running
      back to player that just splits group up, if we fix this, we wont need to fix that." Confirmed
      from source: `ResetTraversalState` -- called on EVERY transition into Paused/Watching/Recovery,
      not just the v0.4.9 bug case -- unconditionally restored native follow for the Main Tank and
      every follower regardless of pause reason or leader distance, sending a scattered, uncoordinated
      walk-back through walls/hazards on any pause at all. Fix: `ResetTraversalState` takes a new
      `holdInPlace` parameter; `TransitionFlow` computes it true whenever the leader is spectating and
      the pause reason isn't the genuine "session-disabled" case. When true, the raid is held with the
      same real `+stay` strategy `MainTankDownStay` (v0.4.8) already uses, instead of ever releasing
      native follow -- so the raid never scatters to begin with. `Go()`'s own call site is unchanged
      (defaults to the old behavior; it starts fresh movement immediately). Non-spectating play is
      completely unchanged. `.raidleader version` -> v0.4.10. Scope-depth-checked, build-unconfirmed,
      not yet re-tested live.
  - [ ] Needs a live retest, alongside v0.3.9 and v0.4.9 (none of the three have been picked up by a
        rebuild yet as of this fix): pause mid-traversal while spectating far from the raid and
        confirm the raid holds in place (no scatter, no wall-running, no lava) instead of walking back.
  - [ ] Confirm the `+stay` hold is actually lifted again once the pause ends and a fresh `Go()` or
        resume happens -- `SetRaidStayForMainTankDown` is trusted to keep its own flag in sync across
        both branches, but this hasn't been watched live yet under the new holdInPlace path.
- [x] **v0.4.8 (traversal): a dead Main Tank now pauses movement and waits for it specifically,
      instead of a silent handoff.** Same session as v0.4.7, from the same retest that also produced
      the raid's first confirmed automated boss kill (Lucifron). "wipe again looks like MT ran off,"
      then "they left the main tank dead" -- still true a full boss pull later. Root cause: the "no
      live Main Tank" handling only reacts when NOBODY is flagged Main Tank at all; if a different
      bot gets flagged the instant the original dies, traversal silently keeps going with the
      replacement, leaving the original dead behind. Fixed per the user's own design (dead -> pause
      -> optional raid-wide `+stay` hold -> wait for THAT bot's own natural revival, no forced
      resurrection -> grace delay -> resume): the actively-used tank is now tracked by GUID and
      checked for death before `FindMainTankBot`'s own re-resolution can paper over it. New config:
      `MainTankDownGate`/`MainTankDownStay`/`MainTankDownResumeDelayMs`/`MainTankDownTimeoutMs`.
      `.raidleader version` -> v0.4.8. Compiled and ran a full live session this session (2026-08-30)
      alongside v0.4.9's fix -- the Main Tank never actually died during that run, so this mechanism
      specifically is still unexercised.
  - [ ] Needs a live retest: force (or wait for) the Main Tank to die mid-traversal and confirm
        movement actually pauses, `+stay` gets applied, and it resumes automatically (after the
        grace delay) once that same bot revives on its own.
  - [ ] Separately reported, not yet source-confirmed either way: "when they want to return to
        player the pathing is warping and teleportin with no real route." Checked
        `TickTraversalFollowerGlide` -- already real `MotionMaster` pathing, not a teleport, so this
        likely isn't this module. Needs a bot name + rough timestamp on the next occurrence.
  - [ ] Open design question the timeout fallback doesn't fully resolve: right now, after
        `MainTankDownTimeoutMs` gives up on the original tank, the raid just resumes with whichever
        Main Tank is available (possibly nobody, falling into the ordinary no-Main-Tank wait). Worth
        asking eventually whether a permanently-lost Main Tank should trigger something more
        deliberate (a chat notice naming who the new permanent tank is, for instance) rather than
        silently continuing.
- [x] **v0.4.6 (traversal): stuck trash targets no longer restore Main Tank follow or pause the
      flow.** Same session as v0.4.5 below. User tested/debugged live with ChatGPT while offline and
      handed back a written debug handoff: the Main Tank was still returning all the way to the human
      leader mid-run, and a locked Lava Annihilator that never reached combat paused the whole flow
      (`state=stuck` -> `state=follow-restored` -> flow paused `reason=traversal-target-stuck`), with
      a follower-glide log target confirmed to be the human leader's own position. Confirmed from
      source before fixing: the stuck-timeout branch really did restore the Main Tank's normal
      Playerbots follow (whose master is the human) and pause the flow on nothing more than one trash
      mob failing to engage in time -- backwards for the "zero further human input" architecture, and
      the likely reason the tank walked itself back to the leader. Fix: that branch no longer restores
      follow or pauses -- it drops the target, tells the raid, and falls through to normal
      retry/rescan with follow still suppressed; new `StuckCooldownMs` (30000ms default) puts the
      abandoned target on a cooldown so the next scan can't immediately re-lock and re-time-out the
      same mob. Also added optional `[RaidLeaderTrail]` debug logging per the handoff's own
      instrumentation request. Scope-depth-checked, build-unconfirmed, not yet re-tested live.
  - [ ] Needs a live retest per the handoff's own test plan: keep spectating through a full MC run,
        confirm the Main Tank never snaps back to the leader after a failed pull, confirm a stuck
        target (e.g. another Lava Annihilator) recovers automatically instead of pausing, and check
        `[RaidLeaderTrail]` logs (with `RaidLeader.Debug = 1`) for any trail point with a suspiciously
        small `distanceFromLeader` that would indicate the tank drifted back toward the human anyway.
  - [ ] Not yet built/verified: whether the handoff's secondary theory (a contaminated trail feeding
        follower-glide) was ever actually happening, independent of the stuck/pause bug fixed here --
        traversal ticking (trail recording and glide both) stops entirely once the flow is paused, so
        this may have been a downstream symptom of the same root cause rather than a separate bug, but
        that hasn't been confirmed with a live trail-log trace yet.
- [x] **v0.4.5 (traversal): gradual/slow-clear pacing between trash pulls, plus the no-Main-Tank
      chat spam fix.** Live-tested on the v0.4.4 build: "made it far" -- real progress this time --
      then the raid wiped. Screenshots showed four managed bots dead and "no live Main Tank bot"
      spammed dozens of times in raid chat. Root cause 1: there was no health/mana gate between
      pulls at all, only the ~2.5s combat-quiet timer -- a raid still low from the last pack could
      get chain-pulled straight into the next one. Fix: new `RequireRecovery` (default on) holds the
      next pull until every alive, same-instance managed bot clears `RecoveryMinHealthPct`/
      `RecoveryMinManaPct` (80/50 default) plus a flat `RecoveryExtraMs` pacing floor (4000ms
      default) -- the actual slow-clear dial. Root cause 2: the "no live Main Tank" notice reused
      `traversalRetryMs` as both a notify-flag and a retry delay, but that field resets to 0 by the
      same cycle it was meant to gate, so it was never really throttled -- fixed with a dedicated
      one-shot notify flag. Scope-depth-checked, build-unconfirmed, not yet re-tested live.
  - [ ] Needs a live retest: confirm the raid actually pauses/paces between packs instead of
        chain-pulling, and that a genuine wipe no longer spams chat (one notice, not dozens).
  - [ ] Not yet built: real wipe *recovery* (detecting the whole raid is down and prompting the
        leader to release/res/reform, vs. just pacing pulls for whoever's still up). This session's
        fix only prevents ordinary trash-to-trash chain-pulling from causing a wipe in the first
        place -- it does nothing once one has already happened.
- [x] **v0.4.4 (traversal): Main Tank no longer walks back to the leader after every pull -- the
      real "hard reset" loop fix.** Live-tested v0.4.3 immediately below and hit a bigger bug the
      same session: "we run back than back to main tank than back to player its a loop", "hard
      reset", "getting ahead now so its working just a call back keeps happening", "we get far than
      yep hard reset", "runnin back now" -- and the log confirmed it: distance to the next route
      waypoint climbing (SW ~66yd -> SW ~89yd) instead of shrinking. Root cause: hotfix1 (below)
      scoped the Main Tank's follow-restore to `mainTank->IsInCombat()`, but "follow" is a
      NON_COMBAT-only strategy, so restoring it during combat only takes effect the instant the
      fight ends -- and since Phase 1 removed the leader-distance clamp the same day, that
      post-combat follow window now drags the tank the FULL unclamped distance back to the leader
      every pull, before the next retry re-suppresses and nudges it forward again. Fix: stop
      restoring the tank's own follow here at all (Phase 2's whole point is the raid trails the
      tank, not the reverse) -- only genuine session-end still restores it. Followers get the
      matching fix: `RestoreCombatFollowerGlideFollow` (new) only restores a follower that is
      itself in combat, replacing the old blanket restore-everyone-on-any-combat call that had the
      identical over-broad trigger hotfix1 diagnosed for the tank but never patched for followers.
      Also likely explains the separate "coords are messed" report from the same session -- worth
      confirming on retest rather than assuming. Scope-depth-checked, build-unconfirmed, not yet
      re-tested live.
  - [ ] Needs a live retest to confirm the tank actually stops the return trip and the route
        waypoint distance shrinks monotonically (or close to it) instead of climbing.
  - [ ] Still open: whether the Main Tank ever legitimately needs "follow" restored mid-traversal
        for some edge case this fix didn't anticipate (e.g. a stuck-timeout recovery path) --
        removed the call outright rather than re-scoping it further, on the reasoning that Phase
        2's architecture doesn't want the tank following the leader at all during normal
        traversal; flag if a live retest surfaces a case where that turns out to be wrong.
- [x] **v0.4.3 (traversal): pull-target selection now biases toward the route's forward direction.**
      Live-test finding right after re-recording MC with v0.4.1/v0.4.2: "if u see we hit alot of
      routes before makin it anywhere" -- lots of "reached RALLY"/"reached TRASH" chat with no real
      forward progress behind it. Confirmed from source first: `TickRouteProgress` is pure narration,
      it never steers anything; `FindTraversalTarget` (the actual pull-target picker) had zero notion
      of route order, it always just grabbed whichever hostile was nearest to the tank's current
      position. Fixed: `FindTraversalTarget` now computes a point some distance ahead along the
      route (`ComputeRouteLookaheadAnchor`, new `RouteAnchorLookaheadDistance` config, default 60yd)
      and prefers whichever in-range, valid-attack-target hostile is closest to THAT over whichever
      is simply closest to the tank -- same scan radius and eligibility gates as before, so this only
      re-ranks already-eligible candidates, never widens what gets pulled. Falls back to the old
      plain nearest-hostile behavior when there's no route, `RouteAwareness`/lookahead is off, or
      nothing route-relevant is in range. Scope-depth-checked, build-unconfirmed, not yet re-tested
      live.
  - [ ] Needs a live retest on a fresh MC run to confirm the pull chain actually tracks the recorded
        route order noticeably better than before, and that pulls still resolve normally (this
        changes WHICH target gets picked, not how a pull itself is issued/retried/timed-out, but
        that's a claim, not yet a confirmed observation).
- [x] **v0.3.10: real fix for the Main Tank/leader follow-leash.** Confirmed from actual
      mod-playerbots source (`FollowMasterStrategy.cpp`, `FollowActions.cpp`) that "follow" is a
      standing strategy re-checked every AI tick against `formation->GetMaxDistance()`, not a
      one-time whisper -- the v0.3.7 tether-clamp only reduced the fight. A manual `co +move from
      group` whisper test (user's idea) did NOT fix it (that syntax is `BOT_STATE_COMBAT`-scoped
      in this module's own parser). Real fix: `PlayerbotAI::ChangeStrategy("-follow"/"+follow",
      BOT_STATE_NON_COMBAT)` -- a public API this module already calls directly elsewhere, not a
      whisper -- suppresses the Main Tank's follow strategy for the duration of a nudge and
      restores it on combat start / stuck-timeout / any traversal reset / session end.
  - [x] Live-retested 2026-08-29: confirmed working. `Server.log` showed the full expected
        sequence on the first GO attempt of the session -- `state=follow-suppressed` ->
        `state=trash-pull accepted=true` -> `state=pull-dragback` -> `state=follow-restored` the
        instant combat ended. Follow suppression and restoration are both genuinely working live,
        not just build-verified.
  - [ ] Open: whether `SuppressFollowOnNudge` interacts oddly with `DragMainTankTowardLeader`
        (the pull drag-back) -- that one-shot retreat currently does NOT suppress follow, since
        it's short and combat should start almost immediately after. Revisit if drag-back turns
        out to fight the leash too.
- [x] **v0.3.9 live-test fix: traversal near-wipe (target-lock).** `traversalTargetGuid` was
      tracked but never consulted -- every retry re-scanned for a target regardless of whether the
      previous pull had resolved, so a stuck Main Tank (separately reported: `.gps` showed
      `GroundZ: -100000`) let the crawl pull several separate MC packs at once with nothing tanking
      any of them. Fixed: locks one target, only retries it, and pauses with a chat message after
      `PullStuckTimeoutMs` (default 12s) if it never reaches real combat instead of retrying
      forever or scanning for something new.
  - [ ] Still needs a live retest, ideally including a deliberate stuck scenario to confirm the
        pause/chat message actually fires and is clear.
  - [ ] Open question, not yet addressed: what actually got the Main Tank stuck in the first place
        (`GroundZ: -100000` from `.gps`)? Could be ordinary MC terrain, could be the v0.3.7
        route-nudge/pull-drag-back clamped points (neither validates ground/vmap height, just
        interpolates X/Y and trusts `MotionMaster`'s own pathing to resolve it) sending it
        somewhere bad. Worth correlating the next stuck report's timestamp against nudge/drag-back
        log lines before assuming either is or isn't the cause.

## Live MC test findings (RAIDLEADERTESTFINDINGS.md) — v0.3.2, partially reverted by v0.3.3

- [x] Problem 1: Main Tank yo-yo — leader now continuously anchored to the Main Tank on every
      out-of-combat traversal tick instead of once after a quiet-window delay.
- [x] "Restored on pause/stop/wipe/complete" — all traversal latch state now resets centrally via
      `ResetTraversalState()` on every transition into Paused/Watching/Recovery. (This part is
      unaffected by the v0.3.3 hotfix and still stands.)
- [x] Problem 2: silent no-target stall — `state=no-target` now always logs (scan radius, retry
      delay, consecutive streak), not just under `RaidLeader.Debug`. (Also unaffected by v0.3.3.)
- [x] Problem 3 (stop-gap only): after N consecutive no-target scans, nudge the Main Tank forward
      along its facing and rescan (`Traversal.NoTargetAdvanceAfter`/`AdvanceStepDistance`, 0
      disables). This is NOT the real fix — no line-of-sight/ledge awareness.
- [ ] **v0.3.3 HOTFIX, live-tested 2026-08-29 (from the raid entrance, not mid-instance):** the
      Problem 1 fix and the Problem 3 stop-gap both used a raw `NearTeleportTo` with no
      ground-height validation of the destination point — this put the human leader through the
      floor and made the Main Tank appear to warp around. Both `AdvanceLeaderToMainTank` and
      `AdvanceMainTankForward` are now hard no-ops (not just reconfigured) regardless of their
      config values. **Problem 1 (MT yo-yo) is UNFIXED again as a direct result** and needs a
      real, non-teleport approach: at minimum a ground-height check (`Map::GetHeight()` or
      equivalent) before moving anyone, and ideally driving the leader/tank via `MotionMaster`
      (a real walk) instead of any teleport at all. Do this before re-enabling either mechanism.
- [x] **Spectate mode (v0.3.4):** `.raidleader spectate [on|off]` for observe-only autonomous runs
      -- damage-immune/untargetable, no leader-participation requirement in readiness/pull checks,
      deliberately zero movement/teleport component (see the v0.3.3 incident just above).
- [x] **Route recorder tool (v0.3.3):** `.raidleader route start/type/mark/undo/list/dump/cancel`
      lets a GM walk a raid's real path and capture waypoints in-game, printed as copy-pasteable
      `[RaidLeaderRoute]` lines (and mirrored to the worldserver log). This is the capture tool,
      not the catalog structure or the runtime consumer of the data — see the next item.
- [x] **Problem 3, real movement (v0.3.6): the Main Tank now walks the recorded route.**
      `MotionMaster::MovePoint` (real navmesh pathing, confirmed public via `Unit::GetMotionMaster`)
      nudges the Main Tank toward the current route waypoint on a no-target stall -- the same
      trigger the old removed teleport nudge used, kept infrequent on purpose so it doesn't fight
      Playerbots' own AI. Only ever moves the Main Tank bot, never the human leader. Combined with
      v0.3.5's arrival-based progress tracking this walks the whole recorded route node by node
      over repeated stalls. `RaidLeader.AutonomousFlow.Traversal.RouteNudgeEnabled` toggles it.
  - [x] **v0.3.7 live-test fix: it WAS still fighting Playerbots.** "Kept infrequent so it doesn't
        fight Playerbots' AI" turned out not to be enough -- `Server.log` showed the nudge
        re-issued 30+ times at the same node while the Main Tank visibly yo-yo'd back toward the
        leader (Playerbots' own follow-the-master leash reasserting itself every AI tick), and on
        the rare retry it got far enough to actually reach a node, it started pulling trash alone,
        separated from the raid. Fixed by tethering the nudge target to
        `RaidLeader.AutonomousFlow.Traversal.RouteNudgeMaxLeaderDistance` (default 30) yards from
        the leader's live position instead of the raw (possibly far-off) node coordinates.
  - [ ] Still all `MOVE` nodes from the one MC recording so far -- once a route has real
        `BOSS`/`TRASH` marks, traversal could use them for target selection too, not just as a
        walk-to point when nothing's nearby.
- [x] **v0.3.7 (user request): drag trash pulls back toward the raid.** After a trash pull is
      accepted, the Main Tank retreats a one-shot `RaidLeader.AutonomousFlow.Traversal.PullDragBackDistance`
      (default 12) yards toward the leader's current position before Playerbots' own combat AI
      takes over -- "not all the way though, just after grab target move back a little." Trash
      only; catalog boss pulls keep their authored positioning.
  - [ ] Still needs a live retest -- untuned distance/timing, single MotionMaster order right after
        `DoSpecificAction("pull my target", ...)`, no verification yet of how it interacts with the
        very start of the Main Tank's actual attack.
- [x] **Spectate through your own alt (v0.3.6): `.raidleader spectatebot <name>`.** The user's
      original spectate ask ("playerbot would control your character and you have free camera
      movement") turned out to not be supported by mod-playerbots as-is (`AddPlayerBot` refuses a
      target that's already connected/in-world) and would require patching Playerbots itself,
      which this project avoids for repack-maintenance reasons. This is the safe alternative: bring
      in an offline alt as a normal bot, then `Player::SetViewpoint` the leader's camera onto it.
      Includes a `PlayerScript::OnPlayerLogout` hook so the viewpoint is always detached before the
      proxy's `Player` object could be destroyed (crash prevention, not just cleanup).
- [x] **Problem 3, real fix (first pass, v0.3.5): authored per-raid route nodes.** (1) Designed
      the `RaidLeaderRouteNode`/`RaidLeaderRoute` data structure (ID, type, X/Y/Z, arrival radius,
      next-node index) in `RaidLeaderCatalog.h`, matching the RALLY/MOVE/TRASH/BOSS/INTERACT/WAIT/
      REGROUP/CHECKPOINT/COMPLETE model. (2) Loaded the user's real 32-point MC recording (route
      key `mc`, pulled from the worldserver log since `dump` only prints to chat) into
      `RaidLeaderRouteCatalog.cpp`. (3) Traversal now tracks progress along it read-only
      (`TickRouteProgress`) and uses it for leader advisory text on a no-target stall (bearing +
      distance to the next waypoint) -- but does NOT yet drive pulls/movement node-by-node; trash
      is still found via the existing nearest-hostile scan. Still open:
  - [ ] All 32 recorded MC points are plain `MOVE` with numeric labels -- no authored
        `RALLY`/`BOSS`/`TRASH` marks yet. A second walkthrough with real type marks would let a
        future version do more with this data (e.g. announce "approaching Lucifron" instead of
        just logging progress).
  - [ ] Make traversal actually consume the route node-by-node for target selection/pulls, not
        just advisory text, once there's a route with real BOSS/TRASH marks to drive off of.
      Guiding rule (user's own): "the route tells Raid Leader where to go, the crawler tells it
      what to fight along the way, Playerbots tells each character how to fight it."
- [ ] Get a real `docker compose build` + in-game re-test of the v0.3.2 fixes (MT anchor
      behavior, no-target logging/nudge) — written and scope-checked but not build-confirmed.

# Roadmap

- [x] **Deployment fix (2026-08-30): live server config was stuck on a stale template, unrelated to
      code.** Investigating the "hard reset"/idle-bot symptoms turned up `Server.log` warnings
      (`Config: Missing property X in config file ...`) for nearly every `RaidLeader.*` option.
      Root cause: the deployed `env/dist/etc/modules/mod_playerbot_raid_leader.conf` and
      `.conf.dist` had never been refreshed past a very early build — everything from the v0.3.3
      hotfix onward (`RouteAwareness`, `RouteAnchorLookaheadDistance`, `RouteNudgeEnabled`,
      `SuppressFollowOnNudge`, the whole Phase 2 trail/follower-glide block, etc.) was silently
      running on hardcoded C++ defaults, never the documented `.conf.dist` values, this entire
      project. The C++ defaults happened to match intent so this wasn't provably the traversal-loop
      root cause (v0.4.4 above is), but it did mean `RaidLeader.Debug` could never be flipped on to
      actually see what the engine was doing. Fixed by writing the full, current template content
      into both deployed files directly via the device bridge and turning `RaidLeader.Debug` on for
      the next restart, since there's no in-game runtime toggle. **Still unresolved: why the normal
      module-conf deploy/rebuild step isn't re-syncing these files — worth asking the user what
      their rebuild command actually is, so this doesn't silently drift again after the next `.dist`
      edit.**
- [x] Fix the v0.3.0 `FindTraversalTarget` Docker compile failure (`Creature::SelectNearestTarget()`
      called on a `Player*`). See CHANGELOG v0.3.1.
- [ ] Run the real `docker compose build ac-worldserver` to confirm the fix compiles clean end to
      end and no further error follows in the same translation unit.
- [ ] Compile/test against the exact Playerbots commit used by the target server.
- [x] Add the initial guarded MC/BWL ready/pull/combat/recovery/next-encounter flow.
- [x] Automate Razorgore's orb/egg activation and Vaelastrasz's opening dialogue with bounded ownership.
- [ ] Add encounter spell/aura/event detector abstraction.
- [ ] Replace optional Nefarian HP heuristic with exact Phase-3 detection.
- [ ] Detect Shade of Aran Flame Wreath persistence after boss death and hold/release bots safely.
- [ ] Add Nightbane takeoff/landing staging automation.
- [ ] Add Kael'thas advisor state machine and automatic dead-bot `equip weapon` recovery.
- [ ] Add Prince Infernal path-block/stuck detection.
- [ ] Add Vashj Tainted Core failure recovery.
- [ ] Add per-raid traversal/staging profiles (Dungeon Clear-style navigation layer).
- [ ] Read actual Playerbots Wrath raid strategy source and build source-backed Ulduar/ICC/OS/EoE overlays.
- [ ] Add telemetry command showing current boss, phase signals, bot roles and commands issued.
- [ ] Add optional integration handshake with mod-optimal-bot-raid.
