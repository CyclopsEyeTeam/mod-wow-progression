#include "RaidLeaderEngine.h"

#include "Chat.h"
#include "Player.h"
#include "WorldSession.h"
#include "ScriptMgr.h"
#include "ObjectGuid.h"
#include "ObjectAccessor.h"
#include "Log.h"

#include <algorithm>
#include <cctype>
#include <map>
#include <string>
#include <vector>

using namespace Acore::ChatCommands;

// ---------------------------------------------------------------------------
// v0.3.3: route recorder. A dev/authoring tool only -- deliberately NOT part of
// RaidLeaderEngine (the runtime traversal/encounter engine we just hotfixed for
// a live teleport bug) so it carries zero risk to that code. Its only job is to
// let a GM walk a raid's real path in-game and capture GPS-style waypoints as
// they go, closing the gap RAIDLEADERTESTFINDINGS.md problem 3 identified:
// "the generic crawler needs real route intent, not turn-by-turn instructions
// or nearest-hostile guessing." Output is deliberately copy/paste-friendly
// (one tagged [RaidLeaderRoute] line per point, in chat and in the worldserver
// log) rather than written to any file this module can reach -- turning that
// captured data into real RaidLeaderCatalog route nodes is a separate step.
namespace
{
    struct RaidLeaderRoutePoint
    {
        std::string nodeType;
        std::string label;
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float o = 0.0f;
        uint32 mapId = 0;
        uint32 zoneId = 0;
    };

    struct RaidLeaderRouteRecording
    {
        std::string routeKey;
        // Public v0.5 authoring vocabulary. Runtime support for older catalog names remains in
        // RaidLeaderCatalog, but new captures use seven unambiguous semantic types.
        std::string currentType = "MOVE";
        std::vector<RaidLeaderRoutePoint> points;

        // v0.4.1: auto-sampling ("any better way to do the route recording other than manual
        // entry for everything?"). Mirrors RaidLeaderEngine's own Phase 2 breadcrumb-trail
        // pattern (RecordTraversalTrailPoint) -- while autoRecording is on, TickRouteRecorderAutoSampling
        // (below) appends a point every world tick the player has moved at least autoSpacing yards
        // from the last captured point, so a GM can just walk the path instead of spamming
        // '.raidleader route mark' by hand. Manual '.raidleader route mark [label]' still works at
        // any time (e.g. to label a boss or rally point precisely) and re-syncs the auto anchor so
        // the next auto point measures from wherever the manual mark was, not from drift.
        bool autoRecording = false;
        float autoSpacing = 5.0f;
        float lastAutoX = 0.0f;
        float lastAutoY = 0.0f;
        float lastAutoZ = 0.0f;
    };

    // Keyed per-recording-player so more than one GM could record independently; purely
    // in-memory (a worldserver restart loses an in-progress recording) since "dump" exists
    // specifically so the data leaves this process immediately via chat/log, not to be relied on
    // as durable storage in its own right.
    std::map<ObjectGuid, RaidLeaderRouteRecording> s_routeRecordings;

    std::string CanonicalRouteNodeType(std::string type)
    {
        type.erase(std::remove_if(type.begin(), type.end(), [](unsigned char c)
        {
            return c == '-' || c == '_' || std::isspace(c);
        }), type.end());
        std::transform(type.begin(), type.end(), type.begin(), [](unsigned char c) { return std::toupper(c); });

        if (type == "MOVE") return "MOVE";
        if (type == "FORMATION") return "FORMATION";
        if (type == "BOSS") return "BOSS";
        if (type == "MOVINGBOSS") return "MOVINGBOSS";
        if (type == "INTERACT") return "INTERACT";
        if (type == "TRASHSPAWN") return "TRASHSPAWN";
        if (type == "STEPS") return "STEPS";

        // Compatibility aliases normalize old recording habits into the new vocabulary.
        if (type == "RALLY" || type == "REGROUP" || type == "CHECKPOINT") return "FORMATION";
        if (type == "TRASH") return "TRASHSPAWN";
        return {};
    }

    // v0.4.1: called every world tick from playerbot_raid_leader_world::OnUpdate. Deliberately a
    // free function in this same anonymous namespace (not touching RaidLeaderEngine.cpp at all)
    // so it carries the same "zero risk to the live traversal engine" property the route recorder
    // has always had -- this only ever reads player position and appends to the recorder's own
    // in-memory state.
    void TickRouteRecorderAutoSampling()
    {
        for (auto& [guid, recording] : s_routeRecordings)
        {
            if (!recording.autoRecording)
                continue;

            Player* player = ObjectAccessor::FindConnectedPlayer(guid);
            if (!player || !player->IsInWorld())
                continue;

            if (player->GetDistance(recording.lastAutoX, recording.lastAutoY, recording.lastAutoZ) <
                recording.autoSpacing)
                continue;

            RaidLeaderRoutePoint point;
            point.nodeType = recording.currentType;
            point.label = "";
            point.x = player->GetPositionX();
            point.y = player->GetPositionY();
            point.z = player->GetPositionZ();
            point.o = player->GetOrientation();
            point.mapId = player->GetMapId();
            point.zoneId = player->GetZoneId();
            recording.points.push_back(point);

            recording.lastAutoX = point.x;
            recording.lastAutoY = point.y;
            recording.lastAutoZ = point.z;

            LOG_INFO("module.wowprogression.raidleader",
                "[RaidLeaderRoute] key={} index={} type={} label=- x={:.2f} y={:.2f} z={:.2f} o={:.4f} "
                "map={} zone={} recordedBy={} (auto)",
                recording.routeKey, static_cast<uint32>(recording.points.size() - 1), point.nodeType,
                point.x, point.y, point.z, point.o, point.mapId, point.zoneId, player->GetName());
        }
    }
}

class playerbot_raid_leader_world : public WorldScript
{
public:
    playerbot_raid_leader_world() : WorldScript("playerbot_raid_leader_world", { WORLDHOOK_ON_UPDATE, WORLDHOOK_ON_AFTER_CONFIG_LOAD }) { }

    void OnAfterConfigLoad(bool /*reload*/) override
    {
        RaidLeaderEngine::Instance().LoadConfig();
    }

    void OnUpdate(uint32 diff) override
    {
        RaidLeaderEngine::Instance().Update(diff);
        TickRouteRecorderAutoSampling();
    }
};

// v0.3.6: crash-prevention hook for .raidleader spectatebot (Player::SetViewpoint far sight).
// Every logout (leader or bot) is checked internally by RaidLeaderEngine::OnPlayerLogout -- if the
// player logging out is currently someone's spectate-proxy target, that leader's viewpoint is
// detached right here, before the Player object is destroyed. See RaidLeaderEngine.h/.cpp for why
// this specific hook and timing matter (Player::SetViewpoint's own "must immediately set seer back
// otherwise may crash" comment).
// v0.4.29: PLAYERHOOK_ON_PLAYER_JUST_DIED added alongside the existing logout hook -- see
// RaidLeaderEngine::OnPlayerDied's own comment for the user-reported bug this covers ("if a bot
// dies while spectating you cannot move character until relog").
class playerbot_raid_leader_player : public PlayerScript
{
public:
    playerbot_raid_leader_player() : PlayerScript("playerbot_raid_leader_player",
        { PLAYERHOOK_ON_LOGOUT, PLAYERHOOK_ON_PLAYER_JUST_DIED }) { }

    void OnPlayerLogout(Player* player) override
    {
        RaidLeaderEngine::Instance().OnPlayerLogout(player);
    }

    void OnPlayerJustDied(Player* player) override
    {
        RaidLeaderEngine::Instance().OnPlayerDied(player);
    }
};

class cs_playerbot_raid_leader : public CommandScript
{
public:
    cs_playerbot_raid_leader() : CommandScript("cs_playerbot_raid_leader") { }

    ChatCommandTable GetCommands() const override
    {
        static ChatCommandTable routeTable =
        {
            { "start",  HandleRouteStart,  SEC_PLAYER, Console::No },
            { "auto",   HandleRouteAuto,   SEC_PLAYER, Console::No },
            { "type",   HandleRouteType,   SEC_PLAYER, Console::No },
            { "mark",   HandleRouteMark,   SEC_PLAYER, Console::No },
            { "undo",   HandleRouteUndo,   SEC_PLAYER, Console::No },
            { "list",   HandleRouteList,   SEC_PLAYER, Console::No },
            { "dump",   HandleRouteDump,   SEC_PLAYER, Console::No },
            { "cancel", HandleRouteCancel, SEC_PLAYER, Console::No }
        };
        static ChatCommandTable raidLeaderTable =
        {
            { "on",       HandleOn,       SEC_PLAYER,     Console::No },
            { "off",      HandleOff,      SEC_PLAYER,     Console::No },
            { "go",       HandleGo,       SEC_PLAYER,     Console::No },
            { "spectate", HandleSpectate, SEC_PLAYER,     Console::No },
            { "spectatebot", HandleSpectateBot, SEC_PLAYER, Console::No },
            { "status",   HandleStatus,   SEC_PLAYER,     Console::No },
            { "regroup",  HandleRegroup,  SEC_PLAYER,     Console::No },
            { "guide",    HandleGuide,    SEC_PLAYER,     Console::No },
            { "apply",    HandleApply,    SEC_PLAYER,     Console::No },
            { "route",    routeTable },
            { "reload",   HandleReload,   SEC_GAMEMASTER, Console::No },
            { "version",  HandleVersion,  SEC_PLAYER,     Console::No }
        };
        static ChatCommandTable commandTable = { { "raidleader", raidLeaderTable } };
        return commandTable;
    }

    // -----------------------------------------------------------------
    // v0.3.3: route recorder (".raidleader route ..."). See the namespace
    // comment above HandleRouteStart's declaration site (top of file) for what
    // this is for. Typical session:
    //   .raidleader route start mc
    //   .raidleader route type FORMATION
    //   .raidleader route mark Entrance
    //   .raidleader route type MOVE
    //   .raidleader route mark            (repeat while walking the path)
    //   .raidleader route type BOSS
    //   .raidleader route mark Lucifron
    //   .raidleader route dump            (paste the output back)
    //
    // v0.4.1: or skip the repeated manual marks for plain traversal --
    //   .raidleader route start mc
    //   .raidleader route auto on 5       (auto-captures a point every 5yd while you walk)
    //   .raidleader route type TRASHSPAWN (change type any time; applies to auto points from here on)
    //   .raidleader route mark Big Bad    (manual mark still works, e.g. to label a boss precisely)
    //   .raidleader route auto off
    //   .raidleader route dump
    // -----------------------------------------------------------------

    static bool HandleRouteStart(ChatHandler* handler, Optional<std::string> routeKeyArg)
    {
        Player* player = handler->GetSession()->GetPlayer();
        RaidLeaderRouteRecording& rec = s_routeRecordings[player->GetGUID()];
        rec = RaidLeaderRouteRecording();
        rec.routeKey = routeKeyArg.value_or("route");
        handler->PSendSysMessage(
            "|cff55ff55[Raid Leader]|r Route recording started, key='{}'. Walk to each point and use "
            "'.raidleader route mark [label]' to capture it.", rec.routeKey);
        handler->SendSysMessage(
            "Use '.raidleader route type <NODETYPE>' to set the type for the marks that follow (default MOVE). "
            "Types: MOVE, FORMATION, BOSS, MOVINGBOSS, INTERACT, TRASHSPAWN, STEPS.");
        handler->SendSysMessage(
            "Tip: '.raidleader route auto on [spacingYards]' auto-captures a point every time you've walked that "
            "far, so you don't have to '.raidleader route mark' by hand for plain traversal.");
        return true;
    }

    static bool HandleRouteAuto(ChatHandler* handler, Optional<std::string> stateArg, Optional<float> spacingArg)
    {
        Player* player = handler->GetSession()->GetPlayer();
        auto it = s_routeRecordings.find(player->GetGUID());
        if (it == s_routeRecordings.end())
        {
            handler->SendSysMessage("|cffff5555[Raid Leader]|r No active recording. Use '.raidleader route start <key>' first.");
            return false;
        }

        std::string state = stateArg.value_or("");
        std::transform(state.begin(), state.end(), state.begin(), ::tolower);

        if (state.empty())
        {
            handler->PSendSysMessage("|cffd4af37[Raid Leader]|r Auto-sampling is {} (spacing={:.1f}yd). "
                "Usage: '.raidleader route auto on [spacingYards]' or '.raidleader route auto off'.",
                it->second.autoRecording ? "ON" : "off", it->second.autoSpacing);
            return true;
        }

        if (state == "off")
        {
            it->second.autoRecording = false;
            handler->SendSysMessage("|cff55ff55[Raid Leader]|r Auto-sampling stopped. Manual '.raidleader route mark' still works.");
            return true;
        }

        if (state != "on")
        {
            handler->SendSysMessage("|cffff5555[Raid Leader]|r Usage: '.raidleader route auto on [spacingYards]' or '.raidleader route auto off'.");
            return false;
        }

        if (spacingArg && *spacingArg > 0.0f)
            it->second.autoSpacing = *spacingArg;

        it->second.lastAutoX = player->GetPositionX();
        it->second.lastAutoY = player->GetPositionY();
        it->second.lastAutoZ = player->GetPositionZ();
        it->second.autoRecording = true;

        handler->PSendSysMessage(
            "|cff55ff55[Raid Leader]|r Auto-sampling ON, spacing={:.1f}yd, type={}. Just walk -- "
            "'.raidleader route type <X>' still changes what auto points get labeled as you go.",
            it->second.autoSpacing, it->second.currentType);
        return true;
    }

