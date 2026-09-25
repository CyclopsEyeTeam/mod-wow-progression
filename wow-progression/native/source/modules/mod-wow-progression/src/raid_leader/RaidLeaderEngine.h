#pragma once

#include "ObjectGuid.h"
#include "RaidLeaderCatalog.h"
#include "RaidLeaderFlowPolicy.h"

#include <deque>
#include <map>
#include <set>
#include <string>
#include <vector>

class Creature;
class Player;
class Unit;

// Read-only live state exported to the combined WoW Progression status
// publisher. Raid Leader remains the sole owner of raid-flow semantics; the
// launcher never reconstructs encounter progress from raw database rows.
struct RaidLeaderStatusSnapshot
{
    uint32 leaderGuidLow = 0;
    std::string raidKey;
    std::string raidName;
    std::string phase;
    std::string nextObjective;
    uint32 bossesComplete = 0;
    uint32 bossesRequired = 0;
    bool active = false;
};

struct RaidLeaderReadiness
{
    uint32 managedBots = 0;
    uint32 readyBots = 0;
    uint32 aliveBots = 0;
    uint32 combatBots = 0;
    uint32 tooFarBots = 0;
    ObjectGuid mainTankGuid;
    std::string blocker;
};

// v0.4.5: result of ComputeTraversalRecovery -- a lightweight "is the raid fit to pull again" check
// for trash traversal, separate from RaidLeaderReadiness above (that one requires a boss target and
// explicit leader-targeting semantics that don't apply between pulls). Dead bots are excluded from
// the health/mana counts entirely (see the .cpp) rather than treated as failing them, so a single
// bot still en route from a graveyard can't wedge recovery open forever by itself -- true wipe
// recovery (release/res/reform) is a separate, not-yet-built concern; this only paces ordinary
// trash-to-trash pulls.
struct RaidLeaderTraversalRecovery
{
    bool ok = false;
    uint32 managedBots = 0;
    uint32 aliveBots = 0;
    uint32 belowHealthCount = 0;
    uint32 belowManaCount = 0;
};

struct RaidLeaderFlowRuntime
{
    RaidLeaderFlowPhase phase = RaidLeaderFlowPhase::Watching;
    std::string raidKey;
    std::string profileKey;
    ObjectGuid bossGuid;
    ObjectGuid pullerGuid;
    uint32 phaseElapsedMs = 0;
    uint32 readyStableMs = 0;
    uint32 combatQuietMs = 0;
    uint32 recoveryStableMs = 0;
    uint32 encounterIndex = 0;
    uint32 expectedEncounterIndex = 0;
    bool sequenceActive = false;
    bool raidComplete = false;
    bool defeated = false;
    // Guild Progression's acknowledged 40-player run identity. Zero means this is a standalone
    // Raid Leader run with no managed guild handoff.
    uint32 guildProgressionRaidSessionId = 0;
    // v0.4.14: one-shot escalation when a normal boss pull reaches the target but fails to establish combat.
    bool pullAttackFallbackIssued = false;
    // v0.5: a declined boss pull is re-evaluated through the normal readiness window instead of
    // permanently pausing the raid on the first transient Playerbots refusal.
    uint32 pullCommandRejectCount = 0;
    // v0.5: closing-distance sample for a patrolling boss. A moving flag alone cannot tell whether
    // the boss is approaching, crossing, or walking away from the raid.
    ObjectGuid bossApproachSampleGuid;
    float bossApproachLastDistance = 0.0f;
    bool bossApproachSampleValid = false;
    uint32 bossApproachRetreatCooldownMs = 0;
    ObjectGuid scriptedControllerGuid;
    // Razorgore Phase 1 keeps one egg selected until it is actually consumed. Recomputing the
    // nearest egg while he is moving can alternate between two eggs and leave him stationary.
    ObjectGuid scriptedEggGuid;
    float scriptedEggLastDistance = 0.0f;
    uint32 scriptedEggNoProgressCount = 0;
    uint32 scriptedActionCooldownMs = 0;
    bool scriptedStartIssued = false;
    uint32 scriptedInteractionAttemptCount = 0;
    bool scriptedObjectiveDetected = false;
    bool scriptedControlConfirmed = false;
    bool scriptedEncounterStartedLogged = false;
    ObjectGuid scriptedEscortTargetGuid;
    bool scriptedEscortAttackIssued = false;
    bool scriptedEscortStagingIssued = false;
    bool scriptedEscortStagingReached = false;
    // Some scripted starts happen before the catalog boss exists. Ragnaros is summoned only
    // after the Main Tank speaks to the defeated, friendly Majordomo at the final route gate.
    uint32 pendingActivationElapsedMs = 0;
    bool pendingActivationStarted = false;
    uint32 wipeRecoveryElapsedMs = 0;
    bool wipeRecoveryActive = false;
    bool wipePlayerRecoveryAttempted = false;
    bool wipePlayerRecoveryUnavailable = false;
    // Bounded exception to strict combat yield for a catalog-opted-in roaming boss accidentally
    // acquired before its planned pull. Only the Main Tank is moved, toward recorded safe ground.
    bool unexpectedPickupFallbackActive = false;
    bool unexpectedPickupFallbackAttackIssued = false;
    ObjectGuid unexpectedPickupFallbackTankGuid;
    uint32 unexpectedPickupFallbackElapsedMs = 0;
    uint32 unexpectedPickupFallbackCooldownMs = 0;
    float unexpectedPickupFallbackX = 0.0f;
    float unexpectedPickupFallbackY = 0.0f;
    float unexpectedPickupFallbackZ = 0.0f;
};

