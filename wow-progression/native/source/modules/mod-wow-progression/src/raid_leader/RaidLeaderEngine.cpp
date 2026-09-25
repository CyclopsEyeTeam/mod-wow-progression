#include "RaidLeaderEngine.h"
#include "RaidLeaderFlowPolicy.h"

#include "Cell.h"
#include "CellImpl.h"
#include "CharacterCache.h"
#include "Chat.h"
#include "Config.h"
#include "Creature.h"
#include "Event.h"
#include "GameObject.h"
#include "Group.h"
#include "GridNotifiers.h"
#include "GridNotifiersImpl.h"
#include "InstanceScript.h"
#include "Log.h"
#include "Map.h"
#include "MapMgr.h"
#include "MotionMaster.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "AiFactory.h"
#include "PlayerbotAI.h"
#include "PlayerbotMgr.h"
#include "SharedDefines.h"
#include "SpellInfo.h"
#include "SpellMgr.h"
#include "Unit.h"
#include "WorldPacket.h"
#include "WorldSession.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <list>
#include <sstream>
#include <vector>

// Raid Leader consumes only Guild Progression's public manager surface. Both remain separate
// internal subsystems, but the combined module guarantees that this interface is present.
#include "../guild_progression/GuildProgressionMgr.h"
#define RAIDLEADER_HAS_GUILD_PROGRESSION 1

namespace
{

bool IsEncounterDoneInInstance(Player* leader, RaidLeaderEncounterStep const& step)
{
    if (!leader || step.instanceBossId == 0xFFFFFFFFu)
        return false;

    Map* map = leader->GetMap();
    InstanceMap* instanceMap = map ? map->ToInstanceMap() : nullptr;
    InstanceScript* instance = instanceMap ? instanceMap->GetInstanceScript() : nullptr;
    return instance && instance->GetBossState(step.instanceBossId) == DONE;
}

GameObject* FindNearestReadyRazorgoreEgg(Creature* boss)
{
    if (!boss)
        return nullptr;

    std::list<GameObject*> eggs;
    boss->GetGameObjectListWithEntryInGrid(eggs, 177807, 200.0f);
    GameObject* nearest = nullptr;
    float nearestDistance = std::numeric_limits<float>::max();
    for (GameObject* egg : eggs)
    {
        if (!egg || !egg->isSpawned() || egg->getLootState() != GO_READY)
            continue;

        float distance = boss->GetDistance(egg);
        if (!nearest || distance < nearestDistance)
        {
            nearest = egg;
            nearestDistance = distance;
        }
    }
    return nearest;
}

bool ParseCombatStrategyCommand(std::string const& command, std::string& strategy, bool& enable)
{
    // Playerbots strategy command syntax: co +strategy / co -strategy.
    if (command.size() < 5 || command.rfind("co ", 0) != 0)
        return false;

    char op = command[3];
    if (op != '+' && op != '-')
        return false;

    strategy = command.substr(4);
    while (!strategy.empty() && strategy.front() == ' ')
        strategy.erase(strategy.begin());
    while (!strategy.empty() && strategy.back() == ' ')
        strategy.pop_back();

    if (strategy.empty() || strategy.find(',') != std::string::npos || strategy.find('~') != std::string::npos)
        return false;

    enable = op == '+';
    return true;
}

void LogEncounterTransition(Player* leader, RaidLeaderState const& state, char const* oldState,
    char const* newState, char const* reason, RaidLeaderProfile const* profile, Creature* boss = nullptr)
{
    if (!leader)
        return;

    Group* group = leader->GetGroup();
    std::string groupGuid = group ? group->GetGUID().ToString() : "none";
    std::string bossGuid = boss ? boss->GetGUID().ToString() : state.bossGuid.ToString();
    std::string bossName = boss ? boss->GetName() : (profile ? profile->bossName : "none");
    uint32 bossEntry = boss ? boss->GetEntry() : 0;

    LOG_INFO("module.wowprogression.raidleader",
        "[RaidLeader] transition old={} new={} reason={} leader={} leaderGuid={} groupGuid={} map={} instance={} "
        "raid={} encounter={} profile={} boss={} bossEntry={} bossGuid={}",
        oldState, newState, reason, leader->GetName(), leader->GetGUID().ToString(), groupGuid,
        leader->GetMapId(), leader->GetInstanceId(), profile ? profile->raidName : "none",
        profile ? profile->bossName : "none", profile ? profile->key : "none", bossName, bossEntry, bossGuid);
}

char const* FlowPhaseName(RaidLeaderFlowPhase phase)
{
    switch (phase)
    {
        case RaidLeaderFlowPhase::Watching:      return "watching";
        case RaidLeaderFlowPhase::Ready:         return "ready";
        case RaidLeaderFlowPhase::Activating:    return "scripted-activation";
        case RaidLeaderFlowPhase::Pulling:       return "main-tank-pull";
        case RaidLeaderFlowPhase::Combat:        return "combat";
        case RaidLeaderFlowPhase::Recovery:      return "recovery";
        case RaidLeaderFlowPhase::NextEncounter: return "next-encounter";
        case RaidLeaderFlowPhase::Paused:        return "paused";
    }
    return "unknown";
}

// v0.3.5: turns a route node's position into a rough 8-way compass hint relative to a mover
// (e.g. "NE ~42yd"). Read-only text for leader advisory/log lines -- never used to move anyone.
// WoW orientation 0 = facing +X (east), increasing counter-clockwise toward +Y (north), matching
// the o= values the route recorder itself captures from Player::GetOrientation().
std::string RouteBearingHint(float fromX, float fromY, float toX, float toY, float distance)
{
    static char const* directions[8] = { "E", "NE", "N", "NW", "W", "SW", "S", "SE" };
    float angle = std::atan2(toY - fromY, toX - fromX);
    if (angle < 0.0f)
        angle += 2.0f * static_cast<float>(M_PI);
    uint32 sector = static_cast<uint32>((angle / (2.0f * static_cast<float>(M_PI)) * 8.0f) + 0.5f) % 8;
    return std::string(directions[sector]) + " ~" + std::to_string(static_cast<int>(distance)) + "yd";
}

// AzerothCore's Creature::SelectNearestTarget() (Creature.h/.cpp) is not available on Player, so the
// traversal scan anchor (the Main Tank bot, a Player) needs its own nearest-hostile search. This
// mirrors Acore::NearestHostileUnitCheck (GridNotifiers.h) but is parameterized on a Unit* anchor
// instead of being hard-typed to Creature const*.
class NearestHostileUnitToAnchorCheck
{
public:
    // v0.4.6 (2026-08-30, debug handoff from a session run while offline -- confirmed against
    // source before acting on it): optional exclude map, keyed by GUID, of targets recently
    // abandoned as stuck (RaidLeaderState::traversalStuckCooldowns). Without this, a target that
    // just timed out on PullStuckTimeoutMs would immediately be re-selected again next scan --
    // still the nearest/most route-forward eligible hostile -- producing an infinite stuck loop on
    // one bad mob instead of ever trying something else. nullptr (the default) disables exclusion,
    // preserving every existing call site's behavior.
    NearestHostileUnitToAnchorCheck(Unit const* anchor, Unit const* attacker, float dist,
        std::map<ObjectGuid, uint32> const* excludeGuids = nullptr)
        : _anchor(anchor), _attacker(attacker), _range(dist == 0.0f ? 9999.0f : dist),
          _excludeGuids(excludeGuids)
    {
    }

    bool operator()(Unit* u)
    {
        if (_excludeGuids && _excludeGuids->count(u->GetGUID()))
            return false;
        if (!_anchor->IsWithinDistInMap(u, _range, true, false, false))
            return false;
        if (!_attacker->IsValidAttackTarget(u))
            return false;

        _range = _anchor->GetDistance(u); // shrink the search range so VisitObjects converges on the nearest hit
        return true;
    }

private:
    Unit const* _anchor;
    Unit const* _attacker;
    float _range;
    std::map<ObjectGuid, uint32> const* _excludeGuids;
};

// v0.4.3 (2026-08-30, live-test finding -- "we hit a lot of routes before making it anywhere"):
// same nearest-in-range convergence idiom as NearestHostileUnitToAnchorCheck above -- Acore's
// UnitLastSearcher keeps overwriting its result with whatever candidate most recently returned
// true from operator(), so a check that only ever accepts a STRICTLY closer candidate than the
// best one seen so far is left holding the best candidate once the cell scan finishes (that check
// class shrinks _range for this; this one shrinks _bestAnchorDistSq instead -- same mechanism,
// different ranking metric). scanAnchor/scanRadius/attacker still gate which candidates are even
// eligible at all -- IDENTICAL feasibility bound to the plain nearest-hostile check (same radius,
// same IsValidAttackTarget gate) -- this only changes which of those already-eligible candidates
// wins: the one closest to anchorX/Y/Z (a point somewhere ahead along the authored route) instead
// of the one closest to the Main Tank's own current, possibly-stopped position. Plain raw
// Unit::GetPosition* distance is used instead of WorldObject::GetDistance because the anchor point
// is a route waypoint, not a WorldObject -- there is nothing in the world to call GetDistance
// against.
class NearestHostileTowardPointCheck
{
public:
    // v0.4.6: same exclude-map addition as NearestHostileUnitToAnchorCheck above, same reason --
    // see that class's comment.
    NearestHostileTowardPointCheck(Unit const* scanAnchor, Unit const* attacker, float scanRadius,
        float anchorX, float anchorY, float anchorZ,
        std::map<ObjectGuid, uint32> const* excludeGuids = nullptr)
        : _scanAnchor(scanAnchor), _attacker(attacker), _scanRadius(scanRadius),
          _anchorX(anchorX), _anchorY(anchorY), _anchorZ(anchorZ),
          _bestAnchorDistSq(std::numeric_limits<float>::max()), _excludeGuids(excludeGuids)
    {
    }

    bool operator()(Unit* u)
    {
        if (_excludeGuids && _excludeGuids->count(u->GetGUID()))
            return false;
        if (!_scanAnchor->IsWithinDistInMap(u, _scanRadius, true, false, false))
            return false;
        if (!_attacker->IsValidAttackTarget(u))
            return false;

        float dx = u->GetPositionX() - _anchorX;
        float dy = u->GetPositionY() - _anchorY;
        float dz = u->GetPositionZ() - _anchorZ;
        float distSq = dx * dx + dy * dy + dz * dz;
        if (distSq >= _bestAnchorDistSq)
            return false;

        _bestAnchorDistSq = distSq;
        return true;
    }

private:
    Unit const* _scanAnchor;
    Unit const* _attacker;
    float _scanRadius;
    float _anchorX;
    float _anchorY;
    float _anchorZ;
    float _bestAnchorDistSq;
    std::map<ObjectGuid, uint32> const* _excludeGuids;
};

// v0.4.38: unlike NearestHostileUnitToAnchorCheck/NearestHostileTowardPointCheck above, which both
// shrink down to a single best-seen candidate as Acore::UnitLastSearcher scans (by design -- that's
// the right tool for "give me THE nearest one"), pack-aware targeting needs every eligible hostile in
// range at once so FindTraversalTargetPackAware can cluster them. Acore::UnitListSearcher (verified
// against this project's own staged AzerothCore core source -- GridNotifiers.h's real template
// signature, and a real working usage example in SpellAuraEffects.cpp) accepts every candidate that
// returns true from operator(), so this check has no "best so far" state at all -- it just repeats
// the same feasibility gate (radius + IsValidAttackTarget) every other check here already uses.
class HostileUnitsInRangeCheck
{
public:
    HostileUnitsInRangeCheck(Unit const* scanAnchor, Unit const* attacker, float scanRadius)
        : _scanAnchor(scanAnchor), _attacker(attacker), _scanRadius(scanRadius)
    {
    }

    bool operator()(Unit* u)
    {
        if (!_scanAnchor->IsWithinDistInMap(u, _scanRadius, true, false, false))
            return false;
        if (!_attacker->IsValidAttackTarget(u))
            return false;
        return true;
    }

private:
    Unit const* _scanAnchor;
    Unit const* _attacker;
    float _scanRadius;
};
}

RaidLeaderEngine& RaidLeaderEngine::Instance()
{
    static RaidLeaderEngine instance;
    return instance;
}

void RaidLeaderEngine::LoadConfig()
{
    _config.enable = sConfigMgr->GetOption<bool>("RaidLeader.Enable", true);
    _config.simplifiedV05 = sConfigMgr->GetOption<bool>("RaidLeader.V05.SimplifiedController", true);
    _config.strictCombatYield = sConfigMgr->GetOption<bool>("RaidLeader.V05.StrictCombatYield", true);
    _config.formationEnabled = sConfigMgr->GetOption<bool>("RaidLeader.V05.Formation.Enabled", true);
    _config.formationArrivalRadius = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.V05.Formation.ArrivalRadius", 3.0f), 1.0f, 10.0f);
    _config.formationLateralSpacing = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.V05.Formation.LateralSpacing", 3.0f), 1.0f, 8.0f);
    _config.updateIntervalMs = std::max<uint32>(100, sConfigMgr->GetOption<uint32>("RaidLeader.UpdateIntervalMs", 500));
    _config.announceEncounter = sConfigMgr->GetOption<bool>("RaidLeader.AnnounceEncounter", true);
    _config.advisoryMessages = sConfigMgr->GetOption<bool>("RaidLeader.AdvisoryMessages", true);
    _config.automateDocumentedCommands = sConfigMgr->GetOption<bool>("RaidLeader.AutomateDocumentedCommands", true);
    _config.restoreStrategies = sConfigMgr->GetOption<bool>("RaidLeader.RestoreStrategiesAfterEncounter", true);
    _config.encounterLostGraceMs = std::max<uint32>(1000, sConfigMgr->GetOption<uint32>("RaidLeader.EncounterLostGraceMs", 10000));
    _config.curatorEvocationManaPct = std::min<uint32>(100, sConfigMgr->GetOption<uint32>("RaidLeader.CuratorEvocationManaPct", 5));
    _config.lurkerAutoEquipUpgrade = sConfigMgr->GetOption<bool>("RaidLeader.LurkerAutoEquipUpgrade", true);
    _config.nefarianPhase3HealthPct = std::min<uint32>(100, sConfigMgr->GetOption<uint32>("RaidLeader.NefarianPhase3HealthPct", 0));
    _config.autonomousFlowEnable = sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Enable", true);
    _config.autonomousFlowRequireGo = sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.RequireGoCommand", true);
    // v0.4.39: see this field's own header comment.
    _config.guildProgressionCompletionHookEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.GuildProgressionCompletionHookEnabled", true);
    _config.guildProgressionAutoDismissEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.GuildProgressionAutoDismissEnabled", true);
    _config.guildProgressionAutoDismissDelayMs = std::max<uint32>(10000,
        sConfigMgr->GetOption<uint32>("RaidLeader.GuildProgressionAutoDismissDelayMs", 60000));
    _config.flowReadyStableMs = std::max<uint32>(500,
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.ReadyStableMs", 3000));
    _config.flowReadyTimeoutMs = std::max<uint32>(_config.flowReadyStableMs,
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.ReadyTimeoutMs", 60000));
    _config.flowPullTimeoutMs = std::max<uint32>(1000,
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.PullTimeoutMs", 15000));
    _config.flowScriptedActivationTimeoutMs = std::max<uint32>(60000,
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.ScriptedActivationTimeoutMs", 300000));
    _config.flowScriptedActionIntervalMs = std::max<uint32>(500,
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.ScriptedActionIntervalMs", 1500));
    _config.flowScriptedInteractionMaxAttempts = std::clamp<uint32>(
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.ScriptedInteractionMaxAttempts", 8), 1, 20);
    _config.flowRecoveryStableMs = std::max<uint32>(500,
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.RecoveryStableMs", 5000));
    _config.flowRecoveryTimeoutMs = std::max<uint32>(_config.flowRecoveryStableMs,
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.RecoveryTimeoutMs", 120000));
    _config.flowWipeRecoveryEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.WipeRecoveryEnabled", true);
    _config.flowWipeRecoveryDeadPct = std::clamp<uint32>(
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.WipeRecoveryDeadPct", 50), 25, 100);
    _config.flowWipeRecoveryDelayMs = std::max<uint32>(5000,
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.WipeRecoveryDelayMs", 10000));
    _config.flowRecoveryReleaseDeadBots =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.RecoveryReleaseDeadBots", true);
    _config.flowRecoveryContinueWithSurvivors =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.RecoveryContinueWithSurvivors", true);
    _config.casualtyReintegrationEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.CasualtyReintegrationEnabled", true);
    _config.casualtyReintegrationTimeoutMs = std::max<uint32>(5000,
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.CasualtyReintegrationTimeoutMs", 30000));
    _config.casualtyReintegrationTrailLagDistance = std::max(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.CasualtyReintegrationTrailLagDistance", 30.0f), 0.0f);
    _config.flowReadyMinHealthPct = std::min<uint32>(100,
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.ReadyMinHealthPct", 90));
    _config.flowReadyMinManaPct = std::min<uint32>(100,
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.ReadyMinManaPct", 75));
    _config.flowReadyMaxDistance = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.ReadyMaxDistance", 60.0f), 10.0f, 200.0f);
    _config.flowRequireAllManagedBotsReady =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.RequireAllManagedBotsReady", true);
    // v0.4.38 boss safety -- see these fields' own header comments.
    _config.flowBossSurroundingMobsGateEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.BossSurroundingMobsGateEnabled", true);
    _config.flowBossSurroundingMobsRadius = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.BossSurroundingMobsRadius", 20.0f), 5.0f, 100.0f);
    _config.flowBossSurroundingMobsMaxCount = std::clamp<uint32>(
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.BossSurroundingMobsMaxCount", 5), 1, 40);
    _config.flowBossMovingSafePullEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.BossMovingSafePullEnabled", true);
    _config.flowBossApproachRetreatEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.BossApproachRetreatEnabled", true);
    _config.flowBossApproachRetreatTriggerDistance = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.BossApproachRetreatTriggerDistance", 45.0f),
        10.0f, 100.0f);
    _config.flowBossApproachRetreatStepDistance = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.BossApproachRetreatStepDistance", 8.0f),
        2.0f, 20.0f);
    _config.flowBossApproachClosingToleranceDistance = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.BossApproachClosingToleranceDistance", 0.25f),
        0.05f, 5.0f);
    _config.flowBossApproachRetreatCooldownMs = std::max<uint32>(500,
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.BossApproachRetreatCooldownMs", 1500));
    _config.flowUnexpectedPickupFallbackEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.UnexpectedBossPickupFallbackEnabled", true);
    _config.flowUnexpectedPickupFallbackDistance = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.UnexpectedBossPickupFallbackDistance", 30.0f),
        10.0f, 60.0f);
    _config.flowUnexpectedPickupFallbackArrivalRadius = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.UnexpectedBossPickupFallbackArrivalRadius", 4.0f),
        2.0f, 10.0f);
    _config.flowUnexpectedPickupFallbackMaxMs = std::clamp<uint32>(
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.UnexpectedBossPickupFallbackMaxMs", 12000),
        3000, 30000);
    _config.flowUnexpectedPickupFallbackReissueMs = std::clamp<uint32>(
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.UnexpectedBossPickupFallbackReissueMs", 750),
        250, 3000);
    _config.traversalEnable =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.Enable", true);
    _config.traversalScanRadius = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.ScanRadius", 70.0f), 20.0f, 150.0f);
    _config.traversalDivertOnIncidentalAggroEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.DivertOnIncidentalAggroEnabled", true);
    _config.traversalRouteAnchorLookaheadDistance = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.RouteAnchorLookaheadDistance", 60.0f),
        0.0f, 300.0f);
    // v0.4.38 pack-aware targeting -- see these fields' own header comments.
    _config.traversalPackAwareEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.PackAwareEnabled", true);
    _config.traversalPackClusterRadius = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.PackClusterRadius", 12.0f), 3.0f, 50.0f);
    // v0.4.40 -- see these fields' own header comments.
    _config.traversalRouteOrderAwareEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.RouteOrderAwareEnabled", true);
    _config.traversalRouteClearDistance = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.RouteClearDistance", 30.0f), 5.0f, 100.0f);
    _config.traversalCombatQuietMs = std::max<uint32>(500,
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.CombatQuietMs", 2500));
    _config.traversalRetryMs = std::max<uint32>(500,
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.RetryMs", 2000));
    _config.traversalRequireRecovery =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.RequireRecovery", true);
    _config.traversalRecoveryMinHealthPct = std::min<uint32>(100,
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.RecoveryMinHealthPct", 80));
    _config.traversalRecoveryMinManaPct = std::min<uint32>(100,
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.RecoveryMinManaPct", 50));
    _config.traversalRecoveryExtraMs =
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.RecoveryExtraMs", 4000);
    _config.traversalStuckCooldownMs =
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.StuckCooldownMs", 30000);
    // v0.3.3: read but currently inert either way -- AdvanceLeaderToMainTank and
    // AdvanceMainTankForward are both hard no-ops in the engine now (see their definitions)
    // after live testing put the leader through the floor. Defaults here changed to match, but
    // note this does NOT protect an active .conf that already sets these to 1/nonzero from an
    // earlier version -- the code-level no-op is what actually makes this safe, not the config.
    _config.traversalAdvanceLeaderToMainTank =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.AdvanceLeaderToMainTank", false);
    _config.traversalLeaderAnchorDistance = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.LeaderAnchorDistance", 25.0f), 5.0f, 80.0f);
    _config.traversalNoTargetAdvanceAfter =
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.NoTargetAdvanceAfter", 0);
    _config.traversalAdvanceStepDistance = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.AdvanceStepDistance", 15.0f), 5.0f, 40.0f);
    _config.traversalRouteAwareness =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.RouteAwareness", true);
    _config.traversalRouteNudgeEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.RouteNudgeEnabled", true);
    _config.traversalRouteNudgeMaxLeaderDistance = std::max(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.RouteNudgeMaxLeaderDistance", 30.0f),
        0.0f);
    _config.traversalPullDragBackDistance = std::max(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.PullDragBackDistance", 12.0f),
        0.0f);
    _config.traversalAutoPullEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.AutoPull.Enabled", true);
    _config.traversalAutoPullDirectMaxDistance = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.AutoPull.DirectMaxDistance", 25.0f), 5.0f, 60.0f);
    _config.traversalAutoPullNearbyHostileRadius = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.AutoPull.NearbyHostileRadius", 18.0f), 5.0f, 40.0f);
    _config.traversalAutoPullSafeDistance = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.AutoPull.SafeDistance", 45.0f), 15.0f, 100.0f);
    // v0.4.29: default changed 10.0f -> 0.0f -- see the field's own comment in the header for why
    // (PullBack is chosen precisely when no risk signal fired, so retreating after it was never
    // actually isolating the tank from a detected danger).
    _config.traversalAutoPullBackRetreatDistance = std::max(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.AutoPull.PullBackRetreatDistance", 0.0f), 0.0f);
    // v0.4.32: default changed 18.0f -> 0.0f, and gated to crowded pulls only -- see the field's
    // own comment in the header.
    _config.traversalAutoPullSafeRetreatDistance = std::max(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.AutoPull.SafeRetreatDistance", 0.0f), 0.0f);
    _config.traversalAutoPullSafeAdvanceStepDistance = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.AutoPull.SafeAdvanceStepDistance", 8.0f), 2.0f, 20.0f);
    _config.traversalAutoPullLargePackSize = std::max(
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.AutoPull.LargePackSize", 3), 2u);
    _config.traversalAutoPullLargePackReadinessGate =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.AutoPull.LargePackReadinessGate", true);
    _config.traversalAutoPullLargePackMinHealthPct = std::min<uint32>(100,
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.AutoPull.LargePackMinHealthPct", 90));
    _config.traversalAutoPullLargePackMinManaPct = std::min<uint32>(100,
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.AutoPull.LargePackMinManaPct", 60));
    _config.traversalAutoPullFrontGuardEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.AutoPull.FrontGuardEnabled", true);
    _config.traversalAutoPullFrontGuardTolerance = std::max(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.AutoPull.FrontGuardTolerance", 5.0f), 0.0f);
    _config.traversalStallForceThroughEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.StallForceThroughEnabled", true);
    _config.traversalProgressStalledThresholdMs = std::max(
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.ProgressStalledThresholdMs", 15000), 3000u);
    _config.traversalAutoPullVolatilityGuardEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.AutoPull.VolatilityGuardEnabled", true);
    _config.traversalAutoPullVolatilityToleranceDistance = std::max(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.AutoPull.VolatilityToleranceDistance", 15.0f), 1.0f);
    _config.traversalAutoPullVolatilityMaxHoldMs = std::max(
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.AutoPull.VolatilityMaxHoldMs", 10000), 1000u);
    _config.traversalAggroRedirectEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.AggroRedirectEnabled", true);
    _config.traversalAggroRedirectIntervalMs = std::max(
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.AggroRedirectIntervalMs", 3000), 500u);
    _config.traversalAggroRedirectMaxDistance = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.AggroRedirectMaxDistance", 40.0f), 10.0f, 100.0f);
    _config.traversalAggroRedirectEmergencyHealthPct = std::min<float>(100.0f,
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.AggroRedirectEmergencyHealthPct", 25.0f));
    _config.traversalAggroRedirectBehindGateEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.AggroRedirectBehindGateEnabled", true);
    _config.traversalAggroRedirectBehindToleranceDistance = std::max(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.AggroRedirectBehindToleranceDistance", 8.0f), 0.0f);
    _config.traversalPullStuckTimeoutMs =
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.PullStuckTimeoutMs", 12000);
    _config.traversalTargetReevaluateEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.TargetReevaluateEnabled", true);
    _config.traversalTargetReevaluateIntervalMs = std::max(
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.TargetReevaluateIntervalMs", 2500), 500u);
    _config.traversalTargetReevaluateDistanceMargin = std::max(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.TargetReevaluateDistanceMargin", 8.0f), 1.0f);
    _config.traversalTargetReevaluateGraceMs =
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.TargetReevaluateGraceMs", 2000);
    _config.traversalSuppressFollowOnNudge =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.SuppressFollowOnNudge", true);
    _config.traversalTrailSpacing = std::max(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.TrailSpacing", 4.0f), 1.0f);
    _config.traversalTrailMaxPoints = std::max(
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.TrailMaxPoints", 400), 10u);
    _config.traversalFollowerGlideEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.FollowerGlideEnabled", true);
    _config.traversalFollowerGlideLagDistance = std::max(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.FollowerGlideLagDistance", 15.0f), 0.0f);
    _config.traversalFollowerGlideArrivalRadius = std::max(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.FollowerGlideArrivalRadius", 6.0f), 1.0f);
    _config.traversalCohesionEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.CohesionEnabled", true);
    _config.traversalCohesionRadius = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.CohesionRadius", 45.0f), 15.0f, 100.0f);
    _config.traversalCohesionRequiredPct = std::clamp<uint32>(
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.CohesionRequiredPct", 85), 50u, 100u);
    _config.traversalCohesionForceRecallEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.CohesionForceRecallEnabled", true);
    _config.traversalCohesionForceRecallMs = std::max(
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.CohesionForceRecallMs", 15000), 3000u);
    _config.traversalCohesionActiveRegroupEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.CohesionActiveRegroupEnabled", true);
    _config.traversalRiskEnabled =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.RiskEnabled", true);
    _config.traversalRiskPullMaxDistance = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.RiskPullMaxDistance", 30.0f), 10.0f, 60.0f);
    _config.traversalRiskAdvanceStepDistance = std::clamp(
        sConfigMgr->GetOption<float>("RaidLeader.AutonomousFlow.Traversal.RiskAdvanceStepDistance", 8.0f), 2.0f, 20.0f);
    _config.traversalMainTankDownGate =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.MainTankDownGate", true);
    _config.traversalMainTankDownStay =
        sConfigMgr->GetOption<bool>("RaidLeader.AutonomousFlow.Traversal.MainTankDownStay", true);
    _config.traversalMainTankDownResumeDelayMs =
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.MainTankDownResumeDelayMs", 5000);
    _config.traversalMainTankDownTimeoutMs =
        sConfigMgr->GetOption<uint32>("RaidLeader.AutonomousFlow.Traversal.MainTankDownTimeoutMs", 300000);
    _config.debug = sConfigMgr->GetOption<bool>("RaidLeader.Debug", false);

    if (_config.simplifiedV05)
    {
        // Compatibility keys remain loadable for rollback, but the v0.5 controller has one owner
        // per phase. These legacy feedback loops are intentionally outside the simplified path.
        // Deterministic casualty reintegration remains independently configurable. In v0.5 it
        // performs no graveyard release or corpse run; after its grace period it can resurrect the
        // grouped casualty at cleared tank-trail ground, and only while the raid is out of combat.
        _config.traversalFollowerGlideEnabled = false;
        _config.traversalCohesionEnabled = false;
        _config.traversalRiskEnabled = false;
        _config.traversalStallForceThroughEnabled = false;
        _config.traversalAggroRedirectEnabled = false;
        _config.traversalAutoPullEnabled = false;
        _config.traversalPullDragBackDistance = 0.0f;
        // A dead raider cannot be organically resurrected while the autonomous raid has already
        // moved on. Keep the corpse and group slot intact; immediate tank replacement owns
        // continuity. Sending Playerbots `release` starts its ambient graveyard/revive lifecycle,
        // which can later detach and teleport the roster member out of the raid.
        _config.flowRecoveryReleaseDeadBots = false;
    }

    LOG_INFO("module.wowprogression.raidleader", "[RaidLeader] config loaded: enabled={}, v05={}, combatYield={}, tick={}ms, automate={}, restore={}, autonomousFlow={}, requireGo={}",
        _config.enable, _config.simplifiedV05, _config.strictCombatYield, _config.updateIntervalMs, _config.automateDocumentedCommands,
        _config.restoreStrategies, _config.autonomousFlowEnable, _config.autonomousFlowRequireGo);

    if (!_config.enable)
    {
        std::vector<ObjectGuid> leaders;
        leaders.reserve(_leaders.size());
        for (auto const& [guid, state] : _leaders)
            leaders.push_back(guid);
        for (ObjectGuid const& guid : leaders)
            if (Player* leader = ObjectAccessor::FindConnectedPlayer(guid))
                Disable(leader, true);
        _leaders.clear();
        return;
    }

    if (!_config.autonomousFlowEnable)
    {
        for (auto& [guid, state] : _leaders)
        {
            state.flowRequested = false;
            if (state.flow.phase == RaidLeaderFlowPhase::Watching)
                continue;
            Player* leader = ObjectAccessor::FindConnectedPlayer(guid);
            RaidLeaderProfile const* profile = ProfileByKey(state.flow.profileKey);
            TransitionFlow(leader, state, RaidLeaderFlowPhase::Watching,
                "autonomous-config-disabled", profile, nullptr);
            state.flow = RaidLeaderFlowRuntime();
        }
    }
}

bool RaidLeaderEngine::Enable(Player* leader, std::string* error)
{
    if (!_config.enable)
    {
        if (error) *error = "RaidLeader.Enable is disabled in config.";
        return false;
    }
    if (!leader || !leader->GetSession())
    {
        if (error) *error = "No valid player session.";
        return false;
    }
    Group* group = leader->GetGroup();
    if (!group)
    {
        if (error) *error = "You must be in a group or raid.";
        return false;
    }
    if (group->GetLeaderGUID() != leader->GetGUID())
    {
        if (error) *error = "Only the group/raid leader can enable Raid Leader.";
        return false;
    }

    RaidLeaderState& state = _leaders[leader->GetGUID()];
    bool wasEnabled = state.enabled;
    state.enabled = true;
    state.lostMs = 0;
    if (!wasEnabled)
        LogEncounterTransition(leader, state, "disabled", "watching", "session-enabled", nullptr);
    return true;
}

bool RaidLeaderEngine::Go(Player* leader, std::string* error)
{
    if (!_config.enable)
    {
        if (error) *error = "RaidLeader.Enable is disabled in config.";
        return false;
    }
    if (!_config.autonomousFlowEnable)
    {
        if (error) *error = "RaidLeader.AutonomousFlow.Enable is disabled in config.";
        return false;
    }
    if (!leader || !leader->GetSession())
    {
        if (error) *error = "No valid player session.";
        return false;
    }

    auto it = _leaders.find(leader->GetGUID());
    if (it == _leaders.end() || !it->second.enabled)
    {
        if (error) *error = "Use .raidleader on before .raidleader go.";
        return false;
    }

    Group* group = leader->GetGroup();
    if (!group || group->GetLeaderGUID() != leader->GetGUID())
    {
        if (error) *error = "Only the group/raid leader can start the autonomous clear.";
        return false;
    }

    RaidLeaderRaidFlowProfile const* raidFlow = FindRaidLeaderRaidFlow(leader->GetMapId());
    if (!raidFlow)
    {
        if (error) *error = "This raid does not have an autonomous flow profile yet.";
        return false;
    }
    if (!group->isRaidGroup() || group->GetMembersCount() != raidFlow->requiredSize)
    {
        if (error)
            *error = "Raid Leader requires exactly " + std::to_string(raidFlow->requiredSize) +
                " players for " + raidFlow->raidName + ".";
        return false;
    }

    uint32 guildProgressionRaidSessionId = 0;
#ifdef RAIDLEADER_HAS_GUILD_PROGRESSION
    if (!sGuildProgressionMgr.StartPreparedRaid(leader, raidFlow->key, leader->GetMapId(),
        leader->GetInstanceId(), guildProgressionRaidSessionId, error))
        return false;
#endif

    RaidLeaderState& state = it->second;
    state.flow = RaidLeaderFlowRuntime();
    state.flow.guildProgressionRaidSessionId = guildProgressionRaidSessionId;
    state.flowRequested = true;
    state.flow.sequenceActive = true;
    state.flow.raidKey = raidFlow->key;
    // v0.4.9: don't blindly reassume encounter 0 -- if this SAME instance already killed some of
    // this raid's encounters in an earlier Go() this session (defeatedEncounterKeys, populated by
    // EnterFlowRecovery), skip forward past them so BeginAutonomousFlow doesn't pause in surprise
    // ("unexpected-encounter", detail=expected=<already-dead boss>) the moment the raid reaches
    // whichever real boss is actually next -- see the field comment on defeatedEncounterKeys.
    uint32 startIndex = 0;
    while (startIndex < static_cast<uint32>(raidFlow->encounters.size()))
    {
        RaidLeaderEncounterStep const& step = raidFlow->encounters[startIndex];
        bool rememberedDone = state.defeatedEncountersInstanceId == leader->GetInstanceId() &&
            state.defeatedEncounterKeys.count(step.profileKey);
        bool instanceDone = IsEncounterDoneInInstance(leader, step);
        if (!rememberedDone && !instanceDone)
            break;

        if (instanceDone)
        {
            if (state.defeatedEncountersInstanceId != leader->GetInstanceId())
            {
                state.defeatedEncountersInstanceId = leader->GetInstanceId();
                state.defeatedEncounterKeys.clear();
            }
            state.defeatedEncounterKeys.insert(step.profileKey);
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderFlow] reconcile-instance-done boss={} profile={} instanceBossId={} index={} instance={}",
                ProfileByKey(step.profileKey) ? ProfileByKey(step.profileKey)->bossName : step.profileKey,
                step.profileKey, step.instanceBossId, startIndex, leader->GetInstanceId());
        }
        ++startIndex;
    }
    state.flow.expectedEncounterIndex = startIndex;
    ResetTraversalState(leader, state);

    // GO can be used to resume an existing lockout. The encounter cursor above already skips
    // defeated bosses, so align the physical route cursor with the approach area immediately
    // preceding that same next boss. Previously this was hard-reset to node 0 even when
    // expectedEncounterIndex correctly pointed at Magmadar (or later), making the Main Tank walk
    // back toward the raid entrance while the displayed sub-goal named the right boss.
    uint32 resumeRouteNode = 0;
    if (startIndex < static_cast<uint32>(raidFlow->encounters.size()))
    {
        std::string const& nextProfileKey = raidFlow->encounters[startIndex].profileKey;
        for (uint32 subGoalIndex = 0; subGoalIndex < static_cast<uint32>(raidFlow->subGoals.size()); ++subGoalIndex)
        {
            RaidLeaderSubGoal const& subGoal = raidFlow->subGoals[subGoalIndex];
            if (subGoal.type != RaidLeaderSubGoalType::Boss || subGoal.encounterProfileKey != nextProfileKey)
                continue;

            resumeRouteNode = subGoal.routeStartNode;
            if (subGoalIndex > 0 && raidFlow->subGoals[subGoalIndex - 1].type == RaidLeaderSubGoalType::Area)
                resumeRouteNode = raidFlow->subGoals[subGoalIndex - 1].routeStartNode;
            break;
        }
    }
    state.routeNodeIndex = resumeRouteNode;
    state.activeSubGoalIndex = 0xFFFFFFFFu;
    state.routeAnnouncedComplete = false;

    LOG_INFO("module.wowprogression.raidleader",
        "[RaidLeaderFlow] command=go leader={} leaderGuid={} map={} instance={} raidKey={} raid={} "
        "expectedIndex={} resumeRouteNode={}",
        leader->GetName(), leader->GetGUID().ToString(), leader->GetMapId(), leader->GetInstanceId(),
        raidFlow->key, raidFlow->raidName, startIndex, resumeRouteNode);

    if (startIndex > 0)
        Tell(leader, "GO: autonomous " + raidFlow->raidName + " sequence armed. Resuming after " +
            std::to_string(startIndex) + " already-defeated encounter(s) this instance.");
    else
        Tell(leader, "GO: autonomous " + raidFlow->raidName +
            " sequence armed. Starting from the first catalog encounter.");

    RaidLeaderProfile const* profile = nullptr;
    if (Creature* boss = FindEncounterCreature(leader, &profile))
    {
        if (profile)
            BeginAutonomousFlow(leader, state, boss, *profile);
    }
    else if (startIndex < static_cast<uint32>(raidFlow->encounters.size()))
    {
        RaidLeaderProfile const* next = ProfileByKey(raidFlow->encounters[startIndex].profileKey);
        if (next)
            Tell(leader, "Traversal armed toward " + next->bossName +
                ". Main Tank will acquire nearby hostile packs automatically.");
    }

    return true;
}

void RaidLeaderEngine::Disable(Player* leader, bool restore)
{
    if (!leader)
        return;

    auto it = _leaders.find(leader->GetGUID());
    if (it == _leaders.end())
        return;

    if (restore && _config.restoreStrategies)
    {
        RaidLeaderProfile const* profile = ProfileByKey(it->second.profileKey);
        if (profile)
            EndEncounter(leader, it->second, profile, false, "session-disabled");
    }
    if (it->second.flow.phase != RaidLeaderFlowPhase::Watching)
    {
        RaidLeaderProfile const* profile = ProfileByKey(it->second.flow.profileKey);
        TransitionFlow(leader, it->second, RaidLeaderFlowPhase::Watching, "session-disabled", profile, nullptr);
    }
    char const* oldState = it->second.profileKey.empty() ? "watching" : "encounter-active";
    RaidLeaderProfile const* profile = ProfileByKey(it->second.profileKey);
    LogEncounterTransition(leader, it->second, oldState, "disabled", "session-disabled", profile);

    // v0.3.4 safety net: never leave a leader stuck damage-immune/untargetable just because
    // .raidleader off (or a disconnect) happened while spectate was still on.
    if (it->second.spectating)
    {
        leader->RemoveUnitFlag(UNIT_FLAG_NON_ATTACKABLE);
        leader->RemoveUnitFlag(UNIT_FLAG_IMMUNE_TO_PC);
        leader->RemoveUnitFlag(UNIT_FLAG_IMMUNE_TO_NPC);
    }
    // v0.3.6 safety net: same idea for a still-attached spectate-proxy viewpoint.
    DetachSpectateProxy(leader, it->second);
    // v0.3.10 safety net: never leave a bot with "follow" permanently suppressed just because
    // .raidleader off (or the leader disconnecting) happened mid-nudge.
    SetMainTankFollowSuppressed(nullptr, it->second, false);
    // Formation can own follower movement while the high-level flow still says Watching. Always
    // run the complete release path before erasing the session.
    ResetTraversalState(leader, it->second, false);

    _leaders.erase(it);
}

bool RaidLeaderEngine::IsEnabled(Player* leader) const
{
    if (!leader)
        return false;
    auto it = _leaders.find(leader->GetGUID());
    return it != _leaders.end() && it->second.enabled;
}

RaidLeaderState const* RaidLeaderEngine::GetState(Player* leader) const
{
    if (!leader)
        return nullptr;
    auto it = _leaders.find(leader->GetGUID());
    return it == _leaders.end() ? nullptr : &it->second;
}

RaidLeaderProfile const* RaidLeaderEngine::GetCurrentProfile(Player* leader) const
{
    RaidLeaderState const* state = GetState(leader);
    if (state && !state->profileKey.empty())
        return ProfileByKey(state->profileKey);

    RaidLeaderProfile const* profile = nullptr;
    FindEncounterCreature(leader, &profile);
    return profile;
}

bool RaidLeaderEngine::SetSpectate(Player* leader, bool enable, std::string* error)
{
    if (!leader)
    {
        if (error)
            *error = "no leader";
        return false;
    }

    auto it = _leaders.find(leader->GetGUID());
    if (it == _leaders.end())
    {
        if (error)
            *error = "Raid Leader is not enabled -- run '.raidleader on' first";
        return false;
    }

    RaidLeaderState& state = it->second;

    // v0.3.6: turning spectate off always detaches any active proxy viewpoint too, regardless of
    // the early-return below -- there should never be a spectateProxyGuid left dangling once
    // spectating itself is off. DetachSpectateProxy no-ops harmlessly if nothing is attached.
    if (!enable)
        DetachSpectateProxy(leader, state);

    if (state.spectating == enable)
        return true;

    state.spectating = enable;

    // v0.3.4 (.raidleader spectate): damage-immune + untargetable while spectating, and nothing
    // else -- explicitly NO movement/teleport component. See the v0.3.3 fall-through-floor
    // incident in CHANGELOG.md for why any future Raid Leader position change needs ground-height
    // validation or MotionMaster, and why this feature deliberately never touches position.
    if (enable)
    {
        leader->SetUnitFlag(UNIT_FLAG_NON_ATTACKABLE);
        leader->SetUnitFlag(UNIT_FLAG_IMMUNE_TO_PC);
        leader->SetUnitFlag(UNIT_FLAG_IMMUNE_TO_NPC);
    }
    else
    {
        leader->RemoveUnitFlag(UNIT_FLAG_NON_ATTACKABLE);
        leader->RemoveUnitFlag(UNIT_FLAG_IMMUNE_TO_PC);
        leader->RemoveUnitFlag(UNIT_FLAG_IMMUNE_TO_NPC);

        // v0.4.44 (live-test finding: "regroup dosent seem to do much even though group is split",
        // right after a live '.raidleader spectate' on/off cycle -- confirmed root cause from a
        // fresh [RaidLeaderRegroup] log line showing moved=0 skippedStay=38 on every single tick).
        // ResetTraversalState's own holdInPlace branch (this file, ~line 3156) applies the raid-wide
        // "+stay" hold whenever a pause/wipe/stop transition lands while state.spectating is true --
        // and per that function's own header comment, that IS the only real caller of
        // SetRaidStayForMainTankDown(..., true) left in this file (confirmed by grep -- the older
        // wait-for-a-genuinely-downed-Main-Tank mechanism this helper was originally named for is
        // itself commented as superseded, ~line 3247). So state.traversalMainTankDownStayApplied
        // being true, right now, can only ever mean "held because of spectate." But this function
        // (SetSpectate) never released that hold on its own -- it only ever got lifted by
        // ResetTraversalState's OWN holdInPlace=false branch, which only runs on the NEXT unrelated
        // pause/resume transition, not on '.raidleader spectate off' itself. Until that next
        // transition happened to fire, the whole raid stayed glued in place -- both the manual
        // '.raidleader regroup' and the automatic cohesion-hold regroup calling RegroupStragglers
        // saw every non-tank member blocked by ai->HasStrategy("stay", ...) and could report nothing
        // but moved=0, which is exactly what "regroup doesn't do much" looks like from here. Fix:
        // release the same hold, the same way, right when spectate turns off -- unconditional on
        // state.traversalMainTankDownStayApplied being true, matching the exact no-extra-condition
        // release ResetTraversalState's own holdInPlace=false branch already uses.
        if (state.traversalMainTankDownStayApplied)
            SetRaidStayForMainTankDown(leader, state, false);
    }

    LOG_INFO("module.wowprogression.raidleader", "[RaidLeaderSpectate] leader={} spectating={}",
        leader->GetName(), enable ? "on" : "off");

    return true;
}

bool RaidLeaderEngine::IsSpectating(Player* leader) const
{
    RaidLeaderState const* state = GetState(leader);
    return state && state->spectating;
}

void RaidLeaderEngine::DetachSpectateProxy(Player* leader, RaidLeaderState& state) const
{
    if (state.spectateProxyGuid.IsEmpty())
        return;

    ObjectGuid proxyGuid = state.spectateProxyGuid;
    state.spectateProxyGuid = ObjectGuid::Empty;

    if (!leader)
        return;

    // Only clear the viewpoint if it's still actually pointed at this proxy -- something else
    // (e.g. the player manually far-sighting something) could theoretically have changed it.
    WorldObject* current = leader->GetViewpoint();
    if (current && current->GetGUID() == proxyGuid)
        leader->SetViewpoint(current, false);
}

bool RaidLeaderEngine::SetSpectateProxy(Player* leader, std::string const& charName, std::string* message)
{
    if (!leader)
    {
        if (message)
            *message = "no leader";
        return false;
    }

    auto it = _leaders.find(leader->GetGUID());
    if (it == _leaders.end())
    {
        if (message)
            *message = "Raid Leader is not enabled -- run '.raidleader on' first";
        return false;
    }

    if (charName.empty())
    {
        if (message)
            *message = "Usage: .raidleader spectatebot <character name>";
        return false;
    }

    ObjectGuid targetGuid = sCharacterCache->GetCharacterGuidByName(charName);
    if (targetGuid.IsEmpty())
    {
        if (message)
            *message = "No character named '" + charName + "' found.";
        return false;
    }

    if (targetGuid == leader->GetGUID())
    {
        if (message)
            *message = "That's your own currently-connected character -- spectatebot is for "
                        "watching through someone/something else.";
        return false;
    }

    Player* bot = ObjectAccessor::FindConnectedPlayer(targetGuid);

    // v0.3.8: also allow spectating any character ALREADY in the leader's own raid/party group,
    // regardless of account. Being in the leader's group is its own trust boundary -- the leader
    // can already see, whisper-command, and stand next to that character, so redirecting the
    // camera onto them adds nothing they couldn't already do by walking over and looking. Uses the
    // same GroupReference walk as FindMainTankBot/IsManagedRaidInCombat elsewhere in this file,
    // not a Group::IsMember() call this module hasn't used before.
    bool inLeaderGroup = false;
    if (bot)
    {
        if (Group* group = leader->GetGroup())
        {
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->GetSource();
                if (member && member->GetGUID() == targetGuid)
                {
                    inLeaderGroup = true;
                    break;
                }
            }
        }
    }

    // v0.3.6: same-account ownership check. The "bring it online" branch below gets this for free
    // from HandlePlayerbotMgrCommand's own add-bot validation, but a character that's ALREADY
    // online skips that path entirely -- without this check (or the group-membership carve-out
    // just above), spectatebot could attach to any online character at all, not just the caller's
    // own alt or a fellow raid member as intended.
    uint32 targetAccountId = sCharacterCache->GetCharacterAccountIdByGuid(targetGuid);
    bool sameAccount = targetAccountId && targetAccountId == leader->GetSession()->GetAccountId();

    if (!sameAccount && !inLeaderGroup)
    {
        if (message)
            *message = "'" + charName + "' is not one of your own characters and not currently "
                        "in your raid group.";
        return false;
    }

    if (!bot || !bot->IsInWorld())
    {
        // Not online yet -- only a same-account offline alt can be brought in this way (a fellow
        // raid member is, by definition, already online, so inLeaderGroup alone never reaches
        // here). Uses the exact same real command path GuildProgressionMgr::BringMemberOnline
        // already reuses, so ownership/security/account checks are the framework's own, not
        // reinvented here. Login is asynchronous, so this attempt doesn't attach a viewpoint yet --
        // the caller is told to re-run the command.
        if (!sameAccount)
        {
            if (message)
                *message = "'" + charName + "' is not online.";
            return false;
        }

        ChatHandler handler(leader->GetSession());
        std::string args = "add " + charName;
        bool accepted = PlayerbotMgr::HandlePlayerbotMgrCommand(&handler, args.c_str());
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderSpectateProxy] leader={} target={} state=login-requested accepted={}",
            leader->GetName(), charName, accepted);
        if (message)
            *message = accepted
                ? ("Bringing '" + charName + "' online -- run this command again in a few seconds "
                   "once it's in the world.")
                : ("Could not start login for '" + charName +
                   "' (not yours, already online elsewhere, or another add-bot restriction).");
        return false;
    }

    if (bot->GetMapId() != leader->GetMapId() || bot->GetInstanceId() != leader->GetInstanceId())
    {
        if (message)
            *message = "'" + charName + "' is online but not on your current map/instance.";
        return false;
    }

    RaidLeaderState& state = it->second;

    // Detach any previous proxy before attaching a new one -- SetViewpoint(target, true) can only
    // usefully hold one target at a time from this module's perspective.
    DetachSpectateProxy(leader, state);

    leader->SetViewpoint(bot, true);
    state.spectateProxyGuid = bot->GetGUID();

    std::string spectateErr;
    SetSpectate(leader, true, &spectateErr);

    LOG_INFO("module.wowprogression.raidleader", "[RaidLeaderSpectateProxy] leader={} target={} state=attached",
        leader->GetName(), charName);

    if (message)
        *message = "Watching through '" + charName +
            "'. Your own character is immune and staying put; '.raidleader spectate off' returns your view.";
    return true;
}

void RaidLeaderEngine::OnPlayerLogout(Player* player)
{
    if (!player)
        return;

    ObjectGuid guid = player->GetGUID();

    // v0.3.6 crash-prevention path: if this logging-out player is currently someone's
    // spectate-proxy target, detach that leader's viewpoint right now, before the Player object
    // is destroyed. Player::SetViewpoint's own comment warns the seer must be reset "immediately
    // ... otherwise may crash" -- this hook fires from PlayerScript::OnPlayerLogout, which runs
    // just before WorldSession::LogoutPlayer deletes the player, so it's the correct place.
    for (auto& [leaderGuid, state] : _leaders)
    {
        if (state.spectateProxyGuid != guid)
            continue;

        state.spectateProxyGuid = ObjectGuid::Empty;

        if (Player* leader = ObjectAccessor::FindConnectedPlayer(leaderGuid))
        {
            WorldObject* current = leader->GetViewpoint();
            if (current && current->GetGUID() == guid)
                leader->SetViewpoint(current, false);
            Tell(leader, "Your spectate proxy logged out. Your view has been returned.");
        }

        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderSpectateProxy] proxy={} logged out, cleared for leaderGuid={}",
            player->GetName(), leaderGuid.ToString());
    }

    // Also tidy up if the leader themself is the one logging out with a proxy still attached --
    // no dangling-pointer risk to anyone else, but no reason to leave stale state either.
    auto it = _leaders.find(guid);
    if (it != _leaders.end())
        it->second.spectateProxyGuid = ObjectGuid::Empty;
}

// v0.4.29 (user-reported: "if a bot dies while spectating you cannot move character until relog"):
// same shape as OnPlayerLogout above, fired from PlayerScript::OnPlayerJustDied instead of
// OnPlayerLogout -- confirmed a real, existing hook against this server's own PlayerScript.h
// before writing this, not a new mechanism. Unlike the logout case, the proxy's Player object is
// NOT destroyed here (death, not disconnect), so this isn't the same crash-prevention necessity --
// it's a control/camera handoff: detach the viewpoint immediately rather than leaving the leader's
// own camera/control tied to a unit that just changed to a dead/ghost state. The leader can
// '.raidleader spectatebot <name>' again once the proxy revives if they want to keep watching.
void RaidLeaderEngine::OnPlayerDied(Player* player)
{
    if (!player)
        return;

    ObjectGuid guid = player->GetGUID();

    for (auto& [leaderGuid, state] : _leaders)
    {
        if (state.spectateProxyGuid != guid)
            continue;

        state.spectateProxyGuid = ObjectGuid::Empty;

        if (Player* leader = ObjectAccessor::FindConnectedPlayer(leaderGuid))
        {
            WorldObject* current = leader->GetViewpoint();
            if (current && current->GetGUID() == guid)
                leader->SetViewpoint(current, false);
            Tell(leader, "Your spectate proxy died. Your view has been returned -- "
                "'.raidleader spectatebot <name>' again once they're back up if you want to keep watching.");
        }

        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderSpectateProxy] proxy={} state=died, cleared for leaderGuid={}",
            player->GetName(), leaderGuid.ToString());
    }
}

// v0.4.37 (user request: "bots all spread too, we need a regroup option i suppose", live-tested
// screenshot showing a genuinely scattered raid). Manual counterpart to the automatic cohesion-hold
// regroup -- see RegroupStragglers' own comment for what it actually does. This just validates
// preconditions (module on, live Main Tank) and forwards to it, the same shape as every other
// command handler in this class (Go/SetSpectate/etc.).
bool RaidLeaderEngine::RegroupNow(Player* leader, uint32* movedOut, std::string* error)
{
    if (movedOut)
        *movedOut = 0;

    if (!leader)
    {
        if (error) *error = "No leader.";
        return false;
    }

    auto it = _leaders.find(leader->GetGUID());
    if (it == _leaders.end() || !it->second.enabled)
    {
        if (error) *error = "Use .raidleader on before .raidleader regroup.";
        return false;
    }

    Group* group = leader->GetGroup();
    if (!group)
    {
        if (error) *error = "No group.";
        return false;
    }

    Player* mainTank = FindMainTankBot(leader);
    if (!mainTank || !mainTank->IsAlive())
    {
        if (error) *error = "No live Main Tank to regroup on right now.";
        return false;
    }

    RaidLeaderState& state = it->second;
    uint32 moved = RegroupStragglers(leader, mainTank, state);
    state.traversalRegroupMovedTotal += moved;
    if (movedOut)
        *movedOut = moved;

    LOG_INFO("module.wowprogression.raidleader",
        "[RaidLeaderRegroup] state=manual tank={} moved={} map={} instance={}",
        mainTank->GetName(), moved, leader->GetMapId(), leader->GetInstanceId());

    return true;
}

RaidLeaderProfile const* RaidLeaderEngine::ProfileByKey(std::string const& key) const
{
    for (RaidLeaderProfile const& profile : GetRaidLeaderProfiles())
        if (profile.key == key)
            return &profile;
    return nullptr;
}

Creature* RaidLeaderEngine::FindEncounterCreature(Player* leader, RaidLeaderProfile const** profileOut) const
{
    if (profileOut)
        *profileOut = nullptr;
    if (!leader)
        return nullptr;

    auto test = [&](Unit* unit) -> Creature*
    {
        if (!unit)
            return nullptr;
        Creature* creature = unit->ToCreature();
        if (!creature || !creature->IsAlive())
            return nullptr;
        RaidLeaderProfile const* profile = FindRaidLeaderProfile(creature->GetName());
        if (!profile)
            return nullptr;
        // Scripted defeats such as Majordomo leave a living, friendly creature behind. Once the
        // instance script marks that encounter DONE it must never be reacquired as the next boss.
        if (RaidLeaderEncounterStep const* step = FindRaidLeaderEncounterStep(profile->key))
            if (IsEncounterDoneInInstance(leader, *step))
                return nullptr;
        if (profileOut)
            *profileOut = profile;
        return creature;
    };

    if (Creature* selected = test(leader->GetSelectedUnit()))
        return selected;
    if (Creature* victim = test(leader->GetVictim()))
        return victim;

    Group* group = leader->GetGroup();
    if (!group)
        return nullptr;

    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member->GetMapId() != leader->GetMapId())
            continue;
        if (Creature* victim = test(member->GetVictim()))
            return victim;
        if (Creature* selected = test(member->GetSelectedUnit()))
            return selected;
    }
    return nullptr;
}

void RaidLeaderEngine::TickCasualtyReintegration(Player* leader, RaidLeaderState& state, uint32 elapsed)
{
    if (!_config.casualtyReintegrationEnabled || !leader || !state.flowRequested || !state.flow.sequenceActive)
        return;

    Group* group = leader->GetGroup();
    if (!group)
        return;

    std::set<ObjectGuid> seenDead;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == leader || !PlayerbotsMgr::instance().GetPlayerbotAI(member))
            continue;

        ObjectGuid guid = member->GetGUID();
        if (member->IsAlive())
        {
            auto old = state.casualtyDeadElapsedMs.find(guid);
            if (old != state.casualtyDeadElapsedMs.end())
            {
                LOG_INFO("module.wowprogression.raidleader",
                    "[RaidLeaderCasualty] state=natural-return bot={} elapsedMs={} action=reintegrate",
                    member->GetName(), old->second);
                state.casualtyDeadElapsedMs.erase(old);
                state.recoveryReleasedDeadGuids.erase(guid);
            }
            continue;
        }

        seenDead.insert(guid);
        uint32& deadMs = state.casualtyDeadElapsedMs[guid];
        deadMs += elapsed;

        // Ask Playerbots to release once immediately. Live/source investigation in v0.4.24 showed
        // that grouped bots do not have a dependable self-reclaim path, so this is a grace attempt,
        // not something allowed to block autonomous progression forever.
        if (_config.flowRecoveryReleaseDeadBots && state.recoveryReleasedDeadGuids.insert(guid).second)
        {
            SendBotCommand(leader, member, "release", "casualty reintegration: initial release before bounded rescue");
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderCasualty] state=released bot={} timeoutMs={} map={} instance={}",
                member->GetName(), _config.casualtyReintegrationTimeoutMs, leader->GetMapId(), leader->GetInstanceId());
        }

        if (deadMs < _config.casualtyReintegrationTimeoutMs || IsManagedRaidInCombat(leader))
            continue;

        Player* mainTank = FindMainTankBot(leader);
        if (!mainTank)
            continue;

        float x = mainTank->GetPositionX();
        float y = mainTank->GetPositionY();
        float z = mainTank->GetPositionZ();
        float o = mainTank->GetOrientation();
        char const* anchor = "main-tank";
        if (_config.casualtyReintegrationTrailLagDistance > 0.0f && !state.traversalTrail.empty())
        {
            float tx = 0.0f, ty = 0.0f, tz = 0.0f;
            if (GetTrailPointAtLag(state, mainTank, _config.casualtyReintegrationTrailLagDistance, tx, ty, tz))
            {
                x = tx; y = ty; z = tz;
                anchor = "safe-trail";
            }
        }

        // Forced rescue is intentionally an autonomous-Raid-Leader exception: resurrect first,
        // convert the corpse, then return the living bot to a cleared point behind the MT. It is
        // never performed in combat, so death cannot become a free mid-fight battle resurrection.
        member->ResurrectPlayer(1.0f, false);
        member->SpawnCorpseBones();
        bool teleported = member->TeleportTo(leader->GetMapId(), x, y, z, o);
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderCasualty] state=rescue-revive bot={} deadMs={} anchor={} teleport={} target=({:.1f},{:.1f},{:.1f}) map={} instance={}",
            member->GetName(), deadMs, anchor, teleported ? "accepted" : "failed", x, y, z,
            leader->GetMapId(), leader->GetInstanceId());

        if (teleported)
            state.casualtyDeadElapsedMs.erase(guid);
        else
            deadMs = _config.casualtyReintegrationTimeoutMs; // retry next safe tick, no extra delay
    }

    // Drop stale timers for bots no longer represented as dead managed group members.
    for (auto it = state.casualtyDeadElapsedMs.begin(); it != state.casualtyDeadElapsedMs.end(); )
    {
        if (!seenDead.count(it->first))
            it = state.casualtyDeadElapsedMs.erase(it);
        else
            ++it;
    }
}

void RaidLeaderEngine::Update(uint32 diff)
{
    if (!_config.enable)
        return;

    _updateAccumulator += diff;
    if (_updateAccumulator < _config.updateIntervalMs)
        return;
    uint32 elapsed = _updateAccumulator;
    _updateAccumulator = 0;

    std::vector<ObjectGuid> keys;
    keys.reserve(_leaders.size());
    for (auto const& [guid, state] : _leaders)
        if (state.enabled)
            keys.push_back(guid);

    for (ObjectGuid const& guid : keys)
    {
        auto it = _leaders.find(guid);
        if (it == _leaders.end())
            continue;

        Player* leader = ObjectAccessor::FindConnectedPlayer(guid);
        if (!leader || !leader->IsInWorld())
        {
            RaidLeaderProfile const* profile = ProfileByKey(it->second.profileKey);
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeader] transition old={} new=disabled reason=leader-disconnected leaderGuid={} "
                "raid={} encounter={} profile={} bossGuid={} flowPhase={} flowRaid={} flowProfile={}",
                it->second.profileKey.empty() ? "watching" : "encounter-active", guid.ToString(),
                profile ? profile->raidName : "none", profile ? profile->bossName : "none",
                profile ? profile->key : "none", it->second.bossGuid.ToString(),
                FlowPhaseName(it->second.flow.phase), it->second.flow.raidKey, it->second.flow.profileKey);
            _leaders.erase(it);
            continue;
        }

        Group* group = leader->GetGroup();
        if (!group || group->GetLeaderGUID() != leader->GetGUID())
        {
            Tell(leader, "Raid Leader disabled: you are no longer the group/raid leader.");
            Disable(leader, true);
            continue;
        }

        RaidLeaderState& state = it->second;
        // Post-clear looting time is a separate terminal activity. While it is active, no encounter,
        // route, recovery, formation, or combat decision is allowed to restart beneath it.
        if (TickRaidCompletionDismiss(leader, state, elapsed))
            continue;
        // v0.4.26: casualty recovery runs alongside every autonomous phase. It never blocks the
        // living raid and only performs the forced rescue while the managed raid is out of combat.
        TickCasualtyReintegration(leader, state, elapsed);
        if (state.profileKey.empty() && state.flow.phase == RaidLeaderFlowPhase::Recovery)
        {
            TickFlowRecovery(leader, state, elapsed);
            continue;
        }
        RaidLeaderProfile const* detectedProfile = nullptr;
        Creature* detectedBoss = FindEncounterCreature(leader, &detectedProfile);

        if (detectedBoss && detectedProfile)
        {
            state.lostMs = 0;

            // v0.4.21 BOSS-AREA SANITATION: seeing a boss is not permission to pull it. In dense
            // rooms (MC's Garr/Geddon/Shazzrah neighbourhood is the motivating torture test), clear
            // ordinary hostiles around the boss before BeginEncounter freezes strategic traversal.
            // If the boss is already in combat, skip this gate immediately and let Playerbots own
            // the fight. If trash exists, temporarily exclude the boss from traversal selection and
            // run the normal crawler for this tick; next update re-scans until the space is clean.
            if (state.profileKey.empty() && !detectedBoss->IsInCombat() && state.flowRequested &&
                state.flow.sequenceActive && !state.flow.raidComplete)
            {
                if (Player* prepTank = FindMainTankBot(leader))
                {
                    constexpr float BossPrepRadius = 55.0f;
                    if (Creature* trash = FindTrashNearBoss(leader, prepTank, detectedBoss, BossPrepRadius))
                    {
                        state.traversalStuckCooldowns[detectedBoss->GetGUID()] = std::max<uint32>(
                            state.traversalStuckCooldowns[detectedBoss->GetGUID()], 2000u);
                        LOG_INFO("module.wowprogression.raidleader",
                            "[RaidLeaderBossPrep] state=trash-near-boss boss={} nearbyTrash={} trashEntry={} radius={} action=clear-first",
                            detectedBoss->GetName(), trash->GetName(), trash->GetEntry(), BossPrepRadius);
                        TickAutonomousTraversal(leader, state, elapsed);
                        continue;
                    }
                    LOG_INFO("module.wowprogression.raidleader",
                        "[RaidLeaderBossPrep] state=area-clear boss={} radius={} action=begin-encounter",
                        detectedBoss->GetName(), BossPrepRadius);
                }
            }
            if (state.profileKey != detectedProfile->key || state.bossGuid != detectedBoss->GetGUID())
            {
                if (!state.profileKey.empty())
                {
                    RaidLeaderProfile const* oldProfile = ProfileByKey(state.profileKey);
                    if (oldProfile)
                        EndEncounter(leader, state, oldProfile, false, "encounter-changed");
                }
                BeginEncounter(leader, state, detectedBoss, *detectedProfile);
            }
            else if (_config.autonomousFlowEnable && state.flow.profileKey != detectedProfile->key)
                BeginAutonomousFlow(leader, state, detectedBoss, *detectedProfile);
            TickEncounter(leader, state, detectedBoss, *detectedProfile);
            if (TickAutonomousFlow(leader, state, detectedBoss, *detectedProfile, elapsed))
                continue;
            continue;
        }

        if (state.profileKey.empty())
        {
            TickFlowRecovery(leader, state, elapsed);
            if (state.flow.phase != RaidLeaderFlowPhase::Recovery &&
                state.flow.phase != RaidLeaderFlowPhase::Paused &&
                state.flowRequested && state.flow.sequenceActive && !state.flow.raidComplete)
                TickAutonomousTraversal(leader, state, elapsed);
            continue;
        }

        Creature* knownBoss = nullptr;
        if (!state.bossGuid.IsEmpty())
            knownBoss = ObjectAccessor::GetCreature(*leader, state.bossGuid);

        RaidLeaderProfile const* currentProfile = ProfileByKey(state.profileKey);
        if (knownBoss && knownBoss->IsAlive())
        {
            state.lostMs = 0;
            if (currentProfile)
            {
                if (_config.autonomousFlowEnable && state.flow.profileKey != currentProfile->key)
                    BeginAutonomousFlow(leader, state, knownBoss, *currentProfile);
                TickEncounter(leader, state, knownBoss, *currentProfile);
                if (TickAutonomousFlow(leader, state, knownBoss, *currentProfile, elapsed))
                    continue;
            }
            continue;
        }

        // Death is a definitive end; a phase disappearance gets a grace period.
        if (knownBoss && !knownBoss->IsAlive())
        {
            EnterFlowRecovery(leader, state, currentProfile, knownBoss, true, "boss-defeated");
            EndEncounter(leader, state, currentProfile, true, "boss-defeated");
            continue;
        }

        state.lostMs += elapsed;
        if (state.lostMs >= _config.encounterLostGraceMs)
        {
            EnterFlowRecovery(leader, state, currentProfile, nullptr, false, "boss-lost-timeout");
            EndEncounter(leader, state, currentProfile, true, "boss-lost-timeout");
        }
    }
}

void RaidLeaderEngine::BeginEncounter(Player* leader, RaidLeaderState& state, Creature* boss, RaidLeaderProfile const& profile)
{
    state.profileKey = profile.key;
    state.bossGuid = boss ? boss->GetGUID() : ObjectGuid::Empty;
    state.lostMs = 0;
    state.curatorBoostActive = false;
    state.nefarianTankAssistDisabled = false;
    state.combatStrategyBefore.clear();

    LogEncounterTransition(leader, state, "watching", "encounter-active", "encounter-detected", &profile, boss);
    BeginAutonomousFlow(leader, state, boss, profile);

    if (_config.announceEncounter)
        Tell(leader, "Encounter: " + profile.bossName + " | " + profile.raidName + " | overlay: " + RaidLeaderCoverageName(profile.coverage));
    if (_config.advisoryMessages && !profile.advisory.empty())
        Tell(leader, "Guide: " + profile.advisory);

    if (_config.automateDocumentedCommands &&
        (!_config.strictCombatYield || (!boss->IsInCombat() && !IsManagedRaidInCombat(leader))))
    {
        // Lurker action is optional because it only matters when bot fishing is enabled.
        if (profile.key != "ssc-lurker" || _config.lurkerAutoEquipUpgrade)
            ExecuteActions(leader, profile.onEngage, "engage", &state);
    }
}

void RaidLeaderEngine::TickEncounter(Player* leader, RaidLeaderState& state, Creature* boss, RaidLeaderProfile const& profile)
{
    if (!leader || !boss || !_config.automateDocumentedCommands || _config.strictCombatYield)
        return;

    switch (profile.dynamicRule)
    {
        case RaidLeaderDynamicRule::CuratorEvocation:
        {
            if (_config.curatorEvocationManaPct == 0)
                break;
            float manaPct = boss->GetPowerPct(POWER_MANA);
            if (!state.curatorBoostActive && manaPct <= static_cast<float>(_config.curatorEvocationManaPct))
            {
                ExecuteActions(leader, { { RaidLeaderSelector::AllBots, "co +boost", "Curator mana reached configured Evocation threshold." } }, "evocation", &state);
                state.curatorBoostActive = true;
                Tell(leader, "Curator Evocation heuristic: boost enabled.");
            }
            else if (state.curatorBoostActive && manaPct > 20.0f)
            {
                ExecuteActions(leader, { { RaidLeaderSelector::AllBots, "co -boost", "Curator mana recovered after Evocation." } }, "post-evocation", &state);
                state.curatorBoostActive = false;
            }
            break;
        }
        case RaidLeaderDynamicRule::NefarianPhase3:
        {
            if (_config.nefarianPhase3HealthPct == 0 || state.nefarianTankAssistDisabled)
                break;
            if (boss->GetHealthPct() <= static_cast<float>(_config.nefarianPhase3HealthPct))
            {
                ExecuteActions(leader, { { RaidLeaderSelector::MainTank, "co -tank assist", "Optional HP heuristic for the guide's Nefarian Phase-3 tank-assist instruction." } }, "phase3-heuristic", &state);
                state.nefarianTankAssistDisabled = true;
                Tell(leader, "Nefarian Phase-3 heuristic: main-tank assist disabled.");
            }
            break;
        }
        default:
            break;
    }
}

void RaidLeaderEngine::EndEncounter(Player* leader, RaidLeaderState& state, RaidLeaderProfile const* profile,
    bool defeatedOrGone, char const* reason)
{
    Creature* boss = nullptr;
    if (leader && !state.bossGuid.IsEmpty())
        boss = ObjectAccessor::GetCreature(*leader, state.bossGuid);
    LogEncounterTransition(leader, state, "encounter-active", "watching", reason, profile, boss);

    if (leader && _config.restoreStrategies && _config.automateDocumentedCommands)
        RestoreCombatStrategies(leader, state);

    if (leader && profile && _config.automateDocumentedCommands)
        ExecuteActions(leader, profile->onEnd, "cleanup", nullptr);

    if (leader && profile && _config.announceEncounter && defeatedOrGone)
        Tell(leader, "Encounter ended: " + profile->bossName + ". Raid Leader returned to watch mode.");

    state.profileKey.clear();
    state.bossGuid = ObjectGuid::Empty;
    state.lostMs = 0;
    state.curatorBoostActive = false;
    state.nefarianTankAssistDisabled = false;
    state.combatStrategyBefore.clear();
}

void RaidLeaderEngine::BeginAutonomousFlow(Player* leader, RaidLeaderState& state, Creature* boss,
    RaidLeaderProfile const& profile)
{
    if (!_config.autonomousFlowEnable || !leader || !boss)
        return;
    if (_config.autonomousFlowRequireGo && !state.flowRequested)
        return;

    RaidLeaderRaidFlowProfile const* raidFlow = FindRaidLeaderRaidFlow(leader->GetMapId());
    RaidLeaderEncounterStep const* encounter = FindRaidLeaderEncounterStep(profile.key);
    if (!raidFlow || !encounter || encounter->creatureEntry != boss->GetEntry())
    {
        if (state.flow.phase != RaidLeaderFlowPhase::Watching)
            TransitionFlow(leader, state, RaidLeaderFlowPhase::Watching, "unsupported-encounter",
                &profile, boss);
        state.flow = RaidLeaderFlowRuntime();
        return;
    }

    uint32 encounterIndex = 0;
    uint32 encounterCount = static_cast<uint32>(raidFlow->encounters.size());
    while (encounterIndex < encounterCount &&
        raidFlow->encounters[encounterIndex].profileKey != profile.key)
        ++encounterIndex;
    if (encounterIndex >= encounterCount)
        return;

    for (uint32 index = 0; index < static_cast<uint32>(raidFlow->subGoals.size()); ++index)
    {
        RaidLeaderSubGoal const& subGoal = raidFlow->subGoals[index];
        if (subGoal.type == RaidLeaderSubGoalType::Boss && subGoal.encounterProfileKey == profile.key)
        {
            if (state.activeSubGoalIndex != index)
                Tell(leader, "Sub-goal " + std::to_string(index + 1) + "/" +
                    std::to_string(raidFlow->subGoals.size()) + ": " + subGoal.label + ".");
            state.activeSubGoalIndex = index;
            break;
        }
    }

    if (state.flow.sequenceActive && state.flow.raidKey == raidFlow->key)
    {
        if (state.flow.raidComplete)
        {
            TransitionFlow(leader, state, RaidLeaderFlowPhase::Paused, "raid-flow-complete", &profile, boss,
                nullptr, "toggle Raid Leader off/on to start a new sequence");
            return;
        }
        if (encounterIndex != state.flow.expectedEncounterIndex)
        {
            // v0.4.9: defense-in-depth for the same "this run doesn't know an earlier Go() already
            // killed some of these bosses" gap Go() itself now closes (see defeatedEncounterKeys) --
            // covers a mismatch surfacing without a fresh Go() in between. Only ever skips FORWARD,
            // and only when every encounter being skipped is a confirmed kill this instance; anything
            // else (behind expected, or a gap with a not-actually-dead encounter in it) still pauses.
            bool skipAllDefeated = encounterIndex > state.flow.expectedEncounterIndex;
            if (skipAllDefeated)
            {
                for (uint32 i = state.flow.expectedEncounterIndex; i < encounterIndex; ++i)
                {
                    RaidLeaderEncounterStep const& skipped = raidFlow->encounters[i];
                    bool rememberedDone = state.defeatedEncountersInstanceId == leader->GetInstanceId() &&
                        state.defeatedEncounterKeys.count(skipped.profileKey);
                    bool instanceDone = IsEncounterDoneInInstance(leader, skipped);
                    if (!rememberedDone && !instanceDone)
                    {
                        skipAllDefeated = false;
                        break;
                    }

                    if (instanceDone)
                    {
                        if (state.defeatedEncountersInstanceId != leader->GetInstanceId())
                        {
                            state.defeatedEncountersInstanceId = leader->GetInstanceId();
                            state.defeatedEncounterKeys.clear();
                        }
                        state.defeatedEncounterKeys.insert(skipped.profileKey);
                        LOG_INFO("module.wowprogression.raidleader",
                            "[RaidLeaderFlow] reconcile-instance-done boss={} profile={} instanceBossId={} index={} instance={}",
                            ProfileByKey(skipped.profileKey) ? ProfileByKey(skipped.profileKey)->bossName : skipped.profileKey,
                            skipped.profileKey, skipped.instanceBossId, i, leader->GetInstanceId());
                    }
                }
            }

            if (skipAllDefeated)
            {
                LOG_INFO("module.wowprogression.raidleader",
                    "[RaidLeaderFlow] fast-forward expectedEncounterIndex {} -> {} (already-defeated "
                    "this instance) leader={} raidKey={}",
                    state.flow.expectedEncounterIndex, encounterIndex, leader->GetName(), raidFlow->key);
                state.flow.expectedEncounterIndex = encounterIndex;
            }
            else
            {
                RaidLeaderProfile const* expected =
                    ProfileByKey(raidFlow->encounters[state.flow.expectedEncounterIndex].profileKey);
                std::string detail = "expected=" + (expected ? expected->bossName : std::string("unknown"));
                TransitionFlow(leader, state, RaidLeaderFlowPhase::Paused, "unexpected-encounter", &profile, boss,
                    nullptr, detail);
                Tell(leader, "Flow paused: expected " +
                    (expected ? expected->bossName : std::string("the catalog encounter")) + ".");
                return;
            }
        }
    }
    else
    {
        state.flow.sequenceActive = true;
        state.flow.raidComplete = false;
        state.flow.expectedEncounterIndex = encounterIndex;
    }

    state.flow.raidKey = raidFlow->key;
    state.flow.profileKey = profile.key;
    state.flow.encounterIndex = encounterIndex;
    state.flow.bossGuid = boss->GetGUID();
    state.flow.pullerGuid = ObjectGuid::Empty;
    state.flow.readyStableMs = 0;
    state.flow.combatQuietMs = 0;
    state.flow.recoveryStableMs = 0;
    state.flow.defeated = false;
    state.flow.bossApproachSampleGuid = ObjectGuid::Empty;
    state.flow.bossApproachLastDistance = 0.0f;
    state.flow.bossApproachSampleValid = false;
    state.flow.bossApproachRetreatCooldownMs = 0;
    state.flow.scriptedControllerGuid = ObjectGuid::Empty;
    state.flow.scriptedEggGuid = ObjectGuid::Empty;
    state.flow.scriptedEggLastDistance = 0.0f;
    state.flow.scriptedEggNoProgressCount = 0;
    state.flow.scriptedActionCooldownMs = 0;
    state.flow.scriptedStartIssued = false;
    state.flow.scriptedInteractionAttemptCount = 0;
    state.flow.scriptedObjectiveDetected = false;
    state.flow.scriptedControlConfirmed = false;
    state.flow.scriptedEncounterStartedLogged = false;
    state.flow.scriptedEscortTargetGuid = ObjectGuid::Empty;
    state.flow.scriptedEscortAttackIssued = false;
    state.flow.scriptedEscortStagingIssued = false;
    state.flow.scriptedEscortStagingReached = false;
    state.flow.wipeRecoveryElapsedMs = 0;
    state.flow.wipeRecoveryActive = false;
    state.flow.wipePlayerRecoveryAttempted = false;
    state.flow.wipePlayerRecoveryUnavailable = false;
    state.flow.unexpectedPickupFallbackActive = false;
    state.flow.unexpectedPickupFallbackAttackIssued = false;
    state.flow.unexpectedPickupFallbackTankGuid = ObjectGuid::Empty;
    state.flow.unexpectedPickupFallbackElapsedMs = 0;
    state.flow.unexpectedPickupFallbackCooldownMs = 0;

    if (boss->IsInCombat())
    {
        // Pulling Grethok links Razorgore into combat before anyone uses the orb. That combat edge
        // is encounter staging, not permission to bypass the mandatory mechanic. Keep semantic
        // activation ownership so a controller is still selected and sent to the orb.
        InstanceScript* instance = leader->GetInstanceScript();
        if (encounter->activation == RaidLeaderEncounterActivation::RazorgoreOrbAndEggs &&
            (!instance || instance->GetData(2) != DONE))
        {
            TransitionFlow(leader, state, RaidLeaderFlowPhase::Activating,
                "razorgore-linked-combat-before-orb", &profile, boss, nullptr,
                "Grethok combat started before mandatory Orb control");
            Tell(leader, "Razorgore entered linked combat. Assigning the mandatory Orb controller.");
            return;
        }
        ArmUnexpectedBossPickupFallback(leader, state, boss, profile, *encounter);
        TransitionFlow(leader, state, RaidLeaderFlowPhase::Combat, "external-pull", &profile, boss);
        return;
    }

    TransitionFlow(leader, state, RaidLeaderFlowPhase::Ready, "encounter-detected", &profile, boss);
    if (encounter->activation == RaidLeaderEncounterActivation::RazorgoreOrbAndEggs)
    {
        // Razorgore's defenders must be acquired by the Main Tank before the orb controller can
        // interact. Requiring every raider to satisfy the ordinary boss-ready guard first creates
        // a deadlock: the scripted staging movement itself has not happened yet. Enter the narrow
        // activation owner immediately; it stages only the tank and controller, then Playerbots
        // owns the defenders as soon as the tank gains combat.
        TransitionFlow(leader, state, RaidLeaderFlowPhase::Activating,
            "mandatory-interaction-staging", &profile, boss, nullptr,
            "Main Tank must acquire the orb defenders before the controller advances");
        Tell(leader, "Staging the Main Tank and orb controller for Razorgore.");
        return;
    }
    if (encounter->activation != RaidLeaderEncounterActivation::None)
        Tell(leader, "Forming for " + profile.bossName + " before its scripted encounter start.");
    else if (encounter->pullPolicy == RaidLeaderPullPolicy::ObserveOnly)
        Tell(leader, "Forming for " + profile.bossName + " before its manual encounter start.");
}

RaidLeaderReadiness RaidLeaderEngine::EvaluateFlowReadiness(Player* leader, Creature* boss, bool spectating,
    bool scriptedActivation) const
{
    RaidLeaderReadiness readiness;
    if (!leader || !boss)
    {
        readiness.blocker = "leader or boss unavailable";
        return readiness;
    }
    if (!boss->IsAlive() || !boss->IsInWorld() || boss->GetMapId() != leader->GetMapId() ||
        boss->GetInstanceId() != leader->GetInstanceId())
    {
        readiness.blocker = "boss is not a live same-map target";
        return readiness;
    }

    // v0.3.4 (.raidleader spectate): a spectating leader isn't expected to actively play --
    // no target, no health requirement, no combat/alive requirement of their own. Everything
    // else (bot readiness below, the boss existence check above) still applies unchanged.
    if (!spectating)
    {
        if (!leader->IsAlive() || leader->IsInCombat())
        {
            readiness.blocker = "leader is dead or in combat";
            return readiness;
        }
        if (!scriptedActivation && leader->GetSelectedUnit() != boss)
        {
            readiness.blocker = "leader must explicitly target the encounter boss";
            return readiness;
        }
        if (!scriptedActivation && !leader->IsValidAttackTarget(boss))
        {
            readiness.blocker = "boss is not currently attackable";
            return readiness;
        }
        if (leader->GetHealthPct() < static_cast<float>(_config.flowReadyMinHealthPct))
        {
            readiness.blocker = "leader health is below the ready threshold";
            return readiness;
        }
    }

    Group* group = leader->GetGroup();
    if (!group)
    {
        readiness.blocker = "leader has no group";
        return readiness;
    }

    // v0.4.13 Cyclops: boss readiness is a RALLY check, not a requirement that all 39 bots
    // stand within boss range. The Main Tank must be close enough to the boss to pull; the rest
    // of the raid only needs to be assembled around the Main Tank. This matches autonomous
    // traversal ownership and prevents a safely staged raid from wedging READY forever.
    Player* rallyAnchor = FindMainTankBot(leader);
    bool mainTankFound = false;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == leader)
            continue;
        PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(member);
        if (!ai)
            continue;

        ++readiness.managedBots;
        if (member->IsAlive())
            ++readiness.aliveBots;
        if (member->IsInCombat())
            ++readiness.combatBots;

        bool isMainTank = PlayerbotAI::IsMainTank(member);
        bool inReadyPosition = false;
        if (isMainTank)
        {
            // v0.4.16 Cyclops live-MC fix: boss acquisition uses the traversal scanner radius,
            // while READY previously used only flowReadyMaxDistance. Gehennas was acquired at
            // ~63.6 yd with the default 70 yd scanner, immediately switching traversal off, but
            // then the MT could never satisfy the old 60 yd READY guard because nobody moves in
            // READY. Keep the two gates coherent: if Raid Leader is allowed to hand a boss from
            // traversal to the encounter engine at this range, the Main Tank is considered in a
            // valid pre-pull position at the same range. The pull action itself owns the final
            // approach. Followers still rally around the MT using flowReadyMaxDistance below.
            float mainTankBossReadyDistance = std::max(_config.flowReadyMaxDistance, _config.traversalScanRadius);
            inReadyPosition = member->IsWithinDistInMap(boss, mainTankBossReadyDistance);
        }
        else if (rallyAnchor)
            inReadyPosition = member->IsWithinDistInMap(rallyAnchor, _config.flowReadyMaxDistance);

        bool ready = member->IsAlive() && !member->IsInCombat() && member->IsInWorld() &&
            member->GetMapId() == leader->GetMapId() &&
            member->GetInstanceId() == leader->GetInstanceId() &&
            inReadyPosition &&
            member->GetHealthPct() >= static_cast<float>(_config.flowReadyMinHealthPct);
        if (!inReadyPosition)
            ++readiness.tooFarBots;
        if (ready && member->GetMaxPower(POWER_MANA) > 0)
            ready = member->GetPowerPct(POWER_MANA) >= static_cast<float>(_config.flowReadyMinManaPct);
        if (ready)
            ++readiness.readyBots;

        if (ready && isMainTank)
        {
            mainTankFound = true;
            readiness.mainTankGuid = member->GetGUID();
        }
    }

    if (readiness.managedBots == 0)
        readiness.blocker = "no managed Playerbots are present";
    else if (!mainTankFound)
        readiness.blocker = "no ready main-tank bot is available";
    else if (_config.flowRequireAllManagedBotsReady && readiness.readyBots != readiness.aliveBots)
        readiness.blocker = "not all living managed bots satisfy ready guards";
    // v0.4.38 boss safety, direct user request ("if boss found make sure no surrounding mobs before
    // boss pull, if boss moving always safe pull etc"). Both checks are deliberately the LAST gate
    // right before a boss pull is allowed to clear -- later than and independent of the existing
    // v0.4.21 BOSS-AREA SANITATION gate (FindTrashNearBoss, which only blocks entering
    // BeginEncounter in the first place, before state.profileKey is even set). Real time passes
    // between those two moments for buffing/positioning -- long enough for trash to wander back into
    // a boss's space, or a patrolling boss to start moving again -- so this is deliberate
    // defense-in-depth, not a duplicate of the earlier gate.
    else if (!scriptedActivation && _config.flowBossSurroundingMobsGateEnabled &&
        CountNearbyHostiles(rallyAnchor, boss, _config.flowBossSurroundingMobsRadius,
            _config.flowBossSurroundingMobsMaxCount) > 0)
        readiness.blocker = "hostile mobs are still near the boss";
    else if (!scriptedActivation && _config.flowBossMovingSafePullEnabled && boss->isMoving() && rallyAnchor &&
        (!rallyAnchor->IsWithinLOSInMap(boss) ||
            rallyAnchor->GetDistance(boss) > _config.traversalAutoPullSafeDistance))
        readiness.blocker = "boss is moving and not yet a safe, line-of-sight pull";

    return readiness;
}

bool RaidLeaderEngine::TickBossApproachRetreat(Player* leader, RaidLeaderState& state, Creature* boss,
    RaidLeaderReadiness const& readiness, uint32 elapsed) const
{
    if (!_config.flowBossApproachRetreatEnabled || !leader || !boss)
        return false;

    state.flow.bossApproachRetreatCooldownMs =
        elapsed >= state.flow.bossApproachRetreatCooldownMs ? 0 :
        state.flow.bossApproachRetreatCooldownMs - elapsed;

    Player* mainTank = readiness.mainTankGuid.IsEmpty() ? FindMainTankBot(leader) :
        ObjectAccessor::FindConnectedPlayer(readiness.mainTankGuid);
    if (!mainTank || !mainTank->IsAlive() || mainTank->GetMapId() != leader->GetMapId() ||
        mainTank->GetInstanceId() != leader->GetInstanceId())
    {
        state.flow.bossApproachSampleValid = false;
        return false;
    }

    float distance = mainTank->GetDistance(boss);
    if (state.flow.bossApproachSampleGuid != boss->GetGUID())
    {
        state.flow.bossApproachSampleGuid = boss->GetGUID();
        state.flow.bossApproachSampleValid = false;
    }

    bool closing = state.flow.bossApproachSampleValid &&
        state.flow.bossApproachLastDistance - distance >= _config.flowBossApproachClosingToleranceDistance;
    state.flow.bossApproachLastDistance = distance;
    state.flow.bossApproachSampleValid = true;

    // This is a pre-combat safety step, never a boss-kiting controller. Even one managed member
    // entering combat hands all movement back to Playerbots immediately.
    if (!boss->isMoving() || !closing || distance > _config.flowBossApproachRetreatTriggerDistance ||
        state.flow.bossApproachRetreatCooldownMs > 0 || boss->IsInCombat() || mainTank->IsInCombat() ||
        IsManagedRaidInCombat(leader))
        return false;

    float retreatX = 0.0f, retreatY = 0.0f, retreatZ = 0.0f;
    if (!GetTrailPointAtLag(state, mainTank, _config.flowBossApproachRetreatStepDistance,
        retreatX, retreatY, retreatZ))
        return false;

    float shiftX = retreatX - mainTank->GetPositionX();
    float shiftY = retreatY - mainTank->GetPositionY();
    float shiftZ = retreatZ - mainTank->GetPositionZ();
    if (shiftX * shiftX + shiftY * shiftY < 1.0f)
        return false;

    Group* group = leader->GetGroup();
    if (!group)
        return false;

    PlayerbotAI* mainTankAi = PlayerbotsMgr::instance().GetPlayerbotAI(mainTank);
    if (!mainTankAi || mainTankAi->HasStrategy("stay", BOT_STATE_NON_COMBAT))
        return false;

    uint32 moved = 0;
    SetMainTankFollowSuppressed(mainTank, state, true);
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == leader || !member->IsAlive() || member->IsInCombat() ||
            member->GetMapId() != leader->GetMapId() || member->GetInstanceId() != leader->GetInstanceId())
            continue;

        PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(member);
        if (!ai || ai->HasStrategy("stay", BOT_STATE_NON_COMBAT))
            continue;

        if (member != mainTank && state.traversalFollowerFollowSuppressed.insert(member->GetGUID()).second)
            ai->ChangeStrategy("-follow", BOT_STATE_NON_COMBAT);

        float targetX = member->GetPositionX() + shiftX;
        float targetY = member->GetPositionY() + shiftY;
        float targetZ = member->GetPositionZ() + shiftZ;
        member->GetMotionMaster()->MovePoint(0, targetX, targetY, targetZ);
        if (member != mainTank)
            state.traversalFollowerLastNudge[member->GetGUID()] = RaidLeaderTrailPoint{targetX, targetY, targetZ};
        ++moved;
    }

    if (moved == 0)
        return false;

    state.flow.bossApproachRetreatCooldownMs = _config.flowBossApproachRetreatCooldownMs;
    LOG_INFO("module.wowprogression.raidleader",
        "[RaidLeaderBossApproach] state=retreat boss={} tank={} closingDistance={:.1f} step={:.1f} moved={} "
        "map={} instance={}",
        boss->GetName(), mainTank->GetName(), distance, _config.flowBossApproachRetreatStepDistance,
        moved, leader->GetMapId(), leader->GetInstanceId());
    return true;
}

bool RaidLeaderEngine::ArmUnexpectedBossPickupFallback(Player* leader, RaidLeaderState& state,
    Creature* boss, RaidLeaderProfile const& profile, RaidLeaderEncounterStep const& encounter) const
{
    if (!_config.flowUnexpectedPickupFallbackEnabled || !encounter.retreatOnExternalPickup ||
        state.flow.unexpectedPickupFallbackActive || !leader || !boss)
        return false;

    Player* mainTank = FindMainTankBot(leader);
    float safeX = 0.0f, safeY = 0.0f, safeZ = 0.0f;
    if (!mainTank || !GetTrailPointAtLag(state, mainTank,
        _config.flowUnexpectedPickupFallbackDistance, safeX, safeY, safeZ))
    {
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderBossFallback] state=unavailable boss={} reason={} map={} instance={}",
            boss->GetName(), mainTank ? "no-safe-trail" : "no-main-tank",
            leader->GetMapId(), leader->GetInstanceId());
        return false;
    }

    state.flow.unexpectedPickupFallbackActive = true;
    state.flow.unexpectedPickupFallbackAttackIssued = false;
    state.flow.unexpectedPickupFallbackTankGuid = mainTank->GetGUID();
    state.flow.unexpectedPickupFallbackElapsedMs = 0;
    state.flow.unexpectedPickupFallbackCooldownMs = 0;
    state.flow.unexpectedPickupFallbackX = safeX;
    state.flow.unexpectedPickupFallbackY = safeY;
    state.flow.unexpectedPickupFallbackZ = safeZ;
    Tell(leader, profile.bossName + " was picked up early. Main Tank is dragging it back "
        "over the safe route before Playerbots resumes full control.");
    LOG_INFO("module.wowprogression.raidleader",
        "[RaidLeaderBossFallback] state=armed boss={} tank={} safe=({:.1f},{:.1f},{:.1f}) distance={:.1f} map={} instance={}",
        boss->GetName(), mainTank->GetName(), safeX, safeY, safeZ,
        mainTank->GetDistance(safeX, safeY, safeZ), leader->GetMapId(), leader->GetInstanceId());
    return true;
}

void RaidLeaderEngine::TickUnexpectedBossPickupFallback(Player* leader, RaidLeaderState& state,
    Creature* boss, RaidLeaderProfile const& profile, uint32 elapsed) const
{
    if (!state.flow.unexpectedPickupFallbackActive || !leader || !boss)
        return;

    state.flow.unexpectedPickupFallbackElapsedMs += elapsed;
    state.flow.unexpectedPickupFallbackCooldownMs =
        elapsed >= state.flow.unexpectedPickupFallbackCooldownMs ? 0 :
        state.flow.unexpectedPickupFallbackCooldownMs - elapsed;

    Player* mainTank = FindMainTankBot(leader);
    if (!mainTank || !mainTank->IsAlive() || !boss->IsAlive() ||
        mainTank->GetMapId() != leader->GetMapId() ||
        mainTank->GetInstanceId() != leader->GetInstanceId())
    {
        state.flow.unexpectedPickupFallbackActive = false;
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderBossFallback] state=cancelled boss={} reason=tank-or-boss-unavailable map={} instance={}",
            profile.bossName, leader->GetMapId(), leader->GetInstanceId());
        return;
    }

    if (state.flow.unexpectedPickupFallbackTankGuid != mainTank->GetGUID())
    {
        state.flow.unexpectedPickupFallbackTankGuid = mainTank->GetGUID();
        state.flow.unexpectedPickupFallbackAttackIssued = false;
        state.flow.unexpectedPickupFallbackCooldownMs = 0;
    }

    float distance = mainTank->GetDistance(state.flow.unexpectedPickupFallbackX,
        state.flow.unexpectedPickupFallbackY, state.flow.unexpectedPickupFallbackZ);
    bool arrived = distance <= _config.flowUnexpectedPickupFallbackArrivalRadius;
    bool timedOut = state.flow.unexpectedPickupFallbackElapsedMs >=
        _config.flowUnexpectedPickupFallbackMaxMs;
    if (arrived || timedOut)
    {
        state.flow.unexpectedPickupFallbackActive = false;
        Tell(leader, profile.bossName + (arrived ?
            " reached the safe pull position. Playerbots has full combat control." :
            " fallback window ended. Playerbots has full combat control."));
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderBossFallback] state={} boss={} tank={} distance={:.1f} elapsedMs={} map={} instance={}",
            arrived ? "arrived" : "timeout", boss->GetName(), mainTank->GetName(), distance,
            state.flow.unexpectedPickupFallbackElapsedMs, leader->GetMapId(), leader->GetInstanceId());
        return;
    }

    PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(mainTank);
    if (!ai)
        return;

    if (!state.flow.unexpectedPickupFallbackAttackIssued)
    {
        leader->SetSelection(boss->GetGUID());
        bool accepted = ai->DoSpecificAction("attack my target",
            Event("raidleader-unexpected-boss-pickup", "", leader), true);
        // One assignment edge only. Repeated attack requests are exactly the kind of competing
        // combat ownership this bounded movement exception is designed to avoid.
        state.flow.unexpectedPickupFallbackAttackIssued = true;
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderBossFallback] state=tank-pickup boss={} tank={} accepted={}",
            boss->GetName(), mainTank->GetName(), accepted);
    }

    if (state.flow.unexpectedPickupFallbackCooldownMs == 0)
    {
        mainTank->GetMotionMaster()->MovePoint(0, state.flow.unexpectedPickupFallbackX,
            state.flow.unexpectedPickupFallbackY, state.flow.unexpectedPickupFallbackZ);
        state.flow.unexpectedPickupFallbackCooldownMs = _config.flowUnexpectedPickupFallbackReissueMs;
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderBossFallback] state=retreat-nudge boss={} tank={} distance={:.1f} elapsedMs={}",
            boss->GetName(), mainTank->GetName(), distance,
            state.flow.unexpectedPickupFallbackElapsedMs);
    }
}

bool RaidLeaderEngine::IsManagedRaidInCombat(Player* leader) const
{
    if (!leader)
        return false;
    if (leader->IsInCombat())
        return true;

    Group* group = leader->GetGroup();
    if (!group)
        return false;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (member && PlayerbotsMgr::instance().GetPlayerbotAI(member) && member->IsInCombat())
            return true;
    }
    return false;
}

// v0.4.29: see traversalAggroRedirectEnabled's comment in the header for the two live-test bugs
// this fixes ("main tank gains aggro but still wants the mob it has selected" / "the group pulled
// aggro and main tank cannot recognise"). Called every real tick from inside
// TickAutonomousTraversal's own combat branch.
void RaidLeaderEngine::TickAggroRedirect(Player* leader, RaidLeaderState& state, Player* mainTank, uint32 elapsed) const
{
    if (!_config.traversalAggroRedirectEnabled || !leader || !mainTank || !mainTank->IsAlive())
        return;

    // v0.4.34: the interval throttle still counts down every tick exactly as before -- the only
    // change is that it no longer short-circuits the scan itself, because a genuine emergency
    // (see below) needs to be detectable even while throttled, so it can bypass the wait.
    bool throttled = state.traversalAggroRedirectMs > 0;
    if (throttled)
        state.traversalAggroRedirectMs = elapsed >= state.traversalAggroRedirectMs ? 0 : state.traversalAggroRedirectMs - elapsed;

    Group* group = leader->GetGroup();
    if (!group)
        return;

    // What the Main Tank is already fighting -- if the mob we're about to "redirect" onto is this
    // one, there is nothing to do (real Unit::GetVictim(), confirmed against Unit.h, not a guess).
    Unit* mainTankVictim = mainTank->GetVictim();

    // v0.4.42: forward direction of travel, from the last two recorded trail points -- see
    // traversalAggroRedirectBehindGateEnabled's header comment for why this exists. Deliberately
    // computed once here, not per-candidate, and left as a zero vector (haveForward=false) when
    // fewer than two trail points exist yet, so the behind-check below is a clean no-op in that case
    // rather than dividing by a near-zero length.
    bool haveForward = false;
    float forwardX = 0.0f, forwardY = 0.0f;
    if (_config.traversalAggroRedirectBehindGateEnabled && state.traversalTrail.size() >= 2)
    {
        RaidLeaderTrailPoint const& newest = state.traversalTrail.back();
        RaidLeaderTrailPoint const& prior = state.traversalTrail[state.traversalTrail.size() - 2];
        float dx = newest.x - prior.x;
        float dy = newest.y - prior.y;
        float len = std::sqrt(dx * dx + dy * dy);
        if (len > 0.01f)
        {
            forwardX = dx / len;
            forwardY = dy / len;
            haveForward = true;
        }
    }

    // v0.4.34 (user direction: "yea lets do it bro, any other ideas put them in also"): replaces the
    // old "first hit found, tank scanned first" pick with a priority-tiered scan across the WHOLE
    // raid, so a genuinely more urgent case elsewhere doesn't lose to whichever member happened to
    // be checked first:
    //   tier 0 -- something is hitting the Main Tank himself, besides what he's already fighting
    //   tier 1 -- something is hitting a healer (PlayerbotAI::IsHeal -- confirmed real, public,
    //             static in PlayerbotAI.h, already used elsewhere in this codebase)
    //   tier 2 -- something is hitting anyone else, tied-broken by that victim's lowest health%
    // Additionally, if ANY candidate's victim is at or below AggroRedirectEmergencyHealthPct, this
    // is treated as an emergency and bypasses the normal interval throttle entirely -- a member
    // about to die is not left waiting out the rest of a 3s cadence.
    struct AggroCandidate
    {
        Creature* offTarget = nullptr;
        Player* victim = nullptr;
        uint32 tier = 2;
        float victimHealthPct = 100.0f;
    };
    AggroCandidate best;
    bool haveBest = false;
    bool emergency = false;

    auto consider = [&](Player* member)
    {
        if (!member || !member->IsAlive() || !member->IsInWorld() ||
            member->GetMapId() != leader->GetMapId() || member->GetInstanceId() != leader->GetInstanceId())
            return;

        float healthPct = member->GetMaxHealth() > 0
            ? 100.0f * float(member->GetHealth()) / float(member->GetMaxHealth())
            : 100.0f;

        for (Unit* attacker : member->getAttackers())
        {
            Creature* creature = attacker ? attacker->ToCreature() : nullptr;
            if (!creature || !creature->IsAlive() || creature == mainTankVictim)
                continue;
            // v0.4.32 distance gate -- see traversalAggroRedirectMaxDistance's header comment.
            if (!mainTank->IsWithinDistInMap(creature, _config.traversalAggroRedirectMaxDistance))
                continue;

            if (healthPct <= _config.traversalAggroRedirectEmergencyHealthPct)
                emergency = true;

            uint32 tier = (member == mainTank) ? 0 : (PlayerbotAI::IsHeal(member) ? 1 : 2);

            // v0.4.42: don't let a non-critical, non-self-defense candidate drag the tank
            // backward off route progress -- see traversalAggroRedirectBehindGateEnabled's header
            // comment for the live log this was diagnosed from. Tier 0 (the tank himself under
            // attack) and any candidate whose victim is already at/below emergency health are
            // never gated here -- both are pre-existing override cases, unchanged by this.
            if (tier != 0 && haveForward && healthPct > _config.traversalAggroRedirectEmergencyHealthPct)
            {
                float vx = creature->GetPositionX() - mainTank->GetPositionX();
                float vy = creature->GetPositionY() - mainTank->GetPositionY();
                float alongForward = vx * forwardX + vy * forwardY;
                if (alongForward < -_config.traversalAggroRedirectBehindToleranceDistance)
                    continue; // behind the tank's direction of travel, not urgent enough to detour for
            }

            if (!haveBest || tier < best.tier || (tier == best.tier && healthPct < best.victimHealthPct))
            {
                best.offTarget = creature;
                best.victim = member;
                best.tier = tier;
                best.victimHealthPct = healthPct;
                haveBest = true;
            }
        }
    };

    consider(mainTank);
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == mainTank || !PlayerbotsMgr::instance().GetPlayerbotAI(member))
            continue;
        consider(member);
    }

    if (!haveBest || !best.offTarget)
        return;

    // Normal cadence still applies unless this tick found an emergency.
    if (throttled && !emergency)
        return;

    PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(mainTank);
    if (!ai || !PlayerbotAI::IsMainTank(mainTank))
        return;

    // Same public override this file already uses for the v0.4.14 pull-timeout fallback -- not a
    // new capability, just applied here in response to live aggro instead of a stuck pull.
    leader->SetSelection(best.offTarget->GetGUID());
    bool accepted = ai->DoSpecificAction("attack my target", Event("raidleader-aggro-redirect", "", leader), true);

    state.traversalAggroRedirectMs = _config.traversalAggroRedirectIntervalMs;
    ++state.traversalAggroRedirectCount;

    LOG_INFO("module.wowprogression.raidleader",
        "[RaidLeaderAggro] state=redirect target={} entry={} victim={} tier={} victimHealthPct={:.0f} "
        "emergency={} tank={} accepted={} map={} instance={}",
        best.offTarget->GetName(), best.offTarget->GetEntry(), best.victim ? best.victim->GetName() : "unknown",
        best.tier, best.victimHealthPct, emergency, mainTank->GetName(), accepted, leader->GetMapId(), leader->GetInstanceId());

    if (accepted && best.victim && best.victim != mainTank)
        Tell(leader, "Aggro redirect: Main Tank picking up " + std::string(best.offTarget->GetName()) +
            " off " + std::string(best.victim->GetName()) + (emergency ? " (emergency)." : "."));
}

Player* RaidLeaderEngine::FindMainTankBot(Player* leader) const
{
    if (!leader)
        return nullptr;

    Group* group = leader->GetGroup();
    if (!group)
        return nullptr;

    Player* explicitTank = nullptr;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == leader || !member->IsAlive() || !member->IsInWorld())
            continue;
        if (member->GetMapId() != leader->GetMapId() ||
            member->GetInstanceId() != leader->GetInstanceId())
            continue;

        PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(member);
        // A raid flag is ownership, not combat capability. PullRequestAction independently
        // requires a live tank strategy, so never let a stale/nominal flag shadow a viable tank.
        if (ai && PlayerbotAI::IsExplicitMainTank(member) && PlayerbotAI::IsTank(member))
        {
            explicitTank = member;
            break;
        }
    }

#ifdef RAIDLEADER_HAS_GUILD_PROGRESSION
    if (GuildProgressionGuild const* guild =
        GuildProgressionMgr::Instance().GetGuildByOwner(leader->GetGUID().GetCounter()))
    {
        for (GuildProgressionMember const& rosterMember :
            GuildProgressionMgr::Instance().GetMembers(guild->id))
        {
            if (rosterMember.role != GuildProgressionRole::MainTank)
                continue;

            Player* preferred = ObjectAccessor::FindConnectedPlayer(
                ObjectGuid(HighGuid::Player, rosterMember.characterGuidLow));
            if (preferred && preferred != leader && preferred->IsAlive() && preferred->IsInWorld() &&
                preferred->GetGroup() == group && preferred->GetMapId() == leader->GetMapId() &&
                preferred->GetInstanceId() == leader->GetInstanceId() &&
                PlayerbotsMgr::instance().GetPlayerbotAI(preferred) && PlayerbotAI::IsTank(preferred))
            {
                // Guild Progression owns the durable assignment. A living replacement owns the
                // immediate emergency, but hands leadership back once the original tank has
                // naturally returned, reached the raid, and both tanks are out of combat. This
                // avoids switching combat ownership mid-pack or promoting a resurrected tank that
                // is still stranded at its corpse.
                bool safeToRestore = !explicitTank || explicitTank == preferred ||
                    (!explicitTank->IsInCombat() && !preferred->IsInCombat() &&
                        explicitTank->GetDistance(preferred) <= _config.flowReadyMaxDistance);
                if (safeToRestore)
                {
                    if (explicitTank != preferred)
                    {
                        for (GroupReference* clearRef = group->GetFirstMember(); clearRef; clearRef = clearRef->next())
                        {
                            Player* member = clearRef->GetSource();
                            if (member && member != preferred && PlayerbotAI::IsExplicitMainTank(member))
                                group->SetGroupMemberFlag(member->GetGUID(), false, MEMBER_FLAG_MAINTANK);
                        }

                        group->SetGroupMemberFlag(preferred->GetGUID(), true, MEMBER_FLAG_MAINTANK);
                        LOG_INFO("module.wowprogression.raidleader",
                            "[RaidLeaderMainTank] state={} source=guild-progression tank={} replaced={} distance={} map={} instance={}",
                            explicitTank ? "restored" : "elected", preferred->GetName(),
                            explicitTank ? explicitTank->GetName() : "none",
                            explicitTank ? explicitTank->GetDistance(preferred) : 0.0f,
                            leader->GetMapId(), leader->GetInstanceId());
                    }
                    return preferred;
                }
            }
        }
    }
#endif

    if (explicitTank)
        return explicitTank;

    Player* replacement = nullptr;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == leader || !member->IsAlive() || !member->IsInWorld() ||
            member->GetMapId() != leader->GetMapId() || member->GetInstanceId() != leader->GetInstanceId() ||
            !PlayerbotsMgr::instance().GetPlayerbotAI(member) || !PlayerbotAI::IsTank(member, true))
            continue;
        if (!replacement || member->GetGUID().GetCounter() < replacement->GetGUID().GetCounter())
            replacement = member;
    }

    if (replacement)
    {
        group->SetGroupMemberFlag(replacement->GetGUID(), true, MEMBER_FLAG_MAINTANK);
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderMainTank] state=elected source=live-tank-replacement tank={} map={} instance={}",
            replacement->GetName(), leader->GetMapId(), leader->GetInstanceId());
    }

    return replacement;
}

bool RaidLeaderEngine::TickTraversalFormation(Player* leader, RaidLeaderState& state, Player* mainTank) const
{
    if (!_config.formationEnabled)
        return true;
    if (!leader || !mainTank || mainTank->IsInCombat())
        return false;

    Group* group = leader->GetGroup();
    if (!group)
        return false;

    float forwardX = std::cos(mainTank->GetOrientation());
    float forwardY = std::sin(mainTank->GetOrientation());
    if (RaidLeaderRoute const* route = FindRaidLeaderRouteForMap(leader->GetMapId()))
    {
        if (state.routeNodeIndex < route->nodes.size())
        {
            RaidLeaderRouteNode const& node = route->nodes[state.routeNodeIndex];
            float dx = node.x - mainTank->GetPositionX();
            float dy = node.y - mainTank->GetPositionY();
            float length = std::sqrt(dx * dx + dy * dy);
            if (length > 1.0f)
            {
                forwardX = dx / length;
                forwardY = dy / length;
            }
        }
    }

    enum class FormationBand : uint8
    {
        Tank,
        Melee,
        Healer,
        Ranged
    };

    // Guild Progression roles are deliberate roster assignments and therefore outrank whatever
    // spec a bot happens to have live. Fall back to Playerbots classification when this module is
    // installed standalone or the member is not part of the managed roster.
    std::map<uint32, FormationBand> rosterBands;
#ifdef RAIDLEADER_HAS_GUILD_PROGRESSION
    if (GuildProgressionGuild const* guild =
        GuildProgressionMgr::Instance().GetGuildByOwner(leader->GetGUID().GetCounter()))
        for (GuildProgressionMember const& rosterMember :
            GuildProgressionMgr::Instance().GetMembers(guild->id))
        {
            switch (rosterMember.role)
            {
                case GuildProgressionRole::MainTank:
                case GuildProgressionRole::Tank:
                    rosterBands[rosterMember.characterGuidLow] = FormationBand::Tank;
                    break;
                case GuildProgressionRole::MeleeDamage:
                    rosterBands[rosterMember.characterGuidLow] = FormationBand::Melee;
                    break;
                case GuildProgressionRole::Healer:
                    rosterBands[rosterMember.characterGuidLow] = FormationBand::Healer;
                    break;
                case GuildProgressionRole::RangedDamage:
                    rosterBands[rosterMember.characterGuidLow] = FormationBand::Ranged;
                    break;
            }
        }
#endif

    struct FormationMember
    {
        Player* player = nullptr;
        PlayerbotAI* ai = nullptr;
        FormationBand band = FormationBand::Ranged;
    };
    std::vector<FormationMember> members;

    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == leader || member == mainTank ||
            member->GetGUID() == state.flow.scriptedControllerGuid || !member->IsAlive() || member->IsInCombat() ||
            member->GetMapId() != leader->GetMapId() || member->GetInstanceId() != leader->GetInstanceId())
            continue;

        PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(member);
        if (!ai || ai->HasStrategy("stay", BOT_STATE_NON_COMBAT))
            continue;

        FormationBand band = FormationBand::Ranged;
        auto rosterBand = rosterBands.find(member->GetGUID().GetCounter());
        if (rosterBand != rosterBands.end())
            band = rosterBand->second;
        else
        {
            BotRoles roles = AiFactory::GetPlayerRoles(member);
            if (roles & BOT_ROLE_TANK)
                band = FormationBand::Tank;
            else if (roles & BOT_ROLE_HEALER)
                band = FormationBand::Healer;
            else if (PlayerbotAI::IsMelee(member, true))
                band = FormationBand::Melee;
        }

        members.push_back(FormationMember{member, ai, band});
    }

    std::stable_sort(members.begin(), members.end(), [](FormationMember const& left,
        FormationMember const& right)
    {
        if (left.band != right.band)
            return static_cast<uint8>(left.band) < static_cast<uint8>(right.band);
        return left.player->GetGUID().GetCounter() < right.player->GetGUID().GetCounter();
    });

    bool settled = true;
    uint32 bandSlots[4] = {0, 0, 0, 0};
    for (FormationMember const& formationMember : members)
    {
        Player* member = formationMember.player;
        PlayerbotAI* ai = formationMember.ai;
        uint8 bandIndex = static_cast<uint8>(formationMember.band);
        uint32 index = bandSlots[bandIndex]++;

        // BWL is a chain of narrow rooms and corners. Five compact lanes keep the rear ranks close
        // enough to see and engage trash rather than stretching 30+ yards around a bend.
        bool compactBwl = leader->GetMapId() == 469;
        uint32 lanesPerRow = compactBwl ? 5 : 3;
        uint32 row = index / lanesPerRow;
        uint32 laneInRow = index % lanesPerRow;
        int32 lane = compactBwl
            ? (laneInRow == 0 ? 0 : (laneInRow == 1 ? -1 :
               (laneInRow == 2 ? 1 : (laneInRow == 3 ? -2 : 2))))
            : (laneInRow == 0 ? 0 : (laneInRow == 1 ? -1 : 1));
        if (formationMember.band == FormationBand::Tank)
            lane = laneInRow == 0 ? -1 : (laneInRow == 1 ? 1 : 0);

        float bandDistance = compactBwl ? 14.0f : 28.0f;
        switch (formationMember.band)
        {
            case FormationBand::Tank:   bandDistance = compactBwl ? 4.0f : 5.0f; break;
            case FormationBand::Melee:  bandDistance = compactBwl ? 6.0f : 8.0f; break;
            case FormationBand::Healer: bandDistance = compactBwl ? 10.0f : 16.0f; break;
            case FormationBand::Ranged: bandDistance = compactBwl ? 14.0f : 28.0f; break;
        }
        float behind = bandDistance + static_cast<float>(row) * (compactBwl ? 2.0f : 3.0f);

        // Centre each row on ground the Main Tank actually walked. This follows bends and slopes
        // instead of projecting every band backward from the tank's current Z/orientation. Early
        // in a run, before enough trail exists, the route-direction projection is the fallback.
        float centerX = mainTank->GetPositionX() - forwardX * behind;
        float centerY = mainTank->GetPositionY() - forwardY * behind;
        float centerZ = mainTank->GetPositionZ();
        bool onTrail = GetTrailPointAtLag(state, mainTank, behind, centerX, centerY, centerZ);

        float rowForwardX = forwardX;
        float rowForwardY = forwardY;
        if (onTrail)
        {
            float dx = mainTank->GetPositionX() - centerX;
            float dy = mainTank->GetPositionY() - centerY;
            float length = std::sqrt(dx * dx + dy * dy);
            if (length > 1.0f)
            {
                rowForwardX = dx / length;
                rowForwardY = dy / length;
            }
        }
        float lateralSpacing = compactBwl ? std::min(2.0f, _config.formationLateralSpacing)
                                          : _config.formationLateralSpacing;
        float lateral = static_cast<float>(lane) * lateralSpacing;
        float targetX = centerX - rowForwardY * lateral;
        float targetY = centerY + rowForwardX * lateral;
        float targetZ = centerZ;
        ClampFollowerTargetToWalkedLevel(state, member, targetX, targetY, targetZ);

        if (state.traversalFollowerFollowSuppressed.insert(member->GetGUID()).second)
            ai->ChangeStrategy("-follow", BOT_STATE_NON_COMBAT);
        if (member->GetDistance(targetX, targetY, targetZ) <= _config.formationArrivalRadius)
            continue;

        settled = false;
        auto last = state.traversalFollowerLastNudge.find(member->GetGUID());
        bool sameTarget = last != state.traversalFollowerLastNudge.end() &&
            std::fabs(targetX - last->second.x) < 1.5f && std::fabs(targetY - last->second.y) < 1.5f &&
            std::fabs(targetZ - last->second.z) < 1.5f;
        if (sameTarget && member->isMoving())
            continue;

        member->GetMotionMaster()->MovePoint(0, targetX, targetY, targetZ);
        state.traversalFollowerLastNudge[member->GetGUID()] = RaidLeaderTrailPoint{targetX, targetY, targetZ};
    }
    return settled;
}

// v0.4.37 (2026-08-31, this session, same live-test day as v0.4.36: cohesion holds kept re-arming
// v0.4.36's stall-force-through every ~15s without the raid ever actually closing the gap -- "bots
// all spread too, we need a regroup option i suppose", confirmed by a screenshot showing the raid
// genuinely scattered, not clustered). TickTraversalFollowerGlide (the existing steady-state
// mechanism) sends non-combat followers toward a single point along the Main Tank's RECORDED
// TRAIL -- but that trail only grows while the tank is actually moving, so during a real stall the
// glide target can be stale, and any bot still finishing combat elsewhere is skipped entirely by
// glide until it clears, with nothing then pulling it back in. This is a more assertive, on-demand
// alternative: a direct MotionMaster::MovePoint straight at the Main Tank's CURRENT live position
// (not a trail point) for everyone who needs it. Deliberately reuses the exact same whole-raid scan
// idiom the Cohesion block above already uses (same alive/in-world/same-map/instance/managed
// filters), so this stays consistent with the rest of the file rather than introducing a new query
// pattern. Shared by the automatic cohesion-hold call and the manual '.raidleader regroup' command.
uint32 RaidLeaderEngine::RegroupStragglers(Player* leader, Player* mainTank, RaidLeaderState& state,
    uint32* outSkippedCombat, uint32* outSkippedStay) const
{
    if (outSkippedCombat) *outSkippedCombat = 0;
    if (outSkippedStay) *outSkippedStay = 0;

    if (!leader || !mainTank)
        return 0;

    Group* group = leader->GetGroup();
    if (!group)
        return 0;

    uint32 moved = 0;
    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == leader || member == mainTank || !member->IsAlive() || !member->IsInWorld() ||
            member->GetMapId() != leader->GetMapId() || member->GetInstanceId() != leader->GetInstanceId())
            continue;

        // v0.4.41: only skip for combat when there's a REAL live target -- GetVictim() confirmed
        // against Unit.h elsewhere in this file (see EvaluateFlowReadiness's mainTankVictim use).
        // The old blanket IsInCombat() skip also caught a stale combat flag with no actual victim
        // (leftover-aggro flag that never cleared), which the Cohesion hold's own nearTank scan does
        // NOT exclude -- so a stale-flagged straggler counted against required-near forever while
        // being permanently unreachable here. See this method's header comment for the log evidence.
        if (member->IsInCombat() && member->GetVictim())
        {
            if (outSkippedCombat) ++*outSkippedCombat;
            continue;
        }

        // Never a real human client -- only bots this module already manages elsewhere get moved,
        // same guard every other movement-issuing loop in this file uses.
        PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(member);
        if (!ai)
            continue;

        // Respect a manual "stay" exactly like TickTraversalFollowerGlide's own HOTFIX 3 fix does --
        // an assertive regroup is still not a license to override an explicit player instruction.
        if (ai->HasStrategy("stay", BOT_STATE_NON_COMBAT))
        {
            if (outSkippedStay) ++*outSkippedStay;
            continue;
        }

        if (member->IsWithinDistInMap(mainTank, _config.traversalCohesionRadius))
            continue; // already close enough -- don't fight normal positioning for no reason

        // Same movement-ownership handshake follower-glide uses: suppress native "follow" once,
        // idempotently, so this MovePoint isn't immediately fought by Playerbots' own strategy.
        if (state.traversalFollowerFollowSuppressed.insert(member->GetGUID()).second)
            ai->ChangeStrategy("-follow", BOT_STATE_NON_COMBAT);

        float targetX = mainTank->GetPositionX();
        float targetY = mainTank->GetPositionY();
        float targetZ = mainTank->GetPositionZ();
        ClampFollowerTargetToWalkedLevel(state, member, targetX, targetY, targetZ);
        member->GetMotionMaster()->MovePoint(0, targetX, targetY, targetZ);
        ++moved;
    }

    return moved;
}

// v0.4.33: minHealthPct/minManaPct are now explicit parameters (were a fixed member-config lookup)
// so the large-pack readiness gate can reuse this exact logic at its own, stricter thresholds.
RaidLeaderTraversalRecovery RaidLeaderEngine::ComputeTraversalRecovery(Player* leader, uint32 minHealthPct, uint32 minManaPct) const
{
    // v0.4.5: deliberately separate from EvaluateFlowReadiness -- that check requires a live boss
    // target and the leader to have it explicitly selected, neither of which makes sense between
    // trash pulls (there is no target yet, and a spectating leader never selects anything). This
    // only asks "is everyone who's still alive and in this instance topped off enough to go again."
    RaidLeaderTraversalRecovery recovery;
    if (!leader)
        return recovery;

    Group* group = leader->GetGroup();
    if (!group)
        return recovery;

    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == leader)
            continue;
        PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(member);
        if (!ai)
            continue;
        if (member->GetMapId() != leader->GetMapId() || member->GetInstanceId() != leader->GetInstanceId())
            continue;

        ++recovery.managedBots;

        // Dead bots are excluded from the health/mana counts entirely rather than counted as a
        // failure -- a bot still on a corpse run (or one the idle-roster gap this session also
        // found is separately stuck) would otherwise wedge traversal paused indefinitely just by
        // existing. This gate is about pacing pulls for the raid that's actually up, not full wipe
        // recovery (release/res/reform), which is a separate, not-yet-built concern -- see the
        // struct's own comment.
        if (!member->IsAlive())
            continue;
        ++recovery.aliveBots;

        if (member->GetHealthPct() < static_cast<float>(minHealthPct))
            ++recovery.belowHealthCount;
        if (member->GetMaxPower(POWER_MANA) > 0 &&
            member->GetPowerPct(POWER_MANA) < static_cast<float>(minManaPct))
            ++recovery.belowManaCount;
    }

    recovery.ok = recovery.managedBots > 0 && recovery.belowHealthCount == 0 && recovery.belowManaCount == 0;
    return recovery;
}

bool RaidLeaderEngine::ComputeRouteLookaheadAnchor(RaidLeaderRoute const& route, uint32 fromIndex,
    float lookaheadDistance, float& outX, float& outY, float& outZ) const
{
    if (route.nodes.empty())
        return false;

    uint32 index = std::min<uint32>(fromIndex, static_cast<uint32>(route.nodes.size() - 1));
    RaidLeaderRouteNode const* cursor = &route.nodes[index];
    float accumulated = 0.0f;

    // Walks nextIndex (not raw index+1) forward, summing real point-to-point distance, until
    // lookaheadDistance yards are covered or the route ends -- works the same whether the route is
    // 5yd-dense auto-sampled data or sparse manual marks, since it sums actual distance rather than
    // a fixed node count. Bounded by route.nodes.size() rather than an unconditional loop: today's
    // catalog data is always a linear nextIndex = index + 1 walk (see this same isLastNode idiom in
    // TickRouteProgress, and RaidLeaderRouteCatalog.cpp's own header comment), so this always
    // terminates via the isLastNode break below well before the cap -- the explicit bound just
    // keeps this safe even against a malformed/cyclic nextIndex chain in some future authored route.
    for (uint32 steps = 0; steps < route.nodes.size() && accumulated < lookaheadDistance; ++steps)
    {
        bool isLastNode = cursor->nextIndex == index;
        if (isLastNode)
            break;

        RaidLeaderRouteNode const& next = route.nodes[cursor->nextIndex];
        float dx = next.x - cursor->x;
        float dy = next.y - cursor->y;
        float dz = next.z - cursor->z;
        accumulated += std::sqrt(dx * dx + dy * dy + dz * dz);

        index = cursor->nextIndex;
        cursor = &next;
    }

    outX = cursor->x;
    outY = cursor->y;
    outZ = cursor->z;
    return true;
}

// v0.4.40: same nextIndex-walk idiom as ComputeRouteLookaheadAnchor above, but instead of landing on
// one fixed point ahead, this checks EVERY segment along the walk for the closest point to
// (px,py,pz) -- standard point-to-segment projection, clamped to the segment itself so a point past
// either end of a segment doesn't get an out-of-range "closest point." Keeps the segment with the
// smallest such distance across the whole walk. outPathProgress is the real point-to-point distance
// from fromIndex to that closest point (so smaller = earlier along the path from the tank's current
// progress); outLateralDistance is that point's actual distance from (px,py,pz) (how far off the
// path it sits). Bounded the same way ComputeRouteLookaheadAnchor is -- terminates at
// maxLookaheadDistance or route end, whichever comes first.
bool RaidLeaderEngine::ProjectPointOntoRoute(RaidLeaderRoute const& route, uint32 fromIndex, float px, float py, float pz,
    float maxLookaheadDistance, float& outPathProgress, float& outLateralDistance) const
{
    if (route.nodes.empty())
        return false;

    uint32 index = std::min<uint32>(fromIndex, static_cast<uint32>(route.nodes.size() - 1));
    RaidLeaderRouteNode const* cursor = &route.nodes[index];
    float accumulated = 0.0f;
    bool found = false;
    float bestLateralSq = std::numeric_limits<float>::max();
    float bestProgress = 0.0f;

    for (uint32 steps = 0; steps < route.nodes.size() && accumulated < maxLookaheadDistance; ++steps)
    {
        bool isLastNode = cursor->nextIndex == index;
        if (isLastNode)
            break;

        RaidLeaderRouteNode const& next = route.nodes[cursor->nextIndex];
        float abx = next.x - cursor->x;
        float aby = next.y - cursor->y;
        float abz = next.z - cursor->z;
        float segLenSq = abx * abx + aby * aby + abz * abz;
        float segLen = std::sqrt(segLenSq);

        if (segLenSq > 0.0001f)
        {
            float apx = px - cursor->x;
            float apy = py - cursor->y;
            float apz = pz - cursor->z;
            float t = (apx * abx + apy * aby + apz * abz) / segLenSq;
            t = std::clamp(t, 0.0f, 1.0f);

            float closeX = cursor->x + t * abx;
            float closeY = cursor->y + t * aby;
            float closeZ = cursor->z + t * abz;
            float dx = px - closeX;
            float dy = py - closeY;
            float dz = pz - closeZ;
            float lateralSq = dx * dx + dy * dy + dz * dz;

            if (lateralSq < bestLateralSq)
            {
                bestLateralSq = lateralSq;
                bestProgress = accumulated + t * segLen;
                found = true;
            }
        }

        accumulated += segLen;
        index = cursor->nextIndex;
        cursor = &next;
    }

    if (!found)
        return false;

    outPathProgress = bestProgress;
    outLateralDistance = std::sqrt(bestLateralSq);
    return true;
}

Creature* RaidLeaderEngine::FindTrashNearBoss(Player* leader, Player* mainTank, Creature* boss, float radius) const
{
    if (!leader || !mainTank || !boss)
        return nullptr;

    // Reuse the proven hostile grid search, but exclude the boss GUID itself. Anchoring the scan on
    // the boss answers the actual safety question: "is there pullable trash in this boss's combat
    // space?" rather than "is there trash near the tank?".
    std::map<ObjectGuid, uint32> exclude;
    exclude[boss->GetGUID()] = 1;
    Unit* unit = nullptr;
    NearestHostileUnitToAnchorCheck check(boss, mainTank, radius, &exclude);
    Acore::UnitLastSearcher<NearestHostileUnitToAnchorCheck> searcher(boss, unit, check);
    Cell::VisitObjects(boss, searcher, radius);
    Creature* creature = unit ? unit->ToCreature() : nullptr;
    if (!creature || !creature->IsAlive() || !creature->IsInWorld())
        return nullptr;
    if (creature->GetMapId() != leader->GetMapId() || creature->GetInstanceId() != leader->GetInstanceId())
        return nullptr;
    if (!mainTank->IsValidAttackTarget(creature))
        return nullptr;
    // Never let another catalog boss be treated as sanitation trash. If bosses are packed together,
    // encounter ordering remains the raid-flow catalog's job. Match by creature entry rather than
    // display name/alias so this remains deterministic across localization/name changes.
    if (RaidLeaderRaidFlowProfile const* raidFlow = FindRaidLeaderRaidFlow(leader->GetMapId()))
        for (RaidLeaderEncounterStep const& step : raidFlow->encounters)
            if (step.creatureEntry == creature->GetEntry())
                return nullptr;
    return creature;
}

// v0.4.33: see this function's own declaration comment in the header for why it's built from
// repeated single-nearest searches rather than a new counting visitor class.
uint32 RaidLeaderEngine::CountNearbyHostiles(Player* mainTank, Unit* anchor, float radius, uint32 maxCount) const
{
    if (!mainTank || !anchor || maxCount == 0)
        return 0;

    std::map<ObjectGuid, uint32> exclude;
    // v0.4.43 (live-diagnosed, 2026-09-01, user report while genuinely stuck: "the boss is the only
    // mob in the room" -- direct, decisive evidence, not a hunch): nothing below ever excluded the
    // ANCHOR itself from its own "nearby hostile" search. NearestHostileUnitToAnchorCheck only checks
    // distance/exclude-list/IsValidAttackTarget -- and a boss (or any pull target) is obviously a
    // valid attack target for the Main Tank, so Cell::VisitObjects(anchor, ...) finds the anchor
    // sitting at distance 0 from itself and counts it as the first "nearby hostile," every single
    // call, in every room, even a genuinely empty one. For the v0.4.38 boss-safety gate (which blocks
    // on CountNearbyHostiles(...) > 0) this meant the gate could NEVER pass for ANY boss -- a
    // permanent, silent deadlock, confirmed live on Magmadar. The two older call sites (v0.4.27's
    // auto-pull crowding check, v0.4.33's large-pack gate) had the exact same off-by-one inflation,
    // just masked there by thresholds requiring >=3, where counting the target once alongside genuine
    // neighbors rarely tipped the gate on its own. Fixed at the one shared root: seed the exclude set
    // with the anchor's own guid before searching, so it can never match itself.
    exclude[anchor->GetGUID()] = 1;
    uint32 count = 0;
    for (uint32 i = 0; i < maxCount; ++i)
    {
        Unit* found = nullptr;
        NearestHostileUnitToAnchorCheck check(anchor, mainTank, radius, &exclude);
        Acore::UnitLastSearcher<NearestHostileUnitToAnchorCheck> searcher(anchor, found, check);
        Cell::VisitObjects(anchor, searcher, radius);
        Creature* creature = found ? found->ToCreature() : nullptr;
        if (!creature || !creature->IsAlive() || !creature->IsInWorld())
            break;
        ++count;
        exclude[creature->GetGUID()] = 1;
    }
    return count;
}

bool RaidLeaderEngine::FindRaidMemberAheadOfMainTank(Player* leader, Player* mainTank, Unit* target, float tolerance,
    Player*& outMember, float& outMemberDistance, float& outTankDistance) const
{
    outMember = nullptr;
    outMemberDistance = 0.0f;
    outTankDistance = 0.0f;

    if (!leader || !mainTank || !target)
        return false;

    Group* group = leader->GetGroup();
    if (!group)
        return false;

    // Real Unit::GetDistance(WorldObject const*) -- the same overload already used elsewhere in this
    // file (e.g. RecordTraversalTrailPoint's mainTank->GetDistance(leader) call).
    float const tankDistance = mainTank->GetDistance(target);

    Player* worstOffender = nullptr;
    float worstOffenderDistance = 0.0f;

    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == leader || member == mainTank || !member->IsAlive() ||
            member->GetMapId() != leader->GetMapId() || member->GetInstanceId() != leader->GetInstanceId())
            continue;

        // Only bots this module manages -- never a real human client.
        if (!PlayerbotsMgr::instance().GetPlayerbotAI(member))
            continue;

        float const memberDistance = member->GetDistance(target);
        if (memberDistance + tolerance >= tankDistance)
            continue; // not meaningfully ahead of the tank

        if (!worstOffender || memberDistance < worstOffenderDistance)
        {
            worstOffender = member;
            worstOffenderDistance = memberDistance;
        }
    }

    if (!worstOffender)
        return false;

    outMember = worstOffender;
    outMemberDistance = worstOffenderDistance;
    outTankDistance = tankDistance;
    return true;
}

Creature* RaidLeaderEngine::FindTraversalTarget(Player* leader, Player* mainTank, RaidLeaderState const& state) const
{
    if (!leader || !mainTank)
        return nullptr;

    // v0.4.38, direct user request ("calculate targets on the fly ... detecting multiple packs"):
    // try pack-aware selection first. Anchor point mirrors the same route-lookahead bias the plain
    // scan below already uses when available, so pack-aware inherits the same forward-progress
    // preference; falls back to the Main Tank's own position when no route/anchor is available. An
    // empty pack-aware result (nothing in range at all, or the feature disabled) falls straight
    // through to the legacy single-nearest scan below -- this can never newly stall a tank the old
    // code wouldn't already have stalled.
    if (_config.traversalPackAwareEnabled)
    {
        float packAnchorX = mainTank->GetPositionX();
        float packAnchorY = mainTank->GetPositionY();
        float packAnchorZ = mainTank->GetPositionZ();
        if (_config.traversalRouteAwareness && _config.traversalRouteAnchorLookaheadDistance > 0.0f)
        {
            if (RaidLeaderRoute const* route = FindRaidLeaderRouteForMap(leader->GetMapId()))
                ComputeRouteLookaheadAnchor(*route, state.routeNodeIndex,
                    _config.traversalRouteAnchorLookaheadDistance, packAnchorX, packAnchorY, packAnchorZ);
        }

        if (Creature* packTarget = FindTraversalTargetPackAware(leader, mainTank, state,
            packAnchorX, packAnchorY, packAnchorZ))
            return packTarget;
    }

    // v0.4.3 (2026-08-30, live-test finding -- "we hit a lot of routes before making it anywhere"):
    // when an authored route exists for this map, prefer whichever in-range hostile sits closest to
    // a point some distance ahead along the route over whichever is simply nearest to the Main
    // Tank's current stopped position. Confirmed from source before building this: TickRouteProgress
    // is pure narration -- it only announces whichever node the tank's wandering pull chain happens
    // to pass within arrivalRadius of, it never steers movement or pulls at all (see its own
    // comment) -- so without this bias, the raid's actual pull ORDER had no relationship to the
    // recorded route's order, even though route-progress chat lines kept firing as a side effect of
    // wherever nearest-hostile pulls happened to wander (this is what produced "reached RALLY" x4
    // announcements with no real forward progress behind them). This re-ranks candidates already
    // inside the same scan radius the plain fallback below uses -- it can never pull something the
    // plain nearest-hostile scan wouldn't also have been willing to pull, it only prefers whichever
    // eligible candidate is actual forward progress along the route.
    if (_config.traversalRouteAwareness && _config.traversalRouteAnchorLookaheadDistance > 0.0f)
    {
        if (RaidLeaderRoute const* route = FindRaidLeaderRouteForMap(leader->GetMapId()))
        {
            float anchorX = 0.0f, anchorY = 0.0f, anchorZ = 0.0f;
            if (ComputeRouteLookaheadAnchor(*route, state.routeNodeIndex,
                _config.traversalRouteAnchorLookaheadDistance, anchorX, anchorY, anchorZ))
            {
                Unit* routedUnit = nullptr;
                NearestHostileTowardPointCheck routedCheck(mainTank, mainTank, _config.traversalScanRadius,
                    anchorX, anchorY, anchorZ, &state.traversalStuckCooldowns);
                Acore::UnitLastSearcher<NearestHostileTowardPointCheck> routedSearcher(mainTank, routedUnit, routedCheck);
                Cell::VisitObjects(mainTank, routedSearcher, _config.traversalScanRadius);
                if (Creature* routedCreature = routedUnit ? routedUnit->ToCreature() : nullptr)
                {
                    if (routedCreature->IsAlive() && routedCreature->IsInWorld() &&
                        routedCreature->GetMapId() == leader->GetMapId() &&
                        routedCreature->GetInstanceId() == leader->GetInstanceId() &&
                        mainTank->IsValidAttackTarget(routedCreature))
                        return routedCreature;
                }
            }
        }
    }

    // Fallback: no route for this map, route awareness/lookahead off, or the route-aware scan above
    // found nothing in range -- the plain nearest-hostile-to-tank search this function always used
    // before v0.4.3. Creature::SelectNearestTarget() is not available on a Player, so the Main Tank
    // (the moving scan anchor) uses a local nearest-hostile grid search instead.
    Unit* unit = nullptr;
    NearestHostileUnitToAnchorCheck check(mainTank, mainTank, _config.traversalScanRadius,
        &state.traversalStuckCooldowns);
    Acore::UnitLastSearcher<NearestHostileUnitToAnchorCheck> searcher(mainTank, unit, check);
    Cell::VisitObjects(mainTank, searcher, _config.traversalScanRadius);
    Creature* creature = unit ? unit->ToCreature() : nullptr;
    if (!creature || !creature->IsAlive() || !creature->IsInWorld())
        return nullptr;
    if (creature->GetMapId() != leader->GetMapId() ||
        creature->GetInstanceId() != leader->GetInstanceId())
        return nullptr;
    if (!mainTank->IsValidAttackTarget(creature))
        return nullptr;

    return creature;
}

// v0.4.38: gathers every eligible hostile within traversalScanRadius (HostileUnitsInRangeCheck +
// Acore::UnitListSearcher -- unlike the UnitLastSearcher-based scans elsewhere in this file, this one
// keeps every match, not just the single best), clusters them into packs by simple flood-fill
// connected-components (any two hostiles within traversalPackClusterRadius of each other belong to
// the same pack, transitively), scores each pack by its closest member's distance to the anchor point
// (anchorX/Y/Z -- the same route-lookahead-or-tank-position anchor FindTraversalTarget computes), and
// returns the nearest member of the winning (nearest-scoring) pack. This is the literal implementation
// of "if we have 2 mobs at 20 yards only direct attack, if its 2 mobs at 20 yards and another 2 at 35
// it will pull the 2 mobs from 20 yard back" -- the closer pack wins outright, the farther pack is
// left alone entirely rather than blended into a single average distance.
Creature* RaidLeaderEngine::FindTraversalTargetPackAware(Player* leader, Player* mainTank, RaidLeaderState const& state,
    float anchorX, float anchorY, float anchorZ) const
{
    if (!leader || !mainTank)
        return nullptr;

    std::list<Unit*> hostiles;
    HostileUnitsInRangeCheck check(mainTank, mainTank, _config.traversalScanRadius);
    Acore::UnitListSearcher<HostileUnitsInRangeCheck> searcher(mainTank, hostiles, check);
    Cell::VisitObjects(mainTank, searcher, _config.traversalScanRadius);

    // Filter down to live, valid, same-map/instance creatures up front -- everything below only ever
    // works with this filtered list, so pack membership can't include something FindTraversalTarget's
    // own legacy scan would have rejected anyway.
    std::vector<Creature*> candidates;
    candidates.reserve(hostiles.size());
    for (Unit* u : hostiles)
    {
        Creature* c = u->ToCreature();
        if (!c || !c->IsAlive() || !c->IsInWorld())
            continue;
        if (c->GetMapId() != leader->GetMapId() || c->GetInstanceId() != leader->GetInstanceId())
            continue;
        if (state.traversalStuckCooldowns.count(c->GetGUID()))
            continue;
        candidates.push_back(c);
    }

    if (candidates.empty())
        return nullptr;

    // v0.4.40, direct user observation: pure anchor-distance scoring (below) can reach PAST a
    // genuinely earlier, un-cleared pack to one that merely happens to sit close to the single fixed
    // lookahead point. When a route exists for this map, look it up once here and prefer whichever
    // pack projects EARLIEST along the actual path (ProjectPointOntoRoute), among packs that sit
    // within traversalRouteClearDistance of the path line at all -- a pack well off to the side of
    // the route isn't "next" just because it's close to the path, it falls back to anchor scoring
    // like everything else. The walk cap covers whichever is larger of the scan radius or the
    // lookahead distance, doubled, so route curvature can't cut the search short of what the hostile
    // scan itself already covers.
    RaidLeaderRoute const* route = nullptr;
    float routeProjectionCap = 0.0f;
    if (_config.traversalRouteOrderAwareEnabled && _config.traversalRouteAwareness)
    {
        route = FindRaidLeaderRouteForMap(leader->GetMapId());
        routeProjectionCap = std::max(_config.traversalScanRadius, _config.traversalRouteAnchorLookaheadDistance) * 2.0f;
    }

    float clusterRadiusSq = _config.traversalPackClusterRadius * _config.traversalPackClusterRadius;
    std::vector<bool> visited(candidates.size(), false);
    Creature* bestTarget = nullptr;
    float bestPackScoreSq = std::numeric_limits<float>::max();
    Creature* bestOnPathTarget = nullptr;
    float bestOnPathProgress = std::numeric_limits<float>::max();

    for (size_t i = 0; i < candidates.size(); ++i)
    {
        if (visited[i])
            continue;

        // Flood-fill this candidate's whole pack (transitive mutual-proximity membership).
        std::vector<size_t> packIndices;
        std::vector<size_t> stack;
        stack.push_back(i);
        visited[i] = true;
        while (!stack.empty())
        {
            size_t cur = stack.back();
            stack.pop_back();
            packIndices.push_back(cur);
            for (size_t j = 0; j < candidates.size(); ++j)
            {
                if (visited[j])
                    continue;
                float dx = candidates[cur]->GetPositionX() - candidates[j]->GetPositionX();
                float dy = candidates[cur]->GetPositionY() - candidates[j]->GetPositionY();
                float dz = candidates[cur]->GetPositionZ() - candidates[j]->GetPositionZ();
                if (dx * dx + dy * dy + dz * dz <= clusterRadiusSq)
                {
                    visited[j] = true;
                    stack.push_back(j);
                }
            }
        }

        // Score this pack by its closest member's distance to the anchor; track that closest member
        // as the pull candidate if this pack wins overall.
        Creature* packClosest = nullptr;
        float packClosestDistSq = std::numeric_limits<float>::max();
        for (size_t idx : packIndices)
        {
            float dx = candidates[idx]->GetPositionX() - anchorX;
            float dy = candidates[idx]->GetPositionY() - anchorY;
            float dz = candidates[idx]->GetPositionZ() - anchorZ;
            float distSq = dx * dx + dy * dy + dz * dz;
            if (distSq < packClosestDistSq)
            {
                packClosestDistSq = distSq;
                packClosest = candidates[idx];
            }
        }

        if (packClosest && packClosestDistSq < bestPackScoreSq)
        {
            bestPackScoreSq = packClosestDistSq;
            bestTarget = packClosest;
        }

        // v0.4.40: separately score this same pack by how far along the actual route it sits --
        // whichever of its members projects closest to the path line (bestLateralForPack) sets the
        // pack's path-progress. Only packs within traversalRouteClearDistance of the path compete
        // here at all; a pack that never gets within that distance of any segment along the walk
        // simply never updates bestOnPathProgress, and route-order preference falls back to the
        // anchor-distance winner above.
        if (route && packClosest)
        {
            float bestLateralForPack = std::numeric_limits<float>::max();
            float progressForPack = 0.0f;
            for (size_t idx : packIndices)
            {
                float progress = 0.0f, lateral = 0.0f;
                if (ProjectPointOntoRoute(*route, state.routeNodeIndex, candidates[idx]->GetPositionX(),
                    candidates[idx]->GetPositionY(), candidates[idx]->GetPositionZ(),
                    routeProjectionCap, progress, lateral) && lateral < bestLateralForPack)
                {
                    bestLateralForPack = lateral;
                    progressForPack = progress;
                }
            }

            if (bestLateralForPack <= _config.traversalRouteClearDistance && progressForPack < bestOnPathProgress)
            {
                bestOnPathProgress = progressForPack;
                bestOnPathTarget = packClosest;
            }
        }
    }

    // Route-order winner (earliest along the path, among packs actually near it) takes priority when
    // one was found; otherwise fall back to the anchor-distance winner exactly as v0.4.38 shipped.
    Creature* finalTarget = bestOnPathTarget ? bestOnPathTarget : bestTarget;
    if (!finalTarget || !mainTank->IsValidAttackTarget(finalTarget))
        return nullptr;

    return finalTarget;
}

void RaidLeaderEngine::AdvanceLeaderToMainTank(Player* leader, Player* mainTank) const
{
    // v0.3.3 HOTFIX -- REMOVED. Live-tested 2026-08-29 from the raid entrance: this teleported
    // the human leader through the floor, and running it every out-of-combat tick (the v0.3.2
    // "fix" for the MT yo-yo) made the Main Tank itself appear to warp around. Root cause: a raw
    // NearTeleportTo has no ground-height/collision resolution for the *destination* point -- we
    // offset X/Y a few yards from the Main Tank but reuse the tank's own Z verbatim, which is
    // simply wrong wherever the terrain isn't flat (ramps, stairs, uneven ground -- exactly what
    // a raid entrance usually is). This is a no-op now regardless of
    // RaidLeader.AutonomousFlow.Traversal.AdvanceLeaderToMainTank's config value. Do not
    // reintroduce a teleport-based anchor here without real ground-height validation first (at
    // minimum, checking the destination against Map::GetHeight() before moving anyone) --
    // ideally this becomes a MotionMaster-driven walk instead of a teleport at all.
    (void)leader;
    (void)mainTank;
}

void RaidLeaderEngine::AdvanceMainTankForward(Player* /*leader*/, Player* /*mainTank*/, float /*distance*/) const
{
    // v0.3.3 HOTFIX -- REMOVED for the same reason as AdvanceLeaderToMainTank above. This was
    // the v0.3.2 stop-gap for a no-target stall (RAIDLEADERTESTFINDINGS.md problem 2/3); it had
    // the identical blind-teleport-along-facing flaw and is implicated in the same
    // fall-through-floor/warp report. No-op now regardless of
    // RaidLeader.AutonomousFlow.Traversal.NoTargetAdvanceAfter's config value -- that config
    // currently does nothing. The no-target case still logs (see TickAutonomousTraversal below);
    // it just no longer tries to move anyone. Needs a real, ground-validated implementation (or
    // authored route nodes, the actual fix for problem 3) before any movement logic returns here.
}

bool RaidLeaderEngine::NudgeMainTankTowardRouteNode(Player* leader, Player* mainTank, RaidLeaderState& state, RaidLeaderRouteNode const& node, bool forceReissue) const
{
    // v0.3.6: this is the real replacement for the function above. Two things make it safe where
    // the removed one wasn't:
    //   1. MotionMaster::MovePoint (generatePath=true by default) is real navmesh-aware pathing,
    //      not a raw position write -- it cannot put anyone through the floor the way
    //      NearTeleportTo did, because it routes around/over terrain instead of ignoring it.
    //   2. It only ever targets the Main Tank -- a bot, never the human leader's own live client.
    //      A live player's movement is client-authoritative; forcing it server-side is its own can
    //      of worms this project isn't opening. Bots have no real client, so server-driven
    //      MotionMaster movement is exactly how Playerbots moves them for everything else already.
    // Caller only invokes this from the no-target stall branch (mainTank otherwise idle), the same
    // rare trigger the old AdvanceMainTankForward used.
    if (!leader || !mainTank)
        return false;

    float targetX = node.x;
    float targetY = node.y;
    float targetZ = node.z;

    // v0.4 PHASE 1 (2026-08-30, WOWRAIDLEADERDESIGN.md section 9a): the v0.3.7 leader-distance
    // clamp that used to sit here is REMOVED. It was solving a real problem (a route node far
    // ahead of the raid fighting Playerbots' own follow-the-master pull, and a tank that reached a
    // distant node ending up scanning/pulling alone) but it introduced a worse one: nothing in this
    // module ever advances the point it clamped against. AdvanceLeaderToMainTank has been a
    // documented no-op since v0.3.3 (a raw teleport there dropped the human leader through the
    // floor), so the clamp's reference point -- the leader's live position -- never moves once
    // combat quiets down. Live-tested 2026-08-30: with the clamp active the Main Tank got nudged to
    // the exact same point (leader position + 30yd toward the node) sixteen retries in a row and
    // never advanced past route index 2, because the real node was ~109 yards from a leader who
    // never moved. That is a permanent deadlock on any route leg longer than the clamp, not a
    // recoverable retry.
    //
    // Removing it is safe because pull ACCEPTANCE never depended on this distance anyway --
    // IssueMainTankPull has no leader-distance check of its own; it only asks Playerbots' own
    // "pull my target" to decide. The clamp only ever gated how far the tank could be NUDGED while
    // travelling with nothing nearby to fight, which carries no combat risk by itself. The Main
    // Tank now paths the full, unclamped distance to the authored route node every time -- see
    // section 9a for the follow-up decision on how the rest of the raid keeps up (still open,
    // deliberately not decided here). traversalRouteNudgeMaxLeaderDistance stays in
    // RaidLeaderState/config, unused by this function, in case a future option needs a leader-
    // distance figure for something else (e.g. a follow-mechanism safety bound) -- see the field's
    // own comment in RaidLeaderEngine.h.

    // v0.3.11 LIVE-TEST FIX (2026-08-29): confirmed from real AzerothCore engine source
    // (MotionMaster::Mutate, src/server/game/Movement/MotionMaster.cpp) that MovePoint always
    // destroys the currently-running path and starts a brand new one -- there is no "already
    // heading there, leave it alone" check at the engine level. This function used to call it
    // unconditionally every retry (RetryMs, 2s default), which meant the Main Tank could never
    // complete an uninterrupted walk to anything more than ~2s away: it kept getting reset mid-path
    // before it could arrive, forever, regardless of how close or reachable the target actually
    // was. This is exactly what Playerbots' own MovementAction::MoveTo guards against with
    // IsDuplicateMove/IsWaitingForLastMove around this same underlying call -- mirror that idiom
    // instead of re-issuing blindly: skip the MovePoint call when the target hasn't materially
    // moved AND the tank is still actively walking (it already has a live path to this point, so
    // interrupting it can only set it back). Only recommand when the target has genuinely changed
    // (the leader moved, unlocking a new clamp point) or the tank has stopped without arriving
    // (blocked on geometry, or simply arrived and gone idle waiting for the next scan).
    const float kNudgeTargetEpsilon = 1.5f; // yards; well under an arrival radius, just avoids float noise
    bool sameTarget = state.traversalLastNudgeValid &&
        std::fabs(targetX - state.traversalLastNudgeX) < kNudgeTargetEpsilon &&
        std::fabs(targetY - state.traversalLastNudgeY) < kNudgeTargetEpsilon &&
        std::fabs(targetZ - state.traversalLastNudgeZ) < kNudgeTargetEpsilon;
    if (sameTarget && mainTank->isMoving() && !forceReissue)
        return false; // Already in flight toward this exact point -- let the existing path finish.

    // v0.4.15: MotionMaster can remain in a moving state even when the tank has made no useful
    // route progress (live MC: 74 consecutive no-target scans after Magmadar). The caller may
    // force a fresh MovePoint after a bounded no-progress streak. This is deliberately NOT done
    // every RetryMs: ordinary in-flight paths still get the v0.3.11 dedup protection above.

    mainTank->GetMotionMaster()->MovePoint(node.index, targetX, targetY, targetZ);
    state.traversalLastNudgeValid = true;
    state.traversalLastNudgeX = targetX;
    state.traversalLastNudgeY = targetY;
    state.traversalLastNudgeZ = targetZ;
    return true;
}

void RaidLeaderEngine::RecordTraversalTrailPoint(Player* leader, Player* mainTank, RaidLeaderState& state) const
{
    if (!mainTank)
        return;

    float const x = mainTank->GetPositionX();
    float const y = mainTank->GetPositionY();
    float const z = mainTank->GetPositionZ();

    if (!state.traversalTrail.empty())
    {
        RaidLeaderTrailPoint const& last = state.traversalTrail.back();
        float const dx = x - last.x;
        float const dy = y - last.y;
        float const dz = z - last.z;
        float const distSq = dx * dx + dy * dy + dz * dz;
        float const spacing = _config.traversalTrailSpacing;
        if (distSq < spacing * spacing)
            return;  // hasn't moved far enough since the last recorded point yet
    }

    if (state.traversalTrail.size() >= _config.traversalTrailMaxPoints)
        state.traversalTrail.pop_front();

    state.traversalTrail.push_back(RaidLeaderTrailPoint{x, y, z});

    // v0.4.6 (debug handoff request): every recorded point is a candidate for follower-glide to
    // chase later, so when a follower ends up gliding toward the leader's own position, this is
    // the log to check WHEN and under WHAT state that point was written. Gated behind
    // RaidLeader.Debug -- this fires on every recorded point, potentially every tick during travel.
    if (_config.debug && leader)
    {
        float const distFromLeader = mainTank->GetDistance(leader);
        bool const followSuppressed = state.traversalFollowSuppressedGuid == mainTank->GetGUID();
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderTrail] tank={} point=({:.1f},{:.1f},{:.1f}) distanceFromLeader={:.1f} "
            "routeIndex={} followSuppressed={}",
            mainTank->GetName(), x, y, z, distFromLeader, state.routeNodeIndex,
            followSuppressed ? "true" : "false");
    }
}

bool RaidLeaderEngine::GetTrailPointAtLag(RaidLeaderState const& state, Player* mainTank, float lag,
    float& outX, float& outY, float& outZ) const
{
    if (!mainTank || state.traversalTrail.empty())
        return false;

    // Walk backward from the tank's LIVE position through the trail (newest point first, since
    // push_back appends the newest at the back), accumulating real 3D distance between consecutive
    // points, until the accumulated distance reaches `lag`. No interpolation between points --
    // trail points are only ~traversalTrailSpacing yards apart, so snapping to the nearest one is
    // close enough for a follower glide target (unlike the tank's own route-node arrival, nothing
    // here needs yard-precise accuracy).
    float prevX = mainTank->GetPositionX();
    float prevY = mainTank->GetPositionY();
    float prevZ = mainTank->GetPositionZ();
    float accumulated = 0.0f;

    // v0.4.35 (user idea: "loop the logic to the last cord rather than a further one away so the
    // positioning wont get mixed up"): a Main Tank HANDOFF (the flagged Main Tank dies, a different
    // bot takes over -- see traversalActiveMainTankGuid) does NOT clear traversalTrail (confirmed by
    // reading ResetTraversalState and the handoff branch in TickAutonomousTraversal directly -- it
    // only resets the tank-identity bookkeeping, not the trail deque). RecordTraversalTrailPoint
    // still appends the NEW tank's live position as the newest trail point every tick regardless, so
    // the trail can end up with one single-step discontinuity: the new tank's freshly recorded spot,
    // immediately followed (walking backward) by the OLD tank's last recorded spot from wherever it
    // died. A normal recorded step is ~traversalTrailSpacing yards; a step several times larger than
    // that is this discontinuity, not real tank movement. Without this guard, one such jump could by
    // itself satisfy or blow past `lag` in a single step and hand back a stale point from the OLD
    // tank's path -- sending followers to glide toward a dead bot's last position instead of the
    // live tank. Fix: stop the loop at the last point reached before any oversized jump (the most
    // recent point that's still genuinely continuous with the tank's live position) instead of
    // continuing further into a trail segment that may belong to a different tank entirely.
    float const maxContinuousStep = std::max(_config.traversalTrailSpacing * 3.0f, 15.0f);
    bool haveStepped = false;

    for (auto it = state.traversalTrail.rbegin(); it != state.traversalTrail.rend(); ++it)
    {
        float const dx = it->x - prevX;
        float const dy = it->y - prevY;
        float const dz = it->z - prevZ;
        float const step = std::sqrt(dx * dx + dy * dy + dz * dz);

        if (haveStepped && step > maxContinuousStep)
        {
            // Discontinuity found -- stop here and hand back the last continuous point (prev),
            // rather than looping further into what's likely a different tank's stale trail.
            outX = prevX;
            outY = prevY;
            outZ = prevZ;
            return true;
        }

        accumulated += step;
        haveStepped = true;

        if (accumulated >= lag)
        {
            outX = it->x;
            outY = it->y;
            outZ = it->z;
            return true;
        }

        prevX = it->x;
        prevY = it->y;
        prevZ = it->z;
    }

    // Trail is shorter than the full lag distance (and no discontinuity was hit) -- hand back the
    // oldest point we have (still meaningfully behind the tank) rather than nothing at all.
    RaidLeaderTrailPoint const& oldest = state.traversalTrail.front();
    outX = oldest.x;
    outY = oldest.y;
    outZ = oldest.z;
    return true;
}

void RaidLeaderEngine::ClampFollowerTargetToWalkedLevel(RaidLeaderState const& state, Player* follower,
    float& targetX, float& targetY, float& targetZ) const
{
    if (!follower || std::fabs(targetZ - follower->GetPositionZ()) <= 3.5f)
        return;

    // Newest-to-oldest is important: pick the furthest-forward point the tank genuinely walked on
    // the follower's current stair level, not the oldest point behind the raid.
    for (auto it = state.traversalTrail.rbegin(); it != state.traversalTrail.rend(); ++it)
    {
        if (std::fabs(it->z - follower->GetPositionZ()) > 3.5f)
            continue;
        targetX = it->x;
        targetY = it->y;
        targetZ = it->z;
        return;
    }
}

void RaidLeaderEngine::TickTraversalFollowerGlide(Player* leader, RaidLeaderState& state, Player* mainTank) const
{
    if (!_config.traversalFollowerGlideEnabled || !leader || !mainTank)
        return;

    Group* group = leader->GetGroup();
    if (!group)
        return;

    float lagX = 0.0f, lagY = 0.0f, lagZ = 0.0f;
    if (!GetTrailPointAtLag(state, mainTank, _config.traversalFollowerGlideLagDistance, lagX, lagY, lagZ))
        return; // Main Tank hasn't recorded any ground yet -- nothing to glide toward

    // Bots this tick issued or maintained a glide nudge for. Compared against
    // traversalFollowerFollowSuppressed at the end so anyone who drops out (arrived, died, entered
    // combat, left the group/map) gets its normal follow behavior back instead of staying stranded.
    std::set<ObjectGuid> gliding;
    const float kFollowerNudgeEpsilon = 1.5f; // yards; same tolerance as the Main Tank's own nudge dedup

    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == leader || member == mainTank || !member->IsAlive() ||
            member->GetMapId() != leader->GetMapId() || member->GetInstanceId() != leader->GetInstanceId() ||
            member->IsInCombat())
            continue;

        // Never a real human client -- only bots this module already manages elsewhere get moved.
        PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(member);
        if (!ai)
            continue;

        // v0.4.11: acquire movement ownership BEFORE arrival/stay checks. Once a bot participates
        // in autonomous raid traversal, native Playerbots non-combat +follow must stay OFF for the
        // session. Otherwise an "arrived" follower immediately reacquires the human master and can
        // walk backwards while the MT/trail continue forwards.
        if (state.traversalFollowerFollowSuppressed.insert(member->GetGUID()).second)
            ai->ChangeStrategy("-follow", BOT_STATE_NON_COMBAT);

        // v0.4 PHASE 2 HOTFIX 3 (2026-08-30, live-test finding): "I attempted stay command in raid
        // chat and it worked but then they all came back to me." Root cause: this loop was issuing
        // a raw MotionMaster::MovePoint every tick for every non-arrived, non-combat follower with
        // no regard for whether that bot was under a manual override -- unlike Playerbots' own
        // FollowAction::isUseful(), which checks HasStrategy("stay", ...) before ever moving a bot
        // (StayStrategy.cpp / PlayerbotAI.cpp). A player-issued "stay" toggles this same real,
        // pre-existing "stay" strategy; our glide code just never looked before overriding it.
        // Respect it here: leave the bot alone entirely (no MovePoint, no nudge-target bookkeeping),
        // but still mark it "gliding" for this tick's suppression cleanup below -- if glide had
        // already suppressed this bot's "follow" strategy before the stay command was issued,
        // restoring "+follow" now would immediately fight the stay the same way our own movement
        // was, just through a different mechanism. Only combat-state "stay" matters for the
        // COMBAT-state equivalent gap noted in TickAutonomousTraversal's own combat block above --
        // this loop already excludes combat-state bots via the IsInCombat() check further up.
        if (ai->HasStrategy("stay", BOT_STATE_NON_COMBAT))
        {
            gliding.insert(member->GetGUID());
            continue;
        }

        float targetX = lagX, targetY = lagY, targetZ = lagZ;
        ClampFollowerTargetToWalkedLevel(state, member, targetX, targetY, targetZ);

        if (member->GetDistance(targetX, targetY, targetZ) <= _config.traversalFollowerGlideArrivalRadius)
            continue; // already close enough; keep native follow suppressed while Raid Leader owns travel

        auto lastIt = state.traversalFollowerLastNudge.find(member->GetGUID());
        bool const sameTarget = lastIt != state.traversalFollowerLastNudge.end() &&
            std::fabs(targetX - lastIt->second.x) < kFollowerNudgeEpsilon &&
            std::fabs(targetY - lastIt->second.y) < kFollowerNudgeEpsilon &&
            std::fabs(targetZ - lastIt->second.z) < kFollowerNudgeEpsilon;

        gliding.insert(member->GetGUID());
        if (sameTarget && member->isMoving())
            continue; // already in flight toward this exact point -- don't reset the in-progress path

        member->GetMotionMaster()->MovePoint(0, targetX, targetY, targetZ);
        state.traversalFollowerLastNudge[member->GetGUID()] = RaidLeaderTrailPoint{targetX, targetY, targetZ};
    }

    // v0.4.11 MOVEMENT OWNERSHIP: deliberately do NOT restore +follow merely because a follower
    // arrived, entered combat, died, or temporarily dropped out of this tick's glide set. Native
    // follow points at the human master and is therefore an invalid traversal fallback while
    // Raid Leader owns autonomous movement. Suppressed GUIDs remain tracked until the genuine
    // session-release path calls RestoreAllFollowerGlideFollow().

    // Debug-gated: this runs every out-of-combat tick for every follower, so an unconditional log
    // line here would spam Server.log in a 40-man raid exactly like the "don't spam identical
    // status every 500ms" rule this module otherwise follows. Only meaningful with
    // RaidLeader.Debug = 1 for tuning traversalFollowerGlideLagDistance/ArrivalRadius.
    if (_config.debug)
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderTraverse] follower-glide: {} bot(s) gliding, target=({:.1f},{:.1f},{:.1f})",
            gliding.size(), lagX, lagY, lagZ);
}

void RaidLeaderEngine::RestoreAllFollowerGlideFollow(RaidLeaderState& state) const
{
    for (ObjectGuid const& guid : state.traversalFollowerFollowSuppressed)
    {
        if (Player* bot = ObjectAccessor::FindConnectedPlayer(guid))
            if (PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(bot))
                ai->ChangeStrategy("+follow", BOT_STATE_NON_COMBAT);
    }
    state.traversalFollowerFollowSuppressed.clear();
}

void RaidLeaderEngine::RestoreCombatFollowerGlideFollow(RaidLeaderState& state) const
{
    // v0.4.11 MOVEMENT OWNERSHIP: intentionally a no-op during autonomous traversal.
    // BOT_STATE_NON_COMBAT follow does not need to be enabled for Playerbots combat AI to fight,
    // chase, heal or position. Re-enabling it while a bot is in combat simply arms a delayed
    // return-to-human command that takes effect as soon as combat ends. Keep ownership suppressed;
    // RestoreAllFollowerGlideFollow() is the single session-release path.
    (void)state;
}

void RaidLeaderEngine::DragMainTankTowardLeader(Player* leader, Player* mainTank, float distance) const
{
    // v0.3.7 (user request, live-tested 2026-08-29): "not all the way though, just after grab
    // target move back a little". Called once, right after a trash pull is accepted -- retreats
    // the Main Tank partway toward the leader's CURRENT position so the pulled pack gets dragged
    // closer to the rest of the raid before the fight settles in. Deliberately one-shot: this is
    // not meant to hold or control tank positioning through the whole fight, just nudge where it
    // starts. Playerbots' own combat AI takes back over as soon as it actually starts fighting
    // (chase/melee-range logic runs every combat AI tick), same "infrequent, not continuous" spirit
    // as NudgeMainTankTowardRouteNode -- this just doesn't fight it for the rest of the pull.
    if (!leader || !mainTank || distance <= 0.0f)
        return;

    float dx = leader->GetPositionX() - mainTank->GetPositionX();
    float dy = leader->GetPositionY() - mainTank->GetPositionY();
    float dz = leader->GetPositionZ() - mainTank->GetPositionZ();
    float fullDistSq = dx * dx + dy * dy;
    if (fullDistSq <= distance * distance)
        return; // Already closer to the leader than the drag-back distance -- nothing to do.

    float fullDist = std::sqrt(fullDistSq);
    float scale = distance / fullDist;

    // Both endpoints (the tank's own live position and the leader's) are real, current positions,
    // unlike the route-node case above -- interpolating Z between them for this short a hop is
    // safe and doesn't need a separate ground-height lookup.
    float targetX = mainTank->GetPositionX() + dx * scale;
    float targetY = mainTank->GetPositionY() + dy * scale;
    float targetZ = mainTank->GetPositionZ() + dz * scale;

    mainTank->GetMotionMaster()->MovePoint(0, targetX, targetY, targetZ);

    LOG_INFO("module.wowprogression.raidleader",
        "[RaidLeaderTraverse] state=pull-dragback tank={} distance={:.1f} target=({:.2f},{:.2f},{:.2f})",
        mainTank->GetName(), distance, targetX, targetY, targetZ);
}

bool RaidLeaderEngine::RetreatMainTankAlongTrail(Player* mainTank, RaidLeaderState const& state, float distance) const
{
    if (!mainTank || distance <= 0.0f)
        return false;

    float x = 0.0f, y = 0.0f, z = 0.0f;
    if (!GetTrailPointAtLag(state, mainTank, distance, x, y, z))
        return false;

    mainTank->GetMotionMaster()->MovePoint(0, x, y, z);
    return true;
}

void RaidLeaderEngine::SetMainTankFollowSuppressed(Player* mainTank, RaidLeaderState& state, bool suppress) const
{
    // v0.3.10 (live-tested 2026-08-29): "follow" is a real Playerbots NonCombatStrategy
    // (FollowMasterStrategy.cpp) whose FollowAction re-evaluates every AI tick -- Playerbots'
    // own isUseful() check fires whenever the bot is farther than formation->GetMaxDistance()
    // from its master (FollowActions.cpp), which is what kept overriding the v0.3.6/v0.3.7 route
    // nudge and made the Main Tank visibly snap back toward the leader ("looping"). The user
    // confirmed a whisper toggle ("co +move from group") did NOT stop it -- that command syntax
    // only reaches BOT_STATE_COMBAT strategies in this module's own usage elsewhere. The real,
    // confirmed-from-source fix: PlayerbotAI::ChangeStrategy("-follow"/"+follow",
    // BOT_STATE_NON_COMBAT) is the exact same call Playerbots itself uses internally (PlayerbotAI.cpp,
    // where a bot first adopts a master) -- a public API this module already calls directly for
    // DoSpecificAction("pull my target", ...), not a whisper simulation.
    if (suppress)
    {
        if (!mainTank)
            return;
        if (state.traversalFollowSuppressedGuid == mainTank->GetGUID())
        {
            // ResetStrategies can rebuild either strategy while the same tank remains elected.
            // Reassert only if one actually came back; otherwise this remains a cheap no-op.
            if (PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(mainTank))
            {
                if (ai->HasStrategy("follow", BOT_STATE_NON_COMBAT))
                    ai->ChangeStrategy("-follow", BOT_STATE_NON_COMBAT);
                if (ai->HasStrategy("pull back", BOT_STATE_COMBAT))
                    ai->ChangeStrategy("-pull back", BOT_STATE_COMBAT);
            }
            return;
        }

        // v0.4.11: autonomous movement ownership must not leak back to the human master during a
        // Main Tank handoff. The old tank is now just another raid follower, so KEEP its native
        // non-combat follow suppressed and transfer its GUID into the follower suppression set.
        // RestoreAllFollowerGlideFollow() will release it only when traversal ownership genuinely
        // ends. Restoring +follow here created a small but real return-to-player window on every
        // tank handoff.
        if (!state.traversalFollowSuppressedGuid.IsEmpty())
        {
            // The old tank is no longer Raid Leader's puller, so return its native pull behavior.
            // Its ordinary follow remains suppressed with the rest of the travelling formation.
            if (Player* oldTank = ObjectAccessor::FindConnectedPlayer(state.traversalFollowSuppressedGuid))
                if (PlayerbotAI* oldAI = PlayerbotsMgr::instance().GetPlayerbotAI(oldTank))
                    oldAI->ChangeStrategy("+pull back", BOT_STATE_COMBAT);
            state.traversalFollowerFollowSuppressed.insert(state.traversalFollowSuppressedGuid);
            state.traversalFollowSuppressedGuid = ObjectGuid::Empty;
        }

        PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(mainTank);
        if (!ai)
            return;

        ai->ChangeStrategy("-follow", BOT_STATE_NON_COMBAT);
        // PullRequestAction records the tank's position before the ranged pull. PullBackStrategy
        // then orders ReturnToPullPositionAction as soon as the target enters combat, producing
        // the observed fixed-distance retreat/yo-yo. During tank-led traversal that saved point
        // has no tactical authority: Raid Leader owns travel until combat, then Playerbots owns
        // combat at the engaged pack. Keep the pull itself, suppress only its automatic return.
        ai->ChangeStrategy("-pull back", BOT_STATE_COMBAT);
        state.traversalFollowSuppressedGuid = mainTank->GetGUID();
        LOG_INFO("module.wowprogression.raidleader", "[RaidLeaderTraverse] state=travel-strategies-suppressed "
            "follow=true pullBack=true tank={}",
            mainTank->GetName());
    }
    else
    {
        if (state.traversalFollowSuppressedGuid.IsEmpty())
            return;

        if (Player* bot = ObjectAccessor::FindConnectedPlayer(state.traversalFollowSuppressedGuid))
        {
            if (PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(bot))
            {
                ai->ChangeStrategy("+follow", BOT_STATE_NON_COMBAT);
                ai->ChangeStrategy("+pull back", BOT_STATE_COMBAT);
            }
            LOG_INFO("module.wowprogression.raidleader", "[RaidLeaderTraverse] state=travel-strategies-restored "
                "follow=true pullBack=true tank={}",
                bot->GetName());
        }
        state.traversalFollowSuppressedGuid = ObjectGuid::Empty;
    }
}

void RaidLeaderEngine::SetRaidStayForMainTankDown(Player* leader, RaidLeaderState& state, bool apply) const
{
    // v0.4.8: reuses the exact same real Playerbots "stay" NonCombatStrategy a player's own raid
    // chat "stay" command already toggles (confirmed real from source, see the v0.4 PHASE 2
    // HOTFIX 3 comment on TickTraversalFollowerGlide) -- not a whisper simulation, and not a new
    // mechanism. Applied to the whole raid at once rather than tracking individual GUIDs like
    // SetMainTankFollowSuppressed does for the single Main Tank, since this is a blanket hold, not
    // a per-bot handoff-sensitive state.
    if (!leader)
        return;
    Group* group = leader->GetGroup();
    if (!group)
        return;

    for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == leader)
            continue; // never touches a real human client -- only bots this module already manages

        PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(member);
        if (!ai)
            continue;

        if (apply)
        {
            // Leave a dead bot to mod-playerbots' own revive path and a mid-fight bot to combat AI
            // -- this hold is only meant to stop an idle bot from wandering off while the raid
            // waits, not to interrupt either of those.
            if (!member->IsAlive() || member->IsInCombat())
                continue;
            ai->ChangeStrategy("+stay", BOT_STATE_NON_COMBAT);
        }
        else
        {
            // Unconditional on clear: harmless no-op for anyone that was skipped above (never had
            // +stay applied), and matches RestoreAllFollowerGlideFollow's own "just restore
            // everyone, don't try to remember who actually needed it" simplicity.
            ai->ChangeStrategy("-stay", BOT_STATE_NON_COMBAT);
        }
    }

    state.traversalMainTankDownStayApplied = apply;
    LOG_INFO("module.wowprogression.raidleader", "[RaidLeaderTraverse] state=raid-hold apply={} leader={}",
        apply, leader->GetName());
}

void RaidLeaderEngine::TickRouteProgress(Player* leader, RaidLeaderState& state, Player* mainTank) const
{
    if (!_config.traversalRouteAwareness || !leader || !mainTank)
        return;

    RaidLeaderRoute const* route = FindRaidLeaderRouteForMap(leader->GetMapId());
    if (!route || route->nodes.empty())
        return;

    if (state.routeNodeIndex >= route->nodes.size())
        state.routeNodeIndex = static_cast<uint32>(route->nodes.size() - 1);

    RaidLeaderRaidFlowProfile const* flow = FindRaidLeaderRaidFlow(leader->GetMapId());
    RaidLeaderSubGoal const* expectedBossSubGoal = nullptr;
    if (flow && state.flow.expectedEncounterIndex < static_cast<uint32>(flow->encounters.size()))
    {
        RaidLeaderEncounterStep const& expectedEncounter =
            flow->encounters[state.flow.expectedEncounterIndex];
        if (!IsEncounterDoneInInstance(leader, expectedEncounter))
        {
            for (RaidLeaderSubGoal const& subGoal : flow->subGoals)
            {
                if (subGoal.type == RaidLeaderSubGoalType::Boss &&
                    subGoal.encounterProfileKey == expectedEncounter.profileKey)
                {
                    expectedBossSubGoal = &subGoal;
                    break;
                }
            }
        }
    }

    // A combat chase can carry the tank physically close to much later breadcrumbs. The route
    // cursor may reconcile forward for ordinary travel, but never beyond the unresolved encounter
    // that the flow expects. This is also a self-repair for a cursor already found beyond its gate.
    uint32 constrainedRouteNodeIndex = expectedBossSubGoal
        ? ConstrainRaidLeaderRouteCursorToBossGate(state.routeNodeIndex,
            expectedBossSubGoal->routeStartNode, expectedBossSubGoal->routeEndNode, true)
        : state.routeNodeIndex;
    if (constrainedRouteNodeIndex != state.routeNodeIndex)
    {
        uint32 oldIndex = state.routeNodeIndex;
        state.routeNodeIndex = constrainedRouteNodeIndex;
        state.traversalLastNudgeValid = false;
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderRouteProgress] key={} state=boss-gate-repair oldIndex={} newIndex={} "
            "encounter={} tank={} map={} instance={}",
            route->key, oldIndex, state.routeNodeIndex, expectedBossSubGoal->encounterProfileKey,
            mainTank->GetName(), leader->GetMapId(), leader->GetInstanceId());
    }

    // Combat movement can carry the Main Tank past several dense breadcrumbs while sequential
    // arrival checks miss every one. If the current cursor is grossly behind, reconcile to a much
    // closer point ahead on the same authored route. Without this, the next no-LOS cautious step
    // points backward at the stale node and fights forward target selection in a visible loop.
    if (_config.simplifiedV05)
    {
        RaidLeaderRouteNode const& current = route->nodes[state.routeNodeIndex];
        float currentDistance = mainTank->GetDistance(current.x, current.y, current.z);
        if (currentDistance > 60.0f)
        {
            uint32 bestIndex = state.routeNodeIndex;
            float bestDistance = currentDistance;
            uint32 endIndex = std::min<uint32>(static_cast<uint32>(route->nodes.size()),
                state.routeNodeIndex + 80);
            if (expectedBossSubGoal)
                endIndex = ConstrainRaidLeaderRouteSearchToBossGate(state.routeNodeIndex,
                    endIndex, expectedBossSubGoal->routeEndNode, true);
            for (uint32 index = state.routeNodeIndex + 1; index < endIndex; ++index)
            {
                RaidLeaderRouteNode const& candidate = route->nodes[index];
                float distance = mainTank->GetDistance(candidate.x, candidate.y, candidate.z);
                if (distance < bestDistance)
                {
                    bestDistance = distance;
                    bestIndex = index;
                }
            }

            if (bestIndex > state.routeNodeIndex && bestDistance <= 45.0f &&
                currentDistance - bestDistance >= 40.0f)
            {
                LOG_INFO("module.wowprogression.raidleader",
                    "[RaidLeaderRouteProgress] key={} state=reconcile oldIndex={} newIndex={} "
                    "oldDistance={:.1f} newDistance={:.1f} tank={} map={} instance={}",
                    route->key, state.routeNodeIndex, bestIndex, currentDistance, bestDistance,
                    mainTank->GetName(), leader->GetMapId(), leader->GetInstanceId());
                state.routeNodeIndex = bestIndex;
                state.traversalLastNudgeValid = false;
            }
        }
    }

    RaidLeaderRouteNode const& node = route->nodes[state.routeNodeIndex];
    bool isLastNode = node.nextIndex == state.routeNodeIndex;

    RaidLeaderSubGoal const* activeSubGoal = nullptr;
    if (flow)
    {
        for (uint32 index = 0; index < static_cast<uint32>(flow->subGoals.size()); ++index)
        {
            RaidLeaderSubGoal const& subGoal = flow->subGoals[index];
            if (state.routeNodeIndex < subGoal.routeStartNode || state.routeNodeIndex > subGoal.routeEndNode)
                continue;
            activeSubGoal = &subGoal;
            if (state.activeSubGoalIndex != index)
            {
                state.activeSubGoalIndex = index;
                Tell(leader, "Sub-goal " + std::to_string(index + 1) + "/" +
                    std::to_string(flow->subGoals.size()) + ": " + subGoal.label + ".");
                LOG_INFO("module.wowprogression.raidleader",
                    "[RaidLeaderSubGoal] raidKey={} index={} key={} type={} route={}..{}",
                    flow->key, index, subGoal.key,
                    subGoal.type == RaidLeaderSubGoalType::Area ? "area" : "boss",
                    subGoal.routeStartNode, subGoal.routeEndNode);
            }
            break;
        }
    }

    float distance = mainTank->GetDistance(node.x, node.y, node.z);
    if (distance > node.arrivalRadius)
        return;

    // A Formation mark means the raid, not merely the Main Tank, reached the point. This turns the
    // authoring word into an actual hold/gather gate before the following pull or interaction.
    if (node.type == RaidLeaderRouteNodeType::Formation &&
        !TickTraversalFormation(leader, state, mainTank))
        return;

    // Boss markers are semantic encounter gates. A moving patrol entering this coordinate is not
    // completion, and neither stationary nor moving bosses may advance from proximity alone.
    if (node.type == RaidLeaderRouteNodeType::Boss ||
        node.type == RaidLeaderRouteNodeType::MovingBoss)
        return;

    // Boss breadcrumbs are encounter gates, not ordinary waypoints. Reaching one may stage and
    // discover the boss, but physical proximity alone can never authorize the route beyond it.
    if (activeSubGoal && expectedBossSubGoal == activeSubGoal)
        return;

    if (isLastNode)
    {
        if (!state.routeAnnouncedComplete)
        {
            state.routeAnnouncedComplete = true;
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderRouteProgress] key={} state=complete finalIndex={} tank={} map={} instance={}",
                route->key, state.routeNodeIndex, mainTank->GetName(), leader->GetMapId(), leader->GetInstanceId());
        }
        return;
    }

    LOG_INFO("module.wowprogression.raidleader",
        "[RaidLeaderRouteProgress] key={} index={} type={} label={} tank={} distance={:.1f} next={}",
        route->key, state.routeNodeIndex, RaidLeaderRouteNodeTypeName(node.type),
        node.label.empty() ? "-" : node.label, mainTank->GetName(), distance, node.nextIndex);

    // Meaningful waypoints get an in-chat call-out; plain MOVE breadcrumbs stay log-only so
    // walking a 30+ point route doesn't spam chat every few seconds.
    if (node.type != RaidLeaderRouteNodeType::Move)
        Tell(leader, "Route " + route->key + ": reached " +
            std::string(RaidLeaderRouteNodeTypeName(node.type)) +
            (node.label.empty() ? "" : (" '" + node.label + "'")) + ".");

    state.routeNodeIndex = node.nextIndex;
    state.traversalStallRouteIndex = 0xFFFFFFFFu;
    state.traversalStallBestDistance = 0.0f;
    state.traversalStallLastProgressStreak = 0;
    state.traversalProgressSampleValid = false;
    state.traversalProgressSampleX = 0.0f;
    state.traversalProgressSampleY = 0.0f;
    state.traversalProgressSampleZ = 0.0f;
    state.traversalProgressRouteIndex = 0xFFFFFFFFu;
    state.traversalProgressStalledMs = 0;
    // v0.4.15: reaching a route node is real forward progress. Reset the empty-scan watchdog so
    // a healthy long traversal cannot inherit stale no-target retries from the previous node.
    state.traversalNoTargetStreak = 0;
}

void RaidLeaderEngine::ResetTraversalState(Player* leader, RaidLeaderState& state, bool holdInPlace) const
{
    RestoreScriptedControllerCombatControl(state);
    state.traversalTargetGuid = ObjectGuid::Empty;
    state.traversalElapsedMs = 0;
    state.traversalTargetLockedAtMs = 0;
    state.traversalSafeApproachTargetGuid = ObjectGuid::Empty;
    state.traversalSafeApproachAttempts = 0;
    state.traversalQuietMs = 0;
    state.traversalRetryMs = 0;
    state.traversalPullFailures = 0;
    state.traversalCombatSeen = false;
    state.traversalNoTargetStreak = 0;
    state.traversalStallRouteIndex = 0xFFFFFFFFu;
    state.traversalStallBestDistance = 0.0f;
    state.traversalStallLastProgressStreak = 0;
    state.traversalProgressSampleValid = false;
    state.traversalProgressSampleX = 0.0f;
    state.traversalProgressSampleY = 0.0f;
    state.traversalProgressSampleZ = 0.0f;
    state.traversalProgressRouteIndex = 0xFFFFFFFFu;
    state.traversalProgressStalledMs = 0;
    // v0.4.36: same discipline -- a fresh session should never inherit an armed force-through flag
    // or a mid-window volatility observation from a previous run.
    state.traversalStallForceThrough = false;
    state.traversalTargetVolatilityGuid = ObjectGuid::Empty;
    state.traversalTargetVolatilityLastX = 0.0f;
    state.traversalTargetVolatilityLastY = 0.0f;
    state.traversalTargetVolatilityLastZ = 0.0f;
    state.traversalTargetVolatilityHoldMs = 0;
    state.traversalTargetVolatilityNotified = false;
    // v0.4.5: clear both notification flags and the recovery-pacing clock too, same "a fresh
    // session should never inherit stale bookkeeping from a previous one" discipline as the rest of
    // this reset -- otherwise a new GO right after a pause could start already believing it had
    // notified the leader, or skip the pacing floor because the clock was left mid-count.
    state.traversalNoMainTankNotified = false;
    state.traversalRecoveryElapsedMs = 0;
    state.traversalRecoveryNotified = false;
    // v0.4.6: clear stuck-target cooldowns too -- a fresh session should never start out with a
    // target excluded because of a previous run's timeout.
    state.traversalStuckCooldowns.clear();
    // v0.3.11: clear the last-commanded nudge target too, so a fresh traversal session never
    // treats a stale target from a previous run/pause as "already in flight" and skips its first
    // real nudge.
    state.traversalLastNudgeValid = false;
    // v0.4 PHASE 2: clear the recorded trail too -- a fresh traversal session (new GO, post-wipe
    // recovery, etc.) should never hand followers a stale trail from wherever a previous run's Main
    // Tank happened to walk. Recording starts clean from wherever the (possibly new) Main Tank is
    // the first time RecordTraversalTrailPoint runs after this.
    state.traversalTrail.clear();
    // v0.4 PHASE 2 PART 2: clear per-bot nudge memory too -- a fresh traversal session should never
    // treat a stale nudge target as "already in flight" for a bot that hasn't moved yet this
    // session. Whether followers' suppressed "follow" itself is restored (vs. held with +stay) is
    // decided by holdInPlace below, not here.
    state.traversalFollowerLastNudge.clear();
    // v0.3.10: this runs on every pause/wipe/stop/restart transition (see the call sites'
    // comments), so it's the one place that reliably catches every path back to a non-traversing
    // state.
    //
    // v0.4.10 (2026-08-30, live-test finding -- "we run towards player through wall" firing on an
    // ordinary unexpected-encounter pause, then the user's own diagnosis: "i think the issue is the
    // playerbot running back to player that just splits group up, if we fix this, we wont need to
    // fix that" -- referring to the separately-requested "regroup after a wipe" feature): this used
    // to unconditionally restore mod-playerbots' own native follow-the-master strategy for the Main
    // Tank and every follower here, on EVERY pause/wipe/stop/recovery transition, regardless of
    // reason or how far away a spectating leader actually is. Native follow isn't route- or
    // trail-aware the way this module's own follower-glide is, so releasing dozens of bots to it at
    // once from deep inside an instance sent each one on its own uncoordinated, individually-timed
    // straight-line walk back toward the leader -- through walls, through hazards, arriving at
    // wildly different times, which IS what "splits the group up" -- on ANY pause, not just the
    // specific v0.4.9 encounter-index bug. Root-caused, not just patched around: holding the raid
    // together in place (instead of releasing it) makes a separate "detect a scattered raid and
    // regroup it" feature unnecessary, exactly as the user reasoned -- the raid never scatters in
    // the first place. holdInPlace is true whenever the leader is spectating and this isn't a
    // genuine session-disable (see TransitionFlow) -- follow stays suppressed, and the whole raid is
    // held with the same real "+stay" strategy MainTankDown (v0.4.8) already proved works for
    // exactly this purpose. holdInPlace=false (the default, and always the case outside spectate
    // mode) preserves the exact old behavior: follow is restored for real, because a leader who is
    // physically present has no need to be walked to.
    if (holdInPlace)
    {
        if (!state.traversalMainTankDownStayApplied)
            SetRaidStayForMainTankDown(leader, state, true);
    }
    else
    {
        // The mainTank arg is unused on the restore path (the suppressed bot's guid is already
        // tracked in state), so nullptr is safe.
        RestoreAllFollowerGlideFollow(state);
        SetMainTankFollowSuppressed(nullptr, state, false);
        // v0.4.8: same "a fresh/paused session should never inherit stale bookkeeping" discipline
        // for the Main-Tank-down wait -- lift the +stay hold if one was still applied, so a
        // pause/wipe/stop that happens to land mid-wait doesn't leave the raid permanently glued in
        // place by an orphaned strategy toggle. (SetRaidStayForMainTankDown itself keeps
        // traversalMainTankDownStayApplied in sync in both branches above and below -- no separate
        // reset needed here.)
        if (state.traversalMainTankDownStayApplied)
            SetRaidStayForMainTankDown(leader, state, false);
    }

    state.traversalActiveMainTankGuid = ObjectGuid::Empty;
    state.traversalDownMainTankGuid = ObjectGuid::Empty;
    state.traversalMainTankDownElapsedMs = 0;
    state.traversalMainTankDownGraceMs = 0;
}

bool RaidLeaderEngine::DivertMainTankToActiveAggro(Player* leader, RaidLeaderState& state,
    Player* mainTank, Creature* intendedTarget) const
{
    if (!_config.traversalDivertOnIncidentalAggroEnabled || !leader || !mainTank)
        return false;

    if (!intendedTarget && !state.traversalTargetGuid.IsEmpty())
        intendedTarget = ObjectAccessor::GetCreature(*leader, state.traversalTargetGuid);
    if (!intendedTarget && !state.traversalSafeApproachTargetGuid.IsEmpty())
        intendedTarget = ObjectAccessor::GetCreature(*leader, state.traversalSafeApproachTargetGuid);
    // A successful intended pull can naturally bring linked adds into combat; that is not a
    // diversion. Only abandon an intended creature that itself never entered combat.
    if (!intendedTarget || intendedTarget->IsInCombat())
        return false;

    struct ActiveAggroCandidate
    {
        Creature* creature = nullptr;
        Player* victim = nullptr;
        uint8 priority = 3;
        float tankDistance = 0.0f;
    };
    ActiveAggroCandidate best;

    auto consider = [&](Player* victim)
    {
        if (!victim || !victim->IsAlive() || !victim->IsInWorld() ||
            victim->GetMapId() != leader->GetMapId() ||
            victim->GetInstanceId() != leader->GetInstanceId())
            return;

        uint8 priority = victim == mainTank ? 0 : (PlayerbotAI::IsHeal(victim) ? 1 : 2);
        for (Unit* attacker : victim->getAttackers())
        {
            Creature* creature = attacker ? attacker->ToCreature() : nullptr;
            if (!creature || creature == intendedTarget || !creature->IsAlive() ||
                !creature->IsInWorld() || creature->GetMapId() != leader->GetMapId() ||
                creature->GetInstanceId() != leader->GetInstanceId())
                continue;

            float distance = mainTank->GetDistance(creature);
            if (!best.creature || priority < best.priority ||
                (priority == best.priority && distance < best.tankDistance))
                best = ActiveAggroCandidate{creature, victim, priority, distance};
        }
    };

    consider(mainTank);
    if (Group* group = leader->GetGroup())
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->GetSource();
            if (member != mainTank && member && PlayerbotsMgr::instance().GetPlayerbotAI(member))
                consider(member);
        }

    if (!best.creature)
        return false;

    // Dropping the GUID alone is insufficient: Playerbots may still be executing the accepted
    // attack/approach action. Stop that physical order before handing it the real combat target.
    mainTank->GetMotionMaster()->Clear();
    mainTank->StopMoving();
    leader->SetSelection(best.creature->GetGUID());
    PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(mainTank);
    bool accepted = ai && ai->DoSpecificAction("attack my target",
        Event("raidleader-incidental-aggro-diversion", "", leader), true);

    Tell(leader, "Main Tank diverted from " + std::string(intendedTarget->GetName()) + " to " +
        std::string(best.creature->GetName()) + " because that mob established aggro first.");

    LOG_INFO("module.wowprogression.raidleader",
        "[RaidLeaderDiversion] state=incidental-aggro oldTarget={} oldEntry={} newTarget={} newEntry={} "
        "victim={} priority={} tank={} distance={:.1f} accepted={} action=cancel-old-and-yield map={} instance={}",
        intendedTarget->GetName(), intendedTarget->GetEntry(), best.creature->GetName(),
        best.creature->GetEntry(), best.victim ? best.victim->GetName() : "none", best.priority,
        mainTank->GetName(), best.tankDistance, accepted, leader->GetMapId(), leader->GetInstanceId());

    state.traversalTargetGuid = ObjectGuid::Empty;
    state.traversalTargetLockedAtMs = 0;
    state.traversalSafeApproachTargetGuid = ObjectGuid::Empty;
    state.traversalSafeApproachAttempts = 0;
    state.traversalPullFailures = 0;
    state.traversalRetryMs = 0;
    return true;
}

bool RaidLeaderEngine::TickAutonomousTraversal(Player* leader, RaidLeaderState& state, uint32 elapsed)
{
    if (!_config.traversalEnable || !leader || !state.flowRequested ||
        !state.flow.sequenceActive || state.flow.raidComplete)
        return false;

    // v0.4.20 BOSS MOVEMENT OWNERSHIP GUARD: strategic traversal must never compete with
    // Playerbots during an active encounter. The outer Update loop already avoids calling
    // TickAutonomousTraversal while profileKey is populated, but keep the invariant here too so a
    // future call-site/refactor cannot accidentally let route nudges or follower-glide overwrite
    // boss positioning (fire avoidance, tank movement, encounter tactics, etc.).
    if (!state.profileKey.empty())
    {
        if (_config.debug)
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderMovement] state=suppressed-during-encounter profile={} leader={} map={} instance={}",
                state.profileKey, leader->GetName(), leader->GetMapId(), leader->GetInstanceId());
        return false;
    }

    // v0.4.23 MAIN-TANK CONTINUITY: a dead traversal tank is a casualty, not a raid-wide
    // blocking condition. Live MC testing in the Flame Imp/death room showed the old v0.4.8
    // gate immediately applying +stay to an otherwise healthy raid and then waiting up to five
    // minutes for the exact corpse to revive. That violates survivor continuity and can strand
    // the raid in the room that killed the tank.
    //
    // New invariant: record/release the casualty once, relinquish the dead tank identity, then
    // immediately let FindMainTankBot resolve the best living same-instance replacement below.
    // The living raid keeps moving toward the next safe route/rally point while mod-playerbots'
    // own death path handles the casualty independently. When the Guild Progression-assigned tank
    // is alive, reintegrated and near the replacement, FindMainTankBot safely restores its durable
    // ownership out of combat; until then the living replacement remains in charge.
    if (_config.traversalMainTankDownGate && !state.traversalActiveMainTankGuid.IsEmpty())
    {
        Player* activeTank = ObjectAccessor::FindConnectedPlayer(state.traversalActiveMainTankGuid);
        bool activeTankDown = !activeTank || !activeTank->IsAlive() || !activeTank->IsInWorld() ||
            activeTank->GetMapId() != leader->GetMapId() || activeTank->GetInstanceId() != leader->GetInstanceId();

        if (activeTankDown)
        {
            ObjectGuid casualtyGuid = state.traversalActiveMainTankGuid;
            if (Group* group = leader->GetGroup())
                group->SetGroupMemberFlag(casualtyGuid, false, MEMBER_FLAG_MAINTANK);
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderTraverse] state=main-tank-down-continuity tank={} action=replace-and-continue map={} instance={}",
                activeTank ? activeTank->GetName() : casualtyGuid.ToString(), leader->GetMapId(), leader->GetInstanceId());
            Tell(leader, "Main Tank is down. Promoting a living replacement and continuing; casualty recovery will run independently.");

            // Never carry an old blanket hold into continuity mode. This also makes upgrades from
            // v0.4.22 safe if a session happened to enter the old hold immediately before reload.
            if (state.traversalMainTankDownStayApplied)
                SetRaidStayForMainTankDown(leader, state, false);

            // Use the already-proven v0.4.17 Playerbots release path once. If the dead tank object
            // is still connected/in-world, this starts Playerbots' own corpse/revive handling; if
            // not, continuity still proceeds and no command is fabricated for an unavailable bot.
            if (activeTank && !activeTank->IsAlive() && activeTank->IsInWorld() &&
                _config.flowRecoveryReleaseDeadBots &&
                state.recoveryReleasedDeadGuids.insert(casualtyGuid).second)
            {
                SendBotCommand(leader, activeTank, "release",
                    "main-tank casualty continuity: release dead tank once while survivors continue");
                LOG_INFO("module.wowprogression.raidleader",
                    "[RaidLeaderRecovery] action=release-main-tank bot={} map={} instance={}",
                    activeTank->GetName(), leader->GetMapId(), leader->GetInstanceId());
            }

            // Do not populate traversalDownMainTankGuid: that field powered the old wait-for-this-
            // exact-corpse gate. Clear all legacy wait bookkeeping and resolve a replacement now.
            state.traversalActiveMainTankGuid = ObjectGuid::Empty;
            state.traversalDownMainTankGuid = ObjectGuid::Empty;
            state.traversalMainTankDownElapsedMs = 0;
            state.traversalMainTankDownGraceMs = 0;
        }
    }

    Player* mainTank = FindMainTankBot(leader);
    if (!mainTank)
    {
        // v0.4.5 (2026-08-30, live-test finding -- screenshots showed this exact line spammed
        // dozens of times in raid chat after a wipe): this used to reuse traversalRetryMs both as
        // a "have we already told them" flag AND a retry delay, but traversalRetryMs gets reset to
        // 0 by the SAME code path it gates every ~2s, so the Tell fired again on every single retry
        // forever -- there was never a real throttle, just a coincidence that looked like one at a
        // glance. Now a dedicated flag sends the notice exactly once per outage; it's cleared the
        // moment a Main Tank is found again below, so a genuinely new outage still gets its own
        // notice rather than staying silent because of a stale flag from hours earlier.
        if (!state.traversalNoMainTankNotified)
        {
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderTraverse] state=blocked reason=no-main-tank leader={} map={} instance={}",
                leader->GetName(), leader->GetMapId(), leader->GetInstanceId());
            Tell(leader, "Traversal waiting: no live same-instance Main Tank bot -- likely a wipe. "
                "This won't repeat until it recovers and drops again; traversal resumes automatically "
                "once a Main Tank is back up.");
            state.traversalNoMainTankNotified = true;
        }
        return false;
    }
    state.traversalNoMainTankNotified = false;
    if (state.traversalActiveMainTankGuid.IsEmpty())
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderTraverse] state=main-tank-active tank={} action=continue map={} instance={}",
            mainTank->GetName(), leader->GetMapId(), leader->GetInstanceId());
    // v0.4.8: remember who traversal is actively using this tick, so next tick's death check above
    // can tell "this exact bot died" apart from "a different, already-flagged bot is being used
    // now" -- see the main-tank-down block above.
    state.traversalActiveMainTankGuid = mainTank->GetGUID();

    // v0.4.7 (2026-08-30, live-test finding while re-testing v0.4.6 -- "main tank has gone running
    // off in distance"): confirmed from source that SetMainTankFollowSuppressed(mainTank, ..., true)
    // used to only be called from deep inside the "no pull target found, nudge toward the next route
    // node" branch far below -- so a Main Tank identity change (the flagged Main Tank died and the
    // MEMBER_FLAG_MAINTANK role moved to a different bot, e.g. Dorcal -> Satillan in the live log)
    // left the NEW tank's own Playerbots "follow" strategy fully active for however long it took
    // until the next no-target tick -- which could be indefinitely, since a locked/found pull target
    // skips that branch entirely. The live [RaidLeaderTrail] debug log (v0.4.6) confirms this
    // directly: followSuppressed=true for the whole time Dorcal was tank, then followSuppressed=false
    // for every single point once Satillan took over, right up to the point the raid leader session
    // was disabled. An unsuppressed tank has its own normal follow-the-human strategy re-firing every
    // AI tick in addition to whatever movement RaidLeader itself is issuing -- exactly the
    // "MT looping / running back and forth" bug class fixed for the ORIGINAL tank in v0.4.4, just
    // reachable again through a tank handoff v0.4.4 never accounted for. Fix: resolve-and-suppress
    // happens right here, every tick, the moment we know who the current Main Tank is -- not lazily,
    // only when a no-target nudge happens to occur. SetMainTankFollowSuppressed is already idempotent
    // for the same bot (early-return no-op) and already migrates correctly on an identity change
    // (restores the old tank's follow before suppressing the new one), so calling it unconditionally
    // here is safe and matches this module's own "follow stays suppressed the whole session" design
    // intent (WOWRAIDLEADERDESIGN.md section 9a) more directly than the old lazy call site did. The
    // old call site inside the no-target/route-nudge branch is left in place too -- now a guaranteed
    // no-op most ticks, but harmless, and it's the one place that already had the right idea for the
    // single tank that never changes mid-run.
    if (_config.traversalSuppressFollowOnNudge)
        SetMainTankFollowSuppressed(mainTank, state, true);

    state.traversalElapsedMs += elapsed;

    // v0.4.6: age out stuck-target cooldowns every real tick, regardless of combat/travel state --
    // same "just bookkeeping" discipline as the route-progress/trail recording below. See
    // RaidLeaderState::traversalStuckCooldowns for why this map exists.
    for (auto it = state.traversalStuckCooldowns.begin(); it != state.traversalStuckCooldowns.end();)
    {
        if (it->second <= elapsed)
            it = state.traversalStuckCooldowns.erase(it);
        else
        {
            it->second -= elapsed;
            ++it;
        }
    }

    // v0.3.5: authored route progress tracking runs every tick regardless of combat state, since
    // it's just distance bookkeeping against the Main Tank's current position -- see
    // TickRouteProgress. It never moves anyone, so there's no reason to gate it on combat.
    TickRouteProgress(leader, state, mainTank);

    // v0.4 PHASE 2 (WOWRAIDLEADERDESIGN.md section 9a): record the Main Tank's own walked ground
    // every tick too, same "just bookkeeping, never moves anyone" reasoning -- this is what the
    // rest of the raid will trail once the follower-glide half lands. Recording through combat as
    // well as travel is deliberate: a tank that got dragged into a fight mid-corridor still leaves
    // real, walkable ground behind it, and skipping combat ticks would leave trail gaps exactly
    // where followers most need a route in (right where the fight was).
    RecordTraversalTrailPoint(leader, mainTank, state);

    // Once a pull has become combat, let Playerbots own the fight. When combat goes quiet,
    // advance the human leader to the Main Tank so normal follower behaviour moves the raid anchor.
    if (IsManagedRaidInCombat(leader) || mainTank->IsInCombat())
    {
        DivertMainTankToActiveAggro(leader, state, mainTank);
        // v0.4 PHASE 2 HOTFIX 1 (2026-08-30, live-test finding): scoped this to only restore the
        // Main Tank's own "follow" when the TANK ITSELF is in combat, instead of the old v0.3.10
        // behavior of restoring it the instant IsManagedRaidInCombat() flipped true (true the
        // moment even a bystander follower brushed a stray mob). That was a real improvement over
        // the unscoped version, but v0.4.4 (2026-08-30, SAME-DAY live-test finding, this session --
        // "we run back than back to main tank than back to player its a loop" / "hard reset" /
        // "getting ahead now so its working just a call back keeps happening") found this scoped
        // version is STILL a bug, just a smaller one: "follow" is a BOT_STATE_NON_COMBAT strategy
        // (confirmed from source in v0.3.10's own research -- FollowMasterStrategy.cpp), so
        // un-suppressing it here WHILE mainTank->IsInCombat() is true has no visible effect during
        // the fight itself -- it only takes hold the INSTANT combat ends, at which point the tank
        // immediately starts walking toward the leader's live position under normal follow, before
        // the next traversal retry cycle (traversalRetryMs, ~2s) gets a chance to re-suppress
        // follow and issue a fresh forward nudge. Phase 1 (2026-08-30, earlier the same day) removed
        // the old leader-distance clamp specifically so the tank could path the FULL unclamped
        // distance to a route node -- which also means this post-combat follow window now drags it
        // the FULL unclamped distance back toward the leader every single pull, not a small nearby
        // correction like it would have been under the old clamped model this behavior predates.
        // That round trip (nudge forward -> pull -> combat ends -> walk all the way back to the
        // leader -> next retry re-suppresses and nudges forward again) IS the reported loop.
        // Fix: the Main Tank's own follow is no longer restored here at all -- Phase 2's whole
        // architecture already has the RAID trailing the TANK, not the tank returning to the raid,
        // so there is no remaining reason for the tank to walk back to the leader mid-traversal.
        // Follow is still restored for real on every genuine session end (ResetTraversalState --
        // pause/stop/wipe/complete), which is the correct place for "go back to normal behavior."
        //
        // v0.4 PHASE 2 PART 2 / v0.4.4: followers get the analogous, correctly-scoped fix instead
        // of the old blanket RestoreAllFollowerGlideFollow (which had the exact same
        // IsManagedRaidInCombat over-trigger problem hotfix1 diagnosed for the tank, just never
        // patched for followers) -- RestoreCombatFollowerGlideFollow only restores a follower that
        // is ITSELF in combat, leaving everyone else still gliding toward the tank's trail instead
        // of yanking the whole raid back toward the leader for combat happening elsewhere.
        if (!_config.strictCombatYield)
            RestoreCombatFollowerGlideFollow(state);
        state.traversalCombatSeen = true;
        state.traversalQuietMs = 0;

        // v0.4.29: this used to be the end of RaidLeader's involvement for the whole fight -- see
        // traversalAggroRedirectEnabled's comment above for why that left the Main Tank unable to
        // react to aggro landing anywhere other than its original locked target.
        if (!_config.strictCombatYield)
            TickAggroRedirect(leader, state, mainTank, elapsed);
        return true;
    }

    // v0.3.2 attempted a fix here for RAIDLEADERTESTFINDINGS.md problem 1 (the MT yo-yo) by
    // calling this every out-of-combat tick instead of once after a delay. v0.3.3: that whole
    // mechanism is now a no-op (see AdvanceLeaderToMainTank) after live testing put the leader
    // through the floor -- calling it more often just meant hitting the underlying bad-teleport
    // bug more often. The call is left in place (harmless no-op) so a future ground-validated
    // implementation has a single call site to fill back in; the MT yo-yo itself is UNFIXED
    // again as of v0.3.3 and needs a real (non-teleport) approach.
    AdvanceLeaderToMainTank(leader, mainTank);

    // v0.4 PHASE 2 PART 2 (WOWRAIDLEADERDESIGN.md section 9a): out of combat, every tick, keep the
    // rest of the raid gliding along the Main Tank's own recorded trail instead of leaving them to
    // Playerbots' stock follow-the-human behavior. Runs regardless of no-target/trash-pull state
    // below (a follower should keep pace with the tank whether it's travelling or about to pull),
    // same "runs every tick, only moves bots, never the human" discipline as the rest of this
    // section. Read GetTrailPointAtLag's own comment for why "no trail yet" is a silent no-op, not
    // an error -- happens for the first few ticks of every fresh session.
    if (_config.simplifiedV05)
        TickTraversalFormation(leader, state, mainTank);
    else
        TickTraversalFollowerGlide(leader, state, mainTank);

    if (state.traversalCombatSeen)
    {
        state.traversalQuietMs += elapsed;
        if (state.traversalQuietMs < _config.traversalCombatQuietMs)
            return true;

        // v0.4.5 (2026-08-30, live-test finding -- "made it far" then a full raid wipe, screenshots
        // showing four managed bots dead): combat going quiet only ever meant "nothing is currently
        // swinging," never "the raid is fit to pull again." Confirmed from source before adding
        // this: the very next tick after traversalCombatQuietMs elapsed, this loop was already
        // clearing state and about to scan for the next pack, with no health/mana check anywhere in
        // between -- unlike the boss-encounter GO flow, which has always required flowReadyMinHealthPct
        // /flowReadyMinManaPct before entering combat. Chain-pulling trash back to back with a raid
        // still low on health/mana from the last pack is a direct wipe risk. This is the actual
        // "gradual/slow clear" gate: hold here (still returning true -- traversal stays "active",
        // just pacing) until ComputeTraversalRecovery reports everyone alive is topped off AND the
        // flat traversalRecoveryExtraMs floor has elapsed, so even an instantly-healed raid gets a
        // short breather rather than chaining pulls the moment swords stop swinging.
        if (_config.traversalRequireRecovery)
        {
            state.traversalRecoveryElapsedMs += elapsed;

            RaidLeaderTraversalRecovery recovery = ComputeTraversalRecovery(leader,
                _config.traversalRecoveryMinHealthPct, _config.traversalRecoveryMinManaPct);
            bool paced = state.traversalRecoveryElapsedMs >= _config.traversalRecoveryExtraMs;

            if (!recovery.ok || !paced)
            {
                if (!state.traversalRecoveryNotified)
                {
                    LOG_INFO("module.wowprogression.raidleader",
                        "[RaidLeaderTraverse] state=recovering managedBots={} aliveBots={} belowHealth={} "
                        "belowMana={} pacedMs={}/{} map={} instance={}",
                        recovery.managedBots, recovery.aliveBots, recovery.belowHealthCount,
                        recovery.belowManaCount, state.traversalRecoveryElapsedMs,
                        _config.traversalRecoveryExtraMs, leader->GetMapId(), leader->GetInstanceId());
                    Tell(leader, "Traversal pacing: waiting for the raid to recover health/mana before "
                        "the next pull.");
                    state.traversalRecoveryNotified = true;
                }
                return true;
            }
        }

        state.traversalRecoveryElapsedMs = 0;
        state.traversalRecoveryNotified = false;
        state.traversalCombatSeen = false;
        state.traversalQuietMs = 0;
        state.traversalTargetGuid = ObjectGuid::Empty;
        state.traversalElapsedMs = 0;
        state.traversalPullFailures = 0;
        state.traversalNoTargetStreak = 0;

        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderTraverse] state=pack-clear leader={} tank={} map={} instance={}",
            leader->GetName(), mainTank->GetName(), leader->GetMapId(), leader->GetInstanceId());
    }

    // Friendly or absent scripted objectives (Razorgore, Vaelastrasz, Ragnaros and Nefarian) cannot
    // be discovered by ordinary hostile target scanning. Own their authored route gates first;
    // once started, hold the Main-Tank-relative formation and let the core initiate combat.
    if (TickPendingEncounterActivation(leader, state, mainTank, elapsed))
        return true;

    // v0.4.22 GENERIC FORWARD-PROGRESS WATCHDOG: the live v0.4.21 run exposed a stall that
    // never entered the no-target branch at all: recovery completed, pack-clear fired, then
    // follower-glide repeated one target forever. Treat forward progress itself as the invariant.
    // While out of combat and outside the recovery gate, sample MT position + route index. A
    // meaningful MT displacement (>=2yd) or route-index change resets the timer. If neither changes
    // for 15 seconds, escape exactly ONE ordinary breadcrumb and force a fresh route decision.
    // Semantic gates are never skipped: Boss/Risk/Interact/Checkpoint/Complete remain authored
    // control points and must be solved by their own logic rather than this generic escape hatch.
    if (!_config.simplifiedV05 && _config.traversalRouteAwareness)
    {
        if (RaidLeaderRoute const* route = FindRaidLeaderRouteForMap(leader->GetMapId()))
        {
            if (state.routeNodeIndex < route->nodes.size())
            {
                RaidLeaderRouteNode const& progressNode = route->nodes[state.routeNodeIndex];
                float dx = mainTank->GetPositionX() - state.traversalProgressSampleX;
                float dy = mainTank->GetPositionY() - state.traversalProgressSampleY;
                float dz = mainTank->GetPositionZ() - state.traversalProgressSampleZ;
                float movedSq = dx * dx + dy * dy + dz * dz;
                bool routeChanged = state.traversalProgressRouteIndex != state.routeNodeIndex;
                bool movedMeaningfully = state.traversalProgressSampleValid && movedSq >= 4.0f;

                if (!state.traversalProgressSampleValid || routeChanged || movedMeaningfully)
                {
                    state.traversalProgressSampleValid = true;
                    state.traversalProgressSampleX = mainTank->GetPositionX();
                    state.traversalProgressSampleY = mainTank->GetPositionY();
                    state.traversalProgressSampleZ = mainTank->GetPositionZ();
                    state.traversalProgressRouteIndex = state.routeNodeIndex;
                    state.traversalProgressStalledMs = 0;
                }
                else
                {
                    state.traversalProgressStalledMs += elapsed;
                    bool skippable = IsRaidLeaderRouteNodeGenericallySkippable(progressNode.type);

                    if (state.traversalProgressStalledMs >= _config.traversalProgressStalledThresholdMs)
                    {
                        LOG_INFO("module.wowprogression.raidleader",
                            "[RaidLeaderRouteProgress] key={} index={} state=stalled tank={} nodeType={} "
                            "position=({:.1f},{:.1f},{:.1f}) stationaryMs={} skippable={} map={} instance={}",
                            route->key, state.routeNodeIndex, mainTank->GetName(),
                            RaidLeaderRouteNodeTypeName(progressNode.type), mainTank->GetPositionX(),
                            mainTank->GetPositionY(), mainTank->GetPositionZ(), state.traversalProgressStalledMs,
                            skippable, leader->GetMapId(), leader->GetInstanceId());

                        // v0.4.36: this watchdog tripping means real physical progress has stalled for a
                        // full threshold period regardless of WHY -- arm the one-shot force-through flag
                        // unconditionally (not just on skippable nodes) so the Cohesion hold and Safe
                        // cautious-approach branches below get one chance to break out of a mutual
                        // deadlock. See the flag's own config comment for the full diagnosis.
                        if (_config.traversalStallForceThroughEnabled)
                        {
                            state.traversalStallForceThrough = true;
                            LOG_INFO("module.wowprogression.raidleader",
                                "[RaidLeaderRouteProgress] key={} state=force-through-armed tank={} map={} instance={}",
                                route->key, mainTank->GetName(), leader->GetMapId(), leader->GetInstanceId());
                        }

                        if (skippable && progressNode.nextIndex != state.routeNodeIndex &&
                            progressNode.nextIndex < route->nodes.size())
                        {
                            uint32 oldIndex = state.routeNodeIndex;
                            state.routeNodeIndex = progressNode.nextIndex;
                            LOG_INFO("module.wowprogression.raidleader",
                                "[RaidLeaderRouteProgress] key={} state=escape oldIndex={} newIndex={} tank={} map={} instance={}",
                                route->key, oldIndex, state.routeNodeIndex, mainTank->GetName(),
                                leader->GetMapId(), leader->GetInstanceId());
                            Tell(leader, "Traversal progress watchdog: escaping one stalled breadcrumb and continuing.");
                            state.traversalRetryMs = 0;
                            state.traversalNoTargetStreak = 0;
                            state.traversalLastNudgeValid = false;
                            state.traversalStallRouteIndex = 0xFFFFFFFFu;
                            state.traversalStallBestDistance = 0.0f;
                            state.traversalStallLastProgressStreak = 0;
                            state.traversalProgressSampleValid = false;
                            state.traversalProgressStalledMs = 0;
                        }
                        else
                        {
                            // Don't spam logs every update while parked on a protected semantic gate.
                            state.traversalProgressStalledMs = 0;
                        }
                    }
                }
            }
        }
    }

    // v0.4.18 CYCLOPS COHESION LEASH: follower-glide can naturally stretch a 40-player raid
    // across awkward MC geometry. Do not demand 100% formation (one bad path would deadlock AFK
    // autonomy); instead pause NEW strategic MT movement whenever fewer than the configured
    // percentage of living managed bots are within CohesionRadius of the MT. Dead/off-map bots do
    // not count. Followers keep gliding while held, so the split heals itself. MoveIdle stops the
    // MT's current route MovePoint; once cohesion recovers the normal route/pull code below resumes.
    if (_config.traversalCohesionEnabled)
    {
        Group* group = leader->GetGroup();
        uint32 aliveManaged = 0;
        uint32 nearTank = 0;
        if (group)
        {
            for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
            {
                Player* member = ref->GetSource();
                if (!member || member == leader || !member->IsAlive() || !member->IsInWorld() ||
                    member->GetMapId() != leader->GetMapId() || member->GetInstanceId() != leader->GetInstanceId() ||
                    !PlayerbotsMgr::instance().GetPlayerbotAI(member))
                    continue;
                ++aliveManaged;
                if (member == mainTank || member->IsWithinDistInMap(mainTank, _config.traversalCohesionRadius))
                    ++nearTank;
            }
        }

        uint32 requiredNear = aliveManaged == 0 ? 0 :
            (aliveManaged * _config.traversalCohesionRequiredPct + 99) / 100;
        bool cohesive = aliveManaged == 0 || nearTank >= requiredNear;
        // v0.4.36: one-shot escape valve. A stall-force-through armed by the progress watchdog above
        // means real forward progress has been stuck for a full threshold period; if that stall is
        // actually this Cohesion hold perpetually re-triggering against the Safe cautious-approach
        // nudge below (the exact deadlock diagnosed from a real Server.log this session), holding
        // here again would just continue it. Consume the flag and skip the hold entirely for this one
        // tick -- fall through toward the pull-commit path below instead of returning true.
        if (!cohesive && _config.traversalStallForceThroughEnabled && state.traversalStallForceThrough)
        {
            state.traversalStallForceThrough = false;
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderCohesion] state=force-through tank={} alive={} near={} required={} map={} instance={}",
                mainTank->GetName(), aliveManaged, nearTank, requiredNear, leader->GetMapId(), leader->GetInstanceId());
            Tell(leader, "Raid cohesion: forcing through a stalled hold so traversal doesn't stay stuck.");
            state.traversalCohesionHolding = false;
            state.traversalCohesionHoldMs = 0;
            state.traversalCohesionForceRecalling = false;
            cohesive = true;
        }
        if (!cohesive)
        {
            if (!state.traversalCohesionHolding)
            {
                LOG_INFO("module.wowprogression.raidleader",
                    "[RaidLeaderCohesion] state=hold tank={} alive={} near={} required={} radius={} pct={} map={} instance={}",
                    mainTank->GetName(), aliveManaged, nearTank, requiredNear, _config.traversalCohesionRadius,
                    _config.traversalCohesionRequiredPct, leader->GetMapId(), leader->GetInstanceId());
                Tell(leader, "Raid cohesion: pausing the Main Tank briefly so stragglers can catch up.");
                state.traversalCohesionHolding = true;
                state.traversalCohesionHoldMs = 0;
                state.traversalCohesionForceRecalling = false;
            }
            else
            {
                state.traversalCohesionHoldMs += elapsed;
            }

            // v0.4.37 (user request: "bots all spread too, we need a regroup option i suppose"):
            // every hold tick, actively call straggling members straight to the Main Tank's current
            // position -- see RegroupStragglers' own comment for why this is a needed complement to
            // the passive follower-glide that's already running unconditionally. This is independent
            // of, and runs well before, the force-recall below (which instead walks the TANK to the
            // raid's centroid once the hold has lasted a while with no improvement) -- the two are
            // deliberately not mutually exclusive: closing the gap from both ends resolves cohesion
            // faster than either alone, and RegroupStragglers is a no-op for anyone already close.
            if (_config.traversalCohesionActiveRegroupEnabled)
            {
                // v0.4.41: this call site used to be silent -- a live cohesion stall gave no way to
                // tell whether RegroupStragglers was actually running each tick, or how many of the
                // "not near" members it was structurally unable to reach (stale combat flag / manual
                // stay). Log every tick this fires, same cadence as the hold/force-through lines just
                // above, so a future Server.log shows the breakdown directly instead of needing to be
                // inferred from near/required counts alone.
                uint32 skippedCombat = 0, skippedStay = 0;
                uint32 regrouped = RegroupStragglers(leader, mainTank, state, &skippedCombat, &skippedStay);
                if (regrouped > 0)
                    state.traversalRegroupMovedTotal += regrouped;
                LOG_INFO("module.wowprogression.raidleader",
                    "[RaidLeaderRegroup] state=auto tank={} moved={} skippedCombat={} skippedStay={} "
                    "near={} required={} map={} instance={}",
                    mainTank->GetName(), regrouped, skippedCombat, skippedStay, nearTank, requiredNear,
                    leader->GetMapId(), leader->GetInstanceId());
            }

            // v0.4.25 (user-requested main-tank group detection / force pull-back): the passive
            // hold above waits indefinitely for followers to glide back in, which isn't safe if
            // follower-glide itself is what's stuck (a blocked path, a follower still finishing
            // combat elsewhere). After holding this long with no improvement, actively walk the
            // Main Tank back toward the group's own centroid instead of idling in place forever.
            if (!state.traversalCohesionForceRecalling && _config.traversalCohesionForceRecallEnabled &&
                state.traversalCohesionHoldMs >= _config.traversalCohesionForceRecallMs)
            {
                float cx = 0.0f, cy = 0.0f, cz = 0.0f;
                uint32 n = 0;
                for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
                {
                    Player* member = ref->GetSource();
                    if (!member || member == leader || member == mainTank || !member->IsAlive() || !member->IsInWorld() ||
                        member->GetMapId() != leader->GetMapId() || member->GetInstanceId() != leader->GetInstanceId() ||
                        !PlayerbotsMgr::instance().GetPlayerbotAI(member))
                        continue;
                    cx += member->GetPositionX();
                    cy += member->GetPositionY();
                    cz += member->GetPositionZ();
                    ++n;
                }
                if (n > 0)
                {
                    cx /= n; cy /= n; cz /= n;
                    mainTank->GetMotionMaster()->MovePoint(0, cx, cy, cz);
                    state.traversalCohesionForceRecalling = true;
                    LOG_INFO("module.wowprogression.raidleader",
                        "[RaidLeaderCohesion] state=force-recall tank={} followers={} map={} instance={}",
                        mainTank->GetName(), n, leader->GetMapId(), leader->GetInstanceId());
                    Tell(leader, "Raid cohesion: Main Tank straggled too far and stragglers aren't catching up -- pulling the tank back to the group.");
                }
            }

            if (state.traversalCohesionForceRecalling)
            {
                // Don't re-issue MoveIdle every tick while the recall MovePoint is in flight --
                // that would cancel the just-issued movement the very next tick. Once the tank
                // stops moving (arrived, or the path failed), fall back to a plain idle-hold.
                if (!mainTank->isMoving())
                    state.traversalCohesionForceRecalling = false;
            }
            else if (mainTank->isMoving())
            {
                mainTank->GetMotionMaster()->MoveIdle();
            }
            return true;
        }
        if (state.traversalCohesionHolding)
        {
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderCohesion] state=resume tank={} alive={} near={} required={} radius={} map={} instance={}",
                mainTank->GetName(), aliveManaged, nearTank, requiredNear, _config.traversalCohesionRadius,
                leader->GetMapId(), leader->GetInstanceId());
            Tell(leader, "Raid cohesion restored. Continuing traversal.");
            state.traversalCohesionHolding = false;
            state.traversalCohesionHoldMs = 0;
            state.traversalCohesionForceRecalling = false;
        }
    }

    // v0.3.9 LIVE-TEST FIX (2026-08-29): resolve any already-locked target BEFORE deciding whether
    // to scan for a new one. Live testing found traversalTargetGuid was being set on every accepted
    // pull but never actually consulted anywhere -- every retry cycle re-ran FindTraversalTarget
    // from scratch, which could (and did) return a totally different, separate MC pack while the
    // Main Tank was still stuck on the first one and had never actually reached combat. Multiple
    // packs went active near-simultaneously with no tank holding any of them and the raid nearly
    // wiped. Now: while a previously-pulled target is still alive, no new scan happens at all --
    // only that same target is retried -- and a stuck timeout (below) takes over if it never
    // resolves, instead of retrying forever.
    Creature* lockedTarget = nullptr;
    if (!state.traversalTargetGuid.IsEmpty())
    {
        lockedTarget = ObjectAccessor::GetCreature(*leader, state.traversalTargetGuid);
        if (!lockedTarget || !lockedTarget->IsAlive())
        {
            state.traversalTargetGuid = ObjectGuid::Empty;
            lockedTarget = nullptr;
        }
    }

    if (lockedTarget)
    {
        // state.traversalElapsedMs ticks every real call regardless of the retry throttle below,
        // so it's a reliable clock for "how long has this target been locked" independent of how
        // many retry cycles have actually fired.
        uint32 pendingMs = state.traversalElapsedMs >= state.traversalTargetLockedAtMs
            ? state.traversalElapsedMs - state.traversalTargetLockedAtMs : 0;
        if (_config.traversalPullStuckTimeoutMs > 0 && pendingMs >= _config.traversalPullStuckTimeoutMs)
        {
            // v0.4.6 (2026-08-30, debug handoff from a session run while offline, confirmed against
            // source before acting on it): this used to restore the Main Tank's normal Playerbots
            // "follow" and pause the whole flow here, requiring a manual '.raidleader go' to resume.
            // Confirmed from source that's exactly backwards for the "zero further human input"
            // architecture -- restoring follow on a bot whose master is the human leader is what let
            // the tank walk all the way back toward Asde after a stuck pull (the "return-to-player"
            // symptom the handoff traced through a follower-glide log showing a glide target equal
            // to the leader's own coordinates). A stuck target is a normal, recoverable traversal
            // event -- Playerbots itself couldn't get this one mob into combat within
            // PullStuckTimeoutMs, not a reason to hand control back to the human. Fix: drop the
            // target and keep going. Follow stays suppressed the whole time (unchanged), and the
            // abandoned GUID goes on a cooldown (traversalStuckCooldownMs) so the very next scan
            // can't just re-lock the identical unreachable/bugged mob and time out again in a loop --
            // see traversalStuckCooldowns and the exclude-map addition to both nearest-hostile check
            // functors above. Genuine pauses are unaffected -- only this one recoverable-by-design
            // path changed; raid-flow-complete, unexpected-encounter, pull-rejected, ready/pull
            // timeouts, and recovery-timeout all still pause exactly as before.
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderTraverse] state=stuck-recovery target={} entry={} tank={} pendingMs={} "
                "action=drop-target cooldownMs={} map={} instance={}",
                lockedTarget->GetName(), lockedTarget->GetEntry(), mainTank->GetName(), pendingMs,
                _config.traversalStuckCooldownMs, leader->GetMapId(), leader->GetInstanceId());
            Tell(leader, "Traversal: Main Tank couldn't engage " + std::string(lockedTarget->GetName()) +
                " after " + std::to_string(pendingMs / 1000) +
                "s -- abandoning it and moving on automatically.");

            if (_config.traversalStuckCooldownMs > 0)
                state.traversalStuckCooldowns[lockedTarget->GetGUID()] = _config.traversalStuckCooldownMs;

            state.traversalTargetGuid = ObjectGuid::Empty;
            state.traversalRetryMs = _config.traversalRetryMs;
            return true;
        }

        // v0.4.32 DISTANCE RE-EVALUATION: see traversalTargetReevaluateEnabled's comment in the
        // header. Only considered once the lock has cleared its grace period (a fresh lock hasn't
        // had a real chance to close distance yet), and throttled by traversalTargetReevaluateMs so
        // this extra nearest-hostile scan doesn't run every tick.
        //
        // v0.4.32 FOLLOW-UP (same session, user report: "wandering boss lucifron its on patrol"):
        // a locked catalog boss (FindRaidLeaderProfile matches its name -- the same lookup the
        // boss-acquired branch below uses) must NEVER be abandoned for a closer trash mob just
        // because it moved further away or a patrol brought trash nearer to the tank. A patrolling
        // boss is exactly the case a naive distance re-evaluation would get wrong -- losing the
        // lock on Lucifron mid-approach because he wandered, in favor of whatever imp happened to
        // be standing closer, would be actively harmful. The boss-acquired branch below has its own
        // encounter-order/profile logic and is not what this re-evaluation is for; skip entirely.
        bool lockedIsBoss = lockedTarget && FindRaidLeaderProfile(lockedTarget->GetName()) != nullptr;
        if (!lockedIsBoss && _config.traversalTargetReevaluateEnabled && pendingMs >= _config.traversalTargetReevaluateGraceMs)
        {
            if (state.traversalTargetReevaluateMs > 0)
            {
                state.traversalTargetReevaluateMs = elapsed >= state.traversalTargetReevaluateMs ?
                    0 : state.traversalTargetReevaluateMs - elapsed;
            }
            else
            {
                state.traversalTargetReevaluateMs = _config.traversalTargetReevaluateIntervalMs;

                std::map<ObjectGuid, uint32> reevalExclude = state.traversalStuckCooldowns;
                reevalExclude[lockedTarget->GetGUID()] = 1;
                Unit* reevalUnit = nullptr;
                NearestHostileUnitToAnchorCheck reevalCheck(mainTank, mainTank, _config.traversalScanRadius, &reevalExclude);
                Acore::UnitLastSearcher<NearestHostileUnitToAnchorCheck> reevalSearcher(mainTank, reevalUnit, reevalCheck);
                Cell::VisitObjects(mainTank, reevalSearcher, _config.traversalScanRadius);
                Creature* reevalCandidate = reevalUnit ? reevalUnit->ToCreature() : nullptr;

                if (reevalCandidate && reevalCandidate->IsAlive() && reevalCandidate->IsInWorld() &&
                    reevalCandidate->GetMapId() == leader->GetMapId() &&
                    reevalCandidate->GetInstanceId() == leader->GetInstanceId() &&
                    mainTank->IsValidAttackTarget(reevalCandidate))
                {
                    float lockedDistance = mainTank->GetDistance(lockedTarget);
                    float candidateDistance = mainTank->GetDistance(reevalCandidate);
                    if (candidateDistance + _config.traversalTargetReevaluateDistanceMargin < lockedDistance)
                    {
                        LOG_INFO("module.wowprogression.raidleader",
                            "[RaidLeaderTraverse] state=retarget-closer old={} oldDistance={:.1f} new={} newDistance={:.1f} "
                            "tank={} pendingMs={} map={} instance={}",
                            lockedTarget->GetName(), lockedDistance, reevalCandidate->GetName(), candidateDistance,
                            mainTank->GetName(), pendingMs, leader->GetMapId(), leader->GetInstanceId());
                        Tell(leader, "Traversal: switching to a closer target (" +
                            std::string(reevalCandidate->GetName()) + ") instead of " +
                            std::string(lockedTarget->GetName()) + ".");

                        if (_config.traversalStuckCooldownMs > 0)
                            state.traversalStuckCooldowns[lockedTarget->GetGUID()] = _config.traversalStuckCooldownMs;

                        state.traversalTargetGuid = ObjectGuid::Empty;
                        state.traversalTargetLockedAtMs = 0;
                        state.traversalTargetReevaluateMs = 0;
                        state.traversalRetryMs = 0;
                        return true;
                    }
                }
            }
        }
    }

    if (state.traversalRetryMs > 0)
    {
        state.traversalRetryMs = elapsed >= state.traversalRetryMs ? 0 : state.traversalRetryMs - elapsed;
        return false;
    }

    Creature* target = lockedTarget ? lockedTarget : FindTraversalTarget(leader, mainTank, state);

    // v0.4.28 HARD COMBAT INTERLOCK: combat can begin after the top-of-tick combat gate.
    // Never continue the same traversal tick into another strategic pull after incidental aggro.
    if (IsManagedRaidInCombat(leader) || mainTank->IsInCombat() || (target && target->IsInCombat()))
    {
        DivertMainTankToActiveAggro(leader, state, mainTank, target);
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderPull] state=interrupted reason=raid-combat target={} tank={} action=discard-and-rescan map={} instance={}",
            target ? target->GetName() : "none", mainTank->GetName(), leader->GetMapId(), leader->GetInstanceId());
        state.traversalTargetGuid = ObjectGuid::Empty;
        state.traversalTargetLockedAtMs = 0;
        state.traversalPullFailures = 0;
        state.traversalRetryMs = 0;
        state.traversalCombatSeen = true;
        state.traversalQuietMs = 0;
        RestoreCombatFollowerGlideFollow(state);
        return true;
    }

    if (!target)
    {
        // v0.3.2 (RAIDLEADERTESTFINDINGS.md problem 2 -- "traversal silently stops at the MC
        // bridge"): FindTraversalTarget returning nothing used to just arm a retry timer and go
        // quiet unless RaidLeader.Debug was on, which is exactly why the original test run looked
        // like a hang rather than a diagnosable state. Now it always logs an explicit no-target
        // state (with the scan radius and retry delay that produced it).
        //
        // v0.3.3: the "nudge the Main Tank forward and rescan" stop-gap this comment used to
        // describe has been REMOVED (see AdvanceMainTankForward) -- it was a blind
        // NearTeleportTo with no ground-height validation, live-tested 2026-08-29 to put the
        // human leader through the floor. RaidLeader.AutonomousFlow.Traversal.NoTargetAdvanceAfter
        // currently does nothing; a real fix needs either ground-height-validated movement or,
        // better, authored per-raid route nodes (problem 3's actual fix).
        state.traversalRetryMs = _config.traversalRetryMs;
        ++state.traversalNoTargetStreak;

        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderTraverse] state=no-target tank={} scanRadius={} retryMs={} streak={} map={} instance={}",
            mainTank->GetName(), _config.traversalScanRadius, _config.traversalRetryMs,
            state.traversalNoTargetStreak, leader->GetMapId(), leader->GetInstanceId());

        // v0.3.5: this used to be a dead end -- "no target, retrying" with nothing actionable for
        // the human leader. If an authored route exists for this map, turn it into a real
        // direction: where the recorded walk goes next from here. Advisory text only (this
        // project's existing pattern for unsupported positioning, see README "Design: no duplicate
        // boss AI" / "Safety choices") -- it never moves anyone, and it's only sent once per stall
        // (on the first empty scan) rather than every retry, to avoid spamming chat.
        if (_config.traversalRouteAwareness)
        {
            if (RaidLeaderRoute const* route = FindRaidLeaderRouteForMap(leader->GetMapId()))
            {
                if (state.routeNodeIndex < route->nodes.size())
                {
                    RaidLeaderRouteNode const& node = route->nodes[state.routeNodeIndex];

                    // Advisory chat line: only once per stall (first empty scan), not every retry.
                    if (state.traversalNoTargetStreak == 1)
                    {
                        std::string bearing = RouteBearingHint(mainTank->GetPositionX(), mainTank->GetPositionY(),
                            node.x, node.y, mainTank->GetDistance(node.x, node.y, node.z));
                        Tell(leader, "No nearby target. Recorded route '" + route->key + "' next waypoint (" +
                            RaidLeaderRouteNodeTypeName(node.type) +
                            (node.label.empty() ? "" : " '" + node.label + "'") +
                            ") is " + bearing + " from the Main Tank.");
                    }

                    // v0.4.20 STRONG ROUTE-NODE ESCAPE: v0.4.15 proved that simply reissuing the
                    // same MovePoint can recover many MotionMaster stalls, but the post-Magmadar
                    // live run still sat for 37+ empty scans on one breadcrumb while the whole raid
                    // glided around a stale local trail target. The MC route is intentionally dense
                    // (hundreds of walked breadcrumbs), so a single ordinary movement breadcrumb is
                    // expendable if the tank has failed to get materially closer for a bounded time.
                    // Never auto-skip semantic gates (Boss/Risk/Interact/Checkpoint/Complete): those
                    // must remain authored control points.
                    float routeDistance = mainTank->GetDistance(node.x, node.y, node.z);
                    if (state.traversalStallRouteIndex != state.routeNodeIndex)
                    {
                        state.traversalStallRouteIndex = state.routeNodeIndex;
                        state.traversalStallBestDistance = routeDistance;
                        state.traversalStallLastProgressStreak = state.traversalNoTargetStreak;
                    }
                    else if (routeDistance + 1.5f < state.traversalStallBestDistance)
                    {
                        // At least 1.5 yd of genuine improvement: keep trying this node and move the
                        // best-distance watermark forward.
                        state.traversalStallBestDistance = routeDistance;
                        state.traversalStallLastProgressStreak = state.traversalNoTargetStreak;
                    }

                    bool skippableRouteNode = IsRaidLeaderRouteNodeGenericallySkippable(node.type);
                    uint32 scansSinceProgress = state.traversalNoTargetStreak >= state.traversalStallLastProgressStreak
                        ? state.traversalNoTargetStreak - state.traversalStallLastProgressStreak : 0;
                    bool routeNodeStalled = !_config.simplifiedV05 && skippableRouteNode &&
                        state.traversalNoTargetStreak >= 20 &&
                        scansSinceProgress >= 10 && routeDistance > node.arrivalRadius;
                    if (routeNodeStalled && node.nextIndex != state.routeNodeIndex &&
                        node.nextIndex < route->nodes.size())
                    {
                        uint32 oldIndex = state.routeNodeIndex;
                        uint32 nextIndex = node.nextIndex;
                        LOG_INFO("module.wowprogression.raidleader",
                            "[RaidLeaderRouteProgress] key={} index={} state=skip-stalled-node tank={} "
                            "distance={:.1f} bestDistance={:.1f} streak={} scansSinceProgress={} next={} map={} instance={}",
                            route->key, oldIndex, mainTank->GetName(), routeDistance,
                            state.traversalStallBestDistance, state.traversalNoTargetStreak, scansSinceProgress, nextIndex,
                            leader->GetMapId(), leader->GetInstanceId());
                        Tell(leader, "Traversal watchdog: skipping one stalled route breadcrumb and continuing.");
                        state.routeNodeIndex = nextIndex;
                        state.traversalNoTargetStreak = 0;
                        state.traversalLastNudgeValid = false;
                        state.traversalStallRouteIndex = 0xFFFFFFFFu;
                        state.traversalStallBestDistance = 0.0f;
                        state.traversalStallLastProgressStreak = 0;
                        state.traversalRetryMs = 0;
                        return true;
                    }

                    // v0.3.6: actual movement toward the current route node. Only the Main Tank bot
                    // ever moves here; see NudgeMainTankTowardRouteNode's comment for why that's
                    // safe. v0.3.11: re-checked every retry, but NOT re-issued every retry -- it
                    // only recommands MotionMaster when the target has genuinely changed or the
                    // tank stopped without arriving. Re-issuing an identical MovePoint every retry
                    // used to reset the tank's in-progress path from scratch each time (confirmed
                    // from AzerothCore's own MotionMaster::Mutate), which is why it could look
                    // stuck even a few yards from a reachable point.
                    if (_config.traversalRouteNudgeEnabled)
                    {
                        // v0.3.10: suppress Playerbots' own "follow" strategy before nudging --
                        // confirmed via real source (FollowMasterStrategy/FollowActions.cpp) that
                        // it re-fires every AI tick and was overriding this MovePoint order. The
                        // v0.3.7 leader-distance tether stays in place as a belt-and-suspenders
                        // safety net (this call can no-op if PlayerbotAI isn't available for some
                        // reason), but this is the real fix for the fight itself.
                        // v0.4.7: this used to be the ONLY call site (see the top of
                        // TickAutonomousTraversal for why that left a tank-handoff gap) -- now a
                        // guaranteed no-op on every ordinary tick since the top-of-function call
                        // already suppressed this exact mainTank, kept here as a harmless
                        // belt-and-suspenders duplicate for this one code path.
                        if (_config.traversalSuppressFollowOnNudge)
                            SetMainTankFollowSuppressed(mainTank, state, true);
                        // v0.4.15 LIVE MC FIX: an empty scan must never become a permanent route stop.
                        // After five consecutive no-target scans (~10s at the default RetryMs), force ONE
                        // fresh MovePoint even if MotionMaster still claims the tank is moving. TickRouteProgress
                        // resets the streak on every reached node, so this only fires when a node genuinely
                        // fails to make progress rather than during normal walking.
                        bool forceRouteReissue = state.traversalNoTargetStreak >= 5 &&
                            (state.traversalNoTargetStreak % 5 == 0);
                        bool nudgeIssued = NudgeMainTankTowardRouteNode(leader, mainTank, state, node, forceRouteReissue);
                        LOG_INFO("module.wowprogression.raidleader",
                            "[RaidLeaderRouteProgress] key={} index={} state={} tank={} routeNode=({:.2f},{:.2f},{:.2f}) "
                            "commandedTarget=({:.2f},{:.2f},{:.2f}) noTargetStreak={} forceReissue={}",
                            route->key, state.routeNodeIndex, nudgeIssued ? (forceRouteReissue ? "nudge-watchdog" : "nudge") : "nudge-in-flight",
                            mainTank->GetName(), node.x, node.y, node.z,
                            state.traversalLastNudgeX, state.traversalLastNudgeY, state.traversalLastNudgeZ,
                            state.traversalNoTargetStreak, forceRouteReissue);
                    }
                }
            }
        }
        return false;
    }
    // v0.4.19 CYCLOPS RISK NODE: an authored dangerous leg changes pull policy rather than merely
    // annotating the route. The MC Flame Imp room exposed the failure mode clearly: a target was
    // accepted at ~65yd and the MT chased it through the doorway into the next packs. While the
    // CURRENT route waypoint is RISK, never issue that long commit. If the nearest target is farther
    // than RiskPullMaxDistance, advance only RiskAdvanceStepDistance along the recorded route using
    // the same navmesh-aware MovePoint helper, then rescan. Cohesion has already passed above, so the
    // raid advances as a body. Once a target is close enough, normal Playerbots pull/combat owns it.
    if (_config.traversalRiskEnabled && !lockedTarget && _config.traversalRouteAwareness)
    {
        if (RaidLeaderRoute const* riskRoute = FindRaidLeaderRouteForMap(leader->GetMapId()))
        {
            if (state.routeNodeIndex < riskRoute->nodes.size())
            {
                RaidLeaderRouteNode const& riskNode = riskRoute->nodes[state.routeNodeIndex];
                if (riskNode.type == RaidLeaderRouteNodeType::Risk)
                {
                    float targetDistance = mainTank->GetDistance(target);
                    if (targetDistance > _config.traversalRiskPullMaxDistance)
                    {
                        float dx = riskNode.x - mainTank->GetPositionX();
                        float dy = riskNode.y - mainTank->GetPositionY();
                        float dz = riskNode.z - mainTank->GetPositionZ();
                        float routeDistance = std::sqrt(dx * dx + dy * dy + dz * dz);
                        if (routeDistance > 0.1f)
                        {
                            float step = std::min(_config.traversalRiskAdvanceStepDistance, routeDistance);
                            float scale = step / routeDistance;
                            RaidLeaderRouteNode cautious = riskNode;
                            cautious.x = mainTank->GetPositionX() + dx * scale;
                            cautious.y = mainTank->GetPositionY() + dy * scale;
                            cautious.z = mainTank->GetPositionZ() + dz * scale;
                            bool issued = NudgeMainTankTowardRouteNode(leader, mainTank, state, cautious, false);
                            state.traversalRetryMs = _config.traversalRetryMs;
                            LOG_INFO("module.wowprogression.raidleader",
                                "[RaidLeaderRisk] state=controlled-approach node={} label={} tank={} target={} targetDistance={:.1f} "
                                "maxPull={:.1f} step={:.1f} routeDistance={:.1f} issued={} map={} instance={}",
                                state.routeNodeIndex, riskNode.label.empty() ? "-" : riskNode.label, mainTank->GetName(),
                                target->GetName(), targetDistance, _config.traversalRiskPullMaxDistance, step, routeDistance,
                                issued, leader->GetMapId(), leader->GetInstanceId());
                            return false;
                        }
                    }
                    LOG_INFO("module.wowprogression.raidleader",
                        "[RaidLeaderRisk] state=controlled-pull node={} tank={} target={} distance={:.1f} maxPull={:.1f}",
                        state.routeNodeIndex, mainTank->GetName(), target->GetName(), targetDistance,
                        _config.traversalRiskPullMaxDistance);
                }
            }
        }
    }

    // v0.4.27 AUTO PULL POLICY: choose how to initiate this trash pack from observable
    // geometry instead of giving every target the same pull. Risk nodes strongly bias SAFE.
    enum class AutoPullPolicy { Direct, PullBack, Safe };
    AutoPullPolicy autoPullPolicy = _config.simplifiedV05 ? AutoPullPolicy::Direct : AutoPullPolicy::PullBack;
    float autoPullDistance = mainTank->GetDistance(target);
    bool autoPullLos = mainTank->IsWithinLOSInMap(target);
    bool autoPullRisk = false;
    if (_config.traversalRouteAwareness)
        if (RaidLeaderRoute const* route = FindRaidLeaderRouteForMap(leader->GetMapId()))
            if (state.routeNodeIndex < route->nodes.size())
                autoPullRisk = route->nodes[state.routeNodeIndex].type == RaidLeaderRouteNodeType::Risk;

    // v0.4.33 PACK-SIZE AWARENESS: real headcount instead of a plain yes/no "anything nearby" --
    // see traversalAutoPullLargePackSize's header comment. autoPullCrowded keeps its exact old
    // meaning (>=1 other hostile near the target, still forces Safe policy below); autoPullLargePack
    // is new and feeds the large-pack readiness gate further down, not the policy tier itself (a
    // large pack is already a strict superset of "crowded", so it was already routed to Safe).
    uint32 nearbyHostileCount = CountNearbyHostiles(mainTank, target, _config.traversalAutoPullNearbyHostileRadius,
        _config.traversalAutoPullLargePackSize);
    bool autoPullCrowded = nearbyHostileCount >= 1;
    bool autoPullLargePack = nearbyHostileCount >= _config.traversalAutoPullLargePackSize;
    // v0.4.34 observability -- see traversalLargestPackSeen's header comment. Read-only telemetry,
    // does not feed any decision.
    if (nearbyHostileCount > state.traversalLargestPackSeen)
        state.traversalLargestPackSeen = nearbyHostileCount;

    if (_config.traversalAutoPullEnabled)
    {
        if (autoPullRisk || !autoPullLos || autoPullCrowded || autoPullDistance >= _config.traversalAutoPullSafeDistance)
            autoPullPolicy = AutoPullPolicy::Safe;
        else if (autoPullDistance <= _config.traversalAutoPullDirectMaxDistance)
            autoPullPolicy = AutoPullPolicy::Direct;
        else
            autoPullPolicy = AutoPullPolicy::PullBack;
    }
    else if (_config.simplifiedV05)
    {
        // v0.5 has one deliberately small eligibility rule in place of the legacy adaptive
        // policy stack: never hand Playerbots a target it must path around a blind corner to
        // reach, and do not commit to a detected large pack from beyond the normal safe range.
        // Both cases advance along the authored route below and rescan from the new tank position.
        autoPullPolicy = (!autoPullLos ||
            (autoPullLargePack && autoPullDistance > _config.traversalAutoPullSafeDistance))
            ? AutoPullPolicy::Safe : AutoPullPolicy::Direct;
    }

    char const* autoPullPolicyName = autoPullPolicy == AutoPullPolicy::Direct ? "direct" :
        (autoPullPolicy == AutoPullPolicy::Safe ? "safe" : "pull-back");

    // v0.4.36: if the stall-force-through flag is still armed here, the Cohesion gate above either
    // wasn't the blocker or already ran cohesive this tick -- consume it now and skip the cautious-
    // approach hold below entirely, falling through to commit the pull despite distance/LOS. This is
    // the second (and last) place per stall trip that can consume the flag; between the two, whichever
    // gate is actually the one holding things up on a given tick is the one that breaks. Real fix for
    // the underlying tug-of-war is the Cohesion bypass above -- this is the backstop for cases where
    // Safe-approach itself is the sole blocker.
    if (_config.traversalStallForceThroughEnabled && state.traversalStallForceThrough &&
        _config.traversalAutoPullEnabled && autoPullPolicy == AutoPullPolicy::Safe &&
        (!autoPullLos || autoPullDistance > _config.traversalAutoPullSafeDistance))
    {
        state.traversalStallForceThrough = false;
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderPull] policy=safe state=force-through target={} distance={:.1f} los={} map={} instance={}",
            target->GetName(), autoPullDistance, autoPullLos, leader->GetMapId(), leader->GetInstanceId());
        Tell(leader, "Pull approach: forcing through a stalled hold so traversal doesn't stay stuck.");
    }
    // SAFE with no LOS or a long/risky target does not commit to the pull yet. Advance only a
    // short navmesh-aware step toward the authored route node and re-evaluate LOS/distance.
    else if ((_config.traversalAutoPullEnabled || _config.simplifiedV05) && !lockedTarget &&
        autoPullPolicy == AutoPullPolicy::Safe &&
        (!autoPullLos || autoPullDistance > _config.traversalAutoPullSafeDistance))
    {
        if (_config.simplifiedV05)
        {
            if (state.traversalSafeApproachTargetGuid != target->GetGUID())
            {
                state.traversalSafeApproachTargetGuid = target->GetGUID();
                state.traversalSafeApproachAttempts = 0;
            }

            ++state.traversalSafeApproachAttempts;
            if (state.traversalSafeApproachAttempts > 6)
            {
                state.traversalStuckCooldowns[target->GetGUID()] = _config.traversalStuckCooldownMs;
                LOG_INFO("module.wowprogression.raidleader",
                    "[RaidLeaderPull] policy=safe state=abandon-unreachable target={} distance={:.1f} "
                    "los={} attempts={} cooldownMs={} routeIndex={} map={} instance={}",
                    target->GetName(), autoPullDistance, autoPullLos,
                    state.traversalSafeApproachAttempts, _config.traversalStuckCooldownMs,
                    state.routeNodeIndex, leader->GetMapId(), leader->GetInstanceId());
                state.traversalSafeApproachTargetGuid = ObjectGuid::Empty;
                state.traversalSafeApproachAttempts = 0;
                state.traversalRetryMs = _config.traversalRetryMs;
                return false;
            }
        }

        if (_config.traversalRouteAwareness)
            if (RaidLeaderRoute const* route = FindRaidLeaderRouteForMap(leader->GetMapId()))
                if (state.routeNodeIndex < route->nodes.size())
                {
                    RaidLeaderRouteNode const& node = route->nodes[state.routeNodeIndex];
                    float dx = node.x - mainTank->GetPositionX();
                    float dy = node.y - mainTank->GetPositionY();
                    float dz = node.z - mainTank->GetPositionZ();
                    float routeDistance = std::sqrt(dx * dx + dy * dy + dz * dz);
                    if (routeDistance > 0.1f)
                    {
                        float step = std::min(_config.traversalAutoPullSafeAdvanceStepDistance, routeDistance);
                        float scale = step / routeDistance;
                        RaidLeaderRouteNode cautious = node;
                        cautious.x = mainTank->GetPositionX() + dx * scale;
                        cautious.y = mainTank->GetPositionY() + dy * scale;
                        cautious.z = mainTank->GetPositionZ() + dz * scale;
                        bool issued = NudgeMainTankTowardRouteNode(leader, mainTank, state, cautious, false);
                        state.traversalRetryMs = _config.traversalRetryMs;
                        LOG_INFO("module.wowprogression.raidleader",
                            "[RaidLeaderPull] policy=safe state=approach target={} distance={:.1f} los={} crowded={} risk={} nearbyCount={} step={:.1f} issued={} map={} instance={}",
                            target->GetName(), autoPullDistance, autoPullLos, autoPullCrowded, autoPullRisk, nearbyHostileCount, step, issued,
                            leader->GetMapId(), leader->GetInstanceId());
                        return false;
                    }
                }

        // Supported v0.5 raids are route-driven. If the current route point cannot advance for
        // some reason, holding and rescanning is safer than giving Playerbots permission to solve
        // a no-LOS path by charging through unseen packs.
        if (_config.simplifiedV05)
        {
            state.traversalRetryMs = _config.traversalRetryMs;
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderPull] policy=safe state=hold-no-approach target={} distance={:.1f} "
                "los={} largePack={} map={} instance={}",
                target->GetName(), autoPullDistance, autoPullLos, autoPullLargePack,
                leader->GetMapId(), leader->GetInstanceId());
            return false;
        }
    }

    LOG_INFO("module.wowprogression.raidleader",
        "[RaidLeaderPull] policy={} state=selected target={} distance={:.1f} los={} crowded={} risk={} nearbyCount={} largePack={} map={} instance={}",
        autoPullPolicyName, target->GetName(), autoPullDistance, autoPullLos, autoPullCrowded, autoPullRisk,
        nearbyHostileCount, autoPullLargePack, leader->GetMapId(), leader->GetInstanceId());

    state.traversalNoTargetStreak = 0;

    // v0.3.9: start (or refresh) the stuck-timeout clock only when this is a genuinely new lock --
    // re-attempts on the already-locked target must not keep pushing the timeout back out.
    if (!lockedTarget)
        state.traversalTargetLockedAtMs = state.traversalElapsedMs;

    // A catalog boss takes priority over generic trash handling. Selecting it makes the normal
    // encounter detector pick it up on the next coordinator tick, preserving encounter order/policies.
    if (RaidLeaderProfile const* bossProfile = FindRaidLeaderProfile(target->GetName()))
    {
        leader->SetSelection(target->GetGUID());
        state.traversalTargetGuid = target->GetGUID();
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderTraverse] state=boss-acquired target={} entry={} profile={} tank={} distance={}",
            target->GetName(), target->GetEntry(), bossProfile->key,
            mainTank->GetName(), mainTank->GetDistance(target));
        return true;
    }

    leader->SetSelection(target->GetGUID());

    // v0.3.12 LIVE-TEST FIX (2026-08-29): once a target is already locked (this is a retry, not a
    // fresh acquisition), do NOT re-issue the pull. Live-tested right after v0.3.11: the same
    // Molten Giant got "accepted" and dragged back six times in eleven seconds, distances bouncing
    // (51 -> 38 -> 48 -> 60 -> 66 -> 46y) instead of closing -- never actually settling into combat.
    // Two confirmed, compounding causes, both from re-calling this every retry on an unresolved
    // lock:
    //   1. mod-playerbots' own PullRequestAction::Execute (PullActions.cpp) resets the bot's "pull"
    //      position anchor to wherever it currently stands, and PullStrategy::RequestPull(target,
    //      resetTime=true) resets its own internal pull-attempt clock -- every retry re-anchored
    //      and re-timed a pull that was already in progress, on top of DragMainTankTowardLeader
    //      tugging it 12y back toward the leader right after, which is what produced the bouncing
    //      distances (chase forward, get dragged back, re-anchor from the new spot, repeat).
    //   2. The accepted-branch below resets state.traversalElapsedMs to 0 on every accepted pull.
    //      Since the v0.3.9 stuck-timeout above compares elapsedMs against the lock time, resetting
    //      it every ~2s on each retry meant "how long has this been stuck" could never exceed one
    //      retry cycle no matter how many retries happened -- silently defeating the very
    //      stuck-timeout that was supposed to catch exactly this. That timeout is only reliable if
    //      elapsedMs is left alone once a target is actually locked.
    // Once locked, just wait: Playerbots' own pull/combat AI is already working the target, and the
    // stuck-timeout above is the correct, sole authority on giving up on it.
    if (lockedTarget)
    {
        state.traversalRetryMs = _config.traversalRetryMs;
        return false;
    }

    // v0.4.33 LARGE-PACK READINESS GATE: generalizes the Flame Imp room's lesson (a real linked
    // pack chain-aggros regardless of which single mob gets pulled -- see v0.4.29's own comment on
    // why no client-side pull heuristic can prevent that) into a reusable safety check instead of
    // more room-specific hardcoding, per this session's own direction ("build our auto safety tests
    // around the imps... good footing... carrying on in ways you see best for the automation
    // mission goal"). A detected large pack requires the raid to be closer to full health/mana than
    // the general between-pack traversalRequireRecovery floor demands before Raid Leader commits to
    // it -- reuses ComputeTraversalRecovery (now parameterized, see its own comment) rather than a
    // parallel mechanism. Only holds THIS pull (same "arm a retry, return false" pattern as the
    // Safe cautious-approach branch above); it never pauses the whole flow. Bosses are unaffected --
    // this sits after the boss-acquired branch already returned above, and after the lockedTarget
    // check, so it only ever gates a genuinely NEW trash pull decision.
    if (_config.traversalAutoPullEnabled && autoPullLargePack && _config.traversalAutoPullLargePackReadinessGate)
    {
        RaidLeaderTraversalRecovery packRecovery = ComputeTraversalRecovery(leader,
            _config.traversalAutoPullLargePackMinHealthPct, _config.traversalAutoPullLargePackMinManaPct);
        if (!packRecovery.ok)
        {
            if (!state.traversalLargePackNotified)
            {
                LOG_INFO("module.wowprogression.raidleader",
                    "[RaidLeaderPull] state=large-pack-hold target={} nearbyCount={} belowHealth={} belowMana={} "
                    "requiredHealthPct={} requiredManaPct={} map={} instance={}",
                    target->GetName(), nearbyHostileCount, packRecovery.belowHealthCount, packRecovery.belowManaCount,
                    _config.traversalAutoPullLargePackMinHealthPct, _config.traversalAutoPullLargePackMinManaPct,
                    leader->GetMapId(), leader->GetInstanceId());
                Tell(leader, "Traversal: large pack detected near " + std::string(target->GetName()) +
                    " (" + std::to_string(nearbyHostileCount) + "+ hostiles) -- holding for the raid to "
                    "top off health/mana before committing.");
                state.traversalLargePackNotified = true;
                ++state.traversalLargePackHoldCount;
            }
            state.traversalRetryMs = _config.traversalRetryMs;
            return false;
        }
        state.traversalLargePackNotified = false;
    }

    // v0.4.35 FRONT GUARD (user idea: "main tank to be in front of raid with the mob so group
    // should be behind main tank"): before committing, confirm no managed raid member is genuinely
    // closer to the pull target than the Main Tank -- if one is, they'd take the opening hit/cleave
    // first. Deliberately does not move anyone itself; it holds (same arm-a-retry pattern as the
    // gates above) and lets the already-running TickTraversalFollowerGlide bring stragglers back
    // behind the tank on its own, then re-checks next retry. Never applies to catalog boss pulls
    // (this whole function only runs on a trash-pull decision, after the boss-acquired branch above
    // already returned).
    if (_config.traversalAutoPullEnabled && _config.traversalAutoPullFrontGuardEnabled)
    {
        Player* aheadMember = nullptr;
        float aheadMemberDistance = 0.0f;
        float tankDistanceToTarget = 0.0f;
        if (FindRaidMemberAheadOfMainTank(leader, mainTank, target, _config.traversalAutoPullFrontGuardTolerance,
            aheadMember, aheadMemberDistance, tankDistanceToTarget))
        {
            // v0.4.40: unlike Cohesion's hold and the Safe cautious-approach nudge, this gate never
            // checked traversalStallForceThrough -- so nothing FindRaidMemberAheadOfMainTank ever
            // flagged (a caster/totem-dropper who front-guard's own criterion catches but
            // follower-glide's own, unrelated straggler logic never moves) could hold indefinitely
            // with no escape at all. Same pattern as the other two gates: consume the flag and let
            // this one pull through rather than holding again.
            if (_config.traversalStallForceThroughEnabled && state.traversalStallForceThrough)
            {
                state.traversalStallForceThrough = false;
                LOG_INFO("module.wowprogression.raidleader",
                    "[RaidLeaderPull] state=front-guard-force-through target={} member={} map={} instance={}",
                    target->GetName(), aheadMember->GetName(), leader->GetMapId(), leader->GetInstanceId());
                Tell(leader, "Pull approach: forcing through a stalled front-guard hold so traversal doesn't stay stuck.");
                state.traversalFrontGuardNotified = false;
            }
            else
            {
                if (!state.traversalFrontGuardNotified)
                {
                    LOG_INFO("module.wowprogression.raidleader",
                        "[RaidLeaderPull] state=front-guard-hold target={} member={} memberDistance={:.1f} "
                        "tankDistance={:.1f} tolerance={:.1f} map={} instance={}",
                        target->GetName(), aheadMember->GetName(), aheadMemberDistance, tankDistanceToTarget,
                        _config.traversalAutoPullFrontGuardTolerance, leader->GetMapId(), leader->GetInstanceId());
                    Tell(leader, "Traversal: " + std::string(aheadMember->GetName()) + " is ahead of the Main Tank "
                        "toward " + std::string(target->GetName()) + " -- holding the pull so the raid can settle in "
                        "behind the tank first.");
                    state.traversalFrontGuardNotified = true;
                    ++state.traversalFrontGuardHoldCount;
                }
                state.traversalRetryMs = _config.traversalRetryMs;
                return false;
            }
        }
        else
            state.traversalFrontGuardNotified = false;
    }

    // v0.4.36 TARGET VOLATILITY GUARD (user proposal, refined across two messages: "wonder if we can
    // detect moving mob cords, than its all auto no manual correction needed" / "yea need tolerance
    // though core hound move a little, but lava surgers for example charge around so if cord change
    // by big amount wait for pull 10 seconds ? what you think"): sliding-window check on the pull
    // TARGET itself (not the tank/raid -- FrontGuard above already covers that). Compares the
    // target's position at this check to its position at the PREVIOUS check, not a fixed origin --
    // see traversalAutoPullVolatilityToleranceDistance's own comment for why. A jump beyond tolerance
    // (a charging Lava Surger) holds up to VolatilityMaxHoldMs (the user's own "10 seconds"), then
    // forces through regardless so this can never become an indefinite wait -- ordinary slow drift
    // (a wandering Core Hound) never trips it at all. Applies to any autoPullPolicy, never to bosses
    // (this whole function only runs on a trash-pull decision, after the boss-acquired branch above
    // already returned).
    if (_config.traversalAutoPullEnabled && _config.traversalAutoPullVolatilityGuardEnabled)
    {
        ObjectGuid targetGuid = target->GetGUID();
        if (state.traversalTargetVolatilityGuid != targetGuid)
        {
            // Newly watched target -- no prior observation yet to compare against, so nothing to
            // hold on this check. Establish the baseline for the NEXT check.
            state.traversalTargetVolatilityGuid = targetGuid;
            state.traversalTargetVolatilityLastX = target->GetPositionX();
            state.traversalTargetVolatilityLastY = target->GetPositionY();
            state.traversalTargetVolatilityLastZ = target->GetPositionZ();
            state.traversalTargetVolatilityHoldMs = 0;
            state.traversalTargetVolatilityNotified = false;
        }
        else
        {
            float dx = target->GetPositionX() - state.traversalTargetVolatilityLastX;
            float dy = target->GetPositionY() - state.traversalTargetVolatilityLastY;
            float dz = target->GetPositionZ() - state.traversalTargetVolatilityLastZ;
            float moved = std::sqrt(dx * dx + dy * dy + dz * dz);
            // Slide the window forward regardless of outcome -- every check compares against the
            // MOST RECENT prior check, not the original position, so slow continuous drift never
            // accumulates into a false trip.
            state.traversalTargetVolatilityLastX = target->GetPositionX();
            state.traversalTargetVolatilityLastY = target->GetPositionY();
            state.traversalTargetVolatilityLastZ = target->GetPositionZ();

            if (moved > _config.traversalAutoPullVolatilityToleranceDistance)
            {
                state.traversalTargetVolatilityHoldMs += elapsed;
                if (state.traversalTargetVolatilityHoldMs < _config.traversalAutoPullVolatilityMaxHoldMs)
                {
                    if (!state.traversalTargetVolatilityNotified)
                    {
                        LOG_INFO("module.wowprogression.raidleader",
                            "[RaidLeaderPull] state=volatility-hold target={} moved={:.1f} tolerance={:.1f} "
                            "holdMs={} maxHoldMs={} map={} instance={}",
                            target->GetName(), moved, _config.traversalAutoPullVolatilityToleranceDistance,
                            state.traversalTargetVolatilityHoldMs, _config.traversalAutoPullVolatilityMaxHoldMs,
                            leader->GetMapId(), leader->GetInstanceId());
                        Tell(leader, std::string(target->GetName()) +
                            " is moving erratically -- holding the pull briefly to let it settle.");
                        state.traversalTargetVolatilityNotified = true;
                        ++state.traversalTargetVolatilityHoldCount;
                    }
                    state.traversalRetryMs = _config.traversalRetryMs;
                    return false;
                }

                // Held the full cap with no settling -- force through rather than wait indefinitely,
                // per explicit user direction not to let a wait-for-pull condition block the flow.
                LOG_INFO("module.wowprogression.raidleader",
                    "[RaidLeaderPull] state=volatility-force-through target={} moved={:.1f} holdMs={} map={} instance={}",
                    target->GetName(), moved, state.traversalTargetVolatilityHoldMs, leader->GetMapId(), leader->GetInstanceId());
                Tell(leader, std::string(target->GetName()) + " is still moving -- pulling anyway rather than waiting longer.");
            }
            state.traversalTargetVolatilityHoldMs = 0;
            state.traversalTargetVolatilityNotified = false;
        }
    }

    // v0.4.28 last-moment interlock: re-check immediately before committing the pull.
    if (IsManagedRaidInCombat(leader) || mainTank->IsInCombat() || target->IsInCombat())
    {
        DivertMainTankToActiveAggro(leader, state, mainTank, target);
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderPull] state=interrupted reason=pre-pull-combat target={} tank={} action=discard-and-rescan map={} instance={}",
            target->GetName(), mainTank->GetName(), leader->GetMapId(), leader->GetInstanceId());
        state.traversalTargetGuid = ObjectGuid::Empty;
        state.traversalTargetLockedAtMs = 0;
        state.traversalPullFailures = 0;
        state.traversalRetryMs = 0;
        state.traversalCombatSeen = true;
        state.traversalQuietMs = 0;
        RestoreCombatFollowerGlideFollow(state);
        return true;
    }

    RaidLeaderReadiness readiness;
    readiness.mainTankGuid = mainTank->GetGUID();

    state.traversalSafeApproachTargetGuid = ObjectGuid::Empty;
    state.traversalSafeApproachAttempts = 0;

    // Playerbots' pull strategy records the tank's current location and deliberately returns to it
    // after contact. That is useful for isolating a crowded/no-LOS pack, but it creates the exact
    // fixed-distance run-back v0.5 is meant to remove from an ordinary safe pull. An isolated,
    // visible target therefore uses Playerbots' direct attack seam: it establishes combat without
    // creating a pull-position anchor. Once combat begins the strict yield still applies.
    bool directEngage = _config.simplifiedV05 && autoPullLos && !autoPullCrowded;
    bool accepted = IssueMainTankPull(leader, state, target, readiness, directEngage);

    LOG_INFO("module.wowprogression.raidleader",
        "[RaidLeaderTraverse] state=trash-pull mode={} target={} entry={} targetGuid={} tank={} accepted={} distance={} "
        "map={} instance={}",
        directEngage ? "direct-engage" : "isolation-pull", target->GetName(), target->GetEntry(),
        target->GetGUID().ToString(), mainTank->GetName(),
        accepted, mainTank->GetDistance(target), leader->GetMapId(), leader->GetInstanceId());

    if (accepted)
    {
        // v0.4.38 hard-lock fix, direct user report ("a tank selects a target and hard locks onto
        // it"): this assignment used to run UNCONDITIONALLY right after IssueMainTankPull returned,
        // regardless of accepted. The existing if (lockedTarget) short-circuit (v0.3.9) fires on ANY
        // locked guid, so a REJECTED pull was locking the target for up to the full
        // PullStuckTimeoutMs (12s default) before anything could retry or re-evaluate -- the literal
        // mechanism behind the hard lock. Now only an ACCEPTED pull locks at all; a rejection falls
        // through with no lock, so the very next retry (traversalRetryMs, 2s default) re-evaluates
        // fresh instead of waiting out a stuck-timeout a rejection was never supposed to trigger.
        state.traversalTargetGuid = target->GetGUID();
        state.traversalElapsedMs = 0;
        // v0.4.40, root-caused from a live log the user shared showing a SINGLE accepted pull
        // (accepted=true, logged once) followed by the same target being re-logged as "selected"
        // every retry cycle for 45+ seconds straight with zero stuck-recovery ever firing.
        // traversalTargetLockedAtMs is stamped from traversalElapsedMs BEFORE this branch runs (at
        // the moment of selection, prior to knowing accept/reject) -- but traversalElapsedMs itself
        // resets to 0 right above, in this same tick, on every accepted pull. Left unsynced, the
        // stuck-timeout's own pendingMs = traversalElapsedMs - traversalTargetLockedAtMs clamps to 0
        // (via its own >= guard) for as long as it takes the freshly-reset elapsedMs to climb back
        // past whatever traversalTargetLockedAtMs had already accumulated before this pull -- which
        // can be tens of seconds into a real run, silently defeating PullStuckTimeoutMs for that
        // whole stretch. Resetting both together here keeps them on the same clock from the moment
        // of acceptance, so a genuinely stuck accepted pull is caught within the real, configured
        // PullStuckTimeoutMs instead of an unpredictable multiple of it.
        state.traversalTargetLockedAtMs = 0;
        state.traversalPullFailures = 0;
        state.traversalRetryMs = _config.traversalRetryMs;
        // v0.3.7: drag the pull partway back toward the leader -- see DragMainTankTowardLeader.
        // Trash only; catalog boss pulls return earlier above and never reach this branch.
        //
        // v0.4 PHASE 2 HOTFIX 2 (2026-08-30, live-test finding): skip this entirely while
        // spectating. This mechanic was built and tuned back when RouteNudgeMaxLeaderDistance
        // (section 9, v0.3.7) kept the Main Tank clamped near the leader, so a 12yd tug was a
        // small "keep the fight tight" correction. Phase 1 removed that clamp -- the tank can now
        // be hundreds of yards from a stationary, spectating leader -- but this call was never
        // revisited, so it kept firing unconditionally on every accepted trash pull, always
        // tugging toward wherever the leader currently is. Live-tested 2026-08-30: with the
        // leader spectating far behind, this produced exactly "tank seems to pull and run back" --
        // a real, repeated retreat toward the human on every single pack, directly fighting the
        // whole point of the Phase 1/2 redesign (unclamped, tank-led travel with the raid trailing
        // the tank, not the human). Spectate mode means the leader is explicitly not meant to be a
        // positional anchor for the raid anymore, so the drag-back's premise doesn't hold there.
        // Normal (non-spectate) play keeps this exactly as before -- there the human genuinely is
        // expected to be near the group, so tugging the pull toward them still makes sense.
        if (_config.traversalAutoPullEnabled)
        {
            // v0.4.32: Safe's retreat now only fires when the pull was ALSO flagged crowded
            // (autoPullCrowded, computed above) -- a real second hostile detected near the pull
            // target -- not merely because the policy landed on Safe for distance/LOS/Risk-node
            // reasons alone. See traversalAutoPullSafeRetreatDistance's header comment.
            float retreat = (autoPullPolicy == AutoPullPolicy::Safe && autoPullCrowded) ? _config.traversalAutoPullSafeRetreatDistance :
                (autoPullPolicy == AutoPullPolicy::PullBack ? _config.traversalAutoPullBackRetreatDistance : 0.0f);
            bool retreated = retreat > 0.0f && RetreatMainTankAlongTrail(mainTank, state, retreat);
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderPull] policy={} crowded={} state=accepted target={} retreat={:.1f} trailRetreat={} tank={}",
                autoPullPolicyName, autoPullCrowded, target->GetName(), retreat, retreated, mainTank->GetName());
        }
        else if (_config.traversalPullDragBackDistance > 0.0f && !state.spectating)
            DragMainTankTowardLeader(leader, mainTank, _config.traversalPullDragBackDistance);
        return true;
    }

    ++state.traversalPullFailures;
    state.traversalRetryMs = _config.traversalRetryMs;
    if (state.traversalPullFailures >= 3)
    {
        LOG_ERROR("module.wowprogression.raidleader",
            "[RaidLeaderTraverse] state=paused reason=pull-rejected target={} entry={} failures={}",
            target->GetName(), target->GetEntry(), state.traversalPullFailures);
        TransitionFlow(leader, state, RaidLeaderFlowPhase::Paused, "traversal-pull-rejected",
            nullptr, target, nullptr, "three consecutive Main Tank pull rejections");
        Tell(leader, "Traversal paused: Main Tank rejected three trash pulls.");
    }
    return accepted;
}

bool RaidLeaderEngine::IssueMainTankPull(Player* leader, RaidLeaderState& state, Creature* boss,
    RaidLeaderReadiness const& readiness, bool directEngage)
{
    if (!leader || !boss || readiness.mainTankGuid.IsEmpty())
    {
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderPull] state=command-rejected reason=missing-context leader={} boss={} tankGuid={}",
            leader ? leader->GetName() : "none", boss ? boss->GetName() : "none",
            readiness.mainTankGuid.ToString());
        return false;
    }

    // v0.3.4 (.raidleader spectate): a spectating leader isn't expected to have the boss selected
    // (see EvaluateFlowReadiness) -- everything else about the pull (Main Tank identity/state,
    // readiness) is unaffected.
    if (!state.spectating && leader->GetSelectedUnit() != boss)
    {
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderPull] state=command-rejected reason=leader-selection boss={} leader={}",
            boss->GetName(), leader->GetName());
        return false;
    }

    Player* mainTank = ObjectAccessor::FindConnectedPlayer(readiness.mainTankGuid);
    if (!mainTank || !mainTank->IsAlive() || mainTank->IsInCombat() ||
        mainTank->GetMapId() != leader->GetMapId() ||
        mainTank->GetInstanceId() != leader->GetInstanceId())
    {
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderPull] state=command-rejected reason=tank-state boss={} tank={} alive={} combat={} map={} instance={}",
            boss->GetName(), mainTank ? mainTank->GetName() : "none", mainTank && mainTank->IsAlive(),
            mainTank && mainTank->IsInCombat(), mainTank ? mainTank->GetMapId() : 0,
            mainTank ? mainTank->GetInstanceId() : 0);
        return false;
    }

    PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(mainTank);
    if (!ai || !PlayerbotAI::IsMainTank(mainTank))
    {
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderPull] state=command-rejected reason=tank-ai-role boss={} tank={} ai={} mainTankRole={}",
            boss->GetName(), mainTank->GetName(), ai != nullptr, PlayerbotAI::IsMainTank(mainTank));
        return false;
    }

    char const* action = directEngage ? "attack my target" : "pull my target";
    bool accepted = ai->DoSpecificAction(action,
        Event(directEngage ? "raidleader-direct-engage" : "raidleader-pull", "", leader), true);
    if (accepted)
        state.flow.pullerGuid = mainTank->GetGUID();
    else
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderPull] state=command-rejected reason=action-declined boss={} tank={} action={} distance={}",
            boss->GetName(), mainTank->GetName(), action, mainTank->GetDistance(boss));
    return accepted;
}

Player* RaidLeaderEngine::FindRazorgoreOrbController(Player* leader, Creature* boss) const
{
    if (!leader || !boss || !leader->GetGroup())
        return nullptr;

    Player* best = nullptr;
    uint8 bestPriority = 0xFF;
    float bestDistance = std::numeric_limits<float>::max();
    for (GroupReference* ref = leader->GetGroup()->GetFirstMember(); ref; ref = ref->next())
    {
        Player* member = ref->GetSource();
        if (!member || member == leader || !member->IsAlive() || member->GetPet() ||
            member->HasAura(23958) || PlayerbotAI::IsMainTank(member) ||
            member->GetMapId() != leader->GetMapId() ||
            member->GetInstanceId() != leader->GetInstanceId())
            continue;

        PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(member);
        if (!ai)
            continue;

        BotRoles roles = AiFactory::GetPlayerRoles(member);
        bool healer = roles & BOT_ROLE_HEALER;
        uint8 priority = healer ? 2 : (PlayerbotAI::IsRanged(member) ? 0 : 1);
        float distance = member->GetDistance(boss);
        if (!best || priority < bestPriority || (priority == bestPriority && distance < bestDistance))
        {
            best = member;
            bestPriority = priority;
            bestDistance = distance;
        }
    }
    return best;
}

void RaidLeaderEngine::SetScriptedControllerCombatPassive(Player* controller,
    RaidLeaderState& state, bool passive) const
{
    if (!controller)
        return;
    PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(controller);
    if (!ai)
        return;

    if (passive)
    {
        if (!ai->HasStrategy("passive", BOT_STATE_COMBAT))
        {
            ai->ChangeStrategy("+passive", BOT_STATE_COMBAT);
            state.scriptedControllerCombatPassiveApplied.insert(controller->GetGUID());
        }
        return;
    }

    if (state.scriptedControllerCombatPassiveApplied.erase(controller->GetGUID()))
        ai->ChangeStrategy("-passive", BOT_STATE_COMBAT);
}

void RaidLeaderEngine::RestoreScriptedControllerCombatControl(RaidLeaderState& state) const
{
    for (ObjectGuid const& guid : state.scriptedControllerCombatPassiveApplied)
        if (Player* controller = ObjectAccessor::FindConnectedPlayer(guid))
            if (PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(controller))
                ai->ChangeStrategy("-passive", BOT_STATE_COMBAT);
    state.scriptedControllerCombatPassiveApplied.clear();
}

bool RaidLeaderEngine::TickScriptedEncounterActivation(Player* leader, RaidLeaderState& state,
    Creature* boss, RaidLeaderProfile const& profile, RaidLeaderEncounterStep const& encounter,
    uint32 elapsed)
{
    if (!leader || !boss || encounter.activation == RaidLeaderEncounterActivation::None)
        return false;

    state.flow.scriptedActionCooldownMs = elapsed >= state.flow.scriptedActionCooldownMs ? 0 :
        state.flow.scriptedActionCooldownMs - elapsed;
    if (state.flow.phaseElapsedMs >= _config.flowScriptedActivationTimeoutMs)
    {
        std::string detail = "encounter activation did not complete inside its safety window";
        if (encounter.activation == RaidLeaderEncounterActivation::RazorgoreOrbAndEggs)
        {
            if (!state.flow.scriptedObjectiveDetected)
                detail = "mandatory Orb of Domination was not detected";
            else if (state.flow.scriptedControllerGuid.IsEmpty())
                detail = "no eligible Orb of Domination controller was available";
            else
                detail = "Razorgore control was not confirmed before the activation timeout";
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderActivation] encounter=razorgore state=progression-blocked reason={} attempts={}/{}",
                detail, state.flow.scriptedInteractionAttemptCount,
                _config.flowScriptedInteractionMaxAttempts);
        }
        TransitionFlow(leader, state, RaidLeaderFlowPhase::Paused, "scripted-activation-timeout",
            &profile, boss, nullptr, detail);
        Tell(leader, "Scripted start timed out for " + profile.bossName + ".");
        return true;
    }

    if (encounter.activation == RaidLeaderEncounterActivation::RagnarosMajordomoGossip)
    {
        // The real activation was performed before Ragnaros existed, at the final route gate.
        // Once his intro makes him aggressive, the core calls DoZoneInCombat and the normal
        // combat transition hands all movement and fighting to Playerbots.
        if (boss->IsInCombat())
            TransitionFlow(leader, state, RaidLeaderFlowPhase::Combat, "scripted-start-complete",
                &profile, boss);
        return true;
    }

    if (encounter.activation == RaidLeaderEncounterActivation::NefarianGossip)
    {
        // Victor Nefarius was already used at the authored route gate before Nefarian existed.
        // The add phase belongs to Playerbots; when Nefarian appears, wait for his core script to
        // establish combat rather than issuing a second fabricated start.
        if (boss->IsInCombat())
            TransitionFlow(leader, state, RaidLeaderFlowPhase::Combat, "scripted-start-complete",
                &profile, boss);
        return true;
    }

    if (encounter.activation == RaidLeaderEncounterActivation::VaelastraszGossip)
    {
        if (boss->IsInCombat())
        {
            if (!state.flow.scriptedEncounterStartedLogged)
            {
                state.flow.scriptedEncounterStartedLogged = true;
                LOG_INFO("module.wowprogression.raidleader",
                    "[RaidLeaderActivation] encounter=vaelastrasz state=encounter-started bossGuid={} combat=true",
                    boss->GetGUID().ToString());
            }
            TransitionFlow(leader, state, RaidLeaderFlowPhase::Combat, "scripted-start-complete",
                &profile, boss);
            return true;
        }

        Player* controller = FindMainTankBot(leader);
        if (!controller || !controller->IsAlive())
            return true;

        state.flow.scriptedControllerGuid = controller->GetGUID();
        if (!boss->HasNpcFlag(UNIT_NPC_FLAG_GOSSIP))
        {
            if (!state.flow.scriptedControlConfirmed)
            {
                state.flow.scriptedControlConfirmed = true;
                state.flow.phaseElapsedMs = 0;
                LOG_INFO("module.wowprogression.raidleader",
                    "[RaidLeaderActivation] encounter=vaelastrasz state=interaction-success controller={} "
                    "attempts={} gossipRemoved=true source={}",
                    controller->GetName(), state.flow.scriptedInteractionAttemptCount,
                    state.flow.scriptedStartIssued ? "raid-leader" : "external");
                Tell(leader, "Vaelastrasz accepted the dialogue. Holding formation through his introduction.");
            }
            TickTraversalFormation(leader, state, controller);
            return true;
        }

        RaidLeaderInteractionDecision decision = EvaluateRaidLeaderInteraction(false,
            state.flow.scriptedStartIssued, state.flow.scriptedActionCooldownMs,
            state.flow.scriptedInteractionAttemptCount, _config.flowScriptedInteractionMaxAttempts);
        if (decision == RaidLeaderInteractionDecision::Block)
        {
            std::ostringstream detail;
            detail << "Vaelastrasz dialogue failed after "
                   << state.flow.scriptedInteractionAttemptCount << " attempts";
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderActivation] encounter=vaelastrasz state=progression-blocked reason={}",
                detail.str());
            TransitionFlow(leader, state, RaidLeaderFlowPhase::Paused, "mandatory-interaction-failed",
                &profile, boss, nullptr, detail.str());
            Tell(leader, "Vaelastrasz progression blocked: encounter dialogue was not accepted.");
            return true;
        }
        if (decision == RaidLeaderInteractionDecision::Retry)
        {
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderActivation] encounter=vaelastrasz state=interaction-failure "
                "controller={} retry={}/{} action=reposition",
                controller->GetName(), state.flow.scriptedInteractionAttemptCount,
                _config.flowScriptedInteractionMaxAttempts);
            state.flow.scriptedStartIssued = false;
            controller->GetMotionMaster()->Clear();
            controller->GetMotionMaster()->MovePoint(0, boss->GetPositionX(), boss->GetPositionY(),
                boss->GetPositionZ());
            state.flow.scriptedActionCooldownMs = _config.flowScriptedActionIntervalMs;
            return true;
        }
        if (state.flow.scriptedActionCooldownMs > 0)
            return true;

        if (controller->GetDistance(boss) > INTERACTION_DISTANCE)
        {
            if (!controller->isMoving())
            {
                controller->GetMotionMaster()->MovePoint(0, boss->GetPositionX(), boss->GetPositionY(),
                    boss->GetPositionZ());
                LOG_INFO("module.wowprogression.raidleader",
                    "[RaidLeaderActivation] encounter=vaelastrasz state=movement-to-dialogue "
                    "controller={} distance={:.1f}",
                    controller->GetName(), controller->GetDistance(boss));
            }
            return true;
        }

        if (!state.flow.scriptedStartIssued && boss->HasNpcFlag(UNIT_NPC_FLAG_GOSSIP))
        {
            controller->GetMotionMaster()->Clear();
            controller->StopMoving();
            controller->SetFacingToObject(boss);
            if (!TickTraversalFormation(leader, state, controller))
                return true;

            ++state.flow.scriptedInteractionAttemptCount;
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderActivation] encounter=vaelastrasz state=interaction-attempt controller={} "
                "attempt={}/{} distance={:.1f}",
                controller->GetName(), state.flow.scriptedInteractionAttemptCount,
                _config.flowScriptedInteractionMaxAttempts, controller->GetDistance(boss));

            WorldPacket gossipHello(CMSG_GOSSIP_HELLO);
            gossipHello << boss->GetGUID();
            controller->GetSession()->HandleGossipHelloOpcode(gossipHello);

            WorldPacket gossipSelect(CMSG_GOSSIP_SELECT_OPTION);
            gossipSelect << boss->GetGUID();
            gossipSelect << uint32(21334) << uint32(0);
            controller->GetSession()->HandleGossipSelectOptionOpcode(gossipSelect);
            state.flow.scriptedStartIssued = true;
            state.flow.scriptedActionCooldownMs = _config.flowScriptedActionIntervalMs;
        }
        return true;
    }

    if (encounter.activation != RaidLeaderEncounterActivation::RazorgoreOrbAndEggs)
        return false;

    InstanceScript* instance = leader->GetInstanceScript();
    if (instance && instance->GetData(2) == DONE)
    {
        TransitionFlow(leader, state, RaidLeaderFlowPhase::Combat, "razorgore-eggs-destroyed",
            &profile, boss);
        Tell(leader, "Razorgore's eggs are destroyed. Playerbots now owns Phase 2 combat.");
        return true;
    }

    ObjectGuid charmerGuid = boss->GetCharmerGUID();
    if (!charmerGuid.IsEmpty())
    {
        Player* activeController = ObjectAccessor::FindConnectedPlayer(charmerGuid);
        // The mandatory interaction is complete. Return combat ownership immediately so the
        // controller resumes ordinary Playerbots behavior if charm drops or Phase 2 starts.
        SetScriptedControllerCombatPassive(activeController, state, false);
        if (!state.flow.scriptedControlConfirmed || state.flow.scriptedControllerGuid != charmerGuid)
        {
            state.flow.scriptedControllerGuid = charmerGuid;
            state.flow.scriptedControlConfirmed = true;
            state.flow.scriptedStartIssued = false;
            state.flow.phaseElapsedMs = 0;
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderActivation] encounter=razorgore state=interaction-success controller={} "
                "controllerGuid={} attempts={} charmerConfirmed=true",
                activeController ? activeController->GetName() : "unknown", charmerGuid.ToString(),
                state.flow.scriptedInteractionAttemptCount);
            Tell(leader, (activeController ? activeController->GetName() : std::string("A raid member")) +
                " acquired control of Razorgore.");
        }
        if (boss->IsInCombat() && !state.flow.scriptedEncounterStartedLogged)
        {
            state.flow.scriptedEncounterStartedLogged = true;
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderActivation] encounter=razorgore state=encounter-started controllerGuid={} "
                "bossGuid={} combat=true",
                charmerGuid.ToString(), boss->GetGUID().ToString());
        }
    }
    else if (state.flow.scriptedControlConfirmed)
    {
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderActivation] encounter=razorgore state=control-lost previousControllerGuid={} "
            "action=select-replacement",
            state.flow.scriptedControllerGuid.ToString());
        state.flow.scriptedControlConfirmed = false;
        state.flow.scriptedStartIssued = false;
        // Keep the assignment sticky here. The validation below replaces it only if the player
        // is dead, disconnected, has a pet, or is genuinely locked out by Mind Exhaustion.
        // A one-tick gap in the charm field must not elect a different controller by itself.
    }

    GameObject* egg = state.flow.scriptedEggGuid.IsEmpty() ? nullptr :
        ObjectAccessor::GetGameObject(*boss, state.flow.scriptedEggGuid);
    if (!egg || !egg->isSpawned() || egg->getLootState() != GO_READY)
    {
        egg = FindNearestReadyRazorgoreEgg(boss);
        state.flow.scriptedEggGuid = egg ? egg->GetGUID() : ObjectGuid::Empty;
        state.flow.scriptedEggLastDistance = egg ? boss->GetDistance(egg) : 0.0f;
        state.flow.scriptedEggNoProgressCount = 0;
        state.flow.scriptedActionCooldownMs = 0;
        if (egg)
        {
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderActivation] encounter=razorgore state=egg-selected eggGuid={} distance={:.1f}",
                egg->GetGUID().ToString(), state.flow.scriptedEggLastDistance);
        }
    }
    if (!charmerGuid.IsEmpty() && egg)
    {
        // CastSpell starts Destroy Egg asynchronously. The activation loop runs more often than
        // that cast completes, so issuing it again against the still-ready egg interrupts the
        // successful cast and restarts it forever. While Razorgore owns any non-melee cast, let
        // the core finish it before Raid Leader considers movement or another egg action.
        if (boss->HasUnitState(UNIT_STATE_CASTING))
            return true;

        // Destroy Egg is a short-range vehicle-style action. Walking the controlled boss is part
        // of the Razorgore activation mechanic; it is the sole intentional movement exception
        // after aggro, and ends permanently when the instance reports that the eggs are complete.
        float distance = boss->GetDistance(egg);
        // The DBC advertises roughly ten yards, but live BWL testing shows an accepted cast at
        // 7-9 yards can complete without consuming the egg. Use a deliberately conservative
        // center-to-center execution radius so every new egg produces real physical movement.
        float castRange = 4.0f;
        if (SpellInfo const* destroyEgg = sSpellMgr->GetSpellInfo(19873))
        {
            float dbcRange = std::max(destroyEgg->GetMaxRange(false), destroyEgg->GetMaxRange(true));
            if (dbcRange > 0.0f)
                castRange = std::min(castRange, std::max(1.0f, dbcRange - 0.5f));
        }

        if (distance > castRange)
        {
            // Razorgore's combat/charm movement can leave isMoving() true even when the existing
            // motion is a chase or an obsolete egg path. Refresh on target selection, a stopped
            // spline, or bounded lack of progress; never use isMoving() as the sole gate.
            bool issueMove = false;
            if (state.flow.scriptedActionCooldownMs == 0)
            {
                bool madeProgress = distance + 0.75f < state.flow.scriptedEggLastDistance;
                state.flow.scriptedEggNoProgressCount = madeProgress ? 0 :
                    state.flow.scriptedEggNoProgressCount + 1;
                state.flow.scriptedEggLastDistance = distance;
                issueMove = !boss->isMoving() || !madeProgress ||
                    state.flow.scriptedEggNoProgressCount >= 3;
                state.flow.scriptedActionCooldownMs = _config.flowScriptedActionIntervalMs;
            }
            if (issueMove)
            {
                boss->GetMotionMaster()->Clear();
                boss->GetMotionMaster()->MovePoint(0, egg->GetPositionX(), egg->GetPositionY(),
                    egg->GetPositionZ());
                state.flow.scriptedActionCooldownMs = _config.flowScriptedActionIntervalMs;
                state.flow.scriptedEggNoProgressCount = 0;
                LOG_INFO("module.wowprogression.raidleader",
                    "[RaidLeaderActivation] encounter=razorgore state=movement-to-egg eggGuid={} "
                    "distance={:.1f} castRange={:.1f} controllerGuid={}",
                    egg->GetGUID().ToString(), distance, castRange, charmerGuid.ToString());
            }
            return true;
        }
        // CastSpell can return accepted even when the egg effect does not land at the edge of
        // its nominal range. If the same egg is still READY after the prior accepted action,
        // force a center approach instead of endlessly repeating from the same position.
        if (state.flow.scriptedEggNoProgressCount > 0 &&
            state.flow.scriptedActionCooldownMs == 0)
        {
            boss->GetMotionMaster()->Clear();
            boss->GetMotionMaster()->MovePoint(0, egg->GetPositionX(), egg->GetPositionY(),
                egg->GetPositionZ());
            state.flow.scriptedActionCooldownMs = _config.flowScriptedActionIntervalMs;
            state.flow.scriptedEggNoProgressCount = 0;
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderActivation] encounter=razorgore state=egg-cast-unconfirmed "
                "eggGuid={} distance={:.1f} action=reposition-closer",
                egg->GetGUID().ToString(), distance);
            return true;
        }
        if (state.flow.scriptedActionCooldownMs == 0)
        {
            SpellCastResult result = boss->CastSpell(egg, 19873, false);
            state.flow.scriptedActionCooldownMs = _config.flowScriptedActionIntervalMs;
            if (result == SPELL_CAST_OK)
            {
                state.flow.phaseElapsedMs = 0;
                state.flow.scriptedEggNoProgressCount = 1;
            }
            else
            {
                // A failed short-range cast must go back through positioning. This also recovers
                // from edge-of-hitbox range disagreement instead of spamming the same cast.
                boss->GetMotionMaster()->Clear();
                boss->GetMotionMaster()->MovePoint(0, egg->GetPositionX(), egg->GetPositionY(),
                    egg->GetPositionZ());
            }
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderActivation] encounter=razorgore state=egg-cast eggGuid={} distance={:.1f} "
                "castRange={:.1f} result={} success={}",
                egg->GetGUID().ToString(), distance, castRange, static_cast<uint32>(result),
                result == SPELL_CAST_OK);
        }
        return true;
    }
    if (!charmerGuid.IsEmpty())
        return true;

    GameObject* orb = boss->FindNearestGameObject(177808, 200.0f, true);
    if (!orb)
        return true;
    if (!state.flow.scriptedObjectiveDetected)
    {
        state.flow.scriptedObjectiveDetected = true;
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderActivation] encounter=razorgore state=orb-detected orbGuid={} bossGuid={} "
            "distance={:.1f} map={} instance={}",
            orb->GetGUID().ToString(), boss->GetGUID().ToString(), boss->GetDistance(orb),
            leader->GetMapId(), leader->GetInstanceId());
    }

    Player* controller = state.flow.scriptedControllerGuid.IsEmpty() ? nullptr :
        ObjectAccessor::FindConnectedPlayer(state.flow.scriptedControllerGuid);
    if (!controller || !controller->IsAlive() || controller->GetPet() || controller->HasAura(23958))
    {
        if (controller)
            SetScriptedControllerCombatPassive(controller, state, false);
        if (state.flow.scriptedStartIssued)
        {
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderActivation] encounter=razorgore state=interaction-failure reason=controller-unavailable "
                "controller={} attempts={}/{}",
                controller ? controller->GetName() : "disconnected", state.flow.scriptedInteractionAttemptCount,
                _config.flowScriptedInteractionMaxAttempts);
        }
        controller = FindRazorgoreOrbController(leader, boss);
        state.flow.scriptedControllerGuid = controller ? controller->GetGUID() : ObjectGuid::Empty;
        state.flow.scriptedStartIssued = false;
        if (controller)
        {
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderActivation] encounter=razorgore state=controller-selected controller={} "
                "controllerGuid={} distanceToOrb={:.1f}",
                controller->GetName(), controller->GetGUID().ToString(), controller->GetDistance(orb));
        }
    }
    if (!controller)
        return true;

    // Reaching the orb is this bot's sole job until control is acquired. Without this narrow
    // suppression, ordinary combat movement repeatedly cancels the authored room/orb approach.
    SetScriptedControllerCombatPassive(controller, state, true);

    // The first controller must never be sent into the room alone. Pair its approach with the Main
    // Tank and have Playerbots engage Grethok the Controller first. Once the tank is in
    // combat, normal assist/aggro behavior owns the defenders while this narrow activation owner
    // permits only the controller to finish reaching and using the orb. Later controllers skip this
    // staging because the encounter and room combat are already active.
    if (!state.flow.scriptedEncounterStartedLogged)
    {
        Player* mainTank = FindMainTankBot(leader);
        if (!mainTank || !mainTank->IsAlive())
            return true;

        float tankDistance = mainTank->GetDistance(orb);
        float controllerDistance = controller->GetDistance(orb);
        bool tankEngaged = mainTank->IsInCombat();

        // The recorded BWL route reaches the encounter gate, but Razorgore needs a smaller
        // encounter-authored intercept inside the room. Hold the controller until the Main Tank
        // reaches that point and acquires the defenders. Never keep forcing this movement after
        // combat begins; Playerbots owns combat positioning from that edge onward.
        if (encounter.hasMainTankActivationStaging && !tankEngaged)
        {
            float stagingDistance = mainTank->GetDistance(encounter.mainTankActivationX,
                encounter.mainTankActivationY, encounter.mainTankActivationZ);
            float controllerStageX = encounter.mainTankActivationX -
                std::cos(encounter.mainTankActivationO) * 3.0f;
            float controllerStageY = encounter.mainTankActivationY -
                std::sin(encounter.mainTankActivationO) * 3.0f;
            float controllerStageDistance = controller->GetDistance(controllerStageX,
                controllerStageY, encounter.mainTankActivationZ);
            if (stagingDistance > encounter.mainTankActivationArrivalRadius)
            {
                SetMainTankFollowSuppressed(mainTank, state, true);
                if (PlayerbotAI* controllerAi = PlayerbotsMgr::instance().GetPlayerbotAI(controller))
                    controllerAi->ChangeStrategy("-follow", BOT_STATE_NON_COMBAT);
                state.traversalFollowerFollowSuppressed.insert(controller->GetGUID());
                if (controllerStageDistance > 4.0f && !controller->isMoving())
                {
                    controller->GetMotionMaster()->Clear();
                    controller->GetMotionMaster()->MovePoint(0, controllerStageX,
                        controllerStageY, encounter.mainTankActivationZ);
                }

                if (!state.flow.scriptedEscortStagingIssued || !mainTank->isMoving())
                {
                    mainTank->GetMotionMaster()->Clear();
                    mainTank->GetMotionMaster()->MovePoint(0, encounter.mainTankActivationX,
                        encounter.mainTankActivationY, encounter.mainTankActivationZ);
                    state.flow.scriptedEscortStagingIssued = true;
                    LOG_INFO("module.wowprogression.raidleader",
                        "[RaidLeaderActivation] encounter=razorgore state=tank-staging tank={} "
                        "destination=({:.2f},{:.2f},{:.2f}) orientation={:.4f} distance={:.1f} "
                        "controller={} action=hold-controller",
                        mainTank->GetName(), encounter.mainTankActivationX,
                        encounter.mainTankActivationY, encounter.mainTankActivationZ,
                        encounter.mainTankActivationO, stagingDistance, controller->GetName());
                }
                return true;
            }

            if (!state.flow.scriptedEscortStagingReached)
            {
                state.flow.scriptedEscortStagingReached = true;
                mainTank->GetMotionMaster()->Clear();
                mainTank->StopMoving();
                mainTank->SetFacingTo(encounter.mainTankActivationO);
                LOG_INFO("module.wowprogression.raidleader",
                    "[RaidLeaderActivation] encounter=razorgore state=tank-staging-reached tank={} "
                    "position=({:.2f},{:.2f},{:.2f}) distance={:.1f} action=acquire-defenders",
                    mainTank->GetName(), mainTank->GetPositionX(), mainTank->GetPositionY(),
                    mainTank->GetPositionZ(), stagingDistance);
            }

            // Assemble everyone on the room side of the gate before Grethok is engaged. The
            // controller stages beside the tank, leaving only a short final path to the orb.
            bool formationSettled = TickTraversalFormation(leader, state, mainTank);
            if (controllerStageDistance > 4.0f)
            {
                controller->GetMotionMaster()->Clear();
                controller->GetMotionMaster()->MovePoint(0, controllerStageX,
                    controllerStageY, encounter.mainTankActivationZ);
            }
            if (!formationSettled || controllerStageDistance > 6.0f)
                return true;
        }

        Creature* protector = state.flow.scriptedEscortTargetGuid.IsEmpty() ? nullptr :
            ObjectAccessor::GetCreature(*leader, state.flow.scriptedEscortTargetGuid);
        constexpr uint32 GrethokTheControllerEntry = 12557;
        if (!protector || protector->GetEntry() != GrethokTheControllerEntry ||
            !protector->IsAlive() || !protector->IsInWorld())
        {
            protector = mainTank->FindNearestCreature(GrethokTheControllerEntry, 120.0f, true);
            if (protector && !mainTank->IsValidAttackTarget(protector))
                protector = nullptr;
            state.flow.scriptedEscortTargetGuid = protector ? protector->GetGUID() : ObjectGuid::Empty;
            state.flow.scriptedEscortAttackIssued = false;
        }

        if (protector && !tankEngaged && state.flow.scriptedActionCooldownMs == 0)
        {
            SetMainTankFollowSuppressed(mainTank, state, true);
            float protectorDistance = mainTank->GetDistance(protector);
            leader->SetSelection(protector->GetGUID());
            PlayerbotAI* tankAi = PlayerbotsMgr::instance().GetPlayerbotAI(mainTank);
            bool accepted = tankAi && tankAi->DoSpecificAction("attack my target",
                Event("raidleader-razorgore-escort", "", leader), true);
            state.flow.scriptedEscortAttackIssued = accepted;
            state.flow.scriptedActionCooldownMs = _config.flowScriptedActionIntervalMs;
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderActivation] encounter=razorgore state=escort-engage tank={} protector={} "
                "protectorEntry={} accepted={} protectorDistance={:.1f} tankDistanceToOrb={:.1f} "
                "stagingReached={}",
                mainTank->GetName(), protector->GetName(), protector->GetEntry(), accepted,
                protectorDistance, tankDistance, state.flow.scriptedEscortStagingReached);
        }

        if (PlayerbotAI* controllerAi = PlayerbotsMgr::instance().GetPlayerbotAI(controller))
            controllerAi->ChangeStrategy("-follow", BOT_STATE_NON_COMBAT);
        state.traversalFollowerFollowSuppressed.insert(controller->GetGUID());
        if (!tankEngaged && protector)
        {
            controller->GetMotionMaster()->Clear();
            controller->StopMoving();
        }
        else if (!orb->IsAtInteractDistance(controller) && !controller->isMoving())
        {
            controller->GetMotionMaster()->MovePoint(0, orb->GetPositionX(), orb->GetPositionY(),
                orb->GetPositionZ());
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderActivation] encounter=razorgore state=escort-advance tank={} controller={} "
                "tankDistance={:.1f} controllerDistance={:.1f} tankEngaged={}",
                mainTank->GetName(), controller->GetName(), tankDistance, controllerDistance, tankEngaged);
        }

        if (protector && !tankEngaged)
            return true;
    }

    if (!state.flow.scriptedStartIssued &&
        state.flow.scriptedInteractionAttemptCount >= _config.flowScriptedInteractionMaxAttempts)
    {
        std::ostringstream detail;
        detail << "Orb of Domination interaction failed after "
               << state.flow.scriptedInteractionAttemptCount << " attempts";
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderActivation] encounter=razorgore state=progression-blocked reason={} bossGuid={} orbGuid={}",
            detail.str(), boss->GetGUID().ToString(), orb->GetGUID().ToString());
        TransitionFlow(leader, state, RaidLeaderFlowPhase::Paused, "mandatory-interaction-failed",
            &profile, boss, nullptr, detail.str());
        Tell(leader, "Razorgore progression blocked: Orb control could not be acquired.");
        return true;
    }

    RaidLeaderInteractionDecision interactionDecision = EvaluateRaidLeaderInteraction(
        boss->GetCharmerGUID() == controller->GetGUID(), state.flow.scriptedStartIssued,
        state.flow.scriptedActionCooldownMs, state.flow.scriptedInteractionAttemptCount,
        _config.flowScriptedInteractionMaxAttempts);
    if (interactionDecision == RaidLeaderInteractionDecision::Block)
    {
        std::ostringstream detail;
        detail << "Orb of Domination interaction failed after "
               << state.flow.scriptedInteractionAttemptCount << " attempts";
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderActivation] encounter=razorgore state=interaction-failure reason=control-not-acquired "
            "controller={} attempts={}/{}",
            controller->GetName(), state.flow.scriptedInteractionAttemptCount,
            _config.flowScriptedInteractionMaxAttempts);
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderActivation] encounter=razorgore state=progression-blocked reason={} bossGuid={} orbGuid={}",
            detail.str(), boss->GetGUID().ToString(), orb->GetGUID().ToString());
        TransitionFlow(leader, state, RaidLeaderFlowPhase::Paused, "mandatory-interaction-failed",
            &profile, boss, nullptr, detail.str());
        Tell(leader, "Razorgore progression blocked: Orb control could not be acquired.");
        return true;
    }
    if (interactionDecision == RaidLeaderInteractionDecision::Retry)
    {
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderActivation] encounter=razorgore state=interaction-failure reason=control-not-acquired "
            "controller={} retry={}/{} action=reposition",
            controller->GetName(), state.flow.scriptedInteractionAttemptCount,
            _config.flowScriptedInteractionMaxAttempts);
        state.flow.scriptedStartIssued = false;
        state.flow.scriptedActionCooldownMs = _config.flowScriptedActionIntervalMs;
        controller->GetMotionMaster()->Clear();
        controller->GetMotionMaster()->MovePoint(0, orb->GetPositionX(), orb->GetPositionY(),
            orb->GetPositionZ());
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderActivation] encounter=razorgore state=movement-to-orb controller={} "
            "distance={:.1f} reason=retry-reposition",
            controller->GetName(), controller->GetDistance(orb));
        return true;
    }
    if (state.flow.scriptedActionCooldownMs > 0)
        return true;

    if (!orb->IsAtInteractDistance(controller))
    {
        if (PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(controller))
            ai->ChangeStrategy("-follow", BOT_STATE_NON_COMBAT);
        state.traversalFollowerFollowSuppressed.insert(controller->GetGUID());
        if (!controller->isMoving())
        {
            controller->GetMotionMaster()->MovePoint(0, orb->GetPositionX(), orb->GetPositionY(),
                orb->GetPositionZ());
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderActivation] encounter=razorgore state=movement-to-orb controller={} distance={:.1f} "
                "attempts={}/{}",
                controller->GetName(), controller->GetDistance(orb),
                state.flow.scriptedInteractionAttemptCount, _config.flowScriptedInteractionMaxAttempts);
        }
        return true;
    }

    controller->GetMotionMaster()->Clear();
    controller->StopMoving();
    controller->SetFacingToObject(orb);
    ++state.flow.scriptedInteractionAttemptCount;
    LOG_INFO("module.wowprogression.raidleader",
        "[RaidLeaderActivation] encounter=razorgore state=interaction-attempt controller={} orbGuid={} "
        "attempt={}/{} distance={:.1f}",
        controller->GetName(), orb->GetGUID().ToString(), state.flow.scriptedInteractionAttemptCount,
        _config.flowScriptedInteractionMaxAttempts, controller->GetDistance(orb));
    WorldPacket useOrb(CMSG_GAMEOBJ_USE);
    useOrb << orb->GetGUID();
    controller->GetSession()->HandleGameObjectUseOpcode(useOrb);
    state.flow.scriptedStartIssued = true;
    state.flow.scriptedActionCooldownMs = _config.flowScriptedActionIntervalMs;
    return true;
}

bool RaidLeaderEngine::TickPendingEncounterActivation(Player* leader, RaidLeaderState& state,
    Player* mainTank, uint32 elapsed)
{
    if (!leader || !mainTank || !state.flow.sequenceActive || state.flow.raidComplete)
        return false;

    RaidLeaderRaidFlowProfile const* raidFlow = FindRaidLeaderRaidFlow(leader->GetMapId());
    if (!raidFlow || state.flow.expectedEncounterIndex >= raidFlow->encounters.size())
        return false;

    RaidLeaderEncounterStep const& encounter = raidFlow->encounters[state.flow.expectedEncounterIndex];
    bool ragnarosActivation =
        encounter.activation == RaidLeaderEncounterActivation::RagnarosMajordomoGossip;
    bool nefarianActivation =
        encounter.activation == RaidLeaderEncounterActivation::NefarianGossip;
    bool razorgoreActivation =
        encounter.activation == RaidLeaderEncounterActivation::RazorgoreOrbAndEggs;
    bool vaelastraszActivation =
        encounter.activation == RaidLeaderEncounterActivation::VaelastraszGossip;
    if (!ragnarosActivation && !nefarianActivation && !razorgoreActivation &&
        !vaelastraszActivation)
        return false;

    RaidLeaderSubGoal const* bossGoal = nullptr;
    for (RaidLeaderSubGoal const& subGoal : raidFlow->subGoals)
    {
        if (subGoal.type == RaidLeaderSubGoalType::Boss &&
            subGoal.encounterProfileKey == encounter.profileKey)
        {
            bossGoal = &subGoal;
            break;
        }
    }

    RaidLeaderRoute const* route = FindRaidLeaderRouteForMap(leader->GetMapId());
    if (!bossGoal || !route || bossGoal->routeStartNode >= route->nodes.size() ||
        state.routeNodeIndex < bossGoal->routeStartNode || state.routeNodeIndex > bossGoal->routeEndNode)
        return false;

    RaidLeaderRouteNode const& gate = route->nodes[bossGoal->routeStartNode];
    // The first tick must physically reach the authored boss gate. Once activation owns the
    // sequence, keep owning it while the tank closes the remaining distance to the interaction.
    if (state.flow.pendingActivationElapsedMs == 0 &&
        mainTank->GetDistance(gate.x, gate.y, gate.z) > gate.arrivalRadius)
        return false;

    state.flow.pendingActivationElapsedMs += elapsed;
    if (state.flow.pendingActivationElapsedMs >= _config.flowScriptedActivationTimeoutMs)
    {
        RaidLeaderProfile const* profile = ProfileByKey(encounter.profileKey);
        std::string detail;
        if (ragnarosActivation)
            detail = "Majordomo did not summon Ragnaros inside the safety window";
        else if (nefarianActivation)
            detail = "Victor Nefarius did not start Nefarian inside the safety window";
        else if (vaelastraszActivation)
            detail = "Vaelastrasz was not found at the mandatory dialogue gate";
        else
            detail = state.flow.pendingActivationStarted
                ? "Razorgore was not found beside the mandatory Orb of Domination"
                : "mandatory Orb of Domination was not detected at the Razorgore gate";
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderActivation] encounter={} state=progression-blocked reason={} requirement={}",
            razorgoreActivation ? "razorgore" : (vaelastraszActivation ? "vaelastrasz" :
                (ragnarosActivation ? "ragnaros" : "nefarian")),
            detail, encounter.progressionRequirement == RaidLeaderProgressionRequirement::Mandatory
                ? "mandatory" : "optional");
        TransitionFlow(leader, state, RaidLeaderFlowPhase::Paused, "scripted-activation-timeout",
            profile, nullptr, nullptr, detail);
        Tell(leader, "Scripted start timed out for " +
            std::string(razorgoreActivation ? "Razorgore." :
                (vaelastraszActivation ? "Vaelastrasz." :
                    (ragnarosActivation ? "Ragnaros." : "Nefarian."))));
        return true;
    }

    if (razorgoreActivation)
    {
        GameObject* orb = mainTank->FindNearestGameObject(177808, 200.0f, true);
        if (orb && !state.flow.pendingActivationStarted)
        {
            state.flow.pendingActivationStarted = true;
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderActivation] encounter=razorgore state=orb-detected orbGuid={} "
                "distanceFromTank={:.1f} stage=route-gate map={} instance={}",
                orb->GetGUID().ToString(), mainTank->GetDistance(orb), leader->GetMapId(),
                leader->GetInstanceId());
        }

        Creature* boss = mainTank->FindNearestCreature(encounter.creatureEntry, 200.0f, true);
        if (!orb || !boss)
            return true;

        RaidLeaderProfile const* profile = ProfileByKey(encounter.profileKey);
        if (!profile)
        {
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderActivation] encounter=razorgore state=progression-blocked "
                "reason=missing-encounter-profile");
            TransitionFlow(leader, state, RaidLeaderFlowPhase::Paused, "mandatory-interaction-invalid",
                nullptr, boss, nullptr, "Razorgore encounter profile is missing");
            return true;
        }

        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderActivation] encounter=razorgore state=mandatory-gate-owned bossGuid={} orbGuid={} "
            "action=begin-encounter",
            boss->GetGUID().ToString(), orb->GetGUID().ToString());
        BeginEncounter(leader, state, boss, *profile);
        state.flow.scriptedObjectiveDetected = true;
        // This pre-discovery state belongs only to Razorgore's route gate. Leaving it armed would
        // make the later Nefarian gate believe Victor's gossip had already been issued.
        state.flow.pendingActivationElapsedMs = 0;
        state.flow.pendingActivationStarted = false;
        return true;
    }

    if (vaelastraszActivation)
    {
        Creature* boss = mainTank->FindNearestCreature(encounter.creatureEntry, 200.0f, true);
        if (!boss)
            return true;

        RaidLeaderProfile const* profile = ProfileByKey(encounter.profileKey);
        if (!profile)
        {
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderActivation] encounter=vaelastrasz state=progression-blocked "
                "reason=missing-encounter-profile");
            TransitionFlow(leader, state, RaidLeaderFlowPhase::Paused, "mandatory-interaction-invalid",
                nullptr, boss, nullptr, "Vaelastrasz encounter profile is missing");
            return true;
        }

        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderActivation] encounter=vaelastrasz state=mandatory-gate-owned bossGuid={} "
            "action=begin-encounter",
            boss->GetGUID().ToString());
        BeginEncounter(leader, state, boss, *profile);
        state.flow.scriptedObjectiveDetected = true;
        state.flow.pendingActivationElapsedMs = 0;
        state.flow.pendingActivationStarted = false;
        return true;
    }

    // After gossip, Ragnaros exists during a long non-attackable introduction. Hold formation and
    // wait for the core script's DoZoneInCombat instead of scanning or fabricating an early pull.
    if (mainTank->FindNearestCreature(encounter.creatureEntry, 200.0f, true))
    {
        TickTraversalFormation(leader, state, mainTank);
        return true;
    }

    // Once Victor has accepted the gossip selection, his add event is live. Do not move the Main
    // Tank back to the throne during a brief quiet gap between waves; Playerbots owns this phase.
    if (nefarianActivation && state.flow.pendingActivationStarted)
        return true;

    uint32 activatorEntry = ragnarosActivation ? 12018 : 10162;
    Creature* activator = mainTank->FindNearestCreature(activatorEntry, 120.0f, true);
    if (!activator)
        return true;

    state.flow.scriptedControllerGuid = mainTank->GetGUID();
    if (mainTank->GetDistance(activator) > INTERACTION_DISTANCE)
    {
        if (!mainTank->isMoving())
            mainTank->GetMotionMaster()->MovePoint(0, activator->GetPositionX(),
                activator->GetPositionY(), activator->GetPositionZ());
        return true;
    }

    mainTank->GetMotionMaster()->Clear();
    mainTank->StopMoving();
    mainTank->SetFacingToObject(activator);
    if (!TickTraversalFormation(leader, state, mainTank))
        return true;

    if (!state.flow.pendingActivationStarted && activator->IsGossip())
    {
        WorldPacket gossipHello(CMSG_GOSSIP_HELLO);
        gossipHello << activator->GetGUID();
        mainTank->GetSession()->HandleGossipHelloOpcode(gossipHello);

        WorldPacket gossipSelect(CMSG_GOSSIP_SELECT_OPTION);
        gossipSelect << activator->GetGUID();
        gossipSelect << uint32(ragnarosActivation ? 4108 : 21332) << uint32(0);
        mainTank->GetSession()->HandleGossipSelectOptionOpcode(gossipSelect);

        state.flow.pendingActivationStarted = true;
        Tell(leader, mainTank->GetName() +
            (ragnarosActivation ? " called forth Ragnaros through Majordomo Executus."
                                 : " began Nefarian's event through Victor Nefarius."));
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderActivation] encounter={} state=gossip-started controller={} distance={:.1f}",
            ragnarosActivation ? "ragnaros" : "nefarian", mainTank->GetName(),
            mainTank->GetDistance(activator));
    }
    return true;
}

bool RaidLeaderEngine::TickAutonomousFlow(Player* leader, RaidLeaderState& state, Creature* boss,
    RaidLeaderProfile const& profile, uint32 elapsed)
{
    if (!_config.autonomousFlowEnable || (_config.autonomousFlowRequireGo && !state.flowRequested) ||
        state.flow.profileKey != profile.key || !boss)
        return false;

    RaidLeaderEncounterStep const* encounter = FindRaidLeaderEncounterStep(profile.key);
    if (!encounter || encounter->creatureEntry != boss->GetEntry())
        return false;

    state.flow.phaseElapsedMs += elapsed;
    // Instance state is authoritative for scripted victories. Majordomo, for example, becomes
    // friendly and evades after his final add dies; requiring his corpse misclassifies that win as
    // a combat reset and then finds the still-living NPC again.
    if (IsEncounterDoneInInstance(leader, *encounter))
    {
        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderFlow] state=instance-complete boss={} profile={} instanceBossId={} instance={}",
            boss->GetName(), profile.key, encounter->instanceBossId, leader->GetInstanceId());
        EnterFlowRecovery(leader, state, &profile, boss, true, "instance-encounter-complete");
        EndEncounter(leader, state, &profile, true, "instance-encounter-complete");
        return true;
    }
    if (!boss->IsAlive())
    {
        EnterFlowRecovery(leader, state, &profile, boss, true, "boss-defeated");
        EndEncounter(leader, state, &profile, true, "boss-defeated");
        return true;
    }

    // Razorgore enters combat as soon as the orb is used, but his scripted activation is not
    // complete until all eggs are gone. Keep the narrow activation owner alive through Phase 1;
    // all ordinary encounters still yield immediately when combat begins.
    if (boss->IsInCombat() && state.flow.phase != RaidLeaderFlowPhase::Combat &&
        state.flow.phase != RaidLeaderFlowPhase::Activating)
    {
        char const* reason = state.flow.phase == RaidLeaderFlowPhase::Pulling ? "combat-started" : "external-pull";
        if (state.flow.phase != RaidLeaderFlowPhase::Pulling)
            ArmUnexpectedBossPickupFallback(leader, state, boss, profile, *encounter);
        TransitionFlow(leader, state, RaidLeaderFlowPhase::Combat, reason, &profile, boss);
    }

    switch (state.flow.phase)
    {
        case RaidLeaderFlowPhase::Ready:
        {
            RaidLeaderReadiness readiness = EvaluateFlowReadiness(leader, boss, state.spectating,
                encounter->activation != RaidLeaderEncounterActivation::None);
            bool formationSettled = false;
            if (!boss->IsInCombat() && !IsManagedRaidInCombat(leader))
                formationSettled = TickTraversalFormation(leader, state, FindMainTankBot(leader));
            if (readiness.blocker.empty() && !formationSettled)
                readiness.blocker = "raid formation is still settling";
            if (TickBossApproachRetreat(leader, state, boss, readiness, elapsed))
            {
                state.flow.readyStableMs = 0;
                state.flow.phaseElapsedMs = 0;
                break;
            }
            if (readiness.blocker.empty())
                state.flow.readyStableMs += elapsed;
            else
                state.flow.readyStableMs = 0;

            RaidLeaderTimedDecision decision = EvaluateRaidLeaderStableWindow(readiness.blocker.empty(),
                state.flow.readyStableMs, state.flow.phaseElapsedMs, _config.flowReadyStableMs,
                _config.flowReadyTimeoutMs);
            if (decision == RaidLeaderTimedDecision::Advance)
            {
                if (encounter->activation != RaidLeaderEncounterActivation::None)
                {
                    TransitionFlow(leader, state, RaidLeaderFlowPhase::Activating,
                        "scripted-start-ready", &profile, boss, &readiness,
                        "formation ready; Raid Leader owns only the encounter activation mechanic");
                    Tell(leader, "Formation ready for " + profile.bossName +
                        ". Beginning the scripted encounter start.");
                    break;
                }
                if (encounter->pullPolicy == RaidLeaderPullPolicy::ObserveOnly)
                {
                    TransitionFlow(leader, state, RaidLeaderFlowPhase::Paused, "manual-start-required", &profile,
                        boss, &readiness, "formation ready; encounter start requires a player mechanic");
                    Tell(leader, "Formation ready for " + profile.bossName +
                        ". Start the encounter manually; Raid Leader will resume at combat.");
                    break;
                }
                if (IssueMainTankPull(leader, state, boss, readiness))
                {
                    state.flow.pullCommandRejectCount = 0;
                    TransitionFlow(leader, state, RaidLeaderFlowPhase::Pulling, "pull-issued", &profile, boss,
                        &readiness);
                }
                else
                {
                    ++state.flow.pullCommandRejectCount;
                    if (state.flow.pullCommandRejectCount >= 3)
                        TransitionFlow(leader, state, RaidLeaderFlowPhase::Paused, "pull-command-rejected", &profile,
                            boss, &readiness, "three consecutive Main Tank boss-pull rejections");
                    else
                    {
                        LOG_INFO("module.wowprogression.raidleader",
                            "[RaidLeaderPull] state=retry-scheduled boss={} rejection={}/3 delayMs={}",
                            boss->GetName(), state.flow.pullCommandRejectCount, _config.flowReadyStableMs);
                        state.flow.readyStableMs = 0;
                        state.flow.phaseElapsedMs = 0;
                    }
                }
            }
            else if (decision == RaidLeaderTimedDecision::Timeout)
            {
                std::ostringstream readyDetail;
                readyDetail << readiness.blocker << " ready=" << readiness.readyBots << "/"
                            << readiness.managedBots << " tooFarFromRally=" << readiness.tooFarBots
                            << " anchor=" << (readiness.mainTankGuid.IsEmpty() ? "none" : "main-tank");
                TransitionFlow(leader, state, RaidLeaderFlowPhase::Paused, "ready-timeout", &profile, boss,
                    &readiness, readyDetail.str());
            }
            break;
        }
        case RaidLeaderFlowPhase::Activating:
            TickScriptedEncounterActivation(leader, state, boss, profile, *encounter, elapsed);
            break;
        case RaidLeaderFlowPhase::Pulling:
            if (EvaluateRaidLeaderTimeout(state.flow.phaseElapsedMs, _config.flowPullTimeoutMs) ==
                RaidLeaderTimedDecision::Timeout)
            {
                // v0.4.14 CYCLOPS LIVE-TEST FIX: a normal Playerbots "pull my target" can be
                // accepted and move the tank toward the boss without ever establishing combat.  The old
                // controller immediately PAUSED here, which violates zero-input autonomous ownership.
                // Do NOT spam/re-anchor the pull request (trash testing proved repeated pull requests can
                // make the tank bounce).  Escalate exactly once to Playerbots' explicit attack-my-target
                // action, then give that action one full pull-timeout window to establish combat.
                Player* puller = state.flow.pullerGuid.IsEmpty() ? nullptr :
                    ObjectAccessor::FindConnectedPlayer(state.flow.pullerGuid);

                float distance = puller ? puller->GetDistance(boss) : -1.0f;
                LOG_INFO("module.wowprogression.raidleader",
                    "[RaidLeaderPull] state=timeout boss={} puller={} distance={} pullerCombat={} "
                    "bossCombat={} fallbackIssued={} elapsedMs={}",
                    boss->GetName(), puller ? puller->GetName() : "none", distance,
                    puller && puller->IsInCombat(), boss->IsInCombat(),
                    state.flow.pullAttackFallbackIssued, state.flow.phaseElapsedMs);

                if (!state.flow.pullAttackFallbackIssued && puller && puller->IsAlive() &&
                    puller->GetMapId() == leader->GetMapId() &&
                    puller->GetInstanceId() == leader->GetInstanceId())
                {
                    if (PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(puller))
                    {
                        // "attack my target" is the direct Playerbots override behind the documented
                        // attack command. The human/master selection is already the catalog boss.
                        leader->SetSelection(boss->GetGUID());
                        bool accepted = ai->DoSpecificAction("attack my target",
                            Event("raidleader-attack-fallback", "", leader), true);
                        state.flow.pullAttackFallbackIssued = true;
                        state.flow.phaseElapsedMs = 0;
                        LOG_INFO("module.wowprogression.raidleader",
                            "[RaidLeaderPull] state=attack-fallback boss={} puller={} accepted={} distance={}",
                            boss->GetName(), puller->GetName(), accepted, distance);
                        break;
                    }
                }

                TransitionFlow(leader, state, RaidLeaderFlowPhase::Paused, "pull-timeout", &profile, boss,
                    nullptr, "normal pull plus one explicit attack fallback failed to establish combat");
            }
            break;
        case RaidLeaderFlowPhase::Combat:
            TickUnexpectedBossPickupFallback(leader, state, boss, profile, elapsed);
            if (boss->IsInCombat() || IsManagedRaidInCombat(leader))
                state.flow.combatQuietMs = 0;
            else
                state.flow.combatQuietMs += elapsed;
            if (state.flow.combatQuietMs >= _config.encounterLostGraceMs)
            {
                EnterFlowRecovery(leader, state, &profile, boss, false, "combat-reset");
                EndEncounter(leader, state, &profile, false, "combat-reset");
                return true;
            }
            break;
        default:
            break;
    }
    return false;
}

void RaidLeaderEngine::EnterFlowRecovery(Player* leader, RaidLeaderState& state,
    RaidLeaderProfile const* profile, Creature* boss, bool defeated, char const* reason)
{
    if (!_config.autonomousFlowEnable || (_config.autonomousFlowRequireGo && !state.flowRequested) ||
        state.flow.profileKey.empty())
        return;

    state.flow.defeated = defeated;
    state.flow.recoveryStableMs = 0;
    state.flow.wipeRecoveryElapsedMs = 0;
    state.flow.wipeRecoveryActive = false;
    state.flow.wipePlayerRecoveryAttempted = false;
    state.flow.wipePlayerRecoveryUnavailable = false;
    state.recoveryReleasedDeadGuids.clear();
    // v0.4.9: record a real kill against this instance, independent of state.flow (which Go() wipes
    // wholesale) -- see the defeatedEncounterKeys field comment. A different instance id than last
    // recorded means a genuinely fresh lockout, so the old list is stale and gets replaced, not
    // merged.
    if (defeated && profile && leader)
    {
        if (state.defeatedEncountersInstanceId != leader->GetInstanceId())
        {
            state.defeatedEncountersInstanceId = leader->GetInstanceId();
            state.defeatedEncounterKeys.clear();
        }
        state.defeatedEncounterKeys.insert(profile->key);
    }
    TransitionFlow(leader, state, RaidLeaderFlowPhase::Recovery, reason, profile, boss);
}

void RaidLeaderEngine::TickFlowRecovery(Player* leader, RaidLeaderState& state, uint32 elapsed)
{
    if (!_config.autonomousFlowEnable || (_config.autonomousFlowRequireGo && !state.flowRequested) ||
        state.flow.phase != RaidLeaderFlowPhase::Recovery)
        return;

    state.flow.phaseElapsedMs += elapsed;

    // v0.4.17: recovery is now survivor-aware. A corpse (especially one in lava / unreachable
    // terrain) must not hold an otherwise healthy autonomous raid forever. Alive managed bots still
    // have to be in-world, in this instance, and out of combat before the stable window can pass.
    // Dead managed bots are counted, optionally issued Playerbots' own `release` command once, and
    // then excluded from the hard readiness gate. This intentionally does NOT force-resurrect or
    // teleport anybody: mod-playerbots remains responsible for corpse/ghost behavior.
    bool ready = leader && leader->IsAlive() && !leader->IsInCombat();
    uint32 managedBots = 0;
    uint32 aliveBots = 0;
    uint32 deadBots = 0;
    uint32 combatBots = 0;
    uint32 unavailableBots = 0;

    Group* group = leader ? leader->GetGroup() : nullptr;
    if (!group)
        ready = false;
    else
    {
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->GetSource();
            if (!member || member == leader || !PlayerbotsMgr::instance().GetPlayerbotAI(member))
                continue;

            ++managedBots;

            if (!member->IsAlive())
            {
                ++deadBots;
                if (_config.flowRecoveryReleaseDeadBots && member->IsInWorld() &&
                    state.recoveryReleasedDeadGuids.insert(member->GetGUID()).second)
                {
                    SendBotCommand(leader, member, "release",
                        "autonomous casualty recovery: release dead bot once and continue with survivors");
                    LOG_INFO("module.wowprogression.raidleader",
                        "[RaidLeaderRecovery] action=release bot={} dead={} managed={} map={} instance={}",
                        member->GetName(), deadBots, managedBots, leader->GetMapId(), leader->GetInstanceId());
                }
                continue;
            }

            ++aliveBots;
            if (member->IsInCombat())
                ++combatBots;

            if (!member->IsInWorld() || member->GetMapId() != leader->GetMapId() ||
                member->GetInstanceId() != leader->GetInstanceId())
            {
                ++unavailableBots;
                ready = false;
                continue;
            }

            if (member->IsInCombat())
                ready = false;
        }
    }

    bool massCasualty = _config.flowWipeRecoveryEnabled &&
        IsRaidLeaderMassCasualty(managedBots, deadBots, _config.flowWipeRecoveryDeadPct);
    if (massCasualty)
    {
        ready = false;
        if (!state.flow.wipeRecoveryActive)
        {
            state.flow.wipeRecoveryActive = true;
            state.flow.wipeRecoveryElapsedMs = 0;
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderRecovery] state=wipe-detected managed={} alive={} dead={} thresholdPct={} "
                "action=hold-progression",
                managedBots, aliveBots, deadBots, _config.flowWipeRecoveryDeadPct);
            Tell(leader, "Raid wipe detected. Holding progression and preparing full roster recovery.");
        }

        if (combatBots > 0 || (leader && leader->IsInCombat()))
        {
            state.flow.wipeRecoveryElapsedMs = 0;
            return;
        }

        state.flow.wipeRecoveryElapsedMs += elapsed;
        if (state.flow.wipeRecoveryElapsedMs < _config.flowWipeRecoveryDelayMs)
            return;

        float recoveryX = leader->GetPositionX();
        float recoveryY = leader->GetPositionY();
        float recoveryZ = leader->GetPositionZ();
        float recoveryO = leader->GetOrientation();
        char const* recoveryAnchor = "leader";
        if (RaidLeaderRoute const* route = FindRaidLeaderRouteForMap(leader->GetMapId()))
        {
            if (state.routeNodeIndex < route->nodes.size())
            {
                RaidLeaderRouteNode const& node = route->nodes[state.routeNodeIndex];
                recoveryX = node.x;
                recoveryY = node.y;
                recoveryZ = node.z;
                recoveryO = node.o;
                recoveryAnchor = "route-gate";
            }
        }

        if (!leader->IsAlive() && !state.flow.wipePlayerRecoveryAttempted)
        {
            state.flow.wipePlayerRecoveryAttempted = true;
            WorldLocation corpseLocation = leader->GetCorpseLocation();
            bool corpsePositionAvailable = leader->HasCorpse() &&
                MapMgr::IsValidMapCoord(corpseLocation);
            // An unreleased player has no spawned corpse object yet, but their dead body still
            // supplies a valid position and can be resurrected normally.
            bool bodyPositionAvailable = leader->IsInWorld() &&
                MapMgr::IsValidMapCoord(leader->GetMapId(), leader->GetPositionX(),
                    leader->GetPositionY(), leader->GetPositionZ(), leader->GetOrientation());
            bool recoveryPositionAvailable = MapMgr::IsValidMapCoord(
                leader->GetMapId(), recoveryX, recoveryY, recoveryZ, recoveryO);
            if ((!corpsePositionAvailable && !bodyPositionAvailable) ||
                !recoveryPositionAvailable)
            {
                state.flow.wipePlayerRecoveryUnavailable = true;
                LOG_INFO("module.wowprogression.raidleader",
                    "[RaidLeaderRecovery] state=player-revive-skipped player={} hasCorpse={} "
                    "corpsePositionValid={} bodyPositionValid={} recoveryPositionValid={} action=give-up",
                    leader->GetName(), leader->HasCorpse(), corpsePositionAvailable,
                    bodyPositionAvailable, recoveryPositionAvailable);
            }
            else
            {
                leader->ResurrectPlayer(1.0f, false);
                leader->SpawnCorpseBones();
                bool teleported = leader->TeleportTo(leader->GetMapId(), recoveryX, recoveryY,
                    recoveryZ, recoveryO);
                if (!teleported)
                    state.flow.wipePlayerRecoveryUnavailable = true;
                LOG_INFO("module.wowprogression.raidleader",
                    "[RaidLeaderRecovery] state=player-revive-attempt player={} teleported={} "
                    "anchor={} position=({:.1f},{:.1f},{:.1f}) action={}",
                    leader->GetName(), teleported, recoveryAnchor, recoveryX, recoveryY, recoveryZ,
                    teleported ? "recovered" : "give-up");
            }
        }

        uint32 recovered = 0;
        uint32 failed = 0;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->GetSource();
            if (!member || member == leader || member->IsAlive() ||
                !PlayerbotsMgr::instance().GetPlayerbotAI(member))
                continue;

            member->ResurrectPlayer(1.0f, false);
            member->SpawnCorpseBones();
            float angle = static_cast<float>(recovered + failed) * 0.75f;
            float offsetX = recoveryX + std::cos(angle) * 3.0f;
            float offsetY = recoveryY + std::sin(angle) * 3.0f;
            bool teleported = member->TeleportTo(leader->GetMapId(), offsetX, offsetY,
                recoveryZ, recoveryO);
            if (teleported)
            {
                ++recovered;
                state.casualtyDeadElapsedMs.erase(member->GetGUID());
                state.recoveryReleasedDeadGuids.erase(member->GetGUID());
            }
            else
                ++failed;
        }

        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderRecovery] state=wipe-reassembled recovered={} failed={} anchor={} "
            "position=({:.1f},{:.1f},{:.1f}) map={} instance={}",
            recovered, failed, recoveryAnchor, recoveryX, recoveryY, recoveryZ,
            leader->GetMapId(), leader->GetInstanceId());
        Tell(leader, "Wipe recovery reassembled " + std::to_string(recovered) +
            " raid members at safe ground.");

        // Resolving the tank now restores Guild Progression's durable original assignment when it
        // was among the revived roster. All revived members share the same safe anchor, satisfying
        // the existing no-mid-combat hand-back rule.
        FindMainTankBot(leader);
        state.flow.wipeRecoveryElapsedMs = 0;
        state.flow.recoveryStableMs = 0;
        state.flow.phaseElapsedMs = 0;
        return;
    }

    state.flow.wipeRecoveryActive = false;
    state.flow.wipeRecoveryElapsedMs = 0;

    if (ready)
        state.flow.recoveryStableMs += elapsed;
    else
        state.flow.recoveryStableMs = 0;

    RaidLeaderProfile const* profile = ProfileByKey(state.flow.profileKey);
    RaidLeaderTimedDecision decision = EvaluateRaidLeaderStableWindow(ready, state.flow.recoveryStableMs,
        state.flow.phaseElapsedMs, _config.flowRecoveryStableMs, _config.flowRecoveryTimeoutMs);

    // A timeout is no longer automatically fatal. If the only unresolved state is casualties or
    // unavailable stragglers and no surviving managed bot is still fighting, keep the AFK run alive.
    bool degradedAdvance = decision == RaidLeaderTimedDecision::Timeout &&
        _config.flowRecoveryContinueWithSurvivors && combatBots == 0 && leader && !leader->IsInCombat();

    if (decision == RaidLeaderTimedDecision::Advance || degradedAdvance)
    {
        std::string detail;
        if (degradedAdvance)
        {
            detail = "degraded recovery; continuing with survivors dead=" + std::to_string(deadBots) +
                " unavailable=" + std::to_string(unavailableBots);
            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderRecovery] state=degraded-continue managed={} alive={} dead={} combat={} unavailable={} elapsedMs={}",
                managedBots, aliveBots, deadBots, combatBots, unavailableBots, state.flow.phaseElapsedMs);
            Tell(leader, "Recovery timed out, but combat is quiet. Continuing autonomously with the survivors.");
        }
        else
        {
            detail = "raid recovered; awaiting the selected encounter";
            if (deadBots > 0)
            {
                detail += "; casualties=" + std::to_string(deadBots);
                LOG_INFO("module.wowprogression.raidleader",
                    "[RaidLeaderRecovery] state=survivor-ready managed={} alive={} dead={} combat={} unavailable={}",
                    managedBots, aliveBots, deadBots, combatBots, unavailableBots);
            }
        }

        RaidLeaderRaidFlowProfile const* raidFlow = FindRaidLeaderRaidFlow(leader->GetMapId());
        if (raidFlow)
        {
            if (!state.flow.defeated)
            {
                state.flow.expectedEncounterIndex = state.flow.encounterIndex;
                detail += " retry=" + (profile ? profile->bossName : std::string("current encounter"));
                Tell(leader, "Recovery complete. Restage and select " +
                    (profile ? profile->bossName : std::string("the current encounter")) + " to retry.");
            }
            else if (state.flow.encounterIndex + 1 < static_cast<uint32>(raidFlow->encounters.size()))
            {
                state.flow.expectedEncounterIndex = state.flow.encounterIndex + 1;
                RaidLeaderProfile const* next =
                    ProfileByKey(raidFlow->encounters[state.flow.expectedEncounterIndex].profileKey);
                if (next)
                {
                    detail += " next=" + next->bossName;
                    Tell(leader, "Recovery complete. Advancing toward " + next->bossName + ".");
                }
            }
            else
            {
                state.flow.raidComplete = true;
                detail += " raid flow complete";
                Tell(leader, "Recovery complete. This raid flow has reached its final encounter.");

                // Expose this completion through Guild Progression's public manager interface.
                // Fires at most once per raid sequence -- this branch is only reached
                // once state.flow.raidComplete flips true, and re-selecting an encounter afterward
                // is blocked elsewhere (reason=raid-flow-complete) short of an explicit
                // .raidleader off/on toggle.
#ifdef RAIDLEADER_HAS_GUILD_PROGRESSION
                if (_config.guildProgressionCompletionHookEnabled)
                {
                    if (GuildProgressionGuild const* guild =
                        sGuildProgressionMgr.GetGuildByOwner(leader->GetGUID().GetCounter()))
                    {
                        uint32 bossEntry = raidFlow->encounters[state.flow.encounterIndex].creatureEntry;
                        sGuildProgressionMgr.CompletePreparedRaid(leader, raidFlow->key,
                            leader->GetMapId(), bossEntry, state.flow.guildProgressionRaidSessionId);
                        LOG_INFO("module.wowprogression.raidleader",
                            "[RaidLeaderFlow] state=guild-progression-notified guild={} bossEntry={} "
                            "mapId={} raidKey={} raidSessionId={}",
                            guild->id, bossEntry, leader->GetMapId(), raidFlow->key,
                            state.flow.guildProgressionRaidSessionId);

                        Tell(leader, "Raid complete: " + raidFlow->raidName +
                            " cleared! Guild Progression credit is recorded.");

                        if (_config.guildProgressionAutoDismissEnabled &&
                            state.flow.guildProgressionRaidSessionId != 0)
                        {
                            state.completionDismissRemainingMs =
                                _config.guildProgressionAutoDismissDelayMs;
                            state.completionDismissLastAnnouncedSecond =
                                (state.completionDismissRemainingMs + 999) / 1000;
                            Tell(leader, "The managed raid will auto-dismiss in " +
                                std::to_string(state.completionDismissLastAnnouncedSecond) +
                                " seconds; finish looting now.");
                        }
                    }
                    else
                    {
                        LOG_INFO("module.wowprogression.raidleader",
                            "[RaidLeaderFlow] state=guild-progression-skip reason=no-managed-guild leader={}",
                            leader->GetName());
                    }
                }
#endif
            }
        }

        TransitionFlow(leader, state, RaidLeaderFlowPhase::NextEncounter,
            degradedAdvance ? "recovery-timeout-continue" : "recovery-complete", profile,
            nullptr, nullptr, detail);
        state.flow.bossGuid = ObjectGuid::Empty;
        state.flow.pullerGuid = ObjectGuid::Empty;
        state.recoveryReleasedDeadGuids.clear();
    }
    else if (decision == RaidLeaderTimedDecision::Timeout)
    {
        // Preserve the old pause only when degraded continuation is disabled or there is still live
        // combat. This branch should be rare in the default Cyclops configuration.
        TransitionFlow(leader, state, RaidLeaderFlowPhase::Paused, "recovery-timeout", profile, nullptr,
            nullptr, "recovery timeout while surviving raid is still unsafe to advance");
    }
}

bool RaidLeaderEngine::TickRaidCompletionDismiss(Player* leader, RaidLeaderState& state,
    uint32 elapsed)
{
    if (!state.completionDismissRemainingMs)
        return false;

    uint32 previousSecond = (state.completionDismissRemainingMs + 999) / 1000;
    state.completionDismissRemainingMs = elapsed >= state.completionDismissRemainingMs
        ? 0
        : state.completionDismissRemainingMs - elapsed;
    uint32 currentSecond = (state.completionDismissRemainingMs + 999) / 1000;

    constexpr uint32 Notices[] = {30, 10, 5, 4, 3, 2, 1};
    for (uint32 notice : Notices)
    {
        if (previousSecond > notice && currentSecond <= notice &&
            state.completionDismissLastAnnouncedSecond > notice)
        {
            state.completionDismissLastAnnouncedSecond = notice;
            Tell(leader, "Managed raid auto-dismiss in " + std::to_string(notice) +
                (notice == 1 ? " second." : " seconds."));
            break;
        }
    }

    if (state.completionDismissRemainingMs)
        return true;

#ifdef RAIDLEADER_HAS_GUILD_PROGRESSION
    std::string result;
    bool dismissed = sGuildProgressionMgr.DismissGroupForOwner(leader, result);
    Tell(leader, dismissed ? result : "Automatic managed-raid dismissal could not complete: " + result);
    LOG_INFO("module.wowprogression.raidleader",
        "[RaidLeaderFlow] state=auto-dismiss result={} detail={}",
        dismissed ? "queued" : "failed", result);
#else
    Tell(leader, "Automatic managed-raid dismissal is unavailable because Guild Progression is not loaded.");
#endif
    return true;
}

void RaidLeaderEngine::TransitionFlow(Player* leader, RaidLeaderState& state, RaidLeaderFlowPhase next,
    char const* reason, RaidLeaderProfile const* profile, Creature* boss, RaidLeaderReadiness const* readiness,
    std::string const& detail)
{
    RaidLeaderFlowPhase old = state.flow.phase;
    if (old == next)
        return;

    if (!IsRaidLeaderFlowTransitionAllowed(old, next))
    {
        LOG_ERROR("module.wowprogression.raidleader",
            "[RaidLeaderFlow] rejected invalid transition old={} requested={} reason={}",
            FlowPhaseName(old), FlowPhaseName(next), reason);
        next = RaidLeaderFlowPhase::Paused;
        reason = "invalid-transition";
        if (!IsRaidLeaderFlowTransitionAllowed(old, next))
            return;
    }

    Group* group = leader ? leader->GetGroup() : nullptr;
    std::string groupGuid = group ? group->GetGUID().ToString() : "none";
    std::string bossGuid = boss ? boss->GetGUID().ToString() : state.flow.bossGuid.ToString();
    std::string pullerGuid = state.flow.pullerGuid.ToString();
    uint32 managedBots = readiness ? readiness->managedBots : 0;
    uint32 readyBots = readiness ? readiness->readyBots : 0;
    uint32 aliveBots = readiness ? readiness->aliveBots : 0;
    uint32 combatBots = readiness ? readiness->combatBots : 0;

    LOG_INFO("module.wowprogression.raidleader",
        "[RaidLeaderFlow] old={} new={} reason={} detail={} leader={} leaderGuid={} groupGuid={} map={} "
        "instance={} raidKey={} raid={} encounter={} profile={} boss={} bossEntry={} bossGuid={} pullerGuid={} "
        "phaseElapsedMs={} encounterIndex={} expectedIndex={} managed={} ready={} alive={} inCombat={}",
        FlowPhaseName(old), FlowPhaseName(next), reason, detail, leader ? leader->GetName() : "none",
        leader ? leader->GetGUID().ToString() : "none", groupGuid, leader ? leader->GetMapId() : 0,
        leader ? leader->GetInstanceId() : 0, state.flow.raidKey, profile ? profile->raidName : "none",
        profile ? profile->bossName : "none", profile ? profile->key : state.flow.profileKey,
        boss ? boss->GetName() : (profile ? profile->bossName : "none"), boss ? boss->GetEntry() : 0,
        bossGuid, pullerGuid, state.flow.phaseElapsedMs, state.flow.encounterIndex,
        state.flow.expectedEncounterIndex, managedBots, readyBots, aliveBots, combatBots);

    state.flow.phase = next;
    state.flow.phaseElapsedMs = 0;
    if (next == RaidLeaderFlowPhase::Pulling)
        state.flow.pullAttackFallbackIssued = false;
    if (next != RaidLeaderFlowPhase::Ready)
        state.flow.pullCommandRejectCount = 0;
    if (next != RaidLeaderFlowPhase::Ready)
        state.flow.readyStableMs = 0;
    if (next != RaidLeaderFlowPhase::Combat)
        state.flow.combatQuietMs = 0;
    if (next != RaidLeaderFlowPhase::Recovery)
        state.flow.recoveryStableMs = 0;

    // Recovery deliberately holds a spectated raid with +stay while combat settles. Advancing to
    // the next encounter is the ownership hand-back to traversal; release that hold here so v0.5
    // formation can immediately reacquire every bot. Previously the flag survived
    // Recovery -> NextEncounter, and TickTraversalFormation then skipped all 38 followers because
    // each still had the non-combat stay strategy -- the formation appeared to vanish after boss 1.
    if ((next == RaidLeaderFlowPhase::NextEncounter || next == RaidLeaderFlowPhase::Ready) &&
        state.traversalMainTankDownStayApplied)
        SetRaidStayForMainTankDown(leader, state, false);

    // v0.3.2 (RAIDLEADERTESTFINDINGS.md problem 1): traversal only ticks while the flow is
    // actively watching/pulling trash (see the Update() gate below), but leaving stale latches
    // (a mid-quiet-window "combat seen" flag, a no-target streak, a pending retry timer) armed
    // across a pause/stop/wipe/complete meant the *next* Go() or the next Ready->Watching->Ready
    // cycle could resume from a half-finished traversal tick instead of a clean one. Reset the
    // whole traversal latch set on every transition into Paused/Watching/Recovery -- covering
    // stop (.raidleader off / disconnect -> Watching), pause (any Paused transition), wipe
    // (EnterFlowRecovery -> Recovery), and complete (raid-flow-complete -> Paused) alike -- so
    // "restored" means the mechanism truly goes idle, not just visually so.
    if (next == RaidLeaderFlowPhase::Paused || next == RaidLeaderFlowPhase::Watching ||
        next == RaidLeaderFlowPhase::Recovery)
    {
        // v0.4.10: hold the raid together in place instead of releasing everyone to native
        // follow-the-human when the leader is spectating -- see ResetTraversalState's own comment.
        // "session-disabled" (.raidleader off / disconnect) is the one reason that still means
        // "really give full control back", even while spectating -- everything else (unexpected-
        // encounter, raid-flow-complete, pull-rejected, timeouts, a normal boss-defeated recovery,
        // MainTankDown's own eventual timeout, etc.) holds instead of releasing.
        bool holdInPlace = leader && state.spectating &&
            (!reason || std::string(reason) != "session-disabled");
        ResetTraversalState(leader, state, holdInPlace);
    }
}

std::vector<RaidLeaderStatusSnapshot> RaidLeaderEngine::GetStatusSnapshots() const
{
    std::vector<RaidLeaderStatusSnapshot> snapshots;
    snapshots.reserve(_leaders.size());

    for (auto const& [leaderGuid, state] : _leaders)
    {
        if (!state.enabled)
            continue;

        RaidLeaderStatusSnapshot snapshot;
        snapshot.leaderGuidLow = leaderGuid.GetCounter();
        snapshot.active = state.flowRequested || state.flow.sequenceActive;
        snapshot.raidKey = state.flow.raidKey;
        snapshot.phase = FlowPhaseName(state.flow.phase);

        Player* leader = ObjectAccessor::FindConnectedPlayer(leaderGuid);
        RaidLeaderRaidFlowProfile const* flow = leader
            ? FindRaidLeaderRaidFlow(leader->GetMapId())
            : nullptr;
        if (flow)
        {
            snapshot.raidKey = flow->key;
            snapshot.raidName = flow->raidName;
            snapshot.bossesRequired = static_cast<uint32>(flow->encounters.size());
            snapshot.bossesComplete = std::min(
                state.flow.expectedEncounterIndex, snapshot.bossesRequired);

            if (state.activeSubGoalIndex < flow->subGoals.size())
                snapshot.nextObjective = flow->subGoals[state.activeSubGoalIndex].label;
            else if (state.flow.expectedEncounterIndex < flow->encounters.size())
            {
                RaidLeaderEncounterStep const& encounter =
                    flow->encounters[state.flow.expectedEncounterIndex];
                if (RaidLeaderProfile const* profile = ProfileByKey(encounter.profileKey))
                    snapshot.nextObjective = profile->bossName;
            }
            else if (state.flow.raidComplete)
                snapshot.nextObjective = "Raid complete";
        }

        snapshots.push_back(std::move(snapshot));
    }
    return snapshots;
}

void RaidLeaderEngine::ApplyCurrentProfile(Player* leader, bool /*force*/)
{
    if (!leader)
        return;
    RaidLeaderProfile const* profile = nullptr;
    Creature* boss = FindEncounterCreature(leader, &profile);
    if (!profile)
        profile = GetCurrentProfile(leader);
    if (!profile)
    {
        Tell(leader, "No supported encounter is currently detected. Target or engage a boss first.");
        return;
    }

    if (!_config.automateDocumentedCommands)
    {
        Tell(leader, "AutomateDocumentedCommands is disabled in config.");
        return;
    }

    RaidLeaderState* state = nullptr;
    auto stateIt = _leaders.find(leader->GetGUID());
    if (stateIt != _leaders.end())
        state = &stateIt->second;

    if (profile->key == "ssc-lurker" && !_config.lurkerAutoEquipUpgrade)
        Tell(leader, "Lurker auto equip-upgrade is disabled in config.");
    else
        ExecuteActions(leader, profile->onEngage, "manual-apply", state);

    if (boss)
        Tell(leader, "Re-applied Raid Leader overlay for " + profile->bossName + ".");
}

void RaidLeaderEngine::ExecuteActions(Player* leader, std::vector<RaidLeaderAction> const& actions, char const* phase, RaidLeaderState* state)
{
    if (!leader || actions.empty())
        return;
    Group* group = leader->GetGroup();
    if (!group)
        return;

    for (RaidLeaderAction const& action : actions)
    {
        uint32 sent = 0;
        for (GroupReference* ref = group->GetFirstMember(); ref; ref = ref->next())
        {
            Player* member = ref->GetSource();
            if (!member || member == leader || !member->IsInWorld() || member->GetMapId() != leader->GetMapId())
                continue;
            PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(member);
            if (!ai)
                continue;
            if (!SelectorMatches(action.selector, member))
                continue;

            if (state)
            {
                std::string strategy;
                bool enable = false;
                if (ParseCombatStrategyCommand(action.command, strategy, enable))
                {
                    auto& botStrategies = state->combatStrategyBefore[member->GetGUID()];
                    if (botStrategies.find(strategy) == botStrategies.end())
                        botStrategies[strategy] = ai->HasStrategy(strategy, BOT_STATE_COMBAT);
                }
            }

            SendBotCommand(leader, member, action.command, action.reason);
            ++sent;
        }

        if (_config.debug)
            LOG_INFO("module.wowprogression.raidleader", "[RaidLeader] {} action '{}' sent to {} bots ({})", phase, action.command, sent, action.reason);
    }
}

void RaidLeaderEngine::RestoreCombatStrategies(Player* leader, RaidLeaderState& state)
{
    if (!leader || state.combatStrategyBefore.empty())
        return;

    for (auto const& [botGuid, strategies] : state.combatStrategyBefore)
    {
        Player* bot = ObjectAccessor::FindConnectedPlayer(botGuid);
        if (!bot || !bot->IsInWorld() || bot->GetMapId() != leader->GetMapId())
            continue;

        PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(bot);
        if (!ai)
            continue;

        for (auto const& [strategy, wasEnabled] : strategies)
        {
            bool isEnabled = ai->HasStrategy(strategy, BOT_STATE_COMBAT);
            if (isEnabled == wasEnabled)
                continue;

            std::string command = std::string("co ") + (wasEnabled ? "+" : "-") + strategy;
            SendBotCommand(leader, bot, command, "restore pre-encounter combat strategy state");
        }
    }

    state.combatStrategyBefore.clear();
}

bool RaidLeaderEngine::SelectorMatches(RaidLeaderSelector selector, Player* bot) const
{
    if (!bot)
        return false;
    switch (selector)
    {
        case RaidLeaderSelector::AllBots:  return true;
        case RaidLeaderSelector::Shamans: return bot->getClass() == CLASS_SHAMAN;
        case RaidLeaderSelector::Ranged:   return PlayerbotAI::IsRanged(bot);
        case RaidLeaderSelector::MainTank: return PlayerbotAI::IsMainTank(bot);
    }
    return false;
}

void RaidLeaderEngine::SendBotCommand(Player* leader, Player* bot, std::string const& command, std::string const& reason)
{
    PlayerbotAI* ai = PlayerbotsMgr::instance().GetPlayerbotAI(bot);
    if (!ai)
        return;
    ai->HandleCommand(CHAT_MSG_WHISPER, command, leader);
    if (_config.debug)
        LOG_INFO("module.wowprogression.raidleader", "[RaidLeader] {} -> {} : '{}' ({})", leader->GetName(), bot->GetName(), command, reason);
}

void RaidLeaderEngine::Tell(Player* leader, std::string const& message) const
{
    if (!leader || !leader->GetSession())
        return;
    ChatHandler handler(leader->GetSession());
    handler.PSendSysMessage("|cffd4af37[Raid Leader]|r {}", message);
}

void RaidLeaderEngine::PrintStatus(Player* leader)
{
    if (!leader)
        return;
    ChatHandler handler(leader->GetSession());
    RaidLeaderState const* state = GetState(leader);
    handler.PSendSysMessage("|cffd4af37[Raid Leader]|r module={} session={}", _config.enable ? "enabled" : "disabled", state && state->enabled ? "ON" : "OFF");
    if (state && !state->profileKey.empty())
    {
        if (RaidLeaderProfile const* profile = ProfileByKey(state->profileKey))
            handler.PSendSysMessage("Current encounter: {} ({})", profile->bossName, RaidLeaderCoverageName(profile->coverage));
    }
    else
        handler.SendSysMessage("Current encounter: none detected");
    if (state)
    {
        handler.PSendSysMessage("Autonomous flow: {} | feature={} | run={} | spectate={}", FlowPhaseName(state->flow.phase),
            _config.autonomousFlowEnable ? "enabled" : "disabled", state->flowRequested ? "GO" : "idle",
            state->spectating ? "ON" : "off");
        if (RaidLeaderRaidFlowProfile const* flow = FindRaidLeaderRaidFlow(leader->GetMapId()))
        {
            if (state->activeSubGoalIndex < flow->subGoals.size())
            {
                RaidLeaderSubGoal const& subGoal = flow->subGoals[state->activeSubGoalIndex];
                handler.PSendSysMessage("Sub-goal: {}/{} {} ({})", state->activeSubGoalIndex + 1,
                    flow->subGoals.size(), subGoal.label,
                    subGoal.type == RaidLeaderSubGoalType::Area ? "area" : "boss");
            }
            handler.PSendSysMessage("Content: {} | required raid size: {} | progression session: {}",
                flow->key, flow->requiredSize, state->flow.guildProgressionRaidSessionId);
        }
        if (!state->spectateProxyGuid.IsEmpty())
        {
            std::string proxyName;
            sCharacterCache->GetCharacterNameByGuid(state->spectateProxyGuid, proxyName);
            handler.PSendSysMessage("Spectate proxy: watching through '{}'", proxyName.empty() ? "?" : proxyName);
        }
        // v0.4.34 observability -- read-only telemetry, see the three counters' header comments.
        handler.PSendSysMessage("Aggro redirects: {} | Large-pack holds: {} | Largest pack seen: {}",
            state->traversalAggroRedirectCount, state->traversalLargePackHoldCount, state->traversalLargestPackSeen);
        // v0.4.35 observability -- same philosophy, for the front-guard positioning gate.
        handler.PSendSysMessage("Front-guard holds: {}", state->traversalFrontGuardHoldCount);
        // v0.4.36 observability -- same philosophy, for the target-volatility guard.
        handler.PSendSysMessage("Target-volatility holds: {}", state->traversalTargetVolatilityHoldCount);
        // v0.4.37 observability -- total members actively regrouped, automatic hold-ticks + manual
        // '.raidleader regroup' combined (both feed the same counter).
        handler.PSendSysMessage("Members actively regrouped (session total): {}", state->traversalRegroupMovedTotal);
    }
}

void RaidLeaderEngine::PrintGuide(Player* leader)
{
    if (!leader)
        return;
    ChatHandler handler(leader->GetSession());
    RaidLeaderProfile const* profile = nullptr;
    Creature* creature = FindEncounterCreature(leader, &profile);
    if (!profile)
        profile = GetCurrentProfile(leader);
    if (!profile)
    {
        handler.SendSysMessage("|cffd4af37[Raid Leader]|r Target or engage a supported raid boss to show its profile.");
        return;
    }

    handler.PSendSysMessage("|cffd4af37[Raid Leader]|r {} — {}", profile->bossName, profile->raidName);
    handler.PSendSysMessage("Overlay mode: {}", RaidLeaderCoverageName(profile->coverage));
    if (!profile->nativeSummary.empty())
        handler.PSendSysMessage("Native: {}", profile->nativeSummary);
    if (!profile->advisory.empty())
        handler.PSendSysMessage("Leader note: {}", profile->advisory);
    if (!profile->onEngage.empty())
    {
        handler.SendSysMessage("Overlay commands:");
        for (RaidLeaderAction const& action : profile->onEngage)
            handler.PSendSysMessage("  {} — {}", action.command, action.reason);
    }
    if (creature)
        handler.PSendSysMessage("Detected target: {} | HP {:.1f}%", creature->GetName(), creature->GetHealthPct());
}
