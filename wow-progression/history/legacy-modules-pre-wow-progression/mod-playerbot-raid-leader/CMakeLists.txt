# mod-playerbot-raid-leader
# Requires mod-playerbots. This module intentionally does not patch Playerbots.
#
# AzerothCore's module CMakeLists automatically collects this module's src/
# files and conf/*.conf.dist.  We only need to verify that Playerbots is
# present so the Playerbot headers/APIs referenced by the module are valid.

set(PLAYERBOT_FOUND FALSE)

# Standard module layout used by mod-playerbots.
if(EXISTS "${CMAKE_SOURCE_DIR}/modules/mod-playerbots/src/Bot/PlayerbotAI.h"
   AND EXISTS "${CMAKE_SOURCE_DIR}/modules/mod-playerbots/src/Bot/PlayerbotMgr.h")
    set(PLAYERBOT_FOUND TRUE)
endif()

# Some source trees vendor Playerbots under the core source tree.
if(NOT PLAYERBOT_FOUND
   AND EXISTS "${CMAKE_SOURCE_DIR}/src/server/game/AI/Playerbot/PlayerbotAI.h")
    set(PLAYERBOT_FOUND TRUE)
endif()

if(NOT PLAYERBOT_FOUND)
    message(WARNING "mod-playerbot-raid-leader: mod-playerbots headers not found; module disabled")
    set(MODULE_MOD-PLAYERBOT-RAID-LEADER "disabled" PARENT_SCOPE)
    return()
endif()

message(STATUS "mod-playerbot-raid-leader: mod-playerbots dependency found")

if(BUILD_TESTING)
    set_property(GLOBAL APPEND PROPERTY ACORE_MODULE_TEST_SOURCES
        "${CMAKE_CURRENT_LIST_DIR}/tests/RaidLeaderCatalogTest.cpp"
        "${CMAKE_CURRENT_LIST_DIR}/tests/RaidLeaderFlowPolicyTest.cpp")
    set_property(GLOBAL APPEND PROPERTY ACORE_MODULE_TEST_INCLUDES
        "${CMAKE_CURRENT_LIST_DIR}/src")
endif()