struct RaidLeaderConfig
{
    bool enable = true;
    // v0.5 controller boundary. Travel, scanning, formation and pull selection belong to Raid
    // Leader; combat belongs entirely to Playerbots.
    bool simplifiedV05 = true;
    bool strictCombatYield = true;
    bool formationEnabled = true;
    float formationArrivalRadius = 3.0f;
    float formationLateralSpacing = 3.0f;
    uint32 updateIntervalMs = 500;
    bool announceEncounter = true;
    bool advisoryMessages = true;
    bool automateDocumentedCommands = true;
    bool restoreStrategies = true;
    uint32 encounterLostGraceMs = 10000;
    uint32 curatorEvocationManaPct = 5;
    bool lurkerAutoEquipUpgrade = true;
    uint32 nefarianPhase3HealthPct = 0;
    bool autonomousFlowEnable = true;
    bool autonomousFlowRequireGo = true;
    // Expose raid-flow completion through the sibling Guild Progression subsystem's public manager
    // interface. This flag allows disabling the notification without weakening subsystem ownership.
    bool guildProgressionCompletionHookEnabled = true;
    // A successfully completed, acknowledged Guild Progression raid remains assembled long enough
    // to loot, then releases only the managed roster through Guild Progression's own dismissal
    // queue. Standalone Raid Leader groups are never auto-dismissed.
    bool guildProgressionAutoDismissEnabled = true;
    uint32 guildProgressionAutoDismissDelayMs = 60000;
    uint32 flowReadyStableMs = 3000;
    uint32 flowReadyTimeoutMs = 60000;
    uint32 flowPullTimeoutMs = 15000;
    uint32 flowScriptedActivationTimeoutMs = 300000;
    uint32 flowScriptedActionIntervalMs = 1500;
    uint32 flowScriptedInteractionMaxAttempts = 8;
    uint32 flowRecoveryStableMs = 5000;
    uint32 flowRecoveryTimeoutMs = 120000;
    bool flowWipeRecoveryEnabled = true;
    uint32 flowWipeRecoveryDeadPct = 50;
    uint32 flowWipeRecoveryDelayMs = 10000;
    // v0.4.17: casualty recovery. Dead managed bots no longer hard-block boss recovery; Raid Leader
    // can tell them to release once and continue the run with surviving members rather than pausing
    // forever for an unreachable corpse.
    bool flowRecoveryReleaseDeadBots = true;
    bool flowRecoveryContinueWithSurvivors = true;
    // v0.4.26: grouped Playerbots have no reliable autonomous graveyard return path while Raid Leader
    // owns the raid. Track casualties and, after a bounded grace period, revive + return them to a
    // safe point on the active MT trail. Rescue only executes out of combat.
    bool casualtyReintegrationEnabled = true;
    uint32 casualtyReintegrationTimeoutMs = 30000;
    float casualtyReintegrationTrailLagDistance = 30.0f;
    uint32 flowReadyMinHealthPct = 90;
    uint32 flowReadyMinManaPct = 75;
    float flowReadyMaxDistance = 60.0f;
    bool flowRequireAllManagedBotsReady = true;
    // v0.4.38 boss safety, answering "if boss found make sure no surrounding mobs before boss pull,
    // if boss moving always safe pull etc": two new EvaluateFlowReadiness gates, both the LAST check
    // right before a boss pull commits -- deliberately later than and independent of the existing
    // v0.4.21 BOSS-AREA SANITATION gate (which only blocks entering BeginEncounter in the first
    // place). Real time passes between those two moments, long enough for trash to wander back or a
    // patrolling boss to start moving again.
    bool flowBossSurroundingMobsGateEnabled = true;
    float flowBossSurroundingMobsRadius = 20.0f;
    uint32 flowBossSurroundingMobsMaxCount = 5;
    bool flowBossMovingSafePullEnabled = true;
    // A patrolling boss that is genuinely closing on the Main Tank causes the whole managed raid
    // to give ground over the tank's recorded safe trail. This is READY-only; the first combat flag
    // cancels Raid Leader movement and leaves Playerbots in sole control.
    bool flowBossApproachRetreatEnabled = true;
    float flowBossApproachRetreatTriggerDistance = 45.0f;
    float flowBossApproachRetreatStepDistance = 8.0f;
    float flowBossApproachClosingToleranceDistance = 0.25f;
    uint32 flowBossApproachRetreatCooldownMs = 1500;
    bool flowUnexpectedPickupFallbackEnabled = true;
    float flowUnexpectedPickupFallbackDistance = 30.0f;
    float flowUnexpectedPickupFallbackArrivalRadius = 4.0f;
    uint32 flowUnexpectedPickupFallbackMaxMs = 12000;
    uint32 flowUnexpectedPickupFallbackReissueMs = 750;
    bool traversalEnable = true;
    float traversalScanRadius = 70.0f;
    // If incidental aggro begins while the Main Tank is still travelling to an intended target,
    // cancel that obsolete approach and assign the tank once to the creature actually fighting
    // the raid. This is an ownership handoff, not continuing Raid Leader combat control.
    bool traversalDivertOnIncidentalAggroEnabled = true;
    // v0.4.3 (2026-08-30, live-test finding -- "we hit a lot of routes before making it anywhere"):
    // how far ahead (yards, walked along the authored route's own point-to-point distances, not a
    // fixed node count) FindTraversalTarget looks when biasing pull-target selection toward the
    // route's forward direction. See ComputeRouteLookaheadAnchor. Only used when
    // traversalRouteAwareness is also true; 0 disables the bias (falls back to the plain
    // nearest-to-tank scan this project always used before this version).
    float traversalRouteAnchorLookaheadDistance = 60.0f;
    // v0.4.38, direct user request ("calculate targets on the fly ... detecting multiple packs,
    // example if we have 2 mobs at 20 yards only direct attack, if its 2 mobs at 20 yards and
    // another 2 at 35 it will pull the 2 mobs from 20 yard back"): FindTraversalTarget previously
    // only ever converged on the single nearest hostile with no notion of "packs" at all. When
    // enabled, FindTraversalTargetPackAware clusters every hostile in traversalScanRadius by mutual
    // proximity (traversalPackClusterRadius) and pulls from the nearest-scoring pack rather than the
    // single nearest individual -- the literal 20yd-vs-35yd example. Off restores the exact
    // pre-v0.4.38 single-nearest scan.
    bool traversalPackAwareEnabled = true;
    float traversalPackClusterRadius = 12.0f;
    // v0.4.40, direct user observation while live-testing v0.4.38's pack-aware targeting ("it has
    // lava annihilator selected but other mobs close by prob at a closer distance ... raidleader
    // mobdetection is constantly scanning for mobs and selecting relative to travel path but with a
    // allowed clear distance, so it should in theory clear atleast the fire lord guy before
    // annihilator"): v0.4.38's pack scoring ranked purely by Euclidean distance to a single fixed
    // point 60yd ahead on the route (traversalRouteAnchorLookaheadDistance) -- a pack sitting right
    // next to that one point could out-score a genuinely EARLIER, un-cleared pack along the actual
    // path. When enabled, packs are instead scored primarily by how far ALONG the route (from the
    // tank's current progress) their nearest-to-path member projects to -- the earliest unresolved
    // pack wins, not whichever happens to sit closest to one arbitrary lookahead point. See
    // ProjectPointOntoRoute. Falls back to the existing anchor-distance scoring whenever no pack
    // projects within traversalRouteClearDistance of the path at all (no route for this map, or
    // genuinely nothing near the corridor) -- this can never newly stall a tank the anchor-only
    // scoring wouldn't already have stalled.
    bool traversalRouteOrderAwareEnabled = true;
    // Yards. How far off the recorded path line a pack may sit and still be treated as "blocking
    // the route" for ordering purposes -- the user's own "allowed clear distance." A pack further
    // off to the side than this is not preferred purely for being earlier along the path; it falls
    // back into the anchor-distance scoring instead, same as if route-order-awareness found nothing.
    float traversalRouteClearDistance = 30.0f;
    uint32 traversalCombatQuietMs = 2500;
    uint32 traversalRetryMs = 2000;
    // v0.4.5 (2026-08-30, live-test finding -- "made it far" then a full raid wipe, screenshots
    // showing four managed bots dead and the raid stuck spamming "no live Main Tank bot"):
    // confirmed from source that nothing between the combat-quiet check and the pack-clear reset
    // in TickAutonomousTraversal ever looked at a single health or mana value -- the instant
    // traversalCombatQuietMs elapsed, the loop went straight back to scanning for and pulling the
    // next pack regardless of how beat-up the raid still was. The boss-encounter GO flow has its
    // own Ready guards (flowReadyMinHealthPct/flowReadyMinManaPct below) but those only ever gated
    // entering combat with a catalog boss, never ordinary trash traversal. When true, the same kind
    // of health/mana check gates leaving the post-combat quiet window here too -- see
    // ComputeTraversalRecovery. Set to false to go back to the old "quiet timer only" pacing.
    bool traversalRequireRecovery = true;
    // Minimum health%% every alive, same-instance managed bot must have before the next pull is
    // allowed. Deliberately its own knob rather than reusing flowReadyMinHealthPct -- trash pacing
    // and "may I pull the boss" are different questions and may want different thresholds.
    uint32 traversalRecoveryMinHealthPct = 80;
    // Minimum mana%% for any alive, same-instance managed bot that actually has a mana pool
    // (non-mana classes are never checked). 0 disables the mana half of the gate.
    uint32 traversalRecoveryMinManaPct = 50;
    // Flat minimum pacing floor, in milliseconds, applied ON TOP OF traversalCombatQuietMs and the
    // health/mana gate above -- even a raid that is instantly back to full health/mana after a pull
    // still waits at least this long before the next one. This is the actual "gradual/slow clear"
    // dial: raise it for a slower, more deliberate crawl, lower (or 0) it to pull again as soon as
    // the raid is topped off. Counted from the moment combat goes quiet, not from when recovery
    // finishes, so it does not stack with a raid that was already slow to heal up.
    uint32 traversalRecoveryExtraMs = 4000;
    // v0.4.6 (2026-08-30, debug handoff from a session run while offline, confirmed against source
    // before acting on it): the old stuck-target fallback (PullStuckTimeoutMs elapsed with no real
    // combat) restored the Main Tank's normal Playerbots "follow" and paused the whole flow,
    // requiring a manual '.raidleader go' to resume -- confirmed from source this directly
    // contradicts the "zero further human input" architecture the user asked for, and restoring
    // follow specifically is what let the tank walk back toward the human/leader ("return-to-
    // player" report this handoff diagnosed). Fix: a stuck target is now dropped and traversal
    // keeps going (rescans on the next retry) instead of pausing, with follow staying suppressed
    // the whole time. This value is how long (ms) the abandoned target stays excluded from being
    // re-selected, so an unreachable/bugged mob doesn't just get re-locked and time out again in an
    // identical loop -- see RaidLeaderState::traversalStuckCooldowns.
    uint32 traversalStuckCooldownMs = 30000;
    // v0.3.3: BOTH of AdvanceLeaderToMainTank and the no-target-advance nudge below are
    // currently no-ops in the engine regardless of these values -- live testing 2026-08-29 found
    // the underlying raw NearTeleportTo (no ground-height validation) put the human leader
    // through the floor at the raid entrance. Defaults flipped to off/0 here to match reality;
    // do not flip them back on without a real, ground-validated replacement implementation.
    bool traversalAdvanceLeaderToMainTank = false;
    float traversalLeaderAnchorDistance = 25.0f;
    // Consecutive empty FindTraversalTarget scans before the (currently disabled, see above)
    // fallback would nudge the Main Tank forward and rescan. 0 = inert.
    uint32 traversalNoTargetAdvanceAfter = 0;
    // Distance in yards the (currently disabled) fallback nudge would move the Main Tank.
    float traversalAdvanceStepDistance = 15.0f;
    // v0.3.5: authored per-raid route nodes (RaidLeaderCatalog.h / RaidLeaderRouteCatalog.cpp).
    // Read-only: this only drives progress logging and leader advisory text, never movement --
    // see TickRouteProgress in RaidLeaderEngine.cpp.
    bool traversalRouteAwareness = true;
    // v0.3.6: on a no-target stall, nudge the Main Tank (a bot -- never the human leader) toward
    // the upcoming authored route waypoint using MotionMaster::MovePoint (real, ground/navmesh-
    // aware pathing -- not the raw NearTeleportTo removed in the v0.3.3 HOTFIX). Only fires when
    // FindTraversalTarget already found nothing nearby, same trigger the old (also removed)
    // AdvanceMainTankForward used, so it never competes with Playerbots' own AI outside that idle
    // moment. Requires traversalRouteAwareness to also be on (needs the route data).
    bool traversalRouteNudgeEnabled = true;
    // v0.3.7 introduced this as a cap on how far (in yards) the route-nudge target may sit from
    // the LEADER's live position, to stop the Main Tank scanning/pulling alone far from the raid.
    // v0.4 PHASE 1 (2026-08-30, WOWRAIDLEADERDESIGN.md section 9a) REMOVED its use in
    // NudgeMainTankTowardRouteNode: live-tested 2026-08-30, the clamp's reference point (the
    // leader's live position) never advances once combat quiets down -- AdvanceLeaderToMainTank
    // has been a no-op since v0.3.3 -- so on any route leg longer than this distance the tank got
    // nudged to the exact same clamped point forever and could never progress. Pull acceptance
    // never depended on this value (IssueMainTankPull has no leader-distance check of its own), so
    // removing it from travel adds no combat risk. The field/config key are left in place, still
    // loaded, in case a future follow-mechanism (see section 9a's open "how does the raid keep up"
    // decision) needs a leader-distance figure for something else. Currently: read, unused.
    float traversalRouteNudgeMaxLeaderDistance = 30.0f;
    // v0.3.7 (user request, live-tested 2026-08-29): "not all the way though, just after grab
    // target move back a little" -- right after the Main Tank's trash pull is accepted, drag it
    // this many yards back toward the leader's current position (one-shot MotionMaster::MovePoint,
    // never continuous) so the fight starts a bit closer to the rest of the raid instead of
    // wherever FindTraversalTarget happened to find the pack. This is NOT full combat positioning
    // -- Playerbots' own combat AI takes back over as soon as it starts actually fighting, this
    // just nudges the opening step. Only fires for trash pulls, never catalog boss pulls (bosses
    // keep their authored positioning). 0 disables it.
    float traversalPullDragBackDistance = 12.0f;
    // v0.4.27: AUTO pull policy. Raid Leader chooses Direct / PullBack / Safe from live
    // distance, LOS, local hostile proximity and authored Risk metadata. Manual route metadata
    // remains an override/bias; ordinary pulls need no per-pack authoring.
    bool traversalAutoPullEnabled = true;
    float traversalAutoPullDirectMaxDistance = 25.0f;
    float traversalAutoPullNearbyHostileRadius = 18.0f;
    float traversalAutoPullSafeDistance = 45.0f;
    // v0.4.29 (user live-test finding, same run as the aggro-redirect fix below: "lots of pulling
    // and running back with no need to"): traced the retreat call site (IssueMainTankPull's
    // accepted branch) against the v0.4.27 policy assignment just above it. PullBack is chosen
    // exactly when NONE of the risk signals fired (not Risk-flagged, has LOS, not crowded, under
    // SafeDistance) -- distance alone was ">DirectMaxDistance", nothing else. Retreating after a
    // PullBack pull was never actually isolating the tank from a detected danger, because none was
    // detected -- it fired on every single medium-distance pull regardless, which on a route with
    // lots of 25-45yd pulls (most of MC) is exactly "pulling and running back" on packs that were
    // never actually risky. Still fully configurable via
    // RaidLeader.AutonomousFlow.Traversal.AutoPull.PullBackRetreatDistance for anyone who wants the
    // old behavior back.
    float traversalAutoPullBackRetreatDistance = 0.0f;
    // v0.4.32 (2026-08-31, user live-test findings: "still not much logic in tank either, always
    // wants to pull back it seems" + a log-confirmed example -- Lava Surger selected with other
    // mobs nearby, "went weird with pathing"): this retreat call fires from IssueMainTankPull's
    // ACCEPTED branch, i.e. after Playerbots has already been told "pull my target" and started
    // its own chase/combat movement. Walking the tank backward along the trail at that exact
    // moment fights that movement directly -- literally the same class of bug the v0.4.29 comment
    // above diagnosed for PullBack, just on the Safe policy's own separate retreat distance, which
    // was never touched. Since AutoPullPolicy::Safe is reached for FOUR different reasons (Risk
    // node, no LOS, over SafeDistance, OR genuinely crowded -- see the policy assignment below) and
    // the retreat used to fire unconditionally for all four, most "Safe" pulls had no actual nearby
    // add to justify fighting Playerbots' movement over. Two changes: (1) the retreat itself is now
    // only issued from the accepted-pull branch when the pull was ALSO flagged crowded
    // (autoPullCrowded) -- a real second hostile detected near the pull target -- not merely for
    // distance/LOS/Risk-node reasons alone; (2) the default distance drops 18.0f -> 0.0f to match
    // the PullBack precedent, since even a genuinely crowded retreat was found to fight Playerbots'
    // chase the same way -- pre-commit caution (the Safe/Risk cautious-approach nudge branches,
    // still fully active) is the correct place to slow a dangerous pull down, not a post-accept
    // fight over the tank's movement. Still fully configurable via
    // RaidLeader.AutonomousFlow.Traversal.AutoPull.SafeRetreatDistance for anyone who wants it back.
    float traversalAutoPullSafeRetreatDistance = 0.0f;
    float traversalAutoPullSafeAdvanceStepDistance = 8.0f;
    // v0.4.33 (2026-08-31, this session, user direction after the Flame Imp manual-route detour:
    // "if we forget the imps and build our auto safety tests around the imps, itll be good footing
    // we wont have many further issues... carrying on working on raid leader in ways you see best
    // for the automation mission goal"): autoPullCrowded above only ever answered "is there at
    // least one other hostile nearby" -- true/false, no notion of HOW crowded. A genuinely linked
    // pack (the Flame Imp room's whole design, and the reason no client-side pull heuristic can
    // prevent its chain-aggro in the first place -- see v0.4.29's own comment) can run anywhere
    // from 2 to 6+ mobs on the same target; the old boolean treated a two-mob pull and a six-mob
    // pull identically. This generalizes the imp-room lesson into a reusable system instead of more
    // room-specific hardcoding: a real headcount (CountNearbyHostiles) feeds both the existing
    // crowded/Safe-policy signal (unchanged -- still fires on just one nearby hostile) and a NEW,
    // separate large-pack readiness gate below, so a detected large pack specifically requires the
    // raid to be closer to full health/mana than an ordinary pull before Raid Leader commits to it.
    uint32 traversalAutoPullLargePackSize = 3;
    bool traversalAutoPullLargePackReadinessGate = true;
    // Deliberately stricter than traversalRecoveryMinHealthPct/ManaPct (the general between-pack
    // pacing floor, default 80/50) -- pulling a 4-6 mob linked pack while the raid is merely at the
    // ordinary recovery floor is a materially worse bet than pulling one trash mob at that floor.
    uint32 traversalAutoPullLargePackMinHealthPct = 90;
    uint32 traversalAutoPullLargePackMinManaPct = 60;
    // v0.4.35 (2026-08-31, user idea: "main tank to be in front of raid with the mob so group
    // should be behind main tank"): a real positioning safety check, not just a health/mana one.
    // Immediately before Raid Leader commits an autonomous trash pull, every living, same-map/
    // instance managed raid member (other than the Main Tank) must be no closer to the pull target
    // than the Main Tank is, within Tolerance yards -- if any of them is genuinely closer, they
    // would take the mob's opening hit/cleave before the tank does. This deliberately does NOT try
    // to force-move anyone into position itself (this module's traversal/pull logic only ever runs
    // OUT of combat, and forcing raid-member movement right at the moment of a pull decision risks
    // fighting Playerbots' own positioning the same way the v0.4.32 retreat-vs-chase bug did for the
    // Main Tank) -- it holds the pull and lets the ALREADY-RUNNING follower-glide system
    // (TickTraversalFollowerGlide, which is ticking every out-of-combat traversal frame regardless)
    // naturally bring stragglers back behind the tank, then re-checks. Same "arm a retry, return
    // false" pattern as the large-pack gate above; never applies to catalog boss pulls.
    bool traversalAutoPullFrontGuardEnabled = true;
    float traversalAutoPullFrontGuardTolerance = 5.0f;
    // v0.4.36 (2026-08-31, this session, direct Server.log diagnosis of a real live-reported stall
    // ("aw we stopped not sure why") plus explicit user direction: "dont limit the flow with wait
    // for pull though put a hard cap of 15 seconds or so in certain areas only"). Root cause found
    // by reading the actual log: the v0.4.18/v0.4.25 Cohesion Leash (holds/recalls the Main Tank
    // whenever the raid isn't tight enough) and the v0.4.19 Safe-policy cautious-approach (nudges
    // the tank traversalAutoPullSafeAdvanceStepDistance yards closer to a distant/no-LOS target,
    // then returns false to retry) can perpetually fight each other: each forward nudge widens the
    // tank-to-stragglers gap just enough to re-trip Cohesion's hold, which then never lets the
    // approach close the remaining distance -- an oscillating equilibrium, confirmed verbatim in
    // Server.log ("policy=safe state=approach target=Core Hound distance=63.4/63.3/63.0/64.1..."
    // barely moving across many force-recall/resume cycles). The pre-existing v0.4.22 progress-stall
    // watchdog (see TickAutonomousTraversal) only ever nudged state.routeNodeIndex for narration --
    // it never touched Cohesion or Safe-approach state, so it could not and did not break this
    // specific deadlock. Fix: promote that watchdog's threshold to config
    // (traversalProgressStalledThresholdMs, replacing what was a hardcoded 15000) and, once it
    // trips, set a new one-shot state flag (traversalStallForceThrough) that the Cohesion block's
    // !cohesive branch and the Safe cautious-approach branch both check and bypass -- falling
    // through toward the real pull-commit path instead of holding/nudging-and-returning. The flag is
    // consumed (cleared) the first time either gate uses it, so breaking the deadlock still requires
    // a full new stall period to trip again -- this is a last-resort escape valve, not a standing
    // override, and does not touch the LargePack/FrontGuard/Ready/Recovery gates at all.
    bool traversalStallForceThroughEnabled = true;
    uint32 traversalProgressStalledThresholdMs = 15000;
    // v0.4.36 part 2 (same session, user proposal refined across three messages -- "wonder if we can
    // detect moving mob cords, than its all auto no manual correction needed" then "yea need
    // tolerance though core hound move a little, but lava surgers for example charge around so if
    // cord change by big amount wait for pull 10 seconds ? what you think"): a second, independent
    // gate scoped to the actual case the user described -- an erratically-moving pull TARGET (a
    // charging Lava Surger), not the tank/raid positioning FrontGuard already handles above. Sliding-
    // window design (compares the target's current position to its own last-CHECKED position, not a
    // fixed origin) deliberately chosen over a fixed-origin distance check: a fixed origin would
    // eventually flag a slow-patrolling Core Hound as "volatile" just because it wandered far enough
    // over time, exactly the false-positive the user was distinguishing against ("core hound move a
    // little" should NOT hold); a sliding window only reacts to a genuinely large jump between two
    // consecutive checks, which is what a charging/erratic mob actually looks like. Tolerance default
    // below is this module's own reasoned judgment call (not user-specified) sized to comfortably
    // clear ordinary patrol/strafe drift between checks; MaxHoldMs is the user's own explicit "10
    // seconds". Applies to any autoPullPolicy (not just Safe), since an erratic target is a hazard
    // regardless of policy. Same "arm a retry, return false, force through after the cap" pattern as
    // the LargePack/FrontGuard gates; never applies to catalog boss pulls (bosses aren't wandering
    // trash and already go through their own dedicated encounter path).
    bool traversalAutoPullVolatilityGuardEnabled = true;
    float traversalAutoPullVolatilityToleranceDistance = 15.0f;
    uint32 traversalAutoPullVolatilityMaxHoldMs = 10000;
    // v0.4.29 (user live-test findings, same MC run: "main tank gains aggro but still wants the
    // mob it has selected" / "the group pulled aggro and main tank cannot recognise"): grepped this
    // whole file for Taunt/Redirect/Peel/OffTank before writing this -- there was no existing
    // add-awareness mechanism at all. Once combat starts, this module has always fully handed off
    // to Playerbots and never looked at combat again until it went quiet. TickAggroRedirect: every
    // real tick while in combat, look across the whole managed raid (Main Tank included) via the
    // real, live Unit::getAttackers() set (not a guess -- read straight from AzerothCore's own
    // Unit.h before writing this) for a hostile creature that is actually hitting someone but that
    // the Main Tank isn't currently fighting, and redirect the tank onto it with the exact same
    // public DoSpecificAction("attack my target", ...) call this file already uses for the v0.4.14
    // pull-timeout fallback. Scoped to autonomous trash traversal only (never during a catalog boss
    // encounter -- see the v0.4.20 boss-ownership guard this respects). Throttled by
    // traversalAggroRedirectIntervalMs so it can't fight itself the way the v0.3.12 pull-retry bug
    // did. This does NOT stop a genuinely linked-pack room (a real "leeroy" room like the Flame Imp
    // room, where pulling any one imp aggros several) from chain-aggroing in the first place --
    // that's the room's own design, not something a client-side pull heuristic can prevent -- it
    // only keeps the Main Tank actually fighting back once it happens instead of still trying to
    // reach its original single pull target. Build-unconfirmed as of this write-up (no compiler
    // available where this was written) -- watch [RaidLeaderAggro] in the log on the next live run.
    bool traversalAggroRedirectEnabled = true;
    uint32 traversalAggroRedirectIntervalMs = 3000;
    // v0.4.32 (2026-08-31, correcting a gap found while re-reading this file for the newest bug
    // reports -- the fix this comment describes was write-up'd as shipped in an earlier v0.4.31
    // entry, but on direct inspection of the actual source it was never applied; that entry is
    // superseded and this is the real fix, shipped for the first time here): TickAggroRedirect as
    // originally written had no distance check on redirect candidates at all -- it scanned every
    // managed raid member's real attackers with no regard for proximity, so a straggler or
    // incidental aggro anywhere on the whole map/instance was treated as equally urgent as
    // something happening right next to the Main Tank, and "attack my target" then sent the tank
    // walking the full distance to it (live-reported as "raid leader broke main tank just wondered
    // off"). Fix: offTarget candidates are now also required to be within this many yards of the
    // Main Tank via Unit::IsWithinDistInMap (already used elsewhere in this file, v0.4.18 cohesion
    // check).
    float traversalAggroRedirectMaxDistance = 40.0f;
    // v0.4.34 (2026-08-31, user direction: "yea lets do it bro, any other ideas put them in also" --
    // approving the priority-redirect idea proposed after the pack-size-awareness work): the redirect
    // above is otherwise fully gated by AggroRedirectIntervalMs (3s default) to avoid spamming "attack
    // my target" commands. That pacing is wrong for one specific case -- a raid member (especially a
    // healer) actually about to die right now. If any redirect candidate's health is at or below this
    // percent, the interval gate is bypassed for that tick so the tank is redirected immediately
    // instead of waiting out the rest of the normal cadence.
    float traversalAggroRedirectEmergencyHealthPct = 25.0f;
    // v0.4.42 (live-diagnosed, 2026-09-01, user report "pulls mob, runs back with it" -- the user
    // stopped the session mid-pull specifically so this could be looked at from the live log). This
    // is the real, previously-unidentified mechanism behind the whole session's "tank runs back"
    // reports: none of the three mechanisms checked earlier (post-pull retreat, drag-back, Cohesion
    // force-recall) ever fired in any log -- because none of them are the cause. TickAggroRedirect
    // is: its distance gate (AggroRedirectMaxDistance, just above) only checks how FAR an off-target
    // candidate is from the Main Tank, never which DIRECTION -- so a second pack member (this pull
    // had `nearbyCount=2`) that starts hitting a raid member positioned behind the tank's current
    // route progress gets redirected onto exactly like any other candidate, and "attack my target"
    // then sends the tank's own native melee-approach AI walking backward to reach it. Confirmed
    // directly from `[RaidLeaderTrail]` position data on this exact stopped pull: the tank advanced
    // to (1106.4,-522.9), then three consecutive trail points walked it BACKWARD through
    // (1103.6,-519.2) -> (1101.0,-515.7) -> (1097.5,-511.0) -- the last of those an exact match for a
    // position it had already passed several ticks earlier -- immediately following three
    // `[RaidLeaderAggro] state=redirect` events, all `emergency=false`, the first `tier=0`
    // (defending the tank himself -- always legitimate, not gated by this) followed by two `tier=2`
    // (raid members Kormegs/Faya, both above emergency health) that were the actual cause of the
    // reversal. A raid member being hit while still healthy defends themselves via their own
    // Playerbots AI regardless of whether the tank helps -- this gate does not leave anyone
    // undefended, it only stops the TANK from making a discretionary backward detour for a threat
    // that isn't yet critical. `traversalAggroRedirectBehindGateEnabled` (default on) toggles this;
    // `traversalAggroRedirectBehindToleranceDistance` (default 8yd, matching this file's other
    // small positional tolerances -- FrontGuardTolerance/TargetReevaluateDistanceMargin) is how far
    // behind the tank's own recent direction of travel (computed from the last two
    // `traversalTrail` points -- the same trail data GetTrailPointAtLag already reads, no new
    // tracking) a candidate can sit before being treated as "behind" rather than "nearby." Tier 0
    // (the tank himself under attack) and any emergency-health candidate are NEVER gated by this --
    // both are already-established override cases this file treats as always worth redirecting for,
    // unchanged by this addition. With fewer than two trail points recorded yet (very start of a
    // route, no direction of travel known), the gate is a no-op and the old, undirected behavior
    // applies -- this can never newly block a redirect the old code would have allowed in a case
    // where direction genuinely can't be known yet.
    bool traversalAggroRedirectBehindGateEnabled = true;
    float traversalAggroRedirectBehindToleranceDistance = 8.0f;
    // v0.3.9 LIVE-TEST FIX (2026-08-29): traversalTargetGuid was being set on every accepted pull
    // but never actually consulted -- every retry cycle scanned for a target from scratch and
    // could (and did) pull a totally different, separate MC pack while the Main Tank was still
    // stuck on the first one and had never reached real combat. Multiple packs went active near-
    // simultaneously with no tank holding any of them and the raid nearly wiped. Traversal now
    // locks onto one target at a time and only retries that same one; if it hasn't turned into
    // real combat within this many ms, the lock is dropped and traversal pauses (telling the
    // leader) instead of retrying forever or scanning for something new. 0 disables the timeout.
    uint32 traversalPullStuckTimeoutMs = 12000;
    // v0.4.32 (2026-08-31, user live-test bug report: "allow main tank to select new target
    // relative to distance, its locking out on one target all time"): the v0.3.9 lock-onto-one-
    // target design above was built to stop retry-storm bouncing between candidates mid-pull
    // (v0.3.12), but it went further than that specific problem required -- once locked, nothing
    // re-evaluates the choice at all until the full PullStuckTimeoutMs (12s default) elapses, even
    // while the tank hasn't started moving/pulling yet (this whole code path only ever runs pre-
    // combat -- see the top-of-tick combat interlock) and a genuinely closer, easier target is
    // sitting right next to it the whole time. Fix: while a lock is held and out of combat,
    // periodically re-scan for the nearest hostile and switch the lock ONLY if a different target
    // is at least ReevaluateDistanceMargin yards closer than the currently locked one. This is a
    // different code path from the v0.3.12 bug that lock was fixing -- that bug was re-issuing
    // Playerbots' own pull/combat command on the SAME target every retry cycle; this only ever
    // changes WHICH target is locked, at a deliberately slow cadence (ReevaluateIntervalMs) with a
    // real distance margin and a grace period on a fresh lock, specifically so it can't reintroduce
    // that bouncing. The abandoned target goes on the existing traversalStuckCooldowns cooldown so
    // it can't be immediately re-picked back.
    bool traversalTargetReevaluateEnabled = true;
    uint32 traversalTargetReevaluateIntervalMs = 2500;
    float traversalTargetReevaluateDistanceMargin = 8.0f;
    uint32 traversalTargetReevaluateGraceMs = 2000;
    // v0.3.10 LIVE-TEST FIX (2026-08-29): confirmed from real mod-playerbots source
    // (FollowMasterStrategy.cpp / FollowActions.cpp) that "follow" is a standing NonCombatStrategy
    // re-evaluated every AI tick, not a one-time whisper -- that's the actual mechanism behind the
    // Main Tank/leader "leash" the v0.3.7 tether-clamp only reduced instead of ending. When true,
    // a route nudge suppresses the Main Tank's "follow" strategy first
    // (PlayerbotAI::ChangeStrategy("-follow", BOT_STATE_NON_COMBAT), the same public API this
    // module already calls directly for pulls -- not a whisper) and restores it the moment real
    // combat starts, traversal pauses/stops, or the session ends. Set to 0 to fall back to the
    // v0.3.7 tether-clamp alone.
    bool traversalSuppressFollowOnNudge = true;
    // v0.4 PHASE 2 (2026-08-30, WOWRAIDLEADERDESIGN.md section 9a): recording-side half of the
    // raid-follows-Main-Tank breadcrumb trail. Every this-many yards of real Main Tank displacement
    // during traversal, its current position is appended to RaidLeaderState::traversalTrail. Kept
    // deliberately coarse (not every tick) so the trail stays a manageable size over a full MC
    // crawl without needing a distance-based prune pass every tick. See RecordTraversalTrailPoint.
    float traversalTrailSpacing = 4.0f;
    // Hard cap on how many points traversalTrail holds. Once full, recording a new point drops the
    // oldest one first (a simple ring, not aged out by time) -- at the default 4yd spacing this is
    // 1600 yards of trail, comfortably more than one MC crawl leg, and bounds memory/iteration cost
    // regardless of how long a session runs.
    uint32 traversalTrailMaxPoints = 400;
    // v0.4 PHASE 2 PART 2 (2026-08-30, WOWRAIDLEADERDESIGN.md section 9a, user go-ahead): the
    // follower-glide half of the raid-follows-Main-Tank trail. When true, every raid member that is
    // a managed Playerbot (never a real human client -- see TickTraversalFollowerGlide) other than
    // the Main Tank itself is nudged toward a point on the tank's recorded trail instead of relying
    // on Playerbots' own follow-the-human behavior, while traversal is active and out of combat.
    // Set to 0 to fall back to option A from section 9a (human walks, followers just follow the
    // human as normal) without reverting the Phase 1 clamp removal.
    // Explicit physical-leader continuity. When the active Main Tank dies or leaves the instance,
    // its Main Tank flag is cleared and a living same-instance tank is elected on the same
    // traversal tick. The dead character never blocks travel or automatically regains leadership.
    bool traversalMainTankDownGate = true;
    // Legacy v0.4 compatibility options. v0.5 never waits for a dead tank and never applies these
    // delays; the settings remain readable so existing configuration files continue to load.
    bool traversalMainTankDownStay = true;
    uint32 traversalMainTankDownResumeDelayMs = 5000;
    uint32 traversalMainTankDownTimeoutMs = 300000;
    bool traversalFollowerGlideEnabled = true;
    // How far behind the Main Tank's CURRENT position (measured along the recorded trail, not a
    // straight line) each follower's glide target sits. Deliberately the same point for every
    // follower on this first pass -- see section 9a's "spacing" note -- rather than staggering by
    // bot, so normal Playerbots group cohesion handles final spacing once they cluster near it.
    float traversalFollowerGlideLagDistance = 15.0f;
    // A follower within this many yards of its current glide target is left alone (no MovePoint
    // issued, follow restored) rather than chased to an exact point -- avoids fighting Playerbots'
    // own positioning once a bot is already close enough to be "with the group."
    float traversalFollowerGlideArrivalRadius = 6.0f;
    // v0.4.18: soft cohesion leash. Before Raid Leader starts another route nudge/pull, require
    // most living managed bots to be near the active MT. Dead bots never count against cohesion.
    bool traversalCohesionEnabled = true;
    float traversalCohesionRadius = 45.0f;
    uint32 traversalCohesionRequiredPct = 85;
    // v0.4.25 (2026-08-31, user-requested): passive cohesion hold (above) waits indefinitely for
    // followers to glide back in, which isn't safe if follower-glide itself is what's stuck (a
    // blocked path, a follower still finishing combat elsewhere). After holding this long with no
    // improvement, actively walk the Main Tank back toward the group's own centroid instead of
    // just idling in place.
    bool traversalCohesionForceRecallEnabled = true;
    uint32 traversalCohesionForceRecallMs = 15000;
    // v0.4.37 (2026-08-31, this session, live-test finding the same test day as v0.4.36: cohesion
    // holds kept re-triggering for many consecutive cycles -- near=30-31 of 39 required 34 -- never
    // resolving on their own, so v0.4.36's stall-force-through kept punching through the hold every
    // ~15s to keep the raid moving, which left the raid visibly spread across the room instead of
    // ever actually regathering (screenshot-confirmed: "bots all spread too, we need a regroup
    // option i suppose")). Root cause: the passive fix here was always TickTraversalFollowerGlide,
    // which sends every non-combat follower toward the SAME single lag point along the Main Tank's
    // recorded trail -- but that trail stops growing the moment the tank itself stops advancing
    // (RecordTraversalTrailPoint only fires on tank movement), so during a genuine stall the glide
    // target can go stale, and any bot still finishing combat elsewhere is skipped by glide entirely
    // until it's clear, with nothing pulling it back in once it is. RegroupStragglers below is a
    // more assertive alternative: a direct MotionMaster::MovePoint straight at the Main Tank's
    // CURRENT live position (not a trail point) for every out-of-combat non-tank member beyond
    // CohesionRadius, respecting a manual "stay" the same way follower-glide does. This flag wires
    // it into the Cohesion hold itself (called once per hold tick, cheap since it's the same
    // whole-raid scan Cohesion already does); it never replaces follower-glide, which keeps running
    // as the normal, gentler steady-state behavior. Also exposed directly as the new
    // '.raidleader regroup' command for an immediate manual snap-back at any time.
    bool traversalCohesionActiveRegroupEnabled = true;
    // v0.4.19: authored RISK route nodes switch traversal into a cautious approach. The MT may
    // only commit to trash inside RiskPullMaxDistance; farther targets cause a short navmesh-aware
    // step toward the risk waypoint, then a rescan, instead of a 60-70yd Leeroy pull through a room.
    bool traversalRiskEnabled = true;
    float traversalRiskPullMaxDistance = 30.0f;
    float traversalRiskAdvanceStepDistance = 8.0f;
    bool debug = false;
};

