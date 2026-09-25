#include "RaidLeaderCatalog.h"

#include <gtest/gtest.h>

#include <unordered_set>

TEST(RaidLeaderCatalog, ClassicRaidFlowsHaveStableEncounterOrder)
{
    RaidLeaderRaidFlowProfile const* moltenCore = FindRaidLeaderRaidFlow(409);
    ASSERT_NE(moltenCore, nullptr);
    EXPECT_EQ(moltenCore->key, "mc");
    EXPECT_EQ(moltenCore->requiredSize, 40);
    ASSERT_EQ(moltenCore->encounters.size(), 10);
    EXPECT_EQ(moltenCore->encounters.front().profileKey, "mc-lucifron");
    EXPECT_EQ(moltenCore->encounters.back().profileKey, "mc-ragnaros");
    EXPECT_EQ(moltenCore->encounters.back().pullPolicy, RaidLeaderPullPolicy::ObserveOnly);
    EXPECT_EQ(moltenCore->encounters.back().activation,
        RaidLeaderEncounterActivation::RagnarosMajordomoGossip);
    EXPECT_TRUE(moltenCore->encounters[4].retreatOnExternalPickup);
    EXPECT_FALSE(moltenCore->encounters[3].retreatOnExternalPickup);

    RaidLeaderRaidFlowProfile const* blackwingLair = FindRaidLeaderRaidFlow(469);
    ASSERT_NE(blackwingLair, nullptr);
    EXPECT_EQ(blackwingLair->key, "bwl");
    EXPECT_EQ(blackwingLair->requiredSize, 40);
    ASSERT_EQ(blackwingLair->encounters.size(), 8);
    EXPECT_EQ(blackwingLair->encounters.front().profileKey, "bwl-razorgore");
    EXPECT_EQ(blackwingLair->encounters.front().activation,
        RaidLeaderEncounterActivation::RazorgoreOrbAndEggs);
    EXPECT_EQ(blackwingLair->encounters.front().progressionRequirement,
        RaidLeaderProgressionRequirement::Mandatory);
    EXPECT_TRUE(blackwingLair->encounters.front().hasMainTankActivationStaging);
    EXPECT_NEAR(blackwingLair->encounters.front().mainTankActivationX, -7629.6636f, 0.01f);
    EXPECT_NEAR(blackwingLair->encounters.front().mainTankActivationY, -1027.5193f, 0.01f);
    EXPECT_NEAR(blackwingLair->encounters.front().mainTankActivationZ, 411.37592f, 0.01f);
    EXPECT_NEAR(blackwingLair->encounters.front().mainTankActivationO, 0.5585674f, 0.0001f);
    EXPECT_EQ(blackwingLair->encounters[1].activation,
        RaidLeaderEncounterActivation::VaelastraszGossip);
    EXPECT_EQ(blackwingLair->encounters[1].progressionRequirement,
        RaidLeaderProgressionRequirement::Mandatory);
    EXPECT_EQ(blackwingLair->encounters[2].activation,
        RaidLeaderEncounterActivation::None);
    EXPECT_EQ(blackwingLair->encounters.back().profileKey, "bwl-nefarian");
    EXPECT_EQ(blackwingLair->encounters.back().activation,
        RaidLeaderEncounterActivation::NefarianGossip);
}

TEST(RaidLeaderCatalog, BlackwingLairRecordedRouteMatchesEncounterGates)
{
    RaidLeaderRoute const* route = FindRaidLeaderRouteByKey("bwl");
    ASSERT_NE(route, nullptr);
    EXPECT_EQ(route->mapId, 469);
    ASSERT_EQ(route->nodes.size(), 263);

    constexpr uint32 BossGates[] = {14, 85, 132, 205, 212, 234};
    for (uint32 index : BossGates)
        EXPECT_EQ(route->nodes[index].type, RaidLeaderRouteNodeType::Boss) << index;
    EXPECT_EQ(route->nodes[0].type, RaidLeaderRouteNodeType::Interact);
    EXPECT_FALSE(IsRaidLeaderRouteNodeGenericallySkippable(route->nodes[0].type));
    EXPECT_FALSE(IsRaidLeaderRouteNodeGenericallySkippable(route->nodes[14].type));
    EXPECT_TRUE(IsRaidLeaderRouteNodeGenericallySkippable(RaidLeaderRouteNodeType::Move));
    EXPECT_EQ(route->nodes[260].type, RaidLeaderRouteNodeType::Interact);

    for (uint32 index = 0; index + 1 < route->nodes.size(); ++index)
        EXPECT_EQ(route->nodes[index].nextIndex, index + 1) << index;
    EXPECT_EQ(route->nodes.back().nextIndex, 262);
}