    static bool HandleRouteType(ChatHandler* handler, Optional<std::string> nodeTypeArg)
    {
        Player* player = handler->GetSession()->GetPlayer();
        auto it = s_routeRecordings.find(player->GetGUID());
        if (it == s_routeRecordings.end())
        {
            handler->SendSysMessage("|cffff5555[Raid Leader]|r No active recording. Use '.raidleader route start <key>' first.");
            return false;
        }
        if (!nodeTypeArg)
        {
            handler->PSendSysMessage("|cffd4af37[Raid Leader]|r Current mark type: {}", it->second.currentType);
            return true;
        }
        std::string type = CanonicalRouteNodeType(*nodeTypeArg);
        if (type.empty())
        {
            handler->SendSysMessage("|cffff5555[Raid Leader]|r Unknown route type. Use MOVE, FORMATION, BOSS, "
                "MOVINGBOSS, INTERACT, TRASHSPAWN, or STEPS.");
            return false;
        }
        it->second.currentType = type;
        handler->PSendSysMessage("|cff55ff55[Raid Leader]|r Mark type set to {}.", type);
        return true;
    }

    static bool HandleRouteMark(ChatHandler* handler, Optional<std::string> labelArg)
    {
        Player* player = handler->GetSession()->GetPlayer();
        auto it = s_routeRecordings.find(player->GetGUID());
        if (it == s_routeRecordings.end())
        {
            handler->SendSysMessage("|cffff5555[Raid Leader]|r No active recording. Use '.raidleader route start <key>' first.");
            return false;
        }

        RaidLeaderRoutePoint point;
        point.nodeType = it->second.currentType;
        point.label = labelArg.value_or("");
        point.x = player->GetPositionX();
        point.y = player->GetPositionY();
        point.z = player->GetPositionZ();
        point.o = player->GetOrientation();
        point.mapId = player->GetMapId();
        point.zoneId = player->GetZoneId();
        it->second.points.push_back(point);

        // v0.4.1: keep the auto-sampling anchor in sync with every manual mark too, so the next
        // auto-captured point measures spacing from wherever this manual mark actually was rather
        // than wherever auto-sampling last happened to fire.
        it->second.lastAutoX = point.x;
        it->second.lastAutoY = point.y;
        it->second.lastAutoZ = point.z;

        uint32 index = static_cast<uint32>(it->second.points.size() - 1);
        handler->PSendSysMessage(
            "[RaidLeaderRoute] key={} index={} type={} label={} x={:.2f} y={:.2f} z={:.2f} o={:.4f} map={} zone={}",
            it->second.routeKey, index, point.nodeType, point.label.empty() ? "-" : point.label,
            point.x, point.y, point.z, point.o, point.mapId, point.zoneId);

        LOG_INFO("module.wowprogression.raidleader",
            "[RaidLeaderRoute] key={} index={} type={} label={} x={:.2f} y={:.2f} z={:.2f} o={:.4f} map={} zone={} recordedBy={}",
            it->second.routeKey, index, point.nodeType, point.label, point.x, point.y, point.z, point.o,
            point.mapId, point.zoneId, player->GetName());

        return true;
    }

    static bool HandleRouteUndo(ChatHandler* handler)
    {
        Player* player = handler->GetSession()->GetPlayer();
        auto it = s_routeRecordings.find(player->GetGUID());
        if (it == s_routeRecordings.end() || it->second.points.empty())
        {
            handler->SendSysMessage("|cffff5555[Raid Leader]|r Nothing to undo.");
            return false;
        }
        it->second.points.pop_back();
        handler->PSendSysMessage("|cff55ff55[Raid Leader]|r Removed the last mark. {} point(s) remain.",
            it->second.points.size());
        return true;
    }

    static bool HandleRouteList(ChatHandler* handler)
    {
        Player* player = handler->GetSession()->GetPlayer();
        auto it = s_routeRecordings.find(player->GetGUID());
        if (it == s_routeRecordings.end())
        {
            handler->SendSysMessage("|cffff5555[Raid Leader]|r No active recording.");
            return false;
        }
        handler->PSendSysMessage("|cffd4af37[Raid Leader]|r Route '{}': {} point(s).",
            it->second.routeKey, it->second.points.size());
        uint32 index = 0;
        for (RaidLeaderRoutePoint const& point : it->second.points)
        {
            handler->PSendSysMessage("  [{}] type={} label={} x={:.2f} y={:.2f} z={:.2f} o={:.4f} map={} zone={}",
                index, point.nodeType, point.label.empty() ? "-" : point.label, point.x, point.y, point.z,
                point.o, point.mapId, point.zoneId);
            ++index;
        }
        return true;
    }

    static bool HandleRouteDump(ChatHandler* handler)
    {
        Player* player = handler->GetSession()->GetPlayer();
        auto it = s_routeRecordings.find(player->GetGUID());
        if (it == s_routeRecordings.end() || it->second.points.empty())
        {
            handler->SendSysMessage("|cffff5555[Raid Leader]|r Nothing recorded yet.");
            return false;
        }

        handler->PSendSysMessage("|cffd4af37[Raid Leader]|r --- route dump: key={} ({} points) ---",
            it->second.routeKey, it->second.points.size());
        uint32 index = 0;
        for (RaidLeaderRoutePoint const& point : it->second.points)
        {
            handler->PSendSysMessage(
                "[RaidLeaderRoute] key={} index={} type={} label={} x={:.2f} y={:.2f} z={:.2f} o={:.4f} map={} zone={}",
                it->second.routeKey, index, point.nodeType, point.label.empty() ? "-" : point.label,
                point.x, point.y, point.z, point.o, point.mapId, point.zoneId);
            ++index;
        }
        handler->SendSysMessage(
            "|cffd4af37[Raid Leader]|r --- end dump --- copy the [RaidLeaderRoute] lines above (or pull them from "
            "the worldserver log under the module.wowprogression.raidleader logger) and send them back.");
        return true;
    }

    static bool HandleRouteCancel(ChatHandler* handler)
    {
        Player* player = handler->GetSession()->GetPlayer();
        s_routeRecordings.erase(player->GetGUID());
        handler->SendSysMessage("|cffd4af37[Raid Leader]|r Route recording cleared.");
        return true;
    }

    static bool HandleOn(ChatHandler* handler)
    {
        Player* player = handler->GetSession()->GetPlayer();
        std::string error;
        if (!RaidLeaderEngine::Instance().Enable(player, &error))
        {
            handler->PSendSysMessage("|cffff5555[Raid Leader]|r {}", error);
            return false;
        }
        handler->SendSysMessage("|cff55ff55[Raid Leader]|r ON. Coordinator armed. Use |cffffff00.raidleader go|r to begin the autonomous raid sequence.");
        RaidLeaderEngine::Instance().PrintGuide(player);
        return true;
    }

    static bool HandleGo(ChatHandler* handler)
    {
        Player* player = handler->GetSession()->GetPlayer();
        std::string error;
        if (!RaidLeaderEngine::Instance().Go(player, &error))
        {
            handler->PSendSysMessage("|cffff5555[Raid Leader]|r {}", error);
            return false;
        }
        handler->SendSysMessage("|cff55ff55[Raid Leader]|r GO accepted.");
        return true;
    }

    static bool HandleOff(ChatHandler* handler)
    {
        Player* player = handler->GetSession()->GetPlayer();
        RaidLeaderEngine::Instance().Disable(player, true);
        handler->SendSysMessage("|cffd4af37[Raid Leader]|r OFF. Temporary encounter strategies restored where configured.");
        return true;
    }

    // v0.3.4: observe-only mode. No arg toggles; "on"/"off" (or common synonyms) set it
    // explicitly. Deliberately zero movement/teleport component -- see the v0.3.3
    // fall-through-floor incident in CHANGELOG.md. Uses Optional<std::string> even for a single
    // parameter per this project's established convention (see HandleRouteStart et al.) so an
    // incomplete/malformed invocation still reaches this handler's own usage text instead of the
    // chat-command framework's generic "no detailed usage" fallback.
    static bool HandleSpectate(ChatHandler* handler, Optional<std::string> modeArg)
    {
        Player* player = handler->GetSession()->GetPlayer();
        bool enable = !RaidLeaderEngine::Instance().IsSpectating(player);
        if (modeArg)
        {
            std::string mode = *modeArg;
            std::transform(mode.begin(), mode.end(), mode.begin(), ::tolower);
            if (mode == "on" || mode == "1" || mode == "true" || mode == "enable")
                enable = true;
            else if (mode == "off" || mode == "0" || mode == "false" || mode == "disable")
                enable = false;
            else
            {
                handler->PSendSysMessage(
                    "|cffff5555[Raid Leader]|r Usage: .raidleader spectate [on|off] (no argument toggles)");
                return false;
            }
        }

        std::string error;
        if (!RaidLeaderEngine::Instance().SetSpectate(player, enable, &error))
        {
            handler->PSendSysMessage("|cffff5555[Raid Leader]|r {}", error);
            return false;
        }

        if (enable)
            handler->SendSysMessage(
                "|cff55ff55[Raid Leader]|r Spectate ON. You are damage-immune and untargetable; the "
                "autonomous flow no longer requires you to target/tank/heal. You will not be moved.");
        else
            handler->SendSysMessage("|cffd4af37[Raid Leader]|r Spectate OFF. Normal participation rules restored.");
        return true;
    }

    // v0.3.6: watch through one of your OWN offline alts instead of standing immune and idle.
    // Brings the named character online (same real add-bot path Guild Progression already reuses)
    // if it isn't already, then redirects your camera to it with Player::SetViewpoint (real WoW
    // far-sight mechanic) -- your own character never moves and is never puppeted. Requires
    // '.raidleader on' first (this piggybacks on the existing spectate immunity/readiness bypass).
    // Login is asynchronous: if the character wasn't already online, run this again in a few
    // seconds once it's in the world.
    // v0.3.8: also works for any character already in your raid/party group, any account --
    // being in the group is its own trust boundary, so you can watch through the Main Tank (or
    // anyone else present) without them needing to be your own alt.
    static bool HandleSpectateBot(ChatHandler* handler, Optional<std::string> nameArg)
    {
        if (!nameArg || nameArg->empty())
        {
            handler->PSendSysMessage(
                "|cffff5555[Raid Leader]|r Usage: .raidleader spectatebot <character name> "
                "(one of your own offline alts, or anyone currently in your raid group). "
                "'.raidleader spectate off' returns your view.");
            return false;
        }

        Player* player = handler->GetSession()->GetPlayer();
        std::string message;
        bool attached = RaidLeaderEngine::Instance().SetSpectateProxy(player, *nameArg, &message);
        handler->PSendSysMessage("{}[Raid Leader]|r {}", attached ? "|cff55ff55" : "|cffff5555", message);
        return attached;
    }

    static bool HandleStatus(ChatHandler* handler)
    {
        RaidLeaderEngine::Instance().PrintStatus(handler->GetSession()->GetPlayer());
        return true;
    }

    // v0.4.37 (2026-08-31, this session, direct user request while live-testing v0.4.36: "bots all
    // spread too, we need a regroup option i suppose", backed by a screenshot showing the raid
    // genuinely scattered across the room). Immediate, on-demand call-in: every managed, out-of-
    // combat raid member beyond the cohesion radius gets sent straight to the Main Tank's current
    // position. See RaidLeaderEngine::RegroupStragglers for the full mechanism -- this same helper
    // now also runs automatically on every cohesion hold tick, so this command is for right now,
    // not the only time it fires.
    static bool HandleRegroup(ChatHandler* handler)
    {
        Player* player = handler->GetSession()->GetPlayer();
        uint32 moved = 0;
        std::string error;
        if (!RaidLeaderEngine::Instance().RegroupNow(player, &moved, &error))
        {
            handler->PSendSysMessage("|cffff5555[Raid Leader]|r {}", error);
            return false;
        }
        if (moved > 0)
            handler->PSendSysMessage("|cff55ff55[Raid Leader]|r Regroup: calling {} straggler(s) in to the Main Tank.", moved);
        else
            handler->SendSysMessage("|cff55ff55[Raid Leader]|r Regroup: everyone out of combat is already close to the Main Tank.");
        return true;
    }

    static bool HandleGuide(ChatHandler* handler)
    {
        RaidLeaderEngine::Instance().PrintGuide(handler->GetSession()->GetPlayer());
        return true;
    }

    static bool HandleApply(ChatHandler* handler)
    {
        RaidLeaderEngine::Instance().ApplyCurrentProfile(handler->GetSession()->GetPlayer(), true);
        return true;
    }

