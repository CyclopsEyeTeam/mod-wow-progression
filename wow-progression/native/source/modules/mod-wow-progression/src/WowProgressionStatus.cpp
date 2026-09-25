#include "DatabaseEnv.h"
#include "GameTime.h"
#include "guild_progression/GuildProgressionMgr.h"
#include "raid_leader/RaidLeaderEngine.h"
#include "ScriptMgr.h"

#include <map>
#include <string>

namespace {
class wow_progression_status_world : public WorldScript {
public:
  wow_progression_status_world()
      : WorldScript("wow_progression_status_world",
                    {WORLDHOOK_ON_STARTUP, WORLDHOOK_ON_UPDATE}) {}

  void OnStartup() override { Publish(); }

  void OnUpdate(uint32 diff) override {
    _elapsedMs += diff;
    if (_elapsedMs < 5000)
      return;
    _elapsedMs = 0;
    Publish();
  }

private:
  void Publish() {
    std::map<uint32, RaidLeaderStatusSnapshot> raidsByLeader;
    for (RaidLeaderStatusSnapshot const &raid :
         RaidLeaderEngine::Instance().GetStatusSnapshots())
      raidsByLeader[raid.leaderGuidLow] = raid;

    uint32 now = static_cast<uint32>(GameTime::GetGameTime().count());
    for (GuildProgressionStatusSnapshot const &guild :
         GuildProgressionMgr::Instance().GetStatusSnapshots()) {
      std::string raidKey = guild.plannedRaidKey;
      std::string raidName = guild.plannedRaidName;
      std::string raidPhase;
      std::string objective = guild.nextObjective;
      uint32 bossCount = 0;
      uint32 bossRequired = 0;
      bool raidActive = false;

      auto raidIt = raidsByLeader.find(guild.ownerGuidLow);
      if (raidIt != raidsByLeader.end() && raidIt->second.active &&
          !raidIt->second.raidKey.empty()) {
        RaidLeaderStatusSnapshot const &raid = raidIt->second;
        raidKey = raid.raidKey;
        raidName = raid.raidName;
        raidPhase = raid.phase;
        bossCount = raid.bossesComplete;
        bossRequired = raid.bossesRequired;
        raidActive = true;
        if (!raid.nextObjective.empty())
          objective = raid.nextObjective;
      }

      uint32 clearCount = raidKey.empty()
                              ? 0
                              : GuildProgressionMgr::Instance()
                                    .GetRaidClearCount(guild.managedGuildId,
                                                       raidKey);
      uint32 requiredClears =
          GuildProgressionMgr::Instance().GetRequiredRaidClears(
              guild.managedGuildId, raidKey);

      std::string guildName = guild.guildName;
      std::string nextUnlock = guild.nextUnlock;
      std::string gearTier = guild.guildGearTier;
      CharacterDatabase.EscapeString(guildName);
      CharacterDatabase.EscapeString(raidKey);
      CharacterDatabase.EscapeString(raidName);
      CharacterDatabase.EscapeString(raidPhase);
      CharacterDatabase.EscapeString(objective);
      CharacterDatabase.EscapeString(nextUnlock);
      CharacterDatabase.EscapeString(gearTier);

      CharacterDatabase.Execute(
          "INSERT INTO wow_progression_launcher_status "
          "(managedGuildId,ownerGuid,realGuildId,guildName,statusVersion,"
          "bracket,currentRaidKey,currentRaidName,raidActive,raidPhase,"
          "bossCount,bossRequired,clearCount,requiredClears,nextObjective,"
          "nextUnlock,guildGearStage,guildGearTier,rosterTotal,rosterActive,"
          "rosterBench,rosterVeteran,rosterOnline,rosterAlive,rosterGrouped,updatedAt) "
          "VALUES ({},{},{},'{}',1,{},'{}','{}',{},'{}',{},{},{},{},"
          "'{}','{}',{},'{}',{},{},{},{},{},{},{},{}) "
          "ON DUPLICATE KEY UPDATE ownerGuid=VALUES(ownerGuid),"
          "realGuildId=VALUES(realGuildId),guildName=VALUES(guildName),"
          "statusVersion=VALUES(statusVersion),bracket=VALUES(bracket),"
          "currentRaidKey=VALUES(currentRaidKey),currentRaidName=VALUES(currentRaidName),"
          "raidActive=VALUES(raidActive),raidPhase=VALUES(raidPhase),"
          "bossCount=VALUES(bossCount),bossRequired=VALUES(bossRequired),"
          "clearCount=VALUES(clearCount),requiredClears=VALUES(requiredClears),"
          "nextObjective=VALUES(nextObjective),nextUnlock=VALUES(nextUnlock),"
          "guildGearStage=VALUES(guildGearStage),guildGearTier=VALUES(guildGearTier),"
          "rosterTotal=VALUES(rosterTotal),rosterActive=VALUES(rosterActive),"
          "rosterBench=VALUES(rosterBench),rosterVeteran=VALUES(rosterVeteran),"
          "rosterOnline=VALUES(rosterOnline),rosterAlive=VALUES(rosterAlive),"
          "rosterGrouped=VALUES(rosterGrouped),updatedAt=VALUES(updatedAt)",
          guild.managedGuildId, guild.ownerGuidLow, guild.realGuildId,
          guildName, guild.bracket, raidKey, raidName, raidActive ? 1 : 0,
          raidPhase, bossCount, bossRequired, clearCount, requiredClears,
          objective, nextUnlock, guild.guildGearStage, gearTier,
          guild.rosterTotal, guild.rosterActive, guild.rosterBench,
          guild.rosterVeteran, guild.rosterOnline, guild.rosterAlive,
          guild.rosterGrouped, now);
    }
  }

  uint32 _elapsedMs = 0;
};
} // namespace

void AddWowProgressionStatusScripts() {
  new wow_progression_status_world();
}
