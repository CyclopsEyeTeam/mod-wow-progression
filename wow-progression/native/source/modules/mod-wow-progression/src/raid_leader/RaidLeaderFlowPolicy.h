#pragma once

#include "Define.h"

enum class RaidLeaderFlowPhase
{
    Watching,
    Ready,
    Activating,
    Pulling,
    Combat,
    Recovery,
    NextEncounter,
    Paused
};

enum class RaidLeaderTimedDecision
{
    Wait,
    Advance,
    Timeout
};

enum class RaidLeaderInteractionDecision
{
    Wait,
    Confirmed,
    Retry,
    Block
};

constexpr RaidLeaderInteractionDecision EvaluateRaidLeaderInteraction(bool confirmed,
    bool attemptPending, uint32 cooldownMs, uint32 attempts, uint32 maxAttempts)
{
    if (confirmed)
        return RaidLeaderInteractionDecision::Confirmed;
    if (!attemptPending || cooldownMs > 0)
        return RaidLeaderInteractionDecision::Wait;
    return attempts >= maxAttempts ? RaidLeaderInteractionDecision::Block :
        RaidLeaderInteractionDecision::Retry;
}

constexpr bool IsRaidLeaderMassCasualty(uint32 managedBots, uint32 deadBots, uint32 thresholdPct)
{
    return managedBots > 0 && deadBots * 100 >= managedBots * thresholdPct;
}

constexpr uint32 ConstrainRaidLeaderRouteCursorToBossGate(uint32 cursor, uint32 gateStart,
    uint32 gateEnd, bool gateActive)
{
    return gateActive && cursor > gateEnd ? gateStart : cursor;
}

constexpr uint32 ConstrainRaidLeaderRouteSearchToBossGate(uint32 cursor, uint32 endExclusive,
    uint32 gateEnd, bool gateActive)
{
    uint32 gateEndExclusive = gateEnd + 1;
    return gateActive && cursor <= gateEnd && endExclusive > gateEndExclusive
        ? gateEndExclusive : endExclusive;
}

constexpr bool IsRaidLeaderFlowTransitionAllowed(RaidLeaderFlowPhase oldPhase,
    RaidLeaderFlowPhase newPhase)
{
    if (oldPhase == newPhase)
        return true;

    switch (oldPhase)
    {
        case RaidLeaderFlowPhase::Watching:
            return newPhase == RaidLeaderFlowPhase::Ready || newPhase == RaidLeaderFlowPhase::Combat ||
                newPhase == RaidLeaderFlowPhase::Paused;
        case RaidLeaderFlowPhase::Ready:
            return newPhase == RaidLeaderFlowPhase::Activating || newPhase == RaidLeaderFlowPhase::Pulling ||
                newPhase == RaidLeaderFlowPhase::Combat ||
                newPhase == RaidLeaderFlowPhase::Recovery || newPhase == RaidLeaderFlowPhase::Paused ||
                newPhase == RaidLeaderFlowPhase::Watching;
        case RaidLeaderFlowPhase::Activating:
            return newPhase == RaidLeaderFlowPhase::Combat || newPhase == RaidLeaderFlowPhase::Recovery ||
                newPhase == RaidLeaderFlowPhase::Paused || newPhase == RaidLeaderFlowPhase::Watching;
        case RaidLeaderFlowPhase::Pulling:
            return newPhase == RaidLeaderFlowPhase::Combat || newPhase == RaidLeaderFlowPhase::Recovery ||
                newPhase == RaidLeaderFlowPhase::Paused || newPhase == RaidLeaderFlowPhase::Watching;
        case RaidLeaderFlowPhase::Combat:
            return newPhase == RaidLeaderFlowPhase::Recovery || newPhase == RaidLeaderFlowPhase::Paused ||
                newPhase == RaidLeaderFlowPhase::Watching;
        case RaidLeaderFlowPhase::Recovery:
            return newPhase == RaidLeaderFlowPhase::NextEncounter || newPhase == RaidLeaderFlowPhase::Paused ||
                newPhase == RaidLeaderFlowPhase::Watching;
        case RaidLeaderFlowPhase::NextEncounter:
            return newPhase == RaidLeaderFlowPhase::Ready || newPhase == RaidLeaderFlowPhase::Combat ||
                newPhase == RaidLeaderFlowPhase::Paused || newPhase == RaidLeaderFlowPhase::Watching;
        case RaidLeaderFlowPhase::Paused:
            return newPhase == RaidLeaderFlowPhase::Combat || newPhase == RaidLeaderFlowPhase::Watching;
    }
    return false;
}

constexpr RaidLeaderTimedDecision EvaluateRaidLeaderStableWindow(bool guardsSatisfied, uint32 stableMs,
    uint32 phaseElapsedMs, uint32 requiredStableMs, uint32 timeoutMs)
{
    if (guardsSatisfied && stableMs >= requiredStableMs)
        return RaidLeaderTimedDecision::Advance;
    if (phaseElapsedMs >= timeoutMs)
        return RaidLeaderTimedDecision::Timeout;
    return RaidLeaderTimedDecision::Wait;
}

constexpr RaidLeaderTimedDecision EvaluateRaidLeaderTimeout(uint32 phaseElapsedMs, uint32 timeoutMs)
{
    return phaseElapsedMs >= timeoutMs ? RaidLeaderTimedDecision::Timeout : RaidLeaderTimedDecision::Wait;
}