// v0.4 PHASE 2 (WOWRAIDLEADERDESIGN.md section 9a): one recorded point on the Main Tank's own
// walked ground, in world space. Plain data -- no GUID, no timestamp -- deliberately as small as
// RaidLeaderRouteNode's own x/y/z, since the trail can hold hundreds of these.
struct RaidLeaderTrailPoint
{
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
};

struct RaidLeaderState
{
    bool enabled = false;
    bool flowRequested = false;
    std::string profileKey;
    ObjectGuid bossGuid;
    uint32 lostMs = 0;
    bool curatorBoostActive = false;
    bool nefarianTankAssistDisabled = false;
    RaidLeaderFlowRuntime flow;
    // Kept outside RaidLeaderFlowRuntime so the final flow transition cannot erase the post-clear
    // looting countdown. Zero is inactive; the completion branch arms it exactly once.
    uint32 completionDismissRemainingMs = 0;
    uint32 completionDismissLastAnnouncedSecond = 0;
    ObjectGuid traversalTargetGuid;
    // v0.3.9: snapshot of traversalElapsedMs at the moment traversalTargetGuid was locked onto a
    // genuinely new target (not a retry of the same one). traversalElapsedMs minus this is "how
    // long has the current lock been outstanding without reaching real combat" -- see
    // traversalPullStuckTimeoutMs.
    uint32 traversalTargetLockedAtMs = 0;
    // v0.4.32: countdown throttle for the locked-target distance re-evaluation scan, same idiom as
    // traversalRetryMs -- keeps the extra Cell::VisitObjects scan off of every single tick.
    uint32 traversalTargetReevaluateMs = 0;
    // v0.5 bounded blind-corner approach. Repeatedly pathing toward one target that never gains
    // line of sight is an unreachable-target loop, not useful forward progress.
    ObjectGuid traversalSafeApproachTargetGuid;
    uint32 traversalSafeApproachAttempts = 0;
    // v0.4.33: "told them already" flag for the large-pack readiness hold, same one-shot-per-outage
    // idiom traversalRecoveryNotified already uses for the general between-pack recovery gate.
    bool traversalLargePackNotified = false;
    // v0.4.35: same one-shot-per-outage idiom, for the front-guard positioning hold.
    bool traversalFrontGuardNotified = false;
    uint32 traversalElapsedMs = 0;
    uint32 traversalQuietMs = 0;
    uint32 traversalRetryMs = 0;
    uint32 traversalPullFailures = 0;
    bool traversalCombatSeen = false;
    uint32 traversalNoTargetStreak = 0;
    // v0.4.29: throttle for TickAggroRedirect -- counts down by real elapsed ms, same idiom as
    // traversalRetryMs, so a redirect command can't be re-issued every single tick.
    uint32 traversalAggroRedirectMs = 0;
    // v0.4.34: session-lifetime observability counters, surfaced via .raidleader status. Deliberately
    // NOT used to self-adjust any threshold (see design note on TickAggroRedirect/large-pack gate) --
    // with no compiler available this session, silent auto-tuning would be effectively undebuggable
    // from logs alone. These are read-only telemetry for the user/next session to decide with.
    uint32 traversalAggroRedirectCount = 0;
    uint32 traversalLargePackHoldCount = 0;
    uint32 traversalLargestPackSeen = 0;
    // v0.4.35: same observability philosophy, for the front-guard positioning gate.
    uint32 traversalFrontGuardHoldCount = 0;
    // v0.4.20: route-node escape watchdog. No-target retries can keep reissuing a technically
    // valid MovePoint forever when MC geometry/navmesh leaves the MT near, but never inside, the
    // waypoint arrival radius. Track the current stalled node and its best observed distance so a
    // dense breadcrumb can be skipped after a bounded period with no meaningful improvement.
    uint32 traversalStallRouteIndex = 0xFFFFFFFFu;
    float traversalStallBestDistance = 0.0f;
    uint32 traversalStallLastProgressStreak = 0;
    // v0.4.22: generic forward-progress watchdog. Unlike the older no-target watchdog, this
    // watches the Main Tank/route itself so a stall is recoverable even when traversal never
    // reaches the no-target branch (the live post-pack stall repeated follower-glide forever).
    bool traversalProgressSampleValid = false;
    float traversalProgressSampleX = 0.0f;
    float traversalProgressSampleY = 0.0f;
    float traversalProgressSampleZ = 0.0f;
    uint32 traversalProgressRouteIndex = 0xFFFFFFFFu;
    uint32 traversalProgressStalledMs = 0;
    // v0.4.36: one-shot escape flag set when the watchdog above trips (now using the configurable
    // traversalProgressStalledThresholdMs). Checked and cleared by the Cohesion hold branch and the
    // Safe cautious-approach branch -- whichever one consumes it first on a given tick bypasses its
    // own hold/nudge-and-retry and falls through toward committing the pull. See the config comment
    // on traversalStallForceThroughEnabled for the full diagnosis this was built to fix.
    bool traversalStallForceThrough = false;
    // v0.4.36 part 2: sliding-window target-volatility tracking. traversalTargetVolatilityGuid is
    // which pull target is currently being watched (reset whenever the candidate target changes);
    // LastX/Y/Z is that target's position as of the PREVIOUS check, not a fixed origin -- see the
    // config comment on traversalAutoPullVolatilityToleranceDistance for why a sliding window was
    // chosen. HoldMs accumulates while movement between checks stays over tolerance, capped by
    // traversalAutoPullVolatilityMaxHoldMs; Notified is the same one-shot chat-spam guard every other
    // hold state in this file uses; HoldCount is read-only observability, same philosophy as
    // traversalFrontGuardHoldCount above.
    ObjectGuid traversalTargetVolatilityGuid;
    float traversalTargetVolatilityLastX = 0.0f;
    float traversalTargetVolatilityLastY = 0.0f;
    float traversalTargetVolatilityLastZ = 0.0f;
    uint32 traversalTargetVolatilityHoldMs = 0;
    bool traversalTargetVolatilityNotified = false;
    uint32 traversalTargetVolatilityHoldCount = 0;
    // v0.4.37: session-lifetime total of managed raid members actively regrouped -- both the
    // automatic per-cohesion-hold-tick call and the manual '.raidleader regroup' command feed the
    // same counter, since both call the same RegroupStragglers helper. Read-only telemetry, same
    // philosophy as the other hold counters above.
    uint32 traversalRegroupMovedTotal = 0;
    // v0.4.5: true once TickAutonomousTraversal has told the leader "no live Main Tank" for the
    // CURRENT outage, so it isn't re-sent every ~2s retry forever (confirmed live -- screenshots
    // this session showed the identical line spammed dozens of times in raid chat while the raid
    // sat wiped). Cleared the moment FindMainTankBot finds one again, so a genuinely NEW outage
    // still gets its own notice.
    bool traversalNoMainTankNotified = false;
    // v0.4.5: milliseconds elapsed since the post-combat quiet window (traversalCombatQuietMs)
    // was satisfied -- the flat pacing floor on top of health/mana recovery. See
    // traversalRecoveryExtraMs. Reset alongside the rest of traversal state.
    uint32 traversalRecoveryElapsedMs = 0;
    // v0.4.5: true once the leader has been told traversal is pacing/waiting for the raid to
    // recover, so that notice also only fires once per wait instead of every tick. Cleared as soon
    // as the recovery gate passes and the next pull search actually begins.
    bool traversalRecoveryNotified = false;
    // v0.4.18: one-shot logging for the soft raid-cohesion hold.
    bool traversalCohesionHolding = false;
    // v0.4.25: how long the CURRENT cohesion hold has lasted, and whether an active force-recall
    // MovePoint is in flight (suppresses the plain MoveIdle hold while true, so the recall isn't
    // cancelled the very tick after it's issued). Both reset whenever cohesion resolves.
    uint32 traversalCohesionHoldMs = 0;
    bool traversalCohesionForceRecalling = false;
    // v0.4.6 (2026-08-30, debug handoff from a session run while offline): GUIDs of trash targets
    // recently abandoned as stuck (PullStuckTimeoutMs elapsed with no real combat), mapped to how
    // many ms remain before they become eligible again (traversalStuckCooldownMs, ticked down every
    // traversal call, entries removed at 0). FindTraversalTarget's two scans both skip anything in
    // here -- without this, a target that just timed out would simply be re-selected again on the
    // very next scan (still the nearest/most route-forward eligible hostile), producing an infinite
    // stuck loop on one bad mob instead of the raid ever trying something else.
    std::map<ObjectGuid, uint32> traversalStuckCooldowns;
    // Identity of the currently elected physical leader. If it dies or leaves the instance,
    // traversal clears this immediately and promotes a living tank; it never waits for revival.
    // Tank (set the moment FindMainTankBot resolves someone, every tick it's non-empty and that
    // bot is alive). Compared each tick against that same bot's current IsAlive() -- separately
    // from FindMainTankBot's own fresh-every-tick resolution so the handoff is logged explicitly.
    ObjectGuid traversalActiveMainTankGuid;
    // Legacy wait-gate bookkeeping retained for safe cleanup of sessions created by an older
    // controller. The simplified controller never populates it.
    ObjectGuid traversalDownMainTankGuid;
    // Milliseconds spent waiting for traversalDownMainTankGuid so far -- against
    // traversalMainTankDownTimeoutMs.
    uint32 traversalMainTankDownElapsedMs = 0;
    // Milliseconds elapsed since traversalDownMainTankGuid was confirmed alive again -- against
    // traversalMainTankDownResumeDelayMs, the "wait before turning movement back on" grace window.
    // 0/unused while still waiting for the bot to revive at all.
    uint32 traversalMainTankDownGraceMs = 0;
    // True once the +stay hold (traversalMainTankDownStay) has actually been applied for the
    // current wait, so it's issued once on entry and cleared once on exit/resume rather than
    // reapplied every ~500ms tick.
    bool traversalMainTankDownStayApplied = false;
    // v0.3.5: index of the next authored route node this leader is walking toward, for whatever
    // route matches the current map (see FindRaidLeaderRouteForMap). Advances only when the Main
    // Tank's own position comes within that node's arrivalRadius -- pure read-only distance
    // tracking, never used to move anyone. Reset alongside the rest of traversal state.
    uint32 routeNodeIndex = 0;
    uint32 activeSubGoalIndex = 0xFFFFFFFFu;
    bool routeAnnouncedComplete = false;
    // v0.3.4 (.raidleader spectate): true while this leader has opted into observe-only mode --
    // damage-immune/untargetable, no participation requirement in the flow readiness/pull checks.
    // Explicitly no movement/teleport component; see SetSpectate().
    bool spectating = false;
    // v0.3.6 (.raidleader spectatebot): non-empty while the leader is watching through a proxy
    // bot's eyes (Player::SetViewpoint) instead of just standing immune. The proxy is one of the
    // leader's own offline alts, brought online the normal way and left to actually play; the
    // leader's own live character never moves and is never puppeted. See SetSpectateProxy().
    ObjectGuid spectateProxyGuid;

