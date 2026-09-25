#include "GuildProgressionTypes.h"

#include <gtest/gtest.h>

TEST(GuildProgressionTypes, ValidBracketsAreExactly60_70_80)
{
    EXPECT_TRUE(IsValidGuildProgressionBracket(60));
    EXPECT_TRUE(IsValidGuildProgressionBracket(70));
    EXPECT_TRUE(IsValidGuildProgressionBracket(80));

    EXPECT_FALSE(IsValidGuildProgressionBracket(0));
    EXPECT_FALSE(IsValidGuildProgressionBracket(1));
    EXPECT_FALSE(IsValidGuildProgressionBracket(59));
    EXPECT_FALSE(IsValidGuildProgressionBracket(65));
    EXPECT_FALSE(IsValidGuildProgressionBracket(85));
}

TEST(GuildProgressionTypes, FinalRaidUnlocksTheNextEra)
{
    EXPECT_EQ(NextGuildProgressionBracket(60), 70u);
    EXPECT_STREQ(FinalRaidForGuildProgressionBracket(60), "naxx40");
    EXPECT_EQ(NextGuildProgressionBracket(70), 80u);
    EXPECT_STREQ(FinalRaidForGuildProgressionBracket(70), "sunwell");
    EXPECT_EQ(NextGuildProgressionBracket(80), 0u);
    EXPECT_EQ(FinalRaidForGuildProgressionBracket(80), nullptr);
}

TEST(GuildProgressionTypes, RoleRoundTripsThroughStringConversion)
{
    GuildProgressionRole const roles[] = {
        GuildProgressionRole::MainTank,
        GuildProgressionRole::Tank,
        GuildProgressionRole::Healer,
        GuildProgressionRole::RangedDamage,
        GuildProgressionRole::MeleeDamage
    };

    for (GuildProgressionRole role : roles)
    {
        char const* str = GuildProgressionRoleToString(role);
        ASSERT_NE(str, nullptr);

        GuildProgressionRole parsed = GuildProgressionRole::MeleeDamage;
        // deliberately pre-seed with a different value than MainTank so the
        // round trip actually proves the parse happened, not that it was untouched.
        if (role == GuildProgressionRole::MeleeDamage)
            parsed = GuildProgressionRole::MainTank;

        ASSERT_TRUE(GuildProgressionRoleFromString(str, parsed)) << str;
        EXPECT_EQ(parsed, role) << str;
    }
}

TEST(GuildProgressionTypes, UnrecognizedRoleStringFailsAndLeavesOutputUnchanged)
{
    GuildProgressionRole role = GuildProgressionRole::Healer;
    EXPECT_FALSE(GuildProgressionRoleFromString("NotARole", role));
    EXPECT_EQ(role, GuildProgressionRole::Healer);
}

TEST(GuildProgressionTypes, DefaultConstructedGuildAndMemberHaveSaneDefaults)
{
    GuildProgressionGuild guild;
    EXPECT_EQ(guild.bracket, 60u);
    EXPECT_EQ(guild.stage, 0u);
    EXPECT_EQ(guild.profileKey, "default");
    EXPECT_EQ(guild.state, GuildProgressionGuildState::Active);

    GuildProgressionMember member;
    EXPECT_EQ(member.bracket, 60u);
    EXPECT_EQ(member.gearStage, 0u);
    EXPECT_EQ(member.role, GuildProgressionRole::MeleeDamage);
    EXPECT_EQ(member.rosterState, GuildProgressionRosterState::Active);
}
