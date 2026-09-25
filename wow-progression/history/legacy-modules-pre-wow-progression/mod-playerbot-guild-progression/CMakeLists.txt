# mod-playerbot-guild-progression
#
# AzerothCore's module CMakeLists automatically collects this module's src/
# files and conf/*.conf.dist. Phase 1/v0.2.x had no Playerbots dependency.
# Phase 2 (roster adoption + level sync) calls real mod-playerbots APIs
# (RandomPlayerbotMgr, PlayerbotFactory), so this now gates the build on
# Playerbots being present, mirroring mod-playerbot-raid-leader's own guard.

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
    message(WARNING "mod-playerbot-guild-progression: mod-playerbots headers not found; module disabled")
    set(MODULE_MOD-PLAYERBOT-GUILD-PROGRESSION "disabled" PARENT_SCOPE)
    return()
endif()

message(STATUS "mod-playerbot-guild-progression: mod-playerbots dependency found (Phase 2 roster adoption + level sync)")

if(BUILD_TESTING)
    set_property(GLOBAL APPEND PROPERTY ACORE_MODULE_TEST_SOURCES
        "${CMAKE_CURRENT_LIST_DIR}/tests/GuildProgressionTypesTest.cpp")
    set_property(GLOBAL APPEND PROPERTY ACORE_MODULE_TEST_INCLUDES
        "${CMAKE_CURRENT_LIST_DIR}/src")
endif()
