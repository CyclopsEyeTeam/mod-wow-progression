#pragma once

#include "Define.h"

#include <string>
#include <vector>

enum class RaidLeaderCoverage
{
    NativeComplete,
    NativePartial,
    ManualGap,
    Unknown
};

enum class RaidLeaderSelector
{
    AllBots,
    Shamans,
    Ranged,
    MainTank
};

enum class RaidLeaderDynamicRule
{
    None,
    CuratorEvocation,
    NefarianPhase3
};

enum class RaidLeaderPullPolicy
{
    ObserveOnly,
    MainTankPull
};

enum class RaidLeaderEncounterActivation
{
    None,
    RazorgoreOrbAndEggs,
    VaelastraszGossip,
    RagnarosMajordomoGossip,
    NefarianGossip
};

enum class RaidLeaderProgressionRequirement
{
    Optional,
    Mandatory
};

struct RaidLeaderEncounterStep
{
    std::string profileKey;
    uint32 creatureEntry;
    RaidLeaderPullPolicy pullPolicy;
    // Optional InstanceScript boss-state id. When set, Raid Leader can reconstruct
    // completed encounters after a worldserver/module restart instead of relying only
    // on in-memory kill history from the current process.
    uint32 instanceBossId = 0xFFFFFFFFu;
    RaidLeaderEncounterActivation activation = RaidLeaderEncounterActivation::None;
    // A roaming boss may collide with the raid before the planned pull. Opt-in encounters can
    // briefly send the Main Tank back over its safe trail to drag that accidental pickup clear.
    bool retreatOnExternalPickup = false;
    // Mandatory objectives may never be bypassed merely because their boss or interaction is not
    // currently targetable. They must complete, or pause progression with an explicit reason.
    RaidLeaderProgressionRequirement progressionRequirement = RaidLeaderProgressionRequirement::Mandatory;
    // Optional encounter-authored point where the Main Tank must stage before a scripted
    // interaction controller advances. This is distinct from the general traversal route.
    bool hasMainTankActivationStaging = false;
    float mainTankActivationX = 0.0f;
    float mainTankActivationY = 0.0f;
    float mainTankActivationZ = 0.0f;
    float mainTankActivationO = 0.0f;
    float mainTankActivationArrivalRadius = 3.0f;
};

enum class RaidLeaderSubGoalType
{
    Area,
    Boss
};

// An authored, player-fillable objective within a raid. Area goals own a contiguous route-node
// range; boss goals point at one encounter profile. This keeps the high-level route readable
// without discarding the dense recorded breadcrumbs used for physical movement.
struct RaidLeaderSubGoal
{
    std::string key;
    std::string label;
    RaidLeaderSubGoalType type = RaidLeaderSubGoalType::Area;
    uint32 routeStartNode = 0;
    uint32 routeEndNode = 0;
    std::string encounterProfileKey;
};

struct RaidLeaderRaidFlowProfile
{
    std::string key;
    std::string raidName;
    uint32 mapId;
    std::vector<RaidLeaderEncounterStep> encounters;
    uint32 requiredSize = 40;
    std::vector<RaidLeaderSubGoal> subGoals;
};

struct RaidLeaderAction
{
    RaidLeaderSelector selector;
    std::string command;
    std::string reason;
};

struct RaidLeaderProfile
{
    std::string key;
    std::string bossName;
    std::string raidName;
    std::vector<std::string> aliases;
    RaidLeaderCoverage coverage;
    std::string nativeSummary;
    std::string advisory;
    std::vector<RaidLeaderAction> onEngage;
    std::vector<RaidLeaderAction> onEnd;
    RaidLeaderDynamicRule dynamicRule = RaidLeaderDynamicRule::None;
};

std::vector<RaidLeaderProfile> const& GetRaidLeaderProfiles();
std::vector<RaidLeaderRaidFlowProfile> const& GetRaidLeaderRaidFlows();
RaidLeaderProfile const* FindRaidLeaderProfile(std::string const& creatureName);
RaidLeaderRaidFlowProfile const* FindRaidLeaderRaidFlow(uint32 mapId);
RaidLeaderEncounterStep const* FindRaidLeaderEncounterStep(std::string const& profileKey);
RaidLeaderSubGoal const* FindRaidLeaderSubGoal(RaidLeaderRaidFlowProfile const& flow,
    std::string const& subGoalKey);
char const* RaidLeaderCoverageName(RaidLeaderCoverage coverage);

// v0.3.5: authored per-raid route nodes (RAIDLEADERTESTFINDINGS.md problem 3's real fix).
// Loaded from real in-game '.raidleader route dump' captures (see the route recorder in
// cs_playerbot_raid_leader.cpp), not guessed coordinates -- same "verify against real data"
// discipline as the Guild Progression Envoy NPC placements. Node types match the RALLY/MOVE/
// TRASH/BOSS/INTERACT/WAIT/REGROUP/CHECKPOINT/COMPLETE model UNDERBELLYOFNORTHRENDDESIGN.md
// already assumes.
enum class RaidLeaderRouteNodeType
{
    // Public v0.5 authoring vocabulary. Only Move is a plain breadcrumb; the others are
    // deliberate raid-control points.
    Formation,
    MovingBoss,
    TrashSpawn,
    Steps,

    // Legacy catalog values retained so existing MC/BWL captures continue unchanged.
    Rally,
    Move,
    Trash,
    Boss,
    Interact,
    Wait,
    Regroup,
    Risk,
    Checkpoint,
    Complete
};

constexpr bool IsRaidLeaderRouteNodeGenericallySkippable(RaidLeaderRouteNodeType type)
{
    return type == RaidLeaderRouteNodeType::Move || type == RaidLeaderRouteNodeType::Trash ||
        type == RaidLeaderRouteNodeType::Rally || type == RaidLeaderRouteNodeType::Regroup ||
        type == RaidLeaderRouteNodeType::Wait;
}

struct RaidLeaderRouteNode
{
    uint32 index = 0;
    RaidLeaderRouteNodeType type = RaidLeaderRouteNodeType::Move;
    std::string label;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    float o = 0.0f;
    // Yards. How close the traversal anchor (currently the Main Tank) needs to get before this
    // node counts as "reached" and progress advances to nextIndex. Intentionally generous by
    // default -- this only ever drives logging/advisory text, never movement, so false-negatives
    // (never quite "arriving") are the failure mode to avoid, not false-positives.
    float arrivalRadius = 20.0f;
    // Defaults to index + 1 (linear walk order) when the route is loaded; kept explicit so a
    // future authored route can branch or skip without changing this struct.
    uint32 nextIndex = 0;
};

struct RaidLeaderRoute
{
    std::string key;
    uint32 mapId = 0;
    std::vector<RaidLeaderRouteNode> nodes;
};

std::vector<RaidLeaderRoute> const& GetRaidLeaderRoutes();
RaidLeaderRoute const* FindRaidLeaderRouteForMap(uint32 mapId);
RaidLeaderRoute const* FindRaidLeaderRouteByKey(std::string const& key);
char const* RaidLeaderRouteNodeTypeName(RaidLeaderRouteNodeType type);
