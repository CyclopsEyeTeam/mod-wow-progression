#!/usr/bin/env bash
# mod-playerbot-guild-progression DB Loader Hook
# Mirrors the pattern used by mod-optimal-bot-raid's include.sh.

MOD_PLAYERBOT_GUILD_PROGRESSION_ROOT="$( cd "$( dirname "${BASH_SOURCE[0]}" )/" && pwd )"

DB_CHARACTERS_CUSTOM_PATHS+=(
    "$MOD_PLAYERBOT_GUILD_PROGRESSION_ROOT/data/sql/characters"
)
DB_WORLD_CUSTOM_PATHS+=(
    "$MOD_PLAYERBOT_GUILD_PROGRESSION_ROOT/data/sql/world"
)