    // v0.3.10: non-empty while this leader's Main Tank has had its native "follow master"
    // non-combat strategy suppressed so a route nudge can actually make progress. Confirmed via
    // real mod-playerbots source (FollowMasterStrategy.cpp / FollowActions.cpp): "follow" is a
    // standing NonCombatStrategy re-evaluated every AI tick against formation->GetMaxDistance(),
    // not a one-time whisper -- that's why v0.3.7's tether-clamp only reduced the fight instead of
    // ending it. Tracks WHICH bot it was suppressed on (the Main Tank can change) so it's always
    // restored on the right character. See SetMainTankFollowSuppressed.
    ObjectGuid traversalFollowSuppressedGuid;

    // v0.3.11: the last nudge destination actually issued to MotionMaster, so a retry doesn't
    // recommand an identical MovePoint. Confirmed from real AzerothCore engine source
    // (MotionMaster::Mutate, MotionMaster.cpp): every MovePoint call -- even to unchanged
    // coordinates -- destroys whatever path is currently in progress and starts a brand new one
    // from scratch. Calling it unconditionally every RetryMs (2s default) meant the Main Tank could
    // never complete an uninterrupted walk to a point more than ~2s away, so it looked stuck no
    // matter how close the target was. Playerbots' own MovementAction::MoveTo guards the same
    // underlying call with an identical "don't recommand an in-flight move" check
    // (IsDuplicateMove/IsWaitingForLastMove) for this exact reason -- this mirrors that idiom
    // rather than inventing a new one. See NudgeMainTankTowardRouteNode.
    bool traversalLastNudgeValid = false;
    float traversalLastNudgeX = 0.0f;
    float traversalLastNudgeY = 0.0f;
    float traversalLastNudgeZ = 0.0f;

