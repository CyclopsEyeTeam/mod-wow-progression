#include "RaidLeaderFlowPolicy.h"

#include <gtest/gtest.h>

TEST(RaidLeaderFlowPolicy, ReadyRequiresContinuousStableWindow)
{
    EXPECT_EQ(EvaluateRaidLeaderStableWindow(true, 2999, 5000, 3000, 60000),
        RaidLeaderTimedDecision::Wait);
    EXPECT_EQ(EvaluateRaidLeaderStableWindow(true, 3000, 5000, 3000, 60000),
        RaidLeaderTimedDecision::Advance);
    EXPECT_EQ(EvaluateRaidLeaderStableWindow(false, 3000, 5000, 3000, 60000),
        RaidLeaderTimedDecision::Wait);
}

TEST(RaidLeaderFlowPolicy, TimeoutsPauseWithoutCreatingAnotherPullEdge)
{
    EXPECT_EQ(EvaluateRaidLeaderTimeout(14999, 15000), RaidLeaderTimedDecision::Wait);
    EXPECT_EQ(EvaluateRaidLeaderTimeout(15000, 15000), RaidLeaderTimedDecision::Timeout);
    EXPECT_FALSE(IsRaidLeaderFlowTransitionAllowed(RaidLeaderFlowPhase::Paused,
        RaidLeaderFlowPhase::Pulling));
}

TEST(RaidLeaderFlowPolicy, AllowedEdgesMatchTheAutonomousLifecycle)
{
    EXPECT_TRUE(IsRaidLeaderFlowTransitionAllowed(RaidLeaderFlowPhase::Ready,
        RaidLeaderFlowPhase::Pulling));
    EXPECT_TRUE(IsRaidLeaderFlowTransitionAllowed(RaidLeaderFlowPhase::Ready,
        RaidLeaderFlowPhase::Activating));
    EXPECT_TRUE(IsRaidLeaderFlowTransitionAllowed(RaidLeaderFlowPhase::Activating,
        RaidLeaderFlowPhase::Combat));
    EXPECT_FALSE(IsRaidLeaderFlowTransitionAllowed(RaidLeaderFlowPhase::Activating,
        RaidLeaderFlowPhase::Pulling));
    EXPECT_TRUE(IsRaidLeaderFlowTransitionAllowed(RaidLeaderFlowPhase::Pulling,
        RaidLeaderFlowPhase::Combat));
    EXPECT_TRUE(IsRaidLeaderFlowTransitionAllowed(RaidLeaderFlowPhase::Combat,
        RaidLeaderFlowPhase::Recovery));
    EXPECT_TRUE(IsRaidLeaderFlowTransitionAllowed(RaidLeaderFlowPhase::Recovery,
        RaidLeaderFlowPhase::NextEncounter));
    EXPECT_FALSE(IsRaidLeaderFlowTransitionAllowed(RaidLeaderFlowPhase::Recovery,
        RaidLeaderFlowPhase::Pulling));
}

TEST(RaidLeaderFlowPolicy, RouteReconciliationCannotCrossAnUnresolvedBossGate)
{
    EXPECT_EQ(ConstrainRaidLeaderRouteCursorToBossGate(273, 260, 260, true), 260);
    EXPECT_EQ(ConstrainRaidLeaderRouteCursorToBossGate(273, 260, 260, false), 273);
    EXPECT_EQ(ConstrainRaidLeaderRouteSearchToBossGate(252, 332, 260, true), 261);
    EXPECT_EQ(ConstrainRaidLeaderRouteSearchToBossGate(261, 341, 260, true), 341);
}

TEST(RaidLeaderFlowPolicy, MandatoryInteractionRetriesAreBoundedAndRequireConfirmation)
{
    EXPECT_EQ(EvaluateRaidLeaderInteraction(false, false, 0, 0, 8),
        RaidLeaderInteractionDecision::Wait);
    EXPECT_EQ(EvaluateRaidLeaderInteraction(false, true, 500, 1, 8),
        RaidLeaderInteractionDecision::Wait);
    EXPECT_EQ(EvaluateRaidLeaderInteraction(false, true, 0, 1, 8),
        RaidLeaderInteractionDecision::Retry);
    EXPECT_EQ(EvaluateRaidLeaderInteraction(false, true, 0, 8, 8),
        RaidLeaderInteractionDecision::Block);
    EXPECT_EQ(EvaluateRaidLeaderInteraction(true, true, 0, 8, 8),
        RaidLeaderInteractionDecision::Confirmed);
}

TEST(RaidLeaderFlowPolicy, MassCasualtiesCannotUseSurvivorOnlyRecovery)
{
    EXPECT_FALSE(IsRaidLeaderMassCasualty(39, 19, 50));
    EXPECT_TRUE(IsRaidLeaderMassCasualty(39, 20, 50));
    EXPECT_TRUE(IsRaidLeaderMassCasualty(39, 38, 50));
    EXPECT_FALSE(IsRaidLeaderMassCasualty(0, 0, 50));
}