    static bool HandleReload(ChatHandler* handler)
    {
        RaidLeaderEngine::Instance().LoadConfig();
        handler->SendSysMessage("|cff55ff55[Raid Leader]|r configuration reloaded.");
        return true;
    }

    static bool HandleVersion(ChatHandler* handler)
    {
        handler->SendSysMessage(
            "Playerbot Raid Leader v0.5.18 (semantic route recording and stepped traversal)");
        handler->SendSysMessage("  Destroy Egg casts are allowed to finish before movement or another egg action is issued.");
        handler->SendSysMessage("  Razorgore approaches within four yards and repositions when an accepted cast leaves an egg intact.");
        handler->SendSysMessage("Source-backed orchestration overlay for mod-playerbots raid strategies.");
        handler->SendSysMessage("  Route reconciliation cannot cross the currently expected boss sub-goal.");
        handler->SendSysMessage("  Main Tank starts Ragnaros through Majordomo after final-gate formation.");
        handler->SendSysMessage("  An early Baron Geddon pickup briefly drags back over the Main Tank's safe trail.");
        handler->SendSysMessage("  Incidental aggro cancels an obsolete approach and diverts the Main Tank to the live threat.");
        handler->SendSysMessage("  Managed raid clears announce a 60-second looting countdown, then dismiss roster bots safely.");
        handler->SendSysMessage("  BWL now follows its recorded route and eight boss sub-goals; the Main Tank starts Nefarian.");
        handler->SendSysMessage("  Razorgore orb/eggs and Vaelastrasz dialogue start autonomously after formation.");
        handler->SendSysMessage("  Playerbots retains ordinary encounter movement and combat ownership.");
        handler->SendSysMessage("v0.4.44 (2026-09-01, this session, live-test finding right after a '.raidleader spectate' on/off cycle: \"regroup dosent seem to do much even though group is split\"): pulled a fresh Server.log before writing anything, per standing discipline -- found `[RaidLeaderRegroup] state=auto tank=... moved=0 skippedCombat=0 skippedStay=38 near=27 required=34` repeating identically, tick after tick, with zero change. skippedStay=38 means literally every non-tank managed bot RegroupStragglers looked at had the real Playerbots \"stay\" NonCombatStrategy active, which blocks movement outright -- both the automatic Cohesion-hold regroup and the manual '.raidleader regroup' command hit the exact same wall, matching \"regroup doesn't do much\" precisely. ROOT CAUSE: ResetTraversalState's holdInPlace branch applies a raid-wide '+stay' hold (SetRaidStayForMainTankDown) whenever a pause/wipe/stop transition lands while state.spectating is true -- confirmed by grep that this is now the ONLY real caller of that apply=true path left in this file (the older mechanism it was originally named for, a genuinely-downed Main Tank, is itself commented as superseded). But SetSpectate -- the function '.raidleader spectate off' actually calls -- never released that hold itself; it only ever got lifted by ResetTraversalState's OWN holdInPlace=false branch, which only runs on the NEXT unrelated pause/resume transition, not on the spectate toggle. So turning spectate off correctly restored the leader's own attackability/targetability and said \"Normal participation rules restored\" -- but left the entire raid glued in place by '+stay' until some other transition happened to fire, which explains a scattered raid that regroup could not move: it wasn't lost, it was deliberately held, just past the point that hold was supposed to end. FIX: SetSpectate's turn-off branch now also releases the hold directly -- `if (state.traversalMainTankDownStayApplied) SetRaidStayForMainTankDown(leader, state, false);` -- unconditional on that one flag, the exact same no-extra-condition release ResetTraversalState's own holdInPlace=false branch already uses, so this introduces no new risk beyond what that existing branch already accepts. No new config -- this is a correctness fix to existing default-on behavior, not a new toggle. `.raidleader version` -> v0.4.44. Build-unconfirmed as of this write-up, balance-checked (brace/paren/quote counts clean across this file), config-key drift-checked (102 keys, unchanged -- no new config), header pointer-type audit re-run (no new pointer types). Watch [RaidLeaderTraverse] state=raid-hold apply=false firing right after the next '.raidleader spectate off', and confirm '.raidleader regroup'/the automatic Cohesion regroup can move stragglers again immediately afterward instead of reporting skippedStay>0 indefinitely.");
        handler->SendSysMessage("v0.4.43 (2026-09-01, this session, live-diagnosed on the user's own report while genuinely stuck: \"same sesh not rebuilt yet but stuck on 2nd boss again\"): pulled a fresh Server.log and found the raid fully ready (39/39 alive, healthy, in position, zero in combat) but permanently blocked with reason=ready-timeout detail=\"hostile mobs are still near the boss\" on Magmadar. First proposed this as a design trade-off (force-through vs actively clear trash vs leave manual) and asked the user via a question -- their answer, \"the boss is the only mob in the room\", was the decisive clue: this isn't a real trash problem at all, it's a detection bug. ROOT CAUSE: CountNearbyHostiles (added v0.4.33) never excluded its own ANCHOR from the \"nearby hostile\" search it runs around that anchor. NearestHostileUnitToAnchorCheck only checks distance/exclude-list/IsValidAttackTarget -- and a boss is trivially a valid attack target for the Main Tank, so Cell::VisitObjects(anchor, ...) finds the anchor itself sitting at distance 0 from itself on the very first search iteration and counts it as its own nearby hostile. For v0.4.38's new boss-surrounding-mobs gate, which blocks on CountNearbyHostiles(...) > 0, this meant the gate could NEVER pass for ANY boss, in ANY room, even a genuinely empty one -- a hard, permanent, silent deadlock, not a timing/luck issue, confirmed exactly as the user described it. The two older call sites (v0.4.27's auto-pull crowding check, v0.4.33's own large-pack gate) had the identical off-by-one inflation the whole time, just masked there by thresholds requiring 3 or more, where counting the target once alongside genuine neighbors rarely tipped the gate on its own -- worth knowing those two counts have been running very slightly high all session, though never provably wrong the way this one was. FIX: CountNearbyHostiles now seeds its exclude set with the anchor's own guid before searching, at the one shared root, fixing all three call sites in a single change. Also means every earlier `nearbyCount=N` value logged this session for a trash pull (v0.4.38-v0.4.42's own write-ups included) was one higher than the number of OTHER creatures actually present -- doesn't change the correctness of any fix already shipped this session, since none of them depended on the exact count being off-by-one-free, only worth noting for anyone reading the historical logs later. Build-unconfirmed as of this write-up, and this build hasn't been rebuilt since v0.4.42 either -- both are still waiting on the same next rebuild. Balance-checked (brace/paren/quote counts clean across .h/.cpp/this file), config-key drift-checked (102 keys, unchanged -- no new config, a pure bug fix), header pointer-type audit re-run (no new pointer types). Watch on the next live run: a boss pull in a genuinely clear room should now proceed normally through the ready phase instead of parking in reason=ready-timeout; a room that DOES have real nearby trash should still correctly hold (now reporting the real count, one lower than before).");
        handler->SendSysMessage("v0.4.42 (2026-09-01, this session, live-diagnosed on the user's own request: \"1st pull i stopped if you wann have a look, pulls mob, runs back with it\" -- the user deliberately stopped the session mid-pull on the FIRST rebuild of this whole session's work so this could be looked at directly): THE REAL MECHANISM BEHIND THE WHOLE SESSION'S REPEATED \"tank runs back\" REPORTS, finally found. Earlier this session all three previously-suspected mechanisms (post-pull retreat, drag-back, Cohesion force-recall) were checked against multiple logs and found firing ZERO times each -- correctly ruled out, because none of them were the cause; TickAggroRedirect (v0.4.29/32/34) was never on that list at all, because it doesn't issue a MovePoint or log any of those three tags -- it moves the tank indirectly, by switching its attack target and letting Playerbots' own native melee-approach AI walk it there. Root cause, confirmed directly from this pull's own [RaidLeaderTrail] position data: the pull had nearbyCount=2 (two Molten Giants); the first was pulled and engaged normally (retreat=0.0, trailRetreat=false, matching every earlier session's evidence). The SECOND giant then started hitting raid members -- [RaidLeaderAggro] state=redirect fired three times, all emergency=false: one tier=0 (defending the tank himself -- legitimate) then two tier=2 (raid members Kormegs then Faya, both well above emergency health). AggroRedirectMaxDistance (40yd) only ever checked HOW FAR a redirect candidate was from the tank, never which DIRECTION -- so the tank was sent walking backward to reach it. The trail data proves it: tank advanced to (1106.4,-522.9), then three consecutive points walked it BACKWARD through (1103.6,-519.2) -> (1101.0,-515.7) -> (1097.5,-511.0) -- the last an EXACT match for a position it had already passed several ticks earlier -- before resuming forward again past its previous high point. FIX: new AggroRedirectBehindGateEnabled (default on). Computes a forward-direction vector from the last two recorded traversalTrail points (same trail data GetTrailPointAtLag already reads -- no new tracking); for any candidate that is NOT tier 0 (not the tank himself under attack) and NOT at/below AggroRedirectEmergencyHealthPct, if it sits more than AggroRedirectBehindToleranceDistance yards (default 8) behind that direction of travel, it's skipped instead of redirected onto. This does not leave anyone undefended: a raid member above emergency health being hit still fights back via their own Playerbots AI regardless of whether the tank helps, and if their health actually drops to the emergency threshold the existing override (unchanged by this) redirects the tank anyway, direction or no. With fewer than two trail points recorded yet (very start of a route), the gate is a no-op and the old undirected behavior applies -- can never newly block a redirect the old code would have allowed in a case where direction genuinely isn't known yet. New config: AggroRedirectBehindGateEnabled (default on), AggroRedirectBehindToleranceDistance (default 8yd). Build-unconfirmed as of this write-up -- this is the FIRST version this whole session that was diagnosed against a log from a build that actually includes v0.4.38-v0.4.41 (Server.log rotated fresh at rebuild, confirmed by its much smaller size and the absence of any earlier-session markers), so once rebuilt with this fix, all five of v0.4.38 through v0.4.42 get their first real live test together. Balance-checked (brace/paren/quote counts clean across .h/.cpp/this file), config-key drift-checked (102 keys, zero missing either direction), header pointer-type audit re-run (no new pointer types). Watch [RaidLeaderAggro] state=redirect on the next pull with multiple pack members -- confirm the tank no longer reverses through recently-passed [RaidLeaderTrail] points for a non-emergency tier=2 redirect, and confirm a genuine emergency (tier=0, or any tier at/below 25% health) still redirects immediately regardless of direction, exactly as before.");
        handler->SendSysMessage("v0.4.41 (2026-09-01, this session, direct request: \"itll do it on the first mob, can you fix regroup it not doing anything for the wondering bots, they always spread out, maybe regroup can generate a position behind tank and all wonder bots run to it\" -- following v0.4.37's own report of a scattered raid): pulled a fresh Server.log before writing anything, per standing discipline. Found the automatic Cohesion-hold regroup call site was completely SILENT -- zero log output either way -- so whether it was even running was invisible; but the Cohesion hold log itself told the real story: `near=33 required=34` held IDENTICAL across 29+ consecutive hold/force-through cycles this session, after one earlier recovery from `near=3` to `near=35`. That signature (one bot short, forever, not a raid-wide pile-up) pointed at a single structurally-stuck straggler rather than \"most of the raid busy fighting.\" Root cause, confirmed by reading both loops side by side: the Cohesion hold's own near/required scan (just above RegroupStragglers' call site) counts every alive, in-world, same-instance MANAGED bot toward `aliveManaged`/`nearTank` with NO combat exclusion at all -- but RegroupStragglers, the thing meant to close that gap, skipped ANY member with `IsInCombat()` true, full stop. A bot carrying a stale combat flag (a known leftover-aggro pattern -- IsInCombat() stuck true with nothing actually left to fight) is exactly the case this mismatch predicts: it counts against `required`, sits outside `CohesionRadius`, and is permanently unreachable by the one mechanism meant to bring it back -- a stall that cannot self-resolve, matching the log precisely. FIX: RegroupStragglers now only skips a member for combat when it has a REAL live target -- `member->IsInCombat() && member->GetVictim()` -- so anyone actively fighting alongside the raid is still left alone exactly as before (nothing yanked off a real fight), but a stale-flagged straggler with no victim is now reachable, generating a MovePoint straight at the Main Tank's current position exactly per the request (\"generate a position behind tank and all wonder bots run to it\" -- the position IS the tank's live spot, already this function's whole design since v0.4.37; the missing piece was this one exclusion, not the destination logic). GetVictim() reused, not guessed -- same Unit:: API this file already uses at EvaluateFlowReadiness's mainTankVictim check. Also fixed the silence: the automatic call site now logs every tick it fires -- `[RaidLeaderRegroup] state=auto tank=... moved=... skippedCombat=... skippedStay=... near=... required=...` -- so a future Server.log shows the real skip breakdown directly instead of needing to be inferred from near/required alone. RegroupStragglers also gained optional outSkippedCombat/outSkippedStay diagnostic out-params (both default nullptr, the manual '.raidleader regroup' command's existing 3-arg call untouched). No new config -- this is a correctness fix to existing default-on behavior, not a new toggle, same discipline as v0.4.38's hard-lock fix and v0.4.40's stuck-timeout fix. Still unresolved, explicitly not guessed at here: the separate \"tank runs back after every pull\" report -- all three known backward-movement mechanisms (post-pull retreat, drag-back, force-recall) were checked against the same log and found firing zero times each; still needs a precise repro (timestamp or mob name) before it can be root-caused, not touched by this change. Balance-checked (brace/paren/quote counts across .h/.cpp/this file, all clean), config-key drift-checked (100 keys, zero missing either direction, unchanged from v0.4.40 since no new config was added), header pointer-type audit re-run (no new pointer types). Build-unconfirmed as of this write-up -- all of v0.4.38/39/40/41 are still waiting on the SAME rebuild, this session's live testing has been on the pre-v0.4.38 binary throughout. Watch the new [RaidLeaderRegroup] state=auto line directly next time a Cohesion hold runs long: skippedCombat>0 while near stays stuck confirms this was the mechanism; skippedCombat=0 with near still stuck would mean there's a second, different cause still to find (a pathing/MotionMaster failure is the next thing to check in that case).");
        handler->SendSysMessage("v0.4.40 (2026-09-01, this session, live-diagnosed directly from a Server.log and two screenshots shared mid-run in Molten Core, still on the pre-v0.4.38 build: \"is there a feed of information coming into it, it needs to interline to our travel path and hold relativity - you see it has lava annihilator selected but other mobs close by prob at a closer distance, im thinking raidleader mobdetection is constantly scanning for mobs and selecting relative to travel path but with a allowed clear distance, so it should in theory clear atleast the fire lord guy before annihilator, have a think and give it your best shot\"): THREE changes, all root-caused from the actual live log rather than guessed. (1) ROUTE-ORDER-AWARE PACK TARGETING, answering the question directly: confirmed from source that v0.4.38's pack scoring ranks purely by Euclidean distance to ONE fixed point 60yd ahead on the route (ComputeRouteLookaheadAnchor) -- a pack sitting close to that single point can out-score a genuinely earlier, un-cleared pack along the actual path, exactly the \"fire lord\" case described. New ProjectPointOntoRoute walks the route's own polyline (same nextIndex-walk idiom as the existing lookahead function) and projects a candidate onto it, returning both how far ALONG the path it sits (path progress) and how far OFF the path line it sits (lateral distance). FindTraversalTargetPackAware now prefers whichever pack projects EARLIEST along the path, among packs within Traversal.RouteClearDistance (default 30yd -- the user's own \"allowed clear distance\") of the path line at all; a pack further off to the side than that isn't preferred just for being close to the lookahead point, and falls back to the existing v0.4.38 anchor-distance scoring exactly as before -- this can never newly stall a tank the old scoring wouldn't have. New Traversal.RouteOrderAwareEnabled (default on), Traversal.RouteClearDistance (default 30yd). (2) STUCK-TIMEOUT CLOCK DESYNC, found while tracing why the shared log showed a SINGLE accepted pull (Lava Annihilator, accepted=true) followed by 45+ seconds of the same target being re-logged as selected every retry cycle with the PullStuckTimeoutMs (12s) safety net never once firing: traversalTargetLockedAtMs is stamped from traversalElapsedMs at the moment of selection, BEFORE accept/reject is known -- but traversalElapsedMs itself resets to 0 on every accepted pull, in the SAME tick, right above that stamp. Left unsynced, the stuck-timeout's own pendingMs calculation clamps to 0 for as long as it takes the freshly-reset clock to climb back past whatever traversalTargetLockedAtMs had already accumulated earlier in the run -- potentially tens of seconds, silently defeating the 12s timeout for that whole stretch. Fixed by resetting traversalTargetLockedAtMs alongside traversalElapsedMs in the same accept branch, so both track the same clock from the moment of acceptance. This is a genuine, separate, pre-existing bug -- not something v0.4.38 introduced, just something this exact live log happened to surface. (3) FRONT-GUARD ESCAPE VALVE: separately noticed while investigating an earlier screenshot (\"Bolril is ahead of the Main Tank ... holding the pull\") that the front-guard hold (v0.4.35) never checked the v0.4.36 stall-force-through flag the way the Cohesion hold and Safe cautious-approach nudge both do -- so a raid member front-guard flags as \"ahead\" but follower-glide's own unrelated straggler criterion never happens to move could hold a pull indefinitely with nothing to break it. Wired in the same escape valve, same pattern: after 15s the flag forces the pull through instead of holding again. New [RaidLeaderPull] state=front-guard-force-through diagnostic. All three changes balance-checked (brace/paren/quote counts clean across .h/.cpp/this file), config-key drift-checked (100 keys, zero missing either direction), header pointer-type audit re-run (no new pointer types). Build-unconfirmed as of this write-up. Watch [RaidLeaderPull]/[RaidLeaderTraverse] target selection for path-order preference next time multiple packs are in range at different points along the route; confirm a genuinely stuck accepted pull now drops via state=stuck-recovery within ~12s instead of sitting reselected for a minute-plus; watch for state=front-guard-force-through if a front-guard hold ever runs long.");
        handler->SendSysMessage("v0.4.39 (2026-09-01, this session, worked UNATTENDED at your own explicit invitation -- \"Sweet nice one will test when im back. Feel free to work on anything else\", said right after v0.4.38 shipped): GUILD PROGRESSION COMPLETION HOOK. Not a new request -- picked from this project's own long-standing pending list (\"RecordBossKill's other half\") and grounded directly in WOWRAIDLEADERDESIGN.md section 19 (\"Raid completion\"), which had already documented this exact hook as the intended, never-built handoff: Raid Leader knows when a raid flow actually finishes; Guild Progression's own RecordBossKill (built and exposed an earlier session) was waiting on a caller that never existed. TickFlowRecovery's existing raid-complete branch -- reached only once per raid sequence, exactly when state.flow.defeated is confirmed true on the FINAL encounter -- now also calls Guild Progression's RecordBossKill for the leader's managed guild, passing the real bossEntry from the just-completed encounter and the real mapId/bracket. raidSessionId is honestly passed as 0 -- grepped first, Raid Leader tracks no session identifier of its own anywhere in its code, matching this project's \"report not-yet-tracked honestly\" discipline used elsewhere. The real design question: Raid Leader and Guild Progression are two independently-installable modules -- section 2 requires Raid Leader to keep working standalone WITHOUT Guild Progression, and section 22 says Raid Leader must never change Guild Progression's persistent state directly. Calling GP's own exposed public API is a clean notification, not a violation of that boundary -- but a plain #include would still break Raid Leader's own build outright when Guild Progression isn't installed. Resolved with __has_include (standard C++17 -- confirmed safe for this toolchain since this file's own LoadConfig() already uses std::clamp, a C++17 STL function): the include and the notification call are both wrapped in it, so the whole block compiles to nothing at all when Guild Progression isn't present. Zero new CMake coupling in either module -- a relative quoted include resolves against this file's own directory. Chosen deliberately over this module's own existing CMake-level EXISTS-check pattern (used for mod-playerbots detection) because the top-level AzerothCore module CMake glue is not staged in this environment and so any CMake change there would be unverifiable; __has_include needed zero CMake changes at all. New config: RaidLeader.GuildProgressionCompletionHookEnabled (default on). New [RaidLeaderFlow] state=guild-progression-notified/guild-progression-skip diagnostics. `.raidleader version` -> v0.4.39. Build-unconfirmed as of this write-up, and honestly flagged as the one piece of this session's work that genuinely could not be verified against real source the way everything else was -- whether __has_include actually resolves against the REAL, live top-level module layout can only be confirmed by an actual compile. Balance-checked, config-key drift-checked (98 keys, zero missing either direction), header pointer-type audit re-run (no new header pointer types). Watch [RaidLeaderFlow] state=guild-progression-notified paired with [GuildProgression] boss-kill-recorded on the next full raid clear -- and above all, whether the build itself even succeeds with Guild Progression installed.");
        handler->SendSysMessage("v0.4.38 (2026-08-31, this session, direct request right after v0.4.37 shipped: \"We need to remove the hard locks when selecting targets in raid leader. It needs to caculate targets on the fly and generate a responsive response to the numbers. Im thinking distance, line of sight, moving targets and detecting multiple packs, example if we have 2 mobs at 20 yards only direct attack, if its 2 mobs at 20 yards and another 2 at 35 (just as example) it will pull the 2 mobs from 20 yard back. The problem i noticed was a tank selects a target and hard locks onto it\" -- same turn, follow-up: \"Also boss logic can be added in, if boss found make sure no surrounding mobs before boss pull, if boss moving always safe pull etc, and anything else you can think of\"): DYNAMIC PACK-AWARE TARGETING + BOSS SAFETY. (1) HARD-LOCK ROOT CAUSE, FIXED: state.traversalTargetGuid was set UNCONDITIONALLY right after IssueMainTankPull returned, regardless of accepted. The existing if (lockedTarget) short-circuit (v0.3.9) fires on ANY locked guid, so a REJECTED pull was locking the target for up to the full PullStuckTimeoutMs (12s default) before anything could retry -- the literal mechanism behind \"a tank selects a target and hard locks onto it,\" not a guess. Fixed by moving the assignment inside the accepted branch only; the already-accepted, in-progress-pull path is untouched (see v0.3.12's own entry for why re-issuing an accepted pull on every retry made distance bounce and never settle). (2) DYNAMIC PACK-AWARE TARGETING: FindTraversalTarget always returned a single nearest-converging hostile with no concept of \"packs\" at all. New HostileUnitsInRangeCheck + Acore::UnitListSearcher (verified against this project's own staged AzerothCore core source, not guessed) gathers every eligible hostile in range; new FindTraversalTargetPackAware clusters them into packs by mutual proximity (Traversal.PackClusterRadius, default 12yd), scores each pack by its closest member's distance to the same route-aware anchor the existing route-lookahead bias already computes, and pulls from the nearest-scoring pack -- the direct implementation of the 20yd-vs-35yd example: the closer pack wins outright, the farther pack is left alone. Traversal.PackAwareEnabled (default on) toggles it; off restores the exact pre-v0.4.38 single-nearest scan, and the new path itself falls back to the legacy scan on an empty result, so this can never newly stall a tank the old code wouldn't have. LOS and \"moving targets\" were confirmed already handled downstream of selection (the existing v0.4.27 auto-pull policy gates approach on LOS/distance; Playerbots' own combat AI reacts to a moving engaged target) -- nothing duplicated there. (3) BOSS SAFETY GATES, answering the follow-up: two new EvaluateFlowReadiness checks, both the LAST check before a boss pull commits -- later than and independent of the existing v0.4.21 BOSS-AREA SANITATION gate, which only blocks entering BeginEncounter in the first place. BossSurroundingMobsGateEnabled (default on) blocks the pull while any hostile is within BossSurroundingMobsRadius (20yd) of the boss, reusing the existing v0.4.33 CountNearbyHostiles scan. BossMovingSafePullEnabled (default on) requires real line of sight and distance under the existing Traversal.AutoPull.SafeDistance whenever the boss isMoving() at commit time -- a stationary boss is unaffected. New config, six keys: Traversal.PackAwareEnabled (default on), Traversal.PackClusterRadius (default 12), BossSurroundingMobsGateEnabled (default on), BossSurroundingMobsRadius (default 20), BossSurroundingMobsMaxCount (default 5), BossMovingSafePullEnabled (default on) -- PackClusterRadius and the boss-radius/count values are this session's own reasoned defaults, not user-specified, worth tuning from live results. `.raidleader version` -> v0.4.38. Build-unconfirmed as of this write-up, balance-checked (brace/paren/quote counts across .h/.cpp/this file, all clean), config-key drift-checked (zero keys missing either direction), header pointer-type audit re-run (Creature/Player/RaidLeaderState/Unit remain the complete forward-declared set). Watch target selection for pack-vs-pack choices matching the stated 20yd/35yd example; confirm a rejected pull re-selects within ~2s instead of staying locked; watch for readiness.blocker text mentioning hostile mobs near the boss or a moving boss on any held boss pull.");
        handler->SendSysMessage("v0.4.37 (2026-08-31, this session, same live-test day as v0.4.36, live-tested immediately after it shipped: \"smoother progress, stopped again however\" plus a screenshot of the raid genuinely scattered around a Core Hound Pit-style room, followed by \"bots all spread too, we need a regroup option i suppose\"): pulled a fresh Server.log before writing anything, per standing discipline. Confirmed v0.4.36 itself is working exactly as designed -- `[RaidLeaderCohesion] state=force-through` fired repeatedly (six times in one stretch) and kept the raid moving instead of deadlocking the way it did before v0.4.36 -- but it was firing on essentially every stall cycle because Cohesion itself was never actually resolving on its own: `near=30-31` of `39` managed bots stayed within `CohesionRadius` for many consecutive ~15s cycles, never reaching the required 34. Root cause: the ONLY steady-state mechanism pulling stragglers back, `TickTraversalFollowerGlide`, sends every non-combat follower toward a single point along the Main Tank's RECORDED TRAIL -- but that trail only grows while the tank is actually advancing, so it can go stale mid-stall, and any bot still finishing combat elsewhere (a real factor here: `largePack=true`/`nearbyCount=3` Core Hound pulls firing back to back, `[RaidLeaderTraverse] state=trash-pull target=Core Hound ... accepted=true` twice in quick succession) is skipped by glide entirely until clear, with nothing then pulling it back in. Result: v0.4.36's force-through correctly kept the flow from freezing, but it kept committing pulls/advances while several raid members were still catching up, which is exactly what \"bots all spread too\" describes. Fix, directly answering the regroup request: new `RegroupStragglers` -- a more assertive alternative to passive glide, issuing a direct `MotionMaster::MovePoint` straight at the Main Tank's CURRENT live position (not a trail point) for every out-of-combat, non-tank managed member beyond `CohesionRadius`, respecting a manual \"stay\" the exact same way follower-glide's own HOTFIX 3 does. Wired in two places: (1) automatically, once per Cohesion hold tick (`AutonomousFlow.Traversal.CohesionActiveRegroupEnabled`, default on) -- runs well before force-recall (which instead walks the TANK to the raid's centroid after a longer wait) and the two are deliberately not mutually exclusive, closing the gap from both ends; (2) a brand new `.raidleader regroup` command for an immediate manual call-in at any time, exactly what was asked for -- reports how many stragglers it actually moved (0 is a valid, successful result). New `[RaidLeaderRegroup] state=manual` diagnostic, new `traversalRegroupMovedTotal` observability counter on `.raidleader status` (shared by both the automatic and manual paths, same read-only-telemetry philosophy as the other hold counters). Build-unconfirmed as of this write-up -- balance-checked (a real unbalanced-paren typo in one of this version's own header comments was caught and fixed by the balance check itself before pushing, not by a compiler), header pointer-type audit re-run (still just `Creature`, `Player`, `RaidLeaderState`, `Unit` -- `Group*`/`PlayerbotAI*` are only ever local variables in the `.cpp`, never header parameter types, so nothing new to forward-declare). Watch `[RaidLeaderRegroup]` and `.raidleader status`'s new counter, and try `.raidleader regroup` directly next time the raid looks spread out.");
        handler->SendSysMessage("v0.4.36 (2026-08-31, this session, live-test report with two screenshots after v0.4.35 shipped: \"flame imp room main tank died, maybe the safety logic for a wandering mob is wait for pull, we got unlucky we lava surgers dashin around everywhere - recovered 1st boss down - aw we stopped not sure why can u pull logs\", then three follow-up messages: \"dont limit the flow with wait for pull though put a hard cap of 15 seconds or so in certain areas only\" / \"wonder if we can detect moving mob cords, than its all auto no manual correction needed\" / \"yea need tolerance though core hound move a little, but lava surgers for example charge around so if cord change by big amount wait for pull 10 seconds ? what you think\"): pulled Server.log and root-caused the stall from real evidence before writing any code. Found `[RaidLeaderPull] policy=safe state=approach target=Core Hound distance=63.4/63.3/63.0/64.1...` barely moving across many minutes, interleaved with repeating `[RaidLeaderCohesion] state=hold/force-recall/resume` cycles -- the v0.4.18/v0.4.25 Cohesion Leash (holds/recalls the Main Tank whenever the raid isn't tight enough) and the v0.4.19 Safe-policy cautious-approach (nudges the tank SafeAdvanceStepDistance, 8yd default, toward a distant/no-LOS target, then retries) were fighting each other -- every forward nudge widened the tank-to-stragglers gap just enough to re-trip Cohesion's hold, which then never let the approach close the remaining distance. The pre-existing v0.4.22 progress-stall watchdog only ever nudged state.routeNodeIndex for narration; it never touched Cohesion or Safe-approach state, so it could not and did not break this deadlock. Two fixes. (1) STALL FORCE-THROUGH: the v0.4.22 watchdog's hardcoded 15000ms threshold is now RaidLeader.AutonomousFlow.Traversal.ProgressStalledThresholdMs (StallForceThroughEnabled to toggle the whole mechanism); when it trips, a new one-shot state flag (traversalStallForceThrough) is armed UNCONDITIONALLY (not just on skippable route nodes, since this only ever affects Cohesion+SafeApproach, never boss/risk semantics). The Cohesion block's hold branch and the Safe cautious-approach branch each check and consume the flag -- whichever one is actually the live blocker on a given tick breaks out and falls through toward the real pull-commit path instead of holding/nudging-and-retrying. Consumed after one use, so breaking the deadlock again requires a fresh full stall period -- a last-resort escape valve, not a standing override, and it does not touch the LargePack/FrontGuard/Ready/Recovery gates at all, per direction to scope this narrowly. (2) TARGET VOLATILITY GUARD, answering \"what you think\": built a SLIDING-WINDOW check (compares the pull target's position at this check to its position at the PREVIOUS check, not a fixed origin) rather than a fixed-origin distance check -- a fixed origin would eventually flag a slow-patrolling Core Hound as \"volatile\" just from wandering far enough over time, exactly the false positive you were distinguishing against (\"core hound move a little\" should not hold); the sliding window only reacts to a genuinely large jump between two consecutive checks, which is what a charging/erratic Lava Surger actually looks like. New pre-commit gate (AutoPull.VolatilityGuardEnabled, default on) alongside the existing LargePack/FrontGuard gates: movement beyond AutoPull.VolatilityToleranceDistance (default 15yd -- my own reasoned default, sized to clear ordinary patrol/strafe drift between checks; not something you specified, worth tuning from `.raidleader status` data) holds up to AutoPull.VolatilityMaxHoldMs (10000ms, directly your stated \"10 seconds\"), then force-commits regardless so it can never become an indefinite wait. Applies to any autoPullPolicy, not just Safe, since an erratic target is a hazard either way; never applies to catalog boss pulls. This addresses the broader \"auto-detect moving mobs\" idea specifically for the erratic/large-movement case -- ordinary trash targeting was already fully live-position-based (FindTraversalTarget re-scans in real time, not fixed coordinates); the actual \"manual correction\" pain point is the authored ROUTE breadcrumb trail, a separate, not-yet-requested concern. New `[RaidLeaderPull] state=volatility-hold/volatility-force-through` and `[RaidLeaderCohesion]/[RaidLeaderPull] state=force-through` diagnostics, new `traversalTargetVolatilityHoldCount` observability counter on `.raidleader status`. Build-unconfirmed as of this write-up (no compiler available where this was written) -- balance-checked, header pointer-type audit re-run (no new pointer types introduced). Watch [RaidLeaderCohesion] state=force-through, [RaidLeaderPull] state=force-through/volatility-hold/volatility-force-through, and confirm the Flame Imp / Core Hound area no longer sits stalled on the next live run.");
        handler->SendSysMessage("v0.4.35 (2026-08-31, this session, user idea while live-testing v0.4.34's build fix in MC: \"detection safe logic - main tank to be in front of raid with the mob so group should be behind main tank - loop the logic to the last cord rather than a further one away so the positioning wont get mixed up\"): two changes, both concrete and source-verified, not speculative. (1) FRONT GUARD: new pre-pull safety gate -- immediately before committing an autonomous trash pull, FindRaidMemberAheadOfMainTank checks whether any managed raid member is genuinely closer to the pull target than the Main Tank (by more than AutoPull.FrontGuardTolerance, default 5yd); if so, the pull is held (same arm-a-retry pattern as the large-pack gate) and a one-shot Tell fires, rather than letting the raid take the mob's opening hit/cleave ahead of the tank. Deliberately does NOT force-move anyone -- this module's traversal logic only runs out of combat, and moving raid members at the exact moment of a pull decision risks fighting Playerbots' own positioning the same way the v0.4.32 retreat-vs-chase bug did for the tank. Instead it just holds and lets the ALREADY-RUNNING TickTraversalFollowerGlide system naturally bring stragglers back behind the tank, then re-checks. (2) TRAIL DISCONTINUITY FIX: re-read GetTrailPointAtLag (the function follower-glide uses to find its target point behind the tank) while designing #1, and confirmed directly from source that a Main Tank HANDOFF (old tank dies, a different bot takes over) does NOT clear traversalTrail -- so the trail can contain one single oversized jump, from the new tank's freshly recorded spot straight back to the OLD, dead tank's last recorded spot. The old loop had no guard against this: a jump like that could by itself satisfy the lag distance in one step and hand follower-glide a stale point from a dead bot's path -- literally \"positioning getting mixed up.\" Fixed: the backward walk now stops at the last continuous point (one whose step from the previous point is no larger than 3x TrailSpacing or 15yd, whichever is bigger) instead of looping further into what's likely a different tank's trail segment -- \"loop to the last cord rather than a further one away,\" implemented literally. New config: `AutoPull.FrontGuardEnabled` (default on), `AutoPull.FrontGuardTolerance` (default 5yd). New `[RaidLeaderPull] state=front-guard-hold` diagnostic, new `traversalFrontGuardHoldCount` observability counter on `.raidleader status`. Build-unconfirmed as of this write-up (this session still has no compiler) -- balance-checked, and every pointer type in the header re-audited against its forward declarations after last version's real miss on `Unit`. Watch `[RaidLeaderPull] state=front-guard-hold` and confirm follower-glide targets stay sane through a Main Tank death/handoff on the next live run.");
        handler->SendSysMessage("v0.4.34 BUILD FIX (2026-08-31, same batch, caught on your first real compile of this version range): the actual build failed with `fatal error: unknown type name 'Unit'` in RaidLeaderEngine.h -- CountNearbyHostiles (added v0.4.33) takes a Unit* parameter but RaidLeaderEngine.h only ever forward-declared Creature and Player, never Unit. This predates v0.4.34 (shipped with v0.4.33, just never caught because nothing had been compiled yet this session). Fixed with a one-line `class Unit;` forward declaration; re-checked the whole header confirmed no other pointer type is missing one. Try the build again.");
        handler->SendSysMessage("v0.4.34 (2026-08-31, this session, user direction after v0.4.33 shipped: \"yea lets do it bro, any other ideas put them in also\" -- approving the two follow-up ideas proposed alongside the pack-size-awareness work, multi-target peel/priority redirect and a learned/adaptive threshold, and inviting further ones): PRIORITY-BASED AGGRO REDIRECT + EMERGENCY PEEL + OBSERVABILITY. Implemented the first idea in full; the second (a learned/adaptive large-pack threshold) was deliberately NOT built as silent self-tuning -- see the new counters below -- and is left as a flagged idea for a future session to revisit with real data once these counters have accumulated some live runs. (1) PRIORITY REDIRECT: TickAggroRedirect previously picked whichever off-target it found FIRST (Main Tank checked first, then raid members in group order) -- fine for a single incidental aggro case, but with multiple things happening at once it could pick an arbitrary low-priority case over a healer or a near-dead member elsewhere in the raid. Replaced with a whole-raid scan that scores every candidate: tier 0 = hitting the Main Tank himself, tier 1 = hitting a healer (PlayerbotAI::IsHeal, confirmed real/public/static in PlayerbotAI.h -- grepped directly before use, multiple genuine call sites already in this codebase), tier 2 = hitting anyone else, tied-broken by that victim's lowest health%. The single best-scored candidate across the whole raid is redirected, not whichever member happened to be walked first. (2) EMERGENCY PEEL: the existing AggroRedirectIntervalMs throttle (3s default) still applies normally, but if ANY candidate's victim is at or below the new AggroRedirectEmergencyHealthPct (default 25%), that tick bypasses the throttle entirely so a healer or low-health member about to die isn't left waiting out the rest of a normal cadence -- the scan itself now always runs (even while throttled) specifically so this can be detected. (3) OBSERVABILITY, NOT AUTO-TUNING: three new session-lifetime counters -- traversalAggroRedirectCount, traversalLargePackHoldCount, traversalLargestPackSeen -- are now tracked and surfaced via '.raidleader status', deliberately read-only telemetry rather than feeding back into any threshold automatically. With no compiler available this session to validate self-adjusting logic, silent auto-tuning would be effectively undebuggable from logs alone -- these numbers are meant to inform a deliberate, reviewable threshold change later (by hand, or by a future session), not replace one. `.raidleader version` -> v0.4.34. Build-unconfirmed (no compiler available where this was written), brace/paren-balance checked only -- watch [RaidLeaderAggro] tier=... victimHealthPct=... emergency=... in the log on the next live run, and check '.raidleader status' for the new counters.");
        handler->SendSysMessage("v0.4.33 (2026-08-31, this session, user direction after the Flame Imp manual-route detour: \"i just marked where to take care... if we forget the imps and build our auto safety tests around the imps, itll be good footing we wont have many further issues, so from this carrying on working on raid leader in ways you see best for the automation mission goal\" -- confirming the MCCARE recording was reference-only, not route-replacement data, and asking for general automation improvement instead): PACK-SIZE-AWARE AUTO-PULL SAFETY. The existing autoPullCrowded signal only ever answered yes/no -- \"is at least one other hostile near the pull target\" -- treating a two-mob pull and a genuinely linked six-mob pack (the Flame Imp room's whole design, per v0.4.29's own comment on why no client-side heuristic can prevent its chain-aggro) identically. New CountNearbyHostiles gets a real headcount using the same proven search idiom already used throughout this file (no new, unverifiable visitor class -- no compiler available this session to check one). A pull flagged as a large pack (nearbyCount >= AutoPull.LargePackSize, default 3) now additionally requires the raid to be closer to full health/mana (AutoPull.LargePackMinHealthPct/ManaPct, default 90/60 -- stricter than the general between-pack RecoveryMinHealthPct/ManaPct floor of 80/50) before Raid Leader commits to the pull; ComputeTraversalRecovery was parameterized to serve both this new gate and the existing general one without duplicating logic. Only holds the ONE pull decision (same arm-a-retry pattern as the existing Safe cautious-approach branch) -- it does not pause the whole flow, and it never applies to catalog boss pulls (sits after the boss-acquired branch already returned). New `[RaidLeaderPull] state=large-pack-hold` diagnostic and a one-shot Tell() to the leader when a hold starts. This is deliberately general -- it protects against ANY dense pack anywhere in the game, not a Flame-Imp-specific rule, per this session's own direction to build durable automation rather than more room-specific hardcoding. `.raidleader version` -> v0.4.33. Build-unconfirmed (no compiler available where this was written), brace/paren-balance checked only -- watch [RaidLeaderPull] ... nearbyCount=... largePack=... and state=large-pack-hold in the log on the next live run through a dense pack.");
        handler->SendSysMessage("v0.4.32 (2026-08-31, this session, live-test findings: \"allow main tank to select new target relative to distance, its locking out on one target all time\" / \"still not much logic in tank either, always wants to pull back it seems\" / a log-confirmed example -- Lava Surger selected with other mobs nearby, \"went weird with pathing\" / \"famous flame imp room the one time it does not want to pull back\" / user request \"ill record the gps of flame imp... remove all previous safety check for flame imp\"): four changes. (1) TARGET RE-EVALUATION: the v0.3.9 target lock previously never reconsidered its choice until the full 12s stuck-timeout elapsed, even while the tank hadn't started moving yet. Now, while locked and still pre-combat, it periodically (TargetReevaluateIntervalMs, default 2.5s, after a TargetReevaluateGraceMs grace period) re-scans for the nearest hostile and switches the lock ONLY if a different target is at least TargetReevaluateDistanceMargin yards closer (default 8yd) -- a real distance margin and slow cadence, deliberately so this can't reintroduce the v0.3.12 bouncing bug. (2) RETREAT-VS-CHASE: traced the \"wants to pull back\" reports to AutoPullPolicy::Safe's own post-accept retreat (traversalAutoPullSafeRetreatDistance) -- it fires from IssueMainTankPull's ACCEPTED branch, i.e. after Playerbots was already told to pull/chase, so walking the tank backward at that exact moment fights that movement directly, the same bug class v0.4.29 fixed for PullBack but never applied to Safe. Safe is reached for four different reasons (Risk node, no LOS, over SafeDistance, OR genuinely crowded) and used to retreat for all four; now it only retreats when the pull was ALSO flagged crowded (autoPullCrowded, a real second hostile detected near the target), and the default distance drops 18.0f -> 0.0f to match the PullBack precedent -- pre-commit caution (the existing Safe/Risk cautious-approach nudges) is the right place to slow a dangerous pull down, not a post-accept fight over the tank's own movement. (3) AGGRO-REDIRECT DISTANCE GATE, FOR REAL THIS TIME: re-reading this file for the above found that the v0.4.31 entry below claimed a distance gate had been added to TickAggroRedirect, but the actual source never had it -- that write-up was wrong, not the fix. The real gate (mainTank->IsWithinDistInMap(creature, AggroRedirectMaxDistance), default 40yd) is added here; the \"main tank just wondered off\" regression from v0.4.29's un-gated redirect stays live until a build actually includes THIS version. (4) FLAME IMP HARDCODED SAFETY REMOVED, PER USER REQUEST: the two Risk-tagged route nodes (59, 62) that used to force the controlled-approach/Safe-policy override for that specific room are retyped back to plain Trash in RaidLeaderRouteCatalog.cpp -- the user is re-recording that leg themselves via the '.raidleader route' recorder with their own manual marks. The general auto-detection systems (crowding scan, LOS/distance policy, target re-evaluation, aggro redirect) are untouched and still apply there like any other pack. (5) SAME-BATCH FOLLOW-UP, BEFORE ANY BUILD: user report \"wandering boss lucifron its on patrol\" while this version was being written -- confirmed the MC catalog's 'Boss 1 (name TBD)' entry is Lucifron and that he patrols. Target re-evaluation above would otherwise be exactly wrong for a patrolling boss -- switching off a locked Lucifron for a closer trash mob just because he wandered further away. Added a guard: re-evaluation now skips entirely whenever the locked target is a recognized catalog boss (FindRaidLeaderProfile match), same lookup the boss-acquired branch uses. Only the pre-existing PullStuckTimeoutMs can still abandon a locked boss, never the new distance re-evaluation. `.raidleader version` -> v0.4.32. Build-unconfirmed (no compiler available where this was written), brace/paren-balance checked only -- watch [RaidLeaderTraverse] state=retarget-closer and [RaidLeaderPull] crowded=... in the log on the next live run.");
        handler->SendSysMessage("v0.4.31 (2026-08-31, WRITE-UP ERROR -- superseded by v0.4.32 above): this entry claimed a distance gate had been added to TickAggroRedirect to fix the \"main tank just wondered off\" regression. On re-reading the actual source while investigating the newest bug reports, that gate was NOT present in the file -- the fix described here was never actually applied, despite being reported as shipped. Left in the version history as a correction rather than deleted, so it's clear the real fix is v0.4.32's entry, not this one.");
        handler->SendSysMessage("v0.4.30 (2026-08-31, this session, live-test finding, same session as v0.4.29 above: \"still the bug in raid leader. if a bot dies while spectating you cannot move character until relog\"): confirmed from source there was exactly one existing hook for \"something happened to the spectate-proxy target\" -- OnPlayerLogout (v0.3.6), justified by Player::SetViewpoint's own comment that the seer must be reset immediately or it may crash. Death was never covered by that or anything else, even though the leader's own camera/control stays tied to the proxy's Player object (not destroyed on death, just now dead/ghost) exactly the same way it does right before a logout. Fix: new RaidLeaderEngine::OnPlayerDied, wired to the real, existing PLAYERHOOK_ON_PLAYER_JUST_DIED / OnPlayerJustDied(Player*) hook (confirmed against this server's own src/server/game/Scripting/ScriptDefines/PlayerScript.h before writing this, not assumed) -- same shape as OnPlayerLogout: if the player who just died is currently someone's spectate-proxy target, detach that leader's viewpoint immediately and tell them, rather than leaving it attached through the death. `.raidleader spectatebot <name>` again once the proxy revives to keep watching. This is the best-supported diagnosis from source (SetViewpoint is the only mechanism in this module that ties the leader's own camera/control to another unit's state) but has NOT been confirmed as the actual root cause of \"cannot move\" specifically -- build-unconfirmed, no compiler/live client available where this was written. Watch [RaidLeaderSpectateProxy] proxy=... state=died in the log and confirm movement stays free on the next live run where a spectated bot dies.");
        handler->SendSysMessage("v0.4.29 (2026-08-31, this session, live-test findings from the SAME MC run as v0.4.28 above: \"main tank gains aggro but still wants the mob it has selected\" / \"the group pulled aggro and main tank cannot recognise\" / \"still always a leeroy on the flame imps\" / \"lots of pulling and running back with no need to\"): grepped this whole file for Taunt/Redirect/Peel/OffTank before writing anything -- confirmed there was no add-awareness mechanism at all; once combat started, this module fully handed off to Playerbots and never looked at combat again until it went quiet. Two fixes, both scoped to autonomous trash traversal only (never during a catalog boss encounter, per the v0.4.20 boss-ownership guard): (1) TickAggroRedirect -- every real tick while in combat, scans the whole managed raid via the real Unit::getAttackers() accessor (confirmed against this server's own src/server/game/Entities/Unit/Unit.h before writing this) for a hostile creature actually hitting someone that the Main Tank isn't currently fighting, and redirects the tank onto it with the same public DoSpecificAction(\"attack my target\", ...) call this file already uses for the v0.4.14 pull-timeout fallback -- fixes the first two reports above. (2) traversalAutoPullBackRetreatDistance default changed 10.0f -> 0.0f: PullBack policy is chosen exactly when NO risk signal fired (not Risk-flagged, has LOS, not crowded, under SafeDistance) -- retreating after it was never actually isolating the tank from a detected danger, and on a route with lots of 25-45yd pulls (most of Molten Core) that reads exactly as \"pulling and running back with no need to.\" Safe policy's own retreat (genuine Risk/crowd/no-LOS/long-pull signal) is unchanged. Neither fix stops a genuinely linked-pack room (a real \"leeroy\" room like the Flame Imp room, where pulling any one imp aggros several) from chain-aggroing in the first place -- that's the room's own design, not something a client-side pull heuristic can prevent -- fix 1 is what actually helps once it happens, by keeping the Main Tank fighting back instead of still trying to reach its original single pull target. `.raidleader version` -> v0.4.29. Build-unconfirmed (no compiler available where this was written), brace/paren-balance checked only -- watch [RaidLeaderAggro] in the log on the next live run.");
        handler->SendSysMessage("v0.4.28 (2026-08-31): Hard Combat Interlock. Incidental/group aggro now aborts any pending strategic pull, yields combat to Playerbots, and forces a fresh scan after combat quiet + recovery. A second interlock runs immediately before IssueMainTankPull. Adaptive Direct/PullBack/Safe remains intact. Build-unconfirmed; requires B -> S live test.");
        handler->SendSysMessage("v0.4.26 (2026-08-31): Casualty Reintegration. Live MC testing reached 33/39 living bots while casualties remained ghosts at the graveyard. Source review already documented in v0.4.24 that grouped Playerbots have no dependable autonomous corpse-reclaim path. Raid Leader now tracks each dead managed bot asynchronously, issues release once, allows a 30s grace period, then OUT OF COMBAT ONLY force-resurrects the casualty and returns it to a safe point 30yd behind the active MT on the recorded traversal trail (falling back to the MT position). Dead bots never pause survivor traversal. Boss READY is now survivor-aware too: RequireAllManagedBotsReady means all LIVING managed bots, so six graveyard casualties cannot wedge a healthy 33-bot raid before the rescue window completes. New config: CasualtyReintegrationEnabled/TimeoutMs/TrailLagDistance. Build-unconfirmed; requires B -> S live test.");
        handler->SendSysMessage("v0.4.25 (2026-08-31, this session, user-requested: \"also can we add main tank group detection? if main tank is away from main group, force a pull back from the main tank\"): the existing v0.4.18 Cyclops Cohesion Leash already paused the Main Tank's own strategic movement whenever fewer than CohesionRequiredPct of the raid's living managed bots were within CohesionRadius of the tank -- but it only ever idled and waited, indefinitely, for followers to glide back in. If follower-glide itself was what got stuck (a blocked path, a follower still finishing combat elsewhere), the hold had no recovery at all. Fix: the hold now tracks its own real elapsed duration (RaidLeaderState::traversalCohesionHoldMs); once it reaches RaidLeader.AutonomousFlow.Traversal.CohesionForceRecallMs (default 15000ms, gated by CohesionForceRecallEnabled, default on), the Main Tank is actively walked -- MotionMaster::MovePoint, the same navmesh-aware primitive used everywhere else in this module, never a teleport -- to the centroid of the raid's OTHER living, managed, same-map/instance members, instead of continuing to idle in place. The plain MoveIdle() hold is deliberately skipped for the tick(s) a force-recall MovePoint is in flight (traversalCohesionForceRecalling), specifically so the just-issued movement isn't cancelled the very next tick -- recall clears itself once the tank stops moving (arrived, or the path failed), falling back to a normal idle-hold; hold-duration and recall-in-flight state both reset the moment cohesion actually resolves. Purely additive to the existing v0.4.18 mechanism -- the passive hold and its chat lines are unchanged, this only adds an active fallback after a configurable timeout. `.raidleader version` -> v0.4.25. Build-unconfirmed (no compiler available here), brace/paren-balance checked only. Not yet re-tested live.");
        handler->SendSysMessage("v0.4.24 (2026-08-31, this session, live-test finding): raid wiped on the imp pull, \"no recover.\" The existing Risk node (62, Flame Imp room entrance) let the Main Tank commit down the whole ~20yd corridor before controlled-approach ever throttled it -- by the time the room's own Risk node applied the brakes, the pull was already accepted. Fix: MC route node 59 (\"Imp corridor entrance\") retyped Trash -> Risk, reusing v0.4.19's controlled-approach mechanic exactly as shipped -- RaidLeaderEngine.cpp keys purely off the CURRENT route node's type being Risk, so no new engine code was needed, only a route-data change (RaidLeaderRouteCatalog.cpp), real recorded coordinates unchanged. Separately answered the same report's question, \"not sure if playerbots can death run or not\": confirmed from mod-playerbots source that a dead bot only follows a target that is ALSO dead/ghost (FollowAction::CanDeadFollow), and the real release-spirit/reclaim-corpse path only fires by mirroring the human master's OWN client packets -- neither applies to a spectating leader who isn't the one dying. The only actual self-revive path for a raid-grouped bot is RandomPlayerbotMgr::ProcessBot's own randomized revive timer, and Guild Progression's idle-roster sweep explicitly skips any bot currently grouped (so it doesn't fight this module) -- so a bot that dies while raid-grouped has NO revive path running for it until it's ungrouped again. A full raid-wipe recovery mechanism is still out of scope here (this module's own v0.4.5 already documented pack-to-pack recovery pacing as explicitly not a full wipe-recovery system) -- flagged as a real, known gap, not fixed by this entry. `.raidleader version` -> v0.4.24. Build-unconfirmed, scope-depth-checked only. Not yet re-tested live.");
        handler->SendSysMessage("v0.4.23 (2026-08-31, parallel track, documented here for the first time -- this module's own version text had not been updated for it): Main Tank Continuity + Deferred Recovery. Replaced the exact-corpse Main Tank death wait with an immediate living-tank handoff -- a dead MT no longer holds the whole raid waiting specifically for that SAME bot to revive; a living replacement is selected and the raid continues (log: main-tank-down-continuity / replace-and-continue), releasing the old MT's tank status (release-main-tank) rather than waiting on it. No-main-tank blocking is preserved only for the genuine case where no viable replacement exists at all. Independently verified live THIS session: staged RaidLeaderEngine.cpp and md5-matched it byte-for-byte against the v0.4.23 handoff zip, then grepped it directly and confirmed main-tank-down-continuity/release-main-tank/main-tank-active are genuinely present in the compiled source, not just claimed in test notes.");
        handler->SendSysMessage("v0.4.10 (2026-08-30, SAME SESSION as v0.4.9 above, live-test finding on the v0.3.9+v0.4.8 rebuild, BEFORE v0.4.9 itself had been rebuilt): after v0.4.9 was written up (still unbuilt), the user kept reporting the same underlying symptom from the earlier retest -- \"we run towards player through wall\" and \"in lava again\" -- and offered the real fix in their own words: \"i think the issue is the playerbot running back to player that just splits group up, if we fix this, we wont need to fix that\" (\"that\" being the separately-requested 'detect a scattered raid and regroup it' feature). Confirmed from source: ResetTraversalState -- the one chokepoint TransitionFlow calls on EVERY transition into Paused/Watching/Recovery (stop, pause, wipe/recovery, and raid-complete alike, not just the v0.4.9 encounter-index bug) -- unconditionally restored mod-playerbots' own native follow-the-master strategy for the Main Tank and every follower, regardless of pause reason or how far away a spectating leader physically was. Native follow isn't route- or trail-aware the way this module's own follower-glide is, so releasing dozens of bots to it at once from deep inside an instance sent each one on its own uncoordinated, individually-timed straight-line walk back toward the leader -- through walls, through hazards (lava included), arriving at wildly different times, which IS what 'splits the group up,' on any pause at all, not one specific bug. Root-caused rather than patched around, exactly as the user reasoned: ResetTraversalState now takes a holdInPlace flag; TransitionFlow computes it as true whenever the leader is spectating and the pause reason isn't the genuine 'session-disabled' case (.raidleader off / disconnect -- the one reason that still means give full control back). When true, the whole raid (Main Tank included) is held with the same real Playerbots '+stay' strategy MainTankDown (v0.4.8) already proved works for exactly this purpose, instead of native follow ever being restored -- so the raid never scatters in the first place, and a separate regroup-detection feature becomes unnecessary. Go()'s own call site is unchanged (holdInPlace defaults false there -- Go() immediately starts fresh traversal movement, so there's no window for native follow to drag anyone anywhere). Non-spectating play (leader physically present/leading from the front) is completely unchanged -- follow still restores for real, exactly as before. `.raidleader version` -> v0.4.10. Build-unconfirmed (scope-depth-checked only, no compiler here) -- needs a rebuild + retest to confirm, alongside v0.3.9 and v0.4.9 which also haven't been picked up by a rebuild yet.");
        handler->SendSysMessage("v0.4.9 (2026-08-30, SAME SESSION as v0.4.8 above, live-test finding on the v0.3.9+v0.4.8 rebuild -- the first successful build after this session's compile-error fix): \"bugged expected lucifron but we at magmadar\" -- confirmed from Server.log: `[RaidLeaderFlow] transition old=watching new=paused reason=unexpected-encounter detail=expected=Lucifron ... encounter=Magmadar encounterIndex=0 expectedIndex=0`, immediately followed by `state=follow-restored`. Root cause: Lucifron had already been killed earlier THIS SAME instance/lockout (this project's own first confirmed auto boss kill, from an earlier retest), but Go() unconditionally resets expectedEncounterIndex to 0 on every `.raidleader go`, with no memory of which encounters were already cleared -- so the flow was still waiting on a boss that was already dead, and paused in genuine surprise the moment the raid's actual next real fight (Magmadar) started. The follow-restore that every pause triggers then sent the whole raid on a straight-line walk back toward the leader's own (spectating, far away) position -- matching two more live reports from the same test, \"now we run towards player through wall\" and \"in lava again, not sure coz trash was cleared already\": with the human leader nowhere near the trash, mod-playerbots' own follow-the-master strategy isn't route-aware or trail-aware the way this module's follower-glide is, so a raid-wide follow-restore this deep into the instance can walk straight through geometry/hazards on the way back. Fixed at the actual source: a new per-instance defeatedEncounterKeys set (RaidLeaderState, survives Go()'s own full state.flow reset) is populated the moment EnterFlowRecovery records a real kill; Go() now skips expectedEncounterIndex forward past any encounter already in that set for the CURRENT instance id (a genuinely new lockout starts clean), and BeginAutonomousFlow's own unexpected-encounter check got the same defense-in-depth fallback in case a mismatch surfaces without a fresh Go() in between -- it only ever fast-forwards past a run of confirmed kills, never past anything else, so a genuinely wrong/out-of-order encounter still pauses exactly as before. Superseded in part by v0.4.10 above: the follow-restore-on-every-pause behavior this entry describes as a contributing factor is the exact mechanism v0.4.10 fixes at its root, for every pause reason, not just this one. `.raidleader version` -> v0.4.9. Build-unconfirmed (scope-depth-checked only, no compiler here) -- the user stopped this test session before a rebuild could pick it up, so still needs a rebuild + retest to confirm.");
        handler->SendSysMessage("v0.4.8 (2026-08-30, SAME SESSION as v0.4.7 above, live-test findings from the same retest that also produced the raid's first confirmed automated boss kill -- Lucifron, messy but real, via spectatebot): \"wipe again looks like MT ran off lookin at mini map\" then \"they left the main tank dead\" -- confirmed still true a full boss pull later (\"main tank still dead so ill conclude test\"). Root cause: the existing 'no live Main Tank' branch only ever fires when FindMainTankBot finds NOBODY flagged Main Tank at all; if a different bot gets flagged the instant the original dies (mod-playerbots' own tank-role handling, or a backup), traversal picks the replacement up seamlessly and keeps going, with the bot the run was actually built around left dead behind it and never revived -- a real Server.log pull separately showed that same tank stuck oscillating in place near a Rally-type route node for 8+ ticks straight, ~80 yards short of it, before eventually dying there. Fixed per the user's own stated design: the tank traversal was ACTUALLY using each tick is now tracked by GUID (traversalActiveMainTankGuid), separately from FindMainTankBot's own fresh-every-tick resolution, and checked for death BEFORE that resolution can silently swap in a replacement. The moment it dies: movement pauses (skips the tick entirely, same effect as the existing no-Main-Tank case), a real Playerbots '+stay' strategy is applied to the rest of the raid so it holds position instead of drifting off (RaidLeader.AutonomousFlow.Traversal.MainTankDownStay, default on -- the exact same standing strategy a player's own raid-chat 'stay' command already toggles, not a new mechanism), and no revival is forced or scripted -- left entirely to mod-playerbots' own natural corpse-run/self-res/ally-res behavior, the same 'self-heals on its own' philosophy already used for dead-pending-revive bots elsewhere in this project. Once that SAME bot is confirmed alive again, a grace delay (RaidLeader.AutonomousFlow.Traversal.MainTankDownResumeDelayMs, default 5000ms -- the user's own 'wait before turning movement back on and checks back on') runs before traversal actually resumes and the +stay hold is lifted. A bounded fallback (RaidLeader.AutonomousFlow.Traversal.MainTankDownTimeoutMs, default 300000ms/5min) gives up waiting for that exact bot and falls back to whichever Main Tank is available if it takes too long, rather than blocking forever. New RaidLeader.AutonomousFlow.Traversal.MainTankDownGate (default on) turns the whole mechanism off, reverting to pre-v0.4.8 behavior (silent handoff, no pause). Separately investigated and NOT changed: a live-test report that 'when they want to return to player the pathing is warping and teleportin with no real route' -- checked TickTraversalFollowerGlide (the only 'move back toward the raid' logic this module owns) and confirmed it already uses real MotionMaster::MovePoint navmesh pathing, not a teleport, so this almost certainly isn't this module's code; needs a bot name and rough timestamp on the next occurrence to dig further, likely in mod-playerbots' own core AI (out of scope to modify under the standing never-touch-mod-playerbots-source rule). `.raidleader version` -> v0.4.8. Compiled and ran a full live session this session (2026-08-30) alongside v0.4.9's compile-error fix -- the Main Tank never actually died during that run, so the pause/+stay/wait/resume mechanism specifically is still unexercised; still needs a real dead-Main-Tank retest.");
        handler->SendSysMessage("v0.4.7 (2026-08-30, SAME SESSION as v0.4.6 above, live-test finding while re-testing v0.4.6 itself): live-tested and confirmed working -- a fresh Server.log pull during a genuine Dorcal->Satillan handoff window showed followSuppressed=true consistently for the current tank throughout, no stuck/pause/re-handoff events. \"main tank has gone running off in distance\" right after a state=pack-clear log, on the very next retest after v0.4.6 shipped. The v0.4.6 [RaidLeaderTrail] debug logging (added for exactly this kind of diagnosis) caught it directly: followSuppressed=true for every trail point while Dorcal was the Main Tank, then followSuppressed=false for every single trail point once Satillan took over as tank (Dorcal presumably died and the MEMBER_FLAG_MAINTANK role moved). Confirmed from source: SetMainTankFollowSuppressed(mainTank, ..., true) was only ever called from deep inside the 'no pull target found, nudge toward the next route node' branch -- so a fresh Main Tank never got its own Playerbots follow strategy suppressed until the next tick that happened to find no pull target, which could be indefinitely if a target stayed locked or in range. An unsuppressed tank has its own normal follow-the-human strategy firing every AI tick in addition to whatever movement RaidLeader itself issues -- the same 'MT fighting two masters' bug class fixed for the ORIGINAL tank back in v0.4.4, reachable again through a tank handoff v0.4.4 never accounted for. Fix: the suppress call now also runs unconditionally at the very top of TickAutonomousTraversal, the instant the current Main Tank is resolved each tick -- not lazily, only when a no-target nudge happens to occur. SetMainTankFollowSuppressed was already idempotent for the same bot and already migrated correctly on an identity change (restores the old tank's follow before suppressing the new one), so this was a safe, minimal change: call it earlier and unconditionally, not a new mechanism. The original call site is left in place as a now-usually-no-op belt-and-suspenders duplicate.");
        handler->SendSysMessage("v0.4.6 (2026-08-30, SAME SESSION as v0.4.5 above, from a debug handoff the user tested/logged with ChatGPT while offline, build-unconfirmed -- not yet re-tested live): handoff reported the Main Tank still returning all the way to the human leader mid-run, plus a pause after a locked Lava Annihilator never reached combat -- \"[RaidLeaderTraverse] state=stuck ... state=follow-restored tank=Dorcal\" followed by a flow transition to paused reason=traversal-target-stuck, and a follower-glide log whose target coordinates the user confirmed were the human leader's own position. Confirmed against source before touching anything: the old pull-stuck-timeout branch really did call SetMainTankFollowSuppressed(..., false) (restoring normal Playerbots follow, whose master is the human) and TransitionFlow(..., Paused, \"traversal-target-stuck\", ...) in the same breath -- handing the raid back to the human on nothing more than one trash mob failing to engage within PullStuckTimeoutMs, exactly backwards for the 'zero further human input' architecture and the likely source of the tank walking itself back toward the leader. Fix: that branch no longer restores follow or pauses -- it logs (state=stuck-recovery), tells the raid it's abandoning that target and moving on, drops the target, and returns to normal retry/rescan, all with follow still suppressed throughout. New RaidLeader.AutonomousFlow.Traversal.StuckCooldownMs (default 30000ms) puts the abandoned target's GUID on a cooldown so the very next scan can't immediately re-lock the same unreachable/bugged mob and time out again in a loop. Also added optional [RaidLeaderTrail] logging to RecordTraversalTrailPoint (RaidLeader.Debug = 1 only) reporting each trail point's distance from the leader and whether follow is suppressed, per the handoff's own instrumentation request -- meant to make it visible in real time if a human-area coordinate ever enters the trail again. Note: everything else that used to pause traversal (raid-flow-complete, unexpected-encounter, pull-rejected, ready/pull timeouts, recovery-timeout) is unchanged -- only the one stuck-target path was recoverable-by-design and got fixed.");
        handler->SendSysMessage("v0.4.5 (2026-08-30, live-test finding, build-unconfirmed -- not yet re-tested live): user got MUCH further into MC on the v0.4.4 build (\"made it far\") but the raid then wiped -- screenshots showed four managed bots dead and the raid stuck with \"[Raid Leader] Traversal waiting: no live same-instance Main Tank bot.\" spammed dozens of times in raid chat. Two separate, source-confirmed bugs. First: TickAutonomousTraversal had NO health/mana gate between packs at all -- once the post-combat quiet timer (traversalCombatQuietMs, ~2.5s) elapsed, it went straight back to scanning for and pulling the next pack regardless of how beat-up the raid still was; only the boss-encounter GO flow ever had Ready guards (flowReadyMinHealthPct/ManaPct), never ordinary trash traversal. Fix: new RaidLeader.AutonomousFlow.Traversal.RequireRecovery (default on) holds the next pull until every alive, same-instance managed bot is above RecoveryMinHealthPct/RecoveryMinManaPct (default 80/50), plus a flat RecoveryExtraMs pacing floor (default 4000ms) on top -- the actual 'gradual/slow clear' dial the user asked for; raise RecoveryExtraMs for an even slower crawl. Dead bots are excluded from the check rather than counted as a failure, so one bot still on a corpse run can't wedge this open forever by itself -- this paces the raid that's up, it is NOT a full wipe-recovery system (release/res/reform is still manual). Second, separate bug: the 'no live Main Tank' notice reused traversalRetryMs both as a 'told them already' flag and a retry delay, but that same field gets reset to 0 by the exact code path it was supposed to gate every ~2s -- so it was never actually throttled, just resembled it. Now sent exactly once per outage via a dedicated flag, cleared the moment a Main Tank is found again.");
        handler->SendSysMessage("v0.4.4 (2026-08-30, live-test finding, SAME SESSION as v0.4.3 above, build-unconfirmed -- not yet re-tested live): live-testing v0.4.3 immediately surfaced a second, bigger bug -- \"we run back than back to main tank than back to player its a loop\", \"hard reset\", \"getting ahead now so its working just a call back keeps happening\", \"we get far than yep hard reset\", \"runnin back now\" -- and the route-progress log confirmed it: the logged distance to the next route waypoint climbed tick over tick (SW ~66yd -> SW ~89yd) instead of shrinking, meaning the Main Tank was moving AWAY from the route, not along it. Root cause: PHASE 2 HOTFIX 1 (below) scoped the Main Tank's own follow-restore to `mainTank->IsInCombat()`, which was a real improvement over the old unscoped v0.3.10 behavior, but is STILL wrong. \"follow\" is a BOT_STATE_NON_COMBAT strategy (confirmed from source during v0.3.10's own research), so un-suppressing it while the tank IS in combat has no visible effect until the fight ends -- at which point the tank immediately starts walking toward the leader's live position under normal follow, before the next traversal retry cycle (~2s) re-suppresses it and issues a fresh forward nudge. Phase 1 (earlier the same day) removed the old leader-distance clamp specifically so the tank could path the FULL unclamped distance to a route node -- which also means this post-combat follow window now drags it the FULL unclamped distance back to the leader after every single pull, not a small nearby correction like it would have been under the clamped model this behavior predates. Nudge forward -> pull -> combat ends -> walk all the way back to the leader -> next retry nudges forward again -> repeat -- that round trip IS the reported loop. Fix: the Main Tank's own \"follow\" is no longer restored here at all -- Phase 2's whole architecture already has the RAID trailing the TANK, not the tank returning to the raid, so there's no remaining reason for it to walk back to the leader mid-traversal. It's still restored for real on genuine session end (pause/stop/wipe/complete). Followers get the analogous fix: the old blanket RestoreAllFollowerGlideFollow (called the instant ANY managed bot entered combat -- the exact same over-broad trigger hotfix1 diagnosed for the tank, just never patched here) is replaced with RestoreCombatFollowerGlideFollow, which only restores a follower that is ITSELF in combat, leaving everyone else still gliding toward the tank's trail instead of yanking the whole raid back for combat happening elsewhere.");
        handler->SendSysMessage("v0.4.3 (2026-08-30, live-test finding, build-unconfirmed -- not yet re-tested live): \"if u see we hit alot of routes before makin it anywhere\" on a fresh Molten Core run using the new v0.4.2 608-point route. Confirmed from source before building anything: TickRouteProgress is pure narration -- it announces whichever route node the Main Tank's own wandering happens to come within arrivalRadius of, it never steers a pull or any movement at all. Meanwhile FindTraversalTarget (the actual pull-target picker) had zero notion of route order -- it always picked whichever hostile was nearest to the tank's current stopped position. Net effect: route-progress chat lines (\"reached RALLY\" x4, etc.) kept firing as an incidental side effect of nearest-hostile pulls, with no real relationship to the raid's actual forward progress, which could zigzag to a side pack or backtrack instead of advancing along the recorded line. Fix: FindTraversalTarget now computes a point some distance ahead along the route (ComputeRouteLookaheadAnchor, RaidLeader.AutonomousFlow.Traversal.RouteAnchorLookaheadDistance, default 60yd) and prefers whichever in-range hostile is closest to THAT over whichever is simply closest to the tank -- same scan radius and same valid-attack-target gate as before, so this only re-ranks eligible candidates, it never widens what the tank is willing to pull. Falls back to the old plain nearest-hostile scan when there's no route for the current map, RouteAwareness is off, or the route-aware scan finds nothing in range. Does not touch route-progress narration itself (still read-only) or any of the Phase 2 hotfixes below.");
        handler->SendSysMessage("PHASE 2 HOTFIX 3 (2026-08-30, live-test finding, build-unconfirmed -- not yet re-tested live): \"i attempted stay command in raid chat and it worked but than they all came back to me.\" Root cause: TickTraversalFollowerGlide (the Phase 2 follower system below) issues a raw MotionMaster::MovePoint every tick for every non-arrived, non-combat follower with no check for whether that bot is under a manual override -- unlike mod-playerbots' own FollowAction, which checks HasStrategy(\"stay\", ...) before ever moving a bot. A player-issued \"stay\" in raid chat toggles that same real, pre-existing \"stay\" strategy (StayStrategy.cpp); our glide code simply never looked before overriding it, so the very next tick dragged the bot back onto the trail regardless. Fix: a follower with HasStrategy(\"stay\", BOT_STATE_NON_COMBAT) is left alone entirely by the glide loop -- no movement issued, and its existing follow-suppression (if any) is left as-is rather than restored, so nothing fights the stay. Scoped to the follower-glide path specifically; the Main Tank's own movement (route nudges, pull drag-back) was not part of this report and is unchanged.");
        handler->SendSysMessage("PHASE 2 HOTFIX 2 (2026-08-30, live-tested immediately after hotfix1): hotfix1 fixed the loopy follow-restore bug, but the user reported the SAME-LOOKING symptom persisting after rebuilding -- \"tank seems to pull and run back... yep still happening reset to player.\" Different root cause this time: DragMainTankTowardLeader (v0.3.7) tugs the Main Tank 12yd toward the leader's CURRENT position, unconditionally, right after every accepted trash pull -- built back when RouteNudgeMaxLeaderDistance kept the tank clamped near the leader, so 12yd was a small correction. Phase 1 removed that clamp; this call was never revisited. With the leader spectating far behind, every single pull tugs the tank back toward the human again, which reads exactly as \"pull and run back,\" repeated on every pack. Fix: skip the drag-back entirely while spectating (RaidLeaderState::spectating) -- spectate mode means the leader is explicitly not meant to be a positional anchor anymore, so the mechanic's whole premise doesn't hold there. Normal non-spectate play is unchanged. Build-unconfirmed, scope-checked only -- not yet re-tested live.");
        handler->SendSysMessage("PHASE 2 HOTFIX 1 (2026-08-30, live-tested the same session as Phase 2 itself): first real MC run under v0.4.0-phase2 got the Main Tank all the way into live trash combat (screenshot-confirmed, loot passing through Master Looter) but reported \"main tank keep runnin back to me\" / \"lot of loopin but we mooving.\" Root cause: the combat-detection gate that restores the Main Tank's own \"follow\" strategy checked IsManagedRaidInCombat() -- ANY managed bot in combat, not just the tank -- so a single follower brushing a stray mob while gliding the trail flipped it raid-wide, snapping the tank's follow back on and yanking it toward the leader even though the tank itself wasn't fighting anything; it cleared and resumed nudging once that bystander's combat ended, hence the loop-but-progress pattern. Fix: the tank's own follow only restores when mainTank->IsInCombat() specifically. Whether this specific loop is actually gone is still unconfirmed -- the drag-back above (hotfix2) produces a similar-looking symptom and was still live when hotfix1 was retested, so the two are not yet cleanly distinguished by a real test.");
        handler->SendSysMessage("PHASE 2 of the v0.4 \"Main Tank as driver\" redesign (WOWRAIDLEADERDESIGN.md section 9a, user go-ahead 2026-08-30): closes the gap Phase 1 left open. The Main Tank's own walked path is now recorded as a breadcrumb trail (RecordTraversalTrailPoint, every TrailSpacing yards, capped at TrailMaxPoints). Every managed non-tank raid member now glides along that trail (TickTraversalFollowerGlide) instead of relying on Playerbots' own follow-the-human strategy: each follower is nudged toward the point FollowerGlideLagDistance yards back along the trail via MotionMaster::MovePoint, its own \"follow\" strategy suppressed the same way route nudges suppress the tank's, and restored the instant combat starts, traversal pauses, or the bot is close enough (FollowerGlideArrivalRadius). Real players are never moved this way. Set FollowerGlideEnabled = 0 to fall back to the raid just following the human as normal without reverting the Phase 1 clamp removal.");
        handler->SendSysMessage("PHASE 1 of the v0.4 redesign (2026-08-30, historical): removed the v0.3.7 RouteNudgeMaxLeaderDistance clamp from route-node travel. Live-tested 2026-08-30: with the clamp active, nothing in this module ever advanced the leader-position reference point once combat quieted down (AdvanceLeaderToMainTank has been a no-op since v0.3.3), so any route leg longer than the clamp (30yd default) deadlocked the Main Tank at the same clamped point forever -- confirmed 16 identical retries, stuck at route index 2. Pull acceptance never depended on this distance, so removing it adds no combat risk to pulls themselves. The Main Tank now paths the FULL unclamped distance to each route node.");
        handler->SendSysMessage("v0.3.12 FIXED: traversal was re-issuing the trash pull every retry even while a target was already locked -- live-tested right after v0.3.11, the same Molten Giant got accepted+dragged-back six times in eleven seconds without ever reaching combat, distances bouncing instead of closing. Two compounding causes: mod-playerbots' own pull action resets its position anchor and pull-attempt clock on every call, and this module's own \"accepted\" bookkeeping reset traversalElapsedMs to 0 every retry, which silently defeated the v0.3.9 stuck-timeout (it could never accumulate past one retry cycle). A locked target is now only pulled once; retries just wait for combat or the stuck-timeout, not re-pulled.");
        handler->SendSysMessage("v0.3.11 FIXED: confirmed from actual AzerothCore engine source (MotionMaster::Mutate) that MovePoint always restarts the current path from scratch, even to unchanged coordinates -- route nudges were re-issuing it every retry (2s default), so the Main Tank could never complete an uninterrupted walk to anything more than ~2s away. Nudges now only recommand movement when the target actually changed or the tank stopped without arriving.");
        handler->SendSysMessage("v0.3.10 FIXED: confirmed from actual mod-playerbots source that \"follow\" is a standing strategy re-checked every AI tick, not a one-time whisper -- the v0.3.7 leash tether only reduced the fight. Route nudges suppress the Main Tank's follow strategy directly (PlayerbotAI::ChangeStrategy) and restore it the moment combat starts or traversal stops.");
        handler->SendSysMessage("v0.3.9 FIXED (live-tested, near-wipe): traversal no longer scans for a new target while a previous pull is still unresolved. Locks one target at a time and pauses with a chat warning if it doesn't reach combat within PullStuckTimeoutMs.");
        handler->SendSysMessage("Also: after a trash pull, the Main Tank drags the pack partway back toward the leader once, right after the pull lands (trash only). '.raidleader spectatebot <name>' works for anyone in your raid group, not just your own alts.");
        handler->SendSysMessage("Also: '.raidleader spectate [on|off]'; '.raidleader route start <key>' to record more waypoints.");
        handler->SendSysMessage("Compiled: |cff00ff00" __DATE__ " " __TIME__ "|r");
        return true;
    }
};

void AddPlayerbotRaidLeaderScripts()
{
    new playerbot_raid_leader_world();
    new playerbot_raid_leader_player();
    new cs_playerbot_raid_leader();
}