    // v0.4 PHASE 2 (WOWRAIDLEADERDESIGN.md section 9a): the Main Tank's own walked ground during
    // traversal, oldest point at the front, newest at the back. This is what the rest of the raid
    // will trail (Phase 2's follower-glide half, not yet implemented) instead of the human leader.
    // Recording only, so far -- see RecordTraversalTrailPoint / traversalTrailSpacing /
    // traversalTrailMaxPoints. Cleared on every ResetTraversalState (pause/stop/wipe/complete),
    // same as the rest of traversal state, so a new session never trails a stale prior run's ground.
    std::deque<RaidLeaderTrailPoint> traversalTrail;

    // v0.4 PHASE 2 PART 2: per-follower echo of traversalLastNudge* above, but keyed by bot since
    // more than one follower glides at once. Same purpose: don't recommand an identical MovePoint
    // to a bot that's already gliding toward it. See TickTraversalFollowerGlide.
    std::map<ObjectGuid, RaidLeaderTrailPoint> traversalFollowerLastNudge;
    // v0.4 PHASE 2 PART 2: per-follower echo of traversalFollowSuppressedGuid above, but a SET since
    // many followers can have "follow" suppressed at once (traversalFollowSuppressedGuid stays
    // singular -- it only ever tracks the Main Tank). Cleared (with "+follow" restored on every
    // member) by RestoreAllFollowerGlideFollow, called from ResetTraversalState and whenever
    // traversal sees real combat -- the same discipline traversalFollowSuppressedGuid already
    // follows for the Main Tank alone.
    std::set<ObjectGuid> traversalFollowerFollowSuppressed;
    // Controllers temporarily made passive while travelling to a mandatory interaction. Kept at
    // session level so every stop/reset path can restore normal Playerbots combat ownership.
    std::set<ObjectGuid> scriptedControllerCombatPassiveApplied;

