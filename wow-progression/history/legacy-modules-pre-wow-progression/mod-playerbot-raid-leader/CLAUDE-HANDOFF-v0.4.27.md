# Claude handoff — v0.4.27

Baseline: exact Cyclops v0.4.26 source.

This patch adds adaptive trash-pull policy without removing v0.4.19 Risk logic or v0.4.26 casualty reintegration.

Policies:
- Direct: close + LOS + uncrowded.
- PullBack: normal medium pull; retreat along MT trail.
- Safe: Risk, no LOS, nearby hostile, or long target; short route approach then larger trail retreat.

Important ownership rule: Raid Leader only chooses/opens the pull. Playerbots continues to own actual combat. Retreat reference is the MT traversal trail, never the human leader.

Please preserve the existing Risk enum/pathfinding groundwork.

Build-unconfirmed; B -> S required.