TEST(RaidLeaderCatalog, MoltenCoreSubGoalsCoverAreasAndBosses)
{
    RaidLeaderRaidFlowProfile const* moltenCore = FindRaidLeaderRaidFlow(409);
    ASSERT_NE(moltenCore, nullptr);
    ASSERT_EQ(moltenCore->subGoals.size(), 20);

    EXPECT_EQ(moltenCore->subGoals.front().type, RaidLeaderSubGoalType::Area);
    EXPECT_EQ(moltenCore->subGoals.front().routeStartNode, 0);
    EXPECT_EQ(moltenCore->subGoals.back().type, RaidLeaderSubGoalType::Boss);
    EXPECT_EQ(moltenCore->subGoals.back().encounterProfileKey, "mc-ragnaros");
    EXPECT_NE(FindRaidLeaderSubGoal(*moltenCore, "mc-area-garr"), nullptr);
}

TEST(RaidLeaderCatalog, EveryFlowStepHasAUniqueEncounterProfile)
{
    std::unordered_set<std::string> keys;
    for (RaidLeaderRaidFlowProfile const& flow : GetRaidLeaderRaidFlows())
    {
        for (RaidLeaderEncounterStep const& step : flow.encounters)
        {
            EXPECT_TRUE(keys.insert(step.profileKey).second) << step.profileKey;
            EXPECT_NE(FindRaidLeaderEncounterStep(step.profileKey), nullptr) << step.profileKey;

            bool profileFound = false;
            for (RaidLeaderProfile const& profile : GetRaidLeaderProfiles())
                if (profile.key == step.profileKey)
                    profileFound = true;
            EXPECT_TRUE(profileFound) << step.profileKey;
        }
    }
}

TEST(RaidLeaderCatalog, ScriptedClassicStartsRemainObserveOnly)
{
    EXPECT_EQ(FindRaidLeaderEncounterStep("mc-majordomo")->pullPolicy, RaidLeaderPullPolicy::ObserveOnly);
    EXPECT_EQ(FindRaidLeaderEncounterStep("mc-ragnaros")->pullPolicy, RaidLeaderPullPolicy::ObserveOnly);
    EXPECT_EQ(FindRaidLeaderEncounterStep("bwl-razorgore")->pullPolicy, RaidLeaderPullPolicy::ObserveOnly);
    EXPECT_EQ(FindRaidLeaderEncounterStep("bwl-vael")->pullPolicy, RaidLeaderPullPolicy::ObserveOnly);
    EXPECT_EQ(FindRaidLeaderEncounterStep("bwl-nefarian")->pullPolicy, RaidLeaderPullPolicy::ObserveOnly);
}

TEST(RaidLeaderCatalog, SemanticRecorderNodeNamesAreStable)
{
    EXPECT_STREQ(RaidLeaderRouteNodeTypeName(RaidLeaderRouteNodeType::Move), "MOVE");
    EXPECT_STREQ(RaidLeaderRouteNodeTypeName(RaidLeaderRouteNodeType::Formation), "FORMATION");
    EXPECT_STREQ(RaidLeaderRouteNodeTypeName(RaidLeaderRouteNodeType::Boss), "BOSS");
    EXPECT_STREQ(RaidLeaderRouteNodeTypeName(RaidLeaderRouteNodeType::MovingBoss), "MOVINGBOSS");
    EXPECT_STREQ(RaidLeaderRouteNodeTypeName(RaidLeaderRouteNodeType::Interact), "INTERACT");
    EXPECT_STREQ(RaidLeaderRouteNodeTypeName(RaidLeaderRouteNodeType::TrashSpawn), "TRASHSPAWN");
    EXPECT_STREQ(RaidLeaderRouteNodeTypeName(RaidLeaderRouteNodeType::Steps), "STEPS");

    EXPECT_TRUE(IsRaidLeaderRouteNodeGenericallySkippable(RaidLeaderRouteNodeType::Move));
    EXPECT_FALSE(IsRaidLeaderRouteNodeGenericallySkippable(RaidLeaderRouteNodeType::Formation));
    EXPECT_FALSE(IsRaidLeaderRouteNodeGenericallySkippable(RaidLeaderRouteNodeType::MovingBoss));
    EXPECT_FALSE(IsRaidLeaderRouteNodeGenericallySkippable(RaidLeaderRouteNodeType::TrashSpawn));
    EXPECT_FALSE(IsRaidLeaderRouteNodeGenericallySkippable(RaidLeaderRouteNodeType::Steps));
}