    // First-seen state of combat strategies temporarily changed by Raid Leader.
    // Restored exactly at encounter end so pre-existing user/bot preferences survive.
    std::map<ObjectGuid, std::map<std::string, bool>> combatStrategyBefore;

    // v0.4.9 (2026-08-30, live-test finding -- ".raidleader go" issued again after Lucifron was
    // already dead this same instance/lockout paused on Magmadar with reason=unexpected-encounter,
    // detail=expected=Lucifron, then restored follow on the whole raid -- which, per the trail log,
    // sent bots on a 500+yd beeline toward the leader's own (spectating) position, reported live as
    // "run towards player through wall" and "in lava again"). Root cause: Go() unconditionally
    // resets expectedEncounterIndex to 0 (see Go()), with no memory of which encounters this SAME
    // instance already killed in an earlier Go() this session. Persisted here instead, since
    // RaidLeaderFlowRuntime (state.flow) is deliberately fully reset by Go() itself. Gated by
    // instance id so a genuinely fresh lockout (a different instance) never trusts a stale kill
    // list. Populated in EnterFlowRecovery whenever defeated=true; consulted by Go() and by
    // BeginAutonomousFlow's unexpected-encounter check.
    uint32 defeatedEncountersInstanceId = 0;
    std::set<std::string> defeatedEncounterKeys;
    // v0.4.17: dead bots already issued one Playerbots `release` command during the current
    // encounter recovery window. Cleared on every EnterFlowRecovery so commands are never spammed.
    std::set<ObjectGuid> recoveryReleasedDeadGuids;
    // v0.4.26: elapsed dead time for each managed casualty. Entries disappear as soon as the bot
    // is alive again; this makes reintegration asynchronous and independent of raid progression.
    std::map<ObjectGuid, uint32> casualtyDeadElapsedMs;
};

class RaidLeaderEngine
{
public:
    static RaidLeaderEngine& Instance();

    void LoadConfig();
    RaidLeaderConfig const& GetConfig() const { return _config; }

    bool Enable(Player* leader, std::string* error = nullptr);
    bool Go(Player* leader, std::string* error = nullptr);
    void Disable(Player* leader, bool restore = true);
    bool IsEnabled(Player* leader) const;
    RaidLeaderState const* GetState(Player* leader) const;
    RaidLeaderProfile const* GetCurrentProfile(Player* leader) const;
    std::vector<RaidLeaderStatusSnapshot> GetStatusSnapshots() const;

    void Update(uint32 diff);
    void ApplyCurrentProfile(Player* leader, bool force = false);
    void PrintStatus(Player* leader);
    void PrintGuide(Player* leader);

    // v0.3.4: observe-only mode. Sets/clears damage-immunity + untargetability Unit flags on the
    // leader and relaxes the autonomous flow's leader-participation checks (see
    // EvaluateFlowReadiness/IssueMainTankPull). Deliberately zero movement/teleport component --
    // see the v0.3.3 fall-through-floor incident in CHANGELOG.md for why.
    bool SetSpectate(Player* leader, bool enable, std::string* error = nullptr);
    bool IsSpectating(Player* leader) const;

    // v0.3.6: watch through one of the leader's own offline alts instead of just standing immune.
    // Brings the named character online via the same real '.playerbot add' path Guild Progression
    // already reuses (so ownership/security checks are the framework's, not reinvented here), then
    // redirects the leader's camera to it with Player::SetViewpoint. The leader's own character
    // never moves or gets puppeted -- SetSpectate(true) is applied alongside so it's also immune
    // and exempt from participation checks. '.raidleader spectate off' detaches the view and
    // clears this. Returns false (with a message to relay) if the character needed to be logged in
    // first -- the caller should ask the user to run the command again in a few seconds.
    bool SetSpectateProxy(Player* leader, std::string const& charName, std::string* message = nullptr);

    // v0.3.6: call from the module's PlayerScript::OnPlayerLogout hook for EVERY logout (leader or
    // bot), no filtering needed -- this checks internally. If the logging-out player is currently
    // someone's spectate-proxy target, detaches that leader's viewpoint immediately. This is the
    // crash-prevention path: it must run before the Player object is destroyed (OnPlayerLogout
    // fires just before deletion, per WorldSession::LogoutPlayer), matching
    // Player::SetViewpoint's own "must immediately set seer back otherwise may crash" warning.
    void OnPlayerLogout(Player* player);
    // v0.4.29 (user-reported: "if a bot dies while spectating you cannot move character until
    // relog"): the logout handler above was the only existing "something happened to the spectate
    // target" hook -- death was never covered, even though the same underlying viewpoint (far
    // sight) is still attached to a now-dead-but-not-destroyed Player object. Confirmed against
    // this server's own src/server/game/Scripting/ScriptDefines/PlayerScript.h before writing this:
    // PLAYERHOOK_ON_PLAYER_JUST_DIED / OnPlayerJustDied(Player*) is a real, existing hook ("called
    // when a player dies"), not a new mechanism -- this reuses it the exact same way OnPlayerLogout
    // reuses PLAYERHOOK_ON_LOGOUT. If the player who just died is currently someone's spectate-proxy
    // target, detach that leader's viewpoint immediately and tell them, same as a proxy logout.
    // Build-unconfirmed as of this write-up (no compiler/live client available where this was
    // written) -- this is the best-supported diagnosis from source (SetViewpoint is the only thing
    // this module does that ties the leader's own camera/control to another unit's state), not a
    // confirmed root cause; watch [RaidLeaderSpectateProxy] proxy=... state=died on the next live
    // run where a spectated bot dies.
    void OnPlayerDied(Player* player);

