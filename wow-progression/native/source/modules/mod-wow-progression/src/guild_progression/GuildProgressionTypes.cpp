#include "GuildProgressionTypes.h"

char const* GuildProgressionRoleToString(GuildProgressionRole role)
{
    switch (role)
    {
        case GuildProgressionRole::MainTank:     return "MainTank";
        case GuildProgressionRole::Tank:         return "Tank";
        case GuildProgressionRole::Healer:       return "Healer";
        case GuildProgressionRole::RangedDamage: return "RangedDamage";
        case GuildProgressionRole::MeleeDamage:  return "MeleeDamage";
    }
    return "MeleeDamage";
}

bool GuildProgressionRoleFromString(std::string const& value, GuildProgressionRole& outRole)
{
    if (value == "MainTank")          outRole = GuildProgressionRole::MainTank;
    else if (value == "Tank")         outRole = GuildProgressionRole::Tank;
    else if (value == "Healer")       outRole = GuildProgressionRole::Healer;
    else if (value == "RangedDamage") outRole = GuildProgressionRole::RangedDamage;
    else if (value == "MeleeDamage")  outRole = GuildProgressionRole::MeleeDamage;
    else return false;
    return true;
}

bool IsValidGuildProgressionBracket(uint32 bracket)
{
    return bracket == 60 || bracket == 70 || bracket == 80;
}

uint32 NextGuildProgressionBracket(uint32 bracket)
{
    if (bracket == 60)
        return 70;
    if (bracket == 70)
        return 80;
    return 0;
}

char const* FinalRaidForGuildProgressionBracket(uint32 bracket)
{
    if (bracket == 60)
        return "naxx40";
    if (bracket == 70)
        return "sunwell";
    return nullptr;
}

char const* GuildProgressionMilestoneRequirementTypeToString(GuildProgressionMilestoneRequirementType type)
{
    switch (type)
    {
        case GuildProgressionMilestoneRequirementType::Level:          return "LEVEL";
        case GuildProgressionMilestoneRequirementType::RaidClear:      return "RAID_CLEAR";
        case GuildProgressionMilestoneRequirementType::DungeonCount:   return "DUNGEON_COUNT";
        case GuildProgressionMilestoneRequirementType::EliteKillCount: return "ELITE_KILL_COUNT";
        case GuildProgressionMilestoneRequirementType::Item:           return "ITEM";
    }
    return "LEVEL";
}

bool GuildProgressionMilestoneRequirementTypeFromString(std::string const& value,
    GuildProgressionMilestoneRequirementType& outType)
{
    if (value == "LEVEL")               outType = GuildProgressionMilestoneRequirementType::Level;
    else if (value == "RAID_CLEAR")     outType = GuildProgressionMilestoneRequirementType::RaidClear;
    else if (value == "DUNGEON_COUNT")  outType = GuildProgressionMilestoneRequirementType::DungeonCount;
    else if (value == "ELITE_KILL_COUNT") outType = GuildProgressionMilestoneRequirementType::EliteKillCount;
    else if (value == "ITEM")           outType = GuildProgressionMilestoneRequirementType::Item;
    else return false;
    return true;
}
