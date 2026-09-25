# Claude handoff — Raid Leader v0.4.28

Baseline: user's latest uploaded v0.4.27a adaptive-auto-pull module.

Added a hard combat interlock in TickAutonomousTraversal at two boundaries: immediately after target acquisition and immediately before IssueMainTankPull. If managed raid / MT / selected target is already in combat, pending target/retry state is discarded, traversalCombatSeen is armed, and Raid Leader yields to Playerbots. Normal combat quiet + recovery causes a fresh scan. This fixes live MC Leeroy chain-pulls caused by incidental aggro occurring after the original top-of-tick combat check.

No threshold changes to Direct/PullBack/Safe, Risk, casualty reintegration, route watchdog, or cohesion.