    // v0.4.37 (2026-08-31, this session, direct user request while live-testing v0.4.36: "bots all
    // spread too, we need a regroup option i suppose", backed by a screenshot showing the raid
    // genuinely scattered across the room rather than clustered on the Main Tank). Manual, immediate
    // counterpart to the automatic cohesion-hold regroup below -- calls the same RegroupStragglers
    // helper on demand so the leader has a button to press right now instead of waiting out however
    // many more cohesion-hold cycles it takes to (maybe) close the gap on its own. Requires
    // '.raidleader on' and a live Main Tank, same preconditions as the rest of this module's
    // traversal commands. Out-of-combat only -- never yanks anyone mid-fight -- and respects a
    // manual "stay" the same way follower-glide does. Returns the number of members actually moved
    // via movedOut (0 is a valid, successful result -- it just means everyone was already close).
    bool RegroupNow(Player* leader, uint32* movedOut = nullptr, std::string* error = nullptr);

private:
    RaidLeaderEngine() = default;

    Creature* FindEncounterCreature(Player* leader, RaidLeaderProfile const** profileOut) const;
    void BeginEncounter(Player* leader, RaidLeaderState& state, Creature* boss, RaidLeaderProfile const& profile);
    void TickEncounter(Player* leader, RaidLeaderState& state, Creature* boss, RaidLeaderProfile const& profile);
    void EndEncounter(Player* leader, RaidLeaderState& state, RaidLeaderProfile const* profile,
        bool defeatedOrGone, char const* reason);

