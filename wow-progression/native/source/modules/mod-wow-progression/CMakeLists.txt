# mod-wow-progression
# One installable module containing the independent Guild Progression and Raid Leader subsystems.

set(PLAYERBOT_FOUND FALSE)

if(EXISTS "${CMAKE_SOURCE_DIR}/modules/mod-playerbots/src/Bot/PlayerbotAI.h"
   AND EXISTS "${CMAKE_SOURCE_DIR}/modules/mod-playerbots/src/Bot/PlayerbotMgr.h")
    set(PLAYERBOT_FOUND TRUE)
endif()

if(NOT PLAYERBOT_FOUND
   AND EXISTS "${CMAKE_SOURCE_DIR}/src/server/game/AI/Playerbot/PlayerbotAI.h")
    set(PLAYERBOT_FOUND TRUE)
endif()

if(NOT PLAYERBOT_FOUND)
    message(WARNING "mod-wow-progression: mod-playerbots headers not found; module disabled")
    set(MODULE_MOD-WOW-PROGRESSION "disabled" PARENT_SCOPE)
    return()
endif()

message(STATUS "mod-wow-progression: Playerbots dependency found")

if(BUILD_TESTING)
    set_property(GLOBAL APPEND PROPERTY ACORE_MODULE_TEST_SOURCES
        "${CMAKE_CURRENT_LIST_DIR}/tests/GuildProgressionTypesTest.cpp"
        "${CMAKE_CURRENT_LIST_DIR}/tests/RaidLeaderCatalogTest.cpp"
        "${CMAKE_CURRENT_LIST_DIR}/tests/RaidLeaderFlowPolicyTest.cpp")
    set_property(GLOBAL APPEND PROPERTY ACORE_MODULE_TEST_INCLUDES
        "${CMAKE_CURRENT_LIST_DIR}/src/guild_progression"
        "${CMAKE_CURRENT_LIST_DIR}/src/raid_leader")
endif()