    void BeginAutonomousFlow(Player* leader, RaidLeaderState& state, Creature* boss,
        RaidLeaderProfile const& profile);
    bool TickAutonomousFlow(Player* leader, RaidLeaderState& state, Creature* boss,
        RaidLeaderProfile const& profile, uint32 elapsed);
    void TickFlowRecovery(Player* leader, RaidLeaderState& state, uint32 elapsed);
    bool TickRaidCompletionDismiss(Player* leader, RaidLeaderState& state, uint32 elapsed);
    void TickCasualtyReintegration(Player* leader, RaidLeaderState& state, uint32 elapsed);
    RaidLeaderReadiness EvaluateFlowReadiness(Player* leader, Creature* boss, bool spectating,
        bool scriptedActivation = false) const;
    bool TickScriptedEncounterActivation(Player* leader, RaidLeaderState& state, Creature* boss,
        RaidLeaderProfile const& profile, RaidLeaderEncounterStep const& encounter, uint32 elapsed);
    bool TickPendingEncounterActivation(Player* leader, RaidLeaderState& state, Player* mainTank,
        uint32 elapsed);
    Player* FindRazorgoreOrbController(Player* leader, Creature* boss) const;
    void SetScriptedControllerCombatPassive(Player* controller, RaidLeaderState& state,
        bool passive) const;
    void RestoreScriptedControllerCombatControl(RaidLeaderState& state) const;
    bool TickBossApproachRetreat(Player* leader, RaidLeaderState& state, Creature* boss,
        RaidLeaderReadiness const& readiness, uint32 elapsed) const;
    bool ArmUnexpectedBossPickupFallback(Player* leader, RaidLeaderState& state, Creature* boss,
        RaidLeaderProfile const& profile, RaidLeaderEncounterStep const& encounter) const;
    void TickUnexpectedBossPickupFallback(Player* leader, RaidLeaderState& state, Creature* boss,
        RaidLeaderProfile const& profile, uint32 elapsed) const;
    bool IsManagedRaidInCombat(Player* leader) const;
    void EnterFlowRecovery(Player* leader, RaidLeaderState& state, RaidLeaderProfile const* profile,
        Creature* boss, bool defeated, char const* reason);
    void TransitionFlow(Player* leader, RaidLeaderState& state, RaidLeaderFlowPhase next,
        char const* reason, RaidLeaderProfile const* profile, Creature* boss,
        RaidLeaderReadiness const* readiness = nullptr, std::string const& detail = "");
    bool IssueMainTankPull(Player* leader, RaidLeaderState& state, Creature* boss,
        RaidLeaderReadiness const& readiness, bool directEngage = false);
    bool TickAutonomousTraversal(Player* leader, RaidLeaderState& state, uint32 elapsed);
    bool DivertMainTankToActiveAggro(Player* leader, RaidLeaderState& state, Player* mainTank,
        Creature* intendedTarget = nullptr) const;
    // v0.4.29: see traversalAggroRedirectEnabled's comment above for the two live-test bugs this
    // fixes. Called every real tick while the Main Tank (or the wider managed raid) is in combat,
    // from inside TickAutonomousTraversal's own existing combat branch -- never during a catalog
    // boss encounter. Redirects the Main Tank's attack (public DoSpecificAction("attack my
    // target", ...), the same call already used for the v0.4.14 pull-timeout fallback) onto a
    // hostile creature that is actually attacking a managed raid member (via the real
    // Unit::getAttackers() set) but that the tank is not currently fighting. No-op if nothing
    // qualifies, if the throttle hasn't elapsed, or if the Main Tank can't be resolved.
    void TickAggroRedirect(Player* leader, RaidLeaderState& state, Player* mainTank, uint32 elapsed) const;
    Player* FindMainTankBot(Player* leader) const;
    // v0.4.37: shared by the automatic cohesion-hold regroup and the manual '.raidleader regroup'
    // command. Walks the group once (same idiom as the Cohesion scan) and, for every alive,
    // in-world, same-map/instance MANAGED (PlayerbotAI-controlled) member other than the Main Tank
    // that is beyond CohesionRadius of the tank and not under a manual "stay" -- same respect
    // follower-glide already gives that strategy -- issues a direct MotionMaster::MovePoint straight
    // at the Main Tank's CURRENT live position (deliberately not the trail lag point
    // TickTraversalFollowerGlide uses, since the whole point here is an assertive, immediate snap
    // rather than the gentler steady-state glide). Suppresses native "follow" the same way
    // follower-glide does, via the same traversalFollowerFollowSuppressed bookkeeping, so nothing
    // fights the movement this issues. Returns how many members were actually moved.
    // v0.4.41 (live-diagnosed, 2026-09-01, user report: "regroup not doing anything for the
    // wondering bots"): a member with a genuinely live combat target (IsInCombat() with a real,
    // non-null GetVictim()) is still skipped, exactly as before -- this doesn't yank anyone off an
    // active fight. But the OLD blanket `IsInCombat()` skip also caught members carrying a STALE
    // combat flag with no real victim (a well-known leftover-aggro pattern: the flag doesn't clear
    // even though there's nothing left to fight), which is structurally invisible to this function's
    // caller: the Cohesion hold's own aliveManaged/nearTank scan (just above this method's call site)
    // does NOT exclude in-combat members at all, so a single stale-flagged straggler counts toward
    // required-near forever while being permanently unreachable by this function -- a stall that
    // cannot self-resolve. Confirmed from a real Server.log this session: `near=33 required=34` held
    // identical for 29+ consecutive hold ticks after a one-time recovery to near=35, exactly the
    // signature of one bot stuck this way rather than a raid-wide combat pile-up. outSkippedCombat/
    // outSkippedStay are optional per-call diagnostics (both default nullptr, existing call sites
    // unaffected) so a future log can show the actual skip breakdown instead of just a moved count.
    uint32 RegroupStragglers(Player* leader, Player* mainTank, RaidLeaderState& state,
        uint32* outSkippedCombat = nullptr, uint32* outSkippedStay = nullptr) const;
    // v0.4.5: walks the leader's group the same way EvaluateFlowReadiness does, but with no boss
    // target/leader-targeting requirement (there's nothing to target between pulls) -- counts alive
    // vs. total same-instance managed bots and how many alive ones are below
    // traversalRecoveryMinHealthPct/MinManaPct. See RaidLeaderTraversalRecovery's own comment for
    // why dead bots are excluded rather than counted as failing.
    // v0.4.33: parameterized (was a fixed member-config lookup) so the large-pack readiness gate
    // can reuse this exact same "is everyone topped off" logic at its own, stricter thresholds
    // instead of a parallel, duplicated implementation. The general between-pack pacing call site
    // now passes traversalRecoveryMinHealthPct/ManaPct explicitly -- behavior there is unchanged.
    RaidLeaderTraversalRecovery ComputeTraversalRecovery(Player* leader, uint32 minHealthPct, uint32 minManaPct) const;
    // v0.4.33: real headcount of hostiles near an anchor (the pull target, typically), built from
    // the SAME proven check+searcher idiom used everywhere else in this file
    // (NearestHostileUnitToAnchorCheck + Acore::UnitLastSearcher + Cell::VisitObjects) rather than a
    // new visitor class this session has no compiler to verify -- repeatedly finds-and-excludes the
    // nearest hostile up to maxCount times. Bounded cost: only ever called once per pull decision,
    // never per tick, and maxCount keeps the iteration count small.
    uint32 CountNearbyHostiles(Player* mainTank, Unit* anchor, float radius, uint32 maxCount) const;
    // v0.4.35: scans the managed raid (Main Tank excluded) for anyone genuinely closer to `target`
    // than the Main Tank is (by more than `tolerance` yards) -- i.e. anyone who'd take the pull's
    // opening hit before the tank does. Returns the single closest such offender, if any, via the
    // out parameters (nullptr/false if the tank is already the frontmost). Read-only -- moves no one.
    bool FindRaidMemberAheadOfMainTank(Player* leader, Player* mainTank, Unit* target, float tolerance,
        Player*& outMember, float& outMemberDistance, float& outTankDistance) const;
    Creature* FindTraversalTarget(Player* leader, Player* mainTank, RaidLeaderState const& state) const;
    // v0.4.38: pack-aware alternative tried first by FindTraversalTarget when traversalPackAwareEnabled.
    // Clusters every hostile within traversalScanRadius into packs (traversalPackClusterRadius) and
    // returns the nearest member of the nearest-scoring pack. Falls back to the legacy single-nearest
    // scan on an empty result, so this can never newly stall a tank the old code wouldn't have.
    Creature* FindTraversalTargetPackAware(Player* leader, Player* mainTank, RaidLeaderState const& state,
        float anchorX, float anchorY, float anchorZ) const;
    // v0.4.21: before arming a detected boss, look for ordinary hostile trash in its local combat
    // space. The boss itself is explicitly excluded. This lets traversal sanitize dense rooms first.
    Creature* FindTrashNearBoss(Player* leader, Player* mainTank, Creature* boss, float radius) const;
    // v0.4.3: walks the route forward from fromIndex (following nextIndex, not raw index+1, so
    // this stays correct if a future authored route ever branches) accumulating real point-to-
    // point distance until lookaheadDistance is covered or the route ends, then returns that
    // point's raw x/y/z. Used to bias FindTraversalTarget's pull selection toward "ahead on the
    // route" instead of "nearest to the tank's current stopped position." Returns false only when
    // route.nodes is empty (nothing to anchor to).
    bool ComputeRouteLookaheadAnchor(RaidLeaderRoute const& route, uint32 fromIndex,
        float lookaheadDistance, float& outX, float& outY, float& outZ) const;
    // v0.4.40: projects (px,py,pz) onto the route's own polyline, walking forward from fromIndex up
    // to maxLookaheadDistance yards (same nextIndex-walk idiom as ComputeRouteLookaheadAnchor, just
    // scanning every segment along the way instead of landing on one fixed point). outPathProgress
    // is the real point-to-point distance from fromIndex to the closest point found on the route;
    // outLateralDistance is how far off that route point (px,py,pz) actually sits. Returns false
    // only when route.nodes is empty. Used by FindTraversalTargetPackAware to rank packs by how far
    // along the path they are, not just how close to one arbitrary lookahead point.
    bool ProjectPointOntoRoute(RaidLeaderRoute const& route, uint32 fromIndex, float px, float py, float pz,
        float maxLookaheadDistance, float& outPathProgress, float& outLateralDistance) const;
    void AdvanceLeaderToMainTank(Player* leader, Player* mainTank) const;
    void AdvanceMainTankForward(Player* leader, Player* mainTank, float distance) const;
    // v0.3.6: real replacement for the removed AdvanceMainTankForward -- moves ONLY the bot Main
    // Tank (never a live human client) toward an authored route waypoint via
    // MotionMaster::MovePoint (navmesh-pathed), not a raw teleport. See traversalRouteNudgeEnabled.
    // v0.3.7 tethered the target to the leader's live position (traversalRouteNudgeMaxLeaderDistance);
    // v0.4 PHASE 1 (2026-08-30, WOWRAIDLEADERDESIGN.md section 9a) removed that tether -- it
    // deadlocked permanently once the leader stopped advancing. The Main Tank now paths the full,
    // unclamped distance to the route node every call. `leader` is kept as a parameter (still used
    // for the null-check and available to a future follow-mechanism) even though it no longer
    // constrains the target.
    // Returns true if a new MovePoint was actually issued, false if it was skipped because the
    // Main Tank already has an identical move in flight (see traversalLastNudge* in RaidLeaderState).
    bool NudgeMainTankTowardRouteNode(Player* leader, Player* mainTank, RaidLeaderState& state, RaidLeaderRouteNode const& node, bool forceReissue = false) const;
    // v0.4 PHASE 2 (WOWRAIDLEADERDESIGN.md section 9a): appends mainTank's current position to
    // state.traversalTrail if it has moved at least traversalTrailSpacing yards (3D) since the last
    // recorded point (or the trail is empty). No-op otherwise -- called every traversal tick
    // regardless of combat/travel state (same "just bookkeeping, never moves anyone" discipline as
    // TickRouteProgress), so the trail keeps growing even while nothing else in traversal is doing
    // anything eventful. Drops the oldest point first once traversalTrailMaxPoints is reached.
    // v0.4.6: leader param added purely so the optional debug log below (RaidLeader.Debug = 1) can
    // report distanceFromLeader -- no behavior change to the recording logic itself.
    void RecordTraversalTrailPoint(Player* leader, Player* mainTank, RaidLeaderState& state) const;
    // v0.4 PHASE 2 PART 2: walks state.traversalTrail from the Main Tank's live position backward
    // (newest recorded point toward oldest), accumulating real 3D walked distance, and writes out
    // the first point at or beyond `lag` yards behind the tank. If the trail is shorter than `lag`,
    // returns the OLDEST recorded point instead (still meaningfully behind, just not the full lag).
    // Returns false only when there is nothing recorded yet (mainTank hasn't moved since the last
    // reset) -- callers should treat that as "nothing to glide toward yet", not an error.
    bool GetTrailPointAtLag(RaidLeaderState const& state, Player* mainTank, float lag,
        float& outX, float& outY, float& outZ) const;
    // Prevents a follower on the lower floor from being sent directly to a later upper-floor
    // breadcrumb. It selects the newest walked trail point still close to that follower's current
    // elevation, letting normal pathing climb recorded stairs one level segment at a time.
    void ClampFollowerTargetToWalkedLevel(RaidLeaderState const& state, Player* follower,
        float& targetX, float& targetY, float& targetZ) const;
    // v0.4 PHASE 2 PART 2 (2026-08-30, WOWRAIDLEADERDESIGN.md section 9a): the follower-glide half.
    // Nudges every managed-bot raid member other than the Main Tank toward GetTrailPointAtLag's
    // point, using the same MovePoint + dedup-guard idiom as NudgeMainTankTowardRouteNode (one
    // nudge per bot per genuinely-changed target, never a re-issue while already in flight).
    // Skips anyone dead, in combat, off-map/instance, or without a PlayerbotAI (a real human client
    // is NEVER moved this way). Called only while traversal is active and out of combat -- see the
    // call site in TickAutonomousTraversal.
    void TickTraversalFollowerGlide(Player* leader, RaidLeaderState& state, Player* mainTank) const;
    // Returns true when every eligible managed follower is already inside its assigned slot.
    // Encounter readiness uses this to finish forming before a boss is engaged; combat still
    // immediately yields all movement to Playerbots.
    bool TickTraversalFormation(Player* leader, RaidLeaderState& state, Player* mainTank) const;
    // Restores normal "follow" on EVERY bot this mechanism has suppressed and clears the tracking
    // set, unconditionally. Called only from ResetTraversalState (pause/stop/wipe/complete/session
    // end) -- a genuine full reset, where every follower really should go back to normal behavior
    // regardless of who's fighting. v0.4.4 (2026-08-30, live-test finding -- see
    // RestoreCombatFollowerGlideFollow's own comment) REMOVED this from the raid-combat-detected
    // path in TickAutonomousTraversal, where it used to run every time ANY managed bot entered
    // combat -- do not reintroduce that call site without re-reading why it was wrong.
    void RestoreAllFollowerGlideFollow(RaidLeaderState& state) const;
    // v0.4.4 (2026-08-30, live-test finding -- "we run back than back to main tank than back to
    // player its a loop" / "hard reset"): the raid-combat-detected path used to call
    // RestoreAllFollowerGlideFollow above, which restores EVERY currently-suppressed follower's
    // native "follow" (chases the human leader) the instant IsManagedRaidInCombat() flips true --
    // true the moment even one bystander bot's combat flag flickers, exactly the over-broad trigger
    // hotfix1 already diagnosed and fixed for the Main Tank's own follow-restore, but that fix never
    // touched this call. Net effect: the whole gliding raid snapped back toward the player every
    // single pull, then re-advanced toward the Main Tank once combat quieted, then snapped back
    // again on the next pull -- a repeating player<->tank loop. This variant applies the identical
    // per-bot scoping hotfix1 established for the tank: only restore (and un-suppress) a follower
    // whose own Player::IsInCombat() is true. Everyone else stays suppressed -- still gliding toward
    // the Main Tank's trail -- so combat happening elsewhere in the raid no longer resets their
    // progress. Mirrors the same per-member IsInCombat() check TickTraversalFollowerGlide's own
    // normal tick already uses to decide who to nudge.
    void RestoreCombatFollowerGlideFollow(RaidLeaderState& state) const;
    // v0.3.7: one-shot retreat issued right after a trash pull is accepted -- drags the Main Tank
    // partway back toward the leader (never all the way) so the fight starts closer to the raid.
    // See traversalPullDragBackDistance.
    void DragMainTankTowardLeader(Player* leader, Player* mainTank, float distance) const;
    // v0.4.27: retreat toward the already-walked MT trail, never toward the spectating human.
    bool RetreatMainTankAlongTrail(Player* mainTank, RaidLeaderState const& state, float distance) const;
    // Toggles Playerbots' own "follow" non-combat and "pull back" combat strategies off
    // (suppress=true) or back on (suppress=false) for the active Main Tank. This prevents both
    // following the human during tank-led travel and returning to the saved firing position after
    // Raid Leader requests an isolation pull. Uses PlayerbotAI::ChangeStrategy, the public API
    // this module already calls directly for DoSpecificAction("pull my target", ...), not a
    // whisper. Safe to call repeatedly; no-ops if already in the requested state on that bot, and
    // restores any previously-suppressed DIFFERENT bot first if the Main Tank identity changed.
    void SetMainTankFollowSuppressed(Player* mainTank, RaidLeaderState& state, bool suppress) const;
    // v0.4.8: toggles the +stay hold (traversalMainTankDownStay) for every alive, same-instance,
    // non-combat raid member other than the leader while traversal is paused waiting for a down
    // Main Tank to come back. apply=true issues "+stay" (BOT_STATE_NON_COMBAT); apply=false clears
    // it back to "-stay". Safe to call even when traversalMainTankDownStay is off -- callers gate on
    // the config themselves, this just does the toggling. Tracks nothing per-bot (unlike
    // SetMainTankFollowSuppressed) since it fires for the whole raid at once, not one tracked GUID.
    void SetRaidStayForMainTankDown(Player* leader, RaidLeaderState& state, bool apply) const;
    // v0.4.8: leader is used only to clear/apply a +stay hold (SetRaidStayForMainTankDown needs the
    // group to do that); nullptr is safe and simply skips that one step, same nullptr-tolerant
    // spirit as SetMainTankFollowSuppressed's restore path.
    // v0.4.10: holdInPlace (default false, preserving old behavior) keeps native follow suppressed
    // and holds the raid together with +stay instead of restoring follow-the-human -- see the
    // definition's own comment and TransitionFlow's call site for when this is set true.
    void ResetTraversalState(Player* leader, RaidLeaderState& state, bool holdInPlace = false) const;
    // v0.3.5: authored route-node progress tracking (RAIDLEADERTESTFINDINGS.md problem 3's real
    // fix). Read-only distance checks against RaidLeaderCatalog route data -- advances
    // state.routeNodeIndex and emits log/advisory text only. Never moves anyone.
    void TickRouteProgress(Player* leader, RaidLeaderState& state, Player* mainTank) const;
    // v0.3.6: clears an active spectate-proxy viewpoint if one is set, restoring the leader's own
    // view. Safe to call unconditionally (no-ops if nothing is attached). Called from
    // SetSpectate(false), Disable(), and the OnPlayerLogout hook (see cs_playerbot_raid_leader.cpp)
    // -- the last of those is the crash-prevention path: Player::SetViewpoint's own comment warns
    // the seer must be reset "immediately... otherwise may crash" if the viewed unit goes away.
    void DetachSpectateProxy(Player* leader, RaidLeaderState& state) const;

    void ExecuteActions(Player* leader, std::vector<RaidLeaderAction> const& actions, char const* phase, RaidLeaderState* state = nullptr);
    void RestoreCombatStrategies(Player* leader, RaidLeaderState& state);
    void SendBotCommand(Player* leader, Player* bot, std::string const& command, std::string const& reason);
    bool SelectorMatches(RaidLeaderSelector selector, Player* bot) const;
    void Tell(Player* leader, std::string const& message) const;
    RaidLeaderProfile const* ProfileByKey(std::string const& key) const;

    RaidLeaderConfig _config;
    uint32 _updateAccumulator = 0;
    std::map<ObjectGuid, RaidLeaderState> _leaders;
};
